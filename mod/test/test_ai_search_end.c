/* ai_search_end: the real MoveNext detour driven against a model of the base game's search coroutine
 * (AIBehaviour_NpcCombat.<RunAILogic>d__51.MoveNext, VA 0x1811778A0), the post-init resolution against fake
 * metadata, and, with the DLL, the hook window and the scratch-list table against the image's bytes.
 * Usage: test_ai_search_end [GameAssembly.dll] */
#include "../src/features/ai_search_end_logic.c"
#include "../src/features/ai_search_end.c"
#include <stdarg.h>
#include <stdio.h>

static int errors,checks;
#define CHECK(x) do { ++checks; if(!(x)) {printf("FAIL ai_search_end line %d: %s\n",__LINE__,#x); ++errors;} } while(0)

/* ---- framework stubs ------------------------------------------------------------------------------------------ */
static int active=1,local_test=1,logs;
static wl3_config config={3,1,1,0};
static char last_line[768];
int wl3_feature_active(const wl3_feature *f) {(void)f;return active;}
int wl3_local_test(void) {return local_test;}
const wl3_config *wl3_settings(void) {return &config;}
void wl3_log(const char *fmt,...) {va_list a;va_start(a,fmt);vsnprintf(last_line,sizeof(last_line),fmt,a);va_end(a);++logs;}
int wl3_store_reference(Il2CppObject *owner,void **slot,void *value) {(void)owner;*slot=value;return 1;}
void *wl3_ui_unbox(void *o) {return o;}

/* ---- fake game objects ---------------------------------------------------------------------------------------- */
typedef struct { unsigned char b[0x200]; } object;
static object search,other_search,ai,mob,zone,arrays[WL3_ASE_SCRATCH_LISTS],pool_objects[WL3_ASE_SCRATCH_LISTS];
static uint32_t net_value=404;
static int pool_missing=-1,push_fails=-1,clear_fails;
static struct { void *pool[16],*array[16];const MethodInfo *method[16];int n; } pushes;
static struct { void *array[16];int start[16],length[16];int n; } clears;
static char clear_method,push_methods[WL3_ASE_SCRATCH_LISTS],netid_method_object;

int wl3_static_get(Il2CppClass *c,const char *name,void *out) {
    (void)c;
    for(size_t i=0;i<WL3_ASE_SCRATCH_LISTS;++i)
        if(!strcmp(name,wl3_ase_scratch_lists[i].pool_name)) {
            if((int)i==pool_missing)return 0;
            *(void **)out=&pool_objects[i];return 1;
        }
    return 0;
}
int wl3_ui_invoke_checked(const MethodInfo *m,void *o,void **args,void **out) {
    if(out)*out=NULL;
    if(m==(const MethodInfo *)&netid_method_object){if(out)*out=&net_value;return 1;}
    if(m==(const MethodInfo *)&clear_method) {
        if(clears.n<16){clears.array[clears.n]=args[0];clears.start[clears.n]=*(int *)args[1];clears.length[clears.n]=*(int *)args[2];}
        ++clears.n;return !clear_fails;
    }
    for(int i=0;i<(int)WL3_ASE_SCRATCH_LISTS;++i)
        if(m==(const MethodInfo *)&push_methods[i]) {
            if(i==push_fails)return 0;
            if(pushes.n<16){pushes.pool[pushes.n]=o;pushes.array[pushes.n]=args[0];pushes.method[pushes.n]=m;}
            ++pushes.n;return 1;
        }
    return 0;
}

/* ---- the base game's coroutine, as far as this fix reads it --------------------------------------------------- */
#define ACTION_THINKING 2
static int base_steps,raised;
static bool base_movenext(void *s,const MethodInfo *m) {
    void *a=F(void *,s,SEARCH_AI),*npc=a?F(void *,a,AI_MOB):NULL,*z=npc?F(void *,npc,MOB_ZONE):NULL;int state=F(int,s,SEARCH_STATE);
    (void)m;++base_steps;
    if(state>4 || state<0)return false;
    F(int,s,SEARCH_STATE)=-1;
    if(state==0){if(npc)F(int,npc,MOB_ACTION_STATE)=ACTION_THINKING;F(int,s,SEARCH_STATE)=2;return true;}
    /* EvaluatePosition's null square or zone raises; nothing in the search reads inCombat, so a zone out of combat
     * still yields. */
    if(!z){++raised;return false;}
    F(int,s,SEARCH_STATE)=3;
    return true;
}

