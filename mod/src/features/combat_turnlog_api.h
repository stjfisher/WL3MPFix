#pragma once
#include <stdbool.h>

/* phase_member: a shared phase ran the request as that member's end (with the member as currentFaction for the call). */
void wl3_combat_turnlog_request(const char *source,void *zone,int faction,int current_before,bool requested_before,const char *withheld_reason,bool phase_member);
/* Asked at each LocalPlayerPartyInput.CallCmdEndCombatTurn entry on this peer while combat_turnlog is active: true
 * keeps the call from the game, and the gate's owner sends it later through that entry or drops it. automatic: the call
 * returns into Pc.CheckForAutoSwitchOrEndTurn (Auto End Turn at Zero AP). */
typedef bool (*wl3_combat_turnlog_end_call_gate)(void *input,void *mob_object,bool automatic);
void wl3_combat_turnlog_set_end_call_gate(wl3_combat_turnlog_end_call_gate gate);
