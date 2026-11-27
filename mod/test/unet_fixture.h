/* A model of the UNET surface the two-player message transports call, for tests that drive a transport only through
 * its public functions and the delegate it registers. It follows the disassembly of three methods:
 *  - NetworkConnection.HandleReader (0x1D69200): a message type with no handler entry is logged ("Unknown message
 *    ID") and ends the packet's dispatch; a registered one calls the delegate's method pointer with the message and
 *    the delegate's MethodInfo (fx_deliver);
 *  - ChannelBuffer.SendInternalBuffer (0x1D4B6D0): on a reliable channel with packets queued it sends none of the
 *    open packet (fx_flush keeps it open); otherwise the open packet goes out (it becomes a closed packet here);
 *  - NetworkMessageHandlers.RegisterHandler (0x20E7A40): a null handler or an id up to 0x1F is refused, an id
 *    already held is replaced.
 * Every method a transport binds resolves to one C function here, reached through its method pointer
 * (wl3_method_pointer) and through wl3_ui_invoke alike, so code that calls UNET either way runs on the same model.
 *
 * Include it after the transport's source. It defines the IL2CPP, UI and logging entry points that the transports and
 * unet_public.c call; the test defines the feature-specific ones. fx_transcript_open makes every send, packet,
 * registration, delivery and log line go to a file as well, so two builds can be compared line for line. */
#pragma once
#include "../src/core/il2cpp.h"
#include "../src/features/ui_api.h"
#include <stdarg.h>
#include <stdbool.h>
#include <stdio.h>
#include <string.h>

#define FXF(type,obj,off) (*(type *)((unsigned char *)(obj)+(off)))
typedef struct { uint64_t q[0x140/8]; } fx_obj;

enum { FX_C_SERVER, FX_C_MANAGER, FX_C_CLIENT, FX_C_CONNECTION, FX_C_CHANNEL, FX_C_CLIENTSCENE, FX_C_MESSAGE_DELEGATE,
       FX_C_BYTE, FX_C_IDENTITY, FX_C_MESSAGE, FX_C_READER, FX_C_NETBUFFER, FX_C_COLLECTION, FX_C_DELEGATE, FX_C_COUNT };
static const char *const fx_class_names[FX_C_COUNT]={
    "NetworkServer","NetworkManager","NetworkClient","NetworkConnection","ChannelBuffer","ClientScene",
    "NetworkMessageDelegate","Byte","NetworkIdentity","NetworkMessage","NetworkReader","NetBuffer",
    "ReadOnlyCollection`1","Delegate"};
static fx_obj fx_class[FX_C_COUNT];

#define FX_CONNS 4
#define FX_PACKET_MAX 4096
#define FX_CLOSED_MAX 32
typedef struct { unsigned char bytes[FX_PACKET_MAX]; size_t len; int frames; } fx_packet;
typedef struct { uint16_t id[16]; void *handler[16]; size_t n; } fx_table;
static struct {
    int ready;
    int server;                   /* NetworkServer.s_Active */
    int count,count_fail;         /* NetworkServer.connections: fx_conn[0..count) */
    int client;                   /* NetworkManager.singleton.client: 0 none, else fx_clients[client-1] */
    int connected[2];
    int pending[FX_CONNS],pending_unreadable;
    int send_fails;               /* SendBytes answers false */
    int raise;                    /* the method id whose next wl3_ui_invoke raises a managed exception, -1 none */
    size_t connection_id_skew;    /* added to NetworkConnection.connectionId's reported offset */
    int refuse_register;          /* RegisterHandler adds nothing */
    int flush_fails;              /* SendInternalBuffer answers false and keeps the packet open */
    unsigned hidden_methods;      /* 1 << FX_M_*: the bind doesn't find these */
    int donor_wrong;              /* ClientScene.OnObjectDestroy isn't a static one-argument method */
    const char *field_missing;    /* wl3_field_offset doesn't find this field */
    char log[8192];size_t log_len;/* this scenario's lines */
    fx_packet open[FX_CONNS];
    fx_packet closed[FX_CONNS][FX_CLOSED_MAX];size_t closed_n[FX_CONNS];
    int sends[FX_CONNS],other_channel,unknown,delivered;
    fx_table tables[3];           /* NetworkServer, then each client's */
    char last_line[512];int lines;
} fx;
static fx_obj fx_conn[FX_CONNS],fx_channels[FX_CONNS],fx_channel[FX_CONNS],fx_queue[FX_CONNS];
static fx_obj fx_manager,fx_clients[2],fx_dicts[3],fx_collection,fx_message,fx_reader,fx_buffer,fx_foreign;
static unsigned char fx_payload_array[0x2020];
static fx_obj fx_delegates[8];static int fx_delegate_count;
static unsigned char fx_arrays[4][0x1100];static int fx_array_next;
static void *fx_roots[256];
static FILE *fx_out;
static bool fx_box_b;static int fx_box_i;

