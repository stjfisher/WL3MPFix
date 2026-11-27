/* ap_trace: the lines that follow a player character's attack AP on each peer in a fight, from the attack's command
 * to its charge or its removal, and the arrivals of the free attack (docs/COMBAT.md, "Shared player turns"). Log
 * only: no game state is changed. Every player count, every peer (flags 0).
 *
 * Sites: AIAction_Attack.IsComplete's entry, for the activation (read at the first call that finds bActive set:
 * AIBehaviour.AiUpdate calls AIAction.ActivateCheck and then IsComplete in the same iteration) and a completion that
 * charged nothing; AIAction_Attack.Shutdown's entry, which AIAction.DoShutdown tail-jumps into, for an attack that
 * leaves its list before IsComplete returned true; Pc.InvokeRpcRpcPerkGiveFreeNextAttack's entry. Observers:
 * combat_move_sync's command observer (each attack command's body) and combat_prepare's charge observer (the
 * charge inside IsComplete). */
#include "../core/framework.h"
#include "../core/il2cpp.h"
#include "../game/players.h"
#include "ap_trace_logic.h"
#include "combat_move_sync_api.h"
#include "combat_prepare_api.h"
#include "combat_turnlog_logic.h"
#include "ui_api.h"
#include <stdbool.h>
#include <stdint.h>
#include <string.h>

#define F(t, p, o) (*(t *)((unsigned char *)(p) + (o)))
#define MOB_IN_COMBAT 0x84u
#define MOB_STATE 0x10Cu
#define MOB_AP 0x110u
#define PC_FREE_ATTACK 0x454u
#define AIB_ACTIONS 0x38u
#define ACTION_MOB 0x10u
#define ACTION_ACTIVE 0x21u
#define ACTION_LUCKY 0x38u
#define ATTACK_TARGET 0x40u
#define ATTACK_AP 0x78u
#define ATTACK_STARTED 0xC0u
#define ATTACK_SKIP_INVALID 0x104u
#define LIST_ITEMS 0x10u
#define LIST_SIZE 0x18u
#define ARRAY_LENGTH 0x18u
#define ARRAY_DATA 0x20u
#define IS_ATTACKING_RVA 0x826AD0u
#define GET_ACTIVE_AI_RVA 0x81F350u
#define LISTED 16u
#define REMOVERS 3u

typedef bool (*complete_fn)(void *attack, const MethodInfo *m);
typedef void (*shutdown_fn)(void *attack, const MethodInfo *m);
typedef void (*invoker_fn)(void *object, void *reader, const MethodInfo *m);

static wl3_feature ap_trace;
static complete_fn complete_original;
static shutdown_fn shutdown_original;
static invoker_fn free_original;
static Il2CppClass *pc_class, *attack_class, *mob_class;
static Il2CppClass *(*class_of)(Il2CppObject *);
static bool (*assignable)(Il2CppClass *, Il2CppClass *);
static const MethodInfo *(*virtual_of)(void *, const MethodInfo *);
static const MethodInfo *netid_m, *attacking_m, *active_ai_m;
static wl3_apt_book book;
static wl3_turnlog_rate rate, rare_rate;
static void *completing_attack;
static bool completing_charged;

