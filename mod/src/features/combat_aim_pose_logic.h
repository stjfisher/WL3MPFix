#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "combat_phase_logic.h"

/* A player's aim pose on the other peers' copies of its character (combat_aim_pose.c, docs/COMBAT.md "A shot's timing
 * on each peer"). While a player aims in an aimed cursor mode, CursorManager.AdjustCharacterToAimPoint leans its own copy
 * out of cover with Mob.SetAimAnimation_LocalClientOnly, and nothing tells the other copies, which step out only when the
 * attack's own cover-ready step runs. The aimer's peer sends its pose here, and every other copy applies it with that
 * same game method while it has nothing to do, so the attack starts from the same pose on every copy.
 *
 * Wire, both kinds, 36 bytes little endian, netmsg reliable channel 0: 'C' 'A' version kind, u32 CombatZone netId,
 * u32 character netId, u32 seq, u8 owner slot (0 host, 1 guest A, 2 guest B), u8 what (1 pose, 2 clear), u8 state
 * (MobAnimManager.AimReadyState, the aimer's SetCoverReady answer: 1-4 for a pose, 0 for a clear), u8 0, f32 x/y/z (the
 * aim point; 0 for a clear), u32 count (combat_move_sync's count of that character's counted RPCs on the aimer's peer at
 * the send). Kind 1 (type 0x7E45, guest -> host) names its sender as the owner; kind 2 (0x7E46, host -> guests) names the
 * owner the host checked. seq is the owner's own counter. */
#define WL3_AIM_REQUEST 0x7E45u
#define WL3_AIM_SHOW 0x7E46u
#define WL3_AIM_WIRE_SIZE 36u
#define WL3_AIM_WIRE_VERSION 1u
#define WL3_AIM_KIND_REQUEST 1u
#define WL3_AIM_KIND_SHOW 2u
/* MobAnimManager.AimReadyState (dump.cs). */
#define WL3_AIM_STATE_NONE 0
#define WL3_AIM_STATE_LOW_COVER 1
#define WL3_AIM_STATE_HIGH_RIGHT 2
#define WL3_AIM_STATE_HIGH_LEFT 3
#define WL3_AIM_STATE_HIGH_BACK 4

typedef enum { WL3_AIM_POSE = 1, WL3_AIM_CLEAR = 2 } wl3_aim_what;
const char *wl3_aim_what_name(wl3_aim_what what);
typedef struct {
    uint32_t zone_id, character, seq;
    int owner;
    wl3_aim_what what;
    int state;
    float point[3];
    uint32_t count;
} wl3_aim_msg;
bool wl3_aim_msg_ok(const wl3_aim_msg *m);
bool wl3_aim_encode(unsigned char out[WL3_AIM_WIRE_SIZE], unsigned kind, const wl3_aim_msg *m);
bool wl3_aim_decode(const unsigned char *in, size_t length, unsigned kind, wl3_aim_msg *m);
/* The message predates a command this copy has run (an attack, a move, a look-at), so it is stale: this copy's count of
 * that character is past the message's, and the RPC after the message's count ran here less than WL3_MS_IN_FLIGHT_MS ago,
 * among the last WL3_MS_RECENT counted (next_ran, next_age_ms: wl3_move_sync_ran_at). That is combat_move_sync's rule
 * for its corrections (wl3_ms_on_arrival): a peer that missed RPCs (a rejoin) counts that character below the others
 * until combat_move_sync rebases it, which only a phase fight does, so a lead whose next RPC ran longer ago is such a gap
 * and doesn't refuse the message. */
bool wl3_aim_behind(uint32_t copy_count, uint32_t msg_count, bool next_ran, uint64_t next_age_ms);

/* ---- the aimer's peer ----
 * AdjustCharacterToAimPoint runs every frame the aim point moves, and MobAnimManager.aimReadyState changes only when the
 * animator enters the ready state 0.3-0.5 s later, so the send is keyed on SetCoverReady's answer instead: a pose goes
 * out at the first pre-arm after this copy's ready pose was cleared, and again when the answer changes (a tall cover's
 * side), at most once per WL3_AIM_GAP_MS. A change inside the gap is held and goes out once the gap has passed, at the
 * next pre-arm or at the aimer's own copy's next AI update (AdjustCharacterToAimPoint doesn't run for a still cursor). */
