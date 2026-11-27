/* two_way_los_rooms: the game side of the rooms in two_way_los_rooms.h; the Kodiak is a Pc too (Car : Pc).
 * Pc.SetState_Unconscious and SetState_Incapacitated disable a downed character's fog revealer behaviour but leave its
 * isActive set, so its state, not the revealer, leaves it out (wl3_los_downed_party). Each square is tested both ways as
 * Mob.IsTargetVisible makes a leg for a mob target.
 *
 * FOWSystem.ProcessCompletedJobs (only LateUpdate calls it) completes the fog's jobs, calls Dispose at 0x1817D21EF,
 * which frees this update's line-of-sight masks, then copies the colour buffer into the texture. The call patch on that
 * Dispose call stamps first: in the lit cells and the blur's reach around them it rebuilds R (visibility) from the masks
 * as the fog's chain builds it, with the lit cells counted as in sight, and G (explored) as the chain's RevealMap leaves
 * it, into _channelR, _channelG, _channelGCopy and the colour buffer's R and G. The next update's ResetBuffersJob copies
 * R and G into _blendR and _blendG, the image the screen cross-fades from, so a square lit at both updates doesn't fade
 * in again. RevealMap writes GCopy only where R > G and a copy job then writes GCopy over G, so G and GCopy are stamped
 * alike and explored marks persist like the fog's own. Main thread only. */
#include "../core/framework.h"
#include "../core/il2cpp.h"
#include "../core/early.h"
#include "../game/players.h"
#include "ui_api.h"
#include "two_way_los_rooms.h"
#include <stdbool.h>
#include <stdlib.h>
#include <string.h>

#define F(t,p,o) (*(t *)((unsigned char *)(p)+(o)))
#define OBJECT_NATIVE 0x10u
#define TARGET_CENTER 0x40u
#define MOB_SQUARE_SHAPE 0x80u
#define MOB_IN_COMBAT 0x84u
#define MOB_ZONE 0x88u
#define MOB_STATE 0x10Cu
#define MOB_CURRENT_SQUARE 0x128u
#define MOB_MOVING 0x2BDu
#define PC_REVEALER 0x448u
#define REVEALER_ACTIVE 0x2Cu
#define NODE_Y_POS 0x18u
#define FOW_TEXTURE_SIZE 0x34u
#define FOW_SIZE_MINUS_ONE 0x68u
#define FOW_BUFFER_SIZE 0x6Cu
#define FOW_LAST_ROW 0x70u
#define FOW_FACTOR 0x80u
#define FOW_ORIGIN 0x90u
#define FOW_R 0xE0u
#define FOW_G 0x100u
#define FOW_G_COPY 0x110u
#define FOW_CACHED 0x150u
#define FOW_COLOR 0x170u
#define FOW_RED 0x210u
#define FOW_WHITE 0x220u
#define FOW_NEEDS_DISPOSE 0x279u
#define FOW_DISPOSED 0x27Au
#define DISPOSE_RVA 0x17D0BD0u
#define MAX_ZONES 16
#define MAX_MEMBERS 32
#define RECHECK_US ((uint64_t)WL3_LU_RECHECK_MS*1000u)
#define MAX_TEXTURE_SIZE 1024
#define MAX_LEFT_OUT_LINES 8

typedef void (*dispose_fn)(void *,const MethodInfo *);
static wl3_feature two_way_los_rooms;

typedef struct { void **items; int count; } zone_list;
static struct {
    void *(*fow)(void);
    int (*zones)(zone_list *out);
    void *(*astar)(void);
    int (*is_pc)(void *o);
    wl3_los_v3 (*position)(void *transform);
    float (*eye_height)(void *eye_transform);
    void *(*transform)(void *mob);
    void *(*node)(void *astar,wl3_los_v3 at);
    void *(*node_by_id)(void *astar,int x,int z);
    int (*square_visible)(void *viewer,void *mob,void *target_square,float sight_height,void *parent);
    int (*raycast)(wl3_los_v3 origin,wl3_los_v3 direction,float length);
    float (*hit_range)(void *mob);
    uint64_t (*clock_us)(void);
} game;

static wl3_rooms rooms;
static wl3_room_offset offsets[WL3_ROOM_MAX_OFFSETS];
static size_t offset_count;
static short offset_index[WL3_ROOM_SPAN*WL3_ROOM_SPAN];
static const void *scene_fow;
static struct { uint16_t *a,*b; uint8_t *mask; size_t cells; int failed_size; } scratch;
static uint64_t late_us_owed;
static struct { size_t stamps,skipped,lit_squares,grey_squares; uint64_t last_us; } totals;
static int skip_logged,stamp_switched_off;
static unsigned left_out_lines;

