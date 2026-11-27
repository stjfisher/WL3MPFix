/* combat_prepare: the end-of-turn Prepare that an action still running at its character's turn end leaves pending, and
 * the AP an action from before a turn start charges in that turn. The base game's behaviour and the fix are in
 * docs/COMBAT.md, "The end-of-turn Prepare".
 *
 * Sites: AIAction_Attack.IsComplete's call of Pc.RemoveActionPointsNoEndTurnCheck (VA 0x180EB158F), which unlike
 * Pc.RemoveActionPoints doesn't read Pc.needsPrepareAbilityCheck, and Pc.PlayLuckyAction (VA 0x1807F8BB0), which every
 * lucky completion calls instead of a charge: after them a pending Prepare runs as Pc.RemoveActionPoints runs it.
 * Mob.StartCombatTurn_Server's call of EventInfo_MobActionPointsChanged.Create (VA 0x180831BF6), after the turn's AP
 * are set: on the host, a pending Prepare is cleared and the listed actions' charges settled. Mob.RpcStartCombatTurn's
 * first call of AIBehaviour.GetActiveAction (VA 0x18082F490), after a guest's AP are set from the host's: the same
 * settling on a guest's copies, and on the host for an end-of-turn ability that landed after the turn start.
 * Pc.SetState_Unconscious's entry (VA 0x1807FCA50): a pending Prepare is cleared. */
#include "../core/framework.h"
#include "../core/il2cpp.h"
#include "combat_prepare_api.h"
#include "combat_prepare_logic.h"
#include "ui_api.h"
#include <intrin.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#pragma intrinsic(_ReturnAddress)

#define F(t,p,o) (*(t *)((unsigned char *)(p)+(o)))
#define REMOVE_NO_CHECK_RVA 0x7F9B30u
#define AP_EVENT_CREATE_RVA 0xD5CD80u
#define GET_ACTIVE_ACTION_RVA 0xEC5D10u
#define GET_ACTIVE_AI_RVA 0x81F350u
#define TRY_PREPARE_RVA 0x7FED60u
#define IS_SERVER_RVA 0x947750u
#define MOB_ZONE 0x88u
#define MOB_AP 0x110u
#define MOB_PREPARED 0x114u
#define MOB_FACTION 0x164u
#define PC_PREPARE_PENDING 0x3C0u
#define PC_FREE_ATTACK 0x454u
#define ZONE_CURRENT 0xB4u
#define ZONE_ROUND 0xD4u
#define AI_MOB 0x30u
#define AI_ACTIONS 0x38u
#define LIST_ITEMS 0x10u
#define LIST_SIZE 0x18u
#define ARRAY_LENGTH 0x18u
#define ARRAY_FIRST 0x20u
#define ACTION_LUCKY 0x38u
#define ATTACK_ABILITY 0x68u
#define ATTACK_AP 0x78u
#define ATTACK_STARTED 0xC0u
#define ABILITY_TEMPLATE 0x10u
#define TEMPLATE_ENDS_TURN 0x68u
#define PATH_COMBAT_PATH 0x40u
#define COMBAT_PATH_COST 0x18u

typedef void (*remove_fn)(void *,int,const MethodInfo *);
typedef void *(*create_fn)(void *,const MethodInfo *);
typedef void *(*active_action_fn)(void *,const MethodInfo *);
typedef void *(*active_ai_fn)(void *,const MethodInfo *);
typedef void (*prepare_fn)(void *,const MethodInfo *);
typedef bool (*server_fn)(const MethodInfo *);
typedef void (*unconscious_fn)(void *,bool,const MethodInfo *);
typedef void (*lucky_fn)(void *,const MethodInfo *);

static wl3_feature combat_prepare;
static unconscious_fn unconscious_original;
static lucky_fn lucky_original;
static prepare_fn try_prepare;
static server_fn is_server;
static const MethodInfo *try_prepare_m,*server_m,*netid_m,*active_m,*active_ai_m;
static Il2CppClass *pc_class,*attack_class,*path_class,*reload_class,*crouch_class,*interact_class;
static Il2CppClass *(*class_of)(Il2CppObject *);
static bool (*assignable)(Il2CppClass *,Il2CppClass *);
static const MethodInfo *(*virtual_of)(void *,const MethodInfo *);
static unsigned lines_written;
/* On every peer: an end-of-turn ability listed unstarted at its character's turn start, or first listed at the host's
 * own turn-start RPC, whose completion charges 0. A record ends at the character's next attack charge or whitelisted
 * lucky completion, its next turn start or as it goes down, and applies only in its fight. */
