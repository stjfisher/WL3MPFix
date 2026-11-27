/* combat_car.c's Kodiak hand-over (wl3_combat_car_hand_over) on fake objects: the car is selected for a host turn with
 * nobody of the host's selected in this fight, and its turn is ended when the host is in the middle of its own turn in
 * another fight, judged by the shared player phase where one runs there. Never runs game code. */
#include "../src/features/combat_car.c"
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>

static const char *scenario;
static int checks;
/* Through a pointer, so a check the compiler can prove false doesn't make the rest of the test unreachable code. */
static void (*volatile stop)(int) = exit;
#define CHECK(expr) do { ++checks; if (!(expr)) { printf("FAIL combat_car %s: %s (line %d)\n", scenario, #expr, __LINE__); stop(1); } } while (0)

#define SET_SELECTED ((const MethodInfo *)(uintptr_t)0xBD7D80)
#define SNAP ((const MethodInfo *)(uintptr_t)0xFFA250)
#define END_TURN ((const MethodInfo *)(uintptr_t)0xC1DE30)
static int local = 0, phase_acting = -1, selects, snaps, ends;
static unsigned char game_object[0x100], input[0x100], camera[0x10], local_player[0x10], party_input[0x10];
static unsigned char car[0x200], pc[0x200], zone[0x100], other_zone[0x100];
static void *phase_zone;
int wl3_feature_active(const wl3_feature *f) { (void)f; return 1; }
void wl3_log(const char *fmt, ...) { (void)fmt; }
void wl3_debug(const char *fmt, ...) { (void)fmt; }
int wl3_local_faction(void) { return local; }
bool wl3_is_player_faction(int f) { return f == 0 || f == 1 || f == 232; }
int wl3_combat_phase_acting(void *z, int faction) { (void)faction; return z == phase_zone ? phase_acting : -1; }
void *wl3_ui_singleton(const char *ns, const char *type) {
    (void)ns;
    if (!strcmp(type, "Game")) return game_object;
    if (!strcmp(type, "InputManager")) return input;
    if (!strcmp(type, "CameraManager")) return camera;
    return NULL;
}
int wl3_ui_alive(void *o) { return o != NULL; }
int wl3_static_get(Il2CppClass *k, const char *name, void *out) { (void)k; (void)name; *(void **)out = local_player; return 1; }
void *wl3_ui_get(void *o, const char *field) { (void)field; return o == local_player ? party_input : NULL; }
void *wl3_ui_call(void *o, const char *name, int argc, void **args) { (void)name; (void)argc; (void)args; return o; }
void *wl3_ui_unbox(void *o) { return o; }
int wl3_ui_invoke_checked(const MethodInfo *m, void *o, void **args, void **out) {
    if (out) *out = NULL;
    if (m == SET_SELECTED && o == input) {
        F(void *, input, INPUT_SELECTED) = args[0];
        ++selects;
    }
    if (m == SNAP && o == camera && args[0] == car) ++snaps;
    if (m == END_TURN && o == party_input && args[0] == car) ++ends;
    return 1;
}
Il2CppClass *wl3_class(const char *ns, const char *name) { (void)ns; (void)name; return NULL; }
const MethodInfo *wl3_ui_method_rva(Il2CppClass *k, const char *name, DWORD rva) { (void)k; (void)name; (void)rva; return NULL; }
FARPROC wl3_il2cpp_export(const char *name) { (void)name; return NULL; }
ptrdiff_t wl3_field_offset(Il2CppClass *c, const char *name) { (void)c; (void)name; return -1; }
void *wl3_rva(DWORD rva) { return (void *)(uintptr_t)rva; }
#define JOIN_RETURN 0x10ADB32u
DWORD wl3_rva_of(const void *address) { (void)address; return JOIN_RETURN; }
static int step, added_step;
static struct { int calls, step; void *zone, *mob, *prior; DWORD rva; } note;
void wl3_combat_join_note(void *z, void *mob, void *prior, DWORD rva) {
    ++note.calls;
    note.step = ++step;
    note.zone = z;
    note.mob = mob;
    note.prior = prior;
    note.rva = rva;
}
static void fake_addmob(void *z, void *mob, uint64_t on_complete, const MethodInfo *m) {
    (void)on_complete;
    (void)m;
    added_step = ++step;
    if (mob) F(void *, mob, MOB_ZONE) = z;
}

