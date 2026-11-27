/* t25-pos-desync round 2: a PC walk ends as "stuck" only when it really is stuck, so the end point no longer depends
 * on which peer happens to sample a slow frame.
 *
 * Root cause (agents/t25-pos-desync/REPORT.md, "Fix round 2"): out of combat every peer simulates each PC's walk
 * independently from the replicated destination and nothing reconciles positions afterwards. AIAction_Move.IsComplete
 * (RVA 0xEB5210, re/out/t25_move.c:83-245) has three completion rules: (1) remainingDistance < closeEnough;
 * (2) walking, !pathPending, velocity.magnitude < 0.1 (0x1829A50A0), no next off-mesh link, any age;
 * (3) Time.time - seriouslyStuckTimer > 20 and velocity.sqrMagnitude < 0.1 (0x1829A5530 = x*x+y*y+z*z).
 * seriouslyStuckTimer is written only by AIAction_Move.Activate (t25_move.c:322) and Init (-1). So (3) ends any walk
 * older than 20 s on its first frame under 0.316 u/s, and (2) ends any walk on its first frame under 0.1 u/s.
 * Static navmesh spots slow agents for 1-4 frames (live: ramp corner (-34.13,30.79,57.20) 0.21-0.30 u/s with desired
 * 1.5, door step (-19.21,32.16,68.53) 0.13-0.31 u/s; no agent or NavMeshObstacle nearby), and PCs queueing on the
 * narrow ramp slow each other to ~0.1 u/s or jam for 0.4-3.4 s. Whether a peer samples a frame under the threshold depends on
 * its own frame times, so one peer's copy stops there and the others walk on (20261011-003047-673129: every mid-path
 * stop of 22 traced player walks was rule (3); 20261011-020849-306030: a 3-PC queue stopped B's copy of A by rule (2)).
 *
 * What: hook IsComplete. For a walking, uncompleted move of a party PC (Pc/Cnpc, not Car) out of combat in a
 * multiplayer game, before the original runs:
 *  - rule (3): whenever the PC's horizontal distance to the move destination has shrunk by >= 0.5 u since the timer
 *    was last written, set seriouslyStuckTimer = UpdateCache.time (the clock vanilla uses): "20 s without progress".
 *    The closest distance only shrinks, so no walk can be extended forever.
 *  - rule (2): while the PC is under 0.1 u/s, not within closeEnough of its path end, still >= 2 u from the move
 *    destination, moved >= 0.25 u within the last 5 s and made progress (rule 3 above) within the last 20 s, return
 *    "not complete" for this frame without running the vanilla body (which has no side effects until it
 *    completes). A PC that has come to rest still stops, at most 5 s later than vanilla; stops near the destination
 *    (PCs crowding one point) stay vanilla.
 * Rule (1), combat, NPCs, vehicles and single player keep the vanilla behaviour. Both player counts (vanilla bug);
 * no wire change; no save data touched.
 * Failure: exact prologue bytes or any method/offset check fails -> feature not applied (vanilla rules). */
#include "../game/fields.h"
#include "move_progress.h"
#include <math.h>
#include <stdbool.h>
#include <string.h>


/* AIAction (dump.cs 632029) / AIAction_Move (632697) field offsets, checked in offsets[] below. */
#define MOVE_MOB 0x10
#define MOVE_DESTINATION 0x40
#define MOVE_STARTED 0x4D
#define MOVE_SERIOUS_TIMER 0x54
#define MOVE_COMPLETED 0x58
#define MOVE_CLOSE_ENOUGH 0x7C
#define MOB_NAV_AGENT 0x98      /* Mob.navMeshAgent (MobNetworkNavMeshAgent) */
#define AGENT_UNITY_AGENT 0x30  /* MobNetworkNavMeshAgent.navMeshAgent (UnityEngine.AI.NavMeshAgent) */

