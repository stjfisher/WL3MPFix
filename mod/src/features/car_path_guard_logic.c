#include "car_path_guard_logic.h"
#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

bool wl3_cpg_clears(const void *stamp_before, const void *moved, int shape) { return moved && shape != WL3_CPG_SHAPE_ONE && stamp_before != moved; }
bool wl3_cpg_path_usable(int count) { return count >= 2; }
wl3_cpg_set_use wl3_cpg_use(bool start_is_goal, const void *stamp_before, const void *stamp_after, const void *mob) {
    if (start_is_goal) return WL3_CPG_SET_UNUSED;
    return stamp_before == mob ? WL3_CPG_SET_REUSED : stamp_after == mob ? WL3_CPG_SET_REBUILT : WL3_CPG_SET_UNUSED;
}

static const char *ref_text(const wl3_cpg_ref *r, char *buf, size_t cap) {
    switch (r->kind) {
    case WL3_CPG_REF_NONE: return "none";
    case WL3_CPG_REF_NET: snprintf(buf, cap, "net=%u", r->net); return buf;
    case WL3_CPG_REF_GONE: return "a destroyed mob";
    case WL3_CPG_REF_UNKNOWN: return "unknown";
    }
    return "unknown";
}
static size_t ended(char *out, size_t cap, int n) {
    if (n < 0) {
        out[0] = 0;
        return 0;
    }
    return (size_t)n < cap ? (size_t)n : cap - 1;
}
size_t wl3_cpg_format_cleared(char *out, size_t cap, uint32_t moved, int shape, const wl3_cpg_ref *stamp_before) {
    char stamp[24];
    if (!out || !cap) return 0;
    return ended(out, cap,
                 snprintf(out, cap, "net=%u (shape %d) finished moving on a closed set stamped for %s, so the stamp is cleared and its next search rebuilds the set",
                          moved, shape, ref_text(stamp_before, stamp, sizeof(stamp))));
}

int wl3_cpg_radius(int shape) { return shape == 1 ? 1 : shape == 2 || shape == 3 ? 2 : 0; }
bool wl3_cpg_covers(int center_x, int center_z, int shape, int x, int z) {
    int r = wl3_cpg_radius(shape);
    return abs(x - center_x) <= r && abs(z - center_z) <= r;
}
int wl3_cpg_size_needed(int shape) { return shape == 1 || shape == 2 ? 2 * shape + 1 : 0; }

bool wl3_cpg_path_through(bool has_car, bool is_game_car, bool is_npc, bool npc_flag) { return (has_car && is_game_car) || (is_npc && npc_flag); }

