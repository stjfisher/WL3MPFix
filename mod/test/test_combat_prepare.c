/* combat_prepare: the pure rules, and the real redirected calls and hooks driven in a model of the base game's turn end,
 * attack and move completions, Prepare, turn start and going down. The model follows the decompiled code:
 * Pc.EndCombatTurn_Server (flag for a character still acting, else Pc.TryActivatePrepareAbility), the Prepare's RPC
 * (the bank is min(bank + AP, 2), and the Prepare's own attack charges every AP left when it lands),
 * AIAction_Attack.Update and IsComplete, AIAction_Path.IsComplete, Pc.RemoveActionPoints (the other completions),
 * Pc.PlayLuckyAction, Mob.StartCombatTurn_Server, Mob.RpcStartCombatTurn and Pc.SetState_Unconscious; a character's
 * listed actions live in its active AI's action list (Mob.GetActiveAI; a rogue companion's isn't its combat AI), and the
 * active action is the list's last. On the host, a Prepare RPC sent before a turn start lands before that turn start's
 * own RPC. With the feature inactive the model loses the bank, fires the Prepare at a later turn's first move and
 * charges a late action in the new turn, as the base game does.
 * Usage: test_combat_prepare [GameAssembly.dll]: with the DLL, every site and the base-game code the fix relies on must
 * equal the image's bytes. No game code runs. */
#include "../src/features/combat_prepare.c"
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

static int errors,checks;
#define CHECK(x) do { ++checks; if(!(x)) {printf("FAIL combat_prepare %s: %s (line %d)\n",scenario,#x,__LINE__); ++errors;} } while(0)
static const char *scenario="";

/* ---- framework and bridge stubs ------------------------------------------------------------------------------- */
static int active=1,logs;
static char last_line[512],lines[8][512];
static uint32_t caller_rva;
int wl3_feature_active(const wl3_feature *f) {(void)f;return active;}
void wl3_log(const char *fmt,...) {
    va_list a;va_start(a,fmt);vsnprintf(last_line,sizeof(last_line),fmt,a);va_end(a);
    if(logs<8)memcpy(lines[logs],last_line,sizeof(last_line));
    ++logs;
}
DWORD wl3_rva_of(const void *address) {(void)address;return caller_rva;}

/* ---- fake game objects ------------------------------------------------------------------------------------------ */
#define MOB_ACTION_STATE 0x120u
#define MOB_NET 0x40u
#define MOB_COMBAT_AI 0x158u
#define ATTACK_INVALID 0x104u
typedef struct { unsigned char b[0x480]; } object;
typedef struct {
    object pc,ai,list,items,rogue_ai,rogue_list,rogue_items,actions[4],paths[3],ability,template,ability2,template2;
    bool rogue,in_cover;
} character;
static char pc_klass,cnpc_klass,npc_klass,zone_klass,attack_klass,path_klass,reload_klass,crouch_klass,interact_klass,
    ambush_klass,turn_klass;
static character c1,c2;
static object npc,zone,other_zone;
static bool host;
static int turn_ap,throws;
enum { ACTING=3, IDLE=2, READY=1, NOT_STARTED=0, MAX_PREPARED=2, CAPACITY=4 };

static Il2CppClass *fake_class_of(Il2CppObject *o) {return F(Il2CppClass *,o,0);}
static bool fake_assignable(Il2CppClass *to,Il2CppClass *from) {
    return to==from || (to==(Il2CppClass *)&pc_klass && from==(Il2CppClass *)&cnpc_klass);
}
int wl3_ui_invoke_checked(const MethodInfo *m,void *o,void **args,void **out) {
    (void)args;*out=m==netid_m && o?(unsigned char *)o+MOB_NET:NULL;return *out!=NULL;
}
void *wl3_ui_unbox(void *o) {return o;}

static character *of(void *pc) {return pc==&c1.pc?&c1:&c2;}
static object *ai_of(character *c) {return c->rogue?&c->rogue_ai:&c->ai;}
static object *list_of(character *c) {return F(object *,ai_of(c),AI_ACTIONS);}
static int listed_count(character *c) {return F(int,list_of(c),LIST_SIZE);}
static object *listed_at(character *c,int i) {return F(object *,F(object *,list_of(c),LIST_ITEMS),ARRAY_FIRST+(size_t)i*8);}
static object *listed(character *c,char *klass) {
    for(int i=0;i<listed_count(c);++i)if(F(char *,listed_at(c,i),0)==klass)return listed_at(c,i);
    return NULL;
}
static object *active_attack(character *c) {
    for(int i=listed_count(c)-1;i>=0;--i)if(F(char *,listed_at(c,i),0)==&attack_klass)return listed_at(c,i);
    return NULL;
}
static object *list_action(character *c,char *klass) {
    object *a=NULL;
    for(int i=0;i<4 && !a;++i)if(!F(char *,&c->actions[i],0))a=&c->actions[i];
    memset(a,0,sizeof(*a));F(char *,a,0)=klass;
    F(object *,F(object *,list_of(c),LIST_ITEMS),ARRAY_FIRST+(size_t)listed_count(c)*8)=a;++F(int,list_of(c),LIST_SIZE);
    return a;
}
static void unlist(character *c,object *a) {
    int n=listed_count(c),i=0;
    while(i<n && listed_at(c,i)!=a)++i;
    for(;i+1<n;++i)F(object *,F(object *,list_of(c),LIST_ITEMS),ARRAY_FIRST+(size_t)i*8)=listed_at(c,i+1);
    F(int,list_of(c),LIST_SIZE)=n-1;F(char *,a,0)=NULL;
}

/* ---- the base game's methods the feature calls ------------------------------------------------------------------ */
static struct { object *pc; int ap; } wire[8];
static int sent;
static struct {
    int removes,remove_ap,creates,actives,active_ais,tries,lucky,unconscious;
    void *remove_pc,*create_mob,*active_ai,*unconscious_pc,*lucky_pc;
    const MethodInfo *remove_m,*create_m,*active_m,*active_ai_m,*unconscious_m,*lucky_m; bool unconscious_server;
} base;
static char ap_event;

static void mob_remove_ap(object *mob,int ap) {int left=F(int,mob,MOB_AP)-ap;F(int,mob,MOB_AP)=left>0?left:0;}
static void fake_remove_no_check(void *pc,int ap,const MethodInfo *m) {
    ++base.removes;base.remove_pc=pc;base.remove_ap=ap;base.remove_m=m;mob_remove_ap(pc,ap);
}
static void fake_try_prepare(void *pc,const MethodInfo *m) {
    (void)m;++base.tries;F(bool,pc,PC_PREPARE_PENDING)=false;
    if(F(int,pc,MOB_AP)<=0)return;
    wire[sent].pc=pc;wire[sent++].ap=F(int,pc,MOB_AP);
}
static void *fake_create(void *mob,const MethodInfo *m) {++base.creates;base.create_mob=mob;base.create_m=m;return &ap_event;}
static void *fake_active_action(void *ai,const MethodInfo *m) {
    object *list=F(object *,ai,AI_ACTIONS);
    int n=F(int,list,LIST_SIZE);
    ++base.actives;base.active_ai=ai;base.active_m=m;
    return n?F(object *,F(object *,list,LIST_ITEMS),ARRAY_FIRST+(size_t)(n-1)*8):NULL;
}
typedef struct { void *code; } fake_method;
static void *fake_active_ai(void *mob,const MethodInfo *m) {
    ++base.active_ais;base.active_ai_m=m;
    return mob==&c1.pc || mob==&c2.pc?ai_of(of(mob)):F(void *,mob,MOB_COMBAT_AI);
}
static fake_method m_active_ai={(void *)fake_active_ai},m_active_ai_override={(void *)fake_active_ai};
static const MethodInfo *fake_virtual_of(void *o,const MethodInfo *m) {
    return o && m==(const MethodInfo *)&m_active_ai?(const MethodInfo *)&m_active_ai_override:NULL;
}
static bool fake_is_server(const MethodInfo *m) {(void)m;return host;}
static void fake_lucky(void *pc,const MethodInfo *m) {++base.lucky;base.lucky_pc=pc;base.lucky_m=m;}
/* Mob.SetState_Unconscious deactivates the AI, which shuts its actions down without their charges. */
static void fake_unconscious(void *pc,bool server,const MethodInfo *m) {
    character *c=of(pc);
    ++base.unconscious;base.unconscious_pc=pc;base.unconscious_server=server;base.unconscious_m=m;
    F(int,pc,MOB_ACTION_STATE)=IDLE;F(int,pc,MOB_AP)=3;
    while(listed_count(c))unlist(c,listed_at(c,0));
}
void *wl3_rva(DWORD rva) {
    return rva==REMOVE_NO_CHECK_RVA?(void *)fake_remove_no_check:rva==AP_EVENT_CREATE_RVA?(void *)fake_create:
           rva==GET_ACTIVE_ACTION_RVA?(void *)fake_active_action:NULL;
}

