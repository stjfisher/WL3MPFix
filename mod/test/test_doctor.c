/* doctor.c, the Ranger HQ doctor's raise and heal list, and heal_party's raise through it: the calls the game gets,
 * their arguments and order, and what a throw in either of them does. */
#include "../src/features/doctor.c"
#include "../src/features/heal_party.c"
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

static int errors,checks;
#define CHECK(x) do { ++checks; if(!(x)) {printf("FAIL doctor line %d: %s\n",__LINE__,#x); ++errors;} } while(0)
#define F(t,p,o) (*(t *)((unsigned char *)(p)+(o)))

/* ---- fake game ------------------------------------------------------------------------------------------------ */
typedef struct { unsigned char b[0x200]; uint32_t net; } mob;
typedef struct { int n; void *item[8]; } fake_list;
static mob remote,own;
static fake_list game_pcs_list,squad;
static char mob_class,scripts_class,pc_class,behaviour_class,game_object;
static char set_state_method,rpc_method,heal_method,local_method,combat_method,netid_method,coroutine;
static enum { BIND_ALL, NO_SET_STATE, NO_RPC, NO_HEAL_LIST, BIND_CASES } missing;
static const MethodInfo *throws;
static bool heal_gives_nothing;
static struct { const MethodInfo *m; void *target; int byte_arg; int bool_arg; void *list; } calls[8];
static int call_count;

Il2CppClass *wl3_class(const char *ns,const char *name) {
    if(!*ns && !strcmp(name,"Mob"))return (Il2CppClass *)&mob_class;
    if(!*ns && !strcmp(name,"InXileScripts"))return (Il2CppClass *)&scripts_class;
    if(!*ns && !strcmp(name,"Pc"))return (Il2CppClass *)&pc_class;
    if(!strcmp(ns,"UnityEngine.Networking") && !strcmp(name,"NetworkBehaviour"))return (Il2CppClass *)&behaviour_class;
    return NULL;
}
const MethodInfo *wl3_ui_method_rva(Il2CppClass *c,const char *name,DWORD rva) {
    if(c==(Il2CppClass *)&mob_class && !strcmp(name,"SetState") && rva==0x831190 && missing!=NO_SET_STATE)return (const MethodInfo *)&set_state_method;
    if(c==(Il2CppClass *)&mob_class && !strcmp(name,"CallRpcSetState") && rva==0x813100 && missing!=NO_RPC)return (const MethodInfo *)&rpc_method;
    if(c==(Il2CppClass *)&scripts_class && !strcmp(name,"HealWithDoctorPcList") && rva==0xB48890 && missing!=NO_HEAL_LIST)
        return (const MethodInfo *)&heal_method;
    if(c==(Il2CppClass *)&pc_class && !strcmp(name,"IsLocalPlayer") && rva==0x7F43E0)return (const MethodInfo *)&local_method;
    if(c==(Il2CppClass *)&mob_class && !strcmp(name,"get_isInCombat") && rva==0x836F30)return (const MethodInfo *)&combat_method;
    return NULL;
}
/* The invoke as the game would run it: SetState writes the state, a throw comes back as 0 with nothing done. */
int wl3_ui_invoke_checked(const MethodInfo *m,void *o,void **args,void **out) {
    if(call_count<8) {
        calls[call_count].m=m;calls[call_count].target=o;calls[call_count].list=NULL;
        calls[call_count].byte_arg=args && m!=(const MethodInfo *)&heal_method?*(uint8_t *)args[0]:-1;
        calls[call_count].bool_arg=args && m==(const MethodInfo *)&set_state_method?*(bool *)args[1]:-1;
        if(m==(const MethodInfo *)&heal_method)calls[call_count].list=args[0];
        ++call_count;
    }
    if(out)*out=NULL;
    if(m==throws)return 0;
    if(m==(const MethodInfo *)&set_state_method)F(uint8_t,o,MOB_STATE)=*(uint8_t *)args[0];
    if(m==(const MethodInfo *)&heal_method && out)*out=heal_gives_nothing?NULL:&coroutine;
    return 1;
}
static void reset_calls(void) {memset(calls,0,sizeof(calls));call_count=0;throws=NULL;heal_gives_nothing=false;}
static void unbind(void) {set_state_m=rpc_state_m=heal_list_m=NULL;}