static wl3_prepare_book at_charge;
static wl3_prepare_charge_observer charge_observer;

static bool is_a(Il2CppClass *klass,void *object) {return assignable(klass,class_of((Il2CppObject *)object));}
static int round_of(void *zone) {return zone?F(int,zone,ZONE_ROUND):-1;}
static void *active_ai(void *mob) {
    const MethodInfo *method=virtual_of(mob,active_ai_m);
    return method?((active_ai_fn)wl3_method_pointer(method))(mob,method):NULL;
}
static uint32_t netid(void *mob) {
    void *boxed=NULL,*value;
    if(!wl3_ui_invoke_checked(netid_m,mob,NULL,&boxed) || !boxed)return 0u;
    value=wl3_ui_unbox(boxed);
    return value?*(uint32_t *)value:0u;
}
static void write_line(void *pc,const char *what) {
    wl3_log_cap_verdict verdict=wl3_log_cap_admit(lines_written,WL3_PREPARE_LOG_LIMIT);
    void *zone;
    if(verdict==WL3_LOG_CAP_DROP)return;
    ++lines_written;zone=F(void *,pc,MOB_ZONE);
    wl3_log("combat_prepare: net=%u faction=%d %s (ap=%d prepared=%d round=%d turn=%d)",netid(pc),F(int,pc,MOB_FACTION),
            what,F(int,pc,MOB_AP),F(int,pc,MOB_PREPARED),round_of(zone),zone?F(int,zone,ZONE_CURRENT):-1);
    if(verdict==WL3_LOG_CAP_WRITE_LAST)
        wl3_log("combat_prepare: %u lines written, the limit; later ones are dropped",WL3_PREPARE_LOG_LIMIT);
}

static void settle_pending(void *pc,const char *finished) {
    char what[160];
    switch(wl3_prepare_at_attack_charge(is_server(server_m),F(bool,pc,PC_PREPARE_PENDING),F(int,pc,MOB_AP))) {
    case WL3_PREPARE_KEEP:
        return;
    case WL3_PREPARE_FIRE:
        snprintf(what,sizeof(what),"finished %s after its turn ended: its end-of-turn Prepare fires now",finished);
        write_line(pc,what);
        try_prepare(pc,try_prepare_m);
        return;
    case WL3_PREPARE_NOTHING_LEFT:
        snprintf(what,sizeof(what),"finished %s after its turn ended with no AP left: its end-of-turn Prepare is dropped",
                 finished);
        write_line(pc,what);
        /* Pc.TryActivatePrepareAbility clears the flag before it tests the AP, so with none it only clears it. */
        try_prepare(pc,try_prepare_m);
        return;
    }
}
/* Inside AIAction_Attack.IsComplete the completing attack is still the active action: AIBehaviour.AiUpdate removes it
 * once IsComplete has returned. */
