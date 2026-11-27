/* t12-exit. Evidence/semantics: docs/SESSION_FLOW.md and re/out/t12-exit_handler.c. */
#include <stdbool.h>
#include <string.h>

/* PlayerType is a bit, NOT a faction integer or an ordinal. */
int wl3_exit_bit(int faction) { return faction==0?1:faction==1?2:faction==232?4:0; }
bool wl3_exit_contains(int flags,int faction) {
    return flags>=0 && !(flags&~7) && (flags&wl3_exit_bit(faction))!=0;
}
int wl3_exit_index(int bit) {return bit==1?0:bit==2?1:bit==4?2:-1;}
/* Actual managed LeaveRequestInfo scalar update, shared with the unit fixture.
 * Changing request identity invalidates its previous transfer association. */
bool wl3_exit_update(int bit,int req,int type,int where,int *old_req,int *old_type,
                     int *old_where,int *transaction) {
    if(wl3_exit_index(bit)<0 || type<1 || type>3 || where<0 || where>1)return false;
    if(*old_req!=req || *old_type!=type)*transaction=-1;
    *old_req=req;*old_type=type;*old_where=where;return true;
}

#ifndef WL3_EXIT_LOGIC_ONLY
#include "../game/fields.h"
#include "../game/players.h"
static wl3_feature exit_session;
typedef void (*object_fn)(void *,const MethodInfo *);
typedef void (*event_fn)(void *,void *,const MethodInfo *);
typedef void (*record_fn)(void *,int,int,int,int,const MethodInfo *);
typedef void *(*create_fn)(int,int,const MethodInfo *);
typedef void *(*exit_create_fn)(int,int,bool,const MethodInfo *);
typedef bool (*flags_fn)(int,const MethodInfo *);
typedef void (*finish_fn)(void *,bool,const MethodInfo *);
typedef int (*int_fn)(void *,const MethodInfo *);
typedef bool (*server_fn)(const MethodInfo *);
typedef void (*publish_fn)(void *,void *,const MethodInfo *);
typedef bool (*lookup_fn)(void *,int,void **,const MethodInfo *);
typedef bool (*remove_fn)(void *,int,const MethodInfo *);
static create_fn request_create_original,save_create_original;
static exit_create_fn global_create_original;
static flags_fn flags_original;
static event_fn request_original,save_original,started_original,exit_original,disconnect_original;
static event_fn combat_exit_original;
static Il2CppClass *exit_event_class;
static record_fn record_original;
static object_fn evaluate_original;
static object_fn presence_original;
static object_fn conversation_end_original,handler_reset_original,conversation_end_local;
static const MethodInfo *conversation_end_local_m;
static bool individual_guest_exit;
extern void wl3_conversation_departing(void);
static finish_fn finish_original;
static int_fn initiators;
static server_fn is_server,server_active;
static const MethodInfo *server_m,*active_m,*initiators_m;
static publish_fn exit_publish;
static const MethodInfo *publish_m;
static lookup_fn request_lookup;
static const MethodInfo *lookup_m;
static remove_fn request_remove;
static const MethodInfo *remove_m;
/* Projection is confined to synchronous legacy popup rendering, including its
 * inlined role checks. All messages and dictionary keys retain canonical bits. */
static __declspec(thread) unsigned presentation_depth;
/* t08 registers its roster reconciliation routine after ownership startup. It
 * owns intended-owner persistence and RPC reassignment; this module never flips
 * factions. Callback runs periodically on the host game thread after retirement. */
static int (*reconcile_ownership)(void);
void wl3_exit_set_ownership_reconciler(int (*callback)(void)) {
    reconcile_ownership=callback;
}
static void presence_detour(void *self,const MethodInfo *m) {
    static ULONGLONG next_check;
    static int logged_mask=-1;
    ULONGLONG now;wl3_player roster[3];size_t i,n;int mask=0;
    presence_original(self,m);
    if(!wl3_feature_active(&exit_session) || !server_active(active_m))return;
    now=GetTickCount64();if(now<next_check)return;next_check=now+250;
    n=wl3_players_snapshot(roster,WL3_COUNT(roster));
    for(i=0;i<n;i++)mask|=wl3_exit_bit(roster[i].faction);
    /* Poll beyond roster edges: gameplay spawn can lag identity assignment.
     * t08's routine must be idempotent and ignore non-gameplay/empty squads. */
    if(reconcile_ownership)(void)reconcile_ownership();
    else if(mask!=logged_mask) {
        wl3_log("exit_session TODO t08 ownership reconciler absent; present mask=%d",mask);
        logged_mask=mask;
    }
}

static bool flags_detour(int flags,const MethodInfo *m) {
    if(!wl3_feature_active(&exit_session) || presentation_depth)return flags_original(flags,m);
    return wl3_exit_contains(flags,wl3_local_faction());
}
/* R-009: one authorization boundary for every subscriber (including combat).
 * Native transfers carry the versioned words unchanged; only the central
 * dispatcher unwraps them. See docs/SESSION_FLOW.md, exit-flags:2. */
