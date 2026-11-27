/* combat_turnlog: lines that show why a player's combat turn ended, and the gate on the End Turn entry. MaxPlayers 2
 * and 3 (flags 0), every peer. No message, so no protocol change.
 *
 * - reload: AIAction_Reload.IsComplete (0xEB99F0) returned true for a player-faction mob. The reload's AP is charged
 *   inside that call on this peer, so the line shows this peer's charge (ap=before->after, next to the reload's cost).
 *   repeat=1 marks a completion that started with reloadComplete already set, for an action address that completed
 *   shortly before, i.e. a second charge.
 * - end-call: LocalPlayerPartyInput.CallCmdEndCombatTurn (0xC1DE30) entry on the requesting peer, with the caller
 *   named from the return address. The hook is also that entry's one gate (wl3_combat_turnlog_set_end_call_gate): a
 *   call the gate keeps doesn't run, and its line says held=1.
 * - request (host): one CombatZone.EndPlayersTurn_Server request (wl3_combat_turnlog_request), named by its source:
 *   host-cmd (the host's own End Turn), guest-cmd (a guest's End Turn command) or downed (RemoveMobFromCombat_Server:
 *   the faction's last PC left the fight). outcome=withheld with a reason means EndPlayersTurn_Server wasn't called.
 * The reload's charge runs Pc.RemoveActionPoints, which can end the turn (Auto End Turn at Zero AP) from inside
 * IsComplete, so end-call and request lines written during it carry during_reload=1 and come before its reload line.
 * Features that set playerRequestedEndTurn themselves write their own line. Apart from the gate, no game field is
 * written and every original runs exactly once with its own arguments. */
#include "../core/il2cpp.h"
#include "../game/players.h"
#include "ui_api.h"
#include "combat_turnlog_logic.h"
#include "combat_turnlog_api.h"
#include <intrin.h>
#include <stdio.h>
#pragma intrinsic(_ReturnAddress)

#define F(t,p,o) (*(t *)((unsigned char *)(p)+(o)))
#define ACTION_MOB 0x10u
#define ACTION_LUCKY 0x38u
#define RELOAD_COMPLETE 0x41u
#define RELOAD_START_AMMO 0x44u
#define RELOAD_START_TIME 0x48u
/* -1 from the constructor until IsComplete sees the magazine change (or 3 s pass); still -1 at completion when Init
 * completed the action at once (CanReload false), which charges the AP without a reload. */
#define RELOAD_FINISH_START 0x50u
#define MOB_IN_COMBAT 0x84u
#define MOB_ZONE 0x88u
#define MOB_EQUIPMENT 0xB8u
#define MOB_STATE 0x10Cu
#define MOB_AP 0x110u
#define MOB_ACTION_STATE 0x120u
#define MOB_FACTION 0x164u
#define EQUIPMENT_WEAPON 0x38u
#define WEAPON_AMMO 0xB8u
#define ZONE_PCS 0x60u
#define ZONE_CURRENT 0xB4u
#define ZONE_REQUESTED 0xD0u
#define PCS_LISTED 6

typedef bool (*complete_fn)(void *,const MethodInfo *);
typedef void (*call_fn)(void *,void *,const MethodInfo *);
static wl3_feature combat_turnlog;
static complete_fn complete_original;
static call_fn call_original;
static const MethodInfo *netid_method,*out_of_ap_method,*reload_cost_method;
static Il2CppClass *pc_class,*ranged_class;
static Il2CppClass *(*class_of)(Il2CppObject *);
static bool (*assignable)(Il2CppClass *,Il2CppClass *);
static void *in_reload;
static wl3_turnlog_rate reload_rate,call_rate,request_rate;
static wl3_turnlog_recent recent_reloads;

/* The getters only read (get_netId caches its NetworkIdentity) but can throw, so they go through the
 * exception-checked invoke. */