wl3_cpg_motion wl3_cpg_motion_of(const wl3_cpg_spawn *s) {
    bool patrols;
    if (!s->live_spawner) return WL3_CPG_MOTION_STATIONARY;
    if (s->wander == WL3_CPG_PART_UNREAD || s->patrol == WL3_CPG_PART_UNREAD) return WL3_CPG_MOTION_UNREAD;
    patrols = s->patrol == WL3_CPG_PART_FOUND && s->live_points > 0;
    if (patrols && s->live_points > 1 && s->loop_mode >= 0 && s->loop_mode <= WL3_CPG_LOOP_RANDOM) return WL3_CPG_MOTION_PATROLS;
    if (s->wander == WL3_CPG_PART_FOUND) return WL3_CPG_MOTION_WANDERS;
    return patrols ? WL3_CPG_MOTION_PATROL_ENDS : WL3_CPG_MOTION_STATIONARY;
}
bool wl3_cpg_critter_in_scope(const wl3_cpg_critter *c) {
    return c->for_car && c->has_car && c->shape == WL3_CPG_SHAPE_ONE && c->state == WL3_CPG_STATE_ALIVE && c->ambient;
}
wl3_cpg_critter_verdict wl3_cpg_critter_decide(const wl3_cpg_critter *c) {
    if (!wl3_cpg_critter_in_scope(c)) return WL3_CPG_CRITTER_CLOSED;
    return c->mobility == WL3_CPG_MOBILITY_CAN && (c->motion == WL3_CPG_MOTION_PATROLS || c->motion == WL3_CPG_MOTION_WANDERS) ? WL3_CPG_CRITTER_OPEN
                                                                                                                           : WL3_CPG_CRITTER_KEPT;
}
bool wl3_cpg_critter_news(const wl3_cpg_critters_seen *s, uintptr_t npc, int x, int z, wl3_cpg_critter_verdict v) {
    for (unsigned i = 0; i < WL3_CPG_CRITTERS_SEEN; ++i) {
        const wl3_cpg_critter_note *n = &s->held[i];
        if (n->npc == npc) return n->x != x || n->z != z || n->verdict != v;
    }
    return true;
}
void wl3_cpg_critter_seen(wl3_cpg_critters_seen *s, uintptr_t npc, int x, int z, wl3_cpg_critter_verdict v) {
    wl3_cpg_critter_note *n = NULL;
    for (unsigned i = 0; i < WL3_CPG_CRITTERS_SEEN && !n; ++i)
        if (s->held[i].npc == npc) n = &s->held[i];
    if (!n) {
        n = &s->held[s->next];
        s->next = (s->next + 1u) % WL3_CPG_CRITTERS_SEEN;
    }
    n->npc = npc;
    n->x = x;
    n->z = z;
    n->verdict = v;
}
static const char *critter_kept_why(const wl3_cpg_critter *c) {
    if (c->mobility == WL3_CPG_MOBILITY_UNREAD)
        return "unreadable: its Npc.IsAbleToMove (no AIBehaviour_NpcCombat or aiWeights); the run-over would deal it its maximum hit points";
    if (c->mobility != WL3_CPG_MOBILITY_CAN) return "can't move (aiWeights.canMove false); the run-over would deal it its maximum hit points";
    switch (c->motion) {
    case WL3_CPG_MOTION_UNREAD: return "unreadable: its spawner's SpawnerModifierWander or SpawnerModifierPatrol lookup failed; as in the base game";
    case WL3_CPG_MOTION_PATROL_ENDS:
        return "stationary once its patrol ends (one live point, or a loopMode that doesn't repeat, such as PathOnce; no SpawnerModifierWander); as in "
               "the base game";
    default:
        return "stationary (no live spawner, or one with no SpawnerModifierWander and no SpawnerModifierPatrol with a live point); as in the base "
               "game";
    }
}
size_t wl3_cpg_format_critter(char *out, size_t cap, uint32_t npc, int x, int z, const wl3_cpg_critter *c, wl3_cpg_critter_verdict v) {
    const char *moves = c->motion == WL3_CPG_MOTION_PATROLS ? "patrols (a SpawnerModifierPatrol route that repeats)" : "wanders (SpawnerModifierWander)";
    if (!out || !cap) return 0;
    switch (v) {
    case WL3_CPG_CRITTER_OPEN:
        return ended(out, cap,
                     snprintf(out, cap, "net=%u, a one-square ambient NPC at [%d,%d], %s, isn't closed in Game.car's build, as one-square fight mobs aren't; "
                                        "the commanding peer's push moves it off the path and its own AI brings it back",
                              npc, x, z, moves));
    case WL3_CPG_CRITTER_KEPT:
        return ended(out, cap,
                     snprintf(out, cap, "net=%u, a one-square ambient NPC at [%d,%d], stays closed in Game.car's build: %s", npc, x, z, critter_kept_why(c)));
    case WL3_CPG_CRITTER_CLOSED: break;
    }
    return ended(out, cap, snprintf(out, cap, "net=%u at [%d,%d]", npc, x, z));
}
wl3_cpg_cause wl3_cpg_explain(wl3_cpg_cell_state state, const wl3_cpg_facts *f, bool path_through) {
    wl3_cpg_cause c = {WL3_CPG_BY_NONE, {WL3_CPG_REF_NONE, 0}, 0};
    switch (state) {
    case WL3_CPG_CELL_OCCUPIED:
        c.kind = f->located_unread ? WL3_CPG_BY_LOCATIONS_UNREAD : WL3_CPG_BY_NO_MOB;
        if (f->located) {
            c.kind = WL3_CPG_BY_MOB;
            c.mob = f->located_mob;
            c.shape = f->located_shape;
        }
        break;
    case WL3_CPG_CELL_BLOCKED:
        c.kind = f->cover && !path_through ? WL3_CPG_BY_COVER
                 : f->grid_blocker            ? WL3_CPG_BY_GRID_BLOCKER
                 : f->closed_door             ? WL3_CPG_BY_DOOR
                 : f->targetable_door         ? WL3_CPG_BY_TARGETABLE_DOOR
                                              : WL3_CPG_BY_NO_BLOCKER;
        break;
    case WL3_CPG_CELL_UNREAD: c.kind = WL3_CPG_BY_UNREAD; break;
    case WL3_CPG_CELL_NO_NODE: c.kind = WL3_CPG_BY_NO_NODE; break;
    case WL3_CPG_CELL_OPEN: break;
    }
    return c;
}

