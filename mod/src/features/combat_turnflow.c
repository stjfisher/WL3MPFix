/* combat_turnflow: the base game's combat turn-flow sites, owned once for every player count. MaxPlayers 2 and 3 and
 * single player (flags 0), every peer, no wire change.
 *
 * Sites: the entries of CombatZone.IsRemotePlayersTurn, IsLocalPlayerInCombat, GetCurrentMob, EndPlayersTurn_Server
 * and the turn loop (<RunCombat_Server>d__146.MoveNext); gates in AddMobToExistingCombat_Server, RpcSelectNextGroup,
 * OnMobDied and SwitchToNextGroup_Server (WIPE, the turn owner's standing); and the three callers of
 * EndPlayersTurn_Server: the End Turn commands' tail jumps in LocalPlayerPartyInput.CmdEndCombatTurn (the host's own)
 * and InvokeCmdCmdEndCombatTurn (a guest's, CmdEndCombatTurn inlined), and RemoveMobFromCombat_Server's call (the
 * faction's last PC left the fight).
 * Each site asks the shared player phase first (combat_phase_api.h, a direct query: it answers "not handled" when no
 * phase runs in the fight), then combat_turns' three-player rules, then runs the base game's code. WIPE is the
 * exception: it judges the turn owner from its characters in this fight in every player count.
 * Two fixes for a fight that ends in the NPCs' turn, in every player count. The turn loop stops at its first resume in
 * the NPCs' turn after the end (wl3_combat_turn_loop_ends), so no NPC's turn starts after that resume, and the NPCs it
 * reached keep the turn ends the base walk gives them (wl3_combat_turn_loop_holds). And an End Turn command whose
 * requester has no combatZone, which the base game's command code raises on, goes on to the command's tail jump, where
 * it is dropped with a line.
 * The End Turn filter and every request's call run whether combat_turnlog is active or not: a behaviour fix must not be
 * gated on a diagnostic feature (t60-D6).
 * A byte, offset or layout mismatch turns this feature off, and with it combat_allyturn in every player count; in 3P
 * combat_turns too, which falls back to two players. */
#include "../core/early.h"
#include "../core/il2cpp.h"
#include "../game/players.h"
#include "ui_api.h"
#include "combat_gate.h"
#include "combat_loop_rules.h"
#include "combat_phase_api.h"
#include "combat_turnflow_api.h"
#include "combat_turnlog_api.h"
#include "combat_turns_api.h"
#include <intrin.h>
#pragma intrinsic(_ReturnAddress)
#define F(t,p,o) (*(t *)((unsigned char *)(p)+(o)))
#define ZONE_PCS 0x60u
#define ZONE_CAR 0x68u
#define ZONE_DOWNED 0x88u
#define ZONE_INCAPACITATED 0x90u
#define ZONE_CURRENT 0xB4u
#define ZONE_REQUESTED 0xD0u
#define ZONE_ROUND 0xD4u
#define ZONE_ALLY_SWARM 0x110u
#define MOB_ZONE 0x88u
#define MOB_STATE 0x10Cu
#define MOB_FACTION 0x164u
#define GAME_PCS 0x78u
#define GAME_CAR 0x90u
#define ZONE_IN_COMBAT 0x4Au
#define ZONE_NPC_TURN 0x78u
#define ZONE_MERGING 0xF0u
#define LOOP_STATE 0x10u
#define LOOP_ZONE 0x20u
#define LOOP_RANK_NPC 0x50u
#define ZONE_CURRENT_NPC 0xC0u
#define MOB_ACTION_STATE 0x120u
#define MOB_ACTION_POINTS 0x110u
#define ZONE_NPC_RANKS 0xC8u
#define NPC_IGNORES_CONCURRENT 0x5C2u
#define LOOP_RANK 0x38u
#define LOOP_INDEX 0x48u
#define END_TURN_RVA 0x81CCE0u
#define RANK_READ 64u
#define LOOP_GROUP_END 0x10
#define END_PLAYERS_TURN_RVA 0x10B3B90u
#define FIGHT_END_LINES 50u
#define LATCHED_LOOPS 16u

typedef void (*end_request_fn)(void *,int,const MethodInfo *);
extern bool wl3_combat_vehicle_keeps_turn(int turn,bool car_standing_here);
extern void wl3_combat_turn_owner(const unsigned char *states,size_t n,bool car_keeps_turn,bool player_present,bool *alive,bool *dead);
extern bool wl3_combat_roster_decides_presence(bool three_player_rules,bool guest_faction);
static wl3_feature combat_turnflow;
static const char *(*end_command_filter)(void *zone,int faction);
static bool (*remote_original)(void *,const MethodInfo *);
static bool (*local_original)(void *,const MethodInfo *);
static bool (*run_original)(void *,const MethodInfo *);
static end_request_fn end_original;
static void *(*current_original)(void *,const MethodInfo *);
static end_request_fn host_cmd_original,guest_cmd_original;
void wl3_combat_turnflow_set_end_command_filter(const char *(*refusal)(void *zone,int faction)) {end_command_filter=refusal;}
static bool three_player(void) {return wl3_combat_turns_in_force()!=0;}
static int list_length(void *list) {
    void *a;
    int n;
    if(!list)return 0;
    a=F(void *,list,0x10);n=F(int,list,0x18);
    if(!a || n<0 || (size_t)n>F(size_t,a,0x18))return 0;
    return n;
}
static void *list_object(void *list,int i) {
    return F(void *,F(void *,list,0x10),0x20+(size_t)i*8);
}
static bool in_turn_order(void *self,int f) {
    void *l=F(void *,self,0x98);int n=list_length(l);
    for(int i=0;i<n;++i)if(F(int,F(void *,l,0x10),0x20+(size_t)i*4)==f)return true;
    return false;
}
static bool remote_detour(void *self,const MethodInfo *m) {
    int f,phase=wl3_combat_phase_remote(self,_ReturnAddress());
    if(phase>=0)return phase!=0;
    if(!three_player())return remote_original(self,m);
    f=F(int,self,0xb4);
    return wl3_is_player_faction(f) && f!=wl3_local_faction();
}
static bool local_detour(void *self,const MethodInfo *m) {
    if(!three_player())return local_original(self,m);
    return in_turn_order(self,wl3_local_faction());
}
static void end_detour(void *self,int faction,const MethodInfo *m) {
    if(three_player() &&
       (!wl3_is_player_faction(faction) || faction!=F(int,self,0xb4)))return;
    end_original(self,faction,m);
}
/* RunCombat_Server clears playerRequestedEndTurn when it consumes it and yields again before the turn switches, so the
 * flag is set more than once per ended turn; the line is keyed by zone, faction and round instead. */
