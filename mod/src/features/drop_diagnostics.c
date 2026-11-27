/* drop_diagnostics: on every PC, a line for each Steam lobby member change and for each cause of a P2P connection close.
 *
 * Every close path is silent in the base game: P2PSteamTransport queues each disconnect with error 0, so UNET's error
 * lines never appear. The paths: Steam's lobby update (WL3SteamSessionManager.OnLobbyChatUpdated, whose leave branches
 * close P2P connections), a local lobby leave (OnLocalyPlayerLeftLobby, from that update or from LeaveSession, which
 * DisconnectFromNetwork jumps to), the disconnect message 'P' and the keep-alive timeout (both run P2PSteam's
 * Client.OnReceivedDisconnectMessage or Server.OnReceivedDisconnectMsg), Steam's P2PSessionConnectFail_t (OnConnectFail),
 * and a local disconnect (Server.Disconnect marks the connection, P2PSteam.Client.AsyncDisconnect sends 'P'). Each hook
 * writes its line before the base game's method runs, then runs it unchanged. lobby_capacity owns
 * OnRemotePlayerLeftLobby (its three-player guest line follows this feature's member line), so the member line comes
 * from OnLobbyChatUpdated, its only caller. Steam's own log-off and log-on callbacks (SteamManagerInXile.OnLoggedOff and
 * OnLoggedOn, which SteamManagerInXile.Init registers) get a line too: a PC that loses Steam's servers raises the game's
 * lobby error. Steam only: GOG's transport isn't hooked. */
#include "../core/framework.h"
#include "../core/il2cpp.h"
#include "drop_diagnostics_logic.h"
#include "log_cap.h"
#include "ui_api.h"
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#define F(t, p, o) (*(t *)((unsigned char *)(p) + (o)))
#define SESSION_REMOTE 0x38u
#define SESSION_LOBBY 0xA8u
#define SESSION_ROLE 0xBCu
#define SESSION_STATE 0xD8u
#define CLIENT_STATE 0x50u
#define CLIENT_HOST 0x54u
#define LINE_LIMIT 200u
#define FRAMES 16u

typedef struct {
    uint64_t lobby, changed, making;
    uint32_t flags;
} lobby_update; /* Steamworks.LobbyChatUpdate_t */
typedef struct {
    uint64_t remote;
    uint8_t error;
} connect_fail; /* Steamworks.P2PSessionConnectFail_t */

typedef void (*update_fn)(void *, const lobby_update *, const MethodInfo *);
typedef void (*reason_fn)(void *, uint32_t, const MethodInfo *);
typedef void (*plain_fn)(void *, const MethodInfo *);
typedef void (*peer_fn)(void *, uint64_t, const MethodInfo *);
typedef void (*fail_fn)(void *, const connect_fail *, const MethodInfo *);
typedef bool (*drop_id_fn)(void *, int32_t, const MethodInfo *);
typedef bool (*drop_peer_fn)(void *, uint64_t, const MethodInfo *);
typedef void (*logged_off_fn)(void *, int32_t, const MethodInfo *);
typedef void (*logged_on_fn)(void *, uint8_t, const MethodInfo *);

static wl3_feature drop_diagnostics;
static update_fn chat_original;
static reason_fn local_left_original;
static plain_fn leave_original, dfn_original, client_drop_original;
static peer_fn client_bye_original, server_bye_original;
static fail_fn client_fail_original, server_fail_original;
static drop_id_fn server_drop_id_original;
static drop_peer_fn server_drop_peer_original;
static logged_off_fn logged_off_original;
static logged_on_fn logged_on_original;
static const MethodInfo *steam_id_m;
static unsigned lines_written;
static uint64_t logged_off_at;
static uint64_t tick_ms(void) { return GetTickCount64(); }
static uint64_t (*now_ms)(void) = tick_ms;

/* A function split into chunks has chained unwind info (UNW_FLAG_CHAININFO): a chunk's UNWIND_INFO ends, after its
 * unwind codes (padded to an even count), with the RUNTIME_FUNCTION of the chunk it continues, the last one the
 * function's own. */
