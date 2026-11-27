/* combat_moveguard (t44-combat; owner decision orchestrator-D-moveguard): client-side combat move-click guard.
 *
 * The race (agents/t44-combat/REPORT.md 5.3; reproduced live on all three peers): a combat move click is not applied
 * locally. InputManager.Move (RVA 0xBD1450) clears the preview and sends LocalPlayerPartyInput.CallCmdPath(origin =
 * GetCurrentSquare(true), destination); the character only starts when the host's NetworkAI.RpcCommandPath comes
 * back. Until then it stays in combatActionState 2 with unreduced AP, so InputManager.ShouldAcceptInputActions /
 * CanCommandPC accept a second click, whose origin is still the ORIGINAL square. On every peer where the first path
 * has started, the second RPC's Clear() makes AIAction_Path.Shutdown warp the character to the first path's end and
 * charge its full AP; the second path is then walked from the original square: run, snap, walk back, run again, both
 * costs charged (re/out/t44_path1.c, t40_movefx11.c, t44_click.c, t44_cursor.c).
 *
 * The guard, on the clicking peer only (every peer runs it for its own clicks; nothing is sent):
 *  - InputManager.Move entry (RVA 0xBD1450): if the selected character is in combat and an order of ours for it is
 *    still in flight (sent, its RpcCommandPath not yet arrived here, < 1 s old, same fight, round and turn), the
 *    click is ignored entirely (no preview clear, no sound, no camera follow) and logged at info.
 *  - It arms after Move only when Move really sent the order: the PC was in combat, InputManager.lastCombatSquare
 *    (+0xF8) was set before and Move cleared it (it does so only on its send path, re/out/t06-localharness_fix1_move.c
 *    :120-292), and the RPC did not already arrive during the call.
 *  - NetworkAI.RpcCommandPath entry (RVA 0x942320, the virtual RPC body every peer runs, also the host's local client)
 *    disarms it for that character, and so does the host's refusal of the move (combat_queue's verdict, in a shared
 *    player phase), after which no RPC comes.
 * Never guarded: out of combat (Move applies locally there: no race), the car (host-only; the host's own RPC loops
 * back through the local connection within about a frame), abilities and attacks (not InputManager.Move), another
 * character, a later turn/round, anything after the RPC arrived or after 1 s.
 * Flags 0 (MaxPlayers 2 and 3, also single player where the RPC is local). No wire change, not in the fingerprint.
 * A byte or offset mismatch leaves vanilla and logs. */
#include "../core/framework.h"
#include "../core/il2cpp.h"
#include "../game/players.h"
#include "ui_api.h"
#include <stdbool.h>
#include <string.h>

#define F(t,p,o) (*(t *)((unsigned char *)(p)+(o)))
#define INPUT_SELECTED 0x58u      /* InputManager.currentSelectedPc */
#define INPUT_LAST_SQUARE 0xF8u   /* InputManager.lastCombatSquare */
#define NETAI_MOB 0x30u           /* NetworkAI.mob */
#define MOB_IN_COMBAT 0x84u       /* Mob.inCombat */
#define MOB_ZONE 0x88u            /* Mob.combatZone */
#define ZONE_CURRENT 0xB4u        /* CombatZone.currentFaction */
#define ZONE_ROUND 0xD4u          /* CombatZone.round */
#define GAME_CAR 0x90u            /* Game.car */
#define GUARD_TIMEOUT_MS 1000ull
#define MAX_LINES 1000u

bool wl3_combat_moveguard_swallow(bool pending,unsigned long long age_ms,unsigned long long timeout_ms,
                                  bool same_turn,bool in_combat,bool is_car);
bool wl3_combat_moveguard_arm(bool in_combat,bool had_square,bool square_cleared,bool arrived_meanwhile,bool is_car);

