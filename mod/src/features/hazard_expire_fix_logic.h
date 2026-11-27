#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef enum { WL3_HZX_DISABLES_COLLIDER, WL3_HZX_TRAIL_HAS_NONE, WL3_HZX_SKIPS_MISSING } wl3_hzx_step;
wl3_hzx_step wl3_hzx_collider_step(bool is_trail, bool has_collider);

#define WL3_HZX_RET_DEATH_ACTIONS 0x8197CDu
const char *wl3_hzx_caller_name(uint32_t return_rva);

#define WL3_HZX_LOG_LIMIT 20u
typedef struct {
    const char *name;
    uint32_t net;
    bool net_known;
} wl3_hzx_who;
typedef struct {
    wl3_hzx_who hazard;
    const wl3_hzx_who *dying;
    uint32_t caller_rva; /* 0 outside the GameAssembly image */
    unsigned count;
    bool last;
} wl3_hzx_line;
size_t wl3_hzx_format(char *out, size_t cap, const wl3_hzx_line *line);
