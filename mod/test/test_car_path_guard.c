/* car_path_guard, car_path_fallback and car_path_trace: their rules, then the real gates and hooks on fake objects, with
 * a model of the base game's search (CombatAStarZone.Search and InternalSearch's rebuild test, GenerateClosed through
 * the real hook, HandleMobMoved's stamp through the real hook), then the sites against GameAssembly.dll (the first
 * argument). Never runs game code. */
#include <windows.h>
static ULONGLONG fake_now = 100000;
#define GetTickCount64() (fake_now)
static LONGLONG fake_counter;
static BOOL fake_query_counter(LARGE_INTEGER *at) {
    fake_counter += 250;
    at->QuadPart = fake_counter;
    return TRUE;
}
static BOOL fake_query_frequency(LARGE_INTEGER *frequency) {
    frequency->QuadPart = 1000000;
    return TRUE;
}
#define QueryPerformanceCounter(p) fake_query_counter(p)
#define QueryPerformanceFrequency(p) fake_query_frequency(p)
#include "../src/features/car_path_guard.c"
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>

static const char *scenario;
static int checks, failures;
#define CHECK(expr)                                                                                                       \
    do {                                                                                                                  \
        ++checks;                                                                                                         \
        if (!(expr)) {                                                                                                    \
            printf("FAIL car_path_guard %s: %s (line %d)\n", scenario, #expr, __LINE__);                                 \
            ++failures;                                                                                                   \
        }                                                                                                                 \
    } while (0)

static wl3_cpg_ref net(uint32_t n) {
    wl3_cpg_ref r = {WL3_CPG_REF_NET, n};
    return r;
}
static wl3_cpg_footprint all_open(int x, int z, int shape, int size) {
    wl3_cpg_footprint f;
    memset(&f, 0, sizeof(f));
    f.found = true;
    f.x = x;
    f.z = z;
    f.radius = wl3_cpg_radius(shape);
    f.size_needed = wl3_cpg_size_needed(shape);
    for (int i = 0; i < 2 * WL3_CPG_RADIUS_MAX + 1; ++i)
        for (int j = 0; j < 2 * WL3_CPG_RADIUS_MAX + 1; ++j) {
            f.cell[i][j].state = WL3_CPG_CELL_OPEN;
            f.cell[i][j].size_known = true;
            f.cell[i][j].size = size;
        }
    return f;
}
static void close_cell(wl3_cpg_footprint *f, int dx, int dz, wl3_cpg_cell_state state, wl3_cpg_cause_kind kind, uint32_t mob, int shape) {
    wl3_cpg_cell *c = &f->cell[dz + f->radius][dx + f->radius];
    c->state = state;
    c->cause.kind = kind;
    c->cause.mob = mob ? net(mob) : (wl3_cpg_ref){WL3_CPG_REF_NONE, 0};
    c->cause.shape = shape;
}
/* A one-square move's goal after the set was rebuilt for the vehicle (net=509): a 3x3 NPC beside it closes two squares,
 * a GridBlocker one, a downed PC stands at the centre, and the centre's size is too small for a FiveByFive. */
static wl3_cpg_footprint goal_with_causes(void) {
    wl3_cpg_footprint f = all_open(-58, 29, 2, 5);
    close_cell(&f, -2, -2, WL3_CPG_CELL_OCCUPIED, WL3_CPG_BY_MOB, 700, 1);
    close_cell(&f, -1, -2, WL3_CPG_CELL_OCCUPIED, WL3_CPG_BY_MOB, 700, 1);
    close_cell(&f, 2, 2, WL3_CPG_CELL_BLOCKED, WL3_CPG_BY_GRID_BLOCKER, 0, 0);
    f.cell[2][2].downed = true;
    f.cell[2][2].downed_pc = net(512);
    f.cell[2][2].size = 3;
    return f;
}
#define GOAL_TEXT                                                                                                         \
    "[-58,29]: 5o 5o 5. 5. 5./5. 5. 5. 5. 5./5. 5. 3d 5. 5./5. 5. 5. 5. 5./5. 5. 5. 5. 5b, centre size 3 too small, needs 5, not open: [-60,27] and 1 "  \
    "more occupied by net=700 (shape 1); [-58,29] the square of net=512, a downed PC; [-56,31] blocked by an active GridBlocker"
#define START_TEXT "[-59,29]: 5. 5. 5. 5. 5./5. 5. 5. 5. 5./5. 5. 5. 5. 5./5. 5. 5. 5. 5./5. 5. 5. 5. 5., centre size 5, needs 5, all open"
#define LEGEND "(square size, then . open, o occupied, b blocked, m passable, d a downed PC's square, ? unread, - no node; rows z-2..z+2 of x-2..x+2)"

static void path_through_rules(void) {
    scenario = "rules: a build paths through mobs and cover for Game.car while Has.Car is set, or for an Npc that paths through them";
    CHECK(wl3_cpg_path_through(true, true, false, false) && wl3_cpg_path_through(false, false, true, true) && wl3_cpg_path_through(true, false, true, true));
    CHECK(!wl3_cpg_path_through(false, true, false, false) && !wl3_cpg_path_through(true, false, true, false) && !wl3_cpg_path_through(true, false, false, true));
}

/* The longest search line for the given coordinate, net ids, callers' RVA and centre size, whatever its node count and
 * probe time: the pushes form, a rebuild naming both builds, the longest cause text in six groups of two squares (so the
 * count of the other causes has two digits), and both cut marks. */
static void worst_line(wl3_cpg_search *s, int coordinate, uint32_t big, uint32_t rva, int centre_size) {
    wl3_cpg_footprint *f[2] = {&s->start, &s->goal};
    memset(s, 0, sizeof(*s));
    for (int k = 0; k < 2; ++k) {
        *f[k] = all_open(coordinate, coordinate, 2, 9);
        f[k]->cut = true;
        for (int i = 0; i < 25; ++i)
            close_cell(f[k], i % 5 - 2, i / 5 - 2, WL3_CPG_CELL_BLOCKED, WL3_CPG_BY_NO_BLOCKER, big - 200u + (uint32_t)(k * 100 + (i < 12 ? i / 2 : i)), 3);
        f[k]->cell[2][2].size = centre_size;
    }
    s->vehicle = big;
    s->shape = 2;
    s->stamped = net(big - 1u);
    s->built = net(big - 2u);
    s->built_after = net(big - 3u);
    s->built_rva = s->built_after_rva = rva;
    s->probe_us = 4294967295u;
    s->use = WL3_CPG_SET_REBUILT;
    s->count = 2147483647;
    s->pushes = true;
}

static void footprint_rules(void) {
    char text[2048];
    size_t n;
    wl3_cpg_footprint f;
    wl3_cpg_facts facts;
    wl3_cpg_cause c;
    scenario = "rules: a footprint's radius follows the shape (ThreeByFive as 5x5), and its squares are those within it";
    CHECK(wl3_cpg_radius(0) == 0 && wl3_cpg_radius(1) == 1 && wl3_cpg_radius(2) == 2 && wl3_cpg_radius(3) == 2 && wl3_cpg_radius(7) == 0 && wl3_cpg_radius(-1) == 0);
    CHECK(wl3_cpg_covers(-58, 29, 2, -60, 31) && wl3_cpg_covers(-58, 29, 2, -56, 27) && !wl3_cpg_covers(-58, 29, 2, -55, 29) && !wl3_cpg_covers(-58, 29, 2, -58, 32));
    CHECK(wl3_cpg_covers(4, 4, 1, 5, 3) && !wl3_cpg_covers(4, 4, 1, 6, 4) && wl3_cpg_covers(4, 4, 0, 4, 4) && !wl3_cpg_covers(4, 4, 0, 4, 5));
    scenario = "rules: a wide search enters a node of size 2 * shape + 1 or more, ThreeByFive and one-square searches test no size";
    CHECK(wl3_cpg_size_needed(1) == 3 && wl3_cpg_size_needed(2) == 5 && wl3_cpg_size_needed(3) == 0 && wl3_cpg_size_needed(0) == 0 && wl3_cpg_size_needed(9) == 0);
    path_through_rules();

    scenario = "rules: an occupied square names the mob mobLocations records there, wide or not; with no entry, or mobLocations unread, it says so";
    memset(&facts, 0, sizeof(facts));
    c = wl3_cpg_explain(WL3_CPG_CELL_OCCUPIED, &facts, false);
    CHECK(c.kind == WL3_CPG_BY_NO_MOB);
    facts.located_unread = true;
    c = wl3_cpg_explain(WL3_CPG_CELL_OCCUPIED, &facts, false);
    CHECK(c.kind == WL3_CPG_BY_LOCATIONS_UNREAD);
    facts.located_unread = false;
    facts.located = true;
    facts.located_mob = net(509);
    facts.located_shape = 2;
    c = wl3_cpg_explain(WL3_CPG_CELL_OCCUPIED, &facts, true);
    CHECK(c.kind == WL3_CPG_BY_MOB && c.mob.net == 509 && c.shape == 2);
    facts.located_mob = net(512);
    facts.located_shape = 0;
    c = wl3_cpg_explain(WL3_CPG_CELL_OCCUPIED, &facts, false);
    CHECK(c.kind == WL3_CPG_BY_MOB && c.mob.net == 512 && c.shape == 0);
    scenario = "rules: a blocked square names cover, a GridBlocker, a closed door, then a TargetableDoor, in GenerateClosed's order, else nothing found";
    memset(&facts, 0, sizeof(facts));
    CHECK(wl3_cpg_explain(WL3_CPG_CELL_BLOCKED, &facts, false).kind == WL3_CPG_BY_NO_BLOCKER);
    facts.targetable_door = true;
    CHECK(wl3_cpg_explain(WL3_CPG_CELL_BLOCKED, &facts, false).kind == WL3_CPG_BY_TARGETABLE_DOOR);
    facts.closed_door = true;
    CHECK(wl3_cpg_explain(WL3_CPG_CELL_BLOCKED, &facts, false).kind == WL3_CPG_BY_DOOR);
    facts.grid_blocker = true;
    CHECK(wl3_cpg_explain(WL3_CPG_CELL_BLOCKED, &facts, false).kind == WL3_CPG_BY_GRID_BLOCKER);
    facts.cover = true;
    CHECK(wl3_cpg_explain(WL3_CPG_CELL_BLOCKED, &facts, false).kind == WL3_CPG_BY_COVER);
    scenario = "rules: a build that paths through cover never names it: the next blocker does, or nothing";
    CHECK(wl3_cpg_explain(WL3_CPG_CELL_BLOCKED, &facts, true).kind == WL3_CPG_BY_GRID_BLOCKER);
    facts.grid_blocker = facts.closed_door = facts.targetable_door = false;
    CHECK(wl3_cpg_explain(WL3_CPG_CELL_BLOCKED, &facts, true).kind == WL3_CPG_BY_NO_BLOCKER);
    scenario = "rules: the blockers don't explain an occupied square, nor mobLocations a blocked one; open, unread and missing squares have their own";
    facts.located = true;
    facts.located_mob = net(512);
    CHECK(wl3_cpg_explain(WL3_CPG_CELL_OCCUPIED, &facts, false).kind == WL3_CPG_BY_MOB &&
          wl3_cpg_explain(WL3_CPG_CELL_BLOCKED, &facts, false).kind == WL3_CPG_BY_COVER);
    CHECK(wl3_cpg_explain(WL3_CPG_CELL_OPEN, &facts, false).kind == WL3_CPG_BY_NONE && wl3_cpg_explain(WL3_CPG_CELL_UNREAD, &facts, false).kind == WL3_CPG_BY_UNREAD &&
          wl3_cpg_explain(WL3_CPG_CELL_NO_NODE, &facts, false).kind == WL3_CPG_BY_NO_NODE);

    scenario = "rules: a footprint gives each square's size and state row by row, the centre's size against the search's need, then what keeps squares "
               "from being open, grouped by cause";
    f = goal_with_causes();
    n = wl3_cpg_format_footprint(text, sizeof(text), &f);
    CHECK(n == strlen(text) && !strcmp(text, GOAL_TEXT));
    f = all_open(-59, 29, 2, 5);
    (void)wl3_cpg_format_footprint(text, sizeof(text), &f);
    CHECK(!strcmp(text, START_TEXT));
    f.cell[2][2].size_known = false;
    f.cut = true;
    (void)wl3_cpg_format_footprint(text, sizeof(text), &f);
    CHECK(strstr(text, "5. 5. ?. 5. 5./") && strstr(text, "5., centre size unknown, needs 5, lists cut, all open"));
    scenario = "rules: a one-square footprint is its square; unknown and large sizes, passable, unread and missing squares have their marks";
    f = all_open(3, 4, 0, 0);
    (void)wl3_cpg_format_footprint(text, sizeof(text), &f);
    CHECK(!strcmp(text, "[3,4]: 0., all open"));
    f = all_open(3, 4, 1, 12);
    f.cell[0][0].size_known = false;
    f.cell[0][1].passable = true;
    f.cell[0][2].state = WL3_CPG_CELL_UNREAD;
    f.cell[0][2].cause.kind = WL3_CPG_BY_UNREAD;
    f.cell[1][0].size = -1;
    close_cell(&f, 1, 1, WL3_CPG_CELL_NO_NODE, WL3_CPG_BY_NO_NODE, 0, 0);
    (void)wl3_cpg_format_footprint(text, sizeof(text), &f);
    CHECK(!strcmp(text, "[3,4]: ?. +m +?/?. +. +./+. +. --, centre size 12, needs 3, not open: [4,3] with the closed set unread; [4,5] with no node"));
    f.found = false;
    CHECK(wl3_cpg_format_footprint(text, sizeof(text), &f) == 7 && !strcmp(text, "no node"));
    scenario = "rules: past six causes the rest are counted; an occupied square with no mob recorded, mobLocations unread and a blocked one with "
               "nothing found say so";
    f = all_open(0, 0, 2, 2);
    for (int i = 0; i < 9; ++i) close_cell(&f, i % 5 - 2, i / 5 - 2, WL3_CPG_CELL_OCCUPIED, WL3_CPG_BY_MOB, 600u + (uint32_t)i, 0);
    close_cell(&f, 2, 2, WL3_CPG_CELL_OCCUPIED, WL3_CPG_BY_NO_MOB, 0, 0);
    close_cell(&f, 1, 2, WL3_CPG_CELL_BLOCKED, WL3_CPG_BY_NO_BLOCKER, 0, 0);
    close_cell(&f, 0, 2, WL3_CPG_CELL_BLOCKED, WL3_CPG_BY_DOOR, 0, 0);
    close_cell(&f, -1, 2, WL3_CPG_CELL_BLOCKED, WL3_CPG_BY_COVER, 0, 0);
    (void)wl3_cpg_format_footprint(text, sizeof(text), &f);
    CHECK(strstr(text, "centre size 2 too small, needs 5, not open: [-2,-2] occupied by net=600 (shape 0); [-1,-2] occupied by net=601 (shape 0);") &&
          !strstr(text, "net=606"));
    CHECK(strstr(text, "[1,-2] occupied by net=603 (shape 0); [2,-2] occupied by net=604 (shape 0); [-2,-1] occupied by net=605 (shape 0); and 7 more causes"));
    f = all_open(0, 0, 2, 2);
    close_cell(&f, 2, 2, WL3_CPG_CELL_OCCUPIED, WL3_CPG_BY_NO_MOB, 0, 0);
    close_cell(&f, 1, 2, WL3_CPG_CELL_BLOCKED, WL3_CPG_BY_NO_BLOCKER, 0, 0);
    close_cell(&f, 0, 2, WL3_CPG_CELL_BLOCKED, WL3_CPG_BY_TARGETABLE_DOOR, 0, 0);
    close_cell(&f, -1, 2, WL3_CPG_CELL_BLOCKED, WL3_CPG_BY_COVER, 0, 0);
    close_cell(&f, -2, 2, WL3_CPG_CELL_OCCUPIED, WL3_CPG_BY_MOB, 0, 2);
    close_cell(&f, -2, 1, WL3_CPG_CELL_BLOCKED, WL3_CPG_BY_DOOR, 0, 0);
    close_cell(&f, -1, 1, WL3_CPG_CELL_OCCUPIED, WL3_CPG_BY_LOCATIONS_UNREAD, 0, 0);
    f.cell[4][0].cause.mob.kind = WL3_CPG_REF_GONE;
    n = wl3_cpg_format_footprint(text, sizeof(text), &f);
    CHECK(strstr(text, "not open: [-2,1] blocked by a closed door; [-1,1] occupied, with mobLocations unread; [-2,2] occupied by a destroyed mob (shape "
                       "2); [-1,2] blocked by destructible cover; [0,2] blocked by a TargetableDoor; [1,2] blocked, with nothing found that blocks it now; and "
                       "1 more cause") &&
          n > 18 && !strcmp(text + n - 18, "; and 1 more cause"));
    f.cell[4][4].cause.kind = WL3_CPG_BY_NO_MOB;
    f.cell[3][1].state = WL3_CPG_CELL_OPEN;
    (void)wl3_cpg_format_footprint(text, sizeof(text), &f);
    CHECK(strstr(text, "; [2,2] occupied, with no mob recorded there") && !strstr(text, "more causes"));
    CHECK(wl3_cpg_format_footprint(text, 8, &f) == 7 && strlen(text) == 7 && wl3_cpg_format_footprint(text, 0, &f) == 0);
}

static void watch_rules(void) {
    char text[256];
    size_t n;
    wl3_cpg_build_when when = WL3_CPG_BUILD_SELECTED;
    wl3_cpg_watch w;
    wl3_cpg_build b;
    const unsigned extra = 5u;
    scenario = "rules: a build in the command's search or its move's flight is watched whatever the turn; after it, only in a players' turn of the "
               "vehicle's fight, after a move or a command that found no path";
    CHECK(wl3_cpg_build_watched(true, false, true, false, false, false, &when) && when == WL3_CPG_BUILD_IN_SEARCH);
    CHECK(wl3_cpg_build_watched(false, true, true, true, false, false, &when) && when == WL3_CPG_BUILD_IN_FLIGHT);
    CHECK(wl3_cpg_build_watched(false, false, true, true, true, true, &when) && when == WL3_CPG_BUILD_AFTER_MOVE);
    CHECK(wl3_cpg_build_watched(false, false, true, false, true, true, &when) && when == WL3_CPG_BUILD_AFTER_NO_PATH);
    CHECK(wl3_cpg_build_watched(false, false, false, false, true, true, &when) && when == WL3_CPG_BUILD_SELECTED);
    CHECK(!wl3_cpg_build_watched(false, false, true, true, true, false, &when) && !wl3_cpg_build_watched(false, false, true, true, false, true, &when) &&
          !wl3_cpg_build_watched(false, false, false, false, false, false, &when));
    scenario = "rules: a window keeps its last builds, numbered in it, and counts the ones before them";
    memset(&w, 0, sizeof(w));
    memset(&b, 0, sizeof(b));
    wl3_cpg_watch_open(&w);
    CHECK(wl3_cpg_watch_held(&w) == 0 && !wl3_cpg_watch_at(&w, 0));
    for (unsigned i = 0; i < 3; ++i) {
        b.ms = 100u * i;
        wl3_cpg_watch_add(&w, &b);
    }
    CHECK(wl3_cpg_watch_held(&w) == 3 && wl3_cpg_watch_at(&w, 0)->ordinal == 1 && wl3_cpg_watch_at(&w, 2)->ordinal == 3 && wl3_cpg_watch_at(&w, 2)->ms == 200u &&
          !wl3_cpg_watch_at(&w, 3));
    for (unsigned i = 3; i < WL3_CPG_WATCH_LINES + extra; ++i) {
        b.ms = 100u * i;
        wl3_cpg_watch_add(&w, &b);
    }
    CHECK(w.total == WL3_CPG_WATCH_LINES + extra && wl3_cpg_watch_held(&w) == WL3_CPG_WATCH_LINES);
    CHECK(wl3_cpg_watch_at(&w, 0)->ordinal == extra + 1u && wl3_cpg_watch_at(&w, 0)->ms == 100u * extra);
    CHECK(wl3_cpg_watch_at(&w, WL3_CPG_WATCH_LINES - 1u)->ordinal == WL3_CPG_WATCH_LINES + extra && !wl3_cpg_watch_at(&w, WL3_CPG_WATCH_LINES));
    wl3_cpg_watch_open(&w);
    CHECK(w.total == 0 && wl3_cpg_watch_held(&w) == 0);
    scenario = "rules: a window's first line gives its vehicle, how it opened, its builds and how many it didn't keep";
    n = wl3_cpg_format_window(text, sizeof(text), 509, true, 30, 24);
    CHECK(n == strlen(text) && !strcmp(text, "net=509's window from its command: 30 builds, the last 24 follow, 6 before them not logged"));
    (void)wl3_cpg_format_window(text, sizeof(text), 509, false, 1, 1);
    CHECK(!strcmp(text, "net=509's window from its selection: 1 build, the last 1 follow"));
    scenario = "rules: a build's line gives its number and time in the window, its mob, shape, caller and where it falls in the vehicle's moves";
    b.mob = net(511);
    b.shape = 0;
    b.caller_rva = 0x102BF26;
    b.ms = 812;
    b.ordinal = 7;
    b.when = WL3_CPG_BUILD_IN_FLIGHT;
    n = wl3_cpg_format_build(text, sizeof(text), &b, 30, 509);
    CHECK(n == strlen(text) &&
          !strcmp(text, "build 7 of 30, +812 ms: GenerateClosed for net=511 (shape 0) from RVA 0x102BF26 while net=509's move is in flight"));
    b.mob.kind = WL3_CPG_REF_NONE;
    b.caller_rva = 0x102D005;
    b.when = WL3_CPG_BUILD_AFTER_MOVE;
    (void)wl3_cpg_format_build(text, sizeof(text), &b, 30, 509);
    CHECK(!strcmp(text, "build 7 of 30, +812 ms: GenerateClosed for none (shape 0) from RVA 0x102D005 after net=509's move, before its next command"));
    b.mob = net(509);
    b.shape = 2;
    b.when = WL3_CPG_BUILD_SELECTED;
    (void)wl3_cpg_format_build(text, sizeof(text), &b, 30, 509);
    CHECK(strstr(text, "for net=509 (shape 2) from RVA 0x102D005 since net=509 was selected, before its first command"));
    b.when = WL3_CPG_BUILD_IN_SEARCH;
    (void)wl3_cpg_format_build(text, sizeof(text), &b, 30, 509);
    CHECK(strstr(text, "from RVA 0x102D005 in net=509's command search") && strlen(strstr(text, "in net=509's")) == 27);
    b.when = WL3_CPG_BUILD_AFTER_NO_PATH;
    (void)wl3_cpg_format_build(text, sizeof(text), &b, 30, 509);
    CHECK(strstr(text, "from RVA 0x102D005 after net=509's command found no path, before its next command"));
    CHECK(wl3_cpg_format_build(text, 8, &b, 30, 509) == 7 && wl3_cpg_format_build(text, 0, &b, 30, 509) == 0 && wl3_cpg_format_window(text, 0, 509, true, 1, 1) == 0);
}

static void closure_rules(void) {
    char text[2048];
    size_t n;
    float goal[3] = {7.0f, 8.0f, 9.0f};
    wl3_cpg_footprint start = all_open(-59, 29, 2, 5), goal_print = goal_with_causes();
    wl3_cpg_ref stamp = net(509), last = {WL3_CPG_REF_UNKNOWN, 0};
    const char *clear[] = {"clear"}, *show[] = {"show"}, *show_goal[] = {"show", "-87.1", "36", "43.5"};
    const char *bad[][4] = {{"clear", "now"}, {"SHOW"}, {"show", "1", "2"}, {"show", "a", "2", "3"}, {"show", "1", "2", "3x"}, {"show", "nan", "2", "3"},
                            {"show", "1e40", "2", "3"}, {"show", "", "2", "3"}, {"carpath"}};
    const int bad_argc[] = {2, 1, 3, 4, 4, 4, 4, 4, 1};
    scenario = "rules: car_path_closure takes clear, show and show <x> <y> <z>, and fills the goal only for the last";
    CHECK(wl3_cpg_parse_closure(1, clear, goal) == WL3_CPG_CLOSURE_CLEAR && wl3_cpg_parse_closure(1, show, goal) == WL3_CPG_CLOSURE_SHOW);
    CHECK(goal[0] == 7.0f && goal[1] == 8.0f && goal[2] == 9.0f);
    CHECK(wl3_cpg_parse_closure(4, show_goal, goal) == WL3_CPG_CLOSURE_SHOW_GOAL && goal[0] == -87.1f && goal[1] == 36.0f && goal[2] == 43.5f);
    scenario = "rules: car_path_closure refuses other words, counts and numbers that aren't finite, and leaves the goal as it was";
    for (size_t i = 0; i < WL3_COUNT(bad_argc); ++i) {
        goal[0] = goal[1] = goal[2] = 5.0f;
        CHECK(wl3_cpg_parse_closure(bad_argc[i], bad[i], goal) == WL3_CPG_CLOSURE_INVALID && goal[0] == 5.0f && goal[1] == 5.0f && goal[2] == 5.0f);
    }
    CHECK(wl3_cpg_parse_closure(0, show, goal) == WL3_CPG_CLOSURE_INVALID && wl3_cpg_parse_closure(1, NULL, goal) == WL3_CPG_CLOSURE_INVALID);
    scenario = "rules: car_path_closure's text gives the vehicle, its shape, the stamp, the last build and its caller, and the footprints, the goal's only "
               "when asked";
    n = wl3_cpg_format_closure(text, sizeof(text), 509, 2, &stamp, &last, 0x1029E92, &start, &goal_print);
    CHECK(n == strlen(text));
    CHECK(!strcmp(text, "net=509 (shape 2), the closed set stamped for net=509 and built for unknown, without a search " LEGEND ": start " START_TEXT
                        "; goal " GOAL_TEXT));
    last = net(509);
    (void)wl3_cpg_format_closure(text, sizeof(text), 509, 2, &stamp, &last, 0x1029E92, &start, NULL);
    CHECK(strstr(text, "and built for net=509 from RVA 0x1029E92, without a search (") && strstr(text, ", all open") && !strstr(text, "goal") &&
          wl3_cpg_format_closure(text, 0, 509, 2, &stamp, &last, 0, &start, NULL) == 0);
    last.kind = WL3_CPG_REF_UNKNOWN;
    CHECK(!strcmp(wl3_cpg_ref_text(&stamp, text, sizeof(text)), "net=509") && !strcmp(wl3_cpg_ref_text(&last, text, sizeof(text)), "unknown"));
    scenario = "rules: a closure line its buffer cuts ends in ...";
    n = wl3_cpg_format_closure(text, 61, 509, 2, &stamp, &last, 0x1029E92, &start, &goal_print);
    CHECK(n == 60 && strlen(text) == 60 && !strcmp(text, "net=509 (shape 2), the closed set stamped for net=509 and..."));
}

static void rules(void) {
    int a, b;
    size_t n, whole;
    char text[2048], expected[2048];
    wl3_cpg_search s;
    wl3_cpg_ref r;
    wl3_cpg_flight f;
    scenario = "rules: a wider mob's move on another mob's stamp, or none, clears it; its own stamp and a one-square mob's are kept";
    CHECK(wl3_cpg_clears(&b, &a, 2) && wl3_cpg_clears(NULL, &a, 2) && wl3_cpg_clears(&b, &a, 1) && wl3_cpg_clears(&b, &a, 3));
    CHECK(!wl3_cpg_clears(&a, &a, 2) && !wl3_cpg_clears(&b, &a, WL3_CPG_SHAPE_ONE) && !wl3_cpg_clears(NULL, &a, WL3_CPG_SHAPE_ONE) && !wl3_cpg_clears(&b, NULL, 2));
    scenario = "rules: a path is fit to drive with two nodes or more, as CommandPath tests its own search";
    CHECK(!wl3_cpg_path_usable(-1) && !wl3_cpg_path_usable(0) && !wl3_cpg_path_usable(1));
    CHECK(wl3_cpg_path_usable(2) && wl3_cpg_path_usable(40));

    scenario = "rules: the clear's line names the mob, its shape and the stamp it moved on";
    r.kind = WL3_CPG_REF_NET;
    r.net = 511;
    n = wl3_cpg_format_cleared(text, sizeof(text), 509, 2, &r);
    CHECK(n == strlen(text) && !strcmp(text, "net=509 (shape 2) finished moving on a closed set stamped for net=511, so the stamp is cleared and its next search "
                                            "rebuilds the set"));
    r.kind = WL3_CPG_REF_NONE;
    (void)wl3_cpg_format_cleared(text, sizeof(text), 509, 2, &r);
    CHECK(strstr(text, "stamped for none, so"));
    CHECK(wl3_cpg_format_cleared(text, 8, 509, 2, &r) == 7 && strlen(text) == 7 && wl3_cpg_format_cleared(text, 0, 509, 2, &r) == 0);

    scenario = "rules: the search's line names the vehicle, its count, the set its result came from (its own rebuild, with the build it discarded, "
               "or the set it reused), the stamp, the shape, the probe's time and both footprints after it";
    memset(&s, 0, sizeof(s));
    s.vehicle = 509;
    s.shape = 2;
    s.stamped = net(511);
    s.built.kind = WL3_CPG_REF_NONE;
    s.built_rva = 0x102D005;
    s.built_after = net(509);
    s.built_after_rva = 0x1029E92;
    s.probe_us = 412;
    s.use = WL3_CPG_SET_REBUILT;
    s.start = all_open(-59, 29, 2, 5);
    s.goal = goal_with_causes();
    s.count = 0;
    n = wl3_cpg_format(text, sizeof(text), &s);
    CHECK(n == strlen(text));
    CHECK(!strcmp(text, "net=509's RpcCommandPathCar search found 0 nodes; it rebuilt the set (stamped for net=511) for net=509 from RVA 0x1029E92, "
                        "discarding the one built for none from RVA 0x102D005; shape 2; read after it in 412 us " LEGEND ", start " START_TEXT "; goal "
                        GOAL_TEXT));
    s.pushes = true;
    s.stamped = net(509);
    s.built = net(509);
    s.built_rva = 0x1029E92;
    s.use = WL3_CPG_SET_REUSED;
    s.goal.found = false;
    s.count = 1;
    (void)wl3_cpg_format(text, sizeof(text), &s);
    CHECK(strstr(text, "net=509's RpcCommandPathCarWithPushes search found 1 node; it reused the set (stamped for net=509), built for net=509 from RVA "
                       "0x1029E92; shape 2; read after it in 412 us (") &&
          strstr(text, "all open; goal no node") && strlen(strstr(text, "goal no node")) == 12);
    s.stamped.kind = WL3_CPG_REF_GONE;
    s.built_after.kind = WL3_CPG_REF_UNKNOWN;
    s.use = WL3_CPG_SET_UNUSED;
    s.count = -1;
    (void)wl3_cpg_format(text, sizeof(text), &s);
    CHECK(strstr(text, "found no list; it returned without using the set (stamped for a destroyed mob), last built for unknown; shape 2;"));
    scenario = "rules: at three-digit coordinates, five-digit net ids and callers in the image, the longest line fits the log's line whole";
    worst_line(&s, -997, 99999u, 0xFFFFFFFu, 0);
    whole = wl3_cpg_format(text, sizeof(text), &s);
    CHECK(whole < TRACE_LINE - 1 && strstr(text, "found 2147483647 nodes") && strstr(text, "; goal [") &&
          strstr(text, "centre size 0 too small, needs 5, lists cut, not open:") && whole > 12 && !strcmp(text + whole - 12, " more causes"));
    scenario = "rules: a line whose last write is cut short ends in ... too";
    memcpy(expected, text, whole + 1);
    n = wl3_cpg_format(text, whole - 1, &s);
    CHECK(n == whole - 2 && strlen(text) == n && !strcmp(text + n - 3, "...") && !strncmp(text, expected, n - 3));
    scenario = "rules: at four-digit coordinates the longest line is cut at the trace's buffer and ends in ...";
    worst_line(&s, -9997, 99999u, 0xFFFFFFFu, 0);
    n = wl3_cpg_format(text, TRACE_LINE, &s);
    CHECK(n == TRACE_LINE - 1 && strlen(text) == n && !strcmp(text + n - 3, "...") && wl3_cpg_format(text, sizeof(text), &s) > TRACE_LINE - 1);
    s.goal.found = false;
    scenario = "rules: a one-square vehicle's line has no rows in its legend and no size test";
    s.shape = 0;
    s.start = all_open(3, 4, 0, 0);
    (void)wl3_cpg_format(text, sizeof(text), &s);
    CHECK(strstr(text, "; shape 0; read after it in 4294967295 us (square size, then . open, o occupied, b blocked, m passable, d a downed PC's square, ? "
                       "unread, - no node), start [3,4]: 0., all open; goal no node"));

    scenario = "rules: a search from a node to itself returns before InternalSearch; otherwise the stamps around it tell a reuse from a rebuild";
    CHECK(wl3_cpg_use(false, &a, &a, &a) == WL3_CPG_SET_REUSED && wl3_cpg_use(false, &b, &a, &a) == WL3_CPG_SET_REBUILT &&
          wl3_cpg_use(false, NULL, &a, &a) == WL3_CPG_SET_REBUILT);
    CHECK(wl3_cpg_use(false, &b, &b, &a) == WL3_CPG_SET_UNUSED && wl3_cpg_use(false, NULL, NULL, &a) == WL3_CPG_SET_UNUSED);
    CHECK(wl3_cpg_use(true, &a, &a, &a) == WL3_CPG_SET_UNUSED && wl3_cpg_use(true, &b, &b, &a) == WL3_CPG_SET_UNUSED);
    n = wl3_cpg_format(text, 8, &s);
    CHECK(n == 7 && strlen(text) == 7 && wl3_cpg_format(text, 0, &s) == 0);

    scenario = "rules: a move is in flight from its search while its vehicle acts, and ends once it has acted and stopped";
    memset(&f, 0, sizeof(f));
    CHECK(wl3_cpg_flight_step(&f, true, true, 0) == WL3_CPG_FLIGHT_OFF);
    wl3_cpg_flight_begin(&f, 1000);
    CHECK(wl3_cpg_flight_step(&f, true, false, 1000) == WL3_CPG_FLIGHT_ON); /* its own search, before CommandPathCar sets acting */
    CHECK(wl3_cpg_flight_step(&f, true, true, 1500) == WL3_CPG_FLIGHT_ON);
    CHECK(wl3_cpg_flight_step(&f, true, true, 1000 + WL3_CPG_FLIGHT_START_MS + 500) == WL3_CPG_FLIGHT_ON);
    CHECK(wl3_cpg_flight_step(&f, true, false, 1000 + WL3_CPG_FLIGHT_START_MS + 600) == WL3_CPG_FLIGHT_ENDED && !f.on);
    CHECK(wl3_cpg_flight_step(&f, true, true, 1000 + WL3_CPG_FLIGHT_START_MS + 700) == WL3_CPG_FLIGHT_OFF);
    scenario = "rules: a move that stopped acting ends even within its first moments";
    wl3_cpg_flight_begin(&f, 1000);
    CHECK(wl3_cpg_flight_step(&f, true, true, 1001) == WL3_CPG_FLIGHT_ON && wl3_cpg_flight_step(&f, true, false, 1002) == WL3_CPG_FLIGHT_ENDED);
    scenario = "rules: a move never seen acting ends after its start, one acting past the bound ends, and so does a destroyed vehicle";
    wl3_cpg_flight_begin(&f, 1000);
    CHECK(wl3_cpg_flight_step(&f, true, false, 1000 + WL3_CPG_FLIGHT_START_MS - 1) == WL3_CPG_FLIGHT_ON);
    CHECK(wl3_cpg_flight_step(&f, true, false, 1000 + WL3_CPG_FLIGHT_START_MS) == WL3_CPG_FLIGHT_ENDED);
    wl3_cpg_flight_begin(&f, 1000);
    CHECK(wl3_cpg_flight_step(&f, true, true, 1000 + WL3_CPG_FLIGHT_MAX_MS - 1) == WL3_CPG_FLIGHT_ON);
    CHECK(wl3_cpg_flight_step(&f, true, true, 1000 + WL3_CPG_FLIGHT_MAX_MS) == WL3_CPG_FLIGHT_ENDED);
    wl3_cpg_flight_begin(&f, 1000);
    CHECK(wl3_cpg_flight_step(&f, false, true, 1001) == WL3_CPG_FLIGHT_ENDED);
    footprint_rules();
    watch_rules();
    closure_rules();
}

typedef enum { K_NONE, K_MOB, K_ZONE, K_DICT, K_NODE, K_LIST, K_ASTAR, K_AI, K_PATH, K_BOX, K_ACTION, K_NPC_AI, K_NPC_AI_SUB } kind;
typedef struct fobj {
    unsigned char raw[0x600];
    kind kind;
    uint32_t net;
    bool destroyed;
    float pos[3];
    struct fobj *square;
    struct fobj *items[16];
    int item_count;
} fobj;
static fobj pool[192];
static int used;
static fobj *obj(kind k) {
    fobj *o;
    if (used >= (int)WL3_COUNT(pool)) {
        puts("FAIL car_path_guard: fake object pool exhausted");
        exit(1);
    }
    o = &pool[used++];
    memset(o, 0, sizeof(*o));
    o->kind = k;
    return o;
}
static fobj boxes[8];
static int box_next;
static fobj *box(const void *value, size_t size) {
    fobj *b = &boxes[box_next++ % 8];
    memset(b, 0, sizeof(*b));
    b->kind = K_BOX;
    memcpy(b->raw, value, size);
    return b;
}
static bool dict_has(const fobj *d, const fobj *key) {
    for (int i = 0; i < d->item_count; ++i)
        if (d->items[i] == key) return true;
    return false;
}

static bool guard_on, fallback_on, trace_on, debug_on, alloc_fails, store_fails;
static int local_faction, logs, guard_logs, search_logs, debugs, singleton_calls, alive_calls;
static char last_log[2048], last_debug[640], debug_lines[64][640];
static bool critters_on;
int wl3_feature_active(const wl3_feature *f) {
    return f == &car_path_guard ? guard_on : f == &car_path_fallback ? fallback_on : f == &car_path_trace ? trace_on : f == &car_path_critters ? critters_on : 0;
}
void wl3_log(const char *fmt, ...) {
    va_list a;
    va_start(a, fmt);
    vsnprintf(last_log, sizeof(last_log), fmt, a);
    va_end(a);
    ++logs;
    guard_logs += !strncmp(last_log, "car_path_guard:", 15);
    search_logs += !strncmp(last_log, "car_path_trace: net=", 20);
}
int wl3_debug_enabled(void) { return debug_on; }
void wl3_debug(const char *fmt, ...) {
    va_list a;
    if (!debug_on) return;
    va_start(a, fmt);
    vsnprintf(last_debug, sizeof(last_debug), fmt, a);
    va_end(a);
    if (debugs < (int)WL3_COUNT(debug_lines)) memcpy(debug_lines[debugs], last_debug, sizeof(debug_lines[0]));
    ++debugs;
}
int wl3_local_faction(void) { return local_faction; }
bool wl3_is_player_faction(int faction) { return faction == 0 || faction == 1 || faction == 232; }

typedef struct { void *code; } fake_method;
static void *fake_search(void *, void *, v3 *, v3 *, bool, bool, int, float, bool, float, const MethodInfo *);
static void fake_rotate(void *, void *, const MethodInfo *);
static void *fake_node(void *, v3 *, bool, const MethodInfo *);
static fake_method netid_method, search_method = {(void *)fake_search}, rotate_method = {(void *)fake_rotate}, node_method = {(void *)fake_node},
                                 able_method, component_method;
static char behaviour_class, astar_zone_class, ai_class, path_car_class_token, astar_class, npc_class, game_class_token, has_class_token, npc_combat_token,
    other_ai_token, sub_ai_token, game_instance_token, has_car_token, component_class_token, wander_class_token, patrol_class_token,
    wander_type_token, patrol_type_token, wander_type_object_token, patrol_type_object_token;
static enum {
    RESOLVE_ALL,
    NO_SEARCH,
    NO_PROBE,
    NO_NETID,
    NO_ROTATE,
    NO_PATH_CAR,
    NO_NODE,
    NO_ABLE_TO_MOVE,
    NO_GAME,
    NO_HAS,
    NO_NPC_COMBAT,
    NO_EXPORT,
    NO_ASSIGNABLE,
    NO_WANDER,
    NO_PATROL,
    NO_COMPONENT,
    NO_TYPE_EXPORT,
    RESOLVE_CASES
} unresolved;
Il2CppClass *wl3_class(const char *ns, const char *name) {
    if (!strcmp(ns, "UnityEngine.Networking") && !strcmp(name, "NetworkBehaviour")) return (Il2CppClass *)&behaviour_class;
    if (!strcmp(ns, "UnityEngine") && !strcmp(name, "Component")) return (Il2CppClass *)&component_class_token;
    if (*ns) return NULL;
    if (!strcmp(name, "SpawnerModifierWander")) return unresolved == NO_WANDER ? NULL : (Il2CppClass *)&wander_class_token;
    if (!strcmp(name, "SpawnerModifierPatrol")) return unresolved == NO_PATROL ? NULL : (Il2CppClass *)&patrol_class_token;
    if (!strcmp(name, "CombatAStarZone")) return (Il2CppClass *)&astar_zone_class;
    if (!strcmp(name, "AIBehaviour_Base")) return (Il2CppClass *)&ai_class;
    if (!strcmp(name, "AIAction_PathCar")) return unresolved == NO_PATH_CAR ? NULL : (Il2CppClass *)&path_car_class_token;
    if (!strcmp(name, "CombatAStar")) return (Il2CppClass *)&astar_class;
    if (!strcmp(name, "Npc")) return (Il2CppClass *)&npc_class;
    if (!strcmp(name, "Game")) return unresolved == NO_GAME ? NULL : (Il2CppClass *)&game_class_token;
    if (!strcmp(name, "Has")) return unresolved == NO_HAS ? NULL : (Il2CppClass *)&has_class_token;
    if (!strcmp(name, "AIBehaviour_NpcCombat")) return unresolved == NO_NPC_COMBAT ? NULL : (Il2CppClass *)&npc_combat_token;
    return NULL;
}
const MethodInfo *wl3_method(Il2CppClass *c, const char *name, int argc) {
    return c == (Il2CppClass *)&behaviour_class && !strcmp(name, "get_netId") && !argc && unresolved != NO_NETID ? (const MethodInfo *)&netid_method : NULL;
}
const MethodInfo *wl3_ui_method_rva(Il2CppClass *c, const char *name, DWORD rva) {
    if (c == (Il2CppClass *)&astar_zone_class && !strcmp(name, "Search") && rva == SEARCH_RVA && unresolved != NO_SEARCH) return (const MethodInfo *)&search_method;
    if (c == (Il2CppClass *)&ai_class && !strcmp(name, "RotateVehicleToGrid") && rva == ROTATE_RVA && unresolved != NO_ROTATE)
        return (const MethodInfo *)&rotate_method;
    if (c == (Il2CppClass *)&astar_class && !strcmp(name, "GetNodeByPosition") && rva == NODE_BY_POSITION_RVA && unresolved != NO_NODE)
        return (const MethodInfo *)&node_method;
    if (c == (Il2CppClass *)&npc_class && !strcmp(name, "IsAbleToMove") && rva == NPC_ABLE_TO_MOVE_RVA && unresolved != NO_ABLE_TO_MOVE)
        return (const MethodInfo *)&able_method;
    if (c == (Il2CppClass *)&component_class_token && !strcmp(name, "GetComponent") && rva == COMPONENT_BY_TYPE_RVA && unresolved != NO_COMPONENT)
        return (const MethodInfo *)&component_method;
    return NULL;
}
static const void *fake_class_type(Il2CppClass *c) {
    return c == (Il2CppClass *)&wander_class_token ? (const void *)&wander_type_token : c == (Il2CppClass *)&patrol_class_token ? (const void *)&patrol_type_token : NULL;
}
static Il2CppObject *fake_type_object(const void *type) {
    return type == &wander_type_token   ? (Il2CppObject *)&wander_type_object_token
           : type == &patrol_type_token ? (Il2CppObject *)&patrol_type_object_token
                                        : NULL;
}
static int class_of_calls;
static Il2CppClass *fake_class_of(Il2CppObject *o) {
    kind k = ((fobj *)o)->kind;
    ++class_of_calls;
    return k == K_NPC_AI ? (Il2CppClass *)&npc_combat_token : k == K_NPC_AI_SUB ? (Il2CppClass *)&sub_ai_token : (Il2CppClass *)&other_ai_token;
}
/* A subclass of AIBehaviour_NpcCombat passes Npc.IsAbleToMove's class test, as IL2CPP's isinst does. */
static bool fake_assignable(Il2CppClass *to, Il2CppClass *from) {
    return to == from || (to == (Il2CppClass *)&npc_combat_token && from == (Il2CppClass *)&sub_ai_token);
}
FARPROC wl3_il2cpp_export(const char *name) {
    if (unresolved == NO_EXPORT) return NULL;
    if (!strcmp(name, "il2cpp_object_get_class")) return (FARPROC)fake_class_of;
    if (!strcmp(name, "il2cpp_class_is_assignable_from")) return unresolved == NO_ASSIGNABLE ? NULL : (FARPROC)fake_assignable;
    if (!strcmp(name, "il2cpp_class_get_type")) return unresolved == NO_TYPE_EXPORT ? NULL : (FARPROC)fake_class_type;
    if (!strcmp(name, "il2cpp_type_get_object")) return unresolved == NO_TYPE_EXPORT ? NULL : (FARPROC)fake_type_object;
    return NULL;
}
void *wl3_method_pointer(const MethodInfo *m) { return m ? ((const fake_method *)m)->code : NULL; }
static fobj *astar_singleton, *game, *input, *fight;
void *wl3_ui_singleton(const char *ns, const char *type) {
    ++singleton_calls;
    if (*ns) return NULL;
    return !strcmp(type, "CombatAStar") ? astar_singleton : !strcmp(type, "Game") ? game : !strcmp(type, "InputManager") ? input : NULL;
}
FieldInfo *wl3_static_field(Il2CppClass *c, const char *name) {
    if (c == (Il2CppClass *)&game_class_token && !strcmp(name, "instance")) return (FieldInfo *)&game_instance_token;
    if (c == (Il2CppClass *)&has_class_token && !strcmp(name, "<Car>k__BackingField")) return (FieldInfo *)&has_car_token;
    return NULL;
}
static bool has_car_value, statics_fail, has_read_fails, no_game_instance;
static int game_reads;
int wl3_static_read(Il2CppClass *c, FieldInfo *f, void *out) {
    if (statics_fail) return 0;
    if (c == (Il2CppClass *)&game_class_token && f == (FieldInfo *)&game_instance_token) {
        ++game_reads;
        *(void **)out = no_game_instance ? NULL : game;
        return 1;
    }
    if (c == (Il2CppClass *)&has_class_token && f == (FieldInfo *)&has_car_token && !has_read_fails) {
        *(bool *)out = has_car_value;
        return 1;
    }
    return 0;
}
void *wl3_ui_unbox(void *o) { return o && ((fobj *)o)->kind == K_BOX ? ((fobj *)o)->raw : NULL; }
int wl3_ui_alive(void *o) {
    ++alive_calls;
    return o && !((fobj *)o)->destroyed;
}
static fobj *nodes[8];
#define FAKE_THROWS 0x5E8u
#define FAKE_WANDER 0x5F0u
#define FAKE_PATROL 0x5F8u
_Static_assert(FAKE_PATROL + sizeof(void *) <= sizeof(((fobj *)0)->raw), "a FAKE_ field lies past the fake object's bytes");
static int component_calls;
int wl3_ui_invoke_quiet(const MethodInfo *m, void *o, void **args, void **out) {
    fobj *self = o;
    if (out) *out = NULL;
    if (m == (const MethodInfo *)&netid_method) {
        if (!self || self->destroyed) return 0; /* the game's getter throws on a destroyed object */
        *out = box(&self->net, sizeof(self->net));
        return 1;
    }
    if (m == (const MethodInfo *)&component_method) {
        unsigned bit = args[0] == (void *)&wander_type_object_token ? 1u : args[0] == (void *)&patrol_type_object_token ? 2u : 0u;
        ++component_calls;
        CHECK(bit != 0u);
        if (!bit || !self || !F(void *, self, OBJECT_NATIVE) || (F(unsigned, self, FAKE_THROWS) & bit)) return 0;
        *out = F(void *, self, bit == 1u ? FAKE_WANDER : FAKE_PATROL);
        return 1;
    }
    return 0;
}
#define FAKE_RVA 0x102BF26u
DWORD wl3_rva_of(const void *address) { return address ? FAKE_RVA : 0; }
static int barrier_writes;
int wl3_store_reference(Il2CppObject *owner, void **slot, void *value) {
    CHECK(owner && (unsigned char *)slot >= ((fobj *)owner)->raw && (unsigned char *)slot < ((fobj *)owner)->raw + sizeof(((fobj *)owner)->raw));
    if (store_fails) return 0;
    *slot = value;
    ++barrier_writes;
    return 1;
}
static int handles_live, handles_made;
uint32_t wl3_gc_handle(Il2CppObject *o, int pinned) {
    CHECK(!pinned);
    if (!o) return 0;
    ++handles_live;
    ++handles_made;
    return (uint32_t)((fobj *)o - pool) + 1u;
}
Il2CppObject *wl3_gc_target(uint32_t h) { return h ? (Il2CppObject *)&pool[h - 1u] : NULL; }
void wl3_gc_free(uint32_t h) {
    if (h) --handles_live;
}
static fobj *allocated;
Il2CppObject *wl3_object_new(Il2CppClass *c) {
    CHECK(c == (Il2CppClass *)&path_car_class_token);
    if (alloc_fails) return NULL;
    allocated = obj(K_ACTION);
    return (Il2CppObject *)allocated;
}
static unsigned char able_to_move_code[sizeof(able_to_move_body)];
void *wl3_rva(DWORD rva) { return rva == ABLE_TO_MOVE_BODY_RVA ? (void *)able_to_move_code : (void *)(uintptr_t)(0x180000000ull + rva); }

static fobj *zone, *closed_set, *car, *pc, *ai, *result_list;
static struct {
    int calls;
    void *zone, *mob, *stamp_seen;
    v3 *start, *goal;
    bool ladders, limit, anywhere;
    int ap;
    float speed, range;
    const MethodInfo *m;
} searched;
static int builds, moved_calls;
static bool moved_stamps;
static fobj *node_by(const v3 *p) {
    for (int i = 0; i < (int)WL3_COUNT(nodes); ++i)
        if (nodes[i] && nodes[i]->pos[0] == p->x && nodes[i]->pos[2] == p->z) return nodes[i];
    return NULL;
}
#define FAKE_CLOSED 0x28u
#define NODE_ID 0x10u
static int probes;
static wl3_cpg_built probe_built;
static void *probe_mobs[8];
int wl3_cpg_probe_bind(void) { return unresolved != NO_PROBE; }
void *wl3_cpg_probe_node_at(const float pos[3]) {
    v3 p = {pos[0], pos[1], pos[2]};
    return node_by(&p);
}
void wl3_cpg_probe(void *z, void *node, int shape, const wl3_cpg_built *last, wl3_cpg_footprint *out) {
    wl3_cpg_cell *centre;
    ++probes;
    memset(&probe_built, 0, sizeof(probe_built));
    if (last) probe_built = *last;
    if (probes <= (int)WL3_COUNT(probe_mobs)) probe_mobs[probes - 1] = probe_built.mob;
    memset(out, 0, sizeof(*out));
    out->radius = wl3_cpg_radius(shape);
    out->size_needed = wl3_cpg_size_needed(shape);
    if (!node) return;
    out->found = true;
    out->x = F(int, node, NODE_ID);
    out->z = F(int, node, NODE_ID + 4);
    for (int i = 0; i <= 2 * out->radius; ++i)
        for (int j = 0; j <= 2 * out->radius; ++j) out->cell[i][j].state = WL3_CPG_CELL_OPEN;
    centre = &out->cell[out->radius][out->radius];
    if (dict_has(F(fobj *, z, FAKE_CLOSED), node)) {
        centre->state = WL3_CPG_CELL_OCCUPIED;
        centre->cause.kind = WL3_CPG_BY_NO_MOB;
    }
}
static void model_generate_closed(void *z, void *mob, int shape, bool include, bool force, const MethodInfo *m) {
    fobj *mobs[] = {car, pc};
    (void)shape;
    (void)include;
    (void)force;
    (void)m;
    ++builds;
    closed_set->item_count = 0;
    for (int i = 0; i < 2; ++i)
        if (mobs[i] != mob && mobs[i]->square) closed_set->items[closed_set->item_count++] = mobs[i]->square;
    F(void *, z, ASTAR_LAST_CLOSED) = mob;
}
static void model_mob_moved(void *z, void *mob, void *from, const MethodInfo *m) {
    (void)from;
    (void)m;
    ++moved_calls;
    if (moved_stamps) F(void *, z, ASTAR_LAST_CLOSED) = mob;
}
static void mob_moved(fobj *mob, fobj *to) {
    fobj *from = mob->square;
    mob->square = to;
    mob_moved_detour(zone, mob, from, NULL);
}
static void *fake_search(void *z, void *mob, v3 *start, v3 *goal, bool ladders, bool limit, int ap, float speed, bool anywhere, float range, const MethodInfo *m) {
    fobj *from = node_by(start), *to = node_by(goal);
    ++searched.calls;
    searched.zone = z;
    searched.mob = mob;
    searched.stamp_seen = F(void *, z, ASTAR_LAST_CLOSED);
    searched.start = start;
    searched.goal = goal;
    searched.ladders = ladders;
    searched.limit = limit;
    searched.ap = ap;
    searched.speed = speed;
    searched.anywhere = anywhere;
    searched.range = range;
    searched.m = m;
    F(int, result_list, LIST_SIZE) = 0;
    if (from == to) return result_list;
    if (mob != F(void *, z, ASTAR_LAST_CLOSED)) generate_closed_detour(z, mob, F(int, mob, MOB_SQUARE_SHAPE), true, true, NULL);
    F(int, result_list, LIST_SIZE) = dict_has(closed_set, from) || dict_has(closed_set, to) ? 0 : 3;
    return result_list;
}
static struct {
    int calls;
    void *astar;
    v3 *pos;
    bool closest_seen;
    const MethodInfo *m_seen;
} noded;
static void *fake_node(void *astar, v3 *pos, bool closest, const MethodInfo *m) {
    ++noded.calls;
    noded.astar = astar;
    noded.pos = pos;
    noded.closest_seen |= closest;
    if (m) noded.m_seen = m;
    return node_by(pos);
}
/* GenerateClosed's Game.npcs loop as the binary runs it, after the build's start has stamped its mob. */
#define MOB_PATH_THROUGH 0x194u /* Mob.shouldPathThroughMobsAndDestructables, which no rule here reads */
static fobj *npcs[24], *recorded[16];
static int npc_count;
static void npcs_build(fobj *z, fobj *mob) {
    F(void *, z, ASTAR_LAST_CLOSED) = mob;
    closed_set->item_count = 0;
    for (int i = 0; i < npc_count; ++i) {
        fobj *n = npcs[i];
        v3 at = {n->pos[0], n->pos[1], n->pos[2]};
        void *node;
        if (F(unsigned char, n, MOB_STATE) == 2 || !F(bool, n, NPC_IGNORE_COMBAT)) continue;
        if (!(node = npc_node(astar_singleton, &at, z, n)) || dict_has(closed_set, node)) continue;
        recorded[closed_set->item_count] = n;
        closed_set->items[closed_set->item_count++] = node;
    }
}
static bool closed_for(const fobj *n) {
    for (int i = 0; i < closed_set->item_count; ++i)
        if (recorded[i] == n) return true;
    return false;
}
static void critter_moves(fobj *n, unsigned i) {
    memcpy(n->pos, nodes[3 + i % 2]->pos, sizeof(n->pos));
    npcs_build(zone, car);
}
static void *live(fobj *o, bool is_live) { return F(void *, o, OBJECT_NATIVE) = is_live ? o : NULL; }
static fobj *ambient(uint32_t net, int at, int shape, bool can_move) {
    fobj *n = obj(K_MOB), *ai_of = obj(K_NPC_AI), *weights = obj(K_NONE), *spawner = obj(K_NONE);
    n->net = net;
    memcpy(n->pos, nodes[at]->pos, sizeof(n->pos));
    F(int, n, MOB_SQUARE_SHAPE) = shape;
    F(bool, n, NPC_IGNORE_COMBAT) = true;
    F(void *, n, MOB_COMBAT_AI) = ai_of;
    F(void *, ai_of, AI_WEIGHTS) = weights;
    F(bool, weights, WEIGHTS_CAN_MOVE) = can_move;
    F(void *, n, NPC_SPAWNER) = spawner;
    (void)live(spawner, true);
    F(void *, spawner, FAKE_WANDER) = obj(K_NONE);
    npcs[npc_count++] = n;
    return n;
}
static fobj *spawner_of(fobj *n) { return F(fobj *, n, NPC_SPAWNER); }
static fobj *patrolling(fobj *n, int mode, int live_count, int destroyed, bool wanders) {
    fobj *patrol = obj(K_NONE), *points = obj(K_NONE);
    if (!wanders) F(void *, spawner_of(n), FAKE_WANDER) = NULL;
    F(void *, spawner_of(n), FAKE_PATROL) = patrol;
    F(int, patrol, PATROL_LOOP_MODE) = mode;
    F(void *, patrol, PATROL_POINTS) = points;
    F(uintptr_t, points, ARRAY_LENGTH) = (uintptr_t)(live_count + destroyed);
    for (int i = 0; i <= live_count + destroyed; ++i) {
        fobj *point = obj(K_NONE);
        (void)live(point, i < live_count || i == live_count + destroyed); /* past the end, so a loop that reads one entry too many opens the one-live-point case */
        F(void *, points, ARRAY_ITEMS + (size_t)i * sizeof(void *)) = point;
    }
    return patrol;
}
static int rotations;
static void *rotated_ai, *rotated_path;
static void fake_rotate(void *a, void *path, const MethodInfo *m) {
    (void)m;
    ++rotations;
    rotated_ai = a;
    rotated_path = path;
}
static v3 at_node(int i) {
    v3 v = {nodes[i]->pos[0], nodes[i]->pos[1], nodes[i]->pos[2]};
    return v;
}
static void reset(const char *name) {
    scenario = name;
    used = 0;
    memset(&searched, 0, sizeof(searched));
    memset(built, 0, sizeof(built));
    memset(&clear_rate, 0, sizeof(clear_rate));
    memset(&search_rate, 0, sizeof(search_rate));
    memset(&skip_rate, 0, sizeof(skip_rate));
    built_next = 0;
    flight_end();
    watch_end();
    memset(&watch, 0, sizeof(watch));
    handles_live = handles_made = 0;
    builds = moved_calls = rotations = logs = guard_logs = search_logs = debugs = barrier_writes = probes = singleton_calls = alive_calls = 0;
    last_log[0] = last_debug[0] = 0;
    memset(debug_lines, 0, sizeof(debug_lines));
    memset(&probe_built, 0, sizeof(probe_built));
    memset(probe_mobs, 0, sizeof(probe_mobs));
    watch_opened_ms = 0;
    guard_on = fallback_on = trace_on = moved_stamps = true;
    debug_on = alloc_fails = store_fails = false;
    unresolved = RESOLVE_ALL;
    local_faction = 1;
    rotated_ai = rotated_path = NULL;
    allocated = NULL;
    astar_singleton = obj(K_ASTAR);
    for (int i = 0; i < (int)WL3_COUNT(nodes); ++i) {
        nodes[i] = obj(K_NODE);
        nodes[i]->pos[0] = 1.5f * (float)i;
        nodes[i]->pos[2] = 30.0f;
        F(int, nodes[i], NODE_ID) = 100 + i;
        F(int, nodes[i], NODE_ID + 4) = 20;
    }
    zone = obj(K_ZONE);
    closed_set = obj(K_DICT);
    F(void *, zone, FAKE_CLOSED) = closed_set;
    car = obj(K_MOB);
    car->net = 509;
    F(int, car, MOB_SQUARE_SHAPE) = 2;
    car->square = nodes[1];
    fight = obj(K_NONE);
    F(bool, car, MOB_IN_COMBAT) = true;
    F(void *, car, MOB_ZONE) = fight;
    F(void *, zone, ASTAR_ZONE_FIGHT) = fight;
    F(int, fight, ZONE_CURRENT_FACTION) = 0;
    game = obj(K_NONE);
    F(void *, game, GAME_CAR) = car;
    input = obj(K_NONE);
    pc = obj(K_MOB);
    pc->net = 511;
    pc->square = nodes[6];
    ai = obj(K_AI);
    F(void *, ai, AIB_MOB) = car;
    result_list = obj(K_LIST);
    generate_closed_original = model_generate_closed;
    mob_moved_original = model_mob_moved;
    search_original = fake_search;
    rotate_original = fake_rotate;
    path_car_class = (Il2CppClass *)&path_car_class_token;
    netid_m = (const MethodInfo *)&netid_method;
    critters_on = has_car_value = true;
    statics_fail = has_read_fails = no_game_instance = false;
    game_reads = 0;
    memset(&critter_rate, 0, sizeof(critter_rate));
    memset(&critters_seen, 0, sizeof(critters_seen));
    memset(&noded, 0, sizeof(noded));
    memset(npcs, 0, sizeof(npcs));
    memset(recorded, 0, sizeof(recorded));
    npc_count = 0;
    node_original = fake_node;
    game_class = (Il2CppClass *)&game_class_token;
    game_field = (FieldInfo *)&game_instance_token;
    has_class = (Il2CppClass *)&has_class_token;
    has_car_field = (FieldInfo *)&has_car_token;
    npc_combat_class = (Il2CppClass *)&npc_combat_token;
    class_of = fake_class_of;
    assignable = fake_assignable;
    memcpy(able_to_move_code, able_to_move_body, sizeof(able_to_move_code));
    wander_class = (Il2CppClass *)&wander_class_token;
    patrol_class = (Il2CppClass *)&patrol_class_token;
    component_m = (const MethodInfo *)&component_method;
    class_type = fake_class_type;
    type_object = fake_type_object;
    component_calls = class_of_calls = 0;
}
static int car_move(int from, int to) {
    v3 a = at_node(from), b = at_node(to);
    void *list = car_search(zone, car, &a, &b, true, false, 0, 4.5f, true, 0.0f, NULL);
    CHECK(list == result_list && searched.start == &a && searched.goal == &b);
    return list_count(list);
}
/* Any other search for the vehicle (the host's path preview, its movement range), straight to Search. */
static int car_preview(int from, int to) {
    v3 a = at_node(from), b = at_node(to);
    return list_count(fake_search(zone, car, &a, &b, false, false, 0, 4.5f, false, 0.0f, NULL));
}
/* The Kodiak's first move builds the set for it; mid-move a build for another character closes the Kodiak's footprint
 * where the move ends (GetCurrentSquare(true)); the move's FinishedMoving stamps the Kodiak. */
static void stale_stamp(void) {
    CHECK(car_move(1, 2) == 3 && builds == 1);
    car->square = nodes[2];
    generate_closed_detour(zone, pc, 0, true, false, NULL);
    mob_moved(car, nodes[2]);
    CHECK(dict_has(closed_set, nodes[2]) && moved_calls == 1);
}

static void guard(void) {
    reset("guard (control): the base game's next search for the vehicle reuses a set built for another mob and finds nothing, on every move after");
    guard_on = false;
    stale_stamp();
    CHECK(F(void *, zone, ASTAR_LAST_CLOSED) == car && !barrier_writes && !strstr(last_log, "car_path_guard"));
    CHECK(car_move(2, 3) == 0 && searched.stamp_seen == car && builds == 2);
    CHECK(car_move(2, 3) == 0 && car_preview(2, 3) == 0 && builds == 2);

    reset("guard: the move on another mob's set clears the stamp, and the vehicle's next search rebuilds once and finds its path");
    stale_stamp();
    CHECK(F(void *, zone, ASTAR_LAST_CLOSED) == NULL && barrier_writes == 1);
    CHECK(car_move(2, 3) == 3 && searched.stamp_seen == NULL && builds == 3 && !dict_has(closed_set, nodes[2]));
    CHECK(car_move(2, 3) == 3 && builds == 3);

    reset("guard: without the trace feature the fix works the same");
    trace_on = false;
    stale_stamp();
    CHECK(F(void *, zone, ASTAR_LAST_CLOSED) == NULL && barrier_writes == 1);
    CHECK(car_move(2, 3) == 3 && builds == 3);

    reset("guard: the rebuild also reaches a search that isn't the command's (the host's preview or movement range)");
    stale_stamp();
    CHECK(car_preview(2, 3) == 3 && builds == 3 && F(void *, zone, ASTAR_LAST_CLOSED) == car);
    CHECK(car_move(2, 3) == 3 && builds == 3);

    reset("guard: a move on the vehicle's own set keeps its stamp, and its next search reuses the set");
    local_faction = 0;
    CHECK(car_move(1, 2) == 3 && builds == 1);
    mob_moved(car, nodes[2]);
    CHECK(F(void *, zone, ASTAR_LAST_CLOSED) == car && !barrier_writes && !guard_logs);
    CHECK(car_move(2, 3) == 3 && builds == 1);

    reset("guard: a one-square mob that stops during the vehicle's move stamps the vehicle's set; the vehicle's stop clears it and its next "
          "search rebuilds once");
    local_faction = 0;
    CHECK(car_move(1, 2) == 3 && builds == 1);
    mob_moved(pc, nodes[5]);
    mob_moved(car, nodes[2]);
    CHECK(F(void *, zone, ASTAR_LAST_CLOSED) == NULL && barrier_writes == 1 && strstr(last_log, "stamped for net=511"));
    CHECK(car_move(2, 3) == 3 && builds == 2);
    reset("guard (control): there the base game keeps the vehicle's stamp and reuses its set");
    guard_on = false;
    CHECK(car_move(1, 2) == 3 && builds == 1);
    mob_moved(pc, nodes[5]);
    mob_moved(car, nodes[2]);
    CHECK(F(void *, zone, ASTAR_LAST_CLOSED) == car && car_move(2, 3) == 3 && builds == 1);

    reset("guard: a one-square mob's move is stamped as in the base game");
    CHECK(car_move(1, 2) == 3);
    mob_moved(pc, nodes[5]);
    CHECK(F(void *, zone, ASTAR_LAST_CLOSED) == pc && !barrier_writes && moved_calls == 1);

    reset("guard: a move with no stamp before it (after TransitionCleanup) leaves none");
    mob_moved(car, nodes[2]);
    CHECK(F(void *, zone, ASTAR_LAST_CLOSED) == NULL && barrier_writes == 1 && strstr(last_log, "stamped for none"));

    reset("guard: every peer logs the clear with the stamp it replaced, the host too");
    local_faction = 0;
    F(void *, zone, ASTAR_LAST_CLOSED) = pc;
    mob_moved(car, nodes[2]);
    CHECK(logs == 1 && !strcmp(last_log, "car_path_guard: net=509 (shape 2) finished moving on a closed set stamped for net=511, so the stamp is cleared "
                                         "and its next search rebuilds the set"));
    scenario = "guard: a destroyed stamp is named as one";
    pc->destroyed = true;
    F(void *, zone, ASTAR_LAST_CLOSED) = pc;
    mob_moved(car, nodes[3]);
    CHECK(logs == 2 && strstr(last_log, "stamped for a destroyed mob"));

    reset("guard: the clears' lines have a rate limit, the clears don't");
    for (int i = 0; i < 200; ++i) {
        F(void *, zone, ASTAR_LAST_CLOSED) = pc;
        mob_moved(car, nodes[i % 2 ? 2 : 3]);
    }
    CHECK(logs > 0 && logs < 200 && barrier_writes == 200 && moved_calls == 200);

    reset("guard: only the stamp the move itself wrote is cleared");
    moved_stamps = false;
    F(void *, zone, ASTAR_LAST_CLOSED) = pc;
    mob_moved(car, nodes[2]);
    CHECK(F(void *, zone, ASTAR_LAST_CLOSED) == pc && !barrier_writes && !logs);
    reset("guard: a clear that can't be written says so");
    store_fails = true;
    F(void *, zone, ASTAR_LAST_CLOSED) = pc;
    mob_moved(car, nodes[2]);
    CHECK(F(void *, zone, ASTAR_LAST_CLOSED) == car && logs == 1 && strstr(last_log, "couldn't be cleared"));

    reset("guard: switched off, HandleMobMoved runs as the base game's");
    guard_on = false;
    F(void *, zone, ASTAR_LAST_CLOSED) = pc;
    mob_moved(car, nodes[2]);
    CHECK(F(void *, zone, ASTAR_LAST_CLOSED) == car && moved_calls == 1 && !barrier_writes && !logs);
}

#define UNREAD_ROWS "?. ?. ?. ?. ?./?. ?. ?. ?. ?./?. ?. ?. ?. ?./?. ?. ?. ?. ?./?. ?. ?. ?. ?., centre size unknown, needs 5"
static void trace(void) {
    v3 a, b;
    wl3_cpg_built last;
    fobj *other;
    char expected[256];
    reset("trace: each peer logs each vehicle command's search with the set its result came from and the footprints read after it, so a set the "
          "search rebuilt is the one described");
    stale_stamp();
    logs = probes = 0;
    CHECK(dict_has(closed_set, nodes[2]));
    (void)car_move(2, 3);
    CHECK(logs == 1 && probes == 2 && !dict_has(closed_set, nodes[2]));
    CHECK(!strcmp(last_log, "car_path_trace: net=509's RpcCommandPathCar search found 3 nodes; it rebuilt the set (stamped for none) for net=509 from RVA "
                            "0x102BF26, discarding the one built for net=511 from RVA 0x102BF26; shape 2; read after it in 250 us " LEGEND ", start [102,20]: "
                            UNREAD_ROWS ", all open; goal [103,20]: " UNREAD_ROWS ", all open"));
    CHECK(probe_built.known && probe_built.mob == car && probe_built.caller_rva == FAKE_RVA);
    CHECK(probe_mobs[0] == car && probe_mobs[1] == car);
    scenario = "trace: a reused set is described as the search found it, closed squares included";
    closed_set->items[closed_set->item_count++] = nodes[3];
    (void)car_move(2, 3);
    CHECK(logs == 2 &&
          strstr(last_log, "found 0 nodes; it reused the set (stamped for net=509), built for net=509 from RVA 0x102BF26; shape 2;") &&
          strstr(last_log, "goal [103,20]: ?. ?. ?. ?. ?./?. ?. ?. ?. ?./?. ?. ?o ?. ?./") &&
          strstr(last_log, "needs 5, not open: [103,20] occupied, with no mob recorded there"));
    scenario = "trace: a search from a square to itself on the vehicle's own stamp says it returned without using the set";
    (void)car_move(3, 3);
    CHECK(logs == 3 && strstr(last_log, "found 0 nodes; it returned without using the set (stamped for net=509), last built for net=509 from RVA 0x102BF26; "
                                        "shape 2;") &&
          builds == 3);
    scenario = "trace: a search from a square to itself on another mob's stamp says it returned without using the set";
    F(void *, zone, ASTAR_LAST_CLOSED) = pc;
    (void)car_move(3, 3);
    CHECK(logs == 4 && strstr(last_log, "found 0 nodes; it returned without using the set (stamped for net=511), last built for net=509 from RVA 0x102BF26; "
                                        "shape 2;") &&
          builds == 3);

    reset("trace: the search gets every argument unchanged, and its list comes back");
    a = at_node(1);
    b = at_node(4);
    CHECK(pushes_search(zone, car, &a, &b, true, false, 7, 3.25f, true, 2.5f, (const MethodInfo *)&search_method) == result_list);
    CHECK(searched.calls == 1 && searched.zone == zone && searched.mob == car && searched.start == &a && searched.goal == &b);
    CHECK(searched.ladders && !searched.limit && searched.ap == 7 && searched.speed == 3.25f && searched.anywhere && searched.range == 2.5f &&
          searched.m == (const MethodInfo *)&search_method);
    CHECK(logs == 1 && strstr(last_log, "net=509's RpcCommandPathCarWithPushes search found"));

    reset("trace: a destroyed stamp, a zone with no build seen, a node off the grid");
    pc->destroyed = true;
    F(void *, zone, ASTAR_LAST_CLOSED) = pc;
    a = at_node(1);
    b.x = 999.0f;
    b.y = 0.0f;
    b.z = 999.0f;
    (void)car_search(zone, car, &a, &b, true, false, 0, 4.5f, true, 0.0f, NULL);
    CHECK(logs == 1 && strstr(last_log, "it rebuilt the set (stamped for a destroyed mob) for net=509 from RVA 0x102BF26, discarding the one built for "
                                        "unknown;") &&
          strstr(last_log, "goal no node"));

    reset("trace: the host and single player log the search too");
    local_faction = 0;
    (void)car_move(1, 2);
    CHECK(logs == 1 && strstr(last_log, "car_path_trace: net=509's RpcCommandPathCar search found 3 nodes") && searched.calls == 1);
    reset("trace: the search lines have a rate limit, and a search without a line reads no footprint");
    for (int i = 0; i < 200; ++i) (void)car_move(1, 2);
    CHECK(search_logs > 0 && search_logs < 200 && searched.calls == 200 && probes == 2 * search_logs);
    reset("trace: switched off, the search only searches");
    trace_on = false;
    debug_on = true;
    (void)car_move(1, 2);
    CHECK(searched.calls == 1 && !logs && !debugs && !flight.on && !probes);

    reset("trace: every build is recorded per zone, with its mob and caller, and no line below debug");
    generate_closed_detour(zone, pc, 0, true, false, NULL);
    CHECK(builds == 1 && built_for(zone) && wl3_gc_target(built_for(zone)->mob) == (Il2CppObject *)pc && !debugs);
    generate_closed_detour(zone, car, 2, false, false, NULL);
    last = wl3_car_path_last_build(zone);
    CHECK(builds == 2 && handles_live == 1 && last.known && last.mob == car && last.caller_rva == FAKE_RVA);
    generate_closed_detour(zone, NULL, 0, true, false, NULL);
    last = wl3_car_path_last_build(zone);
    CHECK(last.known && !last.mob && !handles_live && !wl3_car_path_last_build(&pool[60]).known);

    reset("trace: at debug, Game.car's builds are kept from its command and written at its next, with number, time, mob, caller and where each falls");
    debug_on = true;
    a = at_node(1);
    b = at_node(3);
    (void)car_search(zone, car, &a, &b, true, false, 0, 4.5f, true, 0.0f, NULL);
    CHECK(!debugs && watch.total == 1 && watch_mob && flight.on);
    F(int, car, MOB_ACTION_STATE) = ACTING_STATE;
    fake_now += WL3_CPG_FLIGHT_START_MS * 2;
    generate_closed_detour(zone, pc, 0, true, false, NULL);
    F(int, car, MOB_ACTION_STATE) = 2;
    generate_closed_detour(zone, NULL, 0, true, false, NULL);
    CHECK(!flight.on && !flight_mob && watch.total == 3 && !debugs);
    scenario = "trace: an NPC turn's builds aren't kept, and cost no lookup before the turn's test";
    F(int, fight, ZONE_CURRENT_FACTION) = 205;
    singleton_calls = alive_calls = 0;
    generate_closed_detour(zone, NULL, 0, true, false, NULL);
    CHECK(watch.total == 3 && watch_mob && !singleton_calls && !alive_calls);
    F(int, fight, ZONE_CURRENT_FACTION) = 1;
    fake_now += 300;
    generate_closed_detour(zone, pc, 0, true, false, NULL);
    CHECK(watch.total == 4 && !debugs);
    (void)car_move(3, 1);
    CHECK(debugs == 5 && !strcmp(debug_lines[0], "car_path_trace: net=509's window from its command: 4 builds, the last 4 follow"));
    CHECK(!strcmp(debug_lines[1], "car_path_trace: build 1 of 4, +0 ms: GenerateClosed for net=509 (shape 2) from RVA 0x102BF26 in net=509's command "
                                  "search"));
    CHECK(!strcmp(debug_lines[2], "car_path_trace: build 2 of 4, +2000 ms: GenerateClosed for net=511 (shape 0) from RVA 0x102BF26 while net=509's move is "
                                  "in flight"));
    CHECK(!strcmp(debug_lines[3], "car_path_trace: build 3 of 4, +2000 ms: GenerateClosed for none (shape 0) from RVA 0x102BF26 after net=509's move, before "
                                  "its next command"));
    CHECK(!strcmp(debug_lines[4], "car_path_trace: build 4 of 4, +2300 ms: GenerateClosed for net=511 (shape 0) from RVA 0x102BF26 after net=509's move, "
                                  "before its next command"));
    scenario = "trace: the window ends, and is written, once the vehicle is out of the fight";
    CHECK(watch.total == 1);
    F(bool, car, MOB_IN_COMBAT) = false;
    fake_now += WL3_CPG_FLIGHT_START_MS * 2;
    generate_closed_detour(zone, pc, 0, true, false, NULL);
    CHECK(debugs == 7 && !watch_mob && handles_live == 1 && !strcmp(debug_lines[5], "car_path_trace: net=509's window from its command: 1 build, the last 1 follow") &&
          strstr(debug_lines[6], "build 1 of 1, +0 ms: GenerateClosed for net=509 (shape 2)"));
    reset("trace: its flights don't need the guard");
    guard_on = false;
    debug_on = true;
    (void)car_move(1, 3);
    CHECK(flight.on && watch.total == 1 && watch.held[0].when == WL3_CPG_BUILD_IN_SEARCH);
    reset("trace: a command whose search found no path starts no flight, and its later builds say so");
    debug_on = true;
    pc->square = nodes[6];
    CHECK(car_move(1, 6) == 0 && !flight.on && !flight_mob && watch.total == 1 && watch.held[0].when == WL3_CPG_BUILD_IN_SEARCH);
    generate_closed_detour(zone, pc, 0, true, false, NULL);
    CHECK(watch.total == 2 && watch.held[1].when == WL3_CPG_BUILD_AFTER_NO_PATH);
    pc->square = nodes[7];
    (void)car_move(1, 3);
    CHECK(debugs == 3 && strstr(debug_lines[1], "build 1 of 2, +0 ms: GenerateClosed for net=509 (shape 2) from RVA 0x102BF26 in net=509's command search") &&
          strstr(debug_lines[2], "build 2 of 2, +0 ms: GenerateClosed for net=511 (shape 0) from RVA 0x102BF26 after net=509's command found no path, before its "
                                 "next command"));
    CHECK(flight.on && watch_moved);
    reset("trace: a search flag left set, as a search that throws leaves it, labels no build past WL3_CPG_FLIGHT_START_MS as the search's");
    debug_on = true;
    pc->square = nodes[6];
    CHECK(car_move(1, 6) == 0 && watch.total == 1);
    searching = true;
    fake_now += WL3_CPG_FLIGHT_START_MS - 1;
    generate_closed_detour(zone, pc, 0, true, false, NULL);
    fake_now += 1;
    generate_closed_detour(zone, pc, 0, true, false, NULL);
    searching = false;
    CHECK(watch.total == 3 && watch.held[1].when == WL3_CPG_BUILD_IN_SEARCH && watch.held[2].when == WL3_CPG_BUILD_AFTER_NO_PATH);
    reset("trace: a build in a command's search is the search's even while the last move's flight is still on");
    debug_on = true;
    CHECK(car_move(1, 3) == 3 && flight.on);
    F(void *, zone, ASTAR_LAST_CLOSED) = pc;
    CHECK(car_move(3, 1) == 3 && watch.total == 1 && watch.held[0].when == WL3_CPG_BUILD_IN_SEARCH);

    reset("trace: a window keeps its last builds, and its first line counts the ones before them");
    debug_on = true;
    (void)car_move(1, 3);
    fake_now += WL3_CPG_FLIGHT_START_MS * 2;
    for (int i = 0; i < 40; ++i) generate_closed_detour(zone, i == 39 ? NULL : pc, 0, true, false, NULL);
    CHECK(!debugs && watch.total == 41);
    (void)car_move(3, 1);
    snprintf(expected, sizeof(expected), "car_path_trace: net=509's window from its command: 41 builds, the last %u follow, %u before them not logged",
             WL3_CPG_WATCH_LINES, 41u - WL3_CPG_WATCH_LINES);
    CHECK(debugs == (int)WL3_CPG_WATCH_LINES + 1 && !strcmp(debug_lines[0], expected));
    snprintf(expected, sizeof(expected), "car_path_trace: build %u of 41, +2000 ms: GenerateClosed for net=511 (shape 0)", 42u - WL3_CPG_WATCH_LINES);
    CHECK(strstr(debug_lines[1], expected) && strstr(debug_lines[WL3_CPG_WATCH_LINES], "build 41 of 41, +2000 ms: GenerateClosed for none (shape 0)") &&
          strstr(debug_lines[WL3_CPG_WATCH_LINES], "after net=509's move"));

    reset("trace: at debug, Game.car selected in a fight opens a window before its first command; without either, no window keeps a build");
    debug_on = true;
    generate_closed_detour(zone, pc, 0, true, false, NULL);
    CHECK(!watch_mob && !watch.total);
    F(void *, input, INPUT_SELECTED) = car;
    F(bool, car, MOB_IN_COMBAT) = false;
    generate_closed_detour(zone, car, 2, true, false, NULL);
    CHECK(!watch_mob && handles_made == 2);
    F(bool, car, MOB_IN_COMBAT) = true;
    generate_closed_detour(zone, car, 2, true, false, NULL);
    CHECK(watch_mob && watch.total == 1 && !watch_commanded);
    scenario = "trace: the selection's window keeps its builds after another PC is selected, and its lines say since the selection";
    F(void *, input, INPUT_SELECTED) = pc;
    generate_closed_detour(zone, pc, 0, true, false, NULL);
    CHECK(watch.total == 2);
    F(void *, zone, ASTAR_LAST_CLOSED) = pc;
    (void)car_move(1, 3);
    CHECK(debugs == 3 && !strcmp(debug_lines[0], "car_path_trace: net=509's window from its selection: 2 builds, the last 2 follow"));
    CHECK(!strcmp(debug_lines[1], "car_path_trace: build 1 of 2, +0 ms: GenerateClosed for net=509 (shape 2) from RVA 0x102BF26 since net=509 was selected, "
                                  "before its first command") &&
          strstr(debug_lines[2], "build 2 of 2, +0 ms: GenerateClosed for net=511 (shape 0)"));
    CHECK(watch_commanded && watch.total == 1 && watch.held[0].when == WL3_CPG_BUILD_IN_SEARCH);
    reset("trace: a selection opens no window while the vehicle's own fight is in an NPC turn, whatever the build's zone's fight is in");
    debug_on = true;
    F(void *, input, INPUT_SELECTED) = car;
    other = obj(K_NONE);
    F(int, other, ZONE_CURRENT_FACTION) = 205;
    F(void *, car, MOB_ZONE) = other;
    generate_closed_detour(zone, pc, 0, true, false, NULL);
    CHECK(!watch_mob && !watch.total);
    F(int, other, ZONE_CURRENT_FACTION) = 1;
    generate_closed_detour(zone, pc, 0, true, false, NULL);
    CHECK(watch_mob && watch.total == 1);
    reset("trace: a destroyed vehicle ends its window, which is then written");
    debug_on = true;
    (void)car_move(1, 3);
    fake_now += WL3_CPG_FLIGHT_START_MS * 2;
    car->destroyed = true;
    generate_closed_detour(zone, pc, 0, true, false, NULL);
    CHECK(!watch_mob && !flight_mob && debugs == 2 && strstr(debug_lines[1], "build 1 of 1"));
    reset("trace: an NPC vehicle's command neither opens a window nor takes over Game.car's");
    debug_on = true;
    other = obj(K_MOB);
    other->net = 600;
    F(int, other, MOB_SQUARE_SHAPE) = 2;
    F(bool, other, MOB_IN_COMBAT) = true;
    F(void *, other, MOB_ZONE) = fight;
    a = at_node(5);
    b = at_node(6);
    (void)pushes_search(zone, other, &a, &b, true, false, 0, 4.5f, true, 0.0f, NULL);
    CHECK(!watch_mob && !flight.on && logs == 1 && strstr(last_log, "net=600's RpcCommandPathCarWithPushes search"));
    (void)car_move(1, 3);
    (void)pushes_search(zone, other, &a, &b, true, false, 0, 4.5f, true, 0.0f, NULL);
    CHECK(watch_net == 509 && watch.total == 2 && !debugs);

    reset("trace: switched off, nothing is recorded or traced, and the build still runs");
    trace_on = false;
    debug_on = true;
    generate_closed_detour(zone, pc, 0, true, false, NULL);
    CHECK(builds == 1 && !built_for(zone) && !debugs && !handles_live);

    reset("trace: a ninth zone takes the oldest record and frees its handle");
    for (int i = 0; i < (int)ZONES + 1; ++i) generate_closed_detour(&pool[40 + i], pc, 0, true, false, NULL);
    CHECK(handles_live == (int)ZONES && !built_for(&pool[40]) && built_for(&pool[40 + ZONES]));
}

static fobj *path_with(int count) {
    fobj *path = obj(K_PATH), *list = obj(K_LIST);
    F(void *, path, PATH_NODES) = list;
    F(int, list, LIST_SIZE) = count;
    return path;
}
static void fallback(void) {
    fobj *path;
    void *action;
    reset("fallback: a path of two nodes or more is rotated to, and the move's AIAction_PathCar comes back");
    path = path_with(2);
    action = rotate_or_skip(ai, path, NULL);
    CHECK(action && action == allocated && rotations == 1 && rotated_ai == ai && rotated_path == path && !logs);
    reset("fallback: fewer than two nodes skip the rotation and the move, with a line");
    for (int count = -1; count < 2; ++count) {
        path = count < 0 ? NULL : path_with(count);
        logs = 0;
        CHECK(rotate_or_skip(ai, path, NULL) == NULL && !rotations && !allocated && logs == 1);
        CHECK(strstr(last_log, "car_path_fallback: net=509: the search found") && strstr(last_log, "the move is skipped instead of throwing"));
    }
    reset("fallback: switched off, the base game's rotation runs whatever the path, and the path isn't read");
    fallback_on = false;
    action = rotate_or_skip(ai, path_with(0), NULL);
    CHECK(action && action == allocated && rotations == 1);
    action = rotate_or_skip(ai, (void *)(uintptr_t)0x10, NULL);
    CHECK(action && rotations == 2 && rotated_path == (void *)(uintptr_t)0x10);
    reset("fallback: an action that can't be allocated skips the move after the rotation, with a line");
    alloc_fails = true;
    CHECK(rotate_or_skip(ai, path_with(3), NULL) == NULL && rotations == 1 && logs == 1 && strstr(last_log, "couldn't be allocated"));
    reset("fallback: the lines have a rate limit");
    for (int i = 0; i < 200; ++i) (void)rotate_or_skip(ai, path_with(0), NULL), used -= 2;
    CHECK(logs > 0 && logs < 200);
}

static bool noted(wl3_cpg_critters_seen *s, uintptr_t npc, int x, int z, wl3_cpg_critter_verdict v) {
    bool news = wl3_cpg_critter_news(s, npc, x, z, v);
    if (news) wl3_cpg_critter_seen(s, npc, x, z, v);
    return news;
}
static void critter_rules(void) {
    wl3_cpg_critter c, base = {true, true, WL3_CPG_SHAPE_ONE, WL3_CPG_STATE_ALIVE, true, WL3_CPG_MOBILITY_CAN, WL3_CPG_MOTION_WANDERS};
    wl3_cpg_spawn s, wanders = {true, WL3_CPG_PART_FOUND, WL3_CPG_PART_NONE, 0, 0};
    wl3_cpg_critters_seen seen;
    char text[CRITTER_LINE];
    scenario = "rules: in Game.car's build with Has.Car set, an alive one-square ambient NPC that can move and wanders or patrols is left open";
    CHECK(wl3_cpg_critter_decide(&base) == WL3_CPG_CRITTER_OPEN);
    c = base;
    c.motion = WL3_CPG_MOTION_PATROLS;
    CHECK(wl3_cpg_critter_decide(&c) == WL3_CPG_CRITTER_OPEN);
    scenario = "rules: a build for another mob, without Has.Car, a wide NPC, one not alive and one without ignoreCombat are closed as the base game closes them";
    c = base;
    c.for_car = false;
    CHECK(wl3_cpg_critter_decide(&c) == WL3_CPG_CRITTER_CLOSED);
    c = base;
    c.has_car = false;
    CHECK(wl3_cpg_critter_decide(&c) == WL3_CPG_CRITTER_CLOSED);
    for (int shape = 1; shape <= 3; ++shape) {
        c = base;
        c.shape = shape;
        CHECK(wl3_cpg_critter_decide(&c) == WL3_CPG_CRITTER_CLOSED);
    }
    for (int state = 1; state <= 3; ++state) {
        c = base;
        c.state = state;
        CHECK(wl3_cpg_critter_decide(&c) == WL3_CPG_CRITTER_CLOSED);
    }
    c = base;
    c.ambient = false;
    CHECK(wl3_cpg_critter_decide(&c) == WL3_CPG_CRITTER_CLOSED);
    scenario = "rules: one that can't move, or whose IsAbleToMove can't be read, is kept closed, whether it wanders or patrols";
    for (int motion = WL3_CPG_MOTION_PATROLS; motion <= WL3_CPG_MOTION_WANDERS; ++motion) {
        c = base;
        c.motion = (wl3_cpg_motion)motion;
        c.mobility = WL3_CPG_MOBILITY_CANNOT;
        CHECK(wl3_cpg_critter_decide(&c) == WL3_CPG_CRITTER_KEPT);
        c.mobility = WL3_CPG_MOBILITY_UNREAD;
        CHECK(wl3_cpg_critter_decide(&c) == WL3_CPG_CRITTER_KEPT);
    }
    c.for_car = false;
    CHECK(wl3_cpg_critter_decide(&c) == WL3_CPG_CRITTER_CLOSED);
    scenario = "rules: one that can move but stands still, or whose patrol or wander can't be read, is kept closed";
    for (int motion = WL3_CPG_MOTION_UNREAD; motion <= WL3_CPG_MOTION_PATROL_ENDS; ++motion) {
        c = base;
        c.motion = (wl3_cpg_motion)motion;
        CHECK(wl3_cpg_critter_decide(&c) == WL3_CPG_CRITTER_KEPT);
        c.has_car = false;
        CHECK(wl3_cpg_critter_decide(&c) == WL3_CPG_CRITTER_CLOSED);
    }

    scenario = "rules: as Init would set it on the host, an NPC wanders with a SpawnerModifierWander on a live spawner";
    CHECK(wl3_cpg_motion_of(&wanders) == WL3_CPG_MOTION_WANDERS);
    for (int mode = 0; mode <= 2; ++mode) {
        scenario = "rules: it patrols with a SpawnerModifierPatrol of two live points or more on a route that repeats (Loop, PingPong, Random)";
        s = wanders;
        s.wander = WL3_CPG_PART_NONE;
        s.patrol = WL3_CPG_PART_FOUND;
        s.live_points = 2 + mode;
        s.loop_mode = mode;
        CHECK(wl3_cpg_motion_of(&s) == WL3_CPG_MOTION_PATROLS);
        scenario = "rules: with both modifiers it patrols, as AiUpdate tests the patrol first";
        s.wander = WL3_CPG_PART_FOUND;
        CHECK(wl3_cpg_motion_of(&s) == WL3_CPG_MOTION_PATROLS);
    }
    scenario = "rules: a patrol that ends (PathOnce, a mode beyond the enum's, or a single live point) leaves it standing, unless it also wanders";
    s = wanders;
    s.wander = WL3_CPG_PART_NONE;
    s.patrol = WL3_CPG_PART_FOUND;
    s.live_points = 2;
    s.loop_mode = 3;
    CHECK(wl3_cpg_motion_of(&s) == WL3_CPG_MOTION_PATROL_ENDS);
    s.loop_mode = 4;
    CHECK(wl3_cpg_motion_of(&s) == WL3_CPG_MOTION_PATROL_ENDS);
    s.loop_mode = -1;
    CHECK(wl3_cpg_motion_of(&s) == WL3_CPG_MOTION_PATROL_ENDS);
    s.loop_mode = 0;
    s.live_points = 1;
    CHECK(wl3_cpg_motion_of(&s) == WL3_CPG_MOTION_PATROL_ENDS);
    s.wander = WL3_CPG_PART_FOUND;
    CHECK(wl3_cpg_motion_of(&s) == WL3_CPG_MOTION_WANDERS);
    s.live_points = 2;
    s.loop_mode = 3;
    CHECK(wl3_cpg_motion_of(&s) == WL3_CPG_MOTION_WANDERS);
    scenario = "rules: with neither modifier, a patrol without a live point, or no live spawner, it stands still";
    s = wanders;
    s.wander = WL3_CPG_PART_NONE;
    CHECK(wl3_cpg_motion_of(&s) == WL3_CPG_MOTION_STATIONARY);
    s.patrol = WL3_CPG_PART_FOUND;
    CHECK(wl3_cpg_motion_of(&s) == WL3_CPG_MOTION_STATIONARY);
    s = wanders;
    s.patrol = WL3_CPG_PART_FOUND;
    s.live_points = 2;
    s.live_spawner = false;
    CHECK(wl3_cpg_motion_of(&s) == WL3_CPG_MOTION_STATIONARY);
    scenario = "rules: a modifier lookup that failed makes the motion unread, whatever the other one found";
    s = wanders;
    s.wander = WL3_CPG_PART_UNREAD;
    s.patrol = WL3_CPG_PART_FOUND;
    s.live_points = 2;
    CHECK(wl3_cpg_motion_of(&s) == WL3_CPG_MOTION_UNREAD);
    s.patrol = WL3_CPG_PART_NONE;
    CHECK(wl3_cpg_motion_of(&s) == WL3_CPG_MOTION_UNREAD);
    s = wanders;
    s.patrol = WL3_CPG_PART_UNREAD;
    CHECK(wl3_cpg_motion_of(&s) == WL3_CPG_MOTION_UNREAD);

    scenario = "rules: an NPC's line is news once per square and verdict, and the oldest of the remembered NPCs makes room";
    memset(&seen, 0, sizeof(seen));
    CHECK(noted(&seen, 1, -58, 27, WL3_CPG_CRITTER_OPEN) && !noted(&seen, 1, -58, 27, WL3_CPG_CRITTER_OPEN));
    CHECK(noted(&seen, 1, -58, 28, WL3_CPG_CRITTER_OPEN) && noted(&seen, 1, -58, 28, WL3_CPG_CRITTER_KEPT));
    CHECK(!noted(&seen, 1, -58, 28, WL3_CPG_CRITTER_KEPT) && noted(&seen, 2, -58, 28, WL3_CPG_CRITTER_KEPT));
    for (uintptr_t npc = 3; npc < 3 + WL3_CPG_CRITTERS_SEEN - 2; ++npc) CHECK(noted(&seen, npc, 0, 0, WL3_CPG_CRITTER_OPEN));
    CHECK(!noted(&seen, 1, -58, 28, WL3_CPG_CRITTER_KEPT) && noted(&seen, 99, 0, 0, WL3_CPG_CRITTER_OPEN));
    CHECK(noted(&seen, 1, -58, 28, WL3_CPG_CRITTER_KEPT));
    scenario = "rules: asking whether a line is news records nothing; only wl3_cpg_critter_seen does";
    memset(&seen, 0, sizeof(seen));
    CHECK(wl3_cpg_critter_news(&seen, 7, 1, 1, WL3_CPG_CRITTER_OPEN) && wl3_cpg_critter_news(&seen, 7, 1, 1, WL3_CPG_CRITTER_OPEN) && seen.next == 0u);
    wl3_cpg_critter_seen(&seen, 7, 1, 1, WL3_CPG_CRITTER_OPEN);
    CHECK(!wl3_cpg_critter_news(&seen, 7, 1, 1, WL3_CPG_CRITTER_OPEN) && seen.next == 1u);
    wl3_cpg_critter_seen(&seen, 7, 1, 2, WL3_CPG_CRITTER_OPEN);
    CHECK(seen.next == 1u && !wl3_cpg_critter_news(&seen, 7, 1, 2, WL3_CPG_CRITTER_OPEN) && wl3_cpg_critter_news(&seen, 7, 1, 1, WL3_CPG_CRITTER_OPEN));

    scenario = "rules: the lines name the NPC, its square and the condition that left it open or kept it closed";
    (void)wl3_cpg_format_critter(text, sizeof(text), 411, -58, 27, &base, WL3_CPG_CRITTER_OPEN);
    CHECK(!strcmp(text, "net=411, a one-square ambient NPC at [-58,27], wanders (SpawnerModifierWander), isn't closed in Game.car's build, as one-square "
                        "fight mobs aren't; the commanding peer's push moves it off the path and its own AI brings it back"));
    c = base;
    c.motion = WL3_CPG_MOTION_PATROLS;
    (void)wl3_cpg_format_critter(text, sizeof(text), 414, 3, 4, &c, WL3_CPG_CRITTER_OPEN);
    CHECK(strstr(text, "net=414, a one-square ambient NPC at [3,4], patrols (a SpawnerModifierPatrol route that repeats), isn't closed") == text);
    c = base;
    c.mobility = WL3_CPG_MOBILITY_CANNOT;
    (void)wl3_cpg_format_critter(text, sizeof(text), 412, -1, 2, &c, WL3_CPG_CRITTER_KEPT);
    CHECK(!strcmp(text, "net=412, a one-square ambient NPC at [-1,2], stays closed in Game.car's build: can't move (aiWeights.canMove false); the "
                        "run-over would deal it its maximum hit points"));
    c.mobility = WL3_CPG_MOBILITY_UNREAD;
    (void)wl3_cpg_format_critter(text, sizeof(text), 413, 0, 0, &c, WL3_CPG_CRITTER_KEPT);
    CHECK(!strcmp(text, "net=413, a one-square ambient NPC at [0,0], stays closed in Game.car's build: unreadable: its Npc.IsAbleToMove (no "
                        "AIBehaviour_NpcCombat or aiWeights); the run-over would deal it its maximum hit points"));
    c = base;
    c.motion = WL3_CPG_MOTION_STATIONARY;
    (void)wl3_cpg_format_critter(text, sizeof(text), 415, 0, 0, &c, WL3_CPG_CRITTER_KEPT);
    CHECK(!strcmp(text, "net=415, a one-square ambient NPC at [0,0], stays closed in Game.car's build: stationary (no live spawner, or one with "
                        "no SpawnerModifierWander and no SpawnerModifierPatrol with a live point); as in the base game"));
    c.motion = WL3_CPG_MOTION_PATROL_ENDS;
    (void)wl3_cpg_format_critter(text, sizeof(text), 416, 0, 0, &c, WL3_CPG_CRITTER_KEPT);
    CHECK(!strcmp(text, "net=416, a one-square ambient NPC at [0,0], stays closed in Game.car's build: stationary once its patrol ends (one live "
                        "point, or a loopMode that doesn't repeat, such as PathOnce; no SpawnerModifierWander); as in the base game"));
    c.motion = WL3_CPG_MOTION_UNREAD;
    (void)wl3_cpg_format_critter(text, sizeof(text), 417, 0, 0, &c, WL3_CPG_CRITTER_KEPT);
    CHECK(!strcmp(text, "net=417, a one-square ambient NPC at [0,0], stays closed in Game.car's build: unreadable: its spawner's SpawnerModifierWander "
                        "or SpawnerModifierPatrol lookup failed; as in the base game"));
    c.mobility = WL3_CPG_MOBILITY_CANNOT;
    (void)wl3_cpg_format_critter(text, sizeof(text), 418, 0, 0, &c, WL3_CPG_CRITTER_KEPT);
    CHECK(strstr(text, ": can't move (aiWeights.canMove false);") != NULL);
    scenario = "rules: the longest line, at the largest net id and three-digit coordinates, fits note_critter's buffer whole";
    c = base;
    c.motion = WL3_CPG_MOTION_PATROLS;
    CHECK(wl3_cpg_format_critter(text, sizeof(text), UINT32_MAX, -999, -999, &c, WL3_CPG_CRITTER_OPEN) == 256 && strstr(text, "brings it back"));
    scenario = "rules: a short buffer gets the line cut, and a CLOSED verdict's line gives only the NPC and its square";
    CHECK(wl3_cpg_format_critter(text, 8, 411, -58, 27, &base, WL3_CPG_CRITTER_OPEN) == 7 && !strcmp(text, "net=411"));
    (void)wl3_cpg_format_critter(text, sizeof(text), 411, -58, 27, &base, WL3_CPG_CRITTER_CLOSED);
    CHECK(!strcmp(text, "net=411 at [-58,27]"));
}

static void critters(void) {
    fobj *cat, *wide, *still, *no_ai, *other_ai, *no_weights, *downed, *dead, *runner;
    char text[96];
    reset("critters (control): switched off, the Kodiak's build closes an ambient NPC that can move, with the base game's call");
    critters_on = false;
    cat = ambient(411, 3, 0, true);
    npcs_build(zone, car);
    CHECK(closed_for(cat) && dict_has(closed_set, nodes[3]) && !game_reads && !component_calls);
    CHECK(noded.calls == 1 && noded.astar == astar_singleton && !noded.closest_seen && !noded.m_seen);

    reset("critters: the Kodiak's build leaves out a one-square ambient NPC that is alive, can move and wanders, as it leaves out one-square fight mobs");
    cat = ambient(411, 3, 0, true);
    npcs_build(zone, car);
    CHECK(!closed_for(cat) && closed_set->item_count == 0 && component_calls == 2);
    CHECK(noded.calls == 1 && noded.astar == astar_singleton && !noded.closest_seen && !noded.m_seen && !logs);

    reset("critters: wherever a peer's copy of the NPC stands, the Kodiak's set is the same (nothing of it)");
    cat = ambient(411, 3, 0, true);
    for (int at = 0; at < (int)WL3_COUNT(nodes); ++at) {
        memcpy(cat->pos, nodes[at]->pos, sizeof(cat->pos));
        npcs_build(zone, car);
        CHECK(closed_set->item_count == 0);
    }

    reset("critters: an AI derived from AIBehaviour_NpcCombat passes IsAbleToMove's class test, so the NPC is left open");
    cat = ambient(411, 3, 0, true);
    F(fobj *, cat, MOB_COMBAT_AI)->kind = K_NPC_AI_SUB;
    npcs_build(zone, car);
    CHECK(!closed_for(cat));

    reset("critters: in the Kodiak's build a wide ambient NPC, one that can't move, one whose IsAbleToMove can't be read and a downed one stay closed; a "
          "dead one isn't closed, as in the base game");
    wide = ambient(420, 1, 1, true);
    still = ambient(421, 2, 0, false);
    no_ai = ambient(422, 3, 0, true);
    F(void *, no_ai, MOB_COMBAT_AI) = NULL;
    other_ai = ambient(423, 4, 0, true);
    F(fobj *, other_ai, MOB_COMBAT_AI)->kind = K_AI;
    no_weights = ambient(424, 5, 0, true);
    F(void *, F(fobj *, no_weights, MOB_COMBAT_AI), AI_WEIGHTS) = NULL;
    downed = ambient(425, 6, 0, true);
    F(unsigned char, downed, MOB_STATE) = WL3_CPG_STATE_UNCONSCIOUS;
    dead = ambient(426, 7, 0, true);
    F(unsigned char, dead, MOB_STATE) = 2;
    npcs_build(zone, car);
    CHECK(closed_for(wide) && closed_for(still) && closed_for(no_ai) && closed_for(other_ai) && closed_for(no_weights) && closed_for(downed) && !closed_for(dead));
    CHECK(closed_set->item_count == 6 && noded.calls == 6 && !noded.closest_seen && !noded.m_seen);
    scenario = "critters: the wide and the downed NPC's verdicts are settled before their movement or spawner is read; the other four are read";
    CHECK(component_calls == 8 && class_of_calls == 3);

    reset("critters: one whose spawner patrols a route that repeats (Loop, PingPong, Random) is left open, so is one that patrols and wanders, and so "
          "is one whose patrol ends but that wanders");
    {
        fobj *loop = ambient(430, 0, 0, true), *pingpong = ambient(431, 1, 0, true), *random = ambient(432, 2, 0, true), *both = ambient(433, 3, 0, true),
             *once_wanders = ambient(434, 4, 0, true);
        (void)patrolling(loop, 0, 2, 0, false);
        (void)patrolling(pingpong, 1, 3, 0, false);
        (void)patrolling(random, 2, 2, 1, false);
        (void)patrolling(both, 0, 2, 0, true);
        (void)patrolling(once_wanders, 3, 2, 0, true);
        npcs_build(zone, car);
        CHECK(!closed_for(loop) && !closed_for(pingpong) && !closed_for(random) && !closed_for(both) && !closed_for(once_wanders));
        CHECK(closed_set->item_count == 0);
    }

    reset("critters: one that stands still stays closed, as in the base game: no spawner, a destroyed one, a spawner with neither modifier, a "
          "patrol without points, with an empty or NULL patrolPoints, with one live point beside a destroyed one, or on a PathOnce route");
    {
        fobj *orphan = ambient(440, 0, 0, true), *razed = ambient(441, 1, 0, true), *bare = ambient(442, 2, 0, true), *empty = ambient(443, 3, 0, true),
             *no_points = ambient(444, 4, 0, true), *one_live = ambient(445, 5, 0, true), *once = ambient(446, 6, 0, true);
        F(void *, orphan, NPC_SPAWNER) = NULL;
        (void)live(spawner_of(razed), false);
        F(void *, spawner_of(bare), FAKE_WANDER) = NULL;
        (void)patrolling(empty, 0, 0, 0, false);
        F(void *, patrolling(no_points, 0, 2, 0, false), PATROL_POINTS) = NULL;
        (void)patrolling(one_live, 0, 1, 1, false);
        (void)patrolling(once, 3, 3, 0, false);
        npcs_build(zone, car);
        CHECK(closed_for(orphan) && closed_for(razed) && closed_for(bare) && closed_for(empty) && closed_for(no_points) && closed_for(one_live) &&
              closed_for(once));
        CHECK(closed_set->item_count == 7);
        scenario = "critters: no spawner and a destroyed one are looked up no further";
        CHECK(component_calls == 10);
    }

    reset("critters: when the spawner's GetComponent throws, for both lookups or only the patrol's, the NPC stays closed and the build goes on");
    cat = ambient(411, 3, 0, true);
    still = ambient(412, 4, 0, true);
    runner = ambient(413, 5, 0, true);
    F(unsigned, spawner_of(cat), FAKE_THROWS) = 3u;
    F(unsigned, spawner_of(runner), FAKE_THROWS) = 2u;
    npcs_build(zone, car);
    CHECK(closed_for(cat) && closed_for(runner) && !closed_for(still) && closed_set->item_count == 2);

    reset("critters: a build for another mob closes it as the base game does: a PC's, an NPC's (one that paths through mobs too), and one for no mob");
    cat = ambient(411, 3, 0, true);
    runner = obj(K_MOB);
    F(bool, runner, MOB_PATH_THROUGH) = true;
    npcs_build(zone, pc);
    CHECK(closed_for(cat));
    npcs_build(zone, runner);
    CHECK(closed_for(cat));
    npcs_build(zone, NULL);
    CHECK(closed_for(cat) && !noded.closest_seen && !noded.m_seen);
    scenario = "critters: builds for another mob or for none read neither the NPC's movement nor its spawner";
    CHECK(!component_calls && !class_of_calls);

    reset("critters: called for an NPC without ignoreCombat, which the loops pass first, npc_node gives its node as the base game does");
    cat = ambient(411, 3, 0, true);
    F(bool, cat, NPC_IGNORE_COMBAT) = false;
    {
        v3 at = {cat->pos[0], cat->pos[1], cat->pos[2]};
        F(void *, zone, ASTAR_LAST_CLOSED) = car;
        CHECK(npc_node(astar_singleton, &at, zone, cat) == nodes[3] && !component_calls && !class_of_calls);
    }

    reset("critters: with Has.Car unset the Kodiak's build doesn't path through mobs, and the NPC stays closed");
    has_car_value = false;
    cat = ambient(411, 3, 0, true);
    npcs_build(zone, car);
    CHECK(closed_for(cat) && !component_calls && !class_of_calls);

    reset("critters: with Game.instance unreadable or NULL, Has.Car unreadable, or no Game.car, the NPC stays closed");
    cat = ambient(411, 3, 0, true);
    statics_fail = true;
    npcs_build(zone, car);
    CHECK(closed_for(cat));
    statics_fail = false;
    no_game_instance = true;
    npcs_build(zone, car);
    CHECK(closed_for(cat) && game_reads == 1);
    no_game_instance = false;
    has_read_fails = true;
    npcs_build(zone, car);
    CHECK(closed_for(cat));
    has_read_fails = false;
    F(void *, game, GAME_CAR) = NULL;
    npcs_build(zone, car);
    CHECK(closed_for(cat));

    reset("critters: with no Game.car, a build for no mob still closes the NPC");
    cat = ambient(411, 3, 0, true);
    F(void *, game, GAME_CAR) = NULL;
    npcs_build(zone, NULL);
    CHECK(closed_for(cat));

    reset("critters: at debug each NPC left open or kept gets one line per square and verdict; below debug none");
    cat = ambient(411, 3, 0, true);
    still = ambient(421, 2, 0, false);
    downed = ambient(425, 6, 0, true);
    F(unsigned char, downed, MOB_STATE) = WL3_CPG_STATE_UNCONSCIOUS;
    no_ai = ambient(422, 5, 0, true);
    F(void *, no_ai, MOB_COMBAT_AI) = NULL;
    npcs_build(zone, car);
    CHECK(!debugs && !logs);
    debug_on = true;
    npcs_build(zone, car);
    npcs_build(zone, car);
    CHECK(debugs == 3 && !logs);
    CHECK(!strcmp(debug_lines[0], "car_path_critters: net=411, a one-square ambient NPC at [103,20], wanders (SpawnerModifierWander), isn't closed in "
                                  "Game.car's build, as one-square fight mobs aren't; the commanding peer's push moves it off the path and its own AI "
                                  "brings it back"));
    CHECK(!strcmp(debug_lines[1], "car_path_critters: net=421, a one-square ambient NPC at [102,20], stays closed in Game.car's build: can't move "
                                  "(aiWeights.canMove false); the run-over would deal it its maximum hit points"));
    CHECK(!strcmp(debug_lines[2], "car_path_critters: net=422, a one-square ambient NPC at [105,20], stays closed in Game.car's build: unreadable: its "
                                  "Npc.IsAbleToMove (no AIBehaviour_NpcCombat or aiWeights); the run-over would deal it its maximum hit points"));
    memcpy(cat->pos, nodes[4]->pos, sizeof(cat->pos));
    npcs_build(zone, car);
    CHECK(debugs == 4 && strstr(debug_lines[3], "net=411, a one-square ambient NPC at [104,20], wanders"));

    reset("critters: at debug the line says which condition left the NPC open or kept it closed: patrols, wanders, stationary or unreadable");
    debug_on = true;
    {
        fobj *patroller = ambient(430, 0, 0, true), *wanderer = ambient(431, 1, 0, true), *razed = ambient(441, 2, 0, true),
             *bare = ambient(442, 3, 0, true), *once = ambient(446, 4, 0, true), *throws = ambient(447, 5, 0, true);
        (void)patrolling(patroller, 1, 2, 0, false);
        (void)live(spawner_of(razed), false);
        F(void *, spawner_of(bare), FAKE_WANDER) = NULL;
        (void)patrolling(once, 3, 2, 0, false);
        F(unsigned, spawner_of(throws), FAKE_THROWS) = 2u;
        (void)wanderer;
        npcs_build(zone, car);
        CHECK(debugs == 6);
        CHECK(strstr(debug_lines[0], "net=430, a one-square ambient NPC at [100,20], patrols (a SpawnerModifierPatrol route that repeats), isn't closed"));
        CHECK(strstr(debug_lines[1], "net=431, a one-square ambient NPC at [101,20], wanders (SpawnerModifierWander), isn't closed"));
        CHECK(strstr(debug_lines[2], "net=441, a one-square ambient NPC at [102,20], stays closed in Game.car's build: stationary (no live spawner"));
        CHECK(strstr(debug_lines[3], "net=442, a one-square ambient NPC at [103,20], stays closed in Game.car's build: stationary (no live spawner"));
        CHECK(strstr(debug_lines[4], "net=446, a one-square ambient NPC at [104,20], stays closed in Game.car's build: stationary once its patrol ends"));
        CHECK(strstr(debug_lines[5], "net=447, a one-square ambient NPC at [105,20], stays closed in Game.car's build: unreadable: its spawner's"));
    }

    reset("critters: an ambient NPC with no node under it is passed with no line, as the base game passes it, and nothing of the rule is read");
    debug_on = true;
    cat = ambient(411, 3, 0, true);
    still = ambient(421, 2, 0, false);
    cat->pos[0] = still->pos[0] = 999.0f;
    npcs_build(zone, car);
    CHECK(closed_set->item_count == 0 && !debugs && noded.calls == 2);
    CHECK(!component_calls && !game_reads && !class_of_calls);

    reset("critters: with more ambient NPCs than the ring holds, each build repeats their lines until the burst runs out, and a line the "
          "rate limit dropped is written at its square after the next refill");
    debug_on = true;
    fake_now = 500000;
    for (uint32_t i = 0; i < WL3_CPG_CRITTERS_SEEN + 1u; ++i) (void)ambient(600u + i, (int)(i % 8u), 0, true);
    npcs_build(zone, car);
    CHECK(debugs == (int)WL3_CPG_CRITTERS_SEEN + 1);
    npcs_build(zone, car);
    CHECK(debugs == (int)WL3_TURNLOG_BURST && strstr(debug_lines[WL3_CPG_CRITTERS_SEEN + 1], "net=600, a one-square ambient NPC at [100,20]"));
    CHECK(strstr(debug_lines[WL3_TURNLOG_BURST - 1], "net=614,") != NULL);
    fake_now += WL3_TURNLOG_REFILL_MS;
    npcs_build(zone, car);
    (void)snprintf(text, sizeof(text), "car_path_critters: %u lines were dropped by the rate limit", 1u);
    CHECK(debugs == (int)WL3_TURNLOG_BURST + 2 && !strcmp(debug_lines[WL3_TURNLOG_BURST], text) &&
          strstr(debug_lines[WL3_TURNLOG_BURST + 1], "net=615, a one-square ambient NPC at [107,20]"));

    reset("critters: the lines have a rate limit: a burst, then a line per refill that counts the lines dropped (the moves off the square "
          "last written; a move back onto it is no news), and a last line at the session's limit");
    debug_on = true;
    fake_now = 500000;
    cat = ambient(411, 3, 0, true);
    for (unsigned i = 0; i < 2u * WL3_TURNLOG_BURST; ++i) critter_moves(cat, i);
    CHECK(debugs == (int)WL3_TURNLOG_BURST && closed_set->item_count == 0);
    fake_now += WL3_TURNLOG_REFILL_MS;
    critter_moves(cat, 0);
    (void)snprintf(text, sizeof(text), "car_path_critters: %u lines were dropped by the rate limit", WL3_TURNLOG_BURST / 2u);
    CHECK(debugs == (int)WL3_TURNLOG_BURST + 2 && !strcmp(debug_lines[WL3_TURNLOG_BURST], text) &&
          strstr(debug_lines[WL3_TURNLOG_BURST + 1], "net=411, a one-square ambient NPC at"));
    critter_rate.written = WL3_TURNLOG_TOTAL - 1u;
    fake_now += WL3_TURNLOG_REFILL_MS;
    debugs = 0;
    critter_moves(cat, 1);
    CHECK(debugs == 2 && !strcmp(last_debug, "car_path_critters: the lines reach their limit after this one"));
    fake_now += WL3_TURNLOG_REFILL_MS;
    critter_moves(cat, 0);
    CHECK(debugs == 2);
}

static void post(void) {
    reset("post: each feature resolves what it calls, and fails without it");
    search_original = NULL;
    rotate_original = NULL;
    netid_m = NULL;
    path_car_class = NULL;
    CHECK(guard_post() && netid_m == (const MethodInfo *)&netid_method);
    CHECK(trace_post() && search_original == fake_search && strstr(last_log, "car_path_trace ready: each peer logs"));
    CHECK(fallback_post() && rotate_original == fake_rotate && path_car_class == (Il2CppClass *)&path_car_class_token);
    for (unresolved = NO_SEARCH; unresolved < RESOLVE_CASES; ++unresolved) {
        netid_m = NULL;
        bool trace_fails = unresolved == NO_SEARCH || unresolved == NO_NETID;
        bool fallback_fails = unresolved == NO_ROTATE || unresolved == NO_PATH_CAR || unresolved == NO_NETID;
        CHECK(!guard_post() == (unresolved == NO_NETID));
        netid_m = NULL;
        CHECK(!fallback_post() == fallback_fails);
        netid_m = NULL;
        logs = 0;
        CHECK(!trace_post() == trace_fails);
        if (unresolved == NO_PROBE) CHECK(logs == 2 && strstr(last_log, "car_path_trace ready"));
    }
    scenario = "post: without the footprint reads the trace still runs, and says its lines give no node";
    unresolved = NO_PROBE;
    logs = 0;
    last_log[0] = 0;
    CHECK(trace_post() && logs == 2);
    CHECK(car_path_guard.flags == 0 && car_path_fallback.flags == 0 && car_path_trace.flags == 0 && WL3_COUNT(deps) == 1 && !strcmp(deps[0], "ui_api"));
    CHECK(car_path_guard.dependencies == deps && car_path_fallback.dependencies == deps && car_path_trace.dependencies == deps);

    reset("post: car_path_critters resolves GetNodeByPosition, Game.instance, Has.Car, AIBehaviour_NpcCombat, the spawner modifiers, "
          "Component.GetComponent(Type) and the class and type exports, and fails without one");
    for (unresolved = RESOLVE_ALL; unresolved < RESOLVE_CASES; ++unresolved) {
        bool spawn_fails = unresolved == NO_WANDER || unresolved == NO_PATROL || unresolved == NO_COMPONENT || unresolved == NO_TYPE_EXPORT;
        bool fails = unresolved == NO_NODE || unresolved == NO_ABLE_TO_MOVE || unresolved == NO_GAME || unresolved == NO_HAS || unresolved == NO_NPC_COMBAT ||
                     unresolved == NO_EXPORT || unresolved == NO_ASSIGNABLE || unresolved == NO_NETID || spawn_fails;
        node_original = NULL;
        netid_m = NULL;
        component_m = NULL;
        class_type = NULL;
        type_object = NULL;
        logs = 0;
        CHECK(!critters_post() == fails);
        CHECK(fails ? node_original == NULL && strstr(last_log, "car_path_critters post_init FAIL")
                    : node_original == fake_node && class_of == fake_class_of && assignable == fake_assignable && logs == 1 &&
                          strstr(last_log, "car_path_critters ready:"));
        if (spawn_fails) CHECK(strstr(last_log, "whether an ambient NPC patrols or wanders can't be read"));
        if (!fails)
            CHECK(component_m == (const MethodInfo *)&component_method && class_type == fake_class_type && type_object == fake_type_object &&
                  wander_class == (Il2CppClass *)&wander_class_token && patrol_class == (Il2CppClass *)&patrol_class_token);
    }
    reset("post: car_path_critters fails when Npc.IsAbleToMove no longer reads combatAi's aiWeights.canMove");
    CHECK(able_to_move_code[sizeof(able_to_move_code) - 10] == 0xe5);
    able_to_move_code[sizeof(able_to_move_code) - 10] = 0xe6; /* movzx eax, byte [rax+0E6h] */
    node_original = NULL;
    CHECK(!critters_post() && !node_original && strstr(last_log, "Npc.IsAbleToMove isn't at RVA 0x94D580"));
    CHECK(car_path_critters.flags == 0 && car_path_critters.dependencies == deps && car_path_critters.hook_count == 0);
}

static int read_image(FILE *f, uint32_t rva, unsigned char *out, size_t n) {
    unsigned char header[4096];
    uint32_t pe, count, optional, i;
    if (_fseeki64(f, 0, SEEK_SET) || fread(header, 1, sizeof(header), f) != sizeof(header)) return 0;
    pe = *(uint32_t *)(header + 0x3c);
    count = *(uint16_t *)(header + pe + 6);
    optional = *(uint16_t *)(header + pe + 20);
    for (i = 0; i < count; i++) {
        unsigned char *s = header + pe + 24 + optional + 40 * i;
        uint32_t vsize = *(uint32_t *)(s + 8), va = *(uint32_t *)(s + 12), raw = *(uint32_t *)(s + 20);
        if (rva >= va && rva + n <= va + vsize) return !_fseeki64(f, (long long)raw + (rva - va), SEEK_SET) && fread(out, 1, n, f) == n;
    }
    return 0;
}
static uint32_t call_target(const wl3_site *s, size_t offset) {
    int32_t rel;
    memcpy(&rel, s->expected + offset + 1, sizeof(rel));
    return s->rva + (uint32_t)offset + 5u + (uint32_t)rel;
}
/* CommandPathCar's only exit: mov rax,[rdi+30h]; test rax,rax; je (the throw); the saved registers back;
 * mov dword [rax+120h],3; add rsp,90h; five pops; ret. */
static const unsigned char exit_bytes[] = {0x48, 0x8b, 0x47, 0x30, 0x48, 0x85, 0xc0, 0x74, 0x3a, 0x0f, 0x28, 0xb4, 0x24, 0x80, 0x00, 0x00, 0x00, 0x4c, 0x8b,
                                           0xac, 0x24, 0xd0, 0x00, 0x00, 0x00, 0x48, 0x8b, 0xb4, 0x24, 0xc8, 0x00, 0x00, 0x00, 0x48, 0x8b, 0xac, 0x24, 0xc0,
                                           0x00, 0x00, 0x00, 0xc7, 0x80, 0x20, 0x01, 0x00, 0x00, 0x03, 0x00, 0x00, 0x00, 0x48, 0x81, 0xc4, 0x90, 0x00, 0x00,
                                           0x00, 0x41, 0x5f, 0x41, 0x5e, 0x41, 0x5c, 0x5f, 0x5b, 0xc3};
static void sites(const char *path) {
    FILE *f = NULL;
    unsigned char bytes[256];
    int32_t rel;
    const wl3_patch *p;
    const wl3_site *all[] = {&guard_hooks[0].site,      &trace_patches[0].site,    &trace_patches[1].site,    &trace_hooks[0].site,
                             &fallback_patches[0].site, &fallback_patches[1].site, &critter_patches[0].site, &critter_patches[1].site,
                             &critter_patches[2].site,  &critter_patches[3].site};
    scenario = "sites";
    CHECK(car_path_guard.hook_count == 1 && car_path_guard.patch_count == 0 && car_path_trace.patch_count == 2 && car_path_trace.hook_count == 1 &&
          car_path_fallback.patch_count == 2 && car_path_fallback.hook_count == 0 && car_path_critters.patch_count == 4);
    scenario = "sites: each Game.npcs loop's xor r9d,r9d; xor r8d,r8d before GetNodeByPosition become mov r9,rbx; mov r8,r13, and the call goes to npc_node";
    for (size_t i = 0; i < WL3_COUNT(critter_patches); i += 2) {
        const wl3_patch *args = &critter_patches[i], *call = &critter_patches[i + 1];
        CHECK(args->kind == WL3_BYTES && args->offset == 24 && args->length == 6 && !memcmp(args->site.expected + 24, "\x45\x33\xc9\x45\x33\xc0", 6));
        CHECK(!memcmp(args->bytes, "\x4c\x8b\xcb\x4d\x8b\xc5", 6) && args->site.rva + args->site.length == call->site.rva);
        CHECK(call->kind == WL3_CALL && call->length == 5 && call->site.expected[call->offset] == 0xe8 && call_target(&call->site, call->offset) == NODE_BY_POSITION_RVA &&
              call->callee == (void *)npc_node);
        CHECK(!memcmp(call->site.expected, "\x48\x8d\x55\x40\x48\x8b\xcf", 7) && !memcmp(call->site.expected + 12, "\x48\x8b\xf8\x48\x85\xc0\x74", 7));
    }
    CHECK(guard_hooks[0].site.rva == 0x1029C10u && guard_hooks[0].stolen == 5 && guard_hooks[0].detour == (void *)mob_moved_detour);
    for (size_t i = 0; i < WL3_COUNT(trace_patches); ++i) {
        p = &trace_patches[i];
        CHECK(p->kind == WL3_CALL && p->length == 5 && p->site.expected[p->offset] == 0xe8 && call_target(&p->site, p->offset) == SEARCH_RVA);
    }
    CHECK(trace_patches[0].callee == (void *)car_search && trace_patches[1].callee == (void *)pushes_search);
    p = &fallback_patches[0];
    CHECK(p->kind == WL3_CALL && p->site.expected[p->offset] == 0xe8 && call_target(&p->site, p->offset) == ROTATE_RVA && p->callee == (void *)rotate_or_skip);
    CHECK(p->site.rva + p->site.length == fallback_patches[1].site.rva);
    p = &fallback_patches[1];
    CHECK(p->kind == WL3_BYTES && p->offset == 0 && p->length == 12 && p->site.expected[7] == 0xe8 && p->site.expected[12] == 0x33);
    CHECK(!memcmp(p->bytes, "\x48\x85\xc0\x0f\x84", 5) && !memcmp(p->bytes + 9, "\x90\x90\x90", 3));
    memcpy(&rel, p->bytes + 5, sizeof(rel));
    CHECK(p->site.rva + 9u + (uint32_t)rel == 0xEC1D00u);
    CHECK(!memcmp(p->site.expected + 12, "\x33\xd2\x48\x8b\xc8\x48\x8b\xd8", 8)); /* what follows uses rax as the allocation */
    if (!path) {
        printf("SKIP car_path_guard sites against the image: no GameAssembly.dll given\n");
        return;
    }
    if (fopen_s(&f, path, "rb") || !f) {
        printf("FAIL car_path_guard: cannot open %s\n", path);
        ++failures;
        return;
    }
    for (size_t i = 0; i < WL3_COUNT(all); ++i)
        CHECK(all[i]->length <= sizeof(bytes) && !all[i]->mask && read_image(f, all[i]->rva, bytes, all[i]->length) && !memcmp(bytes, all[i]->expected, all[i]->length));
    CHECK(read_image(f, 0xEC1D00u, bytes, sizeof(exit_bytes)) && !memcmp(bytes, exit_bytes, sizeof(exit_bytes)));
    scenario = "sites: a NULL node takes each loop to its next Npc (inc esi), and each loop closes with the Npc in rbx and the zone in r13";
    {
        const uint32_t next_npc[] = {0x10286A3u, 0x1028511u}, close_call[] = {0x1028661u, 0x10284CFu}, closer[] = {0x1021870u, 0x10218E0u};
        for (size_t k = 0; k < 2; ++k) {
            const wl3_site *s = &critter_patches[2 * k + 1].site;
            CHECK(s->rva + 20u + (uint32_t)(int8_t)s->expected[19] == next_npc[k]);
            CHECK(read_image(f, next_npc[k], bytes, 2) && bytes[0] == 0xff && bytes[1] == 0xc6);
            /* mov r8,rbx; mov rdx,rdi; mov rcx,r13; call AddToClosedOccupied(SetSquareSizes) */
            CHECK(read_image(f, close_call[k], bytes, 14) && !memcmp(bytes, "\x4c\x8b\xc3\x48\x8b\xd7\x49\x8b\xcd\xe8", 10));
            memcpy(&rel, bytes + 10, sizeof(rel));
            CHECK(close_call[k] + 14u + (uint32_t)rel == closer[k]);
        }
    }
    scenario = "sites: Npc.IsAbleToMove's body is the one mobility_of reads";
    CHECK(read_image(f, ABLE_TO_MOVE_BODY_RVA, bytes, sizeof(able_to_move_body)) && !memcmp(bytes, able_to_move_body, sizeof(able_to_move_body)));
    scenario = "sites";
    {
        /* A strict install scans the whole image, so each window must occur once. */
        long long size = 0;
        unsigned char *image;
        CHECK(!_fseeki64(f, 0, SEEK_END) && (size = _ftelli64(f)) > 0 && !_fseeki64(f, 0, SEEK_SET));
        image = size > 0 ? malloc((size_t)size) : NULL;
        CHECK(image && fread(image, 1, (size_t)size, f) == (size_t)size);
        for (size_t i = 0; image && i < WL3_COUNT(all); ++i) {
            int found = 0;
            for (long long at = 0; at + (long long)all[i]->length <= size; ++at)
                if (image[at] == all[i]->expected[0] && !memcmp(image + at, all[i]->expected, all[i]->length)) ++found;
            CHECK(found == 1);
        }
        free(image);
    }
    fclose(f);
}

int main(int argc, char **argv) {
    setvbuf(stdout, NULL, _IONBF, 0);
    rules();
    critter_rules();
    guard();
    trace();
    fallback();
    critters();
    post();
    sites(argc > 1 ? argv[1] : NULL);
    if (failures) return 1;
    printf("PASS car_path_guard (%d checks): a vehicle that finishes moving on a closed set stamped for another mob has the stamp cleared, so after a "
           "build for another character mid-move its next search, the command's or the preview's, rebuilds once and finds its path, with or without "
           "the trace, where the base game's finds none on every move after; its own set restamped by a one-square mob's stop also rebuilds once; "
           "its own set, a one-square mob and the switch keep the base game's stamp; "
           "every peer logs the clear, rate-limited; every peer logs each vehicle command's search with its count, the set its result came from "
           "(its own rebuild and the build it discarded, or the set it reused, or none for a search from its goal) with the stamp, the probe's time, and the start and goal footprints "
           "read after it, so a rebuilt set is the one described; the footprints give each square's size and state, the centre's size against the "
           "search's need, and what keeps each square from being open (mobLocations' mob, or that it has none or is unread; the first blocker in "
           "GenerateClosed's order), grouped; the longest line fits at three-digit coordinates, and one too long for the log's ends in ...; GenerateClosed records each zone's build, and at debug "
           "keeps Game.car's last builds in its command's search (for at most a second), its move's flight, and after it in a players' turn of its fight, from its command "
           "or selection to its next command, written with the rest counted when the window ends, with no lookup before the turn's test; "
           "car_path_closure's arguments parse strictly; CommandPathCar rotates "
           "to and allocates for a path of two nodes or more and otherwise skips to its exit with a line; the sites match the image byte for byte, "
           "each window once in it, and the skip lands on the command's only exit; in Game.car's builds (Has.Car set) GenerateClosed's Game.npcs "
           "loops leave out an alive one-square ambient NPC that can move and whose spawner makes it patrol a route that repeats or wander, "
           "wherever a peer's copy stands, and keep closed a wide one, one that can't move or whose IsAbleToMove can't be read, one that stands "
           "still (no live spawner, neither modifier, a patrol that ends) or whose modifiers can't be read, and a downed one, while every other "
           "mob's build, the switched-off feature and a missing Game.car or Has.Car close it as the base game does, with GetNodeByPosition's own "
           "arguments; at debug one line per NPC, square and verdict, naming the condition, rate-limited; the loops' patched bytes put the Npc and the zone where npc_node reads them, a NULL node lands on the "
           "next Npc, and Npc.IsAbleToMove's body is checked at load\n",
           checks);
    return 0;
}
