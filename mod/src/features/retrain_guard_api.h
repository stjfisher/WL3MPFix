#pragma once
#include "log_cap.h"
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef struct {
    bool present, alive, in_party, has_stats;
} wl3_rg_pc_facts;

typedef enum { WL3_RG_PARTY_MISSING, WL3_RG_PARTY_GAP, WL3_RG_PARTY_OK } wl3_rg_party;

typedef enum {
    WL3_RG_KEEP,
    WL3_RG_EMPTY,
    WL3_RG_DESTROYED,
    WL3_RG_NO_PARTY,
    WL3_RG_NOT_IN_PARTY,
    WL3_RG_NO_STATS,
    WL3_RG_PARTY_HAS_GAP
} wl3_rg_verdict;

wl3_rg_verdict wl3_rg_pc_verdict(wl3_rg_pc_facts facts, wl3_rg_party party);
wl3_rg_party wl3_rg_party_state(const wl3_rg_pc_facts *members, size_t count, bool listed);
wl3_rg_verdict wl3_rg_record_verdict(bool present, wl3_rg_party party);
const char *wl3_rg_verdict_text(wl3_rg_verdict verdict);

#define WL3_RG_NAMED 6u
#define WL3_RG_LOG_LIMIT 50u
typedef struct {
    wl3_rg_verdict why;
    uint32_t net;
    int runtime;
} wl3_rg_dropped_pc;
typedef struct {
    wl3_rg_verdict why;
    const char *name;
} wl3_rg_dropped_record;
/* The first WL3_RG_NAMED drops of each list are named; the line counts the rest. */
typedef struct {
    const wl3_rg_dropped_pc *pcs;
    size_t pcs_dropped, pcs_total;
    const wl3_rg_dropped_record *records;
    size_t records_dropped, records_total;
    size_t unremoved;
    bool last;
} wl3_rg_line;
size_t wl3_rg_format(char *out, size_t cap, const wl3_rg_line *line);

typedef enum { WL3_RG_ON_SAVE_LOAD, WL3_RG_ON_SKIPPED_SCREEN } wl3_rg_occasion;
typedef struct {
    size_t trades, characters, records;
} wl3_rg_cleared;
size_t wl3_rg_format_clear(char *out, size_t cap, wl3_rg_occasion occasion, bool done, const wl3_rg_cleared *counts, bool host);

/* Game thread. Clears pcsRetrained and pcDataRetrained of every active PartyMemberTrade and logs it as
 * wl3_rg_format_clear words it. 0 when the feature is off or the lists couldn't be found or cleared. */
int wl3_retrain_guard_clear(wl3_rg_occasion occasion);
