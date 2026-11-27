#pragma once
#include "log_cap.h"
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* A guest's mark on a use of a usable slot's last consumable: PENDING until this peer's use-complete of it or the host's
 * remove of its slot, SPENT once the remove came first (the item was spent there and the late use-complete is still to
 * come). A THROW is marked at the host's Mob.RpcFireBullet and its use-complete known by the bullet's AttackResult; a
 * COMMAND (a use without a bullet) is marked at the host's ability command and known by the AIAction_Attack this peer
 * queued for it, whose AttackResults this peer builds itself. */
typedef enum { WL3_RRF_FREE, WL3_RRF_PENDING, WL3_RRF_SPENT } wl3_rrf_state;
typedef enum { WL3_RRF_THROW, WL3_RRF_COMMAND } wl3_rrf_kind;

#define WL3_RRF_MARKS 8u
#define WL3_RRF_BOUND_MS 15000u
#define WL3_RRF_TEXT 64u
typedef enum { WL3_RRF_HANDLE_USER, WL3_RRF_HANDLE_ITEM, WL3_RRF_HANDLE_RESULT, WL3_RRF_HANDLE_ACTION, WL3_RRF_HANDLES } wl3_rrf_handle;
/* Compared by address while the shell's GC handles keep the objects alive. A COMMAND whose command this peer dropped has
 * no action. */
typedef struct {
    wl3_rrf_state state;
    wl3_rrf_kind kind;
    const void *user, *item, *result, *action;
    int slot;
    uint64_t since_ms;
    uint32_t handle[WL3_RRF_HANDLES];
    char uid[WL3_RRF_TEXT];
} wl3_rrf_mark;
typedef struct {
    wl3_rrf_mark slot[WL3_RRF_MARKS];
} wl3_rrf_marks;

/* The host's use-complete removes a slot only once it has emptied it, so only a use of the slot's last item gets a remove
 * that can overtake this peer's use-complete. In a fight the game's equip check refuses a player's unequip of a usable
 * (CombatItemEquipChecker.IsItemEquipBlockedByCombat); out of one it doesn't, and no mark may meet such an unequip. */
bool wl3_rrf_marks_use(bool in_fight, int slot, int count);
bool wl3_rrf_any(const wl3_rrf_marks *marks);
/* The caller frees a reused record's handles before filling it. */
wl3_rrf_mark *wl3_rrf_claim(wl3_rrf_marks *marks);
wl3_rrf_mark *wl3_rrf_pending_of_slot(wl3_rrf_marks *marks, const void *user, int slot);
wl3_rrf_mark *wl3_rrf_pending_item(wl3_rrf_marks *marks, const void *item);
wl3_rrf_mark *wl3_rrf_by_result(wl3_rrf_marks *marks, const void *result);
wl3_rrf_mark *wl3_rrf_by_use(wl3_rrf_marks *marks, const void *result, bool (*action_built)(const void *action, const void *result));

typedef enum { WL3_RRF_KEEP, WL3_RRF_DROP_GONE, WL3_RRF_DROP_FIGHT_OVER, WL3_RRF_DROP_BOUND } wl3_rrf_age;
wl3_rrf_age wl3_rrf_age_of(wl3_rrf_state state, uint64_t age_ms, bool user_alive, bool in_fight);

/* Equipment.OnClientUnequip called from Equipment$$InvokeRpcRpcRemoveItem or Equipment$$RpcRemoveItem, by return RVA
 * (consumable_log's caller names are display text). The host sends that RPC for a slot its own landing emptied
 * (Equipment.OnEquippedItemCountChanged), and also for the server's Equipment.UnEquip. wl3_rrf_marks_use's fight gate
 * keeps an out-of-fight UnEquip away from a mark, and the game's equip check a player's in-fight one; nothing keeps a
 * script's in-fight UnEquip away (GlobalEventListener's UnequipAndRemovePackage, Inventory.RemoveDLCItems,
 * CharacterEquipmentGenderChecker): one of the user's usable slot while its use is pending on the host would spend an
 * item the host put back. */
bool wl3_rrf_from_remove_rpc(uint32_t return_rva);
typedef enum { WL3_RRF_REMOVE_PASS, WL3_RRF_REMOVE_SPEND, WL3_RRF_REMOVE_CLEAR } wl3_rrf_remove;
wl3_rrf_remove wl3_rrf_on_remove(bool from_remove_rpc, int count);
typedef enum { WL3_RRF_USE_RUN_AND_CLEAR, WL3_RRF_USE_SKIP_AND_CLEAR } wl3_rrf_use;
wl3_rrf_use wl3_rrf_on_use(wl3_rrf_state state);

typedef enum { WL3_RRF_LINE_SPENT, WL3_RRF_LINE_SKIPPED, WL3_RRF_LINE_UNSPENT, WL3_RRF_LINE_KINDS } wl3_rrf_line_kind;
#define WL3_RRF_LINE_LIMIT 200u
wl3_log_cap_verdict wl3_rrf_admit(unsigned written[WL3_RRF_LINE_KINDS], wl3_rrf_line_kind kind);

typedef struct {
    const char *peer, *uid, *caller;
    uint32_t return_rva;
    int slot, count_before, count_after;
    wl3_rrf_kind kind;
    bool no_use;
} wl3_rrf_remove_line;
size_t wl3_rrf_format_spent(char *out, size_t cap, const wl3_rrf_remove_line *line, unsigned n, bool last);
size_t wl3_rrf_format_unspent(char *out, size_t cap, const wl3_rrf_remove_line *line, unsigned n, bool last);
typedef struct {
    const char *peer, *uid, *reached_uid;
    int slot, count;
    wl3_rrf_kind kind;
} wl3_rrf_skip_line;
size_t wl3_rrf_format_skipped(char *out, size_t cap, const wl3_rrf_skip_line *line, unsigned n, bool last);
size_t wl3_rrf_format_dropped(char *out, size_t cap, const char *peer, const wl3_rrf_mark *mark, wl3_rrf_age why);
