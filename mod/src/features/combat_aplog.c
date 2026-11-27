/* t53-zero-ap: read-only AP/turn diagnostics, MaxPlayers 2 and 3. Never grants AP,
 * changes initiative/merge state, invokes turn-start twice, or hooks UNET readers.
 * Evidence: re/out/t40_movefx12.c; cmb_turn1.c:1586-1730;
 * re/out/t53-zero-ap_{start,join}.c. Every original runs exactly once.
 * Server turn-start decides AP; RpcStartCombatTurn distributes it independently
 * of ownership. RpcSelectNextGroup selects the seat/UI and does not grant AP.
 * Mob+190 deliberately suppresses AP after failed initiative; Mob+1bc deliberately
 * carries AP over a merge. Both need recording BEFORE the original consumes them. */
#include "../core/il2cpp.h"
#include "../game/players.h"
#include "combat_endlog_api.h"
#include "ui_api.h"
#include <stdint.h>

#define F(t,p,o) (*(t *)((unsigned char *)(p)+(o)))
#define APLOG_LIMIT 10000u
static wl3_feature combat_aplog;
static unsigned lines;
static const MethodInfo *netid_method;
static void (*start_original)(void *,void *,void *,uint64_t,const MethodInfo *);
static void (*server_original)(void *,int,const MethodInfo *);
static void (*rpc_original)(void *,int,int,const MethodInfo *);
static void (*merge_original)(void *,void *,const MethodInfo *);

static bool player(void *mob) {
    return mob && wl3_is_player_faction(F(int,mob,0x164));
}
/* t60 (t56 review R3): NetworkBehaviour.get_netId caches GetComponent<NetworkIdentity>() and can throw; call it through
 * the exception-checked invoke so a diagnostic can never raise inside a hooked game method. */
static uint32_t netid(void *mob) {
    void *boxed=NULL,*value;
    if(!mob || !netid_method || !wl3_ui_invoke_checked(netid_method,mob,NULL,&boxed) || !boxed)return 0u;
    value=wl3_ui_unbox(boxed);
    return value?*(uint32_t *)value:0u;
}
static void snapshot(const char *event,void *mob,void *zone,int round,int supplied) {
    void *stats;
    if(!player(mob) || lines>=APLOG_LIMIT)return;
    stats=F(void *,mob,0xb0);++lines;
    wl3_log("combat_ap %s net=%u owner=%d local=%d zone=%p round=%d turn=%d first=%d npcFirst=%d initiative=%d ap=%d supplied=%d turnAP=%d maxAP=%d prepared=%d spentOOC=%d noAP=%d merged=%d state=%d mobState=%u inCombat=%d square=%d",
        event,netid(mob),F(int,mob,0x164),wl3_local_faction(),zone,round,
        zone?F(int,zone,0xb4):-1,zone?F(bool,zone,0x4c):false,
        zone?F(bool,zone,0x48):false,zone?F(bool,zone,0x49):false,
        F(int,mob,0x110),supplied,stats?F(int,stats,0x80):-1,stats?F(int,stats,0x7c):-1,
        F(int,mob,0x114),F(int,mob,0x11c),F(bool,mob,0x190),F(bool,mob,0x1bc),
        F(int,mob,0x120),(unsigned)F(unsigned char,mob,0x10c),F(bool,mob,0x84),F(void *,mob,0x128)!=NULL);
}
static int round_of(void *zone) {return zone?F(int,zone,0xd4):-1;}
static void start_detour(void *mob,void *zone,void *node,uint64_t ticket,const MethodInfo *m) {
    if(wl3_feature_active(&combat_aplog))snapshot("join",mob,zone,round_of(zone),-1);
    start_original(mob,zone,node,ticket,m);
}
static void server_detour(void *mob,int round,const MethodInfo *m) {
    bool log=wl3_feature_active(&combat_aplog) && player(mob);
    wl3_cel_server_turn_start(mob,round);
    if(log)snapshot("server-before",mob,F(void *,mob,0x88),round,-1);
    server_original(mob,round,m);
    if(log)snapshot("server-after",mob,F(void *,mob,0x88),round,-1);
}
static void rpc_detour(void *mob,int supplied,int round,const MethodInfo *m) {
    bool log=wl3_feature_active(&combat_aplog) && player(mob);
    if(log)snapshot("rpc-before",mob,F(void *,mob,0x88),round,supplied);
    rpc_original(mob,supplied,round,m);
    if(log)snapshot("rpc-after",mob,F(void *,mob,0x88),round,supplied);
}
/* t60: the CombatZone.RpcSelectNextGroup entry hook (RVA 0x10BC130) now belongs to combat_hud (it also repaints a
 * spectator's turn banner there). combat_hud calls this after the original ran exactly once; the log lines and their
 * format are unchanged. */
