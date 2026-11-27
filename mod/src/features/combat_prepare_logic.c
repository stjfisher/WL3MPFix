#include "combat_prepare_logic.h"

wl3_prepare_charge_action wl3_prepare_at_attack_charge(bool server, bool pending, int ap_left) {
    if (!server || !pending) return WL3_PREPARE_KEEP;
    return ap_left > 0 ? WL3_PREPARE_FIRE : WL3_PREPARE_NOTHING_LEFT;
}

bool wl3_prepare_net_clears(bool server, bool pending) { return server && pending; }

/* The lucky branches of AIAction_Attack, _Crouch, _Interact, _PathCar and _Reload.IsComplete and of AIAction_Path's
 * IsComplete and Shutdown. Pc.GetLuckyActionPoints calls it too, at a turn start (0x7F0082), where a Prepare would
 * spend the new turn's AP. */
bool wl3_prepare_lucky_completion(uint32_t lucky_call_return_rva) {
    switch (lucky_call_return_rva) {
    case 0xEB15B9u: case 0xEB35BAu: case 0xEB48FFu: case 0xEB6D61u: case 0xEB893Bu: case 0xEB8C9Du: case 0xEB9C17u:
        return true;
    default:
        return false;
    }
}

wl3_late_verdict wl3_prepare_late_verdict(const wl3_late_action *a) {
    if (a->lucky) return WL3_LATE_LEAVE;
    switch (a->kind) {
    case WL3_LATE_NO_CHARGE: return WL3_LATE_LEAVE;
    case WL3_LATE_COMPUTED: return WL3_LATE_UNCOVERED;
    case WL3_LATE_PATH: return a->charge > 0 ? WL3_LATE_CANCEL : WL3_LATE_LEAVE;
    case WL3_LATE_ATTACK:
        if (a->charge <= 0) return WL3_LATE_LEAVE;
        /* AIAction_Attack.Update plays an end-of-turn ability's effects before the attack starts, indexed by its
         * actionPoints - 1 (AbilityTemplate.PlayEndTurnEffectsByAp), so a 0 there throws. */
        return a->started || !a->ends_turn ? WL3_LATE_CANCEL : WL3_LATE_CANCEL_AT_CHARGE;
    }
    return WL3_LATE_LEAVE;
}

bool wl3_prepare_book_add(wl3_prepare_book *b, wl3_prepare_entry e) {
    for (unsigned i = 0; i < WL3_PREPARE_SLOTS; ++i)
        if (b->entry[i].pc == e.pc && b->entry[i].action == e.action) {
            b->entry[i] = e;
            return false;
        }
    b->entry[b->next] = e;
    b->next = (b->next + 1u) % WL3_PREPARE_SLOTS;
    return true;
}

bool wl3_prepare_book_has(const wl3_prepare_book *b, uintptr_t pc) {
    if (!pc) return false;
    for (unsigned i = 0; i < WL3_PREPARE_SLOTS; ++i)
        if (b->entry[i].pc == pc) return true;
    return false;
}

bool wl3_prepare_book_take(wl3_prepare_book *b, wl3_prepare_entry key) {
    if (!key.pc) return false;
    for (unsigned i = 0; i < WL3_PREPARE_SLOTS; ++i)
        if (b->entry[i].pc == key.pc && b->entry[i].action == key.action && b->entry[i].zone == key.zone) {
            b->entry[i] = (wl3_prepare_entry){0};
            return true;
        }
    return false;
}

void wl3_prepare_book_drop(wl3_prepare_book *b, uintptr_t pc) {
    if (!pc) return;
    for (unsigned i = 0; i < WL3_PREPARE_SLOTS; ++i)
        if (b->entry[i].pc == pc) b->entry[i] = (wl3_prepare_entry){0};
}
