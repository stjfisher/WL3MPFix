#include "../src/features/combat_turnflow.c"
#include "../src/features/combat_gate.c"
#include "../src/features/combat_allyturn.c"
#include "combat_phase_stubs.h"
#include <assert.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

#define METHOD ((const MethodInfo *)(uintptr_t)0x91)
#define NPC_FACTION 5
#define NO_TURN (-1)
static int players=3,local=0,flow_active=1,ally_active=1,rules_in_force,logs,debugs,selected_asks,selected_asked;
static bool guests_present=true;
static void *selected_pc,*test_endpoint;
static char last_debug[512],last_log[512];
static void jump_to_end(void *zone,int faction,const MethodInfo *m);
int wl3_feature_active(const wl3_feature *f){return f==&combat_turnflow?flow_active:f==&combat_allyturn?ally_active:0;}
int wl3_combat_turns_in_force(void){return rules_in_force;}
bool wl3_is_player_faction(int f){return f==0 || f==1 || (players==3 && f==232);}
bool wl3_is_guest_faction(int f){return wl3_is_player_faction(f) && f!=0;}
bool wl3_player_present(int f){return f==0 || guests_present;}
int wl3_local_faction(void){return local;}
void *wl3_ui_selected_pc(int f){++selected_asks;selected_asked=f;return selected_pc;}
#define END_TURN_M ((const MethodInfo *)(uintptr_t)0xE1)
static bool end_turn_resolves,fields_resolve;
static const char *wrong_field;
const MethodInfo *wl3_ui_method_rva(Il2CppClass *c,const char *name,DWORD rva) {
    (void)c;return end_turn_resolves && !strcmp(name,"EndCombatTurn_Server") && rva==0x81CCE0u?END_TURN_M:NULL;
}
static struct { int calls,fail_call; void *npc[16]; bool concurrent[16]; } turn_end;
int wl3_ui_invoke_checked(const MethodInfo *m,void *o,void **a,void **r) {
    if(r)*r=NULL;
    if(m!=END_TURN_M)return 0;
    if(turn_end.calls<16){turn_end.npc[turn_end.calls]=o;turn_end.concurrent[turn_end.calls]=*(bool *)a[0];}
    return ++turn_end.calls!=turn_end.fail_call;
}
static int local_test;
static wl3_config config;
int wl3_local_test(void){return local_test;}
const wl3_config *wl3_settings(void){return &config;}
void wl3_log(const char *fmt,...){va_list a;va_start(a,fmt);vsnprintf(last_log,sizeof(last_log),fmt,a);va_end(a);++logs;}
void wl3_debug(const char *fmt,...) {
    va_list a;
    if(strncmp(fmt,"combat_turnflow gate ",21))return;
    va_start(a,fmt);vsnprintf(last_debug,sizeof(last_debug),fmt,a);va_end(a);++debugs;
}
/* EndPlayersTurn_Server's entry is this feature's hook, so a direct call to it lands in end_detour. */
void *wl3_rva(DWORD rva){return rva==END_PLAYERS_TURN_RVA?(void *)jump_to_end:test_endpoint?test_endpoint:(void *)(uintptr_t)rva;}
Il2CppClass *wl3_class(const char *ns,const char *name){(void)ns;(void)name;return NULL;}
FARPROC wl3_il2cpp_export(const char *name){(void)name;return NULL;}
/* The dump's offsets (dump.cs, CombatZone, Mob, Npc and <RunCombat_Server>d__146). */
ptrdiff_t wl3_field_offset(Il2CppClass *c,const char *name) {
    static const struct { const char *name; ptrdiff_t at; } known[]={
        {"activeNpcGroup",0xC8},{"currentNpc",0xC0},{"combatActionState",0x120},{"ignoresConcurrentMovement",0x5C2},
        {"<currentRank>5__5",0x38},{"<i>5__9",0x48},{"<rankNpc>5__10",0x50},{"actionPoints",0x110}};
    (void)c;
    if(!fields_resolve)return -1;
    for(size_t i=0;i<WL3_COUNT(known);++i)
        if(!strcmp(known[i].name,name))return known[i].at+(wrong_field && !strcmp(wrong_field,name)?8:0);
    return -1;
}
void wl3_combat_turnstart_set_turn_keeper(bool (*keeper)(void *zone)){(void)keeper;}
static struct { int calls; const char *source,*reason; void *zone; int faction,current; bool requested; } handed;
void wl3_combat_turnlog_request(const char *source,void *zone,int faction,int current,bool requested,const char *reason,bool phase_member) {
    (void)phase_member;++handed.calls;handed.source=source;handed.zone=zone;handed.faction=faction;handed.current=current;handed.requested=requested;handed.reason=reason;
}

/* ---- one fight at fixed addresses ------------------------------------------------------------------------------- */
typedef struct { unsigned char head[0x10]; void *items; int size,version; } fake_list;
typedef struct { unsigned char head[0x18]; size_t length; void *element[8]; } fake_array;
typedef struct { unsigned char head[0x18]; size_t length; int value[8]; } fake_int_array;
typedef struct {
    unsigned char zone[0x200],coroutine[0x60],mob[4][0x200],other_zone[0x200],other_mob[0x200],npc[6][0x600];
    fake_list pcs,order,rank_list[2];fake_array pcs_items,ranks,rank_items[2];fake_int_array order_items;
} world;
static world w;
enum { REQUESTED=1,ALLY_PHASE=2,GUESTS_PRESENT=4,LOCAL_IN_ORDER=8,TURN_OWNER_DOWN=16,CAR=32,SHAPE_BITS=64 };
typedef struct { int current,local; unsigned bits; } shape;
static const int factions[]={0,1,232};
static const int requesters[]={NO_TURN,0,1,NPC_FACTION,232};
static void build(const shape *s) {
    memset(&w,0,sizeof(w));
    F(void *,w.zone,0x60)=&w.pcs;w.pcs.items=&w.pcs_items;w.pcs_items.length=8;
    F(void *,w.zone,0x98)=&w.order;w.order.items=&w.order_items;w.order_items.length=8;
    for(int i=0;i<4;++i){F(int,w.mob[i],0x164)=i<3?factions[i]:0;F(void *,w.mob[i],0x88)=w.zone;}
    for(int i=0;i<3;++i) {
        w.pcs_items.element[w.pcs.size++]=w.mob[i];
        if(factions[i]==s->current && (s->bits&TURN_OWNER_DOWN))F(unsigned char,w.mob[i],0x10c)=1;
    }
    if(s->bits&CAR){F(void *,w.zone,0x68)=w.mob[3];w.pcs_items.element[w.pcs.size++]=w.mob[3];}
    for(int i=0;i<3;++i)if(factions[i]!=s->local || (s->bits&LOCAL_IN_ORDER))w.order_items.value[w.order.size++]=factions[i];
    w.order_items.value[w.order.size++]=NPC_FACTION;
    F(int,w.zone,ZONE_CURRENT)=s->current;F(bool,w.zone,ZONE_REQUESTED)=(s->bits&REQUESTED)!=0;
    F(bool,w.zone,ZONE_ALLY_PHASE)=(s->bits&ALLY_PHASE)!=0;F(int,w.zone,0xd4)=3;
    F(void *,w.coroutine,0x20)=w.zone;
    F(int,w.other_mob,0x164)=s->current;F(void *,w.other_mob,0x88)=w.other_zone;
    local=s->local;guests_present=(s->bits&GUESTS_PRESENT)!=0;selected_pc=NULL;
}
static void *selection(int i) {return i==0?NULL:i<=4?(void *)w.mob[i-1]:(void *)w.other_mob;}
#define SELECTIONS 6
typedef enum { TWO_PLAYERS,THREE_NOT_IN_FORCE,INACTIVE,THREE_PLAYERS } mode;
static const char *const mode_name[]={"2P","3P (rules not in force)","inactive","3P"};
static void set_mode(mode m) {
    players=m==TWO_PLAYERS?2:3;flow_active=m!=INACTIVE;rules_in_force=m==THREE_PLAYERS;ally_active=1;
}
static bool next_shape(shape *s,mode m) {
    static const int currents[]={0,1,232,NPC_FACTION,NO_TURN},locals[]={0,1,232};
    static unsigned at;
    if(!s){at=0;return false;}
    for(;at<5*3*SHAPE_BITS;++at) {
        int current=currents[at/(3*SHAPE_BITS)],l=locals[at/SHAPE_BITS%3];
        if(m==TWO_PLAYERS && (current==232 || l==232))continue;
        s->current=current;s->local=l;s->bits=at%SHAPE_BITS;++at;
        return true;
    }
    return false;
}
#define FOR_SHAPES(s,m) for(next_shape(NULL,(m));next_shape(&(s),(m));)

