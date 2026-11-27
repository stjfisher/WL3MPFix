/* t03-lobby fix1. Evidence: re/out/t03-lobby_fix1*.c and docs/LOBBY.md. */
#include <stdint.h>
#include <stddef.h>
#include <string.h>
#define LOBBY_LEAVE_MESSAGE 0x7e32
/* A reliable UNET frame carries L3D1 followed by one exact session UniqueId.
 * Never identify client-side peers by their shared upstream connection ID. */
int wl3_lobby_decode_departure(const unsigned char *p,size_t n,char out[40]) {
    size_t i;
    if(!p || n<9 || n>43 || memcmp(p,"L3D1_lid",8))return 0;
    for(i=8;i<n;i++)if(p[i]<'0' || p[i]>'9')return 0;
    memcpy(out,p+4,n-4);out[n-4]=0;return 1;
}
#ifndef WL3_LOBBY_LOGIC_ONLY
#include "../game/fields.h"
#include "../game/netmsg.h"
static wl3_feature lobby_membership;
typedef void (*pair_fn)(void *,void *,const MethodInfo *);
static pair_fn staging_disconnect_original,manager_disconnect_original;
static pair_fn network_disconnect_original;
static Il2CppClass *manager_class,*staging_class,*server_class;
static const MethodInfo *find_m,*remove_ui_m,*interactable_m;
static const void *(*class_type)(Il2CppClass *);
static void *(*type_object)(const void *);
static void *find_object(Il2CppClass *c) {
    typedef void *(*fn)(void *,const MethodInfo *);
    return ((fn)wl3_method_pointer(find_m))(type_object(class_type(c)),find_m);
}
static int count(void *list) {
    typedef int (*fn)(void *,const MethodInfo *);
    const MethodInfo *m;if(!list)return 0;
    m=wl3_method(*(Il2CppClass **)list,"get_Count",0);
    return m?((fn)wl3_method_pointer(m))(list,m):0;
}
static void *item(void *list,int index) {
    typedef void *(*fn)(void *,int,const MethodInfo *);
    const MethodInfo *m=wl3_method(*(Il2CppClass **)list,"get_Item",1);
    return m?((fn)wl3_method_pointer(m))(list,index,m):NULL;
}
static void remove_at(void *list,int index) {
    typedef void (*fn)(void *,int,const MethodInfo *);
    const MethodInfo *m=wl3_method(*(Il2CppClass **)list,"RemoveAt",1);
    if(m)((fn)wl3_method_pointer(m))(list,index,m);
}
static int is_server(void) {unsigned char active=0;return wl3_static_get(server_class,"s_Active",&active) && active;}
static void network_disconnect_detour(void *self,void *conn,const MethodInfo *method) {
    void *stack;const MethodInfo *peek,*pop,*push;int before;
    typedef int (*get_fn)(void *,const MethodInfo *);
    typedef void (*push_fn)(void *,int,const MethodInfo *);
    if(!wl3_feature_active(&lobby_membership)){network_disconnect_original(self,conn,method);return;}
    stack=WL3_FIELD(void *,self,0x118);
    peek=stack?wl3_method(*(Il2CppClass **)stack,"Peek",0):NULL;
    pop=stack?wl3_method(*(Il2CppClass **)stack,"Pop",0):NULL;
    push=stack?wl3_method(*(Il2CppClass **)stack,"Push",1):NULL;
    before=peek && count(stack)>0?((get_fn)wl3_method_pointer(peek))(stack,peek):-1;
    network_disconnect_original(self,conn,method);
    /* Vanilla replaces ActiveHosting with Disconnected for ANY remote leave.
     * Preserve only a successfully completed, still-running host transition. */
    if(before==7 && is_server() && pop && push && count(stack)>0 &&
       ((get_fn)wl3_method_pointer(peek))(stack,peek)==8) {
        (void)((get_fn)wl3_method_pointer(pop))(stack,pop);
        ((push_fn)wl3_method_pointer(push))(stack,7,push);
        wl3_log("lobby_membership restored ActiveHosting after peer departure");
    }
}
static int reference_id(void *player,char out[40]) {
    void *str=WL3_FIELD(void *,player,0x18);int i,n;
    if(!str)return 0;n=WL3_FIELD(int,str,0x10);
    if(n<5 || n>39)return 0;
    for(i=0;i<n;i++){uint16_t c=WL3_FIELD(uint16_t,str,0x14+(size_t)i*2);if(c>127)return 0;out[i]=(char)c;}
    out[n]=0;return 1;
}
static void remove_ui(void *staging,void *player) {
    if(staging)((pair_fn)wl3_method_pointer(remove_ui_m))(staging,player,remove_ui_m);
}
static void staging_disconnect_detour(void *self,void *conn,const MethodInfo *m) {
    void *list;int i,id;
    if(!wl3_feature_active(&lobby_membership)){staging_disconnect_original(self,conn,m);return;}
    if(!conn)return;
    id=WL3_FIELD(int,conn,0x60);list=WL3_FIELD(void *,self,0x1D0);
    /* Reverse iteration survives RemovePlayer shrinking the collection. */
    for(i=count(list)-1;i>=0;--i) {
        void *row,*p,*c,*to;if(i>=count(list))continue;
        row=item(list,i);if(!row)continue;p=WL3_FIELD(void *,row,0x60);if(!p)continue;
        c=WL3_FIELD(void *,p,0x20);to=WL3_FIELD(void *,p,0x28);
        if((c && WL3_FIELD(int,c,0x60)==id) || (to && WL3_FIELD(int,to,0x60)==id))remove_ui(self,p);
    }
    {void *button=WL3_FIELD(void *,self,0x128);
     typedef void (*fn)(void *,unsigned char,const MethodInfo *);
     if(button)((fn)wl3_method_pointer(interactable_m))(button,0,interactable_m);}
    WL3_FIELD(unsigned char,self,0x1E0)=0;
    wl3_log("lobby_membership staging departure id=%d remaining=%d",id,count(list));
}
static void send_departure(void *departed,const char *id) {
    unsigned char payload[44];size_t n=strlen(id);int sent;
    memcpy(payload,"L3D1",4);memcpy(payload+4,id,n);
    sent=wl3_netmsg_broadcast_to_clients(LOBBY_LEAVE_MESSAGE,payload,n+4,departed);
    wl3_log("lobby_membership send departed=%s recipients=%d",id,sent);
}
static void manager_disconnect_detour(void *self,void *conn,const MethodInfo *m) {
    if(wl3_feature_active(&lobby_membership) && conn && is_server()) {
        void *lobby=WL3_FIELD(void *,self,0x18),*list=lobby?WL3_FIELD(void *,lobby,0x18):NULL;
        int i,n=count(list);
        for(i=0;i<n;i++) {
            void *p=item(list,i);char id[40];
            if(!p || WL3_FIELD(unsigned char,p,0x32))continue;
            if((WL3_FIELD(void *,p,0x20)==conn || WL3_FIELD(void *,p,0x28)==conn) && reference_id(p,id))send_departure(conn,id);
        }
    }
    manager_disconnect_original(self,conn,m);
}
static void client_departure(void *conn,const unsigned char *payload,size_t len) {
    char id[40];void *manager,*lobby,*list,*local,*staging;int i;
    if(!wl3_feature_active(&lobby_membership))return;
    if(!wl3_lobby_decode_departure(payload,len,id)) {
        wl3_log("lobby_membership ignored invalid/client-supplied departure");return;
    }
    manager=find_object(manager_class);lobby=manager?WL3_FIELD(void *,manager,0x18):NULL;
    local=lobby?WL3_FIELD(void *,lobby,0x30):NULL;
    if(!local || (conn!=WL3_FIELD(void *,local,0x20) && conn!=WL3_FIELD(void *,local,0x28))) {
        wl3_log("lobby_membership ignored departure from non-session connection");return;
    }
    list=WL3_FIELD(void *,lobby,0x18);staging=find_object(staging_class);
    for(i=count(list)-1;i>=0;--i) {
        void *p=item(list,i);char candidate[40];
        if(!p || p==local || WL3_FIELD(unsigned char,p,0x32))continue;
        if(reference_id(p,candidate) && !strcmp(candidate,id)) {
            /* Client references share the server connection. Do NOT call
             * ExitLobby/Dispose, which would disconnect that shared link. */
            remove_at(list,i);remove_ui(staging,p);
            wl3_log("lobby_membership removed departed=%s remaining=%d",id,count(list));
        }
    }
}
static int membership_post(void) {
    Il2CppClass *object=wl3_class("UnityEngine","Object");
    manager_class=wl3_class("InXile.WL3.NetCode.LobbySystems","LobbyManager2");
    staging_class=wl3_class("InXile.UI.WL3","LobbyPlayerStaging");
    server_class=wl3_class("UnityEngine.Networking","NetworkServer");
    class_type=(const void *(*)(Il2CppClass *))wl3_il2cpp_export("il2cpp_class_get_type");
    type_object=(void *(*)(const void *))wl3_il2cpp_export("il2cpp_type_get_object");
    if(!object || !manager_class || !staging_class || !server_class || !class_type || !type_object)return 0;
    find_m=wl3_method(object,"FindObjectOfType",1);remove_ui_m=wl3_method(staging_class,"RemovePlayer",1);
    interactable_m=wl3_method(wl3_class("UnityEngine.UI","Selectable"),"set_interactable",1);
    return find_m && remove_ui_m && interactable_m &&
        wl3_netmsg_register(LOBBY_LEAVE_MESSAGE,client_departure,WL3_NETMSG_HOST_TO_CLIENT);
}
/* GENERATED MEMBERSHIP SITES */
static const unsigned char staging_disconnect_bytes[]={0x40,0x55,0x41,0x57,0x48,0x83,0xec,0x28,0x80,0x3d,0x13,0xe7,0xc6,0x02,0x00,0x4c,0x8b,0xfa,0x48,0x8b,0xe9,0x75,0x12,0x8b,0x0d,0x2b,0x3b,0x4a,0x02,0xe8,0x1e,0xbe,0x37,0xff};
static const unsigned char manager_disconnect_bytes[]={0x48,0x89,0x74,0x24,0x10,0x57,0x48,0x83,0xec,0x20,0x80,0x3d,0x07,0x46,0xc4,0x02,0x00,0x48,0x8b,0xf2,0x48,0x8b,0xf9,0x75,0x12,0x8b,0x0d,0x05,0x8c,0x47,0x02,0xe8,0x5c,0x1b,0x35,0xff};
static const unsigned char network_disconnect_bytes[]={0x48,0x89,0x5c,0x24,0x08,0x57,0x48,0x83,0xec,0x20,0x80,0x3d,0x69,0xa2,0xd0,0x02,0x00,0x48,0x8b,0xfa,0x48,0x8b,0xd9,0x75,0x12,0x8b,0x0d,0x85,0x2a,0x54,0x02,0xe8,0x0c,0x7f,0x41,0xff};
static const wl3_hook hooks[]={{{"lobby_membership staging_disconnect",0xF752B0,staging_disconnect_bytes,NULL,sizeof(staging_disconnect_bytes),NULL,0},8,(void *)staging_disconnect_detour,&staging_disconnect_original},
{{"lobby_membership manager_disconnect",0xF9F570,manager_disconnect_bytes,NULL,sizeof(manager_disconnect_bytes),NULL,0},5,(void *)manager_disconnect_detour,&manager_disconnect_original},
{{"lobby_membership network_disconnect",0xED91C0,network_disconnect_bytes,NULL,sizeof(network_disconnect_bytes),NULL,0},5,(void *)network_disconnect_detour,&network_disconnect_original}};
static const wl3_offset_check offsets[]={
 {"InXile.UI.WL3","LobbyPlayerStaging","players",0x1D0},
 {"InXile.UI.WL3","LobbyPlayerStaging","launchButton",0x128},
 {"InXile.UI.WL3","LobbyPlayerStaging","serverHasStartedGame",0x1E0},
 {"InXile.WL3.NetCode.LobbySystems","PlaceholderLobbyPlayer","player",0x60},
 {"InXile.WL3.NetCode.LobbySystems","LobbyManager2","Lobby",0x18},
 {"InXile.WL3.NetCode.LobbySystems","Lobby","PlayersInLobby",0x18},
 {"InXile.WL3.NetCode.LobbySystems","Lobby","LocalPlayerReference",0x30},
 {"InXile.WL3","PlayerReference","UniqueId",0x18},
 {"InXile.WL3","PlayerReference","NetworkConnection",0x20},
 {"InXile.WL3","PlayerReference","NetworkConnectionToClient",0x28},
 {"InXile.WL3","PlayerReference","IsServerPlayer",0x32},
 {"UnityEngine.Networking","NetworkConnection","connectionId",0x60},
 {"","WastelandNetworkManager","currentState",0x118}
};
static const char *const deps[]={"lobby_capacity","netmsg_core"};
static wl3_feature lobby_membership={"lobby_membership",WL3_REQUIRES_3P|WL3_MANDATORY,
 NULL,0,hooks,WL3_COUNT(hooks),offsets,WL3_COUNT(offsets),membership_post,deps,WL3_COUNT(deps),0,0};
WL3_REGISTER(lobby_membership);
#endif
