/* ai_los_fix: pure rule table plus the actual detour driven with synthetic objects and fake
 * original/visibility functions. Never touches game code. */
#include "../src/features/ai_los_fix.c"
#include <stdio.h>
static int errors,active=1,local_test=0;
static wl3_config config={3,1,1,0};
#define ASSERT(x) do { if(!(x)) {printf("FAIL ai_los line %d: %s\n",__LINE__,#x); ++errors;} } while(0)
void wl3_log(const char *fmt,...) {(void)fmt;}
int wl3_feature_active(const wl3_feature *f) {(void)f;return active;}
int wl3_local_test(void) {return local_test;}
const wl3_config *wl3_settings(void) {return &config;}
Il2CppClass *wl3_class(const char *n,const char *c) {(void)n;(void)c;return (Il2CppClass *)(uintptr_t)0x10;}
static void *fake_method_code;
static unsigned char fake_method_storage[16];
const MethodInfo *wl3_method(Il2CppClass *c,const char *n,int a) {
    (void)c;if(strcmp(n,"IsTargetVisible") || a!=3)return NULL;
    memcpy(fake_method_storage,&fake_method_code,sizeof(fake_method_code));return (const MethodInfo *)fake_method_storage;
}
void *wl3_method_pointer(const MethodInfo *m) {void *p=NULL;if(m)memcpy(&p,m,sizeof(p));return p;}
void *wl3_rva(DWORD rva) {return (void *)(uintptr_t)(0x180000000ull+rva);}

