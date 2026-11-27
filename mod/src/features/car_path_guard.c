/* NetworkAI.RpcCommandPathCar and RpcCommandPathCarWithPushes run AIBehaviour_Base.CommandPathCar (0x180EC19F0) and
 * CommandPathCarWithPushes (0x180EC1640) on each copy: CombatAStarZone.Search for the vehicle, a CombatPath from its
 * nodes, RotateVehicleToGrid, an AIAction_PathCar. Search returns an empty list when the closed set closes the
 * vehicle's start, and CombatPath(List,int) then leaves destination null, which RotateVehicleToGrid dereferences first.
 * CommandPath tests its own search (1 < count) and walks a one-node path instead; the vehicle commands don't.
 *
 * car_path_fallback: CommandPathCar's RotateVehicleToGrid call (0x180EC1BCA) goes through rotate_or_skip, which also
 * allocates the AIAction_PathCar the next instructions build; the allocation's 12 bytes after it become
 * `test rax,rax; je 0x180EC1D00`. A path of fewer than two nodes skips the rotation and the move: rotate_or_skip
 * returns NULL and the jump lands on the command's only exit, which sets combatActionState 3 (with no action left,
 * AIBehaviour_PcCombat.AiUpdate sets it back to 2, as after a move). CommandPathCarWithPushes, whose only senders are
 * NPC vehicles' AI, keeps the base game's code. */
#include "../core/framework.h"
#include "../core/il2cpp.h"
#include "../game/players.h"
#include "ui_api.h"
#include "car_path_guard_logic.h"
#include "car_path_probe.h"
#include "car_path_trace_api.h"
#include "combat_turnlog_logic.h"
#include <intrin.h>
#include <stdbool.h>
#include <string.h>

#define F(t, p, o) (*(t *)((unsigned char *)(p) + (o)))
#define ASTAR_ZONE_FIGHT 0x20u
#define MOB_SQUARE_SHAPE 0x80u
#define MOB_IN_COMBAT 0x84u
#define MOB_ZONE 0x88u
#define MOB_ACTION_STATE 0x120u
#define ZONE_CURRENT_FACTION 0xB4u
#define GAME_CAR 0x90u
#define INPUT_SELECTED 0x58u
#define AIB_MOB 0x30u
#define ASTAR_LAST_CLOSED 0x40u
#define PATH_NODES 0x10u
#define LIST_SIZE 0x18u
#define ACTING_STATE 3
#define MOB_STATE 0x10Cu
#define MOB_COMBAT_AI 0x158u
#define NPC_IGNORE_COMBAT 0x539u
#define AI_WEIGHTS 0xB0u
#define WEIGHTS_CAN_MOVE 0xE5u
#define NODE_ID 0x10u
#define SEARCH_RVA 0x10306C0u
#define ROTATE_RVA 0xEC4CA0u
#define NODE_BY_POSITION_RVA 0x1033920u
#define NPC_ABLE_TO_MOVE_RVA 0x94D580u
#define NPC_SPAWNER 0x478u
#define PATROL_POINTS 0x20u
#define PATROL_LOOP_MODE 0x28u
#define ARRAY_LENGTH 0x18u
#define ARRAY_ITEMS 0x20u
#define COMPONENT_BY_TYPE_RVA 0x23E8150u
#define OBJECT_NATIVE 0x10u
#define CRITTER_LINE 320u
#define ZONES 8u
/* config_log.c formats a line into 1600 bytes, prefix included. */
#define TRACE_LINE (1600u - sizeof("car_path_trace: ") + 1u)

static wl3_feature car_path_guard, car_path_fallback, car_path_trace, car_path_critters;
typedef struct { float x, y, z; } v3;
typedef void *(*search_fn)(void *, void *, v3 *, v3 *, bool, bool, int, float, bool, float, const MethodInfo *);
typedef void (*rotate_fn)(void *, void *, const MethodInfo *);
typedef void *(*node_fn)(void *, v3 *, bool, const MethodInfo *);
static search_fn search_original;
static rotate_fn rotate_original;
static node_fn node_original;
static Il2CppClass *path_car_class, *game_class, *has_class, *npc_combat_class;
static FieldInfo *game_field, *has_car_field;
static Il2CppClass *(*class_of)(Il2CppObject *);
static bool (*assignable)(Il2CppClass *, Il2CppClass *);
static Il2CppClass *wander_class, *patrol_class;
static const MethodInfo *component_m;
static const void *(*class_type)(Il2CppClass *);
static Il2CppObject *(*type_object)(const void *);
static const MethodInfo *netid_m;
static wl3_turnlog_rate clear_rate, search_rate, skip_rate, critter_rate;
static wl3_cpg_critters_seen critters_seen;

typedef struct {
    const void *zone;
    uint32_t mob, caller_rva;
} built_record;
static built_record built[ZONES];
static size_t built_next;
static wl3_cpg_flight flight;
static uint32_t flight_mob, flight_net;
static wl3_cpg_watch watch;
static uint32_t watch_mob, watch_net;
static bool watch_commanded, watch_moved, searching;
static uint64_t watch_opened_ms;

