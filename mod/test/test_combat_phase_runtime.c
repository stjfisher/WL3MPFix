/* combat_phase's real detours, gates and queries on synthetic CombatZone/Mob/List objects laid out at the checked
 * offsets, with the game's originals replaced by recording stand-ins. Never runs game code. */
#include "../src/features/combat_phase.c"
#include "../src/features/combat_queue_logic.h"
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const char *scenario;
static int checks;
/* Through a pointer, so a check the compiler can prove false doesn't make the rest of the test unreachable code. */
static void (*volatile stop)(int) = exit;
#define CHECK(expr) do { ++checks; if (!(expr)) { printf("FAIL combat_phase_runtime %s: %s (line %d)\n", scenario, #expr, __LINE__); stop(1); } } while (0)

#define METHOD ((const MethodInfo *)(uintptr_t)0x91)
#define ENEMY 4
#define CODE_BASE ((uintptr_t)0x7f0000000000ull)
#define THROWN 0xE0434352u
static int option = 0, three_player_rules = 1, local = 0, sends, starts[3], car_starts, start_rounds, hud_calls, selected_faction = -1;
static int stores, forgotten_calls;
static bool guests_present[2] = {true, true};
static unsigned char last_wire[WL3_PHASE_WIRE_SIZE];
static DWORD caller_rva;
static char last_line[1024], log_text[65536];
static size_t log_used;
static void *selected, *gone, *forgotten;

static int features_active = 1;
int wl3_feature_active(const wl3_feature *f) { (void)f; return features_active; }
void wl3_log(const char *fmt, ...) {
    va_list a;
    va_start(a, fmt);
    vsnprintf(last_line, sizeof(last_line), fmt, a);
    va_end(a);
    if (log_used + strlen(last_line) + 2 < sizeof(log_text)) log_used += (size_t)snprintf(log_text + log_used, sizeof(log_text) - log_used, "%s\n", last_line);
}
static bool logged(const char *text) { return strstr(log_text, text) != NULL; }
static int lines_with(const char *text) {
    int n = 0;
    for (const char *p = strstr(log_text, text); p; p = strstr(p + 1, text)) ++n;
    return n;
}
void wl3_debug(const char *fmt, ...) { (void)fmt; }
void *wl3_rva(DWORD rva) { return (void *)(CODE_BASE + rva); }
/* Addresses in a fake GameAssembly image map to their RVA; every other one (a detour's return address) to caller_rva. */
#define IMAGE_BASE ((uintptr_t)0x5a0000000000ull)
DWORD wl3_rva_of(const void *address) {
    uintptr_t a = (uintptr_t)address;
    return a >= IMAGE_BASE && a < IMAGE_BASE + 0x4000000u ? (DWORD)(a - IMAGE_BASE) : caller_rva;
}
Il2CppClass *wl3_class(const char *ns, const char *name) { (void)ns; (void)name; return NULL; }
const MethodInfo *wl3_method(Il2CppClass *c, const char *name, int n) { (void)c; (void)name; (void)n; return NULL; }
void *wl3_method_pointer(const MethodInfo *m) { (void)m; return NULL; }
FARPROC wl3_il2cpp_export(const char *name) { (void)name; return NULL; }
ptrdiff_t wl3_field_offset(Il2CppClass *c, const char *name) { (void)c; (void)name; return -1; }
uint32_t wl3_gc_handle(Il2CppObject *o, int pinned) { (void)o; (void)pinned; return 0; }
Il2CppObject *wl3_gc_target(uint32_t h) { (void)h; return NULL; }
int wl3_store_reference(Il2CppObject *owner, void **slot, void *value) { (void)owner; *slot = value; ++stores; return 1; }
bool wl3_is_player_faction(int f) { return f == 0 || f == 1 || f == 232; }
bool wl3_is_guest_faction(int f) { return f == 1 || f == 232; }
bool wl3_player_present(int f) { return f == 0 || (f == 1 && guests_present[0]) || (f == 232 && guests_present[1]); }
int wl3_local_faction(void) { return local; }
int wl3_mo_value(int o) { return o == WL3_MO_SHARED_TURNS && option; }
int wl3_mo_available(int o) { (void)o; return 1; }
void wl3_mo_provide(int o, const wl3_feature *f) { (void)o; (void)f; }
int wl3_combat_turns_in_force(void) { return three_player_rules; }
int wl3_netmsg_register(uint16_t type, wl3_netmsg_handler h, unsigned flags) { (void)type; (void)h; (void)flags; return 1; }
int wl3_netmsg_broadcast_to_clients(uint16_t type, const void *payload, size_t len, void *except) {
    (void)except;
    if (type != WL3_PHASE_MESSAGE || len != WL3_PHASE_WIRE_SIZE) return -1;
    memcpy(last_wire, payload, len);
    ++sends;
    return 2;
}
int wl3_netmsg_sender_faction(void *c) { return c ? 0 : -1; }
static struct { int calls; const char *source, *reason; bool member; } turnlog;
void wl3_combat_turnlog_request(const char *source, void *zone, int faction, int current, bool requested, const char *reason, bool member) {
    (void)zone; (void)faction; (void)current; (void)requested;
    ++turnlog.calls; turnlog.source = source; turnlog.reason = reason; turnlog.member = member;
}
static int kept_faction = -1;
bool wl3_combat_allyturn_keeps_turn(void *zone, int faction) { (void)zone; return faction == kept_faction; }
int wl3_phase_hud_init(void) { return 1; }
static wl3_phase_peer_events hud_events;
void wl3_phase_hud_apply(void *zone, const wl3_phase *view, const wl3_phase_peer_events *events, int l) {
    (void)zone; (void)view; (void)l;
    hud_events = *events;
    ++hud_calls;
}
void wl3_phase_hud_forget(void *zone) { forgotten = zone; ++forgotten_calls; }
static int hover_views, hover_forgets;
static void *hover_zone;
static uint32_t hover_forget_id;
static wl3_phase hover_view;
static bool hover_running;
void wl3_combat_phase_hover_view(void *zone, const wl3_phase *view) {
    ++hover_views;
    hover_zone = zone;
    hover_running = wl3_phase_running(view);
    if (view) hover_view = *view;
}
void wl3_combat_phase_hover_forget(void *zone, uint32_t net_id) {
    ++hover_forgets;
    hover_zone = zone;
    hover_forget_id = net_id;
}
void *wl3_ui_selected_pc(int f) { return f == selected_faction ? selected : NULL; }
static void *game_singleton;
void *wl3_ui_singleton(const char *ns, const char *type) { (void)ns; return !strcmp(type, "Game") ? game_singleton : NULL; }
int wl3_ui_alive(void *o) { return o != NULL && o != gone; }
static bool yes = true, no = false, base_local_turn, local_turn_fails;
static unsigned char identity[0x40];
static unsigned char car_object[0x200];
void *wl3_ui_call(void *o, const char *name, int argc, void **args) {
    (void)argc;
    if (!strcmp(name, "IsCnpc")) return &no;
    if (!strcmp(name, "IsLocalPlayersTurn")) return local_turn_fails ? NULL : &base_local_turn;
    if (!strcmp(name, "Add")) {
        F(void *, F(void *, o, 0x10), 0x20 + (size_t)F(int, o, 0x18) * 8) = args[0];
        ++F(int, o, 0x18);
    }
    if (!strcmp(name, "StartCombatTurn_Server")) {
        int slot = wl3_phase_slot(F(int, o, MOB_FACTION));
        if (o == car_object) ++car_starts;
        else if (slot >= 0) ++starts[slot];
        start_rounds = *(int *)args[0];
    }
    return NULL;
}
static unsigned char fight_object[0x40];
static void *found_zone, *ticked[4];
static int npc_rank = 3, tick_count, removed_faction = -1;
static bool tick_fails, tick_kills;
static void *identity_of(void *o);
int wl3_ui_invoke_checked(const MethodInfo *m, void *o, void **args, void **out) {
    if (out) *out = NULL;
    if (m == identity_m && out) *out = identity_of(o);
    if (m == find_local_m && out) *out = *(uint32_t *)args[0] == F(uint32_t, identity, IDENTITY_NET_ID) ? fight_object : NULL;
    if (m == component_m && out) *out = o == fight_object ? found_zone : NULL;
    if (m == rank_m && out) *out = &npc_rank;
    if (m == tick_m) {
        /* Pc.TickDownedPcs_Server: IncapacitatedTick (TurnsUnconscious + 1) only when the character is Unconscious */
        if (tick_count < 4) ticked[tick_count++] = o;
        if (tick_fails) return 0;
        if (F(unsigned char, o, MOB_STATE) == 1) ++F(int, o, PC_TURNS_UNCONSCIOUS);
        if (tick_kills) F(unsigned char, o, MOB_STATE) = 2;
    }
    if (m == remove_m) removed_faction = *(int *)args[0];
    return 1;
}
static Il2CppClass *object_class(Il2CppObject *o) { (void)o; return pc_class; }
static bool same_class(Il2CppClass *a, Il2CppClass *b) { return a == b; }
void *wl3_ui_unbox(void *o) { return o; }

/* ---- one fight at fixed addresses ---- */
typedef struct { unsigned char head[0x10]; void *items; int size, version; } fake_list;
typedef struct { unsigned char head[0x18]; size_t length; void *element[8]; } fake_array;
typedef struct { unsigned char head[0x18]; size_t length; int value[8]; } fake_int_array;
typedef struct {
    unsigned char zone[0x200], coroutine[0x40], mob[6][0x500], decoy[0x500], other_zone[0x200], event[0x40], result[0x40], attacker[8];
    fake_list pcs, order, downed, incapacitated, npcs, mobs, rank[7];
    fake_array pcs_items, downed_items, incapacitated_items, npc_items, mob_items, group, rank_items[7];
    fake_int_array order_items;
} world;
static world w;
static const int factions[3] = {0, 1, 232};
static unsigned char mob_identity[6][0x40];
static void *identity_of(void *o) {
    for (int i = 0; i < 6; ++i)
        if (o == w.mob[i]) return mob_identity[i];
    return identity;
}
static void build(void) {
    memset(&w, 0, sizeof(w));
    memset(car_object, 0, sizeof(car_object));
    F(void *, w.zone, ZONE_PCS) = &w.pcs; w.pcs.items = &w.pcs_items; w.pcs_items.length = 8;
    F(void *, w.zone, ZONE_DOWNED) = &w.downed; w.downed.items = &w.downed_items; w.downed_items.length = 8;
    F(void *, w.zone, ZONE_INCAPACITATED) = &w.incapacitated; w.incapacitated.items = &w.incapacitated_items; w.incapacitated_items.length = 8;
    F(void *, w.zone, ZONE_NPCS) = &w.npcs; w.npcs.items = &w.npc_items; w.npc_items.length = 8;
    F(void *, w.other_zone, ZONE_MOBS) = &w.mobs; w.mobs.items = &w.mob_items; w.mob_items.length = 8;
    F(void *, w.zone, ZONE_ORDER) = &w.order; w.order.items = &w.order_items; w.order_items.length = 8;
    F(void *, w.zone, ZONE_GROUP) = &w.group; w.group.length = 7;
    for (int r = 0; r < 7; ++r) { w.group.element[r] = &w.rank[r]; w.rank[r].items = &w.rank_items[r]; w.rank_items[r].length = 8; }
    for (int i = 0; i < 3; ++i) {
        F(int, w.mob[i], MOB_FACTION) = factions[i];
        F(void *, w.mob[i], MOB_ZONE) = w.zone;
        F(int, w.mob[i], MOB_AP) = 5;
        w.pcs_items.element[i] = w.mob[i];
        w.order_items.value[i] = factions[i];
    }
    F(int, w.decoy, MOB_FACTION) = ENEMY;
    F(void *, w.decoy, MOB_ZONE) = w.zone;
    w.pcs.size = 3;
    w.order_items.value[3] = ENEMY;
    w.order.size = 4;
    F(int, w.zone, ZONE_ROUND) = 2;
    F(bool, w.zone, ZONE_IN_COMBAT) = true;
    F(bool, w.other_zone, ZONE_IN_COMBAT) = true;
    F(bool, w.zone, ZONE_FIRST_ROUND) = true;
    F(bool, w.other_zone, ZONE_FIRST_ROUND) = true;
    F(void *, w.coroutine, LOOP_ZONE) = w.zone;
    F(uint32_t, identity, IDENTITY_NET_ID) = 41;
    for (int i = 0; i < 6; ++i) F(uint32_t, mob_identity[i], IDENTITY_NET_ID) = 100u + (uint32_t)i;
    F(void *, w.event, DIED_MOB) = w.mob[2];
    F(void *, w.event, DIED_RESULT) = w.result;
    F(void *, w.result, RESULT_ATTACKER) = w.attacker;
}
static void reset(const char *name) {
    scenario = name;
    memset(&book, 0, sizeof(book));
    memset(deferred, 0, sizeof(deferred));
    running_views = 0;
    merged.zone = 0;
    ending.zone = 0;
    ending.phase = 0;
    ending.faction = -1;
    invoker_count = predicate_invokers = 0;
    runtime_invoke_found = false;
    game_singleton = NULL;
    tick_fails = tick_kills = false;
    memset(starts, 0, sizeof(starts));
    memset(&turnlog, 0, sizeof(turnlog));
    memset(&phase_rate, 0, sizeof(phase_rate));
    memset(&member_rate, 0, sizeof(member_rate));
    memset(&caller_rate, 0, sizeof(caller_rate));
    memset(&hud_events, 0, sizeof(hud_events));
    memset(sent_at, 0, sizeof(sent_at));
    sends = hud_calls = car_starts = stores = forgotten_calls = 0;
    log_used = 0;
    log_text[0] = last_line[0] = 0;
    option = 0;
    local = 0;
    selected = gone = forgotten = NULL;
    selected_faction = -1;
    guests_present[0] = guests_present[1] = true;
    kept_faction = removed_faction = -1;
    tick_count = 0;
    build();
}

