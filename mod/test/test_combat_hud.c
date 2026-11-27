/* combat_hud.c's turn banner paths on fake banner objects: a member's turn start or repaint, and RpcSelectNextGroup's
 * hook handing the RPC to combat_phase on every peer. Never runs game code. */
#include "../src/features/combat_hud.c"
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>

static const char *scenario;
static int checks;
/* Through a pointer, so a check the compiler can prove false doesn't make the rest of the test unreachable code. */
static void (*volatile stop)(int) = exit;
#define CHECK(expr) do { ++checks; if (!(expr)) { printf("FAIL combat_hud %s: %s (line %d)\n", scenario, #expr, __LINE__); stop(1); } } while (0)

#define METHOD ((const MethodInfo *)(uintptr_t)0x91)
#define FIND_ALL ((const MethodInfo *)(uintptr_t)0xF1D)
#define REFRESH ((const MethodInfo *)(uintptr_t)0xF546F0)
#define POPULATE ((const MethodInfo *)(uintptr_t)0xF53A80)
#define STARTED_TURN ((const MethodInfo *)(uintptr_t)0xF54210)
#define EV_FACTION 0x10u
#define EV_HATES 0x14u
static int active = 1, local = 0, logs;
int wl3_feature_active(const wl3_feature *f) { (void)f; return active; }
void wl3_log(const char *fmt, ...) { (void)fmt; ++logs; }
void wl3_debug(const char *fmt, ...) { (void)fmt; }
int wl3_local_faction(void) { return local; }
bool wl3_is_player_faction(int f) { return f == 0 || f == 1 || f == 232; }
Il2CppClass *wl3_class(const char *ns, const char *name) { (void)ns; (void)name; return NULL; }
const MethodInfo *wl3_ui_method_rva(Il2CppClass *k, const char *name, DWORD rva) { (void)k; (void)name; (void)rva; return NULL; }
const MethodInfo *wl3_method(Il2CppClass *k, const char *name, int argc) { (void)k; (void)name; (void)argc; return NULL; }
FARPROC wl3_il2cpp_export(const char *name) { (void)name; return NULL; }
ptrdiff_t wl3_field_offset(Il2CppClass *c, const char *name) { (void)c; (void)name; return -1; }

/* ---- banners ---- */
typedef struct { unsigned char head[0x18]; size_t length; void *element[4]; } fake_array;
static unsigned char started_class_object[8], banner_class_object[8], input[0x80];
static unsigned char started[3][0x80], banner[0x40];
static fake_array started_array, banner_array;
static const void *type_of(Il2CppClass *k) { return k; }
static void *object_of(const void *type) { return (void *)type; }
static struct { const MethodInfo *m; void *object; int faction; bool hate; } calls[32];
static unsigned char event_object[0x40], fight_zone[0x100], other_zone[0x100], pc[0x200], combat_manager[0x40];
static int fights = 1;
static bool in_fight = true, take = true, shown[3] = {true, true, true};
static int ncalls, aplog_calls, rpc_calls, rpc_leader = -9, select_calls, turn_start_calls;
static void *rpc_zone;
int wl3_ui_invoke_checked(const MethodInfo *m, void *o, void **args, void **out) {
    if (out) *out = NULL;
    if (m == FIND_ALL) {
        *out = args[0] == started_class_object ? (void *)&started_array : args[0] == banner_class_object ? (void *)&banner_array : NULL;
        return 1;
    }
    if (m == STARTED_TURN && take) F(int, o, STARTED_FACTION) = F(int, args[0], EV_FACTION);
    if (ncalls < 32) {
        calls[ncalls].m = m;
        calls[ncalls].object = o;
        calls[ncalls].faction = m == POPULATE ? *(int *)args[0] : m == STARTED_TURN ? F(int, args[0], EV_FACTION) : -1;
        calls[ncalls].hate = m == POPULATE ? *(bool *)args[1] : m == STARTED_TURN && F(bool, args[0], EV_HATES);
        ++ncalls;
    }
    return 1;
}
void *wl3_ui_singleton(const char *ns, const char *type) { (void)ns; return !strcmp(type, "CombatManager") ? combat_manager : input; }
int wl3_ui_read(void *o, const char *field, void *out) {
    if (o != combat_manager || strcmp(field, "combatZoneCount")) return 0;
    *(int *)out = fights;
    return 1;
}
int wl3_ui_alive(void *o) { return o != NULL; }
void *wl3_ui_call(void *o, const char *name, int argc, void **args) {
    (void)argc;
    if (!strcmp(name, "FactionIsInCombat")) return o == fight_zone && *(int *)args[0] == local ? &in_fight : NULL;
    if (!strcmp(name, "get_gameObject")) return o;
    if (!strcmp(name, "get_activeSelf")) {
        for (int i = 0; i < 3; ++i)
            if (o == started[i]) return &shown[i];
    }
    return NULL;
}
void *wl3_ui_unbox(void *o) { return o; }
void wl3_combat_aplog_group(void *zone, int incoming, bool first) { (void)zone; (void)incoming; (void)first; ++aplog_calls; }
void wl3_cel_turn_started(void *zone) { (void)zone; ++turn_start_calls; }
void wl3_combat_phase_rpc_ran(void *zone, int leader) { rpc_zone = zone; rpc_leader = leader; ++rpc_calls; }
static void select_stub(void *zone, int incoming, bool first, const MethodInfo *m) { (void)zone; (void)incoming; (void)first; (void)m; ++select_calls; }

