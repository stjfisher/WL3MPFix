#include "drop_diagnostics_logic.h"
#include <stdio.h>

static size_t ended(char *out, size_t cap, int n) {
    if (n < 0) {
        out[0] = 0;
        return 0;
    }
    return (size_t)n < cap ? (size_t)n : cap - 1;
}

size_t wl3_drop_member_flags(uint32_t flags, char *out, size_t cap) {
    static const char *const names[] = {"entered", "left", "disconnected", "kicked", "banned"};
    size_t used = 0, i;
    uint32_t other = flags & ~((1u << (sizeof(names) / sizeof(names[0]))) - 1u);
    if (!out || !cap) return 0;
    out[0] = 0;
    if (!flags) return ended(out, cap, snprintf(out, cap, "none"));
    for (i = 0; i < sizeof(names) / sizeof(names[0]); ++i)
        if (flags & 1u << i) used += ended(out + used, cap - used, snprintf(out + used, cap - used, "%s%s", used ? "+" : "", names[i]));
    if (other) used += ended(out + used, cap - used, snprintf(out + used, cap - used, "%s0x%X", used ? "+" : "", other));
    return used;
}

wl3_drop_route wl3_drop_lobby_route(uint64_t update_lobby, uint64_t own_lobby, uint32_t flags, bool local) {
    if (update_lobby != own_lobby) return WL3_DROP_OTHER_LOBBY;
    if (flags & 1u) return WL3_DROP_ENTERED;
    return local ? WL3_DROP_LOCAL_LEAVE : WL3_DROP_REMOTE_LEAVE;
}

const char *wl3_drop_route_text(wl3_drop_route route) {
    switch (route) {
    case WL3_DROP_OTHER_LOBBY:
        return "not this PC's lobby, ignored";
    case WL3_DROP_ENTERED:
        return "a join: the member's profile is fetched";
    case WL3_DROP_LOCAL_LEAVE:
        return "this PC left: OnLocalyPlayerLeftLobby disconnects from remoteP2PConnectionPlayerID and ends the session";
    case WL3_DROP_REMOTE_LEAVE:
        return "another member left: OnRemotePlayerLeftLobby closes that member's P2P connection (on a guest, only the host's)";
    }
    return "?";
}

const char *wl3_drop_role_name(int role) {
    switch (role) {
    case 0:
        return "client";
    case 1:
        return "host";
    case 2:
        return "none";
    default:
        return "?";
    }
}

const char *wl3_drop_session_error_name(unsigned error) {
    static const char *const names[] = {"none", "not running the app", "no rights to the app", "destination not logged in", "timeout"};
    return error < sizeof(names) / sizeof(names[0]) ? names[error] : "unknown";
}

const char *wl3_drop_result_name(int result) {
    static const char *const names[] = {NULL,
                                        "OK",
                                        "Fail",
                                        "NoConnection",
                                        NULL,
                                        "InvalidPassword",
                                        "LoggedInElsewhere",
                                        "InvalidProtocolVer",
                                        "InvalidParam",
                                        "FileNotFound",
                                        "Busy",
                                        "InvalidState",
                                        "InvalidName",
                                        "InvalidEmail",
                                        "DuplicateName",
                                        "AccessDenied",
                                        "Timeout",
                                        "Banned",
                                        "AccountNotFound",
                                        "InvalidSteamID",
                                        "ServiceUnavailable",
                                        "NotLoggedOn",
                                        "Pending",
                                        "EncryptionFailure",
                                        "InsufficientPrivilege",
                                        "LimitExceeded",
                                        "Revoked",
                                        "Expired",
                                        "AlreadyRedeemed",
                                        "DuplicateRequest",
                                        "AlreadyOwned",
                                        "IPNotFound",
                                        "PersistFailed",
                                        "LockingFailed",
                                        "LogonSessionReplaced",
                                        "ConnectFailed",
                                        "HandshakeFailed",
                                        "IOFailure",
                                        "RemoteDisconnect",
                                        "ShoppingCartNotFound",
                                        "Blocked",
                                        "Ignored",
                                        "NoMatch",
                                        "AccountDisabled",
                                        "ServiceReadOnly",
                                        "AccountNotFeatured",
                                        "AdministratorOK",
                                        "ContentVersion",
                                        "TryAnotherCM",
                                        "PasswordRequiredToKickSession",
                                        "AlreadyLoggedInElsewhere"};
    return result >= 0 && (size_t)result < sizeof(names) / sizeof(names[0]) && names[result] ? names[result] : "other";
}