/* ---- fixture edits ---- */
static void downed(int i) {
    F(unsigned char, w.mob[i], MOB_STATE) = 1;
    for (int k = 0; k < w.pcs.size; ++k)
        if (w.pcs_items.element[k] == w.mob[i]) {
            w.pcs_items.element[k] = w.pcs_items.element[--w.pcs.size];
            break;
        }
    w.downed_items.element[w.downed.size++] = w.mob[i];
}
static void incapacitated(int i) {
    downed(i);
    F(unsigned char, w.mob[i], MOB_STATE) = 3;
    w.downed.size--;
    w.incapacitated_items.element[w.incapacitated.size++] = w.mob[i];
}
static void *pc_with_ap(int faction, int ap) {
    void *pc = w.mob[5];
    F(int, pc, MOB_FACTION) = faction;
    F(void *, pc, MOB_ZONE) = w.zone;
    F(int, pc, MOB_AP) = ap;
    w.pcs_items.element[w.pcs.size++] = pc;
    return pc;
}
static void kodiak(int ap) {
    F(int, car_object, MOB_FACTION) = 0;
    F(void *, car_object, MOB_ZONE) = w.zone;
    F(int, car_object, MOB_AP) = ap;
    F(void *, w.zone, ZONE_CAR) = car_object;
}
static void set_order(int a, int b, int c) {
    w.order_items.value[0] = a;
    w.order_items.value[1] = b;
    w.order_items.value[2] = c;
}
static void ally(int faction) {
    F(int, w.mob[3], MOB_FACTION) = faction;
    F(void *, w.mob[3], MOB_ZONE) = w.zone;
    w.npc_items.element[w.npcs.size++] = w.mob[3];
}

/* ---- the originals ---- */
static int original_calls, original_faction;
static bool original_answer;
static void *original_zone;
static bool local_stub(void *zone, const MethodInfo *m) { (void)m; ++original_calls; original_zone = zone; return original_answer; }
static bool for_faction_stub(void *zone, int f, const MethodInfo *m) { (void)m; ++original_calls; original_zone = zone; original_faction = f; return original_answer; }
static void start_stub(void *zone, int f, bool first, const MethodInfo *m) { (void)first; (void)m; ++original_calls; original_zone = zone; original_faction = f; }
static void died_stub(void *zone, void *event, const MethodInfo *m) { (void)event; (void)m; ++original_calls; original_zone = zone; }
static int merging_seen, merge_throws;
static void merge_stub(void *manager, void *old_zone, void *new_zone, const MethodInfo *m) {
    wl3_phase_entry *e = wl3_phase_book_find(&book, (uintptr_t)new_zone);
    (void)manager; (void)old_zone; (void)m;
    ++original_calls;
    merging_seen = e && e->phase.merging;
    if (merge_throws) RaiseException(THROWN, 0, 0, NULL);
}
static int cleanup_calls;
static void cleanup_stub(void *zone, bool from_merge, const MethodInfo *m) { (void)from_merge; (void)m; ++cleanup_calls; original_zone = zone; }
/* b_dies: guest B's last character dies inside the end (an end-of-turn effect), which OnMobDied reports. */
static struct {
    int calls, current, sends, nested_verdict, hud_calls;
    bool acting, wire_ended, luck_equal, faction_true, throws, nest, b_dies, death_sent;
    wl3_phase death_wire;
} end_seen;
static void end_stub(void *zone, int f, const MethodInfo *m) {
    unsigned char wire[WL3_PHASE_WIRE_SIZE];
    uint32_t id;
    wl3_phase sent;
    (void)m;
    ++end_seen.calls;
    end_seen.hud_calls = hud_calls;
    end_seen.current = F(int, zone, ZONE_CURRENT);
    end_seen.sends = sends;
    memcpy(wire, last_wire, sizeof(wire));
    end_seen.wire_ended = wl3_phase_decode(wire, sizeof(wire), &id, &sent) && wl3_phase_has_ended(&sent, f);
    end_seen.acting = wl3_combat_phase_acting(zone, f) == 1;
    {
        wl3_combat_frame r;
        memset(&r, 0, sizeof(r));
        r.rcx = (uintptr_t)zone;
        r.rax = (unsigned)f;
        end_seen.luck_equal = gate_dispatch(&r, LUCK) == continuation(0x7ECD22);
    }
    caller_rva = 0x7FD0B0 + 5u;
    original_answer = false;
    end_seen.faction_true = for_faction_detour(zone, f, METHOD);
    if (end_seen.nest) end_seen.nested_verdict = wl3_combat_phase_downed(zone, f, end_stub, METHOD);
    if (end_seen.b_dies) {
        int before = sends;
        F(unsigned char, w.mob[2], MOB_STATE) = 2;
        F(int, w.mob[2], MOB_AP) = 0;
        died_detour(zone, w.event, METHOD);
        end_seen.death_sent = sends > before && wl3_phase_decode(last_wire, sizeof(last_wire), &id, &end_seen.death_wire);
    }
    F(bool, zone, ZONE_REQUESTED) = true;
    if (end_seen.throws) RaiseException(THROWN, 0, 0, NULL);
}
static void install_originals(void) {
    local_original = local_stub;
    for_faction_original = for_faction_stub;
    start_original = start_stub;
    died_original = died_stub;
    merge_original = merge_stub;
    cleanup_original = cleanup_stub;
    jmp_stance_original = jmp_radial_original = jmp_tooltip_original = jmp_state_original = local_stub;
    jmp_tooltip_mobs_original = jmp_state_mobs_original = jmp_armor_mobs_original = for_faction_stub;
    for (int i = 0; i < GATE_COUNT; ++i) gate_original[i] = (void *)(uintptr_t)(0x5000 + i);
    identity_m = (const MethodInfo *)(uintptr_t)0x10;
    find_local_m = (const MethodInfo *)(uintptr_t)0x11;
    component_m = (const MethodInfo *)(uintptr_t)0x12;
    pc_class = (Il2CppClass *)(uintptr_t)0x13;
    rank_m = (const MethodInfo *)(uintptr_t)0x14;
    tick_m = (const MethodInfo *)(uintptr_t)0x15;
    remove_m = (const MethodInfo *)(uintptr_t)0x16;
    class_of = object_class;
    assignable = same_class;
}
/* The registers each site holds, from its disassembly; the registers a gate doesn't read hold the decoy (an enemy). */
static wl3_combat_frame regs(uintptr_t rax, void *rbx, void *rcx, void *rsi) {
    wl3_combat_frame r;
    memset(&r, 0, sizeof(r));
    r.rax = rax;
    r.rbx = (uintptr_t)rbx;
    r.rcx = (uintptr_t)rcx;
    r.rsi = (uintptr_t)rsi;
    return r;
}
static uintptr_t compare_gate(int id, void *zone, int faction) {
    wl3_combat_frame r = regs((unsigned)faction, w.decoy, zone, w.decoy);
    return gate_dispatch(&r, (unsigned)id);
}
static uintptr_t mob_gate(int id, void *zone, void *mob, uintptr_t *rax) {
    wl3_combat_frame r = id == EQUIP ? regs(ENEMY, w.decoy, zone, mob) : regs(ENEMY, mob, zone, w.decoy);
    uintptr_t next = gate_dispatch(&r, (unsigned)id);
    *rax = r.rax;
    return next;
}
static uintptr_t redraw_gate(void *zone) {
    wl3_combat_frame r = regs(0, zone, w.decoy, w.decoy);
    return gate_dispatch(&r, REDRAW);
}
static uintptr_t banner_gate(void *zone, uintptr_t *rdx) {
    wl3_combat_frame r = regs((uintptr_t)zone, w.decoy, w.decoy, w.decoy);
    uintptr_t next;
    r.rdx = 0x77;
    next = gate_dispatch(&r, BANNER);
    *rdx = r.rdx;
    return next;
}
#define RET(site) (caller_rva = (site) + 5u)
static wl3_phase_entry *start_phase(int leader) {
    original_calls = 0;
    option = 1;
    start_detour(w.zone, leader, false, METHOD);
    CHECK(original_calls == 1);
    return wl3_phase_book_find(&book, (uintptr_t)w.zone);
}
static void receive(void *connection, uint32_t net_id, const wl3_phase *p) {
    unsigned char wire[WL3_PHASE_WIRE_SIZE];
    wl3_phase_encode(wire, net_id, p);
    receive_phase(connection, wire, sizeof(wire));
}
#define HOST_CONNECTION ((void *)(uintptr_t)1)

/* ---- scenarios ---- */
static void off_path(void) {
    typedef bool (*pred)(void *, const MethodInfo *);
    typedef bool (*pred_f)(void *, int, const MethodInfo *);
    static const pred local_sites[] = {local_detour, jmp_stance_detour, jmp_radial_detour, jmp_tooltip_detour, jmp_state_detour};
    static const pred_f faction_sites[] = {for_faction_detour, jmp_tooltip_mobs_detour, jmp_state_mobs_detour, jmp_armor_mobs_detour};
    static const DWORD callers[] = {0x7EEC64, 0xEA9F04, 0x10ABE07, 0xD17767, 0x12345, 0};
    void *mob;
    reset("off path: every detour, gate and query gives the original's answer");
    selected = w.mob[0];
    selected_faction = 0;
    for (int answer_bit = 0; answer_bit < 2; ++answer_bit)
        for (size_t c = 0; c < WL3_COUNT(callers); ++c) {
            original_answer = answer_bit != 0;
            caller_rva = callers[c] ? callers[c] + 5u : 0u;
            for (size_t i = 0; i < WL3_COUNT(local_sites); ++i) {
                original_calls = 0;
                CHECK(local_sites[i](w.zone, METHOD) == original_answer && original_calls == 1 && original_zone == w.zone);
            }
            for (size_t i = 0; i < WL3_COUNT(faction_sites); ++i) {
                original_calls = 0;
                CHECK(faction_sites[i](w.zone, 232, METHOD) == original_answer && original_calls == 1 && original_faction == 232);
            }
            CHECK(wl3_combat_phase_remote(w.zone, (void *)1) == -1 && !wl3_combat_phase_current_mob(w.zone, (void *)1, &mob));
            CHECK(wl3_combat_phase_acting(w.zone, 0) == -1);
        }
    for (int id = 0; id < GATE_COUNT; ++id) {
        wl3_combat_frame r = regs((uintptr_t)w.zone, w.zone, w.zone, w.zone);
        CHECK(gate_dispatch(&r, (unsigned)id) == (uintptr_t)gate_original[id]);
    }
    end_seen.calls = 0;
    CHECK(!wl3_combat_phase_end_command(w.zone, 1, "guest-cmd", end_stub, METHOD) && end_seen.calls == 0);
    CHECK(!wl3_combat_phase_downed(w.zone, 1, end_stub, METHOD) && !wl3_combat_phase_turn_loop(w.coroutine));
    CHECK(!wl3_combat_phase_leader_death(w.zone) && !wl3_combat_phase_runs(w.zone));
    scenario = "off path: the option off, the turn start runs as before and makes no phase";
    original_calls = 0;
    start_detour(w.zone, 0, false, METHOD);
    CHECK(original_calls == 1 && original_zone == w.zone && original_faction == 0 && sends == 0 && starts[1] == 0);
    CHECK(!wl3_combat_phase_runs(w.zone) && strstr(last_line, "shared player turns option-off"));
    scenario = "off path: the option off, RpcSelectNextGroup's seam starts no part";
    hud_calls = 0;
    wl3_combat_phase_rpc_ran(w.zone, 0);
    CHECK(hud_calls == 1 && !hud_events.part_starts && !hud_events.turn_events && !hud_events.show_turn && !wl3_combat_phase_runs(w.zone));
    scenario = "off path: OnMobDied, MergeCombats and CleanupReferences run the original";
    original_calls = cleanup_calls = 0;
    died_detour(w.zone, w.event, METHOD);
    merge_detour(NULL, w.other_zone, w.zone, METHOD);
    cleanup_detour(w.zone, false, METHOD);
    CHECK(original_calls == 2 && !merging_seen && cleanup_calls == 1);
    scenario = "off path: the option on, but no three-player rules";
    option = 1;
    three_player_rules = 0;
    start_detour(w.zone, 0, false, METHOD);
    CHECK(!wl3_combat_phase_runs(w.zone) && strstr(last_line, "no-three-player-rules"));
    three_player_rules = 1;
    puts("PASS combat_phase off path: with no phase every detour (IsLocalPlayersTurn, IsTurnForFaction, the seven jump sites, the turn start, OnMobDied, MergeCombats, CleanupReferences) runs the original and returns its answer, every gate continues at its original bytes, every query answers not handled, RpcSelectNextGroup's seam starts no part; the option off or no three-player rules makes no phase");
}

