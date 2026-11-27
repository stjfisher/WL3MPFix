/* combat_equip_wait: End Turn waits for this peer's equips in flight, with the rules and the chain they follow in
 * combat_equip_wait_logic.h (flags 0: every player count, single player included, host and guests, with or without a
 * shared phase; nothing goes on the wire).
 *
 * Every completion reaches Equipment.Equip(ItemData, int, bool), the hooked equip. On a guest the host has run the equip
 * on its own copy by the time its RPC arrives: NetworkIdentity.UNetStaticUpdate runs NetworkServer.Update, which sends
 * the RPC, before NetworkClient.UpdateClients, which applies it on the host's local client (docs/DECISIONS.md
 * t18-conversation-D3), so an End Turn sent after the RPC's arrival here reaches the host's server in a later update.
 * Every other peer gets the RPC before anything the End Turn causes, on the same ordered channel.
 *
 * The press is kept at combat_turnlog's gate on LocalPlayerPartyInput.CallCmdEndCombatTurn, which every End Turn on this
 * peer goes through (its five callers are the HUD button's two paths, Auto End Turn at 0 AP, the action bar, and the
 * coroutine that the input action handler InputManager.OnButtonDown starts). The kept presses are settled each frame from
 * NetworkCallbacks.LateUpdate, after UNET's update. That callback is UNET's own, on the UNETCallbacks object that
 * NetworkIdentity.OnRuntimeInitializeOnLoad makes with HideAndDontSave, so it runs every frame in every scene. While a
 * press is kept the settle makes no managed call and allocates nothing: it reads fields, and the IL2CPP runtime's
 * GC-handle and static-field calls. */
#include "../core/il2cpp.h"
#include "../game/players.h"
#include "ui_api.h"
#include "combat_equip_wait_logic.h"
#include "combat_move_sync_api.h"
#include "combat_phase_api.h"
#include "combat_turnlog_api.h"
#include "combat_turnlog_logic.h"
#include <stdio.h>
#include <string.h>

#define F(t, p, o) (*(t *)((unsigned char *)(p) + (o)))
#define OBJECT_NATIVE 0x10u
#define TARGETABLE_HP 0x38u
#define MOB_IN_COMBAT 0x84u
#define MOB_ZONE 0x88u
#define MOB_STATE 0x10Cu
#define MOB_AP 0x110u
#define MOB_ACTION_STATE 0x120u
#define MOB_FACTION 0x164u
#define PC_NEXT_ATTACK_FREE 0x454u
#define ACTION_DOING 3 /* Mob.CombatActionState.DoingAction */
#define ZONE_IN_COMBAT 0x4Au
#define ZONE_CURRENT 0xB4u
#define EQUIPMENT_MOB 0x80u
#define LOCAL_PARTY 0x68u
#define INVENTORY_ITEM_INSTANCE 0x20u
#define ITEM_UID 0x20u
#define DELEGATE_METHOD_PTR 0x10u
#define DELEGATE_TARGET 0x20u
#define REFILL_EQUIPMENT 0x10u
#define TRADE_CLOSURE_ITEM 0x20u
#define OBJECT_GET_NAME_RVA 0x2545130u
#define TEXT_MAX 256u
#define PARTY_MAX 64

/* InXile.SaveLoad.SaveDatas.ItemData, passed by value (dump/il2cpp.h); post-init checks uid's distance from templateName,
 * the two fields read. */
typedef struct {
    void *template_name;
    int32_t slot, ammo_loaded, quantity;
    void *uid;
    void *mods;
    bool locked_for_merchant;
    int32_t barter_level;
} wl3_eqw_item_data;
_Static_assert(offsetof(wl3_eqw_item_data, uid) == 0x18 && sizeof(wl3_eqw_item_data) == 0x30, "ItemData layout");

typedef void (*take_fn)(void *inventory, void *what, void *callback, const MethodInfo *m);
typedef void (*take_count_fn)(void *inventory, void *item_template, int32_t count, void *callback, const MethodInfo *m);
typedef void (*item_data_fn)(void *equipment, wl3_eqw_item_data data, int32_t slot, bool override_usables, const MethodInfo *m);
typedef void (*trade_done_fn)(void *closure, bool success, const MethodInfo *m);
typedef void (*tick_fn)(void *callbacks, const MethodInfo *m);
typedef void (*trade_fn)(void *window, void *item, void *to, void *from, int32_t count, void *on_success, const MethodInfo *m);
typedef void (*transfer_fn)(void *trade, void *from, void *to, void *item, int32_t count, void *on_done, const MethodInfo *m);

static wl3_feature combat_equip_wait;
static take_fn take_item_original, take_instance_original, take_template_original;
static take_count_fn take_count_original;
static item_data_fn equip_original, add_item_original;
static trade_done_fn trade_done_original;
static tick_fn tick_original;
static const MethodInfo *end_call_m, *name_m;
static Il2CppClass *game_class;
static FieldInfo *game_field;

static wl3_eqw_book book;
typedef enum { NO_OUTCOME, ANSWER_CAME, ANSWER_BOUND } wait_outcome;
typedef struct {
    uint32_t input, go, mob, zone, repeat_input, repeat_go, repeat_mob, requester, requester_net;
    int faction;
    bool turn_switched, repeat_automatic;
    wait_outcome outcome;
    uint64_t waited_ms;
    char awaited_text[200];
} kept_press;
static kept_press kept[WL3_EQW_PRESSES];
static void *drop_item;
static unsigned lines;
static wl3_turnlog_rate routine_rate;
static bool resend_automatic;

