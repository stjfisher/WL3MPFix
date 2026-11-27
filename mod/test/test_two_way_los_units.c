/* two_way_los_units: the pure pair cache (keys, invalidation, work order, decisions, stamps, fog cells) and the real
 * detours (FOWSystem.LateUpdate, FOWRenderers.UpdateNow, the door and cover triggers, the attack backstop, the
 * targeting readers' hooks and gates) driven against fake game objects and stubbed originals. The rule and the hooked test come from stubs here; their
 * agreement with two_way_los's real detour is test_two_way_los's.
 * Usage: test_two_way_los_units [GameAssembly.dll]: with the DLL, every hook and patch window must equal the image's
 * bytes. */
#define WL3_LU_TEST_STUBS
#define MAX_SEEN 7
#include "../src/features/two_way_los_logic.c"
#include "../src/features/two_way_los_units_logic.c"
#include "../src/features/two_way_los_units.c"
#define WL3_FC_TEST_STUBS
#include "../src/features/two_way_los_fog_copy_logic.c"
#include "../src/features/two_way_los_fog_copy.c"
_Static_assert(WL3_LU_PIECE_FLOOR_US>=1 && 4*WL3_LU_PIECE_FLOOR_US<=WL3_LU_FRAME_BUDGET_US,
               "the slice tests are written for a floor from 1 us to a quarter of the frame budget");
#include <math.h>
#include <stdarg.h>
#include <stdio.h>

static int errors,checks;
#define CHECK(x) do { ++checks; if(!(x)) {printf("FAIL two_way_los_units line %d: %s\n",__LINE__,#x); ++errors;} } while(0)

/* ---- framework and two_way_los stubs ---------------------------------------------------------------------------- */
static int units_active=1,doors_active=1,cover_active=1,cursor_active=1,lines_active=1,gamepad_active=1,panel_active=1,local=232;
static int fog_copy_active=1;
static char log_lines[16][512];
static int logs;
int wl3_feature_active(const wl3_feature *f) {
    return f==&two_way_los_units?units_active:f==&two_way_los_doors?doors_active:f==&two_way_los_cover?cover_active:
        f==&two_way_los_cursor?cursor_active:f==&two_way_los_lines?lines_active:f==&two_way_los_gamepad?gamepad_active:
        f==&two_way_los_panel?panel_active:f==&two_way_los_fog_copy?fog_copy_active:0;
}
void wl3_log(const char *fmt,...) {va_list a;va_start(a,fmt);vsnprintf(log_lines[logs%16],sizeof(log_lines[0]),fmt,a);va_end(a);++logs;}
int wl3_local_faction(void) {return local;}
static int local_test;
static wl3_config config;
int wl3_local_test(void) {return local_test;}
const wl3_config *wl3_settings(void) {return &config;}
bool wl3_is_player_faction(int f) {return f==0 || f==1 || f==232;}
static const char *last_log(void) {return logs?log_lines[(logs-1)%16]:"";}
static int logged_since(int mark,const char *text) {int i;for(i=mark;i<logs;++i)if(strstr(log_lines[i%16],text))return 1;return 0;}

/* ---- fake game objects ---------------------------------------------------------------------------------------- */
typedef struct { uint64_t q[0x600/8]; } object;
static void set_ptr(object *o,unsigned off,void *p) {memcpy((unsigned char *)o+off,&p,sizeof(p));}
static void set_int(object *o,unsigned off,int v) {memcpy((unsigned char *)o+off,&v,sizeof(v));}
static void set_float(object *o,unsigned off,float v) {memcpy((unsigned char *)o+off,&v,sizeof(v));}
static void set_byte(object *o,unsigned off,unsigned char v) {((unsigned char *)o)[off]=v;}
static float get_float(const object *o,unsigned off) {float v;memcpy(&v,(const unsigned char *)o+off,sizeof(v));return v;}
static void make_alive(object *o,int on) {set_ptr(o,OBJECT_NATIVE,on?(void *)o:NULL);}
static wl3_los_v3 v3(float x,float y,float z) {wl3_los_v3 v;v.x=x;v.y=y;v.z=z;return v;}
#define TRANSFORM_POSITION 0x20u
static void set_v3(object *o,unsigned off,wl3_los_v3 v) {memcpy((unsigned char *)o+off,&v,sizeof(v));}
static wl3_los_v3 get_v3(const void *o,unsigned off) {wl3_los_v3 v;memcpy(&v,(const unsigned char *)o+off,sizeof(v));return v;}

#define GRID_SIZE 24
#define CELL_M 0.75f
#define ORIGIN_X (-1.5f)
#define ORIGIN_Z (-0.75f)
#define FOG_LIT 0x5Au
#define FLOOR 27.0f
#define EYE_HEIGHT 1.0f
static object fow_obj,fow_obj2,*current_fow=&fow_obj;
static unsigned char raw[GRID_SIZE*GRID_SIZE*4],raw2[GRID_SIZE*GRID_SIZE*4],fog_r[GRID_SIZE*GRID_SIZE];
static unsigned char *fow_texture=raw;
static int fow_present,oracle_lies;
static size_t model_cell(float x,float z) {
    int ix=(int)rint((double)((x-ORIGIN_X)*(1.0f/CELL_M))),iz=(int)rint((double)((z-ORIGIN_Z)*(1.0f/CELL_M)));
    ix=ix<0?0:ix>GRID_SIZE-1?GRID_SIZE-1:ix;iz=iz<0?0:iz>GRID_SIZE-1?GRID_SIZE-1:iz;
    return (size_t)GRID_SIZE*(size_t)iz+(size_t)ix;
}
static void fog_into(unsigned char *buffer) {size_t i;for(i=0;i<GRID_SIZE*GRID_SIZE;++i)buffer[i*4]=fog_r[i];}
static void fog_reload(void) {fog_into(raw);}
static void fog_lit(float x,float z,int lit) {fog_r[model_cell(x,z)]=lit?(unsigned char)FOG_LIT:0;fog_reload();}
static unsigned char byte_at(const unsigned char *buffer,float x,float z) {return buffer[model_cell(x,z)*4];}
static unsigned char r_at(float x,float z) {return byte_at(raw,x,z);}
static void fow_fields(object *fow,unsigned char *buffer) {
    memset(fow,0,sizeof(*fow));
    set_int(fow,FOW_TEXTURE_SIZE,GRID_SIZE);set_int(fow,FOW_SIZE_MINUS_ONE,GRID_SIZE-1);
    set_float(fow,FOW_FACTOR,1.0f/CELL_M);set_float(fow,FOW_ORIGIN,ORIGIN_X);set_float(fow,FOW_ORIGIN+8,ORIGIN_Z);
    set_ptr(fow,FOW_RAW,buffer);set_int(fow,FOW_RAW+8,GRID_SIZE*GRID_SIZE);
}
static void make_fow(void) {
    memset(fog_r,0,sizeof(fog_r));fog_reload();memset(raw2,0,sizeof(raw2));
    fow_fields(&fow_obj,raw);fow_texture=raw;current_fow=&fow_obj;fow_present=1;oracle_lies=0;
}
static unsigned char *current_raw(void) {return (unsigned char *)F(void *,current_fow,FOW_RAW);}

typedef struct { object mob,eye,body,renderer,highlight; kind k; int hates,faction; } fake_unit;
static fake_unit pcs[3],npcs[5];
#define ZONES 2
static object zone_obj[ZONES],mobs_list[ZONES],mobs_array[ZONES];
static void *zone_ptrs[ZONES];
static int zone_count=1,zones_fail,net_ids=700;
static wl3_los_rule zone_rule[ZONES];
static fake_unit *all_units(size_t i) {return i<WL3_COUNT(pcs)?&pcs[i]:&npcs[i-WL3_COUNT(pcs)];}
#define UNIT_COUNT (WL3_COUNT(pcs)+WL3_COUNT(npcs))
static int zone_index(const void *zone) {int z;for(z=0;z<ZONES;++z)if(zone==&zone_obj[z])return z;return -1;}
static void relist(void) {
    int z;size_t i;
    for(z=0;z<ZONES;++z) {
        int n=0;
        for(i=0;i<UNIT_COUNT;++i) {
            fake_unit *u=all_units(i);
            if(F(void *,&u->mob,OBJECT_NATIVE) && F(void *,&u->mob,MOB_ZONE)==&zone_obj[z])set_ptr(&mobs_array[z],0x20+8u*(unsigned)n++,&u->mob);
        }
        set_int(&mobs_array[z],0x18,n);set_ptr(&mobs_list[z],0x10,&mobs_array[z]);set_int(&mobs_list[z],0x18,n);
        set_ptr(&zone_obj[z],WL3_LU_ZONE_MOBS,&mobs_list[z]);make_alive(&zone_obj[z],1);zone_ptrs[z]=&zone_obj[z];
    }
}
static void place(fake_unit *u,float x,float z) {
    set_v3(&u->eye,TRANSFORM_POSITION,v3(x,FLOOR+EYE_HEIGHT,z));set_v3(&u->body,TRANSFORM_POSITION,v3(x,FLOOR,z));
}
static void enlist(fake_unit *u,kind k,int hates,int faction,int zone,float x,float z) {
    memset(u,0,sizeof(*u));u->k=k;u->hates=hates;u->faction=faction;
    make_alive(&u->mob,1);make_alive(&u->eye,1);make_alive(&u->body,1);
    set_ptr(&u->mob,TARGET_CENTER,&u->eye);set_byte(&u->mob,MOB_IN_COMBAT,1);set_ptr(&u->mob,MOB_ZONE,&zone_obj[zone]);
    set_int(&u->mob,MOB_FACTION,faction);
    make_alive(&u->renderer,1);set_ptr(&u->renderer,RENDERER_TRANSFORM,&u->body);set_ptr(&u->highlight,HIGHLIGHT_TARGETABLE,&u->mob);
    if(k==KIND_NPC)set_ptr(&u->mob,NPC_RENDERER,&u->renderer);
    place(u,x,z);relist();
}
static void leave(fake_unit *u) {set_byte(&u->mob,MOB_IN_COMBAT,0);relist();}
static void set_state(fake_unit *u,unsigned char s) {set_byte(&u->mob,MOB_STATE,s);}

/* ---- the fake game functions ---------------------------------------------------------------------------------- */
static uint64_t clock_ms=10000,clock_us=1;
static uint64_t pair_cost_us=1,scan_cost_us,costs[16];
static uint64_t (*pair_cost_of)(void);
static size_t cost_count;
static int sight[UNIT_COUNT][UNIT_COUNT],zones_reads,hates_reads;
static struct { const void *party,*enemy;wl3_los_rule rule;wl3_los_v3 party_eye,enemy_eye; } calls[256];
static size_t call_count;
static uint64_t cost_now,shares_seen_at,late_seen_at,now_cost_ticks;
static int render_in_late;
static size_t unit_index(const void *mob) {size_t i;for(i=0;i<UNIT_COUNT;++i)if(&all_units(i)->mob==mob)return i;return UNIT_COUNT;}
static fake_unit *unit_of(const void *mob) {size_t i=unit_index(mob);return i<UNIT_COUNT?all_units(i):NULL;}
wl3_los_rule wl3_los_sight_rule(void *enemy) {
    fake_unit *u=unit_of(enemy);int z=u?zone_index(F(void *,&u->mob,MOB_ZONE)):-1;
    return z<0?WL3_LOS_OFF:zone_rule[z];
}
int wl3_los_downed_party(void *mob) {
    fake_unit *u=unit_of(mob);
    return u && wl3_los_downed(F(unsigned char,mob,MOB_STATE)) && (u->k==KIND_PC || wl3_is_player_faction(u->faction));
}
int wl3_los_shares_sight(void *party_unit,void *enemy,wl3_los_v3 party_eye,wl3_los_v3 enemy_eye,wl3_los_rule rule) {
    size_t p=unit_index(party_unit),e=unit_index(enemy);
    if(call_count<WL3_COUNT(calls)) {
        calls[call_count].party=party_unit;calls[call_count].enemy=enemy;calls[call_count].rule=rule;
        calls[call_count].party_eye=party_eye;calls[call_count].enemy_eye=enemy_eye;
    }
    clock_us+=pair_cost_of?pair_cost_of():call_count<cost_count?costs[call_count]:pair_cost_us;shares_seen_at=cost_now;
    ++call_count;
    return rule!=WL3_LOS_OFF && p<UNIT_COUNT && e<UNIT_COUNT && sight[p][e];
}
void wl3_los_set_attack_observer(wl3_los_attack_fn observer) {(void)observer;}
static void *fake_fow(void) {return fow_present?(void *)current_fow:NULL;}
static int fake_zones(zone_list *out) {
    ++zones_reads;clock_us+=scan_cost_us;
    if(zones_fail)return 0;
    out->items=zone_ptrs;out->count=zone_count;return 1;
}
static wl3_los_v3 fake_position(void *t) {return get_v3(t,TRANSFORM_POSITION);}
static kind fake_kind(void *mob) {fake_unit *u=unit_of(mob);return u?u->k:KIND_OTHER;}
static int fake_hates(void *npc) {fake_unit *u=unit_of(npc);++hates_reads;return u?u->hates:-1;}
static uint32_t fake_net_id(void *zone) {return (uint32_t)(net_ids+zone_index(zone));}
static bool fake_fog_visible(void *fow,wl3_los_v3 at) {return oracle_lies || ((unsigned char *)F(void *,fow,FOW_RAW))[model_cell(at.x,at.z)*4]!=0;}
static void fake_name(void *mob,char *out,size_t size) {(void)mob;strcpy_s(out,size,"unit");}
static uint64_t fake_now(void) {return clock_ms;}
static uint64_t fake_clock_us(void) {return clock_us;}

static int late_calls,now_calls,door_calls,cover_calls,reload_on_late,swap_on_late,throw_in_now;
static unsigned char now_saw,now_saw_texture;
static struct { void *object;float time;const MethodInfo *method;int state;void *attacker;int direction;bool silent,on_start; } last_call;
static bool cover_result=true;
static object cursor_obj,cursor_target,retarget_collider,retarget_highlight,pad_obj,node_obj,interactable_obj;
static void *highlight_cursor,*cursor_targetable,*late_cache_fow;
static const MethodInfo *highlight_method;
static int cursor_calls,highlight_calls,can_attack_calls,pad_calls,fog_calls;
static bool can_attack_result,fog_result;
static struct {
    void *cursor,*transform,*mob,*target,*ability;wl3_los_v3 at;bool set_target,set_mouse_over,flags[5];const MethodInfo *method;
} reader_call;
static struct { void *pad,*node,*interactable,*occupant;bool interactable_only,force;const MethodInfo *method; } pad_call;
static struct { void *fow;wl3_los_v3 at;const MethodInfo *method; } fog_call;
static void fake_late(void *fow,const MethodInfo *m) {
    ++late_calls;last_call.object=fow;last_call.method=m;late_cache_fow=(void *)cache_fow;late_seen_at=cost_now;
    if(render_in_late)now_detour(&npcs[0].renderer,1.0f,NULL);
    if(reload_on_late){fog_into(fow==&fow_obj2?raw2:fow_texture);set_byte((object *)fow,FOW_JOBS_RUNNING,0);reload_on_late=0;}
    if(swap_on_late){fog_into(raw2);set_ptr(&fow_obj,FOW_RAW,raw2);fow_texture=raw2;swap_on_late=0;}
}
static void fake_now_original(void *renderer,float time,const MethodInfo *m) {
    wl3_los_v3 at=get_v3(F(void *,renderer,RENDERER_TRANSFORM),TRANSFORM_POSITION);
    ++now_calls;last_call.object=renderer;last_call.time=time;last_call.method=m;cost_now+=now_cost_ticks;
    now_saw=current_raw()[model_cell(at.x,at.z)*4];now_saw_texture=raw[model_cell(at.x,at.z)*4];
    if(throw_in_now)RaiseException(0xE0000001u,0,0,NULL);
}
static void fake_door(void *door,const MethodInfo *m) {++door_calls;last_call.object=door;last_call.method=m;}
static bool fake_cover(void *c,int state,void *attacker,int direction,bool silent,bool on_start,const MethodInfo *m) {
    ++cover_calls;last_call.object=c;last_call.state=state;last_call.attacker=attacker;last_call.direction=direction;
    last_call.silent=silent;last_call.on_start=on_start;last_call.method=m;
    return cover_result;
}

static void *fake_get_highlight(void *cursor,void *transform,const MethodInfo *m) {
    size_t i;
    ++highlight_calls;highlight_cursor=cursor;highlight_method=m;
    if(transform==&retarget_collider)return &retarget_highlight;
    for(i=0;i<UNIT_COUNT;++i)if(transform==&all_units(i)->body)return &all_units(i)->highlight;
    return NULL;
}
/* SetCurrentTransform keeps currentTargetable and replaces it only when setTarget. */
static void *fake_cursor_original(void *cursor,wl3_los_v3 hit,void *transform,bool set_target,bool set_mouse_over,
                                  const MethodInfo *m) {
    ++cursor_calls;reader_call.cursor=cursor;reader_call.transform=transform;reader_call.at=hit;
    reader_call.set_target=set_target;reader_call.set_mouse_over=set_mouse_over;reader_call.method=m;
    if(set_target)cursor_targetable=transform?&cursor_target:NULL;
    return cursor_targetable;
}
static void fake_pad_node(void *pad,void *node,bool interactable_only,void *interactable,void *occupant,bool force,
                          const MethodInfo *m) {
    ++pad_calls;pad_call.pad=pad;pad_call.node=node;pad_call.interactable_only=interactable_only;
    pad_call.interactable=interactable;pad_call.occupant=occupant;pad_call.force=force;pad_call.method=m;
}
static bool fake_fog_is_visible(void *fow,wl3_los_v3 at,const MethodInfo *m) {
    ++fog_calls;fog_call.fow=fow;fog_call.at=at;fog_call.method=m;
    return fog_result;
}
static DWORD rva_asked;
static bool fake_can_attack(void *mob,void *target,wl3_los_v3 at,bool ap,bool faction,bool aoe,bool melee,bool active,
                            void *ability,const MethodInfo *m);
void *wl3_rva(DWORD rva) {
    rva_asked=rva;
    return rva==CAN_ATTACK_RVA?(void *)fake_can_attack:rva==GET_HIGHLIGHT_RVA?(void *)fake_get_highlight:
        rva==FOG_IS_VISIBLE_RVA?(void *)fake_fog_is_visible:NULL;
}
static bool fake_can_attack(void *mob,void *target,wl3_los_v3 at,bool ap,bool faction,bool aoe,bool melee,bool active,
                            void *ability,const MethodInfo *m) {
    ++can_attack_calls;reader_call.mob=mob;reader_call.target=target;reader_call.at=at;reader_call.ability=ability;
    reader_call.flags[0]=ap;reader_call.flags[1]=faction;reader_call.flags[2]=aoe;reader_call.flags[3]=melee;
    reader_call.flags[4]=active;reader_call.method=m;
    return can_attack_result;
}

/* ---- the fog copy's fakes ------------------------------------------------------------------------------------ */
static uint64_t copy_clock_step;
static uint64_t copy_clock_us(void) {return clock_us+=copy_clock_step;}
static uint32_t day_ms=61200000u;
static unsigned day_reads;
static uint32_t fake_ms_of_day(void) {++day_reads;return day_ms;}
static struct { int calls; void *fow; const MethodInfo *method; void *field; } disabled;
static void fake_disable(void *fow,const MethodInfo *m) {
    ++disabled.calls;disabled.fow=fow;disabled.method=m;disabled.field=F(void *,fow,FOW_RAW);
}
static object other_fogs[WL3_FC_MAX_PARKED+2];
static unsigned char other_textures[WL3_FC_MAX_PARKED+2][GRID_SIZE*GRID_SIZE*4];
static int allocs,frees,alloc_fails;
static void *last_freed;
static void *fake_alloc(size_t n) {++allocs;return alloc_fails?NULL:malloc(n);}
static void fake_dealloc(void *p) {
    size_t i;int pointed=p==F(void *,&fow_obj,FOW_RAW) || p==F(void *,&fow_obj2,FOW_RAW);
    for(i=0;i<WL3_COUNT(other_fogs);++i)pointed|=p==F(void *,&other_fogs[i],FOW_RAW);
    CHECK(p && !pointed);
    ++frees;last_freed=p;free(p);
}
static void fog_copy_reset(void) {
    size_t i;
    free(held.copy);memset(&held,0,sizeof(held));
    for(i=0;i<WL3_FC_MAX_PARKED;++i)free(parked[i].copy);
    memset(parked,0,sizeof(parked));parked_logged=0;switched_off=0;points=releases=0;refused_fow=NULL;
    set_ptr(&fow_obj2,FOW_RAW,NULL);memset(other_fogs,0,sizeof(other_fogs));
    memset(&copy_cost,0,sizeof(copy_cost));memset(&reloads,0,sizeof(reloads));memset(&disabled,0,sizeof(disabled));
    late_observer=NULL;fog_copy_active=1;copy_clock_step=0;day_reads=0;allocs=frees=alloc_fails=0;last_freed=NULL;
    env.clock_us=copy_clock_us;env.ms_of_day=fake_ms_of_day;env.alloc=fake_alloc;env.dealloc=fake_dealloc;
    disable_original=fake_disable;
}

