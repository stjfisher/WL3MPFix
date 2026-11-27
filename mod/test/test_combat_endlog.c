/* combat_endlog: the pure records and rules, and the real detours driven against models of the base game's
 * Npc.EndCombat_Client, Mob.RpcStartCombat and CombatZone.EndCombat_Server, with the client turn starts reported as
 * npc_turn_guard reports them, through both chains that leave a guest's NPC without a zone at its turn start, and the
 * host's turn starts after a fight's end; then an NPC's death (Npc.Die_Client) and removal
 * (CombatZone.RpcRemoveMobFromCombat) and the turn starts (as combat_hud reports RpcSelectNextGroup) that find a dead
 * NPC still in a fight's npcs.
 * Usage: test_combat_endlog [GameAssembly.dll]: with the DLL, every hook window must equal the image's bytes. */
#include "../src/features/combat_endlog_logic.c"
#include "../src/features/combat_endlog.c"
#include <stdarg.h>
#include <stdio.h>

static int errors,checks;
#define CHECK(x) do { ++checks; if(!(x)) {printf("FAIL combat_endlog line %d: %s\n",__LINE__,#x); ++errors;} } while(0)

/* ---- framework stubs ------------------------------------------------------------------------------------------ */
static int active=1,logs;
static char lines[8][640];
static int death_active=1;
int wl3_feature_active(const wl3_feature *f) {return f==&combat_deathlog?active && death_active:active;}
void wl3_log(const char *fmt,...) {va_list a;va_start(a,fmt);vsnprintf(lines[logs%8],sizeof(lines[0]),fmt,a);va_end(a);++logs;}
static const char *last_line(void) {return logs?lines[(logs-1)%8]:"";}
static bool last_line_is(const char *fmt,...) {
    char expected[640];va_list a;
    va_start(a,fmt);vsnprintf(expected,sizeof(expected),fmt,a);va_end(a);
    if(!strcmp(last_line(),expected))return true;
    printf("  expected: %s\n  written:  %s\n",expected,last_line());
    return false;
}
void *wl3_ui_unbox(void *o) {return o;}

/* ---- fake game objects and the base game's methods ------------------------------------------------------------ */
typedef struct { unsigned char b[0x400]; } object;
#define FAKE_NET 0x300u
#define FAKE_IS_NPC 0x308u
#define FAKE_NAME 0x310u
static object merc_a,merc_b,joiner,zone_a,zone_b,zone_c,ranger;
static char netid_object,concurrent_object,name_object,other_zones[WL3_CEL_ZONES];
static bool concurrent_value,host;
static int now;
static uint64_t ms;
static struct { int ends,starts,server_ends,deaths,removes,logs_at_remove; } base;
typedef struct { unsigned char head[0x10]; void *items; int size; } fake_list;
typedef struct { unsigned char head[0x18]; size_t length; void *element[8]; } fake_array;
static fake_list list_a;
static fake_array array_a;
static int local_test_on;
static wl3_config config;

int wl3_ui_invoke_checked(const MethodInfo *m,void *o,void **args,void **out) {
    (void)args;
    if(out)*out=NULL;
    if(m==(const MethodInfo *)&netid_object && o){if(out)*out=&F(uint32_t,o,FAKE_NET);return 1;}
    if(m==(const MethodInfo *)&concurrent_object){if(out)*out=&concurrent_value;return 1;}
    return 0;
}
int wl3_ui_invoke_quiet(const MethodInfo *m,void *o,void **args,void **out) {
    (void)args;
    if(out)*out=NULL;
    if(m!=(const MethodInfo *)&name_object || !o || !F(char,o,FAKE_NAME))return 0;
    if(out)*out=o;
    return 1;
}
void wl3_ui_utf8(void *text,char *out,size_t cap) {strncpy_s(out,cap,text?&F(char,text,FAKE_NAME):"",_TRUNCATE);}
void *wl3_ui_component(void *game_object,const char *ns,const char *type) {
    return game_object && !ns[0] && !strcmp(type,"Npc") && F(bool,game_object,FAKE_IS_NPC)?game_object:NULL;
}
int wl3_local_test(void) {return local_test_on;}
const wl3_config *wl3_settings(void) {return &config;}
static uint64_t fake_clock(void) {return ms;}
static int fake_frame(const MethodInfo *m) {(void)m;return now;}
static bool fake_is_server(void *o,const MethodInfo *m) {(void)o;(void)m;return host;}
static void base_end_client(void *npc,bool won,const MethodInfo *m) {(void)won;(void)m;++base.ends;F(void *,npc,MOB_ZONE)=NULL;}
/* Mob.RpcStartCombat: the zone applies now, or once spawned (OnFinishedSpawned). */
static void base_start(void *mob,void *zone_object,uint64_t done,const MethodInfo *m) {
    (void)done;(void)m;++base.starts;
    if(F(bool,mob,MOB_SPAWNED))F(void *,mob,MOB_ZONE)=zone_object;
    else F(void *,mob,MOB_SPAWN_QUEUE)=zone_object;
}
static void spawn_finishes(void *mob) {F(void *,mob,MOB_ZONE)=F(void *,mob,MOB_SPAWN_QUEUE);F(void *,mob,MOB_SPAWN_QUEUE)=NULL;F(bool,mob,MOB_SPAWNED)=true;}
static void base_end_server(void *zone,bool won,const MethodInfo *m) {(void)won;(void)m;++base.server_ends;F(bool,zone,ZONE_IN_COMBAT)=false;}
static void base_die(void *npc,void *result,const MethodInfo *m) {
    (void)result;(void)m;++base.deaths;
    if(npc)F(unsigned char,npc,MOB_STATE)=MOB_STATE_DEAD;
}
/* The game raises with no GameObject; this model returns. */
static void base_remove(void *zone,void *mob_object,bool setup,const MethodInfo *m) {
    fake_list *list=zone?F(fake_list *,zone,ZONE_NPCS):NULL;fake_array *array=list?list->items:NULL;
    (void)setup;(void)m;++base.removes;base.logs_at_remove=logs;
    if(!mob_object || !array)return;
    for(int i=0;i<list->size;++i)if(array->element[i]==mob_object) {
        memmove(&array->element[i],&array->element[i+1],(size_t)(list->size-i-1)*sizeof(void *));
        array->element[--list->size]=NULL;
        return;
    }
}

