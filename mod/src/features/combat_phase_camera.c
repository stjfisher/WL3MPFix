/* combat_phase_camera: during a shared player phase your camera moves for your own characters' actions only, an attack
 * in the phase's fight doesn't wait for this peer's camera framing, and the host's open precision-strike window doesn't
 * hold the attacks on its copies (docs/COMBAT.md, "Shared player turns"). The rules are in combat_phase_camera_logic.c;
 * the build checks every caller of the movers these rules judge against the classified table in
 * mod/test/combat_phase_camera_sites.c. With no phase in the unit's fight on this peer every site runs the base game's
 * code. */
#include "../core/early.h"
#include "../core/il2cpp.h"
#include "../game/players.h"
#include "ui_api.h"
#include "combat_gate.h"
#include "combat_phase_api.h"
#include "combat_phase_camera_api.h"
#include "combat_turnlog_logic.h"
#include <intrin.h>

#pragma intrinsic(_ReturnAddress)

#define F(t, p, o) (*(t *)((unsigned char *)(p) + (o)))
#define ACTION_MOB 0x10u
#define MOB_ZONE 0x88u
#define MOB_FACTION 0x164u
#define ATTACK_AREA 0x48u
#define ATTACK_HIGH_IMPACT 0x50u
#define ARRAY_LENGTH 0x18u
#define ARRAY_ITEMS 0x20u
#define PERCEIVED_PLAYER 0x18u
#define BEHAVIOUR_VIEW 0x28u
#define IDENTITY_NET_ID 0x34u
#define INPUT_SELECTED 0x58u
#define CAMERA_STATE 0x18u
#define CAMERA_CENTER 0x20u
#define CAMERA_PC_SUBJECT 0x28u
#define CAMERA_FOLLOWING_MOB 0x36u
#define CAMERA_FOLLOWING_OBJECT 0x38u
#define CAMERA_FOLLOW_MOB 0x40u
#define CAMERA_FOLLOW_OBJECT 0x48u
#define FREE_LOOK_RVA 0xFEE8B0u
#define UPDATE_FRAMING_RETURN 0xEB235Cu
#define DEFAULT_PACE_MS 1000u

static wl3_feature combat_phase_camera;
static Il2CppClass *mob_class, *pc_class, *input_class, *camera_class;
static FieldInfo *input_field, *camera_field;
static const MethodInfo *free_look_m;
static Il2CppClass *(*class_of)(Il2CppObject *);
static bool (*assignable)(Il2CppClass *, Il2CppClass *);
static const MethodInfo *base_enter_m;
static wl3_cam_counters counters;
static volatile LONG bypass, arm = WL3_CAM_ARM_RULE, pace_ms = DEFAULT_PACE_MS, triggers_anywhere;
static ULONGLONG pace_until;
static uint32_t logged_phase[WL3_CAM_SITES];
static wl3_turnlog_rate refusal_rate;
static wl3_cam_wait_clock framing_wait;

const char *wl3_cam_site_name(wl3_cam_site site) {
    static const char *const names[WL3_CAM_SITES] = {"walk", "Kodiak walk", "ambush", "framing", "perceived snap", "trigger", "pre-phase follow"};
    return site >= 0 && site < WL3_CAM_SITES ? names[site] : "?";
}

