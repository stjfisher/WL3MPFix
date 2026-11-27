/* shot_timing: lines that time a player character's shot on each peer's copy of it, in a fight (docs/COMBAT.md, "A
 * shot's timing on each peer").
 *
 * - cover: a cover-ready action (AIAction_EnterCoverReadyAnimation, AIAction_ExitCoverReadyAnimation) completed, at its
 *   Activate or in an IsComplete call: matched or timed out, after how long, with the states it compared.
 * - fire: the first fire event of an attack on this peer (Mob.ExecuteAttack, which AIAction_Attack.Attack calls for each
 *   shot from the animation's attack event), timed from that attack's addition and Activate here, with the camera's
 *   framing wait in between, whether a framing still in progress was skipped for it and, for an attack a held command
 *   issued, combat_queue's count for the character. On the host the event sends the bullets at once,
 *   or, when the bullet's prefab has to load first, later from Mob.OnLoadBulletForAttack. Later shots are debug lines.
 * - bullet: each Mob.RpcFireBullet for the character's attack on every peer, the host's own client included, through
 *   refill_return_fix's hook, timed from this peer's addition, start and latest fire event of its copy of the attack.
 * - aimready (debug): each SetReadyStateMachine.OnStateEnter, the only writer of a non-zero aimReadyState.
 * - look (debug): each NetworkAI.RpcCommandLookAtPosition's arrival, through combat_move_sync's hook on its invoker,
 *   with whether the base game ignores it there.
 * The cover lines also carry the character's animator and cover flags at the step's start and end, and the fire lines
 * the step, the facing error and the character's pose at the fire event (shot_timing_probe.c reads them).
 * The crouch probe, for a player's character in or out of a fight: each Mob.SetCrouched and SetUncrouched (crouch),
 * MobAnimManager.Crouch (through anim_crouch_api's observer) and Uncrouch, the deferred Crouch among them (crouchbool),
 * MobAnimManager.SetAnimationController (controller) and the crouch RPCs' arrival (crouchrpc) at debug; at info a
 * crouchbool line whose write disagrees with isCrouched, didn't take or was skipped by anim_crouch_api's guard, and a
 * cover-ready step that starts with the Animator's combatCrouch up and isCrouched 0 (crouchmismatch). */
#include "../core/il2cpp.h"
#include "../game/players.h"
#include "anim_crouch_api.h"
#include "combat_move_sync_api.h"
#include "combat_phase_camera_api.h"
#include "combat_queue_api.h"
#include "combat_turnlog_logic.h"
#include "refill_return_fix_api.h"
#include "shot_timing_logic.h"
#include "shot_timing_probe.h"
#include "ui_api.h"
#include <intrin.h>
#pragma intrinsic(_ReturnAddress)

#define F(t, p, o) (*(t *)((unsigned char *)(p) + (o)))
#define ACTION_MOB 0x10u
#define COVER_DELAY_EXITING 0x40u
#define ENTER_COMPLETE 0x54u
#define ENTER_EXPECTED 0x58u
#define EXIT_COMPLETE 0x48u
#define EXIT_EXPECTED 0x4Cu
#define ATTACK_AMBUSH 0x7Cu
#define ATTACK_SCRIPTED 0xB0u
#define ATTACK_ACTIVATION_TIME 0x10Cu
#define MOB_IN_COMBAT 0x84u
#define MOB_ANIM 0xC0u
#define MOB_COVER_TYPE 0x13Cu
#define MOB_FACTION 0x164u
#define ANIM_AIM_READY 0x78u
#define BEHAVIOUR_VIEW 0x28u
#define IDENTITY_NET_ID 0x34u
#define CALL_AFTER_RVA 0x286F6F0u
#define LINE_BYTES 1024u

typedef void (*activate_fn)(void *action, const MethodInfo *m);
typedef bool (*complete_fn)(void *action, const MethodInfo *m);
typedef void (*execute_fn)(void *mob, void *result, bool can_damage, bool from_inventory, int32_t item_slot, const MethodInfo *m);
typedef struct {
    int32_t name, path, full_path;
    float normalized_time, length, speed, speed_multiplier;
    int32_t tag, loop;
} animator_state_info;
typedef void (*state_enter_fn)(void *behaviour, void *animator, animator_state_info info, int32_t layer, const MethodInfo *m);
static wl3_feature shot_timing;
static activate_fn enter_activate_original, exit_activate_original, attack_activate_original;
static complete_fn enter_complete_original, exit_complete_original;
static execute_fn execute_original;
static state_enter_fn state_enter_original;
static Il2CppClass *pc_class;
static const MethodInfo *netid_m;
static Il2CppClass *(*class_of)(Il2CppObject *);
static bool (*assignable)(Il2CppClass *, Il2CppClass *);
static uint64_t tick_ms(void) { return GetTickCount64(); }
static uint64_t (*clock_ms)(void) = tick_ms;
static wl3_shot_covers covers;
static wl3_shot_attacks attacks;
static wl3_turnlog_rate cover_rate, bullet_rate;
static wl3_shot_limiter ready_limit, look_limit;
static const wl3_shot_budget ready_budget = {WL3_SHOT_AIMREADY_BURST, WL3_SHOT_AIMREADY_REFILL_MS, WL3_SHOT_AIMREADY_TOTAL},
                             look_budget = {WL3_SHOT_LOOK_BURST, WL3_SHOT_LOOK_REFILL_MS, WL3_SHOT_LOOK_TOTAL};
static wl3_shot_crouch_mobs crouch_mobs;
static wl3_shot_limiter crouch_limit, bool_limit, controller_limit, crouch_rpc_limit, bool_info_limit, mismatch_limit;
static const wl3_shot_budget crouch_budget = {WL3_SHOT_CROUCH_BURST, WL3_SHOT_CROUCH_REFILL_MS, WL3_SHOT_CROUCH_TOTAL},
                             bool_budget = {WL3_SHOT_BOOL_BURST, WL3_SHOT_BOOL_REFILL_MS, WL3_SHOT_BOOL_TOTAL},
                             controller_budget = {WL3_SHOT_CONTROLLER_BURST, WL3_SHOT_CONTROLLER_REFILL_MS, WL3_SHOT_CONTROLLER_TOTAL},
                             crouch_rpc_budget = {WL3_SHOT_CROUCH_RPC_BURST, WL3_SHOT_CROUCH_RPC_REFILL_MS, WL3_SHOT_CROUCH_RPC_TOTAL},
                             bool_info_budget = {WL3_SHOT_BOOL_INFO_BURST, WL3_SHOT_BOOL_INFO_REFILL_MS, WL3_SHOT_BOOL_INFO_TOTAL},
                             mismatch_budget = {WL3_SHOT_MISMATCH_BURST, WL3_SHOT_MISMATCH_REFILL_MS, WL3_SHOT_MISMATCH_TOTAL};

