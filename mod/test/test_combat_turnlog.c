/* combat_turnlog: the pure rules (call-site buckets, request outcome, rate limit, repeated completion) and the real
 * detours around controlled originals. Each original is compared with a direct call on identical objects, so the
 * observer provably changes nothing unless the registered end-command filter withholds a command; this does not
 * execute native game code. */
#include "../src/features/combat_turnlog.c"
#include "../src/features/combat_turnflow.c"
#include "combat_phase_stubs.h"
#include "../src/features/combat_gate.c"
#include "../src/features/combat_allyturn_logic.h"
#include <assert.h>
#include <stdarg.h>
#include <string.h>

static int active=1,log_active=1,local=232,logs,calls,charge=4;
static char output[16384];
static void *last_self,*last_object,*component_mob;
static int last_faction;
static const MethodInfo *last_method;
static bool out_of_ap=true;
#define NETID_M ((const MethodInfo *)(uintptr_t)0x51)
#define OUT_OF_AP_M ((const MethodInfo *)(uintptr_t)0x52)
#define COST_M ((const MethodInfo *)(uintptr_t)0x53)
#define PC_CLASS ((Il2CppClass *)(uintptr_t)0x61)
#define NPC_CLASS ((Il2CppClass *)(uintptr_t)0x62)
#define RANGED_CLASS ((Il2CppClass *)(uintptr_t)0x63)
#define FAKE_NETID 0x300u
#define FINISHES_NOW 0x70u

int wl3_feature_active(const wl3_feature *f){return active && (f!=&combat_turnlog || log_active);}
bool wl3_is_player_faction(int f){return f==0 || f==1 || f==232;}
bool wl3_is_guest_faction(int f){return f==1 || f==232;}
bool wl3_player_present(int f){(void)f;return true;}
void *wl3_ui_selected_pc(int f){(void)f;return NULL;}
int wl3_combat_turns_in_force(void){return 0;}
void wl3_debug(const char *fmt,...){(void)fmt;}
int wl3_local_faction(void){return local;}
void wl3_log(const char *fmt,...) {
    char line[1024];va_list args;size_t used=strlen(output),n;++logs;
    va_start(args,fmt);vsnprintf(line,sizeof(line),fmt,args);va_end(args);
    n=strlen(line);
    if(used+n+2<sizeof(output)){memcpy(output+used,line,n);output[used+n]='\n';output[used+n+1]=0;}
}
Il2CppClass *wl3_class(const char *ns,const char *name){(void)ns;(void)name;return NULL;}
const MethodInfo *wl3_method(Il2CppClass *c,const char *name,int n){(void)c;(void)name;(void)n;return NULL;}
void *wl3_method_pointer(const MethodInfo *m){(void)m;return NULL;}
FARPROC wl3_il2cpp_export(const char *name){(void)name;return NULL;}
ptrdiff_t wl3_field_offset(Il2CppClass *c,const char *name){(void)c;(void)name;return -1;}
const MethodInfo *wl3_ui_method_rva(Il2CppClass *c,const char *name,DWORD rva){(void)c;(void)name;(void)rva;return NULL;}
void *wl3_ui_component(void *o,const char *ns,const char *type){(void)ns;(void)type;return o?component_mob:NULL;}
void *wl3_ui_unbox(void *o){return o;}
int wl3_local_test(void){return 0;}
const wl3_config *wl3_settings(void){static wl3_config c;return &c;}
int wl3_ui_invoke_checked(const MethodInfo *m,void *o,void **a,void **r) {
    (void)a;
    if(m==NETID_M){*r=(unsigned char *)o+FAKE_NETID;return 1;}
    if(m==OUT_OF_AP_M){*r=&out_of_ap;return 1;}
    if(m==COST_M){*r=&charge;return 1;}
    *r=NULL;return 0;
}
static void end_stub(void *zone,int faction,const MethodInfo *m);
void *wl3_rva(DWORD rva){return rva==END_PLAYERS_TURN_RVA?(void *)end_stub:NULL;}
static DWORD fake_caller;
DWORD wl3_rva_of(const void *address){(void)address;return fake_caller;}
static Il2CppClass *class_stub(Il2CppObject *o){return *(Il2CppClass **)o;}
static bool assignable_stub(Il2CppClass *k,Il2CppClass *c){return k==c;}