/* ---- units (field reads and the runtime's class test, safe inside a gate) ---- */
static bool is_a(void *object, Il2CppClass *klass) {
    return object && klass && class_of && assignable && assignable(klass, class_of((Il2CppObject *)object));
}
static wl3_cam_unit unit_of(void *object) {
    wl3_cam_unit unit = {false, false, 0};
    if (!is_a(object, mob_class)) return unit;
    unit.present = true;
    unit.pc = is_a(object, pc_class);
    unit.faction = F(int, object, MOB_FACTION);
    return unit;
}
uint32_t wl3_cam_net_id(void *behaviour) {
    void *view = behaviour ? F(void *, behaviour, BEHAVIOUR_VIEW) : NULL;
    return view ? F(uint32_t, view, IDENTITY_NET_ID) : 0;
}
int wl3_cam_faction_of(void *object) {
    wl3_cam_unit unit = unit_of(object);
    return unit.present ? unit.faction : -1;
}
typedef struct {
    uint32_t phase, unit, target;
    int faction;
} sighting;
static const wl3_phase *phase_of(void *mob, wl3_cam_unit unit, sighting *seen) {
    const wl3_phase *view = unit.present ? wl3_combat_phase_view(F(void *, mob, MOB_ZONE), NULL) : NULL;
    seen->phase = view ? view->id : 0;
    seen->faction = unit.faction;
    seen->unit = unit.present ? wl3_cam_net_id(mob) : 0;
    return view;
}
static wl3_cam_verdict follow_verdict(void *mob, sighting *seen) {
    wl3_cam_unit unit = unit_of(mob);
    return wl3_cam_follow(phase_of(mob, unit, seen) != NULL, wl3_local_faction(), unit);
}
static wl3_cam_involved involve_list(wl3_cam_involved involved, int local, void *array) {
    size_t n = array ? F(size_t, array, ARRAY_LENGTH) : 0;
    for (size_t i = 0; i < n; ++i) involved = wl3_cam_involve(involved, local, unit_of(F(void *, array, ARRAY_ITEMS + i * sizeof(void *))));
    return involved;
}
/* AIAction_Attack.Activate's call ShouldFocusCamera(mob, target): rdx the attacker, r8 the target, rbx the action. */
static wl3_cam_verdict frame_verdict(const wl3_combat_frame *r, sighting *seen) {
    void *attacker = (void *)r->rdx, *target = (void *)r->r8, *action = (void *)r->rbx;
    wl3_cam_unit unit = unit_of(attacker);
    wl3_cam_involved targets = {false, false};
    int local = wl3_local_faction();
    if (!phase_of(attacker, unit, seen)) return WL3_CAM_BASE;
    seen->target = wl3_cam_net_id(target);
    targets = wl3_cam_involve(targets, local, unit_of(target));
    targets = involve_list(targets, local, F(void *, action, ATTACK_AREA));
    targets = involve_list(targets, local, F(void *, action, ATTACK_HIGH_IMPACT));
    return wl3_cam_frame(local, (wl3_cam_arm)arm, unit, targets);
}

/* ---- refusals: counted, the first per site and phase logged ---- */
static bool admit(void) {
    unsigned dropped = 0;
    wl3_turnlog_verdict verdict = wl3_turnlog_rate_take(&refusal_rate, GetTickCount64(), &dropped);
    if (verdict == WL3_TURNLOG_DROP) return false;
    if (dropped) wl3_log("combat_phase_camera: %u refusal lines were dropped by the rate limit", dropped);
    if (verdict == WL3_TURNLOG_WRITE_LAST) wl3_log("combat_phase_camera: the refusal lines reach their limit after this one");
    return true;
}
static bool refuse(wl3_cam_site site, wl3_cam_verdict verdict, const sighting *seen) {
    if (verdict == WL3_CAM_BASE) return false;
    if (bypass) {
        ++counters.bypassed[site];
        wl3_debug("combat_phase_camera: phase %u: the %s for faction %d's unit %u (target %u) would be refused; LOCAL TEST bypass runs it",
                  seen->phase, wl3_cam_site_name(site), seen->faction, seen->unit, seen->target);
        return false;
    }
    ++counters.refused[site];
    if (verdict == WL3_CAM_REFUSE_PACED) {
        ++counters.paced;
        pace_until = GetTickCount64() + (ULONGLONG)pace_ms;
    }
    if (logged_phase[site] != seen->phase && admit()) {
        logged_phase[site] = seen->phase;
        wl3_log("combat_phase_camera: phase %u: the %s for faction %d's unit %u (target %u) was refused on this peer (local faction %d, %s; "
                "%u refused here so far)",
                seen->phase, wl3_cam_site_name(site), seen->faction, seen->unit, seen->target, wl3_local_faction(), wl3_cam_verdict_name(verdict),
                counters.refused[site]);
    } else {
        wl3_debug("combat_phase_camera: phase %u: the %s for faction %d's unit %u (target %u) was refused (%s)", seen->phase, wl3_cam_site_name(site),
                  seen->faction, seen->unit, seen->target, wl3_cam_verdict_name(verdict));
    }
    return true;
}