static void npc_init(object *o,uint32_t net,bool spawned) {
    memset(o,0,sizeof(*o));F(uint32_t,o,FAKE_NET)=net;F(bool,o,MOB_SPAWNED)=spawned;F(int,o,MOB_FACTION)=2;
    F(bool,o,FAKE_IS_NPC)=true;
}
static void list_npcs(object *zone,object *a,object *b) {
    memset(&list_a,0,sizeof(list_a));memset(&array_a,0,sizeof(array_a));
    array_a.length=WL3_COUNT(array_a.element);list_a.items=&array_a;
    if(a)array_a.element[list_a.size++]=a;
    if(b)array_a.element[list_a.size++]=b;
    F(fake_list *,zone,ZONE_NPCS)=&list_a;
}
static bool listed_in(object *npc) {
    for(int i=0;i<list_a.size;++i)if(array_a.element[i]==npc)return true;
    return false;
}
static void reset(void) {
    memset(&base,0,sizeof(base));memset(&npcs,0,sizeof(npcs));memset(&counters,0,sizeof(counters));memset(written,0,sizeof(written));
    memset(&deads,0,sizeof(deads));memset(&death_rate,0,sizeof(death_rate));memset(&listed_rate,0,sizeof(listed_rate));
    wl3_cel_ends_reset(&ends);
    npc_init(&merc_a,404,true);npc_init(&merc_b,405,true);npc_init(&joiner,406,false);
    strcpy_s(&F(char,&merc_a,FAKE_NAME),16,"Raider");strcpy_s(&F(char,&merc_b,FAKE_NAME),16,"Scav");
    memset(&ranger,0,sizeof(ranger));F(uint32_t,&ranger,FAKE_NET)=176;
    memset(&zone_a,0,sizeof(zone_a));memset(&zone_b,0,sizeof(zone_b));memset(&zone_c,0,sizeof(zone_c));
    F(bool,&zone_a,ZONE_IN_COMBAT)=true;F(bool,&zone_b,ZONE_IN_COMBAT)=true;F(bool,&zone_c,ZONE_IN_COMBAT)=true;
    F(uint32_t,&zone_a,FAKE_NET)=900;F(int,&zone_a,ZONE_ROUND)=7;F(uint32_t,&zone_b,FAKE_NET)=901;
    memset(&list_a,0,sizeof(list_a));memset(&array_a,0,sizeof(array_a));
    active=1;death_active=1;host=false;now=100;ms=50000;concurrent_value=true;local_test_on=0;config.debug_hooks=0;skip_removal=0;
    end_client_original=base_end_client;start_original=base_start;end_server_original=base_end_server;
    die_client_original=base_die;remove_original=base_remove;
    frame_count=fake_frame;is_server=fake_is_server;clock_ms=fake_clock;
    netid_m=(const MethodInfo *)&netid_object;concurrent_m=(const MethodInfo *)&concurrent_object;
    name_m=(const MethodInfo *)&name_object;
}
static void at(int frame) {now=frame;}
static void fight_starts(object *npc,object *zone) {start_detour(npc,zone,0,NULL);}
static void fight_ends_here(object *npc) {end_client_detour(npc,false,NULL);}
/* A client turn start as npc_turn_guard reports it: guarded, its store skipped, when the NPC has no zone. */
static void client_turn(object *npc,int round) {
    wl3_cel_client_turn(npc,round,F(void *,npc,MOB_ZONE)?WL3_CEL_GUARD_NONE:WL3_CEL_GUARD_SKIPPED);
}
static bool holds(const wl3_cel_npcs *t,uint32_t net) {
    for(unsigned i=0;i<WL3_CEL_NPCS;++i)if(t->slot[i].net==net)return true;
    return false;
}
static bool found(wl3_cel_npcs *t,uint32_t net) {
    const wl3_cel_npc *npc=wl3_cel_npc_find(t,net);
    return npc && npc->net==net;
}
static bool wrote_since(int before,const char *start) {
    for(int i=before;i<logs;++i)if(!strncmp(lines[i%8],start,strlen(start)))return true;
    return false;
}

