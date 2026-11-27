#pragma once
#include "log_cap.h"
#include <stdbool.h>

/* PASS: the branch goes on to IsSlotValid, as in the base game; every other verdict refuses the drop. */
typedef enum { WL3_MEG_PASS, WL3_MEG_REFUSE_EQUIPPED, WL3_MEG_REFUSE_OTHER_DOLL, WL3_MEG_REFUSE_COMBAT } wl3_meg_verdict;
/* The rule's refusal goes before the other-doll one, as the base slot test asks the rule before its owner test: a drop
 * the rule blocks shows the rule's text on any doll. */
wl3_meg_verdict wl3_meg_decide(bool equipped, bool lands_on_doll, bool blocked);

/* The purchase's equip lands on InputManager.currentSelectedPc's Mob.equipment; the doll is the Equipment the window
 * shows. */
bool wl3_meg_lands_on_doll(const void *selected_equipment, const void *doll);

const char *wl3_meg_slot_name(int slot);

#define WL3_MEG_LOG_LIMIT 50u
wl3_log_cap_verdict wl3_meg_log_admit(unsigned written);
