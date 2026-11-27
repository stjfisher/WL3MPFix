#include "../core/il2cpp.h"
#include "../game/players.h"
#include "ui_api.h"
#include "debug_harness_api.h"
#include <string.h>
#define F(t,p,o) (*(t *)((unsigned char *)(p)+(o)))
int wl3_script_role(int faction);
int wl3_script_first_guest(unsigned present);
bool wl3_script_other(int owner,int local);
bool wl3_script_group(int owner,int group,int wanted_owner,int wanted_group);
bool wl3_script_sacrifice(bool living,bool companion,int living_rangers);
unsigned wl3_conversation_members(uint64_t id); /* t09 read-only seat bridge */

/* Evidence: re/out/t11-scripts_{core,extra,callers}.c; docs/SCRIPTS.md.
 * This file owns script helpers only, never the UI's selection producer. */
static wl3_feature script_semantics;
static Il2CppClass *game_parent,*input_parent,*pc_class,*list_class,*cnpc_class,*cnpc_parent;
static Il2CppClass *(*object_class)(Il2CppObject *);
static bool (*assignable)(Il2CppClass *,Il2CppClass *);
static const MethodInfo *mob_from_object,*global_set,*global_test,*unity_live;
static const MethodInfo *dead_method,*radiation_method,*global_get,*remote_conversations;
static const MethodInfo *face_party,*face_party_impl,*in_conversation;
static const MethodInfo *get_companion;
static uint32_t radiation_name;
static void *(*hostparty_original)(const MethodInfo *);
static void *(*clientparty_original)(const MethodInfo *);
static void *(*hostsquad_original)(const MethodInfo *);
static void *(*clientsquad_original)(const MethodInfo *);
static void *(*hostselect_original)(const MethodInfo *);
static void *(*clientselect_original)(const MethodInfo *);
static void *(*hostfallback_original)(const MethodInfo *);
static void *(*clientfallback_original)(const MethodInfo *);
static void *(*hostliving_original)(const MethodInfo *);
static void *(*clientliving_original)(const MethodInfo *);
static void *(*squad_original)(void *,const MethodInfo *);
static bool (*client_original)(void *,const MethodInfo *);
static bool (*paired_original)(void *,void *,const MethodInfo *);
static void (*listener_original)(void *,void *,int,int,const MethodInfo *);
static bool (*cutscene_original)(const MethodInfo *);
static bool (*full_original)(void *,const MethodInfo *);
static bool (*ritual_original)(void *,const MethodInfo *);
static bool (*canritual_original)(const MethodInfo *);
static void *(*remoteconv_original)(const MethodInfo *);
static bool (*otherconv_original)(const MethodInfo *);
static void *(*pcparty_original)(void *,const MethodInfo *);
static void *(*convsquads_original)(void *,const MethodInfo *);
static void *(*convparties_original)(void *,const MethodInfo *);
static void *(*convpcs_original)(void *,int,float,bool,const MethodInfo *);
typedef struct {float x,y,z;} script_vec3;
static void *(*face_original)(void *,script_vec3 *,bool,const MethodInfo *);
static void *(*faceimpl_original)(void *,script_vec3 *,bool,const MethodInfo *);
static void *(*dramahost_original)(void *,const MethodInfo *);
static void *(*dramaavailable_original)(void *,const MethodInfo *);
static bool (*cnpchost_original)(int,const MethodInfo *);

static void *singleton(Il2CppClass *parent) {
    void *o=NULL;return wl3_static_get(parent,"instance",&o)?o:NULL;
}
static bool live(void *o) {
    return o && ((bool (*)(void *,void *,const MethodInfo *))wl3_method_pointer(unity_live))(o,NULL,unity_live);
}
static int count(void *list) {
    void *a;int n;if(!list)return 0;
    n=F(int,list,0x18);a=F(void *,list,0x10);
    return a && n>=0 && n<=4096 && (size_t)n<=F(size_t,a,0x18)?n:0;
}
static void *item(void *list,int i) {return F(void *,F(void *,list,0x10),0x20+(size_t)i*sizeof(void *));}
static void *pcs(void) {void *g=singleton(game_parent);return g?F(void *,g,0x78):NULL;}
static int faction(void *pc) {return pc?F(int,pc,0x164):-1;}
static unsigned present(void) {
    wl3_player p[3];size_t i,n=wl3_players_snapshot(p,3);unsigned mask=0;
    for(i=0;i<n;i++)mask|=p[i].faction==0?1u:p[i].faction==1?2u:p[i].faction==232?4u:0u;
    return mask;
}
static void *selection(int f) {
    void *pc,*im;if(!wl3_is_player_faction(f))return NULL;
    im=singleton(input_parent);
    /* The local slot also works in single-player before a network roster exists. */
    if(f==wl3_local_faction() && im)pc=F(void *,im,0x58);
    else pc=wl3_ui_selected_pc(f);
    if(live(pc) && faction(pc)==f)return pc;
    /* Bootstrap only a verifiably matching legacy slot; never alias the other guest. */
    pc=im?F(void *,im,0x60):NULL;
    return live(pc) && faction(pc)==f?pc:NULL;
}
static void *new_list(void **values,int n) {
    void *list=wl3_object_new(list_class),*a;uint32_t root;int i;
    if(!list)return NULL;
    root=wl3_gc_handle(list,0);if(!root)return NULL;
    a=wl3_array_new(pc_class,(size_t)n);
    if(!a || !wl3_store_reference(list,(void **)((char *)list+0x10),a))goto fail;
    for(i=0;i<n;i++)if(!wl3_store_reference(a,(void **)((char *)a+0x20+(size_t)i*8),values[i]))goto fail;
    F(int,list,0x18)=n;F(int,list,0x1c)=0;
    wl3_gc_free(root);return list;
fail:
    wl3_gc_free(root);wl3_log("script_semantics cannot allocate complete party snapshot");return NULL;
}
/* role 1 host, 2 both guests; explicit_owner >=0 restricts to that owner.
 * Order is stable owner 0,1,232 then Game.pcs order; no live game list is mutated. */
