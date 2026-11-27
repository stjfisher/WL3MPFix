/* Sole post-identity UNET dispatcher. Original evidence: t03-lobby_fix1_wire.c,
 * t03-lobby_fix1_ctor.c and fix1-wire-disasm.txt (TransportReceive tail call).
 * The hook is a feature of its own (flags 0) so packet_isolate runs where the registry
 * is off: MaxPlayers=2 and a three-player fallback. */
#include "../game/fields.h"
#include "../game/netmsg.h"
#include "../game/players.h"
#include "packet_isolate.h"
#include <string.h>
static wl3_feature netmsg_reader,netmsg_core;
typedef void (*reader_fn)(void *,void *,int,int,const MethodInfo *);
static reader_fn reader_original;
static Il2CppClass *byte_class,*reader_class,*server_class,*manager_class;
static const MethodInfo *connections_m,*send_m,*reader_ctor_m,*client_conn_m,*client_connected_m;
static const MethodInfo *(*get_virtual)(void *,const MethodInfo *);
static int enabled(void) {return wl3_feature_active(&netmsg_core);}
static int server(void) {unsigned char active=0;return wl3_static_get(server_class,"s_Active",&active) && active;}
static int count(void *list) {
    typedef int (*fn)(void *,const MethodInfo *);const MethodInfo *m;
    if(!list)return 0;m=wl3_method(*(Il2CppClass **)list,"get_Count",0);
    return m?((fn)wl3_method_pointer(m))(list,m):0;
}
static void *item(void *list,int i) {
    typedef void *(*fn)(void *,int,const MethodInfo *);
    const MethodInfo *m=wl3_method(*(Il2CppClass **)list,"get_Item",1);
    return m?((fn)wl3_method_pointer(m))(list,i,m):NULL;
}
static void *connections(void) {
    typedef void *(*fn)(const MethodInfo *);
    return ((fn)wl3_method_pointer(connections_m))(connections_m);
}
static void *upstream(void) {
    typedef void *(*get_fn)(void *,const MethodInfo *);
    typedef unsigned char (*connected_fn)(void *,const MethodInfo *);
    void *manager=NULL,*client;
    if(server() || !wl3_static_get(manager_class,"singleton",&manager) || !manager)return NULL;
    client=WL3_FIELD(void *,manager,0xE8);
    if(!client || !((connected_fn)wl3_method_pointer(client_connected_m))(client,client_connected_m))return NULL;
    return ((get_fn)wl3_method_pointer(client_conn_m))(client,client_conn_m);
}
static unsigned direction(void *conn) {
    if(!conn)return 0;
    if(server()) {
        void *all;int i,n;
        all=connections();n=count(all);
        for(i=0;i<n;i++)if(item(all,i)==conn)
            return WL3_FIELD(int,conn,0x60)>0?WL3_NETMSG_CLIENT_TO_HOST:0;
        return 0;
    }
    return upstream()==conn?WL3_NETMSG_HOST_TO_CLIENT:0;
}
static int sender_faction(void *conn) {return wl3_faction_for_connection(conn);}
static int send_frame(void *conn,const unsigned char *frame,size_t len) {
    typedef unsigned char (*fn)(void *,void *,int,int,const MethodInfo *);
    const MethodInfo *m;Il2CppArray *bytes;uint32_t conn_root,bytes_root;int ok=0;
    conn_root=wl3_gc_handle((Il2CppObject *)conn,0);if(!conn_root)return 0;
    bytes=wl3_array_new(byte_class,len);
    if(bytes) {
        memcpy((char *)bytes+0x20,frame,len);bytes_root=wl3_gc_handle((Il2CppObject *)bytes,0);
        conn=wl3_gc_target(conn_root);m=get_virtual(conn,send_m);
        if(bytes_root && m)ok=((fn)wl3_method_pointer(m))(conn,wl3_gc_target(bytes_root),(int)len,0,m);
        if(bytes_root)wl3_gc_free(bytes_root);
    }
    wl3_gc_free(conn_root);return ok;
}
static int broadcast(const unsigned char *frame,size_t len,void *except) {
    void *all;uint32_t root;int i,total=0;
    if(!server())return -1;
    all=connections();root=wl3_gc_handle((Il2CppObject *)all,0);if(!root)return -1;
    for(i=count(all)-1;i>=0;i--) {
        void *conn;all=wl3_gc_target(root);if(i>=count(all))continue;
        conn=item(all,i);
        if(!conn || conn==except || direction(conn)!=WL3_NETMSG_CLIENT_TO_HOST)continue;
        if(send_frame(conn,frame,len))total++;
        else wl3_log("netmsg broadcast SendBytes failed connection=%p",conn);
    }
    wl3_gc_free(root);return total;
}
typedef struct {uint32_t conn;int channel;const MethodInfo *method;const unsigned char *packet;size_t length;unsigned total;} forward_context;
static void deliver(void *conn,void *reader,int received,int channel,const MethodInfo *m,unsigned number,unsigned total) {
    wl3_packet_isolate_read(conn,reader,received,channel,m,reader_original,number,total);
}
static int forward_frame(void *ctx,const unsigned char *frame,size_t len) {
    typedef void (*ctor_fn)(void *,void *,const MethodInfo *);
    forward_context *c=(forward_context *)ctx;Il2CppArray *bytes=wl3_array_new(byte_class,len);
    void *reader=NULL;uint32_t root;unsigned number;
    if(!bytes)return 0;
    memcpy((char *)bytes+0x20,frame,len);root=wl3_gc_handle((Il2CppObject *)bytes,0);if(!root)return 0;
    number=wl3_pi_index_at(c->packet,c->length,(size_t)(frame-c->packet))+1u;
    __try {
        reader=wl3_object_new(reader_class);
        if(reader) {
            ((ctor_fn)wl3_method_pointer(reader_ctor_m))(reader,wl3_gc_target(root),reader_ctor_m);
            /* This can synchronously retire/change the session. The dispatcher
             * revalidates the original rooted peer after this callback returns. */
            deliver(wl3_gc_target(c->conn),reader,(int)len,c->channel,c->method,number,c->total);
        }
    } __finally {wl3_gc_free(root);}
    return reader!=NULL;
}
static void dispatch_mixed(void *self,void *net,const unsigned char *data,size_t total,size_t start,int channel,const MethodInfo *m) {
    unsigned char *copy;forward_context ctx;uint32_t net_root;int result;
    /* Handlers can allocate/send/reenter. Keep payload bytes native and stable,
     * and root every managed object retained across those calls. */
    copy=(unsigned char *)HeapAlloc(GetProcessHeap(),0,total-start);
    if(!copy){wl3_log("netmsg packet allocation failed");return;}
    memcpy(copy,data,total-start);ctx.conn=wl3_gc_handle((Il2CppObject *)self,0);
    ctx.channel=channel;ctx.method=m;ctx.packet=copy;ctx.length=total-start;
    ctx.total=wl3_pi_count(copy,ctx.length,(int64_t)ctx.length);net_root=wl3_gc_handle((Il2CppObject *)net,0);
    __try {
        if(ctx.conn && net_root) {
            result=wl3_netmsg_dispatch_frames(wl3_gc_target(ctx.conn),copy,total-start,channel,forward_frame,&ctx);
            if(result<0)wl3_log("netmsg dispatch/forwarding failed");
            net=wl3_gc_target(net_root);WL3_FIELD(uint32_t,net,0x18)=(uint32_t)total;
        }
    } __finally {
        if(ctx.conn)wl3_gc_free(ctx.conn);if(net_root)wl3_gc_free(net_root);
        HeapFree(GetProcessHeap(),0,copy);
    }
}
static void route(void *self,void *reader,int received,int channel,const MethodInfo *m) {
    void *net,*array;size_t start,total;const unsigned char *data;int scan;
    net=WL3_FIELD(void *,reader,0x10);array=net?WL3_FIELD(void *,net,0x10):NULL;
    start=net?WL3_FIELD(uint32_t,net,0x18):0;
    if(!array || received<0 || (size_t)received<start || (size_t)received>WL3_FIELD(size_t,array,0x18)) {
        wl3_log("netmsg invalid reader bounds; dropped packet");return;
    }
    total=(size_t)received;data=(const unsigned char *)array+0x20+start;
    scan=wl3_netmsg_scan_frames(data,total-start);
    if(!scan){deliver(self,reader,received,channel,m,1,WL3_PI_COUNT_IN_READER);return;}
    if(scan<0){wl3_log("netmsg malformed framing; dropped packet");return;}
    dispatch_mixed(self,net,data,total,start,channel,m);
}
static void reader_detour(void *self,void *reader,int received,int channel,const MethodInfo *m) {
    if(!wl3_feature_active(&netmsg_reader) || !reader){reader_original(self,reader,received,channel,m);return;}
    if(enabled())route(self,reader,received,channel,m);
    else deliver(self,reader,received,channel,m,1,WL3_PI_COUNT_IN_READER);
}
static int post(void) {
    Il2CppClass *conn=wl3_class("UnityEngine.Networking","NetworkConnection");
    Il2CppClass *client=wl3_class("UnityEngine.Networking","NetworkClient");
    const MethodInfo *(*methods)(Il2CppClass *,void **);const MethodInfo *m;void *iter=NULL;
    const wl3_netmsg_backend api={enabled,direction,send_frame,upstream,broadcast,sender_faction};
    reader_class=wl3_class("UnityEngine.Networking","NetworkReader");server_class=wl3_class("UnityEngine.Networking","NetworkServer");
    manager_class=wl3_class("UnityEngine.Networking","NetworkManager");byte_class=wl3_class("System","Byte");
    methods=(const MethodInfo *(*)(Il2CppClass *,void **))wl3_il2cpp_export("il2cpp_class_get_methods");
    get_virtual=(const MethodInfo *(*)(void *,const MethodInfo *))wl3_il2cpp_export("il2cpp_object_get_virtual_method");
    if(!conn || !client || !reader_class || !server_class || !manager_class || !byte_class || !methods || !get_virtual)return 0;
    connections_m=wl3_method(server_class,"get_connections",0);send_m=wl3_method(conn,"SendBytes",3);
    client_conn_m=wl3_method(client,"get_connection",0);client_connected_m=wl3_method(client,"get_isConnected",0);
    while((m=methods(reader_class,&iter))!=NULL)if(wl3_method_pointer(m)==wl3_rva(0x1F6CA90))reader_ctor_m=m;
    if(!connections_m || !send_m || !client_conn_m || !client_connected_m || !reader_ctor_m)return 0;
    return wl3_netmsg_bind(&api);
}
/* Same exact window/stolen instructions verified and smoke-tested in fix1. */
static const unsigned char reader_bytes[]={0x44,0x89,0x4c,0x24,0x20,0x48,0x89,0x54,0x24,0x10,0x53,0x55,0x56,0x57,0x48,0x83,0xec,0x58,0x80,0x3d,0x46,0x57,0xe8,0x01,0x00,0x41,0x8b,0xe9,0x49,0x63,0xd8,0x48,0x8b,0xfa};
static const wl3_hook hooks[]={{{"netmsg_reader HandleReader",0x1D69200,reader_bytes,NULL,sizeof(reader_bytes),NULL,0},5,(void *)reader_detour,&reader_original}};
static int reader_post(void) {(void)wl3_packet_isolate_bind();return 1;}
static const char *const reader_deps[]={"ui_api"};
static wl3_feature netmsg_reader={"netmsg_reader",0,NULL,0,hooks,WL3_COUNT(hooks),NULL,0,reader_post,reader_deps,WL3_COUNT(reader_deps),0,0};
WL3_REGISTER(netmsg_reader);
static const wl3_offset_check offsets[]={
 {"UnityEngine.Networking","NetworkReader","m_buf",0x10},
 {"UnityEngine.Networking","NetBuffer","m_Buffer",0x10},
 {"UnityEngine.Networking","NetBuffer","m_Pos",0x18},
 {"UnityEngine.Networking","NetworkConnection","connectionId",0x60},
 {"UnityEngine.Networking","NetworkManager","client",0xE8}
};
static const char *const deps[]={"netmsg_reader"};
static wl3_feature netmsg_core={"netmsg_core",WL3_REQUIRES_3P|WL3_MANDATORY,NULL,0,NULL,0,offsets,WL3_COUNT(offsets),post,deps,WL3_COUNT(deps),0,0};
WL3_REGISTER(netmsg_core);
