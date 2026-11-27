/* t30-quest-state: quest_logic policies plus the real quest_repair detours driven by fakes (no game code
 * runs). Built by build.bat, run by run_tests.bat. */
#include "../src/core/framework.h"
#include <stdio.h>
#include <string.h>
#define WL3_QUEST_TEST 1
static ULONGLONG fake_now;
static ULONGLONG fake_ticks(void) {return fake_now;}
#define GetTickCount64 fake_ticks
#include "../src/features/quest_logic.c"
#include "../src/features/quest_repair.c"

static int errors,active=1,logs;
#define ASSERT(x) do { if(!(x)) {printf("FAIL quest line %d: %s\n",__LINE__,#x); ++errors;} } while(0)
void wl3_log(const char *fmt,...) {(void)fmt;++logs;}
void wl3_debug(const char *fmt,...) {(void)fmt;}
int wl3_feature_active(const wl3_feature *f) {(void)f;return active;}

/* ---- quest_repair fakes: a tiny globals table, quest result, lobby readiness ---- */
static int g_offered,g_enough,g_join,g_dead,q_done,server=1,scene=1,ready=1,player=1,sets,set_fail,loads,updates;
static int *slot(const char *n) {
    return !strcmp(n,QR_OFFERED)?&g_offered:!strcmp(n,QR_ENOUGH)?&g_enough:!strcmp(n,QR_JOIN)?&g_join:!strcmp(n,QR_DEAD)?&g_dead:NULL;
}
static int f_server(void) {return server;}
static int f_scene(void *d) {(void)d;return scene;}
static int f_ready(void) {return ready;}
static int f_player(void) {return player;}
static int f_get(const char *n) {int *s=slot(n);return s?*s:QR_UNKNOWN;}
static int f_set(const char *n,int v) {int *s=slot(n);++sets;if(!s||set_fail)return 0;*s=v;return 1;}
static int f_done(int h) {return h==WL3_TOPDOC_QUEST_HASH?q_done:-1;}
static void f_load(void *s,void *d,const MethodInfo *m) {(void)s;(void)d;(void)m;++loads;}
static void f_update(void *s,const MethodInfo *m) {(void)s;(void)m;++updates;}
static unsigned char drama[0x40];
static void owner_save(void) {g_offered=2;g_enough=1;g_join=0;g_dead=0;q_done=1;} /* Autosave1 21:44 */
static void tick(int n,ULONGLONG step) {while(n--){fake_now+=step;update_detour(drama,NULL);}}
static void test_repair(void) {
    ops.is_server=f_server;ops.scene_ready=f_scene;ops.players_ready=f_ready;ops.local_player=f_player;
    ops.get_global=f_get;ops.set_global=f_set;ops.quest_succeeded=f_done;load_original=f_load;update_original=f_update;
    fake_now=1000;
    /* Report-only default: detected, never written. */
    owner_save();repair_enabled=0;sets=0;
    load_detour(NULL,NULL,NULL);ASSERT(loads==1 && armed==1);
    tick(1,10);ASSERT(armed==1);           /* first ready sample only starts the settle timer */
    tick(4,300);ASSERT(armed==1 && sets==0);  /* 1.2 s: still settling */
    tick(4,300);ASSERT(armed==0 && sets==0 && g_join==0 && reports==1);
    /* Opt-in: written once, through SetVariable, and verified. */
    repair_enabled=1;load_detour(NULL,NULL,NULL);tick(12,300);ASSERT(sets==1 && g_join==1 && repairs==1 && armed==0);
    /* Idempotent: a later load (area transition, reload) finds a consistent state. */
    load_detour(NULL,NULL,NULL);tick(12,300);ASSERT(sets==1 && repairs==1);
    /* The vanilla choices at node 111 (1 or 2) are never touched. */
    owner_save();g_join=2;load_detour(NULL,NULL,NULL);tick(12,300);ASSERT(sets==1 && g_join==2);
    /* Only the exact state: other combinations never match. */
    ASSERT(wl3_topdoc_inconsistent(2,1,0,0,1));
    ASSERT(!wl3_topdoc_inconsistent(1,1,0,0,1)); /* declined quest */
    ASSERT(!wl3_topdoc_inconsistent(0,1,0,0,1)); /* 233 path without the quest */
    ASSERT(!wl3_topdoc_inconsistent(2,0,0,0,1)); /* antibiotics not delivered */
    ASSERT(!wl3_topdoc_inconsistent(2,1,1,0,1) && !wl3_topdoc_inconsistent(2,1,2,0,1));
    ASSERT(!wl3_topdoc_inconsistent(2,1,0,1,1)); /* Parker dead */
    ASSERT(!wl3_topdoc_inconsistent(2,1,0,0,0) && !wl3_topdoc_inconsistent(2,1,0,0,-1)); /* quest not (known) succeeded */
    /* Waits for every player in gameplay and a local player instance; resets the settle timer. */
    owner_save();sets=0;ready=0;load_detour(NULL,NULL,NULL);tick(20,300);ASSERT(sets==0 && armed==1);
    ready=1;player=0;tick(20,300);ASSERT(sets==0 && armed==1);
    player=1;scene=0;tick(20,300);ASSERT(sets==0 && armed==1);
    scene=1;tick(1,300);tick(5,300);ASSERT(sets==0 && armed==1);tick(3,300);ASSERT(sets==1 && g_join==1);
    /* Gives up after 180 s without everybody in gameplay; no write. */
    owner_save();sets=0;ready=0;load_detour(NULL,NULL,NULL);tick(700,300);ASSERT(armed==0 && sets==0);ready=1;
    /* Clients never arm or write (the host's SetVariable replicates). */
    owner_save();sets=0;server=0;load_detour(NULL,NULL,NULL);ASSERT(armed==0);tick(12,300);ASSERT(sets==0);server=1;
    /* A host that stops being the server after arming disarms without writing. */
    load_detour(NULL,NULL,NULL);server=0;tick(12,300);ASSERT(armed==0 && sets==0);server=1;
    /* Failed or unverified write is reported; state is not claimed repaired. */
    owner_save();set_fail=1;repairs=0;load_detour(NULL,NULL,NULL);tick(12,300);ASSERT(sets==1 && repairs==0 && g_join==0);set_fail=0;
    /* Unreadable globals / quests: skipped. */
    q_done=-1;sets=0;load_detour(NULL,NULL,NULL);tick(12,300);ASSERT(sets==0);
    /* Inactive feature: originals only, never armed. */
    active=0;owner_save();loads=updates=0;load_detour(NULL,NULL,NULL);tick(3,300);ASSERT(loads==1 && updates==3 && armed==0 && sets==0);active=1;
}

int main(void) {
    int v=-1;
    ASSERT(wl3_quest_parse_flag("0",&v) && v==0 && wl3_quest_parse_flag("1",&v) && v==1);
    ASSERT(!wl3_quest_parse_flag("",&v) && !wl3_quest_parse_flag("01",&v) && !wl3_quest_parse_flag("true",&v) && !wl3_quest_parse_flag(" 1",&v) && !wl3_quest_parse_flag(NULL,&v));
    ASSERT(wl3_quest_players_ready(0,3) && wl3_quest_players_ready(0,1) && !wl3_quest_players_ready(1,2) && !wl3_quest_players_ready(0,0) && !wl3_quest_players_ready(-1,2));
    test_repair();
    if(errors){printf("FAIL quest: %d assertion(s)\n",errors);return 1;}
    puts("PASS quest: Top Doc opt-in repair (report-only default, exact field state only, idempotent, vanilla choices untouched, host-only, waits for every player in gameplay, failure/unknown handling, inactive passthrough)");
    return 0;
}
