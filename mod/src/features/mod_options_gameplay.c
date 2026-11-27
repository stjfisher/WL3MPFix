/* t51 + t59 gameplay: native retraining and native skill-point RPCs, no new save fields here (the campaign
 * marker and ledger are in mod_options_campaign.c). Evidence: re/out/t51_retrain.c, t51_progress.c, t51_update.c.
 * All requests are checked on the host against current ownership and current combat state.
 * t59 changes:
 * - Lone Wolf floor = 2 * native level/Intelligence budget + the campaign's free-skill ledger (wl3_mo_grant2).
 * - Status: Lone Wolf is in effect only while Game.pcs has 1-3 rangers/companions (owner, t51-D6). Session 8
 *   had 4 (Ajax, Alexandra, Lucia, Nova) until Lucia left at 15:01:06, so nothing happened before (t55 F1). The
 *   host now logs every change of that status and the menu shows it (mod_options_ui.c). The first time it is in
 *   effect the campaign locks it on (permanent).
 * - Native Pc.RpcGiveSkillPoints (0x7FA0D0) only adds to availableSkillPoints and raises no event, so the HUD
 *   level-up chevron (PartyPortraitElement.OnPCModified/OnPCGainedLevel -> CheckLevelUpIndicatorState,
 *   re/out/t59_portrait2.c) and open sheets stayed stale after a grant (t55 F4). Every peer now publishes the native
 *   EventInfo_PCModified(pc, retrained=false) (Create 0xD5EBE0, the same event AllocateUnconfirmedSkillPoints and
 *   DoAddPerk raise) when a PC's unspent skill points rise while Lone Wolf is on, and guests log it.
 * - Grant settling (t55 F7/F8): an in-flight grant that is not seen within 30 s is dropped and the PC re-observed;
 *   after a level/Intelligence rise the floor waits (up to 10 s) until the native award is visible in the total. */
