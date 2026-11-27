/* t12 fix1: sender-aware presentation for native transition barriers.
 * Evidence: t12-exit_fix1_wait*.c, dlg_barrier.c. No gameplay quorum changes. */
#include <stdint.h>
#include <string.h>
unsigned wl3_exit_pending(unsigned expected,unsigned signaled,unsigned retired) {
    return expected & ~signaled & ~retired & 7u;
}
#ifndef WL3_EXIT_WAIT_LOGIC_ONLY
#include "../game/fields.h"
#include "../core/early.h"
#include "ui_api.h"
#include "debug_harness_api.h"
static wl3_feature exit_wait;
typedef void (*event_fn)(void *,void *,const MethodInfo *);
typedef void (*self_fn)(void *,const MethodInfo *);
typedef void (*barrier_fn)(void *,void *,int,void *,bool,const MethodInfo *);
typedef struct {uint32_t root,peer_root[3];unsigned expected,seen,retired;uintptr_t peer[3];unsigned serial;bool unknown;} wait_record;
static wait_record records[32];
static unsigned serial;
static bool travel_prompt,travel_transition,travel_started;
static __declspec(thread) int source_scope;
static __declspec(thread) void *source_connection;
static barrier_fn barrier_original;
static self_fn reset_original,fail_original,tick_original,cancel_original;
static event_fn prompt_original,close_original;
static void (*travel_original)(void *,int,const MethodInfo *);
static bool (*server_active)(const MethodInfo *),(*client_active)(const MethodInfo *);
static const MethodInfo *server_m,*client_m;
static int index_of(int f){return f==0?0:f==1?1:f==232?2:-1;}
static bool host(void){return server_active(server_m);}
static void release(wait_record *r){int i;if(r->root)wl3_gc_free(r->root);for(i=0;i<3;i++)if(r->peer_root[i])wl3_gc_free(r->peer_root[i]);memset(r,0,sizeof(*r));}
static void retire(wait_record *r) {
    int i;uintptr_t token;int id;
    for(i=1;i<3;i++)if(r->expected&(1u<<i))
        if(!wl3_connection_for_faction(i==2?232:1,&token,&id) || token!=r->peer[i])r->retired|=1u<<i;
}
static void publish(void) {
    unsigned pending=0;size_t i;
    for(i=0;i<WL3_COUNT(records);i++)if(records[i].root && !records[i].unknown) {
        retire(&records[i]);pending|=wl3_exit_pending(records[i].expected,records[i].seen,records[i].retired);
    }
    wl3_ui_set_waiting(WL3_UI_WAIT_TRANSITION,pending);
    wl3_ui_set_waiting(WL3_UI_WAIT_TRAVEL,travel_prompt?1u:travel_transition?pending:0u);
}
static wait_record *find(void *barrier,bool create) {
    size_t i;wait_record *free_slot=NULL;wl3_player roster[3];size_t n;
    for(i=0;i<WL3_COUNT(records);i++) {
        if(records[i].root && wl3_gc_target(records[i].root)==barrier)return &records[i];
        if(!records[i].root && !free_slot)free_slot=&records[i];
    }
    if(!create || !free_slot)return NULL;
    free_slot->root=wl3_gc_handle(barrier,0);if(!free_slot->root)return NULL;
    free_slot->serial=++serial;n=wl3_players_snapshot(roster,3);
    for(i=0;i<n;i++){int k=index_of(roster[i].faction);if(k>=0){free_slot->expected|=1u<<k;free_slot->peer[k]=roster[i].connection;
        if(k>0){free_slot->peer_root[k]=wl3_gc_handle((void *)roster[i].connection,0);if(!free_slot->peer_root[k])free_slot->unknown=true;}}}
    if(WL3_FIELD(int,barrier,0x14)>0 && WL3_FIELD(int,barrier,0x10)>0)free_slot->unknown=true;
    return free_slot;
}
static void barrier_detour(void *self,void *callback,int seconds,void *failure,bool ok,const MethodInfo *m) {
    wait_record *r;unsigned generation=0;int k;
    if(!wl3_feature_active(&exit_wait) || !source_scope || !host()) {barrier_original(self,callback,seconds,failure,ok,m);return;}
    r=find(self,false);
    if(r && WL3_FIELD(int,self,0x14)==0){release(r);r=NULL;}
    if(!r)r=find(self,true);
    if(r) {
        generation=r->serial;k=source_connection?index_of(wl3_faction_for_connection(source_connection)):0;
        if(k<0 || !(r->expected&(1u<<k)) || (k>0 && r->peer[k]!=(uintptr_t)source_connection))r->unknown=true;
        else r->seen|=1u<<k;
        if(!ok)release(r);
        publish();
        wl3_debug("exit_wait barrier=%p sender=%d expected=%u seen=%u retired=%u pending=%u",self,k,r->expected,r->seen,r->retired,wl3_exit_pending(r->expected,r->seen,r->retired));
    }
    barrier_original(self,callback,seconds,failure,ok,m);
    /* OnSignaledCallOnly inlines Signal/ForceReset. Check its terminal field as
     * well as the explicit reset hook; don't clear a reentrant new generation. */
    r=find(self,false);
    if(r && r->serial==generation && WL3_FIELD(int,self,0x14)==0)release(r);
    publish();
}
static void reset_detour(void *self,const MethodInfo *m) {
    if(wl3_feature_active(&exit_wait)){wait_record *r=find(self,false);if(r)release(r);if(host())publish();}
    reset_original(self,m);
}
static void fail_detour(void *self,const MethodInfo *m) {
    if(wl3_feature_active(&exit_wait)){wait_record *r=find(self,false);if(r)release(r);if(host())publish();}
    fail_original(self,m);
}
/* Local Create clears pooled remote provenance. The receive dispatcher supplies
 * NetworkConnection afresh before invoking a received event. */
