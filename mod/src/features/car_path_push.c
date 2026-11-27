/* car_path_push: a guest's copy follows the host's push out of a vehicle's path. It acts on guests only, and nothing new
 * goes on the wire.
 *
 * The host's pushes (CombatAStarZone.MoveNpcsOutOfPCCarPath, MovePcsOutOfCarPath, PrepareToMoveMobsOutOfCarPath) send
 * CallCmdFreeAvoidancePath(mob, origin, destination), and every peer's NetworkAI.RpcCommandFreeAvoidancePath (0x941B40)
 * calls its active AI's CommandPath(origin, destination, false, true) (0xEC1D50, vtable slot 32; RpcCommandPath passes
 * freeAvoidancePath false). CommandPath clears the AI, then with a combatZone searches this peer's grid and walks a
 * CombatPath of 2 nodes or more; otherwise, with freeAvoidancePath set, it asks NetworkUtils.get_IsServer (0xEC2268):
 * the host sends the grid warp (Mob.CallRpcWarpFromUnderCarByGridLocation) and a guest returns. A guest's copy of a mob
 * outside the fight has no combatZone (the push gives the car's to the host's copy only), so it stays where it was.
 *
 * Where that call answers false inside a CommandPath with freeAvoidancePath set, the copy is moved to the destination
 * once CommandPath has returned. The walk's AIAction_Move and the agent's warp, which ends in Mob.FinishedMoving, keep the
 * drift baseline (Mob.lastKnownPosition) with the copy: a raw NavMeshAgent.Warp or a transform write would let
 * Mob.DoMobUpdates walk the copy back and send the host a move that drags its copy into the vehicle's path again. In a
 * fight the copy takes the destination's square, as the host's copy does at its walk's start (Mob.StartedMoving) or at
 * its grid warp; out of one the square stays, as on the host's walked copy, since GetCurrentSquare(true) returns the
 * field out of combat and the next push starts from it. */
#include "../core/framework.h"
#include "../core/il2cpp.h"
#include "../core/early.h"
#include "ui_api.h"
#include "car_path_push_api.h"
#include "combat_turnlog_logic.h"
#include <math.h>
#include <stdbool.h>
#include <string.h>

#define F(t, p, o) (*(t *)((unsigned char *)(p) + (o)))
#define OBJECT_NATIVE 0x10u
#define AIB_MOB 0x30u
#define AIB_ACTIONS 0x38u
#define LIST_ITEMS 0x10u
#define LIST_SIZE 0x18u
#define ARRAY_LENGTH 0x18u
#define ARRAY_DATA 0x20u
#define MOB_IN_COMBAT 0x84u
#define MOB_ZONE 0x88u
#define MOB_AGENT 0x98u
#define MOB_STATE 0x10Cu
#define MOB_SKIP_NEXT_MOVE 0x21Cu
#define AGENT_NAVMESH 0x30u
#define MOVE_DESTINATION 0x40u
#define STATE_UNCONSCIOUS 1
#define STATE_DEAD 2
#define STATE_INCAPACITATED 3
#define IS_SERVER_RVA 0x947750u
#define COMMAND_PATH_RVA 0xEC1D50u
#define COMMAND_MOVE_RVA 0xEC10E0u
#define AGENT_WARP_RVA 0x1039BF0u
#define SET_SQUARE_RVA 0x82FD70u
#define LINE_BYTES 512u

typedef struct { float x, y, z; } v3;
typedef void (*command_path_fn)(void *, v3 *, v3 *, bool, bool, const MethodInfo *);
typedef bool (*server_fn)(const MethodInfo *);
typedef struct {
    v3 to;
    bool reached;
} push;

static wl3_feature car_path_push;
static command_path_fn command_path_original;
static const MethodInfo *move_m, *warp_m, *square_m, *netid_m, *transform_m, *position_m, *able_m, *enable_m;
static Il2CppClass *move_class, *pc_class, *car_class;
static Il2CppClass *(*class_of)(Il2CppObject *);
static bool (*assignable)(Il2CppClass *, Il2CppClass *);
static const MethodInfo *(*virtual_of)(Il2CppObject *, const MethodInfo *);
static push *pending;
static volatile LONG bypass;
static wl3_cpush_counts counts;
static wl3_turnlog_rate moved_rate, left_rate, bypass_rate;