/* ---- the game flow -------------------------------------------------------------------------------------------- */
static object *order_attack(character *c,int cost) {
    object *a=list_action(c,&attack_klass);
    F(int,a,ATTACK_AP)=cost;F(int,&c->pc,MOB_ACTION_STATE)=ACTING;
    return a;
}
static object *order_move(character *c,int cost) {
    object *a=list_action(c,&path_klass),*path=&c->paths[0];
    F(void *,a,PATH_COMBAT_PATH)=path;F(int,path,COMBAT_PATH_COST)=cost;F(int,&c->pc,MOB_ACTION_STATE)=ACTING;
    return a;
}
/* AIAction_Attack.Update's first shot: an end-of-turn ability's effects are indexed by actionPoints - 1. */
static void attack_starts(character *c) {
    object *a=active_attack(c);
    void *ability;
    if(!a || F(bool,a,ATTACK_STARTED))return;
    ability=F(void *,a,ATTACK_ABILITY);
    if(ability && F(bool,F(void *,ability,ABILITY_TEMPLATE),TEMPLATE_ENDS_TURN) && F(int,a,ATTACK_AP)<=0)++throws;
    F(bool,a,ATTACK_STARTED)=true;
}
static void finish_attack(character *c) {
    object *a=active_attack(c);
    bool lucky,invalid;int cost;
    if(!a)return;
    attack_starts(c);
    lucky=F(bool,a,ACTION_LUCKY);invalid=F(bool,a,ATTACK_INVALID);cost=F(int,a,ATTACK_AP);
    if(lucky && !invalid){caller_rva=0xEB15B9u;lucky_detour(&c->pc,NULL);}
    else if(!invalid)attack_charge(&c->pc,cost,NULL);
    unlist(c,a);
}
static void pc_remove_ap(object *pc,int ap) {mob_remove_ap(pc,ap);if(F(bool,pc,PC_PREPARE_PENDING))fake_try_prepare(pc,NULL);}
static void finish_move(character *c) {
    object *a=listed(c,&path_klass);
    int cost=F(int,F(void *,a,PATH_COMBAT_PATH),COMBAT_PATH_COST);
    unlist(c,a);pc_remove_ap(&c->pc,cost);
}
static void move(character *c,int cost) {pc_remove_ap(&c->pc,cost);}
/* A Prepare RPC lands: CommandAbilityAttack banks the AP (endsTurn and carryOverEndTurnAP set) and lists the Prepare as
 * an attack whose charge is every AP left. */
static void clear_actions(character *c) {
    while(listed_count(c)) {
        object *a=listed_at(c,0);
        if(F(char *,a,0)==&path_klass)pc_remove_ap(&c->pc,F(int,F(void *,a,PATH_COMBAT_PATH),COMBAT_PATH_COST));
        unlist(c,a);
    }
}
static void prepare_lands(int i) {
    character *c=of(wire[i].pc);
    int bank;
    object *a;
    if(F(int,&c->pc,MOB_ACTION_STATE)==ACTING && listed_count(c) && F(char *,listed_at(c,listed_count(c)-1),0)==&attack_klass)return;
    clear_actions(c);
    if(c->in_cover)list_action(c,&turn_klass);
    bank=F(int,&c->pc,MOB_PREPARED)+F(int,&c->pc,MOB_AP);
    a=order_attack(c,F(int,&c->pc,MOB_AP));
    F(int,&c->pc,MOB_PREPARED)=bank<MAX_PREPARED?bank:MAX_PREPARED;
    F(void *,a,ATTACK_ABILITY)=&c->ability;F(void *,&c->ability,ABILITY_TEMPLATE)=&c->template;
    F(bool,&c->template,TEMPLATE_ENDS_TURN)=true;
}
static void prepare_lands_on(character *c,int cost) {
    object *a=order_attack(c,cost);
    F(void *,a,ATTACK_ABILITY)=&c->ability;F(void *,&c->ability,ABILITY_TEMPLATE)=&c->template;
    F(bool,&c->template,TEMPLATE_ENDS_TURN)=true;
}
static void prepares_land(void) {
    int n=sent;sent=0;
    for(int i=0;i<n;++i){prepare_lands(i);finish_attack(of(wire[i].pc));}
}
static void end_turn(void) {
    object *pcs[]={&c1.pc,&c2.pc};
    for(int i=0;i<2;++i) {
        if(F(int,pcs[i],MOB_ACTION_STATE)==ACTING)F(bool,pcs[i],PC_PREPARE_PENDING)=true;
        else fake_try_prepare(pcs[i],NULL);
    }
    for(int i=0;i<2;++i)F(int,pcs[i],MOB_ACTION_STATE)=NOT_STARTED;
}
static void start_turn_server(object *mob) {
    int bank=F(int,mob,MOB_PREPARED);
    F(int,mob,MOB_AP)=turn_ap+(bank<MAX_PREPARED?bank:MAX_PREPARED);F(int,mob,MOB_PREPARED)=0;
    F(int,mob,MOB_ACTION_STATE)=NOT_STARTED;
    CHECK(turn_start_event(mob,NULL)==&ap_event);
}
static void rpc_start_turn(character *c,int supplied) {
    if(!host)F(int,&c->pc,MOB_AP)=supplied;
    F(int,&c->pc,MOB_ACTION_STATE)=rpc_turn_active_action(ai_of(c),NULL)?ACTING:READY;
}
static void next_turn_landing(bool prepares_land_between) {
    F(int,&zone,ZONE_CURRENT)=1;F(int,&zone,ZONE_ROUND)+=1;
    start_turn_server(&c1.pc);start_turn_server(&c2.pc);
    if(prepares_land_between){int n=sent;sent=0;for(int i=0;i<n;++i)prepare_lands(i);}
    rpc_start_turn(&c1,0);rpc_start_turn(&c2,0);
}
static void next_turn(void) {next_turn_landing(false);}
static void go_down(character *c) {unconscious_detour(&c->pc,true,NULL);}

static void setup(character *c,char *klass,uint32_t net,int ap) {
    memset(c,0,sizeof(*c));
    F(void *,&c->pc,0)=klass;F(uint32_t,&c->pc,MOB_NET)=net;F(int,&c->pc,MOB_FACTION)=1;F(void *,&c->pc,MOB_ZONE)=&zone;
    F(int,&c->pc,MOB_AP)=ap;F(int,&c->pc,MOB_ACTION_STATE)=IDLE;
    F(void *,&c->pc,MOB_COMBAT_AI)=&c->ai;F(void *,&c->ai,AI_MOB)=&c->pc;F(void *,&c->ai,AI_ACTIONS)=&c->list;
    F(void *,&c->list,LIST_ITEMS)=&c->items;F(size_t,&c->items,ARRAY_LENGTH)=CAPACITY;
    F(void *,&c->rogue_ai,AI_MOB)=&c->pc;F(void *,&c->rogue_ai,AI_ACTIONS)=&c->rogue_list;
    F(void *,&c->rogue_list,LIST_ITEMS)=&c->rogue_items;F(size_t,&c->rogue_items,ARRAY_LENGTH)=CAPACITY;
}
static void new_fight(int ap1,int ap2) {
    setup(&c1,&pc_klass,101,ap1);setup(&c2,&cnpc_klass,102,ap2);
    memset(&npc,0,sizeof(npc));memset(&zone,0,sizeof(zone));memset(&other_zone,0,sizeof(other_zone));
    memset(&base,0,sizeof(base));memset(&at_charge,0,sizeof(at_charge));
    sent=0;logs=0;lines_written=0;last_line[0]=0;throws=0;caller_rva=0;
    F(void *,&npc,0)=&npc_klass;F(int,&npc,MOB_FACTION)=5;F(void *,&zone,0)=&zone_klass;F(void *,&other_zone,0)=&zone_klass;
    F(int,&zone,ZONE_ROUND)=3;F(int,&zone,ZONE_CURRENT)=1;
    host=true;active=1;turn_ap=6;
    pc_class=(Il2CppClass *)&pc_klass;attack_class=(Il2CppClass *)&attack_klass;path_class=(Il2CppClass *)&path_klass;
    reload_class=(Il2CppClass *)&reload_klass;crouch_class=(Il2CppClass *)&crouch_klass;
    interact_class=(Il2CppClass *)&interact_klass;class_of=fake_class_of;assignable=fake_assignable;
    is_server=fake_is_server;try_prepare=fake_try_prepare;unconscious_original=fake_unconscious;lucky_original=fake_lucky;
    server_m=(const MethodInfo *)(uintptr_t)0x51;try_prepare_m=(const MethodInfo *)(uintptr_t)0x52;
    netid_m=(const MethodInfo *)(uintptr_t)0x53;active_m=(const MethodInfo *)(uintptr_t)0x54;
    active_ai_m=(const MethodInfo *)&m_active_ai;virtual_of=fake_virtual_of;
}
static bool logged(const char *a,const char *b) {return strstr(last_line,a) && (!b || strstr(last_line,b));}
static bool line_has(int i,const char *a,const char *b) {return i<logs && i<8 && strstr(lines[i],a) && (!b || strstr(lines[i],b));}

