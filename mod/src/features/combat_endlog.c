/* combat_endlog: the lines that tell why a guest's NPC turn start finds the NPC without a zone (npc_turn_guard
 * guards that call). Log only: no game state is changed. Every player count (flags 0).
 *
 * On a client, Mob.combatZone is written only by Mob.RpcStartCombat (queued through OnFinishedSpawned until
 * FinishedSpawned), Mob.EndCombat_Client (null) and Mob.TransitionCleanup (null). So the NPC either ended its fight on
 * this peer before the turn start arrived (the host started a turn after CombatZone.EndCombat_Server), or never applied
 * its start (a queued RpcStartCombat).
 *
 * Lines (each kind with its own per-process budget, wl3_cel_budget): every Npc.EndCombat_Client; on a client, every
 * turn start without a zone and the first turn of an NPC whose start was queued or came after round 1, with what this
 * peer saw of its start and end; on the host, every Mob.StartCombatTurn_Server in a fight that has ended, with the
 * frames since CombatZone.EndCombat_Server.
 *
 * combat_deathlog, a second feature here (flags 0, depending on combat_endlog, so a failure of its sites leaves the
 * lines above on): an NPC's death and its removal from a fight, on every peer (the host's own client runs both Rpcs
 * too). The death arrives as Targetable.RpcDie, whose body calls Die_Client through the vtable (Npc.Die_Client for
 * every NPC), and the removal as CombatZone.RpcRemoveMobFromCombat, a client's only way to take a dead NPC out of a
 * fight's npcs before the zone's CleanupReferences clears the lists. MovementRangeFx.DrawTargetingLines makes no dead
 * test on that list, so at each turn start (CombatZone.RpcSelectNextGroup, through combat_hud's hook) a dead NPC still
 * listed in a fight in combat is written once per fight and then counted (wl3_cel_listed_dead). */
#include "../core/framework.h"
#include "../core/il2cpp.h"
#include "../core/early.h"
#include "combat_endlog_api.h"
#include "combat_endlog_logic.h"
#include "combat_turnlog_logic.h"
#include "ui_api.h"
#include <stdbool.h>
#include <stdio.h>
#include <string.h>

#define F(t,p,o) (*(t *)((unsigned char *)(p)+(o)))
#define MOB_ZONE 0x88u
#define MOB_STATE 0x10Cu
#define MOB_STATE_DEAD 2u
#define MOB_FACTION 0x164u
#define MOB_SPAWNED 0x20Cu
#define MOB_SPAWN_QUEUE 0x210u
#define ZONE_IN_COMBAT 0x4Au
#define ZONE_NPCS 0x58u
#define ZONE_CURRENT_NPC 0xC0u
#define ZONE_ROUND 0xD4u
#define LIST_ITEMS 0x10u
#define LIST_SIZE 0x18u
#define ARRAY_LENGTH 0x18u
#define ARRAY_FIRST 0x20u
#define NPCS_READ_MAX 1024
#define NAME_BYTES 64u
#define FRAME_COUNT_RVA 0x299A4F0u
#define IS_SERVER_RVA 0x1D5FEA0u

typedef void (*end_fn)(void *,bool,const MethodInfo *);
typedef void (*start_fn)(void *,void *,uint64_t,const MethodInfo *);
typedef void (*die_fn)(void *,void *,const MethodInfo *);
typedef void (*remove_fn)(void *,void *,bool,const MethodInfo *);
typedef int (*frame_fn)(const MethodInfo *);
typedef bool (*server_fn)(void *,const MethodInfo *);
static wl3_feature combat_endlog,combat_deathlog;
static end_fn end_client_original,end_server_original;
static start_fn start_original;
static die_fn die_client_original;
static remove_fn remove_original;
static frame_fn frame_count;
static server_fn is_server;
static const MethodInfo *frame_m,*server_m,*netid_m,*concurrent_m,*name_m;
static wl3_cel_npcs npcs;
static wl3_cel_ends ends;
static wl3_cel_deads deads;
static wl3_cel_counters counters;
static unsigned written[WL3_CEL_LINE_KINDS];
static wl3_turnlog_rate death_rate,listed_rate;
static volatile LONG skip_removal;