static uint64_t (*clock_override)(void);
static uint64_t now_ms(void) { return clock_override ? clock_override() : GetTickCount64(); }
static bool admit_line(void) {
    wl3_log_cap_verdict verdict = wl3_eqw_log_admit(lines);
    if (verdict == WL3_LOG_CAP_DROP) return false;
    ++lines;
    if (verdict == WL3_LOG_CAP_WRITE_LAST) wl3_log("combat_equip_wait: %u lines written, the limit; later lines are dropped", WL3_EQW_LOG_LIMIT);
    return true;
}
static const char *key_kind(const wl3_eqw_key *key) { return key->kind == WL3_EQW_BY_UID ? "uid" : "template"; }
static bool alive(void *object) { return object && F(void *, object, OBJECT_NATIVE); }
static bool own_equipment(void *equipment) {
    void *mob = equipment ? F(void *, equipment, EQUIPMENT_MOB) : NULL;
    return mob && F(int, mob, MOB_FACTION) == wl3_local_faction();
}

/* ---- the chains ---------------------------------------------------------------------------------------------- */
static wl3_eqw_key key_of_text(wl3_eqw_key_kind kind, void *string) {
    char text[TEXT_MAX];
    wl3_ui_utf8(string, text, sizeof(text));
    return wl3_eqw_key_make(kind, text);
}
static wl3_eqw_key key_of_instance(void *instance) { return key_of_text(WL3_EQW_BY_UID, instance ? F(void *, instance, ITEM_UID) : NULL); }
static wl3_eqw_key key_of_item(void *item) { return key_of_instance(item ? F(void *, item, INVENTORY_ITEM_INSTANCE) : NULL); }
static wl3_eqw_key key_of_template(void *item_template) {
    void *name = NULL;
    if (item_template && !wl3_ui_invoke_checked(name_m, item_template, NULL, &name)) name = NULL;
    return key_of_text(WL3_EQW_BY_TEMPLATE, name);
}
static void open_chain(wl3_eqw_key key, const wl3_eqw_start *start) {
    switch (wl3_eqw_open(&book, &key, start, now_ms())) {
    case WL3_EQW_OPENED: wl3_debug("combat_equip_wait: %s started (%s %s)", start->label, key_kind(&key), key.text); return;
    case WL3_EQW_JOINED: wl3_debug("combat_equip_wait: %s continues (%s %s)", start->label, key_kind(&key), key.text); return;
    case WL3_EQW_FULL:
        if (admit_line())
            wl3_log("combat_equip_wait: %u equips already in flight; End Turn won't wait for %s (%s %s)", WL3_EQW_CHAINS, start->label,
                    key_kind(&key), key.text);
        return;
    case WL3_EQW_NO_ITEM:
        if (admit_line()) wl3_log("combat_equip_wait: %s names no item (no %s); End Turn won't wait for it", start->label, key_kind(&key));
        return;
    }
}
static bool ours(const wl3_eqw_start *start, void *callback) {
    void *closure;
    switch (start->source) {
    case WL3_EQW_PLAYER: return true;
    case WL3_EQW_REFILL:
        closure = F(void *, callback, DELEGATE_TARGET);
        return closure && own_equipment(F(void *, closure, REFILL_EQUIPMENT));
    }
    return false;
}
static void take_started(void *callback, wl3_eqw_key (*key_of)(void *), void *what) {
    const wl3_eqw_start *start;
    if (!callback || !wl3_feature_active(&combat_equip_wait)) return;
    start = wl3_eqw_completion_of(wl3_rva_of(F(void *, callback, DELEGATE_METHOD_PTR)));
    if (start && ours(start, callback)) open_chain(key_of(what), start);
}
static void take_item_detour(void *inventory, void *item, void *callback, const MethodInfo *m) {
    take_started(callback, key_of_item, item);
    take_item_original(inventory, item, callback, m);
}
static void take_instance_detour(void *inventory, void *instance, void *callback, const MethodInfo *m) {
    take_started(callback, key_of_instance, instance);
    take_instance_original(inventory, instance, callback, m);
}
static void take_template_detour(void *inventory, void *item_template, void *callback, const MethodInfo *m) {
    take_started(callback, key_of_template, item_template);
    take_template_original(inventory, item_template, callback, m);
}
static void take_count_detour(void *inventory, void *item_template, int32_t count, void *callback, const MethodInfo *m) {
    take_started(callback, key_of_template, item_template);
    take_count_original(inventory, item_template, count, callback, m);
}

static void drop_trade(void *window, void *item, void *to, void *from, int32_t count, void *on_success, const MethodInfo *m) {
    void *outer = drop_item;
    drop_item = wl3_feature_active(&combat_equip_wait) ? item : NULL;
    __try {
        ((trade_fn)wl3_rva(WL3_EQW_TRADE_RVA))(window, item, to, from, count, on_success, m);
    } __finally {
        drop_item = outer;
    }
}
/* Opened before the call: Transfer can answer <Trade>b__0 from inside it. */
static void trade_transfer(void *trade, void *from, void *to, void *item, int32_t count, void *on_done, const MethodInfo *m) {
    if (drop_item && wl3_feature_active(&combat_equip_wait)) open_chain(key_of_item(item), &wl3_eqw_purchase);
    ((transfer_fn)wl3_rva(WL3_EQW_TRANSFER_RVA))(trade, from, to, item, count, on_done, m);
}
static void trade_done_detour(void *closure, bool success, const MethodInfo *m) {
    if (!success && closure && wl3_feature_active(&combat_equip_wait) && wl3_eqw_in_flight(&book, now_ms())) {
        wl3_eqw_key key = key_of_item(F(void *, closure, TRADE_CLOSURE_ITEM));
        if (wl3_eqw_close(&book, &key, now_ms()) >= 0) wl3_debug("combat_equip_wait: the purchase failed (uid %s); nothing is equipped", key.text);
    }
    trade_done_original(closure, success, m);
}
static bool own_item_data(void *equipment, const wl3_eqw_item_data *data, uint64_t now, char *uid, char *template_name) {
    if (!wl3_feature_active(&combat_equip_wait) || !wl3_eqw_in_flight(&book, now) || !own_equipment(equipment)) return false;
    wl3_ui_utf8(data->uid, uid, TEXT_MAX);
    wl3_ui_utf8(data->template_name, template_name, TEXT_MAX);
    return true;
}
static void equip_detour(void *equipment, wl3_eqw_item_data data, int32_t slot, bool override_usables, const MethodInfo *m) {
    char uid[TEXT_MAX], template_name[TEXT_MAX];
    uint64_t now = now_ms();
    if (own_item_data(equipment, &data, now, uid, template_name) && wl3_eqw_equip_sent(&book, uid, template_name, now) >= 0)
        wl3_debug("combat_equip_wait: the equip of %s (uid %s) to slot %d left", template_name, uid, slot);
    equip_original(equipment, data, slot, override_usables, m);
}
static void add_item_detour(void *equipment, wl3_eqw_item_data data, int32_t slot, bool override_usables, const MethodInfo *m) {
    char uid[TEXT_MAX], template_name[TEXT_MAX];
    uint64_t now = now_ms();
    if (own_item_data(equipment, &data, now, uid, template_name) && wl3_eqw_applied(&book, uid, template_name, now) >= 0)
        wl3_debug("combat_equip_wait: the equip of %s (uid %s) to slot %d arrived", template_name, uid, slot);
    add_item_original(equipment, data, slot, override_usables, m);
}