static void fx_note(const char *fmt,...) {
    va_list a;
    if(!fx_out)return;
    va_start(a,fmt);vfprintf(fx_out,fmt,a);va_end(a);fputc('\n',fx_out);fflush(fx_out);
}
static void fx_transcript_open(const char *path) {if(path && !fx_out)fopen_s(&fx_out,path,"w");}
static void fx_scenario(const char *name) {fx_note("== %s",name);}
static const char *fx_hex(const unsigned char *p,size_t n) {
    static char out[2*FX_PACKET_MAX+1];size_t i;
    for(i=0;i<n && i<FX_PACKET_MAX;++i)sprintf_s(out+2*i,3,"%02x",p[i]);
    out[2*i]=0;return out;
}
static int fx_index(const void *o,const fx_obj *set,int n) {int i;for(i=0;i<n;++i)if(o==&set[i])return i;return -1;}
static int fx_conn_index(const void *conn) {return fx_index(conn,fx_conn,FX_CONNS);}
static int fx_conn_id(const void *conn) {return conn?FXF(int,conn,0x60):-1;}
static const char *fx_owner(const void *h) {
    static char name[24];int i=fx_index(h,fx_delegates,8);
    if(i>=0){sprintf_s(name,sizeof(name),"delegate%d",i);return name;}
    return h==&fx_foreign?"foreign":h?"other":"null";
}
static void *fx_client_object(void) {return fx.client?&fx_clients[fx.client-1]:NULL;}

static void fx_world_init(void) {
    int i;
    if(fx.ready)return;
    for(i=0;i<FX_CONNS;++i) {
        FXF(void *,&fx_conn[i],0x10)=&fx_channels[i];FXF(int,&fx_conn[i],0x60)=i;
        FXF(size_t,&fx_channels[i],0x18)=1;FXF(void *,&fx_channels[i],0x20)=&fx_channel[i];
        FXF(bool,&fx_channel[i],0x3C)=true;FXF(void *,&fx_channel[i],0x48)=&fx_queue[i];FXF(float,&fx_channel[i],0x50)=0.01f;
    }
    FXF(void *,&fx_collection,0)=&fx_class[FX_C_COLLECTION];
    fx.raise=-1;fx.ready=1;
}
/* A fresh world: no server, no client, nothing sent, every channel usable and empty. Registrations and GC roots,
 * which the transport keeps across calls, stay. */