#define EXIT_TAG 0x40000000u
#define EXIT_SERIAL_MAX 0x07ffffffu
static uint32_t exit_serial,received_serial,upstream_root;
typedef struct {uint32_t generation;int req,who;} exit_request_context;
static exit_request_context current_request,host_save,received_save;
static int pending_local_req,pending_local_who;
static Il2CppClass *started_class,*rejected_class,*exit_manager_class;
static const MethodInfo *client_connection_m,*client_connected_m,*release_m[3];
static object_fn release_event[3];
static create_fn started_create_original,rejected_create_original;
static int (*exit_string_length)(Il2CppString *);
static bool unaddressed(void *remote) {return !remote || (exit_string_length && exit_string_length((Il2CppString *)remote)==0);}
typedef void (*dispatch_fn)(void *,void *,void *,const MethodInfo *);
static dispatch_fn dispatch_original;
static event_fn broadcast_original,relay_read_original;
static int event_kind(void *msg) {
    Il2CppClass *c=msg?*(Il2CppClass **)msg:NULL;
    return !c?0:c==exit_event_class?1:c==started_class?2:c==rejected_class?3:0;
}
static void *clear_provenance(void *msg) {
    if(msg && !wl3_store_reference((Il2CppObject *)msg,(void **)((char *)msg+0x10),NULL)) {
        WL3_FIELD(int,msg,0x18)=0;wl3_fail_closed("exit pooled provenance write failed");return NULL;
    }
    return msg;
}
static void *started_create_detour(int who,int req,const MethodInfo *m) {
    void *msg=started_create_original(who,req,m);
    return wl3_feature_active(&exit_session)?clear_provenance(msg):msg;
}
static void *rejected_create_detour(int who,int req,const MethodInfo *m) {
    void *msg=rejected_create_original(who,req,m);
    return wl3_feature_active(&exit_session)?clear_provenance(msg):msg;
}
static void *exit_upstream(void) {
    typedef void *(*get_fn)(void *,const MethodInfo *);
    typedef bool (*connected_fn)(void *,const MethodInfo *);
    void *manager=NULL,*client;
    /* Include the host's local-client loopback, but never a server-side peer. */
    if(!wl3_static_get(exit_manager_class,"singleton",&manager) || !manager)return NULL;
    client=WL3_FIELD(void *,manager,0xe8);
    if(!client || !((connected_fn)wl3_method_pointer(client_connected_m))(client,client_connected_m))return NULL;
    return ((get_fn)wl3_method_pointer(client_connection_m))(client,client_connection_m);
}
static bool unpack_word(int word,uint32_t *serial,int *bits) {
    uint32_t w=(uint32_t)word;
    if((w&0xc0000000u)!=EXIT_TAG)return false;
    *serial=(w&~EXIT_TAG)>>3;*bits=(int)(w&7);
    return *serial>0 && *serial<=EXIT_SERIAL_MAX && *bits!=0;
}
static int pack_word(uint32_t serial,int bits) {return (int)(EXIT_TAG|(serial<<3)|(unsigned)bits);}
static bool begin_request(void *msg,int bit) {
    int req=WL3_FIELD(int,msg,0x1c);
    if(req<=0 || (uint32_t)req>EXIT_SERIAL_MAX)return false;
    if(exit_serial==EXIT_SERIAL_MAX) {wl3_fail_closed("exit generation exhausted; restart required");return false;}
    current_request.generation=++exit_serial;current_request.req=req;current_request.who=bit;return true;
}
static void discard_event(void *msg,int kind) {
    clear_provenance(msg);
    /* Same post-publish/recycle operation as the original dispatcher, without
     * invoking its networkAwareHandlers multicast delegate. */
    release_event[kind-1](msg,release_m[kind-1]);
}
/* Scoped CALL replacement, not a UNET receive detour. Deserialize exactly once
 * in EventManager.OnServerReceiveFromClientAndReBroadcast. All three protected
 * classes are forbidden here, regardless of claims, before filters/forwarding. */
static void relay_read_detour(void *netmsg,void *transport,const MethodInfo *m) {
    void *msg;int kind;
    relay_read_original(netmsg,transport,m);
    if(!wl3_feature_active(&exit_session) || !transport || !WL3_FIELD(bool,transport,0x28))return;
    msg=WL3_FIELD(void *,transport,0x20);kind=event_kind(msg);if(!kind)return;
    WL3_FIELD(bool,transport,0x28)=false;
    wl3_store_reference((Il2CppObject *)transport,(void **)((char *)transport+0x20),NULL);
    wl3_log("exit auth rejected guest global relay kind=%d",kind);discard_event(msg,kind);
}
/* Only locally created host notifications in an authenticated request (or its
 * pending asynchronous save) can become canonical forwarding. */
