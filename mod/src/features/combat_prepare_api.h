#pragma once
#include <stdbool.h>

/* A Pc attack's charge in AIAction_Attack.IsComplete (combat_prepare's redirect of its Pc.RemoveActionPointsNoEndTurnCheck
 * call), on every peer, after the charge and before the Pc.ClearFreeAttack that follows it. cost is the attack's
 * actionPoints and charged what was asked of Pc.RemoveActionPointsNoEndTurnCheck: 0 when combat_prepare cancelled the
 * charge. free_before is Pc.nextAttackFree, which that Pc.ClearFreeAttack then clears. */
typedef struct {
    int cost, charged, ap_before, ap_after;
    bool free_before, cancelled;
} wl3_prepare_charge;
typedef void (*wl3_prepare_charge_observer)(void *pc, const wl3_prepare_charge *charge);
/* One observer: a second one is refused (false); NULL clears it. Main thread. */
bool wl3_combat_prepare_set_charge_observer(wl3_prepare_charge_observer observer);
