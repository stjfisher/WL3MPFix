/* combat_move_sync's orderings: an event-driven model of the host, two guests and two party characters over the FIFO
 * channels (the server's RPCs, the correction and the scripted warp share reliable channel 0 to each guest; the host's
 * own client gets them a few frames late), with each copy's action stack, AP and square. Each copy embeds the shell's
 * per-character record (wl3_ms_record) and every count, arm, send, arrival, hold, apply, scripted warp and bound goes
 * through the same transitions of combat_move_sync_logic.c that the shell calls. Every scenario is swept over guest
 * latencies, the host's local delay, per-copy walk skews, the time of the event the scenario injects, the owner and the
 * order of events in one millisecond, and checked against:
 *  I1 a guest applies a correction only when its copy has run exactly the RPCs the host's copy had run (the one
 *     exception, a guest that missed m RPCs and ran 1 to m newer ones, which matches the count with m or rebases to it
 *     with fewer, is counted by shape and must converge);
 *  I3 no counted Mob event (warp, AP grant, turn start or end, downing, merge) or scripted warp is undone by an older
 *     correction;
 *  I4 at quiescence every copy stands on the host's square with the host's AP when the host's copy armed after every
 *     RPC sent for that character, and on the host's square when the character walked in the phase and its turn then
 *     ended with nothing after that moves it;
 *  I5 every held correction is applied or dropped within the hold bound, every armed one (and every armed AP push) within
 *     the pending bound;
 *  I7 no applied copy is left for the drift check to walk back;
 *  I8 a guest applies an AP push only when its copy has run exactly the RPCs the host's copy had run when it sent it, and
 *     has no action left or still to be listed (a guest that missed RPCs, which takes the push's count, is counted by
 *     shape);
 *  I9 at quiescence every standing copy has the host copy's AP, and holds no AP push, when the character's last counted
 *     RPC was counted by the host's copy in the phase (a merge into another fight excepted).
 * A reload lists its action as AIBehaviour_Base.TryStartReload does: at the first frame after its RPC's at which the
 * copy's newest action isn't a walk, clearing the list first, and nothing for a weapon that isn't ranged. The host arms
 * an AP push with the phase as its own client counts the RPC, as the shell reads the phase view then. Not modelled: an
 * activated ambush as a settled copy (the runtime test covers it on both roles), and a skipped charge on a copy other
 * than guest B's (the push's rule doesn't depend on whose copy it is).
 * Each negative control switches one rule off and must break its invariant in some case. n20 shortens the reload's wait
 * to two settled frames, fewer than the model's walk path needs (a walk that ends inside a frame gets a settled update
 * there and another at the frame's end, before the coroutine's step). n19 is no rule but a start state that isn't
 * expected: a guest's count ahead with no RPC in flight, while every peer's counts start at the session's start and a
 * guest can miss an RPC the host's own client runs but not run one it doesn't (inferred, not verified). It is kept to
 * show what the push doesn't recover from; the correction's rebase down stays the backstop for it. */
#include "../src/features/combat_move_sync_logic.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { HOST, GA, GB, PEERS };
enum { X, Y, CHARS };
#define MAXQ 48
#define MAXA 6
#define MAXRUN 64
#define START_AP 10
#define WALK_MS 300
#define PATH_COST 3
#define ATTACK_MS 200
#define ATTACK_COST 2
#define INTERACT_MS 150
#define INTERACT_COST 1
#define WAIT_MS 400
#define GRANT 2
#define FRAME_MS 16
#define RELOAD_MS 150
#define RELOAD_COST 4
#define LIMIT_MS 60000

/* R_KILL_GRANT: a kill's AP (MobPerks.TriggerEvents_Server adds it to the host's copy at once, then sends
 * Mob.RpcAddActionPoints with clientOnly, which the host's own client counts without adding). */
typedef enum {
    R_LOOK, R_PATH, R_MELEE, R_INTERACT, R_WAIT_AMBUSH, R_ATTACK, R_WARP, R_AP_GRANT, R_TURN_START, R_TURN_END, R_DOWN, R_MERGE, R_STATUS, R_KILL_GRANT,
    R_RELOAD
} rpc_kind;
typedef enum { M_RPC, M_CORRECTION, M_SWARP, M_AP_PUSH } msg_kind;
typedef enum { A_WALK, A_ATTACK, A_INTERACT, A_WAIT, A_RELOAD } act_kind;
/* negative controls */
typedef enum {
    C_NONE,
    C_APPLY_AT_ARRIVAL,
    C_NO_COUNT,
    C_SEND_AT_PATH_END,
    C_NO_REBASE,
    C_MOB_UNCOUNTED,
    C_NO_WARP_DROP,
    C_NO_DRIFT_RESET,
    C_NO_SWEEP,
    C_NO_TURN_END_ARM,
    C_NO_REBASE_DOWN,
    C_DOWN_AT_ONCE,
    C_STATUS_COUNTED,
    C_PUSH_AT_ARRIVAL,
    C_PUSH_NO_COUNT,
    C_PUSH_UNSETTLED,
    C_PUSH_COMMANDS_ONLY,
    C_RELOAD_UNWAITED,
    C_RELOAD_ENDS_AT_ARM,
    C_GUEST_AHEAD,
    C_RELOAD_TWO_FRAMES,
    CONTROLS
} control;
static const char *const control_name[CONTROLS] = {"the full rules",         "n1 apply at arrival",       "n2 no count",        "n3 send at path end",
                                                   "n4 no rebase",           "n5 Mob RPCs uncounted",     "n6 no scripted-warp drop", "n7 no drift reset",
                                                   "n8 no sweep",            "n9 no turn-end arm",        "n10 no rebase down", "n11 rebase down at once",
                                                   "n12 status effect RPCs counted", "n13 AP push applied at arrival",
                                                   "n14 AP push without the count", "n15 AP push sent unsettled",
                                                   "n16 AP push armed by commands only", "n17 a reload's late add not waited for",
                                                   "n18 a reload's wait ended by any counted RPC",
                                                   "n19 guest B's count ahead with no correction behind it",
                                                   "n20 a reload's wait ended after two settled frames"};
enum { V_I1, V_I3, V_I4, V_I5, V_I7, V_I8, V_I9, INVARIANTS };
static const char *const invariant_name[INVARIANTS] = {"I1", "I3", "I4", "I5", "I7", "I8", "I9"};

