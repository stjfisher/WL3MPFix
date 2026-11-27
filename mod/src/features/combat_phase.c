/* combat_phase: the shared player phase behind the host's "Shared player turns" option (docs/COMBAT.md, "Shared player
 * turns"). combat_phase (flags 0) owns every site below and answers on every peer from the phase it knows for the fight;
 * combat_phase_3p (three-player only) carries the host's phase message and provides the option. The rules are in
 * combat_phase_logic.c, the caller classes in combat_phase_callers.c and the HUD in combat_phase_hud.c.
 *
 * Outside any phase, one base-game fix: before a fight's first turn switch CombatZone.currentFaction is still its
 * default 0, so on the host IsLocalPlayersTurn reads true, and Pc.ShowMovementRange draws the selected PC's move range
 * before the PC has a square; MovementRangeFx's DrawOverTimeSystem then throws every frame when the PC can't move one
 * square and still attack (re/out/s9i2c_input.c ShowMovementRange). Its call answers false until the fight's
 * firstRoundStarted, the flag the base game's own InputManager.CanDoCombatPathing refuses on (re/out/s9i2_input.c),
 * which every peer whose faction is in the fight sets at the first turn switch (SwitchToNextGroup_Server on the host,
 * RpcSelectNextGroup), so every peer that can read its own turn there. */
#include "../core/il2cpp.h"
#include "../game/players.h"
#include "../game/netmsg.h"
#include "ui_api.h"
#include "mod_options_api.h"
#include "combat_gate.h"
#include "combat_phase_api.h"
#include "combat_phase_callers.h"
#include "combat_phase_hover_api.h"
#include "combat_phase_hud.h"
#include "combat_phase_logic.h"
#include "combat_turnlog_api.h"
#include "combat_turnlog_logic.h"
#include "combat_turns_api.h"
#include <intrin.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#pragma intrinsic(_ReturnAddress)

#define F(t,p,o) (*(t *)((unsigned char *)(p)+(o)))
#define ZONE_IN_COMBAT 0x4Au
#define ZONE_FIRST_ROUND 0x4Cu
#define EARLY_RANGE_LINES 20u
#define SHOW_RANGE_RETURN 0x7FD5D4u /* after Pc.ShowMovementRange's call of IsLocalPlayersTurn (the caller table's 0x7FD5CF) */
#define ZONE_MOBS 0x50u
#define ZONE_NPCS 0x58u
#define ZONE_PCS 0x60u
#define ZONE_CAR 0x68u
#define ZONE_DOWNED 0x88u
#define PC_TURNS_UNCONSCIOUS 0x474u
#define ZONE_INCAPACITATED 0x90u
#define ZONE_ORDER 0x98u
#define ZONE_CURRENT 0xB4u
#define ZONE_CURRENT_NPC 0xC0u
#define ZONE_GROUP 0xC8u
#define ZONE_REQUESTED 0xD0u
#define ZONE_ROUND 0xD4u
#define ZONE_ROGUES 0xE8u
#define ZONE_AI 0x140u
#define MOB_ZONE 0x88u
#define MOB_STATE 0x10Cu
#define MOB_AP 0x110u
#define MOB_FACTION 0x164u
#define GAME_PCS 0x78u
#define DIED_MOB 0x10u
#define DIED_RESULT 0x18u
#define RESULT_ATTACKER 0x18u
#define LOOP_STATE 0x10u
#define LOOP_ZONE 0x20u
#define IDENTITY_NET_ID 0x34u
#define RESEND_MS 1000u
#define MAX_ORDER 64
#define MERGE_JOINERS 64u

extern bool wl3_combat_vehicle_keeps_turn(int turn, bool car_standing_here);
extern void wl3_combat_fight_standing(const unsigned char *states, size_t n, bool car_keeps_turn, bool *standing, bool *dead);
extern bool wl3_combat_roster_decides_presence(bool three_player_rules, bool guest_faction);
bool wl3_combat_allyturn_keeps_turn(void *zone, int faction);

static wl3_feature combat_phase, combat_phase_3p;
static wl3_phase_book book;
static unsigned running_views;
static uint32_t last_phase_id;
static ULONGLONG sent_at[WL3_PHASE_ZONES];
static struct { uintptr_t zone; uint32_t phase; uintptr_t mob[MERGE_JOINERS]; unsigned count; } merged;
/* The member whose base end is running. Inside it the end's downed tick can raise that member's own request
 * (RemoveMobFromCombat_Server), and another member's end can be sent while the book doesn't have this one ended yet. */
static struct { uintptr_t zone; uint32_t phase; int faction; } ending = {0, 0, -1};
static struct {
    uint32_t phase;
    wl3_phase_cause cause;
    const char *source;
    wl3_combat_phase_end_fn end;
    const MethodInfo *m;
} deferred[WL3_PHASE_ZONES][WL3_PHASE_SLOTS];
/* The functions the mod's own predicate calls return into, as GameAssembly RVA ranges: il2cpp_runtime_invoke's invokers
 * of the four predicates, and Runtime::Invoke. */
static struct { DWORD begin, end; } invokers[6];
static size_t invoker_count, predicate_invokers;
static bool runtime_invoke_found;
static wl3_phase_latch last_latch = (wl3_phase_latch)-1;
static wl3_turnlog_rate phase_rate, member_rate, caller_rate, wire_rate;
static unsigned early_ranges;
static const MethodInfo *rogue_m, *tick_m, *remove_m, *delayed_send_m, *delayed_has_m, *rank_m, *identity_m, *find_local_m, *component_m;
static Il2CppClass *pc_class;
static uint32_t zone_type;
static Il2CppClass *(*class_of)(Il2CppObject *);
static bool (*assignable)(Il2CppClass *, Il2CppClass *);

/* ---- fields and lists (layouts checked in post) ---- */
static int list_count(void *list) {
    void *items;
    int n;
    if (!list) return 0;
    items = F(void *, list, 0x10);
    n = F(int, list, 0x18);
    if (!items || n < 0 || (size_t)n > F(size_t, items, 0x18)) return 0;
    return n;
}
static void *list_item(void *list, int i) { return F(void *, F(void *, list, 0x10), 0x20 + (size_t)i * 8); }
static size_t read_order(void *zone, int *out) {
    void *list = F(void *, zone, ZONE_ORDER);
    int n = list_count(list);
    size_t count = 0;
    for (int i = 0; i < n && count < MAX_ORDER; ++i) out[count++] = F(int, F(void *, list, 0x10), 0x20 + (size_t)i * 4);
    return count;
}
static int faction_of(void *mob) { return F(int, mob, MOB_FACTION); }
static bool standing(void *mob) { return F(unsigned char, mob, MOB_STATE) == 0; }
static bool is_a(void *object, Il2CppClass *klass) {
    return object && klass && class_of && assignable && assignable(klass, class_of((Il2CppObject *)object));
}
static bool is_host(void) { return wl3_local_faction() == 0; }
static bool member_present(int faction) {
    return !wl3_combat_roster_decides_presence(wl3_combat_turns_in_force() != 0, wl3_is_guest_faction(faction)) || wl3_player_present(faction);
}
static unsigned present_guests(void) { return (member_present(1) ? wl3_phase_bit(1) : 0u) | (member_present(232) ? wl3_phase_bit(232) : 0u); }
static uint32_t net_id_of(void *behaviour) {
    void *identity = NULL;
    if (!wl3_ui_invoke_checked(identity_m, behaviour, NULL, &identity) || !identity) return 0;
    return F(uint32_t, identity, IDENTITY_NET_ID);
}
static void *zone_for_net_id(uint32_t id) {
    void *object = NULL, *zone = NULL, *args[1];
    args[0] = &id;
    if (!wl3_ui_invoke_checked(find_local_m, NULL, args, &object) || !object) return NULL;
    args[0] = wl3_gc_target(zone_type);
    if (!wl3_ui_invoke_checked(component_m, object, args, &zone)) return NULL;
    return zone;
}
static void factions_text(unsigned mask, char *out, size_t size) {
    size_t used = 0;
    out[0] = 0;
    for (int slot = 0; slot < WL3_PHASE_SLOTS; ++slot)
        if (mask & (1u << slot)) {
            int n = snprintf(out + used, size - used, "%s%d", used ? "," : "", wl3_phase_slot_faction(slot));
            if (n < 0 || (size_t)n >= size - used) break;
            used += (size_t)n;
        }
    if (!used) snprintf(out, size, "-");
}

/* ---- logging ---- */
static bool admit(wl3_turnlog_rate *rate, const char *kind) {
    unsigned dropped = 0;
    wl3_turnlog_verdict verdict = wl3_turnlog_rate_take(rate, GetTickCount64(), &dropped);
    if (verdict == WL3_TURNLOG_DROP) return false;
    if (dropped) wl3_log("combat_phase: %u %s lines were dropped by the rate limit", dropped, kind);
    if (verdict == WL3_TURNLOG_WRITE_LAST) wl3_log("combat_phase: the %s lines reach their limit after this one", kind);
    return true;
}
static void log_latch(wl3_phase_latch latch, bool option, bool available, bool host, bool rules) {
    if (latch == last_latch) return;
    last_latch = latch;
    wl3_log("combat_phase: shared player turns %s from the next player turn (option=%d available=%d host=%d three-player rules=%d)",
            wl3_phase_latch_name(latch), option, available, host, rules);
}
static void log_unknown(wl3_phase_target target, DWORD rva) {
    if (admit(&caller_rate, "unclassified caller"))
        wl3_log("combat_phase: %s called from unclassified RVA 0x%lX during a phase; it gets the base answer",
                wl3_phase_target_name(target), rva);
}

/* ---- the book, its message and this peer's own view ---- */
/* The host's zone also has to be in combat: inCombat is written only on the server (CombatZone.Start,
 * CheckForEndCombat_Server), so a guest's zone never shows it. */
static wl3_phase_entry *running_entry(void *zone) {
    wl3_phase_entry *e = zone ? wl3_phase_book_find(&book, (uintptr_t)zone) : NULL;
    if (!e || !wl3_phase_running(&e->phase)) return NULL;
    return !is_host() || F(bool, zone, ZONE_IN_COMBAT) ? e : NULL;
}
static wl3_phase_entry *view_entry(void *zone) {
    return running_views && wl3_feature_active(&combat_phase) ? running_entry(zone) : NULL;
}
static const wl3_phase *view_of(void *zone) {
    wl3_phase_entry *e = view_entry(zone);
    return e ? &e->phase : NULL;
}
static size_t index_of(const wl3_phase_entry *e) { return (size_t)(e - book.entry); }
static void send_phase(wl3_phase_entry *e, const wl3_phase *phase) {
    unsigned char wire[WL3_PHASE_WIRE_SIZE];
    wl3_phase sent = *phase;
    if (!wl3_feature_active(&combat_phase_3p) || !is_host()) return;
    if (ending.zone == e->zone && ending.phase == phase->id && wl3_phase_member(phase, ending.faction))
        sent.ended |= wl3_phase_bit(ending.faction);
    wl3_phase_encode(wire, e->net_id, &sent);
    sent_at[index_of(e)] = GetTickCount64();
    if (wl3_netmsg_broadcast_to_clients(WL3_PHASE_MESSAGE, wire, sizeof(wire), NULL) < 0 && admit(&wire_rate, "message"))
        wl3_log("combat_phase: the phase message for zone net id %u could not be sent", e->net_id);
}
/* SwitchToNextGroup_Server's entry is the only reset of currentNpc on the host, and the ally stage's end skips it. On a
 * guest, Npc.StartCombatTurn_Client sets it for each ally's turn after RpcSelectNextGroup's reset. End Turn refuses
 * while it is set (EndTurnButtonContainerElement.OnEndTurnClicked). */
