/* t32-ping pure logic (ping.c, test/test_ping.c): wire format, rate limiter, host validation, scene token and the
 * marker animation curve. No managed calls, no Windows APIs.
 *
 * Wire (both directions, 28 bytes, little endian), UNET reliable channel 0 through mod/src/game/netmsg.h:
 *   [0] 'P'  [1] 'N'  [2] version (1)  [3] kind (1 = request guest->host 0x7EC0, 2 = show host->guests 0x7EC1)
 *   [4]  u32 sequence  (request: sender's counter; show: host-assigned ping id)
 *   [8]  i32 owner     (request: CLAIMED pinging faction, checked against the authenticated transport;
 *                       show: authoritative pinging faction chosen by the host)
 *   [12] u32 scene     (FNV-1a 32 of Game.CurrentSceneName, UTF-8; a ping never crosses a scene change)
 *   [16] f32 x  [20] f32 y  [24] f32 z   (world point under the pinging player's cursor) */
#include "ping_logic.h"
#include <math.h>
#include <string.h>

static void ping_put32(unsigned char *p, uint32_t v) { p[0] = (unsigned char)v; p[1] = (unsigned char)(v >> 8); p[2] = (unsigned char)(v >> 16); p[3] = (unsigned char)(v >> 24); }
static uint32_t ping_get32(const unsigned char *p) { return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24; }

int wl3_ping_player_faction(int32_t f) { return f == 0 || f == 1 || f == 232; }

/* Game coordinates are a few hundred units; anything beyond these bounds is a corrupt or hostile packet. */
int wl3_ping_position_ok(const float p[3]) {
    int i;
    if (!p) return 0;
    for (i = 0; i < 3; ++i) if (!isfinite(p[i])) return 0;
    return fabsf(p[0]) < 100000.0f && fabsf(p[2]) < 100000.0f && fabsf(p[1]) < 10000.0f;
}

uint32_t wl3_ping_scene_token(const char *utf8) {
    uint32_t h = UINT32_C(2166136261);
    if (!utf8) return 0;
    while (*utf8) { h ^= (unsigned char)*utf8++; h *= UINT32_C(16777619); }
    return h ? h : 1u; /* 0 means "no scene" */
}

int wl3_ping_encode(unsigned char out[WL3_PING_WIRE_LEN], int kind, uint32_t seq, int32_t owner, uint32_t scene, const float pos[3]) {
    uint32_t bits[3];
    if (!out || !pos || (kind != WL3_PING_KIND_REQUEST && kind != WL3_PING_KIND_SHOW) || !wl3_ping_player_faction(owner) ||
        !scene || !wl3_ping_position_ok(pos)) return 0;
    memcpy(bits, pos, sizeof(bits));
    out[0] = 'P'; out[1] = 'N'; out[2] = WL3_PING_VERSION; out[3] = (unsigned char)kind;
    ping_put32(out + 4, seq); ping_put32(out + 8, (uint32_t)owner); ping_put32(out + 12, scene);
    ping_put32(out + 16, bits[0]); ping_put32(out + 20, bits[1]); ping_put32(out + 24, bits[2]);
    return WL3_PING_WIRE_LEN;
}

/* Structural decode only: the owner is returned as sent (a request's owner is an unverified claim). */
int wl3_ping_decode(const unsigned char *in, size_t len, int kind, uint32_t *seq, int32_t *owner, uint32_t *scene, float pos[3]) {
    uint32_t bits[3];
    if (!in || len != WL3_PING_WIRE_LEN || in[0] != 'P' || in[1] != 'N' || in[2] != WL3_PING_VERSION || in[3] != (unsigned char)kind) return 0;
    *seq = ping_get32(in + 4); *owner = (int32_t)ping_get32(in + 8); *scene = ping_get32(in + 12);
    bits[0] = ping_get32(in + 16); bits[1] = ping_get32(in + 20); bits[2] = ping_get32(in + 24);
    memcpy(pos, bits, sizeof(bits));
    return 1;
}