static void hold_lists(void) {
    for(size_t i=0;i<WL3_ASE_SCRATCH_LISTS;++i) {
        F(void *,&search,wl3_ase_scratch_lists[i].field)=&arrays[i];
        F(int,&search,wl3_ase_scratch_lists[i].field+LIST_LENGTH)=(int)(10+i);
    }
}
static void reset(int state,bool with_zone,bool in_combat) {
    memset(&search,0,sizeof(search));memset(&other_search,0,sizeof(other_search));memset(&ai,0,sizeof(ai));
    memset(&mob,0,sizeof(mob));memset(&zone,0,sizeof(zone));
    memset(&pushes,0,sizeof(pushes));memset(&clears,0,sizeof(clears));memset(&bypassed,0,sizeof(bypassed));memset(written,0,sizeof(written));
    F(void *,&search,SEARCH_AI)=&ai;F(void *,&ai,AI_MOB)=&mob;F(int,&search,SEARCH_STATE)=state;
    F(void *,&mob,MOB_ZONE)=with_zone?&zone:NULL;F(bool,&zone,ZONE_IN_COMBAT)=in_combat;
    F(int,&mob,MOB_ACTION_STATE)=ACTION_THINKING;
    base_steps=raised=0;pool_missing=push_fails=-1;clear_fails=0;active=1;local_test=1;config.debug_hooks=1;debug_bypass=0;
    movenext_original=base_movenext;
    netid_method=(const MethodInfo *)&netid_method_object;array_clear=(const MethodInfo *)&clear_method;
    for(size_t i=0;i<WL3_ASE_SCRATCH_LISTS;++i)push[i]=(const MethodInfo *)&push_methods[i];
}
static size_t list_index(const object *array) {return (size_t)(array-arrays);}
static unsigned cleared_lists(void) {
    unsigned n=0;
    for(size_t i=0;i<WL3_ASE_SCRATCH_LISTS;++i)n+=wl3_ase_scratch_lists[i].clear;
    return n;
}
static bool pushed_to_own_pool(void) {
    for(int k=0;k<pushes.n;++k) {
        size_t i=list_index((const object *)pushes.array[k]);
        if(i>=WL3_ASE_SCRATCH_LISTS || pushes.pool[k]!=&pool_objects[i] || pushes.method[k]!=(const MethodInfo *)&push_methods[i])
            return false;
    }
    return true;
}
static bool cleared_as_the_table_says(void) {
    int k=0;
    for(size_t i=0;i<WL3_ASE_SCRATCH_LISTS;++i) {
        if(!wl3_ase_scratch_lists[i].clear)continue;
        if(k>=clears.n || clears.array[k]!=&arrays[i] || clears.start[k]!=0 || clears.length[k]!=(int)(10+i))return false;
        ++k;
    }
    return k==clears.n;
}
static bool lists_held(void) {
    for(size_t i=0;i<WL3_ASE_SCRATCH_LISTS;++i)
        if(F(void *,&search,wl3_ase_scratch_lists[i].field)!=&arrays[i] || F(int,&search,wl3_ase_scratch_lists[i].field+LIST_LENGTH)!=(int)(10+i))
            return false;
    return true;
}
static bool lists_cleared_out(void) {
    for(size_t i=0;i<WL3_ASE_SCRATCH_LISTS;++i)
        if(F(void *,&search,wl3_ase_scratch_lists[i].field) || F(int,&search,wl3_ase_scratch_lists[i].field+LIST_LENGTH))return false;
    return true;
}
static bool ended_cleanly(bool more) {
    return !more && base_steps==0 && !raised && F(int,&search,SEARCH_STATE)==-1 && F(int,&mob,MOB_ACTION_STATE)==ACTION_NOT_STARTED;
}

