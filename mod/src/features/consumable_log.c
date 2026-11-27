/* consumable_log: the lines that follow a used-up consumable's refill on each peer, step by step. Log only: no game
 * state is changed, except that an observer (wl3_csl_set_observer) may hold a use. Every player count, every peer
 * (flags 0).
 *
 * The chain (docs/COMBAT.md, "A used-up consumable's refill"): every peer makes its own copy of the bullet from the
 * host's Mob.RpcFireBullet, and its Bullet.Impact reaches ItemInstance_Usable.OnItemUsed through
 * AbilityInstance.PlayImpactEffects and the ability's ItemAbilitySource, which takes one off the item's stack. On the
 * host that empties the slot, and the host sends Equipment.RpcRemoveItem (each peer's Equipment.OnClientUnequip puts
 * the item back into the party inventory unless it is empty), Inventory.RpcTakeTemplateItems (each peer's
 * InventoryContents.OnClientTake) and, from the take's completion, the new item's RpcAddItem.
 *
 * A use without a bullet has no fire: the host's ability command reaches each peer's AI, which queues its own
 * AIAction_Attack, and that copy's Mob.ExecuteAttack runs PlayImpactEffects itself with the AttackResult it built. */
#include "../core/framework.h"
#include "../core/il2cpp.h"
#include "../game/players.h"
#include "consumable_log_api.h"
#include "consumable_log_logic.h"
#include "refill_return_fix_api.h"
#include "ui_api.h"
#include <intrin.h>
#include <stdbool.h>
#include <stdio.h>
#include <string.h>
#pragma intrinsic(_ReturnAddress)

#define F(t, p, o) (*(t *)((unsigned char *)(p) + (o)))
#define OBJECT_NATIVE 0x10u
#define MOB_EQUIPMENT 0xB8u
#define MOB_ABILITIES 0xE0u
#define ABILITIES_LIST 0x38u
#define EQUIPMENT_MOB 0x80u
#define EQUIPMENT_ITEMS 0xB0u
#define ITEM_TEMPLATE 0x10u
#define ITEM_UID 0x20u
#define ITEM_STACK 0x30u
#define ITEM_EQUIPPED 0x60u
#define ITEM_EQUIPPED_SLOT 0x64u
#define STACK_COUNT 0x18u
#define USABLE_CONSUMABLE 0x298u
#define BULLET_RESULT 0x38u
#define BULLET_ATTACKER 0x50u
#define RESULT_TARGETS 0x20u
#define RESULT_HASH 0x54u
#define ABILITY_TEMPLATE 0x10u
#define ABILITY_SOURCE 0x20u
#define SOURCE_ITEM 0x18u
#define INVENTORY_CONTENTS 0x30u
#define CONTENTS_ITEMS 0x38u
#define INVENTORY_ITEM_INSTANCE 0x20u
#define LIST_ITEMS 0x10u
#define LIST_SIZE 0x18u
#define ARRAY_LENGTH 0x18u
#define ARRAY_DATA 0x20u
#define GET_ABILITY_RVA 0xCACAB0u
#define LINKED_INVENTORY_RVA 0xCD4C20u
#define LINE_BYTES 640u

typedef void (*impact_fn)(void *bullet, const MethodInfo *m);
typedef void *(*take_fn)(void *contents, void *item_template, int32_t count, const MethodInfo *m);
typedef bool (*assignable_fn)(Il2CppClass *klass, Il2CppClass *oklass);

static wl3_feature consumable_log;
static wl3_rrf_rpc_fire_bullet_fn fire_original;
static impact_fn impact_original;
static wl3_rrf_play_impact_effects_fn play_original;
static wl3_rrf_on_item_used_fn used_original;
static wl3_rrf_on_client_unequip_fn unequip_original;
static take_fn take_original;
static assignable_fn assignable;
static const MethodInfo *netid_m, *get_ability_m, *linked_m;
static Il2CppClass *usable_class, *usable_template_class, *item_source_class, *pc_class, *server_class;
static FieldInfo *server_active;

