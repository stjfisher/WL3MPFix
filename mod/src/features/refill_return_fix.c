/* refill_return_fix: on a guest, when the host's remove of a usable slot (Equipment.RpcRemoveItem, sent from the host's
 * own use-complete of the slot's last consumable) applies before this peer's use-complete of that use, the item is spent
 * at the remove, before Equipment.OnClientUnequip puts it back into the party inventory, and the late use-complete is
 * skipped, whichever item it reaches; every copy then ends as the host's. docs/COMBAT.md, "A used-up consumable's
 * refill", has the race. */
#include "../core/early.h"
#include "../core/framework.h"
#include "../core/il2cpp.h"
#include "../game/players.h"
#include "consumable_log_logic.h"
#include "refill_return_fix_api.h"
#include "refill_return_fix_logic.h"
#include "ui_api.h"
#include <intrin.h>
#include <stdbool.h>
#include <stdio.h>
#include <string.h>
#pragma intrinsic(_ReturnAddress)

#define F(t, p, o) (*(t *)((unsigned char *)(p) + (o)))
#define OBJECT_NATIVE 0x10u
#define MOB_ZONE 0x88u
#define MOB_ABILITIES 0xE0u
#define ZONE_IN_COMBAT 0x4Au
#define ABILITIES_LIST 0x38u
#define EQUIPMENT_ITEMS 0xB0u
#define ITEM_TEMPLATE 0x10u
#define ITEM_UID 0x20u
#define ITEM_STACK 0x30u
#define ITEM_EQUIPPED 0x60u
#define ITEM_EQUIPPED_SLOT 0x64u
#define STACK_COUNT 0x18u
#define USABLE_CONSUMABLE 0x298u
#define RESULT_HASH 0x54u
#define ABILITY_TEMPLATE 0x10u
#define ABILITY_SOURCE 0x20u
#define SOURCE_ITEM 0x18u
#define LIST_ITEMS 0x10u
#define LIST_SIZE 0x18u
#define ARRAY_LENGTH 0x18u
#define ARRAY_DATA 0x20u
#define NETAI_MOB 0x30u
#define AIB_ACTIONS 0x38u
#define ATTACK_ABILITY 0x68u
#define ATTACK_RESULTS 0xD8u
#define GET_ABILITY_RVA 0xCACAB0u
#define ON_ITEM_USED_RVA 0xCEC2D0u
#define SET_COUNT_RVA 0xCEE5F0u
#define MOB_GET_ABILITY_RVA 0x81EE20u
#define MOB_ACTIVE_AI_RVA 0x81F350u
#define ACTIONS_SEEN 16
#define LINE_BYTES 512u

typedef bool (*assignable_fn)(Il2CppClass *klass, Il2CppClass *oklass);
typedef const MethodInfo *(*virtual_fn)(Il2CppObject *object, const MethodInfo *method);
typedef void (*ability_attack_fn)(void *network_ai, int32_t hash, void *target, bool ambush, void *position, bool lucky,
                                  uint64_t on_complete, const MethodInfo *m);
typedef void (*area_attack_fn)(void *network_ai, int32_t hash, void *targets, void *impact, void *aim, bool lucky, bool override_hit,
                               bool hit, bool override_kill, bool override_death, int32_t death_type, bool scripted, uint64_t on_complete,
                               const MethodInfo *m);
typedef void (*area_throw_fn)(void *network_ai, int32_t hash, void *targets, void *impact, void *aim, float angle, bool lucky,
                              const MethodInfo *m);
typedef void (*area_spawn_fn)(void *network_ai, int32_t hash, void *points, bool lucky, const MethodInfo *m);
typedef void (*move_and_melee_fn)(void *network_ai, int32_t hash, void *target, bool lucky, const MethodInfo *m);

static wl3_feature refill_return_fix;
static wl3_rrf_rpc_fire_bullet_fn fire_original;
static wl3_rrf_play_impact_effects_fn play_original;
static wl3_rrf_on_item_used_fn used_original;
static wl3_rrf_on_client_unequip_fn unequip_original;
static ability_attack_fn attack_original;
static area_attack_fn area_original;
static area_throw_fn throw_original;
static area_spawn_fn spawn_original;
static move_and_melee_fn melee_original;
static assignable_fn assignable;
static virtual_fn virtual_of;
static const MethodInfo *get_ability_m, *used_m, *set_count_m, *mob_ability_m, *active_ai_m;
static Il2CppClass *usable_class, *usable_template_class, *item_source_class, *server_class, *ranged_class, *attack_class;
static FieldInfo *server_active;

static const wl3_rrf_layer *outer;
static wl3_rrf_ability_commanded_fn told;
static void *impact_result;
static uint32_t unequip_rva;
static wl3_rrf_marks marks;
static unsigned written[WL3_RRF_LINE_KINDS];
static bool bypass;
static uint64_t (*clock_override)(void);