static bool is_a(Il2CppClass *k, void *object) { return object && k && assignable(k, class_of((Il2CppObject *)object)); }
static bool tracing(void) { return wl3_feature_active(&ap_trace); }
static bool pc_in_fight(void *mob) { return is_a(pc_class, mob) && F(bool, mob, MOB_IN_COMBAT); }
static uint32_t net_of(void *behaviour) {
    void *boxed = NULL, *value;
    if (!behaviour || !wl3_ui_invoke_checked(netid_m, behaviour, NULL, &boxed) || !boxed) return 0u;
    value = wl3_ui_unbox(boxed);
    return value ? *(uint32_t *)value : 0u;
}
static uint32_t count_now(uint32_t net) {
    wl3_ms_info info;
    return wl3_move_sync_query(net, &info) ? info.count : 0u;
}
static bool line(wl3_turnlog_rate *r, const char *kind) {
    unsigned dropped = 0;
    wl3_turnlog_verdict verdict = wl3_turnlog_rate_take(r, GetTickCount64(), &dropped);
    if (verdict == WL3_TURNLOG_DROP) return false;
    if (dropped) wl3_log("ap_trace: %u %s lines were dropped by the rate limit", dropped, kind);
    if (verdict == WL3_TURNLOG_WRITE_LAST) wl3_log("ap_trace: the %s lines reach their limit after this one", kind);
    return true;
}
static void reset_lines(wl3_turnlog_rate *r, const char *kind) {
    if (r->suppressed) wl3_log("ap_trace: %u %s lines were dropped by the rate limit before the session changed", r->suppressed, kind);
    memset(r, 0, sizeof(*r));
}
static void session_changed(void) {
    reset_lines(&rate, "attack");
    reset_lines(&rare_rate, "rare");
    memset(&book, 0, sizeof(book));
}
static void *active_ai(void *mob) {
    const MethodInfo *method = virtual_of(mob, active_ai_m);
    void *ai = NULL;
    return method && wl3_ui_invoke_checked(method, mob, NULL, &ai) ? ai : NULL;
}
static bool attacking(void *mob) {
    void *boxed = NULL, *value;
    if (!wl3_ui_invoke_checked(attacking_m, mob, NULL, &boxed) || !boxed) return false;
    value = wl3_ui_unbox(boxed);
    return value && *(bool *)value;
}
static size_t listed(void *ai, void **out, size_t max) {
    void *list = ai ? F(void *, ai, AIB_ACTIONS) : NULL, *items = list ? F(void *, list, LIST_ITEMS) : NULL;
    int n = list ? F(int, list, LIST_SIZE) : 0;
    size_t k = 0;
    if (!items || n <= 0 || (size_t)n > F(size_t, items, ARRAY_LENGTH)) return 0;
    for (int i = 0; i < n && k < max; ++i) out[k++] = F(void *, items, ARRAY_DATA + (size_t)i * sizeof(void *));
    return k;
}
static void *new_attack(void *const *before, size_t nbefore, void *const *after, size_t nafter) {
    void *found = NULL;
    for (size_t i = 0; i < nafter; ++i) {
        bool old = false;
        for (size_t k = 0; k < nbefore && !old; ++k) old = before[k] == after[i];
        if (!old && is_a(attack_class, after[i])) found = after[i];
    }
    return found;
}
static void target_of(void *attack, uint32_t *net, int *state) {
    void *target = F(void *, attack, ATTACK_TARGET);
    *net = net_of(target);
    *state = is_a(mob_class, target) ? (int)F(unsigned char, target, MOB_STATE) : -1;
}

/* ---- the command ---- */
static void command_seen(void *mob, uint32_t net, uint32_t count, const char *rpc, wl3_ms_command_call *call) {
    void *ai, *before[LISTED], *after[LISTED], *attack;
    size_t nbefore, nafter;
    bool was_attacking, free_before;
    int ap;
    uint32_t target;
    int target_state;
    wl3_apt_command verdict;
    if (!tracing() || !pc_in_fight(mob)) return;
    ai = active_ai(mob);
    nbefore = listed(ai, before, LISTED);
    was_attacking = attacking(mob);
    free_before = F(bool, mob, PC_FREE_ATTACK);
    ap = F(int, mob, MOB_AP);
    wl3_move_sync_run_command(call);
    nafter = listed(ai, after, LISTED);
    attack = new_attack(before, nbefore, after, nafter);
    verdict = wl3_apt_command_verdict(attack != NULL, was_attacking);
    if (attack) {
        wl3_apt_attack *e;
        (void)wl3_apt_forget(&book, (uintptr_t)attack, NULL); /* a new attack: an entry at its address is a stale one's */
        e = wl3_apt_track(&book, (uintptr_t)attack, net, count);
        e->commanded = true;
        target_of(attack, &target, &target_state);
        if (line(&rate, "attack"))
            wl3_log("ap_trace: net=%u rpc count %u %s %s (cost %d, lucky %d, target net=%u state %d): nextAttackFree %d, AP %d, attacking before %d",
                    net, count, rpc, wl3_apt_command_name(verdict), F(int, attack, ATTACK_AP), F(bool, attack, ACTION_LUCKY), target, target_state,
                    free_before, ap, was_attacking);
        return;
    }
    if (line(&rare_rate, "rare"))
        wl3_log("ap_trace: net=%u rpc count %u %s %s: nextAttackFree %d, AP %d, attacking before %d", net, count, rpc, wl3_apt_command_name(verdict),
                free_before, ap, was_attacking);
}

