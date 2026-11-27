/* combat_allyturn: a player faction whose characters in a fight are all downed or incapacitated keeps its turn while
 * one of its allies (a deployed turret, or another ability-spawned NPC of that faction) stands in that fight and
 * someone of the party still stands there. The turn starts with playerRequestedEndTurn already set, so the turn loop
 * (CombatZone.<RunCombat_Server>d__146.MoveNext) leaves its wait for input at once, runs the faction's ally phase and
 * switches to the next faction. A guest who isn't connected keeps no turn (missing guests skip their turn). MaxPlayers
 * 2 and 3 (flags 0), host only (every site is server code), no wire change: peers get the turn through the base game's
 * RpcSelectNextGroup.
 *
 * CombatZone.SwitchToNextGroup_Server (0x10BD7D0) never counts allies: a player faction with nobody standing gets the
 * downed tick and is skipped (recursion at 0x1810BE514), one with everyone incapacitated is removed from the order
 * first (CallRpcRemoveFactionFromCombat at 0x1810BE3D9), so its allies, grouped only for the current faction, never
 * act. Sites:
 * - take_ally_turn: combat_turnstart's turn keeper, called by its gate on the recursion (0x1810BE50F), which every skip
 *   path reaches (the downed-tick loop's exits 0x1810BE3FC/0x1810BE405 and its fall-through; the host branch enters
 *   the loop directly from 0x1810BE285/0x1810BE29F). True = it kept the turn (flag set, book entry started), and the
 *   gate continues at the turn-start block 0x1810BE519 for the current faction instead of recursing.
 * - remove_call (WL3_CALL 0x1810BE3D9): the removal is skipped while an ally keeps the turn. combat_turnflow's WIPE gate
 *   (continuation 0x1810BE3CD) and, with that feature off, vanilla's party loops reach it; the downed tick and the gate
 *   above follow.
 * - current_mob_call (WL3_CALL 0x1810AEC5E): AddMobToExistingCombat_Server, during every player turn, throws when
 *   GetCurrentMob is NULL and compares its faction with the joining mob's. Base game GetCurrentMob is the owner's
 *   selected PC as the host knows it, which an ally turn does not guarantee; there one of the turn's allies stands in.
 * - turn_end_call (WL3_CALL 0x180EAA262): the turn loop's switch after a player turn; logs the ally turn's end.
 * - end_command_refusal: combat_turnflow's end-command filter (rule wl3_allyturn_judge_end_command). During a kept turn
 *   the owner's End Turn stays live on a guest's screen. */
#include "../core/il2cpp.h"
#include "../game/players.h"
#include "combat_allyturn_logic.h"
#include "combat_turnflow_api.h"
#include <stdarg.h>
#include <stdio.h>

#define F(t,p,o) (*(t *)((unsigned char *)(p)+(o)))
#define ZONE_NPCS 0x58u
#define ZONE_ALLY_PHASE 0x78u
#define ZONE_PCS 0x60u
#define ZONE_CAR 0x68u
#define ZONE_DOWNED 0x88u
#define ZONE_INCAPACITATED 0x90u
#define ZONE_ORDER 0x98u
#define ZONE_CURRENT 0xB4u
#define ZONE_CURRENT_NPC 0xC0u
#define ZONE_REQUESTED 0xD0u
#define ZONE_ROUND 0xD4u
#define MOB_STATE 0x10Cu
#define MOB_FACTION 0x164u
#define REMOVE_FACTION_RVA 0x10B0AC0u
#define GET_CURRENT_MOB_RVA 0x10B4820u
#define SWITCH_RVA 0x10BD7D0u
#define PCS_PER_LIST 64
#define NPCS_MAX 256
#define LOG_CAP 100u

typedef void (*remove_fn)(void *,int,const MethodInfo *);
typedef void *(*current_fn)(void *,const MethodInfo *);
typedef void (*switch_fn)(void *,const MethodInfo *);
static wl3_feature combat_allyturn;
static wl3_allyturn_book book;
/* CallRpcRemoveFactionFromCombat only sends the RPC; the server drops the faction from factionsInCombat when its own
 * client runs RpcRemoveFactionFromCombat, after this turn change. take_ally_turn must not start a turn for a faction
 * whose removal remove_call let through in the same SwitchToNextGroup_Server. */
