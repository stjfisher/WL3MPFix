#include "car_path_push_logic.h"
#include <stdio.h>
#include <string.h>

static wl3_cpush_move then(wl3_cpush_line *l, wl3_cpush_walk walk, wl3_cpush_move next) {
    l->walk = walk;
    return next;
}
wl3_cpush_move wl3_cpush_start(const wl3_cpush_copy *c, bool bypassed, wl3_cpush_line *l) {
    l->warp = WL3_CPUSH_WARP_UNTRIED;
    if (!c->alive) return then(l, WL3_CPUSH_NO_WALK_GONE, WL3_CPUSH_STOP);
    if (c->dead) return then(l, WL3_CPUSH_NO_WALK_DEAD, WL3_CPUSH_STOP);
    if (c->kind == WL3_CPUSH_VEHICLE) return then(l, WL3_CPUSH_NO_WALK_VEHICLE, WL3_CPUSH_STOP);
    if (!c->has_agent) return then(l, WL3_CPUSH_NO_WALK_AGENTLESS, WL3_CPUSH_STOP);
    if (bypassed) return then(l, WL3_CPUSH_NO_WALK_BYPASSED, WL3_CPUSH_STOP);
    if (c->downed) return then(l, WL3_CPUSH_NO_WALK_DOWNED, WL3_CPUSH_WARP);
    /* Not the walk: CommandMove would skip its move and clear the flag, which a script set for the move after it. */
    if (c->skip_next_move) return then(l, WL3_CPUSH_NO_WALK_SKIP_FLAG, WL3_CPUSH_WARP);
    return then(l, WL3_CPUSH_WALK_TO_TRY, WL3_CPUSH_WALK);
}
wl3_cpush_move wl3_cpush_walked(wl3_cpush_line *l, bool raised, bool queued) {
    if (raised) return then(l, WL3_CPUSH_WALK_RAISED, WL3_CPUSH_WARP);
    if (!queued) return then(l, WL3_CPUSH_WALK_NOT_QUEUED, WL3_CPUSH_WARP);
    return then(l, WL3_CPUSH_WALKED, WL3_CPUSH_STOP);
}
bool wl3_cpush_walk_skipped(const wl3_cpush_line *l) { return l->walk == WL3_CPUSH_NO_WALK_DOWNED || l->walk == WL3_CPUSH_NO_WALK_SKIP_FLAG; }
void wl3_cpush_warped(wl3_cpush_line *l, bool raised, const float *now) {
    if (now && wl3_cpush_landed(now, l->to)) l->warp = raised ? WL3_CPUSH_LANDED_RAISING : WL3_CPUSH_LANDED;
    else l->warp = !now ? WL3_CPUSH_POSITION_UNREAD : raised ? WL3_CPUSH_WARP_RAISED : WL3_CPUSH_NOT_LANDED;
}

wl3_cpush_outcome wl3_cpush_outcome_of(const wl3_cpush_line *l) {
    switch (l->walk) {
    case WL3_CPUSH_WALK_TO_TRY:
    case WL3_CPUSH_NO_WALK_GONE:
    case WL3_CPUSH_NO_WALK_DEAD:
    case WL3_CPUSH_NO_WALK_VEHICLE:
    case WL3_CPUSH_NO_WALK_AGENTLESS: return WL3_CPUSH_ENDS_LEFT;
    case WL3_CPUSH_NO_WALK_BYPASSED: return WL3_CPUSH_ENDS_BYPASSED;
    case WL3_CPUSH_WALKED: return WL3_CPUSH_ENDS_WALKING;
    case WL3_CPUSH_NO_WALK_DOWNED:
    case WL3_CPUSH_NO_WALK_SKIP_FLAG:
    case WL3_CPUSH_WALK_RAISED:
    case WL3_CPUSH_WALK_NOT_QUEUED: break;
    }
    switch (l->warp) {
    case WL3_CPUSH_LANDED:
    case WL3_CPUSH_LANDED_RAISING: return WL3_CPUSH_ENDS_WARPED;
    case WL3_CPUSH_WARP_UNTRIED:
    case WL3_CPUSH_WARP_RAISED:
    case WL3_CPUSH_NOT_LANDED:
    case WL3_CPUSH_POSITION_UNREAD: break;
    }
    return WL3_CPUSH_ENDS_LEFT;
}
bool wl3_cpush_takes_square(const wl3_cpush_copy *c, const wl3_cpush_line *l) {
    switch (wl3_cpush_outcome_of(l)) {
    case WL3_CPUSH_ENDS_WALKING:
    case WL3_CPUSH_ENDS_WARPED: return c->in_fight;
    case WL3_CPUSH_ENDS_LEFT:
    case WL3_CPUSH_ENDS_BYPASSED: return false;
    }
    return false;
}

bool wl3_cpush_landed(const float at[3], const float to[3]) {
    float dx = at[0] - to[0], dz = at[2] - to[2];
    return dx * dx + dz * dz <= WL3_CPUSH_LANDED_U * WL3_CPUSH_LANDED_U;
}
bool wl3_cpush_same_destination(const float a[3], const float b[3]) {
    float dx = a[0] - b[0], dy = a[1] - b[1], dz = a[2] - b[2];
    return dx * dx + dy * dy + dz * dz <= WL3_CPUSH_SAME_DESTINATION_U * WL3_CPUSH_SAME_DESTINATION_U;
}

