/* npc_turn_guard: a guest's NPC turn start that finds the NPC without a zone. Every player count (flags 0); the guard
 * acts only on a client, and nothing new goes on the wire.
 *
 * Base game: Mob.RpcStartCombatTurn tail-jumps to Npc.StartCombatTurn_Client (VA 0x180951710), which on a client
 * stores itself into combatZone.currentNpc and raises when combatZone is null (VA 0x18095175F); the rest of the call
 * (Select, CombatAStarZone.RefreshClosed) is then skipped. No function on the way up to
 * NetworkIdentity.UNetStaticUpdate has an exception handler (their unwind info), so in the base game the raise also
 * dropped whatever NetworkConnection.HandleReader had left of the received messages; packet_isolate runs them after any
 * handler's throw. combat_endlog's lines tell why the zone is missing.
 *
 * Guard: a client NPC without a zone runs Mob.StartCombatTurn_Client, the call's only work before the store, and
 * returns, which is what the raise left done; the rest of the received messages then run. */
#include "../core/framework.h"
#include "../core/il2cpp.h"
#include "../core/early.h"
#include "combat_endlog_api.h"
#include "npc_turn_guard_api.h"
#include "ui_api.h"
#include <stdbool.h>

#define F(t,p,o) (*(t *)((unsigned char *)(p)+(o)))
#define MOB_ZONE 0x88u
#define IS_SERVER_RVA 0x1D5FEA0u
#define MOB_TURN_CLIENT_RVA 0x8319F0u

typedef void (*turn_fn)(void *,int,const MethodInfo *);
typedef bool (*server_fn)(void *,const MethodInfo *);
static wl3_feature npc_turn_guard;
static turn_fn turn_original,mob_turn_client;
static server_fn is_server;
static const MethodInfo *server_m,*mob_turn_client_m;
static unsigned guarded;
static volatile LONG debug_bypass;

static void turn_detour(void *npc,int round,const MethodInfo *m) {
    bool skip;
    if(!wl3_feature_active(&npc_turn_guard) || !npc || is_server(npc,server_m)){turn_original(npc,round,m);return;}
    if(F(void *,npc,MOB_ZONE)) {
        wl3_cel_client_turn(npc,round,WL3_CEL_GUARD_NONE);
        turn_original(npc,round,m);
        return;
    }
    skip=!debug_bypass;
    if(skip)++guarded;
    wl3_cel_client_turn(npc,round,skip?WL3_CEL_GUARD_SKIPPED:WL3_CEL_GUARD_BYPASSED);
    if(skip)mob_turn_client(npc,round,mob_turn_client_m);
    else turn_original(npc,round,m);
}

int wl3_ntg_active(void) {return wl3_feature_active(&npc_turn_guard);}
unsigned wl3_ntg_guarded(void) {return guarded;}
int wl3_ntg_debug_bypass(int bypass) {
    if(!wl3_local_test() || !wl3_settings()->debug_hooks)return -1;
    if(bypass>=0) {
        InterlockedExchange(&debug_bypass,bypass!=0);
        wl3_log("npc_turn_guard LOCAL TEST bypass=%ld",debug_bypass);
    }
    return (int)debug_bypass;
}

static int post(void) {
    server_m=wl3_ui_method_rva(wl3_class("UnityEngine.Networking","NetworkBehaviour"),"get_isServer",IS_SERVER_RVA);
    mob_turn_client_m=wl3_ui_method_rva(wl3_class("","Mob"),"StartCombatTurn_Client",MOB_TURN_CLIENT_RVA);
    is_server=(server_fn)wl3_method_pointer(server_m);
    mob_turn_client=(turn_fn)wl3_method_pointer(mob_turn_client_m);
    if(!is_server || !mob_turn_client) {
        wl3_log("npc_turn_guard: NetworkBehaviour.get_isServer=%p Mob.StartCombatTurn_Client=%p not resolved; NPC turn "
                "starts keep the base game's",(void *)server_m,(void *)mob_turn_client_m);
        return 0;
    }
    wl3_log("npc_turn_guard ready: a client NPC turn start without a zone skips its zone store");
    return 1;
}

/* Npc$$StartCombatTurn_Client RVA 0x951710 (hookgen.py, exact, no relative operand in the stolen bytes):
 * mov [rsp+8],rbx (5 stolen) / push rdi / sub rsp,30h / cmp byte [rip+..],0. */
static const unsigned char turn_bytes[]={0x48,0x89,0x5c,0x24,0x08,0x57,0x48,0x83,0xec,0x30,0x80,0x3d,0x65,0x64,0x23,0x03,
    0x00,0x8b,0xfa,0x48,0x8b,0xd9,0x75,0x12};
static const wl3_hook hooks[]={
    {{"Npc$$StartCombatTurn_Client",0x951710,turn_bytes,NULL,sizeof(turn_bytes),NULL,0},5,(void *)turn_detour,&turn_original},
};
static const wl3_offset_check offsets[]={{"","Mob","combatZone",MOB_ZONE}};
static const char *const deps[]={"ui_api"};
static wl3_feature npc_turn_guard={"npc_turn_guard",0,NULL,0,hooks,WL3_COUNT(hooks),offsets,WL3_COUNT(offsets),post,
    deps,WL3_COUNT(deps),0,0};
WL3_REGISTER(npc_turn_guard);
