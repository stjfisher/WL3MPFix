#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "log_cap.h"

/* EnterCoverReadyAnimation waits for MobAnimManager.aimReadyState to reach the state SetCoverReady asked for, and
 * ExitCoverReadyAnimation for None after ClearCoverReady. Activate completes the action at once when the two are already
 * equal. Otherwise IsComplete completes it in its first call that finds them equal, setting delayExiting with complete, or
 * once more than its 2 s timeout has passed since Activate, without delayExiting. complete is tested first, so the 0.1 s
 * exit delay after a match never runs. */
typedef enum { WL3_SHOT_ENTER_COVER_READY, WL3_SHOT_EXIT_COVER_READY } wl3_shot_cover_kind;
typedef enum { WL3_SHOT_OPEN, WL3_SHOT_MATCHED_AT_START, WL3_SHOT_MATCHED, WL3_SHOT_TIMED_OUT } wl3_shot_outcome;
wl3_shot_outcome wl3_shot_after_activate(bool complete);
wl3_shot_outcome wl3_shot_after_check(bool complete_before, bool complete_after, bool delay_exiting_after);
const char *wl3_shot_cover_kind_name(wl3_shot_cover_kind kind);
const char *wl3_shot_outcome_name(wl3_shot_outcome outcome);
/* MobAnimManager.AimReadyState and Cover.CoverType (dump.cs); NULL for a value outside the enum. */
const char *wl3_shot_aim_state_name(int state);
const char *wl3_shot_cover_name(int type);

/* AnimatorCullingMode and Mob.CombatActionState (dump.cs); NULL for a value outside the enum. */
const char *wl3_shot_cull_name(int mode);
const char *wl3_shot_action_state_name(int state);

/* Each read that failed (no object, an unbound method, a throw) is unknown: -1 for an int or a bool, known false for a
 * float or a layer. */
#define WL3_SHOT_LAYERS 4u
typedef struct {
    bool known;
    float value;
} wl3_shot_float;
typedef struct {
    bool known;
    int32_t short_name_hash;
    float normalized_time;
    bool transition;
} wl3_shot_layer;
typedef enum {
    WL3_SHOT_PARAM_COVER_READY,
    WL3_SHOT_PARAM_COVER_BACK_READY,
    WL3_SHOT_PARAM_HIGH_COVER,
    WL3_SHOT_PARAM_CROUCH,
    WL3_SHOT_PARAM_COMBAT_CROUCH,
    WL3_SHOT_PARAM_RELOAD,
    WL3_SHOT_PARAMS
} wl3_shot_param;
const char *wl3_shot_param_name(wl3_shot_param param);
typedef struct {
    int layer_count;
    wl3_shot_layer layer[WL3_SHOT_LAYERS];
    int param[WL3_SHOT_PARAMS];
    wl3_shot_float param_cover_direction;
    int code_high_cover, code_crouch, code_is_crouched;
    wl3_shot_float code_cover_direction;
} wl3_shot_anim;
void wl3_shot_anim_unread(wl3_shot_anim *a);
typedef enum { WL3_SHOT_FROZEN_UNKNOWN, WL3_SHOT_FROZEN_NO, WL3_SHOT_FROZEN_YES } wl3_shot_frozen;
wl3_shot_frozen wl3_shot_frozen_of(const wl3_shot_anim *start, const wl3_shot_anim *end, bool waited);

/* A cover-ready step's start. aim_start and anim are read before its Activate; cull, visible and renderers are -1
 * unread, and counted is false where OnStateEnter writes couldn't be counted into enters.
 * A start ends at its completion or when the character's next step or attack starts, so a character has one start at
 * most. A Clear drops a waiting step's action without completing it, so a start also stops counting entries
 * WL3_SHOT_STEP_OPEN_MS after it began: a running step completes in its IsComplete within the game's 2 s timeout. Past
 * the table's size the oldest start gives way. */
#define WL3_SHOT_COVERS 16u
#define WL3_SHOT_STEP_OPEN_MS 5000u
typedef struct {
    uintptr_t action, mob;
    uint64_t began_ms;
    int cover, aim_start;
    int cull, visible, renderers;
    bool counted;
    unsigned enters;
    wl3_shot_anim anim;
} wl3_shot_cover_start;
typedef struct {
    wl3_shot_cover_start s[WL3_SHOT_COVERS];
    unsigned next;
} wl3_shot_covers;
void wl3_shot_cover_began(wl3_shot_covers *t, const wl3_shot_cover_start *start);
void wl3_shot_cover_forget(wl3_shot_covers *t, uintptr_t action);
void wl3_shot_cover_forget_mob(wl3_shot_covers *t, uintptr_t mob);
bool wl3_shot_cover_take(wl3_shot_covers *t, uintptr_t action, wl3_shot_cover_start *out);
bool wl3_shot_cover_entered(wl3_shot_covers *t, uintptr_t mob, uint64_t now_ms, uint64_t *began_ms);