static bool fixed_hook(const char *name) {
    static const char *const fixed[] = {"combat_phase.turn_start_jmp", "combat_phase.local", "combat_phase.for_faction",
                                        "combat_phase.died", "combat_phase.merge", "combat_phase.cleanup"};
    for (size_t i = 0; i < WL3_COUNT(fixed); ++i)
        if (!strcmp(name, fixed[i])) return true;
    return false;
}
static void hooks_match_rows(void) {
    reset("the hook list and the caller table: every jump or gated row has one hook at its RVA");
    for (size_t i = 0; i < wl3_phase_caller_count; ++i) {
        const wl3_phase_caller *row = &wl3_phase_callers[i];
        int hooks = 0;
        if (row->kind != WL3_PHASE_SITE_JMP && !row->gated) continue;
        for (size_t h = 0; h < WL3_COUNT(phase_hooks); ++h) hooks += phase_hooks[h].site.rva == row->rva;
        CHECK(hooks == 1);
    }
    scenario = "the hook list and the caller table: every site hook has its row, and a gate hook its gate";
    for (size_t h = 0; h < WL3_COUNT(phase_hooks); ++h) {
        const wl3_hook *hook = &phase_hooks[h];
        const wl3_phase_caller *row = caller_at(hook->site.rva);
        const unsigned char *detour = (const unsigned char *)hook->detour;
        if (fixed_hook(hook->site.name)) {
            CHECK(!row);
            continue;
        }
        if (detour >= gates && detour < gates + sizeof(gates) &&
            gate_sites[(size_t)(detour - gates) / WL3_COMBAT_GATE_BYTES].kind == GATE_PREVIEW_CALL) {
            size_t id = (size_t)(detour - gates) / WL3_COMBAT_GATE_BYTES;
            const gate_site *g = &gate_sites[id];
            CHECK(!row && detour == GATE(id) && g->site == hook->site.rva && hook->original_storage == &gate_original[id]);
            CHECK(g->mob == AT_RSI && g->next[0] == g->site + 5u && hook->stolen == 5 && hook->site.expected[0] == 0xe8);
            continue;
        }
        CHECK(row != NULL);
        if (detour >= gates && detour < gates + sizeof(gates)) {
            size_t id = (size_t)(detour - gates) / WL3_COMBAT_GATE_BYTES;
            const gate_site *g = &gate_sites[id];
            CHECK(row->gated && id < GATE_COUNT && detour == GATE(id) && g->site == hook->site.rva && hook->original_storage == &gate_original[id]);
            CHECK((g->kind == GATE_BOOL_CALL || g->kind == GATE_MOB_CALL) == (row->kind == WL3_PHASE_SITE_CALL));
            CHECK(g->kind != GATE_MOB_CALL || row->target == WL3_PHASE_TARGET_CURRENT_MOB);
            CHECK(g->kind != GATE_BOOL_CALL || row->target == WL3_PHASE_TARGET_REMOTE);
            CHECK(wl3_phase_class_local_subject(row->klass) || g->kind == GATE_FACTION_LOAD || g->faction != AT_NONE || g->mob != AT_NONE);
        } else
            CHECK(row->kind == WL3_PHASE_SITE_JMP && !row->gated);
    }
    scenario = "the hook list and the caller table: every gate has one hook";
    for (int id = 0; id < GATE_COUNT; ++id) {
        int n = 0;
        for (size_t h = 0; h < WL3_COUNT(phase_hooks); ++h) n += (const unsigned char *)phase_hooks[h].detour == GATE(id);
        CHECK(n == 1);
    }
    puts("PASS combat_phase hooks and rows: every jump and gated row of the caller table has exactly one hook at its RVA, every site hook has its row, each gate hook is its gate's (same RVA, a call gate on a call row, a compare or load on a field read, a register for a character or faction where its row's class asks for one), Pc.Unselect's two call gates have no row and read rsi's character, and every gate is hooked once");
}

static void phase_start(void) {
    wl3_phase_entry *e;
    uint32_t zone_id, id;
    wl3_phase sent = {0};
    reset("phase start: the host's turn starts the other members and sends the phase");
    e = start_phase(0);
    CHECK(e && wl3_phase_running(&e->phase) && e->phase.members == 7u && e->net_id == 41);
    CHECK(starts[0] == 0 && starts[1] == 1 && starts[2] == 1 && start_rounds == 2 && car_starts == 0);
    CHECK(sends == 1 && wl3_phase_decode(last_wire, sizeof(last_wire), &zone_id, &sent) && zone_id == 41 && sent.id == e->phase.id);
    CHECK(sent.base_start == 7u && e->phase.base_start == 7u && !sent.allies_first);
    CHECK(e->phase.stage == WL3_PHASE_PLAYERS && !F(bool, w.zone, ZONE_REQUESTED) && logged("starts zone="));
    scenario = "phase start: a repeated turn start makes no second phase";
    id = e->phase.id;
    start_detour(w.zone, 0, false, METHOD);
    CHECK(e->phase.id == id && starts[1] == 1 && logged("sent again"));
    scenario = "phase start: the Kodiak is started for the host as a member, not for the guests";
    reset(scenario);
    kodiak(3);
    set_order(1, 0, 232);
    start_phase(1);
    CHECK(car_starts == 1 && starts[0] == 1 && starts[2] == 1);
    reset("phase start: the host leading, its Kodiak is the base game's to start");
    kodiak(3);
    start_phase(0);
    CHECK(car_starts == 0);
    reset("phase start: a host with only its Kodiak standing acts as a member");
    kodiak(3);
    downed(0);
    set_order(1, 0, 232);
    e = start_phase(1);
    CHECK(e && !wl3_phase_has_ended(&e->phase, 0) && car_starts == 1 && tick_count == 0);
    reset("phase start: a host with nobody standing and no Kodiak has ended at the start");
    downed(0);
    set_order(1, 0, 232);
    e = start_phase(1);
    CHECK(e && wl3_phase_has_ended(&e->phase, 0) && tick_count == 1 && ticked[0] == w.mob[0]);
    puts("PASS combat_phase phase start: a host turn start with the option on starts the other members' characters and sends the phase; a repeated turn start makes no second phase; the Kodiak is started for the host only when it is a member other than the leader, and keeps a host without standing characters acting, while a host without it has ended at the start with its downed tick");
}

static void predicates(void) {
    wl3_phase_entry *e;
    void *mob;
    reset("predicates by caller: peer, engine, unclassified, the mod's own calls");
    e = start_phase(0);
    original_answer = false;
    RET(0x7EEC64);
    CHECK(local_detour(w.zone, METHOD));
    RET(0xEA9F04);
    CHECK(!local_detour(w.zone, METHOD));
    log_used = 0;
    RET(0x123450);
    CHECK(!local_detour(w.zone, METHOD) && lines_with("unclassified") == 1);
    caller_rva = 0;
    CHECK(!local_detour(w.zone, METHOD) && lines_with("unclassified") == 1);
    invokers[0].begin = 0x2B9C00;
    invokers[0].end = 0x2B9D00;
    invoker_count = 1;
    caller_rva = 0x2B9CAB;
    CHECK(!local_detour(w.zone, METHOD) && lines_with("unclassified") == 1);
    original_answer = true;
    RET(0x10ABE07);
    CHECK(local_detour(w.zone, METHOD));
    scenario = "predicates by caller: faction, jumps, IsRemotePlayersTurn";
    RET(0x7FD0B0);
    original_answer = false;
    CHECK(for_faction_detour(w.zone, 232, METHOD) && !for_faction_detour(w.zone, ENEMY, METHOD));
    CHECK(jmp_tooltip_mobs_detour(w.zone, 1, METHOD) && jmp_stance_detour(w.zone, METHOD));
    RET(0x90AFE5);
    CHECK(wl3_combat_phase_remote(w.zone, (void *)1) == 0);
    RET(0xEAA2ED);
    CHECK(wl3_combat_phase_remote(w.zone, (void *)1) == -1);
    scenario = "predicates by caller: a gated call returning to its own site keeps the base answer (its gate has left it to the base game)";
    RET(0x7F0659);
    CHECK(wl3_combat_phase_remote(w.zone, (void *)1) == -1);
    RET(0xFF2E9F);
    CHECK(wl3_combat_phase_remote(w.zone, (void *)1) == -1);
    scenario = "predicates by caller: GetCurrentMob for a selection and for the item window";
    selected = w.mob[0];
    selected_faction = 0;
    RET(0x7FE77C);
    CHECK(wl3_combat_phase_current_mob(w.zone, (void *)1, &mob) && mob == w.mob[0]);
    RET(0x8109E4);
    CHECK(!wl3_combat_phase_current_mob(w.zone, (void *)1, &mob) && mob == NULL);
    RET(0xD17767);
    CHECK(wl3_combat_phase_current_mob(w.zone, (void *)1, &mob) && mob == w.mob[0]);
    F(void *, w.mob[0], MOB_ZONE) = w.other_zone;
    CHECK(wl3_combat_phase_current_mob(w.zone, (void *)1, &mob) && mob == NULL);
    RET(0x7FE77C);
    CHECK(!wl3_combat_phase_current_mob(w.zone, (void *)1, &mob));
    F(void *, w.mob[0], MOB_ZONE) = w.zone;
    RET(0x10BBFD3);
    CHECK(!wl3_combat_phase_current_mob(w.zone, (void *)1, &mob));
    scenario = "predicates by caller: after the host ended, the item window has nobody and a selection the base answer";
    CHECK(wl3_combat_phase_end_command(w.zone, 0, "host-cmd", end_stub, METHOD) && wl3_phase_has_ended(&e->phase, 0));
    RET(0xD17767);
    CHECK(wl3_combat_phase_current_mob(w.zone, (void *)1, &mob) && mob == NULL);
    RET(0x7FE77C);
    CHECK(!wl3_combat_phase_current_mob(w.zone, (void *)1, &mob));
    original_answer = false;
    RET(0x10ABE07);
    CHECK(local_detour(w.zone, METHOD));
    RET(0x7EEC64);
    CHECK(!local_detour(w.zone, METHOD));
    scenario = "predicates by caller: the acting query";
    CHECK(wl3_combat_phase_acting(w.zone, 0) == 0 && wl3_combat_phase_acting(w.zone, 232) == 1 && wl3_combat_phase_acting(w.zone, ENEMY) == 0);
    CHECK(wl3_combat_phase_acting(w.other_zone, 232) == -1);
    puts("PASS combat_phase predicates: callers answered by class (peer, engine, faction, the jump sites, peer-done, preview); an unclassified caller keeps the base answer with one line, a caller outside GameAssembly or the predicates' invoker (the mod's own calls) keeps it without one, and so does a gated call returning to its own site; GetCurrentMob gives the local player's standing character in this fight to a selection caller while it acts and the base answer otherwise, and the item window's caller nobody once it has ended; the acting query follows the phase");
}

static void gates_by_row(void) {
    wl3_phase_entry *e;
    uintptr_t rax, rdx;
    reset("gates by row: luck, targeting and the gamepad per character, compares on the faction in eax");
    e = start_phase(0);
    CHECK(compare_gate(LUCK, w.zone, 1) == continuation(0x7ECD22));
    CHECK(compare_gate(TARGETING, w.zone, ENEMY) == continuation(0xBC537B));
    CHECK(compare_gate(GAMEPAD, w.zone, 232) == continuation(0xA102BC));
    CHECK(compare_gate(LUCK, w.other_zone, 1) == (uintptr_t)gate_original[LUCK]);
    scenario = "gates by row: the calls read their character from rbx, or rsi for the equip check";
    CHECK(mob_gate(CIRCLE, w.zone, w.mob[2], &rax) == continuation(0x7F065E) && rax == 1);
    CHECK(mob_gate(EQUIP, w.zone, w.mob[2], &rax) == continuation(0xD65A6B) && rax == 1);
    CHECK(mob_gate(COVER, w.zone, w.mob[2], &rax) == continuation(0x8109E9) && rax == (uintptr_t)w.mob[2]);
    CHECK(mob_gate(CIRCLE, w.zone, w.decoy, &rax) == continuation(0x7F065E) && rax == 0);
    CHECK(mob_gate(COVER, w.zone, w.decoy, &rax) == (uintptr_t)gate_original[COVER]);
    scenario = "gates by row: a gate asked for a character, with none in its register, keeps its original bytes";
    CHECK(mob_gate(CIRCLE, w.zone, NULL, &rax) == (uintptr_t)gate_original[CIRCLE]);
    CHECK(mob_gate(COVER, w.zone, NULL, &rax) == (uintptr_t)gate_original[COVER]);
    scenario = "gates by row: the classes asked for the local faction take it, not the registers";
    CHECK(subject_for(WL3_PHASE_CLASS_PEER, 232) == 0 && subject_for(WL3_PHASE_CLASS_CAMERA, 232) == 0);
    CHECK(subject_for(WL3_PHASE_CLASS_CHARACTER, 232) == 232 && subject_for(WL3_PHASE_CLASS_FACTION, 232) == 232);
    scenario = "gates by row: the camera never follows another player's selection during a phase";
    CHECK(mob_gate(FOLLOW, w.zone, w.mob[2], &rax) == continuation(0xFF2EA4) && rax == 0);
    local = 232;
    CHECK(mob_gate(FOLLOW, w.zone, w.mob[1], &rax) == continuation(0xFF2EA4) && rax == 0);
    local = 0;
    scenario = "gates by row: the joiner";
    {
        wl3_combat_frame r = regs(1, w.mob[1], w.zone, w.decoy);
        CHECK(gate_dispatch(&r, JOINER) == continuation(0x831DEE));
    }
    scenario = "gates by row: the move grid redraws and the gamepad banner shows the local member's turn while it acts";
    CHECK(redraw_gate(w.zone) == continuation(0x10BA3EF));
    CHECK(banner_gate(w.zone, &rdx) == continuation(0xF53848) && rdx == 0);
    local = 232;
    CHECK(redraw_gate(w.zone) == continuation(0x10BA3EF));
    CHECK(banner_gate(w.zone, &rdx) == continuation(0xF53848) && rdx == 232);
    scenario = "gates by row: once the local member has ended";
    CHECK(wl3_combat_phase_end_command(w.zone, 232, "guest-cmd", end_stub, METHOD) && wl3_phase_has_ended(&e->phase, 232));
    CHECK(redraw_gate(w.zone) == continuation(0x10BA498));
    CHECK(banner_gate(w.zone, &rdx) == (uintptr_t)gate_original[BANNER] && rdx == 0x77);
    CHECK(compare_gate(LUCK, w.zone, 232) == continuation(0x7ECD5E));
    CHECK(mob_gate(COVER, w.zone, w.mob[2], &rax) == (uintptr_t)gate_original[COVER]);
    CHECK(redraw_gate(w.other_zone) == (uintptr_t)gate_original[REDRAW]);
    scenario = "gates by row: the gamepad banner shows a leader that has ended an acting member's turn";
    local = 0;
    CHECK(banner_gate(w.zone, &rdx) == continuation(0xF53848) && rdx == 0);
    CHECK(wl3_combat_phase_end_command(w.zone, 0, "host-cmd", end_stub, METHOD) && wl3_phase_has_ended(&e->phase, 0));
    CHECK(banner_gate(w.zone, &rdx) == continuation(0xF53848) && rdx == 1);
    CHECK(redraw_gate(w.zone) == continuation(0x10BA498));
    local = 1;
    CHECK(banner_gate(w.zone, &rdx) == continuation(0xF53848) && rdx == 1);
    local = 0;
    puts("PASS combat_phase gates: each gate answers its row's class from the registers its site holds (eax's faction, rbx's character, rsi's for the equip check, rbx's zone for the move grid, rax's for the banner): luck, targeting, the selection circle, the equip check, the destroyed cover and the joiner per character; the camera follows nobody's selection; the move grid and the gamepad banner follow the local member's part, and a leader that has ended sees an acting member's turn on the banner; a gate with no character in its register, and another fight's sites, keep their original bytes");
}