static struct { void *zone; int faction,round; } logged_end;
static unsigned loop_stops,loop_ends,turn_ends,turn_end_failures,loop_would_stop,absorbed_resumes,dropped_commands;
static volatile LONG debug_bypass;
static const MethodInfo *end_turn_m;
/* post_init lowers these: a field or method of the stop that doesn't resolve leaves the loop to the base game's walk,
 * and one read only for the lines prints -1, rather than turning this feature off (t60-D6). */
enum { READ_RANKS=1,READ_CURRENT_NPC=2,READ_ACTION_STATE=4,READ_IGNORES=8,READ_LOOP_RANK=16,READ_LOOP_INDEX=32,
       STOP_READS=63,READ_RANK_NPC=64,READ_ACTION_POINTS=128,ALL_READS=255 };
static unsigned fields_read=ALL_READS;
static bool stop_ready=true;
/* A loop that is held, bypassed or absorbed resumes about once a frame, so its line is written and counted once. A
 * coroutine's first step (state 0) forgets its address, and a new loop at a reused address counts again. */
static void *latched_loops[LATCHED_LOOPS];
static unsigned latch_next;
static bool first_report(void *coroutine) {
    for(unsigned i=0;i<LATCHED_LOOPS;++i)if(latched_loops[i]==coroutine)return false;
    latched_loops[latch_next++%LATCHED_LOOPS]=coroutine;
    return true;
}
static void forget_loop(void *coroutine) {
    for(unsigned i=0;i<LATCHED_LOOPS;++i)if(latched_loops[i]==coroutine)latched_loops[i]=NULL;
}
static const char *const waits_text[]={[WL3_LOOP_WAITS_NONE]="no NPC",[WL3_LOOP_WAITS_RANK_NPC]="rankNpc",
    [WL3_LOOP_WAITS_CURRENT_NPC]="currentNpc"};
static const char *const next_text[]={[WL3_LOOP_NEXT_UNKNOWN]="unknown",[WL3_LOOP_KEEPS_WAITING]="keeps waiting",
    [WL3_LOOP_GOES_ON]="goes on to the next NPC's turn start",
    [WL3_LOOP_GOES_ON_UNLESS_AI_HOLDS]="goes on to the next NPC's turn start unless the AI holds actions without a move",
    [WL3_LOOP_NO_START_IN_RANK]="no start before the rank ends"};
