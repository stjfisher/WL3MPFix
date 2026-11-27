/* t43-squad-load: skip the squad (party management) screen when a multiplayer save loads.
 *
 * Vanilla flow (re/out/t43_tm.c, t43_stage.c, dlg_trade.c, t08-ownership_*.c):
 * - TransitionManager.<OnServerEnteringGameplayCoroutine>d__76.MoveNext (RVA 0xDC74E0, host only) runs the stages
 *   4,5,6,7,8,9,11,10 and then, only when Game.IsInMultiplayer() && TransitionManager.To.IsSaveGame
 *   (TransitionData.TransitionType == SaveGameRestore, 0x2B9B3F0), GoTo(18 = ManagePartyWindow) before
 *   GoTo(12 LastNotification) and State = 13 InGame. Rejoin (identity_rejoin: SetLevelLoad), new game, creation and
 *   area changes are LevelLoad transitions and never reach this stage.
 * - ToManagePartyWindowStage.<ExecuteStage>d__8.MoveNext (0x2BA3070): publishes
 *   GlobalEventInfo_PartyMemberTradeRequestStart(localFaction) and GlobalEventInfo_TransitioningManagePartyStage, then
 *   waits until every peer reports the PartyManagementWindow open (WaitForPartyManagementWindow 0x2B9A1C0:
 *   WindowUtil.IsOpen(40)). The window stays open in game until every present player presses Ready.
 * - Ranger HQ / pause-menu "Manage Party" / scripts start the same trade directly (PauseWindow
 *   <OnManagePartyClicked>b__57_0, InXileScripts.LaunchPartyManagement, InteractableSceneChange): not this stage,
 *   so they are untouched.
 *
 * Change: ToManagePartyWindowStage.ExecuteStage (RVA 0x2B99F70, one alias) is hooked on the host. The original builds
 * its iterator as usual; when the party is valid and settled as loaded (squad_load_logic.c) and the host has not set
 * ShowSquadScreenOnLoad=1, the iterator is returned already finished (<>1__state = -1: MoveNext returns false
 * without publishing anything), so the transition goes straight on to LastNotification/InGame and the guests never
 * receive the stage message. TransitionStageBase.Execute still sets State 18 and runs OnComplete. Guests need no
 * code and no message: only the host's setting counts. Nothing goes on the wire that a vanilla Ready would not send.
 *
 * Same result as "everyone pressed Ready with no changes":
 * - three seats (guest B present, own_trade active): the canonical finalize re-sends the unchanged owner table;
 *   own_trade's ensure_detour returns on an identical replay (no SetFaction, list, pcs or pcData change); the
 *   selection repair in OnCharacterSwapComplete only acts on an invalid selection, which RegisterPc and the 3P table
 *   already repair. Nothing to replicate.
 * - two seats (guest B absent, vanilla trade): the finalize sends CallCmdEnsureCharacterOwnership(localParty netIds,
 *   remoteParty netIds, ticket) and vanilla Game.OnClientEnsureCharacterOwnership (0x9EEB60, pty_own1.c) rebuilds
 *   Game.pcs = host list + client list on every peer, RefreshPcData and PartyCompositionUpdated. This feature sends
 *   that same vanilla RPC with the same lists (ticket 0, as own_save's D8 reconcile does) when ownership is already
 *   settled, so Game.pcs order and pcData match the Ready path. When it is not settled (only possible with the host
 *   alone, A's characters waiting for D8), vanilla IsTradeValid could not pass anyway (client party needs a ranger).
 *
 * Failure behaviour: byte mismatch or retrain_guard inactive -> the hook is not installed (vanilla screen). Any missing
 * metadata, unexpected iterator class, unreadable state or failed retrain-list clear -> the original iterator is
 * returned unchanged (vanilla screen) and logged. */
#include "own_internal.h"
#include "ui_api.h"
#include "squad_load_api.h"
#include "retrain_guard_api.h"
#include "../core/early.h"
#include <string.h>

static wl3_feature squad_load;
static void *(*stage_original)(void *,const MethodInfo *);
static Il2CppClass *iterator_class;
static const MethodInfo *netid_m,*ensure_m;
static wl3_sq_stats stats={0,0,0,-1,0,0,0,0,0};

void wl3_squad_load_stats(wl3_sq_stats *out) {if(out)*out=stats;}

