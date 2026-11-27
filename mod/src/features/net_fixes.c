/* t04-netfix. Evidence and ABI/byte audit: docs/NETFIX.md, agents/t04-netfix/REPORT.md. */
#include "../game/fields.h"
#include <stdbool.h>
#include <stdlib.h>
#include <limits.h>
#include <stdio.h>

int wl3_net_ack_slot(const uintptr_t *,size_t,uintptr_t);
int wl3_net_echo_skip(int,int,int,int);
uint64_t wl3_net_ticket_next(int,uint64_t,uint64_t *);
int wl3_net_phase_count(const unsigned char *,const unsigned char *,size_t);
static wl3_feature net_fixes;
typedef struct { void *klass,*monitor,*bounds; size_t length; } net_array;
typedef struct { float x,y,z; } net_vec3;
typedef void (*event_fn)(Il2CppObject *,Il2CppObject *,const MethodInfo *);
typedef void (*self_fn)(Il2CppObject *,const MethodInfo *);
typedef bool (*step_fn)(Il2CppObject *,const MethodInfo *);
typedef Il2CppObject *(*create_fn)(int,const MethodInfo *);
typedef Il2CppObject *(*connections_fn)(const MethodInfo *);
typedef bool (*bool_fn)(Il2CppObject *,const MethodInfo *);
typedef bool (*active_fn)(const MethodInfo *);
typedef uint64_t (*ticket_fn)(Il2CppObject *,const MethodInfo *);
typedef uint64_t (*action_fn)(Il2CppObject *,Il2CppObject *,const MethodInfo *);
typedef void (*move_fn)(Il2CppObject *,bool,Il2CppObject *,net_vec3,bool,bool,float,bool,uint64_t,uint64_t,bool,float,bool,bool,const MethodInfo *);
typedef void (*clear_fn)(Il2CppObject *,Il2CppObject *,bool,const MethodInfo *);
typedef void (*barrier_fn)(Il2CppObject *,int,Il2CppObject *,Il2CppObject *,const MethodInfo *);
static event_fn ack_original,phase_original,manager_ack_original,manager_header_original,manager_validation_original,connected_original;
static self_fn chunks_original,reset_original;
static step_fn step_original;
static create_fn create_ack_original,create_header_original,create_validation_original;
static ticket_fn take_original,static_take_original;
static action_fn action_original;
static move_fn move_original;
static clear_fn clear_original;
static barrier_fn barrier_original;
static connections_fn get_connections;
static bool_fn get_server,get_local,get_authority;
static active_fn get_active;
static const MethodInfo *connections_method,*server_method,*local_method,*authority_method,*active_method,*action_method;
static Il2CppClass *cache_parent,*int32_class;
static const size_t sender_id=0x14,sender_count=0x20,sender_state=0x24,sender_callbacks=0x28,sender_acks=0x30,sender_data=0x48;

/* IL2CPP array header from dump/il2cpp.h; collection fields runtime checked below. */
static Il2CppObject **list_items(Il2CppObject *list,int *count) {
    net_array *array;
    *count=0;
    if (!list) return NULL;
    array=WL3_FIELD(net_array *,list,0x10);
    if (!array) return NULL;
    *count=WL3_FIELD(int,list,0x18);
    if (*count<0 || (size_t)*count>array->length) { *count=0; return NULL; }
    return (Il2CppObject **)(array+1);
}
static Il2CppObject **connections(int *count) {
    Il2CppObject *view=get_connections(connections_method);
    return list_items(view ? WL3_FIELD(Il2CppObject *,view,0x10):NULL,count);
}
static int live_count(void) {
    int n,i,total=0;
    Il2CppObject **items=connections(&n);
    for(i=0;i<n;i++) if(items[i]) ++total;
    return total;
}