/* ---- the pure rules ---------------------------------------------------------------------------------------------- */
static void test_rules(void) {
    static const uint32_t completions[]={0xEB15B9u,0xEB35BAu,0xEB48FFu,0xEB6D61u,0xEB893Bu,0xEB8C9Du,0xEB9C17u};
    wl3_late_action a={WL3_LATE_ATTACK,false,4,true,true};
    scenario="rules";
    CHECK(wl3_prepare_at_attack_charge(true,true,1)==WL3_PREPARE_FIRE);
    CHECK(wl3_prepare_at_attack_charge(true,true,0)==WL3_PREPARE_NOTHING_LEFT && wl3_prepare_at_attack_charge(true,true,-1)==WL3_PREPARE_NOTHING_LEFT);
    CHECK(wl3_prepare_at_attack_charge(true,false,4)==WL3_PREPARE_KEEP && wl3_prepare_at_attack_charge(false,true,4)==WL3_PREPARE_KEEP);
    CHECK(wl3_prepare_net_clears(true,true) && !wl3_prepare_net_clears(true,false) && !wl3_prepare_net_clears(false,true));
    for(size_t i=0;i<WL3_COUNT(completions);++i)CHECK(wl3_prepare_lucky_completion(completions[i]));
    CHECK(!wl3_prepare_lucky_completion(0x7F0082u) && !wl3_prepare_lucky_completion(0) && !wl3_prepare_lucky_completion(0xEB15B8u));
    CHECK(wl3_prepare_late_verdict(&a)==WL3_LATE_CANCEL);
    a.started=false;CHECK(wl3_prepare_late_verdict(&a)==WL3_LATE_CANCEL_AT_CHARGE);
    a.ends_turn=false;CHECK(wl3_prepare_late_verdict(&a)==WL3_LATE_CANCEL);
    a.charge=0;CHECK(wl3_prepare_late_verdict(&a)==WL3_LATE_LEAVE);
    a.charge=2;a.lucky=true;CHECK(wl3_prepare_late_verdict(&a)==WL3_LATE_LEAVE);
    a.lucky=false;a.kind=WL3_LATE_PATH;a.started=false;a.ends_turn=true;CHECK(wl3_prepare_late_verdict(&a)==WL3_LATE_CANCEL);
    a.charge=0;CHECK(wl3_prepare_late_verdict(&a)==WL3_LATE_LEAVE);
    a.kind=WL3_LATE_COMPUTED;CHECK(wl3_prepare_late_verdict(&a)==WL3_LATE_UNCOVERED);
    a.lucky=true;CHECK(wl3_prepare_late_verdict(&a)==WL3_LATE_LEAVE);
    a.lucky=false;a.kind=WL3_LATE_NO_CHARGE;a.charge=3;CHECK(wl3_prepare_late_verdict(&a)==WL3_LATE_LEAVE);
    {
        wl3_prepare_book b={0};
        CHECK(!wl3_prepare_book_has(&b,7) && !wl3_prepare_book_take(&b,(wl3_prepare_entry){7,0,0}) && !wl3_prepare_book_has(&b,0));
        CHECK(wl3_prepare_book_add(&b,(wl3_prepare_entry){7,5,1}) && !wl3_prepare_book_add(&b,(wl3_prepare_entry){7,5,2}));
        CHECK(wl3_prepare_book_add(&b,(wl3_prepare_entry){7,9,1}));
        CHECK(!wl3_prepare_book_take(&b,(wl3_prepare_entry){7,5,1}) && wl3_prepare_book_take(&b,(wl3_prepare_entry){7,5,2}));
        CHECK(!wl3_prepare_book_take(&b,(wl3_prepare_entry){7,5,2}) && !wl3_prepare_book_take(&b,(wl3_prepare_entry){7,8,1}));
        CHECK(wl3_prepare_book_take(&b,(wl3_prepare_entry){7,9,1}) && !wl3_prepare_book_has(&b,7));
        wl3_prepare_book_add(&b,(wl3_prepare_entry){7,1,1});wl3_prepare_book_add(&b,(wl3_prepare_entry){7,2,1});
        wl3_prepare_book_add(&b,(wl3_prepare_entry){8,1,1});wl3_prepare_book_drop(&b,7);wl3_prepare_book_drop(&b,0);
        CHECK(!wl3_prepare_book_has(&b,7) && wl3_prepare_book_has(&b,8) && !wl3_prepare_book_take(&b,(wl3_prepare_entry){0,0,0}));
        memset(&b,0,sizeof(b));
        for(uintptr_t pc=1;pc<=WL3_PREPARE_SLOTS+1;++pc)wl3_prepare_book_add(&b,(wl3_prepare_entry){pc,1,1});
        CHECK(!wl3_prepare_book_has(&b,1) && wl3_prepare_book_has(&b,2) && wl3_prepare_book_has(&b,WL3_PREPARE_SLOTS+1));
    }
    CHECK(wl3_log_cap_admit(0,5)==WL3_LOG_CAP_WRITE && wl3_log_cap_admit(3,5)==WL3_LOG_CAP_WRITE);
    CHECK(wl3_log_cap_admit(4,5)==WL3_LOG_CAP_WRITE_LAST && wl3_log_cap_admit(5,5)==WL3_LOG_CAP_DROP && wl3_log_cap_admit(9,5)==WL3_LOG_CAP_DROP);
    printf("PASS combat_prepare rules: a charge fires a pending Prepare on the server while AP are left, else it is "
           "dropped; the net clears a pending one on the server; only the seven lucky completions fire it; a late attack's "
           "or move's charge is cancelled unless lucky or already spent, an end-of-turn ability's not started yet at its "
           "completion, and a reload, crouch or interaction can't be; the book and the line cap\n");
}

/* ---- the completion paths ----------------------------------------------------------------------------------------- */
static void attack_running_at_end_turn(int is_active) {
    new_fight(6,6);active=is_active;order_attack(&c1,2);end_turn();prepares_land();
}
static void test_attack_finishing_after_the_turn_end(void) {
    scenario="an attack still running at End Turn";
    attack_running_at_end_turn(1);
    CHECK(F(int,&c2.pc,MOB_PREPARED)==MAX_PREPARED && F(bool,&c1.pc,PC_PREPARE_PENDING) && !logs);
    finish_attack(&c1);
    CHECK(logs==1 && logged("net=101 faction=1 finished an attack after its turn ended: its end-of-turn Prepare fires now","ap=4 prepared=0 round=3 turn=1"));
    CHECK(sent==1 && wire[0].pc==&c1.pc && wire[0].ap==4 && !F(bool,&c1.pc,PC_PREPARE_PENDING));
    prepares_land();
    CHECK(F(int,&c1.pc,MOB_PREPARED)==MAX_PREPARED && F(int,&c1.pc,MOB_AP)==0 && logs==1);
    next_turn();
    CHECK(F(int,&c1.pc,MOB_AP)==turn_ap+MAX_PREPARED && F(int,&c2.pc,MOB_AP)==turn_ap+MAX_PREPARED && logs==1);
    move(&c1,1);
    CHECK(!sent && F(int,&c1.pc,MOB_AP)==turn_ap+MAX_PREPARED-1 && base.tries==2 && !throws);

    scenario="an attack still running at End Turn, base game (inactive)";
    attack_running_at_end_turn(0);
    finish_attack(&c1);
    CHECK(!sent && F(bool,&c1.pc,PC_PREPARE_PENDING) && F(int,&c1.pc,MOB_AP)==4 && !logs);
    next_turn();
    CHECK(F(int,&c1.pc,MOB_AP)==turn_ap && F(int,&c2.pc,MOB_AP)==turn_ap+MAX_PREPARED);
    move(&c1,1);
    CHECK(sent==1 && wire[0].pc==&c1.pc && wire[0].ap==turn_ap-1);
    prepares_land();
    CHECK(F(int,&c1.pc,MOB_AP)==0);
    printf("PASS combat_prepare an attack still running at End Turn: when it finishes, the character's Prepare fires with "
           "the AP the attack left, which it starts its next turn with, and its first move then fires nothing; the base "
           "game (inactive) loses that bank and fires the Prepare at that move, spending the turn's AP\n");
}
static void test_nothing_left(void) {
    scenario="an attack that spends the last AP after End Turn";
    new_fight(2,6);order_attack(&c1,2);end_turn();prepares_land();
    finish_attack(&c1);
    CHECK(logs==1 && logged("net=101 faction=1 finished an attack after its turn ended with no AP left: its end-of-turn Prepare is dropped","ap=0"));
    CHECK(!sent && !F(bool,&c1.pc,PC_PREPARE_PENDING) && base.tries==2);
    next_turn();move(&c1,1);
    CHECK(F(int,&c1.pc,MOB_AP)==turn_ap-1 && !sent && logs==1);
    printf("PASS combat_prepare an attack that spends the last AP after End Turn: nothing is banked or sent, the flag is "
           "cleared (as Pc.TryActivatePrepareAbility does), and the line says so\n");
}
static void test_in_turn_attack(void) {
    scenario="an attack that finishes before End Turn";
    new_fight(6,6);order_attack(&c1,2);finish_attack(&c1);
    CHECK(base.removes==1 && F(int,&c1.pc,MOB_AP)==4 && !sent && !base.tries && !logs);
    F(int,&c1.pc,MOB_ACTION_STATE)=IDLE;end_turn();
    CHECK(sent==2 && wire[0].pc==&c1.pc && wire[0].ap==4 && !logs);
    prepares_land();next_turn();
    CHECK(F(int,&c1.pc,MOB_AP)==turn_ap+MAX_PREPARED && !logs);
    printf("PASS combat_prepare an attack that finishes before End Turn: only its charge, and the Prepare fires at End "
           "Turn as in the base game; the Prepare's own attack goes through the same charge and fires nothing more\n");
}
static void test_moves_keep_the_base_path(void) {
    scenario="a move still running at End Turn";
    new_fight(6,6);order_move(&c1,1);end_turn();prepares_land();
    finish_move(&c1);
    CHECK(sent==1 && wire[0].pc==&c1.pc && wire[0].ap==5 && !logs);
    prepares_land();next_turn();
    CHECK(F(int,&c1.pc,MOB_AP)==turn_ap+MAX_PREPARED && !logs);
    printf("PASS combat_prepare a move still running at End Turn: Pc.RemoveActionPoints fires the Prepare at its "
           "completion as in the base game, and the next turn start finds nothing to settle\n");
}
static void test_lucky_completions(void) {
    scenario="a lucky attack finishing after End Turn";
    attack_running_at_end_turn(1);F(bool,listed(&c1,&attack_klass),ACTION_LUCKY)=true;
    finish_attack(&c1);
    CHECK(base.lucky==1 && base.lucky_pc==&c1.pc && F(int,&c1.pc,MOB_AP)==6 && sent==1 && wire[0].ap==6);
    CHECK(logs==1 && logged("net=101 faction=1 finished a lucky action after its turn ended: its end-of-turn Prepare fires now","ap=6"));
    prepares_land();next_turn();
    CHECK(F(int,&c1.pc,MOB_AP)==turn_ap+MAX_PREPARED && logs==1);

    scenario="lucky AP at a turn start with a Prepare still pending";
    new_fight(6,6);F(bool,&c1.pc,PC_PREPARE_PENDING)=true;caller_rva=0x7F0082u;
    lucky_detour(&c1.pc,NULL);
    CHECK(base.lucky==1 && !sent && !logs && F(bool,&c1.pc,PC_PREPARE_PENDING));
    start_turn_server(&c1.pc);
    CHECK(!F(bool,&c1.pc,PC_PREPARE_PENDING) && !sent && logs==1 && logged("starts a turn with its last turn's end-of-turn Prepare still pending",NULL));

    scenario="an invalid attack finishing after End Turn";
    attack_running_at_end_turn(1);F(bool,listed(&c1,&attack_klass),ATTACK_INVALID)=true;
    finish_attack(&c1);
    CHECK(F(bool,&c1.pc,PC_PREPARE_PENDING) && !sent && !logs);
    next_turn();
    CHECK(logs==1 && logged("net=101 faction=1 starts a turn with its last turn's end-of-turn Prepare still pending: cleared without firing","ap=6"));
    CHECK(!F(bool,&c1.pc,PC_PREPARE_PENDING) && F(int,&c1.pc,MOB_AP)==turn_ap && base.creates==2 && base.create_mob==&c2.pc);
    move(&c1,1);
    CHECK(!sent && F(int,&c1.pc,MOB_AP)==turn_ap-1);
    printf("PASS combat_prepare a lucky attack finishing after End Turn fires the Prepare with every AP (it charges none), "
           "but Pc.GetLuckyActionPoints' call at a turn start doesn't; an invalid one charges nothing and leaves the Prepare "
           "to the next turn start's net\n");
}