static PRUNTIME_FUNCTION primary_entry(DWORD64 base, PRUNTIME_FUNCTION f) {
    for (int depth = 0; depth < 8; ++depth) {
        const unsigned char *unwind = (const unsigned char *)(uintptr_t)(base + (f->UnwindData & ~1u));
        if (!(unwind[0] >> 3 & 4u)) break;
        f = (PRUNTIME_FUNCTION)(uintptr_t)(unwind + 4 + (((size_t)unwind[2] + 1u) & ~(size_t)1) * 2u);
    }
    return f;
}
/* The caller first: the leading frames outside GameAssembly are this feature's own. */
static size_t game_frames(wl3_drop_frame *out, size_t max) {
    void *raw[FRAMES];
    USHORT n = RtlCaptureStackBackTrace(0, FRAMES, raw, NULL);
    size_t k = 0;
    USHORT i = 0;
    while (i < n && !wl3_rva_of(raw[i])) ++i;
    for (; i < n && k < max; ++i, ++k) {
        DWORD64 base = 0;
        PRUNTIME_FUNCTION f;
        out[k].ret = wl3_rva_of(raw[i]);
        out[k].entry = out[k].ret && (f = RtlLookupFunctionEntry((DWORD64)(uintptr_t)raw[i], &base, NULL)) != NULL
                           ? wl3_rva_of((const void *)(uintptr_t)(base + primary_entry(base, f)->BeginAddress))
                           : 0;
    }
    return k;
}
static size_t (*capture_frames)(wl3_drop_frame *out, size_t max) = game_frames;

static bool admit(bool *last) {
    wl3_log_cap_verdict v;
    if (!wl3_feature_active(&drop_diagnostics)) return false;
    v = wl3_log_cap_admit(lines_written, LINE_LIMIT);
    if (v == WL3_LOG_CAP_DROP) return false;
    ++lines_written;
    *last = v == WL3_LOG_CAP_WRITE_LAST;
    return true;
}
static const char *tail(bool last) { return last ? "; later drop_diagnostics lines are dropped" : ""; }
static void callers(char *out, size_t cap) {
    wl3_drop_frame frames[8];
    (void)wl3_drop_frames_text(frames, capture_frames(frames, WL3_COUNT(frames)), out, cap);
}
static uint64_t own_steam_id(void) {
    void *boxed = NULL, *value;
    return wl3_ui_invoke_quiet(steam_id_m, NULL, NULL, &boxed) && (value = wl3_ui_unbox(boxed)) != NULL ? *(uint64_t *)value : 0;
}
static uint64_t client_host(void *client) {
    uint64_t host;
    memcpy(&host, (unsigned char *)client + CLIENT_HOST, sizeof(host));
    return host;
}

static void chat_detour(void *self, const lobby_update *u, const MethodInfo *m) {
    bool last;
    if (self && u && admit(&last)) {
        char flags[96];
        uint64_t own = own_steam_id();
        bool local = own && u->changed == own;
        (void)wl3_drop_member_flags(u->flags, flags, sizeof(flags));
        wl3_log("drop_diagnostics: lobby %llu member %llu (%s) %s, by %llu; this PC is %s, session state %d: %s%s", (unsigned long long)u->lobby,
                (unsigned long long)u->changed, local ? "this PC" : own ? "another PC" : "this PC's Steam ID unread", flags, (unsigned long long)u->making,
                wl3_drop_role_name(F(int32_t, self, SESSION_ROLE)), F(int32_t, self, SESSION_STATE),
                wl3_drop_route_text(wl3_drop_lobby_route(u->lobby, F(uint64_t, self, SESSION_LOBBY), u->flags, local)), tail(last));
    }
    chat_original(self, u, m);
}
static void local_left_detour(void *self, uint32_t reason, const MethodInfo *m) {
    bool last;
    if (self && admit(&last)) {
        char flags[96], from[384];
        (void)wl3_drop_member_flags(reason, flags, sizeof(flags));
        callers(from, sizeof(from));
        wl3_log("drop_diagnostics: this PC leaves lobby %llu, reason %u (%s), from %s; this PC is %s, session state %d; it disconnects from %llu%s",
                (unsigned long long)F(uint64_t, self, SESSION_LOBBY), reason, flags, from, wl3_drop_role_name(F(int32_t, self, SESSION_ROLE)),
                F(int32_t, self, SESSION_STATE), (unsigned long long)F(uint64_t, self, SESSION_REMOTE), tail(last));
    }
    local_left_original(self, reason, m);
}
static void note_leave(void *self, const char *what) {
    bool last;
    if (self && admit(&last)) {
        char from[384];
        int state = F(int32_t, self, SESSION_STATE), role = F(int32_t, self, SESSION_ROLE);
        callers(from, sizeof(from));
        wl3_log("drop_diagnostics: %s from %s; session state %d, this PC is %s, lobby %llu: %s%s", what, from, state, wl3_drop_role_name(role),
                (unsigned long long)F(uint64_t, self, SESSION_LOBBY),
                wl3_drop_leave_acts(state, role) ? "it leaves the lobby (OnLocalyPlayerLeftLobby, reason 2)" : "nothing to leave", tail(last));
    }
}
static void leave_detour(void *self, const MethodInfo *m) {
    note_leave(self, "LeaveSession");
    leave_original(self, m);
}
/* DisconnectFromNetwork is xor edx,edx; jmp LeaveSession: calling LeaveSession's original runs the same code without
 * leave_detour writing a second line for the call. */
