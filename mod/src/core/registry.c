#include "framework.h"
#include "il2cpp.h"
#include "early.h"
#include "image.h"
#include <string.h>
__declspec(allocate("wl3$a")) wl3_feature *const wl3_start=NULL;
__declspec(allocate("wl3$z")) wl3_feature *const wl3_end=NULL;
wl3_feature *const *wl3_registry_begin(void) {return &wl3_start+1;}
wl3_feature *const *wl3_registry_end(void) {return &wl3_end;}
static wl3_plan plans[WL3_MAX_SITES];static size_t used;
static wl3_log_fn logger;
static int started,post_ran;
static wl3_feature *find_feature(const char *name) {
    for(wl3_feature *const *p=wl3_registry_begin();p<wl3_registry_end();p++) if(*p&&!strcmp((*p)->name,name)) return *p;
    return NULL;
}
static int dependencies(wl3_feature *f,int post) {
    for(size_t i=0;i<f->dependency_count;i++) {wl3_feature *d=find_feature(f->dependencies[i]);
        if(!d||d->state<0) return -1;
        if(d->state<(post?3:2)) return 0;
    }return 1;
}
static void disable(wl3_feature *f,const char *why) {
    InterlockedExchange(&f->active,0);f->state=-1;logger("feature %s failed: %s",f->name,why);
    for(size_t i=used;i>0;) {--i;if(plans[i].owner==f) wl3_restore(plans+i,logger);}
    if((f->flags&(WL3_REQUIRES_3P|WL3_MANDATORY))==(WL3_REQUIRES_3P|WL3_MANDATORY)) wl3_fallback(f->name);
}
static void propagate(void) {
    int changed;
    do {changed=0;
        for(wl3_feature *const *p=wl3_registry_begin();p<wl3_registry_end();p++) {
            wl3_feature *f=*p;if(!f||f->state<0)continue;
            if(((f->flags&WL3_REQUIRES_3P)&&wl3_max_players()<3)||dependencies(f,0)<0) {disable(f,"dependency/three-player fallback");changed=1;}
        }
    }while(changed);
}
int wl3_features_install(HMODULE m,int all,int strict,wl3_log_fn log) {
    if(started) {log("FAIL feature install called twice; use verify_applied");return 0;} started=1;logger=log;wl3_il2cpp_bind(m);
    int image_ok=wl3_image_supported(m,log);
    if(!image_ok)wl3_fallback("unsupported/unreadable GameAssembly image; all features refused");
    int ok=image_ok,progress;size_t refused=0;
    /* all offline mode ignores config gating but still validates dependency order. */
    for(wl3_feature *const *p=wl3_registry_begin();p<wl3_registry_end();p++) if(*p) {
        wl3_feature *f=*p;f->state=0;InterlockedExchange(&f->active,0);
        /* Every feature, not only REQUIRES_3P: on another game build a site can match at a moved address while the
           feature's code still calls this build's fixed RVAs. */
        if(!image_ok) {
            f->state=-2;refused++;wl3_debug("feature %s skipped: unsupported GameAssembly SHA-256",f->name);continue;
        }
        if(!all&&(((f->flags&WL3_REQUIRES_3P)&&wl3_max_players()<3)||((f->flags&WL3_DEBUG_ONLY)&&!wl3_settings()->debug_hooks)||((f->flags&WL3_LOCAL_ONLY)&&!wl3_local_test()))) {
            f->state=-2;log("feature %s skipped: config flags",f->name);
        }
    }
    if(!image_ok)log("unsupported GameAssembly image: all %zu features refused; the game runs without the mod",refused);
    do {progress=0;
        for(wl3_feature *const *entry=wl3_registry_begin();entry<wl3_registry_end();entry++) {
            wl3_feature *f=*entry;if(!f||f->state)continue;
            int deps=dependencies(f,0);if(!deps)continue;
            if(deps<0) {disable(f,"missing/failed dependency");ok=0;progress=1;continue;}
            size_t first=used;int good=1;
            if(f->patch_count+f->hook_count>WL3_MAX_SITES-used)good=0;
            for(size_t i=0;good&&i<f->patch_count+f->hook_count;i++) {
                wl3_plan *p=plans+used;memset(p,0,sizeof(*p));
                good=i<f->patch_count?wl3_prepare_patch(m,f->patches+i,strict,p,log):wl3_prepare_hook(m,f->hooks+i-f->patch_count,strict,p,log);
                if(good && p->already && (f->flags&WL3_REQUIRES_3P)) {log("FAIL %s: pre-existing 3P patch cannot be safely owned/rolled back",p->site->name);good=0;}
                if(good) for(size_t j=0;j<used;j++) if(wl3_plans_overlap(p,plans+j)) {log("FAIL %s overlaps %s (feature %s)",p->site->name,plans[j].site->name,plans[j].owner->name);good=0;break;}
                if(!good) {wl3_plan_discard(p);break;}
                p->owner=f;log("PASS %s verified%s",p->site->name,p->already?" (already applied)":"");used++;
            }
            if(good)good=wl3_commit(plans+first,used-first,log);
            if(!good) {while(used>first)wl3_plan_discard(plans+--used);disable(f,"site verification/transaction failed");ok=0;}
            else {f->state=2;if(!f->offset_count&&!f->post_init&&!(f->flags&WL3_REQUIRES_3P))InterlockedExchange(&f->active,1);log("feature %s applied: %zu sites; %s",f->name,used-first,wl3_feature_active(f)?"active":"pending post_init");}
            progress=1;
        }
    }while(progress);
    for(wl3_feature *const *p=wl3_registry_begin();p<wl3_registry_end();p++) if(*p&&!(*p)->state) {disable(*p,"dependency cycle");ok=0;}
    if(!all)propagate();
    return ok;
}
void wl3_features_post_init(void) {
    if(post_ran||!started)return;post_ran=1;
    if(!wl3_thread_attach()) {logger("post_init failed: thread attach");for(wl3_feature *const *p=wl3_registry_begin();p<wl3_registry_end();p++)if(*p&&(*p)->state==2)disable(*p,"IL2CPP unavailable");propagate();return;}
    int progress;
    do {progress=0;
        for(wl3_feature *const *p=wl3_registry_begin();p<wl3_registry_end();p++) {
            wl3_feature *f=*p;if(!f||f->state!=2)continue;
            int dep=dependencies(f,1);if(!dep)continue;
            if(dep<0||!wl3_check_offsets(f->offsets,f->offset_count)||(f->post_init&&!f->post_init()))disable(f,"post_init/offset/dependency check");
            else {f->state=3;logger("feature %s post_init PASS",f->name);}
            progress=1;propagate();
        }
    }while(progress);
    for(wl3_feature *const *p=wl3_registry_begin();p<wl3_registry_end();p++) if(*p&&(*p)->state==3)InterlockedExchange(&(*p)->active,1);
    logger("post_init complete; effective MaxPlayers=%d",wl3_max_players());
}
int wl3_features_verify_applied(wl3_log_fn log) {
    int ok=1;
    for(size_t i=0;i<used;i++) {wl3_plan *p=plans+i;int good=p->applied&&!memcmp(p->target,p->after,p->length);
        log("%s %s %s",good?"PASS":"FAIL",p->site->name,good?"already applied (owned plan)":"applied bytes changed");if(!good)ok=0;
    }return ok;
}