/* ---- recording stand-ins for the base game's code ---------------------------------------------------------------- */
static struct { int calls; void *self; int faction; const MethodInfo *method; bool requested_at_call; } seen;
static bool stub_answer;
static void *stub_mob;
static void note(void *self,int faction,const MethodInfo *m) {
    ++seen.calls;seen.self=self;seen.faction=faction;seen.method=m;
}
static bool remote_stub(void *self,const MethodInfo *m){note(self,-2,m);return stub_answer;}
static bool local_stub(void *self,const MethodInfo *m){note(self,-2,m);return stub_answer;}
static bool run_stub(void *self,const MethodInfo *m) {
    unsigned char *z=F(unsigned char *,self,0x20);
    note(self,-2,m);seen.requested_at_call=F(bool,z,ZONE_REQUESTED);
    if(seen.requested_at_call)F(bool,z,ZONE_REQUESTED)=false;
    return stub_answer;
}
/* EndPlayersTurn_Server: only the current faction's request sets playerRequestedEndTurn. */
static void end_stub(void *zone,int faction,const MethodInfo *m) {
    note(zone,faction,m);
    if(F(int,zone,ZONE_CURRENT)==faction)F(bool,zone,ZONE_REQUESTED)=true;
}
static void *current_stub(void *self,const MethodInfo *m){note(self,-2,m);return stub_mob;}
static void record_end(void *zone,int faction,const MethodInfo *m){note(zone,faction,m);}
/* The command sites' originals are tail jumps into EndPlayersTurn_Server, whose entry this feature hooks. */
static void jump_to_end(void *zone,int faction,const MethodInfo *m){end_detour(zone,faction,m);}
static void install_stubs(void) {
    remote_original=remote_stub;local_original=local_stub;run_original=run_stub;end_original=end_stub;
    current_original=current_stub;host_cmd_original=jump_to_end;guest_cmd_original=jump_to_end;
}
static bool same_call(int faction) {
    return seen.calls==1 && seen.method==METHOD && seen.faction==faction;
}

/* ---- pass-through parity ----------------------------------------------------------------------------------------- */
static void bool_parity(bool (*detour)(void *,const MethodInfo *),bool (*original)(void *,const MethodInfo *),
                        const shape *s,void *self) {
    for(int answer=0;answer<2;++answer) {
        world after;bool direct,got;
        stub_answer=answer!=0;
        build(s);memset(&seen,0,sizeof(seen));direct=original(self,METHOD);after=w;
        build(s);memset(&seen,0,sizeof(seen));got=detour(self,METHOD);
        assert(got==direct && same_call(-2) && seen.self==self && !memcmp(&w,&after,sizeof(w)));
    }
}
static void end_parity(const shape *s,int faction) {
    world after;
    build(s);memset(&seen,0,sizeof(seen));end_stub(w.zone,faction,METHOD);after=w;
    build(s);memset(&seen,0,sizeof(seen));end_detour(w.zone,faction,METHOD);
    assert(same_call(faction) && seen.self==w.zone && !memcmp(&w,&after,sizeof(w)));
}
static void *original_pick(int pick) {return pick==0?NULL:pick==1?w.mob[0]:pick==2?w.mob[1]:w.mob[3];}
static void current_parity(const shape *s) {
    for(int pick=0;pick<4;++pick)for(int sel=0;sel<SELECTIONS;++sel) {
        world after;void *direct,*got;
        build(s);stub_mob=original_pick(pick);selected_pc=selection(sel);
        memset(&seen,0,sizeof(seen));direct=current_stub(w.zone,METHOD);after=w;
        build(s);stub_mob=original_pick(pick);selected_pc=selection(sel);
        memset(&seen,0,sizeof(seen));selected_asks=0;got=current_detour(w.zone,METHOD);
        assert(got==direct && same_call(-2) && seen.self==w.zone && selected_asks==0 && !memcmp(&w,&after,sizeof(w)));
    }
}
static void gate_parity(const shape *s,unsigned id) {
    wl3_combat_frame frame,before;world after;
    build(s);after=w;
    memset(&frame,0x5a,sizeof(frame));frame.rbx=(uintptr_t)w.zone;frame.rsi=(uintptr_t)w.mob[2];frame.r12=1;before=frame;
    turnflow_gate_original[id]=(void *)(uintptr_t)(0x5000+id);
    assert(turnflow_dispatch(&frame,id)==0x5000+id && !memcmp(&frame,&before,sizeof(frame)) && !memcmp(&w,&after,sizeof(w)));
}
static void test_pass_through(void) {
    static const mode passing[]={TWO_PLAYERS,THREE_NOT_IN_FORCE,INACTIVE};
    install_stubs();
    for(size_t k=0;k<WL3_COUNT(passing);++k) {
        shape s;unsigned shapes=0;
        set_mode(passing[k]);
        FOR_SHAPES(s,passing[k]) {
            ++shapes;
            bool_parity(remote_detour,remote_stub,&s,w.zone);
            bool_parity(local_detour,local_stub,&s,w.zone);
            bool_parity(run_detour,run_stub,&s,w.coroutine);
            for(size_t i=0;i<WL3_COUNT(requesters);++i)end_parity(&s,requesters[i]);
            current_parity(&s);
            for(unsigned id=0;id<TURNFLOW_GATE_COUNT;++id)if(id!=WIPE || passing[k]==INACTIVE)gate_parity(&s,id);
        }
        assert(shapes>0 && logs==0);
        printf("PASS combat_turnflow %s: IsRemotePlayersTurn, IsLocalPlayerInCombat, the turn loop, EndPlayersTurn_Server and GetCurrentMob run the original once with the detour's arguments and return its result (GetCurrentMob without asking for any selection), and the ADD, RPC_LOCAL and DEATH gates%s continue at the original, with every object byte-identical to a direct call (%u fights)\n",
               mode_name[passing[k]],passing[k]==INACTIVE?" and WIPE":"",shapes);
    }
}

/* ---- three-player answers ---------------------------------------------------------------------------------------- */
static void current_choice(const shape *s) {
    for(int sel=1;sel<SELECTIONS;++sel) {
        void *pc,*got;bool wins;
        build(s);stub_mob=NULL;selected_pc=pc=selection(sel);
        wins=F(int,pc,0x164)==s->current && F(void *,pc,0x88)==w.zone;
        memset(&seen,0,sizeof(seen));selected_asks=0;got=current_detour(w.zone,METHOD);
        assert(same_call(-2) && selected_asks==1 && selected_asked==s->current && (got==pc)==wins);
    }
}
static void test_three_player_rules(void) {
    shape s;unsigned shapes=0;
    install_stubs();set_mode(THREE_PLAYERS);
    FOR_SHAPES(s,THREE_PLAYERS) {
        bool player=wl3_is_player_faction(s.current);
        ++shapes;
        /* IsRemotePlayersTurn and IsLocalPlayerInCombat answer without the original */
        build(&s);memset(&seen,0,sizeof(seen));
        assert(remote_detour(w.zone,METHOD)==(player && s.current!=s.local) && seen.calls==0);
        assert(local_detour(w.zone,METHOD)==((s.bits&LOCAL_IN_ORDER)!=0) && seen.calls==0);
        /* EndPlayersTurn_Server: the turn owner's request passes through, every other request is refused */
        for(size_t i=0;i<WL3_COUNT(requesters);++i) {
            int f=requesters[i];
            if(wl3_is_player_faction(f) && f==s.current)end_parity(&s,f);
            else {world after;build(&s);after=w;memset(&seen,0,sizeof(seen));end_detour(w.zone,f,METHOD);
                  assert(seen.calls==0 && !memcmp(&w,&after,sizeof(w)));}
        }
        /* the turn loop always runs the original once; an absent guest's turn is ended first */
        if(wl3_is_guest_faction(s.current) && !(s.bits&GUESTS_PRESENT)) {
            build(&s);memset(&seen,0,sizeof(seen));stub_answer=true;
            assert(run_detour(w.coroutine,METHOD) && same_call(-2) && seen.self==w.coroutine && seen.requested_at_call);
        } else bool_parity(run_detour,run_stub,&s,w.coroutine);
        /* GetCurrentMob always asks the original; outside a player's turn its answer stands, in one the turn owner's
         * selection wins when it is in this fight */
        if(!player)current_parity(&s);
        else current_choice(&s);
        /* the gates take the three-player continuation, never the original */
        {wl3_combat_frame frame;memset(&frame,0,sizeof(frame));build(&s);frame.rbx=(uintptr_t)w.zone;
         for(int i=0;i<3;++i){frame.rsi=(uintptr_t)w.mob[i];assert(turnflow_dispatch(&frame,ADD)==(wl3_is_player_faction(factions[i])?0x10aeb7au:0x10aeb8au));}
         F(int,w.mob[2],0x164)=NPC_FACTION;frame.rsi=(uintptr_t)w.mob[2];assert(turnflow_dispatch(&frame,ADD)==0x10aeb8a);
         assert(turnflow_dispatch(&frame,DEATH)==0x10b96c3);
         frame.r12=232;
         assert(turnflow_dispatch(&frame,RPC_LOCAL)==((s.bits&LOCAL_IN_ORDER)?0x10bc23du:0x10bc217u) && F(int,w.zone,ZONE_CURRENT)==232);}
    }
    assert(shapes>0);
    puts("PASS combat_turnflow 3P: IsRemotePlayersTurn = a player's turn that isn't the local player's, IsLocalPlayerInCombat = the local faction is in the order, EndPlayersTurn_Server runs only for the turn owner, the turn loop always runs once (an absent guest's turn ended first), GetCurrentMob always asks the original and returns the turn owner's selection exactly when that PC is the owner's and in this fight, and the gates take their three-player continuations");
}