static uint64_t qpc_ms(void) {
    static LARGE_INTEGER frequency;LARGE_INTEGER now;
    if(frequency.QuadPart<1000 && (!QueryPerformanceFrequency(&frequency) || frequency.QuadPart<1000))return 0;
    QueryPerformanceCounter(&now);
    return (uint64_t)now.QuadPart/((uint64_t)frequency.QuadPart/1000u);
}
static uint64_t (*clock_ms)(void)=qpc_ms;

static uint32_t netid(void *mob) {
    void *boxed=NULL,*value;
    if(!mob || !wl3_ui_invoke_checked(netid_m,mob,NULL,&boxed) || !boxed)return 0u;
    value=wl3_ui_unbox(boxed);
    return value?*(uint32_t *)value:0u;
}
static int concurrent_move(void) {
    void *boxed=NULL,*value;
    if(!wl3_ui_invoke_checked(concurrent_m,NULL,NULL,&boxed) || !boxed)return -1;
    value=wl3_ui_unbox(boxed);
    return value?*(bool *)value:-1;
}
static int frame(void) {return frame_count(frame_m);}
static const char *name_of(void *object,char *out,size_t cap) {
    void *text=NULL;
    out[0]=0;
    if(name_m && wl3_ui_invoke_quiet(name_m,object,NULL,&text))wl3_ui_utf8(text,out,cap);
    return out[0]?out:"?";
}
static int npcs_of(void *zone,void ***items) {
    void *list=F(void *,zone,ZONE_NPCS),*array;int n;
    if(!list || !(array=F(void *,list,LIST_ITEMS)))return 0;
    n=F(int,list,LIST_SIZE);
    if(n<0 || n>NPCS_READ_MAX || (size_t)n>F(size_t,array,ARRAY_LENGTH))return 0;
    *items=(void **)((unsigned char *)array+ARRAY_FIRST);
    return n;
}
static bool admit(wl3_turnlog_rate *rate,const char *kind) {
    unsigned dropped=0;
    wl3_turnlog_verdict verdict=wl3_turnlog_rate_take(rate,clock_ms(),&dropped);
    if(verdict==WL3_TURNLOG_DROP)return false;
    if(dropped)wl3_log("combat_endlog: %u %s lines were dropped by the rate limit",dropped,kind);
    if(verdict==WL3_TURNLOG_WRITE_LAST)wl3_log("combat_endlog: the %s lines reach their limit after this one",kind);
    return true;
}
static void since_death(const wl3_cel_dead *dead,uint64_t ms,int now,char *out,size_t cap) {
    if(dead && dead->died)_snprintf_s(out,cap,_TRUNCATE,"%llums/%df",(unsigned long long)(ms-dead->died_ms),now-dead->died_frame);
    else _snprintf_s(out,cap,_TRUNCATE,"none");
}

