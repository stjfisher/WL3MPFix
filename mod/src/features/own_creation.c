#include "own_internal.h"
#include "ui_api.h"
static wl3_feature own_creation;
static void (*display_original)(void *,void *,const MethodInfo *);
static bool (*complete_original)(void *,const MethodInfo *),(*remcomplete_original)(void *,const MethodInfo *);
static bool remcomplete_detour(void *self,const MethodInfo *m) {
    void *a;size_t i,n;unsigned seen=0,need=own_present();int local=wl3_local_faction();
    if(!wl3_feature_active(&own_creation) || !wl3_player_present(232))return remcomplete_original(self,m);
    if(wl3_own_slot(local)<0)return false;need&=~(1u<<wl3_own_slot(local));a=wl3_ui_get(self,"createdPCs");n=a?OF(size_t,a,0x18):0;
    for(i=0;i<n;++i) {int f=wl3_own_faction(OF(void *,a,0x20+i*8)),slot=wl3_own_slot(f);if(slot>=0 && f!=local)seen|=1u<<slot;}
    return (seen&need)==need;
}
static bool complete_detour(void *self,const MethodInfo *m) {
    void *box;bool ok;
    if(!wl3_feature_active(&own_creation) || !wl3_player_present(232))return complete_original(self,m);
    box=own_invoke(own_method(own_class(self),"AreAllLocalCharactersComplete",0),self,NULL,&ok);
    return ok && box && *(bool *)wl3_ui_unbox(box) && remcomplete_detour(self,NULL);
}
/* Called before the existing OnEnable allocates its navigation list. */
void wl3_own_creation_prepare(void *self) {
    void *a,*source,*t,*parent,*copy;Il2CppArray *next;uint32_t root;size_t i;
    if(!wl3_feature_active(&own_creation) || !wl3_player_present(232))return;
    a=wl3_ui_get(self,"characterDisplays");if(!a || OF(size_t,a,0x18)!=2)return;
    source=OF(void *,a,0x28);t=wl3_ui_call(source,"get_transform",0,NULL);parent=wl3_ui_call(t,"get_parent",0,NULL);
    copy=wl3_ui_clone(source,parent,"WL3ThirdPlayerCreation",-260.0f);if(!copy)return;
    root=wl3_gc_handle(copy,0);if(!root)return;
    next=wl3_array_new(wl3_class("InXile.UI.WL3","LobbyCharacterDisplay"),3);
    if(next) {
        for(i=0;i<2;++i)wl3_store_reference((Il2CppObject *)next,(void **)((char *)next+0x20+i*8),OF(void *,a,0x20+i*8));
        wl3_store_reference((Il2CppObject *)next,(void **)((char *)next+0x30),copy);wl3_ui_store(self,"characterDisplays",next);
    }
    wl3_gc_free(root);
}
static void display_detour(void *self,void *pc,const MethodInfo *m) {
    void *a,*displays,*display,*args[2];int f=wl3_own_faction(pc),local=wl3_local_faction(),index;bool editable;
    if(!wl3_feature_active(&own_creation) || !wl3_player_present(232)) {display_original(self,pc,m);return;}
    if(!pc || !wl3_is_player_faction(f))return;
    index=f==local?0:f==(local==0?1:0)?1:2;
    displays=wl3_ui_get(self,"characterDisplays");if(!displays || OF(size_t,displays,0x18)<3)return;
    a=wl3_ui_get(self,"createdPCs");
    if(!a || OF(size_t,a,0x18)<3) {
        Il2CppArray *next=wl3_array_new(wl3_class("","Pc"),3);size_t i,n=a?OF(size_t,a,0x18):0;
        if(!next)return;
        for(i=0;i<n && i<3;++i)wl3_store_reference((Il2CppObject *)next,(void **)((char *)next+0x20+i*8),OF(void *,a,0x20+i*8));
        wl3_ui_store(self,"createdPCs",next);a=next;
    }
    display=OF(void *,displays,0x20+(size_t)index*8);editable=index==0;
    args[0]=pc;args[1]=&editable;own_call(display,"PopulateData",2,args);
    wl3_store_reference(a,(void **)((char *)a+0x20+(size_t)index*8),pc);
}
static const char *const deps[]={"own_runtime","ui_api"};
static const unsigned char display_bytes[]={0x48,0x89,0x5c,0x24,0x8,0x48,0x89,0x6c,0x24,0x10,0x48,0x89,0x74,0x24,0x18,0x48,0x89,0x7c,0x24,0x20,0x41,0x56,0x48,0x83,0xec,0x20,0x48,0x8b,0xea,0x48,0x8b,0xf9,0x48,0x85,0xd2,0xf,0x84,0x74,0x1,0x0,0x0,0x80,0x3d,0x38,0x3a,0x2,0x3,0x0,0x8b,0x9a,0x64,0x1,0x0,0x0,0x75,0x12,0x8b,0xd,0x12,0x85,0x85,0x2,0xe8,0x9d,0x31,0x73,0xff};
static const unsigned char complete_bytes[]={0x48,0x89,0x5c,0x24,0x18,0x55,0x56,0x41,0x54,0x41,0x55,0x41,0x57,0x48,0x83,0xec,0x20,0x33,0xd2,0x48,0x8b,0xe9,0xe8,0x45,0x1,0x0,0x0,0x80,0x3d,0x64,0x48,0x2,0x3,0x0};
static const unsigned char remcomplete_bytes[]={0x48,0x89,0x5c,0x24,0x18,0x55,0x57,0x41,0x57,0x48,0x83,0xec,0x20,0x80,0x3d,0xa2,0x45,0x2,0x3,0x0,0x48,0x8b,0xe9,0x75,0x12,0x8b,0xd,0xb9,0x8f,0x85,0x2,0xe8,0xc,0x3d,0x73,0xff};
static const wl3_hook hooks[]={
{{"complete",0xBBD0F0,complete_bytes,NULL,sizeof(complete_bytes),NULL,0},5,(void *)complete_detour,&complete_original},
{{"remcomplete",0xBBD3C0,remcomplete_bytes,NULL,sizeof(remcomplete_bytes),NULL,0},5,(void *)remcomplete_detour,&remcomplete_original},
{{"display",0xBBDF10,display_bytes,NULL,sizeof(display_bytes),NULL,0},5,(void *)display_detour,&display_original}
};

static wl3_feature own_creation={"own_creation",WL3_REQUIRES_3P|WL3_MANDATORY,NULL,0,hooks,WL3_COUNT(hooks),NULL,0,NULL,deps,WL3_COUNT(deps),0,0};
WL3_REGISTER(own_creation);