/* WL3MPFix.ini the core reads: the local-test instance directory first, then next to WL3.exe. */
static int ini_path(wchar_t *path,int for_write) {
    DWORD n;
    if(wl3_local_path(path,L"WL3MPFix.ini") && (for_write || GetFileAttributesW(path)!=INVALID_FILE_ATTRIBUTES))return 1;
    n=GetModuleFileNameW(NULL,path,MAX_PATH);
    if(!n || n>=MAX_PATH)return 0;
    while(n && path[n-1]!=L'\\')--n;
    path[n]=0;
    return !wcscat_s(path,MAX_PATH,L"WL3MPFix.ini");
}
int wl3_squad_load_setting(void) {
    wchar_t path[MAX_PATH],wide[32];char text[32];int value=0;
    if(!ini_path(path,0))return 0;
    GetPrivateProfileStringW(L"WL3MPFix",L"ShowSquadScreenOnLoad",L"0",wide,32,path);
    if(!WideCharToMultiByte(CP_UTF8,0,wide,-1,text,sizeof(text),NULL,NULL) || !wl3_sq_parse_flag(text,&value)) {
        wl3_log("squad_load: invalid ShowSquadScreenOnLoad value in WL3MPFix.ini; using 0 (skip the screen)");return 0;
    }
    return value;
}
int wl3_squad_load_write_setting(int show) {
    wchar_t path[MAX_PATH];
    if(!ini_path(path,1) || !WritePrivateProfileStringW(L"WL3MPFix",L"ShowSquadScreenOnLoad",show?L"1":L"0",path)) {
        wl3_log("squad_load: could not write ShowSquadScreenOnLoad=%d to WL3MPFix.ini (error %lu)",show?1:0,GetLastError());return 0;
    }
    wl3_log("squad_load: ShowSquadScreenOnLoad=%d written to WL3MPFix.ini (%s the squad screen when the host loads a save)",
            show?1:0,show?"show":"skip");
    return 1;
}

static uint32_t net_id(void *pc) {return pc?((uint32_t (*)(void *,const MethodInfo *))wl3_method_pointer(netid_m))(pc,netid_m):0;}
/* uint[] of the list's netIds, rooted by the caller through *root. */
static Il2CppArray *net_ids(void *list,uint32_t *root) {
    int i,n=own_count(list);Il2CppArray *a;
    *root=0;if(n<0 || n>WL3_OWN_MAX)return NULL;
    a=wl3_array_new(wl3_class("System","UInt32"),(size_t)n);if(!a)return NULL;
    *root=wl3_gc_handle((Il2CppObject *)a,0);if(!*root)return NULL;
    for(i=0;i<n;++i) {uint32_t id=net_id(own_item(list,i));if(!id)return NULL;OF(uint32_t,a,0x20+(size_t)i*4)=id;}
    return a;
}
/* Two seats only: what PartyMemberTrade.DoSwapCharacters (0x2B8D5A0) sends on an unchanged finalize. */
static int replicate_vanilla_finalize(void *game) {
    void *lp=NULL,*input,*args[3];Il2CppArray *host,*client;uint32_t hr=0,cr=0;uint64_t ticket=0;bool ok=false;
    wl3_static_get(wl3_class("","LocalPlayer"),"instance",&lp);input=lp?wl3_ui_get(lp,"input"):NULL;
    if(!input || !ensure_m)return 0;
    host=net_ids(OF(void *,game,0x68),&hr);client=host?net_ids(OF(void *,game,0x70),&cr):NULL;
    if(host && client) {args[0]=host;args[1]=client;args[2]=&ticket;own_invoke(ensure_m,input,args,&ok);}
    if(hr)wl3_gc_free(hr);
    if(cr)wl3_gc_free(cr);
    return ok;
}

static int decide(void *game,int setting,int *settled) {
    wl3_sq_pc pcs[WL3_OWN_MAX];void *list=OF(void *,game,0x78);int i,n=own_count(list);
    if(n<1 || n>WL3_OWN_MAX)return wl3_sq_decide(setting,wl3_local_faction(),own_present(),NULL,(size_t)(n<0?0:n),settled);
    for(i=0;i<n;++i) {
        void *pc=own_item(list,i);int current=wl3_own_faction(pc);
        pcs[i].current=current;
        pcs[i].intended=pc?wl3_own_intended_owner(OF(int,pc,0x360),current):-1;
        pcs[i].ranger=pc && wl3_own_is_ranger(pc);
    }
    stats.last_count=n;
    return wl3_sq_decide(setting,wl3_local_faction(),own_present(),pcs,(size_t)n,settled);
}