_Static_assert(WL3_COUNT(waits_text)==WL3_LOOP_WAITS_COUNT,"a text for each wl3_loop_waits");
_Static_assert(WL3_COUNT(next_text)==WL3_LOOP_NEXT_COUNT,"a text for each wl3_loop_next");
typedef struct { void *npc; const char *who; int action_state; const char *next; } loop_wait;
static loop_wait read_wait(void *coroutine,void *z,int state) {
    wl3_loop_waits waits=wl3_combat_turn_loop_waits(state);
    loop_wait r={NULL,waits_text[waits],-1,NULL};
    if(waits==WL3_LOOP_WAITS_RANK_NPC && (fields_read&READ_RANK_NPC))r.npc=F(void *,coroutine,LOOP_RANK_NPC);
    else if(waits==WL3_LOOP_WAITS_CURRENT_NPC && (fields_read&READ_CURRENT_NPC))r.npc=F(void *,z,ZONE_CURRENT_NPC);
    if(r.npc && (fields_read&READ_ACTION_STATE))r.action_state=F(int,r.npc,MOB_ACTION_STATE);
    r.next=next_text[wl3_combat_turn_loop_next(state,r.action_state,r.npc && F(unsigned char,r.npc,MOB_STATE)!=0,
                                          r.npc && (fields_read&READ_ACTION_POINTS)?F(int,r.npc,MOB_ACTION_POINTS):INT_MIN)];
    return r;
}
static const char *zone_of(void *npc,void *z) {
    void *at=npc?F(void *,npc,MOB_ZONE):NULL;
    return !at?"none":at==z?"this one":F(bool,at,ZONE_IN_COMBAT)?"a fight in combat":"a fight out of combat";
}
static void absorbed_line(void *coroutine,void *z,int state) {
    loop_wait wait;
    if(!first_report(coroutine) || ++absorbed_resumes>FIGHT_END_LINES)return;
    wait=read_wait(coroutine,z,state);
    wl3_log("combat_turnflow: the turn loop of zone=%p, which a merge absorbed, resumes in the NPCs' turn out of combat "
            "(state %d, round %d, waits on %s, action state %d, base game: %s; that NPC's zone: %s, %p); left to the "
            "base game; %u so far",z,state,F(int,z,ZONE_ROUND),wait.who,wait.action_state,wait.next,zone_of(wait.npc,z),
            wait.npc?F(void *,wait.npc,MOB_ZONE):NULL,absorbed_resumes);
}
static void would_stop_line(void *coroutine,void *z,int state) {
    loop_wait wait;
    if(!first_report(coroutine) || ++loop_would_stop>FIGHT_END_LINES)return;
    wait=read_wait(coroutine,z,state);
    wl3_log("combat_turnflow LOCAL TEST bypass: the turn loop of zone=%p would have stopped in the NPCs' turn (state %d, "
            "round %d, waits on %s, action state %d, base game: %s); left to the base game; %u so far",
            z,state,F(int,z,ZONE_ROUND),wait.who,wait.action_state,wait.next,loop_would_stop);
}
static void stop_line(void *coroutine,void *z,int state) {
    loop_wait wait;
    if(++loop_stops>FIGHT_END_LINES)return;
    wait=read_wait(coroutine,z,state);
    wl3_log("combat_turnflow: the turn loop of zone=%p stops in the NPCs' turn after its fight's end (state %d, round %d, "
            "waits on %s, action state %d, base game: %s): no NPC's turn starts from it, and it ends once the NPCs whose "
            "turns it started have finished; %u so far",z,state,F(int,z,ZONE_ROUND),wait.who,wait.action_state,wait.next,
            loop_stops);
}
typedef struct { void *npc[RANK_READ]; wl3_walk_npc at[RANK_READ]; size_t count,waited; } walk_view;
static void add_walked(walk_view *v,void *npc) {
    wl3_walk_npc n={npc!=NULL,false,false,-1};
    if(v->count>=RANK_READ)return;
    if(npc) {
        n.ignores_concurrent=F(bool,npc,NPC_IGNORES_CONCURRENT);n.down=F(unsigned char,npc,MOB_STATE)!=0;
        n.action_state=F(int,npc,MOB_ACTION_STATE);
    }
    v->npc[v->count]=npc;v->at[v->count++]=n;
}
/* The sequential branch's currentNpc, or the rank's NPCs: up to the one the first pass waits on (states 8-11), all of
 * them in the later passes (12-14), and at state 7 too, from where the base walk's rank end can come at once. */
static void read_walk(void *coroutine,void *z,int state,walk_view *v) {
    void *ranks,*rank=NULL;int r,i,n,last;
    v->count=0;v->waited=0;
    if(state==15){add_walked(v,F(void *,z,ZONE_CURRENT_NPC));return;}
    ranks=F(void *,z,ZONE_NPC_RANKS);r=F(int,coroutine,LOOP_RANK);i=F(int,coroutine,LOOP_INDEX);
    if(ranks && r>=0 && (size_t)r<F(size_t,ranks,0x18))rank=F(void *,ranks,0x20+(size_t)r*8);
    n=list_length(rank);last=state>=8 && state<=11 && i<n?i:n-1;
    for(int j=0;j<=last;++j)add_walked(v,list_object(rank,j));
    v->waited=i>0?(size_t)i:0;
}
/* The concurrentMovement argument only goes into RpcEndCombatTurn, whose receivers for an NPC discard it; the branch's
 * value stands in for the GameOptions.ConcurrentMove the base walk passes. */