void wl3_combat_aplog_group(void *zone,int incoming,bool first) {
    if(wl3_feature_active(&combat_aplog) && zone && lines<APLOG_LIMIT) {
        void *list=F(void *,zone,0x60),*array=NULL;int n=0;
        if(list){array=F(void *,list,0x10);n=F(int,list,0x18);}
        ++lines;
        wl3_log("combat_ap group zone=%p local=%d incoming=%d applied=%d round=%d isFirst=%d pcs=%d",
            zone,wl3_local_faction(),incoming,F(int,zone,0xb4),round_of(zone),first,n);
        /* Checked List<Pc> layout, bounded reads; malformed diagnostics never
         * iterate or change the game's list. The original already ran. */
        if(array && n>=0 && n<=64 && (size_t)n<=F(size_t,array,0x18))
            for(int i=0;i<n;++i)
                snapshot("group-pc",F(void *,array,0x20+(size_t)i*8),zone,round_of(zone),-1);
    }
}
static void merge_detour(void *mob,void *event,const MethodInfo *m) {
    bool log=wl3_feature_active(&combat_aplog) && player(mob) && event && lines<APLOG_LIMIT;
    if(log) {
        ++lines;
        wl3_log("combat_ap merge net=%u owner=%d local=%d current=%d oldCurrent=%d beforeMerged=%d",
            netid(mob),F(int,mob,0x164),wl3_local_faction(),F(int,event,0x18),F(int,event,0x1c),F(bool,mob,0x1bc));
    }
    merge_original(mob,event,m);
    if(log)snapshot("merge-after",mob,F(void *,mob,0x88),round_of(F(void *,mob,0x88)),-1);
}

/* hookgen.py --expect 32; exact windows, 5/5/5/7 stolen bytes, no relocation fixups. The RpcSelectNextGroup group hook
 * (6 stolen) moved to combat_hud.c in t60 (wl3_combat_aplog_group). */
