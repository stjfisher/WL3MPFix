/* t61-loot-doc heal_party: the doctor heals and raises every player's characters (owner report 13, field test 8:
 * "Doc at ranger HQ doesn't raise other party members, only ones under your control. This should be fixed.").
 *
 * Evidence (re/out/t28_heal.c, t45_heal1.c, t61_heal1..9.c; REPORT.md):
 *  - Every doctor conversation (a1001_docparker at Ranger HQ, a2001 Doc Parker, b3001 Sister Taint, b4001 doctor
 *    bot (Delayed variant), c2101, o2001, q1001; agents/t45-conv-heal/evidence/heal_convs.txt) runs
 *    Scripts.HealWithDoctorPcsInConversation(.Delayed) (0x1287FB0 / 0x1287EC0), which starts the coroutine
 *    InXileScripts.<HealPcsWithDoctorImpl>d__299 only on the peer holding the conversation's authority.
 *  - d__299.MoveNext (0x115AFC0) builds localSquad = Game.pcs where Pc.IsLocalPlayer (faction == localFaction, call
 *    0x18115B5C9), revives the incapacitated ones (MobState 3) with Mob.SetState(Alive) + Mob.CallRpcSetState(0),
 *    teleports localSquad when one was revived, and finally heals localSquad with HealWithDoctorPcList (call
 *    0x18115B871: ServerEventInfo_HealMob per PC + doctor-removable status effects, both server events).
 *    So only the healer's own characters are healed or raised, in vanilla 2P as well.
 *  - Mob.CallRpcSetState (0x813100) only works on the server; on a guest healer it logs "RPC Function RpcSetState
 *    called on client." (seen in guest A's Player.log at a1001_docparker in sessions 5 and 7), so a guest's revive
 *    is local only; the host then turns the PC Unconscious with an injury when the heal arrives
 *    (Pc.Heal_Server 0x7F0D30).
 *
 * Fix (two- and three-player sessions; DECISIONS t61-loot-doc-D5..D9):
 *  - WL3_CALL at 0x18115B5C9: the IsLocalPlayer call keeps its vanilla result (localSquad, local revive and the
 *    teleport are unchanged) and, for every incapacitated PC the loop visits, makes the revive authoritative: the
 *    host revives other players' PCs itself with the same SetState(Alive)+CallRpcSetState pair (works with any
 *    guest, the RPC is vanilla); a guest healer asks the host (0x7EA6, loot_heal_net.c) for every incapacitated PC,
 *    its own included, only when the host is ready (3P always; 2P t51 capability). This runs during the fade-out,
 *    at least the 1 s fade-in before the heal events are sent.
 *  - WL3_CALL at 0x18115B871: before HealWithDoctorPcList runs, every other Game.pcs entry (all factions,
 *    companions included) is appended to localSquad, so everybody is healed and cured (server events). On a guest
 *    healer only with a ready host; otherwise the guest's doctor stays vanilla.
 *  - Revived PCs of other players stand up where they are; only the healer's squad is teleported (vanilla).
 * Failure: byte/offset/method mismatch leaves the feature uninstalled (vanilla). Protocol token doctor-party:1.
 * Feature flags 0 (also MaxPlayers=2). */
#include "../core/framework.h"
#include "../game/fields.h"
#include "doctor.h"
#include "loot_heal_net.h"
#include "../game/players.h"
#include "ui_api.h"
#include "loot_logic.h"
#include <stdarg.h>
#include <stdbool.h>
#include <stdio.h>

#define MOB_STATE 0x10Cu   /* Mob.<mobState>k__BackingField (dump.cs 766331); 3 = Incapacitated */