static struct { void *zone; int faction, round; } removal;
static unsigned kept_lines,stayed_lines,declined_lines,absent_lines,stand_in_lines,ended_lines;
void wl3_combat_turnstart_set_turn_keeper(bool (*keep_turn)(void *zone));

static void log_capped(unsigned *lines,const char *kind,const char *fmt,...) {
    char line[512];va_list args;
    if(*lines>=LOG_CAP)return;
    va_start(args,fmt);vsnprintf(line,sizeof(line),fmt,args);va_end(args);
    wl3_log("%s",line);
    if(++*lines==LOG_CAP)wl3_log("combat_allyturn: %u %s lines written, the limit; later ones are dropped",LOG_CAP,kind);
}
/* List<T> _items (0x10) and _size (0x18) are checked in post; 0x18/0x20 are the il2cpp array header. */
static int list_count(void *list) {
    void *items;int n;
    if(!list)return 0;
    items=F(void *,list,0x10);n=F(int,list,0x18);
    if(!items || n<0 || (size_t)n>F(size_t,items,0x18))return 0;
    return n;
}
static size_t read_mobs(void *list,void *car,wl3_allyturn_mob *out,void **objects,size_t room) {
    size_t used=0;int n=list_count(list);
    for(int i=0;i<n && used<room;++i) {
        void *mob=F(void *,F(void *,list,0x10),0x20+(size_t)i*8);
        if(!mob)continue;
        if(objects)objects[used]=mob;
        out[used++]=(wl3_allyturn_mob){F(int,mob,MOB_FACTION),F(unsigned char,mob,MOB_STATE),mob==car};
    }
    return used;
}
static bool in_order(void *zone,int faction) {
    void *list=F(void *,zone,ZONE_ORDER);int n=list_count(list);
    for(int i=0;i<n;++i)if(F(int,F(void *,list,0x10),0x20+(size_t)i*4)==faction)return true;
    return false;
}
static bool removal_sent(void *zone,int faction,int round) {
    return removal.zone==zone && removal.faction==faction && removal.round==round;
}
static void log_decline(wl3_allyturn_verdict verdict,void *zone,int faction,unsigned allies,int round) {
    if(!allies)return;
    if(verdict==WL3_ALLYTURN_PARTY_DOWN)
        log_capped(&declined_lines,"party-down","combat_allyturn: faction %d has %u standing NPC allies, but nobody of the party stands in this fight; the base game's skip or removal applies (zone=%p round=%d)",
                   faction,allies,zone,round);
    else if(verdict==WL3_ALLYTURN_PLAYER_ABSENT)
        log_capped(&absent_lines,"player-absent","combat_allyturn: faction %d's player is not connected, so its %u standing NPC allies don't keep its turn; the base game's skip or removal applies (zone=%p round=%d)",
                   faction,allies,zone,round);
    else wl3_debug("combat_allyturn: faction %d not kept (%s) allies=%u zone=%p round=%d",faction,wl3_allyturn_verdict_name(verdict),allies,zone,round);
}
static wl3_allyturn_verdict judge(void *zone,int faction,bool removal_pending,unsigned *allies) {
    wl3_allyturn_mob pcs[3*PCS_PER_LIST],npcs[NPCS_MAX];
    void *car=F(void *,zone,ZONE_CAR);size_t pc_count=0,npc_count;
    pc_count+=read_mobs(F(void *,zone,ZONE_PCS),car,pcs+pc_count,NULL,PCS_PER_LIST);
    pc_count+=read_mobs(F(void *,zone,ZONE_DOWNED),car,pcs+pc_count,NULL,PCS_PER_LIST);
    pc_count+=read_mobs(F(void *,zone,ZONE_INCAPACITATED),car,pcs+pc_count,NULL,PCS_PER_LIST);
    npc_count=read_mobs(F(void *,zone,ZONE_NPCS),NULL,npcs,NULL,NPCS_MAX);
    *allies=(unsigned)wl3_allyturn_standing_allies(npcs,npc_count,faction);
    {wl3_allyturn_fight fight={faction,wl3_is_player_faction(faction),in_order(zone,faction) && !removal_pending,
                               !wl3_is_guest_faction(faction) || wl3_player_present(faction),pcs,pc_count,npcs,npc_count};
     return wl3_allyturn_decide(&fight);}
}