static void test_rule(void) {
    wl3_ase_step s={3,true,WL3_ASE_ZONE_IN_COMBAT};unsigned w[WL3_ASE_LINE_KINDS]={0};
    static wl3_ase_latch latch;static char searches[WL3_ASE_LATCH+1];
    CHECK(wl3_ase_decide(s)==WL3_ASE_RUN);
    s.zone=WL3_ASE_ZONE_ENDED;CHECK(wl3_ase_decide(s)==WL3_ASE_END);
    s.zone=WL3_ASE_NO_ZONE;CHECK(wl3_ase_decide(s)==WL3_ASE_END);
    for(int state=0;state<=4;++state){s.state=state;CHECK(wl3_ase_decide(s)==WL3_ASE_END);}
    s.state=-1;CHECK(wl3_ase_decide(s)==WL3_ASE_RUN);
    s.state=5;CHECK(wl3_ase_decide(s)==WL3_ASE_RUN);
    s.state=3;s.has_mob=false;CHECK(wl3_ase_decide(s)==WL3_ASE_RUN);
    for(unsigned i=0;i<wl3_ase_budget(WL3_ASE_LINE_STOP);++i)CHECK(wl3_ase_admit(w,WL3_ASE_LINE_STOP));
    CHECK(!wl3_ase_admit(w,WL3_ASE_LINE_STOP) && w[WL3_ASE_LINE_STOP]==wl3_ase_budget(WL3_ASE_LINE_STOP));
    CHECK(wl3_ase_admit(w,WL3_ASE_LINE_BYPASS) && w[WL3_ASE_LINE_BYPASS]==1);
    CHECK(!wl3_ase_admit(w,WL3_ASE_LINE_KINDS) && !wl3_ase_budget(WL3_ASE_LINE_KINDS) && !wl3_ase_admit(NULL,WL3_ASE_LINE_STOP));
    CHECK(wl3_ase_latch_first(&latch,&searches[0]) && !wl3_ase_latch_first(&latch,&searches[0]) && wl3_ase_latch_first(&latch,&searches[1]));
    wl3_ase_latch_forget(&latch,&searches[0]);
    CHECK(wl3_ase_latch_first(&latch,&searches[0]) && !wl3_ase_latch_first(&latch,&searches[1]) && !wl3_ase_latch_first(&latch,NULL));
    memset(&latch,0,sizeof(latch));
    for(unsigned i=0;i<=WL3_ASE_LATCH;++i)CHECK(wl3_ase_latch_first(&latch,&searches[i]));
    CHECK(wl3_ase_latch_first(&latch,&searches[0]) && !wl3_ase_latch_first(&latch,&searches[WL3_ASE_LATCH]));
    printf("PASS ai_search_end rule: steps 0-4 end once the zone is gone or out of combat; other states, no mob or a "
           "fight in progress run the base step; stop and bypass lines have their own budgets; the bypass latch takes "
           "each search once, forgets one on request and drops the oldest when full\n");
}

