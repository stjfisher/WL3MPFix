/* bullet_arc_fix: rule table plus the real detour driven by a fake original that reproduces
 * vanilla BulletArc.CalculateSingleArc's float math (re/out/t22_arcmath.c,
 * TargetingArc.GetThrowAngleInDegrees in re/out/t22_throwangle.c). Never touches game code. */
#include "../src/features/bullet_arc_fix.c"
#include <math.h>
#include <stdio.h>
static int errors,active=1,local_test=0;
static wl3_config config={3,1,1,0};
#define ASSERT(x) do { if(!(x)) {printf("FAIL arc_fix line %d: %s\n",__LINE__,#x); ++errors;} } while(0)
void wl3_log(const char *fmt,...) {(void)fmt;}
int wl3_feature_active(const wl3_feature *f) {(void)f;return active;}
int wl3_local_test(void) {return local_test;}
const wl3_config *wl3_settings(void) {return &config;}

static unsigned char bullet[0x100],result_obj[0x80];
static arc_v3 position;        /* the projectile's transform position (spawn point) */
static struct { int n;arc_v3 dest[4];float angle[4];const MethodInfo *m[4]; } calls;
static float throw_angle(float d,float v) {          /* TargetingArc.GetThrowAngleInDegrees */
    float a=45.0f,deg;
    if(v<0.0f){deg=fabsf(atan2f(v,d)*57.29578f);if(deg>20.0f)a=deg+25.0f;a-=v*5.0f;}
    return a<=80.0f?a:80.0f;
}
static void fake_single(void *self,const arc_v3 *dest,float angle,const MethodInfo *m) {
    arc_v3 imp=ARC_F(arc_v3,result_obj,ARC_IMPACT);float d,h,th,v,dx,dz;
    if(calls.n<4){calls.dest[calls.n]=*dest;calls.angle[calls.n]=angle;calls.m[calls.n]=m;}
    ++calls.n;
    if(!self)return;                                   /* vanilla would raise an NRE */
    ARC_F(arc_v3,self,ARC_START)=position;
    dx=dest->x-position.x;dz=dest->z-position.z;d=sqrtf(dx*dx+dz*dz);h=position.y-dest->y;
    if(angle<0.0f || (h<0.0f && angle<=45.0f))angle=throw_angle(d,h);
    th=angle*0.017453292f;
    v=sqrtf((d*d*9.8f)/(sinf(th+th)*d+(h+h)*cosf(th)*cosf(th)));
    ARC_F(float,self,ARC_HV)=v*cosf(th);ARC_F(float,self,ARC_VV)=sinf(th)*v;
    dx=imp.x-position.x;dz=imp.z-position.z;
    ARC_F(float,self,ARC_TIME)=sqrtf(dx*dx+dz*dz)/ARC_F(float,self,ARC_HV);
}
static void setup(arc_v3 start,arc_v3 impact,int bounce,arc_v3 bounce_pos) {
    void *r=result_obj;
    memset(bullet,0,sizeof(bullet));memset(result_obj,0,sizeof(result_obj));memset(&calls,0,sizeof(calls));
    position=start;ARC_F(arc_v3,result_obj,ARC_IMPACT)=impact;memcpy(bullet+ARC_RESULT,&r,sizeof(r));
    ARC_F(bool,bullet,ARC_BOUNCE)=bounce!=0;ARC_F(arc_v3,bullet,ARC_BOUNCE_POS)=bounce_pos;
}
static float t(void) {return ARC_F(float,bullet,ARC_TIME);}
static int eq(arc_v3 a,arc_v3 b) {return a.x==b.x && a.y==b.y && a.z==b.z;}
static const MethodInfo *const M=(const MethodInfo *)(uintptr_t)0x99;