static void fx_reset(void) {
    int i;
    fx_world_init();
    fx.server=0;fx.count=0;fx.count_fail=0;fx.client=0;fx.connected[0]=fx.connected[1]=0;
    fx.pending_unreadable=0;fx.send_fails=0;fx.raise=-1;fx.connection_id_skew=0;fx.other_channel=0;fx.unknown=0;fx.delivered=0;
    fx.refuse_register=0;fx.flush_fails=0;fx.log_len=0;fx.log[0]=0;
    for(i=0;i<FX_CONNS;++i) {
        fx.pending[i]=0;fx.sends[i]=0;fx.closed_n[i]=0;memset(&fx.open[i],0,sizeof(fx.open[i]));
        FXF(int,&fx_conn[i],0x60)=i;FXF(bool,&fx_channel[i],0x3C)=true;FXF(bool,&fx_channel[i],0x3E)=false;
        FXF(size_t,&fx_channels[i],0x18)=1;FXF(void *,&fx_channels[i],0x20)=&fx_channel[i];FXF(int,&fx_channel[i],0x18)=0;
    }
    FXF(void *,&fx_manager,0xE8)=NULL;
}
/* The host: connection 0 is its own local client's, 1..guests the guests'. */
static void fx_host(int guests) {fx.server=1;fx.count=1+guests;fx.client=1;fx.connected[0]=1;FXF(void *,&fx_manager,0xE8)=&fx_clients[0];}
/* A guest on client 1 or 2, whose upstream connection is fx_conn[client]. */
static void fx_guest(int client) {
    fx.server=0;fx.count=0;fx.client=client;fx.connected[client-1]=1;FXF(void *,&fx_manager,0xE8)=&fx_clients[client-1];
}
/* A rejoin: the guest's NetworkClient is replaced by a new one, which starts with UNET's own handler table. */
static void fx_new_client(int client) {memset(&fx.tables[client],0,sizeof(fx.tables[client]));fx_guest(client);}
static void fx_restart_server(void) {memset(&fx.tables[0],0,sizeof(fx.tables[0]));}
/* The manager has no client (a guest between sessions). */
static void fx_drop_client(void) {fx.client=0;FXF(void *,&fx_manager,0xE8)=NULL;}
static void *fx_upstream_of(int client) {return &fx_conn[client];}

/* ---- handler tables ---------------------------------------------------------------------------------------------- */
static void *fx_table_get(const fx_table *t,uint16_t id) {size_t i;for(i=0;i<t->n;++i)if(t->id[i]==id)return t->handler[i];return NULL;}
static void fx_table_set(fx_table *t,const char *side,uint16_t id,void *fh) {
    size_t i;
    if(!fh || (int16_t)id<=0x1F){fx_note("REGISTER %s 0x%04X refused",side,id);return;}
    for(i=0;i<t->n;++i)if(t->id[i]==id){fx_note("REGISTER %s 0x%04X %s replaces %s",side,id,fx_owner(fh),fx_owner(t->handler[i]));t->handler[i]=fh;return;}
    if(t->n<16){t->id[t->n]=id;t->handler[t->n++]=fh;}
    fx_note("REGISTER %s 0x%04X %s",side,id,fx_owner(fh));
}
static void fx_table_remove(fx_table *t,const char *side,uint16_t id) {
    size_t i;
    for(i=0;i<t->n;++i)if(t->id[i]==id){t->id[i]=t->id[t->n-1];t->handler[i]=t->handler[t->n-1];--t->n;fx_note("UNREGISTER %s 0x%04X",side,id);return;}
}
static fx_table *fx_table_of(const void *dict) {int i=fx_index(dict,fx_dicts,3);return i<0?NULL:&fx.tables[i];}
/* Another handler that already holds an id when the transport first looks. */
static void fx_foreign_holder(int table,uint16_t id) {fx_table_set(&fx.tables[table],table?"client":"server",id,&fx_foreign);}
static void *fx_handler(int table,uint16_t id) {return fx_table_get(&fx.tables[table],id);}
static int fx_ours(int table,uint16_t id) {return fx_index(fx_handler(table,id),fx_delegates,8)>=0;}