static wl3_feature heal_party;
typedef bool (*local_fn)(void *,const MethodInfo *);
typedef void *(*heal_list_fn)(void *,const MethodInfo *);
typedef bool (*combat_fn)(void *,const MethodInfo *);
typedef uint32_t (*netid_fn)(void *,const MethodInfo *);
static local_fn is_local;            /* Pc.IsLocalPlayer 0x7F43E0 */
static heal_list_fn heal_list;       /* InXileScripts.HealWithDoctorPcList 0xB48890 */
static combat_fn in_combat;          /* Mob.get_isInCombat 0x836F30 */
static netid_fn netid_native;
static const MethodInfo *netid_m;
static wl3_heal_rate rate;
static volatile LONG bypass;
static unsigned logs;

static int on(void) {return wl3_feature_active(&heal_party) && !bypass;}
void wl3_heal_party_set_bypass(int b) {InterlockedExchange(&bypass,b?1:0);wl3_log("heal_party %s (local-test switch)",b?"BYPASSED: vanilla doctor":"enforced");}
int wl3_heal_party_bypassed(void) {return bypass!=0;}
static void note(const char *fmt,...) {
    char text[400];va_list ap;
    if(logs>=400)return;++logs;
    va_start(ap,fmt);_vsnprintf_s(text,sizeof(text),_TRUNCATE,fmt,ap);va_end(ap);
    wl3_log("heal_party %s",text);
}
static uint32_t netid(void *mob) {return mob && netid_native?netid_native(mob,netid_m):0u;}
static int state_of(void *mob) {return mob?(int)WL3_FIELD(uint8_t,mob,MOB_STATE):-1;}
static void *game_pcs(void) {return wl3_ui_get(wl3_ui_singleton("","Game"),"pcs");}

static void revive_on_host(void *pc,const char *why) {
    int before=state_of(pc),raised=wl3_doctor_raise(pc);
    note("%s net=%u owner=%d state=%d->%d (%s)",raised?"revived":"revive FAILED",netid(pc),WL3_FIELD(int,pc,WL3_MOB_FACTION),
         before,state_of(pc),why);
}
/* d__299 localSquad loop: call 0x18115B5C9 Pc.IsLocalPlayer(pc). */
static bool member_probe(void *pc,const MethodInfo *m) {
    bool local=is_local(pc,m);
    if(!on() || !pc || state_of(pc)!=3)return local;
    if(wl3_local_faction()==0) {
        /* Host-run: the vanilla revive pair replicates through Mob.RpcSetState to any guest, modded or not. */
        if(!local)revive_on_host(pc,"doctor heal by the host");
    } else if(wl3_lh_host_ready()) {
        unsigned char wire[WL3_HEAL_REVIVE_SIZE];uint32_t id=netid(pc);
        if(wl3_heal_revive_encode(id,wire,sizeof(wire)) && wl3_lh_send_revive(wire,sizeof(wire)))
            note("revive requested net=%u owner=%d local=%d mode=%d",id,WL3_FIELD(int,pc,WL3_MOB_FACTION),(int)local,wl3_lh_mode());
        else note("revive request NOT sent net=%u",id);
    }   /* a guest whose host is not ready keeps the vanilla doctor (D9) */
    return local;
}
/* d__299 heal step: call 0x18115B871 HealWithDoctorPcList(localSquad). */
static void *heal_detour(void *squad,const MethodInfo *m) {
    if(on() && squad && (wl3_local_faction()==0 || wl3_lh_host_ready())) {
        void *pcs=game_pcs(),*args[1];int i,n=wl3_ui_count(pcs),before=wl3_ui_count(squad),added=0;
        for(i=0;i<n && i<64;++i) {
            void *pc=wl3_ui_item(pcs,i),*has;
            if(!pc || !wl3_ui_alive(pc))continue;
            args[0]=pc;has=wl3_ui_unbox(wl3_ui_call(squad,"Contains",1,args));
            if(has && *(bool *)has)continue;
            wl3_ui_call(squad,"Add",1,args);++added;
        }
        note("doctor heal targets=%d (healer squad %d + %d other) local=%d",wl3_ui_count(squad),before,added,wl3_local_faction());
    }
    return heal_list(squad,m);
}
/* Host: the transport (loot_heal_net.c) authenticated the sending guest's faction. */
static void on_revive(int sender,const unsigned char *p,size_t n) {
    uint32_t id,now=GetTickCount();int i,count,st,combat;void *pcs,*pc=NULL;
    if(!wl3_feature_active(&heal_party) || wl3_local_faction()!=0)return;
    if(!wl3_heal_revive_decode(p,n,&id)){note("revive refused sender=%d reason=malformed bytes=%zu",sender,n);return;}
    pcs=game_pcs();count=wl3_ui_count(pcs);
    for(i=0;i<count && i<64 && !pc;++i){void *c=wl3_ui_item(pcs,i);if(c && netid(c)==id)pc=c;}
    if(!pc){note("revive refused sender=%d net=%u reason=no-such-pc",sender,id);return;}
    st=state_of(pc);combat=in_combat(pc,NULL)?1:0;
    if(!wl3_heal_revive_allowed(sender,st,combat)) {
        note("revive refused sender=%d net=%u state=%d combat=%d",sender,id,st,combat);return;
    }
    if(!wl3_heal_rate_accept(&rate,sender,now)){note("revive refused sender=%d net=%u reason=rate",sender,id);return;}
    revive_on_host(pc,sender==1?"doctor heal by guest A":"doctor heal by guest B");
}

