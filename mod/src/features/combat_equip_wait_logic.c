#include "combat_equip_wait_logic.h"
#include <string.h>

const wl3_eqw_start wl3_eqw_completions[] = {
    {0xAACC30u, "InXile.UI.WL3.InventoryEquipmentSlot$$OnAsyncTakeDrop", "a drop on an inventory equipment slot", WL3_EQW_PLAYER},
    {0xAB0550u, "InXile.UI.WL3.InventoryUsableSlot$$OnAsyncTakeDrop", "a drop on an inventory usable slot", WL3_EQW_PLAYER},
    {0x9AF260u, "InXile.UI.WL3.TradeUsableSlotButton$$OnAsyncTakeDrop", "a drop on the merchant window's usable slot", WL3_EQW_PLAYER},
    {0xAB5D60u, "InXile.UI.WL3.InventoryWindow$$OnItemRemovedFromInventory", "an inventory double-click", WL3_EQW_PLAYER},
    {0xAB6250u, "InXile.UI.WL3.InventoryWindow$$OnItemsRemovedFromInventory", "an inventory double-click on a stack", WL3_EQW_PLAYER},
    {0xB87030u, "InXile.UI.WL3.EquipmentAccepter$$OnDroppedItemRemovedFromSourceInventory", "a drop on the paper doll", WL3_EQW_PLAYER},
    {0xCA39B0u, "InXile.UI.WL3.MerchantWindow.<>c__DisplayClass85_1$$<OnItemDroppedOnEquipmentSlot>b__1",
     "a purchase onto the merchant window's paper doll", WL3_EQW_PLAYER, &wl3_eqw_purchase},
    {0xD11840u, "InXile.UI.WL3.ItemContextWindow$$OnItemRemovedFromInventoryForEquipSecondary", "the item menu's Equip as secondary",
     WL3_EQW_PLAYER},
    {0xD11A70u, "InXile.UI.WL3.ItemContextWindow$$OnItemRemovedFromInventoryForEquip", "the item menu's Equip on a stack", WL3_EQW_PLAYER},
    {0xD11D10u, "InXile.UI.WL3.ItemContextWindow$$OnItemRemovedFromInventoryForEquip", "the item menu's Equip", WL3_EQW_PLAYER},
    {0xD17EE0u, "InXile.UI.WL3.ItemInfoWindow$$OnItemRemovedFromInventoryForEquip", "the item window's Equip", WL3_EQW_PLAYER},
    {0xD64CA0u, "Equipment.<>c__DisplayClass193_0$$<TryRefillConsumable>b__0", "the host's refill of a used-up consumable",
     WL3_EQW_REFILL},
};
const size_t wl3_eqw_completion_count = sizeof(wl3_eqw_completions) / sizeof(wl3_eqw_completions[0]);
const wl3_eqw_start wl3_eqw_purchase = {WL3_EQW_TRANSFER_RVA, "InXile.Merchants.PlayerToMerchantMoneyBasedTrade$$Transfer",
                                        "a purchase onto the merchant window's paper doll", WL3_EQW_PLAYER};

const wl3_eqw_start *wl3_eqw_completion_of(uint32_t rva) {
    for (size_t i = 0; i < wl3_eqw_completion_count; ++i)
        if (wl3_eqw_completions[i].rva == rva) return &wl3_eqw_completions[i];
    return NULL;
}

wl3_eqw_key wl3_eqw_key_make(wl3_eqw_key_kind kind, const char *text) {
    wl3_eqw_key key;
    memset(&key, 0, sizeof(key));
    key.kind = kind;
    if (text) strncpy_s(key.text, sizeof(key.text), text, _TRUNCATE);
    return key;
}
static bool same_text(const char *a, const char *b) { return b && !strncmp(a, b, WL3_EQW_KEY_TEXT - 1); }
static bool live(const wl3_eqw_chain *c, uint64_t now_ms) { return c->used && now_ms - c->step_ms < WL3_EQW_BOUND_MS; }