static wl3_csl_records records;
static unsigned written[WL3_CSL_KINDS];
static const wl3_csl_observer *observer;
static void *releasing;
static const char *release_why;
static void *use_result;
typedef struct {
    wl3_csl_record *rec;
    const void *result;
    bool reached, source_is_fired;
    char source_uid[WL3_CSL_TEXT];
} impact_watch;
static impact_watch watch;

static bool alive(void *object) { return object && F(void *, object, OBJECT_NATIVE); }
static Il2CppClass *class_of(void *object) { return *(Il2CppClass **)object; }
static const char *peer(void) {
    bool host = false;
    return wl3_csl_peer(wl3_static_read(server_class, server_active, &host) && host, wl3_local_faction());
}
static uint32_t netid(void *mob) {
    void *boxed = NULL, *value;
    if (!mob || !wl3_ui_invoke_checked(netid_m, mob, NULL, &boxed) || !boxed) return 0u;
    value = wl3_ui_unbox(boxed);
    return value ? *(uint32_t *)value : 0u;
}
static int count_of(void *item) {
    void *stack = item ? F(void *, item, ITEM_STACK) : NULL;
    return stack ? F(int, stack, STACK_COUNT) : WL3_CSL_UNREAD;
}
static int slot_of(void *item) { return F(bool, item, ITEM_EQUIPPED) ? F(int, item, ITEM_EQUIPPED_SLOT) : -1; }
static void uid_of(void *item, char out[WL3_CSL_TEXT]) { wl3_ui_utf8(item ? F(void *, item, ITEM_UID) : NULL, out, WL3_CSL_TEXT); }
static void name_of(void *item, char out[WL3_CSL_TEXT]) {
    out[0] = 0;
    if (item) wl3_ui_utf8(wl3_ui_call(item, "get_TemplateName", 0, NULL), out, WL3_CSL_TEXT);
}
static bool usable(void *item) { return item && class_of(item) == usable_class; }
static bool consumable_usable(void *item) {
    void *item_template;
    if (!usable(item)) return false;
    item_template = F(void *, item, ITEM_TEMPLATE);
    return item_template && assignable(usable_template_class, class_of(item_template)) && F(bool, item_template, USABLE_CONSUMABLE);
}
static void *array_item(void *array, int index) {
    return array && index >= 0 && (size_t)index < F(size_t, array, ARRAY_LENGTH) ? F(void *, array, ARRAY_DATA + (size_t)index * sizeof(void *))
                                                                                   : NULL;
}
static void *slot_item(void *equipment, int slot) { return array_item(F(void *, equipment, EQUIPMENT_ITEMS), slot); }
static void *inventory_of(void *mob) {
    void *equipment = mob ? F(void *, mob, MOB_EQUIPMENT) : NULL, *inventory = NULL;
    if (!equipment || !wl3_ui_invoke_checked(linked_m, equipment, NULL, &inventory)) return NULL;
    return inventory;
}
static void *contents_of(void *inventory) { return inventory ? F(void *, inventory, INVENTORY_CONTENTS) : NULL; }
/* InventoryContents.CountItem's sum (InventoryItem.Count of every entry of the template), read without its enumerator. */
static wl3_csl_party scan(void *contents, const void *item_template, const void *item, bool *found) {
    wl3_csl_party party = {WL3_CSL_UNREAD, WL3_CSL_UNREAD};
    void *list = contents ? F(void *, contents, CONTENTS_ITEMS) : NULL, *values = NULL;
    int size = -1;
    if (found) *found = false;
    if (!list || !wl3_ui_read(list, "values", &values) || !wl3_ui_read(list, "_size", &size) || !values || size < 0 ||
        (size_t)size > F(size_t, values, ARRAY_LENGTH))
        return party;
    party.count = party.stacks = 0;
    for (int i = 0; i < size; ++i) {
        void *entry = array_item(values, i), *instance = entry ? F(void *, entry, INVENTORY_ITEM_INSTANCE) : NULL, *stack;
        if (!instance) continue;
        if (found && instance == item) *found = true;
        if (!item_template || F(void *, instance, ITEM_TEMPLATE) != item_template) continue;
        stack = F(void *, instance, ITEM_STACK);
        party.count += stack ? F(int, stack, STACK_COUNT) : 1;
        ++party.stacks;
    }
    return party;
}
static wl3_csl_party party_of(void *contents, const void *item_template) {
    wl3_csl_party unread = {WL3_CSL_UNREAD, WL3_CSL_UNREAD};
    return item_template ? scan(contents, item_template, NULL, NULL) : unread;
}
static bool admit(wl3_csl_kind kind, bool *last) {
    wl3_log_cap_verdict verdict = wl3_csl_admit(written, kind);
    *last = verdict == WL3_LOG_CAP_WRITE_LAST;
    return verdict != WL3_LOG_CAP_DROP;
}
static void forget(wl3_csl_record *r) {
    unsigned stamp = r->stamp;
    for (int i = 0; i < WL3_CSL_HANDLES; ++i)
        if (r->handle[i]) wl3_gc_free(r->handle[i]);
    memset(r, 0, sizeof(*r));
    r->stamp = stamp;
}
/* Freed here rather than at a load: a shipping feature gets no load or frame callback, and a load hook would be another
 * site. */
