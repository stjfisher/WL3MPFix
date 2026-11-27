#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* Steam's EChatMemberStateChange bits (entered 1, left 2, disconnected 4, kicked 8, banned 16). */
size_t wl3_drop_member_flags(uint32_t flags, char *out, size_t cap);

/* WL3SteamSessionManager.OnLobbyChatUpdated's branch for an update: another lobby's is ignored; an "entered" bit fetches
 * the member's profile; any other change of this PC's member runs OnLocalyPlayerLeftLobby, and of another member
 * OnRemotePlayerLeftLobby, which closes that member's P2P connection (a guest's only when it is the host). */
typedef enum { WL3_DROP_OTHER_LOBBY, WL3_DROP_ENTERED, WL3_DROP_LOCAL_LEAVE, WL3_DROP_REMOTE_LEAVE } wl3_drop_route;
wl3_drop_route wl3_drop_lobby_route(uint64_t update_lobby, uint64_t own_lobby, uint32_t flags, bool local);
const char *wl3_drop_route_text(wl3_drop_route route);

const char *wl3_drop_role_name(int role);                 /* SessionRole */
const char *wl3_drop_session_error_name(unsigned error);  /* EP2PSessionError */
const char *wl3_drop_result_name(int result);              /* Steamworks.EResult */
/* LeaveSession, which DisconnectFromNetwork jumps to, leaves the lobby only from a session (State not NotInLobby) with
 * a role (not None). */
bool wl3_drop_leave_acts(int state, int role);

/* A stack frame as GameAssembly RVAs: the return address and the entry of the method it returns into, both 0 outside
 * the image (the mod's own frames). */
typedef struct {
    uint32_t ret, entry;
} wl3_drop_frame;
/* Why a P2PSteam disconnect handler (Client.OnReceivedDisconnectMessage, Server.OnReceivedDisconnectMsg) runs: called
 * straight from its receive loop's 'P' branch, the peer sent the disconnect message; reached through
 * KeepAliveManager<CSteamID>.Update's OnKeepAliveTimeout delegate, the keep-alive timed out. frames[0] is the caller. */
typedef enum { WL3_DROP_BY_MESSAGE, WL3_DROP_BY_KEEPALIVE, WL3_DROP_BY_OTHER } wl3_drop_cause;
#define WL3_DROP_KEEPALIVE_UPDATE 0x13A2790u
#define WL3_DROP_CLIENT_MESSAGE_RETURN 0x10D5908u
#define WL3_DROP_SERVER_MESSAGE_RETURN 0x10D518Au
#define WL3_DROP_CAUSE_DEPTH 4u
wl3_drop_cause wl3_drop_cause_of(const wl3_drop_frame *frames, size_t n, uint32_t message_return);
const char *wl3_drop_cause_text(wl3_drop_cause cause);

size_t wl3_drop_frames_text(const wl3_drop_frame *frames, size_t n, char *out, size_t cap);
