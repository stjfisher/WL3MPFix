#pragma once
#include "two_way_los.h"
/* Drawn units: in combat each peer draws exactly the enemies that share sight with one of the party's units under
 * the fight's rule. A pair's result is cached under a key of both units' sampled eye points and both units' fights'
 * blocker counters; pairs whose key no longer matches are recomputed through a work queue sliced to a per-frame
 * deadline (WL3_LU_FRAME_BUDGET_US from the tick's start), and every pair is rechecked about every
 * WL3_LU_RECHECK_MS, paced across frames. The cache, the work order, each enemy's decision and the fog stamps are
 * pure (two_way_los_units_logic.c); two_way_los_units.c observes the game and writes the result. */

#define WL3_LU_FRAME_BUDGET_US 2000u
/* The build and the suite use this floor; it can be set on the compiler's command line so that the slice tests can
 * also be compiled and run at others. */
#ifndef WL3_LU_PIECE_FLOOR_US
#define WL3_LU_PIECE_FLOOR_US 150u
#endif
#define WL3_LU_RECHECK_MS 2000u
#define WL3_LU_REVEAL_MS 3000u
/* The combat grid's square (CombatAStarNode.get_position = id * 1.5). */
#define WL3_LU_SQUARE_M 1.5f
/* A correction or a short push can end inside the unit's square. */
#define WL3_LU_STILL_M 0.001f
#define WL3_LU_SETTLE_M 0.01f
#define WL3_LU_MAX_PARTY 24
#define WL3_LU_MAX_ENEMIES 64
#define WL3_LU_MAX_ZONES 8
#define WL3_LU_MAX_STAMPS 4096

/* ---- the fog's CPU visibility (FOWSystem._rawTextureData, byte 0 of each Color32) ---- */
typedef struct { float origin_x, origin_z, factor; int size, max; size_t cells; } wl3_lu_grid;
int wl3_lu_round_to_int(float f);
/* The cell FOWSystem.IsVisible reads for (x, z). */
size_t wl3_lu_cell(const wl3_lu_grid *g, float x, float z);
size_t wl3_lu_footprint(const wl3_lu_grid *g, wl3_los_v3 at, float half, size_t *out, size_t capacity);
float wl3_lu_half_extent(int square_shape);

typedef struct { size_t cell; unsigned char saved; } wl3_lu_stamp;
typedef struct { wl3_lu_stamp s[WL3_LU_MAX_STAMPS]; size_t n; unsigned dropped; } wl3_lu_stamps;
#define WL3_LU_STAMPED 255u
/* r points at byte 0 of cell 0, stride 4. Stamps every cell of `want` (sorted, unique) and restores the fog's own byte
 * at stamped cells no longer wanted. Returns the number of bytes written. */
size_t wl3_lu_stamp_apply(wl3_lu_stamps *st, const size_t *want, size_t n, unsigned char *r, size_t cells);
int wl3_lu_stamp_one(wl3_lu_stamps *st, size_t cell, unsigned char *r, size_t cells);
/* The texture was reloaded from the fog: every stamp is gone with it. */
void wl3_lu_stamps_forget(wl3_lu_stamps *st);
unsigned char wl3_lu_fog_byte(const wl3_lu_stamps *st, size_t cell, const unsigned char *r);
int wl3_lu_stamped(const wl3_lu_stamps *st, size_t cell);
size_t wl3_lu_sort_cells(size_t *cells, size_t n);

/* ---- units and pairs ---- */
typedef enum { WL3_LU_PARTY, WL3_LU_ENEMY } wl3_lu_side;
typedef enum { WL3_LU_FOG, WL3_LU_DRAWN, WL3_LU_HIDDEN } wl3_lu_decision;
/* One in-combat unit as this peer sees it this frame. Dead units aren't observed. */
typedef struct {
    const void *mob, *renderer, *zone;
    uint32_t zone_id;
    wl3_lu_side side;
    int down, rule_on;
    wl3_los_v3 eye;
} wl3_lu_seen;
typedef enum { WL3_LU_BY_UNIT, WL3_LU_BY_DOOR, WL3_LU_BY_COVER, WL3_LU_BY_OBSTACLE, WL3_LU_TRIGGERS } wl3_lu_trigger;
typedef struct {
    uint64_t enemies_drawn_by_rule, enemies_hidden_by_rule, recomputes, frames, frames_over_budget, max_frame_us,
        max_pair_us, reveals, counter_moves[WL3_LU_TRIGGERS];
    unsigned slices;
} wl3_lu_stats;
typedef struct { const void *zone; uint32_t id, counter, counter_seq; wl3_lu_stats stats; } wl3_lu_zone;
#define WL3_LU_COUNTED_DRAWN 1u
#define WL3_LU_COUNTED_HIDDEN 2u
typedef struct {
    const void *mob, *renderer;
    int zone, down, rule_on, seen;
    wl3_los_v3 eye, key_eye;
    uint32_t key_seq;
    uint64_t reveal_until;
    wl3_lu_decision decision;
    unsigned counted;
    int hidden_by_rule;
} wl3_lu_unit;
typedef struct {
    wl3_los_v3 party_eye, enemy_eye;
    uint32_t party_counter, enemy_counter;
    signed char result;   /* -1: never computed */
    uint64_t computed_ms;
} wl3_lu_pair;
typedef struct {
    wl3_lu_unit party[WL3_LU_MAX_PARTY], enemy[WL3_LU_MAX_ENEMIES];
    wl3_lu_pair pair[WL3_LU_MAX_PARTY][WL3_LU_MAX_ENEMIES];
    wl3_lu_zone zone[WL3_LU_MAX_ZONES];
    uint32_t seq;
    int party_left_out;
} wl3_lu_cache;
typedef struct { unsigned entered, left, state_changed, moved, over_capacity; } wl3_lu_changes;