static void dfn_detour(void *self, const MethodInfo *m) {
    if (!wl3_feature_active(&drop_diagnostics)) {
        dfn_original(self, m);
        return;
    }
    note_leave(self, "DisconnectFromNetwork (LeaveSession)");
    leave_original(self, NULL);
}

static wl3_drop_cause cause_of(uint32_t message_return) {
    wl3_drop_frame frames[WL3_DROP_CAUSE_DEPTH];
    return wl3_drop_cause_of(frames, capture_frames(frames, WL3_COUNT(frames)), message_return);
}
static void client_bye_detour(void *self, uint64_t remote, const MethodInfo *m) {
    bool last;
    if (self && admit(&last)) {
        uint64_t host = client_host(self);
        uint8_t state = F(uint8_t, self, CLIENT_STATE);
        wl3_log("drop_diagnostics: p2p client: %s from %llu (host %llu, connection state %u): %s%s", wl3_drop_cause_text(cause_of(WL3_DROP_CLIENT_MESSAGE_RETURN)),
                (unsigned long long)remote, (unsigned long long)host, state,
                remote != host ? "ignored, not the host" : state ? "the connection to the host closes" : "already closed, the client is deinitialised",
                tail(last));
    }
    client_bye_original(self, remote, m);
}
static void server_bye_detour(void *self, uint64_t peer, const MethodInfo *m) {
    bool last;
    if (self && admit(&last))
        wl3_log("drop_diagnostics: p2p server: %s from %llu: that guest's connection closes if it is a current connection%s", wl3_drop_cause_text(cause_of(WL3_DROP_SERVER_MESSAGE_RETURN)),
                (unsigned long long)peer, tail(last));
    server_bye_original(self, peer, m);
}
static void client_fail_detour(void *self, const connect_fail *r, const MethodInfo *m) {
    bool last;
    if (self && r && admit(&last)) {
        uint64_t host = client_host(self);
        uint8_t state = F(uint8_t, self, CLIENT_STATE);
        wl3_log("drop_diagnostics: p2p client: Steam reports P2PSessionConnectFail for %llu, error %u (%s); host %llu, connection state %u: %s%s",
                (unsigned long long)r->remote, r->error, wl3_drop_session_error_name(r->error), (unsigned long long)host, state,
                r->remote == host && state ? "the connection to the host closes" : "ignored", tail(last));
    }
    client_fail_original(self, r, m);
}
static void server_fail_detour(void *self, const connect_fail *r, const MethodInfo *m) {
    bool last;
    if (self && r && admit(&last))
        wl3_log("drop_diagnostics: p2p server: Steam reports P2PSessionConnectFail for %llu, error %u (%s): that guest's connection closes if it "
                "has one%s",
                (unsigned long long)r->remote, r->error, wl3_drop_session_error_name(r->error), tail(last));
    server_fail_original(self, r, m);
}
static void note_server_drop(void *self, bool by_connection, int32_t connection, uint64_t remote) {
    bool last;
    if (self && admit(&last)) {
        char from[384], peer[48];
        if (by_connection) _snprintf_s(peer, sizeof(peer), _TRUNCATE, "connection %d", connection);
        else _snprintf_s(peer, sizeof(peer), _TRUNCATE, "%llu", (unsigned long long)remote);
        callers(from, sizeof(from));
        wl3_log("drop_diagnostics: p2p server: this PC disconnects %s, from %s; the receive loop sends it 'P' and closes the connection if it is a current connection%s", peer, from,
                tail(last));
    }
}
static bool server_drop_id_detour(void *self, int32_t connection, const MethodInfo *m) {
    note_server_drop(self, true, connection, 0);
    return server_drop_id_original(self, connection, m);
}
static bool server_drop_peer_detour(void *self, uint64_t remote, const MethodInfo *m) {
    note_server_drop(self, false, 0, remote);
    return server_drop_peer_original(self, remote, m);
}
static void client_drop_detour(void *self, const MethodInfo *m) {
    bool last;
    if (self && admit(&last)) {
        char from[384];
        callers(from, sizeof(from));
        wl3_log("drop_diagnostics: p2p client: this PC disconnects from host %llu (connection state %u), from %s; it sends 'P' and closes the "
                "connection%s",
                (unsigned long long)client_host(self), F(uint8_t, self, CLIENT_STATE), from, tail(last));
    }
    client_drop_original(self, m);
}