static void broadcast_detour(void *self,void *transport,const MethodInfo *m) {
    void *msg=transport?WL3_FIELD(void *,transport,0x20):NULL;
    int kind=event_kind(msg),who,targets=0,req;exit_request_context ctx;
    if(!wl3_feature_active(&exit_session) || !kind){broadcast_original(self,transport,m);return;}
    who=WL3_FIELD(int,msg,0x18);ctx=current_request;
    if(!server_active(active_m) || WL3_FIELD(void *,msg,0x10) || !unaddressed(WL3_FIELD(void *,transport,0x18)) || who<0 || (who&~7))goto reject;
    if(kind==1) {
        targets=WL3_FIELD(int,msg,0x1c);
        if(targets==7 && host_save.generation)ctx=host_save;
        if(!ctx.generation || !ctx.req || (targets!=7 && targets!=2 && targets!=4))goto reject;
        if(targets==7) {
            if(!host_save.generation && (ctx.who!=1 || who!=1 || WL3_FIELD(bool,msg,0x20)))goto reject;
            who|=ctx.who;
        } else if(who!=targets || ctx.who!=targets || WL3_FIELD(bool,msg,0x20))goto reject;
    } else {
        req=WL3_FIELD(int,msg,0x1c);
        if(!ctx.generation || req!=ctx.req || who!=ctx.who || wl3_exit_index(who)<0)goto reject;
        if(kind==2) {
            if(host_save.generation)goto reject;
            host_save=ctx;
        }
    }
    WL3_FIELD(int,msg,0x18)=pack_word(ctx.generation,who);
    if(kind==1)WL3_FIELD(int,msg,0x1c)=pack_word((uint32_t)ctx.req,targets);
    /* Commit the terminal state before SendToAll can synchronously reenter. */
    if(kind==1 && targets==7)memset(&host_save,0,sizeof(host_save));
    wl3_log("exit auth forward kind=%d generation=%u req=%d who=%d targets=%d",kind,ctx.generation,ctx.req,who,targets);
    broadcast_original(self,transport,m);return;
reject:
    wl3_log("exit auth rejected unbound host publication kind=%d",kind);
}
static bool accept_notification(void *msg,int kind) {
    void *conn=WL3_FIELD(void *,msg,0x10),*up=exit_upstream();
    uint32_t gen,rid;int who,targets=0,req;bool completion=false;
    if(!conn || !up || conn!=up)return false;
    if(!unpack_word(WL3_FIELD(int,msg,0x18),&gen,&who))return false;
    if(kind==1) {
        if(!unpack_word(WL3_FIELD(int,msg,0x1c),&rid,&targets))return false;
        req=(int)rid;
        if(targets!=7 && targets!=2 && targets!=4)return false;
        if(targets!=7 && (who!=targets || WL3_FIELD(bool,msg,0x20)))return false;
    } else {
        req=WL3_FIELD(int,msg,0x1c);
        if(wl3_exit_index(who)<0 || req<=0 || (uint32_t)req>EXIT_SERIAL_MAX)return false;
    }
    if(!upstream_root || wl3_gc_target(upstream_root)!=(Il2CppObject *)up) {
        uint32_t root=wl3_gc_handle((Il2CppObject *)up,0);
        if(!root){wl3_fail_closed("exit upstream root failed");return false;}
        if(upstream_root)wl3_gc_free(upstream_root);upstream_root=root;
        received_serial=0;memset(&received_save,0,sizeof(received_save));
    }
    if(kind==1 && targets==7 && received_save.generation) {
        if(gen!=received_save.generation || req!=received_save.req || !(who&received_save.who))return false;
        completion=true;
    } else {
        if(gen<=received_serial)return false;
        if(kind==1 && targets==7 && (who!=1 || WL3_FIELD(bool,msg,0x20)))return false;
        if(kind==2 && received_save.generation)return false;
        /* The initiating player must still have this exact request pending. */
        if((who&wl3_exit_bit(wl3_local_faction())) &&
           (req!=pending_local_req || pending_local_who!=who))return false;
    }
    if(gen>received_serial)received_serial=gen;
    if(kind==2){received_save.generation=gen;received_save.req=req;received_save.who=who;}
    if(completion)memset(&received_save,0,sizeof(received_save));
    WL3_FIELD(int,msg,0x18)=who;if(kind==1)WL3_FIELD(int,msg,0x1c)=targets;
    return true;
}
static void dispatch_detour(void *self,void *msg,void *remote,const MethodInfo *m) {
    int kind=event_kind(msg);
    if(!wl3_feature_active(&exit_session) || !kind){dispatch_original(self,msg,remote,m);return;}
    if(!unaddressed(remote) || !accept_notification(msg,kind)) {
        wl3_log("exit auth rejected global dispatch kind=%d",kind);discard_event(msg,kind);return;
    }
    /* Never retain a pooled sender through release, nor restore fields after
     * the multicast: a subscriber can recycle/reuse the object synchronously. */
    if(!clear_provenance(msg)){release_event[kind-1](msg,release_m[kind-1]);return;}
    wl3_log("exit auth accepted kind=%d generation=%u who=%d",kind,received_serial,WL3_FIELD(int,msg,0x18));
    dispatch_original(self,msg,remote,m);
}

