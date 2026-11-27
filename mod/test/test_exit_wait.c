#include <stdio.h>
#include <stdarg.h>
#include "../src/features/exit_wait.c"
static int errors,enabled=1;static bool ishost=true;static unsigned shown[2];
static unsigned char barrier_mem[80],event_mem[80],peer1[16],peer2[16],replacement[16];
static uintptr_t peer_b=(uintptr_t)peer2;static bool b_present=true;
static int transition_state=13,travel_calls,travel_scene;static bool transition_active;
static Il2CppObject *roots[128];
#define CHECK(x) do{if(!(x)){printf("FAIL exit wait %d: %s\n",__LINE__,#x);++errors;}}while(0)
void wl3_log(const char *f,...){(void)f;}void wl3_debug(const char *f,...){(void)f;}
int wl3_feature_active(const wl3_feature *f){(void)f;return enabled;}
int wl3_local_test(void){return 0;}const wl3_config *wl3_settings(void){static wl3_config c;return &c;}
uint32_t wl3_gc_handle(Il2CppObject *o,int pinned){unsigned i;(void)pinned;for(i=1;i<128;i++)if(!roots[i]){roots[i]=o;return i;}return 0;}
Il2CppObject *wl3_gc_target(uint32_t h){return roots[h];}void wl3_gc_free(uint32_t h){roots[h]=NULL;}
bool wl3_connection_for_faction(int f,uintptr_t *p,int *id){*id=f==1?1:2;*p=f==1?(uintptr_t)peer1:peer_b;return f==1 || (f==232 && b_present);}
int wl3_faction_for_connection(const void *p){return p==peer1?1:(uintptr_t)p==peer_b?232:-1;}
size_t wl3_players_snapshot(wl3_player *out,size_t n){(void)n;memset(out,0,3*sizeof(*out));out[0].faction=0;out[1].faction=1;out[1].connection=(uintptr_t)peer1;out[2].faction=232;out[2].connection=peer_b;return b_present?3:2;}
int wl3_store_reference(Il2CppObject *o,void **p,void *v){(void)o;*p=v;return 1;}
void wl3_ui_set_waiting(int c,unsigned mask){shown[c]=mask;}unsigned wl3_ui_get_waiting(int c){return shown[c];}
void *wl3_ui_invoke(const MethodInfo *m,void *s,void **a){(void)m;(void)s;(void)a;return NULL;}
void *wl3_ui_call(void *s,const char *n,int c,void **a){(void)c;(void)a;return s==&transition_state && !strcmp(n,"get_AmTransitioning")?&transition_active:NULL;}
int wl3_ui_read(void *s,const char *n,void *out){if(s!=&transition_state || strcmp(n,"State"))return 0;*(int *)out=transition_state;return 1;}
void *wl3_ui_unbox(void *p){return p;}void *wl3_ui_singleton(const char *n,const char *c){(void)n;return !strcmp(c,"TransitionManager")?&transition_state:NULL;}
Il2CppClass *wl3_class(const char *n,const char *c){(void)n;(void)c;return NULL;}
const MethodInfo *wl3_method(Il2CppClass *c,const char *n,int a){(void)c;(void)n;(void)a;return NULL;}
void *wl3_method_pointer(const MethodInfo *m){(void)m;return NULL;}
static bool server(const MethodInfo *m){(void)m;return ishost;}
static void raw_barrier(void *s,void *c,int t,void *f,bool ok,const MethodInfo *m){
    (void)c;(void)t;(void)f;(void)m;WL3_FIELD(bool,s,0x40)=ok;
    if(!WL3_FIELD(int,s,0x14))WL3_FIELD(int,s,0x14)=3;
    if(++WL3_FIELD(int,s,0x10)>=3){WL3_FIELD(int,s,0x14)=0;WL3_FIELD(int,s,0x10)=0;}
}
static void raw_reset(void *s,const MethodInfo *m){(void)m;WL3_FIELD(int,s,0x14)=0;WL3_FIELD(int,s,0x10)=0;}
static void stage(void *s,void *e,const MethodInfo *m){(void)e;barrier_detour(s,NULL,10,NULL,true,m);}
static void ack(void *p){WL3_FIELD(void *,event_mem,0x10)=p;dispatch(stage,barrier_mem,event_mem,NULL,false);}
static void raw_tick(void *s,const MethodInfo *m){(void)s;(void)m;}
static void raw_travel(void *s,int scene,const MethodInfo *m){(void)s;(void)m;++travel_calls;travel_scene=scene;}
static void run_tick(int state,bool active){transition_state=state;transition_active=active;Sleep(110);tick_detour(NULL,NULL);}
int main(void){
    server_active=server;barrier_original=raw_barrier;reset_original=raw_reset;fail_original=raw_reset;
    CHECK(wl3_exit_pending(7,3,0)==4);CHECK(wl3_exit_pending(7,1,4)==2);
    ack(NULL);CHECK(shown[0]==6);ack(peer1);CHECK(shown[0]==4);ack(peer2);CHECK(shown[0]==0);
    CHECK(!source_scope && source_connection==NULL);
    puts("PASS exit wait actual scopes: host/A/B signals produce 6/4/0 and restore sender context");
    ack(NULL);ack(peer1);peer_b=(uintptr_t)replacement;publish();CHECK(shown[0]==0);reset_detour(barrier_mem,NULL);
    puts("PASS exit wait snapshot: reused connection/seat cannot inherit old participant; reset clears roots");
    peer_b=(uintptr_t)peer2;ack(NULL);b_present=false;publish();CHECK(shown[0]==2);fail_detour(barrier_mem,NULL);CHECK(shown[0]==0);
    puts("PASS exit wait retirement/failure: departed B excluded, A remains pending, terminal clears");
    b_present=true;ack((void *)123);CHECK(shown[0]==0);reset_detour(barrier_mem,NULL);
    WL3_FIELD(void *,event_mem,0x10)=peer2;local_message(event_mem);CHECK(WL3_FIELD(void *,event_mem,0x10)==NULL);
    puts("PASS exit wait provenance: unknown sender suppresses guessed mask; pooled local Create clears remote source");
    travel_prompt=true;publish();CHECK(shown[1]==1);travel_prompt=false;travel_transition=true;ack(NULL);CHECK(shown[1]==6);reset_detour(barrier_mem,NULL);CHECK(shown[1]==0);
    puts("PASS exit wait travel: host decision then exact transition participant mask");
    tick_original=raw_tick;client_active=server;travel_original=raw_travel;cancel_original=raw_tick;
    travel_prompt=true;travel_transition=travel_started=false;
    cancel_detour(NULL,NULL);CHECK(!travel_prompt && !travel_transition && shown[1]==0);
    travel_prompt=true;travel_detour(NULL,220,NULL);CHECK(travel_calls==1 && travel_scene==220 && !travel_prompt && travel_transition && !travel_started);
    cancel_detour(NULL,NULL);CHECK(travel_transition && !travel_prompt);
    run_tick(13,false);CHECK(travel_transition && !travel_started);
    run_tick(0,false);CHECK(travel_transition && !travel_started);
    run_tick(2,true);CHECK(travel_transition && travel_started);
    ack(NULL);ack(peer1);CHECK(shown[0]==4 && shown[1]==4);
    run_tick(13,false);CHECK(travel_transition && shown[1]==4);
    ack(peer2);run_tick(13,false);CHECK(!travel_transition && !travel_started && shown[1]==0);
    puts("PASS exit wait committed travel: prompt cancellation, post-confirm cleanup, queued startup, None stage, B wait, settled clear");
    return errors?1:0;
}