/* ---- the pure records and rules ------------------------------------------------------------------------------- */
static void test_records(void) {
    static wl3_cel_npcs t;wl3_cel_npc *a;
    memset(&t,0,sizeof(t));
    CHECK(!wl3_cel_npc_find(&t,7) && !wl3_cel_npc_touch(&t,7) && !holds(&t,7));
    CHECK(!wl3_cel_npc_find(&t,0) && !wl3_cel_npc_find(NULL,5));
    wl3_cel_started(&t,0,10,false);wl3_cel_ended(&t,0,10);CHECK(!t.clock);
    wl3_cel_started(&t,7,10,true);a=wl3_cel_npc_find(&t,7);
    CHECK(a && a->start_frame==10 && a->start_queued && a->end_frame==WL3_CEL_NONE && !a->turns);
    a->turns=3;wl3_cel_ended(&t,7,40);CHECK(a->end_frame==40 && a->turns==3 && a->start_frame==10);
    wl3_cel_started(&t,7,60,false);CHECK(a->start_frame==60 && !a->start_queued && a->end_frame==WL3_CEL_NONE && !a->turns);
    wl3_cel_ended(&t,8,45);a=wl3_cel_npc_find(&t,8);
    CHECK(a && a->end_frame==45 && a->start_frame==WL3_CEL_NONE && !a->start_queued && !a->turns);
    printf("PASS combat_endlog records: a start records its frame and whether it was queued and clears the end and the "
           "turns since; an end records its frame; lookups claim nothing\n");
}
static void test_ring(void) {
    static wl3_cel_npcs t;
    memset(&t,0,sizeof(t));
    for(uint32_t net=1;net<=WL3_CEL_NPCS;++net)wl3_cel_started(&t,net,(int)net,false);
    for(uint32_t net=1;net<=WL3_CEL_NPCS;++net)CHECK(holds(&t,net) && found(&t,net));
    CHECK(wl3_cel_npc_touch(&t,1) && !wl3_cel_npc_find(&t,9999) && !wl3_cel_npc_touch(&t,9999));
    wl3_cel_started(&t,1000,500,false);
    CHECK(holds(&t,1) && !holds(&t,2) && found(&t,1000) && holds(&t,3) && !found(&t,2));
    wl3_cel_ended(&t,3,501);wl3_cel_started(&t,3,502,false);wl3_cel_started(&t,1001,503,false);
    CHECK(found(&t,3) && !holds(&t,4) && found(&t,1001));
    wl3_cel_ended(&t,1002,504);CHECK(found(&t,1002) && !holds(&t,5));
    for(uint32_t net=6;net<=WL3_CEL_NPCS;++net)CHECK(holds(&t,net) && found(&t,net));
    printf("PASS combat_endlog ring: with every record taken, a new NPC takes the one touched longest ago; a turn start, "
           "end or start touches its record; a lookup of an unknown NPC claims none\n");
}
static void test_ends(void) {
    wl3_cel_ends e;
    wl3_cel_ends_reset(&e);
    CHECK(wl3_cel_end_frame(&e,NULL)==WL3_CEL_NONE && wl3_cel_end_frame(&e,&zone_a)==WL3_CEL_NONE);
    wl3_cel_zone_ended(&e,&zone_a,30);wl3_cel_zone_ended(&e,&zone_b,35);
    CHECK(wl3_cel_end_frame(&e,&zone_a)==30 && wl3_cel_end_frame(&e,&zone_b)==35 && wl3_cel_end_frame(&e,NULL)==35);
    wl3_cel_zone_ended(&e,&zone_a,50);CHECK(wl3_cel_end_frame(&e,&zone_a)==50 && wl3_cel_end_frame(&e,NULL)==50);
    for(unsigned i=0;i<WL3_CEL_ZONES;++i)wl3_cel_zone_ended(&e,&other_zones[i],60+(int)i);
    CHECK(wl3_cel_end_frame(&e,&zone_a)==WL3_CEL_NONE && wl3_cel_end_frame(&e,&zone_b)==WL3_CEL_NONE);
    for(unsigned i=0;i<WL3_CEL_ZONES;++i)CHECK(wl3_cel_end_frame(&e,&other_zones[i])==60+(int)i);
    wl3_cel_zone_ended(&e,NULL,90);CHECK(wl3_cel_end_frame(&e,NULL)==90 && wl3_cel_end_frame(&e,&other_zones[0])==60);
    CHECK(wl3_cel_since(WL3_CEL_NONE,9)==WL3_CEL_NONE && wl3_cel_since(4,9)==5 && wl3_cel_since(9,9)==0);
    printf("PASS combat_endlog fight ends: per zone and the last one, the zone ended longest ago dropped first\n");
}
static void test_rules(void) {
    wl3_cel_npc n={7,10,false,WL3_CEL_NONE,0,0};unsigned w[WL3_CEL_LINE_KINDS]={0};
    CHECK(wl3_cel_turn_kind(true,1,&n)==WL3_CEL_TURN_GUARDED && wl3_cel_turn_kind(true,3,NULL)==WL3_CEL_TURN_GUARDED);
    CHECK(wl3_cel_turn_kind(false,1,&n)==WL3_CEL_TURN_PLAIN && wl3_cel_turn_kind(false,3,NULL)==WL3_CEL_TURN_PLAIN);
    CHECK(wl3_cel_turn_kind(false,2,&n)==WL3_CEL_TURN_JOINER);
    n.start_queued=true;CHECK(wl3_cel_turn_kind(false,1,&n)==WL3_CEL_TURN_JOINER);
    n.turns=1;CHECK(wl3_cel_turn_kind(false,2,&n)==WL3_CEL_TURN_PLAIN);
    n.turns=0;n.start_frame=WL3_CEL_NONE;CHECK(wl3_cel_turn_kind(false,2,&n)==WL3_CEL_TURN_PLAIN);
    for(unsigned i=0;i<wl3_cel_budget(WL3_CEL_LINE_GUARD);++i)CHECK(wl3_cel_admit(w,WL3_CEL_LINE_GUARD));
    CHECK(!wl3_cel_admit(w,WL3_CEL_LINE_GUARD) && w[WL3_CEL_LINE_GUARD]==wl3_cel_budget(WL3_CEL_LINE_GUARD));
    CHECK(wl3_cel_admit(w,WL3_CEL_LINE_END) && wl3_cel_admit(w,WL3_CEL_LINE_JOINER) && wl3_cel_admit(w,WL3_CEL_LINE_LATE));
    CHECK(!wl3_cel_admit(w,WL3_CEL_LINE_KINDS) && !wl3_cel_budget(WL3_CEL_LINE_KINDS) && !wl3_cel_admit(NULL,WL3_CEL_LINE_END));
    printf("PASS combat_endlog rules: a turn start without a zone is a guard line; the first turn since a queued start "
           "or after round 1 is a joiner; each kind has its own budget\n");
}

