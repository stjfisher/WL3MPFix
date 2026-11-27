/* combat_phase: the host-message orderings, run exhaustively over latencies and event times:
 * 1. a race over ordered channels (the way test_net_echo.c models pos_sync's): the phase message against
 *    RpcSelectNextGroup on the same reliable channel, with the host's own RPC run later by its local client, across turns
 *    with the option off and on, phases that start with their allies (whose turns set CombatZone.currentNpc), and a guest
 *    that drops the first messages (its fight not found yet) until a resend;
 * 2. a sequence on the host alone: a member's End Turn (and Auto End Turn's second request) against its disconnect and its
 *    last character's death, in every order and tie;
 * 3. a race over ordered channels: a merge against members' ends and a walk-in joiner. */
#include "../src/features/combat_phase_logic.h"
#include <stdio.h>
#include <string.h>

static int failures;
static long runs;
#define CHECK(expr, what) do { if(!(expr)) { if(failures < 20) printf("FAIL combat_phase_race %s: %s (line %d)\n", what, #expr, __LINE__); ++failures; } } while(0)

enum { HOST = 0, GUEST_A = 1, GUEST_B = 232, ENEMY = 4 };
static const int players[3] = {HOST, GUEST_A, GUEST_B};

/* ---- ordered channels ---- */
typedef struct { unsigned at; int kind, leader; unsigned char wire[WL3_PHASE_WIRE_SIZE]; int arg; } msg;
typedef struct { msg q[64]; int head, tail; unsigned last_at; } chan;
static void push(chan *c, unsigned at, const msg *m) {
    if (c->tail - c->head >= 64) { printf("FAIL combat_phase_race channel overflow\n"); ++failures; return; }
    if (at < c->last_at) at = c->last_at; /* reliable and ordered: never overtakes */
    c->last_at = at;
    c->q[c->tail % 64] = *m;
    c->q[c->tail++ % 64].at = at;
}
static bool pop(chan *c, unsigned now, msg *out) {
    if (c->head == c->tail || c->q[c->head % 64].at > now) return false;
    *out = c->q[c->head++ % 64];
    return true;
}