static int alive(const void *o) {return o && F(void *,o,OBJECT_NATIVE)!=NULL;}

/* ---- the party characters --------------------------------------------------------------------------------------- */
typedef struct {
    void *mob,*zone,*transform,*square,*node;
    wl3_los_v3 eye;
    float eye_height,trim;
    int moving,cx,cz;
    wl3_los_rule rule;
    uint32_t zone_id,counter;
} member;
static member members[MAX_MEMBERS];
static size_t member_count;

static int party_character(void *mob,void *zone) {
    void *revealer;
    if(!alive(mob) || !F(bool,mob,MOB_IN_COMBAT) || F(void *,mob,MOB_ZONE)!=zone)return 0;
    if(F(unsigned char,mob,MOB_STATE)==WL3_LOS_DEAD || wl3_los_downed_party(mob) || !game.is_pc(mob))return 0;
    revealer=F(void *,mob,PC_REVEALER);
    return alive(revealer) && F(bool,revealer,REVEALER_ACTIVE);
}
static int square_index(float v) {return wl3_lu_round_to_int(v/WL3_LU_SQUARE_M);}
static void add_member(void *mob,void *zone,const wl3_lu_zone *fight,void *astar,unsigned *left_out) {
    void *eye;member *m;wl3_los_rule rule;
    if(!party_character(mob,zone) || !alive(eye=F(void *,mob,TARGET_CENTER)) || (rule=wl3_los_sight_rule(mob))==WL3_LOS_OFF)return;
    if(member_count>=MAX_MEMBERS){++*left_out;return;}
    m=&members[member_count++];
    m->mob=mob;m->zone=zone;m->rule=rule;m->zone_id=fight?fight->id:0;m->counter=fight?fight->counter:0;
    m->eye=game.position(eye);m->eye_height=game.eye_height(eye);m->transform=game.transform(mob);
    m->square=F(void *,mob,MOB_CURRENT_SQUARE);m->moving=F(bool,mob,MOB_MOVING)!=0;
    m->trim=F(int,mob,MOB_SQUARE_SHAPE)?game.hit_range(mob):0.0f;
    m->cx=square_index(m->eye.x);m->cz=square_index(m->eye.z);
    m->node=astar?game.node(astar,m->eye):NULL;
}
static unsigned scan_members(void *const *zones,size_t n,void *astar) {
    wl3_lu_zone fights[WL3_LU_MAX_ZONES];size_t nf=wl3_lu_zones_read(fights,WL3_COUNT(fights)),z,k;unsigned left_out=0;
    member_count=0;
    for(z=0;z<n;++z) {
        wl3_lu_zone_mobs mobs=wl3_lu_zone_mobs_of(zones[z]);int i;const wl3_lu_zone *fight=NULL;
        for(k=0;k<nf && !fight;++k)if(fights[k].zone==zones[z])fight=&fights[k];
        for(i=0;i<mobs.count;++i)add_member(mobs.items[i],zones[z],fight,astar,&left_out);
        add_member(mobs.car,zones[z],fight,astar,&left_out);
    }
    return left_out;
}
static const member *member_of(const void *mob) {
    size_t i;
    for(i=0;i<member_count;++i)if(members[i].mob==mob)return &members[i];
    return NULL;
}

