/* FOWSystem.ProcessCompletedJobs (only LateUpdate calls it) loads the colour buffer into the texture's own memory
 * (Texture2D.LoadRawTextureData) and uploads it (Texture2D.Apply); it is the texture's only Apply, and nothing else in
 * the game writes that memory. FOWSystem._rawTextureData is that memory, taken once when the texture is made
 * (GetRawTextureData<Color32>, written only there, before the Dispose call). Its readers are FOWSystem.IsVisible (and
 * the copy FOWRenderers.UpdateNow inlines), IsExplored, SaveMap and UpdateLevelFog (the minimap's overlay, byte 1
 * only); GetLevelFog reads byte 1 of the texture itself through GetPixels. The drawn units stamp byte 0 after
 * Apply, and in live tests those stamps reached the screen, fading in at every fog update next to walls, so Unity reads
 * the memory for the upload after Apply returns (inferred: the upload isn't in GameAssembly).
 *
 * The copy is released, the field given back its texture, when its fog stops being FOWSystem.instance, at
 * FOWSystem.OnDisable (which nulls the instance, destroys the texture and disposes of the buffers; the hook here runs
 * before it), when the field holds something else outside a reload, and at a reload when the local test switch is off
 * or the texture doesn't fit. A new FOWSystem.instance can reload while another fog still holds the copy, since that
 * fog may have gone without its OnDisable reaching the hook. Main thread only. */
#include "../core/framework.h"
#include "../core/il2cpp.h"
#include "../core/early.h"
#include "ui_api.h"
#include "two_way_los_units.h"
#include "two_way_los_fog_copy.h"
#include <stdbool.h>
#include <stdlib.h>
#include <string.h>

#define F(t,p,o) (*(t *)((unsigned char *)(p)+(o)))
#define FOW_TEXTURE_SIZE 0x34u
#define FOW_RAW 0x240u
#define FOW_DISPOSED 0x27Au
#define DISABLE_RVA 0x17D1B00u

typedef void (*disable_fn)(void *,const MethodInfo *);
static wl3_feature two_way_los_fog_copy;
static disable_fn disable_original;

static struct {
    uint64_t (*clock_us)(void);
    uint32_t (*ms_of_day)(void);
    void *(*alloc)(size_t);
    void (*dealloc)(void *);
} env;

typedef struct { void *fow; unsigned char *real, *copy; size_t cells; int size; } copy_record;
/* A record's field is written, and its copy freed, only while its fog's LateUpdate or OnDisable runs: a parked fog may
 * be gone, its field still pointing at its copy. */
static copy_record held,parked[WL3_FC_MAX_PARKED];
static int switched_off,parked_logged;
static uint64_t points,releases;
static wl3_fc_cost copy_cost;
static wl3_fc_times reloads;
static const void *refused_fow;