/* ---- units ---- */
typedef struct {
    void *mob;
    uint32_t net;
    int owner;
} unit;
/* m_MyView stays null until NetworkBehaviour.get_netId first looks the identity up (GetComponent, which can raise for a
 * destroyed object) and caches it. The getter runs through the checked invoke, so a raise stops here rather than
 * unwinding into the game method this detour sits in. */
static uint32_t net_id_of(void *behaviour) {
    void *view = F(void *, behaviour, BEHAVIOUR_VIEW), *boxed = NULL;
    uint32_t *value;
    if (view) return F(uint32_t, view, IDENTITY_NET_ID);
    if (!wl3_ui_invoke_quiet(netid_m, behaviour, NULL, &boxed) || (value = wl3_ui_unbox(boxed)) == NULL) return 0;
    return *value;
}
static bool is_pc(void *mob) { return mob && class_of && assignable && assignable(pc_class, class_of((Il2CppObject *)mob)); }
static bool player_unit(void *mob, unit *out) {
    if (!wl3_is_player_faction(F(int, mob, MOB_FACTION))) return false;
    out->mob = mob;
    out->net = net_id_of(mob);
    out->owner = F(int, mob, MOB_FACTION);
    return true;
}
static bool tracked(void *mob, unit *out) { return is_pc(mob) && F(bool, mob, MOB_IN_COMBAT) && player_unit(mob, out); }
static bool party(void *mob, unit *out) { return is_pc(mob) && player_unit(mob, out); }
static int aim_ready_of(void *mob) {
    void *anim = F(void *, mob, MOB_ANIM);
    return anim ? F(int, anim, ANIM_AIM_READY) : -1;
}
static bool uncommanded(void *attack) { return F(bool, attack, ATTACK_AMBUSH) || F(bool, attack, ATTACK_SCRIPTED); }
static wl3_shot_wait_clock wait_now(void) {
    wl3_shot_wait_clock w = {false, 0};
    w.known = wl3_combat_phase_camera_framing_wait_ms(&w.ms) != 0;
    return w;
}

static bool admit(wl3_turnlog_rate *rate, const char *kind, unsigned *dropped) {
    wl3_turnlog_verdict verdict = wl3_turnlog_rate_take(rate, clock_ms(), dropped);
    if (verdict == WL3_TURNLOG_WRITE_LAST) wl3_log("shot_timing: the %s lines reach their limit after this one", kind);
    return verdict != WL3_TURNLOG_DROP;
}
static bool admit_budget(wl3_shot_limiter *limit, const wl3_shot_budget *budget, const char *kind, unsigned *dropped) {
    wl3_log_cap_verdict verdict = wl3_shot_limit_take(limit, budget, clock_ms(), dropped);
    if (verdict == WL3_LOG_CAP_WRITE_LAST) wl3_log("shot_timing: the %s lines reach their limit after this one", kind);
    return verdict != WL3_LOG_CAP_DROP;
}

/* ---- the cover-ready actions ---- */
typedef struct {
    wl3_shot_cover_kind kind;
    unsigned complete, expected;
} cover_layout;
static const cover_layout enter_layout = {WL3_SHOT_ENTER_COVER_READY, ENTER_COMPLETE, ENTER_EXPECTED};
static const cover_layout exit_layout = {WL3_SHOT_EXIT_COVER_READY, EXIT_COMPLETE, EXIT_EXPECTED};
static void log_cover(const cover_layout *c, void *action, const unit *u, wl3_shot_outcome outcome, bool timed, uint64_t ms, int cover,
                      const wl3_shot_cover_start *start) {
    wl3_shot_cover_line line;
    wl3_shot_anim end;
    char text[LINE_BYTES];
    unsigned dropped = 0;
    if (outcome == WL3_SHOT_MATCHED_AT_START && !wl3_debug_enabled()) return;
    if (outcome == WL3_SHOT_MATCHED && !admit(&cover_rate, "matched cover", &dropped)) return;
    line.net = u->net;
    line.owner = u->owner;
    line.local = wl3_local_faction();
    line.kind = c->kind;
    line.outcome = outcome;
    line.timed = timed;
    line.ms = ms;
    line.cover = cover;
    line.expected = F(int, action, c->expected);
    line.aim = aim_ready_of(u->mob);
    line.dropped = dropped;
    wl3_shot_probe_anim(u->mob, &end);
    line.start = start;
    line.end = &end;
    (void)wl3_shot_format_cover(text, sizeof(text), &line);
    if (outcome == WL3_SHOT_MATCHED_AT_START) wl3_debug("%s", text);
    else wl3_log("%s", text);
}
static void log_mismatch(const cover_layout *c, const unit *u, const wl3_shot_cover_start *start) {
    wl3_shot_mismatch_line line;
    char text[LINE_BYTES];
    memset(&line, 0, sizeof(line));
    if (!admit_budget(&mismatch_limit, &mismatch_budget, "crouchmismatch", &line.dropped)) return;
    line.net = u->net;
    line.owner = u->owner;
    line.local = wl3_local_faction();
    line.kind = c->kind;
    line.cover = start->cover;
    line.start = &start->anim;
    line.last = wl3_shot_crouch_mob_of(&crouch_mobs, (uintptr_t)u->mob, u->net);
    line.now_ms = clock_ms();
    (void)wl3_shot_format_mismatch(text, sizeof(text), &line);
    wl3_log("%s", text);
}
static void step_done(const cover_layout *c, const unit *u, wl3_shot_outcome outcome, bool timed, uint64_t ms) {
    if (c->kind == WL3_SHOT_ENTER_COVER_READY) wl3_shot_attack_stepped(&attacks, (uintptr_t)u->mob, u->net, outcome, timed, ms, clock_ms());
}
static void cover_activate(const cover_layout *c, activate_fn original, void *action, const MethodInfo *m) {
    wl3_shot_cover_start start;
    unit u;
    uint64_t ms;
    if (!wl3_feature_active(&shot_timing) || !action) {
        original(action, m);
        return;
    }
    if (!tracked(F(void *, action, ACTION_MOB), &u)) {
        wl3_shot_cover_forget(&covers, (uintptr_t)action);
        original(action, m);
        return;
    }
    memset(&start, 0, sizeof(start));
    start.action = (uintptr_t)action;
    start.mob = (uintptr_t)u.mob;
    start.counted = wl3_shot_probe_fields_bound();
    start.aim_start = aim_ready_of(u.mob);
    wl3_shot_probe_view(u.mob, &start.cull, &start.visible, &start.renderers);
    wl3_shot_probe_anim(u.mob, &start.anim);
    start.began_ms = clock_ms();
    original(action, m);
    start.cover = F(int, u.mob, MOB_COVER_TYPE);
    if (wl3_shot_crouch_mismatch(&start.anim)) log_mismatch(c, &u, &start);
    if (wl3_shot_after_activate(F(bool, action, c->complete)) == WL3_SHOT_MATCHED_AT_START) {
        ms = clock_ms() - start.began_ms;
        wl3_shot_cover_forget(&covers, (uintptr_t)action);
        wl3_shot_cover_forget_mob(&covers, (uintptr_t)u.mob);
        step_done(c, &u, WL3_SHOT_MATCHED_AT_START, true, ms);
        log_cover(c, action, &u, WL3_SHOT_MATCHED_AT_START, true, ms, start.cover, &start);
        return;
    }
    wl3_shot_cover_began(&covers, &start);
}
static bool cover_complete(const cover_layout *c, complete_fn original, void *action, const MethodInfo *m) {
    wl3_shot_cover_start start;
    wl3_shot_outcome outcome;
    unit u;
    bool before, done;
    uint64_t ms;
    if (!wl3_feature_active(&shot_timing) || !action || !tracked(F(void *, action, ACTION_MOB), &u)) return original(action, m);
    before = F(bool, action, c->complete);
    done = original(action, m);
    outcome = wl3_shot_after_check(before, F(bool, action, c->complete), F(bool, action, COVER_DELAY_EXITING));
    if (outcome == WL3_SHOT_OPEN) return done;
    if (wl3_shot_cover_take(&covers, (uintptr_t)action, &start)) {
        ms = clock_ms() - start.began_ms;
        step_done(c, &u, outcome, true, ms);
        log_cover(c, action, &u, outcome, true, ms, start.cover, &start);
    } else {
        step_done(c, &u, outcome, false, 0);
        log_cover(c, action, &u, outcome, false, 0, F(int, u.mob, MOB_COVER_TYPE), NULL);
    }
    return done;
}
static void enter_activate_detour(void *action, const MethodInfo *m) { cover_activate(&enter_layout, enter_activate_original, action, m); }
static void exit_activate_detour(void *action, const MethodInfo *m) { cover_activate(&exit_layout, exit_activate_original, action, m); }
static bool enter_complete_detour(void *action, const MethodInfo *m) { return cover_complete(&enter_layout, enter_complete_original, action, m); }
static bool exit_complete_detour(void *action, const MethodInfo *m) { return cover_complete(&exit_layout, exit_complete_original, action, m); }

