#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* The shared player phase: the player factions that follow each other in a fight's turn order take their turn at once.
 * The first of them, the leader, stays CombatZone.currentFaction for the whole phase, so the base game's turn loop
 * waits on playerRequestedEndTurn as for one player's turn; while a phase runs that flag means "every member has
 * ended". */

/* Member masks: bit 0 the host (faction 0), bit 1 guest A (1), bit 2 guest B (232), the bits of ui_waiting's masks. */
#define WL3_PHASE_SLOTS 3
int wl3_phase_slot(int faction);
int wl3_phase_slot_faction(int slot);
unsigned wl3_phase_bit(int faction);
unsigned wl3_phase_count(unsigned mask);

typedef enum { WL3_PHASE_OFF, WL3_PHASE_ALLIES, WL3_PHASE_PLAYERS } wl3_phase_stage;
/* merging = CombatManager.MergeCombats is moving another fight's characters into this one. base_start = the members whose
 * turn the base game would have started this round (every member but one SwitchToNextGroup_Server's skip loop passes
 * over), so its turn-start event handlers run for them. */
typedef struct {
    uint32_t id;
    int round, leader;
    unsigned members, ended, base_start;
    wl3_phase_stage stage;
    bool merging, allies_first;
} wl3_phase;

/* The run of player factions in the order starting at the leader; in the fight's first round every player faction in
 * the order, so players the initiative picker passed over still get round 1 (characters that start the fight without
 * AP then have none for it, as in the base game). taken = the factions that already had a turn this round in this
 * fight (a merge can put a faction after them in the order, and the option can be turned on mid-round): they aren't
 * members, the leader excepted, as the base game gives the leader this turn. Fewer than two members is no phase. */
unsigned wl3_phase_members(const int *order, size_t count, int leader, bool first_round, unsigned taken);

typedef enum {
    WL3_PHASE_LATCH_ON,
    WL3_PHASE_LATCH_OPTION_OFF,
    WL3_PHASE_LATCH_UNAVAILABLE,
    WL3_PHASE_LATCH_NOT_HOST,
    WL3_PHASE_LATCH_NO_THREE_PLAYER_RULES
} wl3_phase_latch;
wl3_phase_latch wl3_phase_latch_for(bool option_on, bool available, bool host, bool three_player_rules);
const char *wl3_phase_latch_name(wl3_phase_latch latch);

/* A member other than the leader at phase start, judged as combat_turnflow's WIPE gate judges the turn's faction
 * when its turn starts: alive = one of its characters (or the host's Kodiak) stands in the fight, dead = all of them
 * are incapacitated (or none is left), present = its player is connected, kept = combat_allyturn keeps its turn for a
 * standing ally. */
typedef struct { bool alive, dead, present, kept; } wl3_phase_member_fight;
typedef struct { bool start, tick, remove, ended, allies; } wl3_phase_member_start;
wl3_phase_member_start wl3_phase_start_member(wl3_phase_member_fight fight);
/* leader_kept = combat_allyturn kept the leader's turn for its allies, so the leader has nobody to act. In round 1 a member
 * ahead of the leader in the order that nobody of can act gets no downed tick: SwitchToNextGroup_Server's skip loop
 * ticked it before it moved on to the leader. */
typedef struct {
    unsigned members, ended, base_start;
    wl3_phase_member_start start[WL3_PHASE_SLOTS];
} wl3_phase_start_plan;
wl3_phase_start_plan wl3_phase_plan_start(const int *order, size_t count, int leader, bool first_round, bool leader_kept,
                                          unsigned taken, const wl3_phase_member_fight fight[WL3_PHASE_SLOTS]);
/* With combat_turnstart off, the base game sends a skipped faction's next turn start twice
 * (SwitchToNextGroup_Server's recursion falls through into a second start); the second must not start the phase again. */
bool wl3_phase_repeat_start(const wl3_phase *running, int leader, int round);

/* allies = a member's standing ally NPC is in the fight's ally group: they act first, through the turn loop's own NPC
 * phase, and the players after. base_start starts as the members not ended at the start. */
wl3_phase wl3_phase_begin(uint32_t id, int round, int leader, unsigned members, unsigned ended, bool allies);
bool wl3_phase_running(const wl3_phase *phase);
bool wl3_phase_starts(const wl3_phase *before, const wl3_phase *view);
bool wl3_phase_member(const wl3_phase *phase, int faction);
bool wl3_phase_has_ended(const wl3_phase *phase, int faction);
bool wl3_phase_all_ended(const wl3_phase *phase);
bool wl3_phase_acting(const wl3_phase *phase, int faction);
/* playerRequestedEndTurn while the phase runs: set to skip the player wait once for the allies, then exactly when every
 * member has ended. */
bool wl3_phase_flag(const wl3_phase *phase);

/* COMMAND = an End Turn command (the button or the client's Auto End Turn at Zero AP); DOWNED = RemoveMobFromCombat_Server's
 * request when the member's last character left the fight; DEATH = OnMobDied's rule (no character standing with AP);
 * START = nobody of the member could act at phase start. */
