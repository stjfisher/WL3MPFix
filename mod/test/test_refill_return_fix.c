/* On a guest's copy of one throw of slot 24's last grenade (consumable_fakes.h's thrower), or of one use of it without a
 * bullet (the host's ability command, then the attack this peer queued for it), a run in which the host's
 * remove meets a live mark and the item's count drops must end in the host's state, the base game's with the landing
 * first (host_state), unless the spent mark passes the bound before the late landing, which then takes one off the item
 * it reaches; every other run (a count that didn't drop, the bound or the fight's end before the remove, an
 * unequip that isn't the remove, an unmarked throw, the host, the fix off) must end as the base game's does
 * (late_state).
 * Usage: test_refill_return_fix [GameAssembly.dll]: with the DLL, every hook window must equal the image's bytes. */
#include "../src/features/refill_return_fix_logic.c"
#include "../src/features/refill_return_fix.c"
#include "consumable_fakes.h"

static const char *scenario;
static int checks, failures;
#define CHECK(x)                                                                                                          \
    do {                                                                                                                  \
        ++checks;                                                                                                         \
        if (!(x)) {                                                                                                       \
            printf("FAIL refill_return_fix %s: %s (line %d)\n", scenario, #x, __LINE__);                                  \
            ++failures;                                                                                                   \
        }                                                                                                                 \
    } while (0)
static bool same(const char *written_text, const char *expected) {
    if (!strcmp(written_text, expected)) return true;
    printf("  expected: %s\n  written:  %s\n", expected, written_text);
    return false;
}
static const char *text_of(const char *format, ...) {
    static char out[4][512];
    static int next;
    char *buf = out[next++ % 4];
    va_list a;
    va_start(a, format);
    vsnprintf(buf, sizeof(out[0]), format, a);
    va_end(a);
    return buf;
}

_Static_assert(OBJECT_NATIVE == FK_NATIVE && MOB_ZONE == FK_MOB_ZONE && MOB_ABILITIES == FK_MOB_ABILITIES &&
                   ZONE_IN_COMBAT == FK_ZONE_IN_COMBAT && ABILITIES_LIST == FK_ABILITIES_LIST && EQUIPMENT_ITEMS == FK_EQUIPMENT_ITEMS &&
                   ITEM_TEMPLATE == FK_ITEM_TEMPLATE && ITEM_UID == FK_ITEM_UID && ITEM_STACK == FK_ITEM_STACK &&
                   ITEM_EQUIPPED == FK_ITEM_EQUIPPED && ITEM_EQUIPPED_SLOT == FK_ITEM_SLOT && STACK_COUNT == FK_STACK_COUNT &&
                   USABLE_CONSUMABLE == FK_CONSUMABLE && RESULT_HASH == FK_RESULT_HASH && ABILITY_TEMPLATE == FK_ABILITY_TEMPLATE &&
                   ABILITY_SOURCE == FK_ABILITY_SOURCE && SOURCE_ITEM == FK_SOURCE_ITEM && LIST_ITEMS == FK_LIST_ITEMS &&
                   LIST_SIZE == FK_LIST_SIZE && ARRAY_LENGTH == FK_ARRAY_LENGTH && ARRAY_DATA == FK_ARRAY_DATA && NETAI_MOB == FK_NETAI_MOB &&
                   AIB_ACTIONS == FK_AIB_ACTIONS && ATTACK_ABILITY == FK_ATTACK_ABILITY && ATTACK_RESULTS == FK_ATTACK_RESULTS,
               "the fakes' layout is refill_return_fix's");

/* ---- the rules ------------------------------------------------------------------------------------------------ */
static void test_mark_rule(void) {
    scenario = "mark rule";
    for (int fight = 0; fight < 2; ++fight)
        for (int slot = -1; slot <= 34; ++slot)
            for (int count = -1; count <= 3; ++count) {
                bool usable_slot = slot == 23 || slot == 24 || slot == 25 || slot == 29 || slot == 30;
                CHECK(wl3_rrf_marks_use(fight != 0, slot, count) == (fight && usable_slot && count == 1));
            }
}
static void test_age_rule(void) {
    static const wl3_rrf_state states[] = {WL3_RRF_FREE, WL3_RRF_PENDING, WL3_RRF_SPENT};
    scenario = "age rule";
    for (size_t s = 0; s < 3; ++s)
        for (int alive_now = 0; alive_now < 2; ++alive_now)
            for (int fight = 0; fight < 2; ++fight)
                for (int past = 0; past < 2; ++past) {
                    wl3_rrf_age want = states[s] == WL3_RRF_FREE                       ? WL3_RRF_KEEP
                                       : !alive_now                                    ? WL3_RRF_DROP_GONE
                                       : states[s] == WL3_RRF_PENDING && !fight        ? WL3_RRF_DROP_FIGHT_OVER
                                       : past                                          ? WL3_RRF_DROP_BOUND
                                                                                       : WL3_RRF_KEEP;
                    CHECK(wl3_rrf_age_of(states[s], past ? WL3_RRF_BOUND_MS + 1u : WL3_RRF_BOUND_MS, alive_now != 0, fight != 0) == want);
                }
    CHECK(wl3_rrf_age_of(WL3_RRF_SPENT, 0, true, true) == WL3_RRF_KEEP);
}
static void test_remove_and_use_rules(void) {
    static const uint32_t removes[] = {0xCC9F74u, 0xCD1E64u};
    static const uint32_t others[] = {0xCCA214u, 0xCD1F8Bu, 0xCCC820u, 0xCCC8A4u, 0xCC9472u, 0xCD1B1Au, 0xCCF0BBu,
                                      0xCC9F73u, 0xCC9F75u, 0xCD1E63u, 0xCD1E65u, 0x123456u, 0u};
    scenario = "remove and use rules";
    for (size_t i = 0; i < sizeof(removes) / sizeof(removes[0]); ++i) {
        const char *name = wl3_csl_unequip_caller(removes[i]);
        CHECK(wl3_rrf_from_remove_rpc(removes[i]));
        CHECK(name && !strcmp(name, "RpcRemoveItem"));
    }
    for (size_t i = 0; i < sizeof(others) / sizeof(others[0]); ++i) {
        const char *name = wl3_csl_unequip_caller(others[i]);
        CHECK(!wl3_rrf_from_remove_rpc(others[i]));
        CHECK(!name || strcmp(name, "RpcRemoveItem"));
    }
    for (int from = 0; from < 2; ++from)
        for (int count = -1; count <= 2; ++count) {
            wl3_rrf_remove want = !from ? WL3_RRF_REMOVE_PASS : count > 0 ? WL3_RRF_REMOVE_SPEND : WL3_RRF_REMOVE_CLEAR;
            CHECK(wl3_rrf_on_remove(from != 0, count) == want);
        }
    CHECK(wl3_rrf_on_use(WL3_RRF_PENDING) == WL3_RRF_USE_RUN_AND_CLEAR && wl3_rrf_on_use(WL3_RRF_SPENT) == WL3_RRF_USE_SKIP_AND_CLEAR &&
          wl3_rrf_on_use(WL3_RRF_FREE) == WL3_RRF_USE_RUN_AND_CLEAR);
}
static void test_table(void) {
    wl3_rrf_marks t;
    char keys[16];
    wl3_rrf_mark *first, *m;
    scenario = "mark table";
    memset(&t, 0, sizeof(t));
    CHECK(!wl3_rrf_any(&t) && !wl3_rrf_any(NULL) && !wl3_rrf_claim(NULL) && !wl3_rrf_by_result(&t, &keys[0]) && !wl3_rrf_by_result(&t, NULL));
    first = wl3_rrf_claim(&t);
    CHECK(first == &t.slot[0]);
    first->state = WL3_RRF_PENDING;
    first->user = &keys[0];
    first->item = &keys[1];
    first->result = &keys[2];
    first->slot = 24;
    first->since_ms = 50;
    CHECK(wl3_rrf_any(&t) && wl3_rrf_pending_of_slot(&t, &keys[0], 24) == first && !wl3_rrf_pending_of_slot(&t, &keys[0], 23) &&
          !wl3_rrf_pending_of_slot(&t, &keys[3], 24));
    CHECK(wl3_rrf_pending_item(&t, &keys[1]) == first && !wl3_rrf_pending_item(&t, &keys[2]) && wl3_rrf_by_result(&t, &keys[2]) == first);
    first->state = WL3_RRF_SPENT;
    CHECK(!wl3_rrf_pending_item(&t, &keys[1]) && wl3_rrf_by_result(&t, &keys[2]) == first && !wl3_rrf_pending_of_slot(&t, &keys[0], 24));
    for (unsigned i = 1; i < WL3_RRF_MARKS; ++i) {
        m = wl3_rrf_claim(&t);
        CHECK(m == &t.slot[i]);
        m->state = WL3_RRF_PENDING;
        m->since_ms = 100 + i;
    }
    CHECK(wl3_rrf_claim(&t) == first);
    first->since_ms = 200;
    CHECK(wl3_rrf_claim(&t) == &t.slot[1]);
    t.slot[3].state = WL3_RRF_FREE;
    CHECK(wl3_rrf_claim(&t) == &t.slot[3]);
    t.slot[3].user = t.slot[3].result = &keys[9];
    t.slot[3].slot = 25;
    CHECK(!wl3_rrf_by_result(&t, &keys[9]) && !wl3_rrf_pending_of_slot(&t, &keys[9], 25));
}
static void test_budget(void) {
    unsigned n[WL3_RRF_LINE_KINDS] = {0};
    int writes = 0, lasts = 0, drops = 0;
    scenario = "budget";
    for (unsigned i = 0; i < WL3_RRF_LINE_LIMIT + 3; ++i) {
        wl3_log_cap_verdict v = wl3_rrf_admit(n, WL3_RRF_LINE_SKIPPED);
        writes += v == WL3_LOG_CAP_WRITE;
        lasts += v == WL3_LOG_CAP_WRITE_LAST;
        drops += v == WL3_LOG_CAP_DROP;
    }
    CHECK(writes == (int)WL3_RRF_LINE_LIMIT - 1 && lasts == 1 && drops == 3 && n[WL3_RRF_LINE_SKIPPED] == WL3_RRF_LINE_LIMIT);
    CHECK(n[WL3_RRF_LINE_SPENT] == 0 && n[WL3_RRF_LINE_UNSPENT] == 0 && wl3_rrf_admit(n, WL3_RRF_LINE_SPENT) == WL3_LOG_CAP_WRITE);
    CHECK(wl3_rrf_admit(n, WL3_RRF_LINE_KINDS) == WL3_LOG_CAP_DROP && wl3_rrf_admit(NULL, WL3_RRF_LINE_SPENT) == WL3_LOG_CAP_DROP);
}
static void test_lines(void) {
    char out[512], tiny[20];
    wl3_rrf_remove_line r = {"guestB", "u-1", "RpcRemoveItem", 0xCC9F74u, 24, 1, 0};
    wl3_rrf_skip_line s = {"guestA", "u-1", "u-9", 24, 1};
    wl3_rrf_mark m;
    scenario = "lines";
    memset(&m, 0, sizeof(m));
    m.slot = 23;
    m.state = WL3_RRF_PENDING;
    snprintf(m.uid, sizeof(m.uid), "u-3");
    wl3_rrf_format_spent(out, sizeof(out), &r, 1, false);
    CHECK(same(out, "refill_return_fix: guestB slot 24's remove (RpcRemoveItem) came before this peer's landing of its thrown item (uid u-1): "
                    "spent it here, count 1->0, as on the host n=1"));
    r.caller = NULL;
    wl3_rrf_format_spent(out, sizeof(out), &r, 200, true);
    CHECK(same(out, "refill_return_fix: guestB slot 24's remove (0xCC9F74) came before this peer's landing of its thrown item (uid u-1): "
                    "spent it here, count 1->0, as on the host n=200; later spent lines aren't logged"));
    r.caller = "RpcRemoveItem";
    r.count_after = 1;
    wl3_rrf_format_unspent(out, sizeof(out), &r, 2, false);
    CHECK(same(out, "refill_return_fix: guestB slot 24's remove (RpcRemoveItem) came before this peer's landing of its thrown item (uid u-1), "
                    "but its count didn't drop (count 1->1): it goes back as in the base game n=2"));
    r.count_before = r.count_after = -1;
    wl3_rrf_format_unspent(out, sizeof(out), &r, 3, true);
    CHECK(strstr(out, "(count -->-)") && strstr(out, "n=3; later unspent lines aren't logged"));
    wl3_rrf_format_skipped(out, sizeof(out), &s, 4, false);
    CHECK(same(out, "refill_return_fix: guestA skipped the late use-complete of slot 24's throw (uid u-1) on uid u-9 (count 1), which the "
                    "remove had spent here n=4"));
    wl3_rrf_format_skipped(out, sizeof(out), &s, 5, true);
    CHECK(strstr(out, "n=5; later skipped lines aren't logged") != NULL);
    wl3_rrf_format_dropped(out, sizeof(out), "guestB", &m, WL3_RRF_DROP_FIGHT_OVER);
    CHECK(same(out, "refill_return_fix: guestB dropped slot 23's mark (uid u-3, before its landing or remove): the thrower's fight is over"));
    wl3_rrf_format_dropped(out, sizeof(out), "guestB", &m, WL3_RRF_DROP_GONE);
    CHECK(same(out, "refill_return_fix: guestB dropped slot 23's mark (uid u-3, before its landing or remove): the thrower is gone"));
    m.state = WL3_RRF_SPENT;
    wl3_rrf_format_dropped(out, sizeof(out), "guestB", &m, WL3_RRF_DROP_BOUND);
    CHECK(same(out, text_of("refill_return_fix: guestB dropped slot 23's mark (uid u-3, spent, before its late use-complete): older than %u ms",
                            WL3_RRF_BOUND_MS)));
    CHECK(!wl3_rrf_format_dropped(out, sizeof(out), "guestB", &m, WL3_RRF_KEEP));
    CHECK(wl3_rrf_format_skipped(tiny, sizeof(tiny), &s, 1, false) == sizeof(tiny) - 1 && strlen(tiny) == sizeof(tiny) - 1);
    CHECK(!wl3_rrf_format_spent(NULL, 8, &r, 1, false) && !wl3_rrf_format_skipped(out, 0, &s, 1, false) &&
          !wl3_rrf_format_unspent(out, 8, NULL, 1, false) && !wl3_rrf_format_dropped(out, 8, "x", NULL, WL3_RRF_DROP_GONE));
}

/* ---- the fix through its hooks -------------------------------------------------------------------------------- */
static uint64_t clock_now;
static uint64_t fake_clock(void) { return clock_now; }
static int handles_at_start;
static void install(const char *name) {
    scenario = name;
    for (unsigned i = 0; i < WL3_RRF_MARKS; ++i) forget(&marks.slot[i]);
    memset(written, 0, sizeof(written));
    world_reset();
    impact_result = NULL;
    unequip_rva = 0;
    outer = NULL;
    told = NULL;
    bypass = false;
    inactive_feature = unresolved = unresolved_method = NULL;
    local_test_on = debug_hooks_on = true;
    server_on = false;
    local_faction = 232;
    assignable_export = virtual_export = list_layout_ok = actions_layout_ok = true;
    alternate_source = NULL;
    refuse_unequip = used_invoke_fails = still_attacking = add_turn = false;
    next_attack = NULL;
    set_count_mode = FK_SET_COUNT_WRITES;
    used_runs = plays = set_count_calls = 0;
    fire_original = model_fire;
    play_original = model_play;
    used_original = model_used;
    unequip_original = model_unequip;
    attack_original = model_attack_command;
    area_original = model_area_command;
    throw_original = model_throw_command;
    spawn_original = model_spawn_command;
    melee_original = model_melee_command;
    play_entry = play_detour;
    used_entry = used_detour;
    clock_now = 1000;
    clock_override = fake_clock;
    (void)post();
    handles_at_start = handles_live;
}
static void fire(void *result) { fire_detour(&w.mob, result, false, -1, NULL, NULL, true, true, NULL); }
static void land(void) { model_impact(&w.bullet, NULL); }
static bool unequip_by(uint32_t caller_rva, int slot) {
    return_rva = caller_rva;
    return unequip_detour(&w.equipment, slot, false, NULL, NULL);
}
static void remove_slot(void) { (void)unequip_by(0xCC9F74u, FK_SLOT); }
static void take(void) { (void)model_take(&w.contents, &w.item_template, 1, NULL); }
static unsigned live(void) {
    unsigned n = 0;
    for (unsigned i = 0; i < WL3_RRF_MARKS; ++i) n += marks.slot[i].state != WL3_RRF_FREE;
    return n;
}
static bool ended(void) { return live() == 0 && handles_live == handles_at_start && !handle_errors; }

typedef struct {
    int party, item, other, refill;
    void *slot;
} outcome;
static outcome now_state(void) {
    outcome o = {party_count(), item_count(), FO(int, &w.other_stack, FK_STACK_COUNT), FO(int, &w.refill_stack, FK_STACK_COUNT), slot_held()};
    return o;
}
static bool same_state(outcome a, outcome b) {
    return a.party == b.party && a.item == b.item && a.other == b.other && a.refill == b.refill && a.slot == b.slot;
}
typedef enum { SLOT_ONLY, WITH_ALTERNATE } loadout;
typedef enum { LANDS_FIRST, LANDS_AFTER_REMOVE, LANDS_AFTER_REFILL, LANDS_NEVER } landing_at;
typedef enum { REFILLED, NOT_REFILLED } refill_kind;
static outcome base_game(landing_at at, loadout l, refill_kind r) {
    outcome o;
    world_reset();
    play_entry = model_play;
    used_entry = model_used;
    if (l == WITH_ALTERNATE) {
        equip_in(23, &w.other_item);
        alternate_source = &w.other_item;
    }
    if (at == LANDS_FIRST) land();
    (void)model_unequip(&w.equipment, FK_SLOT, false, NULL, NULL);
    if (at == LANDS_AFTER_REMOVE) land();
    if (r == REFILLED) {
        take();
        ability_removed();
        refill_lands();
    }
    if (at == LANDS_AFTER_REFILL) land();
    alternate_source = NULL;
    o = now_state();
    return o;
}
static outcome host_state(loadout l) { return base_game(LANDS_FIRST, l, REFILLED); }
static outcome late_state(landing_at at, loadout l) { return base_game(at, l, REFILLED); }
static void refill(void) {
    take();
    ability_removed();
    refill_lands();
}

static void test_remove_first(void) {
    int before;
    outcome host = host_state(SLOT_ONLY), late = late_state(LANDS_AFTER_REMOVE, SLOT_ONLY);
    install("the remove before the landing");
    CHECK(host.party == FK_PARTY - 1 && host.item == 0 && host.refill == 1 && host.slot == &w.refill_item && late.party == FK_PARTY);
    before = logs;
    fire(&w.result);
    CHECK(live() == 1 && marks.slot[0].state == WL3_RRF_PENDING && marks.slot[0].item == &w.item && marks.slot[0].result == &w.result &&
          marks.slot[0].slot == FK_SLOT && !strcmp(marks.slot[0].uid, "slot-item-41") && handles_live == handles_at_start + 3);
    remove_slot();
    CHECK(set_count_calls == 1 && item_count() == 0 && party_count() == FK_PARTY && !slot_held() && marks.slot[0].state == WL3_RRF_SPENT);
    CHECK(same(last_log(), "refill_return_fix: guestB slot 24's remove (RpcRemoveItem) came before this peer's landing of its thrown item (uid "
                           "slot-item-41): spent it here, count 1->0, as on the host n=1"));
    land();
    CHECK(plays == 1 && used_runs == 0 && ended());
    CHECK(same(last_log(), "refill_return_fix: guestB skipped the late use-complete of slot 24's throw (uid slot-item-41) on uid slot-item-41 "
                           "(count 0), which the remove had spent here n=1"));
    refill();
    CHECK(same_state(now_state(), host) && count_logs_since(before, "refill_return_fix:") == 2 && !impact_result && !unequip_rva);
}
static void test_remove_first_no_refill(void) {
    outcome host = base_game(LANDS_FIRST, SLOT_ONLY, NOT_REFILLED), late = base_game(LANDS_AFTER_REMOVE, SLOT_ONLY, NOT_REFILLED);
    install("the remove before the landing, with no take or refill");
    CHECK(host.party == FK_PARTY && host.item == 0 && late.party == FK_PARTY + 1);
    fire(&w.result);
    remove_slot();
    land();
    CHECK(used_runs == 0 && ended() && same_state(now_state(), host));
}
static void test_late_targets(void) {
    outcome host = host_state(SLOT_ONLY), host_alt = host_state(WITH_ALTERNATE);
    outcome late_refill = late_state(LANDS_AFTER_REFILL, SLOT_ONLY), late_alt = late_state(LANDS_AFTER_REMOVE, WITH_ALTERNATE);
    install("the late landing on the alternate item");
    CHECK(host_alt.other == 2 && late_alt.other == 1 && late_alt.party == FK_PARTY);
    equip_in(23, &w.other_item);
    alternate_source = &w.other_item;
    fire(&w.result);
    remove_slot();
    CHECK(source_item() == &w.other_item && party_count() == FK_PARTY);
    land();
    CHECK(used_runs == 0 && FO(int, &w.other_stack, FK_STACK_COUNT) == 2 && strstr(last_log(), "on uid other-item-7 (count 2)") && ended());
    alternate_source = NULL;
    refill();
    CHECK(same_state(now_state(), host_alt));

    install("the late landing on the refilled item");
    CHECK(late_refill.refill == 0 && late_refill.party == FK_PARTY);
    fire(&w.result);
    remove_slot();
    refill();
    land();
    CHECK(used_runs == 0 && strstr(last_log(), "on uid refill-item-9 (count 1)") && ended());
    CHECK(same_state(now_state(), host));

    install("the late landing with no ability left");
    fire(&w.result);
    remove_slot();
    take();
    ability_removed();
    land();
    CHECK(plays == 0 && used_runs == 0 && live() == 1);
    refill_lands();
    CHECK(same_state(now_state(), host));
    clock_now += WL3_RRF_BOUND_MS + 1u;
    (void)unequip_by(0xCC9F74u, 23);
    CHECK(ended() && same(last_log(), text_of("refill_return_fix: guestB dropped slot 24's mark (uid slot-item-41, spent, before its late "
                                              "use-complete): older than %u ms",
                                              WL3_RRF_BOUND_MS)));
}
static void test_which_item(void) {
    outcome host = host_state(SLOT_ONLY);
    install("a decoy ability listed first");
    decoy_first();
    fire(&w.result);
    CHECK(live() == 1 && marks.slot[0].item == &w.item);
    remove_slot();
    land();
    refill();
    CHECK(set_count_calls == 1 && used_runs == 0 && FO(int, &w.other_stack, FK_STACK_COUNT) == 2 && same_state(now_state(), host) && ended());
    install("a result with no ability hash");
    FO(int, &w.result, FK_RESULT_HASH) = -1;
    {
        int lookups = get_ability_calls;
        fire(&w.result);
        CHECK(live() == 0 && get_ability_calls == lookups);
    }
    install("a thrower whose fight object is gone");
    FO(void *, &w.zone, FK_NATIVE) = NULL;
    fire(&w.result);
    CHECK(live() == 0);
    install("an ability source that isn't an ItemAbilitySource");
    set_class(&w.source, &other_cls);
    fire(&w.result);
    CHECK(live() == 0);
    install("an item that isn't an ItemInstance_Usable");
    set_class(&w.item, &other_cls);
    fire(&w.result);
    CHECK(live() == 0);
}
static void test_full_table(void) {
    static fake_obj throwers[WL3_RRF_MARKS + 1];
    install("a full table");
    for (unsigned i = 0; i <= WL3_RRF_MARKS; ++i) {
        throwers[i] = w.mob;
        clock_now += 10;
        fire_detour(&throwers[i], &w.result, false, -1, NULL, NULL, true, true, NULL);
    }
    CHECK(live() == WL3_RRF_MARKS && handles_live == handles_at_start + 3 * (int)WL3_RRF_MARKS && !handle_errors);
    CHECK(!wl3_rrf_pending_of_slot(&marks, &throwers[0], FK_SLOT) && wl3_rrf_pending_of_slot(&marks, &throwers[1], FK_SLOT) &&
          wl3_rrf_pending_of_slot(&marks, &throwers[WL3_RRF_MARKS], FK_SLOT));
}
static void test_npc_and_2p(void) {
    outcome host = host_state(SLOT_ONLY);
    install("an NPC's throw");
    set_class(&w.mob, &npc_cls);
    fire(&w.result);
    remove_slot();
    land();
    refill();
    CHECK(set_count_calls == 1 && used_runs == 0 && same_state(now_state(), host) && ended());
    install("guest A of a two-player session");
    local_faction = 1;
    fire(&w.result);
    remove_slot();
    CHECK(strstr(last_log(), "refill_return_fix: guestA slot 24's remove (RpcRemoveItem)") != NULL);
    land();
    refill();
    CHECK(same_state(now_state(), host) && ended() && refill_return_fix.flags == 0);
}
static void test_base_game_kept(void) {
    int before;
    outcome host = host_state(SLOT_ONLY), late = late_state(LANDS_AFTER_REMOVE, SLOT_ONLY);
    install("the landing first");
    before = logs;
    fire(&w.result);
    land();
    CHECK(used_runs == 1 && item_count() == 0 && ended());
    remove_slot();
    refill();
    CHECK(set_count_calls == 0 && same_state(now_state(), host) && logs == before);

    install("an unequip with no throw");
    CHECK(unequip_by(0xCC9F74u, FK_SLOT) && party_count() == FK_PARTY + 1 && set_count_calls == 0 && ended());
    install("an unequip that isn't the remove, the throw pending");
    fire(&w.result);
    CHECK(unequip_by(0xCCC8A4u, FK_SLOT) && party_count() == FK_PARTY + 1 && set_count_calls == 0 && live() == 1);
    land();
    CHECK(used_runs == 1 && ended());
    refill();
    CHECK(same_state(now_state(), late));
    install("another slot's remove");
    fire(&w.result);
    equip_in(23, &w.other_item);
    (void)unequip_by(0xCC9F74u, 23);
    CHECK(set_count_calls == 0 && live() == 1 && item_count() == 1 && party_count() == FK_PARTY + 2);

    install("the host");
    server_on = true;
    before = logs;
    {
        int lookups = get_ability_calls;
        fire(&w.result);
        CHECK(live() == 0 && get_ability_calls == lookups);
    }
    remove_slot();
    land();
    refill();
    CHECK(set_count_calls == 0 && used_runs == 1 && same_state(now_state(), late) && logs == before);
    install("a throw out of a fight");
    FO(bool, &w.zone, FK_ZONE_IN_COMBAT) = false;
    fire(&w.result);
    CHECK(live() == 0);
    remove_slot();
    land();
    refill();
    CHECK(same_state(now_state(), late));
    install("a throw that isn't the slot's last");
    FO(int, &w.stack, FK_STACK_COUNT) = 2;
    fire(&w.result);
    CHECK(live() == 0);
    install("a non-consumable usable");
    FO(bool, &w.item_template, FK_CONSUMABLE) = false;
    fire(&w.result);
    CHECK(live() == 0);
    install("the fix off");
    inactive_feature = "refill_return_fix";
    fire(&w.result);
    remove_slot();
    land();
    refill();
    CHECK(live() == 0 && used_runs == 1 && same_state(now_state(), late));
}
static void test_unspent(void) {
    outcome host = host_state(SLOT_ONLY), late = late_state(LANDS_AFTER_REMOVE, SLOT_ONLY);
    static const struct {
        const char *name;
        fk_set_count_mode mode;
    } unwritten[] = {{"set_Count raising before its write", FK_SET_COUNT_FAILS_UNWRITTEN},
                     {"set_Count running without a change", FK_SET_COUNT_KEEPS}};
    for (size_t i = 0; i < sizeof(unwritten) / sizeof(unwritten[0]); ++i) {
        install(unwritten[i].name);
        set_count_mode = unwritten[i].mode;
        fire(&w.result);
        remove_slot();
        CHECK(set_count_calls == 1 && party_count() == FK_PARTY + 1 && ended());
        CHECK(same(last_log(), "refill_return_fix: guestB slot 24's remove (RpcRemoveItem) came before this peer's landing of its thrown item "
                               "(uid slot-item-41), but its count didn't drop (count 1->1): it goes back as in the base game n=1"));
        land();
        refill();
        CHECK(used_runs == 1 && same_state(now_state(), late));
    }
    install("a handler raising in set_Count after its write");
    set_count_mode = FK_SET_COUNT_FAILS_WRITTEN;
    fire(&w.result);
    remove_slot();
    CHECK(set_count_calls == 1 && item_count() == 0 && party_count() == FK_PARTY && marks.slot[0].state == WL3_RRF_SPENT);
    CHECK(strstr(last_log(), "spent it here, count 1->0, as on the host n=1") != NULL);
    refill();
    land();
    CHECK(used_runs == 0 && strstr(last_log(), "on uid refill-item-9 (count 1)") && ended() && same_state(now_state(), host));
    install("a pending throw whose item is already at 0");
    fire(&w.result);
    FO(int, &w.stack, FK_STACK_COUNT) = 0;
    remove_slot();
    CHECK(set_count_calls == 0 && party_count() == FK_PARTY && ended());
}
static void test_ends(void) {
    outcome host = host_state(SLOT_ONLY), late = late_state(LANDS_AFTER_REMOVE, SLOT_ONLY);
    install("the bound, reached");
    fire(&w.result);
    clock_now += WL3_RRF_BOUND_MS;
    remove_slot();
    land();
    refill();
    CHECK(set_count_calls == 1 && same_state(now_state(), host) && ended());
    install("the bound, passed before the remove");
    fire(&w.result);
    clock_now += WL3_RRF_BOUND_MS + 1u;
    remove_slot();
    CHECK(set_count_calls == 0 && ended() &&
          strstr(last_log(), text_of("(uid slot-item-41, before its landing or remove): older than %u ms", WL3_RRF_BOUND_MS)));
    land();
    refill();
    CHECK(same_state(now_state(), late));
    install("the bound, passed before the late landing");
    fire(&w.result);
    remove_slot();
    refill();
    clock_now += WL3_RRF_BOUND_MS + 1u;
    land();
    CHECK(used_runs == 1 && ended() && party_count() == host.party && FO(int, &w.refill_stack, FK_STACK_COUNT) == host.refill - 1);

    install("the thrower gone (a load)");
    fire(&w.result);
    FO(void *, &w.mob, FK_NATIVE) = NULL;
    remove_slot();
    CHECK(set_count_calls == 0 && ended() && strstr(last_log(), "before its landing or remove): the thrower is gone"));
    install("the thrower gone after the remove");
    fire(&w.result);
    remove_slot();
    FO(void *, &w.mob, FK_NATIVE) = NULL;
    remove_slot();
    CHECK(ended() && strstr(last_log(), "(uid slot-item-41, spent, before its late use-complete): the thrower is gone"));

    install("the fight's end before the remove");
    fire(&w.result);
    FO(bool, &w.zone, FK_ZONE_IN_COMBAT) = false;
    remove_slot();
    CHECK(set_count_calls == 0 && ended() && strstr(last_log(), "before its landing or remove): the thrower's fight is over"));
    land();
    refill();
    CHECK(same_state(now_state(), late));
    install("the fight's end after the remove");
    fire(&w.result);
    remove_slot();
    FO(bool, &w.zone, FK_ZONE_IN_COMBAT) = false;
    refill();
    land();
    CHECK(used_runs == 0 && ended() && same_state(now_state(), host));

    install("a newer fire from the slot");
    fire(&w.result);
    fire(&w.other_result);
    CHECK(live() == 1 && !wl3_rrf_by_result(&marks, &w.result) && wl3_rrf_by_result(&marks, &w.other_result) &&
          handles_live == handles_at_start + 3);
    FO(int, &w.stack, FK_STACK_COUNT) = 2;
    fire(&w.result);
    CHECK(ended());
    install("a newer fire from the refilled slot, the first throw spent");
    fire(&w.result);
    remove_slot();
    refill();
    fire(&w.other_result);
    {
        wl3_rrf_mark *first = wl3_rrf_by_result(&marks, &w.result), *second = wl3_rrf_by_result(&marks, &w.other_result);
        CHECK(live() == 2 && first && first->state == WL3_RRF_SPENT && second && second->state == WL3_RRF_PENDING &&
              second->item == &w.refill_item);
    }
    land();
    CHECK(used_runs == 0 && FO(int, &w.refill_stack, FK_STACK_COUNT) == 1 && live() == 1 && wl3_rrf_by_result(&marks, &w.other_result) &&
          strstr(last_log(), "(uid slot-item-41) on uid refill-item-9 (count 1)"));
    install("a newer unmarked fire from the refilled slot, the first throw spent");
    fire(&w.result);
    remove_slot();
    refill();
    FO(int, &w.refill_stack, FK_STACK_COUNT) = 2;
    fire(&w.other_result);
    CHECK(live() == 1 && wl3_rrf_by_result(&marks, &w.result) && wl3_rrf_by_result(&marks, &w.result)->state == WL3_RRF_SPENT);
    land();
    CHECK(used_runs == 0 && FO(int, &w.refill_stack, FK_STACK_COUNT) == 2 && ended());
}
static void test_two_slots(void) {
    install("marks for two slots at once");
    fire(&w.result);
    equip_in(23, &w.other_item);
    FO(int, &w.other_stack, FK_STACK_COUNT) = 1;
    FO(void *, &w.source, FK_SOURCE_ITEM) = &w.other_item;
    fire(&w.other_result);
    {
        wl3_rrf_mark *slot24 = wl3_rrf_by_result(&marks, &w.result), *slot23 = wl3_rrf_by_result(&marks, &w.other_result);
        CHECK(live() == 2 && slot24 && slot23 && slot24->slot == FK_SLOT && slot23->slot == 23);
        remove_slot();
        CHECK(item_count() == 0 && FO(int, &w.other_stack, FK_STACK_COUNT) == 1 && slot24 && slot24->state == WL3_RRF_SPENT && slot23 &&
              slot23->state == WL3_RRF_PENDING);
    }
}

/* ---- the seam: a layer around the sites, the replay ----------------------------------------------------------- */
static int outer_calls[4];
static uint32_t rva_in_layer;
static const wl3_rrf_layer *inner_of;
static void outer_fire(void *mob, void *result, bool from_inventory, int32_t item_slot, void *position, void *rotation, bool arc, bool damage,
                       const MethodInfo *m) {
    ++outer_calls[0];
    inner_of->rpc_fire_bullet(mob, result, from_inventory, item_slot, position, rotation, arc, damage, m);
}
static void outer_play(void *ability, void *attack_result, const MethodInfo *m) {
    ++outer_calls[1];
    inner_of->play_impact_effects(ability, attack_result, m);
}
static bool outer_holds;
static void outer_used(void *item, const MethodInfo *m) {
    ++outer_calls[2];
    if (!outer_holds) inner_of->on_item_used(item, m);
}
static bool outer_unequip(void *equipment, int32_t slot, bool refresh, void *being_equipped, const MethodInfo *m) {
    ++outer_calls[3];
    rva_in_layer = wl3_rrf_unequip_return_rva();
    return inner_of->on_client_unequip(equipment, slot, refresh, being_equipped, m);
}
static int commands_seen;
static unsigned marks_when_told;
static wl3_rrf_command command_seen;
static void outer_commanded(const wl3_rrf_command *c) {
    ++commands_seen;
    command_seen = *c;
    marks_when_told = live();
}
static const wl3_rrf_layer counting = {outer_fire, outer_play, outer_used, outer_unequip},
                           other_layer = {outer_fire, outer_play, outer_used, outer_unequip};
static void test_layer(void) {
    outcome host = host_state(SLOT_ONLY);
    install("a layer around the sites");
    CHECK(!wl3_rrf_wrap(NULL, outer_commanded) && !wl3_rrf_wrap(&counting, NULL) && (inner_of = wl3_rrf_wrap(&counting, outer_commanded)) == &inner &&
          wl3_rrf_wrap(&counting, outer_commanded) == &inner && !wl3_rrf_wrap(&other_layer, outer_commanded) && told == outer_commanded);
    memset(outer_calls, 0, sizeof(outer_calls));
    outer_holds = true;
    fire(&w.result);
    land();
    CHECK(outer_calls[0] == 1 && outer_calls[1] == 1 && outer_calls[2] == 1 && used_runs == 0 && live() == 1);
    remove_slot();
    CHECK(outer_calls[3] == 1 && rva_in_layer == 0xCC9F74u && !unequip_rva && set_count_calls == 1 && item_count() == 0);
    outer_holds = false;
    CHECK(wl3_rrf_run_use(&w.item, &w.result) && outer_calls[2] == 2 && used_runs == 0 && ended() && !impact_result);
    refill();
    CHECK(same_state(now_state(), host));
    inactive_feature = "refill_return_fix";
    memset(outer_calls, 0, sizeof(outer_calls));
    fire(&w.result);
    land();
    remove_slot();
    CHECK(!outer_calls[0] && !outer_calls[1] && !outer_calls[2] && !outer_calls[3]);
    outer = NULL;
}
static void *observed_mob;
static int observed;
static unsigned live_when_observed;
static void observe_fire(void *mob) {
    observed_mob = mob;
    ++observed;
    live_when_observed = live();
}
static void other_observer(void *mob) { (void)mob; }
static void test_fire_observer(void) {
    install("the fire observer: told of each RpcFireBullet before the fix marks it, only while the fix is active; one observer");
    observed = 0;
    CHECK(wl3_rrf_set_fire_observer(observe_fire) && wl3_rrf_set_fire_observer(observe_fire) && !wl3_rrf_set_fire_observer(other_observer));
    fire(&w.result);
    CHECK(observed == 1 && observed_mob == &w.mob && live_when_observed == 0 && live() == 1);
    inactive_feature = "refill_return_fix";
    fire(&w.result);
    CHECK(observed == 1);
    inactive_feature = NULL;
    CHECK(wl3_rrf_set_fire_observer(NULL));
    fire(&w.result);
    CHECK(observed == 1 && wl3_rrf_set_fire_observer(other_observer) && wl3_rrf_set_fire_observer(NULL));
}
static void test_replay(void) {
    install("the replay of a pending throw");
    fire(&w.result);
    CHECK(wl3_rrf_run_use(&w.item, &w.result) && used_runs == 1 && item_count() == 0 && ended());
    install("the replay's refusals");
    fire(&w.result);
    CHECK(!wl3_rrf_run_use(&w.mob, &w.result) && !wl3_rrf_run_use(NULL, &w.result) && live() == 1);
    used_invoke_fails = true;
    CHECK(!wl3_rrf_run_use(&w.item, &w.result) && live() == 1 && !impact_result);
    used_invoke_fails = false;
    inactive_feature = "refill_return_fix";
    CHECK(!wl3_rrf_run_use(&w.item, &w.result));
    inactive_feature = NULL;
    CHECK(wl3_rrf_run_use(&w.item, NULL) && used_runs == 1 && live() == 1);
}
static void raising_play(void *ability, void *attack_result, const MethodInfo *m) {
    model_play(ability, attack_result, m);
    raise_managed();
}
static bool raising_unequip(void *equipment, int32_t slot, bool refresh, void *being_equipped, const MethodInfo *m) {
    (void)model_unequip(equipment, slot, refresh, being_equipped, m);
    raise_managed();
    return true;
}
static void test_raise(void) {
    bool threw = false;
    install("a raise in PlayImpactEffects");
    fire(&w.result);
    remove_slot();
    play_original = raising_play;
    __try {
        land();
    } __except (GetExceptionCode() == MANAGED_THROW ? EXCEPTION_EXECUTE_HANDLER : EXCEPTION_CONTINUE_SEARCH) {
        threw = true;
    }
    CHECK(threw && plays == 1 && used_runs == 0 && !impact_result && ended());
    install("a raise in OnClientUnequip");
    threw = false;
    unequip_original = raising_unequip;
    fire(&w.result);
    __try {
        remove_slot();
    } __except (GetExceptionCode() == MANAGED_THROW ? EXCEPTION_EXECUTE_HANDLER : EXCEPTION_CONTINUE_SEARCH) {
        threw = true;
    }
    CHECK(threw && !unequip_rva && set_count_calls == 1 && marks.slot[0].state == WL3_RRF_SPENT);
}
static void test_post(void) {
    static const char *const pieces[] = {"ItemInstance_Usable", "ItemTemplate_Usable", "ItemAbilitySource", "NetworkServer", "s_Active",
                                         "AttackResult", "GetAbility", "ItemInstance", "set_Count", "AbilityTemplateRanged",
                                         "AIAction_Attack", "Mob", "GetActiveAI"};
    static const char *const methods[] = {"Mob.GetAbility", "Mob.GetActiveAI", "AttackResult.GetAbility", "ItemInstance.set_Count"};
    install("post_init");
    CHECK(post() && same(last_log(), "refill_return_fix ready: on a guest, a usable slot's last consumable whose remove comes before its "
                                     "use-complete here (a throw's landing or a use without a bullet) is spent at the remove, and the late "
                                     "use-complete skipped"));
    CHECK(used_m == (const MethodInfo *)&used_method && set_count_m == (const MethodInfo *)&set_count_method &&
          get_ability_m == (const MethodInfo *)&get_ability_method && mob_ability_m == (const MethodInfo *)&mob_ability_method &&
          active_ai_m == (const MethodInfo *)&active_ai_method && ranged_class == (Il2CppClass *)&ranged_template_cls &&
          attack_class == (Il2CppClass *)&attack_action_cls && virtual_of == fake_virtual);
    for (size_t i = 0; i < sizeof(pieces) / sizeof(pieces[0]); ++i) {
        unresolved = pieces[i];
        CHECK(!post() && !strncmp(last_log(), "refill_return_fix post_init FAIL: ", 34));
    }
    unresolved = NULL;
    for (size_t i = 0; i < sizeof(methods) / sizeof(methods[0]); ++i) {
        unresolved_method = methods[i];
        CHECK(!post() && !strncmp(last_log(), "refill_return_fix post_init FAIL: ", 34));
    }
    unresolved_method = "ItemInstance_Usable.OnItemUsed";
    CHECK(post() && !used_m);
    unresolved_method = NULL;
    assignable_export = false;
    CHECK(!post());
    assignable_export = true;
    virtual_export = false;
    CHECK(!post());
    virtual_export = true;
    list_layout_ok = false;
    CHECK(!post());
    list_layout_ok = true;
    actions_layout_ok = false;
    CHECK(!post());
    actions_layout_ok = true;
    CHECK(post());
}
static void test_post_without_on_item_used(void) {
    outcome host = host_state(SLOT_ONLY);
    int before;
    install("post_init without OnItemUsed");
    unresolved = "OnItemUsed";
    before = logs;
    CHECK(post() && !used_m && strstr(last_log(), "refill_return_fix ready: "));
    CHECK(strstr(log_since(before, "refill_return_fix: ItemInstance_Usable.OnItemUsed not resolved"), "the debug trigger's replay doesn't") !=
          NULL);
    unresolved = NULL;
    fire(&w.result);
    CHECK(!wl3_rrf_run_use(&w.item, &w.result) && live() == 1);
    remove_slot();
    land();
    refill();
    CHECK(used_runs == 0 && ended() && same_state(now_state(), host));
}
static void test_budgets_spent(void) {
    outcome host = host_state(SLOT_ONLY), late = late_state(LANDS_AFTER_REMOVE, SLOT_ONLY);
    int before;
    install("every line budget spent");
    for (int k = 0; k < WL3_RRF_LINE_KINDS; ++k) written[k] = WL3_RRF_LINE_LIMIT;
    before = logs;
    fire(&w.result);
    remove_slot();
    refill();
    land();
    CHECK(set_count_calls == 1 && used_runs == 0 && ended() && same_state(now_state(), host) && count_logs_since(before, "refill_return_fix:") == 0);
    install("the unspent budget spent, a count that didn't drop");
    written[WL3_RRF_LINE_UNSPENT] = WL3_RRF_LINE_LIMIT;
    set_count_mode = FK_SET_COUNT_KEEPS;
    before = logs;
    fire(&w.result);
    remove_slot();
    CHECK(set_count_calls == 1 && party_count() == FK_PARTY + 1 && ended() && count_logs_since(before, "refill_return_fix:") == 0);
    land();
    refill();
    CHECK(used_runs == 1 && same_state(now_state(), late));
}
/* ---- a use without a bullet: the host's ability command, this peer's own AIAction_Attack ---------------------- */
static bool built(const void *action, const void *result) { return action == &w.attack && result == &w.own_result; }
static void test_command_rules(void) {
    wl3_rrf_marks t;
    char keys[8];
    char out[512];
    wl3_rrf_remove_line r = {"guestA", "u-1", "RpcRemoveItem", 0xCC9F74u, 24, 1, 0, WL3_RRF_COMMAND, false};
    wl3_rrf_skip_line s = {"guestB", "u-1", "u-9", 24, 1, WL3_RRF_COMMAND};
    wl3_rrf_mark m;
    scenario = "command rules and lines";
    memset(&t, 0, sizeof(t));
    t.slot[0].state = WL3_RRF_PENDING;
    t.slot[0].result = &keys[0];
    t.slot[2].state = WL3_RRF_SPENT;
    t.slot[2].kind = WL3_RRF_COMMAND;
    t.slot[2].action = &w.attack;
    t.slot[3].state = WL3_RRF_SPENT;
    t.slot[3].action = &w.attack;
    CHECK(wl3_rrf_by_use(&t, &keys[0], built) == &t.slot[0] && wl3_rrf_by_use(&t, &w.own_result, built) == &t.slot[2]);
    CHECK(!wl3_rrf_by_use(&t, &w.own_result2, built) && !wl3_rrf_by_use(&t, NULL, built) && !wl3_rrf_by_use(NULL, &keys[0], built) &&
          !wl3_rrf_by_use(&t, &w.own_result, NULL) && wl3_rrf_by_use(&t, &keys[0], NULL) == &t.slot[0]);
    t.slot[2].state = WL3_RRF_FREE;
    CHECK(!wl3_rrf_by_use(&t, &w.own_result, built));
    t.slot[2].state = WL3_RRF_PENDING;
    t.slot[2].action = NULL;
    CHECK(!wl3_rrf_by_use(&t, &w.own_result, built) && !wl3_rrf_by_result(&t, &w.own_result));
    CHECK(!wl3_rrf_result_of(NULL, &w.own_result) && !wl3_rrf_result_of(&w.attack, NULL));
    world_reset();
    CHECK(!wl3_rrf_result_of(&w.attack, &w.own_result));
    fk_init(&w.attack);
    CHECK(wl3_rrf_result_of(&w.attack, &w.own_result) && !wl3_rrf_result_of(&w.attack, &w.own_result2) && !wl3_rrf_result_of(&w.attack, &w.result));
    FO(size_t, &w.results, FK_ARRAY_LENGTH) = 0;
    CHECK(!wl3_rrf_result_of(&w.attack, &w.own_result));

    wl3_rrf_format_spent(out, sizeof(out), &r, 1, false);
    CHECK(same(out, "refill_return_fix: guestA slot 24's remove (RpcRemoveItem) came before this peer's use of its item (uid u-1): spent it "
                    "here, count 1->0, as on the host n=1"));
    r.no_use = true;
    wl3_rrf_format_spent(out, sizeof(out), &r, 2, true);
    CHECK(same(out, "refill_return_fix: guestA slot 24's remove (RpcRemoveItem) came before this peer's use of its item (uid u-1): spent it "
                    "here, count 1->0, as on the host, and this peer queued no use of it n=2; later spent lines aren't logged"));
    r.count_after = 1;
    wl3_rrf_format_unspent(out, sizeof(out), &r, 3, false);
    CHECK(same(out, "refill_return_fix: guestA slot 24's remove (RpcRemoveItem) came before this peer's use of its item (uid u-1), but its "
                    "count didn't drop (count 1->1): it goes back as in the base game n=3"));
    wl3_rrf_format_skipped(out, sizeof(out), &s, 4, false);
    CHECK(same(out, "refill_return_fix: guestB skipped the late use-complete of slot 24's use (uid u-1) on uid u-9 (count 1), which the remove "
                    "had spent here n=4"));
    memset(&m, 0, sizeof(m));
    m.kind = WL3_RRF_COMMAND;
    m.slot = 24;
    m.state = WL3_RRF_PENDING;
    snprintf(m.uid, sizeof(m.uid), "u-5");
    wl3_rrf_format_dropped(out, sizeof(out), "guestB", &m, WL3_RRF_DROP_FIGHT_OVER);
    CHECK(same(out, "refill_return_fix: guestB dropped slot 24's mark (uid u-5, before its use or remove): the user's fight is over"));
    wl3_rrf_format_dropped(out, sizeof(out), "guestB", &m, WL3_RRF_DROP_GONE);
    CHECK(same(out, "refill_return_fix: guestB dropped slot 24's mark (uid u-5, before its use or remove): the user is gone"));
    m.state = WL3_RRF_SPENT;
    wl3_rrf_format_dropped(out, sizeof(out), "guestB", &m, WL3_RRF_DROP_BOUND);
    CHECK(same(out, text_of("refill_return_fix: guestB dropped slot 24's mark (uid u-5, spent, before its late use-complete): older than %u ms",
                            WL3_RRF_BOUND_MS)));
}

static void command(void) { attack_detour(&w.netai, FK_HASH, NULL, false, NULL, false, 0, NULL); }
static void command_area(void) { area_detour(&w.netai, FK_HASH, NULL, NULL, NULL, false, false, false, false, false, 0, false, 0, NULL); }
static void command_throw(void) { throw_detour(&w.netai, FK_HASH, NULL, NULL, NULL, 45.0f, false, NULL); }
static void command_spawn(void) { spawn_detour(&w.netai, FK_HASH, NULL, false, NULL); }
static void command_melee(void) { melee_detour(&w.netai, FK_HASH, NULL, false, NULL); }
static void init_use(void) { fk_init(&w.attack); }
static void use(void) { fk_attack(&w.attack); }
static wl3_rrf_mark *first_live(void) {
    for (unsigned i = 0; i < WL3_RRF_MARKS; ++i)
        if (marks.slot[i].state != WL3_RRF_FREE) return &marks.slot[i];
    return NULL;
}
static bool commanded_mark(const void *action) {
    wl3_rrf_mark *m = first_live();
    return live() == 1 && m && m->kind == WL3_RRF_COMMAND && m->state == WL3_RRF_PENDING && m->item == &w.item && !m->result &&
           m->action == action && m->user == &w.mob && m->slot == FK_SLOT && !strcmp(m->uid, "slot-item-41");
}
static void install_use(const char *name) {
    install(name);
    use_names_stim();
}

static void test_use_remove_first(void) {
    int before;
    outcome host = host_state(SLOT_ONLY), late = late_state(LANDS_AFTER_REMOVE, SLOT_ONLY), host_unrefilled = base_game(LANDS_FIRST, SLOT_ONLY, NOT_REFILLED);
    install_use("a use without a bullet, the remove before the use");
    CHECK(late.party == FK_PARTY && host.party == FK_PARTY - 1);
    before = logs;
    command();
    CHECK(commanded_mark(&w.attack) && handles_live == handles_at_start + 3 && actions_now() == 1 && action_at(0) == &w.attack &&
          FO(void *, &w.attack, FK_ATTACK_ABILITY) == &w.ability);
    init_use();
    remove_slot();
    CHECK(set_count_calls == 1 && item_count() == 0 && party_count() == FK_PARTY && live() == 1 && first_live()->state == WL3_RRF_SPENT);
    CHECK(same(last_log(), "refill_return_fix: guestB slot 24's remove (RpcRemoveItem) came before this peer's use of its item (uid "
                           "slot-item-41): spent it here, count 1->0, as on the host n=1"));
    use();
    CHECK(plays == 1 && used_runs == 0 && ended());
    CHECK(same(last_log(), "refill_return_fix: guestB skipped the late use-complete of slot 24's use (uid slot-item-41) on uid slot-item-41 "
                           "(count 0), which the remove had spent here n=1"));
    refill();
    CHECK(same_state(now_state(), host) && count_logs_since(before, "refill_return_fix:") == 2 && !impact_result);

    install_use("a use without a bullet, the remove before the use, with no take or refill");
    command();
    init_use();
    remove_slot();
    use();
    CHECK(used_runs == 0 && ended() && same_state(now_state(), host_unrefilled) && host_unrefilled.party == FK_PARTY);
}
static void test_use_late_targets(void) {
    outcome host = host_state(SLOT_ONLY), host_alt = host_state(WITH_ALTERNATE);
    install_use("a late use on the alternate item");
    equip_in(23, &w.other_item);
    alternate_source = &w.other_item;
    command();
    init_use();
    remove_slot();
    CHECK(source_item() == &w.other_item);
    use();
    CHECK(used_runs == 0 && FO(int, &w.other_stack, FK_STACK_COUNT) == 2 && strstr(last_log(), "slot 24's use (uid slot-item-41) on uid other-item-7 (count 2)") &&
          ended());
    alternate_source = NULL;
    refill();
    CHECK(same_state(now_state(), host_alt));

    install_use("a late use on the refilled item");
    command();
    remove_slot();
    refill();
    init_use();
    use();
    CHECK(used_runs == 0 && strstr(last_log(), "on uid refill-item-9 (count 1)") && ended() && same_state(now_state(), host));

    install_use("an attack with two results, the late use presenting the second");
    command();
    init_use();
    FO(size_t, &w.results, FK_ARRAY_LENGTH) = 2;
    FO(void *, &w.results, FK_ARRAY_DATA + sizeof(void *)) = &w.own_result2;
    CHECK(wl3_rrf_result_of(&w.attack, &w.own_result) && wl3_rrf_result_of(&w.attack, &w.own_result2) &&
          !wl3_rrf_result_of(&w.attack, &w.result));
    remove_slot();
    fk_attack_at(&w.attack, 1);
    CHECK(set_count_calls == 1 && used_runs == 0 && ended() && strstr(last_log(), "skipped the late use-complete of slot 24's use"));
    refill();
    CHECK(same_state(now_state(), host));

    install_use("a late use with no ability left");
    command();
    init_use();
    remove_slot();
    take();
    ability_removed();
    use();
    CHECK(plays == 0 && used_runs == 0 && live() == 1);
    refill_lands();
    CHECK(same_state(now_state(), host));
    clock_now += WL3_RRF_BOUND_MS + 1u;
    (void)unequip_by(0xCC9F74u, 23);
    CHECK(ended() && strstr(last_log(), "(uid slot-item-41, spent, before its late use-complete): older than"));
}
static void test_use_normal_order(void) {
    int before;
    outcome host = host_state(SLOT_ONLY);
    install_use("a use without a bullet before the remove");
    before = logs;
    command();
    init_use();
    use();
    CHECK(used_runs == 1 && item_count() == 0 && ended());
    remove_slot();
    refill();
    CHECK(set_count_calls == 0 && same_state(now_state(), host) && logs == before);
    install_use("a use without a bullet, the area routes");
    command_area();
    CHECK(commanded_mark(&w.attack));
    init_use();
    use();
    CHECK(used_runs == 1 && ended());
    install_use("the area route with a throw angle");
    command_throw();
    CHECK(commanded_mark(&w.attack));
    install_use("the area spawn route");
    command_spawn();
    CHECK(commanded_mark(&w.attack));
    install_use("the area routes don't drop a command while the user is attacking");
    still_attacking = true;
    command_area();
    CHECK(commanded_mark(&w.attack));
}
/* An ability whose target is out of range comes as RpcCommandAbilityMoveAndMeleeAttack: the attack, then a move to run
 * first. */
static void test_use_move_and_melee(void) {
    outcome host = host_state(SLOT_ONLY);
    install_use("a use by the move-and-melee route, the remove before the use");
    command_melee();
    CHECK(commanded_mark(&w.attack) && actions_now() == 2 && action_at(0) == &w.attack && action_at(1) == &w.move);
    init_use();
    remove_slot();
    use();
    CHECK(set_count_calls == 1 && used_runs == 0 && ended() && strstr(last_log(), "skipped the late use-complete of slot 24's use"));
    refill();
    CHECK(same_state(now_state(), host));

    install_use("a use by the move-and-melee route before the remove");
    command_melee();
    init_use();
    use();
    CHECK(used_runs == 1 && ended());
    remove_slot();
    refill();
    CHECK(set_count_calls == 0 && same_state(now_state(), host));

    install_use("the move-and-melee route's command dropped here, the move's field at the attack's ability offset naming the "
                "ability, then the remove");
    still_attacking = true;
    FO(void *, &w.move, FK_ATTACK_ABILITY) = &w.ability;
    command_melee();
    CHECK(commanded_mark(NULL) && actions_now() == 1 && action_at(0) == &w.move);
    remove_slot();
    refill();
    CHECK(set_count_calls == 1 && ended() && same_state(now_state(), host));
}
static void test_use_never_reached(void) {
    int before;
    outcome host = host_state(SLOT_ONLY), control = late_state(LANDS_NEVER, SLOT_ONLY);
    install_use("a command dropped here (still attacking), then the remove");
    CHECK(control.party == FK_PARTY && control.refill == 1 && host.party == FK_PARTY - 1);
    still_attacking = true;
    before = logs;
    command();
    CHECK(commanded_mark(NULL) && handles_live == handles_at_start + 2 && actions_now() == 0);
    remove_slot();
    CHECK(set_count_calls == 1 && item_count() == 0 && party_count() == FK_PARTY && ended());
    CHECK(same(last_log(), "refill_return_fix: guestB slot 24's remove (RpcRemoveItem) came before this peer's use of its item (uid "
                           "slot-item-41): spent it here, count 1->0, as on the host, and this peer queued no use of it n=1"));
    refill();
    CHECK(same_state(now_state(), host) && count_logs_since(before, "refill_return_fix:") == 1);

    install_use("the queued use cleared by a later command, then a use of the refilled item");
    command();
    remove_slot();
    refill();
    CHECK(live() == 1 && first_live()->state == WL3_RRF_SPENT && same_state(now_state(), host));
    next_attack = &w.attack2;
    command();
    CHECK(live() == 2 && actions_now() == 1 && action_at(0) == &w.attack2);
    {
        wl3_rrf_mark *second = wl3_rrf_pending_item(&marks, &w.refill_item);
        CHECK(second && second->kind == WL3_RRF_COMMAND && second->action == &w.attack2);
    }
    fk_init(&w.attack2);
    fk_attack(&w.attack2);
    CHECK(used_runs == 1 && FO(int, &w.refill_stack, FK_STACK_COUNT) == 0 && live() == 1 && first_live()->action == &w.attack);
    clock_now += WL3_RRF_BOUND_MS + 1u;
    remove_slot();
    CHECK(ended() && set_count_calls == 1);

    install_use("the queued use timed out (no Attack), then a later use of another slot's item");
    command();
    init_use();
    remove_slot();
    equip_in(23, &w.other_item);
    FO(void *, &w.source, FK_SOURCE_ITEM) = &w.other_item;
    next_attack = &w.attack2;
    command();
    fk_init(&w.attack2);
    fk_attack(&w.attack2);
    CHECK(used_runs == 1 && FO(int, &w.other_stack, FK_STACK_COUNT) == 1 && live() == 1 && first_live()->state == WL3_RRF_SPENT);
    clock_now += WL3_RRF_BOUND_MS + 1u;
    (void)unequip_by(0xCCC8A4u, 25);
    CHECK(ended());
}
static void test_use_two_in_flight(void) {
    outcome host;
    world_reset();
    play_entry = model_play;
    used_entry = model_used;
    model_play(&w.ability, &w.own_result, NULL);
    (void)model_unequip(&w.equipment, FK_SLOT, false, NULL, NULL);
    refill();
    model_play(&w.ability, &w.own_result2, NULL);
    (void)model_unequip(&w.equipment, FK_SLOT, false, NULL, NULL);
    host = now_state();
    install_use("two uses of the slot in flight, both late");
    CHECK(host.party == FK_PARTY - 1 && host.item == 0 && host.refill == 0 && !host.slot);
    command();
    remove_slot();
    refill();
    next_attack = &w.attack2;
    command();
    CHECK(live() == 2);
    init_use();
    use();
    CHECK(used_runs == 0 && FO(int, &w.refill_stack, FK_STACK_COUNT) == 1 && live() == 1);
    fk_init(&w.attack2);
    remove_slot();
    fk_attack(&w.attack2);
    CHECK(used_runs == 0 && ended() && same_state(now_state(), host));

    install_use("two uses of the slot, the second dropped while the first still plays");
    command();
    remove_slot();
    refill();
    still_attacking = true;
    next_attack = &w.attack2;
    command();
    CHECK(live() == 2 && wl3_rrf_pending_item(&marks, &w.refill_item) && !wl3_rrf_pending_item(&marks, &w.refill_item)->action);
    init_use();
    use();
    CHECK(used_runs == 0 && FO(int, &w.refill_stack, FK_STACK_COUNT) == 1);
    remove_slot();
    CHECK(ended() && same_state(now_state(), host));
}
static void test_use_snapshot(void) {
    install_use("the queued attack after a turn action");
    add_turn = true;
    command();
    CHECK(actions_now() == 2 && action_at(0) == &w.turn && commanded_mark(&w.attack));
    install_use("a dropped command beside a running attack of the same ability");
    FO(void *, &w.attack, FK_ATTACK_ABILITY) = &w.ability;
    add_action(&w.attack);
    still_attacking = true;
    next_attack = &w.attack2;
    command();
    CHECK(actions_now() == 1 && commanded_mark(NULL));
    install_use("other actions and other abilities' attacks, more than the snapshot holds");
    FO(size_t, &w.action_array, FK_ARRAY_LENGTH) = 2 * ACTIONS_SEEN + 4;
    FO(void *, &w.attack2, FK_ATTACK_ABILITY) = &w.decoy;
    for (int i = 0; i <= ACTIONS_SEEN; ++i) {
        add_action(&w.turn);
        add_action(&w.attack2);
    }
    command();
    CHECK(commanded_mark(&w.attack) && actions_now() == 1);
    install_use("more of the ability's attacks than the snapshot holds");
    FO(size_t, &w.action_array, FK_ARRAY_LENGTH) = ACTIONS_SEEN + 4;
    FO(void *, &w.attack2, FK_ATTACK_ABILITY) = &w.ability;
    for (int i = 0; i <= ACTIONS_SEEN; ++i) add_action(&w.attack2);
    command();
    CHECK(live() == 0 && actions_now() == 1 && action_at(0) == &w.attack);
    install_use("exactly the snapshot's attacks of the ability");
    FO(size_t, &w.action_array, FK_ARRAY_LENGTH) = ACTIONS_SEEN + 4;
    FO(void *, &w.attack2, FK_ATTACK_ABILITY) = &w.ability;
    for (int i = 0; i < ACTIONS_SEEN; ++i) add_action(&w.attack2);
    command();
    CHECK(commanded_mark(&w.attack));
}
static void test_use_not_marked(void) {
    outcome host = host_state(SLOT_ONLY), late = late_state(LANDS_AFTER_REMOVE, SLOT_ONLY);
    install_use("a ranged consumable: marked once, at its fire");
    set_class(&w.ability_template, &ranged_template_cls);
    command();
    CHECK(live() == 0 && actions_now() == 1);
    fire(&w.result);
    CHECK(live() == 1 && first_live()->kind == WL3_RRF_THROW && first_live()->result == &w.result);
    remove_slot();
    land();
    refill();
    CHECK(set_count_calls == 1 && used_runs == 0 && ended() && same_state(now_state(), host));

    install_use("the host");
    server_on = true;
    {
        int lookups = mob_ability_calls, ais = active_ai_calls;
        command();
        CHECK(live() == 0 && mob_ability_calls == lookups && active_ai_calls == ais && actions_now() == 1);
    }
    remove_slot();
    init_use();
    use();
    refill();
    CHECK(set_count_calls == 0 && used_runs == 1 && same_state(now_state(), late));
    install_use("a use out of a fight");
    FO(bool, &w.zone, FK_ZONE_IN_COMBAT) = false;
    command();
    CHECK(live() == 0);
    install_use("a use that isn't the slot's last");
    FO(int, &w.stack, FK_STACK_COUNT) = 2;
    command();
    CHECK(live() == 0);
    install_use("a non-consumable usable");
    FO(bool, &w.item_template, FK_CONSUMABLE) = false;
    command();
    CHECK(live() == 0);
    install_use("an item in no usable slot");
    FO(int, &w.item, FK_ITEM_SLOT) = 1;
    {
        int ais = active_ai_calls;
        command();
        CHECK(live() == 0 && active_ai_calls == ais && actions_now() == 1);
    }
    install_use("an ability source that isn't an ItemAbilitySource");
    set_class(&w.source, &other_cls);
    command();
    CHECK(live() == 0);
    install_use("a hash with no ability");
    attack_detour(&w.netai, 5, NULL, false, NULL, false, 0, NULL);
    CHECK(live() == 0 && actions_now() == 0);
    install_use("a user that is gone");
    FO(void *, &w.mob, FK_NATIVE) = NULL;
    command();
    CHECK(live() == 0);
    install_use("an NPC's use, and 2P guest A");
    set_class(&w.mob, &npc_cls);
    local_faction = 1;
    command();
    remove_slot();
    CHECK(strstr(last_log(), "refill_return_fix: guestA slot 24's remove (RpcRemoveItem) came before this peer's use of its item") != NULL);
    init_use();
    use();
    refill();
    CHECK(used_runs == 0 && ended() && same_state(now_state(), host));
    install_use("the fix off");
    inactive_feature = "refill_return_fix";
    {
        int lookups = mob_ability_calls;
        command();
        CHECK(live() == 0 && mob_ability_calls == lookups && actions_now() == 1);
    }
    remove_slot();
    init_use();
    use();
    refill();
    CHECK(used_runs == 1 && same_state(now_state(), late));
    install_use("the fix turned off on this peer (LOCAL TEST bypass)");
    CHECK(wl3_rrf_debug_bypass(1) == 1);
    command();
    CHECK(live() == 0);
}
static void test_debug_bypass(void) {
    outcome host = host_state(SLOT_ONLY), late = late_state(LANDS_AFTER_REMOVE, SLOT_ONLY);
    install("the LOCAL TEST bypass outside a local test with DebugHooks");
    local_test_on = false;
    CHECK(wl3_rrf_debug_bypass(1) == -1 && wl3_rrf_debug_bypass(-1) == -1 && !bypass);
    local_test_on = true;
    debug_hooks_on = false;
    CHECK(wl3_rrf_debug_bypass(1) == -1 && !bypass);
    debug_hooks_on = true;
    CHECK(wl3_rrf_debug_bypass(-1) == 0);

    install("the LOCAL TEST bypass on: a late landing keeps the base game's count");
    fire(&w.result);
    CHECK(live() == 1 && wl3_rrf_debug_bypass(1) == 1 && live() == 0 && handles_live == handles_at_start && !handle_errors);
    CHECK(same(last_log(), "refill_return_fix LOCAL TEST bypass=1 (this peer keeps the base game's order for a usable slot's last "
                           "consumable: no mark, spend or skip)"));
    fire(&w.result);
    remove_slot();
    land();
    refill();
    CHECK(live() == 0 && set_count_calls == 0 && used_runs == 1 && same_state(now_state(), late) && late.party == FK_PARTY);

    install_use("the LOCAL TEST bypass on: a late use without a bullet keeps the base game's count");
    CHECK(wl3_rrf_debug_bypass(1) == 1);
    command();
    init_use();
    remove_slot();
    use();
    refill();
    CHECK(live() == 0 && set_count_calls == 0 && used_runs == 1 && same_state(now_state(), late));

    install("a redundant bypass off keeps a spent mark");
    fire(&w.result);
    remove_slot();
    CHECK(live() == 1 && first_live()->state == WL3_RRF_SPENT && wl3_rrf_debug_bypass(0) == 0 && live() == 1);
    land();
    refill();
    CHECK(set_count_calls == 1 && used_runs == 0 && ended() && same_state(now_state(), host));

    install("the LOCAL TEST bypass off again: the fix runs");
    CHECK(wl3_rrf_debug_bypass(1) == 1 && wl3_rrf_debug_bypass(0) == 0 && wl3_rrf_debug_bypass(-1) == 0 &&
          same(last_log(), "refill_return_fix LOCAL TEST bypass=0 (the fix marks, spends and skips on this peer again)"));
    fire(&w.result);
    remove_slot();
    land();
    refill();
    CHECK(set_count_calls == 1 && used_runs == 0 && ended() && same_state(now_state(), host));
}
static void test_use_other_unequips(void) {
    outcome late = late_state(LANDS_AFTER_REMOVE, SLOT_ONLY);
    install_use("an unequip that isn't the remove, the use pending");
    command();
    CHECK(unequip_by(0xCCC8A4u, FK_SLOT) && party_count() == FK_PARTY + 1 && set_count_calls == 0 && live() == 1);
    init_use();
    use();
    CHECK(used_runs == 1 && ended());
    refill();
    CHECK(same_state(now_state(), late));
    install_use("a pending use whose item is already at 0");
    command();
    FO(int, &w.stack, FK_STACK_COUNT) = 0;
    remove_slot();
    CHECK(set_count_calls == 0 && ended());
    install_use("a count that didn't drop at the remove");
    set_count_mode = FK_SET_COUNT_KEEPS;
    command();
    init_use();
    remove_slot();
    CHECK(party_count() == FK_PARTY + 1 && ended() && strstr(last_log(), "came before this peer's use of its item (uid slot-item-41), but its count didn't drop"));
    use();
    CHECK(used_runs == 1);
}
static void test_use_ends(void) {
    outcome host = host_state(SLOT_ONLY), late = late_state(LANDS_AFTER_REMOVE, SLOT_ONLY);
    install_use("the user gone before the remove (a load)");
    command();
    FO(void *, &w.mob, FK_NATIVE) = NULL;
    remove_slot();
    CHECK(set_count_calls == 0 && ended() && strstr(last_log(), "(uid slot-item-41, before its use or remove): the user is gone"));
    install_use("the user's fight over before the remove");
    command();
    FO(bool, &w.zone, FK_ZONE_IN_COMBAT) = false;
    remove_slot();
    CHECK(set_count_calls == 0 && ended() && strstr(last_log(), "before its use or remove): the user's fight is over"));
    init_use();
    use();
    refill();
    CHECK(same_state(now_state(), late));
    install_use("the user's fight over after the remove");
    command();
    remove_slot();
    FO(bool, &w.zone, FK_ZONE_IN_COMBAT) = false;
    refill();
    init_use();
    use();
    CHECK(used_runs == 0 && ended() && same_state(now_state(), host));
    install_use("the bound, passed before the remove");
    command();
    clock_now += WL3_RRF_BOUND_MS + 1u;
    remove_slot();
    CHECK(set_count_calls == 0 && ended());
    install_use("the bound, reached at the late use");
    command();
    remove_slot();
    clock_now += WL3_RRF_BOUND_MS;
    init_use();
    use();
    CHECK(used_runs == 0 && ended());
    install_use("a newer command from the slot");
    command();
    next_attack = &w.attack2;
    command();
    CHECK(commanded_mark(&w.attack2) && handles_live == handles_at_start + 3);
}
static void test_use_full_table(void) {
    static fake_obj users[WL3_RRF_MARKS + 1], netais[WL3_RRF_MARKS + 1];
    install_use("a full table of commands");
    for (unsigned i = 0; i <= WL3_RRF_MARKS; ++i) {
        users[i] = w.mob;
        FO(void *, &netais[i], FK_NETAI_MOB) = &users[i];
        next_attack = i % 2 ? &w.attack2 : &w.attack;
        clock_now += 10;
        attack_detour(&netais[i], FK_HASH, NULL, false, NULL, false, 0, NULL);
    }
    CHECK(live() == WL3_RRF_MARKS && handles_live == handles_at_start + 3 * (int)WL3_RRF_MARKS && !handle_errors);
    CHECK(!wl3_rrf_pending_of_slot(&marks, &users[0], FK_SLOT) && wl3_rrf_pending_of_slot(&marks, &users[1], FK_SLOT) &&
          wl3_rrf_pending_of_slot(&marks, &users[WL3_RRF_MARKS], FK_SLOT));
}
static int raise_commands;
static void raising_command(void *network_ai, int32_t hash, void *target, bool ambush, void *position, bool lucky, uint64_t on_complete,
                            const MethodInfo *m) {
    model_attack_command(network_ai, hash, target, ambush, position, lucky, on_complete, m);
    ++raise_commands;
    raise_managed();
}
static void test_use_layer(void) {
    bool threw = false;
    install_use("the command through a layer");
    CHECK((inner_of = wl3_rrf_wrap(&counting, outer_commanded)) == &inner);
    commands_seen = 0;
    command();
    CHECK(commands_seen == 1 && marks_when_told == 1 && command_seen.mob == &w.mob && command_seen.item == &w.item && command_seen.action == &w.attack &&
          command_seen.slot == FK_SLOT && command_seen.count == 1 && !command_seen.ranged && commanded_mark(&w.attack));
    FO(int, &w.stack, FK_STACK_COUNT) = 2;
    next_attack = &w.attack2;
    command();
    CHECK(commands_seen == 2 && command_seen.count == 2 && command_seen.action == &w.attack2 && live() == 0);
    FO(int, &w.stack, FK_STACK_COUNT) = 1;
    set_class(&w.ability_template, &ranged_template_cls);
    command();
    CHECK(commands_seen == 3 && command_seen.ranged && live() == 0);
    set_class(&w.ability_template, NULL);
    server_on = true;
    next_attack = &w.attack;
    command();
    CHECK(commands_seen == 4 && command_seen.action == &w.attack && live() == 0);
    server_on = false;
    still_attacking = true;
    command();
    CHECK(commands_seen == 5 && !command_seen.action && commanded_mark(NULL));
    attack_original = raising_command;
    __try {
        command();
    } __except (GetExceptionCode() == MANAGED_THROW ? EXCEPTION_EXECUTE_HANDLER : EXCEPTION_CONTINUE_SEARCH) {
        threw = true;
    }
    CHECK(threw && raise_commands == 1 && commands_seen == 5 && commanded_mark(NULL));
    inactive_feature = "refill_return_fix";
    attack_original = model_attack_command;
    command();
    CHECK(commands_seen == 5);
    outer = NULL;
}

static void test_descriptor(void) {
    scenario = "descriptor";
    CHECK(!strcmp(refill_return_fix.name, "refill_return_fix") && refill_return_fix.flags == 0 && refill_return_fix.post_init == post);
    CHECK(refill_return_fix.hook_count == 9 && refill_return_fix.offset_count == WL3_COUNT(offsets) && refill_return_fix.dependency_count == 1 &&
          !strcmp(refill_return_fix.dependencies[0], "ui_api") && !refill_return_fix.patch_count);
    CHECK(hooks[0].detour == (void *)fire_detour && hooks[1].detour == (void *)play_detour && hooks[2].detour == (void *)used_detour &&
          hooks[3].detour == (void *)unequip_detour);
    CHECK(hooks[4].detour == (void *)attack_detour && hooks[5].detour == (void *)area_detour && hooks[6].detour == (void *)throw_detour &&
          hooks[7].detour == (void *)spawn_detour && hooks[8].detour == (void *)melee_detour);
    CHECK(hooks[4].site.rva == 0x9413F0u && hooks[5].site.rva == 0x940CF0u && hooks[6].site.rva == 0x940AB0u && hooks[7].site.rva == 0x940F60u &&
          hooks[8].site.rva == 0x941620u);
    CHECK(inner.rpc_fire_bullet == fire_body && inner.play_impact_effects == play_body && inner.on_item_used == used_body &&
          inner.on_client_unequip == unequip_body);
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
        printf("SKIP refill_return_fix hook windows: no GameAssembly.dll given\n");
        return;
    }
    if (fopen_s(&f, path, "rb") || !f) {
        printf("FAIL refill_return_fix: cannot open %s\n", path);
        ++failures;
        return;
    }
    for (size_t i = 0; i < WL3_COUNT(hooks); ++i) {
        const wl3_site *s = &hooks[i].site;
        CHECK(s->length <= sizeof(bytes) && hooks[i].stolen >= 5 && hooks[i].stolen <= s->length && !s->mask && !s->fixup_count);
        CHECK(read_image(f, s->rva, bytes, s->length) && !memcmp(bytes, s->expected, s->length));
    }
    fclose(f);
    printf("PASS refill_return_fix hook windows: %zu sites (Mob.RpcFireBullet, AbilityInstance.PlayImpactEffects, "
           "ItemInstance_Usable.OnItemUsed, Equipment.OnClientUnequip, NetworkAI.RpcCommandAbilityAttack, RpcCommandAbilityAreaAttack, "
           "RpcCommandAbilityAreaAttackWithThrow, RpcCommandAbilityAreaSpawn, RpcCommandAbilityMoveAndMeleeAttack) match the image byte for "
           "byte\n",
           WL3_COUNT(hooks));
}