/* ---- the attack, its fire events and bullets ---- */
/* Only AIAction_Attack.Activate writes its private activationTime (0x180EAC99D), so a nonzero value at its entry means
 * this action activated before. */
static void attack_activate_detour(void *action, const MethodInfo *m) {
    unit u;
    if (wl3_feature_active(&shot_timing) && action && tracked(F(void *, action, ACTION_MOB), &u)) {
        wl3_shot_cover_forget_mob(&covers, (uintptr_t)u.mob);
        wl3_shot_attack_began(&attacks, (uintptr_t)u.mob, u.net, (uintptr_t)action, F(float, action, ATTACK_ACTIVATION_TIME) != 0.0f,
                              uncommanded(action), clock_ms(), wait_now());
    }
    attack_activate_original(action, m);
}
static void attack_added(void *mob, void *action, bool held) {
    unit u;
    if (wl3_feature_active(&shot_timing) && tracked(mob, &u))
        wl3_shot_attack_added(&attacks, (uintptr_t)u.mob, u.net, (uintptr_t)action, held, uncommanded(action), clock_ms());
}
typedef struct {
    const char *name;
    wl3_turnlog_rate *rate;
    bool (*at_info)(wl3_shot_event event);
    int (*format)(char *out, size_t size, const wl3_shot_fire_line *line);
    bool facing;
} event_kind;
static const event_kind fire_kind = {"fire", NULL, wl3_shot_fire_at_info, wl3_shot_format_fire, true};
static const event_kind bullet_kind = {"info bullet", &bullet_rate, wl3_shot_bullet_at_info, wl3_shot_format_bullet, false};
static void log_event(const event_kind *k, const unit *u, wl3_shot_event event, uint32_t count, void *result) {
    wl3_shot_fire_line line;
    wl3_shot_anim pose;
    char text[LINE_BYTES];
    unsigned dropped = 0;
    bool info = k->at_info(event);
    if (!info && !wl3_debug_enabled()) return;
    if (info && event.number > 1 && k->rate && !admit(k->rate, k->name, &dropped)) return;
    memset(&line, 0, sizeof(line));
    line.net = u->net;
    line.owner = u->owner;
    line.local = wl3_local_faction();
    line.event = event;
    line.count = count;
    line.dropped = dropped;
    if (k->facing) {
        line.facing = wl3_shot_probe_facing(u->mob, result);
        line.aim_param = wl3_shot_probe_aim_param(u->mob);
        line.aim = aim_ready_of(u->mob);
        line.cover = F(int, u->mob, MOB_COVER_TYPE);
        line.in_cover = wl3_shot_probe_in_cover(u->mob);
        wl3_shot_probe_pose(u->mob, &pose);
        pose.param[WL3_SHOT_PARAM_COMBAT_CROUCH] = wl3_shot_probe_param(u->mob, WL3_SHOT_PARAM_COMBAT_CROUCH);
        line.pose = &pose;
    }
    (void)k->format(text, sizeof(text), &line);
    if (info) wl3_log("%s", text);
    else wl3_debug("%s", text);
}
static void execute_detour(void *mob, void *result, bool can_damage, bool from_inventory, int32_t item_slot, const MethodInfo *m) {
    unit u;
    if (wl3_feature_active(&shot_timing) && tracked(mob, &u))
        log_event(&fire_kind, &u, wl3_shot_fired(&attacks, (uintptr_t)mob, u.net, clock_ms(), wait_now()), wl3_combat_queue_count_of(u.net, u.owner),
                  result);
    execute_original(mob, result, can_damage, from_inventory, item_slot, m);
}
static void framing_skipped(void *attack) {
    unit u;
    if (wl3_feature_active(&shot_timing) && attack && tracked(F(void *, attack, ACTION_MOB), &u))
        wl3_shot_attack_framing_skipped(&attacks, (uintptr_t)u.mob, u.net, (uintptr_t)attack);
}
static void bullet_arrived(void *mob) {
    unit u;
    if (!wl3_feature_active(&shot_timing) || !tracked(mob, &u)) return;
    log_event(&bullet_kind, &u, wl3_shot_bullet(&attacks, (uintptr_t)mob, u.net, clock_ms()), 0, NULL);
}