/* A reading of the camera's framing-wait clock (wl3_combat_phase_camera_framing_wait_ms); known is false where it can't be
 * read. */
typedef struct {
    bool known;
    uint64_t ms;
} wl3_shot_wait_clock;

/* Each player character's latest attack on this peer, keyed by its mob and net id (a mob destroyed and its address
 * reused is another character): when it was added to the character's actions (AIBehaviour.AddAction, as the attack's RPC
 * arrives), when it began (AIAction_Attack.Activate), its fire events (Mob.ExecuteAttack, one per shot) and the bullets
 * that arrived for it (Mob.RpcFireBullet). The events count from the addition, so a bullet that comes before this peer's
 * copy starts the attack is still its first, or from the start when no addition was seen.
 * again: the action had activated before (a newer action deactivated it in between), which keeps the start this table
 * has for that action; a new action at a reused address isn't again. held: combat_queue reported, at the addition, that
 * a held command issued it. uncommanded: AIAction_Attack.ambushAttack or isScripted is set. framing_skipped:
 * combat_phase_camera's no-wait rule answered one of this action's get_IsFramingFinished calls done while this peer's
 * camera was still framing (wl3_combat_phase_camera_set_skip_observer). stepped: the character's latest
 * EnterCoverReady step that completed after the attack's addition, or, with no addition seen, after the character's
 * previous attack's latest fire event (the step runs before the attack's start), with its outcome and, when timed, ms. */
#define WL3_SHOT_MOBS 16u
typedef struct {
    uintptr_t mob, action;
    uint32_t net;
    bool added, began, fired, held, uncommanded, framing_skipped;
    uint64_t added_ms, began_ms, fired_ms;
    wl3_shot_wait_clock wait_at_start;
    unsigned shots, bullets;
    bool stepped, step_timed;
    wl3_shot_outcome step;
    uint64_t step_ms, stepped_at_ms;
} wl3_shot_attack;
typedef struct {
    wl3_shot_attack a[WL3_SHOT_MOBS];
    unsigned next;
} wl3_shot_attacks;
void wl3_shot_attack_added(wl3_shot_attacks *t, uintptr_t mob, uint32_t net, uintptr_t action, bool held, bool uncommanded, uint64_t now_ms);
void wl3_shot_attack_began(wl3_shot_attacks *t, uintptr_t mob, uint32_t net, uintptr_t action, bool again, bool uncommanded, uint64_t now_ms,
                           wl3_shot_wait_clock wait);
void wl3_shot_attack_framing_skipped(wl3_shot_attacks *t, uintptr_t mob, uint32_t net, uintptr_t action);
void wl3_shot_attack_stepped(wl3_shot_attacks *t, uintptr_t mob, uint32_t net, wl3_shot_outcome outcome, bool timed, uint64_t ms, uint64_t now_ms);
/* Each since_*_ms counts only with its flag; since_fired_ms is from the latest fire event. framing_wait_ms (fire events):
 * how long the camera's framing-wait clock ran between the attack's start and this event, with waited when both readings
 * were known. */
typedef struct {
    unsigned number;
    bool added, began, fired, waited, held, uncommanded, framing_skipped;
    uint64_t since_added_ms, since_began_ms, since_fired_ms, framing_wait_ms;
    bool stepped, step_timed;
    wl3_shot_outcome step;
    uint64_t step_ms;
} wl3_shot_event;
wl3_shot_event wl3_shot_fired(wl3_shot_attacks *t, uintptr_t mob, uint32_t net, uint64_t now_ms, wl3_shot_wait_clock wait);
wl3_shot_event wl3_shot_bullet(wl3_shot_attacks *t, uintptr_t mob, uint32_t net, uint64_t now_ms);
#define WL3_SHOT_LATE_BULLET_MS 500u
bool wl3_shot_fire_at_info(wl3_shot_event e);
bool wl3_shot_bullet_at_info(wl3_shot_event e);

