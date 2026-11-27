/* Framework and bridge stubs, and one thrower's world at the hooks' field offsets, with models of the base game's methods
 * the hooks sit on:
 * - Bullet.Impact: with a live attacker, target results and an ability hash, Mob.GetAbility finds the thrower's
 *   Abilities entry for the result's ability template and AbilityInstance.PlayImpactEffects runs on it;
 * - PlayImpactEffects: the ItemAbilitySource's item reaches ItemInstance_Usable.OnItemUsed, through its hooked entry;
 * - OnItemUsed: one off the stack, not below 0;
 * - Equipment.OnClientUnequip: refused when refuse_unequip is set; otherwise the slot emptied and the item, when it still
 *   counts one, merged into the party stack of its template (InventoryItem.Merge drains the item) or, without one, added
 *   as an entry of its own; with alternate_source set, ItemAbilityGranter moves the ability's source to that item;
 * - InventoryContents.OnClientTake: the count taken off the first stack of the template;
 * - ItemInstance.set_Count, invoked: the item's count set, not below 0; set_count_mode makes the invoke fail before
 *   the write, fail after it (a CountChanged or Changed handler raising) or succeed without it;
 * - the host's ability command (NetworkAI.RpcCommandAbilityAttack, its three area routes and its move-and-melee route):
 *   Mob.GetAbility(hash) finds the mob's Abilities entry for the hash's template and the active AI (Mob.GetActiveAI,
 *   through the virtual lookup) gets it; AIBehaviour_Base.CommandAbilityAttack drops the command while still_attacking is
 *   set, and otherwise, like CommandAbilityAreaAttack, clears the AI's actions and adds next_attack for the ability
 *   (after an AIAction_Turn when add_turn is set); CommandAbilityMoveAndMeleeAttack runs CommandAbilityAttack, then adds
 *   an AIAction_Move, dropped command or not;
 * - AIAction_Attack.Init (fk_init) builds its AttackResult, and Attack (fk_attack) runs Mob.ExecuteAttack on it, which
 *   looks the ability up again and, the result not being ranged, runs PlayImpactEffects through its hooked entry.
 * Include it in one translation unit per test, after the code under test. */
#pragma once
#include <windows.h>
#include <stdarg.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#define FO(t, p, o) (*(t *)((unsigned char *)(p) + (o)))
/* The features' offsets; each test checks the ones its feature uses against these. */
#define FK_NATIVE 0x10u
#define FK_MOB_ZONE 0x88u
#define FK_MOB_EQUIPMENT 0xB8u
#define FK_MOB_ABILITIES 0xE0u
#define FK_ABILITIES_LIST 0x38u
#define FK_EQUIPMENT_MOB 0x80u
#define FK_EQUIPMENT_ITEMS 0xB0u
#define FK_ITEM_TEMPLATE 0x10u
#define FK_ITEM_UID 0x20u
#define FK_ITEM_STACK 0x30u
#define FK_ITEM_EQUIPPED 0x60u
#define FK_ITEM_SLOT 0x64u
#define FK_STACK_COUNT 0x18u
#define FK_CONSUMABLE 0x298u
#define FK_BULLET_RESULT 0x38u
#define FK_BULLET_ATTACKER 0x50u
#define FK_RESULT_TARGETS 0x20u
#define FK_RESULT_HASH 0x54u
#define FK_ABILITY_TEMPLATE 0x10u
#define FK_ABILITY_SOURCE 0x20u
#define FK_SOURCE_ITEM 0x18u
#define FK_INVENTORY_CONTENTS 0x30u
#define FK_CONTENTS_ITEMS 0x38u
#define FK_ENTRY_INSTANCE 0x20u
#define FK_ZONE_IN_COMBAT 0x4Au
#define FK_LIST_ITEMS 0x10u
#define FK_LIST_SIZE 0x18u
#define FK_ARRAY_LENGTH 0x18u
#define FK_ARRAY_DATA 0x20u
#define FK_NETAI_MOB 0x30u
#define FK_AIB_ACTIONS 0x38u
#define FK_ATTACK_ABILITY 0x68u
#define FK_ATTACK_RESULTS 0xD8u
#define FK_HASH 77
#define FK_SLOT 24
#define FK_PARTY 17
#define FK_MAX_LOG 1024
#define FK_HANDLE_CAP 4096
#define MANAGED_THROW 0xE0434352u

typedef struct {
    const char *name;
} fake_class;
typedef struct {
    unsigned char b[0x300];
} fake_obj;
typedef struct {
    fake_class *klass;
    char text[64];
} fake_string;
typedef struct {
    void *code;
} fake_method;

