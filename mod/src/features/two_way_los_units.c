/* two_way_los_units: in combat, each peer draws exactly the enemies that share sight with one of the party's units
 * (the player characters, the Kodiak and NPCs of a player faction) under the fight's rule. A downed party unit
 * (unconscious or incapacitated) has no sight, as in the base game, whose Pc.SetState_Unconscious and
 * SetState_Incapacitated disable its fog revealer: it leaves the cache while down, which moves its fight's counter.
 *
 * FOWSystem.LateUpdate (0x17D16C0) is the tick: after the original it reads the fights' units from
 * CombatAStar.CombatZones, computes the pairs the cache asks for through two_way_los's hooked Mob.IsTargetVisible
 * (wl3_los_shares_sight) and kicks the renderer of each enemy whose decision changed: FOWRenderers.mNextUpdate = 0
 * makes the game's renderer loop update it the next frame.
 *
 * FOWRenderers.UpdateNow (0x17CF500; LateUpdate's loop, SetHidden's tail jmp and SetHiddenGameObject reach it) is
 * where an enemy's drawn state is written. Its inlined FOWSystem.IsVisible reads byte 0 of the fog's raw texture at
 * the renderer's cell (re/out/s9i6_fow1.c:3041-3196), and its result sets hiddenFlags bit 0 and mIsVisible, which
 * every reader of the drawn state takes. For a drawn enemy the cell is stamped visible; that stamp, and the stamps the
 * tick keeps on every cell under a drawn enemy's footprint, are what position readers (InputManager.GetValidTargets
 * at the eye, and the rest) see. For a hidden enemy the cell reads not visible for the one call and gets the fog's
 * byte back after it, so a hidden enemy's cell keeps the fog's value. ProcessCompletedJobs reloads the whole texture
 * from the fog every update, which drops every stamp; the tick stamps again after the original LateUpdate, which is
 * the only caller of ProcessCompletedJobs.
 *
 * A landed NPC attack on a party unit that this peer's player owns reveals the attacker for WL3_LU_REVEAL_MS
 * (two_way_los's attack observer, from Mob.TakeDamage_Client on every peer).
 *
 * The pair cache's blocker counters also move on a door's obstacle sync (InteractableDoor.OnClientSyncObstacleStates,
 * 0xC5CD90, feature two_way_los_doors), on a cover's damage state change (DestructableCover.SwitchDamageState,
 * 0x10F5F30, feature two_way_los_cover), each its own feature so a failed site loses only that trigger, and on a
 * destructible obstacle's blocker refresh (TargetableDoor.RefreshBlockers, through door_vision's observer).
 *
 * The targeting readers follow the drawn state too, each its own feature so a failed site leaves that reader as in
 * the base game. two_way_los_cursor: CursorManager.SetCurrentTransform (0x931C30), which hover and aim in both modes
 * reach, gets no transform for an enemy the rule hides here, as DirectAim gives it for an enemy the fog hides, and
 * SelfAim's own GetHighlight call (0x93159C) gets no highlight for one. two_way_los_lines: the two Mob.CanAttack
 * calls of MovementRangeFx.DrawTargetingLines (0x10423CD for a ranged weapon, 0x104266D otherwise) answer false for
 * one, the game's own branch for an enemy out of reach: no targeting line, and its targeted mark cleared.
 * two_way_los_gamepad: GamePadInputController.SetCurrentNodeForCombat (0xA122B0) gets no occupant for one, the empty
 * node's path. two_way_los_panel: the FOWSystem.IsVisible call of MobInspectionElement.OnCurrentTargetChanged
 * (0xCA0E41) answers false for one, the inspection panel's not-visible branch. An enemy counts as hidden here while
 * its decision is hidden and UpdateNow last hid its renderer by the rule, so these readers follow what is drawn, and an
 * enemy the fog decides follows the base game.
 *
 * The Mod Options option "Two-way line of sight" is provided by this feature, so while it isn't active the option is
 * unavailable and the rule is off: the shooting test never follows a rule the drawing doesn't.
 *
 * With the fight's rule off (docs/COMBAT.md lists when) or outside fights, every enemy keeps the fog's result and
 * nothing is written. Main thread only. */
#include "../core/framework.h"
#include "../core/il2cpp.h"
#include "../core/early.h"
#include "../game/players.h"
#include "ui_api.h"
#include "mod_options_api.h"
#include "door_vision_api.h"
#include "two_way_los_units.h"
#include <stdbool.h>
#include <string.h>

#define F(t,p,o) (*(t *)((unsigned char *)(p)+(o)))
#define OBJECT_NATIVE 0x10u
#define TARGET_CENTER 0x40u
#define MOB_SQUARE_SHAPE 0x80u
#define MOB_IN_COMBAT 0x84u
#define MOB_ZONE 0x88u
#define MOB_STATE 0x10Cu
#define MOB_FACTION 0x164u
#define NPC_RENDERER 0x4F8u
#define RENDERER_TRANSFORM 0x20u
#define RENDERER_NEXT_UPDATE 0x38u
#define FOW_TEXTURE_SIZE 0x34u
#define FOW_SIZE_MINUS_ONE 0x68u
#define FOW_JOBS_RUNNING 0x74u
#define FOW_FACTOR 0x80u
#define FOW_ORIGIN 0x90u
#define FOW_RAW 0x240u
#define FOW_DISPOSED 0x27Au
#define HIGHLIGHT_TARGETABLE 0x30u
#define CAN_ATTACK_RVA 0x815FE0u
#define GET_HIGHLIGHT_RVA 0x92CA20u
#define FOG_IS_VISIBLE_RVA 0x17D1560u
#ifndef MAX_SEEN
#define MAX_SEEN (WL3_LU_MAX_PARTY+WL3_LU_MAX_ENEMIES+32)
#endif

typedef void (*late_fn)(void *,const MethodInfo *);
typedef void (*now_fn)(void *,float,const MethodInfo *);
typedef void (*door_fn)(void *,const MethodInfo *);
typedef bool (*cover_fn)(void *,int,void *,int,bool,bool,const MethodInfo *);
typedef void *(*cursor_fn)(void *,wl3_los_v3,void *,bool,bool,const MethodInfo *);
typedef bool (*can_attack_fn)(void *,void *,wl3_los_v3,bool,bool,bool,bool,bool,void *,const MethodInfo *);
typedef void *(*highlight_fn)(void *,void *,const MethodInfo *);
typedef void (*pad_node_fn)(void *,void *,bool,void *,void *,bool,const MethodInfo *);
typedef bool (*fog_is_visible_fn)(void *,wl3_los_v3,const MethodInfo *);
static wl3_feature two_way_los_units,two_way_los_doors,two_way_los_cover,two_way_los_cursor,two_way_los_lines,
    two_way_los_gamepad,two_way_los_panel;
static late_fn late_original;
static now_fn now_original;
static door_fn door_original;
static cover_fn cover_original;
static cursor_fn cursor_original;
static pad_node_fn pad_node_original;

