/* A model of the base game's combat turn loop, CombatZone.<RunCombat_Server>d__146.MoveNext, one MoveNext per step,
 * over the zone fields it reads and writes: isPlayerNPCTurn (0x78), currentFaction (0xB4) and playerRequestedEndTurn
 * (0xD0).
 * - State 5 waits while IsLocalPlayersTurn (the server's own faction holds the turn) and no end is requested, state 6
 *   while IsRemotePlayersTurn and no end is requested. Leaving either clears the request; a player turn whose faction
 *   has no allied NPCs (HasNpcOfFaction) then goes to the pending switch, anything else to the NPC phase.
 * - The NPC phase acts for the faction's phase length with isPlayerNPCTurn set, then goes to the pending switch.
 * - The pending switch (state 0x10) makes the loop's switch call, then looks at the new turn in the same MoveNext.
 * The including test models SwitchToNextGroup_Server and reports each turn it starts with turn_loop_started. */
#pragma once
#include <assert.h>
#include <stdbool.h>
#include <stddef.h>

#define TURN_LOOP_ALLY_PHASE 0x78u
#define TURN_LOOP_CURRENT 0xB4u
#define TURN_LOOP_REQUESTED 0xD0u
#define TURN_LOOP_FIELD(t,z,o) (*(t *)((unsigned char *)(z)+(o)))
enum { TURN_LOOP_MAX_TURNS=32 };
typedef enum { LOOP_WAIT_LOCAL, LOOP_WAIT_REMOTE, LOOP_NPC_PHASE, LOOP_SWITCH_PENDING } loop_state;
typedef struct { int faction; bool waited; int phase_frames; } loop_turn;
typedef struct turn_loop turn_loop;
struct turn_loop {
    unsigned char *zone;
    int host;
    bool players_end_turns;
    int (*phase_length)(const turn_loop *loop,int faction);
    void (*switch_call)(void *zone,const MethodInfo *m);
    loop_state state;int phase_left,phase_owner;
    loop_turn turn[TURN_LOOP_MAX_TURNS];size_t turns;
};
static bool turn_loop_player(int f){return f==0 || f==1 || f==232;}
static int turn_loop_faction(const turn_loop *l){return TURN_LOOP_FIELD(int,l->zone,TURN_LOOP_CURRENT);}
static loop_turn *turn_loop_now(turn_loop *l){assert(l->turns);return l->turn+l->turns-1;}
static void turn_loop_started(turn_loop *l,int faction) {
    assert(l->turns<TURN_LOOP_MAX_TURNS);
    l->turn[l->turns++]=(loop_turn){faction,false,0};
}
static void turn_loop_begin_in_wait(turn_loop *l) {
    int f=turn_loop_faction(l);
    l->turns=0;turn_loop_started(l,f);
    l->state=f==l->host?LOOP_WAIT_LOCAL:LOOP_WAIT_REMOTE;
}
static void turn_loop_phase_step(turn_loop *l) {
    assert(turn_loop_faction(l)==l->phase_owner); /* nothing in the modelled runs switches during a phase */
    ++turn_loop_now(l)->phase_frames;
    if(--l->phase_left==0){TURN_LOOP_FIELD(bool,l->zone,TURN_LOOP_ALLY_PHASE)=false;l->state=LOOP_SWITCH_PENDING;}
}
static void turn_loop_start_phase(turn_loop *l) {
    l->state=LOOP_NPC_PHASE;l->phase_owner=turn_loop_faction(l);l->phase_left=l->phase_length(l,l->phase_owner);
    TURN_LOOP_FIELD(bool,l->zone,TURN_LOOP_ALLY_PHASE)=true;turn_loop_phase_step(l);
}
static void turn_loop_wait(turn_loop *l) {
    int f=turn_loop_faction(l);
    bool waiting=l->state==LOOP_WAIT_LOCAL?f==l->host:turn_loop_player(f) && f!=l->host;
    if(waiting && !TURN_LOOP_FIELD(bool,l->zone,TURN_LOOP_REQUESTED)) {
        loop_turn *t=turn_loop_now(l);
        if(!l->players_end_turns || !t->waited){t->waited=true;return;}
        TURN_LOOP_FIELD(bool,l->zone,TURN_LOOP_REQUESTED)=true;
    }
    TURN_LOOP_FIELD(bool,l->zone,TURN_LOOP_REQUESTED)=false;
    if(turn_loop_player(f) && !l->phase_length(l,f)){l->state=LOOP_SWITCH_PENDING;return;}
    turn_loop_start_phase(l);
}
static void turn_loop_look(turn_loop *l) {
    int f=turn_loop_faction(l);
    if(f==l->host){l->state=LOOP_WAIT_LOCAL;turn_loop_wait(l);}
    else if(turn_loop_player(f)){l->state=LOOP_WAIT_REMOTE;turn_loop_wait(l);}
    else turn_loop_start_phase(l);
}
static void turn_loop_step(turn_loop *l) {
    switch(l->state) {
    case LOOP_WAIT_LOCAL:case LOOP_WAIT_REMOTE:turn_loop_wait(l);return;
    case LOOP_NPC_PHASE:turn_loop_phase_step(l);return;
    case LOOP_SWITCH_PENDING:l->switch_call(l->zone,NULL);turn_loop_look(l);return;
    }
}