/* ---- the attack ---- */
static void charge_seen(void *pc, const wl3_prepare_charge *c) {
    wl3_apt_attack *e;
    uint32_t net;
    if (!tracing() || !completing_attack || F(void *, completing_attack, ACTION_MOB) != pc || !pc_in_fight(pc)) return;
    completing_charged = true;
    e = wl3_apt_find(&book, (uintptr_t)completing_attack);
    net = e ? e->net : net_of(pc);
    if (line(&rate, "attack"))
        wl3_log("ap_trace: net=%u rpc count %u attack charged: AP %d -> %d, cost %d (asked %d%s), nextAttackFree %d before its clear", net,
                e ? e->rpc_count : count_now(net), c->ap_before, c->ap_after, c->cost, c->charged, c->cancelled ? ", cancelled by combat_prepare" : "",
                c->free_before);
}
static bool complete_detour(void *attack, const MethodInfo *m) {
    void *mob = attack ? F(void *, attack, ACTION_MOB) : NULL, *outer = completing_attack;
    bool outer_charged = completing_charged, done;
    wl3_apt_attack *e;
    if (!tracing() || !pc_in_fight(mob)) return complete_original(attack, m);
    e = wl3_apt_find(&book, (uintptr_t)attack);
    if (F(bool, attack, ACTION_ACTIVE) && (!e || !e->activated)) {
        uint32_t net = e ? e->net : net_of(mob), target;
        int state;
        if (!e) e = wl3_apt_track(&book, (uintptr_t)attack, net, count_now(net));
        e->activated = true;
        target_of(attack, &target, &state);
        if (line(&rate, "attack"))
            wl3_log("ap_trace: net=%u rpc count %u attack active: target net=%u state %d, skipInvalidAttack %d, cost %d, lucky %d, nextAttackFree %d, AP %d",
                    e->net, e->rpc_count, target, state, F(bool, attack, ATTACK_SKIP_INVALID), F(int, attack, ATTACK_AP), F(bool, attack, ACTION_LUCKY),
                    F(bool, mob, PC_FREE_ATTACK), F(int, mob, MOB_AP));
    }
    completing_attack = attack;
    completing_charged = false;
    done = complete_original(attack, m);
    if (done && e) {
        wl3_apt_outcome o = wl3_apt_completion(F(bool, attack, ATTACK_SKIP_INVALID), F(bool, attack, ACTION_LUCKY), completing_charged);
        e->completed = true;
        e->charged = completing_charged;
        if (o != WL3_APT_CHARGED && line(&rare_rate, "rare"))
            wl3_log("ap_trace: net=%u rpc count %u attack complete: %s (cost %d, nextAttackFree %d, AP %d)", e->net, e->rpc_count,
                    wl3_apt_outcome_name(o), F(int, attack, ATTACK_AP), F(bool, mob, PC_FREE_ATTACK), F(int, mob, MOB_AP));
    }
    completing_attack = outer;
    completing_charged = outer_charged;
    return done;
}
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
static size_t removers(uint32_t *out, size_t max) {
    void *frames[16];
    USHORT n = RtlCaptureStackBackTrace(0, 16, frames, NULL);
    size_t k = 0;
    for (USHORT i = 0; i < n && k < max; ++i) {
        uint32_t entry = frame_entry_of(frames[i]);
        if (entry) out[k++] = entry;
    }
    return k;
}
static size_t (*remover_frames)(uint32_t *out, size_t max) = removers;
static void shutdown_detour(void *attack, const MethodInfo *m) {
    void *mob = attack ? F(void *, attack, ACTION_MOB) : NULL;
    wl3_apt_attack was = {0};
    bool known = tracing() && wl3_apt_forget(&book, (uintptr_t)attack, &was);
    if (tracing() && pc_in_fight(mob) && (!known || !was.completed) && line(&rare_rate, "rare")) {
        uint32_t entries[REMOVERS], net = was.action ? was.net : net_of(mob);
        char by[256];
        (void)wl3_apt_frames_text(by, sizeof(by), entries, remover_frames(entries, REMOVERS));
        wl3_log("ap_trace: net=%u rpc count %u attack left its list without completing (%s, %s, started %d, skipInvalidAttack %d, cost %d; rpc "
                "count now %u, AP %d): removed by %s",
                net, was.action ? was.rpc_count : count_now(net), was.commanded ? "seen at its command" : "not seen at a command",
                was.activated ? "active" : "never active", F(bool, attack, ATTACK_STARTED), F(bool, attack, ATTACK_SKIP_INVALID),
                F(int, attack, ATTACK_AP), count_now(net), F(int, mob, MOB_AP), by[0] ? by : "?");
    }
    shutdown_original(attack, m);
}