static fake_class usable_cls = {"ItemInstance_Usable"}, usable_template_cls = {"ItemTemplate_Usable"}, item_source_cls = {"ItemAbilitySource"},
                  pc_cls = {"Pc"}, npc_cls = {"Npc"}, other_cls = {"Other"}, plain_cls = {"Plain"}, server_cls = {"NetworkServer"},
                  attack_result_cls = {"AttackResult"}, equipment_cls = {"Equipment"}, abilities_cls = {"Abilities"}, behaviour_cls = {"NetworkBehaviour"},
                  game_cls = {"Game"}, item_instance_cls = {"ItemInstance"}, mob_cls = {"Mob"}, aib_cls = {"AIBehaviour"},
                  attack_action_cls = {"AIAction_Attack"}, turn_action_cls = {"AIAction_Turn"}, move_action_cls = {"AIAction_Move"},
                  ranged_template_cls = {"AbilityTemplateRanged"};
static fake_method netid_method, get_ability_method, linked_method, used_method, loading_method, set_count_method, mob_ability_method,
    active_ai_method;
static char server_field;

typedef struct {
    fake_obj mob, equipment, slots, abilities, ability_list, ability_array, ability, source, item, stack, item_template,
        ability_template, inventory, contents, sorted, values, entry, party_item, party_stack, result, bullet, zone, game, other_item,
        other_stack, other_result, decoy, decoy_source, decoy_template, entry2, party_item2, party_stack2, entry3, refill_item,
        refill_stack, netai, ai, actions, action_array, attack, attack2, turn, move, results, results2, own_result, own_result2;
    fake_string uid, party_uid, other_uid, refill_uid, name;
    uint32_t net;
} fake_world;
static fake_world w;

