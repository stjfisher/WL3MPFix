/* combat_car: the vehicle (Kodiak) in fights that are already running.
 *
 * History. t29-combat-kodiak added this feature: the car joined a running fight only next to one of its owner's
 * characters (t29-D1), and a car-only host turn was skipped (t29-D2, combat_turns). Field test 6 showed the
 * other side of that rule: guest B lured enemies to the Kodiak while the host (P1) was dead, and the car stayed
 * out. The owner chose option A (docs/DECISIONS.md orchestrator-D-kodiak-A, implemented by t44-combat):
 *   1. the car joins when ANY player's character in that fight is within 30 units of it;
 *   2. when the host has no character in that fight, the host still gets a real, playable Kodiak turn: the car
 *      is auto-selected, the camera goes to it, the combat HUD shows and End Turn works;
 *   3. no turn may stall: when the host cannot be handed a playable turn, the car does not keep it alive.
 * MaxPlayers 2 and 3 (flags 0).
 *
 * (1) Join. CombatZone.AddMobToExistingCombat_Server (RVA 0x10AE3D0), when it adds an NPC whose combat group is
 * not yet active and CombatManager.shouldMergeCombats is false, pulls Game.car into the same fight whenever
 *     Game.car != null && !car.isInCombat && !car.IsDead() && LevelInfo.Current.ShouldIncludeCar(npc.mCombatGroup)
 * (re/out/cmb_run.c:1437-1464; nested `call CombatZone$$AddMobToExistingCombat_Server` at VA 0x1810AE9C5, return
 * address 0x1810AE9CA). There is no distance or owner test in vanilla, and the generic tail then adds the car's
 * faction (HostPlayer 0) to the turn order. The entry hook filters only that nested call (exact return address;
 * onComplete is 0 there): it runs unchanged when at least one player's character in this zone's pcs list
 * (CombatZone+0x60), Alive or Unconscious, is within CombatZone.combatRadius (30 units, horizontal) of the car,
 * and the car's owner has no Alive/Unconscious character fighting in a DIFFERENT combat zone. Otherwise it returns
 * at once, which is exactly vanilla's behaviour when the level does not list the group. Every other call
 * (scripted joins such as Drama_m2001 Intro_CarRepaired, CombatManager.MergeCombats) is untouched, and so is the
 * combat-start path (AddLocationToCombatRoutine_Server), which never adds the car's faction.
 *
 * (2) Turn. On the turn owner's machine CombatZone.RpcSelectNextGroup calls
 * InputManager.SelectFirstValidPc(allowCar=true, ..., zone) (call at VA 0x1810BC3C1, return 0x1810BC3C6; re/out/
 * cmb_turn1.c RpcSelectNextGroup) and then publishes EventInfo_CombatTurnStarted, which shows the turn banner and
 * the combat HUD only when the selected character is in that zone (re/out/t20_banner.c:42). Vanilla selects the
 * car only when the selected character is already in the car's fight (re/out/t29_cur.c:606), so a host whose
 * characters are elsewhere got an exploration HUD and no End Turn button (t29 REPORT 4.4). The second hook, on
 * SelectFirstValidPc and filtered to that one call, runs after vanilla's selection on the car owner's machine
 * (the host): when vanilla did not select one of the host's standing characters in this fight or the car, it
 * selects the car exactly like a click on the Kodiak portrait (CarPortraitElement.OnPortraitClick:
 * InputManager.SetSelectedPc(car, true, false, false, false), re/out/t44_kod1.c; vanilla OnMobDied makes the same
 * call when the host's last character in a fight falls) and moves the camera to it with CameraManager.Snap(car,
 * true, false) (the call SetSelectedPc itself makes for gamepads). The banner/HUD event that follows then sees
 * the car selected in this fight. End Turn is the vanilla button (CmdEndCombatTurn with the car, t29-verified).
 *
 * (3) No stall. combat_turnflow's WIPE gate keeps the host's turn while the car stands in this fight, in every player
 * count (t29-D2 was superseded). If the host cannot be handed the turn (it is in the middle of its own turn in another
 * fight: its selected, standing character is in another zone whose current faction is the host), or the car selection
 * does not take, this hook ends the car's turn at once through the End Turn button's own path,
 * LocalPlayerPartyInput.CallCmdEndCombatTurn(car.gameObject) (re/out/t44_endturn2.c), so nobody waits.
 *
 * (4) Fight start (t60-combat-hud, field test 8 item 11). A fight's start path, CombatZone.StartCombat_Server ->
 * AddLocationToCombat_Server -> AddLocationToCombatRoutine_Server (only caller chain, re/xrefs.py), pulls the car in
 * with AddCarToCombat_Server + car.StartCombat_Server when the level lists the instigator's group
 * (re/out/t29_car1.c:239-560), but it adds a faction to factionsInCombat only through a PC that is not Dead. A host
 * whose characters were all dead (or elsewhere) never got a turn, and the Kodiak never got AP (the server gives the car
 * AP only on faction 0's turn: SwitchToNextGroup_Server tail, re/out/cmb_turn1.c). Vanilla in 2P too. The third hook,
 * on AddCarToCombat_Server and filtered to the start-path call (return address 0x180EA87ED), adds the car's faction
 * after vanilla ran, exactly as the start path adds a PC's faction: the list add (RpcAddFactionToCombat's own
 * Contains/Add body, run locally on the server) and CallRpcAddFactionToCombat for the clients. (2) and (3) then
 * apply: the host gets the playable Kodiak turn, or the turn is ended at once.
 *
 * Host-side decisions only; no wire change (vanilla RPCs), not in the protocol fingerprint. A byte, call-site or offset
 * mismatch leaves vanilla and logs; a failed method resolution disables only the part that needs it. */