/* ---- the methods the transports bind ------------------------------------------------------------------------------- */
static void *fx_get_connections(const MethodInfo *m) {(void)m;return &fx_collection;}
static bool fx_is_connected(void *client,const MethodInfo *m) {int i=fx_index(client,fx_clients,2);(void)m;return i>=0 && fx.connected[i];}
static void *fx_get_connection(void *client,const MethodInfo *m) {int i=fx_index(client,fx_clients,2);(void)m;return i<0?NULL:fx_upstream_of(i+1);}
static bool fx_send_bytes(void *conn,void *bytes,int n,int channel,const MethodInfo *m) {
    int c=fx_conn_index(conn);const unsigned char *b=(const unsigned char *)bytes+0x20;fx_packet *p;
    (void)m;
    fx_note("SEND conn=%d chan=%d n=%d %s",fx_conn_id(conn),channel,n,fx_hex(b,(size_t)n));
    if(c<0)return false;
    ++fx.sends[c];
    if(channel){++fx.other_channel;return true;}
    if(fx.send_fails)return false;
    p=&fx.open[c];
    if(p->len+(size_t)n<=FX_PACKET_MAX){memcpy(p->bytes+p->len,b,(size_t)n);p->len+=(size_t)n;++p->frames;}
    FXF(int,&fx_channel[c],0x18)=(int)p->len;
    return true;
}
static bool fx_flush(void *channel,const MethodInfo *m) {
    int c=fx_index(channel,fx_channel,FX_CONNS);
    (void)m;
    if(c<0)return false;
    if(fx.flush_fails){fx_note("FLUSH conn=%d refused by the transport",fx_conn_id(&fx_conn[c]));return false;}
    if(FXF(bool,channel,0x3C) && fx.pending[c]>0){fx_note("FLUSH conn=%d kept open: %d packets queued",fx_conn_id(&fx_conn[c]),fx.pending[c]);return true;}
    if(!fx.open[c].len){fx_note("FLUSH conn=%d empty",fx_conn_id(&fx_conn[c]));return true;}
    fx_note("PACKET conn=%d frames=%d %s",fx_conn_id(&fx_conn[c]),fx.open[c].frames,fx_hex(fx.open[c].bytes,fx.open[c].len));
    if(fx.closed_n[c]<FX_CLOSED_MAX)fx.closed[c][fx.closed_n[c]++]=fx.open[c];
    memset(&fx.open[c],0,sizeof(fx.open[c]));FXF(int,channel,0x18)=0;
    return true;
}
static void fx_s_register(int16_t id,void *h,const MethodInfo *m) {
    (void)m;
    if(fx.refuse_register){fx_note("REGISTER server 0x%04X not added",(uint16_t)id);return;}
    fx_table_set(&fx.tables[0],"server",(uint16_t)id,h);
}
static void fx_c_register(void *client,int16_t id,void *h,const MethodInfo *m) {
    int i=fx_index(client,fx_clients,2);(void)m;
    if(fx.refuse_register){fx_note("REGISTER client 0x%04X not added",(uint16_t)id);return;}
    if(i>=0)fx_table_set(&fx.tables[i+1],"client",(uint16_t)id,h);
}
static void fx_s_unregister(int16_t id,const MethodInfo *m) {(void)m;fx_table_remove(&fx.tables[0],"server",(uint16_t)id);}
static void fx_c_unregister(void *client,int16_t id,const MethodInfo *m) {
    int i=fx_index(client,fx_clients,2);(void)m;if(i>=0)fx_table_remove(&fx.tables[i+1],"client",(uint16_t)id);
}
static void *fx_s_handlers(const MethodInfo *m) {(void)m;return &fx_dicts[0];}
static void *fx_c_handlers(void *client,const MethodInfo *m) {int i=fx_index(client,fx_clients,2);(void)m;return i<0?NULL:&fx_dicts[i+1];}
static void fx_donor(void *msg,const MethodInfo *m) {(void)msg;(void)m;}
static void fx_unet_update(const MethodInfo *m) {(void)m;}
static int fx_list_count(void *list,const MethodInfo *m) {(void)m;return list==&fx_collection?fx.count:0;}
static void *fx_list_item(void *list,int i,const MethodInfo *m) {(void)m;return list==&fx_collection && i>=0 && i<fx.count && i<FX_CONNS?&fx_conn[i]:NULL;}

enum { FX_M_CONNECTIONS, FX_M_IS_CONNECTED, FX_M_CONNECTION, FX_M_SEND, FX_M_FLUSH, FX_M_S_REGISTER, FX_M_C_REGISTER,
       FX_M_S_UNREGISTER, FX_M_C_UNREGISTER, FX_M_S_HANDLERS, FX_M_C_HANDLERS, FX_M_DONOR, FX_M_UNET_UPDATE,
       FX_M_LIST_COUNT, FX_M_LIST_ITEM, FX_M_COUNT };
