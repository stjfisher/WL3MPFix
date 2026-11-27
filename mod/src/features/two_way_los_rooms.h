#pragma once
#include "two_way_los_units.h"
/* Rooms lit by the rule: in a fight whose rule isn't off, the squares within WL3_ROOM_RADIUS of each party character
 * (a Pc in the fight, not downed, with an active fog revealer) where a unit of the party's eye height would share sight
 * with it under the rule are lit in the fog as the fog would have lit them, and marked explored. The rooms' table, the
 * lit cells and the stamp are pure (two_way_los_rooms_logic.c); two_way_los_rooms.c tests the squares in the drawn
 * units' slice and stamps the fog's channels at each fog update. */

/* The squares within 30 m (20 squares of 1.5 m): Pc.LinkComponents (0x7F4700) gives every Pc's fog revealer that range
 * (fowRevealRange = 30, re/out/s9i6_los1.c Pc$$LinkComponents). */
#define WL3_ROOM_RADIUS 20
#define WL3_ROOM_MAX_OFFSETS 1300
#define WL3_ROOM_WORDS ((WL3_ROOM_MAX_OFFSETS+63)/64)
#define WL3_ROOM_SPAN (2*WL3_ROOM_RADIUS+1)
/* Measured live: every unit's eye (Targetable.targetCenter) sits exactly 1.0 m above its position. */
#define WL3_ROOM_EYE_HEIGHT_M 1.0f
#define WL3_ROOM_SLOTS 16
#define WL3_ROOM_ZONES 8
#define WL3_ROOM_BLUR_PASSES 4

typedef struct { signed char dx, dz; } wl3_room_offset;
/* Nearest first. */
size_t wl3_room_offsets(int radius, wl3_room_offset *out, size_t capacity);
/* index[(dz+R)*WL3_ROOM_SPAN+(dx+R)] is the offset's position in `o`, or -1. */
void wl3_room_offset_index(const wl3_room_offset *o, size_t n, short index[WL3_ROOM_SPAN*WL3_ROOM_SPAN]);

/* ---- the rooms ---- */
typedef enum { WL3_ROOM_START, WL3_ROOM_MOVE, WL3_ROOM_BLOCKERS, WL3_ROOM_RECHECK, WL3_ROOM_TRIGGERS } wl3_room_trigger;
/* `counter` is its fight's blocker counter (wl3_lu_zones_read). */
typedef struct { const void *mob, *zone; uint32_t zone_id, counter; int cx, cz; wl3_los_v3 eye; } wl3_room_member;
typedef struct { int cx, cz, valid; uint64_t lit[WL3_ROOM_WORDS], node[WL3_ROOM_WORDS]; } wl3_room_squares;
typedef struct {
    const void *mob, *zone;
    uint32_t counter;
    wl3_room_trigger trigger;
    int pending;
    size_t next;
    uint64_t start_us, finished_us;
    wl3_los_v3 start_eye, last_eye;
    wl3_room_squares work, shown;
} wl3_room;
typedef struct {
    uint64_t finished[WL3_ROOM_TRIGGERS], max_us[WL3_ROOM_TRIGGERS], sum_us[WL3_ROOM_TRIGGERS], restarts, party_us,
        squares, lit, stamps, stamp_us_sum, stamp_us_max, skipped, grey_max, grey_last, max_square_us, max_scan_us,
        unscanned;
    unsigned slices;
} wl3_room_stats;
typedef struct { const void *zone; uint32_t id; int party_waiting; uint64_t party_start_us; wl3_room_stats stats; } wl3_room_zone;
typedef struct {
    wl3_room room[WL3_ROOM_SLOTS];
    wl3_room_zone zone[WL3_ROOM_ZONES];
    size_t turn;
    int owed;
    uint64_t owed_since_us;
} wl3_rooms;
void wl3_room_reset(wl3_rooms *s);
/* All times come from one clock. Matches this frame's members to the rooms. A new member's room starts; one
 * that entered another square, or that is still (within WL3_LU_STILL_M of last frame's eye) more than WL3_LU_SETTLE_M
 * from the eye its room started from (as the drawn units re-key a unit that settles inside its square), changed fights
 * or whose fight's counter moved restarts, keeping its shown squares until the restart finishes; a room whose
 * character isn't a member any more is dropped. With nothing pending, the room finished longest ago, if that is at
 * least recheck_us ago, recomputes. Zones not in `live` are copied to `ended` and dropped. Returns the members past
 * the tables. */
