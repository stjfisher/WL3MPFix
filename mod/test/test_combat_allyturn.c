/* combat_allyturn: the pure rules over 2P and 3P fight snapshots, the ally-turn book, the real detours on synthetic
 * CombatZone/Mob/List objects laid out at the checked offsets, with the game's originals replaced by recording
 * stand-ins, and kept turns run through the turn-loop model (turn_loop_model.h) with a model of
 * SwitchToNextGroup_Server's skip path. Never runs game code. */
#include "../src/features/combat_allyturn.c"
#include <assert.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include "turn_loop_model.h"

static int active=1,logs,absent=-1;
static char output[16384],last_line[1024],line_before[1024];
int wl3_feature_active(const wl3_feature *f){(void)f;return active;}
bool wl3_is_player_faction(int f){return f==0 || f==1 || f==232;}
bool wl3_is_guest_faction(int f){return f==1 || f==232;}
bool wl3_player_present(int f){return wl3_is_player_faction(f) && f!=absent;}
static void append(const char *fmt,va_list args) {
    size_t used=strlen(output),n;
    memcpy(line_before,last_line,sizeof(last_line));
    vsnprintf(last_line,sizeof(last_line),fmt,args);n=strlen(last_line);
    if(used+n+2<sizeof(output)){memcpy(output+used,last_line,n);output[used+n]='\n';output[used+n+1]=0;}
}
void wl3_log(const char *fmt,...){va_list a;++logs;va_start(a,fmt);append(fmt,a);va_end(a);}
void wl3_debug(const char *fmt,...){(void)fmt;}
Il2CppClass *wl3_class(const char *ns,const char *name){(void)ns;(void)name;return NULL;}
FARPROC wl3_il2cpp_export(const char *name){(void)name;return NULL;}
ptrdiff_t wl3_field_offset(Il2CppClass *c,const char *name){(void)c;(void)name;return -1;}
void wl3_combat_turnstart_set_turn_keeper(bool (*keeper)(void *zone)){(void)keeper;}
void wl3_combat_turnflow_set_end_command_filter(const char *(*refusal)(void *zone,int faction)){(void)refusal;}

static int remove_calls,switch_calls,current_calls;static void *last_zone,*current_result;static int last_faction;
static const MethodInfo *last_method;
static void remove_stub(void *zone,int faction,const MethodInfo *m){++remove_calls;last_zone=zone;last_faction=faction;last_method=m;}
static void *current_stub(void *zone,const MethodInfo *m){++current_calls;last_zone=zone;last_method=m;return current_result;}
static void (*switch_behaviour)(void *zone,const MethodInfo *m);
static void switch_stub(void *zone,const MethodInfo *m) {
    ++switch_calls;last_zone=zone;last_method=m;
    if(switch_behaviour)switch_behaviour(zone,m);
}
void *wl3_rva(DWORD rva) {
    return rva==REMOVE_FACTION_RVA?(void *)remove_stub:rva==GET_CURRENT_MOB_RVA?(void *)current_stub:rva==SWITCH_RVA?(void *)switch_stub:NULL;
}
#define METHOD ((const MethodInfo *)(uintptr_t)0x77)

