/* combat_aim_pose: the rules for sharing a player's aim pose (combat_aim_pose_logic.c), run through a model of the three
 * peers that applies them as combat_aim_pose.c does: the aimer's peer decides when to send, the host judges, takes the
 * message for its copy and relays it, every other peer judges and takes it, and each copy applies it only while settled. */
#include "../src/features/combat_aim_pose_logic.h"
#include "../src/features/combat_move_sync_logic.h"
#include <math.h>
#include <stdio.h>
#include <string.h>

static int failures, checks;
static const char *scenario;
#define CHECK(expr) do { ++checks; if (!(expr)) { printf("FAIL combat_aim_pose %s: %s (line %d)\n", scenario, #expr, __LINE__); ++failures; } } while (0)

enum { HOST = 0, GUEST_A = 1, GUEST_B = 232, ENEMY = 4 };
static const int players[3] = {HOST, GUEST_A, GUEST_B};
#define ZONE_ID 41u
#define OTHER_ZONE_ID 77u
#define LOW WL3_AIM_STATE_LOW_COVER
#define RIGHT WL3_AIM_STATE_HIGH_RIGHT
#define LEFT WL3_AIM_STATE_HIGH_LEFT
#define HOLD WL3_AIM_HOLD_FRAMES
static const float POINT[3] = {12.5f, 0.25f, -40.0f};
static const float POINT2[3] = {13.5f, 0.25f, -40.0f};

static wl3_aim_msg pose_msg(int owner, uint32_t character, uint32_t seq, int state) {
    wl3_aim_msg m;
    memset(&m, 0, sizeof(m));
    m.zone_id = ZONE_ID;
    m.character = character;
    m.seq = seq;
    m.owner = owner;
    m.what = WL3_AIM_POSE;
    m.state = state;
    memcpy(m.point, POINT, sizeof(POINT));
    return m;
}
static wl3_aim_msg clear_msg(int owner, uint32_t character, uint32_t seq) {
    wl3_aim_msg m = pose_msg(owner, character, seq, 0);
    m.what = WL3_AIM_CLEAR;
    memset(m.point, 0, sizeof(m.point));
    return m;
}
static bool same_msg(const wl3_aim_msg *a, const wl3_aim_msg *b) {
    return a->zone_id == b->zone_id && a->character == b->character && a->seq == b->seq && a->owner == b->owner && a->what == b->what &&
           a->state == b->state && !memcmp(a->point, b->point, sizeof(a->point)) && a->count == b->count;
}
static wl3_aim_copy_facts at_frame(uint32_t frame) { return (wl3_aim_copy_facts){true, ZONE_ID, frame, 0}; }

/* ---- the three peers ---- */
#define CHARS 3
static const uint32_t char_net[CHARS] = {3021u, 4021u, 5021u};
typedef struct {
    bool settled;
    uint32_t zone_id, count, ran[WL3_MS_RECENT];
    uint64_t ran_ms[WL3_MS_RECENT];
    int pose;
    unsigned applies;
    bool applied_while_busy;
    wl3_aim_copy waiting;
} copy;
typedef struct {
    int local;
    wl3_aim_seen seen;
    wl3_aim_sender send;
    uint32_t seq;
    copy c[CHARS];
} peer;
typedef struct {
    peer p[3];
    uint64_t now;
    uint32_t frame;
    unsigned messages, relays;
    wl3_aim_verdict last_verdict;
} net;
static peer *at(net *n, int faction) { return &n->p[wl3_phase_slot(faction)]; }
static int char_of(int faction) { return wl3_phase_slot(faction); }
static void net_init(net *n) {
    memset(n, 0, sizeof(*n));
    n->now = 10000;
    n->frame = 100;
    for (int i = 0; i < 3; ++i) {
        n->p[i].local = players[i];
        n->p[i].seq = 1000u * (unsigned)(i + 1);
        for (int k = 0; k < CHARS; ++k) {
            n->p[i].c[k].settled = true;
            n->p[i].c[k].zone_id = ZONE_ID;
        }
    }
}
static wl3_aim_character facts_on(const net *n, peer *p, const wl3_aim_msg *m) {
    wl3_aim_character f;
    memset(&f, 0, sizeof(f));
    for (int k = 0; k < CHARS; ++k)
        if (char_net[k] == m->character) {
            uint32_t next = m->count + 1u;
            f.found = true;
            f.faction = players[k];
            f.zone_id = p->c[k].zone_id;
            f.count = p->c[k].count;
            f.next_ran = p->c[k].ran[next % WL3_MS_RECENT] == next;
            f.next_age_ms = f.next_ran ? n->now - p->c[k].ran_ms[next % WL3_MS_RECENT] : 0;
        }
    return f;
}
static void take(peer *p, const wl3_aim_msg *m, uint64_t now) {
    for (int k = 0; k < CHARS; ++k)
        if (char_net[k] == m->character) (void)wl3_aim_on_arrival(&p->c[k].waiting, m, p->c[k].count, now);
}
/* A message from its owner's peer, routed as combat_aim_pose.c routes it; the transport tells the host who sent it. */
static void deliver(net *n, int sender, const wl3_aim_msg *m) {
    unsigned char wire[WL3_AIM_WIRE_SIZE];
    wl3_aim_msg got;
    peer *h = at(n, HOST);
    wl3_aim_route route = wl3_aim_route_for(sender == HOST, m->owner, sender);
    ++n->messages;
    if (route == WL3_AIM_TO_HOST) {
        if (!wl3_aim_encode(wire, WL3_AIM_KIND_REQUEST, m) || !wl3_aim_decode(wire, sizeof(wire), WL3_AIM_KIND_REQUEST, &got)) return;
        wl3_aim_character f = facts_on(n, h, &got);
        if ((n->last_verdict = wl3_aim_host_judge(&h->seen, sender, &f, &got)) != WL3_AIM_ACCEPT) return;
        wl3_aim_record(&h->seen, &got);
        take(h, &got, n->now);
        route = wl3_aim_route_for(true, got.owner, HOST);
    } else {
        got = *m;
    }
    for (int i = 0; i < 3; ++i) {
        peer *g = &n->p[i];
        wl3_aim_msg relayed;
        if (g->local == HOST || (route == WL3_AIM_TO_OTHER_GUESTS && g->local == got.owner)) continue;
        if (!wl3_aim_encode(wire, WL3_AIM_KIND_SHOW, &got) || !wl3_aim_decode(wire, sizeof(wire), WL3_AIM_KIND_SHOW, &relayed)) continue;
        ++n->relays;
        wl3_aim_character f = facts_on(n, g, &relayed);
        if ((n->last_verdict = wl3_aim_peer_judge(&g->seen, g->local, &f, &relayed)) != WL3_AIM_ACCEPT) continue;
        wl3_aim_record(&g->seen, &relayed);
        take(g, &relayed, n->now);
    }
}
static wl3_aim_msg own_msg(net *n, int owner, wl3_aim_what what, int state) {
    peer *p = at(n, owner);
    wl3_aim_msg m = what == WL3_AIM_POSE ? pose_msg(owner, char_net[char_of(owner)], ++p->seq, state) : clear_msg(owner, char_net[char_of(owner)], ++p->seq);
    m.count = p->c[char_of(owner)].count;
    return m;
}
static bool prearm(net *n, int owner, int state) {
    peer *p = at(n, owner);
    wl3_aim_send due = wl3_aim_prearm_due(&p->send, ZONE_ID, state, POINT, n->now);
    wl3_aim_msg m;
    p->c[char_of(owner)].pose = state;
    if (due != WL3_AIM_SEND_START && due != WL3_AIM_SEND_CHANGE) return false;
    m = own_msg(n, owner, WL3_AIM_POSE, state);
    deliver(n, owner, &m);
    wl3_aim_pose_sent(&p->send, ZONE_ID, state, n->now);
    return true;
}
static void own_clear(net *n, int owner, wl3_aim_clear_kind kind) {
    peer *p = at(n, owner);
    bool posed = p->c[char_of(owner)].pose != 0;
    wl3_aim_msg m;
    p->c[char_of(owner)].pose = 0;
    if (wl3_aim_clear_sends(&p->send, kind, posed)) {
        m = own_msg(n, owner, WL3_AIM_CLEAR, 0);
        deliver(n, owner, &m);
    }
    wl3_aim_sender_cleared(&p->send);
}
static void counted_rpc(net *n, int owner, int peer_faction) {
    copy *c = &at(n, peer_faction)->c[char_of(owner)];
    ++c->count;
    c->ran[c->count % WL3_MS_RECENT] = c->count;
    c->ran_ms[c->count % WL3_MS_RECENT] = n->now;
}
static void update_copy(net *n, peer *p, int owner) {
    copy *c = &p->c[char_of(owner)];
    wl3_aim_copy_facts f = {c->settled, c->zone_id, n->frame, c->count};
    wl3_aim_step s = wl3_aim_copy_step(&c->waiting, &f, n->now);
    if (s.verdict != WL3_AIM_STEP_APPLY) return;
    if (!c->settled) c->applied_while_busy = true;
    c->pose = s.msg.what == WL3_AIM_POSE ? s.msg.state : 0;
    ++c->applies;
    if (s.msg.what == WL3_AIM_CLEAR) wl3_aim_on_local_clear(&c->waiting, n->frame);
}
static void tick(net *n, int owner) {
    for (int i = 0; i < 3; ++i)
        if (n->p[i].local != owner) update_copy(n, &n->p[i], owner);
    n->now += 16;
    ++n->frame;
}
static copy *copy_on(net *n, int peer_faction, int owner) { return &at(n, peer_faction)->c[char_of(owner)]; }

