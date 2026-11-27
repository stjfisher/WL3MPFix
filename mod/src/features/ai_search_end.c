/* ai_search_end: the NPC AI stops its search when its fight has ended. Every player count, single player included
 * (flags 0); only the host runs NPC AI, and nothing new goes on the wire.
 *
 * Base game: AIBehaviour_NpcCombat.AiUpdate starts RunAILogic with MonoBehaviour.StartCoroutine on the mob and keeps
 * no handle (VA 0x181168452-0x18116846F); on later ticks it returns at once while the mob's combatActionState is
 * Thinking (2). The coroutine (<RunAILogic>d__51, MoveNext VA 0x1811778A0) sets Thinking at its first step, then
 * yields in state 1 (the ConcurrentMove camera wait), 2 (after FindBestTarget), 3 (every 10 squares of its square
 * loop) and 4 (after FindBestSpecialAttack), and keeps its target list from before the first yield. When the last
 * player character goes down during the NPCs' turn, CombatZone.EndCombat_Server runs at once and Mob.EndCombat_Client
 * (on the host's own client) nulls every mob's combatZone and currentSquare, but nothing stops the coroutine: its
 * next resume dereferences a null square or zone and raises (AIBehaviour_NpcCombat.EvaluatePosition, the target's
 * GetCurrentNode at VA 0x18116AFB9, or IsSquareInHazard on its own zone), which leaves the mob Thinking and the
 * scratch lists it took from AILogicTempArrays unreturned.
 *
 * Fix: at every MoveNext, before the base step, a search whose mob's zone is gone or out of combat ends: its scratch
 * lists go back to their pools as the end of the square loop returns them, the mob's combatActionState becomes
 * NotStarted (0), which Mob.EndCombatTurn_Client leaves on every NPC whose turn ended and AiUpdate ignores, and
 * MoveNext returns false, as the base's own ends do. CombatZone.inCombat is cleared only where a fight ends
 * (CheckForEndCombat_Server with no standing player character or no NPC left to fight, RpcEndCombat,
 * CleanupReferences); the mob's own inCombat isn't a test, because a merge clears it until the new fight's
 * RpcStartCombat reaches the host's client while its combatZone is already the new fight. Inactive or any other
 * state: the base step; bypassed (local tests), the base step and a line where the fix would have stopped the
 * search, once per search. */
#include "../core/framework.h"
#include "../core/il2cpp.h"
#include "../core/early.h"
#include "ai_search_end_api.h"
#include "ai_search_end_logic.h"
#include "ui_api.h"
#include <stdbool.h>
#include <string.h>

#define F(t,p,o) (*(t *)((unsigned char *)(p)+(o)))
#define SEARCH_STATE 0x10u
#define SEARCH_AI 0x20u
#define AI_MOB 0x30u
#define MOB_ZONE 0x88u
#define MOB_ACTION_STATE 0x120u
#define ZONE_IN_COMBAT 0x4Au
#define LIST_LENGTH 8u
#define ACTION_NOT_STARTED 0
#define ARRAY_CLEAR_RVA 0x20A6220u
#define STACK_PUSH_RVA 0x28A8950u

typedef bool (*movenext_fn)(void *,const MethodInfo *);
static wl3_feature ai_search_end;
static movenext_fn movenext_original;
static const MethodInfo *netid_method,*array_clear,*push[WL3_ASE_SCRATCH_LISTS];
static Il2CppClass *pools;
static wl3_ase_counters counters;
static unsigned written[WL3_ASE_LINE_KINDS];
static wl3_ase_latch bypassed;
static volatile LONG debug_bypass,debug_timing;
static uint64_t step_ticks,step_count,step_max;

