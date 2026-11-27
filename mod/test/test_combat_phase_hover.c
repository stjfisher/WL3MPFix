/* combat_phase_hover: the rules for other players' hovered squares in a shared phase (combat_phase_hover_logic.c), run
 * through a model of the three peers that applies them as combat_phase_hover.c does: each peer routes its own square,
 * the host judges and relays, every other peer judges and applies, and each view change hides. */
#include "../src/features/combat_phase_hover_logic.h"
#include <math.h>
#include <stdio.h>
#include <string.h>

static int failures, checks;
static const char *scenario;
#define CHECK(expr) do { ++checks; if (!(expr)) { printf("FAIL combat_phase_hover %s: %s (line %d)\n", scenario, #expr, __LINE__); ++failures; } } while (0)

enum { HOST = 0, GUEST_A = 1, GUEST_B = 232, ENEMY = 4 };
static const int players[3] = {HOST, GUEST_A, GUEST_B};
#define ZONE ((uintptr_t)0x5000)
#define OTHER_ZONE ((uintptr_t)0x6000)
#define ZONE_ID 41u
#define OTHER_ZONE_ID 77u
static uint64_t now_ms = 1000;

/* One peer: its view of the fight's phase (it can lag the host's), the host's relay record, its copies and the square
 * each copy last showed. */
typedef struct {
    int local;
    wl3_phase view;
    bool knows;
    wl3_hover_seen seen;
    wl3_hover_copies copies;
    wl3_hover_square drawn[3];
    uint32_t seq;
    wl3_hover_verdict last;
} peer;
typedef struct { peer p[3]; unsigned messages; } net;
static peer *at(net *n, int faction) { return &n->p[wl3_phase_slot(faction)]; }

static void net_init(net *n, unsigned members, int leader) {
    memset(n, 0, sizeof(*n));
    for (int i = 0; i < 3; ++i) {
        n->p[i].local = players[i];
        n->p[i].view = wl3_phase_begin(7, 2, leader, members, 0, false);
        n->p[i].knows = true;
    }
}
static const wl3_phase *view_of(const peer *p) { return p->knows ? &p->view : NULL; }
static void peer_apply(peer *p, uintptr_t zone, const wl3_hover_square *s) {
    int slot = wl3_phase_slot(s->owner);
    if (wl3_hover_apply(&p->copies, zone, s, now_ms) != WL3_HOVER_PART_NONE) p->drawn[slot] = *s;
}
static void deliver_show(net *n, peer *to, const wl3_hover_square *s) {
    ++n->messages;
    to->last = wl3_hover_peer_judge(&to->seen, view_of(to), to->local, s);
    if (to->last != WL3_HOVER_ACCEPT) return;
    peer_apply(to, ZONE, s);
    wl3_hover_record(&to->seen, s);
}
/* combat_phase_hover.c's relay: judge, then the show to every guest but the sender, and the host's own copy. */
static wl3_hover_verdict host_relay(net *n, int sender, const wl3_hover_square *s) {
    peer *host = at(n, HOST);
    wl3_hover_verdict v = wl3_hover_host_judge(&host->seen, view_of(host), sender, s);
    host->last = v;
    if (v != WL3_HOVER_ACCEPT) return v;
    for (int i = 1; i < 3; ++i)
        if (players[i] != sender) deliver_show(n, &n->p[i], s);
    if (s->owner != HOST) peer_apply(host, ZONE, s);
    wl3_hover_record(&host->seen, s);
    return v;
}
static wl3_hover_square square_of(peer *p, float x, bool shown, int shape) {
    wl3_hover_square s;
    memset(&s, 0, sizeof(s));
    s.zone_id = ZONE_ID;
    s.phase = p->view.id;
    s.seq = ++p->seq;
    s.owner = p->local;
    s.shape = shape;
    s.shown = shown;
    s.pos[0] = x;
    s.pos[1] = 0.5f;
    s.pos[2] = -x;
    return s;
}
/* The pending square at SendPending: routed by the sender's own view, then (SEND) to the host. */
static wl3_hover_route hover(net *n, int faction, float x, bool shown) {
    peer *p = at(n, faction);
    wl3_hover_route route = wl3_hover_route_for(view_of(p), p->local);
    wl3_hover_square s;
    if (route != WL3_HOVER_ROUTE_SEND) return route;
    s = square_of(p, x, shown, WL3_HOVER_SHAPE_ONE);
    if (faction != HOST) ++n->messages;
    host_relay(n, faction, &s);
    return route;
}
/* The host's phase message reaches every peer, then each peer's view change hides. */
static void phase_changes(net *n, const wl3_phase *now) {
    for (int i = 0; i < 3; ++i) {
        n->p[i].view = *now;
        wl3_hover_view_hides(&n->p[i].copies, ZONE, now);
    }
}
static void end_member(net *n, int faction) {
    wl3_phase now = at(n, HOST)->view;
    CHECK(wl3_phase_mark_ended(&now, faction, WL3_PHASE_BY_COMMAND));
    phase_changes(n, &now);
}
static bool sees(net *n, int viewer, int owner) { return at(n, viewer)->copies.shown[wl3_phase_slot(owner)]; }
static float seen_at(net *n, int viewer, int owner) { return at(n, viewer)->drawn[wl3_phase_slot(owner)].pos[0]; }
static unsigned seen_by(net *n, int viewer) {
    unsigned mask = 0;
    for (int i = 0; i < 3; ++i)
        if (sees(n, viewer, players[i])) mask |= 1u << i;
    return mask;
}
#define BITS(a, b) (wl3_phase_bit(a) | wl3_phase_bit(b))

