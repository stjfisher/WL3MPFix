#include "own_internal.h"
#include "ui_api.h"
static wl3_feature own_recruit;
static void (*hire_original)(int,void *,const MethodInfo *);
static bool (*remove_original)(void *,void *,const MethodInfo *);
static const MethodInfo *add_method;
static void hire_detour(int companion,void *npc,const MethodInfo *m) {
    void *local=NULL,*input,*args[3];int f=wl3_local_faction();bool ok;
    if(!wl3_feature_active(&own_recruit)) {hire_original(companion,npc,m);return;}
    if(!wl3_is_player_faction(f))return;
    wl3_static_get(wl3_class("","LocalPlayer"),"instance",&local);input=wl3_ui_get(local,"input");if(!input)return;
    args[0]=npc;args[1]=&companion;args[2]=&f;own_invoke(add_method,input,args,&ok);
    if(!ok)wl3_log("own_recruit failed companion request faction=%d",f);
}
static bool remove_detour(void *self,void *pc,const MethodInfo *m) {
    void *all[WL3_OWN_MAX];size_t n,i;int rangers=0;
    if(wl3_feature_active(&own_recruit) && wl3_own_is_ranger(pc)) {
        n=wl3_own_pcs(wl3_own_faction(pc),all,WL3_OWN_MAX);
        if(n>WL3_OWN_MAX)return false;
        for(i=0;i<n;++i)if(wl3_own_is_ranger(all[i]))++rangers;
        if(rangers<=1)return false;
    }
    return remove_original(self,pc,m);
}
static int post(void) {add_method=wl3_method(wl3_class("","LocalPlayerPartyInput"),"CallCmdAddCnpcToParty",3);return add_method!=NULL;}
static const char *const deps[]={"own_runtime","ui_api"};
static const wl3_offset_check offsets[]={{"","Pc","companionId",0x438}};
static const unsigned char hire_bytes[]={0x48,0x89,0x74,0x24,0x10,0x57,0x48,0x83,0xec,0x30,0x80,0x3d,0x2,0xb3,0xa,0x3,0x0,0x48,0x8b,0xfa,0x8b,0xf1,0x75,0x12,0x8b,0xd,0xae,0xe,0x8f,0x2,0xe8,0x2d,0xaf,0x7b,0xff};
static const unsigned char remove_bytes[]={0x48,0x89,0x5c,0x24,0x20,0x41,0x56,0x48,0x83,0xec,0x20,0x80,0x3d,0xce,0xd4,0x19,0x3,0x0,0x48,0x8b,0xda,0x4c,0x8b,0xf1,0x75,0x12,0x8b,0xd,0x6c,0x30,0xb0,0x2};
static const wl3_hook hooks[]={
{{"hire",0xB361A0,hire_bytes,NULL,sizeof(hire_bytes),NULL,0},5,(void *)hire_detour,&hire_original},
{{"remove",0x9EADC0,remove_bytes,NULL,sizeof(remove_bytes),NULL,0},5,(void *)remove_detour,&remove_original}
};

static wl3_feature own_recruit={"own_recruit",WL3_REQUIRES_3P|WL3_MANDATORY,NULL,0,hooks,WL3_COUNT(hooks),offsets,WL3_COUNT(offsets),post,deps,WL3_COUNT(deps),0,0};
WL3_REGISTER(own_recruit);
