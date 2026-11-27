#pragma once
#include "combat_queue_logic.h"
#include "log_cap.h"
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* The rules of combat_equip_wait. An equip is a chain of steps on the issuing peer, each a round trip to the host on a
 * guest and a pass through the host's local client on the host: the take of the item out of the inventory (after the
 * purchase's transfer, for a weapon bought onto the merchant window's paper doll), the equip that the take's completion
 * sends for one of this peer's characters, and that equip's RPC running here, which ends the chain. An End Turn that
 * reaches the host before the equip's apply has the apply refused after it has emptied the slot, which loses the item.
 * So an End Turn pressed while a chain is in flight is kept until every chain has ended, or has gone WL3_EQW_BOUND_MS
 * without its next step, and the player's characters in the press's fight have finished acting. A chain is keyed by the
 * uid an instance take names or the template a template take names, and from its equip on by the equip's exact uid.
 *
 * A kept press can also await the host's AP. On a guest in a phase fight the host's copy owns the AP, and Auto End Turn
 * at Zero AP runs on this copy's own charge, before the host's AP for that action is here (a kill's AP grant runs on the
 * host's copy only). Such an end is kept until each of the player's characters in the fight whose AP the host's push
 * decides has taken an AP push (combat_move_sync) at its RPC count at the press or later, at most
 * WL3_EQW_ANSWER_BOUND_MS, and then goes only if the player is still out of AP. */

#define WL3_EQW_BOUND_MS WL3_CQ_SETTLE_MS
/* The base game's own End Turn paths wait for an action with no limit; this bound only keeps an action that never
 * finishes from holding the press for good. */
#define WL3_EQW_ACTING_BOUND_MS 10000u
/* Real guest logs answered every Auto End Turn within about 2 s, and the host's copy of a guest's action ran at most 6.7 s;
 * a stuck answer delays the end by this much, and an End Turn press goes at once. */
#define WL3_EQW_ANSWER_BOUND_MS 10000u

/* dump.cs RVAs; mod/tools/verify_equip_wait_sites.py checks the hooked methods' names against re/allmethods.tsv. */
#define WL3_EQW_TAKE_ITEM_RVA 0xD75430u     /* Inventory.AsyncTake(InventoryItem, Action<InventoryItem>), IInventory slot 12 */
#define WL3_EQW_TAKE_INSTANCE_RVA 0xD75A20u /* Inventory.AsyncTake(ItemInstance, Action<InventoryItem>) */
#define WL3_EQW_TAKE_TEMPLATE_RVA 0xD75820u /* Inventory.AsyncTake(ItemTemplate, Action<InventoryItem>) */
#define WL3_EQW_TAKE_COUNT_RVA 0xD75600u    /* Inventory.AsyncTake(ItemTemplate, int, Action<List<InventoryItem>>), slot 15 */
#define WL3_EQW_EQUIP_RVA 0xCC5890u         /* Equipment.Equip(ItemData, int, bool): a client sends the equip, the server its RPC */
#define WL3_EQW_ADD_ITEM_RVA 0xCD1880u      /* Equipment.RpcAddItem: the equip's apply on every peer */
#define WL3_EQW_TRADE_RVA 0xA63290u         /* MerchantWindow.Trade */
#define WL3_EQW_DROP_TRADE_CALL 0xA61672u   /* its call in MerchantWindow.OnItemDroppedOnEquipmentSlot */
#define WL3_EQW_TRANSFER_RVA 0x111E1E0u     /* PlayerToMerchantMoneyBasedTrade.Transfer */
#define WL3_EQW_TRADE_TRANSFER_CALL 0xA634B3u /* its only call, in MerchantWindow.Trade */
#define WL3_EQW_TRADE_DONE_RVA 0xCA3750u    /* MerchantWindow.<>c__DisplayClass82_0.<Trade>b__0(bool success) */
#define WL3_EQW_TICK_RVA 0x1D610E0u         /* UnityEngine.Networking.NetworkCallbacks.LateUpdate */
#define WL3_EQW_END_CALL_RVA 0xC1DE30u      /* LocalPlayerPartyInput.CallCmdEndCombatTurn */

/* PLAYER: the UI's, so this peer's player's own equip. REFILL: Equipment.TryRefillConsumable's, which the server runs for
 * every character, the closure's Equipment naming whose. */
typedef enum { WL3_EQW_PLAYER, WL3_EQW_REFILL } wl3_eqw_source;
typedef struct wl3_eqw_start {
    uint32_t rva;
    const char *method; /* re/allmethods.tsv's name */
    const char *label;
    wl3_eqw_source source;
    const struct wl3_eqw_start *continues;
} wl3_eqw_start;
extern const wl3_eqw_start wl3_eqw_completions[];
extern const size_t wl3_eqw_completion_count;
extern const wl3_eqw_start wl3_eqw_purchase;
const wl3_eqw_start *wl3_eqw_completion_of(uint32_t rva);

#define WL3_EQW_KEY_TEXT 72u
typedef enum { WL3_EQW_BY_UID, WL3_EQW_BY_TEMPLATE } wl3_eqw_key_kind;
typedef struct {
    wl3_eqw_key_kind kind;
    char text[WL3_EQW_KEY_TEXT];
} wl3_eqw_key;
wl3_eqw_key wl3_eqw_key_make(wl3_eqw_key_kind kind, const char *text);

#define WL3_EQW_CHAINS 16u
typedef enum { WL3_EQW_TAKING, WL3_EQW_EQUIPPING } wl3_eqw_step;
typedef struct {
    bool used;
    wl3_eqw_step step;
    wl3_eqw_key key;
    const wl3_eqw_start *start;
    uint64_t step_ms;
} wl3_eqw_chain;
/* One of the player's characters at an Auto End Turn: its RPC count and the count of the last AP push it took. */
typedef struct {
    uint32_t net, count, taken;
} wl3_eqw_ap_state;
typedef struct {
    uint32_t net, count;
} wl3_eqw_due;
#define WL3_EQW_AWAITED 8u
typedef struct {
    bool on;
    unsigned n;
    wl3_eqw_due due[WL3_EQW_AWAITED];
    uint64_t since_ms;
} wl3_eqw_awaited;
/* fight is a token the shell keeps alive while the press is kept. automatic: every press it stands for is an Auto End
 * Turn. */
#define WL3_EQW_PRESSES 4u
typedef struct {
    bool used, waiting_for_actions, automatic, equip_seen;
    uintptr_t fight;
    uint64_t held_ms, actions_since_ms;
    wl3_eqw_awaited awaited;
} wl3_eqw_kept;
typedef struct {
    wl3_eqw_chain chain[WL3_EQW_CHAINS];
    wl3_eqw_kept kept[WL3_EQW_PRESSES];
} wl3_eqw_book;

/* A key with no text opens nothing: no apply could close it. */
typedef enum { WL3_EQW_OPENED, WL3_EQW_JOINED, WL3_EQW_FULL, WL3_EQW_NO_ITEM } wl3_eqw_open_result;
wl3_eqw_open_result wl3_eqw_open(wl3_eqw_book *book, const wl3_eqw_key *key, const wl3_eqw_start *start, uint64_t now_ms);
/* For one of this peer's characters. Each returns the chain's slot, or -1. */
int wl3_eqw_equip_sent(wl3_eqw_book *book, const char *uid, const char *template_name, uint64_t now_ms);
int wl3_eqw_applied(wl3_eqw_book *book, const char *uid, const char *template_name, uint64_t now_ms);
int wl3_eqw_close(wl3_eqw_book *book, const wl3_eqw_key *key, uint64_t now_ms);
unsigned wl3_eqw_in_flight(const wl3_eqw_book *book, uint64_t now_ms);
const wl3_eqw_chain *wl3_eqw_oldest(const wl3_eqw_book *book, uint64_t now_ms);
bool wl3_eqw_holding(const wl3_eqw_book *book);

/* False when the gate's answer is SEND for any press but a guest's Auto End Turn, so the shell needn't read the
 * requester. */
bool wl3_eqw_needs_requester(const wl3_eqw_book *book, uint64_t now_ms);
/* states: the player's characters in the press's fight whose AP the host's push decides here. An Auto End Turn while the
 * player's part of the fight's phase runs awaits each of them whose last push taken is older than its RPC count; on is
 * false when none is (or for any other press). Past WL3_EQW_AWAITED characters the rest aren't awaited. */
wl3_eqw_awaited wl3_eqw_awaits(bool automatic, bool part_running, const wl3_eqw_ap_state *states, unsigned n, uint64_t now_ms);
/* in_combat: the requester stands in a fight; an End Turn outside one ends nothing, and the game's own path handles it.
 * awaits: the press awaits the host's AP (wl3_eqw_awaits). One press is kept per fight: a later press there adds nothing
 * (ALREADY), except that one that awaits makes a kept Auto End Turn await its answer (AWAIT_LATER), and any other press
 * replaces a kept press that awaits (REPLACE: the shell drops the kept press and asks again). */
typedef enum { WL3_EQW_SEND, WL3_EQW_KEEP, WL3_EQW_ALREADY, WL3_EQW_NO_ROOM, WL3_EQW_AWAIT_LATER, WL3_EQW_REPLACE } wl3_eqw_press;
wl3_eqw_press wl3_eqw_gate(const wl3_eqw_book *book, uint64_t now_ms, bool in_combat, uintptr_t fight, bool awaits);
int wl3_eqw_kept_for(const wl3_eqw_book *book, uintptr_t fight);
/* After KEEP, once the shell holds the press: the press's slot, or -1. */
int wl3_eqw_hold(wl3_eqw_book *book, uint64_t now_ms, uintptr_t fight, bool automatic);
/* After ALREADY: a press that isn't an Auto End Turn makes the kept press stand for a pressed End Turn. */
void wl3_eqw_pressed_again(wl3_eqw_book *book, int kept, bool automatic);
/* After KEEP or AWAIT_LATER for a press that awaits: the kept press in that slot awaits that set from now on. */
void wl3_eqw_await(wl3_eqw_book *book, int kept, const wl3_eqw_awaited *awaited);
/* After REPLACE: the kept press leaves its slot; returns what it awaited. */
wl3_eqw_awaited wl3_eqw_drop(wl3_eqw_book *book, int kept);

/* Each frame while a press is kept. Chains past their bound leave the book; those that ran out while a press was kept
 * are returned. */
typedef struct {
    unsigned count;
    wl3_eqw_chain chain[WL3_EQW_CHAINS];
} wl3_eqw_stalled;
wl3_eqw_stalled wl3_eqw_expire(wl3_eqw_book *book, uint64_t now_ms);
/* Each frame, before wl3_eqw_settle, for a kept press that awaits an answer while its turn is still the player's
 * (turn_still_ours, as for wl3_eqw_settle; otherwise NOT_AWAITING, and the settle drops it). taken[i]: the count of the
 * last AP push the awaited set's character i took here; out_of_ap: the player has no character in combat with AP or a
 * free attack (Pc.AreAllLocalCharactersOutOfAP's test). ANSWERED and UNANSWERED end the wait, and the settle then treats
 * the press as any kept press; the _HAS_AP verdicts drop it. UNANSWERED: none came within WL3_EQW_ANSWER_BOUND_MS. */
typedef enum {
    WL3_EQW_NOT_AWAITING,
    WL3_EQW_AWAITING,
    WL3_EQW_ANSWERED,
    WL3_EQW_ANSWERED_HAS_AP,
    WL3_EQW_UNANSWERED,
    WL3_EQW_UNANSWERED_HAS_AP
} wl3_eqw_answer_verdict;
typedef struct {
    wl3_eqw_answer_verdict verdict;
    wl3_eqw_awaited awaited;
    uint64_t waited_ms;
} wl3_eqw_answer;
wl3_eqw_answer wl3_eqw_answer_step(wl3_eqw_book *book, unsigned kept, uint64_t now_ms, bool turn_still_ours, const uint32_t *taken,
                                   bool out_of_ap);
/* turn_still_ours: the press's fight is in combat with no turn switch since the press, its character is still in it, and
 * it is still the local player's turn there. repeat_still_ours: the same for the character of a later press for that fight,
 * false when there was none. acting: one of the local player's characters in that fight is acting. out_of_ap: as for
 * wl3_eqw_answer_step. An Auto End Turn waits for actions only after an equip: the base game's never waits for them. */
typedef enum {
    WL3_EQW_IDLE,
    WL3_EQW_WAIT,
    WL3_EQW_WAIT_ACTING,
    WL3_EQW_RELEASE,
    WL3_EQW_RELEASE_ACTING,
    WL3_EQW_DROP,        /* the turn ended otherwise */
    WL3_EQW_HAND_OVER,   /* the kept press can't go, and the later press for its fight goes through its own decision */
    WL3_EQW_DROP_HAS_AP  /* an Auto End Turn whose player has AP again by its release */
} wl3_eqw_verdict;
typedef struct {
    wl3_eqw_verdict verdict;
    uint64_t held_for_ms;
    bool actions_wait_began;
} wl3_eqw_settled;
wl3_eqw_settled wl3_eqw_settle(wl3_eqw_book *book, unsigned kept, uint64_t now_ms, bool turn_still_ours, bool repeat_still_ours,
                               bool acting, bool out_of_ap);

#define WL3_EQW_LOG_LIMIT 200u
static inline wl3_log_cap_verdict wl3_eqw_log_admit(unsigned written) { return wl3_log_cap_admit(written, WL3_EQW_LOG_LIMIT); }