static void end_turn(void *npc,int state,unsigned *given,unsigned *failed) {
    bool concurrent=state!=15;void *args[1]={&concurrent};
    if(wl3_ui_invoke_checked(end_turn_m,npc,args,NULL))++*given;
    else ++*failed;
}
/* At state 7 the base walk ends the NPC it waits on before its rank-end loop runs. */
static unsigned give_turn_ends(const walk_view *v,const bool *owed,int state,unsigned *failed) {
    unsigned given=0;size_t first=state==7?v->waited:RANK_READ;
    if(first<v->count && owed[first])end_turn(v->npc[first],state,&given,failed);
    for(size_t j=0;j<v->count;++j)if(j!=first && owed[j])end_turn(v->npc[j],state,&given,failed);
    return given;
}
/* Returning true without the base step repeats the loop's last yield, as the base walk's own waits do. */
static bool stop_loop_after_fight(void *coroutine) {
    void *z=F(void *,coroutine,LOOP_ZONE);int state=F(int,coroutine,LOOP_STATE);bool in_combat,merging,owed[RANK_READ];
    walk_view walk;unsigned given,failed=0;
    if(state==0)forget_loop(coroutine);
    if(!z)return false;
    in_combat=F(bool,z,ZONE_IN_COMBAT);merging=F(bool,z,ZONE_MERGING);
    if(wl3_combat_turn_loop_absorbed(state,in_combat,merging)){absorbed_line(coroutine,z,state);return false;}
    if(!stop_ready || !wl3_combat_turn_loop_ends(state,in_combat,merging))return false;
    if(debug_bypass){would_stop_line(coroutine,z,state);return false;}
    if(first_report(coroutine))stop_line(coroutine,z,state);
    read_walk(coroutine,z,state,&walk);
    if(wl3_combat_turn_loop_holds(state,walk.at,walk.count,walk.waited,owed))return true;
    given=give_turn_ends(&walk,owed,state,&failed);
    turn_ends+=given;turn_end_failures+=failed;
    F(int,coroutine,LOOP_STATE)=LOOP_GROUP_END;F(bool,z,ZONE_NPC_TURN)=false;
    forget_loop(coroutine);
    if(++loop_ends<=FIGHT_END_LINES)
        wl3_log("combat_turnflow: the turn loop of zone=%p ends after its fight's end (state %d, round %d): %u turn ends "
                "given, %u failed; %u so far",z,state,F(int,z,ZONE_ROUND),given,failed,loop_ends);
    return false;
}
int wl3_combat_turnflow_active(void) {return wl3_feature_active(&combat_turnflow);}
void wl3_combat_turnflow_read(wl3_turnflow_counters *out) {
    if(!out)return;
    out->stop_ready=stop_ready;out->loop_stops=loop_stops;out->loop_ends=loop_ends;out->turn_ends=turn_ends;
    out->turn_end_failures=turn_end_failures;out->loop_would_stop=loop_would_stop;out->absorbed_resumes=absorbed_resumes;
    out->dropped_commands=dropped_commands;
}
int wl3_combat_turnflow_debug_bypass(int bypass) {
    if(!wl3_local_test() || !wl3_settings()->debug_hooks)return -1;
    if(bypass>=0) {
        InterlockedExchange(&debug_bypass,bypass!=0);
        wl3_log("combat_turnflow LOCAL TEST bypass=%ld (the turn loop's stop after a fight's end writes its line only)",
                debug_bypass);
    }
    return (int)debug_bypass;
}
static bool run_detour(void *self,const MethodInfo *m) {
    if(!wl3_combat_phase_turn_loop(self) && three_player()) {
        void *z=F(void *,self,0x20);
        if(z && wl3_is_guest_faction(F(int,z,0xb4)) && !wl3_player_present(F(int,z,0xb4))) {
            int f=F(int,z,0xb4),round=F(int,z,0xd4);
            F(bool,z,0xd0)=true;
            if(z!=logged_end.zone || f!=logged_end.faction || round!=logged_end.round) {
                logged_end.zone=z;logged_end.faction=f;logged_end.round=round;
                wl3_log("combat_turns ended an absent guest's turn zone=%p faction=%d round=%d (playerRequestedEndTurn set, no EndPlayersTurn_Server request)",
                        z,f,round);
            }
        }
    }
    if(self && wl3_feature_active(&combat_turnflow) && stop_loop_after_fight(self))return true;
    return run_original(self,m);
}
static void *current_detour(void *self,const MethodInfo *m) {
    void *mob=current_original(self,m),*l,*phase;int f;
    if(wl3_combat_phase_current_mob(self,_ReturnAddress(),&phase))return phase;
    if(!three_player())return mob;
    f=F(int,self,0xb4);if(!wl3_is_player_faction(f))return mob;
    {void *selected=wl3_ui_selected_pc(f);
     if(selected && F(int,selected,0x164)==f && F(void *,selected,0x88)==self)return selected;}
    if(mob && F(int,mob,0x164)==f && F(void *,mob,0x88)==self)return mob;
    l=F(void *,self,0x60);
    for(int i=0;i<list_length(l);++i) {
        void *pc=list_object(l,i);
        if(pc && F(int,pc,0x164)==f && F(unsigned char,pc,0x10c)==0)return pc;
    }
    /* Never NULL where the base game has an object: AddMobToExistingCombat_Server dereferences this result on every
     * player turn, and a NULL threw out of Npc.TakeDamage_Server/Bullet.Impact. */
    {void *car=F(void *,self,0x68);
     if(car && F(int,car,0x164)==f && F(void *,car,0x88)==self)return car;}
    return mob;
}
static void request_end(end_request_fn end_players_turn,const char *source,void *zone,int faction,const MethodInfo *m) {
    int current=zone?F(int,zone,ZONE_CURRENT):-1;
    bool requested_before=zone && F(bool,zone,ZONE_REQUESTED);
    end_players_turn(zone,faction,m);
    wl3_combat_turnlog_request(source,zone,faction,current,requested_before,NULL,false);
}
static void end_command(end_request_fn end_players_turn,const char *source,void *zone,int faction,const MethodInfo *m) {
    const char *refusal;
    if(!zone) {
        if(++dropped_commands<=FIGHT_END_LINES)
            wl3_log("combat_turnflow: End Turn command (%s) for faction %d dropped: the requester has no combatZone (its "
                    "fight has ended, or it isn't in one); %u so far",source,faction,dropped_commands);
        return;
    }
    if(wl3_combat_phase_end_command(zone,faction,source,end_players_turn,m))return;
    refusal=wl3_feature_active(&combat_turnflow) && end_command_filter?end_command_filter(zone,faction):NULL;
    if(refusal){wl3_combat_turnlog_request(source,zone,faction,F(int,zone,ZONE_CURRENT),F(bool,zone,ZONE_REQUESTED),refusal,false);return;}
    request_end(end_players_turn,source,zone,faction,m);
}
static void host_cmd_detour(void *zone,int faction,const MethodInfo *m) {end_command(host_cmd_original,"host-cmd",zone,faction,m);}
static void guest_cmd_detour(void *zone,int faction,const MethodInfo *m) {end_command(guest_cmd_original,"guest-cmd",zone,faction,m);}
static void downed_call(void *zone,int faction,const MethodInfo *m) {
    end_request_fn end=(end_request_fn)wl3_rva(END_PLAYERS_TURN_RVA);
    if(zone && wl3_combat_phase_downed(zone,faction,end,m))return;
    request_end(end,"downed",zone,faction,m);
}

/* The turn owner's standing (WIPE, SwitchToNextGroup_Server): the base game counts the host's turn over Game.localParty
 * and a guest's over Game.remoteParty, every character in any fight or none, so a player whose characters in this
 * fight were all down got an ordinary turn whenever another of theirs stood elsewhere, and it waited for an End Turn
 * that player's HUD didn't offer. */