/* ---- the detours through both chains -------------------------------------------------------------------------- */
static void wiped_fight_turn_start(void) {
    int before;
    reset();before=logs;
    at(10);fight_starts(&merc_a,&zone_a);fight_starts(&merc_b,&zone_a);
    at(20);client_turn(&merc_b,1);at(30);client_turn(&merc_b,2);
    CHECK(logs==before && wl3_cel_npc_find(&npcs,405)->turns==2);
    at(50);F(void *,&zone_a,ZONE_CURRENT_NPC)=&merc_a;
    fight_ends_here(&merc_a);
    CHECK(base.ends==1 && !F(void *,&merc_a,MOB_ZONE) && last_line_is("combat_endlog: end net=404 frame=50 zone=%p acting=1 server=0",(void *)&zone_a));
    fight_ends_here(&merc_b);
    CHECK(base.ends==2 && last_line_is("combat_endlog: end net=405 frame=50 zone=%p acting=0 server=0",(void *)&zone_a));
    client_turn(&merc_b,3);
    CHECK(last_line_is("combat_endlog: guard net=405 round=3 frame=50 start=10 startQueued=0 turnsSinceStart=2 end=50 "
                       "sinceEnd=0 finishedSpawned=1 spawnQueue=0 skipped=1 n=1: no zone on this client, its zone store skipped"));
    at(52);client_turn(&merc_b,3);
    CHECK(last_line_is("combat_endlog: guard net=405 round=3 frame=52 start=10 startQueued=0 turnsSinceStart=3 end=50 "
                       "sinceEnd=2 finishedSpawned=1 spawnQueue=0 skipped=1 n=2: no zone on this client, its zone store skipped"));
    CHECK(counters.guard_turns==2 && counters.ends==2 && !counters.joiners);
}
static void queued_start_turn(void) {
    reset();
    at(10);fight_starts(&joiner,&zone_a);
    CHECK(!F(void *,&joiner,MOB_ZONE) && F(void *,&joiner,MOB_SPAWN_QUEUE)==&zone_a);
    at(70);client_turn(&joiner,3);
    CHECK(last_line_is("combat_endlog: guard net=406 round=3 frame=70 start=10 startQueued=1 turnsSinceStart=0 end=-1 "
                       "sinceEnd=-1 finishedSpawned=0 spawnQueue=1 skipped=1 n=1: no zone on this client, its zone store skipped"));
    CHECK(counters.guard_turns==1);
}
static void bypassed_and_unknown_turns(void) {
    reset();
    at(40);wl3_cel_client_turn(&merc_a,2,WL3_CEL_GUARD_BYPASSED);
    CHECK(last_line_is("combat_endlog: guard net=404 round=2 frame=40 start=-1 startQueued=0 turnsSinceStart=0 end=-1 "
                       "sinceEnd=-1 finishedSpawned=1 spawnQueue=0 skipped=0 n=1: no zone on this client, LOCAL TEST bypass: "
                       "the base game raises at its zone store"));
    CHECK(counters.guard_turns==1 && !holds(&npcs,404));
}
static void joiner_turns_are_logged_once(void) {
    int before;
    reset();
    at(10);fight_starts(&joiner,&zone_a);spawn_finishes(&joiner);
    at(20);client_turn(&joiner,1);
    CHECK(counters.joiners==1 && last_line_is("combat_endlog: joiner net=406 round=1 frame=20 start=10 startQueued=1 zone=%p: its "
                                              "first turn since a queued start or after round 1",(void *)&zone_a));
    before=logs;at(30);client_turn(&joiner,2);CHECK(logs==before && counters.joiners==1);
    at(40);fight_starts(&merc_a,&zone_a);at(50);client_turn(&merc_a,3);
    CHECK(counters.joiners==2 && strstr(last_line(),"joiner net=404 round=3 frame=50 start=40 startQueued=0"));
    before=logs;at(60);fight_starts(&merc_b,&zone_a);client_turn(&merc_b,1);CHECK(logs==before && counters.joiners==2);
}
static void turn_start_keeps_its_record(void) {
    reset();
    at(10);fight_starts(&merc_a,&zone_a);
    for(uint32_t net=1;net<WL3_CEL_NPCS;++net)wl3_cel_started(&npcs,net,11,false);
    at(20);client_turn(&merc_a,1);
    wl3_cel_started(&npcs,5000,21,false);
    CHECK(holds(&npcs,404) && !holds(&npcs,1) && holds(&npcs,5000) && wl3_cel_npc_find(&npcs,404)->turns==1);
}
static void lines_run_out_and_counts_go_on(void) {
    static const char *const starts[WL3_CEL_LINE_KINDS]={"combat_endlog: end ","combat_endlog: guard ","combat_endlog: joiner ",
        "combat_endlog: late turn start "};
    for(unsigned spent=0;spent<WL3_CEL_LINE_KINDS;++spent) {
        int before;
        reset();written[spent]=wl3_cel_budget((wl3_cel_line)spent);before=logs;
        client_turn(&merc_a,2);
        at(10);fight_starts(&joiner,&zone_a);spawn_finishes(&joiner);at(20);client_turn(&joiner,1);
        at(30);fight_starts(&merc_b,&zone_a);fight_ends_here(&merc_b);
        host=true;F(bool,&zone_a,ZONE_IN_COMBAT)=false;wl3_cel_server_turn_start(&joiner,2);
        CHECK(logs==before+(int)WL3_CEL_LINE_KINDS-1);
        CHECK(counters.guard_turns==1 && counters.joiners==1 && counters.ends==1 && counters.late_starts==1 && counters.server_starts==1);
        for(unsigned kind=0;kind<WL3_CEL_LINE_KINDS;++kind)CHECK(wrote_since(before,starts[kind])==(kind!=spent));
    }
}
static void inactive_writes_nothing(void) {
    int before;
    reset();active=0;before=logs;
    at(10);fight_starts(&merc_b,&zone_a);fight_ends_here(&merc_b);client_turn(&merc_b,2);
    host=true;F(bool,&zone_a,ZONE_IN_COMBAT)=false;wl3_cel_server_turn_start(&merc_b,2);end_server_detour(&zone_a,false,NULL);
    CHECK(base.starts==1 && base.ends==1 && base.server_ends==1 && logs==before && !holds(&npcs,405));
    CHECK(!counters.guard_turns && !counters.ends && !counters.server_starts && !counters.late_starts);
    CHECK(wl3_cel_end_frame(&ends,NULL)==WL3_CEL_NONE && !wl3_cel_active());
}
static void host_late_turn_start(void) {
    int before;
    reset();host=true;
    at(10);fight_starts(&merc_b,&zone_a);fight_starts(&merc_a,&zone_c);
    wl3_cel_server_turn_start(&merc_b,3);CHECK(counters.server_starts==1 && !counters.late_starts);
    at(200);end_server_detour(&zone_a,false,NULL);at(205);end_server_detour(&zone_b,false,NULL);
    CHECK(base.server_ends==2 && !F(bool,&zone_a,ZONE_IN_COMBAT));
    at(207);concurrent_value=false;wl3_cel_server_turn_start(&merc_b,3);
    CHECK(counters.server_starts==2 && counters.late_starts==1);
    CHECK(last_line_is("combat_endlog: late turn start net=405 faction=2 round=3 frame=207 zone=out of combat sinceEnd=7 "
                       "sinceLocalEnd=-1 concurrentMove=0 n=1: the fight has ended"));
    at(208);fight_ends_here(&merc_b);CHECK(strstr(last_line(),"server=1"));
    at(209);concurrent_value=true;wl3_cel_server_turn_start(&merc_b,3);
    CHECK(last_line_is("combat_endlog: late turn start net=405 faction=2 round=3 frame=209 zone=gone sinceEnd=4 "
                       "sinceLocalEnd=1 concurrentMove=1 n=2: the fight has ended"));
    before=logs;wl3_cel_server_turn_start(&merc_a,3);
    CHECK(logs==before && counters.server_starts==4 && counters.late_starts==2);
}
static void test_detours(void) {
    wiped_fight_turn_start();queued_start_turn();bypassed_and_unknown_turns();joiner_turns_are_logged_once();
    turn_start_keeps_its_record();lines_run_out_and_counts_go_on();inactive_writes_nothing();host_late_turn_start();
    printf("PASS combat_endlog detours: a guest NPC whose fight ended on that peer, and one whose start is still queued, "
           "get a guard line naming its start, its turns since and its end; joiners logged once; a turn start keeps its "
           "NPC's record from eviction; budgets spent, the counts go on; inactive, nothing; the host counts every turn start and writes a line for one after its fight's end, "
           "with the frames since that zone's end (or the last end, its zone gone) and since its own\n");
}

