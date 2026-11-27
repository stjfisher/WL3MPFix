/* ai_los_fix (t22-wall-spit fix round 1): enemy AI may not use a canMoveAndUse ability on a
 * target that the game's own combat line of sight says it cannot see.
 *
 * Root cause (agents/t22-wall-spit/REPORT.md, re/out/t22_ai_ability.c:880-1180, disassembly
 * at VA 0x180EEF8B2..0x180EEFB0F): AbilityInstance.IsDirectTargetValid (RVA 0xEEF810) runs
 *     0x180EEF8B2 movzx eax,byte [rsp+0B8h]   ; requireVisibility
 *     0x180EEF8BA xor ebp,ebp
 *     0x180EEF8BC cmp byte [rcx+71h],bpl      ; AbilityTemplate.canMoveAndUse
 *     0x180EEF8C7 cmove ebp,eax               ; visibility only when !canMoveAndUse
 *     0x180EEFAA6 test bpl,bpl / je ...       ; skips Mob.IsTargetVisible at 0x180EEFB0F
 * so the NPC AI (AbilityInstance.GetDirectScore 0xEEDDE0 -> requireVisibility=true,
 * allowMovement=false; reached from FindBestSpecialAttack and, per candidate square, from
 * EvaluatePosition) treats every canMoveAndUse ability as usable on targets it cannot see.
 * The Razorback's lobbed ABL_Wolverine_PoisonSpine hit rangers in the next room.
 *
 * Fix: hook the function entry. Every call runs the unmodified original. Only when the call
 * is the AI's (requireVisibility && !allowMovement), the template has canMoveAndUse, the
 * original said valid and the target is not the attacker, the verdict additionally requires
 * the game's own Mob.IsTargetVisible(target, aimPoint, allowCornerCasting=true) (RVA
 * 0x828E60; straight ray mask 0x8300 OR CombatAStarNode.SquareVisible corner peek,
 * re/out/t22_mobvis.c). aimPoint is the caller's evalPosition + targetCenter offset, i.e. the
 * candidate square, so move-then-use keeps working. This is the same position and the same
 * predicate vanilla uses for every other direct ability (0x180EEFAE4..0x180EEFB0F).
 * Vanilla calls IsTargetVisible before its status checks; all checks are side-effect free
 * conjuncts, so evaluating it last gives the identical boolean.
 * The player's targeting UI (CursorManager.AbilityCheck, allowMovement=true) and every other
 * call are untouched. Host-only effect in practice (only the host runs NPC AI); no wire or
 * protocol change. Not WL3_REQUIRES_3P: the defect is vanilla, MaxPlayers=2 gets it too
 * (owner decision, t22-wall-spit-D6). Any resolution/offset mismatch leaves vanilla. */
#include "../core/framework.h"
#include "../core/il2cpp.h"
#include "../core/early.h"
#include "ai_los_api.h"
#include <stdbool.h>
#include <string.h>

int wl3_ai_los_needs_visibility(int vanilla_valid,int require_visibility,int allow_movement,
                                int can_move_and_use,int self_target) {
    return vanilla_valid && require_visibility && !allow_movement && can_move_and_use && !self_target;
}

#ifndef WL3_AI_LOS_LOGIC_ONLY
typedef struct { float x,y,z; } ai_los_v3;
typedef bool (*ai_los_direct_fn)(void *,void *,ai_los_v3,ai_los_v3,void *,bool,bool,const MethodInfo *);
typedef bool (*ai_los_visible_fn)(void *,void *,ai_los_v3,bool,const MethodInfo *);
#define AI_LOS_TEMPLATE 0x10u        /* AbilityInstance.template (dump.cs TypeDefIndex 10841) */
#define AI_LOS_CAN_MOVE_AND_USE 0x71u /* AbilityTemplate.canMoveAndUse (TypeDefIndex 10856) */
#define AI_LOS_VISIBLE_RVA 0x828E60u  /* Mob.IsTargetVisible(Targetable, Vector3, bool) */

static wl3_feature ai_los_fix;
static ai_los_direct_fn direct_original;
static ai_los_visible_fn visible_fn;
static const MethodInfo *visible_method;
static wl3_ai_los_counters counters;  /* main thread only: NPC AI and its callers */
static volatile LONG debug_bypass,debug_timing;