/* ---- the aimReadyState writer and the look-at RPC ---- */
static void state_enter_detour(void *behaviour, void *animator, animator_state_info info, int32_t layer, const MethodInfo *m) {
    wl3_shot_ready_line line;
    char text[LINE_BYTES];
    unit u;
    void *mob;
    int before;
    uint64_t began = 0;
    if (!wl3_feature_active(&shot_timing) || !behaviour) {
        state_enter_original(behaviour, animator, info, layer, m);
        return;
    }
    mob = wl3_shot_probe_ready_mob(behaviour);
    before = mob ? aim_ready_of(mob) : -1;
    state_enter_original(behaviour, animator, info, layer, m);
    if (!(mob = wl3_shot_probe_ready_mob(behaviour))) return;
    memset(&line, 0, sizeof(line));
    line.stepped = wl3_shot_cover_entered(&covers, (uintptr_t)mob, clock_ms(), &began);
    if (!wl3_debug_enabled() || !tracked(mob, &u) || !admit_budget(&ready_limit, &ready_budget, "aimready", &line.dropped)) return;
    line.net = u.net;
    line.owner = u.owner;
    line.local = wl3_local_faction();
    line.state = wl3_shot_probe_ready_state(behaviour);
    line.before = before;
    line.after = aim_ready_of(mob);
    line.layer = layer;
    line.hash = info.name;
    line.step_ms = line.stepped ? clock_ms() - began : 0;
    (void)wl3_shot_format_ready(text, sizeof(text), &line);
    wl3_debug("%s", text);
}
static void look_arrived(void *mob, uint32_t net, uint32_t count, void *reader) {
    wl3_shot_look_line line;
    char text[LINE_BYTES];
    unit u;
    (void)net;
    memset(&line, 0, sizeof(line));
    if (!wl3_feature_active(&shot_timing) || !wl3_debug_enabled() || !tracked(mob, &u) || !admit_budget(&look_limit, &look_budget, "look", &line.dropped)) return;
    line.net = u.net;
    line.owner = u.owner;
    line.local = wl3_local_faction();
    line.count = count;
    line.state = wl3_shot_probe_action_state(mob);
    line.blocked = wl3_shot_probe_look_blocked(reader);
    line.aim = aim_ready_of(mob);
    (void)wl3_shot_format_look(text, sizeof(text), &line);
    wl3_debug("%s", text);
}

/* ---- the crouch probe ---- */
typedef void (*mob_fn)(void *self, const MethodInfo *m);
typedef void (*controller_fn)(void *manager, void *controller, bool conversation, const MethodInfo *m);
typedef void (*call_after_fn)(void *action, float seconds, bool check_duplicates, bool replace_existing, const MethodInfo *m);
static mob_fn set_crouched_original, set_uncrouched_original, uncrouch_original;
static controller_fn controller_original;
/* The SetAnimationController calls in progress, innermost first. The redirected CallAfterRealTimeSeconds call is inside
 * that method's own body, so it belongs to the innermost. */
typedef struct controller_call {
    struct controller_call *outer;
    void *mob;
    bool party, scheduled, uncrouched, adjusted;
    unit u;
} controller_call;
static controller_call *open_controller;
static int bool_param(void *mob, wl3_shot_param param, bool read) { return read ? wl3_shot_probe_param(mob, param) : -1; }

/* A function split into chunks has chained unwind info (UNW_FLAG_CHAININFO): a chunk's UNWIND_INFO ends, after its
 * unwind codes (padded to an even count), with the RUNTIME_FUNCTION of the chunk it continues, the last one the
 * function's own. */
static PRUNTIME_FUNCTION primary_entry(DWORD64 base, PRUNTIME_FUNCTION f) {
    for (int depth = 0; depth < 8; ++depth) {
        const unsigned char *unwind = (const unsigned char *)(uintptr_t)(base + (f->UnwindData & ~1u));
        if (!(unwind[0] >> 3 & 4u)) break;
        f = (PRUNTIME_FUNCTION)(uintptr_t)(unwind + 4 + (((size_t)unwind[2] + 1u) & ~(size_t)1) * 2u);
    }
    return f;
}
static uint32_t frame_entry_of(void *frame) {
    DWORD64 base = 0;
    PRUNTIME_FUNCTION f;
    uint32_t rva = wl3_rva_of(frame);
    if (!rva || !(f = RtlLookupFunctionEntry((DWORD64)(uintptr_t)frame, &base, NULL))) return rva;
    return wl3_rva_of((const void *)(uintptr_t)(base + primary_entry(base, f)->BeginAddress));
}
static unsigned game_frames(uint32_t *out, unsigned max) {
    void *frames[16];
    USHORT n = RtlCaptureStackBackTrace(0, 16, frames, NULL);
    unsigned k = 0;
    for (USHORT i = 0; i < n && k < max; ++i) {
        uint32_t entry = frame_entry_of(frames[i]);
        if (entry) out[k++] = entry;
    }
    return k;
}
static unsigned (*caller_frames)(uint32_t *out, unsigned max) = game_frames;

static void set_call(wl3_shot_crouch_target call, mob_fn original, void *mob, const MethodInfo *m, uint32_t caller) {
    wl3_shot_crouch_line line;
    char text[LINE_BYTES];
    unit u;
    bool reads, adjusting = call == WL3_SHOT_AT_SET_UNCROUCHED && wl3_shot_from_adjust_to_cover(caller), cleared;
    if (!wl3_feature_active(&shot_timing) || !party(mob, &u)) {
        original(mob, m);
        return;
    }
    memset(&line, 0, sizeof(line));
    reads = wl3_debug_enabled() != 0;
    line.in_combat = F(bool, mob, MOB_IN_COMBAT);
    line.is_crouched.before = wl3_shot_probe_is_crouched(mob);
    line.combat_crouch.before = bool_param(mob, WL3_SHOT_PARAM_COMBAT_CROUCH, reads);
    line.crouch.before = bool_param(mob, WL3_SHOT_PARAM_CROUCH, reads);
    original(mob, m);
    line.is_crouched.after = wl3_shot_probe_is_crouched(mob);
    cleared = call == WL3_SHOT_AT_SET_UNCROUCHED && line.is_crouched.before == 1 && line.is_crouched.after == 0;
    if (cleared) wl3_shot_crouch_uncrouched(&crouch_mobs, (uintptr_t)mob, u.net, caller, clock_ms());
    for (controller_call *c = open_controller; c; c = c->outer)
        if (c->mob == mob) {
            c->uncrouched |= cleared;
            c->adjusted |= adjusting;
        }
    if (!reads || !admit_budget(&crouch_limit, &crouch_budget, "crouch", &line.dropped)) return;
    line.net = u.net;
    line.owner = u.owner;
    line.local = wl3_local_faction();
    line.call = call;
    line.caller_rva = caller;
    line.combat_crouch.after = bool_param(mob, WL3_SHOT_PARAM_COMBAT_CROUCH, true);
    line.crouch.after = bool_param(mob, WL3_SHOT_PARAM_CROUCH, true);
    if (call == WL3_SHOT_AT_SET_UNCROUCHED) line.chain_count = caller_frames(line.chain, WL3_SHOT_CHAIN_FRAMES);
    (void)wl3_shot_format_crouch(text, sizeof(text), &line);
    wl3_debug("%s", text);
}
static void set_crouched_detour(void *mob, const MethodInfo *m) {
    set_call(WL3_SHOT_AT_SET_CROUCHED, set_crouched_original, mob, m, wl3_rva_of(_ReturnAddress()));
}
static void set_uncrouched_detour(void *mob, const MethodInfo *m) {
    set_call(WL3_SHOT_AT_SET_UNCROUCHED, set_uncrouched_original, mob, m, wl3_rva_of(_ReturnAddress()));
}

