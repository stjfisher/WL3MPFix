/* drop_diagnostics: the pure rules (member flags, the lobby update's branch, the names, the close cause from a stack), then
 * the real hooks over models of the session manager, the P2PSteam client and server, Steam's log-off and log-on callbacks
 * and their originals, with the stack the cause is read from injected; the stack capture itself on this test's own frames; the feature off; the line cap;
 * post_init; the descriptor; and the sites and the call sites the causes rest on, against GameAssembly.dll. */
#include <windows.h>
#include "../src/features/drop_diagnostics.c"
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>

static const char *scenario;
static int checks, failures;
#define CHECK(expr)                                                                                                       \
    do {                                                                                                                  \
        ++checks;                                                                                                         \
        if (!(expr)) {                                                                                                    \
            printf("FAIL drop_diagnostics %s: %s (line %d)\n", scenario, #expr, __LINE__);                                \
            ++failures;                                                                                                   \
        }                                                                                                                 \
    } while (0)

#define OWN_ID 76561198000000001ull
#define HOST_ID 76561198000000002ull
#define GUEST_ID 76561198000000077ull
#define LOBBY_ID 109775243000000123ull

typedef struct {
    unsigned char raw[0x100];
} fraw;
static fraw session, p2p_client, p2p_server;
static bool active, steam_id_fails, unbox_null;
static uint64_t fake_ms;
static int logs, steam_id_reads, captures, originals;
static char last_line[1600];
static wl3_drop_frame injected[8];
static size_t injected_count;
static struct {
    const char *which;
    void *self;
    uint64_t a;
    const void *p;
    const MethodInfo *m;
} last_call;

int wl3_feature_active(const wl3_feature *f) { return f == &drop_diagnostics && active; }
void wl3_log(const char *fmt, ...) {
    va_list a;
    va_start(a, fmt);
    vsnprintf(last_line, sizeof(last_line), fmt, a);
    va_end(a);
    ++logs;
}
static void *image_base;
static DWORD64 excluded_begin, excluded_end;
/* The test's own image stands in for GameAssembly, less one excluded function (the stack capture's "own frames" test). */
DWORD wl3_rva_of(const void *address) {
    DWORD64 a = (DWORD64)(uintptr_t)address;
    if (!image_base || a < (DWORD64)(uintptr_t)image_base || (a >= excluded_begin && a < excluded_end)) return 0;
    return (DWORD)(a - (DWORD64)(uintptr_t)image_base);
}
static size_t fake_capture(wl3_drop_frame *out, size_t max) {
    size_t n = injected_count < max ? injected_count : max;
    ++captures;
    memcpy(out, injected, n * sizeof(*out));
    return n;
}
static void stack_of(size_t n, const wl3_drop_frame *frames) {
    injected_count = n;
    memcpy(injected, frames, n * sizeof(*frames));
}

/* ---- the originals ---- */
static void note_call(const char *which, void *self, uint64_t a, const void *p, const MethodInfo *m) {
    ++originals;
    last_call.which = which;
    last_call.self = self;
    last_call.a = a;
    last_call.p = p;
    last_call.m = m;
}
static void o_chat(void *self, const lobby_update *u, const MethodInfo *m) { note_call("chat", self, 0, u, m); }
static void o_local_left(void *self, uint32_t reason, const MethodInfo *m) { note_call("local_left", self, reason, NULL, m); }
static void o_leave(void *self, const MethodInfo *m) { note_call("leave", self, 0, NULL, m); }
static void o_dfn(void *self, const MethodInfo *m) { note_call("dfn", self, 0, NULL, m); }
static void o_client_bye(void *self, uint64_t r, const MethodInfo *m) { note_call("client_bye", self, r, NULL, m); }
static void o_server_bye(void *self, uint64_t r, const MethodInfo *m) { note_call("server_bye", self, r, NULL, m); }
static void o_client_fail(void *self, const connect_fail *r, const MethodInfo *m) { note_call("client_fail", self, 0, r, m); }
static void o_server_fail(void *self, const connect_fail *r, const MethodInfo *m) { note_call("server_fail", self, 0, r, m); }
static bool o_drop_id(void *self, int32_t c, const MethodInfo *m) {
    note_call("drop_id", self, (uint64_t)c, NULL, m);
    return c != 7;
}
static bool o_drop_peer(void *self, uint64_t r, const MethodInfo *m) {
    note_call("drop_peer", self, r, NULL, m);
    return r != GUEST_ID;
}
static void o_client_drop(void *self, const MethodInfo *m) { note_call("client_drop", self, 0, NULL, m); }
static void o_logged_off(void *self, int32_t result, const MethodInfo *m) { note_call("logged_off", self, (uint64_t)(uint32_t)result, NULL, m); }
static void o_logged_on(void *self, uint8_t param, const MethodInfo *m) { note_call("logged_on", self, param, NULL, m); }
static uint64_t fake_now(void) { return fake_ms; }

/* ---- post_init's lookups and the GetSteamID call ---- */
typedef struct {
    void *code;
} fake_method;
static fake_method steam_id_method;
static char steam_user_tag, chat_struct_tag, fail_struct_tag, servers_struct_tag;
static enum { RESOLVE_ALL, NO_STEAM_ID, BAD_CHANGED, BAD_MAKING, BAD_FLAGS, BAD_ERROR, NO_STRUCT, NO_RESULT, RESOLVE_CASES } unresolved;
static uint64_t own_id_value;
Il2CppClass *wl3_class(const char *ns, const char *name) {
    if (strcmp(ns, "Steamworks")) return NULL;
    if (!strcmp(name, "SteamUser")) return (Il2CppClass *)&steam_user_tag;
    if (!strcmp(name, "LobbyChatUpdate_t")) return unresolved == NO_STRUCT ? NULL : (Il2CppClass *)&chat_struct_tag;
    if (!strcmp(name, "P2PSessionConnectFail_t")) return (Il2CppClass *)&fail_struct_tag;
    if (!strcmp(name, "SteamServersDisconnected_t")) return (Il2CppClass *)&servers_struct_tag;
    return NULL;
}
const MethodInfo *wl3_method(Il2CppClass *c, const char *name, int argc) {
    return c == (Il2CppClass *)&steam_user_tag && !strcmp(name, "GetSteamID") && !argc && unresolved != NO_STEAM_ID ? (const MethodInfo *)&steam_id_method
                                                                                                                    : NULL;
}
/* The boxed layout: IL2CPP's value-type field offsets include the 0x10 header. */
ptrdiff_t wl3_field_offset(Il2CppClass *c, const char *name) {
    if (c == (Il2CppClass *)&chat_struct_tag) {
        if (!strcmp(name, "m_ulSteamIDLobby")) return 0x10;
        if (!strcmp(name, "m_ulSteamIDUserChanged")) return unresolved == BAD_CHANGED ? 0x14 : 0x18;
        if (!strcmp(name, "m_ulSteamIDMakingChange")) return unresolved == BAD_MAKING ? 0x24 : 0x20;
        if (!strcmp(name, "m_rgfChatMemberStateChange")) return unresolved == BAD_FLAGS ? 0x2C : 0x28;
    }
    if (c == (Il2CppClass *)&fail_struct_tag) {
        if (!strcmp(name, "m_steamIDRemote")) return 0x10;
        if (!strcmp(name, "m_eP2PSessionError")) return unresolved == BAD_ERROR ? 0x1C : 0x18;
    }
    if (c == (Il2CppClass *)&servers_struct_tag && !strcmp(name, "m_eResult")) return unresolved == NO_RESULT ? -1 : 0x10;
    return -1;
}
int wl3_ui_invoke_quiet(const MethodInfo *m, void *o, void **args, void **out) {
    (void)o, (void)args;
    if (m != (const MethodInfo *)&steam_id_method || steam_id_fails) return 0;
    ++steam_id_reads;
    *out = &own_id_value;
    return 1;
}
void *wl3_ui_unbox(void *o) { return unbox_null ? NULL : o; }

static void reset(const char *name, bool on) {
    scenario = name;
    memset(&session, 0, sizeof(session));
    memset(&p2p_client, 0, sizeof(p2p_client));
    memset(&p2p_server, 0, sizeof(p2p_server));
    memset(&last_call, 0, sizeof(last_call));
    unresolved = RESOLVE_ALL;
    CHECK(post() == 1);
    active = on;
    steam_id_fails = unbox_null = false;
    own_id_value = OWN_ID;
    logs = steam_id_reads = captures = originals = 0;
    last_line[0] = 0;
    lines_written = 0;
    injected_count = 0;
    capture_frames = fake_capture;
    chat_original = o_chat;
    local_left_original = o_local_left;
    leave_original = o_leave;
    dfn_original = o_dfn;
    client_bye_original = o_client_bye;
    server_bye_original = o_server_bye;
    client_fail_original = o_client_fail;
    server_fail_original = o_server_fail;
    server_drop_id_original = o_drop_id;
    server_drop_peer_original = o_drop_peer;
    client_drop_original = o_client_drop;
    logged_off_original = o_logged_off;
    logged_on_original = o_logged_on;
    logged_off_at = 0;
    fake_ms = 5000000;
    now_ms = fake_now;
    F(uint64_t, &session, SESSION_LOBBY) = LOBBY_ID;
    F(int32_t, &session, SESSION_ROLE) = 1;
    F(int32_t, &session, SESSION_STATE) = 3;
    F(uint64_t, &session, SESSION_REMOTE) = GUEST_ID;
    F(uint8_t, &p2p_client, CLIENT_STATE) = 2;
    memcpy(p2p_client.raw + CLIENT_HOST, &(uint64_t){HOST_ID}, sizeof(uint64_t));
}
static bool said(const char *needle) { return strstr(last_line, needle) != NULL; }
static bool called(const char *which, void *self) { return originals == 1 && last_call.which && !strcmp(last_call.which, which) && last_call.self == self; }

/* ---- the pure rules ---- */
static void rules(void) {
    char text[256];
    scenario = "rules: the member flags, Steam's EChatMemberStateChange bits";
    (void)wl3_drop_member_flags(0, text, sizeof(text));
    CHECK(!strcmp(text, "none"));
    {
        static const struct {
            uint32_t flags;
            const char *text;
        } rows[] = {{1, "entered"},       {2, "left"},           {4, "disconnected"},
                    {8, "kicked"},        {16, "banned"},        {2 | 8, "left+kicked"},
                    {4 | 16, "disconnected+banned"}, {0x22, "left+0x20"}, {0x40, "0x40"},
                    {0xFFFFFFFFu, "entered+left+disconnected+kicked+banned+0xFFFFFFE0"}};
        for (size_t i = 0; i < WL3_COUNT(rows); ++i) {
            size_t n = wl3_drop_member_flags(rows[i].flags, text, sizeof(text));
            CHECK(!strcmp(text, rows[i].text) && n == strlen(text));
        }
    }
    {
        size_t n = wl3_drop_member_flags(2 | 8, text, 6);
        CHECK(n == 5 && !strcmp(text, "left+") && !wl3_drop_member_flags(1, NULL, 8) && !wl3_drop_member_flags(1, text, 0));
    }
    scenario = "rules: OnLobbyChatUpdated's branch";
    CHECK(wl3_drop_lobby_route(LOBBY_ID + 1, LOBBY_ID, 2, false) == WL3_DROP_OTHER_LOBBY && wl3_drop_lobby_route(LOBBY_ID + 1, LOBBY_ID, 1, true) == WL3_DROP_OTHER_LOBBY);
    CHECK(wl3_drop_lobby_route(LOBBY_ID, LOBBY_ID, 1, false) == WL3_DROP_ENTERED && wl3_drop_lobby_route(LOBBY_ID, LOBBY_ID, 1 | 2, true) == WL3_DROP_ENTERED);
    CHECK(wl3_drop_lobby_route(LOBBY_ID, LOBBY_ID, 2, true) == WL3_DROP_LOCAL_LEAVE && wl3_drop_lobby_route(LOBBY_ID, LOBBY_ID, 8, true) == WL3_DROP_LOCAL_LEAVE);
    CHECK(wl3_drop_lobby_route(LOBBY_ID, LOBBY_ID, 4, false) == WL3_DROP_REMOTE_LEAVE && wl3_drop_lobby_route(LOBBY_ID, LOBBY_ID, 0, false) == WL3_DROP_REMOTE_LEAVE);
    CHECK(strstr(wl3_drop_route_text(WL3_DROP_REMOTE_LEAVE), "OnRemotePlayerLeftLobby") && strstr(wl3_drop_route_text(WL3_DROP_LOCAL_LEAVE), "OnLocalyPlayerLeftLobby") &&
          strstr(wl3_drop_route_text(WL3_DROP_OTHER_LOBBY), "ignored") && strstr(wl3_drop_route_text(WL3_DROP_ENTERED), "join"));
    scenario = "rules: SessionRole and EP2PSessionError names";
    CHECK(!strcmp(wl3_drop_role_name(0), "client") && !strcmp(wl3_drop_role_name(1), "host") && !strcmp(wl3_drop_role_name(2), "none") &&
          !strcmp(wl3_drop_role_name(3), "?") && !strcmp(wl3_drop_role_name(-1), "?"));
    CHECK(!strcmp(wl3_drop_session_error_name(0), "none") && !strcmp(wl3_drop_session_error_name(1), "not running the app") &&
          !strcmp(wl3_drop_session_error_name(2), "no rights to the app") && !strcmp(wl3_drop_session_error_name(3), "destination not logged in") &&
          !strcmp(wl3_drop_session_error_name(4), "timeout") && !strcmp(wl3_drop_session_error_name(5), "unknown") && !strcmp(wl3_drop_session_error_name(255), "unknown"));
    scenario = "rules: Steamworks.EResult names (dump.cs's values)";
    CHECK(!strcmp(wl3_drop_result_name(1), "OK") && !strcmp(wl3_drop_result_name(3), "NoConnection") && !strcmp(wl3_drop_result_name(16), "Timeout") &&
          !strcmp(wl3_drop_result_name(20), "ServiceUnavailable") && !strcmp(wl3_drop_result_name(38), "RemoteDisconnect") &&
          !strcmp(wl3_drop_result_name(48), "TryAnotherCM") && !strcmp(wl3_drop_result_name(50), "AlreadyLoggedInElsewhere"));
    CHECK(!strcmp(wl3_drop_result_name(0), "other") && !strcmp(wl3_drop_result_name(4), "other") && !strcmp(wl3_drop_result_name(51), "other") &&
          !strcmp(wl3_drop_result_name(-1), "other"));
    scenario = "rules: LeaveSession leaves only from a session with a role";
    CHECK(!wl3_drop_leave_acts(0, 0) && !wl3_drop_leave_acts(0, 1) && !wl3_drop_leave_acts(3, 2) && wl3_drop_leave_acts(3, 0) && wl3_drop_leave_acts(3, 1) &&
          wl3_drop_leave_acts(1, 1) && wl3_drop_leave_acts(4, 0));
    scenario = "rules: the close cause, from the caller and the keep-alive update below it";
    {
        wl3_drop_frame msg[] = {{WL3_DROP_CLIENT_MESSAGE_RETURN, 0x10D5750u}, {0x165DD5u, 0x165DD0u}};
        wl3_drop_frame keep[] = {{0x201F77Eu, 0x201F6E0u}, {0x13A2952u, WL3_DROP_KEEPALIVE_UPDATE}, {0x10D5990u, 0x10D5750u}};
        wl3_drop_frame deep[WL3_DROP_CAUSE_DEPTH + 1];
        wl3_drop_frame mod_first[] = {{0, 0}, {0x13A2952u, WL3_DROP_KEEPALIVE_UPDATE}};
        for (uint32_t i = 0; i < WL3_DROP_CAUSE_DEPTH; ++i) deep[i].ret = deep[i].entry = i + 1u;
        deep[WL3_DROP_CAUSE_DEPTH].ret = 0x13A2952u;
        deep[WL3_DROP_CAUSE_DEPTH].entry = WL3_DROP_KEEPALIVE_UPDATE;
        CHECK(wl3_drop_cause_of(msg, WL3_COUNT(msg), WL3_DROP_CLIENT_MESSAGE_RETURN) == WL3_DROP_BY_MESSAGE);
        CHECK(wl3_drop_cause_of(msg, WL3_COUNT(msg), WL3_DROP_SERVER_MESSAGE_RETURN) == WL3_DROP_BY_OTHER);
        CHECK(wl3_drop_cause_of(keep, WL3_COUNT(keep), WL3_DROP_CLIENT_MESSAGE_RETURN) == WL3_DROP_BY_KEEPALIVE);
        CHECK(wl3_drop_cause_of(keep, 1, WL3_DROP_CLIENT_MESSAGE_RETURN) == WL3_DROP_BY_OTHER);
        CHECK(wl3_drop_cause_of(deep, WL3_COUNT(deep), WL3_DROP_CLIENT_MESSAGE_RETURN) == WL3_DROP_BY_OTHER);
        CHECK(wl3_drop_cause_of(mod_first, WL3_COUNT(mod_first), WL3_DROP_SERVER_MESSAGE_RETURN) == WL3_DROP_BY_KEEPALIVE);
        CHECK(wl3_drop_cause_of(NULL, 3, WL3_DROP_CLIENT_MESSAGE_RETURN) == WL3_DROP_BY_OTHER && wl3_drop_cause_of(msg, 0, WL3_DROP_CLIENT_MESSAGE_RETURN) == WL3_DROP_BY_OTHER);
        CHECK(!strcmp(wl3_drop_cause_text(WL3_DROP_BY_MESSAGE), "a disconnect message ('P')") && !strcmp(wl3_drop_cause_text(WL3_DROP_BY_KEEPALIVE), "a keep-alive timeout"));
    }
    scenario = "rules: the frames' text";
    {
        wl3_drop_frame frames[] = {{0x10C7900u, 0x10C78B0u}, {0, 0}, {0, 0}, {0xAFC1AAu, 0xAFC120u}, {0x9E3A40u, 0x9E3A20u}, {0, 0}};
        size_t n = wl3_drop_frames_text(frames, WL3_COUNT(frames), text, sizeof(text));
        CHECK(n == strlen(text) && !strcmp(text, "P2PSteamTransport.Disconnect(CSteamID) < mod < WL3SteamSessionManager.OnLobbyChatUpdated < 0x9E3A20 < mod"));
        (void)wl3_drop_frames_text(frames, 0, text, sizeof(text));
        CHECK(!strcmp(text, "?"));
        n = wl3_drop_frames_text(frames, WL3_COUNT(frames), text, 12);
        CHECK(n == 11 && strlen(text) == 11 && !wl3_drop_frames_text(frames, 1, NULL, 8));
    }
}

/* ---- the lobby ---- */
static void lobby(void) {
    lobby_update u = {LOBBY_ID, GUEST_ID, GUEST_ID, 2};
    reset("the host sees a guest leave: the member, its flags and the branch, then the base game's method with the same update", true);
    chat_detour(&session, &u, (const MethodInfo *)&steam_id_method);
    CHECK(logs == 1 && said("drop_diagnostics: lobby 109775243000000123 member 76561198000000077 (another PC) left, by 76561198000000077; this PC is "
                           "host, session state 3: another member left: OnRemotePlayerLeftLobby closes that member's P2P connection"));
    CHECK(called("chat", &session) && last_call.p == &u && last_call.m == (const MethodInfo *)&steam_id_method && steam_id_reads == 1);
    reset("a guest that Steam reports kicked and disconnected itself: this PC's own leave", true);
    F(int32_t, &session, SESSION_ROLE) = 0;
    u.changed = OWN_ID;
    u.making = HOST_ID;
    u.flags = 8 | 4;
    chat_detour(&session, &u, NULL);
    CHECK(said("member 76561198000000001 (this PC) disconnected+kicked, by 76561198000000002; this PC is client") &&
          said("this PC left: OnLocalyPlayerLeftLobby") && called("chat", &session));
    reset("a join, and another lobby's update", true);
    u.flags = 1;
    chat_detour(&session, &u, NULL);
    CHECK(said("(this PC) entered") && said("a join: the member's profile is fetched"));
    u.lobby = LOBBY_ID + 5;
    u.flags = 2;
    chat_detour(&session, &u, NULL);
    CHECK(said("lobby 109775243000000128 member") && said("not this PC's lobby, ignored") && originals == 2);
    reset("this PC's Steam ID unread: said so, and the change counted as another member's", true);
    steam_id_fails = true;
    u.lobby = LOBBY_ID;
    u.flags = 2;
    u.changed = OWN_ID;
    chat_detour(&session, &u, NULL);
    CHECK(said("(this PC's Steam ID unread) left") && said("another member left") && called("chat", &session));
    reset("GetSteamID answered with nothing to unbox: the same", true);
    unbox_null = true;
    chat_detour(&session, &u, NULL);
    CHECK(said("(this PC's Steam ID unread) left") && steam_id_reads == 1 && called("chat", &session));
    reset("the local leave: its reason, where it came from, the session and whom it disconnects from", true);
    {
        wl3_drop_frame from[] = {{0xAFBE83u, 0xAFBD10u}, {0xAFA65Bu, 0xAFA650u}, {0, 0}, {0x123456u, 0x123400u}};
        stack_of(WL3_COUNT(from), from);
    }
    local_left_detour(&session, 2, NULL);
    CHECK(said("drop_diagnostics: this PC leaves lobby 109775243000000123, reason 2 (left), from WL3SteamSessionManager.LeaveSession < "
               "WL3SteamSessionManager.AcceptInvitation < mod < 0x123400; this PC is host, session state 3; it disconnects from 76561198000000077"));
    CHECK(called("local_left", &session) && last_call.a == 2);
    reset("LeaveSession: whether it leaves, and its callers", true);
    {
        wl3_drop_frame from[] = {{0x9E3A40u, 0x9E3A20u}};
        stack_of(WL3_COUNT(from), from);
    }
    leave_detour(&session, NULL);
    CHECK(said("drop_diagnostics: LeaveSession from 0x9E3A20; session state 3, this PC is host, lobby 109775243000000123: it leaves the lobby "
               "(OnLocalyPlayerLeftLobby, reason 2)") && called("leave", &session));
    F(int32_t, &session, SESSION_STATE) = 0;
    leave_detour(&session, NULL);
    CHECK(said("session state 0") && said(": nothing to leave") && originals == 2);
    F(int32_t, &session, SESSION_STATE) = 3;
    F(int32_t, &session, SESSION_ROLE) = 2;
    leave_detour(&session, NULL);
    CHECK(said("this PC is none") && said(": nothing to leave"));
    reset("DisconnectFromNetwork: one line under its own name, then LeaveSession's original with DisconnectFromNetwork's null MethodInfo", true);
    dfn_detour(&session, (const MethodInfo *)&steam_id_method);
    CHECK(logs == 1 && said("drop_diagnostics: DisconnectFromNetwork (LeaveSession) from ?;") && called("leave", &session) && !last_call.m);
}

/* ---- the transport ---- */
static void transport(void) {
    wl3_drop_frame by_message[] = {{WL3_DROP_CLIENT_MESSAGE_RETURN, 0x10D5750u}};
    wl3_drop_frame by_keepalive[] = {{0x201F77Eu, 0x201F6E0u}, {0x13A2952u, WL3_DROP_KEEPALIVE_UPDATE}};
    wl3_drop_frame server_message[] = {{WL3_DROP_SERVER_MESSAGE_RETURN, 0x10D4E40u}};
    connect_fail fail = {HOST_ID, 4};
    reset("a guest's client: the host's disconnect message closes the connection", true);
    stack_of(WL3_COUNT(by_message), by_message);
    client_bye_detour(&p2p_client, HOST_ID, NULL);
    CHECK(said("drop_diagnostics: p2p client: a disconnect message ('P') from 76561198000000002 (host 76561198000000002, connection state 2): the "
               "connection to the host closes") && called("client_bye", &p2p_client) && last_call.a == HOST_ID);
    reset("a guest's client: a keep-alive timeout", true);
    stack_of(WL3_COUNT(by_keepalive), by_keepalive);
    client_bye_detour(&p2p_client, HOST_ID, NULL);
    CHECK(said("p2p client: a keep-alive timeout from 76561198000000002"));
    reset("a guest's client: from a peer that isn't the host, or after the connection closed", true);
    stack_of(WL3_COUNT(by_message), by_message);
    client_bye_detour(&p2p_client, GUEST_ID, NULL);
    CHECK(said(": ignored, not the host"));
    F(uint8_t, &p2p_client, CLIENT_STATE) = 0;
    client_bye_detour(&p2p_client, HOST_ID, NULL);
    CHECK(said("connection state 0): already closed, the client is deinitialised"));
    reset("a guest's client: a call from anywhere else is named so", true);
    {
        wl3_drop_frame other[] = {{0x555555u, 0x555500u}};
        stack_of(WL3_COUNT(other), other);
    }
    client_bye_detour(&p2p_client, HOST_ID, NULL);
    CHECK(said("p2p client: a call from elsewhere from"));
    reset("the host's server: a guest's disconnect message, and its keep-alive timeout", true);
    stack_of(WL3_COUNT(server_message), server_message);
    server_bye_detour(&p2p_server, GUEST_ID, NULL);
    CHECK(said("drop_diagnostics: p2p server: a disconnect message ('P') from 76561198000000077: that guest's connection closes if it is a current connection") &&
          called("server_bye", &p2p_server));
    stack_of(WL3_COUNT(by_message), by_message);
    server_bye_detour(&p2p_server, GUEST_ID, NULL);
    CHECK(said("p2p server: a call from elsewhere from"));
    stack_of(WL3_COUNT(by_keepalive), by_keepalive);
    server_bye_detour(&p2p_server, GUEST_ID, NULL);
    CHECK(said("p2p server: a keep-alive timeout from 76561198000000077"));
    reset("Steam's P2PSessionConnectFail on a guest and on the host", true);
    client_fail_detour(&p2p_client, &fail, NULL);
    CHECK(said("drop_diagnostics: p2p client: Steam reports P2PSessionConnectFail for 76561198000000002, error 4 (timeout); host 76561198000000002, "
               "connection state 2: the connection to the host closes") && called("client_fail", &p2p_client) && last_call.p == &fail);
    fail.remote = GUEST_ID;
    fail.error = 3;
    client_fail_detour(&p2p_client, &fail, NULL);
    CHECK(said("error 3 (destination not logged in)") && said(": ignored"));
    fail.remote = HOST_ID;
    F(uint8_t, &p2p_client, CLIENT_STATE) = 0;
    client_fail_detour(&p2p_client, &fail, NULL);
    CHECK(said(": ignored"));
    fail.remote = GUEST_ID;
    fail.error = 9;
    server_fail_detour(&p2p_server, &fail, NULL);
    CHECK(said("drop_diagnostics: p2p server: Steam reports P2PSessionConnectFail for 76561198000000077, error 9 (unknown): that guest's connection "
               "closes if it has one") && last_call.p == &fail);
    reset("a local disconnect on the host, by connection and by peer, with its callers and the base game's answer", true);
    {
        wl3_drop_frame from[] = {{0x10C7890u, 0x10C7850u}, {0x2A7E640u, 0x2A7E5F0u}, {0x1D685F0u, 0x1D685D0u}};
        stack_of(WL3_COUNT(from), from);
    }
    CHECK(server_drop_id_detour(&p2p_server, 3, NULL) && called("drop_id", &p2p_server) && last_call.a == 3);
    CHECK(said("drop_diagnostics: p2p server: this PC disconnects connection 3, from P2PSteamTransport.Disconnect(hostId, connectionId) < "
               "NetworkTransport.Disconnect < NetworkConnection.Disconnect; the receive loop sends it 'P' and closes the connection if it is a current "
               "connection"));
    CHECK(!server_drop_id_detour(&p2p_server, 7, NULL));
    {
        wl3_drop_frame from[] = {{0x10C7964u, 0x10C78B0u}, {0xAFD01Au, 0xAFCEE0u}, {0, 0}, {0xAFC1AAu, 0xAFC120u}};
        stack_of(WL3_COUNT(from), from);
    }
    CHECK(!server_drop_peer_detour(&p2p_server, GUEST_ID, NULL) && server_drop_peer_detour(&p2p_server, HOST_ID, NULL));
    CHECK(said("this PC disconnects 76561198000000002, from P2PSteamTransport.Disconnect(CSteamID) < WL3SteamSessionManager.OnRemotePlayerLeftLobby < mod < "
               "WL3SteamSessionManager.OnLobbyChatUpdated;"));
    reset("a local disconnect on a guest", true);
    {
        wl3_drop_frame from[] = {{0x10C93BEu, 0x10C93A0u}};
        stack_of(WL3_COUNT(from), from);
    }
    client_drop_detour(&p2p_client, NULL);
    CHECK(said("drop_diagnostics: p2p client: this PC disconnects from host 76561198000000002 (connection state 2), from P2PSteamTransport.Shutdown; it "
               "sends 'P' and closes the connection") && called("client_drop", &p2p_client));
}

/* ---- Steam's servers ---- */
static void steam(void) {
    char self_tag;
    reset("Steam's log-off: its EResult by number and name, then the base game's callback with the same result", true);
    logged_off_detour(&self_tag, 3, NULL);
    CHECK(logs == 1 && said("drop_diagnostics: Steam: this PC lost its connection to Steam's servers (SteamServersDisconnected_t, EResult 3 "
                           "NoConnection); the game raises its lobby error (EventInfo_OnLobbyError 1)") &&
          called("logged_off", &self_tag) && last_call.a == 3);
    reset("Steam's log-on after a log-off says how long Steam's servers were gone", true);
    logged_off_detour(&self_tag, 16, NULL);
    CHECK(said("EResult 16 Timeout"));
    fake_ms += 12345;
    originals = 0;
    logged_on_detour(&self_tag, 0, NULL);
    CHECK(said("drop_diagnostics: Steam: this PC is connected to Steam's servers (SteamServersConnected_t), 12.345 s after it lost them") &&
          called("logged_on", &self_tag));
    reset("a log-on with no log-off before it (the session's first) has no time", true);
    logged_on_detour(&self_tag, 0, NULL);
    CHECK(said("(SteamServersConnected_t)") && !said("after it lost them") && called("logged_on", &self_tag));
    reset("an EResult outside the names reads other", true);
    logged_off_detour(&self_tag, 999, NULL);
    CHECK(said("EResult 999 other") && last_call.a == 999);
}

/* ---- off, the cap, the capture ---- */
static void inactive(void) {
    lobby_update u = {LOBBY_ID, GUEST_ID, GUEST_ID, 2};
    connect_fail fail = {HOST_ID, 4};
    reset("with the feature off every hook is the base game's call: same arguments, no line, no stack read, no Steam ID call", false);
    chat_detour(&session, &u, NULL);
    CHECK(called("chat", &session) && last_call.p == &u);
    originals = 0;
    local_left_detour(&session, 8, NULL);
    CHECK(called("local_left", &session) && last_call.a == 8);
    originals = 0;
    leave_detour(&session, NULL);
    CHECK(called("leave", &session));
    originals = 0;
    dfn_detour(&session, (const MethodInfo *)&steam_id_method);
    CHECK(called("dfn", &session) && last_call.m == (const MethodInfo *)&steam_id_method);
    originals = 0;
    client_bye_detour(&p2p_client, HOST_ID, NULL);
    CHECK(called("client_bye", &p2p_client));
    originals = 0;
    server_bye_detour(&p2p_server, GUEST_ID, NULL);
    CHECK(called("server_bye", &p2p_server));
    originals = 0;
    client_fail_detour(&p2p_client, &fail, NULL);
    CHECK(called("client_fail", &p2p_client));
    originals = 0;
    server_fail_detour(&p2p_server, &fail, NULL);
    CHECK(called("server_fail", &p2p_server));
    originals = 0;
    CHECK(server_drop_id_detour(&p2p_server, 3, NULL) && called("drop_id", &p2p_server));
    originals = 0;
    CHECK(server_drop_peer_detour(&p2p_server, HOST_ID, NULL) && called("drop_peer", &p2p_server));
    originals = 0;
    client_drop_detour(&p2p_client, NULL);
    CHECK(called("client_drop", &p2p_client));
    originals = 0;
    logged_off_detour(&session, 3, NULL);
    CHECK(called("logged_off", &session) && last_call.a == 3);
    originals = 0;
    logged_on_detour(&session, 0, NULL);
    CHECK(called("logged_on", &session));
    CHECK(!logs && !captures && !steam_id_reads && !logged_off_at);
}
static void cap(void) {
    lobby_update u = {LOBBY_ID, GUEST_ID, GUEST_ID, 2};
    reset("the lines stop at the cap, the last saying so, and the base game's methods still run", true);
    for (unsigned i = 0; i < LINE_LIMIT + 5; ++i) {
        chat_detour(&session, &u, NULL);
        if (i + 1 == LINE_LIMIT) CHECK(said("; later drop_diagnostics lines are dropped"));
        if (i + 2 == LINE_LIMIT) CHECK(!said("later drop_diagnostics"));
    }
    CHECK(logs == (int)LINE_LIMIT && originals == (int)LINE_LIMIT + 5 && steam_id_reads == (int)LINE_LIMIT);
    scenario = "the cap is one for every hook: past it the transport and Steam lines are dropped too, their originals still run";
    originals = 0;
    client_bye_detour(&p2p_client, HOST_ID, NULL);
    (void)server_drop_id_detour(&p2p_server, 3, NULL);
    logged_off_detour(&session, 3, NULL);
    logged_on_detour(&session, 0, NULL);
    CHECK(logs == (int)LINE_LIMIT && originals == 4 && !logged_off_at);
}
/* Called through a pointer so that no call site inlines it and its own frame is on the stack. */
static size_t (*volatile frames_of)(wl3_drop_frame *, size_t) = game_frames;
/* The addition keeps the call from becoming a tail jump, which would leave this frame off the stack. */
static __declspec(noinline) size_t capture_from_here(wl3_drop_frame *out, size_t max) { return frames_of(out, max) + (size_t)(max == 0); }
static __declspec(noinline) void capture(void) {
    wl3_drop_frame frames[8];
    DWORD64 base = 0;
    PRUNTIME_FUNCTION f;
    size_t n;
    scenario = "the stack capture: frames by the method they return into, the leading frames outside the image skipped";
    image_base = GetModuleHandleA(NULL);
    n = frames_of(frames, WL3_COUNT(frames));
    CHECK(n >= 2 && frames[0].entry == wl3_rva_of((const void *)(uintptr_t)game_frames) && frames[0].ret > frames[0].entry);
    CHECK(frames[1].entry == wl3_rva_of((const void *)(uintptr_t)capture) && frames[1].ret > frames[1].entry);
    f = RtlLookupFunctionEntry((DWORD64)(uintptr_t)game_frames, &base, NULL);
    CHECK(f != NULL);
    if (f) {
        excluded_begin = base + f->BeginAddress;
        excluded_end = base + f->EndAddress;
    }
    n = capture_from_here(frames, WL3_COUNT(frames));
    CHECK(n >= 2 && frames[0].entry == wl3_rva_of((const void *)(uintptr_t)capture_from_here) && frames[1].entry == wl3_rva_of((const void *)(uintptr_t)capture));
    CHECK(frames_of(frames, 1) == 1);
    excluded_begin = excluded_end = 0;
    image_base = NULL;
    CHECK(!frames_of(frames, WL3_COUNT(frames)));
}

static void post_checks(void) {
    scenario = "post_init: GetSteamID and the Steam structs' layouts";
    unresolved = RESOLVE_ALL;
    logs = 0;
    CHECK(post() == 1 && logs == 1 && strstr(last_line, "drop_diagnostics ready:"));
    for (int u = NO_STEAM_ID; u < RESOLVE_CASES; ++u) {
        unresolved = u;
        logs = 0;
        CHECK(post() == 0 && logs == 1 && strstr(last_line, "drop_diagnostics post_init FAIL"));
    }
    unresolved = RESOLVE_ALL;
    scenario = "descriptor: flags 0, thirteen hooks with their originals, ui_api its only dependency";
    CHECK(drop_diagnostics.flags == 0 && drop_diagnostics.hook_count == 13 && !drop_diagnostics.patch_count && drop_diagnostics.post_init == post);
    CHECK(drop_diagnostics.dependency_count == 1 && !strcmp(drop_diagnostics.dependencies[0], "ui_api") && drop_diagnostics.offset_count == WL3_COUNT(offsets));
    {
        static const struct {
            DWORD rva;
            size_t stolen;
            void *detour, *original;
        } want[] = {{0xAFC120u, 5, (void *)chat_detour, (void *)&chat_original},
                    {0xAFCC30u, 5, (void *)local_left_detour, (void *)&local_left_original},
                    {0xAFBD10u, 6, (void *)leave_detour, (void *)&leave_original},
                    {0xAFAB40u, 7, (void *)dfn_detour, (void *)&dfn_original},
                    {0x10C08E0u, 5, (void *)client_bye_detour, (void *)&client_bye_original},
                    {0x10D19D0u, 5, (void *)server_bye_detour, (void *)&server_bye_original},
                    {0x10C06E0u, 5, (void *)client_fail_detour, (void *)&client_fail_original},
                    {0x10D1740u, 5, (void *)server_fail_detour, (void *)&server_fail_original},
                    {0x10D0A20u, 6, (void *)server_drop_id_detour, (void *)&server_drop_id_original},
                    {0x10D0AB0u, 5, (void *)server_drop_peer_detour, (void *)&server_drop_peer_original},
                    {0x10C03B0u, 9, (void *)client_drop_detour, (void *)&client_drop_original},
                    {0x991620u, 6, (void *)logged_off_detour, (void *)&logged_off_original},
                    {0x991660u, 11, (void *)logged_on_detour, (void *)&logged_on_original}};
        for (size_t i = 0; i < WL3_COUNT(want); ++i)
            CHECK(hooks[i].site.rva == want[i].rva && hooks[i].stolen == want[i].stolen && hooks[i].detour == want[i].detour &&
                  hooks[i].original_storage == want[i].original && !hooks[i].site.mask);
        CHECK(hooks[3].site.fixup_count == 1 && hooks[3].site.fixups[0].offset == 3 && hooks[3].site.fixups[0].end == 7 && hooks[3].site.fixups[0].kind == WL3_REL32);
        CHECK(hooks[12].site.fixup_count == 1 && hooks[12].site.fixups[0].offset == 6 && hooks[12].site.fixups[0].end == 11 &&
              hooks[12].site.fixups[0].kind == WL3_RIP32);
    }
}

/* ---- the sites, and the call sites and frames the causes rest on, against the image ---- */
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
static bool branches(FILE *f, uint32_t at, unsigned char opcode, uint32_t target) {
    unsigned char b[5];
    int32_t rel;
    if (!read_image(f, at, b, sizeof(b)) || b[0] != opcode) return false;
    memcpy(&rel, b + 1, sizeof(rel));
    return at + 5u + (uint32_t)rel == target;
}
static bool rip_loads(FILE *f, uint32_t at, uint32_t slot) {
    unsigned char b[7];
    int32_t disp;
    if (!read_image(f, at, b, sizeof(b)) || b[0] != 0x4c || b[1] != 0x8b || (b[2] & 0xC7) != 0x05) return false;
    memcpy(&disp, b + 3, sizeof(disp));
    return at + 7u + (uint32_t)disp == slot;
}
static void sites(const char *path) {
    FILE *f = NULL;
    unsigned char bytes[64];
    HMODULE image;
    scenario = "sites";
    if (!path) {
        printf("SKIP drop_diagnostics sites against the image: no GameAssembly.dll given\n");
        return;
    }
    if (fopen_s(&f, path, "rb") || !f) {
        printf("FAIL drop_diagnostics: cannot open %s\n", path);
        ++failures;
        return;
    }
    for (size_t i = 0; i < WL3_COUNT(hooks); ++i)
        CHECK(hooks[i].site.length <= sizeof(bytes) && read_image(f, hooks[i].site.rva, bytes, hooks[i].site.length) &&
              !memcmp(bytes, hooks[i].site.expected, hooks[i].site.length));
    scenario = "sites: the 'P' branches call the handlers and return where the cause expects; DisconnectFromNetwork jumps to LeaveSession";
    CHECK(branches(f, WL3_DROP_CLIENT_MESSAGE_RETURN - 5u, 0xe8, 0x10C08E0u) && branches(f, WL3_DROP_SERVER_MESSAGE_RETURN - 5u, 0xe8, 0x10D19D0u));
    CHECK(branches(f, 0xAFAB42u, 0xe9, 0xAFBD10u));
    CHECK(branches(f, 0xAFC1BCu, 0xe8, 0xAFCC30u) && branches(f, 0xAFBE7Eu, 0xe8, 0xAFCC30u) && branches(f, 0xAFC1A5u, 0xe8, 0xAFCEE0u));
    CHECK(read_image(f, 0x13A2950u, bytes, 2) && bytes[0] == 0xff && bytes[1] == 0x10);
    scenario = "sites: SteamManagerInXile.Init registers OnLoggedOn and OnLoggedOff (it loads their MethodInfos at 0x9913A6 and 0x9913EC); "
               "OnLoggedOff raises EventInfo_OnLobbyError";
    CHECK(rip_loads(f, 0x9913A6u, 0x3C33AA8u) && rip_loads(f, 0x9913ECu, 0x3C33B10u) && branches(f, 0x991629u, 0xe8, 0xF98160u));
    {
        long long size = 0;
        unsigned char *whole;
        scenario = "sites: each window occurs once in the image";
        CHECK(!_fseeki64(f, 0, SEEK_END) && (size = _ftelli64(f)) > 0 && !_fseeki64(f, 0, SEEK_SET));
        whole = size > 0 ? malloc((size_t)size) : NULL;
        CHECK(whole && fread(whole, 1, (size_t)size, f) == (size_t)size);
        for (size_t i = 0; whole && i < WL3_COUNT(hooks); ++i) {
            int found = 0;
            for (long long at = 0; at + (long long)hooks[i].site.length <= size; ++at)
                if (whole[at] == hooks[i].site.expected[0] && !memcmp(whole + at, hooks[i].site.expected, hooks[i].site.length)) ++found;
            CHECK(found == 1);
        }
        free(whole);
    }
    fclose(f);
    scenario = "sites: the keep-alive call's chunk unwinds to KeepAliveManager<CSteamID>.Update, and the 'P' returns lie in the receive loops";
    image = LoadLibraryExA(path, NULL, DONT_RESOLVE_DLL_REFERENCES);
    CHECK(image != NULL);
    if (image) {
        DWORD64 base = 0, at = (DWORD64)(uintptr_t)image + 0x13A2952u;
        PRUNTIME_FUNCTION fn = RtlLookupFunctionEntry(at, &base, NULL);
        /* A mapped image that isn't loaded has no registered function table: read the chain by hand from .pdata instead. */
        if (!fn) {
            const unsigned char *b = (const unsigned char *)image;
            const IMAGE_NT_HEADERS64 *nt = (const IMAGE_NT_HEADERS64 *)(b + ((const IMAGE_DOS_HEADER *)b)->e_lfanew);
            const IMAGE_DATA_DIRECTORY *d = &nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_EXCEPTION];
            RUNTIME_FUNCTION *table = (RUNTIME_FUNCTION *)(uintptr_t)(b + d->VirtualAddress);
            size_t count = d->Size / sizeof(*table);
            for (size_t i = 0; i < count; ++i)
                if (table[i].BeginAddress <= 0x13A2952u && 0x13A2952u < table[i].EndAddress) fn = &table[i];
            base = (DWORD64)(uintptr_t)image;
        }
        CHECK(fn != NULL && primary_entry(base, fn)->BeginAddress == WL3_DROP_KEEPALIVE_UPDATE);
        FreeLibrary(image);
    }
}

int main(int argc, char **argv) {
    setvbuf(stdout, NULL, _IONBF, 0);
    rules();
    lobby();
    transport();
    steam();
    inactive();
    cap();
    capture();
    post_checks();
    sites(argc > 1 ? argv[1] : NULL);
    if (failures) return 1;
    printf("PASS drop_diagnostics (%d checks): the member flags, the lobby update's branch, the role and P2P error names and the close cause (a 'P' "
           "from its receive loop, a keep-alive timeout through KeepAliveManager.Update, anything else) read as the base game decides them; each "
           "lobby change, local leave, LeaveSession or DisconnectFromNetwork call, disconnect message, keep-alive timeout, connect failure and "
           "local disconnect gets its line with its peer and callers, and so does each Steam log-off (its EResult) and log-on (how long "
           "after); then the base game's method runs with the same arguments (with the "
           "feature off it alone runs); the lines stop at their cap; the stack capture skips the mod's own frames and names each frame's "
           "method; the sites match the image once each, and the call sites and the keep-alive frame the causes rest on are where the rules "
           "expect\n",
           checks);
    return 0;
}