static void everyone_acting(void) {
    net n;
    scenario = "three members acting: each peer shows the other two, each at its owner's square";
    net_init(&n, 7, HOST);
    CHECK(hover(&n, HOST, 1.0f, true) == WL3_HOVER_ROUTE_SEND);
    CHECK(hover(&n, GUEST_A, 2.0f, true) == WL3_HOVER_ROUTE_SEND);
    CHECK(hover(&n, GUEST_B, 3.0f, true) == WL3_HOVER_ROUTE_SEND);
    CHECK(seen_by(&n, HOST) == BITS(GUEST_A, GUEST_B) && seen_by(&n, GUEST_A) == BITS(HOST, GUEST_B) && seen_by(&n, GUEST_B) == BITS(HOST, GUEST_A));
    CHECK(seen_at(&n, HOST, GUEST_A) == 2.0f && seen_at(&n, GUEST_B, GUEST_A) == 2.0f && seen_at(&n, GUEST_A, GUEST_B) == 3.0f &&
          seen_at(&n, GUEST_B, HOST) == 1.0f);
    scenario = "three members acting: a move shows at the new square, a hide hides only that owner";
    hover(&n, GUEST_A, 5.0f, true);
    CHECK(seen_at(&n, HOST, GUEST_A) == 5.0f && seen_at(&n, GUEST_B, GUEST_A) == 5.0f);
    hover(&n, GUEST_A, 5.0f, false);
    CHECK(seen_by(&n, HOST) == wl3_phase_bit(GUEST_B) && seen_by(&n, GUEST_B) == wl3_phase_bit(HOST) &&
          seen_by(&n, GUEST_A) == BITS(HOST, GUEST_B));
    scenario = "three members acting: the host's square goes to both guests, a guest's to the host and the other guest only";
    n.messages = 0;
    hover(&n, HOST, 6.0f, true);
    CHECK(n.messages == 2);
    n.messages = 0;
    hover(&n, GUEST_B, 6.0f, true);
    CHECK(n.messages == 2 && seen_at(&n, GUEST_A, GUEST_B) == 6.0f && seen_at(&n, HOST, GUEST_B) == 6.0f);
}

static void ending(void) {
    net n;
    scenario = "a member ends: its square hides on every peer, and it sees both others' squares";
    net_init(&n, 7, HOST);
    hover(&n, HOST, 1.0f, true);
    hover(&n, GUEST_A, 2.0f, true);
    hover(&n, GUEST_B, 3.0f, true);
    end_member(&n, GUEST_B);
    CHECK(!sees(&n, HOST, GUEST_B) && !sees(&n, GUEST_A, GUEST_B));
    CHECK(seen_by(&n, GUEST_B) == BITS(HOST, GUEST_A));
    scenario = "a member that has ended drops its own squares, hides included";
    CHECK(hover(&n, GUEST_B, 4.0f, true) == WL3_HOVER_ROUTE_DROP && hover(&n, GUEST_B, 4.0f, false) == WL3_HOVER_ROUTE_DROP);
    CHECK(!sees(&n, HOST, GUEST_B) && !sees(&n, GUEST_A, GUEST_B));
    scenario = "a member that has ended still sees the others move";
    hover(&n, GUEST_A, 8.0f, true);
    CHECK(seen_at(&n, GUEST_B, GUEST_A) == 8.0f && sees(&n, GUEST_B, GUEST_A));
    scenario = "the last two end: nothing left on any screen";
    end_member(&n, GUEST_A);
    end_member(&n, HOST);
    for (int i = 0; i < 3; ++i) CHECK(seen_by(&n, players[i]) == 0);
}

