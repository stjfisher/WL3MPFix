#pragma once
#include <stddef.h>
#include <stdint.h>
/* The fog copy. FOWSystem._rawTextureData is the fog texture's own CPU memory (Texture2D.GetRawTextureData), which the
 * screen's fog comes from, and the field through which every CPU reader of the fog's visibility and explored marks
 * reads it. While the copy is held, the field points at a mod-owned copy of that memory instead, refreshed after each
 * texture reload, so the drawn units' stamps (two_way_los_units) reach those readers and never the texture. */

#define WL3_FC_MAX_TEXTURE_SIZE 1024
#define WL3_FC_UPDATE_TIMES 32u
#define WL3_FC_MAX_PARKED 4u

typedef enum {
    WL3_FC_FITS, WL3_FC_DISPOSED, WL3_FC_NO_TEXTURE, WL3_FC_SIZE_DISAGREES, WL3_FC_TOO_LARGE, WL3_FC_RESIZED
} wl3_fc_fit;
wl3_fc_fit wl3_fc_fit_of(int disposed, const void *buffer, int length, int size, size_t held_cells);
const char *wl3_fc_fit_text(wl3_fc_fit fit);

typedef enum { WL3_FC_UNHELD, WL3_FC_HELD_HERE, WL3_FC_HELD_ELSEWHERE } wl3_fc_holder;
typedef enum { WL3_FC_KEEP, WL3_FC_POINT, WL3_FC_REFRESH, WL3_FC_RELEASE, WL3_FC_TAKE_OVER } wl3_fc_action;
typedef enum {
    WL3_FC_BY_NONE, WL3_FC_BY_INSTANCE, WL3_FC_BY_SWITCH, WL3_FC_BY_FIT, WL3_FC_BY_FIELD, WL3_FC_BY_TEARDOWN,
    WL3_FC_BY_PARKED
} wl3_fc_reason;
typedef struct {
    wl3_fc_holder holder; int ticks_here, reloaded, wanted, field_is_copy, can_park; wl3_fc_fit fit;
} wl3_fc_view;
/* The texture holds no stamp only right after a reload, so a copy is made then (POINT, REFRESH, TAKE_OVER). */
typedef struct { wl3_fc_action action; wl3_fc_reason reason; } wl3_fc_step;
wl3_fc_step wl3_fc_decide(wl3_fc_view v);
const char *wl3_fc_reason_text(wl3_fc_reason reason);

typedef struct { uint64_t copies, sum_us, max_us, last_us; } wl3_fc_cost;
void wl3_fc_cost_note(wl3_fc_cost *c, uint64_t us);
typedef struct { uint32_t ms[WL3_FC_UPDATE_TIMES]; unsigned count; } wl3_fc_times;
void wl3_fc_times_note(wl3_fc_times *t, uint32_t ms_of_day);
size_t wl3_fc_times_recent(const wl3_fc_times *t, uint32_t *out, size_t capacity);

/* ---- runtime (two_way_los_fog_copy.c), main thread ---- */
/* The cost is since the copy was last put in place; the reload times are noted in local tests only. */
typedef struct {
    int switched_on, held, size;
    unsigned parked;
    uint64_t points, releases;
    wl3_fc_cost cost;
    wl3_fc_times reloads;
} wl3_fc_summary;
int wl3_fc_summary_read(wl3_fc_summary *out);
/* Local tests only (DebugHooks=1 and --wl3-local-test): turns the copy off (0) or on (1) from the next fog reload, or
 * reads the switch with -1; -1 outside local tests or while the feature is inactive. */
int wl3_fc_test_switch(int on);
