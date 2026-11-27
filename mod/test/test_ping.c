/* t32-ping: pure logic of the map ping (src/features/ping_logic.c): wire format, host authorisation, rate limit,
 * scene token, the marker animation curve and (fix round 1) the MaxPlayers=2 handshake, session modes and the
 * Alt+right-click decision. */
#include <stdio.h>
#include <stdint.h>
#include <string.h>
#include <math.h>
#include "../src/features/ping_logic.c"
static int failures;
#define CHECK(expr) do { if(!(expr)) { printf("FAIL ping %s line %d\n",#expr,__LINE__); ++failures; } } while(0)

static void wire(void) {
    unsigned char b[WL3_PING_WIRE_LEN], c[WL3_PING_WIRE_LEN];
    float p[3] = {-33.25f, 4.5f, 58.125f}, q[3];
    uint32_t seq, scene;
    int32_t owner;
    CHECK(wl3_ping_encode(b, WL3_PING_KIND_REQUEST, 7, 232, 0xCAFEBABEu, p) == WL3_PING_WIRE_LEN);
    CHECK(b[0] == 'P' && b[1] == 'N' && b[2] == 1 && b[3] == WL3_PING_KIND_REQUEST);
    CHECK(b[4] == 7 && b[8] == 232 && b[9] == 0 && b[12] == 0xBE && b[15] == 0xCA); /* little endian */
    CHECK(wl3_ping_decode(b, sizeof(b), WL3_PING_KIND_REQUEST, &seq, &owner, &scene, q));
    CHECK(seq == 7 && owner == 232 && scene == 0xCAFEBABEu && !memcmp(p, q, sizeof(p)));
    /* a request is never accepted as a show and vice versa */
    CHECK(!wl3_ping_decode(b, sizeof(b), WL3_PING_KIND_SHOW, &seq, &owner, &scene, q));
    CHECK(wl3_ping_encode(c, WL3_PING_KIND_SHOW, 9, 0, 5, p) && wl3_ping_decode(c, sizeof(c), WL3_PING_KIND_SHOW, &seq, &owner, &scene, q) && owner == 0 && seq == 9);
    /* framing errors */
    CHECK(!wl3_ping_decode(b, sizeof(b) - 1, WL3_PING_KIND_REQUEST, &seq, &owner, &scene, q));
    memcpy(c, b, sizeof(b)); c[2] = 2; CHECK(!wl3_ping_decode(c, sizeof(c), WL3_PING_KIND_REQUEST, &seq, &owner, &scene, q));
    memcpy(c, b, sizeof(b)); c[0] = 'X'; CHECK(!wl3_ping_decode(c, sizeof(c), WL3_PING_KIND_REQUEST, &seq, &owner, &scene, q));
    CHECK(!wl3_ping_decode(NULL, 28, WL3_PING_KIND_REQUEST, &seq, &owner, &scene, q));
    /* encoder refuses what a receiver would refuse */
    CHECK(!wl3_ping_encode(b, WL3_PING_KIND_REQUEST, 1, 2, 5, p));          /* NPC faction */
    CHECK(!wl3_ping_encode(b, WL3_PING_KIND_REQUEST, 1, 1, 0, p));          /* no scene */
    CHECK(!wl3_ping_encode(b, 3, 1, 1, 5, p));                              /* bad kind */
    q[0] = NAN; q[1] = 0; q[2] = 0; CHECK(!wl3_ping_encode(b, WL3_PING_KIND_REQUEST, 1, 1, 5, q));
    q[0] = 1e6f; CHECK(!wl3_ping_encode(b, WL3_PING_KIND_REQUEST, 1, 1, 5, q));
}

static void authority(void) {
    float p[3] = {10, 0, 10}, bad[3] = {INFINITY, 0, 0};
    CHECK(wl3_ping_host_check(1, 1, 42, 42, p) == WL3_PING_OK);
    CHECK(wl3_ping_host_check(232, 232, 42, 42, p) == WL3_PING_OK);
    CHECK(wl3_ping_host_check(0, 0, 42, 42, p) == WL3_PING_OK);             /* host's own ping */
    CHECK(wl3_ping_host_check(232, 1, 42, 42, p) == WL3_PING_FORGED);       /* B claims to be A */
    CHECK(wl3_ping_host_check(1, 0, 42, 42, p) == WL3_PING_FORGED);         /* A claims to be the host */
    CHECK(wl3_ping_host_check(-1, 1, 42, 42, p) == WL3_PING_NOT_PLAYER);    /* unassigned connection */
    CHECK(wl3_ping_host_check(2, 2, 42, 42, p) == WL3_PING_NOT_PLAYER);
    CHECK(wl3_ping_host_check(1, 1, 42, 42, bad) == WL3_PING_BAD_POS);
    CHECK(wl3_ping_host_check(1, 1, 41, 42, p) == WL3_PING_WRONG_SCENE);
    CHECK(wl3_ping_host_check(1, 1, 0, 0, p) == WL3_PING_WRONG_SCENE);      /* host not in a gameplay scene */
    CHECK(!strcmp(wl3_ping_verdict_name(WL3_PING_FORGED), "forged-owner"));
}