static void reset(void){logs=calls=0;output[0]=0;}
static void setup(void) {
    class_of=class_stub;assignable=assignable_stub;pc_class=PC_CLASS;ranged_class=RANGED_CLASS;
    netid_method=NETID_M;out_of_ap_method=OUT_OF_AP_M;reload_cost_method=COST_M;
    memset(&reload_rate,0,sizeof(reload_rate));memset(&call_rate,0,sizeof(call_rate));
    memset(&request_rate,0,sizeof(request_rate));memset(&recent_reloads,0,sizeof(recent_reloads));
}
static void make_mob(unsigned char *mob,Il2CppClass *klass,int faction,int ap,uint32_t net) {
    memset(mob,0,0x400);
    F(Il2CppClass *,mob,0)=klass;F(int,mob,MOB_FACTION)=faction;F(int,mob,MOB_AP)=ap;F(uint32_t,mob,FAKE_NETID)=net;
    F(bool,mob,MOB_IN_COMBAT)=true;
}

/* Models AIAction_Reload.IsComplete (0x180EB9BA7..): a non-instant reload whose finishDelay has passed (FINISHES_NOW,
 * test-only) sets reloadComplete in this call; once complete, every call charges the reload unless lucky, floored at
 * 0 like Mob.RemoveActionPoints. */
static bool complete_stub(void *action,const MethodInfo *m) {
    void *mob=F(void *,action,ACTION_MOB);
    ++calls;last_self=action;last_method=m;
    if(!F(bool,action,RELOAD_COMPLETE)) {
        if(!F(bool,action,FINISHES_NOW))return false;
        F(bool,action,RELOAD_COMPLETE)=true;
    }
    if(!F(bool,action,ACTION_LUCKY)){int ap=F(int,mob,MOB_AP)-charge;F(int,mob,MOB_AP)=ap<0?0:ap;}
    return true;
}
static void call_stub(void *input,void *object,const MethodInfo *m){++calls;last_self=input;last_object=object;last_method=m;}
/* Models EndPlayersTurn_Server: only the current faction's request sets playerRequestedEndTurn. */
static void end_stub(void *zone,int faction,const MethodInfo *m) {
    ++calls;last_self=zone;last_faction=faction;last_method=m;
    if(F(int,zone,ZONE_CURRENT)==faction)F(bool,zone,ZONE_REQUESTED)=true;
}
/* Models combat_turns' 3P gate refusing the request before the base game runs. */
static void refusing_stub(void *zone,int faction,const MethodInfo *m){++calls;last_self=zone;last_faction=faction;last_method=m;}