static const unsigned char start_expected[]={0x48,0x89,0x5c,0x24,0x08,0x48,0x89,0x6c,0x24,0x10,0x48,0x89,0x74,0x24,0x18,0x57,0x48,0x83,0xec,0x20,0x48,0x8b,0xf1,0x49,0x8b,0xe9,0x48,0x81,0xc1,0x88,0x00,0x00};
static const unsigned char server_expected[]={0x48,0x89,0x74,0x24,0x18,0x57,0x48,0x83,0xec,0x30,0x80,0x3d,0xa2,0x54,0x35,0x03,0x00,0x8b,0xf2,0x48,0x8b,0xf9,0x75,0x12,0x8b,0x0d,0x4a,0xb8,0xca,0x02,0xe8,0xcd};
static const unsigned char rpc_expected[]={0x48,0x89,0x5c,0x24,0x08,0x48,0x89,0x74,0x24,0x10,0x57,0x48,0x83,0xec,0x20,0x8b,0xfa,0x41,0x8b,0xf0,0x33,0xd2,0x48,0x8b,0xd9,0xe8,0x62,0x0a,0x53,0x01,0x84,0xc0};
static const unsigned char merge_expected[]={0x48,0x83,0xec,0x28,0x48,0x85,0xd2,0x74,0x17,0x8b,0x81,0x64,0x01,0x00,0x00,0x39,0x42,0x18,0x74,0x07,0xc6,0x81,0xbc,0x01,0x00,0x00,0x01,0x48,0x83,0xc4,0x28,0xc3};
static const wl3_hook hooks[]={
    {{"combat_aplog.start",0x832160,start_expected,NULL,sizeof(start_expected),NULL,0},5,(void *)start_detour,&start_original},
    {{"combat_aplog.server",0x831A00,server_expected,NULL,sizeof(server_expected),NULL,0},5,(void *)server_detour,&server_original},
    {{"combat_aplog.rpc",0x82F420,rpc_expected,NULL,sizeof(rpc_expected),NULL,0},5,(void *)rpc_detour,&rpc_original},
    {{"combat_aplog.merge",0x7F51A0,merge_expected,NULL,sizeof(merge_expected),NULL,0},7,(void *)merge_detour,&merge_original}
};
static const wl3_offset_check offsets[]={
    {"","Mob","faction",0x164},{"","Mob","combatZone",0x88},{"","Mob","stats",0xb0},
    {"","Mob","actionPoints",0x110},{"","Mob","preparedActionPoints",0x114},{"","Mob","apSpentOutOfCombat",0x11c},
    {"","Mob","shouldHaveNoAPOnTurnStart",0x190},{"","Mob","combatMerged",0x1bc},
    {"","Mob","combatActionState",0x120},{"","Mob","<mobState>k__BackingField",0x10c},
    {"","Mob","inCombat",0x84},{"","Mob","currentSquare",0x128},
    {"","Stats","turnActionPoints",0x80},{"","Stats","maxActionPoints",0x7c},
    {"","CombatZone","currentFaction",0xb4},{"","CombatZone","round",0xd4},
    {"","CombatZone","firstRoundStarted",0x4c},{"","CombatZone","npcsGoFirstInCombat",0x48},
    {"","CombatZone","pcHasInitiative",0x49},{"","CombatZone","<pcs>k__BackingField",0x60},
    {"","GlobalEventInfo_CombatMerge","CurrentFaction",0x18},
    {"","GlobalEventInfo_CombatMerge","CurrentFactionInOldCombat",0x1c}
};
static int post(void) {
    Il2CppClass *pc=wl3_class("","Pc");
    const void *(*type)(FieldInfo *)=(const void *(*)(FieldInfo *))wl3_il2cpp_export("il2cpp_field_get_type");
    FieldInfo *(*field)(Il2CppClass *,const char *)=(FieldInfo *(*)(Il2CppClass *,const char *))wl3_il2cpp_export("il2cpp_class_get_field_from_name");
    Il2CppClass *(*from)(const void *)=(Il2CppClass *(*)(const void *))wl3_il2cpp_export("il2cpp_class_from_type");
    Il2CppClass *list;FieldInfo *pcs;
    if(!pc || !type || !field || !from)return 0;
    pcs=field(wl3_class("","CombatZone"),"<pcs>k__BackingField");
    if(!pcs)return 0;
    list=from(type(pcs));
    if(!list || wl3_field_offset(list,"_items")!=0x10 || wl3_field_offset(list,"_size")!=0x18)return 0;
    netid_method=wl3_method(wl3_class("UnityEngine.Networking","NetworkBehaviour"),"get_netId",0);
    if(!netid_method || !wl3_method_pointer(netid_method))return 0;
    wl3_log("combat_ap log ready: server turn AP inputs/result, AP RPCs, joins, merges and per-peer group snapshots; read-only, limit %u lines",APLOG_LIMIT);
    return 1;
}
static const char *const deps[]={"ui_api"};
static wl3_feature combat_aplog={"combat_aplog",0,NULL,0,hooks,WL3_COUNT(hooks),offsets,WL3_COUNT(offsets),post,deps,WL3_COUNT(deps),0,0};
WL3_REGISTER(combat_aplog);
