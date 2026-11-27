/* recover_after_combat: the pure rules, and the real redirect driven against a model of the base game's
 * CombatZone.EndCombat_Server (its 1 HP revive of each downed entry) with fakes of the doctor's raise and heal list,
 * so the tests see what the host would do: who is raised, in what order against the heal list, who is in that list,
 * who is left alone and why, and the line it writes.
 * Usage: test_recover_after_combat [GameAssembly.dll]: with the DLL, the redirect's window must equal the image's bytes,
 * its call must reach EndCombat_Server, and that call must be EndCombat_Server's only caller. */
#include "../src/features/recover_after_combat_logic.c"
#include "../src/features/recover_after_combat.c"
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int errors,checks;
#define CHECK(x) do { ++checks; if(!(x)) {printf("FAIL recover_after_combat line %d: %s\n",__LINE__,#x); ++errors;} } while(0)
#define F(t,p,o) (*(t *)((unsigned char *)(p)+(o)))

/* ---- fake game objects ---------------------------------------------------------------------------------------- */
typedef struct { int n; void *item[32]; bool constructed; } fake_list;
typedef struct { bool by_doctor; } effect;
typedef struct { unsigned char b[0x200]; const char *name; uint32_t net; fake_list effects_list; unsigned char effects[0x40];
                 effect fx[8]; int fx_count; bool is_car; } character;
typedef struct { unsigned char b[0x200]; uint32_t net; fake_list pcs,downed,incapacitated; } zone;
static struct { fake_list pcs; void *car; } game;
static character host_a,host_b,guest_a,guest_b,guest_b2,kodiak,follower,discharged,elsewhere,stray_downed,stray_out,odd;
static character crowd[90];
static zone fight,other_fight,earlier;

static void give_effect(character *c,bool by_doctor) {
    if(c->fx_count==8)return;
    c->fx[c->fx_count].by_doctor=by_doctor;c->effects_list.item[c->effects_list.n++]=&c->fx[c->fx_count++];
}
static void make(character *c,const char *name,uint32_t net,int faction,int state,int hp) {
    memset(c,0,sizeof(*c));c->name=name;c->net=net;
    F(int,c,WL3_MOB_FACTION)=faction;F(uint8_t,c,MOB_STATE)=(uint8_t)state;F(int,c,TARGETABLE_HP)=hp;
    F(void *,c,MOB_EFFECTS)=c->effects;F(void *,c->effects,EFFECTS_LIST)=&c->effects_list;
    F(void *,c,MOB_ZONE)=&fight;
}
static void join(fake_list *l,void *o) {if(l->n<32)l->item[l->n++]=o;}
static int state_of(const character *c) {return F(uint8_t,c,MOB_STATE);}
static void zone_lists(zone *z) {
    F(void *,z,ZONE_PCS)=&z->pcs;F(void *,z,ZONE_DOWNED)=&z->downed;F(void *,z,ZONE_INCAPACITATED)=&z->incapacitated;
}

/* ---- the base game's step, and the doctor's two calls ------------------------------------------------------------ */
static struct { int calls; void *zone; bool won; const MethodInfo *m; int revived; } base;
/* EndCombat_Server after a won fight that isn't merging: each downedPcs entry in state 1 gets Pc.Heal_Server's revive,
 * which rolls an injury and leaves it in state 1 with hp 1 until its RpcHeal lands. */
static void base_end_combat(void *z,bool won,const MethodInfo *m) {
    zone *f=z;int i;
    ++base.calls;base.zone=z;base.won=won;base.m=m;
    if(!won || F(bool,f,ZONE_MERGING))return;
    for(i=0;i<f->downed.n;++i) {
        character *c=f->downed.item[i];
        if(state_of(c)!=1)continue;
        F(int,c,TARGETABLE_HP)=1;give_effect(c,true);++base.revived;
    }
}
typedef enum { EV_RAISE, EV_HEAL } event_kind;
static struct { event_kind kind; const void *pc; fake_list healed; } events[32];
static int event_count,raise_fails_for_net,heal_fails,add_fails;
static enum { RESOLVE_ALL, NO_END, NO_DOCTOR, NO_LIST, NO_CAR, NO_SERVER, NO_NETID, NO_REMOVED, NO_EXPORTS, RESOLVE_CASES } missing;
int wl3_doctor_bind(void) {return missing!=NO_DOCTOR;}
int wl3_doctor_raise(void *pc) {
    if(event_count<32){events[event_count].kind=EV_RAISE;events[event_count].pc=pc;++event_count;}
    if(((character *)pc)->net==(uint32_t)raise_fails_for_net)return 0;
    F(uint8_t,pc,MOB_STATE)=0;return 1;
}
static fake_list new_lists[4];static int new_list_count;
void *wl3_doctor_heal(void *pcs) {
    if(event_count<32){events[event_count].kind=EV_HEAL;events[event_count].healed=*(fake_list *)pcs;++event_count;}
    return heal_fails?NULL:(void *)&events;
}