static void sweep(void) {
    for (unsigned i = 0; i < WL3_CSL_RECORDS; ++i)
        if (records.slot[i].mob && !alive((void *)records.slot[i].mob)) {
            forget(&records.slot[i]);
            records.slot[i].stamp = 0;
        }
}

/* ---- the fire ------------------------------------------------------------------------------------------------- */
/* The item Bullet.Impact's use-complete reaches: Pc.GetAbility(AttackResult.GetAbility()) finds the thrower's entry of
 * that ability in Abilities (Abilities.GetAbility, by template), and its ItemAbilitySource holds the item. */
static void *fired_item(void *mob, void *result) {
    void *ability_template = NULL, *abilities = F(void *, mob, MOB_ABILITIES), *list, *items;
    int n;
    if (!abilities || F(int, result, RESULT_HASH) == -1 || !wl3_ui_invoke_checked(get_ability_m, result, NULL, &ability_template) ||
        !ability_template)
        return NULL;
    list = F(void *, abilities, ABILITIES_LIST);
    items = list ? F(void *, list, LIST_ITEMS) : NULL;
    n = items ? F(int, list, LIST_SIZE) : 0;
    for (int i = 0; i < n; ++i) {
        void *ability = array_item(items, i), *source;
        if (!ability || F(void *, ability, ABILITY_TEMPLATE) != ability_template) continue;
        source = F(void *, ability, ABILITY_SOURCE);
        return source && class_of(source) == item_source_class ? F(void *, source, SOURCE_ITEM) : NULL;
    }
    return NULL;
}
static void record_fire(const wl3_csl_fire *fire) {
    wl3_csl_record *r = wl3_csl_claim(&records);
    wl3_csl_fire_line line;
    char text[LINE_BYTES];
    bool last;
    forget(r);
    r->result = fire->result;
    r->item = fire->item;
    r->mob = fire->mob;
    r->item_template = F(void *, fire->item, ITEM_TEMPLATE);
    r->handle[WL3_CSL_HANDLE_KEY] = wl3_gc_handle(fire->result, 0);
    r->handle[WL3_CSL_HANDLE_ITEM] = wl3_gc_handle(fire->item, 0);
    r->handle[WL3_CSL_HANDLE_MOB] = wl3_gc_handle(fire->mob, 0);
    r->net = fire->net;
    r->slot = fire->slot;
    snprintf(r->uid, sizeof(r->uid), "%s", fire->uid);
    snprintf(r->name, sizeof(r->name), "%s", fire->name);
    if (!admit(WL3_CSL_FIRE, &last)) return;
    line.peer = peer();
    line.uid = r->uid;
    line.name = r->name;
    line.net = r->net;
    line.pc = fire->pc;
    line.slot = r->slot;
    line.count = fire->count;
    (void)wl3_csl_format_fire(text, sizeof(text), &line, written[WL3_CSL_FIRE], last);
    wl3_log("%s", text);
}
static void note_fire(void *mob, void *result) {
    void *item = fired_item(mob, result);
    char uid[WL3_CSL_TEXT], name[WL3_CSL_TEXT];
    wl3_csl_fire fire;
    bool follow;
    if (!consumable_usable(item)) return;
    fire.slot = slot_of(item);
    fire.count = count_of(item);
    follow = wl3_csl_last_of_slot(fire.slot, fire.count);
    if (!follow && !(observer && observer->fired)) return;
    uid_of(item, uid);
    name_of(item, name);
    fire.mob = mob;
    fire.item = item;
    fire.result = result;
    fire.net = netid(mob);
    fire.pc = assignable(pc_class, class_of(mob));
    fire.uid = uid;
    fire.name = name;
    if (follow) record_fire(&fire);
    if (observer && observer->fired) observer->fired(&fire);
}
static void fire_detour(void *mob, void *result, bool from_inventory, int32_t item_slot, void *position, void *rotation, bool arc,
                        bool damage, const MethodInfo *m) {
    if (wl3_feature_active(&consumable_log) && mob && result) {
        sweep();
        note_fire(mob, result);
    }
    fire_original(mob, result, from_inventory, item_slot, position, rotation, arc, damage, m);
}