typedef struct { float x,y,z; } gv3;
enum { FREE, TENTATIVE, PENDING };
typedef struct { void *pc,*zone; ULONGLONG at; int round,faction,state,arrived; } guard_slot;
static guard_slot slots[16];
static wl3_feature combat_moveguard;
static void (*move_original)(void *,const gv3 *,bool,bool,bool,float,bool,const MethodInfo *);
static void (*rpc_original)(void *,const gv3 *,const gv3 *,bool,const MethodInfo *);
static const MethodInfo *m_netid;
static unsigned lines;
static volatile LONG bypass; /* local-test A/B switch only (t44_debugcmd `t44_moveguard off|on`) */
void wl3_combat_moveguard_set_bypass(int off) {InterlockedExchange(&bypass,off?1:0);}
int wl3_combat_moveguard_bypassed(void) {return bypass!=0;}

static uint32_t netid(void *o) {
    return o && m_netid?((uint32_t (*)(void *,const MethodInfo *))wl3_method_pointer(m_netid))(o,m_netid):0u;
}
static guard_slot *find(void *pc) {
    size_t i;
    for(i=0;i<WL3_COUNT(slots);++i)if(slots[i].state!=FREE && slots[i].pc==pc)return &slots[i];
    return NULL;
}
static guard_slot *take(void *pc) {
    size_t i,oldest=0;guard_slot *s=find(pc);
    if(s)return s;
    for(i=0;i<WL3_COUNT(slots);++i) {
        if(slots[i].state==FREE)return &slots[i];
        if(slots[i].at<slots[oldest].at)oldest=i;
    }
    return &slots[oldest];
}
static bool is_car(void *pc) {
    void *g=wl3_ui_singleton("","Game");
    return g && F(void *,g,GAME_CAR)==pc;
}
static void move_detour(void *input,const gv3 *dest,bool freeform,bool sprint,bool analog,float value,bool finishing,const MethodInfo *m) {
    guard_slot *armed=NULL;void *pc=NULL,*zone=NULL;bool combat=false,car=false,had_square=false;
    if(wl3_feature_active(&combat_moveguard) && !bypass && input && (pc=F(void *,input,INPUT_SELECTED))!=NULL) {
        combat=F(bool,pc,MOB_IN_COMBAT);zone=F(void *,pc,MOB_ZONE);
        if(combat && zone && !(car=is_car(pc))) {
            guard_slot *s=find(pc);
            ULONGLONG now=GetTickCount64();
            if(s && s->state==PENDING) {
                bool same=s->zone==zone && s->round==F(int,zone,ZONE_ROUND) && s->faction==F(int,zone,ZONE_CURRENT);
                unsigned long long age=now-s->at;
                if(wl3_combat_moveguard_swallow(true,age,GUARD_TIMEOUT_MS,same,combat,car)) {
                    if(lines<MAX_LINES){++lines;
                        wl3_log("combat_moveguard: ignored a second move order for net=%u (owner %d) %llu ms after the first; that move has not started yet on this machine (vanilla would snap it to its end, charge it and walk back)",
                            netid(pc),F(int,pc,0x164),age);}
                    return;
                }
                s->state=FREE;
            }
            had_square=F(void *,input,INPUT_LAST_SQUARE)!=NULL;
            if(had_square) {
                armed=take(pc);
                armed->pc=pc;armed->zone=zone;armed->at=now;armed->round=F(int,zone,ZONE_ROUND);
                armed->faction=F(int,zone,ZONE_CURRENT);armed->state=TENTATIVE;armed->arrived=0;
            }
        }
    }
    move_original(input,dest,freeform,sprint,analog,value,finishing,m);
    if(armed && armed->state==TENTATIVE && armed->pc==pc) {
        bool cleared=F(void *,input,INPUT_LAST_SQUARE)==NULL;
        if(wl3_combat_moveguard_arm(combat,had_square,cleared,armed->arrived!=0,car)) {
            armed->state=PENDING;
            wl3_debug("combat_moveguard: move order sent for net=%u; further orders for it wait for its RPC (max %llu ms)",netid(pc),GUARD_TIMEOUT_MS);
        }
        else armed->state=FREE;
    }
}
/* A move the host refused never gets its RPC, so its guard would hold the character's next click for the full second. */
void wl3_combat_moveguard_disarm(uint32_t net_id) {
    size_t i;
    if(!wl3_feature_active(&combat_moveguard) || !net_id)return;
    for(i=0;i<WL3_COUNT(slots);++i)
        if(slots[i].state!=FREE && wl3_ui_alive(slots[i].pc) && netid(slots[i].pc)==net_id) {
            wl3_debug("combat_moveguard: the host refused the move order for net=%u; further orders for it go out at once",net_id);
            slots[i].state=FREE;
        }
}
static void rpc_detour(void *self,const gv3 *origin,const gv3 *destination,bool lucky,const MethodInfo *m) {
    if(wl3_feature_active(&combat_moveguard) && self) {
        guard_slot *s=find(F(void *,self,NETAI_MOB));
        if(s) {
            if(s->state==TENTATIVE)s->arrived=1;
            else {
                wl3_debug("combat_moveguard: move RPC for net=%u arrived %llu ms after the order",netid(s->pc),(unsigned long long)(GetTickCount64()-s->at));
                s->state=FREE;
            }
        }
    }
    rpc_original(self,origin,destination,lucky,m);
}
/* hookgen.py 0xBD1450 --min 5 --expect 32: push rbp; push rbx; push rsi; push r13; push r14; lea rbp,[rsp-17h]; ... */
static const unsigned char move_expected[]={0x40,0x55,0x53,0x56,0x41,0x55,0x41,0x56,0x48,0x8d,0x6c,0x24,0xe9,0x48,0x81,0xec,
                                            0xd0,0x00,0x00,0x00,0x80,0x3d,0x9f,0x05,0x01,0x03,0x00,0x45,0x0f,0xb6,0xe9,0x45};
