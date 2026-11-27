#include "delayed_strike_line_logic.h"
#include <math.h>
#include <string.h>

_Static_assert(sizeof(wl3_dsl_key) == 2 * sizeof(uintptr_t) + 6 * sizeof(float), "wl3_dsl_repeat compares every byte of a key");

bool wl3_dsl_delayed_line(int aiming_mode, bool delayed) { return aiming_mode == WL3_DSL_STRAIGHT_LINE && delayed; }

bool wl3_dsl_off_aim(wl3_dsl_point aim, wl3_dsl_point impact) {
    return fabsf(impact.x - aim.x) > WL3_DSL_TOLERANCE || fabsf(impact.z - aim.z) > WL3_DSL_TOLERANCE;
}

wl3_dsl_candidate_verdict wl3_dsl_candidate(int aiming_mode, bool delayed, bool calculated, wl3_dsl_point aim, wl3_dsl_point impact) {
    if (!wl3_dsl_delayed_line(aiming_mode, delayed)) return WL3_DSL_NOT_DELAYED_LINE;
    if (!calculated) return WL3_DSL_NOT_CALCULATED;
    return wl3_dsl_off_aim(aim, impact) ? WL3_DSL_REFUSE : WL3_DSL_CLEAR_LINE;
}

wl3_dsl_cast_verdict wl3_dsl_cast(int aiming_mode, bool delayed, wl3_dsl_point aim, wl3_dsl_point impact) {
    if (!wl3_dsl_off_aim(aim, impact)) return WL3_DSL_CAST_ON_AIM;
    return wl3_dsl_delayed_line(aiming_mode, delayed) ? WL3_DSL_CAST_MOVE_IMPACT : WL3_DSL_CAST_NOT_DELAYED_LINE;
}

bool wl3_dsl_repeat(wl3_dsl_recent *recent, const wl3_dsl_key *key, uint64_t now_ms) {
    for (unsigned i = 0; i < recent->used; ++i) {
        if (memcmp(&recent->key[i], key, sizeof(*key))) continue;
        if (now_ms - recent->ms[i] < WL3_DSL_REPEAT_MS) return true;
        recent->ms[i] = now_ms;
        return false;
    }
    recent->key[recent->next] = *key;
    recent->ms[recent->next] = now_ms;
    recent->next = (recent->next + 1u) % WL3_DSL_RECENT;
    if (recent->used < WL3_DSL_RECENT) ++recent->used;
    return false;
}