bool wl3_drop_leave_acts(int state, int role) { return state != 0 && role != 2; }

wl3_drop_cause wl3_drop_cause_of(const wl3_drop_frame *frames, size_t n, uint32_t message_return) {
    size_t i;
    if (!frames || !n) return WL3_DROP_BY_OTHER;
    if (frames[0].ret == message_return) return WL3_DROP_BY_MESSAGE;
    for (i = 0; i < n && i < WL3_DROP_CAUSE_DEPTH; ++i)
        if (frames[i].entry == WL3_DROP_KEEPALIVE_UPDATE) return WL3_DROP_BY_KEEPALIVE;
    return WL3_DROP_BY_OTHER;
}

const char *wl3_drop_cause_text(wl3_drop_cause cause) {
    switch (cause) {
    case WL3_DROP_BY_MESSAGE:
        return "a disconnect message ('P')";
    case WL3_DROP_BY_KEEPALIVE:
        return "a keep-alive timeout";
    case WL3_DROP_BY_OTHER:
        return "a call from elsewhere";
    }
    return "?";
}

static const char *known_method(uint32_t entry) {
    static const struct {
        uint32_t entry;
        const char *name;
    } known[] = {
        {0xAFC120u, "WL3SteamSessionManager.OnLobbyChatUpdated"},
        {0xAFCC30u, "WL3SteamSessionManager.OnLocalyPlayerLeftLobby"},
        {0xAFCEE0u, "WL3SteamSessionManager.OnRemotePlayerLeftLobby"},
        {0xAFBD10u, "WL3SteamSessionManager.LeaveSession"},
        {0xAFA650u, "WL3SteamSessionManager.AcceptInvitation"},
        {0x10C78B0u, "P2PSteamTransport.Disconnect(CSteamID)"},
        {0x10C7850u, "P2PSteamTransport.Disconnect(hostId, connectionId)"},
        {0x10C8ED0u, "P2PSteamTransport.ServerDisconnect"},
        {0x10C73E0u, "P2PSteamTransport.ClientDisconnect"},
        {0x10C93A0u, "P2PSteamTransport.Shutdown"},
        {0x10C0580u, "P2PSteam.Client.Disconnect"},
        {0x10D5750u, "P2PSteam.Client receive loop"},
        {0x10D4E40u, "P2PSteam.Server receive loop"},
        {WL3_DROP_KEEPALIVE_UPDATE, "KeepAliveManager<CSteamID>.Update"},
        {0x201F6E0u, "Action<CSteamID>.Invoke"},
        {0x2A7E5F0u, "NetworkTransport.Disconnect"},
        {0x1D685D0u, "NetworkConnection.Disconnect"},
        {0x1D62EF0u, "NetworkClient.Disconnect"},
        {0x1F74BB0u, "NetworkServer.DisconnectAll"},
    };
    size_t i;
    for (i = 0; i < sizeof(known) / sizeof(known[0]); ++i)
        if (known[i].entry == entry) return known[i].name;
    return NULL;
}

size_t wl3_drop_frames_text(const wl3_drop_frame *frames, size_t n, char *out, size_t cap) {
    size_t used = 0, i;
    bool in_mod = false;
    if (!out || !cap) return 0;
    out[0] = 0;
    for (i = 0; frames && i < n && used + 1 < cap; ++i) {
        const char *name = known_method(frames[i].entry);
        const char *sep = used ? " < " : "";
        if (!frames[i].entry) {
            if (!in_mod) used += ended(out + used, cap - used, snprintf(out + used, cap - used, "%smod", sep));
            in_mod = true;
            continue;
        }
        in_mod = false;
        used += name ? ended(out + used, cap - used, snprintf(out + used, cap - used, "%s%s", sep, name))
                     : ended(out + used, cap - used, snprintf(out + used, cap - used, "%s0x%X", sep, frames[i].entry));
    }
    if (!used) used = ended(out, cap, snprintf(out, cap, "?"));
    return used;
}