/* ---- sites ---- */
#define GATE_COUNT ((unsigned)WL3_CAM_SITE_TRIGGER)
__declspec(align(4096)) static unsigned char gates[4096];
static void *gate_original[GATE_COUNT];
typedef void (*trigger_enter_fn)(void *self, void *other, const MethodInfo *m);
static trigger_enter_fn trigger_enter_original;
static void trigger_enter_detour(void *self, void *other, const MethodInfo *m);
typedef bool (*framing_finished_fn)(void *camera, const MethodInfo *m);
static framing_finished_fn framing_finished_original;
static bool framing_finished_detour(void *camera, const MethodInfo *m);
typedef void (*strike_window_fn)(void *window, const MethodInfo *m);
static strike_window_fn strike_enable_original, strike_disable_original;
static void strike_enable_detour(void *window, const MethodInfo *m);
static void strike_disable_detour(void *window, const MethodInfo *m);
typedef void (*update_fn)(void *attack, const MethodInfo *m);
static update_fn update_original;
static void update_detour(void *attack, const MethodInfo *m);
static const unsigned char walk_expected[] = {0xe8, 0xd7, 0xf8, 0x7e, 0x00, 0x33, 0xd2, 0x48, 0x8b, 0xcb, 0xe8, 0x9d, 0x0d, 0x56, 0x00, 0x48};
static const unsigned char walk_car_expected[] = {0xe8, 0x20, 0x9b, 0x3f, 0x00, 0x33, 0xd2, 0x48, 0x8b, 0xcb, 0xe8, 0xe6, 0x3d, 0x7f, 0x01, 0x48};
static const unsigned char ambush_expected[] = {0xe8, 0xef, 0x10, 0x13, 0x00, 0xb0, 0x01, 0x48, 0x8b, 0x7c, 0x24, 0x30, 0x48, 0x83, 0xc4, 0x20};
static const unsigned char frame_expected[] = {0xe8, 0x3b, 0x7f, 0x1f, 0x00, 0x84, 0xc0, 0x0f, 0x84, 0xb6, 0x00, 0x00, 0x00, 0x48, 0x8b, 0x4b};
static const unsigned char perceived_expected[] = {0xe8, 0x98, 0x60, 0x50, 0x00, 0x48, 0x8b, 0x74, 0x24, 0x68, 0x48, 0x8b, 0x6c, 0x24, 0x60, 0x48};
/* TriggerIncludeInFrame.DoOnTriggerEnter: mov [rsp+10h],rbx; push rdi; sub rsp,60h; cmp byte [rip+...],0; mov rbx,rdx;
 * mov rdi,rcx; jne */
static const unsigned char trigger_enter_expected[] = {0x48, 0x89, 0x5c, 0x24, 0x10, 0x57, 0x48, 0x83, 0xec, 0x60, 0x80, 0x3d,
                                                       0x30, 0x11, 0xe2, 0x02, 0x00, 0x48, 0x8b, 0xda, 0x48, 0x8b, 0xf9, 0x75};
/* CameraManager.get_IsFramingFinished: push rbx; sub rsp,20h; cmp byte [rip+...],0; mov rbx,rcx; jne; mov ecx,[rip+...] */
static const unsigned char framing_finished_expected[] = {0x40, 0x53, 0x48, 0x83, 0xec, 0x20, 0x80, 0x3d, 0xf6, 0x5c, 0xbe, 0x02,
                                                          0x00, 0x48, 0x8b, 0xd9, 0x75, 0x12, 0x8b, 0x0d, 0xf0, 0x21, 0x50, 0x02};
/* PrecisionStrikeWindow.OnEnable: push rdi; sub rsp,20h; cmp byte [rip+...],0; mov rdi,rcx; jne; mov ecx,[rip+...] */
static const unsigned char strike_enable_expected[] = {0x40, 0x57, 0x48, 0x83, 0xec, 0x20, 0x80, 0x3d, 0xe3, 0x85, 0x1b, 0x03,
                                                       0x00, 0x48, 0x8b, 0xf9, 0x75, 0x12, 0x8b, 0x0d, 0xa4, 0xaa, 0xb0, 0x02};
/* PrecisionStrikeWindow.OnDisable: mov [rsp+8],rbx; push rdi; sub rsp,20h; cmp byte [rip+...],0; mov rbx,rcx; jne; mov ecx */
static const unsigned char strike_disable_expected[] = {0x48, 0x89, 0x5c, 0x24, 0x08, 0x57, 0x48, 0x83, 0xec, 0x20, 0x80, 0x3d,
                                                        0xa0, 0x86, 0x1b, 0x03, 0x00, 0x48, 0x8b, 0xd9, 0x75, 0x12, 0x8b, 0x0d};