static bool take_recorded_completion(void *pc) {
    void *ai,*action;
    bool taken;
    if(!wl3_prepare_book_has(&at_charge,(uintptr_t)pc))return false;
    ai=active_ai(pc);
    action=ai?((active_action_fn)wl3_rva(GET_ACTIVE_ACTION_RVA))(ai,active_m):NULL;
    taken=action && wl3_prepare_book_take(&at_charge,(wl3_prepare_entry){(uintptr_t)pc,(uintptr_t)action,
                                                                          (uintptr_t)F(void *,pc,MOB_ZONE)});
    wl3_prepare_book_drop(&at_charge,(uintptr_t)pc);
    return taken;
}
bool wl3_combat_prepare_set_charge_observer(wl3_prepare_charge_observer observer) {
    if(observer && charge_observer && charge_observer!=observer)return false;
    charge_observer=observer;
    return true;
}
static void attack_charge(void *pc,int ap,const MethodInfo *m) {
    bool active=wl3_feature_active(&combat_prepare),cancel=false;
    char what[160];
    wl3_prepare_charge charge={0};
    if(!active) {
        ((remove_fn)wl3_rva(REMOVE_NO_CHECK_RVA))(pc,ap,m);
        return;
    }
    cancel=take_recorded_completion(pc);
    if(charge_observer) {
        charge.cost=ap;charge.charged=cancel?0:ap;charge.ap_before=F(int,pc,MOB_AP);
        charge.free_before=F(bool,pc,PC_FREE_ATTACK);charge.cancelled=cancel;
    }
    ((remove_fn)wl3_rva(REMOVE_NO_CHECK_RVA))(pc,cancel?0:ap,m);
    if(charge_observer) {
        charge.ap_after=F(int,pc,MOB_AP);
        charge_observer(pc,&charge);
    }
    if(cancel) {
        snprintf(what,sizeof(what),"finished an end-of-turn ability from before its turn start: its %d AP charge is cancelled",
                 ap);
        write_line(pc,what);
    }
    settle_pending(pc,"an attack");
}
static void lucky_detour(void *pc,const MethodInfo *m) {
    void *back=_ReturnAddress();
    lucky_original(pc,m);
    if(wl3_feature_active(&combat_prepare) && wl3_prepare_lucky_completion(wl3_rva_of(back))) {
        wl3_prepare_book_drop(&at_charge,(uintptr_t)pc);
        settle_pending(pc,"a lucky action");
    }
}

static bool clear_pending(void *pc) {
    if(!wl3_prepare_net_clears(is_server(server_m),F(bool,pc,PC_PREPARE_PENDING)))return false;
    F(bool,pc,PC_PREPARE_PENDING)=false;
    return true;
}
static wl3_late_action late_action_of(void *action,const char **noun) {
    wl3_late_action a={WL3_LATE_NO_CHARGE,F(bool,action,ACTION_LUCKY),0,false,false};
    *noun="an action";
    if(is_a(attack_class,action)) {
        void *ability=F(void *,action,ATTACK_ABILITY),*template=ability?F(void *,ability,ABILITY_TEMPLATE):NULL;
        a.kind=WL3_LATE_ATTACK;a.charge=F(int,action,ATTACK_AP);a.started=F(bool,action,ATTACK_STARTED);
        a.ends_turn=template && F(bool,template,TEMPLATE_ENDS_TURN);
        *noun=a.ends_turn?"an end-of-turn ability":"an attack";
    } else if(is_a(path_class,action)) {
        void *path=F(void *,action,PATH_COMBAT_PATH);
        a.kind=WL3_LATE_PATH;a.charge=path?F(int,path,COMBAT_PATH_COST):0;*noun="a move";
    } else if(is_a(reload_class,action)) {a.kind=WL3_LATE_COMPUTED;*noun="a reload";}
    else if(is_a(crouch_class,action)) {a.kind=WL3_LATE_COMPUTED;*noun="a crouch";}
    else if(is_a(interact_class,action)) {a.kind=WL3_LATE_COMPUTED;*noun="an interaction";}
    return a;
}
static void cancel_charge(void *action,wl3_late_kind kind) {
    if(kind==WL3_LATE_ATTACK)F(int,action,ATTACK_AP)=0;
    else F(int,F(void *,action,PATH_COMBAT_PATH),COMBAT_PATH_COST)=0;
}
static void settle_late_actions(void *pc,void *ai,bool end_turn_only) {
    void *list=ai?F(void *,ai,AI_ACTIONS):NULL,*items=list?F(void *,list,LIST_ITEMS):NULL,*zone=F(void *,pc,MOB_ZONE);
    int n=list?F(int,list,LIST_SIZE):0;
    const char *from=end_turn_only?"sent before its turn start that landed after it":"from before its turn start";
    char what[224]="";
    if(!items || n<0 || (size_t)n>F(size_t,items,ARRAY_LENGTH))return;
    for(int i=0;i<n;++i) {
        void *action=F(void *,items,ARRAY_FIRST+(size_t)i*8);
        const char *noun;
        wl3_late_action a;
        bool recorded;
        if(!action)continue;
        a=late_action_of(action,&noun);
        if(end_turn_only && !(a.kind==WL3_LATE_ATTACK && a.ends_turn))continue;
        switch(wl3_prepare_late_verdict(&a)) {
        case WL3_LATE_LEAVE:
            continue;
        case WL3_LATE_CANCEL:
            cancel_charge(action,a.kind);
            snprintf(what,sizeof(what),"still has %s %s: its %d AP charge is cancelled",noun,from,a.charge);
            break;
        case WL3_LATE_CANCEL_AT_CHARGE:
            recorded=wl3_prepare_book_add(&at_charge,(wl3_prepare_entry){(uintptr_t)pc,(uintptr_t)action,(uintptr_t)zone});
            if(!recorded || !end_turn_only)continue;
            snprintf(what,sizeof(what),"still has %s %s: its %d AP charge is cancelled when it finishes, and its bank goes "
                     "to the turn after",noun,from,a.charge);
            break;
        case WL3_LATE_UNCOVERED:
            snprintf(what,sizeof(what),"still has %s %s: its charge can't be cancelled",noun,from);
            break;
        }
        write_line(pc,what);
    }
}