typedef struct transfer {
    struct transfer *next;
    uint32_t sender;
    int id,count;
    uintptr_t *peers; /* pinned handles keep these exact identities valid */
    uint32_t *handles;
    unsigned char *header,*validation,*retired;
    unsigned faction_bits[3]; /* UI snapshot identity; never used by quorum logic. */
    int local_slot;
    int logged;
    int depth;
} transfer;
static transfer *transfers;
static int (*ui_faction_reader)(const void *);
void wl3_net_set_waiting_faction_reader(int (*reader)(const void *)) {ui_faction_reader=reader;}
static int failed_snapshot_id=INT_MIN;
static void free_transfer(transfer *t) {
    int i;
    for(i=0;i<t->count;i++) if(t->handles[i]) wl3_gc_free(t->handles[i]);
    if(t->sender) wl3_gc_free(t->sender);
    free(t->peers); free(t->handles); free(t->header); free(t->validation); free(t->retired); free(t);
}
static void remove_transfer(transfer *t) {
    transfer **at=&transfers;
    while(*at && *at!=t) at=&(*at)->next;
    if(*at) { *at=t->next; free_transfer(t); }
}
static transfer *find_sender(Il2CppObject *sender) {
    transfer *t;
    for(t=transfers;t;t=t->next) if(wl3_gc_target(t->sender)==sender) return t;
    return NULL;
}
static transfer *find_id(int id) {
    transfer *t;
    for(t=transfers;t;t=t->next) if(t->id==id) return t;
    return NULL;
}
static transfer *begin_transfer(Il2CppObject *sender) {
    int n,i;
    Il2CppObject **items=connections(&n);
    net_array *acks=WL3_FIELD(net_array *,sender,sender_acks);
    transfer *t=(transfer *)calloc(1,sizeof(*t));
    if(!t) return NULL;
    t->local_slot=-1;
    if(n<=0 || !acks) { free(t); return NULL; }
    t->peers=(uintptr_t *)calloc((size_t)n,sizeof(*t->peers));
    t->handles=(uint32_t *)calloc((size_t)n,sizeof(*t->handles));
    t->header=(unsigned char *)calloc((size_t)n,1);
    t->validation=(unsigned char *)calloc((size_t)n,1);
    t->retired=(unsigned char *)calloc((size_t)n,1);
    if(!t->peers || !t->handles || !t->header || !t->validation || !t->retired) { free_transfer(t); return NULL; }
    t->sender=wl3_gc_handle(sender,0);
    if(!t->sender) { free_transfer(t); return NULL; }
    for(i=0;i<n;i++) if(items[i]) {
        int k=t->count++;
        t->handles[k]=wl3_gc_handle(items[i],1);
        if(!t->handles[k]) { free_transfer(t); return NULL; }
        t->peers[k]=(uintptr_t)wl3_gc_target(t->handles[k]);
        if(k<3) {int f=ui_faction_reader?ui_faction_reader(items[i]):-1;t->faction_bits[k]=i==0?1u:f==1?2u:f==232?4u:0u;}
        if(i==0) t->local_slot=k; /* AddLocalClient sets local connectionId to zero. */
    }
    if(!t->count) { free_transfer(t); return NULL; }
    /* Queued transfers may be initialized before another connection arrives. No header
       has been sent in state 1, so grow the checked scalar array before publication. */
    if((size_t)t->count>acks->length) {
        net_array *grown=(net_array *)wl3_array_new(int32_class,(size_t)t->count);
        if(!grown) { free_transfer(t); return NULL; }
        for(i=0;i<t->count;i++) ((int *)(grown+1))[i]=-1;
        if(!wl3_store_reference(sender,(void **)((unsigned char *)sender+sender_acks),grown)) {
            free_transfer(t); return NULL;
        }
        wl3_debug("net_save grew ack slots tid=%d slots=%d",WL3_FIELD(int,sender,sender_id),t->count);
    }
    t->id=WL3_FIELD(int,sender,sender_id);
    t->next=transfers; transfers=t;
    WL3_FIELD(int,sender,sender_count)=t->count;
    wl3_log("net_save begin tid=%d peers=%d raw_slots=%d",t->id,t->count,n);
    return t;
}
static void reconcile(transfer *t,Il2CppObject *sender) {
    int n,i,state=WL3_FIELD(int,sender,sender_state);
    Il2CppObject **items=connections(&n);
    for(i=0;i<t->count;i++) if(!t->retired[i]) {
        Il2CppObject *peer=wl3_gc_target(t->handles[i]);
        int id=WL3_FIELD(int,peer,0x60);
        if(id<0 || id>=n || items[id]!=peer) {
            t->retired[i]=1;
            wl3_log("net_save retire tid=%d slot=%d connectionId=%d",t->id,i,id);
        }
    }
    if(state==3 || state==5)
        WL3_FIELD(int,sender,sender_callbacks)=wl3_net_phase_count(state==3?t->header:t->validation,t->retired,(size_t)t->count);
}
static void retire_window(transfer *t,Il2CppObject *sender) {
    net_array *acks=WL3_FIELD(net_array *,sender,sender_acks);
    net_array *data=WL3_FIELD(net_array *,sender,sender_data);
    int i,*values;
    if(!acks || !data || data->length>(size_t)(INT_MAX-10) || (size_t)t->count>acks->length) return;
    values=(int *)(acks+1);
    for(i=0;i<t->count;i++) if(t->retired[i]) values[i]=(int)data->length;
}
/* Main-thread read-only presentation accessor. Exact snapshot participants and
 * phase acknowledgements; retired peers and completed transfers are excluded. */