static bool admit_line(wl3_turnlog_rate *rate, const char *kind) {
    unsigned dropped = 0;
    wl3_turnlog_verdict verdict = wl3_turnlog_rate_take(rate, GetTickCount64(), &dropped);
    if (verdict == WL3_TURNLOG_DROP) return false;
    if (dropped) wl3_log("car_path_push: %u %s lines were dropped by the rate limit", dropped, kind);
    if (verdict == WL3_TURNLOG_WRITE_LAST) wl3_log("car_path_push: the %s lines reach their limit after this one", kind);
    return true;
}
static bool alive(void *o) { return o && F(void *, o, OBJECT_NATIVE) != NULL; }
static bool is_a(Il2CppClass *k, void *o) { return k && assignable(k, class_of((Il2CppObject *)o)); }
static uint32_t net_of(void *mob) {
    void *boxed = NULL, *p;
    return wl3_ui_invoke_quiet(netid_m, mob, NULL, &boxed) && (p = wl3_ui_unbox(boxed)) != NULL ? *(uint32_t *)p : 0u;
}
static bool position_of(void *mob, float out[3]) {
    void *t = NULL, *boxed = NULL, *v;
    if (!wl3_ui_invoke_quiet(transform_m, mob, NULL, &t) || !t || !wl3_ui_invoke_quiet(position_m, t, NULL, &boxed) || !(v = wl3_ui_unbox(boxed)))
        return false;
    memcpy(out, v, sizeof(float) * 3);
    return isfinite(out[0]) && isfinite(out[1]) && isfinite(out[2]);
}
static wl3_cpush_copy copy_of(void *mob) {
    wl3_cpush_copy c;
    void *agent;
    unsigned char state;
    memset(&c, 0, sizeof(c));
    c.kind = is_a(car_class, mob) ? WL3_CPUSH_VEHICLE : is_a(pc_class, mob) ? WL3_CPUSH_PC : WL3_CPUSH_NPC;
    if (!(c.alive = alive(mob))) return c;
    state = F(unsigned char, mob, MOB_STATE);
    c.dead = state == STATE_DEAD;
    c.downed = state == STATE_UNCONSCIOUS || state == STATE_INCAPACITATED;
    agent = F(void *, mob, MOB_AGENT);
    c.has_agent = agent && F(void *, agent, AGENT_NAVMESH);
    c.skip_next_move = F(bool, mob, MOB_SKIP_NEXT_MOVE);
    c.in_fight = F(bool, mob, MOB_IN_COMBAT);
    return c;
}
static void *array_item(void *array, int index) {
    return index >= 0 && (size_t)index < F(size_t, array, ARRAY_LENGTH) ? F(void *, array, ARRAY_DATA + (size_t)index * sizeof(void *)) : NULL;
}
/* AIBehaviour.Clear runs each action's completion callback before shutting it down, and a callback can queue another
 * action, so the walk is the AIAction_Move to this destination, not any action left in the list. */
static bool move_queued(void *ai, const float to[3]) {
    void *list = F(void *, ai, AIB_ACTIONS), *items = list ? F(void *, list, LIST_ITEMS) : NULL;
    int n = items ? F(int, list, LIST_SIZE) : 0;
    for (int i = 0; i < n; ++i) {
        void *a = array_item(items, i);
        if (a && class_of((Il2CppObject *)a) == move_class && wl3_cpush_same_destination((const float *)((unsigned char *)a + MOVE_DESTINATION), to))
            return true;
    }
    return false;
}
static wl3_cpush_move walk(void *ai, wl3_cpush_line *l) {
    v3 at = {l->to[0], l->to[1], l->to[2]};
    bool no = false, yes = true;
    float zero = 0.0f;
    uint64_t none = 0;
    void *args[10] = {&at, &no, &yes, &zero, &no, &none, &none, &no, &zero, &no};
    bool ran = wl3_ui_invoke_quiet(move_m, ai, args, NULL) != 0;
    return wl3_cpush_walked(l, !ran, ran && move_queued(ai, l->to));
}
/* CommandMove enables the agent of a copy that can move before it tests the skip flag, and a downed party character can
 * move (only Npc and Car override Mob.IsAbleToMove), so a warp standing in for that walk enables it too. */