/* ms is valid only when timed (a start seen here); an aim-ready state below 0 (no MobAnimManager) is written "?". count
 * (fire lines only): the combat_queue issue count, 0 when this peer has none, written only for a held attack that isn't
 * uncommanded. dropped: lines of the kind the rate limit dropped just before this one.
 * The probe's fields come after dropped. A cover line's start is NULL for a step whose start wasn't seen here (every
 * start field "?"), and its end, like a fire line's pose, NULL where nothing was read. */
typedef struct {
    uint32_t net;
    int owner, local;
    wl3_shot_cover_kind kind;
    wl3_shot_outcome outcome;
    bool timed;
    uint64_t ms;
    int cover, expected, aim;
    unsigned dropped;
    const wl3_shot_cover_start *start;
    const wl3_shot_anim *end;
} wl3_shot_cover_line;
typedef struct {
    uint32_t net;
    int owner, local;
    wl3_shot_event event;
    uint32_t count;
    unsigned dropped;
    wl3_shot_float facing, aim_param;
    int aim, cover, in_cover;
    const wl3_shot_anim *pose;
} wl3_shot_fire_line;
int wl3_shot_format_cover(char *out, size_t size, const wl3_shot_cover_line *line);
int wl3_shot_format_fire(char *out, size_t size, const wl3_shot_fire_line *line);
int wl3_shot_format_bullet(char *out, size_t size, const wl3_shot_fire_line *line);

typedef struct {
    uint32_t net;
    int owner, local;
    int state, before, after, layer;
    int32_t hash;
    bool stepped;
    uint64_t step_ms;
    unsigned dropped;
} wl3_shot_ready_line;
int wl3_shot_format_ready(char *out, size_t size, const wl3_shot_ready_line *line);

/* NetworkAI.RpcCommandLookAtPosition first returns when blockedByDoingAction is set and the copy's
 * Mob.combatActionState is DoingAction (3). blocked and state are -1 where unread. */
typedef enum { WL3_SHOT_LOOK_RUNS, WL3_SHOT_LOOK_IGNORED, WL3_SHOT_LOOK_UNKNOWN } wl3_shot_look_verdict;
#define WL3_SHOT_DOING_ACTION 3
wl3_shot_look_verdict wl3_shot_look_verdict_of(int blocked, int state);
/* blockedByDoingAction in the RPC's serialized arguments starting at pos: a Vector3 (three 4-byte floats), then
 * useHeadLook, clearsAI and blockedByDoingAction, one byte each, true when 1 (NetworkReader.ReadBoolean); -1 when the
 * bytes end first. */
int wl3_shot_look_blocked(const unsigned char *bytes, size_t length, size_t pos);
typedef struct {
    uint32_t net;
    int owner, local;
    uint32_t count;
    int state, blocked, aim;
    unsigned dropped;
} wl3_shot_look_line;
int wl3_shot_format_look(char *out, size_t size, const wl3_shot_look_line *line);

/* A line kind's limit: a burst, then one more line each refill_ms, at most total lines in all. *dropped receives the
 * lines dropped since the kind's previous written line. Zero-initialised state starts with a full burst. */
typedef struct {
    unsigned burst, refill_ms, total;
} wl3_shot_budget;
typedef struct {
    unsigned tokens, suppressed, written;
    uint64_t stamp;
    bool primed;
} wl3_shot_limiter;
wl3_log_cap_verdict wl3_shot_limit_take(wl3_shot_limiter *l, const wl3_shot_budget *b, uint64_t now_ms, unsigned *dropped);
#define WL3_SHOT_AIMREADY_BURST 64u
#define WL3_SHOT_AIMREADY_REFILL_MS 250u
#define WL3_SHOT_AIMREADY_TOTAL 20000u
#define WL3_SHOT_LOOK_BURST 64u
#define WL3_SHOT_LOOK_REFILL_MS 500u
#define WL3_SHOT_LOOK_TOTAL 10000u

/* ---- the crouch probe ----
 * The Animator's combatCrouch bool has two writers, MobAnimManager.Crouch (true) and Uncrouch (false). Their direct
 * callers are Mob.SetCrouched and Mob.SetUncrouched, which return at once when Mob.isCrouched already has their value,
 * else write it first. MobAnimManager.SetAnimationController(RuntimeAnimatorController, bool) also schedules Crouch
 * through LifeCycleManager.CallAfterRealTimeSeconds (10 ms of real time) when the mob is crouched at that point and the
 * manager has an animator that isn't locked (HasAnimator, isAnimatorLocked), whether or not it swapped the controller (it
 * swaps only for another instance; a conversation's call re-sets the one in place), and LifeCycleManager.LateUpdate runs it through System.Action.Invoke without looking
 * at isCrouched again. */