wl3_eqw_open_result wl3_eqw_open(wl3_eqw_book *book, const wl3_eqw_key *key, const wl3_eqw_start *start, uint64_t now_ms) {
    int slot = -1;
    if (!key->text[0]) return WL3_EQW_NO_ITEM;
    for (unsigned i = 0; i < WL3_EQW_CHAINS; ++i) {
        wl3_eqw_chain *c = &book->chain[i];
        if (live(c, now_ms) && c->step == WL3_EQW_TAKING && c->start == start->continues && c->key.kind == key->kind &&
            same_text(c->key.text, key->text)) {
            c->step_ms = now_ms;
            return WL3_EQW_JOINED;
        }
        if (!live(c, now_ms) && slot < 0) slot = (int)i;
    }
    if (slot < 0) return WL3_EQW_FULL;
    book->chain[slot] = (wl3_eqw_chain){true, WL3_EQW_TAKING, *key, start, now_ms};
    return WL3_EQW_OPENED;
}

static int oldest(const wl3_eqw_book *book, uint64_t now_ms, wl3_eqw_step step, wl3_eqw_key_kind kind, const char *text) {
    int found = -1;
    for (unsigned i = 0; i < WL3_EQW_CHAINS; ++i) {
        const wl3_eqw_chain *c = &book->chain[i];
        if (live(c, now_ms) && c->step == step && c->key.kind == kind && same_text(c->key.text, text) &&
            (found < 0 || c->step_ms < book->chain[found].step_ms))
            found = (int)i;
    }
    return found;
}
/* An exact uid first: a template chain only stands for an item that no uid chain names. */
static int matching(const wl3_eqw_book *book, uint64_t now_ms, wl3_eqw_step step, const char *uid, const char *template_name) {
    int slot = uid && uid[0] ? oldest(book, now_ms, step, WL3_EQW_BY_UID, uid) : -1;
    return slot >= 0 ? slot : oldest(book, now_ms, step, WL3_EQW_BY_TEMPLATE, template_name);
}
int wl3_eqw_equip_sent(wl3_eqw_book *book, const char *uid, const char *template_name, uint64_t now_ms) {
    int slot = matching(book, now_ms, WL3_EQW_TAKING, uid, template_name);
    if (slot < 0) return -1;
    book->chain[slot].step = WL3_EQW_EQUIPPING;
    if (uid && uid[0]) book->chain[slot].key = wl3_eqw_key_make(WL3_EQW_BY_UID, uid);
    book->chain[slot].step_ms = now_ms;
    return slot;
}
int wl3_eqw_applied(wl3_eqw_book *book, const char *uid, const char *template_name, uint64_t now_ms) {
    int slot = matching(book, now_ms, WL3_EQW_EQUIPPING, uid, template_name);
    if (slot >= 0) book->chain[slot].used = false;
    return slot;
}
int wl3_eqw_close(wl3_eqw_book *book, const wl3_eqw_key *key, uint64_t now_ms) {
    int slot = oldest(book, now_ms, WL3_EQW_TAKING, key->kind, key->text);
    if (slot >= 0) book->chain[slot].used = false;
    return slot;
}

unsigned wl3_eqw_in_flight(const wl3_eqw_book *book, uint64_t now_ms) {
    unsigned n = 0;
    for (unsigned i = 0; i < WL3_EQW_CHAINS; ++i) n += live(&book->chain[i], now_ms);
    return n;
}
const wl3_eqw_chain *wl3_eqw_oldest(const wl3_eqw_book *book, uint64_t now_ms) {
    const wl3_eqw_chain *first = NULL;
    for (unsigned i = 0; i < WL3_EQW_CHAINS; ++i)
        if (live(&book->chain[i], now_ms) && (!first || book->chain[i].step_ms < first->step_ms)) first = &book->chain[i];
    return first;
}
bool wl3_eqw_holding(const wl3_eqw_book *book) {
    for (unsigned k = 0; k < WL3_EQW_PRESSES; ++k)
        if (book->kept[k].used) return true;
    return false;
}

