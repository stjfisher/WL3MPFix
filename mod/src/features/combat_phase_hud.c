/* combat_phase's HUD on each peer. The base game makes a turn's start visible only for the faction RpcSelectNextGroup
 * names: it selects that player's first character, its turn-start event shows "YOUR TURN" there, and the event's
 * handlers run for that faction. For the other members this file does the same when their part starts: the selection
 * through InputManager.SelectFirstValidPc, the banner through combat_hud (a repaint, or after the allies the banner's own
 * turn start), the host's Kodiak through combat_car's hand-over, and the handlers that act for the event's faction (the
 * Concentration perk, turn barks, and the scripts in faction_scripts) by calling them with a copy of the event for the
 * member's faction. The event itself isn't published again: every subscriber would react. Members that have ended get
 * combat_waiting_label's label (ui_waiting's combat context), and the HUD elements that cache "is it my turn" are
 * refreshed whenever the phase changes. */
#include "../core/il2cpp.h"
#include "../game/players.h"
#include "ui_api.h"
#include "combat_phase_hud.h"
#include <string.h>

#define F(t,p,o) (*(t *)((unsigned char *)(p)+(o)))
#define ZONE_PCS 0x60u
#define MOB_STATE 0x10Cu
#define MOB_FACTION 0x164u
#define FACTION_SCRIPTS 5

void wl3_combat_hud_show_turn(void *zone, int faction, bool replay, void *event);
int wl3_combat_waiting_label(int show);
void wl3_combat_car_hand_over(void *zone, int turn);

/* The Handle_CombatTurnStarted subscribers that act for the event's faction when it is a player's: the tower's bark at
 * the nearest character's player, the host-turn counters of d2101 and the respawn controller, and e3001's and e5001's
 * steps for factions 0 and 1. The others don't read a player faction from the event, or read currentFaction. e3001's and
 * e5001's steps start a radio announcement (PerformAnnouncements, 1.5 s later), which the base game spaces a turn apart,
 * so a phase runs them for one faction below 2: the leader's event, or else the first member's copy. */
static const struct { const char *klass; DWORD rva; bool announces; } faction_scripts[FACTION_SCRIPTS] = {
    {"Drama_b4001_TowerBossFight", 0x1466810, false}, {"Drama_d2101_OnLoad", 0x16A01A0, false},
    {"Drama_Combat_RespawnController", 0x13AD750, false}, {"Drama_e3001_OnLoad", 0x1189BB0, true}, {"Drama_e5001_OnLoad", 0x1365A70, true}};
static Il2CppClass *script_class[FACTION_SCRIPTS];
static const MethodInfo *script_m[FACTION_SCRIPTS];
static const MethodInfo *select_m, *create_m, *concentration_m, *bark_m, *pc_turn_m, *end_turn_m, *hide_m, *animator_m, *states_m, *find_all_m;
static Il2CppClass *input_class, *concentration_class, *end_turn_class, *hide_class, *animator_class;
static const void *(*class_type)(Il2CppClass *);
static void *(*type_object)(const void *);
static Il2CppClass *(*class_of)(Il2CppObject *);
static void *waiting_zone;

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

