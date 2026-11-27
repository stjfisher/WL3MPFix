#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef enum { WL3_CPUSH_NPC, WL3_CPUSH_PC, WL3_CPUSH_VEHICLE } wl3_cpush_kind;
typedef enum { WL3_CPUSH_NO_ZONE, WL3_CPUSH_SHORT_SEARCH } wl3_cpush_cause;

typedef struct {
    bool alive, dead, downed, has_agent, skip_next_move, in_fight;
    wl3_cpush_kind kind;
} wl3_cpush_copy;

typedef enum {
    WL3_CPUSH_WALK_TO_TRY,
    WL3_CPUSH_NO_WALK_GONE,
    WL3_CPUSH_NO_WALK_DEAD,
    WL3_CPUSH_NO_WALK_VEHICLE,
    WL3_CPUSH_NO_WALK_AGENTLESS,
    WL3_CPUSH_NO_WALK_BYPASSED,
    WL3_CPUSH_NO_WALK_DOWNED,
    WL3_CPUSH_NO_WALK_SKIP_FLAG,
    WL3_CPUSH_WALK_RAISED,
    WL3_CPUSH_WALK_NOT_QUEUED,
    WL3_CPUSH_WALKED
} wl3_cpush_walk;
typedef enum {
    WL3_CPUSH_WARP_UNTRIED,
    WL3_CPUSH_LANDED,
    WL3_CPUSH_LANDED_RAISING,
    WL3_CPUSH_WARP_RAISED,
    WL3_CPUSH_NOT_LANDED,
    WL3_CPUSH_POSITION_UNREAD
} wl3_cpush_warp;
typedef enum { WL3_CPUSH_SQUARE_KEPT, WL3_CPUSH_SQUARE_TAKEN, WL3_CPUSH_SQUARE_NOT_SET } wl3_cpush_square;

typedef struct {
    uint32_t net;
    wl3_cpush_kind kind;
    bool has_at;
    float at[3], to[3];
    wl3_cpush_cause cause;
    wl3_cpush_walk walk;
    wl3_cpush_warp warp;
    wl3_cpush_square square;
} wl3_cpush_line;

typedef enum { WL3_CPUSH_WALK, WL3_CPUSH_WARP, WL3_CPUSH_STOP } wl3_cpush_move;
wl3_cpush_move wl3_cpush_start(const wl3_cpush_copy *c, bool bypassed, wl3_cpush_line *l);
wl3_cpush_move wl3_cpush_walked(wl3_cpush_line *l, bool raised, bool queued);
bool wl3_cpush_walk_skipped(const wl3_cpush_line *l);
/* MobNetworkNavMeshAgent.Warp returns nothing and moves nothing while its NavMeshAgent is disabled, and its last step,
 * Mob.FinishedMoving, can raise after the move, so a warp is judged by where the copy then stands (now, or NULL when
 * that couldn't be read). */
void wl3_cpush_warped(wl3_cpush_line *l, bool raised, const float *now);

typedef enum { WL3_CPUSH_ENDS_WALKING, WL3_CPUSH_ENDS_WARPED, WL3_CPUSH_ENDS_LEFT, WL3_CPUSH_ENDS_BYPASSED } wl3_cpush_outcome;
wl3_cpush_outcome wl3_cpush_outcome_of(const wl3_cpush_line *l);
bool wl3_cpush_takes_square(const wl3_cpush_copy *c, const wl3_cpush_line *l);

#define WL3_CPUSH_LANDED_U 0.25f
bool wl3_cpush_landed(const float at[3], const float to[3]);
#define WL3_CPUSH_SAME_DESTINATION_U 0.01f
bool wl3_cpush_same_destination(const float a[3], const float b[3]);

size_t wl3_cpush_format(char *out, size_t cap, const wl3_cpush_line *l);

typedef struct {
    unsigned walked, warped, left, bypassed;
} wl3_cpush_counts;
void wl3_cpush_count(wl3_cpush_counts *counts, const wl3_cpush_line *l);