bool wl3_eqw_needs_requester(const wl3_eqw_book *book, uint64_t now_ms) { return wl3_eqw_holding(book) || wl3_eqw_in_flight(book, now_ms); }
wl3_eqw_awaited wl3_eqw_awaits(bool automatic, bool part_running, const wl3_eqw_ap_state *states, unsigned n, uint64_t now_ms) {
    wl3_eqw_awaited a;
    memset(&a, 0, sizeof(a));
    if (!automatic || !part_running || !states) return a;
    for (unsigned i = 0; i < n && a.n < WL3_EQW_AWAITED; ++i)
        if (states[i].taken < states[i].count) a.due[a.n++] = (wl3_eqw_due){states[i].net, states[i].count};
    a.on = a.n > 0;
    a.since_ms = now_ms;
    return a;
}
wl3_eqw_press wl3_eqw_gate(const wl3_eqw_book *book, uint64_t now_ms, bool in_combat, uintptr_t fight, bool awaits) {
    int kept;
    if (!in_combat) return WL3_EQW_SEND;
    if ((kept = wl3_eqw_kept_for(book, fight)) >= 0) {
        if (book->kept[kept].awaited.on) return awaits ? WL3_EQW_AWAIT_LATER : WL3_EQW_REPLACE;
        return awaits && book->kept[kept].automatic ? WL3_EQW_AWAIT_LATER : WL3_EQW_ALREADY;
    }
    if (!awaits && !wl3_eqw_in_flight(book, now_ms)) return WL3_EQW_SEND;
    for (unsigned k = 0; k < WL3_EQW_PRESSES; ++k)
        if (!book->kept[k].used) return WL3_EQW_KEEP;
    return WL3_EQW_NO_ROOM;
}
int wl3_eqw_kept_for(const wl3_eqw_book *book, uintptr_t fight) {
    for (unsigned k = 0; k < WL3_EQW_PRESSES; ++k)
        if (book->kept[k].used && book->kept[k].fight == fight) return (int)k;
    return -1;
}
int wl3_eqw_hold(wl3_eqw_book *book, uint64_t now_ms, uintptr_t fight, bool automatic) {
    for (unsigned k = 0; k < WL3_EQW_PRESSES; ++k)
        if (!book->kept[k].used) {
            memset(&book->kept[k], 0, sizeof(book->kept[k]));
            book->kept[k].used = true;
            book->kept[k].fight = fight;
            book->kept[k].held_ms = now_ms;
            book->kept[k].automatic = automatic;
            book->kept[k].equip_seen = wl3_eqw_in_flight(book, now_ms) > 0;
            return (int)k;
        }
    return -1;
}
void wl3_eqw_pressed_again(wl3_eqw_book *book, int kept, bool automatic) {
    if (kept >= 0 && kept < (int)WL3_EQW_PRESSES && !automatic) book->kept[kept].automatic = false;
}
void wl3_eqw_await(wl3_eqw_book *book, int kept, const wl3_eqw_awaited *awaited) {
    if (kept >= 0 && kept < (int)WL3_EQW_PRESSES && book->kept[kept].used && awaited && awaited->on) book->kept[kept].awaited = *awaited;
}
wl3_eqw_awaited wl3_eqw_drop(wl3_eqw_book *book, int kept) {
    wl3_eqw_awaited was = {0};
    if (kept < 0 || kept >= (int)WL3_EQW_PRESSES) return was;
    was = book->kept[kept].awaited;
    memset(&book->kept[kept], 0, sizeof(book->kept[kept]));
    return was;
}