#define WL3_AIM_GAP_MS 150u
typedef struct {
    bool armed, held;
    int state, held_state;
    uint32_t zone_id;
    uint64_t sent_ms;
    float held_point[3];
} wl3_aim_sender;
typedef enum { WL3_AIM_SEND_NONE, WL3_AIM_SEND_START, WL3_AIM_SEND_CHANGE, WL3_AIM_SEND_HELD } wl3_aim_send;
const char *wl3_aim_send_name(wl3_aim_send send);
wl3_aim_send wl3_aim_prearm_due(wl3_aim_sender *s, uint32_t zone_id, int state, const float point[3], uint64_t now_ms);
bool wl3_aim_held_due(const wl3_aim_sender *s, uint32_t zone_id, uint64_t now_ms);
void wl3_aim_pose_sent(wl3_aim_sender *s, uint32_t zone_id, int state, uint64_t now_ms);
void wl3_aim_sender_cleared(wl3_aim_sender *s);

/* ---- who called: the classification of every direct caller of the methods the feature tells apart by return address,
 * ToggleAttackMode among them, which reaches SetAttackMode (a row's site is its call or jump instruction; a call returns
 * to site + 5). test_combat_aim_pose_runtime scans GameAssembly.dll for every call and jump into each target and fails
 * when one isn't a row, or a row isn't in the image. A return address no row names gets UNLISTED, which no rule treats as
 * a cancel or a switch. */
typedef enum {
    WL3_AIM_AT_CLEAR_COVER,
    WL3_AIM_AT_CLEAR_HIGH,
    WL3_AIM_AT_CLEAR_ABILITY,
    WL3_AIM_AT_SET_ATTACK_MODE,
    WL3_AIM_AT_TOGGLE_ATTACK_MODE,
    WL3_AIM_TARGETS
} wl3_aim_target;
typedef enum {
    WL3_AIM_CALLER_UNLISTED,
    WL3_AIM_CALLER_CANCEL,   /* the aim's cancel: the lean-out is cleared and a clear sent */
    /* on its way to another ability's aim: nothing is cleared or sent, as in the base game; a clear here meets the new aim's
     * re-arm a frame later, past the restore (wl3_aim_cancel_mark). */
    WL3_AIM_CALLER_SWITCH,
    WL3_AIM_CALLER_ATTACK,   /* after an attack's command, which needs the pose for its own cover-ready step */
    WL3_AIM_CALLER_SHARED,   /* part of an action or a cover change that runs on every copy */
    WL3_AIM_CALLER_UNSELECT, /* a selection change, on the selecting peer alone */
    WL3_AIM_CALLER_OTHER,    /* not an exit from an aim (entering attack mode, a selection change, a caller already handled) */
    WL3_AIM_CALLER_JUMP      /* a tail jump: the return address is its caller's caller's, which no row names */
} wl3_aim_caller;
typedef struct {
    uint32_t site;
    wl3_aim_target target;
    wl3_aim_caller caller;
    const char *in;
} wl3_aim_site_row;
extern const wl3_aim_site_row wl3_aim_site_rows[];
extern const size_t wl3_aim_site_row_count;
extern const uint32_t wl3_aim_target_rva[WL3_AIM_TARGETS];
wl3_aim_caller wl3_aim_caller_at(wl3_aim_target target, uint32_t ret_rva);
const char *wl3_aim_caller_name(wl3_aim_caller caller);

/* MobAnimManager.ClearCoverReady's caller: SHARED clears run on every copy (EnterCover, ExitCover,
 * ExitCoverReadyAnimation.Activate, and any caller no row names); UNSELECT runs on the selecting peer alone; CANCEL is the
 * aim's cancel (ClearActiveAbility's Mob.ClearHighCoverAimPosition, which tail-jumps here, or this feature's own call). */
typedef enum { WL3_AIM_CLEAR_SHARED, WL3_AIM_CLEAR_UNSELECT, WL3_AIM_CLEAR_CANCEL } wl3_aim_clear_kind;
wl3_aim_clear_kind wl3_aim_clear_kind_at(uint32_t ret_rva, bool own_cancel);
const char *wl3_aim_clear_kind_name(wl3_aim_clear_kind kind);
/* posed: the copy's aimReadyState wasn't None at the clear's entry, a pose the other copies hold too when an attack or the
 * base game's networked look-at made it. */
bool wl3_aim_clear_sends(const wl3_aim_sender *s, wl3_aim_clear_kind kind, bool posed);