static void *read_value(const MethodInfo *method,void *object) {
    void *boxed=NULL;
    if(!object || !method || !wl3_ui_invoke_checked(method,object,NULL,&boxed) || !boxed)return NULL;
    return wl3_ui_unbox(boxed);
}
static uint32_t netid(void *mob) {
    uint32_t *value=(uint32_t *)read_value(netid_method,mob);
    return value?*value:0u;
}
static bool is_a(void *object,Il2CppClass *klass) {
    return object && klass && class_of && assignable && assignable(klass,class_of((Il2CppObject *)object));
}
static int turn_of(void *mob) {
    void *zone=F(void *,mob,MOB_ZONE);
    return zone?F(int,zone,ZONE_CURRENT):-1;
}
static int ammo_loaded(void *mob) {
    void *equipment=F(void *,mob,MOB_EQUIPMENT),*weapon=equipment?F(void *,equipment,EQUIPMENT_WEAPON):NULL;
    return is_a(weapon,ranged_class)?F(int,weapon,WEAPON_AMMO):-1;
}
static void describe_return(char *out,size_t size,DWORD rva) {
    if(rva)snprintf(out,size,"GA+0x%X",(unsigned)rva);
    else snprintf(out,size,"outside");
}
static const char *reload_token(void){return in_reload?" during_reload=1":"";}
static bool admit(wl3_turnlog_rate *rate,const char *kind,unsigned *dropped) {
    wl3_turnlog_verdict verdict=wl3_turnlog_rate_take(rate,GetTickCount64(),dropped);
    if(verdict==WL3_TURNLOG_WRITE_LAST)
        wl3_log("turn_log %s: %u lines written, the limit; later %s lines are dropped",kind,WL3_TURNLOG_TOTAL,kind);
    return verdict!=WL3_TURNLOG_DROP;
}

static void log_reload(void *action,void *mob,int ap_before,bool repeat) {
    unsigned dropped;
    bool instant=F(float,action,RELOAD_FINISH_START)<0.0f;
    int *boxed_cost,cost;
    if(!admit(&reload_rate,"reload",&dropped))return;
    boxed_cost=(int *)read_value(reload_cost_method,mob);cost=boxed_cost?*boxed_cost:-1;
    wl3_log("turn_log reload net=%u owner=%d local=%d turn=%d action=%p ap=%d->%d cost=%d ammo=%d->%d wait=%.2f lucky=%d combat=%d repeat=%d dropped=%u",
        netid(mob),F(int,mob,MOB_FACTION),wl3_local_faction(),turn_of(mob),action,ap_before,F(int,mob,MOB_AP),cost,
        instant?-1:F(int,action,RELOAD_START_AMMO),ammo_loaded(mob),
        instant?-1.0:(double)(F(float,action,RELOAD_FINISH_START)-F(float,action,RELOAD_START_TIME)),
        F(bool,action,ACTION_LUCKY),F(bool,mob,MOB_IN_COMBAT),repeat,dropped);
}
static bool complete_detour(void *action,const MethodInfo *m) {
    void *mob=wl3_feature_active(&combat_turnlog) && action?F(void *,action,ACTION_MOB):NULL;
    int ap_before=mob?F(int,mob,MOB_AP):0;
    bool complete_on_entry=mob && F(bool,action,RELOAD_COMPLETE),done=false;
    void *outer=in_reload;
    in_reload=action;
    __try { done=complete_original(action,m); } __finally { in_reload=outer; }
    if(done && mob && wl3_is_player_faction(F(int,mob,MOB_FACTION)))
        log_reload(action,mob,ap_before,wl3_turnlog_repeat(&recent_reloads,(uintptr_t)action,complete_on_entry,GetTickCount64()));
    return done;
}