typedef enum { KIND_OTHER, KIND_PC, KIND_NPC } kind;
typedef struct { void **items; int count; } zone_list;
static struct {
    void *(*fow)(void);
    int (*zones)(zone_list *out);
    wl3_los_v3 (*position)(void *transform);
    kind (*kind_of)(void *mob);
    int (*hates_party)(void *npc);
    uint32_t (*net_id)(void *zone);
    bool (*fog_visible)(void *fow,wl3_los_v3 at);
    void (*name)(void *mob,char *out,size_t size);
    uint64_t (*now)(void);
    uint64_t (*clock_us)(void);
} game;

static wl3_lu_cache cache;
static wl3_lu_stamps stamps;
static const void *stamped_fow,*stamped_buffer,*cache_fow;
static wl3_los_lines lines;
static unsigned capacity_lines,cell_lines;
static uint64_t hates_until,last_tick_ms;
static const wl3_lu_cost_observer *cost_observer;
static const wl3_lu_follower *follower;
static wl3_lu_late_fn late_observer;
static wl3_lu_slice_rule slice_rule;
static wl3_lu_cost_tick cost_share;
static uint64_t now_original_ticks;
static int in_late;

static int alive(void *o) {return o && F(void *,o,OBJECT_NATIVE)!=NULL;}

/* ---- the fog's raw texture ------------------------------------------------------------------------------------ */
typedef struct { int jobs; void *buffer; int length; } raw_state;
static raw_state raw_of(void *fow) {
    raw_state s;memset(&s,0,sizeof(s));
    if(!fow)return s;
    s.jobs=F(bool,fow,FOW_JOBS_RUNNING)!=0;s.buffer=F(void *,fow,FOW_RAW);s.length=F(int,fow,FOW_RAW+8);
    return s;
}
static int grid_of(void *fow,wl3_lu_grid *g,unsigned char **r) {
    raw_state s=raw_of(fow);
    if(!fow || F(bool,fow,FOW_DISPOSED) || !s.buffer || s.length<=0)return 0;
    g->origin_x=F(float,fow,FOW_ORIGIN);g->origin_z=F(float,fow,FOW_ORIGIN+8);g->factor=F(float,fow,FOW_FACTOR);
    g->size=F(int,fow,FOW_TEXTURE_SIZE);g->max=F(int,fow,FOW_SIZE_MINUS_ONE);
    if(g->size<=0 || g->max!=g->size-1 || (size_t)s.length<(size_t)g->size*(size_t)g->size)return 0;
    g->cells=(size_t)s.length;*r=(unsigned char *)s.buffer;
    return 1;
}
static int transform_position(void *transform,wl3_los_v3 *at) {
    if(!alive(transform))return 0;
    *at=game.position(transform);
    return 1;
}
static int eye_of(void *mob,wl3_los_v3 *eye) {return transform_position(F(void *,mob,TARGET_CENTER),eye);}
static int renderer_position(void *renderer,wl3_los_v3 *at) {return transform_position(F(void *,renderer,RENDERER_TRANSFORM),at);}

/* ---- observing the fights -------------------------------------------------------------------------------------- */
static struct { const void *npc; int hates; } hates_seen[WL3_LU_MAX_PARTY+WL3_LU_MAX_ENEMIES];
static size_t hates_count;
static int hates_party(void *npc,uint64_t now) {
    size_t i;int h;
    if(now>=hates_until){hates_count=0;hates_until=now+WL3_LOS_HOUSEKEEPING_MS;}
    for(i=0;i<hates_count;++i)if(hates_seen[i].npc==npc)return hates_seen[i].hates;
    h=game.hates_party(npc);
    if(hates_count<WL3_COUNT(hates_seen)){hates_seen[hates_count].npc=npc;hates_seen[hates_count++].hates=h;}
    return h;
}
static int fighting_in(void *mob,void *zone) {
    unsigned char state;
    if(!alive(mob) || !F(bool,mob,MOB_IN_COMBAT) || F(void *,mob,MOB_ZONE)!=zone)return 0;
    state=F(unsigned char,mob,MOB_STATE);
    return state!=WL3_LOS_DEAD;
}
typedef struct { wl3_lu_seen *out; size_t n; unsigned dropped; int party_dropped; } scan_state;
static void seen_unit(void *mob,void *zone,uint32_t zone_id,uint64_t now,scan_state *st) {
    wl3_lu_seen s;kind k;
    if(!fighting_in(mob,zone) || (k=game.kind_of(mob))==KIND_OTHER || wl3_los_downed_party(mob))return;
    memset(&s,0,sizeof(s));
    s.down=wl3_los_downed(F(unsigned char,mob,MOB_STATE));
    if(k==KIND_PC || wl3_is_player_faction(F(int,mob,MOB_FACTION)))s.side=WL3_LU_PARTY;
    else if(hates_party(mob,now)==1)s.side=WL3_LU_ENEMY;
    else return;
    if(st->n>=MAX_SEEN){++st->dropped;st->party_dropped|=s.side==WL3_LU_PARTY;return;}
    if(!eye_of(mob,&s.eye))return;
    s.mob=mob;s.zone=zone;s.zone_id=zone_id;
    if(s.side==WL3_LU_ENEMY) {
        s.renderer=alive(F(void *,mob,NPC_RENDERER))?F(void *,mob,NPC_RENDERER):NULL;
        s.rule_on=wl3_los_sight_rule(mob)!=WL3_LOS_OFF;
    }
    st->out[st->n++]=s;
}
/* 0: the fights couldn't be read this frame, so the cache is left as it is. */
static int scan(scan_state *st,uint64_t now) {
    zone_list zones;int z;
    if(!game.zones(&zones))return 0;
    for(z=0;z<zones.count;++z) {
        void *zone=zones.items[z],*mobs,*items;int count,i;uint32_t id;
        if(!alive(zone))continue;
        id=game.net_id(zone);
        mobs=F(void *,zone,WL3_LU_ZONE_MOBS);
        if(mobs && (items=F(void *,mobs,0x10))!=NULL && (count=F(int,mobs,0x18))>=0 && (size_t)count<=F(size_t,items,0x18))
            for(i=0;i<count;++i)seen_unit(F(void *,items,0x20+(size_t)i*8),zone,id,now,st);
        seen_unit(F(void *,zone,WL3_LU_ZONE_CAR),zone,id,now,st);
    }
    return 1;
}

