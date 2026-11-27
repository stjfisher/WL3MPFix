/* combat_phase_hud.c on fake HUD objects: a member's turn-start handlers, its selection, banner and Kodiak hand-over, the
 * prepared-AP rollover, the refresh and the waiting label. Never runs game code. */
#include "../src/features/combat_phase_hud.c"
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>

static const char *scenario;
static int checks;
/* Through a pointer, so a check the compiler can prove false doesn't make the rest of the test unreachable code. */
static void (*volatile stop)(int) = exit;
#define CHECK(expr) do { ++checks; if (!(expr)) { printf("FAIL combat_phase_hud %s: %s (line %d)\n", scenario, #expr, __LINE__); stop(1); } } while (0)

enum { HOST = 0, GUEST_A = 1, GUEST_B = 232 };
#define MISSING_SCRIPT 1
enum { E3001 = 3, E5001 = 4 };

/* ---- classes, methods and exports ---- */
static const char *const class_names[] = {"InputManager", "PerkInstance_Concentration", "EndTurnButtonContainerElement", "HideDuringEnemyTurn",
                                          "EndTurnButtonAnimatorController", "Pc", "EventInfo_CombatTurnStarted", "ReactionBarkController",
                                          "MobUIStateControllerManager", "Object", "Drama_b4001_TowerBossFight", "Drama_d2101_OnLoad",
                                          "Drama_Combat_RespawnController", "Drama_e3001_OnLoad", "Drama_e5001_OnLoad", "PerkInstance_Other"};
#define CLASS_COUNT (sizeof(class_names) / sizeof(class_names[0]))
static unsigned char class_objects[CLASS_COUNT][8];
static Il2CppClass *klass(const char *name) {
    for (size_t i = 0; i < CLASS_COUNT; ++i)
        if (!strcmp(name, class_names[i])) return (Il2CppClass *)class_objects[i];
    return NULL;
}
static int logs;
void wl3_log(const char *fmt, ...) { (void)fmt; ++logs; }
void wl3_debug(const char *fmt, ...) { (void)fmt; }
Il2CppClass *wl3_class(const char *ns, const char *name) {
    (void)ns;
    if (!strcmp(name, faction_scripts[MISSING_SCRIPT].klass)) return NULL;
    return klass(name);
}
const MethodInfo *wl3_ui_method_rva(Il2CppClass *k, const char *name, DWORD rva) { (void)name; return k ? (const MethodInfo *)(uintptr_t)rva : NULL; }
#define FIND_ALL ((const MethodInfo *)(uintptr_t)0xF1D)
const MethodInfo *wl3_method(Il2CppClass *k, const char *name, int argc) { (void)k; (void)name; (void)argc; return FIND_ALL; }
static const void *type_of(Il2CppClass *k) { return k; }
static void *object_of(const void *type) { return (void *)type; }
static Il2CppClass *class_of_object(Il2CppObject *o) { return F(Il2CppClass *, o, 0); }
FARPROC wl3_il2cpp_export(const char *name) {
    if (!strcmp(name, "il2cpp_class_get_type")) return (FARPROC)type_of;
    if (!strcmp(name, "il2cpp_type_get_object")) return (FARPROC)object_of;
    if (!strcmp(name, "il2cpp_object_get_class")) return (FARPROC)class_of_object;
    return NULL;
}