static void *local_message(void *e){if(e && wl3_feature_active(&exit_wait))wl3_store_reference(e,(void **)((char *)e+0x10),NULL);return e;}
#define CREATE0(n) static void *(*n##_original)(const MethodInfo *); static void *n##_detour(const MethodInfo *m){return local_message(n##_original(m));}
#define CREATE1(n,t) static void *(*n##_original)(t,const MethodInfo *); static void *n##_detour(t a,const MethodInfo *m){return local_message(n##_original(a,m));}
CREATE0(ready_create) CREATE0(sync_create) CREATE0(flush_create) CREATE0(setup_create)
CREATE0(squad_create) CREATE0(notify_create) CREATE0(manage_create) CREATE0(movie_create)
CREATE1(down_create,uint64_t) CREATE1(up_create,int) CREATE1(scene_create,void *) CREATE1(followers_create,bool) CREATE1(player_create,void *)

/* One-shot local-test delay holds a managed MemberwiseClone, never a leased
 * pooled EventInfo. This delays an actual response without fabricating an ack. */
static int hold_faction=-1;static unsigned hold_ms;static ULONGLONG due;static event_fn hold_phase;
static uint32_t delayed_self,delayed_event;static event_fn delayed_fn;
static const MethodInfo *delayed_m,*clone_m;

