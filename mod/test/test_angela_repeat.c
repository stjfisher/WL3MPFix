/* angela_repeat: the real redirect and CheckAllCalls detour driven through a fake on-load pass. No native game code is
 * executed. */
#include "../src/features/angela_repeat.c"
#include <stdio.h>
#include <string.h>

static int errors;
#define CHECK(x) do { if (!(x)) { printf("FAIL angela_repeat line %d: %s\n", __LINE__, #x); ++errors; } } while (0)

static int active = 1, logs;
static const char *last_log;
int wl3_feature_active(const wl3_feature *f) { CHECK(f == &angela_repeat); return active; }
void wl3_log(const char *fmt, ...) { ++logs; last_log = fmt; }
Il2CppString *wl3_string_new(const char *s) { return (Il2CppString *)s; }

static const struct { const char *klass, *name; int argc; DWORD rva; } methods[] = {
    {"GlobalEventListener", "AddCallToList", 2, 0xB032A0}, {"InXileConditionals", "IsGlobalValue", 3, 0xAE8DB0},
    {"InXileConditionals", "IsQuestStarted", 1, 0xAEB860}, {"InXileScripts", "SetGlobalValue", 2, 0xB546B0},
    {"NetworkUtils", "get_IsServer", 0, 0x947750},         {"QuestPickerObject", "get_FilenameHash", 0, 0xA653D0},
};
static int moved_method = -1;
void *wl3_rva(DWORD rva) { return (void *)(0x7ff600000000ull + rva); }
Il2CppClass *wl3_class(const char *ns, const char *name) { CHECK(!strcmp(ns, "")); return (Il2CppClass *)name; }
const MethodInfo *wl3_method(Il2CppClass *klass, const char *name, int argc) {
    for (int i = 0; i < (int)WL3_COUNT(methods); ++i)
        if (!strcmp((const char *)klass, methods[i].klass) && !strcmp(name, methods[i].name) && argc == methods[i].argc)
            return (const MethodInfo *)&methods[i];
    return NULL;
}
void *wl3_method_pointer(const MethodInfo *m) {
    int i;
    if (!m) return NULL;
    i = (int)((const char *)m - (const char *)methods) / (int)sizeof(methods[0]);
    return wl3_rva(methods[i].rva + (i == moved_method ? 0x10u : 0u));
}

#define LORDS_HASH 0x5101
static int host, intro, flag, lords_started, flag_write_works = 1, reads, writes, quest_lookups;
static _Alignas(16) unsigned char listener[0x40], lords_quest[0x40];
static char angela_action, other_action;

static bool fake_is_global(Il2CppString *name, int op, int value, const MethodInfo *m) {
    const char *n = (const char *)name;
    (void)m; ++reads;
    CHECK(op == OPERATOR_EQUAL_TO);
    return (!strcmp(n, FLAG) ? flag : !strcmp(n, INTRO) ? intro : -1) == value;
}
static void fake_set_global(Il2CppString *name, int value, const MethodInfo *m) {
    (void)m; ++writes;
    CHECK(!strcmp((const char *)name, FLAG) && value == 1);
    if (flag_write_works) flag = value;
}
static bool fake_is_server(const MethodInfo *m) { (void)m; return host != 0; }
static int fake_filename_hash(void *quest, const MethodInfo *m) {
    (void)m; ++quest_lookups;
    CHECK(quest == lords_quest);
    return LORDS_HASH;
}
static bool fake_quest_started(int hash, const MethodInfo *m) { (void)m; CHECK(hash == LORDS_HASH); return lords_started != 0; }

/* One load's queue, highest priority first in the order the base game plays it. */
static int queue[4], queued;
static void fake_add_call(void *self, int priority, void *on_chosen, const MethodInfo *m) {
    (void)m;
    CHECK(self == listener && queued < 4);
    CHECK(priority == 1000 ? on_chosen == &angela_action : on_chosen == &other_action);
    queue[queued++] = priority;
}

/* The base game's CheckAllCalls, reduced to what the fix touches: the inlined Angela check, whose queue call is the
 * redirected one, then the La Perla check that reads the flag, then another call that is due (Charley's, priority 1). */
static int fame_or_unwelcome_guests_done = 1, flag_seen_by_la_perla;
static void fake_check_all(void *self, const MethodInfo *m) {
    (void)m;
    if (fame_or_unwelcome_guests_done && (flag == 0 || !lords_started)) add_call_redirect(self, 1000, &angela_action, NULL);
    flag_seen_by_la_perla = flag;
    fake_add_call(self, 1, &other_action, NULL);
}

static void campaign(int is_host, int heard_intro, int flag_value, int lords) {
    host = is_host; intro = heard_intro; flag = flag_value; lords_started = lords;
    reads = writes = quest_lookups = 0;
}
static int on_load_call(void) {
    queued = 0;
    check_all_detour(listener, NULL);
    return queued ? queue[0] : 0;
}
static void use_fakes(void) {
    check_all_original = fake_check_all; add_call_original = fake_add_call; is_global = fake_is_global;
    set_global = fake_set_global; is_server = fake_is_server; filename_hash = fake_filename_hash;
    quest_started = fake_quest_started;
}