wl3_eqw_stalled wl3_eqw_expire(wl3_eqw_book *book, uint64_t now_ms) {
    wl3_eqw_stalled out;
    uint64_t first_press = UINT64_MAX;
    memset(&out, 0, sizeof(out));
    for (unsigned k = 0; k < WL3_EQW_PRESSES; ++k)
        if (book->kept[k].used && book->kept[k].held_ms < first_press) first_press = book->kept[k].held_ms;
    for (unsigned i = 0; i < WL3_EQW_CHAINS; ++i) {
        wl3_eqw_chain *c = &book->chain[i];
        if (!c->used || live(c, now_ms)) continue;
        if (c->step_ms + WL3_EQW_BOUND_MS > first_press) out.chain[out.count++] = *c;
        c->used = false;
    }
    return out;
}

wl3_eqw_answer wl3_eqw_answer_step(wl3_eqw_book *book, unsigned kept, uint64_t now_ms, bool turn_still_ours, const uint32_t *taken,
                                   bool out_of_ap) {
    wl3_eqw_answer a;
    wl3_eqw_kept *k = kept < WL3_EQW_PRESSES ? &book->kept[kept] : NULL;
    bool answered = true;
    memset(&a, 0, sizeof(a));
    if (!k || !k->used || !k->awaited.on || !turn_still_ours || !taken) return a;
    a.awaited = k->awaited;
    a.waited_ms = now_ms - k->awaited.since_ms;
    for (unsigned i = 0; i < k->awaited.n; ++i) answered = answered && taken[i] >= k->awaited.due[i].count;
    if (answered) a.verdict = out_of_ap ? WL3_EQW_ANSWERED : WL3_EQW_ANSWERED_HAS_AP;
    else if (a.waited_ms >= WL3_EQW_ANSWER_BOUND_MS) a.verdict = out_of_ap ? WL3_EQW_UNANSWERED : WL3_EQW_UNANSWERED_HAS_AP;
    else a.verdict = WL3_EQW_AWAITING;
    if (a.verdict == WL3_EQW_ANSWERED_HAS_AP || a.verdict == WL3_EQW_UNANSWERED_HAS_AP) memset(k, 0, sizeof(*k));
    else if (a.verdict != WL3_EQW_AWAITING) k->awaited.on = false;
    return a;
}

wl3_eqw_settled wl3_eqw_settle(wl3_eqw_book *book, unsigned kept, uint64_t now_ms, bool turn_still_ours, bool repeat_still_ours,
                               bool acting, bool out_of_ap) {
    wl3_eqw_settled r = {WL3_EQW_IDLE, 0, false};
    wl3_eqw_kept *k = kept < WL3_EQW_PRESSES ? &book->kept[kept] : NULL;
    if (!k || !k->used) return r;
    r.held_for_ms = now_ms - k->held_ms;
    if (!turn_still_ours) {
        r.verdict = repeat_still_ours ? WL3_EQW_HAND_OVER : WL3_EQW_DROP;
    } else if (k->awaited.on) {
        r.verdict = WL3_EQW_WAIT;
    } else if (wl3_eqw_in_flight(book, now_ms)) {
        k->waiting_for_actions = false;
        k->equip_seen = true;
        r.verdict = WL3_EQW_WAIT;
    } else if (k->automatic && !out_of_ap) {
        r.verdict = WL3_EQW_DROP_HAS_AP;
    } else if (acting && (!k->automatic || k->equip_seen)) {
        if (!k->waiting_for_actions) {
            k->waiting_for_actions = true;
            k->actions_since_ms = now_ms;
            r.actions_wait_began = true;
        }
        r.verdict = now_ms - k->actions_since_ms < WL3_EQW_ACTING_BOUND_MS ? WL3_EQW_WAIT_ACTING : WL3_EQW_RELEASE_ACTING;
    } else {
        r.verdict = WL3_EQW_RELEASE;
    }
    if (r.verdict != WL3_EQW_WAIT && r.verdict != WL3_EQW_WAIT_ACTING) memset(k, 0, sizeof(*k));
    return r;
}