/* ---- race 1: the phase message and RpcSelectNextGroup ---- */
enum { RPC = 1, PHASE = 2, NPC_TURN = 3 };
typedef struct {
    wl3_phase view;
    wl3_phase_peer peer;
    unsigned rpcs_seen;
    uint32_t started_id[8], events_id[8];
    int starts, own_starts, turn_events;
    unsigned started_after_rpcs[8];
    bool shown[8], current_npc;
} peer_model;
typedef struct { int leader; bool on, allies; } turn_plan;
#define ALLIES_ACT 5u
/* turn k's RPC is the (k+1)-th RPC every peer runs */
static void peer_apply(peer_model *p, int local, bool host, const wl3_phase *view, int rpc_leader) {
    wl3_phase before = p->view;
    wl3_phase_peer_events e;
    if (view) p->view = *view;
    if (rpc_leader >= 0) ++p->rpcs_seen;
    e = wl3_phase_peer_step(&p->peer, &before, &p->view, local, host, rpc_leader);
    if (e.clear_npc) p->current_npc = false;
    if (view && wl3_phase_running(view) && view->stage == WL3_PHASE_PLAYERS)
        CHECK(!p->current_npc, "phase vs RPC: CombatZone.currentNpc is clear once the players act");
    if (e.part_starts) {
        if (p->starts < 8) {
            p->started_id[p->starts] = p->view.id;
            p->started_after_rpcs[p->starts] = p->rpcs_seen;
            p->shown[p->starts] = e.show_turn;
        }
        ++p->starts;
        if (e.own_start) ++p->own_starts;
        CHECK(e.own_start == (local != p->view.leader), "phase vs RPC: own start only for a member other than the leader");
        CHECK(wl3_phase_acting(&p->view, local), "phase vs RPC: a part starts only for an acting member");
    }
    if (e.turn_events) {
        CHECK((e.turn_events & wl3_phase_bit(p->view.leader)) == 0, "phase vs RPC: the leader's turn events are the base game's");
        if (p->turn_events < 8) p->events_id[p->turn_events] = p->view.id;
        ++p->turn_events;
    }
}
static void race_rpc(const turn_plan *turns, int nturns, unsigned lat_a, unsigned lat_b, unsigned lat_local, unsigned resend,
                     int end_member_at, int drop_b) {
    chan to_a, to_b, local;
    peer_model peer[3];
    wl3_phase book[8];
    unsigned t, start[8];
    int k, expected_starts[3] = {0, 0, 0}, phase_turn[9], dropped = 0;
    bool acting_seen[3][9];
    uint32_t id = 0;
    memset(acting_seen, 0, sizeof(acting_seen));
    memset(&to_a, 0, sizeof(to_a));
    memset(&to_b, 0, sizeof(to_b));
    memset(&local, 0, sizeof(local));
    memset(peer, 0, sizeof(peer));
    memset(book, 0, sizeof(book));
    for (int i = 0; i < 3; ++i) wl3_phase_peer_init(&peer[i].peer);
    for (k = 0; k < nturns; ++k) start[k] = 10u + 40u * (unsigned)k;
    for (k = 0; k < 9; ++k) phase_turn[k] = -1;
    for (t = 0; t < 10u + 40u * (unsigned)nturns + 20u; ++t) {
        for (k = 0; k < nturns; ++k) {
            msg m;
            memset(&m, 0, sizeof(m));
            if (t == start[k]) {
                /* SwitchToNextGroup_Server's tail: the phase is made, then CallRpcSelectNextGroup, then the message */
                if (k > 0 && wl3_phase_running(&book[k - 1])) {
                    book[k - 1].stage = WL3_PHASE_OFF;
                    m.kind = PHASE;
                    wl3_phase_encode(m.wire, 5u, &book[k - 1]);
                    push(&to_a, t + lat_a, &m);
                    push(&to_b, t + lat_b, &m);
                    peer_apply(&peer[0], HOST, true, &book[k - 1], -1);
                }
                peer[0].current_npc = false;
                if (turns[k].on) {
                    book[k] = wl3_phase_begin(++id, 2 + k, turns[k].leader, 7u, 0u, turns[k].allies);
                    phase_turn[id] = k;
                    peer_apply(&peer[0], HOST, true, &book[k], -1);
                }
                m.kind = RPC;
                m.leader = turns[k].leader;
                push(&local, t + lat_local, &m);
                push(&to_a, t + lat_a, &m);
                push(&to_b, t + lat_b, &m);
                if (turns[k].on) {
                    m.kind = PHASE;
                    wl3_phase_encode(m.wire, 5u, &book[k]);
                    push(&to_a, t + lat_a, &m);
                    push(&to_b, t + lat_b, &m);
                    ++expected_starts[0];
                }
            }
            if (turns[k].on && turns[k].allies && t == start[k] + ALLIES_ACT - 1u) {
                /* the last ally's turn: Npc.StartCombatTurn_Client sets currentNpc on each guest, the server's turn on the host */
                m.kind = NPC_TURN;
                push(&to_a, t + lat_a, &m);
                push(&to_b, t + lat_b, &m);
                peer[0].current_npc = true;
            }
            if (turns[k].on && turns[k].allies && t == start[k] + ALLIES_ACT && wl3_phase_running(&book[k])) {
                CHECK(wl3_phase_loop(&book[k], WL3_PHASE_STATE_SWITCH, true, true, true).action == WL3_PHASE_LOOP_REWIND,
                      "phase vs RPC: the allies' switch rewinds to the players");
                m.kind = PHASE;
                wl3_phase_encode(m.wire, 5u, &book[k]);
                push(&to_a, t + lat_a, &m);
                push(&to_b, t + lat_b, &m);
                peer_apply(&peer[0], HOST, true, &book[k], -1);
            }
            if (turns[k].on && t > start[k] && (t - start[k]) % resend == 0 && t < start[k] + 40u && wl3_phase_running(&book[k])) {
                m.kind = PHASE;
                wl3_phase_encode(m.wire, 5u, &book[k]);
                push(&to_a, t + lat_a, &m);
                push(&to_b, t + lat_b, &m);
            }
            if (turns[k].on && end_member_at >= 0 && t == start[k] + (unsigned)end_member_at && wl3_phase_running(&book[k])) {
                wl3_phase_mark_ended(&book[k], GUEST_B, WL3_PHASE_BY_COMMAND);
                m.kind = PHASE;
                wl3_phase_encode(m.wire, 5u, &book[k]);
                push(&to_a, t + lat_a, &m);
                push(&to_b, t + lat_b, &m);
                peer_apply(&peer[0], HOST, true, &book[k], -1);
            }
        }
        {
            msg m;
            while (pop(&local, t, &m)) peer_apply(&peer[0], HOST, true, NULL, m.leader);
            for (int g = 1; g <= 2; ++g) {
                chan *c = g == 1 ? &to_a : &to_b;
                while (pop(c, t, &m)) {
                    if (m.kind == NPC_TURN)
                        peer[g].current_npc = true;
                    else if (m.kind == RPC) {
                        peer[g].current_npc = false;
                        peer_apply(&peer[g], players[g], false, NULL, m.leader);
                    } else {
                        uint32_t zone;
                        wl3_phase v;
                        if (g == 2 && dropped < drop_b) {
                            ++dropped;
                            continue;
                        }
                        CHECK(wl3_phase_decode(m.wire, sizeof(m.wire), &zone, &v), "phase vs RPC: the message decodes");
                        if (wl3_phase_acting(&v, players[g]) && v.id < 9) acting_seen[g][v.id] = true;
                        peer_apply(&peer[g], players[g], false, &v, -1);
                    }
                }
            }
        }
    }
    ++runs;
    for (int g = 1; g <= 2; ++g)
        for (uint32_t i = 1; i < 9; ++i) expected_starts[g] += acting_seen[g][i];
    CHECK(expected_starts[1] == expected_starts[0], "phase vs RPC: guest A, which drops nothing, sees every phase acting");
    if (end_member_at < 0) CHECK(expected_starts[2] == expected_starts[0], "phase vs RPC: a resend makes up for guest B's dropped messages");
    for (int p = 0; p < 3; ++p) {
        int started_members = 0;
        for (int i = 0; i < peer[p].starts && i < 8; ++i) {
            int turn = peer[p].started_id[i] < 9 ? phase_turn[peer[p].started_id[i]] : -1;
            CHECK(turn >= 0, "phase vs RPC: a part starts only for a phase that ran");
            if (turn >= 0) {
                CHECK(peer[p].started_after_rpcs[i] >= (unsigned)turn + 1u, "phase vs RPC: a part starts after its turn's RPC");
                CHECK(peer[p].shown[i] == (players[p] != turns[turn].leader || turns[turn].allies),
                      "phase vs RPC: a part start shows the turn where the base game showed none");
            }
            for (int j = 0; j < i; ++j) CHECK(peer[p].started_id[j] != peer[p].started_id[i], "phase vs RPC: a part starts once");
            ++started_members;
        }
        CHECK(started_members == expected_starts[p], "phase vs RPC: every member's part starts, where its peer saw it acting");
        if (p != 2 || !drop_b) CHECK(peer[p].turn_events == expected_starts[0], "phase vs RPC: turn events once per phase on every peer");
        else CHECK(peer[p].turn_events <= expected_starts[0], "phase vs RPC: turn events at most once per phase");
    }
}