typedef struct {
    char *out;
    size_t cap, len;
    bool cut;
} sink;
static void put(sink *s, const char *fmt, ...) {
    va_list a;
    int n;
    if (s->len + 1 >= s->cap) {
        s->cut = true;
        return;
    }
    va_start(a, fmt);
    n = vsnprintf(s->out + s->len, s->cap - s->len, fmt, a);
    va_end(a);
    if (n < 0) {
        s->out[s->len] = 0;
        s->cap = s->len + 1;
        s->cut = true;
        return;
    }
    if ((size_t)n >= s->cap - s->len) s->cut = true;
    s->len += (size_t)n < s->cap - s->len ? (size_t)n : s->cap - s->len - 1;
}
static size_t ended_line(sink *s) {
    if (s->cut && s->len >= 3) memcpy(s->out + s->len - 3, "...", 3);
    return s->len;
}

static char size_char(const wl3_cpg_cell *c) {
    if (c->state == WL3_CPG_CELL_NO_NODE) return '-';
    if (!c->size_known || c->size < 0) return '?';
    return c->size <= 9 ? (char)('0' + c->size) : '+';
}
static char state_char(const wl3_cpg_cell *c) {
    switch (c->state) {
    case WL3_CPG_CELL_NO_NODE: return '-';
    case WL3_CPG_CELL_UNREAD: return '?';
    case WL3_CPG_CELL_OCCUPIED: return 'o';
    case WL3_CPG_CELL_BLOCKED: return 'b';
    case WL3_CPG_CELL_OPEN: return c->downed ? 'd' : c->passable ? 'm' : '.';
    }
    return '?';
}
static const char *cause_text(const wl3_cpg_cause *c, char *buf, size_t cap) {
    char ref[24];
    switch (c->kind) {
    case WL3_CPG_BY_MOB: snprintf(buf, cap, "occupied by %s (shape %d)", ref_text(&c->mob, ref, sizeof(ref)), c->shape); return buf;
    case WL3_CPG_BY_NO_MOB: return "occupied, with no mob recorded there";
    case WL3_CPG_BY_LOCATIONS_UNREAD: return "occupied, with mobLocations unread";
    case WL3_CPG_BY_COVER: return "blocked by destructible cover";
    case WL3_CPG_BY_GRID_BLOCKER: return "blocked by an active GridBlocker";
    case WL3_CPG_BY_DOOR: return "blocked by a closed door";
    case WL3_CPG_BY_TARGETABLE_DOOR: return "blocked by a TargetableDoor";
    case WL3_CPG_BY_NO_BLOCKER: return "blocked, with nothing found that blocks it now";
    case WL3_CPG_BY_DOWNED_PC: snprintf(buf, cap, "the square of %s, a downed PC", ref_text(&c->mob, ref, sizeof(ref))); return buf;
    case WL3_CPG_BY_NO_NODE: return "with no node";
    case WL3_CPG_BY_UNREAD: return "with the closed set unread";
    case WL3_CPG_BY_NONE: return "open";
    }
    return "unknown";
}