/* ---- the command ---------------------------------------------------------------------------------------------- */
/* A ranged command gets its line but no record: its use-complete comes from its bullet, followed from the fire. */
static void record_command(const wl3_csl_command *c) {
    wl3_csl_command_line line;
    char text[LINE_BYTES];
    bool last;
    if (!c->ranged) {
        wl3_csl_record *r = wl3_csl_claim(&records);
        forget(r);
        r->action = c->action;
        r->item = c->item;
        r->mob = c->mob;
        r->item_template = F(void *, c->item, ITEM_TEMPLATE);
        if (c->action) r->handle[WL3_CSL_HANDLE_KEY] = wl3_gc_handle(c->action, 0);
        r->handle[WL3_CSL_HANDLE_ITEM] = wl3_gc_handle(c->item, 0);
        r->handle[WL3_CSL_HANDLE_MOB] = wl3_gc_handle(c->mob, 0);
        r->net = c->net;
        r->slot = c->slot;
        snprintf(r->uid, sizeof(r->uid), "%s", c->uid);
        snprintf(r->name, sizeof(r->name), "%s", c->name);
    }
    if (!admit(WL3_CSL_COMMAND, &last)) return;
    line.peer = peer();
    line.uid = c->uid;
    line.name = c->name;
    line.net = c->net;
    line.pc = c->pc;
    line.ranged = c->ranged;
    line.queued = c->action != NULL;
    line.slot = c->slot;
    line.count = c->count;
    (void)wl3_csl_format_command(text, sizeof(text), &line, written[WL3_CSL_COMMAND], last);
    wl3_log("%s", text);
}
static void note_command(const wl3_rrf_command *rc) {
    char uid[WL3_CSL_TEXT], name[WL3_CSL_TEXT];
    wl3_csl_command c;
    bool follow = wl3_csl_last_of_slot(rc->slot, rc->count);
    if (!follow && !(observer && observer->commanded)) return;
    uid_of(rc->item, uid);
    name_of(rc->item, name);
    c.mob = rc->mob;
    c.item = rc->item;
    c.action = rc->action;
    c.net = netid(rc->mob);
    c.pc = assignable(pc_class, class_of(rc->mob));
    c.ranged = rc->ranged;
    c.slot = rc->slot;
    c.count = rc->count;
    c.uid = uid;
    c.name = name;
    if (follow) record_command(&c);
    if (observer && observer->commanded) observer->commanded(&c);
}
static void on_command(const wl3_rrf_command *c) {
    if (!wl3_feature_active(&consumable_log)) return;
    sweep();
    note_command(c);
}

/* ---- the impact ----------------------------------------------------------------------------------------------- */
/* Bullet.Impact and AbilityInstance.PlayImpactEffects can raise; their __finally blocks only restore native state and
 * write a native line while the exception unwinds (mod/docs/FRAMEWORK.md). */
