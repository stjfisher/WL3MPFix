#include "../core/il2cpp.h"
#include "../core/early.h"
#include "../game/players.h"
#include "../game/protocol.h"
#include <stdio.h>
#include <string.h>
#define F(type,obj,off) (*(type *)((unsigned char *)(obj)+(off)))
#define CONTROL_TYPE 0x7e31
#define TIMEOUT_MS 20000
void wl3_identity_rejoin_tick(void);
void wl3_identity_rejoin_disconnected(void);
static wl3_feature identity_assign;
static const char *const deps[]={"identity_api","identity_faction232"};
static Il2CppClass *byte_class,*server_class;
static Il2CppClass *error_class;
static const MethodInfo *error_method;
static Il2CppObject *(*runtime_invoke)(const MethodInfo *,void *,void **,Il2CppObject **);
static bool unavailable(const char *action) {
    void *ui=NULL;Il2CppObject *exception=NULL;void *args[1];
    if(wl3_max_players()<3 || !wl3_failed_closed())return false;
    wl3_log("identity_assign %s refused: 3P unavailable; restart required",action);
    /* Existing error notification, optional during early UI startup. */
    if(error_class && error_method && runtime_invoke &&
       wl3_static_get(error_class,"_staticInstance",&ui) && ui) {
        args[0]=wl3_string_new("Three-player co-op is unavailable after an initialization error. Restart Wasteland 3 and check WL3MPFix.log.");
        if(args[0])runtime_invoke(error_method,ui,args,&exception);
        if(exception)wl3_log("identity_assign could not display restart-required error notification");
    }
    return true;
}
static const MethodInfo *send_method,*disconnect_method,*get_manager_method;
static const MethodInfo *(*virtual_method)(Il2CppObject *,const MethodInfo *);
static uint32_t manager_root,upstream_root;
static ULONGLONG waiting_since;
static bool hosting;
static wchar_t persistence[MAX_PATH];
typedef struct { uint32_t conn_root; int id; char ref[40],slot[80]; bool hello,assigned; ULONGLONG since; } pending_peer;
static pending_peer pending[8];
typedef struct { int id; uint64_t steam; } steam_peer;
static SRWLOCK steam_lock=SRWLOCK_INIT;
static steam_peer steam_peers[16];
/* Queue immutable wire bytes, not pooled/recycled EventInfo objects. */
typedef struct { uint32_t connection,buffer; int count,channel; const MethodInfo *method; } deferred_packet;
static deferred_packet deferred[64];
static size_t deferred_count,deferred_bytes;
static unsigned session_generation;
static unsigned rejection_generation;
static void *(*start_original)(void *,const MethodInfo *);
static void *(*host_original)(void *,const MethodInfo *);
static void (*connect_original)(void *,void *,const MethodInfo *);
static void (*reference_original)(void *,void *,int16_t,const MethodInfo *);
static bool (*islocal_original)(void *,const MethodInfo *);
static void (*created_original)(void *,void *,const MethodInfo *);
static void (*receive_original)(void *,void *,int,int,const MethodInfo *);
static void (*update_original)(const MethodInfo *);
static void (*dispose_original)(void *,const MethodInfo *);
static void (*stop_original)(void *,const MethodInfo *);
static void (*conn_dispose_original)(void *,const MethodInfo *);
static void (*conn_disconnect_original)(void *,const MethodInfo *);
static void *(*steamadd_original)(void *,uint64_t,int,int,const MethodInfo *);
static void (*steamremove_original)(void *,void *,const MethodInfo *);
static void (*onstart_original)(void *,void *,const MethodInfo *);
static bool ascii(void *string,char *out,size_t cap) {
    int i,n;if(!string || !cap)return false;
    n=F(int,string,0x10);if(n<0 || (size_t)n>=cap)return false;
    for(i=0;i<n;++i) { unsigned short c=F(unsigned short,string,0x14+2*(size_t)i);if(c<32 || c>126)return false;out[i]=(char)c; }
    out[n]=0;return true;
}
static void event_diagnostic(const char *phase,void *event) {
    char ref[80]="<null>",ver[120]="<null>";
    if(!event)return;
    ascii(F(void *,event,0x20),ref,sizeof(ref));ascii(F(void *,event,0x38),ver,sizeof(ver));
    wl3_log("identity_assign %s event=%p ref=%s version=%s event_conn=%p upstream=%p faction=%d",phase,event,ref,ver,F(void *,event,0x10),wl3_gc_target(upstream_root),wl3_local_faction());
}
static bool server(void) { bool active=false;return hosting || (wl3_static_get(server_class,"s_Active",&active) && active); }
static void root_replace(uint32_t *root,void *obj) { uint32_t next=obj?wl3_gc_handle(obj,0):0;if(*root)wl3_gc_free(*root);*root=next; }
static void local_set(int f,const char *ref) {
    void *manager=wl3_gc_target(manager_root);
    if(manager)F(int,manager,0x110)=f;
    wl3_players_set_local(f,ref);
}
static void disconnect(void *conn,const char *why) {
    ++rejection_generation; /* Stop this packet's tail even before StopClient runs. */
    wl3_log("identity_assign disconnect: %s",why);
    if(conn)((void (*)(void *,const MethodInfo *))wl3_method_pointer(disconnect_method))(conn,disconnect_method);
}
static bool send_control(void *conn,const char *text) {
    size_t n=strlen(text);Il2CppArray *a;const MethodInfo *m;
    if(!conn || n>240)return false;
    a=wl3_array_new(byte_class,n+4);if(!a)return false;
    F(uint16_t,a,0x20)=(uint16_t)n;F(uint16_t,a,0x22)=CONTROL_TYPE;
    memcpy((char *)a+0x24,text,n);
    m=virtual_method(conn,send_method);
    if(!m)return false;
    return ((bool (*)(void *,void *,int,int,const MethodInfo *))wl3_method_pointer(m))(conn,a,(int)n+4,0,m);
}
static unsigned roster_mask(void) { return (wl3_player_present(0)?1u:0u)|(wl3_player_present(1)?2u:0u)|(wl3_player_present(232)?4u:0u); }
static void broadcast_roster(void) {
    wl3_player p[3];size_t i,n=wl3_players_snapshot(p,3);char text[40];
    sprintf_s(text,sizeof(text),"WL3I2 R %u",roster_mask());
    for(i=0;i<n;++i)if(p[i].faction && p[i].connection)send_control((void *)p[i].connection,text);
}
static void retire_peer(void *conn,const char *why) {
    size_t i;bool changed=wl3_faction_for_connection(conn)>=0;
    if(!conn)return;
    wl3_players_remove(conn);
    for(i=0;i<WL3_COUNT(pending);++i)if(pending[i].conn_root && wl3_gc_target(pending[i].conn_root)==conn) {
        wl3_log("identity_assign retired conn=%p id=%d reference=%s reason=%s",conn,pending[i].id,pending[i].ref,why);
        wl3_gc_free(pending[i].conn_root);memset(&pending[i],0,sizeof(pending[i]));changed=true;
    }
    if(changed)broadcast_roster();
}
static void reset(void) {
    size_t i;
    for(i=0;i<WL3_COUNT(pending);++i)if(pending[i].conn_root)wl3_gc_free(pending[i].conn_root);
    memset(pending,0,sizeof(pending));
    for(i=0;i<deferred_count;++i) { wl3_gc_free(deferred[i].connection);wl3_gc_free(deferred[i].buffer); }
    deferred_count=0;deferred_bytes=0;++session_generation;waiting_since=0;root_replace(&upstream_root,NULL);
}
static pending_peer *peer(void *conn,bool create) {
    size_t i;pending_peer *free_slot=NULL;
    for(i=0;i<WL3_COUNT(pending);++i) {
        if(pending[i].conn_root && wl3_gc_target(pending[i].conn_root)==conn)return &pending[i];
        if(!pending[i].conn_root)free_slot=&pending[i];
    }
    if(!create || !free_slot)return NULL;
    free_slot->conn_root=wl3_gc_handle(conn,0);if(!free_slot->conn_root)return NULL;
    free_slot->id=F(int,conn,0x60);free_slot->since=GetTickCount64();return free_slot;
}
static uint64_t steam_id(int id) {
    uint64_t result=0;size_t i;
    AcquireSRWLockShared(&steam_lock);
    for(i=0;i<WL3_COUNT(steam_peers);++i)if(steam_peers[i].id==id && steam_peers[i].steam)result=steam_peers[i].steam;
    ReleaseSRWLockShared(&steam_lock);return result;
}
static void try_assign(pending_peer *p) {
    char key[80],message[128],fingerprint[9];uint64_t steam;int f;void *conn;
    if(!p || !p->hello || !p->ref[0])return;
    conn=wl3_gc_target(p->conn_root);if(!conn)return;
    steam=steam_id(p->id);
    if(wl3_settings()->debug_hooks && p->slot[0])sprintf_s(key,sizeof(key),"debug:%s",p->slot);
    else if(steam)sprintf_s(key,sizeof(key),"steam:%llu",(unsigned long long)steam);
    else sprintf_s(key,sizeof(key),"direct:%d",p->id);
    f=wl3_players_assign(key,p->ref,conn,p->id);
    if(f<0) { wl3_log("identity_assign rejected conn=%p id=%d key=%s reference=%s existing_id_faction=%d",conn,p->id,key,p->ref,wl3_faction_for_connection_id(p->id));retire_peer(conn,"assignment rejected");disconnect(conn,"duplicate identity or no free faction");return; }
    p->assigned=true;
    wl3_protocol_fingerprint_text(fingerprint);
    sprintf_s(message,sizeof(message),"WL3I2 A %s %s %d %s %u",WL3_PROTOCOL_EPOCH,fingerprint,f,p->ref,roster_mask());
    if(!send_control(conn,message)) { retire_peer(conn,"send failure");disconnect(conn,"assignment send failed");return; }
    if(!wl3_players_save(persistence))wl3_log("identity_assign persistent mapping write failed");
    wl3_log("identity_assign bound connection=%d reference=%s faction=%d key=%s",p->id,p->ref,f,key);
    broadcast_roster();
}
static bool apply_roster(unsigned mask) {
    int factions[3]={mask&1?0:-1,mask&2?1:-1,mask&4?232:-1};
    return mask<=7 && (mask&1) && wl3_players_roster(factions);
}
static void replay(void) {
    unsigned generation=session_generation;
    while(deferred_count && generation==session_generation) {
        deferred_packet d=deferred[0];void *conn=wl3_gc_target(d.connection),*buffer=wl3_gc_target(d.buffer);
        --deferred_count;deferred_bytes-=(size_t)d.count;
        memmove(deferred,deferred+1,deferred_count*sizeof(deferred[0]));
        if(conn==wl3_gc_target(upstream_root) && buffer)receive_original(conn,buffer,d.count,d.channel,d.method);
        wl3_gc_free(d.connection);wl3_gc_free(d.buffer);
    }
}
static void deliver(void *conn,void *buffer,int count,int channel,const MethodInfo *method) {
    if(!server() && conn==wl3_gc_target(upstream_root) && wl3_local_faction()==-1) {
        deferred_packet d={0};Il2CppArray *copy;
        if(count<0 || deferred_count==WL3_COUNT(deferred) || (size_t)count>1024*1024-deferred_bytes) { disconnect(conn,"pending packet queue overflow");return; }
        copy=wl3_array_new(byte_class,(size_t)count);
        if(!copy) { disconnect(conn,"pending packet allocation failed");return; }
        memcpy((char *)copy+0x20,(char *)buffer+0x20,(size_t)count);
        d.connection=wl3_gc_handle(conn,0);d.buffer=wl3_gc_handle((Il2CppObject *)copy,0);
        if(!d.connection || !d.buffer) { if(d.connection)wl3_gc_free(d.connection);if(d.buffer)wl3_gc_free(d.buffer);disconnect(conn,"pending packet rooting failed");return; }
        d.count=count;d.channel=channel;d.method=method;
        deferred[deferred_count++]=d;deferred_bytes+=(size_t)count;
        wl3_debug("identity_assign queued wire packet conn=%p bytes=%d queued=%zu",conn,count,deferred_count);
        return;
    }
    receive_original(conn,buffer,count,channel,method);
}
static void control(void *conn,const unsigned char *payload,size_t n) {
    char text[241],slot[80],ref[40],epoch[24],fingerprint[24],extra;unsigned mask;int f;pending_peer *p;
    if(n==0 || n>=sizeof(text) || memchr(payload,0,n)) { disconnect(conn,"invalid control frame");return; }
    memcpy(text,payload,n);text[n]=0;
    if(wl3_failed_closed()) { disconnect(conn,"3P unavailable after runtime failure; restart required");return; }
    if(server()) {
        if(sscanf_s(text,"WL3I2 H %23s %23s %79s %c",epoch,(unsigned)sizeof(epoch),fingerprint,(unsigned)sizeof(fingerprint),slot,(unsigned)sizeof(slot),&extra,1)!=3 || !wl3_protocol_matches(epoch,fingerprint)) {
            disconnect(conn,"protocol mismatch: identity epoch/schema fingerprint; install matching builds");return;
        }
        if(strcmp(slot,"-") && strcmp(slot,"guest-a") && strcmp(slot,"guest-b")) { disconnect(conn,"invalid debug slot");return; }
        p=peer(conn,true);if(!p) { disconnect(conn,"pending identity capacity");return; }
        if(p->hello && strcmp(p->slot,strcmp(slot,"-")?slot:"")) { disconnect(conn,"debug identity changed");return; }
        p->hello=true;if(strcmp(slot,"-"))strcpy_s(p->slot,sizeof(p->slot),slot);
        try_assign(p);return;
    }
    if(conn!=wl3_gc_target(upstream_root)) {
        wl3_log("identity_assign unbound received=%p upstream=%p type=%.7s",conn,wl3_gc_target(upstream_root),text);
        if(upstream_root)disconnect(conn,"control frame from unbound server");
        return; /* Already disconnected: stale tail packet is not a new peer. */
    }
    if(sscanf_s(text,"WL3I2 A %23s %23s %d %39s %u %c",epoch,(unsigned)sizeof(epoch),fingerprint,(unsigned)sizeof(fingerprint),&f,ref,(unsigned)sizeof(ref),&mask,&extra,1)==5) {
        if(!wl3_protocol_matches(epoch,fingerprint)) { disconnect(conn,"protocol mismatch: host epoch/schema fingerprint; queued traffic not replayed");return; }
        if(!wl3_is_guest_faction(f) || strncmp(ref,"_lid",4) || !apply_roster(mask) || !(mask&(f==1?2u:4u))) { disconnect(conn,"invalid host assignment");return; }
        if(wl3_local_faction()!=-1 && (wl3_local_faction()!=f || !wl3_local_reference_matches(ref))) { disconnect(conn,"conflicting host assignment");return; }
        local_set(f,ref);waiting_since=0;
        wl3_log("identity_assign received reference=%s faction=%d; releasing %zu wire packets",ref,f,deferred_count);
        replay();return;
    }
    if(sscanf_s(text,"WL3I2 R %u %c",&mask,&extra,1)==1 && wl3_local_faction()!=-1 && apply_roster(mask))return;
    disconnect(conn,"protocol mismatch or invalid host control frame");
}
static void receive_detour(void *conn,void *buffer,int count,int channel,const MethodInfo *m) {
    size_t at=0,total,begin;bool special=false;unsigned generation=session_generation,rejections=rejection_generation;
    if(!wl3_feature_active(&identity_assign) || !buffer || count<4 || (size_t)count>F(size_t,buffer,0x18)) { receive_original(conn,buffer,count,channel,m);return; }
    total=(size_t)count;
    while(at+4<=total) {
        size_t n=F(uint16_t,buffer,0x20+at);
        if(n>total-at-4) { receive_original(conn,buffer,count,channel,m);return; }
        if(F(uint16_t,buffer,0x22+at)==CONTROL_TYPE)special=true;
        at+=4+n;
    }
    if(at!=total || !special) { deliver(conn,buffer,count,channel,m);return; }
    at=0;
    while(at<total) {
        size_t n=F(uint16_t,buffer,0x20+at);
        if(F(uint16_t,buffer,0x22+at)==CONTROL_TYPE) {
            if(channel!=0) { disconnect(conn,"identity on unreliable channel");return; }
            control(conn,(unsigned char *)buffer+0x24+at,n);at+=n+4;
        } else {
            Il2CppArray *copy;begin=at;
            do { at+=4+F(uint16_t,buffer,0x20+at); }while(at<total && F(uint16_t,buffer,0x22+at)!=CONTROL_TYPE);
            copy=wl3_array_new(byte_class,at-begin);if(!copy) { disconnect(conn,"receive buffer allocation failed");return; }
            memcpy((char *)copy+0x20,(char *)buffer+0x20+begin,at-begin);
            deliver(conn,copy,(int)(at-begin),channel,m);
        }
        if(generation!=session_generation || rejections!=rejection_generation)return; /* Invalidated packet. */
    }
}
static int pending_getter(void *self,const MethodInfo *m) {
    if(wl3_feature_active(&identity_assign))return -1;
    return ((int (*)(void *,const MethodInfo *))wl3_rva(0x81f1f0))(self,m);
}
static void *start_detour(void *self,const MethodInfo *m) {
    if(unavailable("StartClient"))return NULL;
    if(wl3_feature_active(&identity_assign)) { reset();hosting=false;wl3_players_begin(false);root_replace(&manager_root,self);local_set(-1,NULL); }
    return start_original(self,m);
}
static void *host_detour(void *self,const MethodInfo *m) {
    void *result;
    if(unavailable("StartHost"))return NULL;
    if(wl3_feature_active(&identity_assign)) {
        AcquireSRWLockExclusive(&steam_lock);memset(steam_peers,0,sizeof(steam_peers));ReleaseSRWLockExclusive(&steam_lock);
        reset();hosting=true;wl3_players_begin(true);root_replace(&manager_root,self);local_set(0,NULL);
        if(!wl3_players_load(persistence))wl3_log("identity_assign no valid persisted mapping; using available slots");
    }
    result=host_original(self,m);
    if(!result && wl3_feature_active(&identity_assign)) { hosting=false;wl3_players_begin(false); }
    return result;
}
static void onstart_detour(void *self,void *client,const MethodInfo *m) {
    if(wl3_feature_active(&identity_assign)) { root_replace(&manager_root,self);if(!server())local_set(-1,NULL); }
    onstart_original(self,client,m);
}
static void connect_detour(void *self,void *conn,const MethodInfo *m) {
    if(wl3_max_players()>=3 && wl3_failed_closed()) {disconnect(conn,"3P connection refused: runtime failure; restart required");return;}
    if(wl3_feature_active(&identity_assign) && !server()) {
        char message[120],fingerprint[9];const char *slot=wl3_debug_player_slot();
        root_replace(&manager_root,self);root_replace(&upstream_root,conn);waiting_since=GetTickCount64();
        wl3_protocol_fingerprint_text(fingerprint);
        sprintf_s(message,sizeof(message),"WL3I2 H %s %s %s",WL3_PROTOCOL_EPOCH,fingerprint,slot[0]?slot:"-");
        if(!send_control(conn,message)) { disconnect(conn,"HELLO send failed");return; }
    }
    connect_original(self,conn,m);
}
static void reference_detour(void *self,void *conn,int16_t id,const MethodInfo *m) {
    reference_original(self,conn,id,m);
    if(wl3_feature_active(&identity_assign) && server() && conn && id==-1) {
        char ref[40];pending_peer *p;
        if(!ascii(F(void *,self,0x18),ref,sizeof(ref))) { disconnect(conn,"invalid generated reference");return; }
        if(F(int,conn,0x60)==0) { wl3_players_assign("host",ref,conn,0);local_set(0,ref);return; }
        p=peer(conn,true);if(!p) { disconnect(conn,"identity capacity");return; }
        strcpy_s(p->ref,sizeof(p->ref),ref);try_assign(p);
    }
}
static bool islocal_detour(void *self,const MethodInfo *m) {
    char ref[40];
    if(!wl3_feature_active(&identity_assign))return islocal_original(self,m);
    if(!self)return false;
    if(server())return F(bool,self,0x32);
    return ascii(F(void *,self,0x18),ref,sizeof(ref)) && wl3_local_reference_matches(ref);
}
static void created_detour(void *self,void *event,const MethodInfo *m) {
    if(wl3_feature_active(&identity_assign))event_diagnostic("reference event",event);
    if(wl3_feature_active(&identity_assign) && !server() && wl3_local_faction()==-1) {
        disconnect(wl3_gc_target(upstream_root),"reference event bypassed pending wire gate");return;
    }
    created_original(self,event,m);
}
static void update_detour(const MethodInfo *m) {
    update_original(m);
    wl3_identity_rejoin_tick();
    if(wl3_feature_active(&identity_assign)) {
        size_t i;ULONGLONG now=GetTickCount64();
        if(waiting_since && now-waiting_since>TIMEOUT_MS) { waiting_since=0;disconnect(wl3_gc_target(upstream_root),"assignment timeout (20 seconds)"); }
        if(server())for(i=0;i<WL3_COUNT(pending);++i)if(pending[i].conn_root && !pending[i].assigned && now-pending[i].since>TIMEOUT_MS) {
            void *conn=wl3_gc_target(pending[i].conn_root);
            retire_peer(conn,"handshake timeout");disconnect(conn,"HELLO/reference timeout (20 seconds)");
        }
    }
}
static void dispose_detour(void *self,const MethodInfo *m) {
    if(wl3_feature_active(&identity_assign) && self && server()) {
        void *conn=F(void *,self,0x28);if(conn)retire_peer(conn,"PlayerReference.Dispose");
    }
    dispose_original(self,m);
}
static void conn_dispose_detour(void *conn,const MethodInfo *m) {
    if(wl3_feature_active(&identity_assign))retire_peer(conn,"NetworkConnection.Dispose");
    conn_dispose_original(conn,m);
}
static void conn_disconnect_detour(void *conn,const MethodInfo *m) {
    if(wl3_feature_active(&identity_assign))retire_peer(conn,"NetworkConnection.Disconnect");
    conn_disconnect_original(conn,m);
}
static void stop_detour(void *self,const MethodInfo *m) {
    if(wl3_feature_active(&identity_assign))wl3_log("identity_assign OnStopClient upstream=%p faction=%d",wl3_gc_target(upstream_root),wl3_local_faction());
    if(wl3_feature_active(&identity_assign)) {
        wl3_identity_rejoin_disconnected();reset();
        /* t19: the session's transport-id -> Steam-id table ends with the session too. */
        if(hosting) {AcquireSRWLockExclusive(&steam_lock);memset(steam_peers,0,sizeof(steam_peers));ReleaseSRWLockExclusive(&steam_lock);}
        hosting=false;wl3_players_begin(false);local_set(-1,NULL);
    }
    stop_original(self,m);
}
/* t19-lobby-rehost: read-only snapshot for the local-test rehost probe. Main thread. */
void wl3_identity_assign_debug(int *hosting_out,int *pending_out,int *deferred_out,int *steam_out,unsigned *generation_out,int *upstream_out) {
    size_t i;int pending_count=0,steam_count=0;
    for(i=0;i<WL3_COUNT(pending);++i)if(pending[i].conn_root)++pending_count;
    AcquireSRWLockShared(&steam_lock);
    for(i=0;i<WL3_COUNT(steam_peers);++i)if(steam_peers[i].steam)++steam_count;
    ReleaseSRWLockShared(&steam_lock);
    if(hosting_out)*hosting_out=hosting;
    if(pending_out)*pending_out=pending_count;
    if(deferred_out)*deferred_out=(int)deferred_count;
    if(steam_out)*steam_out=steam_count;
    if(generation_out)*generation_out=session_generation;
    if(upstream_out)*upstream_out=upstream_root!=0;
}
static void *steamadd_detour(void *self,uint64_t steam,int id,int state,const MethodInfo *m) {
    void *result=steamadd_original(self,steam,id,state,m);
    if(wl3_feature_active(&identity_assign)) {
        size_t i,chosen=WL3_COUNT(steam_peers);AcquireSRWLockExclusive(&steam_lock);
        for(i=0;i<WL3_COUNT(steam_peers);++i)if(steam_peers[i].steam && steam_peers[i].id==id) { chosen=i;break; }
        if(chosen==WL3_COUNT(steam_peers))for(i=0;i<WL3_COUNT(steam_peers);++i)if(!steam_peers[i].steam) { chosen=i;break; }
        if(chosen<WL3_COUNT(steam_peers)) { steam_peers[chosen].id=id;steam_peers[chosen].steam=steam; }
        ReleaseSRWLockExclusive(&steam_lock);
    }
    return result;
}
static void steamremove_detour(void *self,void *client,const MethodInfo *m) {
    if(wl3_feature_active(&identity_assign) && client) {
        size_t i;int id=F(int,client,0x1c);AcquireSRWLockExclusive(&steam_lock);
        for(i=0;i<WL3_COUNT(steam_peers);++i)if(steam_peers[i].id==id)steam_peers[i].steam=0;
        ReleaseSRWLockExclusive(&steam_lock);
    }
    steamremove_original(self,client,m);
}
static const wl3_offset_check offsets[]={
    {"","WastelandNetworkManager","localFaction",0x110},
    {"UnityEngine.Networking","NetworkConnection","connectionId",0x60},
    {"InXile.WL3","PlayerReference","UniqueId",0x18},
    {"InXile.WL3","PlayerReference","IsServerPlayer",0x32},
    {"InXile.WL3","PlayerReference","NetworkConnectionToClient",0x28},
    {"InXile.P2P.P2PSteam","SteamClient","connectionID",0x1c}
    ,{"","GlobalEventInfo_LobbyPlayerReferenceCreated","UniqueId",0x20}
    ,{"","GlobalEventInfo_LobbyPlayerReferenceCreated","lobbyGameVer",0x38}
    ,{"InXile.Events.Private","NetworkEventInfoBase","NetworkConnection",0x10}
};
static int post(void) {
    DWORD n;
    byte_class=wl3_class("System","Byte");server_class=wl3_class("UnityEngine.Networking","NetworkServer");
    send_method=wl3_method(wl3_class("UnityEngine.Networking","NetworkConnection"),"SendBytes",3);
    disconnect_method=wl3_method(wl3_class("UnityEngine.Networking","NetworkConnection"),"Disconnect",0);
    get_manager_method=wl3_method(wl3_class("","WastelandNetworkManager"),"GetInstance",0);
    virtual_method=(const MethodInfo *(*)(Il2CppObject *,const MethodInfo *))wl3_il2cpp_export("il2cpp_object_get_virtual_method");
    n=GetModuleFileNameW(NULL,persistence,MAX_PATH);while(n && persistence[n-1]!=L'\\')--n;
    persistence[n]=0;wcscat_s(persistence,MAX_PATH,L"WL3MPFix.players.ini");wl3_local_path(persistence,L"WL3MPFix.players.ini");
    wl3_players_configure();
    error_class=wl3_class("InXile.UI","UIManager");
    error_method=wl3_method(error_class,"ShowErrorMessage",1);
    runtime_invoke=(Il2CppObject *(*)(const MethodInfo *,void *,void **,Il2CppObject **))wl3_il2cpp_export("il2cpp_runtime_invoke");
    {char fingerprint[9];wl3_protocol_fingerprint_text(fingerprint);wl3_log("identity_assign protocol epoch=%s fingerprint=%s",WL3_PROTOCOL_EPOCH,fingerprint);}
    return byte_class && server_class && send_method && disconnect_method && get_manager_method && virtual_method;
}
/* Generated exact hook declarations follow. */
/* 0xeda270 push rbx; sub rsp, 0x20 */
static const unsigned char start_bytes[]={0x40,0x53,0x48,0x83,0xec,0x20,0x80,0x3d,0xb3,0x91,0xd0,0x02,0x00,0x48,0x8b,0xd9};
/* 0xeda320 push rbx; sub rsp, 0x20 */
static const unsigned char host_bytes[]={0x40,0x53,0x48,0x83,0xec,0x20,0x80,0x3d,0x02,0x91,0xd0,0x02,0x00,0x48,0x8b,0xd9};
/* 0xed9710 mov qword ptr [rsp + 8], rbx */
static const unsigned char onstart_bytes[]={0x48,0x89,0x5c,0x24,0x08,0x48,0x89,0x74,0x24,0x10,0x57,0x48,0x83,0xec,0x20,0x80,0x3d,0x0b,0x9d,0xd0,0x02,0x00};
/* 0xed8640 mov qword ptr [rsp + 0x10], rsi */
static const unsigned char connect_bytes[]={0x48,0x89,0x74,0x24,0x10,0x57,0x48,0x83,0xec,0x20,0x80,0x3d,0xe2,0xad,0xd0,0x02,0x00};
/* 0xfa6c90 mov qword ptr [rsp + 8], rbx */
static const unsigned char reference_bytes[]={0x48,0x89,0x5c,0x24,0x08,0x48,0x89,0x6c,0x24,0x10,0x48,0x89,0x74,0x24,0x18,0x57,0x48,0x83,0xec,0x20,0x80,0x3d,0x6b,0xcf,0xc3,0x02,0x00};
/* 0xfa6e10 push rbx; sub rsp, 0x20 */
static const unsigned char islocal_bytes[]={0x40,0x53,0x48,0x83,0xec,0x20,0x80,0x3d,0xfc,0xcd,0xc3,0x02,0x00,0x48,0x8b,0xd9};
/* 0xf96980 mov qword ptr [rsp + 0x18], rbp */
static const unsigned char created_bytes[]={0x48,0x89,0x6c,0x24,0x18,0x57,0x48,0x83,0xec,0x20,0x80,0x3d,0x9a,0xd1,0xc4,0x02,0x00};
/* 0x1d68ef0 mov qword ptr [rsp + 8], rbx */
static const unsigned char receive_bytes[]={0x48,0x89,0x5c,0x24,0x08,0x48,0x89,0x6c,0x24,0x10,0x48,0x89,0x74,0x24,0x18,0x48,0x89,0x7c,0x24,0x20,0x41,0x56,0x48,0x83,0xec,0x30,0x80,0x3d,0x4d,0x5a,0xe8,0x01,0x00};
/* 0x1d665e0 push rbx; sub rsp, 0x20 */
static const unsigned char update_bytes[]={0x40,0x53,0x48,0x83,0xec,0x20,0x80,0x3d,0x5f,0x83,0xe8,0x01,0x00,0x75,0x12,0x8b,0x0d,0x2b,0x22,0x78,0x01};
/* 0xfa6690 push rbx; sub rsp, 0x20 */
static const unsigned char dispose_bytes[]={0x40,0x53,0x48,0x83,0xec,0x20,0x80,0x3d,0x7b,0xd5,0xc3,0x02,0x00,0x48,0x8b,0xd9};
/* 0x1d68a50 push rbx; sub rsp, 0x20 */
static const unsigned char conn_dispose_bytes[]={0x40,0x53,0x48,0x83,0xec,0x20,0x80,0x3d,0xf4,0x5e,0xe8,0x01,0x00,0x48,0x8b,0xd9};
/* 0x1d685d0 push rbx; sub rsp, 0x30 */
static const unsigned char conn_disconnect_bytes[]={0x40,0x53,0x48,0x83,0xec,0x30,0x80,0x3d,0x77,0x63,0xe8,0x01,0x00,0x48,0x8b,0xd9};
/* 0xed9950 push rbx; sub rsp, 0x20 */
static const unsigned char stop_bytes[]={0x40,0x53,0x48,0x83,0xec,0x20,0x80,0x3d,0xd5,0x9a,0xd0,0x02,0x00,0x48,0x8b,0xd9};
/* 0x10d32d0 mov qword ptr [rsp + 8], rbx */
static const unsigned char steamadd_bytes[]={0x48,0x89,0x5c,0x24,0x08,0x48,0x89,0x6c,0x24,0x10,0x48,0x89,0x74,0x24,0x18,0x57,0x41,0x56,0x41,0x57,0x48,0x83,0xec,0x20,0x80,0x3d,0x7e,0x14,0xb1,0x02,0x00};
/* 0x10d3530 mov qword ptr [rsp + 8], rbx */
static const unsigned char steamremove_bytes[]={0x48,0x89,0x5c,0x24,0x08,0x57,0x48,0x83,0xec,0x20,0x80,0x3d,0x2d,0x12,0xb1,0x02,0x00};
static const wl3_hook hooks[]={
{{"start",0xEDA270,start_bytes,NULL,sizeof(start_bytes),NULL,0},6,(void *)start_detour,&start_original},
{{"host",0xEDA320,host_bytes,NULL,sizeof(host_bytes),NULL,0},6,(void *)host_detour,&host_original},
{{"onstart",0xED9710,onstart_bytes,NULL,sizeof(onstart_bytes),NULL,0},5,(void *)onstart_detour,&onstart_original},
{{"connect",0xED8640,connect_bytes,NULL,sizeof(connect_bytes),NULL,0},5,(void *)connect_detour,&connect_original},
{{"reference",0xFA6C90,reference_bytes,NULL,sizeof(reference_bytes),NULL,0},5,(void *)reference_detour,&reference_original},
{{"islocal",0xFA6E10,islocal_bytes,NULL,sizeof(islocal_bytes),NULL,0},6,(void *)islocal_detour,&islocal_original},
{{"created",0xF96980,created_bytes,NULL,sizeof(created_bytes),NULL,0},5,(void *)created_detour,&created_original},
{{"receive",0x1D68EF0,receive_bytes,NULL,sizeof(receive_bytes),NULL,0},5,(void *)receive_detour,&receive_original},
{{"update",0x1D665E0,update_bytes,NULL,sizeof(update_bytes),NULL,0},6,(void *)update_detour,&update_original},
{{"dispose",0xFA6690,dispose_bytes,NULL,sizeof(dispose_bytes),NULL,0},6,(void *)dispose_detour,&dispose_original},
{{"conn_dispose",0x1D68A50,conn_dispose_bytes,NULL,sizeof(conn_dispose_bytes),NULL,0},6,(void *)conn_dispose_detour,&conn_dispose_original},
{{"conn_disconnect",0x1D685D0,conn_disconnect_bytes,NULL,sizeof(conn_disconnect_bytes),NULL,0},6,(void *)conn_disconnect_detour,&conn_disconnect_original},
{{"stop",0xED9950,stop_bytes,NULL,sizeof(stop_bytes),NULL,0},6,(void *)stop_detour,&stop_original},
{{"steamadd",0x10D32D0,steamadd_bytes,NULL,sizeof(steamadd_bytes),NULL,0},5,(void *)steamadd_detour,&steamadd_original},
{{"steamremove",0x10D3530,steamremove_bytes,NULL,sizeof(steamremove_bytes),NULL,0},5,(void *)steamremove_detour,&steamremove_original}
};
static const unsigned char pending_bytes[]={0xe8,0x0b,0x4f,0x94,0xff,0x4c,0x8b,0x83,0x58,0x01,0x00,0x00,0x89,0x83,0x10,0x01,0x00,0x00};
static const wl3_fixup pending_fix[]={{1,5,WL3_REL32}};
static const wl3_patch patches[]={{{"StartClient pending faction",0xeda2e0,pending_bytes,NULL,sizeof(pending_bytes),pending_fix,1},0,5,WL3_CALL,NULL,0,(void *)pending_getter}};
static wl3_feature identity_assign={"identity_assign",WL3_REQUIRES_3P|WL3_MANDATORY,patches,WL3_COUNT(patches),hooks,WL3_COUNT(hooks),offsets,WL3_COUNT(offsets),post,deps,WL3_COUNT(deps),0,0};
WL3_REGISTER(identity_assign);
