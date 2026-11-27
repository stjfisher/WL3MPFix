#include "own_internal.h"
static wl3_feature own_cleanup;
static void (*cleanup_original)(void *,const MethodInfo *);
/* OnNetworkDestroy tail-jumps here. Remote LocalPlayer cleanup only removes
 * Game.remoteParty, which now contains TWO owners. Character lifetime belongs
 * to the host's party, not the departing connection's LocalPlayer object. */
static void cleanup_detour(void *self,const MethodInfo *m) {
    void *local=NULL;bool server=false,client=false;
    if(wl3_feature_active(&own_cleanup)) {
        wl3_static_get(wl3_class("","LocalPlayer"),"instance",&local);
        wl3_static_get(wl3_class("UnityEngine.Networking","NetworkServer"),"s_Active",&server);
        wl3_static_get(wl3_class("UnityEngine.Networking","NetworkClient"),"s_IsActive",&client);
        if(local && local!=self && (server || client)) {
            wl3_log("own_cleanup preserved all PCs on remote LocalPlayer retirement localFaction=%d",wl3_local_faction());return;
        }
    }
    cleanup_original(self,m);
}
static const char *const deps[]={"own_save","own_trade"};
static const unsigned char cleanup_bytes[]={0x48,0x89,0x5c,0x24,0x8,0x57,0x48,0x83,0xec,0x20,0x80,0x3d,0x91,0xbd,0x1f,0x3,0x0,0x48,0x8b,0xd9,0x75,0x12,0x8b,0xd,0xf8,0x29,0xa9,0x2,0xe8,0x9f,0x4f,0x96,0xff};
static const wl3_hook hooks[]={
{{"cleanup",0x98C130,cleanup_bytes,NULL,sizeof(cleanup_bytes),NULL,0},5,(void *)cleanup_detour,&cleanup_original}
};

static wl3_feature own_cleanup={"own_cleanup",WL3_REQUIRES_3P|WL3_MANDATORY,NULL,0,hooks,WL3_COUNT(hooks),NULL,0,NULL,deps,WL3_COUNT(deps),0,0};
WL3_REGISTER(own_cleanup);