static void rate(void) {
    wl3_ping_limiter l;
    uint32_t t0 = 1000;
    memset(&l, 0, sizeof(l));
    CHECK(wl3_ping_rate_allow(&l, t0, 3000));
    CHECK(wl3_ping_rate_allow(&l, t0 + 100, 3000));
    CHECK(wl3_ping_rate_allow(&l, t0 + 200, 3000));
    CHECK(!wl3_ping_rate_allow(&l, t0 + 300, 3000));   /* fourth inside 3 s */
    CHECK(!wl3_ping_rate_allow(&l, t0 + 2999, 3000));
    CHECK(wl3_ping_rate_allow(&l, t0 + 3000, 3000));   /* the first left the window */
    CHECK(!wl3_ping_rate_allow(&l, t0 + 3050, 3000));
    CHECK(wl3_ping_rate_allow(&l, t0 + 3100, 3000));
    CHECK(wl3_ping_rate_allow(&l, t0 + 3200, 3000));
    CHECK(!wl3_ping_rate_allow(&l, t0 + 3201, 3000));
    /* steady one per second is never limited */
    {   int i, ok = 1; memset(&l, 0, sizeof(l));
        for (i = 0; i < 50; ++i) ok &= wl3_ping_rate_allow(&l, 5000u + (uint32_t)i * 1000u, 3000);
        CHECK(ok); }
    /* GetTickCount wrap-around */
    memset(&l, 0, sizeof(l));
    CHECK(wl3_ping_rate_allow(&l, 0xFFFFFF00u, 3000));
    CHECK(wl3_ping_rate_allow(&l, 0xFFFFFFF0u, 3000));
    CHECK(wl3_ping_rate_allow(&l, 0x00000010u, 3000));
    CHECK(!wl3_ping_rate_allow(&l, 0x00000020u, 3000));
    CHECK(wl3_ping_rate_allow(&l, 0xFFFFFF00u + 3000u, 3000));
    /* host slack: three requests bunched by jitter after a guest-side legal sequence 0/1000/2000/3050 */
    memset(&l, 0, sizeof(l));
    CHECK(wl3_ping_rate_allow(&l, 200, WL3_PING_WINDOW_MS - WL3_PING_HOST_SLACK_MS));
    CHECK(wl3_ping_rate_allow(&l, 1000, WL3_PING_WINDOW_MS - WL3_PING_HOST_SLACK_MS));
    CHECK(wl3_ping_rate_allow(&l, 2000, WL3_PING_WINDOW_MS - WL3_PING_HOST_SLACK_MS));
    CHECK(wl3_ping_rate_allow(&l, 3050, WL3_PING_WINDOW_MS - WL3_PING_HOST_SLACK_MS));
    /* ...while a burst of 5 from a modified client is still cut to 3 */
    memset(&l, 0, sizeof(l));
    {   int i, accepted = 0; for (i = 0; i < 5; ++i) accepted += wl3_ping_rate_allow(&l, 100u + (uint32_t)i * 20u, WL3_PING_WINDOW_MS - WL3_PING_HOST_SLACK_MS);
        CHECK(accepted == 3); }
}