int main(int argc, char **argv) {
    test_mark_rule();
    test_age_rule();
    test_remove_and_use_rules();
    test_table();
    test_budget();
    test_lines();
    test_remove_first();
    test_remove_first_no_refill();
    test_late_targets();
    test_which_item();
    test_full_table();
    test_npc_and_2p();
    test_base_game_kept();
    test_unspent();
    test_ends();
    test_two_slots();
    test_layer();
    test_fire_observer();
    test_replay();
    test_raise();
    test_post();
    test_post_without_on_item_used();
    test_budgets_spent();
    test_command_rules();
    test_use_remove_first();
    test_use_late_targets();
    test_use_normal_order();
    test_use_move_and_melee();
    test_use_never_reached();
    test_use_two_in_flight();
    test_use_snapshot();
    test_use_not_marked();
    test_use_other_unequips();
    test_use_ends();
    test_use_full_table();
    test_use_layer();
    test_debug_bypass();
    test_descriptor();
    test_sites(argc > 1 ? argv[1] : NULL);
    if (failures) {
        printf("refill_return_fix tests: %d failures of %d checks\n", failures, checks);
        return 1;
    }
    printf("PASS refill_return_fix (%d checks): the mark, age, remove and use rules, the mark table, the budget and every line; on a "
           "guest the host's remove before the landing spends the thrown item and the late landing on it, the alternate item, the "
           "refilled item or no ability ends in the host's state (party 16), with or without a refill and when a set_Count handler "
           "raises; the landing first, an unequip with no throw or that isn't the remove, another slot, the host, out of a fight, "
           "not the last, a count that didn't drop and the fix off keep the base game's; the bound, the thrower gone, the fight's "
           "end and a newer fire end a mark, a newer fire not a spent one; a use without a bullet, marked at the host's command by "
           "the attack this peer queued for it, ends the same way after the remove and keeps the base game's in the normal order, a "
           "dropped command's mark ends at the remove and a cleared one at its bound, and a ranged consumable is marked once, at "
           "its fire; the LOCAL TEST bypass; a layer runs around the sites; the fire observer; the replay; post_init's "
           "refusals\n",
           checks);
    return 0;
}
