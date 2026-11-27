#pragma once
#include "../core/il2cpp.h"
#include "handler_throw_logic.h"

#define WL3_HT_LOST_LINES 8u

/* Main thread only. */
typedef struct {
    const char *prefix, *rest, *count_place, *details_ending;
    wl3_ht_budget budget;
    unsigned lost_lines;
} wl3_ht_reports;

void wl3_ht_bind(const wl3_ht_reports *r);

/* frame is the message's bytes from its header on (n of them, at least the first WL3_HT_KEY_BYTES when it has them). */
void wl3_ht_report(wl3_ht_reports *r, const unsigned char *frame, size_t n, const char *batch, unsigned index, unsigned count, int32_t channel,
                   Il2CppObject *thrown);
void wl3_ht_write_due_count(wl3_ht_reports *r);
bool wl3_ht_admit_lost_line(wl3_ht_reports *r, bool *last);

extern uint64_t (*wl3_ht_now_ms)(void);