/* Runs inside combat_turnstart's register-preserving gate: field reads, the player roster (wl3_player_present) and the
 * end-turn flag only, no managed calls. */
static bool take_ally_turn(void *zone) {
    int faction,round;unsigned allies;bool removal_pending;wl3_allyturn_verdict verdict;
    if(!zone || !wl3_feature_active(&combat_allyturn))return false;
    faction=F(int,zone,ZONE_CURRENT);round=F(int,zone,ZONE_ROUND);
    removal_pending=removal_sent(zone,faction,round);
    if(removal_pending)removal.zone=NULL;
    verdict=judge(zone,faction,removal_pending,&allies);
    if(verdict!=WL3_ALLYTURN_KEEP){log_decline(verdict,zone,faction,allies,round);return false;}
    F(bool,zone,ZONE_REQUESTED)=true;
    wl3_allyturn_book_start(&book,(uintptr_t)zone,faction,round,allies);
    log_capped(&kept_lines,"kept-turn","combat_allyturn: faction %d has nobody standing in this fight, but %u of its NPC allies (turrets) stand there; its turn starts and ends by itself once they have acted (zone=%p round=%d)",
               faction,allies,zone,round);
    return true;
}
static void remove_call(void *zone,int faction,const MethodInfo *m) {
    unsigned allies=0;
    if(zone && wl3_feature_active(&combat_allyturn)) {
        int round=F(int,zone,ZONE_ROUND);
        wl3_allyturn_verdict verdict=judge(zone,faction,removal_sent(zone,faction,round),&allies);
        if(verdict==WL3_ALLYTURN_KEEP) {
            log_capped(&stayed_lines,"stays-in-order","combat_allyturn: faction %d's characters in this fight are all incapacitated, but %u of its NPC allies stand there; it stays in the turn order (zone=%p round=%d)",
                       faction,allies,zone,round);
            return;
        }
        log_decline(verdict,zone,faction,allies,round);
        removal.zone=zone;removal.faction=faction;removal.round=round;
    }
    ((remove_fn)wl3_rva(REMOVE_FACTION_RVA))(zone,faction,m);
}
static void *ally_of(void *zone,int faction) {
    wl3_allyturn_mob npcs[NPCS_MAX];void *objects[NPCS_MAX],*current=F(void *,zone,ZONE_CURRENT_NPC);
    size_t n;ptrdiff_t i;
    if(current && F(int,current,MOB_FACTION)==faction && F(unsigned char,current,MOB_STATE)==WL3_ALLYTURN_STANDING)return current;
    n=read_mobs(F(void *,zone,ZONE_NPCS),NULL,npcs,objects,NPCS_MAX);
    i=wl3_allyturn_first_ally(npcs,n,faction);
    return i<0?NULL:objects[i];
}
static void *current_mob_call(void *zone,const MethodInfo *m) {
    void *mob=((current_fn)wl3_rva(GET_CURRENT_MOB_RVA))(zone,m),*stand_in;int faction;bool ally_turn;
    if(!zone || !wl3_feature_active(&combat_allyturn))return mob;
    faction=F(int,zone,ZONE_CURRENT);
    ally_turn=wl3_allyturn_book_find(&book,(uintptr_t)zone,faction,F(int,zone,ZONE_ROUND))!=NULL;
    if(!wl3_allyturn_needs_stand_in(ally_turn,mob!=NULL,mob?F(int,mob,MOB_FACTION):WL3_FACTION_PENDING,faction))return mob;
    stand_in=ally_of(zone,faction);
    if(stand_in)
        log_capped(&stand_in_lines,"stand-in","combat_allyturn: a mob joins faction %d's ally turn; GetCurrentMob gave %s (faction %d), its ally %p stands in for the faction check (zone=%p)",
                   faction,mob?"another faction's mob":"nothing",mob?F(int,mob,MOB_FACTION):WL3_FACTION_PENDING,stand_in,zone);
    return stand_in?stand_in:mob;
}
static void turn_end_call(void *zone,const MethodInfo *m) {
    if(zone && wl3_feature_active(&combat_allyturn)) {
        int faction=F(int,zone,ZONE_CURRENT),round=F(int,zone,ZONE_ROUND);
        const wl3_allyturn_entry *turn=wl3_allyturn_book_find(&book,(uintptr_t)zone,faction,round);
        if(turn) {
            log_capped(&ended_lines,"turn-ended","combat_allyturn: faction %d's turn ended by itself after its allies' phase (%u allies at the start); the next turn starts (zone=%p round=%d)",
                       faction,turn->allies,zone,round);
            wl3_allyturn_book_end(&book,(uintptr_t)zone);
        }
    }
    ((switch_fn)wl3_rva(SWITCH_RVA))(zone,m);
}
bool wl3_combat_allyturn_keeps_turn(void *zone,int faction) {
    unsigned allies;
    return zone && wl3_feature_active(&combat_allyturn) &&
           judge(zone,faction,removal_sent(zone,faction,F(int,zone,ZONE_ROUND)),&allies)==WL3_ALLYTURN_KEEP;
}
static const char *end_command_refusal(void *zone,int faction) {
    wl3_allyturn_end_verdict verdict;
    if(!zone || !wl3_feature_active(&combat_allyturn))return NULL;
    verdict=wl3_allyturn_judge_end_command(faction,F(int,zone,ZONE_CURRENT),F(bool,zone,ZONE_REQUESTED) || F(bool,zone,ZONE_ALLY_PHASE));
    return verdict==WL3_ALLYTURN_END_ACCEPT?NULL:wl3_allyturn_end_verdict_name(verdict);
}