static void dispatch(event_fn fn,void *self,void *msg,const MethodInfo *m,bool allow_delay) {
    int prior;void *conn,*prior_conn;
    if(!wl3_feature_active(&exit_wait)){fn(self,msg,m);return;}
    conn=msg?WL3_FIELD(void *,msg,0x10):NULL;
    if(allow_delay && hold_faction>=0 && !delayed_event && host() && (!hold_phase || hold_phase==fn) &&
       (conn?wl3_faction_for_connection(conn):0)==hold_faction) {
        void *copy=wl3_ui_invoke(clone_m,msg,NULL);
        if(copy) {
            delayed_self=wl3_gc_handle(self,0);delayed_event=wl3_gc_handle(copy,0);
            if(delayed_self && delayed_event){delayed_fn=fn;delayed_m=m;due=GetTickCount64()+hold_ms;hold_faction=-1;wl3_log("exit_wait held actual transition response for %u ms",hold_ms);return;}
            if(delayed_self)wl3_gc_free(delayed_self);if(delayed_event)wl3_gc_free(delayed_event);delayed_self=delayed_event=0;
        }
    }
    prior=source_scope;prior_conn=source_connection;source_scope=msg!=NULL;source_connection=conn;
    __try{fn(self,msg,m);}__finally{source_scope=prior;source_connection=prior_conn;}
}
#define RESPONSE(n) static event_fn n##_original; static void n##_detour(void *s,void *e,const MethodInfo *m){dispatch(n##_original,s,e,m,true);}
RESPONSE(down) RESPONSE(up) RESPONSE(sync) RESPONSE(scene) RESPONSE(flush) RESPONSE(setup)
RESPONSE(squad) RESPONSE(ready) RESPONSE(notify) RESPONSE(manage) RESPONSE(movie) RESPONSE(followers)
RESPONSE(player)
static void prompt_detour(void *s,void *e,const MethodInfo *m) {
    if(wl3_feature_active(&exit_wait) && host()){travel_prompt=true;travel_transition=travel_started=false;publish();}
    prompt_original(s,e,m);
}
static void travel_detour(void *s,int scene_id,const MethodInfo *m) {
    if(wl3_feature_active(&exit_wait) && host()){travel_prompt=false;travel_transition=true;travel_started=false;wl3_debug("exit_wait travel begin direct scene=%d",scene_id);publish();}
    travel_original(s,scene_id,m);
}
static void close_detour(void *s,void *e,const MethodInfo *m) {
    if(wl3_feature_active(&exit_wait) && host()){travel_prompt=false;publish();}close_original(s,e,m);
}
static void cancel_detour(void *s,const MethodInfo *m) {
    /* Native prompt cleanup also calls CancelTransition after DoTransitionMap
     * has committed the trip. It clears prompt fields, not the running load. */
    if(wl3_feature_active(&exit_wait) && host()) {
        travel_prompt=false;
        if(!travel_transition)travel_started=false;
        wl3_debug("exit_wait travel prompt cleanup committed=%d",travel_transition?1:0);publish();
    }
    cancel_original(s,m);
}
static void tick_detour(void *s,const MethodInfo *m) {
    size_t i;static ULONGLONG next;ULONGLONG now;void *manager,*v;bool transitioning=false;
    tick_original(s,m);if(!wl3_feature_active(&exit_wait))return;
    now=GetTickCount64();if(now<next)return;next=now+100;
    if(delayed_event && now>=due) {
        uint32_t a=delayed_self,b=delayed_event;event_fn fn=delayed_fn;const MethodInfo *method=delayed_m;
        void *self=wl3_gc_target(a),*msg=wl3_gc_target(b),*conn=msg?WL3_FIELD(void *,msg,0x10):NULL;
        delayed_self=delayed_event=0;
        if(host() && self && msg && (!conn || wl3_faction_for_connection(conn)>=0))dispatch(fn,self,msg,method,false);
        wl3_gc_free(a);wl3_gc_free(b);
    }
    if(!host()) {
        for(i=0;i<WL3_COUNT(records);i++)release(&records[i]);
        travel_prompt=travel_transition=travel_started=false;
        if(!client_active(client_m)){wl3_ui_set_waiting(WL3_UI_WAIT_TRANSITION,0);wl3_ui_set_waiting(WL3_UI_WAIT_TRAVEL,0);}
        return;
    }
    for(i=0;i<WL3_COUNT(records);i++)if(records[i].root) {
        void *b=wl3_gc_target(records[i].root);
        if(!b || WL3_FIELD(int,b,0x14)==0 || !WL3_FIELD(bool,b,0x40))release(&records[i]);
    }
    if(travel_transition) {
        int state=-1;
        manager=wl3_ui_singleton("","TransitionManager");v=wl3_ui_unbox(wl3_ui_call(manager,"get_AmTransitioning",0,NULL));
        if(v)transitioning=*(bool *)v;
        if(transitioning)travel_started=true;
        /* AmTransitioning is false for both None(0) and InGame(13). Do not
         * discard the producer during its queued startup or a None stage. */
        else if(travel_started && wl3_ui_read(manager,"State",&state) && state==13 && !wl3_ui_get_waiting(WL3_UI_WAIT_TRANSITION)) {
            travel_transition=travel_started=false;wl3_debug("exit_wait travel settled");
        }
    }
    publish();
}
bool wl3_exit_wait_hold(int faction,unsigned ms,int phase) {
    if(!wl3_feature_active(&exit_wait) || !wl3_local_test() || !wl3_settings()->debug_hooks || !host() || index_of(faction)<0 || !ms || ms>30000 || delayed_event)return false;
    if(phase<0 || phase>2)return false;
    hold_faction=faction;hold_ms=ms;hold_phase=phase==1?scene_original:phase==2?up_original:NULL;return true;
}
void wl3_exit_wait_dump(const wl3_harness_writer *w) {
    size_t i;int n=0;w->json("{\"transition\":%u,\"travel\":%u,\"travelTransition\":%s,\"travelStarted\":%s,\"barriers\":[",wl3_ui_get_waiting(0),wl3_ui_get_waiting(1),travel_transition?"true":"false",travel_started?"true":"false");
    for(i=0;i<WL3_COUNT(records);i++)if(records[i].root){if(n++)w->json(",");w->json("{\"expected\":%u,\"seen\":%u,\"retired\":%u,\"unknown\":%s}",records[i].expected,records[i].seen,records[i].retired,records[i].unknown?"true":"false");}w->json("]}");
}
static int post(void) {
    server_m=wl3_method(wl3_class("UnityEngine.Networking","NetworkServer"),"get_active",0);
    client_m=wl3_method(wl3_class("UnityEngine.Networking","NetworkClient"),"get_active",0);
    server_active=(bool (*)(const MethodInfo *))wl3_method_pointer(server_m);client_active=(bool (*)(const MethodInfo *))wl3_method_pointer(client_m);
    clone_m=wl3_method(wl3_class("System","Object"),"MemberwiseClone",0);
    return server_active && client_active && clone_m;
}
static const wl3_offset_check offsets[]={
 {"InXile.Events.Private","NetworkEventInfoBase","NetworkConnection",0x10},
 {"","MultiplayerMessageBarrier","signalCount",0x10},{"","MultiplayerMessageBarrier","requesting",0x14},{"","MultiplayerMessageBarrier","Ok",0x40}
};
static const char *const deps[]={"identity_assign","net_fixes","ui_waiting"};
/* Generated exact wait hook declarations follow. */
static const unsigned char barrier_bytes[]={0x40,0x53,0x48,0x83,0xec,0x30,0x49,0x8b,0xc1,0x48,0xc7,0x44,0x24,0x20,0x00,0x00,0x00,0x00};
static const unsigned char reset_bytes[]={0x48,0x89,0x5c,0x24,0x10,0x56,0x48,0x83,0xec,0x20,0x80,0x3d,0x41,0xe4,0xb9,0x02,0x00};
static const unsigned char fail_bytes[]={0x48,0x8b,0x49,0x20,0x48,0x85,0xc9,0x74,0x07,0x33,0xd2,0xe9,0xf0,0xf3,0x89,0xff};
static const unsigned char tick_bytes[]={0x48,0x89,0x5c,0x24,0x18,0x55,0x48,0x83,0xec,0x30,0x80,0x3d,0x92,0x7e,0x38,0x01,0x00};
static const unsigned char prompt_bytes[]={0x48,0x89,0x5c,0x24,0x08,0x48,0x89,0x74,0x24,0x10,0x57,0x48,0x83,0xec,0x20,0x80,0x3d,0xf7,0xae,0xe9,0x02,0x00};
static const unsigned char travel_bytes[]={0x48,0x89,0x5c,0x24,0x08,0x57,0x48,0x83,0xec,0x40,0x80,0x3d,0x04,0xcd,0xe9,0x02,0x00};
static const unsigned char close_bytes[]={0x48,0x89,0x5c,0x24,0x08,0x57,0x48,0x83,0xec,0x20,0x80,0x3d,0x75,0xcf,0xe9,0x02,0x00};
static const unsigned char cancel_bytes[]={0x33,0xc0,0x33,0xd2,0x48,0x89,0x41,0x38};
static const unsigned char down_bytes[]={0x40,0x55,0x56,0x57,0x48,0x83,0xec,0x30,0x80,0x3d,0x8b,0xca,0x1d,0x03,0x00,0x48,0x8b,0xf2};
static const unsigned char up_bytes[]={0x48,0x83,0xec,0x28,0x80,0x79,0x10,0x00,0x74,0x16,0x48,0x85,0xd2,0x74,0x16,0x8b,0x42,0x18};
static const unsigned char sync_bytes[]={0x40,0x53,0x48,0x83,0xec,0x30,0x80,0x3d,0x8b,0xd2,0x06,0x01,0x00,0x48,0x8b,0xd9};
static const unsigned char scene_bytes[]={0x40,0x53,0x48,0x83,0xec,0x30,0x80,0x3d,0x7e,0xcf,0x06,0x01,0x00,0x48,0x8b,0xd9};
static const unsigned char flush_bytes[]={0x40,0x53,0x48,0x83,0xec,0x30,0x80,0x3d,0x0c,0xc4,0x06,0x01,0x00,0x48,0x8b,0xd9};
static const unsigned char setup_bytes[]={0x40,0x53,0x48,0x83,0xec,0x30,0x80,0x3d,0x5a,0xc2,0x06,0x01,0x00,0x48,0x8b,0xd9};
static const unsigned char squad_bytes[]={0x40,0x53,0x48,0x83,0xec,0x30,0x80,0x3d,0x52,0x98,0x06,0x01,0x00,0x48,0x8b,0xd9};
static const unsigned char ready_bytes[]={0x40,0x53,0x48,0x83,0xec,0x30,0x80,0x3d,0xcd,0x8a,0x06,0x01,0x00,0x48,0x8b,0xd9};
static const unsigned char notify_bytes[]={0x40,0x53,0x48,0x83,0xec,0x30,0x80,0x3d,0x81,0xdc,0x06,0x01,0x00,0x48,0x8b,0xd9};
static const unsigned char manage_bytes[]={0x48,0x89,0x5c,0x24,0x08,0x48,0x89,0x6c,0x24,0x10,0x48,0x89,0x74,0x24,0x18,0x48,0x89,0x7c,0x24,0x20,0x41,0x56,0x48,0x83,0xec,0x30,0x80,0x3d,0x43,0x85,0x06,0x01,0x00};
static const unsigned char movie_bytes[]={0x40,0x53,0x48,0x83,0xec,0x30,0x80,0x3d,0xb2,0xe8,0x06,0x01,0x00,0x48,0x8b,0xd9};
static const unsigned char followers_bytes[]={0x48,0x89,0x5c,0x24,0x20,0x41,0x56,0x48,0x83,0xec,0x30,0x80,0x3d,0x7a,0x0b,0x07,0x01,0x00};
static const unsigned char ready_create_bytes[]={0x48,0x83,0xec,0x28,0x80,0x3d,0xce,0xbb,0x08,0x01,0x00,0x75,0x12,0x8b,0x0d,0xe9,0xf2,0x8a,0x00};
static const wl3_fixup ready_create_fix[]={{6,11,WL3_RIP32}};
static const unsigned char sync_create_bytes[]={0x48,0x83,0xec,0x28,0x80,0x3d,0xe1,0xba,0x08,0x01,0x00,0x75,0x12,0x8b,0x0d,0x6d,0xf2,0x8a,0x00};
static const wl3_fixup sync_create_fix[]={{6,11,WL3_RIP32}};
static const unsigned char flush_create_bytes[]={0x48,0x83,0xec,0x28,0x80,0x3d,0x49,0xb2,0x08,0x01,0x00,0x75,0x12,0x8b,0x0d,0x89,0xed,0x8a,0x00};
static const wl3_fixup flush_create_fix[]={{6,11,WL3_RIP32}};
static const unsigned char setup_create_bytes[]={0x48,0x83,0xec,0x28,0x80,0x3d,0xbb,0xb1,0x08,0x01,0x00,0x75,0x12,0x8b,0x0d,0x51,0xed,0x8a,0x00};
static const wl3_fixup setup_create_fix[]={{6,11,WL3_RIP32}};
static const unsigned char squad_create_bytes[]={0x48,0x83,0xec,0x28,0x80,0x3d,0x74,0xc9,0x08,0x01,0x00,0x75,0x12,0x8b,0x0d,0x8d,0xfc,0x8a,0x00};
static const wl3_fixup squad_create_fix[]={{6,11,WL3_RIP32}};
static const unsigned char notify_create_bytes[]={0x48,0x83,0xec,0x28,0x80,0x3d,0x73,0xb4,0x08,0x01,0x00,0x75,0x12,0x8b,0x0d,0xb9,0xee,0x8a,0x00};
static const wl3_fixup notify_create_fix[]={{6,11,WL3_RIP32}};
static const unsigned char manage_create_bytes[]={0x48,0x83,0xec,0x28,0x80,0x3d,0x60,0xb5,0x08,0x01,0x00,0x75,0x12,0x8b,0x0d,0x35,0xef,0x8a,0x00};
static const wl3_fixup manage_create_fix[]={{6,11,WL3_RIP32}};
static const unsigned char movie_create_bytes[]={0x48,0x83,0xec,0x28,0x80,0x3d,0xda,0x37,0x95,0x02,0x00,0x75,0x12,0x8b,0x0d,0x55,0x2d,0x19,0x02};
static const wl3_fixup movie_create_fix[]={{6,11,WL3_RIP32}};
static const unsigned char down_create_bytes[]={0x40,0x53,0x48,0x83,0xec,0x20,0x80,0x3d,0xf2,0xb9,0x08,0x01,0x00,0x48,0x8b,0xd9};
static const unsigned char up_create_bytes[]={0x40,0x53,0x48,0x83,0xec,0x20,0x80,0x3d,0xd5,0xb8,0x08,0x01,0x00,0x8b,0xd9,0x75,0x12};
static const unsigned char scene_create_bytes[]={0x48,0x89,0x5c,0x24,0x08,0x57,0x48,0x83,0xec,0x20,0x80,0x3d,0x80,0xb3,0x08,0x01,0x00};
static const unsigned char followers_create_bytes[]={0x40,0x53,0x48,0x83,0xec,0x20,0x80,0x3d,0xb8,0xb7,0x08,0x01,0x00,0x0f,0xb6,0xd9};
static const unsigned char player_bytes[]={0x48,0x89,0x5c,0x24,0x10,0x48,0x89,0x6c,0x24,0x18,0x56,0x48,0x83,0xec,0x20,0x80,0x3d,0xf2,0xf9,0x06,0x01,0x00};
static const unsigned char player_create_bytes[]={0x48,0x89,0x5c,0x24,0x08,0x57,0x48,0x83,0xec,0x20,0x80,0x3d,0x97,0xb6,0x08,0x01,0x00};
static const wl3_hook hooks[]={
{{"exit_wait barrier",0x1045F40,barrier_bytes,NULL,sizeof(barrier_bytes),NULL,0},6,(void *)barrier_detour,&barrier_original},
{{"exit_wait reset",0x1045DB0,reset_bytes,NULL,sizeof(reset_bytes),NULL,0},5,(void *)reset_detour,&reset_original},
{{"exit_wait fail",0x1045D90,fail_bytes,NULL,sizeof(fail_bytes),NULL,0},7,(void *)fail_detour,&fail_original},
{{"exit_wait tick",0x2872380,tick_bytes,NULL,sizeof(tick_bytes),NULL,0},5,(void *)tick_detour,&tick_original},
{{"exit_wait prompt",0xD47990,prompt_bytes,NULL,sizeof(prompt_bytes),NULL,0},5,(void *)prompt_detour,&prompt_original},
{{"exit_wait travel",0xD45B90,travel_bytes,NULL,sizeof(travel_bytes),NULL,0},5,(void *)travel_detour,&travel_original},
{{"exit_wait close",0xD45920,close_bytes,NULL,sizeof(close_bytes),NULL,0},5,(void *)close_detour,&close_original},
{{"exit_wait cancel",0xD45910,cancel_bytes,NULL,sizeof(cancel_bytes),NULL,0},8,(void *)cancel_detour,&cancel_original},
{{"exit_wait down",0x9AB560,down_bytes,NULL,sizeof(down_bytes),NULL,0},8,(void *)down_detour,&down_original},
{{"exit_wait up",0x2B935E0,up_bytes,NULL,sizeof(up_bytes),NULL,0},8,(void *)up_detour,&up_original},
{{"exit_wait sync",0x2B95300,sync_bytes,NULL,sizeof(sync_bytes),NULL,0},6,(void *)sync_detour,&sync_original},
{{"exit_wait scene",0x2B95610,scene_bytes,NULL,sizeof(scene_bytes),NULL,0},6,(void *)scene_detour,&scene_original},
{{"exit_wait flush",0x2B96190,flush_bytes,NULL,sizeof(flush_bytes),NULL,0},6,(void *)flush_detour,&flush_original},
{{"exit_wait setup",0x2B96340,setup_bytes,NULL,sizeof(setup_bytes),NULL,0},6,(void *)setup_detour,&setup_original},
{{"exit_wait squad",0x2B98D60,squad_bytes,NULL,sizeof(squad_bytes),NULL,0},6,(void *)squad_detour,&squad_original},
{{"exit_wait ready",0x2B99AF0,ready_bytes,NULL,sizeof(ready_bytes),NULL,0},6,(void *)ready_detour,&ready_original},
{{"exit_wait notify",0x2B94900,notify_bytes,NULL,sizeof(notify_bytes),NULL,0},6,(void *)notify_detour,&notify_original},
{{"exit_wait manage",0x2B9A070,manage_bytes,NULL,sizeof(manage_bytes),NULL,0},5,(void *)manage_detour,&manage_original},
{{"exit_wait movie",0x2B93CC0,movie_bytes,NULL,sizeof(movie_bytes),NULL,0},6,(void *)movie_detour,&movie_original},
{{"exit_wait followers",0x2B919D0,followers_bytes,NULL,sizeof(followers_bytes),NULL,0},5,(void *)followers_detour,&followers_original},
{{"exit_wait ready_create",0x2B76850,ready_create_bytes,NULL,sizeof(ready_create_bytes),ready_create_fix,WL3_COUNT(ready_create_fix)},11,(void *)ready_create_detour,&ready_create_original},
{{"exit_wait sync_create",0x2B76940,sync_create_bytes,NULL,sizeof(sync_create_bytes),sync_create_fix,WL3_COUNT(sync_create_fix)},11,(void *)sync_create_detour,&sync_create_original},
{{"exit_wait flush_create",0x2B771F0,flush_create_bytes,NULL,sizeof(flush_create_bytes),flush_create_fix,WL3_COUNT(flush_create_fix)},11,(void *)flush_create_detour,&flush_create_original},
{{"exit_wait setup_create",0x2B77280,setup_create_bytes,NULL,sizeof(setup_create_bytes),setup_create_fix,WL3_COUNT(setup_create_fix)},11,(void *)setup_create_detour,&setup_create_original},
{{"exit_wait squad_create",0x2B75A90,squad_create_bytes,NULL,sizeof(squad_create_bytes),squad_create_fix,WL3_COUNT(squad_create_fix)},11,(void *)squad_create_detour,&squad_create_original},
{{"exit_wait notify_create",0x2B76FC0,notify_create_bytes,NULL,sizeof(notify_create_bytes),notify_create_fix,WL3_COUNT(notify_create_fix)},11,(void *)notify_create_detour,&notify_create_original},
{{"exit_wait manage_create",0x2B76ED0,manage_create_bytes,NULL,sizeof(manage_create_bytes),manage_create_fix,WL3_COUNT(manage_create_fix)},11,(void *)manage_create_detour,&manage_create_original},
{{"exit_wait movie_create",0x1292320,movie_create_bytes,NULL,sizeof(movie_create_bytes),movie_create_fix,WL3_COUNT(movie_create_fix)},11,(void *)movie_create_detour,&movie_create_original},
{{"exit_wait down_create",0x2B76A30,down_create_bytes,NULL,sizeof(down_create_bytes),NULL,0},6,(void *)down_create_detour,&down_create_original},
{{"exit_wait up_create",0x2B76B50,up_create_bytes,NULL,sizeof(up_create_bytes),NULL,0},6,(void *)up_create_detour,&up_create_original},
{{"exit_wait scene_create",0x2B770B0,scene_create_bytes,NULL,sizeof(scene_create_bytes),NULL,0},5,(void *)scene_create_detour,&scene_create_original},
{{"exit_wait followers_create",0x2B76C70,followers_create_bytes,NULL,sizeof(followers_create_bytes),NULL,0},6,(void *)followers_create_detour,&followers_create_original},
{{"exit_wait player",0x2B92B60,player_bytes,NULL,sizeof(player_bytes),NULL,0},5,(void *)player_detour,&player_original},
{{"exit_wait player_create",0x2B76D90,player_create_bytes,NULL,sizeof(player_create_bytes),NULL,0},5,(void *)player_create_detour,&player_create_original}
};
static wl3_feature exit_wait={"exit_wait",WL3_REQUIRES_3P|WL3_MANDATORY,NULL,0,hooks,WL3_COUNT(hooks),offsets,WL3_COUNT(offsets),post,deps,WL3_COUNT(deps),0,0};
WL3_REGISTER(exit_wait);
#endif
