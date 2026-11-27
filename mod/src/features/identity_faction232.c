#include "../core/il2cpp.h"
#include "../game/players.h"
#include <string.h>
#define F(type,obj,off) (*(type *)((unsigned char *)(obj)+(off)))
/* Layouts: dump/il2cpp.h FactionManager_Fields / FactionTemplate_Fields.
 * Evidence: re/out/fac_init.c and t05-identity_core.c. */
static wl3_feature identity_faction232;
static Il2CppClass *fm_class,*template_class,*int_class,*bits_class;
static const MethodInfo *instantiate_method,*effective_method,*party_method[2];
static const MethodInfo *component_method;
static uint32_t pc_type_root;
static const MethodInfo *(*virtual_method)(Il2CppObject *,const MethodInfo *);
static void (*ctor_original)(void *,const MethodInfo *);
static void (*init_original)(void *,const MethodInfo *);
static bool (*hate_original)(void *,int,int,const MethodInfo *);
static void (*override_original)(void *,int,int,bool,const MethodInfo *);
static bool (*ally_original)(void *,const MethodInfo *);
static bool (*mob_original)(void *,void *,bool,const MethodInfo *);
static int (*effective_original)(void *,int,const MethodInfo *);
static bool (*exists_original)(void *,int,int,bool *,const MethodInfo *);
static bool (*fastoverride_original)(void *,int,int,const MethodInfo *);
static __declspec(thread) int in_mob_query;
static int (*player_original)(void *,void *,const MethodInfo *);
static int player_detour(void *self,void *object,const MethodInfo *m) {
    int result=player_original(self,object,m);
    if(wl3_feature_active(&identity_faction232) && object && result==1 && wl3_local_faction()==232) {
        void *pc=((void *(*)(void *,void *,const MethodInfo *))wl3_method_pointer(component_method))(object,wl3_gc_target(pc_type_root),component_method);
        if(!pc)return 232;
    }
    return result;
}
static size_t length(void *a) { return a?F(size_t,a,0x18):0; }
static void ctor_detour(void *self,const MethodInfo *method) {
    if(wl3_feature_active(&identity_faction232)) {
        int n=233;
        if(!wl3_static_set(fm_class,"numberOfFactions",&n)) {
            wl3_fail_closed("identity_faction232 cannot set numberOfFactions; restart required");
            return;
        }
    }
    ctor_original(self,method);
}
/* Allocate/copy all replacements before publishing any of them. Strong roots survive
 * allocations. Reference array elements and field stores use the runtime barrier. */