static void set_class(fake_obj *o, fake_class *c) { FO(fake_class *, o, 0) = c; }
static void world_reset(void) {
    memset(&w, 0, sizeof(w));
    set_class(&w.mob, &pc_cls);
    FO(void *, &w.mob, FK_NATIVE) = &w.mob;
    FO(void *, &w.mob, FK_MOB_EQUIPMENT) = &w.equipment;
    FO(void *, &w.mob, FK_MOB_ABILITIES) = &w.abilities;
    FO(void *, &w.mob, FK_MOB_ZONE) = &w.zone;
    FO(bool, &w.zone, FK_ZONE_IN_COMBAT) = true;
    FO(void *, &w.zone, FK_NATIVE) = &w.zone;
    set_class(&w.equipment, &equipment_cls);
    FO(void *, &w.equipment, FK_EQUIPMENT_MOB) = &w.mob;
    FO(void *, &w.equipment, FK_EQUIPMENT_ITEMS) = &w.slots;
    FO(size_t, &w.slots, FK_ARRAY_LENGTH) = 34;
    FO(void *, &w.slots, FK_ARRAY_DATA + FK_SLOT * sizeof(void *)) = &w.item;
    FO(void *, &w.abilities, FK_ABILITIES_LIST) = &w.ability_list;
    FO(void *, &w.ability_list, FK_LIST_ITEMS) = &w.ability_array;
    FO(int, &w.ability_list, FK_LIST_SIZE) = 1;
    FO(size_t, &w.ability_array, FK_ARRAY_LENGTH) = 4;
    FO(void *, &w.ability_array, FK_ARRAY_DATA) = &w.ability;
    FO(void *, &w.ability, FK_ABILITY_TEMPLATE) = &w.ability_template;
    FO(void *, &w.ability, FK_ABILITY_SOURCE) = &w.source;
    set_class(&w.source, &item_source_cls);
    FO(void *, &w.source, FK_SOURCE_ITEM) = &w.item;
    set_class(&w.item, &usable_cls);
    FO(void *, &w.item, FK_ITEM_TEMPLATE) = &w.item_template;
    FO(void *, &w.item, FK_ITEM_UID) = &w.uid;
    FO(void *, &w.item, FK_ITEM_STACK) = &w.stack;
    FO(bool, &w.item, FK_ITEM_EQUIPPED) = true;
    FO(int, &w.item, FK_ITEM_SLOT) = FK_SLOT;
    FO(int, &w.stack, FK_STACK_COUNT) = 1;
    set_class(&w.item_template, &usable_template_cls);
    FO(bool, &w.item_template, FK_CONSUMABLE) = true;
    FO(void *, &w.inventory, FK_INVENTORY_CONTENTS) = &w.contents;
    FO(void *, &w.contents, FK_CONTENTS_ITEMS) = &w.sorted;
    FO(size_t, &w.values, FK_ARRAY_LENGTH) = 8;
    FO(void *, &w.values, FK_ARRAY_DATA) = &w.entry;
    FO(void *, &w.entry, FK_ENTRY_INSTANCE) = &w.party_item;
    set_class(&w.party_item, &usable_cls);
    FO(void *, &w.party_item, FK_ITEM_TEMPLATE) = &w.item_template;
    FO(void *, &w.party_item, FK_ITEM_UID) = &w.party_uid;
    FO(void *, &w.party_item, FK_ITEM_STACK) = &w.party_stack;
    FO(int, &w.party_stack, FK_STACK_COUNT) = FK_PARTY;
    FO(void *, &w.values, FK_ARRAY_DATA + sizeof(void *)) = &w.entry2;
    FO(void *, &w.entry2, FK_ENTRY_INSTANCE) = &w.party_item2;
    set_class(&w.party_item2, &usable_cls);
    FO(void *, &w.party_item2, FK_ITEM_TEMPLATE) = &w.decoy_template;
    FO(void *, &w.party_item2, FK_ITEM_STACK) = &w.party_stack2;
    FO(int, &w.party_stack2, FK_STACK_COUNT) = 5;
    FO(void *, &w.decoy, FK_ABILITY_TEMPLATE) = &w.decoy_template;
    FO(void *, &w.decoy, FK_ABILITY_SOURCE) = &w.decoy_source;
    set_class(&w.decoy_source, &item_source_cls);
    FO(void *, &w.decoy_source, FK_SOURCE_ITEM) = &w.other_item;
    set_class(&w.result, &attack_result_cls);
    FO(void *, &w.result, FK_RESULT_TARGETS) = &w.values;
    FO(int, &w.result, FK_RESULT_HASH) = 77;
    set_class(&w.other_result, &attack_result_cls);
    FO(void *, &w.other_result, FK_RESULT_TARGETS) = &w.values;
    FO(int, &w.other_result, FK_RESULT_HASH) = 78;
    FO(void *, &w.bullet, FK_BULLET_RESULT) = &w.result;
    FO(void *, &w.bullet, FK_BULLET_ATTACKER) = &w.mob;
    set_class(&w.other_item, &usable_cls);
    FO(void *, &w.other_item, FK_ITEM_TEMPLATE) = &w.item_template;
    FO(void *, &w.other_item, FK_ITEM_UID) = &w.other_uid;
    FO(void *, &w.other_item, FK_ITEM_STACK) = &w.other_stack;
    FO(int, &w.other_stack, FK_STACK_COUNT) = 2;
    set_class(&w.refill_item, &usable_cls);
    FO(void *, &w.refill_item, FK_ITEM_TEMPLATE) = &w.item_template;
    FO(void *, &w.refill_item, FK_ITEM_UID) = &w.refill_uid;
    FO(void *, &w.refill_item, FK_ITEM_STACK) = &w.refill_stack;
    FO(int, &w.refill_stack, FK_STACK_COUNT) = 1;
    w.uid.klass = w.party_uid.klass = w.other_uid.klass = w.refill_uid.klass = w.name.klass = &plain_cls;
    snprintf(w.uid.text, sizeof(w.uid.text), "slot-item-41");
    snprintf(w.party_uid.text, sizeof(w.party_uid.text), "party-41fee39a");
    snprintf(w.other_uid.text, sizeof(w.other_uid.text), "other-item-7");
    snprintf(w.refill_uid.text, sizeof(w.refill_uid.text), "refill-item-9");
    snprintf(w.name.text, sizeof(w.name.text), "Grenade_Shrink");
    w.net = 412;
    FO(void *, &w.netai, FK_NETAI_MOB) = &w.mob;
    FO(void *, &w.ai, FK_AIB_ACTIONS) = &w.actions;
    FO(void *, &w.actions, FK_LIST_ITEMS) = &w.action_array;
    FO(size_t, &w.action_array, FK_ARRAY_LENGTH) = 8;
    set_class(&w.attack, &attack_action_cls);
    set_class(&w.attack2, &attack_action_cls);
    set_class(&w.turn, &turn_action_cls);
    set_class(&w.move, &move_action_cls);
    FO(size_t, &w.results, FK_ARRAY_LENGTH) = 1;
    FO(void *, &w.results, FK_ARRAY_DATA) = &w.own_result;
    FO(size_t, &w.results2, FK_ARRAY_LENGTH) = 1;
    FO(void *, &w.results2, FK_ARRAY_DATA) = &w.own_result2;
    set_class(&w.own_result, &attack_result_cls);
    FO(void *, &w.own_result, FK_RESULT_TARGETS) = &w.values;
    FO(int, &w.own_result, FK_RESULT_HASH) = FK_HASH;
    set_class(&w.own_result2, &attack_result_cls);
    FO(void *, &w.own_result2, FK_RESULT_TARGETS) = &w.values;
    FO(int, &w.own_result2, FK_RESULT_HASH) = FK_HASH;
}
static void use_names_stim(void) { snprintf(w.name.text, sizeof(w.name.text), "ITM_Consumable_Healing_MedHypo"); }
static bool known_result(const void *result) {
    return result == &w.result || result == &w.other_result || result == &w.own_result || result == &w.own_result2;
}
static void decoy_first(void) {
    FO(void *, &w.ability_array, FK_ARRAY_DATA) = &w.decoy;
    FO(void *, &w.ability_array, FK_ARRAY_DATA + sizeof(void *)) = &w.ability;
    FO(int, &w.ability_list, FK_LIST_SIZE) = 2;
}
static int item_count(void) { return FO(int, &w.stack, FK_STACK_COUNT); }
static int party_count(void) { return FO(int, &w.party_stack, FK_STACK_COUNT); }
static void *slot_held(void) { return FO(void *, &w.slots, FK_ARRAY_DATA + FK_SLOT * sizeof(void *)); }
static void *source_item(void) { return FO(void *, &w.source, FK_SOURCE_ITEM); }
static void equip_in(int slot, fake_obj *item) {
    FO(void *, &w.slots, FK_ARRAY_DATA + (size_t)slot * sizeof(void *)) = item;
    FO(bool, item, FK_ITEM_EQUIPPED) = true;
    FO(int, item, FK_ITEM_SLOT) = slot;
}
static void no_party_stack(void) {
    FO(void *, &w.values, FK_ARRAY_DATA) = &w.entry2;
    FO(void *, &w.values, FK_ARRAY_DATA + sizeof(void *)) = NULL;
}
static void ability_removed(void) { FO(int, &w.ability_list, FK_LIST_SIZE) = 0; }
static void refill_lands(void) {
    equip_in(FK_SLOT, &w.refill_item);
    FO(void *, &w.source, FK_SOURCE_ITEM) = &w.refill_item;
    FO(int, &w.ability_list, FK_LIST_SIZE) = 1;
}

