/* statusfx_fix (t33-statusfx): a deferred status-effect application on a mob that was destroyed
 * before it fired no longer re-throws a NullReferenceException on the host every frame.
 *
 * Field evidence: the host's Player.log of a three-player field test (rc6) logs
 * 10,704 x  NullReferenceException at StatusEffects.ApplyDesignStatusEffects ()
 *   <- Mob.ApplyExistingStatusEffects () <- ThreadStart.Invoke <- LifeCycleManager.LateUpdate ()
 * in two bursts: one from the Downtown -> World Map load right after Lucia Wesson's scripted
 * leave-party conversation, and one from the Ranger HQ -> Downtown load, until the session ended.
 * Root cause (agents/t33-statusfx/REPORT.md; re/out/t33_statusfx1.c, t33_lcm.c, t33_destroy.c):
 *  - Mob.OnStartClient (RVA 0x82B340) queues new Action(this.ApplyExistingStatusEffects) with
 *    LifeCycleManager.CallAfterRealTimeSeconds(action, 1 s, false, true) (VA 0x18082B58D).
 *  - If the mob is destroyed within that second, StatusEffects.OnDestroy (0x106CC50) clears
 *    StatusEffects.mob and Mob.OnDestroy (0x82A460) clears statusEffectsStacks, but
 *    Mob.designEffectsToApply (serialized array, non-null even when empty) is kept.
 *  - Mob.ApplyExistingStatusEffects (0x8116E0) on the server then calls
 *    StatusEffects.ApplyDesignStatusEffects (0x1068020), whose loop starts with
 *    "this.mob.designEffectsToApply" and raises an NRE when StatusEffects.mob is null, before the
 *    caller can clear designEffectsToApply.
 *  - LifeCycleManager.LateUpdate (0x2870300) RemoveAt()s a WaitForRealSeconds entry only after
 *    Action.Invoke returns, so the throwing entry stays due and is re-invoked every frame (and
 *    every older entry below it in the list is never reached) until TransitionManager.TearDownSystems
 *    calls LifeCycleManager.Reset at the next scene change.
 *
 * Fix: hook Mob.ApplyExistingStatusEffects' entry. When the server runs it for a mob whose
 * StatusEffects component exists but has had its back-reference cleared by OnDestroy, and either
 * the design step is still pending (vanilla would certainly throw) or the mob's native object is
 * already destroyed, the call is dropped (nothing is applied to a destroyed mob) and returns
 * normally, so LateUpdate removes the entry. Every other call runs the unmodified original. No managed field is written, nothing is
 * sent on the wire, nothing is saved. Vanilla defect: active for every player count, not in the
 * protocol fingerprint. A byte/offset/metadata mismatch leaves the game untouched and logs. */
#include "../core/framework.h"
#include "../core/il2cpp.h"
#include "../core/early.h"
#include "statusfx_api.h"
#include <stdbool.h>
#include <string.h>

int wl3_statusfx_should_drop(int is_server,const void *status_effects,const void *status_effects_mob,
                             const void *design_effects,int native_alive) {
    return is_server && status_effects && !status_effects_mob && (design_effects || !native_alive);
}

#ifndef WL3_STATUSFX_LOGIC_ONLY
/* dump.cs TypeDefIndex 13827 (Mob), 13957 (Targetable), 13955 (StatusEffects); il2cpp.h
 * UnityEngine_Object_Fields. Checked at install by sfx_offsets. */
#define SFX_OBJ_CACHED 0x10u   /* UnityEngine.Object.m_CachedPtr (0 once the native object is destroyed) */
#define SFX_TGT_UID 0x58u      /* Targetable.uniqueId */
#define SFX_MOB_STATUS 0xF8u   /* Mob.statusEffects */
#define SFX_MOB_FACTION 0x164u /* Mob.faction */
#define SFX_MOB_DESIGN 0x1D0u  /* Mob.designEffectsToApply */
#define SFX_MOB_SPAWNED 0x218u /* Mob.timeSpawnedAt */
#define SFX_SE_MOB 0x30u       /* StatusEffects.mob */
#define SFX_NPC_SPAWNER 0x370u /* Npc.uniqueSpawnerId (log only) */
#define SFX_NPC_COMPANION 0x494u /* Npc.companion (log only) */
#define SFX_F(t,p,o) (*(t *)((unsigned char *)(p)+(o)))