static void build(void) {
    memset(started, 0, sizeof(started));
    F(int, started[0], STARTED_FACTION) = 4;
    F(bool, started[0], STARTED_HATES) = true;
    started_array.length = 3;
    started_array.element[0] = started[0];
    started_array.element[1] = started[1];
    started_array.element[2] = started[2];
    banner_array.length = 1;
    banner_array.element[0] = banner;
    started_class = (Il2CppClass *)started_class_object;
    banner_class = (Il2CppClass *)banner_class_object;
    populate_m = POPULATE;
    refresh_m = REFRESH;
    find_all_m = FIND_ALL;
    started_turn_m = STARTED_TURN;
    memset(event_object, 0, sizeof(event_object));
    F(int, event_object, EV_FACTION) = 232;
    F(void *, input, INPUT_SELECTED) = pc;
    F(void *, pc, MOB_ZONE) = fight_zone;
    fights = 1;
    in_fight = take = true;
    for (int i = 0; i < 3; ++i) shown[i] = true;
    current_faction_m = (const MethodInfo *)(uintptr_t)0x836DB0;
    class_type = type_of;
    type_object = object_of;
    banner_ready = 1;
    select_original = select_stub;
}
static void reset(const char *name) {
    scenario = name;
    ncalls = aplog_calls = rpc_calls = select_calls = turn_start_calls = 0;
    rpc_leader = -9;
    rpc_zone = NULL;
    active = 1;
    build();
}
static int count(const MethodInfo *m, void *object) {
    int n = 0;
    for (int i = 0; i < ncalls; ++i) n += calls[i].m == m && calls[i].object == object;
    return n;
}