/* ---- sequence 2 (the host alone): a member's end against its disconnect and death ---- */
typedef struct {
    wl3_phase phase;
    bool flag;
    int base_ends, marks, proceeds;
    unsigned present;
} host_fight;
static void host_event(host_fight *h, int kind) {
    /* 0 End Turn command, 1 Auto End Turn's second request, 2 last character left (RemoveMobFromCombat_Server), 3 OnMobDied's
     * rule, 4 the turn loop sees B absent, 5 the other members end */
    wl3_phase_cause cause = kind <= 1 ? WL3_PHASE_BY_COMMAND : kind == 2 ? WL3_PHASE_BY_DOWNED : kind == 3 ? WL3_PHASE_BY_DEATH : WL3_PHASE_BY_DISCONNECT;
    if (kind == 5) {
        if (wl3_phase_mark_ended(&h->phase, HOST, WL3_PHASE_BY_COMMAND)) ++h->base_ends;
        wl3_phase_mark_ended(&h->phase, GUEST_A, WL3_PHASE_BY_COMMAND);
    } else if (kind == 4) {
        h->present &= ~wl3_phase_bit(GUEST_B);
        if (wl3_phase_absent(&h->phase, h->present) && wl3_phase_mark_ended(&h->phase, GUEST_B, cause)) ++h->marks;
    } else if (kind == 3) {
        if (wl3_phase_death_ends(&h->phase, GUEST_B, false, false) && wl3_phase_mark_ended(&h->phase, GUEST_B, cause)) ++h->marks;
    } else {
        wl3_phase_end_plan plan = wl3_phase_plan_end(&h->phase, GUEST_B, cause);
        if (wl3_phase_mark_ended(&h->phase, GUEST_B, cause)) {
            ++h->marks;
            CHECK(plan.base_end && plan.swap, "end vs disconnect: an accepted command or last-character request runs the base end");
            if (plan.base_end) ++h->base_ends;
        } else
            CHECK(!plan.base_end, "end vs disconnect: a refused request runs nothing");
    }
    if (wl3_phase_running(&h->phase)) h->flag = wl3_phase_flag(&h->phase);
}
static void host_loop(host_fight *h) {
    wl3_phase_loop_step step;
    if (wl3_phase_running(&h->phase) && wl3_phase_absent(&h->phase, h->present)) host_event(h, 4);
    step = wl3_phase_loop(&h->phase, h->flag ? WL3_PHASE_STATE_SWITCH : WL3_PHASE_STATE_HOST_WAIT, h->flag, true, true);
    if (step.action == WL3_PHASE_LOOP_PROCEED) ++h->proceeds;
    if (step.action == WL3_PHASE_LOOP_REWIND) h->flag = wl3_phase_flag(&h->phase);
}
static void race_end_disconnect(const int *times) {
    /* times[kind] = the tick of event kind (or -1); several events can share a tick, in kind order */
    host_fight h;
    memset(&h, 0, sizeof(h));
    h.phase = wl3_phase_begin(1, 2, HOST, 7u, 0u, false);
    h.present = wl3_phase_bit(GUEST_A) | wl3_phase_bit(GUEST_B);
    for (int t = 0; t < 12; ++t) {
        for (int kind = 0; kind <= 5; ++kind)
            if (times[kind] == t && (kind != 4 || true)) {
                if (kind == 4) h.present &= ~wl3_phase_bit(GUEST_B);
                else if (wl3_phase_running(&h.phase)) host_event(&h, kind);
            }
        host_loop(&h);
        CHECK(!wl3_phase_running(&h.phase) || h.flag == wl3_phase_all_ended(&h.phase), "end vs disconnect: the flag is exactly every member ended");
    }
    ++runs;
    CHECK(h.marks <= 1, "end vs disconnect: guest B ends once");
    CHECK(h.base_ends <= 2, "end vs disconnect: at most one base end for guest B (and the host's own)");
    CHECK(h.proceeds <= 1, "end vs disconnect: the loop proceeds once");
    if (times[5] >= 0 && (times[0] >= 0 || times[2] >= 0 || times[3] >= 0 || times[4] >= 0)) {
        CHECK(h.proceeds == 1, "end vs disconnect: the phase ends once everyone has ended");
        CHECK(h.marks == 1, "end vs disconnect: guest B ended");
    }
}

