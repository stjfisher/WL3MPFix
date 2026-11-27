#include "../game/players.h"
#include "combat_loop_rules.h"
/* Pure policies shared by the checked runtime hooks and native regression tests. */
int wl3_combat_rank(int f) {
    if (!wl3_is_player_faction(f)) return 3;
    if (f == WL3_FACTION_HOST) return 0;
    return f == WL3_FACTION_GUEST_A ? 1 : 2;
}
bool wl3_combat_bleed(int owner, int turn) {
    return wl3_is_player_faction(owner) && owner == turn;
}
int wl3_combat_first(const int *owners, const bool *eligible, size_t n, int fallback) {
    int best=3, result=fallback;
    for(size_t i=0;i<n;++i) {
        int rank=wl3_combat_rank(owners[i]);
        if(eligible[i] && rank<best) {best=rank;result=owners[i];}
    }
    return result;
}
/* t44 (owner decision orchestrator-D-kodiak-A, supersedes t29-D2): a standing vehicle that is in this fight
 * keeps its owner's (the host's, vanilla) turn alive even when no character of the owner is in the fight; the
 * host is then handed a playable Kodiak turn (combat_car), or that turn is ended at once when the host cannot
 * be given one. car_standing_here = the zone's car, Alive, its combatZone is this zone and its faction is the
 * turn's. */
bool wl3_combat_vehicle_keeps_turn(int turn,bool car_standing_here) {
    return turn==WL3_FACTION_HOST && car_standing_here;
}
/* t44 (orchestrator-D-kodiak-A, supersedes t29-D1): the vehicle may be pulled into a running fight when ANY
 * player's character in that fight (pc_owner a player faction; the caller passes distance_sq < 0 for dead,
 * incapacitated or unmeasured characters) is within the squared horizontal radius, and its owner is not
 * fighting in a different fight (the owner could not be handed a Kodiak turn there). */
int wl3_combat_car_may_join(int owner_engaged_elsewhere,const int *pc_owner,const float *distance_sq,size_t count,float radius_sq) {
    if(owner_engaged_elsewhere)return 0;
    for(size_t i=0;i<count;++i)
        if(wl3_is_player_faction(pc_owner[i]) && distance_sq[i]>=0.0f && distance_sq[i]<=radius_sq)return 1;
    return 0;
}
/* t44: what the host does when its turn starts in a fight the car is in (InputManager.SelectFirstValidPc from
 * CombatZone.RpcSelectNextGroup, after vanilla's own selection).
 *   0 = nothing: vanilla already selected one of the host's characters in this fight, or the car, or this is
 *       not a playable car turn (not the car owner's turn, car not standing in this fight);
 *   1 = select the car (the Kodiak portrait click) and move the camera to it;
 *   2 = end the car's turn now (the End Turn button path): the host is in the middle of its own turn in another
 *       fight, so it cannot be handed this one, and the car must not keep the turn alive. */
int wl3_combat_car_turn_action(int local,int car_owner,int turn,bool car_standing_here,
                               bool selected_is_car,bool selected_own_fighter_here,bool owner_mid_turn_elsewhere) {
    if(!wl3_is_player_faction(local) || local!=car_owner || turn!=car_owner || !car_standing_here)return 0;
    if(selected_is_car || selected_own_fighter_here)return 0;
    return owner_mid_turn_elsewhere?2:1;
}
/* Retain current turn during a mid-fight join; remaining players follow D6,
 * then hostile and friendly NPC buckets, each stable in their prior order. */
size_t wl3_combat_order(const int *in,const bool *hostile,size_t n,
                       bool custom,int current,int joining,int *out) {
    size_t count=0;
    bool special=custom && joining!=current && wl3_is_player_faction(joining);
    if(special)out[count++]=current;
    for(int rank=0;rank<3;++rank) {
        for(size_t i=0;i<n;++i)
            if(wl3_combat_rank(in[i])==rank && (!special || in[i]!=current)) {
                out[count++]=in[i];break;
            }
        if(special && wl3_combat_rank(joining)==rank) {
            bool found=false;
            for(size_t i=0;i<count;++i)if(out[i]==joining)found=true;
            if(!found)out[count++]=joining;
        }
    }
    for(int bucket=1;bucket>=0;--bucket)
        for(size_t i=0;i<n;++i)
            if(!wl3_is_player_faction(in[i]) && hostile[i]==(bucket!=0) && (!special || in[i]!=current))
                out[count++]=in[i];
    return count;
}
/* t44 (owner decision orchestrator-D-moveguard): client-side combat move-click guard. A further combat move order
 * for the same character is ignored while the previous order is still in flight: sent by this peer, its
 * RpcCommandPath not yet arrived here, younger than the timeout, and still the same fight/round/turn. The car
 * is never guarded (host-only vehicle, see combat_moveguard.c). */
