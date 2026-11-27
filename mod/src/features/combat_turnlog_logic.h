#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "log_cap.h"

/* Return-address RVAs of the five direct calls to LocalPlayerPartyInput.CallCmdEndCombatTurn (call site + 5;
 * re/xrefs.py lists no other caller). */
#define WL3_TURNLOG_RET_AUTO 0x7EC8B4u          /* Pc.CheckForAutoSwitchOrEndTurn (Auto End Turn at Zero AP) */
#define WL3_TURNLOG_RET_BUTTON 0xB803CCu        /* EndTurnButtonContainerElement.OnEndTurnClicked */
#define WL3_TURNLOG_RET_DEFERRED 0xB7EE14u      /* EndTurnButtonContainerElement.EndTurnWhenCombatActionIsDoneAndResetClick */
#define WL3_TURNLOG_RET_KEY 0xC6BE0Cu           /* InputManager.<EndTurnWhenCombatActionIsDone>d__132.MoveNext */
#define WL3_TURNLOG_RET_ACTION_BUTTON 0x95AB90u /* ActionButtonUtil.OnEndTurnClicked */

typedef enum {
    WL3_TURNLOG_SITE_AUTO,
    WL3_TURNLOG_SITE_BUTTON,
    WL3_TURNLOG_SITE_DEFERRED,
    WL3_TURNLOG_SITE_KEY,
    WL3_TURNLOG_SITE_ACTION_BUTTON,
    /* Inside GameAssembly but not a direct call site: il2cpp_runtime_invoke's method invoker, which is how the mod's
     * own calls (combat_car's Kodiak end, the harness) arrive. */
    WL3_TURNLOG_SITE_INDIRECT,
    WL3_TURNLOG_SITE_OUTSIDE
} wl3_turnlog_site;
/* rva is the return address's GameAssembly RVA, 0 outside the image (wl3_rva_of). */
wl3_turnlog_site wl3_turnlog_call_site(uint32_t rva);
const char *wl3_turnlog_site_name(wl3_turnlog_site site);

/* A host-side EndPlayersTurn_Server request, judged from the zone before and after the call: base game accepts only
 * the current faction's request and then sets CombatZone.playerRequestedEndTurn. In a shared phase a member's request
 * is accepted for that member, and the flag stays clear until every member has ended. */
typedef enum { WL3_TURNLOG_ACCEPTED, WL3_TURNLOG_NOT_CURRENT, WL3_TURNLOG_NOT_APPLIED, WL3_TURNLOG_ACCEPTED_MEMBER } wl3_turnlog_outcome;
wl3_turnlog_outcome wl3_turnlog_request_outcome(int faction, int current_before, bool requested_after, bool phase_member);
const char *wl3_turnlog_outcome_name(wl3_turnlog_outcome outcome);

/* Zero-initialised state starts with a full bucket. */
#define WL3_TURNLOG_BURST 32u
#define WL3_TURNLOG_REFILL_MS 2000u
#define WL3_TURNLOG_TOTAL 5000u
typedef struct { unsigned tokens, suppressed, written; uint64_t stamp; bool primed; } wl3_turnlog_rate;
typedef wl3_log_cap_verdict wl3_turnlog_verdict;
#define WL3_TURNLOG_DROP WL3_LOG_CAP_DROP
#define WL3_TURNLOG_WRITE WL3_LOG_CAP_WRITE
#define WL3_TURNLOG_WRITE_LAST WL3_LOG_CAP_WRITE_LAST
/* *dropped receives the lines suppressed since the previous written line (only on a write). */
wl3_turnlog_verdict wl3_turnlog_rate_take(wl3_turnlog_rate *rate, uint64_t now_ms, unsigned *dropped);

/* AIAction_Reload.IsComplete charges the reload's AP on every in-combat call that finds reloadComplete set, and
 * AIBehaviour removes the action after its first true return. A non-instant reload sets reloadComplete inside its
 * first charging call, so a true return that started complete, at an address that completed within
 * WL3_TURNLOG_REPEAT_MS, is a second charge; a new reload at a freed address starts incomplete unless Init completed
 * it at once. */
#define WL3_TURNLOG_RECENT 8u
#define WL3_TURNLOG_REPEAT_MS 5000u
typedef struct { uintptr_t action[WL3_TURNLOG_RECENT]; uint64_t ms[WL3_TURNLOG_RECENT]; unsigned next; } wl3_turnlog_recent;
bool wl3_turnlog_repeat(wl3_turnlog_recent *recent, uintptr_t action, bool complete_on_entry, uint64_t now_ms);