/* ---- the wire ---- */
static void test_wire(void) {
    unsigned char wire[WL3_AIM_WIRE_SIZE], bad[WL3_AIM_WIRE_SIZE + 1];
    wl3_aim_msg m = pose_msg(GUEST_B, 5021u, 77u, RIGHT), got, c = clear_msg(HOST, 3021u, 0xFFFFFFFFu);
    uint32_t v;
    float x;
    scenario = "wire";
    m.count = 0x01020304u;
    CHECK(wl3_aim_encode(wire, WL3_AIM_KIND_REQUEST, &m));
    CHECK(wire[0] == 'C' && wire[1] == 'A' && wire[2] == WL3_AIM_WIRE_VERSION && wire[3] == WL3_AIM_KIND_REQUEST);
    memcpy(&v, wire + 4, 4);
    CHECK(v == ZONE_ID);
    memcpy(&v, wire + 8, 4);
    CHECK(v == 5021u);
    memcpy(&v, wire + 12, 4);
    CHECK(v == 77u);
    CHECK(wire[16] == 2 && wire[17] == WL3_AIM_POSE && wire[18] == RIGHT && wire[19] == 0);
    memcpy(&x, wire + 24, 4);
    CHECK(x == POINT[1]);
    memcpy(&v, wire + 32, 4);
    CHECK(v == 0x01020304u);
    CHECK(wl3_aim_decode(wire, sizeof(wire), WL3_AIM_KIND_REQUEST, &got) && same_msg(&got, &m));
    CHECK(!wl3_aim_decode(wire, sizeof(wire), WL3_AIM_KIND_SHOW, &got));
    CHECK(wl3_aim_encode(wire, WL3_AIM_KIND_SHOW, &c) && wl3_aim_decode(wire, sizeof(wire), WL3_AIM_KIND_SHOW, &got) && same_msg(&got, &c));
    CHECK(wire[16] == 0 && wire[17] == WL3_AIM_CLEAR && wire[18] == 0);
    CHECK(!wl3_aim_encode(wire, 3u, &m) && !wl3_aim_encode(wire, 0u, &m));
    memset(&got, 0x5a, sizeof(got));
    CHECK(wl3_aim_encode(wire, WL3_AIM_KIND_REQUEST, &m));
    memcpy(bad, wire, sizeof(wire));
    bad[WL3_AIM_WIRE_SIZE] = 0;
    CHECK(!wl3_aim_decode(bad, sizeof(bad), WL3_AIM_KIND_REQUEST, &got));
    CHECK(!wl3_aim_decode(wire, sizeof(wire) - 1, WL3_AIM_KIND_REQUEST, &got));
    CHECK(!wl3_aim_decode(wire, 32u, WL3_AIM_KIND_REQUEST, &got));
    {
        static const struct { unsigned at; unsigned char value; const char *what; } corrupt[] = {
            {0, 'X', "magic"}, {1, 'H', "magic"}, {2, 0, "an older version"}, {2, 2, "a newer version"}, {3, 2, "the other kind"},
            {16, 3, "an owner slot"}, {17, 0, "what"}, {17, 3, "what"}, {18, 0, "a pose with no state"}, {18, 5, "a state past HighBack"},
            {19, 1, "the spare byte"}};
        for (size_t i = 0; i < sizeof(corrupt) / sizeof(corrupt[0]); ++i) {
            memcpy(bad, wire, sizeof(wire));
            bad[corrupt[i].at] = corrupt[i].value;
            if (wl3_aim_decode(bad, WL3_AIM_WIRE_SIZE, WL3_AIM_KIND_REQUEST, &got)) printf("  decoded with %s at byte %u\n", corrupt[i].what, corrupt[i].at);
            CHECK(!wl3_aim_decode(bad, WL3_AIM_WIRE_SIZE, WL3_AIM_KIND_REQUEST, &got));
        }
    }
    CHECK(wl3_aim_encode(wire, WL3_AIM_KIND_SHOW, &c));
    memcpy(bad, wire, sizeof(wire));
    bad[18] = LOW;
    CHECK(!wl3_aim_decode(bad, WL3_AIM_WIRE_SIZE, WL3_AIM_KIND_SHOW, &got));
    memcpy(bad, wire, sizeof(wire));
    bad[21] = 0x3f;
    CHECK(!wl3_aim_decode(bad, WL3_AIM_WIRE_SIZE, WL3_AIM_KIND_SHOW, &got));
    {
        wl3_aim_msg z = m;
        z.zone_id = 0;
        CHECK(!wl3_aim_encode(wire, WL3_AIM_KIND_REQUEST, &z));
        z = m;
        z.character = 0;
        CHECK(!wl3_aim_encode(wire, WL3_AIM_KIND_REQUEST, &z));
        z = m;
        z.owner = ENEMY;
        CHECK(!wl3_aim_encode(wire, WL3_AIM_KIND_REQUEST, &z));
        z = m;
        z.point[0] = NAN;
        CHECK(!wl3_aim_encode(wire, WL3_AIM_KIND_REQUEST, &z));
        z = m;
        z.point[2] = 1e9f;
        CHECK(!wl3_aim_encode(wire, WL3_AIM_KIND_REQUEST, &z));
        z = m;
        z.state = 0;
        CHECK(!wl3_aim_msg_ok(&z));
    }
    CHECK(!strcmp(wl3_aim_what_name(WL3_AIM_POSE), "pose") && !strcmp(wl3_aim_what_name(WL3_AIM_CLEAR), "clear"));

    scenario = "the count: a copy past the message's count whose next RPC just ran is behind, compared serially";
    CHECK(!wl3_aim_behind(5u, 5u, true, 0) && !wl3_aim_behind(4u, 5u, true, 0) && wl3_aim_behind(6u, 5u, true, 0));
    CHECK(wl3_aim_behind(2u, 0xFFFFFFFEu, true, 0) && !wl3_aim_behind(0xFFFFFFFEu, 2u, true, 0));
    scenario = "the count: a lead whose next RPC ran WL3_MS_IN_FLIGHT_MS ago or more, or isn't among the last WL3_MS_RECENT, is a gap";
    CHECK(wl3_aim_behind(6u, 5u, true, WL3_MS_IN_FLIGHT_MS - 1u) && !wl3_aim_behind(6u, 5u, true, WL3_MS_IN_FLIGHT_MS));
    CHECK(!wl3_aim_behind(6u, 5u, false, 0) && !wl3_aim_behind(40u, 5u, false, 0) && !wl3_aim_behind(40u, 5u, true, 60000u));
}
_Static_assert(WL3_AIM_REQUEST == 0x7E45u && WL3_AIM_SHOW == 0x7E46u && WL3_AIM_WIRE_SIZE == 36u, "the types and size docs/PROTOCOL_IDS.md gives");