/* ---- framework and bridge stubs -------------------------------------------------------------------------------- */
static char log_lines[FK_MAX_LOG][720];
static int logs;
static const char *const csl_kinds[6] = {"fire", "impact", "use", "unequip", "take", "command"};
static int csl_lines[6];
static const char *inactive_feature;
static bool server_on, loading_now, assignable_export = true, virtual_export = true, list_layout_ok = true, actions_layout_ok = true;
static bool still_attacking, add_turn;
static fake_obj *next_attack;
static int mob_ability_calls, active_ai_calls;
static int local_faction = 232;
static uint32_t return_rva;
static const char *unresolved, *unresolved_method;
static bool local_test_on = true, debug_hooks_on = true;
static int handles_live, handles_made, handle_errors;
static void *handle_targets[FK_HANDLE_CAP + 1];
static bool handle_freed[FK_HANDLE_CAP + 1];
static fake_obj *alternate_source;
static bool refuse_unequip, used_invoke_fails;
typedef enum { FK_SET_COUNT_WRITES, FK_SET_COUNT_FAILS_UNWRITTEN, FK_SET_COUNT_FAILS_WRITTEN, FK_SET_COUNT_KEEPS } fk_set_count_mode;
static fk_set_count_mode set_count_mode;
static int set_count_calls;
static int get_ability_calls, linked_calls, ui_reads, ui_utf8s;
static void (*play_entry)(void *ability, void *attack_result, const MethodInfo *m);
static void (*used_entry)(void *item, const MethodInfo *m);
static int used_runs, plays, raise_in_impact;