/* ---- actions from before a turn start --------------------------------------------------------------------------- */
static void test_attack_outlasting_the_turn(void) {
    scenario="an attack still running at the next turn start";
    attack_running_at_end_turn(1);next_turn();
    CHECK(logs==2 && line_has(0,"starts a turn with its last turn's end-of-turn Prepare still pending","net=101"));
    CHECK(line_has(1,"net=101 faction=1 still has an attack from before its turn start: its 2 AP charge is cancelled","ap=6"));
    CHECK(!F(bool,&c1.pc,PC_PREPARE_PENDING) && F(int,&c1.pc,MOB_ACTION_STATE)==ACTING);
    finish_attack(&c1);
    CHECK(!sent && F(int,&c1.pc,MOB_AP)==turn_ap && logs==2);

    scenario="an attack still running at the next turn start, base game (inactive)";
    attack_running_at_end_turn(0);next_turn();finish_attack(&c1);
    CHECK(F(int,&c1.pc,MOB_AP)==turn_ap-2 && !logs);
    printf("PASS combat_prepare an attack that outlasts the other factions' turns: the turn start clears its Prepare and "
           "cancels its charge, so the character keeps its whole turn; the base game (inactive) charges it there\n");
}
static void prepare_fired_late(void) {attack_running_at_end_turn(1);finish_attack(&c1);CHECK(sent==1);}
static void test_late_prepare(void) {
    scenario="a late Prepare running at the next turn start";
    prepare_fired_late();prepare_lands(0);sent=0;attack_starts(&c1);
    next_turn();
    CHECK(logs==2 && logged("net=101 faction=1 still has an end-of-turn ability from before its turn start: its 4 AP charge is cancelled","ap=8"));
    finish_attack(&c1);
    CHECK(F(int,&c1.pc,MOB_AP)==turn_ap+MAX_PREPARED && !throws && logs==2);

    scenario="a late Prepare landed but not started at the next turn start";
    prepare_fired_late();prepare_lands(0);sent=0;
    next_turn();
    CHECK(logs==1 && F(int,listed(&c1,&attack_klass),ATTACK_AP)==4);
    finish_attack(&c1);
    CHECK(!throws && F(int,&c1.pc,MOB_AP)==turn_ap+MAX_PREPARED && base.remove_ap==0 && logs==2);
    CHECK(logged("net=101 faction=1 finished an end-of-turn ability from before its turn start: its 4 AP charge is cancelled","ap=8"));
    F(int,&c1.pc,MOB_ACTION_STATE)=IDLE;end_turn();prepares_land();
    CHECK(base.remove_ap==8 && F(int,&c1.pc,MOB_AP)==0 && logs==2);

    scenario="a late Prepare not started at the next turn start, after another attack of its character completes";
    prepare_fired_late();prepare_lands(0);sent=0;next_turn();order_attack(&c1,3);finish_attack(&c1);
    CHECK(base.remove_ap==3 && logs==1);
    finish_attack(&c1);
    CHECK(base.remove_ap==4 && logs==1);

    scenario="a late Prepare not started at the next turn start, completing in another fight";
    prepare_fired_late();prepare_lands(0);sent=0;next_turn();F(void *,&c1.pc,MOB_ZONE)=&other_zone;finish_attack(&c1);
    CHECK(base.remove_ap==4 && logs==1);

    scenario="a late Prepare not started at the next turn start, completing with the feature inactive";
    prepare_fired_late();prepare_lands(0);sent=0;next_turn();active=0;finish_attack(&c1);active=1;
    CHECK(base.remove_ap==4 && logs==1);

    scenario="a late Prepare not started at the next turn start that completes invalid";
    prepare_fired_late();prepare_lands(0);sent=0;next_turn();F(bool,active_attack(&c1),ATTACK_INVALID)=true;finish_attack(&c1);
    next_turn();order_attack(&c1,3);finish_attack(&c1);
    CHECK(base.remove_ap==3 && logs==1);

    scenario="a late Prepare not started at the next turn start that completes lucky";
    prepare_fired_late();prepare_lands(0);sent=0;next_turn();F(bool,active_attack(&c1),ACTION_LUCKY)=true;finish_attack(&c1);
    order_attack(&c1,3);finish_attack(&c1);
    CHECK(base.lucky==1 && base.remove_ap==3 && logs==1);

    scenario="a late Prepare not started at the next turn start, shut down as its character goes down";
    prepare_fired_late();prepare_lands(0);sent=0;next_turn();go_down(&c1);order_attack(&c1,3);finish_attack(&c1);
    CHECK(base.remove_ap==3 && logs==1);

    scenario="a late Prepare that lands after the host's turn start, before its own RPC";
    prepare_fired_late();next_turn_landing(true);
    CHECK(logs==2 && F(int,&c1.pc,MOB_PREPARED)==MAX_PREPARED && F(int,listed(&c1,&attack_klass),ATTACK_AP)==turn_ap);
    CHECK(logged("net=101 faction=1 still has an end-of-turn ability sent before its turn start that landed after it: its 6 AP charge is cancelled when it finishes, and its bank goes to the turn after","ap=6"));
    finish_attack(&c1);
    CHECK(F(int,&c1.pc,MOB_AP)==turn_ap && base.remove_ap==0 && logs==3 && logged("its 6 AP charge is cancelled","ap=6"));

    scenario="a late Prepare that lands in cover after the host's turn start, over an attack from before it";
    prepare_fired_late();c1.in_cover=true;order_attack(&c1,2);F(int,&c1.pc,MOB_ACTION_STATE)=NOT_STARTED;next_turn_landing(true);
    CHECK(logs==3 && line_has(1,"still has an attack from before its turn start: its 2 AP charge is cancelled",NULL));
    CHECK(line_has(2,"still has an end-of-turn ability sent before its turn start that landed after it",NULL));
    CHECK(listed_count(&c1)==2 && F(char *,listed_at(&c1,0),0)==&turn_klass);
    finish_attack(&c1);
    CHECK(base.remove_ap==0 && F(int,&c1.pc,MOB_AP)==turn_ap && logs==4);

    scenario="a late Prepare that lands while its character still attacks";
    prepare_fired_late();order_attack(&c1,2);prepare_lands(0);
    CHECK(listed_count(&c1)==1 && F(int,listed_at(&c1,0),ATTACK_AP)==2);

    scenario="the base game's late Prepare, fired at a move's completion, landing after the host's turn start";
    new_fight(6,6);order_move(&c1,1);end_turn();prepares_land();finish_move(&c1);
    CHECK(sent==1 && wire[0].pc==&c1.pc && wire[0].ap==5 && !logs);
    next_turn_landing(true);
    CHECK(logs==1 && logged("still has an end-of-turn ability sent before its turn start that landed after it: its 6 AP charge is cancelled when it finishes",NULL));
    finish_attack(&c1);
    CHECK(base.remove_ap==0 && F(int,&c1.pc,MOB_AP)==turn_ap && F(int,&c1.pc,MOB_PREPARED)==MAX_PREPARED && logs==2);
    scenario="the base game's late Prepare, a guest's copy";
    new_fight(6,6);order_move(&c1,1);end_turn();prepares_land();finish_move(&c1);host=false;prepare_lands(0);sent=0;
    rpc_start_turn(&c1,turn_ap+MAX_PREPARED);
    CHECK(!logs && F(int,active_attack(&c1),ATTACK_AP)==5);
    finish_attack(&c1);
    CHECK(base.remove_ap==0 && F(int,&c1.pc,MOB_AP)==turn_ap+MAX_PREPARED && logs==1);

    scenario="a late Prepare that hasn't landed by the host's own turn-start RPC";
    prepare_fired_late();next_turn();
    CHECK(logs==1);
    prepares_land();
    CHECK(F(int,&c1.pc,MOB_PREPARED)==MAX_PREPARED && F(int,&c1.pc,MOB_AP)==0 && logs==1);

    scenario="a late Prepare listed lucky at the next turn start";
    prepare_fired_late();prepare_lands(0);sent=0;F(bool,listed(&c1,&attack_klass),ACTION_LUCKY)=true;
    next_turn_landing(true);finish_attack(&c1);
    CHECK(logs==1 && base.lucky==1 && F(int,&c1.pc,MOB_AP)==turn_ap+MAX_PREPARED && !sent);

    scenario="a late Prepare that completes invalid before the next turn start";
    prepare_fired_late();prepare_lands(0);sent=0;F(bool,listed(&c1,&attack_klass),ATTACK_INVALID)=true;finish_attack(&c1);
    next_turn();order_attack(&c1,3);finish_attack(&c1);
    CHECK(logs==1 && base.remove_ap==3);

    scenario="a late Prepare that completes before the next turn start";
    prepare_fired_late();prepares_land();next_turn();
    CHECK(logs==1 && F(int,&c1.pc,MOB_AP)==turn_ap+MAX_PREPARED);

    scenario="a late Prepare running at the next turn start that completes invalid";
    prepare_fired_late();prepare_lands(0);sent=0;attack_starts(&c1);next_turn();
    F(bool,listed(&c1,&attack_klass),ATTACK_INVALID)=true;finish_attack(&c1);next_turn();
    CHECK(logs==2 && !sent && base.removes==2);

    scenario="a late Prepare whose completion is lucky";
    prepare_fired_late();prepare_lands(0);sent=0;F(bool,listed(&c1,&attack_klass),ACTION_LUCKY)=true;
    finish_attack(&c1);next_turn();
    CHECK(logs==1 && base.lucky==1 && !sent);

    scenario="a late Prepare shut down as its character goes down";
    prepare_fired_late();prepare_lands(0);sent=0;go_down(&c1);start_turn_server(&c1.pc);
    CHECK(logs==1 && base.unconscious==1 && !sent);
    printf("PASS combat_prepare a Prepare the fix fires late: running at the next turn start, its charge is cancelled; "
           "not started yet, its charge is cancelled at its completion (the effects index stays whole), and the character's "
           "own End Turn Prepare later charges as usual; landing on the host after the turn start but before the turn's "
           "own RPC, the base game's or this feature's, its bank goes to the turn after and its charge is cancelled at its "
           "completion, with a line; a landing clears the list (its cover turn listed first) unless the character still "
           "attacks; a lucky one or one that completed invalid leaves nothing behind\n");
}
static void test_moves_and_others_outlasting_the_turn(void) {
    scenario="a move still running at the next turn start";
    new_fight(6,6);order_move(&c1,3);end_turn();prepares_land();next_turn();
    CHECK(logs==2 && logged("net=101 faction=1 still has a move from before its turn start: its 3 AP charge is cancelled",NULL));
    finish_move(&c1);
    CHECK(F(int,&c1.pc,MOB_AP)==turn_ap && !sent);

    scenario="a reload still running at the next turn start";
    new_fight(6,6);list_action(&c1,&reload_klass);list_action(&c1,&ambush_klass);next_turn();
    CHECK(logs==1 && logged("net=101 faction=1 still has a reload from before its turn start: its charge can't be cancelled",NULL));
    scenario="a crouch and an interaction still running at the next turn start";
    new_fight(6,6);list_action(&c1,&crouch_klass);list_action(&c1,&interact_klass);next_turn();
    CHECK(logs==2 && line_has(0,"still has a crouch from before",NULL) && line_has(1,"still has an interaction from before",NULL));

    scenario="an action list longer than its array";
    new_fight(6,6);order_attack(&c1,2);F(int,&c1.list,LIST_SIZE)=CAPACITY+1;start_turn_server(&c1.pc);
    CHECK(!logs && F(int,&c1.actions[0],ATTACK_AP)==2);

    scenario="an attack listed above three no-charge actions, the list at its capacity";
    new_fight(6,6);list_action(&c1,&turn_klass);list_action(&c1,&turn_klass);list_action(&c1,&turn_klass);order_attack(&c1,2);
    start_turn_server(&c1.pc);
    CHECK(logs==1 && logged("still has an attack from before its turn start: its 2 AP charge is cancelled",NULL));
    CHECK(F(int,listed(&c1,&attack_klass),ATTACK_AP)==0 && listed_count(&c1)==CAPACITY);

    scenario="an ability attack not started at the next turn start";
    new_fight(6,6);F(void *,order_attack(&c1,3),ATTACK_ABILITY)=&c1.ability2;F(void *,&c1.ability2,ABILITY_TEMPLATE)=&c1.template2;
    start_turn_server(&c1.pc);
    CHECK(logs==1 && logged("still has an attack from before its turn start: its 3 AP charge is cancelled",NULL));
    CHECK(F(int,listed(&c1,&attack_klass),ATTACK_AP)==0);

    scenario="a lucky move still running at the next turn start";
    new_fight(6,6);F(bool,order_move(&c1,3),ACTION_LUCKY)=true;next_turn();
    CHECK(!logs && F(int,&c1.paths[0],COMBAT_PATH_COST)==3);
    printf("PASS combat_prepare a move from before a turn start charges nothing in it; an attack is found past no-charge "
           "actions in a full list, and an ability that doesn't end the turn is cancelled at once; a reload, crouch or "
           "interaction can't be cancelled and says so; an ambush (paid at activation) and a lucky move are left alone\n");
}
static void test_guests_copies(void) {
    scenario="a guest's copy of an attack still running at the turn start";
    new_fight(4,6);order_attack(&c1,2);host=false;
    rpc_start_turn(&c1,turn_ap+MAX_PREPARED);
    CHECK(F(int,&c1.pc,MOB_AP)==turn_ap+MAX_PREPARED && F(int,listed(&c1,&attack_klass),ATTACK_AP)==0 && base.actives==1);
    CHECK(logs==1 && logged("still has an attack from before its turn start: its 2 AP charge is cancelled",NULL));
    finish_attack(&c1);
    CHECK(F(int,&c1.pc,MOB_AP)==turn_ap+MAX_PREPARED && !sent && logs==1);

    scenario="a guest's copy of a late Prepare not started at the turn start";
    new_fight(4,6);host=false;prepare_lands_on(&c1,4);
    rpc_start_turn(&c1,turn_ap+MAX_PREPARED);
    CHECK(!logs && F(int,listed(&c1,&attack_klass),ATTACK_AP)==4);
    finish_attack(&c1);
    CHECK(F(int,&c1.pc,MOB_AP)==turn_ap+MAX_PREPARED && base.remove_ap==0 && !throws && logs==1);
    CHECK(logged("finished an end-of-turn ability from before its turn start: its 4 AP charge is cancelled",NULL));
    CHECK(base.active_m==active_m && base.active_ai_m==(const MethodInfo *)&m_active_ai_override);

    scenario="a guest's recorded copy shut down, then a later turn start";
    new_fight(4,6);host=false;prepare_lands_on(&c1,4);rpc_start_turn(&c1,turn_ap+MAX_PREPARED);clear_actions(&c1);
    rpc_start_turn(&c1,turn_ap);order_attack(&c1,3);finish_attack(&c1);
    CHECK(base.remove_ap==3 && F(int,&c1.pc,MOB_AP)==turn_ap-3 && !logs);

    scenario="a rogue companion's attack still running at the turn start";
    new_fight(6,6);c2.rogue=true;order_attack(&c2,2);start_turn_server(&c2.pc);
    CHECK(logs==1 && F(int,listed(&c2,&attack_klass),ATTACK_AP)==0 && !F(int,&c2.list,LIST_SIZE) && base.active_ais==1);
    new_fight(6,6);c2.rogue=true;order_attack(&c2,2);host=false;rpc_start_turn(&c2,turn_ap);
    CHECK(logs==1 && F(int,listed(&c2,&attack_klass),ATTACK_AP)==0 && base.active_ai==&c2.rogue_ai);

    scenario="the host's own turn-start RPC";
    new_fight(6,6);order_attack(&c1,2);
    rpc_start_turn(&c1,0);
    CHECK(F(int,listed(&c1,&attack_klass),ATTACK_AP)==2 && !logs && base.actives==1);
    printf("PASS combat_prepare a guest cancels its own copy's charge at Mob.RpcStartCombatTurn, once its AP are the "
           "host's, an unstarted end-of-turn ability's at its completion; the host settles at Mob.StartCombatTurn_Server "
           "instead; both walk the active AI, a rogue companion's rogue AI included\n");
}
static void downed_mid_attack(int is_active) {
    attack_running_at_end_turn(is_active);go_down(&c1);
    CHECK(base.unconscious==1 && !listed(&c1,&attack_klass) && F(int,&c1.pc,MOB_AP)==3 && base.removes==1);
    F(int,&c1.pc,MOB_ACTION_STATE)=IDLE;move(&c1,1);
}
static void test_downed_mid_attack(void) {
    scenario="a character downed mid-attack after End Turn";
    downed_mid_attack(1);
    CHECK(logs==1 && logged("net=101 faction=1 goes down with its end-of-turn Prepare still pending: cleared without firing",NULL));
    CHECK(!sent && F(int,&c1.pc,MOB_AP)==2);
    scenario="a character downed mid-attack after End Turn, base game (inactive)";
    downed_mid_attack(0);
    CHECK(sent==1 && wire[0].pc==&c1.pc && wire[0].ap==2 && !logs);
    printf("PASS combat_prepare a character downed mid-attack after End Turn: going down shuts the attack down uncharged, "
           "and the net clears its Prepare there, so once revived its first move keeps its AP; the base game (inactive) "
           "fires the Prepare at that move\n");
}
static void test_not_on_a_client_or_an_npc(void) {
    scenario="a client's copy";
    attack_running_at_end_turn(1);host=false;
    finish_attack(&c1);start_turn_server(&c1.pc);go_down(&c1);
    CHECK(F(bool,&c1.pc,PC_PREPARE_PENDING) && !sent && !logs && base.removes==2 && base.creates==1 && base.unconscious==1);
    order_attack(&c1,2);start_turn_server(&c1.pc);
    CHECK(F(int,listed(&c1,&attack_klass),ATTACK_AP)==2 && !logs && base.creates==2);
    scenario="an NPC's turn start";
    new_fight(6,6);F(unsigned char,&npc,PC_PREPARE_PENDING)=1;
    start_turn_server(&npc);
    CHECK(F(unsigned char,&npc,PC_PREPARE_PENDING)==1 && !logs && base.creates==1 && base.create_mob==&npc);
    F(void *,&c2.ai,AI_MOB)=&npc;order_attack(&c2,2);host=false;
    CHECK(rpc_turn_active_action(&c2.ai,NULL)==listed(&c2,&attack_klass) && base.actives==1 && !logs);
    CHECK(F(int,listed(&c2,&attack_klass),ATTACK_AP)==2);
    scenario="a companion's turn start";
    new_fight(6,6);F(bool,&c2.pc,PC_PREPARE_PENDING)=true;order_attack(&c2,1);start_turn_server(&c2.pc);
    CHECK(!F(bool,&c2.pc,PC_PREPARE_PENDING) && logs==2 && line_has(0,"net=102",NULL) && line_has(1,"net=102 faction=1 still has an attack",NULL));
    printf("PASS combat_prepare a client's copy fires and clears nothing; an NPC's turn start reads no Pc field, on the "
           "host or a guest, and a companion's (a Pc subclass) is settled\n");
}
static void test_base_calls(void) {
    const MethodInfo *m=(const MethodInfo *)(uintptr_t)0x99;
    for(active=1;active>=0;--active) {
        int was=active;
        scenario=was?"the base calls (active)":"the base calls (inactive)";
        new_fight(6,6);active=was;F(bool,&c1.pc,PC_PREPARE_PENDING)=true;
        attack_charge(&c2.pc,3,m);
        CHECK(base.removes==1 && base.remove_pc==&c2.pc && base.remove_ap==3 && base.remove_m==m && F(int,&c2.pc,MOB_AP)==3);
        CHECK(turn_start_event(&c2.pc,m)==&ap_event && base.creates==1 && base.create_mob==&c2.pc && base.create_m==m);
        order_attack(&c2,1);
        CHECK(rpc_turn_active_action(&c2.ai,m)==listed(&c2,&attack_klass) && base.actives==1 && base.active_ai==&c2.ai && base.active_m==m);
        unconscious_detour(&c2.pc,false,m);
        CHECK(base.unconscious==1 && base.unconscious_pc==&c2.pc && !base.unconscious_server && base.unconscious_m==m);
        caller_rva=0xEB15B9u;lucky_detour(&c2.pc,m);
        CHECK(base.lucky==1 && base.lucky_pc==&c2.pc && base.lucky_m==m);
        CHECK(!logs && !sent && F(bool,&c1.pc,PC_PREPARE_PENDING));
        if(was)continue;
        order_attack(&c1,2);attack_charge(&c1.pc,1,m);start_turn_server(&c1.pc);go_down(&c1);lucky_detour(&c1.pc,m);
        host=false;order_attack(&c2,1);rpc_turn_active_action(&c2.ai,m);
        CHECK(F(bool,&c1.pc,PC_PREPARE_PENDING) && !sent && !logs && !base.tries && F(int,listed(&c2,&attack_klass),ATTACK_AP)==1);
    }
    active=1;
    printf("PASS combat_prepare each redirected call and hook runs the base game's call once with its arguments; "
           "inactive, nothing else\n");
}
static int observed;
static void *observed_pc;
static wl3_prepare_charge observed_charge;
static void charge_seen(void *pc,const wl3_prepare_charge *c) {++observed;observed_pc=pc;observed_charge=*c;}
static void other_observer(void *pc,const wl3_prepare_charge *c) {(void)pc;(void)c;}
static void test_charge_observer(void) {
    scenario="the charge observer: one attack charge";
    new_fight(6,6);observed=0;
    CHECK(wl3_combat_prepare_set_charge_observer(charge_seen) && wl3_combat_prepare_set_charge_observer(charge_seen) &&
          !wl3_combat_prepare_set_charge_observer(other_observer));
    F(bool,&c1.pc,PC_FREE_ATTACK)=true;
    order_attack(&c1,2);finish_attack(&c1);
    CHECK(observed==1 && observed_pc==&c1.pc && observed_charge.cost==2 && observed_charge.charged==2 &&
          observed_charge.ap_before==6 && observed_charge.ap_after==4 && observed_charge.free_before && !observed_charge.cancelled);
    scenario="the charge observer: a charge combat_prepare cancels";
    prepare_fired_late();prepare_lands(0);sent=0;next_turn();observed=0;
    finish_attack(&c1);
    CHECK(observed==1 && observed_charge.cost==4 && observed_charge.charged==0 && observed_charge.cancelled &&
          observed_charge.ap_before==observed_charge.ap_after && !observed_charge.free_before);
    scenario="the charge observer: inactive, the charge runs with nothing read and no observer called; no lucky completion";
    new_fight(6,6);active=0;observed=0;
    order_attack(&c2,3);finish_attack(&c2);
    CHECK(observed==0 && F(int,&c2.pc,MOB_AP)==3);
    active=1;observed=0;
    F(bool,order_attack(&c1,2),ACTION_LUCKY)=true;finish_attack(&c1);
    CHECK(observed==0);
    CHECK(wl3_combat_prepare_set_charge_observer(NULL) && wl3_combat_prepare_set_charge_observer(other_observer) &&
          wl3_combat_prepare_set_charge_observer(NULL));
    order_attack(&c1,1);finish_attack(&c1);
    CHECK(observed==0);
    printf("PASS combat_prepare the charge observer sees each attack charge after it (cost, what was charged, AP before "
           "and after, the free attack before its clear), a cancelled one as charged 0, none while combat_prepare is "
           "inactive, and no lucky completion; one observer, a second refused, NULL clears\n");
}
static void test_line_limit(void) {
    char limit_line[64];
    scenario="the line limit";
    snprintf(limit_line,sizeof(limit_line),"%u lines written, the limit",WL3_PREPARE_LOG_LIMIT);
    new_fight(6,6);
    for(unsigned i=0;i<WL3_PREPARE_LOG_LIMIT+5;++i){F(bool,&c1.pc,PC_PREPARE_PENDING)=true;start_turn_server(&c1.pc);}
    CHECK(logs==(int)WL3_PREPARE_LOG_LIMIT+1 && logged(limit_line,NULL) && !F(bool,&c1.pc,PC_PREPARE_PENDING));
    new_fight(6,6);F(void *,&c1.pc,MOB_ZONE)=NULL;F(bool,&c1.pc,PC_PREPARE_PENDING)=true;go_down(&c1);
    CHECK(logs==1 && logged("round=-1 turn=-1",NULL));
    printf("PASS combat_prepare at most %u lines, then one saying so, while the flags are still cleared; a character "
           "without a fight logs round and turn -1\n",WL3_PREPARE_LOG_LIMIT);
}