/* ---- pure rule ---------------------------------------------------------------------------------------------------- */
#define M(f,s) {(f),(s),false}
#define CAR(s) {0,(s),true}
static wl3_allyturn_verdict decide(int faction,bool in_order,bool present,const wl3_allyturn_mob *pcs,size_t pc_count,
                                   const wl3_allyturn_mob *npcs,size_t npc_count) {
    wl3_allyturn_fight fight={faction,wl3_is_player_faction(faction),in_order,present,pcs,pc_count,npcs,npc_count};
    return wl3_allyturn_decide(&fight);
}
#define DECIDE(f,order,pcs,npcs) decide((f),(order),true,(pcs),WL3_COUNT(pcs),(npcs),WL3_COUNT(npcs))
#define DECIDE_ABSENT(f,pcs,npcs) decide((f),true,false,(pcs),WL3_COUNT(pcs),(npcs),WL3_COUNT(npcs))
static void test_rule(void) {
    /* 2P: the host's two characters downed or one of them incapacitated, its turret standing, the guest standing */
    const wl3_allyturn_mob host_down[]={M(0,1),M(0,1),M(1,0),M(1,0)},host_mixed[]={M(0,1),M(0,3),M(1,0)};
    const wl3_allyturn_mob host_incap[]={M(0,3),M(0,3),M(1,0)};
    const wl3_allyturn_mob host_turret[]={M(4,0),M(0,0),M(4,2)},guest_turret[]={M(1,0),M(4,0)},dead_turret[]={M(0,2),M(4,0)};
    const wl3_allyturn_mob no_npcs[]={M(4,1)};
    assert(DECIDE(0,true,host_down,host_turret)==WL3_ALLYTURN_KEEP);
    assert(DECIDE(0,true,host_mixed,host_turret)==WL3_ALLYTURN_KEEP);
    assert(DECIDE(0,true,host_incap,host_turret)==WL3_ALLYTURN_KEEP);
    /* the allies have to be the turn's faction's, and standing */
    assert(DECIDE(0,true,host_down,guest_turret)==WL3_ALLYTURN_NO_ALLY);
    assert(DECIDE(0,true,host_down,dead_turret)==WL3_ALLYTURN_NO_ALLY);
    assert(DECIDE(0,true,host_down,no_npcs)==WL3_ALLYTURN_NO_ALLY);
    /* the guest's turn mirrors it */
    {const wl3_allyturn_mob guest_down[]={M(0,0),M(1,1)},both_turrets[]={M(0,0),M(1,0),M(4,0)};
     assert(DECIDE(1,true,guest_down,both_turrets)==WL3_ALLYTURN_KEEP);
     assert(DECIDE(1,true,guest_down,host_turret)==WL3_ALLYTURN_NO_ALLY);}
    /* someone of the faction standing = a normal turn, whatever stands with it; the faction's standing car too */
    {const wl3_allyturn_mob one_up[]={M(0,1),M(0,0),M(1,0)},car_up[]={M(0,1),CAR(0),M(1,0)},car_down[]={M(0,1),CAR(2),M(1,0)};
     assert(DECIDE(0,true,one_up,host_turret)==WL3_ALLYTURN_OWNER_STANDING);
     assert(DECIDE(0,true,car_up,host_turret)==WL3_ALLYTURN_OWNER_STANDING);
     assert(DECIDE(0,true,car_down,host_turret)==WL3_ALLYTURN_KEEP);}
    /* nobody of the party stands in this fight (a standing car is not a character): the base game ends the fight */
    {const wl3_allyturn_mob all_down[]={M(0,1),M(1,1)},only_car[]={M(0,1),M(1,3),CAR(0)};
     const wl3_allyturn_mob car_of_guest_turn[]={M(1,1),M(0,3),CAR(0)};
     const wl3_allyturn_mob guest_turret_up[]={M(1,0)};
     assert(DECIDE(0,true,all_down,host_turret)==WL3_ALLYTURN_PARTY_DOWN);
     assert(DECIDE(1,true,only_car,guest_turret_up)==WL3_ALLYTURN_PARTY_DOWN);
     assert(DECIDE(1,true,car_of_guest_turn,guest_turret_up)==WL3_ALLYTURN_PARTY_DOWN);}
    /* no character of the faction is down in this fight (none here, or only dead ones): no turn for a lone turret */
    {const wl3_allyturn_mob none_here[]={M(1,0)},dead_only[]={M(0,2),M(1,0)};
     assert(DECIDE(0,true,none_here,host_turret)==WL3_ALLYTURN_NONE_DOWN);
     assert(DECIDE(0,true,dead_only,host_turret)==WL3_ALLYTURN_NONE_DOWN);}
    /* the faction's player isn't connected: never kept */
    {const wl3_allyturn_mob b_down[]={M(0,0),M(1,0),M(232,1)},b_turret[]={M(232,0)};
     assert(DECIDE(232,true,b_down,b_turret)==WL3_ALLYTURN_KEEP);
     assert(DECIDE_ABSENT(232,b_down,b_turret)==WL3_ALLYTURN_PLAYER_ABSENT);}
    /* 3P: guest B downed with its turret, guest A standing; NPC factions and factions out of the order never */
    {const wl3_allyturn_mob b_down[]={M(0,1),M(1,0),M(232,1)},b_turret[]={M(4,0),M(232,0)},npc_turn[]={M(4,0)};
     assert(DECIDE(232,true,b_down,b_turret)==WL3_ALLYTURN_KEEP);
     assert(DECIDE(232,false,b_down,b_turret)==WL3_ALLYTURN_LEFT_ORDER);
     assert(DECIDE(4,true,b_down,npc_turn)==WL3_ALLYTURN_NOT_PLAYER);
     assert(DECIDE(0,true,b_down,b_turret)==WL3_ALLYTURN_NO_ALLY);}
    for(int v=WL3_ALLYTURN_NOT_PLAYER;v<=WL3_ALLYTURN_KEEP;++v)assert(strcmp(wl3_allyturn_verdict_name((wl3_allyturn_verdict)v),"?"));
}
static void test_allies(void) {
    const wl3_allyturn_mob npcs[]={M(4,0),M(0,2),M(232,0),M(0,0),M(0,0)};
    assert(wl3_allyturn_standing_allies(npcs,WL3_COUNT(npcs),0)==2);
    assert(wl3_allyturn_standing_allies(npcs,WL3_COUNT(npcs),232)==1);
    assert(wl3_allyturn_standing_allies(npcs,WL3_COUNT(npcs),1)==0);
    assert(wl3_allyturn_first_ally(npcs,WL3_COUNT(npcs),0)==3);
    assert(wl3_allyturn_first_ally(npcs,WL3_COUNT(npcs),1)==-1);
    assert(wl3_allyturn_first_ally(npcs,0,0)==-1);
}
static void test_stand_in(void) {
    assert(wl3_allyturn_needs_stand_in(true,false,-1,0));
    assert(wl3_allyturn_needs_stand_in(true,true,1,0));
    assert(!wl3_allyturn_needs_stand_in(true,true,0,0));
    assert(!wl3_allyturn_needs_stand_in(false,false,-1,0));
    assert(!wl3_allyturn_needs_stand_in(false,true,1,0));
}
static void test_end_rule(void) {
    assert(wl3_allyturn_judge_end_command(1,1,false)==WL3_ALLYTURN_END_ACCEPT);
    assert(wl3_allyturn_judge_end_command(1,1,true)==WL3_ALLYTURN_END_TURN_ENDED);
    assert(wl3_allyturn_judge_end_command(1,0,false)==WL3_ALLYTURN_END_NOT_CURRENT);
    assert(wl3_allyturn_judge_end_command(1,0,true)==WL3_ALLYTURN_END_NOT_CURRENT);
    assert(wl3_allyturn_judge_end_command(232,5,false)==WL3_ALLYTURN_END_NOT_CURRENT);
    for(int v=WL3_ALLYTURN_END_ACCEPT;v<=WL3_ALLYTURN_END_TURN_ENDED;++v)assert(strcmp(wl3_allyturn_end_verdict_name((wl3_allyturn_end_verdict)v),"?"));
    assert(strcmp(wl3_allyturn_end_verdict_name(WL3_ALLYTURN_END_NOT_CURRENT),wl3_allyturn_end_verdict_name(WL3_ALLYTURN_END_TURN_ENDED)));
}
static void test_book(void) {
    wl3_allyturn_book b;memset(&b,0,sizeof(b));
    wl3_allyturn_book_start(&b,0x100,0,3,1);
    assert(wl3_allyturn_book_find(&b,0x100,0,3) && wl3_allyturn_book_find(&b,0x100,0,3)->allies==1);
    /* a later turn of the same fight no longer matches: another faction, or the same one a round later */
    assert(!wl3_allyturn_book_find(&b,0x100,1,3) && !wl3_allyturn_book_find(&b,0x100,0,4) && !wl3_allyturn_book_find(&b,0x200,0,3));
    assert(!wl3_allyturn_book_find(&b,0,0,0));
    /* one entry per fight: a new turn of that fight replaces it */
    wl3_allyturn_book_start(&b,0x100,1,3,2);
    assert(!wl3_allyturn_book_find(&b,0x100,0,3) && wl3_allyturn_book_find(&b,0x100,1,3)->allies==2);
    wl3_allyturn_book_start(&b,0x200,232,7,1);
    assert(wl3_allyturn_book_find(&b,0x100,1,3) && wl3_allyturn_book_find(&b,0x200,232,7));
    wl3_allyturn_book_end(&b,0x100);
    assert(!wl3_allyturn_book_find(&b,0x100,1,3) && wl3_allyturn_book_find(&b,0x200,232,7));
    /* more fights than slots: the newest is always found */
    for(uintptr_t z=1;z<=2*WL3_ALLYTURN_ZONES+1;++z){wl3_allyturn_book_start(&b,0x1000+z,0,1,1);assert(wl3_allyturn_book_find(&b,0x1000+z,0,1));}
}