unsigned wl3_net_save_waiting_factions(void) {
    transfer *t;unsigned mask=0;int i;
    if(!wl3_feature_active(&net_fixes))return 0;
    for(t=transfers;t;t=t->next) {
        Il2CppObject *s=wl3_gc_target(t->sender);int phase=s?WL3_FIELD(int,s,sender_state):0;
        net_array *acks=s?WL3_FIELD(net_array *,s,sender_acks):NULL,*data=s?WL3_FIELD(net_array *,s,sender_data):NULL;
        if(phase<1 || phase>=6)continue;
        for(i=0;i<t->count && i<3;i++)if(!t->retired[i]) {
            int pending=phase<=2 || (phase==3 && !t->header[i]) || (phase==5 && !t->validation[i]);
            if(phase==4)pending=!acks || !data || (size_t)i>=acks->length || data->length>(size_t)INT_MAX || ((int *)(acks+1))[i]<(int)data->length-1;
            if(pending)mask|=t->faction_bits[i];
        }
    }
    return mask;
}
static bool step_detour(Il2CppObject *sender,const MethodInfo *method) {
    transfer *t;
    bool result;
    int state;
    if(!wl3_feature_active(&net_fixes)) return step_original(sender,method);
    state=WL3_FIELD(int,sender,sender_state);
    t=find_sender(sender);
    if(t && t->id!=WL3_FIELD(int,sender,sender_id)) { remove_transfer(t); t=NULL; }
    if(!t && state==1) t=begin_transfer(sender);
    if(!t && state!=0 && state!=6) {
        int id=WL3_FIELD(int,sender,sender_id);
        if(failed_snapshot_id!=id) {
            failed_snapshot_id=id;
            wl3_log("net_save cannot snapshot tid=%d; keeping transfer pending for vanilla load timeout",id);
        }
        return true;
    }
    if(t) { reconcile(t,sender); retire_window(t,sender); }
    if(t) ++t->depth;
    result=step_original(sender,method);
    if(t) --t->depth;
    if(t && WL3_FIELD(int,sender,sender_state)==6 && !t->logged) {
        int i;
        net_array *acks=WL3_FIELD(net_array *,sender,sender_acks);
        char counts[768]; size_t used=0;
        t->logged=1; counts[0]=0;
        for(i=0;acks && i<t->count && used<sizeof(counts)-40;i++) {
            int written=_snprintf_s(counts+used,sizeof(counts)-used,_TRUNCATE,"%s%d:%d%s",i?",":"",i,((int *)(acks+1))[i],t->retired[i]?"(left)":"");
            if(written<0) break;
            used+=(size_t)written;
        }
        wl3_log("net_save complete tid=%d peers=%d acks=[%s]",t->id,t->count,counts);
    }
    if(t && t->logged && !t->depth) remove_transfer(t);
    return result;
}
static void chunks_detour(Il2CppObject *sender,const MethodInfo *method) {
    if(wl3_feature_active(&net_fixes)) {
        transfer *t=find_sender(sender);
        if(t) { reconcile(t,sender); retire_window(t,sender); }
    }
    chunks_original(sender,method);
}
static int message_slot(transfer *t,Il2CppObject *msg) {
    Il2CppObject *conn=WL3_FIELD(Il2CppObject *,msg,0x10);
    int slot=conn ? wl3_net_ack_slot(t->peers,(size_t)t->count,(uintptr_t)conn) : t->local_slot;
    return slot>=0 && !t->retired[slot] ? slot : -1;
}
static void received(transfer *t,Il2CppObject *msg,int phase) {
    Il2CppObject *sender=wl3_gc_target(t->sender);
    int slot;
    net_array *acks;
    if(WL3_FIELD(int,msg,0x18)!=t->id) return;
    reconcile(t,sender);
    slot=message_slot(t,msg);
    if(slot<0) { wl3_debug("net_save ignored stale/unknown ack tid=%d",t->id); return; }
    if(phase==4) {
        acks=WL3_FIELD(net_array *,sender,sender_acks);
        if(acks && (size_t)slot<acks->length && ((int *)(acks+1))[slot]<INT_MAX-10)
            ++((int *)(acks+1))[slot];
    } else if(phase==3) t->header[slot]=1;
    else if(phase==5) t->validation[slot]=1;
    (void)step_detour(sender,NULL);
}
static void ack_detour(Il2CppObject *sender,Il2CppObject *msg,const MethodInfo *method) {
    transfer *t;
    if(!wl3_feature_active(&net_fixes)) { ack_original(sender,msg,method); return; }
    t=find_sender(sender);
    if(t && msg) received(t,msg,4);
}
static void phase_detour(Il2CppObject *sender,Il2CppObject *msg,const MethodInfo *method) {
    transfer *t;
    if(!wl3_feature_active(&net_fixes)) { phase_original(sender,msg,method); return; }
    t=find_sender(sender);
    if(t && msg) received(t,msg,WL3_FIELD(int,sender,sender_state));
}
static void manager_receive(Il2CppObject *msg,int phase) {
    transfer *t=msg ? find_id(WL3_FIELD(int,msg,0x18)):NULL;
    if(t) received(t,msg,phase);
    else wl3_debug("net_save ignored callback with no active snapshot");
}
static void manager_ack_detour(Il2CppObject *self,Il2CppObject *msg,const MethodInfo *method) {
    if(!wl3_feature_active(&net_fixes)) { manager_ack_original(self,msg,method); return; }
    manager_receive(msg,4);
}
static void manager_header_detour(Il2CppObject *self,Il2CppObject *msg,const MethodInfo *method) {
    if(!wl3_feature_active(&net_fixes)) { manager_header_original(self,msg,method); return; }
    manager_receive(msg,3);
}
static void manager_validation_detour(Il2CppObject *self,Il2CppObject *msg,const MethodInfo *method) {
    if(!wl3_feature_active(&net_fixes)) { manager_validation_original(self,msg,method); return; }
    manager_receive(msg,5);
}
static void reset_detour(Il2CppObject *self,const MethodInfo *method) {
    reset_original(self,method);
    /* t62: Reset runs from SaveLoadManager.OnDestroy and from SendLoadDataOnAllClients' peer-loss/watchdog branch
     * (re/out/t05-identity_fix2_memory.c). That branch publishes no SaveLoadManager.EventInfo_AllSavesCompleted
     * (only SaveDataSenderManager.Update and Game.SaveGameRoutine do, re/out/sav_chunk.c, t62_save_flow.c), so the
     * HUD save spinner can stay up. Log unfinished transfers so such a stall is visible in field logs. */
    if(wl3_feature_active(&net_fixes)) while(transfers) {
        if(!transfers->logged) wl3_log("net_save reset tid=%d peers=%d before completion; no AllSavesCompleted follows on this path, so the save spinner may stay until the next completed save",transfers->id,transfers->count);
        remove_transfer(transfers);
    }
}
/* Pool recycling does not clear NetworkConnection. Local Create must erase remote provenance. */
static Il2CppObject *local_message(Il2CppObject *msg) {
    if(msg && wl3_feature_active(&net_fixes))
        if(!wl3_store_reference(msg,(void **)((unsigned char *)msg+0x10),NULL)) wl3_log("net_save failed to clear local event provenance");
    return msg;
}
static Il2CppObject *create_ack_detour(int id,const MethodInfo *m) { return local_message(create_ack_original(id,m)); }
static Il2CppObject *create_header_detour(int id,const MethodInfo *m) { return local_message(create_header_original(id,m)); }
static Il2CppObject *create_validation_detour(int id,const MethodInfo *m) { return local_message(create_validation_original(id,m)); }