/* Sliding window: allowed when fewer than WL3_PING_BURST accepted pings are younger than window_ms. Records the
 * accepted ping. Unsigned tick arithmetic, so GetTickCount wrap-around is harmless. */
int wl3_ping_rate_allow(wl3_ping_limiter *l, uint32_t now_ms, uint32_t window_ms) {
    int i, live = 0, oldest = 0;
    if (!l) return 0;
    for (i = 0; i < l->count && i < WL3_PING_BURST; ++i) {
        if (now_ms - l->stamp[i] < window_ms) ++live;
        if (l->stamp[i] - l->stamp[oldest] > UINT32_C(0x80000000)) oldest = i; /* earliest stamp */
    }
    if (live >= WL3_PING_BURST) return 0;
    if (l->count < WL3_PING_BURST) l->stamp[l->count++] = now_ms;
    else l->stamp[oldest] = now_ms;
    return 1;
}

/* Host authorisation of a guest's request (everything except the rate limit, which needs state). sender_faction is
 * wl3_netmsg_sender_faction() of the authenticated transport: 1/232 for an assigned guest, -1 otherwise. The host's
 * own pings are authorised with sender_faction 0. */
int wl3_ping_host_check(int sender_faction, int32_t claimed_owner, uint32_t claimed_scene, uint32_t host_scene, const float pos[3]) {
    if (!wl3_ping_player_faction(sender_faction)) return WL3_PING_NOT_PLAYER;
    if (claimed_owner != sender_faction) return WL3_PING_FORGED;
    if (!wl3_ping_position_ok(pos)) return WL3_PING_BAD_POS;
    if (!host_scene || claimed_scene != host_scene) return WL3_PING_WRONG_SCENE;
    return WL3_PING_OK;
}

const char *wl3_ping_verdict_name(int v) {
    switch (v) {
    case WL3_PING_OK: return "ok";
    case WL3_PING_NOT_PLAYER: return "sender-not-a-player";
    case WL3_PING_FORGED: return "forged-owner";
    case WL3_PING_BAD_POS: return "bad-position";
    case WL3_PING_WRONG_SCENE: return "wrong-scene";
    case WL3_PING_RATE: return "rate-limited";
    default: return "unknown";
    }
}

/* Marker animation at age t (seconds). Ring k (0..WL3_PING_RINGS-1) starts at k*0.6 s and expands from 0.5 to 3.0
 * (transform scale; the ring prefab is about 1 unit across) over 1.2 s, repeating once (second pulse at +2.0 s), so
 * the ping keeps drawing the eye for the whole 4 s. *visible = 0 when ring k is between pulses or after the end. The
 * centre marker (k = -1) stays visible for the whole duration with a gentle 2 Hz pulse between 1.0 and 1.3. */
void wl3_ping_ring_state(float t, int k, float *scale, int *visible) {
    float local, phase;
    *scale = 0.0f; *visible = 0;
    if (!(t >= 0.0f) || t >= WL3_PING_DURATION) return;
    if (k < 0) {
        *scale = 1.15f + 0.15f * sinf(t * 12.566371f);
        *visible = 1;
        return;
    }
    if (k >= WL3_PING_RINGS) return;
    local = t - 0.6f * (float)k;
    if (local < 0.0f) return;
    phase = fmodf(local, 2.0f);
    if (local >= 4.0f || phase >= 1.2f) return;
    *scale = 0.5f + 2.5f * (phase / 1.2f);
    *visible = 1;
}

