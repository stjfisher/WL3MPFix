#pragma once
#include <stdbool.h>
#include <stddef.h>

typedef enum { WL3_ASE_NO_ZONE, WL3_ASE_ZONE_ENDED, WL3_ASE_ZONE_IN_COMBAT } wl3_ase_zone;
typedef struct {
    int state;
    bool has_mob;
    wl3_ase_zone zone;
} wl3_ase_step;

typedef enum { WL3_ASE_RUN, WL3_ASE_END } wl3_ase_verdict;
wl3_ase_verdict wl3_ase_decide(wl3_ase_step step);

/* The pooled scratch lists the search holds from its target pick until the end of its square loop: the SimpleList
 * field in the coroutine and the AILogicTempArrays static that owns its array. clear: the base empties the array
 * before returning it (Array.Clear over the list's length). */
typedef struct {
    size_t field;
    size_t pool;
    bool clear;
    const char *field_name, *pool_name;
} wl3_ase_scratch;
#define WL3_ASE_SCRATCH_LISTS 6u
extern const wl3_ase_scratch wl3_ase_scratch_lists[WL3_ASE_SCRATCH_LISTS];

/* Bypassed searches already counted, by coroutine object. Every search's first step is state 0, so forgetting the
 * address there keeps a recycled object from passing for the search it replaced. */
#define WL3_ASE_LATCH 16u
typedef struct {
    const void *search[WL3_ASE_LATCH];
    unsigned next;
} wl3_ase_latch;
bool wl3_ase_latch_first(wl3_ase_latch *latch,const void *search);
void wl3_ase_latch_forget(wl3_ase_latch *latch,const void *search);

typedef enum { WL3_ASE_LINE_STOP, WL3_ASE_LINE_BYPASS, WL3_ASE_LINE_KINDS } wl3_ase_line;
bool wl3_ase_admit(unsigned written[WL3_ASE_LINE_KINDS],wl3_ase_line kind);
unsigned wl3_ase_budget(wl3_ase_line kind);
