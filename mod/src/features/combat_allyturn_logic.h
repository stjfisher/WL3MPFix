#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* Mob.MobState values (Mob.RpcSetState: 0 SetState_Alive, 1 SetState_Unconscious, 2 SetState_Dead,
 * 3 SetState_Incapacitated). */
#define WL3_ALLYTURN_STANDING 0u
#define WL3_ALLYTURN_DOWNED 1u
#define WL3_ALLYTURN_INCAPACITATED 3u

typedef struct { int faction; unsigned char state; bool is_car; } wl3_allyturn_mob;

/* One fight at the moment the base game is about to skip the current player faction's turn (or remove that faction
 * from the turn order): pcs = the zone's pcs, downedPcs and incapacitatedPcs together; npcs = the zone's npcs. */
typedef struct {
    int faction;
    bool player_faction, in_order, player_present;
    const wl3_allyturn_mob *pcs; size_t pc_count;
    const wl3_allyturn_mob *npcs; size_t npc_count;
} wl3_allyturn_fight;

typedef enum {
    WL3_ALLYTURN_NOT_PLAYER,
    WL3_ALLYTURN_LEFT_ORDER,
    WL3_ALLYTURN_PLAYER_ABSENT,
    WL3_ALLYTURN_OWNER_STANDING,
    WL3_ALLYTURN_NO_ALLY,
    WL3_ALLYTURN_NONE_DOWN,
    /* Nobody in the fight's pcs stands except the car: CombatZone.CheckForEndCombat_Server ends the fight, and
     * EndCombat_Server brings up the game-over screen when nobody stands anywhere. */
    WL3_ALLYTURN_PARTY_DOWN,
    WL3_ALLYTURN_KEEP
} wl3_allyturn_verdict;

wl3_allyturn_verdict wl3_allyturn_decide(const wl3_allyturn_fight *fight);
const char *wl3_allyturn_verdict_name(wl3_allyturn_verdict verdict);

/* Allies = the NPCs the base game groups into the faction's ally phase (SwitchToNextGroup_Server's activeNpcGroup:
 * zone npcs of the turn's faction) that are standing, the only ones that phase starts. */
size_t wl3_allyturn_standing_allies(const wl3_allyturn_mob *npcs, size_t count, int faction);
ptrdiff_t wl3_allyturn_first_ally(const wl3_allyturn_mob *npcs, size_t count, int faction);

/* AddMobToExistingCombat_Server compares a joining mob's faction with GetCurrentMob's during a player turn (and
 * throws on NULL). In an ally turn that mob has to belong to the turn's faction. */
bool wl3_allyturn_needs_stand_in(bool ally_turn, bool current_present, int current_faction, int turn_faction);

/* A player's End Turn command (CmdEndCombatTurn, a guest's InvokeCmdCmdEndCombatTurn) runs
 * CombatZone.EndPlayersTurn_Server, which ticks the current player's downed characters before it checks the requester:
 * a command in a turn that has already ended (playerRequestedEndTurn set, or the faction's allies acting), or in 2P in
 * the other player's turn, ticks them once more (3P: the three-player rule at combat_turnflow.c's end hook refuses the
 * second kind first). The host's End Turn button tests the first kind the same way
 * (EndTurnButtonContainerElement.OnEndTurnClicked), but only the server sets those fields, so a guest's button doesn't,
 * and Auto End Turn at Zero AP doesn't go through the button. */
typedef enum { WL3_ALLYTURN_END_ACCEPT, WL3_ALLYTURN_END_NOT_CURRENT, WL3_ALLYTURN_END_TURN_ENDED } wl3_allyturn_end_verdict;
wl3_allyturn_end_verdict wl3_allyturn_judge_end_command(int requester, int current, bool turn_ended);
const char *wl3_allyturn_end_verdict_name(wl3_allyturn_end_verdict verdict);

#define WL3_ALLYTURN_ZONES 4u
typedef struct { uintptr_t zone; int faction, round; unsigned allies; } wl3_allyturn_entry;
typedef struct { wl3_allyturn_entry entry[WL3_ALLYTURN_ZONES]; unsigned next; } wl3_allyturn_book;
void wl3_allyturn_book_start(wl3_allyturn_book *book, uintptr_t zone, int faction, int round, unsigned allies);
const wl3_allyturn_entry *wl3_allyturn_book_find(const wl3_allyturn_book *book, uintptr_t zone, int faction, int round);
void wl3_allyturn_book_end(wl3_allyturn_book *book, uintptr_t zone);