/* The cancel fix. InputManager.ClearActiveAbility calls CursorManager.ClearCursor first, which clears
 * CursorManager.aiming, so its own `if (aiming) Mob.ClearHighCoverAimPosition` never runs and a cancelled aim stays
 * leaned out. Leaving a shotgun, flamethrower or rocket attack mode (InputManager.SetAttackMode(false, false, ...) from
 * ToggleAttackMode: Escape, the gamepad's B, the HUD toggle) clears only the aim's blend (MobAnimManager.ClearAiming), not
 * the lean-out. The fix clears when the cursor was aiming at the call's entry, at a CANCEL caller only: an ATTACK caller
 * keeps the pose for the attack's own cover-ready step, which would otherwise step out again (or, re-armed before the
 * animator has left its ready state, time out), and a SWITCH caller keeps it for the next ability's aim. Every SetAttackMode
 * call from ToggleAttackMode returns to the same address, so the attack mode's exit also takes toggle_ret_rva, the return
 * address of the ToggleAttackMode call it is in (0 outside one); a tail jump's is its caller's caller's, which no row
 * names. */
bool wl3_aim_cancel_clears(bool aiming_at_entry, uint32_t ret_rva);
bool wl3_aim_mode_exit_clears(bool aiming_at_entry, bool was_attack_mode, bool attacking, bool starting_attack, uint32_t ret_rva,
                              uint32_t toggle_ret_rva);

/* A clear and a re-arm before the animator has left its ready state leave it there: SetReadyStateMachine.OnStateEnter
 * doesn't run again and aimReadyState stays None, and the next attack's cover-ready step waits out its 2 s timeout (seen
 * in a run with the re-arm a frame after the clear; the same frame is inferred). The fix's own clear runs in input
 * handling, before that frame's animator pass, so a pre-arm of the same character in the same frame to the state the copy
 * held before the clear puts that state back (the answer); 0 leaves the copy as it is. A re-arm in a later frame isn't
 * covered (WL3_AIM_CALLER_SWITCH). */
typedef struct {
    bool set;
    uint32_t frame;
    int state;
} wl3_aim_cancel_mark;
int wl3_aim_restore_state(const wl3_aim_cancel_mark *mark, uint32_t frame, int answer);

/* ---- every other peer: the copy of another player's character ----
 * The newest message per character waits until that copy is settled (no action listed, not acting) at its next AI update
 * in the message's fight; a newer one replaces it, and a clear drops a waiting pose. A waiting message is also dropped
 * when the copy starts an action (anything AIBehaviour.AddAction lists), when the copy runs a counted RPC after it took
 * the message (its count passes taken_count, its count at the arrival, so a gap wl3_aim_behind let through doesn't drop
 * it) and at its fight's end. A clear this copy's own code makes doesn't drop it: such a clear belongs to an action that
 * was already running when the message came, which the aimer's copy finished before it aimed (the count check drops a
 * message from before an action the copy ran after it). A pose isn't applied within WL3_AIM_HOLD_FRAMES
 * frames of that copy's last clear, so the animator can leave its ready state first (above). **Unverified**: the hold's
 * size. One pass with the bool down isn't enough (a run with a clear in input handling and the re-arm a frame later), and
 * that run's receivers didn't time out, which is consistent with 2 frames after a clear at an AI update but doesn't
 * establish it; nor is the frame order (netmsg handlers in LateUpdate, the AI in Update) checked against this game's
 * loop. */
#define WL3_AIM_HOLD_FRAMES 2u
typedef struct {
    bool pending;
    wl3_aim_msg msg;
    uint64_t arrived_ms;
    bool cleared;
    uint32_t cleared_frame, taken_count;
} wl3_aim_copy;
typedef enum { WL3_AIM_ARRIVED, WL3_AIM_ARRIVED_REPLACING, WL3_AIM_ARRIVED_CLEARING } wl3_aim_arrival;
wl3_aim_arrival wl3_aim_on_arrival(wl3_aim_copy *c, const wl3_aim_msg *m, uint32_t copy_count, uint64_t now_ms);
typedef enum { WL3_AIM_DROP_ACTION, WL3_AIM_DROP_CLEAR_ARRIVED, WL3_AIM_DROP_FIGHT_END, WL3_AIM_DROP_OTHER_FIGHT, WL3_AIM_DROP_BEHIND, WL3_AIM_DROPS } wl3_aim_drop;
const char *wl3_aim_drop_name(wl3_aim_drop why);
bool wl3_aim_on_action(wl3_aim_copy *c);
bool wl3_aim_on_fight_end(wl3_aim_copy *c);
void wl3_aim_on_local_clear(wl3_aim_copy *c, uint32_t frame);
typedef struct {
    bool settled;
    uint32_t zone_id, frame, count;
} wl3_aim_copy_facts;
typedef enum { WL3_AIM_STEP_NONE, WL3_AIM_STEP_WAIT, WL3_AIM_STEP_HOLD, WL3_AIM_STEP_APPLY, WL3_AIM_STEP_DROP } wl3_aim_step_verdict;
typedef struct {
    wl3_aim_step_verdict verdict;
    wl3_aim_drop why;
    wl3_aim_msg msg;
    uint64_t waited_ms;
} wl3_aim_step;
wl3_aim_step wl3_aim_copy_step(wl3_aim_copy *c, const wl3_aim_copy_facts *f, uint64_t now_ms);