/* ---- the End Turn press ---------------------------------------------------------------------------------------- */
static void free_handles(const uint32_t *handles, size_t count) {
    for (size_t i = 0; i < count; ++i)
        if (handles[i]) wl3_gc_free(handles[i]);
}
static void free_press(const kept_press *k) {
    const uint32_t handles[] = {k->input, k->go, k->mob, k->zone, k->repeat_input, k->repeat_go, k->repeat_mob, k->requester};
    free_handles(handles, WL3_COUNT(handles));
}
static void forget_kept(unsigned i) {
    free_press(&kept[i]);
    memset(&kept[i], 0, sizeof(kept[i]));
}
static void log_kept(uint64_t now) {
    const wl3_eqw_chain *first = wl3_eqw_oldest(&book, now);
    if (first && admit_line())
        wl3_log("combat_equip_wait: End Turn kept while %u equips are in flight; the oldest is %s (%s %s), %llu ms since its last step",
                wl3_eqw_in_flight(&book, now), first->start->label, key_kind(&first->key), first->key.text,
                (unsigned long long)(now - first->step_ms));
}
static bool admit_routine(void) {
    unsigned dropped = 0;
    wl3_turnlog_verdict verdict = wl3_turnlog_rate_take(&routine_rate, now_ms(), &dropped);
    if (verdict == WL3_TURNLOG_DROP) return false;
    if (dropped) wl3_log("combat_equip_wait: %u routine Auto End Turn lines were dropped by their rate limit", dropped);
    if (verdict == WL3_TURNLOG_WRITE_LAST) wl3_log("combat_equip_wait: the routine Auto End Turn lines reach their limit after this one");
    return true;
}

/* ---- the player's characters --------------------------------------------------------------------------------- */
static bool local_party(void **items, int *n) {
    void *game = NULL, *party;
    if (!wl3_static_read(game_class, game_field, &game) || !game || !(party = F(void *, game, LOCAL_PARTY))) return false;
    *items = F(void *, party, 0x10);
    *n = F(int, party, 0x18);
    if (!*items || *n < 0 || (size_t)*n > F(size_t, *items, 0x18)) return false;
    if (*n > PARTY_MAX) *n = PARTY_MAX;
    return true;
}
static void *party_pc(void *items, int j) { return F(void *, items, 0x20 + (size_t)j * sizeof(void *)); }
/* EndTurnButtonContainerElement.LocalPcsHavePendingCombatActionsInZone (0xB7F4F0), the HUD End Turn's wait, read from
 * the fields its calls read: Game.localParty's living characters in the fight, one of them DoingAction. */
static bool acting_in(void *zone) {
    void *items;
    int n;
    if (!zone || !local_party(&items, &n)) return false;
    for (int j = 0; j < n; ++j) {
        void *pc = party_pc(items, j);
        if (alive(pc) && F(bool, pc, MOB_IN_COMBAT) && F(void *, pc, MOB_ZONE) == zone && F(int, pc, MOB_ACTION_STATE) == ACTION_DOING) return true;
    }
    return false;
}
typedef enum { PARTY_OUT_OF_AP, PARTY_HAS_AP, PARTY_UNREADABLE } party_ap;
/* Pc.AreAllLocalCharactersOutOfAP (0x7E92D0), Auto End Turn's own test, read from the fields it reads
 * (re/out/s9i15_ap1.c): no character of Game.localParty with HP, with AP or a free attack, in combat (Mob.get_isInCombat
 * at 0x836F30: inCombat and a live combatZone) and standing. Its Kodiak branch is the host's (faction 0), which never
 * awaits an answer. */