/* ---- framework and IL2CPP stubs ------------------------------------------------------------------------------- */
static int active=1,option,host=1,logs,debug_logs,server_asks;
static char last[1600];
static const wl3_feature *provided_by;
static int provided_option=-1;
int wl3_feature_active(const wl3_feature *f) {(void)f;return active;}
void wl3_log(const char *fmt,...) {va_list a;va_start(a,fmt);vsnprintf(last,sizeof(last),fmt,a);va_end(a);++logs;}
void wl3_debug(const char *fmt,...) {(void)fmt;++debug_logs;}
int wl3_mo_value(int o) {return o==WL3_MO_RECOVER && option;}
void wl3_mo_provide(int o,const struct wl3_feature *f) {provided_option=o;provided_by=f;}
bool wl3_is_player_faction(int f) {return f==0 || f==1 || f==232;}
/* GC handles: one open per rooted object, so a leak or a free of something never rooted shows. */
static const void *rooted;static int handles_open,unrooted_adds;
uint32_t wl3_gc_handle(Il2CppObject *o,int pinned) {(void)pinned;if(!o)return 0u;rooted=o;++handles_open;return 7u;}
void wl3_gc_free(uint32_t h) {if(h==7u && rooted){rooted=NULL;--handles_open;}else handles_open-=100;}
static char netid_method,server_method,removed_method,ctor_method,add_method;
static bool host_box,removed_box;static uint32_t net_box;
int wl3_ui_invoke_checked(const MethodInfo *m,void *o,void **args,void **out) {
    if(out)*out=NULL;
    if(m==(const MethodInfo *)&server_method){++server_asks;host_box=host!=0;if(out)*out=&host_box;return 1;}
    if(m==(const MethodInfo *)&netid_method && o){
        net_box=o==&fight?fight.net:o==&earlier?earlier.net:((character *)o)->net;if(out)*out=&net_box;return 1;
    }
    if(m==(const MethodInfo *)&removed_method && o){removed_box=((effect *)o)->by_doctor;if(out)*out=&removed_box;return 1;}
    if(m==(const MethodInfo *)&ctor_method && o){((fake_list *)o)->n=0;((fake_list *)o)->constructed=true;return 1;}
    if(m==(const MethodInfo *)&add_method && o) {
        fake_list *l=o;
        if(rooted!=o)++unrooted_adds;
        if(!l->constructed || add_fails)return 0;   /* a List<T> made without its constructor has no _items: Add throws */
        join(l,args[0]);return 1;
    }
    return 0;
}
void *wl3_ui_unbox(void *o) {return o;}
int wl3_ui_count(void *l) {return l?((fake_list *)l)->n:0;}
void *wl3_ui_item(void *l,int i) {return l && i>=0 && i<((fake_list *)l)->n?((fake_list *)l)->item[i]:NULL;}
void *wl3_ui_singleton(const char *ns,const char *type) {return !*ns && !strcmp(type,"Game")?(void *)&game:NULL;}
void *wl3_ui_get(void *o,const char *f) {
    if(o==&game)return !strcmp(f,"pcs")?(void *)&game.pcs:!strcmp(f,"car")?game.car:NULL;
    return o && !strcmp(f,"displayName")?(void *)((character *)o)->name:NULL;
}
void wl3_ui_utf8(void *s,char *out,size_t n) {if(n)strncpy_s(out,n,s?(const char *)s:"",_TRUNCATE);}
Il2CppObject *wl3_object_new(Il2CppClass *c) {
    return c==list_class && new_list_count<4?(Il2CppObject *)&new_lists[new_list_count++]:NULL;
}
static Il2CppClass *fake_class_of(Il2CppObject *o) {return ((character *)o)->is_car?(Il2CppClass *)&car_class:NULL;}
static bool fake_assignable(Il2CppClass *to,Il2CppClass *from) {return to && to==from;}

