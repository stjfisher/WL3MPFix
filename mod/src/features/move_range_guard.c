/* move_range_guard: a movement range with no origin square is cleared instead of drawn when it would throw (base-game
 * bug, every peer and player count).
 *
 * MovementRangeFx.DrawMovementRange stores its originNode unchecked, and DrawOverTimeSystem.MoveNext's one-square
 * branch (actionPoints >= attackAP and FloorToInt((actionPoints - attackAP) * combatSpeed) == 0: the mob can't move a
 * square and still attack; a negative range is skipped at VA 0x181038860) adds it to a Dictionary (VA 0x181038A52),
 * which throws on a NULL key. The system's state is written only after the add, so it throws again every LateUpdate
 * until the next draw or clear, and nothing is drawn meanwhile. A mob has no square yet while a fight starts
 * (MobsToGrid gives it one later). Clearing the range instead leaves the screen as the throw did (no range) without the
 * throw.
 *
 * A byte mismatch leaves the base game and logs. */
#include "../core/framework.h"
#include "../core/il2cpp.h"
#include <math.h>
#include <stdbool.h>

#define CLEAR_RVA 0x1041060u
#define MAX_LINES 20u

static wl3_feature move_range_guard;
static void (*draw_original)(void *, void *, void *, void *, float, int, int, int, const MethodInfo *);
static void (*clear_range)(void *, const MethodInfo *);
static const MethodInfo *clear_m;
static unsigned lines;

static bool one_square(int ap, int attack_ap, float speed) { return ap >= attack_ap && (int)floorf((float)(ap - attack_ap) * speed) == 0; }

static void draw_detour(void *self, void *zone, void *map, void *origin, float speed, int ap, int attack_ap, int shape, const MethodInfo *m) {
    if (self && !origin && one_square(ap, attack_ap, speed) && wl3_feature_active(&move_range_guard)) {
        if (lines < MAX_LINES) {
            ++lines;
            wl3_log("move_range_guard: a movement range with no origin square (AP %d, attack AP %d, speed %.2f) is cleared instead of drawn",
                    ap, attack_ap, (double)speed);
        }
        clear_range(self, clear_m);
        return;
    }
    draw_original(self, zone, map, origin, speed, ap, attack_ap, shape, m);
}

/* hookgen.py 0x1041D30 --min 5 --expect 32 (MovementRangeFx.DrawMovementRange): mov [rsp+8],rbx; mov [rsp+10h],rbp;
 * mov [rsp+18h],rsi; mov [rsp+20h],rdi; push r12; push r14; push r15; sub rsp,120h */
static const unsigned char draw_expected[] = {0x48, 0x89, 0x5c, 0x24, 0x08, 0x48, 0x89, 0x6c, 0x24, 0x10, 0x48, 0x89, 0x74, 0x24, 0x18, 0x48,
                                              0x89, 0x7c, 0x24, 0x20, 0x41, 0x54, 0x41, 0x56, 0x41, 0x57, 0x48, 0x81, 0xec, 0x20, 0x01, 0x00};
static const wl3_hook hooks[] = {
    {{"move_range_guard.draw", 0x1041D30, draw_expected, NULL, sizeof(draw_expected), NULL, 0}, 5, (void *)draw_detour, &draw_original},
};
static int post(void) {
    clear_m = wl3_method(wl3_class("", "MovementRangeFx"), "ClearMovementRange", 0);
    if (!clear_m || wl3_method_pointer(clear_m) != wl3_rva(CLEAR_RVA)) {
        wl3_log("move_range_guard: MovementRangeFx.ClearMovementRange isn't at RVA 0x%X; off", CLEAR_RVA);
        return 0;
    }
    clear_range = (void (*)(void *, const MethodInfo *))wl3_method_pointer(clear_m);
    wl3_log("move_range_guard ready: a movement range with no origin square that would throw is cleared instead");
    return 1;
}
static wl3_feature move_range_guard = {"move_range_guard", 0, NULL, 0, hooks, WL3_COUNT(hooks), NULL, 0, post, NULL, 0, 0, 0};
WL3_REGISTER(move_range_guard);