typedef struct {
    msg_kind kind;
    int at, ch, seq, arg;
    bool in_phase; /* the phase ran when the server sent it */
    rpc_kind rpc;
    wl3_ms_wire w;
    int host_seq, host_swarps; /* the oracle: what the host's copy had run when it sent the correction */
} msg;
typedef struct {
    msg q[MAXQ];
    int head, n, latency;
} channel;
typedef struct {
    act_kind kind;
    int dur, end, cost;
} action;
typedef struct {
    int square, ap, zone;
    bool standing;
    action a[MAXA];
    int n, ends;
    wl3_ms_record r; /* the shell's state, driven by the core's transitions */
    int last_seq, last_kind, swarps, last_known, last_move, missed;
    int ran[MAXRUN], nran; /* the oracle: the counted RPCs this copy ran */
    int held_seq, held_swarps;
    int ap_held_seq; /* the oracle: what the host's copy had run when it sent the held AP push */
    bool coroutine;  /* a reload's TryStartReload still to list its action, from coroutine_from */
    int coroutine_from;
    bool ready; /* settled for an AP push at this step (wl3_ms_late_add_step) */
} copy;
typedef struct {
    int scenario, variant, owner, offset, tie;
    int divergence; /* bit 0: guest B's copy ends its walks elsewhere; bit 1: it charges them more */
    int lat[PEERS], skew[PEERS];
    control ctl;
} params;

static params P;
static channel down[PEERS]; /* host -> peer; down[HOST] is the host's own client */
static channel up[PEERS];   /* a guest's command to the host */
static copy cp[PEERS][CHARS];
static int fired, ap_only, stale, rebased, superseded, rebased_down, position_fired;
static int now, seq, sent_count[CHARS], violations[INVARIANTS], coincidences, rejoin_rebases, turn_end_drops, warp_drops;
static int full_scope[CHARS];  /* the host's copy armed after every RPC sent for that character */
static bool walk_scope[CHARS]; /* its last moving RPC was a path sent in the phase */
static bool turn_scope[CHARS]; /* then its turn ended, with nothing after that moves it */
static bool ap_scope[CHARS];   /* and its next turn started, which sets every copy's AP */
static bool phase_on, swarp_after_last[CHARS];
static bool push_scope[CHARS]; /* the host's copy counted the last counted RPC in the phase, and it didn't merge the character away */
static int pushes_sent, pushes_applied, push_waits, pushes_replaced, push_rebases, push_rejoins, late_listed, late_quiet;
static int scheduled_at[4], scheduled_kind[4], scheduled_ch[4], scheduled_arg[4], schedules;
static int owner_next[CHARS], owner_moves[CHARS], moves_wanted[CHARS], owner_delay;
static unsigned long long cases, events;
static int missing[PEERS]; /* the first RPCs a guest never receives (a rejoin) */

static bool path_bearing(rpc_kind k) { return k == R_PATH || k == R_MELEE || k == R_INTERACT; }
static bool moves(rpc_kind k) { return path_bearing(k) || k == R_WARP || k == R_MERGE; }
static wl3_ms_rpc_kind kind_of(rpc_kind k) {
    switch (k) {
    case R_LOOK:
    case R_PATH:
    case R_MELEE:
    case R_INTERACT:
    case R_WAIT_AMBUSH:
    case R_ATTACK:
    case R_RELOAD: return WL3_MS_RPC_COMMAND;
    case R_AP_GRANT:
    case R_KILL_GRANT: return WL3_MS_RPC_AP;
    case R_TURN_START: return WL3_MS_RPC_TURN_START;
    case R_TURN_END: return WL3_MS_RPC_TURN_END;
    case R_DOWN:
    case R_STATUS: return WL3_MS_RPC_STATE;
    case R_WARP:
    case R_MERGE: return WL3_MS_RPC_GRID;
    }
    return WL3_MS_RPC_COMMAND;
}
static wl3_ms_class starts_of(rpc_kind k) {
    return k == R_PATH ? WL3_MS_CLASS_MOVE : k == R_MELEE ? WL3_MS_CLASS_MELEE : k == R_INTERACT ? WL3_MS_CLASS_INTERACT : WL3_MS_CLASS_OTHER;
}
/* A status effect's RPC (StatusEffects.RpcTickStatusEffect at an attack's completion) changes nothing the oracle checks
 * and isn't counted; n12 counts it. */
static bool counted(rpc_kind k) { return k == R_STATUS ? P.ctl == C_STATUS_COUNTED : P.ctl != C_MOB_UNCOUNTED || kind_of(k) == WL3_MS_RPC_COMMAND; }

static void push(channel *c, msg m) {
    if (c->n >= MAXQ) {
        puts("FAIL combat_move_sync_race: a channel overflowed");
        exit(1);
    }
    m.at = now + c->latency;
    c->q[(c->head + c->n++) % MAXQ] = m;
}
static msg *peek(channel *c) { return c->n ? &c->q[c->head] : NULL; }
static void pop(channel *c) {
    c->head = (c->head + 1) % MAXQ;
    --c->n;
}

/* ---- the server ---- */
static void server_send(rpc_kind k, int ch, int arg) {
    msg m;
    memset(&m, 0, sizeof(m));
    m.kind = M_RPC;
    m.rpc = k;
    m.ch = ch;
    m.arg = arg;
    m.seq = ++seq;
    m.in_phase = phase_on;
    if (counted(k) && k != R_STATUS) {
        ++sent_count[ch];
        full_scope[ch] = 0;
        if (moves(k)) {
            walk_scope[ch] = path_bearing(k) && phase_on;
            turn_scope[ch] = ap_scope[ch] = false;
        } else if (k == R_TURN_END && walk_scope[ch]) {
            walk_scope[ch] = false;
            turn_scope[ch] = true;
        } else if (k == R_TURN_START && turn_scope[ch] && !(P.scenario == 10 && (P.variant & 32)))
            ap_scope[ch] = true; /* a turn start that may overtake a walk leaves the AP to that race (any build): squares only */
    }
    swarp_after_last[ch] = false;
    if (k == R_TURN_END) phase_on = false;
    for (int p = HOST; p < PEERS; ++p) {
        if (p != HOST && missing[p] > 0) {
            --missing[p];
            ++cp[p][ch].missed;
            continue;
        }
        push(&down[p], m);
    }
}
static void server_warp(int ch, int square) {
    msg m;
    memset(&m, 0, sizeof(m));
    m.kind = M_SWARP;
    m.ch = ch;
    m.arg = square;
    swarp_after_last[ch] = true;
    for (int p = HOST; p < PEERS; ++p) push(&down[p], m);
}
/* The square each copy's walk ends on, and its cost: variant 1 sends guest B's copy elsewhere, 2 charges it more. */
static int end_square(int p, int ch, int move) { return 100 * (ch + 1) + 10 * move + (p == GB && (P.divergence & 1) ? 7 : 0); }
static int walk_cost(int p) { return PATH_COST + (p == GB && (P.divergence & 2) ? 1 : 0); }

