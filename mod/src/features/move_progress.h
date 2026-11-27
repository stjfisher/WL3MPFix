#pragma once
/* t25-pos-desync round 2: move_progress (move_progress.c, pure logic in move_progress_logic.c). */
typedef struct {
    float best;  /* closest horizontal distance to the destination seen since the timer was last written */
    float stamp; /* seriouslyStuckTimer value this state belongs to (a different value = new activation) */
    int valid;
    float anchor_x, anchor_z; /* where the PC was when it last moved >= WL3_MOVE_SETTLE_RADIUS */
    float settled_since;      /* UpdateCache.time of that moment */
} wl3_move_progress;
int wl3_move_progress_step(wl3_move_progress *s, float timer, float distance, float now);
int wl3_move_progress_track(wl3_move_progress *s, float timer, float x, float z, float distance, float now, int *moved);
int wl3_move_progress_hold(const wl3_move_progress *s, float speed, float remaining, float close_enough, float left, float now);
int wl3_move_progress_applies(int is_party_pc, int is_vehicle, int in_combat, int multiplayer, int started_walking, int completed);

/* Hooks for debug-only instrumentation (pos_debugcmd.c). Production code never calls these. */
typedef void (*wl3_move_observer_fn)(void *action, int was_completed, int completed, int progress_reset);
/* Called after every AIAction_Move.IsComplete with the action's completed flag before the call and the result
 * (main thread). NULL removes it. */
void wl3_move_progress_set_observer(wl3_move_observer_fn observer);
/* 1 = behave exactly like vanilla (for A/B tests in one session); 0 = default. */
void wl3_move_progress_set_bypass(int bypass);
int wl3_move_progress_bypassed(void);
unsigned long wl3_move_progress_resets(void);
