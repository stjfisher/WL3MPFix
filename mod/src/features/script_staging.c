#include "../core/il2cpp.h"
#include "../game/players.h"
#include "ui_api.h"
#include <string.h>
#include <stdio.h>
#define WL3_STAGING_POLICY
#include "script_staging_policy.c"
#define F(t,p,o) (*(t *)((unsigned char *)(p)+(o)))
/* Evidence: t11-scripts_fix1_opening.c, fix1_teleport.c, fix1_later.c.
 * Only the four authored pair placement CALLs are redirected. A script that
 * teleports one explicit target elsewhere never implicitly moves other PCs. */
static wl3_feature script_staging;
static Il2CppClass *game_parent,*go_class,*transform_class;
static const MethodInfo *ctor,*server_method,*skip_method,*combat_method,*cover_method;
typedef void *(*teleport_fn)(void *,void *,bool,const MethodInfo *);
static bool (*waypoints_original)(void *,const MethodInfo *);
static bool (*jarret_original)(void *,const MethodInfo *);
static bool (*hostage_original)(void *,const MethodInfo *);
typedef struct {stage_vec first;void *first_pc;bool valid;} stage_pair;
static __declspec(thread) stage_pair pair[2];
static void *game(void) {void *g=NULL;return wl3_static_get(game_parent,"instance",&g)?g:NULL;}
static bool host(void) {
    return ((bool (*)(const MethodInfo *))wl3_method_pointer(server_method))(server_method);
}
static bool vector(void *transform,const char *name,stage_vec *v) {
    void *b=wl3_ui_unbox(wl3_ui_call(transform,name,0,NULL));if(!b)return false;
    memcpy(v,b,sizeof(*v));return true;
}
/* Bare Transform, parented to the authored waypoint for scene lifetime. Never
 * clone the original GameObject: it could contain triggers or other scripts.
 * Reusing a named child bounds repeated staging at the same waypoint. */
static void *marker(void *parent,stage_vec pos,int index) {
    char name[48];void *args[2],*tr,*go,*boxed;float rotation[4];uint32_t root;bool world=true;
    sprintf_s(name,sizeof(name),"WL3MP_formation_%d",index);
    args[0]=wl3_string_new(name);tr=wl3_ui_call(parent,"Find",1,args);
    if(!wl3_ui_alive(tr)) {
        go=wl3_object_new(go_class);if(!go)return NULL;
        root=wl3_gc_handle(go,0);if(!root)return NULL;
        wl3_ui_invoke(ctor,go,args);tr=wl3_ui_call(go,"get_transform",0,NULL);
        if(tr){args[0]=parent;args[1]=&world;wl3_ui_call(tr,"SetParent",2,args);}
        wl3_gc_free(root);if(!tr)return NULL;
    }
    boxed=wl3_ui_unbox(wl3_ui_call(parent,"get_rotation",0,NULL));if(!boxed)return NULL;
    memcpy(rotation,boxed,sizeof(rotation));args[0]=&pos;wl3_ui_call(tr,"set_position",1,args);
    args[0]=rotation;wl3_ui_call(tr,"set_rotation",1,args);
    return tr;
}
static void *original_teleport(void *target,void *destination,bool force,const MethodInfo *m) {
    return ((teleport_fn)wl3_rva(0xb59630))(target,destination,force,m);
}
static void *first_call(int phase,void *target,void *destination,bool force,const MethodInfo *m) {
    if(wl3_feature_active(&script_staging) && host()) {
        void *tr=wl3_ui_call(destination,"get_transform",0,NULL);
        pair[phase].valid=vector(tr,"get_position",&pair[phase].first);
        pair[phase].first_pc=target; /* comparison only; consumed in the same native call frame */
    }
    return original_teleport(target,destination,force,m);
}
static void *second_call(int phase,void *target,void *destination,bool force,const MethodInfo *m) {
    void *result,*g,*pcs,*anchor,*points[4]={0},*extras[4]={0};int n,i;stage_vec last,right,p;
    stage_pair context=pair[phase];pair[phase].valid=false;
    if(!wl3_feature_active(&script_staging) || !host() || !context.valid)return original_teleport(target,destination,force,m);
    g=game();pcs=g?F(void *,g,0x78):NULL;n=wl3_ui_count(pcs);
    if(n<3 || n>6 || wl3_ui_call(wl3_ui_item(pcs,0),"get_gameObject",0,NULL)!=context.first_pc ||
       wl3_ui_call(wl3_ui_item(pcs,1),"get_gameObject",0,NULL)!=target)return original_teleport(target,destination,force,m);
    anchor=wl3_ui_call(destination,"get_transform",0,NULL);
    if(!vector(anchor,"get_position",&last) || !vector(anchor,"get_right",&right))return original_teleport(target,destination,force,m);
    /* Prepare the entire extension before issuing any extra commands. */
    for(i=2;i<n;i++) {
        void *pc=wl3_ui_item(pcs,i),*tr;
        if(!pc || !wl3_is_player_faction(F(int,pc,0x164)) || !stage_position(context.first,last,right,i-1,&p))break;
        tr=marker(anchor,p,i);if(!tr)break;
        points[i-2]=wl3_ui_call(tr,"get_gameObject",0,NULL);
        extras[i-2]=wl3_ui_call(pc,"get_gameObject",0,NULL);
        if(!points[i-2] || !extras[i-2])break;
    }
    result=original_teleport(target,destination,force,m);
    if(i!=n){wl3_log("script_staging pair phase=%d extension preparation failed; no extra PC changed",phase);return result;}
    for(i=2;i<n;i++) {
        void *args[3];args[0]=extras[i-2];
        if(phase==1){wl3_ui_invoke(skip_method,NULL,args);wl3_ui_invoke(combat_method,NULL,args);}
        original_teleport(extras[i-2],points[i-2],force,m);
        if(phase==1){int cover=1,direction=1;args[1]=&cover;args[2]=&direction;wl3_ui_invoke(cover_method,NULL,args);}
        wl3_log("script_staging phase=%d included pc index=%d faction=%d",phase,i,F(int,wl3_ui_item(pcs,i),0x164));
    }
    return result;
}
static void *cc_first(void *t,void *d,bool f,const MethodInfo *m){return first_call(0,t,d,f,m);}
static void *cc_second(void *t,void *d,bool f,const MethodInfo *m){return second_call(0,t,d,f,m);}
static void *intro_first(void *t,void *d,bool f,const MethodInfo *m){return first_call(1,t,d,f,m);}
static void *intro_second(void *t,void *d,bool f,const MethodInfo *m){return second_call(1,t,d,f,m);}