typedef struct { float x, y, z; } mp_vec3;
typedef bool (*complete_fn)(void *, const MethodInfo *);
typedef bool (*mob_bool_fn)(void *, const MethodInfo *);
typedef bool (*static_bool_fn)(const MethodInfo *);
typedef void *(*object_fn)(void *, const MethodInfo *);
typedef mp_vec3 (*position_fn)(void *, const MethodInfo *);
typedef uint32_t (*netid_fn)(void *, const MethodInfo *);
typedef float (*float_fn)(void *, const MethodInfo *);
typedef bool (*subclass_fn)(Il2CppClass *, Il2CppClass *, bool);

static wl3_feature move_progress;
static complete_fn complete_original;
static mob_bool_fn get_in_combat;
static static_bool_fn is_multiplayer;
static object_fn get_transform;
static position_fn get_position;
static netid_fn get_netid;
static position_fn get_velocity;
static float_fn get_remaining;
static subclass_fn is_subclass;
static const MethodInfo *m_combat, *m_multiplayer, *m_transform, *m_position, *m_netid, *m_velocity, *m_remaining;
static Il2CppClass *pc_class, *car_class, *update_cache_class;
static wl3_move_observer_fn observer;
static volatile LONG bypass;
static unsigned long resets_total, extended_total, rescued_total;
static unsigned extended_logged, rescued_logged;
static int gate_logged;

typedef struct { void *action; wl3_move_progress state; float activated, held_since; int logged; DWORD touched; } move_slot;
static move_slot slots[32];
typedef struct { Il2CppClass *klass; int party_pc; } class_verdict;
static class_verdict verdicts[16];

void wl3_move_progress_set_observer(wl3_move_observer_fn fn) { observer = fn; }
void wl3_move_progress_set_bypass(int on) { InterlockedExchange(&bypass, on ? 1 : 0); }
int wl3_move_progress_bypassed(void) { return bypass != 0; }
unsigned long wl3_move_progress_resets(void) { return resets_total; }

static int party_pc_class(Il2CppClass *klass) {
    size_t i, free_slot = WL3_COUNT(verdicts);
    int verdict;
    if (!klass) return 0;
    for (i = 0; i < WL3_COUNT(verdicts); ++i) {
        if (verdicts[i].klass == klass) return verdicts[i].party_pc;
        if (!verdicts[i].klass && free_slot == WL3_COUNT(verdicts)) free_slot = i;
    }
    verdict = (klass == pc_class || is_subclass(klass, pc_class, false)) &&
              !(klass == car_class || is_subclass(klass, car_class, false));
    if (free_slot < WL3_COUNT(verdicts)) { verdicts[free_slot].klass = klass; verdicts[free_slot].party_pc = verdict; }
    return verdict;
}
static move_slot *slot_for(void *action) {
    size_t i, oldest = 0;
    DWORD now = GetTickCount();
    for (i = 0; i < WL3_COUNT(slots); ++i) {
        if (slots[i].action == action) { slots[i].touched = now; return &slots[i]; }
        if (now - slots[i].touched > now - slots[oldest].touched) oldest = i;
    }
    memset(&slots[oldest], 0, sizeof(slots[oldest]));
    slots[oldest].action = action;
    slots[oldest].touched = now;
    return &slots[oldest];
}
/* Returns MP_RESET when seriouslyStuckTimer was moved forward, MP_HOLD when IsComplete must report "not complete"
 * this frame without running the vanilla checks (rule (2) held, see move_progress_logic.c). */