static uintptr_t preview_gate(int id, void *pc) {
    wl3_combat_frame r = regs((uintptr_t)w.zone, w.decoy, w.decoy, pc);
    return gate_dispatch(&r, (unsigned)id);
}
static bool preview_kept(void *pc) {
    uintptr_t path = preview_gate(UNSELECT_PATH, pc), extras = preview_gate(UNSELECT_EXTRAS, pc);
    if (path == continuation(0x7FF807) && extras == continuation(0x7FF752)) return true;
    CHECK(path == (uintptr_t)gate_original[UNSELECT_PATH] && extras == (uintptr_t)gate_original[UNSELECT_EXTRAS]);
    return false;
}
/* Without a character in rsi the gate runs the call; an access violation here is a FAIL line, not a crash. */
static bool original_without_character(int id) {
    uintptr_t next = 0;
    __try {
        next = preview_gate(id, NULL);
    } __except (GetExceptionCode() == EXCEPTION_ACCESS_VIOLATION ? EXCEPTION_EXECUTE_HANDLER : EXCEPTION_CONTINUE_SEARCH) {
        return false;
    }
    return next == (uintptr_t)gate_original[id];
}
static void own_preview(void) {
    reset("own preview: with no phase, any character's Pc.Unselect clears this peer's path and aiming extras");
    CHECK(!preview_kept(w.mob[1]) && !preview_kept(w.mob[0]));
    start_phase(0);
    scenario = "own preview: while this peer's player acts, another player's character's unselect leaves them (rsi's character)";
    CHECK(preview_kept(w.mob[1]) && preview_kept(w.mob[2]));
    scenario = "own preview: this peer's own character's unselect clears them";
    CHECK(!preview_kept(w.mob[0]));
    scenario = "own preview: no character in rsi, one in no fight, or one in a fight without a phase";
    CHECK(original_without_character(UNSELECT_PATH) && original_without_character(UNSELECT_EXTRAS));
    F(void *, w.mob[1], MOB_ZONE) = NULL;
    CHECK(!preview_kept(w.mob[1]));
    F(void *, w.mob[1], MOB_ZONE) = w.other_zone;
    CHECK(!preview_kept(w.mob[1]));
    F(void *, w.mob[1], MOB_ZONE) = w.zone;
    scenario = "own preview: on a guest's peer, the host's character's unselect leaves the guest's own";
    local = 232;
    CHECK(preview_kept(w.mob[0]) && !preview_kept(w.mob[2]));
    scenario = "own preview: once this peer's player has ended, the base game clears them";
    CHECK(wl3_combat_phase_end_command(w.zone, 232, "guest-cmd", end_stub, METHOD));
    CHECK(!preview_kept(w.mob[0]) && !preview_kept(w.mob[1]));
    scenario = "own preview: an ended member's characters unselect while this peer's player still acts";
    local = 0;
    CHECK(preview_kept(w.mob[2]));
    puts("PASS combat_phase own preview: Pc.Unselect's ClearPath and HideAttackExtras calls are skipped only while a phase runs in the character's fight, this peer's player acts in it and the character is another player's (rsi); with no phase, this peer's own character, no character or no fight, another fight, or once this peer's player has ended, the call runs");
}

static void member_ends(void) {
    wl3_phase_entry *e;
    int handled;
    reset("member end: the message goes before the base end, the book is marked after it");
    e = start_phase(0);
    memset(&end_seen, 0, sizeof(end_seen));
    sends = 0;
    CHECK(wl3_combat_phase_end_command(w.zone, 1, "guest-cmd", end_stub, METHOD));
    CHECK(end_seen.calls == 1 && end_seen.current == 1 && end_seen.sends == 1 && end_seen.wire_ended);
    CHECK(end_seen.acting && end_seen.luck_equal && end_seen.faction_true);
    CHECK(F(int, w.zone, ZONE_CURRENT) == 0 && !F(bool, w.zone, ZONE_REQUESTED) && sends == 1);
    CHECK(turnlog.member && !turnlog.reason && wl3_phase_has_ended(&e->phase, 1) && logged("faction 1 ended (end-turn, guest-cmd"));
    scenario = "member end: a repeat is withheld, a non-member isn't the phase's";
    CHECK(wl3_combat_phase_end_command(w.zone, 1, "guest-cmd", end_stub, METHOD) && end_seen.calls == 1 && turnlog.reason);
    CHECK(!wl3_combat_phase_end_command(w.zone, ENEMY, "guest-cmd", end_stub, METHOD));
    scenario = "member end: a request the member's own end raises is taken, not run again";
    memset(&end_seen, 0, sizeof(end_seen));
    end_seen.nest = true;
    CHECK(wl3_combat_phase_end_command(w.zone, 232, "guest-cmd", end_stub, METHOD));
    CHECK(end_seen.calls == 1 && end_seen.nested_verdict && wl3_phase_has_ended(&e->phase, 232) && logged("downed request of faction 232 withheld"));
    scenario = "member end: an exception out of the base end restores currentFaction";
    reset(scenario);
    e = start_phase(0);
    memset(&end_seen, 0, sizeof(end_seen));
    end_seen.throws = true;
    handled = 0;
    __try {
        wl3_combat_phase_end_command(w.zone, 1, "guest-cmd", end_stub, METHOD);
    } __except (GetExceptionCode() == THROWN ? EXCEPTION_EXECUTE_HANDLER : EXCEPTION_CONTINUE_SEARCH) {
        handled = 1;
    }
    CHECK(handled && end_seen.current == 1 && F(int, w.zone, ZONE_CURRENT) == 0 && ending.faction == -1 && ending.zone == 0);
    scenario = "member end: the leader's death, already ended, is still the phase's";
    reset(scenario);
    e = start_phase(0);
    memset(&end_seen, 0, sizeof(end_seen));
    CHECK(wl3_combat_phase_end_command(w.zone, 0, "host-cmd", end_stub, METHOD) && end_seen.current == 0);
    CHECK(wl3_combat_phase_leader_death(w.zone) && !F(bool, w.zone, ZONE_REQUESTED) && wl3_phase_running(&e->phase));
    scenario = "member end: the HUD gets the view after the base end";
    reset(scenario);
    start_phase(0);
    wl3_combat_phase_rpc_ran(w.zone, 0);
    memset(&end_seen, 0, sizeof(end_seen));
    hud_calls = 0;
    CHECK(wl3_combat_phase_end_command(w.zone, 0, "host-cmd", end_stub, METHOD));
    CHECK(end_seen.calls == 1 && end_seen.hud_calls == 0 && hud_calls == 1 && hud_events.part_ends);
    scenario = "member end: a death its own base end causes ends the member once";
    reset(scenario);
    e = start_phase(0);
    memset(&end_seen, 0, sizeof(end_seen));
    end_seen.b_dies = true;
    CHECK(wl3_combat_phase_end_command(w.zone, 232, "guest-cmd", end_stub, METHOD));
    CHECK(end_seen.calls == 1 && !end_seen.death_sent && wl3_phase_has_ended(&e->phase, 232) && lines_with("faction 232 ended") == 1);
    scenario = "member end: a member ended inside another member's base end is sent with both ended";
    reset(scenario);
    e = start_phase(0);
    memset(&end_seen, 0, sizeof(end_seen));
    end_seen.b_dies = true;
    CHECK(wl3_combat_phase_end_command(w.zone, 1, "guest-cmd", end_stub, METHOD) && end_seen.calls == 1);
    CHECK(end_seen.death_sent && wl3_phase_has_ended(&end_seen.death_wire, 1) && wl3_phase_has_ended(&end_seen.death_wire, 232));
    CHECK(!wl3_phase_has_ended(&end_seen.death_wire, 0) && wl3_phase_has_ended(&e->phase, 1) && wl3_phase_has_ended(&e->phase, 232));
    CHECK(lines_with("faction 232 ended (death") == 1 && lines_with("faction 1 ended (end-turn") == 1);
    CHECK(ending.zone == 0 && ending.phase == 0 && ending.faction == -1);
    puts("PASS combat_phase member end: a member's End Turn sends the phase with the member ended first, runs the base end with the member current (still acting for its own end: IsTurnForFaction, Luck), restores the leader even when the end throws, and marks the book after it; a repeat is withheld, as is a request the member's own end raises, and a death its own end causes ends it once; a member another member's end ends is sent with both ended; the HUD gets the view after the base end; the death of a leader that has ended is still handled by the phase, without setting the flag");
}

static void deaths(void) {
    wl3_phase_entry *e;
    reset("deaths: a non-leader ends at the death that leaves it no character with AP");
    e = start_phase(0);
    F(unsigned char, w.mob[2], MOB_STATE) = 2;
    pc_with_ap(232, 5);
    original_calls = 0;
    died_detour(w.zone, w.event, METHOD);
    CHECK(original_calls == 1 && !wl3_phase_has_ended(&e->phase, 232));
    F(int, w.mob[5], MOB_AP) = 0;
    F(void *, w.result, RESULT_ATTACKER) = NULL;
    died_detour(w.zone, w.event, METHOD);
    CHECK(!wl3_phase_has_ended(&e->phase, 232));
    scenario = "deaths: an attacker Unity has destroyed ends nothing";
    F(void *, w.result, RESULT_ATTACKER) = w.attacker;
    gone = w.attacker;
    died_detour(w.zone, w.event, METHOD);
    CHECK(!wl3_phase_has_ended(&e->phase, 232));
    gone = NULL;
    died_detour(w.zone, w.event, METHOD);
    CHECK(original_calls == 4 && wl3_phase_has_ended(&e->phase, 232) && logged("faction 232 ended (death; base end not run)"));
    scenario = "deaths: the host as a member keeps acting while its Kodiak stands with AP";
    reset(scenario);
    kodiak(1);
    set_order(1, 0, 232);
    e = start_phase(1);
    F(unsigned char, w.mob[0], MOB_STATE) = 2;
    F(void *, w.event, DIED_MOB) = w.mob[0];
    died_detour(w.zone, w.event, METHOD);
    CHECK(!wl3_phase_has_ended(&e->phase, 0));
    F(int, car_object, MOB_AP) = 0;
    died_detour(w.zone, w.event, METHOD);
    CHECK(wl3_phase_has_ended(&e->phase, 0));
    scenario = "deaths: a Kodiak Unity has destroyed keeps nobody acting";
    reset(scenario);
    kodiak(1);
    set_order(1, 0, 232);
    e = start_phase(1);
    F(unsigned char, w.mob[0], MOB_STATE) = 2;
    F(void *, w.event, DIED_MOB) = w.mob[0];
    gone = car_object;
    died_detour(w.zone, w.event, METHOD);
    CHECK(wl3_phase_has_ended(&e->phase, 0));
    scenario = "deaths: a dead character Unity has destroyed ends nothing";
    reset(scenario);
    e = start_phase(0);
    F(unsigned char, w.mob[2], MOB_STATE) = 2;
    F(int, w.mob[2], MOB_AP) = 0;
    gone = w.mob[2];
    died_detour(w.zone, w.event, METHOD);
    CHECK(!wl3_phase_has_ended(&e->phase, 232));
    gone = NULL;
    died_detour(w.zone, w.event, METHOD);
    CHECK(wl3_phase_has_ended(&e->phase, 232));
    scenario = "deaths: the host's Kodiak keeps no guest acting";
    reset(scenario);
    kodiak(1);
    e = start_phase(0);
    F(unsigned char, w.mob[2], MOB_STATE) = 2;
    F(int, w.mob[2], MOB_AP) = 0;
    died_detour(w.zone, w.event, METHOD);
    CHECK(wl3_phase_has_ended(&e->phase, 232));
    scenario = "deaths: a guest's own OnMobDied changes nothing";
    reset(scenario);
    local = 232;
    found_zone = w.zone;
    {
        wl3_phase p = wl3_phase_begin(7, 2, 0, 7u, 0u, false);
        receive(HOST_CONNECTION, 41, &p);
    }
    e = wl3_phase_book_find(&book, (uintptr_t)w.zone);
    F(unsigned char, w.mob[2], MOB_STATE) = 2;
    F(int, w.mob[2], MOB_AP) = 0;
    log_used = 0;
    log_text[0] = 0;
    original_calls = 0;
    died_detour(w.zone, w.event, METHOD);
    CHECK(original_calls == 1 && e && !wl3_phase_has_ended(&e->phase, 232) && !logged("ended"));
    puts("PASS combat_phase deaths: on the host a non-leader ends at the death that leaves it no character with AP, a death with no attacker or a destroyed one, or of a destroyed character, ends nothing, and the host (no guest) keeps acting while its Kodiak stands with AP, unless Unity has destroyed it; a guest's own OnMobDied leaves its view alone");
}

static void turn_loop(void) {
    wl3_phase_entry *e;
    reset("turn loop: the wait exits, the ally group is emptied, the switch goes after the last member");
    e = start_phase(0);
    for (int i = 0; i < 3; ++i) CHECK(wl3_combat_phase_end_command(w.zone, factions[i], "cmd", end_stub, METHOD));
    CHECK(F(bool, w.zone, ZONE_REQUESTED));
    w.rank[2].size = 1;
    w.rank_items[2].element[0] = w.mob[3];
    F(int, w.coroutine, LOOP_STATE) = WL3_PHASE_STATE_HOST_WAIT;
    CHECK(wl3_combat_phase_turn_loop(w.coroutine) && w.rank[2].size == 0);
    F(int, w.coroutine, LOOP_STATE) = WL3_PHASE_STATE_SWITCH;
    sends = 0;
    CHECK(wl3_combat_phase_turn_loop(w.coroutine) && F(int, w.zone, ZONE_CURRENT) == 232 && !wl3_phase_running(&e->phase));
    CHECK(sends == 1 && last_wire[3] == WL3_PHASE_OFF && !wl3_combat_phase_runs(w.zone));
    scenario = "turn loop: the phase is sent again after a second, not before";
    reset(scenario);
    e = start_phase(0);
    F(int, w.coroutine, LOOP_STATE) = 0;
    sends = 0;
    CHECK(wl3_combat_phase_turn_loop(w.coroutine) && sends == 0);
    sent_at[index_of(e)] -= RESEND_MS;
    CHECK(wl3_combat_phase_turn_loop(w.coroutine) && sends == 1);
    CHECK(wl3_combat_phase_turn_loop(w.coroutine) && sends == 1);
    scenario = "turn loop: a pending switch before everyone ended goes back to the player wait";
    F(int, w.coroutine, LOOP_STATE) = WL3_PHASE_STATE_SWITCH;
    CHECK(wl3_combat_phase_turn_loop(w.coroutine) && F(int, w.coroutine, LOOP_STATE) == WL3_PHASE_STATE_HOST_WAIT);
    scenario = "turn loop: an absent guest ends without a base end";
    guests_present[0] = false;
    memset(&end_seen, 0, sizeof(end_seen));
    CHECK(wl3_combat_phase_turn_loop(w.coroutine) && wl3_phase_has_ended(&e->phase, 1) && end_seen.calls == 0);
    puts("PASS combat_phase turn loop: once everyone has ended the wait exits with the ally group emptied and the turn switches after the last member, with the phase's end sent; the phase is sent again after a second and not before; a pending switch before everyone ended returns to the player wait; an absent guest ends without a base end");
}

