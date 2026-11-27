/* ui_api.c's wl3_ui_profile on fake Unity objects: which profile a remote player's name and picture come from, with
 * three or two players present, on a guest and on the host. Never runs game code. */
#include "../src/features/ui_api.c"
#include <stdarg.h>

static const char *scenario;
static int checks;
static void (*volatile stop)(int) = exit;
#define CHECK(expr) do { ++checks; if (!(expr)) { printf("FAIL ui_profile %s: %s (line %d)\n", scenario, #expr, __LINE__); stop(1); } } while (0)

#define HOST_ID 7001ull
#define A_ID 7002ull
#define B_ID 7003ull
static int local = 1, present_mask = 3, max_players = 3;
static unsigned members_count = 3;
static uint64_t members[3] = {HOST_ID, A_ID, B_ID};
static bool in_session = true;
static uint64_t lobby_id = 55, session_host = HOST_ID;
static const char *roster_key[3] = {"", "steam:7002", ""};
static int slot_of(int f) { return f == 0 ? 0 : f == 1 ? 1 : f == 232 ? 2 : -1; }
int wl3_local_faction(void) { return local; }
bool wl3_player_present(int f) { return slot_of(f) >= 0 && (present_mask >> slot_of(f)) & 1; }
int wl3_player_faction_count(void) { return (present_mask & 1) + ((present_mask >> 1) & 1) + ((present_mask >> 2) & 1); }
int wl3_max_players(void) { return max_players; }
bool wl3_is_player_faction(int f) { return slot_of(f) >= 0; }
size_t wl3_players_snapshot(wl3_player *out, size_t capacity) {
    static const int factions[3] = {0, 1, 232};
    size_t n = 0;
    for (int i = 0; i < 3 && n < capacity; ++i)
        if ((present_mask >> i) & 1) {
            memset(&out[n], 0, sizeof(out[n]));
            out[n].faction = factions[i];
            strcpy_s(out[n].key, sizeof(out[n].key), roster_key[i]);
            out[n].present = true;
            ++n;
        }
    return n;
}
int wl3_faction_for_connection(const void *c) { (void)c; return -1; }
const char *wl3_debug_player_slot(void) { return NULL; }
int wl3_feature_active(const wl3_feature *f) { (void)f; return 1; }
void wl3_log(const char *fmt, ...) { (void)fmt; }

typedef struct { const char *name; void *ref; uint64_t u64; bool b; } fake_field;
typedef struct { fake_field field[4]; } fake_object;
static fake_object platform, session, local_profile, local_user, host_profile, b_profile, a_profile, direct_profile;
static void set_ref(fake_object *o, int i, const char *name, void *ref) { o->field[i].name = name; o->field[i].ref = ref; }
static void set_u64(fake_object *o, int i, const char *name, uint64_t v) { o->field[i].name = name; o->field[i].u64 = v; }
static void set_bool(fake_object *o, int i, const char *name, bool v) { o->field[i].name = name; o->field[i].b = v; }
static Il2CppClass *fake_object_class(Il2CppObject *o) { return (Il2CppClass *)o; }
static Il2CppClass *fake_parent(Il2CppClass *c) { (void)c; return NULL; }
static FieldInfo *fake_find(Il2CppClass *c, const char *name) {
    fake_object *o = (fake_object *)c;
    for (int i = 0; i < 4; ++i)
        if (o->field[i].name && !strcmp(o->field[i].name, name)) return (FieldInfo *)&o->field[i];
    return NULL;
}
static void fake_get(Il2CppObject *o, FieldInfo *f, void *out) {
    fake_field *x = (fake_field *)f;
    (void)o;
    if (!strcmp(x->name, "isInSession")) memcpy(out, &x->b, sizeof(bool));
    else if (!strcmp(x->name, "lobbyID") || !strcmp(x->name, "remoteP2PConnectionPlayerID") || !strcmp(x->name, "<SteamUserID>k__BackingField"))
        memcpy(out, &x->u64, sizeof(uint64_t));
    else memcpy(out, &x->ref, sizeof(void *));
}
static unsigned char count_method[8], member_method[8], matchmaking[8], other_class[8];
static int boxed_count;
static uint64_t boxed_member;
static Il2CppObject *fake_invoke(const MethodInfo *m, void *o, void **args, Il2CppObject **error) {
    (void)o;
    *error = NULL;
    if (m == (const MethodInfo *)count_method) {
        boxed_count = (int)members_count;
        return (Il2CppObject *)&boxed_count;
    }
    if (m == (const MethodInfo *)member_method) {
        int i = *(int *)args[1];
        boxed_member = i >= 0 && i < (int)members_count ? members[i] : 0;
        return (Il2CppObject *)&boxed_member;
    }
    return NULL;
}
static void *fake_unbox(Il2CppObject *o) { return o; }
static const MethodInfo *fake_next(Il2CppClass *c, void **it) { (void)c; (void)it; return NULL; }
Il2CppClass *wl3_class(const char *ns, const char *name) { (void)ns; return !strcmp(name, "SteamMatchmaking") ? (Il2CppClass *)matchmaking : (Il2CppClass *)other_class; }
const MethodInfo *wl3_method(Il2CppClass *c, const char *name, int argc) {
    (void)argc;
    if (c != (Il2CppClass *)matchmaking) return NULL;
    return !strcmp(name, "GetNumLobbyMembers") ? (const MethodInfo *)count_method : !strcmp(name, "GetLobbyMemberByIndex") ? (const MethodInfo *)member_method : NULL;
}
static void *remote_static;
int wl3_static_get(Il2CppClass *c, const char *name, void *out) {
    void *v = NULL;
    (void)c;
    if (!strcmp(name, "platform")) v = &platform;
    else if (!strcmp(name, "LocalPlayerProfile")) v = &local_profile;
    else if (!strcmp(name, "RemotePlayerProfile")) v = remote_static;
    else return 0;
    memcpy(out, &v, sizeof(v));
    return 1;
}
Il2CppObject *wl3_gc_target(uint32_t h) {
    return h == 1 ? (Il2CppObject *)&host_profile : h == 2 ? (Il2CppObject *)&a_profile : h == 3 ? (Il2CppObject *)&b_profile : NULL;
}
uint32_t wl3_gc_handle(Il2CppObject *o, int pinned) { (void)o; (void)pinned; return 0; }
void wl3_gc_free(uint32_t h) { (void)h; }
FARPROC wl3_il2cpp_export(const char *name) { (void)name; return NULL; }
void *wl3_method_pointer(const MethodInfo *m) { (void)m; return NULL; }
void *wl3_rva(DWORD rva) { return (void *)(uintptr_t)rva; }
Il2CppObject *wl3_object_new(Il2CppClass *c) { (void)c; return NULL; }
int wl3_store_reference(Il2CppObject *owner, void **slot, void *value) { (void)owner; *slot = value; return 1; }
Il2CppString *wl3_string_new(const char *utf8) { (void)utf8; return NULL; }