/* ---- the tick ------------------------------------------------------------------------------------------------- */
static void log_zone(const wl3_lu_zone *z,const char *why) {
    const wl3_lu_stats *s=&z->stats;
    wl3_log("two_way_los_units fight zone=%u %s: enemies_drawn_by_rule=%llu enemies_hidden_by_rule=%llu recomputes=%llu "
        "frames=%llu frames_over_budget=%llu max_frame_us=%llu max_pair_us=%llu reveals=%llu slice=%s local=%d",z->id,why,
        (unsigned long long)s->enemies_drawn_by_rule,(unsigned long long)s->enemies_hidden_by_rule,
        (unsigned long long)s->recomputes,(unsigned long long)s->frames,(unsigned long long)s->frames_over_budget,
        (unsigned long long)s->max_frame_us,(unsigned long long)s->max_pair_us,(unsigned long long)s->reveals,
        wl3_lu_slice_label(s->slices),wl3_local_faction());
}
static void observe(uint64_t now) {
    static wl3_lu_seen seen[MAX_SEEN];
    wl3_lu_zone ended[WL3_LU_MAX_ZONES];size_t n_ended=0,i;wl3_lu_changes ch;scan_state st;
    memset(&st,0,sizeof(st));st.out=seen;
    if(!scan(&st,now))return;
    ch=wl3_lu_observe(&cache,seen,st.n,ended,WL3_COUNT(ended),&n_ended);
    ch.over_capacity+=st.dropped;
    if(st.party_dropped)cache.party_left_out=1;
    for(i=0;i<n_ended;++i)log_zone(&ended[i],"ended");
    if(ch.over_capacity && capacity_lines<8) {
        ++capacity_lines;
        wl3_log("two_way_los_units: %u in-combat units over the cache's capacity (%d party, %d enemies, %d fights); "
            "enemies left out keep the fog's result, and while a party unit is left out (%s) so does every enemy",
            ch.over_capacity,WL3_LU_MAX_PARTY,WL3_LU_MAX_ENEMIES,WL3_LU_MAX_ZONES,cache.party_left_out?"now":"not now");
    }
}
static void compute(uint64_t now,uint64_t deadline_us) {
    static wl3_lu_work work[WL3_LU_MAX_PARTY*WL3_LU_MAX_ENEMIES];
    size_t rows=0,n=wl3_lu_plan(&cache,now,work,WL3_COUNT(work),&rows),i,quota,rechecks=0;
    wl3_lu_slice slice=wl3_lu_slice_begin(slice_rule,deadline_us);
    quota=wl3_lu_recheck_quota(rows,last_tick_ms && now>last_tick_ms?now-last_tick_ms:0);
    for(i=0;i<n && wl3_lu_slice_continue(&slice,game.clock_us());++i) {
        const wl3_lu_unit *p=&cache.party[work[i].party],*e=&cache.enemy[work[i].enemy];
        wl3_los_rule rule;uint64_t t,cost;int shares;
        if(work[i].due && rechecks++>=quota)break;
        rule=wl3_los_sight_rule((void *)e->mob);t=game.clock_us();
        shares=wl3_los_shares_sight((void *)p->mob,(void *)e->mob,p->eye,e->eye,rule);
        cost=game.clock_us()-t;
        wl3_lu_slice_note(&slice,cost);
        if(rule!=WL3_LOS_OFF)wl3_lu_record(&cache,work[i],shares,now,cost);
    }
}
static void kick(size_t enemy) {
    void *renderer=(void *)cache.enemy[enemy].renderer;
    if(alive(renderer))F(float,renderer,RENDERER_NEXT_UPDATE)=0.0f;
}
static void refold(uint64_t now) {
    size_t changed[WL3_LU_MAX_ENEMIES],n=wl3_lu_refold(&cache,now,changed,WL3_COUNT(changed)),i;
    for(i=0;i<n;++i)kick(changed[i]);
}
static void restamp(void *fow,raw_state before) {
    static size_t want[WL3_LU_MAX_STAMPS];
    wl3_lu_grid g;unsigned char *r;raw_state after=raw_of(fow);size_t n=0,e;
    if(fow!=stamped_fow || (before.jobs && !after.jobs) || after.buffer!=stamped_buffer || before.length!=after.length) {
        wl3_lu_stamps_forget(&stamps);stamped_fow=fow;stamped_buffer=after.buffer;
    }
    if(!grid_of(fow,&g,&r)){wl3_lu_stamps_forget(&stamps);return;}
    for(e=0;e<WL3_LU_MAX_ENEMIES;++e) {
        void *mob=(void *)cache.enemy[e].mob,*renderer=(void *)cache.enemy[e].renderer;wl3_los_v3 at;
        if(!mob || cache.enemy[e].decision!=WL3_LU_DRAWN)continue;
        if(n<WL3_COUNT(want))want[n++]=wl3_lu_cell(&g,cache.enemy[e].eye.x,cache.enemy[e].eye.z);
        if(alive(renderer) && renderer_position(renderer,&at))
            n+=wl3_lu_footprint(&g,at,wl3_lu_half_extent(F(int,mob,MOB_SQUARE_SHAPE)),want+n,WL3_COUNT(want)-n);
    }
    n=wl3_lu_sort_cells(want,n);
    (void)wl3_lu_stamp_apply(&stamps,want,n,r,g.cells);
}
/* The cache holds raw object pointers, so a new FOWSystem (a scene change or a load) starts it empty, before its first
 * LateUpdate runs the renderer loop, and UpdateNow and the readers leave it alone while FOWSystem.instance is another. */
static void scene_check(void *fow) {
    size_t i;
    if(fow==cache_fow)return;
    for(i=0;i<WL3_LU_MAX_ZONES;++i)if(cache.zone[i].zone)log_zone(&cache.zone[i],"ended at a scene change");
    wl3_lu_reset(&cache);wl3_lu_stamps_forget(&stamps);stamped_fow=fow;stamped_buffer=NULL;
    hates_count=0;hates_until=0;last_tick_ms=0;
    cache_fow=fow;
}
static void late_detour(void *fow,const MethodInfo *method) {
    raw_state before=raw_of(fow);uint64_t now,start,inside_us,deadline,at;const wl3_lu_cost_observer *cost=cost_observer;
    const wl3_lu_follower *next=follower;const wl3_lu_late_fn observer=late_observer;int reloaded;
    int ticks_here=wl3_feature_active(&two_way_los_units) && fow && fow==game.fow();
    if(ticks_here)scene_check(fow);
    if(cost)cost_share.late_start=cost->clock();
    in_late=1;late_original(fow,method);in_late=0;
    inside_us=next?next->take_late_us():0;
    reloaded=before.jobs && !raw_of(fow).jobs;
    if(!ticks_here){if(observer)observer(fow,0,reloaded);return;}
    if(cost)cost_share.units_start=cost->clock();
    now=game.now();start=game.clock_us();
    if(observer)observer(fow,1,reloaded);
    deadline=start+(inside_us<WL3_LU_FRAME_BUDGET_US?WL3_LU_FRAME_BUDGET_US-inside_us:0);
    observe(now);
    compute(now,deadline);
    refold(now);
    restamp(fow,before);
    if(next){at=game.clock_us();next->tick(fow,now,deadline>at?deadline-at:0);}
    wl3_lu_note_frame(&cache,game.clock_us()-start+inside_us,WL3_LU_FRAME_BUDGET_US,slice_rule);
    last_tick_ms=now;
    if(cost){cost_share.units_end=cost->clock();cost->tick(fow,&cost_share);memset(&cost_share,0,sizeof(cost_share));}
}