static void scene_and_curve(void) {
    float s;
    int v, k, seen[WL3_PING_RINGS] = {0};
    float t;
    CHECK(wl3_ping_scene_token("ar_a2001_Downtown") == wl3_ping_scene_token("ar_a2001_Downtown"));
    CHECK(wl3_ping_scene_token("ar_a2001_Downtown") != wl3_ping_scene_token("ar_m1003_ElevenMileDestroyed"));
    CHECK(wl3_ping_scene_token("") != 0 && wl3_ping_scene_token(NULL) == 0);
    /* centre marker visible for the whole duration, never zero */
    for (t = 0.0f; t < WL3_PING_DURATION; t += 0.05f) { wl3_ping_ring_state(t, -1, &s, &v); CHECK(v && s >= 0.99f && s <= 1.31f); }
    wl3_ping_ring_state(WL3_PING_DURATION, -1, &s, &v); CHECK(!v);
    wl3_ping_ring_state(-0.1f, 0, &s, &v); CHECK(!v);
    wl3_ping_ring_state(NAN, 0, &s, &v); CHECK(!v);
    /* each ring expands monotonically within a pulse and every ring is shown at some point */
    for (k = 0; k < WL3_PING_RINGS; ++k) {
        float last = 0.0f;
        int was = 0;
        for (t = 0.0f; t < WL3_PING_DURATION; t += 0.01f) {
            wl3_ping_ring_state(t, k, &s, &v);
            if (v) { seen[k] = 1; CHECK(s >= 0.5f && s <= 3.0f); if (was) CHECK(s >= last); last = s; }
            was = v;
        }
    }
    CHECK(seen[0] && seen[1] && seen[2]);
    wl3_ping_ring_state(0.6f, 1, &s, &v); CHECK(v && fabsf(s - 0.5f) < 1e-4f);
    wl3_ping_ring_state(1.5f, 0, &s, &v); CHECK(!v);                      /* between pulses */
    wl3_ping_ring_state(2.0f, 0, &s, &v); CHECK(v && fabsf(s - 0.5f) < 1e-4f); /* second pulse */
    wl3_ping_ring_state(1.0f, 3, &s, &v); CHECK(!v);
}

