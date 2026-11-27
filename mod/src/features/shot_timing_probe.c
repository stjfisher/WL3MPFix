#include "shot_timing_probe.h"
#include "../core/il2cpp.h"
#include "ui_api.h"
#include <string.h>

#define F(t, p, o) (*(t *)((unsigned char *)(p) + (o)))
#define MOB_ANIM 0xC0u
#define MOB_ZONE 0x88u
#define MOB_FX 0xC8u
#define MOB_ACTION_STATE 0x120u
#define MOB_SQUARE 0x128u
#define MOB_IN_COVER 0x138u
#define MOB_IS_CROUCHED 0x228u
#define ANIM_PARAMS 0x18u
#define ANIM_DIRECTION 0x28u
#define ANIM_HIGH_COVER 0x2Cu
#define ANIM_CROUCH 0x2Du
#define ANIM_MOB 0x50u
#define ANIM_ANIMATOR 0x60u
#define PARAM_AIM 0x24u
#define PARAM_COVER_BACK_READY 0x4Cu
#define PARAM_COVER_DIRECTION 0x50u
#define PARAM_COVER_READY 0x58u
#define PARAM_CROUCH 0x5Cu
#define PARAM_COMBAT_CROUCH 0x60u
#define PARAM_HIGH_COVER 0x9Cu
#define PARAM_RELOAD 0xBCu
#define RESULT_AIM 0x28u
#define READY_STATE 0x18u
#define READY_MOB 0x20u
#define READER_BUFFER 0x10u
#define BUFFER_BYTES 0x10u
#define BUFFER_POS 0x18u
#define ARRAY_LENGTH 0x18u
#define ARRAY_DATA 0x20u
#define STATE_HASH 0x0u
#define STATE_TIME 0xCu
#define MAX_RENDERERS 64u

static const wl3_offset_check probe_offsets[] = {
    {"", "Mob", "animManager", MOB_ANIM},
    {"", "Mob", "combatZone", MOB_ZONE},
    {"", "Mob", "mobFx", MOB_FX},
    {"", "Mob", "combatActionState", MOB_ACTION_STATE},
    {"", "Mob", "currentSquare", MOB_SQUARE},
    {"", "Mob", "inCover", MOB_IN_COVER},
    {"", "Mob", "isCrouched", MOB_IS_CROUCHED},
    {"", "MobAnimManager", "animParams", ANIM_PARAMS},
    {"", "MobAnimManager", "coverDirection", ANIM_DIRECTION},
    {"", "MobAnimManager", "highCover", ANIM_HIGH_COVER},
    {"", "MobAnimManager", "crouch", ANIM_CROUCH},
    {"", "MobAnimManager", "mob", ANIM_MOB},
    {"", "MobAnimManager", "animator", ANIM_ANIMATOR},
    {"", "AnimatorParameterManager", "aim", PARAM_AIM},
    {"", "AnimatorParameterManager", "coverBackReady", PARAM_COVER_BACK_READY},
    {"", "AnimatorParameterManager", "coverDirection", PARAM_COVER_DIRECTION},
    {"", "AnimatorParameterManager", "coverReady", PARAM_COVER_READY},
    {"", "AnimatorParameterManager", "crouch", PARAM_CROUCH},
    {"", "AnimatorParameterManager", "combatCrouch", PARAM_COMBAT_CROUCH},
    {"", "AnimatorParameterManager", "highCover", PARAM_HIGH_COVER},
    {"", "AnimatorParameterManager", "reload", PARAM_RELOAD},
    {"", "AttackResult", "aimPosition", RESULT_AIM},
    {"", "SetReadyStateMachine", "readyState", READY_STATE},
    {"", "SetReadyStateMachine", "mob", READY_MOB},
    {"UnityEngine.Networking", "NetworkReader", "m_buf", READER_BUFFER},
    {"UnityEngine.Networking", "NetBuffer", "m_Buffer", BUFFER_BYTES},
    {"UnityEngine.Networking", "NetBuffer", "m_Pos", BUFFER_POS},
};
/* STATE_HASH and STATE_TIME have no runtime check: for a value type's fields the runtime reports offsets in the boxed
 * layout (unverified), not the unboxed ones read here. Their evidence is the getters' code, get_shortNameHash (0x193900)
 * and get_normalizedTime (0x22EBE0) reading the boxed +0x10 and +0x1C, which test_shot_timing checks in the image. */
static const unsigned param_ids[WL3_SHOT_PARAMS] = {
    [WL3_SHOT_PARAM_COVER_READY] = PARAM_COVER_READY, [WL3_SHOT_PARAM_COVER_BACK_READY] = PARAM_COVER_BACK_READY,
    [WL3_SHOT_PARAM_HIGH_COVER] = PARAM_HIGH_COVER,   [WL3_SHOT_PARAM_CROUCH] = PARAM_CROUCH,
    [WL3_SHOT_PARAM_COMBAT_CROUCH] = PARAM_COMBAT_CROUCH, [WL3_SHOT_PARAM_RELOAD] = PARAM_RELOAD,
};
static bool fields_ok;
static const MethodInfo *cull_m, *layers_m, *state_m, *transition_m, *bool_m, *float_m, *renderers_m, *visible_m, *angle_m;