static void test_call_sites(void) {
    const struct { uint32_t ret; wl3_turnlog_site site; const char *name; } known[]={
        {WL3_TURNLOG_RET_AUTO,WL3_TURNLOG_SITE_AUTO,"auto"},{WL3_TURNLOG_RET_BUTTON,WL3_TURNLOG_SITE_BUTTON,"button"},
        {WL3_TURNLOG_RET_DEFERRED,WL3_TURNLOG_SITE_DEFERRED,"deferred"},{WL3_TURNLOG_RET_KEY,WL3_TURNLOG_SITE_KEY,"key"},
        {WL3_TURNLOG_RET_ACTION_BUTTON,WL3_TURNLOG_SITE_ACTION_BUTTON,"action-button"}
    };
    for(size_t i=0;i<WL3_COUNT(known);++i) {
        assert(wl3_turnlog_call_site(known[i].ret)==known[i].site);
        assert(!strcmp(wl3_turnlog_site_name(known[i].site),known[i].name));
        assert(wl3_turnlog_call_site(known[i].ret-5)==WL3_TURNLOG_SITE_INDIRECT);
    }
    assert(wl3_turnlog_call_site(0x2B9CA9u)==WL3_TURNLOG_SITE_INDIRECT);
    assert(wl3_turnlog_call_site(0)==WL3_TURNLOG_SITE_OUTSIDE);
    assert(!strcmp(wl3_turnlog_site_name(WL3_TURNLOG_SITE_INDIRECT),"indirect"));
    assert(!strcmp(wl3_turnlog_site_name(WL3_TURNLOG_SITE_OUTSIDE),"outside"));
    puts("PASS turn log: the five CallCmdEndCombatTurn return addresses name their callers; others are indirect or outside");
}
static void test_outcome(void) {
    assert(wl3_turnlog_request_outcome(232,232,true,false)==WL3_TURNLOG_ACCEPTED);
    assert(wl3_turnlog_request_outcome(232,232,false,false)==WL3_TURNLOG_NOT_APPLIED);
    assert(wl3_turnlog_request_outcome(232,1,true,false)==WL3_TURNLOG_NOT_CURRENT);
    assert(wl3_turnlog_request_outcome(232,1,false,false)==WL3_TURNLOG_NOT_CURRENT);
    /* a shared phase's member: accepted though the leader stays current and the flag stays clear */
    assert(wl3_turnlog_request_outcome(232,1,false,true)==WL3_TURNLOG_ACCEPTED_MEMBER);
    assert(!strcmp(wl3_turnlog_outcome_name(WL3_TURNLOG_ACCEPTED_MEMBER),"accepted-member"));
    assert(!strcmp(wl3_turnlog_outcome_name(WL3_TURNLOG_ACCEPTED),"accepted"));
    assert(strcmp(wl3_turnlog_outcome_name(WL3_TURNLOG_NOT_CURRENT),wl3_turnlog_outcome_name(WL3_TURNLOG_NOT_APPLIED)));
    puts("PASS turn log: a request is accepted only for the current faction with the end flag set");
}
static unsigned drain(wl3_turnlog_rate *r,uint64_t now) {
    unsigned written=0,dropped;
    while(wl3_turnlog_rate_take(r,now,&dropped)!=WL3_TURNLOG_DROP)++written;
    return written;
}
static void test_rate(void) {
    wl3_turnlog_rate r={0};unsigned dropped=99,written=0;uint64_t t=1000;wl3_turnlog_verdict v=WL3_TURNLOG_WRITE;
    assert(drain(&r,t)==WL3_TURNLOG_BURST);
    for(int i=0;i<3;++i)assert(wl3_turnlog_rate_take(&r,t,&dropped)==WL3_TURNLOG_DROP);
    assert(wl3_turnlog_rate_take(&r,t+WL3_TURNLOG_REFILL_MS-1,&dropped)==WL3_TURNLOG_DROP);
    assert(wl3_turnlog_rate_take(&r,t+WL3_TURNLOG_REFILL_MS,&dropped)==WL3_TURNLOG_WRITE && dropped==5);
    assert(wl3_turnlog_rate_take(&r,t+WL3_TURNLOG_REFILL_MS,&dropped)==WL3_TURNLOG_DROP);
    assert(drain(&r,t+1000u*WL3_TURNLOG_REFILL_MS)==WL3_TURNLOG_BURST);
    assert(wl3_turnlog_rate_take(&r,t,&dropped)==WL3_TURNLOG_DROP);
    memset(&r,0,sizeof(r));
    while(v!=WL3_TURNLOG_WRITE_LAST) {
        v=wl3_turnlog_rate_take(&r,t,&dropped);
        if(v==WL3_TURNLOG_DROP)t+=WL3_TURNLOG_REFILL_MS;else ++written;
        assert(written<=WL3_TURNLOG_TOTAL);
    }
    assert(written==WL3_TURNLOG_TOTAL);
    assert(wl3_turnlog_rate_take(&r,t+1000u*WL3_TURNLOG_REFILL_MS,&dropped)==WL3_TURNLOG_DROP);
    puts("PASS turn log: rate limit is a refilling burst with a lifetime cap, and reports the lines it dropped");
}
static void test_repeat(void) {
    wl3_turnlog_recent r={0};uintptr_t a=0x1000,b=0x2000;
    assert(!wl3_turnlog_repeat(&r,a,true,100));
    assert(wl3_turnlog_repeat(&r,a,true,116));
    assert(wl3_turnlog_repeat(&r,a,true,116+WL3_TURNLOG_REPEAT_MS));
    assert(!wl3_turnlog_repeat(&r,b,true,200));
    assert(!wl3_turnlog_repeat(&r,a,true,117+2*WL3_TURNLOG_REPEAT_MS));
    for(uintptr_t i=1;i<=WL3_TURNLOG_RECENT;++i)assert(!wl3_turnlog_repeat(&r,0x9000+i*8,true,300));
    assert(!wl3_turnlog_repeat(&r,b,true,301));
    assert(!wl3_turnlog_repeat(&r,0,true,400) && !wl3_turnlog_repeat(&r,0,true,401));
    memset(&r,0,sizeof(r));
    assert(!wl3_turnlog_repeat(&r,a,false,500) && !wl3_turnlog_repeat(&r,a,false,501));
    assert(wl3_turnlog_repeat(&r,a,true,502));
    puts("PASS turn log: a completion that starts complete, at an action address completed soon before, is flagged; a fresh completion at a reused address is not");
}