typedef enum {
    WL3_PHASE_BY_COMMAND,
    WL3_PHASE_BY_DOWNED,
    WL3_PHASE_BY_DEATH,
    WL3_PHASE_BY_DISCONNECT,
    WL3_PHASE_BY_MERGE,
    WL3_PHASE_BY_START
} wl3_phase_cause;
const char *wl3_phase_cause_name(wl3_phase_cause cause);
typedef enum {
    WL3_PHASE_END_ACCEPT,
    WL3_PHASE_END_NO_PHASE,
    WL3_PHASE_END_NOT_MEMBER,
    WL3_PHASE_END_ALREADY_ENDED,
    WL3_PHASE_END_ALLIES_ACTING
} wl3_phase_end_verdict;
wl3_phase_end_verdict wl3_phase_judge_end(const wl3_phase *phase, int faction, wl3_phase_cause cause);
const char *wl3_phase_end_verdict_name(wl3_phase_end_verdict verdict);
/* COMMAND and DOWNED run CombatZone.EndPlayersTurn_Server (the downed tick and each character's end), which acts on
 * currentFaction, so a member other than the leader is made current for the call. The other causes only mark the
 * member, as the base game's OnMobDied switch and the absent-guest end never call it. */
typedef struct { bool base_end, swap; } wl3_phase_end_plan;
wl3_phase_end_plan wl3_phase_plan_end(const wl3_phase *phase, int faction, wl3_phase_cause cause);
/* Of the causes member_request judges (an End Turn command, the downed end), whether the end waits for the member's
 * queued and running commands. A death, a disconnect and a merge end the member directly and never ask. */
bool wl3_phase_end_waits_for_commands(wl3_phase_cause cause);
bool wl3_phase_mark_ended(wl3_phase *phase, int faction, wl3_phase_cause cause);

unsigned wl3_phase_absent(const wl3_phase *phase, unsigned present_guests);

/* OnMobDied's AP rule for a member other than the leader (OnMobDied applies it to currentFaction only): no standing
 * character with AP, and for the host no Kodiak standing in the fight with AP. OnMobDied's other conditions are the
 * shell's (an attacker) or aren't copied (the dead character being one of the host's two selection slots). */
bool wl3_phase_death_ends(const wl3_phase *phase, int faction, bool standing_with_ap, bool car_can_act);

bool wl3_phase_joiner_acts(const wl3_phase *phase, int faction, bool merge_joiner);

/* The turn loop (CombatZone.<RunCombat_Server>d__146.MoveNext) at entry, by its state. */
typedef enum {
    WL3_PHASE_LOOP_NONE,
    WL3_PHASE_LOOP_REWIND,
    WL3_PHASE_LOOP_PROCEED,
    WL3_PHASE_LOOP_CLEAR_ALLIES /* the wait is about to exit: empty the ally group, so nobody acts after the players */
} wl3_phase_loop_action;
typedef struct { wl3_phase_loop_action action; int wait_state; } wl3_phase_loop_step;
#define WL3_PHASE_STATE_HOST_WAIT 5
#define WL3_PHASE_STATE_GUEST_WAIT 6
#define WL3_PHASE_STATE_SWITCH 0x10
#define WL3_PHASE_STATE_SWITCH_PAUSED 0x11
wl3_phase_loop_step wl3_phase_loop(wl3_phase *phase, int state, bool flag, bool in_combat, bool queue_idle);
int wl3_phase_proceed_faction(const wl3_phase *phase, const int *order, size_t count);

/* How a caller of a turn predicate (or an inline currentFaction compare) is answered while a phase runs in its fight;
 * the caller table (combat_phase_callers.c) gives each call site its class. */
typedef enum {
    WL3_PHASE_CLASS_UNKNOWN,
    WL3_PHASE_CLASS_ENGINE,     /* the host's turn engine and gameplay that pairs the predicate with the other one */
    WL3_PHASE_CLASS_PEER,       /* input, HUD, camera, tutorials: is my part of the phase running */
    WL3_PHASE_CLASS_PREVIEW,    /* other players' move previews, dropped while a phase runs */
    WL3_PHASE_CLASS_PEER_DONE,  /* HUD and tutorials: a phase runs and I'm not acting in it */
    WL3_PHASE_CLASS_CHARACTER,  /* is this character's owner acting */
    WL3_PHASE_CLASS_FACTION,    /* is this faction's part of the phase running */
    WL3_PHASE_CLASS_SELECTION,  /* GetCurrentMob: my selected character while I act */
    WL3_PHASE_CLASS_COVER,      /* a destroyed cover's adjustment waits for an acting member's characters */
    WL3_PHASE_CLASS_JOINER,     /* a joining character's ready state */
    WL3_PHASE_CLASS_CAMERA,     /* the camera following another player's selection: never while a phase runs */
    WL3_PHASE_CLASS_OWN_TURN,   /* whose turn a banner shows: mine while I act */
    WL3_PHASE_CLASS_ITEM_OWNER, /* GetCurrentMob for the item window: my selected character while I act, else nobody */
    WL3_PHASE_CLASS_HUD_ONLY    /* an inline compare the phase leaves as it is */
} wl3_phase_class;
typedef enum { WL3_PHASE_ANSWER_BASE, WL3_PHASE_ANSWER_TRUE, WL3_PHASE_ANSWER_FALSE } wl3_phase_answer;
/* subject = the local faction for a class wl3_phase_class_local_subject names, else the character's or asked faction.
 * merge_joiner: the joining character was moved in by a merge (JOINER only). */