static void test_rule(void) {
    volatile float zero=0.0f;
    ASSERT(!wl3_arc_needs_fix(0.0f) && !wl3_arc_needs_fix(1.3f) && !wl3_arc_needs_fix(WL3_ARC_MAX_FLIGHT));
    ASSERT(wl3_arc_needs_fix(zero/zero) && wl3_arc_needs_fix(1.0f/zero) && wl3_arc_needs_fix(-1.0f/zero));
    ASSERT(wl3_arc_needs_fix(-0.5f) && wl3_arc_needs_fix(WL3_ARC_MAX_FLIGHT*1.001f) && wl3_arc_needs_fix(1e30f));
}
static void test_detour(void) {
    arc_v3 o={0,0,0},imp={5,0,0},bp={0.01f,1.5f,0},none={0,0,0};
    single_original=fake_single;memset(&counters,0,sizeof(counters));
    /* 1. ordinary lobbed shot (spawn 1 m above the floor target, vanilla angle 0): untouched */
    {arc_v3 s={0,1,0};setup(s,imp,0,none);single_detour(bullet,&imp,0.0f,M);
     ASSERT(calls.n==1 && calls.m[0]==M && !wl3_arc_needs_fix(t()) && t()>0.0f);}
    /* 2. first leg to a bounce point straight above the mouth (W2 geometry class): vanilla NaN;
     *    re-aimed at the impact point with the vanilla angle, bounce cleared */
    setup(o,imp,1,bp);single_detour(bullet,&bp,0.0f,M);
    ASSERT(calls.n==2 && calls.angle[1]==-1.0f && eq(calls.dest[1],imp) && calls.m[1]==M);
    ASSERT(!ARC_F(bool,bullet,ARC_BOUNCE) && !wl3_arc_needs_fix(t()) && t()>0.5f && t()<2.0f);
    ASSERT(counters.bad==1 && counters.direct==1 && counters.steep==0 && counters.immediate==0);
    /* 3. steep target with a too-shallow given angle and no bounce: steepest vanilla angle */
    {arc_v3 hi={2,3,0};setup(o,hi,0,none);single_detour(bullet,&hi,50.0f,M);
     ASSERT(calls.n==2 && calls.angle[1]==WL3_ARC_STEEP_ANGLE && eq(calls.dest[1],hi));
     ASSERT(!wl3_arc_needs_fix(t()) && counters.steep==1);}
    /* 4. destination exactly overhead (second leg, bounce already false): nothing finite exists;
     *    lands on the next update */
    {arc_v3 up={0,1.5f,0};setup(o,up,0,none);single_detour(bullet,&up,-1.0f,M);
     ASSERT(calls.n==2 && t()==0.0f && ARC_F(float,bullet,ARC_HV)==0.0f && ARC_F(float,bullet,ARC_VV)==0.0f);
     ASSERT(counters.immediate==1);}
    /* 5. finite but astronomically long flight (bounce point 0.1 mm away): re-aimed */
    {arc_v3 b={0.0001f,-1,0},i2={5,-1,0};setup(o,i2,1,b);single_detour(bullet,&b,0.0f,M);
     ASSERT(calls.n==2 && eq(calls.dest[1],i2) && !wl3_arc_needs_fix(t()) && counters.direct==2);}
    /* 6. bounce flag set but called with a different destination (Update's second leg): no re-aim */
    {arc_v3 up={0,1.5f,0},other={3,0,3};setup(o,up,1,other);single_detour(bullet,&up,-1.0f,M);
     ASSERT(calls.n==2 && calls.angle[1]==WL3_ARC_STEEP_ANGLE && ARC_F(bool,bullet,ARC_BOUNCE) && t()==0.0f);}
    /* 7. no AttackResult: no re-aim, still lands */
    {arc_v3 up={0,1.5f,0};setup(o,up,1,up);memset(bullet+ARC_RESULT,0,sizeof(void *));
     single_detour(bullet,&up,0.0f,M);ASSERT(calls.n==2 && t()==0.0f);}
    ASSERT(counters.bad==6 && counters.calls==7);
    /* 8. inactive / null self: exactly one vanilla call, result untouched (NaN stays) */
    active=0;setup(o,imp,1,bp);single_detour(bullet,&bp,0.0f,M);ASSERT(calls.n==1 && wl3_arc_needs_fix(t()));active=1;
    setup(o,imp,1,bp);single_detour(NULL,&bp,0.0f,M);ASSERT(calls.n==1);
}
static void test_debug_gate(void) {
    arc_v3 o={0,0,0},imp={5,0,0},bp={0.01f,1.5f,0};
    local_test=0;ASSERT(!wl3_arc_fix_debug(1,1) && !wl3_arc_fix_bypassed());
    local_test=1;config.debug_hooks=0;ASSERT(!wl3_arc_fix_debug(1,-1));config.debug_hooks=1;
    ASSERT(wl3_arc_fix_debug(1,1) && wl3_arc_fix_bypassed());
    setup(o,imp,1,bp);single_detour(bullet,&bp,0.0f,M);ASSERT(calls.n==1 && wl3_arc_needs_fix(t())); /* vanilla */
    ASSERT(wl3_arc_fix_debug(0,-1));
    setup(o,imp,1,bp);single_detour(bullet,&bp,0.0f,M);ASSERT(calls.n==2 && !wl3_arc_needs_fix(t()));
    {wl3_arc_counters c;wl3_arc_fix_read(&c);ASSERT(c.calls==1 && c.bad==1 && c.direct==1);}
    local_test=0;
    ASSERT(post()==1 && wl3_arc_fix_active());
}
int main(void) {
    test_rule();test_detour();test_debug_gate();
    if(errors){printf("arc_fix tests: %d failures\n",errors);return 1;}
    printf("PASS arc_fix: finite-flight rule, vanilla math NaN/inf/huge cases repaired (impact re-aim, steep angle, immediate), normal arcs and inactive/bypass untouched, debug gate\n");
    return 0;
}
