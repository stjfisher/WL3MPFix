/* t59: Lone Wolf as a CAMPAIGN property, carried in the save, plus the free-skill ledger that keeps doubled
 * book ranks and quest/perk skill points from being absorbed by the Lone Wolf floor.
 *
 * Save carrier (evidence re/out/t59_savexml.c, re/out/sav_mem.c:1449-1600):
 * - SaveData..ctor(string) 0x10CF040 reads every field with XmlParser.ParseString/ParseInt (0xD53860/0xD53320):
 *   IndexOf("<tag>") / IndexOf("</tag>") over the whole text, so vanilla and rc13 ignore an unknown element.
 *   Its only caller is SaveDataReceiver.ConvertData 0xA77A7D: every load and every scene transition, on every
 *   peer (the host receives its own transfer too).
 * - SaveData.ToXml 0x10CDE70 (only caller ConvertSaveDataToFinalFormat d__75, also used by identity_rejoin)
 *   ends with Append("</save>"). The host appends <wl3mpOptions>v=1;lw=N;x=key:value;...</wl3mpOptions> right
 *   before that closing tag, only while the campaign has Lone Wolf (lw>=1). Campaigns without Lone Wolf get
 *   byte-identical saves. rc13 and vanilla load such a save and drop the element when they save again.
 * Campaign state lives on the host only: replaced by every parsed save (absent element = off), changed by the
 * menu toggle in a campaign, reset whenever Game.currentState ENTERS Menu (1): ChangeState(1) is only used when
 * leaving gameplay for the menu or lobby, or when a transition ends without a LevelInfo (re/out/t59_state.c);
 * in-campaign transitions use 6/0 then 2/4. Guests never use it (they display the host's state bits).
 * ConvertData runs inside SaveDataReceiver.<HandleNewDataAsync>b__22_0, awaited as a Task<SaveData> (dump.cs
 * 780538-780559, re/out/t59_recv.c): the ctor detour runs on a worker thread, so it only parses into a locked
 * hand-off buffer; the main-thread tick applies it (host only).
 * lw: 0 off, 2 on and permanent (orchestrator-D-lonewolf-permanent: turning it on commits the campaign; it pauses
 * while the squad has more than 3 rangers/companions and resumes, retroactively, at 3 or fewer). 1 is accepted
 * when read (treated as on and locked the first time it is in effect) but never written by this build.
 *
 * Free-skill ledger (per PC, key "c<companionId>" or "n<FNV-64 of the UTF-16 display name>"):
 * - Pc.OnServer_RequestPurchaseSkillLevel 0x7F7BC0 (server, every subscribed Pc; IsAffectedPC = runtimeUniqueId
 *   == SaveSlot) with IgnoreCost (+0x34) sends RpcOnClient_GrantSkillLevel(skill, Rank) to all peers
 *   (re/out/t59_purchase.c:6-112). Senders with IgnoreCost: the skill-book read callback (rank = base +
 *   LevelsIncreased, re/out/t59_book.c) and InXileScripts.DoSurgeryBoothSequence (skill 340 rank 1,
 *   re/out/t59_surgery.c:80-95). While Lone Wolf is active the increase is doubled (capped at 10) by rewriting
 *   the event's Rank before the original runs, so the native RPC carries the doubled rank to every peer; the
 *   native cost of the ranks granted is added to the PC's ledger whenever Lone Wolf is on.
 * - Pc.CallRpcGiveSkillPoints 0x7EA2A0 on the server receives every script/perk skill-point grant (CmdGiveSkillPoints
 *   from InXileScripts.GiveSkillPoints, PerkInstance_Poindexter, re/out/t59_surgery.c). Not our own Lone Wolf
 *   grant (scope flag): ledger += amount x2 while active (the floor then tops up the second half), x1 while on
 *   but inactive.
 * The floor is then 2*native budget + ledger (wl3_mo_grant2), so these gains are never taken back by later
 * top-ups. A missing ledger (older save, or saved again by rc13) is 0, i.e. rc13's floor.
 * All four hooks install together; if any guard mismatches, Lone Wolf is unavailable (menu says so). */