#include "../core/framework.h"
#include "../core/il2cpp.h"
#include "../game/players.h"
#include "ui_api.h"
#include "combat_phase_api.h"
#include <intrin.h>
#include <stdbool.h>
#include <string.h>
#include <math.h>
#pragma intrinsic(_ReturnAddress)

#define F(t,p,o) (*(t *)((unsigned char *)(p)+(o)))
#define CAR_CALL_RETURN_RVA 0x10AE9CAu    /* after `call AddMobToExistingCombat_Server` at VA 0x1810AE9C5 */
#define SELECT_CALL_RETURN_RVA 0x10BC3C6u /* after `call InputManager$$SelectFirstValidPc` at VA 0x1810BC3C1 */
#define START_CALL_RETURN_RVA 0xEA87EDu   /* after `call CombatZone$$AddCarToCombat_Server` at VA 0x180EA87E8 (start path) */
#define ZONE_FACTIONS 0x98u               /* CombatZone.factionsInCombat (List<Factions>) */
#define ZONE_PCS 0x60u                    /* CombatZone.<pcs>k__BackingField */
#define ZONE_CAR 0x68u                    /* CombatZone.<car>k__BackingField */
#define ZONE_CURRENT 0xB4u                /* CombatZone.currentFaction */
#define MOB_IN_COMBAT 0x84u               /* Mob.inCombat */
#define MOB_ZONE 0x88u                    /* Mob.combatZone */
#define MOB_STATE 0x10Cu                  /* Mob.<mobState>k__BackingField: 0 Alive, 1 Unconscious, 2 Dead, 3 Incapacitated */
#define MOB_FACTION 0x164u                /* Mob.faction */
#define GAME_PCS 0x78u                    /* Game.pcs */
#define GAME_CAR 0x90u                    /* Game.car */
#define INPUT_SELECTED 0x58u              /* InputManager.currentSelectedPc */
#define CAR_JOIN_RADIUS 30.0f             /* CombatZone.combatRadius */

/* Pure rules (combat_policy.c; tested in mod/test/test_combat.c). */
int wl3_combat_car_may_join(int owner_engaged_elsewhere,const int *pc_owner,const float *distance_sq,size_t count,float radius_sq);
int wl3_combat_car_turn_action(int local,int car_owner,int turn,bool car_standing_here,
                               bool selected_is_car,bool selected_own_fighter_here,bool owner_mid_turn_elsewhere);
bool wl3_combat_car_start_needs_faction(bool car_standing_in_zone,int car_faction,bool faction_in_order);
void wl3_combat_join_note(void *zone,void *mob,void *prior,DWORD return_rva); /* combat_join_fix.c */