/* ---- a copy ---- */
static void start_next(copy *c) {
    if (c->n) c->ends = now + c->a[0].dur;
}
static void add_action(copy *c, act_kind k, int dur, int end, int cost) {
    if (c->n >= MAXA) return;
    c->a[c->n++] = (action){k, dur, end, cost};
    if (c->n == 1) start_next(c);
}
static void schedule(int at, int kind, int ch, int arg);
static void host_path_end(int ch);
static void complete_action(int p, int ch) {
    copy *c = &cp[p][ch];
    action a = c->a[0];
    memmove(c->a, c->a + 1, sizeof(action) * (size_t)(c->n - 1));
    --c->n;
    if (a.kind == A_WALK) {
        c->square = a.end;
        c->last_known = a.end; /* Mob.FinishedMoving */
    }
    if (!(a.kind == A_ATTACK && p == GB && P.scenario == 13 && (P.variant & 1))) c->ap -= a.cost; /* B's copy skips the charge */
    if (c->ap < 0) c->ap = 0;
    start_next(c);
    if (a.kind == A_ATTACK && p == HOST && P.scenario == 13 && !(P.variant & 16)) {
        if (P.variant & 8) server_send(R_AP_GRANT, ch, 0);
        else {
            c->ap += GRANT;
            server_send(R_KILL_GRANT, ch, 0);
        }
    }
    if (a.kind == A_ATTACK && p == HOST && P.scenario == 2 && (P.variant & 4)) server_send(R_STATUS, ch, 0); /* the attack ticks the attacker's effects */
    if (a.kind != A_WALK || p != HOST) return;
    if (P.scenario == 10 && (P.variant & 4) && ch == X && phase_on) { /* Auto End Turn at 0 AP, inside IsComplete on the server */
        server_send(R_TURN_END, X, 0);
        if (P.variant & 8) schedule(now + 1 + (P.offset + 500) % 97, R_ATTACK, X, 0);
    }
    host_path_end(ch);
}
static void run_rpc(int p, const msg *m) {
    copy *c = &cp[p][m->ch];
    int move = m->arg;
    if (counted(m->rpc)) {
        wl3_ms_count_facts f;
        bool hide = P.ctl == C_NO_TURN_END_ARM && (m->rpc == R_TURN_END || m->rpc == R_TURN_START);
        memset(&f, 0, sizeof(f));
        f.host = p == HOST && !hide;
        f.in_phase = m->in_phase;
        f.standing = c->standing;
        f.zone = (uintptr_t)c->zone;
        f.zone_id = (uint32_t)c->zone;
        f.phase = 1;
        f.now_ms = (uint64_t)now;
        (void)wl3_ms_on_counted(&c->r, kind_of(m->rpc), starts_of(m->rpc), &f);
        if (c->nran < MAXRUN) c->ran[c->nran++] = m->seq;
        if (m->rpc == R_RELOAD) wl3_ms_late_add_started(&c->r, (uint32_t)(now / FRAME_MS));
        else if (P.ctl == C_RELOAD_ENDS_AT_ARM) c->r.late.on = false;
        if (p == HOST && m->rpc != R_STATUS) push_scope[m->ch] = phase_on && m->rpc != R_MERGE;
        if (p == HOST && (P.ctl != C_PUSH_COMMANDS_ONLY || kind_of(m->rpc) == WL3_MS_RPC_COMMAND)) {
            wl3_ms_ap_arm_facts a;
            memset(&a, 0, sizeof(a));
            a.host = true;
            a.in_phase = phase_on;
            a.standing = c->standing;
            a.kind = kind_of(m->rpc);
            a.zone = (uintptr_t)c->zone;
            a.zone_id = (uint32_t)c->zone;
            a.phase = 1;
            a.now_ms = (uint64_t)now;
            (void)wl3_ms_ap_on_counted(&c->r, &a);
        }
    }
    if (m->rpc == R_STATUS) return;
    c->last_seq = m->seq;
    c->last_kind = m->rpc;
    if (path_bearing(m->rpc)) c->last_move = m->arg;
    switch (m->rpc) {
    case R_LOOK: break;
    case R_PATH: add_action(c, A_WALK, WALK_MS + P.skew[p], end_square(p, m->ch, move), walk_cost(p)); break;
    case R_MELEE:
        add_action(c, A_WALK, WALK_MS + P.skew[p], end_square(p, m->ch, move), walk_cost(p));
        add_action(c, A_ATTACK, ATTACK_MS, 0, ATTACK_COST);
        break;
    case R_INTERACT:
        add_action(c, A_WALK, WALK_MS + P.skew[p], end_square(p, m->ch, move), walk_cost(p));
        add_action(c, A_INTERACT, INTERACT_MS, 0, INTERACT_COST);
        break;
    case R_ATTACK: add_action(c, A_ATTACK, ATTACK_MS, 0, ATTACK_COST); break;
    case R_RELOAD:
        c->coroutine = true;
        c->coroutine_from = (now / FRAME_MS + 1) * FRAME_MS;
        break;
    case R_WAIT_AMBUSH:
        /* the reaction's wait runs on top of the walk, which then resumes for what it had left */
        if (c->n < MAXA) {
            int left = c->n ? c->ends - now : 0;
            memmove(c->a + 1, c->a, sizeof(action) * (size_t)c->n);
            if (c->n) c->a[1].dur = left;
            c->a[0] = (action){A_WAIT, WAIT_MS, 0, 0};
            ++c->n;
            start_next(c);
        }
        break;
    case R_WARP:
        c->n = 0;
        c->square = c->last_known = m->arg;
        break;
    case R_AP_GRANT: c->ap += GRANT; break;
    case R_KILL_GRANT:
        if (p != HOST) c->ap += GRANT;
        break;
    case R_TURN_START: c->ap = START_AP; break;
    case R_TURN_END:
    case R_STATUS: break;
    case R_DOWN:
        c->n = 0;
        c->standing = false;
        break;
    case R_MERGE:
        c->n = 0;
        c->zone = 2;
        c->square = c->last_known = m->arg;
        break;
    }
}

/* ---- the host ---- */
static void host_send(int ch, const wl3_ms_wire *w) {
    const copy *c = &cp[HOST][ch];
    msg m;
    memset(&m, 0, sizeof(m));
    m.kind = M_CORRECTION;
    m.ch = ch;
    m.w = *w;
    m.host_seq = c->last_seq;
    m.host_swarps = c->swarps;
    for (int p = GA; p < PEERS; ++p) push(&down[p], m);
}
static wl3_ms_host_facts host_facts(const copy *c) {
    wl3_ms_host_facts f;
    memset(&f, 0, sizeof(f));
    f.count = c->r.count;
    f.idle = c->n == 0;
    f.standing = c->standing;
    f.in_fight = true;
    f.zone = (uintptr_t)c->zone;
    f.has_position = true;
    f.position[0] = (float)c->square;
    f.ap = c->ap;
    f.now_ms = (uint64_t)now;
    return f;
}
static void host_path_end(int ch) {
    copy *c = &cp[HOST][ch];
    wl3_ms_path_facts f;
    memset(&f, 0, sizeof(f));
    f.host = true;
    f.in_phase = phase_on;
    f.zone = (uintptr_t)c->zone;
    f.zone_id = (uint32_t)c->zone;
    f.phase = 1;
    f.now_ms = (uint64_t)now;
    if (wl3_ms_on_path_end(&c->r, &f).verdict != WL3_MS_PATH_ARMED) return;
    if (c->r.count == (uint32_t)sent_count[ch]) full_scope[ch] = 1;
    if (P.ctl == C_SEND_AT_PATH_END) {
        wl3_ms_host_facts h = host_facts(c);
        wl3_ms_host_outcome o;
        h.idle = true;
        o = wl3_ms_host_step(&c->r, &h, (uint32_t)(ch + 1));
        if (o.verdict == WL3_MS_HOST_SEND) host_send(ch, &o.w);
    }
}
static void host_due(int ch) {
    copy *c = &cp[HOST][ch];
    wl3_ms_host_facts f;
    wl3_ms_host_outcome o;
    if (!c->r.pending.armed || !c->standing) return; /* a downed copy's AI doesn't update: only the bound ends it */
    f = host_facts(c);
    o = wl3_ms_host_step(&c->r, &f, (uint32_t)(ch + 1));
    if (o.verdict == WL3_MS_HOST_SUPERSEDED) ++superseded;
    if (o.verdict == WL3_MS_HOST_SEND) host_send(ch, &o.w);
}