static const unsigned char probe_bytes[]={0xe8,0x12,0x8e,0x69,0xff,0x84,0xc0,0x74,0x9e,0x48,0x8b,0x4f,0x50,0x48,0x85,0xc9};
static const wl3_fixup probe_fix[]={{1,5,WL3_REL32},{8,9,WL3_REL8}};
static const unsigned char heal_bytes[]={0xe8,0x1a,0xd0,0x9e,0xff,0x48,0x8d,0x4f,0x18,0x48,0x89,0x01,0x48,0x8b,0xd0};
static const wl3_fixup heal_fix[]={{1,5,WL3_REL32}};
static const wl3_patch patches[]={
    {{"HealPcsWithDoctorImpl d__299: localSquad IsLocalPlayer call",0x115B5C9,probe_bytes,NULL,sizeof(probe_bytes),probe_fix,WL3_COUNT(probe_fix)},0,5,WL3_CALL,NULL,0,(void *)member_probe},
    {{"HealPcsWithDoctorImpl d__299: HealWithDoctorPcList call",0x115B871,heal_bytes,NULL,sizeof(heal_bytes),heal_fix,WL3_COUNT(heal_fix)},0,5,WL3_CALL,NULL,0,(void *)heal_detour}
};
static const wl3_offset_check offsets[]={{"","Mob","<mobState>k__BackingField",MOB_STATE},{"","Mob","faction",WL3_MOB_FACTION}};
static int post(void) {
    is_local=(local_fn)wl3_rva(0x7F43E0);heal_list=(heal_list_fn)wl3_rva(0xB48890);
    in_combat=(combat_fn)wl3_rva(0x836F30);
    netid_m=wl3_method(wl3_class("UnityEngine.Networking","NetworkBehaviour"),"get_netId",0);
    netid_native=netid_m?(netid_fn)wl3_method_pointer(netid_m):NULL;
    /* Bind each RVA to its metadata name so a different build cannot pass with stale addresses. */
    if(!netid_native || !wl3_ui_method_rva(wl3_class("","Pc"),"IsLocalPlayer",0x7F43E0) ||
       !wl3_ui_method_rva(wl3_class("","InXileScripts"),"HealWithDoctorPcList",0xB48890) || !wl3_doctor_bind() ||
       !wl3_ui_method_rva(wl3_class("","Mob"),"get_isInCombat",0x836F30)) {
        wl3_log("heal_party post_init FAIL: method binding");return 0;
    }
    wl3_lh_bind_revive(on_revive);
    return 1;
}
static const char *const deps[]={"ui_api"};
static wl3_feature heal_party={"heal_party",0,patches,WL3_COUNT(patches),NULL,0,offsets,WL3_COUNT(offsets),post,deps,WL3_COUNT(deps),0,0};
WL3_REGISTER(heal_party);