static const struct { int cls; const char *name; void *fn; } fx_method_table[FX_M_COUNT]={
    {FX_C_SERVER,"get_connections",(void *)fx_get_connections},{FX_C_CLIENT,"get_isConnected",(void *)fx_is_connected},
    {FX_C_CLIENT,"get_connection",(void *)fx_get_connection},{FX_C_CONNECTION,"SendBytes",(void *)fx_send_bytes},
    {FX_C_CHANNEL,"SendInternalBuffer",(void *)fx_flush},{FX_C_SERVER,"RegisterHandler",(void *)fx_s_register},
    {FX_C_CLIENT,"RegisterHandler",(void *)fx_c_register},{FX_C_SERVER,"UnregisterHandler",(void *)fx_s_unregister},
    {FX_C_CLIENT,"UnregisterHandler",(void *)fx_c_unregister},{FX_C_SERVER,"get_handlers",(void *)fx_s_handlers},
    {FX_C_CLIENT,"get_handlers",(void *)fx_c_handlers},{FX_C_CLIENTSCENE,"OnObjectDestroy",(void *)fx_donor},
    {FX_C_IDENTITY,"UNetStaticUpdate",(void *)fx_unet_update},{FX_C_COLLECTION,"get_Count",(void *)fx_list_count},
    {FX_C_COLLECTION,"get_Item",(void *)fx_list_item}};
static fx_obj fx_method[FX_M_COUNT];
static const MethodInfo *fx_method_named(Il2CppClass *c,const char *name) {
    int k=fx_index(c,fx_class,FX_C_COUNT),i;
    if(k<0 || !name)return NULL;
    for(i=0;i<FX_M_COUNT;++i)if(fx_method_table[i].cls==k && !strcmp(fx_method_table[i].name,name)) {
        fx_obj *m=&fx_method[i];
        if(fx.hidden_methods & (1u<<i))return NULL;
        FXF(void *,m,0)=fx_method_table[i].fn;FXF(const char *,m,0x10)=fx_method_table[i].name;
        if(i==FX_M_DONOR){FXF(uint16_t,m,0x44)=fx.donor_wrong?0:0x10;FXF(uint16_t,m,0x48)=0xFFFF;FXF(uint8_t,m,0x4A)=1;}
        return (const MethodInfo *)m;
    }
    return NULL;
}
static int fx_method_id(const MethodInfo *m) {return fx_index(m,fx_method,FX_M_COUNT);}
static const MethodInfo *fx_virtual(void *o,const MethodInfo *m) {(void)o;return m;}

/* ---- the IL2CPP and UI entry points -------------------------------------------------------------------------------- */
Il2CppClass *wl3_class(const char *ns,const char *name) {
    int i;(void)ns;
    fx_world_init();
    for(i=0;i<FX_C_COUNT;++i)if(name && !strcmp(name,fx_class_names[i]))return (Il2CppClass *)&fx_class[i];
    return NULL;
}
const MethodInfo *wl3_method(Il2CppClass *c,const char *name,int argc) {(void)argc;return fx_method_named(c,name);}
const MethodInfo *wl3_ui_method_rva(Il2CppClass *c,const char *name,DWORD rva) {(void)rva;return fx_method_named(c,name);}
void *wl3_method_pointer(const MethodInfo *m) {return m?FXF(void *,m,0):NULL;}
FARPROC wl3_il2cpp_export(const char *name) {return name && !strcmp(name,"il2cpp_object_get_virtual_method")?(FARPROC)(void *)fx_virtual:NULL;}
static const struct { int cls; const char *field; size_t offset; } fx_offsets[]={
    {FX_C_MESSAGE,"msgType",0x10},{FX_C_MESSAGE,"conn",0x18},{FX_C_MESSAGE,"reader",0x20},{FX_C_READER,"m_buf",0x10},
    {FX_C_NETBUFFER,"m_Buffer",0x10},{FX_C_NETBUFFER,"m_Pos",0x18},{FX_C_CONNECTION,"m_Channels",0x10},
    {FX_C_CONNECTION,"connectionId",0x60},{FX_C_CHANNEL,"m_IsReliable",0x3C},{FX_C_CHANNEL,"m_IsBroken",0x3E},
    {FX_C_CHANNEL,"m_PendingPackets",0x48},{FX_C_MANAGER,"client",0xE8},{FX_C_DELEGATE,"method_ptr",0x10},
    {FX_C_DELEGATE,"invoke_impl",0x18},{FX_C_DELEGATE,"method",0x28}};