/* ---- fix round 1 ----------------------------------------------------------------------------------------------- */
int wl3_ping_encode_hello(unsigned char out[WL3_PING_WIRE_LEN], int kind, int32_t owner) {
    if (!out || (kind != WL3_PING_KIND_HELLO && kind != WL3_PING_KIND_HELLO_ACK) || !wl3_ping_player_faction(owner)) return 0;
    memset(out, 0, WL3_PING_WIRE_LEN);
    out[0] = 'P'; out[1] = 'N'; out[2] = WL3_PING_VERSION; out[3] = (unsigned char)kind;
    ping_put32(out + 4, WL3_PING_CAPS); ping_put32(out + 8, (uint32_t)owner);
    return WL3_PING_WIRE_LEN;
}
int wl3_ping_decode_hello(const unsigned char *in, size_t len, int kind, uint32_t *caps, int32_t *owner) {
    if (!in || len != WL3_PING_WIRE_LEN || in[0] != 'P' || in[1] != 'N' || in[2] != WL3_PING_VERSION || in[3] != (unsigned char)kind ||
        (kind != WL3_PING_KIND_HELLO && kind != WL3_PING_KIND_HELLO_ACK)) return 0;
    *caps = ping_get32(in + 4); *owner = (int32_t)ping_get32(in + 8);
    return *caps >= 1 && wl3_ping_player_faction(*owner);
}
int wl3_ping_hello_due(const wl3_ping_hello_state *h, uint32_t now) {
    if (!h || !h->started || h->capable || h->attempts >= WL3_PING_HELLO_MAX) return 0;
    if (h->attempts == 0) return now - h->since >= WL3_PING_HELLO_DELAY_MS;
    return now - h->last >= WL3_PING_HELLO_RETRY_MS;
}
int wl3_ping_session_mode(int max_players, int multiplayer, int gameplay) {
    if (!gameplay) return WL3_PING_MODE_OFF;
    if (!multiplayer) return WL3_PING_MODE_LOCAL;
    return max_players >= 3 ? WL3_PING_MODE_NETMSG : WL3_PING_MODE_UNET;
}
/* Order matters only for the reported reason; every failed condition means "leave the click to the game". The
 * cheap ones (button, Alt, mode) come first so a plain click costs two compares and two key reads. */
int wl3_ping_click_decide(const wl3_ping_click_in *in) {
    if (!in || in->action != WL3_PING_ACTION_RIGHT_CLICK) return WL3_PING_CLICK_NOT_RIGHT;
    if (!in->alt) return WL3_PING_CLICK_NO_ALT;
    if (in->mode == WL3_PING_MODE_OFF) return WL3_PING_CLICK_OFF;
    if (!in->gameplay) return WL3_PING_CLICK_NOT_GAMEPLAY;
    if (in->over_gui) return WL3_PING_CLICK_OVER_GUI;
    if (!in->on_app) return WL3_PING_CLICK_OFF_APP;
    if (in->targeting) return WL3_PING_CLICK_TARGETING;
    if (!in->did_hit) return WL3_PING_CLICK_NO_POINT;
    return WL3_PING_CLICK_PING;
}
const char *wl3_ping_click_name(int d) {
    static const char *const names[] = {"ping", "not-right-click", "no-alt", "feature-off", "not-gameplay", "over-gui", "not-this-app",
        "targeting", "no-world-point"};
    return d >= 0 && d < WL3_PING_CLICK_REASONS ? names[d] : "unknown";
}

/* Decal emission for a player colour: the same hue with its strongest channel raised (or lowered) to `peak`, so
 * every player's marker is equally bright and none clips towards white (live tune run 20261012-001130-952984: a
 * uniform x1.6 turned amber and light blue pale while green stayed vivid). Alpha is kept. */
void wl3_ping_emission(const float rgba[4], float peak, float out[4]) {
    float m = rgba[0];
    if (rgba[1] > m) m = rgba[1];
    if (rgba[2] > m) m = rgba[2];
    if (!(m > 1e-3f) || !isfinite(m) || !(peak > 0.0f)) { out[0] = out[1] = out[2] = peak > 0.0f ? peak : 1.0f; out[3] = 1.0f; return; }
    out[0] = rgba[0] / m * peak; out[1] = rgba[1] / m * peak; out[2] = rgba[2] / m * peak; out[3] = rgba[3];
}