static party_ap party_out_of_ap(void) {
    void *items;
    int n;
    if (!local_party(&items, &n)) return PARTY_UNREADABLE;
    for (int j = 0; j < n; ++j) {
        void *pc = party_pc(items, j);
        if (pc && F(int, pc, TARGETABLE_HP) > 0 && (F(int, pc, MOB_AP) > 0 || F(bool, pc, PC_NEXT_ATTACK_FREE)) && F(bool, pc, MOB_IN_COMBAT) &&
            alive(F(void *, pc, MOB_ZONE)) && !F(unsigned char, pc, MOB_STATE))
            return PARTY_HAS_AP;
    }
    return PARTY_OUT_OF_AP;
}
/* The requester first, so it is awaited even when the party can't be read. */
static wl3_eqw_awaited own_answers(void *mob, void *zone, uint32_t *requester_net, uint64_t now) {
    wl3_eqw_ap_state states[WL3_EQW_AWAITED];
    wl3_ms_ap_answer a;
    unsigned n = 0;
    void *items;
    int count;
    *requester_net = 0;
    if (wl3_move_sync_ap_answer(mob, &a)) {
        *requester_net = a.net;
        states[n++] = (wl3_eqw_ap_state){a.net, a.count, a.taken};
    }
    if (local_party(&items, &count))
        for (int j = 0; j < count && n < WL3_EQW_AWAITED; ++j) {
            void *pc = party_pc(items, j);
            if (pc && pc != mob && F(bool, pc, MOB_IN_COMBAT) && F(void *, pc, MOB_ZONE) == zone && wl3_move_sync_ap_answer(pc, &a))
                states[n++] = (wl3_eqw_ap_state){a.net, a.count, a.taken};
        }
    return wl3_eqw_awaits(true, wl3_combat_phase_acting(zone, wl3_local_faction()) == 1, states, n, now);
}
static void describe_awaited(const wl3_eqw_awaited *a, const uint32_t *taken, char *out, size_t size) {
    size_t used = 0;
    out[0] = 0;
    for (unsigned i = 0; i < a->n; ++i) {
        int w = taken ? snprintf(out + used, size - used, "%snet=%u at rpc count %u (taken %u)", i ? ", " : "", a->due[i].net, a->due[i].count, taken[i])
                      : snprintf(out + used, size - used, "%snet=%u at rpc count %u", i ? ", " : "", a->due[i].net, a->due[i].count);
        if (w < 0 || (size_t)w >= size - used) break;
        used += (size_t)w;
    }
}

/* ---- the press, continued ------------------------------------------------------------------------------------ */
static void await_answer(int slot, void *mob, uint32_t net, const wl3_eqw_awaited *awaited, bool later) {
    kept_press *k = &kept[slot];
    char text[200];
    if (k->requester) wl3_gc_free(k->requester);
    k->requester = wl3_gc_target(k->mob) == mob ? 0u : wl3_gc_handle((Il2CppObject *)mob, 0);
    k->requester_net = net;
    k->outcome = NO_OUTCOME;
    wl3_eqw_await(&book, slot, awaited);
    describe_awaited(awaited, NULL, text, sizeof(text));
    wl3_debug("combat_equip_wait: Auto End Turn for net=%u %s at AP %d: it waits for the host's AP push for %s, at most %u ms", net,
              later ? "again, while one is kept for its fight," : "held", F(int, mob, MOB_AP), text, WL3_EQW_ANSWER_BOUND_MS);
}
static bool keep(void *input, void *go, void *mob, void *zone, uint64_t now, bool automatic, const wl3_eqw_awaited *awaited, uint32_t net) {
    uint32_t h[4] = {wl3_gc_handle((Il2CppObject *)input, 0), wl3_gc_handle((Il2CppObject *)go, 0), wl3_gc_handle((Il2CppObject *)mob, 0),
                     wl3_gc_handle((Il2CppObject *)zone, 0)};
    int slot = h[0] && h[1] && h[2] && h[3] ? wl3_eqw_hold(&book, now, (uintptr_t)zone, automatic) : -1;
    if (slot < 0) {
        free_handles(h, WL3_COUNT(h));
        if (admit_line()) wl3_log("combat_equip_wait: no GC handle to keep the End Turn press; it goes out now");
        return false;
    }
    kept[slot] = (kept_press){.input = h[0], .go = h[1], .mob = h[2], .zone = h[3], .requester_net = net, .faction = wl3_local_faction()};
    if (awaited->on) await_answer(slot, mob, net, awaited, false);
    log_kept(now);
    return true;
}
static void keep_repeat(void *input, void *go, void *mob, void *zone, bool automatic) {
    int slot = wl3_eqw_kept_for(&book, (uintptr_t)zone);
    kept_press *k = slot >= 0 ? &kept[slot] : NULL;
    uint32_t h[3];
    if (!k || wl3_gc_target(k->mob) == mob) return;
    h[0] = wl3_gc_handle((Il2CppObject *)input, 0);
    h[1] = wl3_gc_handle((Il2CppObject *)go, 0);
    h[2] = wl3_gc_handle((Il2CppObject *)mob, 0);
    if (!h[0] || !h[1] || !h[2]) {
        free_handles(h, WL3_COUNT(h));
        return;
    }
    {
        const uint32_t old[] = {k->repeat_input, k->repeat_go, k->repeat_mob};
        free_handles(old, WL3_COUNT(old));
    }
    k->repeat_input = h[0];
    k->repeat_go = h[1];
    k->repeat_mob = h[2];
    k->repeat_automatic = automatic;
}
static void replace_kept(int slot, uint64_t now) {
    uint64_t held_for = now - book.kept[slot].held_ms;
    uint32_t net = kept[slot].requester_net;
    wl3_eqw_awaited was = wl3_eqw_drop(&book, slot);
    char text[200];
    forget_kept((unsigned)slot);
    describe_awaited(&was, NULL, text, sizeof(text));
    if (admit_line())
        wl3_log("combat_equip_wait: the held Auto End Turn for net=%u (awaiting the host's AP push for %s) was dropped after %llu ms: another "
                "End Turn press for its fight replaces it",
                net, text, (unsigned long long)held_for);
}
static bool keep_end_call(void *input, void *mob_object, bool automatic) {
    void *mob, *zone;
    uint64_t now;
    wl3_eqw_awaited awaited;
    uint32_t net = 0;
    int slot;
    bool guest_auto;
    if (!wl3_feature_active(&combat_equip_wait)) return false;
    guest_auto = (automatic || resend_automatic) && wl3_move_sync_ap_pushes_here();
    now = now_ms();
    if (!wl3_eqw_needs_requester(&book, now) && !guest_auto) return false;
    mob = mob_object && input ? wl3_ui_component(mob_object, "", "Mob") : NULL;
    zone = mob ? F(void *, mob, MOB_ZONE) : NULL;
    guest_auto = guest_auto && zone && wl3_combat_phase_acting(zone, wl3_local_faction()) == 1;
    memset(&awaited, 0, sizeof(awaited));
    if (guest_auto) awaited = own_answers(mob, zone, &net, now);
    switch (wl3_eqw_gate(&book, now, zone && F(bool, zone, ZONE_IN_COMBAT), (uintptr_t)zone, awaited.on)) {
    case WL3_EQW_SEND: return false;
    case WL3_EQW_ALREADY:
        slot = wl3_eqw_kept_for(&book, (uintptr_t)zone);
        keep_repeat(input, mob_object, mob, zone, guest_auto);
        wl3_eqw_pressed_again(&book, slot, guest_auto);
        if (!guest_auto && slot >= 0) kept[slot].outcome = NO_OUTCOME;
        wl3_debug("combat_equip_wait: End Turn pressed again for the fight it is kept for; nothing more is sent");
        return true;
    case WL3_EQW_NO_ROOM:
        if (admit_line())
            wl3_log("combat_equip_wait: %u End Turn presses are kept already; this one, for another fight, goes out now", WL3_EQW_PRESSES);
        return false;
    case WL3_EQW_KEEP: return keep(input, mob_object, mob, zone, now, guest_auto, &awaited, net);
    case WL3_EQW_AWAIT_LATER:
        slot = wl3_eqw_kept_for(&book, (uintptr_t)zone);
        keep_repeat(input, mob_object, mob, zone, guest_auto);
        await_answer(slot, mob, net, &awaited, true);
        return true;
    case WL3_EQW_REPLACE:
        replace_kept(wl3_eqw_kept_for(&book, (uintptr_t)zone), now);
        return keep_end_call(input, mob_object, automatic);
    }
    return false;
}