/* ---- post-init resolution against fake metadata --------------------------------------------------------------- */
static char cls_pc,cls_mob,cls_event,cls_utils,cls_behaviour,cls_ai,cls_attack,cls_path,cls_reload,cls_crouch,cls_interact;
static fake_method m_remove={(void *)fake_remove_no_check},m_create={(void *)fake_create},m_active={(void *)fake_active_action},
    m_try={(void *)fake_try_prepare},m_server={(void *)fake_is_server},m_netid={NULL};
static enum { ALL, NO_REMOVE, NO_CREATE, NO_ACTIVE, NO_ACTIVE_AI, NO_TRY, NO_SERVER, NO_NETID, NO_CLASS_OF, NO_ASSIGNABLE,
    NO_VIRTUAL, NO_ATTACK, NO_PATH, NO_RELOAD, NO_CROUCH, NO_INTERACT, BAD_LIST, CASES } missing;
Il2CppClass *wl3_class(const char *ns,const char *name) {
    static const struct { const char *name; char *cls; int gone; } classes[]={
        {"Pc",&cls_pc,-1},{"Mob",&cls_mob,-1},{"EventInfo_MobActionPointsChanged",&cls_event,-1},{"NetworkUtils",&cls_utils,-1},
        {"AIBehaviour",&cls_ai,-1},{"AIAction_Attack",&cls_attack,NO_ATTACK},{"AIAction_Path",&cls_path,NO_PATH},
        {"AIAction_Reload",&cls_reload,NO_RELOAD},{"AIAction_Crouch",&cls_crouch,NO_CROUCH},
        {"AIAction_Interact",&cls_interact,NO_INTERACT}};
    if(!strcmp(ns,"UnityEngine.Networking") && !strcmp(name,"NetworkBehaviour"))return (Il2CppClass *)&cls_behaviour;
    for(size_t i=0;!*ns && i<WL3_COUNT(classes);++i)
        if(!strcmp(name,classes[i].name))return (int)missing==classes[i].gone?NULL:(Il2CppClass *)classes[i].cls;
    return NULL;
}
const MethodInfo *wl3_ui_method_rva(Il2CppClass *c,const char *name,DWORD rva) {
    if(c==(Il2CppClass *)&cls_pc && !strcmp(name,"RemoveActionPointsNoEndTurnCheck") && rva==0x7F9B30u && missing!=NO_REMOVE)
        return (const MethodInfo *)&m_remove;
    if(c==(Il2CppClass *)&cls_event && !strcmp(name,"Create") && rva==0xD5CD80u && missing!=NO_CREATE)return (const MethodInfo *)&m_create;
    if(c==(Il2CppClass *)&cls_ai && !strcmp(name,"GetActiveAction") && rva==0xEC5D10u && missing!=NO_ACTIVE)return (const MethodInfo *)&m_active;
    if(c==(Il2CppClass *)&cls_mob && !strcmp(name,"GetActiveAI") && rva==0x81F350u && missing!=NO_ACTIVE_AI)
        return (const MethodInfo *)&m_active_ai;
    if(c==(Il2CppClass *)&cls_pc && !strcmp(name,"TryActivatePrepareAbility") && rva==0x7FED60u && missing!=NO_TRY)
        return (const MethodInfo *)&m_try;
    if(c==(Il2CppClass *)&cls_utils && !strcmp(name,"get_IsServer") && rva==0x947750u && missing!=NO_SERVER)return (const MethodInfo *)&m_server;
    return NULL;
}
const MethodInfo *wl3_method(Il2CppClass *c,const char *name,int argc) {
    return c==(Il2CppClass *)&cls_behaviour && !strcmp(name,"get_netId") && !argc && missing!=NO_NETID?(const MethodInfo *)&m_netid:NULL;
}
void *wl3_method_pointer(const MethodInfo *m) {return m?((const fake_method *)m)->code:NULL;}
int wl3_list_field_layout_ok(Il2CppClass *owner,const char *field) {
    return owner==(Il2CppClass *)&cls_ai && !strcmp(field,"actions") && missing!=BAD_LIST;
}
FARPROC wl3_il2cpp_export(const char *name) {
    if(!strcmp(name,"il2cpp_object_get_class") && missing!=NO_CLASS_OF)return (FARPROC)fake_class_of;
    if(!strcmp(name,"il2cpp_class_is_assignable_from") && missing!=NO_ASSIGNABLE)return (FARPROC)fake_assignable;
    if(!strcmp(name,"il2cpp_object_get_virtual_method") && missing!=NO_VIRTUAL)return (FARPROC)fake_virtual_of;
    return NULL;
}
static void test_post(void) {
    scenario="post-init";
    new_fight(6,6);try_prepare=NULL;is_server=NULL;class_of=NULL;assignable=NULL;pc_class=NULL;attack_class=NULL;
    path_class=reload_class=crouch_class=interact_class=NULL;virtual_of=NULL;active_m=active_ai_m=NULL;
    missing=ALL;
    CHECK(post() && logged("combat_prepare ready",NULL));
    CHECK(try_prepare==fake_try_prepare && try_prepare_m==(const MethodInfo *)&m_try && is_server==fake_is_server &&
          server_m==(const MethodInfo *)&m_server && netid_m==(const MethodInfo *)&m_netid && class_of==fake_class_of &&
          assignable==fake_assignable && pc_class==(Il2CppClass *)&cls_pc && attack_class==(Il2CppClass *)&cls_attack &&
          path_class==(Il2CppClass *)&cls_path && reload_class==(Il2CppClass *)&cls_reload &&
          crouch_class==(Il2CppClass *)&cls_crouch && interact_class==(Il2CppClass *)&cls_interact);
    CHECK(active_m==(const MethodInfo *)&m_active && active_ai_m==(const MethodInfo *)&m_active_ai && virtual_of==fake_virtual_of);
    for(missing=NO_REMOVE;missing<CASES;++missing)CHECK(!post() && logged("end-of-turn Prepare and charges kept",NULL));
    missing=ALL;
    CHECK(combat_prepare.flags==0 && WL3_COUNT(deps)==1 && !strcmp(deps[0],"ui_api"));
    printf("PASS combat_prepare post-init: the six methods at their RVAs, get_netId, the three exports, the five action "
           "classes and the action list's layout, or the feature fails; every player count (flags 0), depending only on "
           "ui_api\n");
}