/* ---- EndPlayersTurn_Server's three callers ------------------------------------------------------------------------ */
static bool withheld_by_rule(int requester,const shape *s) {
    return requester!=s->current || (s->bits&(REQUESTED|ALLY_PHASE));
}
static void request_case(void (*caller)(void *,int,const MethodInfo *),const char *source,bool filtered,const shape *s,int requester,mode m) {
    bool withheld=filtered && flow_active && ally_active && withheld_by_rule(requester,s);
    world after;
    if(!withheld) {
        build(s);memset(&seen,0,sizeof(seen));
        if(m==THREE_PLAYERS && (!wl3_is_player_faction(requester) || requester!=s->current)){after=w;}
        else {end_stub(w.zone,requester,METHOD);after=w;}
    } else {build(s);after=w;}
    build(s);memset(&seen,0,sizeof(seen));memset(&handed,0,sizeof(handed));
    caller(w.zone,requester,METHOD);
    assert(!memcmp(&w,&after,sizeof(w)));
    assert(handed.calls==1 && handed.zone==w.zone && handed.faction==requester && !strcmp(handed.source,source));
    assert(handed.current==s->current && handed.requested==((s->bits&REQUESTED)!=0));
    if(withheld) {
        assert(seen.calls==0 && handed.reason && !strcmp(handed.reason,requester!=s->current?"not-current":"turn-ended"));
    } else {
        assert(!handed.reason);
        if(m==THREE_PLAYERS && requester!=s->current)assert(seen.calls==0);
        else assert(same_call(requester) && seen.self==w.zone);
    }
}
static void test_end_requests(void) {
    static const mode modes[]={TWO_PLAYERS,THREE_NOT_IN_FORCE,THREE_PLAYERS,INACTIVE};
    install_stubs();
    wl3_combat_turnflow_set_end_command_filter(end_command_refusal);
    for(size_t k=0;k<WL3_COUNT(modes);++k)for(int ally=0;ally<2;++ally) {
        shape s;unsigned withheld=0,cases=0;
        set_mode(modes[k]);ally_active=ally;
        FOR_SHAPES(s,modes[k])for(int r=0;r<(players==3?3:2);++r) {
            bool expect=flow_active && ally_active && withheld_by_rule(factions[r],&s);
            request_case(r==0?host_cmd_detour:guest_cmd_detour,r==0?"host-cmd":"guest-cmd",true,&s,factions[r],modes[k]);
            request_case(downed_call,"downed",false,&s,factions[r],modes[k]);
            withheld+=expect;++cases;
        }
        assert(cases>0 && (withheld>0)==(flow_active && ally_active));
        printf("PASS combat_turnflow %s End Turn commands, combat_allyturn %s: %u of %u withheld (%s), the rest go on once to EndPlayersTurn_Server's hook (3P: the base game's end runs only for the turn owner); RemoveMobFromCombat_Server's request never withheld; each is handed to the turn log once with its source and the turn and flag from before the call\n",
               mode_name[modes[k]],ally?"active":"inactive",withheld,cases,
               flow_active && ally_active?"exactly the requester isn't the current faction, or its End Turn was accepted, or its allies act":"none: no filter");
    }
    wl3_combat_turnflow_set_end_command_filter(NULL);install_stubs();
}

/* ---- a fight that has ended -------------------------------------------------------------------------------------- */
/* A requester without combatZone: the base game's command code raised at that test, which is NOPed into the tail jump. */
static void test_end_command_after_fight_end(void) {
    static const mode modes[]={TWO_PLAYERS,THREE_NOT_IN_FORCE,THREE_PLAYERS,INACTIVE};
    install_stubs();host_cmd_original=record_end;guest_cmd_original=record_end;
    wl3_combat_turnflow_set_end_command_filter(end_command_refusal);
    for(size_t k=0;k<WL3_COUNT(modes);++k) {
        int before;unsigned dropped=dropped_commands;
        set_mode(modes[k]);memset(&seen,0,sizeof(seen));memset(&handed,0,sizeof(handed));memset(&phase_stub,0,sizeof(phase_stub));
        phase_stub.handles=true;before=logs;
        host_cmd_detour(NULL,0,METHOD);
        assert(logs==before+1 && strstr(last_log,"End Turn command (host-cmd) for faction 0 dropped"));
        guest_cmd_detour(NULL,232,METHOD);
        assert(logs==before+2 && strstr(last_log,"End Turn command (guest-cmd) for faction 232 dropped"));
        assert(seen.calls==0 && handed.calls==0 && phase_stub.ends==0 && dropped_commands==dropped+2);
    }
    dropped_commands=FIGHT_END_LINES-1;
    {int before=logs;guest_cmd_detour(NULL,1,METHOD);assert(logs==before+1 && seen.calls==0);}
    {int before=logs;guest_cmd_detour(NULL,1,METHOD);assert(logs==before && seen.calls==0 && dropped_commands==FIGHT_END_LINES+1);}
    memset(&phase_stub,0,sizeof(phase_stub));wl3_combat_turnflow_set_end_command_filter(NULL);install_stubs();
    puts("PASS combat_turnflow End Turn after the fight's end: a command whose requester has no combatZone is dropped "
         "with a line in every mode, before the phase, the filter, the turn log or EndPlayersTurn_Server; the lines run "
         "out, the drops go on");
}
static void test_end_command_patches(void) {
    static const struct { const char *patch,*hook; DWORD raise; } pairs[]={
        {"combat_turnflow.host_cmd_zone","combat_turnflow.host_cmd_jmp",0xC3290Cu},
        {"combat_turnflow.guest_cmd_zone","combat_turnflow.guest_cmd_jmp",0xC3CBFEu}};
    static const unsigned char zone_load[]={0x48,0x8b,0x88,0x88,0x00,0x00,0x00,0x48,0x85,0xc9};
    for(size_t k=0;k<WL3_COUNT(pairs);++k) {
        const wl3_patch *p=NULL;const wl3_hook *h=NULL;
        for(size_t i=0;i<WL3_COUNT(turnflow_patches);++i)if(!strcmp(turnflow_patches[i].site.name,pairs[k].patch))p=&turnflow_patches[i];
        for(size_t i=0;i<WL3_COUNT(turnflow_hooks);++i)if(!strcmp(turnflow_hooks[i].site.name,pairs[k].hook))h=&turnflow_hooks[i];
        assert(p && h && p->kind==WL3_NOP && p->length==2 && p->offset+p->length<=p->site.length);
        assert(!memcmp(p->site.expected,zone_load,sizeof(zone_load)) && p->offset==sizeof(zone_load));
        assert(p->site.expected[p->offset]==0x74);
        assert(p->site.rva+p->offset+2+(DWORD)(int)(signed char)p->site.expected[p->offset+1]==pairs[k].raise);
        assert(p->site.rva+p->site.length==h->site.rva && h->site.expected[0]==0xe9);
    }
    puts("PASS combat_turnflow End Turn zone tests: each patch NOPs only the je from the Mob.combatZone test to the "
         "command's raise, and its window ends at that command's tail-jump hook");
}
/* ---- the turn loop after the fight's end -------------------------------------------------------------------------- */
/* The base game's group-end resume (MoveNext's case 0x10), as far as the stop uses it: once inCombat is false it ends
 * the loop. Every other resume stands for a yield. */
