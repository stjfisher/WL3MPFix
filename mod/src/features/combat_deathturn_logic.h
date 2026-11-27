#pragma once
#include "log_cap.h"
#include <stdbool.h>

/* in_phase: a shared player phase runs in the fight, so the faction that lost its last character with AP is its
 * leader, and only that member has ended. */
typedef enum {
    WL3_DEATHTURN_SWITCH_NOW,
    WL3_DEATHTURN_ASK_TURN_LOOP,
    WL3_DEATHTURN_MEMBER_ENDED
} wl3_deathturn_action;
wl3_deathturn_action wl3_deathturn_decide(bool active, bool in_phase);

#define WL3_DEATHTURN_LOG_LIMIT 100u
typedef wl3_log_cap_verdict wl3_deathturn_log_verdict;
#define WL3_DEATHTURN_LOG_DROP WL3_LOG_CAP_DROP
#define WL3_DEATHTURN_LOG_WRITE WL3_LOG_CAP_WRITE
#define WL3_DEATHTURN_LOG_WRITE_LAST WL3_LOG_CAP_WRITE_LAST
wl3_deathturn_log_verdict wl3_deathturn_log_admit(unsigned written);