/* ---- the drawn state ------------------------------------------------------------------------------------------- */
static void cell_disagrees(wl3_los_v3 at,const char *what) {
    if(cell_lines>=16 || !wl3_los_line_allowed(&lines,game.now()))return;
    ++cell_lines;
    wl3_log("two_way_los_units: FOWSystem.IsVisible disagrees with the fog cell computed for (%.2f,%.2f); the %s enemy "
        "there keeps the fog's result",(double)at.x,(double)at.z,what);
}
static void now_call(void *renderer,float time,const MethodInfo *method) {
    const wl3_lu_cost_observer *cost=cost_observer;uint64_t t;
    if(!cost){now_original(renderer,time,method);return;}
    t=cost->clock();now_original(renderer,time,method);now_original_ticks+=cost->clock()-t;
}
static void now_drawn(void *renderer,float time,const MethodInfo *method) {
    void *fow=wl3_feature_active(&two_way_los_units)?game.fow():NULL;
    int e=fow && fow==cache_fow?wl3_lu_find_renderer(&cache,renderer):-1;
    wl3_lu_decision d;wl3_lu_grid g;unsigned char *r,saved;wl3_los_v3 at;size_t cell;
    if(e>=0)wl3_lu_note_renderer(&cache,(size_t)e,0);
    if(e<0 || (d=cache.enemy[e].decision)==WL3_LU_FOG || !grid_of(fow,&g,&r) ||
       !renderer_position(renderer,&at) || (cell=wl3_lu_cell(&g,at.x,at.z))>=g.cells) {
        now_call(renderer,time,method);
        return;
    }
    if(stamped_fow!=fow || r!=stamped_buffer){wl3_lu_stamps_forget(&stamps);stamped_fow=fow;stamped_buffer=r;}
    wl3_lu_note_draw(&cache,(size_t)e,d,wl3_lu_fog_byte(&stamps,cell,r)!=0,game.now());
    if(d==WL3_LU_DRAWN) {
        (void)wl3_lu_stamp_one(&stamps,cell,r,g.cells);
        if(!game.fog_visible(fow,at))cell_disagrees(at,"drawn");
        now_call(renderer,time,method);
        return;
    }
    saved=r[cell*4];r[cell*4]=0;
    if(game.fog_visible(fow,at)) {
        r[cell*4]=saved;cell_disagrees(at,"hidden");
        now_call(renderer,time,method);
        return;
    }
    wl3_lu_note_renderer(&cache,(size_t)e,1);
    __try { now_call(renderer,time,method); } __finally { r[cell*4]=saved; }
}
static void now_detour(void *renderer,float time,const MethodInfo *method) {
    const wl3_lu_cost_observer *cost=cost_observer;uint64_t t,own;
    if(!cost){now_drawn(renderer,time,method);return;}
    now_original_ticks=0;t=cost->clock();
    now_drawn(renderer,time,method);
    own=cost->clock()-t-now_original_ticks;
    cost_share.renderers+=own;if(in_late)cost_share.renderers_in_late+=own;++cost_share.renderer_calls;
}

/* ---- the attacker backstop ------------------------------------------------------------------------------------- */
static int owned_here(void *party_unit) {return F(int,party_unit,MOB_FACTION)==wl3_local_faction();}
static void on_attack(void *attacker,void *target) {
    int e;wl3_lu_decision before;uint64_t now;
    if(!wl3_feature_active(&two_way_los_units) || wl3_lu_find(&cache,WL3_LU_PARTY,target)<0 || !owned_here(target) ||
       (e=wl3_lu_find(&cache,WL3_LU_ENEMY,attacker))<0)return;
    now=game.now();before=cache.enemy[e].decision;
    if(!wl3_lu_reveal(&cache,attacker,now))return;
    refold(now);
    if(before!=WL3_LU_DRAWN && wl3_los_line_allowed(&lines,now)) {
        char an[96],tn[96];const wl3_los_v3 *ae=&cache.enemy[e].eye;
        game.name(attacker,an,sizeof(an));game.name(target,tn,sizeof(tn));
        wl3_log("two_way_los_units attacker revealed for the attack: %s eye (%.2f,%.2f,%.2f) was %s -> local %s, for %u ms, "
            "zone=%u local=%d dropped=%u",an,(double)ae->x,(double)ae->y,(double)ae->z,before==WL3_LU_HIDDEN?"hidden":"fog's",
            tn,WL3_LU_REVEAL_MS,cache.zone[cache.enemy[e].zone].id,wl3_local_faction(),lines.dropped);
    }
}

/* ---- blocker triggers ------------------------------------------------------------------------------------------ */
static void door_detour(void *door,const MethodInfo *method) {
    door_original(door,method);
    if(wl3_feature_active(&two_way_los_doors) && wl3_feature_active(&two_way_los_units))
        wl3_lu_blockers_changed(&cache,WL3_LU_BY_DOOR);
}
static bool cover_detour(void *cover,int state,void *attacker,int direction,bool silent,bool on_start,const MethodInfo *method) {
    bool changed=cover_original(cover,state,attacker,direction,silent,on_start,method);
    if(changed && wl3_feature_active(&two_way_los_cover) && wl3_feature_active(&two_way_los_units))
        wl3_lu_blockers_changed(&cache,WL3_LU_BY_COVER);
    return changed;
}
static void on_obstacle_blockers(void *obstacle) {
    (void)obstacle;
    if(wl3_feature_active(&two_way_los_units))wl3_lu_blockers_changed(&cache,WL3_LU_BY_OBSTACLE);
}

/* ---- the targeting readers ---------------------------------------------------------------------------------- */
static int hidden_here(const void *mob) {
    void *fow;int e;
    if(!mob || !wl3_feature_active(&two_way_los_units) || !(fow=game.fow()) || fow!=cache_fow)return 0;
    e=wl3_lu_find(&cache,WL3_LU_ENEMY,mob);
    return e>=0 && wl3_lu_reader_hidden(&cache,(size_t)e);
}
static int hides_any(void) {size_t e;for(e=0;e<WL3_LU_MAX_ENEMIES;++e)if(wl3_lu_reader_hidden(&cache,e))return 1;return 0;}
static void *highlight_of(void *cursor,void *transform,const MethodInfo *method) {
    return ((highlight_fn)wl3_rva(GET_HIGHLIGHT_RVA))(cursor,transform,method);
}
static int highlights_hidden(void *highlight) {return highlight && hidden_here(F(void *,highlight,HIGHLIGHT_TARGETABLE));}
static void *cursor_detour(void *cursor,wl3_los_v3 hit_point,void *hit_transform,bool set_target,bool set_mouse_over,
                           const MethodInfo *method) {
    if(hit_transform && wl3_feature_active(&two_way_los_cursor) && wl3_feature_active(&two_way_los_units) && hides_any() &&
       highlights_hidden(highlight_of(cursor,hit_transform,NULL)))hit_transform=NULL;
    return cursor_original(cursor,hit_point,hit_transform,set_target,set_mouse_over,method);
}
static void *self_aim_highlight_gate(void *cursor,void *transform,const MethodInfo *method) {
    void *highlight=highlight_of(cursor,transform,method);
    return wl3_feature_active(&two_way_los_cursor) && highlights_hidden(highlight)?NULL:highlight;
}
static void pad_node_detour(void *pad,void *node,bool interactable_only,void *interactable,void *occupant,bool force,
                            const MethodInfo *method) {
    if(wl3_feature_active(&two_way_los_gamepad) && hidden_here(occupant))occupant=NULL;
    pad_node_original(pad,node,interactable_only,interactable,occupant,force,method);
}
/* `mob` arrives in r8, where the panel's first patch turns the call's null MethodInfo into the mob (rbx). */
static bool panel_visible_gate(void *fow,wl3_los_v3 at,void *mob) {
    if(wl3_feature_active(&two_way_los_panel) && hidden_here(mob))return false;
    return ((fog_is_visible_fn)wl3_rva(FOG_IS_VISIBLE_RVA))(fow,at,NULL);
}
static bool can_attack_gate(void *mob,void *target,wl3_los_v3 at,bool check_ap,bool check_faction,bool allow_aoe,
                            bool check_melee_move,bool include_active,void *ability,const MethodInfo *method) {
    if(wl3_feature_active(&two_way_los_lines) && hidden_here(target))return false;
    return ((can_attack_fn)wl3_rva(CAN_ATTACK_RVA))(mob,target,at,check_ap,check_faction,allow_aoe,check_melee_move,
                                                  include_active,ability,method);
}