/* ---- when the aimer's peer sends ---- */
static void test_sender(void) {
    wl3_aim_sender s;
    uint64_t now = 5000;
    unsigned sends = 0;
    scenario = "sender";
    memset(&s, 0, sizeof(s));
    CHECK(wl3_aim_prearm_due(&s, ZONE_ID, 0, POINT, now) == WL3_AIM_SEND_NONE);
    CHECK(wl3_aim_prearm_due(&s, 0, LOW, POINT, now) == WL3_AIM_SEND_NONE);
    CHECK(wl3_aim_prearm_due(&s, ZONE_ID, 5, POINT, now) == WL3_AIM_SEND_NONE);
    CHECK(wl3_aim_prearm_due(&s, ZONE_ID, LOW, POINT, now) == WL3_AIM_SEND_START);
    wl3_aim_pose_sent(&s, ZONE_ID, LOW, now);
    CHECK(wl3_aim_prearm_due(&s, ZONE_ID, LOW, POINT, now + 1) == WL3_AIM_SEND_NONE);
    CHECK(wl3_aim_prearm_due(&s, ZONE_ID, LOW, POINT, now + 60000) == WL3_AIM_SEND_NONE);
    CHECK(wl3_aim_prearm_due(&s, OTHER_ZONE_ID, LOW, POINT, now + 1) == WL3_AIM_SEND_START);
    wl3_aim_sender_cleared(&s);
    CHECK(wl3_aim_prearm_due(&s, ZONE_ID, LOW, POINT, now + 2) == WL3_AIM_SEND_START);

    scenario = "sender: a tall cover's side change waits out the gap";
    memset(&s, 0, sizeof(s));
    wl3_aim_pose_sent(&s, ZONE_ID, RIGHT, now);
    CHECK(wl3_aim_prearm_due(&s, ZONE_ID, LEFT, POINT2, now + WL3_AIM_GAP_MS - 1) == WL3_AIM_SEND_HELD);
    CHECK(s.held && s.held_state == LEFT && !memcmp(s.held_point, POINT2, sizeof(POINT2)));
    CHECK(wl3_aim_prearm_due(&s, ZONE_ID, RIGHT, POINT, now + WL3_AIM_GAP_MS - 1) == WL3_AIM_SEND_NONE && !s.held);
    CHECK(wl3_aim_prearm_due(&s, ZONE_ID, LEFT, POINT, now + WL3_AIM_GAP_MS) == WL3_AIM_SEND_CHANGE);
    wl3_aim_pose_sent(&s, ZONE_ID, LEFT, now + WL3_AIM_GAP_MS);
    CHECK(wl3_aim_prearm_due(&s, ZONE_ID, LEFT, POINT, now + 2 * WL3_AIM_GAP_MS) == WL3_AIM_SEND_NONE);

    scenario = "sender: a held change is due at the gap's end with no further pre-arm";
    memset(&s, 0, sizeof(s));
    wl3_aim_pose_sent(&s, ZONE_ID, RIGHT, now);
    CHECK(!wl3_aim_held_due(&s, ZONE_ID, now + WL3_AIM_GAP_MS));
    CHECK(wl3_aim_prearm_due(&s, ZONE_ID, LEFT, POINT2, now + 1) == WL3_AIM_SEND_HELD);
    CHECK(!wl3_aim_held_due(&s, ZONE_ID, now + WL3_AIM_GAP_MS - 1));
    CHECK(wl3_aim_held_due(&s, ZONE_ID, now + WL3_AIM_GAP_MS));
    CHECK(!wl3_aim_held_due(&s, OTHER_ZONE_ID, now + WL3_AIM_GAP_MS) && !wl3_aim_held_due(&s, 0, now + WL3_AIM_GAP_MS));
    wl3_aim_pose_sent(&s, ZONE_ID, LEFT, now + WL3_AIM_GAP_MS);
    CHECK(!s.held && !wl3_aim_held_due(&s, ZONE_ID, now + 4 * WL3_AIM_GAP_MS));
    CHECK(wl3_aim_prearm_due(&s, ZONE_ID, RIGHT, POINT, now + WL3_AIM_GAP_MS + 1) == WL3_AIM_SEND_HELD);
    wl3_aim_sender_cleared(&s);
    CHECK(!s.held && !wl3_aim_held_due(&s, ZONE_ID, now + 4 * WL3_AIM_GAP_MS));

    scenario = "sender: one aim's frames send its start once";
    memset(&s, 0, sizeof(s));
    for (unsigned frame = 0; frame < 150; ++frame, now += 16) {
        wl3_aim_send due = wl3_aim_prearm_due(&s, ZONE_ID, LOW, POINT, now);
        if (due == WL3_AIM_SEND_START || due == WL3_AIM_SEND_CHANGE) {
            ++sends;
            wl3_aim_pose_sent(&s, ZONE_ID, LOW, now);
        }
    }
    CHECK(sends == 1);

    scenario = "sender: a side that flips every frame sends at most once per gap";
    memset(&s, 0, sizeof(s));
    sends = 0;
    for (unsigned frame = 0; frame < 125; ++frame, now += 16) {
        int state = frame % 2 ? LEFT : RIGHT;
        wl3_aim_send due = wl3_aim_prearm_due(&s, ZONE_ID, state, POINT, now);
        if (due == WL3_AIM_SEND_START || due == WL3_AIM_SEND_CHANGE) {
            ++sends;
            wl3_aim_pose_sent(&s, ZONE_ID, state, now);
        }
    }
    CHECK(sends >= 2 && sends <= 1u + (125u * 16u) / WL3_AIM_GAP_MS + 1u);
}

/* ---- who called, which clears send, and the cancel fix ---- */
static const wl3_aim_site_row *row_at(wl3_aim_target target, uint32_t site) {
    for (size_t i = 0; i < wl3_aim_site_row_count; ++i)
        if (wl3_aim_site_rows[i].target == target && wl3_aim_site_rows[i].site == site) return &wl3_aim_site_rows[i];
    return NULL;
}
/* Every caller-table row and its class, as the disassembly gives it (the scan in test_combat_aim_pose_runtime checks the
 * sites against the image), written out apart from the table so a row moved to another class goes red. */
