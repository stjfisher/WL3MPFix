/* recover_after_combat: the host's Mod Option "Recover after combat" (WL3_MO_RECOVER, ini RecoverAfterCombat). After a
 * fight the players won, its own player characters get what the Ranger HQ doctor gives (doctor.h): the incapacitated
 * are raised, then everyone is healed to full and loses the effects a doctor removes. Flags 0: every player count and
 * single player. The host does it, and the game's own RPCs (RpcSetState, RpcHeal, the status-effect removals) carry it
 * to every peer, a guest without the mod included; nothing new goes on the wire.
 *
 * Evidence (re/out/t107r_endcombat.c, s9i4_state.c, s10heal_end.c, s10heal_scripts.c):
 *  - CombatZone.CheckForEndCombat_Server (0x10B1CF0) calls CombatZone.EndCombat_Server (0x10B2C80) once the zone's
 *    inCombat has gone false, at 0x1810B1F49 (t107r_endcombat.c:727-733). That is its only caller (re/xrefs.py, and the
 *    image scan in mod/test/test_recover_after_combat.c); CombatManager.ForceCombatShutDown (an area change mid-fight)
 *    doesn't reach it.
 *  - EndCombat_Server returns early after a lost fight or a merge (playerWon false, or mergingCombat; :315). Otherwise it
 *    gets each downedPcs entry in state 1 up at 1 HP with Targetable.CallCmdHeal (:346-395). Pc.Heal_Server rolls an
 *    injury and leaves the character in state 1 (s9i4_state.c:1645-1706); Pc.Heal_Client stands it up when the RpcHeal
 *    lands (s10heal_end.c:1361-1436), on the host through its local client a frame later (docs/COMBAT.md, "A used-up
 *    consumable's refill").
 *  - The heal list heals every entry whatever its state (InXileScripts.<HealFullGroupImpl>d__286,
 *    s10heal_scripts.c:1-178): a downed one gets Pc.Heal_Server's revive and Pc.Heal_Client's stand-up on every peer.
 *    Heal_Client acts only from state 1 or 3, so nobody stands up twice, and the list's removal step (doctor.c) takes
 *    the revives' injuries.
 * end_original is EndCombat_Server's entry, so combat_endlog's entry hook still runs when that feature is on.
 * Failure: a byte or metadata mismatch leaves the call as it was and the option's row off the tab. A throw in the game's
 * step propagates as before, with nothing recovered; a throw in a recovery call is logged and the rest goes on. */
#include "../core/framework.h"
#include "../core/il2cpp.h"
#include "../game/fields.h"
#include "../game/players.h"
#include "doctor.h"
#include "mod_options_api.h"
#include "recover_after_combat_logic.h"
#include "ui_api.h"
#include <stdbool.h>

#define END_COMBAT_RVA 0x10B2C80u
#define IS_SERVER_RVA 0x947750u
#define REMOVED_BY_DOCTORS_RVA 0x1061040u
#define ZONE_IN_COMBAT 0x4Au
#define ZONE_PCS 0x60u
#define ZONE_CAR 0x68u
#define ZONE_DOWNED 0x88u
#define ZONE_INCAPACITATED 0x90u
#define ZONE_MERGING 0xF0u
#define TARGETABLE_HP 0x38u
#define MOB_ZONE 0x88u
#define MOB_TYPE 0x94u
#define MOB_EFFECTS 0xF8u
#define MOB_STATE 0x10Cu
#define EFFECTS_LIST 0x38u
#define MOB_TYPE_VEHICLE 3

typedef void (*end_fn)(void *,bool,const MethodInfo *);
static wl3_feature recover_after_combat;
static end_fn end_original;
static const MethodInfo *is_server_m,*netid_m,*removed_m,*list_ctor_m,*list_add_m;
static Il2CppClass *list_class,*car_class;
static Il2CppClass *(*class_of)(Il2CppObject *);
static bool (*assignable)(Il2CppClass *,Il2CppClass *);