static void clear_current_npc(void *zone, uint32_t phase) {
    if (!F(void *, zone, ZONE_CURRENT_NPC)) return;
    if (!wl3_store_reference((Il2CppObject *)zone, (void **)((unsigned char *)zone + ZONE_CURRENT_NPC), NULL)) {
        if (admit(&phase_rate, "phase")) wl3_log("combat_phase: phase %u: CombatZone.currentNpc could not be cleared (zone=%p)", phase, zone);
        return;
    }
    wl3_debug("combat_phase: phase %u: the players act; CombatZone.currentNpc cleared (zone=%p)", phase, zone);
}
static wl3_combat_phase_start_fn start_observer;
void wl3_combat_phase_set_start_observer(wl3_combat_phase_start_fn observer) { start_observer = observer; }
static wl3_combat_phase_switch_fn switch_observer;
void wl3_combat_phase_set_switch_observer(wl3_combat_phase_switch_fn observer) { switch_observer = observer; }
static void view_changed(wl3_phase_entry *e, void *zone, const wl3_phase *before, int rpc_leader) {
    int local = wl3_local_faction();
    wl3_phase_peer_events events = wl3_phase_peer_step(&e->peer, before, &e->phase, local, local == 0, rpc_leader);
    running_views = wl3_phase_book_running(&book);
    if (start_observer && wl3_phase_starts(before, &e->phase)) start_observer(zone, &e->phase);
    if (events.clear_npc) clear_current_npc(zone, e->phase.id);
    if (events.part_starts) wl3_debug("combat_phase: phase %u: this player's part starts (zone=%p own start=%d)", e->phase.id, zone, events.own_start);
    if (events.part_ends) wl3_debug("combat_phase: phase %u: this player's part ended (zone=%p)", e->phase.id, zone);
    wl3_phase_hud_apply(zone, &e->phase, &events, local);
    wl3_combat_phase_hover_view(zone, &e->phase);
}
static void host_changed(wl3_phase_entry *e, void *zone, const wl3_phase *before) {
    send_phase(e, &e->phase);
    view_changed(e, zone, before, -1);
}
static void end_phase(wl3_phase_entry *e, void *zone, const char *why) {
    wl3_phase before = e->phase;
    e->phase.stage = WL3_PHASE_OFF;
    e->phase.merging = false;
    if (admit(&phase_rate, "phase"))
        wl3_log("combat_phase: phase %u ends zone=%p round=%d leader=%d (%s)", before.id, zone, before.round, before.leader, why);
    host_changed(e, zone, &before);
}
/* CombatZone.CleanupReferences (game over, teardown, OnDestroy, Save & Exit): the zone object may be freed after it, and
 * a later fight at the same address mustn't find its phase. */
static void forget(wl3_phase_entry *e, void *zone) {
    size_t i = index_of(e);
    if (wl3_phase_running(&e->phase)) {
        wl3_phase off = e->phase;
        off.stage = WL3_PHASE_OFF;
        off.merging = false;
        send_phase(e, &off);
        if (admit(&phase_rate, "phase"))
            wl3_log("combat_phase: phase %u ends zone=%p round=%d leader=%d (the fight is cleaned up)", e->phase.id, zone, e->phase.round,
                    e->phase.leader);
    }
    wl3_phase_hud_forget(zone);
    wl3_combat_phase_hover_forget(zone, e->net_id);
    if (merged.zone == (uintptr_t)zone) merged.zone = 0;
    memset(e, 0, sizeof(*e));
    wl3_phase_peer_init(&e->peer);
    sent_at[i] = 0;
    running_views = wl3_phase_book_running(&book);
}

/* ---- member ends (host) ---- */
static void run_end(void *zone, uint32_t phase, int faction, bool swap, wl3_combat_phase_end_fn end, const MethodInfo *m) {
    int current = F(int, zone, ZONE_CURRENT);
    uintptr_t outer_zone = ending.zone;
    uint32_t outer_phase = ending.phase;
    int outer_faction = ending.faction;
    ending.zone = (uintptr_t)zone;
    ending.phase = phase;
    ending.faction = faction;
    if (swap) F(int, zone, ZONE_CURRENT) = faction;
    __try {
        end(zone, faction, m);
    } __finally {
        F(int, zone, ZONE_CURRENT) = current;
        ending.zone = outer_zone;
        ending.phase = outer_phase;
        ending.faction = outer_faction;
    }
}
static bool member_end(wl3_phase_entry *e, void *zone, int faction, wl3_phase_cause cause, const char *source,
                       wl3_combat_phase_end_fn end, const MethodInfo *m) {
    wl3_phase before = e->phase, after = e->phase;
    wl3_phase_end_plan plan = wl3_phase_plan_end(&e->phase, faction, cause);
    int current = F(int, zone, ZONE_CURRENT);
    bool requested = F(bool, zone, ZONE_REQUESTED);
    char acting[32];
    if (ending.zone == (uintptr_t)zone && ending.faction == faction) return true;
    if (!wl3_phase_mark_ended(&after, faction, cause)) return false;
    /* Sent before the base end, so peers have the member ended when its characters' end-of-turn RPCs arrive. The book is
     * marked after it: in the base game the faction ending its turn is still currentFaction while its end runs, and the
     * FACTION and Luck answers keep that for a member. */
    send_phase(e, &after);
    if (plan.base_end && end) run_end(zone, after.id, faction, plan.swap, end, m);
    if (e->phase.id == after.id) wl3_phase_mark_ended(&e->phase, faction, cause);
    F(bool, zone, ZONE_REQUESTED) = wl3_phase_flag(&e->phase);
    view_changed(e, zone, &before, -1);
    factions_text(e->phase.members & ~e->phase.ended, acting, sizeof(acting));
    if (admit(&member_rate, "member"))
        wl3_log("combat_phase: phase %u: faction %d ended (%s%s%s; base end %s) zone=%p; still acting: %s", e->phase.id, faction,
                wl3_phase_cause_name(cause), source ? ", " : "", source ? source : "",
                plan.base_end ? (plan.swap ? "run as the current faction" : "run") : "not run", zone, acting);
    if (source) wl3_combat_turnlog_request(source, zone, faction, current, requested, NULL, true);
    return true;
}
static const wl3_phase_queue_ops *queue_ops;
static bool defer_to_queue(wl3_phase_entry *e, void *zone, int faction, wl3_phase_cause cause, const char *source, wl3_combat_phase_end_fn end,
                           const MethodInfo *m) {
    int slot = wl3_phase_slot(faction);
    if (!wl3_phase_end_waits_for_commands(cause) || slot < 0 || !queue_ops || !queue_ops->defer_end || !queue_ops->defer_end(zone, faction))
        return false;
    deferred[index_of(e)][slot].phase = e->phase.id;
    deferred[index_of(e)][slot].cause = cause;
    deferred[index_of(e)][slot].source = source;
    deferred[index_of(e)][slot].end = end;
    deferred[index_of(e)][slot].m = m;
    wl3_combat_turnlog_request(source, zone, faction, F(int, zone, ZONE_CURRENT), F(bool, zone, ZONE_REQUESTED), "deferred-member", false);
    if (admit(&member_rate, "member"))
        wl3_log("combat_phase: phase %u: %s request of faction %d waits for its queued and running commands zone=%p", e->phase.id, source,
                faction, zone);
    return true;
}
static bool member_request(void *zone, int faction, wl3_phase_cause cause, const char *source, wl3_combat_phase_end_fn end,
                           const MethodInfo *m) {
    wl3_phase_entry *e;
    wl3_phase_end_verdict verdict;
    if (!wl3_feature_active(&combat_phase) || !(e = running_entry(zone))) return false;
    verdict = wl3_phase_judge_end(&e->phase, faction, cause);
    if (verdict == WL3_PHASE_END_ACCEPT && ending.zone == (uintptr_t)zone && ending.faction == faction) verdict = WL3_PHASE_END_ALREADY_ENDED;
    if (verdict == WL3_PHASE_END_NOT_MEMBER) return false;
    if (verdict != WL3_PHASE_END_ACCEPT) {
        wl3_combat_turnlog_request(source, zone, faction, F(int, zone, ZONE_CURRENT), F(bool, zone, ZONE_REQUESTED),
                                   wl3_phase_end_verdict_name(verdict), false);
        if (admit(&member_rate, "member"))
            wl3_log("combat_phase: phase %u: %s request of faction %d withheld (%s) zone=%p", e->phase.id, source, faction,
                    wl3_phase_end_verdict_name(verdict), zone);
        return true;
    }
    if (defer_to_queue(e, zone, faction, cause, source, end, m)) return true;
    return member_end(e, zone, faction, cause, source, end, m);
}
void wl3_combat_phase_end_deferred(void *zone, int faction, bool run) {
    wl3_phase_entry *e = wl3_feature_active(&combat_phase) && zone ? wl3_phase_book_find(&book, (uintptr_t)zone) : NULL;
    int slot = wl3_phase_slot(faction);
    bool kept = e && slot >= 0 && deferred[index_of(e)][slot].end, current = kept && running_entry(zone) == e && deferred[index_of(e)][slot].phase == e->phase.id;
    wl3_phase_cause cause;
    const char *source;
    wl3_combat_phase_end_fn end;
    const MethodInfo *m;
    if (!kept) {
        if (run && admit(&member_rate, "member")) wl3_log("combat_phase: faction %d's deferred End Turn is due but none is kept for zone=%p", faction, zone);
        return;
    }
    cause = deferred[index_of(e)][slot].cause;
    source = deferred[index_of(e)][slot].source;
    end = deferred[index_of(e)][slot].end;
    m = deferred[index_of(e)][slot].m;
    memset(&deferred[index_of(e)][slot], 0, sizeof(deferred[0][0]));
    if (!run) return;
    if (!current) {
        if (admit(&member_rate, "member")) wl3_log("combat_phase: faction %d's deferred End Turn is due but was kept for another phase of zone=%p", faction, zone);
        return;
    }
    member_end(e, zone, faction, cause, source, end, m);
}
bool wl3_combat_phase_end_command(void *zone, int faction, const char *source, wl3_combat_phase_end_fn end, const MethodInfo *m) {
    return member_request(zone, faction, WL3_PHASE_BY_COMMAND, source, end, m);
}
/* A merge's own request (the absorbed fight, CombatZone.mergingCombat set) finds no phase there: merge_detour ended it. */
bool wl3_combat_phase_downed(void *zone, int faction, wl3_combat_phase_end_fn end, const MethodInfo *m) {
    return member_request(zone, faction, WL3_PHASE_BY_DOWNED, "downed", end, m);
}
bool wl3_combat_phase_leader_death(void *zone) {
    wl3_phase_entry *e;
    if (!wl3_feature_active(&combat_phase) || !(e = running_entry(zone))) return false;
    member_end(e, zone, e->phase.leader, WL3_PHASE_BY_DEATH, NULL, NULL, NULL);
    return true;
}
bool wl3_combat_phase_runs(void *zone) { return view_of(zone) != NULL; }
bool wl3_combat_phase_runs_anywhere(void) { return running_views && wl3_feature_active(&combat_phase); }
const wl3_phase *wl3_combat_phase_view(void *zone, uint32_t *net_id) {
    wl3_phase_entry *e = view_entry(zone);
    if (net_id) *net_id = e ? e->net_id : 0;
    return e ? &e->phase : NULL;
}
void *wl3_combat_phase_zone(uint32_t net_id) {
    wl3_phase_entry *e = wl3_phase_book_find_id(&book, net_id);
    return e && view_of((void *)e->zone) ? (void *)e->zone : NULL;
}
int wl3_combat_phase_acting(void *zone, int faction) {
    const wl3_phase *view = view_of(zone);
    return view ? wl3_phase_acting(view, faction) : -1;
}
/* The mod's own call of IsLocalPlayersTurn gets the base answer: caller() leaves a runtime invoke unanswered. */
int wl3_combat_phase_local_turn(void *zone) {
    const wl3_phase *view = view_of(zone);
    void *base;
    if (view) return wl3_phase_acting(view, wl3_local_faction());
    base = zone ? wl3_ui_unbox(wl3_ui_call(zone, "IsLocalPlayersTurn", 0, NULL)) : NULL;
    return base ? *(bool *)base : -1;
}
void wl3_combat_phase_set_queue(const wl3_phase_queue_ops *ops) { queue_ops = ops; }
bool wl3_combat_phase_queue_idle(void *zone) { return !queue_ops || queue_ops->idle(zone); }