/* ---- the turn ---------------------------------------------------------------------------------------------------- */
static void note_turn_switch(void *zone) {
    int slot = wl3_feature_active(&combat_equip_wait) ? wl3_eqw_kept_for(&book, (uintptr_t)zone) : -1;
    if (slot >= 0) kept[slot].turn_switched = true;
}
/* A turn switch in a kept press's fight since the press tells a later turn of the same faction apart, which
 * CombatZone.round can't on a guest: the base game writes it only in the host's SwitchToNextGroup_Server, and
 * identity_rounds' three-player mirror of it lands up to a second late. The turn test is CombatZone.IsLocalPlayersTurn's
 * own (WastelandNetworkManager's faction, read at the press, against currentFaction) without its managed call. */
static const char *turn_ended(void *mob, void *zone, const kept_press *k) {
    int phase;
    if (!alive(zone) || !alive(mob)) return "its character or its fight is gone";
    if (F(void *, mob, MOB_ZONE) != zone) return "its character left the fight";
    if (!F(bool, zone, ZONE_IN_COMBAT)) return "its fight ended";
    if (k->turn_switched) return "its fight's turn switched";
    phase = wl3_combat_phase_acting(zone, k->faction);
    if (phase >= 0) return phase == 1 ? NULL : "this player isn't acting in its fight's shared turn";
    return F(int, zone, ZONE_CURRENT) == k->faction ? NULL : "its fight's turn is another faction's";
}

/* ---- each frame ------------------------------------------------------------------------------------------------ */
/* The slot is cleared before the call: on the host the call runs CmdEndCombatTurn at once, which can keep another press
 * in it. */
