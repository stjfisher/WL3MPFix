/* CombatZone.round (+D4) is server-local in vanilla: no SyncVar and no round
 * argument in RpcSelectNextGroup. Mirror the authoritative integer in 3P mode
 * through the shared registry; never infer rounds from faction changes. */
#include "../core/il2cpp.h"
#include "../game/netmsg.h"
#include <string.h>
#define F(t,o,n) (*(t *)((char *)(o)+(n)))
#define ROUND_MSG 0x7ea0
static wl3_feature identity_rounds;
static Il2CppClass *server_class;
static const MethodInfo *find_all_m,*identity_m,*find_local_m,*component_m;
static uint32_t zone_type;
static ULONGLONG last_tick;
static void receive_round(void *conn,const unsigned char *data,size_t len) {
    uint32_t id;int32_t round;void *object,*zone;
    if(!wl3_feature_active(&identity_rounds) || len!=8 || wl3_netmsg_sender_faction(conn)!=0)return;
    memcpy(&id,data,4);memcpy(&round,data+4,4);
    if(!id || round<0 || round>1000000)return;
    object=((void *(*)(uint32_t,const MethodInfo *))wl3_method_pointer(find_local_m))(id,find_local_m);
    if(!object)return;
    zone=((void *(*)(void *,void *,const MethodInfo *))wl3_method_pointer(component_m))(object,wl3_gc_target(zone_type),component_m);
    if(zone)F(int,zone,0xd4)=round;
}
void wl3_identity_rounds_tick(void) {
    unsigned char active=0;void *zones;size_t i,n;ULONGLONG now=GetTickCount64();
    if(!wl3_feature_active(&identity_rounds) || now-last_tick<1000)return;
    last_tick=now;
    if(!wl3_static_get(server_class,"s_Active",&active) || !active)return;
    zones=((void *(*)(void *,const MethodInfo *))wl3_method_pointer(find_all_m))(wl3_gc_target(zone_type),find_all_m);
    n=zones?F(size_t,zones,0x18):0;
    for(i=0;i<n;++i) {
        void *zone=F(void *,zones,0x20+i*sizeof(void *)),*identity;uint32_t id;int32_t round;unsigned char packet[8];
        if(!zone || !F(unsigned char,zone,0x4a))continue;
        identity=((void *(*)(void *,const MethodInfo *))wl3_method_pointer(identity_m))(zone,identity_m);
        if(!identity || !(id=F(uint32_t,identity,0x34)))continue;
        round=F(int32_t,zone,0xd4);memcpy(packet,&id,4);memcpy(packet+4,&round,4);
        wl3_netmsg_broadcast_to_clients(ROUND_MSG,packet,sizeof(packet),NULL);
    }
}
static int post(void) {
    const void *(*type)(Il2CppClass *)=(const void *(*)(Il2CppClass *))wl3_il2cpp_export("il2cpp_class_get_type");
    Il2CppObject *(*object)(const void *)=(Il2CppObject *(*)(const void *))wl3_il2cpp_export("il2cpp_type_get_object");
    const MethodInfo *(*next)(Il2CppClass *,void **)=(const MethodInfo *(*)(Il2CppClass *,void **))wl3_il2cpp_export("il2cpp_class_get_methods");
    const MethodInfo *m;void *it=NULL;Il2CppClass *c=wl3_class("UnityEngine","GameObject");
    if(!type || !object || !next || !c)return 0;
    while((m=next(c,&it))!=NULL)if(wl3_method_pointer(m)==wl3_rva(0x2299b90))component_m=m;
    server_class=wl3_class("UnityEngine.Networking","NetworkServer");
    find_all_m=wl3_method(wl3_class("UnityEngine","Object"),"FindObjectsOfType",1);
    identity_m=wl3_method(wl3_class("UnityEngine.Networking","NetworkBehaviour"),"get_netIdentity",0);
    find_local_m=wl3_method(wl3_class("UnityEngine.Networking","ClientScene"),"FindLocalObject",1);
    zone_type=wl3_gc_handle(object(type(wl3_class("","CombatZone"))),0);
    return server_class && find_all_m && identity_m && find_local_m && component_m && zone_type && wl3_netmsg_register(ROUND_MSG,receive_round,WL3_NETMSG_HOST_TO_CLIENT);
}
static const wl3_offset_check offsets[]={
 {"","CombatZone","round",0xd4},{"","CombatZone","inCombat",0x4a},{"UnityEngine.Networking","NetworkIdentity","m_NetId",0x34}
};
static const char *const deps[]={"netmsg_core","identity_assign"};
static wl3_feature identity_rounds={"identity_rounds",WL3_REQUIRES_3P|WL3_MANDATORY,NULL,0,NULL,0,offsets,WL3_COUNT(offsets),post,deps,WL3_COUNT(deps),0,0};
WL3_REGISTER(identity_rounds);