static void enable_agent_if_able(void *mob, void *agent) {
    const MethodInfo *able = virtual_of((Il2CppObject *)mob, able_m);
    void *nav = F(void *, agent, AGENT_NAVMESH), *boxed = NULL, *p, *args[1];
    bool yes = true;
    args[0] = &yes;
    if (able && nav && wl3_ui_invoke_quiet(able, mob, NULL, &boxed) && (p = wl3_ui_unbox(boxed)) != NULL && *(bool *)p)
        (void)wl3_ui_invoke_quiet(enable_m, nav, args, NULL);
}
static void warp(void *mob, wl3_cpush_line *l) {
    v3 at = {l->to[0], l->to[1], l->to[2]};
    void *agent = F(void *, mob, MOB_AGENT), *args[1] = {&at};
    float now[3];
    bool ran;
    if (agent && wl3_cpush_walk_skipped(l)) enable_agent_if_able(mob, agent);
    ran = agent && wl3_ui_invoke_quiet(warp_m, agent, args, NULL);
    wl3_cpush_warped(l, !ran, position_of(mob, now) ? now : NULL);
}
static bool set_square(void *mob, const float to[3]) {
    v3 at = {to[0], to[1], to[2]};
    void *args[1] = {&at};
    return wl3_ui_invoke_quiet(square_m, mob, args, NULL) != 0;
}
static bool admitted(wl3_cpush_outcome outcome) {
    switch (outcome) {
    case WL3_CPUSH_ENDS_WALKING:
    case WL3_CPUSH_ENDS_WARPED: return admit_line(&moved_rate, "move");
    case WL3_CPUSH_ENDS_LEFT: return admit_line(&left_rate, "stay");
    case WL3_CPUSH_ENDS_BYPASSED: return admit_line(&bypass_rate, "bypass");
    }
    return false;
}
static void report(const wl3_cpush_line *l) {
    char text[LINE_BYTES];
    wl3_cpush_count(&counts, l);
    if (!admitted(wl3_cpush_outcome_of(l))) return;
    (void)wl3_cpush_format(text, sizeof(text), l);
    wl3_log("car_path_push: %s", text);
}
static void follow(void *ai, const v3 *to) {
    void *mob = F(void *, ai, AIB_MOB);
    wl3_cpush_copy c;
    wl3_cpush_line l;
    wl3_cpush_move move;
    if (!mob) return;
    memset(&l, 0, sizeof(l));
    memcpy(l.to, to, sizeof(l.to));
    l.cause = alive(F(void *, mob, MOB_ZONE)) ? WL3_CPUSH_SHORT_SEARCH : WL3_CPUSH_NO_ZONE;
    c = copy_of(mob);
    l.kind = c.kind;
    if (c.alive) {
        l.net = net_of(mob);
        l.has_at = position_of(mob, l.at);
    }
    move = wl3_cpush_start(&c, bypass != 0, &l);
    if (move == WL3_CPUSH_WALK) move = walk(ai, &l);
    if (move == WL3_CPUSH_WARP) warp(mob, &l);
    if (wl3_cpush_takes_square(&c, &l)) l.square = set_square(mob, l.to) ? WL3_CPUSH_SQUARE_TAKEN : WL3_CPUSH_SQUARE_NOT_SET;
    report(&l);
}