static int loop_state_seen;
static bool loop_model(void *self,const MethodInfo *m) {
    unsigned char *z=F(unsigned char *,self,LOOP_ZONE);
    note(self,-2,m);loop_state_seen=F(int,self,LOOP_STATE);
    if(loop_state_seen==0x10 && !F(bool,z,ZONE_IN_COMBAT)){F(int,self,LOOP_STATE)=-1;return false;}
    return true;
}
#define RANK 1
#define RANK_NPCS 4
#define WAITED 2
#define SEQUENTIAL_NPC 4
static void npc_is(int k,int action,bool down,bool ignores) {
    F(int,w.npc[k],MOB_ACTION_STATE)=action;F(unsigned char,w.npc[k],MOB_STATE)=down;
    F(bool,w.npc[k],NPC_IGNORES_CONCURRENT)=ignores;
}
static void ended_fight(int state) {
    static const shape s={NPC_FACTION,0,GUESTS_PRESENT|LOCAL_IN_ORDER};
    build(&s);
    F(int,w.coroutine,LOOP_STATE)=state;F(bool,w.zone,ZONE_IN_COMBAT)=false;F(bool,w.zone,ZONE_NPC_TURN)=true;
    F(void *,w.zone,ZONE_NPC_RANKS)=&w.ranks;w.ranks.length=2;
    for(int r=0;r<2;++r){w.ranks.element[r]=&w.rank_list[r];w.rank_list[r].items=&w.rank_items[r];w.rank_items[r].length=8;}
    for(int k=0;k<6;++k) {
        int r=k<RANK_NPCS?RANK:0;
        npc_is(k,4,false,false);F(int,w.npc[k],MOB_ACTION_POINTS)=2;F(void *,w.npc[k],MOB_ZONE)=w.zone;
        w.rank_items[r].element[w.rank_list[r].size++]=w.npc[k];
    }
    F(int,w.coroutine,LOOP_RANK)=RANK;F(int,w.coroutine,LOOP_INDEX)=WAITED;
    F(void *,w.coroutine,LOOP_RANK_NPC)=state==14?NULL:w.npc[WAITED];F(void *,w.zone,ZONE_CURRENT_NPC)=w.npc[SEQUENTIAL_NPC];
    memset(latched_loops,0,sizeof(latched_loops));memset(&turn_end,0,sizeof(turn_end));memset(&seen,0,sizeof(seen));
}
static bool resume(void) {memset(&seen,0,sizeof(seen));return run_detour(w.coroutine,METHOD);}
static bool held(int state) {
    return seen.calls==0 && F(int,w.coroutine,LOOP_STATE)==state && F(bool,w.zone,ZONE_NPC_TURN) && turn_end.calls==0;
}
static bool ended_through_group_end(void) {
    return seen.calls==1 && loop_state_seen==0x10 && F(int,w.coroutine,LOOP_STATE)==-1 && !F(bool,w.zone,ZONE_NPC_TURN);
}
static bool turn_ends_were(const int *npcs,int n) {
    if(turn_end.calls!=n)return false;
    for(int k=0;k<n;++k)if(turn_end.npc[k]!=w.npc[npcs[k]])return false;
    return true;
}
static void reset_loop_counts(void) {
    loop_stops=loop_ends=turn_ends=turn_end_failures=loop_would_stop=absorbed_resumes=0;debug_bypass=0;
}
static void test_loop_rules(void) {
    static const struct { int state,action; bool down; int points; wl3_loop_next next; } rules[]={
        {7,3,false,2,WL3_LOOP_KEEPS_WAITING},{7,4,false,2,WL3_LOOP_GOES_ON},{7,0,true,2,WL3_LOOP_GOES_ON},
        {8,1,false,2,WL3_LOOP_KEEPS_WAITING},{8,3,false,0,WL3_LOOP_GOES_ON},{8,3,false,2,WL3_LOOP_GOES_ON_UNLESS_AI_HOLDS},
        {9,0,false,2,WL3_LOOP_KEEPS_WAITING},{9,2,false,0,WL3_LOOP_KEEPS_WAITING},{9,3,false,0,WL3_LOOP_GOES_ON},
        {9,4,false,1,WL3_LOOP_GOES_ON_UNLESS_AI_HOLDS},{9,3,false,INT_MIN,WL3_LOOP_GOES_ON_UNLESS_AI_HOLDS},
        {9,1,true,2,WL3_LOOP_GOES_ON},{10,2,false,2,WL3_LOOP_KEEPS_WAITING},{10,3,false,2,WL3_LOOP_GOES_ON},
        {11,0,false,2,WL3_LOOP_GOES_ON},{11,2,true,2,WL3_LOOP_GOES_ON},{12,0,false,2,WL3_LOOP_NO_START_IN_RANK},
        {13,4,true,2,WL3_LOOP_NO_START_IN_RANK},{14,-1,false,INT_MIN,WL3_LOOP_NO_START_IN_RANK},{15,3,false,2,WL3_LOOP_KEEPS_WAITING},
        {15,4,false,2,WL3_LOOP_GOES_ON},{15,1,true,2,WL3_LOOP_GOES_ON},{9,-1,false,2,WL3_LOOP_NEXT_UNKNOWN},
        {15,-1,false,2,WL3_LOOP_NEXT_UNKNOWN},{6,4,false,2,WL3_LOOP_NEXT_UNKNOWN},{16,4,true,2,WL3_LOOP_NEXT_UNKNOWN}};
    for(size_t i=0;i<WL3_COUNT(rules);++i)
        assert(wl3_combat_turn_loop_next(rules[i].state,rules[i].action,rules[i].down,rules[i].points)==rules[i].next);
    for(int state=0;state<=0x11;++state) {
        wl3_loop_waits waits=wl3_combat_turn_loop_waits(state);
        assert(waits==(state>=7 && state<=13?WL3_LOOP_WAITS_RANK_NPC:state==15?WL3_LOOP_WAITS_CURRENT_NPC:WL3_LOOP_WAITS_NONE));
        for(int in_combat=0;in_combat<2;++in_combat)for(int merging=0;merging<2;++merging) {
            bool walk=state>=7 && state<=15;
            assert(wl3_combat_turn_loop_ends(state,in_combat!=0,merging!=0)==(walk && !in_combat && !merging));
            assert(wl3_combat_turn_loop_absorbed(state,in_combat!=0,merging!=0)==(walk && !in_combat && merging));
        }
    }
    assert(LOOP_GROUP_END==0x10);
    puts("PASS combat_turnflow turn loop rules: per resume state, the NPC the walk waits on (rankNpc 7-13, none 14, "
         "currentNpc 15) and what the base game's walk does next, as MoveNext's cases 7-15 read; the stop applies to "
         "states 7-15 out of combat, a merge's absorbed fight is told apart, and the group-end state is the base game's 16");
}
static void test_turn_loop_after_fight_end(void) {
    static const mode modes[]={TWO_PLAYERS,THREE_NOT_IN_FORCE,THREE_PLAYERS,INACTIVE};
    static const int walked[]={0,1,2,3},waited_first[]={WAITED,0,1};
    unsigned ended=0;
    install_stubs();run_original=loop_model;memset(&phase_stub,0,sizeof(phase_stub));reset_loop_counts();
    for(size_t k=0;k<WL3_COUNT(modes);++k)
        for(int state=0;state<=0x11;++state)for(int in_combat=0;in_combat<2;++in_combat)for(int merging=0;merging<2;++merging) {
            bool walk=state>=7 && state<=15,stops=flow_active && !in_combat && !merging && walk,
                 absorbed=flow_active && !in_combat && merging && walk,more;
            int before;unsigned stops_before,ends_before,absorbed_before;
            set_mode(modes[k]);ended_fight(state);
            F(bool,w.zone,ZONE_IN_COMBAT)=in_combat!=0;F(bool,w.zone,ZONE_MERGING)=merging!=0;
            before=logs;stops_before=loop_stops;ends_before=loop_ends;absorbed_before=absorbed_resumes;
            more=resume();
            assert(seen.calls==1 && seen.self==w.coroutine && seen.method==METHOD && loop_state_seen==(stops?0x10:state));
            assert(more==!(loop_state_seen==0x10 && !in_combat));
            if(stops) {
                int owed=state==15?1:state<=11?WAITED+1:RANK_NPCS;
                assert(ended_through_group_end() && loop_stops==stops_before+1 && loop_ends==ends_before+1 && logs==before+2);
                assert(state==15?turn_end.calls==1 && turn_end.npc[0]==w.npc[SEQUENTIAL_NPC]
                      :turn_ends_were(state==7?waited_first:walked,owed));
                ++ended;
            } else {
                assert(F(bool,w.zone,ZONE_NPC_TURN) && turn_end.calls==0 && loop_stops==stops_before && loop_ends==ends_before);
                assert(logs==before+(absorbed?1:0) && absorbed_resumes==absorbed_before+(absorbed?1u:0u));
            }
        }
    assert(ended==3*9);
    install_stubs();
    puts("PASS combat_turnflow turn loop after the fight's end: with every NPC the walk reached Finished, a resume in the "
         "NPCs' turn (states 7-15) of a fight out of combat gives those NPCs their turn ends (the first pass's up to the "
         "one it waits on, that one first at state 7, a later pass's whole rank, the sequential currentNpc) and ends "
         "through the group-end state, "
         "with the NPCs' turn flag cleared and a stop and an end line, in every player count; a fight in combat, any "
         "other state and an inactive feature run the resume as it was, and the fight a merge absorbed too, with a line");
}
static void test_turn_loop_stop(void) {
    static const int first_three[]={0,1,2},waited_then_reached[]={WAITED,1},waited_then_rank[]={WAITED,0,1,3},
                     whole_rank[]={0,1,2,3};
    install_stubs();run_original=loop_model;set_mode(TWO_PLAYERS);reset_loop_counts();
    ended_fight(9);npc_is(1,3,false,false);npc_is(2,3,false,false);npc_is(3,0,false,false);
    {int before=logs;
     assert(resume() && held(9) && logs==before+1);
     assert(strstr(last_log,"stops in the NPCs' turn after its fight's end (state 9, round 3, waits on rankNpc, action state "
                            "3, base game: goes on to the next NPC's turn start unless the AI holds actions without a move)"));
     assert(resume() && held(9) && logs==before+1);
     npc_is(2,4,false,false);assert(resume() && held(9));
     npc_is(1,3,true,false);
     assert(!resume() && ended_through_group_end() && turn_ends_were(first_three,3) && turn_end.concurrent[0] && logs==before+2);
     assert(strstr(last_log,"ends after its fight's end (state 9, round 3): 3 turn ends given, 0 failed; 1 so far"));}
    ended_fight(7);npc_is(0,0,false,true);npc_is(2,3,false,true);
    assert(resume() && held(7));
    npc_is(2,4,false,true);
    assert(!resume() && ended_through_group_end() && turn_ends_were(waited_then_reached,2));
    ended_fight(7);npc_is(0,0,false,false);npc_is(2,3,false,true);npc_is(3,0,true,false);
    assert(resume() && held(7));
    npc_is(2,4,false,true);
    assert(!resume() && ended_through_group_end() && turn_ends_were(waited_then_rank,4));
    ended_fight(7);npc_is(0,0,false,false);npc_is(2,4,false,true);npc_is(3,0,false,false);
    assert(resume() && held(7));
    for(int state=12;state<=14;++state) {
        ended_fight(state);npc_is(3,3,false,false);npc_is(0,1,true,false);
        assert(resume() && held(state));
        if(state==14)assert(strstr(last_log,"(state 14, round 3, waits on no NPC, action state -1, base game: no start before the rank ends)"));
        if(state==12)assert(strstr(last_log,"(state 12, round 3, waits on rankNpc, action state 4, base game: no start before the rank ends)"));
        npc_is(3,4,false,false);
        assert(!resume() && ended_through_group_end() && turn_ends_were(whole_rank,4));
    }
    ended_fight(15);npc_is(SEQUENTIAL_NPC,3,false,false);
    assert(resume() && held(15) && strstr(last_log,"(state 15, round 3, waits on currentNpc, action state 3, base game: keeps waiting)"));
    npc_is(SEQUENTIAL_NPC,3,true,false);
    assert(!resume() && ended_through_group_end() && turn_end.calls==1 && turn_end.npc[0]==w.npc[SEQUENTIAL_NPC]);
    assert(!turn_end.concurrent[0]);
    ended_fight(15);npc_is(SEQUENTIAL_NPC,4,false,true);
    assert(!resume() && turn_end.calls==1 && turn_end.npc[0]==w.npc[SEQUENTIAL_NPC]);
    ended_fight(9);assert(!resume() && turn_end.calls==3 && turn_end.concurrent[0] && turn_end.concurrent[2]);
    ended_fight(9);npc_is(WAITED,2,true,false);npc_is(1,3,false,false);
    assert(resume() && held(9) && strstr(last_log,"(state 9, round 3, waits on rankNpc, action state 2, base game: goes on to "
                                                 "the next NPC's turn start)"));
    {static fake_list long_rank;static struct { unsigned char head[0x18]; size_t length; void *element[RANK_READ+2]; } long_items;
     ended_fight(12);long_rank.items=&long_items;long_rank.size=RANK_READ+2;long_items.length=RANK_READ+2;
     for(size_t k=0;k<RANK_READ+2;++k)long_items.element[k]=w.npc[k%RANK_NPCS];
     w.ranks.element[RANK]=&long_rank;
     assert(!resume() && ended_through_group_end() && turn_end.calls==(int)RANK_READ);}
    {static unsigned char other_loop[0x60];int before;
     ended_fight(9);npc_is(1,3,false,false);memcpy(other_loop,w.coroutine,sizeof(other_loop));before=logs;
     assert(resume() && held(9) && logs==before+1);
     memset(&seen,0,sizeof(seen));assert(run_detour(other_loop,METHOD) && seen.calls==0 && logs==before+2);
     assert(resume() && held(9) && logs==before+2);
     memset(&seen,0,sizeof(seen));assert(run_detour(other_loop,METHOD) && seen.calls==0 && logs==before+2);}
    ended_fight(15);F(void *,w.zone,ZONE_CURRENT_NPC)=NULL;
    assert(!resume() && ended_through_group_end() && turn_end.calls==0 && strstr(last_log,"0 turn ends given, 0 failed"));
    ended_fight(13);turn_end.fail_call=2;
    {unsigned failures=turn_end_failures,given=turn_ends;
     assert(!resume() && ended_through_group_end() && turn_end.calls==4 && turn_end_failures==failures+1 && turn_ends==given+3);
     assert(strstr(last_log,"3 turn ends given, 1 failed"));}
    ended_fight(9);npc_is(1,0,false,false);
    {int before=logs;for(int k=0;k<5;++k)assert(resume() && held(9));assert(logs==before+1);}
    F(int,w.coroutine,LOOP_STATE)=0;resume();F(int,w.coroutine,LOOP_STATE)=9;
    {int before=logs;assert(resume() && held(9) && logs==before+1);}
    install_stubs();
    puts("PASS combat_turnflow turn loop stop: no base step runs while an NPC that is owed a turn end stands short of "
         "Finished (one line per loop, however long it holds, two loops at once each once); then each NPC the base walk "
         "would end gets Mob.EndCombatTurn_Server with the branch's concurrentMovement: the first pass's concurrent NPCs "
         "up to the one it waits on, down or not; at state 7 the one that isn't concurrent first, and then the whole "
         "rank's concurrent NPCs at once, whatever their state, when no NPC after it stands; a later pass's whole rank "
         "(the first 64); the sequential currentNpc, concurrent or not; a down NPC it waits on reads as going on; a "
         "failed turn end is counted and the rest still run");
}
static void test_turn_loop_left_to_base(void) {
    install_stubs();run_original=loop_model;set_mode(TWO_PLAYERS);reset_loop_counts();
    debug_bypass=1;
    ended_fight(9);npc_is(2,3,false,false);F(int,w.npc[2],MOB_ACTION_POINTS)=0;
    {int before=logs;
     assert(resume() && seen.calls==1 && loop_state_seen==9 && F(bool,w.zone,ZONE_NPC_TURN) && turn_end.calls==0);
     assert(logs==before+1 && strstr(last_log,"combat_turnflow LOCAL TEST bypass: the turn loop of zone="));
     assert(strstr(last_log,"would have stopped in the NPCs' turn (state 9, round 3, waits on rankNpc, action state 3, base "
                            "game: goes on to the next NPC's turn start)"));
     assert(resume() && seen.calls==1 && logs==before+1 && loop_would_stop==1 && loop_stops==0);}
    F(int,w.coroutine,LOOP_STATE)=0;resume();F(int,w.coroutine,LOOP_STATE)=9;
    {int before=logs;assert(resume() && logs==before+1 && loop_would_stop==2);}
    debug_bypass=0;
    for(int ready=0;ready<2;++ready) {
        stop_ready=ready!=0;
        ended_fight(9);F(bool,w.zone,ZONE_MERGING)=true;npc_is(2,3,false,false);
        F(void *,w.npc[2],MOB_ZONE)=w.other_zone;F(bool,w.other_zone,ZONE_IN_COMBAT)=true;
        {int before=logs;unsigned absorbed=absorbed_resumes;
         assert(resume() && seen.calls==1 && loop_state_seen==9 && turn_end.calls==0 && F(bool,w.zone,ZONE_NPC_TURN));
         assert(logs==before+1 && strstr(last_log,"which a merge absorbed, resumes in the NPCs' turn out of combat (state 9, "
                                                  "round 3, waits on rankNpc, action state 3"));
         assert(strstr(last_log,"that NPC's zone: a fight in combat"));
         assert(resume() && logs==before+1 && absorbed_resumes==absorbed+1);}
    }
    assert(!strcmp(zone_of(w.npc[2],w.other_zone),"this one"));
    F(bool,w.other_zone,ZONE_IN_COMBAT)=false;assert(!strcmp(zone_of(w.npc[2],w.zone),"a fight out of combat"));
    F(void *,w.npc[2],MOB_ZONE)=NULL;assert(!strcmp(zone_of(w.npc[2],w.zone),"none") && !strcmp(zone_of(NULL,w.zone),"none"));
    stop_ready=false;ended_fight(9);npc_is(2,3,false,false);
    {int before=logs;assert(resume() && seen.calls==1 && loop_state_seen==9 && turn_end.calls==0 && logs==before);}
    stop_ready=true;
    ended_fight(9);F(void *,w.coroutine,LOOP_ZONE)=NULL;
    {world before_w=w;int before=logs;
     assert(resume() && seen.calls==1 && loop_state_seen==9 && turn_end.calls==0 && logs==before && !memcmp(&w,&before_w,sizeof(w)));}
    loop_stops=loop_ends=FIGHT_END_LINES-1;
    ended_fight(9);{int before=logs;assert(!resume() && logs==before+2);}
    ended_fight(9);
    {int before=logs;
     assert(!resume() && logs==before && loop_stops==FIGHT_END_LINES+1 && loop_ends==FIGHT_END_LINES+1 && turn_end.calls==3);}
    debug_bypass=1;loop_would_stop=FIGHT_END_LINES-1;
    ended_fight(9);{int before=logs;resume();assert(logs==before+1);}
    ended_fight(9);{int before=logs;resume();assert(logs==before && loop_would_stop==FIGHT_END_LINES+1);}
    debug_bypass=0;absorbed_resumes=FIGHT_END_LINES-1;
    ended_fight(9);F(bool,w.zone,ZONE_MERGING)=true;{int before=logs;resume();assert(logs==before+1);}
    ended_fight(9);F(bool,w.zone,ZONE_MERGING)=true;{int before=logs;resume();assert(logs==before && absorbed_resumes==FIGHT_END_LINES+1);}
    install_stubs();reset_loop_counts();
    puts("PASS combat_turnflow turn loop left to the base game: under the local-test bypass (a would-have-stopped line), "
         "in the fight a merge absorbed (a line with the waited NPC's zone; also with the stop unresolved), with the "
         "stop unresolved, and for a coroutine without its zone, the base step runs and nothing is changed; each line "
         "once per loop, a loop at state 0 counted afresh, and each kind's lines run out at its budget while its count "
         "goes on");
}
static void test_stop_fields(void) {
    static const char *const stop_fields[]={"activeNpcGroup","currentNpc","combatActionState","ignoresConcurrentMovement",
                                            "<currentRank>5__5","<i>5__9"};
    install_stubs();run_original=loop_model;set_mode(TWO_PLAYERS);reset_loop_counts();
    fields_resolve=end_turn_resolves=true;wrong_field=NULL;
    check_stop_fields();
    assert(stop_ready && fields_read==ALL_READS && end_turn_m==END_TURN_M);
    for(size_t i=0;i<WL3_COUNT(stop_fields);++i) {
        wrong_field=stop_fields[i];check_stop_fields();
        assert(!stop_ready && (fields_read&STOP_READS)!=STOP_READS && (fields_read&~STOP_READS)==(ALL_READS&~STOP_READS));
    }
    wrong_field="<rankNpc>5__10";check_stop_fields();assert(stop_ready && fields_read==(ALL_READS&~READ_RANK_NPC));
    ended_fight(9);npc_is(2,3,false,false);
    assert(resume() && strstr(last_log,"(state 9, round 3, waits on rankNpc, action state -1, base game: unknown)"));
    wrong_field="actionPoints";check_stop_fields();assert(stop_ready && fields_read==(ALL_READS&~READ_ACTION_POINTS));
    ended_fight(9);npc_is(2,3,false,false);F(int,w.npc[2],MOB_ACTION_POINTS)=0;
    assert(resume() && strstr(last_log,"action state 3, base game: goes on to the next NPC's turn start unless the AI holds"));
    wrong_field=NULL;end_turn_resolves=false;check_stop_fields();
    assert(!stop_ready && fields_read==ALL_READS && !end_turn_m);
    end_turn_resolves=true;fields_resolve=false;check_stop_fields();assert(!stop_ready && fields_read==0);
    fields_resolve=end_turn_resolves=false;fields_read=ALL_READS;stop_ready=true;end_turn_m=END_TURN_M;
    install_stubs();reset_loop_counts();
    puts("PASS combat_turnflow turn loop stop's fields: the dump's offsets and Mob.EndCombatTurn_Server resolve the stop; a "
         "walk field or the method that doesn't resolve leaves the loop to the base game, and a field read only for the lines prints -1, "
         "with the rest of combat_turnflow on");
}
static void test_loop_counters_and_bypass(void) {
    wl3_turnflow_counters c;
    loop_stops=1;loop_ends=2;turn_ends=3;turn_end_failures=4;loop_would_stop=5;absorbed_resumes=6;dropped_commands=7;
    wl3_combat_turnflow_read(&c);wl3_combat_turnflow_read(NULL);
    assert(c.stop_ready==1 && c.loop_stops==1 && c.loop_ends==2 && c.turn_ends==3 && c.turn_end_failures==4);
    assert(c.loop_would_stop==5 && c.absorbed_resumes==6 && c.dropped_commands==7);
    reset_loop_counts();dropped_commands=0;
    local_test=0;config.debug_hooks=1;assert(wl3_combat_turnflow_debug_bypass(1)==-1 && !debug_bypass);
    local_test=1;config.debug_hooks=0;assert(wl3_combat_turnflow_debug_bypass(1)==-1 && !debug_bypass);
    config.debug_hooks=1;
    assert(wl3_combat_turnflow_debug_bypass(1)==1 && debug_bypass && wl3_combat_turnflow_debug_bypass(-1)==1);
    assert(wl3_combat_turnflow_debug_bypass(0)==0 && !debug_bypass);
    local_test=0;config.debug_hooks=0;
    puts("PASS combat_turnflow fight-end counters and bypass: the getter copies each count; the bypass switches only in a "
         "local test with DebugHooks");
}