static void *local_request(void *msg) {
    if(msg && wl3_feature_active(&exit_session)) {
        WL3_FIELD(int,msg,0x18)=wl3_exit_bit(wl3_local_faction());
        pending_local_req=WL3_FIELD(int,msg,0x1c);pending_local_who=WL3_FIELD(int,msg,0x18);
        if(!wl3_store_reference((Il2CppObject *)msg,(void **)((char *)msg+0x10),NULL))
            WL3_FIELD(int,msg,0x18)=0; /* pooled provenance must never authenticate a stale peer */
    }
    return msg;
}
static void *request_create_detour(int req,int where,const MethodInfo *m) {
    return local_request(request_create_original(req,where,m));
}
static void *save_create_detour(int req,int where,const MethodInfo *m) {
    return local_request(save_create_original(req,where,m));
}
static void *global_create_detour(int who,int flags,bool saved,const MethodInfo *m) {
    /* All vanilla literal-3 producers mean the whole session. Targeted sends
     * below call the trampoline directly, so host+A (3) stays representable. */
    if(wl3_feature_active(&exit_session) && flags==3)flags=7;
    {void *msg=global_create_original(who,flags,saved,m);
     return wl3_feature_active(&exit_session)?clear_provenance(msg):msg;}
}
static int authenticated_request(void *msg) {
    void *conn;int faction,bit,where;
    if(!msg || !is_server(server_m))return 0;
    conn=WL3_FIELD(void *,msg,0x10);
    faction=conn?wl3_faction_for_connection(conn):wl3_local_faction();
    bit=wl3_exit_bit(faction);where=WL3_FIELD(int,msg,0x20);
    if(!bit || (!conn && faction!=0) || where<0 || where>1) {
        wl3_log("exit_session rejected unbound/invalid exit request");return 0;
    }
    /* NetworkEventInfoBase.NetworkConnection comes from the transport, not wire. */
    WL3_FIELD(int,msg,0x18)=bit;
    return bit;
}
static void publish_exit(int who,int targets,bool saved) {
    void *msg=clear_provenance(global_create_original(who,targets,saved,NULL));
    if(!msg){wl3_log("exit_session cannot allocate exit notification");return;}
    wl3_log("exit_session publish initiators=%d targets=%d saved=%d",who,targets,saved);
    exit_publish(msg,NULL,publish_m);
}
static void record_detour(void *self,int bit,int req,int type,int where,const MethodInfo *m) {
    void *dict,*entry=NULL;
    if(!wl3_feature_active(&exit_session)){record_original(self,bit,req,type,where,m);return;}
    if(wl3_exit_index(bit)<0 || type<1 || type>3 || where<0 || where>1) {
        wl3_log("exit_session invalid leave record bit=%d type=%d target=%d",bit,type,where);return;
    }
    dict=WL3_FIELD(void *,self,0x20);
    if(dict && request_lookup(dict,bit,&entry,lookup_m) && entry)
        (void)wl3_exit_update(bit,req,type,where,&WL3_FIELD(int,entry,0x18),
            &WL3_FIELD(int,entry,0x14),&WL3_FIELD(int,entry,0x1c),&WL3_FIELD(int,entry,0x20));
    /* New records get transaction=-1 from vanilla. Exact retransmissions keep
     * their association; replacement/cancel/disconnect invalidates it above. */
    record_original(self,bit,req,type,where,m);
    wl3_log("exit_session record bit=%d req=%d type=%d target=%d",bit,req,type,where);
}
static void save_detour(void *self,void *msg,const MethodInfo *m) {
    if(!wl3_feature_active(&exit_session)){save_original(self,msg,m);return;}
    {exit_request_context previous=current_request;int bit=authenticated_request(msg);
     if(!bit || !begin_request(msg,bit))return;
     __try {save_original(self,msg,m);}
     __finally {current_request=previous;}}
}
static void request_detour(void *self,void *msg,const MethodInfo *m) {
    int bit;exit_request_context previous=current_request;
    if(!wl3_feature_active(&exit_session)){request_original(self,msg,m);return;}
    bit=authenticated_request(msg);if(!bit || !begin_request(msg,bit))return;
    __try {
    if(bit==1) {
        /* Host no-save preserves vanilla autosave-if-possible. While a save is
         * already pending, completion (not either guest's request) ends it. */
        if(WL3_FIELD(int,self,0x28)==1) {
            record_detour(self,bit,WL3_FIELD(int,msg,0x1c),2,WL3_FIELD(int,msg,0x20),NULL);
        } else request_original(self,msg,m);
    } else {
        record_detour(self,bit,WL3_FIELD(int,msg,0x1c),2,WL3_FIELD(int,msg,0x20),NULL);
        publish_exit(bit,bit,false);
        /* Individual leave is complete; do not let a later returning player
         * inherit a historical initiator record from this completed request. */
        if(WL3_FIELD(void *,self,0x20))request_remove(WL3_FIELD(void *,self,0x20),bit,remove_m);
    }
    } __finally {current_request=previous;}
}
static void started_detour(void *self,void *msg,const MethodInfo *m) {
    int canonical,local;
    if(!wl3_feature_active(&exit_session)){started_original(self,msg,m);return;}
    if(!msg)return;
    canonical=WL3_FIELD(int,msg,0x18);local=wl3_local_faction();
    /* A save-and-exit is session-wide; every noninitiator sees vanilla notice. */
    WL3_FIELD(int,msg,0x18)=wl3_exit_contains(canonical,local)?(local==0?1:2):0;
    ++presentation_depth;
    __try {started_original(self,msg,m);}
    __finally {--presentation_depth;WL3_FIELD(int,msg,0x18)=canonical;}
}
static void exit_detour(void *self,void *msg,const MethodInfo *m) {
    int who,targets,local,legacy;
    if(!wl3_feature_active(&exit_session)){exit_original(self,msg,m);return;}
    if(!msg)return;
    targets=WL3_FIELD(int,msg,0x1c);local=wl3_local_faction();
    if(!wl3_exit_contains(targets,local))return;
    individual_guest_exit=local!=0 && !(targets&1);
    if(individual_guest_exit)wl3_conversation_departing();
    who=WL3_FIELD(int,msg,0x18);legacy=local==0?1:2;
    WL3_FIELD(int,msg,0x18)=wl3_exit_contains(who,local)?legacy:0;
    WL3_FIELD(int,msg,0x1c)=legacy;
    ++presentation_depth;
    __try {exit_original(self,msg,m);}
    __finally {--presentation_depth;WL3_FIELD(int,msg,0x18)=who;WL3_FIELD(int,msg,0x1c)=targets;}
}
static void conversation_end_detour(void *self,const MethodInfo *m) {
    if(wl3_feature_active(&exit_session) && individual_guest_exit && !server_active(active_m)) {
        wl3_log("exit_session departing guest ends conversation locally, preserving surviving seats");
        conversation_end_local(self,conversation_end_local_m);return;
    }
    conversation_end_original(self,m);
}
/* t19-lobby-rehost: read-only snapshot for the local-test rehost probe. Main thread. */
void wl3_exit_session_debug(unsigned *exit_serial_out,unsigned *received_serial_out,int *upstream_out,
                            unsigned *host_save_out,unsigned *received_save_out,int *pending_req_out) {
    if(exit_serial_out)*exit_serial_out=exit_serial;
    if(received_serial_out)*received_serial_out=received_serial;
    if(upstream_out)*upstream_out=upstream_root!=0;
    if(host_save_out)*host_save_out=host_save.generation;
    if(received_save_out)*received_save_out=received_save.generation;
    if(pending_req_out)*pending_req_out=pending_local_req;
}
static void handler_reset_detour(void *self,const MethodInfo *m) {
    if(wl3_feature_active(&exit_session)) {
        individual_guest_exit=false;pending_local_req=pending_local_who=0;
        memset(&host_save,0,sizeof(host_save));memset(&received_save,0,sizeof(received_save));
        /* Keep high-water marks for the same live upstream across Reset. */
    }
    handler_reset_original(self,m);
}
/* Compiler-folded with CombatZone.OnStartedSaveExitGame. Only ExitGame has
 * PlayerFlags; discriminate the actual managed class, never the ReqId slot of
 * StartedSaveExitGame. A targeted guest leave must not clear the host's zone. */