static const struct {
    uint32_t site;
    wl3_aim_target target;
    wl3_aim_caller caller;
} expected_rows[] = {
    {0x7FF776u, WL3_AIM_AT_CLEAR_COVER, WL3_AIM_CALLER_UNSELECT},
    {0x834842u, WL3_AIM_AT_CLEAR_COVER, WL3_AIM_CALLER_UNSELECT},
    {0xABB3B8u, WL3_AIM_AT_CLEAR_COVER, WL3_AIM_CALLER_SHARED},
    {0xABB435u, WL3_AIM_AT_CLEAR_COVER, WL3_AIM_CALLER_SHARED},
    {0xABB4C8u, WL3_AIM_AT_CLEAR_COVER, WL3_AIM_CALLER_SHARED},
    {0xABB7BEu, WL3_AIM_AT_CLEAR_COVER, WL3_AIM_CALLER_SHARED},
    {0xEB442Bu, WL3_AIM_AT_CLEAR_COVER, WL3_AIM_CALLER_SHARED},
    {0x818606u, WL3_AIM_AT_CLEAR_COVER, WL3_AIM_CALLER_JUMP},
    {0xBC68B7u, WL3_AIM_AT_CLEAR_HIGH, WL3_AIM_CALLER_CANCEL},
    {0xBC1FFBu, WL3_AIM_AT_CLEAR_ABILITY, WL3_AIM_CALLER_ATTACK},
    {0xBC3525u, WL3_AIM_AT_CLEAR_ABILITY, WL3_AIM_CALLER_ATTACK},
    {0xBC3F30u, WL3_AIM_AT_CLEAR_ABILITY, WL3_AIM_CALLER_ATTACK},
    {0xBC4609u, WL3_AIM_AT_CLEAR_ABILITY, WL3_AIM_CALLER_ATTACK},
    {0x9E2747u, WL3_AIM_AT_CLEAR_ABILITY, WL3_AIM_CALLER_ATTACK},
    {0x831D95u, WL3_AIM_AT_CLEAR_ABILITY, WL3_AIM_CALLER_CANCEL},
    {0x929648u, WL3_AIM_AT_CLEAR_ABILITY, WL3_AIM_CALLER_CANCEL},
    {0x92F18Cu, WL3_AIM_AT_CLEAR_ABILITY, WL3_AIM_CALLER_CANCEL},
    {0xA9A689u, WL3_AIM_AT_CLEAR_ABILITY, WL3_AIM_CALLER_SWITCH},
    {0xBD2ABFu, WL3_AIM_AT_CLEAR_ABILITY, WL3_AIM_CALLER_CANCEL},
    {0xBD2B14u, WL3_AIM_AT_CLEAR_ABILITY, WL3_AIM_CALLER_CANCEL},
    {0xBD3E1Du, WL3_AIM_AT_CLEAR_ABILITY, WL3_AIM_CALLER_CANCEL},
    {0xBD4444u, WL3_AIM_AT_CLEAR_ABILITY, WL3_AIM_CALLER_CANCEL},
    {0xBD50DBu, WL3_AIM_AT_CLEAR_ABILITY, WL3_AIM_CALLER_CANCEL},
    {0xBDA156u, WL3_AIM_AT_CLEAR_ABILITY, WL3_AIM_CALLER_CANCEL},
    {0xCD33C3u, WL3_AIM_AT_CLEAR_ABILITY, WL3_AIM_CALLER_CANCEL},
    {0xF51D69u, WL3_AIM_AT_CLEAR_ABILITY, WL3_AIM_CALLER_CANCEL},
    {0x9C848Fu, WL3_AIM_AT_CLEAR_ABILITY, WL3_AIM_CALLER_JUMP},
    {0x9C8671u, WL3_AIM_AT_CLEAR_ABILITY, WL3_AIM_CALLER_JUMP},
    {0xBC201Fu, WL3_AIM_AT_SET_ATTACK_MODE, WL3_AIM_CALLER_ATTACK},
    {0xBC4072u, WL3_AIM_AT_SET_ATTACK_MODE, WL3_AIM_CALLER_ATTACK},
    {0xBD280Fu, WL3_AIM_AT_SET_ATTACK_MODE, WL3_AIM_CALLER_ATTACK},
    {0xBC68DEu, WL3_AIM_AT_SET_ATTACK_MODE, WL3_AIM_CALLER_OTHER},
    {0xBD2C6Cu, WL3_AIM_AT_SET_ATTACK_MODE, WL3_AIM_CALLER_OTHER},
    {0xBD7EDDu, WL3_AIM_AT_SET_ATTACK_MODE, WL3_AIM_CALLER_OTHER},
    {0xBD9D7Fu, WL3_AIM_AT_SET_ATTACK_MODE, WL3_AIM_CALLER_CANCEL},
    {0x903DBEu, WL3_AIM_AT_TOGGLE_ATTACK_MODE, WL3_AIM_CALLER_CANCEL},
    {0x9043D2u, WL3_AIM_AT_TOGGLE_ATTACK_MODE, WL3_AIM_CALLER_JUMP},
    {0x9290ADu, WL3_AIM_AT_TOGGLE_ATTACK_MODE, WL3_AIM_CALLER_SWITCH},
    {0xBC7151u, WL3_AIM_AT_TOGGLE_ATTACK_MODE, WL3_AIM_CALLER_JUMP},
    {0xBC7369u, WL3_AIM_AT_TOGGLE_ATTACK_MODE, WL3_AIM_CALLER_JUMP},
    {0xBC7615u, WL3_AIM_AT_TOGGLE_ATTACK_MODE, WL3_AIM_CALLER_CANCEL},
    {0xBD2AF8u, WL3_AIM_AT_TOGGLE_ATTACK_MODE, WL3_AIM_CALLER_CANCEL},
    {0xF51A64u, WL3_AIM_AT_TOGGLE_ATTACK_MODE, WL3_AIM_CALLER_OTHER},
    {0xF520E7u, WL3_AIM_AT_TOGGLE_ATTACK_MODE, WL3_AIM_CALLER_OTHER},
};
#define EXPECTED_ROWS (sizeof(expected_rows) / sizeof(expected_rows[0]))
static void test_callers(void) {
    /* The calls after an attack's command, from the disassembly. */
    static const uint32_t attack_calls[] = {0xBC1FFBu, 0xBC3525u, 0xBC3F30u, 0xBC4609u, 0x9E2747u};
    static const uint32_t mode_attack_calls[] = {0xBC201Fu, 0xBC4072u, 0xBD280Fu};
    unsigned cancels = 0, attacks = 0, jumps = 0, switches = 0;
    scenario = "callers: the table's rows";
    for (size_t i = 0; i < wl3_aim_site_row_count; ++i) {
        const wl3_aim_site_row *r = &wl3_aim_site_rows[i];
        CHECK(r->target < WL3_AIM_TARGETS && r->caller != WL3_AIM_CALLER_UNLISTED && r->in && *r->in);
        CHECK(row_at(r->target, r->site) == r);
        if (r->caller == WL3_AIM_CALLER_JUMP) {
            ++jumps;
            CHECK(wl3_aim_caller_at(r->target, r->site + 5u) == WL3_AIM_CALLER_UNLISTED);
        } else {
            CHECK(wl3_aim_caller_at(r->target, r->site + 5u) == r->caller);
        }
        cancels += r->caller == WL3_AIM_CALLER_CANCEL;
        attacks += r->caller == WL3_AIM_CALLER_ATTACK;
        switches += r->caller == WL3_AIM_CALLER_SWITCH;
    }
    CHECK(jumps == 6 && cancels > 0 && attacks == 8 && switches == 2);
    scenario = "callers: every row's class is the disassembly's";
    CHECK(wl3_aim_site_row_count == EXPECTED_ROWS);
    for (size_t i = 0; i < EXPECTED_ROWS; ++i) {
        const wl3_aim_site_row *r = row_at(expected_rows[i].target, expected_rows[i].site);
        if (!r || r->caller != expected_rows[i].caller) printf("  row 0x%X (target %d) isn't %s\n", expected_rows[i].site, (int)expected_rows[i].target, wl3_aim_caller_name(expected_rows[i].caller));
        CHECK(r && r->caller == expected_rows[i].caller);
        if (expected_rows[i].target == WL3_AIM_AT_TOGGLE_ATTACK_MODE) CHECK(expected_rows[i].caller != WL3_AIM_CALLER_ATTACK);
    }
    for (int t = 0; t < WL3_AIM_TARGETS; ++t) CHECK(wl3_aim_caller_at((wl3_aim_target)t, 0x1234u) == WL3_AIM_CALLER_UNLISTED);
    for (int k = WL3_AIM_CALLER_UNLISTED; k <= WL3_AIM_CALLER_JUMP; ++k) CHECK(strcmp(wl3_aim_caller_name((wl3_aim_caller)k), "?") != 0);

    scenario = "callers: every call after an attack's command keeps the pose";
    for (size_t i = 0; i < sizeof(attack_calls) / sizeof(attack_calls[0]); ++i) {
        const wl3_aim_site_row *r = row_at(WL3_AIM_AT_CLEAR_ABILITY, attack_calls[i]);
        CHECK(r && r->caller == WL3_AIM_CALLER_ATTACK);
        CHECK(!wl3_aim_cancel_clears(true, attack_calls[i] + 5u));
    }
    for (size_t i = 0; i < sizeof(mode_attack_calls) / sizeof(mode_attack_calls[0]); ++i) {
        const wl3_aim_site_row *r = row_at(WL3_AIM_AT_SET_ATTACK_MODE, mode_attack_calls[i]);
        CHECK(r && r->caller == WL3_AIM_CALLER_ATTACK);
        CHECK(!wl3_aim_mode_exit_clears(true, true, false, false, mode_attack_calls[i] + 5u, 0u));
    }

    scenario = "cancel fix: a CANCEL caller of ClearActiveAbility clears an aim, nothing else does";
    for (size_t i = 0; i < EXPECTED_ROWS; ++i) {
        if (expected_rows[i].target != WL3_AIM_AT_CLEAR_ABILITY) continue;
        CHECK(wl3_aim_cancel_clears(true, expected_rows[i].site + 5u) == (expected_rows[i].caller == WL3_AIM_CALLER_CANCEL));
        CHECK(!wl3_aim_cancel_clears(false, expected_rows[i].site + 5u));
    }
    CHECK(!wl3_aim_cancel_clears(true, 0u) && !wl3_aim_cancel_clears(true, 0x1234u));

    scenario = "cancel fix: leaving attack mode through ToggleAttackMode while aiming";
    {
        const wl3_aim_site_row *toggle = row_at(WL3_AIM_AT_SET_ATTACK_MODE, 0xBD9D7Fu);
        uint32_t ret = 0xBD9D7Fu + 5u;
        CHECK(toggle && toggle->caller == WL3_AIM_CALLER_CANCEL);
        CHECK(wl3_aim_mode_exit_clears(true, true, false, false, ret, 0u));
        CHECK(!wl3_aim_mode_exit_clears(false, true, false, false, ret, 0u));
        CHECK(!wl3_aim_mode_exit_clears(true, false, false, false, ret, 0u));
        CHECK(!wl3_aim_mode_exit_clears(true, true, true, false, ret, 0u));
        CHECK(!wl3_aim_mode_exit_clears(true, true, false, true, ret, 0u));
        CHECK(!wl3_aim_mode_exit_clears(true, true, false, false, 0x1234u, 0u));
        for (size_t i = 0; i < EXPECTED_ROWS; ++i)
            if (expected_rows[i].target == WL3_AIM_AT_SET_ATTACK_MODE)
                CHECK(wl3_aim_mode_exit_clears(true, true, false, false, expected_rows[i].site + 5u, 0u) == (expected_rows[i].caller == WL3_AIM_CALLER_CANCEL));
    }

    scenario = "switch: clearing the ability or leaving attack mode on the way to another ability's aim keeps the pose";
    {
        uint32_t ret = 0xBD9D7Fu + 5u;
        CHECK(!wl3_aim_cancel_clears(true, 0xA9A689u + 5u));
        CHECK(!wl3_aim_mode_exit_clears(true, true, false, false, ret, 0x9290ADu + 5u));
        CHECK(wl3_aim_mode_exit_clears(true, true, false, false, ret, 0xBD2AF8u + 5u));
        CHECK(wl3_aim_mode_exit_clears(true, true, false, false, ret, 0x1234u));
        for (size_t i = 0; i < EXPECTED_ROWS; ++i)
            if (expected_rows[i].target == WL3_AIM_AT_TOGGLE_ATTACK_MODE)
                CHECK(wl3_aim_mode_exit_clears(true, true, false, false, ret, expected_rows[i].site + 5u) == (expected_rows[i].caller != WL3_AIM_CALLER_SWITCH));
        CHECK(!wl3_aim_mode_exit_clears(true, true, false, false, 0xBC68DEu + 5u, 0xBD2AF8u + 5u));
    }

    scenario = "clear kinds";
    CHECK(wl3_aim_clear_kind_at(0x7FF776u + 5u, false) == WL3_AIM_CLEAR_UNSELECT);
    CHECK(wl3_aim_clear_kind_at(0x834842u + 5u, false) == WL3_AIM_CLEAR_UNSELECT);
    CHECK(wl3_aim_clear_kind_at(0xBC68B7u + 5u, false) == WL3_AIM_CLEAR_CANCEL);
    CHECK(wl3_aim_clear_kind_at(0x1234u, true) == WL3_AIM_CLEAR_CANCEL);
    for (size_t i = 0; i < EXPECTED_ROWS; ++i)
        if (expected_rows[i].target == WL3_AIM_AT_CLEAR_COVER && expected_rows[i].caller == WL3_AIM_CALLER_SHARED)
            CHECK(wl3_aim_clear_kind_at(expected_rows[i].site + 5u, false) == WL3_AIM_CLEAR_SHARED);
    CHECK(wl3_aim_clear_kind_at(0u, false) == WL3_AIM_CLEAR_SHARED && wl3_aim_clear_kind_at(0x1234u, false) == WL3_AIM_CLEAR_SHARED);
}
static void test_clears(void) {
    wl3_aim_sender armed, idle;
    scenario = "clear sends";
    memset(&armed, 0, sizeof(armed));
    memset(&idle, 0, sizeof(idle));
    wl3_aim_pose_sent(&armed, ZONE_ID, LOW, 1);
    CHECK(!wl3_aim_clear_sends(&armed, WL3_AIM_CLEAR_SHARED, true));
    CHECK(wl3_aim_clear_sends(&armed, WL3_AIM_CLEAR_UNSELECT, false));
    CHECK(wl3_aim_clear_sends(&idle, WL3_AIM_CLEAR_UNSELECT, true));
    CHECK(wl3_aim_clear_sends(&idle, WL3_AIM_CLEAR_CANCEL, true));
    CHECK(!wl3_aim_clear_sends(&idle, WL3_AIM_CLEAR_CANCEL, false));
    CHECK(!wl3_aim_clear_sends(NULL, WL3_AIM_CLEAR_CANCEL, false));
    CHECK(wl3_aim_clear_sends(NULL, WL3_AIM_CLEAR_UNSELECT, true));

    scenario = "cancel fix: a re-arm in the cancel's frame puts the ready state back";
    {
        wl3_aim_cancel_mark mark = {true, 500u, LOW}, none = {false, 500u, LOW}, unposed = {true, 500u, 0};
        CHECK(wl3_aim_restore_state(&mark, 500u, LOW) == LOW);
        CHECK(wl3_aim_restore_state(&mark, 501u, LOW) == 0);
        CHECK(wl3_aim_restore_state(&mark, 500u, RIGHT) == 0);
        CHECK(wl3_aim_restore_state(&none, 500u, LOW) == 0);
        CHECK(wl3_aim_restore_state(&unposed, 500u, 0) == 0);
        CHECK(wl3_aim_restore_state(NULL, 500u, LOW) == 0);
    }
}