static void reset(const char *name) {
    scenario = name;
    memset(car, 0, sizeof(car));
    memset(pc, 0, sizeof(pc));
    memset(zone, 0, sizeof(zone));
    memset(other_zone, 0, sizeof(other_zone));
    memset(input, 0, sizeof(input));
    F(void *, game_object, GAME_CAR) = car;
    F(int, car, MOB_FACTION) = 0;
    F(void *, car, MOB_ZONE) = zone;
    F(void *, zone, ZONE_CAR) = car;
    F(int, pc, MOB_FACTION) = 0;
    F(bool, pc, MOB_IN_COMBAT) = true;
    F(void *, pc, MOB_ZONE) = other_zone;
    F(int, other_zone, ZONE_CURRENT) = 0;
    local = 0;
    phase_acting = -1;
    phase_zone = NULL;
    selects = snaps = ends = 0;
    set_selected_m = SET_SELECTED;
    snap_m = SNAP;
    end_turn_m = END_TURN;
    turn_ready = 1;
}
static void hand_over(void) {
    reset("hand-over: nothing selected, the car is selected and the camera moves to it");
    wl3_combat_car_hand_over(zone, 0);
    CHECK(selects == 1 && F(void *, input, INPUT_SELECTED) == car && snaps == 1 && ends == 0);
    reset("hand-over: another player's turn, or the hand-over off, does nothing");
    wl3_combat_car_hand_over(zone, 1);
    turn_ready = 0;
    wl3_combat_car_hand_over(zone, 0);
    CHECK(selects == 0 && ends == 0);
    reset("hand-over: the host's own standing character selected here keeps its selection");
    F(void *, pc, MOB_ZONE) = zone;
    F(void *, input, INPUT_SELECTED) = pc;
    wl3_combat_car_hand_over(zone, 0);
    CHECK(selects == 0 && ends == 0);
    puts("PASS combat_car hand-over: with nothing of the host's selected in this fight, the host's Kodiak turn selects the car and moves the camera to it; another player's turn, the hand-over off, or a selected host character in this fight does nothing");
}
static void mid_turn_elsewhere(void) {
    reset("mid turn elsewhere: no phase there, the host's turn there ends the car's turn here");
    F(void *, input, INPUT_SELECTED) = pc;
    wl3_combat_car_hand_over(zone, 0);
    CHECK(ends == 1 && selects == 0);
    reset("mid turn elsewhere: no phase there and another player's turn there, the car is selected");
    F(void *, input, INPUT_SELECTED) = pc;
    F(int, other_zone, ZONE_CURRENT) = 1;
    wl3_combat_car_hand_over(zone, 0);
    CHECK(ends == 0 && selects == 1);
    reset("mid turn elsewhere: a phase there with the host acting as a member other than the leader ends the car's turn");
    F(void *, input, INPUT_SELECTED) = pc;
    F(int, other_zone, ZONE_CURRENT) = 1;
    phase_zone = other_zone;
    phase_acting = 1;
    wl3_combat_car_hand_over(zone, 0);
    CHECK(ends == 1 && selects == 0);
    reset("mid turn elsewhere: a phase there the host leads but has ended in, the car is selected");
    F(void *, input, INPUT_SELECTED) = pc;
    phase_zone = other_zone;
    phase_acting = 0;
    wl3_combat_car_hand_over(zone, 0);
    CHECK(ends == 0 && selects == 1);
    puts("PASS combat_car mid turn elsewhere: the host is in the middle of its own turn in another fight when it is that fight's currentFaction, or, where a shared player phase runs there, when it is acting in it (not merely its leader); then the Kodiak's turn here is ended, otherwise the car is selected");
}

static void join_note(void) {
    reset("a join it passes on is noted after the base call, with the character's fight from before the call");
    step = added_step = 0;
    memset(&note, 0, sizeof(note));
    addmob_original = fake_addmob;
    addmob_detour(zone, pc, 7, NULL);
    CHECK(added_step == 1 && note.calls == 1 && note.step == 2 && note.zone == zone && note.mob == pc && note.prior == other_zone);
    CHECK(note.rva == JOIN_RETURN && F(void *, pc, MOB_ZONE) == zone);
    reset("a character in no fight is noted with none before the call");
    step = added_step = 0;
    memset(&note, 0, sizeof(note));
    F(void *, pc, MOB_ZONE) = NULL;
    addmob_detour(zone, pc, 7, NULL);
    CHECK(note.calls == 1 && note.step == 2 && !note.prior);
    puts("PASS combat_car join note: every AddMobToExistingCombat_Server call it passes on is handed to combat_join_fix's check after the "
         "base call, with the character's fight from before it and the call's return RVA");
}

int main(void) {
    hand_over();
    mid_turn_elsewhere();
    join_note();
    printf("PASS combat_car (%d checks)\n", checks);
    return 0;
}