typedef enum {
    WL3_SHOT_AT_SET_CROUCHED,
    WL3_SHOT_AT_SET_UNCROUCHED,
    WL3_SHOT_AT_CROUCH,
    WL3_SHOT_AT_UNCROUCH,
    WL3_SHOT_AT_CONTROLLER,
    WL3_SHOT_CROUCH_TARGETS
} wl3_shot_crouch_target;
const char *wl3_shot_crouch_target_name(wl3_shot_crouch_target target);
/* Every call into each target in the image, by the call's RVA (the return address less 5). */
typedef struct {
    uint32_t site;
    wl3_shot_crouch_target target;
    const char *in;
} wl3_shot_crouch_row;
extern const wl3_shot_crouch_row wl3_shot_crouch_rows[];
extern const size_t wl3_shot_crouch_row_count;
extern const uint32_t wl3_shot_crouch_target_rva[WL3_SHOT_CROUCH_TARGETS];
const char *wl3_shot_crouch_caller(wl3_shot_crouch_target target, uint32_t ret_rva);
bool wl3_shot_from_adjust_to_cover(uint32_t ret_rva);
int wl3_shot_set_early(wl3_shot_crouch_target call, int is_crouched_before);
bool wl3_shot_bool_disagrees(wl3_shot_crouch_target call, int is_crouched);
bool wl3_shot_bool_missed(wl3_shot_crouch_target call, int combat_crouch_after);
bool wl3_shot_crouch_mismatch(const wl3_shot_anim *start);

/* Each party character's pending deferred Crouch calls, its last combatCrouch write and its last SetUncrouched that
 * cleared isCrouched, keyed by its mob and net id. A Crouch that isn't Mob.SetCrouched's takes the latest pending call
 * scheduled at most WL3_SHOT_DEFERRED_STALE_MS ago: the schedule is 10 ms of real time, and an older pending call is
 * dropped as one that didn't run. Past the table's size the oldest gives way. */
#define WL3_SHOT_CROUCH_MOBS 16u
#define WL3_SHOT_DEFERRED_STALE_MS 2000u
/* by_known is set when the scheduling SetAnimationController call ends, so a call that raised reads ?. */
typedef struct {
    bool took;
    uint64_t ago_ms;
    bool by_known, uncrouched_inside;
    uint32_t by_rva;
} wl3_shot_crouch_take;
typedef struct {
    uintptr_t mob;
    uint32_t net;
    unsigned pending;
    uint64_t scheduled_ms;
    bool scheduled_by_known, scheduled_uncrouched;
    uint32_t scheduled_by_rva;
    bool wrote;
    wl3_shot_crouch_target write;
    uint32_t writer_rva;
    uint64_t wrote_ms;
    wl3_shot_crouch_take write_took;
    bool uncrouched;
    uint32_t uncroucher_rva;
    uint64_t uncrouched_ms;
} wl3_shot_crouch_mob;
typedef struct {
    wl3_shot_crouch_mob m[WL3_SHOT_CROUCH_MOBS];
    unsigned next;
} wl3_shot_crouch_mobs;
void wl3_shot_crouch_scheduled(wl3_shot_crouch_mobs *t, uintptr_t mob, uint32_t net, uint64_t now_ms);
/* The end of a SetAnimationController call that scheduled a deferred Crouch for this character. */
void wl3_shot_crouch_controller_ended(wl3_shot_crouch_mobs *t, uintptr_t mob, uint32_t net, uint32_t caller_rva, bool uncrouched_inside);
void wl3_shot_crouch_uncrouched(wl3_shot_crouch_mobs *t, uintptr_t mob, uint32_t net, uint32_t caller_rva, uint64_t now_ms);
/* write is WL3_SHOT_AT_CROUCH or WL3_SHOT_AT_UNCROUCH. */
wl3_shot_crouch_take wl3_shot_crouch_wrote(wl3_shot_crouch_mobs *t, uintptr_t mob, uint32_t net, wl3_shot_crouch_target write, uint32_t ret_rva,
                                           uint64_t now_ms);
/* A Crouch that anim_crouch_api's guard skipped takes its schedule, so the next delegate Crouch can't take it, but isn't a
 * write, so a later mismatch line's lastWrite names a write that ran. */
