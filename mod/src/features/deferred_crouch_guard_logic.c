#include "deferred_crouch_guard_logic.h"
#include "anim_crouch_api.h"

bool wl3_dcg_skips(uint32_t caller_rva, bool is_crouched) { return !is_crouched && wl3_through_action_invoke(caller_rva); }