/* ---- the squares ------------------------------------------------------------------------------------------------ */
static wl3_los_v3 square_eye(void *node,int x,int z) {
    wl3_los_v3 e;e.x=(float)x*WL3_LU_SQUARE_M;e.y=F(float,node,NODE_Y_POS)+WL3_ROOM_EYE_HEIGHT_M;e.z=(float)z*WL3_LU_SQUARE_M;
    return e;
}
/* The peek has no unit on the square to leave out, so any hit blocks. */
static int sees_square(const member *m,void *square,wl3_los_v3 eye) {
    wl3_los_ray ray=wl3_los_sight_ray(m->eye,eye,0.0f);
    if(!ray.cast || !game.raycast(ray.origin,ray.direction,ray.length))return 1;
    return wl3_los_forward_corner(m->rule,1) && m->node && game.square_visible(m->node,m->mob,square,m->eye_height,NULL);
}
/* SquareVisible only checks its mob for null here, so the character stands in for the imagined viewer. */
static int seen_from_square(const member *m,void *square,wl3_los_v3 eye) {
    wl3_los_ray ray=wl3_los_sight_ray(eye,m->eye,m->trim);void *target;
    if(!ray.cast || !game.raycast(ray.origin,ray.direction,ray.length))return 1;
    if(!m->square)return 0;
    target=m->moving?m->node:m->square;
    return target && game.square_visible(square,m->mob,target,WL3_ROOM_EYE_HEIGHT_M,m->transform);
}
static void test_square(int i,const member *m,void *astar,uint64_t now_us) {
    wl3_room *room=&rooms.room[i];int x=room->work.cx+offsets[room->next].dx,z=room->work.cz+offsets[room->next].dz,lit=0;
    void *square=game.node_by_id(astar,x,z);
    if(square) {
        wl3_los_v3 eye=square_eye(square,x,z);int forward=sees_square(m,square,eye),reverse=-1;
        if(wl3_los_needs_reverse(m->rule,forward,1))reverse=seen_from_square(m,square,eye);
        lit=wl3_los_verdict(m->rule,forward,reverse);
    }
    wl3_room_advance(&rooms,i,square!=NULL,lit,now_us,offset_count);
}
static void run(void *astar,wl3_lu_slice *slice) {
    if(!astar)return;
    for(;;) {
        uint64_t t0=game.clock_us(),cost;int i;const member *m;
        if(!wl3_lu_slice_continue(slice,t0) || (i=wl3_room_next(&rooms))<0 || !(m=member_of(rooms.room[i].mob)))break;
        test_square(i,m,astar,t0);
        cost=game.clock_us()-t0;
        wl3_lu_slice_note(slice,cost);wl3_room_note_square(&rooms,i,cost);
    }
}

/* ---- the tick (two_way_los_units' follower) --------------------------------------------------------------------- */
static uint64_t mean_us(const wl3_room_stats *s,wl3_room_trigger t) {return s->finished[t]?s->sum_us[t]/s->finished[t]:0;}
static void log_zone(const wl3_room_zone *z,const char *why) {
    const wl3_room_stats *s=&z->stats;
#define U(x) ((unsigned long long)(x))
    wl3_log("two_way_los_rooms fight zone=%u %s: finished_start=%llu finished_move=%llu finished_blockers=%llu "
        "finished_recheck=%llu restarts=%llu max_start_ms=%llu max_move_ms=%llu max_blockers_ms=%llu party_ms=%llu "
        "mean_start_us=%llu mean_move_us=%llu mean_blockers_us=%llu mean_recheck_us=%llu max_square_us=%llu "
        "max_scan_us=%llu unscanned=%llu "
        "squares=%llu lit=%llu grey_max=%llu grey_last=%llu stamps=%llu stamp_mean_us=%llu stamp_max_us=%llu skipped=%llu "
        "slice=%s local=%d",z->id,why,U(s->finished[WL3_ROOM_START]),U(s->finished[WL3_ROOM_MOVE]),
        U(s->finished[WL3_ROOM_BLOCKERS]),U(s->finished[WL3_ROOM_RECHECK]),U(s->restarts),U(s->max_us[WL3_ROOM_START]/1000),
        U(s->max_us[WL3_ROOM_MOVE]/1000),U(s->max_us[WL3_ROOM_BLOCKERS]/1000),U(s->party_us/1000),U(mean_us(s,WL3_ROOM_START)),
        U(mean_us(s,WL3_ROOM_MOVE)),U(mean_us(s,WL3_ROOM_BLOCKERS)),U(mean_us(s,WL3_ROOM_RECHECK)),U(s->max_square_us),
        U(s->max_scan_us),U(s->unscanned),U(s->squares),U(s->lit),U(s->grey_max),U(s->grey_last),U(s->stamps),
        U(s->stamps?s->stamp_us_sum/s->stamps:0),U(s->stamp_us_max),U(s->skipped),
        wl3_lu_slice_label(s->slices),wl3_local_faction());
#undef U
}
static void drop_rooms(uint64_t now,const char *why) {
    wl3_room_zone ended[WL3_ROOM_ZONES];size_t n=0,i;
    (void)wl3_room_observe(&rooms,NULL,0,NULL,0,now,RECHECK_US,ended,WL3_COUNT(ended),&n);
    for(i=0;i<n;++i)log_zone(&ended[i],why);
}
/* A room whose character went down, died or left its fight goes even in a frame that scans no one, so a later stamp
 * doesn't light it. */