/* ---- diagnostics API ------------------------------------------------------------------------------------------- */
int wl3_lu_active(void) {return wl3_feature_active(&two_way_los_units);}
int wl3_lu_pair_state(const void *party_unit,const void *enemy,int *current) {
    int p=wl3_lu_find(&cache,WL3_LU_PARTY,party_unit),e=wl3_lu_find(&cache,WL3_LU_ENEMY,enemy);
    if(current)*current=0;
    if(!wl3_lu_active() || p<0 || e<0)return -2;
    if(current)*current=wl3_lu_pair_current(&cache,(size_t)p,(size_t)e);
    return cache.pair[p][e].result;
}
int wl3_lu_hidden_here(const void *mob) {return wl3_lu_active()?hidden_here(mob):-1;}
int wl3_lu_enemy_state(const void *enemy,int *revealed) {
    int e=wl3_lu_find(&cache,WL3_LU_ENEMY,enemy);
    if(revealed)*revealed=0;
    if(!wl3_lu_active() || e<0)return -1;
    if(revealed)*revealed=cache.enemy[e].reveal_until>game.now();
    return (int)cache.enemy[e].decision;
}
size_t wl3_lu_zones_read(wl3_lu_zone *out,size_t capacity) {
    size_t i,n=0;
    for(i=0;i<WL3_LU_MAX_ZONES && n<capacity;++i)if(cache.zone[i].zone)out[n++]=cache.zone[i];
    return n;
}
int wl3_lu_fog_visible_at(wl3_los_v3 at,int *stamped) {
    void *fow;wl3_lu_grid g;unsigned char *r;size_t cell;int ours;
    if(stamped)*stamped=0;
    if(!wl3_lu_active() || !(fow=game.fow()) || !grid_of(fow,&g,&r) || (cell=wl3_lu_cell(&g,at.x,at.z))>=g.cells)return -1;
    ours=stamped_fow==fow && r==stamped_buffer;
    if(stamped)*stamped=ours && wl3_lu_stamped(&stamps,cell);
    return (ours?wl3_lu_fog_byte(&stamps,cell,r):r[cell*4])!=0;
}
void wl3_lu_set_cost_observer(const wl3_lu_cost_observer *observer) {cost_observer=observer;memset(&cost_share,0,sizeof(cost_share));}
void wl3_lu_set_follower(const wl3_lu_follower *f) {follower=f;}
void wl3_lu_set_late_observer(wl3_lu_late_fn observer) {late_observer=observer;}
wl3_lu_slice_rule wl3_lu_slice_rule_in_use(void) {return slice_rule;}
int wl3_lu_test_slice(int rule) {
    if(!wl3_local_test() || !wl3_settings()->debug_hooks)return -1;
    if(rule>=(int)WL3_LU_SLICE_DEAREST && rule<=(int)WL3_LU_SLICE_LAST && (wl3_lu_slice_rule)rule!=slice_rule) {
        slice_rule=(wl3_lu_slice_rule)rule;
        wl3_log("two_way_los_units LOCAL TEST slice rule for the next frames=%s",wl3_lu_slice_rule_name(slice_rule));
    }
    return (int)slice_rule;
}

/* Hook windows: mod/tools/hookgen.py <site> --min 5 --expect N, all exact, one alias each; N is 24, 32 for the cover
 * site and 42 for the cursor site. Patch windows are whole instructions with their call and branch fixups declared. */
/* FOWSystem$$LateUpdate(): push rsi / sub rsp,30h (6 stolen) / cmp byte [rip+2419BA3h],0 / mov rsi,rcx. */
static const unsigned char late_bytes[]={0x40,0x56,0x48,0x83,0xec,0x30,0x80,0x3d,0xa3,0x9b,0x41,0x02,0x00,0x48,0x8b,0xf1,
    0x75,0x12,0x8b,0x0d,0x0c,0x57,0xd0,0x01};
/* FOWRenderers$$UpdateNow(float): push rdi / sub rsp,80h (9 stolen) / cmp byte [rip+241BD55h],0 / mov rdi,rcx. */
static const unsigned char now_bytes[]={0x40,0x57,0x48,0x81,0xec,0x80,0x00,0x00,0x00,0x80,0x3d,0x55,0xbd,0x41,0x02,0x00,
    0x48,0x8b,0xf9,0x0f,0x29,0x74,0x24,0x70};
/* InteractableDoor$$OnClientSyncObstacleStates(): push rdi / push r12 / push r15 (6 stolen) / sub rsp,40h. */
static const unsigned char door_bytes[]={0x40,0x57,0x41,0x54,0x41,0x57,0x48,0x83,0xec,0x40,0x80,0x3d,0x74,0x51,0xf8,0x02,
    0x00,0x48,0x8b,0xf9,0x75,0x12,0x8b,0x0d};
/* DestructableCover$$SwitchDamageState(...): mov [rsp+8],rbx (5 stolen) / mov [rsp+10h],rbp / mov [rsp+18h],rsi /
 * mov [rsp+20h],rdi / push r14 / sub rsp,40h / cmp byte [rip+2AEEAA1h],0. 32 bytes: the 24-byte prologue matches
 * another function too, the guard byte's displacement makes it unique. */
static const unsigned char cover_bytes[]={0x48,0x89,0x5c,0x24,0x08,0x48,0x89,0x6c,0x24,0x10,0x48,0x89,0x74,0x24,0x18,0x48,
    0x89,0x7c,0x24,0x20,0x41,0x56,0x48,0x83,0xec,0x40,0x80,0x3d,0xa1,0xea,0xae,0x02};
/* CursorManager$$SetCurrentTransform(...): mov [rsp+20h],r9b (5 stolen) / mov [rsp+18h],r8 / mov [rsp+10h],rdx /
 * mov [rsp+8],rcx / push rbp, rbx, rsi, rdi, r13, r14, r15 / lea rbp,[rsp-17h] / sub rsp,0C0h. 42 bytes: the first 24
 * match 12 functions, the frame setup makes it unique. */
static const unsigned char cursor_bytes[]={0x44,0x88,0x4c,0x24,0x20,0x4c,0x89,0x44,0x24,0x18,0x48,0x89,0x54,0x24,0x10,0x48,
    0x89,0x4c,0x24,0x08,0x55,0x53,0x56,0x57,0x41,0x55,0x41,0x56,0x41,0x57,0x48,0x8d,0x6c,0x24,0xe9,0x48,0x81,0xec,0xc0,0x00,
    0x00,0x00};
/* MovementRangeFx$$DrawTargetingLines, ranged loop, 0x1810423BE: movsd [rsp+50h],xmm0 / mov [rsp+58h],eax /
 * mov byte [rsp+20h],0 / call Mob$$CanAttack / test al,al / je (no line). */
