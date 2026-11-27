#pragma once
#include <stdint.h>
/* bullet_arc_fix: a lobbed projectile (BulletArc) whose arc has no finite flight time never
 * impacts, so the attacking AI action never completes and the turn never ends. */
typedef struct {
    uint64_t calls;      /* BulletArc.CalculateSingleArc calls seen while active */
    uint64_t bad;        /* calls whose vanilla result would never (or only after > cap) impact */
    uint64_t direct;     /* repaired by aiming straight at the impact point (bounce dropped) */
    uint64_t steep;      /* repaired by the steepest vanilla throw angle (80 degrees) */
    uint64_t immediate;  /* repaired by impacting on the next update */
} wl3_arc_counters;

#define WL3_ARC_MAX_FLIGHT 10.0f  /* seconds; vanilla spine/grenade flights are ~0.5-5 s */
#define WL3_ARC_STEEP_ANGLE 80.0f /* TargetingArc.GetThrowAngleInDegrees' own upper clamp */

/* Pure rule (shared with mod/test/test_arc_fix.c): nonzero when a computed flight time can
 * never reach BulletArc.Update's impact test (NaN, infinite, negative or beyond the cap). */
int wl3_arc_needs_fix(float time_to_destination);
int wl3_arc_fix_active(void);
void wl3_arc_fix_read(wl3_arc_counters *out);
/* Local-test diagnostics only (refused unless DebugHooks=1 and --wl3-local-test):
 * bypass=1 restores the vanilla result for a before/after proof; reset clears counters. */
int wl3_arc_fix_debug(int bypass, int reset);
int wl3_arc_fix_bypassed(void);
