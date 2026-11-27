#include "combat_deathturn_logic.h"

wl3_deathturn_action wl3_deathturn_decide(bool active, bool in_phase) {
    if(!active)return WL3_DEATHTURN_SWITCH_NOW;
    return in_phase?WL3_DEATHTURN_MEMBER_ENDED:WL3_DEATHTURN_ASK_TURN_LOOP;
}

wl3_deathturn_log_verdict wl3_deathturn_log_admit(unsigned written) {
    return wl3_log_cap_admit(written,WL3_DEATHTURN_LOG_LIMIT);
}
