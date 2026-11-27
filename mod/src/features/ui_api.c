#include "ui_api.h"
#include "managed_exception.h"
#include <string.h>
#include <stdio.h>
#include <stdlib.h>
#include <limits.h>

static Il2CppClass *(*object_class)(Il2CppObject *);
static Il2CppClass *(*parent_class)(Il2CppClass *);
static FieldInfo *(*find_field)(Il2CppClass *,const char *);
static void (*get_field)(Il2CppObject *,FieldInfo *,void *);
static void (*set_field)(Il2CppObject *,FieldInfo *,void *);
static size_t (*field_offset)(FieldInfo *);
static Il2CppObject *(*invoke)(const MethodInfo *,void *,void **,Il2CppObject **);
static const MethodInfo *(*virtual_method)(Il2CppObject *,const MethodInfo *);
static const MethodInfo *(*next_method)(Il2CppClass *,void **);
static const char *(*method_name)(const MethodInfo *);
static uint32_t (*param_count)(const MethodInfo *);
static void *(*unbox)(Il2CppObject *);
static const uint16_t *(*string_chars)(Il2CppString *);
static int (*string_length)(Il2CppString *);
static const MethodInfo *instantiate;
static const MethodInfo *get_component;
static const MethodInfo *get_components;
static const void *(*class_type)(Il2CppClass *);
static Il2CppObject *(*type_object)(const void *);
static uint32_t selected[3];
static struct {uint64_t id;uint32_t root;} profiles[16];
static uint64_t requested_profiles[16];
static size_t profile_cursor;
static wl3_invoke_failures failures={"ui managed invocation"};
static wl3_feature ui_api;
static uint64_t client_steam_id(int f);
static int slot(int f) {return f==0?0:f==1?1:f==232?2:-1;}
const char *wl3_ui_short_label(int f) {return f==0?"P1":f==1?"P2":f==232?"P3":"";}
int wl3_ui_distinct(void) {return wl3_feature_active(&ui_api) && wl3_max_players()==3 && wl3_player_faction_count()==3;}
static FieldInfo *field(void *o,const char *name) {
    Il2CppClass *c;FieldInfo *f;
    if(!o || !object_class)return NULL;
    for(c=object_class(o);c;c=parent_class(c))if((f=find_field(c,name))!=NULL)return f;
    return NULL;
}
int wl3_ui_read(void *o,const char *name,void *out) {FieldInfo *f=field(o,name);if(!f)return 0;get_field(o,f,out);return 1;}
int wl3_ui_write_value(void *o,const char *name,void *value) {FieldInfo *f=field(o,name);if(!f)return 0;set_field(o,f,value);return 1;}
void *wl3_ui_get(void *o,const char *name) {void *p=NULL;wl3_ui_read(o,name,&p);return p;}
int wl3_ui_store(void *o,const char *name,void *v) {FieldInfo *f=field(o,name);return f?wl3_store_reference(o,(void **)((char *)o+field_offset(f)),v):0;}
void *wl3_ui_singleton(const char *ns,const char *type) {
    Il2CppClass *c=wl3_class(ns,type);void *p=NULL;
    if(!parent_class)return NULL;
    for(;c;c=parent_class(c))if(find_field(c,"instance") && wl3_static_get(c,"instance",&p))return p;
    return NULL;
}
const MethodInfo *wl3_ui_method(void *o,const char *name,int argc) {
    Il2CppClass *c;const MethodInfo *m,*found;void *it;
    if(!o || !object_class)return NULL;
    for(c=object_class(o);c;c=parent_class(c)) {
        it=NULL;found=NULL;
        while((m=next_method(c,&it))!=NULL)if(!strcmp(method_name(m),name) && (argc<0 || param_count(m)==(uint32_t)argc)) {
            if(found){wl3_log("ui ambiguous method %s/%d",name,argc);return NULL;}found=m;
        }
        if(found)return found;
    }
    return NULL;
}
const MethodInfo *wl3_ui_method_rva(Il2CppClass *c,const char *name,DWORD rva) {
    const MethodInfo *m;void *it=NULL;
    if(!c || !name || !next_method || !method_name)return NULL;
    while((m=next_method(c,&it))!=NULL)if(!strcmp(method_name(m),name) && wl3_method_pointer(m)==wl3_rva(rva))return m;
    return NULL;
}
static int invoke_caught(const MethodInfo *m,void *o,void **args,void **out,Il2CppObject **error) {
    Il2CppObject *result;
    *error=NULL;
    if(out)*out=NULL;
    if(!m || !invoke)return 0;
    result=invoke(m,o,args,error);
    if(*error)return 0;
    if(out)*out=result;return 1;
}
int wl3_ui_invoke_checked(const MethodInfo *m,void *o,void **args,void **out) {
    Il2CppObject *error;char head[256];
    if(invoke_caught(m,o,args,out,&error))return 1;
    if(error){
        _snprintf_s(head,sizeof(head),_TRUNCATE,"ui managed invocation failed method=%p name=%s exception=%p",m,method_name?method_name(m):"unknown",error);
        wl3_invoke_failed(&failures,head,m,error);
    }
    return 0;
}
int wl3_ui_invoke_quiet(const MethodInfo *m,void *o,void **args,void **out) {Il2CppObject *error;return invoke_caught(m,o,args,out,&error);}
void *wl3_ui_invoke(const MethodInfo *m,void *o,void **args) {void *result=NULL;wl3_ui_invoke_checked(m,o,args,&result);return result;}
void *wl3_ui_call(void *o,const char *name,int argc,void **args) {return wl3_ui_invoke(wl3_ui_method(o,name,argc),o,args);}
void *wl3_ui_unbox(void *o) {return o && unbox?unbox(o):NULL;}
void *wl3_ui_component(void *o,const char *ns,const char *type) {
    Il2CppClass *c=wl3_class(ns,type);void *args[1];if(!c || !o)return NULL;
    args[0]=type_object(class_type(c));return wl3_ui_invoke(get_component,o,args);
}
int wl3_ui_count(void *list) {void *p=wl3_ui_unbox(wl3_ui_call(list,"get_Count",0,NULL));return p?*(int *)p:0;}
void *wl3_ui_item(void *list,int i) {void *args[]={&i};return wl3_ui_call(list,"get_Item",1,args);}
void wl3_ui_utf8(void *str,char *out,size_t n) {
    int len,k;if(!out || !n)return;out[0]=0;if(!str || !string_length)return;
    len=string_length(str);if(len<0 || len>16384 || n>INT_MAX)return;
    k=WideCharToMultiByte(CP_UTF8,0,(const wchar_t *)string_chars(str),len,out,(int)n-1,NULL,NULL);
    if(k>0)out[k]=0;
}
int wl3_ui_reference_faction(void *ref) {
    bool host=false;void *v;int local=wl3_local_faction(),f;
    if(!ref)return -1;
    wl3_ui_read(ref,"IsServerPlayer",&host);if(host)return 0;
    v=wl3_ui_unbox(wl3_ui_call(ref,"get_IsLocalPlayer",0,NULL));if(v && *(bool *)v)return local;
    f=wl3_faction_for_connection(wl3_ui_get(ref,"NetworkConnectionToClient"));if(f>=0)return f;
    /* In the star topology a guest has exactly one other guest. Never use this
     * inference on the host, where two references require connection identity. */
    if(local==1 && wl3_player_present(232))return 232;
    if(local==232 && wl3_player_present(1))return 1;
    return -1;
}
void *wl3_ui_components(void *o,const char *ns,const char *type) {
    Il2CppClass *c=wl3_class(ns,type);bool all=true;void *args[2];if(!c || !o)return NULL;
    args[0]=type_object(class_type(c));args[1]=&all;return wl3_ui_invoke(get_components,o,args);
}
void *wl3_ui_reference(int f) {
    const char *names[]={"PlayersInLobby","PlayersInGameplay","PendingGameplayPlayers"};
    void *lobby=wl3_ui_get(wl3_ui_singleton("InXile.WL3.NetCode.LobbySystems","LobbyManager2"),"Lobby");
    int k,i,n;for(k=0;k<3;k++){void *list=wl3_ui_get(lobby,names[k]);n=wl3_ui_count(list);if(n>16)continue;
        for(i=0;i<n;i++){void *ref=wl3_ui_item(list,i);if(wl3_ui_reference_faction(ref)==f)return ref;}}
    return NULL;
}
Il2CppString *wl3_ui_local_voice_name(void) {
    const char *debug=wl3_debug_player_slot();char text[128];void *platform=NULL,*v;uint64_t id=0;bool enabled=false;
    if(debug && debug[0]){_snprintf_s(text,sizeof(text),_TRUNCATE,"WL3UI:debug:%s",debug);return wl3_string_new(text);}
    wl3_static_get(wl3_class("InXile.WL3.Platform","PlatformManager"),"platform",&platform);
    wl3_ui_read(platform,"steamEnabled",&enabled);if(!enabled)return NULL;
    v=wl3_ui_unbox(wl3_ui_call(platform,"GetUserSteamID",0,NULL));if(v)memcpy(&id,v,sizeof(id));
    if(!id)return NULL;_snprintf_s(text,sizeof(text),_TRUNCATE,"WL3UI:steam:%llu",(unsigned long long)id);return wl3_string_new(text);
}
static void voice_key(int f,char out[128]) {
    wl3_player ps[3];size_t i,n;const char *debug=wl3_debug_player_slot();uint64_t id;
    out[0]=0;
    if(f==wl3_local_faction()){wl3_ui_utf8(wl3_ui_local_voice_name(),out,128);return;}
    n=wl3_players_snapshot(ps,3);for(i=0;i<n;i++)if(ps[i].faction==f && (!strncmp(ps[i].key,"steam:",6) || !strncmp(ps[i].key,"debug:",6))){_snprintf_s(out,128,_TRUNCATE,"WL3UI:%s",ps[i].key);return;}
    if(debug && debug[0]) {
        if(f==0)strcpy_s(out,128,"WL3UI:debug:host");
        else if(!strcmp(debug,"guest-a"))strcpy_s(out,128,"WL3UI:debug:guest-b");
        else if(!strcmp(debug,"guest-b"))strcpy_s(out,128,"WL3UI:debug:guest-a");
        return;
    }
    id=client_steam_id(f);if(id)_snprintf_s(out,128,_TRUNCATE,"WL3UI:steam:%llu",(unsigned long long)id);
}
void *wl3_ui_voice(int f) {
    void *ref,*go,*tracker,*comms,*voices;
    char id[128],name[128];int i,n;
    if(!wl3_is_player_faction(f) || !wl3_player_present(f))return NULL;
    comms=wl3_ui_get(wl3_ui_singleton("","DissonanceVoiceChatManager"),"dissonanceObject");
    voices=wl3_ui_call(comms,"get_Players",0,NULL);n=wl3_ui_count(voices);if(n>16)return NULL;
    voice_key(f,id);
    if(id[0])for(i=0;i<n;i++){void *voice=wl3_ui_item(voices,i);wl3_ui_utf8(wl3_ui_call(voice,"get_Name",0,NULL),name,sizeof(name));if(!strcmp(id,name))return voice;}
    ref=wl3_ui_reference(f);go=wl3_ui_get(ref,"LobbyAsset");
    tracker=wl3_ui_component(go,"Dissonance.Integrations.UNet_HLAPI","HlapiPlayer");
    if(!tracker){go=wl3_ui_call(wl3_ui_get(ref,"InGamePlayer"),"get_gameObject",0,NULL);tracker=wl3_ui_component(go,"Dissonance.Integrations.UNet_HLAPI","HlapiPlayer");}
    if(!tracker)return NULL;
    wl3_ui_utf8(wl3_ui_get(tracker,"_playerId"),id,sizeof(id));if(!id[0])return NULL;
    for(i=0;i<n;i++){void *voice=wl3_ui_item(voices,i);wl3_ui_utf8(wl3_ui_call(voice,"get_Name",0,NULL),name,sizeof(name));if(!strcmp(id,name))return voice;}
    return NULL;
}
int wl3_ui_voice_talking(int f) {void *v=wl3_ui_unbox(wl3_ui_call(wl3_ui_voice(f),"get_Amplitude",0,NULL));return v && *(float *)v>0.0008f;}
void wl3_ui_capture_profile(uint64_t id,void *source) {
    size_t i;void *copy;uint32_t root;
    if(!id || !source)return;
    for(i=0;i<16;i++)if(!profiles[i].id || profiles[i].id==id)break;
    if(i==16){size_t j;i=profile_cursor++%16;for(j=0;j<16;j++)if(requested_profiles[j]==profiles[i].id)requested_profiles[j]=0;}
    copy=wl3_object_new(wl3_class("InXile.UI.WL3","PlayerProfileHandle"));if(!copy)return;
    root=wl3_gc_handle(copy,0);if(!root)return;
    wl3_ui_call(copy,".ctor",0,NULL);
    wl3_ui_store(copy,"displayName",wl3_ui_get(source,"displayName"));
    wl3_ui_store(copy,"displayImage",wl3_ui_get(source,"displayImage"));
    wl3_ui_store(copy,"representedUser",wl3_ui_get(source,"representedUser"));
    if(profiles[i].root)wl3_gc_free(profiles[i].root);
    profiles[i].id=id;profiles[i].root=root;
}
static uint64_t client_steam_id(int f) {
    void *platform=NULL,*session,*profile=NULL,*user,*v,*args[2];uint64_t lobby=0,host=0,own=0,id=0,target=0;bool joined=false;int i,n,matches=0;
    Il2CppClass *match;
    if(wl3_local_faction()==0 || f==wl3_local_faction())return 0;
    if(!wl3_static_get(wl3_class("InXile.WL3.Platform","PlatformManager"),"platform",&platform))return 0;
    session=wl3_ui_get(platform,"steamSessionManager");
    wl3_ui_read(session,"isInSession",&joined);wl3_ui_read(session,"lobbyID",&lobby);
    wl3_ui_read(session,"remoteP2PConnectionPlayerID",&host);
    if(!joined || !lobby || !host)return 0;
    wl3_static_get(wl3_class("InXile.UI.WL3","PlayerProfileHandle"),"LocalPlayerProfile",&profile);
    user=wl3_ui_get(profile,"representedUser");wl3_ui_read(user,"<SteamUserID>k__BackingField",&own);if(!own || own==host)return 0;
    match=wl3_class("Steamworks","SteamMatchmaking");args[0]=&lobby;
    v=wl3_ui_unbox(wl3_ui_invoke(wl3_method(match,"GetNumLobbyMembers",1),NULL,args));n=v?*(int *)v:0;
    if(n<2 || n>3)return 0;
    for(i=0;i<n;i++){
        args[1]=&i;v=wl3_ui_unbox(wl3_ui_invoke(wl3_method(match,"GetLobbyMemberByIndex",2),NULL,args));id=v?*(uint64_t *)v:0;
        if((f==0 && id==host) || (f!=0 && id && id!=host && id!=own)){target=id;matches++;}
    }
    /* A guest has exactly one other guest. Steam enumeration order is irrelevant. */
    return matches==1?target:0;
}
void *wl3_ui_profile(int f) {
    wl3_player p[3];size_t i,j,n;uint64_t id=0;void *v=NULL;
    if(slot(f)<0 || !object_class)return NULL;
    if(f==wl3_local_faction()) {wl3_static_get(wl3_class("InXile.UI.WL3","PlayerProfileHandle"),"LocalPlayerProfile",&v);return v;}
    if(!wl3_player_present(f))return NULL;
    n=wl3_players_snapshot(p,3);
    for(i=0;i<n;i++)if(p[i].faction==f && !strncmp(p[i].key,"steam:",6))id=_strtoui64(p[i].key+6,NULL,10);
    /* A guest's roster has no key for the host: the lobby's members name it. */
    if(!id && wl3_max_players()==3)id=client_steam_id(f);
    if(id){
        for(j=0;j<16;j++)if(profiles[j].id==id)return wl3_gc_target(profiles[j].root);
        for(j=0;j<16;j++)if(requested_profiles[j]==id)break;
        if(j==16){
            void *platform=NULL,*args[]={&id};
            for(j=0;j<16;j++)if(!requested_profiles[j])break;
            if(j<16 && wl3_static_get(wl3_class("InXile.WL3.Platform","PlatformManager"),"platform",&platform)){
                requested_profiles[j]=id;wl3_ui_call(platform,"RetrieveUserProfileInfo",1,args);
                for(j=0;j<16;j++)if(profiles[j].id==id)return wl3_gc_target(profiles[j].root);
            }
        }
    }
    if(!wl3_ui_distinct())wl3_static_get(wl3_class("InXile.UI.WL3","PlayerProfileHandle"),"RemotePlayerProfile",&v);
    return v;
}
Il2CppString *wl3_ui_display_name(int f) {
    void *profile,*name;char fallback[24];
    if(slot(f)<0)return NULL;
    profile=wl3_ui_profile(f);name=wl3_ui_get(profile,"displayName");
    if(name && string_length(name)>0)return name;
    _snprintf_s(fallback,sizeof(fallback),_TRUNCATE,"Player %d",slot(f)+1);
    return wl3_string_new(fallback);
}
static int color(int f,wl3_ui_color *out,int health) {
    void *manager;const char *name;
    if(slot(f)<0 || !out)return 0;
    if(wl3_ui_distinct() && f==232){*out=(wl3_ui_color){0.90f,0.65f,0.27f,1.0f};return 1;}
    manager=wl3_ui_singleton("InXile.UI.WL3","UIColorManager");
    /* With three present use stable host/guest colours on every machine. */
    if((wl3_ui_distinct()?f==0:f==wl3_local_faction()))name=health?"localPartyHealthBarColor":"localPartyColor";
    else name=health?"remotePartyHealthBarColor":"remotePartyColor";
    return wl3_ui_read(manager,name,out);
}
int wl3_ui_player_color(int f,wl3_ui_color *out) {return color(f,out,0);}
int wl3_ui_health_color(int f,wl3_ui_color *out) {return color(f,out,1);}
void *wl3_ui_selected_pc(int f) {
    int s=slot(f),owner=-1;void *pc;if(s<0 || !wl3_player_present(f))return NULL;
    if(f==wl3_local_faction()){
        pc=wl3_ui_get(wl3_ui_singleton("","InputManager"),"currentSelectedPc");wl3_ui_read(pc,"faction",&owner);
        return pc && owner==f && wl3_ui_alive(pc)?pc:NULL;
    }
    pc=wl3_gc_target(selected[s]);if(!pc)return NULL;wl3_ui_read(pc,"faction",&owner);
    if(owner!=f || !wl3_ui_alive(pc)){wl3_gc_free(selected[s]);selected[s]=0;return NULL;}return pc;
}
void wl3_ui_set_selected_pc(int f,void *pc) {int s=slot(f);uint32_t h;if(s<0)return;h=pc?wl3_gc_handle(pc,0):0;if(pc && !h)return;if(selected[s])wl3_gc_free(selected[s]);selected[s]=h;}
void wl3_ui_active(void *o,int enabled) {bool b=enabled!=0;void *go=wl3_ui_call(o,"get_gameObject",0,NULL);void *args[]={&b};if(go)wl3_ui_call(go,"SetActive",1,args);}
int wl3_ui_alive(void *o) {void *args[]={o},*v;if(!o)return 0;v=wl3_ui_unbox(wl3_ui_invoke(wl3_method(wl3_class("UnityEngine","Object"),"op_Implicit",1),NULL,args));return v && *(bool *)v;}
void wl3_ui_label(void *label,int f) {
    void *name;wl3_ui_color c;void *args[1];const MethodInfo *m;
    if(!label)return;name=wl3_ui_display_name(f);args[0]=name;
    m=wl3_method(wl3_class("TMPro","TMP_Text"),"set_text",1);
    if(m)wl3_ui_invoke(virtual_method(label,m),label,args);
    if(wl3_ui_player_color(f,&c)){args[0]=&c;m=wl3_method(wl3_class("TMPro","TMP_Text"),"set_color",1);if(m)wl3_ui_invoke(virtual_method(label,m),label,args);}
}
void *wl3_ui_clone(void *source,void *parent,const char *name,float dy) {
    const char *props[]={"anchorMin","anchorMax","pivot","sizeDelta","anchoredPosition","localScale","localRotation"};
    const size_t sizes[]={8,8,8,8,8,12,16};
    float values[7][4];bool have[7]={false};size_t i;char getter[40],setter[40];
    void *args[3],*copy,*t,*v,*source_t;uint32_t root;bool world=false;
    if(!source || !instantiate)return NULL;
    source_t=wl3_ui_call(source,"get_transform",0,NULL);
    for(i=0;i<7;i++){
        _snprintf_s(getter,sizeof(getter),_TRUNCATE,"get_%s",props[i]);
        v=wl3_ui_unbox(wl3_ui_call(source_t,getter,0,NULL));
        if(v){memcpy(values[i],v,sizes[i]);have[i]=true;}
    }
    args[0]=source;copy=wl3_ui_invoke(instantiate,NULL,args);if(!copy || copy==source)return NULL;
    root=wl3_gc_handle(copy,0);if(!root)return NULL;
    {void *go=wl3_ui_call(copy,"get_gameObject",0,NULL),*elements=wl3_ui_components(go,"InXile.UI.WL3","Element");
     void *window=wl3_ui_get(source,"<ParentWindow>k__BackingField");
     uint32_t eroot=elements?wl3_gc_handle(elements,0):0;size_t k,count=elements?*(size_t *)((char *)elements+0x18):0;int detached=-1;
     if(eroot && count<=512)for(k=0;k<count;k++){
        void *element=*(void **)((char *)elements+0x20+k*sizeof(void *));
        if(element){wl3_ui_write_value(element,"canvasID",&detached);wl3_ui_store(element,"<ParentWindow>k__BackingField",window);}
     }
     if(eroot)wl3_gc_free(eroot);}
    args[0]=wl3_string_new(name);wl3_ui_call(copy,"set_name",1,args);
    t=wl3_ui_call(copy,"get_transform",0,NULL);
    args[0]=parent;args[1]=&world;wl3_ui_call(t,"SetParent",2,args);
    for(i=0;i<7;i++)if(have[i]) {
        if(i==4)values[i][1]+=dy;
        _snprintf_s(setter,sizeof(setter),_TRUNCATE,"set_%s",props[i]);
        args[0]=values[i];wl3_ui_call(t,setter,1,args);
    }
    wl3_gc_free(root);return copy;
}
static int post(void) {
#define API(var,name) { FARPROC proc=wl3_il2cpp_export(name);memcpy(&var,&proc,sizeof(var));if(!var)return 0; }
    API(object_class,"il2cpp_object_get_class");API(parent_class,"il2cpp_class_get_parent");
    API(find_field,"il2cpp_class_get_field_from_name");API(get_field,"il2cpp_field_get_value");API(field_offset,"il2cpp_field_get_offset");
    API(set_field,"il2cpp_field_set_value");
    API(invoke,"il2cpp_runtime_invoke");API(virtual_method,"il2cpp_object_get_virtual_method");API(unbox,"il2cpp_object_unbox");
    API(next_method,"il2cpp_class_get_methods");API(method_name,"il2cpp_method_get_name");API(param_count,"il2cpp_method_get_param_count");
    API(string_chars,"il2cpp_string_chars");API(string_length,"il2cpp_string_length");
    API(class_type,"il2cpp_class_get_type");API(type_object,"il2cpp_type_get_object");
#undef API
    {wl3_exception_parts parts=wl3_exception_bind();
     if(!parts.stack_trace || !parts.format || !parts.class_name || !parts.strings)
        wl3_log("ui_api: some details of the ui and ownership managed invocation failure lines can't be read (Exception.get_StackTrace=%d "
                "il2cpp_format_exception=%d class name=%d string=%d); those lines leave those parts out",
                parts.stack_trace,parts.format,parts.class_name,parts.strings);}
    {const MethodInfo *(*next)(Il2CppClass *,void **)=(const MethodInfo *(*)(Il2CppClass *,void **))wl3_il2cpp_export("il2cpp_class_get_methods");
     void *it=NULL;const MethodInfo *m;
     if(next)while((m=next(wl3_class("UnityEngine","Object"),&it))!=NULL)
        if(wl3_method_pointer(m)==wl3_rva(0x2544300)){instantiate=m;break;}
     it=NULL;if(next)while((m=next(wl3_class("UnityEngine","GameObject"),&it))!=NULL)
        {if(wl3_method_pointer(m)==wl3_rva(0x2299B90))get_component=m;if(wl3_method_pointer(m)==wl3_rva(0x2299C90))get_components=m;}}
    return instantiate && get_component && get_components;
}
static const char *const deps[]={"identity_api"};
static wl3_feature ui_api={"ui_api",0,NULL,0,NULL,0,NULL,0,post,deps,WL3_COUNT(deps),0,0};
WL3_REGISTER(ui_api);