/* AIAction_Attack.Update: push rbx; sub rsp,40h; cmp byte [rip+...],0; mov rbx,rcx; jne; mov ecx,[rip+...] */
static const unsigned char update_expected[] = {0x40, 0x53, 0x48, 0x83, 0xec, 0x40, 0x80, 0x3d, 0xe0, 0x0f, 0xd3, 0x02,
                                                0x00, 0x48, 0x8b, 0xd9, 0x75, 0x12, 0x8b, 0x0d, 0xb4, 0xe5, 0x61, 0x02};
static const wl3_fixup rel32_first[] = {{1, 5, WL3_REL32}};
#define GATE(i) (gates + (i) * WL3_COMBAT_GATE_BYTES)
static const wl3_hook camera_hooks[] = {
    {{"combat_phase_camera.WALK", 0x7FE814, walk_expected, NULL, sizeof(walk_expected), rel32_first, WL3_COUNT(rel32_first)}, 5, GATE(WL3_CAM_SITE_WALK), &gate_original[WL3_CAM_SITE_WALK]},
    {{"combat_phase_camera.WALK_CAR", 0xBF45CB, walk_car_expected, NULL, sizeof(walk_car_expected), rel32_first, WL3_COUNT(rel32_first)}, 5, GATE(WL3_CAM_SITE_WALK_CAR), &gate_original[WL3_CAM_SITE_WALK_CAR]},
    {{"combat_phase_camera.AMBUSH", 0xEBD06C, ambush_expected, NULL, sizeof(ambush_expected), rel32_first, WL3_COUNT(rel32_first)}, 5, GATE(WL3_CAM_SITE_AMBUSH), &gate_original[WL3_CAM_SITE_AMBUSH]},
    {{"combat_phase_camera.FRAME", 0xEACEF0, frame_expected, NULL, sizeof(frame_expected), rel32_first, WL3_COUNT(rel32_first)}, 5, GATE(WL3_CAM_SITE_FRAME), &gate_original[WL3_CAM_SITE_FRAME]},
    {{"combat_phase_camera.PERCEIVED", 0xAF4213, perceived_expected, NULL, sizeof(perceived_expected), rel32_first, WL3_COUNT(rel32_first)}, 5, GATE(WL3_CAM_SITE_PERCEIVED), &gate_original[WL3_CAM_SITE_PERCEIVED]},
    {{"combat_phase_camera.trigger_enter", 0xDC1D70, trigger_enter_expected, NULL, sizeof(trigger_enter_expected), NULL, 0}, 5, (void *)trigger_enter_detour, &trigger_enter_original},
    {{"combat_phase_camera.framing_finished", 0xFFE270, framing_finished_expected, NULL, sizeof(framing_finished_expected), NULL, 0}, 6,
     (void *)framing_finished_detour, &framing_finished_original},
    {{"combat_phase_camera.strike_enable", 0x9CFB80, strike_enable_expected, NULL, sizeof(strike_enable_expected), NULL, 0}, 6, (void *)strike_enable_detour,
     &strike_enable_original},
    {{"combat_phase_camera.strike_disable", 0x9CFAC0, strike_disable_expected, NULL, sizeof(strike_disable_expected), NULL, 0}, 5,
     (void *)strike_disable_detour, &strike_disable_original},
    {{"combat_phase_camera.attack_update", 0xEB22D0, update_expected, NULL, sizeof(update_expected), NULL, 0}, 6, (void *)update_detour,
     &update_original}};

/* ---- gates (every peer): field reads, the phase view and continuations only ---- */
/* The gated calls (rel32, 5 bytes): Pc.StartedMoving's and Car.StartedMoving's Follow(Pc) (the mover in rdx),
 * AIAction_WaitForAmbushAttack.IsComplete's Follow(Mob) (its mob in rdx; mov al,1 follows), AIAction_Attack.Activate's
 * ShouldFocusCamera (false: the no-frame branch) and ReactionBarkController.OnNpcPerceivedPlayer's Snap (the event in
 * rdi). A gate's id is its site, its hook's index and its unit source's index. */
