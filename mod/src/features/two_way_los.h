#pragma once
#include <stddef.h>
#include <stdint.h>
/* Two-way line of sight: Mob.IsTargetVisible, the combat test of who can see and shoot whom, combined with the same
 * test in the other direction under one rule per fight. The host latches the rule when a fight starts and sends it
 * with every turn change and every WL3_LOS_RESEND_MS (0x7EA7); a guest uses only what the host sent, so a fight
 * without a message is one-way. */

/* WL3_LOS_SHADOW is local test only (`los_rule shadow`): both legs are made and counted as under WL3_LOS_OR and the
 * forward result is returned, so a fight under it differs from one under off only by the hook's extra game calls. */
typedef enum { WL3_LOS_OFF, WL3_LOS_OR, WL3_LOS_AND, WL3_LOS_STRAIGHT, WL3_LOS_SHADOW } wl3_los_rule;
#define WL3_LOS_RULE_LAST WL3_LOS_SHADOW
/* The rule a host latches while the Mod Options "Two-way line of sight" option is on. The fight message carries the
 * host's value, so peers follow the host's build. */
#define WL3_LOS_CONFIGURED_RULE WL3_LOS_OR
#define WL3_LOS_FIGHT_TYPE 0x7EA7u
#define WL3_LOS_MESSAGE_SIZE 8u
#define WL3_LOS_PROOF_TYPE 0x7EA8u
#define WL3_LOS_PROOF_SIZE 4u
#define WL3_LOS_ACK_SIZE 4u

#define WL3_LOS_SESSION_REREAD_MS 250u
#define WL3_LOS_HOUSEKEEPING_MS 500u
#define WL3_LOS_RESEND_MS 2000u
/* A 2P guest re-sends its proof until the host acknowledges it: at once, then after WL3_LOS_PROOF_BACKOFF_FIRST_MS,
 * doubling up to WL3_LOS_PROOF_BACKOFF_CAP_MS, at most WL3_LOS_PROOF_ATTEMPTS times per client. The attempts span
 * about a minute, the window a host's level load can take to register the proof's handler. */
#define WL3_LOS_PROOF_ATTEMPTS 6u
#define WL3_LOS_PROOF_BACKOFF_FIRST_MS WL3_LOS_RESEND_MS
#define WL3_LOS_PROOF_BACKOFF_CAP_MS 60000u

typedef struct { float x, y, z; } wl3_los_v3;

/* ---- pure rules (two_way_los_logic.c) ---- */
const char *wl3_los_rule_name(wl3_los_rule rule);
int wl3_los_rule_parse(const char *text, wl3_los_rule *out);
int wl3_los_forward_corner(wl3_los_rule rule, int caller_corner);
/* The other direction exists only for a mob target other than the shooter (doors and objects have no square). */
int wl3_los_reverse_applies(int target_is_mob, int self_target);
int wl3_los_needs_reverse(wl3_los_rule rule, int forward, int applies);
/* Mob.MobState. */
typedef enum { WL3_LOS_ALIVE, WL3_LOS_UNCONSCIOUS, WL3_LOS_DEAD, WL3_LOS_INCAPACITATED } wl3_los_mob_state;
int wl3_los_downed(int mob_state);
/* reverse: 1 sight, 0 none, -1 not computed or unknown; unknown keeps the forward result. */
int wl3_los_verdict(wl3_los_rule rule, int forward, int reverse);
int wl3_los_answer(wl3_los_rule rule, int forward, int verdict);
/* The landed-attack counters test both base directions per attack, two IsTargetVisible calls an off fight doesn't
 * make, so shadow leaves them off with off. */
int wl3_los_counts_attacks(wl3_los_rule rule);
/* Two units share sight when the rule passes in either direction. Under or and and the first direction decides,
 * which holds only while the hooked test gives the same answer both ways: both directions combine the same two legs,
 * and each leg keeps the game's own corner-peek gate (the seen unit's Mob.currentSquare), so a unit without a square
 * gets the same verdict whichever unit asks. A change that makes a leg depend on which unit asks breaks drawn units'
 * one-probe shortcut. Under straight the hooked test is
 * the forward straight ray alone, so a refused first direction leaves the other to try. */
int wl3_los_shares_needs_other(wl3_los_rule rule, int first);

/* The straight ray Mob.IsTargetVisible casts for a mob target: from `eye` towards `target_eye`, starting 0.2 m behind
 * the eye and ending `target_hit_range` short of the target's eye (the target's GetAdditionalHitRange when its
 * squareShape isn't 1x1, else 0). cast=0: the distance left is not positive, which the game counts as visible. */
typedef struct { wl3_los_v3 origin, direction; float length; int cast; } wl3_los_ray;
wl3_los_ray wl3_los_sight_ray(wl3_los_v3 eye, wl3_los_v3 target_eye, float target_hit_range);
#define WL3_LOS_RAY_MASK 0x8300
int wl3_los_same_point(wl3_los_v3 a, wl3_los_v3 b);