static wl3_feature combat_car;
static void (*addmob_original)(void *,void *,uint64_t,const MethodInfo *);
static void (*select_original)(void *,bool,bool,bool,bool,bool,void *,const MethodInfo *);
static void (*carstart_original)(void *,void *,const MethodInfo *);
static void *car_call_return,*select_call_return,*start_call_return;
static const MethodInfo *set_selected_m,*snap_m,*end_turn_m,*rpc_add_faction_m,*call_add_faction_m;
static Il2CppClass *local_player_class;
static int turn_ready,start_ready;
static volatile LONG start_bypass; /* local-test A/B switch, set only by the debug-only t60 command */
void wl3_combat_car_start_set_bypass(int on) {InterlockedExchange(&start_bypass,on?1:0);}
int wl3_combat_car_start_bypassed(void) {return start_bypass!=0;}

typedef struct { float x,y,z; } car_v3;
static int position(void *component,car_v3 *out) {
    void *tr=component?wl3_ui_call(component,"get_transform",0,NULL):NULL;
    float *p=tr?(float *)wl3_ui_unbox(wl3_ui_call(tr,"get_position",0,NULL)):NULL;
    if(!p)return 0;
    out->x=p[0];out->y=p[1];out->z=p[2];
    return 1;
}
/* Concrete List<Pc> layout (_items 0x10, _size 0x18, array length 0x18, elements 0x20) is checked in post. */
static int list_pcs(void *list,void **pcs,size_t capacity) {
    void *items;int n;size_t i;
    if(!list)return 0;
    items=F(void *,list,0x10);n=F(int,list,0x18);
    if(!items || n<0 || (size_t)n>F(size_t,items,0x18))return 0;
    for(i=0;i<(size_t)n && i<capacity;++i)pcs[i]=F(void *,items,0x20+i*8);
    return (int)i;
}
static bool fighting(void *mob) {unsigned char s=F(unsigned char,mob,MOB_STATE);return s==0 || s==1;}
static void *game(void) {return wl3_ui_singleton("","Game");}
/* The car's owner has an Alive/Unconscious character (not the car) fighting in a different combat zone. */
static void *owner_other_zone(void *zone,void *car,int owner) {
    void *g=game(),*pcs[64];int n,i;
    if(!g)return NULL;
    n=list_pcs(F(void *,g,GAME_PCS),pcs,64);
    for(i=0;i<n;++i) {
        void *pc=pcs[i],*z;
        if(!pc || pc==car || F(int,pc,MOB_FACTION)!=owner || !fighting(pc) || !F(bool,pc,MOB_IN_COMBAT))continue;
        z=F(void *,pc,MOB_ZONE);
        if(z && z!=zone)return z;
    }
    return NULL;
}
static bool car_may_join(void *zone,void *car,float *nearest,int *nearest_owner,bool *engaged) {
    void *pcs[64];int owners[64];float distance[64];car_v3 c,p;int n,i;
    int owner=F(int,car,MOB_FACTION);
    *nearest=-1.0f;*nearest_owner=-1;*engaged=owner_other_zone(zone,car,owner)!=NULL;
    if(!position(car,&c))return !*engaged; /* cannot measure: keep vanilla unless the owner fights elsewhere */
    n=list_pcs(F(void *,zone,ZONE_PCS),pcs,64);
    for(i=0;i<n;++i) {
        owners[i]=pcs[i]?F(int,pcs[i],MOB_FACTION):-1;distance[i]=-1.0f;
        if(pcs[i] && wl3_is_player_faction(owners[i]) && fighting(pcs[i]) && position(pcs[i],&p)) {
            float dx=p.x-c.x,dz=p.z-c.z;
            distance[i]=dx*dx+dz*dz;
            if(*nearest<0 || distance[i]<*nearest){*nearest=distance[i];*nearest_owner=owners[i];}
        }
    }
    if(*nearest>=0)*nearest=sqrtf(*nearest);
    return wl3_combat_car_may_join(*engaged,owners,distance,(size_t)n,CAR_JOIN_RADIUS*CAR_JOIN_RADIUS)!=0;
}
static void addmob_detour(void *zone,void *mob,uint64_t on_complete,const MethodInfo *m) {
    void *prior=mob?F(void *,mob,MOB_ZONE):NULL;
    if(wl3_feature_active(&combat_car) && _ReturnAddress()==car_call_return && zone && mob && !on_complete) {
        float nearest=-1.0f;int owner=F(int,mob,MOB_FACTION),who=-1;bool engaged=false;
        if(!car_may_join(zone,mob,&nearest,&who,&engaged)) {
            if(engaged)wl3_log("combat_car: vehicle (owner %d) stays out of the fight it was pulled into: its owner is fighting in another fight",owner);
            else if(nearest<0)wl3_log("combat_car: vehicle (owner %d) stays out of the fight it was pulled into: no player's character in that fight",owner);
            else wl3_log("combat_car: vehicle (owner %d) stays out of the fight it was pulled into: nearest player's character in the fight (owner %d) is %.1f units away (limit %.0f)",owner,who,(double)nearest,(double)CAR_JOIN_RADIUS);
            return;
        }
        if(nearest<0)wl3_log("combat_car: vehicle (owner %d) joins the running fight (position unavailable; vanilla kept)",owner);
        else wl3_log("combat_car: vehicle (owner %d) joins the running fight next to a player's character (owner %d, %.1f units)",owner,who,(double)nearest);
    }
    addmob_original(zone,mob,on_complete,m);
    wl3_combat_join_note(zone,mob,prior,wl3_rva_of(_ReturnAddress()));
}
/* End the car's turn through the End Turn button's own path (EndTurnWhenCombatActionIsDone ->
 * LocalPlayerPartyInput.CallCmdEndCombatTurn(selected.gameObject); on the host the command runs locally). */