static void logged_off_detour(void *self, int32_t result, const MethodInfo *m) {
    bool last;
    if (admit(&last)) {
        logged_off_at = now_ms();
        wl3_log("drop_diagnostics: Steam: this PC lost its connection to Steam's servers (SteamServersDisconnected_t, EResult %d %s); the game "
                "raises its lobby error (EventInfo_OnLobbyError 1)%s",
                result, wl3_drop_result_name(result), tail(last));
    }
    logged_off_original(self, result, m);
}
static void logged_on_detour(void *self, uint8_t param, const MethodInfo *m) {
    bool last;
    if (admit(&last)) {
        char since[80] = "";
        if (logged_off_at) {
            uint64_t ms = now_ms() - logged_off_at;
            _snprintf_s(since, sizeof(since), _TRUNCATE, ", %llu.%03llu s after it lost them", (unsigned long long)(ms / 1000u),
                        (unsigned long long)(ms % 1000u));
        }
        wl3_log("drop_diagnostics: Steam: this PC is connected to Steam's servers (SteamServersConnected_t)%s%s", since, tail(last));
    }
    logged_on_original(self, param, m);
}

/* The lobby and transport hooks: hookgen.py --expect 24 for each, longer where 24 bytes match more than once in the image
 * (the common frame-pointer prologues); their stolen bytes hold no relative operand except DisconnectFromNetwork's final
 * jmp. */
static const unsigned char chat_expected[] = {0x48, 0x89, 0x5c, 0x24, 0x10, 0x57, 0x48, 0x83, 0xec, 0x40, 0x80, 0x3d,
                                              0xb5, 0x4e, 0x0e, 0x03, 0x00, 0x48, 0x8b, 0xda, 0x48, 0x8b, 0xf9, 0x75};
static const unsigned char local_left_expected[] = {0x48, 0x89, 0x4c, 0x24, 0x08, 0x55, 0x48, 0x83, 0xec, 0x40, 0x48, 0x8d,
                                                    0x6c, 0x24, 0x20, 0x48, 0xc7, 0x45, 0x08, 0xfe, 0xff, 0xff, 0xff, 0x48,
                                                    0x89, 0x5d, 0x38, 0x48, 0x8b, 0xd9, 0x80, 0x3d, 0x93, 0x43, 0x0e, 0x03,
                                                    0x00};
static const unsigned char leave_expected[] = {0x40, 0x57, 0x48, 0x83, 0xec, 0x20, 0x80, 0x3d, 0xbc, 0x52, 0x0e, 0x03,
                                               0x00, 0x48, 0x8b, 0xf9, 0x75, 0x12, 0x8b, 0x0d, 0x00, 0xe7, 0x91, 0x02};
/* xor edx,edx; jmp LeaveSession (rel32 to 0xAFBD10): the whole method, so the window stops at its end. */
static const unsigned char dfn_expected[] = {0x33, 0xd2, 0xe9, 0xc9, 0x11, 0x00, 0x00};
static const wl3_fixup dfn_fixups[] = {{3, 7, WL3_REL32}};
static const unsigned char client_bye_expected[] = {0x48, 0x89, 0x5c, 0x24, 0x08, 0x48, 0x89, 0x74, 0x24, 0x10, 0x57, 0x48,
                                                    0x83, 0xec, 0x20, 0x80, 0x3d, 0x16, 0x3e, 0xb2, 0x02, 0x00, 0x48, 0x8b};
static const unsigned char server_bye_expected[] = {0x48, 0x89, 0x54, 0x24, 0x10, 0x48, 0x89, 0x4c, 0x24, 0x08, 0x55, 0x53,
                                                    0x57, 0x48, 0x83, 0xec, 0x40, 0x48, 0x8d, 0x6c, 0x24, 0x20, 0x48, 0xc7,
                                                    0x45, 0x08, 0xfe, 0xff, 0xff, 0xff, 0x48, 0x8b, 0xda, 0x48, 0x8b, 0xf9};