static void impact_detour(void *bullet, const MethodInfo *m) {
    void *result;
    wl3_csl_record *rec = NULL;
    impact_watch saved;
    wl3_csl_impact_line line;
    char text[LINE_BYTES];
    bool last;
    if (wl3_feature_active(&consumable_log) && bullet && wl3_csl_room(written, WL3_CSL_IMPACT))
        rec = wl3_csl_by_result(&records, F(void *, bullet, BULLET_RESULT));
    if (!rec) {
        impact_original(bullet, m);
        return;
    }
    result = F(void *, bullet, BULLET_RESULT);
    saved = watch;
    memset(&watch, 0, sizeof(watch));
    watch.rec = rec;
    watch.result = result;
    memset(&line, 0, sizeof(line));
    line.peer = peer();
    line.uid = rec->uid;
    line.net = rec->net;
    line.slot = rec->slot;
    line.attacker = alive(F(void *, bullet, BULLET_ATTACKER));
    line.targets = F(void *, result, RESULT_TARGETS) != NULL;
    line.hash = F(int, result, RESULT_HASH) != -1;
    __try {
        impact_original(bullet, m);
    } __finally {
        line.reached = watch.reached;
        line.source_is_fired = watch.source_is_fired;
        line.source_uid = watch.source_uid;
        line.threw = AbnormalTermination() != 0;
        if (admit(WL3_CSL_IMPACT, &last)) {
            (void)wl3_csl_format_impact(text, sizeof(text), &line, written[WL3_CSL_IMPACT], last);
            wl3_log("%s", text);
        }
        watch = saved;
    }
}
static void play_detour(void *ability, void *attack_result, const MethodInfo *m) {
    void *saved;
    if (!wl3_feature_active(&consumable_log)) {
        play_original(ability, attack_result, m);
        return;
    }
    if (watch.rec && attack_result == watch.result && !watch.reached) {
        void *source = ability ? F(void *, ability, ABILITY_SOURCE) : NULL;
        void *item = source && class_of(source) == item_source_class ? F(void *, source, SOURCE_ITEM) : NULL;
        watch.reached = true;
        watch.source_is_fired = item && item == watch.rec->item;
        uid_of(item, watch.source_uid);
    }
    saved = use_result;
    use_result = attack_result;
    __try {
        play_original(ability, attack_result, m);
    } __finally {
        use_result = saved;
    }
}

/* ---- the use -------------------------------------------------------------------------------------------------- */
typedef struct {
    int count;
    wl3_csl_party party;
    wl3_csl_where where;
} use_facts;
static use_facts facts_of(void *item, const wl3_csl_record *rec) {
    bool found = false;
    void *contents = rec ? contents_of(inventory_of((void *)rec->mob)) : NULL;
    use_facts f;
    f.count = count_of(item);
    f.party = rec ? scan(contents, rec->item_template, item, &found) : party_of(NULL, NULL);
    f.where = wl3_csl_where_of(F(bool, item, ITEM_EQUIPPED), rec && contents, found);
    return f;
}
static void used_detour(void *item, const MethodInfo *m) {
    char uid[WL3_CSL_TEXT], text[LINE_BYTES];
    bool released, log, held, last;
    wl3_csl_record *rec;
    wl3_csl_use_line line;
    use_facts before = {0}, after;
    if (!wl3_feature_active(&consumable_log) || !consumable_usable(item)) {
        used_original(item, m);
        return;
    }
    released = item == releasing;
    rec = use_result ? wl3_csl_by_result(&records, use_result) : NULL;
    if (!rec && use_result) rec = wl3_csl_by_action_of(&records, use_result, wl3_rrf_result_of);
    if (!rec) rec = wl3_csl_by_item(&records, item);
    if (rec && !alive((void *)rec->mob)) rec = NULL;
    log = (rec || released) && wl3_csl_room(written, WL3_CSL_USE);
    if (log) before = facts_of(item, rec);
    held = !released && observer && observer->used && observer->used(item, use_result) == WL3_CSL_HOLD_IT;
    if (!held) used_original(item, m);
    if (!log || !admit(WL3_CSL_USE, &last)) return;
    after = held ? before : facts_of(item, rec);
    memset(&line, 0, sizeof(line));
    line.peer = peer();
    uid_of(item, uid);
    line.uid = uid;
    line.attributed = rec != NULL;
    line.commanded = rec && !rec->result;
    line.net = rec ? rec->net : 0;
    line.slot = rec ? rec->slot : -1;
    line.run = held ? WL3_CSL_USE_HELD : released ? WL3_CSL_USE_RELEASED : WL3_CSL_USE_RAN;
    line.release_why = released ? release_why : NULL;
    line.count_before = before.count;
    line.count_after = after.count;
    line.party_before = before.party;
    line.party_after = after.party;
    line.where = after.where;
    (void)wl3_csl_format_use(text, sizeof(text), &line, written[WL3_CSL_USE], last);
    wl3_log("%s", text);
}

