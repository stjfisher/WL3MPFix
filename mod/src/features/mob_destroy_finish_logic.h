#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* Mob.OnDestroy goes through the exception-catching invoke only inside the entry hook's own OnDestroy for the same
 * character, the frame that raises what was caught again; anywhere else a caught exception would be swallowed. */
typedef enum { WL3_MDF_DIRECT, WL3_MDF_CAUGHT } wl3_mdf_route;
wl3_mdf_route wl3_mdf_route_for(bool active, const void *frame_mob, const void *mob);

typedef enum { WL3_MDF_NPC, WL3_MDF_PC } wl3_mdf_kind;
#define WL3_MDF_LOG_LIMIT 20u
typedef struct {
    wl3_mdf_kind kind;
    const char *exception, *name, *uid;
    uint32_t net;
    bool last;
} wl3_mdf_line;
size_t wl3_mdf_format_caught(char *out, size_t cap, const wl3_mdf_line *line);
size_t wl3_mdf_format_replaced(char *out, size_t cap, const wl3_mdf_line *line);
