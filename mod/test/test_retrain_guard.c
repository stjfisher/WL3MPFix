/* retrain_guard: the real DoRetrainFX and OnClientStartFadeDown hooks around models of the base game's DoRetrainFX and
 * Pc.DoLevelUp, with the timer re-run every frame while it throws, as LifeCycleManager.LateUpdate re-runs it. */
#include "../src/features/retrain_guard.c"
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

static int errors, checks;
#define CHECK(x)                                                                 \
    do {                                                                         \
        ++checks;                                                                \
        if (!(x)) {                                                              \
            printf("FAIL retrain_guard line %d: %s\n", __LINE__, #x);           \
            ++errors;                                                            \
        }                                                                        \
    } while (0)

#define CAP 16
#define FRAMES 30
#define STATS_MOB 0x18u
enum { GENERIC_UNITY_SCENE = 0, LEVEL_LOAD = 1, SAVE_GAME_RESTORE = 2 };
_Static_assert(TRANSITION_SAVE_GAME_RESTORE == SAVE_GAME_RESTORE, "TransitionTypes.SaveGameRestore is 2 in dump.cs");

typedef struct {
    unsigned char raw[0x20 + CAP * sizeof(void *)];
} farray;
typedef struct {
    unsigned char raw[0x20];
    farray items;
} flist;
typedef struct {
    unsigned char raw[0x40];
} fobj;
typedef struct {
    unsigned char raw[0x400];
    fobj stats, identity;
    const char *display;
    int levelups;
} fpc;
typedef struct {
    unsigned char raw[0x40];
    const char *name;
} frecord;
typedef struct {
    unsigned char raw[0x80];
    flist pcs, records;
} ftrade;

static char native, trade_class_tag, game_class_tag, instance_tag, find_tag, remove_tag, clear_tag, object_class_tag;
static unsigned char game[0x80], manager[0x100], message[0x40], transition[0x40];
static flist party;
static ftrade trade, second_trade;
static farray found;
static int active = 1, local, logs, throws, removes, clears, originals, clears_before_original;
static bool game_missing, find_fails, remove_fails, clear_fails, layouts_ok = true, exports_ok = true;
static void *original_manager, *original_msg;
static char last_log[1024];

static void list_reset(flist *l) {
    memset(l, 0, sizeof(*l));
    F(void *, l, LIST_ITEMS) = &l->items;
    F(size_t, &l->items, ARRAY_LENGTH) = CAP;
}
static int count(flist *l) { return F(int, l, LIST_SIZE); }
static void *at(flist *l, int i) { return F(void *, &l->items, ARRAY_ITEMS + (size_t)i * sizeof(void *)); }
static void push(flist *l, void *o) {
    F(void *, &l->items, ARRAY_ITEMS + (size_t)count(l) * sizeof(void *)) = o;
    ++F(int, l, LIST_SIZE);
}

static void pc_init(fpc *pc, uint32_t net, int runtime, const char *display) {
    memset(pc, 0, sizeof(*pc));
    F(void *, pc, OBJECT_NATIVE) = &native;
    F(void *, &pc->stats, OBJECT_NATIVE) = &native;
    F(void *, &pc->stats, STATS_MOB) = pc;
    F(void *, pc, MOB_STATS) = &pc->stats;
    F(void *, pc, BEHAVIOUR_VIEW) = &pc->identity;
    F(uint32_t, &pc->identity, IDENTITY_NET_ID) = net;
    F(int, pc, PC_RUNTIME_ID) = runtime;
    pc->display = display;
}
/* What a load does to the old PC objects: Unity destroys them; the managed objects stay referenced. */
static void tear_down(fpc *pc) {
    F(void *, pc, OBJECT_NATIVE) = NULL;
    F(void *, &pc->stats, OBJECT_NATIVE) = NULL;
}
static void record_init(frecord *r, const char *name) {
    memset(r, 0, sizeof(*r));
    r->name = name;
    F(const char *, r, RECORD_NAME) = name;
}
static void trade_init(ftrade *t) {
    memset(t, 0, sizeof(*t));
    list_reset(&t->pcs);
    list_reset(&t->records);
    F(void *, t, TRADE_PCS) = &t->pcs;
    F(void *, t, TRADE_RECORDS) = &t->records;
}
static void find_trades(ftrade *a, ftrade *b) {
    memset(&found, 0, sizeof(found));
    F(size_t, &found, ARRAY_LENGTH) = 3;
    F(void *, &found, ARRAY_ITEMS) = a;
    F(void *, &found, ARRAY_ITEMS + 2 * sizeof(void *)) = b;
}

int wl3_feature_active(const wl3_feature *f) {
    (void)f;
    return active;
}
int wl3_local_faction(void) { return local; }
void wl3_log(const char *fmt, ...) {
    va_list a;
    va_start(a, fmt);
    vsnprintf(last_log, sizeof(last_log), fmt, a);
    va_end(a);
    ++logs;
}
int wl3_static_read(Il2CppClass *c, FieldInfo *f, void *out) {
    if (c != (Il2CppClass *)&game_class_tag || f != (FieldInfo *)&instance_tag) return 0;
    *(void **)out = game_missing ? NULL : game;
    return 1;
}
Il2CppClass *wl3_class(const char *ns, const char *name) {
    if (!strcmp(ns, "InXile.Trade") && !strcmp(name, "PartyMemberTrade")) return (Il2CppClass *)&trade_class_tag;
    if (!*ns && !strcmp(name, "Game")) return (Il2CppClass *)&game_class_tag;
    if (!strcmp(ns, "UnityEngine") && !strcmp(name, "Object")) return (Il2CppClass *)&object_class_tag;
    return NULL;
}
FieldInfo *wl3_static_field(Il2CppClass *c, const char *name) {
    return c == (Il2CppClass *)&game_class_tag && !strcmp(name, "instance") ? (FieldInfo *)&instance_tag : NULL;
}
const MethodInfo *wl3_method(Il2CppClass *c, const char *name, int argc) {
    return c == (Il2CppClass *)&object_class_tag && !strcmp(name, "FindObjectsOfType") && argc == 1 ? (const MethodInfo *)&find_tag : NULL;
}
int wl3_list_field_layout_ok(Il2CppClass *c, const char *field) {
    (void)c;
    (void)field;
    return layouts_ok;
}
static char type_tag, type_object_tag;
static const void *fake_class_type(Il2CppClass *c) { return c == (Il2CppClass *)&trade_class_tag ? &type_tag : NULL; }
static void *fake_type_object(const void *t) { return t == &type_tag ? &type_object_tag : NULL; }
FARPROC wl3_il2cpp_export(const char *name) {
    if (!exports_ok) return NULL;
    if (!strcmp(name, "il2cpp_class_get_type")) return (FARPROC)fake_class_type;
    if (!strcmp(name, "il2cpp_type_get_object")) return (FARPROC)fake_type_object;
    return NULL;
}
const MethodInfo *wl3_ui_method(void *o, const char *name, int argc) {
    if (!o) return NULL;
    if (!strcmp(name, "RemoveAt") && argc == 1) return (const MethodInfo *)&remove_tag;
    if (!strcmp(name, "Clear") && argc == 0) return (const MethodInfo *)&clear_tag;
    return NULL;
}
int wl3_ui_invoke_quiet(const MethodInfo *m, void *o, void **args, void **out) {
    if (m == (const MethodInfo *)&find_tag) {
        if (find_fails || o || args[0] != &type_object_tag) return 0;
        *out = &found;
        return 1;
    }
    if (m == (const MethodInfo *)&remove_tag) {
        flist *l = o;
        int i = *(int *)args[0], n = count(l);
        if (remove_fails || i < 0 || i >= n) return 0;
        for (; i + 1 < n; ++i) F(void *, &l->items, ARRAY_ITEMS + (size_t)i * sizeof(void *)) = at(l, i + 1);
        F(int, l, LIST_SIZE) = n - 1;
        ++removes;
        return 1;
    }
    if (m == (const MethodInfo *)&clear_tag) {
        if (clear_fails) return 0;
        F(int, (flist *)o, LIST_SIZE) = 0;
        ++clears;
        return 1;
    }
    return 0;
}
void wl3_ui_utf8(void *s, char *out, size_t n) { snprintf(out, n, "%s", s ? (const char *)s : ""); }

/* Pc.DoLevelUp: a null Mob.stats throws; Stats.RecalculateAllStatsPc throws on a PC a load tore down or whose Stats has
 * lost its Mob (modelled; the field's NRE doesn't say which field was null). */
static bool model_level_up(fpc *pc) {
    void *stats = F(void *, pc, MOB_STATS);
    if (!stats || !F(void *, pc, OBJECT_NATIVE) || !F(void *, stats, OBJECT_NATIVE) || !F(void *, stats, STATS_MOB)) return false;
    ++pc->levelups;
    return true;
}
/* PartyMemberTrade.DoRetrainFX (re/out/s10squad_retrain.c): a throw returns before the lists are cleared. */
static void model_do_retrain_fx(void *t, const MethodInfo *m) {
    flist *pcs = F(flist *, t, TRADE_PCS), *records = F(flist *, t, TRADE_RECORDS), *members;
    (void)m;
    for (int i = 0; i < count(pcs); ++i)
        if (!at(pcs, i) || !model_level_up(at(pcs, i))) {
            ++throws;
            return;
        }
    F(int, pcs, LIST_SIZE) = 0;
    if (count(records) > 0) {
        members = game_missing ? NULL : F(flist *, game, GAME_PCS);
        if (!members) {
            ++throws;
            return;
        }
        for (int r = 0; r < count(records); ++r)
            for (int p = 0; p < count(members); ++p) {
                frecord *record = at(records, r);
                fpc *member = at(members, p);
                if (!record || !member) {
                    ++throws;
                    return;
                }
                if (strcmp(record->name, member->display)) continue;
                if (!model_level_up(member)) {
                    ++throws;
                    return;
                }
                break;
            }
    }
    F(int, records, LIST_SIZE) = 0;
}
static int run_timer_with(ftrade *t, fx_fn timer) {
    int thrown = 0;
    for (int frame = 0; frame < FRAMES; ++frame) {
        int before = throws;
        timer(t, NULL);
        if (throws == before) break;
        ++thrown;
    }
    return thrown;
}
static int run_timer(ftrade *t) { return run_timer_with(t, fx_detour); }

static void fake_fade(void *m, void *msg, const MethodInfo *method) {
    (void)method;
    ++originals;
    original_manager = m;
    original_msg = msg;
    clears_before_original = clears;
}
static void deliver(void *msg) {
    originals = 0;
    clears_before_original = -1;
    original_manager = original_msg = NULL;
    fade_detour(manager, msg, NULL);
}
static void fade(int type) {
    memset(message, 0, sizeof(message));
    memset(transition, 0, sizeof(transition));
    F(void *, message, FADE_TO) = transition;
    F(int, transition, TRANSITION_TYPE) = type;
    deliver(message);
}
static bool original_ran_once(void) { return originals == 1 && original_manager == manager && original_msg == message; }

static void expect_named(char *out, size_t cap, const char *prefix, const char *const *entries, size_t dropped) {
    size_t n = (size_t)snprintf(out, cap, "%s (", prefix);
    for (size_t i = 0; i < dropped && i < WL3_RG_NAMED; ++i) n += (size_t)snprintf(out + n, cap - n, "%s%s", i ? ", " : "", entries[i]);
    if (dropped > WL3_RG_NAMED) n += (size_t)snprintf(out + n, cap - n, ", %zu more", dropped - WL3_RG_NAMED);
    snprintf(out + n, cap - n, ")");
}

static fpc ajax, nova, lucia, stale;
static frecord kwon_record, ajax_record;

static void scene(void) {
    active = 1;
    local = 0;
    game_missing = find_fails = remove_fails = clear_fails = false;
    layouts_ok = exports_ok = true;
    logs = throws = removes = clears = originals = 0;
    last_log[0] = 0;
    lines_written = 0;
    memset(game, 0, sizeof(game));
    list_reset(&party);
    F(void *, game, GAME_PCS) = &party;
    pc_init(&ajax, 3001, 0, "Ajax");
    pc_init(&nova, 3002, 1, "Nova");
    pc_init(&lucia, 3003, 3, "Lucia Wesson");
    pc_init(&stale, 3438, 2, "Alexandra");
    tear_down(&stale);
    push(&party, &ajax);
    push(&party, &nova);
    push(&party, &lucia);
    record_init(&kwon_record, "Kwon");
    record_init(&ajax_record, "Ajax");
    trade_init(&trade);
    trade_init(&second_trade);
    memset(&found, 0, sizeof(found));
    trade_class = (Il2CppClass *)&trade_class_tag;
    game_class = (Il2CppClass *)&game_class_tag;
    game_instance = (FieldInfo *)&instance_tag;
    find_all_m = (const MethodInfo *)&find_tag;
    class_type = fake_class_type;
    type_object = fake_type_object;
    fx_original = model_do_retrain_fx;
    fade_original = fake_fade;
}

static void test_stale_entry_storms_without_the_guard_only(void) {
    scene();
    active = 0;
    push(&trade.pcs, &stale);
    CHECK(run_timer(&trade) == FRAMES);
    CHECK(count(&trade.pcs) == 1);

    scene();
    push(&trade.pcs, &stale);
    CHECK(run_timer(&trade) == 0);
    CHECK(count(&trade.pcs) == 0 && count(&trade.records) == 0);
    CHECK(stale.levelups == 0 && ajax.levelups == 0);
    CHECK(logs == 1 && strstr(last_log, "retrain_guard: dropped 1 of 1 retrained characters (netId=3438 runtime=2 destroyed)"));
    CHECK(strstr(last_log, "0 of 0 retrained character records"));
}

static void test_live_party_member_keeps_its_fanfare(void) {
    scene();
    push(&trade.pcs, &nova);
    CHECK(run_timer(&trade) == 0);
    CHECK(nova.levelups == 1 && count(&trade.pcs) == 0);
    CHECK(logs == 0);
}

static void test_live_pc_outside_the_party_storms_without_the_guard_only(void) {
    fpc outsider;
    scene();
    active = 0;
    pc_init(&outsider, 4001, 7, "Outsider");
    F(void *, &outsider.stats, STATS_MOB) = NULL;
    push(&trade.pcs, &outsider);
    CHECK(run_timer(&trade) == FRAMES);

    scene();
    pc_init(&outsider, 4001, 7, "Outsider");
    F(void *, &outsider.stats, STATS_MOB) = NULL;
    push(&trade.pcs, &outsider);
    CHECK(run_timer(&trade) == 0);
    CHECK(count(&trade.pcs) == 0 && outsider.levelups == 0);
    CHECK(strstr(last_log, "dropped 1 of 1 retrained characters (netId=4001 runtime=7 not in Game.pcs)"));
}

static void test_each_reason_is_dropped_and_named(void) {
    static const char *const named[] = {"netId=3438 runtime=2 destroyed", "netId=0 runtime=-1 empty slot", "netId=4001 runtime=7 not in Game.pcs",
                                        "netId=4002 runtime=8 no Stats", "netId=4003 runtime=9 no Stats"};
    fpc outsider, no_stats, dead_stats;
    char expected[512];
    scene();
    pc_init(&outsider, 4001, 7, "Outsider");
    pc_init(&no_stats, 4002, 8, "No Stats");
    pc_init(&dead_stats, 4003, 9, "Dead Stats");
    F(void *, &no_stats, MOB_STATS) = NULL;
    F(void *, &dead_stats.stats, OBJECT_NATIVE) = NULL;
    push(&party, &no_stats);
    push(&party, &dead_stats);
    push(&trade.pcs, &stale);
    push(&trade.pcs, &ajax);
    push(&trade.pcs, NULL);
    push(&trade.pcs, &outsider);
    push(&trade.pcs, &no_stats);
    push(&trade.pcs, &lucia);
    push(&trade.pcs, &dead_stats);
    CHECK(run_timer(&trade) == 0);
    CHECK(ajax.levelups == 1 && lucia.levelups == 1);
    CHECK(outsider.levelups == 0 && no_stats.levelups == 0 && dead_stats.levelups == 0);
    CHECK(count(&trade.pcs) == 0 && removes == 5);
    expect_named(expected, sizeof(expected), "dropped 5 of 7 retrained characters", named, 5);
    CHECK(strstr(last_log, expected));
}

static void test_kept_entries_stay_in_order(void) {
    scene();
    push(&trade.pcs, &nova);
    push(&trade.pcs, &stale);
    push(&trade.pcs, &ajax);
    prune(&trade);
    CHECK(count(&trade.pcs) == 2 && at(&trade.pcs, 0) == &nova && at(&trade.pcs, 1) == &ajax);
}

static void test_records_keep_matches_and_drop_empty_slots(void) {
    scene();
    push(&trade.records, &ajax_record);
    push(&trade.records, NULL);
    push(&trade.records, &kwon_record);
    CHECK(run_timer(&trade) == 0);
    CHECK(ajax.levelups == 1);
    CHECK(count(&trade.records) == 0);
    CHECK(strstr(last_log, "dropped 0 of 0 retrained characters and 1 of 3 retrained character records (\"\" empty slot)"));
}

static void test_without_game_both_lists_are_dropped(void) {
    scene();
    game_missing = true;
    push(&trade.pcs, &nova);
    push(&trade.records, &ajax_record);
    CHECK(run_timer(&trade) == 0);
    CHECK(nova.levelups == 0 && ajax.levelups == 0);
    CHECK(strstr(last_log, "dropped 1 of 1 retrained characters (netId=3002 runtime=1 no Game.pcs) and 1 of 1 retrained character records "
                           "(\"Ajax\" no Game.pcs)"));
}

static void test_records_go_while_a_party_member_cant_level_up(void) {
    scene();
    tear_down(&nova);
    push(&trade.records, &ajax_record);
    push(&trade.pcs, &ajax);
    CHECK(run_timer(&trade) == 0);
    CHECK(ajax.levelups == 1);
    CHECK(strstr(last_log, "(\"Ajax\" Game.pcs holds a character that can't level up)"));
}

static void test_failed_removal_is_logged(void) {
    scene();
    remove_fails = true;
    push(&trade.pcs, &stale);
    prune(&trade);
    CHECK(count(&trade.pcs) == 1);
    CHECK(strstr(last_log, "1 could not be removed (List.RemoveAt failed), so DoRetrainFX can still throw"));
}

static void test_line_cap(void) {
    scene();
    for (unsigned i = 0; i < WL3_RG_LOG_LIMIT + 5; ++i) {
        push(&trade.pcs, &stale);
        prune(&trade);
    }
    CHECK(logs == (int)WL3_RG_LOG_LIMIT);
    CHECK(strstr(last_log, "; later lines like this are dropped"));
    CHECK(count(&trade.pcs) == 0);
}

static void test_clear(void) {
    scene();
    find_trades(&trade, &second_trade);
    push(&trade.pcs, &stale);
    push(&trade.records, &kwon_record);
    push(&second_trade.pcs, &stale);
    push(&second_trade.pcs, &ajax);
    CHECK(wl3_retrain_guard_clear(WL3_RG_ON_SKIPPED_SCREEN) == 1);
    CHECK(count(&trade.pcs) == 0 && count(&trade.records) == 0 && count(&second_trade.pcs) == 0);
    CHECK(logs == 1 && !strcmp(last_log, "retrain_guard: the host skips the squad screen after a load: cleared the retrain lists its "
                                         "DoStartPartyTrade would have emptied (retrained characters=3, character records=1, "
                                         "PartyMemberTrade=2)"));

    scene();
    find_trades(&trade, NULL);
    CHECK(wl3_retrain_guard_clear(WL3_RG_ON_SKIPPED_SCREEN) == 1 && logs == 0);
    CHECK(wl3_retrain_guard_clear(WL3_RG_ON_SAVE_LOAD) == 1 && logs == 1 &&
          strstr(last_log, "on this host (retrained characters=0, character records=0, PartyMemberTrade=1)"));
    scene();
    CHECK(wl3_retrain_guard_clear(WL3_RG_ON_SAVE_LOAD) == 1 && strstr(last_log, "(retrained characters=0, character records=0, PartyMemberTrade=0)"));

    scene();
    find_fails = true;
    CHECK(wl3_retrain_guard_clear(WL3_RG_ON_SKIPPED_SCREEN) == 0);
    CHECK(!strcmp(last_log, "retrain_guard: the host was about to skip the squad screen after a load, but the retrain lists could not be "
                            "cleared"));
    scene();
    find_trades(&trade, NULL);
    clear_fails = true;
    push(&trade.pcs, &stale);
    CHECK(wl3_retrain_guard_clear(WL3_RG_ON_SKIPPED_SCREEN) == 0 && logs == 1 && strstr(last_log, "could not be cleared"));
    scene();
    active = 0;
    CHECK(wl3_retrain_guard_clear(WL3_RG_ON_SKIPPED_SCREEN) == 0 && wl3_retrain_guard_clear(WL3_RG_ON_SAVE_LOAD) == 0 && logs == 0);
}

static void test_clear_lines_name_their_occasion(void) {
    const wl3_rg_cleared records_only = {1, 0, 2}, trades_only = {2, 0, 0};
    char text[320], tiny[24];
    CHECK(wl3_rg_format_clear(text, sizeof(text), WL3_RG_ON_SAVE_LOAD, true, NULL, false) > 0);
    CHECK(!strcmp(text, "a save is loading: cleared the retrain lists on this guest (retrained characters=0, character records=0, "
                        "PartyMemberTrade=0), so no character from before the load gets the retrain fanfare"));
    CHECK(wl3_rg_format_clear(text, sizeof(text), WL3_RG_ON_SKIPPED_SCREEN, true, &records_only, true) > 0);
    CHECK(strstr(text, "(retrained characters=0, character records=2, PartyMemberTrade=1)") && !strstr(text, "the load destroys") &&
          !strstr(text, "a save is loading"));
    CHECK(wl3_rg_format_clear(text, sizeof(text), WL3_RG_ON_SKIPPED_SCREEN, true, &trades_only, true) == 0 && text[0] == 0);
    CHECK(wl3_rg_format_clear(text, sizeof(text), WL3_RG_ON_SKIPPED_SCREEN, true, NULL, true) == 0 && text[0] == 0);
    CHECK(wl3_rg_format_clear(text, sizeof(text), WL3_RG_ON_SKIPPED_SCREEN, false, NULL, true) > 0 && !strstr(text, "the load destroys"));
    CHECK(wl3_rg_format_clear(text, sizeof(text), WL3_RG_ON_SAVE_LOAD, false, NULL, true) > 0 && strstr(text, "the load destroys"));
    CHECK(wl3_rg_format_clear(tiny, sizeof(tiny), WL3_RG_ON_SAVE_LOAD, true, NULL, true) == sizeof(tiny) - 1 && strlen(tiny) == sizeof(tiny) - 1);
    CHECK(wl3_rg_format_clear(NULL, sizeof(text), WL3_RG_ON_SAVE_LOAD, true, NULL, true) == 0);
    CHECK(wl3_rg_format_clear(text, 0, WL3_RG_ON_SAVE_LOAD, true, NULL, true) == 0);
}

static void test_save_load_clears_on_every_peer(void) {
    static const int peers[] = {0, 1, 232};
    for (size_t i = 0; i < sizeof(peers) / sizeof(peers[0]); ++i) {
        scene();
        local = peers[i];
        find_trades(&trade, NULL);
        push(&trade.pcs, &stale);
        fade(SAVE_GAME_RESTORE);
        CHECK(count(&trade.pcs) == 0 && clears_before_original == 2);
        CHECK(original_ran_once());
        CHECK(logs == 1 && strstr(last_log, "retrain_guard: a save is loading: cleared the retrain lists"));
        CHECK(strstr(last_log, local == 0 ? "on this host (retrained characters=1, character records=0, PartyMemberTrade=1)"
                                          : "on this guest (retrained characters=1, character records=0, PartyMemberTrade=1)"));
    }
}

static void test_other_transitions_keep_the_lists(void) {
    scene();
    find_trades(&trade, NULL);
    push(&trade.pcs, &stale);
    fade(LEVEL_LOAD);
    CHECK(count(&trade.pcs) == 1 && original_ran_once() && logs == 0);
    fade(GENERIC_UNITY_SCENE);
    CHECK(count(&trade.pcs) == 1 && original_ran_once());
    memset(message, 0, sizeof(message));
    deliver(message);
    CHECK(count(&trade.pcs) == 1 && original_ran_once());
    deliver(NULL);
    CHECK(count(&trade.pcs) == 1 && originals == 1 && original_manager == manager && original_msg == NULL);
}

static void test_inactive_feature_only_runs_the_original(void) {
    scene();
    active = 0;
    find_trades(&trade, NULL);
    push(&trade.pcs, &stale);
    fade(SAVE_GAME_RESTORE);
    CHECK(count(&trade.pcs) == 1 && original_ran_once() && logs == 0);
}

static void test_failed_clear_is_logged_and_the_load_goes_on(void) {
    scene();
    local = 232;
    find_fails = true;
    fade(SAVE_GAME_RESTORE);
    CHECK(original_ran_once());
    CHECK(strstr(last_log, "retrain_guard: a save is loading, but the retrain lists could not be cleared; DoRetrainFX still skips the characters "
                           "the load destroys"));
}

static void test_the_load_clear_alone_stops_the_storm(void) {
    scene();
    push(&trade.pcs, &stale);
    CHECK(run_timer_with(&trade, fx_original) == FRAMES);

    scene();
    find_trades(&trade, NULL);
    push(&trade.pcs, &stale);
    fade(SAVE_GAME_RESTORE);
    CHECK(run_timer_with(&trade, fx_original) == 0);
    CHECK(stale.levelups == 0);
}

static void test_entries_added_after_the_clear_keep_their_fanfare(void) {
    scene();
    find_trades(&trade, NULL);
    push(&trade.pcs, &stale);
    CHECK(wl3_retrain_guard_clear(WL3_RG_ON_SAVE_LOAD) == 1);
    CHECK(count(&trade.pcs) == 0);
    push(&trade.pcs, &lucia);
    CHECK(run_timer(&trade) == 0);
    CHECK(lucia.levelups == 1 && stale.levelups == 0 && count(&trade.pcs) == 0);
    CHECK(logs == 1);
}

static void test_verdicts(void) {
    wl3_rg_pc_facts f = {true, true, true, true};
    CHECK(wl3_rg_pc_verdict(f, WL3_RG_PARTY_OK) == WL3_RG_KEEP);
    CHECK(wl3_rg_pc_verdict(f, WL3_RG_PARTY_GAP) == WL3_RG_KEEP);
    CHECK(wl3_rg_pc_verdict(f, WL3_RG_PARTY_MISSING) == WL3_RG_NO_PARTY);
    f.has_stats = false;
    CHECK(wl3_rg_pc_verdict(f, WL3_RG_PARTY_OK) == WL3_RG_NO_STATS);
    f.in_party = false;
    CHECK(wl3_rg_pc_verdict(f, WL3_RG_PARTY_OK) == WL3_RG_NOT_IN_PARTY);
    f.alive = false;
    CHECK(wl3_rg_pc_verdict(f, WL3_RG_PARTY_OK) == WL3_RG_DESTROYED);
    CHECK(wl3_rg_pc_verdict(f, WL3_RG_PARTY_MISSING) == WL3_RG_DESTROYED);
    f.present = false;
    CHECK(wl3_rg_pc_verdict(f, WL3_RG_PARTY_OK) == WL3_RG_EMPTY);
    CHECK(wl3_rg_record_verdict(true, WL3_RG_PARTY_OK) == WL3_RG_KEEP);
    CHECK(wl3_rg_record_verdict(true, WL3_RG_PARTY_GAP) == WL3_RG_PARTY_HAS_GAP);
    CHECK(wl3_rg_record_verdict(true, WL3_RG_PARTY_MISSING) == WL3_RG_NO_PARTY);
    CHECK(wl3_rg_record_verdict(false, WL3_RG_PARTY_OK) == WL3_RG_EMPTY);
    CHECK(!strcmp(wl3_rg_verdict_text(WL3_RG_DESTROYED), "destroyed"));
}

static void test_party_state(void) {
    const wl3_rg_pc_facts sound = {true, true, true, true}, empty = {false, false, false, false}, destroyed = {true, false, true, true},
                          statless = {true, true, true, false};
    wl3_rg_pc_facts members[3] = {sound, sound, sound};
    CHECK(wl3_rg_party_state(members, 3, true) == WL3_RG_PARTY_OK);
    CHECK(wl3_rg_party_state(NULL, 0, true) == WL3_RG_PARTY_OK);
    CHECK(wl3_rg_party_state(members, 3, false) == WL3_RG_PARTY_MISSING);
    members[2] = empty;
    CHECK(wl3_rg_party_state(members, 3, true) == WL3_RG_PARTY_GAP);
    CHECK(wl3_rg_party_state(members, 2, true) == WL3_RG_PARTY_OK);
    members[2] = destroyed;
    CHECK(wl3_rg_party_state(members, 3, true) == WL3_RG_PARTY_GAP);
    members[0] = statless;
    members[2] = sound;
    CHECK(wl3_rg_party_state(members, 3, true) == WL3_RG_PARTY_GAP);
}

static void test_format_names_the_first_entries_only(void) {
    wl3_rg_dropped_pc pcs[WL3_RG_NAMED];
    char entries[WL3_RG_NAMED][40], prefix[80], expected[768], absent[40], text[768], tiny[40];
    const char *names[WL3_RG_NAMED];
    wl3_rg_line line;
    for (unsigned i = 0; i < WL3_RG_NAMED; ++i) {
        pcs[i].why = WL3_RG_DESTROYED;
        pcs[i].net = 100u + i;
        pcs[i].runtime = (int)i;
        snprintf(entries[i], sizeof(entries[i]), "netId=%u runtime=%u destroyed", 100u + i, i);
        names[i] = entries[i];
    }
    memset(&line, 0, sizeof(line));
    line.pcs = pcs;
    line.pcs_dropped = WL3_RG_NAMED + 3;
    line.pcs_total = WL3_RG_NAMED + 4;
    (void)wl3_rg_format(text, sizeof(text), &line);
    snprintf(prefix, sizeof(prefix), "dropped %u of %u retrained characters", WL3_RG_NAMED + 3, WL3_RG_NAMED + 4);
    expect_named(expected, sizeof(expected), prefix, names, line.pcs_dropped);
    CHECK(strstr(text, expected));
    snprintf(absent, sizeof(absent), "netId=%u", 100u + WL3_RG_NAMED);
    CHECK(!strstr(text, absent));
    CHECK(wl3_rg_format(tiny, sizeof(tiny), &line) == sizeof(tiny) - 1 && strlen(tiny) == sizeof(tiny) - 1);
}

static void test_post(void) {
    scene();
    CHECK(post() == 1);
    CHECK(find_all_m == (const MethodInfo *)&find_tag && game_instance == (FieldInfo *)&instance_tag);
    CHECK(strstr(last_log, "retrain_guard ready"));
    scene();
    layouts_ok = false;
    CHECK(post() == 0 && strstr(last_log, "retrain_guard post_init FAIL"));
    scene();
    exports_ok = false;
    CHECK(post() == 0);
}

static void test_declarations(void) {
    int fade_offsets = 0;
    _Static_assert(WL3_COUNT(hooks) == 2, "retrain_guard has the DoRetrainFX and OnClientStartFadeDown hooks");
    CHECK(hooks[0].site.rva == 0x2B8CD50 && hooks[0].stolen == 5 && hooks[0].detour == (void *)fx_detour &&
          hooks[0].original_storage == (void *)&fx_original);
    CHECK(hooks[1].site.rva == 0x9AA760 && hooks[1].stolen == 5 && hooks[1].detour == (void *)fade_detour &&
          hooks[1].original_storage == (void *)&fade_original);
    for (size_t i = 0; i < WL3_COUNT(offsets); ++i)
        fade_offsets += (!strcmp(offsets[i].klass, "GlobalEventInfo_TransitioningStartFadeDown") && !strcmp(offsets[i].field, "To") &&
                         offsets[i].expected == FADE_TO) +
                        (!strcmp(offsets[i].klass, "TransitionData") && !strcmp(offsets[i].field, "TransitionType") && offsets[i].expected == TRANSITION_TYPE);
    CHECK(fade_offsets == 2);
    CHECK(retrain_guard.flags == 0);
}

int main(void) {
    test_stale_entry_storms_without_the_guard_only();
    test_live_party_member_keeps_its_fanfare();
    test_live_pc_outside_the_party_storms_without_the_guard_only();
    test_each_reason_is_dropped_and_named();
    test_kept_entries_stay_in_order();
    test_records_keep_matches_and_drop_empty_slots();
    test_without_game_both_lists_are_dropped();
    test_records_go_while_a_party_member_cant_level_up();
    test_failed_removal_is_logged();
    test_line_cap();
    test_clear();
    test_clear_lines_name_their_occasion();
    test_save_load_clears_on_every_peer();
    test_other_transitions_keep_the_lists();
    test_inactive_feature_only_runs_the_original();
    test_failed_clear_is_logged_and_the_load_goes_on();
    test_the_load_clear_alone_stops_the_storm();
    test_entries_added_after_the_clear_keep_their_fanfare();
    test_verdicts();
    test_party_state();
    test_format_names_the_first_entries_only();
    test_post();
    test_declarations();
    if (errors) {
        printf("FAIL retrain_guard: %d of %d checks failed\n", errors, checks);
        return 1;
    }
    printf("PASS retrain_guard (%d checks): a stale retrain entry, or a live one outside the party, no longer throws every frame (the "
           "controls do); the save-load clear alone stops it too, on the host and both guests, and area travel keeps the lists; live party "
           "members keep their fanfare; each unsafe entry is dropped and named\n",
           checks);
    return 0;
}