static void drop_gone_rooms(void) {
    int i;
    for(i=0;i<WL3_ROOM_SLOTS;++i) {
        void *mob=(void *)rooms.room[i].mob;
        if(mob && (!alive(mob) || !F(bool,mob,MOB_IN_COMBAT) || F(void *,mob,MOB_ZONE)!=rooms.room[i].zone ||
           F(unsigned char,mob,MOB_STATE)==WL3_LOS_DEAD || wl3_los_downed_party(mob)))wl3_room_drop(&rooms,i);
    }
}
static void ensure_scratch(void *fow) {
    int size=F(int,fow,FOW_TEXTURE_SIZE);size_t cells;
    if(size<=0 || F(int,fow,FOW_BUFFER_SIZE)!=size*size)return;
    cells=(size_t)size*(size_t)size;
    if(scratch.cells==cells || scratch.failed_size==size)return;
    free(scratch.a);free(scratch.b);free(scratch.mask);memset(&scratch,0,sizeof(scratch));
    if(size<=MAX_TEXTURE_SIZE) {
        scratch.a=(uint16_t *)malloc(cells*sizeof(uint16_t));scratch.b=(uint16_t *)malloc(cells*sizeof(uint16_t));
        scratch.mask=(uint8_t *)malloc(cells);
    }
    if(scratch.a && scratch.b && scratch.mask){scratch.cells=cells;return;}
    free(scratch.a);free(scratch.b);free(scratch.mask);memset(&scratch,0,sizeof(scratch));scratch.failed_size=size;
    wl3_log("two_way_los_rooms: no stamp buffers for a %d x %d fog (%llu KiB, at most %d x %d); this scene gets no rooms "
        "until a fog that fits",size,size,(unsigned long long)(cells*5/1024),MAX_TEXTURE_SIZE,MAX_TEXTURE_SIZE);
}
/* The rooms hold raw object pointers, so a new FOWSystem (a scene change or a load) starts them empty. */
static void scene_check(void *fow) {
    size_t i;
    if(fow==scene_fow)return;
    for(i=0;i<WL3_ROOM_ZONES;++i)if(rooms.zone[i].zone)log_zone(&rooms.zone[i],"ended at a scene change");
    wl3_room_reset(&rooms);scene_fow=fow;skip_logged=0;scratch.failed_size=0;memset(&totals,0,sizeof(totals));
}
static int live_zones(void **out,size_t capacity,size_t *n) {
    zone_list list;
    *n=0;
    if(!game.zones(&list))return 0;
    *n=wl3_lu_live_zones(list.items,list.count,out,capacity);
    return 1;
}
/* The rooms' times are on the slice's microsecond clock: the frame's millisecond time steps in timer ticks of about
 * 15.6 ms, about as long as a mover's whole room. */
static void tick(void *fow,uint64_t now_ms,uint64_t budget_us) {
    void *zones[MAX_ZONES],*astar;wl3_room_member pure[MAX_MEMBERS];wl3_room_zone ended[WL3_ROOM_ZONES];
    size_t nz,n_ended=0,i;unsigned left_out;uint64_t now,scan_start;wl3_lu_slice slice;wl3_lu_slice_rule rule;
    (void)now_ms;
    if(!wl3_feature_active(&two_way_los_rooms) || !fow)return;
    now=game.clock_us();rule=wl3_lu_slice_rule_in_use();slice=wl3_lu_slice_begin(rule,now+budget_us);
    scene_check(fow);ensure_scratch(fow);
    if(scratch.failed_size && scratch.failed_size==F(int,fow,FOW_TEXTURE_SIZE)){drop_rooms(now,"ended without stamp buffers");return;}
    scan_start=game.clock_us();
    if(!budget_us || !wl3_lu_slice_continue(&slice,scan_start)){drop_gone_rooms();wl3_room_note_unscanned(&rooms,now,rule);return;}
    if(!live_zones(zones,MAX_ZONES,&nz))return;
    astar=game.astar();
    left_out=scan_members(zones,nz,astar);
    for(i=0;i<member_count;++i) {
        pure[i].mob=members[i].mob;pure[i].zone=members[i].zone;pure[i].zone_id=members[i].zone_id;
        pure[i].counter=members[i].counter;pure[i].cx=members[i].cx;pure[i].cz=members[i].cz;pure[i].eye=members[i].eye;
    }
    left_out+=wl3_room_observe(&rooms,pure,member_count,(const void *const *)zones,nz,now,RECHECK_US,ended,
        WL3_COUNT(ended),&n_ended);
    wl3_room_note_scan(&rooms,game.clock_us()-scan_start,rule);
    for(i=0;i<n_ended;++i)log_zone(&ended[i],"ended");
    if(left_out && left_out_lines<MAX_LEFT_OUT_LINES) {
        ++left_out_lines;
        wl3_log("two_way_los_rooms: %u party characters over the rooms' capacity (%d characters, %d rooms, %d fights) get no "
            "room",left_out,MAX_MEMBERS,WL3_ROOM_SLOTS,WL3_ROOM_ZONES);
    }
    /* The scan's cost isn't noted in the slice: it runs once per tick, so it predicts no square. */
    run(astar,&slice);
}
static uint64_t take_late_us(void) {uint64_t t=late_us_owed;late_us_owed=0;return t;}
static const wl3_lu_follower follower={take_late_us,tick};

