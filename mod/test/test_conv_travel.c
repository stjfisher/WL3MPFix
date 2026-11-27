/* mod_options_convtravel: the real detours of both Conditionals wrappers around controlled originals, with the
 * conversation lookup, the combat count and the host's option faked. No native game code is executed. */
#include <windows.h>
static DWORD fixture_now=0x10000000u;
static DWORD fixture_tick(void){return fixture_now;}
#define GetTickCount fixture_tick
#include "../src/features/mod_options_convtravel.c"
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

static int errors;
#define CHECK(x) do{if(!(x)){printf("FAIL conv_travel line %d: %s\n",__LINE__,#x);++errors;}}while(0)

#define ACTIVE_M ((const MethodInfo *)(uintptr_t)0x41)
#define COMBATS_M ((const MethodInfo *)(uintptr_t)0x42)
#define HOLDER ((Il2CppClass *)(uintptr_t)0x43)
#define ORIGINAL_M ((const MethodInfo *)(uintptr_t)0x44)
#define HATCH 2044162742
#define UNLISTED 1495033267

static int feature_on=1,exit_option,combat_count,manager_readable=1,logs,option_reads,lookups,original_calls;
static bool vanilla_result;
static char last_log[512];
static unsigned char manager_object[0x40];
static void *active_record,*original_player;
static const MethodInfo *original_method;

int wl3_feature_active(const wl3_feature *f){CHECK(f==&mod_options_convtravel);return feature_on;}
int wl3_mo_value(int option){CHECK(option==WL3_MO_EXIT);++option_reads;return exit_option;}
void wl3_log(const char *fmt,...){va_list ap;va_start(ap,fmt);_vsnprintf_s(last_log,sizeof(last_log),_TRUNCATE,fmt,ap);va_end(ap);++logs;}
int wl3_static_get(Il2CppClass *c,const char *name,void *out) {
    CHECK(c==HOLDER && !strcmp(name,"instance"));
    if(manager_readable<0)return 0;
    *(void **)out=manager_readable?manager_object:NULL;return 1;
}
static void *fake_active_conversation(void *self,const MethodInfo *m){CHECK(self==NULL && m==ACTIVE_M);++lookups;return active_record;}
static int fake_active_combats(void *manager,const MethodInfo *m){CHECK(manager==manager_object && m==COMBATS_M);return combat_count;}
void *wl3_method_pointer(const MethodInfo *m) {
    if(m==ACTIVE_M)return (void *)fake_active_conversation;
    if(m==COMBATS_M)return (void *)fake_active_combats;
    return NULL;
}
FARPROC wl3_il2cpp_export(const char *name){(void)name;return NULL;}
Il2CppClass *wl3_class(const char *ns,const char *name){(void)ns;(void)name;return NULL;}
const MethodInfo *wl3_method(Il2CppClass *c,const char *name,int argc){(void)c;(void)name;(void)argc;return NULL;}
ptrdiff_t wl3_field_offset(Il2CppClass *c,const char *name){(void)c;(void)name;return -1;}

static bool fake_allpcs(void *player,const MethodInfo *m){++original_calls;original_player=player;original_method=m;return vanilla_result;}
static bool fake_allplayers(const MethodInfo *m){++original_calls;original_method=m;return vanilla_result;}

typedef struct { unsigned char flow[0x20],player[0x30],record[0x30]; } conversation;
static void make_conversation(conversation *c,int file,bool local_player) {
    memset(c,0,sizeof(*c));
    OF(int,c->flow,0x18)=file;OF(void *,c->player,0x28)=c->flow;
    OF(void *,c->record,0x28)=local_player?c->player:NULL;
}
static void next_case(void){fixture_now+=TRAVEL_LOG_REPEAT_MS+1u;logs=option_reads=lookups=original_calls=0;last_log[0]=0;}
static bool via_allpcs(conversation *c) {
    bool r;next_case();r=allpcs_detour(c->player,ORIGINAL_M);
    CHECK(original_calls==1 && original_player==c->player && original_method==ORIGINAL_M && lookups==0);
    return r;
}
static bool via_allplayers(conversation *c) {
    bool r;next_case();active_record=c?c->record:NULL;r=allplayers_detour(ORIGINAL_M);
    CHECK(original_calls==1 && original_method==ORIGINAL_M);
    return r;
}
static void setup(void) {
    allpcs_original=fake_allpcs;allplayers_original=fake_allplayers;
    active_m=ACTIVE_M;combats_m=COMBATS_M;combat_holder=HOLDER;
    feature_on=1;exit_option=1;combat_count=0;manager_readable=1;vanilla_result=false;
    logged_kind=logged_file=0;logged_at=0;
}