bool wl3_combat_moveguard_swallow(bool pending,unsigned long long age_ms,unsigned long long timeout_ms,
                                  bool same_turn,bool in_combat,bool is_car) {
    return pending && in_combat && !is_car && same_turn && age_ms<timeout_ms;
}
/* After InputManager.Move: the order counts as sent only if the PC was in combat, a preview square existed, Move
 * cleared it (it does so only on its send path) and the order's RpcCommandPath did not already arrive meanwhile. */
bool wl3_combat_moveguard_arm(bool in_combat,bool had_square,bool square_cleared,bool arrived_meanwhile,bool is_car) {
    return in_combat && !is_car && had_square && square_cleared && !arrived_meanwhile;
}
/* t60 (item 11; owner decision orchestrator-D-kodiak-A): at a fight's start CombatZone.AddLocationToCombatRoutine_Server
 * puts the vehicle into the zone (AddCarToCombat_Server + StartCombat_Server) but adds a faction to the turn order only
 * through a PC that is not Dead (re/out/t29_car1.c:239-560). A host whose characters are all dead therefore never got a
 * turn and the Kodiak never got AP (field test 8). The car's faction is added when the car is standing in this zone, is
 * owned by a player and its faction is not in the order yet. */
bool wl3_combat_car_start_needs_faction(bool car_standing_in_zone,int car_faction,bool faction_in_order) {
    return car_standing_in_zone && wl3_is_player_faction(car_faction) && !faction_in_order;
}
/* t60 (item 7): CombatZone.RpcSelectNextGroup publishes EventInfo_CombatTurnStarted (which repaints the turn banner)
 * only on peers whose faction is in factionsInCombat. A player whose characters in the fight are all incapacitated has
 * left the order (the WIPE gate, in every player count), so its banner froze on the last turn it saw ("Enemy Turn"
 * during P2's turn). Refresh the banner on such a spectator: its own selected character belongs to this fight but its
 * faction is not in the order. */
bool wl3_combat_spectator_banner(int local,bool local_in_order,int selected_owner,bool selected_in_zone) {
    return wl3_is_player_faction(local) && !local_in_order && selected_owner==local && selected_in_zone;
}
/* t60: OverheadDownedIndicator.OnCombatEnded (same body as HideNumber, RVA 0xB20060) calls vfx.UpdateCounter whenever
 * vfxToDisplay is alive. SetDownedStage(value < 1) (0xB205C0) shows the incapacitated VFX as vfxToDisplay and leaves
 * vfx NULL, so every fight that ends with such an indicator throws a NullReferenceException inside the CombatEnded
 * publish, as the body's last act. EventManager's handler loop logs it and goes on to the next handler, so skipping
 * exactly that call only keeps the exception out of the log. */
bool wl3_combat_downed_end_skip(bool vfx_to_display,bool vfx) {
    return vfx_to_display && !vfx;
}
/* t60 follow-up (orchestrator-D-turns): after a skipped or removed player faction, SwitchToNextGroup_Server's recursive
 * call has already started the next faction's turn; the vanilla fall-through would start it again. */
bool wl3_combat_single_turn_start(bool active,bool bypassed) {
    return active && !bypassed;
}
/* t60 follow-up (orchestrator-D-turns, WIPE gate): vanilla judges a player's turn by the whole party
 * (SwitchToNextGroup_Server localParty/remoteParty loops, re/out/cmb_turn1.c:700-900): the faction leaves the order
 * only when every member is Incapacitated (3); with nobody standing (0) but someone Unconscious (1) or Dead (2) the turn
 * is skipped (downed tick, next faction). The mod applies that rule per faction to this fight in every player count;
 * the members are that faction's PCs in this fight in ANY state (standing, downed, incapacitated, dead), not only
 * zone.pcs (downed PCs leave zone.pcs for zone.downedPcs, which made the old gate drop a downed faction at once). No
 * members: the faction left. */
static void wl3_combat_wipe(const unsigned char *states,size_t n,bool *alive,bool *dead) {
    *alive=false;*dead=true;
    for(size_t i=0;i<n;++i){if(states[i]!=3)*dead=false;if(states[i]==0)*alive=true;}
}
/* A faction's members in this fight, before presence: standing = someone (or the Kodiak it keeps the turn with) can act,
 * else dead = it leaves the order, else its turn is skipped. */
void wl3_combat_fight_standing(const unsigned char *states,size_t n,bool car_keeps_turn,bool *standing,bool *dead) {
    wl3_combat_wipe(states,n,standing,dead);
    if(car_keeps_turn){*standing=true;*dead=false;}
}
/* Under the two-player rules a guest counts as present: the base game ends a two-player session at a disconnect dialog
 * when the guest leaves, so the lobby read behind wl3_player_present could only miss a connected guest. */
