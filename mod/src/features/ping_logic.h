#pragma once
/* t32-ping pure logic shared by ping.c and test/test_ping.c (implementation: ping_logic.c). */
#include <stddef.h>
#include <stdint.h>

#define WL3_PING_WIRE_LEN 28
#define WL3_PING_VERSION 1
#define WL3_PING_KIND_REQUEST 1
#define WL3_PING_KIND_SHOW 2
/* Rate limit: at most WL3_PING_BURST pings per window per player. The pinging guest pre-checks with the full
 * window; the host (authoritative) allows WL3_PING_HOST_SLACK_MS less so network jitter that bunches three
 * legitimate requests together is not refused. */
#define WL3_PING_BURST 3
#define WL3_PING_WINDOW_MS 3000u
#define WL3_PING_HOST_SLACK_MS 300u
/* Marker timeline (seconds). */
#define WL3_PING_DURATION 4.0f
#define WL3_PING_RINGS 3

enum wl3_ping_verdict {
    WL3_PING_OK = 0,
    WL3_PING_NOT_PLAYER,  /* transport sender is not an assigned player (unknown/-1, NPC faction) */
    WL3_PING_FORGED,      /* claimed owner differs from the authenticated sender */
    WL3_PING_BAD_POS,     /* non-finite or absurd coordinates */
    WL3_PING_WRONG_SCENE, /* sender's scene token differs from the host's current scene */
    WL3_PING_RATE,        /* more than WL3_PING_BURST pings inside the window */
    WL3_PING_VERDICTS
};

typedef struct { uint32_t stamp[WL3_PING_BURST]; int count; } wl3_ping_limiter;

int wl3_ping_player_faction(int32_t f);
int wl3_ping_position_ok(const float p[3]);
uint32_t wl3_ping_scene_token(const char *utf8);
int wl3_ping_encode(unsigned char out[WL3_PING_WIRE_LEN], int kind, uint32_t seq, int32_t owner, uint32_t scene, const float pos[3]);
int wl3_ping_decode(const unsigned char *in, size_t len, int kind, uint32_t *seq, int32_t *owner, uint32_t *scene, float pos[3]);
int wl3_ping_rate_allow(wl3_ping_limiter *l, uint32_t now_ms, uint32_t window_ms);
int wl3_ping_host_check(int sender_faction, int32_t claimed_owner, uint32_t claimed_scene, uint32_t host_scene, const float pos[3]);
const char *wl3_ping_verdict_name(int verdict);
void wl3_ping_ring_state(float t, int k, float *scale, int *visible);
void wl3_ping_emission(const float rgba[4], float peak, float out[4]);

/* ---- fix round 1 ----------------------------------------------------------------------------------------------- */
/* MaxPlayers=2 capability handshake (same 28-byte layout; seq = capability version, owner = sender's faction, scene 0,
 * position 0). Only a guest ever speaks first (HELLO, at most WL3_PING_HELLO_MAX times per connection); the host only
 * answers a HELLO (HELLO_ACK), so a modded host never sends anything to a guest that has not proved it is modded. */
#define WL3_PING_KIND_HELLO 3
#define WL3_PING_KIND_HELLO_ACK 4
#define WL3_PING_CAPS 1
#define WL3_PING_HELLO_DELAY_MS 5000u  /* guest: first HELLO after this long in gameplay on the connection */
#define WL3_PING_HELLO_RETRY_MS 20000u /* guest: one retry if no HELLO_ACK came back */
#define WL3_PING_HELLO_MAX 2
int wl3_ping_encode_hello(unsigned char out[WL3_PING_WIRE_LEN], int kind, int32_t owner);
int wl3_ping_decode_hello(const unsigned char *in, size_t len, int kind, uint32_t *caps, int32_t *owner);
typedef struct { uint32_t since, last; int attempts, capable, started; } wl3_ping_hello_state;
/* Guest side: 1 when a HELLO should be sent now. since = when the connection was first seen in gameplay. */
int wl3_ping_hello_due(const wl3_ping_hello_state *h, uint32_t now_ms);

/* Session mode: who sees a ping and through which transport. */
enum wl3_ping_mode {
    WL3_PING_MODE_OFF = 0, /* not in a gameplay scene */
    WL3_PING_MODE_LOCAL,   /* single player: the local marker only, nothing is sent */
    WL3_PING_MODE_NETMSG,  /* MaxPlayers=3 build: every peer passed the lobby protocol check, mod/src/game/netmsg.h */
    WL3_PING_MODE_UNET     /* MaxPlayers=2 build: UNET's public handler API, only to peers that proved the feature */
};
int wl3_ping_session_mode(int max_players, int multiplayer, int gameplay);

/* Alt + right click decision (InputManager.OnButtonDown hook). Anything but WL3_PING_CLICK_PING leaves the click to
 * the game untouched. */
typedef struct {
    int action;    /* RewiredConsts.Action of the button event (RightClick = 67) */
    int alt;       /* Alt held: Unity's Input.GetKey(LeftAlt|RightAlt) AND the OS (GetAsyncKeyState(VK_MENU)) */
    int mode;      /* wl3_ping_session_mode */
    int gameplay;  /* Game.currentState == 2 and not the world map */
    int over_gui;  /* InputManager.IsOverGui: the pointer is over a UI element */
    int on_app;    /* ClickFilterHelper.IsClickedOnThisApp, as the vanilla right-click handler */
    int did_hit;   /* CursorManager.didHit: the game's world cursor is on and has a world point */
    int targeting; /* attack / precision-strike / targeting mode, or the selected PC has an active ability */
} wl3_ping_click_in;
enum wl3_ping_click {
    WL3_PING_CLICK_PING = 0,
    WL3_PING_CLICK_NOT_RIGHT, WL3_PING_CLICK_NO_ALT, WL3_PING_CLICK_OFF, WL3_PING_CLICK_NOT_GAMEPLAY,
    WL3_PING_CLICK_OVER_GUI, WL3_PING_CLICK_OFF_APP, WL3_PING_CLICK_TARGETING, WL3_PING_CLICK_NO_POINT,
    WL3_PING_CLICK_REASONS
};
#define WL3_PING_ACTION_RIGHT_CLICK 67
int wl3_ping_click_decide(const wl3_ping_click_in *in);
const char *wl3_ping_click_name(int decision);