static void *turn_start_event(void *mob,const MethodInfo *m) {
    if(wl3_feature_active(&combat_prepare) && is_a(pc_class,mob) && is_server(server_m)) {
        if(clear_pending(mob))
            write_line(mob,"starts a turn with its last turn's end-of-turn Prepare still pending: cleared without firing");
        wl3_prepare_book_drop(&at_charge,(uintptr_t)mob);
        settle_late_actions(mob,active_ai(mob),false);
    }
    return ((create_fn)wl3_rva(AP_EVENT_CREATE_RVA))(mob,m);
}
/* The host's own RpcStartCombatTurn comes through its local client's queue after every RPC sent before the turn start,
 * so an end-of-turn ability first listed here was sent in the turn that ended. */
static void *rpc_turn_active_action(void *ai,const MethodInfo *m) {
    void *mob;
    if(wl3_feature_active(&combat_prepare) && (mob=F(void *,ai,AI_MOB))!=NULL && is_a(pc_class,mob)) {
        bool host=is_server(server_m);
        if(!host)wl3_prepare_book_drop(&at_charge,(uintptr_t)mob);
        settle_late_actions(mob,ai,host);
    }
    return ((active_action_fn)wl3_rva(GET_ACTIVE_ACTION_RVA))(ai,m);
}
static void unconscious_detour(void *pc,bool server,const MethodInfo *m) {
    if(wl3_feature_active(&combat_prepare)) {
        wl3_prepare_book_drop(&at_charge,(uintptr_t)pc);
        if(clear_pending(pc))
            write_line(pc,"goes down with its end-of-turn Prepare still pending: cleared without firing");
    }
    unconscious_original(pc,server,m);
}