/* ---- combat_phase's answers come first ---------------------------------------------------------------------------- */
static void test_phase_seams(void) {
    shape s={232,1,GUESTS_PRESENT|LOCAL_IN_ORDER};
    install_stubs();set_mode(THREE_PLAYERS);
    build(&s);memset(&phase_stub,0,sizeof(phase_stub));phase_stub.handles=true;
    for(int answer=0;answer<2;++answer) {
        phase_stub.remote=answer;memset(&seen,0,sizeof(seen));
        assert(remote_detour(w.zone,METHOD)==(answer!=0) && seen.calls==0);
    }
    phase_stub.mob=w.mob[1];stub_mob=w.mob[2];memset(&seen,0,sizeof(seen));
    assert(current_detour(w.zone,METHOD)==w.mob[1] && same_call(-2));
    phase_stub.mob=NULL;memset(&seen,0,sizeof(seen));
    assert(current_detour(w.zone,METHOD)==NULL && same_call(-2));
    memset(&seen,0,sizeof(seen));memset(&handed,0,sizeof(handed));
    guest_cmd_detour(w.zone,1,METHOD);
    assert(phase_stub.ends==1 && phase_stub.end_faction==1 && !strcmp(phase_stub.end_source,"guest-cmd") && phase_stub.end==guest_cmd_original);
    host_cmd_detour(w.zone,0,METHOD);
    assert(phase_stub.ends==2 && phase_stub.end_faction==0 && !strcmp(phase_stub.end_source,"host-cmd") && phase_stub.end==host_cmd_original);
    downed_call(w.zone,232,METHOD);
    assert(phase_stub.ends==3 && phase_stub.end_faction==232 && phase_stub.end==(end_request_fn)wl3_rva(END_PLAYERS_TURN_RVA));
    assert(seen.calls==0 && handed.calls==0 && !F(bool,w.zone,ZONE_REQUESTED));
    s.bits&=~GUESTS_PRESENT;build(&s);memset(&seen,0,sizeof(seen));
    run_detour(w.coroutine,METHOD);
    assert(same_call(-2) && !seen.requested_at_call && phase_stub.turn_loops==1);
    memset(&phase_stub,0,sizeof(phase_stub));
    puts("PASS combat_turnflow phase seams: while combat_phase answers for a fight, IsRemotePlayersTurn returns its answer without the original, GetCurrentMob returns its character (or nobody) after the original ran, the End Turn commands and RemoveMobFromCombat_Server's request go to it with the end each would have run (nothing ends here, nothing reaches the turn log), and the turn loop runs without the absent-guest rule");
}

