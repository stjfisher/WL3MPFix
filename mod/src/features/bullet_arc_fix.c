/* bullet_arc_fix (t22-wall-spit fix round 2): a lobbed projectile whose vanilla arc has no
 * finite flight time is made to land, so the enemy turn cannot freeze.
 *
 * Root cause (agents/t22-wall-spit/REPORT.md "Fix round 2"; re/out/t22_arcmath.c,
 * t22_bulletlife.c, t22_attackaction.c): BulletArc.Start (RVA 0xFE2E90) puts the projectile at
 * the attacker's mainHandMount and, when TargetingArc.GetBouncePosition finds an obstacle,
 * aims the first leg at that bounce point. BulletArc.CalculateSingleArc (RVA 0xFE2700) then
 * computes   v = sqrt(d^2 * 9.8 / (sin(2a)*d + 2*h*cos(a)^2)),   hv = v*cos(a),
 *            timeToDestination = |impact - position|_horizontal / hv
 * (d = horizontal distance to the destination, h = start.y - destination.y, a = throw angle,
 * at most 80 degrees). When the destination is (almost) straight above the spawn point, e.g.
 * a cubicle wall right at the shooter's mouth, the sqrt argument is negative or 0/0 and
 * timeToDestination becomes NaN (or +inf / astronomically large when hv -> 0).
 * BulletArc.Update (RVA 0xFE32B0) impacts only when timeToDestination <= elapsed*1.25, which
 * is never true for NaN, so the bullet stays registered forever:
 * Mob.HasBulletsOrVfxInAir (0x822750) stays true, AIAction_Attack.IsComplete (0xEB1290) stays
 * false, the NPC never ends its turn and combat is soft-locked. Live proof: run
 * 20261010-154237-913326 W2, host Razorback BulletArc "toDest":-nan(ind) for minutes.
 *
 * Fix: hook CalculateSingleArc's entry. Every call first runs the unmodified original. Only if
 * the resulting timeToDestination fails wl3_arc_needs_fix's finite-time test:
 *   1. a first leg aimed at a bounce point is re-aimed straight at AttackResult.impactPosition
 *      (bounce cleared, angle -1 = vanilla GetThrowAngleInDegrees), i.e. the arc BulletArc.Start
 *      uses when there is no obstacle;
 *   2. else/still bad: the same destination with the steepest vanilla angle (80 degrees);
 *   3. else: zero velocities and timeToDestination 0, so the next Update calls Bullet.Impact.
 * Damage, hit/miss and status effects come from the precomputed AttackResult in every case;
 * only the flight of an otherwise never-landing projectile changes. Each peer computes its own
 * arc (spawn pose differs per peer), so the fix runs on host and guests alike. No wire or
 * protocol change; not WL3_REQUIRES_3P (vanilla defect, MaxPlayers=2 gets it too). */
#include "../core/framework.h"
#include "../core/il2cpp.h"
#include "../core/early.h"
#include "bullet_arc_api.h"
#include <math.h>
#include <stdbool.h>
#include <string.h>

int wl3_arc_needs_fix(float t) {
    /* NaN fails both comparisons; +inf and huge values fail the cap. */
    return !(t >= 0.0f && t <= WL3_ARC_MAX_FLIGHT);
}

#ifndef WL3_ARC_LOGIC_ONLY
typedef struct { float x,y,z; } arc_v3;
typedef void (*arc_single_fn)(void *,const arc_v3 *,float,const MethodInfo *);
/* dump.cs TypeDefIndex 13780 (Bullet) / 13781 (BulletArc) / 13775 (AttackResult) */
#define ARC_RESULT 0x38u        /* Bullet.result */
#define ARC_BOUNCE 0xC0u        /* BulletArc.bounce */
#define ARC_BOUNCE_POS 0xC4u    /* BulletArc.bouncePosition */
#define ARC_TIME 0xE0u          /* BulletArc.timeToDestination */
#define ARC_HV 0xE4u            /* BulletArc.horizontalVelocity */
#define ARC_VV 0xE8u            /* BulletArc.verticalVelocity */
#define ARC_START 0xECu         /* BulletArc.startingPosition */
#define ARC_IMPACT 0x34u        /* AttackResult.impactPosition */
#define ARC_F(t,p,o) (*(t *)((unsigned char *)(p)+(o)))

static wl3_feature bullet_arc_fix;
static arc_single_fn single_original;
static wl3_arc_counters counters;   /* main thread only (Unity Start/Update) */
static volatile LONG debug_bypass;