static void fill(void) {
    uint64_t t0=env.clock_us(),us;
    memcpy(held.copy,held.real,held.cells*4);
    F(void *,held.fow,FOW_RAW)=held.copy;
    us=env.clock_us()-t0;
    wl3_fc_cost_note(&copy_cost,wl3_lu_clock_stepped_back(us)?0:us);
}
static void refuse(void *fow,const char *why) {
    if(fow==refused_fow)return;
    refused_fow=fow;
    wl3_log("two_way_los_fog_copy: no copy for this fog (%s); the drawn units' stamps can reach the screen",why);
}
static int point(void *fow) {
    int size=F(int,fow,FOW_TEXTURE_SIZE);size_t cells=(size_t)size*(size_t)size;
    unsigned char *copy=(unsigned char *)env.alloc(cells*4);
    if(!copy){refuse(fow,"no memory for it");return 0;}
    held.fow=fow;held.real=F(unsigned char *,fow,FOW_RAW);held.copy=copy;held.cells=cells;held.size=size;
    memset(&copy_cost,0,sizeof(copy_cost));++points;
    fill();
    wl3_log("two_way_los_fog_copy: in place for a %d x %d fog (%llu KiB); FOWSystem's readers read the copy, the drawn "
        "units stamp it, and the screen gets the fog's texture",size,size,(unsigned long long)(cells*4/1024));
    return 1;
}
static void refresh(void *fow) {
    unsigned char *field=F(unsigned char *,fow,FOW_RAW);
    if(field!=held.copy)held.real=field;
    fill();
}
static void give_back(copy_record *r) {
    if(F(unsigned char *,r->fow,FOW_RAW)==r->copy)F(unsigned char *,r->fow,FOW_RAW)=r->real;
    env.dealloc(r->copy);++releases;
    memset(r,0,sizeof(*r));
}
static void release(wl3_fc_reason why,wl3_fc_fit fit) {
    wl3_log("two_way_los_fog_copy: released (%s%s%s): copies=%llu mean_us=%llu max_us=%llu; FOWSystem's readers read "
        "the texture again",wl3_fc_reason_text(why),why==WL3_FC_BY_FIT?": ":"",
        why==WL3_FC_BY_FIT?wl3_fc_fit_text(fit):"",(unsigned long long)copy_cost.copies,
        (unsigned long long)(copy_cost.copies?copy_cost.sum_us/copy_cost.copies:0),(unsigned long long)copy_cost.max_us);
    give_back(&held);
}
static int parked_index(const void *fow) {
    int i;
    for(i=0;i<(int)WL3_FC_MAX_PARKED;++i)if(parked[i].fow==fow)return i;
    return -1;
}
static void unpark(int i,const char *when) {
    give_back(&parked[i]);
    wl3_log("two_way_los_fog_copy: a previous holder's copy released (%s); that fog's readers read its texture "
        "again",when);
}
static void take_over(void *fow) {
    int i=parked_index(NULL),waiting=0,k;
    for(k=0;k<(int)WL3_FC_MAX_PARKED;++k)waiting+=parked[k].fow!=NULL;
    if(waiting && !parked_logged) {
        parked_logged=1;
        wl3_log("two_way_los_fog_copy: a fog that held the copy hasn't run since another took it, as if it went away "
            "without FOWSystem.OnDisable; such fogs' copies stay allocated (at most %u) and each is given back if its "
            "fog runs again",WL3_FC_MAX_PARKED);
    }
    parked[i]=held;memset(&held,0,sizeof(held));
    if(point(fow))
        wl3_log("two_way_los_fog_copy: FOWSystem.instance takes a copy while another fog holds one; that fog's is "
            "given back when it runs again");
}
static void after_late(void *fow,int ticks_here,int reloaded) {
    wl3_fc_view v;wl3_fc_step s;void *field;int i;
    if(!wl3_feature_active(&two_way_los_fog_copy) || !fow)return;
    if((i=parked_index(fow))>=0)unpark(i,"its LateUpdate ran");
    field=F(void *,fow,FOW_RAW);
    v.holder=!held.fow?WL3_FC_UNHELD:held.fow==fow?WL3_FC_HELD_HERE:WL3_FC_HELD_ELSEWHERE;
    v.ticks_here=ticks_here;v.reloaded=reloaded;v.wanted=!switched_off;
    v.field_is_copy=v.holder==WL3_FC_HELD_HERE && field==held.copy;v.can_park=parked_index(NULL)>=0;
    v.fit=wl3_fc_fit_of(F(bool,fow,FOW_DISPOSED),field,F(int,fow,FOW_RAW+8),F(int,fow,FOW_TEXTURE_SIZE),
        v.holder==WL3_FC_HELD_HERE?held.cells:0);
    if(ticks_here && reloaded && wl3_local_test() && wl3_settings()->debug_hooks)
        wl3_fc_times_note(&reloads,env.ms_of_day());
    s=wl3_fc_decide(v);
    switch(s.action) {
    case WL3_FC_KEEP:
        if(s.reason!=WL3_FC_BY_NONE)
            refuse(fow,s.reason==WL3_FC_BY_FIT?wl3_fc_fit_text(v.fit):wl3_fc_reason_text(s.reason));
        break;
    case WL3_FC_POINT:(void)point(fow);break;
    case WL3_FC_REFRESH:refresh(fow);break;
    case WL3_FC_RELEASE:release(s.reason,v.fit);break;
    case WL3_FC_TAKE_OVER:take_over(fow);break;
    }
}
static void disable_detour(void *fow,const MethodInfo *method) {
    int i;
    if(wl3_feature_active(&two_way_los_fog_copy) && fow) {
        if(fow==held.fow)release(WL3_FC_BY_TEARDOWN,WL3_FC_FITS);
        else if((i=parked_index(fow))>=0)unpark(i,"FOWSystem.OnDisable");
    }
    disable_original(fow,method);
}