#define MEMBER_STATES 512u
#define GAME_PCS_READ 64
#define OUTSIDE_LINES 100u
typedef struct { unsigned char state[MEMBER_STATES]; size_t count; unsigned standing_outside; } fight_roster;
static FieldInfo *game_instance;
static void (*static_get)(FieldInfo *,void *);
static unsigned outside_lines;
static void add_member(fight_roster *roster,void *pc) {
    if(roster->count<MEMBER_STATES)roster->state[roster->count++]=F(unsigned char,pc,MOB_STATE);
}
static void read_roster(void *zone,int faction,fight_roster *roster) {
    void *car=F(void *,zone,ZONE_CAR),*lists[3],*game=NULL;
    roster->count=0;roster->standing_outside=0;
    lists[0]=F(void *,zone,ZONE_PCS);lists[1]=F(void *,zone,ZONE_DOWNED);lists[2]=F(void *,zone,ZONE_INCAPACITATED);
    for(int k=0;k<3;++k)for(int i=0;i<list_length(lists[k]);++i) {
        void *pc=list_object(lists[k],i);
        if(pc && pc!=car && F(int,pc,MOB_FACTION)==faction)add_member(roster,pc);
    }
    if(game_instance && static_get)static_get(game_instance,&game);
    if(!game)return;
    {void *pcs=F(void *,game,GAME_PCS),*party_car=F(void *,game,GAME_CAR);
     for(int i=0;i<list_length(pcs) && i<GAME_PCS_READ;++i) {
         void *pc=list_object(pcs,i);
         if(!pc || pc==car || F(int,pc,MOB_FACTION)!=faction)continue;
         if(F(void *,pc,MOB_ZONE)==zone)add_member(roster,pc);
         else if(pc!=party_car && F(unsigned char,pc,MOB_STATE)==0)++roster->standing_outside;
     }}
}
static void log_outside(void *zone,int faction,unsigned outside,bool leaves) {
    if(outside_lines>=OUTSIDE_LINES)return;
    wl3_log("combat_turnflow: faction %d%s; standing outside it: %u (zone=%p round=%d)",faction,
            leaves?"'s characters in this fight are all incapacitated or none is left (removal requested)"
                  :" has nobody standing in this fight (turn skipped unless kept)",
            outside,zone,F(int,zone,ZONE_ROUND));
    if(++outside_lines==OUTSIDE_LINES)wl3_log("combat_turnflow: %u standing-outside lines written, the limit; later ones are dropped",OUTSIDE_LINES);
}
static uintptr_t continuation(DWORD rva) {return (uintptr_t)wl3_rva(rva);}
static uintptr_t turn_owner(wl3_combat_frame *r) {
    void *z=(void *)r->rbx,*car=F(void *,z,ZONE_CAR);int f=F(int,z,ZONE_CURRENT);
    fight_roster roster;bool alive,dead,present,car_keeps;
    F(int,z,ZONE_ALLY_SWARM)=0;
    read_roster(z,f,&roster);
    car_keeps=wl3_combat_vehicle_keeps_turn(f,car && F(unsigned char,car,MOB_STATE)==0 && F(void *,car,MOB_ZONE)==z && F(int,car,MOB_FACTION)==f);
    present=!wl3_combat_roster_decides_presence(three_player(),wl3_is_guest_faction(f)) || wl3_player_present(f);
    wl3_combat_turn_owner(roster.state,roster.count,car_keeps,present,&alive,&dead);
    if(!alive && present && roster.standing_outside)log_outside(z,f,roster.standing_outside,dead);
    r->rsi=alive;r->rbp=dead;
    return continuation(dead?0x10be3cd:0x10be3de);
}

enum { ADD,RPC_LOCAL,DEATH,WIPE,TURNFLOW_GATE_COUNT };
__declspec(align(4096)) static unsigned char turnflow_gates[4096];
static void *turnflow_gate_original[TURNFLOW_GATE_COUNT];
#define BASE_PATH_LINES 20u
static const char *const gate_name[TURNFLOW_GATE_COUNT]={"ADD","RPC_LOCAL","DEATH","WIPE"};
static unsigned base_path_lines[TURNFLOW_GATE_COUNT];
static uintptr_t turnflow_dispatch(wl3_combat_frame *r,unsigned int id) {
    void *z=(void *)r->rbx;int f;
    if(id==WIPE && wl3_feature_active(&combat_turnflow))return turn_owner(r);
    if(!three_player()) {
        if(id<TURNFLOW_GATE_COUNT && base_path_lines[id]<BASE_PATH_LINES)
            wl3_debug("combat_turnflow gate %s ran the base game's code (%u of the first %u)",gate_name[id],++base_path_lines[id],BASE_PATH_LINES);
        return (uintptr_t)turnflow_gate_original[id];
    }
    switch(id) {
    case ADD:
        return continuation(wl3_is_player_faction(F(int,(void *)r->rsi,0x164))?0x10aeb7a:0x10aeb8a);
    case RPC_LOCAL:
        /* Native self is RBX at this gate; continuation skips only inlined
         * IsLocalPlayerInCombat. The original RPC preserves exact faction int. */
        f=wl3_local_faction();
        wl3_debug("combat_turns turn RPC zone=%p incoming=%d local=%d present=%d",z,(int)r->r12,f,in_turn_order(z,f));
        /* Replicas outside this fight still track the authoritative turn. Only
         * the original selection/banner work is gated on local participation. */
        F(int,z,0xb4)=(int)r->r12;
        return continuation(in_turn_order(z,f)?0x10bc23d:0x10bc217);
    case DEATH:
        /* At this point the dead PC is already checked to belong to the active
         * player faction. Check remaining AP regardless of a spectator's choice.
         * This removes a singular selection-slot dependency, not the AP check. */
        return continuation(0x10b96c3);
    default:return (uintptr_t)turnflow_gate_original[id];
    }
}
static int make_turnflow_gates(void) {
    return wl3_combat_gates_make(turnflow_gates,sizeof(turnflow_gates),TURNFLOW_GATE_COUNT,turnflow_dispatch);
}

