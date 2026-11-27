#include "consumable_log_logic.h"
#include <stdio.h>
#include <string.h>

bool wl3_csl_usable_slot(int slot) { return (slot >= 23 && slot <= 25) || slot == 29 || slot == 30; }
bool wl3_csl_last_of_slot(int slot, int count) { return wl3_csl_usable_slot(slot) && count >= 0 && count <= 1; }

typedef struct {
    uint32_t return_rva;
    const char *name;
} caller_row;
static const caller_row unequip_callers[] = {
    {0xCC9F74u, "RpcRemoveItem"},        {0xCD1E64u, "RpcRemoveItem"},        {0xCCA214u, "RpcRemoveItems"},
    {0xCD1F8Bu, "RpcRemoveItems"},       {0xCCC820u, "OnClientEquip"},        {0xCCC8A4u, "OnClientEquip"},
    {0xCC9472u, "RpcAddItemsExclusive"}, {0xCD1B1Au, "RpcAddItemsExclusive"}, {0xCCF0BBu, "OnClientUnequip"},
};
static const caller_row take_callers[] = {
    {0xD7BBE3u, "RpcTakeTemplateItems"},
    {0xD7E56Cu, "RpcTakeTemplateItems"},
    {0xD7CAD2u, "OnClientTakeAmmo"},
};
static const char *caller_in(const caller_row *rows, size_t count, uint32_t return_rva) {
    for (size_t i = 0; i < count; ++i)
        if (rows[i].return_rva == return_rva) return rows[i].name;
    return NULL;
}
const char *wl3_csl_unequip_caller(uint32_t return_rva) {
    return caller_in(unequip_callers, sizeof(unequip_callers) / sizeof(unequip_callers[0]), return_rva);
}
const char *wl3_csl_take_caller(uint32_t return_rva) {
    return caller_in(take_callers, sizeof(take_callers) / sizeof(take_callers[0]), return_rva);
}

const char *wl3_csl_peer(bool host, int faction) {
    if (host) return "host";
    return faction == 1 ? "guestA" : faction == 232 ? "guestB" : "guest";
}

bool wl3_csl_room(const unsigned written[WL3_CSL_KINDS], wl3_csl_kind kind) {
    return written && kind < WL3_CSL_KINDS && written[kind] < WL3_CSL_LINE_LIMIT;
}
wl3_log_cap_verdict wl3_csl_admit(unsigned written[WL3_CSL_KINDS], wl3_csl_kind kind) {
    wl3_log_cap_verdict verdict;
    if (!written || kind >= WL3_CSL_KINDS) return WL3_LOG_CAP_DROP;
    verdict = wl3_log_cap_admit(written[kind], WL3_CSL_LINE_LIMIT);
    if (verdict != WL3_LOG_CAP_DROP) ++written[kind];
    return verdict;
}

wl3_csl_record *wl3_csl_claim(wl3_csl_records *records) {
    wl3_csl_record *oldest;
    if (!records) return NULL;
    oldest = &records->slot[0];
    for (unsigned i = 0; i < WL3_CSL_RECORDS; ++i) {
        if (!records->slot[i].stamp) {
            oldest = &records->slot[i];
            break;
        }
        if (records->slot[i].stamp < oldest->stamp) oldest = &records->slot[i];
    }
    oldest->stamp = ++records->clock;
    return oldest;
}
typedef enum { BY_RESULT, BY_ITEM, BY_TEMPLATE, BY_MOB } record_key;
static wl3_csl_record *newest(wl3_csl_records *records, record_key key, const void *value, int slot) {
    wl3_csl_record *found = NULL;
    if (!records || !value) return NULL;
    for (unsigned i = 0; i < WL3_CSL_RECORDS; ++i) {
        wl3_csl_record *r = &records->slot[i];
        const void *field = key == BY_RESULT ? r->result : key == BY_ITEM ? r->item : key == BY_TEMPLATE ? r->item_template : r->mob;
        if (key == BY_MOB && r->slot != slot) continue;
        if (r->stamp && field == value && (!found || r->stamp > found->stamp)) found = r;
    }
    return found;
}
wl3_csl_record *wl3_csl_by_result(wl3_csl_records *records, const void *result) { return newest(records, BY_RESULT, result, 0); }
wl3_csl_record *wl3_csl_by_item(wl3_csl_records *records, const void *item) { return newest(records, BY_ITEM, item, 0); }
wl3_csl_record *wl3_csl_by_template(wl3_csl_records *records, const void *item_template) {
    return newest(records, BY_TEMPLATE, item_template, 0);
}
wl3_csl_record *wl3_csl_by_slot(wl3_csl_records *records, const void *mob, int slot) { return newest(records, BY_MOB, mob, slot); }
wl3_csl_record *wl3_csl_by_action_of(wl3_csl_records *records, const void *result, bool (*action_built)(const void *action, const void *result)) {
    wl3_csl_record *found = NULL;
    if (!records || !result || !action_built) return NULL;
    for (unsigned i = 0; i < WL3_CSL_RECORDS; ++i) {
        wl3_csl_record *r = &records->slot[i];
        if (r->stamp && r->action && (!found || r->stamp > found->stamp) && action_built(r->action, result)) found = r;
    }
    return found;
}

