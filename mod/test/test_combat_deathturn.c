/* combat_deathturn: the pure rules, the real redirected call on a fake CombatZone, and the turn change it produces in a
 * model of the base game's turn handling after a death in the dead character's own turn. The model follows the
 * decompiled code: the turn loop (turn_loop_model.h), RemoveMobFromCombat_Server's end-turn request, OnMobDied's
 * checks before the redirected call, and SwitchToNextGroup_Server's flag clear and advance. OnMobDied is run before
 * each of the loop's first steps after the death, since its frame relative to the loop is not fixed. Without the fix
 * the model loses the next turn in some order for the shapes marked base_game_loses_a_turn; with it, no order loses
 * one. No game code runs. */
#include "../src/features/combat_deathturn.c"
#include "combat_phase_stubs.h"
#include <assert.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

static int active=1,logs;
static char last_line[512];
int wl3_feature_active(const wl3_feature *f){(void)f;return active;}
void wl3_log(const char *fmt,...){va_list a;++logs;va_start(a,fmt);vsnprintf(last_line,sizeof(last_line),fmt,a);va_end(a);}
Il2CppClass *wl3_class(const char *ns,const char *name){(void)ns;(void)name;return NULL;}
const MethodInfo *wl3_method(Il2CppClass *c,const char *name,int n){(void)c;(void)name;(void)n;return NULL;}
void *wl3_method_pointer(const MethodInfo *m){(void)m;return NULL;}
FARPROC wl3_il2cpp_export(const char *name){(void)name;return NULL;}
ptrdiff_t wl3_field_offset(Il2CppClass *c,const char *name){(void)c;(void)name;return -1;}
static void original_switch(void *zone,const MethodInfo *m);
void *wl3_rva(DWORD rva){return rva==SWITCH_RVA?(void *)original_switch:NULL;}

/* ---- the redirected call on a fake zone ---- */
static int switch_calls;static void *switch_zone;static const MethodInfo *switch_method;
typedef struct sim sim;
static sim *running;
static void model_switch(sim *m);
static void original_switch(void *zone,const MethodInfo *m) {
    ++switch_calls;switch_zone=zone;switch_method=m;
    if(running)model_switch(running);
}
typedef struct { unsigned char object[0x20],items[0x20+8*4],pcs[4][0x170],zone[0x100]; } fake_fight;
static void add_pc(fake_fight *f,int i,int faction,unsigned char state) {
    F(int,f->pcs[i],MOB_FACTION)=faction;F(unsigned char,f->pcs[i],MOB_STATE)=state;
    F(void *,f->items,0x20+(size_t)i*8)=f->pcs[i];F(int,f->object,0x18)=i+1;
}
static void fake_fight_init(fake_fight *f,int current) {
    memset(f,0,sizeof(*f));
    F(void *,f->object,0x10)=f->items;F(size_t,f->items,0x18)=4;F(void *,f->zone,ZONE_PCS)=f->object;
    F(int,f->zone,ZONE_CURRENT)=current;F(int,f->zone,ZONE_ROUND)=2;
}
static void test_rules(void) {
    assert(wl3_deathturn_decide(true,false)==WL3_DEATHTURN_ASK_TURN_LOOP);
    assert(wl3_deathturn_decide(false,false)==WL3_DEATHTURN_SWITCH_NOW);
    assert(wl3_deathturn_log_admit(0)==WL3_DEATHTURN_LOG_WRITE);
    assert(wl3_deathturn_log_admit(WL3_DEATHTURN_LOG_LIMIT-2)==WL3_DEATHTURN_LOG_WRITE);
    assert(wl3_deathturn_log_admit(WL3_DEATHTURN_LOG_LIMIT-1)==WL3_DEATHTURN_LOG_WRITE_LAST);
    assert(wl3_deathturn_log_admit(WL3_DEATHTURN_LOG_LIMIT)==WL3_DEATHTURN_LOG_DROP);
    assert(wl3_deathturn_log_admit(WL3_DEATHTURN_LOG_LIMIT+7)==WL3_DEATHTURN_LOG_DROP);
}
static void test_redirect(void) {
    static fake_fight f;
    const MethodInfo *method=(const MethodInfo *)(uintptr_t)0x77;
    fake_fight_init(&f,1);pcs_layout_ok=true;
    add_pc(&f,0,1,0);add_pc(&f,1,0,0);add_pc(&f,2,1,1);   /* faction 1: one standing (no AP left), one downed */

    active=1;logs=0;switch_calls=0;
    death_switch(f.zone,method);
    assert(F(bool,f.zone,ZONE_REQUESTED) && switch_calls==0 && logs==1);
    assert(strstr(last_line,"faction 1 ") && strstr(last_line,"round=2") && strstr(last_line,"standing=1") &&
           strstr(last_line,"already requested=0") && strstr(last_line,"allies acting=0"));
    death_switch(f.zone,method);
    assert(F(bool,f.zone,ZONE_REQUESTED) && switch_calls==0 && strstr(last_line,"already requested=1"));

    active=0;logs=0;F(bool,f.zone,ZONE_REQUESTED)=false;
    death_switch(f.zone,method);
    assert(switch_calls==1 && switch_zone==f.zone && switch_method==method && !F(bool,f.zone,ZONE_REQUESTED) && logs==0);

    active=1;logs=0;lines_written=0;
    for(unsigned i=0;i<WL3_DEATHTURN_LOG_LIMIT+10;++i)death_switch(f.zone,method);
    assert(logs==(int)WL3_DEATHTURN_LOG_LIMIT+1 && strstr(last_line,"the limit"));
    lines_written=0;
}