typedef struct {
    mob_fn original;
    const MethodInfo *m;
    wl3_anim_crouch_call *crouch;
} bool_write;
static bool write_bool(void *manager, const bool_write *w) {
    if (w->crouch) return wl3_anim_crouch_run(w->crouch);
    w->original(manager, w->m);
    return true;
}
static void bool_call(wl3_shot_crouch_target call, const bool_write *w, void *manager, uint32_t caller) {
    wl3_shot_bool_line line;
    char text[LINE_BYTES];
    unit u;
    void *mob = wl3_feature_active(&shot_timing) ? wl3_shot_probe_manager_mob(manager) : NULL;
    bool disagrees, info, admitted;
    if (!party(mob, &u)) {
        (void)write_bool(manager, w);
        return;
    }
    memset(&line, 0, sizeof(line));
    line.in_combat = F(bool, mob, MOB_IN_COMBAT);
    line.is_crouched = wl3_shot_probe_is_crouched(mob);
    disagrees = wl3_shot_bool_disagrees(call, line.is_crouched);
    line.combat_crouch.before = disagrees || wl3_debug_enabled() ? wl3_shot_probe_manager_param(manager, WL3_SHOT_PARAM_COMBAT_CROUCH) : -1;
    line.crouch.before = disagrees || wl3_debug_enabled() ? wl3_shot_probe_manager_param(manager, WL3_SHOT_PARAM_CROUCH) : -1;
    line.skipped = !write_bool(manager, w);
    line.now_ms = clock_ms();
    line.take = line.skipped ? wl3_shot_crouch_skipped(&crouch_mobs, (uintptr_t)mob, u.net, caller, line.now_ms)
                             : wl3_shot_crouch_wrote(&crouch_mobs, (uintptr_t)mob, u.net, call, caller, line.now_ms);
    line.combat_crouch.after = wl3_shot_probe_manager_param(manager, WL3_SHOT_PARAM_COMBAT_CROUCH);
    info = disagrees || wl3_shot_bool_missed(call, line.combat_crouch.after);
    if (info) admitted = admit_budget(&bool_info_limit, &bool_info_budget, "info crouchbool", &line.dropped);
    else admitted = wl3_debug_enabled() && admit_budget(&bool_limit, &bool_budget, "crouchbool", &line.dropped);
    if (!admitted) return;
    line.net = u.net;
    line.owner = u.owner;
    line.local = wl3_local_faction();
    line.call = call;
    line.caller_rva = caller;
    line.last = wl3_shot_crouch_mob_of(&crouch_mobs, (uintptr_t)mob, u.net);
    line.crouch.after = wl3_shot_probe_manager_param(manager, WL3_SHOT_PARAM_CROUCH);
    (void)wl3_shot_format_bool(text, sizeof(text), &line);
    if (info) wl3_log("%s", text);
    else wl3_debug("%s", text);
}
static void crouch_observed(void *manager, uint32_t caller, wl3_anim_crouch_call *crouch) {
    const bool_write w = {NULL, NULL, crouch};
    bool_call(WL3_SHOT_AT_CROUCH, &w, manager, caller);
}
static void uncrouch_detour(void *manager, const MethodInfo *m) {
    const bool_write w = {uncrouch_original, m, NULL};
    bool_call(WL3_SHOT_AT_UNCROUCH, &w, manager, wl3_rva_of(_ReturnAddress()));
}

static void controller_detour(void *manager, void *controller, bool conversation, const MethodInfo *m) {
    wl3_shot_controller_line line;
    controller_call call;
    char text[LINE_BYTES];
    bool reads;
    if (!wl3_feature_active(&shot_timing) || !manager) {
        controller_original(manager, controller, conversation, m);
        return;
    }
    memset(&call, 0, sizeof(call));
    memset(&line, 0, sizeof(line));
    call.mob = wl3_shot_probe_manager_mob(manager);
    call.party = party(call.mob, &call.u);
    reads = call.party && wl3_debug_enabled();
    if (call.party) {
        line.caller_rva = wl3_rva_of(_ReturnAddress());
        line.in_combat.before = F(bool, call.mob, MOB_IN_COMBAT);
        line.zone.before = wl3_shot_probe_has_zone(call.mob);
        line.square.before = wl3_shot_probe_has_square(call.mob);
        line.is_crouched.before = wl3_shot_probe_is_crouched(call.mob);
        line.combat_crouch.before = bool_param(call.mob, WL3_SHOT_PARAM_COMBAT_CROUCH, reads);
        line.crouch.before = bool_param(call.mob, WL3_SHOT_PARAM_CROUCH, reads);
    }
    call.outer = open_controller;
    open_controller = &call;
    __try {
        controller_original(manager, controller, conversation, m);
    } __finally {
        open_controller = call.outer;
    }
    if (call.party && call.scheduled)
        wl3_shot_crouch_controller_ended(&crouch_mobs, (uintptr_t)call.mob, call.u.net, line.caller_rva, call.uncrouched);
    if (!reads || !admit_budget(&controller_limit, &controller_budget, "controller", &line.dropped)) return;
    line.net = call.u.net;
    line.owner = call.u.owner;
    line.local = wl3_local_faction();
    line.conversation = conversation;
    line.scheduled = call.scheduled;
    line.uncrouched = call.uncrouched;
    line.adjusted = call.adjusted;
    line.in_combat.after = F(bool, call.mob, MOB_IN_COMBAT);
    line.zone.after = wl3_shot_probe_has_zone(call.mob);
    line.square.after = wl3_shot_probe_has_square(call.mob);
    line.is_crouched.after = wl3_shot_probe_is_crouched(call.mob);
    line.combat_crouch.after = bool_param(call.mob, WL3_SHOT_PARAM_COMBAT_CROUCH, true);
    line.crouch.after = bool_param(call.mob, WL3_SHOT_PARAM_CROUCH, true);
    line.cover = F(int, call.mob, MOB_COVER_TYPE);
    line.in_cover = wl3_shot_probe_in_cover(call.mob);
    (void)wl3_shot_format_controller(text, sizeof(text), &line);
    wl3_debug("%s", text);
}
static void schedule_redirect(void *action, float seconds, bool check_duplicates, bool replace_existing, const MethodInfo *m) {
    controller_call *c = wl3_feature_active(&shot_timing) ? open_controller : NULL;
    if (c && c->party) {
        c->scheduled = true;
        wl3_shot_crouch_scheduled(&crouch_mobs, (uintptr_t)c->u.mob, c->u.net, clock_ms());
    }
    ((call_after_fn)wl3_rva(CALL_AFTER_RVA))(action, seconds, check_duplicates, replace_existing, m);
}

