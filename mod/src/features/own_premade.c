#include "own_internal.h"
#include "ui_api.h"
#include <string.h>
static wl3_feature own_premade;
static void (*apply_original)(void *,const MethodInfo *),(*updated_original)(void *,void *,const MethodInfo *);
static const MethodInfo *apply_event,*proceed_event;
static void (*selected_original)(void *,const MethodInfo *);
static unsigned initialized;
static void *(*animator_original)(void *,void *,const MethodInfo *);
static uint32_t third_template;
static void (*items_original)(void *,const MethodInfo *);
static bool (*inventory_original)(void *,void *,void *,void *,const MethodInfo *);
static bool (*weapons_original)(void *,const MethodInfo *);
static const MethodInfo *default_items;
static __declspec(thread) unsigned adding_third;
static void remember_template(void *t) {if(third_template)wl3_gc_free(third_template);third_template=t?wl3_gc_handle(t,0):0;}
static void (*custom_original)(void *,const MethodInfo *);
static bool active(void) {return wl3_feature_active(&own_premade)&&wl3_player_faction_count()==3;}
/* Resolve on every peer, including before the first selection. third_template
 * is a host-only starter-item cache and must not determine client animation. */
static void *third_preset(void *self) {
    void *pairs,*pair,*templates,*template=NULL;size_t n,j;int index;
    pairs=wl3_ui_get(self,"startingCharacterPairs");n=pairs?OF(size_t,pairs,0x18):0;
    if(!n || !wl3_ui_read(self,"selectedIndex",&index) || index<0 || (size_t)index>=n)return NULL;
    for(j=1;j<=n;++j) {
        void *character_name;
        pair=OF(void *,pairs,0x20+(((size_t)index+j)%n)*8);templates=wl3_ui_get(pair,"characterTemplates");
        if(!templates || OF(size_t,templates,0x18)<1)continue;
        template=OF(void *,templates,0x20);character_name=wl3_ui_get(template,"characterName");
        if(character_name && OF(int,character_name,0x10)>0)return template;
    }
    return NULL;
}
static void *animator_detour(void *self,void *pc,const MethodInfo *m) {
    void *template,*controller;
    if(!active() || !pc || OF(int,pc,0x360)!=2)return animator_original(self,pc,m);
    template=third_preset(self);controller=wl3_ui_get(template,"duoSelectionAnimatorOverride");
    if(!controller) {wl3_log("own_premade third preset missing duo animator; preserving original failure");return animator_original(self,pc,m);}
    if(wl3_settings()->debug_hooks) {
        static unsigned logged;
        if(logged++<8) {
            char name[160],anim[160];void *mob_anim=wl3_ui_get(pc,"animManager");bool has=false;
            wl3_ui_utf8(wl3_ui_call(template,"get_name",0,NULL),name,sizeof(name));
            wl3_ui_utf8(wl3_ui_call(controller,"get_name",0,NULL),anim,sizeof(anim));wl3_ui_read(mob_anim,"HasAnimator",&has);
            wl3_log("own_premade third animator local=%d runtime=2 original=%p hasAnimator=%d animator=%p template=%s controller=%s",wl3_local_faction(),animator_original(self,pc,m),has,wl3_ui_get(mob_anim,"animator"),name,anim);
        }
    }
    return controller;
}
static void apply_detour(void *self,const MethodInfo *m) {
    void *name,*e,*args[2],*template;int slot=2;bool ok;
    if(wl3_own_creation_resume_active()) {wl3_log("creation_resume suppressed preset reset");return;}
    if(!active()) {apply_original(self,m);return;}
    initialized=0;apply_original(self,m);
    if(wl3_local_faction()!=0)return;
    template=third_preset(self);
    if(!template) {wl3_log("own_premade no named third preset; initialization remains pending");return;}
    remember_template(template);name=wl3_ui_call(template,"get_name",0,NULL);if(!name)return;
    args[0]=&slot;args[1]=name;e=own_invoke(apply_event,NULL,args,&ok);if(ok)own_publish(e,true);
}
static void selected_detour(void *self,const MethodInfo *m) {
    bool applied=false;
    if(active() && wl3_local_faction()==0 && wl3_ui_read(self,"hasAppliedPCData",&applied) && !applied)apply_detour(self,NULL);
    selected_original(self,m);
}
static void custom_detour(void *self,const MethodInfo *m) {
    void *pair,*templates,*name,*e,*args[2];int slot=2;bool ok;
    if(wl3_own_creation_resume_active())return;
    if(!active()) {custom_original(self,m);return;}
    initialized=0;custom_original(self,m);
    if(wl3_local_faction()!=0)return;
    pair=wl3_ui_get(self,"customCharacterPair");templates=wl3_ui_get(pair,"characterTemplates");
    if(!templates || OF(size_t,templates,0x18)<1)return;
    name=wl3_ui_call(OF(void *,templates,0x20),"get_name",0,NULL);if(!name)return;
    args[0]=&slot;args[1]=name;e=own_invoke(apply_event,NULL,args,&ok);if(ok)own_publish(e,true);
}
static void updated_detour(void *self,void *e,const MethodInfo *m) {
    int id,count=0,i;bool ok;void *event;
    if(!active()) {updated_original(self,e,m);return;}
    if(!wl3_ui_read(e,"<PcRuntimeId>k__BackingField",&id) || id<0 || id>2)return;
    if(OF(int,self,0x1c8)==0)initialized=0;
    if(initialized&(1u<<id))return;initialized|=1u<<id;
    for(i=0;i<3;++i)if(initialized&(1u<<i))++count;OF(int,self,0x1c8)=count;
    if(count==3 && OF(bool,self,0x1cc) && wl3_local_faction()==0) {event=own_invoke(proceed_event,NULL,NULL,&ok);if(ok)own_publish(event,true);}
}
static void items_detour(void *self,const MethodInfo *m) {
    if(!active()) {items_original(self,m);return;}
    ++adding_third;__try {items_original(self,m);} __finally {--adding_third;}
}
static bool inventory_detour(void *self,void *host,void *client,void *callback,const MethodInfo *m) {
    void *t=wl3_gc_target(third_template),*extra,*args[2];int level=1;size_t a,b,i;bool ok,result;Il2CppArray *combined;uint32_t er,cr;
    if(!active() || !adding_third || !t)return inventory_original(self,host,client,callback,m);
    args[0]=t;args[1]=&level;extra=own_invoke(default_items,NULL,args,&ok);if(!ok || !extra)return false;
    a=host?OF(size_t,host,0x18):0;b=OF(size_t,extra,0x18);if(a>4096 || b>4096)return false;
    er=wl3_gc_handle(extra,0);if(!er)return false;
    combined=wl3_array_new(wl3_class("InXile.SaveLoad.SaveDatas","ItemData"),a+b);if(!combined) {wl3_gc_free(er);return false;}
    cr=wl3_gc_handle((Il2CppObject *)combined,0);if(!cr) {wl3_gc_free(er);return false;}
    for(i=0;i<a+b;++i)wl3_store_reference((Il2CppObject *)combined,(void **)((char *)combined+0x20+i*8),i<a?OF(void *,host,0x20+i*8):OF(void *,extra,0x20+(i-a)*8));
    result=inventory_original(self,combined,client,callback,m);wl3_gc_free(cr);wl3_gc_free(er);return result;
}
static bool weapons_detour(void *self,const MethodInfo *m) {
    int state;void *window,*giver,*pcs[1],*args[2],*routine;bool ok;
    if(!active() || !wl3_gc_target(third_template))return weapons_original(self,m);
    if(wl3_field_offset(own_class(self),"<>1__state")!=0x10)return weapons_original(self,m);
    state=OF(int,self,0x10);
    if(state==3) {OF(int,self,0x10)=-1;return false;}
    if(state!=2)return weapons_original(self,m);
    window=wl3_ui_get(self,"<>4__this");giver=wl3_ui_get(window,"specializationEquipmentGiver");
    if(wl3_own_pcs(232,pcs,1)!=1 || !giver)return weapons_original(self,m);
    args[0]=pcs[0];args[1]=wl3_gc_target(third_template);
    routine=own_invoke(own_method(own_class(giver),"GiveDefaultItems",2),giver,args,&ok);
    if(!ok || !routine)return weapons_original(self,m);
    if(!wl3_ui_store(self,"<>2__current",routine))return weapons_original(self,m);
    OF(int,self,0x10)=3;return true;
}
static int post(void) {
    apply_event=wl3_method(wl3_class("","ServerEventInfo_RequestApplyCharacterTemplateToPC"),"Create",2);
    proceed_event=wl3_method(wl3_class("","GlobalEventInfo_ProceedToCharacterCreation"),"Create",0);
    default_items=wl3_method(wl3_class("InXile.Character","SpecializationEquipmentGiver"),"GetDefaultItemsForSpecialization",2);
    return apply_event && proceed_event && default_items;
}
static const wl3_offset_check offsets[]={
    {"","Pc","runtimeUniqueId",0x360},
    {"","SpecializationCharacterTemplate","duoSelectionAnimatorOverride",0x130},
    {"InXile.UI.WL3","SelectCharacterPairWindow","characterInitialized",0x1c8},
    {"InXile.UI.WL3","SelectCharacterPairWindow","initializingCharacters",0x1cc}
};
static const char *const deps[]={"own_spawn","own_runtime","ui_api"};
static const unsigned char apply_bytes[]={0x40,0x53,0x48,0x83,0xec,0x20,0x48,0x8b,0x91,0xf8,0x0,0x0,0x0,0xc6,0x81,0xe0,0x1,0x0,0x0,0x1,0x48,0x85,0xd2,0xf,0x84,0xb2,0x0,0x0,0x0,0x48,0x63,0x81,0xc0,0x1,0x0,0x0};
static const unsigned char updated_bytes[]={0x48,0x83,0xec,0x28,0xff,0x81,0xc8,0x1,0x0,0x0,0x83,0xb9,0xc8,0x1,0x0,0x0,0x2,0x75,0x3a,0x80,0xb9,0xcc,0x1,0x0,0x0,0x0,0x74,0x31,0x33,0xd2,0xe8,0xbd,0xf0,0xff,0xff};
static const unsigned char custom_bytes[]={0x40,0x53,0x48,0x83,0xec,0x20,0x48,0x8b,0x99,0xf0,0x0,0x0,0x0,0x48,0x85,0xdb,0xf,0x84,0xa5,0x0,0x0,0x0,0x48,0x8b,0x5b,0x20,0xc7,0x81,0xc8,0x1,0x0,0x0,0x0,0x0,0x0,0x0};
static const unsigned char selected_bytes[]={0x40,0x53,0x48,0x83,0xec,0x20,0x33,0xd2,0x48,0x8b,0xd9,0xe8,0x70,0xf0,0xff,0xff,0x84,0xc0,0xf,0x84,0xf,0x1,0x0,0x0,0x80,0xbb,0xe0,0x1,0x0,0x0,0x0,0x48,0x89,0x7c,0x24,0x30};
static const unsigned char items_bytes[]={0x40,0x56,0x48,0x83,0xec,0x30,0x80,0x3d,0x62,0x2f,0x5,0x3,0x0,0x48,0x8b,0xf1,0x75,0x12,0x8b,0xd,0x9c,0x20,0x89,0x2,0xe8,0xc3,0x28,0x76,0xff,0xc6,0x5,0x4b,0x2f,0x5,0x3,0x1};
static const unsigned char inventory_bytes[]={0x48,0x89,0x5c,0x24,0x18,0x48,0x89,0x6c,0x24,0x20,0x56,0x57,0x41,0x57,0x48,0x83,0xec,0x20,0x80,0x3d,0x72,0xf,0x3a,0x3,0x0,0x4d,0x8b,0xf9,0x49,0x8b,0xf8,0x48,0x8b,0xf2};
static const unsigned char weapons_bytes[]={0x48,0x89,0x5c,0x24,0x18,0x57,0x48,0x83,0xec,0x20,0x80,0x3d,0x23,0xc2,0x3,0x3,0x0,0x48,0x8b,0xd9,0x75,0x12,0x8b,0xd,0x24,0xdd,0x87,0x2,0xe8,0x7f,0xbb,0x74,0xff};
static const unsigned char animator_bytes[]={0x48,0x83,0xec,0x28,0x4c,0x8b,0x81,0xf8,0x0,0x0,0x0,0x4d,0x85,0xc0,0x74,0x53,0x48,0x63,0x81,0xc0,0x1,0x0,0x0,0x41,0x3b,0x40,0x18,0x73,0x4c,0x49,0x8b,0x4c,0xc0,0x20};
static const wl3_hook hooks[]={
{{"animator",0xB8EC30,animator_bytes,NULL,sizeof(animator_bytes),NULL,0},11,(void *)animator_detour,&animator_original},
{{"items",0xB8E810,items_bytes,NULL,sizeof(items_bytes),NULL,0},6,(void *)items_detour,&items_original},
{{"inventory",0x7E5CD0,inventory_bytes,NULL,sizeof(inventory_bytes),NULL,0},5,(void *)inventory_detour,&inventory_original},
{{"weapons",0xBA5550,weapons_bytes,NULL,sizeof(weapons_bytes),NULL,0},5,(void *)weapons_detour,&weapons_original},
{{"selected",0xB90030,selected_bytes,NULL,sizeof(selected_bytes),NULL,0},6,(void *)selected_detour,&selected_original},
{{"custom",0xB90F80,custom_bytes,NULL,sizeof(custom_bytes),NULL,0},6,(void *)custom_detour,&custom_original},
{{"apply",0xB8E0C0,apply_bytes,NULL,sizeof(apply_bytes),NULL,0},6,(void *)apply_detour,&apply_original},
{{"updated",0xB8FFD0,updated_bytes,NULL,sizeof(updated_bytes),NULL,0},10,(void *)updated_detour,&updated_original}
};

static wl3_feature own_premade={"own_premade",WL3_REQUIRES_3P|WL3_MANDATORY,NULL,0,hooks,WL3_COUNT(hooks),offsets,WL3_COUNT(offsets),post,deps,WL3_COUNT(deps),0,0};
WL3_REGISTER(own_premade);