#include "own_internal.h"
#include "ui_api.h"
#include "mod_options_api.h"
#include <string.h>
#include <stdio.h>
static wl3_feature mod_options_campaign;
static void (*xml_original)(void *,void *,const MethodInfo *);
static void (*parse_original)(void *,void *,const MethodInfo *);
static void (*book_original)(void *,void *,const MethodInfo *);
static void (*points_original)(void *,int,uint64_t,const MethodInfo *);
static const MethodInfo *len_m,*setlen_m,*tail_m,*append_m,*base_m,*cost_m;
static wl3_mo_campaign camp;
static volatile LONG own_grant;
static struct {void *event;int rank;DWORD at;} last_book;
static DWORD next_tick;
static SRWLOCK handoff_lock=SRWLOCK_INIT;
static wl3_mo_campaign handoff;static int handoff_found;static volatile LONG handoff_seq;static LONG applied_seq;static int last_state=-1;
static int host_side(void) {return !wl3_mo_guest();}
static int game_state(void) {int s=-1;void *g=own_game();return g && wl3_ui_read(g,"currentState",&s)?s:-1;}
int wl3_mo_campaign_available(void) {return wl3_feature_active(&mod_options_campaign);}
int wl3_mo_campaign_lw(void) {return wl3_mo_campaign_available() && host_side()?camp.lw:WL3_MO_LW_OFF;}
int wl3_mo_campaign_in_game(void) {
    void *tm;int s,t=-1;
    if(!wl3_mo_campaign_available() || !host_side())return 0;
    s=game_state();tm=own_singleton("","TransitionManager");
    return (s==2 || s==4) && tm && wl3_ui_read(tm,"State",&t) && t==13;
}
void wl3_mo_campaign_grant_scope(int on) {InterlockedExchange(&own_grant,on!=0);}
static void log_state(const char *why) {wl3_log("mod_options: campaign Lone Wolf %s: lw=%d (0 off, 1 on, 2 permanent), %d ledger entr%s",why,camp.lw,camp.count,camp.count==1?"y":"ies");}
int wl3_mo_campaign_set(int on) {
    if(!wl3_mo_campaign_in_game())return 0;
    if(on) {if(camp.lw!=WL3_MO_LW_LOCKED){if(camp.lw==WL3_MO_LW_OFF)camp.count=0;camp.lw=WL3_MO_LW_LOCKED;log_state("turned on by the host; permanent for this campaign");}return 1;}
    if(camp.lw!=WL3_MO_LW_OFF){wl3_log("mod_options: Lone Wolf is permanent in this campaign; Off refused");return 0;}
    return 1;
}
void wl3_mo_campaign_activate(void) {
    if(wl3_mo_campaign_available() && host_side() && camp.lw==WL3_MO_LW_ON) {camp.lw=WL3_MO_LW_LOCKED;log_state("took effect; it is now permanent for this campaign");}
}
/* Key of a live Pc; 0 when it has no usable identity or shares it with another party member. */
static int pc_key(void *pc,char out[WL3_MO_KEY_MAX]) {
    void *list=wl3_ui_get(own_game(),"pcs"),*other,*name;int i,n=own_count(list),same=0,companion;char k[WL3_MO_KEY_MAX];
    if(!pc)return 0;
    companion=OF(int,pc,0x438);name=OF(void *,pc,0x3A8);
    if(!wl3_mo_key(companion,name?(const uint16_t *)((char *)name+0x14):NULL,name?OF(int,name,0x10):0,out))return 0;
    for(i=0;i<n;++i) {
        if(!(other=own_item(list,i)) || other==pc)continue;
        name=OF(void *,other,0x3A8);
        if(wl3_mo_key(OF(int,other,0x438),name?(const uint16_t *)((char *)name+0x14):NULL,name?OF(int,name,0x10):0,k) && !strcmp(k,out))++same;
    }
    return !same;
}
int wl3_mo_campaign_extra(void *pc) {
    char key[WL3_MO_KEY_MAX];
    return wl3_mo_campaign_lw()>=WL3_MO_LW_ON && pc_key(pc,key)?wl3_mo_ledger_get(&camp,key):0;
}
static int ledger_add(void *pc,int delta,const char *what) {
    char key[WL3_MO_KEY_MAX];
    if(!pc_key(pc,key)){wl3_log("mod_options: Lone Wolf ledger skipped (%s %+d): no unique PC identity",what,delta);return 0;}
    if(!wl3_mo_ledger_add(&camp,key,delta)){wl3_log("mod_options: Lone Wolf ledger full or invalid (%s %+d)",what,delta);return 0;}
    return 1;
}
void wl3_mo_campaign_tick(void) {
    DWORD now=GetTickCount();int s;LONG seq;
    if(!wl3_mo_campaign_available())return;
    /* Every frame: entering the menu/lobby clears the campaign, then any parsed save is applied (host only). */
    s=game_state();
    if(s==1 && last_state!=1 && (camp.lw || camp.count)){memset(&camp,0,sizeof(camp));log_state("cleared (menu or lobby)");}
    last_state=s;
    if((seq=InterlockedCompareExchange(&handoff_seq,0,0))!=applied_seq) {
        wl3_mo_campaign c;int found;
        AcquireSRWLockExclusive(&handoff_lock);c=handoff;found=handoff_found;ReleaseSRWLockExclusive(&handoff_lock);
        applied_seq=seq;
        if(host_side() && memcmp(&c,&camp,sizeof(c))){camp=c;log_state(found?"read from the save":"absent in the loaded save");}
    }
    if(next_tick && (int)(now-next_tick)<0)return;
    next_tick=now+250;
    if(!host_side() || !wl3_mo_campaign_in_game())return;
    if(camp.lw==WL3_MO_LW_OFF && wl3_mo_lone_armed()) {
        camp.lw=WL3_MO_LW_LOCKED;camp.count=0;wl3_mo_disarm_lone();
        log_state("adopted from the host's armed setting (WL3MPFix.ini LoneWolf=1, now cleared); permanent for this campaign");
    }
}
/* ---- save hooks ---- */
static int sb_int(void *sb) {void *v=wl3_ui_unbox(wl3_ui_invoke(len_m,sb,NULL));return v?*(int *)v:-1;}
static void xml_detour(void *self,void *sb,const MethodInfo *m) {
    char text[2048];size_t n;int len;void *tail,*args[2],*s;
    xml_original(self,sb,m);
    /* Guests never hold a campaign state (the tick applies parses on the host only), so no managed call here. */
    if(!wl3_feature_active(&mod_options_campaign) || !sb || camp.lw==WL3_MO_LW_OFF)return;
    __try {
        if((len=sb_int(sb))<7)return;
        {int at=len-7,count=7;args[0]=&at;args[1]=&count;}
        tail=wl3_ui_invoke(tail_m,sb,args);
        if(!tail || OF(int,tail,0x10)!=7 || memcmp((char *)tail+0x14,L"</save>",14)){wl3_log("mod_options: save text does not end with </save>; Lone Wolf marker not written");return;}
        n=wl3_mo_campaign_format(&camp,text,sizeof(text)-8);if(!n){wl3_log("mod_options: Lone Wolf marker format failed; not written");return;}
        memcpy(text+n,"</save>",8);s=wl3_string_new(text);if(!s)return;
        {int cut=len-7;args[0]=&cut;if(!wl3_ui_invoke_checked(setlen_m,sb,args,NULL))return;}
        args[0]=s;if(!wl3_ui_invoke_checked(append_m,sb,args,NULL)) {
            void *close=wl3_string_new("</save>");args[0]=close;(void)wl3_ui_invoke_checked(append_m,sb,args,NULL);
            wl3_log("mod_options: Lone Wolf marker append failed; save closed unchanged");return;
        }
        wl3_debug("mod_options: Lone Wolf marker written: %.*s",(int)n,text);
    } __except(EXCEPTION_EXECUTE_HANDLER) {wl3_log("mod_options: Lone Wolf marker writer faulted; save left as written by the game");}
}
/* Worker thread (Task): pure parsing only, no managed calls; the main-thread tick applies it on the host. */
static void parse_detour(void *self,void *str,const MethodInfo *m) {
    wl3_mo_campaign c;int found,len;
    parse_original(self,str,m);
    if(!wl3_feature_active(&mod_options_campaign) || !str)return;
    len=OF(int,str,0x10);if(len<=0)return;
    found=wl3_mo_campaign_parse((const uint16_t *)((char *)str+0x14),(size_t)len,16384,&c);
    if(!found)memset(&c,0,sizeof(c));
    AcquireSRWLockExclusive(&handoff_lock);handoff=c;handoff_found=found;ReleaseSRWLockExclusive(&handoff_lock);
    InterlockedIncrement(&handoff_seq);
}
/* ---- free skill gains ---- */
static int base_skill(void *pc,int skill) {void *a[1]={&skill},*v=wl3_ui_unbox(wl3_ui_invoke(base_m,pc,a));return v?*(int *)v:-1;}
static int rank_cost(int skill,int to,int from) {
    void *manager=own_singleton("","SkillManager"),*a[3]={&skill,&to,&from},*v;
    v=manager?wl3_ui_unbox(wl3_ui_invoke(cost_m,manager,a)):NULL;return v?*(int *)v:-1;
}
static void book_detour(void *self,void *ev,const MethodInfo *m) {
    if(wl3_feature_active(&mod_options_campaign) && ev && self && host_side() && camp.lw>=WL3_MO_LW_ON &&
       OF(bool,ev,0x34) && OF(int,self,0x360)==OF(int,ev,0x28) && wl3_mo_human(self) &&
       !(ev==last_book.event && OF(int,ev,0x30)==last_book.rank && GetTickCount()-last_book.at<2000)) {
        int skill=OF(int,ev,0x2C),requested=OF(int,ev,0x30),base=wl3_mo_skill_id(skill)?base_skill(self,skill):-1;
        if(base>=0 && base<10 && requested>base) {
            int active=wl3_mo_lone_active(wl3_mo_party_humans()),rank=wl3_mo_book_rank(base,requested,active),value=rank_cost(skill,rank,base);
            if(rank!=requested)OF(int,ev,0x30)=rank;
            last_book.event=ev;last_book.rank=rank;last_book.at=GetTickCount();
            if(value>0)(void)ledger_add(self,value,"free rank");
            wl3_log("mod_options: Lone Wolf free skill rank pc=%d skill %d: %d -> %d (requested %d%s), ledger +%d",
                    OF(int,self,0x360),skill,base,rank,requested,active?", doubled":", not doubled: party over 3",value>0?value:0);
        }
    }
    book_original(self,ev,m);
}
static void points_detour(void *self,int points,uint64_t done,const MethodInfo *m) {
    if(wl3_feature_active(&mod_options_campaign) && self && points && host_side() && camp.lw>=WL3_MO_LW_ON &&
       !InterlockedCompareExchange(&own_grant,0,0) && wl3_mo_human(self) && points>-1000 && points<1000) {
        int active=wl3_mo_lone_active(wl3_mo_party_humans()),delta=active?2*points:points;
        (void)ledger_add(self,delta,"skill points");
        wl3_log("mod_options: Lone Wolf counts native skill points pc=%d %+d as free value (ledger %+d%s)",OF(int,self,0x360),points,delta,active?", doubled by the floor":"");
    }
    points_original(self,points,done,m);
}
static const MethodInfo *exact(const char *ns,const char *cls,const char *name,DWORD rva) {return wl3_ui_method_rva(wl3_class(ns,cls),name,rva);}
static int post(void) {
    len_m=exact("System.Text","StringBuilder","get_Length",0x1C431C0);
    setlen_m=exact("System.Text","StringBuilder","set_Length",0x211F4C0);
    tail_m=exact("System.Text","StringBuilder","ToString",0x211E390);
    append_m=exact("System.Text","StringBuilder","Append",0x211C760);
    base_m=exact("","Pc","GetBaseSkill",0x7EFDF0);
    cost_m=exact("","SkillManager","GetCostForSkill",0x2B7A8D0);
    if(!len_m || !setlen_m || !tail_m || !append_m || !base_m || !cost_m){wl3_log("mod_options_campaign: method lookup failed; Lone Wolf unavailable");return 0;}
    wl3_log("mod_options_campaign ready: Lone Wolf is saved with the campaign (<wl3mpOptions>), free skill gains are doubled and kept");
    return 1;
}
/* mod/tools/hookgen.py --min 5 --expect 24; each RVA has exactly one method (re/allmethods.tsv); no stolen
 * instruction is RIP-relative; the remaining bytes are exact verification context. */