/* ---- one fight's HUD ---- */
typedef struct { unsigned char head[0x10]; void *items; int size, version; } fake_list;
typedef struct { unsigned char head[0x18]; size_t length; void *element[8]; } fake_array;
typedef struct { unsigned char object[0x200]; unsigned char perks[0x40]; fake_list learned; fake_array learned_items; unsigned char barks[0x10]; } fake_pc;
static struct {
    unsigned char zone[0x100], other_zone[0x100], input[0x10], states[0x10], perk[2][0x10], events[16][0x40], subs[2][0x20];
    unsigned char script[FACTION_SCRIPTS][3][0x40], end_turn[0x10], hide[0x10], animator[0x10];
    fake_pc pc[3];
    fake_list pcs;
    fake_array pcs_items, script_arrays[FACTION_SCRIPTS], end_turn_array, hide_array, animator_array;
    int next_event;
} h;
static void build(void) {
    static const int pc_factions[3] = {GUEST_A, GUEST_A, GUEST_B};
    memset(&h, 0, sizeof(h));
    F(void *, h.zone, ZONE_PCS) = &h.pcs;
    h.pcs.items = &h.pcs_items;
    h.pcs_items.length = 8;
    for (int i = 0; i < 3; ++i) {
        fake_pc *pc = &h.pc[i];
        F(int, pc->object, MOB_FACTION) = pc_factions[i];
        F(void *, pc->object, WL3_PHASE_HUD_MOB_PERKS) = pc->perks;
        F(void *, pc->perks, WL3_PHASE_HUD_LEARNED_PERKS) = &pc->learned;
        pc->learned.items = &pc->learned_items;
        pc->learned_items.length = 8;
        h.pcs_items.element[h.pcs.size++] = pc->object;
    }
    F(unsigned char, h.pc[1].object, MOB_STATE) = 1;
    F(Il2CppClass *, h.perk[0], 0) = klass("PerkInstance_Concentration");
    F(Il2CppClass *, h.perk[1], 0) = klass("PerkInstance_Other");
    for (int i = 0; i < 3; ++i) {
        h.pc[i].learned_items.element[0] = h.perk[0];
        h.pc[i].learned_items.element[1] = h.perk[1];
        h.pc[i].learned.size = 2;
    }
    F(bool, h.subs[0], WL3_PHASE_HUD_SUBSCRIBED) = true;
    for (int s = 0; s < FACTION_SCRIPTS; ++s) {
        F(void *, h.script[s][0], WL3_PHASE_HUD_DRAMA_SUBSCRIPTIONS) = h.subs[0];
        F(void *, h.script[s][1], WL3_PHASE_HUD_DRAMA_SUBSCRIPTIONS) = h.subs[1];
        for (int i = 0; i < 3; ++i) h.script_arrays[s].element[i] = h.script[s][i];
        h.script_arrays[s].length = 3;
    }
    h.end_turn_array.element[0] = h.end_turn;
    h.end_turn_array.length = 1;
    h.hide_array.element[0] = h.hide;
    h.hide_array.length = 1;
    h.animator_array.element[0] = h.animator;
    h.animator_array.length = 1;
}