static bool admit_line(wl3_turnlog_rate *rate, const char *feature) {
    unsigned dropped = 0;
    wl3_turnlog_verdict verdict = wl3_turnlog_rate_take(rate, GetTickCount64(), &dropped);
    if (verdict == WL3_TURNLOG_DROP) return false;
    if (dropped) wl3_log("%s: %u lines were dropped by the rate limit", feature, dropped);
    if (verdict == WL3_TURNLOG_WRITE_LAST) wl3_log("%s: the lines reach their limit after this one", feature);
    return true;
}
/* The mob may be a destroyed one; its net id then doesn't resolve. */
static bool net_of(void *mob, uint32_t *net) {
    void *boxed = NULL, *p;
    *net = 0;
    if (!mob || !netid_m || !wl3_ui_invoke_quiet(netid_m, mob, NULL, &boxed) || !(p = wl3_ui_unbox(boxed))) return false;
    *net = *(uint32_t *)p;
    return true;
}
static wl3_cpg_ref ref_of(void *mob) {
    wl3_cpg_ref r = {WL3_CPG_REF_NONE, 0};
    if (mob) r.kind = net_of(mob, &r.net) && r.net ? WL3_CPG_REF_NET : WL3_CPG_REF_GONE;
    return r;
}
static int list_count(void *list) { return list ? F(int, list, LIST_SIZE) : -1; }

static void (*mob_moved_original)(void *, void *, void *, const MethodInfo *);
static void mob_moved_detour(void *zone, void *mob, void *from, const MethodInfo *m) {
    void **slot;
    wl3_cpg_ref before = {WL3_CPG_REF_NONE, 0};
    uint32_t net = 0;
    int shape;
    bool line;
    char text[256];
    if (!wl3_feature_active(&car_path_guard) || !zone || !mob) {
        mob_moved_original(zone, mob, from, m);
        return;
    }
    slot = &F(void *, zone, ASTAR_LAST_CLOSED);
    shape = F(int, mob, MOB_SQUARE_SHAPE);
    if (!wl3_cpg_clears(*slot, mob, shape)) {
        mob_moved_original(zone, mob, from, m);
        return;
    }
    if ((line = admit_line(&clear_rate, "car_path_guard")) != false) {
        before = ref_of(*slot);
        (void)net_of(mob, &net);
    }
    mob_moved_original(zone, mob, from, m);
    if (*slot != mob) return;
    if (!wl3_store_reference((Il2CppObject *)zone, slot, NULL)) {
        if (line) wl3_log("car_path_guard: net=%u: the closed set's stamp couldn't be cleared", net);
        return;
    }
    if (!line) return;
    (void)wl3_cpg_format_cleared(text, sizeof(text), net, shape, &before);
    wl3_log("car_path_guard: %s", text);
}

