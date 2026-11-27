#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* The end-of-move correction and the AP push in a shared player phase (docs/COMBAT.md, "Shared player turns"): their
 * wire, their rules and the per-character state machine every peer runs, with no game calls. */

#define WL3_MS_MESSAGE 0x7E44u
#define WL3_MS_WIRE 36u
#define WL3_MS_VERSION 2u
#define WL3_MS_KIND_CORRECTION 1u
#define WL3_MS_KIND_POSITION 2u
#define WL3_MS_KIND_AP 3u
/* Long enough for an interaction or a conversation's walk to finish before the copy is idle. */
#define WL3_MS_PENDING_MS 30000u
#define WL3_MS_HOLD_MS 10000u
/* Mob.DoMobUpdates' drift check runs 2 s after its last run; this is that plus a margin. */
#define WL3_MS_STICK_MS 2500u
#define WL3_MS_SAME_SQUARE 0.05f
#define WL3_MS_FIGHTS 4u
/* The host's own client runs an RPC within frames of the server's send, so a guest still ahead by one it ran longer ago
 * than this is ahead for another reason (a count the session reset didn't clear). */
#define WL3_MS_IN_FLIGHT_MS 1000u
#define WL3_MS_RECENT 8u
/* A reload's coroutine lists its action one frame after the RPC on a free character (the rc15 host log: "first action
 * after 1 frames" for all 57 guest reloads). The AI update runs before the coroutine's poll in a frame, so the action is
 * added once one settled frame is counted; four settled frames end the wait for one that lists nothing, which leaves
 * that add two frames to spare. */
#define WL3_MS_LATE_FRAMES 4u

typedef struct {
    uint8_t kind;
    uint32_t zone_id, phase, character, count;
    float pos[3];
    int16_t ap;
} wl3_ms_wire;
size_t wl3_ms_encode(unsigned char out[WL3_MS_WIRE], const wl3_ms_wire *w);
bool wl3_ms_decode(const unsigned char *in, size_t len, wl3_ms_wire *w);
/* UNET's NetworkReader.ReadPackedUInt32 at data[pos]: the bytes it reads, 0 when they would run past length. */
size_t wl3_ms_read_packed(const unsigned char *data, size_t length, size_t pos, uint32_t *value);

typedef enum {
    WL3_MS_RPC_COMMAND = 1u,
    WL3_MS_RPC_MOVE = 2u, /* LocalPlayerPartyInput.RpcMove: any party move, the drift check's walk-back included */
    WL3_MS_RPC_TURN_START = 4u,
    WL3_MS_RPC_TURN_END = 8u,
    WL3_MS_RPC_FIGHT = 16u,
    WL3_MS_RPC_AP = 32u,
    WL3_MS_RPC_STATE = 64u,
    WL3_MS_RPC_GRID = 128u
} wl3_ms_rpc_kind;
typedef enum { WL3_MS_CAUSE_COMMAND, WL3_MS_CAUSE_TURN, WL3_MS_CAUSE_AP, WL3_MS_CAUSE_STATE, WL3_MS_CAUSE_GRID, WL3_MS_CAUSE_OTHER, WL3_MS_CAUSES } wl3_ms_cause;
wl3_ms_cause wl3_ms_cause_of(unsigned kinds);
const char *wl3_ms_cause_name(wl3_ms_cause cause);
typedef enum {
    WL3_MS_CLASS_MOVE,
    WL3_MS_CLASS_CAR,
    WL3_MS_CLASS_MELEE,
    WL3_MS_CLASS_INTERACT,
    WL3_MS_CLASS_TURN_END,
    WL3_MS_CLASS_OTHER,
    WL3_MS_CLASSES
} wl3_ms_class;
const char *wl3_ms_class_name(wl3_ms_class c);

typedef enum { WL3_MS_ON_NETWORK_AI, WL3_MS_ON_MOB, WL3_MS_ON_ARGUMENT } wl3_ms_subject;
/* What a command RPC's body lists: an AIAction_Attack (through AIBehaviour_Base.CommandAbilityAttack or
 * CommandAbilityAreaAttack), or an action a coroutine lists on a later frame (AIBehaviour_Base.CommandReload's
 * TryStartReload). */
typedef enum { WL3_MS_LISTS_OTHER, WL3_MS_LISTS_ATTACK, WL3_MS_LISTS_LATER } wl3_ms_lists;
typedef struct {
    const char *klass, *rpc;
    uint32_t rva;
    wl3_ms_rpc_kind kind;
    wl3_ms_class starts;
    wl3_ms_subject subject;
    uint8_t skip;  /* WL3_MS_ON_ARGUMENT: the serialized bytes before the character's GameObject */
    bool net_echo; /* net_echo hooks this invoker and reports it to its observer; this feature hooks every other row */
    wl3_ms_lists lists;
} wl3_ms_counted_rpc;
extern const wl3_ms_counted_rpc wl3_ms_counted[];
extern const size_t wl3_ms_counted_count;

