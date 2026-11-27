/* statusfx_fix: rule table plus the real detour driven by a fake original that reproduces vanilla
 * Mob.ApplyExistingStatusEffects / StatusEffects.ApplyDesignStatusEffects (re/out/t33_statusfx1.c)
 * and a fake LifeCycleManager.LateUpdate real-time loop (re/out/t33_lcm.c lines 472-549):
 * an entry is RemoveAt()-ed only after its Action returns. Never touches game code. */
#include "../src/features/statusfx_fix.c"
#include <stdio.h>
static int errors,active=1,local_test=0,server=1;
static wl3_config config={3,1,1,0};
#define ASSERT(x) do { if(!(x)) {printf("FAIL statusfx line %d: %s\n",__LINE__,#x); ++errors;} } while(0)
void wl3_log(const char *fmt,...) {(void)fmt;}
int wl3_feature_active(const wl3_feature *f) {(void)f;return active;}
int wl3_local_test(void) {return local_test;}
const wl3_config *wl3_settings(void) {return &config;}

static bool fake_server(const MethodInfo *m) {(void)m;return server!=0;}

/* Fake objects: byte arrays laid out at the real field offsets. */
static unsigned char mob[0x240],status[0x60],design[0x20],data_mob[0x240];
static struct { int calls,threw,applied,loaded; } vanilla;
static int is_pc=1;
/* Vanilla Mob.ApplyExistingStatusEffects (decompile lines 5-58) with the NRE modelled as a return
 * code: 1 = raised NullReferenceException, 0 = returned normally. */
static int vanilla_apply(void *self) {
    void *se;
    ++vanilla.calls;
    if(!server)return 0;
    se=SFX_F(void *,self,SFX_MOB_STATUS);
    if(!is_pc){if(!se){++vanilla.threw;return 1;}++vanilla.loaded;}
    if(server && SFX_F(void *,self,SFX_MOB_DESIGN)) {
        if(!se){++vanilla.threw;return 1;}
        /* StatusEffects.ApplyDesignStatusEffects: while(this.mob != null && mob.designEffectsToApply != null) */
        if(!SFX_F(void *,se,SFX_SE_MOB)){++vanilla.threw;return 1;}
        ++vanilla.applied;
        SFX_F(void *,self,SFX_MOB_DESIGN)=NULL;
    }
    return 0;
}
static int last_threw;
static void fake_original(void *self,const MethodInfo *m) {(void)m;last_threw=vanilla_apply(self);}

/* LifeCycleManager.LateUpdate WaitForRealSeconds loop for one entry: returns the number of frames
 * the entry stayed queued (cap = frames). */
static int frames_until_removed(int frames) {
    int f;
    for(f=0;f<frames;++f){last_threw=0;apply_detour(mob,NULL);if(!last_threw)return f+1;}
    return frames;
}

static void reset(int alive_native,int destroyed_status,int with_design) {
    memset(mob,0,sizeof(mob));memset(status,0,sizeof(status));memset(&vanilla,0,sizeof(vanilla));
    SFX_F(void *,mob,SFX_MOB_STATUS)=status;
    SFX_F(void *,status,SFX_SE_MOB)=destroyed_status?NULL:(void *)mob;
    SFX_F(void *,mob,SFX_MOB_DESIGN)=with_design?(void *)design:NULL;
    SFX_F(void *,mob,SFX_OBJ_CACHED)=alive_native?(void *)data_mob:NULL;
    SFX_F(int,mob,SFX_MOB_FACTION)=1;
    memset(&counters,0,sizeof(counters));
}

static void test_rule(void) {
    int s=1;void *se=&s,*m=&s,*d=&s;int a,dd;
    ASSERT(wl3_statusfx_should_drop(1,se,NULL,d,0));      /* the field state: destroyed, design pending */
    ASSERT(wl3_statusfx_should_drop(1,se,NULL,NULL,0));   /* destroyed, nothing pending: nothing to apply */
    ASSERT(wl3_statusfx_should_drop(1,se,NULL,d,1));      /* back-reference gone, design pending: vanilla NRE */
    ASSERT(!wl3_statusfx_should_drop(1,se,NULL,NULL,1));  /* live, nothing pending: vanilla */
    for(a=0;a<2;++a)for(dd=0;dd<2;++dd) {
        ASSERT(!wl3_statusfx_should_drop(1,se,m,dd?d:NULL,a));   /* intact component: always vanilla */
        ASSERT(!wl3_statusfx_should_drop(0,se,NULL,dd?d:NULL,a)); /* client: vanilla returns at once */
        ASSERT(!wl3_statusfx_should_drop(1,NULL,NULL,dd?d:NULL,a)); /* no component: left to vanilla */
    }
}