static void test_phase(void) {
    static fake_fight f;
    const MethodInfo *method=(const MethodInfo *)(uintptr_t)0x77;
    fake_fight_init(&f,1);pcs_layout_ok=true;add_pc(&f,0,1,0);
    assert(wl3_deathturn_decide(true,true)==WL3_DEATHTURN_MEMBER_ENDED && wl3_deathturn_decide(false,true)==WL3_DEATHTURN_SWITCH_NOW);
    active=1;logs=0;switch_calls=0;phase_stub.runs=true;phase_stub.leader_deaths=0;
    death_switch(f.zone,method);
    assert(phase_stub.leader_deaths==1 && phase_stub.zone==f.zone && !F(bool,f.zone,ZONE_REQUESTED) && switch_calls==0 && logs==0);
    active=0;
    death_switch(f.zone,method);
    assert(switch_calls==1 && phase_stub.leader_deaths==1);
    active=1;phase_stub.runs=false;
}

/* ---- the turn change in a model of the base game ---- */
#include "turn_loop_model.h"
enum { NPC_PHASE_FRAMES=2, LOOP_STEPS=6, LAST_DEATH_EVENT_STEP=4 };
typedef struct {
    const char *name;
    int order[4];size_t count;
    int host;                    /* the server's own faction: its turn is the loop's local wait */
    int dead;                    /* the faction whose last character with AP goes down in its own turn */
    bool removal_requests;       /* no character of the faction is left in zone.pcs, so RemoveMobFromCombat_Server asks */
    int ally_frames;             /* frames the dead faction's allied NPCs act after its players */
    bool base_game_loses_a_turn; /* expected in some order without the fix */
} shape;
struct sim { const shape *s; unsigned char zone[0x100]; turn_loop loop; };
static int turn(const sim *m){return F(int,m->zone,ZONE_CURRENT);}
static int next_after(const shape *s,int f){size_t i=0;while(s->order[i]!=f)++i;return s->order[(i+1)%s->count];}
static int phase_length(const turn_loop *l,int f) {
    (void)l;
    return !turn_loop_player(f)?NPC_PHASE_FRAMES:f==running->s->dead?running->s->ally_frames:0;
}

/* SwitchToNextGroup_Server: clears the request and the allied-NPC phase, starts the next faction. */
static void model_switch(sim *m) {
    F(bool,m->zone,ZONE_REQUESTED)=false;F(bool,m->zone,ZONE_ALLY_PHASE)=false;
    F(int,m->zone,ZONE_CURRENT)=next_after(m->s,turn(m));
    turn_loop_started(&m->loop,turn(m));
}
/* EndPlayersTurn_Server's request is accepted for the current faction only. */
static void remove_from_combat(sim *m){if(m->s->removal_requests && turn(m)==m->s->dead)F(bool,m->zone,ZONE_REQUESTED)=true;}
/* OnMobDied returns unless a player faction holds the turn and the dead character belongs to it; with no character of
 * that faction standing with AP it reaches the redirected call. */
static void on_mob_died(sim *m){if(turn_loop_player(turn(m)) && turn(m)==m->s->dead)death_switch(m->zone,NULL);}

