#pragma once
#include "combat_phase_logic.h"
#include <stddef.h>
#include <stdint.h>

/* Every call or jump to the four turn predicates in GameAssembly.dll 1.6.9, and every CombatZone.currentFaction read
 * the build-time scan's heuristics find, with the class that says how a shared phase answers it. A call is looked up
 * by its return address; a jump, a gated call and a field read are hooked at the site itself. */
#define WL3_PHASE_RVA_LOCAL 0x10B8640u       /* CombatZone.IsLocalPlayersTurn */
#define WL3_PHASE_RVA_REMOTE 0x10B8770u      /* CombatZone.IsRemotePlayersTurn */
#define WL3_PHASE_RVA_FOR_FACTION 0x10B8BD0u /* CombatZone.IsTurnForFaction */
#define WL3_PHASE_RVA_CURRENT_MOB 0x10B4820u /* CombatZone.GetCurrentMob */

typedef enum {
    WL3_PHASE_TARGET_LOCAL,
    WL3_PHASE_TARGET_REMOTE,
    WL3_PHASE_TARGET_FOR_FACTION,
    WL3_PHASE_TARGET_CURRENT_MOB,
    WL3_PHASE_TARGET_FIELD
} wl3_phase_target;
typedef enum { WL3_PHASE_SITE_CALL, WL3_PHASE_SITE_JMP, WL3_PHASE_SITE_FIELD } wl3_phase_site_kind;
typedef struct {
    uint32_t rva;
    wl3_phase_site_kind kind;
    wl3_phase_target target;
    wl3_phase_class klass;
    bool gated;
    const char *where;
} wl3_phase_caller;

extern const wl3_phase_caller wl3_phase_callers[];
extern const size_t wl3_phase_caller_count;
const char *wl3_phase_target_name(wl3_phase_target target);
const char *wl3_phase_site_kind_name(wl3_phase_site_kind kind);
/* The row of the call to target that returns to ret_rva (wl3_rva_of of the detour's return address), or NULL. */
const wl3_phase_caller *wl3_phase_caller_returning(wl3_phase_target target, uint32_t ret_rva);