typedef void (*sfx_apply_fn)(void *,const MethodInfo *);
typedef bool (*sfx_server_fn)(const MethodInfo *);
static wl3_feature statusfx_fix;
static sfx_apply_fn apply_original;
static sfx_server_fn is_server;            /* NetworkUtils.get_IsServer, resolved in post */
static void *(*object_class)(void *);
static const char *(*class_name)(void *);
static int (*string_length)(void *);
static const wchar_t *(*string_chars)(void *);
static bool (*is_subclass)(void *,void *,bool);
static void *npc_class;
static wl3_statusfx_counters counters;     /* main thread only (LifeCycleManager.LateUpdate, Hazard) */
static volatile LONG debug_bypass;

static void utf8(void *s,char *out,size_t n) {
    int len;out[0]=0;
    if(s && string_length && string_chars && (len=string_length(s))>0 && len<4096) {
        int k=WideCharToMultiByte(CP_UTF8,0,string_chars(s),len,out,(int)n-1,NULL,NULL);
        out[k>0?k:0]=0;
    }
}
/* Log-only identification; every pointer read is managed memory of the (destroyed) wrapper. */
static void describe(void *mob,char *uid,size_t n,const char **klass,char *spawner,size_t sn,int *companion) {
    void *k=object_class?object_class(mob):NULL;
    *klass="?";spawner[0]=0;*companion=-1;
    if(k && class_name && class_name(k))*klass=class_name(k);
    utf8(SFX_F(void *,mob,SFX_TGT_UID),uid,n);
    if(k && npc_class && is_subclass && is_subclass(k,npc_class,false)) {
        utf8(SFX_F(void *,mob,SFX_NPC_SPAWNER),spawner,sn);*companion=SFX_F(int,mob,SFX_NPC_COMPANION);
    }
}

static void apply_detour(void *mob,const MethodInfo *method) {
    void *status,*design;int alive;
    if(mob && is_server && wl3_feature_active(&statusfx_fix) && !debug_bypass) {
        ++counters.calls;
        status=SFX_F(void *,mob,SFX_MOB_STATUS);
        design=SFX_F(void *,mob,SFX_MOB_DESIGN);
        alive=SFX_F(void *,mob,SFX_OBJ_CACHED)!=NULL;
        /* cheap field tests first; NetworkUtils.get_IsServer only when the back-reference is gone */
        if(status && !SFX_F(void *,status,SFX_SE_MOB) &&
           wl3_statusfx_should_drop(is_server(NULL),status,SFX_F(void *,status,SFX_SE_MOB),design,alive)) {
            ++counters.dropped;if(alive)++counters.dropped_alive;
            if(counters.dropped<=16 || (counters.dropped&(counters.dropped-1))==0) {
                char uid[160],spawner[160];const char *klass;int companion;
                describe(mob,uid,sizeof(uid),&klass,spawner,sizeof(spawner),&companion);
                wl3_log("statusfx_fix #%llu: dropped the deferred Mob.ApplyExistingStatusEffects of a destroyed-StatusEffects %s "
                        "uid=\"%s\" spawner=\"%s\" companion=%d faction=%d spawnedAt=%.2f native=%s designEffects=%s "
                        "(vanilla: NRE every frame)",(unsigned long long)counters.dropped,klass,uid,spawner,companion,
                        SFX_F(int,mob,SFX_MOB_FACTION),(double)SFX_F(float,mob,SFX_MOB_SPAWNED),alive?"alive":"destroyed",
                        design?"pending":"null");
            }
            return;
        }
    }
    apply_original(mob,method);
}

int wl3_statusfx_active(void) {return wl3_feature_active(&statusfx_fix);}
void wl3_statusfx_read(wl3_statusfx_counters *out) {if(out)*out=counters;}
int wl3_statusfx_debug(int bypass,int reset) {
    if(!wl3_local_test() || !wl3_settings()->debug_hooks)return 0;
    if(bypass>=0)InterlockedExchange(&debug_bypass,bypass!=0);
    if(reset>0)memset(&counters,0,sizeof(counters));
    wl3_log("statusfx_fix LOCAL TEST diagnostics bypass=%ld reset=%d",debug_bypass,reset>0);
    return 1;
}
int wl3_statusfx_bypassed(void) {return (int)debug_bypass;}