static void vanilla_true_passes_through(void) {
    conversation c;setup();make_conversation(&c,HATCH,true);vanilla_result=true;
    CHECK(via_allpcs(&c) && option_reads==0 && logs==0);
    CHECK(via_allplayers(&c) && option_reads==0 && lookups==0 && logs==0);
}
static void option_off_and_inactive_keep_vanilla(void) {
    conversation c;setup();make_conversation(&c,HATCH,true);
    exit_option=0;
    CHECK(!via_allpcs(&c) && option_reads==1 && logs==0);
    CHECK(!via_allplayers(&c) && option_reads==1 && logs==0);
    exit_option=1;feature_on=0;
    CHECK(!via_allpcs(&c) && option_reads==0 && logs==0);
    CHECK(!via_allplayers(&c) && option_reads==0 && lookups==0 && logs==0);
}
static void listed_file_travels(void) {
    conversation c;setup();make_conversation(&c,HATCH,true);
    CHECK(via_allpcs(&c) && logs==1 && strstr(last_log,"conversation 2044162742 travel offered")
          && strstr(last_log,"AreAllPlayersAndPcsInConversation"));
    CHECK(via_allplayers(&c) && lookups==1 && logs==1 && strstr(last_log,"AreAllPlayersPresentInConversation"));
}
static void unlisted_or_missing_flow_keeps_vanilla(void) {
    conversation c;setup();make_conversation(&c,UNLISTED,true);
    CHECK(!via_allpcs(&c) && logs==0);
    CHECK(!via_allplayers(&c) && logs==0);
    make_conversation(&c,HATCH,false);
    CHECK(!via_allplayers(&c) && lookups==1 && logs==0);
    CHECK(!via_allplayers(NULL) && lookups==1 && logs==0);
    OF(void *,c.player,0x28)=NULL;
    CHECK(!via_allpcs(&c) && logs==0);
}
static void combat_keeps_vanilla(void) {
    conversation c;setup();make_conversation(&c,HATCH,true);
    combat_count=1;
    CHECK(!via_allpcs(&c) && logs==1 && strstr(last_log,"still waits for everyone: 1 active combat(s)"));
    CHECK(!via_allplayers(&c) && logs==1 && strstr(last_log,"1 active combat(s)"));
    combat_count=0;manager_readable=-1;
    CHECK(!via_allpcs(&c) && logs==1 && strstr(last_log,"combat state unknown, vanilla gate kept") && !strstr(last_log,"-1"));
    manager_readable=0;
    CHECK(!via_allplayers(&c) && logs==1 && strstr(last_log,"combat state unknown, vanilla gate kept"));
}
static void repeated_evaluation_logs_once(void) {
    conversation c;setup();make_conversation(&c,HATCH,true);
    CHECK(via_allpcs(&c) && logs==1);
    CHECK(allpcs_detour(c.player,ORIGINAL_M) && logs==1);
    combat_count=2;
    CHECK(!allpcs_detour(c.player,ORIGINAL_M) && logs==2 && strstr(last_log,"2 active combat(s)"));
}

int main(void) {
    vanilla_true_passes_through();
    option_off_and_inactive_keep_vanilla();
    listed_file_travels();
    unlisted_or_missing_flow_keeps_vanilla();
    combat_keeps_vanilla();
    repeated_evaluation_logs_once();
    printf("%s conv_travel (both Conditionals detours: vanilla true kept, option off / inactive / unlisted / remote record / "
           "combat / unknown combat keep vanilla, listed file travels, one log line per outcome)\n",errors?"FAIL":"PASS");
    return errors?1:0;
}
