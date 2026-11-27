/* t49-door-vision + t57-door-vision2: local fog heights must follow door/obstacle vision blockers.
 *
 * FOWSystem.ResamplePosition (RVA 0x17D2530) re-raycasts the local fog height cache around a point
 * (re/out/t49-door-vision_visibility.c:1-180). Its ONLY caller in the game is
 * InteractableDoor.OnClientSyncObstacleStates (0xC5CD90; re/xrefs.py), which every normal door
 * toggle/unlock/destroy reaches on every peer from the host's global interaction event.
 * FOWSystem.Start (0x17D3F60) builds the cache from the scene's baked heightMap or raycasts.
 * Combat Mob.IsTargetVisible (0x828E60) uses live physics, NPC meshes use the local fog: when
 * blockers change without a resample, enemies can shoot through an opening that still hides them.
 *
 * Two vanilla omissions, both fixed here by repeating only that vanilla resample (radius 6):
 *  1. (t49) InteractableDoor.OnSceneStart (0xC5CFF0) restores a saved/authored OPEN door's blockers
 *     via RefreshBlockers without a resample (re/out/t49-door-vision_doors.c:1-72).
 *  2. (t57) TargetableDoor.RefreshBlockers (0x997570) sets the destructible obstacle's visionBlockers
 *     active = hp>0. Die_Client (0x997240, run on every peer by RpcDie), LoadData (0x9973E0) and
 *     OnStartClient (0x997410) all tail-jump to it (disassembly; re/out/t57_targetabledoor.c) and
 *     none resamples. A destroyed obstacle (ice wall, barricade in a doorway) therefore keeps its
 *     fog until the scene is left. After the original, a destroyed obstacle (hp<=0) resamples.
 * Original first; no state toggle, event, RPC, faction/ownership, navmesh, save or global reveal
 * change. Flags 0: the same vanilla defect exists at any player count. Signature/offset/method
 * mismatch rolls back the whole feature; an unavailable/disposed FOW leaves vanilla state intact.
 * Main thread only (both originals are Unity main-thread callbacks). */
#include "ui_api.h"
#include "door_vision_api.h"
#include "../core/framework.h"
#include <string.h>
#include <math.h>

static wl3_feature door_vision;
typedef void (*door_scene_fn)(void *,const MethodInfo *);
typedef void (*obstacle_fn)(void *,const MethodInfo *);
static door_scene_fn scene_original;
static obstacle_fn obstacle_original;
static const MethodInfo *resample_method;
static Il2CppClass *fow_class;
static volatile LONG test_bypass; /* local-test A/B only (t57_debugcmd); never set in a normal session */
static unsigned unready_logs;
static wl3_door_vision_blockers_fn blockers_observer;
static wl3_door_vision_scene_fn scene_observer;