/* ---- the sites, and the base-game code the fix relies on, against the image -------------------------------------- */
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
static uint32_t call_target(uint32_t rva,const unsigned char *bytes,size_t at) {
    int32_t rel;memcpy(&rel,bytes+at+1,4);return rva+(uint32_t)at+5u+(uint32_t)rel;
}
typedef struct { const char *what; uint32_t rva; const unsigned char *bytes; size_t length; size_t call; uint32_t callee; } fact;
/* Pc.EndCombatTurn_Server: cmp dword [rbx+120h],3 / jne / mov byte [rbx+3C0h],1 / jmp / xor edx,edx / mov rcx,rbx /
 * call Pc.TryActivatePrepareAbility */
static const unsigned char end_turn_bytes[]={0x83,0xbb,0x20,0x01,0x00,0x00,0x03,0x75,0x09,0xc6,0x83,0xc0,0x03,0x00,0x00,0x01,
    0xeb,0x0a,0x33,0xd2,0x48,0x8b,0xcb,0xe8,0x87,0xfe,0x00,0x00};
/* Pc.RemoveActionPoints: Mob.RemoveActionPoints, then cmp byte [rbx+3C0h],0 / je / call Pc.TryActivatePrepareAbility */
static const unsigned char remove_bytes[]={0x40,0x53,0x48,0x83,0xec,0x20,0x45,0x33,0xc0,0x48,0x8b,0xd9,0xe8,0x4f,0x2f,0x03,0x00,
    0x80,0xbb,0xc0,0x03,0x00,0x00,0x00,0x74,0x0a,0x33,0xd2,0x48,0x8b,0xcb,0xe8,0xfc,0x51,0x00,0x00};