static built_record *built_for(const void *zone) {
    for (size_t i = 0; i < ZONES; ++i)
        if (built[i].zone == zone) return &built[i];
    return NULL;
}
static void record_build(const void *zone, void *mob, uint32_t caller_rva) {
    built_record *b = built_for(zone);
    if (!b) {
        b = &built[built_next];
        built_next = (built_next + 1) % ZONES;
        if (b->mob) wl3_gc_free(b->mob);
        b->zone = zone;
        b->mob = 0;
    }
    if (b->mob) wl3_gc_free(b->mob);
    b->mob = mob ? wl3_gc_handle((Il2CppObject *)mob, 0) : 0;
    b->caller_rva = caller_rva;
}
wl3_cpg_built wl3_car_path_last_build(const void *zone) {
    wl3_cpg_built out = {false, NULL, 0};
    built_record *b = built_for(zone);
    if (!b) return out;
    out.known = true;
    out.mob = b->mob ? wl3_gc_target(b->mob) : NULL;
    out.caller_rva = b->caller_rva;
    return out;
}
static wl3_cpg_ref built_ref(const wl3_cpg_built *b) {
    wl3_cpg_ref unknown = {WL3_CPG_REF_UNKNOWN, 0};
    return b->known ? ref_of(b->mob) : unknown;
}
static void flight_end(void) {
    if (flight_mob) wl3_gc_free(flight_mob);
    flight_mob = 0;
    flight.on = false;
}
static void flight_begin(void *vehicle, uint32_t net) {
    if (!wl3_debug_enabled()) return;
    flight_end();
    if (!(flight_mob = wl3_gc_handle((Il2CppObject *)vehicle, 0))) return;
    flight_net = net;
    wl3_cpg_flight_begin(&flight, GetTickCount64());
}
static bool flight_step(void) {
    void *vehicle;
    wl3_cpg_flight_verdict v;
    if (!flight.on) return false;
    vehicle = flight_mob ? wl3_gc_target(flight_mob) : NULL;
    v = wl3_cpg_flight_step(&flight, vehicle && wl3_ui_alive(vehicle), vehicle && F(int, vehicle, MOB_ACTION_STATE) == ACTING_STATE, GetTickCount64());
    if (v == WL3_CPG_FLIGHT_ENDED) flight_end();
    return v == WL3_CPG_FLIGHT_ON;
}
static void watch_flush(void) {
    char text[256];
    unsigned held = wl3_cpg_watch_held(&watch);
    if (!watch.total) return;
    (void)wl3_cpg_format_window(text, sizeof(text), watch_net, watch_commanded, watch.total, held);
    wl3_debug("car_path_trace: %s", text);
    for (unsigned i = 0; i < held; ++i) {
        (void)wl3_cpg_format_build(text, sizeof(text), wl3_cpg_watch_at(&watch, i), watch.total, watch_net);
        wl3_debug("car_path_trace: %s", text);
    }
    wl3_cpg_watch_open(&watch);
}
static void watch_end(void) {
    watch_flush();
    if (watch_mob) wl3_gc_free(watch_mob);
    watch_mob = 0;
}
static void watch_begin(void *vehicle, uint32_t net, bool commanded) {
    if (!wl3_debug_enabled()) return;
    watch_end();
    watch_mob = wl3_gc_handle((Il2CppObject *)vehicle, 0);
    watch_net = net;
    watch_commanded = commanded;
    watch_moved = searching = false;
    watch_opened_ms = GetTickCount64();
}
static void *game_car(void) {
    void *game = wl3_ui_singleton("", "Game");
    return game ? F(void *, game, GAME_CAR) : NULL;
}
static void *selected_vehicle(void) {
    void *input = wl3_ui_singleton("", "InputManager"), *car = game_car();
    return car && input && F(void *, input, INPUT_SELECTED) == car && F(bool, car, MOB_IN_COMBAT) ? car : NULL;
}
static bool players_turn(void *fight) { return fight && wl3_is_player_faction(F(int, fight, ZONE_CURRENT_FACTION)); }
/* Only raw reads come before the players'-turn test: the host's NPC ability scoring builds many times an NPC turn. */
static void trace_build(void *zone, void *mob, int shape, uint32_t caller_rva) {
    void *vehicle = watch_mob ? wl3_gc_target(watch_mob) : NULL;
    void *fight = vehicle ? F(void *, vehicle, MOB_ZONE) : zone ? F(void *, zone, ASTAR_ZONE_FIGHT) : NULL;
    bool in_flight = flight_step(), fighting = fight && (!vehicle || F(bool, vehicle, MOB_IN_COMBAT));
    /* Bounded so a search that throws, skipping the reset after it, can't label later builds. */
    bool in_search = vehicle && searching && GetTickCount64() - watch_opened_ms < WL3_CPG_FLIGHT_START_MS;
    uint32_t net = 0;
    wl3_cpg_build_when when;
    wl3_cpg_build b;
    if (!wl3_cpg_build_watched(in_search, in_flight, vehicle && watch_commanded, watch_moved, fighting, fighting && players_turn(fight), &when)) {
        if (vehicle && !fighting) watch_end();
        return;
    }
    if (!vehicle) {
        if (!(vehicle = selected_vehicle()) || !players_turn(F(void *, vehicle, MOB_ZONE))) return;
        (void)net_of(vehicle, &net);
        watch_begin(vehicle, net, false);
    }
    if (!wl3_ui_alive(vehicle)) {
        watch_end();
        return;
    }
    b.mob = ref_of(mob);
    b.shape = shape;
    b.caller_rva = caller_rva;
    b.ms = (uint32_t)(GetTickCount64() - watch_opened_ms);
    b.when = when;
    b.ordinal = 0;
    wl3_cpg_watch_add(&watch, &b);
}
static void (*generate_closed_original)(void *, void *, int, bool, bool, const MethodInfo *);
static void generate_closed_detour(void *zone, void *mob, int shape, bool include_mobs, bool force_sizes, const MethodInfo *m) {
    uint32_t caller;
    if (wl3_feature_active(&car_path_trace)) {
        caller = wl3_rva_of(_ReturnAddress());
        record_build(zone, mob, caller);
        if (wl3_debug_enabled()) trace_build(zone, mob, shape, caller);
    }
    generate_closed_original(zone, mob, shape, include_mobs, force_sizes, m);
}
static uint32_t elapsed_us(const LARGE_INTEGER *from) {
    LARGE_INTEGER now, frequency;
    if (!QueryPerformanceFrequency(&frequency) || frequency.QuadPart <= 0 || !QueryPerformanceCounter(&now)) return 0;
    return (uint32_t)((now.QuadPart - from->QuadPart) * 1000000 / frequency.QuadPart);
}
static void *node_of(const v3 *pos) {
    float p[3] = {pos->x, pos->y, pos->z};
    return wl3_cpg_probe_node_at(p);
}
static void *traced_search(bool pushes, void *zone, void *mob, v3 *start, v3 *goal, bool ladders, bool limit, int ap, float speed, bool anywhere, float range,
                           const MethodInfo *m) {
    void *list, *stamp = NULL, *start_node, *goal_node;
    static wl3_cpg_search s;
    wl3_cpg_built before, after;
    LARGE_INTEGER began;
    bool line, car;
    char text[TRACE_LINE];
    if (!wl3_feature_active(&car_path_trace) || !zone || !mob) return search_original(zone, mob, start, goal, ladders, limit, ap, speed, anywhere, range, m);
    memset(&s, 0, sizeof(s));
    line = admit_line(&search_rate, "car_path_trace");
    car = wl3_debug_enabled() && mob == game_car();
    if (line || car) (void)net_of(mob, &s.vehicle);
    if (line) {
        stamp = F(void *, zone, ASTAR_LAST_CLOSED);
        s.pushes = pushes;
        s.shape = F(int, mob, MOB_SQUARE_SHAPE);
        s.stamped = ref_of(stamp);
        before = wl3_car_path_last_build(zone);
        s.built = built_ref(&before);
        s.built_rva = before.caller_rva;
    }
    if (car) watch_begin(mob, s.vehicle, true);
    searching = car;
    list = search_original(zone, mob, start, goal, ladders, limit, ap, speed, anywhere, range, m);
    searching = false;
    if (car && (watch_moved = wl3_cpg_path_usable(list_count(list))) != false) flight_begin(mob, s.vehicle);
    if (line) {
        s.count = list_count(list);
        after = wl3_car_path_last_build(zone);
        s.built_after = built_ref(&after);
        s.built_after_rva = after.caller_rva;
        (void)QueryPerformanceCounter(&began);
        start_node = node_of(start);
        goal_node = node_of(goal);
        s.use = wl3_cpg_use(start_node && start_node == goal_node, stamp, F(void *, zone, ASTAR_LAST_CLOSED), mob);
        wl3_cpg_probe(zone, start_node, s.shape, &after, &s.start);
        wl3_cpg_probe(zone, goal_node, s.shape, &after, &s.goal);
        s.probe_us = elapsed_us(&began);
        (void)wl3_cpg_format(text, sizeof(text), &s);
        wl3_log("car_path_trace: %s", text);
    }
    return list;
}
static void *car_search(void *zone, void *mob, v3 *start, v3 *goal, bool ladders, bool limit, int ap, float speed, bool anywhere, float range, const MethodInfo *m) {
    return traced_search(false, zone, mob, start, goal, ladders, limit, ap, speed, anywhere, range, m);
}
static void *pushes_search(void *zone, void *mob, v3 *start, v3 *goal, bool ladders, bool limit, int ap, float speed, bool anywhere, float range,
                           const MethodInfo *m) {
    return traced_search(true, zone, mob, start, goal, ladders, limit, ap, speed, anywhere, range, m);
}