typedef struct { unsigned char action[0x80],mob[0x400],equipment[0x80],weapon[0x100],zone[0x100]; } reload_world;
static void make_reload(reload_world *w,int faction,bool complete,bool lucky,bool instant) {
    memset(w,0,sizeof(*w));
    make_mob(w->mob,PC_CLASS,faction,7,2743);
    F(void *,w->mob,MOB_EQUIPMENT)=w->equipment;F(void *,w->equipment,EQUIPMENT_WEAPON)=w->weapon;
    F(Il2CppClass *,w->weapon,0)=RANGED_CLASS;F(int,w->weapon,WEAPON_AMMO)=12;
    F(void *,w->mob,MOB_ZONE)=w->zone;F(int,w->zone,ZONE_CURRENT)=faction;
    F(void *,w->action,ACTION_MOB)=w->mob;F(bool,w->action,RELOAD_COMPLETE)=complete;F(bool,w->action,ACTION_LUCKY)=lucky;
    F(int,w->action,RELOAD_START_AMMO)=3;F(float,w->action,RELOAD_START_TIME)=10.0f;
    F(float,w->action,RELOAD_FINISH_START)=instant?-1.0f:10.5f;
}
static void link_objects(reload_world *w,reload_world *objects) {
    F(void *,w->mob,MOB_EQUIPMENT)=objects->equipment;F(void *,w->equipment,EQUIPMENT_WEAPON)=objects->weapon;
    F(void *,w->mob,MOB_ZONE)=objects->zone;F(void *,w->action,ACTION_MOB)=objects->mob;
}
static bool reload_parity(reload_world *w) {
    reload_world expected=*w;bool direct,observed;const MethodInfo *method=(const MethodInfo *)(uintptr_t)0x77;
    link_objects(&expected,&expected);direct=complete_stub(expected.action,method);
    reset();observed=complete_detour(w->action,method);
    assert(calls==1 && last_self==w->action && last_method==method && observed==direct);
    link_objects(&expected,w);
    assert(!memcmp(w,&expected,sizeof(*w)));
    return observed;
}
static void test_reload_detour(void) {
    reload_world w;int owners[]={0,1,232,4};
    setup();complete_original=complete_stub;
    for(int on=0;on<2;++on)for(size_t i=0;i<WL3_COUNT(owners);++i)for(int bits=0;bits<8;++bits) {
        bool complete=(bits&1)!=0,lucky=(bits&2)!=0,instant=(bits&4)!=0;
        active=on;setup();make_reload(&w,owners[i],complete,lucky,instant);
        assert(reload_parity(&w)==complete);
        assert(logs==(on && complete && owners[i]!=4?1:0));
    }
    active=1;setup();make_reload(&w,232,true,false,false);
    reload_parity(&w);
    assert(strstr(output,"turn_log reload net=2743 owner=232 local=232 turn=232"));
    assert(strstr(output,"ap=7->3 cost=4 ammo=3->12 wait=0.50 lucky=0 combat=1 repeat=0"));
    reload_parity(&w);
    assert(strstr(output,"ap=3->0 cost=4") && strstr(output,"repeat=1"));
    setup();make_reload(&w,232,false,false,false);F(bool,w.action,FINISHES_NOW)=true;
    assert(reload_parity(&w) && strstr(output,"ap=7->3") && strstr(output,"repeat=0"));
    make_reload(&w,232,false,false,false);F(bool,w.action,FINISHES_NOW)=true;
    assert(reload_parity(&w) && strstr(output,"ap=7->3") && strstr(output,"repeat=0"));
    assert(reload_parity(&w) && strstr(output,"ap=3->0") && strstr(output,"repeat=1"));
    setup();make_reload(&w,1,true,false,true);reload_parity(&w);
    assert(strstr(output,"ammo=-1->12 wait=-1.00"));
    setup();make_reload(&w,1,true,true,false);reload_parity(&w);
    assert(strstr(output,"ap=7->7") && strstr(output,"lucky=1"));
    setup();make_reload(&w,1,true,false,false);F(Il2CppClass *,w.weapon,0)=NPC_CLASS;reload_parity(&w);
    assert(strstr(output,"ammo=3->-1"));
    setup();make_reload(&w,1,true,false,false);
    reload_rate.primed=true;reload_rate.tokens=0;reload_rate.stamp=GetTickCount64();
    reload_parity(&w);assert(logs==0);
    puts("PASS turn log: reload completions are logged per peer with this peer's charge; a repeat charge is flagged, a new reload at a reused address is not; originals run once with unchanged results");
}
static unsigned char nested_input[64],nested_object[64];
/* Models Pc.RemoveActionPoints at 0 AP for a local PC: CheckForAutoSwitchOrEndTurn calls CallCmdEndCombatTurn, whose
 * host branch reaches CmdEndCombatTurn's tail jump, all inside IsComplete. */
