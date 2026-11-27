/* t25-pos-desync round 2: pure logic of move_progress.c (no game types; also compiled into test/test_net_echo.c).
 *
 * Vanilla AIAction_Move.IsComplete (RVA 0xEB5210, re/out/t25_move.c:83-245) ends a walk when
 *   Time.time - seriouslyStuckTimer > 20 && NavMeshAgent.velocity.sqrMagnitude < 0.1
 * but seriouslyStuckTimer is written only once, in AIAction_Move.Activate (t25_move.c:322). Every walk that lasts
 * longer than 20 s therefore ends on the first frame its speed dips below 0.316 u/s (a corner, a step, an avoidance
 * dodge), and each peer samples its own frames. move_progress turns the rule into "20 s without progress": while the
 * walk keeps getting closer to its destination the timer is moved forward. */
#include "move_progress.h"
#include <math.h>

/* Minimum improvement of the closest distance that counts as progress. The closest distance can only shrink, so
 * a walk can be extended at most (initial distance / step) times: no move can be kept alive forever. */
#define WL3_MOVE_PROGRESS_STEP 0.5f

/* One IsComplete call of a walking, not yet completed PC move. timer = the action's seriouslyStuckTimer,
 * distance = horizontal distance from the PC to the move destination, now = UpdateCache.time.
 * Returns 1 when the caller must write seriouslyStuckTimer = now (progress was made). */
int wl3_move_progress_step(wl3_move_progress *s, float timer, float distance, float now) {
    if (!s || !isfinite(timer) || !isfinite(distance) || !isfinite(now) || timer < 0.0f || distance < 0.0f) return 0;
    if (!s->valid || s->stamp != timer) { /* first sight of this activation, or vanilla rewrote the timer */
        s->valid = 1; s->best = distance; s->stamp = timer;
        return 0;
    }
    if (distance <= s->best - WL3_MOVE_PROGRESS_STEP && now >= timer) {
        s->best = distance; s->stamp = now;
        return 1;
    }
    return 0;
}

/* Vanilla rule (2) ends a walk on the first frame with velocity.magnitude < 0.1 (any age). PCs walking together jam
 * each other on narrow spots: one peer samples a frame under 0.1 u/s and stops its copy, the others walk on (live:
 * 20261011-020849-306030 B's copy of A at (-33.35,57.75) 21.8 u short after a ~0.4 s queue on the ramp;
 * 20261011-034828-268595 A's copy of B 26.96 u short after a ~1.5 s three-PC jam; 20261011-035832-821232 jams of
 * 2.6 s and 3.4 s at the same spot). The fix holds that rule while the
 * PC moved at least WL3_MOVE_SETTLE_RADIUS within the last WL3_MOVE_STOP_WINDOW seconds, so only a PC that has really
 * come to rest (or jitters in place) stops. Bounded: a held stop completes at most WL3_MOVE_STOP_WINDOW later. */
#define WL3_MOVE_SETTLE_RADIUS 0.25f
#define WL3_MOVE_STOP_WINDOW 5.0f
/* Within this horizontal distance of the move destination a stop is left to vanilla: PCs sent to the same point
 * block each other there, and stopping promptly is the natural end of such a walk (live r2e3p: holding there only
 * made the three PCs shuffle longer). */
#define WL3_MOVE_HOLD_MIN_LEFT 2.0f

/* Per-call bookkeeping for a walking PC: progress (rule 3) and the settle anchor (rule 2).
 * Returns 1 when the caller must write seriouslyStuckTimer = now. *moved = 1 when the anchor moved. */
int wl3_move_progress_track(wl3_move_progress *s, float timer, float x, float z, float distance, float now, int *moved) {
    int fresh, reset;
    if (moved) *moved = 0;
    if (!s || !isfinite(x) || !isfinite(z) || !isfinite(now)) return 0;
    fresh = !s->valid || s->stamp != timer;
    reset = wl3_move_progress_step(s, timer, distance, now);
    if (fresh || !s->valid) { s->anchor_x = x; s->anchor_z = z; s->settled_since = now; return reset; }
    if ((x - s->anchor_x) * (x - s->anchor_x) + (z - s->anchor_z) * (z - s->anchor_z) >= WL3_MOVE_SETTLE_RADIUS * WL3_MOVE_SETTLE_RADIUS) {
        s->anchor_x = x; s->anchor_z = z; s->settled_since = now;
        if (moved) *moved = 1;
    }
    return reset;
}

/* 1 = report "not complete" this frame without running the vanilla checks: the PC is below rule (2)'s speed, is
 * not within closeEnough of its path end (rule 1 must still fire), is still >= 2 u from the move destination
 * (left), moved within the last window, and made progress within the last 20 s (so a PC that shuffles back and forth
 * without getting closer can never be held forever: termination stays guaranteed). */
int wl3_move_progress_hold(const wl3_move_progress *s, float speed, float remaining, float close_enough, float left, float now) {
    if (!s || !s->valid || !isfinite(speed) || !isfinite(now) || !isfinite(close_enough) || !isfinite(left)) return 0;
    if (speed >= 0.1f || left < WL3_MOVE_HOLD_MIN_LEFT || now - s->stamp > 20.0f) return 0;
    if (remaining < close_enough) return 0; /* NaN/inf remaining: not close, may hold */
    return now - s->settled_since < WL3_MOVE_STOP_WINDOW;
}

/* Which moves the fix touches: player-party characters (Pc and subclasses such as Cnpc, but not Car vehicles),
 * out of combat, in a multiplayer game, while the action has started walking and is not completed. Everything
 * else keeps the vanilla rule. */
int wl3_move_progress_applies(int is_party_pc, int is_vehicle, int in_combat, int multiplayer, int started_walking, int completed) {
    return is_party_pc && !is_vehicle && !in_combat && multiplayer && started_walking && !completed;
}