wl3_csl_where wl3_csl_where_of(bool equipped, bool user_known, bool in_user_inventory) {
    if (equipped) return WL3_CSL_IN_SLOT;
    if (!user_known) return WL3_CSL_UNEQUIPPED;
    return in_user_inventory ? WL3_CSL_IN_INVENTORY : WL3_CSL_ORPHAN;
}
const char *wl3_csl_where_code(wl3_csl_where where) {
    switch (where) {
    case WL3_CSL_IN_SLOT: return "slot";
    case WL3_CSL_IN_INVENTORY: return "inventory";
    case WL3_CSL_ORPHAN: return "orphan";
    case WL3_CSL_UNEQUIPPED: return "unequipped";
    }
    return "?";
}

wl3_csl_ability wl3_csl_ability_of(bool call_skipped, bool use_complete_reached) {
    if (use_complete_reached) return WL3_CSL_ABILITY_FOUND;
    return call_skipped ? WL3_CSL_ABILITY_SKIPPED : WL3_CSL_ABILITY_NULL;
}
static const char *ability_code(wl3_csl_ability ability) {
    switch (ability) {
    case WL3_CSL_ABILITY_SKIPPED: return "skipped";
    case WL3_CSL_ABILITY_NULL: return "null";
    case WL3_CSL_ABILITY_FOUND: return "instance";
    }
    return "?";
}

typedef struct {
    char text[16];
} number;
static number num(int value) {
    number n;
    if (value <= WL3_CSL_UNREAD)
        snprintf(n.text, sizeof(n.text), "-");
    else
        snprintf(n.text, sizeof(n.text), "%d", value);
    return n;
}
static const char *text(const char *s) { return s && *s ? s : "?"; }
static const char *tail(wl3_csl_kind kind, bool last) {
    static const char *const words[WL3_CSL_KINDS] = {"; later fire lines aren't logged",    "; later impact lines aren't logged",
                                                     "; later use lines aren't logged",     "; later unequip lines aren't logged",
                                                     "; later take lines aren't logged",    "; later command lines aren't logged"};
    return last ? words[kind] : "";
}
static size_t clipped(int n, size_t cap) { return n < 0 ? 0 : (size_t)n < cap ? (size_t)n : cap ? cap - 1 : 0; }

size_t wl3_csl_format_fire(char *out, size_t cap, const wl3_csl_fire_line *l, unsigned n, bool last) {
    if (!out || !cap || !l) return 0;
    return clipped(snprintf(out, cap, "consumable_log: peer=%s fire net=%u pc=%d slot=%d uid=%s count=%s item=%s n=%u%s", text(l->peer),
                            l->net, l->pc, l->slot, text(l->uid), num(l->count).text, text(l->name), n, tail(WL3_CSL_FIRE, last)),
                   cap);
}
size_t wl3_csl_format_command(char *out, size_t cap, const wl3_csl_command_line *l, unsigned n, bool last) {
    if (!out || !cap || !l) return 0;
    return clipped(snprintf(out, cap, "consumable_log: peer=%s command net=%u pc=%d slot=%d uid=%s count=%s item=%s ranged=%d queued=%d n=%u%s",
                            text(l->peer), l->net, l->pc, l->slot, text(l->uid), num(l->count).text, text(l->name), l->ranged, l->queued, n,
                            tail(WL3_CSL_COMMAND, last)),
                   cap);
}