static int path_count(void *path) { return path ? list_count(F(void *, path, PATH_NODES)) : -1; }
static void *rotate_or_skip(void *ai, void *path, const MethodInfo *m) {
    int count = -1;
    uint32_t net = 0;
    void *action;
    if (!wl3_feature_active(&car_path_fallback) || wl3_cpg_path_usable(count = path_count(path))) {
        rotate_original(ai, path, m);
        if ((action = path_car_class ? wl3_object_new(path_car_class) : NULL) != NULL) return action;
        (void)net_of(ai ? F(void *, ai, AIB_MOB) : NULL, &net);
        if (admit_line(&skip_rate, "car_path_fallback"))
            wl3_log("car_path_fallback: net=%u: the move's AIAction_PathCar couldn't be allocated, so the move is skipped", net);
        return NULL;
    }
    (void)net_of(ai ? F(void *, ai, AIB_MOB) : NULL, &net);
    if (admit_line(&skip_rate, "car_path_fallback"))
        wl3_log("car_path_fallback: net=%u: the search found %d nodes, so the move is skipped instead of throwing in RotateVehicleToGrid; the copy stays "
                "where it is",
                net, count);
    return NULL;
}

/* As Npc.IsAbleToMove reads it (its code is checked at post_init); where that method would throw, the result is unread. */
static wl3_cpg_mobility mobility_of(void *npc) {
    void *ai = F(void *, npc, MOB_COMBAT_AI), *weights;
    Il2CppClass *c;
    if (!ai || !(c = class_of((Il2CppObject *)ai)) || !assignable(npc_combat_class, c) || !(weights = F(void *, ai, AI_WEIGHTS))) return WL3_CPG_MOBILITY_UNREAD;
    return F(bool, weights, WEIGHTS_CAN_MOVE) ? WL3_CPG_MOBILITY_CAN : WL3_CPG_MOBILITY_CANNOT;
}
static wl3_cpg_part part_of(void *spawner, Il2CppClass *c, void **found) {
    void *args[1] = {type_object(class_type(c))};
    *found = NULL;
    if (!args[0] || !wl3_ui_invoke_quiet(component_m, spawner, args, found)) return WL3_CPG_PART_UNREAD;
    return *found ? WL3_CPG_PART_FOUND : WL3_CPG_PART_NONE;
}
/* Unity's null test: in this build op_Inequality and op_Implicit against null come down to IsNativeObjectAlive, which is
 * m_CachedPtr != 0 for every Object (0x2544F49). */
static bool alive(void *o) { return o && F(void *, o, OBJECT_NATIVE) != NULL; }
/* As AIBehaviour_NpcBase.Init (0x1166A40) reads the spawner on the host. */
static wl3_cpg_spawn spawn_of(void *npc) {
    wl3_cpg_spawn s;
    void *spawner = F(void *, npc, NPC_SPAWNER), *wander, *patrol, *points;
    memset(&s, 0, sizeof(s));
    if (!(s.live_spawner = alive(spawner))) return s;
    s.wander = part_of(spawner, wander_class, &wander);
    if ((s.patrol = part_of(spawner, patrol_class, &patrol)) != WL3_CPG_PART_FOUND) return s;
    s.loop_mode = F(int, patrol, PATROL_LOOP_MODE);
    if (!(points = F(void *, patrol, PATROL_POINTS))) return s;
    for (uintptr_t i = 0, n = F(uintptr_t, points, ARRAY_LENGTH); i < n; ++i)
        if (alive(F(void *, points, ARRAY_ITEMS + i * sizeof(void *)))) ++s.live_points;
    return s;
}
static wl3_cpg_critter critter_of(void *zone, void *npc) {
    wl3_cpg_critter c;
    wl3_cpg_spawn s;
    void *game = NULL, *stamp = F(void *, zone, ASTAR_LAST_CLOSED);
    memset(&c, 0, sizeof(c));
    c.for_car = stamp && wl3_static_read(game_class, game_field, &game) && game && F(void *, game, GAME_CAR) == stamp;
    if (!c.for_car) return c;
    if (!wl3_static_read(has_class, has_car_field, &c.has_car)) c.has_car = false;
    c.shape = F(int, npc, MOB_SQUARE_SHAPE);
    c.state = F(unsigned char, npc, MOB_STATE);
    c.ambient = F(bool, npc, NPC_IGNORE_COMBAT);
    if (!wl3_cpg_critter_in_scope(&c)) return c;
    c.mobility = mobility_of(npc);
    s = spawn_of(npc);
    c.motion = wl3_cpg_motion_of(&s);
    return c;
}
static void note_critter(void *npc, void *node, const wl3_cpg_critter *c, wl3_cpg_critter_verdict v) {
    uint32_t net = 0;
    unsigned dropped = 0;
    wl3_turnlog_verdict take;
    int x = F(int, node, NODE_ID), z = F(int, node, NODE_ID + 4);
    char text[CRITTER_LINE];
    if (!wl3_debug_enabled() || !wl3_cpg_critter_news(&critters_seen, (uintptr_t)npc, x, z, v)) return;
    if ((take = wl3_turnlog_rate_take(&critter_rate, GetTickCount64(), &dropped)) == WL3_TURNLOG_DROP) return;
    wl3_cpg_critter_seen(&critters_seen, (uintptr_t)npc, x, z, v);
    if (dropped) wl3_debug("car_path_critters: %u lines were dropped by the rate limit", dropped);
    (void)net_of(npc, &net);
    (void)wl3_cpg_format_critter(text, sizeof(text), net, x, z, c, v);
    wl3_debug("car_path_critters: %s", text);
    if (take == WL3_TURNLOG_WRITE_LAST) wl3_debug("car_path_critters: the lines reach their limit after this one");
}
/* The loop's call passes findClosest false and no MethodInfo (xor r8d,r8d; xor r9d,r9d), which the patched bytes replace
 * with the zone and the Npc. A NULL node is the loop's own way past an Npc: nothing is closed or recorded for it. */