/* hookgen.py 0x942320 --min 5 --expect 32 (16 bytes matched 144 times): mov [rsp+8],rbx; mov [rsp+10h],rsi; push rdi;
 * sub rsp,50h; mov rcx,[rcx+30h]; movzx esi,r9b; mov rbx,r8; mov rdi,rdx; test rcx,rcx */
static const unsigned char rpc_expected[]={0x48,0x89,0x5c,0x24,0x08,0x48,0x89,0x74,0x24,0x10,0x57,0x48,0x83,0xec,0x50,0x48,
                                           0x8b,0x49,0x30,0x41,0x0f,0xb6,0xf1,0x49,0x8b,0xd8,0x48,0x8b,0xfa,0x48,0x85,0xc9};
static const wl3_hook hooks[]={
    {{"combat_moveguard.move",0xBD1450,move_expected,NULL,sizeof(move_expected),NULL,0},6,(void *)move_detour,&move_original},
    {{"combat_moveguard.rpc",0x942320,rpc_expected,NULL,sizeof(rpc_expected),NULL,0},5,(void *)rpc_detour,&rpc_original}
};
static const wl3_offset_check offsets[]={
    {"","InputManager","currentSelectedPc",INPUT_SELECTED},{"","InputManager","lastCombatSquare",INPUT_LAST_SQUARE},
    {"","NetworkAI","mob",NETAI_MOB},{"","Mob","inCombat",MOB_IN_COMBAT},{"","Mob","combatZone",MOB_ZONE},
    {"","Mob","faction",0x164},{"","CombatZone","currentFaction",ZONE_CURRENT},{"","CombatZone","round",ZONE_ROUND},
    {"","Game","car",GAME_CAR}
};
static int post(void) {
    m_netid=wl3_method(wl3_class("UnityEngine.Networking","NetworkBehaviour"),"get_netId",0);
    if(!m_netid)return 0;
    wl3_log("combat_moveguard ready: a further combat move order for a character waits until its previous order's move RPC arrives (max %llu ms)",GUARD_TIMEOUT_MS);
    return 1;
}
static const char *const deps[]={"ui_api"};
static wl3_feature combat_moveguard={"combat_moveguard",0,NULL,0,hooks,WL3_COUNT(hooks),offsets,WL3_COUNT(offsets),post,deps,WL3_COUNT(deps),0,0};
WL3_REGISTER(combat_moveguard);