static void show_turn(void) {
    reset("show turn, after the allies: every banner plays the member's turn start with the event, the other variant is populated");
    wl3_combat_hud_show_turn(fight_zone, 232, true, event_object);
    for (int i = 0; i < 3; ++i) CHECK(count(STARTED_TURN, started[i]) == 1 && count(REFRESH, started[i]) == 0);
    for (int i = 0; i < ncalls; ++i)
        if (calls[i].m == STARTED_TURN) CHECK(calls[i].faction == 232 && !calls[i].hate);
    CHECK(count(POPULATE, banner) == 1 && calls[ncalls - 1].faction == 232 && !calls[ncalls - 1].hate);
    reset("show turn, after the allies, two fights with this player in the event's: played");
    fights = 2;
    in_fight = true;
    wl3_combat_hud_show_turn(fight_zone, 232, true, event_object);
    CHECK(count(STARTED_TURN, started[0]) == 1 && count(REFRESH, started[0]) == 0);
    reset("show turn, after the allies, two fights on a guest's peer: the fight is asked about the guest's faction");
    fights = 2;
    local = 1;
    F(int, event_object, EV_FACTION) = 1;
    wl3_combat_hud_show_turn(fight_zone, 1, true, event_object);
    CHECK(count(STARTED_TURN, started[0]) == 1 && count(REFRESH, started[0]) == 0);
    local = 0;
    reset("show turn, after the allies, the selected character in another fight: declined, so repainted");
    F(void *, pc, MOB_ZONE) = other_zone;
    wl3_combat_hud_show_turn(fight_zone, 232, true, event_object);
    for (int i = 0; i < 3; ++i) CHECK(count(STARTED_TURN, started[i]) == 0 && count(REFRESH, started[i]) == 1 && F(int, started[i], STARTED_FACTION) == 232);
    reset("show turn, after the allies, two fights and this player not in the event's: declined, so repainted");
    fights = 2;
    in_fight = false;
    wl3_combat_hud_show_turn(fight_zone, 232, true, event_object);
    CHECK(count(STARTED_TURN, started[0]) == 0 && count(REFRESH, started[0]) == 1);
    reset("show turn, after the allies, no banner took the turn start: repainted");
    take = false;
    wl3_combat_hud_show_turn(fight_zone, 232, true, event_object);
    CHECK(count(STARTED_TURN, started[0]) == 1 && count(REFRESH, started[0]) == 1 && F(int, started[0], STARTED_FACTION) == 232);
    reset("show turn, after the allies, a banner already on this faction that doesn't take the turn start doesn't count: repainted");
    take = false;
    for (int i = 0; i < 3; ++i) F(int, started[i], STARTED_FACTION) = 232;
    wl3_combat_hud_show_turn(fight_zone, 232, true, event_object);
    CHECK(count(STARTED_TURN, started[0]) == 1 && count(REFRESH, started[0]) == 1);
    reset("show turn, after the allies, an inactive banner doesn't count: repainted");
    for (int i = 0; i < 3; ++i) shown[i] = false;
    wl3_combat_hud_show_turn(fight_zone, 232, true, event_object);
    CHECK(count(REFRESH, started[0]) == 1);
    reset("show turn at a part start the leader's turn start presents: repainted, no second turn start");
    wl3_combat_hud_show_turn(fight_zone, 232, false, event_object);
    for (int i = 0; i < 3; ++i) CHECK(count(STARTED_TURN, started[i]) == 0 && F(int, started[i], STARTED_FACTION) == 232 && !F(bool, started[i], STARTED_HATES) && count(REFRESH, started[i]) == 1);
    CHECK(count(POPULATE, banner) == 1);
    reset("show turn with no event or no turn start method: repainted");
    wl3_combat_hud_show_turn(fight_zone, 232, true, NULL);
    CHECK(count(STARTED_TURN, started[0]) == 0 && count(REFRESH, started[0]) == 1);
    reset("show turn: off with the feature or the banner methods");
    active = 0;
    wl3_combat_hud_show_turn(fight_zone, 232, true, event_object);
    active = 1;
    banner_ready = 0;
    wl3_combat_hud_show_turn(fight_zone, 232, true, event_object);
    wl3_combat_hud_show_turn(NULL, 232, true, event_object);
    CHECK(ncalls == 0 && F(int, started[0], STARTED_FACTION) == 4);
    puts("PASS combat_hud show turn: after the allies, a member's turn plays every turn banner's turn start with the event when the banner "
         "would present it (the selected character in that fight, and with two fights this player in it) and a banner took the faction and is "
         "active; otherwise, and at a part start the leader's turn start presents, the banner is repainted with the member's faction; nothing "
         "without the feature, the banner methods or a zone");
}
static void rpc_seam(void) {
    unsigned char zone[0x100];
    memset(zone, 0, sizeof(zone));
    reset("RpcSelectNextGroup: the original runs and combat_phase hears of every RPC, the option on or off");
    local = 0;
    select_detour(zone, 1, true, METHOD);
    CHECK(select_calls == 1 && aplog_calls == 1 && rpc_calls == 1 && rpc_zone == zone && rpc_leader == 1 && turn_start_calls == 1);
    reset("RpcSelectNextGroup: no zone, no seam");
    select_detour(NULL, 1, false, METHOD);
    CHECK(select_calls == 1 && rpc_calls == 0);
    reset("RpcSelectNextGroup: the feature off, no seam");
    active = 0;
    select_detour(zone, 1, false, METHOD);
    CHECK(select_calls == 1 && rpc_calls == 0);
    puts("PASS combat_hud RpcSelectNextGroup: after the original, the group log and combat_endlog's turn start, every RPC with a zone reaches combat_phase's seam (which decides on its own whether a phase runs); none without a zone or with the feature off");
}

int main(void) {
    show_turn();
    rpc_seam();
    printf("PASS combat_hud (%d checks)\n", checks);
    return 0;
}