static int end_car_turn(void *car) {
    void *lp=NULL,*input,*go,*args[1];
    if(!wl3_static_get(local_player_class,"instance",&lp) || !lp)return 0;
    input=wl3_ui_get(lp,"input");go=wl3_ui_call(car,"get_gameObject",0,NULL);
    if(!input || !go)return 0;
    args[0]=go;
    return wl3_ui_invoke_checked(end_turn_m,input,args,NULL);
}
static void car_turn(void *input,void *zone,int turn) {
    void *g=game(),*car=g?F(void *,g,GAME_CAR):NULL,*sel,*sel_zone;
    int local=wl3_local_faction(),owner,action,acting;bool here,sel_car,own_here,mid_turn;
    if(!car || !wl3_ui_alive(car))return;
    owner=F(int,car,MOB_FACTION);
    here=F(void *,zone,ZONE_CAR)==car && F(void *,car,MOB_ZONE)==zone && F(unsigned char,car,MOB_STATE)==0;
    sel=F(void *,input,INPUT_SELECTED);sel_car=sel==car;
    sel_zone=sel && !sel_car?F(void *,sel,MOB_ZONE):NULL;
    own_here=sel && !sel_car && F(int,sel,MOB_FACTION)==local && sel_zone==zone && F(unsigned char,sel,MOB_STATE)==0;
    /* In a shared player phase currentFaction is the phase's leader, not who is acting. */
    acting=sel_zone?wl3_combat_phase_acting(sel_zone,local):-1;
    mid_turn=sel && !sel_car && F(int,sel,MOB_FACTION)==local && F(unsigned char,sel,MOB_STATE)==0 &&
             F(bool,sel,MOB_IN_COMBAT) && sel_zone && sel_zone!=zone && (acting>=0?acting==1:F(int,sel_zone,ZONE_CURRENT)==local);
    action=wl3_combat_car_turn_action(local,owner,turn,here,sel_car,own_here,mid_turn);
    if(action==1) {
        bool yes=true,no=false;void *args[5],*camera;
        args[0]=car;args[1]=&yes;args[2]=&no;args[3]=&no;args[4]=&no;
        if(wl3_ui_invoke_checked(set_selected_m,input,args,NULL) && F(void *,input,INPUT_SELECTED)==car) {
            camera=wl3_ui_singleton("","CameraManager");
            args[0]=car;args[1]=&yes;args[2]=&no;
            if(!camera || !wl3_ui_invoke_checked(snap_m,camera,args,NULL))wl3_log("combat_car: Kodiak turn: camera move failed (car selected)");
            wl3_log("combat_car: host's Kodiak turn with no host character in this fight: the Kodiak is selected and the camera moved to it");
            return;
        }
        wl3_log("combat_car: host's Kodiak turn: the Kodiak could not be selected; ending its turn so nobody waits");
        action=2;
    }
    if(action==2) {
        if(mid_turn)wl3_log("combat_car: host's Kodiak turn while the host is in the middle of its own turn in another fight: ending the Kodiak's turn so nobody waits");
        if(!end_car_turn(car))wl3_log("combat_car: ending the Kodiak's turn failed");
    }
}
static void select_detour(void *input,bool allow_car,bool focus,bool force,bool ending,bool bail,void *zone,const MethodInfo *m) {
    bool mine=turn_ready && wl3_feature_active(&combat_car) && _ReturnAddress()==select_call_return && input && zone && allow_car;
    /* Vanilla's car branch dereferences currentSelectedPc without a null check (re/out/t29_cur.c:592-594, a
     * NullReferenceException that would abort RpcSelectNextGroup before the turn banner/HUD). With nothing
     * selected, hand the Kodiak over first; with the car selected, vanilla then runs normally. */
    if(mine && !F(void *,input,INPUT_SELECTED))car_turn(input,zone,F(int,zone,ZONE_CURRENT));
    select_original(input,allow_car,focus,force,ending,bail,zone,m);
    if(mine)car_turn(input,zone,F(int,zone,ZONE_CURRENT));
}
/* select_detour's hand-over follows RpcSelectNextGroup's selection, which is for currentFaction only; this one is for
 * the turn given. */
