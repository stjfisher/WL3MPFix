#pragma once
#include "car_path_guard_logic.h"

/* The build a zone's closed set came from, as car_path_trace's GenerateClosed hook recorded it. */
typedef struct {
    bool known;
    void *mob;
    uint32_t caller_rva;
} wl3_cpg_built;

/* Main thread. */
int wl3_cpg_probe_bind(void);
/* Finds a node the way Search finds its start and goal. */
void *wl3_cpg_probe_node_at(const float pos[3]);
/* The footprint of a mob of this shape centred on node, read from the zone's closed set, closedButCanMoveThrough,
 * maxSquareSizes and mobLocations, the party's downed PCs and the level's blockers and doors, with each closed square's
 * cause. built's mob (the zone's stamp standing in when it isn't known) decides whether cover counts. It calls no build
 * or search and writes nothing: it reads the blockers' cachedNodes instead of calling GetBlockedNodes, which fills that
 * cache on its first call. A NULL node gives a footprint not found, an unbound probe unread cells. */
void wl3_cpg_probe(void *zone, void *node, int shape, const wl3_cpg_built *built, wl3_cpg_footprint *out);
wl3_cpg_ref wl3_cpg_probe_ref(void *mob);
