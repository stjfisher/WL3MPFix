/* combat_deathturn: one turn switch when the faction whose turn it is loses its last character with AP. MaxPlayers 2
 * and 3 and single player (flags 0). It only acts on the server (OnMobDied returns at once on a client), and nothing
 * new goes on the wire.
 *
 * Base game, for such a death in the faction's own turn:
 * - Pc.Die_Server -> CombatZone.RemoveMobFromCombat_Server calls EndPlayersTurn_Server, which sets
 *   playerRequestedEndTurn, when no character of the faction is left in zone.pcs (for a host character, only once the
 *   zone's Kodiak is dead or absent);
 * - CombatZone.OnMobDied (EventInfo_MobDied, from the RpcDie the host's own client runs) calls SwitchToNextGroup_Server
 *   itself when no character of the faction in zone.pcs still stands with AP (on the host's turn, only if the zone's
 *   Kodiak can't act; otherwise it selects the Kodiak).
 * The turn loop (CombatZone.<RunCombat_Server>d__146.MoveNext) then switches again when it had already left its wait
 * on the flag, or when OnMobDied's switch hands a host turn to a guest (which ends the loop's wait as well). The second
 * switch skips the faction OnMobDied had just started.
 *
 * Fix: OnMobDied's call (VA 0x1810B982B) comes here, and when active it sets playerRequestedEndTurn instead, so only the
 * turn loop switches. In CombatZone that flag is read only by the loop's player-turn wait, which ends on it, and it is
 * cleared at the wait's exit and on entry to SwitchToNextGroup_Server; OnMobDied returns before this call once the
 * turn has moved on (the dead character's faction is no longer currentFaction). So whichever of the two runs first, the
 * turn changes once, and the faction's allied NPCs (turrets) still get their phase before it, as after an End Turn.
 * EndPlayersTurn_Server is not called here: when RemoveMobFromCombat_Server has already called it, a second call would
 * tick the faction's downed characters' bleed-out again. In a shared player phase the faction is the phase's leader,
 * and the death ends only the leader's part (combat_phase sets the flag once every member has ended). Inactive, or the
 * site not found: the original call. */
#include "../core/framework.h"
#include "../core/il2cpp.h"
#include "combat_deathturn_logic.h"
#include "combat_phase_api.h"
#include <stdbool.h>

#define F(t,p,o) (*(t *)((unsigned char *)(p)+(o)))
#define SWITCH_RVA 0x10BD7D0u
#define ZONE_PCS 0x60u
#define ZONE_ALLY_PHASE 0x78u
#define ZONE_CURRENT 0xB4u
#define ZONE_REQUESTED 0xD0u
#define ZONE_ROUND 0xD4u
#define MOB_STATE 0x10Cu
#define MOB_FACTION 0x164u

typedef void (*switch_fn)(void *,const MethodInfo *);
static wl3_feature combat_deathturn;
static bool pcs_layout_ok;
static unsigned lines_written;

/* OnMobDied found no character of the faction in zone.pcs standing with AP, so the standing ones counted here have none
 * left. */
static int standing_without_ap(void *zone,int faction) {
    void *list=F(void *,zone,ZONE_PCS),*items=list?F(void *,list,0x10):NULL;
    int n=list?F(int,list,0x18):0,count=0;
    if(!pcs_layout_ok || !items || n<0 || (size_t)n>F(size_t,items,0x18))return -1;
    for(int i=0;i<n;++i) {
        void *pc=F(void *,items,0x20+(size_t)i*8);
        if(pc && F(int,pc,MOB_FACTION)==faction && F(unsigned char,pc,MOB_STATE)==0)++count;
    }
    return count;
}
static void log_request(void *zone,bool requested_before) {
    wl3_deathturn_log_verdict verdict=wl3_deathturn_log_admit(lines_written);
    int faction=F(int,zone,ZONE_CURRENT);
    if(verdict==WL3_DEATHTURN_LOG_DROP)return;
    ++lines_written;
    wl3_log("combat_deathturn: faction %d has no character left standing with AP in its own turn (zone=%p round=%d standing=%d); the turn loop ends the turn once (already requested=%d, allies acting=%d)",
            faction,zone,F(int,zone,ZONE_ROUND),standing_without_ap(zone,faction),requested_before,F(bool,zone,ZONE_ALLY_PHASE));
    if(verdict==WL3_DEATHTURN_LOG_WRITE_LAST)
        wl3_log("combat_deathturn: %u lines written, the limit; later ones are dropped",WL3_DEATHTURN_LOG_LIMIT);
}
static void ask_turn_loop(void *zone) {
    bool requested_before=F(bool,zone,ZONE_REQUESTED);
    F(bool,zone,ZONE_REQUESTED)=true;
    log_request(zone,requested_before);
}
static void death_switch(void *zone,const MethodInfo *m) {
    switch(wl3_deathturn_decide(wl3_feature_active(&combat_deathturn)!=0,wl3_combat_phase_runs(zone))) {
    case WL3_DEATHTURN_SWITCH_NOW:((switch_fn)wl3_rva(SWITCH_RVA))(zone,m);return;
    case WL3_DEATHTURN_ASK_TURN_LOOP:ask_turn_loop(zone);return;
    case WL3_DEATHTURN_MEMBER_ENDED:if(!wl3_combat_phase_leader_death(zone))ask_turn_loop(zone);return;
    }
}