/* ---- the phase start (host) ---- */
static wl3_phase_member_fight judge_member(void *zone, int faction) {
    unsigned char states[512];
    size_t n = 0;
    bool alive, dead;
    void *car = F(void *, zone, ZONE_CAR), *lists[3], *g = wl3_ui_singleton("", "Game");
    wl3_phase_member_fight fight;
    lists[0] = F(void *, zone, ZONE_PCS);
    lists[1] = F(void *, zone, ZONE_DOWNED);
    lists[2] = F(void *, zone, ZONE_INCAPACITATED);
    for (int k = 0; k < 3; ++k)
        for (int i = 0; i < list_count(lists[k]) && n < sizeof(states); ++i) {
            void *pc = list_item(lists[k], i);
            if (pc && pc != car && faction_of(pc) == faction) states[n++] = F(unsigned char, pc, MOB_STATE);
        }
    if (g) {
        void *pcs = F(void *, g, GAME_PCS);
        for (int i = 0; i < list_count(pcs) && i < 64 && n < sizeof(states); ++i) {
            void *pc = list_item(pcs, i);
            if (pc && pc != car && faction_of(pc) == faction && F(void *, pc, MOB_ZONE) == zone) states[n++] = F(unsigned char, pc, MOB_STATE);
        }
    }
    wl3_combat_fight_standing(states, n,
                              wl3_combat_vehicle_keeps_turn(faction, car && standing(car) && F(void *, car, MOB_ZONE) == zone && faction_of(car) == faction),
                              &alive, &dead);
    fight.alive = alive;
    fight.dead = dead;
    fight.present = member_present(faction);
    fight.kept = !(alive && fight.present) && wl3_combat_allyturn_keeps_turn(zone, faction);
    return fight;
}
static void start_turn_of(void *mob, int round) {
    void *args[1];
    args[0] = &round;
    wl3_ui_call(mob, "StartCombatTurn_Server", 1, args);
}
static void start_member(void *zone, int faction, int round) {
    void *pcs = F(void *, zone, ZONE_PCS), *car = F(void *, zone, ZONE_CAR), *ai = F(void *, zone, ZONE_AI), *r;
    int n = list_count(pcs);
    for (int i = 0; i < n && i < list_count(pcs); ++i) {
        void *pc = list_item(pcs, i), *rogue = NULL;
        if (!pc || faction_of(pc) != faction) continue;
        r = wl3_ui_unbox(wl3_ui_call(pc, "IsCnpc", 0, NULL));
        if (r && *(bool *)r && wl3_ui_invoke_checked(rogue_m, pc, NULL, &rogue) && (rogue = wl3_ui_unbox(rogue)) != NULL && *(bool *)rogue) {
            void *args[1];
            args[0] = pc;
            wl3_ui_call(F(void *, zone, ZONE_ROGUES), "Add", 1, args);
            continue;
        }
        if (standing(pc)) start_turn_of(pc, round);
    }
    if (faction == 0 && car && standing(car) && F(void *, car, MOB_ZONE) == zone) start_turn_of(car, round);
    if (ai) {
        void *has = NULL, *args[1];
        args[0] = &faction;
        if (wl3_ui_invoke_checked(delayed_has_m, ai, args, &has) && (has = wl3_ui_unbox(has)) != NULL && *(bool *)has)
            wl3_ui_invoke_checked(delayed_send_m, zone, args, NULL);
    }
}
static void append(char *text, size_t size, size_t *used, const char *fmt, ...) {
    va_list a;
    int n;
    va_start(a, fmt);
    n = vsnprintf(text + *used, size - *used, fmt, a);
    va_end(a);
    if (n > 0 && (size_t)n < size - *used) *used += (size_t)n;
    else text[*used] = 0;
}
/* Pc.TickDownedPcs_Server ticks only an Unconscious character (mobState 1); the line says which were there. */
static void tick_member(void *zone, int faction) {
    void *downed = F(void *, zone, ZONE_DOWNED), *g;
    char text[320];
    size_t used = 0;
    int listed = 0;
    text[0] = 0;
    for (int i = list_count(downed) - 1; i >= 0; --i) {
        void *pc;
        int before, state;
        bool ran;
        if (i >= list_count(downed)) continue;
        pc = list_item(downed, i);
        if (!pc || faction_of(pc) != faction) continue;
        before = F(int, pc, PC_TURNS_UNCONSCIOUS);
        state = F(unsigned char, pc, MOB_STATE);
        ran = wl3_ui_invoke_checked(tick_m, pc, NULL, NULL) != 0;
        ++listed;
        append(text, sizeof(text), &used, "%s netId %u state %d turns %d->%d%s", used ? "," : "", net_id_of(pc), state, before,
               F(int, pc, PC_TURNS_UNCONSCIOUS), ran ? "" : " (the call failed)");
    }
    if (!listed && (g = wl3_ui_singleton("", "Game")) != NULL) {
        void *pcs = F(void *, g, GAME_PCS);
        for (int i = 0; i < list_count(pcs) && i < 64; ++i) {
            void *pc = list_item(pcs, i), *in;
            if (!pc || faction_of(pc) != faction) continue;
            in = F(void *, pc, MOB_ZONE);
            append(text, sizeof(text), &used, "%s netId %u state %d %s", used ? "," : "", net_id_of(pc), F(unsigned char, pc, MOB_STATE),
                   in == zone ? "in this fight" : in ? "in another fight" : "in no fight");
        }
    }
    if (admit(&member_rate, "member"))
        wl3_log("combat_phase: faction %d's downed tick at the phase start (zone=%p): %d of its characters in downedPcs%s%s", faction, zone,
                listed, listed ? ":" : used ? "; Game.pcs has" : "", text);
}
static void group_allies(void *zone, int faction) {
    void *npcs = F(void *, zone, ZONE_NPCS), *group = F(void *, zone, ZONE_GROUP);
    size_t ranks = group ? F(size_t, group, 0x18) : 0;
    for (int i = 0; i < list_count(npcs); ++i) {
        void *npc = list_item(npcs, i), *boxed = NULL, *args[1];
        int rank;
        if (!npc || faction_of(npc) != faction || !wl3_ui_invoke_checked(rank_m, npc, NULL, &boxed) || !(boxed = wl3_ui_unbox(boxed)))
            continue;
        rank = *(int *)boxed;
        if (rank < 0 || (size_t)rank >= ranks || !F(void *, group, 0x20 + (size_t)rank * 8)) continue;
        args[0] = npc;
        wl3_ui_call(F(void *, group, 0x20 + (size_t)rank * 8), "Add", 1, args);
    }
}
static bool group_has_standing(void *zone) {
    void *group = F(void *, zone, ZONE_GROUP);
    size_t ranks = group ? F(size_t, group, 0x18) : 0;
    for (size_t r = 0; r < ranks; ++r) {
        void *list = F(void *, group, 0x20 + r * 8);
        for (int i = 0; i < list_count(list); ++i)
            if (list_item(list, i) && standing(list_item(list, i))) return true;
    }
    return false;
}
/* What the base loop's ally phase would otherwise run again after the players. */
static void clear_group(void *zone) {
    void *group = F(void *, zone, ZONE_GROUP);
    size_t ranks = group ? F(size_t, group, 0x18) : 0;
    for (size_t r = 0; r < ranks; ++r) {
        void *list = F(void *, group, 0x20 + r * 8);
        if (list && list_count(list)) {
            F(int, list, 0x18) = 0;
            F(unsigned int, list, 0x1c)++;
        }
    }
}
static wl3_phase_entry *host_start(void *zone, int leader) {
    wl3_phase_entry *e = wl3_phase_book_find(&book, (uintptr_t)zone);
    int round = F(int, zone, ZONE_ROUND), order[MAX_ORDER];
    bool option = wl3_mo_value(WL3_MO_SHARED_TURNS) != 0, available = wl3_mo_available(WL3_MO_SHARED_TURNS) != 0;
    bool host = is_host(), rules = wl3_combat_turns_in_force() != 0;
    wl3_phase_member_fight fight[WL3_PHASE_SLOTS];
    wl3_phase_start_plan plan;
    wl3_phase_latch latch;
    wl3_phase before;
    uint32_t net_id;
    size_t count;
    char members[32], ended[32], turn_starts[32], taken_text[32];
    unsigned taken;
    if (e && wl3_phase_repeat_start(&e->phase, leader, round)) {
        if (admit(&phase_rate, "phase"))
            wl3_log("combat_phase: phase %u: the turn start of faction %d was sent again (zone=%p round=%d); the phase isn't started twice",
                    e->phase.id, leader, zone, round);
        return e;
    }
    if (e && wl3_phase_running(&e->phase)) end_phase(e, zone, "the turn moved on");
    latch = wl3_phase_latch_for(option, available, host, rules);
    log_latch(latch, option, available, host, rules);
    if (!host || !wl3_is_player_faction(leader)) return NULL;
    /* Also with the option off, so a toggle on later in the round doesn't give a player a second turn in it. */
    e = wl3_phase_book_take(&book, (uintptr_t)zone);
    taken = wl3_phase_turns_taken(e, round);
    wl3_phase_note_turns(e, round, wl3_phase_bit(leader));
    if (latch != WL3_PHASE_LATCH_ON) return NULL;
    count = read_order(zone, order);
    memset(fight, 0, sizeof(fight));
    for (int slot = 0; slot < WL3_PHASE_SLOTS; ++slot)
        if (wl3_phase_slot_faction(slot) != leader) fight[slot] = judge_member(zone, wl3_phase_slot_faction(slot));
    /* playerRequestedEndTurn can only be combat_allyturn's here: SwitchToNextGroup_Server clears it at its entry, and
     * only combat_allyturn sets it before the tail jump this runs at. */
    plan = wl3_phase_plan_start(order, count, leader, round == 1, F(bool, zone, ZONE_REQUESTED), taken, fight);
    if (!plan.members) {
        if (taken & ~wl3_phase_bit(leader) && admit(&phase_rate, "phase")) {
            factions_text(taken & ~wl3_phase_bit(leader), taken_text, sizeof(taken_text));
            wl3_log("combat_phase: faction %d's turn in round %d is its own (zone=%p): %s already had theirs this round", leader, round, zone,
                    taken_text);
        }
        return NULL;
    }
    if (!(net_id = net_id_of(zone))) {
        if (admit(&phase_rate, "phase")) wl3_log("combat_phase: zone %p has no network id; its players take normal turns this round", zone);
        return NULL;
    }
    for (int slot = 0; slot < WL3_PHASE_SLOTS; ++slot) {
        int faction = wl3_phase_slot_faction(slot);
        const wl3_phase_member_start *s = &plan.start[slot];
        if (!(plan.members & (1u << slot)) || faction == leader) continue;
        if (s->start) start_member(zone, faction, round);
        if (s->tick) tick_member(zone, faction);
        if (s->remove) {
            void *args[1];
            args[0] = &faction;
            wl3_ui_invoke_checked(remove_m, zone, args, NULL);
        }
        if (s->allies) group_allies(zone, faction);
    }
    wl3_phase_note_turns(e, round, plan.members);
    e->net_id = net_id;
    before = e->phase;
    e->phase = wl3_phase_begin(++last_phase_id, round, leader, plan.members, plan.ended, group_has_standing(zone));
    e->phase.base_start = plan.base_start;
    F(bool, zone, ZONE_REQUESTED) = wl3_phase_flag(&e->phase);
    if (merged.zone == (uintptr_t)zone) merged.zone = 0;
    factions_text(plan.members, members, sizeof(members));
    factions_text(plan.ended, ended, sizeof(ended));
    factions_text(plan.base_start, turn_starts, sizeof(turn_starts));
    if (admit(&phase_rate, "phase"))
        wl3_log("combat_phase: phase %u starts zone=%p round=%d leader=%d members=%s ended at start=%s allies first=%d turn starts=%s",
                e->phase.id, zone, round, leader, members, ended, e->phase.stage == WL3_PHASE_ALLIES, turn_starts);
    view_changed(e, zone, &before, -1);
    return e;
}
static void (*start_original)(void *, int, bool, const MethodInfo *);
static void start_detour(void *zone, int faction, bool first, const MethodInfo *m) {
    wl3_phase_entry *e = zone && wl3_feature_active(&combat_phase) ? host_start(zone, faction) : NULL;
    start_original(zone, faction, first, m);
    if (zone && switch_observer && wl3_feature_active(&combat_phase)) switch_observer(zone);
    if (e && wl3_phase_running(&e->phase)) send_phase(e, &e->phase);
}

