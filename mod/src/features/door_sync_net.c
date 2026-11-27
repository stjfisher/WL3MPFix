/* Transport for door_sync's door-state message 0x7EA9 (host -> client).
 * - Three-player sessions: netmsg.h, feature door_sync_3p (WL3_REQUIRES_3P); the registry authenticates the host, and
 *   the lobby fingerprint (door-state:1 and this feature's name) keeps out a guest without the handler.
 * - Two-player sessions: feature door_sync_2p, UNET's public handlers through unet_public.h, only to guests mod options
 *   found capable (wl3_mo_peer_capable). That doesn't prove this handler: rc16-rc21 builds have the options wire at
 *   WL3_MO_VERSION but not this message, and their HandleReader stops a packet at it. So every frame is sent isolated,
 *   the last of its packet, and such a guest loses only that frame (and logs UNET's "Unknown message ID"). A frame the
 *   channel can't take isolated waits in a per-door outbox, a newer frame for the door replacing it, and goes again,
 *   oldest first, from mod_options' frame tick; a frame that went is never sent again.
 * Main thread only. */
#include "../core/framework.h"
#include "../core/il2cpp.h"
#include "../game/netmsg.h"
#include "../game/players.h"
#include "combat_turnlog_logic.h"
#include "door_sync_logic.h"
#include "door_sync_net.h"
#include "mod_options_api.h"
#include "unet_public.h"
#include <stdbool.h>
#include <string.h>

#define F(t, p, o) (*(t *)((unsigned char *)(p) + (o)))
#define CONNECTION_ID 0x60u
#define REGISTER_CHECK_MS 500u

static wl3_feature door_sync_2p, door_sync_3p;
static wl3_ds_receive_fn receive_handler;
static uint64_t tick_ms(void) { return GetTickCount64(); }
static uint64_t (*net_clock_ms)(void) = tick_ms;
static wl3_turnlog_rate net_rate;

static void on_frame(void *conn, uint16_t type, wl3_up_from from, const unsigned char *p, size_t n);
static wl3_up_endpoint endpoint = {.method_name = "WL3_DoorSyncReceive",
                                   .guest_types = {(uint16_t)WL3_DS_TYPE},
                                   .guest_count = 1,
                                   .max_payload = WL3_DS_FRAME_MAX,
                                   .receive = on_frame};
static int init_ok, reach_logged = -1, refused_3p;
static uint64_t next_register;
static unsigned outbox_dropped;
static wl3_ds_outbox outbox;
typedef struct {
    int id;
    unsigned refused;
    bool sent_logged;
} peer_note;
static peer_note notes[WL3_UP_PEERS];
static unsigned note_next;

void wl3_ds_net_set_receiver(wl3_ds_receive_fn receive) { receive_handler = receive; }

/* ---- the host connection, on a guest ---- */
static uint32_t host_root, host_epoch;
static int host_id = -1;
static bool from_last_host(void *conn) {
    return conn && host_root && (void *)wl3_gc_target(host_root) == conn && F(int, conn, CONNECTION_ID) == host_id;
}
static void deliver(void *conn, const unsigned char *p, size_t n) {
    bool same = from_last_host(conn);
    if (!receive_handler(same ? host_epoch : host_epoch + 1u, p, n) || same) return;
    if (host_root) wl3_gc_free(host_root);
    host_root = conn ? wl3_gc_handle((Il2CppObject *)conn, 0) : 0;
    host_id = conn ? F(int, conn, CONNECTION_ID) : -1;
    ++host_epoch;
}
uint32_t wl3_ds_net_upstream_epoch(void) {
    void *up = init_ok ? wl3_up_upstream() : NULL;
    return up && !from_last_host(up) ? host_epoch + 1u : host_epoch;
}

