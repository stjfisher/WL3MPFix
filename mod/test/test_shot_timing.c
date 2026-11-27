#include "../src/features/shot_timing_logic.c"
#include "../src/features/shot_timing_probe.c"
#include "../src/features/shot_timing.c"
#include "../src/features/anim_crouch_api.c"
#include "../src/features/deferred_crouch_guard_logic.c"
#include "../src/features/deferred_crouch_guard.c"
#include "../src/features/combat_queue_api.h"
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const char *scenario = "";
static int errors, checks;
#define CHECK(x)                                                                                                         \
    do {                                                                                                                 \
        ++checks;                                                                                                        \
        if (!(x)) {                                                                                                      \
            printf("FAIL shot_timing %s: %s (line %d)\n", scenario, #x, __LINE__);                                       \
            ++errors;                                                                                                    \
        }                                                                                                                \
    } while (0)
static bool same(const char *written, const char *expected) {
    if (!strcmp(written, expected)) return true;
    printf("  expected: %s\n  written:  %s\n", expected, written);
    return false;
}
/* A line whose fields up to the probe's are exactly expected, with the probe's first field next: what a reader of the
 * line before the probe reads is unchanged. */
static bool same_head(const char *written, const char *expected, const char *next) {
    size_t n = strlen(expected);
    if (!strncmp(written, expected, n) && !strncmp(written + n, next, strlen(next))) return true;
    printf("  expected: %s%s...\n  written:  %s\n", expected, next, written);
    return false;
}
static bool ends_with(const char *written, const char *tail) {
    size_t n = strlen(written), k = strlen(tail);
    if (n >= k && !strcmp(written + n - k, tail)) return true;
    printf("  expected the end: %s\n  written:  %s\n", tail, written);
    return false;
}
static bool same_cover(const char *written, const char *expected) { return same_head(written, expected, " aimReadyStart="); }
static bool same_fire(const char *written, const char *expected) { return same_head(written, expected, " step="); }

/* ---- the game's layouts (dump.cs), which the models and fixtures use, so a wrong offset in the feature reads the wrong
 * field ---- */
#define G_ACTION_MOB 0x10u
#define G_DELAY_EXITING 0x40u
#define G_ENTER_START 0x50u
#define G_ENTER_COMPLETE 0x54u
#define G_ENTER_EXPECTED 0x58u
#define G_EXIT_START 0x44u
#define G_EXIT_COMPLETE 0x48u
#define G_EXIT_EXPECTED 0x4Cu
#define G_ATTACK_AMBUSH 0x7Cu
#define G_ATTACK_SCRIPTED 0xB0u
#define G_ATTACK_ACTIVATION 0x10Cu
#define G_MOB_IN_COMBAT 0x84u
#define G_MOB_ZONE 0x88u
#define G_MOB_ANIM 0xC0u
#define G_MOB_COVER 0x13Cu
#define G_MOB_FACTION 0x164u
#define G_AIM_READY 0x78u
#define G_VIEW 0x28u
#define G_NET_ID 0x34u
#define G_MOB_FX 0xC8u
#define G_MOB_ACTION_STATE 0x120u
#define G_MOB_SQUARE 0x128u
#define G_MOB_IN_COVER 0x138u
#define G_MOB_IS_CROUCHED 0x228u
#define G_ANIM_PARAMS 0x18u
#define G_ANIM_DIRECTION 0x28u
#define G_ANIM_HIGH_COVER 0x2Cu
#define G_ANIM_CROUCH 0x2Du
#define G_ANIM_MOB 0x50u
#define G_ANIM_ANIMATOR 0x60u
#define G_PARAM_AIM 0x24u
#define G_PARAM_COVER_BACK_READY 0x4Cu
#define G_PARAM_COVER_DIRECTION 0x50u
#define G_PARAM_COVER_READY 0x58u
#define G_PARAM_CROUCH 0x5Cu
#define G_PARAM_COMBAT_CROUCH 0x60u
#define G_PARAM_HIGH_COVER 0x9Cu
#define G_PARAM_RELOAD 0xBCu
#define G_RESULT_AIM 0x28u
#define G_READY_STATE 0x18u
#define G_READY_MOB 0x20u
#define G_READER_BUFFER 0x10u
#define G_BUFFER_BYTES 0x10u
#define G_BUFFER_POS 0x18u
#define G_ARRAY_LENGTH 0x18u
#define G_ARRAY_DATA 0x20u
#define G_STATE_HASH 0x0u
#define G_STATE_TIME 0xCu

/* ---- the framework and the runtime, faked ---- */
typedef struct {
    unsigned char raw[0x400];
} fobj;
#define LINES 64
typedef struct {
    bool debug;
    char text[1600];
} logged;
static logged lines[LINES];
static int logs, active = 1, api_active = 1, guard_active = 1, local = 0, exports_found = 1, pc_found = 1;
static uint32_t queue_count;
static wl3_rrf_fire_observer observer;
static wl3_cq_attack_observer added_observer;
static bool rrf_refuses, cq_refuses, camera_refuses, camera_known;
static uint64_t camera_wait;
static wl3_cam_skip_observer skip_observer;
static void record(bool debug, const char *fmt, va_list a) {
    logged *l = &lines[logs++ % LINES];
    l->debug = debug;
    vsnprintf(l->text, sizeof(l->text), fmt, a);
}
void wl3_log(const char *fmt, ...) {
    va_list a;
    va_start(a, fmt);
    record(false, fmt, a);
    va_end(a);
}
void wl3_debug(const char *fmt, ...) {
    va_list a;
    va_start(a, fmt);
    record(true, fmt, a);
    va_end(a);
}
int wl3_feature_active(const wl3_feature *f) {
    return (f == &shot_timing && active) || (f == &anim_crouch_api && api_active) || (f == &deferred_crouch_guard && guard_active);
}
int wl3_local_faction(void) { return local; }
bool wl3_is_player_faction(int faction) { return faction == 0 || faction == 1 || faction == 232; }
int wl3_rrf_set_fire_observer(wl3_rrf_fire_observer o) {
    if (o && rrf_refuses) return 0;
    observer = o;
    return 1;
}
int wl3_combat_queue_set_attack_added_observer(wl3_cq_attack_observer o) {
    if (o && cq_refuses) return 0;
    added_observer = o;
    return 1;
}
uint32_t wl3_combat_queue_count_of(uint32_t character, int faction) { return character == 4021 && faction == 1 ? queue_count : 0; }
int wl3_combat_phase_camera_framing_wait_ms(uint64_t *out) {
    if (!camera_known) return 0;
    *out = camera_wait;
    return 1;
}
int wl3_combat_phase_camera_set_skip_observer(wl3_cam_skip_observer o) {
    if (o && camera_refuses) return 0;
    skip_observer = o;
    return 1;
}
static char k_pc, k_npc;
#define K(name) ((Il2CppClass *)&name)
static Il2CppClass *fake_class_of(Il2CppObject *o) { return *(Il2CppClass **)o; }
static bool fake_assignable(Il2CppClass *k, Il2CppClass *c) { return k == c; }
FARPROC wl3_il2cpp_export(const char *name) {
    if (!exports_found) return NULL;
    if (!strcmp(name, "il2cpp_object_get_class")) return (FARPROC)fake_class_of;
    if (!strcmp(name, "il2cpp_class_is_assignable_from")) return (FARPROC)fake_assignable;
    return NULL;
}
static char k_behaviour, m_netid, k_animator, k_mobfx, k_renderer, k_mob;
static int netid_found = 1, netid_asks;
Il2CppClass *wl3_class(const char *ns, const char *name) {
    if (!strcmp(ns, "UnityEngine.Networking") && !strcmp(name, "NetworkBehaviour")) return K(k_behaviour);
    if (!strcmp(ns, "UnityEngine") && !strcmp(name, "Animator")) return K(k_animator);
    if (!strcmp(ns, "UnityEngine") && !strcmp(name, "Renderer")) return K(k_renderer);
    if (!*ns && !strcmp(name, "MobFX")) return K(k_mobfx);
    if (!*ns && !strcmp(name, "Mob")) return K(k_mob);
    return pc_found && !*ns && !strcmp(name, "Pc") ? K(k_pc) : NULL;
}
const MethodInfo *wl3_method(Il2CppClass *klass, const char *name, int argc) {
    return netid_found && klass == K(k_behaviour) && !strcmp(name, "get_netId") && !argc ? (const MethodInfo *)&m_netid : NULL;
}
/* A value type il2cpp_runtime_invoke returns comes boxed: the object's header, then the value, which only an unbox
 * reaches. Here a box lasts only until the next call returns one, so a value read after a later call reads that call's. */
typedef struct {
    uint64_t klass, monitor;
    unsigned char value[0x28];
} fbox;
#define K_BOX 0x786F62u
static fbox boxes[1];
static unsigned next_box;
static void *box(const void *value, size_t size) {
    fbox *b = &boxes[next_box++ % WL3_COUNT(boxes)];
    memset(b, 0, sizeof(*b));
    b->klass = K_BOX;
    memcpy(b->value, value, size);
    return b;
}
void *wl3_ui_unbox(void *o) { return o && ((fbox *)o)->klass == K_BOX ? ((fbox *)o)->value : NULL; }
/* NetworkBehaviour.get_netId through the checked invoke: GetComponent<NetworkIdentity>() into m_MyView when it is null,
 * then its netId, boxed; netid_raises makes the call raise (a destroyed object), which the invoke reports as 0. */
static fobj *identity_of_unasked;
static bool netid_raises;
static int probe_invoke(const MethodInfo *m, void *self, void **args, void **out);
int wl3_ui_invoke_quiet(const MethodInfo *m, void *behaviour, void **args, void **out) {
    uint32_t id;
    void **view;
    if (m != (const MethodInfo *)&m_netid) return probe_invoke(m, behaviour, args, out);
    ++netid_asks;
    if (netid_raises) return 0;
    view = (void **)((unsigned char *)behaviour + G_VIEW);
    if (!*view) *view = identity_of_unasked;
    id = *view ? *(uint32_t *)((unsigned char *)*view + G_NET_ID) : 0;
    *out = box(&id, sizeof(id));
    return 1;
}

/* The probe's methods, bound by class, name and RVA (dump.cs) as the game's metadata would bind them. */
static char m_cull, m_layers, m_state, m_transition, m_bool, m_float, m_renderers, m_visible, m_angle;
static const struct {
    Il2CppClass *klass;
    const char *name;
    DWORD rva;
    const MethodInfo *m;
} probe_methods[] = {
    {K(k_animator), "get_cullingMode", 0x2AB9DF0, (const MethodInfo *)&m_cull},
    {K(k_animator), "get_layerCount", 0x2ABA2E0, (const MethodInfo *)&m_layers},
    {K(k_animator), "GetCurrentAnimatorStateInfo", 0x2AB6FB0, (const MethodInfo *)&m_state},
    {K(k_animator), "IsInTransition", 0x2AB8040, (const MethodInfo *)&m_transition},
    {K(k_animator), "GetBool", 0x2AB6DE0, (const MethodInfo *)&m_bool},
    {K(k_animator), "GetFloat", 0x2AB70E0, (const MethodInfo *)&m_float},
    {K(k_mobfx), "GetLoadedRenderers", 0xAD37B0, (const MethodInfo *)&m_renderers},
    {K(k_renderer), "get_isVisible", 0x2556E30, (const MethodInfo *)&m_visible},
    {K(k_mob), "AngleToTarget", 0x811530, (const MethodInfo *)&m_angle},
};
static const char *unbound;
const MethodInfo *wl3_ui_method_rva(Il2CppClass *klass, const char *name, DWORD rva) {
    for (size_t i = 0; i < WL3_COUNT(probe_methods); ++i)
        if (probe_methods[i].klass == klass && !strcmp(probe_methods[i].name, name) && probe_methods[i].rva == rva)
            return unbound && !strcmp(unbound, name) ? NULL : probe_methods[i].m;
    return NULL;
}
/* Each declared offset against dump.cs. */
static bool offsets_fail;
static const wl3_offset_check game_fields[] = {
    {"", "Mob", "animManager", G_MOB_ANIM},
    {"", "Mob", "mobFx", G_MOB_FX},
    {"", "Mob", "combatActionState", G_MOB_ACTION_STATE},
    {"", "Mob", "combatZone", G_MOB_ZONE},
    {"", "Mob", "currentSquare", G_MOB_SQUARE},
    {"", "Mob", "inCover", G_MOB_IN_COVER},
    {"", "Mob", "isCrouched", G_MOB_IS_CROUCHED},
    {"", "MobAnimManager", "animParams", G_ANIM_PARAMS},
    {"", "MobAnimManager", "coverDirection", G_ANIM_DIRECTION},
    {"", "MobAnimManager", "highCover", G_ANIM_HIGH_COVER},
    {"", "MobAnimManager", "crouch", G_ANIM_CROUCH},
    {"", "MobAnimManager", "mob", G_ANIM_MOB},
    {"", "MobAnimManager", "animator", G_ANIM_ANIMATOR},
    {"", "AnimatorParameterManager", "aim", G_PARAM_AIM},
    {"", "AnimatorParameterManager", "coverBackReady", G_PARAM_COVER_BACK_READY},
    {"", "AnimatorParameterManager", "coverDirection", G_PARAM_COVER_DIRECTION},
    {"", "AnimatorParameterManager", "coverReady", G_PARAM_COVER_READY},
    {"", "AnimatorParameterManager", "crouch", G_PARAM_CROUCH},
    {"", "AnimatorParameterManager", "combatCrouch", G_PARAM_COMBAT_CROUCH},
    {"", "AnimatorParameterManager", "highCover", G_PARAM_HIGH_COVER},
    {"", "AnimatorParameterManager", "reload", G_PARAM_RELOAD},
    {"", "AttackResult", "aimPosition", G_RESULT_AIM},
    {"", "SetReadyStateMachine", "readyState", G_READY_STATE},
    {"", "SetReadyStateMachine", "mob", G_READY_MOB},
    {"UnityEngine.Networking", "NetworkReader", "m_buf", G_READER_BUFFER},
    {"UnityEngine.Networking", "NetBuffer", "m_Buffer", G_BUFFER_BYTES},
    {"UnityEngine.Networking", "NetBuffer", "m_Pos", G_BUFFER_POS},
};
int wl3_check_offsets(const wl3_offset_check *wanted, size_t count) {
    int ok = !offsets_fail;
    for (size_t i = 0; i < count; ++i) {
        bool known = false;
        for (size_t k = 0; k < WL3_COUNT(game_fields); ++k)
            if (!strcmp(wanted[i].namespaze, game_fields[k].namespaze) && !strcmp(wanted[i].klass, game_fields[k].klass) &&
                !strcmp(wanted[i].field, game_fields[k].field))
                known = wanted[i].expected == game_fields[k].expected;
        if (!known) {
            printf("FAIL shot_timing: offset %s.%s 0x%zX isn't dump.cs's\n", wanted[i].klass, wanted[i].field, wanted[i].expected);
            ok = 0;
        }
    }
    return ok;
}
static int handles_open;
uint32_t wl3_gc_handle(Il2CppObject *o, int pinned) {
    (void)o, (void)pinned;
    ++handles_open;
    return 77;
}
void wl3_gc_free(uint32_t h) { handles_open -= h == 77; }
static int debug_on = 1;
int wl3_debug_enabled(void) { return debug_on; }
static wl3_ms_look_observer look_observer;
static bool look_refuses;
bool wl3_move_sync_set_look_observer(wl3_ms_look_observer o) {
    if (o && look_refuses) return false;
    look_observer = o;
    return true;
}
static wl3_ms_crouch_observer crouch_observer;
static bool crouch_refuses;
bool wl3_move_sync_set_crouch_observer(wl3_ms_crouch_observer o) {
    if (o && crouch_refuses) return false;
    crouch_observer = o;
    return true;
}
/* The detours' callers: the return address a detour finds, as the game's call into it would leave it. */
static uint32_t caller_rva;
DWORD wl3_rva_of(const void *address) {
    (void)address;
    return caller_rva;
}
/* LifeCycleManager.CallAfterRealTimeSeconds: the Action waits in its list for a later LateUpdate. */
static void *scheduled_actions[8];
static unsigned scheduled_count;
static float scheduled_seconds;
static bool scheduled_flags[2];
static void fake_call_after(void *action, float seconds, bool check_duplicates, bool replace_existing, const MethodInfo *m) {
    (void)m;
    scheduled_actions[scheduled_count++ % 8] = action;
    scheduled_seconds = seconds;
    scheduled_flags[0] = check_duplicates;
    scheduled_flags[1] = replace_existing;
}
void *wl3_rva(DWORD rva) { return rva == CALL_AFTER_RVA ? (void *)fake_call_after : NULL; }

static fobj animator_obj, params_obj, fx_obj, renderer_array, renderer_objs[3];
static int cull_mode, layer_count, renderer_count, renderer_null, renderer_length, probe_calls;
static struct {
    int32_t hash;
    float time;
    bool transition;
} layer_states[WL3_SHOT_LAYERS + 2];
static bool bool_params[8], renderer_visible[3];
static float float_params[8], angle_answer;
static float angle_asked[3];
static const MethodInfo *raising;
static int id_arg(void **args) { return args ? *(int *)args[0] - 100 : -1; }
static int probe_invoke(const MethodInfo *m, void *self, void **args, void **out) {
    ++probe_calls;
    if (!m || m == raising) return 0;
    if (m == (const MethodInfo *)&m_angle) {
        memcpy(angle_asked, args[0], sizeof(angle_asked));
        *out = box(&angle_answer, sizeof(angle_answer));
        return 1;
    }
    if (m == (const MethodInfo *)&m_visible) {
        bool seen = false;
        for (int i = 0; i < 3; ++i)
            if (self == &renderer_objs[i]) seen = renderer_visible[i];
        *out = box(&seen, sizeof(seen));
        return 1;
    }
    if (m == (const MethodInfo *)&m_renderers) {
        if (self != &fx_obj) return 0;
        *(size_t *)(renderer_array.raw + G_ARRAY_LENGTH) = (size_t)(renderer_length ? renderer_length : renderer_count);
        for (int i = 0; i < renderer_count; ++i)
            *(void **)(renderer_array.raw + G_ARRAY_DATA + (size_t)i * sizeof(void *)) = i == renderer_null ? NULL : &renderer_objs[i];
        *out = &renderer_array;
        return 1;
    }
    if (self != &animator_obj) return 0;
    if (m == (const MethodInfo *)&m_cull || m == (const MethodInfo *)&m_layers) {
        int value = m == (const MethodInfo *)&m_cull ? cull_mode : layer_count;
        *out = box(&value, sizeof(value));
        return 1;
    }
    if (m == (const MethodInfo *)&m_state || m == (const MethodInfo *)&m_transition) {
        unsigned char info[0x24];
        int layer = *(int *)args[0];
        if (layer < 0 || layer >= layer_count) return 0;
        memset(info, 0, sizeof(info));
        *(int32_t *)(info + G_STATE_HASH) = layer_states[layer].hash;
        *(float *)(info + G_STATE_TIME) = layer_states[layer].time;
        *out = m == (const MethodInfo *)&m_state ? box(info, sizeof(info)) : box(&layer_states[layer].transition, sizeof(bool));
        return 1;
    }
    if (m == (const MethodInfo *)&m_bool || m == (const MethodInfo *)&m_float) {
        int id = id_arg(args);
        if (id < 0 || id >= 8) return 0;
        *out = m == (const MethodInfo *)&m_bool ? box(&bool_params[id], sizeof(bool)) : box(&float_params[id], sizeof(float));
        return 1;
    }
    return 0;
}
#define ID_AIM 100
#define ID_COVER_BACK_READY 101
#define ID_COVER_DIRECTION 102
#define ID_COVER_READY 103
#define ID_CROUCH 104
#define ID_COMBAT_CROUCH 105
#define ID_HIGH_COVER 106
#define ID_RELOAD 107
static void param(int id, bool on) { bool_params[id - 100] = on; }

static uint64_t now;
static uint64_t fake_clock(void) { return now; }
static float game_seconds(void) { return (float)((double)now / 1000.0); }

static fobj pc, npc, other_pc, anim, view, other_view, enter, exit_, attack;
static bool has_animator;
static int set_cover_ready_returns;
static int executes;
#define AT(t, o, off) (*(t *)((o).raw + (off)))
static void reset_probe_world(void) {
    memset(&animator_obj, 0, sizeof(animator_obj));
    memset(&params_obj, 0, sizeof(params_obj));
    memset(&fx_obj, 0, sizeof(fx_obj));
    memset(&renderer_array, 0, sizeof(renderer_array));
    memset(renderer_objs, 0, sizeof(renderer_objs));
    memset(layer_states, 0, sizeof(layer_states));
    memset(bool_params, 0, sizeof(bool_params));
    memset(float_params, 0, sizeof(float_params));
    memset(&ready_limit, 0, sizeof(ready_limit));
    memset(&look_limit, 0, sizeof(look_limit));
    memset(&crouch_limit, 0, sizeof(crouch_limit));
    memset(&bool_limit, 0, sizeof(bool_limit));
    memset(&controller_limit, 0, sizeof(controller_limit));
    memset(&crouch_rpc_limit, 0, sizeof(crouch_rpc_limit));
    memset(&bool_info_limit, 0, sizeof(bool_info_limit));
    memset(&mismatch_limit, 0, sizeof(mismatch_limit));
    crouch_refuses = false;
    AT(void *, anim, G_ANIM_ANIMATOR) = &animator_obj;
    AT(void *, anim, G_ANIM_PARAMS) = &params_obj;
    AT(bool, anim, G_ANIM_HIGH_COVER) = true;
    AT(float, anim, G_ANIM_DIRECTION) = 1.0f;
    AT(int, params_obj, G_PARAM_AIM) = ID_AIM;
    AT(int, params_obj, G_PARAM_COVER_BACK_READY) = ID_COVER_BACK_READY;
    AT(int, params_obj, G_PARAM_COVER_DIRECTION) = ID_COVER_DIRECTION;
    AT(int, params_obj, G_PARAM_COVER_READY) = ID_COVER_READY;
    AT(int, params_obj, G_PARAM_CROUCH) = ID_CROUCH;
    AT(int, params_obj, G_PARAM_COMBAT_CROUCH) = ID_COMBAT_CROUCH;
    AT(int, params_obj, G_PARAM_HIGH_COVER) = ID_HIGH_COVER;
    AT(int, params_obj, G_PARAM_RELOAD) = ID_RELOAD;
    AT(void *, pc, G_MOB_FX) = &fx_obj;
    param(ID_HIGH_COVER, true);
    float_params[ID_COVER_DIRECTION - 100] = 1.0f;
    cull_mode = 0;
    layer_count = 2;
    layer_states[0].hash = -1837405866;
    layer_states[0].time = 0.25f;
    layer_states[1].hash = 552418093;
    layer_states[1].time = 3.5f;
    renderer_count = 2;
    renderer_null = -1;
    renderer_length = 0;
    renderer_visible[0] = renderer_visible[1] = true;
    angle_answer = 0.0f;
    raising = NULL;
    unbound = NULL;
    offsets_fail = false;
    handles_open = 0;
    debug_on = 1;
    look_refuses = false;
    wl3_shot_probe_bind();
}
static void animate(float seconds) {
    for (int i = 0; i < layer_count; ++i) layer_states[i].time += seconds;
}
static void reset_world(void) {
    memset(&pc, 0, sizeof(pc));
    memset(&npc, 0, sizeof(npc));
    memset(&other_pc, 0, sizeof(other_pc));
    memset(&anim, 0, sizeof(anim));
    memset(&view, 0, sizeof(view));
    memset(&other_view, 0, sizeof(other_view));
    memset(&enter, 0, sizeof(enter));
    memset(&exit_, 0, sizeof(exit_));
    memset(&attack, 0, sizeof(attack));
    memset(&covers, 0, sizeof(covers));
    memset(&attacks, 0, sizeof(attacks));
    memset(&cover_rate, 0, sizeof(cover_rate));
    memset(&bullet_rate, 0, sizeof(bullet_rate));
    memset(&crouch_mobs, 0, sizeof(crouch_mobs));
    open_controller = NULL;
    caller_rva = 0;
    scheduled_count = 0;
    AT(Il2CppClass *, pc, 0) = K(k_pc);
    AT(Il2CppClass *, other_pc, 0) = K(k_pc);
    AT(Il2CppClass *, npc, 0) = K(k_npc);
    AT(bool, pc, G_MOB_IN_COMBAT) = AT(bool, other_pc, G_MOB_IN_COMBAT) = AT(bool, npc, G_MOB_IN_COMBAT) = true;
    AT(int, pc, G_MOB_FACTION) = 1;
    AT(int, other_pc, G_MOB_FACTION) = 232;
    AT(int, npc, G_MOB_FACTION) = 0;
    AT(int, pc, G_MOB_COVER) = 1;
    AT(bool, pc, G_MOB_IN_COVER) = true;
    AT(void *, pc, G_MOB_ANIM) = &anim;
    AT(void *, anim, G_ANIM_MOB) = &pc;
    AT(void *, pc, G_VIEW) = &view;
    AT(uint32_t, view, G_NET_ID) = 4021;
    AT(void *, other_pc, G_VIEW) = &other_view;
    AT(uint32_t, other_view, G_NET_ID) = 4020;
    /* EnterCoverReady's aimPosition (0x44), where ExitCoverReady keeps its start, complete and expected state; and past
     * ExitCoverReady's last field, where EnterCoverReady keeps its expected state. */
    AT(float, enter, 0x44) = -88.5f;
    AT(float, enter, 0x48) = 36.0f;
    AT(float, enter, 0x4C) = 40.5f;
    AT(int, exit_, G_ENTER_EXPECTED) = 7;
    has_animator = true;
    set_cover_ready_returns = 2;
    executes = 0;
    queue_count = 0;
    local = 0;
    active = api_active = guard_active = 1;
    now = 10000;
    logs = 0;
    netid_asks = 0;
    netid_raises = false;
    identity_of_unasked = NULL;
    rrf_refuses = cq_refuses = camera_refuses = false;
    camera_known = true;
    camera_wait = 0;
    clock_ms = fake_clock;
    class_of = fake_class_of;
    assignable = fake_assignable;
    pc_class = K(k_pc);
    netid_m = (const MethodInfo *)&m_netid;
    reset_probe_world();
}
static void on(fobj *action, fobj *mob) { AT(void *, *action, G_ACTION_MOB) = mob; }
static void aim_ready(int state) { AT(int, anim, G_AIM_READY) = state; }
static void spend(wl3_turnlog_rate *rate, unsigned written) {
    rate->primed = true;
    rate->stamp = now;
    rate->tokens = WL3_TURNLOG_BURST;
    rate->written = written;
}
static void spend_limit(wl3_shot_limiter *limit, unsigned tokens, unsigned written) {
    limit->primed = true;
    limit->stamp = now;
    limit->tokens = tokens;
    limit->written = written;
}

/* AIAction_EnterCoverReadyAnimation.Activate (s10delay_cover.c): its start, then SetCoverReady's state as the one
 * expected (SetCoverReady sets the coverBackReady parameter for HighBack, else coverReady), complete at once when the
 * animator is already in it. */
static void model_enter_activate(void *a, const MethodInfo *m) {
    fobj *action = a;
    (void)m;
    AT(float, *action, G_ENTER_START) = game_seconds();
    AT(int, *action, G_ENTER_EXPECTED) = set_cover_ready_returns;
    if (set_cover_ready_returns) param(set_cover_ready_returns == 4 ? ID_COVER_BACK_READY : ID_COVER_READY, true);
    if (AT(int, anim, G_AIM_READY) == set_cover_ready_returns) AT(bool, *action, G_ENTER_COMPLETE) = true;
}
/* SetReadyStateMachine.OnStateEnter (s10delay_aim.c): a behaviour with no mob yet looks its mob up from the animator
 * (here ready_resolves_to), then writes its readyState into the mob's aimReadyState. */
static fobj ready_behaviour;
static fobj *ready_resolves_to;
static void model_state_enter(void *behaviour, void *animator, animator_state_info info, int32_t layer, const MethodInfo *m) {
    fobj *b = behaviour, *mob;
    (void)animator, (void)info, (void)layer, (void)m;
    if (!AT(void *, *b, G_READY_MOB)) AT(void *, *b, G_READY_MOB) = ready_resolves_to;
    if ((mob = AT(fobj *, *b, G_READY_MOB)) != NULL && AT(fobj *, *mob, G_MOB_ANIM)) AT(int, *AT(fobj *, *mob, G_MOB_ANIM), G_AIM_READY) = AT(int, *b, G_READY_STATE);
}
/* AIAction_ExitCoverReadyAnimation.Activate: expected None; MobAnimManager.ClearCoverReady resets the state only for a
 * mob with an animator (HasAnimator). */
static void model_exit_activate(void *a, const MethodInfo *m) {
    fobj *action = a;
    (void)m;
    AT(float, *action, G_EXIT_START) = game_seconds();
    AT(int, *action, G_EXIT_EXPECTED) = 0;
    if (has_animator) aim_ready(0);
    if (AT(int, anim, G_AIM_READY) == 0) AT(bool, *action, G_EXIT_COMPLETE) = true;
}
/* IsComplete at 0x180EB4120 / 0x180EB4460, instruction for instruction: complete first; a match sets complete and
 * delayExiting and restarts the clock; else complete once more than 2.0 s have passed (0.1 s while delayExiting). */
static bool model_complete(fobj *action, unsigned complete, unsigned expected, unsigned start) {
    if (AT(bool, *action, complete)) return true;
    if (!AT(bool, *action, G_DELAY_EXITING)) {
        if (AT(int, anim, G_AIM_READY) == AT(int, *action, expected)) {
            AT(bool, *action, complete) = true;
            AT(bool, *action, G_DELAY_EXITING) = true;
            AT(float, *action, start) = game_seconds();
            return true;
        }
        if (game_seconds() - AT(float, *action, start) > 2.0f) AT(bool, *action, complete) = true;
    } else if (game_seconds() - AT(float, *action, start) > 0.1f) {
        AT(bool, *action, complete) = true;
    }
    return AT(bool, *action, complete);
}
static bool model_enter_complete(void *a, const MethodInfo *m) {
    (void)m;
    return model_complete(a, G_ENTER_COMPLETE, G_ENTER_EXPECTED, G_ENTER_START);
}
static bool model_exit_complete(void *a, const MethodInfo *m) {
    (void)m;
    return model_complete(a, G_EXIT_COMPLETE, G_EXIT_EXPECTED, G_EXIT_START);
}
static void model_attack_activate(void *a, const MethodInfo *m) {
    (void)m;
    AT(float, *(fobj *)a, G_ATTACK_ACTIVATION) = game_seconds();
}
static void model_execute(void *mob, void *result, bool can_damage, bool from_inventory, int32_t item_slot, const MethodInfo *m) {
    (void)mob, (void)result, (void)can_damage, (void)from_inventory, (void)item_slot, (void)m;
    ++executes;
}
static void use_models(void) {
    enter_activate_original = model_enter_activate;
    exit_activate_original = model_exit_activate;
    enter_complete_original = model_enter_complete;
    exit_complete_original = model_exit_complete;
    attack_activate_original = model_attack_activate;
    execute_original = model_execute;
    state_enter_original = model_state_enter;
}

/* ---- driving the detours ---- */
static const char *last_line(void) { return logs ? lines[(logs - 1) % LINES].text : ""; }
static bool last_was_debug(void) { return logs && lines[(logs - 1) % LINES].debug; }
static int info_lines_with(const char *text) {
    int n = 0;
    for (int i = 0; i < logs && i < LINES; ++i) n += !lines[i].debug && strstr(lines[i].text, text) != NULL;
    return n;
}
static void wait_ms(uint64_t ms) { now += ms; }
/* The frames of AiUpdate: IsComplete once per ms step until it says done or `limit` ms have passed; the ms waited. */
static uint64_t run_until_complete(bool (*detour)(void *, const MethodInfo *), fobj *action, uint64_t step, uint64_t limit) {
    uint64_t waited = 0;
    while (!detour(action, NULL) && waited < limit) {
        wait_ms(step);
        waited += step;
    }
    return waited;
}
static void fire(fobj *mob) { execute_detour(mob, NULL, true, false, -1, NULL); }
static void matched_cover(void) {
    memset(&enter, 0, sizeof(enter));
    on(&enter, &pc);
    aim_ready(0);
    enter_activate_detour(&enter, NULL);
    aim_ready(2);
    enter_complete_detour(&enter, NULL);
}
static void new_attack(void) {
    memset(&attack, 0, sizeof(attack));
    on(&attack, &pc);
}
static void another_pc(fobj *mob) {
    memset(mob, 0, sizeof(*mob));
    AT(Il2CppClass *, *mob, 0) = K(k_pc);
    AT(bool, *mob, G_MOB_IN_COMBAT) = true;
    AT(int, *mob, G_MOB_FACTION) = 1;
    AT(void *, *mob, G_MOB_ANIM) = &anim;
    AT(void *, *mob, G_VIEW) = &view;
}
static wl3_shot_wait_clock clock_at(uint64_t ms) {
    wl3_shot_wait_clock w = {true, ms};
    return w;
}
static const wl3_shot_wait_clock unknown_wait = {false, 0};

/* ---- the rules ---- */
static void test_rules(void) {
    wl3_shot_event e;
    scenario = "outcome rule";
    CHECK(wl3_shot_after_activate(true) == WL3_SHOT_MATCHED_AT_START && wl3_shot_after_activate(false) == WL3_SHOT_OPEN);
    for (int before = 0; before < 2; ++before)
        for (int after = 0; after < 2; ++after)
            for (int delay = 0; delay < 2; ++delay) {
                wl3_shot_outcome want = before || !after ? WL3_SHOT_OPEN : delay ? WL3_SHOT_MATCHED : WL3_SHOT_TIMED_OUT;
                CHECK(wl3_shot_after_check(before != 0, after != 0, delay != 0) == want);
            }
    scenario = "names";
    CHECK(!strcmp(wl3_shot_aim_state_name(0), "None") && !strcmp(wl3_shot_aim_state_name(2), "HighRight") &&
          !strcmp(wl3_shot_aim_state_name(4), "HighBack") && !wl3_shot_aim_state_name(5) && !wl3_shot_aim_state_name(-1));
    CHECK(!strcmp(wl3_shot_cover_name(0), "Short") && !strcmp(wl3_shot_cover_name(1), "Tall") && !strcmp(wl3_shot_cover_name(4), "None") &&
          !wl3_shot_cover_name(5) && !wl3_shot_cover_name(-1));
    CHECK(!strcmp(wl3_shot_cover_kind_name(WL3_SHOT_ENTER_COVER_READY), "EnterCoverReady") &&
          !strcmp(wl3_shot_cover_kind_name(WL3_SHOT_EXIT_COVER_READY), "ExitCoverReady"));
    CHECK(!strcmp(wl3_shot_outcome_name(WL3_SHOT_MATCHED_AT_START), "matched-at-start") && !strcmp(wl3_shot_outcome_name(WL3_SHOT_TIMED_OUT), "timed-out") &&
          !strcmp(wl3_shot_outcome_name(WL3_SHOT_MATCHED), "matched") && !strcmp(wl3_shot_outcome_name(WL3_SHOT_OPEN), "open"));
    scenario = "info rule: an attack's first fire event; a bullet that is its first, before any fire event, or late after the latest";
    memset(&e, 0, sizeof(e));
    e.number = 1;
    CHECK(wl3_shot_fire_at_info(e) && wl3_shot_bullet_at_info(e));
    e.number = 2;
    CHECK(!wl3_shot_fire_at_info(e) && wl3_shot_bullet_at_info(e));
    e.fired = true;
    e.since_fired_ms = WL3_SHOT_LATE_BULLET_MS;
    CHECK(!wl3_shot_bullet_at_info(e));
    e.since_fired_ms = WL3_SHOT_LATE_BULLET_MS + 1;
    CHECK(wl3_shot_bullet_at_info(e));
}
static void start_for(wl3_shot_covers *t, uintptr_t action, uintptr_t mob, uint64_t ms) {
    wl3_shot_cover_start s;
    memset(&s, 0, sizeof(s));
    s.action = action;
    s.mob = mob;
    s.began_ms = ms;
    wl3_shot_cover_began(t, &s);
}
static void start_at(wl3_shot_covers *t, uintptr_t action, uint64_t ms, int cover) {
    wl3_shot_cover_start s;
    memset(&s, 0, sizeof(s));
    s.action = action;
    s.began_ms = ms;
    s.cover = cover;
    wl3_shot_cover_began(t, &s);
}
static void test_probe_rules(void) {
    wl3_shot_anim a, b;
    unsigned char bytes[24];
    scenario = "probe names";
    CHECK(!strcmp(wl3_shot_cull_name(0), "AlwaysAnimate") && !strcmp(wl3_shot_cull_name(2), "CullCompletely") && !wl3_shot_cull_name(3) &&
          !wl3_shot_cull_name(-1));
    CHECK(!strcmp(wl3_shot_action_state_name(2), "Thinking") && !strcmp(wl3_shot_action_state_name(3), "DoingAction") &&
          !wl3_shot_action_state_name(5) && !wl3_shot_action_state_name(-1));
    CHECK(!strcmp(wl3_shot_param_name(WL3_SHOT_PARAM_COVER_READY), "coverReady") && !strcmp(wl3_shot_param_name(WL3_SHOT_PARAM_COMBAT_CROUCH), "combatCrouch") &&
          !strcmp(wl3_shot_param_name(WL3_SHOT_PARAM_RELOAD), "reload"));
    scenario = "frozen rule: every read layer unchanged over a step that waited";
    wl3_shot_anim_unread(&a);
    CHECK(a.layer_count == -1 && a.param[WL3_SHOT_PARAM_CROUCH] == -1 && a.param[WL3_SHOT_PARAM_RELOAD] == -1 && a.code_is_crouched == -1 &&
          !a.param_cover_direction.known && !a.code_cover_direction.known && !a.layer[0].known);
    a.layer_count = 2;
    a.layer[0].known = a.layer[1].known = true;
    a.layer[0].short_name_hash = 11;
    a.layer[0].normalized_time = 0.5f;
    a.layer[1].short_name_hash = 22;
    a.layer[1].normalized_time = 4.25f;
    b = a;
    CHECK(wl3_shot_frozen_of(&a, &b, true) == WL3_SHOT_FROZEN_YES);
    CHECK(wl3_shot_frozen_of(&a, &b, false) == WL3_SHOT_FROZEN_UNKNOWN && wl3_shot_frozen_of(NULL, &b, true) == WL3_SHOT_FROZEN_UNKNOWN &&
          wl3_shot_frozen_of(&a, NULL, true) == WL3_SHOT_FROZEN_UNKNOWN);
    b.layer[1].normalized_time = 4.2501f;
    CHECK(wl3_shot_frozen_of(&a, &b, true) == WL3_SHOT_FROZEN_NO);
    b = a;
    b.layer[0].short_name_hash = 12;
    CHECK(wl3_shot_frozen_of(&a, &b, true) == WL3_SHOT_FROZEN_NO);
    scenario = "frozen rule: a layer read at one end only is unknown, unless another layer moved; a layer count that changed moved";
    b = a;
    b.layer[0].known = false;
    CHECK(wl3_shot_frozen_of(&a, &b, true) == WL3_SHOT_FROZEN_UNKNOWN && wl3_shot_frozen_of(&b, &a, true) == WL3_SHOT_FROZEN_UNKNOWN);
    b.layer[1].normalized_time = 0.75f;
    CHECK(wl3_shot_frozen_of(&a, &b, true) == WL3_SHOT_FROZEN_NO);
    b = a;
    b.layer_count = 3;
    CHECK(wl3_shot_frozen_of(&a, &b, true) == WL3_SHOT_FROZEN_NO);
    b.layer_count = -1;
    CHECK(wl3_shot_frozen_of(&a, &b, true) == WL3_SHOT_FROZEN_UNKNOWN);
    a.layer_count = b.layer_count = 0;
    CHECK(wl3_shot_frozen_of(&a, &b, true) == WL3_SHOT_FROZEN_UNKNOWN);
    scenario = "frozen rule: only the first WL3_SHOT_LAYERS layers count";
    wl3_shot_anim_unread(&a);
    a.layer_count = (int)WL3_SHOT_LAYERS + 2;
    for (unsigned i = 0; i < WL3_SHOT_LAYERS; ++i) a.layer[i].known = true;
    b = a;
    CHECK(wl3_shot_frozen_of(&a, &b, true) == WL3_SHOT_FROZEN_YES);

    scenario = "look-at rule: blockedByDoingAction with the copy DoingAction is ignored; every other known pair runs";
    for (int blocked = 0; blocked <= 1; ++blocked)
        for (int state = 0; state <= 4; ++state)
            CHECK(wl3_shot_look_verdict_of(blocked, state) == (blocked == 1 && state == 3 ? WL3_SHOT_LOOK_IGNORED : WL3_SHOT_LOOK_RUNS));
    scenario = "look-at rule: unknown where an unread value could make it ignored; a known value that rules that out runs";
    {
        static const struct {
            int blocked, state;
            wl3_shot_look_verdict want;
        } rows[] = {
            {-1, 3, WL3_SHOT_LOOK_UNKNOWN}, {1, -1, WL3_SHOT_LOOK_UNKNOWN}, {-1, -1, WL3_SHOT_LOOK_UNKNOWN},
            {0, -1, WL3_SHOT_LOOK_RUNS},    {-1, 2, WL3_SHOT_LOOK_RUNS},    {-1, 4, WL3_SHOT_LOOK_RUNS},
        };
        for (size_t i = 0; i < WL3_COUNT(rows); ++i) CHECK(wl3_shot_look_verdict_of(rows[i].blocked, rows[i].state) == rows[i].want);
    }
    scenario = "look-at bytes: blockedByDoingAction is the byte after a Vector3 and two bools, true only as 1";
    memset(bytes, 0, sizeof(bytes));
    bytes[3 + 14] = 1;
    CHECK(wl3_shot_look_blocked(bytes, sizeof(bytes), 3) == 1 && wl3_shot_look_blocked(bytes, sizeof(bytes), 2) == 0 &&
          wl3_shot_look_blocked(bytes, sizeof(bytes), 4) == 0);
    bytes[3 + 14] = 2;
    CHECK(wl3_shot_look_blocked(bytes, sizeof(bytes), 3) == 0);
    CHECK(wl3_shot_look_blocked(bytes, 17, 3) == -1 && wl3_shot_look_blocked(bytes, 18, 3) == 0 && wl3_shot_look_blocked(bytes, 10, 11) == -1 &&
          wl3_shot_look_blocked(NULL, 24, 0) == -1);
}
static void test_cover_table(void) {
    wl3_shot_covers t;
    wl3_shot_cover_start s;
    memset(&t, 0, sizeof(t));
    scenario = "cover table";
    CHECK(!wl3_shot_cover_take(&t, 0x100, &s));
    start_at(&t, 0x100, 50, 1);
    start_at(&t, 0x100, 70, 0);
    CHECK(wl3_shot_cover_take(&t, 0x100, &s) && s.began_ms == 70 && s.cover == 0);
    CHECK(!wl3_shot_cover_take(&t, 0x100, &s));
    start_at(&t, 0x200, 80, 1);
    wl3_shot_cover_forget(&t, 0x200);
    CHECK(!wl3_shot_cover_take(&t, 0x200, &s));
    start_at(&t, 0, 90, 1);
    CHECK(!wl3_shot_cover_take(&t, 0, &s));
    scenario = "cover table: past its size the starts give way oldest first";
    memset(&t, 0, sizeof(t));
    for (uintptr_t a = 1; a <= WL3_SHOT_COVERS + 2; ++a) start_at(&t, a * 0x10, a, 1);
    CHECK(!wl3_shot_cover_take(&t, 0x10, &s) && !wl3_shot_cover_take(&t, 0x20, &s));
    CHECK(wl3_shot_cover_take(&t, 0x30, &s) && s.began_ms == 3);
    CHECK(wl3_shot_cover_take(&t, (WL3_SHOT_COVERS + 2) * 0x10, &s) && s.began_ms == WL3_SHOT_COVERS + 2);
    scenario = "cover table: a start keeps its probe; an aimReadyState write counts in its mob's start and gives its start back";
    {
        wl3_shot_cover_start p;
        uint64_t began = 0;
        memset(&t, 0, sizeof(t));
        memset(&p, 0, sizeof(p));
        p.action = 0x100;
        p.mob = 0x10;
        p.began_ms = 40;
        p.aim_start = 1;
        p.cull = 2;
        p.visible = 1;
        p.renderers = 3;
        p.counted = true;
        wl3_shot_anim_unread(&p.anim);
        p.anim.layer_count = 5;
        wl3_shot_cover_began(&t, &p);
        p.action = 0x300;
        p.mob = 0x20;
        p.began_ms = 60;
        wl3_shot_cover_began(&t, &p);
        CHECK(!wl3_shot_cover_entered(&t, 0x30, 100, &began) && began == 0 && !wl3_shot_cover_entered(&t, 0, 100, &began));
        CHECK(wl3_shot_cover_entered(&t, 0x10, 100, &began) && began == 40);
        CHECK(wl3_shot_cover_entered(&t, 0x10, 100, NULL));
        CHECK(wl3_shot_cover_take(&t, 0x100, &s) && s.enters == 2 && s.aim_start == 1 && s.cull == 2 && s.visible == 1 && s.renderers == 3 &&
              s.anim.layer_count == 5 && s.mob == 0x10 && s.counted);
        CHECK(!wl3_shot_cover_entered(&t, 0x10, 100, &began));
        CHECK(wl3_shot_cover_take(&t, 0x300, &s) && s.enters == 0);
    }
    scenario = "cover table: a mob's next start ends its earlier one; forgetting a mob ends its start only";
    {
        uint64_t began = 0;
        memset(&t, 0, sizeof(t));
        start_for(&t, 0x100, 0x10, 40);
        start_for(&t, 0x200, 0x20, 50);
        start_for(&t, 0x300, 0x10, 60);
        CHECK(!wl3_shot_cover_take(&t, 0x100, &s));
        CHECK(wl3_shot_cover_entered(&t, 0x10, 100, &began) && began == 60);
        wl3_shot_cover_forget_mob(&t, 0x10);
        CHECK(!wl3_shot_cover_entered(&t, 0x10, 100, &began) && !wl3_shot_cover_take(&t, 0x300, &s));
        CHECK(wl3_shot_cover_take(&t, 0x200, &s) && s.began_ms == 50);
    }
    scenario = "cover table: a start counts entries from its start to WL3_SHOT_STEP_OPEN_MS after it";
    {
        uint64_t began = 0;
        memset(&t, 0, sizeof(t));
        start_for(&t, 0x100, 0x10, 1000);
        CHECK(!wl3_shot_cover_entered(&t, 0x10, 999, &began));
        CHECK(wl3_shot_cover_entered(&t, 0x10, 1000 + WL3_SHOT_STEP_OPEN_MS, &began) && began == 1000);
        CHECK(!wl3_shot_cover_entered(&t, 0x10, 1000 + WL3_SHOT_STEP_OPEN_MS + 1, &began));
        CHECK(wl3_shot_cover_take(&t, 0x100, &s) && s.enters == 1);
    }
}
static void test_attack_table(void) {
    wl3_shot_attacks t;
    wl3_shot_event e;
    memset(&t, 0, sizeof(t));
    scenario = "attack table: shots and bullets count from the attack's start, the framing wait from the clock at its start";
    wl3_shot_attack_began(&t, 0x10, 4021, 0xA0, false, false, 1000, clock_at(50));
    e = wl3_shot_bullet(&t, 0x10, 4021, 1100);
    CHECK(e.number == 1 && e.began && e.since_began_ms == 100 && !e.fired && !e.added && !e.waited);
    e = wl3_shot_fired(&t, 0x10, 4021, 1712, clock_at(350));
    CHECK(e.number == 1 && e.began && e.since_began_ms == 712 && e.waited && e.framing_wait_ms == 300 && !e.uncommanded);
    e = wl3_shot_fired(&t, 0x10, 4021, 2012, clock_at(350));
    CHECK(e.number == 2 && e.since_began_ms == 1012 && e.framing_wait_ms == 300);
    e = wl3_shot_bullet(&t, 0x10, 4021, 2104);
    CHECK(e.number == 2 && e.fired && e.since_fired_ms == 92 && e.since_began_ms == 1104);
    scenario = "attack table: the same action activating again keeps its start; a new action, or one that is new at its address, restarts";
    wl3_shot_attack_began(&t, 0x10, 4021, 0xA0, true, false, 3000, clock_at(900));
    e = wl3_shot_fired(&t, 0x10, 4021, 3100, clock_at(400));
    CHECK(e.number == 3 && e.since_began_ms == 2100 && e.framing_wait_ms == 350);
    wl3_shot_attack_began(&t, 0x10, 4021, 0xA0, false, false, 4000, clock_at(10));
    e = wl3_shot_fired(&t, 0x10, 4021, 4100, clock_at(25));
    CHECK(e.number == 1 && e.since_began_ms == 100 && e.framing_wait_ms == 15);
    wl3_shot_attack_began(&t, 0x10, 4021, 0xB0, true, false, 5000, unknown_wait);
    e = wl3_shot_bullet(&t, 0x10, 4021, 5050);
    CHECK(e.number == 1 && e.since_began_ms == 50 && !e.fired);
    e = wl3_shot_fired(&t, 0x10, 4021, 5055, clock_at(5));
    CHECK(e.number == 1 && !e.waited);
    wl3_shot_attack_began(&t, 0x10, 4021, 0xB8, false, false, 5056, clock_at(30));
    e = wl3_shot_fired(&t, 0x10, 4021, 5057, unknown_wait);
    CHECK(!e.waited);
    e = wl3_shot_fired(&t, 0x10, 4021, 5058, clock_at(20));
    CHECK(!e.waited && e.framing_wait_ms == 0);
    scenario = "attack table: another net id at the same address is another character, which takes the old one's record";
    e = wl3_shot_fired(&t, 0x10, 4030, 5060, clock_at(0));
    CHECK(e.number == 1 && !e.began);
    e = wl3_shot_fired(&t, 0x10, 4030, 5070, clock_at(0));
    CHECK(e.number == 2 && !e.began);
    e = wl3_shot_bullet(&t, 0x10, 4021, 5080);
    CHECK(e.number == 1 && !e.began && !e.fired);
    e = wl3_shot_fired(&t, 0x10, 4030, 5090, clock_at(0));
    CHECK(e.number == 1 && !e.began);
    scenario = "attack table: an attack added before it starts counts the bullets that come first, without a start, and its start keeps them";
    memset(&t, 0, sizeof(t));
    wl3_shot_attack_began(&t, 0x10, 4021, 0x90, false, false, 100, clock_at(0));
    e = wl3_shot_bullet(&t, 0x10, 4021, 200);
    CHECK(e.number == 1 && e.began);
    wl3_shot_attack_added(&t, 0x10, 4021, 0xA0, true, false, 800);
    e = wl3_shot_bullet(&t, 0x10, 4021, 900);
    CHECK(e.number == 1 && !e.began && !e.fired && e.added && e.since_added_ms == 100 && e.held);
    wl3_shot_attack_began(&t, 0x10, 4021, 0xA0, false, false, 1000, clock_at(0));
    e = wl3_shot_bullet(&t, 0x10, 4021, 1100);
    CHECK(e.number == 2 && e.began && e.since_began_ms == 100 && e.since_added_ms == 300 && !e.fired);
    e = wl3_shot_fired(&t, 0x10, 4021, 1500, clock_at(0));
    CHECK(e.number == 1 && e.since_began_ms == 500 && e.since_added_ms == 700 && e.held);
    wl3_shot_attack_began(&t, 0x10, 4021, 0xA0, true, false, 1800, clock_at(0));
    e = wl3_shot_fired(&t, 0x10, 4021, 1900, clock_at(0));
    CHECK(e.number == 2 && e.since_began_ms == 900);
    scenario = "attack table: once started, an added action that activates as new (its address reused) restarts; another action's start does too";
    wl3_shot_attack_began(&t, 0x10, 4021, 0xA0, false, false, 2000, clock_at(0));
    e = wl3_shot_fired(&t, 0x10, 4021, 2100, clock_at(0));
    CHECK(e.number == 1 && e.since_began_ms == 100 && !e.added && !e.held);
    wl3_shot_attack_added(&t, 0x10, 4021, 0xB0, false, false, 2400);
    e = wl3_shot_bullet(&t, 0x10, 4021, 2500);
    CHECK(e.number == 1 && !e.began && e.since_added_ms == 100 && !e.held);
    wl3_shot_attack_began(&t, 0x10, 4021, 0xC0, false, false, 2600, clock_at(0));
    e = wl3_shot_bullet(&t, 0x10, 4021, 2650);
    CHECK(e.number == 1 && e.began && e.since_began_ms == 50 && !e.added);
    scenario = "attack table: an ambush or scripted attack is uncommanded, from its addition or its start";
    wl3_shot_attack_added(&t, 0x10, 4021, 0xD0, true, true, 3000);
    e = wl3_shot_bullet(&t, 0x10, 4021, 3010);
    CHECK(e.uncommanded);
    wl3_shot_attack_began(&t, 0x10, 4021, 0xD0, false, true, 3100, clock_at(0));
    e = wl3_shot_fired(&t, 0x10, 4021, 3200, clock_at(0));
    CHECK(e.uncommanded && e.held && e.since_added_ms == 200);
    wl3_shot_attack_began(&t, 0x10, 4021, 0xE0, false, false, 3300, clock_at(0));
    e = wl3_shot_fired(&t, 0x10, 4021, 3400, clock_at(0));
    CHECK(!e.uncommanded);
    wl3_shot_attack_began(&t, 0x10, 4021, 0xF0, false, true, 3500, clock_at(0));
    e = wl3_shot_fired(&t, 0x10, 4021, 3600, clock_at(0));
    CHECK(e.uncommanded && !e.added);
    scenario = "attack table: a framing skipped for the attack's own action marks that attack only, and its next shots carry it";
    wl3_shot_attack_added(&t, 0x10, 4021, 0x1A0, true, false, 3900);
    wl3_shot_attack_began(&t, 0x10, 4021, 0x1A0, false, false, 4000, clock_at(50));
    wl3_shot_attack_framing_skipped(&t, 0x10, 4021, 0x1B0);
    wl3_shot_attack_framing_skipped(&t, 0x10, 4030, 0x1A0);
    wl3_shot_attack_framing_skipped(&t, 0x20, 4021, 0x1A0);
    e = wl3_shot_bullet(&t, 0x10, 4021, 4010);
    CHECK(!e.framing_skipped);
    wl3_shot_attack_framing_skipped(&t, 0x10, 4021, 0x1A0);
    e = wl3_shot_fired(&t, 0x10, 4021, 4048, clock_at(50));
    CHECK(e.waited && e.framing_wait_ms == 0 && e.framing_skipped && e.number == 1);
    e = wl3_shot_fired(&t, 0x10, 4021, 4300, clock_at(50));
    CHECK(e.number == 2 && e.framing_skipped);
    scenario = "attack table: the character's next attack starts unmarked, from its addition or from its start";
    wl3_shot_attack_added(&t, 0x10, 4021, 0x1C0, true, false, 5000);
    e = wl3_shot_bullet(&t, 0x10, 4021, 5010);
    CHECK(!e.framing_skipped);
    wl3_shot_attack_framing_skipped(&t, 0x10, 4021, 0x1C0);
    wl3_shot_attack_began(&t, 0x10, 4021, 0x1D0, false, false, 6000, clock_at(60));
    e = wl3_shot_fired(&t, 0x10, 4021, 6040, clock_at(60));
    CHECK(e.number == 1 && !e.framing_skipped);
    wl3_shot_attack_framing_skipped(&t, 0, 4021, 0x1D0);
    wl3_shot_attack_framing_skipped(&t, 0x10, 4021, 0);
    e = wl3_shot_fired(&t, 0x10, 4021, 6050, clock_at(60));
    CHECK(!e.framing_skipped);
    scenario = "attack table: no mob";
    e = wl3_shot_fired(&t, 0, 1, 1, clock_at(0));
    CHECK(e.number == 0 && !e.began);
    wl3_shot_attack_began(&t, 0, 1, 0xC0, false, false, 1, clock_at(0));
    wl3_shot_attack_added(&t, 0, 1, 0xC0, true, false, 1);
    for (unsigned i = 0; i < WL3_SHOT_MOBS; ++i) CHECK(t.a[i].mob != 0 || (!t.a[i].added && !t.a[i].began));
    scenario = "attack table: past its size the oldest records give way in turn";
    memset(&t, 0, sizeof(t));
    for (uintptr_t m = 1; m <= WL3_SHOT_MOBS + 2; ++m) wl3_shot_attack_began(&t, m * 0x10, (uint32_t)m, m * 0x100, false, false, m, clock_at(0));
    e = wl3_shot_fired(&t, 0x30, 3, 100, clock_at(0));
    CHECK(e.began && e.since_began_ms == 97);
    e = wl3_shot_fired(&t, (WL3_SHOT_MOBS + 1) * 0x10, WL3_SHOT_MOBS + 1, 100, clock_at(0));
    CHECK(e.began && e.since_began_ms == 100 - (WL3_SHOT_MOBS + 1));
    e = wl3_shot_fired(&t, (WL3_SHOT_MOBS + 2) * 0x10, WL3_SHOT_MOBS + 2, 100, clock_at(0));
    CHECK(e.began && e.since_began_ms == 100 - (WL3_SHOT_MOBS + 2));
    e = wl3_shot_fired(&t, 0x20, 2, 100, clock_at(0));
    CHECK(!e.began);

    scenario = "attack table: the cover-ready step after the attack's addition is its step; one before belongs to an earlier command";
    memset(&t, 0, sizeof(t));
    wl3_shot_attack_added(&t, 0x10, 4021, 0xA0, true, false, 1000);
    wl3_shot_attack_stepped(&t, 0x10, 4021, WL3_SHOT_TIMED_OUT, true, 2016, 3020);
    wl3_shot_attack_began(&t, 0x10, 4021, 0xA0, false, false, 3300, clock_at(0));
    e = wl3_shot_fired(&t, 0x10, 4021, 3900, clock_at(0));
    CHECK(e.stepped && e.step == WL3_SHOT_TIMED_OUT && e.step_timed && e.step_ms == 2016);
    e = wl3_shot_fired(&t, 0x10, 4021, 4100, clock_at(0));
    CHECK(e.number == 2 && e.stepped && e.step == WL3_SHOT_TIMED_OUT);
    wl3_shot_attack_stepped(&t, 0x10, 4021, WL3_SHOT_MATCHED, true, 400, 5000);
    wl3_shot_attack_added(&t, 0x10, 4021, 0xB0, true, false, 5200);
    wl3_shot_attack_began(&t, 0x10, 4021, 0xB0, false, false, 5500, clock_at(0));
    e = wl3_shot_fired(&t, 0x10, 4021, 6000, clock_at(0));
    CHECK(!e.stepped);
    scenario = "attack table: with no addition seen, a step after the previous attack's fire event carries into the next start; one before doesn't";
    memset(&t, 0, sizeof(t));
    wl3_shot_attack_stepped(&t, 0x10, 4021, WL3_SHOT_MATCHED_AT_START, true, 0, 900);
    wl3_shot_attack_began(&t, 0x10, 4021, 0xA0, false, false, 1000, clock_at(0));
    e = wl3_shot_fired(&t, 0x10, 4021, 1500, clock_at(0));
    CHECK(e.stepped && e.step == WL3_SHOT_MATCHED_AT_START && e.step_ms == 0);
    wl3_shot_attack_stepped(&t, 0x10, 4021, WL3_SHOT_MATCHED, false, 0, 2500);
    wl3_shot_attack_began(&t, 0x10, 4021, 0xB0, false, false, 2800, clock_at(0));
    e = wl3_shot_bullet(&t, 0x10, 4021, 2900);
    CHECK(e.stepped && e.step == WL3_SHOT_MATCHED && !e.step_timed);
    e = wl3_shot_fired(&t, 0x10, 4021, 3300, clock_at(0));
    CHECK(e.stepped && e.step == WL3_SHOT_MATCHED);
    wl3_shot_attack_began(&t, 0x10, 4021, 0xC0, false, false, 4000, clock_at(0));
    e = wl3_shot_fired(&t, 0x10, 4021, 4500, clock_at(0));
    CHECK(!e.stepped);
    scenario = "attack table: another character's step, and a step for no mob, mark nothing";
    wl3_shot_attack_stepped(&t, 0x10, 4030, WL3_SHOT_TIMED_OUT, true, 2010, 5000);
    wl3_shot_attack_stepped(&t, 0, 4021, WL3_SHOT_TIMED_OUT, true, 2010, 5000);
    wl3_shot_attack_began(&t, 0x10, 4021, 0xD0, false, false, 5100, clock_at(0));
    e = wl3_shot_fired(&t, 0x10, 4021, 5600, clock_at(0));
    CHECK(!e.stepped);
}
static void two_layers(wl3_shot_anim *a) {
    wl3_shot_anim_unread(a);
    a->layer_count = 2;
    a->layer[0].known = a->layer[1].known = true;
    a->layer[0].short_name_hash = -1837405866;
    a->layer[0].normalized_time = 0.25f;
    a->layer[1].short_name_hash = 552418093;
    a->layer[1].normalized_time = 3.5f;
    a->layer[1].transition = true;
    for (unsigned p = 0; p < WL3_SHOT_PARAMS; ++p) a->param[p] = 0;
    a->param[WL3_SHOT_PARAM_HIGH_COVER] = 1;
    a->param_cover_direction.known = a->code_cover_direction.known = true;
    a->param_cover_direction.value = a->code_cover_direction.value = 1.0f;
    a->code_high_cover = 1;
    a->code_crouch = a->code_is_crouched = 0;
}
static const char *const unread_probe = " aimReadyStart=? readyEnters=? frozen=? cull=? visible=? layers=?->? param.coverReady=?->? param.coverBackReady=?->? "
                                        "param.highCover=?->? param.crouch=?->? param.combatCrouch=?->? param.reload=?->? param.coverDirection=?->? "
                                        "code.highCover=?->? "
                                        "code.crouch=?->? code.coverDirection=?->? code.isCrouched=?->?";
static void test_probe_lines(void) {
    char text[1024], want[1024];
    wl3_shot_cover_line c = {4021, 1, 0, WL3_SHOT_ENTER_COVER_READY, WL3_SHOT_TIMED_OUT, true, 2016, 1, 2, 0, 0};
    wl3_shot_cover_start s;
    wl3_shot_anim end, pose;
    wl3_shot_fire_line f;
    wl3_shot_ready_line r;
    wl3_shot_look_line l;
    scenario = "probe lines: a cover line with nothing read writes every probe field ?, after the existing fields";
    wl3_shot_format_cover(text, sizeof(text), &c);
    snprintf(want, sizeof(want), "shot_timing cover net=4021 owner=1 local=0 action=EnterCoverReady outcome=timed-out ms=2016 cover=Tall expected=HighRight aimReady=None%s",
             unread_probe);
    CHECK(same(text, want));
    c.dropped = 3;
    wl3_shot_format_cover(text, sizeof(text), &c);
    CHECK(same_head(text, "shot_timing cover net=4021 owner=1 local=0 action=EnterCoverReady outcome=timed-out ms=2016 cover=Tall expected=HighRight "
                          "aimReady=None dropped=3",
                    unread_probe));
    c.dropped = 0;
    scenario = "probe lines: a timed-out step whose animator didn't move: frozen=1, each value start->end";
    memset(&s, 0, sizeof(s));
    s.counted = true;
    s.aim_start = 0;
    s.cull = 0;
    s.visible = s.renderers = 2;
    two_layers(&s.anim);
    end = s.anim;
    end.param[WL3_SHOT_PARAM_COVER_READY] = 1;
    c.start = &s;
    c.end = &end;
    wl3_shot_format_cover(text, sizeof(text), &c);
    CHECK(same(text, "shot_timing cover net=4021 owner=1 local=0 action=EnterCoverReady outcome=timed-out ms=2016 cover=Tall expected=HighRight aimReady=None "
                     "aimReadyStart=None readyEnters=0 frozen=1 cull=AlwaysAnimate visible=2/2 layers=2->2 L0=-1837405866@0.250->-1837405866@0.250 "
                     "L1=552418093@3.500~->552418093@3.500~ param.coverReady=0->1 param.coverBackReady=0->0 param.highCover=1->1 param.crouch=0->0 "
                     "param.combatCrouch=0->0 param.reload=0->0 param.coverDirection=1.00->1.00 code.highCover=1->1 code.crouch=0->0 "
                     "code.coverDirection=1.00->1.00 code.isCrouched=0->0"));
    scenario = "probe lines: a start whose entries couldn't be counted reads readyEnters=?";
    s.counted = false;
    wl3_shot_format_cover(text, sizeof(text), &c);
    CHECK(strstr(text, " aimReadyStart=None readyEnters=? frozen=1 ") != NULL);
    s.counted = true;
    scenario = "probe lines: one that moved and entered a ready state: frozen=0, the entries counted; a culled, unseen start; a layer unread";
    end.layer[0].short_name_hash = 77;
    end.layer[0].normalized_time = 0.1f;
    end.layer[1].known = false;
    end.code_crouch = -1;
    end.param_cover_direction.known = false;
    s.enters = 1;
    s.cull = 2;
    s.visible = 0;
    s.aim_start = 3;
    c.outcome = WL3_SHOT_MATCHED;
    c.ms = 430;
    c.aim = 2;
    wl3_shot_format_cover(text, sizeof(text), &c);
    CHECK(same(text, "shot_timing cover net=4021 owner=1 local=0 action=EnterCoverReady outcome=matched ms=430 cover=Tall expected=HighRight aimReady=HighRight "
                     "aimReadyStart=HighLeft readyEnters=1 frozen=0 cull=CullCompletely visible=0/2 layers=2->2 L0=-1837405866@0.250->77@0.100 "
                     "L1=552418093@3.500~->? param.coverReady=0->1 param.coverBackReady=0->0 param.highCover=1->1 param.crouch=0->0 "
                     "param.combatCrouch=0->0 param.reload=0->0 param.coverDirection=1.00->? code.highCover=1->1 code.crouch=0->? "
                     "code.coverDirection=1.00->1.00 code.isCrouched=0->0"));
    scenario = "probe lines: a step matched at its start has no frozen verdict; an unread visibility, cullingMode and layer count are ?";
    c.outcome = WL3_SHOT_MATCHED_AT_START;
    c.ms = 0;
    end = s.anim;
    s.visible = -1;
    s.cull = -1;
    s.anim.layer_count = -1;
    wl3_shot_format_cover(text, sizeof(text), &c);
    CHECK(strstr(text, " readyEnters=1 frozen=? cull=? visible=? layers=?->2 L0=?->-1837405866@0.250 L1=?->552418093@3.500~ param.coverReady=0->0 ") != NULL);
    s.visible = 1;
    s.renderers = -1;
    wl3_shot_format_cover(text, sizeof(text), &c);
    CHECK(strstr(text, " visible=? ") != NULL);
    scenario = "probe lines: an untimed step (its start not seen here) has no start fields";
    c.timed = false;
    c.outcome = WL3_SHOT_TIMED_OUT;
    c.start = NULL;
    wl3_shot_format_cover(text, sizeof(text), &c);
    CHECK(strstr(text, " ms=? ") && strstr(text, " aimReadyStart=? readyEnters=? frozen=? cull=? visible=? layers=?->2 L0=?->-1837405866@0.250 "));
    CHECK(wl3_shot_format_cover(text, 40, &c) > 39 && strlen(text) == 39);

    scenario = "probe lines: a fire line's step, its time, the facing error, the aim parameter and the pose come last; unread they are ?";
    memset(&f, 0, sizeof(f));
    f.net = 4021;
    f.owner = 1;
    f.count = 4;
    f.event.number = 1;
    f.event.began = f.event.added = f.event.waited = f.event.held = true;
    f.event.since_began_ms = 1712;
    f.event.since_added_ms = 2100;
    f.event.framing_wait_ms = 240;
    f.aim = f.cover = f.in_cover = -1;
    wl3_shot_format_fire(text, sizeof(text), &f);
    CHECK(same(text, "shot_timing fire net=4021 owner=1 local=0 shot=1 ms=1712 addedMs=2100 framingWaitMs=240 framingSkipped=0 count=4 step=none stepMs=? "
                     "facing=? aimParam=? aimReady=? cover=? inCover=? code.highCover=? layers=? param.combatCrouch=? code.isCrouched=?"));
    f.event.stepped = f.event.step_timed = true;
    f.event.step = WL3_SHOT_TIMED_OUT;
    f.event.step_ms = 2016;
    f.facing.known = f.aim_param.known = true;
    f.facing.value = 97.46f;
    f.aim_param.value = 0.8f;
    f.dropped = 2;
    f.aim = 3;
    f.cover = 1;
    f.in_cover = 1;
    two_layers(&pose);
    f.pose = &pose;
    wl3_shot_format_fire(text, sizeof(text), &f);
    CHECK(same(text, "shot_timing fire net=4021 owner=1 local=0 shot=1 ms=1712 addedMs=2100 framingWaitMs=240 framingSkipped=0 count=4 dropped=2 "
                     "step=timed-out stepMs=2016 facing=97.5 aimParam=0.80 aimReady=HighLeft cover=Tall inCover=1 code.highCover=1 layers=2 "
                     "L0=-1837405866@0.250 L1=552418093@3.500~ param.combatCrouch=0 code.isCrouched=0"));
    f.event.step = WL3_SHOT_MATCHED_AT_START;
    f.event.step_timed = false;
    wl3_shot_format_fire(text, sizeof(text), &f);
    CHECK(strstr(text, " step=matched-at-start stepMs=? facing=97.5 ") != NULL);
    scenario = "probe lines: a fire line's cover type outside the enum is its number, and a layer unread is ?";
    f.cover = 9;
    pose.layer[1].known = false;
    pose.code_high_cover = 0;
    wl3_shot_format_fire(text, sizeof(text), &f);
    CHECK(ends_with(text, " aimReady=HighLeft cover=9 inCover=1 code.highCover=0 layers=2 L0=-1837405866@0.250 L1=? param.combatCrouch=0 "
                         "code.isCrouched=0"));

    scenario = "probe lines: the aimready and look lines";
    memset(&r, 0, sizeof(r));
    r.net = 4021;
    r.owner = 1;
    r.state = 2;
    r.before = 0;
    r.after = 2;
    r.layer = 1;
    r.hash = -1837405866;
    r.stepped = true;
    r.step_ms = 430;
    wl3_shot_format_ready(text, sizeof(text), &r);
    CHECK(same(text, "shot_timing aimready net=4021 owner=1 local=0 state=HighRight layer=1 hash=-1837405866 aimReady=None->HighRight stepMs=430"));
    r.before = r.layer = -1;
    r.stepped = false;
    r.state = 9;
    r.dropped = 4;
    wl3_shot_format_ready(text, sizeof(text), &r);
    CHECK(same(text, "shot_timing aimready net=4021 owner=1 local=0 state=9 layer=? hash=-1837405866 aimReady=?->HighRight stepMs=none dropped=4"));
    memset(&l, 0, sizeof(l));
    l.net = 4021;
    l.owner = 1;
    l.local = 232;
    l.count = 24;
    l.state = 3;
    l.blocked = 1;
    l.aim = 2;
    wl3_shot_format_look(text, sizeof(text), &l);
    CHECK(same(text, "shot_timing look net=4021 owner=1 local=232 count=24 state=DoingAction blocked=1 ignored=1 aimReady=HighRight"));
    l.state = 2;
    wl3_shot_format_look(text, sizeof(text), &l);
    CHECK(same(text, "shot_timing look net=4021 owner=1 local=232 count=24 state=Thinking blocked=1 ignored=0 aimReady=HighRight"));
    l.state = 3;
    l.blocked = -1;
    l.aim = -1;
    l.dropped = 1;
    wl3_shot_format_look(text, sizeof(text), &l);
    CHECK(same(text, "shot_timing look net=4021 owner=1 local=232 count=24 state=DoingAction blocked=? ignored=? aimReady=? dropped=1"));
    l.state = -1;
    l.blocked = 0;
    wl3_shot_format_look(text, sizeof(text), &l);
    CHECK(strstr(text, " state=? blocked=0 ignored=0 ") != NULL);
}
static void test_lines(void) {
    char text[1024];
    wl3_shot_cover_line c = {4021, 1, 0, WL3_SHOT_ENTER_COVER_READY, WL3_SHOT_TIMED_OUT, true, 2016, 1, 2, 0, 0};
    wl3_shot_fire_line f;
    memset(&f, 0, sizeof(f));
    scenario = "lines";
    wl3_shot_format_cover(text, sizeof(text), &c);
    CHECK(same_cover(text, "shot_timing cover net=4021 owner=1 local=0 action=EnterCoverReady outcome=timed-out ms=2016 cover=Tall expected=HighRight aimReady=None"));
    c.kind = WL3_SHOT_EXIT_COVER_READY;
    c.outcome = WL3_SHOT_MATCHED;
    c.timed = false;
    c.cover = 9;
    c.expected = 7;
    c.aim = -1;
    c.dropped = 3;
    wl3_shot_format_cover(text, sizeof(text), &c);
    CHECK(same_cover(text, "shot_timing cover net=4021 owner=1 local=0 action=ExitCoverReady outcome=matched ms=? cover=9 expected=7 aimReady=? dropped=3"));
    f.net = 4021;
    f.owner = 1;
    f.count = 4;
    f.event.number = 1;
    f.event.began = f.event.added = f.event.waited = f.event.held = true;
    f.event.since_began_ms = 1712;
    f.event.since_added_ms = 2100;
    f.event.framing_wait_ms = 240;
    wl3_shot_format_fire(text, sizeof(text), &f);
    CHECK(same_fire(text, "shot_timing fire net=4021 owner=1 local=0 shot=1 ms=1712 addedMs=2100 framingWaitMs=240 framingSkipped=0 count=4"));
    f.event.uncommanded = true;
    wl3_shot_format_fire(text, sizeof(text), &f);
    CHECK(same_fire(text, "shot_timing fire net=4021 owner=1 local=0 shot=1 ms=1712 addedMs=2100 framingWaitMs=240 framingSkipped=0"));
    f.event.uncommanded = false;
    f.event.held = false;
    wl3_shot_format_fire(text, sizeof(text), &f);
    CHECK(same_fire(text, "shot_timing fire net=4021 owner=1 local=0 shot=1 ms=1712 addedMs=2100 framingWaitMs=240 framingSkipped=0"));
    f.event.framing_wait_ms = 0;
    f.event.framing_skipped = true;
    f.event.held = true;
    wl3_shot_format_fire(text, sizeof(text), &f);
    CHECK(same_fire(text, "shot_timing fire net=4021 owner=1 local=0 shot=1 ms=1712 addedMs=2100 framingWaitMs=0 framingSkipped=1 count=4"));
    f.count = 0;
    f.event.began = f.event.added = f.event.waited = false;
    f.dropped = 2;
    wl3_shot_format_fire(text, sizeof(text), &f);
    CHECK(same_fire(text, "shot_timing fire net=4021 owner=1 local=0 shot=1 ms=? addedMs=? framingWaitMs=? framingSkipped=? dropped=2"));
    f.local = 1;
    f.dropped = 0;
    memset(&f.event, 0, sizeof(f.event));
    f.event.number = 1;
    f.event.added = f.event.began = f.event.fired = true;
    f.event.since_added_ms = 2300;
    f.event.since_began_ms = 2104;
    f.event.since_fired_ms = 1980;
    wl3_shot_format_bullet(text, sizeof(text), &f);
    CHECK(same(text, "shot_timing bullet net=4021 owner=1 local=1 bullet=1 attackMs=2104 addedMs=2300 fireMs=1980"));
    memset(&f.event, 0, sizeof(f.event));
    f.event.number = 1;
    wl3_shot_format_bullet(text, sizeof(text), &f);
    CHECK(same(text, "shot_timing bullet net=4021 owner=1 local=1 bullet=1 attackMs=? addedMs=? fireMs=none"));
    CHECK(wl3_shot_format_fire(text, 16, &f) > 15 && strlen(text) == 15);
    test_probe_lines();
}

/* ---- the detours ---- */
static void test_cover_detours(void) {
    uint64_t waited;
    use_models();
    scenario = "EnterCoverReady matched while waiting: one line, timed from its Activate on this peer";
    reset_world();
    on(&enter, &pc);
    aim_ready(0);
    enter_activate_detour(&enter, NULL);
    CHECK(logs == 0);
    wait_ms(16);
    CHECK(!enter_complete_detour(&enter, NULL) && logs == 0);
    wait_ms(32);
    aim_ready(2);
    CHECK(enter_complete_detour(&enter, NULL) && logs == 1 && !last_was_debug());
    CHECK(same_cover(last_line(), "shot_timing cover net=4021 owner=1 local=0 action=EnterCoverReady outcome=matched ms=48 cover=Tall expected=HighRight aimReady=HighRight"));
    CHECK(enter_complete_detour(&enter, NULL) && logs == 1);

    scenario = "EnterCoverReady whose state never comes times out just past 2 s, as the game's own comparison does";
    reset_world();
    on(&enter, &pc);
    aim_ready(0);
    enter_activate_detour(&enter, NULL);
    waited = run_until_complete(enter_complete_detour, &enter, 16, 5000);
    CHECK(waited > 2000 && waited <= 2016 && logs == 1 && !last_was_debug());
    CHECK(same_cover(last_line(), "shot_timing cover net=4021 owner=1 local=0 action=EnterCoverReady outcome=timed-out ms=2016 cover=Tall expected=HighRight aimReady=None"));

    scenario = "EnterCoverReady already in its state: matched at its start, in Activate, a debug line";
    reset_world();
    on(&enter, &pc);
    aim_ready(2);
    enter_activate_detour(&enter, NULL);
    CHECK(logs == 1 && last_was_debug() &&
          same_cover(last_line(), "shot_timing cover net=4021 owner=1 local=0 action=EnterCoverReady outcome=matched-at-start ms=0 cover=Tall expected=HighRight aimReady=HighRight"));
    CHECK(enter_complete_detour(&enter, NULL) && logs == 1);

    scenario = "ExitCoverReady: ClearCoverReady gives None at once; with no animator the state stays and it times out";
    reset_world();
    local = 232;
    on(&exit_, &pc);
    aim_ready(3);
    exit_activate_detour(&exit_, NULL);
    CHECK(logs == 1 && last_was_debug() &&
          same_cover(last_line(), "shot_timing cover net=4021 owner=1 local=232 action=ExitCoverReady outcome=matched-at-start ms=0 cover=Tall expected=None aimReady=None"));
    reset_world();
    has_animator = false;
    on(&exit_, &pc);
    aim_ready(3);
    exit_activate_detour(&exit_, NULL);
    waited = run_until_complete(exit_complete_detour, &exit_, 16, 5000);
    CHECK(waited > 2000 && logs == 1);
    CHECK(same_cover(last_line(), "shot_timing cover net=4021 owner=1 local=0 action=ExitCoverReady outcome=timed-out ms=2016 cover=Tall expected=None aimReady=HighLeft"));

    scenario = "a cleared action whose address a new one takes is timed from the new one's start";
    reset_world();
    on(&enter, &pc);
    aim_ready(0);
    enter_activate_detour(&enter, NULL);
    wait_ms(1500);
    memset(enter.raw + 0x40, 0, sizeof(enter.raw) - 0x40);
    enter_activate_detour(&enter, NULL);
    wait_ms(100);
    aim_ready(2);
    CHECK(enter_complete_detour(&enter, NULL) && logs == 1 && strstr(last_line(), " outcome=matched ms=100 "));

    scenario = "an action that began as nobody's tracked unit's, at the address of a cleared one, is untimed when it ends as one's";
    reset_world();
    on(&enter, &pc);
    aim_ready(0);
    enter_activate_detour(&enter, NULL);
    wait_ms(700);
    memset(enter.raw + 0x40, 0, sizeof(enter.raw) - 0x40);
    AT(bool, pc, G_MOB_IN_COMBAT) = false;
    enter_activate_detour(&enter, NULL);
    AT(bool, pc, G_MOB_IN_COMBAT) = true;
    aim_ready(2);
    CHECK(enter_complete_detour(&enter, NULL) && logs == 1 && strstr(last_line(), " outcome=matched ms=? "));

    scenario = "a completion at Activate frees the slot a cleared action left at its address, so other characters' pending ones keep theirs";
    {
        static fobj pending[WL3_SHOT_COVERS], mobs[WL3_SHOT_COVERS];
        reset_world();
        aim_ready(0);
        for (unsigned i = 0; i < WL3_SHOT_COVERS; ++i) another_pc(&mobs[i]);
        for (unsigned i = 0; i + 1 < WL3_SHOT_COVERS; ++i) {
            on(&pending[i], &mobs[i]);
            enter_activate_detour(&pending[i], NULL);
        }
        on(&enter, &pc);
        enter_activate_detour(&enter, NULL);
        memset(enter.raw + 0x40, 0, sizeof(enter.raw) - 0x40);
        aim_ready(2);
        enter_activate_detour(&enter, NULL);
        aim_ready(0);
        on(&pending[WL3_SHOT_COVERS - 1], &mobs[WL3_SHOT_COVERS - 1]);
        enter_activate_detour(&pending[WL3_SHOT_COVERS - 1], NULL);
        wait_ms(30);
        aim_ready(2);
        CHECK(enter_complete_detour(&pending[0], NULL) && strstr(last_line(), " outcome=matched ms=30 "));
    }

    scenario = "no line for an NPC of a player's faction (a turret), a character out of a fight, a Pc of no player's faction, or "
               "with the feature inactive; the original runs each time";
    reset_world();
    on(&enter, &npc);
    aim_ready(2);
    enter_activate_detour(&enter, NULL);
    CHECK(AT(bool, enter, G_ENTER_COMPLETE) && logs == 0);
    reset_world();
    AT(bool, pc, G_MOB_IN_COMBAT) = false;
    on(&enter, &pc);
    aim_ready(0);
    enter_activate_detour(&enter, NULL);
    run_until_complete(enter_complete_detour, &enter, 16, 5000);
    CHECK(AT(bool, enter, G_ENTER_COMPLETE) && logs == 0);
    reset_world();
    active = 0;
    on(&enter, &pc);
    aim_ready(0);
    enter_activate_detour(&enter, NULL);
    run_until_complete(enter_complete_detour, &enter, 16, 5000);
    CHECK(AT(bool, enter, G_ENTER_COMPLETE) && logs == 0 && !covers.s[0].action);
    reset_world();
    AT(int, pc, G_MOB_FACTION) = 88;
    on(&enter, &pc);
    aim_ready(2);
    enter_activate_detour(&enter, NULL);
    CHECK(logs == 0);
}
static void test_attack_detours(void) {
    use_models();
    scenario = "the host: the attack's first fire event, with the camera's framing wait and the queue's count; the next shot at debug";
    reset_world();
    queue_count = 4;
    AT(void *, pc, G_VIEW) = NULL;
    identity_of_unasked = &view;
    on(&attack, &pc);
    camera_wait = 1000;
    attack_added(&pc, &attack, true);
    CHECK(netid_asks == 1 && AT(void *, pc, G_VIEW) == &view);
    attack_activate_detour(&attack, NULL);
    wait_ms(1712);
    camera_wait = 1240;
    fire(&pc);
    CHECK(executes == 1 && logs == 1 && !last_was_debug() &&
          same_fire(last_line(), "shot_timing fire net=4021 owner=1 local=0 shot=1 ms=1712 addedMs=1712 framingWaitMs=240 framingSkipped=0 count=4"));
    wait_ms(300);
    fire(&pc);
    CHECK(executes == 2 && logs == 2 && last_was_debug() &&
          same_fire(last_line(), "shot_timing fire net=4021 owner=1 local=0 shot=2 ms=2012 addedMs=2012 framingWaitMs=240 framingSkipped=0 count=4"));
    CHECK(netid_asks == 1);
    scenario = "the host: an attack no held command issued (the end-of-turn Prepare's, a hold) or no addition seen: no count";
    new_attack();
    attack_added(&pc, &attack, false);
    attack_activate_detour(&attack, NULL);
    fire(&pc);
    CHECK(same_fire(last_line(), "shot_timing fire net=4021 owner=1 local=0 shot=1 ms=0 addedMs=0 framingWaitMs=0 framingSkipped=0"));
    new_attack();
    attack_activate_detour(&attack, NULL);
    fire(&pc);
    CHECK(same_fire(last_line(), "shot_timing fire net=4021 owner=1 local=0 shot=1 ms=0 addedMs=? framingWaitMs=0 framingSkipped=0"));
    scenario = "the camera's framing-wait clock unread at the start or at the fire event: framingWaitMs=?";
    new_attack();
    camera_known = false;
    attack_activate_detour(&attack, NULL);
    camera_known = true;
    fire(&pc);
    CHECK(strstr(last_line(), " framingWaitMs=?") != NULL);
    new_attack();
    attack_activate_detour(&attack, NULL);
    camera_known = false;
    fire(&pc);
    CHECK(strstr(last_line(), " framingWaitMs=?") != NULL);
    scenario = "a net id whose getter raises is 0, and the game's method still runs";
    reset_world();
    AT(void *, other_pc, G_VIEW) = NULL;
    netid_raises = true;
    fire(&other_pc);
    CHECK(executes == 1 && netid_asks == 1 && same_fire(last_line(), "shot_timing fire net=0 owner=232 local=0 shot=1 ms=? addedMs=? framingWaitMs=? framingSkipped=?"));

    scenario = "an ambush or scripted attack's fire line has no count, even one reported as held; a commanded one's has";
    reset_world();
    queue_count = 4;
    on(&attack, &pc);
    AT(bool, attack, G_ATTACK_AMBUSH) = true;
    attack_added(&pc, &attack, true);
    attack_activate_detour(&attack, NULL);
    fire(&pc);
    CHECK(same_fire(last_line(), "shot_timing fire net=4021 owner=1 local=0 shot=1 ms=0 addedMs=0 framingWaitMs=0 framingSkipped=0"));
    new_attack();
    AT(bool, attack, G_ATTACK_SCRIPTED) = true;
    attack_added(&pc, &attack, true);
    attack_activate_detour(&attack, NULL);
    fire(&pc);
    CHECK(same_fire(last_line(), "shot_timing fire net=4021 owner=1 local=0 shot=1 ms=0 addedMs=0 framingWaitMs=0 framingSkipped=0"));
    new_attack();
    AT(bool, attack, G_ATTACK_AMBUSH) = true;
    added_observer = NULL;
    CHECK(post() && added_observer == attack_added);
    added_observer(&pc, &attack, true);
    AT(bool, attack, G_ATTACK_AMBUSH) = false;
    fire(&pc);
    CHECK(same_fire(last_line(), "shot_timing fire net=4021 owner=1 local=0 shot=1 ms=? addedMs=0 framingWaitMs=? framingSkipped=?"));
    new_attack();
    added_observer(&pc, &attack, true);
    attack_activate_detour(&attack, NULL);
    fire(&pc);
    CHECK(same_fire(last_line(), "shot_timing fire net=4021 owner=1 local=0 shot=1 ms=0 addedMs=0 framingWaitMs=0 framingSkipped=0 count=4"));

    scenario = "the host: its own client's run of the bullet RPC is a bullet line, its fireMs the send's delay";
    reset_world();
    observer = NULL;
    CHECK(post() && observer == bullet_arrived);
    on(&attack, &pc);
    attack_activate_detour(&attack, NULL);
    wait_ms(900);
    fire(&pc);
    wait_ms(120);
    observer(&pc);
    CHECK(!last_was_debug() && same(last_line(), "shot_timing bullet net=4021 owner=1 local=0 bullet=1 attackMs=1020 addedMs=? fireMs=120"));
    wait_ms(30);
    observer(&pc);
    CHECK(last_was_debug() && same(last_line(), "shot_timing bullet net=4021 owner=1 local=0 bullet=2 attackMs=1050 addedMs=? fireMs=150"));
    wait_ms(WL3_SHOT_LATE_BULLET_MS);
    observer(&pc);
    CHECK(!last_was_debug() && strstr(last_line(), " bullet=3 ") != NULL);

    scenario = "a re-activated attack keeps its start; the next attack restarts, and an attack with no start seen says so";
    reset_world();
    on(&attack, &pc);
    attack_activate_detour(&attack, NULL);
    wait_ms(500);
    attack_activate_detour(&attack, NULL);
    wait_ms(500);
    fire(&pc);
    CHECK(strstr(last_line(), " shot=1 ms=1000 ") != NULL);
    new_attack();
    attack_activate_detour(&attack, NULL);
    wait_ms(40);
    fire(&pc);
    CHECK(!last_was_debug() && same_fire(last_line(), "shot_timing fire net=4021 owner=1 local=0 shot=1 ms=40 addedMs=? framingWaitMs=0 framingSkipped=0"));
    fire(&other_pc);
    CHECK(!last_was_debug() && same_fire(last_line(), "shot_timing fire net=4020 owner=232 local=0 shot=1 ms=? addedMs=? framingWaitMs=? framingSkipped=?"));
    fire(&npc);
    CHECK(executes == 4 && same_fire(last_line(), "shot_timing fire net=4020 owner=232 local=0 shot=1 ms=? addedMs=? framingWaitMs=? framingSkipped=?"));

    scenario = "a guest: its copy's fire event, then the host's bullets: late ones at info, one soon after a fire event at debug";
    reset_world();
    local = 1;
    queue_count = 7;
    on(&attack, &pc);
    attack_added(&pc, &attack, true);
    attack_activate_detour(&attack, NULL);
    wait_ms(700);
    fire(&pc);
    CHECK(same_fire(last_line(), "shot_timing fire net=4021 owner=1 local=1 shot=1 ms=700 addedMs=700 framingWaitMs=0 framingSkipped=0 count=7"));
    wait_ms(2000);
    bullet_arrived(&pc);
    CHECK(!last_was_debug() && same(last_line(), "shot_timing bullet net=4021 owner=1 local=1 bullet=1 attackMs=2700 addedMs=2700 fireMs=2000"));
    wait_ms(100);
    bullet_arrived(&pc);
    CHECK(!last_was_debug() && same(last_line(), "shot_timing bullet net=4021 owner=1 local=1 bullet=2 attackMs=2800 addedMs=2800 fireMs=2100"));
    fire(&pc);
    CHECK(last_was_debug() && strstr(last_line(), " shot=2 ms=2800 ") != NULL);
    wait_ms(50);
    bullet_arrived(&pc);
    CHECK(last_was_debug() && same(last_line(), "shot_timing bullet net=4021 owner=1 local=1 bullet=3 attackMs=2850 addedMs=2850 fireMs=50"));
    scenario = "a guest: bullets before its copy fires, at info, and one for a character whose attack never began here";
    reset_world();
    local = 232;
    on(&attack, &pc);
    attack_activate_detour(&attack, NULL);
    wait_ms(250);
    bullet_arrived(&pc);
    CHECK(!last_was_debug() && same(last_line(), "shot_timing bullet net=4021 owner=1 local=232 bullet=1 attackMs=250 addedMs=? fireMs=none"));
    bullet_arrived(&pc);
    CHECK(!last_was_debug() && same(last_line(), "shot_timing bullet net=4021 owner=1 local=232 bullet=2 attackMs=250 addedMs=? fireMs=none"));
    bullet_arrived(&other_pc);
    CHECK(same(last_line(), "shot_timing bullet net=4020 owner=232 local=232 bullet=1 attackMs=? addedMs=? fireMs=none"));
    logs = 0;
    bullet_arrived(&npc);
    active = 0;
    bullet_arrived(&pc);
    fire(&pc);
    attack_activate_detour(&attack, NULL);
    CHECK(logs == 0 && executes == 1);

    scenario = "a guest: the host's bullet that arrives before this copy's attack starts (its cover-ready step waiting) is the attack's first";
    reset_world();
    local = 1;
    CHECK(post() && added_observer == attack_added);
    on(&attack, &pc);
    attack_activate_detour(&attack, NULL);
    wait_ms(600);
    fire(&pc);
    bullet_arrived(&pc);
    CHECK(same(last_line(), "shot_timing bullet net=4021 owner=1 local=1 bullet=1 attackMs=600 addedMs=? fireMs=0"));
    new_attack();
    added_observer(&pc, &attack, true);
    wait_ms(2000);
    bullet_arrived(&pc);
    CHECK(!last_was_debug() && same(last_line(), "shot_timing bullet net=4021 owner=1 local=1 bullet=1 attackMs=? addedMs=2000 fireMs=none"));
    wait_ms(30);
    attack_activate_detour(&attack, NULL);
    wait_ms(400);
    fire(&pc);
    CHECK(!last_was_debug() && same_fire(last_line(), "shot_timing fire net=4021 owner=1 local=1 shot=1 ms=400 addedMs=2430 framingWaitMs=0 framingSkipped=0"));
    bullet_arrived(&pc);
    CHECK(last_was_debug() && same(last_line(), "shot_timing bullet net=4021 owner=1 local=1 bullet=2 attackMs=400 addedMs=2430 fireMs=0"));
    scenario = "an attack added to an NPC, a character out of a fight, or with the feature inactive opens no attack";
    added_observer(&npc, &attack, true);
    AT(bool, pc, G_MOB_IN_COMBAT) = false;
    added_observer(&pc, &attack, true);
    AT(bool, pc, G_MOB_IN_COMBAT) = true;
    active = 0;
    added_observer(&pc, &attack, true);
    active = 1;
    bullet_arrived(&pc);
    CHECK(last_was_debug() && strstr(last_line(), " bullet=3 attackMs=400 ") != NULL);

    scenario = "the attacker's own peer in a phase, in the game's order: a one-round attack's one ask, answered done while the camera "
               "frames, marks its fire line; the next attack's line, with no framing, doesn't carry it";
    reset_world();
    local = 1;
    queue_count = 4;
    CHECK(post() && skip_observer == framing_skipped);
    on(&attack, &pc);
    camera_wait = 500;
    attack_added(&pc, &attack, true);
    attack_activate_detour(&attack, NULL);
    wait_ms(16);
    skip_observer(&attack);
    wait_ms(32);
    fire(&pc);
    CHECK(same_fire(last_line(), "shot_timing fire net=4021 owner=1 local=1 shot=1 ms=48 addedMs=48 framingWaitMs=0 framingSkipped=1 count=4"));
    new_attack();
    attack_added(&pc, &attack, true);
    attack_activate_detour(&attack, NULL);
    wait_ms(48);
    fire(&pc);
    CHECK(same_fire(last_line(), "shot_timing fire net=4021 owner=1 local=1 shot=1 ms=48 addedMs=48 framingWaitMs=0 framingSkipped=0 count=4"));
    scenario = "a multi-round attack: a skip before its first shot marks that shot's line; one between shots marks only the later shots";
    new_attack();
    attack_added(&pc, &attack, true);
    attack_activate_detour(&attack, NULL);
    wait_ms(40);
    fire(&pc);
    CHECK(!last_was_debug() && strstr(last_line(), " shot=1 ") && strstr(last_line(), " framingSkipped=0"));
    skip_observer(&attack);
    wait_ms(300);
    fire(&pc);
    CHECK(last_was_debug() && strstr(last_line(), " shot=2 ") && strstr(last_line(), " framingSkipped=1"));
    scenario = "with no phase the attack waits, and its line shows the wait and no skip";
    new_attack();
    attack_added(&pc, &attack, true);
    attack_activate_detour(&attack, NULL);
    wait_ms(1000);
    camera_wait = 1468;
    fire(&pc);
    CHECK(same_fire(last_line(), "shot_timing fire net=4021 owner=1 local=1 shot=1 ms=1000 addedMs=1000 framingWaitMs=968 framingSkipped=0 count=4"));
    scenario = "a skip told for an NPC's attack, for another action, with no attack or with the feature inactive marks nothing";
    new_attack();
    attack_activate_detour(&attack, NULL);
    {
        fobj npc_attack, other_attack;
        memset(&npc_attack, 0, sizeof(npc_attack));
        memset(&other_attack, 0, sizeof(other_attack));
        on(&npc_attack, &npc);
        on(&other_attack, &pc);
        skip_observer(&npc_attack);
        skip_observer(&other_attack);
        skip_observer(NULL);
        active = 0;
        skip_observer(&attack);
        active = 1;
    }
    fire(&pc);
    CHECK(strstr(last_line(), " framingSkipped=0"));
    scenario = "with the camera's clock unknown the skip is unknown too";
    new_attack();
    attack_activate_detour(&attack, NULL);
    skip_observer(&attack);
    camera_known = false;
    fire(&pc);
    CHECK(strstr(last_line(), " framingWaitMs=? framingSkipped=?"));
}
static void test_rate(void) {
    const unsigned extra = 8;
    char dropped[32];
    use_models();
    scenario = "rate: matched cover lines have a burst, then one line per refill that says how many were dropped";
    reset_world();
    for (unsigned i = 0; i < WL3_TURNLOG_BURST + extra; ++i) matched_cover();
    CHECK(info_lines_with("shot_timing cover ") == (int)WL3_TURNLOG_BURST && logs == (int)WL3_TURNLOG_BURST);
    wait_ms(WL3_TURNLOG_REFILL_MS);
    matched_cover();
    snprintf(dropped, sizeof(dropped), " dropped=%u", extra);
    CHECK(strstr(last_line(), " outcome=matched ") && strstr(last_line(), dropped) != NULL);

    scenario = "rate: with the cover budget spent, a matched cover line drops, and timed-out cover lines, matched-at-start ones (at debug) "
               "and each attack's first fire line still go out";
    reset_world();
    spend(&cover_rate, WL3_TURNLOG_TOTAL);
    matched_cover();
    CHECK(logs == 0);
    memset(&enter, 0, sizeof(enter));
    on(&enter, &pc);
    aim_ready(0);
    enter_activate_detour(&enter, NULL);
    spend(&cover_rate, WL3_TURNLOG_TOTAL);
    run_until_complete(enter_complete_detour, &enter, 16, 5000);
    CHECK(logs == 1 && !last_was_debug() && strstr(last_line(), " outcome=timed-out ") != NULL);
    memset(&enter, 0, sizeof(enter));
    on(&enter, &pc);
    aim_ready(2);
    enter_activate_detour(&enter, NULL);
    CHECK(logs == 2 && last_was_debug() && strstr(last_line(), " outcome=matched-at-start ") != NULL);
    for (int i = 0; i < 40; ++i) {
        new_attack();
        attack_activate_detour(&attack, NULL);
        fire(&pc);
    }
    CHECK(info_lines_with("shot_timing fire ") == 40 && logs == 42 && !last_was_debug() && !strstr(last_line(), "dropped"));

    scenario = "rate: an attack's first bullet line bypasses the bucket; later info bullet lines take it, a debug one doesn't, and "
               "the last one before the limit says so";
    reset_world();
    on(&attack, &pc);
    attack_activate_detour(&attack, NULL);
    fire(&pc);
    spend(&bullet_rate, WL3_TURNLOG_TOTAL);
    bullet_arrived(&pc);
    CHECK(logs == 2 && !last_was_debug() && strstr(last_line(), " bullet=1 ") != NULL);
    spend(&bullet_rate, WL3_TURNLOG_TOTAL - 1);
    bullet_arrived(&pc);
    CHECK(logs == 3 && last_was_debug() && strstr(last_line(), " bullet=2 ") != NULL);
    wait_ms(WL3_SHOT_LATE_BULLET_MS + 1);
    bullet_arrived(&pc);
    CHECK(logs == 5 && same(lines[3].text, "shot_timing: the info bullet lines reach their limit after this one") && strstr(last_line(), " bullet=3 "));
    wait_ms(WL3_SHOT_LATE_BULLET_MS + 1);
    bullet_arrived(&pc);
    CHECK(logs == 5);
    new_attack();
    attack_activate_detour(&attack, NULL);
    fire(&pc);
    bullet_arrived(&pc);
    CHECK(logs == 7 && !last_was_debug() && strstr(last_line(), "shot_timing bullet ") && strstr(lines[5].text, "shot_timing fire "));
}
static void test_post(void) {
    scenario = "post_init";
    reset_world();
    exports_found = 0;
    CHECK(!post() && strstr(last_line(), "shot_timing post_init FAIL") != NULL);
    exports_found = 1;
    pc_found = 0;
    CHECK(!post() && strstr(last_line(), "Pc=0") != NULL);
    pc_found = 1;
    netid_found = 0;
    CHECK(!post() && strstr(last_line(), "NetworkBehaviour.get_netId=0") != NULL);
    netid_found = 1;
    scenario = "post_init: an observer slot another feature holds fails the feature, and the fire observer it took is released";
    observer = NULL;
    added_observer = NULL;
    skip_observer = NULL;
    rrf_refuses = true;
    CHECK(!post() && observer == NULL && same(last_line(), "shot_timing post_init FAIL: refill_return_fix's RpcFireBullet observer is another feature's"));
    rrf_refuses = false;
    cq_refuses = true;
    CHECK(!post() && observer == NULL && added_observer == NULL &&
          same(last_line(), "shot_timing post_init FAIL: combat_queue's attack-added observer is another feature's"));
    cq_refuses = false;
    camera_refuses = true;
    CHECK(!post() && observer == NULL && added_observer == NULL && skip_observer == NULL &&
          same(last_line(), "shot_timing post_init FAIL: combat_phase_camera's skip observer is another feature's"));
    camera_refuses = false;
    scenario = "post_init: the three observers registered, and the Crouch observer with anim_crouch_api";
    (void)wl3_anim_crouch_set_observer(NULL);
    CHECK(post() && observer == bullet_arrived && added_observer == attack_added && skip_observer == framing_skipped &&
          anim_crouch_observer_slot == crouch_observed && strstr(last_line(), "shot_timing ready:") != NULL);
    CHECK(shot_timing.flags == 0 && shot_timing.dependency_count == 2 && !strcmp(shot_timing.dependencies[0], "ui_api") &&
          !strcmp(shot_timing.dependencies[1], "anim_crouch_api") && shot_timing.hook_count == 11 && shot_timing.patch_count == 1);
}

/* ---- the probe through the detours ---- */
static const char *const entered_head =
    "shot_timing cover net=4021 owner=1 local=0 action=EnterCoverReady outcome=timed-out ms=2016 cover=Tall expected=HighRight aimReady=HighLeft";
static bool any_line_with(const char *text) {
    for (int i = 0; i < logs && i < LINES; ++i)
        if (strstr(lines[i].text, text)) return true;
    return false;
}
static animator_state_info entered_state(int32_t hash) {
    animator_state_info info;
    memset(&info, 0, sizeof(info));
    info.name = hash;
    return info;
}
static void enter_state(fobj *mob, int state) {
    memset(&ready_behaviour, 0, sizeof(ready_behaviour));
    AT(int, ready_behaviour, G_READY_STATE) = state;
    AT(void *, ready_behaviour, G_READY_MOB) = mob;
    state_enter_detour(&ready_behaviour, &animator_obj, entered_state(1), 0, NULL);
}
static void timed_out_step(void) {
    memset(&enter, 0, sizeof(enter));
    on(&enter, &pc);
    aim_ready(0);
    enter_activate_detour(&enter, NULL);
    (void)run_until_complete(enter_complete_detour, &enter, 16, 5000);
}
/* The animator enters HighLeft at once, where the step waits for HighRight. */
static void entering_step(void) {
    memset(&enter, 0, sizeof(enter));
    on(&enter, &pc);
    aim_ready(0);
    enter_activate_detour(&enter, NULL);
    enter_state(&pc, 3);
    (void)run_until_complete(enter_complete_detour, &enter, 16, 5000);
}
static fobj look_reader, look_buffer, look_bytes;
static void *look_args(uint32_t pos, size_t length, unsigned char blocked) {
    memset(&look_reader, 0, sizeof(look_reader));
    memset(&look_buffer, 0, sizeof(look_buffer));
    memset(&look_bytes, 0, sizeof(look_bytes));
    AT(void *, look_reader, G_READER_BUFFER) = &look_buffer;
    AT(void *, look_buffer, G_BUFFER_BYTES) = &look_bytes;
    AT(uint32_t, look_buffer, G_BUFFER_POS) = pos;
    AT(size_t, look_bytes, G_ARRAY_LENGTH) = length;
    look_bytes.raw[G_ARRAY_DATA + pos + 14] = blocked;
    return &look_reader;
}
static void fire_with(fobj *mob, fobj *result) { execute_detour(mob, result, true, false, -1, NULL); }
typedef enum {
    BREAK_LAYERS,
    BREAK_STATE,
    BREAK_TRANSITION,
    BREAK_PARAMS_CALL,
    BREAK_VISIBLE,
    BREAK_RENDERERS,
    BREAK_CULL,
    BREAK_NO_ANIMATOR,
    BREAK_NO_PARAMS,
    BREAK_NO_FX,
    BREAK_UNBOUND,
    BREAK_OFFSETS,
    BREAKS
} probe_break;
static void break_probe(probe_break b) {
    switch (b) {
    case BREAK_LAYERS: raising = (const MethodInfo *)&m_layers; break;
    case BREAK_STATE: raising = (const MethodInfo *)&m_state; break;
    case BREAK_TRANSITION: raising = (const MethodInfo *)&m_transition; break;
    case BREAK_PARAMS_CALL: raising = (const MethodInfo *)&m_bool; break;
    case BREAK_VISIBLE: raising = (const MethodInfo *)&m_visible; break;
    case BREAK_RENDERERS: raising = (const MethodInfo *)&m_renderers; break;
    case BREAK_CULL: raising = (const MethodInfo *)&m_cull; break;
    case BREAK_NO_ANIMATOR: AT(void *, anim, G_ANIM_ANIMATOR) = NULL; break;
    case BREAK_NO_PARAMS: AT(void *, anim, G_ANIM_PARAMS) = NULL; break;
    case BREAK_NO_FX: AT(void *, pc, G_MOB_FX) = NULL; break;
    case BREAK_UNBOUND:
        unbound = "GetCurrentAnimatorStateInfo";
        wl3_shot_probe_bind();
        break;
    case BREAK_OFFSETS:
        offsets_fail = true;
        wl3_shot_probe_bind();
        break;
    case BREAKS: break;
    }
}
static void test_probe_detours(void) {
    static const struct {
        probe_break b;
        const char *reads;
    } broken[] = {
        {BREAK_LAYERS, " frozen=? cull=AlwaysAnimate visible=2/2 layers=?->? param.coverReady=0->1 "},
        {BREAK_STATE, " frozen=? cull=AlwaysAnimate visible=2/2 layers=2->2 L0=?->? L1=?->? param.coverReady=0->1 "},
        {BREAK_TRANSITION, " frozen=? cull=AlwaysAnimate visible=2/2 layers=2->2 L0=?->? L1=?->? param.coverReady=0->1 "},
        {BREAK_PARAMS_CALL, " frozen=1 cull=AlwaysAnimate visible=2/2 layers=2->2 L0="},
        {BREAK_PARAMS_CALL, " param.coverReady=?->? param.coverBackReady=?->? param.highCover=?->? param.crouch=?->? param.combatCrouch=?->? "
                            "param.reload=?->? param.coverDirection=1.00->1.00 code.highCover=1->1 "},
        {BREAK_VISIBLE, " cull=AlwaysAnimate visible=? layers=2->2 "},
        {BREAK_RENDERERS, " cull=AlwaysAnimate visible=? layers=2->2 "},
        {BREAK_CULL, " frozen=1 cull=? visible=2/2 layers=2->2 "},
        {BREAK_NO_ANIMATOR, " frozen=? cull=? visible=2/2 layers=?->? param.coverReady=?->? param.coverBackReady=?->? param.highCover=?->? "
                            "param.crouch=?->? param.combatCrouch=?->? param.reload=?->? param.coverDirection=?->? code.highCover=1->1 "
                            "code.crouch=0->0 code.coverDirection=1.00->1.00 code.isCrouched=0->0"},
        {BREAK_NO_PARAMS, " frozen=1 cull=AlwaysAnimate visible=2/2 layers=2->2 L0=-1837405866@0.250->-1837405866@0.250 "
                          "L1=552418093@3.500->552418093@3.500 param.coverReady=?->? param.coverBackReady=?->? param.highCover=?->? "
                          "param.crouch=?->? param.combatCrouch=?->? param.reload=?->? param.coverDirection=?->? code.highCover=1->1 "},
        {BREAK_NO_FX, " frozen=1 cull=AlwaysAnimate visible=? layers=2->2 "},
        {BREAK_UNBOUND, " frozen=? cull=AlwaysAnimate visible=2/2 layers=2->2 L0=?->? L1=?->? param.coverReady=0->1 "},
        {BREAK_OFFSETS, " aimReadyStart=None readyEnters=? frozen=? cull=? visible=? layers=?->? param.coverReady=?->? param.coverBackReady=?->? "
                        "param.highCover=?->? param.crouch=?->? param.combatCrouch=?->? param.reload=?->? param.coverDirection=?->? "
                        "code.highCover=?->? code.crouch=?->? code.coverDirection=?->? code.isCrouched=?->?"},
    };
    fobj result;
    char want[1024], layers[512];
    use_models();
    scenario = "probe: a step that times out with its animator frozen: read before its Activate and at its timeout, frozen=1";
    reset_world();
    timed_out_step();
    CHECK(logs == 1 && !last_was_debug() && handles_open == 0);
    CHECK(same(last_line(), "shot_timing cover net=4021 owner=1 local=0 action=EnterCoverReady outcome=timed-out ms=2016 cover=Tall expected=HighRight "
                            "aimReady=None aimReadyStart=None readyEnters=0 frozen=1 cull=AlwaysAnimate visible=2/2 layers=2->2 "
                            "L0=-1837405866@0.250->-1837405866@0.250 L1=552418093@3.500->552418093@3.500 param.coverReady=0->1 "
                            "param.coverBackReady=0->0 param.highCover=1->1 param.crouch=0->0 param.combatCrouch=0->0 param.reload=0->0 "
                            "param.coverDirection=1.00->1.00 code.highCover=1->1 code.crouch=0->0 code.coverDirection=1.00->1.00 code.isCrouched=0->0"));
    scenario = "probe: a layer in transition at the step's start and end carries ~ at both";
    reset_world();
    layer_states[1].transition = true;
    timed_out_step();
    CHECK(strstr(last_line(), " L0=-1837405866@0.250->-1837405866@0.250 L1=552418093@3.500~->552418093@3.500~ param.") != NULL);
    scenario = "probe: the reload trigger set at the step's start and consumed by its end";
    reset_world();
    param(ID_RELOAD, true);
    memset(&enter, 0, sizeof(enter));
    on(&enter, &pc);
    aim_ready(0);
    enter_activate_detour(&enter, NULL);
    param(ID_RELOAD, false);
    (void)run_until_complete(enter_complete_detour, &enter, 16, 5000);
    CHECK(strstr(last_line(), " param.combatCrouch=0->0 param.reload=1->0 param.coverDirection=1.00->1.00 ") != NULL);
    scenario = "probe: a controller with more layers than WL3_SHOT_LAYERS: the first WL3_SHOT_LAYERS are read, and the fields after them hold";
    reset_world();
    layer_count = (int)WL3_SHOT_LAYERS + 2;
    for (int i = 2; i < layer_count; ++i) {
        layer_states[i].hash = 1000 + i;
        layer_states[i].time = (float)i;
    }
    timed_out_step();
    layers[0] = 0;
    for (unsigned i = 0; i < WL3_SHOT_LAYERS; ++i)
        snprintf(layers + strlen(layers), sizeof(layers) - strlen(layers), " L%u=%d@%.3f->%d@%.3f", i, (int)layer_states[i].hash, (double)layer_states[i].time,
                 (int)layer_states[i].hash, (double)layer_states[i].time);
    snprintf(want, sizeof(want), " frozen=1 cull=AlwaysAnimate visible=2/2 layers=%d->%d%s param.coverReady=0->1 param.coverBackReady=0->0 "
             "param.highCover=1->1 param.crouch=0->0 param.combatCrouch=0->0 param.reload=0->0 param.coverDirection=1.00->1.00 code.highCover=1->1 "
             "code.crouch=0->0 code.coverDirection=1.00->1.00 code.isCrouched=0->0", layer_count, layer_count, layers);
    CHECK(ends_with(last_line(), want));
    new_attack();
    attack_activate_detour(&attack, NULL);
    fire(&pc);
    layers[0] = 0;
    for (unsigned i = 0; i < WL3_SHOT_LAYERS; ++i)
        snprintf(layers + strlen(layers), sizeof(layers) - strlen(layers), " L%u=%d@%.3f", i, (int)layer_states[i].hash, (double)layer_states[i].time);
    snprintf(want, sizeof(want), " code.highCover=1 layers=%d%s param.combatCrouch=0 code.isCrouched=0", layer_count, layers);
    CHECK(ends_with(last_line(), want));
    reset_world();
    layer_count = (int)WL3_SHOT_LAYERS + 2;
    AT(void *, anim, G_ANIM_PARAMS) = NULL;
    timed_out_step();
    CHECK(strstr(last_line(), " param.coverReady=?->? param.coverBackReady=?->? param.highCover=?->? param.crouch=?->? param.combatCrouch=?->? "
                              "param.reload=?->? param.coverDirection=?->? code.highCover=1->1 code.crouch=0->0 ") != NULL);
    scenario = "probe: a null renderer slot is skipped; a renderer array longer than the probe reads reads visible=?";
    reset_world();
    renderer_count = 3;
    renderer_null = 1;
    renderer_visible[2] = true;
    timed_out_step();
    CHECK(strstr(last_line(), " cull=AlwaysAnimate visible=2/2 ") != NULL);
    reset_world();
    renderer_length = MAX_RENDERERS;
    timed_out_step();
    CHECK(strstr(last_line(), " cull=AlwaysAnimate visible=2/2 ") != NULL);
    reset_world();
    renderer_length = MAX_RENDERERS + 1;
    timed_out_step();
    CHECK(strstr(last_line(), " cull=AlwaysAnimate visible=? ") != NULL && handles_open == 0);
    scenario = "probe: a step's end is read only for a line that is written";
    {
        int start_calls;
        reset_world();
        memset(&enter, 0, sizeof(enter));
        on(&enter, &pc);
        aim_ready(0);
        probe_calls = 0;
        enter_activate_detour(&enter, NULL);
        start_calls = probe_calls;
        spend(&cover_rate, WL3_TURNLOG_TOTAL);
        aim_ready(2);
        probe_calls = 0;
        CHECK(start_calls > 0 && enter_complete_detour(&enter, NULL) && logs == 0 && probe_calls == 0);
        debug_on = 0;
        memset(&enter, 0, sizeof(enter));
        on(&enter, &pc);
        probe_calls = 0;
        enter_activate_detour(&enter, NULL);
        CHECK(AT(bool, enter, G_ENTER_COMPLETE) && logs == 0 && probe_calls == start_calls);
    }
    scenario = "probe: one renderer off-screen, the animator culling completely, the character crouched with the code's cover flags apart";
    reset_world();
    renderer_visible[1] = false;
    cull_mode = 2;
    AT(bool, pc, G_MOB_IS_CROUCHED) = true;
    param(ID_COMBAT_CROUCH, true);
    AT(bool, anim, G_ANIM_HIGH_COVER) = false;
    timed_out_step();
    CHECK(strstr(last_line(), " frozen=1 cull=CullCompletely visible=1/2 ") && strstr(last_line(), " param.combatCrouch=1->1 ") &&
          strstr(last_line(), " param.highCover=1->1 ") && strstr(last_line(), " code.highCover=0->0 ") && strstr(last_line(), " code.isCrouched=1->1"));
    scenario = "probe: the animator moves and enters the ready state: its aimready line, the step's entry and frozen=0 on its cover line";
    reset_world();
    on(&enter, &pc);
    aim_ready(0);
    enter_activate_detour(&enter, NULL);
    wait_ms(200);
    animate(0.2f);
    CHECK(!enter_complete_detour(&enter, NULL) && logs == 0);
    memset(&ready_behaviour, 0, sizeof(ready_behaviour));
    AT(int, ready_behaviour, G_READY_STATE) = 2;
    AT(void *, ready_behaviour, G_READY_MOB) = &pc;
    wait_ms(230);
    animate(0.23f);
    layer_states[0].hash = 905261;
    layer_states[0].time = 0.0f;
    state_enter_detour(&ready_behaviour, &animator_obj, entered_state(905261), 0, NULL);
    CHECK(logs == 1 && last_was_debug() &&
          same(last_line(), "shot_timing aimready net=4021 owner=1 local=0 state=HighRight layer=0 hash=905261 aimReady=None->HighRight stepMs=430"));
    CHECK(enter_complete_detour(&enter, NULL) && logs == 2 && !last_was_debug());
    CHECK(strstr(last_line(), " outcome=matched ms=430 cover=Tall expected=HighRight aimReady=HighRight aimReadyStart=None readyEnters=1 frozen=0 ") &&
          strstr(last_line(), " L0=-1837405866@0.250->905261@0.000 L1=552418093@3.500->552418093@3.930 "));
    scenario = "probe: a step matched at its start: read before and after its Activate (SetCoverReady's parameter), no frozen verdict";
    reset_world();
    on(&enter, &pc);
    aim_ready(2);
    enter_activate_detour(&enter, NULL);
    CHECK(logs == 1 && last_was_debug() && strstr(last_line(), " outcome=matched-at-start ms=0 ") &&
          strstr(last_line(), " aimReadyStart=HighRight readyEnters=0 frozen=? cull=AlwaysAnimate visible=2/2 ") &&
          strstr(last_line(), " param.coverReady=0->1 "));
    scenario = "probe: an ExitCoverReady step carries the same fields; the reload's ClearCoverReady shows as aimReadyStart against aimReady";
    reset_world();
    on(&exit_, &pc);
    aim_ready(3);
    exit_activate_detour(&exit_, NULL);
    CHECK(logs == 1 && strstr(last_line(), " action=ExitCoverReady outcome=matched-at-start ") && strstr(last_line(), " aimReady=None aimReadyStart=HighLeft "));

    scenario = "probe: with LogLevel above debug a step matched at its start writes nothing, and the attack's fire line still names it";
    reset_world();
    debug_on = 0;
    new_attack();
    attack_added(&pc, &attack, true);
    on(&enter, &pc);
    aim_ready(2);
    enter_activate_detour(&enter, NULL);
    CHECK(logs == 0);
    attack_activate_detour(&attack, NULL);
    wait_ms(700);
    fire(&pc);
    CHECK(logs == 1 && strstr(last_line(), " step=matched-at-start stepMs=0 facing=? aimParam=0.00 ") != NULL);
    scenario = "probe: a step whose start this peer didn't see still reaches its attack's fire line, untimed";
    reset_world();
    new_attack();
    attack_added(&pc, &attack, true);
    memset(&enter, 0, sizeof(enter));
    on(&enter, &pc);
    aim_ready(0);
    active = 0;
    enter_activate_detour(&enter, NULL);
    active = 1;
    (void)run_until_complete(enter_complete_detour, &enter, 16, 5000);
    CHECK(strstr(last_line(), " outcome=timed-out ms=? ") != NULL);
    attack_activate_detour(&attack, NULL);
    fire(&pc);
    CHECK(strstr(last_line(), " step=timed-out stepMs=? ") != NULL);
    scenario = "probe: the fire line: the timed-out step, Mob.AngleToTarget of the shot's aimPosition and the aim parameter";
    reset_world();
    memset(&result, 0, sizeof(result));
    AT(float, result, G_RESULT_AIM) = 12.5f;
    AT(float, result, G_RESULT_AIM + 4) = 27.1f;
    AT(float, result, G_RESULT_AIM + 8) = -3.0f;
    angle_answer = 171.3f;
    float_params[ID_AIM - 100] = -0.4f;
    new_attack();
    attack_added(&pc, &attack, true);
    timed_out_step();
    attack_activate_detour(&attack, NULL);
    wait_ms(500);
    fire_with(&pc, &result);
    CHECK(same(last_line(), "shot_timing fire net=4021 owner=1 local=0 shot=1 ms=500 addedMs=2516 framingWaitMs=0 framingSkipped=0 step=timed-out stepMs=2016 "
                            "facing=171.3 aimParam=-0.40 aimReady=None cover=Tall inCover=1 code.highCover=1 layers=2 L0=-1837405866@0.250 "
                            "L1=552418093@3.500 param.combatCrouch=0 code.isCrouched=0"));
    CHECK(angle_asked[0] == 12.5f && angle_asked[1] == 27.1f && angle_asked[2] == -3.0f && executes == 1);
    scenario = "probe: the next attack with no step of its own says step=none; a raising AngleToTarget or GetFloat reads ?";
    new_attack();
    attack_added(&pc, &attack, true);
    attack_activate_detour(&attack, NULL);
    raising = (const MethodInfo *)&m_angle;
    fire_with(&pc, &result);
    CHECK(strstr(last_line(), " step=none stepMs=? facing=? aimParam=-0.40") != NULL);
    raising = (const MethodInfo *)&m_float;
    wait_ms(300);
    fire_with(&pc, &result);
    CHECK(last_was_debug() && strstr(last_line(), " shot=2 ") && strstr(last_line(), " facing=171.3 aimParam=?") != NULL);
    scenario = "probe: a later shot's debug line with LogLevel above debug isn't formatted, so nothing is read for it";
    debug_on = 0;
    raising = NULL;
    angle_asked[0] = 0.0f;
    wait_ms(300);
    fire_with(&pc, &result);
    CHECK(angle_asked[0] == 0.0f && executes == 4);
    scenario = "probe: the fire line's pose is the character's at the fire event: in low cover the LowCover pose, out of cover none";
    reset_world();
    AT(int, pc, G_MOB_COVER) = 0;
    AT(bool, anim, G_ANIM_HIGH_COVER) = false;
    timed_out_step();
    aim_ready(1);
    animate(0.5f);
    new_attack();
    attack_activate_detour(&attack, NULL);
    fire(&pc);
    CHECK(ends_with(last_line(), " aimReady=LowCover cover=Short inCover=1 code.highCover=0 layers=2 L0=-1837405866@0.750 L1=552418093@4.000 "
                                 "param.combatCrouch=0 code.isCrouched=0"));
    AT(int, pc, G_MOB_COVER) = 4;
    AT(bool, pc, G_MOB_IN_COVER) = false;
    aim_ready(0);
    new_attack();
    attack_activate_detour(&attack, NULL);
    fire(&pc);
    CHECK(strstr(last_line(), " step=none stepMs=? ") && strstr(last_line(), " aimReady=None cover=None inCover=0 code.highCover=0 layers=2 "));
    fire(&other_pc);
    CHECK(ends_with(last_line(), " aimReady=? cover=Short inCover=0 code.highCover=? layers=? param.combatCrouch=? code.isCrouched=?"));
    scenario = "probe: a character with no MobAnimManager reads ? everywhere and still logs";
    reset_world();
    memset(&enter, 0, sizeof(enter));
    on(&enter, &other_pc);
    enter_activate_detour(&enter, NULL);
    (void)run_until_complete(enter_complete_detour, &enter, 16, 5000);
    CHECK(logs == 1 && strstr(last_line(), " aimReady=? aimReadyStart=? readyEnters=0 frozen=? cull=? visible=? layers=?->? ") != NULL);

    scenario = "probe: each read that fails reads ? while the rest are read and the line's existing fields stay as they were";
    for (size_t i = 0; i < WL3_COUNT(broken); ++i) {
        reset_world();
        break_probe(broken[i].b);
        entering_step();
        CHECK(logs >= 1 && same_cover(last_line(), entered_head));
        if (!strstr(last_line(), broken[i].reads)) printf("  case %zu wants: %s\n  written: %s\n", i, broken[i].reads, last_line());
        CHECK(strstr(last_line(), broken[i].reads) != NULL && handles_open == 0);
    }
    scenario = "probe: with the probe's offsets failed, the fire line's facing and pose, the look line's state and bytes, and the ready state read ?";
    reset_world();
    break_probe(BREAK_OFFSETS);
    memset(&result, 0, sizeof(result));
    angle_answer = 171.3f;
    new_attack();
    attack_activate_detour(&attack, NULL);
    fire_with(&pc, &result);
    CHECK(ends_with(last_line(), " step=none stepMs=? facing=? aimParam=? aimReady=None cover=Tall inCover=? code.highCover=? layers=? "
                                 "param.combatCrouch=? code.isCrouched=?"));
    AT(int, pc, G_MOB_ACTION_STATE) = 3;
    look_arrived(&pc, 4021, 24, look_args(5, 40, 1));
    CHECK(same(last_line(), "shot_timing look net=4021 owner=1 local=0 count=24 state=? blocked=? ignored=? aimReady=None"));
    logs = 0;
    enter_state(&pc, 2);
    CHECK(logs == 0 && wl3_shot_probe_ready_state(&ready_behaviour) == -1 && !wl3_shot_probe_ready_mob(&ready_behaviour));
}
static void test_aimready(void) {
    use_models();
    scenario = "aimready: with no step open stepMs=none; a behaviour that hasn't found its mob yet reads the earlier state ?";
    reset_world();
    memset(&ready_behaviour, 0, sizeof(ready_behaviour));
    AT(int, ready_behaviour, G_READY_STATE) = 1;
    ready_resolves_to = &pc;
    state_enter_detour(&ready_behaviour, &animator_obj, entered_state(-55), 2, NULL);
    CHECK(AT(int, anim, G_AIM_READY) == 1 && logs == 1 && last_was_debug() &&
          same(last_line(), "shot_timing aimready net=4021 owner=1 local=0 state=LowCover layer=2 hash=-55 aimReady=?->LowCover stepMs=none"));
    scenario = "aimready: an NPC's, one whose behaviour finds no mob, one with the feature inactive: no line, and the game's method runs";
    reset_world();
    memset(&ready_behaviour, 0, sizeof(ready_behaviour));
    AT(int, ready_behaviour, G_READY_STATE) = 2;
    ready_resolves_to = &npc;
    state_enter_detour(&ready_behaviour, &animator_obj, entered_state(1), 0, NULL);
    ready_resolves_to = NULL;
    AT(void *, ready_behaviour, G_READY_MOB) = NULL;
    state_enter_detour(&ready_behaviour, &animator_obj, entered_state(1), 0, NULL);
    active = 0;
    AT(void *, ready_behaviour, G_READY_MOB) = &pc;
    state_enter_detour(&ready_behaviour, &animator_obj, entered_state(1), 0, NULL);
    CHECK(logs == 0 && AT(int, anim, G_AIM_READY) == 2);
    scenario = "aimready: with LogLevel above debug no line, but the open step still counts the entry";
    reset_world();
    on(&enter, &pc);
    aim_ready(0);
    enter_activate_detour(&enter, NULL);
    debug_on = 0;
    AT(void *, ready_behaviour, G_READY_MOB) = &pc;
    AT(int, ready_behaviour, G_READY_STATE) = 3;
    state_enter_detour(&ready_behaviour, &animator_obj, entered_state(1), 0, NULL);
    state_enter_detour(&ready_behaviour, &animator_obj, entered_state(1), 0, NULL);
    CHECK(logs == 0);
    (void)run_until_complete(enter_complete_detour, &enter, 16, 5000);
    CHECK(logs == 1 && strstr(last_line(), " outcome=timed-out ") && strstr(last_line(), " aimReady=HighLeft aimReadyStart=None readyEnters=2 "));
    scenario = "aimready: the state is the behaviour's, which a character with no MobAnimManager doesn't take";
    reset_world();
    enter_state(&other_pc, 2);
    CHECK(same(last_line(), "shot_timing aimready net=4020 owner=232 local=0 state=HighRight layer=0 hash=1 aimReady=?->? stepMs=none"));
    scenario = "aimready: past the burst the lines drop, and the next line after a refill says how many";
    reset_world();
    spend_limit(&ready_limit, 0, 0);
    enter_state(&pc, 3);
    enter_state(&pc, 3);
    CHECK(logs == 0);
    wait_ms(WL3_SHOT_AIMREADY_REFILL_MS);
    enter_state(&pc, 3);
    CHECK(logs == 1 && ends_with(last_line(), " stepMs=none dropped=2"));
    scenario = "aimready: the last line before the limit says so, and none follow";
    spend_limit(&ready_limit, 1, WL3_SHOT_AIMREADY_TOTAL - 1);
    enter_state(&pc, 3);
    CHECK(logs == 3 && same(lines[1].text, "shot_timing: the aimready lines reach their limit after this one") &&
          strstr(last_line(), "shot_timing aimready ") != NULL);
    wait_ms(WL3_SHOT_AIMREADY_REFILL_MS);
    enter_state(&pc, 3);
    CHECK(logs == 3);
    scenario = "aimready: with LogLevel above debug the limit isn't touched";
    reset_world();
    debug_on = 0;
    enter_state(&pc, 3);
    CHECK(logs == 0 && !ready_limit.primed && !ready_limit.written && !ready_limit.suppressed);
}
static void test_step_closing(void) {
    char text[32];
    fobj dropped_step;
    use_models();
    scenario = "a step a Clear dropped stops counting entries when the character's attack starts";
    reset_world();
    memset(&enter, 0, sizeof(enter));
    on(&enter, &pc);
    aim_ready(0);
    enter_activate_detour(&enter, NULL);
    wait_ms(300);
    enter_state(&pc, 3);
    CHECK(ends_with(last_line(), " aimReady=None->HighLeft stepMs=300"));
    new_attack();
    attack_activate_detour(&attack, NULL);
    enter_state(&pc, 3);
    CHECK(ends_with(last_line(), " aimReady=HighLeft->HighLeft stepMs=none"));
    scenario = "a dropped step gives way to the character's next step, which counts the entries from its own start";
    reset_world();
    memset(&dropped_step, 0, sizeof(dropped_step));
    on(&dropped_step, &pc);
    aim_ready(0);
    enter_activate_detour(&dropped_step, NULL);
    wait_ms(700);
    memset(&enter, 0, sizeof(enter));
    on(&enter, &pc);
    enter_activate_detour(&enter, NULL);
    wait_ms(200);
    enter_state(&pc, 2);
    CHECK(ends_with(last_line(), " aimReady=None->HighRight stepMs=200"));
    CHECK(enter_complete_detour(&enter, NULL) && strstr(last_line(), " outcome=matched ms=200 ") && strstr(last_line(), " readyEnters=1 "));
    scenario = "a dropped step stops counting when the character's next step matches at its start";
    reset_world();
    memset(&dropped_step, 0, sizeof(dropped_step));
    on(&dropped_step, &pc);
    aim_ready(0);
    enter_activate_detour(&dropped_step, NULL);
    wait_ms(1350);
    memset(&enter, 0, sizeof(enter));
    on(&enter, &pc);
    aim_ready(2);
    enter_activate_detour(&enter, NULL);
    CHECK(logs == 1 && strstr(last_line(), " outcome=matched-at-start ") != NULL);
    wait_ms(200);
    enter_state(&pc, 2);
    CHECK(ends_with(last_line(), " aimReady=HighRight->HighRight stepMs=none"));
    scenario = "an attack added while the character's step is open leaves the step counting";
    reset_world();
    memset(&enter, 0, sizeof(enter));
    on(&enter, &pc);
    aim_ready(0);
    enter_activate_detour(&enter, NULL);
    new_attack();
    attack_added(&pc, &attack, true);
    wait_ms(100);
    enter_state(&pc, 2);
    CHECK(ends_with(last_line(), " stepMs=100"));
    scenario = "a step left open with nothing after it stops counting WL3_SHOT_STEP_OPEN_MS after it began";
    reset_world();
    memset(&enter, 0, sizeof(enter));
    on(&enter, &pc);
    aim_ready(0);
    enter_activate_detour(&enter, NULL);
    wait_ms(WL3_SHOT_STEP_OPEN_MS);
    enter_state(&pc, 3);
    snprintf(text, sizeof(text), " stepMs=%u", WL3_SHOT_STEP_OPEN_MS);
    CHECK(ends_with(last_line(), text));
    wait_ms(1);
    enter_state(&pc, 3);
    CHECK(ends_with(last_line(), " stepMs=none"));
}
static void test_look(void) {
    scenario = "look: post registers the observer; a blocked look-at reaching a copy that is DoingAction is ignored there";
    reset_world();
    look_observer = NULL;
    CHECK(post() && look_observer == look_arrived);
    AT(int, pc, G_MOB_ACTION_STATE) = 3;
    aim_ready(2);
    logs = 0;
    look_observer(&pc, 4021, 24, look_args(5, 40, 1));
    CHECK(logs == 1 && last_was_debug() &&
          same(last_line(), "shot_timing look net=4021 owner=1 local=0 count=24 state=DoingAction blocked=1 ignored=1 aimReady=HighRight"));
    scenario = "look: the same look-at on a copy that is Thinking runs; an unblocked one runs whatever the state";
    AT(int, pc, G_MOB_ACTION_STATE) = 2;
    look_observer(&pc, 4021, 25, look_args(5, 40, 1));
    CHECK(same(last_line(), "shot_timing look net=4021 owner=1 local=0 count=25 state=Thinking blocked=1 ignored=0 aimReady=HighRight"));
    AT(int, pc, G_MOB_ACTION_STATE) = 3;
    look_observer(&pc, 4021, 26, look_args(5, 40, 0));
    CHECK(strstr(last_line(), " count=26 state=DoingAction blocked=0 ignored=0 ") != NULL);
    scenario = "look: arguments that end early, or no reader, read blocked=? (ignored ? while DoingAction)";
    look_observer(&pc, 4021, 27, look_args(5, 19, 1));
    CHECK(strstr(last_line(), " count=27 state=DoingAction blocked=? ignored=? ") != NULL);
    look_observer(&pc, 4021, 28, NULL);
    CHECK(strstr(last_line(), " count=28 state=DoingAction blocked=? ignored=? ") != NULL);
    look_observer(&pc, 4021, 29, look_args(50, 40, 0));
    CHECK(strstr(last_line(), " count=29 state=DoingAction blocked=? ") != NULL);
    scenario = "look: an NPC's, with LogLevel above debug, with the feature inactive, or past the limit: no line";
    logs = 0;
    look_observer(&npc, 4000, 1, look_args(5, 40, 1));
    debug_on = 0;
    look_observer(&pc, 4021, 30, &look_reader);
    debug_on = 1;
    active = 0;
    look_observer(&pc, 4021, 31, &look_reader);
    active = 1;
    spend_limit(&look_limit, WL3_SHOT_LOOK_BURST, WL3_SHOT_LOOK_TOTAL);
    look_observer(&pc, 4021, 32, &look_reader);
    CHECK(logs == 0);
    scenario = "look: past the burst the lines drop, and the next line after a refill says how many";
    reset_world();
    spend_limit(&look_limit, 0, 0);
    for (int i = 0; i < 3; ++i) look_arrived(&pc, 4021, 40, look_args(5, 40, 1));
    CHECK(logs == 0);
    wait_ms(WL3_SHOT_LOOK_REFILL_MS);
    look_arrived(&pc, 4021, 41, &look_reader);
    CHECK(logs == 1 && strstr(last_line(), " count=41 ") && ends_with(last_line(), " dropped=3"));
    scenario = "look: the last line before the limit says so";
    spend_limit(&look_limit, 1, WL3_SHOT_LOOK_TOTAL - 1);
    look_arrived(&pc, 4021, 42, &look_reader);
    CHECK(logs == 3 && same(lines[1].text, "shot_timing: the look lines reach their limit after this one") && strstr(last_line(), " count=42 "));
    scenario = "look: with LogLevel above debug the limit isn't touched";
    reset_world();
    debug_on = 0;
    look_arrived(&pc, 4021, 43, look_args(5, 40, 1));
    CHECK(logs == 0 && !look_limit.primed && !look_limit.suppressed);
}
static void test_probe_post(void) {
    char aimready[200], looks[200];
    snprintf(aimready, sizeof(aimready), " aimready lines at debug (a %u-line burst, one line per %u ms after it, at most %u)", WL3_SHOT_AIMREADY_BURST,
             WL3_SHOT_AIMREADY_REFILL_MS, WL3_SHOT_AIMREADY_TOTAL);
    snprintf(looks, sizeof(looks),
             "shot_timing probe: look lines at debug while combat_move_sync runs, through its look-at observer (a %u-line burst, one line per %u ms "
             "after it, at most %u)",
             WL3_SHOT_LOOK_BURST, WL3_SHOT_LOOK_REFILL_MS, WL3_SHOT_LOOK_TOTAL);
    scenario = "probe post_init: everything bound: no failure line, and the probe lines name the aimready and look lines with their limits";
    reset_world();
    CHECK(post() && !any_line_with("some reads didn't bind") && any_line_with(aimready) && any_line_with(looks) &&
          strstr(last_line(), "shot_timing ready:") != NULL);
    scenario = "probe post_init: an unbound method or failed offsets are named, and the feature still runs its lines";
    reset_world();
    unbound = "IsInTransition";
    CHECK(post() && any_line_with("some reads didn't bind") && any_line_with("IsInTransition=0") && any_line_with("GetBool=1") &&
          strstr(last_line(), "shot_timing ready:") != NULL);
    reset_world();
    offsets_fail = true;
    CHECK(post() && any_line_with("(fields=0 "));
    scenario = "probe post_init: combat_move_sync's look-at observer held by another feature leaves only the look lines out";
    reset_world();
    look_refuses = true;
    look_observer = NULL;
    CHECK(post() && look_observer == NULL && any_line_with("shot_timing probe: no look lines: combat_move_sync's look-at observer is another feature's") &&
          !any_line_with("look lines at debug") && any_line_with(aimready) && strstr(last_line(), "shot_timing ready:") != NULL);
}

static void test_limits(void) {
    static const wl3_shot_budget b = {3, 100, 5}, wide = {3, 100, 1000};
    wl3_shot_limiter l;
    unsigned dropped = 99;
    scenario = "limit: a full burst first, then one line per refill, each written line told the drops before it";
    memset(&l, 0, sizeof(l));
    for (int i = 0; i < 3; ++i) CHECK(wl3_shot_limit_take(&l, &b, 1000, &dropped) == WL3_LOG_CAP_WRITE && dropped == 0);
    CHECK(wl3_shot_limit_take(&l, &b, 1099, &dropped) == WL3_LOG_CAP_DROP && wl3_shot_limit_take(&l, &b, 1099, &dropped) == WL3_LOG_CAP_DROP);
    CHECK(wl3_shot_limit_take(&l, &b, 1100, &dropped) == WL3_LOG_CAP_WRITE && dropped == 2);
    CHECK(wl3_shot_limit_take(&l, &b, 1100, &dropped) == WL3_LOG_CAP_DROP);
    scenario = "limit: the line that reaches the total says so, and none follow however long the wait";
    CHECK(wl3_shot_limit_take(&l, &b, 1300, &dropped) == WL3_LOG_CAP_WRITE_LAST && dropped == 1);
    CHECK(wl3_shot_limit_take(&l, &b, 100000, &dropped) == WL3_LOG_CAP_DROP);
    scenario = "limit: a long wait refills to the burst, no further; a clock that steps back refills from there";
    memset(&l, 0, sizeof(l));
    for (int i = 0; i < 3; ++i) (void)wl3_shot_limit_take(&l, &wide, 0, &dropped);
    for (int i = 0; i < 3; ++i) CHECK(wl3_shot_limit_take(&l, &wide, 100000, &dropped) == WL3_LOG_CAP_WRITE);
    CHECK(wl3_shot_limit_take(&l, &wide, 100000, &dropped) == WL3_LOG_CAP_DROP);
    CHECK(wl3_shot_limit_take(&l, &wide, 50000, &dropped) == WL3_LOG_CAP_DROP);
    CHECK(wl3_shot_limit_take(&l, &wide, 50100, &dropped) == WL3_LOG_CAP_WRITE && dropped == 2);
    scenario = "limit: a refill keeps the time past its last whole refill";
    memset(&l, 0, sizeof(l));
    for (int i = 0; i < 3; ++i) (void)wl3_shot_limit_take(&l, &wide, 0, &dropped);
    CHECK(wl3_shot_limit_take(&l, &wide, 150, &dropped) == WL3_LOG_CAP_WRITE);
    CHECK(wl3_shot_limit_take(&l, &wide, 220, &dropped) == WL3_LOG_CAP_WRITE);
    CHECK(wl3_shot_limit_take(&l, &wide, 299, &dropped) == WL3_LOG_CAP_DROP && wl3_shot_limit_take(&l, &wide, 300, &dropped) == WL3_LOG_CAP_WRITE);
}

/* ---- the crouch probe ---- */
static bool caller_is(wl3_shot_crouch_target target, uint32_t ret_rva, const char *name) {
    const char *caller = wl3_shot_crouch_caller(target, ret_rva);
    return caller && !strcmp(caller, name);
}
static void test_crouch_rules(void) {
    wl3_shot_anim a;
    scenario = "crouch callers: each target's rows by their return address, System.Action.Invoke's four calls as delegate, any other none";
    CHECK(caller_is(WL3_SHOT_AT_SET_CROUCHED, 0xEB32A6u, "AIAction_Crouch.Activate") && caller_is(WL3_SHOT_AT_SET_UNCROUCHED, 0x810D36u, "Mob.AdjustToCover") &&
          caller_is(WL3_SHOT_AT_CROUCH, 0x82FD2Fu, "Mob.SetCrouched") && caller_is(WL3_SHOT_AT_UNCROUCH, 0x8312F1u, "Mob.SetUncrouched") &&
          caller_is(WL3_SHOT_AT_CONTROLLER, 0xABE535u, "MobAnimManager.SetAnimationController(weapon)+0xA0"));
    CHECK(!wl3_shot_crouch_caller(WL3_SHOT_AT_UNCROUCH, 0x82FD2Fu) && !wl3_shot_crouch_caller(WL3_SHOT_AT_CROUCH, 0x82FD2Au) &&
          !wl3_shot_crouch_caller(WL3_SHOT_AT_CROUCH, 0x1234567u));
    for (unsigned i = 0; i < WL3_ACTION_INVOKE_CALLS; ++i)
        CHECK(caller_is(WL3_SHOT_AT_CROUCH, wl3_action_invoke_returns[i], "delegate") && caller_is(WL3_SHOT_AT_UNCROUCH, wl3_action_invoke_returns[i], "delegate"));
    CHECK(!strcmp(wl3_shot_crouch_target_name(WL3_SHOT_AT_SET_CROUCHED), "SetCrouched") && !strcmp(wl3_shot_crouch_target_name(WL3_SHOT_AT_UNCROUCH), "Uncrouch") &&
          !strcmp(wl3_shot_crouch_target_name(WL3_SHOT_AT_CONTROLLER), "SetAnimationController") &&
          !strcmp(wl3_shot_crouch_target_name(WL3_SHOT_CROUCH_TARGETS), "?"));
    scenario = "crouch callers: AdjustToCover's call is known by its return address alone";
    CHECK(wl3_shot_from_adjust_to_cover(0x810D36u) && !wl3_shot_from_adjust_to_cover(0x810D31u) && !wl3_shot_from_adjust_to_cover(0xEACE05u));
    scenario = "crouch rules: an early return is isCrouched already at the call's value";
    CHECK(wl3_shot_set_early(WL3_SHOT_AT_SET_CROUCHED, 1) == 1 && wl3_shot_set_early(WL3_SHOT_AT_SET_CROUCHED, 0) == 0 &&
          wl3_shot_set_early(WL3_SHOT_AT_SET_UNCROUCHED, 0) == 1 && wl3_shot_set_early(WL3_SHOT_AT_SET_UNCROUCHED, 1) == 0 &&
          wl3_shot_set_early(WL3_SHOT_AT_SET_CROUCHED, -1) == -1);
    scenario = "crouch rules: a write disagrees when Crouch finds isCrouched 0 or Uncrouch finds it 1; unread never";
    CHECK(wl3_shot_bool_disagrees(WL3_SHOT_AT_CROUCH, 0) && !wl3_shot_bool_disagrees(WL3_SHOT_AT_CROUCH, 1) &&
          wl3_shot_bool_disagrees(WL3_SHOT_AT_UNCROUCH, 1) && !wl3_shot_bool_disagrees(WL3_SHOT_AT_UNCROUCH, 0) &&
          !wl3_shot_bool_disagrees(WL3_SHOT_AT_CROUCH, -1) && !wl3_shot_bool_disagrees(WL3_SHOT_AT_UNCROUCH, -1));
    scenario = "crouch rules: a write didn't take when the bool after it isn't the one written; unread never";
    CHECK(!wl3_shot_bool_missed(WL3_SHOT_AT_CROUCH, 1) && wl3_shot_bool_missed(WL3_SHOT_AT_CROUCH, 0) && wl3_shot_bool_missed(WL3_SHOT_AT_UNCROUCH, 1) &&
          !wl3_shot_bool_missed(WL3_SHOT_AT_UNCROUCH, 0) && !wl3_shot_bool_missed(WL3_SHOT_AT_CROUCH, -1) && !wl3_shot_bool_missed(WL3_SHOT_AT_UNCROUCH, -1));
    scenario = "crouch rules: the mismatch is combatCrouch 1 with isCrouched 0, both read";
    wl3_shot_anim_unread(&a);
    CHECK(!wl3_shot_crouch_mismatch(&a) && !wl3_shot_crouch_mismatch(NULL));
    a.param[WL3_SHOT_PARAM_COMBAT_CROUCH] = 1;
    CHECK(!wl3_shot_crouch_mismatch(&a));
    a.code_is_crouched = 0;
    CHECK(wl3_shot_crouch_mismatch(&a));
    a.code_is_crouched = 1;
    CHECK(!wl3_shot_crouch_mismatch(&a));
    a.param[WL3_SHOT_PARAM_COMBAT_CROUCH] = 0;
    a.code_is_crouched = 0;
    CHECK(!wl3_shot_crouch_mismatch(&a));
    a.param[WL3_SHOT_PARAM_COMBAT_CROUCH] = -1;
    CHECK(!wl3_shot_crouch_mismatch(&a));
}
static wl3_shot_crouch_take wrote(wl3_shot_crouch_mobs *t, wl3_shot_crouch_target write, uint32_t ret_rva, uint64_t now_ms) {
    return wl3_shot_crouch_wrote(t, 0x1000, 4021, write, ret_rva, now_ms);
}
static void test_crouch_table(void) {
    wl3_shot_crouch_mobs t;
    wl3_shot_crouch_take k;
    const wl3_shot_crouch_mob *m;
    memset(&t, 0, sizeof(t));
    scenario = "crouch table: a deferred Crouch takes the schedule, SetCrouched's Crouch and an Uncrouch from any caller don't";
    wl3_shot_crouch_scheduled(&t, 0x1000, 4021, 5000);
    CHECK(!wrote(&t, WL3_SHOT_AT_CROUCH, 0x82FD2Fu, 5005).took && !wrote(&t, WL3_SHOT_AT_UNCROUCH, 0x8312F1u, 5006).took &&
          !wrote(&t, WL3_SHOT_AT_UNCROUCH, 0x8E522Au, 5007).took && !wrote(&t, WL3_SHOT_AT_UNCROUCH, 0x1234567u, 5008).took);
    k = wrote(&t, WL3_SHOT_AT_CROUCH, 0x8E522Au, 5012);
    CHECK(k.took && k.ago_ms == 12 && !k.by_known);
    CHECK(!wrote(&t, WL3_SHOT_AT_CROUCH, 0x8E522Au, 5020).took);
    scenario = "crouch table: once its controller call has ended, a schedule names that call's caller and whether it uncrouched inside";
    wl3_shot_crouch_scheduled(&t, 0x1000, 4021, 5100);
    wl3_shot_crouch_controller_ended(&t, 0x1000, 4021, 0xABD104u, true);
    k = wrote(&t, WL3_SHOT_AT_CROUCH, 0x1234567u, 5103);
    CHECK(k.took && k.ago_ms == 3 && k.by_known && k.by_rva == 0xABD104u && k.uncrouched_inside);
    wl3_shot_crouch_scheduled(&t, 0x1000, 4021, 5150);
    wl3_shot_crouch_controller_ended(&t, 0x1000, 4021, 0xAC00ADu, false);
    k = wrote(&t, WL3_SHOT_AT_CROUCH, 0x8E522Au, 5151);
    CHECK(k.took && k.by_known && k.by_rva == 0xAC00ADu && !k.uncrouched_inside);
    scenario = "crouch table: a new schedule forgets the last controller call's";
    wl3_shot_crouch_scheduled(&t, 0x1000, 4021, 5300);
    wl3_shot_crouch_controller_ended(&t, 0x1000, 4021, 0xABD104u, true);
    wl3_shot_crouch_scheduled(&t, 0x1000, 4021, 5302);
    k = wrote(&t, WL3_SHOT_AT_CROUCH, 0x8E522Au, 5303);
    CHECK(k.took && k.ago_ms == 1 && !k.by_known && wrote(&t, WL3_SHOT_AT_CROUCH, 0x8E522Au, 5304).took);
    scenario = "crouch table: two schedules, two deferred runs, each aged from the latest";
    wl3_shot_crouch_scheduled(&t, 0x1000, 4021, 6000);
    wl3_shot_crouch_scheduled(&t, 0x1000, 4021, 6004);
    CHECK(wrote(&t, WL3_SHOT_AT_CROUCH, 0x8E52ACu, 6010).ago_ms == 6 && wrote(&t, WL3_SHOT_AT_CROUCH, 0x8E52ACu, 6011).ago_ms == 7 &&
          !wrote(&t, WL3_SHOT_AT_CROUCH, 0x8E52ACu, 6012).took);
    scenario = "crouch table: a schedule WL3_SHOT_DEFERRED_STALE_MS old is still taken, one older is dropped, and a later one counts alone";
    wl3_shot_crouch_scheduled(&t, 0x1000, 4021, 7000);
    k = wrote(&t, WL3_SHOT_AT_CROUCH, 0x8E522Au, 7000 + WL3_SHOT_DEFERRED_STALE_MS);
    CHECK(k.took && k.ago_ms == WL3_SHOT_DEFERRED_STALE_MS);
    wl3_shot_crouch_scheduled(&t, 0x1000, 4021, 10000);
    CHECK(!wrote(&t, WL3_SHOT_AT_CROUCH, 0x8E522Au, 10001 + WL3_SHOT_DEFERRED_STALE_MS).took);
    wl3_shot_crouch_scheduled(&t, 0x1000, 4021, 20000);
    wl3_shot_crouch_scheduled(&t, 0x1000, 4021, 20000 + WL3_SHOT_DEFERRED_STALE_MS + 1);
    k = wrote(&t, WL3_SHOT_AT_CROUCH, 0x8E522Au, 20002 + WL3_SHOT_DEFERRED_STALE_MS);
    CHECK(k.took && k.ago_ms == 1 && !wrote(&t, WL3_SHOT_AT_CROUCH, 0x8E522Au, 20003 + WL3_SHOT_DEFERRED_STALE_MS).took);
    scenario = "crouch table: the record keeps the last write, its caller, its time and what it took, and the last uncrouch";
    wl3_shot_crouch_scheduled(&t, 0x1000, 4021, 29990);
    wl3_shot_crouch_controller_ended(&t, 0x1000, 4021, 0xABD104u, true);
    (void)wrote(&t, WL3_SHOT_AT_CROUCH, 0x8E522Au, 30000);
    m = wl3_shot_crouch_mob_of(&t, 0x1000, 4021);
    CHECK(m && m->wrote && m->write == WL3_SHOT_AT_CROUCH && m->writer_rva == 0x8E522Au && m->wrote_ms == 30000 && m->write_took.took &&
          m->write_took.ago_ms == 10 && m->write_took.by_rva == 0xABD104u && m->write_took.uncrouched_inside && !m->uncrouched);
    wl3_shot_crouch_uncrouched(&t, 0x1000, 4021, 0x810D36u, 30100);
    CHECK(m->uncrouched && m->uncroucher_rva == 0x810D36u && m->uncrouched_ms == 30100 && m->write == WL3_SHOT_AT_CROUCH);
    (void)wrote(&t, WL3_SHOT_AT_UNCROUCH, 0x8312F1u, 30200);
    CHECK(m->write == WL3_SHOT_AT_UNCROUCH && !m->write_took.took && m->uncroucher_rva == 0x810D36u);
    scenario = "crouch table: the same mob under a new net id is a new character; no mob, no record";
    wl3_shot_crouch_scheduled(&t, 0x1000, 4022, 31000);
    CHECK(!wl3_shot_crouch_mob_of(&t, 0x1000, 4021) && (m = wl3_shot_crouch_mob_of(&t, 0x1000, 4022)) != NULL && !m->wrote && !m->uncrouched &&
          m->pending == 1);
    wl3_shot_crouch_scheduled(&t, 0, 4021, 31000);
    wl3_shot_crouch_controller_ended(&t, 0, 4021, 0xABD104u, true);
    wl3_shot_crouch_uncrouched(&t, 0, 4021, 0x810D36u, 31000);
    CHECK(!wl3_shot_crouch_wrote(&t, 0, 4021, WL3_SHOT_AT_CROUCH, 0x8E522Au, 31001).took && !wl3_shot_crouch_mob_of(&t, 0, 4021));
    scenario = "crouch table: past its size the oldest character gives way";
    memset(&t, 0, sizeof(t));
    for (uintptr_t i = 1; i <= WL3_SHOT_CROUCH_MOBS; ++i) wl3_shot_crouch_scheduled(&t, 0x1000 * i, 5000 + (uint32_t)i, 100);
    CHECK(wl3_shot_crouch_mob_of(&t, 0x1000, 5001) != NULL);
    wl3_shot_crouch_scheduled(&t, 0x99000, 6000, 100);
    CHECK(!wl3_shot_crouch_mob_of(&t, 0x1000, 5001) && wl3_shot_crouch_mob_of(&t, 0x2000, 5002) && wl3_shot_crouch_mob_of(&t, 0x99000, 6000));
}
static void test_crouch_lines(void) {
    char text[1024];
    wl3_shot_crouch_line c = {4021, 1, 0, WL3_SHOT_AT_SET_UNCROUCHED, 0xEACE05u, 1, {1, 0}, {1, 0}, {0, 0}, {0x810A50u, 0x810FE0u, 0x93F2A0u}, 3, 0};
    wl3_shot_bool_line b;
    wl3_shot_controller_line k;
    wl3_shot_crouch_rpc_line r;
    wl3_shot_mismatch_line x;
    wl3_shot_crouch_mob last;
    wl3_shot_anim a;
    scenario = "crouch lines: SetCrouched and SetUncrouched, the latter with its caller chain";
    wl3_shot_format_crouch(text, sizeof(text), &c);
    CHECK(same(text, "shot_timing crouch net=4021 owner=1 local=0 call=SetUncrouched caller=AIAction_Attack.Activate inCombat=1 early=0 isCrouched=1->0 "
                     "param.combatCrouch=1->0 param.crouch=0->0 chain=0x810A50<0x810FE0<0x93F2A0"));
    c.chain_count = 0;
    wl3_shot_format_crouch(text, sizeof(text), &c);
    CHECK(ends_with(text, " param.crouch=0->0 chain=?"));
    c.call = WL3_SHOT_AT_SET_CROUCHED;
    c.caller_rva = 0x1234567u;
    c.local = 232;
    c.in_combat = -1;
    c.is_crouched.before = c.is_crouched.after = -1;
    c.combat_crouch.before = c.combat_crouch.after = c.crouch.before = c.crouch.after = -1;
    c.chain_count = 3;
    c.dropped = 3;
    wl3_shot_format_crouch(text, sizeof(text), &c);
    CHECK(same(text, "shot_timing crouch net=4021 owner=1 local=232 call=SetCrouched caller=0x1234567 inCombat=? early=? isCrouched=?->? "
                     "param.combatCrouch=?->? param.crouch=?->? dropped=3"));
    scenario = "crouch lines: Crouch and Uncrouch, with the schedule a deferred Crouch took, its controller call and the last uncrouch";
    memset(&last, 0, sizeof(last));
    last.uncrouched = true;
    last.uncroucher_rva = 0x810D36u;
    last.uncrouched_ms = 9488;
    memset(&b, 0, sizeof(b));
    b.net = 4021;
    b.owner = 1;
    b.call = WL3_SHOT_AT_CROUCH;
    b.caller_rva = 0x8E52EFu;
    b.take.took = b.take.by_known = b.take.uncrouched_inside = true;
    b.take.ago_ms = 12;
    b.take.by_rva = 0xABD104u;
    b.last = &last;
    b.now_ms = 9500;
    b.in_combat = 1;
    b.is_crouched = 0;
    b.combat_crouch.before = 0;
    b.combat_crouch.after = 1;
    b.crouch.before = b.crouch.after = 1;
    wl3_shot_format_bool(text, sizeof(text), &b);
    CHECK(same(text, "shot_timing crouchbool net=4021 owner=1 local=0 call=Crouch caller=delegate scheduledMs=12 "
                     "scheduledBy=MobAnimManager.OnLoadAnimatorController uncrouchedInside=1 lastUncrouch=Mob.AdjustToCover lastUncrouchMs=12 inCombat=1 "
                     "isCrouched=0 param.combatCrouch=0->1 param.crouch=1->1 skipped=0"));
    b.take.by_known = false;
    last.uncroucher_rva = 0x777u;
    last.uncrouched_ms = 9600;
    wl3_shot_format_bool(text, sizeof(text), &b);
    CHECK(strstr(text, " scheduledMs=12 scheduledBy=? uncrouchedInside=? lastUncrouch=0x777 lastUncrouchMs=? inCombat=1 ") != NULL);
    b.call = WL3_SHOT_AT_UNCROUCH;
    b.caller_rva = 0x8312F1u;
    b.take.took = false;
    b.last = NULL;
    b.is_crouched = -1;
    b.combat_crouch.after = -1;
    b.dropped = 1;
    wl3_shot_format_bool(text, sizeof(text), &b);
    CHECK(same(text, "shot_timing crouchbool net=4021 owner=1 local=0 call=Uncrouch caller=Mob.SetUncrouched scheduledMs=none scheduledBy=none "
                     "uncrouchedInside=none lastUncrouch=none lastUncrouchMs=none inCombat=1 isCrouched=? param.combatCrouch=0->? param.crouch=1->1 dropped=1 skipped=0"));
    scenario = "crouch lines: SetAnimationController, with its AdjustToCover's gates and its end";
    memset(&k, 0, sizeof(k));
    k.net = 4021;
    k.owner = 1;
    k.caller_rva = 0xABD104u;
    k.scheduled = k.uncrouched = k.adjusted = true;
    k.in_combat.before = k.in_combat.after = 1;
    k.zone.before = k.zone.after = 1;
    k.square.before = 0;
    k.square.after = 1;
    k.is_crouched.before = 1;
    k.is_crouched.after = 0;
    k.combat_crouch.before = 1;
    k.combat_crouch.after = 0;
    k.crouch.before = k.crouch.after = 0;
    k.cover = 1;
    k.in_cover = 1;
    wl3_shot_format_controller(text, sizeof(text), &k);
    CHECK(same(text, "shot_timing controller net=4021 owner=1 local=0 caller=MobAnimManager.OnLoadAnimatorController conversation=0 inCombat=1->1 zone=1->1 "
                     "square=0->1 isCrouched=1->0 param.combatCrouch=1->0 param.crouch=0->0 deferredCrouch=1 uncrouchedInside=1 adjusted=1 cover=Tall "
                     "inCover=1"));
    k.conversation = true;
    k.scheduled = k.uncrouched = k.adjusted = false;
    k.caller_rva = 0xE996F3u;
    k.zone.before = k.zone.after = -1;
    k.combat_crouch.after = -1;
    k.cover = k.in_cover = -1;
    k.dropped = 2;
    wl3_shot_format_controller(text, sizeof(text), &k);
    CHECK(same(text, "shot_timing controller net=4021 owner=1 local=0 caller=Conversation.ApplyLoadedAnimatorController conversation=1 inCombat=1->1 "
                     "zone=?->? square=0->1 isCrouched=1->0 param.combatCrouch=1->? param.crouch=0->0 deferredCrouch=0 uncrouchedInside=0 adjusted=0 "
                     "cover=? inCover=? dropped=2"));
    scenario = "crouch lines: a crouch RPC's arrival";
    memset(&r, 0, sizeof(r));
    r.net = 4021;
    r.owner = 1;
    r.crouch = true;
    r.count = 27;
    r.combat_crouch = 1;
    r.state = 2;
    wl3_shot_format_crouch_rpc(text, sizeof(text), &r);
    CHECK(same(text, "shot_timing crouchrpc net=4021 owner=1 local=0 rpc=RpcCommandCrouch count=27 inCombat=0 isCrouched=0 param.combatCrouch=1 "
                     "param.crouch=0 state=Thinking"));
    r.crouch = false;
    r.in_combat = r.is_crouched = r.combat_crouch = r.crouch_param = r.state = -1;
    r.dropped = 5;
    wl3_shot_format_crouch_rpc(text, sizeof(text), &r);
    CHECK(same(text, "shot_timing crouchrpc net=4021 owner=1 local=0 rpc=RpcCommandUncrouch count=27 inCombat=? isCrouched=? param.combatCrouch=? "
                     "param.crouch=? state=? dropped=5"));
    scenario = "crouch lines: the mismatch at a step's start, with the character's last write, what it took and the last uncrouch, or none";
    two_layers(&a);
    a.param[WL3_SHOT_PARAM_COMBAT_CROUCH] = 1;
    a.code_is_crouched = 0;
    memset(&last, 0, sizeof(last));
    last.wrote = true;
    last.write = WL3_SHOT_AT_CROUCH;
    last.writer_rva = 0x8E522Au;
    last.wrote_ms = 9000;
    last.write_took.took = last.write_took.by_known = true;
    last.write_took.by_rva = 0xABD104u;
    last.uncrouched = true;
    last.uncroucher_rva = 0xEB7633u;
    last.uncrouched_ms = 8995;
    memset(&x, 0, sizeof(x));
    x.net = 4021;
    x.owner = 1;
    x.kind = WL3_SHOT_ENTER_COVER_READY;
    x.cover = 1;
    x.start = &a;
    x.last = &last;
    x.now_ms = 9500;
    wl3_shot_format_mismatch(text, sizeof(text), &x);
    CHECK(same(text, "shot_timing crouchmismatch net=4021 owner=1 local=0 action=EnterCoverReady cover=Tall param.combatCrouch=1 code.isCrouched=0 "
                     "param.crouch=0 L0=-1837405866@0.250 lastWrite=Crouch lastWriter=delegate lastWriteMs=500 "
                     "scheduledBy=MobAnimManager.OnLoadAnimatorController uncrouchedInside=0 lastUncrouch=AIAction_Path.Activate lastUncrouchMs=505"));
    last.wrote = false;
    x.kind = WL3_SHOT_EXIT_COVER_READY;
    x.cover = -1;
    x.dropped = 4;
    wl3_shot_format_mismatch(text, sizeof(text), &x);
    CHECK(same(text, "shot_timing crouchmismatch net=4021 owner=1 local=0 action=ExitCoverReady cover=? param.combatCrouch=1 code.isCrouched=0 "
                     "param.crouch=0 L0=-1837405866@0.250 lastWrite=none lastWriter=none lastWriteMs=none scheduledBy=none uncrouchedInside=none "
                     "lastUncrouch=AIAction_Path.Activate lastUncrouchMs=505 dropped=4"));
    x.last = NULL;
    x.start = NULL;
    x.dropped = 0;
    wl3_shot_format_mismatch(text, sizeof(text), &x);
    CHECK(ends_with(text, " param.combatCrouch=? code.isCrouched=? param.crouch=? L0=? lastWrite=none lastWriter=none lastWriteMs=none scheduledBy=none "
                          "uncrouchedInside=none lastUncrouch=none lastUncrouchMs=none"));
    memset(&last, 0, sizeof(last));
    last.wrote = true;
    last.write = WL3_SHOT_AT_UNCROUCH;
    last.writer_rva = 0x777u;
    last.wrote_ms = 9600;
    x.last = &last;
    wl3_shot_format_mismatch(text, sizeof(text), &x);
    CHECK(ends_with(text, " lastWrite=Uncrouch lastWriter=0x777 lastWriteMs=? scheduledBy=none uncrouchedInside=none lastUncrouch=none lastUncrouchMs=none"));
}

/* The game's crouch methods, modelled on re/out/s10unturned_crouch.c, re/out/s10unturned_turn.c and re/out/s10delay_aim.c. */
#define RET_SET_CROUCHED_CROUCH 0x82FD2Fu
#define RET_SET_UNCROUCHED_UNCROUCH 0x8312F1u
#define RET_CROUCH_ACTIVATE 0xEB32A6u
#define RET_ATTACK_ACTIVATE 0xEACE05u
#define RET_PATH_ACTIVATE 0xEB7633u
#define RET_ADJUST_TO_COVER 0x810D36u
#define RET_ON_LOAD_CONTROLLER 0xABD104u
#define RET_START 0xAC00ADu
#define RET_DELEGATE 0x8E522Au
static fobj controller_sentinel, zone_obj, square_obj;
static void from(uint32_t ret, void (*detour)(void *, const MethodInfo *), void *self) {
    uint32_t outer = caller_rva;
    caller_rva = ret;
    detour(self, NULL);
    caller_rva = outer;
}
static void control_from(uint32_t ret, void *manager, bool conversation) {
    uint32_t outer = caller_rva;
    caller_rva = ret;
    controller_detour(manager, &controller_sentinel, conversation, NULL);
    caller_rva = outer;
}
static int set_calls, bool_calls, controller_calls;
static void *set_got, *bool_got, *controller_got_manager, *controller_got;
static bool controller_got_conversation, uncrouch_misses, animator_locked, enters_combat;
static void model_crouch(void *manager, const MethodInfo *m) {
    (void)m;
    ++bool_calls;
    bool_got = manager;
    param(ID_COMBAT_CROUCH, true);
}
static void model_uncrouch(void *manager, const MethodInfo *m) {
    (void)m;
    ++bool_calls;
    bool_got = manager;
    if (!uncrouch_misses) param(ID_COMBAT_CROUCH, false);
}
static void model_set(void *mob, bool crouch) {
    fobj *o = mob;
    ++set_calls;
    set_got = mob;
    if (!o || AT(bool, *o, G_MOB_IS_CROUCHED) == crouch) return;
    AT(bool, *o, G_MOB_IS_CROUCHED) = crouch;
    from(crouch ? RET_SET_CROUCHED_CROUCH : RET_SET_UNCROUCHED_UNCROUCH, crouch ? anim_crouch_detour : uncrouch_detour, AT(void *, *o, G_MOB_ANIM));
}
static void model_set_crouched(void *mob, const MethodInfo *m) {
    (void)m;
    model_set(mob, true);
}
static void model_set_uncrouched(void *mob, const MethodInfo *m) {
    (void)m;
    model_set(mob, false);
}
/* SetAnimationController(RuntimeAnimatorController, bool): with an animator that isn't locked, the swap (the new
 * controller's combatCrouch at false) and the deferred Crouch's CallAfterRealTimeSeconds while the mob is crouched (the
 * redirected call); then, in a fight (inCombat and a combatZone) on a square, AdjustToCover, whose cover branch
 * uncrouches. */
static bool swap_resets, on_cover_square, controller_throws;
static fobj *nested_manager;
static fobj deferred_action;
static void model_controller(void *manager, void *controller, bool conversation, const MethodInfo *m) {
    fobj *mob = AT(fobj *, *(fobj *)manager, G_ANIM_MOB), *inner = nested_manager;
    (void)m;
    ++controller_calls;
    controller_got_manager = manager;
    controller_got = controller;
    controller_got_conversation = conversation;
    if (controller_throws) RaiseException(0xE0001234u, 0, 0, NULL);
    if (enters_combat && mob) AT(bool, *mob, G_MOB_IN_COMBAT) = true;
    if (!animator_locked) {
        if (swap_resets) param(ID_COMBAT_CROUCH, false);
        nested_manager = NULL;
        if (inner) control_from(RET_START, inner, false);
        if (mob && AT(bool, *mob, G_MOB_IS_CROUCHED)) schedule_redirect(&deferred_action, 0.01f, false, true, NULL);
    }
    if (mob && AT(bool, *mob, G_MOB_IN_COMBAT) && AT(void *, *mob, G_MOB_ZONE) && AT(void *, *mob, G_MOB_SQUARE) && on_cover_square)
        from(RET_ADJUST_TO_COVER, set_uncrouched_detour, mob);
}
static void run_deferred(void *manager) {
    unsigned n = scheduled_count;
    scheduled_count = 0;
    for (unsigned i = 0; i < n; ++i) from(RET_DELEGATE, anim_crouch_detour, manager);
}
static uint32_t frames_answer[WL3_SHOT_CHAIN_FRAMES] = {0x810A50u, 0x810FE0u, 0x93F2A0u};
static unsigned frames_answer_count = WL3_SHOT_CHAIN_FRAMES, frames_asked;
static unsigned fake_frames(uint32_t *out, unsigned max) {
    unsigned n = frames_answer_count < max ? frames_answer_count : max;
    ++frames_asked;
    memcpy(out, frames_answer, n * sizeof(*out));
    return n;
}
static fobj anim_b, anim_npc;
static void reset_crouch_world(void) {
    reset_world();
    use_models();
    set_crouched_original = model_set_crouched;
    set_uncrouched_original = model_set_uncrouched;
    anim_crouch_original = model_crouch;
    uncrouch_original = model_uncrouch;
    (void)wl3_anim_crouch_set_guard(NULL);
    (void)wl3_anim_crouch_set_observer(NULL);
    (void)wl3_anim_crouch_set_observer(crouch_observed);
    dcg_clock_ms = fake_clock;
    memset(&dcg_rate, 0, sizeof(dcg_rate));
    dcg_skipped = 0;
    controller_original = model_controller;
    caller_frames = fake_frames;
    frames_answer_count = WL3_SHOT_CHAIN_FRAMES;
    frames_asked = 0;
    set_calls = bool_calls = controller_calls = 0;
    set_got = bool_got = controller_got_manager = controller_got = NULL;
    controller_got_conversation = uncrouch_misses = animator_locked = enters_combat = false;
    swap_resets = on_cover_square = controller_throws = false;
    nested_manager = NULL;
    memset(&anim_b, 0, sizeof(anim_b));
    memset(&anim_npc, 0, sizeof(anim_npc));
    AT(void *, anim_npc, G_ANIM_MOB) = &npc;
    AT(void *, anim_b, G_ANIM_MOB) = &other_pc;
    AT(void *, other_pc, G_MOB_ANIM) = &anim_b;
    AT(bool, pc, G_MOB_IN_COMBAT) = false;
}
static void in_fight_on_square(fobj *mob) {
    AT(bool, *mob, G_MOB_IN_COMBAT) = true;
    AT(void *, *mob, G_MOB_ZONE) = &zone_obj;
    AT(void *, *mob, G_MOB_SQUARE) = &square_obj;
}
static int lines_with(const char *text) {
    int n = 0;
    for (int i = 0; i < logs && i < LINES; ++i) n += strstr(lines[i].text, text) != NULL;
    return n;
}
static const char *line_at(int i) { return i >= 0 && i < logs && i < LINES ? lines[i].text : ""; }
static bool debug_at(int i) { return i >= 0 && i < logs && i < LINES && lines[i].debug; }
static void cover_step(void) {
    memset(&enter, 0, sizeof(enter));
    on(&enter, &pc);
    aim_ready(0);
    enter_activate_detour(&enter, NULL);
}
static void crouch_then_controller_in_cover(void) {
    from(RET_CROUCH_ACTIVATE, set_crouched_detour, &pc);
    in_fight_on_square(&pc);
    swap_resets = on_cover_square = true;
    logs = 0;
    control_from(RET_ON_LOAD_CONTROLLER, &anim, false);
    wait_ms(12);
    run_deferred(&anim);
    wait_ms(500);
    cover_step();
}
static const char *const deferred_after_adjust =
    "shot_timing crouchbool net=4021 owner=1 local=0 call=Crouch caller=delegate scheduledMs=12 scheduledBy=MobAnimManager.OnLoadAnimatorController "
    "uncrouchedInside=1 lastUncrouch=Mob.AdjustToCover lastUncrouchMs=12 inCombat=1 isCrouched=0 param.combatCrouch=0->1 param.crouch=0->0 skipped=0";
static const char *const mismatch_after_adjust =
    "shot_timing crouchmismatch net=4021 owner=1 local=0 action=EnterCoverReady cover=Tall param.combatCrouch=1 code.isCrouched=0 param.crouch=0 "
    "L0=-1837405866@0.250 lastWrite=Crouch lastWriter=delegate lastWriteMs=500 scheduledBy=MobAnimManager.OnLoadAnimatorController uncrouchedInside=1 "
    "lastUncrouch=Mob.AdjustToCover lastUncrouchMs=512";
static void test_crouch_detours(void) {
    int calls;
    scenario = "crouch: SetCrouched out of a fight: its Crouch's line (caller Mob.SetCrouched), then its own (its caller, not early, the bools)";
    reset_crouch_world();
    from(RET_CROUCH_ACTIVATE, set_crouched_detour, &pc);
    CHECK(logs == 2 && debug_at(0) && debug_at(1) && set_calls == 1 && bool_calls == 1 && AT(bool, pc, G_MOB_IS_CROUCHED) && set_got == &pc &&
          bool_got == &anim && frames_asked == 0);
    CHECK(same(line_at(0), "shot_timing crouchbool net=4021 owner=1 local=0 call=Crouch caller=Mob.SetCrouched scheduledMs=none scheduledBy=none "
                           "uncrouchedInside=none lastUncrouch=none lastUncrouchMs=none inCombat=0 isCrouched=1 param.combatCrouch=0->1 param.crouch=0->0 skipped=0"));
    CHECK(same(line_at(1), "shot_timing crouch net=4021 owner=1 local=0 call=SetCrouched caller=AIAction_Crouch.Activate inCombat=0 early=0 "
                           "isCrouched=0->1 param.combatCrouch=0->1 param.crouch=0->0"));
    scenario = "crouch: a second SetCrouched returns early and writes no bool";
    from(RET_CROUCH_ACTIVATE, set_crouched_detour, &pc);
    CHECK(logs == 3 && set_calls == 2 && bool_calls == 1 &&
          same(line_at(2), "shot_timing crouch net=4021 owner=1 local=0 call=SetCrouched caller=AIAction_Crouch.Activate inCombat=0 early=1 "
                           "isCrouched=1->1 param.combatCrouch=1->1 param.crouch=0->0"));
    scenario = "crouch: an attack's SetUncrouched in a fight, its Uncrouch first, with its caller chain; it becomes the last uncrouch";
    AT(bool, pc, G_MOB_IN_COMBAT) = true;
    wait_ms(40);
    from(RET_ATTACK_ACTIVATE, set_uncrouched_detour, &pc);
    CHECK(same(line_at(3), "shot_timing crouchbool net=4021 owner=1 local=0 call=Uncrouch caller=Mob.SetUncrouched scheduledMs=none scheduledBy=none "
                           "uncrouchedInside=none lastUncrouch=none lastUncrouchMs=none inCombat=1 isCrouched=0 param.combatCrouch=1->0 param.crouch=0->0 skipped=0"));
    CHECK(same(line_at(4), "shot_timing crouch net=4021 owner=1 local=0 call=SetUncrouched caller=AIAction_Attack.Activate inCombat=1 early=0 "
                           "isCrouched=1->0 param.combatCrouch=1->0 param.crouch=0->0 chain=0x810A50<0x810FE0<0x93F2A0"));
    CHECK(frames_asked == 1 && wl3_shot_crouch_mob_of(&crouch_mobs, (uintptr_t)&pc, 4021)->uncroucher_rva == RET_ATTACK_ACTIVATE &&
          wl3_shot_crouch_mob_of(&crouch_mobs, (uintptr_t)&pc, 4021)->uncrouched_ms == 10040);
    scenario = "crouch: an unlisted caller is its RVA, an early return doesn't move the last uncrouch, and a chain that can't be read is ?";
    frames_answer_count = 0;
    wait_ms(5);
    from(0x1234567u, set_uncrouched_detour, &pc);
    CHECK(logs == 6 && strstr(line_at(5), " call=SetUncrouched caller=0x1234567 inCombat=1 early=1 isCrouched=0->0 ") && ends_with(line_at(5), " chain=?") &&
          wl3_shot_crouch_mob_of(&crouch_mobs, (uintptr_t)&pc, 4021)->uncroucher_rva == RET_ATTACK_ACTIVATE);
    scenario = "crouch: an Uncrouch that finds the character crouched is an info line";
    frames_answer_count = WL3_SHOT_CHAIN_FRAMES;
    from(RET_CROUCH_ACTIVATE, set_crouched_detour, &pc);
    logs = 0;
    from(0x1234567u, uncrouch_detour, &anim);
    CHECK(logs == 1 && !debug_at(0) && strstr(line_at(0), " call=Uncrouch caller=0x1234567 scheduledMs=none ") &&
          strstr(line_at(0), " lastUncrouch=AIAction_Attack.Activate lastUncrouchMs=5 inCombat=1 isCrouched=1 param.combatCrouch=1->0 "));
    scenario = "crouch: an Uncrouch whose bool stays up is an info line, with LogLevel above debug too (the bool before then unread)";
    reset_crouch_world();
    AT(bool, pc, G_MOB_IN_COMBAT) = true;
    from(RET_CROUCH_ACTIVATE, set_crouched_detour, &pc);
    uncrouch_misses = true;
    logs = 0;
    from(RET_ATTACK_ACTIVATE, set_uncrouched_detour, &pc);
    CHECK(logs == 2 && !debug_at(0) && strstr(line_at(0), " call=Uncrouch caller=Mob.SetUncrouched ") &&
          ends_with(line_at(0), " inCombat=1 isCrouched=0 param.combatCrouch=1->1 param.crouch=0->0 skipped=0") && debug_at(1));
    from(RET_CROUCH_ACTIVATE, set_crouched_detour, &pc);
    debug_on = 0;
    logs = 0;
    from(RET_ATTACK_ACTIVATE, set_uncrouched_detour, &pc);
    CHECK(logs == 1 && !debug_at(0) && ends_with(line_at(0), " isCrouched=0 param.combatCrouch=?->1 param.crouch=?->0 skipped=0") && frames_asked == 1);
    scenario = "crouch: an NPC's calls, and every call with the feature inactive, run once with their own argument and no line";
    reset_crouch_world();
    AT(void *, npc, G_MOB_ANIM) = &anim_npc;
    from(RET_CROUCH_ACTIVATE, set_crouched_detour, &npc);
    CHECK(set_got == &npc && bool_got == &anim_npc);
    active = 0;
    from(RET_ATTACK_ACTIVATE, set_uncrouched_detour, &pc);
    CHECK(set_got == &pc);
    from(RET_DELEGATE, anim_crouch_detour, &anim);
    CHECK(bool_got == &anim);
    control_from(RET_ON_LOAD_CONTROLLER, &anim, true);
    CHECK(controller_got_manager == &anim && controller_got == &controller_sentinel && controller_got_conversation);
    active = 1;
    CHECK(logs == 0 && set_calls == 2 && bool_calls == 2 && controller_calls == 1);
    scenario = "crouch: a MobAnimManager whose mob isn't a party character, or none, runs with its own arguments and no line";
    AT(void *, anim, G_ANIM_MOB) = &npc;
    from(RET_DELEGATE, anim_crouch_detour, &anim);
    control_from(RET_ON_LOAD_CONTROLLER, &anim, false);
    CHECK(bool_got == &anim && controller_got_manager == &anim && controller_got == &controller_sentinel && !controller_got_conversation);
    AT(void *, anim, G_ANIM_MOB) = NULL;
    from(RET_DELEGATE, anim_crouch_detour, &anim);
    control_from(RET_ON_LOAD_CONTROLLER, &anim, false);
    from(RET_DELEGATE, anim_crouch_detour, NULL);
    CHECK(logs == 0 && bool_calls == 5 && controller_calls == 3 && bool_got == NULL);
    scenario = "crouch: with LogLevel above debug no debug line and no Animator read but the bool after each write, and the state still changes";
    reset_crouch_world();
    debug_on = 0;
    calls = probe_calls;
    from(RET_CROUCH_ACTIVATE, set_crouched_detour, &pc);
    from(RET_ATTACK_ACTIVATE, set_uncrouched_detour, &pc);
    control_from(RET_ON_LOAD_CONTROLLER, &anim, false);
    CHECK(logs == 0 && probe_calls == calls + 2 && set_calls == 2 && bool_calls == 2 && controller_calls == 1 && !crouch_limit.primed && !bool_limit.primed &&
          !controller_limit.primed && frames_asked == 0);
}
static void test_crouch_sequence(void) {
    scenario = "crouch sequence: the controller call schedules the deferred Crouch, its AdjustToCover uncrouches, and the controller line says both";
    reset_crouch_world();
    crouch_then_controller_in_cover();
    CHECK(scheduled_count == 0 && scheduled_actions[0] == &deferred_action && scheduled_seconds == 0.01f && !scheduled_flags[0] && scheduled_flags[1] &&
          controller_calls == 1 && controller_got_manager == &anim && controller_got == &controller_sentinel && !controller_got_conversation);
    CHECK(debug_at(0) && same(line_at(0), "shot_timing crouchbool net=4021 owner=1 local=0 call=Uncrouch caller=Mob.SetUncrouched scheduledMs=none "
                                          "scheduledBy=none uncrouchedInside=none lastUncrouch=none lastUncrouchMs=none inCombat=1 isCrouched=0 "
                                          "param.combatCrouch=0->0 param.crouch=0->0 skipped=0"));
    CHECK(debug_at(1) && same(line_at(1), "shot_timing crouch net=4021 owner=1 local=0 call=SetUncrouched caller=Mob.AdjustToCover inCombat=1 early=0 "
                                          "isCrouched=1->0 param.combatCrouch=0->0 param.crouch=0->0 chain=0x810A50<0x810FE0<0x93F2A0"));
    CHECK(debug_at(2) && same(line_at(2), "shot_timing controller net=4021 owner=1 local=0 caller=MobAnimManager.OnLoadAnimatorController conversation=0 "
                                          "inCombat=1->1 zone=1->1 square=1->1 isCrouched=1->0 param.combatCrouch=1->0 param.crouch=0->0 deferredCrouch=1 "
                                          "uncrouchedInside=1 adjusted=1 cover=Tall inCover=1"));
    scenario = "crouch sequence: the deferred Crouch that finds isCrouched 0 is an info line naming the call that scheduled it and the uncrouch inside it";
    CHECK(!debug_at(3) && same(line_at(3), deferred_after_adjust) && bool_got == &anim);
    scenario = "crouch sequence: the next cover-ready step starts with the mismatch, an info line naming the character, the deferred Crouch and the uncrouch";
    CHECK(logs == 5 && !debug_at(4) && same(line_at(4), mismatch_after_adjust));
    scenario = "crouch sequence: the step then times out on the bool, and its cover line has the mismatch at both ends";
    (void)run_until_complete(enter_complete_detour, &enter, 16, 5000);
    CHECK(strstr(last_line(), " outcome=timed-out ") && strstr(last_line(), " param.combatCrouch=1->1 ") && strstr(last_line(), " code.isCrouched=0->0"));
    scenario = "crouch sequence: at LogLevel info the deferred Crouch's line and the mismatch are the crouch lines written, as at debug";
    reset_crouch_world();
    debug_on = 0;
    crouch_then_controller_in_cover();
    CHECK(logs == 2 && same(line_at(0), deferred_after_adjust) && same(line_at(1), mismatch_after_adjust) && !debug_at(0) && !debug_at(1) &&
          !bool_limit.primed && !crouch_limit.primed && !controller_limit.primed);
    scenario = "crouch sequence: a SetUncrouched from another caller after the controller call ended: the info line says uncrouchedInside=0 and names it";
    reset_crouch_world();
    from(RET_CROUCH_ACTIVATE, set_crouched_detour, &pc);
    in_fight_on_square(&pc);
    swap_resets = true;
    logs = 0;
    control_from(RET_ON_LOAD_CONTROLLER, &anim, false);
    CHECK(logs == 1 && strstr(line_at(0), " isCrouched=1->1 ") && ends_with(line_at(0), " deferredCrouch=1 uncrouchedInside=0 adjusted=0 cover=Tall inCover=1"));
    wait_ms(5);
    from(RET_PATH_ACTIVATE, set_uncrouched_detour, &pc);
    wait_ms(5);
    run_deferred(&anim);
    CHECK(!debug_at(logs - 1) && strstr(last_line(), " call=Crouch caller=delegate scheduledMs=10 scheduledBy=MobAnimManager.OnLoadAnimatorController "
                                                     "uncrouchedInside=0 lastUncrouch=AIAction_Path.Activate lastUncrouchMs=5 inCombat=1 isCrouched=0 "));
    wait_ms(100);
    cover_step();
    CHECK(strstr(last_line(), "shot_timing crouchmismatch ") &&
          ends_with(last_line(), " scheduledBy=MobAnimManager.OnLoadAnimatorController uncrouchedInside=0 lastUncrouch=AIAction_Path.Activate lastUncrouchMs=105"));
    scenario = "crouch sequence: a controller call with the character standing schedules nothing, its AdjustToCover's early SetUncrouched counts as "
               "adjusted but not uncrouched inside, and a later Crouch from the delegate takes no schedule";
    reset_crouch_world();
    in_fight_on_square(&pc);
    on_cover_square = true;
    control_from(RET_START, &anim, true);
    CHECK(logs == 2 && scheduled_count == 0 && controller_got_conversation &&
          same(line_at(0), "shot_timing crouch net=4021 owner=1 local=0 call=SetUncrouched caller=Mob.AdjustToCover inCombat=1 early=1 isCrouched=0->0 "
                           "param.combatCrouch=0->0 param.crouch=0->0 chain=0x810A50<0x810FE0<0x93F2A0") &&
          same(line_at(1), "shot_timing controller net=4021 owner=1 local=0 caller=MobAnimManager.Start conversation=1 inCombat=1->1 zone=1->1 square=1->1 "
                           "isCrouched=0->0 param.combatCrouch=0->0 param.crouch=0->0 deferredCrouch=0 uncrouchedInside=0 adjusted=1 cover=Tall inCover=1"));
    from(RET_DELEGATE, anim_crouch_detour, &anim);
    CHECK(!debug_at(2) && strstr(line_at(2), " call=Crouch caller=delegate scheduledMs=none scheduledBy=none uncrouchedInside=none ") &&
          strstr(line_at(2), " inCombat=1 isCrouched=0 param.combatCrouch=0->1 "));
    scenario = "crouch sequence: AdjustToCover's gates: no combatZone or no square, no AdjustToCover, and the line says which";
    reset_crouch_world();
    from(RET_CROUCH_ACTIVATE, set_crouched_detour, &pc);
    in_fight_on_square(&pc);
    AT(void *, pc, G_MOB_ZONE) = NULL;
    on_cover_square = true;
    logs = 0;
    control_from(RET_ON_LOAD_CONTROLLER, &anim, false);
    CHECK(logs == 1 && strstr(line_at(0), " inCombat=1->1 zone=0->0 square=1->1 isCrouched=1->1 ") && strstr(line_at(0), " deferredCrouch=1 uncrouchedInside=0 adjusted=0 "));
    AT(void *, pc, G_MOB_ZONE) = &zone_obj;
    AT(void *, pc, G_MOB_SQUARE) = NULL;
    control_from(RET_ON_LOAD_CONTROLLER, &anim, false);
    CHECK(logs == 2 && strstr(line_at(1), " zone=1->1 square=0->0 isCrouched=1->1 ") && strstr(line_at(1), " adjusted=0 "));
    scenario = "crouch sequence: a locked animator schedules nothing, and the call still reaches its AdjustToCover";
    reset_crouch_world();
    from(RET_CROUCH_ACTIVATE, set_crouched_detour, &pc);
    in_fight_on_square(&pc);
    animator_locked = on_cover_square = true;
    logs = 0;
    control_from(RET_ON_LOAD_CONTROLLER, &anim, false);
    CHECK(scheduled_count == 0 && strstr(last_line(), " isCrouched=1->0 ") && strstr(last_line(), " deferredCrouch=0 uncrouchedInside=1 adjusted=1 "));
    from(RET_CROUCH_ACTIVATE, set_crouched_detour, &pc);
    on_cover_square = false;
    control_from(RET_ON_LOAD_CONTROLLER, &anim, false);
    CHECK(strstr(last_line(), " isCrouched=1->1 ") && strstr(last_line(), " deferredCrouch=0 uncrouchedInside=0 adjusted=0 "));
    scenario = "crouch sequence: a controller call in which the character enters its fight reads inCombat 0->1";
    reset_crouch_world();
    enters_combat = true;
    control_from(RET_ON_LOAD_CONTROLLER, &anim, false);
    CHECK(strstr(last_line(), " conversation=0 inCombat=0->1 zone=0->0 square=0->0 "));
    scenario = "crouch sequence: a deferred Crouch that finds the character still crouched is a debug line; a stale schedule isn't taken";
    reset_crouch_world();
    from(RET_CROUCH_ACTIVATE, set_crouched_detour, &pc);
    control_from(RET_ON_LOAD_CONTROLLER, &anim, false);
    wait_ms(16);
    logs = 0;
    run_deferred(&anim);
    CHECK(logs == 1 && debug_at(0) &&
          strstr(line_at(0), " call=Crouch caller=delegate scheduledMs=16 scheduledBy=MobAnimManager.OnLoadAnimatorController uncrouchedInside=0 ") &&
          strstr(line_at(0), " inCombat=0 isCrouched=1 "));
    control_from(RET_ON_LOAD_CONTROLLER, &anim, false);
    wait_ms(WL3_SHOT_DEFERRED_STALE_MS + 1);
    run_deferred(&anim);
    CHECK(strstr(last_line(), " caller=delegate scheduledMs=none scheduledBy=none ") != NULL);
    scenario = "crouch sequence: a nested controller call's schedule marks the inner call, the one whose body made it";
    reset_crouch_world();
    AT(bool, other_pc, G_MOB_IS_CROUCHED) = true;
    nested_manager = &anim_b;
    control_from(RET_ON_LOAD_CONTROLLER, &anim, false);
    CHECK(logs == 2 && open_controller == NULL && controller_calls == 2 && scheduled_count == 1);
    CHECK(strstr(line_at(0), "shot_timing controller net=4020 owner=232 local=0 caller=MobAnimManager.Start ") &&
          strstr(line_at(0), " isCrouched=1->1 param.combatCrouch=?->? param.crouch=?->? deferredCrouch=1 uncrouchedInside=0 adjusted=0 cover=Short inCover=0"));
    CHECK(strstr(line_at(1), "shot_timing controller net=4021 ") && strstr(line_at(1), " deferredCrouch=0 uncrouchedInside=0 adjusted=0 "));
    CHECK(wl3_shot_crouch_mob_of(&crouch_mobs, (uintptr_t)&other_pc, 4020) && wl3_shot_crouch_mob_of(&crouch_mobs, (uintptr_t)&other_pc, 4020)->pending == 1 &&
          wl3_shot_crouch_mob_of(&crouch_mobs, (uintptr_t)&other_pc, 4020)->scheduled_by_known &&
          wl3_shot_crouch_mob_of(&crouch_mobs, (uintptr_t)&other_pc, 4020)->scheduled_by_rva == RET_START &&
          !wl3_shot_crouch_mob_of(&crouch_mobs, (uintptr_t)&pc, 4021));
    scenario = "crouch sequence: a SetUncrouched inside another character's controller call doesn't mark it";
    reset_crouch_world();
    AT(bool, other_pc, G_MOB_IS_CROUCHED) = true;
    in_fight_on_square(&other_pc);
    on_cover_square = true;
    nested_manager = &anim_b;
    control_from(RET_ON_LOAD_CONTROLLER, &anim, false);
    CHECK(strstr(last_line(), "shot_timing controller net=4021 ") && strstr(last_line(), " uncrouchedInside=0 adjusted=0 "));
    CHECK(lines_with("shot_timing controller net=4020 ") == 1 && lines_with(" deferredCrouch=1 uncrouchedInside=1 adjusted=1 ") == 1);
    scenario = "crouch sequence: a controller call that raises leaves no call open and writes no line";
    reset_crouch_world();
    controller_throws = true;
    {
        bool caught = false;
        __try {
            control_from(RET_ON_LOAD_CONTROLLER, &anim, false);
        } __except (GetExceptionCode() == 0xE0001234u ? EXCEPTION_EXECUTE_HANDLER : EXCEPTION_CONTINUE_SEARCH) {
            caught = true;
        }
        CHECK(caught && open_controller == NULL && logs == 0);
    }
    caller_rva = 0;
    scenario = "crouch sequence: the redirected call outside any controller call (the feature inactive at its entry) only passes through";
    reset_crouch_world();
    schedule_redirect(&deferred_action, 0.01f, false, true, NULL);
    CHECK(scheduled_count == 1 && scheduled_actions[0] == &deferred_action && !wl3_shot_crouch_mob_of(&crouch_mobs, (uintptr_t)&pc, 4021));
    scenario = "crouch sequence: with the probe's offsets failed the manager's mob can't be read: no crouchbool or controller line";
    reset_crouch_world();
    break_probe(BREAK_OFFSETS);
    logs = 0;
    from(RET_CROUCH_ACTIVATE, set_crouched_detour, &pc);
    control_from(RET_ON_LOAD_CONTROLLER, &anim, false);
    CHECK(logs == 1 && set_calls == 1 && bool_calls == 1 && controller_calls == 1 &&
          strstr(line_at(0), " call=SetCrouched caller=AIAction_Crouch.Activate inCombat=0 early=? isCrouched=?->? param.combatCrouch=?->? param.crouch=?->?"));
}
static void test_crouch_limits(void) {
    scenario = "crouch limits: each debug kind past its burst drops, and its next line says how many";
    reset_crouch_world();
    spend_limit(&crouch_limit, 0, 0);
    from(RET_ATTACK_ACTIVATE, set_uncrouched_detour, &pc);
    from(RET_ATTACK_ACTIVATE, set_uncrouched_detour, &pc);
    CHECK(logs == 0);
    wait_ms(WL3_SHOT_CROUCH_REFILL_MS);
    from(RET_ATTACK_ACTIVATE, set_uncrouched_detour, &pc);
    CHECK(logs == 1 && ends_with(last_line(), " dropped=2"));
    spend_limit(&controller_limit, 0, 0);
    control_from(RET_START, &anim, false);
    wait_ms(WL3_SHOT_CONTROLLER_REFILL_MS);
    control_from(RET_START, &anim, false);
    CHECK(strstr(last_line(), "shot_timing controller ") && ends_with(last_line(), " dropped=1"));
    spend_limit(&bool_limit, 0, 0);
    from(RET_CROUCH_ACTIVATE, set_crouched_detour, &pc);
    CHECK(strstr(last_line(), "shot_timing crouch ") && strstr(last_line(), " early=0 "));
    from(RET_ATTACK_ACTIVATE, set_uncrouched_detour, &pc);
    wait_ms(WL3_SHOT_BOOL_REFILL_MS);
    from(RET_CROUCH_ACTIVATE, set_crouched_detour, &pc);
    CHECK(lines_with("shot_timing crouchbool ") == 1 && strstr(line_at(logs - 2), "shot_timing crouchbool ") && ends_with(line_at(logs - 2), " dropped=2 skipped=0"));
    scenario = "crouch limits: the last line of each kind before its total says so";
    reset_crouch_world();
    spend_limit(&crouch_limit, 1, WL3_SHOT_CROUCH_TOTAL - 1);
    spend_limit(&bool_limit, 1, WL3_SHOT_BOOL_TOTAL - 1);
    from(RET_CROUCH_ACTIVATE, set_crouched_detour, &pc);
    CHECK(logs == 4 && same(line_at(0), "shot_timing: the crouchbool lines reach their limit after this one") && strstr(line_at(1), "shot_timing crouchbool ") &&
          same(line_at(2), "shot_timing: the crouch lines reach their limit after this one") && strstr(line_at(3), "shot_timing crouch "));
    from(RET_ATTACK_ACTIVATE, set_uncrouched_detour, &pc);
    CHECK(logs == 4);
    spend_limit(&controller_limit, 1, WL3_SHOT_CONTROLLER_TOTAL - 1);
    control_from(RET_START, &anim, false);
    control_from(RET_START, &anim, false);
    CHECK(logs == 6 && same(line_at(4), "shot_timing: the controller lines reach their limit after this one"));
    scenario = "crouch limits: the info crouchbool line and the mismatch have their own limits, at every log level";
    reset_crouch_world();
    debug_on = 0;
    spend_limit(&bool_info_limit, 0, 0);
    spend_limit(&mismatch_limit, 0, 0);
    crouch_then_controller_in_cover();
    CHECK(logs == 0);
    wait_ms(WL3_SHOT_MISMATCH_REFILL_MS);
    cover_step();
    CHECK(logs == 1 && strstr(last_line(), "shot_timing crouchmismatch ") && ends_with(last_line(), " dropped=1"));
    spend_limit(&mismatch_limit, 1, WL3_SHOT_MISMATCH_TOTAL - 1);
    cover_step();
    CHECK(logs == 3 && same(line_at(1), "shot_timing: the crouchmismatch lines reach their limit after this one"));
    wait_ms(WL3_SHOT_BOOL_INFO_REFILL_MS);
    spend_limit(&bool_info_limit, 1, WL3_SHOT_BOOL_INFO_TOTAL - 1);
    from(RET_DELEGATE, anim_crouch_detour, &anim);
    CHECK(logs == 5 && same(line_at(3), "shot_timing: the info crouchbool lines reach their limit after this one") &&
          strstr(line_at(4), " call=Crouch caller=delegate ") && ends_with(line_at(4), " dropped=1 skipped=0") && !debug_at(4));
}
static void test_crouch_mismatch(void) {
    scenario = "crouch mismatch: none when combatCrouch is down or isCrouched up, or for a step out of a fight";
    reset_crouch_world();
    AT(bool, pc, G_MOB_IN_COMBAT) = true;
    cover_step();
    param(ID_COMBAT_CROUCH, true);
    AT(bool, pc, G_MOB_IS_CROUCHED) = true;
    cover_step();
    AT(bool, pc, G_MOB_IS_CROUCHED) = false;
    AT(bool, pc, G_MOB_IN_COMBAT) = false;
    cover_step();
    CHECK(lines_with("crouchmismatch") == 0);
    scenario = "crouch mismatch: an ExitCoverReady step too, written before its own matched-at-start line, with no write seen";
    AT(bool, pc, G_MOB_IN_COMBAT) = true;
    aim_ready(2);
    logs = 0;
    memset(&exit_, 0, sizeof(exit_));
    on(&exit_, &pc);
    exit_activate_detour(&exit_, NULL);
    CHECK(logs == 2 && !debug_at(0) &&
          same(line_at(0), "shot_timing crouchmismatch net=4021 owner=1 local=0 action=ExitCoverReady cover=Tall param.combatCrouch=1 code.isCrouched=0 "
                           "param.crouch=0 L0=-1837405866@0.250 lastWrite=none lastWriter=none lastWriteMs=none scheduledBy=none uncrouchedInside=none "
                           "lastUncrouch=none lastUncrouchMs=none") &&
          debug_at(1) && strstr(line_at(1), "shot_timing cover ") && strstr(line_at(1), " outcome=matched-at-start "));
    scenario = "crouch mismatch: the fire line shows the mismatch at the shot";
    new_attack();
    attack_activate_detour(&attack, NULL);
    fire(&pc);
    CHECK(ends_with(last_line(), " param.combatCrouch=1 code.isCrouched=0"));
    scenario = "crouch mismatch: the fire line's isCrouched is Mob.isCrouched, not MobAnimManager.crouch";
    AT(bool, pc, G_MOB_IS_CROUCHED) = true;
    AT(bool, anim, G_ANIM_CROUCH) = false;
    new_attack();
    attack_activate_detour(&attack, NULL);
    fire(&pc);
    CHECK(ends_with(last_line(), " code.isCrouched=1"));
}
static void test_crouch_reads(void) {
    static const probe_break breaks[] = {BREAK_NO_ANIMATOR, BREAK_NO_PARAMS, BREAK_PARAMS_CALL};
    scenario = "crouch reads: with no animator, no parameter ids or a GetBool that raises, the bools read ? on the crouch and fire lines";
    for (size_t i = 0; i < WL3_COUNT(breaks); ++i) {
        reset_crouch_world();
        AT(bool, pc, G_MOB_IN_COMBAT) = true;
        break_probe(breaks[i]);
        logs = 0;
        from(RET_CROUCH_ACTIVATE, set_crouched_detour, &pc);
        CHECK(lines_with("shot_timing crouch ") == 1 && strstr(last_line(), "shot_timing crouch ") && strstr(last_line(), " param.combatCrouch=?->? ") &&
              strstr(line_at(0), "shot_timing crouchbool ") && strstr(line_at(0), " param.combatCrouch=?->? "));
        new_attack();
        attack_activate_detour(&attack, NULL);
        fire(&pc);
        CHECK(strstr(last_line(), "shot_timing fire ") && strstr(last_line(), " param.combatCrouch=? code.isCrouched=1"));
    }
}
static void test_crouch_rpc(void) {
    scenario = "crouchrpc: post registers the observer; each arrival for a party character in or out of a fight, at debug";
    reset_crouch_world();
    crouch_observer = NULL;
    CHECK(post() && crouch_observer == crouch_rpc_arrived);
    logs = 0;
    crouch_observer(&pc, 4021, 27, true);
    CHECK(logs == 1 && debug_at(0) &&
          same(line_at(0), "shot_timing crouchrpc net=4021 owner=1 local=0 rpc=RpcCommandCrouch count=27 inCombat=0 isCrouched=0 param.combatCrouch=0 "
                           "param.crouch=0 state=NotStarted"));
    AT(bool, pc, G_MOB_IN_COMBAT) = AT(bool, pc, G_MOB_IS_CROUCHED) = true;
    param(ID_COMBAT_CROUCH, true);
    AT(int, pc, G_MOB_ACTION_STATE) = 3;
    crouch_observer(&pc, 4021, 28, false);
    CHECK(same(last_line(), "shot_timing crouchrpc net=4021 owner=1 local=0 rpc=RpcCommandUncrouch count=28 inCombat=1 isCrouched=1 param.combatCrouch=1 "
                            "param.crouch=0 state=DoingAction"));
    scenario = "crouchrpc: an NPC's, with LogLevel above debug, with the feature inactive: no line; past the burst drops and the limit says so";
    logs = 0;
    crouch_observer(&npc, 4000, 1, true);
    debug_on = 0;
    crouch_observer(&pc, 4021, 29, true);
    debug_on = 1;
    active = 0;
    crouch_observer(&pc, 4021, 30, true);
    active = 1;
    CHECK(logs == 0 && !crouch_rpc_limit.suppressed);
    spend_limit(&crouch_rpc_limit, 0, 0);
    crouch_observer(&pc, 4021, 31, true);
    wait_ms(WL3_SHOT_CROUCH_RPC_REFILL_MS);
    spend_limit(&crouch_rpc_limit, 1, WL3_SHOT_CROUCH_RPC_TOTAL - 1);
    crouch_observer(&pc, 4021, 32, true);
    CHECK(logs == 2 && same(line_at(0), "shot_timing: the crouchrpc lines reach their limit after this one") && strstr(line_at(1), " count=32 ") &&
          ends_with(line_at(1), " dropped=1"));
}
static int other_crouch_calls;
static void other_crouch_observer(void *manager, uint32_t caller, wl3_anim_crouch_call *call) {
    (void)manager, (void)caller, (void)call;
    ++other_crouch_calls;
}
static void test_crouch_post(void) {
    char probe[700];
    snprintf(probe, sizeof(probe),
             "shot_timing probe: crouch lines for a player's character in or out of a fight, at debug: Mob.SetCrouched and SetUncrouched (a %u-line burst, "
             "one line per %u ms after it, at most %u), MobAnimManager.Crouch and Uncrouch (%u, %u ms, %u) and SetAnimationController (%u, %u ms, %u); at "
             "info a Crouch or Uncrouch that disagrees with isCrouched or whose bool didn't take, or a Crouch that anim_crouch_api's guard skipped "
             "(%u, %u ms, %u), and a cover-ready step that starts with combatCrouch up and isCrouched 0 (%u, %u ms, %u)",
             WL3_SHOT_CROUCH_BURST, WL3_SHOT_CROUCH_REFILL_MS, WL3_SHOT_CROUCH_TOTAL, WL3_SHOT_BOOL_BURST, WL3_SHOT_BOOL_REFILL_MS, WL3_SHOT_BOOL_TOTAL,
             WL3_SHOT_CONTROLLER_BURST, WL3_SHOT_CONTROLLER_REFILL_MS, WL3_SHOT_CONTROLLER_TOTAL, WL3_SHOT_BOOL_INFO_BURST, WL3_SHOT_BOOL_INFO_REFILL_MS,
             WL3_SHOT_BOOL_INFO_TOTAL, WL3_SHOT_MISMATCH_BURST, WL3_SHOT_MISMATCH_REFILL_MS, WL3_SHOT_MISMATCH_TOTAL);
    scenario = "crouch post_init: the crouch lines and their limits are named, and the crouchrpc lines with theirs";
    reset_crouch_world();
    CHECK(post() && any_line_with(probe) && any_line_with("shot_timing probe: crouchrpc lines at debug while combat_move_sync runs, through its crouch observer") &&
          strstr(last_line(), "shot_timing ready:") != NULL);
    scenario = "crouch post_init: combat_move_sync's crouch observer held by another feature leaves only the crouchrpc lines out";
    reset_crouch_world();
    crouch_refuses = true;
    crouch_observer = NULL;
    CHECK(post() && crouch_observer == NULL && any_line_with("shot_timing probe: no crouchrpc lines: combat_move_sync's crouch observer is another feature's") &&
          any_line_with(probe) && strstr(last_line(), "shot_timing ready:") != NULL);
    scenario = "crouch post_init: anim_crouch_api's observer held by another feature leaves the Crouch's crouchbool lines out, and each Crouch still runs";
    reset_crouch_world();
    (void)wl3_anim_crouch_set_observer(NULL);
    CHECK(wl3_anim_crouch_set_observer(other_crouch_observer));
    CHECK(post() && anim_crouch_observer_slot == other_crouch_observer &&
          any_line_with("shot_timing probe: no crouchbool lines for MobAnimManager.Crouch: anim_crouch_api's observer is another feature's") &&
          any_line_with(probe) && strstr(last_line(), "shot_timing ready:") != NULL);
    logs = 0;
    other_crouch_calls = 0;
    from(RET_DELEGATE, anim_crouch_detour, &anim);
    CHECK(other_crouch_calls == 1 && bool_calls == 1 && bool_got == &anim && logs == 0);
    (void)wl3_anim_crouch_set_observer(NULL);
}

/* ---- the hand-over: anim_crouch_api's hook, with deferred_crouch_guard's guard and this feature's observer ---- */
static void guard_registered(void) { CHECK(dcg_post() && anim_crouch_guard_slot == dcg_guard); }
static bool combat_crouch_up(void) { return bool_params[ID_COMBAT_CROUCH - 100]; }
static const char *const deferred_skipped =
    "shot_timing crouchbool net=4021 owner=1 local=0 call=Crouch caller=delegate scheduledMs=12 scheduledBy=MobAnimManager.OnLoadAnimatorController "
    "uncrouchedInside=1 lastUncrouch=Mob.AdjustToCover lastUncrouchMs=12 inCombat=1 isCrouched=0 param.combatCrouch=0->0 param.crouch=0->0 skipped=1";
static const char *const guard_skip_line =
    "deferred_crouch_guard: net=4021: the deferred MobAnimManager.Crouch didn't run, as Mob.isCrouched is 0 (1 skipped on this peer)";
static void test_crouch_guard(void) {
    scenario = "crouch guard: the guests' order, AdjustToCover's uncrouch inside the controller call, then the deferred Crouch, which doesn't run: "
               "the bool stays down, the guard's line and a skipped crouchbool line at info, no mismatch";
    reset_crouch_world();
    guard_registered();
    crouch_then_controller_in_cover();
    CHECK(bool_calls == 2 && !combat_crouch_up() && logs == 5 && lines_with("crouchmismatch") == 0);
    CHECK(!debug_at(3) && same(line_at(3), guard_skip_line) && !debug_at(4) && same(line_at(4), deferred_skipped));
    scenario = "crouch guard: the step's cover line has the bool down and isCrouched 0 at both ends";
    (void)run_until_complete(enter_complete_detour, &enter, 16, 5000);
    CHECK(strstr(last_line(), "shot_timing cover ") && strstr(last_line(), " param.combatCrouch=0->0 ") && strstr(last_line(), " code.isCrouched=0->0"));
    scenario = "crouch guard: the skipped Crouch isn't a write: with the bool then forced up, the next step's mismatch line names "
               "AdjustToCover's Uncrouch as the last write";
    param(ID_COMBAT_CROUCH, true);
    wait_ms(100);
    cover_step();
    CHECK(strstr(last_line(), "shot_timing crouchmismatch ") && strstr(last_line(), " lastWrite=Uncrouch lastWriter=Mob.SetUncrouched ") &&
          strstr(last_line(), " scheduledBy=none uncrouchedInside=none lastUncrouch=Mob.AdjustToCover "));
    scenario = "crouch guard: the skipped Crouch took its schedule: a second deferred Crouch, with the character crouched again, takes none";
    reset_crouch_world();
    guard_registered();
    crouch_then_controller_in_cover();
    from(RET_CROUCH_ACTIVATE, set_crouched_detour, &pc);
    from(RET_DELEGATE, anim_crouch_detour, &anim);
    CHECK(debug_at(logs - 1) && strstr(last_line(), " call=Crouch caller=delegate scheduledMs=none scheduledBy=none uncrouchedInside=none ") &&
          ends_with(last_line(), " isCrouched=1 param.combatCrouch=1->1 param.crouch=0->0 skipped=0"));
    scenario = "crouch guard: at LogLevel info the guard's line and the skipped crouchbool line are the lines written";
    reset_crouch_world();
    guard_registered();
    debug_on = 0;
    crouch_then_controller_in_cover();
    CHECK(logs == 2 && same(line_at(0), guard_skip_line) && same(line_at(1), deferred_skipped) && !combat_crouch_up());

    scenario = "crouch guard: the host's order, the deferred Crouch while the character is still crouched: it runs as before, and AdjustToCover's "
               "uncrouch after it puts the bool down";
    reset_crouch_world();
    guard_registered();
    from(RET_CROUCH_ACTIVATE, set_crouched_detour, &pc);
    in_fight_on_square(&pc);
    AT(void *, pc, G_MOB_SQUARE) = NULL;
    on_cover_square = true;
    logs = 0;
    control_from(RET_ON_LOAD_CONTROLLER, &anim, false);
    CHECK(strstr(last_line(), " square=0->0 isCrouched=1->1 ") && strstr(last_line(), " deferredCrouch=1 uncrouchedInside=0 adjusted=0 "));
    wait_ms(32);
    run_deferred(&anim);
    CHECK(bool_calls == 2 && combat_crouch_up() && debug_at(logs - 1) && strstr(last_line(), " call=Crouch caller=delegate scheduledMs=32 ") &&
          ends_with(last_line(), " inCombat=1 isCrouched=1 param.combatCrouch=1->1 param.crouch=0->0 skipped=0"));
    wait_ms(12);
    AT(void *, pc, G_MOB_SQUARE) = &square_obj;
    from(RET_ADJUST_TO_COVER, set_uncrouched_detour, &pc);
    wait_ms(500);
    cover_step();
    CHECK(bool_calls == 3 && !combat_crouch_up() && lines_with("crouchmismatch") == 0 && lines_with("deferred_crouch_guard:") == 0 && dcg_skipped == 0);

    scenario = "crouch guard: SetCrouched's Crouch runs as before, and so does a Crouch from it or from an unlisted caller with isCrouched read 0";
    reset_crouch_world();
    guard_registered();
    logs = 0;
    from(RET_CROUCH_ACTIVATE, set_crouched_detour, &pc);
    CHECK(bool_calls == 1 && combat_crouch_up() && strstr(line_at(0), " call=Crouch caller=Mob.SetCrouched ") &&
          ends_with(line_at(0), " isCrouched=1 param.combatCrouch=0->1 param.crouch=0->0 skipped=0"));
    AT(bool, pc, G_MOB_IS_CROUCHED) = false;
    param(ID_COMBAT_CROUCH, false);
    from(RET_SET_CROUCHED_CROUCH, anim_crouch_detour, &anim);
    CHECK(bool_calls == 2 && combat_crouch_up() && !debug_at(logs - 1) && ends_with(last_line(), " isCrouched=0 param.combatCrouch=0->1 param.crouch=0->0 skipped=0"));
    param(ID_COMBAT_CROUCH, false);
    from(0x1234567u, anim_crouch_detour, &anim);
    CHECK(bool_calls == 3 && combat_crouch_up() && dcg_skipped == 0 && lines_with("deferred_crouch_guard:") == 0 && ends_with(last_line(), " skipped=0"));

    scenario = "crouch guard: with shot_timing inactive, or its observer never registered, the deferred Crouch is still skipped and the guard writes its line";
    reset_crouch_world();
    guard_registered();
    active = 0;
    crouch_then_controller_in_cover();
    CHECK(bool_calls == 2 && !combat_crouch_up() && logs == 1 && same(line_at(0), guard_skip_line));
    reset_crouch_world();
    guard_registered();
    (void)wl3_anim_crouch_set_observer(NULL);
    crouch_then_controller_in_cover();
    CHECK(bool_calls == 2 && !combat_crouch_up() && lines_with(guard_skip_line) == 1 && lines_with(" call=Crouch caller=delegate ") == 0 &&
          lines_with("crouchmismatch") == 0);

    scenario = "crouch guard: with the guard's feature inactive, or no guard registered (its offset check failed, so its post_init never ran), the "
               "probe logs the base game's race";
    reset_crouch_world();
    guard_registered();
    guard_active = 0;
    crouch_then_controller_in_cover();
    CHECK(bool_calls == 3 && combat_crouch_up() && logs == 5 && same(line_at(3), deferred_after_adjust) && same(line_at(4), mismatch_after_adjust) &&
          lines_with("deferred_crouch_guard:") == 0);
    reset_crouch_world();
    CHECK(anim_crouch_guard_slot == NULL);
    crouch_then_controller_in_cover();
    CHECK(bool_calls == 3 && combat_crouch_up() && logs == 5 && same(line_at(3), deferred_after_adjust) && same(line_at(4), mismatch_after_adjust));

    scenario = "crouch guard: anim_crouch_api inactive: every Crouch runs with its own argument, past both slots";
    reset_crouch_world();
    guard_registered();
    api_active = 0;
    crouch_then_controller_in_cover();
    CHECK(bool_calls == 3 && combat_crouch_up() && bool_got == &anim && lines_with(" call=Crouch ") == 0 && lines_with("deferred_crouch_guard:") == 0);
}

/* ---- the image ---- */
typedef struct {
    uint32_t va, size, raw;
} section;
static unsigned char *image;
static size_t image_size;
static section sections[32];
static unsigned section_count;
static bool code_section(const unsigned char *s) { return !memcmp(s, ".text", 5) || !memcmp(s, "il2cpp", 6); }
static bool load_image(const char *path) {
    FILE *f = NULL;
    uint32_t pe, count, optional;
    if (fopen_s(&f, path, "rb") || !f) return false;
    _fseeki64(f, 0, SEEK_END);
    image_size = (size_t)_ftelli64(f);
    _fseeki64(f, 0, SEEK_SET);
    image = malloc(image_size);
    if (!image || fread(image, 1, image_size, f) != image_size) {
        fclose(f);
        return false;
    }
    fclose(f);
    pe = *(uint32_t *)(image + 0x3c);
    count = *(uint16_t *)(image + pe + 6);
    optional = *(uint16_t *)(image + pe + 20);
    for (uint32_t i = 0; i < count && section_count < 32; i++) {
        unsigned char *s = image + pe + 24 + optional + 40 * i;
        if (!code_section(s)) continue;
        sections[section_count].va = *(uint32_t *)(s + 12);
        sections[section_count].size = *(uint32_t *)(s + 16);
        sections[section_count].raw = *(uint32_t *)(s + 20);
        ++section_count;
    }
    return section_count > 0;
}
static const unsigned char *at_rva(uint32_t rva, size_t n) {
    for (unsigned i = 0; i < section_count; ++i)
        if (rva >= sections[i].va && rva + n <= sections[i].va + sections[i].size) return image + sections[i].raw + (rva - sections[i].va);
    return NULL;
}
static unsigned matches(const unsigned char *window, size_t n) {
    unsigned found = 0;
    for (unsigned i = 0; i < section_count; ++i) {
        const unsigned char *code = image + sections[i].raw;
        for (uint32_t at = 0; at + n <= sections[i].size; ++at)
            if (code[at] == window[0] && !memcmp(code + at, window, n)) ++found;
    }
    return found;
}
static bool bytes_at(uint32_t rva, const char *expected, size_t n) {
    const unsigned char *code = at_rva(rva, n);
    return code && !memcmp(code, expected, n);
}
static bool call_to(uint32_t rva, uint32_t target) {
    const unsigned char *code = at_rva(rva, 5);
    return code && code[0] == 0xE8 && rva + 5u + (uint32_t) * (const int32_t *)(code + 1) == target;
}
/* Every E8/E9 rel32 whose target is target, in the code sections: a byte scan, so a match inside another instruction
 * counts too, and the row table must hold every one. */
static unsigned branches_to(uint32_t target, uint32_t *out, unsigned char *opcode, unsigned capacity) {
    unsigned n = 0;
    for (unsigned i = 0; i < section_count; ++i) {
        const unsigned char *code = image + sections[i].raw;
        for (uint32_t at = 0; at + 5 <= sections[i].size; ++at)
            if ((code[at] == 0xE8 || code[at] == 0xE9) && sections[i].va + at + 5u + (uint32_t) * (const int32_t *)(code + at + 1) == target) {
                if (n < capacity) {
                    out[n] = sections[i].va + at;
                    opcode[n] = code[at];
                }
                ++n;
            }
    }
    return n;
}
/* Every 4 bytes that, read as a RIP-relative displacement ending its instruction, address target. */
static unsigned rip_refs_to(uint32_t target, uint32_t *first) {
    unsigned n = 0;
    for (unsigned i = 0; i < section_count; ++i) {
        const unsigned char *code = image + sections[i].raw;
        for (uint32_t at = 0; at + 4 <= sections[i].size; ++at)
            if (sections[i].va + at + 4u + (uint32_t) * (const int32_t *)(code + at) == target && n++ == 0 && first) *first = sections[i].va + at;
    }
    return n;
}
static bool crouch_row_is(wl3_shot_crouch_target target, uint32_t site) {
    for (size_t i = 0; i < wl3_shot_crouch_row_count; ++i)
        if (wl3_shot_crouch_rows[i].target == target && wl3_shot_crouch_rows[i].site == site) return true;
    return false;
}
#define METHOD_CROUCH_RVA 0x3C75BB0u
static void test_crouch_image(void) {
    const wl3_site *s = &patches[0].site;
    const unsigned char *bytes = at_rva(s->rva, s->length);
    uint32_t sites[64], first = 0;
    unsigned char ops[64];
    unsigned n;
    scenario = "image: the deferred Crouch's call window, its call into CallAfterRealTimeSeconds, and the image's only reference to Crouch's MethodInfo";
    CHECK(bytes && !memcmp(bytes, s->expected, s->length) && matches(s->expected, s->length) == 1);
    CHECK(patches[0].kind == WL3_CALL && patches[0].offset == 14 && patches[0].length == 5 && s->fixup_count == 1 && call_to(s->rva + 14u, CALL_AFTER_RVA));
    CHECK(bytes_at(0xABE2BF, "\x4c\x8b\x05", 3) && rip_refs_to(METHOD_CROUCH_RVA, &first) == 1 && first == 0xABE2C2u);
    CHECK(bytes_at(0xABE2CF, "\x48\x8b\xf0", 3) && bytes_at(0xABE308, "\x48\x8b\xce", 3));
    scenario = "image: every call and jump into the five crouch targets is a row of its target, and every row is a call into it";
    for (int t = 0; t < WL3_SHOT_CROUCH_TARGETS; ++t) {
        unsigned rows = 0;
        n = branches_to(wl3_shot_crouch_target_rva[t], sites, ops, 64);
        CHECK(n > 0 && n <= 64);
        for (unsigned i = 0; i < n && i < 64; ++i) {
            if (!crouch_row_is((wl3_shot_crouch_target)t, sites[i]) || ops[i] != 0xE8)
                printf("  unlisted %s into 0x%X at 0x%X\n", ops[i] == 0xE9 ? "jump" : "call", wl3_shot_crouch_target_rva[t], sites[i]);
            CHECK(crouch_row_is((wl3_shot_crouch_target)t, sites[i]) && ops[i] == 0xE8);
        }
        for (size_t i = 0; i < wl3_shot_crouch_row_count; ++i)
            if ((int)wl3_shot_crouch_rows[i].target == t) {
                ++rows;
                CHECK(call_to(wl3_shot_crouch_rows[i].site, wl3_shot_crouch_target_rva[t]));
            }
        CHECK(rows == n);
    }
}
static void test_image(const char *path) {
    unsigned found;
    scenario = "image";
    if (!path) {
        printf("SKIP shot_timing image checks: no GameAssembly.dll given\n");
        return;
    }
    if (!load_image(path)) {
        printf("FAIL shot_timing: cannot read %s\n", path);
        ++errors;
        return;
    }
    for (size_t i = 0; i < WL3_COUNT(hooks); ++i) {
        const wl3_site *s = &hooks[i].site;
        const unsigned char *bytes = at_rva(s->rva, s->length);
        CHECK(s->length >= 24 && !s->mask && !s->fixup_count && (hooks[i].stolen == 5 || hooks[i].stolen == 6 || hooks[i].stolen == 8));
        CHECK(bytes && !memcmp(bytes, s->expected, s->length));
        found = matches(s->expected, s->length);
        if (found != 1) printf("  %s: found %u times\n", s->name, found);
        CHECK(found == 1);
    }
    CHECK(at_rva(0xEAE796, 5) && at_rva(0xEAE796, 5)[0] == 0xE8 && 0xEAE796u + 5u + *(const int32_t *)(at_rva(0xEAE796, 5) + 1) == 0x81D710u);
    CHECK(at_rva(0xEAE7ED, 5) && at_rva(0xEAE7ED, 5)[0] == 0xE8 && 0xEAE7EDu + 5u + *(const int32_t *)(at_rva(0xEAE7ED, 5) + 1) == 0x81D710u);
    CHECK(at_rva(0xEAC99D, 6) && !memcmp(at_rva(0xEAC99D, 6), "\x89\x8b\x0c\x01\x00\x00", 6));
    scenario = "image: AnimatorStateInfo's getters read the boxed +0x10 (shortNameHash) and +0x1C (normalizedTime)";
    CHECK(bytes_at(0x193900, "\x66\x90\x8b\x41\x10\xc3", 6) && bytes_at(0x22EBE0, "\x66\x90\xf3\x0f\x10\x41\x1c\xc3", 8));
    scenario = "image: the look-at invoker reads a Vector3 (three 4-byte ReadSingle) and four ReadBoolean (a byte, true as 1), the third "
               "into esi, then inlines the body's test: blockedByDoingAction and combatActionState 3 skip the rest";
    CHECK(call_to(0x93E8B7, 0x1F6C960) && call_to(0x93E8D1, 0x1F6AF70) && call_to(0x93E8DF, 0x1F6AF70) && call_to(0x93E8ED, 0x1F6AF70) &&
          call_to(0x93E8FA, 0x1F6AF70) && bytes_at(0x93E8F7, "\x0f\xb6\xf0", 3));
    CHECK(call_to(0x1F6C97F, 0x1F6C540) && call_to(0x1F6C98C, 0x1F6C540) && call_to(0x1F6C999, 0x1F6C540));
    CHECK(call_to(0x1F6C562, 0x1D591F0) && call_to(0x1F6C575, 0x1D591F0) && call_to(0x1F6C588, 0x1D591F0) && call_to(0x1F6C59B, 0x1D591F0));
    CHECK(call_to(0x1F6AF7F, 0x1D591F0) && bytes_at(0x1F6AF84, "\x3c\x01\x0f\x94\xc0", 5));
    CHECK(bytes_at(0x93E98C, "\x40\x84\xf6\x74\x16\x48\x8b\x41\x30\x48\x85\xc0\x0f\x84\xea\x00\x00\x00\x83\xb8\x20\x01\x00\x00\x03\x74\x77", 27));
    test_crouch_image();
    free(image);
    printf("PASS shot_timing image: the eleven hook windows and the deferred Crouch's call window match the image byte for byte and each is found "
           "once in its code; AIAction_Attack.Attack's two calls reach Mob.ExecuteAttack's entry; Activate stores activationTime at 0x180EAC99D; "
           "AnimatorStateInfo's getters read the boxed +0x10 and +0x1C; the look-at invoker's arguments put blockedByDoingAction at byte 14 and its "
           "inlined body skips a blocked look-at at combatActionState 3; the redirected call is CallAfterRealTimeSeconds and the image's one "
           "reference to Crouch's MethodInfo is before it; every call into SetCrouched, SetUncrouched, Crouch, Uncrouch and SetAnimationController "
           "is a caller row\n");
}

int main(int argc, char **argv) {
    setvbuf(stdout, NULL, _IONBF, 0);
    test_rules();
    test_probe_rules();
    test_limits();
    test_cover_table();
    test_attack_table();
    test_lines();
    test_cover_detours();
    test_attack_detours();
    test_rate();
    test_post();
    test_probe_detours();
    test_aimready();
    test_step_closing();
    test_look();
    test_probe_post();
    test_crouch_rules();
    test_crouch_table();
    test_crouch_lines();
    test_crouch_detours();
    test_crouch_sequence();
    test_crouch_limits();
    test_crouch_mismatch();
    test_crouch_reads();
    test_crouch_rpc();
    test_crouch_post();
    test_crouch_guard();
    test_image(argc > 1 ? argv[1] : NULL);
    if (errors) {
        printf("shot_timing tests: %d failures of %d checks\n", errors, checks);
        return 1;
    }
    printf("PASS shot_timing (%d checks)\n", checks);
    return 0;
}
