#pragma once
#include "log_cap.h"
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* CombatAStarZone.InternalSearch rebuilds the closed set only for a mob other than lastClosedGeneratedMob, and
 * HandleMobMoved stamps the mob that moved without rebuilding. A set built for another mob while a wide mob moved
 * closes the wide mob's footprint where it ends, so with its stamp on it the wide mob's next search, from any caller,
 * finds no path (a one-square search doesn't test its own start). The stamp names the set's last build (GenerateClosed,
 * none when built for no mob), the last mob to finish a move since (HandleMobMoved), or none (TransitionCleanup): only
 * those write it. So a wide mob finishing a move on any stamp but its own gets it cleared and its next search
 * rebuilds; that includes its own set restamped by another mob's move during its own, at the cost of one extra
 * rebuild. */
#define WL3_CPG_SHAPE_ONE 0 /* CombatAStarZone.SquareShape.One */
bool wl3_cpg_clears(const void *stamp_before, const void *moved, int shape);
/* AIBehaviour_Base.CommandPath's own test of its search (1 < count). -1: no list. */
bool wl3_cpg_path_usable(int count);

typedef enum { WL3_CPG_REF_NONE, WL3_CPG_REF_NET, WL3_CPG_REF_GONE, WL3_CPG_REF_UNKNOWN } wl3_cpg_ref_kind;
typedef struct {
    wl3_cpg_ref_kind kind;
    uint32_t net;
} wl3_cpg_ref;
size_t wl3_cpg_format_cleared(char *out, size_t cap, uint32_t moved, int shape, const wl3_cpg_ref *stamp_before);

/* Search (0x10306C0) returns before InternalSearch when GetNodeByPosition gives it the same start and goal node, whatever
 * the stamp. Otherwise a rebuild stamps the mob it builds for, so the stamps around a search tell whether it rebuilt. */
typedef enum { WL3_CPG_SET_REUSED, WL3_CPG_SET_REBUILT, WL3_CPG_SET_UNUSED } wl3_cpg_set_use;
wl3_cpg_set_use wl3_cpg_use(bool start_is_goal, const void *stamp_before, const void *stamp_after, const void *mob);

/* ThreeByFive's three-square side turns with the vehicle, so its 5x5 footprint is a superset of it. */
#define WL3_CPG_RADIUS_MAX 2
int wl3_cpg_radius(int shape);
bool wl3_cpg_covers(int center_x, int center_z, int shape, int x, int z);
/* IsRadiusOpenForLargerMob lets a wide search enter a node only when maxSquareSizes there is at least this; ThreeByFive
 * tests the node's neighbours instead, so 0 (no size test). */
int wl3_cpg_size_needed(int shape);

/* A square as the zone's own data has it: closed[node] true is occupied, false blocked. IsNodeOpen also refuses a missing
 * node, and the square GetCurrentSquare(true) gives a PC whose mobState is Unconscious (downed), whatever the closed set
 * says. */
typedef enum { WL3_CPG_CELL_NO_NODE, WL3_CPG_CELL_UNREAD, WL3_CPG_CELL_OPEN, WL3_CPG_CELL_OCCUPIED, WL3_CPG_CELL_BLOCKED } wl3_cpg_cell_state;
typedef enum {
    WL3_CPG_BY_NONE,
    WL3_CPG_BY_MOB,
    WL3_CPG_BY_NO_MOB,
    WL3_CPG_BY_LOCATIONS_UNREAD,
    WL3_CPG_BY_COVER,
    WL3_CPG_BY_GRID_BLOCKER,
    WL3_CPG_BY_DOOR,
    WL3_CPG_BY_TARGETABLE_DOOR,
    WL3_CPG_BY_NO_BLOCKER,
    WL3_CPG_BY_DOWNED_PC,
    WL3_CPG_BY_NO_NODE,
    WL3_CPG_BY_UNREAD
} wl3_cpg_cause_kind;
typedef struct {
    wl3_cpg_cause_kind kind;
    wl3_cpg_ref mob;
    int shape;
} wl3_cpg_cause;

#define WL3_CPG_STATE_ALIVE 0 /* Mob.MobState */
#define WL3_CPG_STATE_UNCONSCIOUS 1
/* GenerateClosed (0x1025930) skips destructible cover in a build for Game.car while Has.Car is set, or for an Npc that
 * paths through mobs and destructibles. */
bool wl3_cpg_path_through(bool has_car, bool is_game_car, bool is_npc, bool npc_flag);
/* GenerateClosed's Game.npcs loops close every Npc that isn't Dead and has ignoreCombat set (an ambient NPC, such as
 * Downtown's Cat) at its transform's node, with no test of the build's mob, while a build for Game.car with Has.Car set
 * skips every one-square zone mob, which the commanding peer's pushes and run-over list (InputManager.Move) handle. In
 * that build an alive one-square ambient NPC that can move and moves on its own (it patrols or wanders) is left open
 * too: MoveNpcsOutOfPCCarPath pushes it off the path and its own AI brings it back. One that can't move stays closed, as
 * the run-over list takes it (!IsAbleToMove) and AIAction_PathCar.DamageTarget_Server deals it damage equal to its
 * maximum hit points, and so does one that stands still, as in the base game, since nothing would walk it back to its
 * spot. Both loops pass an Npc without ignoreCombat before the shell sees it, so ambient is always set there; the rule
 * tests it anyway, to hold without them. */
typedef enum { WL3_CPG_MOBILITY_UNREAD, WL3_CPG_MOBILITY_CAN, WL3_CPG_MOBILITY_CANNOT } wl3_cpg_mobility;
/* AIBehaviour_NpcBase.AiUpdate, only on the host and with no action queued, patrols while its patrol flag is set, or
 * else wanders around Npc.spawnerPosition while its wander flag is set. Init sets the flags on the host only, from the
 * Npc's spawner: wander when it has a SpawnerModifierWander, patrol when it has a SpawnerModifierPatrol with a live
 * patrolPoints entry. Every peer sets the spawner at spawn (SpawnerUtility.OnClientInitializeSpawnedNpc), so reading it
 * gives each the host's flags as Init set them. The patrol ends, and the NPC stands still, when FindNextPatrolPoint
 * finds no next point: at the end of a PathOnce route, or at once on a route of one point. */
typedef enum { WL3_CPG_PART_UNREAD, WL3_CPG_PART_NONE, WL3_CPG_PART_FOUND } wl3_cpg_part;
#define WL3_CPG_LOOP_RANDOM 2 /* SpawnerModifierPatrol.PatrolLoopMode: Loop 0, PingPong 1, Random 2 repeat; PathOnce 3 ends */
typedef struct {
    bool live_spawner;
    wl3_cpg_part wander, patrol;
    int live_points;
    int loop_mode;
} wl3_cpg_spawn;
typedef enum { WL3_CPG_MOTION_UNREAD, WL3_CPG_MOTION_STATIONARY, WL3_CPG_MOTION_PATROL_ENDS, WL3_CPG_MOTION_PATROLS, WL3_CPG_MOTION_WANDERS } wl3_cpg_motion;
wl3_cpg_motion wl3_cpg_motion_of(const wl3_cpg_spawn *s);
typedef struct {
    bool for_car; /* the build's mob (the zone's stamp, which GenerateClosed sets before it closes anything) is Game.car */
    bool has_car;
    int shape, state;
    bool ambient;
    wl3_cpg_mobility mobility;
    wl3_cpg_motion motion;
} wl3_cpg_critter;
typedef enum { WL3_CPG_CRITTER_CLOSED, WL3_CPG_CRITTER_OPEN, WL3_CPG_CRITTER_KEPT } wl3_cpg_critter_verdict;
bool wl3_cpg_critter_in_scope(const wl3_cpg_critter *c);
wl3_cpg_critter_verdict wl3_cpg_critter_decide(const wl3_cpg_critter *c);
#define WL3_CPG_CRITTERS_SEEN 16u
typedef struct {
    uintptr_t npc;
    int x, z;
    wl3_cpg_critter_verdict verdict;
} wl3_cpg_critter_note;
typedef struct {
    wl3_cpg_critter_note held[WL3_CPG_CRITTERS_SEEN];
    unsigned next;
} wl3_cpg_critters_seen;
bool wl3_cpg_critter_news(const wl3_cpg_critters_seen *s, uintptr_t npc, int x, int z, wl3_cpg_critter_verdict v);
void wl3_cpg_critter_seen(wl3_cpg_critters_seen *s, uintptr_t npc, int x, int z, wl3_cpg_critter_verdict v);
size_t wl3_cpg_format_critter(char *out, size_t cap, uint32_t npc, int x, int z, const wl3_cpg_critter *c, wl3_cpg_critter_verdict v);

/* What the probe found at a square: mobLocations' entry, and the level objects that would block it now. */
typedef struct {
    bool located, located_unread;
    wl3_cpg_ref located_mob;
    int located_shape;
    bool cover, grid_blocker, closed_door, targetable_door;
} wl3_cpg_facts;
/* Why a square in this state isn't open. Occupied: the mob mobLocations names there. GenerateClosed, RadiusClose and the
 * closers after a build (MovePcsOutOfCarPath and the others) record each Mob they close at every square they close,
 * except a ThreeByFive mob's eight squares around its centre, which RadiusClose and RadiusCloseSetSquareSizes close
 * unrecorded. So a square with no entry was closed for no mob or is one of those eight. Blocked: the first of
 * GenerateClosed's blockers that covers it, since it adds a square only when the set doesn't hold it yet. */
wl3_cpg_cause wl3_cpg_explain(wl3_cpg_cell_state state, const wl3_cpg_facts *facts, bool path_through);

typedef struct {
    wl3_cpg_cell_state state;
    bool size_known, passable, downed;
    int size; /* maxSquareSizes, which IsRadiusOpenForLargerMob reads at a wide mob's centre */
    wl3_cpg_ref downed_pc;
    wl3_cpg_cause cause;
} wl3_cpg_cell;
/* cell[z offset + radius][x offset + radius]. cut: a list the probe keeps (cover, GridBlockers, downed PCs) was full, so
 * a cause past it isn't named. */
typedef struct {
    bool found, cut;
    int x, z, radius, size_needed;
    wl3_cpg_cell cell[2 * WL3_CPG_RADIUS_MAX + 1][2 * WL3_CPG_RADIUS_MAX + 1];
} wl3_cpg_footprint;
size_t wl3_cpg_format_footprint(char *out, size_t cap, const wl3_cpg_footprint *f);

/* What a vehicle command's search met: the stamp and the last build before it, its result, the build its result came
 * from (InternalSearch rebuilds for a mob other than the stamp's, clearing the whole set), and the start and goal
 * footprints read after it, so a set the search rebuilt is the one described. */
typedef struct {
    uint32_t vehicle;
    bool pushes;
    int shape;
    wl3_cpg_ref stamped, built, built_after;
    uint32_t built_rva, built_after_rva, probe_us;
    wl3_cpg_set_use use;
    int count;
    wl3_cpg_footprint start, goal;
} wl3_cpg_search;
size_t wl3_cpg_format(char *out, size_t cap, const wl3_cpg_search *s);

/* A vehicle move is in flight from the end of a command search that found a path to drive until its mob leaves the
 * acting state (combatActionState 3) after entering it. CommandPathCar sets that state after the search, so a move that
 * hasn't been seen acting stays in flight for WL3_CPG_FLIGHT_START_MS; none stays longer than WL3_CPG_FLIGHT_MAX_MS. */
#define WL3_CPG_FLIGHT_START_MS 1000u
#define WL3_CPG_FLIGHT_MAX_MS 30000u
typedef struct {
    bool on, seen_acting;
    uint64_t start_ms;
} wl3_cpg_flight;
typedef enum { WL3_CPG_FLIGHT_OFF, WL3_CPG_FLIGHT_ON, WL3_CPG_FLIGHT_ENDED } wl3_cpg_flight_verdict;
void wl3_cpg_flight_begin(wl3_cpg_flight *f, uint64_t now_ms);
wl3_cpg_flight_verdict wl3_cpg_flight_step(wl3_cpg_flight *f, bool alive, bool acting, uint64_t now_ms);

/* The builds watched at debug: from Game.car's command search until its next one (or, before its first, since it was
 * selected in a fight), as long as it's in a fight. Outside its command's search and its move's flight only a players'
 * turn's builds count, since NPC ability scoring builds many times a turn. A window keeps its last WL3_CPG_WATCH_LINES builds and counts
 * the rest, since the builds InputManager.Move makes before the next command come at its end. */
#define WL3_CPG_WATCH_LINES 24u
typedef enum {
    WL3_CPG_BUILD_IN_SEARCH,
    WL3_CPG_BUILD_IN_FLIGHT,
    WL3_CPG_BUILD_AFTER_MOVE,
    WL3_CPG_BUILD_AFTER_NO_PATH,
    WL3_CPG_BUILD_SELECTED
} wl3_cpg_build_when;
/* moved: the command's search found a path to drive (two nodes or more). */
bool wl3_cpg_build_watched(bool in_search, bool in_flight, bool commanded, bool moved, bool fighting, bool players_turn, wl3_cpg_build_when *when);
typedef struct {
    wl3_cpg_ref mob;
    int shape;
    uint32_t caller_rva, ms;
    wl3_cpg_build_when when;
    unsigned ordinal;
} wl3_cpg_build;
typedef struct {
    wl3_cpg_build held[WL3_CPG_WATCH_LINES];
    unsigned total;
} wl3_cpg_watch;
void wl3_cpg_watch_open(wl3_cpg_watch *w);
void wl3_cpg_watch_add(wl3_cpg_watch *w, const wl3_cpg_build *b);
unsigned wl3_cpg_watch_held(const wl3_cpg_watch *w);
/* The i-th oldest build held. */
const wl3_cpg_build *wl3_cpg_watch_at(const wl3_cpg_watch *w, unsigned i);
size_t wl3_cpg_format_window(char *out, size_t cap, uint32_t vehicle, bool commanded, unsigned total, unsigned held);
size_t wl3_cpg_format_build(char *out, size_t cap, const wl3_cpg_build *b, unsigned total, uint32_t vehicle);

typedef enum { WL3_CPG_CLOSURE_INVALID, WL3_CPG_CLOSURE_SHOW, WL3_CPG_CLOSURE_SHOW_GOAL, WL3_CPG_CLOSURE_CLEAR } wl3_cpg_closure_form;
wl3_cpg_closure_form wl3_cpg_parse_closure(int argc, const char *const *argv, float goal[3]);
const char *wl3_cpg_ref_text(const wl3_cpg_ref *r, char *buf, size_t cap);
size_t wl3_cpg_format_closure(char *out, size_t cap, uint32_t vehicle, int shape, const wl3_cpg_ref *stamp, const wl3_cpg_ref *built, uint32_t built_rva,
                              const wl3_cpg_footprint *start, const wl3_cpg_footprint *goal);