/* ---- the copies: applied only while settled, never while the copy acts ---- */
static void test_copy(void) {
    wl3_aim_copy c;
    wl3_aim_msg p1 = pose_msg(GUEST_A, 4021u, 1, LOW), p2 = pose_msg(GUEST_A, 4021u, 2, RIGHT), cl = clear_msg(GUEST_A, 4021u, 3);
    wl3_aim_copy_facts busy = {false, ZONE_ID, 10, 0}, idle = {true, ZONE_ID, 10, 0};
    wl3_aim_step s;
    scenario = "copy: a settled copy applies at its update";
    memset(&c, 0, sizeof(c));
    CHECK(wl3_aim_copy_step(&c, &idle, 0).verdict == WL3_AIM_STEP_NONE);
    CHECK(wl3_aim_on_arrival(&c, &p1, 0, 100) == WL3_AIM_ARRIVED);
    s = wl3_aim_copy_step(&c, &idle, 130);
    CHECK(s.verdict == WL3_AIM_STEP_APPLY && same_msg(&s.msg, &p1) && s.waited_ms == 30);
    CHECK(wl3_aim_copy_step(&c, &idle, 140).verdict == WL3_AIM_STEP_NONE);

    scenario = "copy: a busy copy keeps the newest and applies once settled";
    memset(&c, 0, sizeof(c));
    (void)wl3_aim_on_arrival(&c, &p1, 0, 100);
    CHECK(wl3_aim_copy_step(&c, &busy, 110).verdict == WL3_AIM_STEP_WAIT);
    CHECK(wl3_aim_on_arrival(&c, &p2, 0, 120) == WL3_AIM_ARRIVED_REPLACING);
    CHECK(wl3_aim_copy_step(&c, &busy, 130).verdict == WL3_AIM_STEP_WAIT);
    s = wl3_aim_copy_step(&c, &idle, 140);
    CHECK(s.verdict == WL3_AIM_STEP_APPLY && same_msg(&s.msg, &p2));

    scenario = "copy: an action started on the copy drops the waiting pose";
    memset(&c, 0, sizeof(c));
    (void)wl3_aim_on_arrival(&c, &p1, 0, 100);
    CHECK(wl3_aim_copy_step(&c, &busy, 110).verdict == WL3_AIM_STEP_WAIT);
    CHECK(wl3_aim_on_action(&c));
    CHECK(!wl3_aim_on_action(&c));
    CHECK(wl3_aim_copy_step(&c, &idle, 120).verdict == WL3_AIM_STEP_NONE);

    scenario = "copy: a waiting clear is dropped at an action too";
    memset(&c, 0, sizeof(c));
    (void)wl3_aim_on_arrival(&c, &cl, 0, 100);
    CHECK(wl3_aim_on_action(&c) && !c.pending);

    scenario = "copy: a clear drops the waiting pose and applies instead";
    memset(&c, 0, sizeof(c));
    (void)wl3_aim_on_arrival(&c, &p1, 0, 100);
    CHECK(wl3_aim_on_arrival(&c, &cl, 0, 110) == WL3_AIM_ARRIVED_CLEARING);
    s = wl3_aim_copy_step(&c, &idle, 120);
    CHECK(s.verdict == WL3_AIM_STEP_APPLY && s.msg.what == WL3_AIM_CLEAR);
    (void)wl3_aim_on_arrival(&c, &cl, 0, 130);
    CHECK(wl3_aim_on_arrival(&c, &p1, 0, 140) == WL3_AIM_ARRIVED_REPLACING);
    memset(&c, 0, sizeof(c));
    (void)wl3_aim_on_arrival(&c, &cl, 0, 150);
    CHECK(wl3_aim_on_arrival(&c, &cl, 0, 160) == WL3_AIM_ARRIVED_REPLACING);

    scenario = "copy: the fight's end, or another fight, drops it";
    memset(&c, 0, sizeof(c));
    (void)wl3_aim_on_arrival(&c, &p1, 0, 100);
    CHECK(wl3_aim_on_fight_end(&c));
    CHECK(wl3_aim_copy_step(&c, &idle, 120).verdict == WL3_AIM_STEP_NONE);
    (void)wl3_aim_on_arrival(&c, &p1, 0, 100);
    {
        wl3_aim_copy_facts other = {true, OTHER_ZONE_ID, 10, 0}, out = {true, 0, 10, 0};
        s = wl3_aim_copy_step(&c, &other, 120);
        CHECK(s.verdict == WL3_AIM_STEP_DROP && s.why == WL3_AIM_DROP_OTHER_FIGHT);
        (void)wl3_aim_on_arrival(&c, &p1, 0, 100);
        CHECK(wl3_aim_copy_step(&c, &out, 120).verdict == WL3_AIM_STEP_DROP);
        CHECK(wl3_aim_copy_step(&c, &idle, 130).verdict == WL3_AIM_STEP_NONE);
    }

    scenario = "copy: a counted RPC the copy runs after it took the message drops it, busy or settled";
    {
        wl3_aim_msg old = p1;
        old.count = 7;
        memset(&c, 0, sizeof(c));
        (void)wl3_aim_on_arrival(&c, &old, 7, 100);
        s = wl3_aim_copy_step(&c, &(wl3_aim_copy_facts){false, ZONE_ID, 10, 8}, 110);
        CHECK(s.verdict == WL3_AIM_STEP_DROP && s.why == WL3_AIM_DROP_BEHIND && !c.pending);
        (void)wl3_aim_on_arrival(&c, &old, 7, 120);
        s = wl3_aim_copy_step(&c, &(wl3_aim_copy_facts){true, ZONE_ID, 10, 8}, 130);
        CHECK(s.verdict == WL3_AIM_STEP_DROP && s.why == WL3_AIM_DROP_BEHIND);
        (void)wl3_aim_on_arrival(&c, &old, 8, 140);
        CHECK(wl3_aim_copy_step(&c, &(wl3_aim_copy_facts){true, ZONE_ID, 10, 8}, 150).verdict == WL3_AIM_STEP_APPLY);
        (void)wl3_aim_on_arrival(&c, &old, 8, 160);
        CHECK(wl3_aim_copy_step(&c, &(wl3_aim_copy_facts){true, ZONE_ID, 10, 7}, 170).verdict == WL3_AIM_STEP_APPLY);
        (void)wl3_aim_on_arrival(&c, &old, 0xFFFFFFFFu, 180);
        CHECK(wl3_aim_copy_step(&c, &(wl3_aim_copy_facts){true, ZONE_ID, 10, 0}, 190).why == WL3_AIM_DROP_BEHIND);
    }
    scenario = "copy: a count gap the arrival let through doesn't drop the message at the update";
    {
        wl3_aim_msg lagging = p1;
        lagging.count = 2;
        memset(&c, 0, sizeof(c));
        (void)wl3_aim_on_arrival(&c, &lagging, 9, 100);
        CHECK(wl3_aim_copy_step(&c, &(wl3_aim_copy_facts){false, ZONE_ID, 10, 9}, 110).verdict == WL3_AIM_STEP_WAIT);
        s = wl3_aim_copy_step(&c, &(wl3_aim_copy_facts){true, ZONE_ID, 11, 9}, 120);
        CHECK(s.verdict == WL3_AIM_STEP_APPLY && same_msg(&s.msg, &lagging));
        (void)wl3_aim_on_arrival(&c, &lagging, 9, 130);
        CHECK(wl3_aim_copy_step(&c, &(wl3_aim_copy_facts){true, ZONE_ID, 12, 10}, 140).why == WL3_AIM_DROP_BEHIND);
    }

    scenario = "copy: a pose waits WL3_AIM_HOLD_FRAMES frames after the copy's last clear (with none, from the first frame on), a clear doesn't";
    memset(&c, 0, sizeof(c));
    wl3_aim_on_local_clear(&c, 10);
    (void)wl3_aim_on_arrival(&c, &p1, 0, 100);
    for (uint32_t f = 10; f < 10 + HOLD; ++f) CHECK(wl3_aim_copy_step(&c, &(wl3_aim_copy_facts){true, ZONE_ID, f, 0}, 110).verdict == WL3_AIM_STEP_HOLD);
    CHECK(wl3_aim_copy_step(&c, &(wl3_aim_copy_facts){true, ZONE_ID, 10 + HOLD, 0}, 130).verdict == WL3_AIM_STEP_APPLY);
    wl3_aim_on_local_clear(&c, 20);
    (void)wl3_aim_on_arrival(&c, &cl, 0, 140);
    CHECK(wl3_aim_copy_step(&c, &(wl3_aim_copy_facts){true, ZONE_ID, 20, 0}, 150).verdict == WL3_AIM_STEP_APPLY);
    wl3_aim_on_local_clear(&c, 0xFFFFFFFFu);
    (void)wl3_aim_on_arrival(&c, &p1, 0, 160);
    CHECK(wl3_aim_copy_step(&c, &(wl3_aim_copy_facts){true, ZONE_ID, 0xFFFFFFFFu + HOLD - 1u, 0}, 170).verdict == WL3_AIM_STEP_HOLD);
    CHECK(wl3_aim_copy_step(&c, &(wl3_aim_copy_facts){true, ZONE_ID, 0xFFFFFFFFu + HOLD, 0}, 180).verdict == WL3_AIM_STEP_APPLY);
    memset(&c, 0, sizeof(c));
    (void)wl3_aim_on_arrival(&c, &p1, 0, 190);
    CHECK(wl3_aim_copy_step(&c, &(wl3_aim_copy_facts){true, ZONE_ID, 1u, 0}, 200).verdict == WL3_AIM_STEP_APPLY);

    scenario = "copy: a local clear keeps the waiting pose";
    memset(&c, 0, sizeof(c));
    (void)wl3_aim_on_arrival(&c, &p1, 0, 100);
    wl3_aim_on_local_clear(&c, 10);
    CHECK(c.pending);
    (void)at_frame;
}