/* ---- the per-character record ---- */
typedef struct {
    bool armed, position_only, rearm;
    uint32_t count;
    uintptr_t zone;
    uint32_t zone_id, phase;
    uint64_t armed_ms;
    wl3_ms_class klass;
} wl3_ms_pending;
typedef struct {
    bool set;
    uintptr_t zone;
    uint32_t zone_id, phase;
} wl3_ms_phase_walk;
typedef struct {
    bool held, down;
    uint32_t expect;
    wl3_ms_wire w;
    uint64_t arrived_ms;
} wl3_ms_held;
typedef enum { WL3_MS_PEER_WAIT, WL3_MS_PEER_APPLY, WL3_MS_PEER_NEWER, WL3_MS_PEER_LEFT, WL3_MS_PEER_TIMEOUT } wl3_ms_peer_verdict;
typedef struct {
    bool armed;
    wl3_ms_peer_verdict why;
    wl3_ms_cause cause;
    uint32_t zone_id, phase;
    float pos[3];
    uint64_t since_ms;
} wl3_ms_measure;
typedef struct {
    bool on, moved_again;
    uint32_t count, zone_id, phase;
    float pos[3];
    uint64_t due_ms;
} wl3_ms_stick;
typedef struct {
    uint32_t count;
    uint64_t ms;
} wl3_ms_ran;
typedef struct {
    bool armed;
    uintptr_t zone;
    uint32_t zone_id, phase;
    uint64_t armed_ms;
} wl3_ms_ap_due;
typedef struct {
    bool held, waited;
    wl3_ms_wire w;
    uint64_t arrived_ms;
} wl3_ms_ap_value;
typedef struct {
    bool on;
    uint32_t last_frame;
    unsigned quiet;
} wl3_ms_late_add;
typedef struct {
    uint32_t count;
    wl3_ms_ran ran[WL3_MS_RECENT]; /* the last counted RPCs here, by count % WL3_MS_RECENT */
    wl3_ms_class starts;
    wl3_ms_late_add late;
    /* host */
    wl3_ms_pending pending;
    wl3_ms_phase_walk walked_in_phase, after_turn_end;
    wl3_ms_ap_due ap_due;
    /* guests */
    wl3_ms_held held;
    unsigned held_kinds;
    bool warped;
    wl3_ms_measure measure;
    wl3_ms_stick stick;
    wl3_ms_ap_value ap_held;
    uint32_t ap_taken_count;
} wl3_ms_record;
bool wl3_ms_busy(const wl3_ms_record *r);

/* ---- transitions ---- */
typedef struct {
    bool armed, replaced, rearm;
    wl3_ms_pending was;
} wl3_ms_arm;
/* in_phase, zone_id and phase: read only on the host, for a command that starts a path; standing: only on the host. */
typedef struct {
    bool host, in_phase, standing;
    uintptr_t zone;
    uint32_t zone_id, phase;
    uint64_t now_ms;
} wl3_ms_count_facts;
/* A counted RPC ran here for the character, before its body. On the host, after a turn's end for a character whose copy
 * walked in that fight's phase, the turn's end and every counted RPC up to the next turn's start (the end's own Prepare
 * attack among them, which may still be in flight to the host's own client when a correction is sent) arm a
 * position-only correction for a standing copy, replacing an armed one; a fight's start or end closes that without one.
 * On every peer a fight's start or end also ends a late add's wait (wl3_ms_late_add_step). */
wl3_ms_arm wl3_ms_on_counted(wl3_ms_record *r, wl3_ms_rpc_kind kind, wl3_ms_class starts, const wl3_ms_count_facts *f);
/* The host's copy runs another AI than AIBehaviour_PcCombat (a companion gone rogue), whose update never sends: the armed
 * correction is dropped and the turn-end window closed. Returns the dropped one (armed false when none). */
wl3_ms_pending wl3_ms_on_other_ai(wl3_ms_record *r);
wl3_ms_pending wl3_ms_disarm(wl3_ms_record *r);