static int post(void) {
    Il2CppClass *pc=wl3_class("","Pc");
    const MethodInfo *remove_m=wl3_ui_method_rva(pc,"RemoveActionPointsNoEndTurnCheck",REMOVE_NO_CHECK_RVA);
    const MethodInfo *create_m=wl3_ui_method_rva(wl3_class("","EventInfo_MobActionPointsChanged"),"Create",AP_EVENT_CREATE_RVA);
    active_m=wl3_ui_method_rva(wl3_class("","AIBehaviour"),"GetActiveAction",GET_ACTIVE_ACTION_RVA);
    active_ai_m=wl3_ui_method_rva(wl3_class("","Mob"),"GetActiveAI",GET_ACTIVE_AI_RVA);
    try_prepare_m=wl3_ui_method_rva(pc,"TryActivatePrepareAbility",TRY_PREPARE_RVA);
    server_m=wl3_ui_method_rva(wl3_class("","NetworkUtils"),"get_IsServer",IS_SERVER_RVA);
    netid_m=wl3_method(wl3_class("UnityEngine.Networking","NetworkBehaviour"),"get_netId",0);
    class_of=(Il2CppClass *(*)(Il2CppObject *))wl3_il2cpp_export("il2cpp_object_get_class");
    assignable=(bool (*)(Il2CppClass *,Il2CppClass *))wl3_il2cpp_export("il2cpp_class_is_assignable_from");
    virtual_of=(const MethodInfo *(*)(void *,const MethodInfo *))wl3_il2cpp_export("il2cpp_object_get_virtual_method");
    try_prepare=(prepare_fn)wl3_method_pointer(try_prepare_m);
    is_server=(server_fn)wl3_method_pointer(server_m);
    pc_class=pc;attack_class=wl3_class("","AIAction_Attack");path_class=wl3_class("","AIAction_Path");
    reload_class=wl3_class("","AIAction_Reload");crouch_class=wl3_class("","AIAction_Crouch");
    interact_class=wl3_class("","AIAction_Interact");
    if(!remove_m || !create_m || !active_m || !active_ai_m || !try_prepare || !is_server || !netid_m || !class_of ||
       !assignable || !virtual_of || !pc_class || !attack_class || !path_class || !reload_class || !crouch_class ||
       !interact_class) {
        wl3_log("combat_prepare: Pc.RemoveActionPointsNoEndTurnCheck=%p EventInfo_MobActionPointsChanged.Create=%p "
                "AIBehaviour.GetActiveAction=%p Mob.GetActiveAI=%p Pc.TryActivatePrepareAbility=%p "
                "NetworkUtils.get_IsServer=%p get_netId=%p class exports=%d action classes=%d not resolved; the base game's "
                "end-of-turn Prepare and charges kept",(void *)remove_m,(void *)create_m,(void *)active_m,(void *)active_ai_m,
                (void *)try_prepare_m,(void *)server_m,(void *)netid_m,class_of && assignable && virtual_of,
                pc_class && attack_class && path_class && reload_class && crouch_class && interact_class);
        return 0;
    }
    if(!wl3_list_field_layout_ok(wl3_class("","AIBehaviour"),"actions")) {
        wl3_log("combat_prepare: AIBehaviour.actions layout unexpected; the base game's end-of-turn Prepare and charges kept");
        return 0;
    }
    wl3_log("combat_prepare ready: an attack or lucky action that finishes after its character's turn ended fires that "
            "turn's pending Prepare; one still pending at the character's next turn start or as it goes down is cleared; "
            "an attack or move from before a turn start charges nothing in it");
    return 1;
}

/* VA 0x180EB1586..0x180EB159F, AIAction_Attack.IsComplete's Pc branch: mov edx,[rdi+78h]; xor r8d,r8d; mov rcx,rbx;
 * call Pc.RemoveActionPointsNoEndTurnCheck; xor edx,edx; mov rcx,rbx; call Pc.ClearFreeAttack; jmp past the lucky
 * branch. */
static const unsigned char attack_expected[]={0x8b,0x57,0x78,0x45,0x33,0xc0,0x48,0x8b,0xcb,0xe8,0x9c,0x85,0x94,0xff,0x33,0xd2,
    0x48,0x8b,0xcb,0xe8,0x22,0xbd,0x93,0xff,0xeb,0x19};
static const wl3_fixup attack_fixups[]={{10,14,WL3_REL32},{20,24,WL3_REL32}};
/* VA 0x180831BEB..0x180831BFD, Mob.StartCombatTurn_Server: xor edx,edx; mov [rdi+120h],ebp; mov rcx,rdi;
 * call EventInfo_MobActionPointsChanged.Create; test rax,rax. */
static const unsigned char turn_expected[]={0x33,0xd2,0x89,0xaf,0x20,0x01,0x00,0x00,0x48,0x8b,0xcf,0xe8,0x85,0xb1,0x52,0x00,
    0x48,0x85,0xc0};
static const wl3_fixup turn_fixups[]={{12,16,WL3_REL32}};
/* VA 0x18082F46F..0x18082F497, Mob.RpcStartCombatTurn: mov rax,[rbx]; mov rcx,rbx; mov rdx,[rax+5F8h];
 * call [rax+5F0h] (GetActiveAI); test rax,rax; je; xor edx,edx; mov rcx,rax; call AIBehaviour.GetActiveAction;
 * test rax,rax. */
static const unsigned char rpc_expected[]={0x48,0x8b,0x03,0x48,0x8b,0xcb,0x48,0x8b,0x90,0xf8,0x05,0x00,0x00,0xff,0x90,0xf0,
    0x05,0x00,0x00,0x48,0x85,0xc0,0x0f,0x84,0x10,0x01,0x00,0x00,0x33,0xd2,0x48,0x8b,0xc8,0xe8,0x7b,0x68,0x69,0x00,0x48,0x85,
    0xc0};