/* ---- detours on synthetic objects --------------------------------------------------------------------------------- */
typedef struct { unsigned char head[0x10]; void *items; int size, version; } fake_list;
typedef struct { unsigned char head[0x18]; size_t length; void *element[16]; } fake_array;
typedef struct { unsigned char head[0x18]; size_t length; int value[16]; } fake_int_array;
static unsigned char zone[0x200];
static unsigned char mobs[16][0x200];
static fake_list npcs_list,pcs_list,downed_list,incap_list,order_list;
static fake_array npcs_items,pcs_items,downed_items,incap_items;
static fake_int_array order_items;
static int next_mob;
static turn_loop loop;
static void *mob(int faction,unsigned char state) {
    unsigned char *m=mobs[next_mob++];memset(m,0,0x200);
    F(int,m,MOB_FACTION)=faction;F(unsigned char,m,MOB_STATE)=state;return m;
}
static void attach_list(fake_list *l,void *items,size_t field){l->items=items;l->size=0;F(void *,zone,field)=l;}
static void add(fake_list *l,void *m){fake_array *a=l->items;a->element[l->size++]=m;a->length=16;}
static void add_faction(int f){order_items.value[order_list.size++]=f;order_items.length=16;}
static void fight(int current,int round) {
    memset(zone,0,sizeof(zone));next_mob=0;
    attach_list(&npcs_list,&npcs_items,ZONE_NPCS);attach_list(&pcs_list,&pcs_items,ZONE_PCS);attach_list(&downed_list,&downed_items,ZONE_DOWNED);
    attach_list(&incap_list,&incap_items,ZONE_INCAPACITATED);attach_list(&order_list,&order_items,ZONE_ORDER);
    F(int,zone,ZONE_CURRENT)=current;F(int,zone,ZONE_ROUND)=round;
}
static void drop_faction(int f) {
    int kept=0;
    for(int i=0;i<order_list.size;++i)if(order_items.value[i]!=f)order_items.value[kept++]=order_items.value[i];
    order_list.size=kept;
}
static void reset(void) {
    memset(&book,0,sizeof(book));memset(&removal,0,sizeof(removal));
    kept_lines=stayed_lines=declined_lines=absent_lines=stand_in_lines=ended_lines=0;
    remove_calls=switch_calls=current_calls=logs=0;output[0]=last_line[0]=line_before[0]=0;
    last_zone=NULL;last_method=NULL;current_result=NULL;active=1;absent=-1;switch_behaviour=NULL;memset(&loop,0,sizeof(loop));
}
/* 2P host turn: the host's two characters downed, its turret standing (and an enemy), the guest standing. */
static void *host_downed_with_turret(void) {
    void *turret;
    fight(0,2);add_faction(0);add_faction(1);add_faction(4);
    add(&downed_list,mob(0,1));add(&downed_list,mob(0,1));add(&pcs_list,mob(1,0));
    add(&npcs_list,mob(4,0));turret=mob(0,0);add(&npcs_list,turret);
    return turret;
}
/* 3P guest B's turn: B downed with its turret standing, the host and guest A standing. */
static void guest_b_downed_with_turret(void) {
    fight(232,2);add_faction(0);add_faction(1);add_faction(232);add_faction(5);
    add(&pcs_list,mob(0,0));add(&pcs_list,mob(1,0));add(&downed_list,mob(232,1));
    add(&npcs_list,mob(5,0));add(&npcs_list,mob(232,0));
}
static bool refused_as(void *z,int faction,const char *reason) {
    const char *refusal=end_command_refusal(z,faction);
    return refusal && !strcmp(refusal,reason);
}
static void test_take_turn(void) {
    reset();host_downed_with_turret();
    assert(take_ally_turn(zone));
    assert(F(bool,zone,ZONE_REQUESTED) && wl3_allyturn_book_find(&book,(uintptr_t)zone,0,2));
    assert(logs==1 && strstr(output,"faction 0 has nobody standing") && strstr(output,"1 of its NPC allies"));
    /* turret destroyed: the base game's skip; nothing written */
    reset();host_downed_with_turret();F(unsigned char,mobs[4],MOB_STATE)=2;
    assert(!take_ally_turn(zone) && !F(bool,zone,ZONE_REQUESTED) && !wl3_allyturn_book_find(&book,(uintptr_t)zone,0,2) && logs==0);
    /* the guest went down too: nobody of the party stands here; logged once, nothing written */
    reset();host_downed_with_turret();F(unsigned char,mobs[2],MOB_STATE)=1;
    assert(!take_ally_turn(zone) && !F(bool,zone,ZONE_REQUESTED) && logs==1 && strstr(output,"nobody of the party stands"));
    /* guest B isn't connected: no kept turn; logged once */
    reset();guest_b_downed_with_turret();
    assert(take_ally_turn(zone));
    reset();guest_b_downed_with_turret();absent=232;
    assert(!take_ally_turn(zone) && !F(bool,zone,ZONE_REQUESTED) && logs==1 && strstr(output,"faction 232's player is not connected"));
    /* the faction is no longer in factionsInCombat */
    reset();host_downed_with_turret();drop_faction(0);
    assert(!take_ally_turn(zone) && !F(bool,zone,ZONE_REQUESTED));
    /* the guest's turn with only the host's car standing: the car is not a character, so nobody of the party stands */
    reset();fight(1,2);add_faction(0);add_faction(1);add_faction(4);
    {void *car=mob(0,0);add(&pcs_list,car);F(void *,zone,ZONE_CAR)=car;}
    add(&downed_list,mob(0,1));add(&downed_list,mob(1,1));add(&npcs_list,mob(4,0));add(&npcs_list,mob(1,0));
    assert(!take_ally_turn(zone) && !F(bool,zone,ZONE_REQUESTED) && logs==1 && strstr(output,"nobody of the party stands"));
    /* inactive: no decision at all */
    reset();host_downed_with_turret();active=0;
    assert(!take_ally_turn(zone) && !F(bool,zone,ZONE_REQUESTED) && logs==0);
    assert(!take_ally_turn(NULL));
}
static void test_remove(void) {
    /* everyone of the host incapacitated, turret standing: the removal is not sent, and the turn is then kept */
    reset();host_downed_with_turret();F(unsigned char,mobs[0],MOB_STATE)=3;F(unsigned char,mobs[1],MOB_STATE)=3;
    remove_call(zone,0,METHOD);
    assert(remove_calls==0 && logs==1 && strstr(output,"stays in the turn order"));
    assert(take_ally_turn(zone) && F(bool,zone,ZONE_REQUESTED));
    /* no ally: the removal goes out unchanged, and that faction's turn is not started in the same turn change even
     * if an ally shows up before the turn-start gate (the list still holds the faction until the RPC runs) */
    reset();host_downed_with_turret();F(unsigned char,mobs[0],MOB_STATE)=3;F(unsigned char,mobs[1],MOB_STATE)=3;
    F(unsigned char,mobs[4],MOB_STATE)=2;
    remove_call(zone,0,METHOD);
    assert(remove_calls==1 && last_zone==zone && last_faction==0 && last_method==METHOD && logs==0);
    F(unsigned char,mobs[4],MOB_STATE)=0;
    assert(!take_ally_turn(zone) && !F(bool,zone,ZONE_REQUESTED));
    /* the record is consumed: the next turn change judges again */
    assert(take_ally_turn(zone));
    /* the removal goes out while allies stand: the reason is logged once, here, and the gate adds no info line */
    reset();guest_b_downed_with_turret();F(unsigned char,mobs[2],MOB_STATE)=3;
    {void *b=mobs[2];downed_list.size=0;add(&incap_list,b);}
    absent=232;remove_call(zone,232,METHOD);
    assert(remove_calls==1 && logs==1 && strstr(output,"faction 232's player is not connected"));
    assert(!take_ally_turn(zone) && logs==1);
    reset();host_downed_with_turret();F(unsigned char,mobs[0],MOB_STATE)=3;F(unsigned char,mobs[1],MOB_STATE)=3;
    F(unsigned char,mobs[2],MOB_STATE)=3;remove_call(zone,0,METHOD);
    assert(remove_calls==1 && logs==1 && strstr(output,"nobody of the party stands"));
    /* inactive: always the original */
    reset();host_downed_with_turret();active=0;remove_call(zone,0,METHOD);assert(remove_calls==1);
}
static void test_current_mob(void) {
    void *turret,*guest_pc;
    /* outside an ally turn the base game's result is returned untouched, NULL included */
    reset();turret=host_downed_with_turret();guest_pc=mobs[2];
    assert(current_mob_call(zone,METHOD)==NULL && current_calls==1 && last_method==METHOD);
    current_result=guest_pc;assert(current_mob_call(zone,METHOD)==guest_pc);
    /* in the ally turn: NULL or another faction's mob -> the turn's turret; the faction's own mob -> unchanged */
    assert(take_ally_turn(zone));logs=0;output[0]=0;
    current_result=NULL;assert(current_mob_call(zone,METHOD)==turret);
    assert(logs==1 && strstr(output,"gave nothing"));
    current_result=guest_pc;assert(current_mob_call(zone,METHOD)==turret);
    current_result=mobs[0];assert(current_mob_call(zone,METHOD)==mobs[0]);
    /* the turret that is acting (currentNpc) is preferred */
    {void *second=mob(0,0);add(&npcs_list,second);F(void *,zone,ZONE_CURRENT_NPC)=second;
     current_result=NULL;assert(current_mob_call(zone,METHOD)==second);
     F(void *,zone,ZONE_CURRENT_NPC)=mobs[3];assert(current_mob_call(zone,METHOD)==turret);}
    /* the zone moved on (next faction): untouched again */
    F(int,zone,ZONE_CURRENT)=1;current_result=NULL;assert(current_mob_call(zone,METHOD)==NULL);
    reset();host_downed_with_turret();assert(take_ally_turn(zone));active=0;current_result=NULL;
    assert(current_mob_call(zone,METHOD)==NULL);
}
/* ---- kept turns through the turn loop ------------------------------------------------------------------------- */
enum { ALLY_PHASE_FRAMES=2, NPC_PHASE_FRAMES=3, MAX_STEPS=400 };
static bool in_list(const fake_list *l,int faction,unsigned char state) {
    const fake_array *a=l->items;
    for(int i=0;i<l->size;++i)if(F(int,a->element[i],MOB_FACTION)==faction && F(unsigned char,a->element[i],MOB_STATE)==state)return true;
    return false;
}
static bool standing(int f){return in_list(&pcs_list,f,WL3_ALLYTURN_STANDING);}
static int phase_length(const turn_loop *l,int f) {
    (void)l;
    return !wl3_is_player_faction(f)?NPC_PHASE_FRAMES:in_list(&npcs_list,f,WL3_ALLYTURN_STANDING)?ALLY_PHASE_FRAMES:0;
}
static int order_index(int f) {
    for(int i=0;i<order_list.size;++i)if(order_items.value[i]==f)return i;
    return -1;
}
/* SwitchToNextGroup_Server: clears the request and the allied-NPC phase on entry, then takes the next faction in
 * factionsInCombat, a new round from the first. A player faction with nobody standing in the fight (combat_turnflow's
 * WIPE gate, in every player count) first has its removal call made when all of its characters there are
 * incapacitated, then reaches combat_turnstart's gate, where the turn keeper either keeps its turn or the recursion
 * moves on to the next faction. */