static void guard_line(uint32_t net,int round,int now,const wl3_cel_npc *npc,void *mob,bool skipped) {
    if(!wl3_cel_admit(written,WL3_CEL_LINE_GUARD))return;
    wl3_log("combat_endlog: guard net=%u round=%d frame=%d start=%d startQueued=%d turnsSinceStart=%d end=%d sinceEnd=%d "
            "finishedSpawned=%d spawnQueue=%d skipped=%d n=%u: no zone on this client%s",
        net,round,now,npc?npc->start_frame:WL3_CEL_NONE,npc?npc->start_queued:0,npc?npc->turns:0,
        npc?npc->end_frame:WL3_CEL_NONE,wl3_cel_since(npc?npc->end_frame:WL3_CEL_NONE,now),
        F(bool,mob,MOB_SPAWNED),F(void *,mob,MOB_SPAWN_QUEUE)!=NULL,skipped,counters.guard_turns,
        skipped?", its zone store skipped":", LOCAL TEST bypass: the base game raises at its zone store");
}
void wl3_cel_client_turn(void *npc,int round,wl3_cel_guard guard) {
    wl3_cel_npc *record;uint32_t net;int now;
    if(!wl3_feature_active(&combat_endlog) || !npc)return;
    net=netid(npc);now=frame();record=wl3_cel_npc_touch(&npcs,net);
    switch(wl3_cel_turn_kind(guard!=WL3_CEL_GUARD_NONE,round,record)) {
    case WL3_CEL_TURN_GUARDED:
        ++counters.guard_turns;
        guard_line(net,round,now,record,npc,guard==WL3_CEL_GUARD_SKIPPED);
        break;
    case WL3_CEL_TURN_JOINER:
        ++counters.joiners;
        if(wl3_cel_admit(written,WL3_CEL_LINE_JOINER))
            wl3_log("combat_endlog: joiner net=%u round=%d frame=%d start=%d startQueued=%d zone=%p: its first turn since "
                    "a queued start or after round 1",net,round,now,record->start_frame,record->start_queued,
                F(void *,npc,MOB_ZONE));
        break;
    case WL3_CEL_TURN_PLAIN:
        break;
    }
    if(record)++record->turns;
}
void wl3_cel_server_turn_start(void *mob,int round) {
    void *zone;uint32_t net;int now;const wl3_cel_npc *record;
    if(!wl3_feature_active(&combat_endlog) || !mob)return;
    ++counters.server_starts;
    zone=F(void *,mob,MOB_ZONE);
    if(zone && F(bool,zone,ZONE_IN_COMBAT))return;
    ++counters.late_starts;
    if(!wl3_cel_admit(written,WL3_CEL_LINE_LATE))return;
    net=netid(mob);now=frame();record=wl3_cel_npc_find(&npcs,net);
    wl3_log("combat_endlog: late turn start net=%u faction=%d round=%d frame=%d zone=%s sinceEnd=%d sinceLocalEnd=%d "
            "concurrentMove=%d n=%u: the fight has ended",
        net,F(int,mob,MOB_FACTION),round,now,zone?"out of combat":"gone",
        wl3_cel_since(wl3_cel_end_frame(&ends,zone),now),wl3_cel_since(record?record->end_frame:WL3_CEL_NONE,now),
        concurrent_move(),counters.late_starts);
}

static void end_client_detour(void *npc,bool won,const MethodInfo *m) {
    if(wl3_feature_active(&combat_endlog) && npc) {
        void *zone=F(void *,npc,MOB_ZONE);uint32_t net=netid(npc);int now=frame();
        wl3_cel_ended(&npcs,net,now);++counters.ends;
        if(wl3_cel_admit(written,WL3_CEL_LINE_END))
            wl3_log("combat_endlog: end net=%u frame=%d zone=%p acting=%d server=%d",net,now,zone,
                zone && F(void *,zone,ZONE_CURRENT_NPC)==npc,is_server(npc,server_m));
    }
    end_client_original(npc,won,m);
}
static void start_detour(void *mob,void *zone_object,uint64_t done,const MethodInfo *m) {
    bool watch=wl3_feature_active(&combat_endlog) && mob,queued=watch && !F(bool,mob,MOB_SPAWNED);
    start_original(mob,zone_object,done,m);
    if(watch)wl3_cel_started(&npcs,netid(mob),frame(),queued);
}
static void end_server_detour(void *zone,bool won,const MethodInfo *m) {
    if(wl3_feature_active(&combat_endlog) && zone)wl3_cel_zone_ended(&ends,zone,frame());
    end_server_original(zone,won,m);
}