static void late_square(void) {
    net n;
    wl3_hover_square s;
    scenario = "a show the host gets after the member's End Turn is refused there and reaches nobody";
    net_init(&n, 7, HOST);
    hover(&n, GUEST_A, 2.0f, true);
    at(&n, HOST)->view.ended |= wl3_phase_bit(GUEST_A); /* the host has A ended; A's own view doesn't yet */
    CHECK(hover(&n, GUEST_A, 9.0f, true) == WL3_HOVER_ROUTE_SEND && at(&n, HOST)->last == WL3_HOVER_NOT_ACTING);
    CHECK(seen_at(&n, GUEST_B, GUEST_A) == 2.0f && seen_at(&n, HOST, GUEST_A) == 2.0f);
    phase_changes(&n, &at(&n, HOST)->view);
    CHECK(!sees(&n, GUEST_B, GUEST_A) && !sees(&n, HOST, GUEST_A));

    scenario = "a relayed show older than one already applied doesn't bring a hidden square back";
    net_init(&n, 7, HOST);
    s = square_of(at(&n, GUEST_A), 2.0f, true, WL3_HOVER_SHAPE_ONE);
    hover(&n, GUEST_A, 3.0f, true);
    hover(&n, GUEST_A, 3.0f, false);
    deliver_show(&n, at(&n, GUEST_B), &s);
    CHECK(at(&n, GUEST_B)->last == WL3_HOVER_STALE && !sees(&n, GUEST_B, GUEST_A));
    scenario = "a repeat of the last square is stale too";
    hover(&n, GUEST_A, 4.0f, true);
    s = at(&n, GUEST_B)->drawn[wl3_phase_slot(GUEST_A)];
    deliver_show(&n, at(&n, GUEST_B), &s);
    CHECK(at(&n, GUEST_B)->last == WL3_HOVER_STALE);
    s.seq = 0;
    CHECK(wl3_hover_host_judge(&at(&n, HOST)->seen, &at(&n, HOST)->view, GUEST_A, &s) == WL3_HOVER_STALE);
    scenario = "judging records nothing: a square only judged can be judged again, a recorded one is stale";
    s = square_of(at(&n, GUEST_A), 4.5f, true, WL3_HOVER_SHAPE_ONE);
    CHECK(wl3_hover_host_judge(&at(&n, HOST)->seen, &at(&n, HOST)->view, GUEST_A, &s) == WL3_HOVER_ACCEPT &&
          wl3_hover_host_judge(&at(&n, HOST)->seen, &at(&n, HOST)->view, GUEST_A, &s) == WL3_HOVER_ACCEPT &&
          wl3_hover_peer_judge(&at(&n, GUEST_B)->seen, &at(&n, GUEST_B)->view, GUEST_B, &s) == WL3_HOVER_ACCEPT);
    wl3_hover_record(&at(&n, HOST)->seen, &s);
    CHECK(wl3_hover_host_judge(&at(&n, HOST)->seen, &at(&n, HOST)->view, GUEST_A, &s) == WL3_HOVER_STALE &&
          wl3_hover_peer_judge(&at(&n, GUEST_B)->seen, &at(&n, GUEST_B)->view, GUEST_B, &s) == WL3_HOVER_ACCEPT);

    scenario = "a square from the previous phase is refused; the next phase starts its owners afresh";
    s = square_of(at(&n, GUEST_A), 5.0f, true, WL3_HOVER_SHAPE_ONE);
    {
        wl3_phase next = wl3_phase_begin(8, 3, HOST, 7, 0, false);
        phase_changes(&n, &next);
    }
    CHECK(seen_by(&n, HOST) == 0 && seen_by(&n, GUEST_B) == 0);
    CHECK(host_relay(&n, GUEST_A, &s) == WL3_HOVER_OTHER_PHASE);
    s.phase = 8;
    s.seq = 1;
    CHECK(host_relay(&n, GUEST_A, &s) == WL3_HOVER_ACCEPT && sees(&n, GUEST_B, GUEST_A) && seen_at(&n, GUEST_B, GUEST_A) == 5.0f);
}

static void stages(void) {
    net n;
    wl3_phase now;
    wl3_hover_square s;
    scenario = "the ally stage: members drop their squares, the host refuses one, every copy hides";
    net_init(&n, 7, HOST);
    hover(&n, GUEST_A, 2.0f, true);
    now = wl3_phase_begin(7, 2, HOST, 7, 0, true);
    phase_changes(&n, &now);
    CHECK(seen_by(&n, HOST) == 0 && seen_by(&n, GUEST_B) == 0);
    CHECK(hover(&n, GUEST_A, 3.0f, true) == WL3_HOVER_ROUTE_DROP && hover(&n, HOST, 3.0f, true) == WL3_HOVER_ROUTE_DROP);
    s = square_of(at(&n, GUEST_A), 3.0f, true, WL3_HOVER_SHAPE_ONE);
    CHECK(host_relay(&n, GUEST_A, &s) == WL3_HOVER_NOT_ACTING);
    scenario = "the ally stage ends: the players' squares show again";
    now.stage = WL3_PHASE_PLAYERS;
    phase_changes(&n, &now);
    hover(&n, GUEST_A, 4.0f, true);
    CHECK(sees(&n, GUEST_B, GUEST_A) && seen_at(&n, GUEST_B, GUEST_A) == 4.0f);

    scenario = "the phase ends: every copy hides, and the squares go back to the base event";
    hover(&n, HOST, 1.0f, true);
    now.stage = WL3_PHASE_OFF;
    phase_changes(&n, &now);
    for (int i = 0; i < 3; ++i) CHECK(seen_by(&n, players[i]) == 0);
    CHECK(hover(&n, GUEST_A, 2.0f, true) == WL3_HOVER_ROUTE_BASE);
    s.phase = 7;
    s.seq = 99;
    CHECK(host_relay(&n, GUEST_A, &s) == WL3_HOVER_NO_PHASE);
    scenario = "no phase known: the base event; nothing is accepted";
    CHECK(wl3_hover_route_for(NULL, HOST) == WL3_HOVER_ROUTE_BASE);
    CHECK(wl3_hover_peer_judge(&at(&n, GUEST_B)->seen, NULL, GUEST_B, &s) == WL3_HOVER_NO_PHASE);
}