/* VA 0x1810B9821..0x1810B9837 in OnMobDied: test bpl,bpl (a faction character stands with AP); jne epilogue;
 * xor edx,edx; mov rcx,rdi (the zone); call SwitchToNextGroup_Server; jmp epilogue; call (throw helper). */
static const unsigned char site_expected[]={0x40,0x84,0xed,0x75,0xe6,0x33,0xd2,0x48,0x8b,0xcf,0xe8,0xa0,0x3f,0x00,0x00,0xeb,0xda,0xe8,0x39,0x7a,0x23,0xff};
static const wl3_fixup site_fixups[]={{11,15,WL3_REL32}};
static const wl3_patch patches[]={
    {{"combat_deathturn.on_mob_died_switch",0x10B9821,site_expected,NULL,sizeof(site_expected),site_fixups,WL3_COUNT(site_fixups)},10,5,WL3_CALL,NULL,0,(void *)death_switch}
};
static const wl3_offset_check offsets[]={
    {"","CombatZone","<pcs>k__BackingField",ZONE_PCS},{"","CombatZone","<isPlayerNPCTurn>k__BackingField",ZONE_ALLY_PHASE},
    {"","CombatZone","currentFaction",ZONE_CURRENT},{"","CombatZone","playerRequestedEndTurn",ZONE_REQUESTED},
    {"","CombatZone","round",ZONE_ROUND},
    {"","Mob","<mobState>k__BackingField",MOB_STATE},{"","Mob","faction",MOB_FACTION}
};
static int post(void) {
    Il2CppClass *zone=wl3_class("","CombatZone"),*list=NULL;
    const MethodInfo *switch_method=zone?wl3_method(zone,"SwitchToNextGroup_Server",0):NULL;
    FieldInfo *(*field)(Il2CppClass *,const char *)=(FieldInfo *(*)(Il2CppClass *,const char *))wl3_il2cpp_export("il2cpp_class_get_field_from_name");
    const void *(*type)(FieldInfo *)=(const void *(*)(FieldInfo *))wl3_il2cpp_export("il2cpp_field_get_type");
    Il2CppClass *(*from)(const void *)=(Il2CppClass *(*)(const void *))wl3_il2cpp_export("il2cpp_class_from_type");
    FieldInfo *pcs;
    /* The inactive path calls SWITCH_RVA in place of the call the site's bytes encode. */
    if(!switch_method || wl3_method_pointer(switch_method)!=wl3_rva(SWITCH_RVA)) {
        wl3_log("combat_deathturn: CombatZone.SwitchToNextGroup_Server is not at RVA 0x%X; vanilla kept",SWITCH_RVA);
        return 0;
    }
    pcs=field && type && from?field(zone,"<pcs>k__BackingField"):NULL;
    if(pcs)list=from(type(pcs));
    pcs_layout_ok=list && wl3_field_offset(list,"_items")==0x10 && wl3_field_offset(list,"_size")==0x18;
    if(!pcs_layout_ok)wl3_log("combat_deathturn: CombatZone.pcs layout unexpected; its lines show standing=-1");
    wl3_log("combat_deathturn ready: when the acting faction has no character left standing with AP, OnMobDied asks the turn loop to end the turn instead of switching it itself (one switch)");
    return 1;
}
static wl3_feature combat_deathturn={"combat_deathturn",0,patches,WL3_COUNT(patches),NULL,0,offsets,WL3_COUNT(offsets),post,NULL,0,0,0};
WL3_REGISTER(combat_deathturn);
