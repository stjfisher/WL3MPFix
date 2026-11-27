/* npc_turn_guard: the real detour driven against a model of the base game's Npc.StartCombatTurn_Client
 * (VA 0x180951710), for a guest's NPC with and without a zone, and what it reports to combat_endlog.
 * Usage: test_npc_turn_guard [GameAssembly.dll]: with the DLL, the hook window and everything the call does before its
 * zone store must equal the image's bytes. */
#include "../src/features/npc_turn_guard.c"
#include <setjmp.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

static int errors,checks;
#define CHECK(x) do { ++checks; if(!(x)) {printf("FAIL npc_turn_guard line %d: %s\n",__LINE__,#x); ++errors;} } while(0)

/* ---- framework stubs and combat_endlog's entry ---------------------------------------------------------------- */
static int active=1,local_test=1,logs;
static wl3_config config={3,1,1,0};
static char last_line[512];
int wl3_feature_active(const wl3_feature *f) {(void)f;return active;}
int wl3_local_test(void) {return local_test;}
const wl3_config *wl3_settings(void) {return &config;}
void wl3_log(const char *fmt,...) {va_list a;va_start(a,fmt);vsnprintf(last_line,sizeof(last_line),fmt,a);va_end(a);++logs;}
static struct { int calls;void *npc;int round;wl3_cel_guard guard;bool zone_store_done; } reported;
static struct { int turns,raised,stores,selects,turn_client_calls; } base;
void wl3_cel_client_turn(void *npc,int round,wl3_cel_guard guard) {
    ++reported.calls;reported.npc=npc;reported.round=round;reported.guard=guard;reported.zone_store_done=base.stores>0;
}

/* ---- fake game objects and the base game's methods ------------------------------------------------------------ */
typedef struct { unsigned char b[0x400]; } object;
#define ZONE_CURRENT_NPC 0xC0u
#define MOB_MOVED 0x2BFu
static object merc,zone;
static bool host,raising;
static jmp_buf raise_env;

static bool fake_is_server(void *o,const MethodInfo *m) {(void)o;(void)m;return host;}
static void fake_mob_turn_client(void *o,int round,const MethodInfo *m) {(void)round;(void)m;++base.turn_client_calls;F(bool,o,MOB_MOVED)=false;}
/* Npc.StartCombatTurn_Client: Mob.StartCombatTurn_Client, then on a client the zone store that raises without a zone
 * (raising: unwinds past the detour, as the NullReferenceException does), Select and RefreshClosed. */
static void base_turn(void *npc,int round,const MethodInfo *m) {
    void *z;
    ++base.turns;fake_mob_turn_client(npc,round,m);
    if(!host) {
        z=F(void *,npc,MOB_ZONE);
        if(!z){++base.raised;if(raising)longjmp(raise_env,1);return;}
        F(void *,z,ZONE_CURRENT_NPC)=npc;++base.stores;
    }
    ++base.selects;
}
static void reset(bool with_zone) {
    memset(&base,0,sizeof(base));memset(&reported,0,sizeof(reported));memset(&merc,0,sizeof(merc));memset(&zone,0,sizeof(zone));
    F(void *,&merc,MOB_ZONE)=with_zone?&zone:NULL;F(bool,&merc,MOB_MOVED)=true;
    active=1;local_test=1;config.debug_hooks=1;debug_bypass=0;host=false;
    turn_original=base_turn;is_server=fake_is_server;mob_turn_client=fake_mob_turn_client;
}
static void client_turn(int round) {turn_detour(&merc,round,NULL);}