static void outsiders(void) {
    net n;
    wl3_hover_square s;
    scenario = "a player outside the phase (no member, or in another fight) uses the base event and sees the members' squares";
    net_init(&n, BITS(HOST, GUEST_A), HOST);
    CHECK(hover(&n, GUEST_B, 3.0f, true) == WL3_HOVER_ROUTE_BASE);
    hover(&n, HOST, 1.0f, true);
    hover(&n, GUEST_A, 2.0f, true);
    CHECK(seen_by(&n, GUEST_B) == BITS(HOST, GUEST_A));
    CHECK(seen_by(&n, HOST) == wl3_phase_bit(GUEST_A) && seen_by(&n, GUEST_A) == wl3_phase_bit(HOST));
    scenario = "a non-member's square is refused, also when it claims a member's ownership";
    s = square_of(at(&n, GUEST_B), 3.0f, true, WL3_HOVER_SHAPE_ONE);
    CHECK(host_relay(&n, GUEST_B, &s) == WL3_HOVER_NOT_ACTING);
    s.owner = GUEST_A;
    CHECK(host_relay(&n, GUEST_B, &s) == WL3_HOVER_FORGED);
    scenario = "an unassigned sender is refused";
    CHECK(host_relay(&n, -1, &s) == WL3_HOVER_NOT_PLAYER && host_relay(&n, ENEMY, &s) == WL3_HOVER_NOT_PLAYER);
    scenario = "a peer refuses its own square";
    s = square_of(at(&n, GUEST_A), 2.0f, true, WL3_HOVER_SHAPE_ONE);
    CHECK(wl3_hover_peer_judge(&at(&n, GUEST_A)->seen, &at(&n, GUEST_A)->view, GUEST_A, &s) == WL3_HOVER_OWN);
}

static void shapes(void) {
    net n;
    wl3_hover_square s;
    wl3_hover_copies c;
    scenario = "shapes: one tile and 5x5 show their own part, 3x3 and 3x5 keep the last one";
    CHECK(wl3_hover_part_for(WL3_HOVER_SHAPE_ONE) == WL3_HOVER_PART_ONE && wl3_hover_part_for(WL3_HOVER_SHAPE_FIVE) == WL3_HOVER_PART_FIVE);
    CHECK(wl3_hover_part_for(WL3_HOVER_SHAPE_THREE) == WL3_HOVER_PART_KEEP && wl3_hover_part_for(WL3_HOVER_SHAPE_THREE_BY_FIVE) == WL3_HOVER_PART_KEEP &&
          wl3_hover_part_for(-1) == WL3_HOVER_PART_NONE && wl3_hover_part_for(WL3_HOVER_SHAPES) == WL3_HOVER_PART_NONE);
    scenario = "shapes: a 3x3 or 3x5 square before any other shows nothing";
    net_init(&n, 7, HOST);
    for (int shape = WL3_HOVER_SHAPE_THREE; shape < WL3_HOVER_SHAPES; shape += 2) {
        s = square_of(at(&n, GUEST_A), 2.0f, true, shape);
        host_relay(&n, GUEST_A, &s);
        CHECK(!sees(&n, GUEST_B, GUEST_A) && !sees(&n, HOST, GUEST_A));
    }
    scenario = "shapes: a 3x3 or 3x5 square moves the look last shown, one tile or 5x5";
    memset(&c, 0, sizeof(c));
    s = square_of(at(&n, GUEST_A), 2.0f, true, WL3_HOVER_SHAPE_ONE);
    CHECK(wl3_hover_apply(&c, ZONE, &s, now_ms) == WL3_HOVER_PART_ONE);
    s.shape = 1;
    CHECK(wl3_hover_apply(&c, ZONE, &s, now_ms) == WL3_HOVER_PART_ONE && c.shown[1]);
    s.shape = WL3_HOVER_SHAPE_FIVE;
    CHECK(wl3_hover_apply(&c, ZONE, &s, now_ms) == WL3_HOVER_PART_FIVE);
    s.shape = 3;
    CHECK(wl3_hover_apply(&c, ZONE, &s, now_ms) == WL3_HOVER_PART_FIVE && c.shown[1]);
    scenario = "shapes: a hide keeps the look, whatever its shape; a lost copy has none";
    s.shown = false;
    s.shape = WL3_HOVER_SHAPE_ONE;
    CHECK(wl3_hover_apply(&c, ZONE, &s, now_ms) == WL3_HOVER_PART_NONE && !c.shown[1]);
    s.shown = true;
    s.shape = 1;
    CHECK(wl3_hover_apply(&c, ZONE, &s, now_ms) == WL3_HOVER_PART_FIVE);
    s.shown = false;
    s.shape = 3;
    CHECK(wl3_hover_apply(&c, ZONE, &s, now_ms) == WL3_HOVER_PART_NONE && !c.shown[1]);
    wl3_hover_lost(&c, 1);
    s.shown = true;
    CHECK(wl3_hover_apply(&c, ZONE, &s, now_ms) == WL3_HOVER_PART_NONE && !c.shown[1]);
    scenario = "shapes: each owner keeps its own look";
    s.owner = GUEST_B;
    s.shape = WL3_HOVER_SHAPE_ONE;
    wl3_hover_apply(&c, ZONE, &s, now_ms);
    s.owner = GUEST_A;
    s.shape = 1;
    CHECK(wl3_hover_apply(&c, ZONE, &s, now_ms) == WL3_HOVER_PART_NONE);
}