static bool send_from(unsigned i, bool repeat) {
    kept_press k = kept[i];
    void *input, *args[1];
    bool sent;
    memset(&kept[i], 0, sizeof(kept[i]));
    input = wl3_gc_target(repeat ? k.repeat_input : k.input);
    args[0] = wl3_gc_target(repeat ? k.repeat_go : k.go);
    sent = input && args[0] && wl3_ui_invoke_checked(end_call_m, input, args, NULL);
    free_press(&k);
    return sent;
}
static int requester_ap(const kept_press *k) {
    void *mob = wl3_gc_target(k->requester ? k->requester : k->mob);
    return alive(mob) ? F(int, mob, MOB_AP) : -1;
}
/* The core has let the press go and nothing is in flight, so the send passes the gate it goes back through. */
static void send_kept(unsigned i, uint64_t held_for, bool still_acting) {
    kept_press k = kept[i];
    int ap = requester_ap(&k);
    bool sent = send_from(i, false);
    if (sent && k.outcome == ANSWER_CAME) {
        if (admit_routine())
            wl3_log("combat_equip_wait: Auto End Turn for net=%u went out %llu ms after it was pressed: the host's AP push came after %llu ms "
                    "(%s), AP %d, and this player is out of AP",
                    k.requester_net, (unsigned long long)held_for, (unsigned long long)k.waited_ms, k.awaited_text, ap);
        return;
    }
    if (!admit_line()) return;
    if (!sent) wl3_log("combat_equip_wait: sending the kept End Turn failed after %llu ms", (unsigned long long)held_for);
    else if (k.outcome == ANSWER_BOUND)
        wl3_log("combat_equip_wait: Auto End Turn for net=%u went out at the %u ms bound, %llu ms after it was pressed: no AP push came for "
                "%s; AP %d here, and this player is out of AP",
                k.requester_net, WL3_EQW_ANSWER_BOUND_MS, (unsigned long long)held_for, k.awaited_text, ap);
    else if (still_acting)
        wl3_log("combat_equip_wait: the kept End Turn went out %llu ms after it was pressed, while its fight's actions ran on past "
                "the %u ms bound", (unsigned long long)held_for, WL3_EQW_ACTING_BOUND_MS);
    else wl3_log("combat_equip_wait: the kept End Turn went out %llu ms after it was pressed", (unsigned long long)held_for);
}
static void log_has_ap(const char *when, uint32_t net, int ap, party_ap party, uint64_t waited, const char *awaited_text) {
    if (!admit_line()) return;
    if (party == PARTY_UNREADABLE)
        wl3_log("combat_equip_wait: Auto End Turn for net=%u was dropped %s, %llu ms after it was pressed: this player's characters couldn't be "
                "read (Game.instance or Game.localParty), so whether they have AP is unknown",
                net, when, (unsigned long long)waited);
    else
        wl3_log("combat_equip_wait: Auto End Turn for net=%u was dropped %s, %llu ms after it was pressed%s%s%s: AP %d, and this player has "
                "AP left",
                net, when, (unsigned long long)waited, awaited_text ? " (" : "", awaited_text ? awaited_text : "", awaited_text ? ")" : "", ap);
}
static bool answer_settled(unsigned i, uint64_t now, bool turn_ours, party_ap party) {
    kept_press *k = &kept[i];
    uint32_t taken[WL3_EQW_AWAITED] = {0}, net = k->requester_net;
    int ap = requester_ap(k);
    char text[200];
    wl3_eqw_answer a;
    for (unsigned j = 0; j < book.kept[i].awaited.n; ++j) taken[j] = wl3_move_sync_ap_taken(book.kept[i].awaited.due[j].net);
    a = wl3_eqw_answer_step(&book, i, now, turn_ours, taken, party == PARTY_OUT_OF_AP);
    switch (a.verdict) {
    case WL3_EQW_NOT_AWAITING: return true;
    case WL3_EQW_AWAITING: return false;
    case WL3_EQW_ANSWERED:
    case WL3_EQW_UNANSWERED:
        k->outcome = a.verdict == WL3_EQW_ANSWERED ? ANSWER_CAME : ANSWER_BOUND;
        k->waited_ms = a.waited_ms;
        describe_awaited(&a.awaited, taken, k->awaited_text, sizeof(k->awaited_text));
        return true;
    case WL3_EQW_ANSWERED_HAS_AP:
    case WL3_EQW_UNANSWERED_HAS_AP:
        forget_kept(i);
        describe_awaited(&a.awaited, taken, text, sizeof(text));
        log_has_ap(a.verdict == WL3_EQW_ANSWERED_HAS_AP ? "once the host's AP push came" : "at the bound, with no AP push", net, ap, party,
                   a.waited_ms, text);
        return false;
    }
    return false;
}
static void settle_kept(unsigned i, uint64_t now) {
    void *zone = wl3_gc_target(kept[i].zone);
    const char *later = kept[i].repeat_mob ? turn_ended(wl3_gc_target(kept[i].repeat_mob), zone, &kept[i]) : NULL;
    const char *ended = turn_ended(wl3_gc_target(kept[i].mob), zone, &kept[i]);
    bool automatic = book.kept[i].automatic;
    party_ap party = automatic ? party_out_of_ap() : PARTY_OUT_OF_AP;
    wl3_eqw_settled r;
    bool sent;
    if (book.kept[i].awaited.on && !answer_settled(i, now, !ended, party)) return;
    r = wl3_eqw_settle(&book, i, now, !ended, kept[i].repeat_mob && !later, acting_in(zone), party == PARTY_OUT_OF_AP);
    switch (r.verdict) {
    case WL3_EQW_IDLE:
    case WL3_EQW_WAIT: return;
    case WL3_EQW_WAIT_ACTING:
        if (r.actions_wait_began && admit_line())
            wl3_log("combat_equip_wait: the equips have applied; the kept End Turn waits for its fight's actions to finish (at most %u ms)",
                    WL3_EQW_ACTING_BOUND_MS);
        return;
    case WL3_EQW_RELEASE: send_kept(i, r.held_for_ms, false); return;
    case WL3_EQW_RELEASE_ACTING: send_kept(i, r.held_for_ms, true); return;
    case WL3_EQW_DROP:
        forget_kept(i);
        if (admit_line())
            wl3_log("combat_equip_wait: a kept End Turn was dropped after %llu ms: %s%s%s", (unsigned long long)r.held_for_ms, ended,
                    later ? "; the later press's: " : "", later ? later : "");
        return;
    case WL3_EQW_DROP_HAS_AP:
        log_has_ap("at its release", kept[i].requester_net, requester_ap(&kept[i]), party, r.held_for_ms, NULL);
        forget_kept(i);
        return;
    case WL3_EQW_HAND_OVER:
        resend_automatic = automatic && kept[i].repeat_automatic;
        if (admit_line())
            wl3_log("combat_equip_wait: a kept End Turn's character left its fight's turn after %llu ms; the later press there goes "
                    "through its own decision%s", (unsigned long long)r.held_for_ms, resend_automatic ? " as Auto End Turn" : "");
        sent = send_from(i, true);
        resend_automatic = false;
        if (!sent && admit_line()) wl3_log("combat_equip_wait: sending the later End Turn press failed");
        return;
    }
}
static void settle(uint64_t now) {
    wl3_eqw_stalled stalled = wl3_eqw_expire(&book, now);
    unsigned left = wl3_eqw_in_flight(&book, now);
    for (unsigned i = 0; i < stalled.count; ++i) {
        const wl3_eqw_chain *c = &stalled.chain[i];
        if (!admit_line()) break;
        if (left)
            wl3_log("combat_equip_wait: %s (%s %s) went %u ms without its next step here; End Turn no longer waits for it, and "
                    "still waits for %u other equips", c->start->label, key_kind(&c->key), c->key.text, WL3_EQW_BOUND_MS, left);
        else
            wl3_log("combat_equip_wait: %s (%s %s) went %u ms without its next step here; End Turn no longer waits for it",
                    c->start->label, key_kind(&c->key), c->key.text, WL3_EQW_BOUND_MS);
    }
    for (unsigned i = 0; i < WL3_EQW_PRESSES; ++i)
        if (book.kept[i].used) settle_kept(i, now);
}
static void tick_detour(void *callbacks, const MethodInfo *m) {
    tick_original(callbacks, m);
    if (wl3_feature_active(&combat_equip_wait) && wl3_eqw_holding(&book)) settle(now_ms());
}