static void merges(void) {
    wl3_phase_entry *e, *absorbed;
    int handled;
    reset("merges: the moved characters join as ended, a walk-in by the member rule");
    e = start_phase(0);
    w.mob_items.element[0] = w.mob[4];
    w.mobs.size = 1;
    F(int, w.mob[4], MOB_FACTION) = 0;
    merging_seen = 0;
    merge_detour(NULL, w.other_zone, w.zone, METHOD);
    CHECK(merging_seen && !e->phase.merging);
    {
        wl3_combat_frame r = regs(0, w.mob[4], w.zone, w.decoy);
        CHECK(gate_dispatch(&r, JOINER) == continuation(0x831DF5));
        r = regs(0, w.mob[0], w.zone, w.decoy);
        CHECK(gate_dispatch(&r, JOINER) == continuation(0x831DEE));
    }
    scenario = "merges: the absorbed fight's acting members end by the merge, then its phase";
    absorbed = e;
    log_used = 0;
    log_text[0] = 0;
    merge_detour(NULL, w.zone, w.other_zone, METHOD);
    CHECK(!wl3_phase_running(&absorbed->phase) && !wl3_combat_phase_runs(w.zone));
    CHECK(lines_with("ended (merge") == 3 && logged("(merged into another fight)"));
    scenario = "merges: an exception out of MergeCombats clears the merge flag";
    reset(scenario);
    e = start_phase(0);
    merge_throws = 1;
    handled = 0;
    __try {
        merge_detour(NULL, w.other_zone, w.zone, METHOD);
    } __except (GetExceptionCode() == THROWN ? EXCEPTION_EXECUTE_HANDLER : EXCEPTION_CONTINUE_SEARCH) {
        handled = 1;
    }
    merge_throws = 0;
    CHECK(handled && merging_seen && !e->phase.merging);
    scenario = "merges: a guest's own MergeCombats changes nothing";
    reset(scenario);
    local = 232;
    found_zone = w.zone;
    {
        wl3_phase p = wl3_phase_begin(7, 2, 0, 7u, 0u, false);
        receive(HOST_CONNECTION, 41, &p);
    }
    e = wl3_phase_book_find(&book, (uintptr_t)w.zone);
    merging_seen = 0;
    merge_detour(NULL, w.zone, w.other_zone, METHOD);
    CHECK(e && wl3_phase_running(&e->phase) && !merging_seen && e->phase.ended == 0);
    puts("PASS combat_phase merges: characters a merge moves in join as ended and others by the member rule; the absorbed fight's acting members end by the merge and its phase ends; the merge flag is cleared even when MergeCombats throws; a guest's own MergeCombats leaves its view alone");
}

static void allies_first(void) {
    wl3_phase_entry *e;
    reset("allies first: the members' allies act first, End Turn is withheld, nobody acts");
    ally(232);
    e = start_phase(1);
    CHECK(e && e->phase.members == (wl3_phase_bit(1) | wl3_phase_bit(232)) && starts[2] == 1 && starts[0] == 0);
    CHECK(w.rank[npc_rank].size == 1 && w.rank_items[npc_rank].element[0] == w.mob[3]);
    CHECK(e->phase.stage == WL3_PHASE_ALLIES && F(bool, w.zone, ZONE_REQUESTED));
    memset(&end_seen, 0, sizeof(end_seen));
    CHECK(wl3_combat_phase_end_command(w.zone, 232, "guest-cmd", end_stub, METHOD) && end_seen.calls == 0);
    CHECK(turnlog.reason && !strcmp(turnlog.reason, "allies-acting") && !wl3_phase_has_ended(&e->phase, 232));
    original_answer = true;
    RET(0x7EEC64);
    CHECK(!local_detour(w.zone, METHOD));
    RET(0x7FD0B0);
    original_answer = false;
    CHECK(for_faction_detour(w.zone, 232, METHOD));
    scenario = "allies first: a member's walk-in during the ally stage joins ready and acts from the players' stage";
    {
        wl3_combat_frame r = regs(232, w.mob[2], w.zone, w.decoy);
        CHECK(gate_dispatch(&r, JOINER) == continuation(0x831DEE));
        CHECK(compare_gate(LUCK, w.zone, 232) == continuation(0x7ECD5E));
    }
    scenario = "allies first: no member's character passes a gate while the allies act";
    {
        uintptr_t rax, rdx;
        CHECK(compare_gate(TARGETING, w.zone, 232) == continuation(0xBC537B));
        CHECK(compare_gate(GAMEPAD, w.zone, 232) == continuation(0xA102C4));
        CHECK(mob_gate(CIRCLE, w.zone, w.mob[2], &rax) == continuation(0x7F065E) && rax == 0);
        CHECK(mob_gate(EQUIP, w.zone, w.mob[2], &rax) == continuation(0xD65A6B) && rax == 0);
        CHECK(mob_gate(FOLLOW, w.zone, w.mob[2], &rax) == continuation(0xFF2EA4) && rax == 0);
        CHECK(mob_gate(COVER, w.zone, w.mob[2], &rax) == (uintptr_t)gate_original[COVER]);
        for (int l = 1; l <= 232; l += 231) {
            local = l;
            CHECK(redraw_gate(w.zone) == continuation(0x10BA498));
            CHECK(banner_gate(w.zone, &rdx) == (uintptr_t)gate_original[BANNER] && rdx == 0x77);
        }
        local = 0;
    }
    scenario = "allies first: the switch after the allies rewinds to the leader's wait and clears currentNpc";
    F(void *, w.zone, ZONE_CURRENT_NPC) = w.mob[3];
    F(int, w.coroutine, LOOP_STATE) = WL3_PHASE_STATE_SWITCH;
    sends = 0;
    CHECK(wl3_combat_phase_turn_loop(w.coroutine) && F(int, w.coroutine, LOOP_STATE) == WL3_PHASE_STATE_GUEST_WAIT);
    CHECK(e->phase.stage == WL3_PHASE_PLAYERS && !F(bool, w.zone, ZONE_REQUESTED) && logged("the allies have acted"));
    CHECK(F(void *, w.zone, ZONE_CURRENT_NPC) == NULL && stores == 1 && sends == 1 && hud_events.clear_npc);
    CHECK(compare_gate(LUCK, w.zone, 232) == continuation(0x7ECD22));
    scenario = "allies first: End Turn is taken once the players act";
    memset(&end_seen, 0, sizeof(end_seen));
    CHECK(wl3_combat_phase_end_command(w.zone, 232, "guest-cmd", end_stub, METHOD) && end_seen.calls == 1 && wl3_phase_has_ended(&e->phase, 232));
    puts("PASS combat_phase allies first: a member's NPC allies join the ally group at the phase's start, and a phase whose allies stand starts with the flag set, so the base game's ally phase runs first; meanwhile End Turn is withheld (allies-acting) and no member acts or passes a gate, while the faction checks the allies' actions use answer for the members, and a walk-in joins ready to act from the players' stage; the pending switch after them rewinds to the leader's wait (a guest leader's) with the flag clear and currentNpc cleared, and End Turn is taken");
}

static void guest_allies_end(void) {
    wl3_phase p, players_stage;
    reset("guest view: the players' stage after the allies clears currentNpc on a guest too");
    local = 232;
    found_zone = w.zone;
    wl3_combat_phase_rpc_ran(w.zone, 0);
    p = wl3_phase_begin(8, 2, 0, 7u, 0u, true);
    receive(HOST_CONNECTION, 41, &p);
    CHECK(wl3_combat_phase_runs(w.zone) && !hud_events.part_starts);
    F(void *, w.zone, ZONE_CURRENT_NPC) = w.mob[3];
    players_stage = p;
    players_stage.stage = WL3_PHASE_PLAYERS;
    receive(HOST_CONNECTION, 41, &players_stage);
    CHECK(F(void *, w.zone, ZONE_CURRENT_NPC) == NULL && stores == 1 && hud_events.clear_npc && hud_events.part_starts && hud_events.show_turn);
    receive(HOST_CONNECTION, 41, &players_stage);
    CHECK(stores == 1);
    scenario = "guest view: a guest leader that missed the ally stage clears currentNpc and shows its turn";
    reset(scenario);
    local = 232;
    found_zone = w.zone;
    wl3_combat_phase_rpc_ran(w.zone, 232);
    players_stage = wl3_phase_begin(9, 2, 232, 7u, 0u, true);
    players_stage.stage = WL3_PHASE_PLAYERS;
    F(void *, w.zone, ZONE_CURRENT_NPC) = w.mob[3];
    receive(HOST_CONNECTION, 41, &players_stage);
    CHECK(F(void *, w.zone, ZONE_CURRENT_NPC) == NULL && stores == 1 && hud_events.part_starts && !hud_events.own_start && hud_events.show_turn);
    puts("PASS combat_phase guest allies end: when a guest's view moves from the ally stage to the players', its currentNpc (set by each ally's StartCombatTurn_Client) is cleared, its part starts and its turn is shown, also when it missed the ally stage's messages");
}

static void nobody_to_act(void) {
    wl3_phase_entry *e;
    reset("nobody to act: a downed member ticks and has ended, an incapacitated one is also removed");
    downed(1);
    incapacitated(2);
    e = start_phase(0);
    CHECK(e && e->phase.ended == (wl3_phase_bit(1) | wl3_phase_bit(232)) && starts[1] == 0 && starts[2] == 0);
    CHECK(tick_count == 1 && ticked[0] == w.mob[1] && removed_faction == 232);
    CHECK(logged("faction 1's downed tick at the phase start") && logged("1 of its characters in downedPcs: netId 101 state 1 turns 0->1"));
    CHECK(logged("faction 232's downed tick at the phase start") && logged("0 of its characters in downedPcs\n"));
    CHECK(e->phase.base_start == wl3_phase_bit(0));
    CHECK(logged("turn starts=0\n"));
    wl3_combat_phase_rpc_ran(w.zone, 0);
    CHECK(hud_events.turn_events == 0);
    reset("nobody to act: a turret standing for an incapacitated member keeps it in the order");
    incapacitated(2);
    kept_faction = 232;
    ally(232);
    e = start_phase(0);
    CHECK(e && e->phase.ended == wl3_phase_bit(232) && starts[1] == 1 && removed_faction == -1 && w.rank[npc_rank].size == 1);
    {
        uint32_t zone_id;
        wl3_phase sent = {0};
        CHECK(wl3_phase_decode(last_wire, sizeof(last_wire), &zone_id, &sent) && sent.base_start == 7u);
    }
    wl3_combat_phase_rpc_ran(w.zone, 0);
    CHECK(hud_events.turn_events == (wl3_phase_bit(1) | wl3_phase_bit(232)));
    reset("nobody to act: an absent guest with a character standing gets its turn start");
    guests_present[1] = false;
    e = start_phase(0);
    CHECK(e && e->phase.ended == wl3_phase_bit(232) && starts[2] == 0 && e->phase.base_start == 7u);
    CHECK(logged("ended at start=232 allies first=0 turn starts=0,1,232"));
    puts("PASS combat_phase nobody to act: at the phase's start a member with only downed characters gets the downed tick and has ended, one with everyone incapacitated is also removed from the order, and one whose turret keeps its turn has ended with its allies grouped and stays in the order; the turn-start events go to the members whose turn the base game would have started (the turret's owner, an absent guest with a character standing), not to the others");
}

/* A phase starts only under the three-player rules, so the two-player cases ask judge_member directly, and the turn
 * loop case starts its phase under the three-player rules first. */
static void two_player_presence(void) {
    wl3_phase_member_fight fight;
    wl3_phase_member_start start;
    wl3_phase_entry *e;
    reset("two-player presence: a guest the lobby read misses counts as present at the phase start");
    three_player_rules = 0;
    guests_present[0] = guests_present[1] = false;
    fight = judge_member(w.zone, 232);
    start = wl3_phase_start_member(fight);
    CHECK(fight.alive && fight.present && !fight.dead && start.start && !start.tick && !start.ended);
    fight = judge_member(w.zone, 1);
    CHECK(fight.alive && fight.present && wl3_phase_start_member(fight).start);
    scenario = "two-player presence: a downed guest the read misses still gets the downed tick";
    downed(2);
    fight = judge_member(w.zone, 232);
    start = wl3_phase_start_member(fight);
    CHECK(!fight.alive && fight.present && !fight.dead && start.tick && start.ended && !start.remove);
    three_player_rules = 1;
    reset("two-player presence: under the three-player rules the same guest is absent, with its character standing");
    guests_present[1] = false;
    fight = judge_member(w.zone, 232);
    CHECK(fight.alive && !fight.present && !wl3_phase_start_member(fight).start);
    reset("two-player presence: at the turn loop a guest the read misses isn't ended by disconnect");
    e = start_phase(0);
    CHECK(e && wl3_phase_running(&e->phase) && !wl3_phase_has_ended(&e->phase, 232));
    three_player_rules = 0;
    guests_present[1] = false;
    F(int, w.coroutine, LOOP_STATE) = 0;
    CHECK(wl3_combat_phase_turn_loop(w.coroutine) && wl3_phase_running(&e->phase) && !wl3_phase_has_ended(&e->phase, 232));
    scenario = "two-player presence: the same read under the three-player rules ends it";
    three_player_rules = 1;
    CHECK(wl3_combat_phase_turn_loop(w.coroutine) && wl3_phase_has_ended(&e->phase, 232));
    puts("PASS combat_phase two-player presence: under the two-player rules a guest counts as present whatever the lobby read says, at the phase start (a standing guest starts, a downed one gets its downed tick) and at the turn loop (no disconnect end); under the three-player rules the same read makes it absent");
}