/* ---- the remove and the take ---------------------------------------------------------------------------------- */
static bool unequip_detour(void *equipment, int32_t slot, bool refresh, void *being_equipped, const MethodInfo *m) {
    uint32_t return_rva = wl3_rrf_unequip_return_rva();
    char uid[WL3_CSL_TEXT], name[WL3_CSL_TEXT], rva[16], text[LINE_BYTES];
    void *item, *mob, *item_template = NULL, *contents = NULL;
    wl3_csl_unequip_line line;
    bool log, done, last;
    if (!wl3_feature_active(&consumable_log) || !equipment || !wl3_csl_usable_slot(slot))
        return unequip_original(equipment, slot, refresh, being_equipped, m);
    mob = F(void *, equipment, EQUIPMENT_MOB);
    sweep();
    log = wl3_csl_by_slot(&records, mob, slot) && wl3_csl_room(written, WL3_CSL_UNEQUIP);
    if (!log && !(observer && observer->unequipped)) return unequip_original(equipment, slot, refresh, being_equipped, m);
    item = slot_item(equipment, slot);
    memset(&line, 0, sizeof(line));
    line.caller = wl3_csl_unequip_caller(return_rva);
    if (log) {
        item_template = item ? F(void *, item, ITEM_TEMPLATE) : NULL;
        contents = contents_of(inventory_of(mob));
        uid_of(item, uid);
        name_of(item, name);
        line.peer = peer();
        line.return_rva = return_rva;
        line.net = netid(mob);
        line.slot = slot;
        line.uid = item ? uid : NULL;
        line.name = name;
        line.count_before = count_of(item);
        line.party_before = party_of(contents, item_template);
    }
    done = unequip_original(equipment, slot, refresh, being_equipped, m);
    if (log) {
        line.count_after = count_of(item);
        line.party_after = party_of(contents, item_template);
        if (admit(WL3_CSL_UNEQUIP, &last)) {
            (void)wl3_csl_format_unequip(text, sizeof(text), &line, written[WL3_CSL_UNEQUIP], last);
            wl3_log("%s", text);
        }
    }
    if (observer && observer->unequipped) {
        if (!line.caller) snprintf(rva, sizeof(rva), "0x%X", return_rva);
        observer->unequipped(mob, slot, line.caller ? line.caller : rva, done);
    }
    return done;
}
static void *take_detour(void *contents, void *item_template, int32_t count, const MethodInfo *m) {
    uint32_t return_rva = wl3_rva_of(_ReturnAddress());
    wl3_csl_record *rec = NULL;
    wl3_csl_take_line line;
    char text[LINE_BYTES];
    bool last;
    void *taken;
    if (wl3_feature_active(&consumable_log) && contents && wl3_csl_room(written, WL3_CSL_TAKE)) {
        sweep();
        rec = wl3_csl_by_template(&records, item_template);
    }
    if (!rec) return take_original(contents, item_template, count, m);
    memset(&line, 0, sizeof(line));
    line.peer = peer();
    line.caller = wl3_csl_take_caller(return_rva);
    line.return_rva = return_rva;
    line.name = rec->name;
    line.taken = count;
    line.party_before = party_of(contents, item_template);
    taken = take_original(contents, item_template, count, m);
    line.party_after = party_of(contents, item_template);
    if (admit(WL3_CSL_TAKE, &last)) {
        (void)wl3_csl_format_take(text, sizeof(text), &line, written[WL3_CSL_TAKE], last);
        wl3_log("%s", text);
    }
    return taken;
}

