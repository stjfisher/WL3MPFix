#pragma once
/* t30-quest-state: pure policies shared by quest_repair.c and mod/test/test_quest.c.
 * No game calls; see agents/t30-quest-state/REPORT.md for the evidence behind every rule. */

/* Top Doc (mission_a2001_topdoc) inconsistency left by a conversation that ended at Doc Parker's
 * node 111 before a response was chosen: quest accepted (OfferedQuest 2), antibiotics delivered
 * (node 214), Parker alive, quest succeeded, and none of node 111's responses ran
 * (a2001_DocParker_OfferingToJoinRangers still 0). quest_succeeded < 0 means "unknown" (not yet
 * loaded) and never matches. Returns 1 only for exactly that state. */
int wl3_topdoc_inconsistent(int offered_quest, int got_enough_antibiotics, int offering_to_join,
                            int parker_dead, int quest_succeeded);

/* Strict ini flag: exactly "0" or "1". Returns 1 and stores the value on success. */
int wl3_quest_parse_flag(const char *text, int *out);

/* Lobby lists at gameplay time: every present player has finished loading (none pending) and at
 * least one is in gameplay. Negative counts mean the lobby could not be read. */
int wl3_quest_players_ready(int pending_gameplay, int in_gameplay);

#define WL3_TOPDOC_QUEST_HASH 214765561 /* "mission_a2001_topdoc", .NET legacy string hash */
#define WL3_TOPDOC_REPAIR_VALUE 1       /* the value node 114/258 and the developers' debug NPC set */