static void guest_view(void) {
    wl3_phase p, later;
    wl3_phase_entry *e;
    reset("guest view: the guest's predicates follow the host's message");
    local = 232;
    found_zone = w.zone;
    original_answer = false;
    RET(0x7EEC64);
    CHECK(!local_detour(w.zone, METHOD));
    wl3_combat_phase_rpc_ran(w.zone, 0);
    CHECK(!hud_events.part_starts && !wl3_combat_phase_runs(w.zone));
    p = wl3_phase_begin(7, 2, 0, 7u, 0u, false);
    receive(HOST_CONNECTION, 41, &p);
    e = wl3_phase_book_find(&book, (uintptr_t)w.zone);
    CHECK(e && wl3_phase_running(&e->phase) && e->net_id == 41 && local_detour(w.zone, METHOD));
    CHECK(hud_events.part_starts && hud_events.own_start && hud_events.turn_events == (wl3_phase_bit(1) | wl3_phase_bit(232)));
    scenario = "guest view: a guest's zone isn't in combat as the host's is, and still has its phase";
    F(bool, w.zone, ZONE_IN_COMBAT) = false;
    CHECK(wl3_combat_phase_runs(w.zone));
    F(bool, w.zone, ZONE_IN_COMBAT) = true;
    scenario = "guest view: messages from another peer or for a fight not found here are dropped";
    later = p;
    later.stage = WL3_PHASE_OFF;
    receive(NULL, 41, &later);
    receive(HOST_CONNECTION, 99, &later);
    CHECK(wl3_combat_phase_runs(w.zone) && strstr(last_line, "not found here"));
    scenario = "guest view: the guest's end and the phase's end";
    later = p;
    later.ended = wl3_phase_bit(232);
    receive(HOST_CONNECTION, 41, &later);
    CHECK(hud_events.part_ends && !local_detour(w.zone, METHOD));
    later.stage = WL3_PHASE_OFF;
    receive(HOST_CONNECTION, 41, &later);
    original_answer = true;
    CHECK(!wl3_combat_phase_runs(w.zone) && local_detour(w.zone, METHOD));
    scenario = "guest view: the host ignores the message";
    local = 0;
    receive(HOST_CONNECTION, 41, &p);
    CHECK(!wl3_combat_phase_runs(w.zone));
    puts("PASS combat_phase guest view: a guest's predicates follow the host's message (its own option plays no part, and its zone needn't show inCombat); the RpcSelectNextGroup that arrives first is matched to the phase, so the guest's part starts once with the other members' turn events; a message from a peer other than the host, or for a fight not found here, is dropped; the guest's end and the phase's end follow the next messages; the host ignores the message");
}

static void stale_entries(void) {
    wl3_phase_entry *e;
    uint32_t id;
    reset("stale entries: a host fight out of combat answers with the base game, and its loop still ends the phase");
    e = start_phase(0);
    F(bool, w.zone, ZONE_IN_COMBAT) = false;
    CHECK(!wl3_combat_phase_runs(w.zone) && wl3_combat_phase_acting(w.zone, 1) == -1);
    sends = 0;
    F(int, w.coroutine, LOOP_STATE) = WL3_PHASE_STATE_HOST_WAIT;
    CHECK(wl3_combat_phase_turn_loop(w.coroutine) && !wl3_phase_running(&e->phase) && sends == 1 && last_wire[3] == WL3_PHASE_OFF);
    scenario = "stale entries: CleanupReferences drops the fight's phase, sends its end, and a new fight there starts afresh";
    reset(scenario);
    e = start_phase(0);
    id = e->phase.id;
    CHECK(wl3_combat_phase_runs_anywhere());
    features_active = 0;
    CHECK(!wl3_combat_phase_runs_anywhere());
    features_active = 1;
    sends = cleanup_calls = 0;
    cleanup_detour(w.zone, false, METHOD);
    CHECK(cleanup_calls == 1 && original_zone == w.zone && sends == 1 && last_wire[3] == WL3_PHASE_OFF);
    CHECK(forgotten == w.zone && !wl3_phase_book_find(&book, (uintptr_t)w.zone) && running_views == 0 && !wl3_combat_phase_runs_anywhere() &&
          logged("(the fight is cleaned up)"));
    F(int, w.zone, ZONE_ROUND) = 1;
    starts[1] = 0;
    e = start_phase(0);
    CHECK(e && e->phase.id != id && starts[1] == 1 && !logged("sent again"));
    scenario = "stale entries: a guest's CleanupReferences drops its view without sending";
    reset(scenario);
    local = 232;
    found_zone = w.zone;
    {
        wl3_phase p = wl3_phase_begin(7, 2, 0, 7u, 0u, false);
        receive(HOST_CONNECTION, 41, &p);
    }
    sends = 0;
    cleanup_detour(w.zone, false, METHOD);
    CHECK(sends == 0 && !wl3_combat_phase_runs(w.zone) && forgotten_calls == 1);
    puts("PASS combat_phase stale entries: on the host a fight that left combat answers with the base game while its turn loop still ends the phase; CombatZone.CleanupReferences drops a fight's phase (the host sends its end, and no phase runs on this peer after it), so a later fight at the same address starts its own; a guest drops its view without sending");
}

/* The command queue's seam: a fake queue's answers and the calls it gets. */
static struct { bool idle, defer; int ticks, running_ticks, forgets, defers, defer_faction; void *zone; uint32_t net_id; } queue_seen;
static bool fake_queue_idle(void *zone) {
    (void)zone;
    return queue_seen.idle;
}
static void fake_queue_tick(void *zone, const wl3_phase *p, uint32_t net_id) {
    ++queue_seen.ticks;
    queue_seen.running_ticks += p != NULL;
    queue_seen.zone = zone;
    queue_seen.net_id = net_id;
}
static void fake_queue_forget(void *zone) {
    ++queue_seen.forgets;
    queue_seen.zone = zone;
}
static bool fake_queue_defer(void *zone, int faction) {
    ++queue_seen.defers;
    queue_seen.defer_faction = faction;
    queue_seen.zone = zone;
    return queue_seen.defer;
}
static const wl3_phase_queue_ops fake_queue = {fake_queue_idle, fake_queue_tick, fake_queue_forget, fake_queue_defer};
static void queue_seam(void) {
    wl3_phase_entry *e;
    reset("queue seam: with no queue registered the phase proceeds once everyone has ended");
    CHECK(wl3_combat_phase_queue_idle(w.zone));
    memset(&queue_seen, 0, sizeof(queue_seen));
    wl3_combat_phase_set_queue(&fake_queue);
    scenario = "queue seam: each turn loop entry ticks the queue with the running phase and the fight's net id";
    e = start_phase(0);
    F(int, w.coroutine, LOOP_STATE) = WL3_PHASE_STATE_HOST_WAIT;
    CHECK(wl3_combat_phase_turn_loop(w.coroutine) && queue_seen.ticks == 1 && queue_seen.running_ticks == 1 && queue_seen.zone == w.zone &&
          queue_seen.net_id == 41);
    scenario = "queue seam: everyone ended but a command still runs: the switch goes back to the player wait";
    for (int i = 0; i < 3; ++i) CHECK(wl3_combat_phase_end_command(w.zone, factions[i], "cmd", end_stub, METHOD));
    queue_seen.idle = false;
    CHECK(!wl3_combat_phase_queue_idle(w.zone));
    F(int, w.coroutine, LOOP_STATE) = WL3_PHASE_STATE_SWITCH;
    CHECK(wl3_combat_phase_turn_loop(w.coroutine) && F(int, w.coroutine, LOOP_STATE) == WL3_PHASE_STATE_HOST_WAIT && wl3_phase_running(&e->phase));
    scenario = "queue seam: once the queue is idle the phase proceeds";
    queue_seen.idle = true;
    F(int, w.coroutine, LOOP_STATE) = WL3_PHASE_STATE_SWITCH;
    CHECK(wl3_combat_phase_turn_loop(w.coroutine) && !wl3_phase_running(&e->phase));
    scenario = "queue seam: after the phase the turn loop still ticks the queue, with no phase";
    queue_seen.running_ticks = 0;
    queue_seen.ticks = 0;
    F(int, w.coroutine, LOOP_STATE) = 0;
    CHECK(!wl3_combat_phase_turn_loop(w.coroutine) && queue_seen.ticks == 1 && queue_seen.running_ticks == 0 && queue_seen.zone == w.zone);
    scenario = "queue seam: the fight's cleanup makes the queue forget it";
    cleanup_detour(w.zone, false, METHOD);
    CHECK(queue_seen.forgets == 1 && queue_seen.zone == w.zone);
    wl3_combat_phase_set_queue(NULL);
    puts("PASS combat_phase queue seam: every turn loop entry ticks the queue (with the running phase or none), the switch after "
         "everyone ended waits for an idle queue, and the fight's cleanup makes it forget the fight");
}

/* End Turn for a member with commands: the queue keeps it, and its tick hands it back once they have run. */
static void deferred_end(void) {
    wl3_phase_entry *e;
    reset("deferred end: End Turn for a member the queue says has commands is withheld (deferred-member), its base end not run");
    memset(&queue_seen, 0, sizeof(queue_seen));
    wl3_combat_phase_set_queue(&fake_queue);
    e = start_phase(0);
    memset(&end_seen, 0, sizeof(end_seen));
    memset(&turnlog, 0, sizeof(turnlog));
    queue_seen.defer = true;
    sends = 0;
    CHECK(wl3_combat_phase_end_command(w.zone, 1, "guest-cmd", end_stub, METHOD));
    CHECK(end_seen.calls == 0 && wl3_phase_acting(&e->phase, 1) && queue_seen.defers == 1 && queue_seen.defer_faction == 1 && sends == 0);
    CHECK(turnlog.calls == 1 && turnlog.reason && !strcmp(turnlog.reason, "deferred-member") && !turnlog.member);
    CHECK(logged("guest-cmd request of faction 1 waits for its queued and running commands"));
    scenario = "deferred end: a second request is withheld the same way";
    CHECK(wl3_combat_phase_end_command(w.zone, 1, "guest-cmd", end_stub, METHOD) && end_seen.calls == 0 && queue_seen.defers == 2);
    scenario = "deferred end: once due it runs as the command would have, once";
    wl3_combat_phase_end_deferred(w.zone, 1, true);
    CHECK(end_seen.calls == 1 && end_seen.current == 1 && end_seen.wire_ended && wl3_phase_has_ended(&e->phase, 1) && turnlog.member);
    CHECK(logged("faction 1 ended (end-turn, guest-cmd") && sends == 1);
    wl3_combat_phase_end_deferred(w.zone, 1, true);
    CHECK(end_seen.calls == 1 && logged("faction 1's deferred End Turn is due but none is kept"));
    scenario = "deferred end: a member that has ended isn't asked about again";
    CHECK(wl3_combat_phase_end_command(w.zone, 1, "guest-cmd", end_stub, METHOD) && queue_seen.defers == 2 && end_seen.calls == 1);
    scenario = "deferred end: one the fight's cleanup dropped doesn't run in the next phase";
    CHECK(wl3_combat_phase_end_command(w.zone, 232, "guest-cmd", end_stub, METHOD) && queue_seen.defers == 3 && end_seen.calls == 1);
    cleanup_detour(w.zone, false, METHOD);
    e = start_phase(0);
    wl3_combat_phase_end_deferred(w.zone, 232, true);
    CHECK(end_seen.calls == 1 && e && wl3_phase_acting(&e->phase, 232));
    scenario = "deferred end: with the queue answering no, End Turn ends the member at once";
    queue_seen.defer = false;
    CHECK(wl3_combat_phase_end_command(w.zone, 232, "guest-cmd", end_stub, METHOD) && end_seen.calls == 2 && wl3_phase_has_ended(&e->phase, 232));
    wl3_combat_phase_set_queue(NULL);
    puts("PASS combat_phase deferred end: an End Turn the queue keeps is withheld (deferred-member) with no base end and no message, a "
         "repeat too; handed back it runs once as the command would have; nothing runs for an ended member or after the fight's "
         "cleanup; a queue that says no ends the member at once");
}

/* The production queue core behind the seam, the host's copy faked (a record runs until its member's done flag is set),
 * driven by the real turn loop. */