size_t wl3_csl_format_impact(char *out, size_t cap, const wl3_csl_impact_line *l, unsigned n, bool last) {
    wl3_csl_ability ability;
    if (!out || !cap || !l) return 0;
    ability = wl3_csl_ability_of(!l->attacker || !l->targets || !l->hash, l->reached);
    return clipped(snprintf(out, cap,
                            "consumable_log: peer=%s impact net=%u slot=%d uid=%s getAbility=%s source=%s sameItem=%d attacker=%d "
                            "targets=%d hash=%d threw=%d n=%u%s",
                            text(l->peer), l->net, l->slot, text(l->uid), ability_code(ability),
                            ability == WL3_CSL_ABILITY_FOUND ? (l->source_uid && *l->source_uid ? l->source_uid : "none") : "-",
                            ability == WL3_CSL_ABILITY_FOUND && l->source_is_fired, l->attacker, l->targets, l->hash, l->threw, n,
                            tail(WL3_CSL_IMPACT, last)),
                   cap);
}

size_t wl3_csl_format_use(char *out, size_t cap, const wl3_csl_use_line *l, unsigned n, bool last) {
    char run[48] = "", fire[40];
    if (!out || !cap || !l) return 0;
    switch (l->run) {
    case WL3_CSL_USE_RAN: snprintf(run, sizeof(run), "ran"); break;
    case WL3_CSL_USE_HELD: snprintf(run, sizeof(run), "held"); break;
    case WL3_CSL_USE_RELEASED: snprintf(run, sizeof(run), "released:%s", text(l->release_why)); break;
    }
    if (l->attributed)
        snprintf(fire, sizeof(fire), "%s=%u/%d", l->commanded ? "command" : "fire", l->net, l->slot);
    else
        snprintf(fire, sizeof(fire), "fire=none");
    return clipped(snprintf(out, cap, "consumable_log: peer=%s use uid=%s run=%s count=%s->%s where=%s %s party=%s->%s stacks=%s->%s n=%u%s",
                            text(l->peer), text(l->uid), run, num(l->count_before).text, num(l->count_after).text,
                            wl3_csl_where_code(l->where), fire, num(l->party_before.count).text, num(l->party_after.count).text,
                            num(l->party_before.stacks).text, num(l->party_after.stacks).text, n, tail(WL3_CSL_USE, last)),
                   cap);
}

static const char *caller_text(const char *name, uint32_t return_rva, char buf[16]) {
    if (name) return name;
    snprintf(buf, 16, "0x%X", return_rva);
    return buf;
}
size_t wl3_csl_format_unequip(char *out, size_t cap, const wl3_csl_unequip_line *l, unsigned n, bool last) {
    char rva[16];
    if (!out || !cap || !l) return 0;
    return clipped(snprintf(out, cap,
                            "consumable_log: peer=%s unequip net=%u slot=%d caller=%s uid=%s count=%s->%s item=%s party=%s->%s "
                            "stacks=%s->%s n=%u%s",
                            text(l->peer), l->net, l->slot, caller_text(l->caller, l->return_rva, rva), l->uid ? text(l->uid) : "none",
                            num(l->count_before).text, num(l->count_after).text, l->uid ? text(l->name) : "-",
                            num(l->party_before.count).text, num(l->party_after.count).text, num(l->party_before.stacks).text,
                            num(l->party_after.stacks).text, n, tail(WL3_CSL_UNEQUIP, last)),
                   cap);
}

size_t wl3_csl_format_take(char *out, size_t cap, const wl3_csl_take_line *l, unsigned n, bool last) {
    char rva[16];
    if (!out || !cap || !l) return 0;
    return clipped(snprintf(out, cap, "consumable_log: peer=%s take item=%s taken=%d caller=%s party=%s->%s stacks=%s->%s n=%u%s",
                            text(l->peer), text(l->name), l->taken, caller_text(l->caller, l->return_rva, rva),
                            num(l->party_before.count).text, num(l->party_after.count).text, num(l->party_before.stacks).text,
                            num(l->party_after.stacks).text, n, tail(WL3_CSL_TAKE, last)),
                   cap);
}