static int post(void) {
    Il2CppClass *utils=wl3_class("","NetworkUtils");
    const MethodInfo *m=utils?wl3_method(utils,"get_IsServer",0):NULL;
    void *p=m?wl3_method_pointer(m):NULL;
    /* The exact getter the original calls (re/disasm.py 1808116e0: call 0x180947750). */
    if(!p || p!=wl3_rva(0x947750)) {wl3_log("statusfx_fix: NetworkUtils.get_IsServer not at RVA 0x947750 (%p); inactive",p);return 0;}
    is_server=(sfx_server_fn)p;
    object_class=(void *(*)(void *))wl3_il2cpp_export("il2cpp_object_get_class");
    class_name=(const char *(*)(void *))wl3_il2cpp_export("il2cpp_class_get_name");
    string_length=(int (*)(void *))wl3_il2cpp_export("il2cpp_string_length");
    string_chars=(const wchar_t *(*)(void *))wl3_il2cpp_export("il2cpp_string_chars");
    is_subclass=(bool (*)(void *,void *,bool))wl3_il2cpp_export("il2cpp_class_is_subclass_of");
    npc_class=wl3_class("","Npc");
    wl3_log("statusfx_fix ready: deferred status effects of destroyed mobs are dropped instead of throwing every frame");
    return 1;
}

/* Mob$$ApplyExistingStatusEffects RVA 0x8116E0, one alias (mod/tools/hookgen.py):
 *   40 53 push rbx / 48 83 ec 20 sub rsp,20h   (6 stolen, no relative operands)
 *   80 3d 56 57 37 03 00 cmp byte [rip+3375756h],0 / 48 8b d9 mov rbx,rcx / 75 12 jne
 *   8b 0d bc 94 cc 02 mov ecx,[rip+2CC94BCh] / e8 f3 f9 ad ff call 0x1802F10F0 / c6 05 3f ...
 * (signature only; exact 32 bytes). Callers: the Action built in Mob.OnStartClient (delegate
 * method pointer = this entry) and Hazard.Enter_Server (direct call, VA 0x180FD57DD). */
static const unsigned char apply_bytes[]={0x40,0x53,0x48,0x83,0xec,0x20,0x80,0x3d,0x56,0x57,0x37,0x03,0x00,0x48,0x8b,0xd9,
    0x75,0x12,0x8b,0x0d,0xbc,0x94,0xcc,0x02,0xe8,0xf3,0xf9,0xad,0xff,0xc6,0x05,0x3f};
static const wl3_hook sfx_hooks[]={
    {{"Mob$$ApplyExistingStatusEffects",0x8116E0,apply_bytes,NULL,sizeof(apply_bytes),NULL,0},
     6,(void *)apply_detour,&apply_original},
};
static const wl3_offset_check sfx_offsets[]={
    {"UnityEngine","Object","m_CachedPtr",SFX_OBJ_CACHED},
    {"","Targetable","uniqueId",SFX_TGT_UID},
    {"","Mob","statusEffects",SFX_MOB_STATUS},
    {"","Mob","faction",SFX_MOB_FACTION},
    {"","Mob","designEffectsToApply",SFX_MOB_DESIGN},
    {"","Mob","timeSpawnedAt",SFX_MOB_SPAWNED},
    {"","StatusEffects","mob",SFX_SE_MOB},
    {"","Npc","uniqueSpawnerId",SFX_NPC_SPAWNER},
    {"","Npc","companion",SFX_NPC_COMPANION},
};
/* Not WL3_REQUIRES_3P / DEBUG_ONLY / LOCAL_ONLY / MANDATORY: a vanilla host hot loop fixed for
 * every player count; a mismatch leaves vanilla untouched. */
static wl3_feature statusfx_fix={"statusfx_fix",0,NULL,0,sfx_hooks,WL3_COUNT(sfx_hooks),
    sfx_offsets,WL3_COUNT(sfx_offsets),post,NULL,0,0,0};
WL3_REGISTER(statusfx_fix);
#endif
