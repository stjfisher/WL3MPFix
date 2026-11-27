#pragma once
#include "log_cap.h"
#include <stdbool.h>

/* The rule of combat_refill. When a character's equipped consumable runs out, the server refills its slot from the
 * inventory (Equipment.TryRefillConsumable): the item leaves the inventory on every peer, and then every peer applies
 * the equip in Equipment.OnClientEquip, which asks Equipment.CanEquip and drops the item when it refuses. The refill is
 * the only equip that sets overrideUseablesInCombat. CanEquip's refusals for requirements, a locked slot or ownership
 * come first and stand. Its combat check is the only refusal that answers CombatCantEquip, and with the override set it
 * refuses a usable only when it isn't the character's side's turn on that peer. A peer without this feature (no mod, or
 * an older build on this mod's options wire) still drops the item on its own copy once its turn has moved on. */

#define WL3_RFL_REASON_NONE 0   /* CantUseItemReason.None */
#define WL3_RFL_REASON_COMBAT 3 /* CantUseItemReason.CombatCantEquip */

typedef enum { WL3_RFL_LANDS, WL3_RFL_STANDS } wl3_rfl_verdict;

bool wl3_rfl_refused_refill(int reason, bool refill);
/* Only for a refill that wl3_rfl_refused_refill says the turn check refused: LANDS answers None to any reason. */
wl3_rfl_verdict wl3_rfl_decide(bool every_peer_on_options_wire);
int wl3_rfl_answer(wl3_rfl_verdict verdict, int reason);

#define WL3_RFL_LOG_LIMIT 50u
static inline wl3_log_cap_verdict wl3_rfl_log_admit(unsigned written) { return wl3_log_cap_admit(written, WL3_RFL_LOG_LIMIT); }