static const unsigned char ranged_bytes[]={0xf2,0x0f,0x11,0x44,0x24,0x50,0x89,0x44,0x24,0x58,0xc6,0x44,0x24,0x20,0x00,0xe8,
    0x0e,0x3c,0x7d,0xff,0x84,0xc0,0x0f,0x84,0xdd,0x00,0x00,0x00};
static const wl3_fixup ranged_fixups[]={{16,20,WL3_REL32},{24,28,WL3_REL32}};
/* The other loop, 0x18104265E: movsd [rsp+70h],xmm0 / mov [rsp+78h],eax / mov byte [rsp+20h],1 / call Mob$$CanAttack /
 * mov rdx,[r13+0B0h] / xor r8d,r8d / mov rcx,rbx / test al,al / jne (the targeted mark's argument). */
static const unsigned char melee_bytes[]={0xf2,0x0f,0x11,0x44,0x24,0x70,0x89,0x44,0x24,0x78,0xc6,0x44,0x24,0x20,0x01,0xe8,
    0x6e,0x39,0x7d,0xff,0x49,0x8b,0x95,0xb0,0x00,0x00,0x00,0x45,0x33,0xc0,0x48,0x8b,0xcb,0x84,0xc0,0x75,0x0d};
static const wl3_fixup melee_fixups[]={{16,20,WL3_REL32},{36,37,WL3_REL8}};
/* CursorManager$$SelfAim, 0x180931593: xor r8d,r8d / mov rdx,rax / mov rcx,rdi / call CursorManager$$GetHighlight /
 * xor r8d,r8d / mov rdx,rax / mov rcx,rdi / mov r15,rax / call CursorManager$$GetTargetable. */
static const unsigned char self_aim_bytes[]={0x45,0x33,0xc0,0x48,0x8b,0xd0,0x48,0x8b,0xcf,0xe8,0x7f,0xb4,0xff,0xff,0x45,0x33,
    0xc0,0x48,0x8b,0xd0,0x48,0x8b,0xcf,0x4c,0x8b,0xf8,0xe8,0x3e,0xbc,0xff,0xff};
static const wl3_fixup self_aim_fixups[]={{10,14,WL3_REL32},{27,31,WL3_REL32}};
/* InXile.UI.WL3.GamePadInputController$$SetCurrentNodeForCombat(...): mov [rsp+18h],r8b (5 stolen) / mov [rsp+8],rcx /
 * push rbp, rbx, rdi, r12, r13, r14, r15 / mov rbp,rsp. */
static const unsigned char pad_bytes[]={0x44,0x88,0x44,0x24,0x18,0x48,0x89,0x4c,0x24,0x08,0x55,0x53,0x57,0x41,0x54,0x41,
    0x55,0x41,0x56,0x41,0x57,0x48,0x8b,0xec};
/* InXile.UI.WL3.MobInspectionElement$$OnCurrentTargetChanged, 0x180CA0E1C: test rsi,rsi / je / movsd xmm0,[rax] /
 * lea rdx,[rsp+20h] / mov eax,[rax+8] / xor r8d,r8d (at 21; rbx holds the mob here) / mov rcx,rsi /
 * movsd [rsp+20h],xmm0 / mov [rsp+28h],eax; then, 0x180CA0E41: call FOWSystem$$IsVisible / test al,al / je (the
 * panel's not-visible branch). */
static const unsigned char panel_arg_bytes[]={0x48,0x85,0xf6,0x0f,0x84,0xd9,0x01,0x00,0x00,0xf2,0x0f,0x10,0x00,0x48,0x8d,0x54,
    0x24,0x20,0x8b,0x40,0x08,0x45,0x33,0xc0,0x48,0x8b,0xce,0xf2,0x0f,0x11,0x44,0x24,0x20,0x89,0x44,0x24,0x28};
static const wl3_fixup panel_arg_fixups[]={{5,9,WL3_REL32}};
static const unsigned char panel_mob_in_r8[]={0x4c,0x8b,0xc3};
static const unsigned char panel_call_bytes[]={0xe8,0x1a,0x07,0xb3,0x00,0x84,0xc0,0x0f,0x84,0xa9,0x00,0x00,0x00};
static const wl3_fixup panel_call_fixups[]={{1,5,WL3_REL32},{9,13,WL3_REL32}};
static const wl3_hook units_hooks[]={
    {{"FOWSystem$$LateUpdate (two_way_los_units)",0x17D16C0,late_bytes,NULL,sizeof(late_bytes),NULL,0},6,(void *)late_detour,&late_original},
    {{"FOWRenderers$$UpdateNow (two_way_los_units)",0x17CF500,now_bytes,NULL,sizeof(now_bytes),NULL,0},9,(void *)now_detour,&now_original},
};
static const wl3_hook door_hooks[]={
    {{"InteractableDoor$$OnClientSyncObstacleStates (two_way_los_doors)",0xC5CD90,door_bytes,NULL,sizeof(door_bytes),NULL,0},6,(void *)door_detour,&door_original},
};
static const wl3_hook cover_hooks[]={
    {{"DestructableCover$$SwitchDamageState (two_way_los_cover)",0x10F5F30,cover_bytes,NULL,sizeof(cover_bytes),NULL,0},5,(void *)cover_detour,&cover_original},
};
static const wl3_hook cursor_hooks[]={
    {{"CursorManager$$SetCurrentTransform (two_way_los_cursor)",0x931C30,cursor_bytes,NULL,sizeof(cursor_bytes),NULL,0},5,(void *)cursor_detour,&cursor_original},
};
static const wl3_patch cursor_patches[]={
    {{"two_way_los_cursor.self_aim_highlight_call",0x931593,self_aim_bytes,NULL,sizeof(self_aim_bytes),self_aim_fixups,WL3_COUNT(self_aim_fixups)},9,5,WL3_CALL,NULL,0,(void *)self_aim_highlight_gate},
};
static const wl3_hook pad_hooks[]={
    {{"InXile.UI.WL3.GamePadInputController$$SetCurrentNodeForCombat (two_way_los_gamepad)",0xA122B0,pad_bytes,NULL,sizeof(pad_bytes),NULL,0},5,(void *)pad_node_detour,&pad_node_original},
};
static const wl3_patch panel_patches[]={
    {{"two_way_los_panel.mob_argument",0xCA0E1C,panel_arg_bytes,NULL,sizeof(panel_arg_bytes),panel_arg_fixups,WL3_COUNT(panel_arg_fixups)},21,3,WL3_BYTES,panel_mob_in_r8,0,NULL},
    {{"two_way_los_panel.visible_call",0xCA0E41,panel_call_bytes,NULL,sizeof(panel_call_bytes),panel_call_fixups,WL3_COUNT(panel_call_fixups)},0,5,WL3_CALL,NULL,0,(void *)panel_visible_gate},
};
static const wl3_patch lines_patches[]={
    {{"two_way_los_lines.ranged_call",0x10423BE,ranged_bytes,NULL,sizeof(ranged_bytes),ranged_fixups,WL3_COUNT(ranged_fixups)},15,5,WL3_CALL,NULL,0,(void *)can_attack_gate},
    {{"two_way_los_lines.melee_call",0x104265E,melee_bytes,NULL,sizeof(melee_bytes),melee_fixups,WL3_COUNT(melee_fixups)},15,5,WL3_CALL,NULL,0,(void *)can_attack_gate},
};
#ifndef WL3_LU_TEST_STUBS
/* ---- game bindings ---------------------------------------------------------------------------------------------- */
static Il2CppClass *(*class_of)(Il2CppObject *);
static bool (*assignable)(Il2CppClass *,Il2CppClass *);
static void (*static_value)(FieldInfo *,void *);
static FieldInfo *fow_instance,*combat_zones;
static Il2CppClass *pc_class,*npc_class;
static const MethodInfo *hates_m,*net_identity_m,*fog_visible_m;
static wl3_los_v3 (*transform_position_m)(void *,const MethodInfo *);
static bool (*fog_visible_code)(void *,wl3_los_v3,const MethodInfo *);