/* ---- the stamp -------------------------------------------------------------------------------------------------- */
typedef struct { void *buffer; int length; } native_array;
static native_array array_at(void *fow,unsigned offset) {
    native_array a;a.buffer=F(void *,fow,offset);a.length=F(int,fow,offset+8);
    return a;
}
static int shown_any(void) {
    size_t i;
    for(i=0;i<WL3_ROOM_SLOTS;++i)if(rooms.room[i].mob && rooms.room[i].shown.valid)return 1;
    return 0;
}
/* NULL when the fog's channels and this update's masks can be stamped, else why not. */
static const char *fog_of(void *fow,wl3_room_fog *f,wl3_lu_grid *g) {
    static const unsigned arrays[]={FOW_R,FOW_G,FOW_G_COPY,FOW_CACHED,FOW_COLOR,FOW_RED,FOW_WHITE};
    int size=F(int,fow,FOW_TEXTURE_SIZE),cells=F(int,fow,FOW_BUFFER_SIZE);size_t i;
    if(F(bool,fow,FOW_DISPOSED))return "the fog has disposed of its buffers";
    if(!F(bool,fow,FOW_NEEDS_DISPOSE))return "this update's masks are gone";
    if(size<=0 || size>MAX_TEXTURE_SIZE || cells!=size*size || F(int,fow,FOW_SIZE_MINUS_ONE)!=size-1 ||
       F(int,fow,FOW_LAST_ROW)!=cells-size-1)return "the fog's sizes disagree";
    for(i=0;i<WL3_COUNT(arrays);++i) {
        native_array a=array_at(fow,arrays[i]);
        if(!a.buffer || a.length!=cells)return "a fog buffer isn't the texture's size";
    }
    if(scratch.cells!=(size_t)cells)return "no stamp buffers for this fog";
    f->r=(int32_t *)array_at(fow,FOW_R).buffer;f->g=(int32_t *)array_at(fow,FOW_G).buffer;
    f->g_copy=(int32_t *)array_at(fow,FOW_G_COPY).buffer;f->color=(uint8_t *)array_at(fow,FOW_COLOR).buffer;
    f->cached=(const uint8_t *)array_at(fow,FOW_CACHED).buffer;f->red=(const uint8_t *)array_at(fow,FOW_RED).buffer;
    f->white=(const uint8_t *)array_at(fow,FOW_WHITE).buffer;f->size=size;f->last_row_start=F(int,fow,FOW_LAST_ROW);
    g->origin_x=F(float,fow,FOW_ORIGIN);g->origin_z=F(float,fow,FOW_ORIGIN+8);g->factor=F(float,fow,FOW_FACTOR);
    g->size=size;g->max=size-1;g->cells=(size_t)cells;
    return NULL;
}
static void skip(const char *why) {
    ++totals.skipped;wl3_room_note_skip(&rooms);
    if(skip_logged)return;
    skip_logged=1;
    wl3_log("two_way_los_rooms: a fog update's stamp skipped (%s); its lit squares wait for the next update, and further "
        "skips in this scene are counted in the fight lines",why);
}
static void stamp(void *fow) {
    uint64_t start=game.clock_us(),us;wl3_room_fog f;wl3_lu_grid g;wl3_room_marked m;wl3_room_scratch s;const char *why;
    if((why=fog_of(fow,&f,&g))!=NULL){skip(why);return;}
    m=wl3_room_mark(&rooms,offsets,offset_count,&g,f.r,scratch.mask);
    s.a=scratch.a;s.b=scratch.b;
    (void)wl3_room_stamp(&f,scratch.mask,m.box,s);
    us=game.clock_us()-start;
    if(wl3_lu_clock_stepped_back(us))us=0;
    late_us_owed+=us;
    ++totals.stamps;totals.last_us=us;totals.lit_squares=m.squares;totals.grey_squares=m.grey;
    wl3_room_note_stamp(&rooms,m,us);
}
static void dispose_gate(void *fow,const MethodInfo *method) {
    if(!stamp_switched_off && wl3_feature_active(&two_way_los_rooms) && fow && fow==scene_fow && fow==game.fow() &&
       shown_any())stamp(fow);
    ((dispose_fn)wl3_rva(DISPOSE_RVA))(fow,method);
}