static const unsigned char client_fail_expected[] = {0x48, 0x89, 0x5c, 0x24, 0x08, 0x57, 0x48, 0x83, 0xec, 0x30, 0x80, 0x3d,
                                                     0x22, 0x40, 0xb2, 0x02, 0x00, 0x48, 0x8b, 0xda, 0x48, 0x8b, 0xf9, 0x75};
static const unsigned char server_fail_expected[] = {0x48, 0x89, 0x5c, 0x24, 0x08, 0x57, 0x48, 0x83, 0xec, 0x30, 0x80, 0x3d,
                                                     0x12, 0x30, 0xb1, 0x02, 0x00, 0x48, 0x8b, 0xfa, 0x48, 0x8b, 0xd9, 0x75};
static const unsigned char server_drop_id_expected[] = {0x40, 0x55, 0x48, 0x83, 0xec, 0x40, 0x48, 0x8d, 0x6c, 0x24, 0x20, 0x48,
                                                        0xc7, 0x45, 0x08, 0xfe, 0xff, 0xff, 0xff, 0x48, 0x89, 0x5d, 0x30, 0x48,
                                                        0x89, 0x7d, 0x38, 0x8b, 0xfa, 0x48, 0x8b, 0xd9, 0x80, 0x3d, 0x16, 0x3d,
                                                        0xb1, 0x02, 0x00};
static const unsigned char server_drop_peer_expected[] = {0x48, 0x89, 0x54, 0x24, 0x10, 0x55, 0x48, 0x83, 0xec, 0x40, 0x48, 0x8d,
                                                          0x6c, 0x24, 0x20, 0x48, 0xc7, 0x45, 0x08, 0xfe, 0xff, 0xff, 0xff, 0x48,
                                                          0x89, 0x5d, 0x30, 0x48, 0x8b, 0xd9, 0x80, 0x3d, 0x89, 0x3c, 0xb1, 0x02,
                                                          0x00};
static const unsigned char client_drop_expected[] = {0x40, 0x53, 0x48, 0x81, 0xec, 0xa0, 0x00, 0x00, 0x00, 0x80, 0x3d, 0x4f,
                                                     0x43, 0xb2, 0x02, 0x00, 0x48, 0x8b, 0xd9, 0x75, 0x12, 0x8b, 0x0d, 0xfd};
