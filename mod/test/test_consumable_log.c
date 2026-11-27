/* consumable_log: the rules and the lines, then the seven detours on consumable_fakes.h's thrower (a guest's copy of one
 * throw of the slot's last grenade, or of one use of it without a bullet, in both orders of its use-complete and the
 * host's remove), an observer that holds and
 * releases the use as refill_race_trigger does, what is and isn't followed, the cost when a budget is spent, the records'
 * lifetime, post_init's refusals and the hook windows.
 * Usage: test_consumable_log [GameAssembly.dll]: with the DLL, every hook window must equal the image's bytes. */
#include "../src/features/consumable_log_logic.c"
#include "../src/features/consumable_log.c"
#include "consumable_fakes.h"

static const char *scenario;
static int checks, failures;
#define CHECK(x)                                                                                                          \
    do {                                                                                                                  \
        ++checks;                                                                                                         \
        if (!(x)) {                                                                                                       \
            printf("FAIL consumable_log %s: %s (line %d)\n", scenario, #x, __LINE__);                                     \
            ++failures;                                                                                                   \
        }                                                                                                                 \
    } while (0)
static bool same(const char *written_text, const char *expected) {
    if (!strcmp(written_text, expected)) return true;
    printf("  expected: %s\n  written:  %s\n", expected, written_text);
    return false;
}
static bool called(const char *caller, const char *expected) { return caller && !strcmp(caller, expected); }

_Static_assert(OBJECT_NATIVE == FK_NATIVE && MOB_EQUIPMENT == FK_MOB_EQUIPMENT && MOB_ABILITIES == FK_MOB_ABILITIES &&
                   ABILITIES_LIST == FK_ABILITIES_LIST && EQUIPMENT_MOB == FK_EQUIPMENT_MOB && EQUIPMENT_ITEMS == FK_EQUIPMENT_ITEMS &&
                   ITEM_TEMPLATE == FK_ITEM_TEMPLATE && ITEM_UID == FK_ITEM_UID && ITEM_STACK == FK_ITEM_STACK &&
                   ITEM_EQUIPPED == FK_ITEM_EQUIPPED && ITEM_EQUIPPED_SLOT == FK_ITEM_SLOT && STACK_COUNT == FK_STACK_COUNT &&
                   USABLE_CONSUMABLE == FK_CONSUMABLE && BULLET_RESULT == FK_BULLET_RESULT && BULLET_ATTACKER == FK_BULLET_ATTACKER &&
                   RESULT_TARGETS == FK_RESULT_TARGETS && RESULT_HASH == FK_RESULT_HASH && ABILITY_TEMPLATE == FK_ABILITY_TEMPLATE &&
                   ABILITY_SOURCE == FK_ABILITY_SOURCE && SOURCE_ITEM == FK_SOURCE_ITEM && INVENTORY_CONTENTS == FK_INVENTORY_CONTENTS &&
                   CONTENTS_ITEMS == FK_CONTENTS_ITEMS && INVENTORY_ITEM_INSTANCE == FK_ENTRY_INSTANCE && LIST_ITEMS == FK_LIST_ITEMS &&
                   LIST_SIZE == FK_LIST_SIZE && ARRAY_LENGTH == FK_ARRAY_LENGTH && ARRAY_DATA == FK_ARRAY_DATA,
               "the fakes' layout is consumable_log's");

/* ---- an observer that holds as refill_race_trigger does ------------------------------------------------------- */
static wl3_csl_verdict verdict;
static int fired_calls, used_calls, unequipped_calls;
static wl3_csl_fire seen_fire;
static void *seen_item, *seen_impact, *seen_mob;
static int seen_slot;
static bool seen_done;
static char seen_caller[32];
static void obs_fired(const wl3_csl_fire *f) {
    ++fired_calls;
    seen_fire = *f;
}
static wl3_csl_verdict obs_used(void *item, void *impact_result) {
    ++used_calls;
    seen_item = item;
    seen_impact = impact_result;
    return verdict;
}
static void obs_unequipped(void *mob, int slot, const char *caller, bool done) {
    ++unequipped_calls;
    seen_mob = mob;
    seen_slot = slot;
    seen_done = done;
    snprintf(seen_caller, sizeof(seen_caller), "%s", caller);
}
static void *seen_use_result;
static void capture_used(void *item, const MethodInfo *m) {
    seen_use_result = use_result;
    model_used(item, m);
}
static int commanded_calls;
static wl3_csl_command seen_command;
static char seen_command_uid[WL3_CSL_TEXT];
static void obs_commanded(const wl3_csl_command *c) {
    ++commanded_calls;
    seen_command = *c;
    snprintf(seen_command_uid, sizeof(seen_command_uid), "%s", c->uid);
}
static const wl3_csl_observer fake_observer = {obs_fired, obs_used, obs_unequipped, obs_commanded}, other_observer = {NULL, NULL, NULL, NULL};

/* ---- refill_return_fix's side of the layer: the sites call this layer, which calls the base game's models ------- */
static const wl3_rrf_layer model_layer = {model_fire, model_play, model_used, model_unequip};
static const wl3_rrf_layer *wrapped;
static wl3_rrf_ability_commanded_fn wrapped_commanded;
static bool wrap_refused;
const wl3_rrf_layer *wl3_rrf_wrap(const wl3_rrf_layer *o, wl3_rrf_ability_commanded_fn commanded) {
    wrapped = o;
    wrapped_commanded = commanded;
    return wrap_refused ? NULL : &model_layer;
}
uint32_t wl3_rrf_unequip_return_rva(void) { return return_rva; }
int wl3_rrf_run_use(void *item, void *result) {
    (void)result;
    if (used_invoke_fails) return 0;
    used_entry(item, (const MethodInfo *)&used_method);
    return 1;
}
bool wl3_rrf_result_of(const void *action, const void *result) {
    void *results = action && result ? FO(void *, action, FK_ATTACK_RESULTS) : NULL;
    return results && FO(void *, results, FK_ARRAY_DATA) == result;
}

static void install(void) {
    for (unsigned i = 0; i < WL3_CSL_RECORDS; ++i) forget(&records.slot[i]);
    world_reset();
    memset(&records, 0, sizeof(records));
    memset(written, 0, sizeof(written));
    memset(&watch, 0, sizeof(watch));
    use_result = releasing = NULL;
    observer = NULL;
    inactive_feature = unresolved = NULL;
    server_on = false;
    local_faction = 232;
    raise_in_impact = 0;
    assignable_export = list_layout_ok = true;
    alternate_source = NULL;
    refuse_unequip = used_invoke_fails = false;
    fire_original = model_fire;
    impact_original = model_impact;
    play_original = model_play;
    used_original = model_used;
    unequip_original = model_unequip;
    take_original = model_take;
    play_entry = play_detour;
    used_entry = used_detour;
    verdict = WL3_CSL_RUN_IT;
    fired_calls = used_calls = unequipped_calls = used_runs = plays = commanded_calls = 0;
    seen_item = seen_impact = seen_mob = NULL;
    seen_done = false;
    memset(&seen_command, 0, sizeof(seen_command));
    (void)post();
}
static void fire(void *result) { fire_detour(&w.mob, result, false, -1, NULL, NULL, true, true, NULL); }
static void land(void) { impact_detour(&w.bullet, NULL); }
static bool unequip_by(uint32_t caller_rva, int slot) {
    return_rva = caller_rva;
    return unequip_detour(&w.equipment, slot, false, NULL, NULL);
}
static void remove_slot(void) { (void)unequip_by(0xCC9F74u, FK_SLOT); }
static void take(int count) {
    return_rva = 0xD7BBE3u;
    (void)take_detour(&w.contents, &w.item_template, count, NULL);
}
static void take_one(void) { take(1); }

/* ---- the rules ------------------------------------------------------------------------------------------------ */
static void test_rules(void) {
    static const struct {
        uint32_t rva;
        const char *name;
    } unequips[] = {{0xCC9F74u, "RpcRemoveItem"},        {0xCD1E64u, "RpcRemoveItem"},        {0xCCA214u, "RpcRemoveItems"},
                    {0xCD1F8Bu, "RpcRemoveItems"},       {0xCCC820u, "OnClientEquip"},        {0xCCC8A4u, "OnClientEquip"},
                    {0xCC9472u, "RpcAddItemsExclusive"}, {0xCD1B1Au, "RpcAddItemsExclusive"}, {0xCCF0BBu, "OnClientUnequip"}},
      takes[] = {{0xD7BBE3u, "RpcTakeTemplateItems"}, {0xD7E56Cu, "RpcTakeTemplateItems"}, {0xD7CAD2u, "OnClientTakeAmmo"}};
    unsigned n[WL3_CSL_KINDS] = {0};
    scenario = "rules";
    for (int slot = -1; slot <= 40; ++slot) {
        bool usable_slot = slot == 23 || slot == 24 || slot == 25 || slot == 29 || slot == 30;
        CHECK(wl3_csl_usable_slot(slot) == usable_slot);
        for (int count = -1; count <= 3; ++count) CHECK(wl3_csl_last_of_slot(slot, count) == (usable_slot && (count == 0 || count == 1)));
    }
    for (size_t i = 0; i < sizeof(unequips) / sizeof(unequips[0]); ++i) CHECK(called(wl3_csl_unequip_caller(unequips[i].rva), unequips[i].name));
    for (size_t i = 0; i < sizeof(takes) / sizeof(takes[0]); ++i) CHECK(called(wl3_csl_take_caller(takes[i].rva), takes[i].name));
    CHECK(!wl3_csl_unequip_caller(0xCC9F73u) && !wl3_csl_unequip_caller(0) && !wl3_csl_take_caller(0xD7BBE2u));
    CHECK(!strcmp(wl3_csl_peer(true, 232), "host") && !strcmp(wl3_csl_peer(false, 1), "guestA") && !strcmp(wl3_csl_peer(false, 232), "guestB"));
    CHECK(!strcmp(wl3_csl_peer(false, -1), "guest") && !strcmp(wl3_csl_peer(false, 0), "guest"));
    CHECK(wl3_csl_where_of(true, false, false) == WL3_CSL_IN_SLOT && wl3_csl_where_of(true, true, true) == WL3_CSL_IN_SLOT);
    CHECK(wl3_csl_where_of(false, false, true) == WL3_CSL_UNEQUIPPED && wl3_csl_where_of(false, true, true) == WL3_CSL_IN_INVENTORY);
    CHECK(wl3_csl_where_of(false, true, false) == WL3_CSL_ORPHAN);
    CHECK(wl3_csl_ability_of(false, true) == WL3_CSL_ABILITY_FOUND && wl3_csl_ability_of(true, true) == WL3_CSL_ABILITY_FOUND);
    CHECK(wl3_csl_ability_of(true, false) == WL3_CSL_ABILITY_SKIPPED && wl3_csl_ability_of(false, false) == WL3_CSL_ABILITY_NULL);
    CHECK(wl3_csl_room(n, WL3_CSL_USE) && !wl3_csl_room(n, WL3_CSL_KINDS) && !wl3_csl_room(NULL, WL3_CSL_USE));
    n[WL3_CSL_USE] = WL3_CSL_LINE_LIMIT - 1;
    CHECK(wl3_csl_room(n, WL3_CSL_USE));
    n[WL3_CSL_USE] = WL3_CSL_LINE_LIMIT;
    CHECK(!wl3_csl_room(n, WL3_CSL_USE) && wl3_csl_room(n, WL3_CSL_TAKE));
}

static void test_budget(void) {
    unsigned n[WL3_CSL_KINDS] = {0};
    int writes = 0, lasts = 0, drops = 0;
    scenario = "budget";
    for (unsigned i = 0; i < WL3_CSL_LINE_LIMIT + 5; ++i) {
        wl3_log_cap_verdict v = wl3_csl_admit(n, WL3_CSL_USE);
        writes += v == WL3_LOG_CAP_WRITE;
        lasts += v == WL3_LOG_CAP_WRITE_LAST;
        drops += v == WL3_LOG_CAP_DROP;
        if (i == WL3_CSL_LINE_LIMIT - 1) CHECK(v == WL3_LOG_CAP_WRITE_LAST);
    }
    CHECK(writes == (int)WL3_CSL_LINE_LIMIT - 1 && lasts == 1 && drops == 5 && n[WL3_CSL_USE] == WL3_CSL_LINE_LIMIT);
    CHECK(n[WL3_CSL_FIRE] == 0 && n[WL3_CSL_IMPACT] == 0 && n[WL3_CSL_UNEQUIP] == 0 && n[WL3_CSL_TAKE] == 0);
    CHECK(wl3_csl_admit(n, WL3_CSL_TAKE) == WL3_LOG_CAP_WRITE && n[WL3_CSL_TAKE] == 1);
    CHECK(wl3_csl_admit(n, WL3_CSL_KINDS) == WL3_LOG_CAP_DROP && wl3_csl_admit(NULL, WL3_CSL_FIRE) == WL3_LOG_CAP_DROP);

    install();
    {
        int before = logs;
        char last_tail[64], before_last[16];
        for (unsigned i = 0; i < 3; ++i) take_one();
        CHECK(logs == before && written[WL3_CSL_TAKE] == 0);
        fire(&w.result);
        before = logs;
        for (unsigned i = 0; i < WL3_CSL_LINE_LIMIT + 3; ++i) take_one();
        CHECK(count_logs_since(before, "consumable_log: peer=guestB take ") == (int)WL3_CSL_LINE_LIMIT && logs == before + (int)WL3_CSL_LINE_LIMIT);
        snprintf(last_tail, sizeof(last_tail), "n=%u; later take lines aren't logged", WL3_CSL_LINE_LIMIT);
        snprintf(before_last, sizeof(before_last), "n=%u", WL3_CSL_LINE_LIMIT - 1);
        CHECK(strstr(log_lines[(before + WL3_CSL_LINE_LIMIT - 1) % FK_MAX_LOG], last_tail) != NULL);
        CHECK(strstr(log_lines[(before + WL3_CSL_LINE_LIMIT - 2) % FK_MAX_LOG], before_last) &&
              !strstr(log_lines[(before + WL3_CSL_LINE_LIMIT - 2) % FK_MAX_LOG], "later"));
        CHECK(written[WL3_CSL_TAKE] == WL3_CSL_LINE_LIMIT && written[WL3_CSL_FIRE] == 1);
        fire(&w.result);
        CHECK(count_logs_since(before, "consumable_log: peer=guestB fire ") == 1 && written[WL3_CSL_FIRE] == 2);
    }
}

static void test_records(void) {
    wl3_csl_records r;
    wl3_csl_record *first, *again;
    char keys[WL3_CSL_RECORDS + 1];
    scenario = "records";
    memset(&r, 0, sizeof(r));
    CHECK(!wl3_csl_by_result(&r, &keys[0]) && !wl3_csl_by_item(&r, NULL) && !wl3_csl_by_template(NULL, &keys[0]) && !wl3_csl_claim(NULL));
    CHECK(!wl3_csl_by_slot(&r, &keys[0], 24) && !wl3_csl_by_slot(NULL, &keys[0], 24));
    first = wl3_csl_claim(&r);
    first->result = &keys[0];
    first->mob = &keys[0];
    first->slot = 24;
    for (unsigned i = 1; i < WL3_CSL_RECORDS; ++i) {
        wl3_csl_record *c = wl3_csl_claim(&r);
        CHECK(c != first && !c->result);
        c->result = &keys[i];
        c->item_template = &keys[0];
        c->mob = &keys[1];
        c->slot = (int)i;
    }
    CHECK(wl3_csl_by_result(&r, &keys[0]) == first && wl3_csl_by_result(&r, &keys[3])->result == &keys[3]);
    CHECK(wl3_csl_by_template(&r, &keys[0]) == wl3_csl_by_result(&r, &keys[WL3_CSL_RECORDS - 1]));
    CHECK(wl3_csl_by_slot(&r, &keys[0], 24) == first && !wl3_csl_by_slot(&r, &keys[0], 23) && !wl3_csl_by_slot(&r, &keys[1], 24));
    CHECK(wl3_csl_by_slot(&r, &keys[1], 2) == wl3_csl_by_result(&r, &keys[2]));
    again = wl3_csl_claim(&r);
    CHECK(again == first && again->result == &keys[0] && again->stamp == WL3_CSL_RECORDS + 1);
    again->result = &keys[WL3_CSL_RECORDS];
    CHECK(!wl3_csl_by_result(&r, &keys[0]) && wl3_csl_by_result(&r, &keys[WL3_CSL_RECORDS]) == first);
    CHECK(wl3_csl_claim(&r)->result == &keys[1]);

    install();
    for (int i = 0; i < (int)WL3_CSL_RECORDS + 3; ++i) fire(&w.result);
    CHECK(handles_live == (int)(WL3_CSL_RECORDS * WL3_CSL_HANDLES) && !handle_errors);
}

/* ---- the lines ------------------------------------------------------------------------------------------------ */
static void test_formats(void) {
    char out[720], tiny[24];
    wl3_csl_fire_line f = {"guestB", "uid-1", "Grenade_Shrink", 412, true, 24, 1};
    wl3_csl_impact_line i = {"guestA", "uid-1", "uid-1", 412, 24, true, true, true, true, true, false};
    wl3_csl_use_line u = {"host", "uid-1", NULL, WL3_CSL_USE_RAN, 1, 0, WL3_CSL_IN_SLOT, true, 412, 24, {17, 1}, {17, 1}};
    wl3_csl_unequip_line q = {"guestB", "RpcRemoveItem", "uid-1", "Grenade_Shrink", 0xCC9F74u, 412, 24, 1, 0, {17, 1}, {18, 1}};
    wl3_csl_take_line t = {"guest", NULL, "Grenade_Shrink", 0xD7AAAAu, 1, {18, 1}, {17, 1}};
    scenario = "formats";
    wl3_csl_format_fire(out, sizeof(out), &f, 3, false);
    CHECK(same(out, "consumable_log: peer=guestB fire net=412 pc=1 slot=24 uid=uid-1 count=1 item=Grenade_Shrink n=3"));
    f.count = WL3_CSL_UNREAD;
    f.slot = -1;
    f.pc = false;
    wl3_csl_format_fire(out, sizeof(out), &f, 200, true);
    CHECK(same(out, "consumable_log: peer=guestB fire net=412 pc=0 slot=-1 uid=uid-1 count=- item=Grenade_Shrink n=200; later fire lines "
                    "aren't logged"));
    wl3_csl_format_impact(out, sizeof(out), &i, 1, false);
    CHECK(same(out, "consumable_log: peer=guestA impact net=412 slot=24 uid=uid-1 getAbility=instance source=uid-1 sameItem=1 attacker=1 "
                    "targets=1 hash=1 threw=0 n=1"));
    i.reached = false;
    wl3_csl_format_impact(out, sizeof(out), &i, 2, false);
    CHECK(same(out, "consumable_log: peer=guestA impact net=412 slot=24 uid=uid-1 getAbility=null source=- sameItem=0 attacker=1 "
                    "targets=1 hash=1 threw=0 n=2"));
    i.attacker = false;
    i.threw = true;
    wl3_csl_format_impact(out, sizeof(out), &i, 3, true);
    CHECK(same(out, "consumable_log: peer=guestA impact net=412 slot=24 uid=uid-1 getAbility=skipped source=- sameItem=0 attacker=0 "
                    "targets=1 hash=1 threw=1 n=3; later impact lines aren't logged"));
    i.attacker = true;
    i.hash = false;
    wl3_csl_format_impact(out, sizeof(out), &i, 4, false);
    CHECK(strstr(out, "getAbility=skipped") && strstr(out, "hash=0"));
    i.hash = true;
    i.targets = false;
    wl3_csl_format_impact(out, sizeof(out), &i, 4, false);
    CHECK(strstr(out, "getAbility=skipped") && strstr(out, "targets=0"));
    i.targets = i.reached = true;
    i.source_uid = "";
    i.source_is_fired = false;
    wl3_csl_format_impact(out, sizeof(out), &i, 5, false);
    CHECK(strstr(out, "getAbility=instance source=none sameItem=0") != NULL);
    wl3_csl_format_use(out, sizeof(out), &u, 7, false);
    CHECK(same(out, "consumable_log: peer=host use uid=uid-1 run=ran count=1->0 where=slot fire=412/24 party=17->17 stacks=1->1 n=7"));
    u.run = WL3_CSL_USE_HELD;
    u.count_after = 1;
    wl3_csl_format_use(out, sizeof(out), &u, 8, false);
    CHECK(same(out, "consumable_log: peer=host use uid=uid-1 run=held count=1->1 where=slot fire=412/24 party=17->17 stacks=1->1 n=8"));
    u.run = WL3_CSL_USE_RELEASED;
    u.release_why = "unequip";
    u.count_before = u.count_after = 0;
    u.where = WL3_CSL_ORPHAN;
    u.party_before.count = u.party_after.count = 18;
    wl3_csl_format_use(out, sizeof(out), &u, 9, false);
    CHECK(same(out, "consumable_log: peer=host use uid=uid-1 run=released:unequip count=0->0 where=orphan fire=412/24 party=18->18 "
                    "stacks=1->1 n=9"));
    u.run = WL3_CSL_USE_RAN;
    u.attributed = false;
    u.where = WL3_CSL_UNEQUIPPED;
    u.party_before.count = u.party_after.count = u.party_before.stacks = u.party_after.stacks = WL3_CSL_UNREAD;
    wl3_csl_format_use(out, sizeof(out), &u, 10, true);
    CHECK(same(out, "consumable_log: peer=host use uid=uid-1 run=ran count=0->0 where=unequipped fire=none party=-->- stacks=-->- n=10; "
                    "later use lines aren't logged"));
    wl3_csl_format_unequip(out, sizeof(out), &q, 1, false);
    CHECK(same(out, "consumable_log: peer=guestB unequip net=412 slot=24 caller=RpcRemoveItem uid=uid-1 count=1->0 item=Grenade_Shrink "
                    "party=17->18 stacks=1->1 n=1"));
    q.caller = NULL;
    q.uid = NULL;
    q.count_before = q.count_after = WL3_CSL_UNREAD;
    q.party_before.count = q.party_after.count = q.party_before.stacks = q.party_after.stacks = WL3_CSL_UNREAD;
    wl3_csl_format_unequip(out, sizeof(out), &q, 2, true);
    CHECK(same(out, "consumable_log: peer=guestB unequip net=412 slot=24 caller=0xCC9F74 uid=none count=-->- item=- party=-->- stacks=-->- "
                    "n=2; later unequip lines aren't logged"));
    wl3_csl_format_take(out, sizeof(out), &t, 4, false);
    CHECK(same(out, "consumable_log: peer=guest take item=Grenade_Shrink taken=1 caller=0xD7AAAA party=18->17 stacks=1->1 n=4"));
    t.caller = "RpcTakeTemplateItems";
    wl3_csl_format_take(out, sizeof(out), &t, 5, true);
    CHECK(same(out, "consumable_log: peer=guest take item=Grenade_Shrink taken=1 caller=RpcTakeTemplateItems party=18->17 stacks=1->1 n=5; "
                    "later take lines aren't logged"));
    CHECK(wl3_csl_format_take(tiny, sizeof(tiny), &t, 5, false) == sizeof(tiny) - 1 && strlen(tiny) == sizeof(tiny) - 1);
    CHECK(!wl3_csl_format_fire(NULL, 8, &f, 1, false) && !wl3_csl_format_use(out, 0, &u, 1, false) && !wl3_csl_format_take(out, 8, NULL, 1, false));
}

/* ---- the detours ---------------------------------------------------------------------------------------------- */
static void test_normal_order(void) {
    int before;
    install();
    scenario = "landing before the remove";
    before = logs;
    fire(&w.result);
    CHECK(same(last_log(), "consumable_log: peer=guestB fire net=412 pc=1 slot=24 uid=slot-item-41 count=1 item=Grenade_Shrink n=1"));
    CHECK(fired_calls == 0 && wl3_csl_by_result(&records, &w.result) && wl3_csl_by_item(&records, &w.item));
    land();
    CHECK(same(log_since(before, "consumable_log: peer=guestB use "),
               "consumable_log: peer=guestB use uid=slot-item-41 run=ran count=1->0 where=slot fire=412/24 party=17->17 stacks=1->1 n=1"));
    CHECK(same(last_log(), "consumable_log: peer=guestB impact net=412 slot=24 uid=slot-item-41 getAbility=instance source=slot-item-41 "
                           "sameItem=1 attacker=1 targets=1 hash=1 threw=0 n=1"));
    CHECK(item_count() == 0 && used_runs == 1 && !use_result && !watch.rec);
    remove_slot();
    CHECK(same(last_log(), "consumable_log: peer=guestB unequip net=412 slot=24 caller=RpcRemoveItem uid=slot-item-41 count=0->0 "
                           "item=Grenade_Shrink party=17->17 stacks=1->1 n=1"));
    take_one();
    CHECK(same(last_log(), "consumable_log: peer=guestB take item=Grenade_Shrink taken=1 caller=RpcTakeTemplateItems party=17->16 "
                           "stacks=1->1 n=1"));
    CHECK(party_count() == FK_PARTY - 1 && !slot_held());
}
static void test_host(void) {
    int before;
    install();
    scenario = "the host's lines";
    server_on = true;
    before = logs;
    fire(&w.result);
    land();
    remove_slot();
    take(2);
    CHECK(count_logs_since(before, "consumable_log: peer=host ") == 5 && count_logs_since(before, "consumable_log: peer=guest") == 0);
    CHECK(strstr(log_since(before, "consumable_log: peer=host fire "), "slot=24 uid=slot-item-41 count=1") != NULL);
    CHECK(strstr(log_since(before, "consumable_log: peer=host use "), "run=ran count=1->0 where=slot") != NULL);
    CHECK(strstr(log_since(before, "consumable_log: peer=host impact "), "getAbility=instance") != NULL);
    CHECK(strstr(log_since(before, "consumable_log: peer=host unequip "), "caller=RpcRemoveItem uid=slot-item-41 count=0->0") != NULL);
    CHECK(same(last_log(), "consumable_log: peer=host take item=Grenade_Shrink taken=2 caller=RpcTakeTemplateItems party=17->15 stacks=1->1 n=1"));
}
static void test_held_order(void) {
    int before;
    install();
    scenario = "a held landing";
    CHECK(wl3_csl_set_observer(&fake_observer) && wl3_csl_set_observer(&fake_observer) && !wl3_csl_set_observer(&other_observer));
    fire(&w.result);
    CHECK(fired_calls == 1 && seen_fire.mob == &w.mob && seen_fire.item == &w.item && seen_fire.result == &w.result && seen_fire.net == 412 &&
          seen_fire.pc && seen_fire.slot == FK_SLOT && seen_fire.count == 1 && !strcmp(seen_fire.uid, "slot-item-41") &&
          !strcmp(seen_fire.name, "Grenade_Shrink"));
    verdict = WL3_CSL_HOLD_IT;
    before = logs;
    land();
    CHECK(used_calls == 1 && seen_item == &w.item && seen_impact == &w.result && used_runs == 0 && item_count() == 1);
    CHECK(same(log_since(before, "consumable_log: peer=guestB use "),
               "consumable_log: peer=guestB use uid=slot-item-41 run=held count=1->1 where=slot fire=412/24 party=17->17 stacks=1->1 n=1"));
    remove_slot();
    CHECK(same(last_log(), "consumable_log: peer=guestB unequip net=412 slot=24 caller=RpcRemoveItem uid=slot-item-41 count=1->0 "
                           "item=Grenade_Shrink party=17->18 stacks=1->1 n=1"));
    CHECK(unequipped_calls == 1 && seen_mob == &w.mob && seen_slot == FK_SLOT && seen_done && !strcmp(seen_caller, "RpcRemoveItem"));
    used_original = capture_used;
    CHECK(wl3_csl_run_use(&w.item, &w.result, "unequip") && used_calls == 1 && used_runs == 1 && !releasing && !release_why);
    CHECK(seen_use_result == &w.result && !use_result);
    used_original = model_used;
    CHECK(same(last_log(), "consumable_log: peer=guestB use uid=slot-item-41 run=released:unequip count=0->0 where=orphan fire=412/24 "
                           "party=18->18 stacks=1->1 n=2"));
    take_one();
    CHECK(party_count() == FK_PARTY && strstr(last_log(), "party=18->17") != NULL);
    verdict = WL3_CSL_RUN_IT;
    before = logs;
    used_detour(&w.party_item, NULL);
    CHECK(used_calls == 2 && seen_item == &w.party_item && !seen_impact && party_count() == FK_PARTY - 1 && logs == before);
    equip_in(FK_SLOT, &w.other_item);
    CHECK(unequip_by(0x123456u, FK_SLOT) && unequipped_calls == 2 && !strcmp(seen_caller, "0x123456") &&
          strstr(last_log(), "caller=0x123456 uid=other-item-7 count=2->0") != NULL);
    equip_in(FK_SLOT, &w.refill_item);
    refuse_unequip = true;
    CHECK(!unequip_by(0xCCC8A4u, FK_SLOT) && unequipped_calls == 3 && !seen_done && !strcmp(seen_caller, "OnClientEquip") &&
          slot_held() == &w.refill_item && strstr(last_log(), "caller=OnClientEquip uid=refill-item-9 count=1->1"));
    refuse_unequip = false;
    CHECK(!wl3_csl_run_use(&w.mob, &w.result, "unequip") && !wl3_csl_run_use(NULL, &w.result, "unequip"));
    inactive_feature = "consumable_log";
    CHECK(!wl3_csl_run_use(&w.item, &w.result, "off"));
    CHECK(wl3_csl_set_observer(NULL) && wl3_csl_set_observer(&other_observer) && observer == &other_observer);
}
static void test_followed(void) {
    int before;
    install();
    scenario = "what is followed";
    CHECK(wl3_csl_set_observer(&fake_observer));
    before = logs;
    FO(bool, &w.item_template, FK_CONSUMABLE) = false;
    fire(&w.result);
    used_detour(&w.item, NULL);
    CHECK(logs == before && !fired_calls && !used_calls && used_runs == 1 && !wl3_csl_by_result(&records, &w.result));
    FO(bool, &w.item_template, FK_CONSUMABLE) = true;
    set_class(&w.item_template, &other_cls);
    fire(&w.result);
    CHECK(logs == before && !fired_calls);
    set_class(&w.item_template, &usable_template_cls);
    set_class(&w.item, &other_cls);
    fire(&w.result);
    CHECK(logs == before && !fired_calls);
    set_class(&w.item, &usable_cls);
    set_class(&w.source, &other_cls);
    fire(&w.result);
    CHECK(logs == before && !fired_calls);
    set_class(&w.source, &item_source_cls);
    FO(int, &w.ability_list, FK_LIST_SIZE) = 0;
    fire(&w.result);
    CHECK(logs == before && !fired_calls);
    FO(int, &w.ability_list, FK_LIST_SIZE) = 1;

    FO(int, &w.stack, FK_STACK_COUNT) = 2;
    fire(&w.result);
    CHECK(logs == before && fired_calls == 1 && seen_fire.count == 2 && !wl3_csl_by_result(&records, &w.result));
    land();
    remove_slot();
    take_one();
    CHECK(logs == before && used_calls == 1 && unequipped_calls == 1 && seen_done);
    install();
    CHECK(wl3_csl_set_observer(&fake_observer));
    FO(bool, &w.item, FK_ITEM_EQUIPPED) = false;
    before = logs;
    fire(&w.result);
    CHECK(logs == before && fired_calls == 1 && seen_fire.slot == -1 && !wl3_csl_by_item(&records, &w.item));
    FO(bool, &w.item, FK_ITEM_EQUIPPED) = true;
    FO(void *, &w.source, FK_SOURCE_ITEM) = &w.party_item;
    set_class(&w.mob, &npc_cls);
    fire(&w.result);
    CHECK(logs == before && fired_calls == 2 && !seen_fire.pc && seen_fire.count == FK_PARTY && seen_fire.slot == -1);
    FO(void *, &w.source, FK_SOURCE_ITEM) = &w.item;
    set_class(&w.mob, &pc_cls);

    fire(&w.other_result);
    CHECK(logs == before + 1 && fired_calls == 3 && wl3_csl_by_result(&records, &w.other_result));
    land();
    CHECK(logs == before + 2 && used_runs == 1 && strstr(last_log(), " use ") && !strstr(last_log(), " impact "));
    take_one();
    CHECK(strstr(last_log(), " take ") != NULL);
    before = logs;
    return_rva = 0xCCC820u;
    FO(void *, &w.slots, FK_ARRAY_DATA + 23 * sizeof(void *)) = NULL;
    (void)unequip_detour(&w.equipment, 23, false, NULL, NULL);
    CHECK(logs == before && unequipped_calls == 1 && seen_slot == 23 && seen_done);
    FO(void *, &w.slots, FK_ARRAY_DATA + 3 * sizeof(void *)) = &w.other_item;
    (void)unequip_detour(&w.equipment, 3, false, NULL, NULL);
    CHECK(logs == before && unequipped_calls == 1 && !FO(void *, &w.slots, FK_ARRAY_DATA + 3 * sizeof(void *)));
    remove_slot();
    remove_slot();
    CHECK(logs == before + 2 && unequipped_calls == 3 && strstr(last_log(), "slot=24 caller=RpcRemoveItem uid=none count=-->- item=- party=-->-"));
    before = logs;
    (void)take_detour(&w.contents, &w.ability_template, 1, NULL);
    used_detour(&w.party_item, NULL);
    CHECK(logs == before && used_calls == 2);
    inactive_feature = "consumable_log";
    fire(&w.result);
    land();
    remove_slot();
    take_one();
    CHECK(logs == before && fired_calls == 3 && used_calls == 2 && unequipped_calls == 3);
}
static void test_other_item(void) {
    int before;
    install();
    scenario = "a use-complete on another item";
    fire(&w.result);
    equip_in(23, &w.other_item);
    alternate_source = &w.other_item;
    remove_slot();
    before = logs;
    land();
    CHECK(same(log_since(before, "consumable_log: peer=guestB use "),
               "consumable_log: peer=guestB use uid=other-item-7 run=ran count=2->1 where=slot fire=412/24 party=18->18 stacks=1->1 n=1"));
    install();
    CHECK(wl3_csl_set_observer(&fake_observer));
    fire(&w.result);
    verdict = WL3_CSL_HOLD_IT;
    land();
    equip_in(23, &w.other_item);
    alternate_source = &w.other_item;
    remove_slot();
    before = logs;
    CHECK(wl3_csl_run_use(&w.other_item, &w.result, "unequip") && FO(int, &w.other_stack, FK_STACK_COUNT) == 1);
    CHECK(same(log_since(before, "consumable_log: peer=guestB use "), "consumable_log: peer=guestB use uid=other-item-7 run=released:unequip "
                                                                      "count=2->1 where=slot fire=412/24 party=18->18 stacks=1->1 n=2"));
    before = logs;
    CHECK(wl3_csl_run_use(&w.other_item, NULL, "off"));
    CHECK(strstr(log_since(before, "consumable_log: peer=guestB use "), "uid=other-item-7 run=released:off count=1->0 where=slot fire=none party=-->-"));

    install();
    fire(&w.result);
    before = logs;
    used_detour(&w.item, NULL);
    CHECK(strstr(log_since(before, "consumable_log: peer=guestB use "), "uid=slot-item-41 run=ran count=1->0 where=slot fire=412/24") != NULL);

    install();
    fire(&w.result);
    equip_in(23, &w.other_item);
    FO(int, &w.other_stack, FK_STACK_COUNT) = 1;
    alternate_source = &w.other_item;
    remove_slot();
    fire(&w.other_result);
    CHECK(wl3_csl_by_result(&records, &w.result)->slot == FK_SLOT && wl3_csl_by_result(&records, &w.other_result)->slot == 23);
    before = logs;
    land();
    CHECK(same(log_since(before, "consumable_log: peer=guestB use "),
               "consumable_log: peer=guestB use uid=other-item-7 run=ran count=1->0 where=slot fire=412/24 party=18->18 stacks=1->1 n=1"));
    FO(void *, &w.bullet, FK_BULLET_RESULT) = &w.other_result;
    before = logs;
    land();
    CHECK(strstr(log_since(before, "consumable_log: peer=guestB use "), "uid=other-item-7 run=ran count=0->0 where=slot fire=412/23") != NULL);
}
static void test_fire_cases(void) {
    int before;
    install();
    scenario = "fires";
    decoy_first();
    fire(&w.result);
    CHECK(strstr(last_log(), "fire net=412 pc=1 slot=24 uid=slot-item-41 count=1") && wl3_csl_by_item(&records, &w.item));
    land();
    CHECK(item_count() == 0 && FO(int, &w.other_stack, FK_STACK_COUNT) == 2 && strstr(last_log(), "source=slot-item-41 sameItem=1"));
    install();
    set_class(&w.mob, &npc_cls);
    fire(&w.result);
    CHECK(strstr(last_log(), "fire net=412 pc=0 slot=24 uid=slot-item-41 count=1") != NULL);
    install();
    no_party_stack();
    fire(&w.result);
    remove_slot();
    CHECK(strstr(last_log(), "unequip net=412 slot=24 caller=RpcRemoveItem uid=slot-item-41 count=1->1 item=Grenade_Shrink party=0->1 stacks=0->1"));
    before = logs;
    land();
    CHECK(same(log_since(before, "consumable_log: peer=guestB use "),
               "consumable_log: peer=guestB use uid=slot-item-41 run=ran count=1->0 where=inventory fire=412/24 party=1->0 stacks=1->1 n=1"));
    install();
    FO(int, &w.result, FK_RESULT_HASH) = -1;
    before = get_ability_calls;
    fire(&w.result);
    CHECK(get_ability_calls == before && !wl3_csl_by_result(&records, &w.result));
}
static void test_impact_cases(void) {
    int runs;
    install();
    scenario = "impacts";
    fire(&w.result);
    FO(void *, &w.mob, FK_NATIVE) = NULL;
    land();
    CHECK(strstr(last_log(), "getAbility=skipped source=- sameItem=0 attacker=0 targets=1 hash=1 threw=0 n=1") && used_runs == 0);
    FO(void *, &w.mob, FK_NATIVE) = &w.mob;
    install();
    fire(&w.result);
    FO(void *, &w.result, FK_RESULT_TARGETS) = NULL;
    land();
    CHECK(strstr(last_log(), "getAbility=skipped source=- sameItem=0 attacker=1 targets=0 hash=1 threw=0 n=1") && used_runs == 0);
    FO(void *, &w.result, FK_RESULT_TARGETS) = &w.values;
    FO(int, &w.result, FK_RESULT_HASH) = -1;
    land();
    CHECK(strstr(last_log(), "getAbility=skipped source=- sameItem=0 attacker=1 targets=1 hash=0 threw=0 n=2") && used_runs == 0);
    FO(int, &w.result, FK_RESULT_HASH) = 77;
    FO(int, &w.ability_list, FK_LIST_SIZE) = 0;
    land();
    CHECK(strstr(last_log(), "getAbility=null source=- sameItem=0 attacker=1 targets=1 hash=1 threw=0 n=3") && used_runs == 0);
    FO(int, &w.ability_list, FK_LIST_SIZE) = 1;
    FO(void *, &w.source, FK_SOURCE_ITEM) = &w.other_item;
    land();
    CHECK(strstr(last_log(), "getAbility=instance source=other-item-7 sameItem=0") && used_runs == 1);
    FO(void *, &w.source, FK_SOURCE_ITEM) = &w.item;
    raise_in_impact = 1;
    runs = used_runs;
    {
        bool threw = false;
        __try {
            land();
        } __except (GetExceptionCode() == MANAGED_THROW ? EXCEPTION_EXECUTE_HANDLER : EXCEPTION_CONTINUE_SEARCH) {
            threw = true;
        }
        CHECK(threw && used_runs == runs + 1 && strstr(last_log(), "getAbility=instance source=slot-item-41 sameItem=1") &&
              strstr(last_log(), "threw=1 n=5"));
        CHECK(!watch.rec && !use_result);
    }
}
static void test_spent_budgets(void) {
    int before, linked, invokes, reads, texts;
    install();
    scenario = "spent budgets";
    CHECK(wl3_csl_set_observer(&fake_observer));
    for (int k = 0; k < WL3_CSL_KINDS; ++k) written[k] = WL3_CSL_LINE_LIMIT;
    before = logs;
    linked = linked_calls;
    fire(&w.result);
    CHECK(fired_calls == 1 && wl3_csl_by_result(&records, &w.result) && logs == before);
    verdict = WL3_CSL_HOLD_IT;
    reads = ui_reads;
    texts = ui_utf8s;
    land();
    CHECK(used_calls == 1 && used_runs == 0 && seen_impact == &w.result && logs == before && linked_calls == linked);
    CHECK(ui_reads == reads && ui_utf8s == texts);
    invokes = linked_calls;
    remove_slot();
    CHECK(unequipped_calls == 1 && seen_done && logs == before && linked_calls == invokes && party_count() == FK_PARTY + 1);
    CHECK(wl3_csl_run_use(&w.item, &w.result, "unequip") && used_runs == 1 && logs == before && linked_calls == invokes);
    reads = ui_reads;
    take_one();
    CHECK(logs == before && party_count() == FK_PARTY && ui_reads == reads);
}
static void test_lifetime(void) {
    int before, linked;
    install();
    scenario = "the records' lifetime";
    fire(&w.result);
    CHECK(handles_live == (int)WL3_CSL_HANDLES && wl3_csl_by_item(&records, &w.item));
    FO(void *, &w.mob, FK_NATIVE) = NULL;
    before = logs;
    linked = linked_calls;
    used_detour(&w.item, NULL);
    CHECK(used_runs == 1 && logs == before && linked_calls == linked);
    land();
    CHECK(strstr(last_log(), "impact net=412 slot=24 uid=slot-item-41 getAbility=skipped source=- sameItem=0 attacker=0") &&
          handles_live == (int)WL3_CSL_HANDLES);
    take_one();
    CHECK(handles_live == 0 && !handle_errors && !wl3_csl_by_item(&records, &w.item) && logs == before + 1);
    FO(void *, &w.mob, FK_NATIVE) = &w.mob;
    fire(&w.result);
    FO(void *, &w.mob, FK_NATIVE) = NULL;
    remove_slot();
    CHECK(handles_live == 0 && logs == before + 2);
    FO(void *, &w.mob, FK_NATIVE) = &w.mob;
    equip_in(FK_SLOT, &w.item);
    fire(&w.result);
    CHECK(handles_live == (int)WL3_CSL_HANDLES);
    FO(void *, &w.mob, FK_NATIVE) = NULL;
    fire_detour(&w.zone, &w.result, false, -1, NULL, NULL, true, true, NULL);
    CHECK(handles_live == 0 && !handle_errors && !wl3_csl_by_result(&records, &w.result));
    install();
    fire(&w.result);
    FO(void *, &w.mob, FK_NATIVE) = NULL;
    take_one();
    FO(void *, &w.mob, FK_NATIVE) = &w.mob;
    fire(&w.other_result);
    CHECK(wl3_csl_by_result(&records, &w.other_result) == &records.slot[0] && !records.slot[1].stamp);
}
static void test_use_target(void) {
    int slot = 7;
    install();
    scenario = "use target";
    CHECK(wl3_csl_use_target(&w.mob, &w.result, &slot) == &w.item && slot == FK_SLOT);
    CHECK(wl3_csl_use_target(&w.mob, &w.result, NULL) == &w.item);
    equip_in(23, &w.other_item);
    FO(void *, &w.source, FK_SOURCE_ITEM) = &w.other_item;
    CHECK(wl3_csl_use_target(&w.mob, &w.result, &slot) == &w.other_item && slot == 23);
    FO(bool, &w.other_item, FK_ITEM_EQUIPPED) = false;
    CHECK(wl3_csl_use_target(&w.mob, &w.result, &slot) == &w.other_item && slot == -1);
    set_class(&w.other_item, &other_cls);
    CHECK(!wl3_csl_use_target(&w.mob, &w.result, &slot) && slot == -1);
    FO(void *, &w.source, FK_SOURCE_ITEM) = &w.item;
    ability_removed();
    CHECK(!wl3_csl_use_target(&w.mob, &w.result, &slot) && slot == -1);
    FO(int, &w.ability_list, FK_LIST_SIZE) = 1;
    FO(int, &w.result, FK_RESULT_HASH) = -1;
    CHECK(!wl3_csl_use_target(&w.mob, &w.result, &slot));
    FO(int, &w.result, FK_RESULT_HASH) = 77;
    FO(void *, &w.mob, FK_NATIVE) = NULL;
    CHECK(!wl3_csl_use_target(&w.mob, &w.result, &slot) && !wl3_csl_use_target(NULL, &w.result, &slot));
    FO(void *, &w.mob, FK_NATIVE) = &w.mob;
    CHECK(!wl3_csl_use_target(&w.mob, NULL, &slot));
    inactive_feature = "consumable_log";
    CHECK(!wl3_csl_use_target(&w.mob, &w.result, &slot));
}
/* ---- a use without a bullet: the command, as refill_return_fix hands it over, and this peer's own attack -------- */
static void commanded(void *action, bool ranged) {
    wl3_rrf_command c = {&w.mob, &w.item, action, FK_SLOT, item_count(), ranged};
    on_command(&c);
}
static void use_own(void) {
    fk_init(&w.attack);
    fk_attack(&w.attack);
}
static void test_command_formats(void) {
    char out[720];
    wl3_csl_command_line c = {"guestA", "uid-1", "ITM_Consumable_Healing_MedHypo", 412, true, false, true, 24, 1};
    wl3_csl_use_line u = {"guestA", "uid-9", NULL, WL3_CSL_USE_RAN, 1, 0, WL3_CSL_IN_SLOT, true, 412, 24, {17, 1}, {17, 1}, true};
    wl3_csl_records r;
    scenario = "command formats and records";
    wl3_csl_format_command(out, sizeof(out), &c, 1, false);
    CHECK(same(out, "consumable_log: peer=guestA command net=412 pc=1 slot=24 uid=uid-1 count=1 item=ITM_Consumable_Healing_MedHypo ranged=0 "
                    "queued=1 n=1"));
    c.ranged = true;
    c.queued = c.pc = false;
    c.count = WL3_CSL_UNREAD;
    wl3_csl_format_command(out, sizeof(out), &c, 200, true);
    CHECK(same(out, "consumable_log: peer=guestA command net=412 pc=0 slot=24 uid=uid-1 count=- item=ITM_Consumable_Healing_MedHypo ranged=1 "
                    "queued=0 n=200; later command lines aren't logged"));
    CHECK(!wl3_csl_format_command(NULL, 8, &c, 1, false) && !wl3_csl_format_command(out, 8, NULL, 1, false));
    wl3_csl_format_use(out, sizeof(out), &u, 2, false);
    CHECK(same(out, "consumable_log: peer=guestA use uid=uid-9 run=ran count=1->0 where=slot command=412/24 party=17->17 stacks=1->1 n=2"));
    u.attributed = false;
    wl3_csl_format_use(out, sizeof(out), &u, 3, false);
    CHECK(strstr(out, " where=slot fire=none party=") != NULL);
    world_reset();
    memset(&r, 0, sizeof(r));
    CHECK(!wl3_csl_by_action_of(&r, &w.own_result, wl3_rrf_result_of) && !wl3_csl_by_action_of(NULL, &w.own_result, wl3_rrf_result_of));
    fk_init(&w.attack);
    fk_init(&w.attack2);
    {
        wl3_csl_record *a = wl3_csl_claim(&r), *b = wl3_csl_claim(&r), *fire = wl3_csl_claim(&r), *again;
        a->action = &w.attack;
        b->action = &w.attack2;
        fire->result = &w.own_result;
        CHECK(wl3_csl_by_action_of(&r, &w.own_result, wl3_rrf_result_of) == a && wl3_csl_by_action_of(&r, &w.own_result2, wl3_rrf_result_of) == b);
        CHECK(!wl3_csl_by_action_of(&r, NULL, wl3_rrf_result_of) && !wl3_csl_by_action_of(&r, &w.own_result, NULL) &&
              !wl3_csl_by_action_of(&r, &w.result, wl3_rrf_result_of));
        again = wl3_csl_claim(&r);
        again->action = &w.attack;
        CHECK(wl3_csl_by_action_of(&r, &w.own_result, wl3_rrf_result_of) == again);
        again->stamp = 0;
        CHECK(wl3_csl_by_action_of(&r, &w.own_result, wl3_rrf_result_of) == a);
        a->action = NULL;
        CHECK(!wl3_csl_by_action_of(&r, &w.own_result, wl3_rrf_result_of));
    }
}
static void test_on_command(void) {
    int before;
    install();
    use_names_stim();
    scenario = "a use without a bullet, the use before the remove";
    CHECK(wl3_csl_set_observer(&fake_observer));
    before = logs;
    commanded(&w.attack, false);
    CHECK(commanded_calls == 1);
    CHECK(same(last_log(), "consumable_log: peer=guestB command net=412 pc=1 slot=24 uid=slot-item-41 count=1 item=ITM_Consumable_Healing_MedHypo "
                           "ranged=0 queued=1 n=1"));
    CHECK(seen_command.mob == &w.mob && seen_command.item == &w.item && seen_command.action == &w.attack && seen_command.net == 412 &&
          seen_command.pc && !seen_command.ranged && seen_command.slot == FK_SLOT && seen_command.count == 1 &&
          !strcmp(seen_command_uid, "slot-item-41"));
    {
        wl3_csl_record *rec = wl3_csl_by_item(&records, &w.item);
        CHECK(rec && rec->action == &w.attack && !rec->result && rec->mob == &w.mob && rec->slot == FK_SLOT &&
              handles_live == (int)WL3_CSL_HANDLES);
    }
    use_own();
    CHECK(used_calls == 1 && seen_impact == &w.own_result && used_runs == 1 && item_count() == 0);
    CHECK(same(last_log(), "consumable_log: peer=guestB use uid=slot-item-41 run=ran count=1->0 where=slot command=412/24 party=17->17 "
                           "stacks=1->1 n=1"));
    remove_slot();
    CHECK(strstr(last_log(), "consumable_log: peer=guestB unequip net=412 slot=24 caller=RpcRemoveItem uid=slot-item-41 count=0->0") != NULL);
    take_one();
    CHECK(strstr(last_log(), " take item=ITM_Consumable_Healing_MedHypo taken=1 caller=RpcTakeTemplateItems party=17->16") != NULL);
    CHECK(count_logs_since(before, "consumable_log: peer=guestB ") == 4);

    install();
    scenario = "a late use without a bullet on the refilled item";
    commanded(&w.attack, false);
    remove_slot();
    take_one();
    ability_removed();
    refill_lands();
    before = logs;
    use_own();
    CHECK(used_runs == 1 && FO(int, &w.refill_stack, FK_STACK_COUNT) == 0 &&
          same(log_since(before, "consumable_log: peer=guestB use "),
               "consumable_log: peer=guestB use uid=refill-item-9 run=ran count=1->0 where=slot command=412/24 party=17->17 stacks=1->1 n=1"));

    install();
    scenario = "a held use without a bullet, released onto the orphan";
    CHECK(wl3_csl_set_observer(&fake_observer));
    commanded(&w.attack, false);
    verdict = WL3_CSL_HOLD_IT;
    use_own();
    CHECK(used_runs == 0 && item_count() == 1 && strstr(last_log(), "run=held count=1->1 where=slot command=412/24"));
    remove_slot();
    CHECK(wl3_csl_run_use(&w.item, &w.own_result, "unequip") && used_runs == 1 &&
          strstr(last_log(), "uid=slot-item-41 run=released:unequip count=0->0 where=orphan command=412/24"));

    install();
    scenario = "commands that get a line but no record, or neither";
    CHECK(wl3_csl_set_observer(&fake_observer));
    set_class(&w.ability_template, &ranged_template_cls);
    commanded(&w.attack, true);
    CHECK(strstr(last_log(), "command net=412 pc=1 slot=24 uid=slot-item-41 count=1 item=Grenade_Shrink ranged=1 queued=1 n=1") &&
          !wl3_csl_by_item(&records, &w.item) && commanded_calls == 1 && seen_command.ranged && handles_live == 0);
    before = logs;
    FO(int, &w.stack, FK_STACK_COUNT) = 2;
    commanded(&w.attack, false);
    CHECK(logs == before && commanded_calls == 2 && seen_command.count == 2 && !wl3_csl_by_item(&records, &w.item));
    FO(int, &w.stack, FK_STACK_COUNT) = 1;
    set_class(&w.mob, &npc_cls);
    commanded(NULL, false);
    CHECK(strstr(last_log(), "command net=412 pc=0 slot=24 uid=slot-item-41 count=1 item=Grenade_Shrink ranged=0 queued=0 n=2") &&
          !seen_command.pc && !seen_command.action && handles_live == 2);
    {
        wl3_csl_record *rec = wl3_csl_by_item(&records, &w.item);
        CHECK(rec && !rec->action && !rec->result);
    }
    remove_slot();
    CHECK(strstr(last_log(), "unequip net=412 slot=24 caller=RpcRemoveItem uid=slot-item-41 count=1->0 item=Grenade_Shrink party=17->18") != NULL);
    set_class(&w.mob, &pc_cls);
    server_on = true;
    before = logs;
    equip_in(FK_SLOT, &w.item);
    FO(int, &w.stack, FK_STACK_COUNT) = 1;
    commanded(&w.attack, false);
    CHECK(strstr(log_since(before, "consumable_log: peer=host command "), "slot=24 uid=slot-item-41 count=1") != NULL);
    server_on = false;
    inactive_feature = "consumable_log";
    before = logs;
    commanded(&w.attack, false);
    CHECK(logs == before && commanded_calls == 4);
    inactive_feature = NULL;
    for (int k = 0; k < WL3_CSL_KINDS; ++k) written[k] = WL3_CSL_LINE_LIMIT;
    commanded(&w.attack2, false);
    CHECK(logs == before && commanded_calls == 5 && wl3_csl_by_item(&records, &w.item) &&
          wl3_csl_by_item(&records, &w.item)->action == &w.attack2);
}
static void test_command_lifetime(void) {
    install();
    scenario = "a command record's lifetime";
    commanded(&w.attack, false);
    CHECK(handles_live == (int)WL3_CSL_HANDLES && wl3_csl_by_item(&records, &w.item));
    FO(void *, &w.mob, FK_NATIVE) = NULL;
    take_one();
    CHECK(handles_live == 0 && !handle_errors && !wl3_csl_by_item(&records, &w.item));
    FO(void *, &w.mob, FK_NATIVE) = &w.mob;
    commanded(&w.attack, false);
    FO(void *, &w.mob, FK_NATIVE) = NULL;
    commanded(&w.attack2, false);
    CHECK(handles_live == (int)WL3_CSL_HANDLES && !handle_errors);
}

static void test_post(void) {
    static const char *const pieces[] = {"ItemInstance_Usable", "ItemTemplate_Usable", "ItemAbilitySource", "Pc", "NetworkServer",
                                         "s_Active", "get_netId", "GetAbility", "get_LinkedInventory"};
    install();
    scenario = "post_init";
    CHECK(post() && !strcmp(last_log(), "consumable_log ready: lines on every peer for the command, fire, impact, use, slot unequip and "
                                         "refill take of a usable slot's last consumable"));
    CHECK(usable_class == (Il2CppClass *)&usable_cls && linked_m == (const MethodInfo *)&linked_method && wrapped == &layer &&
          wrapped_commanded == on_command);
    CHECK(fire_original == model_fire && play_original == model_play && used_original == model_used && unequip_original == model_unequip);
    for (size_t i = 0; i < sizeof(pieces) / sizeof(pieces[0]); ++i) {
        unresolved = pieces[i];
        CHECK(!post() && !strncmp(last_log(), "consumable_log post_init FAIL: ", 31));
    }
    unresolved = NULL;
    assignable_export = false;
    CHECK(!post());
    assignable_export = true;
    list_layout_ok = false;
    CHECK(!post());
    list_layout_ok = true;
    wrap_refused = true;
    CHECK(!post() && !strcmp(last_log(), "consumable_log post_init FAIL: refill_return_fix's sites have another layer; no consumable lines"));
    wrap_refused = false;
    CHECK(post());
}
static void test_descriptor(void) {
    scenario = "descriptor";
    CHECK(!strcmp(consumable_log.name, "consumable_log") && consumable_log.flags == 0 && consumable_log.post_init == post);
    CHECK(consumable_log.hook_count == 2 && consumable_log.offset_count == WL3_COUNT(offsets) && consumable_log.dependency_count == 2 &&
          !strcmp(consumable_log.dependencies[0], "ui_api") && !strcmp(consumable_log.dependencies[1], "refill_return_fix"));
    CHECK(hooks[0].detour == (void *)impact_detour && hooks[1].detour == (void *)take_detour);
    CHECK(layer.rpc_fire_bullet == fire_detour && layer.play_impact_effects == play_detour && layer.on_item_used == used_detour &&
          layer.on_client_unequip == unequip_detour);
}

static int read_image(FILE *f, uint32_t rva, unsigned char *out, size_t n) {
    unsigned char header[4096];
    uint32_t pe, count, optional, i;
    if (_fseeki64(f, 0, SEEK_SET) || fread(header, 1, sizeof(header), f) != sizeof(header)) return 0;
    pe = *(uint32_t *)(header + 0x3c);
    count = *(uint16_t *)(header + pe + 6);
    optional = *(uint16_t *)(header + pe + 20);
    for (i = 0; i < count; i++) {
        unsigned char *s = header + pe + 24 + optional + 40 * i;
        uint32_t vsize = *(uint32_t *)(s + 8), va = *(uint32_t *)(s + 12), raw = *(uint32_t *)(s + 20);
        if (rva >= va && rva + n <= va + vsize) return !_fseeki64(f, (long long)raw + (rva - va), SEEK_SET) && fread(out, 1, n, f) == n;
    }
    return 0;
}
static void test_sites(const char *path) {
    FILE *f = NULL;
    unsigned char bytes[64];
    scenario = "hook windows";
    if (!path) {
        printf("SKIP consumable_log hook windows: no GameAssembly.dll given\n");
        return;
    }
    if (fopen_s(&f, path, "rb") || !f) {
        printf("FAIL consumable_log: cannot open %s\n", path);
        ++failures;
        return;
    }
    for (size_t i = 0; i < WL3_COUNT(hooks); ++i) {
        const wl3_site *s = &hooks[i].site;
        CHECK(s->length <= sizeof(bytes) && hooks[i].stolen >= 5 && hooks[i].stolen <= s->length && !s->mask && !s->fixup_count);
        CHECK(read_image(f, s->rva, bytes, s->length) && !memcmp(bytes, s->expected, s->length));
    }
    fclose(f);
    printf("PASS consumable_log hook windows: %zu sites (Bullet.Impact, InventoryContents.OnClientTake) match the image byte for byte\n",
           WL3_COUNT(hooks));
}

int main(int argc, char **argv) {
    test_rules();
    test_budget();
    test_records();
    test_formats();
    test_normal_order();
    test_host();
    test_held_order();
    test_followed();
    test_other_item();
    test_fire_cases();
    test_impact_cases();
    test_spent_budgets();
    test_lifetime();
    test_use_target();
    test_command_formats();
    test_on_command();
    test_command_lifetime();
    test_post();
    test_descriptor();
    test_sites(argc > 1 ? argv[1] : NULL);
    if (failures) {
        printf("consumable_log tests: %d failures of %d checks\n", failures, checks);
        return 1;
    }
    printf("PASS consumable_log (%d checks): usable slots, a slot's last item, callers by return RVA, peers, where an item is; a per-kind "
           "budget of %u lines; the fire records; every line's text; a landing before the remove (party 17 -> 17 -> 16) and a held one "
           "(17 -> 18 -> 17, released onto the orphan, the throw's AttackResult presented); the host's lines; a use-complete on another item "
           "attributed to its throw; the command lines and records, and a use attributed to its command's attack; only a slot's last "
           "item followed; impacts that skip GetAbility, "
           "find none or raise; spent budgets read nothing; a destroyed thrower's records freed; the use target; post_init's refusals\n",
           checks, WL3_CSL_LINE_LIMIT);
    return 0;
}
