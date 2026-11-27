#pragma once
#include "../core/il2cpp.h"
#include "combat_phase_logic.h"
#include <stdbool.h>

/* The shared player phase's queries (combat_phase.c). With no phase running in the fight on this peer every query
 * answers "not handled", so the caller runs its own code. */
typedef void (*wl3_combat_phase_end_fn)(void *zone, int faction, const MethodInfo *method);

bool wl3_combat_phase_runs(void *zone);
bool wl3_combat_phase_runs_anywhere(void);
/* The phase running in zone on this peer, or NULL, with the fight's network id in *net_id (0 with none). */
const wl3_phase *wl3_combat_phase_view(void *zone, uint32_t *net_id);
/* The fight whose phase runs on this peer under that network id, or NULL. */
void *wl3_combat_phase_zone(uint32_t net_id);
/* CombatZone.IsRemotePlayersTurn for the caller that returns to ret: 0 or 1, or -1 for its own answer. */
int wl3_combat_phase_remote(void *zone, void *ret);
/* CombatZone.GetCurrentMob for the caller that returns to ret: true with *mob the local player's selected character or
 * NULL (nobody), false for its own answer. */
bool wl3_combat_phase_current_mob(void *zone, void *ret, void **mob);
/* Whether faction is acting in the fight's phase on this peer: 0 or 1, or -1 when no phase runs there. */
int wl3_combat_phase_acting(void *zone, int faction);
/* Whether it is the local player's turn in zone, 0 or 1: acting in its phase on this peer, or with no phase there
 * CombatZone.IsLocalPlayersTurn's base answer; -1 when that call failed (no zone, no method, an exception). */
int wl3_combat_phase_local_turn(void *zone);
/* Host. An End Turn command (source "host-cmd" or "guest-cmd") and RemoveMobFromCombat_Server's request: true when
 * the phase took it (ran end, with the member as currentFaction, or withheld it). */
bool wl3_combat_phase_end_command(void *zone, int faction, const char *source, wl3_combat_phase_end_fn end, const MethodInfo *m);
bool wl3_combat_phase_downed(void *zone, int faction, wl3_combat_phase_end_fn end, const MethodInfo *m);
/* Host, at every entry of the turn loop (<RunCombat_Server>d__146.MoveNext): true when a phase runs in its fight, whose
 * rules then replace the three-player absent-guest rule. */
bool wl3_combat_phase_turn_loop(void *coroutine);
/* Host, OnMobDied's turn switch in a phase: the leader has ended (true), instead of the turn loop's flag. */
bool wl3_combat_phase_leader_death(void *zone);
/* Every peer: CombatZone.RpcSelectNextGroup(leader, first) has run here. */
void wl3_combat_phase_rpc_ran(void *zone, int leader);
/* Every peer: observer runs when a phase starts in zone on this peer (wl3_phase_starts), before the HUD applies it, so a
 * member's part start (its selection of its first character) comes after it. */
typedef void (*wl3_combat_phase_start_fn)(void *zone, const wl3_phase *view);
void wl3_combat_phase_set_start_observer(wl3_combat_phase_start_fn observer);
/* Every peer: observer runs once for each turn start the base game makes in zone, where it writes the new turn's
 * currentFaction: on the host as SwitchToNextGroup_Server starts the turn (not at its local client's
 * RpcSelectNextGroup, which can run a frame later), on a guest when RpcSelectNextGroup runs. That is once per switch
 * while combat_turnstart is on; with it off, the base game's second start of a turn after a skipped faction counts as a
 * second switch. */
typedef void (*wl3_combat_phase_switch_fn)(void *zone);
void wl3_combat_phase_set_switch_observer(wl3_combat_phase_switch_fn observer);
/* idle: no command waits, runs or holds in the fight, so its phase may end; tick: at each turn loop entry of a fight,
 * with its running phase or NULL; forget: the fight is cleaned up; defer_end: a member's End Turn command waits for
 * its commands (true), and the queue's tick calls wl3_combat_phase_end_deferred once they've run. */
typedef struct {
    bool (*idle)(void *zone);
    void (*tick)(void *zone, const wl3_phase *phase, uint32_t net_id);
    void (*forget)(void *zone);
    bool (*defer_end)(void *zone, int faction);
} wl3_phase_queue_ops;
void wl3_combat_phase_set_queue(const wl3_phase_queue_ops *ops);
/* Host: the end defer_end held for that member now runs as it would have, with its cause (run; once, and nothing if the
 * phase has moved on), or is dropped (the member ended otherwise). */
void wl3_combat_phase_end_deferred(void *zone, int faction, bool run);
/* Commands still waiting or running in the fight hold the phase's end. */
bool wl3_combat_phase_queue_idle(void *zone);