/* ---- heal_party's host side ----------------------------------------------------------------------------------- */
static char last[600];static int log_count,faction_of_this_peer;
static int active=1;
void wl3_log(const char *fmt,...) {va_list a;va_start(a,fmt);vsnprintf(last,sizeof(last),fmt,a);va_end(a);++log_count;}
int wl3_feature_active(const wl3_feature *f) {(void)f;return active;}
int wl3_local_faction(void) {return faction_of_this_peer;}
static bool fake_is_local(void *pc,const MethodInfo *m) {(void)m;return pc==&own;}
static bool fake_in_combat(void *pc,const MethodInfo *m) {(void)pc;(void)m;return false;}
static uint32_t fake_netid(void *o,const MethodInfo *m) {(void)m;return ((mob *)o)->net;}
static void *fake_heal_list(void *l,const MethodInfo *m) {(void)l;(void)m;return NULL;}
void *wl3_rva(DWORD rva) {
    return rva==0x7F43E0?(void *)fake_is_local:rva==0xB48890?(void *)fake_heal_list:rva==0x836F30?(void *)fake_in_combat:NULL;
}
const MethodInfo *wl3_method(Il2CppClass *c,const char *name,int argc) {
    return c==(Il2CppClass *)&behaviour_class && !strcmp(name,"get_netId") && !argc?(const MethodInfo *)&netid_method:NULL;
}
void *wl3_method_pointer(const MethodInfo *m) {return m==(const MethodInfo *)&netid_method?(void *)fake_netid:NULL;}
static wl3_lh_revive_fn bound_revive;
void wl3_lh_bind_revive(wl3_lh_revive_fn fn) {bound_revive=fn;}
int wl3_lh_host_ready(void) {return 0;}
int wl3_lh_send_revive(const unsigned char *p,size_t n) {(void)p;(void)n;return 0;}
int wl3_lh_mode(void) {return 0;}
void *wl3_ui_singleton(const char *ns,const char *type) {return !*ns && !strcmp(type,"Game")?(void *)&game_object:NULL;}
void *wl3_ui_get(void *o,const char *f) {return o==&game_object && !strcmp(f,"pcs")?(void *)&game_pcs_list:NULL;}
int wl3_ui_count(void *l) {return l?((fake_list *)l)->n:0;}
void *wl3_ui_item(void *l,int i) {return l && i>=0 && i<((fake_list *)l)->n?((fake_list *)l)->item[i]:NULL;}
void *wl3_ui_unbox(void *o) {return o;}
void *wl3_ui_call(void *o,const char *name,int argc,void **args) {(void)o;(void)name;(void)argc;(void)args;return NULL;}
int wl3_ui_alive(void *o) {return o!=NULL;}

static void make(mob *m,uint32_t net,int faction,int state) {
    memset(m,0,sizeof(*m));m->net=net;F(int,m,WL3_MOB_FACTION)=faction;F(uint8_t,m,MOB_STATE)=(uint8_t)state;
}
static bool call_is(int i,const void *method,const void *target,int byte_arg,int bool_arg) {
    return i<call_count && calls[i].m==(const MethodInfo *)method && calls[i].target==target && calls[i].byte_arg==byte_arg &&
           calls[i].bool_arg==bool_arg;
}