void wl3_shot_probe_bind(void) {
    Il2CppClass *animator = wl3_class("UnityEngine", "Animator");
    bool all;
    cull_m = wl3_ui_method_rva(animator, "get_cullingMode", 0x2AB9DF0);
    layers_m = wl3_ui_method_rva(animator, "get_layerCount", 0x2ABA2E0);
    state_m = wl3_ui_method_rva(animator, "GetCurrentAnimatorStateInfo", 0x2AB6FB0);
    transition_m = wl3_ui_method_rva(animator, "IsInTransition", 0x2AB8040);
    bool_m = wl3_ui_method_rva(animator, "GetBool", 0x2AB6DE0);
    float_m = wl3_ui_method_rva(animator, "GetFloat", 0x2AB70E0);
    renderers_m = wl3_ui_method_rva(wl3_class("", "MobFX"), "GetLoadedRenderers", 0xAD37B0);
    visible_m = wl3_ui_method_rva(wl3_class("UnityEngine", "Renderer"), "get_isVisible", 0x2556E30);
    angle_m = wl3_ui_method_rva(wl3_class("", "Mob"), "AngleToTarget", 0x811530);
    fields_ok = wl3_check_offsets(probe_offsets, WL3_COUNT(probe_offsets)) != 0;
    all = fields_ok && cull_m && layers_m && state_m && transition_m && bool_m && float_m && renderers_m && visible_m && angle_m;
    if (!all)
        wl3_log("shot_timing probe: some reads didn't bind, and their fields read ? (fields=%d Animator.get_cullingMode=%d get_layerCount=%d "
                "GetCurrentAnimatorStateInfo=%d IsInTransition=%d GetBool=%d GetFloat=%d MobFX.GetLoadedRenderers=%d Renderer.get_isVisible=%d "
                "Mob.AngleToTarget=%d)",
                fields_ok, cull_m != NULL, layers_m != NULL, state_m != NULL, transition_m != NULL, bool_m != NULL, float_m != NULL, renderers_m != NULL,
                visible_m != NULL, angle_m != NULL);
}
bool wl3_shot_probe_fields_bound(void) { return fields_ok; }

static void *call(const MethodInfo *m, void *self, void **args) {
    void *out = NULL;
    return m && self && wl3_ui_invoke_quiet(m, self, args, &out) ? out : NULL;
}
static int int_of(void *boxed) {
    int *p = wl3_ui_unbox(boxed);
    return p ? *p : -1;
}
static int bool_of(void *boxed) {
    bool *p = wl3_ui_unbox(boxed);
    return p ? *p : -1;
}
static wl3_shot_float float_of(void *boxed) {
    float *p = wl3_ui_unbox(boxed);
    wl3_shot_float f = {p != NULL, p ? *p : 0.0f};
    return f;
}
static void *manager_of(void *mob) { return fields_ok && mob ? F(void *, mob, MOB_ANIM) : NULL; }

static void read_layers(void *animator, wl3_shot_anim *out) {
    out->layer_count = int_of(call(layers_m, animator, NULL));
    for (int i = 0; i < out->layer_count && i < (int)WL3_SHOT_LAYERS; ++i) {
        void *args[1] = {&i};
        unsigned char *info = wl3_ui_unbox(call(state_m, animator, args));
        int32_t hash;
        float time;
        int transition;
        if (!info) continue;
        hash = F(int32_t, info, STATE_HASH);
        time = F(float, info, STATE_TIME);
        if ((transition = bool_of(call(transition_m, animator, args))) < 0) continue;
        out->layer[i].known = true;
        out->layer[i].short_name_hash = hash;
        out->layer[i].normalized_time = time;
        out->layer[i].transition = transition != 0;
    }
}
static void read_params(void *animator, void *params, wl3_shot_anim *out) {
    int id;
    void *args[1] = {&id};
    for (unsigned p = 0; p < WL3_SHOT_PARAMS; ++p) {
        id = F(int, params, param_ids[p]);
        out->param[p] = bool_of(call(bool_m, animator, args));
    }
    id = F(int, params, PARAM_COVER_DIRECTION);
    out->param_cover_direction = float_of(call(float_m, animator, args));
}
void wl3_shot_probe_pose(void *mob, wl3_shot_anim *out) {
    void *manager = manager_of(mob), *animator;
    wl3_shot_anim_unread(out);
    if (!manager) return;
    out->code_high_cover = F(bool, manager, ANIM_HIGH_COVER);
    out->code_crouch = F(bool, manager, ANIM_CROUCH);
    out->code_cover_direction.known = true;
    out->code_cover_direction.value = F(float, manager, ANIM_DIRECTION);
    out->code_is_crouched = F(bool, mob, MOB_IS_CROUCHED);
    if ((animator = F(void *, manager, ANIM_ANIMATOR)) != NULL) read_layers(animator, out);
}
void wl3_shot_probe_anim(void *mob, wl3_shot_anim *out) {
    void *manager = manager_of(mob), *animator, *params;
    wl3_shot_probe_pose(mob, out);
    if (manager && (animator = F(void *, manager, ANIM_ANIMATOR)) != NULL && (params = F(void *, manager, ANIM_PARAMS)) != NULL)
        read_params(animator, params, out);
}

