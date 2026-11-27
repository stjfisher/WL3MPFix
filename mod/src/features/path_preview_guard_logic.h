#pragma once
#include <stdbool.h>
#include <stdint.h>

typedef enum { WL3_PPG_ADD_PATH, WL3_PPG_SKIP_PATH } wl3_ppg_verdict;
wl3_ppg_verdict wl3_ppg_decide(bool has_path);

#define WL3_PPG_REPEAT_MS 1000u
typedef struct {
    uint32_t user_net, target_net;
    uint64_t last_hit;
    unsigned lines;
} wl3_ppg_lines;
typedef enum { WL3_PPG_QUIET, WL3_PPG_WRITE, WL3_PPG_WRITE_LAST } wl3_ppg_line;
wl3_ppg_line wl3_ppg_admit(wl3_ppg_lines *site, uint32_t user_net, uint32_t target_net, uint64_t now, unsigned budget);