static void forgetting(void) {
    wl3_hover_copies c;
    wl3_hover_square s;
    wl3_phase view = wl3_phase_begin(7, 2, HOST, 7, 0, false);
    memset(&c, 0, sizeof(c));
    memset(&s, 0, sizeof(s));
    scenario = "the fight is cleaned up: its copies hide; another fight's stay";
    s.phase = 7;
    s.shown = true;
    s.owner = GUEST_A;
    wl3_hover_apply(&c, ZONE, &s, now_ms);
    s.owner = GUEST_B;
    wl3_hover_apply(&c, OTHER_ZONE, &s, now_ms);
    CHECK(wl3_hover_forget(&c, ZONE) == wl3_phase_bit(GUEST_A) && !c.shown[1] && c.shown[2]);
    scenario = "the fight is cleaned up: a second cleanup or a later view of the same address finds nothing to hide";
    CHECK(wl3_hover_forget(&c, ZONE) == 0 && wl3_hover_view_hides(&c, ZONE, NULL) == 0);
    scenario = "a view change hides only that fight's copies";
    view.ended = wl3_phase_bit(GUEST_B);
    CHECK(wl3_hover_view_hides(&c, ZONE, &view) == 0 && c.shown[2]);
    CHECK(wl3_hover_view_hides(&c, OTHER_ZONE, &view) == wl3_phase_bit(GUEST_B) && !c.shown[2]);
    CHECK(wl3_hover_forget(&c, 0) == 0 && wl3_hover_view_hides(&c, 0, NULL) == 0);
    scenario = "a copy that couldn't be shown or was destroyed is no longer shown";
    s.owner = GUEST_A;
    CHECK(wl3_hover_apply(&c, ZONE, &s, now_ms) == WL3_HOVER_PART_ONE);
    wl3_hover_lost(&c, wl3_phase_slot(GUEST_A));
    CHECK(!c.shown[1] && wl3_hover_forget(&c, ZONE) == 0);
    wl3_hover_lost(&c, -1);
    wl3_hover_lost(&c, WL3_PHASE_SLOTS);
}

static void records(void) {
    net n;
    wl3_hover_square s, other;
    scenario = "the fight is cleaned up: its records go, so a later fight reusing its net id and phase id starts at seq 1";
    net_init(&n, 7, HOST);
    for (int i = 0; i < 40; ++i) hover(&n, GUEST_A, 2.0f, true);
    other = square_of(at(&n, GUEST_B), 3.0f, true, WL3_HOVER_SHAPE_ONE);
    other.zone_id = OTHER_ZONE_ID;
    wl3_hover_record(&at(&n, HOST)->seen, &other);
    s = square_of(at(&n, GUEST_A), 2.0f, true, WL3_HOVER_SHAPE_ONE);
    s.seq = 1;
    CHECK(wl3_hover_host_judge(&at(&n, HOST)->seen, &at(&n, HOST)->view, GUEST_A, &s) == WL3_HOVER_STALE &&
          wl3_hover_peer_judge(&at(&n, GUEST_B)->seen, &at(&n, GUEST_B)->view, GUEST_B, &s) == WL3_HOVER_STALE);
    wl3_hover_seen_forget(&at(&n, HOST)->seen, ZONE_ID);
    wl3_hover_seen_forget(&at(&n, GUEST_B)->seen, ZONE_ID);
    CHECK(wl3_hover_host_judge(&at(&n, HOST)->seen, &at(&n, HOST)->view, GUEST_A, &s) == WL3_HOVER_ACCEPT &&
          wl3_hover_peer_judge(&at(&n, GUEST_B)->seen, &at(&n, GUEST_B)->view, GUEST_B, &s) == WL3_HOVER_ACCEPT);
    scenario = "the fight is cleaned up: another fight's record stays";
    CHECK(wl3_hover_host_judge(&at(&n, HOST)->seen, &at(&n, HOST)->view, GUEST_B, &other) == WL3_HOVER_STALE);
    wl3_hover_seen_forget(&at(&n, HOST)->seen, 0);
    CHECK(wl3_hover_host_judge(&at(&n, HOST)->seen, &at(&n, HOST)->view, GUEST_B, &other) == WL3_HOVER_STALE);
}

static void squares(void) {
    wl3_hover_square s;
    memset(&s, 0, sizeof(s));
    s.zone_id = ZONE_ID;
    s.phase = 7;
    s.owner = GUEST_B;
    s.shape = WL3_HOVER_SHAPE_FIVE;
    s.pos[0] = 1.0f;
    scenario = "a square to send or show: a fight, a phase, a player, a shape and a finite point";
    CHECK(wl3_hover_square_ok(&s) && !wl3_hover_square_ok(NULL));
    s.zone_id = 0;
    CHECK(!wl3_hover_square_ok(&s));
    s.zone_id = ZONE_ID;
    s.phase = 0;
    CHECK(!wl3_hover_square_ok(&s));
    s.phase = 7;
    s.owner = ENEMY;
    CHECK(!wl3_hover_square_ok(&s));
    s.owner = GUEST_B;
    s.shape = WL3_HOVER_SHAPES;
    CHECK(!wl3_hover_square_ok(&s));
    s.shape = -1;
    CHECK(!wl3_hover_square_ok(&s));
    s.shape = 1;
    CHECK(wl3_hover_square_ok(&s));
    s.pos[1] = INFINITY;
    CHECK(!wl3_hover_square_ok(&s));
}