/* ---- sites ----------------------------------------------------------------------------------------------------- */
/* Each window runs from the entry through the method's first `cmp byte [rip+...],0` (its initialisation test), which
 * makes the two identical AsyncTake prologues unique. */
static const unsigned char take_item_expected[] = {0x48, 0x89, 0x5c, 0x24, 0x10, 0x48, 0x89, 0x74, 0x24, 0x18, 0x48, 0x89,
                                                   0x7c, 0x24, 0x20, 0x55, 0x48, 0x8d, 0x6c, 0x24, 0xa9, 0x48, 0x81, 0xec,
                                                   0x90, 0x00, 0x00, 0x00, 0x80, 0x3d, 0x9a, 0xd8, 0xe6, 0x02, 0x00};
static const unsigned char take_instance_expected[] = {0x48, 0x89, 0x5c, 0x24, 0x10, 0x48, 0x89, 0x74, 0x24, 0x18, 0x48, 0x89,
                                                       0x7c, 0x24, 0x20, 0x55, 0x48, 0x8d, 0x6c, 0x24, 0xa9, 0x48, 0x81, 0xec,
                                                       0x90, 0x00, 0x00, 0x00, 0x80, 0x3d, 0xb2, 0xd2, 0xe6, 0x02, 0x00};
static const unsigned char take_template_expected[] = {0x48, 0x89, 0x5c, 0x24, 0x10, 0x48, 0x89, 0x74, 0x24, 0x18, 0x57,
                                                       0x48, 0x83, 0xec, 0x30, 0x80, 0x3d, 0xc0, 0xd4, 0xe6, 0x02, 0x00};
static const unsigned char take_count_expected[] = {0x48, 0x89, 0x5c, 0x24, 0x10, 0x48, 0x89, 0x6c, 0x24, 0x18, 0x48, 0x89, 0x74, 0x24,
                                                    0x20, 0x57, 0x48, 0x83, 0xec, 0x30, 0x80, 0x3d, 0xdc, 0xd6, 0xe6, 0x02, 0x00};
static const unsigned char equip_expected[] = {0x48, 0x89, 0x5c, 0x24, 0x08, 0x48, 0x89, 0x6c, 0x24, 0x10, 0x48, 0x89, 0x74, 0x24,
                                               0x18, 0x57, 0x48, 0x83, 0xec, 0x60, 0x80, 0x3d, 0xfe, 0xc9, 0xf1, 0x02, 0x00};
static const unsigned char add_item_expected[] = {0x48, 0x89, 0x5c, 0x24, 0x08, 0x48, 0x89, 0x6c, 0x24, 0x10, 0x48, 0x89,
                                                  0x74, 0x24, 0x18, 0x48, 0x89, 0x7c, 0x24, 0x20, 0x41, 0x56, 0x48, 0x83,
                                                  0xec, 0x60, 0x80, 0x3d, 0x53, 0x0a, 0xf1, 0x02, 0x00};
static const unsigned char trade_done_expected[] = {0x48, 0x89, 0x5c, 0x24, 0x08, 0x57, 0x48, 0x83, 0xec,
                                                    0x20, 0x80, 0x3d, 0x0e, 0xe9, 0xf3, 0x02, 0x00};