static void crouch_rpc_arrived(void *mob, uint32_t net, uint32_t count, bool crouch) {
    wl3_shot_crouch_rpc_line line;
    char text[LINE_BYTES];
    unit u;
    (void)net;
    memset(&line, 0, sizeof(line));
    if (!wl3_feature_active(&shot_timing) || !wl3_debug_enabled() || !party(mob, &u) ||
        !admit_budget(&crouch_rpc_limit, &crouch_rpc_budget, "crouchrpc", &line.dropped))
        return;
    line.net = u.net;
    line.owner = u.owner;
    line.local = wl3_local_faction();
    line.crouch = crouch;
    line.count = count;
    line.in_combat = F(bool, mob, MOB_IN_COMBAT);
    line.is_crouched = wl3_shot_probe_is_crouched(mob);
    line.combat_crouch = wl3_shot_probe_param(mob, WL3_SHOT_PARAM_COMBAT_CROUCH);
    line.crouch_param = wl3_shot_probe_param(mob, WL3_SHOT_PARAM_CROUCH);
    line.state = wl3_shot_probe_action_state(mob);
    (void)wl3_shot_format_crouch_rpc(text, sizeof(text), &line);
    wl3_debug("%s", text);
}

/* hookgen.py windows, all exact, one alias at each RVA, no relative operand in the stolen bytes, each found once in the
 * image (24 bytes; ExecuteAttack's 32, as its first 24 also open another method; OnStateEnter's 27, to its first
 * instruction end past 24):
 * AIAction_EnterCoverReadyAnimation$$Activate RVA 0xEB3FE0 and AIAction_EnterCoverReadyAnimation$$IsComplete 0xEB4120,
 * AIAction_ExitCoverReadyAnimation$$Activate 0xEB43B0 and $$IsComplete 0xEB4460: push rbx / sub rsp,40h or 20h (6 stolen)
 * / cmp byte [rip+..],0 / mov rbx,rcx / jne / mov ecx,[rip+..].
 * AIAction_Attack$$Activate RVA 0xEAC8F0: mov [rsp+8],rcx (5 stolen) / push rbx / sub rsp,90h / cmp byte [rip+..],0 /
 * mov rbx,rcx / jne.
 * Mob$$ExecuteAttack(AttackResult, bool, bool, int) RVA 0x81D710: mov [rsp+10h],rbx (5 stolen) / two more spills /
 * push r14 / sub rsp,40h / cmp byte [rip+..]; its only callers are AIAction_Attack.Attack's two calls (0x180EAE796,
 * 0x180EAE7ED), and MobAnimationEventHandler.Handle_Attack tail-jumps into Attack's entry. The four cover-ready methods
 * and Activate are virtual slots 16 and 17, so an entry hook sees every call.
 * SetReadyStateMachine$$OnStateEnter RVA 0x2B79100: mov [rsp+8],rbx (5 stolen) / mov [rsp+10h],rbp / mov [rsp+18h],rsi /
 * push rdi / sub rsp,20h / cmp byte [rip+..],0. It is StateMachineBehaviour's virtual slot 4, which Unity calls as the
 * animator enters a state that carries the behaviour, and has no direct callers. Its 36-byte AnimatorStateInfo comes by
 * reference under the x64 convention, as the by-value parameter declares it.
 * Mob$$SetCrouched RVA 0x82FC50 and Mob$$SetUncrouched 0x831230: push rbx / sub rsp,30h or 20h (6 stolen) /
 * cmp byte [rip+..],0 / mov rbx,rcx / jne / mov ecx,[rip+..]. Not virtual; wl3_shot_crouch_rows has every call into each.
 * MobAnimManager$$Uncrouch RVA 0xAC0720: sub rsp,28h / mov rax,[rcx+18h] (8 stolen) / test / je / mov rcx,[rcx+60h] /
 * test / je / mov edx,[rax+60h] / xor r9d,r9d / xor r8d,r8d (31 bytes, as the first 28 are also Crouch's, whose entry
 * hook is anim_crouch_api's), then the tail jump to Animator.SetBool. Not virtual.
 * MobAnimManager$$SetAnimationController(RuntimeAnimatorController, bool) RVA 0xABDE00: mov [rsp+18h],rbp (5 stolen) /
 * push rsi / push rdi / push r13 / push r14 / push r15 / sub rsp,30h / cmp byte [rip+..],0. */
static const unsigned char enter_activate_bytes[] = {0x40, 0x53, 0x48, 0x83, 0xec, 0x40, 0x80, 0x3d, 0xdd, 0xf2, 0xd2, 0x02,
                                                     0x00, 0x48, 0x8b, 0xd9, 0x75, 0x12, 0x8b, 0x0d, 0x10, 0xcb, 0x61, 0x02};
static const unsigned char enter_complete_bytes[] = {0x40, 0x53, 0x48, 0x83, 0xec, 0x20, 0x80, 0x3d, 0x9e, 0xf1, 0xd2, 0x02,
                                                     0x00, 0x48, 0x8b, 0xd9, 0x75, 0x12, 0x8b, 0x0d, 0x1c, 0xca, 0x61, 0x02};
static const unsigned char exit_activate_bytes[] = {0x40, 0x53, 0x48, 0x83, 0xec, 0x20, 0x80, 0x3d, 0x11, 0xef, 0xd2, 0x02,
                                                    0x00, 0x48, 0x8b, 0xd9, 0x75, 0x12, 0x8b, 0x0d, 0xf0, 0xc7, 0x61, 0x02};
static const unsigned char exit_complete_bytes[] = {0x40, 0x53, 0x48, 0x83, 0xec, 0x20, 0x80, 0x3d, 0x62, 0xee, 0xd2, 0x02,
                                                    0x00, 0x48, 0x8b, 0xd9, 0x75, 0x12, 0x8b, 0x0d, 0x90, 0xc7, 0x61, 0x02};
static const unsigned char attack_activate_bytes[] = {0x48, 0x89, 0x4c, 0x24, 0x08, 0x53, 0x48, 0x81, 0xec, 0x90, 0x00, 0x00,
                                                      0x00, 0x80, 0x3d, 0xad, 0x69, 0xd3, 0x02, 0x00, 0x48, 0x8b, 0xd9, 0x75};
static const unsigned char execute_bytes[] = {0x48, 0x89, 0x5c, 0x24, 0x10, 0x48, 0x89, 0x6c, 0x24, 0x18, 0x48, 0x89, 0x74, 0x24, 0x20, 0x41,
                                              0x56, 0x48, 0x83, 0xec, 0x40, 0x80, 0x3d, 0x63, 0x97, 0x36, 0x03, 0x00, 0x41, 0x0f, 0xb6, 0xf1};