static bool is_server_noted(const MethodInfo *m) {
    bool server = ((server_fn)wl3_rva(IS_SERVER_RVA))(m);
    if (!server && pending) pending->reached = true;
    return server;
}
static void command_path_detour(void *ai, v3 *origin, v3 *to, bool lucky, bool free_avoidance, const MethodInfo *m) {
    push p, *outer = pending;
    if (!free_avoidance || !ai || !to || !wl3_feature_active(&car_path_push)) {
        command_path_original(ai, origin, to, lucky, free_avoidance, m);
        return;
    }
    p.to = *to;
    p.reached = false;
    pending = &p;
    __try {
        command_path_original(ai, origin, to, lucky, free_avoidance, m);
    } __finally {
        pending = outer;
    }
    if (p.reached) follow(ai, &p.to);
}

int wl3_cpush_debug_bypass(int on) {
    if (!wl3_local_test() || !wl3_settings()->debug_hooks) return -1;
    if (on >= 0) {
        InterlockedExchange(&bypass, on != 0);
        wl3_log("car_path_push LOCAL TEST bypass=%ld (%s)", bypass,
                bypass ? "this peer leaves a copy the host's push didn't move where it is, as the base game does"
                       : "this peer moves such a copy to the host's spot again");
    }
    return (int)bypass;
}
bool wl3_cpush_active(void) { return wl3_feature_active(&car_path_push) != 0; }
void wl3_cpush_read(wl3_cpush_counts *out) {
    if (out) *out = counts;
}

/* AIBehaviour_Base.CommandPath(Vector3, Vector3, bool, bool) RVA 0xEC1D50: mov [rsp+20h],rsi (5 stolen, no relative
 * operand); push r12; push r14; push r15; sub rsp,90h; cmp byte [rip+...],0, its method's init flag. */
static const unsigned char command_path_bytes[] = {0x48, 0x89, 0x74, 0x24, 0x20, 0x41, 0x54, 0x41, 0x56, 0x41, 0x57, 0x48, 0x81,
                                                   0xec, 0x90, 0x00, 0x00, 0x00, 0x80, 0x3d, 0xbf, 0x15, 0xd2, 0x02, 0x00};
static const wl3_hook hooks[] = {
    {{"car_path_push.command_path", COMMAND_PATH_RVA, command_path_bytes, NULL, sizeof(command_path_bytes), NULL, 0}, 5,
     (void *)command_path_detour, &command_path_original},
};
/* xor ecx,ecx; call NetworkUtils.get_IsServer; test al,al; je to the return (a guest); mov rax,[rip+...], the host's grid
 * warp. The branch's only way in is the jne after CommandPath's freeAvoidancePath test (0xEC1F97). */
static const unsigned char is_server_bytes[] = {0x33, 0xc9, 0xe8, 0xe3, 0x54, 0xa8, 0xff, 0x84, 0xc0, 0x0f, 0x84,
                                                0xec, 0xfc, 0xff, 0xff, 0x48, 0x8b, 0x05, 0x64, 0xfd, 0xd5, 0x02};