/* other_ai: read only on the host in a phase fight. */
typedef struct {
    bool host, car, in_phase, other_ai;
    uintptr_t zone;
    uint32_t zone_id, phase;
    uint64_t now_ms;
} wl3_ms_path_facts;
typedef enum { WL3_MS_PATH_GUEST, WL3_MS_PATH_NO_PHASE, WL3_MS_PATH_OTHER_AI, WL3_MS_PATH_ARMED } wl3_ms_path_verdict;
typedef struct {
    wl3_ms_path_verdict verdict;
    wl3_ms_class klass;
    wl3_ms_arm arm;
} wl3_ms_path_outcome;
wl3_ms_path_outcome wl3_ms_on_path_end(wl3_ms_record *r, const wl3_ms_path_facts *f);

/* has_position and position: read only when the copy is idle. */
typedef struct {
    uint32_t count;
    bool idle, standing, in_fight, has_position;
    uintptr_t zone;
    float position[3];
    int ap;
    uint64_t now_ms;
} wl3_ms_host_facts;
typedef enum {
    WL3_MS_HOST_WAIT,
    WL3_MS_HOST_SEND,
    WL3_MS_HOST_SUPERSEDED,
    WL3_MS_HOST_DOWN,
    WL3_MS_HOST_LEFT,
    WL3_MS_HOST_NO_SQUARE,
    WL3_MS_HOST_TIMEOUT
} wl3_ms_host_verdict;
const char *wl3_ms_host_verdict_name(wl3_ms_host_verdict v);
wl3_ms_host_verdict wl3_ms_host_due(const wl3_ms_pending *p, const wl3_ms_host_facts *f);
typedef struct {
    wl3_ms_host_verdict verdict;
    wl3_ms_pending was;
    wl3_ms_wire w; /* WL3_MS_HOST_SEND */
} wl3_ms_host_outcome;
wl3_ms_host_outcome wl3_ms_host_step(wl3_ms_record *r, const wl3_ms_host_facts *f, uint32_t character);

typedef enum { WL3_MS_ARRIVE_MATCH, WL3_MS_ARRIVE_STALE, WL3_MS_ARRIVE_REBASE } wl3_ms_arrival;
/* Within one host session everything the host sent before the correction has arrived before it (one reliable channel),
 * so a count below the message's means RPCs this peer never got (a rejoin), and one above it a newer RPC that reached
 * the copy first. */
wl3_ms_arrival wl3_ms_peer_arrive(uint32_t count_here, uint32_t message_count);
typedef enum { WL3_MS_ARRIVAL_HELD, WL3_MS_ARRIVAL_STALE, WL3_MS_ARRIVAL_WARPED } wl3_ms_arrival_verdict;
typedef struct {
    wl3_ms_arrival_verdict verdict;
    bool rebased, down, replaced;
    bool ahead_kept; /* down: the RPC after the message's count is among the last WL3_MS_RECENT here, ahead_ms ago */
    uint32_t count_before, replaced_count, replaced_zone_id, replaced_phase;
    uint64_t ahead_ms;
} wl3_ms_arrival_outcome;
/* A guest is ahead legitimately only by RPCs still in flight to the host's own client, so a stale correction whose
 * next RPC here ran WL3_MS_IN_FLIGHT_MS ago or more, or isn't among the last WL3_MS_RECENT, is held to rebase the count
 * down. */
wl3_ms_arrival_outcome wl3_ms_on_arrival(wl3_ms_record *r, const wl3_ms_wire *w, uint64_t now_ms);

typedef struct {
    uint32_t count;
    bool idle, in_fight;
    uint64_t now_ms;
} wl3_ms_peer_facts;
const char *wl3_ms_peer_verdict_name(wl3_ms_peer_verdict v);
wl3_ms_peer_verdict wl3_ms_peer_due(const wl3_ms_held *h, const wl3_ms_peer_facts *f);
typedef struct {
    wl3_ms_peer_verdict verdict;
    wl3_ms_held was;
    wl3_ms_cause cause; /* WL3_MS_PEER_NEWER */
    bool rebased_down;
    uint32_t count_before;
} wl3_ms_peer_outcome;
wl3_ms_peer_outcome wl3_ms_guest_step(wl3_ms_record *r, const wl3_ms_peer_facts *f);
/* A guest at its copy's fight's end (Mob.RpcEndCombat, counted before its body, while the copy still stands in that
 * fight): no combat update follows, so the held correction is dropped there as having left combat, with its
 * measurement. */
wl3_ms_peer_outcome wl3_ms_on_fight_end(wl3_ms_record *r, uint64_t now_ms);
/* now: the copy stands still. */
bool wl3_ms_measure_take(wl3_ms_record *r, bool now, wl3_ms_measure *out);
bool wl3_ms_open_in_fight(const wl3_ms_record *r, uint32_t zone_id);