#define MP_RESET 1
#define MP_HOLD 2
static int adjust(void *action) {
    void *mob = WL3_FIELD(void *, action, MOVE_MOB), *transform, *agent;
    float timer, now, dx, dz, distance, speed = NAN, remaining = NAN;
    mp_vec3 pos, velocity;
    move_slot *slot;
    int fresh, moved, result = 0, combat, multiplayer;
    if (!mob || !party_pc_class(*(Il2CppClass **)mob)) return 0;
    combat = get_in_combat(mob, m_combat); multiplayer = is_multiplayer(m_multiplayer);
    if (!gate_logged) { gate_logged = 1; wl3_log("move_progress first PC move seen: multiplayer=%d inCombat=%d", multiplayer, combat); }
    if (!wl3_move_progress_applies(1, 0, combat, multiplayer,
                                   WL3_FIELD(bool, action, MOVE_STARTED), WL3_FIELD(bool, action, MOVE_COMPLETED))) return 0;
    timer = WL3_FIELD(float, action, MOVE_SERIOUS_TIMER);
    if (!wl3_static_get(update_cache_class, "time", &now)) return 0;
    transform = get_transform(mob, m_transform);
    if (!transform) return 0;
    pos = get_position(transform, m_position);
    dx = pos.x - WL3_FIELD(float, action, MOVE_DESTINATION);
    dz = pos.z - WL3_FIELD(float, action, MOVE_DESTINATION + 8);
    distance = sqrtf(dx * dx + dz * dz);
    slot = slot_for(action);
    fresh = !slot->state.valid || slot->state.stamp != timer;
    if (fresh) { slot->activated = timer; slot->logged = 0; slot->held_since = -1.0f; }
    if (wl3_move_progress_track(&slot->state, timer, pos.x, pos.z, distance, now, &moved)) {
        WL3_FIELD(float, action, MOVE_SERIOUS_TIMER) = now;
        ++resets_total; result |= MP_RESET;
        if (now - slot->activated > 20.0f && !slot->logged) {
            /* From here on vanilla would have ended this walk on its first slow frame. Cheap release-safe diagnostic. */
            slot->logged = 1; ++extended_total;
            if (extended_logged < 64) {
                ++extended_logged;
                wl3_log("move_progress kept a progressing PC walk alive past 20 s: net=%u pos=(%.2f,%.2f,%.2f) left=%.2f age=%.1f s (total %lu)",
                        get_netid(mob, m_netid), (double)pos.x, (double)pos.y, (double)pos.z, (double)distance,
                        (double)(now - slot->activated), extended_total);
            }
        }
    }
    if (moved && slot->held_since >= 0.0f) {
        /* A momentary stop that vanilla rule (2) would have turned into the end of this walk, and the PC walked on. */
        ++rescued_total;
        if (rescued_logged < 64) {
            ++rescued_logged;
            wl3_log("move_progress held a momentary stop of a PC walk (vanilla would have ended it): net=%u pos=(%.2f,%.2f,%.2f) left=%.2f held=%.2f s; walk continued (total %lu)",
                    get_netid(mob, m_netid), (double)pos.x, (double)pos.y, (double)pos.z, (double)distance,
                    (double)(now - slot->held_since), rescued_total);
        }
        slot->held_since = -1.0f;
    }
    agent = WL3_FIELD(void *, mob, MOB_NAV_AGENT);
    if (agent && WL3_FIELD(void *, agent, AGENT_UNITY_AGENT)) {
        velocity = get_velocity(agent, m_velocity);
        speed = sqrtf(velocity.x * velocity.x + velocity.y * velocity.y + velocity.z * velocity.z);
        remaining = get_remaining(agent, m_remaining);
    }
    if (wl3_move_progress_hold(&slot->state, speed, remaining, WL3_FIELD(float, action, MOVE_CLOSE_ENOUGH), distance, now)) {
        if (slot->held_since < 0.0f) slot->held_since = now;
        result |= MP_HOLD;
    }
    return result;
}
static bool complete_detour(void *action, const MethodInfo *method) {
    int flags = 0, was = action ? WL3_FIELD(bool, action, MOVE_COMPLETED) : 1;
    bool done;
    if (action && !bypass && wl3_feature_active(&move_progress)) flags = adjust(action);
    /* MP_HOLD: the vanilla body only evaluates completion (no other side effects while !completed), so skipping it
     * for this frame is exactly "not complete yet". */
    done = (flags & MP_HOLD) ? false : complete_original(action, method);
    if (observer) observer(action, was, done, flags);
    return done;
}