void wl3_combat_car_hand_over(void *zone,int turn) {
    void *input=wl3_ui_singleton("","InputManager");
    if(turn_ready && wl3_feature_active(&combat_car) && input && zone)car_turn(input,zone,turn);
}
/* Concrete List<Factions> layout (_items 0x10, _size 0x18, int elements at 0x20) is checked in post. */
static bool faction_in_order(void *zone,int faction) {
    void *list=F(void *,zone,ZONE_FACTIONS),*items;int n,i;
    if(!list)return false;
    items=F(void *,list,0x10);n=F(int,list,0x18);
    if(!items || n<0 || (size_t)n>F(size_t,items,0x18))return false;
    for(i=0;i<n;++i)if(F(int,items,0x20+(size_t)i*4)==faction)return true;
    return false;
}
/* (4) After vanilla's AddCarToCombat_Server on the fight-start path: give the car's owner its turn slot. */
static void carstart_detour(void *zone,void *car,const MethodInfo *m) {
    int owner;bool standing,in_order;void *args[1];
    carstart_original(zone,car,m);
    if(!start_ready || !wl3_feature_active(&combat_car) || _ReturnAddress()!=start_call_return || !zone || !car)return;
    owner=F(int,car,MOB_FACTION);
    standing=F(void *,zone,ZONE_CAR)==car && F(unsigned char,car,MOB_STATE)==0;
    in_order=faction_in_order(zone,owner);
    if(!wl3_combat_car_start_needs_faction(standing,owner,in_order))return;
    if(start_bypass){wl3_log("combat_car: TEST A/B bypass: vehicle (owner %d) in the fight from its start without its owner's turn (vanilla)",owner);return;}
    args[0]=&owner;
    if(!wl3_ui_invoke_checked(rpc_add_faction_m,zone,args,NULL) || !faction_in_order(zone,owner)) {
        wl3_log("combat_car: vehicle (owner %d) in the fight from its start: adding its owner's turn failed; vanilla kept",owner);
        return;
    }
    if(!wl3_ui_invoke_checked(call_add_faction_m,zone,args,NULL))
        wl3_log("combat_car: vehicle (owner %d): the clients' turn-order RPC failed (server order updated)",owner);
    wl3_log("combat_car: vehicle (owner %d) is in the fight from its start and its owner has no character in it yet: the owner's turn is added to the turn order so the vehicle gets its turns",owner);
}
/* hookgen.py 0x10AE3D0 --min 5: mov [rsp+18h],r8; push rsi; push rdi; push r12; sub rsp,70h; cmp byte [rip+2B36290h],0 */
static const unsigned char addmob_expected[]={0x4c,0x89,0x44,0x24,0x18,0x56,0x57,0x41,0x54,0x48,0x83,0xec,0x70,0x80,0x3d,0x90,0x62,0xb3,0x02,0x00};
/* hookgen.py 0xBD5390 --min 5: mov [rsp+10h],dl; push r13; push r15; sub rsp,58h; cmp byte [rip+300C67Ah],0 */
static const unsigned char select_expected[]={0x88,0x54,0x24,0x10,0x41,0x55,0x41,0x57,0x48,0x83,0xec,0x58,0x80,0x3d,0x7a,0xc6};
/* VA 0x1810AE9C0..0x1810AE9CA: mov rcx,rdi; call AddMobToExistingCombat_Server (rel32 -0x5FA = 0x1810AE3D0). */
static const unsigned char car_call_expected[]={0x48,0x8b,0xcf,0xe8,0x06,0xfa,0xff,0xff};
#define CAR_CALL_REL32 4u /* rel32 operand offset in car_call_expected */
/* VA 0x1810BC3BA..0x1810BC3C6: mov dl,1; mov byte [rsp+20h],0; call SelectFirstValidPc (rel32 -> 0x180BD5390). */
static const unsigned char select_call_expected[]={0xb2,0x01,0xc6,0x44,0x24,0x20,0x00,0xe8,0xca,0x8f,0xb1,0xff};
#define SELECT_CALL_REL32 8u
/* hookgen.py 0x10AD770 --min 5 --expect 24 (1 alias): mov [rsp+8],rbx; mov [rsp+10h],rsi; push rdi; sub rsp,30h;
 * mov rdi,rcx; mov [rcx+68h],rdx (zone.car = car); ... */