static void host_ap_due(int ch) {
    copy *c = &cp[HOST][ch];
    wl3_ms_ap_host_facts f;
    wl3_ms_ap_host_outcome o;
    msg m;
    if (!c->r.ap_due.armed || !c->standing || P.ctl == C_SEND_AT_PATH_END) return; /* n3's AP error would be repaired by the push */
    memset(&f, 0, sizeof(f));
    f.settled = P.ctl == C_PUSH_UNSETTLED || c->ready;
    f.standing = c->standing;
    f.in_fight = true;
    f.zone = (uintptr_t)c->zone;
    f.ap = c->ap;
    f.count = c->r.count;
    f.now_ms = (uint64_t)now;
    o = wl3_ms_ap_host_step(&c->r, &f, (uint32_t)(ch + 1));
    if (o.verdict != WL3_MS_AP_SEND) return;
    memset(&m, 0, sizeof(m));
    m.kind = M_AP_PUSH;
    m.ch = ch;
    m.w = o.w;
    m.host_seq = c->last_seq;
    ++pushes_sent;
    for (int p = GA; p < PEERS; ++p) push(&down[p], m);
}

/* ---- a guest ---- */
static int reported_apply;
static int ran_after(const copy *c, int seq_) {
    int n = 0;
    for (int i = 0; i < c->nran; ++i) n += c->ran[i] > seq_;
    return n;
}
static void guest_apply(int p, int ch, const wl3_ms_held *h) {
    copy *c = &cp[p][ch];
    wl3_ms_apply plan = wl3_ms_plan_apply(&h->w, fabsf((float)c->square - h->w.pos[0]), c->ap);
    /* I1 and I3: exactly the host copy's RPCs, and nothing newer, before the apply */
    if (c->last_seq > c->held_seq) {
        int newer = ran_after(c, c->held_seq);
        if (c->missed && newer == c->missed) ++coincidences;
        else if (c->missed && newer >= 1 && newer < c->missed) ++rejoin_rebases;
        else {
            if (P.ctl == C_NONE && reported_apply++ < 4)
                printf("  apply: scenario %d variant %d owner %d offset %d tie %d latencies %d/%d/%d skews %d/%d peer %d ch %d missed %d newer %d last %d "
                       "held %d kind %u down %d count %u\n",
                       P.scenario, P.variant, P.owner, P.offset, P.tie, P.lat[HOST], P.lat[GA], P.lat[GB], P.skew[GA], P.skew[GB], p, ch, c->missed, newer,
                       c->last_seq, c->held_seq, (unsigned)h->w.kind, h->down, h->w.count);
            ++violations[kind_of((rpc_kind)c->last_kind) == WL3_MS_RPC_COMMAND ? V_I1 : V_I3];
        }
    } else if (c->last_seq < c->held_seq && !c->missed)
        ++violations[V_I1];
    if (c->swarps > c->held_swarps) ++violations[V_I3];
    if (plan.move) {
        ++fired;
        position_fired += h->w.kind == WL3_MS_KIND_POSITION;
        c->square = (int)h->w.pos[0];
        if (P.ctl != C_NO_DRIFT_RESET) c->last_known = c->square;
        wl3_ms_on_applied(&c->r, &h->w, (uint64_t)now);
    } else if (plan.ap_delta)
        ++ap_only;
    c->ap += plan.ap_delta;
}
static void guest_due(int p, int ch) {
    copy *c = &cp[p][ch];
    wl3_ms_peer_facts f;
    wl3_ms_peer_outcome o;
    if (!c->r.held.held || !c->standing) return; /* no AI update: only the bound applies */
    f.count = P.ctl == C_NO_COUNT ? c->r.held.expect : c->r.count;
    f.idle = P.ctl == C_APPLY_AT_ARRIVAL || c->n == 0;
    f.in_fight = true;
    f.now_ms = (uint64_t)now;
    o = wl3_ms_guest_step(&c->r, &f);
    if (o.rebased_down) ++rebased_down;
    if (o.verdict == WL3_MS_PEER_APPLY) guest_apply(p, ch, &o.was);
    else if (o.verdict == WL3_MS_PEER_NEWER && o.cause == WL3_MS_CAUSE_TURN) ++turn_end_drops;
}
static void guest_receive(int p, const msg *m) {
    copy *c = &cp[p][m->ch];
    wl3_ms_arrival a = wl3_ms_peer_arrive(c->r.count, m->w.count);
    wl3_ms_arrival_outcome o;
    if (P.ctl == C_NO_COUNT) c->r.count = m->w.count;
    if (a == WL3_MS_ARRIVE_REBASE && P.ctl == C_NO_REBASE) {
        ++rebased;
        return;
    }
    if (a == WL3_MS_ARRIVE_STALE && P.ctl == C_NO_REBASE_DOWN) {
        ++stale;
        return;
    }
    if (a == WL3_MS_ARRIVE_STALE && P.ctl == C_DOWN_AT_ONCE) memset(c->r.ran, 0, sizeof(c->r.ran));
    o = wl3_ms_on_arrival(&c->r, &m->w, (uint64_t)now);
    rebased += o.rebased;
    if (o.verdict == WL3_MS_ARRIVAL_STALE) ++stale;
    else if (o.verdict == WL3_MS_ARRIVAL_WARPED) ++warp_drops;
    else {
        c->held_seq = m->host_seq;
        c->held_swarps = m->host_swarps;
    }
}
static void guest_ap_receive(int p, const msg *m) {
    copy *c = &cp[p][m->ch];
    wl3_ms_ap_arrival a = wl3_ms_ap_on_arrival(&c->r, &m->w, (uint64_t)now);
    pushes_replaced += a.replaced;
    push_rebases += a.rebased;
    c->ap_held_seq = m->host_seq;
}
static void report(int invariant);
static void guest_ap_due(int p, int ch) {
    copy *c = &cp[p][ch];
    wl3_ms_ap_peer_facts f;
    wl3_ms_ap_peer_outcome o;
    if (!c->r.ap_held.held || !c->standing) return;
    f.count = P.ctl == C_PUSH_AT_ARRIVAL || P.ctl == C_PUSH_NO_COUNT ? c->r.ap_held.w.count : c->r.count;
    f.zone_id = (uint32_t)c->zone;
    f.settled = P.ctl == C_PUSH_AT_ARRIVAL || c->ready;
    f.in_fight = true;
    o = wl3_ms_ap_guest_step(&c->r, &f);
    if (o.verdict == WL3_MS_AP_PEER_COUNT && o.first_wait) ++push_waits;
    if (o.verdict != WL3_MS_AP_PEER_APPLY) return;
    if (c->missed) ++push_rejoins;
    else if (c->last_seq != c->ap_held_seq || c->n || c->coroutine) report(V_I8);
    c->ap += wl3_ms_plan_apply(&o.was.w, 0.0f, c->ap).ap_delta;
    ++pushes_applied;
}
static void scripted_warp(int p, const msg *m) {
    copy *c = &cp[p][m->ch];
    c->n = 0;
    c->square = c->last_known = m->arg;
    ++c->swarps;
    if (P.ctl == C_NO_WARP_DROP) return;
    if (wl3_ms_on_scripted_warp(&c->r, p == HOST).verdict == WL3_MS_WARP_DROPPED_HELD) ++warp_drops;
}
static bool reload_listed(const copy *c) {
    for (int i = 0; i < c->n; ++i)
        if (c->a[i].kind == A_RELOAD) return true;
    return false;
}
/* Each standing copy's AI update: the frame's settled state for an AP push, once per step. */
static void ai_updates(void) {
    for (int p = 0; p < PEERS; ++p)
        for (int ch = 0; ch < CHARS; ++ch) {
            copy *c = &cp[p][ch];
            bool waited = c->r.late.on;
            wl3_ms_late_add_facts f;
            if (!c->standing) continue;
            f.frame = (uint32_t)(now / FRAME_MS);
            f.listed = reload_listed(c);
            f.list_settled = c->n == 0;
            c->ready = wl3_ms_late_add_step(&c->r, &f);
            if (P.ctl == C_RELOAD_UNWAITED) c->ready = c->n == 0;
            if (P.ctl == C_RELOAD_TWO_FRAMES && c->r.late.on && c->r.late.quiet >= 2) {
                c->r.late.on = false;
                c->ready = c->n == 0;
            }
            if (waited && !c->r.late.on) {
                if (f.listed) ++late_listed;
                else ++late_quiet;
            }
        }
}
/* TryStartReload's next step, after the frame's AI updates: once its RPC's frame has passed and the copy's newest action
 * isn't a walk, AIBehaviour.Clear and, for a ranged weapon (scenario 14 bit 4 clear), the reload. */