/* ---- the turn owner's standing (WIPE) on whole fights: the zone's PC lists, NPCs and order, and Game.pcs ---------- */
#define WIPE_REMOVAL 0x10be3cdu
#define WIPE_TURN_OR_SKIP 0x10be3deu
#define WIPE_ORIGINAL ((void *)(uintptr_t)0x5100)
enum { STANDING=0, DOWNED=1, DEAD=2, INCAPACITATED=3 };
typedef enum { PLAYS, SKIPPED, LEAVES_ORDER, BASE_GAME } owner_verdict;
typedef struct {
    unsigned char zone[0x200],elsewhere[0x200],game[0x100],mob[12][0x200];
    fake_list pcs,downed,incapacitated,npcs,order,game_pcs;
    fake_array pcs_items,downed_items,incapacitated_items,npcs_items,game_items;
    fake_int_array order_items;
    int mobs;
} fight;
static fight fx;
static int removals;
static void game_stub(FieldInfo *f,void *out){(void)f;*(void **)out=fx.game;}
static void remove_stub(void *zone,int faction,const MethodInfo *m){(void)zone;(void)faction;(void)m;++removals;}
static void attach(fake_list *l,fake_array *items,void *owner,size_t field){l->items=items;items->length=8;F(void *,owner,field)=l;}
static void push(fake_list *l,void *mob){((fake_array *)l->items)->element[l->size++]=mob;}
static void fight_reset(int current,const int *order,size_t order_count) {
    memset(&fx,0,sizeof(fx));
    attach(&fx.pcs,&fx.pcs_items,fx.zone,ZONE_PCS);attach(&fx.downed,&fx.downed_items,fx.zone,ZONE_DOWNED);
    attach(&fx.incapacitated,&fx.incapacitated_items,fx.zone,ZONE_INCAPACITATED);attach(&fx.npcs,&fx.npcs_items,fx.zone,ZONE_NPCS);
    attach(&fx.game_pcs,&fx.game_items,fx.game,GAME_PCS);
    fx.order.items=&fx.order_items;fx.order_items.length=8;F(void *,fx.zone,ZONE_ORDER)=&fx.order;
    for(size_t i=0;i<order_count;++i)fx.order_items.value[fx.order.size++]=order[i];
    F(int,fx.zone,ZONE_CURRENT)=current;F(int,fx.zone,ZONE_ROUND)=3;
    game_instance=(FieldInfo *)(uintptr_t)1;static_get=game_stub;
    turnflow_gate_original[WIPE]=WIPE_ORIGINAL;
    memset(&book,0,sizeof(book));memset(&removal,0,sizeof(removal));
    outside_lines=kept_lines=stayed_lines=declined_lines=absent_lines=0;logs=0;last_log[0]=0;removals=0;guests_present=true;
}
static void *new_mob(int faction,unsigned char state,void *combat_zone) {
    unsigned char *m=fx.mob[fx.mobs++];
    F(int,m,MOB_FACTION)=faction;F(unsigned char,m,MOB_STATE)=state;F(void *,m,MOB_ZONE)=combat_zone;
    return m;
}
/* A party member as the game keeps it: in Game.pcs, and in the zone list for its state while it is in this fight. */
static void *member(int faction,unsigned char state) {
    void *pc=new_mob(faction,state,fx.zone);
    push(&fx.game_pcs,pc);
    if(state==STANDING)push(&fx.pcs,pc);else if(state==DOWNED)push(&fx.downed,pc);else if(state==INCAPACITATED)push(&fx.incapacitated,pc);
    return pc;
}
static void *outside(int faction,unsigned char state){void *pc=new_mob(faction,state,fx.elsewhere);push(&fx.game_pcs,pc);return pc;}
static void *ally(int faction){void *npc=new_mob(faction,STANDING,fx.zone);push(&fx.npcs,npc);return npc;}
static owner_verdict judge_owner(void) {
    wl3_combat_frame frame;uintptr_t next;
    memset(&frame,0,sizeof(frame));frame.rbx=(uintptr_t)fx.zone;F(int,fx.zone,ZONE_ALLY_SWARM)=2;
    next=turnflow_dispatch(&frame,WIPE);
    if(next==(uintptr_t)WIPE_ORIGINAL){assert(F(int,fx.zone,ZONE_ALLY_SWARM)==2);return BASE_GAME;}
    assert(F(int,fx.zone,ZONE_ALLY_SWARM)==0);
    if(next==WIPE_REMOVAL){assert(frame.rbp==1 && frame.rsi==0);return LEAVES_ORDER;}
    assert(next==WIPE_TURN_OR_SKIP && frame.rbp==0);
    return frame.rsi?PLAYS:SKIPPED;
}
/* One player's only character in the fight is down while another of theirs stands outside it, the other player
 * standing in the fight. */