static void setup(void) {
    size_t i;
    for(i=0;i<UNIT_COUNT;++i)memset(all_units(i),0,sizeof(fake_unit));
    memset(zone_obj,0,sizeof(zone_obj));zone_count=1;zones_fail=0;relist();
    for(i=0;i<ZONES;++i)zone_rule[i]=WL3_LOS_OR;
    make_fow();memset(sight,0,sizeof(sight));
    units_active=doors_active=cover_active=cursor_active=lines_active=gamepad_active=panel_active=1;local=232;pair_cost_us=1;scan_cost_us=0;cost_count=0;call_count=0;pair_cost_of=NULL;
    slice_rule=WL3_LU_SLICE_DEAREST;local_test=0;memset(&config,0,sizeof(config));
    late_calls=now_calls=door_calls=cover_calls=reload_on_late=swap_on_late=throw_in_now=0;cover_result=true;
    zones_reads=hates_reads=0;
    wl3_lu_reset(&cache);memset(&stamps,0,sizeof(stamps));stamped_fow=stamped_buffer=NULL;cache_fow=&fow_obj;memset(&lines,0,sizeof(lines));
    capacity_lines=cell_lines=0;hates_until=0;hates_count=0;last_tick_ms=0;follower=NULL;
    late_original=fake_late;now_original=fake_now_original;door_original=fake_door;cover_original=fake_cover;
    cursor_original=fake_cursor_original;pad_node_original=fake_pad_node;rva_asked=0;
    memset(&reader_call,0,sizeof(reader_call));memset(&pad_call,0,sizeof(pad_call));memset(&fog_call,0,sizeof(fog_call));
    memset(&retarget_highlight,0,sizeof(retarget_highlight));highlight_cursor=cursor_targetable=late_cache_fow=NULL;
    highlight_method=NULL;cursor_calls=highlight_calls=can_attack_calls=pad_calls=fog_calls=0;can_attack_result=fog_result=true;
    game.fow=fake_fow;game.zones=fake_zones;game.position=fake_position;game.kind_of=fake_kind;game.hates_party=fake_hates;
    game.net_id=fake_net_id;game.fog_visible=fake_fog_visible;game.name=fake_name;game.now=fake_now;game.clock_us=fake_clock_us;
    fog_copy_reset();
}
static void tick(void) {late_detour(current_fow,(const MethodInfo *)(uintptr_t)0x55);}
static void settle(void) {int i;for(i=0;i<8;++i){tick();clock_ms+=16;}}
static void render(fake_unit *u) {now_detour(&u->renderer,1.0f,(const MethodInfo *)(uintptr_t)0x66);}
static wl3_lu_side side_of(const fake_unit *u) {
    return u->k==KIND_NPC && u->hates==1 && !wl3_is_player_faction(u->faction)?WL3_LU_ENEMY:WL3_LU_PARTY;
}
static int slot(fake_unit *u) {return wl3_lu_find(&cache,side_of(u),&u->mob);}
static int current(fake_unit *p,fake_unit *e) {int a=slot(p),b=slot(e);return a>=0 && b>=0 && wl3_lu_pair_current(&cache,(size_t)a,(size_t)b);}
static int result_of(fake_unit *p,fake_unit *e) {int a=slot(p),b=slot(e);return a>=0 && b>=0?cache.pair[a][b].result:-2;}
static wl3_lu_decision decision(fake_unit *e) {int b=slot(e);return b>=0?cache.enemy[b].decision:WL3_LU_FOG;}
static void shares(fake_unit *p,fake_unit *e,int on) {sight[unit_index(&p->mob)][unit_index(&e->mob)]=on;}
static size_t calls_with(fake_unit *e) {size_t i,n=0;for(i=0;i<call_count && i<WL3_COUNT(calls);++i)n+=calls[i].enemy==&e->mob;return n;}
static void two_by_three(void) {
    setup();
    enlist(&pcs[0],KIND_PC,0,232,0,3.0f,3.0f);enlist(&pcs[1],KIND_PC,0,1,0,3.0f,6.0f);
    enlist(&npcs[0],KIND_NPC,1,2,0,6.0f,3.0f);enlist(&npcs[1],KIND_NPC,1,2,0,6.0f,9.0f);enlist(&npcs[2],KIND_NPC,1,2,0,9.0f,9.0f);
    settle();call_count=0;
}
static void two_fights(void) {
    two_by_three();zone_count=2;
    enlist(&pcs[2],KIND_PC,0,0,1,10.0f,3.0f);enlist(&npcs[3],KIND_NPC,1,2,1,10.0f,6.0f);settle();call_count=0;
}
static void draw_npc0(void) {shares(&pcs[0],&npcs[0],1);wl3_lu_blockers_changed(&cache,WL3_LU_BY_DOOR);tick();}

/* ---- fog cells and stamps -------------------------------------------------------------------------------------- */
static void round_to_int_ties_to_even(void) {
    int k,mismatches=0;
    for(k=-40;k<=40;++k) {
        float half=(float)k*0.5f,off=(float)k*0.37f;
        mismatches+=wl3_lu_round_to_int(half)!=(int)rint((double)half);
        mismatches+=wl3_lu_round_to_int(off)!=(int)rint((double)off);
    }
    CHECK(!mismatches);
}
static void cell_is_fog_system_is_visible_cell(void) {
    wl3_lu_grid g;unsigned char *r;int i,j,mismatches=0;
    setup();CHECK(grid_of(&fow_obj,&g,&r) && r==raw);
    for(i=-8;i<=GRID_SIZE*3+8;++i)for(j=-8;j<=GRID_SIZE*3+8;++j) {
        float x=ORIGIN_X+(float)i*CELL_M/3.0f,z=ORIGIN_Z+(float)j*CELL_M/3.0f+CELL_M/8.0f;
        mismatches+=wl3_lu_cell(&g,x,z)!=model_cell(x,z);
    }
    CHECK(!mismatches);
    set_byte(&fow_obj,FOW_DISPOSED,1);CHECK(!grid_of(&fow_obj,&g,&r));
    set_byte(&fow_obj,FOW_DISPOSED,0);set_int(&fow_obj,FOW_RAW+8,0);CHECK(!grid_of(&fow_obj,&g,&r));
}
static void footprint_covers_the_units_squares(void) {
    wl3_lu_grid g;unsigned char *r;size_t cells[256],n,i,j;int shape;wl3_los_v3 at=v3(5.1f,FLOOR,4.9f);
    setup();(void)grid_of(&fow_obj,&g,&r);
    for(shape=0;shape<=3;++shape) {
        float half=wl3_lu_half_extent(shape);int covered=1,inside=1;
        n=wl3_lu_footprint(&g,at,half,cells,WL3_COUNT(cells));
        for(i=0;i<n;++i) {
            float cx=ORIGIN_X+(float)(cells[i]%GRID_SIZE)*CELL_M,cz=ORIGIN_Z+(float)(cells[i]/GRID_SIZE)*CELL_M;
            inside&=fabsf(cx-at.x)<half+CELL_M/2 && fabsf(cz-at.z)<half+CELL_M/2;
        }
        for(i=0;i<GRID_SIZE*GRID_SIZE;++i) {
            float cx=ORIGIN_X+(float)(i%GRID_SIZE)*CELL_M,cz=ORIGIN_Z+(float)(i/GRID_SIZE)*CELL_M;int listed=0;
            if(fabsf(cx-at.x)>=half+CELL_M/2 || fabsf(cz-at.z)>=half+CELL_M/2)continue;
            for(j=0;j<n;++j)listed|=cells[j]==i;
            covered&=listed;
        }
        CHECK(n && inside && covered);
    }
    CHECK(wl3_lu_half_extent(1)>wl3_lu_half_extent(0) && wl3_lu_half_extent(2)>wl3_lu_half_extent(1));
    CHECK(wl3_lu_footprint(&g,at,wl3_lu_half_extent(2),cells,2)==2);
}
static void stamps_light_and_restore_the_fogs_bytes(void) {
    size_t want[3],n;unsigned char before[sizeof(raw)];
    setup();fog_lit(1.5f,1.5f,1);memcpy(before,raw,sizeof(raw));
    want[0]=model_cell(1.5f,1.5f);want[1]=model_cell(3.0f,3.0f);want[2]=model_cell(4.5f,3.0f);
    n=wl3_lu_sort_cells(want,3);
    CHECK(wl3_lu_stamp_apply(&stamps,want,n,raw,GRID_SIZE*GRID_SIZE)==3 && stamps.n==3);
    CHECK(r_at(3.0f,3.0f)==WL3_LU_STAMPED && r_at(4.5f,3.0f)==WL3_LU_STAMPED && r_at(1.5f,1.5f)==WL3_LU_STAMPED);
    CHECK(wl3_lu_fog_byte(&stamps,model_cell(3.0f,3.0f),raw)==0 && wl3_lu_fog_byte(&stamps,model_cell(1.5f,1.5f),raw)==FOG_LIT);
    CHECK(wl3_lu_stamped(&stamps,model_cell(3.0f,3.0f)) && !wl3_lu_stamped(&stamps,model_cell(6.0f,3.0f)));
    CHECK(wl3_lu_stamp_apply(&stamps,want,n,raw,GRID_SIZE*GRID_SIZE)==0);
    CHECK(wl3_lu_stamp_apply(&stamps,NULL,0,raw,GRID_SIZE*GRID_SIZE)==3 && !stamps.n && !memcmp(raw,before,sizeof(raw)));
    CHECK(wl3_lu_stamp_one(&stamps,model_cell(3.0f,3.0f),raw,GRID_SIZE*GRID_SIZE) &&
          !wl3_lu_stamp_one(&stamps,model_cell(3.0f,3.0f),raw,GRID_SIZE*GRID_SIZE) && stamps.n==1);
    CHECK(!wl3_lu_stamp_one(&stamps,GRID_SIZE*GRID_SIZE,raw,GRID_SIZE*GRID_SIZE));
    fog_reload();wl3_lu_stamps_forget(&stamps);
    CHECK(!stamps.n && wl3_lu_stamp_apply(&stamps,NULL,0,raw,GRID_SIZE*GRID_SIZE)==0 && !memcmp(raw,before,sizeof(raw)));
}
static void stamps_beyond_capacity_are_dropped(void) {
    static size_t want[WL3_LU_MAX_STAMPS+2],big=WL3_LU_MAX_STAMPS+2;static unsigned char wide[(WL3_LU_MAX_STAMPS+2)*4];size_t i;
    memset(&stamps,0,sizeof(stamps));
    for(i=0;i<big;++i)want[i]=i;
    (void)wl3_lu_stamp_apply(&stamps,want,big,wide,big);
    CHECK(stamps.n==WL3_LU_MAX_STAMPS && stamps.dropped==2 && wide[(big-1)*4]==0);
    CHECK(!wl3_lu_stamp_one(&stamps,big+1,wide,big+2) && stamps.dropped==3);
    memset(&stamps,0,sizeof(stamps));
}
static void the_fogs_own_reading_ignores_the_stamps(void) {
    int stamped;
    two_by_three();fog_lit(6.0f,9.0f,1);draw_npc0();
    CHECK(wl3_lu_fog_visible_at(v3(6.0f,FLOOR,3.0f),&stamped)==0 && stamped && fake_fog_visible(&fow_obj,v3(6.0f,FLOOR,3.0f)));
    CHECK(wl3_lu_fog_visible_at(v3(6.0f,FLOOR,9.0f),&stamped)==1 && !stamped);
    CHECK(wl3_lu_fog_visible_at(v3(1.5f,FLOOR,9.0f),&stamped)==0 && !stamped);
    units_active=0;CHECK(wl3_lu_fog_visible_at(v3(6.0f,FLOOR,3.0f),&stamped)==-1 && !stamped);
    units_active=1;fow_present=0;CHECK(wl3_lu_fog_visible_at(v3(6.0f,FLOOR,3.0f),&stamped)==-1);
}
static void test_cells_and_stamps(void) {
    round_to_int_ties_to_even();cell_is_fog_system_is_visible_cell();footprint_covers_the_units_squares();
    stamps_light_and_restore_the_fogs_bytes();stamps_beyond_capacity_are_dropped();the_fogs_own_reading_ignores_the_stamps();
    printf("PASS two_way_los_units fog cells: Mathf.RoundToInt's ties to even, FOWSystem.IsVisible's cell over a grid with "
           "an unequal origin (clamped at the edges, disposed or empty texture refused), a footprint covering every cell "
           "under 1x1, 3x3, 5x5 and 3x5 units; stamps light wanted cells, restore the fog's own byte when no longer "
           "wanted, keep it readable under a stamp, are forgotten without a write after a reload, and drop beyond their "
           "capacity; the fog's own reading at a position ignores the stamps and says whether one is there\n");
}

/* ---- keys and invalidation, one trigger at a time ----------------------------------------------------------- */
static int every_pair_current(void) {
    size_t p,e;int all=1;
    for(p=0;p<2;++p)for(e=0;e<3;++e)all&=current(&pcs[p],&npcs[e]);
    return all;
}
static int none_current(void) {
    size_t p,e;int any=0;
    for(p=0;p<2;++p)for(e=0;e<3;++e)any|=current(&pcs[p],&npcs[e]);
    return !any;
}
static void computed_pairs_stay_current_while_nothing_changes(void) {
    two_by_three();
    CHECK(every_pair_current());
    settle();CHECK(every_pair_current() && !call_count);
}
static void a_walker_inside_its_square_keeps_its_pairs(void) {
    two_by_three();
    place(&npcs[0],6.0f+WL3_LU_SQUARE_M/4,3.0f);tick();clock_ms+=16;
    place(&npcs[0],6.0f+WL3_LU_SQUARE_M/3,3.0f);tick();
    CHECK(every_pair_current() && !call_count);
}
static void observe_now(void) {
    static wl3_lu_seen seen[MAX_SEEN];scan_state st;memset(&st,0,sizeof(st));st.out=seen;
    if(scan(&st,clock_ms))(void)wl3_lu_observe(&cache,seen,st.n,NULL,0,NULL);
}
static void a_walker_entering_a_square_invalidates_only_its_pairs(void) {
    int a,b,others;
    two_by_three();
    place(&npcs[0],6.0f+WL3_LU_SQUARE_M,3.0f);observe_now();
    a=current(&pcs[0],&npcs[0]);b=current(&pcs[1],&npcs[0]);
    others=current(&pcs[0],&npcs[1]) && current(&pcs[0],&npcs[2]) && current(&pcs[1],&npcs[1]) && current(&pcs[1],&npcs[2]);
    CHECK(!a && !b && others);
    tick();CHECK(every_pair_current() && calls_with(&npcs[0])==2 && call_count==2);
}
static void a_correction_inside_the_square_counts_once_it_stops(void) {
    two_by_three();
    place(&pcs[0],3.0f+WL3_LU_SQUARE_M/4,3.0f);tick();clock_ms+=16;
    CHECK(every_pair_current());
    tick();
    CHECK(every_pair_current() && call_count==3 && calls_with(&npcs[0])==1);
}
static void a_twitch_below_the_settle_distance_is_ignored(void) {
    two_by_three();
    place(&pcs[0],3.0f+WL3_LU_SETTLE_M/2,3.0f);settle();
    CHECK(every_pair_current() && !call_count);
}
static void a_push_or_warp_to_another_square_counts(void) {
    two_by_three();
    place(&pcs[1],3.0f+3*WL3_LU_SQUARE_M,6.0f+2*WL3_LU_SQUARE_M);tick();
    CHECK(every_pair_current() && call_count==3);
}
static void a_door_or_cover_change_invalidates_every_fight(void) {
    two_fights();
    CHECK(current(&pcs[2],&npcs[3]) && every_pair_current());
    wl3_lu_blockers_changed(&cache,WL3_LU_BY_DOOR);
    CHECK(none_current() && !current(&pcs[2],&npcs[3]));
}
static void a_unit_entering_or_leaving_one_fight_leaves_the_other_alone(void) {
    two_fights();
    CHECK(every_pair_current() && current(&pcs[0],&npcs[3]) && current(&pcs[2],&npcs[0]));
    leave(&pcs[2]);observe_now();
    CHECK(every_pair_current() && !current(&pcs[0],&npcs[3]) && slot(&pcs[2])<0);
    tick();enlist(&pcs[2],KIND_PC,0,0,1,10.0f,3.0f);observe_now();
    CHECK(every_pair_current() && !current(&pcs[1],&npcs[3]) && result_of(&pcs[2],&npcs[0])==-1);
}
static void a_change_in_a_party_units_fight_invalidates_its_pairs_in_every_fight(void) {
    two_fights();
    CHECK(current(&pcs[2],&npcs[0]));
    set_state(&npcs[3],WL3_LOS_UNCONSCIOUS);observe_now();
    CHECK(!current(&pcs[2],&npcs[0]) && every_pair_current());
}
static void a_unit_changing_fights_invalidates_both(void) {
    two_fights();
    set_ptr(&npcs[0].mob,MOB_ZONE,&zone_obj[1]);relist();observe_now();
    CHECK(!current(&pcs[0],&npcs[1]) && !current(&pcs[2],&npcs[3]) && cache.enemy[slot(&npcs[0])].zone==cache.enemy[slot(&npcs[3])].zone);
}
static void a_new_unit_invalidates_its_fight(void) {
    two_by_three();
    enlist(&pcs[2],KIND_PC,0,0,0,1.5f,9.0f);observe_now();
    CHECK(none_current() && result_of(&pcs[2],&npcs[0])==-1);
}
static void a_unit_leaving_invalidates_its_fight(void) {
    two_by_three();
    leave(&pcs[1]);observe_now();
    CHECK(slot(&pcs[1])<0 && !current(&pcs[0],&npcs[0]) && !current(&pcs[0],&npcs[2]));
}
static void a_unit_dying_leaves_the_fight(void) {
    two_by_three();
    set_state(&npcs[1],WL3_LOS_DEAD);observe_now();
    CHECK(slot(&npcs[1])<0 && !current(&pcs[0],&npcs[0]) && !current(&pcs[1],&npcs[2]));
}
static int pairs_current_of(fake_unit *p) {size_t e;int all=1;for(e=0;e<3;++e)all&=current(p,&npcs[e]);return all;}
static void a_downed_party_unit_leaves_the_cache_until_it_gets_up(void) {
    two_by_three();
    set_state(&pcs[0],WL3_LOS_INCAPACITATED);observe_now();
    CHECK(slot(&pcs[0])<0 && none_current());
    tick();CHECK(pairs_current_of(&pcs[1]) && slot(&pcs[0])<0 && call_count==3 && calls[0].party==&pcs[1].mob);
    set_state(&pcs[0],WL3_LOS_UNCONSCIOUS);observe_now();CHECK(slot(&pcs[0])<0 && pairs_current_of(&pcs[1]));
    set_state(&pcs[0],0);observe_now();CHECK(slot(&pcs[0])>=0 && none_current());
    tick();CHECK(every_pair_current());
    enlist(&npcs[4],KIND_NPC,0,232,0,1.5f,1.5f);set_state(&npcs[4],WL3_LOS_UNCONSCIOUS);
    observe_now();CHECK(slot(&npcs[4])<0 && every_pair_current());
}
static void a_downed_enemy_stays_and_invalidates_its_fight(void) {
    two_by_three();
    set_state(&npcs[0],WL3_LOS_UNCONSCIOUS);observe_now();
    CHECK(slot(&npcs[0])>=0 && cache.enemy[slot(&npcs[0])].down && none_current());
    tick();CHECK(every_pair_current());
    set_state(&npcs[0],0);observe_now();CHECK(slot(&npcs[0])>=0 && !cache.enemy[slot(&npcs[0])].down && none_current());
}
static void a_fight_without_units_ends_with_its_counters(void) {
    wl3_lu_zone ended[WL3_LU_MAX_ZONES];size_t n_ended=0;static wl3_lu_seen seen[MAX_SEEN];scan_state st;size_t i;
    two_by_three();
    for(i=0;i<WL3_COUNT(pcs);++i)set_byte(&pcs[i].mob,MOB_IN_COMBAT,0);
    for(i=0;i<WL3_COUNT(npcs);++i)set_byte(&npcs[i].mob,MOB_IN_COMBAT,0);
    relist();memset(&st,0,sizeof(st));st.out=seen;(void)scan(&st,clock_ms);
    (void)wl3_lu_observe(&cache,seen,st.n,ended,WL3_COUNT(ended),&n_ended);
    CHECK(n_ended==1 && ended[0].id==(uint32_t)net_ids && ended[0].stats.recomputes==6 && ended[0].stats.frames && !cache.zone[0].zone);
    two_by_three();
    for(i=0;i<WL3_COUNT(npcs);++i)set_byte(&npcs[i].mob,MOB_IN_COMBAT,0);
    for(i=0;i<WL3_COUNT(pcs);++i)set_byte(&pcs[i].mob,MOB_IN_COMBAT,0);
    relist();tick();
    CHECK(strstr(last_log(),"fight zone=700 ended") && strstr(last_log(),"recomputes=6") && strstr(last_log(),"slice=dearest"));
}
static void a_unit_without_a_slot_claims_no_fight(void) {
    static wl3_lu_seen seen[WL3_LU_MAX_ENEMIES+1];static char dummy[WL3_LU_MAX_ENEMIES+1];
    wl3_lu_zone ended[WL3_LU_MAX_ZONES];size_t i,n_ended=0,k;int claimed=0;
    wl3_lu_reset(&cache);
    for(i=0;i<WL3_LU_MAX_ENEMIES+1;++i) {
        memset(&seen[i],0,sizeof(seen[i]));seen[i].mob=&dummy[i];seen[i].side=WL3_LU_ENEMY;seen[i].rule_on=1;
        seen[i].zone=&zone_obj[i<WL3_LU_MAX_ENEMIES?0:1];
    }
    for(k=0;k<2;++k) {
        wl3_lu_changes ch=wl3_lu_observe(&cache,seen,WL3_LU_MAX_ENEMIES+1,ended,WL3_COUNT(ended),&n_ended);
        CHECK(ch.over_capacity==1 && !n_ended && !cache.party_left_out);
    }
    for(i=0;i<WL3_LU_MAX_ZONES;++i)claimed|=cache.zone[i].zone==&zone_obj[1];
    CHECK(!claimed);
}
static wl3_lu_stats *stats_of(int z) {int i;for(i=0;i<WL3_LU_MAX_ZONES;++i)if(cache.zone[i].zone==&zone_obj[z])return &cache.zone[i].stats;return NULL;}
static void each_trigger_is_counted_apart(void) {
    wl3_lu_stats before;object door,cover,obstacle;
    two_fights();before=*stats_of(0);
    door_detour(&door,NULL);(void)cover_detour(&cover,1,NULL,0,false,false,NULL);on_obstacle_blockers(&obstacle);
    CHECK(stats_of(0)->counter_moves[WL3_LU_BY_DOOR]==before.counter_moves[WL3_LU_BY_DOOR]+1 &&
          stats_of(0)->counter_moves[WL3_LU_BY_COVER]==before.counter_moves[WL3_LU_BY_COVER]+1 &&
          stats_of(0)->counter_moves[WL3_LU_BY_OBSTACLE]==before.counter_moves[WL3_LU_BY_OBSTACLE]+1 &&
          stats_of(0)->counter_moves[WL3_LU_BY_UNIT]==before.counter_moves[WL3_LU_BY_UNIT]);
    CHECK(stats_of(1)->counter_moves[WL3_LU_BY_DOOR]==1 && stats_of(1)->counter_moves[WL3_LU_BY_COVER]==1);
    before=*stats_of(0);leave(&npcs[2]);observe_now();
    CHECK(stats_of(0)->counter_moves[WL3_LU_BY_UNIT]==before.counter_moves[WL3_LU_BY_UNIT]+1 &&
          stats_of(0)->counter_moves[WL3_LU_BY_DOOR]==before.counter_moves[WL3_LU_BY_DOOR]);
}
static void test_keys(void) {
    computed_pairs_stay_current_while_nothing_changes();a_walker_inside_its_square_keeps_its_pairs();
    a_walker_entering_a_square_invalidates_only_its_pairs();a_correction_inside_the_square_counts_once_it_stops();
    a_twitch_below_the_settle_distance_is_ignored();a_push_or_warp_to_another_square_counts();
    a_door_or_cover_change_invalidates_every_fight();a_unit_entering_or_leaving_one_fight_leaves_the_other_alone();
    a_change_in_a_party_units_fight_invalidates_its_pairs_in_every_fight();a_unit_changing_fights_invalidates_both();
    a_new_unit_invalidates_its_fight();a_unit_leaving_invalidates_its_fight();a_unit_dying_leaves_the_fight();
    a_downed_party_unit_leaves_the_cache_until_it_gets_up();a_downed_enemy_stays_and_invalidates_its_fight();
    a_fight_without_units_ends_with_its_counters();
    a_unit_without_a_slot_claims_no_fight();each_trigger_is_counted_apart();
    printf("PASS two_way_los_units keys: a pair stays current until a key part moves; a walker inside its square keeps "
           "its pairs and invalidates only its own on entering another; a correction inside the square counts once the "
           "unit stops, a twitch under the settle distance doesn't, a push or warp does; a door or cover change "
           "invalidates every fight; a unit entering, leaving, dying, going down or getting up invalidates the pairs of "
           "its fight's units in every fight, and a unit changing fights both fights'; a downed party unit (unconscious "
           "or incapacitated, a Pc or a player faction's NPC) leaves the cache until it gets up, a downed enemy stays; "
           "a fight without units ends with "
           "its counters logged; a unit without a slot claims no fight slot; each fight counts its counter's moves by "
           "trigger (units, door, cover, obstacle)\n");
}

