/* move_range_guard: the DrawMovementRange entry on fake arguments, with the original and ClearMovementRange replaced by
 * recording stand-ins. Never runs game code. */
#include "../src/features/move_range_guard.c"
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>

static const char *scenario;
static int checks;
static void (*volatile stop)(int) = exit;
#define CHECK(expr) do { ++checks; if (!(expr)) { printf("FAIL move_range_guard %s: %s (line %d)\n", scenario, #expr, __LINE__); stop(1); } } while (0)

#define METHOD ((const MethodInfo *)(uintptr_t)0x31)
#define CLEAR_M ((const MethodInfo *)(uintptr_t)0x32)
static int active = 1, logs, draws, clears;
static struct { void *self, *zone, *map, *origin; float speed; int ap, attack_ap, shape; const MethodInfo *m; } drawn;
static void *cleared;
static const MethodInfo *cleared_m;
int wl3_feature_active(const wl3_feature *f) { CHECK(f == &move_range_guard); return active; }
void wl3_log(const char *fmt, ...) { (void)fmt; ++logs; }
static unsigned char fx[0x40], zone[0x10], map[0x10], node[0x10], fx_class[8];
static void fake_draw(void *self, void *z, void *mp, void *origin, float speed, int ap, int attack_ap, int shape, const MethodInfo *m) {
    ++draws;
    drawn.self = self;
    drawn.zone = z;
    drawn.map = mp;
    drawn.origin = origin;
    drawn.speed = speed;
    drawn.ap = ap;
    drawn.attack_ap = attack_ap;
    drawn.shape = shape;
    drawn.m = m;
}
static void fake_clear(void *self, const MethodInfo *m) {
    ++clears;
    cleared = self;
    cleared_m = m;
}
Il2CppClass *wl3_class(const char *ns, const char *name) { return !strcmp(ns, "") && !strcmp(name, "MovementRangeFx") ? (Il2CppClass *)fx_class : NULL; }
const MethodInfo *wl3_method(Il2CppClass *k, const char *name, int argc) {
    return k == (Il2CppClass *)fx_class && !strcmp(name, "ClearMovementRange") && argc == 0 ? CLEAR_M : NULL;
}
static void *clear_at = (void *)(uintptr_t)CLEAR_RVA;
void *wl3_method_pointer(const MethodInfo *m) { return m == CLEAR_M ? clear_at : NULL; }
void *wl3_rva(DWORD rva) { return (void *)(uintptr_t)rva; }

static void reset(const char *name) {
    scenario = name;
    active = 1;
    logs = draws = clears = 0;
    lines = 0;
    memset(&drawn, 0, sizeof(drawn));
    cleared = NULL;
    cleared_m = NULL;
    draw_original = fake_draw;
    clear_range = fake_clear;
    clear_m = CLEAR_M;
}
static bool passed_on(void *origin, float speed, int ap, int attack_ap) {
    return draws == 1 && clears == 0 && drawn.self == fx && drawn.zone == zone && drawn.map == map && drawn.origin == origin &&
           drawn.speed == speed && drawn.ap == ap && drawn.attack_ap == attack_ap && drawn.shape == 2 && drawn.m == METHOD;
}

static void branch(void) {
    reset("no origin square, AP that exactly pays the attack (3 of 3): cleared instead of drawn, once logged");
    draw_detour(fx, zone, map, NULL, 1.8f, 3, 3, 2, METHOD);
    CHECK(clears == 1 && draws == 0 && cleared == fx && cleared_m == CLEAR_M && logs == 1);
    reset("no origin square, a remainder under one square (4 of 3 at speed 0.9): cleared");
    draw_detour(fx, zone, map, NULL, 0.9f, 4, 3, 2, METHOD);
    CHECK(clears == 1 && draws == 0);
    reset("no origin square, one square to spare (4 of 3 at speed 1): drawn unchanged (the base game doesn't add the origin)");
    draw_detour(fx, zone, map, NULL, 1.0f, 4, 3, 2, METHOD);
    CHECK(passed_on(NULL, 1.0f, 4, 3));
    reset("no origin square, AP short of the attack: drawn unchanged (the branch isn't reached)");
    draw_detour(fx, zone, map, NULL, 1.8f, 2, 3, 2, METHOD);
    CHECK(passed_on(NULL, 1.8f, 2, 3));
    reset("no origin square, AP short of the attack with a negative speed, so a range of 0: drawn unchanged (the base checks AP first)");
    draw_detour(fx, zone, map, NULL, -0.5f, 2, 3, 2, METHOD);
    CHECK(passed_on(NULL, -0.5f, 2, 3));
    reset("no origin square, a negative range (a negative speed): drawn unchanged (the base game skips that range)");
    draw_detour(fx, zone, map, NULL, -1.0f, 4, 3, 2, METHOD);
    CHECK(passed_on(NULL, -1.0f, 4, 3));
    reset("no MovementRangeFx: drawn unchanged");
    draw_detour(NULL, zone, map, NULL, 1.8f, 3, 3, 2, METHOD);
    CHECK(draws == 1 && clears == 0 && drawn.self == NULL);
    reset("an origin square: drawn unchanged");
    draw_detour(fx, zone, map, node, 1.8f, 3, 3, 2, METHOD);
    CHECK(passed_on(node, 1.8f, 3, 3));
    reset("inactive: drawn unchanged");
    active = 0;
    draw_detour(fx, zone, map, NULL, 1.8f, 3, 3, 2, METHOD);
    CHECK(passed_on(NULL, 1.8f, 3, 3));
    reset("the line is rate-capped, the clear isn't");
    lines = MAX_LINES - 1u;
    draw_detour(fx, zone, map, NULL, 1.8f, 3, 3, 2, METHOD);
    draw_detour(fx, zone, map, NULL, 1.8f, 3, 3, 2, METHOD);
    CHECK(clears == 2 && logs == 1);
    puts("PASS move_range_guard branch: a draw with no origin square in DrawOverTimeSystem's one-square branch (AP pays the attack, "
         "less than one square left) is a clear; with a square to spare, a negative range, AP short of the attack, no "
         "MovementRangeFx, an origin square or the feature off, the original runs with every argument unchanged");
}
static void sites(void) {
    reset("sites");
    CHECK(move_range_guard.flags == 0 && WL3_COUNT(hooks) == 1 && hooks[0].site.rva == 0x1041D30 && hooks[0].stolen == 5);
    CHECK(hooks[0].detour == (void *)draw_detour && hooks[0].site.length == 32);
    CHECK(post() == 1 && clear_m == CLEAR_M && clear_range == (void (*)(void *, const MethodInfo *))clear_at);
    scenario = "post: ClearMovementRange elsewhere leaves the feature off";
    clear_at = (void *)(uintptr_t)(CLEAR_RVA + 0x10u);
    CHECK(post() == 0);
    clear_at = (void *)(uintptr_t)CLEAR_RVA;
}

int main(void) {
    branch();
    sites();
    printf("PASS move_range_guard (%d checks)\n", checks);
    return 0;
}