static struct { void *self,*attacker,*target;ai_los_v3 eval,aim;bool vis,move;const MethodInfo *m;int calls;bool result; } orig;
static struct { void *attacker,*target;ai_los_v3 pos;bool corner;const MethodInfo *m;int calls;bool result; } vis;
static bool fake_original(void *self,void *attacker,ai_los_v3 eval,ai_los_v3 aim,void *target,bool v,bool mv,const MethodInfo *m) {
    orig.self=self;orig.attacker=attacker;orig.eval=eval;orig.aim=aim;orig.target=target;orig.vis=v;orig.move=mv;orig.m=m;++orig.calls;
    return orig.result;
}
static bool fake_visible(void *attacker,void *target,ai_los_v3 pos,bool corner,const MethodInfo *m) {
    vis.attacker=attacker;vis.target=target;vis.pos=pos;vis.corner=corner;vis.m=m;++vis.calls;return vis.result;
}
static unsigned char instance[0x40],tmpl[0x80],attacker_mem[16],target_mem[16];
static void set_template(void *t) {memcpy(instance+AI_LOS_TEMPLATE,&t,sizeof(t));}
static const ai_los_v3 EVAL={1.0f,2.0f,3.0f},AIM={4.0f,5.5f,6.0f};
static bool call(bool v,bool mv,void *target) {
    return direct_detour(instance,attacker_mem,EVAL,AIM,target,v,mv,(const MethodInfo *)(uintptr_t)0x77);
}
static void reset(bool original_result,bool visible_result,int can_move_and_use) {
    memset(&orig,0,sizeof(orig));memset(&vis,0,sizeof(vis));
    orig.result=original_result;vis.result=visible_result;tmpl[AI_LOS_CAN_MOVE_AND_USE]=(unsigned char)can_move_and_use;
}
static void test_rule_table(void) {
    int a,b,c,d,e,hits=0;
    for(a=0;a<2;a++)for(b=0;b<2;b++)for(c=0;c<2;c++)for(d=0;d<2;d++)for(e=0;e<2;e++) {
        int r=wl3_ai_los_needs_visibility(a,b,c,d,e);
        ASSERT(r==(a && b && !c && d && !e));hits+=r!=0;
    }
    ASSERT(hits==1);
}
static void test_detour(void) {
    bool r;
    direct_original=fake_original;visible_fn=fake_visible;visible_method=(const MethodInfo *)(uintptr_t)0x55;
    memset(instance,0,sizeof(instance));set_template(tmpl);
    /* AI call, canMoveAndUse, not visible: rejected; checked from the evaluated aim point. */
    reset(true,false,1);r=call(true,false,target_mem);
    ASSERT(!r && orig.calls==1 && vis.calls==1);
    ASSERT(orig.self==instance && orig.attacker==attacker_mem && orig.target==target_mem && orig.vis && !orig.move);
    ASSERT(orig.m==(const MethodInfo *)(uintptr_t)0x77);
    ASSERT(orig.eval.x==EVAL.x && orig.eval.y==EVAL.y && orig.eval.z==EVAL.z && orig.aim.x==AIM.x && orig.aim.y==AIM.y && orig.aim.z==AIM.z);
    ASSERT(vis.attacker==attacker_mem && vis.target==target_mem && vis.corner && vis.m==(const MethodInfo *)(uintptr_t)0x55);
    ASSERT(vis.pos.x==AIM.x && vis.pos.y==AIM.y && vis.pos.z==AIM.z);
    /* Visible from that square: valid (move-then-use and corner shots keep working). */
    reset(true,true,1);ASSERT(call(true,false,target_mem) && vis.calls==1);
    /* Vanilla already invalid: stays invalid, no extra work. */
    reset(false,true,1);ASSERT(!call(true,false,target_mem) && vis.calls==0);
    /* Player targeting UI (allowMovement=true): exact vanilla verdicts. */
    reset(true,false,1);ASSERT(call(true,true,target_mem) && vis.calls==0);
    reset(false,true,1);ASSERT(!call(true,true,target_mem) && vis.calls==0);
    /* requireVisibility=false (self/empty-spot paths): vanilla. */
    reset(true,false,1);ASSERT(call(false,false,target_mem) && vis.calls==0);
    /* Abilities without canMoveAndUse already check visibility in vanilla: untouched. */
    reset(true,false,0);ASSERT(call(true,false,target_mem) && vis.calls==0);
    reset(true,false,2);ASSERT(!call(true,false,target_mem) && vis.calls==1); /* any nonzero bool byte */
    /* Self target and null target: vanilla (vanilla also skips visibility for self). */
    reset(true,false,1);ASSERT(direct_detour(instance,attacker_mem,EVAL,AIM,attacker_mem,true,false,NULL) && vis.calls==0);
    reset(true,false,1);ASSERT(call(true,false,NULL) && vis.calls==0);
    /* Null template: vanilla. */
    set_template(NULL);reset(true,false,1);ASSERT(call(true,false,target_mem) && vis.calls==0);
    set_template(tmpl);
    /* Feature inactive (pending/failed post_init): pure pass-through. */
    active=0;reset(true,false,1);ASSERT(call(true,false,target_mem) && orig.calls==1 && vis.calls==0);active=1;
    /* Counters. */
    {wl3_ai_los_counters c;wl3_ai_los_read(&c);ASSERT(c.calls>=10 && c.checked==3 && c.rejected==2 && c.frequency>0);}
}
static void test_debug_gate(void) {
    local_test=0;ASSERT(!wl3_ai_los_debug(1,1,1));
    reset(true,false,1);ASSERT(!call(true,false,target_mem) && vis.calls==1); /* release: always enforced */
    local_test=1;config.debug_hooks=0;ASSERT(!wl3_ai_los_debug(1,-1,0));config.debug_hooks=1;
    ASSERT(wl3_ai_los_debug(1,1,1));
    reset(true,false,1);ASSERT(call(true,false,target_mem) && vis.calls==0); /* A/B bypass = vanilla */
    ASSERT(wl3_ai_los_debug(0,-1,0));
    reset(true,false,1);ASSERT(!call(true,false,target_mem) && vis.calls==1);
    {wl3_ai_los_counters c;wl3_ai_los_read(&c);ASSERT(c.timed_calls==1 && c.checked==1 && c.rejected==1);}
    ASSERT(wl3_ai_los_debug(-1,0,1));local_test=0;
}
static void test_post(void) {
    fake_method_code=wl3_rva(AI_LOS_VISIBLE_RVA);ASSERT(post()==1 && visible_fn==(ai_los_visible_fn)fake_method_code);
    fake_method_code=wl3_rva(AI_LOS_VISIBLE_RVA+0x10);ASSERT(post()==0 && visible_fn==NULL && visible_method==NULL);
}
int main(void) {
    test_rule_table();test_detour();test_debug_gate();test_post();
    if(errors) {printf("ai_los tests: %d failures\n",errors);return 1;}
    printf("PASS ai_los: rule table, detour pass-through/enforcement (aim point, corner casting), UI path vanilla, debug gate, post_init RVA check\n");
    return 0;
}