#define GROUPS 6
typedef struct {
    wl3_cpg_cause cause;
    int x, z, count;
} group;
typedef struct {
    group g[GROUPS];
    int used, others;
} groups;
static bool same_cause(const wl3_cpg_cause *a, const wl3_cpg_cause *b) {
    return a->kind == b->kind && a->mob.kind == b->mob.kind && a->mob.net == b->mob.net && a->shape == b->shape;
}
static void count_cause(groups *gs, const wl3_cpg_cause *c, int x, int z) {
    for (int i = 0; i < gs->used; ++i)
        if (same_cause(&gs->g[i].cause, c)) {
            ++gs->g[i].count;
            return;
        }
    if (gs->used == GROUPS) {
        ++gs->others;
        return;
    }
    gs->g[gs->used].cause = *c;
    gs->g[gs->used].x = x;
    gs->g[gs->used].z = z;
    gs->g[gs->used].count = 1;
    ++gs->used;
}
static void put_centre_size(sink *s, const wl3_cpg_footprint *f, int r) {
    const wl3_cpg_cell *c = &f->cell[r][r];
    if (f->size_needed <= 0) return;
    if (!c->size_known) put(s, ", centre size unknown, needs %d", f->size_needed);
    else put(s, ", centre size %d%s, needs %d", c->size, c->size < f->size_needed ? " too small" : "", f->size_needed);
}
static void put_footprint(sink *s, const wl3_cpg_footprint *f) {
    groups gs;
    char text[64];
    int r = f->radius < 0 ? 0 : f->radius > WL3_CPG_RADIUS_MAX ? WL3_CPG_RADIUS_MAX : f->radius;
    if (!f->found) {
        put(s, "no node");
        return;
    }
    memset(&gs, 0, sizeof(gs));
    put(s, "[%d,%d]:", f->x, f->z);
    for (int dz = -r; dz <= r; ++dz) {
        for (int dx = -r; dx <= r; ++dx) {
            const wl3_cpg_cell *c = &f->cell[dz + r][dx + r];
            put(s, "%s%c%c", dx == -r && dz != -r ? "/" : " ", size_char(c), state_char(c));
            if (c->state != WL3_CPG_CELL_OPEN) count_cause(&gs, &c->cause, f->x + dx, f->z + dz);
            if (c->downed) {
                wl3_cpg_cause d = {WL3_CPG_BY_DOWNED_PC, c->downed_pc, 0};
                count_cause(&gs, &d, f->x + dx, f->z + dz);
            }
        }
    }
    put_centre_size(s, f, r);
    if (f->cut) put(s, ", lists cut");
    if (!gs.used) {
        put(s, ", all open");
        return;
    }
    put(s, ", not open:");
    for (int i = 0; i < gs.used; ++i) {
        const group *g = &gs.g[i];
        put(s, "%s [%d,%d]", i ? ";" : "", g->x, g->z);
        if (g->count > 1) put(s, " and %d more", g->count - 1);
        put(s, " %s", cause_text(&g->cause, text, sizeof(text)));
    }
    if (gs.others) put(s, "; and %d more cause%s", gs.others, gs.others == 1 ? "" : "s");
}
size_t wl3_cpg_format_footprint(char *out, size_t cap, const wl3_cpg_footprint *f) {
    sink s = {out, cap, 0};
    if (!out || !cap) return 0;
    out[0] = 0;
    put_footprint(&s, f);
    return s.len;
}
static void put_legend(sink *s, int shape) {
    int r = wl3_cpg_radius(shape);
    put(s, "(square size, then . open, o occupied, b blocked, m passable, d a downed PC's square, ? unread, - no node");
    if (r) put(s, "; rows z-%d..z+%d of x-%d..x+%d", r, r, r, r);
    put(s, ")");
}
static void put_built(sink *s, const wl3_cpg_ref *built, uint32_t rva) {
    char ref[24];
    put(s, "%s", ref_text(built, ref, sizeof(ref)));
    if (built->kind != WL3_CPG_REF_UNKNOWN) put(s, " from RVA 0x%X", rva);
}
size_t wl3_cpg_format(char *out, size_t cap, const wl3_cpg_search *s) {
    char stamped[24];
    sink k = {out, cap, 0, false};
    if (!out || !cap) return 0;
    out[0] = 0;
    put(&k, "net=%u's %s search found ", s->vehicle, s->pushes ? "RpcCommandPathCarWithPushes" : "RpcCommandPathCar");
    if (s->count < 0) put(&k, "no list");
    else put(&k, "%d node%s", s->count, s->count == 1 ? "" : "s");
    switch (s->use) {
    case WL3_CPG_SET_REBUILT:
        put(&k, "; it rebuilt the set (stamped for %s) for ", ref_text(&s->stamped, stamped, sizeof(stamped)));
        put_built(&k, &s->built_after, s->built_after_rva);
        put(&k, ", discarding the one built for ");
        put_built(&k, &s->built, s->built_rva);
        break;
    case WL3_CPG_SET_REUSED:
        put(&k, "; it reused the set (stamped for %s), built for ", ref_text(&s->stamped, stamped, sizeof(stamped)));
        put_built(&k, &s->built_after, s->built_after_rva);
        break;
    case WL3_CPG_SET_UNUSED:
        put(&k, "; it returned without using the set (stamped for %s), last built for ", ref_text(&s->stamped, stamped, sizeof(stamped)));
        put_built(&k, &s->built_after, s->built_after_rva);
        break;
    }
    put(&k, "; shape %d; read after it in %u us ", s->shape, s->probe_us);
    put_legend(&k, s->shape);
    put(&k, ", start ");
    put_footprint(&k, &s->start);
    put(&k, "; goal ");
    put_footprint(&k, &s->goal);
    return ended_line(&k);
}
const char *wl3_cpg_ref_text(const wl3_cpg_ref *r, char *buf, size_t cap) { return ref_text(r, buf, cap); }
size_t wl3_cpg_format_closure(char *out, size_t cap, uint32_t vehicle, int shape, const wl3_cpg_ref *stamp, const wl3_cpg_ref *built, uint32_t built_rva,
                              const wl3_cpg_footprint *start, const wl3_cpg_footprint *goal) {
    char stamped[24];
    sink k = {out, cap, 0};
    if (!out || !cap) return 0;
    out[0] = 0;
    put(&k, "net=%u (shape %d), the closed set stamped for %s and built for ", vehicle, shape, ref_text(stamp, stamped, sizeof(stamped)));
    put_built(&k, built, built_rva);
    put(&k, ", without a search ");
    put_legend(&k, shape);
    put(&k, ": start ");
    put_footprint(&k, start);
    if (goal) {
        put(&k, "; goal ");
        put_footprint(&k, goal);
    }
    return ended_line(&k);
}

