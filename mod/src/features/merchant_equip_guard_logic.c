#include "merchant_equip_guard_logic.h"
#include <stddef.h>

wl3_meg_verdict wl3_meg_decide(bool equipped, bool lands_on_doll, bool blocked) {
    if (equipped) return WL3_MEG_REFUSE_EQUIPPED;
    if (blocked) return WL3_MEG_REFUSE_COMBAT;
    return lands_on_doll ? WL3_MEG_PASS : WL3_MEG_REFUSE_OTHER_DOLL;
}

bool wl3_meg_lands_on_doll(const void *selected_equipment, const void *doll) {
    return selected_equipment && selected_equipment == doll;
}

const char *wl3_meg_slot_name(int slot) {
    switch (slot) {
    case 3: return "ArmorChest";
    case 4: return "Trinket";
    case 9: return "CyberneticImplant";
    case 26: return "ArmorLegs";
    case 27: return "ArmorFace";
    case 28: return "ArmorHelmet";
    default: return NULL;
    }
}

wl3_log_cap_verdict wl3_meg_log_admit(unsigned written) { return wl3_log_cap_admit(written, WL3_MEG_LOG_LIMIT); }