static void live_fight_runs_the_base_step(void) {
    bool more;
    for(int state=0;state<=4;++state) {
        reset(state,true,true);hold_lists();
        more=movenext_detour(&search,NULL);
        CHECK(more && base_steps==1 && !raised && pushes.n==0 && clears.n==0 && lists_held());
    }
    reset(7,false,false);
    CHECK(!movenext_detour(&search,NULL) && base_steps==1);
}
static void no_mob_runs_the_base_step(void) {
    reset(3,false,false);F(void *,&ai,AI_MOB)=NULL;
    CHECK(!movenext_detour(&search,NULL) && base_steps==1 && raised==1 && pushes.n==0 && F(int,&search,SEARCH_STATE)==-1);
    reset(3,false,false);F(void *,&search,SEARCH_AI)=NULL;
    CHECK(!movenext_detour(&search,NULL) && base_steps==1 && raised==1 && F(int,&mob,MOB_ACTION_STATE)==ACTION_THINKING);
}
static void square_loop_resume_after_the_end_returns_the_lists(void) {
    bool more;int before=logs;unsigned ended,returned;
    reset(3,false,false);hold_lists();ended=counters.ended;returned=counters.lists_returned;
    more=movenext_detour(&search,NULL);
    CHECK(ended_cleanly(more));
    CHECK(pushes.n==(int)WL3_ASE_SCRATCH_LISTS && pushed_to_own_pool() && lists_cleared_out() && cleared_as_the_table_says());
    CHECK(logs==before+1 && strstr(last_line,"net=404") && strstr(last_line,"step 3") && strstr(last_line,"zone gone"));
    CHECK(counters.ended==ended+1 && counters.lists_returned==returned+WL3_ASE_SCRATCH_LISTS);
    CHECK(!movenext_detour(&search,NULL) && base_steps==1 && pushes.n==(int)WL3_ASE_SCRATCH_LISTS);
}
static void every_resume_ends_when_the_zone_left_combat(void) {
    for(int state=0;state<=4;++state) {
        reset(state,true,false);
        CHECK(ended_cleanly(movenext_detour(&search,NULL)) && pushes.n==0 && strstr(last_line,"out of combat"));
    }
}
static void base_game_raises_and_keeps_thinking(void) {
    unsigned before;
    reset(3,false,false);hold_lists();active=0;
    CHECK(!movenext_detour(&search,NULL) && raised==1 && F(int,&mob,MOB_ACTION_STATE)==ACTION_THINKING && pushes.n==0);
    reset(3,false,false);hold_lists();CHECK(wl3_ase_debug_bypass(1)==1);
    before=counters.bypassed;
    CHECK(!movenext_detour(&search,NULL) && raised==1 && F(int,&mob,MOB_ACTION_STATE)==ACTION_THINKING && pushes.n==0);
    CHECK(counters.bypassed==before+1 && strstr(last_line,"LOCAL TEST bypass: NPC net=404 resumes its search at step 3"));
    reset(3,true,true);CHECK(wl3_ase_debug_bypass(1)==1);before=counters.bypassed;
    CHECK(movenext_detour(&search,NULL) && base_steps==1 && counters.bypassed==before);
    CHECK(wl3_ase_debug_bypass(0)==0);
}
static void bypass_counts_each_search_once(void) {
    unsigned before;int lines_before;
    reset(3,true,false);hold_lists();CHECK(wl3_ase_debug_bypass(1)==1);
    before=counters.bypassed;lines_before=logs;
    CHECK(movenext_detour(&search,NULL) && movenext_detour(&search,NULL) && base_steps==2 && !raised);
    CHECK(counters.bypassed==before+1 && logs==lines_before+1 && strstr(last_line,"step 3 after its fight is over (zone out of combat)"));
    F(void *,&mob,MOB_ZONE)=NULL;
    CHECK(!movenext_detour(&search,NULL) && raised==1 && counters.bypassed==before+1 && logs==lines_before+1);
    F(void *,&other_search,SEARCH_AI)=&ai;F(int,&other_search,SEARCH_STATE)=3;
    CHECK(!movenext_detour(&other_search,NULL) && counters.bypassed==before+2 && logs==lines_before+2);
    F(int,&search,SEARCH_STATE)=0;
    CHECK(movenext_detour(&search,NULL) && counters.bypassed==before+3 && strstr(last_line,"step 0 after its fight is over (zone gone)"));
    CHECK(!movenext_detour(&search,NULL) && raised==3 && counters.bypassed==before+3 && logs==lines_before+3);
    F(void *,&mob,MOB_ZONE)=&zone;F(bool,&zone,ZONE_IN_COMBAT)=true;F(int,&search,SEARCH_STATE)=0;
    CHECK(movenext_detour(&search,NULL) && counters.bypassed==before+3);
    F(bool,&zone,ZONE_IN_COMBAT)=false;
    CHECK(movenext_detour(&search,NULL) && counters.bypassed==before+4 && logs==lines_before+4);
    CHECK(wl3_ase_debug_bypass(0)==0);
}
static void stop_and_bypass_lines_have_their_own_budget(void) {
    unsigned before;int lines_before;
    reset(3,false,false);CHECK(wl3_ase_debug_bypass(1)==1);
    written[WL3_ASE_LINE_BYPASS]=wl3_ase_budget(WL3_ASE_LINE_BYPASS);before=counters.bypassed;lines_before=logs;
    CHECK(!movenext_detour(&search,NULL) && raised==1 && counters.bypassed==before+1 && logs==lines_before);
    CHECK(wl3_ase_debug_bypass(0)==0);
    F(int,&search,SEARCH_STATE)=3;hold_lists();raised=base_steps=0;lines_before=logs;
    CHECK(ended_cleanly(movenext_detour(&search,NULL)) && logs==lines_before+1 && strstr(last_line,"stopped its search"));
    reset(3,false,false);CHECK(wl3_ase_debug_bypass(1)==1);
    written[WL3_ASE_LINE_STOP]=wl3_ase_budget(WL3_ASE_LINE_STOP);lines_before=logs;
    CHECK(!movenext_detour(&search,NULL) && logs==lines_before+1 && strstr(last_line,"LOCAL TEST bypass"));
    CHECK(wl3_ase_debug_bypass(0)==0);
    reset(3,false,false);hold_lists();written[WL3_ASE_LINE_STOP]=wl3_ase_budget(WL3_ASE_LINE_STOP);lines_before=logs;
    CHECK(ended_cleanly(movenext_detour(&search,NULL)) && logs==lines_before && pushes.n==(int)WL3_ASE_SCRATCH_LISTS);
}
static void failures_drop_the_list_and_count(void) {
    unsigned failures=counters.return_failures,cleared=cleared_lists();
    reset(3,false,false);hold_lists();pool_missing=1;
    CHECK(ended_cleanly(movenext_detour(&search,NULL)) && pushes.n==(int)WL3_ASE_SCRATCH_LISTS-1 && lists_cleared_out());
    CHECK(counters.return_failures==failures+1);
    reset(3,false,false);hold_lists();push_fails=4;
    CHECK(ended_cleanly(movenext_detour(&search,NULL)) && pushes.n==(int)WL3_ASE_SCRATCH_LISTS-1 && lists_cleared_out());
    reset(3,false,false);hold_lists();clear_fails=1;
    CHECK(ended_cleanly(movenext_detour(&search,NULL)) && pushes.n==(int)(WL3_ASE_SCRATCH_LISTS-cleared));
    CHECK(clears.n==(int)cleared && lists_cleared_out());
    CHECK(counters.return_failures==failures+2+cleared);
}
static void local_test_switches(void) {
    uint64_t ticks,steps,max_step;
    reset(3,true,true);
    local_test=0;CHECK(wl3_ase_debug_bypass(1)==-1 && !debug_bypass && !wl3_ase_debug_timing(1,0) && !debug_timing);
    local_test=1;config.debug_hooks=0;CHECK(wl3_ase_debug_bypass(1)==-1 && !wl3_ase_debug_timing(1,0));
    config.debug_hooks=1;
    CHECK(wl3_ase_debug_timing(1,1));
    reset(3,true,true);movenext_detour(&search,NULL);movenext_detour(&search,NULL);
    reset(3,false,false);movenext_detour(&search,NULL);
    wl3_ase_step_times(&ticks,&steps,&max_step);CHECK(steps==2 && max_step<=ticks);
    CHECK(wl3_ase_debug_timing(0,1));wl3_ase_step_times(&ticks,&steps,&max_step);CHECK(steps==0 && ticks==0);
    reset(3,true,true);movenext_detour(&search,NULL);wl3_ase_step_times(NULL,&steps,NULL);CHECK(steps==0);
    CHECK(wl3_ase_debug_bypass(-1)==0);
}
static void test_detour(void) {
    live_fight_runs_the_base_step();no_mob_runs_the_base_step();square_loop_resume_after_the_end_returns_the_lists();
    every_resume_ends_when_the_zone_left_combat();base_game_raises_and_keeps_thinking();bypass_counts_each_search_once();
    stop_and_bypass_lines_have_their_own_budget();failures_drop_the_list_and_count();local_test_switches();
    printf("PASS ai_search_end detour: a live fight's steps, and a search without a mob, run the base step; after the "
           "end every step 0-4 stops with NotStarted and false, the square loop's six lists go back to their own pools "
           "through their own Push (those the table marks cleared over their length) and its fields are emptied; a "
           "missing pool or a failed call drops only that list; inactive or bypassed, the base game yields while the "
           "zone is out of combat and raises once it is gone, and a bypassed search is counted and logged once; stop "
           "and bypass lines are budgeted apart; bypass and timing refused outside local tests\n");
}