ptrdiff_t wl3_field_offset(Il2CppClass *c,const char *name) {
    int k=fx_index(c,fx_class,FX_C_COUNT);size_t i;
    if(fx.field_missing && !strcmp(fx.field_missing,name))return -1;
    for(i=0;i<WL3_COUNT(fx_offsets);++i)if(fx_offsets[i].cls==k && !strcmp(fx_offsets[i].field,name))
        return (ptrdiff_t)(fx_offsets[i].offset+(k==FX_C_CONNECTION && !strcmp(name,"connectionId")?fx.connection_id_skew:0));
    return -1;
}
int wl3_static_get(Il2CppClass *c,const char *name,void *out) {
    int k=fx_index(c,fx_class,FX_C_COUNT);
    if(k==FX_C_SERVER && !strcmp(name,"s_Active")){*(bool *)out=fx.server!=0;return 1;}
    if(k==FX_C_MANAGER && !strcmp(name,"singleton")){*(void **)out=&fx_manager;return 1;}
    return 0;
}
uint32_t wl3_gc_handle(Il2CppObject *o,int pinned) {uint32_t i;(void)pinned;if(!o)return 0;for(i=1;i<256;++i)if(!fx_roots[i]){fx_roots[i]=o;return i;}return 0;}
Il2CppObject *wl3_gc_target(uint32_t h) {return h && h<256?(Il2CppObject *)fx_roots[h]:NULL;}
void wl3_gc_free(uint32_t h) {if(h && h<256)fx_roots[h]=NULL;}
static int fx_live_roots(void) {int i,n=0;for(i=1;i<256;++i)n+=fx_roots[i]!=NULL;return n;}
Il2CppArray *wl3_array_new(Il2CppClass *c,size_t n) {
    unsigned char *a=fx_arrays[fx_array_next++&3];
    if(c!=(Il2CppClass *)&fx_class[FX_C_BYTE] || n+0x20>sizeof(fx_arrays[0]))return NULL;
    memset(a,0,sizeof(fx_arrays[0]));FXF(size_t,a,0x18)=n;return (Il2CppArray *)a;
}
Il2CppObject *wl3_object_new(Il2CppClass *c) {
    if(c!=(Il2CppClass *)&fx_class[FX_C_MESSAGE_DELEGATE] || fx_delegate_count>=8)return NULL;
    memset(&fx_delegates[fx_delegate_count],0,sizeof(fx_obj));return (Il2CppObject *)&fx_delegates[fx_delegate_count++];
}
void *wl3_ui_unbox(void *p) {return p;}
void *wl3_ui_get(void *o,const char *field) {
    int i;
    if(o==&fx_manager && !strcmp(field,"client"))return FXF(void *,o,0xE8);
    if((i=fx_conn_index(o))>=0 && !strcmp(field,"m_Channels"))return FXF(void *,o,0x10);
    if((i=fx_index(o,fx_channel,FX_CONNS))>=0 && !strcmp(field,"m_PendingPackets"))return FXF(void *,o,0x48);
    return NULL;
}
void wl3_log(const char *fmt,...);
void *wl3_ui_call(void *o,const char *name,int argc,void **args) {
    fx_table *t;int i;(void)argc;
    if(o==&fx_collection) {
        if(!strcmp(name,"get_Count")){if(fx.count_fail)return NULL;fx_box_i=fx.count;return &fx_box_i;}
        if(!strcmp(name,"get_Item")) {
            /* ReadOnlyCollection.get_Item past the count throws ArgumentOutOfRangeException, which the invoke reports. */
            i=*(int *)args[0];
            if(i<0 || i>=fx.count){wl3_log("ui managed invocation failed method=%p name=get_Item exception=%p",(void *)0x10,(void *)0x30);return NULL;}
            return fx_list_item(o,i,NULL);
        }
        return NULL;
    }
    if((t=fx_table_of(o))!=NULL) {
        uint16_t id=*(uint16_t *)args[0];
        if(!strcmp(name,"ContainsKey")){fx_box_b=fx_table_get(t,id)!=NULL;return &fx_box_b;}
        if(!strcmp(name,"get_Item"))return fx_table_get(t,id);
        return NULL;
    }
    if((i=fx_index(o,fx_queue,FX_CONNS))>=0 && !strcmp(name,"get_Count")) {
        if(fx.pending_unreadable)return NULL;
        fx_box_i=fx.pending[i];return &fx_box_i;
    }
    return NULL;
}
void *wl3_ui_item(void *o,int i) {void *args[1];args[0]=&i;return wl3_ui_call(o,"get_Item",1,args);}
void wl3_log(const char *fmt,...) {
    size_t n;
    va_list a;va_start(a,fmt);vsnprintf(fx.last_line,sizeof(fx.last_line),fmt,a);va_end(a);
    ++fx.lines;fx_note("LOG %s",fx.last_line);
    n=strlen(fx.last_line);
    if(fx.log_len+n+2<sizeof(fx.log)){memcpy(fx.log+fx.log_len,fx.last_line,n);fx.log_len+=n;fx.log[fx.log_len++]='\n';fx.log[fx.log_len]=0;}
}
static int fx_logged(const char *s) {return strstr(fx.log,s)!=NULL;}
void wl3_debug(const char *fmt,...) {
    char line[512];va_list a;va_start(a,fmt);vsnprintf(line,sizeof(line),fmt,a);va_end(a);fx_note("DEBUG %s",line);
}
/* What wl3_ui_invoke_checked does when the invoked method raises: no result, and its line. */
void *wl3_ui_invoke(const MethodInfo *m,void *o,void **args) {
    int id=fx_method_id(m);
    if(id<0)return NULL;
    if(id==fx.raise) {
        fx.raise=-1;
        wl3_log("ui managed invocation failed method=%p name=%s exception=%p",(void *)0x10,fx_method_table[id].name,(void *)0x20);
        return NULL;
    }
    switch(id) {
    case FX_M_CONNECTIONS:return fx_get_connections(m);
    case FX_M_IS_CONNECTED:fx_box_b=fx_is_connected(o,m);return &fx_box_b;
    case FX_M_CONNECTION:return fx_get_connection(o,m);
    case FX_M_SEND:fx_box_b=fx_send_bytes(o,args[0],*(int *)args[1],*(int *)args[2],m);return &fx_box_b;
    case FX_M_FLUSH:fx_box_b=fx_flush(o,m);return &fx_box_b;
    case FX_M_S_REGISTER:fx_s_register(*(int16_t *)args[0],args[1],m);return NULL;
    case FX_M_C_REGISTER:fx_c_register(o,*(int16_t *)args[0],args[1],m);return NULL;
    case FX_M_S_UNREGISTER:fx_s_unregister(*(int16_t *)args[0],m);return NULL;
    case FX_M_C_UNREGISTER:fx_c_unregister(o,*(int16_t *)args[0],m);return NULL;
    case FX_M_S_HANDLERS:return fx_s_handlers(m);
    case FX_M_C_HANDLERS:return fx_c_handlers(o,m);
    case FX_M_LIST_COUNT:fx_box_i=fx_list_count(o,m);return &fx_box_i;
    case FX_M_LIST_ITEM:return fx_list_item(o,*(int *)args[0],m);
    default:return NULL;
    }
}