static void heartbeat(void) {
    wl3_hover_sender s;
    wl3_phase view = wl3_phase_begin(7, 2, HOST, 7, 0, false);
    memset(&s, 0, sizeof(s));
    scenario = "heartbeat: a shown square is sent again once a heartbeat passed, while its owner acts";
    s.sent = true;
    s.sent_at = 1000;
    s.last.shown = true;
    s.last.zone_id = ZONE_ID;
    s.last.phase = 7;
    CHECK(!wl3_hover_heartbeat_due(&s, &view, ZONE_ID, GUEST_A, 1000 + WL3_HOVER_HEARTBEAT_MS - 1));
    CHECK(wl3_hover_heartbeat_due(&s, &view, ZONE_ID, GUEST_A, 1000 + WL3_HOVER_HEARTBEAT_MS));
    scenario = "heartbeat: none for a hidden square, another fight or phase, after the owner ended, or before any send";
    s.last.shown = false;
    CHECK(!wl3_hover_heartbeat_due(&s, &view, ZONE_ID, GUEST_A, 1u << 30));
    s.last.shown = true;
    CHECK(!wl3_hover_heartbeat_due(&s, &view, OTHER_ZONE_ID, GUEST_A, 1u << 30));
    s.last.phase = 6;
    CHECK(!wl3_hover_heartbeat_due(&s, &view, ZONE_ID, GUEST_A, 1u << 30));
    s.last.phase = 7;
    view.ended = wl3_phase_bit(GUEST_A);
    CHECK(!wl3_hover_heartbeat_due(&s, &view, ZONE_ID, GUEST_A, 1u << 30) && !wl3_hover_heartbeat_due(&s, NULL, ZONE_ID, GUEST_A, 1u << 30));
    view.ended = 0;
    s.sent = false;
    CHECK(!wl3_hover_heartbeat_due(&s, &view, ZONE_ID, GUEST_A, 1u << 30));
}

static void lease(void) {
    wl3_hover_copies c;
    wl3_hover_square s;
    uint64_t t = 1000;
    memset(&c, 0, sizeof(c));
    memset(&s, 0, sizeof(s));
    s.phase = 7;
    s.shown = true;
    s.owner = GUEST_A;
    scenario = "lease: a copy whose owner sends nothing hides once the lease has passed";
    wl3_hover_apply(&c, ZONE, &s, t);
    s.owner = GUEST_B;
    wl3_hover_apply(&c, ZONE, &s, t + WL3_HOVER_HEARTBEAT_MS);
    CHECK(wl3_hover_expired(&c, t + WL3_HOVER_LEASE_MS) == 0 && c.shown[1]);
    CHECK(wl3_hover_expired(&c, t + WL3_HOVER_LEASE_MS + 1) == wl3_phase_bit(GUEST_A) && !c.shown[1] && c.shown[2]);
    CHECK(wl3_hover_expired(&c, t + WL3_HOVER_LEASE_MS + 1) == 0);
    CHECK(wl3_hover_expired(&c, t + WL3_HOVER_HEARTBEAT_MS + WL3_HOVER_LEASE_MS + 1) == wl3_phase_bit(GUEST_B) && !c.shown[2]);
    scenario = "lease: an owner holding its cursor still keeps its copy through its heartbeats";
    s.owner = GUEST_A;
    for (int beat = 0; beat < 10; ++beat) {
        wl3_hover_apply(&c, ZONE, &s, t);
        t += WL3_HOVER_HEARTBEAT_MS;
        CHECK(wl3_hover_expired(&c, t) == 0 && c.shown[1]);
    }
    scenario = "lease: one lost heartbeat doesn't hide a copy";
    CHECK(wl3_hover_expired(&c, t - WL3_HOVER_HEARTBEAT_MS + 2u * WL3_HOVER_HEARTBEAT_MS) == 0 && c.shown[1]);
    scenario = "lease: a hidden copy has nothing to expire";
    s.shown = false;
    wl3_hover_apply(&c, ZONE, &s, t);
    CHECK(wl3_hover_expired(&c, t + 10u * WL3_HOVER_LEASE_MS) == 0);
}

static void left_behind(void) {
    wl3_hover_sender s;
    wl3_phase view = wl3_phase_begin(7, 2, HOST, 7, 0, false);
    memset(&s, 0, sizeof(s));
    s.sent = true;
    s.last.shown = true;
    s.last.zone_id = ZONE_ID;
    s.last.phase = 7;
    scenario = "left behind: a square still shown where its owner acts, when the next one goes elsewhere";
    CHECK(wl3_hover_left_behind(&s, &view, GUEST_A, WL3_HOVER_ROUTE_BASE, 0));
    CHECK(wl3_hover_left_behind(&s, &view, GUEST_A, WL3_HOVER_ROUTE_BASE, OTHER_ZONE_ID));
    CHECK(wl3_hover_left_behind(&s, &view, GUEST_A, WL3_HOVER_ROUTE_SEND, OTHER_ZONE_ID));
    CHECK(wl3_hover_left_behind(&s, &view, GUEST_A, WL3_HOVER_ROUTE_DROP, OTHER_ZONE_ID));
    scenario = "left behind: not when the next square goes to the same fight";
    CHECK(!wl3_hover_left_behind(&s, &view, GUEST_A, WL3_HOVER_ROUTE_SEND, ZONE_ID));
    scenario = "left behind: not once the copy is hidden there anyway or was never sent";
    CHECK(!wl3_hover_left_behind(&s, NULL, GUEST_A, WL3_HOVER_ROUTE_BASE, 0));
    view.ended = wl3_phase_bit(GUEST_A);
    CHECK(!wl3_hover_left_behind(&s, &view, GUEST_A, WL3_HOVER_ROUTE_BASE, 0));
    view.ended = 0;
    s.last.phase = 6;
    CHECK(!wl3_hover_left_behind(&s, &view, GUEST_A, WL3_HOVER_ROUTE_BASE, 0));
    s.last.phase = 7;
    s.last.shown = false;
    CHECK(!wl3_hover_left_behind(&s, &view, GUEST_A, WL3_HOVER_ROUTE_BASE, 0));
    s.last.shown = true;
    s.sent = false;
    CHECK(!wl3_hover_left_behind(&s, &view, GUEST_A, WL3_HOVER_ROUTE_BASE, 0));
}