void wl3_shot_probe_view(void *mob, int *cull, int *visible, int *renderers) {
    void *manager = manager_of(mob), *fx, *array;
    uint32_t root;
    size_t n;
    *cull = *visible = *renderers = -1;
    if (!manager) return;
    *cull = int_of(call(cull_m, F(void *, manager, ANIM_ANIMATOR), NULL));
    if (!(fx = F(void *, mob, MOB_FX)) || !(array = call(renderers_m, fx, NULL)) || (n = F(size_t, array, ARRAY_LENGTH)) > MAX_RENDERERS) return;
    root = wl3_gc_handle(array, 0);
    *visible = *renderers = 0;
    for (size_t i = 0; i < n; ++i) {
        void *renderer = F(void *, array, ARRAY_DATA + i * sizeof(void *));
        int seen;
        if (!renderer) continue;
        ++*renderers;
        if ((seen = bool_of(call(visible_m, renderer, NULL))) < 0) {
            *visible = -1;
            break;
        }
        *visible += seen;
    }
    wl3_gc_free(root);
}

wl3_shot_float wl3_shot_probe_facing(void *mob, void *attack_result) {
    wl3_shot_float none = {false, 0.0f};
    float aim[3];
    void *args[1] = {aim};
    if (!fields_ok || !mob || !attack_result) return none;
    memcpy(aim, (unsigned char *)attack_result + RESULT_AIM, sizeof(aim));
    return float_of(call(angle_m, mob, args));
}
wl3_shot_float wl3_shot_probe_aim_param(void *mob) {
    wl3_shot_float none = {false, 0.0f};
    void *manager = manager_of(mob), *params;
    int id;
    void *args[1] = {&id};
    if (!manager || !(params = F(void *, manager, ANIM_PARAMS))) return none;
    id = F(int, params, PARAM_AIM);
    return float_of(call(float_m, F(void *, manager, ANIM_ANIMATOR), args));
}
int wl3_shot_probe_manager_param(void *manager, wl3_shot_param param) {
    void *animator, *params;
    int id;
    void *args[1] = {&id};
    if (!fields_ok || !manager || !(animator = F(void *, manager, ANIM_ANIMATOR)) || !(params = F(void *, manager, ANIM_PARAMS))) return -1;
    id = F(int, params, param_ids[param]);
    return bool_of(call(bool_m, animator, args));
}
int wl3_shot_probe_param(void *mob, wl3_shot_param param) { return wl3_shot_probe_manager_param(manager_of(mob), param); }
void *wl3_shot_probe_manager_mob(void *manager) { return fields_ok && manager ? F(void *, manager, ANIM_MOB) : NULL; }
int wl3_shot_probe_is_crouched(void *mob) { return fields_ok && mob ? F(bool, mob, MOB_IS_CROUCHED) : -1; }
int wl3_shot_probe_has_zone(void *mob) { return fields_ok && mob ? F(void *, mob, MOB_ZONE) != NULL : -1; }
int wl3_shot_probe_has_square(void *mob) { return fields_ok && mob ? F(void *, mob, MOB_SQUARE) != NULL : -1; }
int wl3_shot_probe_in_cover(void *mob) { return fields_ok && mob ? F(bool, mob, MOB_IN_COVER) : -1; }
int wl3_shot_probe_action_state(void *mob) { return fields_ok && mob ? F(int, mob, MOB_ACTION_STATE) : -1; }

int wl3_shot_probe_look_blocked(void *reader) {
    void *buffer, *bytes;
    if (!fields_ok || !reader || !(buffer = F(void *, reader, READER_BUFFER)) || !(bytes = F(void *, buffer, BUFFER_BYTES))) return -1;
    return wl3_shot_look_blocked((const unsigned char *)bytes + ARRAY_DATA, F(size_t, bytes, ARRAY_LENGTH), F(uint32_t, buffer, BUFFER_POS));
}

int wl3_shot_probe_ready_state(void *behaviour) { return fields_ok && behaviour ? F(int, behaviour, READY_STATE) : -1; }
void *wl3_shot_probe_ready_mob(void *behaviour) { return fields_ok && behaviour ? F(void *, behaviour, READY_MOB) : NULL; }