static void coroutines(void) {
    if (now % FRAME_MS) return;
    for (int p = 0; p < PEERS; ++p)
        for (int ch = 0; ch < CHARS; ++ch) {
            copy *c = &cp[p][ch];
            if (!c->coroutine || now < c->coroutine_from || !c->standing || (c->n && c->a[c->n - 1].kind == A_WALK)) continue;
            c->coroutine = false;
            c->n = 0;
            if (!(P.scenario == 14 && (P.variant & 4))) add_action(c, A_RELOAD, RELOAD_MS, 0, RELOAD_COST);
        }
}
static void deliver(int p) {
    msg *m;
    while ((m = peek(&down[p])) != NULL && m->at <= now) {
        msg copy_of = *m;
        pop(&down[p]);
        ++events;
        if (copy_of.kind == M_RPC) run_rpc(p, &copy_of);
        else if (copy_of.kind == M_SWARP) scripted_warp(p, &copy_of);
        else if (copy_of.kind == M_AP_PUSH) {
            if (p != HOST) guest_ap_receive(p, &copy_of);
        } else if (p != HOST)
            guest_receive(p, &copy_of);
    }
}
static void commands(void) {
    msg *m;
    for (int p = GA; p < PEERS; ++p)
        while ((m = peek(&up[p])) != NULL && m->at <= now) {
            msg c = *m;
            pop(&up[p]);
            ++events;
            if (P.scenario == 6 && P.variant >= 4) continue; /* the queue refused the held move: no RPC */
            server_send((rpc_kind)c.arg, c.ch, c.seq);
        }
}
/* The owner issues its next move once its own copy is idle (back to back), after owner_delay. */
static void owners(void) {
    for (int ch = 0; ch < CHARS; ++ch) {
        int o = ch == X ? P.owner : GB;
        copy *c = &cp[o][ch];
        if (owner_moves[ch] >= moves_wanted[ch] || c->n || owner_next[ch] >= 0 || c->last_move != owner_moves[ch]) continue;
        owner_next[ch] = now + owner_delay;
    }
    for (int ch = 0; ch < CHARS; ++ch) {
        int o = ch == X ? P.owner : GB;
        if (owner_next[ch] < 0 || owner_next[ch] > now) continue;
        owner_next[ch] = -1;
        ++owner_moves[ch];
        ++events;
        if (o == HOST) server_send(R_PATH, ch, owner_moves[ch]);
        else {
            msg m;
            memset(&m, 0, sizeof(m));
            m.ch = ch;
            m.arg = R_PATH;
            m.seq = owner_moves[ch];
            push(&up[o], m);
            up[o].q[(up[o].head + up[o].n - 1) % MAXQ].at = now + P.lat[o] + (P.scenario == 6 ? (P.variant & 3) * 700 : 0);
        }
    }
}
static void scheduled(void) {
    for (int i = 0; i < schedules; ++i)
        if (scheduled_at[i] == now) {
            scheduled_at[i] = -1;
            ++events;
            if (scheduled_kind[i] < 0) server_warp(scheduled_ch[i], scheduled_arg[i]);
            else server_send((rpc_kind)scheduled_kind[i], scheduled_ch[i], scheduled_arg[i]);
        }
}
static void bounds(void) {
    if (P.ctl == C_NO_SWEEP) return;
    for (int p = 0; p < PEERS; ++p)
        for (int ch = 0; ch < CHARS; ++ch) {
            (void)wl3_ms_expire(&cp[p][ch].r, (uint64_t)now);
            (void)wl3_ms_ap_expire(&cp[p][ch].r, (uint64_t)now);
        }
}
static int next_time(void) {
    int t = LIMIT_MS + 1;
#define AT(x)                                                                                                             \
    do {                                                                                                                  \
        int x_ = (x);                                                                                                     \
        if (x_ > now && x_ < t) t = x_;                                                                                   \
    } while (0)
    for (int p = 0; p < PEERS; ++p) {
        if (down[p].n) AT(peek(&down[p])->at);
        if (up[p].n) AT(peek(&up[p])->at);
        for (int ch = 0; ch < CHARS; ++ch) {
            const copy *c = &cp[p][ch];
            if (c->n) AT(c->ends);
            if (c->r.held.held) AT((int)c->r.held.arrived_ms + (int)WL3_MS_HOLD_MS);
            if (c->r.pending.armed) AT((int)c->r.pending.armed_ms + (int)WL3_MS_PENDING_MS);
            if (c->r.ap_due.armed) AT((int)c->r.ap_due.armed_ms + (int)WL3_MS_PENDING_MS);
            if (c->coroutine || c->r.late.on) AT((now / FRAME_MS + 1) * FRAME_MS); /* the next frame's AI update */
        }
    }
    for (int ch = 0; ch < CHARS; ++ch)
        if (owner_next[ch] >= 0) AT(owner_next[ch]);
    for (int i = 0; i < schedules; ++i) AT(scheduled_at[i]);
#undef AT
    return t;
}
/* Something a step made due in the same millisecond (a zero latency, an action that starts and ends at once). */
static bool due_now(void) {
    for (int p = 0; p < PEERS; ++p) {
        if ((down[p].n && peek(&down[p])->at <= now) || (up[p].n && peek(&up[p])->at <= now)) return true;
        for (int ch = 0; ch < CHARS; ++ch)
            if (cp[p][ch].n && cp[p][ch].ends <= now) return true;
    }
    for (int ch = 0; ch < CHARS; ++ch)
        if (owner_next[ch] == now) return true;
    for (int i = 0; i < schedules; ++i)
        if (scheduled_at[i] == now) return true;
    return false;
}
static void completions(void) {
    for (int p = 0; p < PEERS; ++p)
        for (int ch = 0; ch < CHARS; ++ch)
            while (cp[p][ch].n && cp[p][ch].ends <= now) {
                ++events;
                complete_action(p, ch);
            }
}
static void step(void) {
    if (P.tie) completions();
    for (int p = 0; p < PEERS; ++p) deliver(p);
    if (!P.tie) completions();
    commands();
    scheduled();
    ai_updates();
    for (int ch = 0; ch < CHARS; ++ch) {
        host_due(ch);
        host_ap_due(ch);
        guest_due(GA, ch);
        guest_ap_due(GA, ch);
        guest_due(GB, ch);
        guest_ap_due(GB, ch);
    }
    coroutines();
    bounds();
    owners();
}