static void pending(void) {
    wl3_hover_sender s;
    wl3_hover_square sq;
    wl3_hover_action a;
    wl3_phase view = wl3_phase_begin(7, 2, HOST, 7, 0, false), other = wl3_phase_begin(3, 1, HOST, 7, 0, false);
    memset(&s, 0, sizeof(s));
    memset(&sq, 0, sizeof(sq));
    scenario = "a pending square before any send: routed by the selection's fight, nothing left behind";
    a = wl3_hover_pending_action(&s, &view, ZONE_ID, GUEST_A, &view, true);
    CHECK(a.route == WL3_HOVER_ROUTE_SEND && !a.hide_left_behind && !a.redirected);
    scenario = "a sent square is the one repeated and left behind";
    sq.zone_id = ZONE_ID;
    sq.phase = 7;
    sq.seq = 1;
    sq.owner = GUEST_A;
    sq.shown = true;
    wl3_hover_sent(&s, &sq, 1000);
    CHECK(s.sent && s.last.shown && s.last.seq == 1 && s.sent_at == 1000 && wl3_hover_heartbeat_due(&s, &view, ZONE_ID, GUEST_A, 1000 + WL3_HOVER_HEARTBEAT_MS));
    scenario = "a pending show in another fight's phase: a hide to the first fight, then the show";
    a = wl3_hover_pending_action(&s, &other, OTHER_ZONE_ID, GUEST_A, &view, true);
    CHECK(a.route == WL3_HOVER_ROUTE_SEND && a.hide_left_behind && !a.redirected);
    scenario = "a pending hide with the selection in no fight: the hide goes to the fight left, and the pending one is dropped";
    a = wl3_hover_pending_action(&s, NULL, 0, GUEST_A, &view, false);
    CHECK(a.route == WL3_HOVER_ROUTE_DROP && a.hide_left_behind && a.redirected);
    scenario = "a pending show with the selection in no fight: the hide left behind, then the base event";
    a = wl3_hover_pending_action(&s, NULL, 0, GUEST_A, &view, true);
    CHECK(a.route == WL3_HOVER_ROUTE_BASE && a.hide_left_behind && !a.redirected);
    scenario = "a pending hide in the same fight goes the normal way";
    a = wl3_hover_pending_action(&s, &view, ZONE_ID, GUEST_A, &view, false);
    CHECK(a.route == WL3_HOVER_ROUTE_SEND && !a.hide_left_behind && !a.redirected);
    scenario = "a withdrawn square is neither repeated nor left behind";
    wl3_hover_withdraw(&s);
    a = wl3_hover_pending_action(&s, NULL, 0, GUEST_A, &view, false);
    CHECK(s.sent && !s.last.shown && a.route == WL3_HOVER_ROUTE_BASE && !a.hide_left_behind && !a.redirected &&
          !wl3_hover_heartbeat_due(&s, &view, ZONE_ID, GUEST_A, 1u << 30));
}

static void away(void) {
    wl3_hover_sender s;
    wl3_hover_square sq;
    uint64_t t = 1000;
    memset(&s, 0, sizeof(s));
    memset(&sq, 0, sizeof(sq));
    sq.zone_id = ZONE_ID;
    sq.phase = 7;
    sq.owner = GUEST_A;
    sq.shown = true;
    wl3_hover_sent(&s, &sq, t);
    scenario = "away from the fight for no longer than the lease: the square is kept";
    wl3_hover_track(&s, WL3_HOVER_ROUTE_BASE, 0, t);
    wl3_hover_track(&s, WL3_HOVER_ROUTE_SEND, OTHER_ZONE_ID, t + WL3_HOVER_LEASE_MS);
    CHECK(s.last.shown && s.away);
    scenario = "back in the fight: the absence ends";
    wl3_hover_track(&s, WL3_HOVER_ROUTE_SEND, ZONE_ID, t + WL3_HOVER_LEASE_MS);
    CHECK(s.last.shown && !s.away);
    scenario = "away from the fight for longer than the lease: the square is withdrawn";
    t += 2u * WL3_HOVER_LEASE_MS;
    wl3_hover_track(&s, WL3_HOVER_ROUTE_BASE, 0, t);
    wl3_hover_track(&s, WL3_HOVER_ROUTE_BASE, 0, t + WL3_HOVER_LEASE_MS + 1);
    CHECK(!s.last.shown && !s.away);
    scenario = "a send ends an absence, and the next one starts afresh";
    wl3_hover_sent(&s, &sq, t);
    wl3_hover_track(&s, WL3_HOVER_ROUTE_BASE, 0, t);
    wl3_hover_sent(&s, &sq, t + 1);
    CHECK(!s.away);
    wl3_hover_track(&s, WL3_HOVER_ROUTE_BASE, 0, t + WL3_HOVER_LEASE_MS + 10);
    CHECK(s.last.shown && s.away);
    scenario = "a hidden square has no absence";
    sq.shown = false;
    wl3_hover_sent(&s, &sq, t);
    wl3_hover_track(&s, WL3_HOVER_ROUTE_BASE, 0, t);
    CHECK(!s.away);
    scenario = "a fight's cleanup withdraws a square sent there, not one sent elsewhere";
    sq.shown = true;
    wl3_hover_sent(&s, &sq, t);
    wl3_hover_sender_forget(&s, OTHER_ZONE_ID);
    wl3_hover_sender_forget(&s, 0);
    CHECK(s.last.shown);
    wl3_hover_sender_forget(&s, ZONE_ID);
    CHECK(!s.last.shown);
}