static void *npc_node(void *astar, v3 *pos, void *zone, void *npc) {
    wl3_cpg_critter c;
    wl3_cpg_critter_verdict v;
    void *node;
    if (!wl3_feature_active(&car_path_critters) || !zone || !npc) return node_original(astar, pos, false, NULL);
    if (!(node = node_original(astar, pos, false, NULL))) return NULL;
    c = critter_of(zone, npc);
    v = wl3_cpg_critter_decide(&c);
    if (v == WL3_CPG_CRITTER_CLOSED) return node;
    note_critter(npc, node, &c, v);
    return v == WL3_CPG_CRITTER_OPEN ? NULL : node;
}

/* hookgen.py 0x1029C10 --min 5 --expect 24: mov [rsp+8],rbx; push rdi; sub rsp,20h; mov rbx,rdx; mov rdi,rcx;
 * test rdx,rdx; je; xor r8d,r8d (the first 20 bytes occur 140 times in the image) */
static const unsigned char mob_moved_expected[] = {0x48, 0x89, 0x5c, 0x24, 0x08, 0x57, 0x48, 0x83, 0xec, 0x20, 0x48, 0x8b,
                                                   0xda, 0x48, 0x8b, 0xf9, 0x48, 0x85, 0xd2, 0x74, 0x26, 0x45, 0x33, 0xc0};
static const wl3_hook guard_hooks[] = {
    {{"car_path_guard.handle_mob_moved", 0x1029C10, mob_moved_expected, NULL, sizeof(mob_moved_expected), NULL, 0}, 5, (void *)mob_moved_detour,
     &mob_moved_original},
};
/* mov rcx,rbp; mov [rsp+78h],edx; mov rdx,rbx; mov [rsp+28h],r14b / r15b; mov [rsp+20h],r13b / r12b; call Search;
 * mov rcx,[rdi+30h]; mov rbp,rax / mov rsi,rax; test rcx,rcx; je (the NullReferenceException) */
static const unsigned char car_search_bytes[] = {0x48, 0x8b, 0xcd, 0x89, 0x54, 0x24, 0x78, 0x48, 0x8b, 0xd3, 0x44, 0x88, 0x74, 0x24,
                                                 0x28, 0x44, 0x88, 0x6c, 0x24, 0x20, 0xe8, 0x89, 0xeb, 0x16, 0x00, 0x48, 0x8b, 0x4f,
                                                 0x30, 0x48, 0x8b, 0xe8, 0x48, 0x85, 0xc9, 0x0f, 0x84, 0xfc, 0x01, 0x00, 0x00};
static const unsigned char pushes_search_bytes[] = {0x48, 0x8b, 0xcd, 0x89, 0x54, 0x24, 0x78, 0x48, 0x8b, 0xd3, 0x44, 0x88, 0x7c, 0x24,
                                                    0x28, 0x44, 0x88, 0x64, 0x24, 0x20, 0xe8, 0x38, 0xef, 0x16, 0x00, 0x48, 0x8b, 0x4f,
                                                    0x30, 0x48, 0x8b, 0xf0, 0x48, 0x85, 0xc9, 0x0f, 0x84, 0x4f, 0x02, 0x00, 0x00};
static const wl3_fixup search_fixups[] = {{21, 25, WL3_REL32}, {37, 41, WL3_REL32}};
static const wl3_patch trace_patches[] = {
    {{"car_path_trace.car_search", 0xEC1B1E, car_search_bytes, NULL, sizeof(car_search_bytes), search_fixups, WL3_COUNT(search_fixups)}, 20, 5, WL3_CALL,
     NULL, 0, (void *)car_search},
    {{"car_path_trace.pushes_search", 0xEC176F, pushes_search_bytes, NULL, sizeof(pushes_search_bytes), search_fixups, WL3_COUNT(search_fixups)}, 20, 5,
     WL3_CALL, NULL, 0, (void *)pushes_search},
};
/* mov r8,[rdi]; mov rcx,rdi; mov rdx,[r8+308h]; call [r8+300h] (AIBehaviour.Clear); xor r8d,r8d; mov rdx,rsi;
 * mov rcx,rdi; call RotateVehicleToGrid */
static const unsigned char rotate_bytes[] = {0x4c, 0x8b, 0x07, 0x48, 0x8b, 0xcf, 0x49, 0x8b, 0x90, 0x08, 0x03, 0x00, 0x00, 0x41, 0xff, 0x90, 0x00,
                                             0x03, 0x00, 0x00, 0x45, 0x33, 0xc0, 0x48, 0x8b, 0xd6, 0x48, 0x8b, 0xcf, 0xe8, 0xd1, 0x30, 0x00, 0x00};
static const wl3_fixup rotate_fixups[] = {{30, 34, WL3_REL32}};
/* mov rcx,[rip+AIAction_PathCar_TypeInfo]; call the allocator; xor edx,edx; mov rcx,rax; mov rbx,rax;
 * mov dword [rax+30h],-1.0f. The first 12 bytes become test rax,rax; je 0x180EC1D00; three nops. */
