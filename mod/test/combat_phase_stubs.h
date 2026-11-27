/* combat_phase's queries for the tests of the features that ask them (combat_turnflow, combat_deathturn): no phase
 * runs unless a test sets phase_stub.runs (the leader-death call) or phase_stub.handles (the turnflow seams answer with
 * phase_stub.remote and phase_stub.mob, take every end request and the turn loop, and answer the acting query with phase_stub.acting). */
#pragma once
#include "../src/features/combat_phase_api.h"

static struct {
    bool runs, handles;
    int leader_deaths, turn_loops, remote, acting, ends, end_faction;
    void *zone, *mob;
    const char *end_source;
    wl3_combat_phase_end_fn end;
} phase_stub;
bool wl3_combat_phase_runs(void *zone) {
    (void)zone;
    return phase_stub.runs;
}
int wl3_combat_phase_remote(void *zone, void *ret) {
    (void)zone;
    (void)ret;
    return phase_stub.handles ? phase_stub.remote : -1;
}
bool wl3_combat_phase_current_mob(void *zone, void *ret, void **mob) {
    (void)zone;
    (void)ret;
    *mob = phase_stub.handles ? phase_stub.mob : NULL;
    return phase_stub.handles;
}
int wl3_combat_phase_acting(void *zone, int faction) {
    (void)zone;
    (void)faction;
    return phase_stub.handles ? phase_stub.acting : -1;
}
static bool phase_stub_end(void *zone, int faction, const char *source, wl3_combat_phase_end_fn end) {
    if (!phase_stub.handles) return false;
    ++phase_stub.ends;
    phase_stub.zone = zone;
    phase_stub.end_faction = faction;
    phase_stub.end_source = source;
    phase_stub.end = end;
    return true;
}
bool wl3_combat_phase_end_command(void *zone, int faction, const char *source, wl3_combat_phase_end_fn end, const MethodInfo *m) {
    (void)m;
    return phase_stub_end(zone, faction, source, end);
}
bool wl3_combat_phase_downed(void *zone, int faction, wl3_combat_phase_end_fn end, const MethodInfo *m) {
    (void)m;
    return phase_stub_end(zone, faction, "downed", end);
}
bool wl3_combat_phase_turn_loop(void *coroutine) {
    (void)coroutine;
    ++phase_stub.turn_loops;
    return phase_stub.handles;
}
bool wl3_combat_phase_leader_death(void *zone) {
    phase_stub.zone = zone;
    ++phase_stub.leader_deaths;
    return phase_stub.runs;
}