static void *real_fow(void) {void *p=NULL;static_value(fow_instance,&p);return p;}
static int real_zones(zone_list *out) {
    struct { void *array; int length; } list={NULL,0};
    static_value(combat_zones,&list);
    if(!list.array || list.length<0 || (size_t)list.length>F(size_t,list.array,0x18))return 0;
    out->items=(void **)((unsigned char *)list.array+0x20);out->count=list.length;
    return 1;
}
static wl3_los_v3 real_position(void *transform) {return transform_position_m(transform,NULL);}
static kind real_kind(void *mob) {
    Il2CppClass *c=class_of((Il2CppObject *)mob);
    return assignable(pc_class,c)?KIND_PC:assignable(npc_class,c)?KIND_NPC:KIND_OTHER;
}
static int real_hates(void *npc) {
    void *boxed=NULL,*v;
    if(!wl3_ui_invoke_checked(hates_m,npc,NULL,&boxed))return -1;
    v=wl3_ui_unbox(boxed);return v?*(unsigned char *)v!=0:-1;
}
static uint32_t real_net_id(void *zone) {
    void *identity=((void *(*)(void *,const MethodInfo *))wl3_method_pointer(net_identity_m))(zone,net_identity_m);
    return identity?F(uint32_t,identity,0x34):0;
}
static bool real_fog_visible(void *fow,wl3_los_v3 at) {return fog_visible_code(fow,at,fog_visible_m);}
static void real_name(void *mob,char *out,size_t size) {out[0]=0;wl3_ui_utf8(wl3_ui_call(mob,"get_name",0,NULL),out,size);}
static uint64_t real_now(void) {return GetTickCount64();}
uint64_t wl3_lu_real_clock_us(void) {
    static LARGE_INTEGER frequency;LARGE_INTEGER t;
    if(!frequency.QuadPart)QueryPerformanceFrequency(&frequency);
    QueryPerformanceCounter(&t);
    return (uint64_t)(t.QuadPart/frequency.QuadPart*1000000+t.QuadPart%frequency.QuadPart*1000000/frequency.QuadPart);
}
static int list_layout_ok(Il2CppClass *klass,const char *name) {
    const void *(*type)(FieldInfo *)=(const void *(*)(FieldInfo *))wl3_il2cpp_export("il2cpp_field_get_type");
    FieldInfo *(*field)(Il2CppClass *,const char *)=(FieldInfo *(*)(Il2CppClass *,const char *))wl3_il2cpp_export("il2cpp_class_get_field_from_name");
    Il2CppClass *(*from)(const void *)=(Il2CppClass *(*)(const void *))wl3_il2cpp_export("il2cpp_class_from_type");
    FieldInfo *f=type && field && from && klass?field(klass,name):NULL;Il2CppClass *list=f?from(type(f)):NULL;
    return list && wl3_field_offset(list,"_items")==0x10 && wl3_field_offset(list,"_size")==0x18;
}
static int post(void) {
    FieldInfo *(*field)(Il2CppClass *,const char *)=(FieldInfo *(*)(Il2CppClass *,const char *))wl3_il2cpp_export("il2cpp_class_get_field_from_name");
    Il2CppClass *fow_class=wl3_class("","FOWSystem"),*astar_class=wl3_class("","CombatAStar"),*zone_class=wl3_class("","CombatZone");
    const MethodInfo *position_m;
    class_of=(Il2CppClass *(*)(Il2CppObject *))wl3_il2cpp_export("il2cpp_object_get_class");
    assignable=(bool (*)(Il2CppClass *,Il2CppClass *))wl3_il2cpp_export("il2cpp_class_is_assignable_from");
    static_value=(void (*)(FieldInfo *,void *))wl3_il2cpp_export("il2cpp_field_static_get_value");
    pc_class=wl3_class("","Pc");npc_class=wl3_class("","Npc");
    if(!field || !class_of || !assignable || !static_value || !fow_class || !astar_class || !zone_class || !pc_class || !npc_class) {
        wl3_log("two_way_los_units: IL2CPP exports or classes missing; the fog draws units as before and the two-way "
            "line of sight option is unavailable");return 0;
    }
    fow_instance=field(fow_class,"instance");combat_zones=field(astar_class,"CombatZones");
    hates_m=wl3_ui_method_rva(npc_class,"HatesParty",0x94C280);
    net_identity_m=wl3_method(wl3_class("UnityEngine.Networking","NetworkBehaviour"),"get_netIdentity",0);
    fog_visible_m=wl3_ui_method_rva(fow_class,"IsVisible",0x17D1560);
    position_m=wl3_ui_method_rva(wl3_class("UnityEngine","Transform"),"get_position",0x299EEE0);
    if(!fow_instance || !combat_zones || !hates_m || !net_identity_m || !fog_visible_m || !position_m ||
       !list_layout_ok(zone_class,"<mobs>k__BackingField")) {
        wl3_log("two_way_los_units: game methods or layouts unresolved; the fog draws units as before and the two-way "
            "line of sight option is unavailable");return 0;
    }
    transform_position_m=(wl3_los_v3 (*)(void *,const MethodInfo *))wl3_method_pointer(position_m);
    fog_visible_code=(bool (*)(void *,wl3_los_v3,const MethodInfo *))wl3_method_pointer(fog_visible_m);
    game.fow=real_fow;game.zones=real_zones;game.position=real_position;game.kind_of=real_kind;game.hates_party=real_hates;
    game.net_id=real_net_id;game.fog_visible=real_fog_visible;game.name=real_name;game.now=real_now;game.clock_us=wl3_lu_real_clock_us;
    wl3_lu_reset(&cache);
    wl3_los_set_attack_observer(on_attack);
    wl3_door_vision_set_blockers_observer(on_obstacle_blockers);
    wl3_mo_provide(WL3_MO_TWO_WAY_LOS,&two_way_los_units);
    wl3_log("two_way_los_units ready: in combat each peer draws the enemies that share sight with the party under the "
        "fight's rule (FOWRenderers.UpdateNow); pairs recomputed within %u us per frame and rechecked about every %u ms; an "
        "attacker of a local party unit revealed for %u ms; provides the two-way line of sight option",
        WL3_LU_FRAME_BUDGET_US,WL3_LU_RECHECK_MS,WL3_LU_REVEAL_MS);
    return 1;
}
static int post_doors(void) {wl3_log("two_way_los_doors ready: a door's obstacle sync moves the pair cache's blocker counter");return 1;}
static int post_cover(void) {wl3_log("two_way_los_cover ready: a cover's damage state change moves the pair cache's blocker counter");return 1;}
static int post_cursor(void) {
    Il2CppClass *cursor_class=wl3_class("","CursorManager");
    if(!wl3_ui_method_rva(cursor_class,"SetCurrentTransform",0x931C30) ||
       !wl3_ui_method_rva(cursor_class,"GetHighlight",GET_HIGHLIGHT_RVA) || !wl3_ui_method_rva(cursor_class,"SelfAim",0x9312F0)) {
        wl3_log("two_way_los_cursor: CursorManager methods unresolved; the cursor takes an enemy the rule hides as before");
        return 0;
    }
    wl3_log("two_way_los_cursor ready: hover, aim and self-aim over an enemy the rule hides here act as over empty ground "
        "(CursorManager.SetCurrentTransform, CursorManager.SelfAim)");
    return 1;
}
static int post_gamepad(void) {
    if(!wl3_ui_method_rva(wl3_class("InXile.UI.WL3","GamePadInputController"),"SetCurrentNodeForCombat",0xA122B0)) {
        wl3_log("two_way_los_gamepad: GamePadInputController.SetCurrentNodeForCombat unresolved; the gamepad cursor takes "
            "an enemy the rule hides as before");
        return 0;
    }
    wl3_log("two_way_los_gamepad ready: the gamepad cursor treats the square of an enemy the rule hides here as empty "
        "(GamePadInputController.SetCurrentNodeForCombat)");
    return 1;
}
static int post_panel(void) {
    if(!wl3_ui_method_rva(wl3_class("InXile.UI.WL3","MobInspectionElement"),"OnCurrentTargetChanged",0xCA0350) ||
       !wl3_ui_method_rva(wl3_class("","FOWSystem"),"IsVisible",FOG_IS_VISIBLE_RVA)) {
        wl3_log("two_way_los_panel: MobInspectionElement.OnCurrentTargetChanged or FOWSystem.IsVisible unresolved; the "
            "inspection panel shows an enemy the rule hides as before");
        return 0;
    }
    wl3_log("two_way_los_panel ready: the inspection panel takes an enemy the rule hides here as not visible "
        "(MobInspectionElement.OnCurrentTargetChanged)");
    return 1;
}
static int post_lines(void) {
    if(!wl3_ui_method_rva(wl3_class("","Mob"),"CanAttack",CAN_ATTACK_RVA) || !wl3_ui_method_rva(wl3_class("","MovementRangeFx"),"DrawTargetingLines",0x1042140)) {
        wl3_log("two_way_los_lines: Mob.CanAttack or MovementRangeFx.DrawTargetingLines unresolved; the move preview "
            "marks an enemy the rule hides as before");
        return 0;
    }
    wl3_log("two_way_los_lines ready: the move preview draws no targeting line to an enemy the rule hides here and "
        "clears its targeted mark (MovementRangeFx.DrawTargetingLines)");
    return 1;
}