/* ---- two-player sends ---- */
static bool admit(void) {
    unsigned dropped = 0;
    wl3_turnlog_verdict verdict = wl3_turnlog_rate_take(&net_rate, net_clock_ms(), &dropped);
    if (verdict == WL3_TURNLOG_DROP) return false;
    if (dropped) wl3_log("door_sync_net: %u lines were dropped by the rate limit", dropped);
    if (verdict == WL3_TURNLOG_WRITE_LAST) wl3_log("door_sync_net: its lines reach their limit after this one");
    return true;
}
static peer_note *note_of(int id) {
    peer_note *n;
    for (size_t k = 0; k < WL3_UP_PEERS; ++k)
        if (notes[k].id == id) return &notes[k];
    n = &notes[note_next++ % WL3_UP_PEERS];
    memset(n, 0, sizeof(*n));
    n->id = id;
    return n;
}
typedef struct {
    int id, result;
} send_refusal;
typedef struct {
    const unsigned char *p;
    size_t n;
    bool failed;
    send_refusal refused[WL3_UP_PEERS];
    unsigned refused_n;
} send_job;
static int send_one(void *conn, void *context) {
    send_job *job = context;
    int id = F(int, conn, CONNECTION_ID);
    int r = wl3_up_send(conn, (uint16_t)WL3_DS_TYPE, job->p, job->n, 1, NULL);
    peer_note *note;
    if (r <= 0) {
        job->failed = true;
        if (job->refused_n < WL3_UP_PEERS) job->refused[job->refused_n++] = (send_refusal){id, r};
        return 0;
    }
    note = note_of(id);
    if (!note->sent_logged) wl3_log("door_sync_net: 2P door state 0x7EA9 sent isolated to connection %d (flushed, last in its packet)", id);
    note->sent_logged = true;
    return 1;
}
static bool send_to_every_guest(send_job *job) { return wl3_up_each_guest(send_one, job) >= 0 && !job->failed; }
static void note_refusals(const send_job *job) {
    for (unsigned i = 0; i < job->refused_n; ++i) {
        const send_refusal *r = &job->refused[i];
        if (note_of(r->id)->refused++) continue;
        wl3_log("door_sync_net: 2P door state to connection %d %s; it waits in the outbox (%zu there now) and goes again from the next "
                "frame tick (the first refusal for that connection; later ones aren't logged)",
                r->id, r->result < 0 ? "refused: channel 0 has queued packets or isn't usable" : "failed: SendBytes didn't take it",
                wl3_ds_outbox_count(&outbox));
    }
}
static void note_outbox_full(void) {
    ++outbox_dropped;
    if (admit())
        wl3_log("door_sync_net: the 2P outbox was full, so the door state queued longest ago (another door's) was dropped for this one "
                "(dropped=%u)",
                outbox_dropped);
}
static int count_one(void *conn, void *context) {
    (void)conn, (void)context;
    return 1;
}
static bool two_player_up(void) {
    return wl3_feature_active(&door_sync_2p) && init_ok && !wl3_up_collided(&endpoint) && wl3_up_is_host() && wl3_mo_peer_capable();
}

/* ---- the interface ---- */
int wl3_ds_net_sendable(void) {
    if (wl3_max_players() >= 3)
        return wl3_feature_active(&door_sync_3p) && (wl3_player_present(WL3_FACTION_GUEST_A) || wl3_player_present(WL3_FACTION_GUEST_B));
    return two_player_up() && wl3_up_each_guest(count_one, NULL) > 0;
}
static void note_3p(int reached) {
    if (reached < 0) {
        if (!refused_3p++) wl3_log("door_sync_net: 3P door-state broadcast refused by the registry (not hosting, or it isn't ready)");
        return;
    }
    if (reached == reach_logged) return;
    reach_logged = reached;
    wl3_log("door_sync_net: 3P door states go to %d guest connections (registry)", reached);
}
void wl3_ds_net_send(uint64_t key, const unsigned char *p, size_t n) {
    send_job job;
    bool went;
    if (wl3_max_players() >= 3) {
        if (wl3_feature_active(&door_sync_3p)) note_3p(wl3_netmsg_broadcast_to_clients((uint16_t)WL3_DS_TYPE, p, n, NULL));
        return;
    }
    if (!two_player_up()) return;
    wl3_ds_outbox_drop(&outbox, key);
    memset(&job, 0, sizeof(job));
    job.p = p, job.n = n;
    went = send_to_every_guest(&job);
    if (!went && !wl3_ds_outbox_put(&outbox, key, p, n)) note_outbox_full();
    note_refusals(&job);
}