static bool grow(void *self) {
    const size_t offsets[5]={0x18,0x40,0x28,0x30,0x38};
    const size_t strides[5]={sizeof(void *),sizeof(int),32,32,32};
    Il2CppClass *classes[5]={template_class,int_class,bits_class,bits_class,bits_class};
    void *old[5],*arr[5]={0},*clone=NULL; uint32_t roots[6]={0}; size_t i,j; bool ok=false;
    for(i=0;i<5;++i) old[i]=F(void *,self,offsets[i]);
    wl3_log("identity_faction232 serialized lengths factions=%zu parents=%zu hate=%zu existence=%zu override=%zu",
        length(old[0]),length(old[1]),length(old[2]),length(old[3]),length(old[4]));
    if(length(old[0])<2 || length(old[0])>233)return false;
    if(length(old[0])==233 && F(void *,old[0],0x20+232*sizeof(void *)))return true;
    { void *source=F(void *,old[0],0x28);
      if(!source || F(int,source,0x20)!=1)return false;
      clone=((void *(*)(void *,const MethodInfo *))wl3_method_pointer(instantiate_method))(source,instantiate_method);
      if(!clone || clone==source)return false;
      roots[5]=wl3_gc_handle(clone,0); if(!roots[5])return false;
      F(int,clone,0x20)=232; F(int,clone,0x30)=232;
      /* hatesParty / hates are cloned exactly, preserving guest A's semantics. */
      { Il2CppString *name=wl3_string_new("RemotePlayerB");
        if(!name || !wl3_store_reference(clone,(void **)((char *)clone+0x18),name))goto cleanup;
      }
    }
    for(i=0;i<5;++i) {
        size_t count=length(old[i]);
        if(count>233)goto cleanup;
        arr[i]=wl3_array_new(classes[i],233);
        if(!arr[i])goto cleanup;
        roots[i]=wl3_gc_handle(arr[i],0);if(!roots[i])goto cleanup;
        if(i==0) {
            for(j=0;j<count;++j) if(!wl3_store_reference(arr[i],(void **)((char *)arr[i]+0x20+j*sizeof(void *)),F(void *,old[i],0x20+j*sizeof(void *))))goto cleanup;
            if(!wl3_store_reference(arr[i],(void **)((char *)arr[i]+0x20+232*sizeof(void *)),clone))goto cleanup;
        } else if(count) memcpy((char *)arr[i]+0x20,(char *)old[i]+0x20,count*strides[i]);
    }
    for(i=0;i<5;++i) if(!wl3_store_reference(self,(void **)((char *)self+offsets[i]),arr[i])) {
        /* Bridge export preflight makes failure here unexpected; restore all fields. */
        for(j=0;j<i;++j)wl3_store_reference(self,(void **)((char *)self+offsets[j]),old[j]);
        goto cleanup;
    }
    ok=true;
    wl3_log("identity_faction232 created faction=232 parent=232; template cloned from RemotePlayer; numberOfFactions=233; arrays=233,233,233,233,233");
cleanup:
    for(i=0;i<6;++i)if(roots[i])wl3_gc_free(roots[i]);
    return ok;
}
static void init_detour(void *self,const MethodInfo *method) {
    if(wl3_feature_active(&identity_faction232) && !grow(self)) {
        /* Keep native initialization within the unextended arrays, but never
         * downgrade the process: installed raw 3P patches cannot be uninstalled live. */
        int n=232;wl3_static_set(fm_class,"numberOfFactions",&n);
        wl3_fail_closed("identity_faction232 template allocation/validation failed; restart required");
    }
    init_original(self,method);
}
static bool hate_detour(void *self,int a,int b,const MethodInfo *m) {
    if(wl3_feature_active(&identity_faction232)) {
        if(wl3_is_player_faction(a) && wl3_is_player_faction(b))return false;
        if(a==232)a=1;
        if(b==232)b=1;
    }
    return hate_original(self,a,b,m);
}
static void override_detour(void *self,int a,int b,bool hate,const MethodInfo *m) {
    if(wl3_feature_active(&identity_faction232)) {
        if(wl3_is_player_faction(a) && wl3_is_player_faction(b))return;
        /* Faction 1 and 232 must have identical override semantics. The party
         * query uses faction zero; scripts already use zero for party hostility. */
        if(a==232)a=1;
        if(b==232)b=1;
    }
    override_original(self,a,b,hate,m);
}
static bool exists_detour(void *self,int a,int b,bool *hate,const MethodInfo *m) {
    if(wl3_feature_active(&identity_faction232)) {
        if(wl3_is_player_faction(a) && wl3_is_player_faction(b)) { if(hate)*hate=false;return true; }
        if(a==232)a=1;
        if(b==232)b=1;
    }
    return exists_original(self,a,b,hate,m);
}
static bool fastoverride_detour(void *self,int a,int b,const MethodInfo *m) {
    if(wl3_feature_active(&identity_faction232)) {
        if(wl3_is_player_faction(a) && wl3_is_player_faction(b))return false;
        if(a==232)a=1;
        if(b==232)b=1;
    }
    return fastoverride_original(self,a,b,m);
}
static int effective_detour(void *self,int f,const MethodInfo *m) {
    int result=effective_original(self,f,m);
    return wl3_feature_active(&identity_faction232) && in_mob_query && result==232?1:result;
}
static bool ally_detour(void *self,const MethodInfo *m) {
    if(wl3_feature_active(&identity_faction232) && self && F(int,self,0x164)==232 && F(int,self,0x498)!=-1)return true;
    return ally_original(self,m);
}
static bool hates_party(void *mob,bool override) {
    const MethodInfo *m=virtual_method(mob,party_method[override?1:0]);
    return ((bool (*)(void *,const MethodInfo *))wl3_method_pointer(m))(mob,m);
}
static bool mob_detour(void *self,void *target,bool override,const MethodInfo *m) {
    int a,b;bool result;
    if(!wl3_feature_active(&identity_faction232) || !self || !target)return mob_original(self,target,override,m);
    a=F(int,self,0x164); b=F(int,target,0x164);
    if(wl3_is_player_faction(a) && wl3_is_player_faction(b))return false;
    if(override && F(void *,self,0xf8))a=((int (*)(void *,int,const MethodInfo *))wl3_method_pointer(effective_method))(F(void *,self,0xf8),a,effective_method);
    if(a==232 || (b==232 && (a==0 || a==1 || a==88)))return hates_party(target,override);
    if(b==232)return hates_party(self,override);
    /* Original keeps NPC status-effect/perk logic, including hacked robots. The
     * faction query hook maps effective 232 to party semantics without modifying
     * either Mob's ownership field. */
    ++in_mob_query;
    __try { result=mob_original(self,target,override,m); }
    __finally { --in_mob_query; }
    return result;
}
static const wl3_offset_check offsets[]={
    {"","FactionManager","factions",0x18},{"","FactionManager","factionParents",0x40},
    {"","FactionManager","factionHateFlags",0x28},{"","FactionManager","factionHateOverrideExistenceFlags",0x30},
    {"","FactionManager","factionHateOverrideFlags",0x38},{"","FactionTemplate","factionName",0x18},
    {"","FactionTemplate","faction",0x20},{"","FactionTemplate","hatesParty",0x24},
    {"","FactionTemplate","hates",0x28},{"","FactionTemplate","parent",0x30},
    {"","Mob","faction",0x164},{"","Mob","statusEffects",0xf8},{"","Npc","spawnedByAbilityHash",0x498}
};
static int post(void) {
    fm_class=wl3_class("","FactionManager");template_class=wl3_class("","FactionTemplate");
    int_class=wl3_class("System","Int32");bits_class=wl3_class("","BitArray256");
    /* Generic Instantiate<T>(T) has the same name/arity. Select the verified
     * nongeneric Object overload by its native RVA while retaining MethodInfo. */
    { const MethodInfo *(*next)(Il2CppClass *,void **)=(const MethodInfo *(*)(Il2CppClass *,void **))wl3_il2cpp_export("il2cpp_class_get_methods");
      void *it=NULL;const MethodInfo *m;Il2CppClass *c=wl3_class("UnityEngine","Object");
      if(next && c)while((m=next(c,&it))!=NULL)if(wl3_method_pointer(m)==wl3_rva(0x2544300)) { instantiate_method=m;break; }
      it=NULL;c=wl3_class("UnityEngine","GameObject");
      if(next && c)while((m=next(c,&it))!=NULL)if(wl3_method_pointer(m)==wl3_rva(0x2299b90)) { component_method=m;break; }
      { const void *(*class_type)(Il2CppClass *)=(const void *(*)(Il2CppClass *))wl3_il2cpp_export("il2cpp_class_get_type");
        Il2CppObject *(*type_object)(const void *)=(Il2CppObject *(*)(const void *))wl3_il2cpp_export("il2cpp_type_get_object");
        if(class_type && type_object)pc_type_root=wl3_gc_handle(type_object(class_type(wl3_class("","Pc"))),0);
      }
    }
    effective_method=wl3_method(wl3_class("","StatusEffects"),"GetEffectiveFaction",1);
    party_method[0]=wl3_method(wl3_class("","Mob"),"HatesParty",0);
    party_method[1]=wl3_method(wl3_class("","Mob"),"HatesPartyWithOverrideCheck",0);
    virtual_method=(const MethodInfo *(*)(Il2CppObject *,const MethodInfo *))wl3_il2cpp_export("il2cpp_object_get_virtual_method");
    return fm_class && template_class && int_class && bits_class && instantiate_method && component_method && pc_type_root && effective_method && party_method[0] && party_method[1] && virtual_method && wl3_il2cpp_export("il2cpp_gc_wbarrier_set_field") && wl3_il2cpp_export("il2cpp_gchandle_new");
}
/* Generated exact hook declarations follow. */
/* 0x10055a0 push rbx; sub rsp, 0x20 */
static const unsigned char ctor_bytes[]={0x40,0x53,0x48,0x83,0xec,0x20,0x80,0x3d,0xa0,0xea,0xbd,0x02,0x00,0x48,0x8b,0xd9};
/* 0x1004380 push rbx; push rbp; sub rsp, 0x38 */
static const unsigned char init_bytes[]={0x40,0x53,0x55,0x48,0x83,0xec,0x38,0x80,0x3d,0xb1,0xfc,0xbd,0x02,0x00,0x48,0x8b,0xe9};
/* 0x1003ca0 push rbp; push rsi; push r12 */
static const unsigned char hate_bytes[]={0x40,0x55,0x56,0x41,0x54,0x41,0x57,0x48,0x83,0xec,0x38,0x80,0x3d,0x90,0x03,0xbe,0x02,0x00};
/* 0x1005330 mov qword ptr [rsp + 0x20], rbx */
static const unsigned char override_bytes[]={0x48,0x89,0x5c,0x24,0x20,0x55,0x56,0x57,0x48,0x83,0xec,0x30,0x80,0x3d,0x02,0xed,0xbd,0x02,0x00};
/* 0x94bca0 push rbx; sub rsp, 0x20 */
static const unsigned char ally_bytes[]={0x40,0x53,0x48,0x83,0xec,0x20,0x33,0xd2,0x48,0x8b,0xd9,0xe8,0xa0,0xb4,0xed,0xff};
/* 0x8230b0 mov qword ptr [rsp + 0x10], rbx */
static const unsigned char mob_bytes[]={0x48,0x89,0x5c,0x24,0x10,0x48,0x89,0x6c,0x24,0x18,0x48,0x89,0x74,0x24,0x20,0x41,0x56,0x48,0x83,0xec,0x20,0x80,0x3d,0xb9,0x3d,0x36,0x03,0x00,0x41,0x0f,0xb6,0xe8};
/* 0x1003fe0 mov qword ptr [rsp + 0x10], rbx */
static const unsigned char exists_bytes[]={0x48,0x89,0x5c,0x24,0x10,0x48,0x89,0x6c,0x24,0x18,0x48,0x89,0x74,0x24,0x20,0x57,0x48,0x83,0xec,0x20,0x80,0x3d,0x4b,0x00,0xbe,0x02,0x00};
/* 0x1004730 mov qword ptr [rsp + 0x10], rbx */
static const unsigned char fastoverride_bytes[]={0x48,0x89,0x5c,0x24,0x10,0x48,0x89,0x74,0x24,0x18,0x57,0x48,0x83,0xec,0x40,0x80,0x3d,0x01,0xf9,0xbd,0x02,0x00};
/* 0x106a750 push rbp; push r12; sub rsp, 0x28 */
static const unsigned char effective_bytes[]={0x40,0x55,0x41,0x54,0x48,0x83,0xec,0x28,0x80,0x3d,0x67,0x9b,0xb7,0x02,0x00,0x44,0x8b,0xe2};
/* 0x1004260 push rbx; sub rsp, 0x20 */
static const unsigned char player_bytes[]={0x40,0x53,0x48,0x83,0xec,0x20,0x80,0x3d,0xd6,0xfd,0xbd,0x02,0x00,0x48,0x8b,0xda};
static const wl3_hook hooks[]={
{{"ctor",0x10055A0,ctor_bytes,NULL,sizeof(ctor_bytes),NULL,0},6,(void *)ctor_detour,&ctor_original},
{{"init",0x1004380,init_bytes,NULL,sizeof(init_bytes),NULL,0},7,(void *)init_detour,&init_original},
{{"hate",0x1003CA0,hate_bytes,NULL,sizeof(hate_bytes),NULL,0},5,(void *)hate_detour,&hate_original},
{{"override",0x1005330,override_bytes,NULL,sizeof(override_bytes),NULL,0},5,(void *)override_detour,&override_original},
{{"ally",0x94BCA0,ally_bytes,NULL,sizeof(ally_bytes),NULL,0},6,(void *)ally_detour,&ally_original},
{{"mob",0x8230B0,mob_bytes,NULL,sizeof(mob_bytes),NULL,0},5,(void *)mob_detour,&mob_original},
{{"exists",0x1003FE0,exists_bytes,NULL,sizeof(exists_bytes),NULL,0},5,(void *)exists_detour,&exists_original},
{{"fastoverride",0x1004730,fastoverride_bytes,NULL,sizeof(fastoverride_bytes),NULL,0},5,(void *)fastoverride_detour,&fastoverride_original},
{{"effective",0x106A750,effective_bytes,NULL,sizeof(effective_bytes),NULL,0},8,(void *)effective_detour,&effective_original},
{{"player",0x1004260,player_bytes,NULL,sizeof(player_bytes),NULL,0},6,(void *)player_detour,&player_original}
};
static wl3_feature identity_faction232={"identity_faction232",WL3_REQUIRES_3P|WL3_MANDATORY,NULL,0,hooks,WL3_COUNT(hooks),offsets,WL3_COUNT(offsets),post,NULL,0,0,0};
WL3_REGISTER(identity_faction232);
