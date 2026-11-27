/* t64-pos-sync: MaxPlayers=2 transport for pos_sync message 0x7EA4 (pos_sync.c uses netmsg.h in 3P), over UNET's
 * public message handlers through unet_public.h.
 * Capability: nothing is ever sent unless mod_options' bounded HELLO/ACK, read through t59's read-only
 * wl3_mo_peer_capable(), reports the remote peer capable, so a vanilla peer never receives a frame. Until a valid
 * 0x7EA4 v2 frame has arrived from that peer, every frame to it is sent isolated (the last frame of its packet), so a
 * modded peer without this handler loses nothing but that frame. All retained managed objects are GC rooted. Main
 * thread only. */
#include "ui_api.h"
#include "mod_options_api.h"
#include "pos_sync_2p.h"
#include "unet_public.h"
#include <string.h>

#define POS2_TYPE 0x7EA4u
#define POS2_MAX 64u
#define POS2_REGISTER_CHECK_MS 500u
static void on_frame(void *conn, uint16_t type, wl3_up_from from, const unsigned char *p, size_t n);
static wl3_up_endpoint endpoint = {.method_name = "WL3_PosSyncReceive", .host_types = {(uint16_t)POS2_TYPE}, .host_count = 1,
                                   .guest_types = {(uint16_t)POS2_TYPE}, .guest_count = 1, .max_payload = POS2_MAX,
                                   .receive = on_frame};
static wl3_pos2_handler handler;
static int init_ok, simulated_vanilla, registered;
static DWORD next_register;
static wl3_up_peers proven;
static unsigned long sent_isolated, sent_plain, send_refused, received_total;

static void prove(void *conn) {
    if (wl3_up_peer_add(&proven, conn) == 1)
        wl3_log("pos_sync: 2P peer connection %d handles 0x7EA4; frames to it are no longer isolated", wl3_up_connection_id(conn));
}
/* An unproven peer gets the frame only into an empty channel, flushed so it ends its packet; otherwise it is refused
 * (the caller's next periodic frame retries). */
static int send_frame(void *conn, const unsigned char *p, size_t n) {
    int isolate, r;
    if (!conn || !p || !n || n > POS2_MAX) return 0;
    isolate = wl3_up_peer_index(&proven, conn) < 0;
    r = wl3_up_send(conn, (uint16_t)POS2_TYPE, p, n, isolate, NULL);
    if (r < 0) { ++send_refused; return 0; }
    if (r) { if (isolate) ++sent_isolated; else ++sent_plain; }
    return r;
}
static void on_frame(void *conn, uint16_t type, wl3_up_from from, const unsigned char *p, size_t n) {
    if (!handler || simulated_vanilla) return;
    if (type != POS2_TYPE || from == WL3_UP_FROM_UNKNOWN || !wl3_pos2_ready() || !p) return;
    ++received_total;
    if (handler(conn, p, n, from == WL3_UP_FROM_GUEST ? 1 : 0)) prove(conn);
}
static void register_handler(void) {
    wl3_up_reg_result r = wl3_up_register(&endpoint);
    if (r.verdict == WL3_UP_REG_COLLISION) { registered = 0; wl3_log("pos_sync: 2P handler collision on 0x7EA4; 2P reconciliation disabled"); return; }
    registered = r.verdict == WL3_UP_REG_OK || r.verdict == WL3_UP_REG_ADDED;
}
void wl3_pos2_tick(void) {
    DWORD now = GetTickCount();
    if (!init_ok || wl3_max_players() >= 3 || wl3_up_collided(&endpoint) || simulated_vanilla) return;
    if (next_register && (int)(now - next_register) < 0) return;
    next_register = now + POS2_REGISTER_CHECK_MS;
    register_handler();
    (void)wl3_up_peers_prune(&proven, NULL, 0);
}
int wl3_pos2_ready(void) {
    if (wl3_max_players() >= 3 || !init_ok || wl3_up_collided(&endpoint) || simulated_vanilla || !registered) return 0;
    if (!wl3_up_is_host() && !wl3_up_upstream()) return 0;
    return wl3_mo_peer_capable(); /* t59 read-only query over t51's HELLO/ACK: host = every connected guest ACKed its HELLO,
                                   * guest = the host ACKed; 0 while mod_options is inactive */
}
int wl3_pos2_send_up(const unsigned char *p, size_t n) {
    void *up;
    if (wl3_up_is_host() || !wl3_pos2_ready() || !(up = wl3_up_upstream())) return 0;
    return send_frame(up, p, n);
}
int wl3_pos2_send_to(void *conn, const unsigned char *p, size_t n) {
    if (!wl3_up_is_host() || !wl3_pos2_ready() || !wl3_up_guest_member(conn)) return 0;
    return send_frame(conn, p, n);
}
typedef struct { wl3_up_bytes frame; void *except; } pos_frame;
static int send_one(void *conn, void *context) {
    const pos_frame *f = context;
    return conn != f->except && send_frame(conn, f->frame.p, f->frame.n) > 0;
}
int wl3_pos2_broadcast(const unsigned char *p, size_t n, void *except) {
    pos_frame f;
    int sent;
    if (!wl3_up_is_host() || !wl3_pos2_ready()) return 0;
    f.frame.p = p; f.frame.n = n; f.except = except;
    sent = wl3_up_each_guest(send_one, &f);
    return sent < 0 ? 0 : sent;
}
void wl3_pos2_query(wl3_pos2_stats *out) {
    if (!out) return;
    memset(out, 0, sizeof(*out));
    out->ready = wl3_pos2_ready(); out->registered = registered; out->collision = wl3_up_collided(&endpoint); out->vanilla = simulated_vanilla;
    out->proven = wl3_up_peers_count(&proven);
    out->isolated = sent_isolated; out->plain = sent_plain; out->refused = send_refused; out->received = received_total;
}
int wl3_pos2_test_vanilla(int on) {
    if (wl3_max_players() >= 3 || !init_ok) return 0;
    if (on) wl3_up_unregister(&endpoint);
    wl3_up_peers_clear(&proven);
    simulated_vanilla = on != 0; registered = 0; next_register = 0;
    return 1;
}
int wl3_pos2_init(wl3_pos2_handler h) {
    if (init_ok) { handler = h; return 1; }
    if (!h || !wl3_up_init(&endpoint)) return 0;
    handler = h; init_ok = 1;
    return 1;
}