wl3_phase_answer wl3_phase_answer_with(wl3_phase_class klass, const wl3_phase *view, int subject, bool merge_joiner);
wl3_phase_answer wl3_phase_answer_for(wl3_phase_class klass, const wl3_phase *view, int subject);
bool wl3_phase_class_local_subject(wl3_phase_class klass);
/* The faction a currentFaction read of this class loads, or -1 for currentFaction itself. A leader that has ended sees an
 * acting member's turn on the banner (CombatTurnBannerElement.PopulateData shows "YOUR TURN" for currentFaction == local). */
int wl3_phase_load_faction(wl3_phase_class klass, const wl3_phase *view, int local);
const char *wl3_phase_class_name(wl3_phase_class klass);

/* One peer's view of one fight's phase, for its HUD. A member's part starts here once the phase is known on this peer
 * and the leader's RpcSelectNextGroup for it has run here. The host knows the phase before its own RPC runs (its local
 * client runs the RPC later); a guest gets the RPC first, then the phase message on the same channel. */
typedef struct {
    uint32_t matched, turn_events, started;
    int pending_rpc;
    bool was_acting;
} wl3_phase_peer;
void wl3_phase_peer_init(wl3_phase_peer *peer);
/* own_start: my part started and I'm not the leader, whose start the base game presents. show_turn: my part started
 * where the base game showed no "YOUR TURN" for it (as a member other than the leader, or after the allies acted).
 * clear_npc: the players act, so CombatZone.currentNpc, which an ally's turn left set, must be clear. */
typedef struct {
    bool part_starts, own_start;
    unsigned turn_events;
    bool part_ends, refresh, show_turn, clear_npc;
} wl3_phase_peer_events;
/* rpc_leader >= 0: the RpcSelectNextGroup of that faction ran here; otherwise view replaced before. */
wl3_phase_peer_events wl3_phase_peer_step(wl3_phase_peer *peer, const wl3_phase *before, const wl3_phase *view, int local,
                                          bool host, int rpc_leader);
unsigned wl3_phase_waiting(const wl3_phase *view, int local);
/* The base game's Pc.Unselect clears this peer's path and aiming preview at another player's character's unselect too,
 * which in a fight without a phase comes only when this player isn't acting there. */
bool wl3_phase_keeps_own_preview(const wl3_phase *view, int local, int owner);

/* Every fight's phase on this peer, keyed by the CombatZone object (compared only) and its network id. */
#define WL3_PHASE_ZONES 4u
/* turns_round, turns: the host's record of the player factions whose turn started in that round of this fight. */
typedef struct {
    uintptr_t zone;
    uint32_t net_id;
    wl3_phase phase;
    wl3_phase_peer peer;
    int turns_round;
    unsigned turns;
} wl3_phase_entry;
typedef struct { wl3_phase_entry entry[WL3_PHASE_ZONES]; unsigned next; } wl3_phase_book;
wl3_phase_entry *wl3_phase_book_find(wl3_phase_book *book, uintptr_t zone);
wl3_phase_entry *wl3_phase_book_find_id(wl3_phase_book *book, uint32_t net_id);
wl3_phase_entry *wl3_phase_book_take(wl3_phase_book *book, uintptr_t zone);
unsigned wl3_phase_book_running(const wl3_phase_book *book);
unsigned wl3_phase_turns_taken(const wl3_phase_entry *e, int round);
void wl3_phase_note_turns(wl3_phase_entry *e, int round, unsigned factions);

/* Host -> clients, netmsg type 0x7E40, reliable channel 0, right after the leader's RpcSelectNextGroup and on every
 * change: 'C' 'P' version stage, u32 zone netId, u32 phase id, i32 round, u8 leader slot, u8 members, u8 ended,
 * u8 flags (bit 0 merging, bit 1 allies first), u8 base_start. Stage OFF carries the zone only and ends that fight's
 * phase. */
#define WL3_PHASE_MESSAGE 0x7E40u
#define WL3_PHASE_WIRE_VERSION 1u
#define WL3_PHASE_WIRE_SIZE 21u
void wl3_phase_encode(unsigned char out[WL3_PHASE_WIRE_SIZE], uint32_t zone_id, const wl3_phase *phase);
bool wl3_phase_decode(const unsigned char *in, size_t length, uint32_t *zone_id, wl3_phase *phase);