int wl3_feature_active(const wl3_feature *f) { return f && !(inactive_feature && !strcmp(f->name, inactive_feature)); }
void wl3_log(const char *fmt, ...) {
    va_list a;
    va_start(a, fmt);
    vsnprintf(log_lines[logs % FK_MAX_LOG], sizeof(log_lines[0]), fmt, a);
    va_end(a);
    if (!strncmp(log_lines[logs % FK_MAX_LOG], "consumable_log: peer=", 21)) {
        const char *kind = strchr(log_lines[logs % FK_MAX_LOG] + 21, ' ');
        for (int k = 0; kind && k < 6; ++k)
            if (!strncmp(kind + 1, csl_kinds[k], strlen(csl_kinds[k])) && kind[1 + strlen(csl_kinds[k])] == ' ') ++csl_lines[k];
    }
    ++logs;
}
void wl3_debug(const char *fmt, ...) {
    va_list a;
    va_start(a, fmt);
    vsnprintf(log_lines[logs % FK_MAX_LOG], sizeof(log_lines[0]), fmt, a);
    va_end(a);
    ++logs;
}
static const char *last_log(void) { return logs ? log_lines[(logs - 1) % FK_MAX_LOG] : ""; }
static int count_logs_since(int before, const char *prefix) {
    int n = 0;
    for (int i = before; i < logs; ++i)
        if (!strncmp(log_lines[i % FK_MAX_LOG], prefix, strlen(prefix))) ++n;
    return n;
}
static const char *log_since(int before, const char *prefix) {
    for (int i = before; i < logs; ++i)
        if (!strncmp(log_lines[i % FK_MAX_LOG], prefix, strlen(prefix))) return log_lines[i % FK_MAX_LOG];
    return "";
}
void *wl3_ui_unbox(void *o) { return o; }
void wl3_ui_utf8(void *s, char *out, size_t n) {
    ++ui_utf8s;
    out[0] = 0;
    if (s) snprintf(out, n, "%s", ((fake_string *)s)->text);
}
void *wl3_ui_call(void *o, const char *name, int argc, void **args) {
    (void)argc;
    (void)args;
    return o && !strcmp(name, "get_TemplateName") && FO(void *, o, FK_ITEM_TEMPLATE) == &w.item_template ? &w.name : NULL;
}
int wl3_ui_read(void *o, const char *name, void *out) {
    ++ui_reads;
    if (o == &w.sorted && !strcmp(name, "values")) {
        *(void **)out = &w.values;
        return 1;
    }
    if (o == &w.sorted && !strcmp(name, "_size")) {
        int n = 0;
        while (n < 8 && FO(void *, &w.values, FK_ARRAY_DATA + (size_t)n * sizeof(void *))) ++n;
        *(int *)out = n;
        return 1;
    }
    if (o && !strcmp(name, "uid")) {
        *(void **)out = FO(void *, o, FK_ITEM_UID);
        return 1;
    }
    return 0;
}
void *wl3_ui_get(void *o, const char *name) {
    void *p = NULL;
    (void)wl3_ui_read(o, name, &p);
    return p;
}
void *wl3_ui_singleton(const char *ns, const char *type) { return !*ns && !strcmp(type, "Game") ? &w.game : NULL; }
static bool loading_box;
static void *ability_with_template(void *mob, const void *ability_template) {
    void *list = FO(void *, FO(void *, mob, FK_MOB_ABILITIES), FK_ABILITIES_LIST), *array = FO(void *, list, FK_LIST_ITEMS);
    for (int i = 0; ability_template && i < FO(int, list, FK_LIST_SIZE); ++i) {
        void *ability = FO(void *, array, FK_ARRAY_DATA + (size_t)i * sizeof(void *));
        if (ability && FO(void *, ability, FK_ABILITY_TEMPLATE) == ability_template) return ability;
    }
    return NULL;
}
static void *hash_template(int hash) { return hash == FK_HASH || hash == 78 ? &w.ability_template : NULL; }
int wl3_ui_invoke_checked(const MethodInfo *m, void *o, void **args, void **out) {
    (void)args;
    if (out) *out = NULL;
    if (m == (const MethodInfo *)&netid_method && o) {
        if (out) *out = o == &w.mob ? &w.net : NULL;
        return 1;
    }
    if (m == (const MethodInfo *)&get_ability_method && o) {
        ++get_ability_calls;
        if (out) *out = known_result(o) ? &w.ability_template : NULL;
        return 1;
    }
    if (m == (const MethodInfo *)&mob_ability_method && o && args) {
        ++mob_ability_calls;
        if (out) *out = ability_with_template(o, hash_template(*(int *)args[0]));
        return 1;
    }
    if (m == (const MethodInfo *)&active_ai_method && o) {
        ++active_ai_calls;
        if (out) *out = FO(void *, o, FK_NATIVE) ? &w.ai : NULL;
        return 1;
    }
    if (m == (const MethodInfo *)&linked_method && o == &w.equipment) {
        ++linked_calls;
        if (out) *out = &w.inventory;
        return 1;
    }
    if (m == (const MethodInfo *)&loading_method) {
        loading_box = loading_now;
        if (out) *out = &loading_box;
        return 1;
    }
    if (m == (const MethodInfo *)&used_method && o) {
        if (used_invoke_fails) return 0;
        used_entry(o, (const MethodInfo *)&used_method);
        return 1;
    }
    if (m == (const MethodInfo *)&set_count_method && o && args) {
        int value = *(int *)args[0];
        ++set_count_calls;
        if (set_count_mode == FK_SET_COUNT_FAILS_UNWRITTEN) return 0;
        if (set_count_mode == FK_SET_COUNT_KEEPS) return 1;
        FO(int, FO(void *, o, FK_ITEM_STACK), FK_STACK_COUNT) = value < 0 ? 0 : value;
        return set_count_mode != FK_SET_COUNT_FAILS_WRITTEN;
    }
    return 0;
}
uint32_t wl3_gc_handle(Il2CppObject *o, int pinned) {
    (void)pinned;
    if (!o || handles_made >= FK_HANDLE_CAP) return 0;
    handle_targets[++handles_made] = o;
    handle_freed[handles_made] = false;
    ++handles_live;
    return (uint32_t)handles_made;
}
Il2CppObject *wl3_gc_target(uint32_t h) { return h && h <= (uint32_t)handles_made && !handle_freed[h] ? (Il2CppObject *)handle_targets[h] : NULL; }
void wl3_gc_free(uint32_t h) {
    if (!h || h > (uint32_t)handles_made || handle_freed[h]) {
        ++handle_errors;
        return;
    }
    handle_freed[h] = true;
    --handles_live;
}
FieldInfo *wl3_static_field(Il2CppClass *c, const char *name) {
    return c == (Il2CppClass *)&server_cls && !strcmp(name, "s_Active") && !(unresolved && !strcmp(unresolved, "s_Active"))
               ? (FieldInfo *)&server_field
               : NULL;
}
int wl3_static_read(Il2CppClass *c, FieldInfo *f, void *out) {
    if (c != (Il2CppClass *)&server_cls || f != (FieldInfo *)&server_field) return 0;
    *(bool *)out = server_on;
    return 1;
}
int wl3_local_faction(void) { return local_faction; }
DWORD wl3_rva_of(const void *address) {
    (void)address;
    return return_rva;
}
static bool named(const char *what) { return !(unresolved && !strcmp(unresolved, what)); }
Il2CppClass *wl3_class(const char *ns, const char *name) {
    static const struct {
        const char *ns, *name;
        fake_class *cls;
    } rows[] = {
        {"", "ItemInstance_Usable", &usable_cls}, {"", "ItemTemplate_Usable", &usable_template_cls},
        {"", "ItemAbilitySource", &item_source_cls}, {"", "Pc", &pc_cls}, {"UnityEngine.Networking", "NetworkServer", &server_cls},
        {"UnityEngine.Networking", "NetworkBehaviour", &behaviour_cls}, {"", "AttackResult", &attack_result_cls},
        {"", "Equipment", &equipment_cls}, {"", "Abilities", &abilities_cls}, {"", "Game", &game_cls},
        {"", "ItemInstance", &item_instance_cls}, {"", "Mob", &mob_cls}, {"", "AIBehaviour", &aib_cls},
        {"", "AIAction_Attack", &attack_action_cls}, {"", "AbilityTemplateRanged", &ranged_template_cls},
    };
    for (size_t i = 0; i < sizeof(rows) / sizeof(rows[0]); ++i)
        if (!strcmp(rows[i].ns, ns) && !strcmp(rows[i].name, name)) return named(name) ? (Il2CppClass *)rows[i].cls : NULL;
    return NULL;
}
const MethodInfo *wl3_method(Il2CppClass *c, const char *name, int argc) {
    return c == (Il2CppClass *)&behaviour_cls && !strcmp(name, "get_netId") && !argc && named(name) ? (const MethodInfo *)&netid_method : NULL;
}
int wl3_local_test(void) { return local_test_on; }
const wl3_config *wl3_settings(void) {
    static wl3_config config;
    config.debug_hooks = debug_hooks_on;
    return &config;
}
static bool method_named(Il2CppClass *c, const char *name) {
    char full[128];
    snprintf(full, sizeof(full), "%s.%s", c ? ((fake_class *)c)->name : "", name);
    return named(name) && !(unresolved_method && !strcmp(unresolved_method, full));
}
const MethodInfo *wl3_ui_method_rva(Il2CppClass *c, const char *name, DWORD rva) {
    if (!method_named(c, name)) return NULL;
    if (c == (Il2CppClass *)&attack_result_cls && !strcmp(name, "GetAbility") && rva == 0xCACAB0u) return (const MethodInfo *)&get_ability_method;
    if (c == (Il2CppClass *)&equipment_cls && !strcmp(name, "get_LinkedInventory") && rva == 0xCD4C20u) return (const MethodInfo *)&linked_method;
    if (c == (Il2CppClass *)&usable_cls && !strcmp(name, "OnItemUsed") && rva == 0xCEC2D0u) return (const MethodInfo *)&used_method;
    if (c == (Il2CppClass *)&game_cls && !strcmp(name, "IsLoading") && rva == 0x9EE370u) return (const MethodInfo *)&loading_method;
    if (c == (Il2CppClass *)&item_instance_cls && !strcmp(name, "set_Count") && rva == 0xCEE5F0u) return (const MethodInfo *)&set_count_method;
    if (c == (Il2CppClass *)&mob_cls && !strcmp(name, "GetAbility") && rva == 0x81EE20u) return (const MethodInfo *)&mob_ability_method;
    if (c == (Il2CppClass *)&mob_cls && !strcmp(name, "GetActiveAI") && rva == 0x81F350u) return (const MethodInfo *)&active_ai_method;
    return NULL;
}
static bool fake_assignable(Il2CppClass *klass, Il2CppClass *oklass) { return klass == oklass; }
static const MethodInfo *fake_virtual(Il2CppObject *object, const MethodInfo *method) { return object ? method : NULL; }
FARPROC wl3_il2cpp_export(const char *name) {
    if (assignable_export && !strcmp(name, "il2cpp_class_is_assignable_from")) return (FARPROC)fake_assignable;
    return virtual_export && !strcmp(name, "il2cpp_object_get_virtual_method") ? (FARPROC)fake_virtual : NULL;
}
int wl3_list_field_layout_ok(Il2CppClass *owner, const char *field) {
    if (owner == (Il2CppClass *)&aib_cls && !strcmp(field, "actions")) return actions_layout_ok;
    return list_layout_ok && owner == (Il2CppClass *)&abilities_cls && !strcmp(field, "<abilities>k__BackingField");
}

