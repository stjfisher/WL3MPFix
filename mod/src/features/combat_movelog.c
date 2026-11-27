/* combat_movelog (t44-combat Part B): release log lines that identify the "character moved back and forth in
 * combat, used all its AP" report in a field log. Log only: no game state is changed. Flags 0 (2P and 3P).
 *
 * Combat moves (re/out/t06-localharness_fix1_move.c InputManager.Move, re/out/t44_path1.c): the clicking peer sends
 * LocalPlayerPartyInput.CmdPath(origin = GetCurrentSquare(true), destination = click point); the host calls
 * NetworkAI.CallRpcCommandPath, and every peer then recomputes and walks the path itself
 * (AIBehaviour_Base.CommandPath). AP are charged locally when the path completes (AIAction_Path.IsComplete) and
 * ALSO when a running path is cut short: AIBehaviour_Base.CommandPath/CommandMove first Clear() the AI queue, and
 * AIAction_Path.Shutdown with completed == false warps the character to the path's end and charges its full cost
 * (re/out/t40_movefx11.c). A second move order that arrives while the first one runs (a re-click during network
 * latency, or a networked move such as the vanilla idle drift correction) therefore shows as: run, snap to the
 * first path's end, walk the second path from the origin captured at click time, both costs charged.
 *
 * Lines (bounded, info level):
 *   host:  "combat_move order net=N owner=F from=(origin) to=(destination) ap=A moving=M sincePrev=S"  for every
 *          player character's combat move order (NetworkAI.CallRpcCommandPath, RVA 0x93ADA0; callers CallCmdPath,
 *          CmdPath, InvokeCmdCmdPath, all on the server). moving=1 means the previous path is still running on
 *          the host and will be cut short.
 *   every peer: "combat_move cut short net=N owner=F local=L at=(position) pathEnd=(end) cost=C ap=A"  when a
 *          player character's combat path is interrupted (AIAction_Path.Shutdown with completed == false, RVA
 *          0xEB8AA0; AIAction_PathCar.Shutdown jumps into it). The vanilla body then warps to pathEnd and charges C.
 * A byte or offset mismatch leaves the feature off (vanilla). */
#include "../core/framework.h"
#include "../core/il2cpp.h"
#include "../game/players.h"
#include <stdbool.h>
#include <string.h>
#include <math.h>

#define F(t,p,o) (*(t *)((unsigned char *)(p)+(o)))
#define NETAI_MOB 0x30u          /* NetworkAI.mob */
#define AIACTION_MOB 0x10u       /* AIAction.mob */
#define PATH_COMBATPATH 0x40u    /* AIAction_Path.combatPath */
#define PATH_MOVEMENT 0x58u      /* AIAction_Path.<movementPath>k__BackingField (List<Vector3>) */
#define PATH_COMPLETED 0x70u     /* AIAction_Path.completed */
#define COMBATPATH_COST 0x18u    /* CombatPath.actionPointCost */
#define MOB_IN_COMBAT 0x84u      /* Mob.inCombat */
#define MOB_AP 0x110u            /* Mob.actionPoints */
#define MOB_ACTION_STATE 0x120u  /* Mob.combatActionState (3 = executing an action/move) */
#define MOB_FACTION 0x164u       /* Mob.faction */
#define MAX_LINES 3000u

typedef struct { float x,y,z; } mv3;
static wl3_feature combat_movelog;
static void (*order_original)(void *,const mv3 *,const mv3 *,bool,const MethodInfo *);
static void (*shutdown_original)(void *,const MethodInfo *);
static const MethodInfo *m_transform,*m_position,*m_netid;
static unsigned lines;
static struct { uint32_t net; ULONGLONG at; } last_order[32];