wl3_shot_crouch_take wl3_shot_crouch_skipped(wl3_shot_crouch_mobs *t, uintptr_t mob, uint32_t net, uint32_t ret_rva, uint64_t now_ms);
const wl3_shot_crouch_mob *wl3_shot_crouch_mob_of(const wl3_shot_crouch_mobs *t, uintptr_t mob, uint32_t net);

typedef struct {
    int before, after;
} wl3_shot_flip;
/* call: WL3_SHOT_AT_SET_CROUCHED or WL3_SHOT_AT_SET_UNCROUCHED. chain (SetUncrouched only): the entry RVAs of the first
 * game frames on the stack, the caller's own method first. */
#define WL3_SHOT_CHAIN_FRAMES 3u
typedef struct {
    uint32_t net;
    int owner, local;
    wl3_shot_crouch_target call;
    uint32_t caller_rva;
    int in_combat;
    wl3_shot_flip is_crouched, combat_crouch, crouch;
    uint32_t chain[WL3_SHOT_CHAIN_FRAMES];
    unsigned chain_count;
    unsigned dropped;
} wl3_shot_crouch_line;
int wl3_shot_format_crouch(char *out, size_t size, const wl3_shot_crouch_line *line);
/* call: WL3_SHOT_AT_CROUCH or WL3_SHOT_AT_UNCROUCH. */
typedef struct {
    uint32_t net;
    int owner, local;
    wl3_shot_crouch_target call;
    uint32_t caller_rva;
    wl3_shot_crouch_take take;
    const wl3_shot_crouch_mob *last;
    uint64_t now_ms;
    int in_combat, is_crouched;
    wl3_shot_flip combat_crouch, crouch;
    unsigned dropped;
    bool skipped;
} wl3_shot_bool_line;
int wl3_shot_format_bool(char *out, size_t size, const wl3_shot_bool_line *line);
/* scheduled: the call reached its deferred Crouch's CallAfterRealTimeSeconds. uncrouched: a SetUncrouched that cleared
 * isCrouched ran inside it for the same character; adjusted: Mob.AdjustToCover's SetUncrouched did (its cover branch),
 * early return or not. cover and in_cover at its end. */
typedef struct {
    uint32_t net;
    int owner, local;
    uint32_t caller_rva;
    bool conversation, scheduled, uncrouched, adjusted;
    wl3_shot_flip in_combat, zone, square, is_crouched, combat_crouch, crouch;
    int cover, in_cover;
    unsigned dropped;
} wl3_shot_controller_line;
int wl3_shot_format_controller(char *out, size_t size, const wl3_shot_controller_line *line);
typedef struct {
    uint32_t net;
    int owner, local;
    bool crouch;
    uint32_t count;
    int in_combat, is_crouched, combat_crouch, crouch_param, state;
    unsigned dropped;
} wl3_shot_crouch_rpc_line;
int wl3_shot_format_crouch_rpc(char *out, size_t size, const wl3_shot_crouch_rpc_line *line);
typedef struct {
    uint32_t net;
    int owner, local;
    wl3_shot_cover_kind kind;
    int cover;
    const wl3_shot_anim *start;
    const wl3_shot_crouch_mob *last;
    uint64_t now_ms;
    unsigned dropped;
} wl3_shot_mismatch_line;
int wl3_shot_format_mismatch(char *out, size_t size, const wl3_shot_mismatch_line *line);
#define WL3_SHOT_CROUCH_BURST 64u
#define WL3_SHOT_CROUCH_REFILL_MS 250u
#define WL3_SHOT_CROUCH_TOTAL 20000u
#define WL3_SHOT_BOOL_BURST 32u
#define WL3_SHOT_BOOL_REFILL_MS 1000u
#define WL3_SHOT_BOOL_TOTAL 2000u
#define WL3_SHOT_CONTROLLER_BURST 32u
#define WL3_SHOT_CONTROLLER_REFILL_MS 1000u
#define WL3_SHOT_CONTROLLER_TOTAL 3000u
#define WL3_SHOT_CROUCH_RPC_BURST 16u
#define WL3_SHOT_CROUCH_RPC_REFILL_MS 1000u
#define WL3_SHOT_CROUCH_RPC_TOTAL 1000u
#define WL3_SHOT_BOOL_INFO_BURST 16u
#define WL3_SHOT_BOOL_INFO_REFILL_MS 2000u
#define WL3_SHOT_BOOL_INFO_TOTAL 500u
#define WL3_SHOT_MISMATCH_BURST 32u
#define WL3_SHOT_MISMATCH_REFILL_MS 2000u
#define WL3_SHOT_MISMATCH_TOTAL 1000u