/* ---- scenarios ---------------------------------------------------------------------------------------------- */
static void reset(void) {
    memset(&base,0,sizeof(base));memset(events,0,sizeof(events));event_count=0;raise_fails_for_net=0;heal_fails=add_fails=0;
    memset(new_lists,0,sizeof(new_lists));new_list_count=0;logs=debug_logs=server_asks=0;last[0]=0;
    rooted=NULL;handles_open=unrooted_adds=0;
    active=1;option=1;host=1;
    memset(&fight,0,sizeof(fight));memset(&other_fight,0,sizeof(other_fight));memset(&earlier,0,sizeof(earlier));
    fight.net=812;earlier.net=811;zone_lists(&fight);zone_lists(&earlier);
    F(bool,&other_fight,ZONE_IN_COMBAT)=true;
    memset(&game,0,sizeof(game));
    make(&host_a,"Marshal",301,0,0,40);give_effect(&host_a,true);give_effect(&host_a,false);
    make(&host_b,"Kwon",302,0,1,0);
    make(&guest_a,"Lucia",303,1,1,0);
    make(&guest_b,"Pizepi",304,232,3,0);
    make(&guest_b2,"Fish",305,232,1,0);
    make(&kodiak,"Kodiak",290,0,1,0);kodiak.is_car=true;
    make(&follower,"Polly",320,88,0,10);
    make(&discharged,"Gone",330,0,2,0);
    make(&elsewhere,"Ivan",340,1,1,0);F(void *,&elsewhere,MOB_ZONE)=&other_fight;
    make(&stray_downed,"Ajax",350,0,1,0);make(&stray_out,"Nova",351,1,3,0);
    make(&odd,"Odd",360,0,4,5);
    end_original=base_end_combat;netid_m=(const MethodInfo *)&netid_method;is_server_m=(const MethodInfo *)&server_method;
    removed_m=(const MethodInfo *)&removed_method;list_ctor_m=(const MethodInfo *)&ctor_method;list_add_m=(const MethodInfo *)&add_method;
    list_class=(Il2CppClass *)&new_lists;car_class=(Il2CppClass *)&car_class;class_of=fake_class_of;assignable=fake_assignable;
}
static void in_party(character *c) {join(&game.pcs,c);}
static void fight_has(fake_list *l,character *c) {join(l,c);in_party(c);}
static void fight_ends(bool won) {end_call(&fight,won,(const MethodInfo *)&ctor_method);}
static int raises(void) {int i,n=0;for(i=0;i<event_count;++i)n+=events[i].kind==EV_RAISE;return n;}
static bool raised(const character *c) {for(int i=0;i<event_count;++i)if(events[i].kind==EV_RAISE && events[i].pc==c)return true;return false;}
static const fake_list *heal_list(void) {for(int i=0;i<event_count;++i)if(events[i].kind==EV_HEAL)return &events[i].healed;return NULL;}
static bool healed(const character *c) {
    const fake_list *l=heal_list();
    for(int i=0;l && i<l->n;++i)if(l->item[i]==c)return true;
    return false;
}
static bool raises_come_first(void) {
    int i,heal_at=-1;
    for(i=0;i<event_count;++i)if(events[i].kind==EV_HEAL){if(heal_at>=0)return false;heal_at=i;}
    for(i=0;i<event_count;++i)if(events[i].kind==EV_RAISE && i>heal_at)return false;
    return heal_at==event_count-1;
}
static bool list_rooted_and_released(void) {return new_list_count==1 && !unrooted_adds && !handles_open;}
static bool ends_with(const char *s,const char *tail) {size_t a=strlen(s),b=strlen(tail);return a>=b && !strcmp(s+a-b,tail);}
static bool line_is(const char *expected) {
    if(!strcmp(last,expected))return true;
    printf("  expected: %s\n  written:  %s\n",expected,last);
    return false;
}