static const int two_player_order[]={0,1,NPC_FACTION};
static const int owners[]={WL3_FACTION_HOST,WL3_FACTION_GUEST_A};
#define SKIP_VERDICT "turn skipped unless kept"
#define REMOVAL_VERDICT "removal requested"
static int other_player(int owner){return owner==WL3_FACTION_HOST?WL3_FACTION_GUEST_A:WL3_FACTION_HOST;}
static void owner_turn(int owner) {
    fight_reset(owner,two_player_order,WL3_COUNT(two_player_order));
    member(other_player(owner),STANDING);ally(NPC_FACTION);
}
static void down_here_up_elsewhere(int owner,unsigned char state_here){owner_turn(owner);member(owner,state_here);outside(owner,STANDING);}
static void *out_of_combat(int faction,unsigned char state){void *pc=new_mob(faction,state,NULL);push(&fx.game_pcs,pc);return pc;}
/* combat_allyturn's removal redirect, with the base game's CallRpcRemoveFactionFromCombat recorded */
static void remove_faction(int faction){test_endpoint=(void *)remove_stub;remove_call(fx.zone,faction,METHOD);test_endpoint=NULL;}
static bool logged_outside(int faction,unsigned standing_outside,const char *verdict) {
    char who[48],count[48];size_t n;
    snprintf(who,sizeof(who),"combat_turnflow: faction %d",faction);
    snprintf(count,sizeof(count),"standing outside it: %u (",standing_outside);
    n=strlen(who);
    return !strncmp(last_log,who,n) && (last_log[n]==' ' || last_log[n]=='\'') && strstr(last_log,count) && strstr(last_log,verdict);
}
static void test_turn_owner(void) {
    static const mode modes[]={TWO_PLAYERS,THREE_NOT_IN_FORCE,THREE_PLAYERS};
    for(size_t k=0;k<WL3_COUNT(modes);++k)for(size_t o=0;o<WL3_COUNT(owners);++o) {
        int owner=owners[o];
        set_mode(modes[k]);
        /* skipped, the line naming the faction and how many of its characters stand outside the fight */
        down_here_up_elsewhere(owner,DOWNED);
        assert(judge_owner()==SKIPPED && logs==1 && logged_outside(owner,1,SKIP_VERDICT));
        down_here_up_elsewhere(owner,DOWNED);outside(owner,STANDING);
        assert(judge_owner()==SKIPPED && logs==1 && logged_outside(owner,2,SKIP_VERDICT));
        /* a character out of combat (no combat zone) stands outside the fight too */
        owner_turn(owner);member(owner,DOWNED);out_of_combat(owner,STANDING);
        assert(judge_owner()==SKIPPED && logs==1 && logged_outside(owner,1,SKIP_VERDICT));
        /* standing in the fight plays; all incapacitated here leaves the order; only dead here is skipped */
        down_here_up_elsewhere(owner,DOWNED);member(owner,STANDING);
        assert(judge_owner()==PLAYS && logs==0);
        down_here_up_elsewhere(owner,INCAPACITATED);
        assert(judge_owner()==LEAVES_ORDER && logs==1 && logged_outside(owner,1,REMOVAL_VERDICT));
        down_here_up_elsewhere(owner,INCAPACITATED);outside(owner,STANDING);
        assert(judge_owner()==LEAVES_ORDER && logs==1 && logged_outside(owner,2,REMOVAL_VERDICT));
        down_here_up_elsewhere(owner,DEAD);
        assert(judge_owner()==SKIPPED);
        /* nobody of the player in this fight at all: it leaves the order, whoever stands elsewhere */
        owner_turn(owner);outside(owner,STANDING);
        assert(judge_owner()==LEAVES_ORDER && logs==1 && logged_outside(owner,1,REMOVAL_VERDICT));
        /* only standing characters outside the fight are reported */
        owner_turn(owner);member(owner,DOWNED);outside(owner,DOWNED);out_of_combat(owner,DOWNED);
        assert(judge_owner()==SKIPPED && logs==0);
        /* the host's car in the fight keeps the host's turn only */
        down_here_up_elsewhere(owner,DOWNED);
        {void *car=member(WL3_FACTION_HOST,STANDING);F(void *,fx.zone,ZONE_CAR)=car;}
        assert(owner==WL3_FACTION_HOST?judge_owner()==PLAYS && logs==0:judge_owner()==SKIPPED && logs==1);
    }
    for(size_t k=0;k<WL3_COUNT(modes);++k) {
        set_mode(modes[k]);
        /* the party's car outside the fight counts for nothing */
        owner_turn(WL3_FACTION_HOST);member(WL3_FACTION_HOST,DOWNED);
        F(void *,fx.game,GAME_CAR)=outside(WL3_FACTION_HOST,STANDING);
        assert(judge_owner()==SKIPPED && logs==0);
        /* the host's destroyed car in the fight is no member: with the host's characters there incapacitated it leaves */
        owner_turn(WL3_FACTION_HOST);member(WL3_FACTION_HOST,INCAPACITATED);
        {void *car=member(WL3_FACTION_HOST,DEAD);F(void *,fx.zone,ZONE_CAR)=car;push(&fx.pcs,car);}
        assert(judge_owner()==LEAVES_ORDER);
        /* a guest who isn't connected counts as present in 2P (the base game ends the session when it leaves); in 3P its
         * turn is skipped */
        owner_turn(WL3_FACTION_GUEST_A);member(WL3_FACTION_GUEST_A,STANDING);guests_present=false;
        assert(judge_owner()==(modes[k]==THREE_PLAYERS?SKIPPED:PLAYS));
        /* its character standing outside the fight is reported only where the guest counts as present */
        down_here_up_elsewhere(WL3_FACTION_GUEST_A,DOWNED);guests_present=false;
        assert(judge_owner()==SKIPPED && logs==(modes[k]==THREE_PLAYERS?0:1));
        guests_present=true;
    }
    /* the base game's own loops while the feature is off */
    set_mode(INACTIVE);down_here_up_elsewhere(WL3_FACTION_HOST,DOWNED);
    assert(judge_owner()==BASE_GAME && logs==0);
    /* the standing-outside line is capped, with one notice after the last */
    set_mode(TWO_PLAYERS);down_here_up_elsewhere(WL3_FACTION_HOST,DOWNED);
    for(unsigned i=0;i<OUTSIDE_LINES+5;++i)assert(judge_owner()==SKIPPED);
    assert(logs==(int)OUTSIDE_LINES+1 && strstr(last_log,"the limit"));
    puts("PASS combat_turnflow WIPE in 2P, 3P (rules not in force) and 3P, for the host's turn and the guest's: a player's turn is judged from its characters in the fight; with everyone there down and one or two standing outside it (in another fight or out of combat) the turn is skipped and the line names the faction and that count, all incapacitated there or nobody there leaves the order, someone standing there plays, only standing characters outside count; the host's car in the fight keeps only the host's turn, the party's car outside counts for nothing; an absent guest plays no turn in 3P only; inactive = the base game's loops; the line is capped");
}
/* What follows a skipped or removed turn: combat_allyturn's real removal redirect and turn keeper on the same fight. */
static void test_turn_owner_then_allies(void) {
    static const mode modes[]={TWO_PLAYERS,THREE_PLAYERS};
    for(size_t k=0;k<WL3_COUNT(modes);++k)for(size_t o=0;o<WL3_COUNT(owners);++o) {
        int owner=owners[o];
        set_mode(modes[k]);
        /* with the player's turret standing: the skip reaches the turn keeper, which keeps the turn for the turret */
        down_here_up_elsewhere(owner,DOWNED);ally(owner);
        assert(judge_owner()==SKIPPED && take_ally_turn(fx.zone) && F(bool,fx.zone,ZONE_REQUESTED));
        /* incapacitated with the turret: the removal is not sent and the turn is kept */
        down_here_up_elsewhere(owner,INCAPACITATED);ally(owner);
        assert(judge_owner()==LEAVES_ORDER);
        remove_faction(owner);
        assert(removals==0 && take_ally_turn(fx.zone));
        /* no turret: the removal goes out and nothing keeps the turn */
        down_here_up_elsewhere(owner,INCAPACITATED);
        assert(judge_owner()==LEAVES_ORDER);
        remove_faction(owner);
        assert(removals==1 && !take_ally_turn(fx.zone) && !F(bool,fx.zone,ZONE_REQUESTED));
    }
    for(size_t k=0;k<WL3_COUNT(modes);++k) {
        set_mode(modes[k]);
        /* the guest's turn with its turret, but the guest isn't connected: skipped, and not kept (t71-turret-D12) */
        down_here_up_elsewhere(WL3_FACTION_GUEST_A,DOWNED);ally(WL3_FACTION_GUEST_A);guests_present=false;
        assert(judge_owner()==SKIPPED && !take_ally_turn(fx.zone) && strstr(last_log,"is not connected"));
        guests_present=true;
    }
    game_instance=NULL;static_get=NULL;
    puts("PASS combat_turnflow WIPE then combat_allyturn in 2P and 3P, for the host's turn and the guest's: a turn skipped with another of the player's characters standing outside the fight is kept for its standing turret, an incapacitated one stays in the order for it, without a turret the removal goes out, and an absent guest's turn isn't kept");
}