static uint32_t netid(void *o) {
    return o && m_netid?((uint32_t (*)(void *,const MethodInfo *))wl3_method_pointer(m_netid))(o,m_netid):0u;
}
static int position(void *mob,mv3 *out) {
    void *tr;
    if(!mob || !m_transform || !m_position)return 0;
    tr=((void *(*)(void *,const MethodInfo *))wl3_method_pointer(m_transform))(mob,m_transform);
    if(!tr)return 0;
    /* Transform.get_position returns Vector3 through a hidden result pointer (x64 il2cpp ABI). */
    ((void (*)(mv3 *,void *,const MethodInfo *))wl3_method_pointer(m_position))(out,tr,m_position);
    return isfinite(out->x) && isfinite(out->y) && isfinite(out->z);
}
static bool player_pc_in_combat(void *mob) {
    return mob && wl3_is_player_faction(F(int,mob,MOB_FACTION)) && F(bool,mob,MOB_IN_COMBAT);
}
static double since_prev(uint32_t net) {
    ULONGLONG now=GetTickCount64();size_t i,free_slot=WL3_COUNT(last_order),oldest=0;double result=-1.0;
    for(i=0;i<WL3_COUNT(last_order);++i) {
        if(last_order[i].net==net){result=(double)(now-last_order[i].at)/1000.0;last_order[i].at=now;return result;}
        if(!last_order[i].net && free_slot==WL3_COUNT(last_order))free_slot=i;
        if(last_order[i].at<last_order[oldest].at)oldest=i;
    }
    i=free_slot<WL3_COUNT(last_order)?free_slot:oldest;
    last_order[i].net=net;last_order[i].at=now;
    return result;
}
static void order_detour(void *self,const mv3 *origin,const mv3 *destination,bool lucky,const MethodInfo *m) {
    void *mob=self?F(void *,self,NETAI_MOB):NULL;
    if(wl3_feature_active(&combat_movelog) && lines<MAX_LINES && origin && destination && player_pc_in_combat(mob)) {
        uint32_t net=netid(mob);++lines;
        wl3_log("combat_move order net=%u owner=%d from=(%.2f,%.2f,%.2f) to=(%.2f,%.2f,%.2f) ap=%d moving=%d sincePrev=%.2fs",
            net,F(int,mob,MOB_FACTION),(double)origin->x,(double)origin->y,(double)origin->z,
            (double)destination->x,(double)destination->y,(double)destination->z,F(int,mob,MOB_AP),
            F(int,mob,MOB_ACTION_STATE)==3,since_prev(net));
    }
    order_original(self,origin,destination,lucky,m);
}
static void shutdown_detour(void *self,const MethodInfo *m) {
    void *mob=self?F(void *,self,AIACTION_MOB):NULL;
    if(wl3_feature_active(&combat_movelog) && lines<MAX_LINES && !F(bool,self,PATH_COMPLETED) && player_pc_in_combat(mob)) {
        void *path=F(void *,self,PATH_COMBATPATH),*list=F(void *,self,PATH_MOVEMENT),*items;mv3 at={0,0,0},end={0,0,0};int n=0;
        if(list && (items=F(void *,list,0x10))!=NULL && (n=F(int,list,0x18))>0 && (size_t)n<=F(size_t,items,0x18))
            end=*(mv3 *)((unsigned char *)items+0x20+(size_t)(n-1)*sizeof(mv3));
        position(mob,&at);++lines;
        wl3_log("combat_move cut short net=%u owner=%d local=%d at=(%.2f,%.2f,%.2f) pathEnd=(%.2f,%.2f,%.2f) cost=%d ap=%d (vanilla: warps to the end and charges the cost)",
            netid(mob),F(int,mob,MOB_FACTION),wl3_local_faction(),(double)at.x,(double)at.y,(double)at.z,
            (double)end.x,(double)end.y,(double)end.z,path?F(int,path,COMBATPATH_COST):-1,F(int,mob,MOB_AP));
    }
    shutdown_original(self,m);
}
/* hookgen.py 0x93ADA0 --min 5 --expect 32 (16 bytes matched twice): mov [rsp+10h],rbp; mov [rsp+18h],rsi;
 * mov [rsp+20h],rdi; push r14; sub rsp,40h; cmp byte [rip+324CD53h],0; movzx r14d,r9b */
static const unsigned char order_expected[]={0x48,0x89,0x6c,0x24,0x10,0x48,0x89,0x74,0x24,0x18,0x48,0x89,0x7c,0x24,0x20,0x41,
                                             0x56,0x48,0x83,0xec,0x40,0x80,0x3d,0x53,0xcd,0x24,0x03,0x00,0x45,0x0f,0xb6,0xf1};
/* hookgen.py 0xEB8AA0 --min 5: push rbx; sub rsp,30h; cmp byte [rip+2D2A835h],0; mov rbx,rcx */
static const unsigned char shutdown_expected[]={0x40,0x53,0x48,0x83,0xec,0x30,0x80,0x3d,0x35,0xa8,0xd2,0x02,0x00,0x48,0x8b,0xd9};
static const wl3_hook hooks[]={
    {{"combat_movelog.order",0x93ADA0,order_expected,NULL,sizeof(order_expected),NULL,0},5,(void *)order_detour,&order_original},
    {{"combat_movelog.cut",0xEB8AA0,shutdown_expected,NULL,sizeof(shutdown_expected),NULL,0},6,(void *)shutdown_detour,&shutdown_original}
};
static const wl3_offset_check offsets[]={
    {"","NetworkAI","mob",NETAI_MOB},{"","AIAction","mob",AIACTION_MOB},{"","AIAction_Path","combatPath",PATH_COMBATPATH},
    {"","AIAction_Path","<movementPath>k__BackingField",PATH_MOVEMENT},{"","AIAction_Path","completed",PATH_COMPLETED},
    {"","CombatPath","actionPointCost",COMBATPATH_COST},{"","Mob","inCombat",MOB_IN_COMBAT},{"","Mob","actionPoints",MOB_AP},
    {"","Mob","combatActionState",MOB_ACTION_STATE},{"","Mob","faction",MOB_FACTION}
};
static int post(void) {
    Il2CppClass *path=wl3_class("","AIAction_Path"),*list;
    const void *(*type)(FieldInfo *)=(const void *(*)(FieldInfo *))wl3_il2cpp_export("il2cpp_field_get_type");
    FieldInfo *(*field)(Il2CppClass *,const char *)=(FieldInfo *(*)(Il2CppClass *,const char *))wl3_il2cpp_export("il2cpp_class_get_field_from_name");
    Il2CppClass *(*from)(const void *)=(Il2CppClass *(*)(const void *))wl3_il2cpp_export("il2cpp_class_from_type");
    if(!path || !type || !field || !from)return 0;
    list=from(type(field(path,"<movementPath>k__BackingField")));
    if(!list || wl3_field_offset(list,"_items")!=0x10 || wl3_field_offset(list,"_size")!=0x18)return 0;
    m_transform=wl3_method(wl3_class("UnityEngine","Component"),"get_transform",0);
    m_position=wl3_method(wl3_class("UnityEngine","Transform"),"get_position",0);
    m_netid=wl3_method(wl3_class("UnityEngine.Networking","NetworkBehaviour"),"get_netId",0);
    if(!m_transform || !m_position || !m_netid)return 0;
    wl3_log("combat_move log ready: player characters' combat move orders (host) and cut-short combat paths (every peer)");
    return 1;
}
static wl3_feature combat_movelog={"combat_movelog",0,NULL,0,hooks,WL3_COUNT(hooks),offsets,WL3_COUNT(offsets),post,NULL,0,0,0};
WL3_REGISTER(combat_movelog);
