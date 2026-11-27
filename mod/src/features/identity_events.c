/* t17: preserve scene-object events until the returning peer has its scene.
 * Evidence: t17-exceptions_{activation,serial}.c. Interpose only the existing
 * BroadcastGlobalEvent SendToAll call, AFTER native server filters. No receive
 * hook and no new wire format. Never retain pooled events or scene objects. */
#include "identity_events.h"
#include "ui_api.h"
#include <string.h>
#define F(t,o,n) (*(t *)((char *)(o)+(n)))
static wl3_feature identity_events;
static Il2CppClass *writer_class,*server_class;
typedef struct {const char *ns,*name;DWORD transfer_rva;Il2CppClass *klass;bool transient;} event_type;
static event_type event_types[]={
#include "identity_event_types.inc"
};
static const MethodInfo *writer_ctor,*start_message,*finish_message,*to_array;
static const MethodInfo *serialize,*connections_m,*send_m,*send_bytes_m;
static const MethodInfo *(*virtual_method)(void *,const MethodInfo *);
static uint32_t peer_root;
static int peer_id;
static bool fault;
static ULONGLONG started;
typedef struct {size_t length,kind;unsigned char bytes[4096];} pending_frame;
static pending_frame pending[1024];
static size_t pending_count;
static void *connections(void) {return wl3_ui_invoke(connections_m,NULL,NULL);}
static bool live_peer(void *peer) {
    void *all=connections();int i;
    if(!peer || F(int,peer,0x60)!=peer_id)return false;
    for(i=0;i<wl3_ui_count(all);++i)if(wl3_ui_item(all,i)==peer)return true;
    return false;
}
bool wl3_rejoin_events_begin(void *peer) {
    if(!wl3_feature_active(&identity_events) || peer_root || !peer)return false;
    peer_root=wl3_gc_handle(peer,0);peer_id=F(int,peer,0x60);
    pending_count=0;fault=false;started=GetTickCount64();
    return peer_root!=0;
}
bool wl3_rejoin_events_healthy(void) {return !fault && (!peer_root || GetTickCount64()-started<=180000);}
bool wl3_rejoin_events_finish(bool commit) {
    size_t i;bool ok=wl3_rejoin_events_healthy();void *peer=wl3_gc_target(peer_root);ULONGLONG replay_start=GetTickCount64();
    if(commit && peer_root) {
        if(!live_peer(peer) || !wl3_is_guest_faction(wl3_faction_for_connection(peer)))ok=false;
        for(i=0;ok && i<pending_count;++i) {
            Il2CppArray *bytes=wl3_array_new(wl3_class("System","Byte"),pending[i].length);
            void *result=NULL,*args[3];int size=(int)pending[i].length,channel=0;
            const MethodInfo *m=virtual_method(peer,send_bytes_m);
            if(!bytes || !m || GetTickCount64()-replay_start>250) {ok=false;break;}
            memcpy((char *)bytes+0x20,pending[i].bytes,pending[i].length);
            args[0]=bytes;args[1]=&size;args[2]=&channel;
            ok=wl3_ui_invoke_checked(m,peer,args,&result) && result && *(bool *)wl3_ui_unbox(result);
            wl3_log("identity_events replay type=%s index=%zu bytes=%d sent=%d",event_types[pending[i].kind].name,i,size,ok);
        }
    }
    if(commit && GetTickCount64()-replay_start>250)ok=false; /* Include the final synchronous SendBytes. */
    if(pending_count)wl3_log("identity_events %s count=%zu ok=%d elapsed_ms=%llu",commit?"commit":"abort",pending_count,ok,GetTickCount64()-replay_start);
    pending_count=0;if(peer_root)wl3_gc_free(peer_root);peer_root=0;fault=false;
    return ok;
}
static bool retain(int16_t type,void *transport,size_t kind) {
    void *writer=wl3_object_new(writer_class),*array=NULL,*args[1];uint32_t root;
    size_t length;bool ok=false;
    if(!writer || pending_count==WL3_COUNT(pending) || !wl3_rejoin_events_healthy())return false;
    root=wl3_gc_handle(writer,0);if(!root)return false;
    args[0]=&type;
    if(!wl3_ui_invoke_checked(writer_ctor,writer,NULL,NULL) ||
       !wl3_ui_invoke_checked(start_message,writer,args,NULL))goto done;
    args[0]=writer;
    if(!wl3_ui_invoke_checked(serialize,transport,args,NULL) ||
       !wl3_ui_invoke_checked(finish_message,writer,NULL,NULL) ||
       !wl3_ui_invoke_checked(to_array,writer,NULL,&array) || !array)goto done;
    length=F(size_t,array,0x18);
    if(length<4 || length>sizeof(pending[0].bytes))goto done;
    pending[pending_count].length=length;pending[pending_count].kind=kind;
    memcpy(pending[pending_count].bytes,(char *)array+0x20,length);++pending_count;
    wl3_log("identity_events deferred type=%s peer=%d count=%zu bytes=%zu",event_types[kind].name,peer_id,pending_count,length);
    if(!strcmp(event_types[kind].name,"GlobalEventInfo_GameObjectChangeActivationState")) {
     void *event=F(void *,transport,0x20),*target=F(void *,event,0x28);char name[256];
     wl3_ui_utf8(wl3_ui_call(target,"get_name",0,NULL),name,sizeof(name));
     wl3_log("identity_events deferred activation peer=%d count=%zu bytes=%zu target=%s active=%d",peer_id,pending_count,length,name,F(bool,event,0x20));}
    ok=true;
done:
    wl3_gc_free(root);return ok;
}
static bool send_all(int16_t type,void *transport,const MethodInfo *method) {
    typedef bool (*native_fn)(int16_t,void *,const MethodInfo *);
    void *event=transport?F(void *,transport,0x20):NULL,*all,*peer;int i;
    bool ok=true;uint32_t all_root;size_t kind;
    for(kind=0;event && kind<WL3_COUNT(event_types);++kind)if(*(Il2CppClass **)event==event_types[kind].klass)break;
    if(!peer_root || !wl3_feature_active(&identity_events) || type!=0x2c1a ||
       !event || kind==WL3_COUNT(event_types))
        return ((native_fn)wl3_rva(0x1F79EC0))(type,transport,method);
    peer=wl3_gc_target(peer_root);
    if(event_types[kind].transient)
        wl3_log("identity_events omitted joining-peer cosmetic type=%s peer=%d",event_types[kind].name,peer_id);
    else if(!retain(type,transport,kind)) {fault=true;wl3_log("identity_events queue failed; rejoin will abort");}
    all=connections();all_root=wl3_gc_handle(all,0);if(!all_root){fault=true;return false;}
    /* Same native connection list, order and virtual Send as SendToAll. The
     * host's local connection still publishes normally and runs callbacks. */
    for(i=0;i<wl3_ui_count(all);++i) {
        void *conn=wl3_ui_item(all,i),*result=NULL,*args[2];const MethodInfo *m;
        if(!conn || conn==peer)continue;
        m=virtual_method(conn,send_m);args[0]=&type;args[1]=transport;
        if(!m || !wl3_ui_invoke_checked(m,conn,args,&result) || !result || !*(bool *)wl3_ui_unbox(result))ok=false;
    }
    wl3_gc_free(all_root);return ok;
}
static int post(void) {
    Il2CppClass *conn=wl3_class("UnityEngine.Networking","NetworkConnection");
    size_t i;
    for(i=0;i<WL3_COUNT(event_types);++i) {
        event_type *t=&event_types[i];const MethodInfo *m;
        t->klass=wl3_class(t->ns,t->name);m=wl3_method(t->klass,"Transfer",1);
        if(!t->klass || !m || wl3_method_pointer(m)!=wl3_rva(t->transfer_rva)) {
            wl3_log("identity_events inventory mismatch: %s.Transfer; refusing partial policy",t->name);return 0;
        }
    }
    writer_class=wl3_class("UnityEngine.Networking","NetworkWriter");
    server_class=wl3_class("UnityEngine.Networking","NetworkServer");
    writer_ctor=wl3_method(writer_class,".ctor",0);start_message=wl3_method(writer_class,"StartMessage",1);
    finish_message=wl3_method(writer_class,"FinishMessage",0);to_array=wl3_method(writer_class,"ToArray",0);
    serialize=wl3_method(wl3_class("InXile.Events.Private","NetworkEventInfoTransport"),"Serialize",1);
    connections_m=wl3_method(server_class,"get_connections",0);
    send_m=wl3_method(conn,"Send",2);send_bytes_m=wl3_method(conn,"SendBytes",3);
    virtual_method=(const MethodInfo *(*)(void *,const MethodInfo *))wl3_il2cpp_export("il2cpp_object_get_virtual_method");
    return writer_ctor && start_message && finish_message && to_array && serialize &&
        wl3_method_pointer(serialize)==wl3_rva(0xD826A0) && connections_m && send_m && send_bytes_m && virtual_method;
}
static const unsigned char original[]={0xe8,0x18,0x72,0x21,0x01,0x48,0x8b,0x6c,0x24,0x30,0x48,0x8b,0x7c,0x24,0x40};
static const wl3_fixup fixups[]={{1,5,WL3_REL32}};
static const wl3_patch patches[]={{{"rejoin activation broadcast",0xD62CA3,original,NULL,sizeof(original),fixups,WL3_COUNT(fixups)},0,5,WL3_CALL,NULL,0,(void *)send_all}};
static const wl3_offset_check offsets[]={
    {"InXile.Events.Private","NetworkEventInfoTransport","NetworkEventInfo",0x20},
    {"","GlobalEventInfo_GameObjectChangeActivationState","Active",0x20},
    {"","GlobalEventInfo_GameObjectChangeActivationState","Target",0x28},
    {"UnityEngine.Networking","NetworkConnection","connectionId",0x60}
};
static const char *const deps[]={"identity_assign","ui_api"};
static wl3_feature identity_events={"identity_events",WL3_REQUIRES_3P|WL3_MANDATORY,patches,WL3_COUNT(patches),NULL,0,offsets,WL3_COUNT(offsets),post,deps,WL3_COUNT(deps),0,0};
WL3_REGISTER(identity_events);