static void die_client_detour(void *npc,void *result,const MethodInfo *m) {
    if(wl3_feature_active(&combat_deathlog) && npc) {
        uint32_t net=netid(npc),zone_net=netid(F(void *,npc,MOB_ZONE));int now=frame();
        wl3_cel_died(&deads,net,zone_net,clock_ms(),now);
        ++counters.deaths;
        if(admit(&death_rate,"death and removal")) {
            char name[NAME_BYTES];
            wl3_log("combat_endlog: death net=%u \"%s\" zone=%u frame=%d n=%u",net,name_of(npc,name,sizeof(name)),zone_net,
                now,counters.deaths);
        }
    }
    die_client_original(npc,result,m);
}
static void removal_line(uint32_t zone_net,uint32_t net,bool found,bool listed,bool skipped,const wl3_cel_dead *dead) {
    uint64_t ms=clock_ms();int now=frame();char since[40],seen[48]="";
    if(!admit(&death_rate,"death and removal"))return;
    if(!found) {
        wl3_log("combat_endlog: removal zone=%u frame=%d n=%u: no GameObject here, so RpcRemoveMobFromCombat raises",
            zone_net,now,counters.removals);
        return;
    }
    since_death(dead,ms,now,since,sizeof(since));
    if(dead && dead->listed)_snprintf_s(seen,sizeof(seen),_TRUNCATE," after %u turn starts listed dead",dead->listed);
    wl3_log("combat_endlog: removal net=%u zone=%u listed=%d sinceDeath=%s frame=%d n=%u%s%s",net,zone_net,listed,since,
        now,counters.removals,seen,skipped?", LOCAL TEST: skipped here, so it stays listed":"");
}
/* The line goes out before the original, which raises on a GameObject that didn't resolve here. */
static void remove_detour(void *zone,void *mob_object,bool setup,const MethodInfo *m) {
    void *npc=NULL,**items=NULL;bool listed=false,skipped;int n;uint32_t net,zone_net;const wl3_cel_dead *dead;
    if(!wl3_feature_active(&combat_deathlog) || !zone || (mob_object && !(npc=wl3_ui_component(mob_object,"","Npc")))) {
        remove_original(zone,mob_object,setup,m);
        return;
    }
    ++counters.removals;
    n=npc?npcs_of(zone,&items):0;
    for(int i=0;i<n && !listed;++i)listed=items[i]==npc;
    skipped=listed && F(unsigned char,npc,MOB_STATE)==MOB_STATE_DEAD && InterlockedExchange(&skip_removal,0);
    if(skipped)++counters.removal_skips;
    net=netid(npc);zone_net=netid(zone);
    dead=npc && !skipped?wl3_cel_removed(&deads,net,zone_net):wl3_cel_dead_find(&deads,net);
    removal_line(zone_net,net,npc!=NULL,listed,skipped,dead);
    if(!skipped)remove_original(zone,mob_object,setup,m);
}
static void listed_line(wl3_cel_listed verdict,void *zone,void *npc,uint32_t net,uint32_t zone_net,const wl3_cel_dead *dead) {
    char name[NAME_BYTES],since[40];uint64_t ms=clock_ms();int now=frame();
    if(!admit(&listed_rate,"dead NPC"))return;
    if(verdict==WL3_CEL_LISTED_AGAIN) {
        wl3_log("combat_endlog: dead net=%u still listed zone=%u round=%d: listed dead at %u turn starts here",net,zone_net,
            F(int,zone,ZONE_ROUND),dead?dead->listed:0u);
        return;
    }
    since_death(dead,ms,now,since,sizeof(since));
    wl3_log("combat_endlog: dead net=%u \"%s\" still listed zone=%u round=%d at a turn start: sinceDeath=%s removal=%d "
            "turnsSinceDeath=%d n=%u",net,name_of(npc,name,sizeof(name)),zone_net,F(int,zone,ZONE_ROUND),since,
        dead && dead->removed,wl3_cel_turns_since_death(dead),counters.dead_listed);
}
void wl3_cel_turn_started(void *zone) {
    void **items=NULL;int n;uint32_t zone_net=0;
    if(!wl3_feature_active(&combat_deathlog) || !zone)return;
    ++counters.turn_starts;
    if(!F(bool,zone,ZONE_IN_COMBAT))return;
    n=npcs_of(zone,&items);
    for(int i=0;i<n;++i) {
        void *npc=items[i];wl3_cel_dead *dead;uint32_t net;wl3_cel_listed verdict;
        if(!npc || F(unsigned char,npc,MOB_STATE)!=MOB_STATE_DEAD)continue;
        if(!zone_net)zone_net=netid(zone);
        net=netid(npc);
        verdict=wl3_cel_listed_dead(&deads,net,zone_net,clock_ms(),&dead);
        switch(verdict) {
        case WL3_CEL_LISTED_WAIT:
            break;
        case WL3_CEL_LISTED_FIRST:
        case WL3_CEL_LISTED_AGAIN:
            ++counters.dead_listed;
            listed_line(verdict,zone,npc,net,zone_net,dead);
            break;
        case WL3_CEL_LISTED_COUNTED:
            ++counters.dead_listed;
            break;
        }
    }
}