int wl3_csl_set_observer(const wl3_csl_observer *o) {
    if (o && observer && observer != o) return 0;
    observer = o;
    return 1;
}
void *wl3_csl_use_target(void *mob, void *result, int *slot) {
    void *item;
    if (slot) *slot = -1;
    if (!wl3_feature_active(&consumable_log) || !alive(mob) || !result) return NULL;
    item = fired_item(mob, result);
    if (!usable(item)) return NULL;
    if (slot) *slot = slot_of(item);
    return item;
}
int wl3_csl_run_use(void *item, void *result, const char *why) {
    void *saved = use_result;
    int ran;
    if (!wl3_feature_active(&consumable_log) || !usable(item)) return 0;
    releasing = item;
    release_why = why;
    use_result = result;
    ran = wl3_rrf_run_use(item, result);
    use_result = saved;
    releasing = NULL;
    release_why = NULL;
    return ran;
}
#ifdef WL3_CSL_TEST_RESET
void wl3_csl_test_reset(void) {
    for (unsigned i = 0; i < WL3_CSL_RECORDS; ++i) forget(&records.slot[i]);
    memset(&records, 0, sizeof(records));
    memset(written, 0, sizeof(written));
}
#endif

static const wl3_rrf_layer layer = {fire_detour, play_detour, used_detour, unequip_detour};
static int post(void) {
    Il2CppClass *behaviour = wl3_class("UnityEngine.Networking", "NetworkBehaviour");
    const wl3_rrf_layer *inner;
    usable_class = wl3_class("", "ItemInstance_Usable");
    usable_template_class = wl3_class("", "ItemTemplate_Usable");
    item_source_class = wl3_class("", "ItemAbilitySource");
    pc_class = wl3_class("", "Pc");
    server_class = wl3_class("UnityEngine.Networking", "NetworkServer");
    server_active = server_class ? wl3_static_field(server_class, "s_Active") : NULL;
    netid_m = behaviour ? wl3_method(behaviour, "get_netId", 0) : NULL;
    get_ability_m = wl3_ui_method_rva(wl3_class("", "AttackResult"), "GetAbility", GET_ABILITY_RVA);
    linked_m = wl3_ui_method_rva(wl3_class("", "Equipment"), "get_LinkedInventory", LINKED_INVENTORY_RVA);
    assignable = (assignable_fn)wl3_il2cpp_export("il2cpp_class_is_assignable_from");
    if (!usable_class || !usable_template_class || !item_source_class || !pc_class || !server_active || !netid_m || !get_ability_m ||
        !linked_m || !assignable || !wl3_list_field_layout_ok(wl3_class("", "Abilities"), "<abilities>k__BackingField")) {
        wl3_log("consumable_log post_init FAIL: ItemInstance_Usable=%p ItemTemplate_Usable=%p ItemAbilitySource=%p Pc=%p "
                "NetworkServer.s_Active=%p get_netId=%p AttackResult.GetAbility=%p (RVA 0x%X) Equipment.get_LinkedInventory=%p "
                "(RVA 0x%X) il2cpp_class_is_assignable_from=%p, or Abilities' list layout; no consumable lines",
                (void *)usable_class, (void *)usable_template_class, (void *)item_source_class, (void *)pc_class, (void *)server_active,
                (const void *)netid_m, (const void *)get_ability_m, GET_ABILITY_RVA, (const void *)linked_m, LINKED_INVENTORY_RVA,
                (void *)assignable);
        return 0;
    }
    if ((inner = wl3_rrf_wrap(&layer, on_command)) == NULL) {
        wl3_log("consumable_log post_init FAIL: refill_return_fix's sites have another layer; no consumable lines");
        return 0;
    }
    fire_original = inner->rpc_fire_bullet;
    play_original = inner->play_impact_effects;
    used_original = inner->on_item_used;
    unequip_original = inner->on_client_unequip;
    wl3_log("consumable_log ready: lines on every peer for the command, fire, impact, use, slot unequip and refill take of a usable "
            "slot's last consumable");
    return 1;
}