typedef enum { UNIT_RDX, UNIT_NOTICED, UNIT_ATTACK } unit_source;
static const unit_source gate_units[] = {[WL3_CAM_SITE_WALK] = UNIT_RDX, [WL3_CAM_SITE_WALK_CAR] = UNIT_RDX, [WL3_CAM_SITE_AMBUSH] = UNIT_RDX,
                                         [WL3_CAM_SITE_FRAME] = UNIT_ATTACK, [WL3_CAM_SITE_PERCEIVED] = UNIT_NOTICED};
_Static_assert(WL3_COUNT(gate_units) == GATE_COUNT, "one unit source per gate");
static uintptr_t gate_dispatch(wl3_combat_frame *r, unsigned int id) {
    sighting seen = {0, 0, 0, 0};
    wl3_cam_verdict verdict = WL3_CAM_BASE;
    const wl3_hook *hook;
    if (id >= GATE_COUNT) return 0;
    if (!wl3_feature_active(&combat_phase_camera)) return (uintptr_t)gate_original[id];
    switch (gate_units[id]) {
    case UNIT_RDX: verdict = follow_verdict((void *)r->rdx, &seen); break;
    case UNIT_NOTICED: verdict = follow_verdict(r->rdi ? F(void *, (void *)r->rdi, PERCEIVED_PLAYER) : NULL, &seen); break;
    case UNIT_ATTACK: verdict = frame_verdict(r, &seen); break;
    }
    if (!refuse((wl3_cam_site)id, verdict, &seen)) return (uintptr_t)gate_original[id];
    if (gate_units[id] == UNIT_ATTACK) r->rax = 0;
    hook = &camera_hooks[id];
    return (uintptr_t)wl3_rva(hook->site.rva + (DWORD)hook->stolen);
}

/* ---- the camera trigger (every peer): an entry detour, so managed calls are allowed ---- */
/* The walker as TriggerGeneric.DoOnTriggerEnter finds it: the collider's transform.parent's Pc. */
static void *walker_of(void *collider) {
    void *transform = collider ? wl3_ui_call(collider, "get_transform", 0, NULL) : NULL;
    void *parent = transform ? wl3_ui_call(transform, "get_parent", 0, NULL) : NULL;
    void *object = parent ? wl3_ui_call(parent, "get_gameObject", 0, NULL) : NULL;
    return object ? wl3_ui_component(object, "", "Pc") : NULL;
}
static wl3_cam_verdict trigger_verdict(void *walker, sighting *seen) {
    wl3_cam_unit unit = unit_of(walker);
    return wl3_cam_follow(phase_of(walker, unit, seen) != NULL || triggers_anywhere, wl3_local_faction(), unit);
}
/* Refused: only the base part runs (the walker's stop on layer 10, DoOnTrigger, DisableIfNeeded), not the framing, its
 * startTime and isActive, or the timed Deactivate that would undo it. */
static void trigger_enter_detour(void *self, void *other, const MethodInfo *m) {
    sighting seen = {0, 0, 0, 0};
    void *args[1];
    if (!wl3_feature_active(&combat_phase_camera) || (!wl3_combat_phase_runs_anywhere() && !triggers_anywhere) ||
        !refuse(WL3_CAM_SITE_TRIGGER, trigger_verdict(walker_of(other), &seen), &seen)) {
        trigger_enter_original(self, other, m);
        return;
    }
    args[0] = other;
    /* il2cpp_runtime_invoke calls the MethodInfo's own method pointer through its invoker (VA 0x1802B9CA6), with no
     * virtual dispatch, so this runs TriggerGeneric's body and not this override. */
    wl3_ui_invoke_checked(base_enter_m, self, args, NULL);
}

/* ---- a follow kept from before the phase: from combat_phase's view change on every peer, so managed calls are allowed ---- */
/* The per-frame follow (FollowUpdate's inlined DoCombatMobFollow, DoLerpedFollow for an object) has no gate, so a follow
 * of another player's character that the camera kept from before the phase would track that character's walks in it. */