static uint32_t rng = 12345u;
static uint32_t next(void) {
    rng = rng * 1664525u + 1013904223u;
    return rng >> 8;
}
static void test_copy_random(void) {
    unsigned applies = 0, waits = 0, behind = 0;
    scenario = "copy: random interleavings";
    for (unsigned run = 0; run < 2000; ++run) {
        wl3_aim_copy c;
        uint32_t seq = 0, newest = 0, cutoff = 0, frame = 50, count = 0, taken = 0;
        bool settled = true;
        memset(&c, 0, sizeof(c));
        for (unsigned step = 0; step < 40; ++step) {
            switch (next() % 8) {
            case 0:
            case 1: {
                wl3_aim_msg m = next() % 3 ? pose_msg(GUEST_A, 4021u, ++seq, LOW + (int)(next() % 3)) : clear_msg(GUEST_A, 4021u, ++seq);
                m.count = next() % 4 ? count : count - 1u - next() % 12u;
                (void)wl3_aim_on_arrival(&c, &m, count, step);
                newest = seq;
                taken = count;
                break;
            }
            case 2:
                (void)wl3_aim_on_action(&c);
                ++count;
                settled = false;
                cutoff = seq;
                break;
            case 3: settled = !settled; break;
            case 4:
                if (next() % 4 == 0) {
                    (void)wl3_aim_on_fight_end(&c);
                    cutoff = seq;
                }
                break;
            case 5: wl3_aim_on_local_clear(&c, frame); break;
            case 6:
                if (next() % 3 == 0) ++count;
                break;
            default: {
                wl3_aim_copy_facts f = {settled, ZONE_ID, frame, count};
                wl3_aim_step s = wl3_aim_copy_step(&c, &f, step);
                if (s.verdict == WL3_AIM_STEP_WAIT) ++waits;
                if (s.verdict == WL3_AIM_STEP_DROP && s.why == WL3_AIM_DROP_BEHIND) ++behind;
                if (s.verdict == WL3_AIM_STEP_APPLY) {
                    ++applies;
                    CHECK(settled);
                    CHECK(s.msg.seq == newest);
                    CHECK(s.msg.seq > cutoff);
                    CHECK(count == taken);
                    CHECK(s.msg.what == WL3_AIM_CLEAR || !c.cleared || frame - c.cleared_frame >= HOLD);
                }
                ++frame;
                break;
            }
            }
        }
    }
    CHECK(applies > 500 && waits > 1000 && behind > 100);
}