static uint64_t now_ms(void) { return clock_override ? clock_override() : GetTickCount64(); }
static bool alive(const void *object) { return object && F(void *, object, OBJECT_NATIVE); }
static Il2CppClass *class_of(const void *object) { return *(Il2CppClass *const *)object; }
static bool is_host(void) {
    bool host = false;
    return wl3_static_read(server_class, server_active, &host) && host;
}
static const char *peer(void) { return wl3_csl_peer(false, wl3_local_faction()); }
static bool usable(const void *item) { return item && class_of(item) == usable_class; }
static bool consumable_usable(void *item) {
    void *item_template;
    if (!usable(item)) return false;
    item_template = F(void *, item, ITEM_TEMPLATE);
    return item_template && assignable(usable_template_class, class_of(item_template)) && F(bool, item_template, USABLE_CONSUMABLE);
}
static int count_of(const void *item) {
    void *stack = item ? F(void *, item, ITEM_STACK) : NULL;
    return stack ? F(int, stack, STACK_COUNT) : -1;
}
static int slot_of(const void *item) { return F(bool, item, ITEM_EQUIPPED) ? F(int, item, ITEM_EQUIPPED_SLOT) : -1; }
static void uid_of(const void *item, char out[WL3_RRF_TEXT]) { wl3_ui_utf8(item ? F(void *, item, ITEM_UID) : NULL, out, WL3_RRF_TEXT); }
static bool in_fight(const void *mob) {
    void *zone = F(void *, mob, MOB_ZONE);
    return alive(zone) && F(bool, zone, ZONE_IN_COMBAT);
}
static void *array_item(void *array, int index) {
    return array && index >= 0 && (size_t)index < F(size_t, array, ARRAY_LENGTH) ? F(void *, array, ARRAY_DATA + (size_t)index * sizeof(void *))
                                                                                   : NULL;
}
/* The item Bullet.Impact's use-complete reaches: Pc.GetAbility(AttackResult.GetAbility()) takes the thrower's Abilities
 * entry for the ability's template, whose ItemAbilitySource holds the item; RpcFireBullet's itemSlot names a party
 * inventory slot, read only for a throw from the inventory and never by the impact. */