static struct { wl3_cq_queue q; bool done[2]; } real;
static bool real_done(int faction) { return real.done[faction == 1 ? 0 : 1]; }
static int real_queued_reason(void *ctx, const wl3_cq_record *r) {
    (void)ctx;
    return wl3_player_present(r->faction) ? 0 : WL3_CQ_R_LEFT;
}
static void real_observe(void *ctx, const wl3_cq_record *r, wl3_cq_obs *o) {
    (void)ctx;
    o->standing = true;
    o->action_state = WL3_CQ_ACTING_STATE;
    o->live = real_done(r->faction) ? 0u : 1u;
    o->talking = false;
    o->frame = -999;
}
static bool real_hold_listed(void *ctx, const wl3_cq_hold *h) {
    (void)ctx;
    (void)h;
    return false;
}
static bool real_free(void *ctx, const wl3_cq_record *r) {
    (void)ctx;
    (void)r;
    return true;
}
static int real_recheck(void *ctx, const wl3_cq_record *r) {
    (void)ctx;
    (void)r;
    return 0;
}
static bool real_acting(void *ctx, int faction, uint32_t *who) {
    (void)ctx;
    (void)faction;
    (void)who;
    return false;
}
static bool real_idle(void *zone) {
    (void)zone;
    return wl3_cq_idle(&real.q);
}
static void real_tick(void *zone, const wl3_phase *p, uint32_t net_id) {
    static wl3_cq_effects fx;
    const wl3_cq_facts facts = {NULL, real_queued_reason, real_observe, real_hold_listed, real_free, real_recheck, real_acting};
    (void)net_id;
    if (p) wl3_cq_tick(&real.q, p, 0, 100, &facts, &fx);
    else wl3_cq_retire(&real.q, &fx);
    for (unsigned i = 0; i < fx.n; ++i)
        if (fx.fx[i].kind == WL3_CQ_FX_END) wl3_combat_phase_end_deferred(zone, fx.fx[i].faction, fx.fx[i].why == WL3_CQ_END_DUE || fx.fx[i].why == WL3_CQ_END_UNSETTLED);
}
static void real_forget(void *zone) {
    (void)zone;
    memset(&real.q, 0, sizeof(real.q));
}
static bool real_defer(void *zone, int faction) {
    (void)zone;
    return wl3_cq_defer_end(&real.q, faction);
}
static const wl3_phase_queue_ops real_queue = {real_idle, real_tick, real_forget, real_defer};
static void real_command(const wl3_phase *p, int faction, uint32_t character) {
    wl3_cq_submit s;
    memset(&s, 0, sizeof(s));
    s.klass = WL3_CQ_ATTACK;
    s.faction = faction;
    s.character = character;
    s.guest = true;
    s.standing = s.is_free = s.room = true;
    CHECK(wl3_cq_admit(&real.q, p, &s).kind == WL3_CQ_RUN);
    wl3_cq_added(&real.q.rec[wl3_cq_find(&real.q, character)]);
}
static void loop_once(void) {
    F(int, w.coroutine, LOOP_STATE) = WL3_PHASE_STATE_HOST_WAIT;
    wl3_combat_phase_turn_loop(w.coroutine);
}
static void real_queue_end(void) {
    wl3_phase_entry *e;
    reset("real queue: End Turn for a member whose command runs waits in the queue (deferred-member), its base end not run");
    memset(&real, 0, sizeof(real));
    wl3_combat_phase_set_queue(&real_queue);
    e = start_phase(0);
    memset(&end_seen, 0, sizeof(end_seen));
    real_command(&e->phase, 1, 21);
    CHECK(wl3_combat_phase_end_command(w.zone, 1, "guest-cmd", end_stub, METHOD) && end_seen.calls == 0 && wl3_cq_ending(&real.q, 1));
    CHECK(wl3_phase_acting(&e->phase, 1) && logged("guest-cmd request of faction 1 waits for its queued and running commands"));
    scenario = "real queue: a repeat request waits the same way, and the turn loop's tick keeps it while the command runs";
    CHECK(wl3_combat_phase_end_command(w.zone, 1, "guest-cmd", end_stub, METHOD) && end_seen.calls == 0);
    loop_once();
    CHECK(end_seen.calls == 0 && wl3_phase_acting(&e->phase, 1) && wl3_cq_ending(&real.q, 1));
    scenario = "real queue: once the command has finished the tick runs the End Turn as it came, once";
    real.done[0] = true;
    loop_once();
    CHECK(end_seen.calls == 1 && end_seen.current == 1 && wl3_phase_has_ended(&e->phase, 1) && !wl3_cq_ending(&real.q, 1));
    CHECK(logged("faction 1 ended (end-turn, guest-cmd"));
    loop_once();
    CHECK(end_seen.calls == 1 && wl3_phase_has_ended(&e->phase, 1));
    scenario = "real queue: a member that disconnects while its End Turn waits ends by the disconnect; the wait is cancelled and the kept end dropped";
    real_command(&e->phase, 232, 31);
    CHECK(wl3_combat_phase_end_command(w.zone, 232, "guest-cmd", end_stub, METHOD) && end_seen.calls == 1 && wl3_cq_ending(&real.q, 232));
    guests_present[1] = false;
    loop_once();
    CHECK(wl3_phase_has_ended(&e->phase, 232) && end_seen.calls == 1 && !wl3_cq_ending(&real.q, 232) && logged("faction 232 ended (disconnect"));
    wl3_combat_phase_end_deferred(w.zone, 232, true);
    CHECK(end_seen.calls == 1 && logged("faction 232's deferred End Turn is due but none is kept"));
    real.done[1] = true;
    loop_once();
    CHECK(end_seen.calls == 1 && wl3_phase_has_ended(&e->phase, 232) && wl3_phase_acting(&e->phase, 0));
    wl3_combat_phase_set_queue(NULL);
    puts("PASS combat_phase real queue: with the production queue core behind the seam, End Turn for a member whose command runs "
         "waits (a repeat too) and the turn loop's tick runs its base end once the command has finished, once; a member that "
         "disconnects while its End Turn waits ends by the disconnect with no base end, and the cancelled wait drops the kept end");
}

static void hover_triggers(void) {
    wl3_phase_entry *e;
    wl3_phase p;
    uint32_t id = 5;
    reset("hover squares: a member's end reaches them with the member ended");
    e = start_phase(0);
    memset(&end_seen, 0, sizeof(end_seen));
    hover_views = hover_forgets = 0;
    CHECK(wl3_combat_phase_end_command(w.zone, 1, "guest-cmd", end_stub, METHOD));
    CHECK(hover_views >= 1 && hover_zone == w.zone && hover_running && wl3_phase_has_ended(&hover_view, 1) && !wl3_phase_has_ended(&hover_view, 232));
    scenario = "hover squares: the phase's view with its fight's network id, and the fight by that id";
    CHECK(wl3_combat_phase_view(w.zone, &id) == &e->phase && id == 41 && wl3_combat_phase_zone(41) == w.zone);
    CHECK(!wl3_combat_phase_view(w.other_zone, &id) && id == 0 && !wl3_combat_phase_zone(99) && !wl3_combat_phase_zone(0));
    CHECK(wl3_combat_phase_view(w.zone, NULL) == &e->phase);
    scenario = "the local player's turn: acting in the fight's phase, else the base game's answer";
    base_local_turn = false;
    CHECK(wl3_combat_phase_local_turn(w.zone) == 1);
    local = 1;
    base_local_turn = true;
    CHECK(wl3_combat_phase_local_turn(w.zone) == 0);
    local = 0;
    CHECK(wl3_combat_phase_local_turn(w.other_zone) == 1 && wl3_combat_phase_local_turn(NULL) == -1);
    base_local_turn = false;
    CHECK(wl3_combat_phase_local_turn(w.other_zone) == 0);
    scenario = "the local player's turn: -1 when the base call fails";
    local_turn_fails = true;
    CHECK(wl3_combat_phase_local_turn(w.other_zone) == -1 && wl3_combat_phase_local_turn(w.zone) == 1);
    local_turn_fails = false;
    scenario = "hover squares: the fight's cleanup reaches them with its network id, and its id no longer finds it";
    cleanup_detour(w.zone, false, METHOD);
    CHECK(hover_forgets == 1 && hover_zone == w.zone && hover_forget_id == 41 && !wl3_combat_phase_zone(41) && !wl3_combat_phase_view(w.zone, &id) &&
          id == 0);
    scenario = "hover squares: a guest's view of the phase's end reaches them with no phase running";
    reset(scenario);
    local = 232;
    found_zone = w.zone;
    p = wl3_phase_begin(7, 2, 0, 7u, 0u, false);
    receive(HOST_CONNECTION, 41, &p);
    CHECK(wl3_combat_phase_zone(41) == w.zone && hover_running);
    hover_views = 0;
    p.stage = WL3_PHASE_OFF;
    receive(HOST_CONNECTION, 41, &p);
    CHECK(hover_views == 1 && hover_zone == w.zone && !hover_running && !wl3_combat_phase_zone(41));
    puts("PASS combat_phase hover triggers: a member's end, the phase's end on a guest and the fight's cleanup (with its network "
         "id) reach the hover squares with the view that hides them; the view query gives the fight's network id and the fight "
         "query finds the fight by it while its phase runs; the local player's turn is the acting answer in a phase, else the "
         "base answer");
}

static struct { int calls, hud_calls_then; void *zone; uint32_t id; } start_seen;
static void start_observer_stub(void *zone, const wl3_phase *view) {
    ++start_seen.calls;
    start_seen.zone = zone;
    start_seen.id = view->id;
    start_seen.hud_calls_then = hud_calls;
}
static void start_observer_seam(void) {
    wl3_phase_entry *e;
    wl3_phase p;
    reset("phase start observer: the host's start reaches it once, before the HUD applies the phase");
    wl3_combat_phase_set_start_observer(start_observer_stub);
    memset(&start_seen, 0, sizeof(start_seen));
    e = start_phase(0);
    CHECK(e && start_seen.calls == 1 && start_seen.zone == w.zone && start_seen.id == e->phase.id && start_seen.hud_calls_then == 0 && hud_calls >= 1);
    scenario = "phase start observer: a member's end in that phase is no start";
    memset(&end_seen, 0, sizeof(end_seen));
    CHECK(wl3_combat_phase_end_command(w.zone, 1, "guest-cmd", end_stub, METHOD) && start_seen.calls == 1);
    reset("phase start observer: on a guest the message's first view of a phase is a start; its repeat, the RPC and the phase's end aren't");
    local = 232;
    found_zone = w.zone;
    memset(&start_seen, 0, sizeof(start_seen));
    p = wl3_phase_begin(7, 2, 0, 7u, 0u, false);
    receive(HOST_CONNECTION, 41, &p);
    CHECK(start_seen.calls == 1 && start_seen.zone == w.zone && start_seen.id == 7 && start_seen.hud_calls_then == 0);
    receive(HOST_CONNECTION, 41, &p);
    wl3_combat_phase_rpc_ran(w.zone, 0);
    CHECK(start_seen.calls == 1);
    p = wl3_phase_begin(8, 3, 0, 7u, 0u, false);
    receive(HOST_CONNECTION, 41, &p);
    CHECK(start_seen.calls == 2 && start_seen.id == 8);
    p.stage = WL3_PHASE_OFF;
    receive(HOST_CONNECTION, 41, &p);
    CHECK(start_seen.calls == 2);
    reset("phase start observer: on the host, a phase it isn't a member of (a toggle on after its own turn) is a start too");
    wl3_combat_phase_set_start_observer(start_observer_stub);
    memset(&start_seen, 0, sizeof(start_seen));
    set_order(0, 1, 232);
    w.order_items.value[3] = ENEMY;
    w.order.size = 4;
    start_detour(w.zone, 0, false, METHOD);
    CHECK(start_seen.calls == 0);
    e = start_phase(1);
    CHECK(e && !wl3_phase_member(&e->phase, 0) && start_seen.calls == 1 && start_seen.id == e->phase.id);
    reset("phase start observer: on a guest that isn't a member, the message's first view is a start");
    local = 232;
    found_zone = w.zone;
    memset(&start_seen, 0, sizeof(start_seen));
    p = wl3_phase_begin(9, 2, 0, wl3_phase_bit(0) | wl3_phase_bit(1), 0u, false);
    receive(HOST_CONNECTION, 41, &p);
    CHECK(start_seen.calls == 1 && start_seen.id == 9);
    reset("phase start observer: on a guest the turn's RPC first, then the message (the host's send order): one start, at the message");
    local = 1;
    found_zone = w.zone;
    memset(&start_seen, 0, sizeof(start_seen));
    wl3_combat_phase_rpc_ran(w.zone, 0);
    CHECK(start_seen.calls == 0);
    p = wl3_phase_begin(10, 2, 0, 7u, 0u, false);
    receive(HOST_CONNECTION, 41, &p);
    CHECK(start_seen.calls == 1 && start_seen.id == 10);
    wl3_combat_phase_rpc_ran(w.zone, 0);
    CHECK(start_seen.calls == 1);
    reset("phase start observer: with none set a start runs as before");
    wl3_combat_phase_set_start_observer(NULL);
    memset(&start_seen, 0, sizeof(start_seen));
    CHECK(start_phase(0) && start_seen.calls == 0 && hud_calls >= 1);
    puts("PASS combat_phase start observer: the host's start and a guest's first view of a phase reach it once, before the HUD, also on a "
         "peer that isn't a member and on a guest that ran the turn's RPC first; a member's end, a repeated message, the RPC and the "
         "phase's end don't");
}

static struct { int calls; void *zone; } switch_seen;
static void switch_observer_stub(void *zone) {
    ++switch_seen.calls;
    switch_seen.zone = zone;
}
static void switch_observer_seam(void) {
    wl3_phase p;
    reset("turn switch observer: on the host each turn start reaches it once, its own RPC doesn't");
    wl3_combat_phase_set_switch_observer(switch_observer_stub);
    memset(&switch_seen, 0, sizeof(switch_seen));
    start_detour(w.zone, 1, false, METHOD);
    CHECK(switch_seen.calls == 1 && switch_seen.zone == w.zone);
    wl3_combat_phase_rpc_ran(w.zone, 1);
    CHECK(switch_seen.calls == 1);
    CHECK(start_phase(0) && switch_seen.calls == 2);
    reset("turn switch observer: on a guest each RPC reaches it once, the phase message doesn't");
    local = 232;
    found_zone = w.zone;
    memset(&switch_seen, 0, sizeof(switch_seen));
    wl3_combat_phase_rpc_ran(w.zone, 0);
    CHECK(switch_seen.calls == 1 && switch_seen.zone == w.zone);
    p = wl3_phase_begin(11, 2, 0, 7u, 0u, false);
    receive(HOST_CONNECTION, 41, &p);
    CHECK(switch_seen.calls == 1);
    wl3_combat_phase_rpc_ran(w.zone, 0);
    CHECK(switch_seen.calls == 2);
    reset("turn switch observer: with combat_phase off, or none set, nothing reaches it");
    memset(&switch_seen, 0, sizeof(switch_seen));
    features_active = 0;
    start_detour(w.zone, 1, false, METHOD);
    local = 1;
    wl3_combat_phase_rpc_ran(w.zone, 0);
    features_active = 1;
    CHECK(switch_seen.calls == 0);
    wl3_combat_phase_set_switch_observer(NULL);
    wl3_combat_phase_rpc_ran(w.zone, 0);
    local = 0;
    start_detour(w.zone, 1, false, METHOD);
    CHECK(switch_seen.calls == 0);
    puts("PASS combat_phase turn switch observer: the host's turn start (a phase's too) and a guest's RpcSelectNextGroup reach it "
         "once each; the host's own RPC and the phase message don't, nor anything with combat_phase off");
}