/* ---- the work order and the frame budget ----------------------------------------------------------------------- */
static void nearest_first_when_invalidated_together(void) {
    setup();
    enlist(&pcs[0],KIND_PC,0,232,0,3.0f,3.0f);
    enlist(&npcs[0],KIND_NPC,1,2,0,9.0f,3.0f);enlist(&npcs[1],KIND_NPC,1,2,0,4.5f,3.0f);enlist(&npcs[2],KIND_NPC,1,2,0,6.0f,6.0f);
    tick();
    CHECK(call_count==3 && calls[0].enemy==&npcs[1].mob && calls[1].enemy==&npcs[2].mob && calls[2].enemy==&npcs[0].mob);
}
static void most_recently_invalidated_first(void) {
    two_by_three();pair_cost_us=WL3_LU_FRAME_BUDGET_US;
    place(&npcs[2],9.0f+WL3_LU_SQUARE_M,9.0f);observe_now();clock_ms+=16;
    place(&npcs[1],6.0f+WL3_LU_SQUARE_M,9.0f);observe_now();
    tick();
    CHECK(call_count==1 && calls[0].enemy==&npcs[1].mob);
    tick();CHECK(call_count==2 && calls[1].enemy==&npcs[1].mob);
    tick();CHECK(call_count==3 && calls[2].enemy==&npcs[2].mob);
}
static void a_party_unit_entering_goes_first_and_keeps_the_enemies_decisions(void) {
    two_by_three();draw_npc0();pair_cost_us=WL3_LU_FRAME_BUDGET_US;
    enlist(&pcs[2],KIND_PC,0,0,0,1.5f,9.0f);call_count=0;tick();
    CHECK(call_count==1 && calls[0].party==&pcs[2].mob);
    CHECK(decision(&npcs[0])==WL3_LU_DRAWN && decision(&npcs[1])==WL3_LU_HIDDEN && decision(&npcs[2])==WL3_LU_HIDDEN);
    tick();tick();CHECK(decision(&npcs[1])==WL3_LU_HIDDEN && decision(&npcs[2])==WL3_LU_HIDDEN);
}
static void an_enemy_entering_goes_first(void) {
    two_by_three();pair_cost_us=WL3_LU_FRAME_BUDGET_US;
    enlist(&npcs[3],KIND_NPC,1,2,0,10.5f,3.0f);call_count=0;tick();
    CHECK(call_count==1 && calls[0].enemy==&npcs[3].mob);
}
static void party_units_entering_together_go_nearest_first(void) {
    two_by_three();pair_cost_us=WL3_LU_FRAME_BUDGET_US;
    enlist(&pcs[2],KIND_PC,0,0,0,7.5f,9.0f);enlist(&npcs[4],KIND_NPC,0,232,0,1.5f,1.5f);call_count=0;tick();
    CHECK(slot(&npcs[4])>slot(&pcs[2]) && call_count==1 && calls[0].party==&pcs[2].mob && calls[0].enemy==&npcs[1].mob);
}
static void a_backlog_of_rechecks_drains_within_one_period(void) {
    const uint64_t frame=WL3_LU_RECHECK_MS/4;size_t frames=0,since;uint64_t until;
    two_by_three();until=clock_ms+3*WL3_LU_RECHECK_MS;
    while(clock_ms<until && !call_count){clock_ms+=frame;tick();}
    since=call_count;
    while(clock_ms<until && call_count<6){clock_ms+=frame;tick();++frames;}
    CHECK(since && since<6 && call_count==6 && frames+1<=WL3_LU_RECHECK_MS/frame);
}
static void invalidated_pairs_before_rechecks(void) {
    two_by_three();pair_cost_us=WL3_LU_FRAME_BUDGET_US;
    clock_ms+=WL3_LU_RECHECK_MS;place(&npcs[2],9.0f+WL3_LU_SQUARE_M,9.0f);
    tick();CHECK(call_count==1 && calls[0].enemy==&npcs[2].mob);
}
static void rechecks_longest_unchecked_first(void) {
    wl3_lu_work w[WL3_LU_MAX_PARTY*WL3_LU_MAX_ENEMIES];size_t n,rows=0;
    two_by_three();
    cache.pair[slot(&pcs[1])][slot(&npcs[2])].computed_ms-=1;
    n=wl3_lu_plan(&cache,clock_ms+WL3_LU_RECHECK_MS,w,WL3_COUNT(w),&rows);
    CHECK(n==6 && rows==6 && w[0].due && w[0].party==slot(&pcs[1]) && w[0].enemy==slot(&npcs[2]));
}
static void rechecks_are_paced_across_the_period(void) {
    size_t before,most=0,quota=wl3_lu_recheck_quota(6,16);uint64_t until;
    two_by_three();until=clock_ms+2*WL3_LU_RECHECK_MS;
    clock_ms+=WL3_LU_RECHECK_MS/2;tick();CHECK(!call_count);
    while(clock_ms<until){before=call_count;clock_ms+=16;tick();if(call_count-before>most)most=call_count-before;}
    CHECK(quota<6 && most && most<=quota && call_count>=6 && every_pair_current());
    CHECK(wl3_lu_recheck_quota(6,0)==0 && wl3_lu_recheck_quota(6,WL3_LU_RECHECK_MS)==6 && wl3_lu_recheck_quota(6,10*WL3_LU_RECHECK_MS)==6);
}
static void enemies_whose_rule_is_off_are_not_planned(void) {
    setup();zone_rule[0]=WL3_LOS_OFF;
    enlist(&pcs[0],KIND_PC,0,232,0,3.0f,3.0f);enlist(&npcs[0],KIND_NPC,1,2,0,6.0f,3.0f);
    settle();
    CHECK(!call_count && result_of(&pcs[0],&npcs[0])==-1 && decision(&npcs[0])==WL3_LU_FOG);
}
static void the_frame_stops_at_the_budget(void) {
    const unsigned per_frame=4;
    two_by_three();place(&pcs[0],3.0f,3.0f-2*WL3_LU_SQUARE_M);place(&pcs[1],3.0f,6.0f+2*WL3_LU_SQUARE_M);
    pair_cost_us=WL3_LU_FRAME_BUDGET_US/per_frame;
    tick();CHECK(call_count==per_frame && !cache.zone[0].stats.frames_over_budget);
    tick();CHECK(call_count==6 && every_pair_current());
    CHECK(cache.zone[0].stats.max_frame_us==WL3_LU_FRAME_BUDGET_US && cache.zone[0].stats.max_pair_us==WL3_LU_FRAME_BUDGET_US/per_frame);
}
static void moved_party(void) {
    two_by_three();place(&pcs[0],3.0f,3.0f-2*WL3_LU_SQUARE_M);place(&pcs[1],3.0f,6.0f+2*WL3_LU_SQUARE_M);observe_now();
}
static void compute_stops_at_the_deadline_it_is_given(void) {
    two_by_three();place(&pcs[0],3.0f,3.0f-2*WL3_LU_SQUARE_M);place(&pcs[1],3.0f,6.0f+2*WL3_LU_SQUARE_M);observe_now();
    pair_cost_us=WL3_LU_FRAME_BUDGET_US/4;
    compute(clock_ms,clock_us+WL3_LU_FRAME_BUDGET_US/2);
    CHECK(call_count==2);
}
static wl3_lu_slice noted(wl3_lu_slice_rule rule,uint64_t deadline,const uint64_t *pieces,size_t n) {
    wl3_lu_slice s=wl3_lu_slice_begin(rule,deadline);size_t i;
    for(i=0;i<n;++i)wl3_lu_slice_note(&s,pieces[i]);
    return s;
}
static int fits_exactly(const wl3_lu_slice *s,uint64_t piece) {
    return wl3_lu_slice_continue(s,s->deadline_us-piece) && !wl3_lu_slice_continue(s,s->deadline_us-piece+1);
}
static void the_next_piece_needs_the_dearest_so_far_and_at_least_the_floor(void) {
    const uint64_t least=WL3_LU_PIECE_FLOOR_US,deadline=clock_us+WL3_LU_FRAME_BUDGET_US;
    const uint64_t below[1]={least-1},dear_then_cheap[2]={2*least,1};
    wl3_lu_slice none=noted(WL3_LU_SLICE_DEAREST,deadline,NULL,0),low=noted(WL3_LU_SLICE_DEAREST,deadline,below,1);
    wl3_lu_slice high=noted(WL3_LU_SLICE_DEAREST,deadline,dear_then_cheap,2);
    CHECK(fits_exactly(&none,least) && fits_exactly(&low,least) && fits_exactly(&high,2*least));
    CHECK(!wl3_lu_slice_continue(&none,deadline) && !wl3_lu_slice_continue(&none,deadline+1));
}
static void the_rule_before_judges_by_the_last_piece_with_no_floor(void) {
    const uint64_t deadline=clock_us+WL3_LU_FRAME_BUDGET_US,dear_then_cheap[2]={2*WL3_LU_PIECE_FLOOR_US,1};
    wl3_lu_slice none=noted(WL3_LU_SLICE_LAST,deadline,NULL,0),last=noted(WL3_LU_SLICE_LAST,deadline,dear_then_cheap,2);
    CHECK(wl3_lu_slice_continue(&none,deadline) && !wl3_lu_slice_continue(&none,deadline+1) && fits_exactly(&last,1));
    CHECK(!strcmp(wl3_lu_slice_rule_name(WL3_LU_SLICE_DEAREST),"dearest") && !strcmp(wl3_lu_slice_rule_name(WL3_LU_SLICE_LAST),"last"));
}
static void a_clock_that_steps_back_stops_the_slice(void) {
    const uint64_t deadline=clock_us+WL3_LU_FRAME_BUDGET_US,wrapped[1]={(uint64_t)0-5};
    wl3_lu_slice s=noted(WL3_LU_SLICE_DEAREST,deadline,wrapped,1),t=noted(WL3_LU_SLICE_LAST,deadline,wrapped,1);
    size_t i;
    CHECK(!wl3_lu_slice_continue(&s,deadline-WL3_LU_FRAME_BUDGET_US) && !wl3_lu_slice_continue(&t,deadline-WL3_LU_FRAME_BUDGET_US));
    moved_party();
    costs[0]=(uint64_t)0-5;for(i=1;i<6;++i)costs[i]=1;cost_count=6;
    compute(clock_ms,clock_us+WL3_LU_FRAME_BUDGET_US);
    CHECK(call_count==1 && cache.zone[0].stats.max_pair_us<WL3_LU_FRAME_BUDGET_US);
    {
        const wl3_lu_stats *st=&cache.zone[0].stats;uint64_t frames=st->frames,over=st->frames_over_budget,top=st->max_frame_us;
        wl3_lu_note_frame(&cache,(uint64_t)0-5,WL3_LU_FRAME_BUDGET_US,WL3_LU_SLICE_DEAREST);
        CHECK(st->frames==frames+1 && st->frames_over_budget==over && st->max_frame_us==top);
    }
}
#define CHEAP_US (WL3_LU_PIECE_FLOOR_US/3?WL3_LU_PIECE_FLOOR_US/3:1)
static void dear_then_cheap_pairs(void) {
    size_t i;
    moved_party();
    costs[0]=2*WL3_LU_PIECE_FLOOR_US;for(i=1;i<6;++i)costs[i]=CHEAP_US;cost_count=6;
}
static void a_cheap_pair_after_a_dear_one_is_judged_by_the_dear_one(void) {
    const uint64_t dear=2*WL3_LU_PIECE_FLOOR_US;uint64_t start;
    dear_then_cheap_pairs();start=clock_us;
    compute(clock_ms,start+2*dear+2*CHEAP_US);
    CHECK(call_count==4 && clock_us==start+dear+3*CHEAP_US);
}
static void the_rule_before_runs_only_for_a_local_test(void) {
    const uint64_t dear=2*WL3_LU_PIECE_FLOOR_US;int mark;
    dear_then_cheap_pairs();
    CHECK(wl3_lu_test_slice(WL3_LU_SLICE_LAST)==-1 && wl3_lu_slice_rule_in_use()==WL3_LU_SLICE_DEAREST);
    config.debug_hooks=1;CHECK(wl3_lu_test_slice(WL3_LU_SLICE_LAST)==-1 && wl3_lu_slice_rule_in_use()==WL3_LU_SLICE_DEAREST);
    config.debug_hooks=0;
    local_test=1;CHECK(wl3_lu_test_slice(WL3_LU_SLICE_LAST)==-1 && wl3_lu_slice_rule_in_use()==WL3_LU_SLICE_DEAREST);
    config.debug_hooks=1;mark=logs;
    CHECK(wl3_lu_test_slice(-1)==WL3_LU_SLICE_DEAREST && wl3_lu_test_slice(WL3_LU_SLICE_LAST)==WL3_LU_SLICE_LAST);
    CHECK(wl3_lu_slice_rule_in_use()==WL3_LU_SLICE_LAST && logged_since(mark,"LOCAL TEST slice rule for the next frames=last"));
    compute(clock_ms,clock_us+2*dear+2*CHEAP_US);
    CHECK(call_count==(3+dear/CHEAP_US<6?3+dear/CHEAP_US:6));
    CHECK(wl3_lu_test_slice(7)==WL3_LU_SLICE_LAST && wl3_lu_test_slice(WL3_LU_SLICE_DEAREST)==WL3_LU_SLICE_DEAREST);
}
static void end_the_fight(void) {
    size_t i;
    for(i=0;i<WL3_COUNT(npcs);++i)set_byte(&npcs[i].mob,MOB_IN_COMBAT,0);
    for(i=0;i<WL3_COUNT(pcs);++i)set_byte(&pcs[i].mob,MOB_IN_COMBAT,0);
    relist();tick();
}
static void a_fights_line_names_its_rule_or_mixed(void) {
    setup();local_test=1;config.debug_hooks=1;(void)wl3_lu_test_slice(WL3_LU_SLICE_LAST);
    enlist(&pcs[0],KIND_PC,0,232,0,3.0f,3.0f);enlist(&npcs[0],KIND_NPC,1,2,0,6.0f,3.0f);settle();
    end_the_fight();
    CHECK(strstr(last_log(),"fight zone=700 ended") && strstr(last_log(),"slice=last "));
    two_by_three();local_test=1;config.debug_hooks=1;(void)wl3_lu_test_slice(WL3_LU_SLICE_LAST);tick();
    end_the_fight();
    CHECK(strstr(last_log(),"fight zone=700 ended") && strstr(last_log(),"slice=mixed "));
    CHECK(!strcmp(wl3_lu_slice_label(0),"none") && !strcmp(wl3_lu_slice_label(1u<<WL3_LU_SLICE_DEAREST),"dearest"));
}
static void the_dearest_pair_counts_only_in_its_own_frame(void) {
    const uint64_t dear=2*WL3_LU_PIECE_FLOOR_US;
    moved_party();
    pair_cost_us=dear;compute(clock_ms,clock_us+dear+WL3_LU_PIECE_FLOOR_US);
    CHECK(call_count==1);
    pair_cost_us=1;compute(clock_ms,clock_us+WL3_LU_PIECE_FLOOR_US);
    CHECK(call_count==2);
}
static void a_pair_dearer_than_every_earlier_one_overruns_and_is_counted(void) {
    two_by_three();place(&pcs[0],3.0f,3.0f-2*WL3_LU_SQUARE_M);
    costs[0]=costs[1]=WL3_LU_FRAME_BUDGET_US/4;costs[2]=WL3_LU_FRAME_BUDGET_US;cost_count=3;
    tick();
    CHECK(call_count==3 && cache.zone[0].stats.frames_over_budget==1 && cache.zone[0].stats.max_pair_us==WL3_LU_FRAME_BUDGET_US);
    CHECK(cache.zone[0].stats.max_frame_us==WL3_LU_FRAME_BUDGET_US/2+WL3_LU_FRAME_BUDGET_US);
}
static void every_tick_is_counted_and_a_slow_scan_counts_over_budget(void) {
    uint64_t frames;
    two_by_three();frames=cache.zone[0].stats.frames;
    tick();tick();
    CHECK(cache.zone[0].stats.frames==frames+2 && !cache.zone[0].stats.frames_over_budget && !call_count);
    scan_cost_us=WL3_LU_FRAME_BUDGET_US+1;wl3_lu_blockers_changed(&cache,WL3_LU_BY_DOOR);tick();
    CHECK(!call_count && cache.zone[0].stats.frames_over_budget==1 && cache.zone[0].stats.max_frame_us>WL3_LU_FRAME_BUDGET_US);
}
static struct { uint64_t inside,budget,now,clock_at_tick; void *fow; int takes,ticks; } fol;
static uint64_t fake_take_late(void) {uint64_t s=fol.inside;++fol.takes;fol.inside=0;return s;}
static void fake_follower_tick(void *fow,uint64_t now,uint64_t budget) {
    ++fol.ticks;fol.fow=fow;fol.now=now;fol.budget=budget;fol.clock_at_tick=clock_us;
}
static const wl3_lu_follower fake_follower={fake_take_late,fake_follower_tick};
static void a_follower_after_a_pair_past_the_deadline_gets_nothing(void) {
    two_by_three();place(&pcs[0],3.0f,3.0f-2*WL3_LU_SQUARE_M);
    costs[0]=WL3_LU_FRAME_BUDGET_US/4;costs[1]=WL3_LU_FRAME_BUDGET_US;cost_count=2;
    memset(&fol,0,sizeof(fol));wl3_lu_set_follower(&fake_follower);
    tick();
    CHECK(call_count==2 && fol.ticks==1 && !fol.budget && cache.zone[0].stats.frames_over_budget==1);
    wl3_lu_set_follower(NULL);
}
static void the_followers_time_comes_off_the_slice_and_counts_in_the_frame(void) {
    uint64_t start;wl3_lu_stats *s=&cache.zone[0].stats;
    two_by_three();place(&pcs[0],3.0f,3.0f-2*WL3_LU_SQUARE_M);place(&pcs[1],3.0f,6.0f+2*WL3_LU_SQUARE_M);
    pair_cost_us=WL3_LU_FRAME_BUDGET_US/4;memset(&fol,0,sizeof(fol));
    wl3_lu_set_follower(&fake_follower);fol.inside=WL3_LU_FRAME_BUDGET_US/2;start=clock_us;
    tick();
    CHECK(call_count==2 && fol.takes==1 && fol.ticks==1 && fol.fow==&fow_obj && fol.now==clock_ms);
    CHECK(!fol.budget && fol.clock_at_tick==start+WL3_LU_FRAME_BUDGET_US/2);
    CHECK(s->max_frame_us==WL3_LU_FRAME_BUDGET_US && !s->frames_over_budget);
    tick();
    CHECK(call_count==6 && fol.takes==2 && !fol.budget && every_pair_current());
    fol.inside=300;tick();
    CHECK(call_count==6 && fol.takes==3 && fol.budget==WL3_LU_FRAME_BUDGET_US-300);
    wl3_lu_blockers_changed(&cache,WL3_LU_BY_DOOR);fol.inside=WL3_LU_FRAME_BUDGET_US+5;tick();
    CHECK(call_count==6 && !fol.budget && s->frames_over_budget==1);
    CHECK(s->max_frame_us==WL3_LU_FRAME_BUDGET_US+5);
    units_active=0;fol.inside=7;tick();
    CHECK(fol.takes==5 && fol.ticks==4 && !fol.inside && late_calls);
    units_active=1;fol.inside=9;current_fow=&fow_obj2;fow_fields(&fow_obj2,raw2);late_detour(&fow_obj,NULL);current_fow=&fow_obj;
    CHECK(fol.takes==6 && fol.ticks==4 && !fol.inside);
    wl3_lu_set_follower(NULL);start=clock_us;wl3_lu_blockers_changed(&cache,WL3_LU_BY_DOOR);tick();
    CHECK(call_count==10 && fol.takes==6);
}