static void select_first(void *zone) {
    bool yes = true, no = false;
    void *input = wl3_ui_singleton("", "InputManager"), *args[6];
    if (!input) return;
    args[0] = &yes;
    args[1] = &no;
    args[2] = &no;
    args[3] = &no;
    args[4] = &no;
    args[5] = zone;
    wl3_ui_invoke_checked(select_m, input, args, NULL);
}
static void *event_for(void *zone, int faction, bool first) {
    void *event = NULL, *args[2];
    args[0] = zone;
    args[1] = &first;
    if (!wl3_ui_invoke_checked(create_m, NULL, args, &event) || !event) return NULL;
    F(int, event, WL3_PHASE_HUD_EVENT_FACTION) = faction;
    return event;
}
static void *find_all(Il2CppClass *klass) {
    void *args[1], *all = NULL;
    args[0] = klass ? type_object(class_type(klass)) : NULL;
    if (!args[0] || !wl3_ui_invoke_checked(find_all_m, NULL, args, &all)) return NULL;
    return all;
}
static void subscribed_scripts(void *event, bool announce) {
    void *args[1];
    args[0] = event;
    for (int s = 0; s < FACTION_SCRIPTS; ++s) {
        void *all = script_m[s] && (announce || !faction_scripts[s].announces) ? find_all(script_class[s]) : NULL;
        size_t n = all ? F(size_t, all, 0x18) : 0;
        for (size_t i = 0; i < n && i < 16; ++i) {
            void *script = F(void *, all, 0x20 + i * 8), *subscriptions = script ? F(void *, script, WL3_PHASE_HUD_DRAMA_SUBSCRIPTIONS) : NULL;
            if (subscriptions && F(bool, subscriptions, WL3_PHASE_HUD_SUBSCRIBED)) wl3_ui_invoke_checked(script_m[s], script, args, NULL);
        }
    }
}
static void turn_events(void *zone, int faction, bool first, bool announce) {
    void *event = event_for(zone, faction, first), *args[1], *pcs = F(void *, zone, ZONE_PCS);
    if (!event) return;
    args[0] = event;
    for (int i = 0; i < list_count(pcs); ++i) {
        void *pc = list_item(pcs, i), *perks, *learned, *barks;
        if (!pc || F(int, pc, MOB_FACTION) != faction || F(unsigned char, pc, MOB_STATE) != 0) continue;
        perks = F(void *, pc, WL3_PHASE_HUD_MOB_PERKS);
        learned = perks ? F(void *, perks, WL3_PHASE_HUD_LEARNED_PERKS) : NULL;
        for (int k = 0; k < list_count(learned); ++k) {
            void *perk = list_item(learned, k);
            if (perk && class_of((Il2CppObject *)perk) == concentration_class) wl3_ui_invoke_checked(concentration_m, perk, args, NULL);
        }
        barks = wl3_ui_component(wl3_ui_call(pc, "get_gameObject", 0, NULL), "InXile.WL3.ReactionBarks", "ReactionBarkController");
        if (barks) wl3_ui_invoke_checked(bark_m, barks, args, NULL);
    }
    subscribed_scripts(event, announce);
}
/* Pc.OnCombatTurnStarted plays a character's prepared-AP rollover when IsLocalPlayersTurn. Each member's characters got
 * the leader's event before their part started (a guest gets the RPC before the phase, and nobody acts in the ally
 * stage), so it runs again for them now; a character it already ran for has its flag cleared. */
static void rollover(void *zone, int local, bool first) {
    void *event = event_for(zone, local, first), *args[1], *pcs = F(void *, zone, ZONE_PCS);
    if (!event) return;
    args[0] = event;
    for (int i = 0; i < list_count(pcs); ++i) {
        void *pc = list_item(pcs, i);
        if (pc && F(int, pc, MOB_FACTION) == local) wl3_ui_invoke_checked(pc_turn_m, pc, args, NULL);
    }
}
static void each_object(Il2CppClass *klass, const MethodInfo *method, bool event_arg) {
    void *args[1], *all = find_all(klass);
    size_t n = all ? F(size_t, all, 0x18) : 0;
    args[0] = NULL;
    for (size_t i = 0; i < n && i < 16; ++i) {
        void *object = F(void *, all, 0x20 + i * 8);
        if (object) wl3_ui_invoke_checked(method, object, event_arg ? args : NULL, NULL);
    }
}
/* Each of these reads the turn predicates and none reads its event argument. */
static void refresh(void) {
    void *states = wl3_ui_singleton("", "MobUIStateControllerManager"), *args[1];
    each_object(end_turn_class, end_turn_m, true);
    each_object(hide_class, hide_m, true);
    each_object(animator_class, animator_m, false);
    args[0] = NULL;
    if (states) wl3_ui_invoke_checked(states_m, states, args, NULL);
}
static void waiting(void *zone, const wl3_phase *view, int local) {
    unsigned mask = wl3_phase_waiting(view, local);
    if (!mask && waiting_zone && waiting_zone != zone) return;
    wl3_ui_set_waiting(WL3_UI_WAIT_COMBAT, mask);
    wl3_combat_waiting_label(mask != 0);
    waiting_zone = mask ? zone : NULL;
}
/* A member's copy of the event says the round's first turn in round 1 only. The leader's says so in round 2 too when the
 * leader is ahead of startingFaction (SwitchToNextGroup_Server), which a member's base turn wouldn't. */