static void a_won_fight_raises_the_incapacitated_then_heals_everyone(void) {
    reset();
    fight_has(&fight.pcs,&host_a);fight_has(&fight.downed,&host_b);fight_has(&fight.downed,&guest_a);
    fight_has(&fight.incapacitated,&guest_b);fight_has(&fight.pcs,&guest_b2);
    fight_ends(true);
    CHECK(base.calls==1 && base.zone==&fight && base.won && base.m==(const MethodInfo *)&ctor_method && base.revived==2);
    CHECK(raises()==1 && raised(&guest_b) && !raised(&guest_b2) && !raised(&host_b) && !raised(&guest_a) && !raised(&host_a));
    CHECK(raises_come_first());
    CHECK(heal_list() && heal_list()->n==5 && healed(&host_a) && healed(&host_b) && healed(&guest_a) && healed(&guest_b) && healed(&guest_b2));
    CHECK(state_of(&guest_b)==0 && state_of(&guest_b2)==1 && state_of(&host_b)==1 && state_of(&guest_a)==1);
    CHECK(list_rooted_and_released());
    CHECK(logs==1 && line_is("recover_after_combat: fight #812 won: raised [Pizepi #304 owner=232]; healed and cured "
        "[Marshal #301 owner=0 hp=40 cures=1, Fish #305 owner=232 downed hp=0 cures=0, Kwon #302 owner=0 downed hp=1 "
        "cures=1, Lucia #303 owner=1 downed hp=1 cures=1, Pizepi #304 owner=232 incapacitated hp=0 cures=0]; skipped []; "
        "heal list started"));
    printf("PASS recover_after_combat won fight: the incapacitated raised first, every player's characters (host, second "
           "and third player alike) in one heal list after them, every downed one healed without a raise (the game's "
           "revive on its way or not), the list rooted while it is filled and released, the game's step run once with "
           "its own arguments\n");
}
static void only_the_fights_own_characters(void) {
    reset();
    fight_has(&fight.pcs,&host_a);in_party(&stray_downed);in_party(&stray_out);
    fight_ends(true);
    CHECK(!raises() && heal_list() && heal_list()->n==1 && healed(&host_a) && !healed(&stray_downed) && !healed(&stray_out));
    CHECK(state_of(&stray_out)==3 && !strstr(last,"Ajax") && !strstr(last,"Nova"));
    reset();in_party(&stray_downed);in_party(&stray_out);fight_has(&fight.incapacitated,&guest_b);
    fight_ends(false);
    CHECK(!event_count && state_of(&stray_out)==3 && state_of(&guest_b)==3);
    printf("PASS recover_after_combat scope: a party member in none of the fight's lists (downed or incapacitated by an "
           "earlier fight) is left alone, after a won fight and a lost one\n");
}
static void the_kodiak_others_and_the_gone_are_left_alone(void) {
    reset();
    fight_has(&fight.pcs,&host_a);fight_has(&fight.pcs,&kodiak);fight_has(&fight.downed,&follower);
    join(&fight.downed,&discharged);fight_has(&fight.incapacitated,&elsewhere);
    fight_ends(true);
    CHECK(raises()==0 && heal_list() && heal_list()->n==1 && healed(&host_a));
    CHECK(line_is("recover_after_combat: fight #812 won: raised []; healed and cured [Marshal #301 owner=0 hp=40 cures=1]; "
        "skipped [Kodiak #290 owner=0 (the Kodiak), Polly #320 owner=88 (not a player's), Gone #330 owner=0 (left the party), "
        "Ivan #340 owner=1 (in another fight)]; heal list started"));
    reset();kodiak.is_car=false;fight_has(&fight.pcs,&kodiak);game.car=&kodiak;fight_ends(true);
    CHECK(!heal_list() && strstr(last,"Kodiak #290 owner=0 (the Kodiak)") && strstr(last,"nobody to heal"));
    reset();kodiak.is_car=false;fight_has(&fight.pcs,&kodiak);F(void *,&fight,ZONE_CAR)=&kodiak;fight_ends(true);
    CHECK(!heal_list() && strstr(last,"(the Kodiak)"));
    reset();kodiak.is_car=false;F(int,&kodiak,MOB_TYPE)=MOB_TYPE_VEHICLE;fight_has(&fight.pcs,&kodiak);fight_ends(true);
    CHECK(!heal_list() && strstr(last,"(the Kodiak)"));
    reset();fight_has(&fight.downed,&discharged);fight_ends(true);CHECK(!heal_list() && strstr(last,"Gone #330 owner=0 (dead)"));
    reset();fight_has(&fight.pcs,&odd);fight_ends(true);CHECK(!heal_list() && strstr(last,"Odd #360 owner=0 (unknown state 4)"));
    reset();F(bool,&other_fight,ZONE_IN_COMBAT)=false;fight_has(&fight.incapacitated,&elsewhere);fight_ends(true);
    CHECK(!raised(&elsewhere) && healed(&elsewhere));
    reset();F(bool,&other_fight,ZONE_IN_COMBAT)=false;F(uint8_t,&elsewhere,MOB_STATE)=3;fight_has(&fight.incapacitated,&elsewhere);
    fight_ends(true);CHECK(raised(&elsewhere) && healed(&elsewhere));
    printf("PASS recover_after_combat skips: the Kodiak (Game.car, the zone's car, a Vehicle, a Car), a non-player "
           "faction, a character no longer in the party, a dead one, one in a state the game doesn't name and one in "
           "another live fight; one whose other fight is over is recovered\n");
}
static void a_character_listed_twice_counts_once(void) {
    reset();
    fight_has(&fight.pcs,&guest_b);join(&fight.incapacitated,&guest_b);
    fight_ends(true);
    CHECK(raises()==1 && heal_list() && heal_list()->n==1);
    printf("PASS recover_after_combat repeats: a character in two of the fight's lists is raised and healed once\n");
}
static void nothing_happens_after_a_loss_a_merge_off_or_on_a_guest(void) {
    static const struct { const char *what; bool won,merging; int option,host; } cases[]={
        {"a lost fight",false,false,1,1},{"a merge",true,true,1,1},{"the option off",true,false,0,1},{"a guest",true,false,1,0}};
    for(size_t i=0;i<WL3_COUNT(cases);++i) {
        reset();option=cases[i].option;host=cases[i].host;F(bool,&fight,ZONE_MERGING)=cases[i].merging;
        fight_has(&fight.incapacitated,&guest_b);fight_has(&fight.downed,&guest_a);
        fight_ends(cases[i].won);
        CHECK(base.calls==1 && base.won==cases[i].won && !event_count && !logs && state_of(&guest_b)==3);
        CHECK(debug_logs==(cases[i].option?1:0) && server_asks==(cases[i].option?1:0));
    }
    reset();active=0;fight_has(&fight.incapacitated,&guest_b);fight_ends(true);CHECK(base.calls==1 && !event_count && !logs);
    printf("PASS recover_after_combat no recovery: after a lost fight, a merge, with the option off (the game isn't "
           "asked anything then), on a guest and with the feature off the game's step still runs and nothing else "
           "happens\n");
}
/* The feature sees only fight ends, so another fight ending stands in for this one's start. */
static void the_option_is_read_as_the_fight_ends(void) {
    reset();option=0;
    end_call(&earlier,true,NULL);
    CHECK(!logs && !server_asks);
    fight_has(&fight.incapacitated,&guest_b);option=1;fight_ends(true);
    CHECK(raised(&guest_b) && healed(&guest_b) && logs==1 && strstr(last,"fight #812 won"));
    reset();
    end_call(&earlier,true,NULL);CHECK(logs==1 && strstr(last,"fight #811 won") && strstr(last,"nobody to heal"));
    fight_has(&fight.incapacitated,&guest_b);option=0;fight_ends(true);
    CHECK(!event_count && logs==1 && state_of(&guest_b)==3);
    printf("PASS recover_after_combat option: read when each fight ends, so turning it on during a fight applies to that "
           "fight and turning it off stops it\n");
}
static void failures_are_in_the_line(void) {
    reset();raise_fails_for_net=304;fight_has(&fight.incapacitated,&guest_b);
    fight_ends(true);
    CHECK(raised(&guest_b) && healed(&guest_b) && strstr(last,"raised [Pizepi #304 owner=232 FAILED]"));
    reset();heal_fails=1;fight_has(&fight.pcs,&host_a);
    fight_ends(true);CHECK(strstr(last,"; heal list NOT started"));
    reset();heal_fails=1;fight_has(&fight.incapacitated,&guest_b);
    fight_ends(true);
    CHECK(raised(&guest_b) && state_of(&guest_b)==0 && heal_list() && healed(&guest_b) && list_rooted_and_released());
    CHECK(line_is("recover_after_combat: fight #812 won: raised [Pizepi #304 owner=232]; healed and cured [Pizepi #304 "
        "owner=232 incapacitated hp=0 cures=0]; skipped []; heal list NOT started"));
    reset();add_fails=1;fight_has(&fight.incapacitated,&guest_b);
    fight_ends(true);
    CHECK(raised(&guest_b) && !heal_list() && !handles_open && strstr(last,"raised [Pizepi #304 owner=232]; ") &&
          strstr(last,"; heal list NOT started"));
    reset();fight_ends(true);
    CHECK(!event_count && !new_list_count && line_is("recover_after_combat: fight #812 won: raised []; healed and cured []; skipped []; nobody to heal"));
    printf("PASS recover_after_combat failures: a raise that threw still goes into the heal list and is marked FAILED; "
           "a raise that worked is reported with the heal list that then didn't start, or whose list couldn't be "
           "filled (the handle still released); a fight with nobody in it says so\n");
}
static void past_the_cap_the_rest_is_counted(void) {
    int i;
    reset();
    for(i=0;i<90;++i){make(&crowd[i],"Crowd",1000u+(uint32_t)i,0,0,40);join(i<30?&fight.pcs:i<60?&fight.downed:&fight.incapacitated,&crowd[i]);}
    for(i=0;i<WL3_RAC_MAX;++i)in_party(&crowd[i]);
    fight_ends(true);
    CHECK(heal_list() && heal_list()->n==WL3_RAC_MAX && healed(&crowd[0]) && healed(&crowd[WL3_RAC_MAX-1]) && !healed(&crowd[WL3_RAC_MAX]));
    CHECK(ends_with(last,"]; 66 more not looked at; heal list started"));
    printf("PASS recover_after_combat cap: past %d characters the rest is left alone and counted in the line, the "
           "entries the shell had no room to read included\n",WL3_RAC_MAX);
}