static void merge_round(void) {
    wl3_phase_entry *e;
    reset("a merge in round 1: the phase of the two players in the fight");
    F(int, w.zone, ZONE_ROUND) = 1;
    set_order(1, 0, ENEMY);
    w.order.size = 3;
    e = start_phase(1);
    CHECK(e && e->phase.members == (wl3_phase_bit(0) | wl3_phase_bit(1)));
    CHECK(wl3_combat_phase_end_command(w.zone, 1, "guest-cmd", end_stub, METHOD) && wl3_combat_phase_end_command(w.zone, 0, "host-cmd", end_stub, METHOD));
    F(int, w.coroutine, LOOP_STATE) = WL3_PHASE_STATE_SWITCH;
    CHECK(wl3_combat_phase_turn_loop(w.coroutine) && !wl3_phase_running(&e->phase));
    scenario = "a merge in round 1: the merged player's turn next is its own";
    set_order(0, 1, 232);
    w.order_items.value[3] = ENEMY;
    w.order.size = 4;
    memset(starts, 0, sizeof(starts));
    original_calls = 0;
    start_detour(w.zone, 232, false, METHOD);
    CHECK(original_calls == 1 && !wl3_combat_phase_runs(w.zone) && starts[0] == 0 && starts[1] == 0);
    CHECK(logged("faction 232's turn in round 1 is its own") && logged("0,1 already had theirs this round"));
    scenario = "a merge in round 1: a turn the base game gives again in the round is that player's own too";
    log_used = 0;
    log_text[0] = 0;
    original_calls = 0;
    start_detour(w.zone, 0, false, METHOD);
    CHECK(original_calls == 1 && !wl3_combat_phase_runs(w.zone) && starts[1] == 0 && starts[2] == 0);
    CHECK(logged("faction 0's turn in round 1 is its own") && logged("1,232 already had theirs this round"));
    scenario = "a merge in round 1: the next round's phase has every player";
    F(int, w.zone, ZONE_ROUND) = 2;
    e = start_phase(0);
    CHECK(e && wl3_phase_running(&e->phase) && e->phase.members == 7u && starts[1] == 1 && starts[2] == 1);
    puts("PASS combat_phase merge round: after a merge in round 1 puts another player after those that had their turn, that player's turn is its own, as in the base game, and the next round's phase has every player");
}
static void toggle_round_one(void) {
    wl3_phase_entry *e;
    reset("a toggle on in round 1 after the host's own turn: the host isn't a member again this round");
    F(int, w.zone, ZONE_ROUND) = 1;
    set_order(0, 1, 232);
    w.order_items.value[3] = ENEMY;
    w.order.size = 4;
    original_calls = 0;
    start_detour(w.zone, 0, false, METHOD);
    CHECK(original_calls == 1 && !wl3_combat_phase_runs(w.zone));
    e = start_phase(1);
    CHECK(e && wl3_phase_running(&e->phase) && e->phase.members == (wl3_phase_bit(1) | wl3_phase_bit(232)));
    CHECK(starts[0] == 0 && starts[2] == 1);
    scenario = "a toggle on in round 1: the next round's phase has every player";
    F(int, w.zone, ZONE_ROUND) = 2;
    memset(starts, 0, sizeof(starts));
    e = start_phase(0);
    CHECK(e && wl3_phase_running(&e->phase) && e->phase.members == 7u && starts[1] == 1 && starts[2] == 1);
    puts("PASS combat_phase toggle round one: the host records each player turn's start also with the option off, so a toggle on later in round 1 "
         "doesn't make a player that had its turn a member again; the next round's phase has every player");
}
/* The option needs the queue's and the end-of-move correction's transports: without either, a phase would run on a
 * failed site. */
static bool depends_on(const wl3_feature *f, const char *name) {
    for (size_t i = 0; i < f->dependency_count; ++i)
        if (!strcmp(f->dependencies[i], name)) return true;
    return false;
}
static void transport_dependencies(void) {
    scenario = "combat_phase_3p depends on combat_queue_3p and combat_move_sync_3p";
    CHECK(combat_phase_3p.dependencies == transport_deps && depends_on(&combat_phase_3p, "combat_queue_3p") &&
          depends_on(&combat_phase_3p, "combat_move_sync_3p") && depends_on(&combat_phase_3p, "combat_phase"));
    puts("PASS combat_phase transport dependencies: combat_phase_3p needs combat_queue_3p and combat_move_sync_3p");
}
static void early_move_range(void) {
    reset("before the fight's first turn: Pc.ShowMovementRange's call reads false, with no phase");
    F(bool, w.zone, ZONE_FIRST_ROUND) = false;
    original_answer = true;
    caller_rva = SHOW_RANGE_RETURN;
    original_calls = 0;
    CHECK(!local_detour(w.zone, METHOD) && original_calls == 1);
    scenario = "before the fight's first turn: every other caller gets the base answer";
    caller_rva = SHOW_RANGE_RETURN + 4u;
    CHECK(local_detour(w.zone, METHOD));
    scenario = "before the fight's first turn: a base answer of false stays false";
    caller_rva = SHOW_RANGE_RETURN;
    original_answer = false;
    CHECK(!local_detour(w.zone, METHOD));
    reset("once the fight's first turn has started: the base answer");
    original_answer = true;
    caller_rva = SHOW_RANGE_RETURN;
    CHECK(local_detour(w.zone, METHOD));
    reset("the early move range: the debug line is capped, the answer isn't");
    F(bool, w.zone, ZONE_FIRST_ROUND) = false;
    original_answer = true;
    caller_rva = SHOW_RANGE_RETURN;
    early_ranges = EARLY_RANGE_LINES - 1u;
    CHECK(!local_detour(w.zone, METHOD) && !local_detour(w.zone, METHOD) && early_ranges == EARLY_RANGE_LINES);
    early_ranges = 0;
    reset("before the fight's first turn, with the feature off: the base answer");
    F(bool, w.zone, ZONE_FIRST_ROUND) = false;
    original_answer = true;
    caller_rva = SHOW_RANGE_RETURN;
    features_active = 0;
    CHECK(local_detour(w.zone, METHOD));
    features_active = 1;
    caller_rva = 0;
    {
        const wl3_phase_caller *row = wl3_phase_caller_returning(WL3_PHASE_TARGET_LOCAL, SHOW_RANGE_RETURN);
        scenario = "the early move range's call is the caller table's Pc.ShowMovementRange row";
        CHECK(row && row->rva == SHOW_RANGE_RETURN - 5u && row->kind == WL3_PHASE_SITE_CALL && !strcmp(row->where, "Pc.ShowMovementRange"));
    }
    puts("PASS combat_phase early move range: before a fight's first turn switch (firstRoundStarted false) the host's "
         "Pc.ShowMovementRange call of IsLocalPlayersTurn reads false (no phase running); every other caller, every call once "
         "the first turn has started, and every call with the feature off, gets the base answer");
}
static void downed_tick_line(void) {
    static unsigned char game[0x100];
    static fake_list game_pcs;
    static fake_array game_pcs_items;
    reset("downed tick line: the character's state is read before the tick");
    downed(1);
    tick_kills = true;
    start_phase(0);
    CHECK(tick_count == 1 && logged("1 of its characters in downedPcs: netId 101 state 1 turns 0->1\n") && F(unsigned char, w.mob[1], MOB_STATE) == 2);
    reset("downed tick line: a tick that fails is named");
    downed(1);
    tick_fails = true;
    start_phase(0);
    CHECK(tick_count == 1 && logged("1 of its characters in downedPcs: netId 101 state 1 turns 0->0 (the call failed)\n"));
    reset("downed tick line: with none in downedPcs, Game.pcs says where the faction's characters are");
    incapacitated(2);
    memset(game, 0, sizeof(game));
    memset(&game_pcs, 0, sizeof(game_pcs));
    memset(&game_pcs_items, 0, sizeof(game_pcs_items));
    F(void *, game, GAME_PCS) = &game_pcs;
    game_pcs.items = &game_pcs_items;
    game_pcs_items.length = 8;
    F(int, w.mob[4], MOB_FACTION) = 232;
    F(void *, w.mob[4], MOB_ZONE) = w.other_zone;
    for (int i = 0; i < 5; ++i) game_pcs_items.element[game_pcs.size++] = i == 3 ? NULL : w.mob[i];
    game_singleton = game;
    start_phase(0);
    CHECK(tick_count == 0 && logged("0 of its characters in downedPcs; Game.pcs has netId 102 state 3 in this fight, netId 104 state 0 in another fight\n"));
    reset("downed tick line: with none in downedPcs and none in Game.pcs, nothing more");
    incapacitated(2);
    memset(&game_pcs, 0, sizeof(game_pcs));
    F(void *, game, GAME_PCS) = &game_pcs;
    game_singleton = game;
    start_phase(0);
    CHECK(logged("faction 232's downed tick at the phase start") && logged("0 of its characters in downedPcs\n"));
    puts("PASS combat_phase downed tick line: each downed character is named by netId with its state before the tick and its "
         "TurnsUnconscious before and after (0->1 for an Unconscious one), a failed tick is named, and with none in downedPcs the "
         "line gives each of the faction's characters in Game.pcs with its state and fight");
}
static RUNTIME_FUNCTION runtime_function, predicate_function;
static const void *runtime_code, *predicate_code;
static PRUNTIME_FUNCTION NTAPI fake_lookup(DWORD64 pc, PDWORD64 base, PUNWIND_HISTORY_TABLE history) {
    (void)history;
    *base = IMAGE_BASE;
    if (pc == (DWORD64)(uintptr_t)runtime_code) return &runtime_function;
    if (pc == (DWORD64)(uintptr_t)predicate_code) return &predicate_function;
    return NULL;
}
static void runtime_invoke(void) {
    unsigned char code[64];
    int32_t rel = 0x100;
    void *method[2] = {NULL, NULL}; /* MethodInfo: methodPointer, invoker_method */
    const MethodInfo *with_invoker[4], *none[4] = {NULL, NULL, NULL, NULL};
    /* GameAssembly's pdata entry for Runtime::Invoke, which the GetCurrentMob read returns into at 0x2B9CA9 */
    runtime_function.BeginAddress = 0x2B9C20;
    runtime_function.EndAddress = 0x2B9CEC;
    predicate_function.BeginAddress = 0x2B9E00;
    predicate_function.EndAddress = 0x2B9E40;
    predicate_code = (const void *)(IMAGE_BASE + 0x2B9E10);
    method[1] = (void *)predicate_code;
    with_invoker[0] = with_invoker[1] = with_invoker[3] = (const MethodInfo *)(void *)method;
    with_invoker[2] = NULL;
    reset("runtime invoke: il2cpp_runtime_invoke's jump gives Runtime::Invoke");
    memset(code, 0xcc, sizeof(code));
    memcpy(code, runtime_invoke_expected, sizeof(runtime_invoke_expected));
    memcpy(code + sizeof(runtime_invoke_expected), &rel, sizeof(rel));
    CHECK(runtime_invoke_body(code) == code + sizeof(runtime_invoke_expected) + 4 + 0x100);
    code[3] = 0x10;
    CHECK(runtime_invoke_body(code) == NULL && runtime_invoke_body(NULL) == NULL);
    code[3] = runtime_invoke_expected[3];
    runtime_code = runtime_invoke_body(code);
    scenario = "runtime invoke: registered with its pdata bounds, counted apart from the predicates' invokers";
    start_phase(0);
    caller_rva = 0;
    CHECK(!from_invoker(0x2B9CA9));
    note_invokers(with_invoker, 4, code, fake_lookup);
    CHECK(invoker_count == 2 && predicate_invokers == 1 && runtime_invoke_found && !logged("weren't found") && !logged("wasn't found"));
    CHECK(from_invoker(0x2B9CA9) && from_invoker(0x2B9C20) && from_invoker(0x2B9CEB) && !from_invoker(0x2B9CEC) && !from_invoker(0x2B9C1F));
    CHECK(from_invoker(0x2B9E00) && !from_invoker(0x2B9E40));
    scenario = "runtime invoke: a GetCurrentMob read returning into it keeps the base answer without a line";
    log_used = 0;
    log_text[0] = 0;
    caller_rva = 0x2B9CA9;
    {
        void *mob;
        CHECK(!wl3_combat_phase_current_mob(w.zone, (void *)1, &mob) && !logged("unclassified"));
    }
    caller_rva = 0x2B9CEC;
    {
        void *mob;
        CHECK(!wl3_combat_phase_current_mob(w.zone, (void *)1, &mob) && logged("unclassified"));
    }
    reset("runtime invoke: the predicates' warning still fires when only Runtime::Invoke is found");
    note_invokers(none, 4, code, fake_lookup);
    CHECK(predicate_invokers == 0 && runtime_invoke_found && from_invoker(0x2B9CA9) && logged("the predicates' invokers weren't found"));
    CHECK(!logged("wasn't found"));
    reset("runtime invoke: an export that isn't the expected jump is warned about and adds nothing");
    code[3] = 0x10;
    note_invokers(with_invoker, 4, code, fake_lookup);
    CHECK(predicate_invokers == 1 && !runtime_invoke_found && !from_invoker(0x2B9CA9) && logged("Runtime::Invoke wasn't found through il2cpp_runtime_invoke's jump"));
    CHECK(!logged("weren't found"));
    reset("runtime invoke: a lookup that finds no function adds nothing");
    code[3] = runtime_invoke_expected[3];
    runtime_code = NULL;
    note_invokers(none, 4, code, fake_lookup);
    CHECK(invoker_count == 0 && !runtime_invoke_found && logged("weren't found") && logged("wasn't found"));
    caller_rva = 0;
    puts("PASS combat_phase runtime invoke: Runtime::Invoke is found through il2cpp_runtime_invoke's jump (its bytes checked) and "
         "registered with its pdata bounds (0x2B9C20-0x2B9CEC), apart from the predicates' invokers, so either missing is warned about "
         "on its own; the mod's GetCurrentMob reads that return into it keep the base answer without a line");
}

int main(void) {
    setvbuf(stdout, NULL, _IONBF, 0);
    install_originals();
    off_path();
    hooks_match_rows();
    phase_start();
    predicates();
    gates_by_row();
    own_preview();
    member_ends();
    deaths();
    turn_loop();
    merges();
    allies_first();
    guest_allies_end();
    nobody_to_act();
    two_player_presence();
    guest_view();
    stale_entries();
    hover_triggers();
    start_observer_seam();
    switch_observer_seam();
    queue_seam();
    deferred_end();
    real_queue_end();
    merge_round();
    toggle_round_one();
    runtime_invoke();
    downed_tick_line();
    early_move_range();
    transport_dependencies();
    printf("PASS combat_phase_runtime (%d checks)\n", checks);
    return 0;
}