void wl3_lu_reset(wl3_lu_cache *c);
/* Match this frame's units to the cache: new units enter, missing ones leave, either and a unit going down or back
 * up moves its fight's counter (a unit changing fights moves both), and a unit's eye is sampled again when it enters
 * another square or settles away from its sample. Fights left without units are copied to `ended` and dropped. A
 * party-side unit the cache can't hold sets party_left_out until a frame in which every one fits. */
wl3_lu_changes wl3_lu_observe(wl3_lu_cache *c, const wl3_lu_seen *seen, size_t n, wl3_lu_zone *ended,
                              size_t ended_capacity, size_t *ended_count);
void wl3_lu_blockers_changed(wl3_lu_cache *c, wl3_lu_trigger by);
int wl3_lu_pair_current(const wl3_lu_cache *c, size_t party, size_t enemy);

typedef struct { unsigned char party, enemy, due; uint32_t invalidated; uint64_t computed_ms; float distance2; } wl3_lu_work;
/* The pairs to compute, in order: pairs whose key doesn't match (never computed included), most recently
 * invalidated first and then nearest first; then current pairs due for the recheck, longest unchecked first and then
 * nearest first. Only enemies whose fight's rule is on. */
size_t wl3_lu_plan(const wl3_lu_cache *c, uint64_t now_ms, wl3_lu_work *out, size_t capacity, size_t *rule_on_pairs);
/* Rounds up, so that the backlog after a burst drains within about one period. */
size_t wl3_lu_recheck_quota(size_t rows, uint64_t frame_ms);
void wl3_lu_record(wl3_lu_cache *c, wl3_lu_work w, int shares, uint64_t now_ms, uint64_t cost_us);
/* One loop's slice of one frame: each loop begins its own every frame and notes every piece it runs, so the rule
 * judges the next piece by this loop's pieces in this frame only. WL3_LU_SLICE_LAST is the rule before
 * WL3_LU_SLICE_DEAREST, kept as the control arm of local tests' comparisons (wl3_lu_test_slice). */
typedef enum { WL3_LU_SLICE_DEAREST, WL3_LU_SLICE_LAST } wl3_lu_slice_rule;
typedef struct { wl3_lu_slice_rule rule; uint64_t deadline_us, last_us, dearest_us; } wl3_lu_slice;
wl3_lu_slice wl3_lu_slice_begin(wl3_lu_slice_rule rule, uint64_t deadline_us);
int wl3_lu_slice_continue(const wl3_lu_slice *s, uint64_t now_us);
void wl3_lu_slice_note(wl3_lu_slice *s, uint64_t cost_us);
const char *wl3_lu_slice_rule_name(wl3_lu_slice_rule rule);
/* A fight's rules as a set of 1u << wl3_lu_slice_rule bits: one rule's name, "mixed", or "none". */
const char *wl3_lu_slice_label(unsigned rules);
int wl3_lu_clock_stepped_back(uint64_t difference_us);
void wl3_lu_note_frame(wl3_lu_cache *c, uint64_t elapsed_us, uint64_t budget_us, wl3_lu_slice_rule rule);

wl3_lu_decision wl3_lu_decide(const wl3_lu_cache *c, size_t enemy, uint64_t now_ms);
size_t wl3_lu_refold(wl3_lu_cache *c, uint64_t now_ms, size_t *changed, size_t capacity);
int wl3_lu_reveal(wl3_lu_cache *c, const void *mob, uint64_t now_ms);
int wl3_lu_find(const wl3_lu_cache *c, wl3_lu_side side, const void *mob);
int wl3_lu_find_renderer(const wl3_lu_cache *c, const void *renderer);
void wl3_lu_note_draw(wl3_lu_cache *c, size_t enemy, wl3_lu_decision decision, int fog_visible, uint64_t now_ms);
/* The UpdateNow detour records whether it last hid the enemy's renderer by the rule; the cursor's, the move
 * preview's, the gamepad's and the inspection panel's readers take the enemy as hidden only while that holds and its
 * decision is still hidden. */