static bool invoke_bool(const MethodInfo *m,void *o) {
    void *r=NULL,*v;
    return wl3_ui_invoke_checked(m,o,NULL,&r) && (v=wl3_ui_unbox(r))!=NULL && *(bool *)v;
}
static uint32_t netid(void *o) {
    void *r=NULL,*v;
    return o && wl3_ui_invoke_checked(netid_m,o,NULL,&r) && (v=wl3_ui_unbox(r))!=NULL?*(uint32_t *)v:0u;
}
static bool contains(void *list,const void *pc) {
    int i,n=wl3_ui_count(list);
    for(i=0;i<n && i<64;++i)if(wl3_ui_item(list,i)==pc)return true;
    return false;
}
static bool is_vehicle(void *pc,void *game_car,void *zone_car) {
    return pc==game_car || pc==zone_car || WL3_FIELD(int,pc,MOB_TYPE)==MOB_TYPE_VEHICLE || assignable(car_class,class_of(pc));
}
static bool in_other_fight(void *pc,void *zone) {
    void *z=WL3_FIELD(void *,pc,MOB_ZONE);
    return z && z!=zone && WL3_FIELD(bool,z,ZONE_IN_COMBAT);
}
static int doctor_cures(void *pc) {
    void *effects=WL3_FIELD(void *,pc,MOB_EFFECTS),*list=effects?WL3_FIELD(void *,effects,EFFECTS_LIST):NULL;
    int i,n=wl3_ui_count(list),cures=0;
    for(i=0;i<n && i<64;++i)if(invoke_bool(removed_m,wl3_ui_item(list,i)))++cures;
    return cures;
}
static size_t gather(void *zone,wl3_rac_character *out,size_t capacity,size_t *unread) {
    static const size_t lists[]={ZONE_PCS,ZONE_DOWNED,ZONE_INCAPACITATED};
    void *game=wl3_ui_singleton("","Game"),*party=wl3_ui_get(game,"pcs"),*game_car=wl3_ui_get(game,"car");
    void *zone_car=WL3_FIELD(void *,zone,ZONE_CAR);size_t n=0,l;int i,count;
    for(l=0;l<WL3_COUNT(lists);++l) {
        void *list=WL3_FIELD(void *,zone,lists[l]);
        count=wl3_ui_count(list);
        for(i=0;i<count;++i) {
            void *pc=wl3_ui_item(list,i);wl3_rac_character *c=&out[n];
            if(!pc)continue;
            if(n==capacity){++*unread;continue;}
            c->pc=pc;c->state=(wl3_rac_state)WL3_FIELD(uint8_t,pc,MOB_STATE);c->hp=WL3_FIELD(int,pc,TARGETABLE_HP);
            c->faction=WL3_FIELD(int,pc,WL3_MOB_FACTION);c->player=wl3_is_player_faction(c->faction);
            c->vehicle=is_vehicle(pc,game_car,zone_car);c->in_party=contains(party,pc);c->other_fight=in_other_fight(pc,zone);
            ++n;
        }
    }
    return n;
}
static bool heal(const wl3_rac_plan *plan) {
    void *list=wl3_object_new(list_class),*args[1];uint32_t root;size_t i;bool ok;
    if(!list)return false;
    root=wl3_gc_handle(list,0);
    ok=root && wl3_ui_invoke_checked(list_ctor_m,list,NULL,NULL);
    for(i=0;ok && i<plan->count;++i)if(wl3_rac_in_heal_list(plan->action[i])) {
        args[0]=(void *)plan->who[i].pc;
        ok=wl3_ui_invoke_checked(list_add_m,list,args,NULL);
    }
    ok=ok && wl3_doctor_heal(list)!=NULL;
    if(root)wl3_gc_free(root);
    return ok;
}
static void recover(void *zone) {
    wl3_rac_character entries[3*WL3_RAC_MAX];wl3_rac_plan plan;wl3_rac_seen seen[WL3_RAC_MAX];
    char names[WL3_RAC_MAX][48],line[1500];wl3_rac_heal_outcome outcome=WL3_RAC_HEAL_NOBODY;size_t i,unread=0,n;
    n=gather(zone,entries,WL3_COUNT(entries),&unread);
    wl3_rac_plan_build(entries,n,unread,&plan);
    for(i=0;i<plan.count;++i) {
        void *pc=(void *)plan.who[i].pc;
        wl3_ui_utf8(wl3_ui_get(pc,"displayName"),names[i],sizeof(names[i]));
        seen[i].name=names[i];seen[i].net=netid(pc);seen[i].raise_failed=false;
        seen[i].cures=wl3_rac_in_heal_list(plan.action[i])?doctor_cures(pc):0;
    }
    for(i=0;i<plan.count;++i)if(plan.action[i]==WL3_RAC_RAISE)seen[i].raise_failed=!wl3_doctor_raise((void *)plan.who[i].pc);
    if(plan.heal_list)outcome=heal(&plan)?WL3_RAC_HEAL_STARTED:WL3_RAC_HEAL_NOT_STARTED;
    wl3_rac_line(&plan,seen,netid(zone),outcome,line,sizeof(line));
    wl3_log("%s",line);
}
static void end_call(void *zone,bool won,const MethodInfo *m) {
    wl3_rac_fight verdict;
    end_original(zone,won,m);
    if(!wl3_feature_active(&recover_after_combat) || !zone || !wl3_mo_value(WL3_MO_RECOVER))return;
    verdict=wl3_rac_fight_verdict(invoke_bool(is_server_m,NULL),won,WL3_FIELD(bool,zone,ZONE_MERGING));
    if(verdict==WL3_RAC_RUN)recover(zone);
    else wl3_debug("recover_after_combat: fight #%u %s: nothing done",netid(zone),wl3_rac_fight_label(verdict));
}