/* hookgen.py --expect 20 / 22 / 17; all-exact windows. */
/* 0x1810BE3CD: mov edx,[rbx+0B4h]; xor r8d,r8d; mov rcx,rbx; call CallRpcRemoveFactionFromCombat; test sil,sil */
static const unsigned char remove_expected[]={0x8b,0x93,0xb4,0x00,0x00,0x00,0x45,0x33,0xc0,0x48,0x8b,0xcb,0xe8,0xe2,0x26,0xff,0xff,0x40,0x84,0xf6};
static const wl3_fixup remove_fixups[]={{13,17,WL3_REL32}};
/* 0x1810AEC56: xor edx,edx; mov rcx,rdi; mov rbp,rax; call GetCurrentMob; test rax,rax; je (the NullReferenceException) */
static const unsigned char current_expected[]={0x33,0xd2,0x48,0x8b,0xcf,0x48,0x8b,0xe8,0xe8,0xbd,0x5b,0x00,0x00,0x48,0x85,0xc0,0x0f,0x84,0xee,0x01,0x00,0x00};
static const wl3_fixup current_fixups[]={{9,13,WL3_REL32},{18,22,WL3_REL32}};
/* 0x180EAA25F: mov rcx,rsi; call SwitchToNextGroup_Server; test rsi,rsi; je */
static const unsigned char switch_expected[]={0x48,0x8b,0xce,0xe8,0x69,0x35,0x21,0x00,0x48,0x85,0xf6,0x0f,0x84,0x5b,0x0f,0x00,0x00};
static const wl3_fixup switch_fixups[]={{4,8,WL3_REL32},{13,17,WL3_REL32}};
static const wl3_patch patches[]={
    {{"combat_allyturn.remove_call",0x10BE3CD,remove_expected,NULL,sizeof(remove_expected),remove_fixups,WL3_COUNT(remove_fixups)},12,5,WL3_CALL,NULL,0,(void *)remove_call},
    {{"combat_allyturn.current_mob_call",0x10AEC56,current_expected,NULL,sizeof(current_expected),current_fixups,WL3_COUNT(current_fixups)},8,5,WL3_CALL,NULL,0,(void *)current_mob_call},
    {{"combat_allyturn.turn_end_call",0xEAA25F,switch_expected,NULL,sizeof(switch_expected),switch_fixups,WL3_COUNT(switch_fixups)},3,5,WL3_CALL,NULL,0,(void *)turn_end_call}
};
static const wl3_offset_check offsets[]={
    {"","CombatZone","<npcs>k__BackingField",ZONE_NPCS},{"","CombatZone","<pcs>k__BackingField",ZONE_PCS},
    {"","CombatZone","<car>k__BackingField",ZONE_CAR},{"","CombatZone","<isPlayerNPCTurn>k__BackingField",ZONE_ALLY_PHASE},
    {"","CombatZone","downedPcs",ZONE_DOWNED},
    {"","CombatZone","incapacitatedPcs",ZONE_INCAPACITATED},{"","CombatZone","factionsInCombat",ZONE_ORDER},
    {"","CombatZone","currentFaction",ZONE_CURRENT},{"","CombatZone","currentNpc",ZONE_CURRENT_NPC},
    {"","CombatZone","playerRequestedEndTurn",ZONE_REQUESTED},{"","CombatZone","round",ZONE_ROUND},
    {"","Mob","<mobState>k__BackingField",MOB_STATE},{"","Mob","faction",MOB_FACTION}
};
static bool list_layout_ok(Il2CppClass *zone,const char *name,const void *(*type)(FieldInfo *),
                           FieldInfo *(*field)(Il2CppClass *,const char *),Il2CppClass *(*from)(const void *)) {
    FieldInfo *f=field(zone,name);Il2CppClass *list=f?from(type(f)):NULL;
    return list && wl3_field_offset(list,"_items")==0x10 && wl3_field_offset(list,"_size")==0x18;
}
static int post(void) {
    Il2CppClass *zone=wl3_class("","CombatZone");
    const void *(*type)(FieldInfo *)=(const void *(*)(FieldInfo *))wl3_il2cpp_export("il2cpp_field_get_type");
    FieldInfo *(*field)(Il2CppClass *,const char *)=(FieldInfo *(*)(Il2CppClass *,const char *))wl3_il2cpp_export("il2cpp_class_get_field_from_name");
    Il2CppClass *(*from)(const void *)=(Il2CppClass *(*)(const void *))wl3_il2cpp_export("il2cpp_class_from_type");
    static const char *const lists[]={"<npcs>k__BackingField","<pcs>k__BackingField","downedPcs","incapacitatedPcs","factionsInCombat"};
    if(!zone || !type || !field || !from){wl3_log("combat_allyturn post_init FAIL: classes or exports");return 0;}
    for(size_t i=0;i<WL3_COUNT(lists);++i)
        if(!list_layout_ok(zone,lists[i],type,field,from)){wl3_log("combat_allyturn post_init FAIL: CombatZone.%s layout",lists[i]);return 0;}
    wl3_combat_turnstart_set_turn_keeper(take_ally_turn);
    wl3_combat_turnflow_set_end_command_filter(end_command_refusal);
    wl3_log("combat_allyturn ready: a player faction whose characters in a fight are all down keeps its turn while one of its allies stands there and the party has someone standing; the turn ends by itself after the allies act, and End Turn commands in a turn already ended (its allies acting) or from a player whose turn it isn't are withheld");
    return 1;
}
static const char *const deps[]={"combat_turnstart","combat_turnflow"};
static wl3_feature combat_allyturn={"combat_allyturn",0,patches,WL3_COUNT(patches),NULL,0,offsets,WL3_COUNT(offsets),post,deps,WL3_COUNT(deps),0,0};
WL3_REGISTER(combat_allyturn);