/* ---- deaths, removals and dead NPCs at turn starts: the pure records and rules ----------------------------------- */
static void test_dead_records(void) {
    static wl3_cel_deads t;wl3_cel_dead *d;
    memset(&t,0,sizeof(t));
    CHECK(!wl3_cel_dead_find(&t,7) && !wl3_cel_dead_find(NULL,7) && !wl3_cel_removed(&t,0,9));
    wl3_cel_died(&t,0,9,10,1);CHECK(!t.clock);
    wl3_cel_died(&t,7,9,1000,50);d=wl3_cel_dead_find(&t,7);
    CHECK(d && d->zone_net==9 && d->died && d->died_ms==1000 && d->died_frame==50 && !d->removed && !d->listed && !d->turns);
    CHECK(wl3_cel_turns_since_death(d)==0 && wl3_cel_turns_since_death(NULL)==WL3_CEL_NONE);
    CHECK(wl3_cel_removed(&t,7,11)==d && d->removed && d->zone_net==9 && d->died_ms==1000);
    d->listed=3;d->turns=2;wl3_cel_died(&t,7,10,2000,80);
    CHECK(d->zone_net==10 && d->died_ms==2000 && d->died_frame==80 && !d->removed && !d->listed && !d->turns);
    d=wl3_cel_removed(&t,8,12);
    CHECK(d && d->removed && d->zone_net==12 && !d->died && d->died_frame==WL3_CEL_NONE && wl3_cel_turns_since_death(d)==WL3_CEL_NONE);
    memset(&t,0,sizeof(t));
    for(uint32_t net=1;net<=WL3_CEL_DEAD_RECORDS;++net)wl3_cel_died(&t,net,9,net,(int)net);
    wl3_cel_removed(&t,1,9);wl3_cel_died(&t,500,9,0,0);
    CHECK(wl3_cel_dead_find(&t,1) && !wl3_cel_dead_find(&t,2) && wl3_cel_dead_find(&t,500) && wl3_cel_dead_find(&t,3));
    printf("PASS combat_endlog dead records: a death records its fight, time and frame and clears an earlier removal and "
           "listing; a removal marks its record (one of an unseen death too, in the removal's fight) and keeps a death's "
           "fight; a new NPC takes the record touched longest ago\n");
}
static void test_listed_rules(void) {
    enum { W=WL3_CEL_LISTED_WAIT, FIRST=WL3_CEL_LISTED_FIRST, AGAIN=WL3_CEL_LISTED_AGAIN, COUNTED=WL3_CEL_LISTED_COUNTED, STEPS=8 };
    enum { DIED=1000, WAIT=WL3_CEL_REMOVAL_WAIT_MS, LATER=DIED+WAIT };
    typedef struct { uint32_t zone;uint64_t at;int verdict; } step;
    static const struct {
        const char *name;int died_in;uint32_t removed_in;unsigned steps;step step[STEPS];unsigned listed;int turns;
    } rows[]={
        {"a death whose removal may still come waits, its turn starts counted",9,0,2,{{9,LATER-1,W},{9,LATER-1,W}},0,2},
        {"once the wait is over it is listed",9,0,1,{{9,LATER,FIRST}},1,1},
        {"a removal that arrived ends the wait",9,9,1,{{9,DIED,FIRST}},1,1},
        {"a removal from another fight ends it too, the death's fight kept",9,11,1,{{9,DIED,FIRST}},1,1},
        {"without a death seen here the wait starts at the first sighting",-1,0,3,
         {{9,5000,W},{9,5000+WAIT-1,W},{9,5000+WAIT,FIRST}},1,WL3_CEL_NONE},
        {"the 2nd, 4th and 8th listings write again, the others count",9,0,8,
         {{9,LATER,FIRST},{9,LATER,AGAIN},{9,LATER,COUNTED},{9,LATER,AGAIN},{9,LATER,COUNTED},{9,LATER,COUNTED},
          {9,LATER,COUNTED},{9,LATER,AGAIN}},8,8},
        {"a listing in another fight starts the record over, with its own wait",9,0,4,
         {{9,LATER,FIRST},{9,LATER,AGAIN},{10,LATER,W},{10,LATER+WAIT,FIRST}},1,WL3_CEL_NONE},
        {"a death recorded in another fight (an older session's) counts as unseen",9,0,2,
         {{10,LATER,W},{10,LATER+WAIT,FIRST}},1,WL3_CEL_NONE},
        {"a fight whose net id reads 0 is listed all the same",-1,0,3,{{0,0,W},{0,WAIT,FIRST},{0,WAIT,AGAIN}},2,WL3_CEL_NONE},
        {"a death with no fight here takes its first listing's fight, its death and wait kept",0,0,2,
         {{9,LATER-1,W},{9,LATER,FIRST}},1,2},
        {"a listing whose fight's net id reads 0 keeps the record's fight",9,0,2,{{0,LATER,FIRST},{9,LATER,AGAIN}},2,2},
    };
    for(size_t r=0;r<WL3_COUNT(rows);++r) {
        static wl3_cel_deads t;wl3_cel_dead *d=NULL;bool ok=true;
        memset(&t,0,sizeof(t));
        if(rows[r].died_in>=0)wl3_cel_died(&t,7,(uint32_t)rows[r].died_in,DIED,50);
        if(rows[r].removed_in)wl3_cel_removed(&t,7,rows[r].removed_in);
        for(unsigned i=0;i<rows[r].steps;++i)
            ok=ok && (int)wl3_cel_listed_dead(&t,7,rows[r].step[i].zone,rows[r].step[i].at,&d)==rows[r].step[i].verdict;
        ok=ok && d && d->listed==rows[r].listed && wl3_cel_turns_since_death(d)==rows[r].turns;
        if(!ok)printf("  row: %s\n",rows[r].name);
        CHECK(ok);
    }
    {
        static wl3_cel_deads t;wl3_cel_dead *d=(wl3_cel_dead *)&t;
        memset(&t,0,sizeof(t));
        CHECK(wl3_cel_listed_dead(&t,0,9,0,&d)==WL3_CEL_LISTED_COUNTED && !d && !t.clock);
    }
    printf("PASS combat_endlog listing rules: a dead NPC in a fight's npcs waits from its death here, or from its first "
           "sighting without one, until its removal arrives or the wait is over, then is listed, again at the 2nd, 4th, "
           "8th..., counted otherwise; a listing in another fight starts its record over, while a death with no fight here takes "
           "its first listing's and a listing whose fight reads 0 keeps the record's; only its own fight's turn starts "
           "count since its death; an NPC whose net id can't be read is only counted\n");
}

/* ---- deaths, removals and dead NPCs at turn starts: the detours ----------------------------------------------- */
static void dies(object *npc) {die_client_detour(npc,NULL,NULL);}
static void removed_here(object *zone,object *game_object) {remove_detour(zone,game_object,true,NULL);}
static void in_fight(object *npc,object *zone) {F(void *,npc,MOB_ZONE)=zone;}
static void guest_death_then_removal(void) {
    int before;
    reset();in_fight(&merc_a,&zone_a);list_npcs(&zone_a,&merc_a,&merc_b);
    at(100);dies(&merc_a);
    CHECK(base.deaths==1 && last_line_is("combat_endlog: death net=404 \"Raider\" zone=900 frame=100 n=1"));
    ms+=33;at(102);removed_here(&zone_a,&merc_a);
    CHECK(base.removes==1 && base.logs_at_remove==logs && !listed_in(&merc_a) && listed_in(&merc_b));
    CHECK(last_line_is("combat_endlog: removal net=404 zone=900 listed=1 sinceDeath=33ms/2f frame=102 n=1"));
    before=logs;ms+=WL3_CEL_REMOVAL_WAIT_MS;wl3_cel_turn_started(&zone_a);
    CHECK(logs==before && counters.turn_starts==1 && !counters.dead_listed && counters.deaths==1 && counters.removals==1);
}
/* The host's order: Die_Server sets mobState Dead before its own client runs RpcDie, and its server step empties the
 * list before its own client runs the removal. */