/* Pc.RemoveActionPointsNoEndTurnCheck: xor r8d,r8d / jmp Mob.RemoveActionPoints */
static const unsigned char no_check_bytes[]={0x45,0x33,0xc0,0xe9,0x68,0x2f,0x03,0x00};
/* Pc.TryActivatePrepareAbility: cmp dword [rbx+110h],0 / mov byte [rbx+3C0h],0 / jle (the flag is cleared at any AP) */
static const unsigned char try_bytes[]={0x83,0xbb,0x10,0x01,0x00,0x00,0x00,0xc6,0x83,0xc0,0x03,0x00,0x00,0x00,0x0f,0x8e};
/* Pc.SetState_Unconscious: mov dword [rbx+120h],2 / xor r8d,r8d / mov dword [rbx+110h],3 / movzx edx,sil /
 * mov rcx,rbx / call Mob.SetState_Unconscious */
static const unsigned char down_bytes[]={0xc7,0x83,0x20,0x01,0x00,0x00,0x02,0x00,0x00,0x00,0x45,0x33,0xc0,0xc7,0x83,0x10,0x01,
    0x00,0x00,0x03,0x00,0x00,0x00,0x40,0x0f,0xb6,0xd6,0x48,0x8b,0xcb,0xe8,0xf6,0x43,0x03,0x00};
/* AIAction_Attack.Update: mov r8d,[rbx+78h] / xor r9d,r9d / mov rdx,[rax+rdx*8+20h] /
 * call AbilityInstance.PlayEndTurnEffectsByAp */