void wl3_cpg_flight_begin(wl3_cpg_flight *f, uint64_t now_ms) {
    f->on = true;
    f->seen_acting = false;
    f->start_ms = now_ms;
}
wl3_cpg_flight_verdict wl3_cpg_flight_step(wl3_cpg_flight *f, bool alive, bool acting, uint64_t now_ms) {
    uint64_t age;
    if (!f->on) return WL3_CPG_FLIGHT_OFF;
    age = now_ms - f->start_ms;
    if (alive && age < WL3_CPG_FLIGHT_MAX_MS) {
        if (acting) f->seen_acting = true;
        if (acting || (!f->seen_acting && age < WL3_CPG_FLIGHT_START_MS)) return WL3_CPG_FLIGHT_ON;
    }
    f->on = false;
    return WL3_CPG_FLIGHT_ENDED;
}

bool wl3_cpg_build_watched(bool in_search, bool in_flight, bool commanded, bool moved, bool fighting, bool players_turn, wl3_cpg_build_when *when) {
    if (in_search || in_flight) {
        *when = in_search ? WL3_CPG_BUILD_IN_SEARCH : WL3_CPG_BUILD_IN_FLIGHT;
        return true;
    }
    if (!fighting || !players_turn) return false;
    *when = !commanded ? WL3_CPG_BUILD_SELECTED : moved ? WL3_CPG_BUILD_AFTER_MOVE : WL3_CPG_BUILD_AFTER_NO_PATH;
    return true;
}
void wl3_cpg_watch_open(wl3_cpg_watch *w) { w->total = 0; }
void wl3_cpg_watch_add(wl3_cpg_watch *w, const wl3_cpg_build *b) {
    wl3_cpg_build *slot = &w->held[w->total % WL3_CPG_WATCH_LINES];
    *slot = *b;
    slot->ordinal = ++w->total;
}
unsigned wl3_cpg_watch_held(const wl3_cpg_watch *w) { return w->total < WL3_CPG_WATCH_LINES ? w->total : WL3_CPG_WATCH_LINES; }
const wl3_cpg_build *wl3_cpg_watch_at(const wl3_cpg_watch *w, unsigned i) {
    unsigned held = wl3_cpg_watch_held(w);
    return i < held ? &w->held[(w->total - held + i) % WL3_CPG_WATCH_LINES] : NULL;
}
size_t wl3_cpg_format_window(char *out, size_t cap, uint32_t vehicle, bool commanded, unsigned total, unsigned held) {
    sink s = {out, cap, 0};
    if (!out || !cap) return 0;
    out[0] = 0;
    put(&s, "net=%u's window from its %s: %u build%s, the last %u follow", vehicle, commanded ? "command" : "selection", total, total == 1 ? "" : "s", held);
    if (total > held) put(&s, ", %u before them not logged", total - held);
    return s.len;
}
size_t wl3_cpg_format_build(char *out, size_t cap, const wl3_cpg_build *b, unsigned total, uint32_t vehicle) {
    char ref[24];
    sink s = {out, cap, 0};
    if (!out || !cap) return 0;
    out[0] = 0;
    put(&s, "build %u of %u, +%u ms: GenerateClosed for %s (shape %d) from RVA 0x%X ", b->ordinal, total, b->ms, ref_text(&b->mob, ref, sizeof(ref)), b->shape,
        b->caller_rva);
    switch (b->when) {
    case WL3_CPG_BUILD_IN_SEARCH: put(&s, "in net=%u's command search", vehicle); break;
    case WL3_CPG_BUILD_IN_FLIGHT: put(&s, "while net=%u's move is in flight", vehicle); break;
    case WL3_CPG_BUILD_AFTER_MOVE: put(&s, "after net=%u's move, before its next command", vehicle); break;
    case WL3_CPG_BUILD_AFTER_NO_PATH: put(&s, "after net=%u's command found no path, before its next command", vehicle); break;
    case WL3_CPG_BUILD_SELECTED: put(&s, "since net=%u was selected, before its first command", vehicle); break;
    }
    return s.len;
}

static bool number(const char *text, float *out) {
    char *end = NULL;
    float v;
    if (!text || !*text) return false;
    v = strtof(text, &end);
    if (!end || *end || !isfinite(v)) return false;
    *out = v;
    return true;
}
wl3_cpg_closure_form wl3_cpg_parse_closure(int argc, const char *const *argv, float goal[3]) {
    float p[3];
    if (argc < 1 || !argv || !argv[0]) return WL3_CPG_CLOSURE_INVALID;
    if (argc == 1 && !strcmp(argv[0], "clear")) return WL3_CPG_CLOSURE_CLEAR;
    if (strcmp(argv[0], "show")) return WL3_CPG_CLOSURE_INVALID;
    if (argc == 1) return WL3_CPG_CLOSURE_SHOW;
    if (argc != 4 || !number(argv[1], &p[0]) || !number(argv[2], &p[1]) || !number(argv[3], &p[2])) return WL3_CPG_CLOSURE_INVALID;
    memcpy(goal, p, sizeof(p));
    return WL3_CPG_CLOSURE_SHOW_GOAL;
}