/* ---- the pure rules ------------------------------------------------------------------------------------------ */
static wl3_rac_character entry(int state,int hp) {
    wl3_rac_character c;memset(&c,0,sizeof(c));c.pc=&c;c.state=(wl3_rac_state)state;c.hp=hp;c.player=true;c.in_party=true;return c;
}
static void test_rules(void) {
    static const struct { int state,hp; wl3_rac_action want; } states[]={
        {0,40,WL3_RAC_HEAL},{0,0,WL3_RAC_HEAL},{1,0,WL3_RAC_HEAL},{1,-5,WL3_RAC_HEAL},{1,1,WL3_RAC_HEAL},{1,12,WL3_RAC_HEAL},
        {3,0,WL3_RAC_RAISE},{3,7,WL3_RAC_RAISE},{2,0,WL3_RAC_SKIP_DEAD},{4,0,WL3_RAC_SKIP_UNKNOWN_STATE},
        {255,0,WL3_RAC_SKIP_UNKNOWN_STATE}};
    static const wl3_rac_action actions[]={WL3_RAC_RAISE,WL3_RAC_HEAL,WL3_RAC_SKIP_VEHICLE,WL3_RAC_SKIP_NOT_PLAYER,
        WL3_RAC_SKIP_GONE,WL3_RAC_SKIP_DEAD,WL3_RAC_SKIP_OTHER_FIGHT,WL3_RAC_SKIP_UNKNOWN_STATE};
    wl3_rac_character c,many[WL3_RAC_MAX+4];wl3_rac_plan p;wl3_rac_seen seen[WL3_RAC_MAX];char line[1500];size_t i;
    for(i=0;i<WL3_COUNT(states);++i){c=entry(states[i].state,states[i].hp);CHECK(wl3_rac_classify(&c)==states[i].want);}
    for(i=0;i<WL3_COUNT(actions);++i)CHECK(wl3_rac_in_heal_list(actions[i])==(actions[i]==WL3_RAC_RAISE || actions[i]==WL3_RAC_HEAL));
    c=entry(3,0);c.vehicle=true;CHECK(wl3_rac_classify(&c)==WL3_RAC_SKIP_VEHICLE);
    c=entry(3,0);c.player=false;CHECK(wl3_rac_classify(&c)==WL3_RAC_SKIP_NOT_PLAYER);
    c=entry(3,0);c.in_party=false;CHECK(wl3_rac_classify(&c)==WL3_RAC_SKIP_GONE);
    c=entry(3,0);c.other_fight=true;CHECK(wl3_rac_classify(&c)==WL3_RAC_SKIP_OTHER_FIGHT);
    c=entry(1,0);c.other_fight=true;CHECK(wl3_rac_classify(&c)==WL3_RAC_SKIP_OTHER_FIGHT);
    c=entry(2,0);c.other_fight=true;CHECK(wl3_rac_classify(&c)==WL3_RAC_SKIP_DEAD);
    c=entry(4,0);c.other_fight=true;CHECK(wl3_rac_classify(&c)==WL3_RAC_SKIP_UNKNOWN_STATE);
    CHECK(wl3_rac_fight_verdict(true,true,false)==WL3_RAC_RUN && wl3_rac_fight_verdict(false,true,false)==WL3_RAC_NOT_HOST);
    CHECK(wl3_rac_fight_verdict(true,false,false)==WL3_RAC_LOST && wl3_rac_fight_verdict(true,false,true)==WL3_RAC_LOST);
    CHECK(wl3_rac_fight_verdict(true,true,true)==WL3_RAC_MERGING);
    /* 28 entries: one, its repeat, an empty one, 24 more distinct ones (one past the cap) and a repeat of the last. */
    for(i=0;i<WL3_COUNT(many);++i){many[i]=entry(i%2?3:0,5);many[i].pc=&many[i];}
    many[1].pc=many[0].pc;many[2].pc=NULL;many[WL3_RAC_MAX+3].pc=many[WL3_RAC_MAX+2].pc;
    wl3_rac_plan_build(many,WL3_COUNT(many),0,&p);
    CHECK(p.count==WL3_RAC_MAX && p.dropped==1 && p.who[0].pc==&many[0] && p.who[1].pc==&many[3]);
    CHECK(p.heal_list==WL3_RAC_MAX && p.raised>0 && p.raised<p.heal_list && !p.skipped);
    wl3_rac_plan_build(many,WL3_COUNT(many),5,&p);
    CHECK(p.count==WL3_RAC_MAX && p.dropped==6);
    for(i=0;i<WL3_RAC_MAX;++i){seen[i].name="X";seen[i].net=(uint32_t)i;seen[i].cures=0;seen[i].raise_failed=false;}
    wl3_rac_line(&p,seen,9,WL3_RAC_HEAL_STARTED,line,sizeof(line));
    CHECK(ends_with(line,"]; 6 more not looked at; heal list started"));
    printf("PASS recover_after_combat rules: the incapacitated raised, the downed (whatever their HP) and the standing "
           "healed, the dead and unnamed states skipped, the Kodiak, non-players, the gone and other fights skipped "
           "first; one heal-list rule; the fight verdict; repeats and empty entries dropped, past %d left alone and "
           "counted once each, with the unread entries, in the line's tail\n",WL3_RAC_MAX);
}

