/* Execute the actual runtime mutation gates against deterministic managed/network fixtures. */
#include <windows.h>
static DWORD fixture_tick(void){return 0xF0000000u;}
#define GetTickCount fixture_tick
#include "../src/features/mod_options_gameplay.c"
#include <assert.h>
#include <stdio.h>
static unsigned char game_mem[0x100],pc_mem[0x500],stats_mem[0x200],tm_mem[0x30],dict_mem[0x50],entries_mem[0x40];
static void *roster[1];static int settings_fixture[3],guest_fixture,owner_fixture,combat_fixture,pending_fixture,grant_calls,respec_calls,local_fixture;
static int box_i,earned_fixture=10,level_fixture=3,roster_n=1,campaign_fixture=1,extra_fixture,publish_calls,cost_fixture=6;static bool box_b;
static int state_fixture=2,transition_fixture=13;static bool creation_fixture;
static unsigned char event_mem[16];
int wl3_feature_active(const wl3_feature *f){(void)f;return 1;}
int wl3_mo_value(int i){return settings_fixture[i];}
int wl3_mo_ready(void){return 1;}
int wl3_mo_campaign_lw(void){return campaign_fixture;}
void wl3_mo_campaign_activate(void){if(campaign_fixture==1)campaign_fixture=2;}
int wl3_mo_campaign_extra(void *pc){(void)pc;return extra_fixture;}
void wl3_mo_campaign_grant_scope(int on){(void)on;}
bool own_publish(void *e,bool network){(void)network;if(e==event_mem)++publish_calls;return true;}
int wl3_mo_guest(void){return guest_fixture;}
int wl3_local_faction(void){return local_fixture;}
bool wl3_is_player_faction(int f){return f==0 || f==1 || f==232;}
int wl3_own_faction(void *pc){return pc==pc_mem?owner_fixture:-1;}
bool wl3_own_creation_active(void){return creation_fixture;}
void *own_game(void){return game_mem;}
void *own_singleton(const char *ns,const char *name){(void)ns;return !strcmp(name,"TransitionManager")?tm_mem:stats_mem;}
Il2CppClass *own_class(void *o){return (Il2CppClass *)o;}
int own_count(void *p){return p==roster?roster_n:0;}
void *own_item(void *p,int i){return p==roster && i>=0 && i<roster_n?pc_mem:NULL;}
static bool assign_fixture(Il2CppClass *a,Il2CppClass *b){(void)a;(void)b;return false;}
void *wl3_ui_get(void *o,const char *f){
    if(!o)return NULL;
    if(!strcmp(f,"pcs"))return roster;
    if(!strcmp(f,"learnedSkills"))return dict_mem;
    if(!strcmp(f,"stats") || !strcmp(f,"perks") || !strcmp(f,"abilities") || !strcmp(f,"input"))return stats_mem;
    return NULL;
}
int wl3_ui_read(void *o,const char *f,void *out){
    (void)o;*(int *)out=!strcmp(f,"currentState")?state_fixture:!strcmp(f,"State")?transition_fixture:!strcmp(f,"unconfirmedSkillPointsAllocated")?pending_fixture:
        !strcmp(f,"availableSkillPoints")?OF(int,pc_mem,0x378):!strcmp(f,"baseIntelligence")?1:!strcmp(f,"level")?level_fixture:0;
    return 1;
}
void *wl3_ui_unbox(void *v){return v;}
void *wl3_ui_call(void *o,const char *name,int argc,void **args){(void)name;(void)argc;(void)args;return o;}
void *wl3_ui_invoke(const MethodInfo *m,void *o,void **args){
    (void)o;(void)args;
    if(m==combat_m){box_b=combat_fixture!=0;return &box_b;}
    box_i=m==total_m?earned_fixture:m==cost_m?cost_fixture:42;return &box_i;
}
int wl3_ui_invoke_checked(const MethodInfo *m,void *o,void **args,void **result){
    (void)o;(void)result;
    if(m==rpc_points_m){++grant_calls;OF(int,pc_mem,0x378)+=*(int *)args[0];}
    if(m==rpc_retrain_m)++respec_calls;
    if(m==modified_m && result)*result=event_mem;
    return 1;
}
ptrdiff_t wl3_field_offset(Il2CppClass *c,const char *name){(void)c;return !strcmp(name,"entries")?0x18:0x20;}
uint32_t wl3_gc_handle(Il2CppObject *o,int pinned){(void)pinned;return o?1:0;}
Il2CppObject *wl3_gc_target(uint32_t h){return h?(Il2CppObject *)pc_mem:NULL;}
void wl3_gc_free(uint32_t h){(void)h;}
int wl3_ui_alive(void *p){return p!=NULL;}
int wl3_static_get(Il2CppClass *c,const char *name,void *out){(void)c;(void)name;*(void **)out=pc_mem;return 1;}
Il2CppClass *wl3_class(const char *ns,const char *name){(void)ns;(void)name;return (Il2CppClass *)1;}
const MethodInfo *wl3_method(Il2CppClass *c,const char *name,int argc){(void)c;(void)name;(void)argc;return NULL;}
const MethodInfo *wl3_ui_method_rva(Il2CppClass *c,const char *name,DWORD rva){(void)c;(void)name;(void)rva;return NULL;}
FARPROC wl3_il2cpp_export(const char *name){(void)name;return NULL;}
int wl3_mo_transport_request(const unsigned char *p,size_t n){(void)p;(void)n;return 1;}
void wl3_log(const char *fmt,...){(void)fmt;}
static void scan(void){next_scan=0;next_watch=0;wl3_mo_gameplay_tick();}
int main(void){
    unsigned char request[8]={'M','R',1,0,42,0,0,0};
    combat_m=(const MethodInfo *)1;total_m=(const MethodInfo *)2;cost_m=(const MethodInfo *)3;netid_m=(const MethodInfo *)4;
    rpc_points_m=(const MethodInfo *)5;rpc_retrain_m=(const MethodInfo *)6;modified_m=(const MethodInfo *)7;assignable=assign_fixture;car_class=(Il2CppClass *)8;
    OF(void *,dict_mem,0x18)=entries_mem;OF(int,dict_mem,0x20)=1;OF(size_t,entries_mem,0x18)=1;
    OF(int,entries_mem,0x20)=1;OF(int,entries_mem,0x28)=320;OF(int,entries_mem,0x2C)=3;
    OF(int,pc_mem,0x378)=4;owner_fixture=local_fixture=0;
    scan();assert(grant_calls==0 && OF(int,pc_mem,0x378)==4);assert(!wl3_mo_respec(pc_mem));
    settings_fixture[2]=1;scan();assert(grant_calls==0);scan();assert(grant_calls==1 && OF(int,pc_mem,0x378)==14);
    scan();scan();assert(grant_calls==1); /* actual pending/RPC reconciliation, not just policy */
    /* Actual vanilla ordering: host level changes before its local RpcLeveledUp adds +3.
     * The mod must wait and then add +3, not preemptively add +6 plus vanilla's +3. */
    level_fixture=4;earned_fixture=13;scan();assert(grant_calls==1);
    OF(int,pc_mem,0x378)+=3;scan();assert(grant_calls==1);scan();assert(grant_calls==2 && OF(int,pc_mem,0x378)==20);
    scan();scan();assert(grant_calls==2);
    assert(campaign_fixture==2); /* first time in effect: the campaign locks Lone Wolf on */
    assert(publish_calls>=1);    /* PCModified raised after the grants (t55 F4) */
    /* t55 F8: a level change whose native award never shows up does not get filled by Lone Wolf (here: no 10 s timeout). */
    level_fixture=5;earned_fixture=16;scan();scan();scan();scan();assert(grant_calls==2);
    OF(int,pc_mem,0x378)+=3;scan();scan();assert(grant_calls==3 && OF(int,pc_mem,0x378)==26);
    /* t55 F2 regression "book, then level-up": a doubled book rank worth 6 raises spent by 6 and the ledger by 6.
     * No top-up is needed, and the next level-up still gets its full +3 bonus (rc13 gave 3-6 -> 0). */
    OF(int,dict_mem,0x20)=2;OF(size_t,entries_mem,0x18)=2;OF(int,entries_mem,0x30)=2;OF(int,entries_mem,0x38)=330;OF(int,entries_mem,0x3C)=2;
    extra_fixture=6;scan();scan();scan();assert(grant_calls==3);
    level_fixture=6;earned_fixture=19;scan();OF(int,pc_mem,0x378)+=3;scan();scan();assert(grant_calls==4 && OF(int,pc_mem,0x378)==32);
    scan();scan();assert(grant_calls==4);
    /* t55 F1: 4 rangers/companions -> Lone Wolf inactive, no grant; back to 1 -> resumes. */
    roster_n=4;level_fixture=7;earned_fixture=22;OF(int,pc_mem,0x378)+=3;scan();scan();scan();assert(grant_calls==4);
    roster_n=1;scan();scan();scan();assert(grant_calls==5 && OF(int,pc_mem,0x378)==38);
    settings_fixture[2]=0;scan();assert(grant_calls==5);
    settings_fixture[1]=1;owner_fixture=1;assert(!wl3_mo_respec(pc_mem));assert(respec_calls==0);
    wl3_mo_receive_request(232,request,8);assert(respec_calls==0); /* forged target ownership */
    combat_fixture=1;wl3_mo_receive_request(1,request,8);assert(respec_calls==0);
    combat_fixture=0;pending_fixture=1;wl3_mo_receive_request(1,request,8);assert(respec_calls==0);
    pending_fixture=0;wl3_mo_receive_request(1,request,7);assert(respec_calls==0);
    wl3_mo_receive_request(1,request,8);assert(respec_calls==1);
    wl3_mo_receive_request(1,request,8);assert(respec_calls==1); /* duplicate/rate limit */
    assert(wl3_mo_in_play());
    state_fixture=4;assert(wl3_mo_in_play());
    state_fixture=0;assert(!wl3_mo_in_play());
    state_fixture=2;transition_fixture=12;assert(!wl3_mo_in_play());
    transition_fixture=13;creation_fixture=true;assert(!wl3_mo_in_play());
    creation_fixture=false;
    puts("PASS mod_options actual runtime: off/no writes, native grant once, lock on first effect, PCModified refresh, native-award settle, book then level-up, 4-PC pause, ownership/combat/pending/malformed respec rejection, in play only in Gameplay or WorldMap, InGame, outside character creation");return 0;
}
