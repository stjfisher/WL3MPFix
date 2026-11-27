#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define WL3_SXP_LOOK_MS 250u
/* An estimate, not measured: the host's local client runs a message a frame or two after it is sent
 * (docs/DECISIONS.md t87-prepare-flag-D10), and the waiting script resumes on a later frame. */
#define WL3_SXP_GRANT_GAP_FRAMES 4u
#define WL3_SXP_QUIET_FRAMES (3u * WL3_SXP_GRANT_GAP_FRAMES)
/* The largest party wl3_mo_party_humans counts. */
#define WL3_SXP_PARTY_BOUND 7u
#define WL3_SXP_CAP_FRAMES (2u * WL3_SXP_PARTY_BOUND * WL3_SXP_GRANT_GAP_FRAMES)
bool wl3_sxp_settled(uint32_t frame, uint32_t first_grant, uint32_t last_grant);

enum { WL3_SXP_GRANT = 1u, WL3_SXP_LOAD = 2u, WL3_SXP_TURNED_ON = 4u };
typedef struct { bool host, in_game, option_on; } wl3_sxp_world;
typedef struct { bool seen, in_game, option_on; } wl3_sxp_memory;
typedef struct {
    unsigned triggers;
    bool keep_grants;
} wl3_sxp_verdict;
wl3_sxp_verdict wl3_sxp_decide(wl3_sxp_world now, unsigned grants, wl3_sxp_memory *last);

#define WL3_SXP_MAX 16
/* What Pc.CmdAddXp would do with a grant to the entry: add it, return at once (a Car, the Kodiak), or throw (no
 * Stats). LEVEL_UNKNOWN: LevelXpTable.GetXpToLevel failed for it, so its level-up can't be decided. */
typedef enum { WL3_SXP_TAKES_XP, WL3_SXP_KODIAK, WL3_SXP_NO_STATS, WL3_SXP_LEVEL_UNKNOWN } wl3_sxp_kind;
const char *wl3_sxp_kind_label(wl3_sxp_kind kind);
typedef struct {
    const void *pc;
    wl3_sxp_kind kind;
    int xp;
    int next_level_xp;
} wl3_sxp_pc;
typedef struct { size_t index; int from, to; bool levels_up; } wl3_sxp_raise;
typedef struct {
    size_t count;
    size_t unread;
    size_t takers;
    bool has_highest;
    size_t highest;
    size_t raise_count;
    wl3_sxp_raise raise[WL3_SXP_MAX];
} wl3_sxp_plan;
void wl3_sxp_plan_build(const wl3_sxp_pc *pcs, size_t n, size_t unread, wl3_sxp_plan *plan);

typedef struct {
    unsigned triggers;
    unsigned grants;
    const char *first_name;
    uint32_t first_net;
    int first_added;
} wl3_sxp_cause;
typedef struct {
    const char *name;
    uint32_t net;
    int level_from, level_to;
    bool xp_rpc_failed;
    bool level_up_failed;
} wl3_sxp_seen;
size_t wl3_sxp_line(unsigned sync, const wl3_sxp_cause *cause, const wl3_sxp_pc *pcs, const wl3_sxp_seen *seen,
                    const wl3_sxp_plan *plan, char *out, size_t capacity);