static uint64_t now(void) {LARGE_INTEGER t;QueryPerformanceCounter(&t);return (uint64_t)t.QuadPart;}
static bool direct_detour(void *self,void *attacker,ai_los_v3 eval,ai_los_v3 aim,void *target,
                          bool require_visibility,bool allow_movement,const MethodInfo *method) {
    bool valid;void *tmpl;int timing;uint64_t t0=0,t1=0;
    if(!wl3_feature_active(&ai_los_fix) || debug_bypass)
        return direct_original(self,attacker,eval,aim,target,require_visibility,allow_movement,method);
    timing=debug_timing!=0;
    if(timing)t0=now();
    valid=direct_original(self,attacker,eval,aim,target,require_visibility,allow_movement,method);
    if(timing){t1=now();counters.ticks_original+=t1-t0;++counters.timed_calls;}
    ++counters.calls;
    tmpl=self?*(void **)((unsigned char *)self+AI_LOS_TEMPLATE):NULL;
    if(!tmpl || !attacker || !target ||
       !wl3_ai_los_needs_visibility(valid,require_visibility,allow_movement,
                                    *((unsigned char *)tmpl+AI_LOS_CAN_MOVE_AND_USE)!=0,attacker==target))
        return valid;
    ++counters.checked;
    valid=visible_fn(attacker,target,aim,true,visible_method);
    if(timing)counters.ticks_visibility+=now()-t1;
    if(!valid)++counters.rejected;
    return valid;
}

int wl3_ai_los_active(void) {return wl3_feature_active(&ai_los_fix);}
void wl3_ai_los_read(wl3_ai_los_counters *out) {
    LARGE_INTEGER f;
    if(!out)return;
    *out=counters;QueryPerformanceFrequency(&f);out->frequency=(uint64_t)f.QuadPart;
}
int wl3_ai_los_debug(int bypass,int timing,int reset) {
    if(!wl3_local_test() || !wl3_settings()->debug_hooks)return 0;
    if(bypass>=0)InterlockedExchange(&debug_bypass,bypass!=0);
    if(timing>=0)InterlockedExchange(&debug_timing,timing!=0);
    if(reset>0)memset(&counters,0,sizeof(counters));
    wl3_log("ai_los_fix LOCAL TEST diagnostics bypass=%ld timing=%ld reset=%d",debug_bypass,debug_timing,reset>0);
    return 1;
}
int wl3_ai_los_debug_state(int *bypass,int *timing) {
    if(bypass)*bypass=(int)debug_bypass;
    if(timing)*timing=(int)debug_timing;
    return wl3_ai_los_active();
}

static int post(void) {
    visible_method=wl3_method(wl3_class("","Mob"),"IsTargetVisible",3);
    visible_fn=(ai_los_visible_fn)wl3_method_pointer(visible_method);
    if(!visible_fn || (void *)visible_fn!=wl3_rva(AI_LOS_VISIBLE_RVA)) {
        wl3_log("ai_los_fix: Mob.IsTargetVisible(Targetable,Vector3,bool) not resolved at RVA 0x%X; vanilla AI kept",AI_LOS_VISIBLE_RVA);
        visible_fn=NULL;visible_method=NULL;return 0;
    }
    wl3_log("ai_los_fix ready: NPC canMoveAndUse abilities require Mob.IsTargetVisible from the evaluated square");
    return 1;
}

/* AbilityInstance$$IsDirectTargetValid RVA 0xEEF810 (mod/tools/hookgen.py --min 14 --expect 24):
 * mov [rsp+18h],rsi / push rdi / push r12 / push r13 / push r14 / push r15 (14 stolen, no
 * relative operands) / sub rsp,60h / cmp byte [rip+2CF3CC0h],0 (signature only). */
static const unsigned char direct_bytes[]={0x48,0x89,0x74,0x24,0x18,0x57,0x41,0x54,0x41,0x55,0x41,0x56,
    0x41,0x57,0x48,0x83,0xec,0x60,0x80,0x3d,0xc0,0x3c,0xcf,0x02};
static const wl3_hook ai_los_hooks[]={
    {{"AbilityInstance$$IsDirectTargetValid",0xEEF810,direct_bytes,NULL,sizeof(direct_bytes),NULL,0},
     14,(void *)direct_detour,&direct_original},
};
static const wl3_offset_check ai_los_offsets[]={
    {"","AbilityInstance","template",AI_LOS_TEMPLATE},
    {"","AbilityTemplate","canMoveAndUse",AI_LOS_CAN_MOVE_AND_USE},
};
/* Not WL3_REQUIRES_3P / DEBUG_ONLY / LOCAL_ONLY: a vanilla AI defect fixed for every player
 * count. Not in the protocol fingerprint (only 3P features are). Not mandatory: a mismatch
 * leaves vanilla bytes or a pass-through detour and logs. */
static wl3_feature ai_los_fix={"ai_los_fix",0,NULL,0,ai_los_hooks,WL3_COUNT(ai_los_hooks),
    ai_los_offsets,WL3_COUNT(ai_los_offsets),post,NULL,0,0,0};
WL3_REGISTER(ai_los_fix);
#endif