/* ---- the free attack ---- */
static void free_detour(void *pc, void *reader, const MethodInfo *m) {
    bool before = pc && is_a(pc_class, pc) ? F(bool, pc, PC_FREE_ATTACK) : false;
    free_original(pc, reader, m);
    if (tracing() && pc_in_fight(pc) && line(&rare_rate, "rare")) {
        uint32_t net = net_of(pc);
        wl3_log("ap_trace: net=%u rpc count %u Pc.RpcPerkGiveFreeNextAttack arrived: nextAttackFree %d -> %d, AP %d", net, count_now(net), before,
                F(bool, pc, PC_FREE_ATTACK), F(int, pc, MOB_AP));
    }
}

static int post(void) {
    Il2CppClass *mob = wl3_class("", "Mob");
    pc_class = wl3_class("", "Pc");
    attack_class = wl3_class("", "AIAction_Attack");
    mob_class = mob;
    class_of = (Il2CppClass * (*)(Il2CppObject *)) wl3_il2cpp_export("il2cpp_object_get_class");
    assignable = (bool (*)(Il2CppClass *, Il2CppClass *))wl3_il2cpp_export("il2cpp_class_is_assignable_from");
    virtual_of = (const MethodInfo *(*)(void *, const MethodInfo *))wl3_il2cpp_export("il2cpp_object_get_virtual_method");
    netid_m = wl3_method(wl3_class("UnityEngine.Networking", "NetworkBehaviour"), "get_netId", 0);
    attacking_m = wl3_ui_method_rva(mob, "IsCurrentlyAttacking", IS_ATTACKING_RVA);
    active_ai_m = wl3_ui_method_rva(mob, "GetActiveAI", GET_ACTIVE_AI_RVA);
    if (!pc_class || !attack_class || !mob_class || !class_of || !assignable || !virtual_of || !netid_m || !attacking_m || !active_ai_m) {
        wl3_log("ap_trace post_init FAIL: binding (Pc=%p AIAction_Attack=%p Mob=%p exports=%d get_netId=%p Mob.IsCurrentlyAttacking=%p "
                "Mob.GetActiveAI=%p)",
                (void *)pc_class, (void *)attack_class, (void *)mob_class, class_of && assignable && virtual_of, (void *)netid_m, (void *)attacking_m,
                (void *)active_ai_m);
        return 0;
    }
    if (!wl3_list_field_layout_ok(wl3_class("", "AIBehaviour"), "actions")) {
        wl3_log("ap_trace post_init FAIL: AIBehaviour.actions layout unexpected");
        return 0;
    }
    if (!wl3_combat_prepare_set_charge_observer(charge_seen)) {
        wl3_log("ap_trace post_init FAIL: combat_prepare's charge observer is taken");
        return 0;
    }
    if (!wl3_move_sync_set_command_observer(command_seen)) {
        (void)wl3_combat_prepare_set_charge_observer(NULL);
        wl3_log("ap_trace post_init FAIL: combat_move_sync's command observer is taken");
        return 0;
    }
    if (!wl3_players_observe_sessions(session_changed)) {
        (void)wl3_combat_prepare_set_charge_observer(NULL);
        (void)wl3_move_sync_set_command_observer(NULL);
        wl3_log("ap_trace post_init FAIL: no room for a session observer");
        return 0;
    }
    memset(&book, 0, sizeof(book));
    wl3_log("ap_trace ready: a player character's attack commands, activations, charges, uncharged completions and early "
            "removals, and the free attack's arrivals, on this peer in a fight");
    return 1;
}