static void emission(void) {
    float amber[4] = {0.90f, 0.65f, 0.27f, 1.0f}, green[4] = {0.5882f, 0.9137f, 0.0353f, 0.9922f}, black[4] = {0, 0, 0, 1}, o[4];
    wl3_ping_emission(amber, 1.0f, o);
    CHECK(fabsf(o[0] - 1.0f) < 1e-5f && fabsf(o[1] - 0.65f / 0.90f) < 1e-5f && fabsf(o[2] - 0.27f / 0.90f) < 1e-5f && o[3] == 1.0f);
    wl3_ping_emission(green, 1.0f, o);
    CHECK(fabsf(o[1] - 1.0f) < 1e-5f && o[0] < 1.0f && o[2] < 0.05f && fabsf(o[3] - 0.9922f) < 1e-6f); /* hue kept, alpha kept */
    wl3_ping_emission(amber, 2.0f, o);
    CHECK(fabsf(o[0] - 2.0f) < 1e-5f);
    wl3_ping_emission(black, 1.0f, o);
    CHECK(o[0] == 1.0f && o[1] == 1.0f && o[2] == 1.0f);                         /* unknown colour -> white, never black */
}
/* Fix round 1: MaxPlayers=2 handshake wire and schedule, session modes, Alt+right decision. */
static void handshake(void) {
    unsigned char b[WL3_PING_WIRE_LEN], c[WL3_PING_WIRE_LEN];
    uint32_t caps, seq, scene;
    int32_t owner;
    float q[3];
    wl3_ping_hello_state h;
    CHECK(wl3_ping_encode_hello(b, WL3_PING_KIND_HELLO, 1) == WL3_PING_WIRE_LEN);
    CHECK(b[0] == 'P' && b[1] == 'N' && b[2] == WL3_PING_VERSION && b[3] == WL3_PING_KIND_HELLO && b[4] == WL3_PING_CAPS && b[8] == 1);
    CHECK(b[12] == 0 && b[16] == 0 && b[27] == 0);                                    /* no scene, no position */
    CHECK(wl3_ping_decode_hello(b, sizeof(b), WL3_PING_KIND_HELLO, &caps, &owner) && caps == WL3_PING_CAPS && owner == 1);
    CHECK(!wl3_ping_decode_hello(b, sizeof(b), WL3_PING_KIND_HELLO_ACK, &caps, &owner)); /* a HELLO is not an ACK */
    CHECK(!wl3_ping_decode(b, sizeof(b), WL3_PING_KIND_REQUEST, &seq, &owner, &scene, q)); /* nor a request */
    CHECK(wl3_ping_encode_hello(c, WL3_PING_KIND_HELLO_ACK, 0) && wl3_ping_decode_hello(c, sizeof(c), WL3_PING_KIND_HELLO_ACK, &caps, &owner) && owner == 0);
    CHECK(!wl3_ping_decode_hello(c, sizeof(c) - 1, WL3_PING_KIND_HELLO_ACK, &caps, &owner));
    CHECK(!wl3_ping_encode_hello(b, WL3_PING_KIND_REQUEST, 1));                         /* only the two handshake kinds */
    CHECK(!wl3_ping_encode_hello(b, WL3_PING_KIND_HELLO, 5));                           /* NPC faction */
    memcpy(c, b, sizeof(b)); c[4] = 0; CHECK(!wl3_ping_decode_hello(c, sizeof(c), WL3_PING_KIND_HELLO, &caps, &owner)); /* caps 0 */
    /* schedule: nothing before gameplay, first after the delay, one retry after the retry gap, then never */
    memset(&h, 0, sizeof(h));
    CHECK(!wl3_ping_hello_due(&h, 100000));
    h.started = 1; h.since = 0xFFFFF000u;                                              /* tick wrap */
    CHECK(!wl3_ping_hello_due(&h, 0xFFFFF000u + WL3_PING_HELLO_DELAY_MS - 1));
    CHECK(wl3_ping_hello_due(&h, 0xFFFFF000u + WL3_PING_HELLO_DELAY_MS));
    h.attempts = 1; h.last = 5000;
    CHECK(!wl3_ping_hello_due(&h, 5000 + WL3_PING_HELLO_RETRY_MS - 1) && wl3_ping_hello_due(&h, 5000 + WL3_PING_HELLO_RETRY_MS));
    h.attempts = WL3_PING_HELLO_MAX; CHECK(!wl3_ping_hello_due(&h, 0x7FFFFFFFu));      /* at most twice per connection */
    h.attempts = 1; h.capable = 1; CHECK(!wl3_ping_hello_due(&h, 0x7FFFFFFFu));        /* answered: stop */
    /* modes */
    CHECK(wl3_ping_session_mode(3, 1, 0) == WL3_PING_MODE_OFF && wl3_ping_session_mode(2, 0, 0) == WL3_PING_MODE_OFF);
    CHECK(wl3_ping_session_mode(3, 0, 1) == WL3_PING_MODE_LOCAL && wl3_ping_session_mode(2, 0, 1) == WL3_PING_MODE_LOCAL);
    CHECK(wl3_ping_session_mode(3, 1, 1) == WL3_PING_MODE_NETMSG && wl3_ping_session_mode(2, 1, 1) == WL3_PING_MODE_UNET);
}
static void click(void) {
    wl3_ping_click_in in, x;
    memset(&in, 0, sizeof(in));
    in.action = WL3_PING_ACTION_RIGHT_CLICK; in.alt = 1; in.mode = WL3_PING_MODE_NETMSG; in.gameplay = 1; in.on_app = 1; in.did_hit = 1;
    CHECK(wl3_ping_click_decide(&in) == WL3_PING_CLICK_PING);
    x = in; x.action = 66; CHECK(wl3_ping_click_decide(&x) == WL3_PING_CLICK_NOT_RIGHT);       /* Alt+LEFT stays the game's */
    x = in; x.action = 68; CHECK(wl3_ping_click_decide(&x) == WL3_PING_CLICK_NOT_RIGHT);
    x = in; x.alt = 0; CHECK(wl3_ping_click_decide(&x) == WL3_PING_CLICK_NO_ALT);              /* plain right click */
    x = in; x.mode = WL3_PING_MODE_OFF; CHECK(wl3_ping_click_decide(&x) == WL3_PING_CLICK_OFF);
    x = in; x.gameplay = 0; CHECK(wl3_ping_click_decide(&x) == WL3_PING_CLICK_NOT_GAMEPLAY);
    x = in; x.over_gui = 1; CHECK(wl3_ping_click_decide(&x) == WL3_PING_CLICK_OVER_GUI);       /* HUD keeps the click */
    x = in; x.on_app = 0; CHECK(wl3_ping_click_decide(&x) == WL3_PING_CLICK_OFF_APP);
    x = in; x.targeting = 1; CHECK(wl3_ping_click_decide(&x) == WL3_PING_CLICK_TARGETING);     /* ability/attack targeting */
    x = in; x.did_hit = 0; CHECK(wl3_ping_click_decide(&x) == WL3_PING_CLICK_NO_POINT);
    x = in; x.mode = WL3_PING_MODE_LOCAL; CHECK(wl3_ping_click_decide(&x) == WL3_PING_CLICK_PING);
    x = in; x.mode = WL3_PING_MODE_UNET; CHECK(wl3_ping_click_decide(&x) == WL3_PING_CLICK_PING);
    CHECK(wl3_ping_click_decide(NULL) != WL3_PING_CLICK_PING);
    CHECK(!strcmp(wl3_ping_click_name(WL3_PING_CLICK_OVER_GUI), "over-gui") && !strcmp(wl3_ping_click_name(99), "unknown"));
}
int main(void) {
    handshake();
    click();
    emission();
    wire();
    authority();
    rate();
    scene_and_curve();
    if (failures) { printf("test_ping: %d failure(s)\n", failures); return 1; }
    printf("PASS ping wire/authority/rate/scene/curve/emission/handshake/click\n");
    return 0;
}