static struct { uint32_t rng; int records, last_was_record; uint64_t inside, pairs_dearest, follower_dearest; } fm;
static uint32_t fm_random(void) {fm.rng^=fm.rng<<13;fm.rng^=fm.rng>>17;fm.rng^=fm.rng<<5;return fm.rng;}
static uint64_t fm_piece(uint64_t *dearest) {
    uint64_t bound=*dearest>WL3_LU_PIECE_FLOOR_US?*dearest:WL3_LU_PIECE_FLOOR_US,cost;
    fm.last_was_record=fm.records && fm_random()%8==0;
    cost=fm.last_was_record?bound+1+fm_random()%WL3_LU_FRAME_BUDGET_US:1+fm_random()%bound;
    if(cost>*dearest)*dearest=cost;
    return cost;
}
static uint64_t fm_pair_cost(void) {return fm_piece(&fm.pairs_dearest);}
static uint64_t fm_take_late(void) {uint64_t t=fm.inside;fm.inside=0;return t;}
/* fm_follower_tick slices its budget as the rooms' loop (two_way_los_rooms.c, run) does; keep the two in step. */
static void fm_follower_tick(void *fow,uint64_t now,uint64_t budget) {
    wl3_lu_slice s=wl3_lu_slice_begin(wl3_lu_slice_rule_in_use(),clock_us+budget);
    (void)fow;(void)now;fm.follower_dearest=0;
    while(wl3_lu_slice_continue(&s,clock_us)){uint64_t c=fm_piece(&fm.follower_dearest);clock_us+=c;wl3_lu_slice_note(&s,c);}
}
static const wl3_lu_follower fm_follower={fm_take_late,fm_follower_tick};
static void three_by_five(void) {
    static const int factions[3]={232,1,0};size_t i;
    setup();
    for(i=0;i<WL3_COUNT(pcs);++i)enlist(&pcs[i],KIND_PC,0,factions[i],0,3.0f,3.0f*(float)(i+1));
    for(i=0;i<WL3_COUNT(npcs);++i)enlist(&npcs[i],KIND_NPC,1,2,0,9.0f,3.0f*(float)i);
    settle();call_count=0;
}
static int model_frames(int records,int frames) {
    wl3_lu_stats *s=&cache.zone[0].stats;int f,crossed=0;
    three_by_five();
    memset(&fm,0,sizeof(fm));fm.rng=0x9E3779B9u;fm.records=records;pair_cost_of=fm_pair_cost;wl3_lu_set_follower(&fm_follower);
    for(f=0;f<frames;++f) {
        uint64_t before=clock_us,over=s->frames_over_budget,inside=fm_random()%(WL3_LU_FRAME_BUDGET_US+1),frame_us;
        fm.inside=inside;fm.pairs_dearest=0;fm.last_was_record=0;
        wl3_lu_blockers_changed(&cache,WL3_LU_BY_DOOR);tick();clock_ms+=16;
        frame_us=clock_us-before+inside;
        CHECK(s->frames_over_budget-over==(frame_us>WL3_LU_FRAME_BUDGET_US));
        CHECK(records || frame_us+WL3_LU_PIECE_FLOOR_US>WL3_LU_FRAME_BUDGET_US);
        if(frame_us>WL3_LU_FRAME_BUDGET_US){++crossed;CHECK(fm.last_was_record);}
    }
    wl3_lu_set_follower(NULL);pair_cost_of=NULL;
    return crossed;
}
static void a_frame_passes_the_budget_only_on_a_piece_dearer_than_the_floor_and_every_earlier_one(void) {
    CHECK(model_frames(0,400)==0);
    CHECK(model_frames(1,400)>0);
}
static void test_order_and_budget(void) {
    nearest_first_when_invalidated_together();most_recently_invalidated_first();
    a_party_unit_entering_goes_first_and_keeps_the_enemies_decisions();an_enemy_entering_goes_first();
    party_units_entering_together_go_nearest_first();a_backlog_of_rechecks_drains_within_one_period();
    invalidated_pairs_before_rechecks();
    rechecks_longest_unchecked_first();rechecks_are_paced_across_the_period();enemies_whose_rule_is_off_are_not_planned();
    the_frame_stops_at_the_budget();compute_stops_at_the_deadline_it_is_given();
    the_next_piece_needs_the_dearest_so_far_and_at_least_the_floor();the_rule_before_judges_by_the_last_piece_with_no_floor();
    a_clock_that_steps_back_stops_the_slice();a_cheap_pair_after_a_dear_one_is_judged_by_the_dear_one();
    the_dearest_pair_counts_only_in_its_own_frame();the_rule_before_runs_only_for_a_local_test();
    a_fights_line_names_its_rule_or_mixed();
    a_pair_dearer_than_every_earlier_one_overruns_and_is_counted();every_tick_is_counted_and_a_slow_scan_counts_over_budget();
    the_followers_time_comes_off_the_slice_and_counts_in_the_frame();a_follower_after_a_pair_past_the_deadline_gets_nothing();
    a_frame_passes_the_budget_only_on_a_piece_dearer_than_the_floor_and_every_earlier_one();
    printf("PASS two_way_los_units work order: nearest first when invalidated together, most recently invalidated first, "
           "a party unit or an enemy that just entered ahead of the pairs its entry invalidated, units entering together "
           "nearest first, invalidated pairs before rechecks, rechecks longest unchecked first and paced across the "
           "period so that a backlog drains within one, nothing planned for a fight whose rule is off; the frame "
           "starts a pair only while the dearest pair of that frame, and at least %u us, fits the deadline it is given "
           "(exactly at the deadline included), stops once a clock read steps back, resumes the next frame with that "
           "maximum started again, and passes the "
           "budget only on a pair dearer than every earlier one and the floor (in a model frame with a follower sliced "
           "the same way, 400 frames without such a piece end within the floor of the budget and none past it); every "
           "tick is counted per fight, with the dearest pair, the longest frame, the frames "
           "over budget, a slow scan included, and the rules its frames ran under (one rule, or mixed), a sample "
           "from a clock read that stepped back skipped; the rule before (the last pair's cost, no floor) runs "
           "only when a local test sets it; the time a follower spent inside the original LateUpdate, taken after "
           "every LateUpdate, comes off the budget and counts in the frame, and its own tick, after the units' work, "
           "gets what is left of the budget (0 once spent); none set, the whole slice\n",WL3_LU_PIECE_FLOOR_US);
}

/* ---- each enemy's decision ------------------------------------------------------------------------------------- */
static void a_pair_that_shares_sight_draws_the_enemy(void) {
    two_by_three();
    shares(&pcs[1],&npcs[0],1);wl3_lu_blockers_changed(&cache,WL3_LU_BY_DOOR);tick();
    CHECK(decision(&npcs[0])==WL3_LU_DRAWN && decision(&npcs[1])==WL3_LU_HIDDEN && decision(&npcs[2])==WL3_LU_HIDDEN);
}
static void a_new_enemy_keeps_the_fogs_result_until_computed(void) {
    int sees;
    for(sees=1;sees>=0;--sees) {
        two_by_three();pair_cost_us=WL3_LU_FRAME_BUDGET_US;shares(&pcs[1],&npcs[3],sees);
        enlist(&npcs[3],KIND_NPC,1,2,0,10.5f,3.0f);call_count=0;tick();
        CHECK(call_count==1 && calls[0].party==&pcs[0].mob && decision(&npcs[3])==WL3_LU_FOG);
        tick();CHECK(call_count==2 && calls[1].party==&pcs[1].mob && decision(&npcs[3])==(sees?WL3_LU_DRAWN:WL3_LU_HIDDEN));
    }
}
static void a_stale_pair_keeps_its_last_result_until_recomputed(void) {
    size_t changed[WL3_LU_MAX_ENEMIES];
    two_by_three();
    shares(&pcs[0],&npcs[1],1);wl3_lu_blockers_changed(&cache,WL3_LU_BY_DOOR);tick();
    CHECK(decision(&npcs[1])==WL3_LU_DRAWN);
    shares(&pcs[0],&npcs[1],0);place(&pcs[0],3.0f+2*WL3_LU_SQUARE_M,3.0f);observe_now();
    CHECK(!current(&pcs[0],&npcs[1]) && !wl3_lu_refold(&cache,clock_ms,changed,WL3_COUNT(changed)) &&
          decision(&npcs[1])==WL3_LU_DRAWN);
    tick();CHECK(decision(&npcs[1])==WL3_LU_HIDDEN);
}
static void an_enemy_whose_pairs_are_all_new_goes_back_to_the_fog(void) {
    two_by_three();
    leave(&pcs[0]);leave(&pcs[1]);enlist(&pcs[2],KIND_PC,0,0,0,1.5f,9.0f);observe_now();
    (void)wl3_lu_refold(&cache,clock_ms,NULL,0);
    CHECK(decision(&npcs[0])==WL3_LU_FOG && decision(&npcs[1])==WL3_LU_FOG && result_of(&pcs[2],&npcs[0])==-1);
}
static void a_fight_whose_rule_turns_off_goes_back_to_the_fog(void) {
    two_by_three();draw_npc0();
    CHECK(decision(&npcs[0])==WL3_LU_DRAWN && decision(&npcs[1])==WL3_LU_HIDDEN);
    zone_rule[0]=WL3_LOS_OFF;tick();
    CHECK(decision(&npcs[0])==WL3_LU_FOG && decision(&npcs[1])==WL3_LU_FOG && decision(&npcs[2])==WL3_LU_FOG && !stamps.n);
}
static void without_party_units_the_fog_decides(void) {
    setup();enlist(&npcs[0],KIND_NPC,1,2,0,6.0f,3.0f);settle();
    CHECK(decision(&npcs[0])==WL3_LU_FOG && !call_count);
}
static void a_party_unit_left_out_sends_every_enemy_to_the_fog(void) {
    static wl3_lu_seen seen[WL3_LU_MAX_PARTY+2];static char dummy[WL3_LU_MAX_PARTY+2];
    size_t i,n=WL3_LU_MAX_PARTY+2,p;int e;wl3_lu_changes ch;wl3_lu_work w;
    wl3_lu_reset(&cache);
    for(i=0;i<n;++i) {
        memset(&seen[i],0,sizeof(seen[i]));seen[i].mob=&dummy[i];seen[i].zone=&zone_obj[0];
        seen[i].side=i+1<n?WL3_LU_PARTY:WL3_LU_ENEMY;seen[i].rule_on=1;
    }
    ch=wl3_lu_observe(&cache,seen,n,NULL,0,NULL);
    e=wl3_lu_find(&cache,WL3_LU_ENEMY,&dummy[n-1]);
    memset(&w,0,sizeof(w));w.enemy=(unsigned char)e;
    for(p=0;p<WL3_LU_MAX_PARTY;++p){w.party=(unsigned char)p;wl3_lu_record(&cache,w,0,clock_ms,1);}
    CHECK(e>=0 && ch.over_capacity==1 && cache.party_left_out && wl3_lu_decide(&cache,(size_t)e,clock_ms)==WL3_LU_FOG);
    seen[n-2]=seen[n-1];
    ch=wl3_lu_observe(&cache,seen,n-1,NULL,0,NULL);
    CHECK(!ch.over_capacity && !cache.party_left_out && wl3_lu_decide(&cache,(size_t)e,clock_ms)==WL3_LU_HIDDEN);
}
static void a_party_unit_the_scan_cant_hold_sends_every_enemy_to_the_fog(void) {
    int mark;
    two_by_three();mark=logs;
    enlist(&pcs[2],KIND_PC,0,0,0,1.5f,9.0f);enlist(&npcs[3],KIND_NPC,1,2,0,10.5f,3.0f);
    enlist(&npcs[4],KIND_NPC,0,232,0,1.5f,1.5f);settle();
    CHECK(cache.party_left_out && slot(&npcs[4])<0 && decision(&npcs[0])==WL3_LU_FOG && decision(&npcs[3])==WL3_LU_FOG);
    CHECK(logged_since(mark,"over the cache's capacity") && logged_since(mark,"is left out (now)"));
    on_attack(&npcs[1].mob,&pcs[0].mob);CHECK(cache.party_left_out && decision(&npcs[1])==WL3_LU_DRAWN);
    leave(&npcs[4]);settle();
    CHECK(!cache.party_left_out && decision(&npcs[0])==WL3_LU_HIDDEN);
}
static void player_characters_the_kodiak_and_player_faction_npcs_are_the_party(void) {
    setup();
    enlist(&pcs[0],KIND_PC,0,0,0,3.0f,3.0f);enlist(&npcs[0],KIND_NPC,0,232,0,4.5f,4.5f);
    enlist(&npcs[1],KIND_NPC,1,2,0,9.0f,9.0f);enlist(&npcs[2],KIND_NPC,0,88,0,6.0f,6.0f);enlist(&pcs[1],KIND_PC,0,0,0,1.5f,1.5f);
    set_byte(&pcs[1].mob,MOB_IN_COMBAT,1);set_ptr(&pcs[1].mob,MOB_ZONE,&zone_obj[0]);
    set_int(&mobs_array[0],0x18,4);set_int(&mobs_list[0],0x18,4);set_ptr(&mobs_array[0],0x20,&pcs[0].mob);
    set_ptr(&mobs_array[0],0x28,&npcs[0].mob);set_ptr(&mobs_array[0],0x30,&npcs[1].mob);set_ptr(&mobs_array[0],0x38,&npcs[2].mob);
    set_ptr(&zone_obj[0],WL3_LU_ZONE_CAR,&pcs[1].mob);
    shares(&npcs[0],&npcs[1],1);shares(&npcs[2],&npcs[1],1);tick();
    CHECK(wl3_lu_find(&cache,WL3_LU_PARTY,&npcs[0].mob)>=0 && wl3_lu_find(&cache,WL3_LU_PARTY,&pcs[1].mob)>=0);
    CHECK(wl3_lu_find(&cache,WL3_LU_PARTY,&npcs[2].mob)<0 && wl3_lu_find(&cache,WL3_LU_ENEMY,&npcs[2].mob)<0);
    CHECK(wl3_lu_find(&cache,WL3_LU_ENEMY,&npcs[1].mob)>=0 && decision(&npcs[1])==WL3_LU_DRAWN && call_count==3);
}
static void units_that_cant_be_read_are_left_out(void) {
    setup();
    enlist(&pcs[0],KIND_PC,0,232,0,3.0f,3.0f);enlist(&npcs[0],KIND_NPC,-1,2,0,6.0f,3.0f);enlist(&npcs[1],KIND_NPC,1,2,0,6.0f,6.0f);
    make_alive(&npcs[1].eye,0);
    tick();
    CHECK(slot(&npcs[0])<0 && wl3_lu_find(&cache,WL3_LU_ENEMY,&npcs[1].mob)<0 && slot(&pcs[0])>=0);
    two_by_three();zones_fail=1;
    {static wl3_lu_unit before[WL3_LU_MAX_PARTY];memcpy(before,cache.party,sizeof(before));tick();
     CHECK(!memcmp(before,cache.party,sizeof(before)) && every_pair_current());}
}
static void npc_sides_are_read_again_each_housekeeping_period(void) {
    two_by_three();hates_reads=0;
    settle();CHECK(!hates_reads);
    clock_ms+=WL3_LOS_HOUSEKEEPING_MS;tick();CHECK(hates_reads==3);
    npcs[0].hates=0;clock_ms+=WL3_LOS_HOUSEKEEPING_MS;tick();
    CHECK(wl3_lu_find(&cache,WL3_LU_PARTY,&npcs[0].mob)<0 && wl3_lu_find(&cache,WL3_LU_ENEMY,&npcs[0].mob)<0);
}
static void an_enemy_the_scan_cant_hold_leaves_the_others_to_the_rule(void) {
    int mark;
    two_by_three();mark=logs;
    enlist(&pcs[2],KIND_PC,0,0,0,1.5f,9.0f);enlist(&npcs[3],KIND_NPC,1,2,0,10.5f,3.0f);
    enlist(&npcs[4],KIND_NPC,1,2,0,10.5f,9.0f);settle();
    CHECK(!cache.party_left_out && slot(&npcs[4])<0 && decision(&npcs[0])==WL3_LU_HIDDEN && decision(&npcs[3])==WL3_LU_HIDDEN);
    CHECK(logged_since(mark,"over the cache's capacity") && logged_since(mark,"is left out (not now)"));
}
static void a_pairs_cost_counts_in_the_enemys_fight(void) {
    uint64_t own,other;
    two_fights();own=stats_of(0)->recomputes;other=stats_of(1)->recomputes;
    place(&pcs[2],10.0f+2*WL3_LU_SQUARE_M,3.0f);tick();
    CHECK(stats_of(0)->recomputes==own+3 && stats_of(1)->recomputes==other+1);
}
static void test_decisions(void) {
    a_pair_that_shares_sight_draws_the_enemy();a_new_enemy_keeps_the_fogs_result_until_computed();
    a_stale_pair_keeps_its_last_result_until_recomputed();an_enemy_whose_pairs_are_all_new_goes_back_to_the_fog();
    a_fight_whose_rule_turns_off_goes_back_to_the_fog();
    without_party_units_the_fog_decides();a_party_unit_left_out_sends_every_enemy_to_the_fog();
    a_party_unit_the_scan_cant_hold_sends_every_enemy_to_the_fog();an_enemy_the_scan_cant_hold_leaves_the_others_to_the_rule();
    a_pairs_cost_counts_in_the_enemys_fight();
    player_characters_the_kodiak_and_player_faction_npcs_are_the_party();units_that_cant_be_read_are_left_out();
    npc_sides_are_read_again_each_housekeeping_period();
    printf("PASS two_way_los_units decisions: drawn while a pair shares sight, hidden when every pair is computed and "
           "none does, the fog's result for an enemy with no computed pair (warm-up), without party units, once its "
           "fight's rule turns off or while a party unit is left out of the cache or the scan; a stale or not yet "
           "computed pair leaves a decided enemy as it was, so a new enemy keeps the fog's result until its last pair is in; a reveal draws the enemy while a party unit is left out, and an enemy left out leaves the others to the rule; a pair's cost counts in the enemy's fight; the party is the player characters, the zone's car and NPCs "
           "of a player faction, and an NPC that neither hates the party nor has a player faction is on no side; units "
           "whose side, eye or kind can't be read are left out, and an unreadable fight list leaves the cache as it is; "
           "NPC sides are read again each housekeeping period\n");
}