static const unsigned char effects_bytes[]={0x44,0x8b,0x43,0x78,0x45,0x33,0xc9,0x48,0x8b,0x54,0xd0,0x20,0xe8,0x5c,0xde,0x03,0x00};
/* AbilityTemplate.PlayEndTurnEffectsByAp: movsxd rax,edi / dec rax / cmp eax,edx / jae (the throw) */
static const unsigned char effects_index_bytes[]={0x48,0x63,0xc7,0x48,0xff,0xc8,0x3b,0xc2,0x73,0x63};
/* AIAction_Path.IsComplete: mov rax,[rcx] / mov edx,[rdx+18h] (the CombatPath's actionPointCost) / mov r8,[rax+788h] /
 * call [rax+780h] (RemoveActionPoints) */
static const unsigned char move_charge_bytes[]={0x48,0x8b,0x01,0x8b,0x52,0x18,0x4c,0x8b,0x80,0x88,0x07,0x00,0x00,0xff,0x90,
    0x80,0x07,0x00,0x00};
/* AIBehaviour.GetActiveAction: movsxd rdi,[rbx+18h] (_size) / test / jle / ... / mov rax,[rbx+10h] (_items) /
 * mov rax,[rax+rdi*8+18h], the last action */
static const unsigned char active_last_bytes[]={0x48,0x63,0x7b,0x18,0x85,0xff,0x7e,0x1c,0x48,0x85,0xdb,0x74,0x22,0x8d,0x47,0xff,
    0x3b,0xc7,0x72,0x07,0x33,0xc9,0xe8,0x81,0x74,0x56,0x01,0x48,0x8b,0x43,0x10,0x48,0x8b,0x44,0xf8,0x18};
static const fact facts[]={
    {"Pc.EndCombatTurn_Server sets the flag for a character acting",0x7EEEBD,end_turn_bytes,sizeof(end_turn_bytes),23,TRY_PREPARE_RVA},
    {"Pc.RemoveActionPoints fires a pending Prepare",0x7F9B40,remove_bytes,sizeof(remove_bytes),31,TRY_PREPARE_RVA},
    {"Pc.RemoveActionPoints charges through Mob.RemoveActionPoints",0x7F9B40,remove_bytes,sizeof(remove_bytes),12,0x82CAA0u},
    {"Pc.RemoveActionPointsNoEndTurnCheck reads no flag",0x7F9B30,no_check_bytes,sizeof(no_check_bytes),3,0x82CAA0u},
    {"Pc.TryActivatePrepareAbility clears the flag first",0x7FED84,try_bytes,sizeof(try_bytes),0,0},
    {"Pc.SetState_Unconscious sets the revive AP",0x7FCBB7,down_bytes,sizeof(down_bytes),30,0x830FD0u},
    {"AIAction_Attack.Update plays end-of-turn effects by actionPoints",0xEB2523,effects_bytes,sizeof(effects_bytes),12,0xEF0390u},
    {"AbilityTemplate.PlayEndTurnEffectsByAp indexes by AP - 1",0xEF4DE5,effects_index_bytes,sizeof(effects_index_bytes),0,0},
    {"AIAction_Path.IsComplete charges its CombatPath's cost",0xEB890D,move_charge_bytes,sizeof(move_charge_bytes),0,0},
    {"AIBehaviour.GetActiveAction returns the list's last action",0xEC5D44,active_last_bytes,sizeof(active_last_bytes),22,
     0x242D1E0u}
};
/* The calls of PlayLuckyAction (vtable +9C0h) before each return address the lucky rule accepts, and
 * Pc.GetLuckyActionPoints' (0x7F0082), which it refuses. */
static const unsigned char lucky_direct[]={0xff,0x90,0xc0,0x09,0x00,0x00};
static const unsigned char lucky_indirect[]={0x48,0x05,0xc0,0x09,0x00,0x00,0x48,0x8b,0x50,0x08,0xff,0x10};
static const unsigned char lucky_turn_start[]={0x41,0xff,0x90,0xc0,0x09,0x00,0x00};
static const struct { uint32_t back; const unsigned char *bytes; size_t length; } lucky_calls[]={
    {0xEB15B9,lucky_direct,sizeof(lucky_direct)},{0xEB35BA,lucky_indirect,sizeof(lucky_indirect)},
    {0xEB48FF,lucky_indirect,sizeof(lucky_indirect)},{0xEB6D61,lucky_indirect,sizeof(lucky_indirect)},
    {0xEB893B,lucky_direct,sizeof(lucky_direct)},{0xEB8C9D,lucky_direct,sizeof(lucky_direct)},
    {0xEB9C17,lucky_direct,sizeof(lucky_direct)},{0x7F0082,lucky_turn_start,sizeof(lucky_turn_start)}
};
static uint32_t disp32(const unsigned char *bytes,size_t at) {uint32_t d;memcpy(&d,bytes+at,4);return d;}
static void test_sites(const char *path) {
    FILE *f=NULL;size_t i;unsigned char bytes[64];
    scenario="the fields the feature reads, as the base game addresses them";
    CHECK(disp32(end_turn_bytes,11)==PC_PREPARE_PENDING && disp32(remove_bytes,19)==PC_PREPARE_PENDING &&
          disp32(try_bytes,9)==PC_PREPARE_PENDING);
    CHECK(disp32(try_bytes,2)==MOB_AP && disp32(down_bytes,15)==MOB_AP && disp32(end_turn_bytes,2)==MOB_ACTION_STATE);
    CHECK(effects_bytes[3]==ATTACK_AP && attack_expected[2]==ATTACK_AP && move_charge_bytes[5]==COMBAT_PATH_COST);
    CHECK(active_last_bytes[3]==LIST_SIZE && active_last_bytes[30]==LIST_ITEMS && active_last_bytes[35]==ARRAY_FIRST-8u);
    scenario="sites";
    if(!path){printf("SKIP combat_prepare sites: no GameAssembly.dll given\n");return;}
    if(fopen_s(&f,path,"rb") || !f){printf("FAIL combat_prepare: cannot open %s\n",path);++errors;return;}
    for(i=0;i<WL3_COUNT(patches);++i) {
        const wl3_site *s=&patches[i].site;
        CHECK(patches[i].kind==WL3_CALL && patches[i].length==5 && s->expected[patches[i].offset]==0xE8 && !s->mask);
        CHECK(s->length<=sizeof(bytes) && read_image(f,s->rva,bytes,s->length) && !memcmp(bytes,s->expected,s->length));
    }
    CHECK(call_target(patches[0].site.rva,attack_expected,patches[0].offset)==REMOVE_NO_CHECK_RVA);
    CHECK(call_target(patches[1].site.rva,turn_expected,patches[1].offset)==AP_EVENT_CREATE_RVA);
    CHECK(call_target(patches[2].site.rva,rpc_expected,patches[2].offset)==GET_ACTIVE_ACTION_RVA);
    for(i=0;i<WL3_COUNT(hooks);++i) {
        const wl3_site *s=&hooks[i].site;
        CHECK(!s->mask && !s->fixup_count && s->length<=sizeof(bytes) && read_image(f,s->rva,bytes,s->length) &&
              !memcmp(bytes,s->expected,s->length));
    }
    CHECK(hooks[0].stolen==5 && hooks[1].stolen==6);
    for(i=0;i<WL3_COUNT(facts);++i) {
        scenario=facts[i].what;
        CHECK(read_image(f,facts[i].rva,bytes,facts[i].length) && !memcmp(bytes,facts[i].bytes,facts[i].length));
        if(facts[i].callee)CHECK(call_target(facts[i].rva,facts[i].bytes,facts[i].call)==facts[i].callee);
    }
    scenario="the lucky calls";
    for(i=0;i<WL3_COUNT(lucky_calls);++i) {
        CHECK(read_image(f,lucky_calls[i].back-(uint32_t)lucky_calls[i].length,bytes,lucky_calls[i].length) &&
              !memcmp(bytes,lucky_calls[i].bytes,lucky_calls[i].length));
        CHECK(wl3_prepare_lucky_completion(lucky_calls[i].back)==(lucky_calls[i].back!=0x7F0082u));
    }
    fclose(f);
    printf("PASS combat_prepare sites: the attack's Pc charge, the two turn starts' calls, Pc.SetState_Unconscious's and "
           "Pc.PlayLuckyAction's entries match the image, the three calls reach their originals, the eight lucky calls are "
           "where the rule expects them, and so does the base-game code the fix relies on\n");
}

int main(int argc,char **argv) {
    setvbuf(stdout,NULL,_IONBF,0);
    test_rules();test_attack_finishing_after_the_turn_end();test_nothing_left();test_in_turn_attack();
    test_moves_keep_the_base_path();test_lucky_completions();test_attack_outlasting_the_turn();test_late_prepare();
    test_moves_and_others_outlasting_the_turn();test_guests_copies();test_downed_mid_attack();test_not_on_a_client_or_an_npc();
    test_base_calls();test_charge_observer();test_line_limit();test_post();test_sites(argc>1?argv[1]:NULL);
    if(errors){printf("combat_prepare tests: %d failures of %d checks\n",errors,checks);return 1;}
    printf("PASS combat_prepare: %d checks\n",checks);
    return 0;
}