static const unsigned char b_remote[]={0x48,0x89,0x5c,0x24,0x08,0x57,0x48,0x83,0xec,0x20,0x80,0x3d,0x15,0xbf,0xb2,0x02,0x00};
static const unsigned char b_local[]={0x48,0x89,0x6c,0x24,0x18,0x57,0x48,0x83,0xec,0x20,0x80,0x3d,0x0e,0xc1,0xb2,0x02,0x00};
static const unsigned char b_end[]={0x40,0x53,0x41,0x54,0x48,0x83,0xec,0x28,0x80,0x3d,0xdc,0x0a,0xb3,0x02,0x00,0x44,0x8b,0xe2};
static const unsigned char b_run[]={0x40,0x56,0x57,0x48,0x81,0xec,0x18,0x01,0x00,0x00,0x80,0x3d,0xee,0x93,0xd3,0x02,0x00};
static const unsigned char b_current[]={0x40,0x53,0x48,0x83,0xec,0x20,0x80,0x3d,0x43,0xfe,0xb2,0x02,0x00,0x48,0x8b,0xd9};
static const unsigned char b_ADD[]={0x83,0xbe,0x64,0x01,0x00,0x00,0x01,0x77,0x10,0x45,0x33,0xc9,0x45,0x33,0xc0,0x33,0xd2,0x48,0x8b,0xcf,0xe8,0xa6,0xe3,0x00,0x00,0x48,0x8b,0x15,0x57,0x33,0xb7,0x02};
static const unsigned char b_RPC_LOCAL[]={0x8b,0x70,0x18,0x33,0xff,0x85,0xf6,0x7e,0x68,0x90,0x33,0xd2,0x48,0x8b,0xcb,0xe8,0xe6,0x3c,0xca,0x00,0x84,0xc0,0x74,0x22,0x48,0x8b,0x8b,0x98,0x00,0x00,0x00,0x48,0x85,0xc9};
static const unsigned char b_DEATH[]={0x48,0x8b,0x05,0xa1,0x89,0xb6,0x02,0xf6,0x80,0x2f,0x01,0x00,0x00,0x02,0x74,0x18,0x83,0xb8,0xe0,0x00,0x00,0x00,0x00,0x75,0x0f,0x48,0x8b,0xc8,0xe8,0x07,0xde,0x1b,0xff};
static const wl3_fixup f_DEATH[]={{3,7,WL3_RIP32}};
/* VA 0x1810BDF64: mov [rbx+110h],r12d (pcAllySwarmThisTurn = 0), then the localParty/remoteParty loops; the gate stands
 * in for both and continues at 0x1810BE3CD (removal) or 0x1810BE3DE (turn start or skip), which read rbx, r12 = 0 and
 * sil (someone standing). */
static const unsigned char b_WIPE[]={0x44,0x89,0xa3,0x10,0x01,0x00,0x00,0x40,0x38,0x35,0x23,0x67,0xb2,0x02,0x40,0xb5,0x01,0x75,0x12,0x8b,0x0d,0xa7,0x8c,0x36,0x02,0xe8,0x6e,0x31,0x23,0xff,0x40,0x88,0x2d,0x0c,0x67,0xb2,0x02};
/* VA 0x180C32907: jmp EndPlayersTurn_Server; call (throw); int3 padding. own_trade's window starts at 0xC32920. */
static const unsigned char host_cmd_expected[]={0xe9,0x84,0x12,0x48,0x00,0xe8,0x5f,0xe9,0x6b,0xff,0xcc,0xcc,0xcc,0xcc,0xcc,0xcc};
/* VA 0x180C3CBB1: jmp EndPlayersTurn_Server; mov rcx,[rip+...] (Debug_TypeInfo); test byte [rcx+12Fh],2. */
static const unsigned char guest_cmd_expected[]={0xe9,0xda,0x6f,0x47,0x00,0x48,0x8b,0x0d,0xab,0xec,0x04,0x03,0xf6,0x81,0x2f,0x01};
static const wl3_fixup jmp_fixups[]={{1,5,WL3_REL32}};
/* The requester's zone test before each tail jump: mov rcx,[rax+88h] (Mob.combatZone); test rcx,rcx; je to the raise
 * (NOPed, so a NULL zone reaches the tail jump's detour); mov edx,[rax+164h]; xor r8d,r8d; the epilogue.
 * VA 0x180C328ED (CmdEndCombatTurn) and 0x180C3CB92 (InvokeCmdCmdEndCombatTurn); each window ends at its tail jump. */
static const unsigned char host_zone_expected[]={0x48,0x8b,0x88,0x88,0x00,0x00,0x00,0x48,0x85,0xc9,0x74,0x13,0x8b,0x90,0x64,0x01,
    0x00,0x00,0x45,0x33,0xc0,0x48,0x83,0xc4,0x20,0x5b};
static const unsigned char guest_zone_expected[]={0x48,0x8b,0x88,0x88,0x00,0x00,0x00,0x48,0x85,0xc9,0x74,0x60,0x8b,0x90,0x64,0x01,
    0x00,0x00,0x45,0x33,0xc0,0x48,0x8b,0x5c,0x24,0x30,0x48,0x83,0xc4,0x20,0x5f};