/* ---- the frame tick ---- */
static void forget_outbox(void) {
    if (wl3_ds_outbox_count(&outbox)) wl3_ds_outbox_clear(&outbox);
}
static void register_client(void) {
    wl3_up_reg_result r = wl3_up_register(&endpoint);
    if (r.verdict == WL3_UP_REG_COLLISION)
        wl3_log("door_sync_net: 2P id 0x%X already owned by another handler on NetworkClient; door states stay off in 2P", r.collided);
    else if (r.verdict == WL3_UP_REG_ADDED)
        wl3_log("door_sync_net: 2P handler 0x%X registered on NetworkClient", WL3_DS_TYPE);
}
static void resend(void) {
    const wl3_ds_queued *q;
    if (!wl3_up_is_host() || !wl3_mo_peer_capable()) {
        wl3_ds_outbox_clear(&outbox);
        return;
    }
    for (size_t i = 0; i < WL3_DS_OUTBOX && (q = wl3_ds_outbox_oldest(&outbox)) != NULL; ++i) {
        send_job job = {q->frame, q->len};
        bool went = send_to_every_guest(&job);
        note_refusals(&job);
        if (!went) return;
        wl3_ds_outbox_drop(&outbox, q->key);
    }
}
/* A new client (a rejoin) gets the handler at the next check, within REGISTER_CHECK_MS. mod options sends its HELLO
 * MO_HELLO_DELAY_MS (500 ms) after its own tick, which runs before this one, sees the new upstream, so the handler is
 * on the client before the host can send to it. */
static void tick(void) {
    uint64_t now;
    if (wl3_max_players() >= 3 || !init_ok || !wl3_feature_active(&door_sync_2p) || wl3_up_collided(&endpoint)) {
        forget_outbox();
        return;
    }
    if (wl3_ds_outbox_count(&outbox)) {
        resend();
        return;
    }
    now = net_clock_ms();
    if (now < next_register) return;
    next_register = now + REGISTER_CHECK_MS;
    if (!wl3_up_is_host()) register_client();
}
static void on_frame(void *conn, uint16_t type, wl3_up_from from, const unsigned char *p, size_t n) {
    if (type != (uint16_t)WL3_DS_TYPE || from != WL3_UP_FROM_HOST || wl3_up_is_host() || !receive_handler || !wl3_feature_active(&door_sync_2p))
        return;
    deliver(conn, p, n);
}

/* ---- door_sync_2p ---- */
static int post2(void) {
    if (!wl3_up_init(&endpoint)) {
        wl3_log("door_sync_2p post_init FAIL: UNET's public handlers didn't bind, so door states stay off in two-player sessions");
        return 0;
    }
    if (!wl3_mo_add_tick_observer(tick)) {
        wl3_log("door_sync_2p post_init FAIL: mod_options' frame tick observers are all taken, so door states stay off in "
                "two-player sessions");
        return 0;
    }
    init_ok = 1;
    wl3_log("door_sync_2p ready: in two-player sessions the host sends door states (0x7EA9) over UNET's public handlers, each frame "
            "isolated, only to guests mod options found capable; a refused frame waits in a %u-door outbox for mod_options' frame tick, "
            "from which a guest also registers the handler",
            WL3_DS_OUTBOX);
    return 1;
}
static const wl3_offset_check offsets[] = {{"UnityEngine.Networking", "NetworkConnection", "connectionId", CONNECTION_ID}};
static const char *const deps2[] = {"door_sync", "mod_options"};
static wl3_feature door_sync_2p = {"door_sync_2p", 0, NULL, 0, NULL, 0, offsets, WL3_COUNT(offsets), post2, deps2, WL3_COUNT(deps2), 0, 0};
WL3_REGISTER(door_sync_2p);

/* ---- door_sync_3p ---- */
static void receive3(void *conn, const unsigned char *p, size_t n) {
    if (wl3_feature_active(&door_sync_3p) && wl3_netmsg_sender_faction(conn) == WL3_FACTION_HOST && receive_handler) deliver(conn, p, n);
}
static int post3(void) {
    if (!wl3_netmsg_register((uint16_t)WL3_DS_TYPE, receive3, WL3_NETMSG_HOST_TO_CLIENT)) return 0;
    wl3_log("door_sync_3p ready: in three-player sessions the host's door states (0x7EA9) go to the guests through the mod's message "
            "registry");
    return 1;
}
static const char *const deps3[] = {"door_sync", "netmsg_core"};
static wl3_feature door_sync_3p = {"door_sync_3p", WL3_REQUIRES_3P, NULL, 0, NULL, 0, offsets, WL3_COUNT(offsets), post3, deps3, WL3_COUNT(deps3), 0, 0};
WL3_REGISTER(door_sync_3p);