int wl3_cel_active(void) {return wl3_feature_active(&combat_endlog);}
int wl3_cel_death_active(void) {return wl3_feature_active(&combat_deathlog);}
void wl3_cel_read(wl3_cel_counters *out) {if(out)*out=counters;}
int wl3_cel_debug_skip_removal(int arm) {
    if(!wl3_local_test() || !wl3_settings()->debug_hooks)return -1;
    if(arm>=0) {
        InterlockedExchange(&skip_removal,arm!=0);
        wl3_log("combat_endlog LOCAL TEST skip_removal=%ld: %s",skip_removal,skip_removal?"this peer's next "
                "RpcRemoveMobFromCombat that finds its NPC dead and listed is skipped":"no removal is skipped");
    }
    return (int)skip_removal;
}

static int post(void) {
    Il2CppClass *behaviour=wl3_class("UnityEngine.Networking","NetworkBehaviour");
    frame_m=wl3_ui_method_rva(wl3_class("UnityEngine","Time"),"get_frameCount",FRAME_COUNT_RVA);
    server_m=wl3_ui_method_rva(behaviour,"get_isServer",IS_SERVER_RVA);
    netid_m=wl3_method(behaviour,"get_netId",0);
    concurrent_m=wl3_method(wl3_class("InXile","GameOptions"),"get_ConcurrentMove",0);
    frame_count=(frame_fn)wl3_method_pointer(frame_m);
    is_server=(server_fn)wl3_method_pointer(server_m);
    if(!frame_count || !is_server || !netid_m || !concurrent_m) {
        wl3_log("combat_endlog: Time.get_frameCount=%p NetworkBehaviour.get_isServer=%p get_netId=%p "
                "GameOptions.get_ConcurrentMove=%p not resolved; no fight end or NPC turn start lines",
            (void *)frame_m,(void *)server_m,(void *)netid_m,(void *)concurrent_m);
        return 0;
    }
    wl3_cel_ends_reset(&ends);
    wl3_log("combat_endlog ready: fight end and NPC turn start lines on every peer");
    return 1;
}
static int death_post(void) {
    if(!wl3_list_field_layout_ok(wl3_class("","CombatZone"),"<npcs>k__BackingField")) {
        wl3_log("combat_deathlog: CombatZone.npcs isn't a List with _items at 0x10 and _size at 0x18; no NPC death, "
                "removal or dead-NPC lines");
        return 0;
    }
    name_m=wl3_method(wl3_class("UnityEngine","Object"),"get_name",0);
    if(!name_m)wl3_log("combat_deathlog: UnityEngine.Object.get_name didn't bind, so its lines read \"?\" for a name");
    wl3_log("combat_deathlog ready: NPC death and removal lines, and a line for a dead NPC still in a fight's npcs at a "
            "turn start, on every peer");
    return 1;
}

/* hookgen.py windows, all exact, no relative operand in the stolen bytes:
 * Npc$$EndCombat_Client RVA 0x94B450: mov [rsp+18h],rbx (5 stolen) / push rdi / sub rsp,20h / cmp byte [rip+..],0.
 * Mob$$RpcStartCombat RVA 0x82F5B0: mov [rsp+10h],rbx (5 stolen) / two more spills / push r14 / sub rsp,20h; 24 bytes
 * match three functions, 32 match once.
 * CombatZone$$EndCombat_Server RVA 0x10B2C80: mov [rsp+10h],dl / push rbx (5 stolen) / three pushes / sub rsp,118h.
 * combat_deathlog's:
 * Npc$$Die_Client RVA 0x94A970 (--expect 32): push rsi / push rdi / sub rsp,48h (7 stolen) / cmp byte [rip+..],0 /
 * mov rsi,rdx / mov rdi,rcx. No direct caller: Targetable.RpcDie and its inlined copy in InvokeRpcRpcDie call it as
 * vtable slot 34 (call [rax+350h]).
 * CombatZone$$RpcRemoveMobFromCombat RVA 0x10BBE80 (--expect 32): mov [rsp+10h],rbx (5 stolen) / mov [rsp+18h],rbp /
 * push rdi / sub rsp,20h / cmp byte [rip+..],0 / movzx ebp,r8b. Its only caller is InvokeRpcRpcRemoveMobFromCombat's
 * tail jmp. */
static const unsigned char end_client_bytes[]={0x48,0x89,0x5c,0x24,0x18,0x57,0x48,0x83,0xec,0x20,0x80,0x3d,0x35,0xc7,0x23,
    0x03,0x00,0x0f,0xb6,0xfa,0x48,0x8b,0xd9,0x75};
