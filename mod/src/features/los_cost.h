#pragma once
#include "two_way_los.h"
#include <stddef.h>
#include <stdint.h>
/* The cost measurement for line of sight (local test only, los_cost_debugcmd.c): the fog's update (the rooms' stamp
 * included), the combat test's legs per NPC turn, and the drawn units' tick (the rooms' squares included). Times are QPC
 * ticks, aggregated in place per fight (count, sum, max and a log2 histogram) and written at the fight's end or a mark;
 * this file is the pure core, los_cost_debugcmd.c observes the game. */

/* ---- distributions ---- */
#define WL3_COST_BUCKETS 26
typedef enum { WL3_COST_TICKS, WL3_COST_COUNTS } wl3_cost_unit;
typedef struct { wl3_cost_unit unit; uint64_t count, sum, max; uint32_t bucket[WL3_COST_BUCKETS]; } wl3_cost_dist;
unsigned wl3_cost_bucket(uint64_t bucket_key);
uint64_t wl3_cost_bucket_floor(unsigned bucket);
void wl3_cost_dist_add(wl3_cost_dist *d, uint64_t aggregate, uint64_t bucket_key);
void wl3_cost_time(wl3_cost_dist *d, uint64_t ticks, uint64_t frequency);
void wl3_cost_count(wl3_cost_dist *d, uint64_t n);
uint64_t wl3_cost_us(uint64_t ticks, uint64_t frequency);
uint64_t wl3_cost_ticks_of_us(uint64_t us, uint64_t frequency);

/* ---- the combat test (Mob.IsTargetVisible through two_way_los's hook) ---- */
/* AI: an NPC's test in the turn of a group whose starting faction isn't a player faction (host); npc: an NPC's test at
 * any other time (ambush, allies' turns, every NPC test on a guest); party: every other unit's (previews, tooltips,
 * attacks); probe: the drawn units' and the diagnostics' probes (wl3_los_probe), whose time is the drawn units' own. */
typedef enum { WL3_COST_AI, WL3_COST_PARTY, WL3_COST_NPC, WL3_COST_PROBE, WL3_COST_CLASSES } wl3_cost_class;
wl3_cost_class wl3_cost_class_of(int probe, int shooter_npc, int npc_turn);
typedef struct { wl3_cost_dist forward, reverse; uint64_t forward_failed, reverse_passed; } wl3_cost_tests;
void wl3_cost_test_add(wl3_cost_tests *t, wl3_los_leg leg, uint64_t ticks, int result, uint64_t frequency);

#define WL3_COST_TURN_NPCS 32
typedef struct { const void *npc; uint64_t tests, reverses, forward_ticks, reverse_ticks; } wl3_cost_npc;
typedef struct { int npc_group; size_t n; uint64_t dropped; wl3_cost_npc npc[WL3_COST_TURN_NPCS]; } wl3_cost_turn;
typedef struct {
    wl3_cost_dist one_way, two_way, tests, reverses, group_two_way;
    uint64_t npc_turns, group_turns, dropped;
} wl3_cost_turns;
void wl3_cost_turn_note(wl3_cost_turn *t, const void *npc, wl3_los_leg leg, uint64_t ticks);
void wl3_cost_turn_fold(wl3_cost_turn *t, wl3_cost_turns *into, uint64_t frequency);
void wl3_cost_turn_open(wl3_cost_turn *t, int npc_group);

/* ---- the fog ---- */
/* An update is the FOWSystem.ManagedUpdate call that schedules the fog's jobs and the ProcessCompletedJobs call that
 * completes them some frames later; the texture it leaves reflects the revealers where the jobs were scheduled. */
typedef struct { wl3_cost_dist managed, schedule, complete, update, latency, period, renderers; } wl3_cost_fog;
typedef struct {
    int scheduled, have_complete;
    uint64_t schedule_at, schedule_ticks, last_complete_at;
} wl3_cost_fog_state;
typedef struct { int update, period; uint64_t update_ticks, latency_ticks, period_ticks; } wl3_cost_fog_done;
void wl3_cost_fog_scheduled(wl3_cost_fog_state *s, uint64_t at, uint64_t ticks);
wl3_cost_fog_done wl3_cost_fog_completed(wl3_cost_fog_state *s, uint64_t at, uint64_t ticks);
void wl3_cost_fog_add_done(wl3_cost_fog *f, wl3_cost_fog_done d, uint64_t complete_ticks, uint64_t frequency);

/* ---- frames: the drawn units' tick against WL3_LU_FRAME_BUDGET_US ---- */
/* One frame's ticks: the combat test's legs and the drawn units' work (their tick, the rooms' squares included, and
 * their share of FOWRenderers.UpdateNow, which is `share`); `spans` and `units_spans` (the timed spans inside `units`)
 * are counts. */
typedef struct { uint64_t tests, units, share, spans, units_spans; } wl3_cost_frame;
typedef struct {
    wl3_cost_dist tests, units, units_share, units_spans, spans;
    uint64_t frames, over_budget;
} wl3_cost_frames;
void wl3_cost_frame_note(wl3_cost_frames *f, const wl3_cost_frame *frame, uint64_t budget_ticks, uint64_t frequency);

/* ---- per fight ---- */
typedef struct {
    const void *zone;
    uint32_t id;
    int partial;
    unsigned segment;
    uint64_t start_at, spans, spans_noted;
    wl3_cost_fog fog;
    wl3_cost_tests tests[WL3_COST_CLASSES];
    wl3_cost_turn turn;
    wl3_cost_turns turns;
    wl3_cost_frames frames;
} wl3_cost_record;
void wl3_cost_record_restart(wl3_cost_record *r, uint64_t now);
#define WL3_COST_FIGHTS 4
typedef struct { wl3_cost_record f[WL3_COST_FIGHTS]; } wl3_cost_fights;
wl3_cost_record *wl3_cost_fight_find(wl3_cost_fights *t, const void *zone);
/* `ended` needs room for WL3_COST_FIGHTS indexes. */
size_t wl3_cost_fights_ended(const wl3_cost_fights *t, const void *const *zones, size_t n, size_t *ended);
wl3_cost_record *wl3_cost_fight_open(wl3_cost_fights *t, const void *zone, uint32_t id, uint64_t now, int partial);
void wl3_cost_fight_close(wl3_cost_fights *t, size_t i);

/* ---- the summary ---- */
typedef struct { uint64_t frequency, now; double span_ns; const char *why; } wl3_cost_context;
#define WL3_COST_LINES 15
size_t wl3_cost_line(const wl3_cost_record *r, const wl3_cost_context *c, unsigned line, char *out, size_t size);
