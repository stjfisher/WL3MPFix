/* plate_resync (t46-clone-sensor; owner decision orchestrator-D-plates): base-game fix for the inverted
 * pressure plates of Finster's experiment in Irv's room (ar_a2401_Flophouse, Drama_a2001_IrvsExperiment).
 *
 * Bug (agents/t46-clone-sensor/REPORT.md, re/out/t46_trig.c, live runs 20261014-085919-991204 and
 * 20261014-092631-020811): each plate is a TriggerInteractable "TriggerExperimentN" (EnterFirstTriggerAndEmpty)
 * whose only connected interactable is the hidden InteractableController "INT_Switch_N (Under scene)". The
 * first body on the plate toggles the switch and the plate becoming empty toggles it again; the drama counts
 * ON switches into a2001_DYBMN_ExperimentCounter, which Finster's desk needs at 2. On a load the switch state
 * comes back from the save, but TriggerGeneric.Awake disabled the trigger collider and Start deferred
 * EnableCollider(true) to EventInfo_SceneLoadedAndReady (TriggerGeneric.OnSceneLoaded, RVA 0xDC0C50). That event
 * arrives after Game.IsLoading is false, so a body already standing on the plate re-enters and toggles the
 * switch a second time: a save made with someone on a plate loads with that plate inverted, for good.
 *
 * Fix (host only; at most ONE toggle per switch per load, because Interactable.StartInteraction (0xC6AC60)
 * defers every interaction by 10 ms and cancels a pending one, so two close toggles can collapse into one on a
 * peer - seen live on guest B with a reset-then-retoggle design):
 *  1. Hook TriggerGeneric.OnSceneLoaded. After the original has enabled the collider (before the next physics
 *     step delivers OnTriggerEnter), for exactly the two experiment plates measure who really stands on the
 *     plate: Physics.OverlapSphere around the box, each candidate filtered by the trigger's own
 *     TriggerGeneric.CanTrigger and by Physics.ComputePenetration against the trigger's BoxCollider.
 *  2. Saved switch ON and plate empty: run the plate's own TriggerInteractable.DoOnTrigger once (the vanilla
 *     server toggle: switch, cable visual and drama counter follow and replicate as usual).
 *     Saved switch ON and plate occupied: arm a one-shot suppression of the load-time re-toggle.
 *     Saved switch OFF: nothing; vanilla's load-time enter switches an occupied plate ON (live-proven).
 *  3. Hook TriggerInteractable.DoOnTrigger (RVA 0xDC2100): an armed plate's first call within 5 s that comes
 *     from an enter (numInTrigger > 0) is skipped - exactly vanilla's own "counted while loading, not fired" path.
 * Scope: only these two plates (census agents/t46-clone-sensor/census.txt, t46-clone-sensor-D6). Not
 * WL3_REQUIRES_3P / DEBUG_ONLY: a vanilla defect fixed for single player, 2 and 3 players; no wire change;
 * nothing new is saved (only the switch state the save already holds is corrected). Any resolution,
 * identification or measurement failure leaves vanilla behaviour and logs. */
#include "../core/framework.h"
#include "../core/il2cpp.h"
#include <string.h>