/* ---- the calls it makes ---- */
typedef struct { const MethodInfo *m; void *object, *arg; int event_faction, event_first; } call;
static call calls[128];
static bool event_first[16];
static int ncalls, shown_turn = -1, shown_calls, hand_overs, hand_over_turn = -1, label_shows, label_hides, waiting_sets;
static bool shown_replay, label_on;
static void *shown_event;
static unsigned waiting_mask = 0xFF;
static void *shown_zone, *hand_over_zone;
static bool is_event(void *p) { return p >= (void *)h.events && p < (void *)(h.events + 16); }
int wl3_ui_invoke_checked(const MethodInfo *m, void *o, void **args, void **out) {
    if (out) *out = NULL;
    if (m == FIND_ALL) {
        Il2CppClass *k = (Il2CppClass *)args[0];
        for (int s = 0; s < FACTION_SCRIPTS; ++s)
            if (k == klass(faction_scripts[s].klass)) *out = &h.script_arrays[s];
        if (k == klass("EndTurnButtonContainerElement")) *out = &h.end_turn_array;
        if (k == klass("HideDuringEnemyTurn")) *out = &h.hide_array;
        if (k == klass("EndTurnButtonAnimatorController")) *out = &h.animator_array;
        return 1;
    }
    if (m == create_m) {
        int i = h.next_event++ % 16;
        void *event = h.events[i];
        F(int, event, WL3_PHASE_HUD_EVENT_FACTION) = HOST;
        event_first[i] = *(bool *)args[1];
        *out = event;
        return 1;
    }
    if (ncalls < 128) {
        call *c = &calls[ncalls++];
        c->m = m;
        c->object = o;
        c->arg = args ? args[0] : NULL;
        c->event_faction = c->arg && is_event(c->arg) ? F(int, c->arg, WL3_PHASE_HUD_EVENT_FACTION) : -1;
        c->event_first = c->arg && is_event(c->arg) ? event_first[((unsigned char *)c->arg - h.events[0]) / sizeof(h.events[0])] : -1;
        if (m == select_m) c->arg = args[5];
    }
    return 1;
}
static int count_calls(const MethodInfo *m, void *object, int faction) {
    int n = 0;
    for (int i = 0; i < ncalls; ++i)
        if (calls[i].m == m && (!object || calls[i].object == object) && (faction < 0 || calls[i].event_faction == faction)) ++n;
    return n;
}
void *wl3_ui_singleton(const char *ns, const char *type) {
    (void)ns;
    if (!strcmp(type, "InputManager")) return h.input;
    if (!strcmp(type, "MobUIStateControllerManager")) return h.states;
    return NULL;
}
void *wl3_ui_call(void *o, const char *name, int argc, void **args) { (void)name; (void)argc; (void)args; return o; }
void *wl3_ui_component(void *go, const char *ns, const char *type) {
    (void)ns; (void)type;
    for (int i = 0; i < 3; ++i)
        if (go == h.pc[i].object) return h.pc[i].barks;
    return NULL;
}
void wl3_ui_set_waiting(int context, unsigned mask) {
    if (context == WL3_UI_WAIT_COMBAT) {
        waiting_mask = mask;
        ++waiting_sets;
    }
}
void wl3_combat_hud_show_turn(void *zone, int faction, bool replay, void *event) {
    shown_zone = zone;
    shown_turn = faction;
    shown_replay = replay;
    shown_event = event;
    ++shown_calls;
}
int wl3_combat_waiting_label(int show) {
    if (show) ++label_shows;
    else ++label_hides;
    label_on = show != 0;
    return 1;
}
void wl3_combat_car_hand_over(void *zone, int turn) { hand_over_zone = zone; hand_over_turn = turn; ++hand_overs; }
static void reset(const char *name) {
    scenario = name;
    ncalls = shown_calls = hand_overs = label_shows = label_hides = waiting_sets = 0;
    shown_turn = hand_over_turn = -1;
    shown_replay = false;
    shown_event = NULL;
    shown_zone = hand_over_zone = NULL;
}
static wl3_phase_peer_events no_events(void) {
    wl3_phase_peer_events e;
    memset(&e, 0, sizeof(e));
    return e;
}