static void host_order_writes_no_dead_line(void) {
    int before;
    reset();in_fight(&merc_a,&zone_a);list_npcs(&zone_a,&merc_a,&merc_b);
    F(unsigned char,&merc_a,MOB_STATE)=MOB_STATE_DEAD;before=logs;
    at(100);wl3_cel_turn_started(&zone_a);
    CHECK(logs==before && !counters.dead_listed);
    ms+=16;at(101);dies(&merc_a);
    list_npcs(&zone_a,&merc_b,NULL);
    ms+=16;at(102);removed_here(&zone_a,&merc_a);
    CHECK(last_line_is("combat_endlog: removal net=404 zone=900 listed=0 sinceDeath=16ms/1f frame=102 n=1"));
    ms+=WL3_CEL_REMOVAL_WAIT_MS;wl3_cel_turn_started(&zone_a);
    CHECK(logs==before+2 && !wrote_since(before,"combat_endlog: dead ") && !counters.dead_listed && counters.turn_starts==2);
}
static void lost_removal_found_at_turn_starts(void) {
    int before;
    reset();in_fight(&merc_a,&zone_a);list_npcs(&zone_a,&merc_b,&merc_a);
    before=logs;wl3_cel_turn_started(&zone_a);CHECK(logs==before && counters.turn_starts==1);
    at(100);dies(&merc_a);
    before=logs;ms+=WL3_CEL_REMOVAL_WAIT_MS-1;wl3_cel_turn_started(&zone_a);wl3_cel_turn_started(&zone_b);
    CHECK(logs==before && counters.turn_starts==3 && !counters.dead_listed);
    ms+=1;at(160);wl3_cel_turn_started(&zone_a);
    CHECK(last_line_is("combat_endlog: dead net=404 \"Raider\" still listed zone=900 round=7 at a turn start: sinceDeath=%ums/60f "
                       "removal=0 turnsSinceDeath=2 n=1",WL3_CEL_REMOVAL_WAIT_MS));
    F(int,&zone_a,ZONE_ROUND)=8;wl3_cel_turn_started(&zone_a);
    CHECK(last_line_is("combat_endlog: dead net=404 still listed zone=900 round=8: listed dead at 2 turn starts here"));
    before=logs;wl3_cel_turn_started(&zone_a);CHECK(logs==before && counters.dead_listed==3);
    wl3_cel_turn_started(&zone_a);
    CHECK(last_line_is("combat_endlog: dead net=404 still listed zone=900 round=8: listed dead at 4 turn starts here"));
    at(400);removed_here(&zone_a,&merc_a);
    CHECK(!listed_in(&merc_a) && strstr(last_line(),"listed=1 sinceDeath=") && strstr(last_line()," after 4 turn starts listed dead"));
    before=logs;wl3_cel_turn_started(&zone_a);CHECK(logs==before && counters.dead_listed==4 && counters.turn_starts==8);
}
static void dead_without_a_death_here(void) {
    int before;
    reset();list_npcs(&zone_a,&merc_a,&merc_b);F(unsigned char,&merc_b,MOB_STATE)=MOB_STATE_DEAD;
    F(unsigned char,&merc_a,MOB_STATE)=1;
    before=logs;at(120);wl3_cel_turn_started(&zone_a);CHECK(logs==before && !counters.dead_listed);
    ms+=WL3_CEL_REMOVAL_WAIT_MS;wl3_cel_turn_started(&zone_a);
    CHECK(last_line_is("combat_endlog: dead net=405 \"Scav\" still listed zone=900 round=7 at a turn start: sinceDeath=none "
                       "removal=0 turnsSinceDeath=-1 n=1"));
    CHECK(counters.dead_listed==1);
}
static void removal_arrived_but_still_listed(void) {
    reset();in_fight(&merc_a,&zone_a);list_npcs(&zone_a,&merc_a,NULL);
    at(100);dies(&merc_a);ms+=10;removed_here(&zone_b,&merc_a);
    CHECK(base.removes==1 && listed_in(&merc_a) &&
          last_line_is("combat_endlog: removal net=404 zone=901 listed=0 sinceDeath=10ms/0f frame=100 n=1"));
    wl3_cel_turn_started(&zone_a);
    CHECK(last_line_is("combat_endlog: dead net=404 \"Raider\" still listed zone=900 round=7 at a turn start: sinceDeath=10ms/0f "
                       "removal=1 turnsSinceDeath=1 n=1"));
}
static struct { unsigned char head[0x18]; size_t length; void *element[NPCS_READ_MAX+1]; } big_array;
static void lists_that_are_not_read(void) {
    int before;
    reset();list_npcs(&zone_a,&merc_a,NULL);F(unsigned char,&merc_a,MOB_STATE)=MOB_STATE_DEAD;F(bool,&zone_a,ZONE_IN_COMBAT)=false;
    wl3_cel_removed(&deads,404,900);
    before=logs;ms+=WL3_CEL_REMOVAL_WAIT_MS;wl3_cel_turn_started(&zone_a);
    CHECK(logs==before && counters.turn_starts==1 && !counters.dead_listed);
    F(bool,&zone_a,ZONE_IN_COMBAT)=true;array_a.length=0;
    wl3_cel_turn_started(&zone_a);
    array_a.length=WL3_COUNT(array_a.element);list_a.items=NULL;wl3_cel_turn_started(&zone_a);
    memset(&big_array,0,sizeof(big_array));big_array.length=NPCS_READ_MAX+1;big_array.element[0]=&merc_a;
    list_a.items=&big_array;list_a.size=NPCS_READ_MAX+1;wl3_cel_turn_started(&zone_a);
    list_a.items=&array_a;
    wl3_cel_turn_started(&zone_b);wl3_cel_turn_started(NULL);
    CHECK(logs==before && counters.turn_starts==5 && !counters.dead_listed);
    list_a.size=-1;removed_here(&zone_a,&merc_a);
    CHECK(base.removes==1 && strstr(last_line(),"removal net=404 zone=900 listed=0 "));
}
static void other_removals(void) {
    int before;
    reset();list_npcs(&zone_a,&merc_a,NULL);
    before=logs;removed_here(&zone_a,&ranger);
    CHECK(base.removes==1 && logs==before && !counters.removals);
    removed_here(NULL,&merc_a);
    CHECK(base.removes==2 && logs==before && !counters.removals && listed_in(&merc_a));
    at(130);removed_here(&zone_a,NULL);
    CHECK(base.removes==3 && base.logs_at_remove==logs && counters.removals==1 &&
          last_line_is("combat_endlog: removal zone=900 frame=130 n=1: no GameObject here, so RpcRemoveMobFromCombat raises"));
    removed_here(&zone_a,&merc_b);
    CHECK(base.removes==4 && last_line_is("combat_endlog: removal net=405 zone=900 listed=0 sinceDeath=none frame=130 n=2"));
    die_client_detour(NULL,NULL,NULL);
    CHECK(base.deaths==1 && !counters.deaths && base.logs_at_remove==logs);
}
static void skipped_removal_keeps_it_listed(void) {
    reset();in_fight(&merc_a,&zone_a);list_npcs(&zone_a,&merc_a,&merc_b);
    CHECK(wl3_cel_debug_skip_removal(1)==-1 && !skip_removal);
    local_test_on=1;CHECK(wl3_cel_debug_skip_removal(1)==-1);
    config.debug_hooks=1;CHECK(wl3_cel_debug_skip_removal(1)==1 && wl3_cel_debug_skip_removal(-1)==1);
    at(100);dies(&merc_a);removed_here(&zone_a,&merc_b);
    CHECK(base.removes==1 && !listed_in(&merc_b) && skip_removal && !counters.removal_skips);
    F(unsigned char,&joiner,MOB_STATE)=MOB_STATE_DEAD;removed_here(&zone_a,&joiner);
    CHECK(base.removes==2 && skip_removal && !counters.removal_skips);
    ms+=20;at(101);removed_here(&zone_a,&merc_a);
    CHECK(base.removes==2 && listed_in(&merc_a) && !skip_removal && counters.removal_skips==1);
    CHECK(last_line_is("combat_endlog: removal net=404 zone=900 listed=1 sinceDeath=20ms/1f frame=101 n=3, LOCAL TEST: "
                       "skipped here, so it stays listed"));
    ms+=WL3_CEL_REMOVAL_WAIT_MS;wl3_cel_turn_started(&zone_a);
    CHECK(strstr(last_line(),"dead net=404 \"Raider\" still listed zone=900") && strstr(last_line(),"removal=0"));
    removed_here(&zone_a,&merc_a);CHECK(base.removes==3 && !listed_in(&merc_a));
    CHECK(wl3_cel_debug_skip_removal(1)==1 && wl3_cel_debug_skip_removal(0)==0 && !skip_removal);
}
static void deaths_take_the_rate_limit(void) {
    int start,before;
    reset();start=logs;
    for(unsigned i=0;i<WL3_TURNLOG_BURST+8;++i)dies(&merc_a);
    CHECK(counters.deaths==WL3_TURNLOG_BURST+8 && base.deaths==(int)WL3_TURNLOG_BURST+8 && logs==start+(int)WL3_TURNLOG_BURST);
    list_npcs(&zone_a,&merc_b,NULL);F(unsigned char,&merc_b,MOB_STATE)=MOB_STATE_DEAD;
    wl3_cel_turn_started(&zone_a);ms+=WL3_CEL_REMOVAL_WAIT_MS;wl3_cel_turn_started(&zone_a);
    CHECK(logs==start+(int)WL3_TURNLOG_BURST+1 && strstr(last_line(),"dead net=405"));
    before=logs;ms+=WL3_TURNLOG_REFILL_MS;dies(&merc_a);
    CHECK(logs==before+2 && !strcmp(lines[(logs-2)%8],"combat_endlog: 8 death and removal lines were dropped by the rate limit"));
    CHECK(strstr(last_line(),"combat_endlog: death net=404"));
    reset();death_rate.written=WL3_TURNLOG_TOTAL-1;before=logs;dies(&merc_a);
    CHECK(logs==before+2 && !strcmp(lines[(logs-2)%8],"combat_endlog: the death and removal lines reach their limit after this one"));
    before=logs;dies(&merc_a);CHECK(logs==before && counters.deaths==2);
}
static void inactive_reads_nothing(void) {
    int before;
    reset();active=0;in_fight(&merc_a,&zone_a);list_npcs(&zone_a,&merc_a,&merc_b);F(unsigned char,&merc_b,MOB_STATE)=MOB_STATE_DEAD;
    before=logs;dies(&merc_a);removed_here(&zone_a,&merc_a);wl3_cel_turn_started(&zone_a);
    CHECK(base.deaths==1 && base.removes==1 && logs==before && !listed_in(&merc_a));
    CHECK(!counters.deaths && !counters.removals && !counters.turn_starts && !counters.dead_listed && !wl3_cel_dead_find(&deads,404));
}
static void deathlog_off_keeps_the_fight_end_lines(void) {
    int before;
    reset();death_active=0;in_fight(&merc_a,&zone_a);in_fight(&merc_b,&zone_a);list_npcs(&zone_a,&merc_a,&merc_b);F(unsigned char,&merc_b,MOB_STATE)=MOB_STATE_DEAD;
    before=logs;dies(&merc_a);removed_here(&zone_a,&merc_a);ms+=WL3_CEL_REMOVAL_WAIT_MS;wl3_cel_turn_started(&zone_a);
    CHECK(base.deaths==1 && base.removes==1 && logs==before && !counters.deaths && !counters.removals && !counters.turn_starts);
    CHECK(wl3_cel_active() && !wl3_cel_death_active());
    at(130);fight_ends_here(&merc_b);
    CHECK(base.ends==1 && last_line_is("combat_endlog: end net=405 frame=130 zone=%p acting=0 server=0",(void *)&zone_a));
}
static void test_death_detours(void) {
    guest_death_then_removal();host_order_writes_no_dead_line();lost_removal_found_at_turn_starts();
    dead_without_a_death_here();removal_arrived_but_still_listed();lists_that_are_not_read();other_removals();
    skipped_removal_keeps_it_listed();deaths_take_the_rate_limit();inactive_reads_nothing();
    deathlog_off_keeps_the_fight_end_lines();
    printf("PASS combat_endlog death detours: each NPC death and removal is written with the time between them, the "
           "removal before the base call; the host's order (dead before its own RpcDie, out of the list before its own "
           "removal) writes no dead line; a dead NPC still listed in a fight in combat is written at a turn start once its "
           "removal's wait is over (or at once after a removal elsewhere, with removal=1), then at the 2nd and 4th, and "
           "the removal names the count; another fight's turn starts aren't counted; none for a fight that has ended, a "
           "list with no items, one whose size doesn't fit its array or the read limit, a downed NPC, a PC's removal, no "
           "zone, no NPC or an inactive feature; with combat_deathlog off the fight-end lines go on; the LOCAL TEST skip "
           "keeps one dead listed NPC and passes over a living one and an unlisted dead one; the lines take the shared rate limit, with the dropped "
           "count and the last line's notice\n");
}