static bool auto_end_stub(void *action,const MethodInfo *m) {
    bool done=complete_stub(action,m);
    void *mob=F(void *,action,ACTION_MOB);
    if(done && F(int,mob,MOB_AP)<1) {
        call_detour(nested_input,nested_object,NULL);
        host_cmd_detour(F(void *,mob,MOB_ZONE),F(int,mob,MOB_FACTION),NULL);
    }
    return done;
}
static bool line_has(const char *line,const char *token) {
    const char *end=strchr(line,'\n'),*hit=strstr(line,token);
    return hit && (!end || hit<end);
}
static void test_during_reload(void) {
    reload_world w;const char *end_call,*request,*reload;
    setup();call_original=call_stub;host_cmd_original=end_stub;complete_original=auto_end_stub;local=0;
    make_reload(&w,0,true,false,false);F(int,w.mob,MOB_AP)=charge;component_mob=w.mob;
    reset();assert(complete_detour(w.action,NULL));
    end_call=strstr(output,"turn_log end-call");request=strstr(output,"turn_log request");reload=strstr(output,"turn_log reload");
    assert(end_call && request && reload && end_call<request && request<reload);
    assert(line_has(end_call,"ap=0 allOut=1") && line_has(end_call," during_reload=1"));
    assert(line_has(request,"source=host-cmd") && line_has(request," during_reload=1"));
    assert(line_has(reload,"ap=4->0") && !line_has(reload,"during_reload"));
    reset();call_detour(nested_input,nested_object,NULL);host_cmd_detour(w.zone,0,NULL);
    assert(logs==2 && !strstr(output,"during_reload"));
    complete_original=complete_stub;local=232;
    puts("PASS turn log: an end turn from inside a reload's charge is logged before the reload line with during_reload=1; one outside a reload is not marked");
}
/* Models a managed exception thrown inside IsComplete: il2cpp raises it as a native exception that unwinds through
 * the detour's frame. */