typedef struct {
    bool move, redraw;
    int ap_delta;
} wl3_ms_apply;
/* No redraw for a lowering: Pc.RemoveActionPoints redraws the range itself. */
wl3_ms_apply wl3_ms_plan_apply(const wl3_ms_wire *w, float square_distance, int ap_here);
bool wl3_ms_same_square(float distance);
void wl3_ms_on_applied(wl3_ms_record *r, const wl3_ms_wire *w, uint64_t now_ms);
bool wl3_ms_stick_due(const wl3_ms_record *r, uint64_t now_ms);
typedef enum { WL3_MS_STUCK, WL3_MS_UNSTUCK, WL3_MS_COUNTED_SINCE, WL3_MS_MOVED_AGAIN, WL3_MS_STICK_UNKNOWN } wl3_ms_stick_verdict;
wl3_ms_stick_verdict wl3_ms_stick_end(wl3_ms_record *r, bool has_position, float distance);

typedef enum { WL3_MS_WARP_NOTHING, WL3_MS_WARP_DROPPED_ARMED, WL3_MS_WARP_DROPPED_HELD } wl3_ms_warp_verdict;
typedef struct {
    wl3_ms_warp_verdict verdict;
    wl3_ms_pending pending;
    wl3_ms_held held;
} wl3_ms_warp_outcome;
/* A scripted warp isn't counted (it has no send site the host could classify), so it invalidates: the host's armed
 * correction, a guest's held one and any that arrives before the next counted RPC. */
wl3_ms_warp_outcome wl3_ms_on_scripted_warp(wl3_ms_record *r, bool host);

typedef struct {
    bool pending_dropped, held_dropped;
    wl3_ms_pending pending;
    wl3_ms_held held;
} wl3_ms_expiry;
/* The bounds for a copy whose AI stops updating (downed, out of combat). */
wl3_ms_expiry wl3_ms_expire(wl3_ms_record *r, uint64_t now_ms);
/* The host's armed AP push ends WL3_MS_PENDING_MS after its last arm; a guest's held push has no bound, as the host
 * pushes again after the character's next counted RPC. Returns the dropped one (armed false when none). */
wl3_ms_ap_due wl3_ms_ap_expire(wl3_ms_record *r, uint64_t now_ms);

/* ---- the AP push ----
 * The host owns every character's AP in a phase fight. After each counted RPC for a character whose copy stands in a
 * fight whose phase runs on the host (a fight's start and end excepted), the host arms a push; at that copy's next
 * settled update (no action listed, or only an activated ambush, which has paid, and no reload still to be listed:
 * wl3_ms_late_add_step) it sends the copy's AP with the count at the send. A guest keeps only the newest push per character
 * and applies it once its own copy is settled in that fight at the push's count: everything the host counted before the
 * send arrived before it on the same ordered channel, so a matching copy has charged every action those RPCs started. A
 * count ahead of the push's waits: the host arms again for the RPC that put it ahead, so the next push replaces this
 * one. A count behind is a guest that missed RPCs, which takes the push's count as a correction does. */
typedef enum { WL3_MS_AP_NO_ARM, WL3_MS_AP_ARMED, WL3_MS_AP_REARMED } wl3_ms_ap_arm_verdict;
/* other_ai: read only for a record whose push isn't armed (a companion gone rogue runs another AI, whose update doesn't
 * send). */
typedef struct {
    bool host, in_phase, standing, other_ai;
    wl3_ms_rpc_kind kind;
    uintptr_t zone;
    uint32_t zone_id, phase;
    uint64_t now_ms;
} wl3_ms_ap_arm_facts;
wl3_ms_ap_arm_verdict wl3_ms_ap_on_counted(wl3_ms_record *r, const wl3_ms_ap_arm_facts *f);
/* A counted WL3_MS_LISTS_LATER RPC ran on this peer in that frame, for a copy in a fight: TryStartReload yields a frame,
 * and then waits while the newest listed action is a move, before it lists AIAction_Reload. */
void wl3_ms_late_add_started(wl3_ms_record *r, uint32_t frame);
typedef struct {
    uint32_t frame;
    bool listed, list_settled;
} wl3_ms_late_add_facts;
/* At an AI update: steps a late add's wait and returns whether the copy is settled for an AP push, list_settled with no
 * late add still to come. The wait ends once its action is listed (listed) or once the list has stayed settled through
 * WL3_MS_LATE_FRAMES consecutive frames after its RPC's (a weapon that isn't ranged lists nothing). Another counted RPC
 * leaves it on: one that runs between the RPC and the add (a look-at) would otherwise let a push out before the add. */