static const unsigned char allocate_bytes[] = {0x48, 0x8b, 0x0d, 0x22, 0xfe, 0xd5, 0x02, 0xe8, 0x55, 0xf6, 0x42, 0xff, 0x33, 0xd2,
                                               0x48, 0x8b, 0xc8, 0x48, 0x8b, 0xd8, 0xc7, 0x40, 0x30, 0x00, 0x00, 0x80, 0xbf};
static const unsigned char no_path_exit[] = {0x48, 0x85, 0xc0, 0x0f, 0x84, 0x28, 0x01, 0x00, 0x00, 0x90, 0x90, 0x90};
static const wl3_fixup allocate_fixups[] = {{3, 7, WL3_RIP32}, {8, 12, WL3_REL32}};
static const wl3_patch fallback_patches[] = {
    {{"car_path_fallback.rotate_call", 0xEC1BAD, rotate_bytes, NULL, sizeof(rotate_bytes), rotate_fixups, WL3_COUNT(rotate_fixups)}, 29, 5, WL3_CALL, NULL, 0,
     (void *)rotate_or_skip},
    {{"car_path_fallback.no_path_exit", 0xEC1BCF, allocate_bytes, NULL, sizeof(allocate_bytes), allocate_fixups, WL3_COUNT(allocate_fixups)}, 0,
     sizeof(no_path_exit), WL3_BYTES, no_path_exit, 0, NULL},
};
/* hookgen.py 0x1025930 --min 5 --expect 44: mov [rsp+20h],r9b (the first 32 bytes, the register spills and pushes, occur
 * twice in the image) */
static const unsigned char generate_closed_expected[] = {0x44, 0x88, 0x4c, 0x24, 0x20, 0x44, 0x89, 0x44, 0x24, 0x18, 0x48, 0x89, 0x54, 0x24, 0x10,
                                                         0x48, 0x89, 0x4c, 0x24, 0x08, 0x55, 0x53, 0x56, 0x57, 0x41, 0x54, 0x41, 0x55, 0x41, 0x56,
                                                         0x41, 0x57, 0x48, 0x81, 0xec, 0x28, 0x01, 0x00, 0x00, 0x48, 0x8d, 0x6c, 0x24, 0x30};
static const wl3_hook trace_hooks[] = {
    {{"car_path_trace.generate_closed", 0x1025930, generate_closed_expected, NULL, sizeof(generate_closed_expected), NULL, 0}, 5,
     (void *)generate_closed_detour, &generate_closed_original},
};
/* GenerateClosed's two Game.npcs loops (with square sizes from 0x1028534, without from 0x10283A2; a build runs one), for an
 * Npc that isn't Dead and has ignoreCombat, after its transform's position: test rdi,rdi (the CombatAStar instance); je;
 * the position's copy; xor r9d,r9d; xor r8d,r8d, which become mov r9,rbx (the Npc); mov r8,r13 (the zone). Then
 * lea rdx,[rbp+40h]; mov rcx,rdi; call GetNodeByPosition, which goes to npc_node; mov rdi,rax; test rax,rax; je to the
 * next Npc. */
static const unsigned char sized_args_bytes[] = {0x48, 0x85, 0xff, 0x0f, 0x84, 0xce, 0x06, 0x00, 0x00, 0xf2, 0x0f, 0x10, 0x00, 0xf2, 0x0f,
                                                 0x11, 0x45, 0x40, 0x8b, 0x40, 0x08, 0x89, 0x45, 0x48, 0x45, 0x33, 0xc9, 0x45, 0x33, 0xc0};
static const unsigned char plain_args_bytes[] = {0x48, 0x85, 0xff, 0x0f, 0x84, 0x36, 0x08, 0x00, 0x00, 0xf2, 0x0f, 0x10, 0x00, 0xf2, 0x0f,
                                                 0x11, 0x45, 0x40, 0x8b, 0x40, 0x08, 0x89, 0x45, 0x48, 0x45, 0x33, 0xc9, 0x45, 0x33, 0xc0};
static const unsigned char npc_args[] = {0x4c, 0x8b, 0xcb, 0x4d, 0x8b, 0xc5};
static const wl3_fixup args_fixups[] = {{5, 9, WL3_REL32}};
static const unsigned char sized_node_bytes[] = {0x48, 0x8d, 0x55, 0x40, 0x48, 0x8b, 0xcf, 0xe8, 0xf6, 0xb2, 0x00,
                                                 0x00, 0x48, 0x8b, 0xf8, 0x48, 0x85, 0xc0, 0x74, 0x71};
static const unsigned char plain_node_bytes[] = {0x48, 0x8d, 0x55, 0x40, 0x48, 0x8b, 0xcf, 0xe8, 0x88, 0xb4, 0x00,
                                                 0x00, 0x48, 0x8b, 0xf8, 0x48, 0x85, 0xc0, 0x74, 0x71};