/* ---- scenarios ---- */
static void init(void) {
    reset("init: every HUD method binds, and a missing script is logged and skipped");
    logs = 0;
    CHECK(wl3_phase_hud_init() == 1);
    CHECK(logs == 1 && !script_m[MISSING_SCRIPT]);
    for (int s = 0; s < FACTION_SCRIPTS; ++s)
        if (s != MISSING_SCRIPT) CHECK(script_m[s] == (const MethodInfo *)(uintptr_t)faction_scripts[s].rva);
}
static void turn_events_for_a_member(void) {
    wl3_phase view = wl3_phase_begin(3, 2, GUEST_B, 7u, 0u, false);
    wl3_phase_peer_events e = no_events();
    reset("turn events: the member's standing characters' Concentration perks and barks, and the subscribed scripts, for its faction");
    e.turn_events = wl3_phase_bit(GUEST_A);
    wl3_phase_hud_apply(h.zone, &view, &e, HOST);
    CHECK(count_calls(concentration_m, h.perk[0], GUEST_A) == 1 && count_calls(concentration_m, NULL, -1) == 1);
    CHECK(count_calls(concentration_m, h.perk[1], -1) == 0);
    CHECK(count_calls(bark_m, h.pc[0].barks, GUEST_A) == 1 && count_calls(bark_m, NULL, -1) == 1);
    for (int s = 0; s < FACTION_SCRIPTS; ++s) {
        if (s == MISSING_SCRIPT) continue;
        CHECK(count_calls(script_m[s], h.script[s][0], GUEST_A) == 1);
        CHECK(count_calls(script_m[s], h.script[s][1], -1) == 0 && count_calls(script_m[s], h.script[s][2], -1) == 0);
    }
    CHECK(shown_calls == 0 && hand_overs == 0 && count_calls(select_m, NULL, -1) == 0 && count_calls(pc_turn_m, NULL, -1) == 0);
    reset("turn events: two standing characters and two subscribed instances, one call per instance");
    F(unsigned char, h.pc[1].object, MOB_STATE) = 0;
    for (int s = 0; s < FACTION_SCRIPTS; ++s) F(void *, h.script[s][2], WL3_PHASE_HUD_DRAMA_SUBSCRIPTIONS) = h.subs[0];
    wl3_phase_hud_apply(h.zone, &view, &e, HOST);
    CHECK(count_calls(concentration_m, NULL, GUEST_A) == 2 && count_calls(bark_m, NULL, GUEST_A) == 2);
    for (int s = 0; s < FACTION_SCRIPTS; ++s) {
        if (s == MISSING_SCRIPT) continue;
        CHECK(count_calls(script_m[s], h.script[s][0], GUEST_A) == 1 && count_calls(script_m[s], h.script[s][2], GUEST_A) == 1);
        CHECK(count_calls(script_m[s], NULL, -1) == 2);
    }
    F(unsigned char, h.pc[1].object, MOB_STATE) = 1;
    for (int s = 0; s < FACTION_SCRIPTS; ++s) F(void *, h.script[s][2], WL3_PHASE_HUD_DRAMA_SUBSCRIPTIONS) = NULL;
    puts("PASS combat_phase_hud turn events: a member's turn-start events call the Concentration perk and the barks of each of its standing characters, and Handle_CombatTurnStarted once on each subscribed instance of each faction-keyed script, with a copy of the event for the member's faction; nothing else");
}
/* e3001's and e5001's steps announce for factions 0 and 1; the leader's own event runs them when it is one of those. */
static int announcements(int faction) { return count_calls(script_m[E3001], NULL, faction) + count_calls(script_m[E5001], NULL, faction); }
static void one_announcement(void) {
    wl3_phase view = wl3_phase_begin(7, 2, HOST, 7u, 0u, false);
    wl3_phase_peer_events e = no_events();
    reset("announcements: the host leading, the leader's event announced, so the members get none");
    e.turn_events = wl3_phase_bit(GUEST_A) | wl3_phase_bit(GUEST_B);
    wl3_phase_hud_apply(h.zone, &view, &e, GUEST_B);
    CHECK(announcements(-1) == 0 && count_calls(script_m[0], NULL, GUEST_A) == 1 && count_calls(script_m[0], NULL, GUEST_B) == 1);
    reset("announcements: guest A leading, the same");
    view.leader = GUEST_A;
    e.turn_events = wl3_phase_bit(HOST) | wl3_phase_bit(GUEST_B);
    wl3_phase_hud_apply(h.zone, &view, &e, GUEST_B);
    CHECK(announcements(-1) == 0 && count_calls(script_m[2], NULL, HOST) == 1);
    reset("announcements: guest B leading, the first member below faction 2 announces");
    view.leader = GUEST_B;
    e.turn_events = wl3_phase_bit(HOST) | wl3_phase_bit(GUEST_A);
    wl3_phase_hud_apply(h.zone, &view, &e, HOST);
    CHECK(count_calls(script_m[E3001], NULL, HOST) == 1 && count_calls(script_m[E5001], NULL, HOST) == 1 && announcements(GUEST_A) == 0);
    CHECK(count_calls(script_m[0], NULL, HOST) == 1 && count_calls(script_m[0], NULL, GUEST_A) == 1);
    reset("announcements: guest B leading, guest A the only member starting");
    e.turn_events = wl3_phase_bit(GUEST_A);
    wl3_phase_hud_apply(h.zone, &view, &e, HOST);
    CHECK(announcements(GUEST_A) == 2 && announcements(-1) == 2);
    puts("PASS combat_phase_hud announcements: e3001's and e5001's turn-start steps run once per phase: from the leader's own event when it is faction 0 or 1, else for the first member below faction 2; the other scripts run for every member");
}
static void first_turn(void) {
    wl3_phase view = wl3_phase_begin(8, 2, GUEST_A, 7u, 0u, false);
    wl3_phase_peer_events e = no_events();
    reset("first turn: a member's copy of the event says round 1 only");
    e.turn_events = wl3_phase_bit(HOST);
    e.part_starts = true;
    wl3_phase_hud_apply(h.zone, &view, &e, GUEST_A);
    CHECK(ncalls > 0);
    for (int i = 0; i < ncalls; ++i) CHECK(calls[i].event_first != 1);
    CHECK(count_calls(script_m[2], NULL, HOST) == 1 && count_calls(pc_turn_m, NULL, GUEST_A) == 2);
    reset("first turn: round 1");
    view.round = 1;
    wl3_phase_hud_apply(h.zone, &view, &e, GUEST_A);
    for (int i = 0; i < ncalls; ++i) CHECK(calls[i].event_first != 0);
    CHECK(count_calls(script_m[2], NULL, HOST) == 1 && count_calls(pc_turn_m, NULL, GUEST_A) == 2);
    puts("PASS combat_phase_hud first turn: the members' copies of the turn-start event, and the rollover's, are the round's first turn exactly in round 1");
}
static void own_start(void) {
    wl3_phase view = wl3_phase_begin(4, 2, HOST, 7u, 0u, false);
    wl3_phase_peer_events e = no_events();
    reset("own start, a guest: its first character selected, its turn shown, the rollover for its characters, the HUD refreshed");
    e.part_starts = e.own_start = e.show_turn = true;
    wl3_phase_hud_apply(h.zone, &view, &e, GUEST_A);
    CHECK(count_calls(select_m, h.input, -1) == 1 && calls[0].arg == h.zone);
    CHECK(shown_calls == 1 && shown_zone == h.zone && shown_turn == GUEST_A && hand_overs == 0 && !shown_replay && !shown_event);
    CHECK(count_calls(pc_turn_m, h.pc[0].object, GUEST_A) == 1 && count_calls(pc_turn_m, h.pc[1].object, GUEST_A) == 1);
    CHECK(count_calls(pc_turn_m, h.pc[2].object, -1) == 0);
    CHECK(count_calls(end_turn_m, h.end_turn, -1) == 1 && count_calls(hide_m, h.hide, -1) == 1 && count_calls(animator_m, h.animator, -1) == 1);
    CHECK(count_calls(states_m, h.states, -1) == 1);
    reset("own start, the host: the Kodiak hand-over too");
    wl3_phase_hud_apply(h.zone, &view, &e, HOST);
    CHECK(hand_overs == 1 && hand_over_zone == h.zone && hand_over_turn == HOST);
    reset("the leader after the allies: its turn start plays, with the event, and the rollover runs, nothing selected or handed over");
    e.own_start = false;
    view.leader = GUEST_A;
    view.allies_first = true;
    wl3_phase_hud_apply(h.zone, &view, &e, GUEST_A);
    CHECK(shown_calls == 1 && shown_turn == GUEST_A && shown_replay && shown_event != NULL && hand_overs == 0 && count_calls(select_m, NULL, -1) == 0);
    CHECK(count_calls(pc_turn_m, NULL, GUEST_A) == 2);
    reset("a view change with no part start: refreshed only");
    e = no_events();
    e.refresh = true;
    wl3_phase_hud_apply(h.zone, &view, &e, HOST);
    CHECK(shown_calls == 0 && count_calls(pc_turn_m, NULL, -1) == 0 && count_calls(end_turn_m, NULL, -1) == 1);
    puts("PASS combat_phase_hud own start: a member's own start selects its first character and shows its turn, the host's also hands over its Kodiak; the leader's start after the allies shows its turn and runs the rollover; every part start runs the prepared-AP rollover for the local player's characters and refreshes the HUD, and a view change refreshes it");
}
static void waiting_label(void) {
    wl3_phase view = wl3_phase_begin(5, 2, HOST, 7u, wl3_phase_bit(GUEST_B), false), other = wl3_phase_begin(6, 2, HOST, 3u, 0u, false), off;
    wl3_phase_peer_events e = no_events();
    memset(&off, 0, sizeof(off));
    reset("waiting label: a member that has ended sees who still acts on the waiting label");
    wl3_phase_hud_apply(h.zone, &view, &e, GUEST_B);
    CHECK(waiting_mask == (wl3_phase_bit(HOST) | wl3_phase_bit(GUEST_A)) && label_shows == 1 && label_on);
    reset("waiting label: shown again at every change while the member waits, so a show that failed is tried again");
    wl3_phase_hud_apply(h.zone, &view, &e, GUEST_B);
    CHECK(label_shows == 1 && label_hides == 0 && label_on);
    reset("waiting label: another fight's view leaves it alone");
    wl3_phase_hud_apply(h.other_zone, &other, &e, GUEST_B);
    wl3_phase_hud_apply(h.other_zone, &off, &e, GUEST_B);
    CHECK(waiting_sets == 0 && waiting_mask == (wl3_phase_bit(HOST) | wl3_phase_bit(GUEST_A)) && label_shows == 0 && label_hides == 0);
    reset("waiting label: cleared when its fight's phase ends, whatever is selected");
    wl3_phase_hud_apply(h.zone, &off, &e, GUEST_B);
    CHECK(waiting_sets == 1 && waiting_mask == 0 && label_hides == 1 && !label_on);
    reset("waiting label: cleared when its fight is cleaned up, not another's");
    wl3_phase_hud_apply(h.zone, &view, &e, GUEST_B);
    wl3_phase_hud_forget(h.other_zone);
    CHECK(waiting_mask != 0 && label_on);
    wl3_phase_hud_forget(h.zone);
    CHECK(waiting_mask == 0 && !label_on);
    reset("waiting label: back to acting clears it");
    wl3_phase_hud_apply(h.zone, &view, &e, GUEST_B);
    CHECK(label_shows == 1 && label_on);
    view.ended = 0;
    wl3_phase_hud_apply(h.zone, &view, &e, GUEST_B);
    CHECK(waiting_mask == 0 && label_hides == 1 && !label_on);
    reset("waiting label: waiting again shows it again");
    view.ended = wl3_phase_bit(GUEST_B) | wl3_phase_bit(HOST);
    wl3_phase_hud_apply(h.zone, &view, &e, GUEST_B);
    CHECK(label_shows == 1 && label_on && waiting_mask == wl3_phase_bit(GUEST_A));
    puts("PASS combat_phase_hud waiting label: a member that has ended gets the members still acting on combat_waiting_label's label, asked again at every change; another fight's view leaves the label alone; it is cleared when its own fight's phase ends or the member acts again (the fight is decided by the view, not the selection), and when that fight is cleaned up");
}

int main(void) {
    build();
    init();
    turn_events_for_a_member();
    one_announcement();
    first_turn();
    own_start();
    waiting_label();
    printf("PASS combat_phase_hud (%d checks)\n", checks);
    return 0;
}