/* hookgen.py windows, all exact, no relative operand in the stolen bytes, each window unique in the image:
 * Bullet$$Impact RVA 0xFE5360: push rbp / push rbx / push rsi / lea rbp,[rsp-47h] (9 stolen) / sub rsp,90h /
 * cmp byte [rip+..],0.
 * InXile.Inventory.InventoryContents$$OnClientTake(ItemTemplate, int) RVA 0x1111DF0: mov [rsp+8],rbx (5 stolen) /
 * three more spills / push r14 / sub rsp,20h / mov ebp,r8d / mov rdi,rdx; 29 bytes match once. */
static const unsigned char impact_bytes[] = {0x40, 0x55, 0x53, 0x56, 0x48, 0x8d, 0x6c, 0x24, 0xb9, 0x48, 0x81, 0xec,
                                             0x90, 0x00, 0x00, 0x00, 0x80, 0x3d, 0x92, 0xeb, 0xbf, 0x02, 0x00};
static const unsigned char take_bytes[] = {0x48, 0x89, 0x5c, 0x24, 0x08, 0x48, 0x89, 0x6c, 0x24, 0x10, 0x48, 0x89, 0x74, 0x24, 0x18, 0x48,
                                           0x89, 0x7c, 0x24, 0x20, 0x41, 0x56, 0x48, 0x83, 0xec, 0x20, 0x41, 0x8b, 0xe8, 0x48, 0x8b, 0xfa};
static const wl3_hook hooks[] = {
    {{"Bullet$$Impact", 0xFE5360, impact_bytes, NULL, sizeof(impact_bytes), NULL, 0}, 9, (void *)impact_detour, &impact_original},
    {{"InXile.Inventory.InventoryContents$$OnClientTake", 0x1111DF0, take_bytes, NULL, sizeof(take_bytes), NULL, 0}, 5, (void *)take_detour,
     &take_original},
};
static const wl3_offset_check offsets[] = {
    {"UnityEngine", "Object", "m_CachedPtr", OBJECT_NATIVE},
    {"", "Mob", "equipment", MOB_EQUIPMENT},
    {"", "Mob", "abilities", MOB_ABILITIES},
    {"", "Abilities", "<abilities>k__BackingField", ABILITIES_LIST},
    {"", "Equipment", "mob", EQUIPMENT_MOB},
    {"", "Equipment", "equippedItems", EQUIPMENT_ITEMS},
    {"", "ItemInstance", "itemTemplate", ITEM_TEMPLATE},
    {"", "ItemInstance", "uid", ITEM_UID},
    {"", "ItemInstance", "itemStack", ITEM_STACK},
    {"", "ItemInstance_Equipment", "equipped", ITEM_EQUIPPED},
    {"", "ItemInstance_Equipment", "equippedSlot", ITEM_EQUIPPED_SLOT},
    {"InXile", "ItemStack", "count", STACK_COUNT},
    {"", "ItemTemplate_Usable", "isConsumable", USABLE_CONSUMABLE},
    {"", "Bullet", "result", BULLET_RESULT},
    {"", "Bullet", "attackingMob", BULLET_ATTACKER},
    {"", "AttackResult", "targetResults", RESULT_TARGETS},
    {"", "AttackResult", "abilityHash", RESULT_HASH},
    {"", "AbilityInstance", "template", ABILITY_TEMPLATE},
    {"", "AbilityInstance", "source", ABILITY_SOURCE},
    {"", "ItemAbilitySource", "item", SOURCE_ITEM},
    {"InXile.Inventory", "Inventory", "contents", INVENTORY_CONTENTS},
    {"InXile.Inventory", "InventoryContents", "items", CONTENTS_ITEMS},
    {"InXile.Inventory", "InventoryItem", "instance", INVENTORY_ITEM_INSTANCE},
};
static const char *const deps[] = {"ui_api", "refill_return_fix"};
static wl3_feature consumable_log = {"consumable_log", 0, NULL, 0, hooks, WL3_COUNT(hooks), offsets, WL3_COUNT(offsets), post, deps,
                                     WL3_COUNT(deps), 0, 0};
WL3_REGISTER(consumable_log);