static void combat_exit_detour(void *self,void *msg,const MethodInfo *m) {
    if(wl3_feature_active(&exit_session) && msg && *(Il2CppClass **)msg==exit_event_class &&
       !wl3_exit_contains(WL3_FIELD(int,msg,0x1c),wl3_local_faction()))return;
    combat_exit_original(self,msg,m);
}
static void finish_detour(void *self,bool success,const MethodInfo *m) {
    void *state;
    if(!wl3_feature_active(&exit_session)){finish_original(self,success,m);return;}
    state=WL3_FIELD(void *,self,0x10);
    if(state){WL3_FIELD(bool,state,0x10)=true;WL3_FIELD(bool,state,0x11)=success;}
    /* OnSaveCompleted waits for SaveLoadManager's all-saves event (t04 quorum).
     * A failed save has no successful transfer to await. */
    if(!success && WL3_FIELD(int,self,0x28)==1) {
        WL3_FIELD(int,self,0x28)=2;
        publish_exit(initiators(self,initiators_m),7,false);
    }
}
static void evaluate_detour(void *self,const MethodInfo *m) {
    if(!wl3_feature_active(&exit_session))evaluate_original(self,m);
    /* Never complete a session from a single Guest record. AllSavesCompleted
     * or the explicit failed-save path above is the completion authority. */
}
static void disconnect_detour(void *self,void *msg,const MethodInfo *m) {
    if(!wl3_feature_active(&exit_session)){disconnect_original(self,msg,m);return;}
    /* This CLIENT-disconnected notification may run after role teardown. Vanilla
     * fabricates a host SaveExit when NetworkUtils now reports server. It is not
     * a host-side remote-departure notification: use the periodic roster seam
     * above for D8. Per-connection lobby/identity cleanup remains intact. */
    wl3_log("exit_session disconnect does not request whole-session exit; roster=%d",wl3_player_faction_count());
    if(server_active(active_m)) {
        if(!reconcile_ownership)wl3_log("exit_session TODO t08 ownership reconciler not registered");
        else if(!reconcile_ownership())wl3_log("exit_session ownership reconciliation pending/failed");
    }
}
static const wl3_offset_check offsets[]={
    {"UnityEngine.Networking","NetworkManager","client",0xe8},
    {"InXile.Events.Private","NetworkEventInfoTransport","NetworkEventInfo",0x20},
    {"InXile.Events.Private","NetworkEventInfoTransport","RemoteObject",0x18},
    {"InXile.Events.Private","NetworkEventInfoTransport","DeserializeSuccess",0x28},
    {"","GlobalEventInfo_StartedSaveExitGame","ReqId",0x1c},
    {"","GlobalEventInfo_RejectedSaveExitGame","Initiator",0x18},
    {"","GlobalEventInfo_RejectedSaveExitGame","ReqId",0x1c},
    {"","ExitGameHandler","hostSaveState",0x10},
    {"","ExitGameHandler","leaveRequests",0x20},
    {"","ExitGameHandler","state",0x28},
    {"","ExitGameHandler.HostSaveState","IsHostSaveFinished",0x10},
    {"","ExitGameHandler.HostSaveState","HostSaveResult",0x11},
    {"","ExitGameHandler.LeaveRequestInfo","ReqType",0x14},
    {"","ExitGameHandler.LeaveRequestInfo","ReqId",0x18},
    {"","ExitGameHandler.LeaveRequestInfo","WhereToGo",0x1c},
    {"","ExitGameHandler.LeaveRequestInfo","SaveTransactionId",0x20},
    {"InXile.Events.Private","NetworkEventInfoBase","NetworkConnection",0x10},
    {"","ServerEventInfo_RequestExitGame","Initiator",0x18},
    {"","ServerEventInfo_RequestExitGame","ReqId",0x1c},
    {"","ServerEventInfo_RequestExitGame","WhereToGo",0x20},
    {"","ServerEventInfo_RequestSaveExitGame","Initiator",0x18},
    {"","ServerEventInfo_RequestSaveExitGame","ReqId",0x1c},
    {"","ServerEventInfo_RequestSaveExitGame","WhereToGo",0x20},
    {"","GlobalEventInfo_StartedSaveExitGame","Initiator",0x18},
    {"","GlobalEventInfo_ExitGame","Initiators",0x18},
    {"","GlobalEventInfo_ExitGame","PlayerFlags",0x1c},
    {"","GlobalEventInfo_ExitGame","IsGameSaved",0x20}
};
static int post(void) {
    typedef Il2CppClass *(*parent_fn)(Il2CppClass *);
    typedef FieldInfo *(*field_fn)(Il2CppClass *,const char *);
    typedef const void *(*type_fn)(FieldInfo *);
    typedef Il2CppClass *(*class_fn)(const void *);
    parent_fn parent=(parent_fn)wl3_il2cpp_export("il2cpp_class_get_parent");
    field_fn field=(field_fn)wl3_il2cpp_export("il2cpp_class_get_field_from_name");
    type_fn type=(type_fn)wl3_il2cpp_export("il2cpp_field_get_type");
    class_fn klass=(class_fn)wl3_il2cpp_export("il2cpp_class_from_type");
    Il2CppClass *c=wl3_class("","GlobalEventInfo_ExitGame");
    Il2CppClass *handler_class=wl3_class("","ExitGameHandler"),*dictionary;
    FieldInfo *requests;
    exit_event_class=c;
    exit_string_length=(int (*)(Il2CppString *))wl3_il2cpp_export("il2cpp_string_length");
    started_class=wl3_class("","GlobalEventInfo_StartedSaveExitGame");
    rejected_class=wl3_class("","GlobalEventInfo_RejectedSaveExitGame");
    exit_manager_class=wl3_class("UnityEngine.Networking","NetworkManager");
    client_connection_m=wl3_method(wl3_class("UnityEngine.Networking","NetworkClient"),"get_connection",0);
    client_connected_m=wl3_method(wl3_class("UnityEngine.Networking","NetworkClient"),"get_isConnected",0);
    relay_read_original=(event_fn)wl3_rva(0x13452c0);
    if(!parent || !field || !type || !klass || !handler_class || !exit_event_class)return 0;
    {int i;Il2CppClass *classes[3]={exit_event_class,started_class,rejected_class};
     if(!exit_string_length || !exit_manager_class || !client_connection_m || !client_connected_m)return 0;
     for(i=0;i<3;i++) {
         Il2CppClass *k=classes[i];if(!k)return 0;
         for(release_m[i]=NULL;k && !release_m[i];k=parent(k))release_m[i]=wl3_method_quiet(k,"HandleNetworkPostPublish",0);
         release_event[i]=(object_fn)wl3_method_pointer(release_m[i]);if(!release_event[i]) {wl3_log("exit_session final lookup failed: HandleNetworkPostPublish/0");return 0;}
     }}
    requests=field(handler_class,"leaveRequests");if(!requests)return 0;
    dictionary=klass(type(requests));if(!dictionary)return 0;
    lookup_m=wl3_method(dictionary,"TryGetValue",2);
    request_lookup=lookup_m?(lookup_fn)wl3_method_pointer(lookup_m):NULL;
    remove_m=wl3_method(dictionary,"Remove",1);
    request_remove=remove_m?(remove_fn)wl3_method_pointer(remove_m):NULL;
    /* Resolve the inherited inflated generic once, before feature activation. */
    for(publish_m=NULL;c && !publish_m;c=parent(c))publish_m=wl3_method_quiet(c,"PublishAndRelease",1);
    if(!publish_m)wl3_log("exit_session final lookup failed: PublishAndRelease/1");
    exit_publish=publish_m?(publish_fn)wl3_method_pointer(publish_m):NULL;
    server_m=wl3_method(wl3_class("","NetworkUtils"),"get_IsServer",0);
    conversation_end_local_m=wl3_method(wl3_class("","NetworkFlowChartPlayer"),"EndConversationLocal",0);
    conversation_end_local=(object_fn)wl3_method_pointer(conversation_end_local_m);
    active_m=wl3_method(wl3_class("UnityEngine.Networking","NetworkServer"),"get_active",0);
    initiators_m=wl3_method(wl3_class("","ExitGameHandler"),"GetExitRequestInitiators",0);
    is_server=(server_fn)wl3_method_pointer(server_m);
    server_active=(server_fn)wl3_method_pointer(active_m);
    initiators=(int_fn)wl3_method_pointer(initiators_m);
    return is_server && server_active && initiators && exit_publish && request_lookup && request_remove && conversation_end_local;
}
static const char *const deps[]={"identity_assign","net_fixes","lobby_capacity","conversations"};
/* Generated exact hook declarations follow. */
static const unsigned char flags_bytes[]={0x40,0x53,0x48,0x83,0xec,0x20,0x8b,0xd9,0xf6,0xc1,0x02,0x74,0x13,0x33,0xc9,0xe8,0x2c,0x70,0x94,0xff};
static const unsigned char request_create_bytes[]={0x48,0x89,0x5c,0x24,0x08,0x48,0x89,0x74,0x24,0x10,0x57,0x48,0x83,0xec,0x20,0x80,0x3d,0xe3,0x2f,0x95,0x02,0x00};
static const unsigned char save_create_bytes[]={0x48,0x89,0x5c,0x24,0x08,0x48,0x89,0x74,0x24,0x10,0x57,0x48,0x83,0xec,0x20,0x80,0x3d,0x3a,0xcf,0x08,0x01,0x00};
static const unsigned char global_create_bytes[]={0x48,0x89,0x5c,0x24,0x08,0x48,0x89,0x74,0x24,0x10,0x57,0x48,0x83,0xec,0x20,0x80,0x3d,0x79,0xae,0x7c,0x02,0x00};
static const unsigned char record_bytes[]={0x48,0x89,0x6c,0x24,0x10,0x48,0x89,0x74,0x24,0x18,0x48,0x89,0x7c,0x24,0x20,0x41,0x56,0x48,0x83,0xec,0x20,0x80,0x3d,0x3a,0x26,0xbe,0x02,0x00};
static const unsigned char request_bytes[]={0x48,0x89,0x5c,0x24,0x20,0x57,0x48,0x83,0xec,0x40,0x80,0x3d,0xe7,0x2e,0xbe,0x02,0x00};
static const unsigned char save_bytes[]={0x48,0x89,0x5c,0x24,0x18,0x56,0x48,0x83,0xec,0x40,0x80,0x3d,0x36,0x2c,0xbe,0x02,0x00};
static const unsigned char started_bytes[]={0x48,0x89,0x5c,0x24,0x10,0x48,0x89,0x6c,0x24,0x18,0x56,0x57,0x41,0x56,0x48,0x83,0xec,0x50,0x80,0x3d,0x63,0x28,0xbe,0x02,0x00};
static const unsigned char exit_bytes[]={0x40,0x53,0x57,0x48,0x83,0xec,0x68,0x80,0x3d,0xdf,0x36,0xbe,0x02,0x00,0x48,0x8b,0xda};
static const unsigned char finish_bytes[]={0x88,0x54,0x24,0x10,0x55,0x53,0x56,0x57,0x41,0x54,0x41,0x56,0x41,0x57,0x48,0x81,0xec,0xa0,0x00,0x00,0x00};
static const unsigned char evaluate_bytes[]={0x48,0x89,0x4c,0x24,0x08,0x55,0x56,0x57,0x41,0x56,0x41,0x57,0x48,0x81,0xec,0x90,0x00,0x00,0x00,0x48,0x8d,0x6c,0x24,0x20,0x48,0xc7,0x45,0x38,0xfe,0xff,0xff,0xff,0x48,0x89,0x9d,0xa8,0x00,0x00,0x00,0x48,0x8b,0xf9};
static const unsigned char disconnect_bytes[]={0x40,0x53,0x48,0x83,0xec,0x30,0x48,0x8b,0xd9,0x33,0xc9,0xe8,0xc0,0x6f,0x94,0xff};
static const unsigned char presence_bytes[]={0x40,0x53,0x48,0x83,0xec,0x20,0x80,0x3d,0x48,0x8d,0x10,0x03,0x00,0x48,0x8b,0xd9};
static const unsigned char combat_exit_bytes[]={0x40,0x53,0x48,0x83,0xec,0x20,0x45,0x33,0xc0,0x33,0xd2,0x48,0x8b,0xd9,0xe8,0x7d,0x8e,0xff,0xff};
static const unsigned char conversation_end_bytes[]={0x40,0x53,0x48,0x83,0xec,0x30,0x80,0x3d,0x76,0x3e,0x24,0x03,0x00,0x48,0x8b,0xd9};
static const unsigned char handler_reset_bytes[]={0x40,0x53,0x48,0x83,0xec,0x20,0x80,0x3d,0xe2,0x22,0xbe,0x02,0x00,0x48,0x8b,0xd9};
static const unsigned char started_create_bytes[]={0x48,0x89,0x5c,0x24,0x08,0x57,0x48,0x83,0xec,0x20,0x80,0x3d,0xff,0xe5,0x7b,0x02,0x00};
static const unsigned char rejected_create_bytes[]={0x48,0x89,0x5c,0x24,0x08,0x57,0x48,0x83,0xec,0x20,0x80,0x3d,0x13,0x10,0x7c,0x02,0x00};
static const unsigned char broadcast_bytes[]={0x48,0x89,0x5c,0x24,0x20,0x56,0x48,0x83,0xec,0x20,0x80,0x3d,0xb3,0xff,0xe7,0x02,0x00};
static const unsigned char dispatch_bytes[]={0x48,0x89,0x5c,0x24,0x08,0x48,0x89,0x74,0x24,0x18,0x57,0x48,0x83,0xec,0x20,0x80,0x3d,0x2f,0xfc,0xe7,0x02,0x00};
static const unsigned char relay_bytes[]={0xe8,0x8b,0x21,0x5e,0x00,0x48,0x8b,0x47,0x28,0x48,0x85,0xc0,0x0f,0x84,0x13,0x01,0x00,0x00};
static const wl3_patch patches[]={{{"Exit relay deserialize",0xD63130,relay_bytes,NULL,sizeof(relay_bytes),NULL,0},0,5,WL3_CALL,NULL,0,(void *)relay_read_detour}};
static const wl3_hook hooks[]={
{{"Exit flags",0x1000560,flags_bytes,NULL,sizeof(flags_bytes),NULL,0},6,(void *)flags_detour,&flags_original},
{{"Exit request_create",0x1292B20,request_create_bytes,NULL,sizeof(request_create_bytes),NULL,0},5,(void *)request_create_detour,&request_create_original},
{{"Exit save_create",0x2B754B0,save_create_bytes,NULL,sizeof(save_create_bytes),NULL,0},5,(void *)save_create_detour,&save_create_original},
{{"Exit global_create",0x141BE90,global_create_bytes,NULL,sizeof(global_create_bytes),NULL,0},5,(void *)global_create_detour,&global_create_original},
{{"Exit record",0x1001990,record_bytes,NULL,sizeof(record_bytes),NULL,0},5,(void *)record_detour,&record_original},
{{"Exit request",0x10010F0,request_bytes,NULL,sizeof(request_bytes),NULL,0},5,(void *)request_detour,&request_original},
{{"Exit save",0x10013A0,save_bytes,NULL,sizeof(save_bytes),NULL,0},5,(void *)save_detour,&save_original},
{{"Exit started",0x1001770,started_bytes,NULL,sizeof(started_bytes),NULL,0},5,(void *)started_detour,&started_original},
{{"Exit exit",0x1000900,exit_bytes,NULL,sizeof(exit_bytes),NULL,0},7,(void *)exit_detour,&exit_original},
{{"Exit finish",0x1000EF0,finish_bytes,NULL,sizeof(finish_bytes),NULL,0},5,(void *)finish_detour,&finish_original},
{{"Exit evaluate",0xFFFDC0,evaluate_bytes,NULL,sizeof(evaluate_bytes),NULL,0},5,(void *)evaluate_detour,&evaluate_original},
{{"Exit disconnect",0x10005D0,disconnect_bytes,NULL,sizeof(disconnect_bytes),NULL,0},6,(void *)disconnect_detour,&disconnect_original},
{{"Exit presence",0xA7FB00,presence_bytes,NULL,sizeof(presence_bytes),NULL,0},6,(void *)presence_detour,&presence_original},
{{"Exit combat_exit",0x10B9100,combat_exit_bytes,NULL,sizeof(combat_exit_bytes),NULL,0},6,(void *)combat_exit_detour,&combat_exit_original},
{{"Exit conversation_end",0x943CB0,conversation_end_bytes,NULL,sizeof(conversation_end_bytes),NULL,0},6,(void *)conversation_end_detour,&conversation_end_original},
{{"Exit handler_reset",0x1001D00,handler_reset_bytes,NULL,sizeof(handler_reset_bytes),NULL,0},6,(void *)handler_reset_detour,&handler_reset_original},
{{"Exit started_create",0x14288C0,started_create_bytes,NULL,sizeof(started_create_bytes),NULL,0},5,(void *)started_create_detour,&started_create_original},
{{"Exit rejected_create",0x1425E50,rejected_create_bytes,NULL,sizeof(rejected_create_bytes),NULL,0},5,(void *)rejected_create_detour,&rejected_create_original},
{{"Exit broadcast",0xD62BC0,broadcast_bytes,NULL,sizeof(broadcast_bytes),NULL,0},5,(void *)broadcast_detour,&broadcast_original},
{{"Exit dispatch",0xD62F40,dispatch_bytes,NULL,sizeof(dispatch_bytes),NULL,0},5,(void *)dispatch_detour,&dispatch_original}
};
static wl3_feature exit_session={"exit_session",WL3_REQUIRES_3P|WL3_MANDATORY,patches,WL3_COUNT(patches),hooks,WL3_COUNT(hooks),offsets,WL3_COUNT(offsets),post,deps,WL3_COUNT(deps),0,0};
WL3_REGISTER(exit_session);
#endif