static void *followed_by(void *camera) {
    void *subject = F(void *, camera, CAMERA_PC_SUBJECT);
    wl3_cam_follow_fields fields = {F(int, camera, CAMERA_STATE),
                                    F(bool, camera, CAMERA_FOLLOWING_MOB),
                                    F(bool, camera, CAMERA_FOLLOWING_OBJECT),
                                    wl3_ui_alive(F(void *, camera, CAMERA_FOLLOW_MOB)) != 0,
                                    wl3_ui_alive(F(void *, camera, CAMERA_FOLLOW_OBJECT)) != 0,
                                    wl3_ui_alive(F(void *, camera, CAMERA_CENTER)) != 0};
    switch (wl3_cam_followed(fields)) {
    case WL3_CAM_FOLLOWS_MOB: return F(void *, camera, CAMERA_FOLLOW_MOB);
    case WL3_CAM_FOLLOWS_OBJECT: return wl3_ui_component(F(void *, camera, CAMERA_FOLLOW_OBJECT), "", "Pc");
    case WL3_CAM_FOLLOWS_SUBJECT: return wl3_ui_alive(subject) ? subject : NULL;
    case WL3_CAM_FOLLOWS_NOTHING: break;
    }
    return NULL;
}
/* Ended as the game ends a follow (a right-click, the targeting mode, and FollowUpdate itself once its target is gone):
 * CameraManager.FreeLook, ClearStateInfo and then the free-look state, so the camera stays where it is. */
static void phase_starts(void *zone, const wl3_phase *view) {
    sighting seen = {view->id, 0, 0, 0};
    void *camera = NULL, *followed;
    wl3_cam_unit unit;
    if (!wl3_feature_active(&combat_phase_camera) || !wl3_static_read(camera_class, camera_field, &camera) || !camera || !(followed = followed_by(camera)))
        return;
    unit = unit_of(followed);
    if (unit.present) {
        seen.unit = wl3_cam_net_id(followed);
        seen.faction = unit.faction;
    }
    if (!refuse(WL3_CAM_SITE_PREPHASE_FOLLOW, wl3_cam_follow(unit.present && F(void *, followed, MOB_ZONE) == zone, wl3_local_faction(), unit), &seen))
        return;
    if (!wl3_ui_invoke_checked(free_look_m, camera, NULL, NULL))
        wl3_log("combat_phase_camera: phase %u: CameraManager.FreeLook failed, so the camera still follows faction %d's unit %u", seen.phase, seen.faction,
                seen.unit);
}

/* ---- the host's framing wait while its precision-strike window is open (entry hooks) ---- */
/* Open from OnEnable to OnDisable, which Unity also runs when an enabled window is destroyed. PrecisionStrikeWindow.Instance
 * isn't read: OnDestroy clears only Has's cache (+0x71), so the field can point at a destroyed window. */
