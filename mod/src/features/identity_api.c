#include "../core/il2cpp.h"
#include "../game/players.h"
#include <string.h>
#define F(type,obj,off) (*(type *)((unsigned char *)(obj)+(off)))
/* Read-only provider remains available in MaxPlayers=2. No GetInstance call:
 * that getter also changes the transport. Static singleton is a managed root. */
static Il2CppClass *network_class,*manager_class;
static Il2CppClass *lobby_parent;
static Il2CppThread *(*thread_current)(void);
static Il2CppClass *(*object_class)(Il2CppObject *);
static bool (*assignable)(Il2CppClass *,Il2CppClass *);
static size_t read_vanilla(wl3_player *out,size_t cap) {
    void *manager=NULL,*lobby;wl3_player p[2]={{0}};size_t l,n=0;int k;
    if(!thread_current || !thread_current() || !out || !cap)return 0;
    if(!wl3_static_get(lobby_parent,"instance",&manager) || !manager)return 0;
    lobby=F(void *,manager,0x18);if(!lobby)return 0;
    p[0].faction=0;p[1].faction=1;p[0].connection_id=p[1].connection_id=-1;
    for(l=0x10;l<=0x28;l+=8) {
        void *list=F(void *,lobby,l),*items;int count,i;
        if(!list)continue;
        if(wl3_field_offset(object_class(list),"_items")!=0x10 || wl3_field_offset(object_class(list),"_size")!=0x18)continue;
        items=F(void *,list,0x10);count=F(int,list,0x18);
        if(!items || count<0 || (size_t)count>F(size_t,items,0x18))continue;
        for(i=0;i<count;++i) {
            void *ref=F(void *,items,0x20+(size_t)i*sizeof(void *)),*conn,*str;int len,j;
            if(!ref)continue;
            k=F(bool,ref,0x32)?0:1;p[k].present=true;
            conn=F(void *,ref,0x28);
            if(conn) { p[k].connection=(uintptr_t)conn;p[k].connection_id=F(int,conn,0x60); }
            str=F(void *,ref,0x18);if(!str)continue;
            len=F(int,str,0x10);if(len<0 || (size_t)len>=sizeof(p[k].reference))continue;
            for(j=0;j<len;++j) { unsigned short c=F(unsigned short,str,0x14+2*(size_t)j);if(c>127)break;p[k].reference[j]=(char)c; }
            p[k].reference[j]=0;
        }
    }
    for(k=0;k<2 && n<cap;++k)if(p[k].present)out[n++]=p[k];
    return n;
}
static int read_local(void) {
    void *manager=NULL;
    if(!thread_current || !thread_current())return -1;
    if(!wl3_static_get(network_class,"singleton",&manager) || !manager || !assignable(manager_class,object_class(manager)))return -1;
    return (int)InterlockedCompareExchange((volatile LONG *)((char *)manager+0x110),0,0);
}
static int post(void) {
    Il2CppClass *(*parent)(Il2CppClass *)=(Il2CppClass *(*)(Il2CppClass *))wl3_il2cpp_export("il2cpp_class_get_parent");
    network_class=wl3_class("UnityEngine.Networking","NetworkManager");manager_class=wl3_class("","WastelandNetworkManager");
    thread_current=(Il2CppThread *(*)(void))wl3_il2cpp_export("il2cpp_thread_current");
    object_class=(Il2CppClass *(*)(Il2CppObject *))wl3_il2cpp_export("il2cpp_object_get_class");
    assignable=(bool (*)(Il2CppClass *,Il2CppClass *))wl3_il2cpp_export("il2cpp_class_is_assignable_from");
    if(parent)lobby_parent=parent(wl3_class("InXile.WL3.NetCode.LobbySystems","LobbyManager2"));
    if(!network_class || !manager_class || !thread_current || !object_class || !assignable || !lobby_parent)return 0;
    wl3_players_set_local_reader(read_local);wl3_players_set_vanilla_reader(read_vanilla);return 1;
}
static const wl3_offset_check offsets[]={
    {"","WastelandNetworkManager","localFaction",0x110},
    {"InXile.WL3.NetCode.LobbySystems","LobbyManager2","Lobby",0x18},
    {"InXile.WL3.NetCode.LobbySystems","Lobby","PendingLobbyPlayers",0x10},
    {"InXile.WL3.NetCode.LobbySystems","Lobby","PlayersInLobby",0x18},
    {"InXile.WL3.NetCode.LobbySystems","Lobby","PendingGameplayPlayers",0x20},
    {"InXile.WL3.NetCode.LobbySystems","Lobby","PlayersInGameplay",0x28},
    {"InXile.WL3","PlayerReference","UniqueId",0x18},
    {"InXile.WL3","PlayerReference","IsServerPlayer",0x32},
    {"InXile.WL3","PlayerReference","NetworkConnectionToClient",0x28},
    {"UnityEngine.Networking","NetworkConnection","connectionId",0x60}
};
static wl3_feature identity_api={"identity_api",0,NULL,0,NULL,0,offsets,WL3_COUNT(offsets),post,NULL,0,0,0};
WL3_REGISTER(identity_api);