/* ---- the remote side and the channel --------------------------------------------------------------------------------- */
/* HandleReader on this peer for one frame from conn: the table is NetworkServer's on the host, the client's on a
 * guest. pos > 0 starts the reader inside its buffer. Returns 1 when a handler took the frame. */
static int fx_deliver_at(void *from,uint16_t type,const void *payload,size_t total,uint32_t pos) {
    const fx_table *t=fx.server?&fx.tables[0]:fx.client?&fx.tables[fx.client]:NULL;
    void *h=t?fx_table_get(t,type):NULL;
    fx_note("RECV conn=%d type=0x%04X n=%zu pos=%u %s",fx_conn_id(from),type,total,pos,fx_hex((const unsigned char *)payload,total));
    if(!h){++fx.unknown;fx_note("UNKNOWN id=%u connId:%d",type,fx_conn_id(from));return 0;}
    if(h==&fx_foreign){fx_note("TO THE OTHER HANDLER id=%u",type);return 1;}
    memset(fx_payload_array,0,0x20);FXF(size_t,fx_payload_array,0x18)=total;
    if(total)memcpy(fx_payload_array+0x20,payload,total<0x2000?total:0x2000);
    FXF(void *,&fx_buffer,0x10)=fx_payload_array;FXF(uint32_t,&fx_buffer,0x18)=pos;FXF(void *,&fx_reader,0x10)=&fx_buffer;
    FXF(uint16_t,&fx_message,0x10)=type;FXF(void *,&fx_message,0x18)=from;FXF(void *,&fx_message,0x20)=&fx_reader;
    ++fx.delivered;
    ((void (*)(void *,const MethodInfo *))FXF(void *,h,0x10))(&fx_message,FXF(const MethodInfo *,h,0x28));
    return 1;
}
static int fx_deliver(void *from,uint16_t type,const void *payload,size_t len) {return fx_deliver_at(from,type,payload,len,0);}
/* A reader with no buffer behind it. */
static int fx_deliver_empty_reader(void *from,uint16_t type) {
    const fx_table *t=fx.server?&fx.tables[0]:fx.client?&fx.tables[fx.client]:NULL;
    void *h=t?fx_table_get(t,type):NULL;
    if(!h || h==&fx_foreign)return 0;
    FXF(void *,&fx_reader,0x10)=NULL;FXF(uint16_t,&fx_message,0x10)=type;FXF(void *,&fx_message,0x18)=from;FXF(void *,&fx_message,0x20)=&fx_reader;
    ((void (*)(void *,const MethodInfo *))FXF(void *,h,0x10))(&fx_message,FXF(const MethodInfo *,h,0x28));
    return 1;
}
/* A vanilla frame already in the open packet of conn's channel 0 (the game's own traffic of this frame). */
static void fx_vanilla(int conn,size_t n) {
    fx_packet *p=&fx.open[conn];
    memset(p->bytes+p->len,0xEE,n);p->len+=n;++p->frames;FXF(int,&fx_channel[conn],0x18)=(int)p->len;
}
/* The channel's own flush at its maxDelay: every open packet goes out. */
static void fx_channel_tick(void) {int i;for(i=0;i<FX_CONNS;++i)if(fx.open[i].len)fx_flush(&fx_channel[i],NULL);}
static size_t fx_frame(unsigned char *out,uint16_t type,const unsigned char *p,size_t n) {
    out[0]=(unsigned char)n;out[1]=(unsigned char)(n>>8);out[2]=(unsigned char)type;out[3]=(unsigned char)(type>>8);
    memcpy(out+4,p,n);return n+4;
}
/* The bytes of closed packet k of conn end with exactly this frame. */
static int fx_packet_ends_with(int conn,size_t k,uint16_t type,const unsigned char *p,size_t n) {
    unsigned char want[FX_PACKET_MAX];size_t w;const fx_packet *pk;
    if(k>=fx.closed_n[conn])return 0;
    pk=&fx.closed[conn][k];w=fx_frame(want,type,p,n);
    return pk->len>=w && !memcmp(pk->bytes+pk->len-w,want,w);
}
/* The open packet of conn holds exactly these bytes after its vanilla prefix of `prefix` bytes. */
static int fx_open_holds(int conn,size_t prefix,uint16_t type,const unsigned char *p,size_t n) {
    unsigned char want[FX_PACKET_MAX];size_t w=fx_frame(want,type,p,n);const fx_packet *pk=&fx.open[conn];
    return pk->len==prefix+w && !memcmp(pk->bytes+prefix,want,w);
}