/* sub rsp,28h; cmp byte [rip+...],0; jne: the stolen cmp is relocated. */
static const unsigned char tick_expected[] = {0x48, 0x83, 0xec, 0x28, 0x80, 0x3d, 0x3e, 0xd8, 0xe8, 0x01, 0x00, 0x75, 0x12};
static const wl3_fixup tick_fixups[] = {{6, 11, WL3_RIP32}};
#define HOOK(name, rva, stolen) \
    {{"combat_equip_wait." #name, rva, name##_expected, NULL, sizeof(name##_expected), NULL, 0}, stolen, (void *)name##_detour, &name##_original}
static const wl3_hook hooks[] = {
    HOOK(take_item, WL3_EQW_TAKE_ITEM_RVA, 5),
    HOOK(take_instance, WL3_EQW_TAKE_INSTANCE_RVA, 5),
    HOOK(take_template, WL3_EQW_TAKE_TEMPLATE_RVA, 5),
    HOOK(take_count, WL3_EQW_TAKE_COUNT_RVA, 5),
    HOOK(equip, WL3_EQW_EQUIP_RVA, 5),
    HOOK(add_item, WL3_EQW_ADD_ITEM_RVA, 5),
    HOOK(trade_done, WL3_EQW_TRADE_DONE_RVA, 5),
    {{"combat_equip_wait.tick", WL3_EQW_TICK_RVA, tick_expected, NULL, sizeof(tick_expected), tick_fixups, WL3_COUNT(tick_fixups)}, 11,
     (void *)tick_detour, &tick_original},
};
/* OnItemDroppedOnEquipmentSlot, VA 0x180A61654..0x180A6167C: Trade's arguments (the method NULL, from, the success
 * callback, to, the item, the count, this), call MerchantWindow.Trade, mov r12,[rsp+70h]. */
static const unsigned char drop_trade_expected[] = {0x48, 0xc7, 0x44, 0x24, 0x30, 0x00, 0x00, 0x00, 0x00, 0x4d, 0x8b, 0xcf, 0x48, 0x89,
                                                    0x5c, 0x24, 0x28, 0x4d, 0x8b, 0xc4, 0x48, 0x8b, 0xd5, 0x89, 0x7c, 0x24, 0x20, 0x49,
                                                    0x8b, 0xce, 0xe8, 0x19, 0x1c, 0x00, 0x00, 0x4c, 0x8b, 0x64, 0x24, 0x70};
static const wl3_fixup drop_trade_fixups[] = {{31, 35, WL3_REL32}};
/* Trade, VA 0x180A63496..0x180A634BD: Transfer's arguments, call PlayerToMerchantMoneyBasedTrade.Transfer, mov
 * r14,[rsp+78h]. */
static const unsigned char trade_transfer_expected[] = {0x33, 0xd2, 0x4d, 0x8b, 0xce, 0x48, 0x89, 0x54, 0x24, 0x30, 0x4d, 0x8b, 0xc4,
                                                        0x48, 0x89, 0x74, 0x24, 0x28, 0x48, 0x8b, 0xd5, 0x48, 0x8b, 0xcb, 0x44, 0x89,
                                                        0x7c, 0x24, 0x20, 0xe8, 0x28, 0xad, 0x6b, 0x00, 0x4c, 0x8b, 0x74, 0x24, 0x78};
static const wl3_fixup trade_transfer_fixups[] = {{30, 34, WL3_REL32}};
static const wl3_patch patches[] = {
    {{"combat_equip_wait.drop_trade", 0xA61654u, drop_trade_expected, NULL, sizeof(drop_trade_expected), drop_trade_fixups,
      WL3_COUNT(drop_trade_fixups)},
     30, 5, WL3_CALL, NULL, 0, (void *)drop_trade},
    {{"combat_equip_wait.trade_transfer", 0xA63496u, trade_transfer_expected, NULL, sizeof(trade_transfer_expected),
      trade_transfer_fixups, WL3_COUNT(trade_transfer_fixups)},
     29, 5, WL3_CALL, NULL, 0, (void *)trade_transfer},
};
static const wl3_offset_check offsets[] = {
    {"UnityEngine", "Object", "m_CachedPtr", OBJECT_NATIVE},
    {"", "Targetable", "hp", TARGETABLE_HP},
    {"", "Mob", "inCombat", MOB_IN_COMBAT},
    {"", "Mob", "combatZone", MOB_ZONE},
    {"", "Mob", "<mobState>k__BackingField", MOB_STATE},
    {"", "Mob", "actionPoints", MOB_AP},
    {"", "Mob", "combatActionState", MOB_ACTION_STATE},
    {"", "Mob", "faction", MOB_FACTION},
    {"", "Pc", "nextAttackFree", PC_NEXT_ATTACK_FREE},
    {"", "CombatZone", "inCombat", ZONE_IN_COMBAT},
    {"", "CombatZone", "currentFaction", ZONE_CURRENT},
    {"", "Equipment", "mob", EQUIPMENT_MOB},
    {"", "Game", "localParty", LOCAL_PARTY},
    {"InXile.Inventory", "InventoryItem", "instance", INVENTORY_ITEM_INSTANCE},
    {"", "ItemInstance", "uid", ITEM_UID},
    {"System", "Delegate", "method_ptr", DELEGATE_METHOD_PTR},
    {"System", "Delegate", "m_target", DELEGATE_TARGET},
    {"", "Equipment.<>c__DisplayClass193_0", "<>4__this", REFILL_EQUIPMENT},
    {"InXile.UI.WL3", "MerchantWindow.<>c__DisplayClass82_0", "inventoryItem", TRADE_CLOSURE_ITEM},
};
/* A value type's field offsets may come with the boxed object header included, so the check is the fields' distance
 * from templateName, which starts the struct. */
static bool item_data_resolved(void) {
    Il2CppClass *data = wl3_class("InXile.SaveLoad.SaveDatas", "ItemData");
    ptrdiff_t name = data ? wl3_field_offset(data, "templateName") : -1, uid = data ? wl3_field_offset(data, "uid") : -1;
    return (name == 0 || name == 0x10) && uid - name == (ptrdiff_t)offsetof(wl3_eqw_item_data, uid);
}
static int post(void) {
    bool party;
    end_call_m = wl3_ui_method_rva(wl3_class("", "LocalPlayerPartyInput"), "CallCmdEndCombatTurn", WL3_EQW_END_CALL_RVA);
    name_m = wl3_ui_method_rva(wl3_class("UnityEngine", "Object"), "get_name", OBJECT_GET_NAME_RVA);
    game_class = wl3_class("", "Game");
    game_field = game_class ? wl3_static_field(game_class, "instance") : NULL;
    party = game_class && wl3_list_field_layout_ok(game_class, "localParty");
    if (!end_call_m || !name_m || !item_data_resolved() || !game_field || !party) {
        wl3_log("combat_equip_wait post_init FAIL: LocalPlayerPartyInput.CallCmdEndCombatTurn=%p at RVA 0x%X, "
                "UnityEngine.Object.get_name=%p at RVA 0x%X, ItemData.uid %s, Game.instance %s, Game.localParty %s; End Turn "
                "doesn't wait for equips in flight",
                (const void *)end_call_m, WL3_EQW_END_CALL_RVA, (const void *)name_m, OBJECT_GET_NAME_RVA,
                item_data_resolved() ? "where expected" : "not where expected", game_field ? "found" : "not found",
                party ? "a List" : "not a List");
        return 0;
    }
    wl3_combat_turnlog_set_end_call_gate(keep_end_call);
    /* combat_phase isn't a dependency, so that its failure doesn't turn the wait off: with no switch seen, a kept press
     * is judged by its fight's turn each frame. */
    wl3_combat_phase_set_switch_observer(note_turn_switch);
    wl3_log("combat_equip_wait ready: End Turn waits for this peer's equips in flight (%zu take completions and the merchant "
            "doll's purchase), %u ms per step, and then for its fight's actions, at most %u ms; a guest's Auto End Turn waits for the "
            "host's AP push, at most %u ms",
            wl3_eqw_completion_count, WL3_EQW_BOUND_MS, WL3_EQW_ACTING_BOUND_MS, WL3_EQW_ANSWER_BOUND_MS);
    return 1;
}
static const char *const deps[] = {"ui_api", "combat_turnlog"};
static wl3_feature combat_equip_wait = {"combat_equip_wait", 0, patches, WL3_COUNT(patches), hooks, WL3_COUNT(hooks), offsets,
                                        WL3_COUNT(offsets), post, deps, WL3_COUNT(deps), 0, 0};
WL3_REGISTER(combat_equip_wait);