/* ---- one case ---- */
static void reset_case(void) {
    memset(down, 0, sizeof(down));
    memset(up, 0, sizeof(up));
    memset(cp, 0, sizeof(cp));
    for (int p = 0; p < PEERS; ++p) {
        down[p].latency = P.lat[p];
        up[p].latency = P.lat[p];
        for (int ch = 0; ch < CHARS; ++ch) {
            cp[p][ch].ap = START_AP;
            cp[p][ch].zone = 1;
            cp[p][ch].standing = true;
            cp[p][ch].square = cp[p][ch].last_known = 10 * (ch + 1);
        }
    }
    now = seq = schedules = 0;
    memset(sent_count, 0, sizeof(sent_count));
    memset(full_scope, 0, sizeof(full_scope));
    memset(walk_scope, 0, sizeof(walk_scope));
    memset(turn_scope, 0, sizeof(turn_scope));
    memset(ap_scope, 0, sizeof(ap_scope));
    memset(swarp_after_last, 0, sizeof(swarp_after_last));
    memset(push_scope, 0, sizeof(push_scope));
    memset(missing, 0, sizeof(missing));
    phase_on = true;
    owner_delay = 0;
    for (int ch = 0; ch < CHARS; ++ch) {
        owner_next[ch] = -1;
        owner_moves[ch] = 0;
        moves_wanted[ch] = 0;
    }
}
static void schedule(int at, int kind, int ch, int arg) {
    if (schedules >= 4) return;
    scheduled_at[schedules] = at < 1 ? 1 : at;
    scheduled_kind[schedules] = kind;
    scheduled_ch[schedules] = ch;
    scheduled_arg[schedules++] = arg;
}
/* When the host's copy of X ends its first walk: the scenarios' events are placed around it. */
static int host_walk_end(void) { return P.lat[HOST] + WALK_MS; }
static void setup(void) {
    int first = P.scenario == 2 ? R_MELEE : P.scenario == 3 ? R_INTERACT : R_PATH;
    reset_case();
    P.divergence = P.variant & 3;
    switch (P.scenario) {
    case 1: /* back-to-back moves by X's owner */
    case 6: /* the second one held by the queue, or refused */
        if (P.scenario == 6) P.divergence = 1;
        moves_wanted[X] = 2;
        owner_moves[X] = 1;
        owner_delay = P.offset < 0 ? 0 : P.offset % 60;
        server_send(R_PATH, X, 1);
        break;
    case 2:
    case 3: server_send((rpc_kind)first, X, 1); break;
    case 4: /* an overwatch reaction lands mid-walk */
        server_send(R_PATH, X, 1);
        schedule(1 + (P.offset + 500) % (host_walk_end() + 200), R_WAIT_AMBUSH, X, 0);
        break;
    case 5: { /* a counted Mob event around the path's end */
        static const int events_of[] = {R_WARP, R_AP_GRANT, R_TURN_START, R_DOWN, R_MERGE};
        rpc_kind k = (rpc_kind)events_of[P.variant % 5];
        P.divergence = P.variant >= 5 ? 3 : 0;
        server_send(R_PATH, X, 1);
        schedule(host_walk_end() + P.offset, k, X, k == R_WARP || k == R_MERGE ? 999 : 0);
        break;
    }
    case 7: /* guest B missed the first m RPCs (a rejoin), with or without a newer command in flight at the send */
        missing[GB] = 1 + (P.variant & 1);
        P.divergence = 1;
        server_send(R_LOOK, X, 0);
        server_send(R_PATH, X, 1);
        if (P.variant & 2) schedule(host_walk_end() + P.offset, R_PATH, X, 2);
        break;
    case 9: /* two players' characters move in the same host frame */
        server_send(R_PATH, X, 1);
        server_send(R_PATH, Y, 1);
        if (P.variant & 4) schedule(host_walk_end() + P.offset, R_PATH, Y, 2);
        break;
    case 10: { /* the turn ends around the walk's end: scheduled, or inside the host copy's own path end (Auto End Turn), with a
                * deferred Prepare's attack after it, and the next turn starting soon after */
        int turn_end = P.variant & 4 ? host_walk_end() : host_walk_end() + P.offset;
        server_send(R_PATH, X, 1);
        if (!(P.variant & 4)) {
            schedule(turn_end, R_TURN_END, X, 0);
            if (P.variant & 8) schedule(turn_end + 1 + (P.offset + 500) % 97, R_ATTACK, X, 0);
        }
        /* once every copy has finished the walk and any attack (a copy still acting at its turn's start would charge it after
         * the start set its AP, on any build) */
        if (P.variant & 16)
            schedule((turn_end > host_walk_end() ? turn_end : host_walk_end()) + 350 + ATTACK_MS + (P.offset + 500) % 457, R_TURN_START, X, 0);
        /* the turn's start sent just before the host's own client has run the window's last RPC and sent its correction,
         * so every guest counts the start first */
        if (P.variant & 32) schedule((P.variant & 8 ? turn_end + 1 + (P.offset + 500) % 97 : turn_end) + P.lat[HOST] - 1, R_TURN_START, X, 0);
        break;
    }
    case 11: /* a scripted warp around the path's end */
        server_send(R_PATH, X, 1);
        schedule(host_walk_end() + P.offset, -1, X, 777);
        break;
    case 12: /* guest B's count is above the host's (an earlier session), then a walk, and another once the first
              * correction has applied everywhere; with bit 8 B is ahead by 2 and an AP grant runs just before that walk
              * (bit 4 clear) or during it, so a count left ahead after the rebase down finds a recent RPC and drops the
              * walk's correction as stale */
        cp[GB][X].r.count = P.variant & 8 ? 2 : 5;
        server_send(R_PATH, X, 1);
        if (P.variant & (4 | 8)) schedule(host_walk_end() + 4000, R_PATH, X, 2);
        if (P.variant & 8) schedule(host_walk_end() + (P.variant & 4 ? 4100 : 3900), R_AP_GRANT, X, 0);
        break;
    case 13: /* an attack, whose kill grants AP (bit 16: none; bit 8: an ordinary Mob.RpcAddActionPoints instead of the
              * host-first clientOnly one); bit 1: guest B's copy skips the attack's charge; bit 2: a look-at, bit 4 a second
              * attack, at the event time; bit 32: guest B missed the attack (a rejoin) */
        P.divergence = 0;
        if (P.variant & 32) missing[GB] = 1;
        if (P.ctl == C_GUEST_AHEAD) cp[GB][X].r.count = 5;
        server_send(R_ATTACK, X, 0);
        if (P.variant & 2) schedule(P.lat[HOST] + ATTACK_MS + P.offset, R_LOOK, X, 0);
        if (P.variant & 4) schedule(P.lat[HOST] + ATTACK_MS + P.offset, R_ATTACK, X, 0);
        break;
    case 14: { /* a reload (bit 1: at the event time around the end of a walk, so on a copy still walking its add waits for
                * the walk's end; bit 2: a look-at between the reload's RPC and its add; bit 4: a weapon that isn't ranged,
                * so nothing is listed) */
        int reload_at = P.variant & 1 ? host_walk_end() + P.offset / 2 : 0;
        P.divergence = 0;
        if (P.variant & 1) server_send(R_PATH, X, 1);
        if (reload_at <= 0) server_send(R_RELOAD, X, 0);
        else schedule(reload_at, R_RELOAD, X, 0);
        if (P.variant & 2) schedule((reload_at > 0 ? reload_at : 0) + (P.offset + 500) % 37, R_LOOK, X, 0);
        break;
    }
    }
}
static int reported[INVARIANTS];
static void report(int invariant) {
    ++violations[invariant];
    if (P.ctl != C_NONE || reported[invariant]++ >= 3) return;
    printf("  %s: scenario %d variant %d owner %d offset %d tie %d latencies %d/%d/%d skews %d/%d\n", invariant_name[invariant], P.scenario, P.variant,
           P.owner, P.offset, P.tie, P.lat[HOST], P.lat[GA], P.lat[GB], P.skew[GA], P.skew[GB]);
    for (int ch = 0; ch < CHARS; ++ch)
        for (int p = 0; p < PEERS; ++p)
            printf("    ch %d peer %d: square %d ap %d count %u last %d held %d pending %d known %d push held %d (count %u) armed %d\n", ch, p,
                   cp[p][ch].square, cp[p][ch].ap, cp[p][ch].r.count, cp[p][ch].last_seq, cp[p][ch].r.held.held, cp[p][ch].r.pending.armed,
                   cp[p][ch].last_known, cp[p][ch].r.ap_held.held, cp[p][ch].r.ap_held.w.count, cp[p][ch].r.ap_due.armed);
}
static void quiescence_checks(void) {
    for (int ch = 0; ch < CHARS; ++ch) {
        const copy *h = &cp[HOST][ch];
        for (int p = GA; p < PEERS; ++p) {
            const copy *g = &cp[p][ch];
            if (g->r.held.held || h->r.pending.armed || h->r.ap_due.armed) report(V_I5);
            if (push_scope[ch] && h->standing && g->standing && (g->ap != h->ap || g->r.ap_held.held)) report(V_I9);
            if (g->square != g->last_known && g->standing) report(V_I7);
            if (swarp_after_last[ch]) continue;
            if (full_scope[ch] && (g->square != h->square || g->ap != h->ap)) report(V_I4);
            else if (!full_scope[ch] && turn_scope[ch] && (g->square != h->square || (ap_scope[ch] && g->ap != h->ap))) report(V_I4);
        }
    }
}
static void run_case(void) {
    setup();
    ++cases;
    while (now <= LIMIT_MS) {
        int again = 0;
        do step();
        while (due_now() && ++again < 100);
        int t = next_time();
        if (t > LIMIT_MS) break;
        now = t;
    }
    quiescence_checks();
}