void wl3_phase_hud_apply(void *zone, const wl3_phase *view, const wl3_phase_peer_events *events, int local) {
    bool first = view->round == 1, announce = view->leader >= 2;
    if (!zone) return;
    for (int slot = 0; slot < WL3_PHASE_SLOTS; ++slot) {
        int faction = wl3_phase_slot_faction(slot);
        if (!(events->turn_events & (1u << slot))) continue;
        turn_events(zone, faction, first, announce);
        if (faction < 2) announce = false;
    }
    if (events->own_start) {
        select_first(zone);
        if (local == 0) wl3_combat_car_hand_over(zone, local);
    }
    if (events->show_turn) wl3_combat_hud_show_turn(zone, local, view->allies_first, view->allies_first ? event_for(zone, local, first) : NULL);
    if (events->part_starts) rollover(zone, local, first);
    if (events->refresh || events->part_starts || events->part_ends) refresh();
    waiting(zone, view, local);
}
void wl3_phase_hud_forget(void *zone) {
    if (!zone || zone != waiting_zone) return;
    wl3_ui_set_waiting(WL3_UI_WAIT_COMBAT, 0);
    wl3_combat_waiting_label(0);
    waiting_zone = NULL;
}

int wl3_phase_hud_init(void) {
    int scripts = 0;
    class_type = (const void *(*)(Il2CppClass *))wl3_il2cpp_export("il2cpp_class_get_type");
    type_object = (void *(*)(const void *))wl3_il2cpp_export("il2cpp_type_get_object");
    class_of = (Il2CppClass * (*)(Il2CppObject *)) wl3_il2cpp_export("il2cpp_object_get_class");
    input_class = wl3_class("", "InputManager");
    concentration_class = wl3_class("InXile.Character", "PerkInstance_Concentration");
    end_turn_class = wl3_class("InXile.UI.WL3", "EndTurnButtonContainerElement");
    hide_class = wl3_class("InXile.UI.WL3", "HideDuringEnemyTurn");
    animator_class = wl3_class("InXile.UI.WL3", "EndTurnButtonAnimatorController");
    select_m = wl3_ui_method_rva(input_class, "SelectFirstValidPc", 0xBD5390);
    create_m = wl3_ui_method_rva(wl3_class("", "EventInfo_CombatTurnStarted"), "Create", 0xD598C0);
    concentration_m = wl3_ui_method_rva(concentration_class, "OnCombatTurnStarted", 0xB68AF0);
    bark_m = wl3_ui_method_rva(wl3_class("InXile.WL3.ReactionBarks", "ReactionBarkController"), "OnCombatTurnStarted", 0xAF2C70);
    pc_turn_m = wl3_ui_method_rva(wl3_class("", "Pc"), "OnCombatTurnStarted", 0x7F51D0);
    end_turn_m = wl3_ui_method_rva(end_turn_class, "OnMobEndedCombatTurn", 0xB7FE20);
    hide_m = wl3_ui_method_rva(hide_class, "OnCombatTurnStarted", 0x90B190);
    animator_m = wl3_ui_method_rva(animator_class, "CheckAnimationState", 0xB7D550);
    states_m = wl3_ui_method_rva(wl3_class("", "MobUIStateControllerManager"), "OnCombatTurnStarted", 0x103D5C0);
    find_all_m = wl3_method(wl3_class("UnityEngine", "Object"), "FindObjectsOfType", 1);
    if (!class_type || !type_object || !class_of || !select_m || !create_m || !concentration_m || !bark_m || !pc_turn_m || !end_turn_m ||
        !hide_m || !animator_m || !states_m || !find_all_m) {
        wl3_log("combat_phase post_init FAIL: HUD methods (select=%p create=%p perk=%p barks=%p pc=%p end=%p hide=%p animator=%p states=%p find=%p)",
                (void *)select_m, (void *)create_m, (void *)concentration_m, (void *)bark_m, (void *)pc_turn_m, (void *)end_turn_m,
                (void *)hide_m, (void *)animator_m, (void *)states_m, (void *)find_all_m);
        return 0;
    }
    for (int s = 0; s < FACTION_SCRIPTS; ++s) {
        script_class[s] = wl3_class("", faction_scripts[s].klass);
        script_m[s] = script_class[s] ? wl3_ui_method_rva(script_class[s], "Handle_CombatTurnStarted", faction_scripts[s].rva) : NULL;
        if (script_m[s]) ++scripts;
        else wl3_log("combat_phase: %s.Handle_CombatTurnStarted not found; members other than the leader don't get its turn start",
                     faction_scripts[s].klass);
    }
    wl3_debug("combat_phase: %d of %d faction-keyed turn-start scripts bound", scripts, FACTION_SCRIPTS);
    return 1;
}