/* ---- post-init resolution against fake metadata --------------------------------------------------------------- */
static char search_class,pools_class,list_class,pool_classes[WL3_ASE_SCRATCH_LISTS],behaviour_class,array_class;
static ptrdiff_t array_at=0x10,length_at=0x18,field_shift;
static int push_found=1,netid_found=1,clear_found=1,pools_found=1,exports_found=1;
typedef struct { Il2CppClass *owner;const char *name; } fake_field_info;
static fake_field_info fields[32];static int field_count;
static FieldInfo *fake_field(Il2CppClass *c,const char *name) {
    if(field_count>=32)return NULL;
    fields[field_count].owner=c;fields[field_count].name=name;return (FieldInfo *)&fields[field_count++];
}
static const void *fake_type(FieldInfo *f) {return f;}
static Il2CppClass *fake_from(const void *t) {
    const fake_field_info *f=(const fake_field_info *)t;
    if(f->owner==(Il2CppClass *)&search_class)return (Il2CppClass *)&list_class;
    for(size_t i=0;i<WL3_ASE_SCRATCH_LISTS;++i)
        if(!strcmp(f->name,wl3_ase_scratch_lists[i].pool_name))return (Il2CppClass *)&pool_classes[i];
    return NULL;
}
FARPROC wl3_il2cpp_export(const char *name) {
    if(!exports_found)return NULL;
    if(!strcmp(name,"il2cpp_class_get_field_from_name"))return (FARPROC)fake_field;
    if(!strcmp(name,"il2cpp_field_get_type"))return (FARPROC)fake_type;
    if(!strcmp(name,"il2cpp_class_from_type"))return (FARPROC)fake_from;
    return NULL;
}
ptrdiff_t wl3_field_offset(Il2CppClass *c,const char *name) {
    if(c==(Il2CppClass *)&list_class)return !strcmp(name,"array")?array_at:!strcmp(name,"length")?length_at:-1;
    if(c==(Il2CppClass *)&search_class)
        for(size_t i=0;i<WL3_ASE_SCRATCH_LISTS;++i)
            if(!strcmp(name,wl3_ase_scratch_lists[i].field_name))return (ptrdiff_t)wl3_ase_scratch_lists[i].field+(i==3?field_shift:0);
    return -1;
}
const MethodInfo *wl3_ui_method_rva(Il2CppClass *c,const char *name,DWORD rva) {
    if(c==(Il2CppClass *)&array_class && !strcmp(name,"Clear") && rva==ARRAY_CLEAR_RVA && clear_found)return (const MethodInfo *)&clear_method;
    for(size_t i=0;i<WL3_ASE_SCRATCH_LISTS;++i)
        if(c==(Il2CppClass *)&pool_classes[i] && !strcmp(name,"Push") && rva==STACK_PUSH_RVA && push_found)
            return (const MethodInfo *)&push_methods[i];
    return NULL;
}
Il2CppClass *wl3_class(const char *ns,const char *name) {
    if(!strcmp(name,"AIBehaviour_NpcCombat.<RunAILogic>d__51"))return (Il2CppClass *)&search_class;
    if(!strcmp(name,"AILogicTempArrays"))return pools_found?(Il2CppClass *)&pools_class:NULL;
    if(!strcmp(ns,"UnityEngine.Networking") && !strcmp(name,"NetworkBehaviour"))return (Il2CppClass *)&behaviour_class;
    if(!strcmp(ns,"System") && !strcmp(name,"Array"))return (Il2CppClass *)&array_class;
    return NULL;
}
const MethodInfo *wl3_method(Il2CppClass *c,const char *name,int argc) {
    return c==(Il2CppClass *)&behaviour_class && !strcmp(name,"get_netId") && !argc && netid_found?(const MethodInfo *)&netid_method_object:NULL;
}
static int resolve(void) {
    field_count=0;netid_method=array_clear=NULL;
    for(size_t i=0;i<WL3_ASE_SCRATCH_LISTS;++i)push[i]=NULL;
    return post();
}
static void test_post(void) {
    CHECK(resolve() && netid_method==(const MethodInfo *)&netid_method_object && array_clear==(const MethodInfo *)&clear_method);
    for(size_t i=0;i<WL3_ASE_SCRATCH_LISTS;++i)CHECK(push[i]==(const MethodInfo *)&push_methods[i]);
    array_at=0;length_at=8;CHECK(resolve());
    length_at=0x10;CHECK(!resolve() && strstr(last_line,"keeps the base game's end"));
    array_at=0x18;length_at=0x20;CHECK(!resolve());
    array_at=0x10;length_at=0x18;field_shift=8;CHECK(!resolve());field_shift=0;
    push_found=0;CHECK(!resolve());push_found=1;
    netid_found=0;CHECK(!resolve() && strstr(last_line,"not resolved"));netid_found=1;
    clear_found=0;CHECK(!resolve() && strstr(last_line,"not resolved"));clear_found=1;
    pools_found=0;CHECK(!resolve() && strstr(last_line,"AILogicTempArrays=0000000000000000"));pools_found=1;
    exports_found=0;CHECK(!resolve() && strstr(last_line,"il2cpp_class_from_type=0000000000000000"));exports_found=1;
    CHECK(resolve());
    printf("PASS ai_search_end post-init: each list's field at its offset, its array and length 8 apart (with or "
           "without the boxed header), each pool's Push at the shared Stack.Push, AILogicTempArrays, the il2cpp field "
           "exports, Array.Clear and get_netId resolved; any miss fails the feature and the line names it\n");
}