/* ---- the drawn state at FOWRenderers.UpdateNow ------------------------------------------------------------------ */
static void drawn_enemy_on_a_dark_cell_is_read_visible(void) {
    two_by_three();draw_npc0();
    render(&npcs[0]);
    CHECK(now_calls==1 && now_saw!=0 && last_call.object==&npcs[0].renderer && last_call.time==1.0f);
    CHECK(last_call.method==(const MethodInfo *)(uintptr_t)0x66 && r_at(6.0f,3.0f)==WL3_LU_STAMPED);
    CHECK(r_at(6.0f,3.0f+WL3_LU_SQUARE_M/2)==WL3_LU_STAMPED && fake_fog_visible(&fow_obj,v3(6.0f,FLOOR+EYE_HEIGHT,3.0f)));
    CHECK(cache.zone[0].stats.enemies_drawn_by_rule==1);
    render(&npcs[0]);CHECK(cache.zone[0].stats.enemies_drawn_by_rule==1);
}
static void hidden_enemy_on_a_lit_cell_is_read_dark_and_the_cell_keeps_the_fog(void) {
    two_by_three();fog_lit(6.0f,9.0f,1);
    render(&npcs[1]);
    CHECK(decision(&npcs[1])==WL3_LU_HIDDEN && now_calls==1 && now_saw==0 && r_at(6.0f,9.0f)==FOG_LIT);
    CHECK(cache.zone[0].stats.enemies_hidden_by_rule==1);
    render(&npcs[2]);CHECK(now_calls==2 && now_saw==0 && r_at(9.0f,9.0f)==0 && cache.zone[0].stats.enemies_hidden_by_rule==1);
}
static void a_hidden_enemys_cell_is_restored_when_the_original_throws(void) {
    int thrown=0;
    two_by_three();fog_lit(6.0f,9.0f,1);throw_in_now=1;
    __try { render(&npcs[1]); } __except(EXCEPTION_EXECUTE_HANDLER) { thrown=1; }
    CHECK(thrown && now_saw==0 && r_at(6.0f,9.0f)==FOG_LIT);
}
static void an_enemy_the_fog_decides_is_left_to_the_original(void) {
    two_by_three();
    enlist(&npcs[3],KIND_NPC,1,2,0,10.5f,3.0f);observe_now();
    render(&npcs[3]);CHECK(now_calls==1 && now_saw==0 && !stamps.n);
    fog_lit(10.5f,3.0f,1);render(&npcs[3]);CHECK(now_saw==FOG_LIT);
    render(&pcs[0]);CHECK(now_calls==3);
}
static void a_cell_the_game_reads_differently_is_left_alone(void) {
    two_by_three();fog_lit(6.0f,9.0f,1);oracle_lies=1;
    render(&npcs[1]);
    CHECK(now_calls==1 && now_saw==FOG_LIT && strstr(last_log(),"disagrees") && strstr(last_log(),"hidden"));
}
static void a_reload_drops_the_stamps_and_the_tick_lays_them_again(void) {
    two_by_three();draw_npc0();
    CHECK(r_at(6.0f,3.0f)==WL3_LU_STAMPED && stamps.n);
    set_byte(&fow_obj,FOW_JOBS_RUNNING,1);reload_on_late=1;tick();
    CHECK(r_at(6.0f,3.0f)==WL3_LU_STAMPED && wl3_lu_fog_byte(&stamps,model_cell(6.0f,3.0f),raw)==0);
    shares(&pcs[0],&npcs[0],0);wl3_lu_blockers_changed(&cache,WL3_LU_BY_DOOR);tick();
    CHECK(decision(&npcs[0])==WL3_LU_HIDDEN && !stamps.n && r_at(6.0f,3.0f)==0);
}
static void a_recreated_texture_is_stamped_afresh(void) {
    two_by_three();fog_lit(1.5f,1.5f,1);draw_npc0();
    CHECK(r_at(6.0f,3.0f)==WL3_LU_STAMPED);
    swap_on_late=1;tick();
    CHECK(byte_at(raw2,6.0f,3.0f)==WL3_LU_STAMPED && byte_at(raw2,1.5f,1.5f)==FOG_LIT && byte_at(raw2,9.0f,9.0f)==0);
    CHECK(wl3_lu_fog_byte(&stamps,model_cell(6.0f,3.0f),raw2)==0);
}
static void a_changed_decision_kicks_the_renderer(void) {
    two_by_three();set_float(&npcs[0].renderer,RENDERER_NEXT_UPDATE,5.0f);set_float(&npcs[1].renderer,RENDERER_NEXT_UPDATE,5.0f);
    draw_npc0();
    CHECK(get_float(&npcs[0].renderer,RENDERER_NEXT_UPDATE)==0.0f && get_float(&npcs[1].renderer,RENDERER_NEXT_UPDATE)==5.0f);
}
static void pairs_are_computed_from_the_live_eyes(void) {
    wl3_los_v3 live,key;size_t i;int checked=0,live_eyes=1;
    two_by_three();
    place(&npcs[0],6.0f+WL3_LU_SQUARE_M/8,3.0f);tick();
    clock_ms+=WL3_LU_RECHECK_MS;place(&npcs[0],6.0f+WL3_LU_SQUARE_M/4,3.0f);call_count=0;tick();
    live=get_v3(&npcs[0].eye,TRANSFORM_POSITION);key=cache.enemy[slot(&npcs[0])].key_eye;
    for(i=0;i<call_count;++i)if(calls[i].enemy==&npcs[0].mob) {
        ++checked;live_eyes&=wl3_los_same_point(calls[i].enemy_eye,live) &&
            wl3_los_same_point(calls[i].party_eye,get_v3(&unit_of(calls[i].party)->eye,TRANSFORM_POSITION));
    }
    CHECK(!wl3_los_same_point(live,key) && checked==2 && live_eyes);
}
static void a_new_fog_system_starts_the_cache_empty(void) {
    int mark;
    two_by_three();draw_npc0();mark=logs;
    fow_fields(&fow_obj2,raw2);current_fow=&fow_obj2;call_count=0;
    tick();
    CHECK(logged_since(mark,"ended at a scene change") && call_count==6 && every_pair_current() && stamped_fow==&fow_obj2);
    CHECK(decision(&npcs[0])==WL3_LU_DRAWN && byte_at(raw2,6.0f,3.0f)==WL3_LU_STAMPED);
    current_fow=&fow_obj;
}
static void test_drawn_state(void) {
    drawn_enemy_on_a_dark_cell_is_read_visible();hidden_enemy_on_a_lit_cell_is_read_dark_and_the_cell_keeps_the_fog();
    a_hidden_enemys_cell_is_restored_when_the_original_throws();an_enemy_the_fog_decides_is_left_to_the_original();
    a_cell_the_game_reads_differently_is_left_alone();a_reload_drops_the_stamps_and_the_tick_lays_them_again();
    a_recreated_texture_is_stamped_afresh();a_changed_decision_kicks_the_renderer();pairs_are_computed_from_the_live_eyes();
    a_new_fog_system_starts_the_cache_empty();
    printf("PASS two_way_los_units drawn state: the original reads a drawn enemy's dark cell as visible and its footprint "
           "stays lit for position readers, reads a hidden enemy's lit cell as dark for that one call and the cell gets "
           "the fog's own byte back, lit or dark (also when the original throws), leaves the fog's enemies and party "
           "units alone, leaves a cell FOWSystem.IsVisible reads differently alone with a line; a reload drops the "
           "stamps, the tick lays them again and takes them back when nothing is drawn, and a recreated texture is "
           "stamped afresh; a changed decision kicks the renderer; pairs are computed from the units' live eyes; a new "
           "fog system starts the cache empty; each way the drawn state differs from the fog is counted once per enemy\n");
}

/* ---- the attacker backstop ------------------------------------------------------------------------------------- */
static void a_hidden_attacker_of_a_local_unit_is_drawn_for_the_attack(void) {
    int mark;
    two_by_three();mark=logs;set_float(&npcs[2].renderer,RENDERER_NEXT_UPDATE,5.0f);
    on_attack(&npcs[2].mob,&pcs[0].mob);
    CHECK(decision(&npcs[2])==WL3_LU_DRAWN && get_float(&npcs[2].renderer,RENDERER_NEXT_UPDATE)==0.0f);
    CHECK(logs==mark+1 && strstr(last_log(),"attacker revealed") && strstr(last_log(),"was hidden"));
    CHECK(cache.zone[0].stats.reveals==1);
    render(&npcs[2]);CHECK(now_saw!=0 && !cache.zone[0].stats.enemies_drawn_by_rule);
    clock_ms+=WL3_LU_REVEAL_MS-1;tick();CHECK(decision(&npcs[2])==WL3_LU_DRAWN);
    clock_ms+=1;tick();CHECK(decision(&npcs[2])==WL3_LU_HIDDEN);
}
static void another_players_unit_reveals_nothing_here(void) {
    two_by_three();
    on_attack(&npcs[2].mob,&pcs[1].mob);
    CHECK(decision(&npcs[2])==WL3_LU_HIDDEN && !cache.zone[0].stats.reveals);
}
static void the_kodiak_and_turrets_reveal_on_their_owners_peer(void) {
    setup();
    enlist(&pcs[0],KIND_PC,0,232,0,3.0f,3.0f);enlist(&pcs[2],KIND_PC,0,0,0,1.5f,1.5f);
    enlist(&npcs[3],KIND_NPC,0,232,0,1.5f,4.5f);enlist(&npcs[4],KIND_NPC,0,1,0,1.5f,7.5f);
    enlist(&npcs[1],KIND_NPC,1,2,0,6.0f,9.0f);enlist(&npcs[2],KIND_NPC,1,2,0,9.0f,9.0f);settle();
    on_attack(&npcs[2].mob,&pcs[2].mob);on_attack(&npcs[2].mob,&npcs[4].mob);
    CHECK(decision(&npcs[2])==WL3_LU_HIDDEN && !cache.zone[0].stats.reveals);
    on_attack(&npcs[2].mob,&npcs[3].mob);CHECK(decision(&npcs[2])==WL3_LU_DRAWN && cache.zone[0].stats.reveals==1);
    local=0;on_attack(&npcs[1].mob,&pcs[2].mob);CHECK(decision(&npcs[1])==WL3_LU_DRAWN && cache.zone[0].stats.reveals==2);
}
static void no_reveal_with_the_rule_off_or_for_strangers(void) {
    two_by_three();zone_rule[0]=WL3_LOS_OFF;tick();
    on_attack(&npcs[2].mob,&pcs[0].mob);CHECK(decision(&npcs[2])==WL3_LU_FOG && !cache.zone[0].stats.reveals);
    two_by_three();
    on_attack(&npcs[3].mob,&pcs[0].mob);on_attack(&npcs[2].mob,&npcs[1].mob);
    enlist(&pcs[2],KIND_PC,0,232,0,1.5f,9.0f);leave(&pcs[2]);on_attack(&npcs[2].mob,&pcs[2].mob);
    CHECK(!cache.zone[0].stats.reveals);
    units_active=0;on_attack(&npcs[2].mob,&pcs[0].mob);CHECK(!cache.zone[0].stats.reveals);
}
static void a_downed_units_attacker_is_not_revealed(void) {
    two_by_three();set_state(&pcs[0],WL3_LOS_UNCONSCIOUS);tick();
    on_attack(&npcs[2].mob,&pcs[0].mob);
    CHECK(decision(&npcs[2])==WL3_LU_HIDDEN && !cache.zone[0].stats.reveals);
}
/* The attack that downs a unit lands before the next tick takes it out of the cache. */
static void the_attack_that_downs_a_unit_reveals_its_attacker(void) {
    two_by_three();set_state(&pcs[0],WL3_LOS_INCAPACITATED);
    on_attack(&npcs[2].mob,&pcs[0].mob);
    CHECK(decision(&npcs[2])==WL3_LU_DRAWN && cache.zone[0].stats.reveals==1);
    tick();CHECK(slot(&pcs[0])<0 && decision(&npcs[2])==WL3_LU_DRAWN);
    on_attack(&npcs[2].mob,&pcs[0].mob);CHECK(cache.zone[0].stats.reveals==1);
}
static void test_backstop(void) {
    a_hidden_attacker_of_a_local_unit_is_drawn_for_the_attack();another_players_unit_reveals_nothing_here();
    the_kodiak_and_turrets_reveal_on_their_owners_peer();no_reveal_with_the_rule_off_or_for_strangers();
    a_downed_units_attacker_is_not_revealed();the_attack_that_downs_a_unit_reveals_its_attacker();
    printf("PASS two_way_los_units backstop: an enemy's landed attack on a party unit this peer's player owns draws the "
           "attacker for the reveal period (renderer kicked, one line, not counted as drawn by the rule), then the rule "
           "decides again; another player's unit reveals nothing here, and the Kodiak's (faction 0) and a turret's "
           "attacker is revealed only on the peer of their faction; no reveal with the fight's rule off, for an attacker "
           "or target outside the cache (a downed party unit included, though the attack that downs it, before the next "
           "tick, reveals its attacker), or with the feature inactive\n");
}