/* Pure decisions, unit-tested (mod/test/test_plate_resync.c). */
enum { WL3_PLATE_NOT_OURS = 0, WL3_PLATE_KEEP = 1, WL3_PLATE_RESET = 2, WL3_PLATE_SUPPRESS = 3, WL3_PLATE_ANOMALY = -1 };
int wl3_plate_resync_decide(int is_server,int trigger_type,int connected_count,int trigger_index,int switch_index,
                            int id_index,int occupants,int switch_active) {
    if(!is_server || trigger_type!=5 || connected_count!=1)return WL3_PLATE_NOT_OURS;
    if(trigger_index<1 || trigger_index>2 || switch_index!=trigger_index || id_index!=trigger_index)return WL3_PLATE_NOT_OURS;
    if(occupants<0)return WL3_PLATE_ANOMALY;            /* measurement failed: leave vanilla */
    if(!switch_active)return WL3_PLATE_KEEP;            /* vanilla's load-time enter switches an occupied plate ON */
    return occupants?WL3_PLATE_SUPPRESS:WL3_PLATE_RESET;
}
/* An armed plate skips its DoOnTrigger once: only for an enter (numInTrigger > 0) before the deadline. */
int wl3_plate_consume(int armed,int same_trigger,unsigned long long now_ms,unsigned long long deadline_ms,int num_in_trigger) {
    return armed && same_trigger && now_ms<=deadline_ms && num_in_trigger>0;
}
/* "TriggerExperiment1" -> 1, "INT_Switch_2 (Under scene)" -> 2, unique id containing the switch GUID -> 1/2; else 0. */
int wl3_plate_trigger_index(const char *name) {
    if(!name)return 0;
    if(!strcmp(name,"TriggerExperiment1"))return 1;
    if(!strcmp(name,"TriggerExperiment2"))return 2;
    return 0;
}
int wl3_plate_switch_index(const char *name) {
    if(!name)return 0;
    if(!strcmp(name,"INT_Switch_1 (Under scene)"))return 1;
    if(!strcmp(name,"INT_Switch_2 (Under scene)"))return 2;
    return 0;
}
/* InstanceID GUIDs of the two switches in level17 (agents/t46-clone-sensor/sfile.py; the same ids the save uses). */
int wl3_plate_id_index(const char *unique_id) {
    if(!unique_id)return 0;
    if(strstr(unique_id,"83b08073-28a1-4150-bc58-8655950cfc5d"))return 1;
    if(strstr(unique_id,"0c129cce-d8f1-42fb-9f81-66942b184b57"))return 2;
    return 0;
}

#ifndef WL3_PLATE_RESYNC_LOGIC_ONLY
#include "ui_api.h"
#include <math.h>

#define PR_TRIGGER_TYPE 0x18u   /* TriggerGeneric.triggerType (dump.cs TypeDefIndex 13093) */
#define PR_MY_COLLIDER 0x50u    /* TriggerGeneric.myCollider */
#define PR_NUM_IN_TRIGGER 0x60u /* TriggerGeneric.numInTrigger */
#define PR_CONNECTED 0x88u      /* TriggerInteractable.connectedInteractables (Interactable[], TypeDefIndex 13100) */
#define PR_ACTIVE 0xD0u         /* InteractableToggle.active (TypeDefIndex 13024) */
#define PR_DO_ON_TRIGGER_RVA 0xDC2100u
#define PR_CAN_TRIGGER_RVA 0xDBFF20u
#define PR_GET_VARIABLE_RVA 0xFCA250u
#define PR_OVERLAP_SPHERE_RVA 0x2B14BC0u   /* Physics.OverlapSphere(Vector3,float,int,QueryTriggerInteraction) */
#define PR_PENETRATION_RVA 0x2B14590u      /* Physics.ComputePenetration(Collider,Vector3,Quaternion,Collider,Vector3,Quaternion,out,out) */
#define PR_SUPPRESS_MS 5000ull

typedef void (*pr_scene_loaded_fn)(void *self,void *eventinfo,const MethodInfo *method);
typedef void (*pr_do_on_trigger_fn)(void *self,void *other,const MethodInfo *method);
static wl3_feature plate_resync;
static pr_scene_loaded_fn scene_loaded_original;
static pr_do_on_trigger_fn do_on_trigger_original;
static const MethodInfo *do_on_trigger_m,*can_trigger_m,*is_server_m,*get_variable_m,*overlap_m,*penetration_m;
static Il2CppClass *trigger_class,*controller_class;
static Il2CppClass *(*object_class)(void *);
static uintptr_t (*array_length)(void *);
static void *volatile armed[2];                       /* main thread only (scene load, physics callbacks) */
static unsigned long long armed_deadline[2];
static volatile LONG corrections,suppressions;