static unsigned strike_windows;
static bool strike_logged;
static bool pacing(void) { return pace_until && GetTickCount64() < pace_until; }
static void strike_enable_detour(void *window, const MethodInfo *m) {
    if (wl3_feature_active(&combat_phase_camera) && !strike_windows++) {
        strike_logged = false;
        wl3_debug("combat_phase_camera: a precision-strike window opened on this peer");
    }
    strike_enable_original(window, m);
}
/* A close counts whatever the feature's state, so a count can't stay open; a missed open only leaves the base answer. */
static void strike_disable_detour(void *window, const MethodInfo *m) {
    if (strike_windows && !--strike_windows && wl3_feature_active(&combat_phase_camera))
        wl3_debug("combat_phase_camera: the precision-strike window closed on this peer (%u framing waits answered done so far)", counters.framing_done);
    strike_disable_original(window, m);
}
/* The fight get_IsFramingFinished itself reads: InputManager.instance's currentSelectedPc's. */
static const wl3_phase *selected_fight_phase(void) {
    void *input = NULL, *selected;
    if (!wl3_static_read(input_class, input_field, &input) || !input || !(selected = F(void *, input, INPUT_SELECTED))) return NULL;
    return wl3_combat_phase_view(F(void *, selected, MOB_ZONE), NULL);
}
/* ---- the attack whose AIAction_Attack.Update is running (an entry hook) ---- */
static void *updating_attack;
static void update_detour(void *attack, const MethodInfo *m) {
    void *outer = updating_attack;
    updating_attack = wl3_feature_active(&combat_phase_camera) ? attack : NULL;
    __try {
        update_original(attack, m);
    } __finally {
        updating_attack = outer;
    }
}
static bool attack_in_phase(const void *back) {
    void *mob;
    if (back != wl3_rva(UPDATE_FRAMING_RETURN) || !updating_attack) return false;
    mob = F(void *, updating_attack, ACTION_MOB);
    return mob && wl3_combat_phase_view(F(void *, mob, MOB_ZONE), NULL) != NULL;
}
static wl3_cam_skip_observer skip_observer;
int wl3_combat_phase_camera_set_skip_observer(wl3_cam_skip_observer observer) {
    if (observer && skip_observer && skip_observer != observer) return 0;
    skip_observer = observer;
    return 1;
}
static bool base_framing_finished(void *camera, const MethodInfo *m) {
    bool done = framing_finished_original(camera, m);
    wl3_cam_wait_sample(&framing_wait, !done, GetTickCount64());
    return done;
}
static bool framing_answer(void *camera, const MethodInfo *m, const void *back) {
    const wl3_phase *view = NULL;
    wl3_cam_framing_facts facts = {0, false, false, false, false};
    wl3_cam_framing answer;
    if (!wl3_feature_active(&combat_phase_camera)) return base_framing_finished(camera, m);
    facts.local = wl3_local_faction();
    if (strike_windows && facts.local == WL3_FACTION_HOST) view = selected_fight_phase();
    facts.strike_window = strike_windows != 0;
    facts.selected_in_phase = view != NULL;
    facts.pacing = pacing();
    facts.attack_in_phase = attack_in_phase(back);
    answer = wl3_cam_framing_finished(facts);
    if (answer != WL3_CAM_FRAMING_BASE) wl3_cam_wait_close(&framing_wait, GetTickCount64());
    switch (answer) {
    case WL3_CAM_FRAMING_DONE:
        ++counters.framing_done;
        if (!strike_logged) {
            strike_logged = true;
            if (admit())
                wl3_log("combat_phase_camera: phase %u: the host's precision-strike window is open, so its camera reports every framing done "
                        "(the ranged attacks on its copies don't wait for a framing it can't finish)",
                        view->id);
        }
        return true;
    case WL3_CAM_FRAMING_HELD: return false;
    case WL3_CAM_FRAMING_NO_WAIT:
        if (!framing_finished_original(camera, m)) {
            ++counters.framing_skipped;
            if (skip_observer) skip_observer(updating_attack);
        }
        return true;
    case WL3_CAM_FRAMING_BASE: break;
    }
    return base_framing_finished(camera, m);
}
static bool framing_finished_detour(void *camera, const MethodInfo *m) { return framing_answer(camera, m, _ReturnAddress()); }

/* ---- counters and local-test switches ---- */
int wl3_combat_phase_camera_active(void) { return wl3_feature_active(&combat_phase_camera); }
int wl3_combat_phase_camera_framing_wait_ms(uint64_t *out) {
    if (!out || !wl3_feature_active(&combat_phase_camera)) return 0;
    *out = wl3_cam_wait_ms(&framing_wait, GetTickCount64());
    return 1;
}
void wl3_combat_phase_camera_read(wl3_cam_counters *out) {
    if (!out) return;
    *out = counters;
    out->strike_windows = strike_windows;
}
static bool local_test(void) { return wl3_local_test() && wl3_settings()->debug_hooks; }
int wl3_combat_phase_camera_debug_bypass(int on) {
    if (!local_test()) return -1;
    if (on >= 0) {
        InterlockedExchange(&bypass, on != 0);
        wl3_log("combat_phase_camera LOCAL TEST bypass=%ld (this peer's camera sites run the base game and count what they'd refuse)", bypass);
    }
    return (int)bypass;
}
int wl3_combat_phase_camera_debug_arm(int which, unsigned ms) {
    if (!local_test() || which >= (int)WL3_CAM_ARMS) return -1;
    if (which >= 0) {
        InterlockedExchange(&arm, which);
        InterlockedExchange(&pace_ms, (LONG)ms);
        pace_until = 0;
        wl3_log("combat_phase_camera LOCAL TEST framing arm=%s pace=%u ms", wl3_cam_arm_name((wl3_cam_arm)which), ms);
    }
    return (int)arm;
}
int wl3_combat_phase_camera_debug_triggers_anywhere(int on) {
    if (!local_test()) return -1;
    if (on >= 0) {
        InterlockedExchange(&triggers_anywhere, on != 0);
        wl3_log("combat_phase_camera LOCAL TEST triggers anywhere=%ld (the trigger rule applies with no phase too)", triggers_anywhere);
    }
    return (int)triggers_anywhere;
}
unsigned wl3_combat_phase_camera_pace_ms(void) { return (unsigned)pace_ms; }