static const unsigned char start_bytes[]={0x48,0x89,0x5c,0x24,0x10,0x48,0x89,0x6c,0x24,0x18,0x48,0x89,0x7c,0x24,0x20,0x41,
    0x56,0x48,0x83,0xec,0x20,0x80,0x3d,0xe3,0x78,0x35,0x03,0x00,0x4d,0x8b,0xf0,0x48};
static const unsigned char end_server_bytes[]={0x88,0x54,0x24,0x10,0x53,0x55,0x56,0x57,0x48,0x81,0xec,0x18,0x01,0x00,0x00,
    0x80,0x3d,0xf7,0x19,0xb3,0x02,0x00,0x48,0x8b};
static const unsigned char die_client_bytes[]={0x40,0x56,0x57,0x48,0x83,0xec,0x48,0x80,0x3d,0x13,0xd2,0x23,0x03,0x00,0x48,
    0x8b,0xf2,0x48,0x8b,0xf9,0x75,0x12,0x8b,0x0d,0x24,0x82,0xba,0x02,0xe8,0x5f,0x67,0x9a};
static const unsigned char remove_bytes[]={0x48,0x89,0x5c,0x24,0x10,0x48,0x89,0x6c,0x24,0x18,0x57,0x48,0x83,0xec,0x20,0x80,
    0x3d,0xe3,0x87,0xb2,0x02,0x00,0x41,0x0f,0xb6,0xe8,0x48,0x8b,0xda,0x48,0x8b,0xf9};
static const wl3_hook hooks[]={
    {{"Npc$$EndCombat_Client",0x94B450,end_client_bytes,NULL,sizeof(end_client_bytes),NULL,0},5,
     (void *)end_client_detour,&end_client_original},
    {{"Mob$$RpcStartCombat",0x82F5B0,start_bytes,NULL,sizeof(start_bytes),NULL,0},5,(void *)start_detour,&start_original},
    {{"CombatZone$$EndCombat_Server",0x10B2C80,end_server_bytes,NULL,sizeof(end_server_bytes),NULL,0},5,
     (void *)end_server_detour,&end_server_original},
};
static const wl3_offset_check offsets[]={
    {"","Mob","combatZone",MOB_ZONE},{"","Mob","faction",MOB_FACTION},
    {"","Mob","<FinishedSpawned>k__BackingField",MOB_SPAWNED},{"","Mob","OnFinishedSpawned",MOB_SPAWN_QUEUE},
    {"","CombatZone","inCombat",ZONE_IN_COMBAT},{"","CombatZone","currentNpc",ZONE_CURRENT_NPC},
};
static const char *const deps[]={"ui_api"};
static wl3_feature combat_endlog={"combat_endlog",0,NULL,0,hooks,WL3_COUNT(hooks),offsets,WL3_COUNT(offsets),post,
    deps,WL3_COUNT(deps),0,0};
WL3_REGISTER(combat_endlog);

static const wl3_hook death_hooks[]={
    {{"Npc$$Die_Client",0x94A970,die_client_bytes,NULL,sizeof(die_client_bytes),NULL,0},7,(void *)die_client_detour,
     &die_client_original},
    {{"CombatZone$$RpcRemoveMobFromCombat",0x10BBE80,remove_bytes,NULL,sizeof(remove_bytes),NULL,0},5,(void *)remove_detour,
     &remove_original},
};
static const wl3_offset_check death_offsets[]={
    {"","Mob","combatZone",MOB_ZONE},{"","Mob","<mobState>k__BackingField",MOB_STATE},
    {"","CombatZone","inCombat",ZONE_IN_COMBAT},{"","CombatZone","<npcs>k__BackingField",ZONE_NPCS},
    {"","CombatZone","round",ZONE_ROUND},
};
static const char *const death_deps[]={"combat_endlog"};
static wl3_feature combat_deathlog={"combat_deathlog",0,NULL,0,death_hooks,WL3_COUNT(death_hooks),death_offsets,
    WL3_COUNT(death_offsets),death_post,death_deps,WL3_COUNT(death_deps),0,0};
WL3_REGISTER(combat_deathlog);