static void reset(const char *name) {
    scenario = name;
    local = 1;
    present_mask = 7;
    max_players = 3;
    members_count = 3;
    members[0] = HOST_ID;
    members[1] = A_ID;
    members[2] = B_ID;
    in_session = true;
    roster_key[0] = "";
    roster_key[1] = "steam:7002";
    roster_key[2] = "";
    remote_static = &b_profile;
    memset(profiles, 0, sizeof(profiles));
    memset(requested_profiles, 0, sizeof(requested_profiles));
    profiles[0].id = HOST_ID;
    profiles[0].root = 1;
    profiles[1].id = A_ID;
    profiles[1].root = 2;
    profiles[2].id = B_ID;
    profiles[2].root = 3;
    set_ref(&platform, 0, "steamSessionManager", &session);
    set_bool(&session, 0, "isInSession", in_session);
    set_u64(&session, 1, "lobbyID", lobby_id);
    set_u64(&session, 2, "remoteP2PConnectionPlayerID", session_host);
    set_ref(&local_profile, 0, "representedUser", &local_user);
    set_u64(&local_user, 0, "<SteamUserID>k__BackingField", A_ID);
    object_class = fake_object_class;
    parent_class = fake_parent;
    find_field = fake_find;
    get_field = fake_get;
    invoke = fake_invoke;
    unbox = fake_unbox;
    next_method = fake_next;
}

int main(void) {
    reset("a guest with three present: the host's profile through the lobby, though the roster has no key for it");
    CHECK(wl3_ui_profile(0) == &host_profile && wl3_ui_profile(1) == &local_profile);
    reset("a guest with B away and no roster key for the host: the host's profile, not the remote one fetched last (B's)");
    present_mask = 3;
    members_count = 2;
    CHECK(wl3_ui_profile(0) == &host_profile);
    reset("a guest with B away: B is absent, so no profile");
    present_mask = 3;
    members_count = 2;
    CHECK(wl3_ui_profile(232) == NULL);
    reset("a guest with B away and no session (direct connect): the base game's remote profile");
    present_mask = 3;
    set_bool(&session, 0, "isInSession", false);
    remote_static = &direct_profile;
    CHECK(wl3_ui_profile(0) == &direct_profile);
    reset("a two-player game (MaxPlayers=2): no lobby lookup, the base game's remote profile");
    max_players = 2;
    present_mask = 3;
    members_count = 2;
    remote_static = &direct_profile;
    CHECK(wl3_ui_profile(0) == &direct_profile);
    reset("a guest with B away, the lobby still listing a third member that isn't the host: the host still found");
    present_mask = 3;
    CHECK(wl3_ui_profile(0) == &host_profile);
    reset("the host with A away: B's profile from its roster key");
    local = 0;
    present_mask = 5;
    roster_key[2] = "steam:7003";
    CHECK(wl3_ui_profile(232) == &b_profile && wl3_ui_profile(1) == NULL);
    printf("PASS ui_profile (%d checks): a guest finds the host's profile through the lobby's Steam ids whenever the roster has no key "
           "for it, with three present or two, rather than the remote profile the base game fetched last; an absent player has none; "
           "without a Steam session or with MaxPlayers=2 the base game's remote profile stands; the host uses the roster's keys\n",
           checks);
    return 0;
}