/* ---- gates: the base game's path marker, the page rules, a gate run from real code ------------------------------- */
static void test_base_path_marker(void) {
    wl3_combat_frame frame;
    memset(&frame,0,sizeof(frame));memset(base_path_lines,0,sizeof(base_path_lines));
    set_mode(THREE_PLAYERS);debugs=0;
    for(unsigned id=0;id<TURNFLOW_GATE_COUNT;++id){shape s={0,0,0};build(&s);frame.rbx=(uintptr_t)w.zone;frame.rsi=(uintptr_t)w.mob[0];turnflow_dispatch(&frame,id);}
    assert(debugs==0);
    set_mode(TWO_PLAYERS);
    for(unsigned i=0;i<BASE_PATH_LINES+5;++i)turnflow_dispatch(&frame,DEATH);
    assert(debugs==(int)BASE_PATH_LINES && strstr(last_debug,"gate DEATH ran the base game's code"));
    turnflow_dispatch(&frame,ADD);
    assert(debugs==(int)BASE_PATH_LINES+1 && strstr(last_debug,"gate ADD ran the base game's code"));
    puts("PASS combat_turnflow gates: the base game's path writes a debug line naming the gate, at most 20 per gate; the three-player path writes none");
}
static void test_gate_page_rules(void) {
    __declspec(align(4096)) static unsigned char spare[2*WL3_COMBAT_GATE_PAGE];
    static const unsigned char untouched[2*WL3_COMBAT_GATE_PAGE]={0};
    MEMORY_BASIC_INFORMATION info;
    assert(!wl3_combat_gates_make(spare+16,WL3_COMBAT_GATE_PAGE,1,turnflow_dispatch));
    assert(!wl3_combat_gates_make(spare,WL3_COMBAT_GATE_PAGE/2,1,turnflow_dispatch));
    assert(!wl3_combat_gates_make(spare,0,0,turnflow_dispatch));
    assert(!wl3_combat_gates_make(spare,WL3_COMBAT_GATE_PAGE,WL3_COMBAT_GATE_PAGE/WL3_COMBAT_GATE_BYTES+1,turnflow_dispatch));
    assert(!memcmp(spare,untouched,sizeof(spare)));
    assert(wl3_combat_gates_make(spare,sizeof(spare),3,turnflow_dispatch));
    assert(VirtualQuery(spare,&info,sizeof(info)) && info.Protect==PAGE_EXECUTE_READ && info.RegionSize>=sizeof(spare));
    assert(memcmp(spare,untouched,sizeof(spare)));
    puts("PASS combat gate builder: an unaligned page, a size that isn't a whole number of pages, no size, or more gates than fit are refused without a write; whole aligned pages are built and made execute-read");
}
static void emit_bytes(unsigned char **p,const void *s,size_t n){memcpy(*p,s,n);*p+=n;}
static void test_gate_page(void) {
    unsigned char *code=VirtualAlloc(NULL,4096,MEM_COMMIT|MEM_RESERVE,PAGE_READWRITE),*p;DWORD old;
    uint64_t state[4]={0},result;uintptr_t gate=(uintptr_t)(turnflow_gates+DEATH*WL3_COMBAT_GATE_BYTES);
    /* caller: sub rsp,28h; mov eax/edx/r8d/r9d,imm; mov r11,gate; call r11; add rsp,28h; ret */
    const unsigned char setup[]={0x48,0x83,0xec,0x28,0xb8,0x78,0x56,0x34,0x12,0xba,0x33,0x22,0x11,0,0x41,0xb8,0x44,0x33,0x22,0,0x41,0xb9,0x55,0x44,0x33,0};
    const unsigned char finish[]={0x41,0xff,0xd3,0x48,0x83,0xc4,0x28,0xc3};
    /* the original trampoline stand-in: store rax, rdx, r8, r9 at [rcx]; ret */
    const unsigned char snapshot[]={0x48,0x89,0x01,0x48,0x89,0x51,8,0x4c,0x89,0x41,16,0x4c,0x89,0x49,24,0xc3};
    /* the three-player continuation stand-in: mov eax,0D1h; ret */
    const unsigned char endpoint[]={0xb8,0xd1,0,0,0,0xc3};
    assert(code && make_turnflow_gates());
    p=code;emit_bytes(&p,setup,sizeof(setup));*p++=0x49;*p++=0xbb;emit_bytes(&p,&gate,8);emit_bytes(&p,finish,sizeof(finish));
    p=code+256;emit_bytes(&p,snapshot,sizeof(snapshot));
    p=code+512;emit_bytes(&p,endpoint,sizeof(endpoint));
    assert(VirtualProtect(code,4096,PAGE_EXECUTE_READ,&old) && FlushInstructionCache(GetCurrentProcess(),code,4096));
    turnflow_gate_original[DEATH]=code+256;
    set_mode(TWO_PLAYERS);result=((uint64_t (*)(uint64_t *))code)(state);
    assert(result==0x12345678 && state[0]==0x12345678 && state[1]==0x112233 && state[2]==0x223344 && state[3]==0x334455);
    set_mode(THREE_PLAYERS);test_endpoint=code+512;result=((uint64_t (*)(uint64_t *))code)(state);test_endpoint=NULL;
    assert((uint32_t)result==0xd1);
    assert(VirtualFree(code,0,MEM_RELEASE));
    puts("PASS combat_turnflow gate page: the DEATH gate entered from real code returns into the original trampoline with the caller's registers in 2P, and into the three-player continuation in 3P");
}

int main(void) {
    end_turn_m=END_TURN_M;
    test_pass_through();
    test_three_player_rules();
    test_end_requests();
    test_end_command_after_fight_end();
    test_end_command_patches();
    test_loop_rules();
    test_turn_loop_after_fight_end();
    test_turn_loop_stop();
    test_turn_loop_left_to_base();
    test_stop_fields();
    test_loop_counters_and_bypass();
    test_phase_seams();
    test_turn_owner();
    test_turn_owner_then_allies();
    test_base_path_marker();
    test_gate_page_rules();
    test_gate_page();
    return 0;
}