static const wl3_fixup node_fixups[] = {{8, 12, WL3_REL32}, {19, 20, WL3_REL8}};
static const wl3_patch critter_patches[] = {
    {{"car_path_critters.sized_args", 0x1028600, sized_args_bytes, NULL, sizeof(sized_args_bytes), args_fixups, WL3_COUNT(args_fixups)}, 24,
     sizeof(npc_args), WL3_BYTES, npc_args, 0, NULL},
    {{"car_path_critters.sized_node", 0x102861E, sized_node_bytes, NULL, sizeof(sized_node_bytes), node_fixups, WL3_COUNT(node_fixups)}, 7, 5, WL3_CALL,
     NULL, 0, (void *)npc_node},
    {{"car_path_critters.plain_args", 0x102846E, plain_args_bytes, NULL, sizeof(plain_args_bytes), args_fixups, WL3_COUNT(args_fixups)}, 24,
     sizeof(npc_args), WL3_BYTES, npc_args, 0, NULL},
    {{"car_path_critters.plain_node", 0x102848C, plain_node_bytes, NULL, sizeof(plain_node_bytes), node_fixups, WL3_COUNT(node_fixups)}, 7, 5, WL3_CALL,
     NULL, 0, (void *)npc_node},
};
/* Npc.IsAbleToMove from its read of combatAi: the AIBehaviour_NpcCombat test, aiWeights, then its canMove byte returned. */
static const unsigned char able_to_move_body[] = {
    0x48, 0x8b, 0x93, 0x58, 0x01, 0x00, 0x00, 0x48, 0x85, 0xd2, 0x74, 0x7f, 0x4c, 0x8b, 0x15, 0xe1, 0x4a, 0x2d, 0x03, 0x4c, 0x8b, 0x1a, 0x41, 0x0f,
    0xb6, 0x8a, 0x28, 0x01, 0x00, 0x00, 0x44, 0x8b, 0xc9, 0x41, 0x38, 0x8b, 0x28, 0x01, 0x00, 0x00, 0x72, 0x12, 0x49, 0x8b, 0x83, 0xc8, 0x00, 0x00,
    0x00, 0x4c, 0x39, 0x54, 0xc8, 0xf8, 0x75, 0x04, 0xb3, 0x01, 0xeb, 0x02, 0x32, 0xdb, 0x45, 0x33, 0xc0, 0x84, 0xdb, 0x41, 0x8b, 0xc0, 0x48, 0x0f,
    0x45, 0xc2, 0x48, 0x85, 0xc0, 0x74, 0x3c, 0x41, 0x38, 0x8b, 0x28, 0x01, 0x00, 0x00, 0x72, 0x12, 0x49, 0x8b, 0x83, 0xc8, 0x00, 0x00, 0x00, 0x4e,
    0x39, 0x54, 0xc8, 0xf8, 0x75, 0x04, 0xb0, 0x01, 0xeb, 0x02, 0x32, 0xc0, 0x84, 0xc0, 0x4c, 0x0f, 0x45, 0xc2, 0x49, 0x8b, 0x80, 0xb0, 0x00, 0x00,
    0x00, 0x48, 0x85, 0xc0, 0x74, 0x0d, 0x0f, 0xb6, 0x80, 0xe5, 0x00, 0x00, 0x00, 0x48, 0x83, 0xc4, 0x20, 0x5b, 0xc3};
#define ABLE_TO_MOVE_BODY_RVA 0x94D5A4u
static const wl3_offset_check guard_offsets[] = {
    {"", "Mob", "squareShape", MOB_SQUARE_SHAPE},
    {"", "CombatAStarZone", "lastClosedGeneratedMob", ASTAR_LAST_CLOSED},
};
static const wl3_offset_check fallback_offsets[] = {
    {"", "AIBehaviour", "mob", AIB_MOB},
    {"", "CombatPath", "nodes", PATH_NODES},
};
static const wl3_offset_check trace_offsets[] = {
    {"", "Mob", "squareShape", MOB_SQUARE_SHAPE},
    {"", "Mob", "combatActionState", MOB_ACTION_STATE},
    {"", "Mob", "inCombat", MOB_IN_COMBAT},
    {"", "Mob", "combatZone", MOB_ZONE},
    {"", "CombatZone", "currentFaction", ZONE_CURRENT_FACTION},
    {"", "CombatAStarZone", "lastClosedGeneratedMob", ASTAR_LAST_CLOSED},
    {"", "CombatAStarZone", "combatZone", ASTAR_ZONE_FIGHT},
    {"", "Game", "car", GAME_CAR},
    {"", "InputManager", "currentSelectedPc", INPUT_SELECTED},
};
static const wl3_offset_check critter_offsets[] = {
    {"", "CombatAStarZone", "lastClosedGeneratedMob", ASTAR_LAST_CLOSED},
    {"", "Game", "car", GAME_CAR},
    {"", "Mob", "squareShape", MOB_SQUARE_SHAPE},
    {"", "Mob", "<mobState>k__BackingField", MOB_STATE},
    {"", "Mob", "combatAi", MOB_COMBAT_AI},
    {"", "Npc", "ignoreCombat", NPC_IGNORE_COMBAT},
    {"", "AIBehaviour_NpcCombat", "aiWeights", AI_WEIGHTS},
    {"", "AIWeightTemplate", "canMove", WEIGHTS_CAN_MOVE},
    {"", "CombatAStarNode", "id", NODE_ID},
    {"", "Npc", "spawner", NPC_SPAWNER},
    {"", "SpawnerModifierPatrol", "patrolPoints", PATROL_POINTS},
    {"", "SpawnerModifierPatrol", "loopMode", PATROL_LOOP_MODE},
    {"UnityEngine", "Object", "m_CachedPtr", OBJECT_NATIVE},
};