static const unsigned char state_enter_bytes[] = {0x48, 0x89, 0x5c, 0x24, 0x08, 0x48, 0x89, 0x6c, 0x24, 0x10, 0x48, 0x89, 0x74, 0x24,
                                                  0x18, 0x57, 0x48, 0x83, 0xec, 0x20, 0x80, 0x3d, 0x48, 0x93, 0x08, 0x01, 0x00};
static const unsigned char set_crouched_bytes[] = {0x40, 0x53, 0x48, 0x83, 0xec, 0x30, 0x80, 0x3d, 0xdd, 0x71, 0x35, 0x03,
                                                   0x00, 0x48, 0x8b, 0xd9, 0x75, 0x12, 0x8b, 0x0d, 0x88, 0xd2, 0xca, 0x02};
static const unsigned char set_uncrouched_bytes[] = {0x40, 0x53, 0x48, 0x83, 0xec, 0x20, 0x80, 0x3d, 0xfe, 0x5b, 0x35, 0x03,
                                                     0x00, 0x48, 0x8b, 0xd9, 0x75, 0x12, 0x8b, 0x0d, 0x10, 0xbf, 0xca, 0x02};
static const unsigned char uncrouch_bytes[] = {0x48, 0x83, 0xec, 0x28, 0x48, 0x8b, 0x41, 0x18, 0x48, 0x85, 0xc0, 0x74, 0x1b, 0x48, 0x8b, 0x49,
                                               0x60, 0x48, 0x85, 0xc9, 0x74, 0x12, 0x8b, 0x50, 0x60, 0x45, 0x33, 0xc9, 0x45, 0x33, 0xc0};
static const unsigned char controller_bytes[] = {0x48, 0x89, 0x6c, 0x24, 0x18, 0x56, 0x57, 0x41, 0x55, 0x41, 0x56, 0x41,
                                                 0x57, 0x48, 0x83, 0xec, 0x30, 0x80, 0x3d, 0x99, 0xac, 0x0c, 0x03, 0x00};
static const wl3_hook hooks[] = {
    {{"AIAction_EnterCoverReadyAnimation$$Activate", 0xEB3FE0, enter_activate_bytes, NULL, sizeof(enter_activate_bytes), NULL, 0}, 6,
     (void *)enter_activate_detour, &enter_activate_original},
    {{"AIAction_EnterCoverReadyAnimation$$IsComplete", 0xEB4120, enter_complete_bytes, NULL, sizeof(enter_complete_bytes), NULL, 0}, 6,
     (void *)enter_complete_detour, &enter_complete_original},
    {{"AIAction_ExitCoverReadyAnimation$$Activate", 0xEB43B0, exit_activate_bytes, NULL, sizeof(exit_activate_bytes), NULL, 0}, 6,
     (void *)exit_activate_detour, &exit_activate_original},
    {{"AIAction_ExitCoverReadyAnimation$$IsComplete", 0xEB4460, exit_complete_bytes, NULL, sizeof(exit_complete_bytes), NULL, 0}, 6,
     (void *)exit_complete_detour, &exit_complete_original},
    {{"AIAction_Attack$$Activate", 0xEAC8F0, attack_activate_bytes, NULL, sizeof(attack_activate_bytes), NULL, 0}, 5,
     (void *)attack_activate_detour, &attack_activate_original},
    {{"Mob$$ExecuteAttack", 0x81D710, execute_bytes, NULL, sizeof(execute_bytes), NULL, 0}, 5, (void *)execute_detour, &execute_original},
    {{"SetReadyStateMachine$$OnStateEnter", 0x2B79100, state_enter_bytes, NULL, sizeof(state_enter_bytes), NULL, 0}, 5, (void *)state_enter_detour,
     &state_enter_original},
    {{"Mob$$SetCrouched", 0x82FC50, set_crouched_bytes, NULL, sizeof(set_crouched_bytes), NULL, 0}, 6, (void *)set_crouched_detour,
     &set_crouched_original},
    {{"Mob$$SetUncrouched", 0x831230, set_uncrouched_bytes, NULL, sizeof(set_uncrouched_bytes), NULL, 0}, 6, (void *)set_uncrouched_detour,
     &set_uncrouched_original},
    {{"MobAnimManager$$Uncrouch", 0xAC0720, uncrouch_bytes, NULL, sizeof(uncrouch_bytes), NULL, 0}, 8, (void *)uncrouch_detour, &uncrouch_original},
    {{"MobAnimManager$$SetAnimationController", 0xABDE00, controller_bytes, NULL, sizeof(controller_bytes), NULL, 0}, 5, (void *)controller_detour,
     &controller_original},
};
/* SetAnimationController's deferred Crouch, VA 0x180ABE2FD..0x180ABE316: mov r9b,1 (replaceExistingCall) / xor r8d,r8d
 * (checkForDuplicates) / mov [rsp+20h],r13 (no MethodInfo) / mov rcx,rsi (the Action built at 0x180ABE2D2 on
 * Method$MobAnimManager.Crouch, loaded at 0x180ABE2BF) / call LifeCycleManager.CallAfterRealTimeSeconds /
 * cmp byte [rdi+99h],r13b (wasMoving). Its xmm1 is the 0.01 s loaded at 0x180ABE2F5. The image references that
 * MethodInfo nowhere else, so this call is the only place a deferred Crouch is scheduled. */
static const unsigned char schedule_bytes[] = {0x41, 0xb1, 0x01, 0x45, 0x33, 0xc0, 0x4c, 0x89, 0x6c, 0x24, 0x20, 0x48, 0x8b,
                                               0xce, 0xe8, 0xe0, 0x13, 0xdb, 0x01, 0x44, 0x38, 0xaf, 0x99, 0x00, 0x00, 0x00};