static const unsigned char xml_bytes[]={0x40,0x53,0x57,0x48,0x83,0xec,0x28,0x80,0x3d,0x64,0x69,0xb1,0x02,0x00,0x48,0x8b,0xda,0x48,0x8b,0xf9,0x75,0x12,0x8b,0x0d};
static const unsigned char parse_bytes[]={0x48,0x89,0x5c,0x24,0x10,0x48,0x89,0x6c,0x24,0x18,0x56,0x57,0x41,0x56,0x48,0x83,0xec,0x60,0x80,0x3d,0x88,0x57,0xb1,0x02};
static const unsigned char book_bytes[]={0x48,0x89,0x5c,0x24,0x08,0x57,0x48,0x83,0xec,0x20,0x48,0x8b,0xda,0x48,0x8b,0xf9,0x48,0x85,0xd2,0x74,0x44,0x48,0x8b,0xd1};
static const unsigned char points_bytes[]={0x48,0x89,0x6c,0x24,0x10,0x48,0x89,0x74,0x24,0x18,0x57,0x48,0x83,0xec,0x30,0x80,0x3d,0x6b,0xca,0x39,0x03,0x00,0x49,0x8b};
static const wl3_hook hooks[]={
    {{"InXile.SaveLoad.SaveData$$ToXml",0x10CDE70,xml_bytes,NULL,sizeof(xml_bytes),NULL,0},7,(void *)xml_detour,&xml_original},
    {{"InXile.SaveLoad.SaveData$$.ctor(string)",0x10CF040,parse_bytes,NULL,sizeof(parse_bytes),NULL,0},5,(void *)parse_detour,&parse_original},
    {{"Pc$$OnServer_RequestPurchaseSkillLevel",0x7F7BC0,book_bytes,NULL,sizeof(book_bytes),NULL,0},5,(void *)book_detour,&book_original},
    {{"Pc$$CallRpcGiveSkillPoints",0x7EA2A0,points_bytes,NULL,sizeof(points_bytes),NULL,0},5,(void *)points_detour,&points_original},
};
static const wl3_offset_check offsets[]={
    {"","ServerEventInfo_RequestPurchaseSkillLevel","<SaveSlot>k__BackingField",0x28},{"","ServerEventInfo_RequestPurchaseSkillLevel","<Skill>k__BackingField",0x2C},
    {"","ServerEventInfo_RequestPurchaseSkillLevel","<Rank>k__BackingField",0x30},{"","ServerEventInfo_RequestPurchaseSkillLevel","<IgnoreCost>k__BackingField",0x34},
    {"","Pc","runtimeUniqueId",0x360},{"","Pc","displayName",0x3A8},{"","Pc","companionId",0x438},{"","Game","currentState",0x38}
};
static const char *const deps[]={"mod_options","mod_options_gameplay"};
static wl3_feature mod_options_campaign={"mod_options_campaign",0,NULL,0,hooks,WL3_COUNT(hooks),offsets,WL3_COUNT(offsets),post,deps,WL3_COUNT(deps),0,0};
WL3_REGISTER(mod_options_campaign);