/* ---- post-init resolution against fake metadata --------------------------------------------------------------- */
static char time_class,behaviour_class,options_class,object_class,zone_class;
typedef struct { void *code; } fake_method;
static fake_method frame_method={(void *)fake_frame},server_method={(void *)fake_is_server};
static enum { RESOLVE_ALL, NO_FRAME_COUNT, NO_IS_SERVER, NO_NET_ID, NO_CONCURRENT_MOVE, RESOLVE_CASES, NO_NPCS_LAYOUT, NO_NAME } unresolved;
Il2CppClass *wl3_class(const char *ns,const char *name) {
    if(!strcmp(ns,"UnityEngine") && !strcmp(name,"Time"))return (Il2CppClass *)&time_class;
    if(!strcmp(ns,"UnityEngine.Networking") && !strcmp(name,"NetworkBehaviour"))return (Il2CppClass *)&behaviour_class;
    if(!strcmp(ns,"InXile") && !strcmp(name,"GameOptions"))return (Il2CppClass *)&options_class;
    if(!strcmp(ns,"UnityEngine") && !strcmp(name,"Object"))return (Il2CppClass *)&object_class;
    if(!ns[0] && !strcmp(name,"CombatZone"))return (Il2CppClass *)&zone_class;
    return NULL;
}
int wl3_list_field_layout_ok(Il2CppClass *owner,const char *field) {
    return owner==(Il2CppClass *)&zone_class && !strcmp(field,"<npcs>k__BackingField") && unresolved!=NO_NPCS_LAYOUT;
}
const MethodInfo *wl3_ui_method_rva(Il2CppClass *c,const char *name,DWORD rva) {
    if(c==(Il2CppClass *)&time_class && !strcmp(name,"get_frameCount") && rva==FRAME_COUNT_RVA && unresolved!=NO_FRAME_COUNT)
        return (const MethodInfo *)&frame_method;
    if(c==(Il2CppClass *)&behaviour_class && !strcmp(name,"get_isServer") && rva==IS_SERVER_RVA && unresolved!=NO_IS_SERVER)
        return (const MethodInfo *)&server_method;
    return NULL;
}
const MethodInfo *wl3_method(Il2CppClass *c,const char *name,int argc) {
    if(argc)return NULL;
    if(c==(Il2CppClass *)&behaviour_class && !strcmp(name,"get_netId") && unresolved!=NO_NET_ID)return (const MethodInfo *)&netid_object;
    if(c==(Il2CppClass *)&options_class && !strcmp(name,"get_ConcurrentMove") && unresolved!=NO_CONCURRENT_MOVE)
        return (const MethodInfo *)&concurrent_object;
    if(c==(Il2CppClass *)&object_class && !strcmp(name,"get_name") && unresolved!=NO_NAME)return (const MethodInfo *)&name_object;
    return NULL;
}
void *wl3_method_pointer(const MethodInfo *m) {return m?((const fake_method *)m)->code:NULL;}
static void test_post(void) {
    reset();frame_count=NULL;is_server=NULL;netid_m=concurrent_m=name_m=NULL;
    unresolved=RESOLVE_ALL;wl3_cel_zone_ended(&ends,&zone_a,5);
    CHECK(post() && frame_count==fake_frame && is_server==fake_is_server && !name_m);
    CHECK(netid_m==(const MethodInfo *)&netid_object && concurrent_m==(const MethodInfo *)&concurrent_object);
    CHECK(wl3_cel_end_frame(&ends,NULL)==WL3_CEL_NONE && wl3_cel_end_frame(&ends,&zone_a)==WL3_CEL_NONE);
    for(unresolved=NO_FRAME_COUNT;unresolved<RESOLVE_CASES;++unresolved)CHECK(!post());
    unresolved=NO_NPCS_LAYOUT;CHECK(post() && !death_post());
    unresolved=RESOLVE_ALL;CHECK(death_post() && name_m==(const MethodInfo *)&name_object);
    unresolved=NO_NAME;CHECK(death_post() && !name_m && strstr(lines[(logs-2)%8],"get_name didn't bind"));
    reset();name_m=NULL;dies(&merc_a);
    CHECK(last_line_is("combat_endlog: death net=404 \"?\" zone=0 frame=100 n=1"));
    unresolved=RESOLVE_ALL;
    printf("PASS combat_endlog post-init: Time.get_frameCount and get_isServer at their RVAs, get_netId and "
           "GameOptions.get_ConcurrentMove resolved and the end table empty, any miss failing combat_endlog; "
           "combat_deathlog needs CombatZone.npcs to be a List, and without Object.get_name its lines read \"?\" for a name\n");
}