static void repeat_skipped_and_flag_set_after_the_pass(void) {
    int before = logs;
    campaign(1, 1, 0, 1); /* heard on the world map: intro 1, flag 0, Lords of War started */
    CHECK(on_load_call() == 1 && queued == 1);
    CHECK(flag_seen_by_la_perla == 0);
    CHECK(flag == 1 && writes == 1);
    CHECK(logs == before + 1 && !strstr(last_log, "FAILED"));
    CHECK(on_load_call() == 1 && writes == 1 && logs == before + 1);
}

static int base_game_plays_angela(void) {
    int flag_before = flag;
    return on_load_call() == 1000 && queued == 2 && writes == 0 && flag == flag_before;
}

static void base_game_calls_kept(void) {
    int before = logs;
    campaign(1, 0, 0, 0); /* never heard: the first call plays */
    CHECK(base_game_plays_angela() && quest_lookups == 0);
    campaign(1, 0, 0, 1); /* Lords of War started some other way: still the first call */
    CHECK(base_game_plays_angela() && quest_lookups == 0);
    campaign(1, 1, 0, 0); /* cut off before node 32: the base game's re-offer */
    CHECK(base_game_plays_angela() && quest_lookups == 1);
    campaign(1, 1, 1, 0); /* flag set, Lords of War not started: the designed re-call */
    CHECK(base_game_plays_angela() && reads == 1 && quest_lookups == 0);
    CHECK(logs == before);
}

static void guest_and_inactive_run_the_original(void) {
    campaign(0, 1, 0, 1);
    CHECK(base_game_plays_angela() && reads == 0);
    campaign(1, 1, 0, 1); active = 0;
    CHECK(base_game_plays_angela() && reads == 0);
    active = 1;
}

static void missing_quest_reference_runs_the_original(void) {
    campaign(1, 1, 0, 1);
    *(void **)(listener + LISTENER_LORDS_OF_WAR) = NULL;
    CHECK(base_game_plays_angela() && quest_lookups == 0);
    *(void **)(listener + LISTENER_LORDS_OF_WAR) = lords_quest;
}

static void failed_write_is_logged(void) {
    int before = logs;
    campaign(1, 1, 0, 1); flag_write_works = 0;
    CHECK(on_load_call() == 1 && writes == 1 && flag == 0);
    CHECK(logs == before + 1 && strstr(last_log, "FAILED"));
    flag_write_works = 1;
}

static void stale_write_request_is_dropped(void) {
    campaign(1, 1, 0, 1); fame_or_unwelcome_guests_done = 0; flag_write_due = true;
    CHECK(on_load_call() == 1 && writes == 0 && flag == 0);
    fame_or_unwelcome_guests_done = 1;
}

static void sites(void) {
    const wl3_patch *p = &patches[0];
    int32_t rip, ctor, call, priority;
    CHECK(angela_repeat.flags == 0 && WL3_COUNT(patches) == 1 && WL3_COUNT(hooks) == 1);
    CHECK(p->site.rva == 0xB03C0A && p->kind == WL3_CALL && p->offset == 38 && p->length == 5);
    CHECK(p->callee == (void *)add_call_redirect && p->site.expected[38] == 0xe8 && p->site.length == 43);
    memcpy(&rip, p->site.expected + 3, 4); memcpy(&ctor, p->site.expected + 20, 4);
    memcpy(&call, p->site.expected + 39, 4); memcpy(&priority, p->site.expected + 31, 4);
    CHECK(0xB03C0A + 7 + (int64_t)rip == 0x3C1A1F8); /* Method$GlobalEventListener.DoRadio_AngelaDethFirstCall() */
    CHECK(0xB03C0A + 24 + (int64_t)ctor == 0x8E5320); /* System.Action constructor */
    CHECK(0xB03C0A + 43 + (int64_t)call == ADD_CALL_TO_LIST_RVA);
    CHECK(priority == 1000);
    CHECK(hooks[0].site.rva == 0xB03A80 && hooks[0].stolen == 6 && hooks[0].site.length == 32);
    CHECK(hooks[0].detour == (void *)check_all_detour && hooks[0].original_storage == (void *)&check_all_original);
    CHECK(offsets[0].expected == 0x30 && !strcmp(offsets[0].field, "QUEST_LordsOfWar"));
}

static void post_checks_every_method_address(void) {
    CHECK(post() == 1 && add_call_original == (add_call_fn)wl3_rva(0xB032A0) && set_global == (set_global_fn)wl3_rva(0xB546B0));
    for (moved_method = 0; moved_method < (int)WL3_COUNT(methods); ++moved_method) {
        add_call_original = NULL;
        CHECK(post() == 0 && add_call_original == (add_call_fn)wl3_rva(0xB032A0)); /* the redirect never calls NULL */
    }
    moved_method = -1;
}

int main(void) {
    *(void **)(listener + LISTENER_LORDS_OF_WAR) = lords_quest;
    use_fakes();
    repeat_skipped_and_flag_set_after_the_pass();
    base_game_calls_kept();
    guest_and_inactive_run_the_original();
    missing_quest_reference_runs_the_original();
    failed_write_is_logged();
    stale_write_request_is_dropped();
    sites();
    post_checks_every_method_address();
    printf("angela_repeat: %s (repeat skipped with the flag set after the pass, base-game calls kept, "
           "guest/inactive passthrough, failed write logged, site bytes, method address checks)\n", errors ? "FAIL" : "PASS");
    return errors ? 1 : 0;
}
