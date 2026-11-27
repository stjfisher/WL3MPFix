#pragma once
#include <stdint.h>

typedef struct {
    uint32_t guard_turns;
    uint32_t joiners;
    uint32_t server_starts;
    uint32_t late_starts;
    uint32_t ends;
    uint32_t deaths;
    uint32_t removals;
    uint32_t turn_starts;
    uint32_t dead_listed;
    uint32_t removal_skips;
} wl3_cel_counters;

typedef enum { WL3_CEL_GUARD_NONE, WL3_CEL_GUARD_SKIPPED, WL3_CEL_GUARD_BYPASSED } wl3_cel_guard;
/* To be called for every client Npc.StartCombatTurn_Client and every Mob.StartCombatTurn_Server: the counters and
 * the turns since a start count each one. */
void wl3_cel_client_turn(void *npc,int round,wl3_cel_guard guard);
void wl3_cel_server_turn_start(void *mob,int round);
/* To be called once CombatZone.RpcSelectNextGroup has run on this peer: a faction's turn start, the host's own client
 * included. */
void wl3_cel_turn_started(void *zone);
int wl3_cel_active(void);
int wl3_cel_death_active(void);
void wl3_cel_read(wl3_cel_counters *out);
/* arm: 1 or 0 sets the skip of the next removal of a dead, listed NPC, -1 reads it; -1 outside a LOCAL TEST with
 * DebugHooks. */
int wl3_cel_debug_skip_removal(int arm);