/* ---- the detour ----------------------------------------------------------------------------------------------- */
static void npc_with_a_zone_runs_the_base_call(void) {
    unsigned before=wl3_ntg_guarded();
    reset(true);client_turn(2);
    CHECK(base.turns==1 && base.stores==1 && base.selects==1 && !base.raised && F(void *,&zone,ZONE_CURRENT_NPC)==&merc);
    CHECK(reported.calls==1 && reported.npc==&merc && reported.round==2 && reported.guard==WL3_CEL_GUARD_NONE);
    CHECK(!reported.zone_store_done && wl3_ntg_guarded()==before);
}
static void npc_without_a_zone_skips_the_store(void) {
    unsigned before=wl3_ntg_guarded();
    reset(false);client_turn(3);
    CHECK(!base.turns && !base.raised && !base.selects && base.turn_client_calls==1 && !F(bool,&merc,MOB_MOVED));
    CHECK(reported.calls==1 && reported.npc==&merc && reported.round==3 && reported.guard==WL3_CEL_GUARD_SKIPPED);
    CHECK(wl3_ntg_guarded()==before+1);
    client_turn(4);
    CHECK(base.turn_client_calls==2 && !base.turns && reported.calls==2 && reported.round==4 && wl3_ntg_guarded()==before+2);
}
static void bypass_lets_the_base_game_raise(void) {
    unsigned before;
    reset(false);
    local_test=0;CHECK(wl3_ntg_debug_bypass(1)==-1 && !debug_bypass);
    local_test=1;config.debug_hooks=0;CHECK(wl3_ntg_debug_bypass(1)==-1 && !debug_bypass);
    config.debug_hooks=1;CHECK(wl3_ntg_debug_bypass(1)==1 && wl3_ntg_debug_bypass(-1)==1 && strstr(last_line,"bypass=1"));
    before=wl3_ntg_guarded();raising=true;
    if(!setjmp(raise_env))client_turn(3);
    raising=false;
    CHECK(base.raised==1 && base.turns==1 && reported.calls==1 && reported.guard==WL3_CEL_GUARD_BYPASSED);
    CHECK(wl3_ntg_guarded()==before);
    CHECK(wl3_ntg_debug_bypass(0)==0 && !debug_bypass);
}
static void host_and_inactive_run_the_base_game(void) {
    unsigned before=wl3_ntg_guarded();
    reset(false);host=true;client_turn(3);
    CHECK(base.turns==1 && !base.raised && base.selects==1 && !reported.calls);
    reset(false);active=0;client_turn(3);
    CHECK(base.turns==1 && base.raised==1 && !reported.calls && !wl3_ntg_active());
    CHECK(wl3_ntg_guarded()==before);
}
static void test_detour(void) {
    npc_with_a_zone_runs_the_base_call();npc_without_a_zone_skips_the_store();bypass_lets_the_base_game_raise();
    host_and_inactive_run_the_base_game();
    printf("PASS npc_turn_guard detour: a guest NPC without a zone gets Mob.StartCombatTurn_Client and no zone store, "
           "Select or raise, and each such turn is counted; with a zone, on the host, inactive or bypassed, the base "
           "call; every client turn start is reported with what the guard did, before a bypassed call raises\n");
}

/* ---- post-init resolution against fake metadata --------------------------------------------------------------- */
static char behaviour_class,mob_class;
typedef struct { void *code; } fake_method;
static fake_method server_method={(void *)fake_is_server},turn_client_method={(void *)fake_mob_turn_client};
static enum { RESOLVE_ALL, NO_IS_SERVER, NO_MOB_TURN_CLIENT, RESOLVE_CASES } unresolved;
Il2CppClass *wl3_class(const char *ns,const char *name) {
    if(!strcmp(ns,"UnityEngine.Networking") && !strcmp(name,"NetworkBehaviour"))return (Il2CppClass *)&behaviour_class;
    if(!*ns && !strcmp(name,"Mob"))return (Il2CppClass *)&mob_class;
    return NULL;
}
const MethodInfo *wl3_ui_method_rva(Il2CppClass *c,const char *name,DWORD rva) {
    if(c==(Il2CppClass *)&behaviour_class && !strcmp(name,"get_isServer") && rva==IS_SERVER_RVA && unresolved!=NO_IS_SERVER)
        return (const MethodInfo *)&server_method;
    if(c==(Il2CppClass *)&mob_class && !strcmp(name,"StartCombatTurn_Client") && rva==MOB_TURN_CLIENT_RVA && unresolved!=NO_MOB_TURN_CLIENT)
        return (const MethodInfo *)&turn_client_method;
    return NULL;
}
void *wl3_method_pointer(const MethodInfo *m) {return m?((const fake_method *)m)->code:NULL;}
static void test_post(void) {
    reset(false);is_server=NULL;mob_turn_client=NULL;
    unresolved=RESOLVE_ALL;
    CHECK(post() && is_server==fake_is_server && mob_turn_client==fake_mob_turn_client && strstr(last_line,"npc_turn_guard ready"));
    for(unresolved=NO_IS_SERVER;unresolved<RESOLVE_CASES;++unresolved)CHECK(!post() && strstr(last_line,"not resolved"));
    unresolved=RESOLVE_ALL;
    CHECK(WL3_COUNT(hooks)==1 && WL3_COUNT(deps)==1 && !strcmp(deps[0],"ui_api"));
    printf("PASS npc_turn_guard post-init: get_isServer and Mob.StartCombatTurn_Client at their RVAs, and nothing else; "
           "either miss fails the guard; no dependency on the log lines' feature\n");
}