/* ---- diagnostics API -------------------------------------------------------------------------------------------- */
int wl3_lr_active(void) {return wl3_feature_active(&two_way_los_rooms);}
int wl3_lr_square_lit(wl3_los_v3 at) {
    if(!wl3_lr_active())return -1;
    return wl3_room_square_lit(&rooms,offset_index,square_index(at.x),square_index(at.z));
}
int wl3_lr_test_stamp(int on) {
    if(!wl3_local_test() || !wl3_settings()->debug_hooks || !wl3_lr_active())return -1;
    if(on>=0 && (on==0)!=stamp_switched_off) {
        stamp_switched_off=on==0;
        wl3_log("two_way_los_rooms LOCAL TEST stamp %s from the next fog update",stamp_switched_off?"off":"on");
    }
    return !stamp_switched_off;
}
int wl3_lr_summary_read(wl3_lr_summary *out) {
    size_t i;
    memset(out,0,sizeof(*out));
    if(!wl3_lr_active())return 0;
    for(i=0;i<WL3_ROOM_SLOTS;++i)if(rooms.room[i].mob){++out->rooms;out->pending+=rooms.room[i].pending!=0;}
    out->lit_squares=totals.lit_squares;out->grey_squares=totals.grey_squares;out->stamps=totals.stamps;
    out->skipped=totals.skipped;out->last_stamp_us=totals.last_us;
    return 1;
}

/* FOWSystem$$ProcessCompletedJobs, 0x1817D21EA: xor edx,edx / mov rcx,rsi / call FOWSystem$$Dispose / mov rcx,[rsi+78h]
 * / test rcx,rcx / je. The texture's branch at 0x1817D212E lands on the window's first byte, which the patch keeps.
 * mod/tools/hookgen.py 0x17D21EA --min 5 --expect 23, exact. */
static const unsigned char dispose_call_bytes[]={0x33,0xd2,0x48,0x8b,0xce,0xe8,0xdc,0xe9,0xff,0xff,0x48,0x8b,0x4e,0x78,0x48,
    0x85,0xc9,0x0f,0x84,0x88,0x00,0x00,0x00};
static const wl3_fixup dispose_call_fixups[]={{6,10,WL3_REL32},{19,23,WL3_REL32}};
static const wl3_patch rooms_patches[]={
    {{"two_way_los_rooms.dispose_call",0x17D21EA,dispose_call_bytes,NULL,sizeof(dispose_call_bytes),dispose_call_fixups,
      WL3_COUNT(dispose_call_fixups)},5,5,WL3_CALL,NULL,0,(void *)dispose_gate},
};
#ifndef WL3_LR_TEST_STUBS
/* ---- game bindings ---------------------------------------------------------------------------------------------- */
static Il2CppClass *(*class_of)(Il2CppObject *);
static bool (*assignable)(Il2CppClass *,Il2CppClass *);
static void (*static_value)(FieldInfo *,void *);
static const MethodInfo *(*virtual_of)(void *,const MethodInfo *);
static FieldInfo *fow_instance,*astar_instance,*combat_zones;
static Il2CppClass *pc_class;
static const MethodInfo *hit_range_m;
static wl3_los_v3 (*position_code)(void *,const MethodInfo *),(*local_position_code)(void *,const MethodInfo *);
static void *(*transform_code)(void *,const MethodInfo *);
static void *(*node_code)(void *,wl3_los_v3,bool,const MethodInfo *);
static void *(*node_by_id_code)(void *,int,int,const MethodInfo *);
static bool (*square_code)(void *,void *,void *,float,void *,const MethodInfo *);
static bool (*raycast_code)(wl3_los_v3,wl3_los_v3,float,int,const MethodInfo *);