static void switch_model(void *z,const MethodInfo *m) {
    int tries=0;
    F(bool,z,ZONE_REQUESTED)=false;F(bool,z,TURN_LOOP_ALLY_PHASE)=false;
    for(;;) {
        int i=order_index(F(int,z,ZONE_CURRENT))+1,f;
        assert(++tries<=order_list.size);
        if(i>=order_list.size){i=0;++F(int,z,ZONE_ROUND);}
        f=order_items.value[i];F(int,z,ZONE_CURRENT)=f;
        if(!wl3_is_player_faction(f) || standing(f)){turn_loop_started(&loop,f);return;}
        if(!in_list(&downed_list,f,WL3_ALLYTURN_DOWNED) && in_list(&incap_list,f,WL3_ALLYTURN_INCAPACITATED))remove_call(z,f,m);
        if(take_ally_turn(z)){turn_loop_started(&loop,f);return;}
    }
}
static void two_player_host_down(void) {
    fight(1,2);add_faction(0);add_faction(1);add_faction(5);
    add(&downed_list,mob(0,1));add(&downed_list,mob(0,1));add(&pcs_list,mob(1,0));
    add(&npcs_list,mob(5,0));add(&npcs_list,mob(0,0));
}
static void three_player_b_incapacitated(void) {
    fight(1,2);add_faction(0);add_faction(1);add_faction(232);add_faction(5);
    add(&pcs_list,mob(0,0));add(&pcs_list,mob(1,0));add(&incap_list,mob(232,3));
    add(&npcs_list,mob(5,0));add(&npcs_list,mob(232,0));
}
static void three_player_a_and_b_down(void) {
    fight(0,2);add_faction(0);add_faction(1);add_faction(232);add_faction(5);
    add(&pcs_list,mob(0,0));add(&downed_list,mob(1,1));add(&downed_list,mob(232,1));
    add(&npcs_list,mob(5,0));add(&npcs_list,mob(1,0));add(&npcs_list,mob(232,0));
}
static void fight_opens_on_downed_host(void) {
    fight(5,0);add_faction(0);add_faction(1);add_faction(5);
    add(&downed_list,mob(0,1));add(&pcs_list,mob(1,0));
    add(&npcs_list,mob(5,0));add(&npcs_list,mob(0,0));
}
typedef struct { const char *name; void (*setup)(void); bool first_switch; } loop_shape;
static const loop_shape loop_shapes[]={
    {"2P: host downed with its turret, from the guest's turn",two_player_host_down,false},
    {"3P: guest B incapacitated with its turret, from guest A's turn",three_player_b_incapacitated,false},
    {"3P: guests A and B downed with turrets, two kept turns in a row",three_player_a_and_b_down,false},
    {"2P: the fight's first switch (StartCombatRoutine_Server) lands on the downed host",fight_opens_on_downed_host,true},
};
static void run_loop(const loop_shape *s) {
    int n,start;unsigned kept_started=0,kept_done=0,kept_incapacitated=0,kept_phase_steps=0;
    reset();s->setup();
    loop.zone=zone;loop.host=0;loop.players_end_turns=true;loop.phase_length=phase_length;loop.switch_call=turn_end_call;
    switch_behaviour=switch_model;
    if(s->first_switch){loop.turns=0;switch_model(zone,NULL);turn_loop_look(&loop);}
    else turn_loop_begin_in_wait(&loop);
    n=order_list.size;
    for(int step=0;step<MAX_STEPS && loop.turns<=(size_t)(2*n);++step) {
        int f;
        turn_loop_step(&loop);
        f=turn_loop_faction(&loop);
        /* an End Turn from the kept faction while its allies act is withheld */
        if(loop.state==LOOP_NPC_PHASE && wl3_is_player_faction(f) && !standing(f)) {
            assert(refused_as(zone,f,"turn-ended"));
            ++kept_phase_steps;
        }
    }
    assert(loop.turns==(size_t)(2*n+1) && kept_phase_steps>0);
    start=order_index(loop.turn[0].faction);
    for(size_t i=0;i<loop.turns;++i) {
        const loop_turn *t=loop.turn+i;int f=t->faction;bool done=i+1<loop.turns;
        assert(f==order_items.value[(start+(int)i)%n]);
        if(!wl3_is_player_faction(f) || standing(f)) {
            if(done)assert(wl3_is_player_faction(f)?t->waited:t->phase_frames==NPC_PHASE_FRAMES);
            continue;
        }
        ++kept_started;
        if(in_list(&incap_list,f,WL3_ALLYTURN_INCAPACITATED))++kept_incapacitated;
        if(done){assert(!t->waited && t->phase_frames==ALLY_PHASE_FRAMES);++kept_done;}
    }
    assert(kept_done>0 && kept_lines==kept_started && ended_lines==kept_done);
    assert(remove_calls==0 && stayed_lines==kept_incapacitated);
    printf("PASS combat_allyturn loop: %s: each faction starts once a round in order, a kept turn runs its allies' phase without waiting and ends by itself (end line), the next player's turn waits for End Turn\n",s->name);
}
static void test_kept_turn_loop(void) {
    for(size_t i=0;i<WL3_COUNT(loop_shapes);++i)run_loop(loop_shapes+i);
}