/* ---- race 3: a merge against members' ends and a walk-in joiner ---- */
enum { MERGE_ON = 3, MERGE_OFF = 4, START_COMBAT = 5 };
typedef struct { wl3_phase view; int merged_waiting, merged_acting, walkin_waiting, walkin_acting; } joiner_peer;
static void race_merge(unsigned lat_a, unsigned lat_b, unsigned lat_local, int end_absorbed_at, int walkin_at) {
    chan to[3];
    joiner_peer peer[3];
    wl3_phase survivor = wl3_phase_begin(1, 2, HOST, 7u, 0u, false);
    wl3_phase absorbed = wl3_phase_begin(2, 5, GUEST_A, wl3_phase_bit(GUEST_A) | wl3_phase_bit(GUEST_B), 0u, false);
    bool host_merge_joiner[4] = {false, false, false, false};
    const unsigned merge_at = 10, lat[3] = {lat_local, lat_a, lat_b};
    int absorbed_base_ends = 0, survivor_base_ends = 0;
    memset(to, 0, sizeof(to));
    memset(peer, 0, sizeof(peer));
    for (int p = 0; p < 3; ++p) peer[p].view = survivor;
    for (unsigned t = 0; t < 40; ++t) {
        msg m;
        memset(&m, 0, sizeof(m));
        if (end_absorbed_at >= 0 && t == (unsigned)end_absorbed_at) {
            /* guest B's End Turn: its character's zone when the host runs the command */
            wl3_phase *zone = t < merge_at ? &absorbed : &survivor;
            wl3_phase_end_plan plan = wl3_phase_plan_end(zone, GUEST_B, WL3_PHASE_BY_COMMAND);
            if (wl3_phase_mark_ended(zone, GUEST_B, WL3_PHASE_BY_COMMAND) && plan.base_end) {
                if (zone == &absorbed) ++absorbed_base_ends;
                else ++survivor_base_ends;
            }
        }
        if (t == merge_at) {
            /* MergeCombats: the absorbed fight's phase ends; the survivor's message brackets the moves */
            absorbed.stage = WL3_PHASE_OFF;
            survivor.merging = true;
            m.kind = MERGE_ON;
            wl3_phase_encode(m.wire, 7u, &survivor);
            for (int p = 1; p <= 2; ++p) push(&to[p], t + lat[p], &m);
            for (int j = 0; j < 2; ++j) {
                host_merge_joiner[j] = true;
                m.kind = START_COMBAT;
                m.arg = j;
                for (int p = 0; p <= 2; ++p) push(&to[p], t + lat[p], &m);
            }
            CHECK(!wl3_phase_plan_end(&absorbed, GUEST_A, WL3_PHASE_BY_DOWNED).base_end, "merge: the absorbed fight's own end isn't a member end");
            survivor.merging = false;
            m.kind = MERGE_OFF;
            wl3_phase_encode(m.wire, 7u, &survivor);
            for (int p = 1; p <= 2; ++p) push(&to[p], t + lat[p], &m);
            for (int p = 0; p < 3; ++p) if (p == 0) peer[p].view = survivor;
        }
        if (walkin_at >= 0 && t == (unsigned)walkin_at) {
            m.kind = START_COMBAT;
            m.arg = 3;
            for (int p = 0; p <= 2; ++p) push(&to[p], t + lat[p], &m);
        }
        for (int p = 0; p < 3; ++p)
            while (pop(&to[p], t, &m)) {
                if (m.kind == MERGE_ON || m.kind == MERGE_OFF) {
                    uint32_t zone;
                    CHECK(wl3_phase_decode(m.wire, sizeof(m.wire), &zone, &peer[p].view), "merge: the message decodes");
                } else {
                    /* StartCombat_Client's gate: guest B's characters; the host knows its merge joiners itself */
                    bool merge_joiner = p == 0 && host_merge_joiner[m.arg];
                    bool acts = wl3_phase_joiner_acts(&peer[p].view, GUEST_B, merge_joiner);
                    if (m.arg < 2) acts ? ++peer[p].merged_acting : ++peer[p].merged_waiting;
                    else acts ? ++peer[p].walkin_acting : ++peer[p].walkin_waiting;
                }
            }
    }
    ++runs;
    CHECK(!wl3_phase_running(&absorbed), "merge: the absorbed fight's phase is over");
    CHECK(absorbed_base_ends + survivor_base_ends <= 1, "merge: guest B's End Turn runs one base end");
    for (int p = 0; p < 3; ++p) {
        CHECK(peer[p].merged_waiting == 2 && peer[p].merged_acting == 0, "merge: merged characters join as ended on every peer");
        if (walkin_at >= 0) {
            bool b_acting = !wl3_phase_has_ended(&survivor, GUEST_B);
            if (walkin_at > (int)merge_at + 6 && (end_absorbed_at < 0 || end_absorbed_at > walkin_at))
                CHECK(peer[p].walkin_acting == 1 || !b_acting, "merge: a walk-in joiner of an acting member acts");
            CHECK(peer[p].walkin_acting + peer[p].walkin_waiting == 1, "merge: the walk-in joins once");
        }
    }
}