/* ---- binding ---- */
static const wl3_offset_check camera_offsets[] = {
    {"", "Mob", "combatZone", MOB_ZONE}, {"", "Mob", "faction", MOB_FACTION}, {"", "AIAction_Attack", "areaTargets", ATTACK_AREA},
    {"", "AIAction_Attack", "highImpactTargets", ATTACK_HIGH_IMPACT}, {"", "EventInfo_NpcPerceivedPlayer", "<Player>k__BackingField", PERCEIVED_PLAYER},
    {"UnityEngine.Networking", "NetworkBehaviour", "m_MyView", BEHAVIOUR_VIEW}, {"UnityEngine.Networking", "NetworkIdentity", "m_NetId", IDENTITY_NET_ID},
    {"", "InputManager", "currentSelectedPc", INPUT_SELECTED}, {"", "CameraManager", "myState", CAMERA_STATE}, {"", "CameraManager", "centerOnPc", CAMERA_CENTER},
    {"", "CameraManager", "pcSubject", CAMERA_PC_SUBJECT}, {"", "CameraManager", "isFollowingMob", CAMERA_FOLLOWING_MOB},
    {"", "CameraManager", "isFollowingObject", CAMERA_FOLLOWING_OBJECT},
    {"", "CameraManager", "followMob", CAMERA_FOLLOW_MOB}, {"", "CameraManager", "followObj", CAMERA_FOLLOW_OBJECT}, {"", "AIAction", "mob", ACTION_MOB}};
static int camera_post(void) {
    class_of = (Il2CppClass * (*)(Il2CppObject *)) wl3_il2cpp_export("il2cpp_object_get_class");
    assignable = (bool (*)(Il2CppClass *, Il2CppClass *))wl3_il2cpp_export("il2cpp_class_is_assignable_from");
    mob_class = wl3_class("", "Mob");
    pc_class = wl3_class("", "Pc");
    input_class = wl3_class("", "InputManager");
    input_field = input_class ? wl3_static_field(input_class, "instance") : NULL;
    camera_class = wl3_class("", "CameraManager");
    camera_field = camera_class ? wl3_static_field(camera_class, "instance") : NULL;
    free_look_m = wl3_ui_method_rva(camera_class, "FreeLook", FREE_LOOK_RVA);
    base_enter_m = wl3_ui_method_rva(wl3_class("", "TriggerGeneric"), "DoOnTriggerEnter", 0xDC06D0);
    if (!class_of || !assignable || !mob_class || !pc_class || !input_field || !camera_field || !free_look_m || !base_enter_m) {
        wl3_log("combat_phase_camera post_init FAIL: binding (class test=%d Mob=%d Pc=%d InputManager.instance=%d CameraManager.instance=%d "
                "CameraManager.FreeLook=%p TriggerGeneric.DoOnTriggerEnter=%p)",
                class_of && assignable, mob_class != NULL, pc_class != NULL, input_field != NULL, camera_field != NULL, (void *)free_look_m,
                (void *)base_enter_m);
        return 0;
    }
    /* The gate sites already jump into this page: install precedes post_init, and no fight can run in between. */
    if (!wl3_combat_gates_make(gates, sizeof(gates), GATE_COUNT, gate_dispatch)) {
        wl3_log("combat_phase_camera post_init FAIL: gate page");
        return 0;
    }
    wl3_combat_phase_set_start_observer(phase_starts);
    wl3_log("combat_phase_camera ready: in a shared player phase another player's walk, ambush, attack, noticed character and camera trigger "
            "don't move this peer's camera, a follow of another player's character kept from before the phase ends at its start, an attack "
            "in the phase's fight doesn't wait for this peer's camera framing, and the host's open precision-strike window doesn't hold "
            "attacks (%u gates, %u entry hooks)",
            GATE_COUNT, (unsigned)(WL3_COUNT(camera_hooks) - GATE_COUNT));
    return 1;
}
static const char *const camera_deps[] = {"combat_phase", "ui_api"};
static wl3_feature combat_phase_camera = {"combat_phase_camera", 0, NULL, 0, camera_hooks, WL3_COUNT(camera_hooks), camera_offsets, WL3_COUNT(camera_offsets),
                                          camera_post, camera_deps, WL3_COUNT(camera_deps), 0, 0};
WL3_REGISTER(combat_phase_camera);