/* ---- the targeting readers ---------------------------------------------------------------------------------- */
#define HIT_X 6.0f
#define HIT_Z 9.0f
#define CURSOR_READER 1
#define LINES_READER 2
#define SELF_AIM_READER 4
#define GAMEPAD_READER 8
#define PANEL_READER 16
#define EVERY_READER 31
static void *hover(void *transform,bool set_target,bool set_mouse_over) {
    return cursor_detour(&cursor_obj,v3(HIT_X,FLOOR+0.5f,HIT_Z),transform,set_target,set_mouse_over,
                         (const MethodInfo *)(uintptr_t)0x88);
}
static int passed_on(void *transform,bool set_target,bool set_mouse_over) {
    return reader_call.cursor==&cursor_obj && reader_call.transform==transform && reader_call.set_target==set_target &&
           reader_call.set_mouse_over==set_mouse_over && reader_call.method==(const MethodInfo *)(uintptr_t)0x88 &&
           wl3_los_same_point(reader_call.at,v3(HIT_X,FLOOR+0.5f,HIT_Z));
}
static int hover_takes(fake_unit *u) {
    void *r;int before=cursor_calls;
    r=hover(&u->body,true,true);
    return cursor_calls==before+1 && passed_on(&u->body,true,true) && r==&cursor_target;
}
static int hover_is_ground(fake_unit *u) {
    void *r;int before=cursor_calls;
    r=hover(&u->body,true,true);
    return cursor_calls==before+1 && passed_on(NULL,true,true) && r==NULL;
}
static bool preview(fake_unit *target) {
    return can_attack_gate(&pcs[0].mob,&target->mob,v3(3.0f,FLOOR,4.5f),false,true,true,false,true,&retarget_collider,
                           (const MethodInfo *)(uintptr_t)0x99);
}
static int preview_asked_the_game(fake_unit *target) {
    return reader_call.mob==&pcs[0].mob && reader_call.target==&target->mob && wl3_los_same_point(reader_call.at,v3(3.0f,FLOOR,4.5f)) &&
           !reader_call.flags[0] && reader_call.flags[1] && reader_call.flags[2] && !reader_call.flags[3] && reader_call.flags[4] &&
           reader_call.ability==&retarget_collider && reader_call.method==(const MethodInfo *)(uintptr_t)0x99 &&
           rva_asked==0x815FE0;
}
static void *self_aim(void *transform) {return self_aim_highlight_gate(&cursor_obj,transform,(const MethodInfo *)(uintptr_t)0x8A);}
static void pad_move(fake_unit *u) {
    pad_node_detour(&pad_obj,&node_obj,true,&interactable_obj,u?&u->mob:NULL,false,(const MethodInfo *)(uintptr_t)0x8B);
}
static int pad_passed_on(const void *occupant) {
    return pad_call.pad==&pad_obj && pad_call.node==&node_obj && pad_call.interactable_only &&
           pad_call.interactable==&interactable_obj && pad_call.occupant==occupant && !pad_call.force &&
           pad_call.method==(const MethodInfo *)(uintptr_t)0x8B;
}
static bool panel(fake_unit *u) {return panel_visible_gate(&fow_obj2,v3(HIT_X,FLOOR,HIT_Z),&u->mob);}
static int panel_asked_the_fog(void) {
    return fog_call.fow==&fow_obj2 && wl3_los_same_point(fog_call.at,v3(HIT_X,FLOOR,HIT_Z)) && !fog_call.method;
}
/* Which readers take the unit as hidden here; each that doesn't must have passed the caller's values on. */
static int readers_hiding(fake_unit *u) {
    int hiding=0,before;void *h;
    if(hover_is_ground(u))hiding|=CURSOR_READER;
    else if(!passed_on(&u->body,true,true))return -1;
    before=can_attack_calls;
    if(!preview(u) && can_attack_calls==before)hiding|=LINES_READER;
    else if(!preview_asked_the_game(u))return -1;
    h=self_aim(&u->body);
    if(!h)hiding|=SELF_AIM_READER;else if(h!=&u->highlight)return -1;
    pad_move(u);
    if(!pad_call.occupant)hiding|=GAMEPAD_READER;else if(!pad_passed_on(&u->mob))return -1;
    before=fog_calls;
    if(!panel(u) && fog_calls==before)hiding|=PANEL_READER;else if(!panel_asked_the_fog())return -1;
    return hiding;
}
static void one_hidden_one_drawn(void) {
    two_by_three();fog_lit(6.0f,9.0f,1);draw_npc0();render(&npcs[0]);render(&npcs[1]);
    cursor_calls=highlight_calls=can_attack_calls=pad_calls=fog_calls=0;
}
static void every_reader_takes_an_enemy_the_rule_hides_as_hidden_and_no_other_unit(void) {
    one_hidden_one_drawn();
    CHECK(decision(&npcs[1])==WL3_LU_HIDDEN && readers_hiding(&npcs[1])==EVERY_READER);
    CHECK(decision(&npcs[0])==WL3_LU_DRAWN && readers_hiding(&npcs[0])==0 && readers_hiding(&pcs[0])==0);
}
static void the_cursor_over_an_enemy_the_rule_hides_is_over_empty_ground(void) {
    void *r;
    one_hidden_one_drawn();
    CHECK(hover_is_ground(&npcs[1]) && highlight_calls==1 && highlight_cursor==&cursor_obj && !highlight_method);
    CHECK(hover_takes(&npcs[0]));
    r=hover(&npcs[1].body,false,false);CHECK(passed_on(NULL,false,false) && r==&cursor_target);
    r=hover(&npcs[1].body,true,false);CHECK(passed_on(NULL,true,false) && !r);
    set_ptr(&retarget_highlight,HIGHLIGHT_TARGETABLE,&npcs[1].mob);r=hover(&retarget_collider,true,true);
    CHECK(passed_on(NULL,true,true) && !r);
    set_ptr(&retarget_highlight,HIGHLIGHT_TARGETABLE,NULL);r=hover(&retarget_collider,true,true);
    CHECK(passed_on(&retarget_collider,true,true) && r==&cursor_target);
    highlight_calls=0;r=hover(NULL,true,true);CHECK(passed_on(NULL,true,true) && !r && !highlight_calls);
}
static void self_aim_gets_no_highlight_for_an_enemy_the_rule_hides(void) {
    one_hidden_one_drawn();
    CHECK(!self_aim(&npcs[1].body) && highlight_cursor==&cursor_obj && highlight_method==(const MethodInfo *)(uintptr_t)0x8A);
    CHECK(self_aim(&npcs[0].body)==&npcs[0].highlight && self_aim(&pcs[1].body)==&pcs[1].highlight && !self_aim(&node_obj));
    set_ptr(&retarget_highlight,HIGHLIGHT_TARGETABLE,&npcs[1].mob);CHECK(!self_aim(&retarget_collider));
}
static void the_gamepad_takes_the_square_of_an_enemy_the_rule_hides_as_empty(void) {
    one_hidden_one_drawn();
    pad_move(&npcs[1]);CHECK(pad_calls==1 && pad_passed_on(NULL));
    pad_move(&npcs[0]);CHECK(pad_calls==2 && pad_passed_on(&npcs[0].mob));
    pad_move(NULL);CHECK(pad_calls==3 && pad_passed_on(NULL));
}
static void the_panel_takes_an_enemy_the_rule_hides_as_not_visible(void) {
    one_hidden_one_drawn();
    CHECK(!panel(&npcs[1]) && !fog_calls);
    CHECK(panel(&npcs[0]) && fog_calls==1 && panel_asked_the_fog());
    fog_result=false;CHECK(!panel(&npcs[0]) && fog_calls==2);
}
static void the_move_preview_skips_an_enemy_the_rule_hides(void) {
    one_hidden_one_drawn();
    CHECK(!preview(&npcs[1]) && !can_attack_calls);
    CHECK(preview(&npcs[0]) && can_attack_calls==1 && preview_asked_the_game(&npcs[0]));
    can_attack_result=false;CHECK(!preview(&npcs[0]) && can_attack_calls==2);
    can_attack_result=true;CHECK(preview(&pcs[1]) && can_attack_calls==3 && preview_asked_the_game(&pcs[1]));
}
static void an_enemy_the_fog_decides_is_the_base_games_to_every_reader(void) {
    one_hidden_one_drawn();
    enlist(&npcs[3],KIND_NPC,1,2,0,10.5f,3.0f);observe_now();render(&npcs[3]);
    CHECK(decision(&npcs[3])==WL3_LU_FOG && readers_hiding(&npcs[3])==0);
    fog_lit(10.5f,3.0f,1);render(&npcs[3]);CHECK(readers_hiding(&npcs[3])==0);
}
static void the_readers_follow_the_renderer(void) {
    two_by_three();fog_lit(6.0f,9.0f,1);
    CHECK(decision(&npcs[1])==WL3_LU_HIDDEN && readers_hiding(&npcs[1])==0);
    render(&npcs[1]);CHECK(readers_hiding(&npcs[1])==EVERY_READER);
    shares(&pcs[1],&npcs[1],1);wl3_lu_blockers_changed(&cache,WL3_LU_BY_DOOR);tick();
    CHECK(decision(&npcs[1])==WL3_LU_DRAWN && readers_hiding(&npcs[1])==0);
    render(&npcs[1]);CHECK(readers_hiding(&npcs[1])==0);
    shares(&pcs[1],&npcs[1],0);wl3_lu_blockers_changed(&cache,WL3_LU_BY_DOOR);tick();render(&npcs[1]);
    CHECK(readers_hiding(&npcs[1])==EVERY_READER);
    oracle_lies=1;render(&npcs[1]);CHECK(now_saw==FOG_LIT && readers_hiding(&npcs[1])==0);
    oracle_lies=0;render(&npcs[1]);CHECK(readers_hiding(&npcs[1])==EVERY_READER);
    fow_present=0;CHECK(readers_hiding(&npcs[1])==0);
}
static void an_enemy_back_in_its_slot_starts_unhidden(void) {
    int was;
    one_hidden_one_drawn();was=slot(&npcs[1]);
    leave(&npcs[1]);observe_now();enlist(&npcs[1],KIND_NPC,1,2,0,6.0f,9.0f);tick();
    CHECK(slot(&npcs[1])==was && decision(&npcs[1])==WL3_LU_HIDDEN && readers_hiding(&npcs[1])==0);
    one_hidden_one_drawn();was=slot(&npcs[1]);
    leave(&npcs[1]);observe_now();enlist(&npcs[3],KIND_NPC,1,2,0,10.5f,3.0f);tick();
    CHECK(slot(&npcs[3])==was && decision(&npcs[3])==WL3_LU_HIDDEN && readers_hiding(&npcs[3])==0);
}
static void a_new_fog_system_is_left_to_the_base_game_until_its_first_tick(void) {
    one_hidden_one_drawn();
    fow_fields(&fow_obj2,raw2);raw2[model_cell(6.0f,9.0f)*4]=FOG_LIT;current_fow=&fow_obj2;
    render(&npcs[1]);render(&npcs[0]);
    CHECK(now_saw==0 && byte_at(raw2,6.0f,9.0f)==FOG_LIT && byte_at(raw2,6.0f,3.0f)==0 && readers_hiding(&npcs[1])==0);
    render(&npcs[1]);CHECK(now_saw==FOG_LIT);
    tick();CHECK(late_cache_fow==(void *)&fow_obj2 && decision(&npcs[1])==WL3_LU_HIDDEN && readers_hiding(&npcs[1])==0);
    render(&npcs[1]);CHECK(readers_hiding(&npcs[1])==EVERY_READER);
    current_fow=&fow_obj;
}
static void the_reader_mark_needs_the_renderer_and_the_decision(void) {
    wl3_lu_seen seen;size_t e;
    wl3_lu_reset(&cache);memset(&seen,0,sizeof(seen));
    seen.mob=&npcs[0].mob;seen.zone=&zone_obj[0];seen.side=WL3_LU_ENEMY;seen.rule_on=1;
    (void)wl3_lu_observe(&cache,&seen,1,NULL,0,NULL);e=(size_t)wl3_lu_find(&cache,WL3_LU_ENEMY,&npcs[0].mob);
    wl3_lu_note_renderer(&cache,e,1);CHECK(!wl3_lu_reader_hidden(&cache,e));
    cache.enemy[e].decision=WL3_LU_HIDDEN;CHECK(wl3_lu_reader_hidden(&cache,e));
    wl3_lu_note_renderer(&cache,e,0);CHECK(!wl3_lu_reader_hidden(&cache,e));
    wl3_lu_note_renderer(&cache,e,1);(void)wl3_lu_observe(&cache,NULL,0,NULL,0,NULL);
    CHECK(!wl3_lu_reader_hidden(&cache,e) && !cache.enemy[e].hidden_by_rule);
    wl3_lu_note_renderer(&cache,e,1);CHECK(!cache.enemy[e].hidden_by_rule);
}
static void off_the_readers_are_the_original_alone(void) {
    one_hidden_one_drawn();cursor_active=0;CHECK(hover_takes(&npcs[1]) && !highlight_calls);
    CHECK(self_aim(&npcs[1].body)==&npcs[1].highlight);
    one_hidden_one_drawn();lines_active=0;CHECK(preview(&npcs[1]) && preview_asked_the_game(&npcs[1]));
    one_hidden_one_drawn();gamepad_active=0;pad_move(&npcs[1]);CHECK(pad_passed_on(&npcs[1].mob));
    one_hidden_one_drawn();panel_active=0;CHECK(panel(&npcs[1]) && fog_calls==1 && panel_asked_the_fog());
    one_hidden_one_drawn();units_active=0;CHECK(readers_hiding(&npcs[1])==0 && highlight_calls==1);
    one_hidden_one_drawn();zone_rule[0]=WL3_LOS_OFF;settle();
    CHECK(decision(&npcs[1])==WL3_LU_FOG && readers_hiding(&npcs[1])==0 && highlight_calls==1);
    render(&npcs[1]);CHECK(readers_hiding(&npcs[1])==0);
    setup();enlist(&pcs[0],KIND_PC,0,232,0,3.0f,3.0f);enlist(&npcs[0],KIND_NPC,1,2,0,6.0f,3.0f);
    leave(&pcs[0]);leave(&npcs[0]);settle();render(&npcs[0]);
    CHECK(readers_hiding(&npcs[0])==0 && highlight_calls==1);
}
static void test_readers(void) {
    every_reader_takes_an_enemy_the_rule_hides_as_hidden_and_no_other_unit();
    the_cursor_over_an_enemy_the_rule_hides_is_over_empty_ground();self_aim_gets_no_highlight_for_an_enemy_the_rule_hides();
    the_gamepad_takes_the_square_of_an_enemy_the_rule_hides_as_empty();the_panel_takes_an_enemy_the_rule_hides_as_not_visible();
    the_move_preview_skips_an_enemy_the_rule_hides();an_enemy_the_fog_decides_is_the_base_games_to_every_reader();
    the_readers_follow_the_renderer();an_enemy_back_in_its_slot_starts_unhidden();
    a_new_fog_system_is_left_to_the_base_game_until_its_first_tick();the_reader_mark_needs_the_renderer_and_the_decision();
    off_the_readers_are_the_original_alone();
    printf("PASS two_way_los_units targeting readers: for an enemy the rule hides here SetCurrentTransform gets no "
           "transform (also through a collider whose highlight is that enemy) and returns the original's currentTargetable, "
           "SelfAim's GetHighlight gets null, SetCurrentNodeForCombat gets no occupant, the inspection panel's IsVisible "
           "answers false without asking the fog and Mob.CanAttack false without asking the game; a drawn enemy, a party "
           "unit, a fog-decided enemy, ground and no transform pass the caller's values on; every reader follows the "
           "renderer: hidden only once UpdateNow has hidden it by the rule, takeable as soon as the decision draws it, "
           "the fog's own result where UpdateNow kept it (a cell read differently) and with no fog system; an enemy back "
           "in a freed slot, itself or another, starts unhidden; a new fog system is the base game's until its first "
           "tick, which resets the cache before the original LateUpdate; with a feature, drawn units or the fight's rule "
           "off, or outside fights, each reader is the original with the caller's arguments and the cursor reads no "
           "highlight\n");
}

/* ---- the off paths --------------------------------------------------------------------------------------------- */
static void inactive_update_now_is_the_original_alone(void) {
    unsigned char before[sizeof(raw)];
    two_by_three();draw_npc0();
    fog_lit(6.0f,9.0f,1);memcpy(before,raw,sizeof(raw));units_active=0;
    render(&npcs[0]);render(&npcs[1]);
    CHECK(now_calls==2 && now_saw!=0 && !memcmp(raw,before,sizeof(raw)) && last_call.object==&npcs[1].renderer);
    CHECK(last_call.time==1.0f && last_call.method==(const MethodInfo *)(uintptr_t)0x66);
}
static void inactive_late_update_is_the_original_alone(void) {
    unsigned char before[sizeof(raw)];
    setup();enlist(&pcs[0],KIND_PC,0,232,0,3.0f,3.0f);enlist(&npcs[0],KIND_NPC,1,2,0,6.0f,3.0f);
    memcpy(before,raw,sizeof(raw));units_active=0;
    tick();
    CHECK(late_calls==1 && last_call.object==&fow_obj && last_call.method==(const MethodInfo *)(uintptr_t)0x55);
    CHECK(!zones_reads && !call_count && slot(&pcs[0])<0 && !memcmp(raw,before,sizeof(raw)));
}
static void another_fog_systems_late_update_is_the_original_alone(void) {
    two_by_three();fow_fields(&fow_obj2,raw2);zones_reads=0;
    late_detour(&fow_obj2,(const MethodInfo *)(uintptr_t)0x55);
    CHECK(late_calls && last_call.object==&fow_obj2 && !zones_reads && cache_fow==&fow_obj && every_pair_current());
}
static void rule_off_writes_nothing(void) {
    unsigned char before[sizeof(raw)];
    setup();zone_rule[0]=WL3_LOS_OFF;fog_lit(6.0f,3.0f,1);memcpy(before,raw,sizeof(raw));
    enlist(&pcs[0],KIND_PC,0,232,0,3.0f,3.0f);enlist(&npcs[0],KIND_NPC,1,2,0,6.0f,3.0f);shares(&pcs[0],&npcs[0],1);
    settle();render(&npcs[0]);
    CHECK(!call_count && decision(&npcs[0])==WL3_LU_FOG && now_saw!=0 && !memcmp(raw,before,sizeof(raw)));
}
static void outside_combat_writes_nothing(void) {
    unsigned char before[sizeof(raw)];
    setup();memcpy(before,raw,sizeof(raw));
    enlist(&pcs[0],KIND_PC,0,232,0,3.0f,3.0f);enlist(&npcs[0],KIND_NPC,1,2,0,6.0f,3.0f);shares(&pcs[0],&npcs[0],1);
    leave(&pcs[0]);leave(&npcs[0]);settle();render(&npcs[0]);
    CHECK(!call_count && slot(&npcs[0])<0 && now_calls==1 && !memcmp(raw,before,sizeof(raw)));
}
static void no_fog_system_writes_nothing(void) {
    two_by_three();shares(&pcs[0],&npcs[0],1);wl3_lu_blockers_changed(&cache,WL3_LU_BY_DOOR);fow_present=0;
    render(&npcs[0]);CHECK(now_calls==1 && !stamps.n);
}
static void door_and_cover_pass_through(void) {
    object door,cover,attacker;bool r;
    two_by_three();
    door_detour(&door,(const MethodInfo *)(uintptr_t)0x77);
    CHECK(door_calls==1 && last_call.object==&door && last_call.method==(const MethodInfo *)(uintptr_t)0x77 && none_current());
    two_by_three();cover_result=true;
    r=cover_detour(&cover,4,&attacker,2,true,false,(const MethodInfo *)(uintptr_t)0x78);
    CHECK(r && cover_calls==1 && last_call.object==&cover && last_call.state==4 && last_call.attacker==&attacker);
    CHECK(last_call.direction==2 && last_call.silent && !last_call.on_start && none_current());
    two_by_three();cover_result=false;
    CHECK(!cover_detour(&cover,4,&attacker,2,false,true,NULL) && last_call.on_start && every_pair_current());
    two_by_three();doors_active=0;cover_active=0;cover_result=true;
    door_detour(&door,NULL);CHECK(cover_detour(&cover,1,NULL,0,false,false,NULL) && door_calls==1 && every_pair_current());
    two_by_three();units_active=0;
    door_detour(&door,NULL);(void)cover_detour(&cover,1,NULL,0,false,false,NULL);units_active=1;CHECK(every_pair_current());
}
static void an_obstacles_blocker_refresh_invalidates_every_fight(void) {
    object obstacle;
    two_by_three();on_obstacle_blockers(&obstacle);CHECK(none_current());
    two_by_three();units_active=0;on_obstacle_blockers(&obstacle);units_active=1;CHECK(every_pair_current());
}
static void test_off_paths(void) {
    inactive_update_now_is_the_original_alone();inactive_late_update_is_the_original_alone();
    another_fog_systems_late_update_is_the_original_alone();rule_off_writes_nothing();
    outside_combat_writes_nothing();no_fog_system_writes_nothing();door_and_cover_pass_through();
    an_obstacles_blocker_refresh_invalidates_every_fight();
    printf("PASS two_way_los_units off paths: with the feature inactive UpdateNow and LateUpdate are the original alone "
           "with the caller's arguments and nothing is read or written, and so is LateUpdate of a FOWSystem other than "
           "FOWSystem.instance; with the fight's rule off (option off, mixed session, bypass, no host message) or "
           "outside combat no pair is computed, every enemy keeps the fog's result and the texture is untouched; no fog "
           "system, no write; the door and cover detours call the original with its arguments, pass the result through, "
           "and move the counter only when active (cover: only on a change); a destructible obstacle's blocker refresh "
           "moves every fight's counter while the feature is active\n");
}

/* ---- the cost observer (los_cost) ---------------------------------------------------------------------------- */
static uint64_t cost_reads;
static struct { void *fow;wl3_lu_cost_tick t;int count; } cost_tick;
static uint64_t cost_clock(void) {++cost_reads;return ++cost_now;}
static void cost_tick_fn(void *fow,const wl3_lu_cost_tick *t) {cost_tick.fow=fow;cost_tick.t=*t;++cost_tick.count;}
static void the_tick_reports_the_late_and_units_spans(void) {
    static const wl3_lu_cost_observer o={cost_clock,cost_tick_fn};
    two_by_three();shares(&pcs[0],&npcs[0],1);wl3_lu_blockers_changed(&cache,WL3_LU_BY_DOOR);
    memset(&cost_tick,0,sizeof(cost_tick));cost_reads=0;shares_seen_at=0;call_count=0;
    wl3_lu_set_cost_observer(&o);tick();
    CHECK(cost_tick.count==1 && cost_tick.fow==current_fow && cost_reads==3 && call_count>0);
    CHECK(cost_tick.t.late_start==late_seen_at && late_seen_at<cost_tick.t.units_start);
    CHECK(cost_tick.t.units_start<=shares_seen_at && shares_seen_at<cost_tick.t.units_end && !cost_tick.t.renderer_calls);
    units_active=0;tick();units_active=1;
    late_detour(&fow_obj2,NULL);
    CHECK(cost_tick.count==1 && late_calls>=3);
    wl3_lu_set_cost_observer(NULL);cost_reads=0;tick();render(&npcs[0]);
    CHECK(!cost_reads && cost_tick.count==1);
}
static void the_update_now_share_is_the_drawn_units_own(void) {
    static const wl3_lu_cost_observer o={cost_clock,cost_tick_fn};
    two_by_three();draw_npc0();
    memset(&cost_tick,0,sizeof(cost_tick));wl3_lu_set_cost_observer(&o);now_cost_ticks=100;
    render(&npcs[0]);render_in_late=1;tick();render_in_late=0;
    CHECK(cost_tick.count==1 && cost_tick.t.renderer_calls==2 && cost_tick.t.renderers==4 && cost_tick.t.renderers_in_late==2);
    tick();
    CHECK(cost_tick.count==2 && !cost_tick.t.renderer_calls && !cost_tick.t.renderers && !cost_tick.t.renderers_in_late);
    render(&npcs[0]);wl3_lu_set_cost_observer(&o);tick();
    CHECK(cost_tick.count==3 && !cost_tick.t.renderer_calls);
    wl3_lu_set_cost_observer(NULL);now_cost_ticks=0;
}
static void test_cost_observer(void) {
    the_tick_reports_the_late_and_units_spans();the_update_now_share_is_the_drawn_units_own();
    printf("PASS two_way_los_units cost observer: with one set, the tick on FOWSystem.instance reports the original "
           "LateUpdate's span and the drawn units' after it, read on the observer's clock, with their own work in each "
           "FOWRenderers.UpdateNow since the last tick (the game's UpdateNow left out) and the part inside LateUpdate; "
           "binding the observer starts that share from zero; none for another FOWSystem or while inactive, and no clock "
           "read with none set\n");
}