static void wire(void) {
    unsigned char w[WL3_HOVER_WIRE_SIZE], bad[WL3_HOVER_WIRE_SIZE];
    wl3_hover_square s, back;
    memset(&s, 0, sizeof(s));
    memset(&back, 0, sizeof(back));
    s.zone_id = ZONE_ID;
    s.phase = 0x01020304u;
    s.seq = 0xA0B0C0D0u;
    s.owner = GUEST_B;
    s.shape = WL3_HOVER_SHAPE_FIVE;
    s.shown = true;
    s.pos[0] = 12.5f;
    s.pos[1] = -0.25f;
    s.pos[2] = 300.0f;
    scenario = "wire: a request and a show carry every field";
    CHECK(wl3_hover_encode(w, WL3_HOVER_KIND_REQUEST, &s) && wl3_hover_decode(w, sizeof(w), WL3_HOVER_KIND_REQUEST, &back));
    CHECK(back.zone_id == s.zone_id && back.phase == s.phase && back.seq == s.seq && back.owner == s.owner && back.shape == s.shape &&
          back.shown && !memcmp(back.pos, s.pos, sizeof(s.pos)));
    CHECK(wl3_hover_encode(w, WL3_HOVER_KIND_SHOW, &s) && wl3_hover_decode(w, sizeof(w), WL3_HOVER_KIND_SHOW, &back) && w[3] == WL3_HOVER_KIND_SHOW);
    CHECK(wl3_hover_encode(w, WL3_HOVER_KIND_REQUEST, &s));
    CHECK(w[0] == 'C' && w[1] == 'H' && w[2] == WL3_HOVER_WIRE_VERSION && w[3] == WL3_HOVER_KIND_REQUEST && w[4] == ZONE_ID && w[8] == 0x04 &&
          w[11] == 0x01 && w[12] == 0xD0 && w[16] == 2 && w[17] == WL3_HOVER_SHAPE_FIVE && w[18] == 1 && w[19] == 0);
    scenario = "wire: the kind must be the one the message type carries";
    CHECK(!wl3_hover_decode(w, sizeof(w), WL3_HOVER_KIND_SHOW, &back));
    CHECK(!wl3_hover_encode(w, 3, &s) && !wl3_hover_decode(w, sizeof(w) - 1, WL3_HOVER_KIND_REQUEST, &back));
    {
        unsigned char longer[WL3_HOVER_WIRE_SIZE + 1];
        memcpy(longer, w, sizeof(w));
        longer[WL3_HOVER_WIRE_SIZE] = 0;
        CHECK(!wl3_hover_decode(longer, sizeof(longer), WL3_HOVER_KIND_REQUEST, &back));
    }
    scenario = "wire: every malformed field is refused";
    {
        static const struct { size_t at; unsigned char value; } breaks[] = {{0, 'X'}, {1, 'X'}, {2, 2}, {16, 3}, {17, 4}, {18, 2}, {19, 1}};
        for (size_t i = 0; i < sizeof(breaks) / sizeof(breaks[0]); ++i) {
            memcpy(bad, w, sizeof(w));
            bad[breaks[i].at] = breaks[i].value;
            CHECK(!wl3_hover_decode(bad, sizeof(bad), WL3_HOVER_KIND_REQUEST, &back));
        }
        memcpy(bad, w, sizeof(w));
        memset(bad + 4, 0, 4);
        CHECK(!wl3_hover_decode(bad, sizeof(bad), WL3_HOVER_KIND_REQUEST, &back));
        memcpy(bad, w, sizeof(w));
        memset(bad + 8, 0, 4);
        CHECK(!wl3_hover_decode(bad, sizeof(bad), WL3_HOVER_KIND_REQUEST, &back));
        back.pos[0] = NAN;
        CHECK(!wl3_hover_encode(bad, WL3_HOVER_KIND_SHOW, &back));
        memcpy(bad, w, sizeof(w));
        memcpy(bad + 20, &back.pos[0], 4);
        CHECK(!wl3_hover_decode(bad, sizeof(bad), WL3_HOVER_KIND_REQUEST, &back));
        s.owner = ENEMY;
        CHECK(!wl3_hover_encode(bad, WL3_HOVER_KIND_SHOW, &s));
    }
    scenario = "names";
    CHECK(!strcmp(wl3_hover_verdict_name(WL3_HOVER_STALE), "stale") && !strcmp(wl3_hover_verdict_name(WL3_HOVER_FORGED), "another-owner"));
}

int main(void) {
    everyone_acting();
    ending();
    late_square();
    stages();
    outsiders();
    shapes();
    forgetting();
    records();
    squares();
    heartbeat();
    lease();
    left_behind();
    pending();
    away();
    wire();
    if (failures) return 1;
    printf("PASS combat_phase_hover (%d checks): every acting player's square shows on every other peer at once, an ended member "
           "drops its own and sees both others', a square the host gets after its owner ended, an older or repeated one, one from "
           "another phase, a non-member's or a forged one is refused, judging records nothing, the ally stage, the phase's end and "
           "the fight's cleanup hide the copies and clear its records, 3x3 and 3x5 keep the last look, the heartbeat and the lease, a "
           "square left behind in another fight, a pending square's route, an owner away from its fight, and the wire\n", checks);
    return 0;
}
