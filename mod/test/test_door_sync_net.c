/* door_sync_net.c, the door-state transport, on the UNET fixture (unet_fixture.h) and through its public functions,
 * the tick it gives mod_options and the delegate it registers: the guest's handler (registered on a 500 ms check), its
 * receive gates and the host epoch it gives door_sync;
 * the host's gate (a capable guest), isolated sends that end their packet, a refused or failed frame kept per door and
 * sent oldest first from the tick, stopping at the first the channel refuses; the outbox's cap and its counted line;
 * the 3P registry path. A collision is sticky for the process, so it is its own run (--guest-collision), as is the tick
 * slots all held by other features (--tick-taken) and UNET's metadata not binding (--init-fails). */
#include "../src/features/door_sync_net.c"
#include "unet_fixture.h"

static int errors, checks;
#define CHECK(x)                                                                                                          \
    do {                                                                                                                  \
        ++checks;                                                                                                         \
        if (!(x)) {                                                                                                       \
            printf("FAIL door_sync_net line %d: %s\n", __LINE__, #x);                                                     \
            ++errors;                                                                                                     \
        }                                                                                                                 \
    } while (0)

static int peer_calls;
static int max_fixture = 2, peer_fixture = 1, feature2_fixture = 1, feature3_fixture = 1, sender_fixture, broadcast_result = 1, tick_taken;
static bool present_a = true, present_b, state_valid = true;
static int registry_registered, registry_broadcasts, received;
static wl3_netmsg_handler registry_handler;
static unsigned char broadcast_payload[WL3_DS_FRAME_MAX], received_payload[WL3_DS_FRAME_MAX];
static size_t broadcast_len, received_len;
static const unsigned char *received_pointer;
static uint32_t received_epoch;
static void (*tick_fn)(void);
static uint64_t net_now = 100000;
static uint64_t fake_net_clock(void) { return net_now; }
int wl3_feature_active(const wl3_feature *f) { return f == &door_sync_3p ? feature3_fixture : f == &door_sync_2p ? feature2_fixture : 1; }
int wl3_max_players(void) { return max_fixture; }
int wl3_mo_peer_capable(void) {
    ++peer_calls;
    return peer_fixture;
}
int wl3_mo_add_tick_observer(void (*observer)(void)) {
    if (tick_taken) return 0;
    tick_fn = observer;
    return 1;
}
bool wl3_player_present(int faction) { return faction == WL3_FACTION_GUEST_A ? present_a : faction == WL3_FACTION_GUEST_B ? present_b : true; }
int wl3_netmsg_register(uint16_t id, wl3_netmsg_handler h, unsigned flags) {
    CHECK(id == WL3_DS_TYPE && h && flags == WL3_NETMSG_HOST_TO_CLIENT);
    registry_handler = h;
    ++registry_registered;
    return 1;
}
int wl3_netmsg_broadcast_to_clients(uint16_t id, const void *p, size_t n, void *except) {
    CHECK(id == WL3_DS_TYPE && !except && n <= sizeof(broadcast_payload));
    memcpy(broadcast_payload, p, n);
    broadcast_len = n;
    ++registry_broadcasts;
    return broadcast_result;
}
int wl3_netmsg_sender_faction(void *c) {
    (void)c;
    return sender_fixture;
}
static bool on_state(uint32_t epoch, const unsigned char *p, size_t n) {
    ++received;
    received_epoch = epoch, received_pointer = p, received_len = n;
    if (p && n <= sizeof(received_payload)) memcpy(received_payload, p, n);
    return state_valid;
}

static void world(const char *scenario) {
    fx_reset();
    fx_scenario(scenario);
    max_fixture = 2, peer_fixture = 1, feature2_fixture = 1, feature3_fixture = 1, sender_fixture = 0, broadcast_result = 1;
    present_a = true, present_b = false, state_valid = true;
    received = registry_broadcasts = 0;
    received_pointer = NULL;
    wl3_ds_outbox_clear(&outbox);
    memset(notes, 0, sizeof(notes));
    memset(&net_rate, 0, sizeof(net_rate));
    note_next = outbox_dropped = 0;
    net_now += 10 * REGISTER_CHECK_MS;
}
static int guest_client = 1;
static void as_new_guest(const char *scenario) {
    world(scenario);
    guest_client = 3 - guest_client;
    fx_new_client(guest_client);
}
static void as_host(const char *scenario, int guests) {
    world(scenario);
    fx_host(guests);
}
static int log_count(const char *text) {
    int n = 0;
    for (const char *p = fx.log; (p = strstr(p, text)) != NULL; p += strlen(text)) ++n;
    return n;
}
static size_t frame(unsigned char out[WL3_DS_FRAME_MAX], const char *id, uint32_t seq) {
    wl3_ds_message m;
    memset(&m, 0, sizeof(m));
    m.state.kind = WL3_DS_ACCEPTED, m.state.open = true, m.state.uid = 77, m.seq = seq;
    strcpy_s(m.id, sizeof(m.id), id);
    return wl3_ds_encode(out, &m);
}
static void send_door(const char *id, uint32_t seq) {
    unsigned char f[WL3_DS_FRAME_MAX];
    size_t n = frame(f, id, seq);
    wl3_ds_net_send(wl3_dl_key(id), f, n);
}

/* ---- a guest ---- */
static void guest_registers_its_handler_from_the_tick(void) {
    int mark;
    as_new_guest("guest: registers its handler from mod_options' tick, once per client");
    CHECK(tick_fn && !fx_ours(guest_client, WL3_DS_TYPE));
    tick_fn();
    CHECK(fx_ours(guest_client, WL3_DS_TYPE) && fx.tables[guest_client].n == 1 && strstr(fx.last_line, "0x7EA9 registered on NetworkClient"));
    mark = fx.lines;
    net_now += REGISTER_CHECK_MS;
    tick_fn();
    CHECK(fx.lines == mark && !fx.sends[guest_client]);
    fx_scenario("guest rejoin: the new client gets the handler at the next check");
    guest_client = 3 - guest_client;
    fx_new_client(guest_client);
    net_now += REGISTER_CHECK_MS;
    tick_fn();
    CHECK(fx_ours(guest_client, WL3_DS_TYPE) && fx.lines == mark + 1);
}
static void guest_registration_runs_on_a_timer(void) {
    as_new_guest("guest: the handler is checked every REGISTER_CHECK_MS, not every tick");
    tick_fn();
    CHECK(fx_ours(guest_client, WL3_DS_TYPE));
    fx_new_client(3 - guest_client);
    net_now += REGISTER_CHECK_MS - 1;
    tick_fn();
    CHECK(!fx_ours(3 - guest_client, WL3_DS_TYPE));
    net_now += 1;
    tick_fn();
    CHECK(fx_ours(3 - guest_client, WL3_DS_TYPE));
    guest_client = 3 - guest_client;
    as_new_guest("guest: with no client (outside a session) it doesn't try again every tick either");
    fx_drop_client();
    tick_fn();
    fx_new_client(guest_client);
    net_now += 1;
    tick_fn();
    CHECK(!fx_ours(guest_client, WL3_DS_TYPE));
    net_now += REGISTER_CHECK_MS;
    tick_fn();
    CHECK(fx_ours(guest_client, WL3_DS_TYPE));
    fx_scenario("guest: its tick asks mod options nothing");
    peer_calls = 0;
    net_now += REGISTER_CHECK_MS;
    tick_fn();
    tick_fn();
    CHECK(!peer_calls);
}
static void guest_takes_only_the_hosts_frames(void) {
    unsigned char f[WL3_DS_FRAME_MAX], big[WL3_DS_FRAME_MAX + 1];
    size_t n;
    as_new_guest("guest: takes only its upstream connection's door-state frames");
    tick_fn();
    n = frame(f, "_IDd", 1);
    memset(big, 'D', sizeof(big));
    fx_deliver(&fx_conn[3], WL3_DS_TYPE, f, n);
    CHECK(!received);
    fx_deliver(&fx_conn[guest_client], WL3_DS_TYPE + 1, f, n);
    CHECK(!received && fx.unknown == 1);
    max_fixture = 3;
    fx_deliver(&fx_conn[guest_client], WL3_DS_TYPE, f, n);
    CHECK(!received);
    max_fixture = 2, feature2_fixture = 0;
    fx_deliver(&fx_conn[guest_client], WL3_DS_TYPE, f, n);
    CHECK(!received);
    feature2_fixture = 1;
    fx_deliver(&fx_conn[guest_client], WL3_DS_TYPE, f, n);
    CHECK(received == 1 && received_len == n && !memcmp(received_payload, f, n));
    fx_scenario("guest: a frame longer than any door state reaches door_sync with no copy, to be counted there");
    fx_deliver(&fx_conn[guest_client], WL3_DS_TYPE, big, sizeof(big));
    CHECK(received == 2 && !received_pointer && received_len == sizeof(big));
}
static void guest_epochs_follow_the_host_connection(void) {
    unsigned char f[WL3_DS_FRAME_MAX];
    size_t n = frame(f, "_IDd", 1);
    uint32_t first;
    as_new_guest("guest epoch: frames from one host connection carry one epoch");
    tick_fn();
    fx_deliver(&fx_conn[guest_client], WL3_DS_TYPE, f, n);
    first = received_epoch;
    fx_deliver(&fx_conn[guest_client], WL3_DS_TYPE, f, n);
    CHECK(received == 2 && received_epoch == first);
    CHECK(wl3_ds_net_upstream_epoch() == first);
    fx_scenario("guest epoch: another connection's frames carry the next epoch, which sticks only once door_sync takes a frame as valid");
    guest_client = 3 - guest_client;
    fx_new_client(guest_client);
    net_now += REGISTER_CHECK_MS;
    tick_fn();
    CHECK(wl3_ds_net_upstream_epoch() == first + 1);
    state_valid = false;
    fx_deliver(&fx_conn[guest_client], WL3_DS_TYPE, f, n);
    CHECK(received == 3 && received_epoch == first + 1);
    fx_scenario("guest epoch: after the refused frame the old connection is still the host's");
    fx_guest(3 - guest_client);
    state_valid = true;
    fx_deliver(&fx_conn[3 - guest_client], WL3_DS_TYPE, f, n);
    CHECK(received == 4 && received_epoch == first && wl3_ds_net_upstream_epoch() == first);
    fx_scenario("guest epoch: a valid frame from the new connection makes it the host's");
    fx_guest(guest_client);
    fx_deliver(&fx_conn[guest_client], WL3_DS_TYPE, f, n);
    fx_deliver(&fx_conn[guest_client], WL3_DS_TYPE, f, n);
    CHECK(received == 6 && received_epoch == first + 1 && wl3_ds_net_upstream_epoch() == first + 1);
    fx_scenario("guest epoch: the same connection object with a new connectionId is another connection");
    FXF(int, &fx_conn[guest_client], 0x60) = 9;
    CHECK(wl3_ds_net_upstream_epoch() == first + 2);
    fx_deliver(&fx_conn[guest_client], WL3_DS_TYPE, f, n);
    CHECK(received == 7 && received_epoch == first + 2);
    fx_scenario("guest epoch: with no client the upstream epoch stays the last host's");
    fx_drop_client();
    CHECK(wl3_ds_net_upstream_epoch() == first + 2);
}
static void a_guest_sends_nothing(void) {
    unsigned char f[WL3_DS_FRAME_MAX];
    size_t n = frame(f, "_IDd", 1);
    as_new_guest("guest: isn't a sender, and its tick clears an outbox");
    tick_fn();
    CHECK(!wl3_ds_net_sendable());
    wl3_ds_net_send(wl3_dl_key("_IDd"), f, n);
    CHECK(!fx.sends[guest_client] && !wl3_ds_outbox_count(&outbox));
    (void)wl3_ds_outbox_put(&outbox, wl3_dl_key("_IDd"), f, n);
    tick_fn();
    CHECK(!wl3_ds_outbox_count(&outbox));
}

/* ---- the host ---- */
static void the_host_needs_a_capable_guest(void) {
    as_host("host: sends only while a guest is connected and mod options found every guest capable", 1);
    CHECK(wl3_ds_net_sendable());
    peer_fixture = 0;
    CHECK(!wl3_ds_net_sendable());
    peer_fixture = 1, feature2_fixture = 0;
    CHECK(!wl3_ds_net_sendable());
    as_host("host: with an empty outbox its tick asks mod options nothing", 1);
    peer_calls = 0;
    tick_fn();
    net_now += REGISTER_CHECK_MS;
    tick_fn();
    CHECK(!peer_calls && !fx.sends[1]);
    as_host("host: alone, it has no one to send to", 0);
    CHECK(!wl3_ds_net_sendable());
    as_host("host: a guest count it can't read means no one to send to", 1);
    fx.count_fail = 1;
    CHECK(!wl3_ds_net_sendable());
}
static void a_frame_goes_isolated(void) {
    unsigned char f[WL3_DS_FRAME_MAX];
    size_t n = frame(f, "_IDcdf102e7", 1);
    int mark;
    as_host("host: a door state is the last frame of its packet, flushed at once, after the game's own frames", 1);
    fx_vanilla(1, 6);
    wl3_ds_net_send(wl3_dl_key("_IDcdf102e7"), f, n);
    CHECK(fx.sends[1] == 1 && fx.closed_n[1] == 1 && fx_packet_ends_with(1, 0, WL3_DS_TYPE, f, n) && fx.closed[1][0].len == 6 + 4 + n);
    CHECK(!fx.open[1].len && !fx.other_channel && !wl3_ds_outbox_count(&outbox) && strstr(fx.last_line, "sent isolated to connection 1"));
    mark = fx.lines;
    wl3_ds_net_send(wl3_dl_key("_IDcdf102e7"), f, n);
    CHECK(fx.sends[1] == 2 && fx.lines == mark);
}
static void a_refused_frame_waits_for_the_tick(void) {
    unsigned char f[WL3_DS_FRAME_MAX];
    size_t n = frame(f, "_IDcdf102e7", 1);
    as_host("host: a frame the busy channel refuses waits in the outbox and goes from the first tick the channel is clear", 1);
    fx.pending[1] = 1;
    wl3_ds_net_send(wl3_dl_key("_IDcdf102e7"), f, n);
    CHECK(!fx.sends[1] && wl3_ds_outbox_count(&outbox) == 1 &&
          strstr(fx.last_line, "connection 1 refused: channel 0 has queued packets or isn't usable; it waits in the outbox (1 there now)"));
    tick_fn();
    CHECK(!fx.sends[1] && wl3_ds_outbox_count(&outbox) == 1);
    fx.pending[1] = 0;
    tick_fn();
    CHECK(fx.sends[1] == 1 && fx_packet_ends_with(1, 0, WL3_DS_TYPE, f, n) && !wl3_ds_outbox_count(&outbox));
    tick_fn();
    CHECK(fx.sends[1] == 1);
}
static void a_failed_send_waits_for_the_tick(void) {
    unsigned char f[WL3_DS_FRAME_MAX];
    size_t n = frame(f, "_IDcdf102e7", 1);
    as_host("host: a frame SendBytes doesn't take waits in the outbox like a refused one", 1);
    fx.send_fails = 1;
    wl3_ds_net_send(wl3_dl_key("_IDcdf102e7"), f, n);
    CHECK(fx.sends[1] == 1 && wl3_ds_outbox_count(&outbox) == 1 && fx_logged("connection 1 failed: SendBytes didn't take it; it waits in the outbox (1 there now)"));
    fx.send_fails = 0;
    tick_fn();
    CHECK(fx.sends[1] == 2 && fx.closed_n[1] == 1 && fx_packet_ends_with(1, 0, WL3_DS_TYPE, f, n) && !wl3_ds_outbox_count(&outbox));
    as_host("host: a guest list it can't read keeps the frame for a later tick", 1);
    fx.count_fail = 1;
    wl3_ds_net_send(wl3_dl_key("_IDcdf102e7"), f, n);
    CHECK(!fx.sends[1] && wl3_ds_outbox_count(&outbox) == 1);
    fx.count_fail = 0;
    tick_fn();
    CHECK(fx.sends[1] == 1 && !wl3_ds_outbox_count(&outbox));
}
static void the_tick_sends_oldest_first_and_stops_at_a_refusal(void) {
    unsigned char f[3][WL3_DS_FRAME_MAX];
    size_t n[3] = {frame(f[0], "_IDone", 1), frame(f[1], "_IDtwo", 2), frame(f[2], "_IDthree", 3)};
    as_host("host: the tick stops at the first frame the channel doesn't take, as the rest would go the same way", 1);
    fx.send_fails = 1;
    wl3_ds_net_send(wl3_dl_key("_IDone"), f[0], n[0]);
    wl3_ds_net_send(wl3_dl_key("_IDtwo"), f[1], n[1]);
    wl3_ds_net_send(wl3_dl_key("_IDthree"), f[2], n[2]);
    CHECK(fx.sends[1] == 3 && wl3_ds_outbox_count(&outbox) == 3);
    tick_fn();
    CHECK(fx.sends[1] == 4 && wl3_ds_outbox_count(&outbox) == 3);
    fx_scenario("host: once the channel takes them, they go oldest first");
    fx.send_fails = 0;
    wl3_ds_outbox_drop(&outbox, wl3_dl_key("_IDone"));
    wl3_ds_net_send(wl3_dl_key("_IDone"), f[0], n[0]);
    CHECK(fx.closed_n[1] == 1 && fx_packet_ends_with(1, 0, WL3_DS_TYPE, f[0], n[0]));
    tick_fn();
    CHECK(fx.closed_n[1] == 3 && fx_packet_ends_with(1, 1, WL3_DS_TYPE, f[1], n[1]) && fx_packet_ends_with(1, 2, WL3_DS_TYPE, f[2], n[2]) &&
          !wl3_ds_outbox_count(&outbox));
}
static void a_refusal_first_seen_in_the_tick_counts_the_outbox_once(void) {
    as_host("host: a connection's first refusal coming from the tick gives the outbox's count as it is", 1);
    fx.pending[1] = 1;
    send_door("_IDcdf102e7", 1);
    CHECK(fx_logged("connection 1 refused") && fx_logged("(1 there now)"));
    FXF(int, &fx_conn[1], 0x60) = 3;
    tick_fn();
    CHECK(fx_logged("connection 3 refused: channel 0 has queued packets or isn't usable; it waits in the outbox (1 there now)") &&
          !fx_logged("(2 there now)"));
}
static void a_newer_frame_for_the_door_replaces_the_queued_one(void) {
    unsigned char f1[WL3_DS_FRAME_MAX], f2[WL3_DS_FRAME_MAX], g[WL3_DS_FRAME_MAX];
    size_t n1 = frame(f1, "_IDcdf102e7", 1), n2 = frame(f2, "_IDcdf102e7", 2), ng = frame(g, "_IDsecond", 3);
    as_host("host: a door's newer frame replaces its queued one; another door's waits beside it", 1);
    fx.pending[1] = 1;
    wl3_ds_net_send(wl3_dl_key("_IDcdf102e7"), f1, n1);
    wl3_ds_net_send(wl3_dl_key("_IDcdf102e7"), f2, n2);
    wl3_ds_net_send(wl3_dl_key("_IDsecond"), g, ng);
    CHECK(wl3_ds_outbox_count(&outbox) == 2);
    fx.pending[1] = 0;
    tick_fn();
    CHECK(fx.sends[1] == 2 && fx.closed_n[1] == 2 && !wl3_ds_outbox_count(&outbox));
    CHECK(fx_packet_ends_with(1, 0, WL3_DS_TYPE, f2, n2) && fx_packet_ends_with(1, 1, WL3_DS_TYPE, g, ng));
    as_host("host: a frame that goes clears the door's queued older one", 1);
    fx.pending[1] = 1;
    wl3_ds_net_send(wl3_dl_key("_IDcdf102e7"), f1, n1);
    fx.pending[1] = 0;
    wl3_ds_net_send(wl3_dl_key("_IDcdf102e7"), f2, n2);
    tick_fn();
    CHECK(fx.sends[1] == 1 && fx_packet_ends_with(1, 0, WL3_DS_TYPE, f2, n2) && !wl3_ds_outbox_count(&outbox));
}
static void a_full_outbox_drops_its_oldest(void) {
    char id[16];
    as_host("host: a full outbox drops the frame queued longest ago, with a line counting the drops", 1);
    fx.pending[1] = 1;
    for (unsigned k = 0; k < WL3_DS_OUTBOX + 2u; ++k) {
        sprintf_s(id, sizeof(id), "_ID%u", k);
        send_door(id, k + 1);
    }
    CHECK(wl3_ds_outbox_count(&outbox) == WL3_DS_OUTBOX && fx_logged("the 2P outbox was full") && fx_logged("(dropped=1)") &&
          fx_logged("(dropped=2)") && outbox_dropped == 2);
    as_host("host: the outbox-full lines stop at the rate limit's burst, and the next one after a refill counts the dropped lines", 1);
    fx.pending[1] = 1;
    for (unsigned k = 0; k < WL3_DS_OUTBOX + WL3_TURNLOG_BURST + 3u; ++k) {
        sprintf_s(id, sizeof(id), "_ID%u", k);
        send_door(id, k + 1);
    }
    CHECK(outbox_dropped == WL3_TURNLOG_BURST + 3u && log_count("the 2P outbox was full") == (int)WL3_TURNLOG_BURST &&
          !fx_logged("dropped by the rate limit"));
    net_now += WL3_TURNLOG_REFILL_MS;
    send_door("_IDlast", 999);
    CHECK(log_count("the 2P outbox was full") == (int)WL3_TURNLOG_BURST + 1 && fx_logged("door_sync_net: 3 lines were dropped by the rate limit") &&
          fx_logged("(dropped=36)"));
}
static void the_outbox_is_cleared_without_a_capable_guest(void) {
    unsigned char f[WL3_DS_FRAME_MAX];
    size_t n = frame(f, "_IDcdf102e7", 1);
    as_host("host: the outbox is cleared while no guest is capable, so nothing old goes later", 1);
    fx.pending[1] = 1;
    wl3_ds_net_send(wl3_dl_key("_IDcdf102e7"), f, n);
    peer_fixture = 0;
    tick_fn();
    CHECK(!wl3_ds_outbox_count(&outbox));
    peer_fixture = 1, fx.pending[1] = 0;
    tick_fn();
    CHECK(!fx.sends[1]);
    as_host("host: an incapable guest is sent nothing", 1);
    peer_fixture = 0;
    wl3_ds_net_send(wl3_dl_key("_IDcdf102e7"), f, n);
    CHECK(!fx.sends[1] && !wl3_ds_outbox_count(&outbox));
    as_host("host: a three-player session clears it too", 1);
    fx.pending[1] = 1;
    wl3_ds_net_send(wl3_dl_key("_IDcdf102e7"), f, n);
    max_fixture = 3;
    tick_fn();
    CHECK(!wl3_ds_outbox_count(&outbox));
}

/* ---- three-player sessions ---- */
static void the_registry_carries_3p(void) {
    unsigned char f[WL3_DS_FRAME_MAX];
    size_t n = frame(f, "_IDcdf102e7", 1);
    uint32_t first;
    int mark;
    world("3P: sendable while door_sync_3p is active and a guest is present");
    max_fixture = 3;
    fx_host(2);
    CHECK(wl3_ds_net_sendable());
    present_a = false;
    CHECK(!wl3_ds_net_sendable());
    present_b = true;
    CHECK(wl3_ds_net_sendable());
    feature3_fixture = 0;
    CHECK(!wl3_ds_net_sendable());
    feature3_fixture = 1;
    fx_scenario("3P: a door state goes through the registry broadcast, its reach logged when it changes");
    mark = fx.lines;
    wl3_ds_net_send(wl3_dl_key("_IDcdf102e7"), f, n);
    CHECK(registry_broadcasts == 1 && broadcast_len == n && !memcmp(broadcast_payload, f, n) && !fx.sends[1] && !fx.sends[2]);
    CHECK(fx_logged("door_sync_net: 3P door states go to 1 guest connections (registry)"));
    wl3_ds_net_send(wl3_dl_key("_IDcdf102e7"), f, n);
    CHECK(fx.lines == mark + 1);
    broadcast_result = 2;
    wl3_ds_net_send(wl3_dl_key("_IDcdf102e7"), f, n);
    CHECK(fx.lines == mark + 2 && fx_logged("go to 2 guest connections"));
    broadcast_result = -1;
    wl3_ds_net_send(wl3_dl_key("_IDcdf102e7"), f, n);
    wl3_ds_net_send(wl3_dl_key("_IDcdf102e7"), f, n);
    CHECK(fx.lines == mark + 3 && fx_logged("3P door-state broadcast refused by the registry"));
    feature3_fixture = 0;
    wl3_ds_net_send(wl3_dl_key("_IDcdf102e7"), f, n);
    CHECK(registry_broadcasts == 5);
    world("3P: the registry handler takes only the host's frames while door_sync_3p is active, with the host epoch");
    max_fixture = 3;
    CHECK(door_sync_3p.post_init() == 1 && registry_registered >= 1 && registry_handler == receive3 && fx_logged("door_sync_3p ready"));
    sender_fixture = 1;
    registry_handler(&fx_conn[1], f, n);
    CHECK(!received);
    sender_fixture = 0, feature3_fixture = 0;
    registry_handler(&fx_conn[1], f, n);
    CHECK(!received);
    feature3_fixture = 1;
    registry_handler(&fx_conn[1], f, n);
    CHECK(received == 1 && received_len == n);
    first = received_epoch;
    registry_handler(&fx_conn[1], f, n);
    registry_handler(&fx_conn[2], f, n);
    CHECK(received == 3 && received_epoch == first + 1);
    fx_scenario("3P: a frame door_sync refuses doesn't make its connection the host's");
    state_valid = false;
    registry_handler(&fx_conn[1], f, n);
    CHECK(received == 4 && received_epoch == first + 2);
    state_valid = true;
    registry_handler(&fx_conn[2], f, n);
    CHECK(received == 5 && received_epoch == first + 1);
    CHECK(door_sync_3p.flags == WL3_REQUIRES_3P && door_sync_3p.dependency_count == 2 && !strcmp(deps3[0], "door_sync") && !strcmp(deps3[1], "netmsg_core"));
    CHECK(door_sync_2p.flags == 0 && door_sync_2p.dependency_count == 2 && !strcmp(deps2[0], "door_sync") && !strcmp(deps2[1], "mod_options"));
    CHECK(door_sync_2p.offset_count == 1 && door_sync_3p.offset_count == 1 && offsets[0].expected == 0x60u && !strcmp(offsets[0].field, "connectionId"));
}

static int guest_collision(void) {
    unsigned char f[WL3_DS_FRAME_MAX];
    size_t n = frame(f, "_IDd", 1);
    as_new_guest("guest collision: another handler holds 0x7EA9, so 2P door states stay off for the process");
    fx_foreign_holder(guest_client, WL3_DS_TYPE);
    tick_fn();
    CHECK(fx_logged("door_sync_net: 2P id 0x7EA9 already owned by another handler on NetworkClient"));
    fx_deliver(&fx_conn[guest_client], WL3_DS_TYPE, f, n);
    CHECK(!received && wl3_up_collided(&endpoint));
    as_host("guest collision: and the host side sends nothing either", 1);
    CHECK(!wl3_ds_net_sendable());
    wl3_ds_net_send(wl3_dl_key("_IDd"), f, n);
    CHECK(!fx.sends[1]);
    return errors;
}
static int init_failed(void) {
    unsigned char f[WL3_DS_FRAME_MAX];
    size_t n = frame(f, "_IDd", 1);
    as_host("init fails: with UNET's metadata unbound the 2P transport stays off", 1);
    CHECK(!wl3_ds_net_sendable());
    wl3_ds_net_send(wl3_dl_key("_IDd"), f, n);
    CHECK(!fx.sends[1] && !wl3_ds_outbox_count(&outbox) && wl3_ds_net_upstream_epoch() == host_epoch);
    return errors;
}
static int tick_held(void) {
    unsigned char f[WL3_DS_FRAME_MAX];
    size_t n = frame(f, "_IDd", 1);
    as_host("tick held: with mod_options' tick slots all taken the 2P transport stays off", 1);
    CHECK(!wl3_ds_net_sendable());
    wl3_ds_net_send(wl3_dl_key("_IDd"), f, n);
    CHECK(!fx.sends[1]);
    return errors;
}

int main(int argc, char **argv) {
    setvbuf(stdout, NULL, _IONBF, 0);
    fx_world_init();
    net_clock_ms = fake_net_clock;
    wl3_ds_net_set_receiver(on_state);
    if (argc > 1 && !strcmp(argv[1], "--init-fails")) {
        fx.field_missing = "connectionId";
        CHECK(door_sync_2p.post_init() == 0 && !init_ok && !tick_fn &&
              fx_logged("door_sync_2p post_init FAIL: UNET's public handlers didn't bind, so door states stay off in two-player sessions"));
        fx.field_missing = NULL;
        if (init_failed()) return 1;
        printf("PASS door_sync_net --init-fails (%d checks): with UNET's metadata unbound, door_sync_2p fails, takes no tick and sends "
               "nothing\n",
               checks);
        return 0;
    }
    if (argc > 1 && !strcmp(argv[1], "--tick-taken")) {
        tick_taken = 1;
        CHECK(door_sync_2p.post_init() == 0 && !init_ok &&
              fx_logged("door_sync_2p post_init FAIL: mod_options' frame tick observers are all taken"));
        if (tick_held()) return 1;
        printf("PASS door_sync_net --tick-taken (%d checks): with mod_options' tick slots all taken, door_sync_2p fails and the host sends nothing\n",
               checks);
        return 0;
    }
    CHECK(door_sync_2p.post_init() == 1 && init_ok && tick_fn == tick && fx_logged("door_sync_2p ready: "));
    if (argc > 1 && !strcmp(argv[1], "--guest-collision")) {
        if (guest_collision()) return 1;
        printf("PASS door_sync_net --guest-collision (%d checks): a held id keeps the 2P transport off, both roles\n", checks);
        return 0;
    }
    guest_registers_its_handler_from_the_tick();
    guest_registration_runs_on_a_timer();
    guest_takes_only_the_hosts_frames();
    guest_epochs_follow_the_host_connection();
    a_guest_sends_nothing();
    the_host_needs_a_capable_guest();
    a_frame_goes_isolated();
    a_refused_frame_waits_for_the_tick();
    a_failed_send_waits_for_the_tick();
    the_tick_sends_oldest_first_and_stops_at_a_refusal();
    a_refusal_first_seen_in_the_tick_counts_the_outbox_once();
    a_newer_frame_for_the_door_replaces_the_queued_one();
    a_full_outbox_drops_its_oldest();
    the_outbox_is_cleared_without_a_capable_guest();
    the_registry_carries_3p();
    if (errors) {
        printf("FAIL door_sync_net: %d of %d checks\n", errors, checks);
        return 1;
    }
    printf("PASS door_sync_net (%d checks): the guest's handler registered from mod_options' tick every %u ms (again for a new "
           "client, not every tick with none), with no capability read on a guest or on a host with an empty outbox, and its receive "
           "gates; the host epoch, kept only after a valid frame and moved by another connection or connectionId, and the upstream's; the host's gate (a capable guest, a readable guest count); every frame "
           "isolated, the last of its packet; a refused or failed frame kept per door (a newer one replacing it), sent oldest first from "
           "the tick, which stops at the first the channel doesn't take, never sent twice; the refusal line's count; the outbox's cap and "
           "its counted, rate-limited line; cleared on a guest, in 3P and without a capable guest; the 3P registry path, its receive gate and epoch\n",
           checks, REGISTER_CHECK_MS);
    return 0;
}