/* ---- the base game's methods ----------------------------------------------------------------------------------- */
static void raise_managed(void) { RaiseException(MANAGED_THROW, 0, 0, NULL); }
static void model_fire(void *mob, void *result, bool from_inventory, int32_t item_slot, void *position, void *rotation, bool arc, bool damage,
                       const MethodInfo *m) {
    (void)mob, (void)result, (void)from_inventory, (void)item_slot, (void)position, (void)rotation, (void)arc, (void)damage, (void)m;
}
static void *ability_for(void *mob, void *result) { return ability_with_template(mob, known_result(result) ? &w.ability_template : NULL); }
static void model_impact(void *bullet, const MethodInfo *m) {
    void *result = FO(void *, bullet, FK_BULLET_RESULT), *mob = FO(void *, bullet, FK_BULLET_ATTACKER), *ability;
    (void)m;
    if (mob && FO(void *, mob, FK_NATIVE) && FO(void *, result, FK_RESULT_TARGETS) && FO(int, result, FK_RESULT_HASH) != -1 &&
        (ability = ability_for(mob, result)) != NULL)
        play_entry(ability, result, NULL);
    if (raise_in_impact) raise_managed();
}
static void model_play(void *ability, void *attack_result, const MethodInfo *m) {
    void *source = FO(void *, ability, FK_ABILITY_SOURCE);
    (void)attack_result;
    (void)m;
    ++plays;
    if (source && FO(fake_class *, source, 0) == &item_source_cls && FO(void *, source, FK_SOURCE_ITEM))
        used_entry(FO(void *, source, FK_SOURCE_ITEM), (const MethodInfo *)&used_method);
}
static void model_used(void *item, const MethodInfo *m) {
    void *stack = FO(void *, item, FK_ITEM_STACK);
    (void)m;
    ++used_runs;
    if (FO(int, stack, FK_STACK_COUNT) > 0) --FO(int, stack, FK_STACK_COUNT);
}
static bool model_unequip(void *equipment, int32_t slot, bool refresh, void *being_equipped, const MethodInfo *m) {
    void **cell = &FO(void *, FO(void *, equipment, FK_EQUIPMENT_ITEMS), FK_ARRAY_DATA + (size_t)slot * sizeof(void *)), *item = *cell, *stack;
    bool party_stack = FO(void *, &w.values, FK_ARRAY_DATA) == &w.entry;
    (void)refresh, (void)being_equipped, (void)m;
    if (refuse_unequip) return false;
    if (!item) return true;
    *cell = NULL;
    FO(bool, item, FK_ITEM_EQUIPPED) = false;
    FO(int, item, FK_ITEM_SLOT) = 0;
    stack = FO(void *, item, FK_ITEM_STACK);
    if (FO(int, stack, FK_STACK_COUNT) > 0 && party_stack && FO(void *, item, FK_ITEM_TEMPLATE) == FO(void *, &w.party_item, FK_ITEM_TEMPLATE)) {
        FO(int, &w.party_stack, FK_STACK_COUNT) += FO(int, stack, FK_STACK_COUNT);
        FO(int, stack, FK_STACK_COUNT) = 0;
    } else if (FO(int, stack, FK_STACK_COUNT) > 0) {
        FO(void *, &w.entry3, FK_ENTRY_INSTANCE) = item;
        FO(void *, &w.values, FK_ARRAY_DATA + (party_stack ? 2 : 1) * sizeof(void *)) = &w.entry3;
    }
    if (alternate_source && FO(void *, &w.source, FK_SOURCE_ITEM) == item) FO(void *, &w.source, FK_SOURCE_ITEM) = alternate_source;
    return true;
}
static void *model_take(void *contents, void *item_template, int32_t count, const MethodInfo *m) {
    (void)m;
    if (contents == &w.contents && item_template == FO(void *, &w.party_item, FK_ITEM_TEMPLATE)) FO(int, &w.party_stack, FK_STACK_COUNT) -= count;
    return &w.values;
}