typedef struct { int first_start;bool lost_a_turn;int dead_ally_frames; } outcome;
static outcome run(const shape *s,int death_event_step,bool fixed) {
    static sim m;
    outcome o;
    memset(&m,0,sizeof(m));m.s=s;
    F(int,m.zone,ZONE_CURRENT)=s->dead;
    m.loop.zone=m.zone;m.loop.host=s->host;m.loop.phase_length=phase_length;m.loop.switch_call=original_switch;
    turn_loop_begin_in_wait(&m.loop);
    active=fixed;running=&m;
    remove_from_combat(&m);
    for(int step=1;step<=LOOP_STEPS;++step){if(step==death_event_step)on_mob_died(&m);turn_loop_step(&m.loop);}
    running=NULL;
    o.first_start=m.loop.turns>1?m.loop.turn[1].faction:-1;o.lost_a_turn=false;o.dead_ally_frames=m.loop.turn[0].phase_frames;
    for(size_t i=1;i<m.loop.turns;++i)if(!m.loop.turn[i].waited && !m.loop.turn[i].phase_frames)o.lost_a_turn=true;
    return o;
}
static const shape shapes[]={
    {"3P: guest A down in its turn, guest B next",{0,1,232,5},4,0,1,true,0,true},
    {"2P: host down in its turn, no Kodiak, guest next",{0,1,5,205},4,0,0,true,0,true},
    {"2P: guest down in its turn, NPC faction next",{0,1,5,205},4,0,1,true,0,true},
    {"3P: host down in its turn, guest A next",{0,1,232,5},4,0,0,true,0,true},
    {"single player: a character down in the player's turn, the ones standing out of AP, NPC faction next",{0,5,205},3,0,0,false,0,false},
    {"3P: guest A's standing characters out of AP, guest B next",{0,1,232,5},4,0,1,false,0,false},
    {"2P: host's standing characters out of AP, guest next",{0,1,5,205},4,0,0,false,0,true},
};
static const shape ally_shapes[]={
    {"3P: guest A down with its turret standing, guest B next",{0,1,232,5},4,0,1,true,2,false},
    {"2P: host down with its turret standing, guest next",{0,1,5,205},4,0,0,true,2,false},
    {"single player: a character down with a turret standing, the ones standing out of AP",{0,5,205},3,0,0,false,2,false},
};
static void test_turn_change(void) {
    pcs_layout_ok=false;
    for(size_t i=0;i<WL3_COUNT(shapes);++i) {
        const shape *s=shapes+i;bool base_game_lost=false;
        for(int step=1;step<=LAST_DEATH_EVENT_STEP;++step) {
            outcome fixed=run(s,step,true),base=run(s,step,false);
            assert(fixed.first_start==next_after(s,s->dead) && !fixed.lost_a_turn);
            base_game_lost|=base.lost_a_turn;
        }
        assert(base_game_lost==s->base_game_loses_a_turn);
        printf("PASS combat_deathturn model: %s: fixed = one switch in every order; base game %s\n",s->name,
               base_game_lost?"loses the next turn in some order":"loses no turn");
    }
    for(size_t i=0;i<WL3_COUNT(ally_shapes);++i) {
        const shape *s=ally_shapes+i;
        for(int step=1;step<=LAST_DEATH_EVENT_STEP;++step) {
            outcome fixed=run(s,step,true);
            assert(fixed.first_start==next_after(s,s->dead) && !fixed.lost_a_turn && fixed.dead_ally_frames==s->ally_frames);
        }
        printf("PASS combat_deathturn model: %s: fixed = the turret's whole phase, then one switch, in every order\n",s->name);
    }
    lines_written=0;logs=0;
    (void)run(ally_shapes,2,true);
    assert(logs==1 && strstr(last_line,"allies acting=1"));
}

int main(void) {
    test_rules();
    puts("PASS combat_deathturn rules: active asks the turn loop, inactive switches; log lines bounded with one limit notice");
    test_redirect();
    puts("PASS combat_deathturn redirect: active = playerRequestedEndTurn set, no switch, one bounded line with faction/round/standing/requested; inactive = the original call with the same zone and method");
    test_phase();
    puts("PASS combat_deathturn phase: in a shared player phase the death ends only the leader's part (combat_phase), with no flag and no switch; inactive, the original switch");
    test_turn_change();
    return 0;
}
