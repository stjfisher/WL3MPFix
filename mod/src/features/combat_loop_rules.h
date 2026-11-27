#pragma once
#include <limits.h>
#include <stdbool.h>
#include <stddef.h>

/* CombatZone.<RunCombat_Server>d__146.MoveNext's resumes in the NPCs' walk (states 7-15) after the fight's end. */
typedef enum { WL3_LOOP_WAITS_NONE, WL3_LOOP_WAITS_RANK_NPC, WL3_LOOP_WAITS_CURRENT_NPC, WL3_LOOP_WAITS_COUNT } wl3_loop_waits;
typedef enum {
    WL3_LOOP_NEXT_UNKNOWN,
    WL3_LOOP_KEEPS_WAITING,
    WL3_LOOP_GOES_ON,                 /* to the rank's next NPC, whose turn starts if it stands */
    WL3_LOOP_GOES_ON_UNLESS_AI_HOLDS, /* unless the NPC's AI holds actions without a move action, then it waits */
    WL3_LOOP_NO_START_IN_RANK,
    WL3_LOOP_NEXT_COUNT
} wl3_loop_next;
typedef struct { bool present,ignores_concurrent,down; int action_state; } wl3_walk_npc;
bool wl3_combat_turn_loop_ends(int state,bool in_combat,bool merging);
bool wl3_combat_turn_loop_absorbed(int state,bool in_combat,bool merging);
wl3_loop_waits wl3_combat_turn_loop_waits(int state);
/* A negative action state, or action points of INT_MIN, mean not read. */
wl3_loop_next wl3_combat_turn_loop_next(int state,int action_state,bool down,int action_points);
/* walked: the sequential branch's currentNpc (state 15), or the rank's NPCs (up to the first pass's index waited at
 * 8-11, all of them at 7 and 12-14); waited is the first pass's index, used at state 7. True while an NPC that is owed
 * a turn end still stands short of Finished; otherwise owed[j] says whether walked[j] gets the turn end the base walk
 * gives it. */
bool wl3_combat_turn_loop_holds(int state,const wl3_walk_npc *walked,size_t count,size_t waited,bool *owed);