bool wl3_ms_late_add_step(wl3_ms_record *r, const wl3_ms_late_add_facts *f);
typedef struct {
    bool settled, standing, in_fight;
    uintptr_t zone;
    int ap;
    uint32_t count;
    uint64_t now_ms;
} wl3_ms_ap_host_facts;
typedef enum { WL3_MS_AP_WAIT, WL3_MS_AP_SEND, WL3_MS_AP_DOWN, WL3_MS_AP_LEFT, WL3_MS_AP_TIMEOUT } wl3_ms_ap_host_verdict;
const char *wl3_ms_ap_host_verdict_name(wl3_ms_ap_host_verdict v);
typedef struct {
    wl3_ms_ap_host_verdict verdict;
    wl3_ms_ap_due was;
    wl3_ms_wire w; /* WL3_MS_AP_SEND */
} wl3_ms_ap_host_outcome;
wl3_ms_ap_host_outcome wl3_ms_ap_host_step(wl3_ms_record *r, const wl3_ms_ap_host_facts *f, uint32_t character);
typedef struct {
    bool rebased, replaced;
    uint32_t count_before;
    wl3_ms_wire was; /* replaced */
} wl3_ms_ap_arrival;
wl3_ms_ap_arrival wl3_ms_ap_on_arrival(wl3_ms_record *r, const wl3_ms_wire *w, uint64_t now_ms);
typedef struct {
    uint32_t count, zone_id;
    bool settled, in_fight;
} wl3_ms_ap_peer_facts;
typedef enum { WL3_MS_AP_PEER_NONE, WL3_MS_AP_PEER_SETTLING, WL3_MS_AP_PEER_COUNT, WL3_MS_AP_PEER_FIGHT, WL3_MS_AP_PEER_APPLY } wl3_ms_ap_peer_verdict;
typedef struct {
    wl3_ms_ap_peer_verdict verdict;
    bool first_wait; /* WL3_MS_AP_PEER_COUNT */
    wl3_ms_ap_value was;
} wl3_ms_ap_peer_outcome;
/* APPLY also makes the push's count the record's ap_taken_count before the shell sets the AP, so an Auto End Turn that
 * the push's own lowering runs (Pc.RemoveActionPoints) already finds this copy's AP answered by the host. */
wl3_ms_ap_peer_outcome wl3_ms_ap_guest_step(wl3_ms_record *r, const wl3_ms_ap_peer_facts *f);
/* The copy's fight ends (Mob.RpcEndCombat, before its body): neither push applies outside the fight, so the host
 * disarms its push and a guest drops its held one. Each returns the one it ended (armed or held false when none). */
wl3_ms_ap_due wl3_ms_ap_disarm(wl3_ms_record *r);
wl3_ms_ap_value wl3_ms_ap_drop_held(wl3_ms_record *r);

/* ---- per-fight counts ---- */
typedef struct {
    uint32_t zone_id, phase;
    uint64_t last_ms;
    unsigned armed[WL3_MS_CLASSES], sent, superseded, host_dropped, send_failed, other_ai;
    unsigned received, fired, own_fired, turn_end_fired, ap_only, agreed, stale, rebased, rebased_down, apply_failed;
    unsigned newer[WL3_MS_CAUSES], warped, left, timeout, switched_off, replaced, left_off, unsticky, moved_again, late;
    uint64_t longest_hold_ms;
    unsigned ap_sent, ap_dropped, ap_received, ap_applied, ap_agreed, ap_failed, ap_replaced, ap_left, ap_switched_off;
} wl3_ms_stats;
typedef struct {
    wl3_ms_stats fight[WL3_MS_FIGHTS];
} wl3_ms_stats_book;
/* The counts of that fight's phase, NULL for zone_id 0. Counts kept for an earlier phase of the fight, or for the fight
 * seen least recently when every slot is taken, are moved to *flushed first (its zone_id 0 when none). An event of an
 * earlier phase than the slot's sets *late and returns the slot unchanged. */
wl3_ms_stats *wl3_ms_stats_for(wl3_ms_stats_book *b, uint32_t zone_id, uint32_t phase, uint64_t now_ms, wl3_ms_stats *flushed, bool *late);
bool wl3_ms_stats_quiet(const wl3_ms_stats *s, bool phase_runs, uint64_t now_ms);
bool wl3_ms_stats_host_events(const wl3_ms_stats *s);
/* Each correction a guest received in that phase ends in exactly one outcome field, or is still held when the line is
 * written (its outcome then lands in a later line as late), so received equals this sum. */
unsigned wl3_ms_stats_outcomes(const wl3_ms_stats *s, unsigned still_held);
/* The same for the AP pushes a guest received in that phase. */
unsigned wl3_ms_stats_ap_outcomes(const wl3_ms_stats *s, unsigned still_held);
