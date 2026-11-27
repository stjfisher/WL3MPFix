#pragma once
#include <stdint.h>
/* ai_los_fix: NPC AI may not use a canMoveAndUse single-target ability on a target that is
 * invisible (by the game's own combat line of sight) from the square being evaluated. */
typedef struct {
    uint64_t calls;          /* IsDirectTargetValid calls seen while the feature was active */
    uint64_t checked;        /* calls where the extra visibility rule applied */
    uint64_t rejected;       /* of those, verdicts turned from valid to invalid */
    uint64_t ticks_original; /* QPC ticks inside the original function (timing only) */
    uint64_t ticks_visibility; /* QPC ticks inside the added Mob.IsTargetVisible calls */
    uint64_t timed_calls;    /* calls measured while timing was on */
    uint64_t frequency;      /* QPC frequency */
} wl3_ai_los_counters;

/* Pure rule, shared with mod/test/test_ai_los.c. Nonzero when the extra visibility check
 * must decide the verdict. */
int wl3_ai_los_needs_visibility(int vanilla_valid, int require_visibility, int allow_movement,
                                int can_move_and_use, int self_target);
int wl3_ai_los_active(void);
void wl3_ai_los_read(wl3_ai_los_counters *out);
/* Local-test diagnostics only (refused unless DebugHooks=1 and --wl3-local-test):
 * bypass=1 restores vanilla verdicts for A/B timing; timing=1 enables QPC accounting.
 * Negative arguments leave a setting unchanged; reset clears the counters. */
int wl3_ai_los_debug(int bypass, int timing, int reset);
int wl3_ai_los_debug_state(int *bypass, int *timing);