static int counter_value(void) {
    void *gv=wl3_ui_singleton("","GlobalVariables"),*args[1],*r;
    if(!gv || !get_variable_m)return -9999;
    args[0]=wl3_string_new("a2001_DYBMN_ExperimentCounter");r=wl3_ui_invoke(get_variable_m,gv,args);
    return r?*(int *)wl3_ui_unbox(r):-9999;
}
static void object_name(void *component,char *out,size_t size) {
    void *go=component?wl3_ui_call(component,"get_gameObject",0,NULL):NULL;
    out[0]=0;if(go)wl3_ui_utf8(wl3_ui_call(go,"get_name",0,NULL),out,size);
}
static int vec_call(void *o,const char *getter,float *out,int n) {
    void *v=o?wl3_ui_unbox(wl3_ui_call(o,getter,0,NULL)):NULL;
    if(!v)return 0;memcpy(out,v,sizeof(float)*(size_t)n);return 1;
}
/* Bodies the trigger would count right now (vanilla CanTrigger + real shape overlap), or -1 on any failure. */
static int occupants(void *self,char *names,size_t size) {
    void *collider=*(void **)((unsigned char *)self+PR_MY_COLLIDER),*tr,*arr,*args[8],*r;
    float center[3],box[3],world[3],scale[3],pos[3],rot[4],radius,dir[3]={0},dist=0;int layer=-1,query=2,count=0;uintptr_t i,n;
    uint32_t root;
    names[0]=0;
    if(!collider)return -1;
    tr=wl3_ui_call(collider,"get_transform",0,NULL);
    if(!tr || !vec_call(collider,"get_center",center,3) || !vec_call(collider,"get_size",box,3) ||
       !vec_call(tr,"get_lossyScale",scale,3) || !vec_call(tr,"get_position",pos,3) || !vec_call(tr,"get_rotation",rot,4))return -1;
    args[0]=center;r=wl3_ui_call(tr,"TransformPoint",1,args);
    if(!r)return -1;memcpy(world,wl3_ui_unbox(r),sizeof(world));
    radius=0.5f*sqrtf(box[0]*scale[0]*box[0]*scale[0]+box[1]*scale[1]*box[1]*scale[1]+box[2]*scale[2]*box[2]*scale[2])+1.0f;
    args[0]=world;args[1]=&radius;args[2]=&layer;args[3]=&query;
    if(!wl3_ui_invoke_checked(overlap_m,NULL,args,&arr) || !arr)return -1;
    root=wl3_gc_handle(arr,0);
    n=array_length(arr);
    for(i=0;i<n && i<256;++i) {
        void *other=((void **)((unsigned char *)arr+0x20))[i],*otr,*ok;float opos[3],orot[4];char nm[64];
        if(!other || other==collider)continue;
        args[0]=other;
        if(!wl3_ui_invoke_checked(can_trigger_m,self,args,&ok) || !ok)continue;   /* vanilla would not count it either */
        if(!*(unsigned char *)wl3_ui_unbox(ok))continue;
        otr=wl3_ui_call(other,"get_transform",0,NULL);
        if(!otr || !vec_call(otr,"get_position",opos,3) || !vec_call(otr,"get_rotation",orot,4)){if(root)wl3_gc_free(root);return -1;}
        args[0]=collider;args[1]=pos;args[2]=rot;args[3]=other;args[4]=opos;args[5]=orot;args[6]=dir;args[7]=&dist;
        if(!wl3_ui_invoke_checked(penetration_m,NULL,args,&ok) || !ok){if(root)wl3_gc_free(root);return -1;}
        if(!*(unsigned char *)wl3_ui_unbox(ok))continue;
        ++count;
        {   void *parent=wl3_ui_call(otr,"get_parent",0,NULL);object_name(parent?parent:other,nm,sizeof(nm));
            if(strlen(names)+strlen(nm)+2<size){if(names[0])strcat_s(names,size,",");strcat_s(names,size,nm);} }
    }
    if(root)wl3_gc_free(root);
    return count;
}
static void resync(void *self) {
    void *connected,*sw=NULL,*r;int count=0,type,active,decision,server=0,occ,index;
    int trigger_index,switch_index,id_index;char trigger_name[96],switch_name[96],unique[128],who[256];
    if(!self || !object_class || object_class(self)!=trigger_class)return;   /* not a TriggerInteractable */
    type=*(int *)((unsigned char *)self+PR_TRIGGER_TYPE);
    connected=*(void **)((unsigned char *)self+PR_CONNECTED);
    if(type!=5 || !connected)return;
    count=(int)array_length(connected);
    if(count!=1)return;
    sw=*(void **)((unsigned char *)connected+0x20);
    if(!sw || object_class(sw)!=controller_class)return;
    object_name(self,trigger_name,sizeof(trigger_name));
    trigger_index=wl3_plate_trigger_index(trigger_name);
    if(!trigger_index)return;                                                 /* cheap exit for every other plate */
    object_name(sw,switch_name,sizeof(switch_name));
    switch_index=wl3_plate_switch_index(switch_name);
    unique[0]=0;wl3_ui_utf8(wl3_ui_call(sw,"get_UniqueId",0,NULL),unique,sizeof(unique));
    id_index=wl3_plate_id_index(unique);
    r=is_server_m?wl3_ui_invoke(is_server_m,NULL,NULL):NULL;
    if(r)server=*(unsigned char *)wl3_ui_unbox(r)!=0;
    active=*((unsigned char *)sw+PR_ACTIVE)!=0;
    occ=occupants(self,who,sizeof(who));
    decision=wl3_plate_resync_decide(server,type,count,trigger_index,switch_index,id_index,occ,active);
    index=trigger_index-1;
    switch(decision) {
    case WL3_PLATE_NOT_OURS:
        wl3_log("plate_resync %s not touched (server=%d switch=\"%s\" id=%s)",trigger_name,server,switch_name,unique);
        return;
    case WL3_PLATE_ANOMALY:
        wl3_log("plate_resync %s left vanilla: occupancy could not be measured (switch %s)",trigger_name,active?"ON":"off");
        return;
    case WL3_PLATE_KEEP:
        wl3_log("plate_resync %s: saved switch off, %d on the plate [%s]; vanilla's load-time count decides (counter=%d)",
                trigger_name,occ,who,counter_value());
        return;
    case WL3_PLATE_SUPPRESS:
        armed[index]=self;armed_deadline[index]=GetTickCount64()+PR_SUPPRESS_MS;
        wl3_log("plate_resync %s: saved switch ON and %d on the plate [%s]; the load-time re-toggle will be skipped (counter=%d)",
                trigger_name,occ,who,counter_value());
        return;
    default: {   /* WL3_PLATE_RESET: the plate's own vanilla server toggle */
        void *args[1]={NULL};int before=counter_value();
        if(!wl3_ui_invoke_checked(do_on_trigger_m,self,args,NULL)) {
            wl3_log("plate_resync %s: TriggerInteractable.DoOnTrigger failed; switch left ON (vanilla)",trigger_name);
            return;
        }
        InterlockedIncrement(&corrections);
        wl3_log("plate_resync corrected %s: saved switch \"%s\" was ON with nobody on the plate; switched off (counter before=%d) corrections=%ld",
                trigger_name,switch_name,before,corrections);
        return; }
    }
}
static void scene_loaded_detour(void *self,void *eventinfo,const MethodInfo *method) {
    scene_loaded_original(self,eventinfo,method);   /* enables the trigger collider */
    if(wl3_feature_active(&plate_resync))resync(self);
}
static void do_on_trigger_detour(void *self,void *other,const MethodInfo *method) {
    int i;
    for(i=0;i<2;++i) {
        if(!armed[i] || armed[i]!=self)continue;
        armed[i]=NULL;
        if(wl3_plate_consume(1,1,GetTickCount64(),armed_deadline[i],*(int *)((unsigned char *)self+PR_NUM_IN_TRIGGER))) {
            InterlockedIncrement(&suppressions);
            wl3_log("plate_resync skipped TriggerExperiment%d's load-time re-toggle: the saved ON switch already matches its occupants "
                    "(numInTrigger=%d) suppressions=%ld",i+1,*(int *)((unsigned char *)self+PR_NUM_IN_TRIGGER),suppressions);
            return;
        }
        wl3_log("plate_resync TriggerExperiment%d suppression expired or not an enter; vanilla toggle runs",i+1);
    }
    do_on_trigger_original(self,other,method);
}