wl3_los_rule wl3_los_latch(int option_on, int option_available, wl3_los_rule configured);
wl3_los_rule wl3_los_effective(wl3_los_rule fight_rule, int session_capable);

typedef enum {
    WL3_LOS_NET_READY,
    WL3_LOS_NET_UNAVAILABLE, /* 2P: setup failed, or a message id is taken by another handler */
    WL3_LOS_NET_HANDLER_NOT_REGISTERED,
    WL3_LOS_NET_GUEST_UNPROVEN,
    WL3_LOS_NET_3P_INACTIVE
} wl3_los_net_state;
typedef enum { WL3_LOS_CAPABLE, WL3_LOS_PEER_WITHOUT_OPTIONS, WL3_LOS_TRANSPORT_NOT_READY } wl3_los_capability;
wl3_los_capability wl3_los_capability_of(int peers_capable, int multiplayer, wl3_los_net_state transport);

/* Session state for the log: a session that can't run the rule is reported once it has lasted
 * WL3_LOS_MIXED_REPORT_MS, so the HELLO/ACK at every connect isn't reported. */
#define WL3_LOS_MIXED_REPORT_MS 3000u
typedef struct { int reported_off, waiting; uint64_t since; } wl3_los_session;
typedef enum { WL3_LOS_SESSION_SAME, WL3_LOS_SESSION_TURNED_OFF, WL3_LOS_SESSION_TURNED_ON } wl3_los_session_event;
wl3_los_session_event wl3_los_session_step(wl3_los_session *s, int capable, uint64_t now_ms);

void wl3_los_encode(unsigned char out[WL3_LOS_MESSAGE_SIZE], uint32_t zone_net_id, wl3_los_rule rule);
int wl3_los_decode(const unsigned char *p, size_t n, uint32_t *zone_net_id, wl3_los_rule *rule);
void wl3_los_encode_proof(unsigned char out[WL3_LOS_PROOF_SIZE]);
int wl3_los_decode_proof(const unsigned char *p, size_t n);
/* The host's acknowledgement of a proof, carried on 0x7EA7 with its own magic. */
void wl3_los_encode_ack(unsigned char out[WL3_LOS_ACK_SIZE]);
int wl3_los_decode_ack(const unsigned char *p, size_t n);
/* The wait after a guest's attempts_made-th proof before the next one (attempts_made >= 1). */
uint64_t wl3_los_proof_wait_ms(unsigned attempts_made);

/* One in-combat party x enemy pair's base legs (1, 0, or -1 unknown) and the tallies los_matrix reports for them. */
typedef struct { int forward, forward_straight, reverse, reverse_straight; } wl3_los_pair_legs;
typedef struct { int pairs, sight, one_way, one_way_straight, sight_both, sight_straight, corner_only_directions; } wl3_los_tally;
void wl3_los_tally_add(wl3_los_tally *t, wl3_los_pair_legs legs);

typedef struct {
    uint64_t calls;                   /* IsTargetVisible calls under a rule other than off */
    uint64_t forward_failed;
    uint64_t opened;                  /* the rule allowed what the forward test refused (shadow: would have) */
    uint64_t closed;                  /* the rule refused what the forward test allowed (shadow: would have) */
    uint64_t reverse_game;            /* reverse legs answered by the game's reversed call (shooter at its own eye) */
    uint64_t reverse_computed;        /* reverse legs computed for a point other than the shooter's eye */
    uint64_t reverse_unknown;         /* reverse legs that couldn't be computed; the forward result was kept */
    uint64_t ai_attacks;              /* host: NPC attacks that reached a mob */
    uint64_t ai_attacks_reverse_only; /* of those: the one-way test refused, the target could see the attacker */
    uint64_t ai_attacks_no_line;      /* of those: no line either way (area attacks and other attacks without a test) */
    uint64_t undrawn_attacks;         /* attacks on a local character from an enemy not drawn on this peer */
    uint64_t square_less_target_calls;
    uint64_t square_less_shooter_calls;
    uint64_t downed_calls;
} wl3_los_counters;
#define WL3_LOS_FIGHTS 8
typedef struct {
    const void *zone;   /* the CombatZone object, rooted by `root` while it is in the table */
    uint32_t root, net_id;
    wl3_los_rule rule;
    uint64_t order;
    wl3_los_counters c;
} wl3_los_fight;
typedef struct { wl3_los_fight f[WL3_LOS_FIGHTS]; uint64_t next_order; } wl3_los_fights;
wl3_los_fight *wl3_los_fight_find(wl3_los_fights *t, const void *zone);
/* A full table gives up its oldest fight, copied to *evicted (zone NULL when nothing was evicted). */
wl3_los_fight *wl3_los_fight_add(wl3_los_fights *t, const void *zone, uint32_t root, uint32_t net_id, wl3_los_rule rule,
                                 wl3_los_fight *evicted);
void wl3_los_fight_remove(wl3_los_fights *t, wl3_los_fight *f);