static const wl3_fixup schedule_fixups[] = {{15, 19, WL3_REL32}};
static const wl3_patch patches[] = {
    {{"shot_timing.deferred_crouch_call", 0xABE2FDu, schedule_bytes, NULL, sizeof(schedule_bytes), schedule_fixups, WL3_COUNT(schedule_fixups)}, 14, 5,
     WL3_CALL, NULL, 0, (void *)schedule_redirect},
};
static const wl3_offset_check offsets[] = {
    {"", "AIAction", "mob", ACTION_MOB},
    {"", "AIAction_EnterCoverReadyAnimation", "delayExiting", COVER_DELAY_EXITING},
    {"", "AIAction_EnterCoverReadyAnimation", "complete", ENTER_COMPLETE},
    {"", "AIAction_EnterCoverReadyAnimation", "expectedState", ENTER_EXPECTED},
    {"", "AIAction_ExitCoverReadyAnimation", "delayExiting", COVER_DELAY_EXITING},
    {"", "AIAction_ExitCoverReadyAnimation", "complete", EXIT_COMPLETE},
    {"", "AIAction_ExitCoverReadyAnimation", "expectedState", EXIT_EXPECTED},
    {"", "AIAction_Attack", "ambushAttack", ATTACK_AMBUSH},
    {"", "AIAction_Attack", "isScripted", ATTACK_SCRIPTED},
    {"", "AIAction_Attack", "activationTime", ATTACK_ACTIVATION_TIME},
    {"", "Mob", "inCombat", MOB_IN_COMBAT},
    {"", "Mob", "animManager", MOB_ANIM},
    {"", "Mob", "coverType", MOB_COVER_TYPE},
    {"", "Mob", "faction", MOB_FACTION},
    {"", "MobAnimManager", "aimReadyState", ANIM_AIM_READY},
    {"UnityEngine.Networking", "NetworkBehaviour", "m_MyView", BEHAVIOUR_VIEW},
    {"UnityEngine.Networking", "NetworkIdentity", "m_NetId", IDENTITY_NET_ID},
};
static int post(void) {
    class_of = (Il2CppClass * (*)(Il2CppObject *)) wl3_il2cpp_export("il2cpp_object_get_class");
    assignable = (bool (*)(Il2CppClass *, Il2CppClass *))wl3_il2cpp_export("il2cpp_class_is_assignable_from");
    pc_class = wl3_class("", "Pc");
    netid_m = wl3_method(wl3_class("UnityEngine.Networking", "NetworkBehaviour"), "get_netId", 0);
    if (!class_of || !assignable || !pc_class || !netid_m) {
        wl3_log("shot_timing post_init FAIL: binding (class test=%d Pc=%d NetworkBehaviour.get_netId=%d)", class_of && assignable, pc_class != NULL,
                netid_m != NULL);
        return 0;
    }
    if (!wl3_rrf_set_fire_observer(bullet_arrived)) {
        wl3_log("shot_timing post_init FAIL: refill_return_fix's RpcFireBullet observer is another feature's");
        return 0;
    }
    if (!wl3_combat_queue_set_attack_added_observer(attack_added)) {
        (void)wl3_rrf_set_fire_observer(NULL);
        wl3_log("shot_timing post_init FAIL: combat_queue's attack-added observer is another feature's");
        return 0;
    }
    if (!wl3_combat_phase_camera_set_skip_observer(framing_skipped)) {
        (void)wl3_rrf_set_fire_observer(NULL);
        (void)wl3_combat_queue_set_attack_added_observer(NULL);
        wl3_log("shot_timing post_init FAIL: combat_phase_camera's skip observer is another feature's");
        return 0;
    }
    wl3_shot_probe_bind();
    wl3_log("shot_timing probe: cover lines carry the animator at each step's start and end, fire lines the step, the facing error "
            "and the pose; aimready lines at debug (a %u-line burst, one line per %u ms after it, at most %u)",
            WL3_SHOT_AIMREADY_BURST, WL3_SHOT_AIMREADY_REFILL_MS, WL3_SHOT_AIMREADY_TOTAL);
    if (wl3_move_sync_set_look_observer(look_arrived))
        wl3_log("shot_timing probe: look lines at debug while combat_move_sync runs, through its look-at observer (a %u-line burst, "
                "one line per %u ms after it, at most %u)",
                WL3_SHOT_LOOK_BURST, WL3_SHOT_LOOK_REFILL_MS, WL3_SHOT_LOOK_TOTAL);
    else wl3_log("shot_timing probe: no look lines: combat_move_sync's look-at observer is another feature's");
    wl3_log("shot_timing probe: crouch lines for a player's character in or out of a fight, at debug: Mob.SetCrouched and SetUncrouched "
            "(a %u-line burst, one line per %u ms after it, at most %u), MobAnimManager.Crouch and Uncrouch (%u, %u ms, %u) and "
            "SetAnimationController (%u, %u ms, %u); at info a Crouch or Uncrouch that disagrees with isCrouched or whose bool didn't take, "
            "or a Crouch that anim_crouch_api's guard skipped (%u, %u ms, %u), and a cover-ready step that starts with combatCrouch up and "
            "isCrouched 0 (%u, %u ms, %u)",
            WL3_SHOT_CROUCH_BURST, WL3_SHOT_CROUCH_REFILL_MS, WL3_SHOT_CROUCH_TOTAL, WL3_SHOT_BOOL_BURST, WL3_SHOT_BOOL_REFILL_MS, WL3_SHOT_BOOL_TOTAL,
            WL3_SHOT_CONTROLLER_BURST, WL3_SHOT_CONTROLLER_REFILL_MS, WL3_SHOT_CONTROLLER_TOTAL, WL3_SHOT_BOOL_INFO_BURST, WL3_SHOT_BOOL_INFO_REFILL_MS,
            WL3_SHOT_BOOL_INFO_TOTAL, WL3_SHOT_MISMATCH_BURST, WL3_SHOT_MISMATCH_REFILL_MS, WL3_SHOT_MISMATCH_TOTAL);
    if (!wl3_anim_crouch_set_observer(crouch_observed))
        wl3_log("shot_timing probe: no crouchbool lines for MobAnimManager.Crouch: anim_crouch_api's observer is another feature's");
    if (wl3_move_sync_set_crouch_observer(crouch_rpc_arrived))
        wl3_log("shot_timing probe: crouchrpc lines at debug while combat_move_sync runs, through its crouch observer (a %u-line burst, "
                "one line per %u ms after it, at most %u)",
                WL3_SHOT_CROUCH_RPC_BURST, WL3_SHOT_CROUCH_RPC_REFILL_MS, WL3_SHOT_CROUCH_RPC_TOTAL);
    else wl3_log("shot_timing probe: no crouchrpc lines: combat_move_sync's crouch observer is another feature's");
    wl3_log("shot_timing ready: for a player's character in a fight, each cover-ready step's end (one matched at its start at debug), "
            "each attack's first fire event and its bullets on every peer while refill_return_fix's RpcFireBullet hook runs (later "
            "shots, and later bullets within %u ms of a fire event, at debug); matched cover lines and later info bullet lines a %u-line burst, "
            "one line per %u ms after it, at most %u lines each; timed-out cover lines and each attack's first fire and bullet lines always",
            WL3_SHOT_LATE_BULLET_MS, WL3_TURNLOG_BURST, WL3_TURNLOG_REFILL_MS, WL3_TURNLOG_TOTAL);
    return 1;
}
static const char *const deps[] = {"ui_api", "anim_crouch_api"};
static wl3_feature shot_timing = {"shot_timing", 0, patches, WL3_COUNT(patches), hooks, WL3_COUNT(hooks), offsets, WL3_COUNT(offsets), post, deps,
                                  WL3_COUNT(deps), 0, 0};
WL3_REGISTER(shot_timing);