static int post(void) {
    Il2CppClass *physics=wl3_class("UnityEngine","Physics"),*generic=wl3_class("","TriggerGeneric");
    object_class=(Il2CppClass *(*)(void *))wl3_il2cpp_export("il2cpp_object_get_class");
    array_length=(uintptr_t (*)(void *))wl3_il2cpp_export("il2cpp_array_length");
    trigger_class=wl3_class("","TriggerInteractable");
    controller_class=wl3_class("","InteractableController");
    do_on_trigger_m=trigger_class?wl3_ui_method_rva(trigger_class,"DoOnTrigger",PR_DO_ON_TRIGGER_RVA):NULL;
    can_trigger_m=generic?wl3_ui_method_rva(generic,"CanTrigger",PR_CAN_TRIGGER_RVA):NULL;
    overlap_m=physics?wl3_ui_method_rva(physics,"OverlapSphere",PR_OVERLAP_SPHERE_RVA):NULL;
    penetration_m=physics?wl3_ui_method_rva(physics,"ComputePenetration",PR_PENETRATION_RVA):NULL;
    get_variable_m=wl3_ui_method_rva(wl3_class("","GlobalVariables"),"GetVariable",PR_GET_VARIABLE_RVA);
    is_server_m=wl3_method(wl3_class("","NetworkUtils"),"get_IsServer",0);
    if(!object_class || !array_length || !trigger_class || !controller_class || !do_on_trigger_m || !can_trigger_m ||
       !overlap_m || !penetration_m || !is_server_m) {
        wl3_log("plate_resync: a required method (DoOnTrigger/CanTrigger/OverlapSphere/ComputePenetration/IsServer) is not resolved; vanilla plates kept");
        return 0;
    }
    wl3_log("plate_resync ready: Finster's experiment plates (ar_a2401_Flophouse) keep their switches matched to their occupants across loads");
    return 1;
}