int wl3_door_vision_test_bypass(int on) {
    if(on>=0)InterlockedExchange(&test_bypass,on?1:0);
    return (int)test_bypass;
}
/* Repeat vanilla ResamplePosition(object.position,6) on this peer. 1 = resampled. */
static int resample_local(void *object,const char *what,float position[3]) {
    void *system=NULL,*tr,*value,*args[2];float radius=6.0f;unsigned char ready=0,disposed=1;
    if(!wl3_static_get(fow_class,"instance",&system) || !system || !wl3_ui_alive(system))return 0;
    if(!wl3_ui_read(system,"CanUpdate",&ready) || !ready ||
       !wl3_ui_read(system,"_hasDisposedAll",&disposed) || disposed) {
        if(unready_logs<32){++unready_logs;wl3_log("door_vision: local fog not initialized at %s refresh; vanilla state kept",what);}
        return 0;
    }
    tr=wl3_ui_call(object,"get_transform",0,NULL);
    value=tr?wl3_ui_unbox(wl3_ui_call(tr,"get_position",0,NULL)):NULL;
    if(!value)return 0;
    memcpy(position,value,3*sizeof(float));
    if(!isfinite(position[0]) || !isfinite(position[1]) || !isfinite(position[2]))return 0;
    args[0]=position;args[1]=&radius;
    if(!wl3_ui_invoke_checked(resample_method,system,args,NULL)) {
        wl3_log("door_vision: local fog resample failed at %s; state unchanged",what);return 0;
    }
    return 1;
}
static void scene_detour(void *door,const MethodInfo *method) {
    unsigned char open=0;char id[160];float p[3];
    scene_original(door,method);
    if(scene_observer && door && wl3_feature_active(&door_vision))scene_observer(door);
    if(!wl3_feature_active(&door_vision) || !door || !wl3_ui_read(door,"active",&open) || !open)return;
    if(!resample_local(door,"door scene start",p))return;
    id[0]=0;wl3_ui_utf8(wl3_ui_call(door,"get_UniqueId",0,NULL),id,sizeof(id));
    wl3_log("door_vision resampled saved-open door %s at (%.2f,%.2f,%.2f) radius=6 local=%d",
        id,(double)p[0],(double)p[1],(double)p[2],wl3_local_faction());
}
static void obstacle_detour(void *obstacle,const MethodInfo *method) {
    int hp=1;char name[128];float p[3];
    obstacle_original(obstacle,method);
    if(blockers_observer && wl3_feature_active(&door_vision))blockers_observer(obstacle);
    if(!wl3_feature_active(&door_vision) || test_bypass || !obstacle || !wl3_ui_read(obstacle,"hp",&hp) || hp>0)return;
    if(!resample_local(obstacle,"destroyed obstacle",p))return;
    name[0]=0;wl3_ui_utf8(wl3_ui_call(obstacle,"get_name",0,NULL),name,sizeof(name));
    wl3_log("door_vision resampled destroyed obstacle %s at (%.2f,%.2f,%.2f) hp=%d radius=6 local=%d",
        name,(double)p[0],(double)p[1],(double)p[2],hp,wl3_local_faction());
}
void wl3_door_vision_set_blockers_observer(wl3_door_vision_blockers_fn observer) {blockers_observer=observer;}
void wl3_door_vision_set_scene_observer(wl3_door_vision_scene_fn observer) {scene_observer=observer;}
static int post(void) {
    fow_class=wl3_class("","FOWSystem");
    resample_method=wl3_ui_method_rva(fow_class,"ResamplePosition",0x17D2530);
    if(!fow_class || !resample_method) {
        wl3_log("door_vision: vanilla fog resample method unavailable; feature disabled");return 0;
    }
    wl3_log("door_vision ready: saved-open doors and destroyed obstacles refresh local fog heights");return 1;
}
/* hookgen --min 5 --expect 24: push rdi / push r15 / sub rsp,28 (8 stolen,
 * no relative instructions). Unique native address; invoked by virtual OnSceneStart. */
static const unsigned char scene_bytes[]={0x40,0x57,0x41,0x57,0x48,0x83,0xec,0x28,
    0x80,0x3d,0x12,0x4f,0xf8,0x02,0x00,0x48,0x8b,0xf9,0x75,0x12,0x8b,0x0d,0x4e,0x99};
/* hookgen 'TargetableDoor$$RefreshBlockers' --min 5 --expect 24: mov [rsp+18h],rbx (5 stolen, no
 * relative instruction); one alias at the address; reached only by tail jmp from Die_Client,
 * LoadData and OnStartClient (re/xrefs.py). The rest of the window is verification context. */
static const unsigned char obstacle_bytes[]={0x48,0x89,0x5c,0x24,0x18,0x48,0x89,0x74,0x24,0x20,0x57,0x48,
    0x83,0xec,0x20,0x80,0x3d,0xe8,0x09,0x1f,0x03,0x00,0x48,0x8b};
static const wl3_hook hooks[]={
    {{"InteractableDoor$$OnSceneStart",0xC5CFF0,scene_bytes,NULL,sizeof(scene_bytes),NULL,0},
     8,(void *)scene_detour,&scene_original},
    {{"TargetableDoor$$RefreshBlockers",0x997570,obstacle_bytes,NULL,sizeof(obstacle_bytes),NULL,0},
     5,(void *)obstacle_detour,&obstacle_original},
};
static const wl3_offset_check offsets[]={
    {"","InteractableToggle","active",0xD0},
    {"","Targetable","hp",0x38},
    {"","FOWSystem","CanUpdate",0x270},
    {"","FOWSystem","_hasDisposedAll",0x27A},
};
static const char *const deps[]={"ui_api"};
static wl3_feature door_vision={"door_vision",0,NULL,0,hooks,WL3_COUNT(hooks),offsets,WL3_COUNT(offsets),post,deps,WL3_COUNT(deps),0,0};
WL3_REGISTER(door_vision);