/* ---- the host's ability command, and this peer's own AIAction_Attack -------------------------------------------- */
static int actions_now(void) { return FO(int, &w.actions, FK_LIST_SIZE); }
static void *action_at(int i) { return FO(void *, &w.action_array, FK_ARRAY_DATA + (size_t)i * sizeof(void *)); }
static void add_action(void *action) {
    FO(void *, &w.action_array, FK_ARRAY_DATA + (size_t)actions_now() * sizeof(void *)) = action;
    ++FO(int, &w.actions, FK_LIST_SIZE);
}
static void model_command(void *network_ai, int32_t hash, bool may_drop) {
    void *mob = FO(void *, network_ai, FK_NETAI_MOB), *ability = mob ? ability_with_template(mob, hash_template(hash)) : NULL;
    fake_obj *attack = next_attack ? next_attack : &w.attack;
    if (!ability || (may_drop && still_attacking)) return;
    FO(int, &w.actions, FK_LIST_SIZE) = 0;
    if (add_turn) add_action(&w.turn);
    FO(void *, attack, FK_ATTACK_ABILITY) = ability;
    FO(void *, attack, FK_ATTACK_RESULTS) = NULL;
    add_action(attack);
}
static void model_attack_command(void *network_ai, int32_t hash, void *target, bool ambush, void *position, bool lucky, uint64_t on_complete,
                                 const MethodInfo *m) {
    (void)target, (void)ambush, (void)position, (void)lucky, (void)on_complete, (void)m;
    model_command(network_ai, hash, true);
}
static void model_area_command(void *network_ai, int32_t hash, void *targets, void *impact, void *aim, bool lucky, bool override_hit, bool hit,
                               bool override_kill, bool override_death, int32_t death_type, bool scripted, uint64_t on_complete,
                               const MethodInfo *m) {
    (void)targets, (void)impact, (void)aim, (void)lucky, (void)override_hit, (void)hit, (void)override_kill, (void)override_death;
    (void)death_type, (void)scripted, (void)on_complete, (void)m;
    model_command(network_ai, hash, false);
}
static void model_throw_command(void *network_ai, int32_t hash, void *targets, void *impact, void *aim, float angle, bool lucky,
                                const MethodInfo *m) {
    (void)targets, (void)impact, (void)aim, (void)angle, (void)lucky, (void)m;
    model_command(network_ai, hash, false);
}
static void model_spawn_command(void *network_ai, int32_t hash, void *points, bool lucky, const MethodInfo *m) {
    (void)points, (void)lucky, (void)m;
    model_command(network_ai, hash, false);
}
static void model_melee_command(void *network_ai, int32_t hash, void *target, bool lucky, const MethodInfo *m) {
    (void)target, (void)lucky, (void)m;
    model_command(network_ai, hash, true);
    add_action(&w.move);
}
static void fk_init(fake_obj *attack) { FO(void *, attack, FK_ATTACK_RESULTS) = attack == &w.attack2 ? &w.results2 : &w.results; }
static void fk_attack_at(fake_obj *attack, int current) {
    void *results = FO(void *, attack, FK_ATTACK_RESULTS), *ability;
    void *result = results ? FO(void *, results, FK_ARRAY_DATA + (size_t)current * sizeof(void *)) : NULL;
    if (result && FO(int, result, FK_RESULT_HASH) != -1 && (ability = ability_for(&w.mob, result)) != NULL) play_entry(ability, result, NULL);
}
static void fk_attack(fake_obj *attack) { fk_attack_at(attack, 0); }