static bool bind_netid(void) {
    if (!netid_m) netid_m = wl3_method(wl3_class("UnityEngine.Networking", "NetworkBehaviour"), "get_netId", 0);
    return netid_m != NULL;
}
static int guard_post(void) {
    if (!bind_netid()) {
        wl3_log("car_path_guard post_init FAIL: get_netId not resolved");
        return 0;
    }
    wl3_log("car_path_guard ready: a mob wider than one square that finishes a move on a closed set stamped for another mob has the stamp cleared, so "
            "its next search rebuilds the set");
    return 1;
}
static int fallback_post(void) {
    const MethodInfo *rotate = wl3_ui_method_rva(wl3_class("", "AIBehaviour_Base"), "RotateVehicleToGrid", ROTATE_RVA);
    path_car_class = wl3_class("", "AIAction_PathCar");
    if (!rotate || !path_car_class || !bind_netid()) {
        wl3_log("car_path_fallback post_init FAIL: AIBehaviour_Base.RotateVehicleToGrid, AIAction_PathCar or get_netId not resolved");
        return 0;
    }
    rotate_original = (rotate_fn)wl3_method_pointer(rotate);
    wl3_log("car_path_fallback ready: a vehicle move whose search found no path is skipped instead of throwing");
    return 1;
}
static int trace_post(void) {
    const MethodInfo *search = wl3_ui_method_rva(wl3_class("", "CombatAStarZone"), "Search", SEARCH_RVA);
    if (!search || !bind_netid()) {
        wl3_log("car_path_trace post_init FAIL: CombatAStarZone.Search or get_netId not resolved");
        return 0;
    }
    search_original = (search_fn)wl3_method_pointer(search);
    if (!wl3_cpg_probe_bind()) wl3_log("car_path_trace: the footprint reads aren't available (a method or an offset didn't resolve), so its lines give no node");
    wl3_log("car_path_trace ready: each peer logs each vehicle command's search with the start and goal footprints after it, and at debug the last "
            "closed-set builds of each window from the vehicle's command, or its selection, to its next command");
    return 1;
}
static bool able_to_move_unchanged(void) {
    return wl3_ui_method_rva(wl3_class("", "Npc"), "IsAbleToMove", NPC_ABLE_TO_MOVE_RVA) &&
           !memcmp(wl3_rva(ABLE_TO_MOVE_BODY_RVA), able_to_move_body, sizeof(able_to_move_body));
}
static int critters_post(void) {
    const MethodInfo *node = wl3_ui_method_rva(wl3_class("", "CombatAStar"), "GetNodeByPosition", NODE_BY_POSITION_RVA);
    game_class = wl3_class("", "Game");
    game_field = game_class ? wl3_static_field(game_class, "instance") : NULL;
    has_class = wl3_class("", "Has");
    has_car_field = has_class ? wl3_static_field(has_class, "<Car>k__BackingField") : NULL;
    npc_combat_class = wl3_class("", "AIBehaviour_NpcCombat");
    class_of = (Il2CppClass * (*)(Il2CppObject *)) wl3_il2cpp_export("il2cpp_object_get_class");
    assignable = (bool (*)(Il2CppClass *, Il2CppClass *))wl3_il2cpp_export("il2cpp_class_is_assignable_from");
    wander_class = wl3_class("", "SpawnerModifierWander");
    patrol_class = wl3_class("", "SpawnerModifierPatrol");
    component_m = wl3_ui_method_rva(wl3_class("UnityEngine", "Component"), "GetComponent", COMPONENT_BY_TYPE_RVA);
    class_type = (const void *(*)(Il2CppClass *))wl3_il2cpp_export("il2cpp_class_get_type");
    type_object = (Il2CppObject * (*)(const void *)) wl3_il2cpp_export("il2cpp_type_get_object");
    if (!node || !game_field || !has_car_field || !npc_combat_class || !class_of || !assignable || !bind_netid()) {
        wl3_log("car_path_critters post_init FAIL: CombatAStar.GetNodeByPosition, Game.instance, Has.Car, AIBehaviour_NpcCombat, an il2cpp export or "
                "get_netId not resolved");
        return 0;
    }
    if (!wander_class || !patrol_class || !component_m || !class_type || !type_object) {
        wl3_log("car_path_critters post_init FAIL: SpawnerModifierWander, SpawnerModifierPatrol, Component.GetComponent(Type) at RVA 0x%X or an il2cpp "
                "type export not resolved, so whether an ambient NPC patrols or wanders can't be read",
                COMPONENT_BY_TYPE_RVA);
        return 0;
    }
    if (!able_to_move_unchanged()) {
        wl3_log("car_path_critters post_init FAIL: Npc.IsAbleToMove isn't at RVA 0x%X reading combatAi's aiWeights.canMove, so the rule for an ambient "
                "NPC that can't move would be wrong",
                NPC_ABLE_TO_MOVE_RVA);
        return 0;
    }
    node_original = (node_fn)wl3_method_pointer(node);
    wl3_log("car_path_critters ready: Game.car's closed-set builds leave out a one-square ambient NPC (ignoreCombat) that is alive, can move and "
            "patrols or wanders, as they leave out one-square fight mobs; one that can't move or stands still stays closed");
    return 1;
}
static const char *const deps[] = {"ui_api"};
static wl3_feature car_path_guard = {"car_path_guard", 0, NULL, 0, guard_hooks, WL3_COUNT(guard_hooks), guard_offsets, WL3_COUNT(guard_offsets), guard_post,
                                     deps, WL3_COUNT(deps), 0, 0};
static wl3_feature car_path_fallback = {"car_path_fallback", 0, fallback_patches, WL3_COUNT(fallback_patches), NULL, 0, fallback_offsets,
                                        WL3_COUNT(fallback_offsets), fallback_post, deps, WL3_COUNT(deps), 0, 0};
static wl3_feature car_path_trace = {"car_path_trace", 0, trace_patches, WL3_COUNT(trace_patches), trace_hooks, WL3_COUNT(trace_hooks), trace_offsets,
                                     WL3_COUNT(trace_offsets), trace_post, deps, WL3_COUNT(deps), 0, 0};
static wl3_feature car_path_critters = {"car_path_critters", 0, critter_patches, WL3_COUNT(critter_patches), NULL, 0, critter_offsets,
                                        WL3_COUNT(critter_offsets), critters_post, deps, WL3_COUNT(deps), 0, 0};
WL3_REGISTER(car_path_guard);
WL3_REGISTER(car_path_fallback);
WL3_REGISTER(car_path_trace);
WL3_REGISTER(car_path_critters);