static void log_end_call(void *mob_object,DWORD caller,bool held) {
    unsigned dropped;void *mob,*value;int all_out=-1;char ret[32];
    const char *site;
    if(!admit(&call_rate,"end-call",&dropped))return;
    site=wl3_turnlog_site_name(wl3_turnlog_call_site(caller));
    describe_return(ret,sizeof(ret),caller);
    mob=mob_object?wl3_ui_component(mob_object,"","Mob"):NULL;
    if(!mob) {
        wl3_log("turn_log end-call site=%s ret=%s mob=none local=%d dropped=%u%s%s",site,ret,wl3_local_faction(),dropped,reload_token(),held?" held=1":"");
        return;
    }
    if(is_a(mob,pc_class) && (value=read_value(out_of_ap_method,mob))!=NULL)all_out=*(bool *)value;
    wl3_log("turn_log end-call site=%s ret=%s net=%u owner=%d local=%d turn=%d ap=%d allOut=%d state=%d mobState=%u dropped=%u%s%s",
        site,ret,netid(mob),F(int,mob,MOB_FACTION),wl3_local_faction(),turn_of(mob),F(int,mob,MOB_AP),all_out,
        F(int,mob,MOB_ACTION_STATE),(unsigned)F(unsigned char,mob,MOB_STATE),dropped,reload_token(),held?" held=1":"");
}
static wl3_combat_turnlog_end_call_gate end_call_gate;
void wl3_combat_turnlog_set_end_call_gate(wl3_combat_turnlog_end_call_gate gate){end_call_gate=gate;}
static void call_detour(void *input,void *mob_object,const MethodInfo *m) {
    if(wl3_feature_active(&combat_turnlog)) {
        DWORD caller=wl3_rva_of(_ReturnAddress());
        bool held=end_call_gate && end_call_gate(input,mob_object,wl3_turnlog_call_site(caller)==WL3_TURNLOG_SITE_AUTO);
        log_end_call(mob_object,caller,held);
        if(held)return;
    }
    call_original(input,mob_object,m);
}

/* List<Pc> _items/_size are checked in post; 0x18/0x20 are the il2cpp array header. */
static void faction_pcs(void *zone,int faction,char *out,size_t size) {
    void *list=F(void *,zone,ZONE_PCS),*items=list?F(void *,list,0x10):NULL;
    int n=list?F(int,list,0x18):0,listed=0;size_t used=0;
    out[0]='-';out[1]=0;
    if(!items || n<0 || (size_t)n>F(size_t,items,0x18))return;
    for(int i=0;i<n && listed<PCS_LISTED;++i) {
        void *pc=F(void *,items,0x20+(size_t)i*8);
        int written;
        if(!pc || F(int,pc,MOB_FACTION)!=faction)continue;
        written=snprintf(out+used,size-used,"%s%u:%d",listed?",":"",netid(pc),F(int,pc,MOB_AP));
        if(written<0 || (size_t)written>=size-used)break;
        used+=(size_t)written;++listed;
    }
    if(!listed){out[0]='-';out[1]=0;}
}
static void log_request(const char *source,void *zone,int faction,int current,bool requested_before,const char *withheld_reason,bool phase_member) {
    unsigned dropped;bool requested;char pcs[160];
    if(!admit(&request_rate,"request",&dropped))return;
    requested=F(bool,zone,ZONE_REQUESTED);
    faction_pcs(zone,faction,pcs,sizeof(pcs));
    wl3_log("turn_log request source=%s faction=%d turn=%d outcome=%s%s%s requested=%d->%d local=%d pcs=%s dropped=%u%s",
        source,faction,current,
        withheld_reason?"withheld":wl3_turnlog_outcome_name(wl3_turnlog_request_outcome(faction,current,requested,phase_member)),
        withheld_reason?" reason=":"",withheld_reason?withheld_reason:"",
        requested_before,requested,wl3_local_faction(),pcs,dropped,reload_token());
}
void wl3_combat_turnlog_request(const char *source,void *zone,int faction,int current_before,bool requested_before,const char *withheld_reason,bool phase_member) {
    if(wl3_feature_active(&combat_turnlog) && zone)log_request(source,zone,faction,current_before,requested_before,withheld_reason,phase_member);
}