/* ---- the fog copy ---------------------------------------------------------------------------------------------- */
#define DISABLE_METHOD ((const MethodInfo *)(uintptr_t)0x77)
static void copy_on(void) {late_observer=after_late;}
static void reload(void) {set_byte(current_fow,FOW_JOBS_RUNNING,1);reload_on_late=1;tick();}
static unsigned char *field_of(object *fow) {return (unsigned char *)F(void *,fow,FOW_RAW);}
static void texture_pattern(unsigned char *texture) {
    size_t i;
    for(i=0;i<GRID_SIZE*GRID_SIZE;++i){texture[i*4+1]=(unsigned char)(i*3);texture[i*4+2]=(unsigned char)(i*5);texture[i*4+3]=(unsigned char)i;}
}
static int copy_is_texture_plus_stamps(const unsigned char *copy,const unsigned char *texture) {
    size_t i;int ok=1;
    for(i=0;i<GRID_SIZE*GRID_SIZE;++i) {
        ok&=!memcmp(copy+i*4+1,texture+i*4+1,3) && texture[i*4]==fog_r[i];
        ok&=wl3_lu_stamped(&stamps,i)?copy[i*4]==WL3_LU_STAMPED:copy[i*4]==texture[i*4];
    }
    return ok;
}
static wl3_los_v3 eye_of_unit(const fake_unit *u) {return get_v3(&u->eye,TRANSFORM_POSITION);}

static void the_stamps_go_to_the_copy_and_never_to_the_texture(void) {
    int cycle,each=1,mark;
    two_by_three();texture_pattern(raw);copy_on();mark=logs;
    reload();
    CHECK(held.fow==&fow_obj && field_of(&fow_obj)==held.copy && field_of(&fow_obj)!=raw && !memcmp(held.copy,raw,sizeof(raw)));
    CHECK(logged_since(mark,"two_way_los_fog_copy: in place for a 24 x 24 fog (2 KiB); FOWSystem's readers read the copy"));
    fog_r[model_cell(6.0f,9.0f)]=FOG_LIT;reload();draw_npc0();render(&npcs[0]);render(&npcs[1]);
    CHECK(decision(&npcs[0])==WL3_LU_DRAWN && decision(&npcs[1])==WL3_LU_HIDDEN && stamps.n);
    CHECK(byte_at(field_of(&fow_obj),6.0f,3.0f)==WL3_LU_STAMPED && r_at(6.0f,3.0f)==0);
    CHECK(fake_fog_visible(&fow_obj,eye_of_unit(&npcs[0])) && wl3_lu_fog_visible_at(eye_of_unit(&npcs[0]),NULL)==0);
    CHECK(now_saw==0 && now_saw_texture==FOG_LIT && byte_at(field_of(&fow_obj),6.0f,9.0f)==FOG_LIT && r_at(6.0f,9.0f)==FOG_LIT);
    CHECK(copy_is_texture_plus_stamps(field_of(&fow_obj),raw));
    for(cycle=0;cycle<4;++cycle) {
        fog_r[model_cell(1.5f,1.5f)]=cycle%2?0:FOG_LIT;fog_r[model_cell(6.0f,3.0f)]=cycle==2?FOG_LIT:0;
        reload();render(&npcs[0]);
        each&=field_of(&fow_obj)==held.copy && copy_is_texture_plus_stamps(held.copy,raw);
        each&=byte_at(held.copy,6.0f,3.0f)==WL3_LU_STAMPED && fake_fog_visible(&fow_obj,eye_of_unit(&npcs[0]));
    }
    CHECK(each && points==1 && copy_cost.copies==6 && !releases);
}
static void without_a_reload_there_is_no_copy_yet(void) {
    two_by_three();copy_on();draw_npc0();
    CHECK(!held.fow && field_of(&fow_obj)==raw && r_at(6.0f,3.0f)==WL3_LU_STAMPED);
    reload();
    CHECK(held.fow==&fow_obj && r_at(6.0f,3.0f)==0 && byte_at(field_of(&fow_obj),6.0f,3.0f)==WL3_LU_STAMPED);
    CHECK(copy_is_texture_plus_stamps(field_of(&fow_obj),raw));
}
static void the_switch_gives_the_texture_its_stamps_back_at_the_next_reload(void) {
    int mark;unsigned char *first;
    two_by_three();copy_on();reload();draw_npc0();first=held.copy;
    CHECK(wl3_fc_test_switch(0)==-1);config.debug_hooks=1;CHECK(wl3_fc_test_switch(0)==-1);
    config.debug_hooks=0;local_test=1;CHECK(wl3_fc_test_switch(0)==-1);
    reload();CHECK(held.fow==&fow_obj && r_at(6.0f,3.0f)==0);
    config.debug_hooks=1;mark=logs;
    CHECK(wl3_fc_test_switch(-1)==1 && logs==mark && wl3_fc_test_switch(0)==0 && wl3_fc_test_switch(0)==0 && logs==mark+1);
    CHECK(strstr(last_log(),"two_way_los_fog_copy LOCAL TEST copy off from the next fog update")!=NULL);
    tick();render(&npcs[0]);CHECK(held.fow==&fow_obj && field_of(&fow_obj)!=raw && r_at(6.0f,3.0f)==0);
    reload();
    CHECK(!held.fow && field_of(&fow_obj)==raw && r_at(6.0f,3.0f)==WL3_LU_STAMPED && fake_fog_visible(&fow_obj,eye_of_unit(&npcs[0])));
    CHECK(logged_since(mark,"two_way_los_fog_copy: released (the local test switch is off): copies=2 "));
    CHECK(frees==1 && last_freed==first && releases==1);
    reload();render(&npcs[0]);CHECK(!held.fow && r_at(6.0f,3.0f)==WL3_LU_STAMPED);
    CHECK(wl3_fc_test_switch(1)==1 && strstr(last_log(),"copy on from the next fog update"));
    tick();CHECK(!held.fow && field_of(&fow_obj)==raw);
    reload();
    CHECK(held.fow==&fow_obj && r_at(6.0f,3.0f)==0 && byte_at(field_of(&fow_obj),6.0f,3.0f)==WL3_LU_STAMPED && points==2);
    CHECK(copy_cost.copies==1 && allocs==2);
}
static void a_rebuilt_texture_is_copied_and_given_back_before_on_disable(void) {
    int mark;
    two_by_three();copy_on();reload();draw_npc0();memset(raw2,0,sizeof(raw2));texture_pattern(raw2);
    set_byte(&fow_obj,FOW_JOBS_RUNNING,1);reload_on_late=swap_on_late=1;tick();
    CHECK(held.fow==&fow_obj && held.real==raw2 && field_of(&fow_obj)==held.copy && byte_at(raw2,6.0f,3.0f)==0);
    CHECK(copy_is_texture_plus_stamps(held.copy,raw2) && byte_at(held.copy,6.0f,3.0f)==WL3_LU_STAMPED);
    disable_detour(&fow_obj2,DISABLE_METHOD);
    CHECK(disabled.calls==1 && disabled.fow==&fow_obj2 && held.fow==&fow_obj && field_of(&fow_obj)==held.copy);
    mark=logs;disable_detour(&fow_obj,DISABLE_METHOD);
    CHECK(disabled.calls==2 && disabled.fow==&fow_obj && disabled.method==DISABLE_METHOD && disabled.field==raw2);
    CHECK(!held.fow && field_of(&fow_obj)==raw2 && releases==1 && frees==1);
    CHECK(logged_since(mark,"two_way_los_fog_copy: released (FOWSystem.OnDisable): copies=2 "));
}
static void a_fog_that_is_no_longer_the_instance_gets_its_texture_back(void) {
    int mark;unsigned char *copy;
    two_by_three();copy_on();reload();draw_npc0();copy=held.copy;
    fow_fields(&fow_obj2,raw2);current_fow=&fow_obj2;mark=logs;
    tick();
    CHECK(held.fow==&fow_obj && field_of(&fow_obj2)==raw2 && field_of(&fow_obj)==copy && !parked[0].fow);
    late_detour(&fow_obj,(const MethodInfo *)(uintptr_t)0x55);
    CHECK(!held.fow && field_of(&fow_obj)==raw && logged_since(mark,"released (the fog isn't FOWSystem.instance)"));
    CHECK(frees==1 && last_freed==copy);
    reload();
    CHECK(held.fow==&fow_obj2 && field_of(&fow_obj2)==held.copy && decision(&npcs[0])==WL3_LU_DRAWN && !parked[0].fow);
    CHECK(byte_at(held.copy,6.0f,3.0f)==WL3_LU_STAMPED && byte_at(raw2,6.0f,3.0f)==0);
    current_fow=&fow_obj;
}
static void a_new_instance_takes_a_copy_and_the_holder_gets_its_texture_back_when_it_runs(void) {
    int mark;unsigned char *copy;wl3_fc_summary s;
    two_by_three();copy_on();reload();draw_npc0();copy=held.copy;
    fow_fields(&fow_obj2,raw2);current_fow=&fow_obj2;mark=logs;
    reload();
    CHECK(held.fow==&fow_obj2 && field_of(&fow_obj2)==held.copy && held.real==raw2 && copy_cost.copies==1 && points==2);
    CHECK(parked[0].fow==&fow_obj && parked[0].copy==copy && parked[0].real==raw && field_of(&fow_obj)==copy && !frees);
    CHECK(logged_since(mark,"two_way_los_fog_copy: FOWSystem.instance takes a copy while another fog holds one"));
    CHECK(!logged_since(mark,"as if it went away") && wl3_fc_summary_read(&s) && s.held && s.parked==1);
    reload();
    CHECK(byte_at(held.copy,6.0f,3.0f)==WL3_LU_STAMPED && byte_at(raw2,6.0f,3.0f)==0 && field_of(&fow_obj)==copy && !frees);
    mark=logs;late_detour(&fow_obj,(const MethodInfo *)(uintptr_t)0x55);
    CHECK(!parked[0].fow && field_of(&fow_obj)==raw && frees==1 && last_freed==copy && held.fow==&fow_obj2);
    CHECK(logged_since(mark,"two_way_los_fog_copy: a previous holder's copy released (its LateUpdate ran)"));
    current_fow=&fow_obj;
}
static void a_parked_fog_gets_its_texture_back_at_its_on_disable(void) {
    int mark;unsigned char *copy;
    two_by_three();copy_on();reload();copy=held.copy;
    fow_fields(&fow_obj2,raw2);current_fow=&fow_obj2;reload();mark=logs;
    disable_detour(&fow_obj,DISABLE_METHOD);
    CHECK(disabled.calls==1 && disabled.fow==&fow_obj && disabled.field==raw && field_of(&fow_obj)==raw);
    CHECK(!parked[0].fow && frees==1 && last_freed==copy && held.fow==&fow_obj2 && field_of(&fow_obj2)==held.copy);
    CHECK(logged_since(mark,"two_way_los_fog_copy: a previous holder's copy released (FOWSystem.OnDisable)"));
    current_fow=&fow_obj;
}
static void a_take_over_without_memory_parks_the_holder_and_frees_its_copy_once(void) {
    int mark;unsigned char *copy;
    two_by_three();copy_on();reload();copy=held.copy;
    fow_fields(&fow_obj2,raw2);current_fow=&fow_obj2;alloc_fails=1;mark=logs;
    reload();
    CHECK(!held.fow && parked[0].fow==&fow_obj && parked[0].copy==copy && field_of(&fow_obj2)==raw2 && !frees);
    CHECK(logged_since(mark,"no copy for this fog (no memory for it)") && !logged_since(mark,"takes a copy"));
    late_detour(&fow_obj,(const MethodInfo *)(uintptr_t)0x55);
    CHECK(frees==1 && last_freed==copy && !parked[0].fow && !held.fow && field_of(&fow_obj)==raw);
    alloc_fails=0;reload();CHECK(held.fow==&fow_obj2 && field_of(&fow_obj2)==held.copy && frees==1);
    current_fow=&fow_obj;
}
static void parked_records_are_bounded_and_a_fog_that_went_away_is_never_written(void) {
    unsigned char *copies[WL3_COUNT(other_fogs)];size_t i,last=WL3_COUNT(other_fogs)-1;int mark=0,each=1,once=1,kept=1;
    two_by_three();copy_on();
    for(i=0;i<=last;++i) {
        fow_fields(&other_fogs[i],other_textures[i]);current_fow=&other_fogs[i];fow_texture=other_textures[i];
        mark=logs;reload();copies[i]=held.fow==&other_fogs[i]?held.copy:NULL;
        once&=logged_since(mark,"as if it went away without FOWSystem.OnDisable")==(i==2);
        each&=held.fow==&other_fogs[i<WL3_FC_MAX_PARKED?i:WL3_FC_MAX_PARKED];
    }
    CHECK(each && once && !frees && allocs==WL3_FC_MAX_PARKED+1 && !copies[last] && field_of(&other_fogs[last])==other_textures[last]);
    for(i=0;i<WL3_FC_MAX_PARKED;++i)kept&=parked[i].fow==&other_fogs[i] && field_of(&other_fogs[i])==copies[i];
    CHECK(kept && logged_since(mark,"no copy for this fog (every record of a previous holder is taken)"));
    late_detour(&other_fogs[1],(const MethodInfo *)(uintptr_t)0x55);
    CHECK(!parked[1].fow && field_of(&other_fogs[1])==other_textures[1] && frees==1 && last_freed==copies[1]);
    mark=logs;reload();
    CHECK(held.fow==&other_fogs[last] && parked[1].fow==&other_fogs[WL3_FC_MAX_PARKED] && !logged_since(mark,"as if it went away"));
    for(i=0;i<WL3_FC_MAX_PARKED;++i)kept&=i==1 || field_of(&other_fogs[i])==copies[i];
    CHECK(kept && field_of(&other_fogs[WL3_FC_MAX_PARKED])==copies[WL3_FC_MAX_PARKED] && frees==1);
    current_fow=&fow_obj;fow_texture=raw;
}
static void a_new_fog_at_a_parked_fogs_address_gives_back_that_record_and_takes_a_copy(void) {
    unsigned char *copies[WL3_FC_MAX_PARKED+1];size_t i,last=WL3_COUNT(other_fogs)-1;
    two_by_three();copy_on();
    for(i=0;i<=WL3_FC_MAX_PARKED;++i) {
        fow_fields(&other_fogs[i],other_textures[i]);current_fow=&other_fogs[i];fow_texture=other_textures[i];
        reload();copies[i]=held.copy;
    }
    CHECK(parked[0].fow==&other_fogs[0] && parked_index(NULL)<0 && held.fow==&other_fogs[WL3_FC_MAX_PARKED] && !frees);
    fow_fields(&other_fogs[0],other_textures[last]);fow_texture=other_textures[last];current_fow=&other_fogs[0];
    reload();
    CHECK(frees==1 && last_freed==copies[0] && held.fow==&other_fogs[0] && held.real==other_textures[last]);
    CHECK(field_of(&other_fogs[0])==held.copy && parked[0].fow==&other_fogs[WL3_FC_MAX_PARKED]);
    current_fow=&fow_obj;fow_texture=raw;
}
static void frames_while_the_fogs_jobs_run_keep_the_copy_and_its_stamps(void) {
    int f,ok=1;
    two_by_three();copy_on();reload();draw_npc0();render(&npcs[0]);
    CHECK(byte_at(held.copy,6.0f,3.0f)==WL3_LU_STAMPED && copy_cost.copies==1);
    set_byte(current_fow,FOW_JOBS_RUNNING,1);
    for(f=0;f<4;++f) {
        tick();render(&npcs[0]);
        ok&=byte_at(field_of(&fow_obj),6.0f,3.0f)==WL3_LU_STAMPED && fake_fog_visible(&fow_obj,eye_of_unit(&npcs[0])) &&
            now_saw==WL3_LU_STAMPED;
    }
    CHECK(ok && copy_cost.copies==1 && r_at(6.0f,3.0f)==0);
    reload_on_late=1;tick();CHECK(copy_cost.copies==2 && byte_at(field_of(&fow_obj),6.0f,3.0f)==WL3_LU_STAMPED);
}
static void the_copys_time_counts_in_the_drawn_units_frame(void) {
    wl3_lu_stats *s=&cache.zone[0].stats;
    two_by_three();copy_on();reload();s->max_frame_us=0;s->frames_over_budget=0;
    copy_clock_step=WL3_LU_FRAME_BUDGET_US/2;reload();
    CHECK(copy_cost.last_us==WL3_LU_FRAME_BUDGET_US/2 && s->max_frame_us==WL3_LU_FRAME_BUDGET_US && !s->frames_over_budget);
}
static void the_summary_reads_the_record_not_the_fog(void) {
    wl3_fc_summary s;
    two_by_three();copy_on();reload();
    CHECK(wl3_fc_summary_read(&s) && s.held && !s.parked && s.points==1);
    set_ptr(&fow_obj,FOW_RAW,raw2);
    CHECK(wl3_fc_summary_read(&s) && s.held && s.size==GRID_SIZE);
    tick();CHECK(wl3_fc_summary_read(&s) && !s.held && !held.fow && s.releases==1);
}
static void without_memory_for_it_there_is_no_copy(void) {
    int mark;
    two_by_three();copy_on();alloc_fails=1;mark=logs;reload();
    CHECK(!held.fow && field_of(&fow_obj)==raw && allocs==1 && logs==mark+1);
    CHECK(strstr(last_log(),"two_way_los_fog_copy: no copy for this fog (no memory for it)")!=NULL);
    alloc_fails=0;reload();CHECK(held.fow==&fow_obj && allocs==2);
}
static void a_field_changed_outside_a_reload_is_left_to_the_game_and_the_tick_stamps_it(void) {
    int mark;
    two_by_three();copy_on();reload();draw_npc0();mark=logs;
    memset(raw2,0,sizeof(raw2));set_ptr(&fow_obj,FOW_RAW,raw2);tick();
    CHECK(!held.fow && field_of(&fow_obj)==raw2 && logged_since(mark,"released (the field changed outside a reload)"));
    CHECK(byte_at(raw2,6.0f,3.0f)==WL3_LU_STAMPED && r_at(6.0f,3.0f)==0);
}
static void a_field_changed_outside_a_reload_is_stamped_and_read_afresh_by_update_now(void) {
    int mark,stamped=-1;size_t cell=model_cell(6.0f,3.0f);
    two_by_three();copy_on();reload();draw_npc0();mark=logs;
    memset(raw2,0,sizeof(raw2));raw2[cell*4]=FOG_LIT;set_ptr(&fow_obj,FOW_RAW,raw2);
    CHECK(wl3_lu_fog_visible_at(eye_of_unit(&npcs[0]),&stamped)==1 && !stamped);
    render(&npcs[0]);
    CHECK(now_saw==WL3_LU_STAMPED && wl3_lu_stamped(&stamps,cell) && wl3_lu_fog_byte(&stamps,cell,raw2)==FOG_LIT);
    tick();
    CHECK(!held.fow && field_of(&fow_obj)==raw2 && logged_since(mark,"released (the field changed outside a reload)"));
    CHECK(byte_at(raw2,6.0f,3.0f)==WL3_LU_STAMPED && r_at(6.0f,3.0f)==0 && wl3_lu_fog_byte(&stamps,cell,raw2)==FOG_LIT);
}
static void a_texture_that_does_not_fit_gets_no_copy(void) {
    int mark;
    two_by_three();copy_on();set_int(&fow_obj,FOW_RAW+8,GRID_SIZE*GRID_SIZE-1);mark=logs;
    reload();reload();
    CHECK(!held.fow && field_of(&fow_obj)==raw && logs==mark+1);
    CHECK(strstr(last_log(),"two_way_los_fog_copy: no copy for this fog (the texture's length isn't its size squared)")!=NULL);
    set_int(&fow_obj,FOW_RAW+8,GRID_SIZE*GRID_SIZE);reload();CHECK(held.fow==&fow_obj && held.cells==GRID_SIZE*GRID_SIZE);
    set_int(&fow_obj,FOW_TEXTURE_SIZE,12);set_int(&fow_obj,FOW_SIZE_MINUS_ONE,11);set_int(&fow_obj,FOW_RAW+8,144);
    set_byte(&fow_obj,FOW_JOBS_RUNNING,1);reload_on_late=swap_on_late=1;mark=logs;tick();
    CHECK(!held.fow && field_of(&fow_obj)==raw2 && logged_since(mark,"released (the texture doesn't fit: the texture was rebuilt at another size)"));
    reload();CHECK(held.fow==&fow_obj && held.cells==144 && held.real==raw2 && field_of(&fow_obj)==held.copy);
    set_byte(&fow_obj,FOW_DISPOSED,1);mark=logs;tick();CHECK(held.fow==&fow_obj);
    reload();
    CHECK(!held.fow && field_of(&fow_obj)==raw2 && logged_since(mark,"released (the texture doesn't fit: the fog has disposed of its buffers)"));
}
static uint64_t backward_clock_us(void) {return clock_us-=5;}
static void the_copy_times_and_the_fogs_update_times_are_reported(void) {
    wl3_fc_summary s;uint32_t at[WL3_FC_UPDATE_TIMES];
    two_by_three();copy_on();copy_clock_step=7;
    reload();reload();
    CHECK(wl3_fc_summary_read(&s) && s.held && s.switched_on && s.size==GRID_SIZE && s.points==1 && !s.releases);
    CHECK(s.cost.copies==2 && s.cost.last_us==7 && s.cost.max_us==7 && s.cost.sum_us==14 && !s.reloads.count && !day_reads);
    local_test=1;config.debug_hooks=1;day_ms=61200000u;reload();day_ms+=597;reload();tick();
    CHECK(wl3_fc_summary_read(&s) && s.reloads.count==2 && day_reads==2);
    CHECK(wl3_fc_times_recent(&s.reloads,at,WL3_COUNT(at))==2 && at[0]==61200000u && at[1]==61200597u);
    fow_fields(&fow_obj2,raw2);set_byte(&fow_obj2,FOW_JOBS_RUNNING,1);reload_on_late=1;
    late_detour(&fow_obj2,(const MethodInfo *)(uintptr_t)0x55);CHECK(day_reads==2 && !F(bool,&fow_obj2,FOW_JOBS_RUNNING));
    env.clock_us=backward_clock_us;reload();env.clock_us=copy_clock_us;
    CHECK(wl3_fc_summary_read(&s) && s.cost.copies==5 && !s.cost.last_us && s.cost.max_us==7 && s.cost.sum_us==28);
    fog_copy_active=0;CHECK(!wl3_fc_summary_read(&s) && !s.held && !s.cost.copies && wl3_fc_test_switch(-1)==-1);
}
static void inactive_the_fog_copy_changes_nothing(void) {
    two_by_three();copy_on();fog_copy_active=0;local_test=1;config.debug_hooks=1;
    reload();draw_npc0();reload();
    CHECK(!held.fow && field_of(&fow_obj)==raw && r_at(6.0f,3.0f)==WL3_LU_STAMPED && wl3_fc_test_switch(0)==-1);
    disable_detour(&fow_obj,DISABLE_METHOD);
    CHECK(disabled.calls==1 && disabled.fow==&fow_obj && disabled.method==DISABLE_METHOD && disabled.field==raw);
}
static void each_view_gets_one_step(void) {
    int holder,bits,fit,points_ok=1,refresh_ok=1,take_ok=1,keep_ok=1,release_ok=1,seen[5]={0,0,0,0,0};
    for(holder=WL3_FC_UNHELD;holder<=WL3_FC_HELD_ELSEWHERE;++holder)
    for(bits=0;bits<32;++bits)for(fit=WL3_FC_FITS;fit<=WL3_FC_RESIZED;++fit) {
        wl3_fc_view v;wl3_fc_step s;int fits=fit==WL3_FC_FITS,here=holder==WL3_FC_HELD_HERE,at_reload;
        v.holder=(wl3_fc_holder)holder;v.ticks_here=bits&1;v.reloaded=(bits>>1)&1;v.wanted=(bits>>2)&1;
        v.field_is_copy=(bits>>3)&1;v.can_park=(bits>>4)&1;v.fit=(wl3_fc_fit)fit;
        s=wl3_fc_decide(v);++seen[s.action];at_reload=v.ticks_here && v.reloaded && v.wanted;
        points_ok&=(s.action==WL3_FC_POINT)==(holder==WL3_FC_UNHELD && at_reload && fits);
        refresh_ok&=(s.action==WL3_FC_REFRESH)==(here && at_reload && fits);
        take_ok&=(s.action==WL3_FC_TAKE_OVER)==(holder==WL3_FC_HELD_ELSEWHERE && at_reload && fits && v.can_park);
        release_ok&=(s.action==WL3_FC_RELEASE)==(here && (!v.ticks_here || (!v.reloaded && !v.field_is_copy) ||
                                                         (v.reloaded && (!v.wanted || !fits))));
        if(s.action==WL3_FC_RELEASE)
            release_ok&=s.reason==(!v.ticks_here?WL3_FC_BY_INSTANCE:!v.reloaded?WL3_FC_BY_FIELD:!v.wanted?WL3_FC_BY_SWITCH:WL3_FC_BY_FIT);
        else if(s.action==WL3_FC_KEEP)
            keep_ok&=s.reason==(here || !at_reload?WL3_FC_BY_NONE:!fits?WL3_FC_BY_FIT:WL3_FC_BY_PARKED);
        else keep_ok&=s.reason==WL3_FC_BY_NONE;
    }
    CHECK(points_ok && refresh_ok && take_ok && release_ok && keep_ok && seen[0] && seen[1] && seen[2] && seen[3] && seen[4]);
}
static void a_texture_fits_when_whole_square_and_within_the_maximum(void) {
    static const unsigned char buffer[4]={0,0,0,0};const int max=WL3_FC_MAX_TEXTURE_SIZE;
    CHECK(wl3_fc_fit_of(0,buffer,16,4,0)==WL3_FC_FITS && wl3_fc_fit_of(0,buffer,max*max,max,0)==WL3_FC_FITS);
    CHECK(wl3_fc_fit_of(1,buffer,16,4,0)==WL3_FC_DISPOSED && wl3_fc_fit_of(0,NULL,16,4,0)==WL3_FC_NO_TEXTURE);
    CHECK(wl3_fc_fit_of(0,buffer,0,0,0)==WL3_FC_NO_TEXTURE && wl3_fc_fit_of(0,buffer,15,4,0)==WL3_FC_SIZE_DISAGREES);
    CHECK(wl3_fc_fit_of(0,buffer,16,-4,0)==WL3_FC_SIZE_DISAGREES && wl3_fc_fit_of(0,buffer,0x7FFFFFFF,46341,0)==WL3_FC_SIZE_DISAGREES);
    CHECK(wl3_fc_fit_of(0,buffer,17,4,0)==WL3_FC_SIZE_DISAGREES && wl3_fc_fit_of(0,buffer,131073,65537,0)==WL3_FC_SIZE_DISAGREES);
    CHECK(wl3_fc_fit_of(0,buffer,(max+1)*(max+1),max+1,0)==WL3_FC_TOO_LARGE);
    CHECK(wl3_fc_fit_of(0,buffer,16,4,16)==WL3_FC_FITS && wl3_fc_fit_of(0,buffer,16,4,25)==WL3_FC_RESIZED);
}
static void the_reload_times_keep_the_newest_oldest_first(void) {
    wl3_fc_times t;uint32_t at[WL3_FC_UPDATE_TIMES+4];uint32_t k;size_t n;int ordered=1;
    memset(&t,0,sizeof(t));CHECK(!wl3_fc_times_recent(&t,at,WL3_COUNT(at)));
    for(k=0;k<WL3_FC_UPDATE_TIMES+4;++k)wl3_fc_times_note(&t,1000u+k);
    n=wl3_fc_times_recent(&t,at,WL3_COUNT(at));
    for(k=0;k<n;++k)ordered&=at[k]==1004u+k;
    CHECK(n==WL3_FC_UPDATE_TIMES && ordered && wl3_fc_times_recent(&t,at,3)==3 && at[0]==1001u+WL3_FC_UPDATE_TIMES &&
          at[2]==1003u+WL3_FC_UPDATE_TIMES);
}
static void the_copy_cost_keeps_count_sum_last_and_longest(void) {
    wl3_fc_cost c;memset(&c,0,sizeof(c));
    wl3_fc_cost_note(&c,5);wl3_fc_cost_note(&c,9);wl3_fc_cost_note(&c,2);
    CHECK(c.copies==3 && c.sum_us==16 && c.last_us==2 && c.max_us==9);
}
static void benchmark_copy(void) {
    static const int sizes[]={256,1024};LARGE_INTEGER frequency,t0,t1;size_t k;
    QueryPerformanceFrequency(&frequency);
    for(k=0;k<WL3_COUNT(sizes);++k) {
        size_t bytes=(size_t)sizes[k]*(size_t)sizes[k]*4;unsigned char *from=(unsigned char *)malloc(bytes),*to=(unsigned char *)malloc(bytes);
        double first,mean;int run;
        if(!from || !to){free(from);free(to);printf("SKIP two_way_los_fog_copy benchmark: no %zu bytes\n",bytes);continue;}
        memset(from,0x5a,bytes);
        QueryPerformanceCounter(&t0);memcpy(to,from,bytes);QueryPerformanceCounter(&t1);
        first=(double)(t1.QuadPart-t0.QuadPart)*1e6/(double)frequency.QuadPart;
        QueryPerformanceCounter(&t0);
        for(run=0;run<50;++run){from[run]=(unsigned char)run;memcpy(to,from,bytes);}
        QueryPerformanceCounter(&t1);
        mean=(double)(t1.QuadPart-t0.QuadPart)*1e6/(double)frequency.QuadPart/50;
        CHECK(to[49]==49);
        printf("INFO two_way_los_fog_copy: copying a %d x %d fog texture (%zu KiB) takes %.1f us into memory not yet "
               "touched and %.1f us after (mean of 50, this PC)\n",sizes[k],sizes[k],bytes/1024,first,mean);
        free(from);free(to);
    }
}
static void test_fog_copy(void) {
    each_view_gets_one_step();a_texture_fits_when_whole_square_and_within_the_maximum();
    the_reload_times_keep_the_newest_oldest_first();the_copy_cost_keeps_count_sum_last_and_longest();
    printf("PASS two_way_los_fog_copy decisions: a copy is made (or refreshed) only for FOWSystem.instance right after a "
           "reload, when wanted and the texture fits, and while another fog holds one only with a record free to park "
           "that fog's; a held copy is released when its fog isn't the instance, when the field holds something else "
           "outside a reload, and at a reload when unwanted or not fitting, each with its reason; an instance that "
           "doesn't fit, or finds every record taken, is named; a texture fits when not disposed, present, whole square, "
           "within %d x %d and at the size held; the reload times keep the newest %u oldest first; the cost keeps count, "
           "sum, last and longest\n",WL3_FC_MAX_TEXTURE_SIZE,WL3_FC_MAX_TEXTURE_SIZE,WL3_FC_UPDATE_TIMES);
    the_stamps_go_to_the_copy_and_never_to_the_texture();without_a_reload_there_is_no_copy_yet();
    frames_while_the_fogs_jobs_run_keep_the_copy_and_its_stamps();
    the_switch_gives_the_texture_its_stamps_back_at_the_next_reload();a_rebuilt_texture_is_copied_and_given_back_before_on_disable();
    a_fog_that_is_no_longer_the_instance_gets_its_texture_back();
    a_new_instance_takes_a_copy_and_the_holder_gets_its_texture_back_when_it_runs();
    a_parked_fog_gets_its_texture_back_at_its_on_disable();
    a_take_over_without_memory_parks_the_holder_and_frees_its_copy_once();
    parked_records_are_bounded_and_a_fog_that_went_away_is_never_written();
    a_new_fog_at_a_parked_fogs_address_gives_back_that_record_and_takes_a_copy();
    a_field_changed_outside_a_reload_is_left_to_the_game_and_the_tick_stamps_it();
    a_field_changed_outside_a_reload_is_stamped_and_read_afresh_by_update_now();
    a_texture_that_does_not_fit_gets_no_copy();without_memory_for_it_there_is_no_copy();
    the_copy_times_and_the_fogs_update_times_are_reported();the_copys_time_counts_in_the_drawn_units_frame();
    the_summary_reads_the_record_not_the_fog();inactive_the_fog_copy_changes_nothing();
    printf("PASS two_way_los_fog_copy: from the first reload FOWSystem._rawTextureData points at a copy of the texture; "
           "the drawn units' stamps and a hidden enemy's cleared cell go to the copy, which the readers (FOWSystem."
           "IsVisible's cell) read, while the texture keeps the fog alone through every reload, and the copy is the texture "
           "plus the stamps; frames while the fog's jobs run keep the copy and its stamps; before the first reload the "
           "stamps go to the texture as before; in local tests only, the switch off gives the texture back (and its "
           "stamps) at the next reload, and on takes it again at the one after, its cost counted afresh; a rebuilt texture "
           "is copied and kept as the one to give back; FOWSystem.OnDisable gives the texture back before the original "
           "runs (another fog's OnDisable changes nothing); a fog no longer the instance that runs first gives its "
           "texture back, and an instance that reloads first takes a copy of its own and parks the holder's record, "
           "whose field is never written until its fog's LateUpdate or OnDisable gives it back, also when the "
           "instance's copy can't be allocated; %u records at most, logged once; a new fog at a parked fog's address frees that record's copy before its decision and "
           "takes a copy; no copy is freed while a fog's "
           "field points at it; a field changed outside a reload is left "
           "as the game set it, and the drawn units stamp it afresh (UpdateNow and the tick) and read the fog from it; "
           "a texture of the wrong length, or no memory for it, gets no copy and one line, a texture rebuilt at another "
           "size or a disposed fog releases it; the copy's time (zero on a clock that stepped back, counted in the "
           "drawn units' frame) and, in local tests only, the local times of the instance's reloads are reported; the "
           "summary's held is the record's, read between the fog's frames without its memory; inactive, nothing "
           "changes\n",WL3_FC_MAX_PARKED);
    benchmark_copy();
}