/* ---- the host's and the guests' checks ---- */
static void test_judges(void) {
    wl3_aim_seen seen;
    wl3_aim_character own_a = {true, GUEST_A, ZONE_ID, 0}, own_b = {true, GUEST_B, ZONE_ID, 0};
    wl3_aim_msg m = pose_msg(GUEST_A, 4021u, 10, LOW);
    scenario = "host judge";
    memset(&seen, 0, sizeof(seen));
    CHECK(wl3_aim_host_judge(&seen, -1, &own_a, &m) == WL3_AIM_NOT_PLAYER);
    CHECK(wl3_aim_host_judge(&seen, ENEMY, &own_a, &m) == WL3_AIM_NOT_PLAYER);
    CHECK(wl3_aim_host_judge(&seen, GUEST_B, &own_a, &m) == WL3_AIM_FORGED);
    CHECK(wl3_aim_host_judge(&seen, GUEST_A, &(wl3_aim_character){false, GUEST_A, ZONE_ID, 0}, &m) == WL3_AIM_NO_CHARACTER);
    CHECK(wl3_aim_host_judge(&seen, GUEST_A, NULL, &m) == WL3_AIM_NO_CHARACTER);
    CHECK(wl3_aim_host_judge(&seen, GUEST_A, &own_b, &m) == WL3_AIM_NOT_OWNERS);
    CHECK(wl3_aim_host_judge(&seen, GUEST_A, &(wl3_aim_character){true, GUEST_A, 0, 0}, &m) == WL3_AIM_NOT_IN_FIGHT);
    CHECK(wl3_aim_host_judge(&seen, GUEST_A, &(wl3_aim_character){true, GUEST_A, OTHER_ZONE_ID, 0}, &m) == WL3_AIM_NOT_IN_FIGHT);
    CHECK(wl3_aim_host_judge(&seen, GUEST_A, &(wl3_aim_character){true, GUEST_A, ZONE_ID, 1, true, 0}, &m) == WL3_AIM_BEHIND);
    CHECK(wl3_aim_host_judge(&seen, GUEST_A, &(wl3_aim_character){true, GUEST_A, ZONE_ID, 1, true, WL3_MS_IN_FLIGHT_MS - 1u}, &m) == WL3_AIM_BEHIND);
    CHECK(wl3_aim_host_judge(&seen, GUEST_A, &(wl3_aim_character){true, GUEST_A, ZONE_ID, 1, true, WL3_MS_IN_FLIGHT_MS}, &m) == WL3_AIM_ACCEPT);
    CHECK(wl3_aim_host_judge(&seen, GUEST_A, &(wl3_aim_character){true, GUEST_A, ZONE_ID, 30, false, 0}, &m) == WL3_AIM_ACCEPT);
    CHECK(wl3_aim_host_judge(&seen, GUEST_A, &own_a, &m) == WL3_AIM_ACCEPT);
    wl3_aim_record(&seen, &m);
    CHECK(wl3_aim_host_judge(&seen, GUEST_A, &own_a, &m) == WL3_AIM_STALE);
    m.seq = 9;
    CHECK(wl3_aim_host_judge(&seen, GUEST_A, &own_a, &m) == WL3_AIM_STALE);
    m.seq = 11;
    CHECK(wl3_aim_host_judge(&seen, GUEST_A, &own_a, &m) == WL3_AIM_ACCEPT);
    m.count = 3;
    CHECK(wl3_aim_host_judge(&seen, GUEST_A, &(wl3_aim_character){true, GUEST_A, ZONE_ID, 2, true, 0}, &m) == WL3_AIM_ACCEPT);
    m.count = 0;
    {
        wl3_aim_msg other = pose_msg(GUEST_A, 4021u, 3, LOW);
        wl3_aim_msg b = pose_msg(GUEST_B, 5021u, 3, LOW);
        other.zone_id = OTHER_ZONE_ID;
        CHECK(wl3_aim_host_judge(&seen, GUEST_A, &(wl3_aim_character){true, GUEST_A, OTHER_ZONE_ID, 0}, &other) == WL3_AIM_ACCEPT);
        CHECK(wl3_aim_host_judge(&seen, GUEST_B, &own_b, &b) == WL3_AIM_ACCEPT);
    }
    scenario = "host judge: a counter that wraps or restarts higher reads newer";
    seen.zone_id[1] = ZONE_ID;
    seen.seq[1] = 0xFFFFFFF0u;
    m.seq = 5;
    CHECK(wl3_aim_host_judge(&seen, GUEST_A, &own_a, &m) == WL3_AIM_ACCEPT);
    seen.seq[1] = 1000u;
    m.seq = 1000u + 3600000u;
    CHECK(wl3_aim_host_judge(&seen, GUEST_A, &own_a, &m) == WL3_AIM_ACCEPT);

    scenario = "peer judge";
    memset(&seen, 0, sizeof(seen));
    m = pose_msg(GUEST_A, 4021u, 10, LOW);
    CHECK(wl3_aim_peer_judge(&seen, GUEST_A, &own_a, &m) == WL3_AIM_OWN);
    CHECK(wl3_aim_peer_judge(&seen, GUEST_B, &own_b, &m) == WL3_AIM_NOT_OWNERS);
    CHECK(wl3_aim_peer_judge(&seen, GUEST_B, &(wl3_aim_character){true, GUEST_A, OTHER_ZONE_ID, 0}, &m) == WL3_AIM_NOT_IN_FIGHT);
    CHECK(wl3_aim_peer_judge(&seen, GUEST_B, &(wl3_aim_character){true, GUEST_A, ZONE_ID, 4, true, WL3_MS_IN_FLIGHT_MS - 1u}, &m) == WL3_AIM_BEHIND);
    CHECK(wl3_aim_peer_judge(&seen, GUEST_B, &(wl3_aim_character){true, GUEST_A, ZONE_ID, 4, true, WL3_MS_IN_FLIGHT_MS}, &m) == WL3_AIM_ACCEPT);
    CHECK(wl3_aim_peer_judge(&seen, GUEST_B, &own_a, &m) == WL3_AIM_ACCEPT);
    wl3_aim_record(&seen, &m);
    CHECK(wl3_aim_peer_judge(&seen, GUEST_B, &own_a, &m) == WL3_AIM_STALE);

    scenario = "routes";
    CHECK(wl3_aim_route_for(false, GUEST_A, GUEST_A) == WL3_AIM_TO_HOST);
    CHECK(wl3_aim_route_for(true, HOST, HOST) == WL3_AIM_TO_ALL_GUESTS);
    CHECK(wl3_aim_route_for(true, GUEST_B, HOST) == WL3_AIM_TO_OTHER_GUESTS);
    for (int v = 0; v < WL3_AIM_VERDICTS; ++v) CHECK(strcmp(wl3_aim_verdict_name((wl3_aim_verdict)v), "?") != 0);
    for (int v = 0; v < WL3_AIM_DROPS; ++v) CHECK(strcmp(wl3_aim_drop_name((wl3_aim_drop)v), "?") != 0);
    for (int v = 0; v < WL3_AIM_REFUSALS; ++v) CHECK(strcmp(wl3_aim_refusal_name((wl3_aim_refusal)v), "?") != 0);
}

static void test_stats(void) {
    wl3_aim_stats_book b;
    wl3_aim_stats flushed, ended, *s, *t;
    uint64_t now = 1000;
    memset(&b, 0, sizeof(b));
    scenario = "stats: two fights at once keep a record each";
    CHECK(wl3_aim_stats_for(&b, 0, now, &flushed) == NULL && flushed.zone_id == 0);
    s = wl3_aim_stats_for(&b, ZONE_ID, now, &flushed);
    CHECK(s && s->zone_id == ZONE_ID && flushed.zone_id == 0 && !wl3_aim_stats_any(s));
    ++s->poses_sent;
    CHECK(wl3_aim_stats_any(s));
    t = wl3_aim_stats_for(&b, OTHER_ZONE_ID, now + 1, &flushed);
    CHECK(t && t != s && flushed.zone_id == 0);
    ++t->received;
    CHECK(wl3_aim_stats_for(&b, ZONE_ID, now + 2, &flushed) == s && s->poses_sent == 1 && flushed.zone_id == 0);

    scenario = "stats: a fight's end hands its counts out once; its late events are counted, then a later fight starts afresh";
    CHECK(wl3_aim_stats_end(&b, ZONE_ID, now + 3, &ended) && ended.zone_id == ZONE_ID && ended.poses_sent == 1);
    CHECK(!wl3_aim_stats_end(&b, ZONE_ID, now + 4, &ended) && ended.zone_id == 0);
    CHECK(wl3_aim_stats_for(&b, ZONE_ID, now + 5, &flushed) == NULL && flushed.zone_id == 0);
    CHECK(wl3_aim_stats_for(&b, ZONE_ID, now + 3 + WL3_AIM_LATE_MS - 1, &flushed) == NULL);
    s = wl3_aim_stats_for(&b, ZONE_ID, now + 3 + WL3_AIM_LATE_MS, &flushed);
    CHECK(flushed.zone_id == ZONE_ID && flushed.written && flushed.late == 2 && !wl3_aim_stats_any(&flushed));
    CHECK(s && !s->written && !wl3_aim_stats_any(s) && s->late == 0);
    CHECK(!wl3_aim_stats_end(&b, 0, now, &ended) && !wl3_aim_stats_end(&b, 999u, now, &ended));

    scenario = "stats: with every slot taken, the fight seen least recently is moved out";
    memset(&b, 0, sizeof(b));
    for (uint32_t z = 1; z <= WL3_AIM_FIGHTS; ++z) ++wl3_aim_stats_for(&b, z, now + z, &flushed)->poses_sent;
    (void)wl3_aim_stats_for(&b, 1u, now + 10, &flushed);
    s = wl3_aim_stats_for(&b, 100u, now + 11, &flushed);
    CHECK(s && s->zone_id == 100u && flushed.zone_id == 2u && flushed.poses_sent == 1);
}