static const unsigned char complete_expected[]={0x40,0x53,0x48,0x83,0xec,0x20,0x80,0x3d,0xf9,0x98,0xd2,0x02,0x00,0x48,0x8b,0xd9,0x75,0x12,0x8b,0x0d,0xf0,0x78,0x61,0x02,0xe8,0xe3,0x76,0x43,0xff,0xc6,0x05,0xe2};
static const unsigned char call_expected[]={0x48,0x89,0x74,0x24,0x10,0x57,0x48,0x83,0xec,0x30,0x80,0x3d,0x88,0x3f,0xfc,0x02,0x00,0x48,0x8b,0xf2,0x48,0x8b,0xf9,0x75,0x12,0x8b,0x0d,0xa1,0xc0,0x7f,0x02,0xe8};
static const wl3_hook hooks[]={
    {{"combat_turnlog.reload_complete",0xEB99F0,complete_expected,NULL,sizeof(complete_expected),NULL,0},6,(void *)complete_detour,&complete_original},
    {{"combat_turnlog.end_call",0xC1DE30,call_expected,NULL,sizeof(call_expected),NULL,0},5,(void *)call_detour,&call_original}
};
static const wl3_offset_check offsets[]={
    {"","AIAction","mob",ACTION_MOB},{"","AIAction","isLuckyAction",ACTION_LUCKY},
    {"","AIAction_Reload","reloadComplete",RELOAD_COMPLETE},{"","AIAction_Reload","startAmmoCount",RELOAD_START_AMMO},{"","AIAction_Reload","startTime",RELOAD_START_TIME},
    {"","AIAction_Reload","finishStartTime",RELOAD_FINISH_START},
    {"","Mob","inCombat",MOB_IN_COMBAT},{"","Mob","combatZone",MOB_ZONE},{"","Mob","equipment",MOB_EQUIPMENT},
    {"","Mob","<mobState>k__BackingField",MOB_STATE},{"","Mob","actionPoints",MOB_AP},
    {"","Mob","combatActionState",MOB_ACTION_STATE},{"","Mob","faction",MOB_FACTION},
    {"","Equipment","weaponInstance",EQUIPMENT_WEAPON},{"","ItemInstance_WeaponRanged","ammoLoaded",WEAPON_AMMO},
    {"","CombatZone","<pcs>k__BackingField",ZONE_PCS},{"","CombatZone","currentFaction",ZONE_CURRENT},
    {"","CombatZone","playerRequestedEndTurn",ZONE_REQUESTED}
};
static int post(void) {
    Il2CppClass *zone=wl3_class("","CombatZone"),*list;
    const void *(*type)(FieldInfo *)=(const void *(*)(FieldInfo *))wl3_il2cpp_export("il2cpp_field_get_type");
    FieldInfo *(*field)(Il2CppClass *,const char *)=(FieldInfo *(*)(Il2CppClass *,const char *))wl3_il2cpp_export("il2cpp_class_get_field_from_name");
    Il2CppClass *(*from)(const void *)=(Il2CppClass *(*)(const void *))wl3_il2cpp_export("il2cpp_class_from_type");
    FieldInfo *pcs;
    class_of=(Il2CppClass *(*)(Il2CppObject *))wl3_il2cpp_export("il2cpp_object_get_class");
    assignable=(bool (*)(Il2CppClass *,Il2CppClass *))wl3_il2cpp_export("il2cpp_class_is_assignable_from");
    pc_class=wl3_class("","Pc");ranged_class=wl3_class("","ItemInstance_WeaponRanged");
    if(!zone || !type || !field || !from || !class_of || !assignable || !pc_class || !ranged_class) {
        wl3_log("combat_turnlog post_init FAIL: classes or exports");return 0;
    }
    pcs=field(zone,"<pcs>k__BackingField");list=pcs?from(type(pcs)):NULL;
    if(!list || wl3_field_offset(list,"_items")!=0x10 || wl3_field_offset(list,"_size")!=0x18) {
        wl3_log("combat_turnlog post_init FAIL: CombatZone.pcs layout");return 0;
    }
    netid_method=wl3_method(wl3_class("UnityEngine.Networking","NetworkBehaviour"),"get_netId",0);
    out_of_ap_method=wl3_ui_method_rva(pc_class,"AreAllLocalCharactersOutOfAP",0x7E92D0);
    reload_cost_method=wl3_ui_method_rva(wl3_class("","Mob"),"GetActionPointsToReload",0x81F200);
    if(!netid_method || !wl3_method_pointer(netid_method) || !out_of_ap_method || !reload_cost_method) {
        wl3_log("combat_turnlog post_init FAIL: method binding");return 0;
    }
    wl3_log("turn_log ready: reload completions, end-turn calls by caller, host end-turn requests by source; the end-call entry carries the End Turn gate; per kind a %u-line burst, one line per %u ms after it, at most %u lines",
            WL3_TURNLOG_BURST,WL3_TURNLOG_REFILL_MS,WL3_TURNLOG_TOTAL);
    return 1;
}
static const char *const deps[]={"ui_api"};
static wl3_feature combat_turnlog={"combat_turnlog",0,NULL,0,hooks,WL3_COUNT(hooks),offsets,WL3_COUNT(offsets),post,deps,WL3_COUNT(deps),0,0};
WL3_REGISTER(combat_turnlog);
