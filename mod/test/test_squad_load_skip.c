/* squad_load: the real stage hook on a valid three-seat load. */
#include "../src/features/squad_load.c"
#include <stdarg.h>
#include <stdio.h>

static int errors, checks;
#define CHECK(x)                                                                 \
    do {                                                                         \
        ++checks;                                                                \
        if (!(x)) {                                                              \
            printf("FAIL squad_load skip line %d: %s\n", __LINE__, #x);         \
            ++errors;                                                            \
        }                                                                        \
    } while (0)

typedef struct {
    int count;
    void *items[WL3_OWN_MAX];
} flist;
static unsigned char game[0x100], iterator[0x40], pcs_raw[3][0x400], stage[0x40];
static char iterator_class_tag;
static flist party;
static wchar_t ini[MAX_PATH];
static int active = 1, local, three_seat = 1, logs, clears, clear_result = 1, state_at_clear, rpc_lookups;
static wl3_rg_occasion clear_occasion;
static char last_log[1024];

void wl3_log(const char *fmt, ...) {
    va_list a;
    va_start(a, fmt);
    vsnprintf(last_log, sizeof(last_log), fmt, a);
    va_end(a);
    ++logs;
}
int wl3_feature_active(const wl3_feature *f) {
    (void)f;
    return active;
}
int wl3_local_faction(void) { return local; }
int wl3_retrain_guard_clear(wl3_rg_occasion occasion) {
    ++clears;
    clear_occasion = occasion;
    state_at_clear = OF(int, iterator, 0x10);
    return clear_result;
}
int wl3_local_path(wchar_t *out, const wchar_t *relative) {
    (void)relative;
    return !wcscpy_s(out, MAX_PATH, ini);
}
int own_count(void *list) { return list ? ((flist *)list)->count : 0; }
void *own_item(void *list, int i) { return list && i >= 0 && i < ((flist *)list)->count ? ((flist *)list)->items[i] : NULL; }
int wl3_own_faction(void *pc) { return pc ? OF(int, pc, 0x164) : -1; }
int wl3_own_intended_owner(int id, int fallback) {
    (void)id;
    return fallback;
}
bool wl3_own_is_ranger(void *pc) { return pc != NULL; }
unsigned own_present(void) { return 7u; }
bool wl3_player_present(int faction) { return faction == 0 || faction == 1 || (faction == 232 && three_seat); }
Il2CppClass *own_class(void *o) { return o == iterator ? (Il2CppClass *)&iterator_class_tag : NULL; }
void *own_game(void) { return game; }
static void *fake_stage(void *self, const MethodInfo *m) {
    (void)self;
    (void)m;
    return iterator;
}

/* The rest of squad_load.c's imports. A three-seat skip calls none of them; a two-seat skip's vanilla confirmation
 * starts with wl3_static_get and fails at once. */
void *wl3_method_pointer(const MethodInfo *m) {
    (void)m;
    return NULL;
}
Il2CppArray *wl3_array_new(Il2CppClass *c, size_t n) {
    (void)c;
    (void)n;
    return NULL;
}
Il2CppClass *wl3_class(const char *ns, const char *name) {
    (void)ns;
    (void)name;
    return NULL;
}
uint32_t wl3_gc_handle(Il2CppObject *o, int pinned) {
    (void)o;
    (void)pinned;
    return 0;
}
void wl3_gc_free(uint32_t h) { (void)h; }
int wl3_static_get(Il2CppClass *c, const char *name, void *out) {
    (void)c;
    (void)name;
    (void)out;
    ++rpc_lookups;
    return 0;
}
void *wl3_ui_get(void *o, const char *field) {
    (void)o;
    (void)field;
    return NULL;
}
void *own_invoke(const MethodInfo *m, void *self, void **args, bool *ok) {
    (void)m;
    (void)self;
    (void)args;
    *ok = false;
    return NULL;
}
const MethodInfo *wl3_method(Il2CppClass *c, const char *name, int argc) {
    (void)c;
    (void)name;
    (void)argc;
    return NULL;
}
void *wl3_rva(DWORD rva) {
    (void)rva;
    return NULL;
}

static void load(const wchar_t *setting) {
    static const int owners[3] = {0, 1, 232};
    CHECK(WritePrivateProfileStringW(L"WL3MPFix", L"ShowSquadScreenOnLoad", setting, ini));
    memset(game, 0, sizeof(game));
    memset(iterator, 0, sizeof(iterator));
    party.count = 3;
    for (int i = 0; i < 3; ++i) {
        memset(pcs_raw[i], 0, sizeof(pcs_raw[i]));
        OF(int, pcs_raw[i], 0x164) = owners[i];
        OF(int, pcs_raw[i], 0x360) = i;
        party.items[i] = pcs_raw[i];
    }
    OF(void *, game, 0x78) = &party;
    logs = clears = rpc_lookups = 0;
    state_at_clear = -2;
    clear_occasion = WL3_RG_ON_SAVE_LOAD;
    last_log[0] = 0;
    iterator_class = (Il2CppClass *)&iterator_class_tag;
    stage_original = fake_stage;
    CHECK(stage_detour(stage, NULL) == iterator);
}

static void test_skip_clears_the_hosts_lists_before_ending_the_stage(void) {
    active = 1;
    local = 0;
    load(L"0");
    CHECK(clears == 1 && state_at_clear == 0 && OF(int, iterator, 0x10) == -1);
    CHECK(clear_occasion == WL3_RG_ON_SKIPPED_SCREEN);
    CHECK(strstr(last_log, "squad_load: squad screen skipped after the load"));
}

static void test_a_failed_clear_shows_the_screen_and_sends_no_confirmation(void) {
    active = 1;
    local = 0;
    clear_result = 0;
    for (three_seat = 1; three_seat >= 0; --three_seat) {
        load(L"0");
        CHECK(clears == 1 && OF(int, iterator, 0x10) == 0 && logs == 1 && rpc_lookups == 0);
        CHECK(!strcmp(last_log, "squad_load: could not clear the retrain lists; showing the squad screen"));
    }
    clear_result = 1;
    three_seat = 0;
    load(L"0");
    CHECK(clears == 1 && rpc_lookups == 1 && OF(int, iterator, 0x10) == 0);
    CHECK(strstr(last_log, "could not send the vanilla ownership confirmation"));
    three_seat = 1;
}

static void test_squad_load_needs_retrain_guard_so_no_skip_leaves_the_lists(void) {
    size_t found = 0;
    for (size_t i = 0; i < squad_load.dependency_count; ++i) found += !strcmp(squad_load.dependencies[i], "retrain_guard");
    CHECK(found == 1);
}

static void test_a_screen_that_opens_clears_its_own_lists(void) {
    active = 1;
    local = 0;
    load(L"1");
    CHECK(clears == 0 && OF(int, iterator, 0x10) == 0);
    CHECK(strstr(last_log, "showing the squad screen after the load: ShowSquadScreenOnLoad=1"));
}

static void test_guests_and_an_inactive_feature_dont_clear(void) {
    active = 1;
    local = 1;
    load(L"0");
    CHECK(clears == 0 && OF(int, iterator, 0x10) == 0);
    active = 0;
    local = 0;
    load(L"0");
    CHECK(clears == 0 && OF(int, iterator, 0x10) == 0 && logs == 0);
    active = 1;
}

int main(void) {
    wchar_t dir[MAX_PATH];
    DWORD n = GetTempPathW(MAX_PATH, dir);
    if (!n || n >= MAX_PATH || swprintf_s(ini, MAX_PATH, L"%lswl3_squad_load_skip_test_%lu.ini", dir, GetCurrentProcessId()) < 0) {
        printf("FAIL squad_load skip: no temp path\n");
        return 1;
    }
    test_skip_clears_the_hosts_lists_before_ending_the_stage();
    test_a_failed_clear_shows_the_screen_and_sends_no_confirmation();
    test_squad_load_needs_retrain_guard_so_no_skip_leaves_the_lists();
    test_a_screen_that_opens_clears_its_own_lists();
    test_guests_and_an_inactive_feature_dont_clear();
    DeleteFileW(ini);
    if (errors) {
        printf("FAIL squad_load skip: %d of %d checks failed\n", errors, checks);
        return 1;
    }
    printf("PASS squad_load skip (%d checks): a skipped load-time screen clears the host's retrain lists before the stage ends, "
           "a failed clear shows the screen, squad_load depends on retrain_guard; a screen that opens, a guest and an inactive "
           "feature don't clear\n",
           checks);
    return 0;
}