/* ---- the three peers ---- */
static void test_peers(void) {
    net n;
    scenario = "peers: guest A's aim reaches the host's and guest B's copies, once";
    net_init(&n);
    for (int f = 0; f < 30; ++f) {
        CHECK(prearm(&n, GUEST_A, LOW) == (f == 0));
        tick(&n, GUEST_A);
    }
    CHECK(n.messages == 1 && n.relays == 1);
    CHECK(copy_on(&n, HOST, GUEST_A)->pose == LOW && copy_on(&n, HOST, GUEST_A)->applies == 1);
    CHECK(copy_on(&n, GUEST_B, GUEST_A)->pose == LOW && copy_on(&n, GUEST_B, GUEST_A)->applies == 1);

    scenario = "peers: the host's aim goes to both guests";
    for (int f = 0; f < 3; ++f) {
        (void)prearm(&n, HOST, RIGHT);
        tick(&n, HOST);
    }
    CHECK(copy_on(&n, GUEST_A, HOST)->pose == RIGHT && copy_on(&n, GUEST_B, HOST)->pose == RIGHT);

    scenario = "peers: guest A's cancel clears it on the other copies, and a new aim starts again";
    own_clear(&n, GUEST_A, WL3_AIM_CLEAR_CANCEL);
    tick(&n, GUEST_A);
    CHECK(copy_on(&n, HOST, GUEST_A)->pose == 0 && copy_on(&n, GUEST_B, GUEST_A)->pose == 0);
    CHECK(prearm(&n, GUEST_A, LOW));
    for (uint32_t f = 1; f < HOLD; ++f) {
        tick(&n, GUEST_A);
        CHECK(copy_on(&n, HOST, GUEST_A)->pose == 0);
    }
    tick(&n, GUEST_A);
    CHECK(copy_on(&n, HOST, GUEST_A)->pose == LOW && copy_on(&n, GUEST_B, GUEST_A)->pose == LOW);

    scenario = "peers: a clear shared by every copy sends nothing, and the next aim starts again";
    {
        unsigned before = n.messages;
        own_clear(&n, GUEST_A, WL3_AIM_CLEAR_SHARED);
        CHECK(n.messages == before);
        CHECK(prearm(&n, GUEST_A, LOW));
    }

    scenario = "peers: a pose reaches only its own character's copies";
    net_init(&n);
    copy_on(&n, HOST, GUEST_B)->settled = false;
    copy_on(&n, GUEST_A, GUEST_B)->settled = false;
    (void)prearm(&n, GUEST_A, LOW);
    for (int f = 0; f < 5; ++f) {
        tick(&n, GUEST_A);
        tick(&n, GUEST_B);
    }
    CHECK(copy_on(&n, HOST, GUEST_A)->pose == LOW && copy_on(&n, HOST, GUEST_B)->applies == 0 && copy_on(&n, GUEST_A, GUEST_B)->applies == 0);
    CHECK(!copy_on(&n, HOST, GUEST_B)->waiting.pending && !copy_on(&n, GUEST_A, GUEST_B)->waiting.pending);

    scenario = "peers: a copy still running the aimer's last attack applies the pose once it settles";
    net_init(&n);
    copy_on(&n, HOST, GUEST_A)->settled = false;
    (void)prearm(&n, GUEST_A, LOW);
    for (int f = 0; f < 5; ++f) tick(&n, GUEST_A);
    CHECK(copy_on(&n, HOST, GUEST_A)->applies == 0 && copy_on(&n, GUEST_B, GUEST_A)->applies == 1);
    copy_on(&n, HOST, GUEST_A)->settled = true;
    tick(&n, GUEST_A);
    CHECK(copy_on(&n, HOST, GUEST_A)->applies == 1 && !copy_on(&n, HOST, GUEST_A)->applied_while_busy);

    scenario = "peers: the aimer's attack starts on a copy whose pose still waited: dropped, never applied";
    net_init(&n);
    copy_on(&n, HOST, GUEST_A)->settled = false;
    (void)prearm(&n, GUEST_A, LOW);
    tick(&n, GUEST_A);
    CHECK(wl3_aim_on_action(&copy_on(&n, HOST, GUEST_A)->waiting));
    for (int f = 0; f < 5; ++f) tick(&n, GUEST_A);
    copy_on(&n, HOST, GUEST_A)->settled = true;
    tick(&n, GUEST_A);
    CHECK(copy_on(&n, HOST, GUEST_A)->applies == 0);

    scenario = "peers: a pose or clear that reaches a copy after the attack's RPC there is dropped";
    {
        wl3_aim_msg pose, clear;
        net_init(&n);
        pose = own_msg(&n, GUEST_A, WL3_AIM_POSE, LOW);
        clear = own_msg(&n, GUEST_A, WL3_AIM_CLEAR, 0);
        counted_rpc(&n, GUEST_A, HOST);
        counted_rpc(&n, GUEST_A, GUEST_B);
        deliver(&n, GUEST_A, &pose);
        CHECK(n.last_verdict == WL3_AIM_BEHIND && n.relays == 0 && !copy_on(&n, HOST, GUEST_A)->waiting.pending);
        deliver(&n, GUEST_A, &clear);
        CHECK(n.last_verdict == WL3_AIM_BEHIND && !copy_on(&n, HOST, GUEST_A)->waiting.pending);
        counted_rpc(&n, GUEST_A, GUEST_A);
        pose = own_msg(&n, GUEST_A, WL3_AIM_POSE, LOW);
        deliver(&n, GUEST_A, &pose);
        CHECK(n.last_verdict == WL3_AIM_ACCEPT && copy_on(&n, HOST, GUEST_A)->waiting.pending && copy_on(&n, GUEST_B, GUEST_A)->waiting.pending);
    }

    scenario = "peers: a message accepted before the copy ran a later command is dropped at its next update";
    {
        wl3_aim_msg clear;
        net_init(&n);
        copy_on(&n, HOST, GUEST_A)->settled = false;
        clear = own_msg(&n, GUEST_A, WL3_AIM_CLEAR, 0);
        deliver(&n, GUEST_A, &clear);
        CHECK(copy_on(&n, HOST, GUEST_A)->waiting.pending);
        counted_rpc(&n, GUEST_A, HOST);
        copy_on(&n, HOST, GUEST_A)->settled = true;
        tick(&n, GUEST_A);
        CHECK(copy_on(&n, HOST, GUEST_A)->applies == 0 && !copy_on(&n, HOST, GUEST_A)->waiting.pending);
    }

    scenario = "peers: guest A missed RPCs the host and guest B ran (a rejoin): its pose and clear still reach both copies";
    net_init(&n);
    for (int k = 0; k < 3; ++k) {
        counted_rpc(&n, GUEST_A, HOST);
        counted_rpc(&n, GUEST_A, GUEST_B);
    }
    n.now += WL3_MS_IN_FLIGHT_MS;
    CHECK(prearm(&n, GUEST_A, LOW) && n.last_verdict == WL3_AIM_ACCEPT && n.relays == 1);
    tick(&n, GUEST_A);
    CHECK(copy_on(&n, HOST, GUEST_A)->pose == LOW && copy_on(&n, GUEST_B, GUEST_A)->pose == LOW);
    own_clear(&n, GUEST_A, WL3_AIM_CLEAR_CANCEL);
    tick(&n, GUEST_A);
    CHECK(n.last_verdict == WL3_AIM_ACCEPT && copy_on(&n, HOST, GUEST_A)->pose == 0 && copy_on(&n, GUEST_B, GUEST_A)->pose == 0);

    scenario = "peers: a lagging guest's waiting pose is still dropped by a command the copies run after taking it";
    copy_on(&n, HOST, GUEST_A)->settled = false;
    copy_on(&n, GUEST_B, GUEST_A)->settled = false;
    CHECK(prearm(&n, GUEST_A, LOW) && copy_on(&n, HOST, GUEST_A)->waiting.pending && copy_on(&n, GUEST_B, GUEST_A)->waiting.pending);
    counted_rpc(&n, GUEST_A, HOST);
    counted_rpc(&n, GUEST_A, GUEST_B);
    tick(&n, GUEST_A);
    CHECK(!copy_on(&n, HOST, GUEST_A)->waiting.pending && !copy_on(&n, GUEST_B, GUEST_A)->waiting.pending);
    CHECK(copy_on(&n, HOST, GUEST_A)->applies == 2 && copy_on(&n, GUEST_B, GUEST_A)->applies == 2);

    scenario = "peers: a lead of more than WL3_MS_RECENT RPCs that just ran reads as a gap";
    net_init(&n);
    for (unsigned k = 0; k <= WL3_MS_RECENT; ++k) counted_rpc(&n, GUEST_A, HOST);
    {
        wl3_aim_msg pose = own_msg(&n, GUEST_A, WL3_AIM_POSE, LOW);
        deliver(&n, GUEST_A, &pose);
        CHECK(n.last_verdict == WL3_AIM_ACCEPT && copy_on(&n, HOST, GUEST_A)->waiting.pending);
    }

    scenario = "peers: a copy outside the aimer's fight refuses the message";
    net_init(&n);
    copy_on(&n, GUEST_B, GUEST_A)->zone_id = OTHER_ZONE_ID;
    (void)prearm(&n, GUEST_A, LOW);
    tick(&n, GUEST_A);
    CHECK(copy_on(&n, HOST, GUEST_A)->applies == 1 && copy_on(&n, GUEST_B, GUEST_A)->applies == 0);
    copy_on(&n, HOST, GUEST_A)->zone_id = OTHER_ZONE_ID;
    own_clear(&n, GUEST_A, WL3_AIM_CLEAR_UNSELECT);
    CHECK(n.last_verdict == WL3_AIM_NOT_IN_FIGHT);
    CHECK(n.relays == 1);
}

int main(void) {
    setvbuf(stdout, NULL, _IONBF, 0);
    test_wire();
    test_sender();
    test_callers();
    test_clears();
    test_copy();
    test_copy_random();
    test_judges();
    test_stats();
    test_peers();
    if (failures) {
        printf("combat_aim_pose tests: %d failures of %d checks\n", failures, checks);
        return 1;
    }
    printf("PASS combat_aim_pose (%d checks): wire layout, count and refusals, the sender's start/change/gap rule and its held change, "
           "the caller table and the cancel fix's attack sites and attack-mode exit, the clear kinds, the copies' settled/waiting/dropped "
           "rule under random interleavings, the host's and guests' checks and routes, the per-fight book, three peers\n",
           checks);
    return 0;
}