/* Client entropy comes from Windows BCryptGenRandom, with no account/identity dependency. */
typedef LONG (WINAPI *random_fn)(void *,unsigned char *,ULONG,ULONG);
static random_fn random_bytes;
typedef struct ticket_range { struct ticket_range *next; uint64_t prefix; } ticket_range;
static ticket_range *ranges;
static uint64_t guest_prefix,guest_sequence,host_prefix,host_sequence;
static SRWLOCK ticket_lock=SRWLOCK_INIT;
static int new_range(int server) {
    uint64_t prefix;
    ticket_range *p,*r;
    unsigned tries;
    for(tries=0;tries<128;tries++) {
        if(random_bytes(NULL,(unsigned char *)&prefix,sizeof(prefix),2)<0) return 0;
        prefix&=UINT64_C(0x7fffffffffff);
        if(!prefix) continue;
        for(p=ranges;p && p->prefix!=prefix;p=p->next) {}
        if(p) continue;
        r=(ticket_range *)malloc(sizeof(*r));
        if(!r) return 0;
        r->prefix=prefix; r->next=ranges; ranges=r;
        if(server) {host_prefix=prefix;host_sequence=0;}
        else {guest_prefix=prefix;guest_sequence=0;}
        {
            uint64_t start=(server?UINT64_C(0x8000000000000000):0)|(prefix<<16);
            wl3_log("net_ticket %s range=%016llx..%016llx random_prefix=%012llx",server?"host":"guest",(unsigned long long)(start|1),(unsigned long long)(start|65535),(unsigned long long)prefix);
        }
        return 1;
    }
    return 0;
}
static uint64_t next_ticket(void) {
    int server=get_active(active_method);
    uint64_t ticket=0;
    AcquireSRWLockExclusive(&ticket_lock);
    if(server) {
        if((host_prefix && host_sequence<65535) || new_range(1))
            ticket=wl3_net_ticket_next(1,host_prefix,&host_sequence);
    } else if((guest_prefix && guest_sequence<65535) || new_range(0))
        ticket=wl3_net_ticket_next(0,guest_prefix,&guest_sequence);
    ReleaseSRWLockExclusive(&ticket_lock);
    if(!ticket) wl3_log("net_ticket allocation refused: entropy/allocation failure; no wrap/reuse");
    return ticket;
}
static uint64_t take_detour(Il2CppObject *self,const MethodInfo *method) {
    uint64_t ticket;
    if(!wl3_feature_active(&net_fixes)) return take_original(self,method);
    ticket=next_ticket();
    if(ticket) WL3_FIELD(uint64_t,self,0x20)=ticket;
    return ticket;
}
static uint64_t action_detour(Il2CppObject *self,Il2CppObject *action,const MethodInfo *method) {
    uint64_t ticket;
    if(!wl3_feature_active(&net_fixes)) return action_original(self,action,method);
    if(!action) return 0;
    ticket=next_ticket();
    if(!ticket) return 0;
    /* Preserve the game's dictionary Add and its initialized generic MethodInfo. */
    WL3_FIELD(uint64_t,self,0x20)=ticket-1;
    return action_original(self,action,method);
}
static uint64_t static_take_detour(Il2CppObject *action,const MethodInfo *method) {
    Il2CppObject *self=NULL;
    if(!wl3_feature_active(&net_fixes)) return static_take_original(action,method);
    if(!action) return 0;
    if(!wl3_static_get(cache_parent,"instance",&self) || !self) { wl3_log("net_ticket CallbackCache instance unavailable"); return 0; }
    return action_detour(self,action,action_method);
}
static void connected_detour(Il2CppObject *self,Il2CppObject *msg,const MethodInfo *method) {
    connected_original(self,msg,method);
    if(wl3_feature_active(&net_fixes)) {
        /* Eager assignment on connect, with first-allocation fallback for earlier callbacks. */
        AcquireSRWLockExclusive(&ticket_lock);
        {
            int server=get_active(active_method);
            if(!(server?host_prefix:guest_prefix) && !new_range(server)) wl3_log("net_ticket entropy unavailable at connect");
        }
        ReleaseSRWLockExclusive(&ticket_lock);
    }
}
static bool adjusted_from(Il2CppObject *self,bool from) {
    int server=get_server(self,server_method);
    if(!server && !from && !wl3_net_echo_skip(server,from,get_local(self,local_method),get_authority(self,authority_method))) {
        wl3_debug("net_echo applying other guest command input=%p",(void *)self);
        return true; /* Local argument only; original RPC body now applies the command. */
    }
    return from;
}
static void move_detour(Il2CppObject *self,bool from,Il2CppObject *mob,net_vec3 pos,bool sprint,bool warp,float delay,bool freeform,uint64_t started,uint64_t finished,bool analog,float value,bool look,bool player,const MethodInfo *method) {
    if(wl3_feature_active(&net_fixes)) from=adjusted_from(self,from);
    move_original(self,from,mob,pos,sprint,warp,delay,freeform,started,finished,analog,value,look,player,method);
}
static void clear_detour(Il2CppObject *self,Il2CppObject *mob,bool from,const MethodInfo *method) {
    if(wl3_feature_active(&net_fixes)) from=adjusted_from(self,from);
    clear_original(self,mob,from,method);
}
static void barrier_detour(Il2CppObject *self,int timeout,Il2CppObject *failure,Il2CppObject *signaled,const MethodInfo *method) {
    int before=0;
    if(wl3_feature_active(&net_fixes)) before=WL3_FIELD(int,self,0x14);
    barrier_original(self,timeout,failure,signaled,method);
    if(wl3_feature_active(&net_fixes)) {
        int live=live_count();
        int expected=before>0 && before<live ? before:live;
        WL3_FIELD(int,self,0x14)=expected;
        wl3_debug("net_barrier expected=%d signals=%d",expected,WL3_FIELD(int,self,0x10));
    }
}

