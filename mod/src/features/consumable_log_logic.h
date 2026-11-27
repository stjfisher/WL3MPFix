#pragma once
#include "log_cap.h"
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define WL3_CSL_UNREAD (-1)

bool wl3_csl_usable_slot(int slot);
/* The host refills a slot only once its stack is empty, so the chain worth following is a use of a slot's last item. */
bool wl3_csl_last_of_slot(int slot, int count);

/* Every peer's apply of Equipment.RpcRemoveItem calls Equipment.OnClientUnequip from InvokeRpcRpcRemoveItem, which
 * inlines RpcRemoveItem; InvokeRpcRpcTakeTemplateItems inlines RpcTakeTemplateItems the same way and calls
 * InventoryContents.OnClientTake(ItemTemplate, int). The callers are told apart by the call's return RVA; NULL for one
 * not listed. */
const char *wl3_csl_unequip_caller(uint32_t return_rva);
const char *wl3_csl_take_caller(uint32_t return_rva);

const char *wl3_csl_peer(bool host, int faction);

typedef enum { WL3_CSL_FIRE, WL3_CSL_IMPACT, WL3_CSL_USE, WL3_CSL_UNEQUIP, WL3_CSL_TAKE, WL3_CSL_COMMAND, WL3_CSL_KINDS } wl3_csl_kind;
#define WL3_CSL_LINE_LIMIT 200u
bool wl3_csl_room(const unsigned written[WL3_CSL_KINDS], wl3_csl_kind kind);
wl3_log_cap_verdict wl3_csl_admit(unsigned written[WL3_CSL_KINDS], wl3_csl_kind kind);

#define WL3_CSL_RECORDS 8u
#define WL3_CSL_TEXT 64u
typedef enum { WL3_CSL_HANDLE_KEY, WL3_CSL_HANDLE_ITEM, WL3_CSL_HANDLE_MOB, WL3_CSL_HANDLES } wl3_csl_handle;
/* A consumable fire this peer saw (the bullet's AttackResult) or a use without a bullet it was commanded (the
 * AIAction_Attack it queued, whose AttackResults it builds), with the item its use-complete will reach, the user and the
 * item's template, compared by address; the shell's GC handles keep the key (the result or the action), the item and the
 * user alive. */
typedef struct {
    const void *result, *action, *item, *mob, *item_template;
    uint32_t handle[WL3_CSL_HANDLES];
    uint32_t net;
    int slot;
    char uid[WL3_CSL_TEXT], name[WL3_CSL_TEXT];
    unsigned stamp;
} wl3_csl_record;
typedef struct {
    wl3_csl_record slot[WL3_CSL_RECORDS];
    unsigned clock;
} wl3_csl_records;
/* The caller frees the claimed record's handles before filling it. */
wl3_csl_record *wl3_csl_claim(wl3_csl_records *records);
wl3_csl_record *wl3_csl_by_result(wl3_csl_records *records, const void *result);
wl3_csl_record *wl3_csl_by_action_of(wl3_csl_records *records, const void *result, bool (*action_built)(const void *action, const void *result));
wl3_csl_record *wl3_csl_by_item(wl3_csl_records *records, const void *item);
wl3_csl_record *wl3_csl_by_template(wl3_csl_records *records, const void *item_template);
wl3_csl_record *wl3_csl_by_slot(wl3_csl_records *records, const void *mob, int slot);

typedef enum { WL3_CSL_IN_SLOT, WL3_CSL_IN_INVENTORY, WL3_CSL_ORPHAN, WL3_CSL_UNEQUIPPED } wl3_csl_where;
wl3_csl_where wl3_csl_where_of(bool equipped, bool user_known, bool in_user_inventory);
const char *wl3_csl_where_code(wl3_csl_where where);

typedef struct {
    int count, stacks;
} wl3_csl_party;

typedef struct {
    const char *peer, *uid, *name;
    uint32_t net;
    bool pc;
    int slot, count;
} wl3_csl_fire_line;
size_t wl3_csl_format_fire(char *out, size_t cap, const wl3_csl_fire_line *line, unsigned n, bool last);
typedef struct {
    const char *peer, *uid, *name;
    uint32_t net;
    bool pc, ranged, queued;
    int slot, count;
} wl3_csl_command_line;
size_t wl3_csl_format_command(char *out, size_t cap, const wl3_csl_command_line *line, unsigned n, bool last);

/* What Bullet.Impact does before Mob.GetAbility: it skips the call without a live attacker, target results or an
 * ability hash. */
typedef enum { WL3_CSL_ABILITY_SKIPPED, WL3_CSL_ABILITY_NULL, WL3_CSL_ABILITY_FOUND } wl3_csl_ability;
wl3_csl_ability wl3_csl_ability_of(bool call_skipped, bool use_complete_reached);
typedef struct {
    const char *peer, *uid, *source_uid;
    uint32_t net;
    int slot;
    bool attacker, targets, hash, reached, source_is_fired, threw;
} wl3_csl_impact_line;
size_t wl3_csl_format_impact(char *out, size_t cap, const wl3_csl_impact_line *line, unsigned n, bool last);

typedef enum { WL3_CSL_USE_RAN, WL3_CSL_USE_HELD, WL3_CSL_USE_RELEASED } wl3_csl_use_run;
typedef struct {
    const char *peer, *uid, *release_why;
    wl3_csl_use_run run;
    int count_before, count_after;
    wl3_csl_where where;
    bool attributed;
    uint32_t net;
    int slot;
    wl3_csl_party party_before, party_after;
    bool commanded;
} wl3_csl_use_line;
size_t wl3_csl_format_use(char *out, size_t cap, const wl3_csl_use_line *line, unsigned n, bool last);

typedef struct {
    const char *peer, *caller, *uid, *name;
    uint32_t return_rva, net;
    int slot, count_before, count_after;
    wl3_csl_party party_before, party_after;
} wl3_csl_unequip_line;
size_t wl3_csl_format_unequip(char *out, size_t cap, const wl3_csl_unequip_line *line, unsigned n, bool last);

typedef struct {
    const char *peer, *caller, *name;
    uint32_t return_rva;
    int taken;
    wl3_csl_party party_before, party_after;
} wl3_csl_take_line;
size_t wl3_csl_format_take(char *out, size_t cap, const wl3_csl_take_line *line, unsigned n, bool last);