static int post(void) {
    FieldInfo *(*field)(Il2CppClass *,const char *)=(FieldInfo *(*)(Il2CppClass *,const char *))wl3_il2cpp_export("il2cpp_class_get_field_from_name");
    const void *(*type)(FieldInfo *)=(const void *(*)(FieldInfo *))wl3_il2cpp_export("il2cpp_field_get_type");
    Il2CppClass *(*from)(const void *)=(Il2CppClass *(*)(const void *))wl3_il2cpp_export("il2cpp_class_from_type");
    Il2CppClass *zone_class=wl3_class("","CombatZone");FieldInfo *pcs=field && zone_class?field(zone_class,"<pcs>k__BackingField"):NULL;
    const MethodInfo *end_m=wl3_ui_method_rva(zone_class,"EndCombat_Server",END_COMBAT_RVA);int doctor=wl3_doctor_bind();
    class_of=(Il2CppClass *(*)(Il2CppObject *))wl3_il2cpp_export("il2cpp_object_get_class");
    assignable=(bool (*)(Il2CppClass *,Il2CppClass *))wl3_il2cpp_export("il2cpp_class_is_assignable_from");
    list_class=pcs && type && from?from(type(pcs)):NULL;
    list_ctor_m=list_class?wl3_method(list_class,".ctor",0):NULL;
    list_add_m=list_class?wl3_method(list_class,"Add",1):NULL;
    car_class=wl3_class("","Car");
    is_server_m=wl3_ui_method_rva(wl3_class("","NetworkUtils"),"get_IsServer",IS_SERVER_RVA);
    netid_m=wl3_method(wl3_class("UnityEngine.Networking","NetworkBehaviour"),"get_netId",0);
    removed_m=wl3_ui_method_rva(wl3_class("","StatusEffectInstance"),"get_RemovedByDoctors",REMOVED_BY_DOCTORS_RVA);
    end_original=(end_fn)wl3_rva(END_COMBAT_RVA);
    if(!end_m || !doctor || !list_ctor_m || !list_add_m || !car_class || !class_of || !assignable || !is_server_m || !netid_m || !removed_m) {
        wl3_log("recover_after_combat post_init FAIL: CombatZone.EndCombat_Server=%p doctor=%d List<Pc>=%p/%p Car=%p "
                "NetworkUtils.get_IsServer=%p get_netId=%p StatusEffectInstance.get_RemovedByDoctors=%p; the option stays off the tab",
            (void *)end_m,doctor,(void *)list_ctor_m,(void *)list_add_m,(void *)car_class,(void *)is_server_m,(void *)netid_m,(void *)removed_m);
        return 0;
    }
    wl3_mo_provide(WL3_MO_RECOVER,&recover_after_combat);
    wl3_log("recover_after_combat ready: with the host's \"Recover after combat\" on, each won fight's player characters "
            "get the Ranger HQ doctor's heal");
    return 1;
}

/* CheckForEndCombat_Server, VA 0x1810B1F37..0x1810B1F53: movzx eax,byte [rbx+4Ah] (inCombat); test al,al; jne past the
 * call; xor r8d,r8d; movzx edx,bpl (playerWon); mov rcx,rbx (the zone); call CombatZone.EndCombat_Server; movzx
 * eax,byte [rbx+4Ah]; test al,al. combat_turns' patch in this method is at 0x10B1E18 (17 bytes). */
static const unsigned char end_call_expected[]={0x0f,0xb6,0x43,0x4a,0x84,0xc0,0x75,0x15,0x45,0x33,0xc0,0x40,0x0f,0xb6,0xd5,
    0x48,0x8b,0xcb,0xe8,0x32,0x0d,0x00,0x00,0x0f,0xb6,0x43,0x4a,0x84,0xc0};
static const wl3_fixup end_call_fixups[]={{7,8,WL3_REL8},{19,23,WL3_REL32}};
static const wl3_patch patches[]={
    {{"recover_after_combat.end_call",0x10B1F37,end_call_expected,NULL,sizeof(end_call_expected),end_call_fixups,
      WL3_COUNT(end_call_fixups)},18,5,WL3_CALL,NULL,0,(void *)end_call}
};
static const wl3_offset_check offsets[]={
    {"","CombatZone","inCombat",ZONE_IN_COMBAT},{"","CombatZone","<pcs>k__BackingField",ZONE_PCS},
    {"","CombatZone","<car>k__BackingField",ZONE_CAR},{"","CombatZone","downedPcs",ZONE_DOWNED},
    {"","CombatZone","incapacitatedPcs",ZONE_INCAPACITATED},{"","CombatZone","mergingCombat",ZONE_MERGING},
    {"","Targetable","hp",TARGETABLE_HP},{"","Mob","combatZone",MOB_ZONE},{"","Mob","mobType",MOB_TYPE},
    {"","Mob","statusEffects",MOB_EFFECTS},{"","Mob","<mobState>k__BackingField",MOB_STATE},{"","Mob","faction",WL3_MOB_FACTION},
    {"","StatusEffects","statusEffects",EFFECTS_LIST}
};
static const char *const deps[]={"ui_api","mod_options"};
static wl3_feature recover_after_combat={"recover_after_combat",0,patches,WL3_COUNT(patches),NULL,0,offsets,WL3_COUNT(offsets),post,
    deps,WL3_COUNT(deps),0,0};
WL3_REGISTER(recover_after_combat);
