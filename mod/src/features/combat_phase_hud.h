#pragma once
#include "combat_phase_logic.h"

/* combat_phase's effects on this peer's HUD and on the turn-start handlers the base game calls only for the leader
 * (combat_phase_hud.c). Main thread; managed calls are exception-checked. */
int wl3_phase_hud_init(void);
void wl3_phase_hud_apply(void *zone, const wl3_phase *view, const wl3_phase_peer_events *events, int local);
void wl3_phase_hud_forget(void *zone);

#define WL3_PHASE_HUD_MOB_PERKS 0xF0u           /* Mob.perks */
#define WL3_PHASE_HUD_LEARNED_PERKS 0x38u       /* InXile.Character.MobPerks.learnedPerks */
#define WL3_PHASE_HUD_EVENT_FACTION 0x10u       /* EventInfo_CombatTurnStarted.currentFactionId */
#define WL3_PHASE_HUD_DRAMA_SUBSCRIPTIONS 0x18u /* Drama.subscriptions */
#define WL3_PHASE_HUD_SUBSCRIBED 0x18u          /* EventSubscriptions.amSubscribed */