/* ---- post-init against fake metadata --------------------------------------------------------------------------- */
static char zone_class,utils_class,behaviour_class,instance_class,scripts_class,list_type,pcs_field;
static fake_list list_template;
static char end_method;
static FieldInfo *fake_field(Il2CppClass *c,const char *name) {return c==(Il2CppClass *)&zone_class && !strcmp(name,"<pcs>k__BackingField")?(FieldInfo *)&pcs_field:NULL;}
static const void *fake_field_type(FieldInfo *f) {return f==(FieldInfo *)&pcs_field?(const void *)&list_type:NULL;}
static Il2CppClass *fake_from_type(const void *t) {return t==&list_type && missing!=NO_LIST?(Il2CppClass *)&list_template:NULL;}
FARPROC wl3_il2cpp_export(const char *name) {
    if(missing==NO_EXPORTS)return NULL;
    if(!strcmp(name,"il2cpp_class_get_field_from_name"))return (FARPROC)fake_field;
    if(!strcmp(name,"il2cpp_field_get_type"))return (FARPROC)fake_field_type;
    if(!strcmp(name,"il2cpp_class_from_type"))return (FARPROC)fake_from_type;
    if(!strcmp(name,"il2cpp_object_get_class"))return (FARPROC)fake_class_of;
    if(!strcmp(name,"il2cpp_class_is_assignable_from"))return (FARPROC)fake_assignable;
    return NULL;
}
Il2CppClass *wl3_class(const char *ns,const char *name) {
    if(!*ns && !strcmp(name,"CombatZone"))return (Il2CppClass *)&zone_class;
    if(!*ns && !strcmp(name,"NetworkUtils"))return (Il2CppClass *)&utils_class;
    if(!*ns && !strcmp(name,"StatusEffectInstance"))return (Il2CppClass *)&instance_class;
    if(!*ns && !strcmp(name,"InXileScripts"))return (Il2CppClass *)&scripts_class;
    if(!*ns && !strcmp(name,"Car"))return missing==NO_CAR?NULL:(Il2CppClass *)&kodiak;
    if(!strcmp(ns,"UnityEngine.Networking") && !strcmp(name,"NetworkBehaviour"))return (Il2CppClass *)&behaviour_class;
    return NULL;
}
const MethodInfo *wl3_method(Il2CppClass *c,const char *name,int argc) {
    if(c==(Il2CppClass *)&list_template && !strcmp(name,".ctor") && !argc)return (const MethodInfo *)&ctor_method;
    if(c==(Il2CppClass *)&list_template && !strcmp(name,"Add") && argc==1)return (const MethodInfo *)&add_method;
    if(c==(Il2CppClass *)&behaviour_class && !strcmp(name,"get_netId") && !argc && missing!=NO_NETID)return (const MethodInfo *)&netid_method;
    return NULL;
}
const MethodInfo *wl3_ui_method_rva(Il2CppClass *c,const char *name,DWORD rva) {
    if(c==(Il2CppClass *)&zone_class && !strcmp(name,"EndCombat_Server") && rva==END_COMBAT_RVA && missing!=NO_END)return (const MethodInfo *)&end_method;
    if(c==(Il2CppClass *)&utils_class && !strcmp(name,"get_IsServer") && rva==IS_SERVER_RVA && missing!=NO_SERVER)return (const MethodInfo *)&server_method;
    if(c==(Il2CppClass *)&instance_class && !strcmp(name,"get_RemovedByDoctors") && rva==REMOVED_BY_DOCTORS_RVA && missing!=NO_REMOVED)
        return (const MethodInfo *)&removed_method;
    return NULL;
}
void *wl3_rva(DWORD rva) {return rva==END_COMBAT_RVA?(void *)base_end_combat:NULL;}
static void test_post(void) {
    static const wl3_offset_check expected[]={
        {"","CombatZone","inCombat",0x4A},{"","CombatZone","<pcs>k__BackingField",0x60},{"","CombatZone","<car>k__BackingField",0x68},
        {"","CombatZone","downedPcs",0x88},{"","CombatZone","incapacitatedPcs",0x90},{"","CombatZone","mergingCombat",0xF0},
        {"","Targetable","hp",0x38},{"","Mob","combatZone",0x88},{"","Mob","mobType",0x94},{"","Mob","statusEffects",0xF8},
        {"","Mob","<mobState>k__BackingField",0x10C},{"","Mob","faction",0x164},{"","StatusEffects","statusEffects",0x38}};
    reset();end_original=NULL;list_class=NULL;provided_option=-1;provided_by=NULL;
    missing=RESOLVE_ALL;CHECK(post() && end_original==base_end_combat && list_class==(Il2CppClass *)&list_template);
    CHECK(provided_option==WL3_MO_RECOVER && provided_by==&recover_after_combat && strstr(last,"recover_after_combat ready"));
    CHECK(!strstr(last,"now") && !strstr(last,"off"));
    for(missing=NO_END;missing<RESOLVE_CASES;++missing) {
        provided_option=-1;CHECK(!post() && provided_option==-1 && strstr(last,"recover_after_combat post_init FAIL"));
    }
    missing=RESOLVE_ALL;
    CHECK(recover_after_combat.flags==0 && recover_after_combat.patches==patches && recover_after_combat.patch_count==1 &&
          !recover_after_combat.hooks && recover_after_combat.post_init==post);
    CHECK(recover_after_combat.dependency_count==2 && !strcmp(deps[0],"ui_api") && !strcmp(deps[1],"mod_options"));
    CHECK(recover_after_combat.offsets==offsets && recover_after_combat.offset_count==WL3_COUNT(expected));
    for(size_t i=0;i<WL3_COUNT(expected) && i<WL3_COUNT(offsets);++i)
        CHECK(!strcmp(offsets[i].klass,expected[i].klass) && !strcmp(offsets[i].field,expected[i].field) &&
              offsets[i].expected==expected[i].expected && !*offsets[i].namespaze);
    printf("PASS recover_after_combat post-init: EndCombat_Server, the doctor's calls, List<Pc>'s constructor and Add, Car, "
           "get_IsServer, get_netId and get_RemovedByDoctors resolved and the option provided, with a ready line that "
           "doesn't claim the option's value; any miss fails the feature and leaves the row off the tab; flags 0, one "
           "patch, ui_api and mod_options; every field read is offset-checked\n");
}