/* SaveDataSender$$MoveNext RVA 0xA797E0 */
static const unsigned char step_bytes[]={0x48,0x89,0x5c,0x24,0x08,0x57,0x48,0x83,0xec,0x50,0x48,0x63,0x41,0x24,0x48,0x8b,0xd9,0x40,0xb7,0x01,0x83,0xf8,0x06,0x0f,0x87,0x9e,0x01,0x00,0x00,0x48,0x8d,0x0d,0xfc,0x67,0x58,0xff};
/* SaveDataSender$$OnSaveChunkCallbackReceived RVA 0xA799F0 */
static const unsigned char ack_bytes[]={0x48,0x83,0xec,0x28,0x48,0x85,0xd2,0x74,0x3c,0x80,0x7a,0x1c,0x00,0x48,0x8b,0x41,0x30};
/* SaveDataSender$$OnHeaderCallbackReceived RVA 0xA799E0 */
static const unsigned char phase_bytes[]={0xff,0x41,0x28,0x33,0xd2,0xe9,0xf6,0xfd,0xff,0xff};
/* SaveDataSender$$SendDataChunk RVA 0xA79AC0 */
static const unsigned char chunks_bytes[]={0x48,0x89,0x5c,0x24,0x08,0x57,0x48,0x83,0xec,0x20,0x48,0x8b,0x51,0x30,0x48,0x8b,0xd9,0x48,0x85,0xd2,0x0f,0x84,0xfd,0x00,0x00,0x00,0x44,0x8b,0x52,0x18,0x45,0x85,0xd2};
/* SaveDataSenderManager$$OnSaveChunkCallbackReceived RVA 0xA786A0 */
static const unsigned char manager_ack_bytes[]={0x48,0x89,0x5c,0x24,0x10,0x57,0x48,0x83,0xec,0x20,0x80,0x3d,0x97,0x01,0x11,0x03,0x00,0x48,0x8b,0xfa,0x48,0x8b,0xd9,0x75,0x12,0x8b,0x0d,0xb1,0xea,0x99,0x02,0xe8,0x2c,0x8a,0x87,0xff};
/* SaveDataSenderManager$$OnHeaderCallbackReceived RVA 0xA78530 */
static const unsigned char manager_header_bytes[]={0x48,0x89,0x5c,0x24,0x10,0x57,0x48,0x83,0xec,0x20,0x80,0x3d,0x08,0x03,0x11,0x03,0x00,0x48,0x8b,0xfa,0x48,0x8b,0xd9,0x75,0x12,0x8b,0x0d,0x05,0xec,0x99,0x02,0xe8,0x9c,0x8b,0x87,0xff};
/* SaveDataSenderManager$$OnValidationCallbackReceived RVA 0xA78860 */
static const unsigned char manager_validation_bytes[]={0x48,0x89,0x5c,0x24,0x10,0x57,0x48,0x83,0xec,0x20,0x80,0x3d,0xd9,0xff,0x10,0x03,0x00,0x48,0x8b,0xfa,0x48,0x8b,0xd9,0x75,0x12,0x8b,0x0d,0x11,0xe9,0x99,0x02,0xe8,0x6c,0x88,0x87,0xff};
/* SaveDataSenderManager$$Reset RVA 0xA78B10 */
static const unsigned char reset_bytes[]={0x48,0x89,0x4c,0x24,0x08,0x55,0x53,0x56,0x57,0x41,0x54,0x41,0x56,0x41,0x57,0x48,0x83,0xec,0x70,0x48,0x8d,0x6c,0x24,0x20,0x48,0xc7,0x45,0x08,0xfe,0xff,0xff,0xff,0x4c,0x8b,0xf1,0x80,0x3d,0x11,0xfd,0x10,0x03,0x00};
/* ServerEventInfo_SaveChunkTransferred$$Create RVA 0x2B75610 */
static const unsigned char create_ack_bytes[]={0x48,0x89,0x5c,0x24,0x08,0x57,0x48,0x83,0xec,0x20,0x80,0x3d,0xe3,0xcd,0x08,0x01,0x00,0x8b,0xf9,0x75,0x12,0x8b,0x0d,0x55,0xff,0x8a,0x00,0xe8,0xc0,0xba,0x77,0xfd};
/* ServerEventInfo_SaveDataHeaderCallback$$Create RVA 0x2B757C0 */
static const unsigned char create_header_bytes[]={0x40,0x53,0x48,0x83,0xec,0x20,0x80,0x3d,0x3a,0xcc,0x08,0x01,0x00,0x8b,0xd9,0x75,0x12,0x8b,0x0d,0x31,0xfe,0x8a,0x00,0xe8,0x14,0xb9,0x77,0xfd,0xc6,0x05,0x24,0xcc,0x08,0x01,0x01};
/* ServerEventInfo_SaveValidationCallback$$Create RVA 0x2B758E0 */
static const unsigned char create_validation_bytes[]={0x40,0x53,0x48,0x83,0xec,0x20,0x80,0x3d,0x1d,0xcb,0x08,0x01,0x00,0x8b,0xd9,0x75,0x12,0x8b,0x0d,0x89,0xfd,0x8a,0x00,0xe8,0xf4,0xb7,0x77,0xfd,0xc6,0x05,0x07,0xcb,0x08,0x01,0x01};
/* InXile.Containers.CallbackCache$$TakeTicket RVA 0xD65880 */
static const unsigned char take_bytes[]={0x48,0x8b,0x41,0x20,0x48,0xff,0xc0,0x48,0x89,0x41,0x20};
/* InXile.Containers.CallbackCache$$TakeATicketFor RVA 0xD65800 */
static const unsigned char action_bytes[]={0x48,0x89,0x5c,0x24,0x10,0x57,0x48,0x83,0xec,0x20,0x80,0x3d,0xb0,0xd3,0xe7,0x02,0x00,0x48,0x8b,0xfa,0x48,0x8b,0xd9,0x75,0x12,0x8b,0x0d,0x65,0x82,0x79,0x02,0xe8,0xcc,0xb8,0x58,0xff};
/* InXile.Containers.CallbackCache$$TakeATicketForCallback RVA 0xD65720 */
static const unsigned char static_take_bytes[]={0x48,0x89,0x5c,0x24,0x10,0x56,0x48,0x83,0xec,0x20,0x80,0x3d,0x92,0xd4,0xe7,0x02,0x00,0x48,0x8b,0xf1,0x75,0x12,0x8b,0x0d,0x10,0x83,0x79,0x02,0xe8,0xaf,0xb9,0x58,0xff};
/* InXile.Containers.CallbackCache$$OnClientConnected RVA 0xD652C0 */
static const unsigned char connected_bytes[]={0x40,0x53,0x48,0x83,0xec,0x20,0x80,0x3d,0xf3,0xd8,0xe7,0x02,0x00,0x48,0x8b,0xd9,0x75,0x12,0x8b,0x0d,0xc8,0x86,0x79,0x02,0xe8,0x13,0xbe,0x58,0xff,0xc6,0x05,0xdc,0xd8,0xe7,0x02,0x01};
/* LocalPlayerPartyInput$$RpcMove RVA 0xC4F420 */
static const unsigned char move_bytes[]={0x48,0x89,0x5c,0x24,0x08,0x48,0x89,0x6c,0x24,0x10,0x48,0x89,0x74,0x24,0x18,0x57,0x48,0x83,0xec,0x70,0x80,0x3d,0x45,0x28,0xf9,0x02,0x00,0x49,0x8b,0xf9,0x49,0x8b,0xd8};
/* LocalPlayerPartyInput$$RpcClearAI RVA 0xC4F050 */
static const unsigned char clear_bytes[]={0x48,0x89,0x5c,0x24,0x08,0x48,0x89,0x74,0x24,0x10,0x57,0x48,0x83,0xec,0x20,0x80,0x3d,0x1d,0x2c,0xf9,0x02,0x00,0x41,0x0f,0xb6,0xf8,0x48,0x8b,0xda,0x48,0x8b,0xf1};
/* MultiplayerMessageBarrier$$Setup RVA 0x1045F90 */
static const unsigned char barrier_bytes[]={0x48,0x89,0x5c,0x24,0x10,0x48,0x89,0x6c,0x24,0x18,0x48,0x89,0x74,0x24,0x20,0x57,0x48,0x83,0xec,0x20,0x80,0x3d,0x54,0xe2,0xb9,0x02,0x00,0x49,0x8b,0xf9,0x49,0x8b,0xf0};
static const wl3_hook hooks[]={
{{"SaveDataSender$$MoveNext",0xA797E0,step_bytes,NULL,sizeof(step_bytes),NULL,0},5,(void *)step_detour,&step_original},
{{"SaveDataSender$$OnSaveChunkCallbackReceived",0xA799F0,ack_bytes,NULL,sizeof(ack_bytes),NULL,0},7,(void *)ack_detour,&ack_original},
{{"SaveDataSender$$OnHeaderCallbackReceived",0xA799E0,phase_bytes,NULL,sizeof(phase_bytes),NULL,0},5,(void *)phase_detour,&phase_original},
{{"SaveDataSender$$SendDataChunk",0xA79AC0,chunks_bytes,NULL,sizeof(chunks_bytes),NULL,0},5,(void *)chunks_detour,&chunks_original},
{{"SaveDataSenderManager$$OnSaveChunkCallbackReceived",0xA786A0,manager_ack_bytes,NULL,sizeof(manager_ack_bytes),NULL,0},5,(void *)manager_ack_detour,&manager_ack_original},
{{"SaveDataSenderManager$$OnHeaderCallbackReceived",0xA78530,manager_header_bytes,NULL,sizeof(manager_header_bytes),NULL,0},5,(void *)manager_header_detour,&manager_header_original},
{{"SaveDataSenderManager$$OnValidationCallbackReceived",0xA78860,manager_validation_bytes,NULL,sizeof(manager_validation_bytes),NULL,0},5,(void *)manager_validation_detour,&manager_validation_original},
{{"SaveDataSenderManager$$Reset",0xA78B10,reset_bytes,NULL,sizeof(reset_bytes),NULL,0},5,(void *)reset_detour,&reset_original},
{{"ServerEventInfo_SaveChunkTransferred$$Create",0x2B75610,create_ack_bytes,NULL,sizeof(create_ack_bytes),NULL,0},5,(void *)create_ack_detour,&create_ack_original},
{{"ServerEventInfo_SaveDataHeaderCallback$$Create",0x2B757C0,create_header_bytes,NULL,sizeof(create_header_bytes),NULL,0},6,(void *)create_header_detour,&create_header_original},
{{"ServerEventInfo_SaveValidationCallback$$Create",0x2B758E0,create_validation_bytes,NULL,sizeof(create_validation_bytes),NULL,0},6,(void *)create_validation_detour,&create_validation_original},
{{"InXile.Containers.CallbackCache$$TakeTicket",0xD65880,take_bytes,NULL,sizeof(take_bytes),NULL,0},7,(void *)take_detour,&take_original},
{{"InXile.Containers.CallbackCache$$TakeATicketFor",0xD65800,action_bytes,NULL,sizeof(action_bytes),NULL,0},5,(void *)action_detour,&action_original},
{{"InXile.Containers.CallbackCache$$TakeATicketForCallback",0xD65720,static_take_bytes,NULL,sizeof(static_take_bytes),NULL,0},5,(void *)static_take_detour,&static_take_original},
{{"InXile.Containers.CallbackCache$$OnClientConnected",0xD652C0,connected_bytes,NULL,sizeof(connected_bytes),NULL,0},6,(void *)connected_detour,&connected_original},
{{"LocalPlayerPartyInput$$RpcMove",0xC4F420,move_bytes,NULL,sizeof(move_bytes),NULL,0},5,(void *)move_detour,&move_original},
{{"LocalPlayerPartyInput$$RpcClearAI",0xC4F050,clear_bytes,NULL,sizeof(clear_bytes),NULL,0},5,(void *)clear_detour,&clear_original},
{{"MultiplayerMessageBarrier$$Setup",0x1045F90,barrier_bytes,NULL,sizeof(barrier_bytes),NULL,0},5,(void *)barrier_detour,&barrier_original}
};
static const wl3_offset_check offsets[]={
    {"","SaveDataSender","<TransactionId>k__BackingField",0x14},
    {"","SaveDataSender","<NumberOfClients>k__BackingField",0x20},
    {"","SaveDataSender","currentState",0x24},
    {"","SaveDataSender","callbacksReceived",0x28},
    {"","SaveDataSender","ClientRcvdDataChunkAcks",0x30},
    {"","SaveDataSender","saveDataChunks",0x48},
    {"InXile.Events.Private","NetworkEventInfoBase","NetworkConnection",0x10},
    {"","ServerEventInfo_SaveChunkTransferred","TransactionId",0x18},
    {"","ServerEventInfo_SaveDataHeaderCallback","TransactionId",0x18},
    {"","ServerEventInfo_SaveValidationCallback","TransactionId",0x18},
    {"UnityEngine.Networking","NetworkConnection","connectionId",0x60},
    {"InXile.Containers","CallbackCache","curTicket",0x20},
    {"","MultiplayerMessageBarrier","signalCount",0x10},
    {"","MultiplayerMessageBarrier","requesting",0x14}
};
static int net_post(void) {
    typedef Il2CppClass *(*parent_fn)(Il2CppClass *);
    typedef const void *(*return_type_fn)(const MethodInfo *);
    typedef const void *(*field_type_fn)(FieldInfo *);
    typedef FieldInfo *(*find_field_fn)(Il2CppClass *,const char *);
    typedef Il2CppClass *(*from_type_fn)(const void *);
    parent_fn parent=(parent_fn)wl3_il2cpp_export("il2cpp_class_get_parent");
    return_type_fn return_type=(return_type_fn)wl3_il2cpp_export("il2cpp_method_get_return_type");
    field_type_fn field_type=(field_type_fn)wl3_il2cpp_export("il2cpp_field_get_type");
    find_field_fn find_field=(find_field_fn)wl3_il2cpp_export("il2cpp_class_get_field_from_name");
    from_type_fn from_type=(from_type_fn)wl3_il2cpp_export("il2cpp_class_from_type");
    Il2CppClass *server=wl3_class("UnityEngine.Networking","NetworkServer");
    Il2CppClass *behaviour=wl3_class("UnityEngine.Networking","NetworkBehaviour");
    Il2CppClass *cache=wl3_class("InXile.Containers","CallbackCache");
    Il2CppClass *simple=wl3_class("UnityEngine.Networking","NetworkServerSimple");
    Il2CppClass *view,*list;
    FieldInfo *connection_field;
    HMODULE random_module=LoadLibraryExW(L"bcrypt.dll",NULL,LOAD_LIBRARY_SEARCH_SYSTEM32);
    int32_class=wl3_class("System","Int32");
    if(!parent || !server || !behaviour || !cache || !simple || !int32_class || !random_module || !return_type || !field_type || !find_field || !from_type) return 0;
    random_bytes=(random_fn)GetProcAddress(random_module,"BCryptGenRandom");
    cache_parent=parent(cache);
    connections_method=wl3_method(server,"get_connections",0);
    connection_field=find_field(simple,"m_Connections");
    if(!connections_method || !connection_field) return 0;
    /* Generic definitions report zero offsets. Validate the actual inflated reference types. */
    view=from_type(return_type(connections_method));
    list=from_type(field_type(connection_field));
    if(!view || !list || wl3_field_offset(view,"list")!=0x10 || wl3_field_offset(list,"_items")!=0x10 || wl3_field_offset(list,"_size")!=0x18) {
        wl3_log("net_fixes concrete connection collection offsets FAIL"); return 0;
    }
    wl3_log("net_fixes concrete ReadOnlyCollection<NetworkConnection>.list=0x10 List<NetworkConnection>._items=0x10 _size=0x18 PASS");
    active_method=wl3_method(server,"get_active",0);
    server_method=wl3_method(behaviour,"get_isServer",0);
    local_method=wl3_method(behaviour,"get_isLocalPlayer",0);
    authority_method=wl3_method(behaviour,"get_hasAuthority",0);
    action_method=wl3_method(cache,"TakeATicketFor",1);
    get_connections=(connections_fn)wl3_method_pointer(connections_method);
    get_active=(active_fn)wl3_method_pointer(active_method);
    get_server=(bool_fn)wl3_method_pointer(server_method);
    get_local=(bool_fn)wl3_method_pointer(local_method);
    get_authority=(bool_fn)wl3_method_pointer(authority_method);
    if(!random_bytes || !cache_parent || !get_connections || !get_active || !get_server || !get_local || !get_authority || !action_method) return 0;
    if(!wl3_il2cpp_export("il2cpp_gc_wbarrier_set_field") || !wl3_il2cpp_export("il2cpp_gchandle_new") || !wl3_il2cpp_export("il2cpp_gchandle_get_target") || !wl3_il2cpp_export("il2cpp_gchandle_free")) return 0;
    /* Entropy availability is mandatory before three-player activation. */
    if(!new_range(0)) return 0;
    wl3_log("net_fixes ready: dense save quorum, ticket ranges, issuer echo, live barriers");
    return 1;
}
static wl3_feature net_fixes={"net_fixes",WL3_REQUIRES_3P|WL3_MANDATORY,NULL,0,hooks,WL3_COUNT(hooks),offsets,WL3_COUNT(offsets),net_post,NULL,0,0,0};
WL3_REGISTER(net_fixes);