/* hookgen.py 0x991620: sub rsp,28h; xor edx,edx (6 stolen); then lea ecx,[rdx+1]; call EventInfo_OnLobbyError.Create. */
static const unsigned char logged_off_expected[] = {0x48, 0x83, 0xec, 0x28, 0x33, 0xd2, 0x8d, 0x4a, 0x01, 0xe8, 0x32, 0x6b, 0x60, 0x00, 0x48, 0x85};
/* hookgen.py 0x991660: sub rsp,28h; cmp byte [rip+..],0 (11 stolen, the cmp's displacement relocated). */
static const unsigned char logged_on_expected[] = {0x48, 0x83, 0xec, 0x28, 0x80, 0x3d, 0xa9, 0x68, 0x1f, 0x03, 0x00, 0x75, 0x12, 0x8b, 0x0d, 0xb5};
static const wl3_fixup logged_on_fixups[] = {{6, 11, WL3_RIP32}};
#define SITE(name, rva, bytes) {"drop_diagnostics." name, rva, bytes, NULL, sizeof(bytes), NULL, 0}
static const wl3_hook hooks[] = {
    {SITE("WL3SteamSessionManager.OnLobbyChatUpdated", 0xAFC120, chat_expected), 5, (void *)chat_detour, &chat_original},
    {SITE("WL3SteamSessionManager.OnLocalyPlayerLeftLobby", 0xAFCC30, local_left_expected), 5, (void *)local_left_detour, &local_left_original},
    {SITE("WL3SteamSessionManager.LeaveSession", 0xAFBD10, leave_expected), 6, (void *)leave_detour, &leave_original},
    {{"drop_diagnostics.WL3SteamSessionManager.DisconnectFromNetwork", 0xAFAB40, dfn_expected, NULL, sizeof(dfn_expected), dfn_fixups,
      WL3_COUNT(dfn_fixups)},
     7, (void *)dfn_detour, &dfn_original},
    {SITE("P2PSteam.Client.OnReceivedDisconnectMessage", 0x10C08E0, client_bye_expected), 5, (void *)client_bye_detour, &client_bye_original},
    {SITE("P2PSteam.Server.OnReceivedDisconnectMsg", 0x10D19D0, server_bye_expected), 5, (void *)server_bye_detour, &server_bye_original},
    {SITE("P2PSteam.Client.OnConnectFail", 0x10C06E0, client_fail_expected), 5, (void *)client_fail_detour, &client_fail_original},
    {SITE("P2PSteam.Server.OnConnectFail", 0x10D1740, server_fail_expected), 5, (void *)server_fail_detour, &server_fail_original},
    {SITE("P2PSteam.Server.Disconnect(int)", 0x10D0A20, server_drop_id_expected), 6, (void *)server_drop_id_detour, &server_drop_id_original},
    {SITE("P2PSteam.Server.Disconnect(CSteamID)", 0x10D0AB0, server_drop_peer_expected), 5, (void *)server_drop_peer_detour, &server_drop_peer_original},
    {SITE("P2PSteam.Client.AsyncDisconnect", 0x10C03B0, client_drop_expected), 9, (void *)client_drop_detour, &client_drop_original},
    {SITE("SteamManagerInXile.OnLoggedOff", 0x991620, logged_off_expected), 6, (void *)logged_off_detour, &logged_off_original},
    {{"drop_diagnostics.SteamManagerInXile.OnLoggedOn", 0x991660, logged_on_expected, NULL, sizeof(logged_on_expected), logged_on_fixups,
      WL3_COUNT(logged_on_fixups)},
     11, (void *)logged_on_detour, &logged_on_original},
};
static const wl3_offset_check offsets[] = {
    {"InXile.WL3.Steam", "WL3SteamSessionManager", "remoteP2PConnectionPlayerID", SESSION_REMOTE},
    {"InXile.WL3.Steam", "WL3SteamSessionManager", "lobbyID", SESSION_LOBBY},
    {"InXile.WL3.Steam", "WL3SteamSessionManager", "role", SESSION_ROLE},
    {"InXile.WL3.Steam", "WL3SteamSessionManager", "<State>k__BackingField", SESSION_STATE},
    {"InXile.P2P.P2PSteam", "Client", "state", CLIENT_STATE},
    {"InXile.P2P.P2PSteam", "Client", "hostSteamID", CLIENT_HOST},
};

/* The Steam structs are value types: IL2CPP may report their offsets with the boxed header, so the checks are the
 * fields' distances (for SteamServersDisconnected_t's one field, that it exists). */
static bool distance_ok(const char *klass, const char *first, const char *field, ptrdiff_t expected) {
    Il2CppClass *c = wl3_class("Steamworks", klass);
    ptrdiff_t a = c ? wl3_field_offset(c, first) : -1, b = c ? wl3_field_offset(c, field) : -1;
    return a >= 0 && b >= 0 && b - a == expected;
}
static int post(void) {
    steam_id_m = wl3_method(wl3_class("Steamworks", "SteamUser"), "GetSteamID", 0);
    if (!steam_id_m || !distance_ok("LobbyChatUpdate_t", "m_ulSteamIDLobby", "m_ulSteamIDUserChanged", offsetof(lobby_update, changed)) ||
        !distance_ok("LobbyChatUpdate_t", "m_ulSteamIDLobby", "m_ulSteamIDMakingChange", offsetof(lobby_update, making)) ||
        !distance_ok("LobbyChatUpdate_t", "m_ulSteamIDLobby", "m_rgfChatMemberStateChange", offsetof(lobby_update, flags)) ||
        !distance_ok("P2PSessionConnectFail_t", "m_steamIDRemote", "m_eP2PSessionError", offsetof(connect_fail, error)) ||
        !distance_ok("SteamServersDisconnected_t", "m_eResult", "m_eResult", 0)) {
        wl3_log("drop_diagnostics post_init FAIL: SteamUser.GetSteamID didn't resolve, or LobbyChatUpdate_t / P2PSessionConnectFail_t / "
                "SteamServersDisconnected_t isn't laid out as expected; no drop lines");
        return 0;
    }
    wl3_log("drop_diagnostics ready: every Steam lobby member change, every P2P connection close (and its cause) and every Steam log-off and "
            "log-on gets a line");
    return 1;
}
static const char *const deps[] = {"ui_api"};
static wl3_feature drop_diagnostics = {"drop_diagnostics", 0, NULL, 0, hooks, WL3_COUNT(hooks), offsets, WL3_COUNT(offsets), post, deps,
                                       WL3_COUNT(deps), 0, 0};
WL3_REGISTER(drop_diagnostics);