/* ---- the redirect against the image --------------------------------------------------------------------------- */
typedef struct { uint32_t va, raw, size; } section;
static section exec_sections[8];
static size_t exec_count;
static unsigned char *image;
static size_t image_size;
static bool load_image(FILE *f) {
    uint32_t pe,count,optional;long long end;
    if(_fseeki64(f,0,SEEK_END))return false;
    end=_ftelli64(f);
    if(end<=0 || _fseeki64(f,0,SEEK_SET))return false;
    image_size=(size_t)end;image=(unsigned char *)malloc(image_size);
    if(!image || fread(image,1,image_size,f)!=image_size)return false;
    pe=*(uint32_t *)(image+0x3c);count=*(uint16_t *)(image+pe+6);optional=*(uint16_t *)(image+pe+20);
    for(uint32_t i=0;i<count && exec_count<WL3_COUNT(exec_sections);i++) {
        unsigned char *s=image+pe+24+optional+40*i;
        if(*(uint32_t *)(s+36)&0x20000000u)exec_sections[exec_count++]=(section){*(uint32_t *)(s+12),*(uint32_t *)(s+20),*(uint32_t *)(s+16)};
    }
    return exec_count>0;
}
static const unsigned char *at(uint32_t rva,size_t n) {
    for(size_t i=0;i<exec_count;++i)
        if(rva>=exec_sections[i].va && rva+n<=exec_sections[i].va+exec_sections[i].size &&
           exec_sections[i].raw+(rva-exec_sections[i].va)+n<=image_size)return image+exec_sections[i].raw+(rva-exec_sections[i].va);
    return NULL;
}
static uint32_t rel32_target(uint32_t at_rva,const unsigned char *bytes,size_t opcode) {
    int32_t rel;memcpy(&rel,bytes+opcode+1,4);return at_rva+(uint32_t)opcode+5u+(uint32_t)rel;
}
static size_t callers(uint32_t target,uint32_t *found,size_t capacity) {
    size_t n=0;
    for(size_t s=0;s<exec_count;++s) {
        const unsigned char *p=image+exec_sections[s].raw;size_t size=exec_sections[s].size;
        if(exec_sections[s].raw+size>image_size)size=image_size-exec_sections[s].raw;
        for(size_t i=0;i+5<=size;++i) {
            uint32_t rva=exec_sections[s].va+(uint32_t)i;
            if((p[i]==0xE8 || p[i]==0xE9) && rel32_target(rva,p+i,0)==target){if(n<capacity)found[n]=rva;++n;}
        }
    }
    return n;
}
#define COMBAT_TURNS_WINDOW 0x10B1E18u   /* combat_turns.c "combat.permadeath_all_party", 17 bytes */
static void test_site(const char *path) {
    FILE *f=NULL;const wl3_patch *p=&patches[0];const unsigned char *window;uint32_t found[4];size_t n;
    if(!path){printf("SKIP recover_after_combat site: no GameAssembly.dll given\n");return;}
    if(fopen_s(&f,path,"rb") || !f){printf("FAIL recover_after_combat: cannot open %s\n",path);++errors;return;}
    CHECK(load_image(f));fclose(f);
    if(!image)return;
    window=at(p->site.rva,p->site.length);
    CHECK(window && !memcmp(window,p->site.expected,p->site.length) && !p->site.mask);
    CHECK(p->kind==WL3_CALL && p->offset==18 && p->length==5 && p->site.expected[p->offset]==0xE8 && p->callee==(void *)end_call);
    CHECK(p->site.rva+p->offset==0x10B1F49u && rel32_target(p->site.rva,p->site.expected,p->offset)==END_COMBAT_RVA);
    CHECK(p->site.fixup_count==2 && p->site.fixups[1].offset==p->offset+1 && p->site.fixups[1].end==p->offset+5 &&
          p->site.fixups[1].kind==WL3_REL32 && p->site.fixups[0].kind==WL3_REL8);
    /* rcx = the zone (mov rcx,rbx), dl = playerWon (movzx edx,bpl), r8 = 0: the detour's (zone, won, MethodInfo). */
    CHECK(!memcmp(p->site.expected+8,"\x45\x33\xc0\x40\x0f\xb6\xd5\x48\x8b\xcb",10));
    n=callers(END_COMBAT_RVA,found,WL3_COUNT(found));
    CHECK(n==1 && found[0]==0x10B1F49u);
    CHECK(COMBAT_TURNS_WINDOW+17u<=p->site.rva || p->site.rva+p->site.length<=COMBAT_TURNS_WINDOW);
    free(image);image=NULL;
    printf("PASS recover_after_combat site: the window at 0x%X matches the image, its call at 0x10B1F49 reaches "
           "CombatZone.EndCombat_Server with the zone and playerWon, it is that method's only caller (%zu), and it doesn't "
           "overlap combat_turns' window in CheckForEndCombat_Server\n",p->site.rva,n);
}

int main(int argc,char **argv) {
    setvbuf(stdout,NULL,_IONBF,0);
    test_rules();
    a_won_fight_raises_the_incapacitated_then_heals_everyone();
    only_the_fights_own_characters();
    the_kodiak_others_and_the_gone_are_left_alone();
    a_character_listed_twice_counts_once();
    nothing_happens_after_a_loss_a_merge_off_or_on_a_guest();
    the_option_is_read_as_the_fight_ends();
    failures_are_in_the_line();
    past_the_cap_the_rest_is_counted();
    test_post();
    test_site(argc>1?argv[1]:NULL);
    if(errors){printf("recover_after_combat tests: %d failures of %d checks\n",errors,checks);return 1;}
    printf("PASS recover_after_combat: %d checks\n",checks);
    return 0;
}