#include "own_internal.h"
#include "ui_api.h"
#include "mod_options_api.h"
#include <string.h>
static wl3_feature mod_options_gameplay;
static const MethodInfo *retrain_m,*rpc_retrain_m,*rpc_points_m,*points_m,*total_m,*cost_m,*netid_m,*combat_m,*modified_m;
static Il2CppClass *car_class;
static bool (*assignable)(Il2CppClass *,Il2CppClass *);
static DWORD next_scan,next_watch,last_respec[3];
static int last_status=-2;
static struct {uint32_t root;int earned,total,level,intelligence,extra,target,grant_earned,settled,s_earned,s_total;DWORD grant_at,wait_since;} pending[8];
static struct {uint32_t id;int points;} watch[8];
int wl3_mo_human(void *pc) {return pc && assignable && car_class && !assignable(car_class,own_class(pc)) && wl3_is_player_faction(wl3_own_faction(pc));}
static uint32_t netid(void *pc) {void *v=wl3_ui_unbox(wl3_ui_invoke(netid_m,pc,NULL));return v?*(uint32_t *)v:0;}
static int gameplay(void) {
    void *g=own_game(),*tm=own_singleton("","TransitionManager");int state=-1,transition=-1;
    return g && tm && wl3_ui_read(g,"currentState",&state) && state==2 &&
        wl3_ui_read(tm,"State",&transition) && transition==13 && !wl3_own_creation_active();
}
/* Play includes the world map (GameState 4): world-map XP rewards, books and the Lone Wolf toggle happen there. */
int wl3_mo_in_play(void) {
    void *g=own_game(),*tm=own_singleton("","TransitionManager");int state=-1,transition=-1;
    return g && tm && wl3_ui_read(g,"currentState",&state) && (state==2 || state==4) &&
        wl3_ui_read(tm,"State",&transition) && transition==13 && !wl3_own_creation_active();
}
int wl3_mo_party_humans(void) {
    void *list;int i,n,count=0;
    if(!wl3_feature_active(&mod_options_gameplay) || !(list=wl3_ui_get(own_game(),"pcs")))return -1;
    n=own_count(list);if(n<1 || n>7)return -1;
    for(i=0;i<n;++i)if(wl3_mo_human(own_item(list,i)))++count;
    return count;
}
int wl3_mo_lone_active(int count) {
    return wl3_feature_active(&mod_options_gameplay) && !wl3_mo_guest() && wl3_mo_campaign_lw()>=WL3_MO_LW_ON &&
           wl3_mo_value(WL3_MO_LONE) && count>=1 && count<=3 && wl3_mo_in_play();
}
static int fighting(void *pc) {
    void *g=own_game(),*list=wl3_ui_get(g,"pcs"),*v;int i;
    if(!pc || !list)return 1;
    for(i=0;i<own_count(list);++i) {
        v=wl3_ui_unbox(wl3_ui_invoke(combat_m,own_item(list,i),NULL));
        if(!v || *(bool *)v)return 1;
    }
    return 0;
}
static void *party_input(void) {void *lp=NULL;wl3_static_get(wl3_class("","LocalPlayer"),"instance",&lp);return wl3_ui_get(lp,"input");}
static int is_party_pc(void *pc) {
    void *list=wl3_ui_get(own_game(),"pcs");int i;
    for(i=0;i<own_count(list);++i)if(own_item(list,i)==pc)return 1;
    return 0;
}
/* NULL = permitted, otherwise the reason (logged on the host when a request is refused). */
static const char *refusal(void *pc,int sender) {
    int unconfirmed=0;
    if(!wl3_feature_active(&mod_options_gameplay))return "feature inactive";
    if(!wl3_mo_value(WL3_MO_RESPEC))return "Free Respec is off";
    if(!gameplay())return "not in gameplay";
    if(!wl3_mo_human(pc) || !is_party_pc(pc) || !netid(pc))return "not a party ranger/companion";
    if(!wl3_ui_read(pc,"unconfirmedSkillPointsAllocated",&unconfirmed))return "character state unreadable";
    if(unconfirmed)return "unconfirmed skill points are pending";
    if(fighting(pc))return "the party is in combat";
    if(!wl3_mo_may_respec(1,sender,wl3_own_faction(pc),0,0))return "the character belongs to another player";
    return NULL;
}
static int permitted(void *pc,int sender) {return refusal(pc,sender)==NULL;}
static int host_respec(void *pc,int sender) {
    DWORD now=GetTickCount();int slot=sender==0?0:sender==1?1:2;void *args[1],*input;const char *why=refusal(pc,sender);
    if(!why && last_respec[slot] && now-last_respec[slot]<2000)why="rate limited (one per 2 s)";
    if(!why && wl3_mo_guest())why="not the host";
    if(!why && (!wl3_ui_get(pc,"stats") || !wl3_ui_get(pc,"learnedSkills") || !wl3_ui_get(pc,"perks") || !wl3_ui_get(pc,"abilities")))why="character data missing";
    if(why) {wl3_log("mod_options: free respec refused netId=%u controller=%d: %s",pc?netid(pc):0,sender,why);return 0;}
    args[0]=wl3_ui_call(pc,"get_gameObject",0,NULL);input=party_input();
    if(!input || !args[0]){wl3_log("mod_options: free respec refused: no local party input");return 0;}
    last_respec[slot]=now;
    /* The game's own reliable RPC includes its local host client, as in the paid retrain path.
     * No money operation or IncreaseRetrainingCost RPC is issued. */
    if(!wl3_ui_invoke_checked(rpc_retrain_m,input,args,NULL))return 0;
    wl3_log("mod_options: native free respec accepted netId=%u controller=%d",netid(pc),sender);
    return 1;
}
int wl3_mo_can_respec(void *pc) {return permitted(pc,wl3_local_faction());}
int wl3_mo_respec(void *pc) {
    unsigned char p[8]={'M','R',1,0,0,0,0,0};uint32_t id;const char *why=refusal(pc,wl3_local_faction());
    if(why){wl3_log("mod_options: Respec not sent: %s",why);return 0;}
    if(!wl3_mo_guest())return host_respec(pc,wl3_local_faction());
    id=netid(pc);if(!id)return 0;memcpy(p+4,&id,4);
    if(!wl3_mo_transport_request(p,sizeof(p))){wl3_log("mod_options: Respec request could not be sent to the host");return 0;}
    wl3_log("mod_options: Respec request sent to the host netId=%u",id);return 1;
}
void wl3_mo_receive_request(int sender,const unsigned char *p,size_t n) {
    uint32_t id;void *list,*pc;int i;
    if(wl3_mo_guest() || !p || n!=8 || p[0]!='M' || p[1]!='R' || p[2]!=1 || p[3] || (sender!=1 && sender!=232))return;
    memcpy(&id,p+4,4);if(!id)return;list=wl3_ui_get(own_game(),"pcs");
    for(i=0;i<own_count(list);++i)if((pc=own_item(list,i))!=NULL && netid(pc)==id) {(void)host_respec(pc,sender);return;}
    wl3_log("mod_options: free respec refused netId=%u controller=%d: no such party character",id,sender);
}
static int spent_points(void *pc,int *out) {
    void *dict=wl3_ui_get(pc,"learnedSkills"),*entries,*manager=own_singleton("","SkillManager"),*args[3],*v;
    int count,i,total=0,skill,level,zero=0,cost;
    if(!dict || !manager || wl3_field_offset(own_class(dict),"entries")!=0x18 || wl3_field_offset(own_class(dict),"count")!=0x20)return 0;
    entries=OF(void *,dict,0x18);count=OF(int,dict,0x20);
    if(count<0 || count>64 || (count && (!entries || (size_t)count>OF(size_t,entries,0x18))))return 0;
    for(i=0;i<count;++i) {
        char *e=(char *)entries+0x20+(size_t)i*16;
        if(OF(int,e,0)<0)continue;
        skill=OF(int,e,8);level=OF(int,e,12);if(!wl3_mo_skill_id(skill) || level<0 || level>10)return 0;
        args[0]=&skill;args[1]=&level;args[2]=&zero;
        v=wl3_ui_unbox(wl3_ui_invoke(cost_m,manager,args));if(!v || (cost=*(int *)v)<0 || cost>1000)return 0;
        total+=cost;
    }
    *out=total;return 1;
}
int wl3_mo_budget(void *pc,int *spent,int *earned) {
    void *stats,*v,*args[2];int intelligence,level;
    if(!wl3_feature_active(&mod_options_gameplay) || !pc || !spent || !earned || !(stats=wl3_ui_get(pc,"stats")) ||
       !spent_points(pc,spent) || !wl3_ui_read(stats,"baseIntelligence",&intelligence) || !wl3_ui_read(pc,"level",&level))return 0;
    args[0]=&intelligence;args[1]=&level;v=wl3_ui_unbox(wl3_ui_invoke(total_m,NULL,args));if(!v)return 0;
    *earned=*(int *)v;return 1;
}
static void release(int j) {if(pending[j].root)wl3_gc_free(pending[j].root);memset(&pending[j],0,sizeof(pending[j]));}
/* Every peer: raise the native refresh event when unspent skill points rise while Lone Wolf is on. */
static void watch_points(void) {
    DWORD now=GetTickCount();void *list,*pc,*e,*args[3];int i,j,n,points;uint32_t id;bool no=false;
    if(next_watch && (int)(now-next_watch)<0)return;
    next_watch=now+400;
    if(!wl3_mo_value(WL3_MO_LONE) || !wl3_mo_in_play()){memset(watch,0,sizeof(watch));return;}
    list=wl3_ui_get(own_game(),"pcs");n=own_count(list);if(n<1 || n>7)return;
    for(i=0;i<n;++i) {
        pc=own_item(list,i);if(!wl3_mo_human(pc) || !(id=netid(pc)) || !wl3_ui_read(pc,"availableSkillPoints",&points))continue;
        for(j=0;j<8 && watch[j].id!=id;++j);
        if(j==8){for(j=0;j<8 && watch[j].id;++j);if(j==8)continue;watch[j].id=id;watch[j].points=points;continue;}
        if(points>watch[j].points) {
            args[0]=pc;args[1]=&no;args[2]=NULL;
            if(modified_m && wl3_ui_invoke_checked(modified_m,NULL,args,&e) && e)(void)own_publish(e,false);
            if(wl3_mo_guest())wl3_log("mod_options: Lone Wolf: netId=%u now has %d unspent skill points (+%d); character sheet refreshed",id,points,points-watch[j].points);
        }
        watch[j].points=points;
    }
}
static void lone_wolf(void) {
    DWORD now=GetTickCount();void *list,*pc,*stats,*v,*args[2];int i,j,n,count,spent,available,intelligence,level,earned,extra,grant,total,status;uint64_t ticket=0;
    if(next_scan && (int)(now-next_scan)<0)return;
    next_scan=now+500;
    if(!wl3_mo_in_play())return;
    list=wl3_ui_get(own_game(),"pcs");n=own_count(list);count=wl3_mo_party_humans();
    status=!wl3_mo_value(WL3_MO_LONE)?-1:count;
    if(status!=last_status) {
        if(status>3)wl3_log("mod_options: Lone Wolf inactive: %d characters in the squad (needs 3 or fewer); it resumes when the squad is 3 or fewer",count);
        else if(status>=1)wl3_log("mod_options: Lone Wolf in effect for a squad of %d",count);
        last_status=status;
    }
    for(j=0;j<8;++j)if(pending[j].root && !is_party_pc(wl3_gc_target(pending[j].root)))release(j);
    if(!wl3_mo_lone_active(count))return;
    wl3_mo_campaign_activate();
    for(i=0;i<n;++i) {
        pc=own_item(list,i);if(!wl3_mo_human(pc) || !netid(pc))continue;
        stats=wl3_ui_get(pc,"stats");if(!stats || !spent_points(pc,&spent))continue;
        if(!wl3_ui_read(pc,"availableSkillPoints",&available) || !wl3_ui_read(stats,"baseIntelligence",&intelligence) || !wl3_ui_read(pc,"level",&level))continue;
        if(level<1 || level>100 || intelligence<1 || intelligence>100)continue;
        if(available<0 || available>100000 || spent<0 || spent>100000)continue;total=available+spent;
        args[0]=&intelligence;args[1]=&level;v=wl3_ui_unbox(wl3_ui_invoke(total_m,NULL,args));if(!v)continue;earned=*(int *)v;
        extra=wl3_mo_campaign_extra(pc);
        for(j=0;j<8;++j)if(pending[j].root && wl3_gc_target(pending[j].root)==pc)break;
        if(j==8) {
            for(j=0;j<8 && pending[j].root;++j);if(j==8)continue;
            pending[j].root=wl3_gc_handle(pc,0);if(!pending[j].root)continue;
            pending[j].earned=earned;pending[j].total=total;pending[j].level=level;pending[j].intelligence=intelligence;pending[j].extra=extra;continue;
        }
        if(pending[j].target) {
            /* Vanilla can reset Intelligence during a respec after the grant's RPC, or level up.
             * The original budget changes by exactly that native earned delta; it is not an absent grant. */
            if(total>=pending[j].target+earned-pending[j].grant_earned) {
                pending[j].target=0;pending[j].settled=1;pending[j].s_earned=earned;pending[j].s_total=total;
            } else if(now-pending[j].grant_at>30000) {
                wl3_log("mod_options: Lone Wolf grant netId=%u not seen after 30 s; observing again",netid(pc));pending[j].target=0;
            } else continue;
            pending[j].earned=earned;pending[j].total=total;pending[j].level=level;pending[j].intelligence=intelligence;pending[j].extra=extra;continue;
        }
        /* LevelUp_Server writes level BEFORE CallRpcLeveledUp adds its points (t51_retrain.c:655-825).
         * Require two identical 500-ms observations, so the normal award/purchase RPC settles first. */
        if(pending[j].earned!=earned || pending[j].total!=total || pending[j].level!=level || pending[j].intelligence!=intelligence || pending[j].extra!=extra) {
            pending[j].earned=earned;pending[j].total=total;pending[j].level=level;pending[j].intelligence=intelligence;pending[j].extra=extra;continue;
        }
        /* t55 F8: after a native budget rise, wait until the native award itself is visible (max 10 s). */
        if(pending[j].settled && earned>pending[j].s_earned && total-pending[j].s_total<earned-pending[j].s_earned) {
            if(!pending[j].wait_since)pending[j].wait_since=now?now:1;
            if(now-pending[j].wait_since<10000)continue;
            wl3_log("mod_options: Lone Wolf netId=%u: native award not visible after 10 s; filling the floor anyway",netid(pc));
        }
        pending[j].wait_since=0;
        grant=wl3_mo_grant2(1,count,earned,extra,available,spent);
        if(!grant){pending[j].settled=1;pending[j].s_earned=earned;pending[j].s_total=total;continue;}
        pending[j].target=total+grant;pending[j].grant_earned=earned;pending[j].grant_at=now;
        args[0]=&grant;args[1]=&ticket;
        wl3_mo_campaign_grant_scope(1);
        if(!wl3_ui_invoke_checked(rpc_points_m,pc,args,NULL)){wl3_mo_campaign_grant_scope(0);pending[j].target=0;continue;}
        wl3_mo_campaign_grant_scope(0);
        wl3_log("mod_options: Lone Wolf netId=%u +%d (total %d -> %d, native earned %d, free extra %d, party %d)",netid(pc),grant,total,total+grant,earned,extra,count);
    }
}
void wl3_mo_gameplay_tick(void) {
    if(!wl3_feature_active(&mod_options_gameplay))return;
    watch_points();
    if(!wl3_mo_guest())lone_wolf();
}
static const MethodInfo *exact(const char *ns,const char *cls,const char *name,DWORD rva) {return wl3_ui_method_rva(wl3_class(ns,cls),name,rva);}
static int post(void) {
    retrain_m=exact("","RetrainCharacterUtil","RetrainPc",0xA72AB0);
    rpc_retrain_m=exact("","LocalPlayerPartyInput","CallRpcRetrainPc",0xC2F620);
    rpc_points_m=exact("","Pc","CallRpcGiveSkillPoints",0x7EA2A0);
    points_m=exact("","Pc","RpcGiveSkillPoints",0x7FA0D0);
    total_m=exact("","Stats","GetTotalSkillPoints",0x105BCD0);
    cost_m=exact("","SkillManager","GetCostForSkill",0x2B7A8D0);
    modified_m=exact("","EventInfo_PCModified","Create",0xD5EBE0);
    netid_m=wl3_method(wl3_class("UnityEngine.Networking","NetworkBehaviour"),"get_netId",0);
    combat_m=wl3_method(wl3_class("","Mob"),"get_isInCombat",0);car_class=wl3_class("","Car");
    assignable=(bool (*)(Il2CppClass *,Il2CppClass *))wl3_il2cpp_export("il2cpp_class_is_assignable_from");
    return retrain_m && rpc_retrain_m && rpc_points_m && points_m && total_m && cost_m && modified_m && netid_m && combat_m && car_class && assignable;
}
static const wl3_offset_check offsets[]={
    {"","Pc","learnedSkills",0x370},{"","Pc","availableSkillPoints",0x378},{"","Pc","unconfirmedSkillPointsAllocated",0x388},
    {"","Pc","availableAttributePoints",0x38C},{"","Mob","level",0x78},{"","Stats","baseIntelligence",0x34},
    {"","Game","pcs",0x78},{"","TransitionManager","State",0x20}
};
/* The native LifeCycleManager.LateUpdate index == Count correction that respec exposed is the
 * standalone lcm_bound_fix feature (lcm_bound_fix.c): it is a vanilla defect seen without respec. */
static const char *const deps[]={"mod_options"};
static wl3_feature mod_options_gameplay={"mod_options_gameplay",0,NULL,0,NULL,0,offsets,WL3_COUNT(offsets),post,deps,WL3_COUNT(deps),0,0};
WL3_REGISTER(mod_options_gameplay);