/* ---- hook windows against the image ------------------------------------------------------------------------- */
static int read_image(FILE *f,uint32_t rva,unsigned char *out,size_t n) {
    unsigned char header[4096];uint32_t pe,count,optional,i;
    if(_fseeki64(f,0,SEEK_SET) || fread(header,1,sizeof(header),f)!=sizeof(header))return 0;
    pe=*(uint32_t *)(header+0x3c);count=*(uint16_t *)(header+pe+6);optional=*(uint16_t *)(header+pe+20);
    for(i=0;i<count;i++) {
        unsigned char *s=header+pe+24+optional+40*i;uint32_t vsize=*(uint32_t *)(s+8),va=*(uint32_t *)(s+12),rawp=*(uint32_t *)(s+20);
        if(rva>=va && rva+n<=va+vsize)return !_fseeki64(f,(long long)rawp+(rva-va),SEEK_SET) && fread(out,1,n,f)==n;
    }
    return 0;
}
static void check_hook(FILE *f,const wl3_hook *h) {
    unsigned char bytes[64];const wl3_site *s=&h->site;
    CHECK(s->length<=sizeof(bytes) && h->stolen>=5 && h->stolen<=s->length && !s->mask && !s->fixup_count);
    CHECK(read_image(f,s->rva,bytes,s->length) && !memcmp(bytes,s->expected,s->length));
}
static void check_call_patch(FILE *f,const wl3_patch *p,uint32_t call_at,void *callee,uint32_t original) {
    unsigned char bytes[64];const wl3_site *s=&p->site;size_t i;int call_fixed=0;int32_t rel;
    CHECK(s->length<=sizeof(bytes) && !s->mask && p->kind==WL3_CALL && p->length==5 && p->offset+5<=s->length);
    CHECK(s->rva+p->offset==call_at && s->expected[p->offset]==0xe8 && p->callee==callee);
    for(i=0;i<s->fixup_count;++i)call_fixed|=s->fixups[i].offset==p->offset+1 && s->fixups[i].end==p->offset+5 &&
        s->fixups[i].kind==WL3_REL32;
    memcpy(&rel,s->expected+p->offset+1,sizeof(rel));
    CHECK(call_fixed && (uint32_t)(call_at+5)+(uint32_t)rel==original);
    CHECK(read_image(f,s->rva,bytes,s->length) && !memcmp(bytes,s->expected,s->length));
}
static void check_bytes_patch(FILE *f,const wl3_patch *p,const unsigned char *from,const unsigned char *to,size_t n) {
    unsigned char bytes[64];const wl3_site *s=&p->site;
    CHECK(s->length<=sizeof(bytes) && !s->mask && p->kind==WL3_BYTES && p->length==n && p->offset+n<=s->length);
    CHECK(!memcmp(s->expected+p->offset,from,n) && !memcmp(p->bytes,to,n));
    CHECK(read_image(f,s->rva,bytes,s->length) && !memcmp(bytes,s->expected,s->length));
}
static void test_sites(const char *path) {
    FILE *f=NULL;size_t i;
    if(!path){printf("SKIP two_way_los_units hook windows: no GameAssembly.dll given\n");return;}
    if(fopen_s(&f,path,"rb") || !f){printf("FAIL two_way_los_units: cannot open %s\n",path);++errors;return;}
    for(i=0;i<WL3_COUNT(units_hooks);++i)check_hook(f,&units_hooks[i]);
    check_hook(f,&door_hooks[0]);check_hook(f,&cover_hooks[0]);check_hook(f,&cursor_hooks[0]);
    check_hook(f,&pad_hooks[0]);check_hook(f,&fog_copy_hooks[0]);
    _Static_assert(WL3_COUNT(lines_patches)==2 && WL3_COUNT(cursor_patches)==1 && WL3_COUNT(panel_patches)==2,"every site checked");
    check_call_patch(f,&lines_patches[0],0x10423CD,(void *)can_attack_gate,CAN_ATTACK_RVA);
    check_call_patch(f,&lines_patches[1],0x104266D,(void *)can_attack_gate,CAN_ATTACK_RVA);
    check_call_patch(f,&cursor_patches[0],0x93159C,(void *)self_aim_highlight_gate,GET_HIGHLIGHT_RVA);
    check_call_patch(f,&panel_patches[1],0xCA0E41,(void *)panel_visible_gate,FOG_IS_VISIBLE_RVA);
    {
        static const unsigned char null_method[]={0x45,0x33,0xc0},mob_from_rbx[]={0x4c,0x8b,0xc3};
        check_bytes_patch(f,&panel_patches[0],null_method,mob_from_rbx,sizeof(null_method));
        CHECK(panel_patches[0].site.rva+panel_patches[0].site.length==panel_patches[1].site.rva);
    }
    fclose(f);
    printf("PASS two_way_los_units hook and patch windows: FOWSystem.LateUpdate, FOWRenderers.UpdateNow, "
           "InteractableDoor.OnClientSyncObstacleStates, DestructableCover.SwitchDamageState, "
           "CursorManager.SetCurrentTransform, GamePadInputController.SetCurrentNodeForCombat, FOWSystem.OnDisable (the "
           "fog copy), both Mob.CanAttack calls "
           "of MovementRangeFx.DrawTargetingLines, SelfAim's GetHighlight call and the inspection panel's IsVisible call "
           "and its xor r8d,r8d (made mov r8,rbx) match the image byte for byte, each call to the method its gate "
           "forwards to\n");
}

int main(int argc,char **argv) {
    CHECK(wl3_lu_slice_rule_in_use()==WL3_LU_SLICE_DEAREST);
    test_cells_and_stamps();test_keys();test_order_and_budget();test_decisions();test_drawn_state();test_backstop();
    test_readers();test_off_paths();test_cost_observer();test_fog_copy();
    test_sites(argc>1?argv[1]:NULL);
    if(errors){printf("two_way_los_units tests: %d failures of %d checks\n",errors,checks);return 1;}
    printf("PASS two_way_los_units: %d checks\n",checks);
    return 0;
}