static void *stage_detour(void *self,const MethodInfo *m) {
    void *it=stage_original(self,m),*game;int setting,settled=0,reason;
    if(!wl3_feature_active(&squad_load) || !it)return it;
    if(own_class(it)!=iterator_class) {wl3_log("squad_load: unexpected stage iterator class; showing the squad screen");return it;}
    game=own_game();if(!game) {wl3_log("squad_load: no Game; showing the squad screen");return it;}
    setting=wl3_squad_load_setting();stats.last_count=0;
    reason=decide(game,setting,&settled);
    ++stats.decisions;stats.last_reason=reason;stats.last_settled=settled;stats.last_setting=setting;
    stats.last_present=own_present();stats.last_replicated=0;
    if(reason!=WL3_SQ_SKIP) {
        wl3_log("squad_load: showing the squad screen after the load: %s (present mask=%u, %d characters)",
                wl3_sq_reason_text(reason),stats.last_present,stats.last_count);
        return it;
    }
    /* The skipped screen's DoStartPartyTrade (0x2B8D220) would have emptied PartyMemberTrade's retrain lists, and a
     * load from the main menu or the lobby sends no fade-down for retrain_guard's own clear. */
    if(!wl3_retrain_guard_clear(WL3_RG_ON_SKIPPED_SCREEN)) {
        wl3_log("squad_load: could not clear the retrain lists; showing the squad screen");return it;
    }
    if(!wl3_player_present(232)) {
        /* Two-seat (vanilla) trade: Ready would rebuild Game.pcs; do the same through the same RPC. */
        if(settled && !replicate_vanilla_finalize(game)) {
            wl3_log("squad_load: could not send the vanilla ownership confirmation; showing the squad screen");return it;
        }
        stats.last_replicated=settled;if(settled)++stats.replications;
    }
    OF(int,it,0x10)=-1; /* <>1__state: finished iterator, MoveNext returns false (t43_stage.c) */
    ++stats.skips;
    wl3_log("squad_load: squad screen skipped after the load (present mask=%u, %d characters, %s%s); "
            "set ShowSquadScreenOnLoad=1 in the host's WL3MPFix.ini or the Options to see it again",
            stats.last_present,stats.last_count,wl3_player_present(232)?"three-seat owner table unchanged":"two-seat ownership confirmed",
            settled?"":", absent player's characters go to the host as usual");
    return it;
}

static int post(void) {
    iterator_class=wl3_class("InXile.Transitions","ToManagePartyWindowStage.<ExecuteStage>d__8");
    netid_m=wl3_method(wl3_class("UnityEngine.Networking","NetworkBehaviour"),"get_netId",0);
    ensure_m=wl3_method(wl3_class("","LocalPlayerPartyInput"),"CallCmdEnsureCharacterOwnership",3);
    if(ensure_m && wl3_method_pointer(ensure_m)!=wl3_rva(0xC1E030)) {wl3_log("squad_load: CallCmdEnsureCharacterOwnership is not at RVA 0xC1E030");ensure_m=NULL;}
    if(!iterator_class || !netid_m || !ensure_m)return 0;
    {int show=wl3_squad_load_setting();
     wl3_log("squad_load ready: ShowSquadScreenOnLoad=%d (%s the squad screen when this player hosts and loads a save)",show,show?"show":"skip");}
    return 1;
}

/* hookgen 'InXile.Transitions.ToManagePartyWindowStage$$ExecuteStage' (1 alias): 2B99F70 mov [rsp+8],rbx (5 stolen) /
 * push rdi / sub rsp,20h / cmp byte [rip+1068650h],0 */
static const unsigned char stage_bytes[]={0x48,0x89,0x5c,0x24,0x08,0x57,0x48,0x83,0xec,0x20,0x80,0x3d,0x50,0x86,0x06,0x01};
static const wl3_hook hooks[]={
    {{"ToManagePartyWindowStage$$ExecuteStage (squad_load)",0x2B99F70,stage_bytes,NULL,sizeof(stage_bytes),NULL,0},5,(void *)stage_detour,&stage_original},
};
static const wl3_offset_check offsets[]={
    {"InXile.Transitions","ToManagePartyWindowStage.<ExecuteStage>d__8","<>1__state",0x10},
    {"","Game","localParty",0x68},{"","Game","remoteParty",0x70},{"","Game","pcs",0x78},
    {"","Pc","runtimeUniqueId",0x360},{"","Mob","faction",0x164},
};
static const char *const deps[]={"own_runtime","own_save","own_trade","ui_api","identity_assign","retrain_guard"};
/* Three-player only: MaxPlayers=2 keeps the vanilla screen (decision t43-squad-load-D5). Not mandatory: without
 * it the game shows the vanilla screen, which is always safe. */
static wl3_feature squad_load={"squad_load",WL3_REQUIRES_3P,NULL,0,hooks,WL3_COUNT(hooks),offsets,WL3_COUNT(offsets),post,deps,WL3_COUNT(deps),0,0};
WL3_REGISTER(squad_load);