unsigned wl3_room_observe(wl3_rooms *s, const wl3_room_member *m, size_t n, const void *const *live, size_t live_n,
                          uint64_t now_us, uint64_t recheck_us, wl3_room_zone *ended, size_t ended_capacity,
                          size_t *ended_count);
/* The next room to test a square of, round robin, a recheck only when nothing else is pending; -1 when none. */
int wl3_room_next(wl3_rooms *s);
void wl3_room_advance(wl3_rooms *s, int i, int has_node, int lit, uint64_t now_us, size_t offsets);
void wl3_room_drop(wl3_rooms *s, int i);
/* The caller notes each frame that skips the characters' scan; the next wl3_room_observe dates the rooms and party
 * waits it starts from the first such frame, so a room's time and a fight's party time include the wait for the scan.
 * Every frame calls one of the two notes, or a fight's slice label misses that frame's rule. */
void wl3_room_note_unscanned(wl3_rooms *s, uint64_t now_us, wl3_lu_slice_rule rule);
void wl3_room_note_scan(wl3_rooms *s, uint64_t us, wl3_lu_slice_rule rule);
void wl3_room_note_square(wl3_rooms *s, int i, uint64_t us);
int wl3_room_pending(const wl3_rooms *s);
int wl3_room_bit(const uint64_t *bits, size_t i);
int wl3_room_zone_of(const wl3_rooms *s, const void *zone);
/* 1 when square (x, z) is lit in a shown room, else 0. */
int wl3_room_square_lit(const wl3_rooms *s, const short *index, int x, int z);

/* ---- the lit cells and the stamp ---- */
/* Cells, inclusive; empty while x1 < x0. */
typedef struct { int x0, z0, x1, z1; } wl3_room_box;
typedef struct { size_t cells, squares, grey; wl3_room_box box; } wl3_room_marked;
#define WL3_ROOM_CELL_LIT 1u
#define WL3_ROOM_CELL_SQUARE 2u
/* Clears `mask` (g->cells bytes) and marks the cells under every shown room's lit squares, skipping squares whose centre
 * is off the grid. `grey` counts the lit squares whose centre cell `r` (the fog's visibility) leaves at 0. */
wl3_room_marked wl3_room_mark(const wl3_rooms *s, const wl3_room_offset *o, size_t n, const wl3_lu_grid *g,
                              const int32_t *r, uint8_t *mask);
/* The fog's channels (FOWSystem._channelR, _channelG, _channelGCopy, _colorBuffer) and this update's masks
 * (_tempNoneLineOfSightRedChannelToWhite, _tempLineOfSightEveryUpdateChannelToWhite, _cachedWhitePixels), each
 * size * size cells; last_row_start is FOWSystem._BufferSizeLastRowIndex. */
typedef struct {
    int32_t *r, *g, *g_copy;
    uint8_t *color;
    const uint8_t *red, *white, *cached;
    int size, last_row_start;
} wl3_room_fog;
/* Two buffers of size * size cells; the blur's values stay within 0-255. */
typedef struct { uint16_t *a, *b; } wl3_room_scratch;
/* Rebuilds R where the lit cells reach in WL3_ROOM_BLUR_PASSES passes of the game's blur as the fog's chain builds it
 * with the lit cells counted as white (the passes over red | white | cached | lit), and G there as the chain's RevealMap
 * then leaves it (255 under lit cells, else max(G, R)), into R, G, GCopy and the colour buffer's R and G. Never lowers R
 * or G. Returns the cells written. */
size_t wl3_room_stamp(const wl3_room_fog *f, const uint8_t *mask, wl3_room_box box, wl3_room_scratch scratch);
/* A stamp, and a stamp skipped, count in each fight that has a shown room. */
void wl3_room_note_stamp(wl3_rooms *s, wl3_room_marked m, uint64_t us);
void wl3_room_note_skip(wl3_rooms *s);

/* ---- runtime (two_way_los_rooms.c), main thread ---- */
int wl3_lr_active(void);
/* Whether the square at `at` is lit by a room (1 or 0), -1 while the feature is inactive. */
int wl3_lr_square_lit(wl3_los_v3 at);
typedef struct { unsigned rooms, pending; size_t lit_squares, grey_squares, stamps, skipped; uint64_t last_stamp_us; } wl3_lr_summary;
int wl3_lr_summary_read(wl3_lr_summary *out);
/* Local tests only (DebugHooks=1 and --wl3-local-test): turns the stamp off (0) or on (1) from the next fog update, or
 * reads the switch with -1; -1 outside local tests or while the feature is inactive. Off, the rooms are still computed
 * but neither lit nor marked explored. */
int wl3_lr_test_stamp(int on);
