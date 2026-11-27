/* t59: Mod Option "Leave areas without gathering" (WL3MPFix.ini ExitWithoutGathering, default 0 = vanilla), area-exit
 * half. Its state bit 4 also drives mod_options_convtravel's conversation travel.
 * Evidence: re/out/t12-exit_transitions.c:1418-1541 (InteractableSceneChange.ShouldDistanceBlockTransition
 * 0xCDF950), :1258-1380 (its only caller CanInteractSceneTransitionSpecific 0xCDE210 at +0x13A).
 * Vanilla blocks an area exit when the exit's serialized requiresPartyTogether (+0xE1, default true) is set and
 * any Game.pcs member that is not Incapacitated is farther than maxAllowedTransitionDistance (+0xE4, default
 * 30.0) from the exit (or the Kodiak); the host shows floating text 306. The combat (0x130), conversation
 * (0x131) and fade checks are separate steps of the caller and stay vanilla, as do the confirmation prompt,
 * the autosave and the loading barriers (exit_wait.c / exit_session.c do not touch this path).
 * The scene change moves every Game.pcData entry to the new StartPoint (ToGameSpawnLocalSquadStage
 * .OnServerSetStartPositions 0x2B97DD0, re/out/t05-identity_spawn.c:1273-1520), so nobody is left behind.
 * When the option is on, the detour returns false ("distance does not block"). It is installed on every peer and
 * follows the host's value on guests (0 until the host's state arrives), so level scripts that ask the same
 * question agree on every machine. No message or save change of its own: the option is bit 4 of the mod-options
 * state, and a change to its meaning bumps the mod-options token in game/protocol.c. */
#include "own_internal.h"
#include "mod_options_api.h"
static wl3_feature mod_options_exit;
static bool (*range_original)(void *,bool,const MethodInfo *);
static DWORD logged;
static bool range_detour(void *self,bool log_block,const MethodInfo *m) {
    if(wl3_feature_active(&mod_options_exit) && wl3_mo_value(WL3_MO_EXIT)) {
        DWORD now=GetTickCount();
        if(range_original(self,log_block,m)) {
            if(!logged || now-logged>5000)wl3_log("mod_options: area exit allowed without gathering the party (Mod Option)");
            logged=now?now:1;
        }
        return false;
    }
    return range_original(self,log_block,m);
}
/* mod/tools/hookgen.py 0xCDF950 --min 5 --expect 24: push rsi / sub rsp,70h (6 stolen), then the exact
 * metadata-init cmp byte [rip+2F02A16h],0 as verification context; one method at this RVA. */
static const unsigned char range_bytes[]={0x40,0x56,0x48,0x83,0xec,0x70,0x80,0x3d,0x16,0x2a,0xf0,0x02,0x00,0x48,0x8b,0xf1,0x75,0x12,0x8b,0x0d,0x64,0x93,0x7f,0x02};
static const wl3_hook hooks[]={
    {{"InteractableSceneChange$$ShouldDistanceBlockTransition",0xCDF950,range_bytes,NULL,sizeof(range_bytes),NULL,0},6,(void *)range_detour,&range_original},
};
static int post(void) {wl3_log("mod_options_exit ready: area-exit gathering requirement follows the host's Mod Option (default vanilla)");return 1;}
static const char *const deps[]={"mod_options"};
static wl3_feature mod_options_exit={"mod_options_exit",0,NULL,0,hooks,WL3_COUNT(hooks),NULL,0,post,deps,WL3_COUNT(deps),0,0};
WL3_REGISTER(mod_options_exit);