static const char *kind_text(wl3_cpush_kind k) {
    switch (k) {
    case WL3_CPUSH_NPC: return "NPC";
    case WL3_CPUSH_PC: return "PC";
    case WL3_CPUSH_VEHICLE: return "vehicle";
    }
    return "?";
}
static const char *cause_text(wl3_cpush_cause c) {
    switch (c) {
    case WL3_CPUSH_NO_ZONE: return "no fight grid here";
    case WL3_CPUSH_SHORT_SEARCH: return "its search on this peer's grid found under 2 nodes";
    }
    return "?";
}
static const char *walk_text(wl3_cpush_walk w) {
    switch (w) {
    case WL3_CPUSH_WALK_TO_TRY: return "its walk wasn't run";
    case WL3_CPUSH_NO_WALK_GONE: return "its object is destroyed";
    case WL3_CPUSH_NO_WALK_DEAD: return "it is dead";
    case WL3_CPUSH_NO_WALK_VEHICLE: return "it is a vehicle, whose grid footprint a walk wouldn't move";
    case WL3_CPUSH_NO_WALK_AGENTLESS: return "it has no NavMesh agent";
    case WL3_CPUSH_NO_WALK_BYPASSED: return "in the base game";
    case WL3_CPUSH_NO_WALK_DOWNED: return "it is downed (unconscious or incapacitated), so it can't walk";
    case WL3_CPUSH_NO_WALK_SKIP_FLAG: return "a walk would spend the skip of its next move that a script set";
    case WL3_CPUSH_WALK_RAISED: return "its walk raised";
    case WL3_CPUSH_WALK_NOT_QUEUED: return "its walk queued no move (it can't move here)";
    case WL3_CPUSH_WALKED: return "it walked";
    }
    return "?";
}
static const char *warp_text(wl3_cpush_warp w) {
    switch (w) {
    case WL3_CPUSH_WARP_UNTRIED: return "its agent's warp wasn't tried";
    case WL3_CPUSH_LANDED:
    case WL3_CPUSH_LANDED_RAISING: return "its agent warped it";
    case WL3_CPUSH_WARP_RAISED: return "its agent's warp raised before moving it";
    case WL3_CPUSH_NOT_LANDED: return "its agent didn't warp it (a disabled agent, or a spot off the NavMesh)";
    case WL3_CPUSH_POSITION_UNREAD: return "its position couldn't be read after its agent's warp";
    }
    return "?";
}
static const char *square_text(wl3_cpush_square s) {
    switch (s) {
    case WL3_CPUSH_SQUARE_KEPT: return "";
    case WL3_CPUSH_SQUARE_TAKEN: return " and takes that square";
    case WL3_CPUSH_SQUARE_NOT_SET: return " (its square couldn't be set)";
    }
    return "?";
}
static size_t ended(char *out, size_t cap, int n) {
    if (n < 0) {
        out[0] = 0;
        return 0;
    }
    return (size_t)n < cap ? (size_t)n : cap - 1;
}
static int end_of_line(char *out, size_t cap, const wl3_cpush_line *l) {
    const char *square = square_text(l->square), *walk = walk_text(l->walk), *warp = warp_text(l->warp);
    switch (wl3_cpush_outcome_of(l)) {
    case WL3_CPUSH_ENDS_WALKING: return snprintf(out, cap, "it walks there%s", square);
    case WL3_CPUSH_ENDS_WARPED:
        return snprintf(out, cap, "it is warped there through its agent%s%s, as %s",
                        l->warp == WL3_CPUSH_LANDED_RAISING ? " (its warp raised after moving it)" : "", square, walk);
    case WL3_CPUSH_ENDS_BYPASSED: return snprintf(out, cap, "it stays, as %s", walk);
    case WL3_CPUSH_ENDS_LEFT: break;
    }
    if (l->warp == WL3_CPUSH_WARP_UNTRIED) return snprintf(out, cap, "it stays, as %s", walk);
    if (l->warp == WL3_CPUSH_POSITION_UNREAD) return snprintf(out, cap, "it counts as staying: %s; the warp was tried as %s", warp, walk);
    return snprintf(out, cap, "it stays, as %s; the warp was tried as %s", warp, walk);
}
size_t wl3_cpush_format(char *out, size_t cap, const wl3_cpush_line *l) {
    char at[64];
    int n;
    if (!out || !cap) return 0;
    if (l->has_at) snprintf(at, sizeof(at), "at (%.2f,%.2f,%.2f)", (double)l->at[0], (double)l->at[1], (double)l->at[2]);
    else snprintf(at, sizeof(at), "at an unread position");
    n = snprintf(out, cap, "%snet=%u (%s) %s: the host's push sends it to (%.2f,%.2f,%.2f) and this peer's copy didn't move (%s); ",
                 wl3_cpush_outcome_of(l) == WL3_CPUSH_ENDS_BYPASSED ? "LOCAL TEST bypass: " : "", l->net, kind_text(l->kind), at, (double)l->to[0],
                 (double)l->to[1], (double)l->to[2], cause_text(l->cause));
    if (n < 0 || (size_t)n >= cap) return ended(out, cap, n);
    return ended(out, cap, n + end_of_line(out + n, cap - (size_t)n, l));
}

void wl3_cpush_count(wl3_cpush_counts *counts, const wl3_cpush_line *l) {
    switch (wl3_cpush_outcome_of(l)) {
    case WL3_CPUSH_ENDS_WALKING: ++counts->walked; break;
    case WL3_CPUSH_ENDS_WARPED: ++counts->warped; break;
    case WL3_CPUSH_ENDS_LEFT: ++counts->left; break;
    case WL3_CPUSH_ENDS_BYPASSED: ++counts->bypassed; break;
    }
}
