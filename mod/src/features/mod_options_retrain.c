/* t59: Free Respec also makes the native Ranger HQ retraining free (Manage Squad / roster "Retrain").
 * Evidence: re/out/t59_retrain_cost.c, t59_retrain_money.c, t58_pmw1.c, t58_win1.c, t51_retrain.c:582-653,
 * t51_progress.c:634-669 and disassembly 0x839110..0x8391B5.
 * - RetrainCharacterUtil.GetCostForRetrain(bool isHiring) 0xA71150 returns
 *   retrainingCosts[Clamp(Game.nextRetrainCostIndex)] (0 for hiring with free credits). It feeds the
 *   confirmation text (RetrainConfirmationWindow.GetMessageText 0xD2E200, string 2571) on every peer and the
 *   host's charge in LocalPlayerPartyInput.RetrainPC/CmdRetrainPc 0xC356F0 and RetrainPcData 0xC35530
 *   (HasEnough(cost) then CurrencyOwner.Remove(cost, callback)).
 * - RetrainCharacterUtil.CanAffordToRetrain(bool) 0xA70F20 repeats the table lookup inline; it decides the
 *   Yes button, the text colour and both CanRetrainCharacter(true) gates.
 * - The money callback <RetrainPC>b__0 0x839110 / <RetrainPcData>b__0 0x839170 sends
 *   LocalPlayerPartyInput.CallRpcIncreaseRetrainingCost(false) 0xC2E0B0 (host only; every peer's
 *   RpcIncreaseRetrainingCost does nextRetrainCostIndex++) and then, as a separate call, CallRpcRetrainPc /
 *   CallRpcRetrainPcData which performs the reset.
 * With the effective Free Respec value (host's value on guests; t51 rules: needs every peer's support):
 *   H1 GetCostForRetrain(false) -> 0  (dialog shows 0 on every peer; the host removes 0, native callback succeeds)
 *   H2 CanAffordToRetrain(false) -> true
 *   H3 CallRpcIncreaseRetrainingCost(false) -> not sent, so no peer raises the index.
 * isHiring=true (hiring rangers, CmdCreateAndSpawnPc etc.) always stays vanilla. Option off: all three call the
 * original. The native reset itself (RpcRetrainPc) is untouched. The zero-amount money event is native code
 * with amount 0 (EventInfo_MoneyChanged(0); inferred: a money sound, no money change). All-or-nothing feature. */
#include "own_internal.h"
#include "ui_api.h"
#include "mod_options_api.h"
static wl3_feature mod_options_retrain;
static int (*cost_original)(bool,const MethodInfo *);
static bool (*afford_original)(bool,const MethodInfo *);
static void (*index_original)(void *,bool,const MethodInfo *);
static DWORD logged;
static int free_now(bool hiring) {return !hiring && wl3_feature_active(&mod_options_retrain) && wl3_mo_value(WL3_MO_RESPEC);}
static int cost_detour(bool hiring,const MethodInfo *m) {return free_now(hiring)?0:cost_original(hiring,m);}
static bool afford_detour(bool hiring,const MethodInfo *m) {return free_now(hiring)?true:afford_original(hiring,m);}
static void index_detour(void *self,bool hiring,const MethodInfo *m) {
    if(free_now(hiring)) {
        DWORD now=GetTickCount();
        if(!logged || now-logged>1000)wl3_log("mod_options: Free Respec: native HQ retraining charged nothing; next retraining cost not raised");
        logged=now?now:1;return;
    }
    index_original(self,hiring,m);
}
/* mod/tools/hookgen.py --min 5 --expect 24; each RVA has exactly one method (re/allmethods.tsv);
 * no stolen instruction is RIP-relative, the trailing cmp byte [rip+X],0 is exact verification context. */
static const unsigned char cost_bytes[]={0x40,0x53,0x48,0x83,0xec,0x20,0x80,0x3d,0x92,0x76,0x11,0x03,0x00,0x0f,0xb6,0xd9,0x75,0x12,0x8b,0x0d,0x30,0xe3,0xa8,0x02};
static const unsigned char afford_bytes[]={0x48,0x89,0x5c,0x24,0x10,0x57,0x48,0x83,0xec,0x20,0x80,0x3d,0xbd,0x78,0x11,0x03,0x00,0x0f,0xb6,0xf9,0x75,0x12,0x8b,0x0d};
static const unsigned char index_bytes[]={0x48,0x89,0x74,0x24,0x10,0x57,0x48,0x83,0xec,0x30,0x80,0x3d,0x80,0x3d,0xfb,0x02,0x00,0x0f,0xb6,0xf2,0x48,0x8b,0xf9,0x75};
static const wl3_hook hooks[]={
    {{"RetrainCharacterUtil$$GetCostForRetrain",0xA71150,cost_bytes,NULL,sizeof(cost_bytes),NULL,0},6,(void *)cost_detour,&cost_original},
    {{"RetrainCharacterUtil$$CanAffordToRetrain",0xA70F20,afford_bytes,NULL,sizeof(afford_bytes),NULL,0},5,(void *)afford_detour,&afford_original},
    {{"LocalPlayerPartyInput$$CallRpcIncreaseRetrainingCost",0xC2E0B0,index_bytes,NULL,sizeof(index_bytes),NULL,0},5,(void *)index_detour,&index_original},
};
static int post(void) {wl3_log("mod_options_retrain ready: Free Respec also zeroes the native HQ retraining cost (hiring unchanged)");return 1;}
static const char *const deps[]={"mod_options"};
static wl3_feature mod_options_retrain={"mod_options_retrain",0,NULL,0,hooks,WL3_COUNT(hooks),NULL,0,post,deps,WL3_COUNT(deps),0,0};
WL3_REGISTER(mod_options_retrain);