#define WL3_LOS_LINE_GAP_MS 2000u
#define WL3_LOS_LINE_TOTAL 100u
typedef struct { uint64_t last; unsigned written, dropped; } wl3_los_lines;
int wl3_los_line_allowed(wl3_los_lines *l, uint64_t now_ms);

/* ---- runtime (two_way_los.c), main thread ---- */
int wl3_los_active(void);
/* Local test only (DebugHooks=1 and --wl3-local-test), else refused with 0. on: 1 makes Mob.IsTargetVisible return the
 * base game's one-way answer, 0 restores the rule, <0 only queries. Returns the state after the call. */
int wl3_los_test_bypass(int on);
/* Local test only: the rule this host latches for the next fights while the option is on (<0 only queries). */
int wl3_los_test_rule(int rule);
/* While on, calls through the hook count nothing and latch no fight; a host fight not latched yet gets the rule its
 * latch would give. For diagnostics that call Mob.IsTargetVisible through the hook. Returns the previous state, which
 * the caller restores. */
int wl3_los_probe(int on);
/* The base game's one-way test (the hook's original), whatever the rule. */
int wl3_los_base_visible(void *shooter, void *target, wl3_los_v3 eye, int corner);
/* The reverse leg as the hook computes it for a shooter evaluated at `eye` (1, 0, -1 unknown). */
int wl3_los_reverse_computed(void *shooter, void *target, wl3_los_v3 eye, int corner);
/* The rule the hook applies to this pair now, as a probe call gets it (no latching). */
wl3_los_rule wl3_los_rule_for(void *shooter, void *target);
/* The rule drawn units follow for an enemy: its fight's, as the hook applies it to the enemy's shots; off under bypass
 * and under shadow, whose answers are the base game's. */
wl3_los_rule wl3_los_sight_rule(void *enemy);
/* 1 when the two share sight under `rule` (not off), through the hooked Mob.IsTargetVisible run as probes from each
 * unit's live eye, else 0. */
int wl3_los_shares_sight(void *party_unit, void *enemy, wl3_los_v3 party_eye, wl3_los_v3 enemy_eye, wl3_los_rule rule);
/* Called on every peer for each attack by an NPC that lands on a mob (status damage excluded), after the line logic. */
typedef void (*wl3_los_attack_fn)(void *attacker, void *target);
void wl3_los_set_attack_observer(wl3_los_attack_fn observer);
int wl3_los_session_capable(void);
size_t wl3_los_fights_read(wl3_los_fight *out, size_t capacity);
typedef struct { int x, z; float y; } wl3_los_node_id;
/* 0 when the feature is inactive, the unit is destroyed or has no Mob.currentSquare, there is no grid, or no node is
 * at `p` (GetNodeByPosition(p, closest)). wl3_los_unit_moving and wl3_los_unit_state give -1 when the feature is
 * inactive or the unit is destroyed. */
int wl3_los_unit_square(void *mob, wl3_los_node_id *out);
int wl3_los_node_at(wl3_los_v3 p, int closest, wl3_los_node_id *out);
int wl3_los_unit_moving(void *mob);
int wl3_los_unit_state(void *mob);
/* It has no sight, as in the base game, whose Pc.SetState_Unconscious and SetState_Incapacitated disable its fog
 * revealer. */
int wl3_los_downed_party(void *mob);

/* ---- cost observer (two_way_los.c), main thread ---- */
typedef enum { WL3_LOS_LEG_FORWARD, WL3_LOS_LEG_REVERSE } wl3_los_leg;
typedef struct {
    uint64_t (*clock)(void);
    /* Mob.IsTargetVisible's base test (forward) or the reverse leg the rule asked for, its span on `clock` and its
     * answer; probe: a call made while wl3_los_probe is on. */
    void (*leg)(void *shooter, void *target, int probe, wl3_los_leg leg, uint64_t ticks, int result);
    /* Around FOWSystem.ManagedUpdate's original: begin returns the start it is given back at the end. */
    uint64_t (*fog_begin)(void *fow);
    void (*fog_end)(void *fow, uint64_t start);
    /* Host: CombatZone.CallRpcSelectNextGroup has started `faction`'s group turn. */
    void (*turn)(void *zone, int faction);
} wl3_los_cost_observer;
/* NULL, the default, reads no clock. Main thread only. */
void wl3_los_set_cost_observer(const wl3_los_cost_observer *observer);

/* ---- fight message transport (two_way_los_net.c) ---- */
typedef void (*wl3_los_receive_fn)(const unsigned char *p, size_t n);
int wl3_los_net_init(wl3_los_receive_fn receive);
void wl3_los_net_tick(uint64_t now_ms);
wl3_los_net_state wl3_los_net_status(void);
/* 2P host: a proven guest is owed the live fights' rules (it proved since the last send to it, or a send was skipped). */
int wl3_los_net_owed(void);
void wl3_los_net_broadcast(const unsigned char *p, size_t n);