bool wl3_combat_roster_decides_presence(bool three_player_rules,bool guest_faction) {return three_player_rules && guest_faction;}
/* The turn owner's verdict: alive = its turn starts, else dead = it leaves the order, else its turn is skipped. */
void wl3_combat_turn_owner(const unsigned char *states,size_t n,bool car_keeps_turn,bool player_present,bool *alive,bool *dead) {
    wl3_combat_fight_standing(states,n,car_keeps_turn,alive,dead);
    if(!player_present)*alive=false;
}
/* t60 follow-up 2 (item 9): EndTurnButtonContainerElement.IsInCombat is true while the selected character
 * holds any combat zone; a character down at a fight's end gets up still holding the ended zone. Also require that zone
 * to be in combat. */
bool wl3_combat_endturn_in_combat(bool original,bool selected_has_zone,bool zone_in_combat) {
    return original && !(selected_has_zone && !zone_in_combat);
}
enum { ACTION_THINKING=2,ACTION_FINISHED=4 };
static bool in_npc_walk(int state) {return state>=7 && state<=15;}
/* CombatZone.<RunCombat_Server>d__146 tests inCombat only between groups, not between the NPCs of a group: a resume in
 * the NPCs' turn (states 7-15) after the fight's end can start the next NPC's turn in the ended fight, and on a guest
 * that turn start raises in Npc.StartCombatTurn_Client. The fight a merge absorbs ends while its mobs are moved, and
 * its walk is kept: it may be what ends the turn of an NPC the merge moved into the live fight. Its cost is that the
 * walk can also start such an NPC's turn outside the live fight's order, which no other line shows. */
bool wl3_combat_turn_loop_ends(int state,bool in_combat,bool merging) {return !in_combat && !merging && in_npc_walk(state);}
bool wl3_combat_turn_loop_absorbed(int state,bool in_combat,bool merging) {return !in_combat && merging && in_npc_walk(state);}
wl3_loop_waits wl3_combat_turn_loop_waits(int state) {
    return !in_npc_walk(state) || state==14?WL3_LOOP_WAITS_NONE:state==15?WL3_LOOP_WAITS_CURRENT_NPC:WL3_LOOP_WAITS_RANK_NPC;
}
wl3_loop_next wl3_combat_turn_loop_next(int state,int action_state,bool down,int action_points) {
    if(state>=12 && state<=14)return WL3_LOOP_NO_START_IN_RANK;
    if(!in_npc_walk(state))return WL3_LOOP_NEXT_UNKNOWN;
    if(down)return WL3_LOOP_GOES_ON;
    if(action_state<0)return WL3_LOOP_NEXT_UNKNOWN;
    switch(state) {
    case 7:case 15:return action_state==ACTION_FINISHED?WL3_LOOP_GOES_ON:WL3_LOOP_KEEPS_WAITING;
    /* 8 resumes into 9's wait; 9 asks the AI only while action points are left. */
    case 8:case 9:
        if(action_state<=ACTION_THINKING)return WL3_LOOP_KEEPS_WAITING;
        return action_points!=INT_MIN && action_points<1?WL3_LOOP_GOES_ON:WL3_LOOP_GOES_ON_UNLESS_AI_HOLDS;
    default:return action_state==ACTION_THINKING?WL3_LOOP_KEEPS_WAITING:WL3_LOOP_GOES_ON;
    }
}
static bool short_of_finished(const wl3_walk_npc *npc) {
    return npc->present && !npc->down && npc->action_state!=ACTION_FINISHED;
}
/* As the base walk: its rank-end loop ends every NPC of the rank that moves concurrently, down or not, with no
 * action-state test. It gets there once each standing one is Finished, or at once (rank_ends) when the first pass's
 * last standing NPC is one that doesn't: ending that one at state 7 clears hasAliveNpcsWithAp. That one is waited on
 * and ended alone, as the sequential branch's currentNpc is. */
static bool owed_turn_end(int state,const wl3_walk_npc *npc,size_t j,size_t waited,bool rank_ends) {
    if(!npc->present)return false;
    if(state==15 || (state==7 && j==waited))return true;
    return !npc->ignores_concurrent && (state!=7 || j<waited || rank_ends);
}
bool wl3_combat_turn_loop_holds(int state,const wl3_walk_npc *walked,size_t count,size_t waited,bool *owed) {
    bool rank_ends=false;
    if(state==7) {
        if(waited<count && short_of_finished(&walked[waited]))return true;
        rank_ends=true;
        for(size_t j=waited+1;j<count;++j)if(walked[j].present && !walked[j].down)rank_ends=false;
    }
    for(size_t j=0;j<count;++j) {
        owed[j]=owed_turn_end(state,&walked[j],j,waited,rank_ends);
        if(owed[j] && !rank_ends && short_of_finished(&walked[j]))return true;
    }
    return false;
}