/* ---- the host's and every guest's checks ---- */
typedef enum {
    WL3_AIM_ACCEPT,
    WL3_AIM_NOT_PLAYER,
    WL3_AIM_FORGED,
    WL3_AIM_OWN,
    WL3_AIM_NO_CHARACTER,
    WL3_AIM_NOT_OWNERS,
    WL3_AIM_NOT_IN_FIGHT,
    WL3_AIM_STALE,
    WL3_AIM_BEHIND,
    WL3_AIM_VERDICTS
} wl3_aim_verdict;
const char *wl3_aim_verdict_name(wl3_aim_verdict verdict);
typedef struct {
    bool found;
    int faction;
    uint32_t zone_id, count;
    bool next_ran; /* the RPC after the message's count ran here, next_age_ms ago (wl3_aim_behind) */
    uint64_t next_age_ms;
} wl3_aim_character;
/* A guest's counter starts each session from the tick count, so a guest that rejoins mid-fight reads newer. */
typedef struct {
    uint32_t zone_id[WL3_PHASE_SLOTS], seq[WL3_PHASE_SLOTS];
} wl3_aim_seen;
wl3_aim_verdict wl3_aim_host_judge(const wl3_aim_seen *seen, int sender, const wl3_aim_character *c, const wl3_aim_msg *m);
wl3_aim_verdict wl3_aim_peer_judge(const wl3_aim_seen *seen, int local, const wl3_aim_character *c, const wl3_aim_msg *m);
void wl3_aim_record(wl3_aim_seen *seen, const wl3_aim_msg *m);
typedef enum { WL3_AIM_TO_HOST, WL3_AIM_TO_ALL_GUESTS, WL3_AIM_TO_OTHER_GUESTS } wl3_aim_route;
wl3_aim_route wl3_aim_route_for(bool host, int owner, int local);

/* ---- per-fight counts ----
 * A small book keyed by the fight, as combat_move_sync keeps: a fight's line is written once, at the first party
 * character's Pc.EndCombat_Client there; its events in the WL3_AIM_LATE_MS after that are counted as late (a teardown's
 * other characters, a message in flight) and written with its eviction or the session's end, and a later event starts
 * a new record (another fight in that zone). */
#define WL3_AIM_FIGHTS 4u
#define WL3_AIM_LATE_MS 5000u
typedef enum { WL3_AIM_REFUSE_NOT_IN_COVER, WL3_AIM_REFUSE_CANNOT_AIM, WL3_AIM_REFUSE_CALL, WL3_AIM_REFUSALS } wl3_aim_refusal;
const char *wl3_aim_refusal_name(wl3_aim_refusal why);
typedef struct {
    uint32_t zone_id;
    bool written;
    uint64_t last_ms, written_ms;
    unsigned late;
    unsigned poses_sent, clears_sent, held, held_sent, send_failed, cancels, mode_cancels, restored;
    unsigned received, relayed, relay_failed, replaced;
    unsigned applied_poses, applied_clears, refused_at_apply[WL3_AIM_REFUSALS];
    unsigned dropped[WL3_AIM_DROPS], refused[WL3_AIM_VERDICTS];
} wl3_aim_stats;
typedef struct {
    wl3_aim_stats fight[WL3_AIM_FIGHTS];
} wl3_aim_stats_book;
bool wl3_aim_stats_any(const wl3_aim_stats *s);
/* The open counts of zone_id's fight, NULL for zone_id 0 and for a fight whose line was written (its late count rises).
 * A record moved out to make room, or a written fight's record past WL3_AIM_LATE_MS, goes to *flushed first (zone_id 0
 * when none). */
wl3_aim_stats *wl3_aim_stats_for(wl3_aim_stats_book *b, uint32_t zone_id, uint64_t now_ms, wl3_aim_stats *flushed);
/* The fight's end: its counts go to *out to be written, once (false for a fight already written or never seen). */
bool wl3_aim_stats_end(wl3_aim_stats_book *b, uint32_t zone_id, uint64_t now_ms, wl3_aim_stats *out);