int main(void) {
    static const turn_plan plans[][3] = {
        {{HOST, true, false}, {ENEMY, false, false}, {HOST, true, false}},
        {{GUEST_A, false, false}, {GUEST_A, true, false}, {ENEMY, false, false}},
        {{GUEST_B, true, false}, {GUEST_B, true, false}, {HOST, true, false}},
        {{HOST, false, false}, {HOST, true, false}, {GUEST_A, true, false}},
        {{HOST, true, true}, {GUEST_A, true, false}, {GUEST_A, true, true}},
        {{GUEST_B, true, true}, {HOST, true, true}, {GUEST_B, true, true}},
    };
    long before = runs;
    for (size_t p = 0; p < sizeof(plans) / sizeof(plans[0]); ++p)
        for (unsigned la = 0; la <= 4; ++la)
            for (unsigned lb = 0; lb <= 4; ++lb)
                for (unsigned ll = 0; ll <= 4; ++ll)
                    for (unsigned resend = 3; resend <= 7; resend += 4)
                        for (int end_at = -1; end_at <= 6; end_at += 3)
                            for (int drop = 0; drop <= 2; ++drop) race_rpc(plans[p], 3, la, lb, ll, resend, end_at, drop);
    printf("%s combat_phase_race: the phase message against RpcSelectNextGroup (host's own RPC late, guests' first; option off "
           "then on with the same leader; phases with their allies first; resends; guest B dropping the first messages; a "
           "member's end in flight): each member's part starts once, after its turn's RPC, wherever its peer saw it acting, own "
           "start only off the leader, the turn shown where the base game showed none, currentNpc clear once the players act, "
           "turn events once per peer (%ld runs)\n",
           failures ? "FAIL" : "PASS", runs - before);
    before = runs;
    {
        int times[6];
        for (int a = -1; a < 4; ++a)
            for (int b = -1; b < 4; ++b)
                for (int c = -1; c < 4; ++c)
                    for (int d = -1; d < 4; ++d)
                        for (int e = -1; e < 4; ++e)
                            for (int f = -1; f < 4; ++f) {
                                times[0] = a; times[1] = b; times[2] = c; times[3] = d; times[4] = e; times[5] = f;
                                race_end_disconnect(times);
                            }
    }
    printf("%s combat_phase_race: a member's End Turn, Auto End Turn's second request, its last character's death and its "
           "disconnect in every order and tie: it ends once, one base end, the flag is exactly everyone ended, the loop "
           "proceeds once (%ld runs)\n",
           failures ? "FAIL" : "PASS", runs - before);
    before = runs;
    for (unsigned la = 0; la <= 4; ++la)
        for (unsigned lb = 0; lb <= 4; ++lb)
            for (unsigned ll = 0; ll <= 4; ++ll)
                for (int end_at = -1; end_at < 24; end_at += 4)
                    for (int walk = -1; walk < 30; walk += 3) race_merge(la, lb, ll, end_at, walk);
    printf("%s combat_phase_race: a merge against a member's End Turn and a walk-in joiner: the absorbed fight's phase ends, "
           "merged characters join as ended on every peer, a later walk-in follows the member rule, one base end (%ld runs)\n",
           failures ? "FAIL" : "PASS", runs - before);
    return failures ? 1 : 0;
}