/* RVA 0xEB1290, AIAction_Attack.IsComplete: mov [rsp+18h],rsi; push rdi; sub rsp,30h (10 stolen) / cmp byte [rip+..],0. */
static const unsigned char complete_bytes[] = {0x48, 0x89, 0x74, 0x24, 0x18, 0x57, 0x48, 0x83, 0xec, 0x30, 0x80, 0x3d, 0x1b, 0x20, 0xd3, 0x02, 0x00};
/* RVA 0xEB1B70, AIAction_Attack.Shutdown: push rbx; push rsi; push rdi; sub rsp,30h (8 stolen) / cmp byte [rip+..],0. */
static const unsigned char shutdown_bytes[] = {0x40, 0x53, 0x56, 0x57, 0x48, 0x83, 0xec, 0x30, 0x80, 0x3d, 0x33, 0x17, 0xd3, 0x02, 0x00};
/* RVA 0x7F2C70, Pc.InvokeRpcRpcPerkGiveFreeNextAttack: push rbx; sub rsp,20h (6 stolen) / cmp byte [rip+..],0 /
 * mov rbx,rcx. */
static const unsigned char free_bytes[] = {0x40, 0x53, 0x48, 0x83, 0xec, 0x20, 0x80, 0x3d, 0x9e, 0x40, 0x39, 0x03, 0x00, 0x48, 0x8b, 0xd9};
static const wl3_hook hooks[] = {
    {{"ap_trace.AIAction_Attack.IsComplete", 0xEB1290, complete_bytes, NULL, sizeof(complete_bytes), NULL, 0}, 10, (void *)complete_detour,
     &complete_original},
    {{"ap_trace.AIAction_Attack.Shutdown", 0xEB1B70, shutdown_bytes, NULL, sizeof(shutdown_bytes), NULL, 0}, 8, (void *)shutdown_detour,
     &shutdown_original},
    {{"ap_trace.Pc.InvokeRpcRpcPerkGiveFreeNextAttack", 0x7F2C70, free_bytes, NULL, sizeof(free_bytes), NULL, 0}, 6, (void *)free_detour,
     &free_original},
};
static const wl3_offset_check offsets[] = {
    {"", "Mob", "inCombat", MOB_IN_COMBAT},
    {"", "Mob", "<mobState>k__BackingField", MOB_STATE},
    {"", "Mob", "actionPoints", MOB_AP},
    {"", "Pc", "nextAttackFree", PC_FREE_ATTACK},
    {"", "AIBehaviour", "actions", AIB_ACTIONS},
    {"", "AIAction", "mob", ACTION_MOB},
    {"", "AIAction", "bActive", ACTION_ACTIVE},
    {"", "AIAction", "isLuckyAction", ACTION_LUCKY},
    {"", "AIAction_Attack", "target", ATTACK_TARGET},
    {"", "AIAction_Attack", "actionPoints", ATTACK_AP},
    {"", "AIAction_Attack", "startedAttack", ATTACK_STARTED},
    {"", "AIAction_Attack", "skipInvalidAttack", ATTACK_SKIP_INVALID},
};
static const char *const deps[] = {"ui_api", "combat_prepare", "combat_move_sync"};
static wl3_feature ap_trace = {"ap_trace", 0, NULL, 0, hooks, WL3_COUNT(hooks), offsets, WL3_COUNT(offsets), post, deps, WL3_COUNT(deps), 0, 0};
WL3_REGISTER(ap_trace);