/* ---- against the image ---------------------------------------------------------------------------------------- */
static int read_image(FILE *f,uint32_t rva,unsigned char *out,size_t n) {
    unsigned char header[4096];uint32_t pe,count,optional,i;
    if(_fseeki64(f,0,SEEK_SET) || fread(header,1,sizeof(header),f)!=sizeof(header))return 0;
    pe=*(uint32_t *)(header+0x3c);count=*(uint16_t *)(header+pe+6);optional=*(uint16_t *)(header+pe+20);
    for(i=0;i<count;i++) {
        unsigned char *s=header+pe+24+optional+40*i;uint32_t vsize=*(uint32_t *)(s+8),va=*(uint32_t *)(s+12),raw=*(uint32_t *)(s+20);
        if(rva>=va && rva+n<=va+vsize)return !_fseeki64(f,(long long)raw+(rva-va),SEEK_SET) && fread(out,1,n,f)==n;
    }
    return 0;
}
/* The base game's release block, VA 0x18117885A-0x181178A0E: each `call SimpleList.Clear` (0x1826DFFB0) after
 * `lea rcx,[rsi+field]`, and each `call Stack.Push` (0x1828A8950) after `mov rcx,[rcx+pool]` and
 * `mov rdx,[rsi+field]`. */
#define RELEASE_RVA 0x117885Au
#define RELEASE_LEN (0x1178A0Fu-RELEASE_RVA)
#define CLEAR_RVA 0x26DFFB0u
static uint32_t call_target(const unsigned char *b,uint32_t at) {return RELEASE_RVA+at+5u+*(const uint32_t *)(b+at+1);}
static int find_back(const unsigned char *b,uint32_t at,const unsigned char *op,size_t n,uint32_t window) {
    for(uint32_t k=at;k-- >0 && at-k<=window;)if(!memcmp(b+k,op,n))return (int)k;
    return -1;
}
static void release_matches_the_image(FILE *f) {
    static unsigned char b[RELEASE_LEN];
    static const unsigned char lea_rsi[]={0x48,0x8d,0x8e},mov_rdx_rsi[]={0x48,0x8b,0x96},mov_rcx8[]={0x48,0x8b,0x49},mov_rcx0[]={0x48,0x8b,0x09};
    int pushed[WL3_ASE_SCRATCH_LISTS]={0},cleared[WL3_ASE_SCRATCH_LISTS]={0},pushes_seen=0,unknown=0;
    CHECK(read_image(f,RELEASE_RVA,b,RELEASE_LEN));
    for(uint32_t at=0;at+5<=RELEASE_LEN;++at) {
        uint32_t target;int field_at,pool_at;size_t field,pool,i;
        if(b[at]!=0xE8)continue;
        target=call_target(b,at);
        if(target==CLEAR_RVA) {
            field_at=find_back(b,at,lea_rsi,3,12);
            if(field_at<0){++unknown;continue;}
            field=*(const uint32_t *)(b+field_at+3);
            for(i=0;i<WL3_ASE_SCRATCH_LISTS && wl3_ase_scratch_lists[i].field!=field;++i){}
            if(i==WL3_ASE_SCRATCH_LISTS)++unknown;else cleared[i]=1;
        } else if(target==STACK_PUSH_RVA) {
            field_at=find_back(b,at,mov_rdx_rsi,3,12);
            pool_at=field_at<0?-1:find_back(b,(uint32_t)field_at,mov_rcx8,3,24);
            if(pool_at>=0)pool=b[pool_at+3];
            else {pool_at=field_at<0?-1:find_back(b,(uint32_t)field_at,mov_rcx0,3,24);pool=0;}
            if(field_at<0 || pool_at<0){++unknown;continue;}
            field=*(const uint32_t *)(b+field_at+3);++pushes_seen;
            for(i=0;i<WL3_ASE_SCRATCH_LISTS && !(wl3_ase_scratch_lists[i].field==field && wl3_ase_scratch_lists[i].pool==pool);++i){}
            if(i==WL3_ASE_SCRATCH_LISTS)++unknown;else ++pushed[i];
        }
    }
    CHECK(pushes_seen==(int)WL3_ASE_SCRATCH_LISTS && !unknown);
    for(size_t i=0;i<WL3_ASE_SCRATCH_LISTS;++i)CHECK(pushed[i]==1 && cleared[i]==(int)wl3_ase_scratch_lists[i].clear);
}
static void test_image(const char *path) {
    FILE *f=NULL;unsigned char bytes[64];
    if(!path){printf("SKIP ai_search_end image checks: no GameAssembly.dll given\n");return;}
    if(fopen_s(&f,path,"rb") || !f){printf("FAIL ai_search_end: cannot open %s\n",path);++errors;return;}
    for(size_t i=0;i<WL3_COUNT(hooks);++i) {
        const wl3_site *s=&hooks[i].site;
        CHECK(s->length<=sizeof(bytes) && hooks[i].stolen>=5 && hooks[i].stolen<=s->length && !s->mask && !s->fixup_count);
        CHECK(read_image(f,s->rva,bytes,s->length) && !memcmp(bytes,s->expected,s->length));
    }
    release_matches_the_image(f);
    fclose(f);
    printf("PASS ai_search_end image: the MoveNext window matches byte for byte, and the scratch-list table is what the "
           "base game's own release block clears and pushes, pool for pool\n");
}

int main(int argc,char **argv) {
    test_rule();test_detour();test_post();test_image(argc>1?argv[1]:NULL);
    if(errors){printf("ai_search_end tests: %d failures of %d checks\n",errors,checks);return 1;}
    printf("PASS ai_search_end: %d checks\n",checks);
    return 0;
}