static void *party(int role,bool squad,int explicit_owner,void *origin) {
    void *list=pcs(),*out[64];int n=count(list),j,k,used=0;const int owners[3]={0,1,232};
    if(n>64){wl3_log("script_semantics oversized party %d",n);return NULL;}
    for(k=0;k<3;k++) {
        int f=owners[k];void *selected=origin?origin:selection(f);
        if(explicit_owner>=0 ? f!=explicit_owner : wl3_script_role(f)!=role)continue;
        if(squad && !live(selected))continue;
        for(j=0;j<n;j++) {
            void *pc=item(list,j);if(!live(pc) || faction(pc)!=f)continue;
            if(squad && !wl3_script_group(f,F(int,pc,0x368),f,F(int,selected,0x368)))continue;
            out[used++]=pc;
        }
    }
    return new_list(out,used);
}
static void *first_alive(void *list) {
    int i,n=count(list);for(i=0;i<n;i++){void *pc=item(list,i);if(live(pc) && F(int,pc,0x10c)==0)return pc;}return NULL;
}
static void *mob(void *o) {
    if(!live(o))return NULL;
    return ((void *(*)(void *,const MethodInfo *))wl3_method_pointer(mob_from_object))(o,mob_from_object);
}
static void *hostparty_detour(const MethodInfo *m) {return wl3_feature_active(&script_semantics)?party(1,false,-1,NULL):hostparty_original(m);}
static void *clientparty_detour(const MethodInfo *m) {return wl3_feature_active(&script_semantics)?party(2,false,-1,NULL):clientparty_original(m);}
static void *hostsquad_detour(const MethodInfo *m) {return wl3_feature_active(&script_semantics)?party(1,true,-1,NULL):hostsquad_original(m);}
static void *clientsquad_detour(const MethodInfo *m) {return wl3_feature_active(&script_semantics)?party(2,true,-1,NULL):clientsquad_original(m);}
static void *hostselect_detour(const MethodInfo *m) {return wl3_feature_active(&script_semantics)?selection(0):hostselect_original(m);}
static void *clientselect_detour(const MethodInfo *m) {return wl3_feature_active(&script_semantics)?selection(wl3_script_first_guest(present())):clientselect_original(m);}
static void *hostfallback_detour(const MethodInfo *m) {
    void *pc;if(!wl3_feature_active(&script_semantics))return hostfallback_original(m);
    pc=selection(0);return pc?pc:first_alive(party(1,false,-1,NULL));
}
static void *clientfallback_detour(const MethodInfo *m) {
    void *pc;if(!wl3_feature_active(&script_semantics))return clientfallback_original(m);
    pc=selection(wl3_script_first_guest(present()));return pc?pc:first_alive(party(2,false,-1,NULL));
}
static void *hostliving_detour(const MethodInfo *m) {
    void *pc;if(!wl3_feature_active(&script_semantics))return hostliving_original(m);
    pc=selection(0);return pc && F(int,pc,0x10c)==0?pc:first_alive(party(1,true,-1,NULL));
}
static void *clientliving_detour(const MethodInfo *m) {
    void *pc;int f;if(!wl3_feature_active(&script_semantics))return clientliving_original(m);
    f=wl3_script_first_guest(present());pc=selection(f);
    if(pc && F(int,pc,0x10c)==0)return pc;
    return first_alive(party(2,true,-1,NULL));
}
static void *squad_detour(void *pc,const MethodInfo *m) {
    void *g;int f;if(!wl3_feature_active(&script_semantics))return squad_original(pc,m);
    if(!live(pc))return NULL;f=faction(pc);g=singleton(game_parent);
    if(g && pc==F(void *,g,0x90))f=0;
    if(!wl3_is_player_faction(f))return NULL;
    return party(0,true,f,pc);
}
static void *pcparty_detour(void *pc,const MethodInfo *m) {
    void *g;int f;if(!wl3_feature_active(&script_semantics))return pcparty_original(pc,m);
    if(!live(pc))return NULL;f=faction(pc);g=singleton(game_parent);
    if(g && pc==F(void *,g,0x90))f=0;
    return wl3_is_player_faction(f)?party(0,false,f,NULL):NULL;
}
static unsigned owner_bit(int f) {return f==0?1u:f==1?2u:f==232?4u:0u;}
static unsigned conversation_members(void *flow) {
    unsigned mask;if(!flow)return 0;
    mask=wl3_conversation_members(F(uint64_t,flow,0x20));if(mask)return mask;
    /* Single-player/barks may have no network record. Never invent the identity
     * of the second participant of a partially joined three-player conversation. */
    mask=owner_bit(faction(mob(F(void *,flow,0x40))));
    if(F(int,flow,0x18)>=wl3_player_faction_count() && wl3_player_faction_count()>0)mask|=present();
    return mask;
}
static void *filter_members(void *list,unsigned mask) {
    void *values[64];int i,n=count(list),used=0;uint32_t root;void *result;
    if(!list || n>64)return NULL;root=wl3_gc_handle(list,0);if(!root)return NULL;
    for(i=0;i<n;i++){void *pc=item(list,i);if(live(pc) && (mask&owner_bit(faction(pc))))values[used++]=pc;}
    result=new_list(values,used);wl3_gc_free(root);return result;
}
static void *convsquads_detour(void *flow,const MethodInfo *m) {
    if(!wl3_feature_active(&script_semantics))return convsquads_original(flow,m);
    if(!flow)return NULL;
    if(F(int,flow,0x18)<2)return squad_detour(mob(F(void *,flow,0x40)),NULL);
    return filter_members(pcs(),conversation_members(flow));
}
static void *convparties_detour(void *flow,const MethodInfo *m) {
    if(!wl3_feature_active(&script_semantics))return convparties_original(flow,m);
    if(!flow)return NULL;
    if(F(int,flow,0x18)<2)return pcparty_detour(mob(F(void *,flow,0x40)),NULL);
    return filter_members(pcs(),conversation_members(flow));
}
static void *convpcs_detour(void *flow,int flavor,float range,bool incapacitated,const MethodInfo *m) {
    void *game,*result=convpcs_original(flow,flavor,range,incapacitated,m);
    if(!wl3_feature_active(&script_semantics))return result;
    game=singleton(game_parent);
    /* The world-map branch intentionally exposes the entire expedition. */
    if(game && F(int,game,0x38)==4)return result;
    return filter_members(result,conversation_members(flow));
}
static void *face_detour(void *target,script_vec3 *point,bool head,const MethodInfo *m) {
    void *list;uint32_t root;void *result;
    if(!wl3_feature_active(&script_semantics))return face_original(target,point,head,m);
    list=pcparty_detour(mob(target),NULL);if(!list)return NULL;
    root=wl3_gc_handle(list,0);if(!root)return NULL;
    result=((void *(*)(script_vec3 *,bool,void *,const MethodInfo *))wl3_method_pointer(face_party))(point,head,list,face_party);
    wl3_gc_free(root);return result;
}
static void *faceimpl_detour(void *target,script_vec3 *point,bool head,const MethodInfo *m) {
    void *list;uint32_t root;void *result;
    if(!wl3_feature_active(&script_semantics))return faceimpl_original(target,point,head,m);
    list=pcparty_detour(mob(target),NULL);if(!list)return NULL;
    root=wl3_gc_handle(list,0);if(!root)return NULL;
    result=((void *(*)(script_vec3 *,bool,void *,const MethodInfo *))wl3_method_pointer(face_party_impl))(point,head,list,face_party_impl);
    wl3_gc_free(root);return result;
}
static void *dramahost_detour(void *self,const MethodInfo *m) {
    void *list,*pc;if(!wl3_feature_active(&script_semantics))return dramahost_original(self,m);
    list=party(1,false,-1,NULL);pc=first_alive(list);return pc?pc:count(list)?item(list,0):NULL;
}
static bool available(void *pc) {
    return live(pc) && !((bool (*)(void *,const MethodInfo *))wl3_method_pointer(in_conversation))(pc,in_conversation);
}
static void *dramaavailable_detour(void *self,const MethodInfo *m) {
    const int owners[3]={0,1,232};int i,j,n;void *pc,*list;
    if(!wl3_feature_active(&script_semantics))return dramaavailable_original(self,m);
    for(i=0;i<3;i++){pc=selection(owners[i]);if(available(pc))return pc;}
    list=pcs();n=count(list);
    for(i=0;i<3;i++)for(j=0;j<n;j++){pc=item(list,j);if(faction(pc)==owners[i] && available(pc))return pc;}
    return NULL;
}
static bool client_detour(void *pc,const MethodInfo *m) {
    if(!wl3_feature_active(&script_semantics) || !pc)return client_original(pc,m);
    return wl3_script_role(faction(pc))==2;
}
static bool cnpchost_detour(int id,const MethodInfo *m) {
    void *manager,*pc;if(!wl3_feature_active(&script_semantics))return cnpchost_original(id,m);
    manager=singleton(cnpc_parent);if(!manager)return false;
    pc=((void *(*)(void *,int,const MethodInfo *))wl3_method_pointer(get_companion))(manager,id,get_companion);
    return live(pc) && faction(pc)==0;
}
static bool paired_detour(void *name,void *listener,const MethodInfo *m) {
    void *pc;int role;if(!wl3_feature_active(&script_semantics))return paired_original(name,listener,m);
    pc=mob(listener);role=wl3_script_role(faction(pc));
    return role && ((bool (*)(void *,int,int,const MethodInfo *))wl3_method_pointer(global_test))(name,0,role,global_test);
}
static void listener_detour(void *listener,void *name,int host,int client,const MethodInfo *m) {
    int role,value;if(!wl3_feature_active(&script_semantics)){listener_original(listener,name,host,client,m);return;}
    role=wl3_script_role(faction(mob(listener)));value=role==1?host:role==2?client:0;
    if(value>0)((void (*)(void *,int,const MethodInfo *))wl3_method_pointer(global_set))(name,value,global_set);
}
static bool cutscene_detour(const MethodInfo *m) {
    void *list;int i,n,local;if(!wl3_feature_active(&script_semantics))return cutscene_original(m);
    list=pcs();n=count(list);local=wl3_local_faction();
    for(i=0;i<n;i++){void *pc=item(list,i);if(live(pc) && wl3_script_other(faction(pc),local) && live(F(void *,pc,0x2f0)))return true;}
    return false;
}
static bool full_detour(void *listener,const MethodInfo *m) {
    void *pc,*list;int i,n,owned=0,f;
    if(!wl3_feature_active(&script_semantics))return full_original(listener,m);
    pc=mob(listener);f=faction(pc);if(!wl3_is_player_faction(f))return false;
    list=pcs();n=count(list);for(i=0;i<n;i++)if(faction(item(list,i))==f)owned++;
    /* Keep the authored per-owner multiplayer cap of three; global cap is six. */
    return owned>=(wl3_player_faction_count()>1?3:6) || n>=6;
}
static bool is_dead(void *pc) {return !live(pc) || ((bool (*)(void *,const MethodInfo *))wl3_method_pointer(dead_method))(pc,dead_method);}
static bool companion(void *pc) {return pc && assignable(cnpc_class,object_class(pc));}
static bool ritual_detour(void *pc,const MethodInfo *m) {
    void *list;int f,i,n,rangers=0;
    if(!wl3_feature_active(&script_semantics))return ritual_original(pc,m);
    if(is_dead(pc))return false;if(companion(pc))return true;
    f=faction(pc);if(!wl3_is_player_faction(f))return false;list=pcs();n=count(list);
    for(i=0;i<n;i++){void *p=item(list,i);if(faction(p)==f && !is_dead(p) && !companion(p))rangers++;}
    return wl3_script_sacrifice(true,false,rangers);
}
static bool canritual_detour(const MethodInfo *m) {
    void *list;int i,n,requirement;
    if(!wl3_feature_active(&script_semantics))return canritual_original(m);
    requirement=((int (*)(void *,const MethodInfo *))wl3_method_pointer(global_get))(wl3_gc_target(radiation_name),global_get);
    list=pcs();n=count(list);
    for(i=0;i<n;i++){void *pc=item(list,i);
        if(ritual_detour(pc,NULL) && ((bool (*)(void *,int,int,const MethodInfo *))wl3_method_pointer(radiation_method))(pc,4,requirement,radiation_method))return true;
    }
    return false;
}
static void *remoteconv_detour(const MethodInfo *m) {
    void *list,*best=NULL;int i,n,best_rank=4,local;uint64_t best_id=UINT64_MAX;
    if(!wl3_feature_active(&script_semantics))return remoteconv_original(m);
    list=((void *(*)(const MethodInfo *))wl3_method_pointer(remote_conversations))(remote_conversations);
    n=count(list);local=wl3_local_faction();
    for(i=0;i<n;i++) {
        void *c=item(list,i),*p;int f,rank;uint64_t id;if(!c)continue;
        p=mob(F(void *,c,0x68));f=faction(p);rank=f==1?0:f==232?1:f==0?2:3;
        if(f==local)rank=3;id=F(uint64_t,c,0x78);
        { unsigned members=wl3_conversation_members(id)&~owner_bit(local);
          if(members)rank=(members&2)?0:(members&4)?1:2;
        }
        if(rank<best_rank || (rank==best_rank && id<best_id)){best=c;best_rank=rank;best_id=id;}
    }
    return best;
}
static bool otherconv_detour(const MethodInfo *m) {
    if(!wl3_feature_active(&script_semantics))return otherconv_original(m);
    /* Vanilla already recognizes shared local conversations; also include a
     * distinct remote-only conversation returned by the registry. */
    return otherconv_original(m) || remoteconv_detour(NULL)!=NULL;
}
/* Read-only typed harness extension; no target addresses or object arguments. */
void wl3_script_probe_json(const wl3_harness_writer *w) {
    void *list,*pc;int i,n;const int owners[3]={0,1,232};
    const char *labels[4]={"host_party","client_party","host_squad","client_squad"};
    if(!wl3_feature_active(&script_semantics)){w->error("script feature inactive");return;}
    w->json("{\"local\":%d,\"present\":%u,\"pcs\":[",wl3_local_faction(),present());
    list=pcs();n=count(list);
    for(i=0;i<n;i++) {
        pc=item(list,i);if(i)w->json(",");
        if(!live(pc)){w->json("null");continue;}
        w->json("{\"id\":%d,\"owner\":%d,\"group\":%d,\"client\":%s}",F(int,pc,0x360),faction(pc),F(int,pc,0x368),client_detour(pc,NULL)?"true":"false");
    }
    pc=hostselect_detour(NULL);w->json("],\"host_selected\":%d",pc?F(int,pc,0x360):-1);
    pc=clientselect_detour(NULL);w->json(",\"client_selected\":%d,\"selections\":{",pc?F(int,pc,0x360):-1);
    for(i=0;i<3;i++){pc=selection(owners[i]);w->json("%s\"%d\":%d",i?",":"",owners[i],pc?F(int,pc,0x360):-1);}
    w->json("}");
    for(i=0;i<4;i++) {
        int j;list=party((i&1)?2:1,i>=2,-1,NULL);n=count(list);
        if(!list){w->error("party snapshot allocation failed");return;}
        w->json(",\"%s\":[",labels[i]);
        for(j=0;j<n;j++){pc=item(list,j);w->json("%s%d",j?",":"",F(int,pc,0x360));}
        w->json("]");
    }
    w->json("}");
}
static const MethodInfo *method_at(Il2CppClass *c,DWORD rva) {
    const MethodInfo *(*next)(Il2CppClass *,void **)=(const MethodInfo *(*)(Il2CppClass *,void **))wl3_il2cpp_export("il2cpp_class_get_methods");
    const MethodInfo *m;void *it=NULL;if(!c || !next)return NULL;
    while((m=next(c,&it))!=NULL)if(wl3_method_pointer(m)==wl3_rva(rva))return m;return NULL;
}
static int post(void) {
    Il2CppClass *(*parent)(Il2CppClass *)=(Il2CppClass *(*)(Il2CppClass *))wl3_il2cpp_export("il2cpp_class_get_parent");
    FieldInfo *(*field)(Il2CppClass *,const char *)=(FieldInfo *(*)(Il2CppClass *,const char *))wl3_il2cpp_export("il2cpp_class_get_field_from_name");
    const void *(*field_type)(FieldInfo *)=(const void *(*)(FieldInfo *))wl3_il2cpp_export("il2cpp_field_get_type");
    Il2CppClass *(*from_type)(const void *)=(Il2CppClass *(*)(const void *))wl3_il2cpp_export("il2cpp_class_from_type");
    Il2CppClass *s=wl3_class("","InXileScripts"),*c=wl3_class("","InXileConditionals"),*g=wl3_class("","Game");FieldInfo *f;
    if(!parent || !field || !field_type || !from_type || !g)return 0;
    game_parent=parent(g);input_parent=parent(wl3_class("","InputManager"));
    cnpc_parent=parent(wl3_class("","CnpcManager"));
    get_companion=wl3_method(wl3_class("","CnpcManager"),"GetCnpcInParty",1);
    f=field(g,"pcs");if(!f)return 0;list_class=from_type(field_type(f));
    if(!list_class || wl3_field_offset(list_class,"_items")!=0x10 || wl3_field_offset(list_class,"_size")!=0x18 || wl3_field_offset(list_class,"_version")!=0x1c)return 0;
    pc_class=wl3_class("","Pc");cnpc_class=wl3_class("","Cnpc");
    object_class=(Il2CppClass *(*)(Il2CppObject *))wl3_il2cpp_export("il2cpp_object_get_class");
    assignable=(bool (*)(Il2CppClass *,Il2CppClass *))wl3_il2cpp_export("il2cpp_class_is_assignable_from");
    mob_from_object=wl3_method(s,"GetMobFromGameObject",1);global_set=wl3_method(s,"SetGlobalValue",2);
    global_test=wl3_method(c,"IsGlobalValue",3);global_get=method_at(s,0xb411d0);
    unity_live=wl3_method(wl3_class("UnityEngine","Object"),"op_Inequality",2);
    dead_method=method_at(c,0xae7f80);radiation_method=method_at(c,0xaeca40);
    remote_conversations=wl3_method(wl3_class("","ConversationRegistry"),"FindRemoteConversations",0);
    face_party=wl3_method(s,"FacePointParty",3);face_party_impl=wl3_method(s,"FacePointPartyImpl",3);
    in_conversation=wl3_method(wl3_class("","Mob"),"IsInNonBarkNonCinematicConversation",0);
    if(!game_parent || !input_parent || !cnpc_parent || !get_companion || !pc_class || !cnpc_class || !object_class || !assignable || !mob_from_object || !global_set || !global_test || !global_get || !unity_live || !dead_method || !radiation_method || !remote_conversations || !face_party || !face_party_impl || !in_conversation)return 0;
    { const void *(*return_type)(const MethodInfo *)=(const void *(*)(const MethodInfo *))wl3_il2cpp_export("il2cpp_method_get_return_type");
      Il2CppClass *remote_list=return_type?from_type(return_type(remote_conversations)):NULL;
      if(!remote_list || wl3_field_offset(remote_list,"_items")!=0x10 || wl3_field_offset(remote_list,"_size")!=0x18)return 0;
    }
    radiation_name=wl3_gc_handle((Il2CppObject *)wl3_string_new("e6001_Ritual_Radiation_Requirement"),0);
    return radiation_name && wl3_il2cpp_export("il2cpp_gc_wbarrier_set_field");
}
static const wl3_offset_check offsets[]={
    {"","Game","pcs",0x78},{"","Game","car",0x90},{"","Game","currentState",0x38},
    {"","Mob","faction",0x164},{"","Mob","activeCutsceneZone",0x2f0},
    {"","Mob","<mobState>k__BackingField",0x10c},{"","Pc","movementGroup",0x368},{"","Pc","runtimeUniqueId",0x360},
    {"","InputManager","currentSelectedPc",0x58},{"","InputManager","otherPlayerSelectedPc",0x60},
    {"","NetworkFlowChartPlayer","Listener",0x68},{"","NetworkFlowChartPlayer","remoteId",0x78},
    {"","FlowChartPlayer","numPeopleInConversation",0x18},{"","FlowChartPlayer","RemoteId",0x20},
    {"","FlowChartPlayer","<ListenerObject>k__BackingField",0x40}
};
/* Generated exact hooks appended by agents/t11-scripts/gen_hooks.py. */
static const unsigned char client_bytes[]={0x48,0x83,0xec,0x28,0x48,0x85,0xc9,0x74,0x0f,0x83,0xb9,0x64,0x01,0x00,0x00,0x01};
static const unsigned char paired_bytes[]={0x48,0x89,0x5c,0x24,0x08,0x48,0x89,0x74,0x24,0x10,0x57,0x48,0x83,0xec,0x20,0x80,0x3d,0x60,0x96,0x0f,0x03,0x00,0x48,0x8b,0xfa,0x48,0x8b,0xf1,0x75,0x12,0x8b,0x0d,0xec,0xe4,0x93,0x02};
static const unsigned char listener_bytes[]={0x48,0x89,0x5c,0x24,0x08,0x48,0x89,0x6c,0x24,0x10,0x48,0x89,0x74,0x24,0x18,0x57,0x48,0x83,0xec,0x20,0x80,0x3d,0xe9,0xd0,0x08,0x03,0x00,0x41,0x8b,0xf1,0x41,0x8b,0xe8};
static const unsigned char hostparty_bytes[]={0x48,0x83,0xec,0x28,0x80,0x3d,0x7a,0x01,0x0a,0x03,0x00,0x75,0x12,0x8b,0x0d,0x2d,0x76,0x8e,0x02,0xe8,0x88,0xfe,0x7a,0xff,0xc6,0x05,0x66,0x01,0x0a,0x03,0x01,0x48,0x8b,0x0d,0xaa,0x5f,0x0d,0x03};
static const wl3_fixup hostparty_fix[]={{6,11,WL3_RIP32}};
static const unsigned char clientparty_bytes[]={0x48,0x83,0xec,0x28,0x80,0x3d,0x7b,0x0c,0x0a,0x03,0x00,0x75,0x12,0x8b,0x0d,0xdd,0x7e,0x8e,0x02,0xe8,0x88,0x09,0x7b,0xff,0xc6,0x05,0x67,0x0c,0x0a,0x03,0x01,0x48,0x8b,0x0d,0xaa,0x6a,0x0d,0x03};
static const wl3_fixup clientparty_fix[]={{6,11,WL3_RIP32}};
static const unsigned char hostsquad_bytes[]={0x40,0x53,0x48,0x83,0xec,0x20,0x80,0x3d,0xb6,0xff,0x09,0x03,0x00,0x75,0x12,0x8b,0x0d,0xd7,0x74,0x8e,0x02,0xe8,0xc6,0xfc,0x7a,0xff,0xc6,0x05,0xa2,0xff,0x09,0x03,0x01};
static const unsigned char clientsquad_bytes[]={0x40,0x53,0x48,0x83,0xec,0x20,0x80,0x3d,0x37,0x0a,0x0a,0x03,0x00,0x75,0x12,0x8b,0x0d,0x03,0x7d,0x8e,0x02,0xe8,0x46,0x07,0x7b,0xff,0xc6,0x05,0x23,0x0a,0x0a,0x03,0x01};
static const unsigned char hostselect_bytes[]={0x48,0x83,0xec,0x28,0x80,0x3d,0x96,0x00,0x0a,0x03,0x00,0x75,0x12,0x8b,0x0d,0x91,0x75,0x8e,0x02,0xe8,0xa8,0xfd,0x7a,0xff,0xc6,0x05,0x82,0x00,0x0a,0x03,0x01,0x48,0x8b,0x0d,0xca,0x5e,0x0d,0x03};
static const wl3_fixup hostselect_fix[]={{6,11,WL3_RIP32}};
static const unsigned char clientselect_bytes[]={0x48,0x83,0xec,0x28,0x80,0x3d,0x97,0x0b,0x0a,0x03,0x00,0x75,0x12,0x8b,0x0d,0x31,0x7e,0x8e,0x02,0xe8,0xa8,0x08,0x7b,0xff,0xc6,0x05,0x83,0x0b,0x0a,0x03,0x01,0x48,0x8b,0x05,0xfa,0x15,0x0e,0x03};
static const wl3_fixup clientselect_fix[]={{6,11,WL3_RIP32}};
static const unsigned char hostfallback_bytes[]={0x40,0x53,0x48,0x83,0xec,0x20,0x80,0x3d,0xf2,0xd4,0x09,0x03,0x00,0x75,0x12,0x8b,0x0d,0xd3,0x4e,0x8e,0x02,0xe8,0x06,0xd2,0x7a,0xff,0xc6,0x05,0xde,0xd4,0x09,0x03,0x01};
static const unsigned char clientfallback_bytes[]={0x40,0x53,0x48,0x83,0xec,0x20,0x80,0x3d,0xa3,0xd5,0x09,0x03,0x00,0x75,0x12,0x8b,0x0d,0x67,0x4f,0x8e,0x02,0xe8,0xb6,0xd2,0x7a,0xff,0xc6,0x05,0x8f,0xd5,0x09,0x03,0x01};
static const unsigned char hostliving_bytes[]={0x40,0x53,0x48,0x83,0xec,0x20,0x80,0x3d,0x2a,0xfc,0x09,0x03,0x00,0x75,0x12,0x8b,0x0d,0xfb,0x71,0x8e,0x02,0xe8,0x36,0xf9,0x7a,0xff,0xc6,0x05,0x16,0xfc,0x09,0x03,0x01};
static const unsigned char clientliving_bytes[]={0x40,0x53,0x48,0x83,0xec,0x20,0x80,0x3d,0x7b,0xfd,0x09,0x03,0x00,0x75,0x12,0x8b,0x0d,0x0f,0x73,0x8e,0x02,0xe8,0x86,0xfa,0x7a,0xff,0xc6,0x05,0x67,0xfd,0x09,0x03,0x01};
static const unsigned char squad_bytes[]={0x48,0x89,0x5c,0x24,0x18,0x48,0x89,0x7c,0x24,0x20,0x41,0x56,0x48,0x83,0xec,0x20,0x80,0x3d,0x2d,0xd5,0x09,0x03,0x00,0x4c,0x8b,0xf1,0x75,0x12,0x8b,0x0d,0x4a,0x4e,0x8e,0x02};
static const unsigned char cutscene_bytes[]={0x48,0x83,0xec,0x28,0x80,0x3d,0xa1,0x71,0x0f,0x03,0x00,0x75,0x12,0x8b,0x0d,0xb1,0xc5,0x93,0x02,0xe8,0x18,0x72,0x80,0xff,0xc6,0x05,0x8d,0x71,0x0f,0x03,0x01,0x48,0x8b,0x05,0x6a,0x7f,0x13,0x03};
static const wl3_fixup cutscene_fix[]={{6,11,WL3_RIP32}};
static const unsigned char full_bytes[]={0x48,0x89,0x5c,0x24,0x08,0x57,0x48,0x83,0xec,0x20,0x80,0x3d,0xad,0x77,0x0f,0x03,0x00,0x48,0x8b,0xf9,0x75,0x12,0x8b,0x0d,0x5c,0xca,0x93,0x02,0xe8,0x0f,0x78,0x80,0xff};
static const unsigned char ritual_bytes[]={0x48,0x89,0x4c,0x24,0x08,0x55,0x56,0x57,0x41,0x54,0x41,0x55,0x41,0x56,0x41,0x57,0x48,0x81,0xec,0x80,0x00,0x00,0x00,0x48,0x8d,0x6c,0x24,0x20,0x48,0xc7,0x45,0x30,0xfe,0xff,0xff,0xff,0x48,0x89,0x9d,0xa8,0x00,0x00,0x00,0x4c,0x8b,0xe1,0x80,0x3d,0x10,0x41,0x0f,0x03,0x00};
static const unsigned char canritual_bytes[]={0x40,0x55,0x56,0x57,0x41,0x54,0x41,0x55,0x41,0x56,0x41,0x57,0x48,0x81,0xec,0x90,0x00,0x00,0x00,0x48,0x8d,0x6c,0x24,0x20,0x48,0xc7,0x45,0x40,0xfe,0xff,0xff,0xff};
static const unsigned char remoteconv_bytes[]={0x40,0x53,0x48,0x83,0xec,0x20,0x80,0x3d,0xf2,0xd6,0x09,0x03,0x00,0x75,0x12,0x8b,0x0d,0x97,0x50,0x8e,0x02,0xe8,0x56,0xd4,0x7a,0xff,0xc6,0x05,0xde,0xd6,0x09,0x03,0x01};
static const unsigned char otherconv_bytes[]={0x33,0xc9,0xe9,0x69,0xb6,0xe3,0xff};
static const wl3_fixup otherconv_fix[]={{3,7,WL3_REL32}};
static const unsigned char pcparty_bytes[]={0x48,0x89,0x5c,0x24,0x08,0x57,0x48,0x83,0xec,0x20,0x80,0x3d,0x22,0xed,0x09,0x03,0x00,0x48,0x8b,0xf9,0x75,0x12,0x8b,0x0d,0xd0,0x63,0x8e,0x02,0xe8,0x3f,0xe9,0x7a,0xff};
static const unsigned char convsquads_bytes[]={0x40,0x53,0x48,0x83,0xec,0x20,0x80,0x3d,0xb0,0xd1,0x09,0x03,0x00,0x48,0x8b,0xd9,0x75,0x12,0x8b,0x0d,0xf0,0x4a,0x8e,0x02,0xe8,0xd3,0xcd,0x7a,0xff,0xc6,0x05,0x99,0xd1,0x09,0x03,0x01};
static const unsigned char convpcs_bytes[]={0x44,0x88,0x4c,0x24,0x20,0x57,0x41,0x54,0x41,0x55,0x48,0x81,0xec,0x90,0x00,0x00,0x00,0x80,0x3d,0x78,0xdf,0x09,0x03,0x00,0x45,0x0f,0xb6,0xe1,0x0f,0x29,0x7c,0x24,0x60};
static const unsigned char face_bytes[]={0x48,0x89,0x6c,0x24,0x10,0x48,0x89,0x74,0x24,0x18,0x48,0x89,0x7c,0x24,0x20,0x41,0x56,0x48,0x83,0xec,0x20,0x80,0x3d,0xb4,0x37,0x0a,0x03,0x00,0x45,0x0f,0xb6,0xf0};
static const unsigned char faceimpl_bytes[]={0x48,0x89,0x5c,0x24,0x08,0x48,0x89,0x6c,0x24,0x10,0x48,0x89,0x74,0x24,0x18,0x57,0x48,0x83,0xec,0x20,0x80,0x3d,0x56,0x38,0x0a,0x03,0x00,0x41,0x0f,0xb6,0xe8,0x48,0x8b,0xfa};
static const unsigned char dramahost_bytes[]={0x48,0x89,0x6c,0x24,0x20,0x41,0x56,0x48,0x83,0xec,0x20,0x80,0x3d,0x1d,0x3b,0x67,0x02,0x00,0x4c,0x8b,0xf1,0x75,0x12,0x8b,0x0d,0x3b,0x49,0xf6,0x01,0xe8,0x7e,0xaf,0xd7,0xfe};
static const unsigned char dramaavailable_bytes[]={0x48,0x83,0xec,0x28,0x80,0x3d,0x1b,0xcf,0x66,0x02,0x00,0x75,0x12,0x8b,0x0d,0xfd,0xec,0xf5,0x01,0xe8,0x18,0x43,0xd7,0xfe,0xc6,0x05,0x07,0xcf,0x66,0x02,0x01,0x48,0x8b,0x0d,0xea,0x55,0x6a,0x02};
static const wl3_fixup dramaavailable_fix[]={{6,11,WL3_RIP32}};
static const unsigned char cnpchost_bytes[]={0x40,0x53,0x48,0x83,0xec,0x20,0x80,0x3d,0xaa,0x99,0x0f,0x03,0x00,0x8b,0xd9,0x75,0x12,0x8b,0x0d,0x61,0xe7,0x93,0x02,0xe8,0x14,0x9a,0x80,0xff,0xc6,0x05,0x94,0x99,0x0f,0x03,0x01};
static const unsigned char convparties_bytes[]={0x40,0x53,0x48,0x83,0xec,0x20,0x80,0x3d,0x01,0xda,0x09,0x03,0x00,0x48,0x8b,0xd9,0x75,0x12,0x8b,0x0d,0x04,0x52,0x8e,0x02,0xe8,0x23,0xd6,0x7a,0xff,0xc6,0x05,0xea,0xd9,0x09,0x03,0x01};
static const wl3_hook hooks[]={
{{"client",0xAEB150,client_bytes,NULL,sizeof(client_bytes),NULL,0},7,(void *)client_detour,&client_original},
{{"paired",0xAE79D0,paired_bytes,NULL,sizeof(paired_bytes),NULL,0},5,(void *)paired_detour,&paired_original},
{{"listener",0xB542E0,listener_bytes,NULL,sizeof(listener_bytes),NULL,0},5,(void *)listener_detour,&listener_original},
{{"hostparty",0xB41250,hostparty_bytes,NULL,sizeof(hostparty_bytes),hostparty_fix,WL3_COUNT(hostparty_fix)},11,(void *)hostparty_detour,&hostparty_original},
{{"clientparty",0xB40750,clientparty_bytes,NULL,sizeof(clientparty_bytes),clientparty_fix,WL3_COUNT(clientparty_fix)},11,(void *)clientparty_detour,&clientparty_original},
{{"hostsquad",0xB41410,hostsquad_bytes,NULL,sizeof(hostsquad_bytes),NULL,0},6,(void *)hostsquad_detour,&hostsquad_original},
{{"clientsquad",0xB40990,clientsquad_bytes,NULL,sizeof(clientsquad_bytes),NULL,0},6,(void *)clientsquad_detour,&clientsquad_original},
{{"hostselect",0xB41330,hostselect_bytes,NULL,sizeof(hostselect_bytes),hostselect_fix,WL3_COUNT(hostselect_fix)},11,(void *)hostselect_detour,&hostselect_original},
{{"clientselect",0xB40830,clientselect_bytes,NULL,sizeof(clientselect_bytes),clientselect_fix,WL3_COUNT(clientselect_fix)},11,(void *)clientselect_detour,&clientselect_original},
{{"hostfallback",0xB43ED0,hostfallback_bytes,NULL,sizeof(hostfallback_bytes),NULL,0},6,(void *)hostfallback_detour,&hostfallback_original},
{{"clientfallback",0xB43E20,clientfallback_bytes,NULL,sizeof(clientfallback_bytes),NULL,0},6,(void *)clientfallback_detour,&clientfallback_original},
{{"hostliving",0xB417A0,hostliving_bytes,NULL,sizeof(hostliving_bytes),NULL,0},6,(void *)hostliving_detour,&hostliving_original},
{{"clientliving",0xB41650,clientliving_bytes,NULL,sizeof(clientliving_bytes),NULL,0},6,(void *)clientliving_detour,&clientliving_original},
{{"squad",0xB43F80,squad_bytes,NULL,sizeof(squad_bytes),NULL,0},5,(void *)squad_detour,&squad_original},
{{"cutscene",0xAE9EC0,cutscene_bytes,NULL,sizeof(cutscene_bytes),cutscene_fix,WL3_COUNT(cutscene_fix)},11,(void *)cutscene_detour,&cutscene_original},
{{"full",0xAE98C0,full_bytes,NULL,sizeof(full_bytes),NULL,0},5,(void *)full_detour,&full_original},
{{"ritual",0xAECF70,ritual_bytes,NULL,sizeof(ritual_bytes),NULL,0},5,(void *)ritual_detour,&ritual_original},
{{"canritual",0xAED650,canritual_bytes,NULL,sizeof(canritual_bytes),NULL,0},6,(void *)canritual_detour,&canritual_original},
{{"remoteconv",0xB43C80,remoteconv_bytes,NULL,sizeof(remoteconv_bytes),NULL,0},6,(void *)remoteconv_detour,&remoteconv_original},
{{"otherconv",0xAE9EB0,otherconv_bytes,NULL,sizeof(otherconv_bytes),otherconv_fix,WL3_COUNT(otherconv_fix)},7,(void *)otherconv_detour,&otherconv_original},
{{"pcparty",0xB42790,pcparty_bytes,NULL,sizeof(pcparty_bytes),NULL,0},5,(void *)pcparty_detour,&pcparty_original},
{{"convsquads",0xB44300,convsquads_bytes,NULL,sizeof(convsquads_bytes),NULL,0},6,(void *)convsquads_detour,&convsquads_original},
{{"convpcs",0xB43530,convpcs_bytes,NULL,sizeof(convpcs_bytes),NULL,0},5,(void *)convpcs_detour,&convpcs_original},
{{"face",0xB3DCD0,face_bytes,NULL,sizeof(face_bytes),NULL,0},5,(void *)face_detour,&face_original},
{{"faceimpl",0xB3DC30,faceimpl_bytes,NULL,sizeof(faceimpl_bytes),NULL,0},5,(void *)faceimpl_detour,&faceimpl_original},
{{"dramahost",0x1576150,dramahost_bytes,NULL,sizeof(dramahost_bytes),NULL,0},5,(void *)dramahost_detour,&dramahost_original},
{{"dramaavailable",0x157CDC0,dramaavailable_bytes,NULL,sizeof(dramaavailable_bytes),dramaavailable_fix,WL3_COUNT(dramaavailable_fix)},11,(void *)dramaavailable_detour,&dramaavailable_original},
{{"cnpchost",0xAE76C0,cnpchost_bytes,NULL,sizeof(cnpchost_bytes),NULL,0},6,(void *)cnpchost_detour,&cnpchost_original},
{{"convparties",0xB43AB0,convparties_bytes,NULL,sizeof(convparties_bytes),NULL,0},6,(void *)convparties_detour,&convparties_original}
};
static const char *const deps[]={"identity_assign","ui_api","ui_presentation","conversations"};
static wl3_feature script_semantics={"script_semantics",WL3_REQUIRES_3P|WL3_MANDATORY,NULL,0,hooks,WL3_COUNT(hooks),offsets,WL3_COUNT(offsets),post,deps,WL3_COUNT(deps),0,0};
WL3_REGISTER(script_semantics);
