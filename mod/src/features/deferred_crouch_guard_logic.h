#pragma once
#include <stdbool.h>
#include <stdint.h>

/* Only the deferred Crouch, a MobAnimManager.Crouch call through a delegate (wl3_through_action_invoke), is skipped
 * while the character isn't crouched: Mob.SetCrouched, the other caller, writes isCrouched before its Crouch. */
bool wl3_dcg_skips(uint32_t caller_rva, bool is_crouched);