static void test_turn_end(void) {
    reset();host_downed_with_turret();assert(take_ally_turn(zone));logs=0;output[0]=0;
    turn_end_call(zone,METHOD);
    assert(switch_calls==1 && last_zone==zone && last_method==METHOD);
    assert(logs==1 && strstr(output,"faction 0's turn ended by itself") && !wl3_allyturn_book_find(&book,(uintptr_t)zone,0,2));
    /* an ordinary turn: the switch only */
    turn_end_call(zone,METHOD);assert(switch_calls==2 && logs==1);
    /* the switch after guest A's kept turn keeps guest B's: B's entry outlives the call */
    reset();three_player_a_and_b_down();F(int,zone,ZONE_CURRENT)=1;switch_behaviour=switch_model;
    assert(take_ally_turn(zone));
    turn_end_call(zone,METHOD);
    assert(F(int,zone,ZONE_CURRENT)==232 && wl3_allyturn_book_find(&book,(uintptr_t)zone,232,2) && ended_lines==1);
    turn_end_call(zone,METHOD);
    assert(ended_lines==2 && strstr(output,"faction 232's turn ended by itself"));
}
static void test_end_command(void) {
    /* 2P, the host's turn kept: the host's End Turn and the guest's are both withheld */
    reset();host_downed_with_turret();assert(take_ally_turn(zone));
    assert(refused_as(zone,0,"turn-ended") && refused_as(zone,1,"not-current"));
    /* the loop has left its wait and the host's allies act */
    F(bool,zone,ZONE_REQUESTED)=false;F(bool,zone,ZONE_ALLY_PHASE)=true;
    assert(refused_as(zone,0,"turn-ended"));
    /* the turn has moved on to the guest: the guest's End Turn goes through, a late one from the host doesn't */
    F(bool,zone,ZONE_ALLY_PHASE)=false;turn_end_call(zone,METHOD);F(int,zone,ZONE_CURRENT)=1;
    assert(end_command_refusal(zone,1)==NULL && refused_as(zone,0,"not-current"));
    /* an ordinary turn: its End Turn goes through once; a repeat after it, or in its allies' phase, doesn't */
    reset();guest_b_downed_with_turret();F(int,zone,ZONE_CURRENT)=1;
    assert(end_command_refusal(zone,1)==NULL && refused_as(zone,232,"not-current"));
    F(bool,zone,ZONE_REQUESTED)=true;assert(refused_as(zone,1,"turn-ended"));
    F(bool,zone,ZONE_REQUESTED)=false;F(bool,zone,ZONE_ALLY_PHASE)=true;assert(refused_as(zone,1,"turn-ended"));
    /* a book entry left by a fight that ended mid-turn doesn't withhold a later ordinary turn of that faction */
    F(bool,zone,ZONE_ALLY_PHASE)=false;wl3_allyturn_book_start(&book,(uintptr_t)zone,1,2,1);
    assert(end_command_refusal(zone,1)==NULL);
    /* inactive, or no zone: nothing withheld */
    active=0;F(bool,zone,ZONE_REQUESTED)=true;assert(end_command_refusal(zone,1)==NULL && end_command_refusal(zone,232)==NULL);
    active=1;assert(end_command_refusal(NULL,0)==NULL);
}
static void test_log_cap(void) {
    reset();host_downed_with_turret();
    for(unsigned i=0;i<LOG_CAP;++i){F(bool,zone,ZONE_REQUESTED)=false;assert(take_ally_turn(zone) && F(bool,zone,ZONE_REQUESTED));}
    /* the limit notice comes right after the last line written */
    assert(logs==(int)LOG_CAP+1 && strstr(last_line,"the limit") && strstr(line_before,"nobody standing"));
    /* past the cap the turn is still kept, and nothing more is written */
    for(unsigned i=0;i<5;++i){F(bool,zone,ZONE_REQUESTED)=false;assert(take_ally_turn(zone) && F(bool,zone,ZONE_REQUESTED));}
    assert(logs==(int)LOG_CAP+1);
}
int main(void) {
    test_rule();test_allies();test_stand_in();test_end_rule();test_book();
    test_take_turn();test_remove();test_current_mob();test_turn_end();test_end_command();test_log_cap();
    puts("PASS combat_allyturn: rule (2P host/guest, 3P guest B, car, party down, lone turret, absent player, NPC/removed factions), End Turn rule, book, take-turn flag+book (absent guest, out of the order, only a car standing), removal kept/sent+record+reason line, GetCurrentMob stand-in only in ally turns, ally-turn end log (next kept turn's entry kept), End Turn withheld after the turn ended (kept turns included) or off-turn, not on a stale book entry, limit notice after the last line");
    test_kept_turn_loop();
    return 0;
}
