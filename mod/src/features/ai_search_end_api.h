#pragma once
#include <stdint.h>

typedef struct {
    uint32_t ended;
    uint32_t lists_returned;
    uint32_t return_failures;
    uint32_t bypassed; /* searches, each once however many of its steps the bypass let run after its fight was over */
} wl3_ase_counters;

int wl3_ase_active(void);
void wl3_ase_read(wl3_ase_counters *out);
int wl3_ase_debug_bypass(int bypass);
/* Local tests only, else 0: QPC time inside the coroutine's base-game steps. */
int wl3_ase_debug_timing(int on,int reset);
void wl3_ase_step_times(uint64_t *ticks,uint64_t *steps,uint64_t *max_ticks);