/* Later conversation staging already loops all PCs, but discards indices beyond
 * the authored Transform[]. Extend that array once, before its native loop. */
static void expand_points(void *owner,size_t offset,int n) {
    void *old=F(void *,owner,offset),*a,*last_tr;size_t length=old?F(size_t,old,0x18):0;
    int i;uint32_t root;stage_vec first,last,right,p;
    if(length<1 || length>=(size_t)n || n>6)return;
    last_tr=F(void *,old,0x20+(length-1)*8);
    if(!vector(last_tr,"get_position",&last) || !vector(last_tr,"get_right",&right))return;
    first=last;
    if(length>1 && !vector(F(void *,old,0x20+(length-2)*8),"get_position",&first))return;
    a=wl3_array_new(transform_class,(size_t)n);root=a?wl3_gc_handle(a,0):0;if(!root)return;
    for(i=0;i<n;i++) {
        void *tr;
        if((size_t)i<length)tr=F(void *,old,0x20+(size_t)i*8);
        else {
            if(!stage_position(first,last,right,i-(int)length+1,&p))break;
            tr=marker(last_tr,p,i);
        }
        if(!tr || !wl3_store_reference(a,(void **)((char *)a+0x20+(size_t)i*8),tr))break;
    }
    if(i==n && wl3_store_reference(owner,(void **)((char *)owner+offset),a))wl3_log("script_staging extended waypoints %zu -> %d",length,n);
    else wl3_log("script_staging waypoint expansion failed; original array retained");
    wl3_gc_free(root);
}
static bool waypoints_detour(void *self,const MethodInfo *m) {
    if(wl3_feature_active(&script_staging) && host() && F(int,self,0x10)==0)
        expand_points(self,0x30,wl3_ui_count(F(void *,self,0x28)));
    return waypoints_original(self,m);
}
static bool hostage_detour(void *self,const MethodInfo *m) {
    if(wl3_feature_active(&script_staging) && host() && F(int,self,0x10)==0) {
        void *cutscene=F(void *,self,0x20),*g=game();
        if(cutscene && g)expand_points(cutscene,0x70,wl3_ui_count(F(void *,g,0x78)));
    }
    return hostage_original(self,m);
}
static bool jarret_detour(void *self,const MethodInfo *m) {
    if(wl3_feature_active(&script_staging) && host() && F(int,self,0x10)==0) {
        void *g=game(),*list=g?F(void *,g,0x78):NULL;int n=wl3_ui_count(list),i;
        for(i=2;i<n && i<6;i++) {
            void *pc=wl3_ui_item(list,i),*args[1];
            if(pc && wl3_is_player_faction(F(int,pc,0x164))) {
                args[0]=wl3_ui_call(pc,"get_gameObject",0,NULL);wl3_ui_invoke(combat_method,NULL,args);
            }
        }
    }
    return jarret_original(self,m);
}
static int post(void) {
    Il2CppClass *(*parent)(Il2CppClass *)=(Il2CppClass *(*)(Il2CppClass *))wl3_il2cpp_export("il2cpp_class_get_parent");
    Il2CppClass *c=wl3_class("","InXileScripts");if(!parent)return 0;
    game_parent=parent(wl3_class("","Game"));go_class=wl3_class("UnityEngine","GameObject");transform_class=wl3_class("UnityEngine","Transform");
    ctor=wl3_method(go_class,".ctor",1);server_method=wl3_method(wl3_class("","NetworkUtils"),"get_IsServer",0);
    skip_method=wl3_method(c,"SkipNextCommandMove",1);combat_method=wl3_method(c,"EnterCombatAnimationState",1);cover_method=wl3_method(c,"EnterCoverAnimationState",3);
    return game_parent && go_class && transform_class && ctor && server_method && skip_method && combat_method && cover_method;
}
static const wl3_offset_check offsets[]={
    {"","Game","pcs",0x78},{"","Mob","faction",0x164},
    {"","Drama_m2001_OnLoad_Redesign.<MovePCsToWaypoints>d__157","<>1__state",0x10},
    {"","Drama_m2001_OnLoad_Redesign.<MovePCsToWaypoints>d__157","pcs",0x28},
    {"","Drama_m2001_OnLoad_Redesign.<MovePCsToWaypoints>d__157","waypoints",0x30},
    {"","Cutscene_m2001_HostageTakerIntro.<StartCutsceneImpl>d__10","<>1__state",0x10},
    {"","Cutscene_m2001_HostageTakerIntro.<StartCutsceneImpl>d__10","<>4__this",0x20},
    {"","Cutscene_m2001_HostageTakerIntro","partyMovePoints",0x70},
    {"","Cutscene_m2001_Dam_JarretDorseyIntro.<DoSequence_MoveParty>d__16","<>1__state",0x10}
};
/* Generated declarations below. */
static const unsigned char cc_first_bytes[]={0xe8,0x8f,0x7a,0x8f,0xff};
static const unsigned char cc_second_bytes[]={0xe8,0xc4,0x79,0x8f,0xff};
static const unsigned char intro_first_bytes[]={0xe8,0xc1,0x69,0x90,0xff};
static const unsigned char intro_second_bytes[]={0xe8,0xef,0x67,0x90,0xff};
static const wl3_fixup call_fix[]={{1,5,WL3_REL32}};
static const unsigned char waypoints_bytes[]={0x40,0x56,0x48,0x83,0xec,0x50,0x80,0x3d,0xc9,0x4e,0x98,0x02,0x00,0x48,0x8b,0xf1,0x75,0x12,0x8b,0x0d,0xd8,0xbb,0x1c,0x02,0xe8,0x93,0x07,0x09,0xff,0xc6,0x05,0xb2,0x4e,0x98,0x02,0x01,0x8b,0x46,0x10,0x48,0x89,0x5c,0x24,0x60};
static const unsigned char jarret_bytes[]={0x48,0x89,0x5c,0x24,0x10,0x56,0x48,0x83,0xec,0x50,0x80,0x3d,0x11,0xa3,0x4a,0x02,0x00,0x48,0x8b,0xd9,0x75,0x12,0x8b,0x0d,0x38,0x3f,0xce,0x01,0xe8,0xaf,0x04,0xbb,0xfe,0xc6,0x05,0xfa,0xa2,0x4a,0x02,0x01};
static const unsigned char hostage_bytes[]={0x40,0x53,0x57,0x48,0x83,0xec,0x78,0x80,0x3d,0x54,0x82,0x4a,0x02,0x00,0x48,0x8b,0xf9,0x75,0x12,0x8b,0x0d,0xcf,0xc5,0xd9,0x01,0xe8,0xe2,0xe3,0xba,0xfe,0xc6,0x05,0x3d,0x82,0x4a,0x02,0x01,0x48,0x63,0x47,0x10};
static const wl3_patch patches[]={
{{"pair staging cc_first",0x1261B9C,cc_first_bytes,NULL,sizeof(cc_first_bytes),call_fix,1},0,5,WL3_CALL,NULL,0,(void *)cc_first},
{{"pair staging cc_second",0x1261C67,cc_second_bytes,NULL,sizeof(cc_second_bytes),call_fix,1},0,5,WL3_CALL,NULL,0,(void *)cc_second},
{{"pair staging intro_first",0x1252C6A,intro_first_bytes,NULL,sizeof(intro_first_bytes),call_fix,1},0,5,WL3_CALL,NULL,0,(void *)intro_first},
{{"pair staging intro_second",0x1252E3C,intro_second_bytes,NULL,sizeof(intro_second_bytes),call_fix,1},0,5,WL3_CALL,NULL,0,(void *)intro_second}
};
static const wl3_hook hooks[]={
{{"staging waypoints",0x1260940,waypoints_bytes,NULL,sizeof(waypoints_bytes),NULL,0},6,(void *)waypoints_detour,&waypoints_original},
{{"staging jarret",0x1740C20,jarret_bytes,NULL,sizeof(jarret_bytes),NULL,0},5,(void *)jarret_detour,&jarret_original},
{{"staging hostage",0x1742CF0,hostage_bytes,NULL,sizeof(hostage_bytes),NULL,0},7,(void *)hostage_detour,&hostage_original}
};
static const char *const deps[]={"identity_assign","ui_api"};
static wl3_feature script_staging={"script_staging",WL3_REQUIRES_3P|WL3_MANDATORY,patches,WL3_COUNT(patches),hooks,WL3_COUNT(hooks),offsets,WL3_COUNT(offsets),post,deps,WL3_COUNT(deps),0,0};
WL3_REGISTER(script_staging);