/* ---- sweeps ---- */
typedef struct {
    const int *lat, *host, *skew_a, *skew_b;
    int lats, hosts, skews, step_ms;
} sweep_size;
static const int latencies[] = {0, 1, 7, 33, 120, 400, 1500};
static const int host_delays[] = {1, 16, 33};
static const int skews_a[] = {-250, -50, 0, 50, 250, 0, 250, -250}, skews_b[] = {-250, -50, 0, 50, 250, 250, -250, 0};
static const int short_latencies[] = {0, 33, 1500}, short_hosts[] = {1, 33};
/* the full sweep: every latency pair, host delay and skew pair; the event time every 79 ms (a prime, so the event
 * lands on every phase of the walks' and channels' timing) */
static const sweep_size full = {latencies, host_delays, skews_a, skews_b, 7, 3, 8, 79};
static const sweep_size brief = {short_latencies, short_hosts, skews_a + 2, skews_b + 2, 3, 2, 4, 157};
typedef struct {
    int scenario, variants;
    bool swept; /* has an injected event time to sweep */
} scenario_row;
static const scenario_row scenarios[] = {{1, 4, true},  {2, 8, false},  {3, 4, false},  {4, 4, true},   {5, 10, true}, {6, 8, true},
                                         {7, 4, true},  {9, 8, true},   {10, 48, true}, {11, 4, true}, {12, 16, false}, {13, 64, true},
                                         {14, 8, true}};