static void binding(void) {
    for(missing=NO_SET_STATE;missing<BIND_CASES;++missing){unbind();CHECK(!wl3_doctor_bind());}
    missing=BIND_ALL;unbind();CHECK(wl3_doctor_bind() && wl3_doctor_bind());
    CHECK(set_state_m==(const MethodInfo *)&set_state_method && rpc_state_m==(const MethodInfo *)&rpc_method &&
          heal_list_m==(const MethodInfo *)&heal_method);
    printf("PASS doctor binding: Mob.SetState, Mob.CallRpcSetState and InXileScripts.HealWithDoctorPcList each by name "
           "and RVA, any miss fails, a second bind keeps them\n");
}
static void the_raise(void) {
    make(&remote,861,1,3);reset_calls();
    CHECK(wl3_doctor_raise(&remote) && call_count==2 && F(uint8_t,&remote,MOB_STATE)==0);
    CHECK(call_is(0,&set_state_method,&remote,0,0) && call_is(1,&rpc_method,&remote,0,-1));
    make(&remote,861,1,3);reset_calls();throws=(const MethodInfo *)&set_state_method;
    CHECK(!wl3_doctor_raise(&remote) && call_count==1 && F(uint8_t,&remote,MOB_STATE)==3);
    make(&remote,861,1,3);reset_calls();throws=(const MethodInfo *)&rpc_method;
    CHECK(!wl3_doctor_raise(&remote) && call_count==2 && F(uint8_t,&remote,MOB_STATE)==0);
    reset_calls();CHECK(!wl3_doctor_raise(NULL) && !call_count);
    unbind();reset_calls();CHECK(!wl3_doctor_raise(&remote) && !call_count);
    missing=BIND_ALL;CHECK(wl3_doctor_bind());
    printf("PASS doctor raise: SetState(Alive, isServer false) then CallRpcSetState(Alive) on the character; a throw in "
           "SetState sends no RPC and answers 0, a throw in the RPC answers 0; nothing is called without a character "
           "or bindings\n");
}
static void the_heal_list(void) {
    reset_calls();
    CHECK(wl3_doctor_heal(&squad)==&coroutine && call_count==1 && calls[0].m==(const MethodInfo *)&heal_method &&
          !calls[0].target && calls[0].list==&squad);
    reset_calls();throws=(const MethodInfo *)&heal_method;CHECK(!wl3_doctor_heal(&squad));
    reset_calls();heal_gives_nothing=true;CHECK(!wl3_doctor_heal(&squad));
    reset_calls();CHECK(!wl3_doctor_heal(NULL) && !call_count);
    printf("PASS doctor heal list: the static HealWithDoctorPcList with the list, its coroutine back; NULL after a "
           "throw, when it started nothing, or without a list\n");
}
static void heal_partys_raise(void) {
    const MethodInfo *probe=(const MethodInfo *)&local_method;
    unbind();missing=NO_RPC;CHECK(!post() && strstr(last,"heal_party post_init FAIL"));
    missing=BIND_ALL;unbind();CHECK(post() && bound_revive==on_revive);
    faction_of_this_peer=0;
    make(&own,860,0,3);make(&remote,861,1,3);reset_calls();
    CHECK(member_probe(&own,probe) && !call_count);
    CHECK(!member_probe(&remote,probe) && call_is(0,&set_state_method,&remote,0,0) && call_is(1,&rpc_method,&remote,0,-1));
    CHECK(!strcmp(last,"heal_party revived net=861 owner=1 state=3->0 (doctor heal by the host)"));
    make(&remote,861,1,3);reset_calls();throws=(const MethodInfo *)&set_state_method;
    CHECK(!member_probe(&remote,probe) && call_count==1);
    CHECK(!strcmp(last,"heal_party revive FAILED net=861 owner=1 state=3->3 (doctor heal by the host)"));
    make(&remote,861,1,3);reset_calls();throws=(const MethodInfo *)&rpc_method;
    CHECK(!member_probe(&remote,probe) && !strcmp(last,"heal_party revive FAILED net=861 owner=1 state=3->0 (doctor heal by the host)"));
    {
        unsigned char wire[WL3_HEAL_REVIVE_SIZE];
        make(&remote,861,232,3);game_pcs_list.n=1;game_pcs_list.item[0]=&remote;reset_calls();
        CHECK(wl3_heal_revive_encode(861,wire,sizeof(wire)));on_revive(232,wire,sizeof(wire));
        CHECK(call_is(0,&set_state_method,&remote,0,0) && call_is(1,&rpc_method,&remote,0,-1));
        CHECK(!strcmp(last,"heal_party revived net=861 owner=232 state=3->0 (doctor heal by guest B)"));
    }
    printf("PASS doctor heal_party: post_init fails without the doctor's bindings; the host raises another player's "
           "incapacitated character through the doctor's pair (its own stays vanilla), for its own heal and for a "
           "guest's request, and its line says revive FAILED when either call threw\n");
}

int main(void) {
    setvbuf(stdout,NULL,_IONBF,0);
    binding();
    the_raise();
    the_heal_list();
    heal_partys_raise();
    if(errors){printf("doctor tests: %d failures of %d checks\n",errors,checks);return 1;}
    printf("PASS doctor: %d checks\n",checks);
    return 0;
}