/* ---- the turn loop (host) ---- */
/* The book, not running_entry: the entry a fight that left combat still has is what ends its phase here. */
bool wl3_combat_phase_turn_loop(void *coroutine) {
    void *zone;
    wl3_phase_entry *e;
    wl3_phase before;
    wl3_phase_loop_step step;
    unsigned gone;
    if (!coroutine || !wl3_feature_active(&combat_phase)) return false;
    zone = F(void *, coroutine, LOOP_ZONE);
    e = zone ? wl3_phase_book_find(&book, (uintptr_t)zone) : NULL;
    if (!e || !wl3_phase_running(&e->phase)) {
        if (zone && queue_ops) queue_ops->tick(zone, NULL, e ? e->net_id : 0);
        return false;
    }
    gone = wl3_phase_absent(&e->phase, present_guests());
    for (int slot = 0; slot < WL3_PHASE_SLOTS; ++slot)
        if (gone & (1u << slot)) member_end(e, zone, wl3_phase_slot_faction(slot), WL3_PHASE_BY_DISCONNECT, NULL, NULL, NULL);
    if (queue_ops) queue_ops->tick(zone, wl3_phase_running(&e->phase) ? &e->phase : NULL, e->net_id);
    before = e->phase;
    step = wl3_phase_loop(&e->phase, F(int, coroutine, LOOP_STATE), F(bool, zone, ZONE_REQUESTED), F(bool, zone, ZONE_IN_COMBAT),
                          wl3_combat_phase_queue_idle(zone));
    switch (step.action) {
    case WL3_PHASE_LOOP_REWIND:
        F(int, coroutine, LOOP_STATE) = step.wait_state;
        F(bool, zone, ZONE_REQUESTED) = wl3_phase_flag(&e->phase);
        if (before.stage == WL3_PHASE_ALLIES) {
            if (admit(&phase_rate, "phase")) wl3_log("combat_phase: phase %u: the allies have acted; the players act now (zone=%p)", e->phase.id, zone);
            host_changed(e, zone, &before);
        }
        break;
    case WL3_PHASE_LOOP_PROCEED: {
        int order[MAX_ORDER], last = wl3_phase_proceed_faction(&before, order, read_order(zone, order));
        if (last >= 0) F(int, zone, ZONE_CURRENT) = last;
        if (admit(&phase_rate, "phase"))
            wl3_log("combat_phase: phase %u ends zone=%p round=%d leader=%d (everyone ended; the turn moves on after faction %d)",
                    before.id, zone, before.round, before.leader, last);
        host_changed(e, zone, &before);
        break;
    }
    case WL3_PHASE_LOOP_CLEAR_ALLIES:
        clear_group(zone);
        break;
    case WL3_PHASE_LOOP_NONE:
        if (!wl3_phase_running(&e->phase)) {
            if (admit(&phase_rate, "phase")) wl3_log("combat_phase: phase %u ends zone=%p round=%d (the fight is over)", before.id, zone, before.round);
            host_changed(e, zone, &before);
        }
        break;
    }
    if (wl3_phase_running(&e->phase) && GetTickCount64() - sent_at[index_of(e)] >= RESEND_MS) send_phase(e, &e->phase);
    return true;
}

/* ---- deaths and merges (the host's: OnMobDied returns at once off the server; MergeCombats doesn't, but off the server its
 * RpcSetMergingCombat only logs "called on client") ---- */
static void (*died_original)(void *, void *, const MethodInfo *);
static void died_detour(void *zone, void *event, const MethodInfo *m) {
    wl3_phase_entry *e;
    void *mob, *result, *pcs, *car;
    int faction;
    bool with_ap = false, car_can_act;
    died_original(zone, event, m);
    if (!is_host() || !zone || !event || !wl3_feature_active(&combat_phase) || !(e = running_entry(zone))) return;
    mob = F(void *, event, DIED_MOB);
    result = F(void *, event, DIED_RESULT);
    if (!wl3_ui_alive(mob) || !is_a(mob, pc_class) || !result || !wl3_ui_alive(F(void *, result, RESULT_ATTACKER))) return;
    faction = faction_of(mob);
    pcs = F(void *, zone, ZONE_PCS);
    for (int i = 0; i < list_count(pcs) && !with_ap; ++i) {
        void *pc = list_item(pcs, i);
        with_ap = pc && faction_of(pc) == faction && standing(pc) && F(int, pc, MOB_AP) > 0;
    }
    car = F(void *, zone, ZONE_CAR);
    car_can_act = faction == 0 && wl3_ui_alive(car) && standing(car) && F(int, car, MOB_AP) >= 1;
    if (wl3_phase_death_ends(&e->phase, faction, with_ap, car_can_act)) member_end(e, zone, faction, WL3_PHASE_BY_DEATH, NULL, NULL, NULL);
}
static bool merge_joiner(void *mob, void *zone, const wl3_phase *view) {
    if (merged.zone != (uintptr_t)zone || merged.phase != view->id) return false;
    for (unsigned i = 0; i < merged.count; ++i)
        if (merged.mob[i] == (uintptr_t)mob) return true;
    return false;
}
static void (*merge_original)(void *, void *, void *, const MethodInfo *);
static void merge_detour(void *manager, void *old_zone, void *new_zone, const MethodInfo *m) {
    wl3_phase_entry *absorbed = NULL, *survivor = NULL;
    wl3_phase before;
    if (is_host() && wl3_feature_active(&combat_phase)) {
        absorbed = running_entry(old_zone);
        survivor = running_entry(new_zone);
    }
    if (absorbed) {
        for (int slot = 0; slot < WL3_PHASE_SLOTS; ++slot)
            if (absorbed->phase.members & ~absorbed->phase.ended & (1u << slot))
                member_end(absorbed, old_zone, wl3_phase_slot_faction(slot), WL3_PHASE_BY_MERGE, NULL, NULL, NULL);
        if (wl3_phase_running(&absorbed->phase)) end_phase(absorbed, old_zone, "merged into another fight");
    }
    if (!survivor) {
        merge_original(manager, old_zone, new_zone, m);
        return;
    }
    {
        void *mobs = F(void *, old_zone, ZONE_MOBS);
        before = survivor->phase;
        merged.zone = (uintptr_t)new_zone;
        merged.phase = survivor->phase.id;
        merged.count = 0;
        for (int i = 0; i < list_count(mobs) && merged.count < MERGE_JOINERS; ++i) merged.mob[merged.count++] = (uintptr_t)list_item(mobs, i);
        survivor->phase.merging = true;
        if (admit(&phase_rate, "phase"))
            wl3_log("combat_phase: phase %u: zone %p merges into this fight (zone=%p); its %u characters join as ended", survivor->phase.id,
                    old_zone, new_zone, merged.count);
        host_changed(survivor, new_zone, &before);
    }
    before = survivor->phase;
    __try {
        merge_original(manager, old_zone, new_zone, m);
    } __finally {
        survivor->phase.merging = false;
    }
    if (wl3_phase_running(&survivor->phase)) host_changed(survivor, new_zone, &before);
}
static void (*cleanup_original)(void *, bool, const MethodInfo *);
static void cleanup_detour(void *zone, bool from_merge, const MethodInfo *m) {
    wl3_phase_entry *e = zone && wl3_feature_active(&combat_phase) ? wl3_phase_book_find(&book, (uintptr_t)zone) : NULL;
    if (e) forget(e, zone);
    if (zone && queue_ops && wl3_feature_active(&combat_phase)) queue_ops->forget(zone);
    cleanup_original(zone, from_merge, m);
}