void wl3_lu_note_renderer(wl3_lu_cache *c, size_t enemy, int hidden_by_rule);
int wl3_lu_reader_hidden(const wl3_lu_cache *c, size_t enemy);

/* ---- CombatZone's lists (two_way_los_units_logic.c) ---- */
/* CombatZone fields, checked by two_way_los_units' offset table (and the tables of the features that read them). */
#define WL3_LU_ZONE_IN_COMBAT 0x4Au
#define WL3_LU_ZONE_MOBS 0x50u
#define WL3_LU_ZONE_CAR 0x68u
size_t wl3_lu_live_zones(void *const *zones, int count, void **out, size_t capacity);
/* CombatZone.mobs (no items unless the list's size fits its backing array) and the zone's car. */
typedef struct { void *const *items; int count; void *car; } wl3_lu_zone_mobs;
wl3_lu_zone_mobs wl3_lu_zone_mobs_of(const void *zone);

/* ---- runtime (two_way_los_units.c), main thread ---- */
int wl3_lu_active(void);
/* A pair's cached result (-1 never computed, -2 not in the cache) and whether its key is current; an enemy's
 * decision (-1 not in the cache) and whether it is revealed. */
int wl3_lu_pair_state(const void *party_unit, const void *enemy, int *current);
int wl3_lu_enemy_state(const void *enemy, int *revealed);
/* Whether the readers take the mob as hidden on this peer (-1 while the feature is inactive). */
int wl3_lu_hidden_here(const void *mob);
size_t wl3_lu_zones_read(wl3_lu_zone *out, size_t capacity);
/* The fog's own visibility at `at` (1 or 0) under any stamp, and whether a stamp is on that cell; -1 while the feature
 * is inactive or there is no fog texture. */
int wl3_lu_fog_visible_at(wl3_los_v3 at, int *stamped);
uint64_t wl3_lu_real_clock_us(void);

/* ---- cost observer (two_way_los_units.c), main thread ---- */
/* One tick on FOWSystem.instance, on the observer's clock: the original LateUpdate ran from late_start to units_start
 * and the drawn units' tick from units_start to units_end. `renderers` is the drawn units' own work in
 * FOWRenderers.UpdateNow since the last tick (the game's UpdateNow left out), `renderers_in_late` the part of it inside
 * this LateUpdate's original, and `renderer_calls` the UpdateNow calls it took. */
typedef struct { uint64_t late_start, units_start, units_end, renderers, renderers_in_late; unsigned renderer_calls; } wl3_lu_cost_tick;
typedef struct {
    uint64_t (*clock)(void);
    void (*tick)(void *fow, const wl3_lu_cost_tick *tick);
} wl3_lu_cost_observer;
/* NULL, the default, reads no clock. Main thread only. */
void wl3_lu_set_cost_observer(const wl3_lu_cost_observer *observer);

/* ---- follower (two_way_los_units.c), main thread ---- */
/* Work that shares the tick's slice. After the original LateUpdate, take_late_us gives (and clears) the time the
 * follower spent inside it, which comes off the tick's budget (WL3_LU_FRAME_BUDGET_US) before the pairs are computed
 * and counts in the frame; tick runs after the drawn units' own work with what is left of the budget, 0 once it is
 * spent. */
typedef struct {
    uint64_t (*take_late_us)(void);
    void (*tick)(void *fow, uint64_t now_ms, uint64_t budget_us);
} wl3_lu_follower;
/* NULL, the default, leaves the tick its whole slice. */
void wl3_lu_set_follower(const wl3_lu_follower *follower);
/* The rule the pairs' and the follower's slices use (WL3_LU_SLICE_DEAREST unless a local test set another). */
wl3_lu_slice_rule wl3_lu_slice_rule_in_use(void);
/* Local tests only (DebugHooks=1 and --wl3-local-test): sets the rule (a wl3_lu_slice_rule) for the next frames, or
 * reads it with -1; -1 outside local tests. */
int wl3_lu_test_slice(int rule);

/* ---- late observer (two_way_los_units.c), main thread ---- */
/* Runs after every FOWSystem.LateUpdate original and before the tick: the FOWSystem, whether it is FOWSystem.instance
 * (ticks_here; then it runs inside the tick's time), and whether the original reloaded the texture (the fog's jobs were
 * running before it and aren't after). The tick then stamps wherever FOWSystem._rawTextureData points. */
typedef void (*wl3_lu_late_fn)(void *fow, int ticks_here, int reloaded);
void wl3_lu_set_late_observer(wl3_lu_late_fn observer);