static const unsigned char carstart_expected[]={0x48,0x89,0x5c,0x24,0x08,0x48,0x89,0x74,0x24,0x10,0x57,0x48,0x83,0xec,0x30,0x48,0x8b,0xf9,0x48,0x89,0x51,0x68,0x48,0x83};
/* VA 0x180EA87DF..0x180EA87ED in <AddLocationToCombatRoutine_Server>d__110.MoveNext: xor r8d,r8d; mov rdx,rdi (car);
 * mov rcx,rbx (zone); call AddCarToCombat_Server (rel32 -> 0x1810AD770). */
static const unsigned char start_call_expected[]={0x45,0x33,0xc0,0x48,0x8b,0xd7,0x48,0x8b,0xcb,0xe8,0x83,0x4f,0x20,0x00};
#define START_CALL_REL32 10u
static const wl3_hook hooks[]={
    {{"combat_car.addmob",0x10AE3D0,addmob_expected,NULL,sizeof(addmob_expected),NULL,0},5,(void *)addmob_detour,&addmob_original},
    {{"combat_car.select",0xBD5390,select_expected,NULL,sizeof(select_expected),NULL,0},6,(void *)select_detour,&select_original},
    {{"combat_car.start",0x10AD770,carstart_expected,NULL,sizeof(carstart_expected),NULL,0},5,(void *)carstart_detour,&carstart_original}
};
static const wl3_offset_check offsets[]={
    {"","CombatZone","factionsInCombat",ZONE_FACTIONS},
    {"","CombatZone","<pcs>k__BackingField",ZONE_PCS},{"","CombatZone","<car>k__BackingField",ZONE_CAR},
    {"","CombatZone","currentFaction",ZONE_CURRENT},{"","Mob","faction",MOB_FACTION},{"","Mob","inCombat",MOB_IN_COMBAT},
    {"","Mob","combatZone",MOB_ZONE},{"","Mob","<mobState>k__BackingField",MOB_STATE},
    {"","Game","car",GAME_CAR},{"","Game","pcs",GAME_PCS},{"","InputManager","currentSelectedPc",INPUT_SELECTED}
};
static int call_site_ok(DWORD return_rva,const unsigned char *expected,size_t length,size_t rel32,DWORD target_rva) {
    const unsigned char *site=(const unsigned char *)wl3_rva(return_rva-(DWORD)length);
    return !memcmp(site,expected,length) && site+length+F(int32_t,site,rel32)==(const unsigned char *)wl3_rva(target_rva);
}
static int post(void) {
    Il2CppClass *zone=wl3_class("","CombatZone"),*game_class=wl3_class("","Game"),*list,*glist;
    const void *(*type)(FieldInfo *)=(const void *(*)(FieldInfo *))wl3_il2cpp_export("il2cpp_field_get_type");
    FieldInfo *(*field)(Il2CppClass *,const char *)=(FieldInfo *(*)(Il2CppClass *,const char *))wl3_il2cpp_export("il2cpp_class_get_field_from_name");
    Il2CppClass *(*from)(const void *)=(Il2CppClass *(*)(const void *))wl3_il2cpp_export("il2cpp_class_from_type");
    if(!zone || !game_class || !type || !field || !from)return 0;
    list=from(type(field(zone,"<pcs>k__BackingField")));glist=from(type(field(game_class,"pcs")));
    if(!list || wl3_field_offset(list,"_items")!=0x10 || wl3_field_offset(list,"_size")!=0x18 ||
       !glist || wl3_field_offset(glist,"_items")!=0x10 || wl3_field_offset(glist,"_size")!=0x18)return 0;
    /* Both filtered call sites must still be exactly the calls this feature reasons about. */
    if(!call_site_ok(CAR_CALL_RETURN_RVA,car_call_expected,sizeof(car_call_expected),CAR_CALL_REL32,0x10AE3D0)) {
        wl3_log("combat_car: car-inclusion call site mismatch; vanilla kept");
        return 0;
    }
    car_call_return=wl3_rva(CAR_CALL_RETURN_RVA);
    /* The turn hand-over is optional on top of the join rule: without it the car still joins, and the host
     * selects it through the Kodiak portrait (t29-verified). */
    set_selected_m=wl3_ui_method_rva(wl3_class("","InputManager"),"SetSelectedPc",0xBD7D80);
    snap_m=wl3_ui_method_rva(wl3_class("","CameraManager"),"Snap",0xFFA250);
    end_turn_m=wl3_ui_method_rva(wl3_class("","LocalPlayerPartyInput"),"CallCmdEndCombatTurn",0xC1DE30);
    local_player_class=wl3_class("","LocalPlayer");
    if(!call_site_ok(SELECT_CALL_RETURN_RVA,select_call_expected,sizeof(select_call_expected),SELECT_CALL_REL32,0xBD5390))
        wl3_log("combat_car: RpcSelectNextGroup selection call site mismatch; Kodiak turn hand-over off");
    else if(!set_selected_m || !snap_m || !end_turn_m || !local_player_class)
        wl3_log("combat_car: Kodiak turn methods unresolved (select=%p snap=%p end=%p); Kodiak turn hand-over off",(void *)set_selected_m,(void *)snap_m,(void *)end_turn_m);
    else {select_call_return=wl3_rva(SELECT_CALL_RETURN_RVA);turn_ready=1;}
    /* (4) Fight start: optional as well; without it vanilla's start path stays as it was. */
    {
        Il2CppClass *flist=from(type(field(zone,"factionsInCombat")));
        rpc_add_faction_m=wl3_ui_method_rva(zone,"RpcAddFactionToCombat",0x10BB3D0);
        call_add_faction_m=wl3_ui_method_rva(zone,"CallRpcAddFactionToCombat",0x10AF900);
        if(!flist || wl3_field_offset(flist,"_items")!=0x10 || wl3_field_offset(flist,"_size")!=0x18)
            wl3_log("combat_car: factionsInCombat layout mismatch; fight-start vehicle turn off");
        else if(!call_site_ok(START_CALL_RETURN_RVA,start_call_expected,sizeof(start_call_expected),START_CALL_REL32,0x10AD770))
            wl3_log("combat_car: fight-start AddCarToCombat_Server call site mismatch; fight-start vehicle turn off");
        else if(!rpc_add_faction_m || !call_add_faction_m)
            wl3_log("combat_car: faction RPC methods unresolved (add=%p call=%p); fight-start vehicle turn off",(void *)rpc_add_faction_m,(void *)call_add_faction_m);
        else {start_call_return=wl3_rva(START_CALL_RETURN_RVA);start_ready=1;}
    }
    wl3_log("combat_car ready: a vehicle joins a running fight within %.0f units of any player's character in it; Kodiak turn hand-over %s; owner's turn for a vehicle in a fight from its start %s",
            (double)CAR_JOIN_RADIUS,turn_ready?"on":"off",start_ready?"on":"off");
    return 1;
}
static const char *const deps[]={"ui_api"};
static wl3_feature combat_car={"combat_car",0,NULL,0,hooks,WL3_COUNT(hooks),offsets,WL3_COUNT(offsets),post,deps,WL3_COUNT(deps),0,0};
WL3_REGISTER(combat_car);