static const wl3_offset_check offsets[]={
    {"UnityEngine","Object","m_CachedPtr",OBJECT_NATIVE},{"","Targetable","targetCenter",TARGET_CENTER},
    {"","Mob","squareShape",MOB_SQUARE_SHAPE},{"","Mob","inCombat",MOB_IN_COMBAT},{"","Mob","combatZone",MOB_ZONE},
    {"","Mob","<mobState>k__BackingField",MOB_STATE},{"","Mob","faction",MOB_FACTION},{"","Npc","fowRenderer",NPC_RENDERER},
    {"","FOWRenderers","mTrans",RENDERER_TRANSFORM},{"","FOWRenderers","mNextUpdate",RENDERER_NEXT_UPDATE},
    {"","CombatZone","<mobs>k__BackingField",WL3_LU_ZONE_MOBS},{"","CombatZone","<car>k__BackingField",WL3_LU_ZONE_CAR},
    {"","CombatZone","inCombat",WL3_LU_ZONE_IN_COMBAT},{"","FOWSystem","textureSize",FOW_TEXTURE_SIZE},{"","FOWSystem","_textureSizeMinusOne",FOW_SIZE_MINUS_ONE},
    {"","FOWSystem","<AreJobsRunning>k__BackingField",FOW_JOBS_RUNNING},
    {"","FOWSystem","<WorldToTextureFactor>k__BackingField",FOW_FACTOR},{"","FOWSystem","_origin",FOW_ORIGIN},
    {"","FOWSystem","_rawTextureData",FOW_RAW},{"","FOWSystem","_hasDisposedAll",FOW_DISPOSED},
    {"UnityEngine.Networking","NetworkIdentity","m_NetId",0x34}
};
static const wl3_offset_check cursor_offsets[]={{"","Highlight","targetable",HIGHLIGHT_TARGETABLE}};
static const char *const deps[]={"two_way_los","ui_api"};
static const char *const units_deps[]={"two_way_los_units"};
static const char *const reader_deps[]={"two_way_los_units","ui_api"};
static wl3_feature two_way_los_units={"two_way_los_units",0,NULL,0,units_hooks,WL3_COUNT(units_hooks),offsets,WL3_COUNT(offsets),
    post,deps,WL3_COUNT(deps),0,0};
static wl3_feature two_way_los_doors={"two_way_los_doors",0,NULL,0,door_hooks,WL3_COUNT(door_hooks),NULL,0,post_doors,
    units_deps,WL3_COUNT(units_deps),0,0};
static wl3_feature two_way_los_cover={"two_way_los_cover",0,NULL,0,cover_hooks,WL3_COUNT(cover_hooks),NULL,0,post_cover,
    units_deps,WL3_COUNT(units_deps),0,0};
static wl3_feature two_way_los_cursor={"two_way_los_cursor",0,cursor_patches,WL3_COUNT(cursor_patches),cursor_hooks,
    WL3_COUNT(cursor_hooks),cursor_offsets,WL3_COUNT(cursor_offsets),post_cursor,reader_deps,WL3_COUNT(reader_deps),0,0};
static wl3_feature two_way_los_lines={"two_way_los_lines",0,lines_patches,WL3_COUNT(lines_patches),NULL,0,NULL,0,post_lines,
    reader_deps,WL3_COUNT(reader_deps),0,0};
WL3_REGISTER(two_way_los_units);
WL3_REGISTER(two_way_los_doors);
WL3_REGISTER(two_way_los_cover);
WL3_REGISTER(two_way_los_cursor);
static wl3_feature two_way_los_gamepad={"two_way_los_gamepad",0,NULL,0,pad_hooks,WL3_COUNT(pad_hooks),NULL,0,post_gamepad,
    reader_deps,WL3_COUNT(reader_deps),0,0};
static wl3_feature two_way_los_panel={"two_way_los_panel",0,panel_patches,WL3_COUNT(panel_patches),NULL,0,NULL,0,post_panel,
    reader_deps,WL3_COUNT(reader_deps),0,0};
WL3_REGISTER(two_way_los_lines);
WL3_REGISTER(two_way_los_gamepad);
WL3_REGISTER(two_way_los_panel);
#endif
