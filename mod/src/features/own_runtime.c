#include "own_internal.h"
#include "managed_exception.h"
#include <stdio.h>
static wl3_feature own_runtime;
static wl3_invoke_failures failures={"ownership managed invocation"};
static Il2CppClass *(*get_class)(void *),*(*parent)(Il2CppClass *);
static void *(*invoke)(const MethodInfo *,void *,void **,void **);
static const MethodInfo *(*virt)(void *,const MethodInfo *);
static const MethodInfo *ranger_method;
bool wl3_own_is_ranger(void *pc) {
    /* IsPlayerCreatedCharacter @2B8E460 only uses pc and dispatches virtual
     * GetCompanionId. Cnpc overrides it; the base cached field can remain -1. */
    return pc && ranger_method && ((bool (*)(void *,void *,const MethodInfo *))wl3_method_pointer(ranger_method))(NULL,pc,ranger_method);
}
Il2CppClass *own_class(void *object) { return object&&get_class?get_class(object):NULL; }
const MethodInfo *own_method(Il2CppClass *klass,const char *name,int argc) {
    const MethodInfo *m=NULL;
    while(klass && !(m=wl3_method_quiet(klass,name,argc)))klass=parent(klass);
    if(!m)wl3_log("IL2CPP method not found in hierarchy: %s/%d",name,argc);
    return m;
}
void *own_invoke(const MethodInfo *m,void *self,void **args,bool *ok) {
    void *exception=NULL,*result=NULL;char head[128];
    if(m && invoke)result=invoke(m,self,args,&exception);
    if(ok)*ok=m && invoke && !exception;
    if(!m)wl3_log("ownership managed invocation failed method=%p exception=%p",m,exception);
    else if(exception){
        _snprintf_s(head,sizeof(head),_TRUNCATE,"ownership managed invocation failed method=%p exception=%p",m,exception);
        wl3_invoke_failed(&failures,head,m,exception);
    }
    return result;
}
void *own_singleton(const char *ns,const char *name) {
    Il2CppClass *c=wl3_class(ns,name);void *p=NULL;
    while(c) { if(wl3_field_offset(c,"instance")>=0 && wl3_static_get(c,"instance",&p))return p;c=parent(c); }
    return NULL;
}
void *own_game(void) { return own_singleton("","Game"); }
bool wl3_own_creation_active(void) {
    void *manager=own_singleton("","ConversationManager");
    return manager && OF(bool,manager,0x58);
}
int own_count(void *list) {
    if(!list)return 0;
    if(wl3_field_offset(own_class(list),"_size")!=0x18 || wl3_field_offset(own_class(list),"_items")!=0x10)return 0;
    return OF(int,list,0x18);
}
void *own_item(void *list,int i) {
    void *a;int count=own_count(list);
    if(i<0 || i>=count)return NULL;a=OF(void *,list,0x10);
    return a && (size_t)i<OF(size_t,a,0x18)?OF(void *,a,0x20+(size_t)i*8):NULL;
}
bool own_call(void *object,const char *name,int argc,void **args) {
    bool ok=false;own_invoke(own_method(own_class(object),name,argc),object,args,&ok);return ok;
}
bool own_publish(void *event,bool network) {
    const MethodInfo *m;void *args[1],*target=NULL;bool ok=false;
    if(!event)return false;
    m=own_method(own_class(event),"PublishAndRelease",network?1:0);
    if(!m)return false;m=virt(event,m);args[0]=target;
    own_invoke(m,event,network?args:NULL,&ok);return ok;
}
unsigned own_present(void) {
    wl3_player p[3];size_t n=wl3_players_snapshot(p,3),i;unsigned mask=0;
    for(i=0;i<n;++i) { int slot=wl3_own_slot(p[i].faction);if(slot>=0)mask|=1u<<slot; }
    return mask;
}
int wl3_own_faction(void *pc) { return pc && wl3_feature_active(&own_runtime)?OF(int,pc,0x164):-1; }
size_t wl3_own_pcs(int faction,void **out,size_t cap) {
    void *game,*list;size_t n=0;int i;
    if(!wl3_feature_active(&own_runtime) || !wl3_is_player_faction(faction))return 0;
    game=own_game();if(!game)return 0;list=OF(void *,game,0x78);
    for(i=0;i<own_count(list);++i) { void *pc=own_item(list,i);if(pc && OF(int,pc,0x164)==faction) { if(out && n<cap)out[n]=pc;++n; } }
    return n;
}
static int post(void) {
    get_class=(Il2CppClass *(*)(void *))wl3_il2cpp_export("il2cpp_object_get_class");
    parent=(Il2CppClass *(*)(Il2CppClass *))wl3_il2cpp_export("il2cpp_class_get_parent");
    invoke=(void *(*)(const MethodInfo *,void *,void **,void **))wl3_il2cpp_export("il2cpp_runtime_invoke");
    virt=(const MethodInfo *(*)(void *,const MethodInfo *))wl3_il2cpp_export("il2cpp_object_get_virtual_method");
    ranger_method=wl3_method(wl3_class("InXile.Trade","PartyMemberTrade"),"IsPlayerCreatedCharacter",1);
    return get_class && parent && invoke && virt && ranger_method;
}
static const wl3_offset_check offsets[]={{"","Game","pcs",0x78},{"","Mob","faction",0x164},{"","ConversationManager","isInCharacterCreation",0x58}};
static const char *const deps[]={"identity_api"};
static wl3_feature own_runtime={"own_runtime",0,NULL,0,NULL,0,offsets,WL3_COUNT(offsets),post,deps,WL3_COUNT(deps),0,0};
WL3_REGISTER(own_runtime);