static void *real_fow(void) {void *p=NULL;static_value(fow_instance,&p);return p;}
static int real_zones(zone_list *out) {
    struct { void *array; int length; } list={NULL,0};
    static_value(combat_zones,&list);
    if(!list.array || list.length<0 || (size_t)list.length>F(size_t,list.array,0x18))return 0;
    out->items=(void **)((unsigned char *)list.array+0x20);out->count=list.length;
    return 1;
}
static void *real_astar(void) {void *p=NULL;static_value(astar_instance,&p);return p;}
static int real_is_pc(void *o) {return o && assignable(pc_class,class_of((Il2CppObject *)o));}
static wl3_los_v3 real_position(void *t) {return position_code(t,NULL);}
static float real_eye_height(void *t) {return local_position_code(t,NULL).y;}
static void *real_transform(void *mob) {return transform_code(mob,NULL);}
static void *real_node(void *astar,wl3_los_v3 at) {return node_code(astar,at,false,NULL);}
static void *real_node_by_id(void *astar,int x,int z) {return node_by_id_code(astar,x,z,NULL);}
static int real_square_visible(void *viewer,void *mob,void *square,float height,void *parent) {
    return square_code(viewer,mob,square,height,parent,NULL)!=0;
}
static int real_raycast(wl3_los_v3 o,wl3_los_v3 d,float length) {return raycast_code(o,d,length,WL3_LOS_RAY_MASK,NULL)!=0;}
static float real_hit_range(void *mob) {
    const MethodInfo *m=virtual_of(mob,hit_range_m);void *code=m?wl3_method_pointer(m):NULL;
    return code?((float (*)(void *,const MethodInfo *))code)(mob,m):0.0f;
}
static void *code_at(const char *ns,const char *cls,const char *name,DWORD rva) {
    const MethodInfo *m=wl3_ui_method_rva(wl3_class(ns,cls),name,rva);
    if(!m)wl3_log("two_way_los_rooms: %s.%s not at RVA 0x%X",cls,name,(unsigned)rva);
    return m?wl3_method_pointer(m):NULL;
}
static int post(void) {
    Il2CppClass *(*parent)(Il2CppClass *)=(Il2CppClass *(*)(Il2CppClass *))wl3_il2cpp_export("il2cpp_class_get_parent");
    FieldInfo *(*field)(Il2CppClass *,const char *)=(FieldInfo *(*)(Il2CppClass *,const char *))wl3_il2cpp_export("il2cpp_class_get_field_from_name");
    Il2CppClass *c,*fow_class=wl3_class("","FOWSystem");
    class_of=(Il2CppClass *(*)(Il2CppObject *))wl3_il2cpp_export("il2cpp_object_get_class");
    assignable=(bool (*)(Il2CppClass *,Il2CppClass *))wl3_il2cpp_export("il2cpp_class_is_assignable_from");
    static_value=(void (*)(FieldInfo *,void *))wl3_il2cpp_export("il2cpp_field_static_get_value");
    virtual_of=(const MethodInfo *(*)(void *,const MethodInfo *))wl3_il2cpp_export("il2cpp_object_get_virtual_method");
    pc_class=wl3_class("","Pc");
    if(!parent || !field || !class_of || !assignable || !static_value || !virtual_of || !pc_class || !fow_class) {
        wl3_log("two_way_los_rooms: IL2CPP exports or classes missing; rooms keep the fog's look");return 0;
    }
    fow_instance=field(fow_class,"instance");
    for(c=wl3_class("","CombatAStar");c && !astar_instance;c=parent(c))astar_instance=field(c,"instance");
    combat_zones=field(wl3_class("","CombatAStar"),"CombatZones");
    position_code=(wl3_los_v3 (*)(void *,const MethodInfo *))code_at("UnityEngine","Transform","get_position",0x299EEE0);
    local_position_code=(wl3_los_v3 (*)(void *,const MethodInfo *))code_at("UnityEngine","Transform","get_localPosition",0x299EB10);
    transform_code=(void *(*)(void *,const MethodInfo *))code_at("UnityEngine","Component","get_transform",0x23E83C0);
    node_code=(void *(*)(void *,wl3_los_v3,bool,const MethodInfo *))code_at("","CombatAStar","GetNodeByPosition",0x1033920);
    node_by_id_code=(void *(*)(void *,int,int,const MethodInfo *))code_at("","CombatAStar","GetNodeById",0x1033870);
    square_code=(bool (*)(void *,void *,void *,float,void *,const MethodInfo *))code_at("","CombatAStarNode","SquareVisible",0x1020A10);
    raycast_code=(bool (*)(wl3_los_v3,wl3_los_v3,float,int,const MethodInfo *))code_at("UnityEngine","Physics","Raycast",0x2B16770);
    hit_range_m=wl3_ui_method_rva(wl3_class("","Targetable"),"GetAdditionalHitRange",0x7EF520);
    offset_count=wl3_room_offsets(WL3_ROOM_RADIUS,offsets,WL3_COUNT(offsets));
    wl3_room_offset_index(offsets,offset_count,offset_index);
    if(!fow_instance || !astar_instance || !combat_zones || !position_code || !local_position_code || !transform_code ||
       !node_code || !node_by_id_code || !square_code || !raycast_code || !hit_range_m || !offset_count ||
       !wl3_ui_method_rva(fow_class,"Dispose",DISPOSE_RVA)) {
        wl3_log("two_way_los_rooms: game methods unresolved; rooms keep the fog's look");return 0;
    }
    game.fow=real_fow;game.zones=real_zones;game.astar=real_astar;game.is_pc=real_is_pc;game.position=real_position;
    game.eye_height=real_eye_height;game.transform=real_transform;game.node=real_node;game.node_by_id=real_node_by_id;
    game.square_visible=real_square_visible;game.raycast=real_raycast;game.hit_range=real_hit_range;game.clock_us=wl3_lu_real_clock_us;
    wl3_room_reset(&rooms);
    wl3_lu_set_follower(&follower);
    wl3_log("two_way_los_rooms ready: in a fight whose rule isn't off, each party character's %u squares within %d squares "
        "are tested both ways against a unit at %.2f m in the drawn units' slice and lit in the fog at each fog update "
        "(FOWSystem.ProcessCompletedJobs' Dispose call); a downed character has no room",(unsigned)offset_count,
        WL3_ROOM_RADIUS,(double)WL3_ROOM_EYE_HEIGHT_M);
    return 1;
}
static const wl3_offset_check offsets_checked[]={
    {"UnityEngine","Object","m_CachedPtr",OBJECT_NATIVE},{"","Targetable","targetCenter",TARGET_CENTER},
    {"","Mob","squareShape",MOB_SQUARE_SHAPE},{"","Mob","inCombat",MOB_IN_COMBAT},{"","Mob","combatZone",MOB_ZONE},
    {"","Mob","<mobState>k__BackingField",MOB_STATE},{"","Mob","currentSquare",MOB_CURRENT_SQUARE},{"","Mob","moving",MOB_MOVING},
    {"","Pc","fowRevealer",PC_REVEALER},{"","FOWRevealer","isActive",REVEALER_ACTIVE},{"","CombatZone","inCombat",WL3_LU_ZONE_IN_COMBAT},
    {"","CombatZone","<mobs>k__BackingField",WL3_LU_ZONE_MOBS},{"","CombatZone","<car>k__BackingField",WL3_LU_ZONE_CAR},
    {"","CombatAStarNode","yPos",NODE_Y_POS},{"","FOWSystem","textureSize",FOW_TEXTURE_SIZE},
    {"","FOWSystem","_textureSizeMinusOne",FOW_SIZE_MINUS_ONE},{"","FOWSystem","<BufferSize>k__BackingField",FOW_BUFFER_SIZE},
    {"","FOWSystem","<BufferSizeLastRowIndex>k__BackingField",FOW_LAST_ROW},
    {"","FOWSystem","<WorldToTextureFactor>k__BackingField",FOW_FACTOR},{"","FOWSystem","_origin",FOW_ORIGIN},
    {"","FOWSystem","_channelR",FOW_R},{"","FOWSystem","_channelG",FOW_G},{"","FOWSystem","_channelGCopy",FOW_G_COPY},
    {"","FOWSystem","_cachedWhitePixels",FOW_CACHED},{"","FOWSystem","_colorBuffer",FOW_COLOR},
    {"","FOWSystem","_tempNoneLineOfSightRedChannelToWhite",FOW_RED},
    {"","FOWSystem","_tempLineOfSightEveryUpdateChannelToWhite",FOW_WHITE},
    {"","FOWSystem","_needsToDispose",FOW_NEEDS_DISPOSE},{"","FOWSystem","_hasDisposedAll",FOW_DISPOSED}
};
/* two_way_los_units checks the layout of CombatZone's mob list, which wl3_lu_zone_mobs_of reads. */
static const char *const deps[]={"two_way_los","two_way_los_units","ui_api"};
static wl3_feature two_way_los_rooms={"two_way_los_rooms",0,rooms_patches,WL3_COUNT(rooms_patches),NULL,0,offsets_checked,
    WL3_COUNT(offsets_checked),post,deps,WL3_COUNT(deps),0,0};
WL3_REGISTER(two_way_los_rooms);
#endif