static void *ability_item(void *mob, void *result) {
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
bool wl3_rrf_result_of(const void *action, const void *result) {
    void *results = action && result ? F(void *, action, ATTACK_RESULTS) : NULL;
    size_t n = results ? F(size_t, results, ARRAY_LENGTH) : 0;
    for (size_t i = 0; i < n; ++i)
        if (F(void *, results, ARRAY_DATA + i * sizeof(void *)) == result) return true;
    return false;
}

/* ---- the host's ability command ------------------------------------------------------------------------------- */
/* The five bodies look the ability up with Mob.GetAbility(hash) and hand it to the active AI's CommandAbilityAttack
 * (directly, or through CommandAbilityMoveAndMeleeAttack, which queues a move after it) or CommandAbilityAreaAttack.
 * CommandAbilityAttack drops the command while the mob is still attacking; otherwise both clear the AI's actions and
 * queue a new AIAction_Attack, so the queued attack is the one with this ability that wasn't there before. */
typedef struct {
    wl3_rrf_command c;
    void *ability, *ai;
    void *before[ACTIONS_SEEN];
    int before_count;
} command_watch;
static void *ability_of_hash(void *mob, int32_t hash) {
    void *ability = NULL, *args[1] = {&hash};
    return wl3_ui_invoke_checked(mob_ability_m, mob, args, &ability) ? ability : NULL;
}
static void *active_ai(void *mob) {
    const MethodInfo *m = virtual_of((Il2CppObject *)mob, active_ai_m);
    void *ai = NULL;
    return m && wl3_ui_invoke_checked(m, mob, NULL, &ai) ? ai : NULL;
}
static void *actions_of(void *ai, int *size) {
    void *list = F(void *, ai, AIB_ACTIONS), *items = list ? F(void *, list, LIST_ITEMS) : NULL;
    *size = items ? F(int, list, LIST_SIZE) : 0;
    return items;
}
static bool attack_of(const void *action, const void *ability) {
    return action && class_of(action) == attack_class && F(void *, action, ATTACK_ABILITY) == ability;
}
static bool watch_command(void *network_ai, int32_t hash, command_watch *w) {
    void *mob, *source, *item, *ability_template, *items;
    int size;
    memset(w, 0, sizeof(*w));
    if (!network_ai || (is_host() && !outer)) return false;
    mob = F(void *, network_ai, NETAI_MOB);
    if (!alive(mob) || (w->ability = ability_of_hash(mob, hash)) == NULL) return false;
    source = F(void *, w->ability, ABILITY_SOURCE);
    item = source && class_of(source) == item_source_class ? F(void *, source, SOURCE_ITEM) : NULL;
    if (!consumable_usable(item) || !wl3_csl_usable_slot(slot_of(item)) || (w->ai = active_ai(mob)) == NULL) return false;
    items = actions_of(w->ai, &size);
    for (int i = 0; i < size; ++i) {
        void *a = array_item(items, i);
        if (!attack_of(a, w->ability)) continue;
        if (w->before_count == ACTIONS_SEEN) return false;
        w->before[w->before_count++] = a;
    }
    ability_template = F(void *, w->ability, ABILITY_TEMPLATE);
    w->c.mob = mob;
    w->c.item = item;
    w->c.slot = slot_of(item);
    w->c.count = count_of(item);
    w->c.ranged = ability_template && assignable(ranged_class, class_of(ability_template));
    return true;
}
static void *queued_attack(const command_watch *w) {
    void *items, *found = NULL;
    int size;
    items = actions_of(w->ai, &size);
    for (int i = 0; i < size; ++i) {
        void *a = array_item(items, i);
        bool before = false;
        if (!attack_of(a, w->ability)) continue;
        for (int k = 0; k < w->before_count && !before; ++k) before = w->before[k] == a;
        if (!before) found = a;
    }
    return found;
}

static void forget(wl3_rrf_mark *m) {
    for (int i = 0; i < WL3_RRF_HANDLES; ++i)
        if (m->handle[i]) wl3_gc_free(m->handle[i]);
    memset(m, 0, sizeof(*m));
}
static void sweep(uint64_t now) {
    for (unsigned i = 0; i < WL3_RRF_MARKS; ++i) {
        wl3_rrf_mark *m = &marks.slot[i];
        wl3_rrf_age why;
        char text[LINE_BYTES];
        if (m->state == WL3_RRF_FREE) continue;
        why = wl3_rrf_age_of(m->state, now - m->since_ms, alive(m->user), alive(m->user) && in_fight(m->user));
        if (why == WL3_RRF_KEEP) continue;
        if (wl3_rrf_format_dropped(text, sizeof(text), peer(), m, why)) wl3_debug("%s", text);
        forget(m);
    }
}
static void note_fire(void *mob, void *result) {
    void *item;
    wl3_rrf_mark *m;
    uint64_t now;
    int slot;
    if (is_host()) return;
    item = ability_item(mob, result);
    if (!consumable_usable(item)) return;
    now = now_ms();
    sweep(now);
    slot = slot_of(item);
    if ((m = wl3_rrf_pending_of_slot(&marks, mob, slot)) != NULL) forget(m);
    if (!wl3_rrf_marks_use(in_fight(mob), slot, count_of(item))) return;
    m = wl3_rrf_claim(&marks);
    forget(m);
    m->kind = WL3_RRF_THROW;
    m->user = mob;
    m->item = item;
    m->result = result;
    m->slot = slot;
    m->since_ms = now;
    m->handle[WL3_RRF_HANDLE_USER] = wl3_gc_handle(mob, 0);
    m->handle[WL3_RRF_HANDLE_ITEM] = wl3_gc_handle(item, 0);
    m->handle[WL3_RRF_HANDLE_RESULT] = wl3_gc_handle(result, 0);
    uid_of(item, m->uid);
    m->state = WL3_RRF_PENDING;
}
static void note_command(const wl3_rrf_command *c) {
    wl3_rrf_mark *m;
    uint64_t now;
    if (is_host() || c->ranged) return;
    now = now_ms();
    sweep(now);
    if ((m = wl3_rrf_pending_of_slot(&marks, c->mob, c->slot)) != NULL) forget(m);
    if (!wl3_rrf_marks_use(in_fight(c->mob), c->slot, c->count)) return;
    m = wl3_rrf_claim(&marks);
    forget(m);
    m->kind = WL3_RRF_COMMAND;
    m->user = c->mob;
    m->item = c->item;
    m->action = c->action;
    m->slot = c->slot;
    m->since_ms = now;
    m->handle[WL3_RRF_HANDLE_USER] = wl3_gc_handle(c->mob, 0);
    m->handle[WL3_RRF_HANDLE_ITEM] = wl3_gc_handle(c->item, 0);
    if (c->action) m->handle[WL3_RRF_HANDLE_ACTION] = wl3_gc_handle(c->action, 0);
    uid_of(c->item, m->uid);
    m->state = WL3_RRF_PENDING;
}

static void log_remove(wl3_rrf_line_kind kind, const wl3_rrf_mark *m, int before, int after) {
    wl3_rrf_remove_line line = {peer(), m->uid, wl3_csl_unequip_caller(unequip_rva), unequip_rva, m->slot, before, after, m->kind,
                                m->kind == WL3_RRF_COMMAND && !m->action};
    char text[LINE_BYTES];
    wl3_log_cap_verdict verdict = wl3_rrf_admit(written, kind);
    if (verdict == WL3_LOG_CAP_DROP) return;
    if (kind == WL3_RRF_LINE_SPENT)
        (void)wl3_rrf_format_spent(text, sizeof(text), &line, written[kind], verdict == WL3_LOG_CAP_WRITE_LAST);
    else
        (void)wl3_rrf_format_unspent(text, sizeof(text), &line, written[kind], verdict == WL3_LOG_CAP_WRITE_LAST);
    wl3_log("%s", text);
}
/* ItemInstance.set_Count is the decrement this peer's landing makes (ItemInstance_Usable.OnItemUsed's ItemStack.Remove(1),
 * its CountChanged and the item's Changed event included), called through il2cpp_runtime_invoke so a handler's exception
 * stops here rather than unwinding through OnClientUnequip. It writes the count before it raises CountChanged, so a
 * raise can follow a spend: the count, not the call's result, says whether the item was spent. */
static bool spend(void *item, int count) {
    int value = count - 1;
    void *args[1] = {&value};
    (void)wl3_ui_invoke_checked(set_count_m, item, args, NULL);
    return count_of(item) == value;
}
static void spend_before_return(void *equipment, int slot) {
    void *item = array_item(F(void *, equipment, EQUIPMENT_ITEMS), slot);
    wl3_rrf_mark *m;
    int before;
    sweep(now_ms());
    if (!item || (m = wl3_rrf_pending_item(&marks, item)) == NULL) return;
    before = count_of(item);
    switch (wl3_rrf_on_remove(wl3_rrf_from_remove_rpc(unequip_rva), before)) {
    case WL3_RRF_REMOVE_PASS: return;
    case WL3_RRF_REMOVE_CLEAR: forget(m); return;
    case WL3_RRF_REMOVE_SPEND:
        if (spend(item, before)) {
            m->state = WL3_RRF_SPENT;
            log_remove(WL3_RRF_LINE_SPENT, m, before, count_of(item));
            if (m->kind == WL3_RRF_COMMAND && !m->action) forget(m);
        } else {
            log_remove(WL3_RRF_LINE_UNSPENT, m, before, count_of(item));
            forget(m);
        }
        return;
    }
}
static bool skip_late_use(void *item) {
    wl3_rrf_mark *m;
    wl3_rrf_skip_line line;
    char reached[WL3_RRF_TEXT], text[LINE_BYTES];
    wl3_log_cap_verdict verdict;
    sweep(now_ms());
    if ((m = wl3_rrf_by_use(&marks, impact_result, wl3_rrf_result_of)) == NULL) return false;
    switch (wl3_rrf_on_use(m->state)) {
    case WL3_RRF_USE_RUN_AND_CLEAR: forget(m); return false;
    case WL3_RRF_USE_SKIP_AND_CLEAR: break;
    }
    verdict = wl3_rrf_admit(written, WL3_RRF_LINE_SKIPPED);
    if (verdict != WL3_LOG_CAP_DROP) {
        uid_of(item, reached);
        line.peer = peer();
        line.uid = m->uid;
        line.reached_uid = reached;
        line.slot = m->slot;
        line.count = count_of(item);
        line.kind = m->kind;
        (void)wl3_rrf_format_skipped(text, sizeof(text), &line, written[WL3_RRF_LINE_SKIPPED], verdict == WL3_LOG_CAP_WRITE_LAST);
        wl3_log("%s", text);
    }
    forget(m);
    return true;
}

static void fire_body(void *mob, void *result, bool from_inventory, int32_t item_slot, void *position, void *rotation, bool arc,
                      bool damage, const MethodInfo *m) {
    if (!bypass && mob && result) note_fire(mob, result);
    fire_original(mob, result, from_inventory, item_slot, position, rotation, arc, damage, m);
}
static void play_body(void *ability, void *attack_result, const MethodInfo *m) {
    void *saved = impact_result;
    impact_result = attack_result;
    __try {
        play_original(ability, attack_result, m);
    } __finally {
        impact_result = saved;
    }
}
static void used_body(void *item, const MethodInfo *m) {
    if (impact_result && wl3_rrf_any(&marks) && skip_late_use(item)) return;
    used_original(item, m);
}
static bool unequip_body(void *equipment, int32_t slot, bool refresh, void *being_equipped, const MethodInfo *m) {
    if (equipment && wl3_csl_usable_slot(slot) && wl3_rrf_any(&marks)) spend_before_return(equipment, slot);
    return unequip_original(equipment, slot, refresh, being_equipped, m);
}
static const wl3_rrf_layer inner = {fire_body, play_body, used_body, unequip_body};
static const wl3_rrf_layer *layer(void) { return outer ? outer : &inner; }
static void command_ran(command_watch *w) {
    w->c.action = queued_attack(w);
    if (!bypass) note_command(&w->c);
    if (outer) told(&w->c);
}

static wl3_rrf_fire_observer fire_observer;
int wl3_rrf_set_fire_observer(wl3_rrf_fire_observer observer) {
    if (observer && fire_observer && fire_observer != observer) return 0;
    fire_observer = observer;
    return 1;
}
static void fire_detour(void *mob, void *result, bool from_inventory, int32_t item_slot, void *position, void *rotation, bool arc,
                        bool damage, const MethodInfo *m) {
    if (!wl3_feature_active(&refill_return_fix)) {
        fire_original(mob, result, from_inventory, item_slot, position, rotation, arc, damage, m);
        return;
    }
    if (fire_observer && mob) fire_observer(mob);
    layer()->rpc_fire_bullet(mob, result, from_inventory, item_slot, position, rotation, arc, damage, m);
}
static void play_detour(void *ability, void *attack_result, const MethodInfo *m) {
    if (!wl3_feature_active(&refill_return_fix)) {
        play_original(ability, attack_result, m);
        return;
    }
    layer()->play_impact_effects(ability, attack_result, m);
}
static void used_detour(void *item, const MethodInfo *m) {
    if (!wl3_feature_active(&refill_return_fix)) {
        used_original(item, m);
        return;
    }
    layer()->on_item_used(item, m);
}
/* OnClientUnequip recurses for items whose requirement the unequip broke, so the caller's RVA is kept per call. */
static bool unequip_detour(void *equipment, int32_t slot, bool refresh, void *being_equipped, const MethodInfo *m) {
    uint32_t saved = unequip_rva;
    bool done = false;
    if (!wl3_feature_active(&refill_return_fix)) return unequip_original(equipment, slot, refresh, being_equipped, m);
    unequip_rva = wl3_rva_of(_ReturnAddress());
    __try {
        done = layer()->on_client_unequip(equipment, slot, refresh, being_equipped, m);
    } __finally {
        unequip_rva = saved;
    }
    return done;
}
/* A body that raises unwinds past the mark and the notification, which call managed code and so can't run from a
 * __finally (mod/docs/FRAMEWORK.md): that command goes unmarked, in the base game's order. */
static void attack_detour(void *network_ai, int32_t hash, void *target, bool ambush, void *position, bool lucky, uint64_t on_complete,
                          const MethodInfo *m) {
    command_watch w;
    bool watched = wl3_feature_active(&refill_return_fix) && watch_command(network_ai, hash, &w);
    attack_original(network_ai, hash, target, ambush, position, lucky, on_complete, m);
    if (watched) command_ran(&w);
}
static void area_detour(void *network_ai, int32_t hash, void *targets, void *impact, void *aim, bool lucky, bool override_hit, bool hit,
                        bool override_kill, bool override_death, int32_t death_type, bool scripted, uint64_t on_complete, const MethodInfo *m) {
    command_watch w;
    bool watched = wl3_feature_active(&refill_return_fix) && watch_command(network_ai, hash, &w);
    area_original(network_ai, hash, targets, impact, aim, lucky, override_hit, hit, override_kill, override_death, death_type, scripted, on_complete, m);
    if (watched) command_ran(&w);
}
static void throw_detour(void *network_ai, int32_t hash, void *targets, void *impact, void *aim, float angle, bool lucky, const MethodInfo *m) {
    command_watch w;
    bool watched = wl3_feature_active(&refill_return_fix) && watch_command(network_ai, hash, &w);
    throw_original(network_ai, hash, targets, impact, aim, angle, lucky, m);
    if (watched) command_ran(&w);
}
static void spawn_detour(void *network_ai, int32_t hash, void *points, bool lucky, const MethodInfo *m) {
    command_watch w;
    bool watched = wl3_feature_active(&refill_return_fix) && watch_command(network_ai, hash, &w);
    spawn_original(network_ai, hash, points, lucky, m);
    if (watched) command_ran(&w);
}
static void melee_detour(void *network_ai, int32_t hash, void *target, bool lucky, const MethodInfo *m) {
    command_watch w;
    bool watched = wl3_feature_active(&refill_return_fix) && watch_command(network_ai, hash, &w);
    melee_original(network_ai, hash, target, lucky, m);
    if (watched) command_ran(&w);
}

const wl3_rrf_layer *wl3_rrf_wrap(const wl3_rrf_layer *o, wl3_rrf_ability_commanded_fn commanded) {
    if (!o || !commanded || (outer && outer != o)) return NULL;
    outer = o;
    told = commanded;
    return &inner;
}
uint32_t wl3_rrf_unequip_return_rva(void) { return unequip_rva; }
int wl3_rrf_run_use(void *item, void *result) {
    void *saved = impact_result;
    int ran;
    if (!wl3_feature_active(&refill_return_fix) || !usable(item) || !used_m) return 0;
    impact_result = result;
    ran = wl3_ui_invoke_checked(used_m, item, NULL, NULL);
    impact_result = saved;
    return ran;
}
int wl3_rrf_debug_bypass(int on) {
    if (!wl3_local_test() || !wl3_settings()->debug_hooks) return -1;
    if (on >= 0) {
        if (on && !bypass)
            for (unsigned i = 0; i < WL3_RRF_MARKS; ++i) forget(&marks.slot[i]);
        bypass = on != 0;
        wl3_log("refill_return_fix LOCAL TEST bypass=%d (%s)", bypass ? 1 : 0,
                bypass ? "this peer keeps the base game's order for a usable slot's last consumable: no mark, spend or skip"
                       : "the fix marks, spends and skips on this peer again");
    }
    return bypass ? 1 : 0;
}
#ifdef WL3_RRF_TEST_SWITCH
void wl3_rrf_test_reset(void) {
    for (unsigned i = 0; i < WL3_RRF_MARKS; ++i) forget(&marks.slot[i]);
    memset(written, 0, sizeof(written));
    impact_result = NULL;
    unequip_rva = 0;
}
void wl3_rrf_test_clock(uint64_t (*clock)(void)) { clock_override = clock; }
unsigned wl3_rrf_test_live(void) {
    unsigned n = 0;
    for (unsigned i = 0; i < WL3_RRF_MARKS; ++i) n += marks.slot[i].state != WL3_RRF_FREE;
    return n;
}
#endif

static int post(void) {
    Il2CppClass *mob_class = wl3_class("", "Mob");
    usable_class = wl3_class("", "ItemInstance_Usable");
    usable_template_class = wl3_class("", "ItemTemplate_Usable");
    item_source_class = wl3_class("", "ItemAbilitySource");
    ranged_class = wl3_class("", "AbilityTemplateRanged");
    attack_class = wl3_class("", "AIAction_Attack");
    server_class = wl3_class("UnityEngine.Networking", "NetworkServer");
    server_active = server_class ? wl3_static_field(server_class, "s_Active") : NULL;
    get_ability_m = wl3_ui_method_rva(wl3_class("", "AttackResult"), "GetAbility", GET_ABILITY_RVA);
    used_m = usable_class ? wl3_ui_method_rva(usable_class, "OnItemUsed", ON_ITEM_USED_RVA) : NULL;
    set_count_m = wl3_ui_method_rva(wl3_class("", "ItemInstance"), "set_Count", SET_COUNT_RVA);
    mob_ability_m = wl3_ui_method_rva(mob_class, "GetAbility", MOB_GET_ABILITY_RVA);
    active_ai_m = wl3_ui_method_rva(mob_class, "GetActiveAI", MOB_ACTIVE_AI_RVA);
    assignable = (assignable_fn)wl3_il2cpp_export("il2cpp_class_is_assignable_from");
    virtual_of = (virtual_fn)wl3_il2cpp_export("il2cpp_object_get_virtual_method");
    if (!usable_class || !usable_template_class || !item_source_class || !ranged_class || !attack_class || !server_active || !get_ability_m ||
        !set_count_m || !mob_ability_m || !active_ai_m || !assignable || !virtual_of ||
        !wl3_list_field_layout_ok(wl3_class("", "Abilities"), "<abilities>k__BackingField") ||
        !wl3_list_field_layout_ok(wl3_class("", "AIBehaviour"), "actions")) {
        wl3_log("refill_return_fix post_init FAIL: ItemInstance_Usable=%p ItemTemplate_Usable=%p ItemAbilitySource=%p "
                "AbilityTemplateRanged=%p AIAction_Attack=%p NetworkServer.s_Active=%p AttackResult.GetAbility=%p (RVA 0x%X) "
                "ItemInstance.set_Count=%p (RVA 0x%X) Mob.GetAbility=%p (RVA 0x%X) Mob.GetActiveAI=%p (RVA 0x%X) "
                "il2cpp_class_is_assignable_from=%p il2cpp_object_get_virtual_method=%p, or the list layout of Abilities or "
                "AIBehaviour.actions; a guest's late use-complete keeps the base game's count",
                (void *)usable_class, (void *)usable_template_class, (void *)item_source_class, (void *)ranged_class, (void *)attack_class,
                (void *)server_active, (const void *)get_ability_m, GET_ABILITY_RVA, (const void *)set_count_m, SET_COUNT_RVA,
                (const void *)mob_ability_m, MOB_GET_ABILITY_RVA, (const void *)active_ai_m, MOB_ACTIVE_AI_RVA, (void *)assignable,
                (void *)virtual_of);
        return 0;
    }
    if (!used_m)
        wl3_log("refill_return_fix: ItemInstance_Usable.OnItemUsed not resolved at RVA 0x%X; the fix runs, the debug trigger's "
                "replay doesn't",
                ON_ITEM_USED_RVA);
    wl3_log("refill_return_fix ready: on a guest, a usable slot's last consumable whose remove comes before its use-complete here "
            "(a throw's landing or a use without a bullet) is spent at the remove, and the late use-complete skipped");
    return 1;
}

/* hookgen.py windows, all exact, no relative operand in the stolen bytes, each window unique in the image:
 * Mob$$RpcFireBullet RVA 0x82EB80: mov [rsp+18h],rbp (5 stolen) / push rsi / push r14 / push r15 / sub rsp,50h /
 * cmp byte [rip+..],0 / mov esi,r9d.
 * AbilityInstance$$PlayImpactEffects RVA 0xEF06E0: mov [rsp+20h],rsi (5 stolen) / push rdi / sub rsp,80h /
 * cmp byte [rip+..],0 / mov rsi,rdx.
 * ItemInstance_Usable$$OnItemUsed RVA 0xCEC2D0: push rbx / sub rsp,20h (6 stolen) / xor edx,edx / mov rbx,rcx /
 * call get_ItemTemplate / test rax,rax / je.
 * Equipment$$OnClientUnequip RVA 0xCCE9B0: mov [rsp+18h],r8b (5 stolen) / push rbx / push rdi / push r13 / push r15 /
 * sub rsp,38h / cmp byte [rip+..],0; 22 bytes match once.
 * NetworkAI$$RpcCommandAbilityAttack RVA 0x9413F0, $$RpcCommandAbilityAreaAttack 0x940CF0, $$RpcCommandAbilityAreaAttackWithThrow
 * 0x940AB0, $$RpcCommandAbilityAreaSpawn 0x940F60, $$RpcCommandAbilityMoveAndMeleeAttack 0x941620: mov [rsp+10h],rbx
 * (5 stolen) / two more spills / push r14 /
 * sub rsp,90h or A0h / cmp byte [rip+..],0; 31 bytes, each once. Each body's only direct caller is its InvokeRpc. */
static const unsigned char fire_bytes[] = {0x48, 0x89, 0x6c, 0x24, 0x18, 0x56, 0x41, 0x56, 0x41, 0x57, 0x48, 0x83,
                                           0xec, 0x50, 0x80, 0x3d, 0xfe, 0x82, 0x35, 0x03, 0x00, 0x41, 0x8b, 0xf1};
static const unsigned char play_bytes[] = {0x48, 0x89, 0x74, 0x24, 0x20, 0x57, 0x48, 0x81, 0xec, 0x80, 0x00, 0x00,
                                           0x00, 0x80, 0x3d, 0xe9, 0x2d, 0xcf, 0x02, 0x00, 0x48, 0x8b, 0xf2};
static const unsigned char used_bytes[] = {0x40, 0x53, 0x48, 0x83, 0xec, 0x20, 0x33, 0xd2, 0x48, 0x8b, 0xd9,
                                           0xe8, 0x70, 0x00, 0x00, 0x00, 0x48, 0x85, 0xc0, 0x74, 0x29};
static const unsigned char unequip_bytes[] = {0x44, 0x88, 0x44, 0x24, 0x18, 0x53, 0x57, 0x41, 0x55, 0x41, 0x57,
                                              0x48, 0x83, 0xec, 0x38, 0x80, 0x3d, 0x16, 0x39, 0xf1, 0x02, 0x00};
static const unsigned char attack_bytes[] = {0x48, 0x89, 0x5c, 0x24, 0x10, 0x48, 0x89, 0x6c, 0x24, 0x18, 0x48, 0x89, 0x7c, 0x24, 0x20, 0x41,
                                             0x56, 0x48, 0x81, 0xec, 0x90, 0x00, 0x00, 0x00, 0x80, 0x3d, 0xd4, 0x66, 0x24, 0x03, 0x00};
static const unsigned char area_bytes[] = {0x48, 0x89, 0x5c, 0x24, 0x10, 0x48, 0x89, 0x6c, 0x24, 0x18, 0x48, 0x89, 0x7c, 0x24, 0x20, 0x41,
                                           0x56, 0x48, 0x81, 0xec, 0xa0, 0x00, 0x00, 0x00, 0x80, 0x3d, 0xd6, 0x6d, 0x24, 0x03, 0x00};
static const unsigned char throw_bytes[] = {0x48, 0x89, 0x5c, 0x24, 0x10, 0x48, 0x89, 0x6c, 0x24, 0x18, 0x48, 0x89, 0x7c, 0x24, 0x20, 0x41,
                                            0x56, 0x48, 0x81, 0xec, 0xa0, 0x00, 0x00, 0x00, 0x80, 0x3d, 0x17, 0x70, 0x24, 0x03, 0x00};
static const unsigned char spawn_bytes[] = {0x48, 0x89, 0x5c, 0x24, 0x10, 0x48, 0x89, 0x74, 0x24, 0x18, 0x48, 0x89, 0x7c, 0x24, 0x20, 0x41,
                                            0x56, 0x48, 0x81, 0xec, 0xa0, 0x00, 0x00, 0x00, 0x80, 0x3d, 0x69, 0x6b, 0x24, 0x03, 0x00};
static const unsigned char melee_bytes[] = {0x48, 0x89, 0x5c, 0x24, 0x10, 0x48, 0x89, 0x74, 0x24, 0x18, 0x48, 0x89, 0x7c, 0x24, 0x20, 0x41,
                                            0x56, 0x48, 0x81, 0xec, 0x90, 0x00, 0x00, 0x00, 0x80, 0x3d, 0xa8, 0x64, 0x24, 0x03, 0x00};
static const wl3_hook hooks[] = {
    {{"Mob$$RpcFireBullet", 0x82EB80, fire_bytes, NULL, sizeof(fire_bytes), NULL, 0}, 5, (void *)fire_detour, &fire_original},
    {{"AbilityInstance$$PlayImpactEffects", 0xEF06E0, play_bytes, NULL, sizeof(play_bytes), NULL, 0}, 5, (void *)play_detour,
     &play_original},
    {{"ItemInstance_Usable$$OnItemUsed", 0xCEC2D0, used_bytes, NULL, sizeof(used_bytes), NULL, 0}, 6, (void *)used_detour, &used_original},
    {{"Equipment$$OnClientUnequip", 0xCCE9B0, unequip_bytes, NULL, sizeof(unequip_bytes), NULL, 0}, 5, (void *)unequip_detour,
     &unequip_original},
    {{"NetworkAI$$RpcCommandAbilityAttack", 0x9413F0, attack_bytes, NULL, sizeof(attack_bytes), NULL, 0}, 5, (void *)attack_detour,
     &attack_original},
    {{"NetworkAI$$RpcCommandAbilityAreaAttack", 0x940CF0, area_bytes, NULL, sizeof(area_bytes), NULL, 0}, 5, (void *)area_detour,
     &area_original},
    {{"NetworkAI$$RpcCommandAbilityAreaAttackWithThrow", 0x940AB0, throw_bytes, NULL, sizeof(throw_bytes), NULL, 0}, 5,
     (void *)throw_detour, &throw_original},
    {{"NetworkAI$$RpcCommandAbilityAreaSpawn", 0x940F60, spawn_bytes, NULL, sizeof(spawn_bytes), NULL, 0}, 5, (void *)spawn_detour,
     &spawn_original},
    {{"NetworkAI$$RpcCommandAbilityMoveAndMeleeAttack", 0x941620, melee_bytes, NULL, sizeof(melee_bytes), NULL, 0}, 5,
     (void *)melee_detour, &melee_original},
};
static const wl3_offset_check offsets[] = {
    {"UnityEngine", "Object", "m_CachedPtr", OBJECT_NATIVE},
    {"", "Mob", "combatZone", MOB_ZONE},
    {"", "Mob", "abilities", MOB_ABILITIES},
    {"", "CombatZone", "inCombat", ZONE_IN_COMBAT},
    {"", "Abilities", "<abilities>k__BackingField", ABILITIES_LIST},
    {"", "Equipment", "equippedItems", EQUIPMENT_ITEMS},
    {"", "ItemInstance", "itemTemplate", ITEM_TEMPLATE},
    {"", "ItemInstance", "uid", ITEM_UID},
    {"", "ItemInstance", "itemStack", ITEM_STACK},
    {"", "ItemInstance_Equipment", "equipped", ITEM_EQUIPPED},
    {"", "ItemInstance_Equipment", "equippedSlot", ITEM_EQUIPPED_SLOT},
    {"InXile", "ItemStack", "count", STACK_COUNT},
    {"", "ItemTemplate_Usable", "isConsumable", USABLE_CONSUMABLE},
    {"", "AttackResult", "abilityHash", RESULT_HASH},
    {"", "AbilityInstance", "template", ABILITY_TEMPLATE},
    {"", "AbilityInstance", "source", ABILITY_SOURCE},
    {"", "ItemAbilitySource", "item", SOURCE_ITEM},
    {"", "NetworkAI", "mob", NETAI_MOB},
    {"", "AIBehaviour", "actions", AIB_ACTIONS},
    {"", "AIAction_Attack", "ability", ATTACK_ABILITY},
    {"", "AIAction_Attack", "attackResults", ATTACK_RESULTS},
};
static const char *const deps[] = {"ui_api"};
static wl3_feature refill_return_fix = {"refill_return_fix", 0, NULL, 0, hooks, WL3_COUNT(hooks), offsets, WL3_COUNT(offsets), post,
                                        deps, WL3_COUNT(deps), 0, 0};
WL3_REGISTER(refill_return_fix);
