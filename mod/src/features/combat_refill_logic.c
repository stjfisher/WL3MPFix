#include "combat_refill_logic.h"

bool wl3_rfl_refused_refill(int reason, bool refill) { return refill && reason == WL3_RFL_REASON_COMBAT; }

wl3_rfl_verdict wl3_rfl_decide(bool every_peer_on_options_wire) { return every_peer_on_options_wire ? WL3_RFL_LANDS : WL3_RFL_STANDS; }

int wl3_rfl_answer(wl3_rfl_verdict verdict, int reason) {
    switch (verdict) {
    case WL3_RFL_LANDS: return WL3_RFL_REASON_NONE;
    case WL3_RFL_STANDS: return reason;
    }
    return reason;
}