/* ---- diagnostics API -------------------------------------------------------------------------------------------- */
int wl3_fc_summary_read(wl3_fc_summary *out) {
    int i;
    memset(out,0,sizeof(*out));
    if(!wl3_feature_active(&two_way_los_fog_copy))return 0;
    out->switched_on=!switched_off;out->held=held.fow!=NULL;
    for(i=0;i<(int)WL3_FC_MAX_PARKED;++i)out->parked+=parked[i].fow!=NULL;
    out->size=held.size;out->points=points;out->releases=releases;out->cost=copy_cost;out->reloads=reloads;
    return 1;
}
int wl3_fc_test_switch(int on) {
    if(!wl3_local_test() || !wl3_settings()->debug_hooks || !wl3_feature_active(&two_way_los_fog_copy))return -1;
    if(on>=0 && (on==0)!=switched_off) {
        switched_off=on==0;
        wl3_log("two_way_los_fog_copy LOCAL TEST copy %s from the next fog update",switched_off?"off":"on");
    }
    return !switched_off;
}

/* FOWSystem$$OnDisable(): mov [rsp+8],rbx (5 stolen) / push rdi / sub rsp,20h / cmp byte [rip+2419761h],0 / mov rbx,rcx
 * / jne / mov ecx,[rip+...]. mod/tools/hookgen.py 0x17D1B00 --min 5 --expect 24, exact, one alias; no direct caller
 * (Unity's messages call it). */
static const unsigned char disable_bytes[]={0x48,0x89,0x5c,0x24,0x08,0x57,0x48,0x83,0xec,0x20,0x80,0x3d,0x61,0x97,0x41,0x02,
    0x00,0x48,0x8b,0xd9,0x75,0x12,0x8b,0x0d};
static const wl3_hook fog_copy_hooks[]={
    {{"FOWSystem$$OnDisable (two_way_los_fog_copy)",0x17D1B00,disable_bytes,NULL,sizeof(disable_bytes),NULL,0},5,
     (void *)disable_detour,&disable_original},
};
#ifndef WL3_FC_TEST_STUBS
/* ---- game bindings ---------------------------------------------------------------------------------------------- */
static uint32_t real_ms_of_day(void) {
    SYSTEMTIME t;GetLocalTime(&t);
    return ((uint32_t)t.wHour*3600u+(uint32_t)t.wMinute*60u+(uint32_t)t.wSecond)*1000u+(uint32_t)t.wMilliseconds;
}
static int post(void) {
    if(!wl3_ui_method_rva(wl3_class("","FOWSystem"),"OnDisable",DISABLE_RVA)) {
        wl3_log("two_way_los_fog_copy: FOWSystem.OnDisable not at RVA 0x%X; the drawn units' stamps can reach the screen",
            (unsigned)DISABLE_RVA);
        return 0;
    }
    env.clock_us=wl3_lu_real_clock_us;env.ms_of_day=real_ms_of_day;env.alloc=malloc;env.dealloc=free;
    wl3_lu_set_late_observer(after_late);
    wl3_log("two_way_los_fog_copy ready: after each fog texture reload FOWSystem._rawTextureData points at a copy of the "
        "texture (fogs up to %d x %d), so the drawn units' stamps reach FOWSystem's readers and not the screen; the "
        "texture is given back at FOWSystem.OnDisable",WL3_FC_MAX_TEXTURE_SIZE,WL3_FC_MAX_TEXTURE_SIZE);
    return 1;
}
static const wl3_offset_check fog_copy_offsets[]={
    {"","FOWSystem","textureSize",FOW_TEXTURE_SIZE},{"","FOWSystem","_rawTextureData",FOW_RAW},
    {"","FOWSystem","_hasDisposedAll",FOW_DISPOSED}
};
static const char *const deps[]={"two_way_los_units","ui_api"};
static wl3_feature two_way_los_fog_copy={"two_way_los_fog_copy",0,NULL,0,fog_copy_hooks,WL3_COUNT(fog_copy_hooks),
    fog_copy_offsets,WL3_COUNT(fog_copy_offsets),post,deps,WL3_COUNT(deps),0,0};
WL3_REGISTER(two_way_los_fog_copy);
#endif