static uint32_t netid(void *mob) {
    void *boxed=NULL,*value;
    if(!mob || !wl3_ui_invoke_checked(netid_method,mob,NULL,&boxed) || !boxed)return 0u;
    value=wl3_ui_unbox(boxed);
    return value?*(uint32_t *)value:0u;
}
static bool base_step(void *search,const MethodInfo *m) {
    LARGE_INTEGER a,b;bool more;uint64_t d;
    if(!debug_timing)return movenext_original(search,m);
    QueryPerformanceCounter(&a);more=movenext_original(search,m);QueryPerformanceCounter(&b);
    d=(uint64_t)(b.QuadPart-a.QuadPart);step_ticks+=d;++step_count;if(d>step_max)step_max=d;
    return more;
}
static bool give_back(void *search,const wl3_ase_scratch *list,size_t i) {
    void *array=F(void *,search,list->field),*pool=NULL,*args[3];int start=0,length=F(int,search,list->field+LIST_LENGTH);
    bool ok=true;
    if(list->clear) {
        args[0]=array;args[1]=&start;args[2]=&length;
        ok=wl3_ui_invoke_checked(array_clear,NULL,args,NULL)!=0;
    }
    if(ok)ok=wl3_static_get(pools,list->pool_name,&pool) && pool;
    if(ok){args[0]=array;ok=wl3_ui_invoke_checked(push[i],pool,args,NULL)!=0;}
    wl3_store_reference((Il2CppObject *)search,(void **)((unsigned char *)search+list->field),NULL);
    F(int,search,list->field+LIST_LENGTH)=0;
    return ok;
}
static void end_search(void *search,void *mob,void *zone,int state) {
    unsigned returned=0,failed=0;
    for(size_t i=0;i<WL3_ASE_SCRATCH_LISTS;++i) {
        const wl3_ase_scratch *list=&wl3_ase_scratch_lists[i];
        if(!F(void *,search,list->field))continue;
        if(give_back(search,list,i))++returned;else ++failed;
    }
    F(int,mob,MOB_ACTION_STATE)=ACTION_NOT_STARTED;
    F(int,search,SEARCH_STATE)=-1;
    ++counters.ended;counters.lists_returned+=returned;counters.return_failures+=failed;
    if(wl3_ase_admit(written,WL3_ASE_LINE_STOP)) {
        wl3_log("ai_search_end: NPC net=%u stopped its search at step %d, its fight is over (zone %s); %u scratch lists "
                "returned, %u not; %u searches stopped so far",
            netid(mob),state,zone?"out of combat":"gone",returned,failed,counters.ended);
    }
}
static void bypassed_line(void *search,void *mob,void *zone,int state) {
    if(!wl3_ase_latch_first(&bypassed,search))return;
    ++counters.bypassed;
    if(!wl3_ase_admit(written,WL3_ASE_LINE_BYPASS))return;
    wl3_log("ai_search_end: LOCAL TEST bypass: NPC net=%u resumes its search at step %d after its fight is over (zone %s), "
            "as in the base game; %u searches so far",netid(mob),state,zone?"out of combat":"gone",counters.bypassed);
}
static bool movenext_detour(void *search,const MethodInfo *m) {
    void *ai,*mob,*zone;wl3_ase_step step;
    if(!wl3_feature_active(&ai_search_end) || !search)return base_step(search,m);
    ai=F(void *,search,SEARCH_AI);mob=ai?F(void *,ai,AI_MOB):NULL;zone=mob?F(void *,mob,MOB_ZONE):NULL;
    step.state=F(int,search,SEARCH_STATE);step.has_mob=mob!=NULL;
    if(step.state==0)wl3_ase_latch_forget(&bypassed,search);
    step.zone=!zone?WL3_ASE_NO_ZONE:F(bool,zone,ZONE_IN_COMBAT)?WL3_ASE_ZONE_IN_COMBAT:WL3_ASE_ZONE_ENDED;
    if(wl3_ase_decide(step)==WL3_ASE_RUN)return base_step(search,m);
    if(debug_bypass){bypassed_line(search,mob,zone,step.state);return base_step(search,m);}
    end_search(search,mob,zone,step.state);
    return false;
}

int wl3_ase_active(void) {return wl3_feature_active(&ai_search_end);}
void wl3_ase_read(wl3_ase_counters *out) {if(out)*out=counters;}
int wl3_ase_debug_bypass(int bypass) {
    if(!wl3_local_test() || !wl3_settings()->debug_hooks)return -1;
    if(bypass>=0) {
        InterlockedExchange(&debug_bypass,bypass!=0);
        wl3_log("ai_search_end LOCAL TEST bypass=%ld",debug_bypass);
    }
    return (int)debug_bypass;
}
int wl3_ase_debug_timing(int on,int reset) {
    if(!wl3_local_test() || !wl3_settings()->debug_hooks)return 0;
    if(on>=0)InterlockedExchange(&debug_timing,on!=0);
    if(reset>0)step_ticks=step_count=step_max=0;
    return 1;
}
void wl3_ase_step_times(uint64_t *ticks,uint64_t *steps,uint64_t *max_ticks) {
    if(ticks)*ticks=step_ticks;
    if(steps)*steps=step_count;
    if(max_ticks)*max_ticks=step_max;
}

typedef FieldInfo *(*field_fn)(Il2CppClass *,const char *);
typedef const void *(*field_type_fn)(FieldInfo *);
typedef Il2CppClass *(*class_from_fn)(const void *);
/* A value type's field offsets may come with the boxed object header included, so only the distance between the
 * list's array and length is fixed. */