static bool same(const arc_v3 *a,const arc_v3 *b) {return a->x==b->x && a->y==b->y && a->z==b->z;}
static void single_detour(void *self,const arc_v3 *destination,float angle,const MethodInfo *method) {
    arc_v3 dest,impact,start;void *result;float t0;int step=0;
    single_original(self,destination,angle,method);
    if(!self || !destination || !wl3_feature_active(&bullet_arc_fix) || debug_bypass)return;
    ++counters.calls;
    t0=ARC_F(float,self,ARC_TIME);
    if(!wl3_arc_needs_fix(t0))return;
    ++counters.bad;
    dest=*destination;start=ARC_F(arc_v3,self,ARC_START);
    result=ARC_F(void *,self,ARC_RESULT);
    impact=result?ARC_F(arc_v3,result,ARC_IMPACT):dest;
    /* 1. first leg toward a bounce point: aim straight at the impact point instead */
    if(result && ARC_F(bool,self,ARC_BOUNCE) && same(&dest,&ARC_F(arc_v3,self,ARC_BOUNCE_POS)) && !same(&dest,&impact)) {
        ARC_F(bool,self,ARC_BOUNCE)=false;dest=impact;
        single_original(self,&dest,-1.0f,method);
        if(!wl3_arc_needs_fix(ARC_F(float,self,ARC_TIME))){step=1;++counters.direct;}
    }
    /* 2. steepest vanilla throw angle toward the (possibly re-aimed) destination */
    if(!step) {
        single_original(self,&dest,WL3_ARC_STEEP_ANGLE,method);
        if(!wl3_arc_needs_fix(ARC_F(float,self,ARC_TIME))){step=2;++counters.steep;}
    }
    /* 3. land on the next BulletArc.Update (its first test is timeToDestination <= elapsed) */
    if(!step) {
        ARC_F(float,self,ARC_HV)=0.0f;ARC_F(float,self,ARC_VV)=0.0f;ARC_F(float,self,ARC_TIME)=0.0f;
        step=3;++counters.immediate;
    }
    if(counters.bad<=32 || (counters.bad&(counters.bad-1))==0)
        wl3_log("bullet_arc_fix #%llu: arc had no finite flight time (t=%g) from (%.2f,%.2f,%.2f) to (%.2f,%.2f,%.2f) angle=%.1f "
                "impact=(%.2f,%.2f,%.2f) -> %s t=%g",(unsigned long long)counters.bad,(double)t0,(double)start.x,(double)start.y,
                (double)start.z,(double)destination->x,(double)destination->y,(double)destination->z,(double)angle,
                (double)impact.x,(double)impact.y,(double)impact.z,
                step==1?"aimed at impact point":step==2?"steepest angle":"impact next update",(double)ARC_F(float,self,ARC_TIME));
}

int wl3_arc_fix_active(void) {return wl3_feature_active(&bullet_arc_fix);}
void wl3_arc_fix_read(wl3_arc_counters *out) {if(out)*out=counters;}
int wl3_arc_fix_debug(int bypass,int reset) {
    if(!wl3_local_test() || !wl3_settings()->debug_hooks)return 0;
    if(bypass>=0)InterlockedExchange(&debug_bypass,bypass!=0);
    if(reset>0)memset(&counters,0,sizeof(counters));
    wl3_log("bullet_arc_fix LOCAL TEST diagnostics bypass=%ld reset=%d",debug_bypass,reset>0);
    return 1;
}
int wl3_arc_fix_bypassed(void) {return (int)debug_bypass;}

static int post(void) {
    wl3_log("bullet_arc_fix ready: lobbed projectiles without a finite flight time are made to land");
    return 1;
}

/* BulletArc$$CalculateSingleArc RVA 0xFE2700 (re/disasm.py 180fe2700):
 *   mov rax,rsp / mov [rax+10h],rbx / mov [rax+18h],rdi / push rbp / lea rbp,[rax-5Fh]
 *   (16 stolen, no relative operands) / sub rsp,0B0h / cmp byte [rip+2C017F7h],0 (signature
 *   only; the 30-byte signature occurs once in re/GameAssembly.dll, the first 16 bytes 5x). */
static const unsigned char single_bytes[]={0x48,0x8b,0xc4,0x48,0x89,0x58,0x10,0x48,0x89,0x78,0x18,0x55,
    0x48,0x8d,0x68,0xa1,0x48,0x81,0xec,0xb0,0x00,0x00,0x00,0x80,0x3d,0xf7,0x17,0xc0,0x02,0x00};
static const wl3_hook arc_hooks[]={
    {{"BulletArc$$CalculateSingleArc",0xFE2700,single_bytes,NULL,sizeof(single_bytes),NULL,0},
     16,(void *)single_detour,&single_original},
};
static const wl3_offset_check arc_offsets[]={
    {"","Bullet","result",ARC_RESULT},
    {"","BulletArc","bounce",ARC_BOUNCE},
    {"","BulletArc","bouncePosition",ARC_BOUNCE_POS},
    {"","BulletArc","timeToDestination",ARC_TIME},
    {"","BulletArc","horizontalVelocity",ARC_HV},
    {"","BulletArc","verticalVelocity",ARC_VV},
    {"","BulletArc","startingPosition",ARC_START},
    {"","AttackResult","impactPosition",ARC_IMPACT},
};
/* Not WL3_REQUIRES_3P / DEBUG_ONLY / LOCAL_ONLY: a vanilla soft-lock fixed for every player
 * count. Not in the protocol fingerprint (only 3P features are). Not mandatory: a byte or
 * offset mismatch leaves the vanilla function untouched and logs. */
static wl3_feature bullet_arc_fix={"bullet_arc_fix",0,NULL,0,arc_hooks,WL3_COUNT(arc_hooks),
    arc_offsets,WL3_COUNT(arc_offsets),post,NULL,0,0,0};
WL3_REGISTER(bullet_arc_fix);
#endif