/* ---- hook windows against the image --------------------------------------------------------------------------- */
static int read_image(FILE *f,uint32_t rva,unsigned char *out,size_t n) {
    unsigned char header[4096];uint32_t pe,count,optional,i;
    if(_fseeki64(f,0,SEEK_SET) || fread(header,1,sizeof(header),f)!=sizeof(header))return 0;
    pe=*(uint32_t *)(header+0x3c);count=*(uint16_t *)(header+pe+6);optional=*(uint16_t *)(header+pe+20);
    for(i=0;i<count;i++) {
        unsigned char *s=header+pe+24+optional+40*i;uint32_t vsize=*(uint32_t *)(s+8),va=*(uint32_t *)(s+12),raw=*(uint32_t *)(s+20);
        if(rva>=va && rva+n<=va+vsize)return !_fseeki64(f,(long long)raw+(rva-va),SEEK_SET) && fread(out,1,n,f)==n;
    }
    return 0;
}
static void test_sites(const char *path) {
    FILE *f=NULL;size_t i;unsigned char bytes[64];
    if(!path){printf("SKIP combat_endlog hook windows: no GameAssembly.dll given\n");return;}
    if(fopen_s(&f,path,"rb") || !f){printf("FAIL combat_endlog: cannot open %s\n",path);++errors;return;}
    for(i=0;i<WL3_COUNT(hooks)+WL3_COUNT(death_hooks);++i) {
        const wl3_hook *h=i<WL3_COUNT(hooks)?&hooks[i]:&death_hooks[i-WL3_COUNT(hooks)];const wl3_site *s=&h->site;
        CHECK(s->length<=sizeof(bytes) && h->stolen>=5 && h->stolen<=s->length && !s->mask && !s->fixup_count);
        CHECK(read_image(f,s->rva,bytes,s->length) && !memcmp(bytes,s->expected,s->length));
    }
    fclose(f);
    printf("PASS combat_endlog hook windows: combat_endlog's %zu (Npc.EndCombat_Client, Mob.RpcStartCombat, "
           "CombatZone.EndCombat_Server) and combat_deathlog's %zu (Npc.Die_Client, CombatZone.RpcRemoveMobFromCombat) match "
           "the image byte for byte\n",WL3_COUNT(hooks),WL3_COUNT(death_hooks));
}

int main(int argc,char **argv) {
    test_records();test_ring();test_ends();test_rules();test_detours();test_dead_records();test_listed_rules();
    test_death_detours();test_post();test_sites(argc>1?argv[1]:NULL);
    if(errors){printf("combat_endlog tests: %d failures of %d checks\n",errors,checks);return 1;}
    printf("PASS combat_endlog: %d checks\n",checks);
    return 0;
}