static const wl3_fixup zone_test_fixups[]={{11,12,WL3_REL8}};
/* VA 0x1810BAC0D..0x1810BAC23 in RemoveMobFromCombat_Server: mov edx,[rbp+164h]; xor r8d,r8d; mov rcx,rsi;
 * call EndPlayersTurn_Server; xor edx,edx; mov rcx,rbp. */
static const unsigned char downed_expected[]={0x8b,0x95,0x64,0x01,0x00,0x00,0x45,0x33,0xc0,0x48,0x8b,0xce,0xe8,0x72,0x8f,0xff,0xff,0x33,0xd2,0x48,0x8b,0xcd};
static const wl3_fixup downed_fixups[]={{13,17,WL3_REL32}};
static const wl3_patch turnflow_patches[]={
    {{"combat_turnflow.downed_end_call",0x10BAC0D,downed_expected,NULL,sizeof(downed_expected),downed_fixups,WL3_COUNT(downed_fixups)},12,5,WL3_CALL,NULL,0,(void *)downed_call},
    {{"combat_turnflow.host_cmd_zone",0xC328ED,host_zone_expected,NULL,sizeof(host_zone_expected),zone_test_fixups,WL3_COUNT(zone_test_fixups)},10,2,WL3_NOP,NULL,0,NULL},
    {{"combat_turnflow.guest_cmd_zone",0xC3CB92,guest_zone_expected,NULL,sizeof(guest_zone_expected),zone_test_fixups,WL3_COUNT(zone_test_fixups)},10,2,WL3_NOP,NULL,0,NULL}
};
static const wl3_hook turnflow_hooks[]={
    {{"combat_turnflow.remote",0x10B8770,b_remote,NULL,sizeof(b_remote),NULL,0},5,(void *)remote_detour,&remote_original},
    {{"combat_turnflow.local",0x10B8560,b_local,NULL,sizeof(b_local),NULL,0},5,(void *)local_detour,&local_original},
    {{"combat_turnflow.end",0x10B3B90,b_end,NULL,sizeof(b_end),NULL,0},8,(void *)end_detour,&end_original},
    {{"combat_turnflow.run",0xEA9D60,b_run,NULL,sizeof(b_run),NULL,0},10,(void *)run_detour,&run_original},
    {{"combat_turnflow.current",0x10B4820,b_current,NULL,sizeof(b_current),NULL,0},6,(void *)current_detour,&current_original},
    {{"combat_turnflow.ADD",0x10AEB71,b_ADD,NULL,sizeof(b_ADD),NULL,0},7,turnflow_gates+ADD*WL3_COMBAT_GATE_BYTES,&turnflow_gate_original[ADD]},
    {{"combat_turnflow.RPC_LOCAL",0x10BC1A6,b_RPC_LOCAL,NULL,sizeof(b_RPC_LOCAL),NULL,0},5,turnflow_gates+RPC_LOCAL*WL3_COMBAT_GATE_BYTES,&turnflow_gate_original[RPC_LOCAL]},
    {{"combat_turnflow.DEATH",0x10B94A8,b_DEATH,NULL,sizeof(b_DEATH),f_DEATH,WL3_COUNT(f_DEATH)},7,turnflow_gates+DEATH*WL3_COMBAT_GATE_BYTES,&turnflow_gate_original[DEATH]},
    {{"combat_turnflow.WIPE",0x10BDF64,b_WIPE,NULL,sizeof(b_WIPE),NULL,0},7,turnflow_gates+WIPE*WL3_COMBAT_GATE_BYTES,&turnflow_gate_original[WIPE]},
    {{"combat_turnflow.host_cmd_jmp",0xC32907,host_cmd_expected,NULL,sizeof(host_cmd_expected),jmp_fixups,WL3_COUNT(jmp_fixups)},5,(void *)host_cmd_detour,&host_cmd_original},
    {{"combat_turnflow.guest_cmd_jmp",0xC3CBB1,guest_cmd_expected,NULL,sizeof(guest_cmd_expected),jmp_fixups,WL3_COUNT(jmp_fixups)},5,(void *)guest_cmd_detour,&guest_cmd_original}
};
static const wl3_offset_check turnflow_offsets[]={
    {"","CombatZone","factionsInCombat",0x98},{"","CombatZone","currentFaction",ZONE_CURRENT},
    {"","CombatZone","<pcs>k__BackingField",0x60},{"","CombatZone","<car>k__BackingField",0x68},
    {"","CombatZone","playerRequestedEndTurn",ZONE_REQUESTED},{"","CombatZone","round",ZONE_ROUND},
    {"","CombatZone","downedPcs",ZONE_DOWNED},{"","CombatZone","incapacitatedPcs",ZONE_INCAPACITATED},
    {"","CombatZone","pcAllySwarmThisTurn",ZONE_ALLY_SWARM},
    {"","Mob","faction",0x164},{"","Mob","combatZone",0x88},{"","Mob","<mobState>k__BackingField",0x10c},
    {"","Game","pcs",GAME_PCS},{"","Game","car",GAME_CAR},
    {"","CombatZone","inCombat",ZONE_IN_COMBAT},{"","CombatZone","<isPlayerNPCTurn>k__BackingField",ZONE_NPC_TURN},
    {"","CombatZone","mergingCombat",ZONE_MERGING},
    {"","CombatZone.<RunCombat_Server>d__146","<>4__this",LOOP_ZONE},{"","CombatZone.<RunCombat_Server>d__146","<>1__state",LOOP_STATE}
};
#define LOOP_CLASS "CombatZone.<RunCombat_Server>d__146"
static void check_stop_fields(void) {
    static const struct { const char *klass,*field; size_t expected; unsigned bit; } fields[]={
        {"CombatZone","activeNpcGroup",ZONE_NPC_RANKS,READ_RANKS},{"CombatZone","currentNpc",ZONE_CURRENT_NPC,READ_CURRENT_NPC},
        {"Mob","combatActionState",MOB_ACTION_STATE,READ_ACTION_STATE},
        {"Npc","ignoresConcurrentMovement",NPC_IGNORES_CONCURRENT,READ_IGNORES},
        {LOOP_CLASS,"<currentRank>5__5",LOOP_RANK,READ_LOOP_RANK},{LOOP_CLASS,"<i>5__9",LOOP_INDEX,READ_LOOP_INDEX},
        {LOOP_CLASS,"<rankNpc>5__10",LOOP_RANK_NPC,READ_RANK_NPC},{"Mob","actionPoints",MOB_ACTION_POINTS,READ_ACTION_POINTS}};
    fields_read=0;
    for(size_t i=0;i<WL3_COUNT(fields);++i) {
        ptrdiff_t at=wl3_field_offset(wl3_class("",fields[i].klass),fields[i].field);
        if(at>=0 && (size_t)at==fields[i].expected)fields_read|=fields[i].bit;
        else wl3_log("combat_turnflow: %s.%s is at %td, not 0x%zX",fields[i].klass,fields[i].field,at,fields[i].expected);
    }
    end_turn_m=wl3_ui_method_rva(wl3_class("","Mob"),"EndCombatTurn_Server",END_TURN_RVA);
    stop_ready=(fields_read&STOP_READS)==STOP_READS && end_turn_m;
    if(!stop_ready)
        wl3_log("combat_turnflow: Mob.EndCombatTurn_Server=%p, walk fields 0x%X of 0x%X; the turn loop runs the base "
                "game's walk after a fight's end",(void *)end_turn_m,fields_read&STOP_READS,(unsigned)STOP_READS);
}
typedef struct {
    FieldInfo *(*field)(Il2CppClass *,const char *);
    const void *(*type)(FieldInfo *);
    Il2CppClass *(*from)(const void *);
} field_lookup;
static bool list_field_ok(const field_lookup *api,Il2CppClass *owner,const char *name) {
    FieldInfo *f=owner?api->field(owner,name):NULL;
    Il2CppClass *list=f?api->from(api->type(f)):NULL;
    return list && wl3_field_offset(list,"_items")==0x10 && wl3_field_offset(list,"_size")==0x18;
}
static int turnflow_post(void) {
    static const char *const zone_lists[]={"factionsInCombat","<pcs>k__BackingField","downedPcs","incapacitatedPcs"};
    Il2CppClass *zone=wl3_class("","CombatZone"),*game=wl3_class("","Game");
    field_lookup api={(FieldInfo *(*)(Il2CppClass *,const char *))wl3_il2cpp_export("il2cpp_class_get_field_from_name"),
                      (const void *(*)(FieldInfo *))wl3_il2cpp_export("il2cpp_field_get_type"),
                      (Il2CppClass *(*)(const void *))wl3_il2cpp_export("il2cpp_class_from_type")};
    Il2CppClass *(*parent)(Il2CppClass *)=(Il2CppClass *(*)(Il2CppClass *))wl3_il2cpp_export("il2cpp_class_get_parent");
    if(!zone || !api.field || !api.type || !api.from || !parent){wl3_log("combat_turnflow post_init FAIL: classes or exports");return 0;}
    for(size_t i=0;i<WL3_COUNT(zone_lists);++i)
        if(!list_field_ok(&api,zone,zone_lists[i])){wl3_log("combat_turnflow post_init FAIL: CombatZone list layout");return 0;}
    if(!wl3_ui_method_rva(zone,"EndPlayersTurn_Server",END_PLAYERS_TURN_RVA)){wl3_log("combat_turnflow post_init FAIL: EndPlayersTurn_Server binding");return 0;}
    /* Game.pcs adds the faction's dead PCs and its PCs that stand outside the fight. */
    static_get=(void (*)(FieldInfo *,void *))wl3_il2cpp_export("il2cpp_field_static_get_value");
    for(Il2CppClass *c=game;c && !game_instance;c=parent(c))game_instance=api.field(c,"instance");
    if(!static_get || !game_instance || !list_field_ok(&api,game,"pcs")) {
        game_instance=NULL;wl3_log("combat_turnflow: Game.instance or the Game.pcs layout unexpected; WIPE uses the zone lists only");
    }
    /* The gate sites already jump into this page: install precedes post_init, and no combat turn can run in between. */
    if(!make_turnflow_gates()){wl3_log("combat_turnflow post_init FAIL: gate page");return 0;}
    check_stop_fields();
    wl3_log("combat_turnflow ready: a player's turn is judged from that player's characters in the fight; the other turn-flow sites run the base game's code, or combat_turns' rules while they are in force; End Turn commands go through the registered filter");
    return 1;
}
static const char *const turnflow_deps[]={"ui_api"};
static wl3_feature combat_turnflow={"combat_turnflow",0,turnflow_patches,WL3_COUNT(turnflow_patches),turnflow_hooks,WL3_COUNT(turnflow_hooks),turnflow_offsets,WL3_COUNT(turnflow_offsets),turnflow_post,turnflow_deps,WL3_COUNT(turnflow_deps),0,0};
WL3_REGISTER(combat_turnflow);