static bool lists_resolved(Il2CppClass *search,field_fn field,field_type_fn type,class_from_fn from) {
    for(size_t i=0;i<WL3_ASE_SCRATCH_LISTS;++i) {
        const wl3_ase_scratch *list=&wl3_ase_scratch_lists[i];
        FieldInfo *list_field=field(search,list->field_name),*pool_field=field(pools,list->pool_name);
        Il2CppClass *list_class=list_field?from(type(list_field)):NULL,*pool_class=pool_field?from(type(pool_field)):NULL;
        ptrdiff_t at=wl3_field_offset(search,list->field_name);
        ptrdiff_t array=list_class?wl3_field_offset(list_class,"array"):-1,length=list_class?wl3_field_offset(list_class,"length"):-1;
        push[i]=pool_class?wl3_ui_method_rva(pool_class,"Push",STACK_PUSH_RVA):NULL;
        if(at!=(ptrdiff_t)list->field || (array!=0 && array!=0x10) || length-array!=(ptrdiff_t)LIST_LENGTH || !push[i]) {
            wl3_log("ai_search_end: %s at 0x%zX (array 0x%zX, length 0x%zX) or %s.Push at RVA 0x%X not as expected",
                list->field_name,(size_t)at,(size_t)array,(size_t)length,list->pool_name,STACK_PUSH_RVA);
            return false;
        }
    }
    return true;
}
static int post(void) {
    Il2CppClass *search=wl3_class("","AIBehaviour_NpcCombat.<RunAILogic>d__51");
    field_fn field=(field_fn)wl3_il2cpp_export("il2cpp_class_get_field_from_name");
    field_type_fn type=(field_type_fn)wl3_il2cpp_export("il2cpp_field_get_type");
    class_from_fn from=(class_from_fn)wl3_il2cpp_export("il2cpp_class_from_type");
    pools=wl3_class("","AILogicTempArrays");
    netid_method=wl3_method(wl3_class("UnityEngine.Networking","NetworkBehaviour"),"get_netId",0);
    array_clear=wl3_ui_method_rva(wl3_class("System","Array"),"Clear",ARRAY_CLEAR_RVA);
    if(!search || !pools || !field || !type || !from || !netid_method || !array_clear) {
        wl3_log("ai_search_end: <RunAILogic>d__51=%p AILogicTempArrays=%p il2cpp_class_get_field_from_name=%p "
                "il2cpp_field_get_type=%p il2cpp_class_from_type=%p get_netId=%p Array.Clear at RVA 0x%X=%p not resolved; "
                "the NPC AI's search keeps the base game's end",(void *)search,(void *)pools,(void *)field,(void *)type,
            (void *)from,(void *)netid_method,ARRAY_CLEAR_RVA,(void *)array_clear);
        return 0;
    }
    if(!lists_resolved(search,field,type,from)) {
        wl3_log("ai_search_end: the NPC AI's search keeps the base game's end");
        return 0;
    }
    wl3_log("ai_search_end ready: an NPC's search stops once its fight is over and returns its scratch lists");
    return 1;
}

/* AIBehaviour_NpcCombat.<RunAILogic>d__51$$MoveNext RVA 0x11778A0: mov [rsp+8],rcx (5 stolen, no relative operand),
 * then the pushes, sub rsp,260h, lea rbp,[rsp+50h] and mov qword [rbp+188h],-2; 24 bytes match three prologues, 32
 * match once. */
static const unsigned char movenext_bytes[]={0x48,0x89,0x4c,0x24,0x08,0x55,0x56,0x57,0x41,0x54,0x41,0x55,0x41,0x56,0x41,0x57,
    0x48,0x81,0xec,0x60,0x02,0x00,0x00,0x48,0x8d,0x6c,0x24,0x50,0x48,0xc7,0x85,0x88,0x01,0x00,0x00,0xfe,0xff,0xff,0xff,0x48};
static const wl3_hook hooks[]={
    {{"AIBehaviour_NpcCombat.<RunAILogic>d__51$$MoveNext",0x11778A0,movenext_bytes,NULL,sizeof(movenext_bytes),NULL,0},
     5,(void *)movenext_detour,&movenext_original},
};
static const wl3_offset_check offsets[]={
    {"","AIBehaviour_NpcCombat.<RunAILogic>d__51","<>1__state",SEARCH_STATE},
    {"","AIBehaviour_NpcCombat.<RunAILogic>d__51","<>4__this",SEARCH_AI},
    {"","AIBehaviour","mob",AI_MOB},
    {"","Mob","combatZone",MOB_ZONE},{"","Mob","combatActionState",MOB_ACTION_STATE},
    {"","CombatZone","inCombat",ZONE_IN_COMBAT},
};
static const char *const deps[]={"ui_api"};
static wl3_feature ai_search_end={"ai_search_end",0,NULL,0,hooks,WL3_COUNT(hooks),offsets,WL3_COUNT(offsets),post,
    deps,WL3_COUNT(deps),0,0};
WL3_REGISTER(ai_search_end);