static bool throwing_stub(void *action,const MethodInfo *m){(void)action;(void)m;++calls;RaiseException(0xE06D7363u,0,0,NULL);return false;}
static void test_reload_unwind(void) {
    reload_world w;volatile int caught=0;
    setup();complete_original=throwing_stub;call_original=call_stub;local=0;
    make_reload(&w,0,true,false,false);component_mob=w.mob;reset();
    __try { complete_detour(w.action,NULL); } __except(EXCEPTION_EXECUTE_HANDLER) { caught=1; }
    assert(caught && calls==1 && in_reload==NULL && logs==0);
    reset();call_detour(nested_input,nested_object,NULL);
    assert(logs==1 && strstr(output,"turn_log end-call") && !strstr(output,"during_reload"));
    complete_original=complete_stub;local=232;
    puts("PASS turn log: an exception unwinding out of IsComplete clears the in-reload marker, so later end-turn lines are unmarked");
}
static void test_call_detour(void) {
    unsigned char input[64]={0},object[64]={0},mob[0x400];const MethodInfo *method=(const MethodInfo *)(uintptr_t)0x78;
    setup();call_original=call_stub;
    for(int on=0;on<2;++on) {
        active=on;make_mob(mob,PC_CLASS,232,0,2743);component_mob=mob;reset();
        call_detour(input,object,method);
        assert(calls==1 && last_self==input && last_object==object && last_method==method);
        assert(logs==on);
    }
    assert(strstr(output,"turn_log end-call site=outside"));
    assert(strstr(output,"net=2743 owner=232 local=232 turn=-1 ap=0 allOut=1"));
    make_mob(mob,NPC_CLASS,0,5,2740);reset();call_detour(input,object,method);
    assert(calls==1 && strstr(output,"owner=0") && strstr(output,"ap=5 allOut=-1"));
    reset();call_detour(input,NULL,method);
    assert(calls==1 && last_object==NULL && strstr(output,"mob=none"));
    puts("PASS turn log: end-turn calls are logged with the requesting PC's local AP; the original runs once with its arguments");
}
static int gate_asks;
static bool gate_keeps;
static bool gate_automatic;
static void *gate_input,*gate_object;
static bool gate_stub(void *input,void *object,bool automatic){++gate_asks;gate_input=input;gate_object=object;gate_automatic=automatic;return gate_keeps;}
static void test_end_call_gate(void) {
    unsigned char input[64]={0},object[64]={0},mob[0x400];const MethodInfo *method=(const MethodInfo *)(uintptr_t)0x78;
    setup();call_original=call_stub;make_mob(mob,PC_CLASS,232,0,2743);component_mob=mob;
    wl3_combat_turnlog_set_end_call_gate(gate_stub);
    gate_keeps=true;gate_asks=0;reset();call_detour(input,object,method);
    assert(gate_asks==1 && gate_input==input && gate_object==object);
    assert(calls==0 && logs==1 && strstr(output,"turn_log end-call") && strstr(output," held=1"));
    gate_keeps=false;gate_asks=0;reset();call_detour(input,object,method);
    assert(gate_asks==1 && calls==1 && last_self==input && last_object==object && last_method==method && !strstr(output,"held="));
    gate_keeps=true;gate_asks=0;log_active=0;reset();call_detour(input,object,method);
    assert(gate_asks==0 && calls==1 && logs==0);
    log_active=1;wl3_combat_turnlog_set_end_call_gate(NULL);
    reset();call_detour(input,object,method);
    assert(calls==1 && !strstr(output,"held="));
    wl3_combat_turnlog_set_end_call_gate(gate_stub);gate_keeps=false;
    fake_caller=WL3_TURNLOG_RET_AUTO;gate_asks=0;reset();call_detour(input,object,method);
    assert(gate_asks==1 && gate_automatic && calls==1 && strstr(output,"site=auto ret=GA+0x7EC8B4"));
    {
        const DWORD others[]={WL3_TURNLOG_RET_BUTTON,WL3_TURNLOG_RET_DEFERRED,WL3_TURNLOG_RET_KEY,WL3_TURNLOG_RET_ACTION_BUTTON,0x123456u,0};
        for(unsigned i=0;i<sizeof(others)/sizeof(others[0]);++i){
            fake_caller=others[i];gate_asks=0;reset();call_detour(input,object,method);
            assert(gate_asks==1 && !gate_automatic && calls==1);
        }
    }
    fake_caller=0;wl3_combat_turnlog_set_end_call_gate(NULL);
    puts("PASS turn log: the end-call gate keeps a call from the game (its line says held=1), lets the others run once with their arguments, isn't asked with the turn log off, and is told which call is Auto End Turn's");
}
typedef struct { unsigned char zone[0x100],list[0x20],items[0x60],pc[3][0x400]; } zone_world;
static void make_zone(zone_world *w,int current) {
    int owners[]={232,1,232};
    memset(w,0,sizeof(*w));
    F(int,w->zone,ZONE_CURRENT)=current;F(void *,w->zone,ZONE_PCS)=w->list;
    F(void *,w->list,0x10)=w->items;F(int,w->list,0x18)=3;F(size_t,w->items,0x18)=3;
    for(int i=0;i<3;++i){make_mob(w->pc[i],PC_CLASS,owners[i],5+i,2741+(uint32_t)i);F(void *,w->items,0x20+i*8)=w->pc[i];}
}
static void request_case(void (*detour)(void *,int,const MethodInfo *),end_request_fn original,int current,int faction,const char *expect) {
    zone_world w,expected;const MethodInfo *method=(const MethodInfo *)(uintptr_t)0x79;
    make_zone(&expected,current);original(expected.zone,faction,method);
    make_zone(&w,current);reset();detour(w.zone,faction,method);
    assert(calls==1 && last_self==w.zone && last_faction==faction && last_method==method);
    assert(F(bool,w.zone,ZONE_REQUESTED)==F(bool,expected.zone,ZONE_REQUESTED) && F(int,w.zone,ZONE_CURRENT)==current);
    assert(logs==(active?1:0));
    if(expect)assert(strstr(output,expect));
}
static void test_request_detours(void) {
    setup();host_cmd_original=end_stub;guest_cmd_original=end_stub;local=0;
    active=1;
    request_case(guest_cmd_detour,end_stub,232,232,"source=guest-cmd faction=232 turn=232 outcome=accepted requested=0->1 local=0 pcs=2741:5,2743:7");
    request_case(host_cmd_detour,end_stub,1,0,"source=host-cmd faction=0 turn=1 outcome=refused-not-current requested=0->0 local=0 pcs=-");
    request_case(downed_call,end_stub,1,1,"source=downed faction=1 turn=1 outcome=accepted requested=0->1 local=0 pcs=2742:6");
    guest_cmd_original=refusing_stub;
    request_case(guest_cmd_detour,refusing_stub,232,232,"outcome=refused-not-applied requested=0->0");
    active=0;
    request_case(guest_cmd_detour,refusing_stub,232,232,NULL);
    request_case(host_cmd_detour,end_stub,232,232,NULL);
    request_case(downed_call,end_stub,232,232,NULL);
    active=1;setup();request_rate.primed=true;request_rate.tokens=0;request_rate.stamp=GetTickCount64();
    {zone_world w;make_zone(&w,232);reset();host_cmd_detour(w.zone,232,NULL);assert(calls==1 && logs==0 && F(bool,w.zone,ZONE_REQUESTED));}
    local=232;
    puts("PASS turn log: host requests from all three EndPlayersTurn_Server callers are logged with their outcome; the base game's call runs once, unchanged");
}
static void *filter_zone;static int filter_faction,filter_calls;static const char *filter_answer;
static const char *fake_filter(void *zone,int faction){++filter_calls;filter_zone=zone;filter_faction=faction;return filter_answer;}
#define ZONE_ALLY_PHASE 0x78u
/* The rule combat_allyturn registers, over the zone fields its filter reads. */
static const char *rule_filter(void *zone,int faction) {
    wl3_allyturn_end_verdict v=wl3_allyturn_judge_end_command(faction,F(int,zone,ZONE_CURRENT),F(bool,zone,ZONE_REQUESTED) || F(bool,zone,ZONE_ALLY_PHASE));
    return v==WL3_ALLYTURN_END_ACCEPT?NULL:wl3_allyturn_end_verdict_name(v);
}
static int occurrences(const char *text,const char *token) {
    int n=0;
    for(const char *hit=strstr(text,token);hit;hit=strstr(hit+1,token))++n;
    return n;
}
static void test_end_command_filter(void) {
    zone_world w;const MethodInfo *method=(const MethodInfo *)(uintptr_t)0x7a;
    setup();host_cmd_original=end_stub;guest_cmd_original=end_stub;local=0;active=1;
    wl3_combat_turnflow_set_end_command_filter(fake_filter);
    /* the filter withholds: EndPlayersTurn_Server isn't called, and one line gives the filter's reason */
    filter_answer="turn-ended";filter_calls=0;
    make_zone(&w,232);reset();guest_cmd_detour(w.zone,232,method);
    assert(calls==0 && filter_calls==1 && filter_zone==w.zone && filter_faction==232 && !F(bool,w.zone,ZONE_REQUESTED));
    assert(logs==1 && strstr(output,"source=guest-cmd faction=232 turn=232 outcome=withheld reason=turn-ended requested=0->0"));
    filter_answer="not-current";
    make_zone(&w,1);reset();host_cmd_detour(w.zone,0,method);
    assert(calls==0 && logs==1 && strstr(output,"source=host-cmd faction=0 turn=1 outcome=withheld reason=not-current requested=0->0"));
    /* the death path's request is never filtered */
    filter_calls=0;make_zone(&w,1);reset();downed_call(w.zone,1,method);
    assert(calls==1 && filter_calls==0 && strstr(output,"source=downed faction=1 turn=1 outcome=accepted"));
    /* the filter lets it through: the original runs once with its arguments, logged as before */
    filter_answer=NULL;
    request_case(guest_cmd_detour,end_stub,232,232,"source=guest-cmd faction=232 turn=232 outcome=accepted requested=0->1");
    request_case(host_cmd_detour,end_stub,1,0,"source=host-cmd faction=0 turn=1 outcome=refused-not-current requested=0->0");
    active=0;filter_answer="turn-ended";filter_calls=0;
    request_case(host_cmd_detour,end_stub,232,232,NULL);
    assert(filter_calls==0);
    active=1;
    /* a guest's End Turn, then Auto End Turn's second request after the switch: one call, one withheld line */
    wl3_combat_turnflow_set_end_command_filter(rule_filter);
    make_zone(&w,232);reset();guest_cmd_detour(w.zone,232,method);
    F(int,w.zone,ZONE_CURRENT)=5;F(bool,w.zone,ZONE_REQUESTED)=false;guest_cmd_detour(w.zone,232,method);
    assert(calls==1 && logs==2 && occurrences(output,"outcome=accepted")==1 && occurrences(output,"outcome=withheld")==1);
    assert(strstr(output,"source=guest-cmd faction=232 turn=5 outcome=withheld reason=not-current"));
    /* the second request lands in the guest's own allies' phase (the loop took the flag, the turn hasn't switched) */
    make_zone(&w,232);reset();guest_cmd_detour(w.zone,232,method);
    F(bool,w.zone,ZONE_REQUESTED)=false;F(bool,w.zone,ZONE_ALLY_PHASE)=true;guest_cmd_detour(w.zone,232,method);
    assert(calls==1 && logs==2 && occurrences(output,"outcome=withheld")==1);
    assert(strstr(output,"source=guest-cmd faction=232 turn=232 outcome=withheld reason=turn-ended"));
    /* the withheld line counts against the request lines' rate limit like any other */
    setup();request_rate.primed=true;request_rate.tokens=0;request_rate.stamp=GetTickCount64();
    make_zone(&w,5);reset();guest_cmd_detour(w.zone,232,method);
    assert(calls==0 && logs==0);
    wl3_combat_turnflow_set_end_command_filter(NULL);local=232;
    puts("PASS turn log: the end-command filter withholds an End Turn command (no EndPlayersTurn_Server call, one withheld line with its reason, inside the request rate limit) and never sees the death path; a command it lets through, and every command while the feature is inactive, run as before; an End Turn plus a second request after the switch or inside its own allies' phase (combat_allyturn's rule) = one call and one withheld line");
}
static void test_filter_without_log(void) {
    zone_world w;const MethodInfo *method=(const MethodInfo *)(uintptr_t)0x7b;
    setup();host_cmd_original=end_stub;guest_cmd_original=end_stub;local=0;active=1;log_active=0;
    wl3_combat_turnflow_set_end_command_filter(rule_filter);
    make_zone(&w,232);reset();guest_cmd_detour(w.zone,232,method);
    assert(calls==1 && last_self==w.zone && last_faction==232 && last_method==method && F(bool,w.zone,ZONE_REQUESTED));
    guest_cmd_detour(w.zone,232,method);
    assert(calls==1 && logs==0);
    make_zone(&w,1);reset();host_cmd_detour(w.zone,0,method);
    assert(calls==0 && !F(bool,w.zone,ZONE_REQUESTED) && logs==0);
    make_zone(&w,1);reset();downed_call(w.zone,1,method);
    assert(calls==1 && F(bool,w.zone,ZONE_REQUESTED) && logs==0);
    wl3_combat_turnflow_set_end_command_filter(NULL);log_active=1;local=232;
    puts("PASS turn log: with the turn log off, an End Turn command still runs once and a repeat or off-turn one is still withheld, the death path still ends the turn, and no line is written");
}
int main(void) {
    test_call_sites();test_outcome();test_rate();test_repeat();
    test_reload_detour();test_during_reload();test_reload_unwind();test_call_detour();test_end_call_gate();test_request_detours();
    test_end_command_filter();test_filter_without_log();
    return 0;
}