/* ---- hook window and the guarded prefix against the image ----------------------------------------------------- */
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
/* Everything Npc.StartCombatTurn_Client does before its zone store, which the guard stands in for: the metadata
 * initialization, the call into Mob.StartCombatTurn_Client (VA 0x180951742), get_isServer and its branch past the store,
 * then mov rcx,[rbx+88h] / test rcx,rcx / je to the raise (VA 0x18095175F). */
static const unsigned char before_store[]={0x48,0x89,0x5c,0x24,0x08,0x57,0x48,0x83,0xec,0x30,0x80,0x3d,0x65,0x64,0x23,0x03,
    0x00,0x8b,0xfa,0x48,0x8b,0xd9,0x75,0x12,0x8b,0x0d,0x62,0x1f,0xba,0x02,0xe8,0xbd,0xf9,0x99,0xff,0xc6,0x05,0x4c,0x64,0x23,
    0x03,0x01,0x45,0x33,0xc0,0x8b,0xd7,0x48,0x8b,0xcb,0xe8,0xa9,0x02,0xee,0xff,0x33,0xd2,0x48,0x8b,0xcb,0xe8,0x4f,0xe7,0x40,
    0x01,0x84,0xc0,0x75,0x22,0x48,0x8b,0x8b,0x88,0x00,0x00,0x00,0x48,0x85,0xc9,0x0f,0x84,0xd3,0x00,0x00,0x00};
static void test_sites(const char *path) {
    FILE *f=NULL;size_t i;unsigned char bytes[sizeof(before_store)];int32_t rel;
    if(!path){printf("SKIP npc_turn_guard hook window: no GameAssembly.dll given\n");return;}
    if(fopen_s(&f,path,"rb") || !f){printf("FAIL npc_turn_guard: cannot open %s\n",path);++errors;return;}
    for(i=0;i<WL3_COUNT(hooks);++i) {
        const wl3_site *s=&hooks[i].site;
        CHECK(s->length<=sizeof(bytes) && hooks[i].stolen>=5 && hooks[i].stolen<=s->length && !s->mask && !s->fixup_count);
        CHECK(read_image(f,s->rva,bytes,s->length) && !memcmp(bytes,s->expected,s->length));
    }
    CHECK(read_image(f,0x951710u,bytes,sizeof(before_store)) && !memcmp(bytes,before_store,sizeof(before_store)));
    memcpy(&rel,before_store+0x33,4);CHECK(before_store[0x32]==0xE8 && 0x951747u+(uint32_t)rel==MOB_TURN_CLIENT_RVA);
    memcpy(&rel,before_store+0x3d,4);CHECK(before_store[0x3c]==0xE8 && 0x951751u+(uint32_t)rel==IS_SERVER_RVA);
    memcpy(&rel,before_store+0x48,4);CHECK(!memcmp(before_store+0x45,"\x48\x8b\x8b",3) && (uint32_t)rel==MOB_ZONE);
    fclose(f);
    printf("PASS npc_turn_guard hook window: Npc.StartCombatTurn_Client matches the image byte for byte, and so does all "
           "of it before its zone store: Mob.StartCombatTurn_Client, then get_isServer, then the combatZone load\n");
}

int main(int argc,char **argv) {
    test_detour();test_post();test_sites(argc>1?argv[1]:NULL);
    if(errors){printf("npc_turn_guard tests: %d failures of %d checks\n",errors,checks);return 1;}
    printf("PASS npc_turn_guard: %d checks\n",checks);
    return 0;
}