static const wl3_fixup is_server_fixups[] = {{3, 7, WL3_REL32}, {11, 15, WL3_REL32}, {18, 22, WL3_RIP32}};
static const wl3_patch patches[] = {
    {{"car_path_push.is_server_call", 0xEC2266, is_server_bytes, NULL, sizeof(is_server_bytes), is_server_fixups, WL3_COUNT(is_server_fixups)}, 2, 5,
     WL3_CALL, NULL, 0, (void *)is_server_noted},
};
static const wl3_offset_check offsets[] = {
    {"UnityEngine", "Object", "m_CachedPtr", OBJECT_NATIVE},
    {"", "AIBehaviour", "mob", AIB_MOB},
    {"", "AIBehaviour", "actions", AIB_ACTIONS},
    {"", "Mob", "inCombat", MOB_IN_COMBAT},
    {"", "Mob", "combatZone", MOB_ZONE},
    {"", "Mob", "navMeshAgent", MOB_AGENT},
    {"", "Mob", "<mobState>k__BackingField", MOB_STATE},
    {"", "Mob", "<ShouldSkipNextCommandMove>k__BackingField", MOB_SKIP_NEXT_MOVE},
    {"", "MobNetworkNavMeshAgent", "navMeshAgent", AGENT_NAVMESH},
    {"", "AIAction_Move", "destination", MOVE_DESTINATION},
};
static int post(void) {
    Il2CppClass *base = wl3_class("", "AIBehaviour_Base");
    const MethodInfo *path_m = wl3_ui_method_rva(base, "CommandPath", COMMAND_PATH_RVA);
    const MethodInfo *server_m = wl3_ui_method_rva(wl3_class("", "NetworkUtils"), "get_IsServer", IS_SERVER_RVA);
    move_m = wl3_ui_method_rva(base, "CommandMove", COMMAND_MOVE_RVA);
    warp_m = wl3_ui_method_rva(wl3_class("", "MobNetworkNavMeshAgent"), "Warp", AGENT_WARP_RVA);
    square_m = wl3_ui_method_rva(wl3_class("", "Mob"), "SetCurrentSquareToPosition", SET_SQUARE_RVA);
    netid_m = wl3_method(wl3_class("UnityEngine.Networking", "NetworkBehaviour"), "get_netId", 0);
    transform_m = wl3_method(wl3_class("UnityEngine", "Component"), "get_transform", 0);
    position_m = wl3_method(wl3_class("UnityEngine", "Transform"), "get_position", 0);
    able_m = wl3_method(wl3_class("", "Mob"), "IsAbleToMove", 0);
    enable_m = wl3_method(wl3_class("UnityEngine", "Behaviour"), "set_enabled", 1);
    move_class = wl3_class("", "AIAction_Move");
    pc_class = wl3_class("", "Pc");
    car_class = wl3_class("", "Car");
    class_of = (Il2CppClass * (*)(Il2CppObject *)) wl3_il2cpp_export("il2cpp_object_get_class");
    assignable = (bool (*)(Il2CppClass *, Il2CppClass *))wl3_il2cpp_export("il2cpp_class_is_assignable_from");
    virtual_of = (const MethodInfo * (*)(Il2CppObject *, const MethodInfo *)) wl3_il2cpp_export("il2cpp_object_get_virtual_method");
    if (!path_m || !server_m || !move_m || !warp_m || !square_m || !netid_m || !transform_m || !position_m || !able_m || !enable_m || !move_class ||
        !pc_class || !car_class || !class_of || !assignable || !virtual_of || !wl3_list_field_layout_ok(wl3_class("", "AIBehaviour"), "actions")) {
        wl3_log("car_path_push post_init FAIL: AIBehaviour_Base.CommandPath at RVA 0x%X=%p, NetworkUtils.get_IsServer at 0x%X=%p, "
                "AIBehaviour_Base.CommandMove at 0x%X=%p, MobNetworkNavMeshAgent.Warp at 0x%X=%p, Mob.SetCurrentSquareToPosition at 0x%X=%p, "
                "get_netId=%p, get_transform=%p, get_position=%p, Mob.IsAbleToMove=%p, Behaviour.set_enabled=%p, AIAction_Move=%p, Pc=%p, "
                "Car=%p, the il2cpp class and virtual-method exports or AIBehaviour.actions' list layout not resolved; a guest's copy keeps the "
                "base game's push",
                COMMAND_PATH_RVA, (void *)path_m, IS_SERVER_RVA, (void *)server_m, COMMAND_MOVE_RVA, (void *)move_m, AGENT_WARP_RVA, (void *)warp_m,
                SET_SQUARE_RVA, (void *)square_m, (void *)netid_m, (void *)transform_m, (void *)position_m, (void *)able_m, (void *)enable_m,
                (void *)move_class, (void *)pc_class, (void *)car_class);
        return 0;
    }
    wl3_log("car_path_push ready: on a guest, a copy that the host's push out of a vehicle's path leaves where it was (no fight grid here, or its "
            "own search found under 2 nodes) walks to the host's spot, or is warped there through its agent when it can't walk");
    return 1;
}
static const char *const deps[] = {"ui_api"};
static wl3_feature car_path_push = {"car_path_push", 0, patches, WL3_COUNT(patches), hooks, WL3_COUNT(hooks), offsets, WL3_COUNT(offsets), post, deps,
                                    WL3_COUNT(deps), 0, 0};
WL3_REGISTER(car_path_push);