/* AIAction_Move.IsComplete prologue: mov [rsp+10],rbx; push rbp; lea rbp,[rsp-57]; sub rsp,0C0 (no RIP-relative). */
static const unsigned char complete_expected[] = {0x48,0x89,0x5c,0x24,0x10,0x55,0x48,0x8d,0x6c,0x24,0xa9,0x48,0x81,0xec,0xc0,0x00,0x00,0x00};
static const unsigned char complete_mask[] = {1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1};
static const wl3_hook hooks[] = {
    {{"AIAction_Move$$IsComplete", 0xEB5210, complete_expected, complete_mask, sizeof(complete_expected), NULL, 0}, 18, (void *)complete_detour, &complete_original}
};
static const wl3_offset_check offsets[] = {
    {"", "AIAction", "mob", MOVE_MOB},
    {"", "AIAction_Move", "destination", MOVE_DESTINATION},
    {"", "AIAction_Move", "startedWalking", MOVE_STARTED},
    {"", "AIAction_Move", "seriouslyStuckTimer", MOVE_SERIOUS_TIMER},
    {"", "AIAction_Move", "completed", MOVE_COMPLETED},
    {"", "AIAction_Move", "closeEnough", MOVE_CLOSE_ENOUGH},
    {"", "Mob", "navMeshAgent", MOB_NAV_AGENT},
    {"", "MobNetworkNavMeshAgent", "navMeshAgent", AGENT_UNITY_AGENT}
};
#define RESOLVE(var, fn_type, method_var, klass, name, argc) \
    do { method_var = wl3_method(klass, name, argc); var = (fn_type)wl3_method_pointer(method_var); if (!var) { wl3_log("move_progress missing %s", name); return 0; } } while (0)
static int progress_post(void) {
    Il2CppClass *component = wl3_class("UnityEngine", "Component"), *transform = wl3_class("UnityEngine", "Transform");
    Il2CppClass *agent = wl3_class("", "MobNetworkNavMeshAgent");
    Il2CppClass *mob = wl3_class("", "Mob"), *utils = wl3_class("", "NetworkUtils"), *behaviour = wl3_class("UnityEngine.Networking", "NetworkBehaviour");
    float probe;
    pc_class = wl3_class("", "Pc"); car_class = wl3_class("", "Car"); update_cache_class = wl3_class("", "UpdateCache");
    is_subclass = (subclass_fn)wl3_il2cpp_export("il2cpp_class_is_subclass_of");
    if (!component || !transform || !agent || !mob || !utils || !behaviour || !pc_class || !car_class || !update_cache_class || !is_subclass) return 0;
    RESOLVE(get_transform, object_fn, m_transform, component, "get_transform", 0);
    RESOLVE(get_position, position_fn, m_position, transform, "get_position", 0);
    RESOLVE(get_in_combat, mob_bool_fn, m_combat, mob, "get_isInCombat", 0);
    RESOLVE(is_multiplayer, static_bool_fn, m_multiplayer, utils, "get_IsMultiplayerGame", 0);
    RESOLVE(get_netid, netid_fn, m_netid, behaviour, "get_netId", 0);
    RESOLVE(get_velocity, position_fn, m_velocity, agent, "get_velocity", 0);
    RESOLVE(get_remaining, float_fn, m_remaining, agent, "get_remainingDistance", 0);
    /* dump.cs: Mob.get_isInCombat 0x836F30, NetworkUtils.get_IsMultiplayerGame 0x9475C0 (static, no arguments),
     * MobNetworkNavMeshAgent.get_velocity 0x1039F60 (NavMeshAgent.velocity, the value IsComplete reads) and
     * get_remainingDistance 0x1039E10. */
    if (get_in_combat != (mob_bool_fn)wl3_rva(0x836F30) || is_multiplayer != (static_bool_fn)wl3_rva(0x9475C0) ||
        get_velocity != (position_fn)wl3_rva(0x1039F60) || get_remaining != (float_fn)wl3_rva(0x1039E10) ||
        !wl3_static_get(update_cache_class, "time", &probe)) {
        wl3_log("move_progress method/static check FAIL"); return 0;
    }
    wl3_log("move_progress ready: PC walk ends as 'seriously stuck' only after 20 s without 0.5 u of progress, and on a mid-path stop only after 5 s at rest (multiplayer, out of combat)");
    return 1;
}
static wl3_feature move_progress = {"move_progress", 0, NULL, 0, hooks, WL3_COUNT(hooks), offsets, WL3_COUNT(offsets), progress_post, NULL, 0, 0, 0};
WL3_REGISTER(move_progress);