static const wl3_fixup rpc_fixups[]={{24,28,WL3_REL32},{34,38,WL3_REL32}};
static const wl3_patch patches[]={
    {{"combat_prepare.attack_charge",0xEB1586,attack_expected,NULL,sizeof(attack_expected),attack_fixups,WL3_COUNT(attack_fixups)},
     9,5,WL3_CALL,NULL,0,(void *)attack_charge},
    {{"combat_prepare.turn_start",0x831BEB,turn_expected,NULL,sizeof(turn_expected),turn_fixups,WL3_COUNT(turn_fixups)},
     11,5,WL3_CALL,NULL,0,(void *)turn_start_event},
    {{"combat_prepare.rpc_turn_start",0x82F46F,rpc_expected,NULL,sizeof(rpc_expected),rpc_fixups,WL3_COUNT(rpc_fixups)},
     33,5,WL3_CALL,NULL,0,(void *)rpc_turn_active_action}
};
/* Pc.SetState_Unconscious RVA 0x7FCA50: mov [rsp+10h],rbx (5 stolen) / push rsi / sub rsp,20h / cmp byte [rip+..],0 /
 * movzx esi,dl / mov rbx,rcx / jne. */
static const unsigned char unconscious_bytes[]={0x48,0x89,0x5c,0x24,0x10,0x56,0x48,0x83,0xec,0x20,0x80,0x3d,0x20,0xa2,0x38,
    0x03,0x00,0x0f,0xb6,0xf2,0x48,0x8b,0xd9,0x75,0x12};
/* Pc.PlayLuckyAction RVA 0x7F8BB0: push rbx; sub rsp,20h (6 stolen) / cmp byte [rip+..],0 / mov rbx,rcx / jne. */
static const unsigned char lucky_bytes[]={0x40,0x53,0x48,0x83,0xec,0x20,0x80,0x3d,0xf7,0xe0,0x38,0x03,0x00,0x48,0x8b,0xd9,
    0x75,0x12};
static const wl3_hook hooks[]={
    {{"combat_prepare.unconscious",0x7FCA50,unconscious_bytes,NULL,sizeof(unconscious_bytes),NULL,0},5,
     (void *)unconscious_detour,&unconscious_original},
    {{"combat_prepare.lucky",0x7F8BB0,lucky_bytes,NULL,sizeof(lucky_bytes),NULL,0},6,(void *)lucky_detour,&lucky_original}
};
static const wl3_offset_check offsets[]={
    {"","Pc","needsPrepareAbilityCheck",PC_PREPARE_PENDING},{"","Pc","nextAttackFree",PC_FREE_ATTACK},{"","Mob","actionPoints",MOB_AP},
    {"","Mob","preparedActionPoints",MOB_PREPARED},{"","Mob","faction",MOB_FACTION},{"","Mob","combatZone",MOB_ZONE},
    {"","CombatZone","currentFaction",ZONE_CURRENT},{"","CombatZone","round",ZONE_ROUND},
    {"","AIBehaviour","mob",AI_MOB},{"","AIBehaviour","actions",AI_ACTIONS},{"","AIAction","isLuckyAction",ACTION_LUCKY},
    {"","AIAction_Attack","ability",ATTACK_ABILITY},{"","AIAction_Attack","actionPoints",ATTACK_AP},
    {"","AIAction_Attack","startedAttack",ATTACK_STARTED},{"","AbilityInstance","template",ABILITY_TEMPLATE},
    {"","AbilityTemplate","endsTurn",TEMPLATE_ENDS_TURN},{"","AIAction_Path","combatPath",PATH_COMBAT_PATH},
    {"","CombatPath","actionPointCost",COMBAT_PATH_COST}
};
static const char *const deps[]={"ui_api"};
static wl3_feature combat_prepare={"combat_prepare",0,patches,WL3_COUNT(patches),hooks,WL3_COUNT(hooks),offsets,
    WL3_COUNT(offsets),post,deps,WL3_COUNT(deps),0,0};
WL3_REGISTER(combat_prepare);
