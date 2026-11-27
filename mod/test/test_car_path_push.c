/* car_path_push: the real CommandPath detour and get_IsServer redirect driven through a model of the base game's
 * AIBehaviour_Base.CommandPath (0xEC1D50), with fakes for CommandMove, MobNetworkNavMeshAgent.Warp and
 * Mob.SetCurrentSquareToPosition that do what their decompiles do; post_init against fake metadata; and, with the DLL,
 * the two windows and the branch the redirect sits on against the image's bytes.
 * Usage: test_car_path_push [GameAssembly.dll] */
#include "../src/features/car_path_push_logic.c"
#include "../src/features/car_path_push.c"
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>

static const char *scenario = "";
static int errors, checks;
#define CHECK(x)                                                                                                         \
    do {                                                                                                                 \
        ++checks;                                                                                                        \
        if (!(x)) {                                                                                                      \
            printf("FAIL car_path_push %s: %s (line %d)\n", scenario, #x, __LINE__);                                     \
            ++errors;                                                                                                    \
        }                                                                                                                \
    } while (0)

static int active = 1, local_test = 1, logs;
static wl3_config config = {3, 1, 1, 0};
static char last_line[1024], lines[16][1024];
int wl3_feature_active(const wl3_feature *f) {
    (void)f;
    return active;
}
int wl3_local_test(void) { return local_test; }
const wl3_config *wl3_settings(void) { return &config; }
void wl3_log(const char *fmt, ...) {
    va_list a;
    va_start(a, fmt);
    vsnprintf(last_line, sizeof(last_line), fmt, a);
    va_end(a);
    memcpy(lines[logs++ % 16], last_line, sizeof(last_line));
}
void *wl3_ui_unbox(void *o) { return o; }

typedef struct fobj {
    unsigned char raw[0x300];
    Il2CppClass *klass;
    uint32_t net;
    float pos[3], last_known[3], square_at[3];
    bool can_move, enabled, has_square;
    int finished_moving;
    struct fobj *owner;
} fobj;
#define K(name) ((Il2CppClass *)&name)
#define M(name) ((const MethodInfo *)&name)
static char k_npc, k_pc, k_car, k_move, k_path, k_base, k_mob, k_utils, k_agent, k_behaviour, k_component, k_transform, k_aib, k_unity_behaviour;
static char m_path, m_server, m_move, m_warp, m_square, m_netid, m_transform, m_position, m_able, m_npc_able, m_enable;
static fobj ai, mob, transform, agent, navagent, zone, list, array, actions[8];
static int used_actions;
static const bool always = true;
static const float here[3] = {-88.5f, 36.0f, 40.5f}, there[3] = {-88.5f, 36.0f, 39.0f}, further[3] = {-87.0f, 36.0f, 39.0f};

static Il2CppClass *fake_class_of(Il2CppObject *o) { return ((fobj *)o)->klass; }
static bool fake_assignable(Il2CppClass *k, Il2CppClass *c) { return k == c || (k == K(k_pc) && c == K(k_car)); }
static const MethodInfo *fake_virtual_of(Il2CppObject *o, const MethodInfo *m) {
    return m == M(m_able) && ((fobj *)o)->klass == K(k_npc) ? M(m_npc_able) : m;
}

static void clear_actions(fobj *a) { F(int, F(fobj *, a, AIB_ACTIONS), LIST_SIZE) = 0; }
static fobj *queue(fobj *a, Il2CppClass *klass, const float to[3]) {
    fobj *l = F(fobj *, a, AIB_ACTIONS), *act = &actions[used_actions++ % 8];
    int n = F(int, l, LIST_SIZE);
    memset(act, 0, sizeof(*act));
    act->klass = klass;
    if (to) memcpy(act->raw + MOVE_DESTINATION, to, sizeof(float) * 3);
    F(fobj *, F(fobj *, l, LIST_ITEMS), ARRAY_DATA + (size_t)n * sizeof(void *)) = act;
    F(int, l, LIST_SIZE) = n + 1;
    return act;
}
static int action_count(void) { return F(int, &list, LIST_SIZE); }
static fobj *action_at(int i) { return F(fobj *, &array, ARRAY_DATA + (size_t)i * sizeof(void *)); }
static bool same(const float a[3], const float b[3]) { return a[0] == b[0] && a[1] == b[1] && a[2] == b[2]; }

static struct {
    int moves, warps, squares, nets, enables;
    float move_to[3], delay, analog_value;
    uint64_t on_started, on_finished;
    bool sprint, warp_on_failure, freeform, analog, from_input;
} seen;
static bool server, move_raises, off_mesh, square_fails, rogue_ask, nest_once, netid_fails, position_unread_after_warp;
/* An action a cleared action's completion callback queued, which CommandPath's Clear() then leaves in the list. */
static enum { LEFT_NONE, LEFT_MOVE_ELSEWHERE, LEFT_OTHER_AT_DESTINATION } callback_left;
static enum { WARP_RETURNS, WARP_RAISES_BEFORE_MOVING, WARP_RAISES_AFTER_MOVING } warp_ends;
static enum { LIST_WHOLE, LIST_TORN, LIST_WITHOUT_ITEMS } list_after_move;
static int search_nodes, base_paths, grid_warps, server_asks, bad_searches, unknown_invokes;

static void finished_moving(fobj *m) {
    memcpy(m->last_known, m->pos, sizeof(m->pos));
    ++m->finished_moving;
}
/* Only Npc and Car override Mob.IsAbleToMove, which returns true; a vehicle never reaches the walk. */
static bool able_to_move(const fobj *m) { return m->klass == K(k_npc) ? m->can_move : true; }
/* AIBehaviour_Base.CommandMove (0xEC10E0), as re/out/t102rev_move.c gives it. */
static int fake_command_move(fobj *a, void **args) {
    fobj *m = F(fobj *, a, AIB_MOB), *ag;
    ++seen.moves;
    memcpy(seen.move_to, args[0], sizeof(seen.move_to));
    seen.sprint = *(bool *)args[1];
    seen.warp_on_failure = *(bool *)args[2];
    seen.delay = *(float *)args[3];
    seen.freeform = *(bool *)args[4];
    seen.on_started = *(uint64_t *)args[5];
    seen.on_finished = *(uint64_t *)args[6];
    seen.analog = *(bool *)args[7];
    seen.analog_value = *(float *)args[8];
    seen.from_input = *(bool *)args[9];
    if (move_raises) return 0;
    if (!able_to_move(m)) return 1;
    ag = F(fobj *, m, MOB_AGENT);
    if (!ag || !F(void *, ag, AGENT_NAVMESH)) return 0;
    ag->enabled = true;
    clear_actions(a);
    if (F(bool, m, MOB_SKIP_NEXT_MOVE)) {
        F(bool, m, MOB_SKIP_NEXT_MOVE) = false;
        return 1;
    }
    queue(a, K(k_move), (const float *)args[0]);
    if (list_after_move == LIST_TORN) F(size_t, &array, ARRAY_LENGTH) = 0;
    if (list_after_move == LIST_WITHOUT_ITEMS) F(fobj *, &list, LIST_ITEMS) = NULL;
    return 1;
}
/* MobNetworkNavMeshAgent.Warp (0x1039BF0), as re/out/s9sq_b.c gives it. */
static int fake_agent_warp(fobj *ag, void **args) {
    ++seen.warps;
    if (warp_ends == WARP_RAISES_BEFORE_MOVING) return 0;
    if (!F(void *, ag, AGENT_NAVMESH)) return 0;
    if (!ag->enabled) return 1;
    if (!off_mesh) memcpy(ag->owner->pos, args[0], sizeof(ag->owner->pos));
    finished_moving(ag->owner);
    return warp_ends != WARP_RAISES_AFTER_MOVING;
}
static int fake_set_square(fobj *m, void **args) {
    ++seen.squares;
    if (square_fails) return 0;
    memcpy(m->square_at, args[0], sizeof(m->square_at));
    m->has_square = true;
    return 1;
}
int wl3_ui_invoke_quiet(const MethodInfo *m, void *o, void **args, void **out) {
    fobj *f = (fobj *)o;
    if (out) *out = NULL;
    if (m == M(m_netid)) {
        ++seen.nets;
        if (netid_fails) return 0;
        *out = &f->net;
        return 1;
    }
    if (m == M(m_transform)) {
        *out = &transform;
        return f == &mob;
    }
    if (m == M(m_position)) {
        if (position_unread_after_warp && seen.warps) return 0;
        *out = f->owner->pos;
        return 1;
    }
    if (m == M(m_able) || m == M(m_npc_able)) {
        *out = (void *)(m == M(m_npc_able) ? &f->can_move : &always);
        return 1;
    }
    if (m == M(m_enable)) {
        ++seen.enables;
        f->owner->enabled = *(bool *)args[0];
        return 1;
    }
    if (m == M(m_move)) return fake_command_move(f, args);
    if (m == M(m_warp)) return fake_agent_warp(f, args);
    if (m == M(m_square)) return fake_set_square(f, args);
    ++unknown_invokes;
    return 0;
}
static bool fake_is_server(const MethodInfo *m) {
    (void)m;
    ++server_asks;
    return server;
}
void *wl3_rva(DWORD rva) { return rva == IS_SERVER_RVA ? (void *)fake_is_server : NULL; }

/* The base game's CommandPath, as far as this fix reads it. rogue_ask asks get_IsServer whatever the flag, and a null AI
 * or destination asks it too, which the binary never does; nest_once runs a free-avoidance CommandPath from inside
 * Clear(), as a cleared action's callback could. */
static void base_command_path(void *a, v3 *origin, v3 *to, bool lucky, bool free_avoidance, const MethodInfo *m) {
    fobj *mo, *z;
    (void)lucky;
    CHECK(m == M(m_path));
    ++base_paths;
    if (!a || !to) {
        (void)is_server_noted(NULL);
        return;
    }
    mo = F(fobj *, a, AIB_MOB);
    z = mo ? F(fobj *, mo, MOB_ZONE) : NULL;
    clear_actions(a);
    if (nest_once) {
        v3 inner = {further[0], further[1], further[2]};
        nest_once = false;
        command_path_detour(a, origin, &inner, false, true, m);
    }
    if (callback_left == LEFT_MOVE_ELSEWHERE) queue(a, K(k_move), further);
    if (callback_left == LEFT_OTHER_AT_DESTINATION) queue(a, K(k_path), (const float *)to);
    if (z && F(void *, z, OBJECT_NATIVE) && search_nodes >= 2) {
        queue(a, K(k_path), (const float *)to);
        return;
    }
    if (!free_avoidance && !rogue_ask) {
        ++bad_searches;
        queue(a, K(k_path), NULL);
        return;
    }
    if (!is_server_noted(NULL)) return;
    ++grid_warps;
}
static void raising_command_path(void *a, v3 *origin, v3 *to, bool lucky, bool free_avoidance, const MethodInfo *m) {
    (void)a;
    (void)origin;
    (void)to;
    (void)lucky;
    (void)free_avoidance;
    (void)m;
    RaiseException(0xE06D7363u, 0, 0, NULL);
}

static void reset(const char *name, Il2CppClass *klass) {
    scenario = name;
    memset(&ai, 0, sizeof(ai));
    memset(&mob, 0, sizeof(mob));
    memset(&transform, 0, sizeof(transform));
    memset(&agent, 0, sizeof(agent));
    memset(&navagent, 0, sizeof(navagent));
    memset(&zone, 0, sizeof(zone));
    memset(&list, 0, sizeof(list));
    memset(&array, 0, sizeof(array));
    memset(&seen, 0, sizeof(seen));
    memset(&counts, 0, sizeof(counts));
    memset(&moved_rate, 0, sizeof(moved_rate));
    memset(&left_rate, 0, sizeof(left_rate));
    memset(&bypass_rate, 0, sizeof(bypass_rate));
    used_actions = 0;
    F(fobj *, &ai, AIB_MOB) = &mob;
    F(fobj *, &ai, AIB_ACTIONS) = &list;
    F(fobj *, &list, LIST_ITEMS) = &array;
    F(size_t, &array, ARRAY_LENGTH) = 8;
    mob.klass = klass;
    mob.net = 411;
    memcpy(mob.pos, here, sizeof(mob.pos));
    memcpy(mob.last_known, here, sizeof(mob.last_known));
    mob.can_move = true;
    F(void *, &mob, OBJECT_NATIVE) = &mob;
    F(fobj *, &mob, MOB_AGENT) = &agent;
    transform.owner = &mob;
    agent.owner = &mob;
    agent.enabled = true;
    navagent.owner = &agent;
    F(fobj *, &agent, AGENT_NAVMESH) = &navagent;
    F(void *, &zone, OBJECT_NATIVE) = &zone;
    server = move_raises = off_mesh = square_fails = rogue_ask = nest_once = netid_fails = position_unread_after_warp = false;
    callback_left = LEFT_NONE;
    warp_ends = WARP_RETURNS;
    list_after_move = LIST_WHOLE;
    search_nodes = base_paths = grid_warps = server_asks = bad_searches = unknown_invokes = 0;
    active = local_test = 1;
    config.debug_hooks = 1;
    bypass = 0;
    pending = NULL;
    logs = 0;
    last_line[0] = 0;
    command_path_original = base_command_path;
    move_m = M(m_move);
    warp_m = M(m_warp);
    square_m = M(m_square);
    netid_m = M(m_netid);
    transform_m = M(m_transform);
    position_m = M(m_position);
    able_m = M(m_able);
    enable_m = M(m_enable);
    move_class = K(k_move);
    pc_class = K(k_pc);
    car_class = K(k_car);
    class_of = fake_class_of;
    assignable = fake_assignable;
    virtual_of = fake_virtual_of;
}
static void in_fight(bool fighting, int nodes) {
    F(fobj *, &mob, MOB_ZONE) = &zone;
    F(bool, &mob, MOB_IN_COMBAT) = fighting;
    search_nodes = nodes;
}
static void push_to(const float to[3]) {
    v3 origin = {here[0], here[1], here[2]}, dest = {to[0], to[1], to[2]};
    command_path_detour(&ai, &origin, &dest, false, true, M(m_path));
}
static bool walking_to(const float to[3]) {
    fobj *a = action_count() == 1 ? action_at(0) : NULL;
    return a && a->klass == K(k_move) && same((const float *)(a->raw + MOVE_DESTINATION), to) && seen.moves >= 1 && same(seen.move_to, to);
}
static bool stands_at(const float p[3]) { return same(mob.pos, p) && same(mob.last_known, p); }
static bool base_flow(int paths, int asks) { return base_paths == paths && server_asks == asks && !grid_warps && !bad_searches && !unknown_invokes; }
static bool said(const char *text) { return strstr(last_line, text) != NULL; }
static bool logged(const char *text) {
    for (int i = 0; i < logs && i < 16; ++i)
        if (strstr(lines[i], text)) return true;
    return false;
}

static wl3_cpush_copy copy(bool alive_, bool dead, wl3_cpush_kind kind, bool agent_, bool skip, bool fighting) {
    wl3_cpush_copy c = {alive_, dead, false, agent_, skip, fighting, kind};
    return c;
}
static wl3_cpush_line line_to(const float to[3]) {
    wl3_cpush_line l;
    memset(&l, 0, sizeof(l));
    memcpy(l.to, to, sizeof(l.to));
    return l;
}
static void test_rules(void) {
    static const wl3_cpush_walk sent_to_warp[] = {WL3_CPUSH_NO_WALK_DOWNED, WL3_CPUSH_NO_WALK_SKIP_FLAG, WL3_CPUSH_WALK_RAISED, WL3_CPUSH_WALK_NOT_QUEUED};
    static const wl3_cpush_walk left_untried[] = {WL3_CPUSH_NO_WALK_GONE, WL3_CPUSH_NO_WALK_DEAD, WL3_CPUSH_NO_WALK_VEHICLE, WL3_CPUSH_NO_WALK_AGENTLESS};
    static const wl3_cpush_warp failed[] = {WL3_CPUSH_WARP_UNTRIED, WL3_CPUSH_WARP_RAISED, WL3_CPUSH_NOT_LANDED, WL3_CPUSH_POSITION_UNREAD};
    wl3_cpush_copy c;
    wl3_cpush_line l = line_to(there);
    const float beside[3] = {there[0] + 2.0f * WL3_CPUSH_LANDED_U, there[1], there[2]};
    scenario = "rules: what a push tries first";
    c = copy(true, false, WL3_CPUSH_NPC, true, false, false);
    CHECK(wl3_cpush_start(&c, false, &l) == WL3_CPUSH_WALK);
    CHECK(l.walk == WL3_CPUSH_WALK_TO_TRY && l.warp == WL3_CPUSH_WARP_UNTRIED);
    CHECK(wl3_cpush_outcome_of(&l) == WL3_CPUSH_ENDS_LEFT && !wl3_cpush_walk_skipped(&l));
    c = copy(true, false, WL3_CPUSH_PC, true, false, true);
    CHECK(wl3_cpush_start(&c, false, &l) == WL3_CPUSH_WALK);
    c = copy(false, true, WL3_CPUSH_VEHICLE, false, true, true);
    CHECK(wl3_cpush_start(&c, false, &l) == WL3_CPUSH_STOP && l.walk == WL3_CPUSH_NO_WALK_GONE);
    c = copy(true, true, WL3_CPUSH_VEHICLE, false, true, true);
    CHECK(wl3_cpush_start(&c, false, &l) == WL3_CPUSH_STOP && l.walk == WL3_CPUSH_NO_WALK_DEAD);
    c = copy(true, false, WL3_CPUSH_VEHICLE, false, true, true);
    CHECK(wl3_cpush_start(&c, false, &l) == WL3_CPUSH_STOP && l.walk == WL3_CPUSH_NO_WALK_VEHICLE);
    c = copy(true, false, WL3_CPUSH_PC, false, true, true);
    CHECK(wl3_cpush_start(&c, false, &l) == WL3_CPUSH_STOP && l.walk == WL3_CPUSH_NO_WALK_AGENTLESS);
    c = copy(true, false, WL3_CPUSH_PC, true, true, false);
    c.downed = true;
    CHECK(wl3_cpush_start(&c, false, &l) == WL3_CPUSH_WARP && l.walk == WL3_CPUSH_NO_WALK_DOWNED);
    CHECK(wl3_cpush_walk_skipped(&l));
    CHECK(wl3_cpush_start(&c, true, &l) == WL3_CPUSH_STOP && l.walk == WL3_CPUSH_NO_WALK_BYPASSED);
    c.has_agent = false;
    CHECK(wl3_cpush_start(&c, false, &l) == WL3_CPUSH_STOP && l.walk == WL3_CPUSH_NO_WALK_AGENTLESS);
    c = copy(true, false, WL3_CPUSH_NPC, true, true, false);
    CHECK(wl3_cpush_start(&c, false, &l) == WL3_CPUSH_WARP && l.walk == WL3_CPUSH_NO_WALK_SKIP_FLAG);
    CHECK(wl3_cpush_walk_skipped(&l));

    scenario = "rules: the bypass leaves only a copy the fix would walk or warp";
    c = copy(true, false, WL3_CPUSH_NPC, true, false, false);
    CHECK(wl3_cpush_start(&c, true, &l) == WL3_CPUSH_STOP && l.walk == WL3_CPUSH_NO_WALK_BYPASSED);
    c.skip_next_move = true;
    CHECK(wl3_cpush_start(&c, true, &l) == WL3_CPUSH_STOP && l.walk == WL3_CPUSH_NO_WALK_BYPASSED);
    c = copy(true, true, WL3_CPUSH_NPC, true, false, false);
    CHECK(wl3_cpush_start(&c, true, &l) == WL3_CPUSH_STOP && l.walk == WL3_CPUSH_NO_WALK_DEAD);
    c = copy(true, false, WL3_CPUSH_VEHICLE, true, false, false);
    CHECK(wl3_cpush_start(&c, true, &l) == WL3_CPUSH_STOP && l.walk == WL3_CPUSH_NO_WALK_VEHICLE);
    CHECK(wl3_cpush_outcome_of(&l) == WL3_CPUSH_ENDS_LEFT);

    scenario = "rules: after the walk";
    CHECK(wl3_cpush_walked(&l, false, true) == WL3_CPUSH_STOP && l.walk == WL3_CPUSH_WALKED);
    CHECK(wl3_cpush_outcome_of(&l) == WL3_CPUSH_ENDS_WALKING);
    CHECK(!wl3_cpush_walk_skipped(&l));
    CHECK(wl3_cpush_walked(&l, false, false) == WL3_CPUSH_WARP && l.walk == WL3_CPUSH_WALK_NOT_QUEUED);
    CHECK(!wl3_cpush_walk_skipped(&l));
    CHECK(wl3_cpush_walked(&l, true, true) == WL3_CPUSH_WARP && l.walk == WL3_CPUSH_WALK_RAISED);

    scenario = "rules: the warp is judged by where the copy stands, and keeps why the walk wasn't used";
    l.walk = WL3_CPUSH_WALK_NOT_QUEUED;
    wl3_cpush_warped(&l, false, there);
    CHECK(l.warp == WL3_CPUSH_LANDED && l.walk == WL3_CPUSH_WALK_NOT_QUEUED);
    wl3_cpush_warped(&l, true, there);
    CHECK(l.warp == WL3_CPUSH_LANDED_RAISING);
    wl3_cpush_warped(&l, false, beside);
    CHECK(l.warp == WL3_CPUSH_NOT_LANDED && l.walk == WL3_CPUSH_WALK_NOT_QUEUED);
    wl3_cpush_warped(&l, true, beside);
    CHECK(l.warp == WL3_CPUSH_WARP_RAISED);
    wl3_cpush_warped(&l, false, NULL);
    CHECK(l.warp == WL3_CPUSH_POSITION_UNREAD);
    wl3_cpush_warped(&l, true, NULL);
    CHECK(l.warp == WL3_CPUSH_POSITION_UNREAD);

    scenario = "rules: the outcome and the square follow from the walk and the warp";
    for (size_t i = 0; i < WL3_COUNT(sent_to_warp); ++i) {
        l.walk = sent_to_warp[i];
        l.warp = WL3_CPUSH_LANDED;
        CHECK(wl3_cpush_outcome_of(&l) == WL3_CPUSH_ENDS_WARPED);
        l.warp = WL3_CPUSH_LANDED_RAISING;
        CHECK(wl3_cpush_outcome_of(&l) == WL3_CPUSH_ENDS_WARPED);
        c = copy(true, false, WL3_CPUSH_NPC, true, false, true);
        CHECK(wl3_cpush_takes_square(&c, &l));
        c.in_fight = false;
        CHECK(!wl3_cpush_takes_square(&c, &l));
        for (size_t k = 0; k < WL3_COUNT(failed); ++k) {
            l.warp = failed[k];
            c.in_fight = true;
            CHECK(wl3_cpush_outcome_of(&l) == WL3_CPUSH_ENDS_LEFT && !wl3_cpush_takes_square(&c, &l));
        }
    }
    for (size_t i = 0; i < WL3_COUNT(left_untried); ++i) {
        l.walk = left_untried[i];
        l.warp = WL3_CPUSH_WARP_UNTRIED;
        CHECK(wl3_cpush_outcome_of(&l) == WL3_CPUSH_ENDS_LEFT && !wl3_cpush_takes_square(&c, &l));
    }
    l.walk = WL3_CPUSH_NO_WALK_BYPASSED;
    CHECK(wl3_cpush_outcome_of(&l) == WL3_CPUSH_ENDS_BYPASSED && !wl3_cpush_takes_square(&c, &l));
    l.walk = WL3_CPUSH_WALKED;
    CHECK(wl3_cpush_takes_square(&c, &l));
    c.in_fight = false;
    CHECK(!wl3_cpush_takes_square(&c, &l));

    scenario = "rules: landing and destination tolerances";
    {
        const float t = WL3_CPUSH_LANDED_U, d = WL3_CPUSH_SAME_DESTINATION_U;
        float a[3] = {1.0f, 5.0f, 1.0f}, above[3] = {1.0f + 0.5f * t, 0.0f, 1.0f + 0.5f * t}, aside[3] = {1.0f + 0.8f * t, 5.0f, 1.0f + 0.8f * t},
              along_x[3] = {1.0f + 1.1f * t, 5.0f, 1.0f}, along_z[3] = {1.0f, 5.0f, 1.0f + 1.1f * t};
        float near_[3] = {1.0f + 0.5f * d, 5.0f + 0.5f * d, 1.0f}, off_x[3] = {1.0f + 1.1f * d, 5.0f, 1.0f}, off_y[3] = {1.0f, 5.0f + 1.1f * d, 1.0f},
              off_z[3] = {1.0f, 5.0f, 1.0f + 1.1f * d};
        CHECK(wl3_cpush_landed(a, a));
        CHECK(wl3_cpush_landed(a, above));
        CHECK(!wl3_cpush_landed(a, aside));
        CHECK(!wl3_cpush_landed(a, along_x));
        CHECK(!wl3_cpush_landed(a, along_z));
        CHECK(wl3_cpush_same_destination(a, a));
        CHECK(wl3_cpush_same_destination(a, near_));
        CHECK(!wl3_cpush_same_destination(a, off_x));
        CHECK(!wl3_cpush_same_destination(a, off_y));
        CHECK(!wl3_cpush_same_destination(a, off_z));
    }
    printf("PASS car_path_push rules: a live, not dead, non-vehicle copy with an agent walks first, or downed or with a script's skip of its "
           "next move set is warped; a destroyed, dead or vehicle copy or one without an agent stays; the bypass leaves only a copy the fix "
           "would walk or warp; a raised walk or one that queued no move goes to the warp; a warp counts by where the copy then stands "
           "(landed, landed though the warp raised, raised before moving, not landed, position unread) and keeps why the walk wasn't used; "
           "only a walked or warped copy in a fight takes the square; a warp lands within WL3_CPUSH_LANDED_U horizontally, and the walk is "
           "the move to the destination within WL3_CPUSH_SAME_DESTINATION_U\n");
}

static char text[LINE_BYTES];
static const char *format(const wl3_cpush_line *l) {
    (void)wl3_cpush_format(text, sizeof(text), l);
    return text;
}
static const char *said_for(wl3_cpush_walk walk, wl3_cpush_warp warp, wl3_cpush_square square) {
    wl3_cpush_line l = line_to(there);
    l.net = 411;
    l.has_at = true;
    memcpy(l.at, here, sizeof(l.at));
    l.walk = walk;
    l.warp = warp;
    l.square = square;
    return format(&l);
}
static void test_lines(void) {
    wl3_cpush_line l = line_to(there);
    wl3_cpush_counts n = {0, 0, 0, 0};
    static const struct {
        wl3_cpush_walk walk;
        wl3_cpush_warp warp;
    } each[] = {{WL3_CPUSH_NO_WALK_BYPASSED, WL3_CPUSH_WARP_UNTRIED}, {WL3_CPUSH_NO_WALK_DEAD, WL3_CPUSH_WARP_UNTRIED},
                {WL3_CPUSH_WALK_RAISED, WL3_CPUSH_NOT_LANDED},       {WL3_CPUSH_NO_WALK_SKIP_FLAG, WL3_CPUSH_LANDED},
                {WL3_CPUSH_NO_WALK_DOWNED, WL3_CPUSH_LANDED_RAISING}, {WL3_CPUSH_WALKED, WL3_CPUSH_WARP_UNTRIED},
                {WL3_CPUSH_WALKED, WL3_CPUSH_WARP_UNTRIED}};
    scenario = "lines";
    CHECK(!strcmp(said_for(WL3_CPUSH_WALKED, WL3_CPUSH_WARP_UNTRIED, WL3_CPUSH_SQUARE_KEPT),
                  "net=411 (NPC) at (-88.50,36.00,40.50): the host's push sends it to (-88.50,36.00,39.00) and this peer's copy didn't move "
                  "(no fight grid here); it walks there"));
    CHECK(strstr(said_for(WL3_CPUSH_WALKED, WL3_CPUSH_WARP_UNTRIED, WL3_CPUSH_SQUARE_TAKEN), "; it walks there and takes that square"));
    CHECK(strstr(said_for(WL3_CPUSH_WALKED, WL3_CPUSH_WARP_UNTRIED, WL3_CPUSH_SQUARE_NOT_SET), "; it walks there (its square couldn't be set)"));
    CHECK(strstr(said_for(WL3_CPUSH_WALK_NOT_QUEUED, WL3_CPUSH_LANDED, WL3_CPUSH_SQUARE_TAKEN),
                 "; it is warped there through its agent and takes that square, as its walk queued no move (it can't move here)"));
    CHECK(strstr(said_for(WL3_CPUSH_WALK_RAISED, WL3_CPUSH_LANDED, WL3_CPUSH_SQUARE_KEPT), "; it is warped there through its agent, as its walk raised"));
    CHECK(strstr(said_for(WL3_CPUSH_NO_WALK_SKIP_FLAG, WL3_CPUSH_LANDED, WL3_CPUSH_SQUARE_NOT_SET),
                 "; it is warped there through its agent (its square couldn't be set), as a walk would spend the skip of its next move that a "
                 "script set"));
    CHECK(strstr(said_for(WL3_CPUSH_NO_WALK_DOWNED, WL3_CPUSH_LANDED, WL3_CPUSH_SQUARE_KEPT),
                 "; it is warped there through its agent, as it is downed (unconscious or incapacitated), so it can't walk"));
    CHECK(strstr(said_for(WL3_CPUSH_WALK_RAISED, WL3_CPUSH_LANDED_RAISING, WL3_CPUSH_SQUARE_TAKEN),
                 "; it is warped there through its agent (its warp raised after moving it) and takes that square, as its walk raised"));
    CHECK(strstr(said_for(WL3_CPUSH_NO_WALK_DEAD, WL3_CPUSH_WARP_UNTRIED, WL3_CPUSH_SQUARE_KEPT), "; it stays, as it is dead"));
    CHECK(strstr(said_for(WL3_CPUSH_NO_WALK_GONE, WL3_CPUSH_WARP_UNTRIED, WL3_CPUSH_SQUARE_KEPT), "; it stays, as its object is destroyed"));
    CHECK(strstr(said_for(WL3_CPUSH_NO_WALK_AGENTLESS, WL3_CPUSH_WARP_UNTRIED, WL3_CPUSH_SQUARE_KEPT), "; it stays, as it has no NavMesh agent"));
    CHECK(strstr(said_for(WL3_CPUSH_WALK_NOT_QUEUED, WL3_CPUSH_NOT_LANDED, WL3_CPUSH_SQUARE_KEPT),
                 "; it stays, as its agent didn't warp it (a disabled agent, or a spot off the NavMesh); the warp was tried as its walk queued no "
                 "move (it can't move here)"));
    CHECK(strstr(said_for(WL3_CPUSH_NO_WALK_SKIP_FLAG, WL3_CPUSH_WARP_RAISED, WL3_CPUSH_SQUARE_KEPT),
                 "; it stays, as its agent's warp raised before moving it; the warp was tried as a walk would spend the skip"));
    CHECK(strstr(said_for(WL3_CPUSH_WALK_RAISED, WL3_CPUSH_POSITION_UNREAD, WL3_CPUSH_SQUARE_KEPT),
                 "; it counts as staying: its position couldn't be read after its agent's warp; the warp was tried as its walk raised"));
    l.net = 411;
    l.kind = WL3_CPUSH_VEHICLE;
    l.cause = WL3_CPUSH_SHORT_SEARCH;
    l.walk = WL3_CPUSH_NO_WALK_VEHICLE;
    CHECK(strstr(format(&l), "net=411 (vehicle) at an unread position: "));
    CHECK(strstr(text, "didn't move (its search on this peer's grid found under 2 nodes); "));
    CHECK(strstr(text, "; it stays, as it is a vehicle, whose grid footprint a walk wouldn't move"));
    l.kind = WL3_CPUSH_PC;
    l.walk = WL3_CPUSH_NO_WALK_BYPASSED;
    CHECK(!strncmp(format(&l), "LOCAL TEST bypass: net=411 (PC)", 31));
    CHECK(strstr(text, "; it stays, as in the base game"));
    CHECK(!strstr(said_for(WL3_CPUSH_NO_WALK_DEAD, WL3_CPUSH_WARP_UNTRIED, WL3_CPUSH_SQUARE_KEPT), "LOCAL TEST"));
    {
        wl3_cpush_line zeroed;
        memset(&zeroed, 0, sizeof(zeroed));
        CHECK(strstr(format(&zeroed), "; it stays, as its walk wasn't run"));
    }
    CHECK(wl3_cpush_format(text, 20, &l) == 19 && strlen(text) == 19);
    CHECK(wl3_cpush_format(NULL, 20, &l) == 0 && wl3_cpush_format(text, 0, &l) == 0);
    for (size_t i = 0; i < WL3_COUNT(each); ++i) {
        l.walk = each[i].walk;
        l.warp = each[i].warp;
        wl3_cpush_count(&n, &l);
    }
    CHECK(n.bypassed == 1);
    CHECK(n.left == 2);
    CHECK(n.warped == 2);
    CHECK(n.walked == 2);
    printf("PASS car_path_push lines: walk, warp (why the walk wasn't used, and a warp that raised after moving the copy) and stay lines "
           "(destroyed, dead, vehicle, no agent; or a warp that raised before moving it, didn't land or left the position unread, with why "
           "the walk wasn't used) name the copy, where it stood, the host's spot and why this peer didn't move it, with the square when "
           "taken or not set; the bypass's line; a short buffer is cut; each push counts once by its outcome\n");
}

static void guest_without_a_fight_grid_walks(void) {
    reset("a guest's copy with no fight grid walks to the host's spot", K(k_npc));
    push_to(there);
    CHECK(base_flow(1, 1));
    CHECK(walking_to(there));
    CHECK(seen.moves == 1);
    CHECK(!seen.warps && !seen.squares && !mob.has_square);
    CHECK(counts.walked == 1 && logs == 1 && !pending);
    CHECK(!strcmp(last_line, "car_path_push: net=411 (NPC) at (-88.50,36.00,40.50): the host's push sends it to (-88.50,36.00,39.00) and this "
                             "peer's copy didn't move (no fight grid here); it walks there"));
    scenario = "the walk is RpcMove's CommandMove: no sprint, warpOnFailure, no delay, not free-form, no callbacks, not analog, not player input";
    CHECK(!seen.sprint);
    CHECK(seen.warp_on_failure);
    CHECK(seen.delay == 0.0f);
    CHECK(!seen.freeform);
    CHECK(seen.on_started == 0 && seen.on_finished == 0);
    CHECK(!seen.analog);
    CHECK(seen.analog_value == 0.0f);
    CHECK(!seen.from_input);
    reset("a guest's own PC with no fight grid walks to the host's spot", K(k_pc));
    mob.net = 512;
    mob.can_move = false;
    push_to(there);
    CHECK(base_flow(1, 1) && walking_to(there) && !seen.warps);
    CHECK(said("net=512 (PC) at") && counts.walked == 1);
    reset("a destroyed fight zone counts as none, as CommandPath's op_Inequality does", K(k_npc));
    in_fight(false, 5);
    F(void *, &zone, OBJECT_NATIVE) = NULL;
    push_to(there);
    CHECK(base_flow(1, 1) && walking_to(there));
    CHECK(said("(no fight grid here)"));
}
static void refused_walk_warps_through_the_agent(void) {
    reset("an NPC copy that can't move here (Npc.IsAbleToMove false) is warped through its agent, which moves its drift baseline too", K(k_npc));
    mob.can_move = false;
    push_to(there);
    CHECK(base_flow(1, 1));
    CHECK(seen.moves == 1 && seen.warps == 1 && !action_count());
    CHECK(stands_at(there) && mob.finished_moving == 1);
    CHECK(counts.warped == 1 && !counts.walked);
    CHECK(said("; it is warped there through its agent, as its walk queued no move (it can't move here)"));
    reset("a move that raises is warped through the agent, and the line says it raised", K(k_pc));
    move_raises = true;
    push_to(there);
    CHECK(seen.moves == 1 && seen.warps == 1 && stands_at(there) && counts.warped == 1);
    CHECK(said("; it is warped there through its agent, as its walk raised"));
    reset("a refused walk is told from a move a cleared action's callback queued elsewhere, and warps", K(k_npc));
    callback_left = LEFT_MOVE_ELSEWHERE;
    mob.can_move = false;
    push_to(there);
    CHECK(seen.moves == 1 && seen.warps == 1 && stands_at(there));
    CHECK(counts.warped == 1 && action_count() == 1);
    reset("a refused walk is told from another kind of action left at the destination, and warps", K(k_npc));
    callback_left = LEFT_OTHER_AT_DESTINATION;
    mob.can_move = false;
    push_to(there);
    CHECK(seen.moves == 1 && seen.warps == 1 && stands_at(there) && counts.warped == 1);
    reset("a script's skip of the copy's next move is left to that move, and the copy is warped", K(k_npc));
    F(bool, &mob, MOB_SKIP_NEXT_MOVE) = true;
    push_to(there);
    CHECK(!seen.moves && seen.warps == 1 && stands_at(there));
    CHECK(F(bool, &mob, MOB_SKIP_NEXT_MOVE));
    CHECK(counts.warped == 1 && said("as a walk would spend the skip of its next move that a script set"));
}
static void a_skipped_walk_enables_the_agent_as_commandmove_would(void) {
    reset("a skip-flagged copy that can move gets its disabled agent enabled before the warp, as CommandMove does", K(k_npc));
    F(bool, &mob, MOB_SKIP_NEXT_MOVE) = true;
    agent.enabled = false;
    push_to(there);
    CHECK(seen.enables == 1 && agent.enabled);
    CHECK(seen.warps == 1 && stands_at(there) && counts.warped == 1);
    reset("a skip-flagged NPC that can't move keeps its disabled agent, and stays with both reasons", K(k_npc));
    F(bool, &mob, MOB_SKIP_NEXT_MOVE) = true;
    mob.can_move = false;
    agent.enabled = false;
    push_to(there);
    CHECK(!seen.enables && !agent.enabled);
    CHECK(seen.warps == 1 && stands_at(here) && counts.left == 1);
    CHECK(said("; it stays, as its agent didn't warp it (a disabled agent, or a spot off the NavMesh); the warp was tried as a walk would "
               "spend the skip of its next move that a script set"));
    reset("an NPC that can't move isn't enabled after its walk queued no move", K(k_npc));
    mob.can_move = false;
    agent.enabled = false;
    push_to(there);
    CHECK(!seen.enables && seen.warps == 1 && stands_at(here));
    CHECK(said("; it stays, as its agent didn't warp it (a disabled agent, or a spot off the NavMesh); the warp was tried as its walk queued "
               "no move (it can't move here)"));
}
static void downed_copies_are_warped(void) {
    reset("a PC copy Unconscious here that the host pushed (its copy Alive, as the host's list takes) is warped, not walked", K(k_pc));
    F(unsigned char, &mob, MOB_STATE) = STATE_UNCONSCIOUS;
    push_to(there);
    CHECK(!seen.moves && seen.warps == 1);
    CHECK(stands_at(there) && counts.warped == 1);
    CHECK(said("; it is warped there through its agent, as it is downed (unconscious or incapacitated), so it can't walk"));
    reset("a PC copy Incapacitated here is warped, and a disabled agent is enabled first, as a party character can move", K(k_pc));
    F(unsigned char, &mob, MOB_STATE) = STATE_INCAPACITATED;
    agent.enabled = false;
    in_fight(true, 0);
    push_to(there);
    CHECK(!seen.moves && seen.enables == 1 && seen.warps == 1);
    CHECK(stands_at(there) && seen.squares == 1 && counts.warped == 1);
    reset("a downed NPC copy is warped too", K(k_npc));
    F(unsigned char, &mob, MOB_STATE) = STATE_UNCONSCIOUS;
    push_to(there);
    CHECK(!seen.moves && seen.warps == 1 && stands_at(there));
}
static void the_warp_counts_by_where_the_copy_stands(void) {
    reset("a warp that raises after moving the copy (in Mob.FinishedMoving's tail) counts as warped, takes the square and says it raised", K(k_npc));
    in_fight(true, 0);
    mob.can_move = false;
    warp_ends = WARP_RAISES_AFTER_MOVING;
    push_to(there);
    CHECK(stands_at(there) && counts.warped == 1 && !counts.left);
    CHECK(seen.squares == 1 && same(mob.square_at, there));
    CHECK(said("; it is warped there through its agent (its warp raised after moving it) and takes that square, as its walk queued no move"));
    reset("a warp that raises before moving the copy leaves it, its square and its baseline, with both reasons", K(k_npc));
    in_fight(true, 0);
    mob.can_move = false;
    warp_ends = WARP_RAISES_BEFORE_MOVING;
    push_to(there);
    CHECK(seen.warps == 1 && stands_at(here) && !seen.squares && counts.left == 1);
    CHECK(said("; it stays, as its agent's warp raised before moving it; the warp was tried as its walk queued no move"));
    reset("a position that can't be read after the warp counts as staying, and sets no square", K(k_npc));
    in_fight(true, 0);
    mob.can_move = false;
    position_unread_after_warp = true;
    push_to(there);
    CHECK(seen.warps == 1 && !seen.squares && counts.left == 1);
    CHECK(said("; it counts as staying: its position couldn't be read after its agent's warp; the warp was tried as its walk queued no move"));
    reset("a warp to a spot off the NavMesh doesn't count as landed", K(k_npc));
    mob.can_move = false;
    off_mesh = true;
    push_to(there);
    CHECK(seen.warps == 1 && same(mob.pos, here) && counts.left == 1);
    CHECK(said("; it stays, as its agent didn't warp it"));
}
static void short_search_in_a_fight_keeps_the_square(void) {
    reset("in a fight, a copy whose own search found 1 node walks there and takes the destination's square at once", K(k_npc));
    in_fight(true, 1);
    push_to(there);
    CHECK(base_flow(1, 1) && walking_to(there) && !seen.warps);
    CHECK(seen.squares == 1 && mob.has_square && same(mob.square_at, there));
    CHECK(said("(its search on this peer's grid found under 2 nodes); it walks there and takes that square"));
    reset("in a fight, an NPC copy that can't walk is warped and then takes the square", K(k_npc));
    in_fight(true, 0);
    mob.can_move = false;
    push_to(there);
    CHECK(seen.warps == 1 && stands_at(there));
    CHECK(seen.squares == 1 && same(mob.square_at, there));
    CHECK(said("it is warped there through its agent and takes that square, as its walk queued no move"));
    reset("in a fight, a square that can't be set is said", K(k_npc));
    in_fight(true, 1);
    square_fails = true;
    push_to(there);
    CHECK(walking_to(there) && seen.squares == 1 && !mob.has_square);
    CHECK(said("it walks there (its square couldn't be set)"));
    reset("in a fight, a search of 2 nodes or more walks the base game's path, and this peer adds nothing", K(k_npc));
    in_fight(true, 2);
    push_to(there);
    CHECK(base_flow(1, 0) && action_count() == 1 && action_at(0)->klass == K(k_path));
    CHECK(!seen.moves && !seen.warps && !seen.squares && !logs);
    reset("out of a fight the copy keeps its square, as the host's walked copy does", K(k_npc));
    in_fight(false, 1);
    mob.can_move = false;
    push_to(there);
    CHECK(seen.warps == 1 && stands_at(there) && !seen.squares);
    CHECK(said("(its search on this peer's grid found under 2 nodes); it is warped"));
}
static void host_and_single_player_keep_the_base_branch(void) {
    reset("on the host (and in single player, a local host) get_IsServer answers true and the grid warp goes out as in the base game", K(k_npc));
    server = true;
    push_to(there);
    CHECK(base_paths == 1 && server_asks == 1 && grid_warps == 1);
    CHECK(!seen.moves && !seen.warps && !seen.squares && !seen.nets && !logs);
    CHECK(!counts.walked && !counts.warped && !counts.left && !counts.bypassed && stands_at(here));
    reset("on the host, a fight copy whose search found under 2 nodes gets the grid warp too, and nothing else", K(k_pc));
    server = true;
    in_fight(true, 1);
    push_to(there);
    CHECK(grid_warps == 1 && !seen.moves && !seen.warps && !seen.squares && !logs);
}
static void without_free_avoidance_nothing_follows(void) {
    v3 origin = {here[0], here[1], here[2]}, dest = {there[0], there[1], there[2]};
    reset("RpcCommandPath's CommandPath (freeAvoidancePath false) runs the base game's path and asks nothing", K(k_npc));
    command_path_detour(&ai, &origin, &dest, false, false, M(m_path));
    CHECK(base_paths == 1 && bad_searches == 1 && !server_asks);
    CHECK(!seen.moves && !seen.warps && !logs);
    reset("even if something asked get_IsServer there, a CommandPath without freeAvoidancePath opens no push", K(k_npc));
    rogue_ask = true;
    command_path_detour(&ai, &origin, &dest, false, false, M(m_path));
    CHECK(base_paths == 1 && server_asks == 1);
    CHECK(!seen.moves && !seen.warps && !logs && !pending);
    reset("get_IsServer asked outside any CommandPath answers as the base game and moves nothing", K(k_npc));
    CHECK(!is_server_noted(NULL) && server_asks == 1 && !seen.moves && !logs);
    server = true;
    CHECK(is_server_noted(NULL) && server_asks == 2);
}
static void inactive_or_bypassed_keeps_the_base_game(void) {
    wl3_cpush_counts read;
    reset("inactive, the detour runs the base game's CommandPath only, and says so to the debug command", K(k_npc));
    active = 0;
    CHECK(!wl3_cpush_active());
    push_to(there);
    CHECK(base_flow(1, 1));
    CHECK(!seen.moves && !seen.warps && !logs && stands_at(here) && !pending);
    active = 1;
    CHECK(wl3_cpush_active());
    reset("bypassed, the guest leaves a copy the fix would move where the base game does, with the line and count", K(k_npc));
    CHECK(wl3_cpush_debug_bypass(1) == 1 && said("car_path_push LOCAL TEST bypass=1"));
    logs = 0;
    push_to(there);
    CHECK(base_flow(1, 1));
    CHECK(!seen.moves && !seen.warps && !seen.squares && stands_at(here));
    CHECK(counts.bypassed == 1 && !counts.walked);
    CHECK(logs == 1 && said("car_path_push: LOCAL TEST bypass: net=411 (NPC) at (-88.50,36.00,40.50): the host's push sends it to "
                            "(-88.50,36.00,39.00) and this peer's copy didn't move (no fight grid here); it stays, as in the base game"));
    reset("bypassed, a dead copy or a vehicle gets the fix's own stay line and count", K(k_npc));
    CHECK(wl3_cpush_debug_bypass(1) == 1);
    F(unsigned char, &mob, MOB_STATE) = STATE_DEAD;
    push_to(there);
    CHECK(counts.left == 1 && !counts.bypassed);
    CHECK(said("; it stays, as it is dead") && !said("LOCAL TEST bypass:"));
    mob.klass = K(k_car);
    F(unsigned char, &mob, MOB_STATE) = 0;
    push_to(there);
    CHECK(counts.left == 2 && !counts.bypassed && said("; it stays, as it is a vehicle"));
    reset("the bypass switched off moves the copy again, and the debug command reads the counts", K(k_npc));
    CHECK(wl3_cpush_debug_bypass(1) == 1);
    push_to(there);
    CHECK(wl3_cpush_debug_bypass(-1) == 1);
    CHECK(wl3_cpush_debug_bypass(0) == 0 && said("bypass=0"));
    push_to(there);
    CHECK(walking_to(there) && counts.walked == 1 && counts.bypassed == 1);
    wl3_cpush_read(&read);
    CHECK(read.walked == 1 && read.bypassed == 1 && !read.warped && !read.left);
    wl3_cpush_read(NULL);
    reset("the bypass is refused outside a local test, and without DebugHooks", K(k_npc));
    local_test = 0;
    CHECK(wl3_cpush_debug_bypass(1) == -1 && !bypass && !logs);
    local_test = 1;
    config.debug_hooks = 0;
    CHECK(wl3_cpush_debug_bypass(1) == -1 && wl3_cpush_debug_bypass(-1) == -1 && !bypass);
    config.debug_hooks = 1;
    CHECK(wl3_cpush_debug_bypass(-1) == 0);
}
static void dead_gone_vehicles_and_agentless_copies_stay(void) {
    reset("a dead copy stays", K(k_npc));
    F(unsigned char, &mob, MOB_STATE) = STATE_DEAD;
    push_to(there);
    CHECK(base_flow(1, 1) && !seen.moves && !seen.warps && stands_at(here));
    CHECK(counts.left == 1 && said("; it stays, as it is dead"));
    reset("a destroyed copy stays and nothing is read from it", K(k_pc));
    F(void *, &mob, OBJECT_NATIVE) = NULL;
    push_to(there);
    CHECK(!seen.moves && !seen.warps && !seen.nets && counts.left == 1);
    CHECK(said("net=0 (PC) at an unread position: ") && said("; it stays, as its object is destroyed"));
    reset("a vehicle stays", K(k_car));
    in_fight(true, 0);
    push_to(there);
    CHECK(!seen.moves && !seen.warps && !seen.squares);
    CHECK(said("(vehicle)") && said("as it is a vehicle"));
    reset("a copy without a NavMesh agent stays", K(k_npc));
    F(fobj *, &agent, AGENT_NAVMESH) = NULL;
    push_to(there);
    CHECK(!seen.moves && !seen.warps && said("as it has no NavMesh agent"));
}
static void torn_or_missing_input_is_survived(void) {
    v3 origin = {here[0], here[1], here[2]}, dest = {there[0], there[1], there[2]};
    reset("an AI without a mob opens a push that follows nothing", K(k_npc));
    F(fobj *, &ai, AIB_MOB) = NULL;
    push_to(there);
    CHECK(base_paths == 1 && server_asks == 1);
    CHECK(!seen.moves && !seen.warps && !logs && !counts.left);
    reset("a null AI or destination runs the base game's CommandPath without a push", K(k_npc));
    command_path_detour(NULL, &origin, &dest, false, true, M(m_path));
    command_path_detour(&ai, &origin, NULL, false, true, M(m_path));
    CHECK(base_paths == 2 && server_asks == 2);
    CHECK(!seen.moves && !seen.warps && !logs && !pending);
    reset("a position that isn't finite reads as unread", K(k_npc));
    mob.pos[0] = strtof("nan", NULL);
    push_to(there);
    CHECK(walking_to(there) && said("net=411 (NPC) at an unread position: "));
    reset("a netId that can't be read is named 0", K(k_npc));
    netid_fails = true;
    push_to(there);
    CHECK(seen.nets == 1 && said("car_path_push: net=0 (NPC) at (-88.50,36.00,40.50)"));
    reset("an actions list shorter than its count finds no walk, and the copy is warped", K(k_npc));
    list_after_move = LIST_TORN;
    push_to(there);
    CHECK(seen.moves == 1 && seen.warps == 1 && stands_at(there));
    CHECK(said("as its walk queued no move"));
    reset("an actions list without its items finds no walk, and the copy is warped", K(k_npc));
    list_after_move = LIST_WITHOUT_ITEMS;
    push_to(there);
    CHECK(seen.moves == 1 && seen.warps == 1 && stands_at(there));
}
static void exhaust(wl3_turnlog_rate *rate) {
    rate->primed = true;
    rate->tokens = 0;
    rate->stamp = GetTickCount64();
}
static void repeated_pushes_follow_the_latest(void) {
    reset("a second push while the first walk is in flight walks to the second spot only", K(k_npc));
    push_to(there);
    push_to(further);
    CHECK(base_flow(2, 2) && walking_to(further));
    CHECK(seen.moves == 2 && counts.walked == 2);
    reset("a push after a warp starts from where the warp put the copy", K(k_npc));
    mob.can_move = false;
    push_to(there);
    mob.can_move = true;
    push_to(further);
    CHECK(seen.warps == 1 && stands_at(there) && walking_to(further));
    CHECK(counts.warped == 1 && counts.walked == 1);
    CHECK(said("at (-88.50,36.00,39.00): the host's push sends it to (-87.00,36.00,39.00)"));
    reset("the move, stay and bypass lines are rate-limited apart, and counted past the limit", K(k_npc));
    exhaust(&moved_rate);
    push_to(there);
    CHECK(walking_to(there) && counts.walked == 1 && !logs);
    mob.can_move = false;
    push_to(further);
    CHECK(counts.warped == 1 && !logs);
    warp_ends = WARP_RAISES_AFTER_MOVING;
    push_to(there);
    CHECK(counts.warped == 2 && !logs);
    warp_ends = WARP_RETURNS;
    mob.can_move = true;
    F(unsigned char, &mob, MOB_STATE) = STATE_DEAD;
    push_to(further);
    CHECK(counts.left == 1 && logs == 1 && said("as it is dead"));
    F(unsigned char, &mob, MOB_STATE) = 0;
    CHECK(wl3_cpush_debug_bypass(1) == 1);
    logs = 0;
    push_to(there);
    CHECK(counts.bypassed == 1 && logs == 1 && said("LOCAL TEST bypass: net=411"));
    scenario = "the next move line names the move lines its limit dropped";
    CHECK(wl3_cpush_debug_bypass(0) == 0);
    moved_rate.tokens = 1;
    moved_rate.stamp = GetTickCount64();
    logs = 0;
    push_to(further);
    CHECK(counts.walked == 2 && logs == 2);
    CHECK(logged("car_path_push: 3 move lines were dropped by the rate limit"));
    CHECK(said("; it walks there"));
}
static void a_push_inside_a_push_restores_the_outer(void) {
    reset("a push run from inside another one's Clear() walks to its own spot, and the outer one still follows when its get_IsServer "
          "answers false",
          K(k_npc));
    nest_once = true;
    push_to(there);
    CHECK(base_paths == 2 && server_asks == 2);
    CHECK(seen.moves == 2 && counts.walked == 2 && logs == 2);
    CHECK(logged("the host's push sends it to (-87.00,36.00,39.00) and this peer's copy didn't move (no fight grid here); it walks there"));
    CHECK(walking_to(there) && !pending);
}
static void a_raising_command_path_closes_its_push(void) {
    v3 origin = {here[0], here[1], here[2]}, dest = {there[0], there[1], there[2]};
    bool raised = false;
    reset("a CommandPath that raises closes its push, so a later get_IsServer moves nothing", K(k_npc));
    command_path_original = raising_command_path;
    __try {
        command_path_detour(&ai, &origin, &dest, false, true, M(m_path));
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        raised = true;
    }
    CHECK(raised && !pending && !seen.moves && !logs);
    CHECK(!is_server_noted(NULL) && !seen.moves && !seen.warps && !logs);
    command_path_original = base_command_path;
    push_to(there);
    CHECK(walking_to(there) && counts.walked == 1);
}
static void test_detour(void) {
    guest_without_a_fight_grid_walks();
    refused_walk_warps_through_the_agent();
    a_skipped_walk_enables_the_agent_as_commandmove_would();
    downed_copies_are_warped();
    the_warp_counts_by_where_the_copy_stands();
    short_search_in_a_fight_keeps_the_square();
    host_and_single_player_keep_the_base_branch();
    without_free_avoidance_nothing_follows();
    inactive_or_bypassed_keeps_the_base_game();
    dead_gone_vehicles_and_agentless_copies_stay();
    torn_or_missing_input_is_survived();
    repeated_pushes_follow_the_latest();
    a_push_inside_a_push_restores_the_outer();
    a_raising_command_path_closes_its_push();
    printf("PASS car_path_push detour: on a guest, a copy CommandPath left where it was (no fight grid, or under 2 nodes in a fight) walks "
           "to the host's spot with RpcMove's CommandMove, or is warped through its agent (baseline moved with it) when it is downed, the walk "
           "queues no move or raises, or a script's skip is set, the agent enabled first where CommandMove would have; a warp counts by where "
           "the copy then stands; in a fight it takes the square; dead, destroyed, vehicle and agentless copies stay; the host and single "
           "player keep the grid warp; without freeAvoidancePath, inactive or bypassed (a copy the fix would move) nothing follows; torn input "
           "is survived; a later push wins; a push inside a push walks to its own spot and restores the outer one; a raise closes the push\n");
}

static const char *missing_class, *missing_method;
static int layout_ok = 1, exports_found = 1;
Il2CppClass *wl3_class(const char *ns, const char *name) {
    static const struct {
        const char *ns, *name;
        Il2CppClass *klass;
    } table[] = {{"", "AIBehaviour_Base", K(k_base)},
                 {"", "NetworkUtils", K(k_utils)},
                 {"", "MobNetworkNavMeshAgent", K(k_agent)},
                 {"", "Mob", K(k_mob)},
                 {"UnityEngine.Networking", "NetworkBehaviour", K(k_behaviour)},
                 {"UnityEngine", "Component", K(k_component)},
                 {"UnityEngine", "Transform", K(k_transform)},
                 {"UnityEngine", "Behaviour", K(k_unity_behaviour)},
                 {"", "AIAction_Move", K(k_move)},
                 {"", "Pc", K(k_pc)},
                 {"", "Car", K(k_car)},
                 {"", "AIBehaviour", K(k_aib)}};
    if (missing_class && !strcmp(missing_class, name)) return NULL;
    for (size_t i = 0; i < WL3_COUNT(table); ++i)
        if (!strcmp(table[i].ns, ns) && !strcmp(table[i].name, name)) return table[i].klass;
    return NULL;
}
static const MethodInfo *unless_missing(const char *name, const MethodInfo *m) { return missing_method && !strcmp(missing_method, name) ? NULL : m; }
const MethodInfo *wl3_ui_method_rva(Il2CppClass *c, const char *name, DWORD rva) {
    if (c == K(k_base) && !strcmp(name, "CommandPath") && rva == 0xEC1D50u) return unless_missing(name, M(m_path));
    if (c == K(k_base) && !strcmp(name, "CommandMove") && rva == 0xEC10E0u) return unless_missing(name, M(m_move));
    if (c == K(k_utils) && !strcmp(name, "get_IsServer") && rva == 0x947750u) return unless_missing(name, M(m_server));
    if (c == K(k_agent) && !strcmp(name, "Warp") && rva == 0x1039BF0u) return unless_missing(name, M(m_warp));
    if (c == K(k_mob) && !strcmp(name, "SetCurrentSquareToPosition") && rva == 0x82FD70u) return unless_missing(name, M(m_square));
    return NULL;
}
const MethodInfo *wl3_method(Il2CppClass *c, const char *name, int argc) {
    if (c == K(k_unity_behaviour) && !strcmp(name, "set_enabled") && argc == 1) return unless_missing(name, M(m_enable));
    if (argc) return NULL;
    if (c == K(k_behaviour) && !strcmp(name, "get_netId")) return unless_missing(name, M(m_netid));
    if (c == K(k_component) && !strcmp(name, "get_transform")) return unless_missing(name, M(m_transform));
    if (c == K(k_transform) && !strcmp(name, "get_position")) return unless_missing(name, M(m_position));
    if (c == K(k_mob) && !strcmp(name, "IsAbleToMove")) return unless_missing(name, M(m_able));
    return NULL;
}
FARPROC wl3_il2cpp_export(const char *name) {
    if (!exports_found) return NULL;
    if (!strcmp(name, "il2cpp_object_get_class")) return (FARPROC)fake_class_of;
    if (!strcmp(name, "il2cpp_class_is_assignable_from")) return (FARPROC)fake_assignable;
    if (!strcmp(name, "il2cpp_object_get_virtual_method")) return (FARPROC)fake_virtual_of;
    return NULL;
}
int wl3_list_field_layout_ok(Il2CppClass *owner, const char *field) { return layout_ok && owner == K(k_aib) && !strcmp(field, "actions"); }
static int resolve(void) {
    move_m = warp_m = square_m = netid_m = transform_m = position_m = able_m = enable_m = NULL;
    move_class = pc_class = car_class = NULL;
    class_of = NULL;
    assignable = NULL;
    virtual_of = NULL;
    logs = 0;
    return post();
}
static void test_post(void) {
    static const char *const methods[] = {"CommandPath", "get_IsServer", "CommandMove",  "Warp",        "SetCurrentSquareToPosition",
                                          "get_netId",   "get_transform", "get_position", "IsAbleToMove", "set_enabled"};
    static const char *const classes[] = {"AIBehaviour_Base", "NetworkUtils", "MobNetworkNavMeshAgent", "Mob", "Behaviour", "AIAction_Move", "Pc", "Car"};
    scenario = "post";
    CHECK(resolve());
    CHECK(move_m == M(m_move) && warp_m == M(m_warp) && square_m == M(m_square));
    CHECK(netid_m == M(m_netid) && transform_m == M(m_transform) && position_m == M(m_position));
    CHECK(able_m == M(m_able) && enable_m == M(m_enable));
    CHECK(move_class == K(k_move) && pc_class == K(k_pc) && car_class == K(k_car));
    CHECK(class_of == fake_class_of && assignable == fake_assignable && virtual_of == fake_virtual_of);
    CHECK(logs == 1 && said("car_path_push ready: on a guest, ") && said("warped there through its agent when it can't walk"));
    for (size_t i = 0; i < WL3_COUNT(methods); ++i) {
        missing_method = methods[i];
        CHECK(!resolve() && said("car_path_push post_init FAIL: ") && said("keeps the base game's push"));
    }
    missing_method = NULL;
    for (size_t i = 0; i < WL3_COUNT(classes); ++i) {
        missing_class = classes[i];
        CHECK(!resolve() && said("post_init FAIL"));
    }
    missing_class = NULL;
    exports_found = 0;
    CHECK(!resolve() && said("the il2cpp class and virtual-method exports"));
    exports_found = 1;
    layout_ok = 0;
    CHECK(!resolve() && said("AIBehaviour.actions' list layout"));
    layout_ok = 1;
    CHECK(resolve());
    CHECK(car_path_push.flags == 0 && car_path_push.dependency_count == 1 && !strcmp(car_path_push.dependencies[0], "ui_api"));
    printf("PASS car_path_push post-init: CommandPath and get_IsServer at their RVAs, CommandMove, the agent's Warp, SetCurrentSquareToPosition, "
           "get_netId, the transform's position, Mob.IsAbleToMove, Behaviour.set_enabled, AIAction_Move, Pc, Car, the class and "
           "virtual-method exports and AIBehaviour.actions' list layout resolved, any miss failing the feature with a line; flags 0, needing "
           "ui_api\n");
}

static int read_image(FILE *f, uint32_t rva, unsigned char *out, size_t n) {
    unsigned char header[4096];
    uint32_t pe, count, optional, i;
    if (_fseeki64(f, 0, SEEK_SET) || fread(header, 1, sizeof(header), f) != sizeof(header)) return 0;
    pe = *(uint32_t *)(header + 0x3c);
    count = *(uint16_t *)(header + pe + 6);
    optional = *(uint16_t *)(header + pe + 20);
    for (i = 0; i < count; i++) {
        unsigned char *s = header + pe + 24 + optional + 40 * i;
        uint32_t vsize = *(uint32_t *)(s + 8), va = *(uint32_t *)(s + 12), raw = *(uint32_t *)(s + 20);
        if (rva >= va && rva + n <= va + vsize) return !_fseeki64(f, (long long)raw + (rva - va), SEEK_SET) && fread(out, 1, n, f) == n;
    }
    return 0;
}
static uint32_t rel32_target(const unsigned char *b, uint32_t base, uint32_t at, uint32_t length) {
    return base + at + length + *(const uint32_t *)(b + at + length - 4);
}
/* CommandPath spans 0xEC1D50 up to the next method, its CommandPath(CombatPath, bool, bool) overload at 0xEC2410. */
#define PATH_END 0xEC2410u
#define IS_SERVER_BLOCK 0xEC2266u
#define FREE_TEST 0xEC1F8Fu
static void branch_matches_the_image(FILE *f) {
    static unsigned char b[PATH_END - COMMAND_PATH_RVA];
    static const unsigned char free_test[] = {0x40, 0x38, 0xbc, 0x24, 0xd0, 0x00, 0x00, 0x00, 0x0f, 0x85};
    static const unsigned char free_rpc[] = {0xc6, 0x44, 0x24, 0x20, 0x01}, path_rpc[] = {0xc6, 0x44, 0x24, 0x20, 0x00},
                               slot32[] = {0x41, 0xff, 0x92, 0x30, 0x03, 0x00, 0x00};
    unsigned char rpc[16];
    int into_block = 0, server_calls = 0;
    uint32_t from = 0;
    CHECK(read_image(f, COMMAND_PATH_RVA, b, sizeof(b)));
    for (uint32_t at = 0; at + 2 <= sizeof(b); ++at) {
        uint32_t a = COMMAND_PATH_RVA + at;
        if (b[at] == 0x0F && at + 6 <= sizeof(b) && b[at + 1] >= 0x80 && b[at + 1] <= 0x8F && rel32_target(b, COMMAND_PATH_RVA, at, 6) == IS_SERVER_BLOCK)
            ++into_block, from = a;
        if (b[at] == 0xE9 && at + 5 <= sizeof(b) && rel32_target(b, COMMAND_PATH_RVA, at, 5) == IS_SERVER_BLOCK) ++into_block, from = a;
        if (((b[at] >= 0x70 && b[at] <= 0x7F) || b[at] == 0xEB) && a + 2 + (uint32_t)(int32_t)(signed char)b[at + 1] == IS_SERVER_BLOCK) ++into_block, from = a;
        if (b[at] == 0xE8 && at + 5 <= sizeof(b) && rel32_target(b, COMMAND_PATH_RVA, at, 5) == IS_SERVER_RVA) ++server_calls;
    }
    CHECK(into_block == 1 && from == FREE_TEST + 8);
    CHECK(!memcmp(b + (FREE_TEST - COMMAND_PATH_RVA), free_test, sizeof(free_test)));
    CHECK(server_calls == 1 && rel32_target(b, COMMAND_PATH_RVA, IS_SERVER_BLOCK + 2 - COMMAND_PATH_RVA, 5) == IS_SERVER_RVA);
    CHECK(rel32_target(b, COMMAND_PATH_RVA, IS_SERVER_BLOCK + 9 - COMMAND_PATH_RVA, 6) == 0xEC1F61u && b[0xEC1F8E - COMMAND_PATH_RVA] == 0xC3);
    CHECK(read_image(f, 0x941BACu, rpc, 16) && !memcmp(rpc, free_rpc, sizeof(free_rpc)) && !memcmp(rpc + 11, slot32, 5));
    CHECK(read_image(f, 0x941BB7u, rpc, 7) && !memcmp(rpc, slot32, sizeof(slot32)));
    CHECK(read_image(f, 0x942396u, rpc, 5) && !memcmp(rpc, path_rpc, sizeof(path_rpc)));
    CHECK(read_image(f, 0x9423A1u, rpc, 7) && !memcmp(rpc, slot32, sizeof(slot32)));
}
static void test_image(const char *path) {
    FILE *f = NULL;
    unsigned char bytes[64];
    scenario = "image";
    if (!path) {
        printf("SKIP car_path_push image checks: no GameAssembly.dll given\n");
        return;
    }
    if (fopen_s(&f, path, "rb") || !f) {
        printf("FAIL car_path_push: cannot open %s\n", path);
        ++errors;
        return;
    }
    for (size_t i = 0; i < WL3_COUNT(hooks); ++i) {
        const wl3_site *s = &hooks[i].site;
        CHECK(s->length <= sizeof(bytes) && hooks[i].stolen == 5 && !s->mask && !s->fixup_count);
        CHECK(read_image(f, s->rva, bytes, s->length) && !memcmp(bytes, s->expected, s->length));
    }
    for (size_t i = 0; i < WL3_COUNT(patches); ++i) {
        const wl3_site *s = &patches[i].site;
        CHECK(patches[i].kind == WL3_CALL && patches[i].length == 5 && s->expected[patches[i].offset] == 0xE8 && s->rva + patches[i].offset == 0xEC2268u);
        CHECK(read_image(f, s->rva, bytes, s->length) && !memcmp(bytes, s->expected, s->length) && !s->mask);
    }
    branch_matches_the_image(f);
    fclose(f);
    printf("PASS car_path_push image: the CommandPath entry and the get_IsServer call windows match byte for byte; that call is "
           "CommandPath's only one, its block's only way in is the jne after the freeAvoidancePath test, and its je goes to the return; "
           "RpcCommandFreeAvoidancePath calls slot 32 with freeAvoidancePath 1, RpcCommandPath with 0\n");
}

int main(int argc, char **argv) {
    setvbuf(stdout, NULL, _IONBF, 0);
    test_rules();
    test_lines();
    test_detour();
    test_post();
    test_image(argc > 1 ? argv[1] : NULL);
    if (errors) {
        printf("car_path_push tests: %d failures of %d checks\n", errors, checks);
        return 1;
    }
    printf("PASS car_path_push (%d checks)\n", checks);
    return 0;
}