static void test_detour(void) {
    apply_original=fake_original;is_server=fake_server;
    /* 1. live PC, first deferred call: unchanged, design effects applied once */
    reset(1,0,1);server=1;is_pc=1;
    ASSERT(frames_until_removed(5)==1 && vanilla.calls==1 && vanilla.applied==1 && !vanilla.threw);
    ASSERT(counters.calls==1 && counters.dropped==0 && SFX_F(void *,mob,SFX_MOB_DESIGN)==NULL);
    /* 2. the field bug, vanilla (bypass): destroyed PC with pending design array throws every frame */
    reset(0,1,1);debug_bypass=1;
    ASSERT(frames_until_removed(600)==600 && vanilla.threw==600);
    /* 3. same state with the fix: dropped, the entry is removed on the first frame, nothing applied */
    reset(0,1,1);debug_bypass=0;
    ASSERT(frames_until_removed(600)==1 && vanilla.calls==0 && counters.dropped==1 && counters.dropped_alive==0);
    ASSERT(SFX_F(void *,mob,SFX_MOB_DESIGN)==design);  /* no managed field is written */
    /* 4. destroyed NPC (non-PC path would also run ApplyLoadedStatusEffectData): dropped too */
    reset(0,1,1);is_pc=0;
    ASSERT(frames_until_removed(10)==1 && vanilla.calls==0 && vanilla.loaded==0 && counters.dropped==1);
    /* 5. live NPC: unchanged (loaded data then design effects) */
    reset(1,0,1);is_pc=0;
    ASSERT(frames_until_removed(10)==1 && vanilla.loaded==1 && vanilla.applied==1 && counters.dropped==0);
    /* 6. client: never dropped, vanilla returns at its own IsServer check */
    reset(0,1,1);is_pc=1;server=0;
    ASSERT(frames_until_removed(10)==1 && vanilla.calls==1 && !vanilla.threw && counters.dropped==0);
    server=1;
    /* 7. feature inactive (offset/byte/metadata failure): pure vanilla */
    reset(0,1,1);active=0;
    ASSERT(frames_until_removed(50)==50 && vanilla.threw==50 && counters.calls==0);
    active=1;
    /* 8. post_init not run yet (is_server unresolved): pure vanilla */
    reset(0,1,1);is_server=NULL;
    ASSERT(frames_until_removed(3)==3 && vanilla.threw==3);
    is_server=fake_server;
    /* 9. destroyed mob whose design step already ran (designEffectsToApply null): dropped, which
     *    equals vanilla for a PC (nothing to do) */
    reset(0,1,0);is_pc=1;
    ASSERT(frames_until_removed(3)==1 && vanilla.calls==0 && counters.dropped==1);
    /* 10. native object alive but back-reference cleared, design pending: vanilla would loop; dropped */
    reset(1,1,1);is_pc=1;
    ASSERT(frames_until_removed(5)==1 && vanilla.calls==0 && counters.dropped==1 && counters.dropped_alive==1);
    /* 11. native object alive, back-reference cleared, nothing pending: vanilla (no throw for a PC) */
    reset(1,1,0);is_pc=1;
    ASSERT(frames_until_removed(5)==1 && vanilla.calls==1 && !vanilla.threw && counters.dropped==0);
}

/* post_init: the getter must be the exact one the original calls (RVA 0x947750). */
static unsigned char image[0x1000000];
static int class_ok=1;
Il2CppClass *wl3_class(const char *ns,const char *name) {(void)ns;return class_ok && !strcmp(name,"NetworkUtils")?(Il2CppClass *)image:NULL;}
const MethodInfo *wl3_method(Il2CppClass *k,const char *name,int argc) {(void)k;return !strcmp(name,"get_IsServer") && argc==0?(const MethodInfo *)image:NULL;}
static void *getter;
void *wl3_method_pointer(const MethodInfo *m) {(void)m;return getter;}
void *wl3_rva(DWORD rva) {return image+(rva&0xFFFFFF);}
FARPROC wl3_il2cpp_export(const char *name) {(void)name;return NULL;}
static void test_post(void) {
    is_server=NULL;getter=image+0x947750;ASSERT(post() && is_server==(sfx_server_fn)(void *)(image+0x947750));
    is_server=NULL;getter=image+0x947760;ASSERT(!post() && !is_server);
    class_ok=0;getter=image+0x947750;ASSERT(!post() && !is_server);class_ok=1;
}

static void test_debug_gate(void) {
    local_test=0;ASSERT(!wl3_statusfx_debug(1,1));ASSERT(!wl3_statusfx_bypassed());
    local_test=1;config.debug_hooks=0;ASSERT(!wl3_statusfx_debug(1,1));
    config.debug_hooks=1;counters.dropped=5;ASSERT(wl3_statusfx_debug(1,1) && wl3_statusfx_bypassed() && counters.dropped==0);
    ASSERT(wl3_statusfx_debug(0,0) && !wl3_statusfx_bypassed());
    ASSERT(wl3_statusfx_debug(-1,0) && !wl3_statusfx_bypassed());
    local_test=0;
}

static void test_declaration(void) {
    ASSERT(sfx_hooks[0].site.rva==0x8116E0 && sfx_hooks[0].stolen==6 && sfx_hooks[0].site.length==32);
    ASSERT(apply_bytes[0]==0x40 && apply_bytes[1]==0x53 && apply_bytes[2]==0x48 && apply_bytes[5]==0x20);
    ASSERT(statusfx_fix.flags==0 && statusfx_fix.hook_count==1 && statusfx_fix.offset_count==9);
}

int main(void) {
    test_rule();test_detour();test_debug_gate();test_declaration();test_post();
    if(errors){printf("statusfx tests FAILED (%d)\n",errors);return 1;}
    printf("statusfx tests passed\n");return 0;
}