/* ---- predicates (every peer) ---- */
static int subject_for(wl3_phase_class klass, int given) { return wl3_phase_class_local_subject(klass) ? wl3_local_faction() : given; }
static bool answer(wl3_phase_class klass, const wl3_phase *view, int given, bool base) {
    wl3_phase_answer a = wl3_phase_answer_for(klass, view, subject_for(klass, given));
    return a == WL3_PHASE_ANSWER_BASE ? base : a == WL3_PHASE_ANSWER_TRUE;
}
static bool from_invoker(DWORD rva) {
    for (size_t i = 0; i < invoker_count; ++i)
        if (rva >= invokers[i].begin && rva < invokers[i].end) return true;
    return false;
}
static const wl3_phase_caller *caller(wl3_phase_target target, void *ret) {
    DWORD rva = wl3_rva_of(ret);
    const wl3_phase_caller *row;
    if (!rva || from_invoker(rva)) return NULL;
    row = wl3_phase_caller_returning(target, rva);
    if (!row) log_unknown(target, rva);
    /* A gated call reaches the predicate only through its gate's original path, once the gate has left it to the base
     * game. */
    return row && !row->gated ? row : NULL;
}
static bool (*local_original)(void *, const MethodInfo *);
static bool before_first_turn(void *zone, void *ret) {
    if (!zone || F(bool, zone, ZONE_FIRST_ROUND) || !wl3_feature_active(&combat_phase) || wl3_rva_of(ret) != SHOW_RANGE_RETURN) return false;
    if (early_ranges < EARLY_RANGE_LINES) {
        ++early_ranges;
        wl3_debug("combat_phase: no move range before the fight's first turn (zone=%p)", zone);
    }
    return true;
}
static bool local_detour(void *zone, const MethodInfo *m) {
    bool base = local_original(zone, m);
    const wl3_phase *view;
    const wl3_phase_caller *row;
    if (base && before_first_turn(zone, _ReturnAddress())) return false;
    view = view_of(zone);
    row = view ? caller(WL3_PHASE_TARGET_LOCAL, _ReturnAddress()) : NULL;
    return row ? answer(row->klass, view, wl3_local_faction(), base) : base;
}
static bool (*for_faction_original)(void *, int, const MethodInfo *);
static bool for_faction_detour(void *zone, int faction, const MethodInfo *m) {
    bool base = for_faction_original(zone, faction, m);
    const wl3_phase *view = view_of(zone);
    const wl3_phase_caller *row = view ? caller(WL3_PHASE_TARGET_FOR_FACTION, _ReturnAddress()) : NULL;
    return row ? answer(row->klass, view, faction, base) : base;
}
int wl3_combat_phase_remote(void *zone, void *ret) {
    const wl3_phase *view = view_of(zone);
    const wl3_phase_caller *row = view ? caller(WL3_PHASE_TARGET_REMOTE, ret) : NULL;
    wl3_phase_answer a = row ? wl3_phase_answer_for(row->klass, view, wl3_local_faction()) : WL3_PHASE_ANSWER_BASE;
    return a == WL3_PHASE_ANSWER_BASE ? -1 : a == WL3_PHASE_ANSWER_TRUE;
}
bool wl3_combat_phase_current_mob(void *zone, void *ret, void **mob) {
    const wl3_phase *view = view_of(zone);
    const wl3_phase_caller *row = view ? caller(WL3_PHASE_TARGET_CURRENT_MOB, ret) : NULL;
    int local = wl3_local_faction();
    wl3_phase_answer a = row ? wl3_phase_answer_for(row->klass, view, local) : WL3_PHASE_ANSWER_BASE;
    void *selected = a == WL3_PHASE_ANSWER_TRUE ? wl3_ui_selected_pc(local) : NULL;
    bool valid = selected && faction_of(selected) == local && F(void *, selected, MOB_ZONE) == zone && standing(selected);
    *mob = valid ? selected : NULL;
    return valid || a == WL3_PHASE_ANSWER_FALSE || (a == WL3_PHASE_ANSWER_TRUE && row->klass == WL3_PHASE_CLASS_ITEM_OWNER);
}
/* A tail jump leaves its caller's caller as the return address, so each jump site has its own hook with its row. */
static const wl3_phase_caller *caller_at(uint32_t rva) {
    for (size_t i = 0; i < wl3_phase_caller_count; ++i)
        if (wl3_phase_callers[i].rva == rva) return &wl3_phase_callers[i];
    return NULL;
}
#define JUMP_SITE(name, rva_value, type_args, call_args, subject)                                                         \
    enum { name##_site = rva_value };                                                                                     \
    static bool (*name##_original) type_args;                                                                            \
    static bool name##_detour type_args {                                                                                \
        bool base = name##_original call_args;                                                                           \
        const wl3_phase *view = view_of(zone);                                                                           \
        const wl3_phase_caller *row = view ? caller_at(name##_site) : NULL;                                              \
        return row ? answer(row->klass, view, subject, base) : base;                                                     \
    }
JUMP_SITE(jmp_stance, 0x90468A, (void *zone, const MethodInfo *m), (zone, m), wl3_local_faction())
JUMP_SITE(jmp_radial, 0x90474E, (void *zone, const MethodInfo *m), (zone, m), wl3_local_faction())
JUMP_SITE(jmp_tooltip, 0xC72056, (void *zone, const MethodInfo *m), (zone, m), wl3_local_faction())
JUMP_SITE(jmp_state, 0xC7B3D5, (void *zone, const MethodInfo *m), (zone, m), wl3_local_faction())
JUMP_SITE(jmp_tooltip_mobs, 0xC71F04, (void *zone, int faction, const MethodInfo *m), (zone, faction, m), faction)
JUMP_SITE(jmp_state_mobs, 0xC7B0B6, (void *zone, int faction, const MethodInfo *m), (zone, faction, m), faction)
JUMP_SITE(jmp_armor_mobs, 0xC9B3DA, (void *zone, int faction, const MethodInfo *m), (zone, faction, m), faction)

/* ---- gates (every peer): field reads, the book and continuations only ---- */
typedef enum { AT_NONE, AT_RAX, AT_RBX, AT_RCX, AT_RSI } frame_reg;
typedef enum { GATE_COMPARE, GATE_BOOL_CALL, GATE_MOB_CALL, GATE_FACTION_LOAD, GATE_PREVIEW_CALL } gate_kind;
typedef struct {
    DWORD site;
    gate_kind kind;
    frame_reg zone, faction, mob;
    DWORD next[2]; /* compare: [equal path, other path]; the others: [where the site's instruction ends] */
} gate_site;
enum { LUCK, TARGETING, GAMEPAD, JOINER, CIRCLE, EQUIP, FOLLOW, COVER, REDRAW, BANNER, UNSELECT_EXTRAS, UNSELECT_PATH, GATE_COUNT };
static const gate_site gate_sites[GATE_COUNT] = {
    {0x7ECD1A, GATE_COMPARE, AT_RCX, AT_RAX, AT_NONE, {0x7ECD22, 0x7ECD5E}},
    {0xBC52E4, GATE_COMPARE, AT_RCX, AT_RAX, AT_NONE, {0xBC52F0, 0xBC537B}},
    {0xA102B4, GATE_COMPARE, AT_RCX, AT_RAX, AT_NONE, {0xA102BC, 0xA102C4}},
    {0x831DE6, GATE_COMPARE, AT_RCX, AT_RAX, AT_RBX, {0x831DEE, 0x831DF5}},
    {0x7F0659, GATE_BOOL_CALL, AT_RCX, AT_NONE, AT_RBX, {0x7F065E, 0}},
    {0xD65A66, GATE_BOOL_CALL, AT_RCX, AT_NONE, AT_RSI, {0xD65A6B, 0}},
    {0xFF2E9F, GATE_BOOL_CALL, AT_RCX, AT_NONE, AT_RBX, {0xFF2EA4, 0}},
    {0x8109E4, GATE_MOB_CALL, AT_RCX, AT_NONE, AT_RBX, {0x8109E9, 0}},
    {0x10BA3DD, GATE_COMPARE, AT_RBX, AT_NONE, AT_NONE, {0x10BA3EF, 0x10BA498}},
    {0xF53842, GATE_FACTION_LOAD, AT_RAX, AT_NONE, AT_NONE, {0xF53848, 0}},
    {0x7FF74D, GATE_PREVIEW_CALL, AT_NONE, AT_NONE, AT_RSI, {0x7FF752, 0}},
    {0x7FF802, GATE_PREVIEW_CALL, AT_NONE, AT_NONE, AT_RSI, {0x7FF807, 0}}};
__declspec(align(4096)) static unsigned char gates[4096];
static void *gate_original[GATE_COUNT];
static uintptr_t continuation(DWORD rva) { return (uintptr_t)wl3_rva(rva); }
static uintptr_t frame_value(const wl3_combat_frame *r, frame_reg reg) {
    switch (reg) {
    case AT_RAX: return r->rax;
    case AT_RBX: return r->rbx;
    case AT_RCX: return r->rcx;
    case AT_RSI: return r->rsi;
    case AT_NONE: break;
    }
    return 0;
}
static uintptr_t gate_dispatch(wl3_combat_frame *r, unsigned int id) {
    const gate_site *g;
    const wl3_phase *view;
    const wl3_phase_caller *row;
    void *zone, *mob;
    int subject;
    wl3_phase_answer a;
    if (id >= GATE_COUNT) return 0;
    g = &gate_sites[id];
    if (g->kind == GATE_PREVIEW_CALL) {
        mob = (void *)frame_value(r, g->mob);
        return mob && wl3_phase_keeps_own_preview(view_of(F(void *, mob, MOB_ZONE)), wl3_local_faction(), faction_of(mob))
                   ? continuation(g->next[0])
                   : (uintptr_t)gate_original[id];
    }
    zone = (void *)frame_value(r, g->zone);
    if (!(view = view_of(zone)) || !(row = caller_at(g->site))) return (uintptr_t)gate_original[id];
    if (g->kind == GATE_FACTION_LOAD) {
        int load = wl3_phase_load_faction(row->klass, view, wl3_local_faction());
        if (load < 0) return (uintptr_t)gate_original[id];
        r->rdx = (uint32_t)load;
        return continuation(g->next[0]);
    }
    mob = (void *)frame_value(r, g->mob);
    if (wl3_phase_class_local_subject(row->klass)) subject = wl3_local_faction();
    else if (g->faction != AT_NONE) subject = (int)frame_value(r, g->faction);
    else if (mob) subject = faction_of(mob);
    else return (uintptr_t)gate_original[id];
    a = wl3_phase_answer_with(row->klass, view, subject, row->klass == WL3_PHASE_CLASS_JOINER && mob && merge_joiner(mob, zone, view));
    if (a == WL3_PHASE_ANSWER_BASE) return (uintptr_t)gate_original[id];
    switch (g->kind) {
    case GATE_COMPARE: return continuation(g->next[a == WL3_PHASE_ANSWER_TRUE ? 0 : 1]);
    case GATE_BOOL_CALL: r->rax = a == WL3_PHASE_ANSWER_TRUE; break;
    case GATE_MOB_CALL: r->rax = a == WL3_PHASE_ANSWER_TRUE ? (uintptr_t)mob : 0; break;
    case GATE_FACTION_LOAD:
    case GATE_PREVIEW_CALL: break;
    }
    return continuation(g->next[0]);
}

/* ---- the message (guests) and the RPC seam (every peer) ---- */
static void receive_phase(void *connection, const unsigned char *wire, size_t length) {
    uint32_t net_id;
    wl3_phase view, before;
    wl3_phase_entry *e;
    void *zone;
    if (!wl3_feature_active(&combat_phase_3p) || !wl3_feature_active(&combat_phase) || wl3_netmsg_sender_faction(connection) != 0 || is_host())
        return;
    if (!wl3_phase_decode(wire, length, &net_id, &view)) {
        if (admit(&wire_rate, "message")) wl3_log("combat_phase: a malformed phase message (%zu bytes) was dropped", length);
        return;
    }
    if (!(zone = zone_for_net_id(net_id))) {
        if (admit(&wire_rate, "message")) wl3_log("combat_phase: a phase message for fight net id %u, not found here, was dropped", net_id);
        return;
    }
    e = wl3_phase_book_take(&book, (uintptr_t)zone);
    e->net_id = net_id;
    before = e->phase;
    e->phase = view;
    if (view.id != before.id && wl3_phase_running(&view) && admit(&phase_rate, "phase"))
        wl3_log("combat_phase: phase %u is known here zone=%p round=%d leader=%d members=%u ended=%u", view.id, zone, view.round, view.leader,
                view.members, view.ended);
    view_changed(e, zone, &before, -1);
}
void wl3_combat_phase_rpc_ran(void *zone, int leader) {
    wl3_phase_entry *e;
    wl3_phase before;
    if (!zone || !wl3_feature_active(&combat_phase)) return;
    if (switch_observer && !is_host()) switch_observer(zone);
    if (leader < 0) return;
    e = wl3_phase_book_take(&book, (uintptr_t)zone);
    before = e->phase;
    view_changed(e, zone, &before, leader);
}

/* ---- sites ---- */
/* VA 0x1810BEC07, SwitchToNextGroup_Server's last instruction: jmp CallRpcSelectNextGroup (rcx zone, edx currentFaction,
 * r8b first turn); then the throw path. combat_turnstart's epilogue check ends at 0x1810BEC06. */
static const unsigned char turn_start_expected[] = {0xe9, 0x34, 0x24, 0xff, 0xff, 0xe8, 0x5f, 0x26, 0x23, 0xff, 0xcc, 0xe8, 0x59, 0x24, 0x23, 0xff};
/* CombatZone.IsLocalPlayersTurn: push rbx; sub rsp,20h; cmp byte [rip+...],0; mov rbx,rcx; ... */
static const unsigned char local_expected[] = {0x40, 0x53, 0x48, 0x83, 0xec, 0x20, 0x80, 0x3d, 0x48, 0xc0, 0xb2, 0x02, 0x00, 0x48, 0x8b, 0xd9, 0x75, 0x12, 0x8b, 0x0d, 0xcc, 0xe5, 0x36, 0x02};
/* CombatZone.IsTurnForFaction: cmp [rcx+0B4h],edx; sete al; ret; int3 x6 */
static const unsigned char for_faction_expected[] = {0x39, 0x91, 0xb4, 0x00, 0x00, 0x00, 0x0f, 0x94, 0xc0, 0xc3, 0xcc, 0xcc, 0xcc, 0xcc, 0xcc, 0xcc};
/* CombatZone.OnMobDied: mov [rsp+18h],rbx; push rdi; sub rsp,40h; cmp byte [rip+...],0; mov rbx,rdx; mov rdi,rcx; jne */
static const unsigned char died_expected[] = {0x48, 0x89, 0x5c, 0x24, 0x18, 0x57, 0x48, 0x83, 0xec, 0x40, 0x80, 0x3d, 0x99, 0xb3, 0xb2, 0x02, 0x00, 0x48, 0x8b, 0xda, 0x48, 0x8b, 0xf9, 0x75};
/* CombatManager.MergeCombats: push rsi; push r15; sub rsp,58h; cmp byte [rip+...],0; mov r15,r8; mov rsi,rdx; jne */
static const unsigned char merge_expected[] = {0x40, 0x56, 0x41, 0x57, 0x48, 0x83, 0xec, 0x58, 0x80, 0x3d, 0xd8, 0x14, 0xb4, 0x02, 0x00, 0x4d, 0x8b, 0xf8, 0x48, 0x8b, 0xf2, 0x75, 0x12, 0x8b};
/* CombatZone.CleanupReferences(bool): mov [rsp+10h],dl; mov [rsp+8],rcx; push rbp; push rsi; push rdi; push r12-r15;
 * sub rsp,80h; lea rbp,[rsp+20h]; mov qword [rbp+30h],-2; mov [rbp+0B0h],rbx; movzx esi,dl; mov rbx,rcx;
 * mov [rbp+28h],rcx (the prologue alone matches another function) */
static const unsigned char cleanup_expected[] = {0x88, 0x54, 0x24, 0x10, 0x48, 0x89, 0x4c, 0x24, 0x08, 0x55, 0x56, 0x57, 0x41, 0x54, 0x41,
                                                 0x55, 0x41, 0x56, 0x41, 0x57, 0x48, 0x81, 0xec, 0x80, 0x00, 0x00, 0x00, 0x48, 0x8d, 0x6c,
                                                 0x24, 0x20, 0x48, 0xc7, 0x45, 0x30, 0xfe, 0xff, 0xff, 0xff, 0x48, 0x89, 0x9d, 0xb0, 0x00,
                                                 0x00, 0x00, 0x0f, 0xb6, 0xf2, 0x48, 0x8b, 0xd9, 0x48, 0x89, 0x4d, 0x28};
/* The tail jumps into IsLocalPlayersTurn and IsTurnForFaction, each followed by another path's epilogue or padding. */
static const unsigned char jmp_stance_expected[] = {0xe9, 0xb1, 0x3f, 0x7b, 0x00, 0x48, 0x8b, 0x5c, 0x24, 0x30, 0x32, 0xc0, 0x48, 0x83, 0xc4, 0x20};
static const unsigned char jmp_radial_expected[] = {0xe9, 0xed, 0x3e, 0x7b, 0x00, 0xe8, 0x18, 0xcb, 0x9e, 0xff, 0xcc, 0xcc, 0xcc, 0xcc, 0xcc, 0xcc};
static const unsigned char jmp_tooltip_expected[] = {0xe9, 0xe5, 0x65, 0x44, 0x00, 0x48, 0x8b, 0x7c, 0x24, 0x30, 0x32, 0xc0, 0x48, 0x83, 0xc4, 0x20};
static const unsigned char jmp_state_expected[] = {0xe9, 0x66, 0xd2, 0x43, 0x00, 0x32, 0xc0, 0x48, 0x8b, 0x5c, 0x24, 0x30, 0x48, 0x83, 0xc4, 0x20};
static const unsigned char jmp_tooltip_mobs_expected[] = {0xe9, 0xc7, 0x6c, 0x44, 0x00, 0x48, 0x8b, 0x5c, 0x24, 0x30, 0x32, 0xc0, 0x48, 0x83, 0xc4, 0x20};
static const unsigned char jmp_state_mobs_expected[] = {0xe9, 0x15, 0xdb, 0x43, 0x00, 0x48, 0x8b, 0x5c, 0x24, 0x30, 0x32, 0xc0, 0x48, 0x83, 0xc4, 0x20};
static const unsigned char jmp_armor_mobs_expected[] = {0xe9, 0xf1, 0xd7, 0x41, 0x00, 0x32, 0xc0, 0x48, 0x83, 0xc4, 0x20, 0x5b, 0xc3, 0xe8, 0x84, 0x5e};
/* The gated calls: call IsRemotePlayersTurn (selection circle, equip check, the camera's follow of another player's
 * selection) and call GetCurrentMob (the destroyed cover's adjustment); the compares cmp [rcx+0B4h],eax and the branch
 * after them; RedrawPlayerMoveGrid's mov ecx,[rbx+0B4h], then cmp [rax+110h],ecx (the local faction) and jne; and
 * CheckText's mov edx,[rax+0B4h], then mov rcx,rsi and call PopulateData. */
static const unsigned char circle_expected[] = {0xe8, 0x12, 0x81, 0x8c, 0x00, 0x0f, 0xb6, 0xc0, 0x85, 0xc0, 0x74, 0x6f, 0x48, 0x8b, 0x05, 0xe4};
static const unsigned char equip_expected[] = {0xe8, 0x05, 0x2d, 0x35, 0x00, 0xeb, 0x10, 0x48, 0x85, 0xc9, 0x0f, 0x84, 0x47, 0x01, 0x00, 0x00};
static const unsigned char follow_expected[] = {0xe8, 0xcc, 0x58, 0x0c, 0x00, 0x84, 0xc0, 0x0f, 0x84, 0xaf, 0x00, 0x00, 0x00, 0x48, 0x8b, 0x0d};
static const unsigned char cover_expected[] = {0xe8, 0x37, 0x3e, 0x8a, 0x00, 0x48, 0x8b, 0x0d, 0xd8, 0xac, 0x47, 0x03, 0x48, 0x8b, 0xf8, 0xf6};
static const unsigned char luck_expected[] = {0x39, 0x81, 0xb4, 0x00, 0x00, 0x00, 0x75, 0x3c, 0x48, 0x8b, 0x83, 0xb0, 0x00, 0x00, 0x00, 0x40};
static const unsigned char targeting_expected[] = {0x39, 0x81, 0xb4, 0x00, 0x00, 0x00, 0x0f, 0x85, 0x8b, 0x00, 0x00, 0x00, 0x48, 0x8b, 0x0d, 0x71};
static const unsigned char gamepad_expected[] = {0x39, 0x81, 0xb4, 0x00, 0x00, 0x00, 0x75, 0x08, 0xb0, 0x01, 0x48, 0x83, 0xc4, 0x20, 0x5b, 0xc3};
static const unsigned char joiner_expected[] = {0x39, 0x81, 0xb4, 0x00, 0x00, 0x00, 0x75, 0x07, 0xb8, 0x01, 0x00, 0x00, 0x00, 0xeb, 0x02, 0x33};
static const unsigned char redraw_expected[] = {0x8b, 0x8b, 0xb4, 0x00, 0x00, 0x00, 0x39, 0x88, 0x10, 0x01, 0x00, 0x00, 0x0f, 0x85, 0xa9, 0x00, 0x00, 0x00};
static const unsigned char banner_expected[] = {0x8b, 0x90, 0xb4, 0x00, 0x00, 0x00, 0x48, 0x8b, 0xce, 0xe8, 0x30, 0x02, 0x00, 0x00};
/* Pc.Unselect (rsi the character): call CursorManager.HideAttackExtras, then xor edx,edx; mov rcx,rsi; call
 * Mob.get_isInCombat; and call CombatPathManager.ClearPath, then mov rax,[rsi]; xor edx,edx; mov rcx,rsi; mov r8,[rax+...]. */
static const unsigned char unselect_extras_expected[] = {0xe8, 0x3e, 0xdc, 0x12, 0x00, 0x33, 0xd2, 0x48, 0x8b, 0xce, 0xe8, 0xd4, 0x77, 0x03, 0x00, 0x84};
static const unsigned char unselect_path_expected[] = {0xe8, 0x39, 0xa0, 0x8a, 0x00, 0x48, 0x8b, 0x06, 0x33, 0xd2, 0x48, 0x8b, 0xce, 0x4c, 0x8b, 0x80};
static const wl3_fixup rel32_first[] = {{1, 5, WL3_REL32}};
#define GATE(i) (gates + (i) * WL3_COMBAT_GATE_BYTES)
static const wl3_hook phase_hooks[] = {
    {{"combat_phase.turn_start_jmp", 0x10BEC07, turn_start_expected, NULL, sizeof(turn_start_expected), rel32_first, WL3_COUNT(rel32_first)}, 5, (void *)start_detour, &start_original},
    {{"combat_phase.local", 0x10B8640, local_expected, NULL, sizeof(local_expected), NULL, 0}, 6, (void *)local_detour, &local_original},
    {{"combat_phase.for_faction", 0x10B8BD0, for_faction_expected, NULL, sizeof(for_faction_expected), NULL, 0}, 6, (void *)for_faction_detour, &for_faction_original},
    {{"combat_phase.died", 0x10B92F0, died_expected, NULL, sizeof(died_expected), NULL, 0}, 5, (void *)died_detour, &died_original},
    {{"combat_phase.merge", 0x10A3130, merge_expected, NULL, sizeof(merge_expected), NULL, 0}, 8, (void *)merge_detour, &merge_original},
    {{"combat_phase.cleanup", 0x10B1F90, cleanup_expected, NULL, sizeof(cleanup_expected), NULL, 0}, 9, (void *)cleanup_detour, &cleanup_original},
    {{"combat_phase.jmp_stance", jmp_stance_site, jmp_stance_expected, NULL, sizeof(jmp_stance_expected), rel32_first, WL3_COUNT(rel32_first)}, 5, (void *)jmp_stance_detour, &jmp_stance_original},
    {{"combat_phase.jmp_radial", jmp_radial_site, jmp_radial_expected, NULL, sizeof(jmp_radial_expected), rel32_first, WL3_COUNT(rel32_first)}, 5, (void *)jmp_radial_detour, &jmp_radial_original},
    {{"combat_phase.jmp_tooltip", jmp_tooltip_site, jmp_tooltip_expected, NULL, sizeof(jmp_tooltip_expected), rel32_first, WL3_COUNT(rel32_first)}, 5, (void *)jmp_tooltip_detour, &jmp_tooltip_original},
    {{"combat_phase.jmp_state", jmp_state_site, jmp_state_expected, NULL, sizeof(jmp_state_expected), rel32_first, WL3_COUNT(rel32_first)}, 5, (void *)jmp_state_detour, &jmp_state_original},
    {{"combat_phase.jmp_tooltip_mobs", jmp_tooltip_mobs_site, jmp_tooltip_mobs_expected, NULL, sizeof(jmp_tooltip_mobs_expected), rel32_first, WL3_COUNT(rel32_first)}, 5, (void *)jmp_tooltip_mobs_detour, &jmp_tooltip_mobs_original},
    {{"combat_phase.jmp_state_mobs", jmp_state_mobs_site, jmp_state_mobs_expected, NULL, sizeof(jmp_state_mobs_expected), rel32_first, WL3_COUNT(rel32_first)}, 5, (void *)jmp_state_mobs_detour, &jmp_state_mobs_original},
    {{"combat_phase.jmp_armor_mobs", jmp_armor_mobs_site, jmp_armor_mobs_expected, NULL, sizeof(jmp_armor_mobs_expected), rel32_first, WL3_COUNT(rel32_first)}, 5, (void *)jmp_armor_mobs_detour, &jmp_armor_mobs_original},
    {{"combat_phase.LUCK", 0x7ECD1A, luck_expected, NULL, sizeof(luck_expected), NULL, 0}, 6, GATE(LUCK), &gate_original[LUCK]},
    {{"combat_phase.TARGETING", 0xBC52E4, targeting_expected, NULL, sizeof(targeting_expected), NULL, 0}, 6, GATE(TARGETING), &gate_original[TARGETING]},
    {{"combat_phase.GAMEPAD", 0xA102B4, gamepad_expected, NULL, sizeof(gamepad_expected), NULL, 0}, 6, GATE(GAMEPAD), &gate_original[GAMEPAD]},
    {{"combat_phase.JOINER", 0x831DE6, joiner_expected, NULL, sizeof(joiner_expected), NULL, 0}, 6, GATE(JOINER), &gate_original[JOINER]},
    {{"combat_phase.CIRCLE", 0x7F0659, circle_expected, NULL, sizeof(circle_expected), rel32_first, WL3_COUNT(rel32_first)}, 5, GATE(CIRCLE), &gate_original[CIRCLE]},
    {{"combat_phase.EQUIP", 0xD65A66, equip_expected, NULL, sizeof(equip_expected), rel32_first, WL3_COUNT(rel32_first)}, 5, GATE(EQUIP), &gate_original[EQUIP]},
    {{"combat_phase.FOLLOW", 0xFF2E9F, follow_expected, NULL, sizeof(follow_expected), rel32_first, WL3_COUNT(rel32_first)}, 5, GATE(FOLLOW), &gate_original[FOLLOW]},
    {{"combat_phase.COVER", 0x8109E4, cover_expected, NULL, sizeof(cover_expected), rel32_first, WL3_COUNT(rel32_first)}, 5, GATE(COVER), &gate_original[COVER]},
    {{"combat_phase.REDRAW", 0x10BA3DD, redraw_expected, NULL, sizeof(redraw_expected), NULL, 0}, 6, GATE(REDRAW), &gate_original[REDRAW]},
    {{"combat_phase.BANNER", 0xF53842, banner_expected, NULL, sizeof(banner_expected), NULL, 0}, 6, GATE(BANNER), &gate_original[BANNER]},
    {{"combat_phase.UNSELECT_EXTRAS", 0x7FF74D, unselect_extras_expected, NULL, sizeof(unselect_extras_expected), rel32_first, WL3_COUNT(rel32_first)}, 5, GATE(UNSELECT_EXTRAS), &gate_original[UNSELECT_EXTRAS]},
    {{"combat_phase.UNSELECT_PATH", 0x7FF802, unselect_path_expected, NULL, sizeof(unselect_path_expected), rel32_first, WL3_COUNT(rel32_first)}, 5, GATE(UNSELECT_PATH), &gate_original[UNSELECT_PATH]}
};
static const wl3_offset_check phase_offsets[] = {
    {"", "CombatZone", "inCombat", ZONE_IN_COMBAT}, {"", "CombatZone", "firstRoundStarted", ZONE_FIRST_ROUND},
    {"", "CombatZone", "<mobs>k__BackingField", ZONE_MOBS},
    {"", "CombatZone", "<npcs>k__BackingField", ZONE_NPCS}, {"", "CombatZone", "<pcs>k__BackingField", ZONE_PCS},
    {"", "CombatZone", "<car>k__BackingField", ZONE_CAR}, {"", "CombatZone", "downedPcs", ZONE_DOWNED},
    {"", "CombatZone", "incapacitatedPcs", ZONE_INCAPACITATED}, {"", "CombatZone", "factionsInCombat", ZONE_ORDER},
    {"", "CombatZone", "currentFaction", ZONE_CURRENT}, {"", "CombatZone", "currentNpc", ZONE_CURRENT_NPC},
    {"", "CombatZone", "activeNpcGroup", ZONE_GROUP}, {"", "CombatZone", "playerRequestedEndTurn", ZONE_REQUESTED},
    {"", "CombatZone", "round", ZONE_ROUND}, {"", "CombatZone", "rogueCnpcs", ZONE_ROGUES}, {"", "CombatZone", "combatZoneAI", ZONE_AI},
    {"", "Mob", "combatZone", MOB_ZONE}, {"", "Mob", "<mobState>k__BackingField", MOB_STATE}, {"", "Pc", "<TurnsUnconscious>k__BackingField", PC_TURNS_UNCONSCIOUS},
    {"", "Mob", "actionPoints", MOB_AP}, {"", "Mob", "faction", MOB_FACTION}, {"", "Game", "pcs", GAME_PCS},
    {"", "EventInfo_MobDied", "<Mob>k__BackingField", DIED_MOB}, {"", "EventInfo_MobDied", "<AttackResult>k__BackingField", DIED_RESULT},
    {"", "AttackResult", "attacker", RESULT_ATTACKER},
    {"", "CombatZone.<RunCombat_Server>d__146", "<>1__state", LOOP_STATE}, {"", "CombatZone.<RunCombat_Server>d__146", "<>4__this", LOOP_ZONE},
    {"UnityEngine.Networking", "NetworkIdentity", "m_NetId", IDENTITY_NET_ID},
    {"", "Mob", "perks", WL3_PHASE_HUD_MOB_PERKS}, {"InXile.Character", "MobPerks", "learnedPerks", WL3_PHASE_HUD_LEARNED_PERKS},
    {"", "EventInfo_CombatTurnStarted", "currentFactionId", WL3_PHASE_HUD_EVENT_FACTION},
    {"", "Drama", "subscriptions", WL3_PHASE_HUD_DRAMA_SUBSCRIPTIONS}, {"", "EventSubscriptions", "amSubscribed", WL3_PHASE_HUD_SUBSCRIBED}
};
static bool list_layout(Il2CppClass *klass, const char *name) {
    FieldInfo *(*field)(Il2CppClass *, const char *) = (FieldInfo *(*)(Il2CppClass *, const char *))wl3_il2cpp_export("il2cpp_class_get_field_from_name");
    const void *(*type)(FieldInfo *) = (const void *(*)(FieldInfo *))wl3_il2cpp_export("il2cpp_field_get_type");
    Il2CppClass *(*from)(const void *) = (Il2CppClass *(*)(const void *))wl3_il2cpp_export("il2cpp_class_from_type");
    Il2CppClass *(*element)(Il2CppClass *) = (Il2CppClass *(*)(Il2CppClass *))wl3_il2cpp_export("il2cpp_class_get_element_class");
    FieldInfo *f = klass && field && type && from ? field(klass, name) : NULL;
    Il2CppClass *list = f ? from(type(f)) : NULL;
    /* activeNpcGroup is an array of lists */
    if (list && !strcmp(name, "activeNpcGroup")) list = element ? element(list) : NULL;
    return list && wl3_field_offset(list, "_items") == 0x10 && wl3_field_offset(list, "_size") == 0x18 && wl3_field_offset(list, "_version") == 0x1c;
}
typedef PRUNTIME_FUNCTION(NTAPI *function_lookup)(DWORD64, PDWORD64, PUNWIND_HISTORY_TABLE);
static bool note_function(const void *code, function_lookup lookup);
static void note_invoker(const MethodInfo *method, function_lookup lookup) {
    void *invoker = NULL;
    if (!method) return;
    memcpy(&invoker, (const unsigned char *)method + sizeof(void *), sizeof(invoker)); /* MethodInfo.invoker_method */
    note_function(invoker, lookup);
}
/* il2cpp_runtime_invoke's export: mov rax,[rcx+18h]; mov r10,rdx; lea rdx,[rdx-10h]; test byte [rax+12Eh],2;
 * cmove rdx,r10; jmp Runtime::Invoke. */
static const unsigned char runtime_invoke_expected[] = {0x48, 0x8b, 0x41, 0x18, 0x4c, 0x8b, 0xd2, 0x48, 0x8d, 0x52, 0xf0, 0xf6,
                                                        0x80, 0x2e, 0x01, 0x00, 0x00, 0x02, 0x49, 0x0f, 0x44, 0xd2, 0xe9};
static const unsigned char *runtime_invoke_body(const unsigned char *export_code) {
    int32_t rel;
    if (!export_code || memcmp(export_code, runtime_invoke_expected, sizeof(runtime_invoke_expected))) return NULL;
    memcpy(&rel, export_code + sizeof(runtime_invoke_expected), sizeof(rel));
    return export_code + sizeof(runtime_invoke_expected) + sizeof(rel) + rel;
}
/* True when code's function is in invokers (just added or already there). */
static bool note_function(const void *code, function_lookup lookup) {
    DWORD64 base = 0;
    PRUNTIME_FUNCTION f = code ? lookup((DWORD64)(uintptr_t)code, &base, NULL) : NULL;
    DWORD begin;
    if (!f || !(begin = wl3_rva_of((void *)(uintptr_t)(base + f->BeginAddress)))) return false;
    for (size_t i = 0; i < invoker_count; ++i)
        if (invokers[i].begin == begin) return true;
    if (invoker_count >= WL3_COUNT(invokers)) return false;
    invokers[invoker_count].begin = begin;
    invokers[invoker_count].end = begin + (f->EndAddress - f->BeginAddress);
    ++invoker_count;
    return true;
}
static void note_invokers(const MethodInfo *const *predicates, size_t count, const unsigned char *export_code, function_lookup lookup) {
    for (size_t i = 0; i < count; ++i) note_invoker(predicates[i], lookup);
    predicate_invokers = invoker_count;
    if (!predicate_invokers) wl3_log("combat_phase: the predicates' invokers weren't found; the mod's own predicate calls during a phase log as unclassified");
    /* GetCurrentMob's invoker tail-jumps into the method, so a call through il2cpp_runtime_invoke returns into
     * Runtime::Invoke itself (after its call through MethodInfo.invoker_method, VA 0x1802B9CA6). The game reaches the
     * predicates only by direct calls: no string literal names them and none is a Unity message. */
    runtime_invoke_found = note_function(runtime_invoke_body(export_code), lookup);
    if (!runtime_invoke_found)
        wl3_log("combat_phase: Runtime::Invoke wasn't found through il2cpp_runtime_invoke's jump; the mod's GetCurrentMob reads during a phase log as unclassified");
}
static int phase_post(void) {
    static const char *const lists[] = {"<mobs>k__BackingField", "<npcs>k__BackingField", "<pcs>k__BackingField", "downedPcs",
                                        "incapacitatedPcs", "factionsInCombat", "rogueCnpcs", "activeNpcGroup"};
    Il2CppClass *zone = wl3_class("", "CombatZone"), *game = wl3_class("", "Game"), *go = wl3_class("UnityEngine", "GameObject");
    const void *(*class_type)(Il2CppClass *) = (const void *(*)(Il2CppClass *))wl3_il2cpp_export("il2cpp_class_get_type");
    Il2CppObject *(*type_object)(const void *) = (Il2CppObject *(*)(const void *))wl3_il2cpp_export("il2cpp_type_get_object");
    const MethodInfo *(*next)(Il2CppClass *, void **) = (const MethodInfo *(*)(Il2CppClass *, void **))wl3_il2cpp_export("il2cpp_class_get_methods");
    const MethodInfo *it_m;
    void *it = NULL;
    for (size_t i = 0; i < WL3_COUNT(lists); ++i)
        if (!list_layout(zone, lists[i])) {
            wl3_log("combat_phase post_init FAIL: CombatZone.%s layout", lists[i]);
            return 0;
        }
    if (!list_layout(game, "pcs") || !list_layout(wl3_class("InXile.Character", "MobPerks"), "learnedPerks")) {
        wl3_log("combat_phase post_init FAIL: Game.pcs or MobPerks.learnedPerks layout");
        return 0;
    }
    class_of = (Il2CppClass * (*)(Il2CppObject *)) wl3_il2cpp_export("il2cpp_object_get_class");
    assignable = (bool (*)(Il2CppClass *, Il2CppClass *))wl3_il2cpp_export("il2cpp_class_is_assignable_from");
    pc_class = wl3_class("", "Pc");
    rogue_m = wl3_ui_method_rva(wl3_class("", "Cnpc"), "CheckIfGoRogue_Server", 0x101CCD0);
    tick_m = wl3_ui_method_rva(pc_class, "TickDownedPcs_Server", 0x7FE850);
    remove_m = wl3_ui_method_rva(zone, "CallRpcRemoveFactionFromCombat", 0x10B0AC0);
    delayed_send_m = wl3_ui_method_rva(zone, "CallRpcProcessDelayedAbilitiesToAI", 0x10B0710);
    delayed_has_m = wl3_ui_method_rva(wl3_class("", "AIBehaviour_CombatZone"), "HasDelayedAbilitiesForFaction", 0x11652B0);
    rank_m = wl3_ui_method_rva(wl3_class("", "Npc"), "GetCurrentNpcRank", 0x94BB60);
    identity_m = wl3_method(wl3_class("UnityEngine.Networking", "NetworkBehaviour"), "get_netIdentity", 0);
    find_local_m = wl3_method(wl3_class("UnityEngine.Networking", "ClientScene"), "FindLocalObject", 1);
    if (go && next)
        while ((it_m = next(go, &it)) != NULL)
            if (wl3_method_pointer(it_m) == wl3_rva(0x2299b90)) component_m = it_m;
    zone_type = class_type && type_object && zone ? wl3_gc_handle(type_object(class_type(zone)), 0) : 0;
    if (!class_of || !assignable || !pc_class || !rogue_m || !tick_m || !remove_m || !delayed_send_m || !delayed_has_m || !rank_m ||
        !identity_m || !find_local_m || !component_m || !zone_type) {
        wl3_log("combat_phase post_init FAIL: method binding (rogue=%p tick=%p remove=%p delayed=%p/%p rank=%p identity=%p find=%p component=%p)",
                (void *)rogue_m, (void *)tick_m, (void *)remove_m, (void *)delayed_send_m, (void *)delayed_has_m, (void *)rank_m,
                (void *)identity_m, (void *)find_local_m, (void *)component_m);
        return 0;
    }
    {
        const MethodInfo *predicates[4];
        predicates[0] = wl3_method(zone, "IsLocalPlayersTurn", 0);
        predicates[1] = wl3_method(zone, "IsRemotePlayersTurn", 0);
        predicates[2] = wl3_method(zone, "IsTurnForFaction", 1);
        predicates[3] = wl3_method(zone, "GetCurrentMob", 0);
        note_invokers(predicates, WL3_COUNT(predicates), (const unsigned char *)wl3_il2cpp_export("il2cpp_runtime_invoke"), RtlLookupFunctionEntry);
    }
    if (!wl3_phase_hud_init()) return 0;
    /* The gate sites already jump into this page: install precedes post_init, and no fight can run in between. */
    if (!wl3_combat_gates_make(gates, sizeof(gates), GATE_COUNT, gate_dispatch)) {
        wl3_log("combat_phase post_init FAIL: gate page");
        return 0;
    }
    wl3_log("combat_phase ready: %zu caller sites classified, %zu invokers of the mod's own predicate calls, Runtime::Invoke %s; a phase runs when the host's \"Shared player turns\" option is on at a player turn's start",
            wl3_phase_caller_count, predicate_invokers, runtime_invoke_found ? "found" : "not found");
    return 1;
}
static const char *const phase_deps[] = {"combat_turnflow", "combat_deathturn", "combat_hud", "ui_api"};
static wl3_feature combat_phase = {"combat_phase", 0, NULL, 0, phase_hooks, WL3_COUNT(phase_hooks), phase_offsets, WL3_COUNT(phase_offsets), phase_post, phase_deps, WL3_COUNT(phase_deps), 0, 0};
WL3_REGISTER(combat_phase);

static int transport_post(void) {
    if (!wl3_netmsg_register(WL3_PHASE_MESSAGE, receive_phase, WL3_NETMSG_HOST_TO_CLIENT)) return 0;
    wl3_mo_provide(WL3_MO_SHARED_TURNS, &combat_phase_3p);
    wl3_log("combat_phase_3p ready: the host's phase reaches the guests as message 0x%X; the \"Shared player turns\" option is available",
            WL3_PHASE_MESSAGE);
    return 1;
}
static const char *const transport_deps[] = {"combat_phase", "netmsg_core", "ui_waiting", "combat_queue_3p", "combat_move_sync_3p"};
static wl3_feature combat_phase_3p = {"combat_phase_3p", WL3_REQUIRES_3P, NULL, 0, NULL, 0, NULL, 0, transport_post, transport_deps, WL3_COUNT(transport_deps), 0, 0};
WL3_REGISTER(combat_phase_3p);