static void sweep_scenario(const scenario_row *s, const sweep_size *z) {
    for (int la = 0; la < z->lats; ++la)
        for (int lb = 0; lb < z->lats; ++lb)
            for (int hd = 0; hd < z->hosts; ++hd)
                for (int sk = 0; sk < z->skews; ++sk)
                    for (int v = 0; v < s->variants; ++v)
                        for (int owner = HOST; owner <= GA; ++owner)
                            for (int tie = 0; tie < 2; ++tie)
                                for (int off = -500; off <= (s->swept ? 700 : -500); off += z->step_ms) {
                                    P.scenario = s->scenario;
                                    P.variant = v;
                                    P.owner = owner;
                                    P.offset = off;
                                    P.tie = tie;
                                    P.lat[HOST] = z->host[hd];
                                    P.lat[GA] = z->lat[la];
                                    P.lat[GB] = z->lat[lb];
                                    P.skew[HOST] = 0;
                                    P.skew[GA] = z->skew_a[sk];
                                    P.skew[GB] = z->skew_b[sk];
                                    run_case();
                                }
}
static int failures;
/* The full rules over every scenario: no violation; the counted exceptions are reported. */
static void full_rules(void) {
    memset(violations, 0, sizeof(violations));
    coincidences = rejoin_rebases = turn_end_drops = warp_drops = fired = ap_only = stale = rebased = superseded = rebased_down = position_fired = 0;
    pushes_sent = pushes_applied = push_waits = pushes_replaced = push_rebases = push_rejoins = late_listed = late_quiet = 0;
    P.ctl = C_NONE;
    for (size_t i = 0; i < sizeof(scenarios) / sizeof(scenarios[0]); ++i) sweep_scenario(&scenarios[i], &full);
    for (int v = 0; v < INVARIANTS; ++v)
        if (violations[v]) {
            printf("FAIL combat_move_sync_race: the full rules break %s in %d cases\n", invariant_name[v], violations[v]);
            ++failures;
        }
    if (!coincidences || !rejoin_rebases || !turn_end_drops || !warp_drops || !fired || !ap_only || !stale || !rebased || !superseded || !rebased_down ||
        !position_fired) {
        printf("FAIL combat_move_sync_race: a path the sweep must reach never occurred (rejoin count matches %d, rejoin rebases %d, turn-end drops %d, "
               "scripted-warp drops %d, moving applies %d, AP-only applies %d, stale %d, rebased %d, superseded %d, rebased down %d, position-only "
               "applies %d)\n",
               coincidences, rejoin_rebases, turn_end_drops, warp_drops, fired, ap_only, stale, rebased, superseded, rebased_down, position_fired);
        ++failures;
    }
    if (!pushes_sent || !pushes_applied || !push_waits || !pushes_replaced || !push_rebases || !push_rejoins || !late_listed || !late_quiet) {
        printf("FAIL combat_move_sync_race: an AP push path the sweep must reach never occurred (sent %d, applied %d, waited for the count %d, "
               "replaced %d, rebased %d, applied after a rejoin %d, reload waits ended by the listed reload %d, by settled frames %d)\n",
               pushes_sent, pushes_applied, push_waits, pushes_replaced, push_rebases, push_rejoins, late_listed, late_quiet);
        ++failures;
    }
}
/* Each control must break its invariant somewhere in a short sweep of the scenarios. */
static void controls(void) {
    static const struct {
        control c;
        int invariant;
    } expect[] = {{C_APPLY_AT_ARRIVAL, V_I4}, {C_NO_COUNT, V_I1},        {C_NO_COUNT, V_I3},      {C_SEND_AT_PATH_END, V_I4}, {C_NO_REBASE, V_I4},
                  {C_MOB_UNCOUNTED, V_I3},   {C_NO_WARP_DROP, V_I3},    {C_NO_DRIFT_RESET, V_I7}, {C_NO_SWEEP, V_I5},        {C_NO_TURN_END_ARM, V_I4},
                  {C_NO_REBASE_DOWN, V_I4},  {C_DOWN_AT_ONCE, V_I1},       {C_STATUS_COUNTED, V_I4}, {C_PUSH_AT_ARRIVAL, V_I8},
                  {C_PUSH_NO_COUNT, V_I8},   {C_PUSH_UNSETTLED, V_I9},     {C_PUSH_COMMANDS_ONLY, V_I9}, {C_RELOAD_UNWAITED, V_I8},
                  {C_RELOAD_UNWAITED, V_I9}, {C_RELOAD_ENDS_AT_ARM, V_I9}, {C_GUEST_AHEAD, V_I9}, {C_RELOAD_TWO_FRAMES, V_I8}};
    for (size_t e = 0; e < sizeof(expect) / sizeof(expect[0]); ++e) {
        memset(violations, 0, sizeof(violations));
        P.ctl = expect[e].c;
        for (size_t i = 0; i < sizeof(scenarios) / sizeof(scenarios[0]); ++i) sweep_scenario(&scenarios[i], &brief);
        if (!violations[expect[e].invariant]) {
            printf("FAIL combat_move_sync_race: %s doesn't break %s\n", control_name[expect[e].c], invariant_name[expect[e].invariant]);
            ++failures;
        }
    }
}

int main(void) {
    unsigned long long full_cases, full_events;
    int counts[11], push_counts[8];
    setvbuf(stdout, NULL, _IONBF, 0);
    full_rules();
    full_cases = cases;
    full_events = events;
    counts[0] = fired;
    counts[1] = position_fired;
    counts[2] = ap_only;
    counts[3] = stale;
    counts[4] = rebased;
    counts[5] = rebased_down;
    counts[6] = superseded;
    counts[7] = coincidences;
    counts[8] = turn_end_drops;
    counts[9] = warp_drops;
    counts[10] = rejoin_rebases;
    push_counts[0] = pushes_sent;
    push_counts[1] = pushes_applied;
    push_counts[2] = push_waits;
    push_counts[3] = pushes_replaced;
    push_counts[4] = push_rebases;
    push_counts[5] = push_rejoins;
    push_counts[6] = late_listed;
    push_counts[7] = late_quiet;
    controls();
    if (failures) return 1;
    printf("PASS combat_move_sync_race: %llu cases (%llu events) of back-to-back moves, a melee walk, an interaction, an overwatch reaction, five "
           "counted Mob events, a status effect's tick at a melee walk's attack, a held or refused move, a rejoin, two characters, a turn end around the walk's end (scheduled or inside the host's "
           "path end, with a deferred Prepare's attack and the next turn's start, after the walks or racing the window's last correction), a scripted warp and a guest ahead from an earlier session, swept over latencies, host "
           "delays, walk skews, event times, owners and same-millisecond order, every transition through the shell's record: I1, I3, I4, I5 and I7 "
           "hold (applies that moved a copy %d, of them position only %d, AP only %d, stale %d, rebased %d, rebased down %d, superseded on the host "
           "%d; rejoin artifacts, all converging within I4: missed m and ran m newer, matching the count, %d, missed m and ran fewer newer, "
           "rebasing, %d; corrections dropped by a turn end %d, by a scripted warp %d); an attack whose kill grants AP (host-first or "
           "ordinary), a skipped charge, a look-at or second attack after it, and a reload whose action is listed a frame late, after a "
           "walk, with a look-at before its add or with nothing to list: I8 and I9 hold (AP pushes sent %d, applied %d, waited for "
           "the count %d, replaced %d, rebased %d, applied after a rejoin %d; reload waits ended by the listed reload %d, by settled "
           "frames %d); each of the %d controls breaks its invariant (%llu more cases)\n",
           full_cases, full_events, counts[0], counts[1], counts[2], counts[3], counts[4], counts[5], counts[6], counts[7], counts[10], counts[8],
           counts[9], push_counts[0], push_counts[1], push_counts[2], push_counts[3], push_counts[4], push_counts[5], push_counts[6], push_counts[7],
           CONTROLS - 1, cases - full_cases);
    return 0;
}