/* TriggerGeneric$$OnSceneLoaded RVA 0xDC0C50 (mod/tools/hookgen.py --min 5; unique address, no direct callers,
 * invoked through the EventInfo_SceneLoadedAndReady delegate made in TriggerGeneric.Start):
 * mov [rsp+8],rbx (5 stolen, no relative operands) / push rdi / sub rsp,20h / cmp byte [rip+2E2223Dh],0.
 * TriggerInteractable$$DoOnTrigger RVA 0xDC2100 (hookgen --min 5; unique address, no direct callers, vtable slot 4):
 * push rbx / sub rsp,20h (6 stolen, no relative operands) / movzx edx,byte [rcx+80h] / lea r8,... */
static const unsigned char scene_loaded_bytes[]={0x48,0x89,0x5c,0x24,0x08,0x57,0x48,0x83,0xec,0x20,0x80,0x3d,0x3d,0x22,0xe2,0x02};
static const unsigned char do_on_trigger_bytes[]={0x40,0x53,0x48,0x83,0xec,0x20,0x0f,0xb6,0x91,0x80,0x00,0x00,0x00,0x4c,0x8d,0x44};
static const wl3_hook plate_resync_hooks[]={
    {{"TriggerGeneric$$OnSceneLoaded",0xDC0C50,scene_loaded_bytes,NULL,sizeof(scene_loaded_bytes),NULL,0},
     5,(void *)scene_loaded_detour,&scene_loaded_original},
    {{"TriggerInteractable$$DoOnTrigger",0xDC2100,do_on_trigger_bytes,NULL,sizeof(do_on_trigger_bytes),NULL,0},
     6,(void *)do_on_trigger_detour,&do_on_trigger_original},
};
static const wl3_offset_check plate_resync_offsets[]={
    {"","TriggerGeneric","triggerType",PR_TRIGGER_TYPE},
    {"","TriggerGeneric","myCollider",PR_MY_COLLIDER},
    {"","TriggerGeneric","numInTrigger",PR_NUM_IN_TRIGGER},
    {"","TriggerInteractable","connectedInteractables",PR_CONNECTED},
    {"","InteractableToggle","active",PR_ACTIVE},
};
static const char *const deps[]={"ui_api"};
/* flags 0: single player, MaxPlayers=2 and 3 (vanilla defect; not in the protocol fingerprint, no wire change). */
static wl3_feature plate_resync={"plate_resync",0,NULL,0,plate_resync_hooks,WL3_COUNT(plate_resync_hooks),
    plate_resync_offsets,WL3_COUNT(plate_resync_offsets),post,deps,WL3_COUNT(deps),0,0};
WL3_REGISTER(plate_resync);
#endif
