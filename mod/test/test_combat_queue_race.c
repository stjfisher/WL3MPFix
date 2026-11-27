/* combat_queue over every ordering of its messages: an explicit-state search with the production core
 * (combat_queue_logic.c, its tick included), the host H and guests A and B, and FIFO channels A->H, B->H, H->A, H->B and
 * H->H (the host's own client's RPC queue, which carries each command's action to the host's copy). The model keeps only
 * the world: what the host's copy and the guests do, the kind of each action it adds, and the answers to the tick's
 * questions (combat_queue.c's queued_reason, observe_running, hold_listed, record_free and record_recheck over that
 * world); admission, the move check, whose an added action is (wl3_cq_on_added) and every tick decision are the core's.
 * A conversation's wait comes as the game sends it: its handler's RPC reaches the issuer's peer, which sends the wait's
 * command back, and the host's copy adds the wait to the NPC for that character; it stays listed until the conversation
 * ends. A guest learns the phase from the host's phase message, issues its clicks only while it acts in its view, counts
 * every held send and keeps the counts still open. A member's End Turn reaches the host behind its other commands (the
 * host's own at once), where combat_phase asks the core whether it waits (wl3_cq_defer_end) and the tick's END effect
 * runs it later; time passes for the held moves and mods only, at a tick where every held change's wait has run out.
 *
 * Invariants, at every state: (I1) while the phase runs, at most one player command's action (a conversation's wait
 * counting as its character's) is on its way to or on the host's copy, and no command starts while another player
 * command's action is listed there; (I2) no command starts while a host-AI attack is on the host's copy, and the queue
 * starts none for a character that isn't free (one that walks, or acts); (I3) an issuer gets at most one terminal
 * verdict per command, and each command the host judged in its phase gets exactly one by the end; the verdict's count is
 * the one the issuer gave it; the issuer's open counts are exactly its clicks in its phase view still without a terminal
 * verdict; (I4, in the scenarios with the issuer's gate, scenario.gate: a click waits while its character has open
 * counts, as the shell's gates make it; the other scenarios explore the orderings without the gate as well) no click is
 * issued while that character has an open click in the same view; (I6)
 * the phase proceeds only once nothing runs; (I5) a member's End Turn takes effect only once none of its commands is
 * queued, running or on the host's copy, none of its changes is held and none of its characters still acts there (but at
 * the settle bound, after a tick where time has passed), never twice, and no command of an ended member starts; at the
 * end no End Turn waits; (I7) a move runs only while its character has no command (a record, or a hold a merge carried
 * in, which the model has none of), and while the phase runs never for an ended member nor, at its arrival, for a member
 * whose End Turn waits, for which it isn't held either (a move held before that End Turn runs once its command has
 * finished); a move for a character with a command is held, run
 * once the command has finished and refused once its wait has run out; the host refuses a move otherwise only for an
 * ended or ending member or a character whose earlier move is still held; a held mod is never refused; every held change
 * is for a character with a command; and at the end none is held, each mod has been fitted once and each move's guard
 * released. A member's End Turn reaches combat_phase's member_request, which asks wl3_phase_end_waits_for_commands
 * whether the end may wait; its disconnect ends it directly, as combat_phase does. The game's end-of-turn Prepare isn't a command (it fires at
 * once, as in the base game): its attack reaches the host's copy as a host-AI attack does here, a hold that I2 covers
 * once it is listed, so the model's host-AI attacks stand for it.
 * An overwatch that has set its ambush no longer counts as
 * acting. The timing assumption the arming grace rests on (the grace has passed only once the host's own client has run
 * the command's RPC) holds in every scenario but the late one, where the grace may pass first; likewise a conversation's
 * own action stays listed until its wait has landed (AIAction_Interact waits for the interactable) in every scenario but
 * the late-wait one. There the next command can start before the late action lands, and the two can then be on the
 * host's copy at once; I1 is checked at each start only, the late action's hold keeping any further command from starting
 * while it is listed, and I6 and I7 count only what is listed or recorded. Each negative control must find a violation:
 * the grace passing first with the counts above unchanged (I1/I6), clearing all of a character's open counts on any
 * verdict (I3's open-count check, I4; with and without the gate), ignoring holds (I2, or I6 with a reaction still on
 * the host's copy), running a held move at once (I7), running a held move whose member has ended (I7), ending a member
 * at its End Turn whatever it has queued (I5), and a waiting End Turn that doesn't wait for its character to settle
 * (I5). */
#include "../src/features/combat_queue_logic.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { HOST = 0, GUEST_A = 1, GUEST_B = 232 };
enum { H1, A1, A2, B1, CHARS };
static const int owner_of[CHARS] = {HOST, GUEST_A, GUEST_A, GUEST_B};
static const uint32_t net_of[CHARS] = {11, 21, 22, 31};
enum { GA, GB, GUESTS };
static int guest_of_char(int c) { return c == A1 || c == A2 ? GA : c == B1 ? GB : -1; }
static int guest_faction(int g) { return g == GA ? GUEST_A : GUEST_B; }

enum { M_CMD = 1, M_MOVE, M_STARTED, M_DROPPED, M_REFUSED, M_MOVED, M_PHASE, M_ADD, M_TALK, M_WAIT, M_END, M_MOD };
/* No padding: the search hashes and compares the world's bytes, and an initializer leaves padding unset. */
typedef struct {
    uint8_t kind, c, token, reason; /* M_ADD: reason is the action's wl3_cq_added_kind */
    uint32_t count;
    uint8_t running, ended, ambush, talk; /* M_CMD and M_ADD: a conversation's click and its own action */
} msg;
_Static_assert(sizeof(msg) == 12, "msg has padding");
#define QLEN 8
typedef struct {
    msg m[QLEN];
    uint8_t n;
} chan;
#define TOKENS 12
#define ENEMY_ACTIONS 4
#define LATE_HOLD 100u
#define TALK_HOLD 200u
#define NPC_NET 98u

/* A guest's script: clicks of held commands (S_TALK starts a conversation), moves, mods fitted from the inventory, a
 * script's held send (counted, never blocked or gated), and a move sent after the guest's End Turn while its view still
 * shows it acting (S_LATE_MOVE). */
enum { S_NONE, S_CLICK, S_MOVE, S_SCRIPT, S_TALK, S_MOD, S_LATE_MOVE };
enum { TALK_NONE, TALK_SENT, TALK_LISTED, TALK_OVER };
/* game_refuses: 1 the game's handler adds no action, 2 the game's re-check refuses it at release. */
typedef struct {
    uint8_t kind, c, game_refuses, ambush;
} step;
#define STEPS 4
enum { MUTANT_NONE, MUTANT_CLEAR_ANY = 2, MUTANT_HOLDS_IGNORED, MUTANT_CHANGE_AT_ONCE, MUTANT_END_AT_ONCE, MUTANT_ENDED_MOVE_RUNS, MUTANT_UNSETTLED };
typedef struct {
    const char *name;
    step guest[GUESTS][STEPS];
    uint8_t host_clicks, reactions, death, disconnect, gate;
    uint8_t mutant;
    uint8_t end_any;    /* the members (slot bits) whose End Turn may come at any point, twice; the others' once they're done */
    uint8_t fight_over; /* the fight may end at any point */
    uint8_t late;       /* the arming grace may pass before the command's RPC lands: 1 counting as described, 2 counting as usual */
    uint8_t walk;       /* a move that passes makes its character walk, so it isn't free until it stops */
    uint8_t talk;       /* a conversation's own action stays until its wait lands: 1 yes, 2 it may end first */
} scenario;

typedef struct {
    bool view;
    uint8_t view_ended, next, guard[CHARS];
    wl3_cq_counts sent;
    wl3_cq_blocks blocks;
} guest_side;
typedef struct {
    /* host */
    wl3_phase phase;
    wl3_cq_queue q;
    wl3_cq_counts counts[GUESTS];
    uint8_t standing[CHARS], state[CHARS], actions[CHARS], walking[CHARS];
    uint8_t enemy_live[ENEMY_ACTIONS], enemy_next, reactions_left, host_clicks_left, death_left, disconnect_left, fight_over_left;
    bool disconnected;
    chan to_host[GUESTS], to_guest[GUESTS], local;
    uint8_t rec_token[64], rec_guest[64]; /* by record id: the issuing command's token, and 1 + its guest (0 the host) */
    uint8_t talk, talk_char, talk_record; /* the conversation's wait (TALK_*), whose, and the record credited */
    uint8_t end_sent[WL3_PHASE_SLOTS], end_runs[WL3_PHASE_SLOTS]; /* End Turns sent, and taken effect, per member */
    /* guests */
    guest_side g[GUESTS];
    /* the record of truth */
    uint8_t tokens, token_guest[TOKENS], token_char[TOKENS], token_refused[TOKENS], token_ambush[TOKENS], token_talk[TOKENS], terminal[TOKENS],
        judged[TOKENS], in_view[TOKENS], moved[TOKENS], fitted[TOKENS], token_mod[TOKENS];
    uint32_t token_count[TOKENS];
    uint16_t outstanding[GUESTS]; /* tokens of clicks in the issuer's view without a terminal verdict */
} world;

static const scenario *sc;
/* What a scenario must reach for its orderings to cover what it was written for. */
enum {
    REACH_LATE_HOLD = 1, REACH_AMBUSH_DONE = 2, REACH_BESIDE_AMBUSH = 4, REACH_WALK_QUEUED = 8, REACH_WALK_STARTED = 16, REACH_FREE_PAST_WALKING = 32,
    REACH_TALK_CREDITED = 64, REACH_TALK_HELD = 128, REACH_END_DEFERRED = 256, REACH_END_TWICE = 512, REACH_MOVE_HELD = 1024,
    REACH_MOVE_RELEASED = 2048, REACH_MOVE_TIMED_OUT = 4096, REACH_MOD_HELD = 8192, REACH_MOD_TIMED_OUT = 16384, REACH_LATE_MOVE_ENDED = 32768
};
static unsigned reached;
static bool expiring; /* the tick where every held change's wait has run out */
static const char *violation;
static world bad_world;
static unsigned long long explored, terminals;

static void fail(const char *what) {
    if (!violation) violation = what;
}
static bool push(chan *ch, msg m) {
    if (ch->n >= QLEN) return false;
    ch->m[ch->n++] = m;
    return true;
}
static msg pop(chan *ch) {
    msg m = ch->m[0];
    memmove(&ch->m[0], &ch->m[1], (size_t)(ch->n - 1) * sizeof(msg));
    memset(&ch->m[ch->n - 1], 0, sizeof(msg));
    --ch->n;
    return m;
}
static bool add_pending(const world *w, int c) {
    for (unsigned i = 0; i < w->local.n; ++i)
        if (w->local.m[i].kind == M_ADD && w->local.m[i].c == c) return true;
    return false;
}
static int char_of_net(uint32_t net) {
    for (int c = 0; c < CHARS; ++c)
        if (net_of[c] == net) return c;
    return -1;
}
/* What counts as on the host's copy: listed actions (but an overwatch's set ambush) and a conversation's wait, and those
 * on their way unless a late scenario relaxes the count. */
static bool strict_counts(void) { return sc->late != 1 && sc->talk != 2; }
static bool acting_listed(const world *w, int c) {
    return (w->standing[c] && w->actions[c] && w->state[c] != WL3_CQ_AMBUSH_STATE) || (w->talk == TALK_LISTED && w->talk_char == c);
}
static unsigned activities(const world *w) {
    unsigned n = 0;
    for (int c = 0; c < CHARS; ++c) n += acting_listed(w, c) || (strict_counts() && w->standing[c] && add_pending(w, c));
    return n;
}
static unsigned enemy_actions(const world *w) {
    unsigned n = 0;
    for (unsigned i = 0; i < ENEMY_ACTIONS; ++i) n += w->enemy_live[i] != 0;
    return n;
}
static void phase_to_guests(world *w) {
    for (int g = 0; g < GUESTS; ++g) {
        msg m = {M_PHASE, 0, 0, 0, 0, 0, 0, 0, 0};
        if (g == GB && w->disconnected) continue;
        m.running = wl3_phase_running(&w->phase);
        m.ended = (uint8_t)w->phase.ended;
        if (!push(&w->to_guest[g], m)) fail("a channel overflowed");
    }
}
static void verdict(world *w, int g, int kind, int c, uint32_t count, int token, int reason) {
    msg m = {(uint8_t)kind, (uint8_t)c, (uint8_t)token, (uint8_t)reason, count, 0, 0, 0, 0};
    if (g == GB && w->disconnected) return;
    if (!push(&w->to_guest[g], m)) fail("a channel overflowed");
}
static void to_local(world *w, int c, wl3_cq_added_kind kind, bool talk) {
    msg m = {M_ADD, (uint8_t)c, 0, (uint8_t)kind, 0, 0, 0, 0, 0};
    m.talk = talk;
    if (!push(&w->local, m)) fail("a channel overflowed");
}

/* ---- the host: the base game's handler, admission, the tick's answers ---- */
static bool is_free(const world *w, int c) {
    return w->standing[c] && (w->state[c] == 2 || w->state[c] == WL3_CQ_AMBUSH_STATE) && !w->actions[c] && !w->walking[c];
}
static bool holds_ignored(void) { return sc->mutant == MUTANT_HOLDS_IGNORED; }
static bool has_command(const world *w, int c) {
    if (wl3_cq_find(&w->q, net_of[c]) >= 0) return true;
    for (unsigned i = 0; i < w->q.holds; ++i)
        if (w->q.hold[i].carried && w->q.hold[i].owner == net_of[c]) return true;
    return false;
}
static void hold_for(world *w, uintptr_t action, uint32_t mob, uint32_t owner, uint32_t bound_ms) {
    wl3_cq_hold h;
    if (holds_ignored()) return;
    memset(&h, 0, sizeof(h));
    h.action = action;
    h.mob_net_id = mob;
    h.owner = owner;
    h.bound_ms = bound_ms;
    if (!wl3_cq_hold_add(&w->q, &h)) fail("the hold table overflowed");
    if (action >= LATE_HOLD && action < LATE_HOLD + CHARS) reached |= REACH_LATE_HOLD;
}
static void queue_starts(world *w, int c) {
    if (!is_free(w, c)) fail("I2: the queue started a command for a character that walks or isn't free");
    for (unsigned i = 0; i < w->q.count; ++i) {
        int o = char_of_net(w->q.rec[i].character);
        if (o != c && w->q.rec[i].state == WL3_CQ_QUEUED && w->walking[o]) reached |= REACH_FREE_PAST_WALKING;
    }
}
static void handler(world *w, int c, int token, bool in_phase) {
    if (in_phase && enemy_actions(w)) fail("I2: a command started while a host-AI attack was on the host's copy");
    for (int o = 0; in_phase && o < CHARS; ++o)
        if (o != c && w->standing[o] && w->actions[o] && w->state[o] == WL3_CQ_AMBUSH_STATE) reached |= REACH_BESIDE_AMBUSH;
    if (in_phase)
        for (int o = 0; o < CHARS; ++o)
            if (o != c && acting_listed(w, o)) fail("I1: a command started while another player command's action was listed on the host's copy");
    if (token >= 0 && w->token_refused[token] == 1) return;
    if (!w->standing[c]) return;
    w->state[c] = WL3_CQ_ACTING_STATE;
    to_local(w, c, token >= 0 && (w->token_ambush[token] || w->token_talk[token]) ? WL3_CQ_ADDED_OTHER : WL3_CQ_ADDED_ATTACK,
             token >= 0 && w->token_talk[token]);
    if (token >= 0 && w->token_talk[token]) {
        msg m = {M_TALK, (uint8_t)c, 0, 0, 0, 0, 0, 0, 0};
        int g = w->token_guest[token];
        w->talk = TALK_SENT;
        w->talk_char = (uint8_t)c;
        if (!(g == GB && w->disconnected) && !push(&w->to_guest[g], m)) fail("a channel overflowed");
    }
}
static wl3_cq_admission admit(world *w, int c, uint32_t issue, bool guest, bool ambush, bool talk) {
    wl3_cq_submit s;
    memset(&s, 0, sizeof(s));
    s.klass = ambush ? WL3_CQ_AMBUSH : talk ? WL3_CQ_CONVERSATION : WL3_CQ_ATTACK;
    s.faction = owner_of[c];
    s.character = net_of[c];
    s.issue = issue;
    s.guest = guest;
    s.standing = w->standing[c] != 0;
    s.room = true;
    s.is_free = wl3_cq_may_run_now(&w->q, &w->phase) && is_free(w, c);
    return wl3_cq_admit(&w->q, &w->phase, &s);
}
static void host_command(world *w, int g, msg m) {
    int c = m.c;
    uint32_t issue = wl3_cq_count(&w->counts[g], (uintptr_t)(g + 1), net_of[c]);
    wl3_cq_admission a;
    if (!wl3_phase_running(&w->phase)) {
        handler(w, c, m.token, false);
        return;
    }
    a = admit(w, c, issue, true, m.ambush != 0, m.talk != 0);
    if (a.kind == WL3_CQ_QUEUE && w->walking[c]) reached |= REACH_WALK_QUEUED;
    if (a.kind == WL3_CQ_PASS) {
        handler(w, c, m.token, true);
        return;
    }
    w->judged[m.token] = 1;
    if (a.kind == WL3_CQ_REFUSE) {
        verdict(w, g, M_DROPPED, c, issue, m.token, a.reason);
        return;
    }
    w->rec_token[a.id] = m.token;
    w->rec_guest[a.id] = (uint8_t)(g + 1);
    if (a.kind == WL3_CQ_RUN) {
        queue_starts(w, c);
        handler(w, c, m.token, true);
        verdict(w, g, M_STARTED, c, issue, m.token, 0);
    }
}
/* held: it was held, and runs at its release. */
static void move_runs(world *w, int g, int c, int token, bool held) {
    bool busy = has_command(w, c) || (strict_counts() && (acting_listed(w, c) || add_pending(w, c)));
    if (wl3_phase_running(&w->phase) && busy) fail("I7: a move ran for a character with a command");
    if (wl3_phase_running(&w->phase) && (wl3_phase_has_ended(&w->phase, owner_of[c]) || (!held && wl3_cq_ending(&w->q, owner_of[c]))))
        fail("I7: a move ran for an ended member, or at its arrival for a member whose End Turn waits");
    w->moved[token] = 1;
    if (sc->walk && w->standing[c]) w->walking[c] = 1;
    verdict(w, g, M_MOVED, c, 0, token, 0);
}
static void mod_fitted(world *w, int token) {
    if (++w->fitted[token] > 1) fail("I7: a mod was fitted twice");
}
/* The change's admission; a held one is kept by its id. */
static wl3_cq_change_admission change_arrives(world *w, int g, msg m, wl3_cq_change kind) {
    wl3_cq_change_submit s;
    wl3_cq_change_admission a;
    memset(&s, 0, sizeof(s));
    s.kind = kind;
    s.faction = owner_of[m.c];
    s.character = net_of[m.c];
    s.room = true;
    a = wl3_cq_change_admit(&w->q, &w->phase, &s);
    if (a.kind == WL3_CQ_CHANGE_ADMIT_HOLD && sc->mutant == MUTANT_CHANGE_AT_ONCE) {
        --w->q.helds;
        a.kind = WL3_CQ_CHANGE_ADMIT_PASS;
    }
    if (a.kind == WL3_CQ_CHANGE_ADMIT_HOLD) {
        w->rec_token[a.id] = m.token;
        w->rec_guest[a.id] = (uint8_t)(g + 1);
    }
    if (a.kind == WL3_CQ_CHANGE_ADMIT_REFUSE && a.reason == WL3_CQ_R_BUSY && w->q.helds >= WL3_CQ_HELD) fail("the held-change table overflowed");
    return a;
}
static bool move_held(const world *w, int c) {
    for (unsigned i = 0; i < w->q.helds; ++i)
        if (w->q.held[i].character == net_of[c] && w->q.held[i].kind == WL3_CQ_CHANGE_MOVE) return true;
    return false;
}
static void host_move(world *w, int g, msg m) {
    int c = m.c;
    bool waits = wl3_cq_ending(&w->q, owner_of[c]), ending = wl3_phase_has_ended(&w->phase, owner_of[c]) || waits;
    bool behind_move = move_held(w, c);
    wl3_cq_change_admission a = change_arrives(w, g, m, WL3_CQ_CHANGE_MOVE);
    switch (a.kind) {
    case WL3_CQ_CHANGE_ADMIT_PASS: move_runs(w, g, c, m.token, false); break;
    case WL3_CQ_CHANGE_ADMIT_HOLD:
        if (ending && wl3_phase_running(&w->phase)) fail("I7: a move was held for an ended member or one whose End Turn waits");
        reached |= REACH_MOVE_HELD;
        break;
    case WL3_CQ_CHANGE_ADMIT_REFUSE:
        if (!(a.reason == WL3_CQ_R_ENDED && ending) && !(a.reason == WL3_CQ_R_BUSY && behind_move))
            fail("I7: a move refused other than for an ended or ending member, behind a held move or past its wait");
        if (a.reason == WL3_CQ_R_ENDED && waits) reached |= REACH_LATE_MOVE_ENDED;
        verdict(w, g, M_REFUSED, c, 0, m.token, a.reason);
        break;
    }
}
static void host_mod(world *w, int g, msg m) {
    wl3_cq_change_admission a = change_arrives(w, g, m, WL3_CQ_CHANGE_MOD);
    switch (a.kind) {
    case WL3_CQ_CHANGE_ADMIT_PASS: mod_fitted(w, m.token); break;
    case WL3_CQ_CHANGE_ADMIT_HOLD: reached |= REACH_MOD_HELD; break;
    case WL3_CQ_CHANGE_ADMIT_REFUSE: fail("I7: a mod was refused"); break;
    }
}
static int m_queued_reason(void *ctx, const wl3_cq_record *r) {
    const world *w = ctx;
    if (!w->standing[char_of_net(r->character)]) return WL3_CQ_R_DOWN;
    if (w->rec_guest[r->id] == GB + 1 && w->disconnected) return WL3_CQ_R_LEFT;
    return 0;
}
static void m_observe(void *ctx, const wl3_cq_record *r, wl3_cq_obs *o) {
    const world *w = ctx;
    int c = char_of_net(r->character);
    o->action_state = w->state[c];
    o->standing = w->standing[c] != 0;
    o->talking = w->talk == TALK_LISTED && w->talk_record == r->id;
    o->live = w->actions[c] + (o->talking ? 1u : 0u);
}
static bool m_hold_listed(void *ctx, const wl3_cq_hold *h) {
    const world *w = ctx;
    if (h->action == TALK_HOLD) return w->talk == TALK_LISTED;
    if (h->action >= LATE_HOLD) return w->actions[h->action - LATE_HOLD] != 0;
    for (unsigned k = 0; k < ENEMY_ACTIONS; ++k)
        if (w->enemy_live[k] == h->action) return true;
    return false;
}
static bool m_is_free(void *ctx, const wl3_cq_record *r) { return is_free(ctx, char_of_net(r->character)); }
static int m_recheck(void *ctx, const wl3_cq_record *r) {
    const world *w = ctx;
    return w->rec_guest[r->id] && w->token_refused[w->rec_token[r->id]] == 2 ? WL3_CQ_G_OUT_OF_RANGE : 0;
}
/* A character of the member still in the acting state on the host's copy (E_AI moves it out once its actions have
 * left). */
static int still_acting(const world *w, int faction) {
    for (int c = 0; c < CHARS; ++c)
        if (owner_of[c] == faction && w->standing[c] && w->state[c] == WL3_CQ_ACTING_STATE) return c;
    return -1;
}
static bool m_acting(void *ctx, int faction, uint32_t *who) {
    int c = sc->mutant == MUTANT_UNSETTLED ? -1 : still_acting(ctx, faction);
    if (c >= 0) *who = net_of[c];
    return c >= 0;
}
static void end_member(world *w, int faction, wl3_phase_cause cause);
static bool member_acting(const world *w, int faction) { return wl3_phase_acting(&w->phase, faction); }
static void end_turn_runs(world *w, int faction) {
    int slot = wl3_phase_slot(faction);
    for (unsigned i = 0; i < w->q.count; ++i)
        if (w->q.rec[i].faction == faction) fail("I5: End Turn took effect while a command of its member was queued or running");
    for (unsigned i = 0; i < w->q.helds; ++i)
        if (w->q.held[i].faction == faction) fail("I5: End Turn took effect while a change of its member was held");
    for (int c = 0; strict_counts() && c < CHARS; ++c)
        if (owner_of[c] == faction && w->standing[c] && (acting_listed(w, c) || add_pending(w, c)))
            fail("I5: End Turn took effect while its member's command was on the host's copy");
    if (++w->end_runs[slot] > 1) fail("I5: an End Turn took effect twice");
    end_member(w, faction, WL3_PHASE_BY_COMMAND);
}
/* combat_phase's member_request after its judge: an acting member's end waits when its cause may and the queue keeps it
 * (an End Turn behind its member's commands), or runs. */
static void member_request(world *w, int faction, wl3_phase_cause cause) {
    if (!member_acting(w, faction)) return;
    if (cause == WL3_PHASE_BY_COMMAND && wl3_cq_ending(&w->q, faction)) reached |= REACH_END_TWICE;
    if (sc->mutant != MUTANT_END_AT_ONCE && wl3_phase_end_waits_for_commands(cause) && wl3_cq_defer_end(&w->q, faction)) return;
    if (cause == WL3_PHASE_BY_COMMAND) end_turn_runs(w, faction);
    else end_member(w, faction, cause);
}
static void apply(world *w, const wl3_cq_effects *fx) {
    for (unsigned i = 0; i < fx->n; ++i) {
        const wl3_cq_effect *e = &fx->fx[i];
        int c = char_of_net(e->rec.character), g = w->rec_guest[e->rec.id] - 1, token = g >= 0 ? w->rec_token[e->rec.id] : -1;
        switch (e->kind) {
        case WL3_CQ_FX_DROP:
            if (g >= 0 && e->notify) verdict(w, g, M_DROPPED, c, e->rec.issue, token, e->why);
            break;
        case WL3_CQ_FX_START:
            if (wl3_phase_has_ended(&w->phase, e->rec.faction)) fail("I5: a command of an ended member started");
            for (unsigned t = 0; t < w->tokens; ++t)
                if (w->moved[t] && w->token_char[t] == c) reached |= REACH_WALK_STARTED;
            queue_starts(w, c);
            handler(w, c, token, true);
            if (g >= 0) verdict(w, g, M_STARTED, c, e->rec.issue, token, 0);
            break;
        case WL3_CQ_FX_FINISH:
            if (e->why == WL3_CQ_DONE_AMBUSH) reached |= REACH_AMBUSH_DONE;
            break;
        case WL3_CQ_FX_CHANGE_RUN: {
            int hc = char_of_net(e->held.character), hg = w->rec_guest[e->held.id] - 1, ht = w->rec_token[e->held.id];
            if (e->held.kind == WL3_CQ_CHANGE_MOD) {
                if (e->why == WL3_CQ_CHANGE_TIMED_OUT) reached |= REACH_MOD_TIMED_OUT;
                mod_fitted(w, ht);
                break;
            }
            if (e->why == WL3_CQ_CHANGE_TIMED_OUT) fail("I7: a held move ran past its wait");
            if (e->why == WL3_CQ_CHANGE_FREE) reached |= REACH_MOVE_RELEASED;
            move_runs(w, hg, hc, ht, true);
            break;
        }
        case WL3_CQ_FX_CHANGE_REFUSE: {
            int hc = char_of_net(e->held.character), hg = w->rec_guest[e->held.id] - 1, ht = w->rec_token[e->held.id];
            if (e->held.kind == WL3_CQ_CHANGE_MOD) fail("I7: a held mod was refused");
            if (e->why == WL3_CQ_R_ENDED && sc->mutant == MUTANT_ENDED_MOVE_RUNS) {
                move_runs(w, hg, hc, ht, true);
                break;
            }
            if (e->why == WL3_CQ_R_BUSY && !expiring) fail("I7: a held move was refused before its wait ran out");
            if (e->why == WL3_CQ_R_ENDED && member_acting(w, owner_of[hc])) fail("I7: a held move was refused as ended for an acting member");
            if (e->why == WL3_CQ_R_BUSY) reached |= REACH_MOVE_TIMED_OUT;
            verdict(w, hg, M_REFUSED, hc, 0, ht, e->why);
            break;
        }
        case WL3_CQ_FX_END:
            if (e->why != WL3_CQ_END_DUE && e->why != WL3_CQ_END_UNSETTLED) break;
            if (!member_acting(w, e->faction)) fail("I5: a waiting End Turn ran for a member that had already ended");
            if (e->why == WL3_CQ_END_DUE && still_acting(w, e->faction) >= 0) fail("I5: End Turn took effect while a character of its member still acted");
            if (e->why == WL3_CQ_END_UNSETTLED && !expiring) fail("I5: End Turn ran unsettled before time had passed");
            reached |= REACH_END_DEFERRED;
            end_turn_runs(w, e->faction);
            break;
        case WL3_CQ_FX_HOLD_END:
        case WL3_CQ_FX_QUEUED: break;
        }
    }
}
/* The frames and the clock are relative to the running record's start: the grace has passed or it hasn't, and no
 * timeout runs out but a held change's and the settle wait's (the expiring tick, at the larger of the two bounds); every
 * record's start and every unsettled End Turn's wait is set back to frame 0 and time 0 so the same situation is the same
 * state. The grace has passed once the running record's action has
 * landed, or, in the late scenarios, at a late tick. */
#define EXPIRED_MS (WL3_CQ_SETTLE_MS > WL3_CQ_CHANGE_HOLD_MS ? WL3_CQ_SETTLE_MS : WL3_CQ_CHANGE_HOLD_MS)
static void tick(world *w, bool late) {
    wl3_cq_effects fx;
    if (!wl3_phase_running(&w->phase)) {
        wl3_cq_retire(&w->q, &fx);
        apply(w, &fx);
        return;
    }
    {
        const wl3_cq_facts facts = {w, m_queued_reason, m_observe, m_hold_listed, m_is_free, m_recheck, m_acting};
        int running = wl3_cq_running(&w->q), frame = 0;
        if (running >= 0 && (late || !add_pending(w, char_of_net(w->q.rec[running].character)))) frame = WL3_CQ_ARMING_FRAMES;
        wl3_cq_tick(&w->q, &w->phase, expiring ? EXPIRED_MS : 0, frame, &facts, &fx);
        apply(w, &fx);
        for (unsigned i = 0; i < w->q.count; ++i) {
            w->q.rec[i].started_frame = 0;
            w->q.rec[i].started_ms = w->q.rec[i].talk_first_ms = w->q.rec[i].talk_last_ms = 0;
        }
        memset(w->q.unsettled_since_ms, 0, sizeof(w->q.unsettled_since_ms));
    }
}
/* An action lands on the host's copy. m.c is its character, or for a conversation's wait (which lands on the NPC) the
 * PC it waits for. */
static void local_delivery(world *w) {
    msg m = pop(&w->local);
    int c = m.c;
    bool wait = m.reason == WL3_CQ_ADDED_WAIT;
    wl3_cq_attribution a;
    if (wait) w->talk = TALK_LISTED;
    else if (!w->standing[c]) return;
    else ++w->actions[c];
    /* AIBehaviour_Base.CommandInteract sets the acting state as it adds the conversation's actions. */
    if (m.talk) w->state[c] = WL3_CQ_ACTING_STATE;
    if (!wl3_phase_running(&w->phase)) return;
    a = wl3_cq_on_added(&w->q, net_of[c], (wl3_cq_added_kind)m.reason);
    switch (a.kind) {
    case WL3_CQ_ADD_CREDIT:
        wl3_cq_added(&w->q.rec[a.index]);
        if (!wait) break;
        w->talk_record = (uint8_t)w->q.rec[a.index].id;
        reached |= REACH_TALK_CREDITED;
        break;
    case WL3_CQ_ADD_HOLD:
        hold_for(w, wait ? TALK_HOLD : LATE_HOLD + (uintptr_t)c, wait ? NPC_NET : net_of[c], net_of[c], a.bound_ms);
        if (wait) reached |= REACH_TALK_HELD;
        break;
    case WL3_CQ_ADD_IGNORE: break;
    }
}

/* ---- a guest ---- */
static bool acting_in_view(const world *w, int g) {
    return w->g[g].view && !(w->g[g].view_ended & wl3_phase_bit(guest_faction(g)));
}
static void guest_delivery(world *w, int g) {
    guest_side *gs = &w->g[g];
    msg m = pop(&w->to_guest[g]);
    switch (m.kind) {
    case M_PHASE:
        gs->view = m.running != 0;
        gs->view_ended = m.ended;
        if (!gs->view) {
            wl3_cq_block_clear(&gs->blocks, 0);
            w->outstanding[g] = 0;
        }
        return;
    case M_STARTED:
    case M_DROPPED:
        if (++w->terminal[m.token] > 1) fail("I3: a second terminal verdict for one command");
        if (m.count != w->token_count[m.token]) fail("I3: the verdict's count isn't the one its issuer gave the command");
        w->outstanding[g] &= (uint16_t) ~(1u << m.token);
        if (sc->mutant == MUTANT_CLEAR_ANY) wl3_cq_block_clear(&gs->blocks, net_of[m.c]);
        else wl3_cq_block_answer(&gs->blocks, net_of[m.c], m.count);
        return;
    case M_REFUSED:
    case M_MOVED:
        gs->guard[m.c] = 0;
        return;
    case M_TALK: {
        msg wait = {M_WAIT, m.c, 0, 0, 0, 0, 0, 0, 0};
        if (!push(&w->to_host[g], wait)) fail("a channel overflowed");
        return;
    }
    }
}
static bool guest_issue(world *w, int g) {
    guest_side *gs = &w->g[g];
    step s;
    int token;
    msg m = {0, 0, 0, 0, 0, 0, 0, 0, 0};
    if (gs->next >= STEPS || (s = sc->guest[g][gs->next]).kind == S_NONE || (g == GB && w->disconnected)) return false;
    if (s.kind != S_SCRIPT && !acting_in_view(w, g)) return false;
    if ((w->end_sent[wl3_phase_slot(guest_faction(g))] != 0) != (s.kind == S_LATE_MOVE)) return false;
    if ((s.kind == S_CLICK || s.kind == S_TALK) && sc->gate && wl3_cq_blocked(&gs->blocks, net_of[s.c], 0)) return false;
    if (w->tokens >= TOKENS) return false;
    token = w->tokens++;
    w->token_guest[token] = (uint8_t)g;
    w->token_char[token] = s.c;
    w->token_refused[token] = s.game_refuses;
    w->token_ambush[token] = s.ambush;
    w->token_talk[token] = s.kind == S_TALK;
    w->token_mod[token] = s.kind == S_MOD;
    m.c = s.c;
    m.token = (uint8_t)token;
    m.ambush = s.ambush;
    m.talk = s.kind == S_TALK;
    ++gs->next;
    if (s.kind == S_MOVE || s.kind == S_LATE_MOVE) {
        m.kind = M_MOVE;
        gs->guard[s.c] = 1;
    } else if (s.kind == S_MOD)
        m.kind = M_MOD;
    else {
        uint32_t count = wl3_cq_count(&gs->sent, (uintptr_t)(g + 1), net_of[s.c]);
        m.kind = M_CMD;
        w->token_count[token] = count;
        if ((s.kind == S_CLICK || s.kind == S_TALK) && gs->view) {
            for (unsigned t = 0; t < TOKENS; ++t)
                if ((w->outstanding[g] & (1u << t)) && w->token_char[t] == s.c && sc->gate)
                    fail("I4: a click while its character's last click has no terminal verdict");
            w->in_view[token] = 1;
            w->outstanding[g] |= (uint16_t)(1u << token);
            wl3_cq_block_add(&gs->blocks, net_of[s.c], 1, count, 0);
        }
    }
    if (!push(&w->to_host[g], m)) fail("a channel overflowed");
    return true;
}

/* ---- events ---- */
enum {
    E_ISSUE_A, E_ISSUE_B, E_HOST_CLICK, E_TO_HOST_A, E_TO_HOST_B, E_LOCAL, E_TO_A, E_TO_B, E_TICK, E_TICK_LATE, E_TICK_EXPIRE,
    E_DONE_0, E_DONE_LAST = E_DONE_0 + CHARS - 1,
    E_AI_0, E_AI_LAST = E_AI_0 + CHARS - 1,
    E_AMBUSH_SET, E_WALK_DONE, E_TALK_DONE, E_REACTION, E_REACTION_DONE, E_END_HOST, E_END_A, E_END_B, E_DISCONNECT, E_DEATH, E_FIGHT_OVER,
    E_PROCEED, EVENTS
};
static void end_member(world *w, int faction, wl3_phase_cause cause) {
    if (!wl3_phase_mark_ended(&w->phase, faction, cause)) return;
    for (int c = 0; c < CHARS; ++c)
        if (owner_of[c] == faction && w->standing[c] && w->state[c] != WL3_CQ_AMBUSH_STATE) w->state[c] = WL3_CQ_TURN_END_STATE;
    phase_to_guests(w);
}
static bool step_world(world *w, int e) {
    switch (e) {
    case E_ISSUE_A: return guest_issue(w, GA);
    case E_ISSUE_B: return guest_issue(w, GB);
    case E_HOST_CLICK: {
        wl3_cq_admission a;
        if (!w->host_clicks_left || !member_acting(w, HOST) || !is_free(w, H1)) return false;
        --w->host_clicks_left;
        a = admit(w, H1, 0, false, false, false);
        if (a.kind == WL3_CQ_RUN) queue_starts(w, H1);
        if (a.kind == WL3_CQ_RUN || a.kind == WL3_CQ_PASS) handler(w, H1, -1, a.kind == WL3_CQ_RUN);
        return true;
    }
    case E_TO_HOST_A:
    case E_TO_HOST_B: {
        int g = e == E_TO_HOST_A ? GA : GB;
        msg m;
        if (!w->to_host[g].n) return false;
        m = pop(&w->to_host[g]);
        if (m.kind == M_CMD) host_command(w, g, m);
        else if (m.kind == M_WAIT) to_local(w, m.c, WL3_CQ_ADDED_WAIT, false);
        else if (m.kind == M_END) member_request(w, guest_faction(g), WL3_PHASE_BY_COMMAND);
        else if (m.kind == M_MOD) host_mod(w, g, m);
        else host_move(w, g, m);
        return true;
    }
    case E_LOCAL:
        if (!w->local.n) return false;
        local_delivery(w);
        return true;
    case E_TO_A:
    case E_TO_B: {
        int g = e == E_TO_A ? GA : GB;
        if (!w->to_guest[g].n) return false;
        guest_delivery(w, g);
        return true;
    }
    case E_TICK: tick(w, false); return true;
    case E_TICK_EXPIRE:
        if (!w->q.helds || !wl3_phase_running(&w->phase)) return false;
        expiring = true;
        tick(w, false);
        expiring = false;
        return true;
    case E_TICK_LATE: {
        int running = wl3_cq_running(&w->q);
        if (!sc->late || running < 0 || !add_pending(w, char_of_net(w->q.rec[running].character))) return false;
        tick(w, true);
        return true;
    }
    case E_AMBUSH_SET:
        for (int c = 0; c < CHARS; ++c)
            if (w->actions[c] && w->state[c] == WL3_CQ_ACTING_STATE) {
                int running = wl3_cq_running(&w->q);
                bool overwatch = running >= 0 && w->q.rec[running].character == net_of[c] && w->q.rec[running].klass == WL3_CQ_AMBUSH;
                if (!overwatch) continue;
                w->state[c] = WL3_CQ_AMBUSH_STATE;
                return true;
            }
        return false;
    case E_WALK_DONE:
        for (int c = 0; c < CHARS; ++c)
            if (w->walking[c]) {
                w->walking[c] = 0;
                return true;
            }
        return false;
    case E_TALK_DONE:
        if (w->talk != TALK_LISTED) return false;
        w->talk = TALK_OVER;
        return true;
    case E_REACTION:
        if (!w->reactions_left || !wl3_phase_running(&w->phase)) return false;
        --w->reactions_left;
        for (unsigned k = 0; k < ENEMY_ACTIONS; ++k)
            if (!w->enemy_live[k]) {
                wl3_cq_attribution a = wl3_cq_on_added(&w->q, 99, WL3_CQ_ADDED_ATTACK);
                w->enemy_live[k] = ++w->enemy_next;
                if (a.kind == WL3_CQ_ADD_HOLD) hold_for(w, w->enemy_next, 99, 99, a.bound_ms);
                break;
            }
        return true;
    case E_REACTION_DONE:
        for (unsigned k = 0; k < ENEMY_ACTIONS; ++k)
            if (w->enemy_live[k]) {
                w->enemy_live[k] = 0;
                return true;
            }
        return false;
    case E_END_HOST:
    case E_END_A:
    case E_END_B: {
        int faction = e == E_END_HOST ? HOST : e == E_END_A ? GUEST_A : GUEST_B, g = faction == HOST ? -1 : faction == GUEST_A ? GA : GB;
        int slot = wl3_phase_slot(faction);
        bool any = (sc->end_any & wl3_phase_bit(faction)) != 0;
        bool done = g < 0 ? !w->host_clicks_left
                          : w->g[g].next >= STEPS || sc->guest[g][w->g[g].next].kind == S_NONE || sc->guest[g][w->g[g].next].kind == S_LATE_MOVE;
        if (w->end_sent[slot] >= (any ? 2 : 1) || (!any && !done) || (faction == GUEST_B && w->disconnected)) return false;
        if (g < 0) {
            if (!member_acting(w, HOST)) return false;
            ++w->end_sent[slot];
            member_request(w, HOST, WL3_PHASE_BY_COMMAND);
            return true;
        }
        {
            msg m = {M_END, 0, 0, 0, 0, 0, 0, 0, 0};
            if (!acting_in_view(w, g)) return false;
            ++w->end_sent[slot];
            if (!push(&w->to_host[g], m)) fail("a channel overflowed");
        }
        return true;
    }
    case E_DISCONNECT:
        if (!w->disconnect_left) return false;
        w->disconnect_left = 0;
        w->disconnected = true;
        memset(&w->to_host[GB], 0, sizeof(chan));
        memset(&w->to_guest[GB], 0, sizeof(chan));
        if (member_acting(w, GUEST_B)) end_member(w, GUEST_B, WL3_PHASE_BY_DISCONNECT);
        return true;
    case E_DEATH:
        if (!w->death_left) return false;
        w->death_left = 0;
        w->standing[sc->death - 1] = 0;
        w->actions[sc->death - 1] = 0;
        return true;
    case E_FIGHT_OVER:
        if (!w->fight_over_left || !wl3_phase_running(&w->phase)) return false;
        w->fight_over_left = 0;
        w->phase.stage = WL3_PHASE_OFF;
        phase_to_guests(w);
        return true;
    case E_PROCEED:
        if (!wl3_phase_all_ended(&w->phase) || !wl3_cq_idle(&w->q)) return false;
        if (activities(w) || enemy_actions(w)) fail("I6: the phase proceeded while a command or an attack was still on the host's copy");
        w->phase.stage = WL3_PHASE_OFF;
        phase_to_guests(w);
        return true;
    default:
        if (e >= E_DONE_0 && e <= E_DONE_LAST) {
            int c = e - E_DONE_0;
            if (!w->actions[c] || (sc->talk == 1 && w->talk == TALK_SENT && w->talk_char == c)) return false;
            --w->actions[c];
            return true;
        }
        if (e >= E_AI_0 && e <= E_AI_LAST) {
            int c = e - E_AI_0;
            if (w->actions[c] || (w->state[c] != WL3_CQ_ACTING_STATE && w->state[c] != WL3_CQ_AMBUSH_STATE)) return false;
            w->state[c] = 2;
            return true;
        }
    }
    return false;
}

static void check_state(const world *w) {
    if (strict_counts() && wl3_phase_running(&w->phase) && activities(w) > 1) fail("I1: two player commands' actions on the host's copy at once");
    for (unsigned i = 0; i < w->q.helds; ++i)
        if (!has_command(w, char_of_net(w->q.held[i].character))) fail("I7: a change is held for a character with no command");
    for (int g = 0; g < GUESTS; ++g) {
        if (g == GB && w->disconnected) continue;
        for (int c = 0; c < CHARS; ++c) {
            unsigned truth = 0;
            if (guest_of_char(c) != g) continue;
            for (unsigned t = 0; t < TOKENS; ++t) truth += (w->outstanding[g] & (1u << t)) && w->token_char[t] == c;
            if (wl3_cq_block_open(&w->g[g].blocks, net_of[c]) != truth) fail("I3: the issuer's open counts aren't its clicks without a verdict");
        }
    }
}
static void check_terminal(const world *w) {
    for (unsigned t = 0; t < w->tokens; ++t) {
        int g = w->token_guest[t];
        if (g == GB && w->disconnected) continue;
        if (w->judged[t] && w->terminal[t] != 1) fail("I3: a command the host judged ended without exactly one terminal verdict");
        if (w->g[g].guard[w->token_char[t]]) fail("I7: a move guard still armed at the end");
        if (w->token_mod[t] && w->fitted[t] != 1) fail("I7: a mod sent wasn't fitted exactly once");
    }
    if (w->q.count || w->q.holds) fail("a record or a hold outlived the phase");
    if (w->q.helds) fail("I7: a change was still held at the end");
    if (w->q.ending) fail("I5: an End Turn still waited at the end");
}

/* ---- the search ---- */
#define VISITED (1u << 24)
static uint64_t *visited;
static uint64_t hash_world(const world *w) {
    const unsigned char *p = (const unsigned char *)w;
    uint64_t h = 1469598103934665603ull, word;
    size_t i = 0;
    for (; i + 8 <= sizeof(*w); i += 8) {
        memcpy(&word, p + i, 8);
        h = (h ^ word) * 0x9E3779B97F4A7C15ull;
        h ^= h >> 29;
    }
    for (; i < sizeof(*w); ++i) h = (h ^ p[i]) * 1099511628211ull;
    return h ? h : 1;
}
static bool visit(const world *w) {
    uint64_t h = hash_world(w);
    size_t i = (size_t)(h & (VISITED - 1));
    while (visited[i]) {
        if (visited[i] == h) return false;
        i = (i + 1) & (VISITED - 1);
    }
    visited[i] = h;
    return true;
}
typedef struct {
    world w;
    int next;
    bool any;
} frame;
#define DEPTH 160
static frame *stack;
static void initial(world *w) {
    memset(w, 0, sizeof(*w));
    w->phase = wl3_phase_begin(7, 2, HOST, wl3_phase_bit(HOST) | wl3_phase_bit(GUEST_A) | wl3_phase_bit(GUEST_B), 0, false);
    for (int c = 0; c < CHARS; ++c) {
        w->standing[c] = 1;
        w->state[c] = 2;
    }
    w->reactions_left = sc->reactions;
    w->host_clicks_left = sc->host_clicks;
    w->death_left = sc->death != 0;
    w->disconnect_left = sc->disconnect;
    w->fight_over_left = sc->fight_over;
    phase_to_guests(w);
}
/* Explores every ordering; returns the first violation found, or NULL. */
static const char *explore(const scenario *s) {
    int depth = 0;
    sc = s;
    violation = NULL;
    reached = 0;
    explored = terminals = 0;
    memset(visited, 0, sizeof(uint64_t) * VISITED);
    initial(&stack[0].w);
    stack[0].next = 0;
    stack[0].any = false;
    visit(&stack[0].w);
    check_state(&stack[0].w);
    while (depth >= 0 && !violation) {
        frame *f = &stack[depth];
        if (f->next >= EVENTS) {
            if (!f->any) {
                ++terminals;
                check_terminal(&f->w);
                if (violation) bad_world = f->w;
            }
            --depth;
            continue;
        }
        {
            int e = f->next++;
            world *n = &stack[depth + 1].w;
            *n = f->w;
            if (!step_world(n, e) || !memcmp(n, &f->w, sizeof(*n))) continue;
            f->any = true;
            check_state(n);
            if (violation) {
                bad_world = *n;
                break;
            }
            if (!visit(n)) continue;
            if (++explored >= VISITED / 2) {
                violation = "the state space outgrew the visited table";
                break;
            }
            if (depth + 1 >= DEPTH - 1) {
                violation = "the search ran deeper than its stack";
                break;
            }
            ++depth;
            stack[depth].next = 0;
            stack[depth].any = false;
        }
    }
    return violation;
}

#define CLICK(c) {S_CLICK, c, 0, 0}
#define MOVE(c) {S_MOVE, c, 0, 0}
#define NOTHING {S_NONE, 0, 0, 0}
#define TALK(c) {S_TALK, c, 0, 0}
#define MOD(c) {S_MOD, c, 0, 0}
#define LATE_MOVE(c) {S_LATE_MOVE, c, 0, 0}
#define BIT_A 2u
#define BIT_HOST 1u
static const scenario scenarios[] = {
    {"one command each from A, B and the host, an enemy reaction", {{CLICK(A1)}, {CLICK(B1)}}, 1, 1, 0, 0, 0, 0, 0, 0, 0, 0},
    {"A clicks one character twice, moves it and may end at any point", {{CLICK(A1), CLICK(A1), MOVE(A1)}, {NOTHING}}, 1, 0, 0, 0, 0, 0, 2, 0, 0, 0},
    {"A's script sends, then two clicks of that character (the issuer's gate)", {{{S_SCRIPT, A1, 0, 0}, CLICK(A1), CLICK(A1)}, {NOTHING}}, 0, 0, 0, 0, 1, 0, 0, 1, 0, 0},
    {"B clicks and moves, then disconnects; A's character dies", {{CLICK(A1)}, {CLICK(B1), MOVE(B1)}}, 0, 0, A1 + 1, 1, 0, 0, 0, 0, 0, 0},
    {"the game refuses A's command at its handler; B's re-check refuses its own; the host clicks", {{{S_CLICK, A1, 1, 0}}, {{S_CLICK, B1, 2, 0}}}, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0},
    {"A moves a character and may end first; B clicks twice", {{MOVE(A2)}, {CLICK(B1), CLICK(B1)}}, 0, 0, 0, 0, 0, 0, 2, 0, 0, 0},
    {"A's action may land after the arming grace, and then holds; B clicks", {{CLICK(A1)}, {CLICK(B1)}}, 0, 0, 0, 0, 0, 0, 0, 0, 1, 0},
    {"A sets an overwatch; B clicks; an enemy reaction", {{{S_CLICK, A1, 0, 1}}, {CLICK(B1)}}, 0, 1, 0, 0, 0, 0, 0, 0, 0, 0},
    {"A walks A1 and clicks it while it walks; B clicks", {{MOVE(A1), CLICK(A1)}, {CLICK(B1)}}, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1},
    {"A starts a conversation, whose wait reaches the NPC a round trip later; B clicks", {{TALK(A1)}, {CLICK(B1)}}, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1},
    {"A's conversation may end its own action before its wait lands, which then holds; B clicks", {{TALK(A1)}, {CLICK(B1)}}, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 2},
    {"A clicks and may end its turn (twice) at any point; the host clicks and may end too", {{CLICK(A1)}, {NOTHING}}, 1, 0, 0, 0, 0, 0, BIT_A | BIT_HOST, 0, 0, 0},
    {"A clicks A1 and moves it, held behind the command until it has finished or refused past its wait, and may end at any point; the fight may end",
     {{CLICK(A1), MOVE(A1)}, {NOTHING}}, 0, 0, 0, 0, 0, 0, BIT_A, 1, 0, 0},
    {"A fits a mod to A1 behind its command, held until it has finished or fitted past its wait, and may end at any point; B clicks",
     {{CLICK(A1), MOD(A1)}, {CLICK(B1)}}, 0, 0, 0, 0, 0, 0, BIT_A, 0, 0, 0},
    {"A clicks A1, ends its turn and moves A1 after it, before its view shows it ended (refused as ended); B clicks",
     {{CLICK(A1), LATE_MOVE(A1)}, {CLICK(B1)}}, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0},
};
static const scenario controls[] = {
    {"control: the arming grace passes first, counted as usual", {{CLICK(A1)}, {CLICK(B1)}}, 1, 0, 0, 0, 0, 0, 0, 0, 2, 0},
    {"control: any verdict clears the character's open counts", {{CLICK(A1), CLICK(A1)}, {NOTHING}}, 0, 0, 0, 0, 0, MUTANT_CLEAR_ANY, 0, 0, 0, 0},
    {"control: any verdict clears the open counts (the issuer's gate)", {{{S_SCRIPT, A1, 0, 0}, CLICK(A1), CLICK(A1)}, {NOTHING}}, 0, 0, 0, 0, 1,
     MUTANT_CLEAR_ANY, 0, 0, 0, 0},
    {"control: holds ignored", {{CLICK(A1)}, {NOTHING}}, 0, 1, 0, 0, 0, MUTANT_HOLDS_IGNORED, 0, 0, 0, 0},
    {"control: a held move runs at once", {{CLICK(A1), MOVE(A1)}, {NOTHING}}, 0, 0, 0, 0, 0, MUTANT_CHANGE_AT_ONCE, 0, 0, 0, 0},
    {"control: End Turn ends its member at once", {{CLICK(A1)}, {NOTHING}}, 0, 0, 0, 0, 0, MUTANT_END_AT_ONCE, BIT_A, 0, 0, 0},
    {"control: a held move whose member has ended runs (release_changes without its ended branch)", {{NOTHING}, {CLICK(B1), MOVE(B1)}}, 0, 0, 0, 1,
     0, MUTANT_ENDED_MOVE_RUNS, 0, 0, 0, 0},
    {"control: a waiting End Turn runs while its character still acts", {{CLICK(A1)}, {NOTHING}}, 0, 0, 0, 0, 0, MUTANT_UNSETTLED, BIT_A, 0, 0,
     0},
};
/* The violations each control may find first (the search order decides which). */
static const char *const control_finds[] = {"I1 I5 I6 I7", "I3", "I3 I4", "I2 I6", "I7", "I5", "I7", "I5"};

int main(void) {
    unsigned long long total = 0, total_terminals = 0;
    int failures = 0;
    setvbuf(stdout, NULL, _IONBF, 0);
    visited = (uint64_t *)malloc(sizeof(uint64_t) * VISITED);
    stack = (frame *)malloc(sizeof(frame) * (DEPTH + 1));
    if (!visited || !stack) {
        puts("FAIL combat_queue_race: out of memory");
        return 1;
    }
    for (size_t i = 0; i < sizeof(scenarios) / sizeof(scenarios[0]); ++i) {
        const char *v = explore(&scenarios[i]);
        unsigned must = (scenarios[i].late == 1 ? REACH_LATE_HOLD : 0u) |
                        (scenarios[i].walk ? REACH_WALK_QUEUED | REACH_WALK_STARTED | REACH_FREE_PAST_WALKING : 0u) |
                        (scenarios[i].talk == 1 ? REACH_TALK_CREDITED : scenarios[i].talk == 2 ? REACH_TALK_HELD : 0u);
        for (int g = 0; g < GUESTS; ++g)
            for (int k = 0; k < STEPS; ++k) {
                const step *st = &scenarios[i].guest[g][k];
                if (st->ambush) must |= REACH_AMBUSH_DONE | REACH_BESIDE_AMBUSH;
                if (st->kind == S_MOD) must |= REACH_MOD_HELD | REACH_MOD_TIMED_OUT;
                if (st->kind == S_CLICK && (scenarios[i].end_any & wl3_phase_bit(guest_faction(g)))) must |= REACH_END_DEFERRED | REACH_END_TWICE;
                if (st->kind == S_MOVE && k > 0 && scenarios[i].guest[g][k - 1].c == st->c && scenarios[i].guest[g][k - 1].kind == S_CLICK)
                    must |= REACH_MOVE_HELD | REACH_MOVE_RELEASED | REACH_MOVE_TIMED_OUT;
                if (st->kind == S_LATE_MOVE) must |= REACH_LATE_MOVE_ENDED;
            }
        if (v) {
            printf("FAIL combat_queue_race %s: %s\n", scenarios[i].name, v);
            ++failures;
        } else if ((reached & must) != must) {
            printf("FAIL combat_queue_race %s: no ordering reaches what it covers (0x%X of 0x%X)\n", scenarios[i].name, reached & must, must);
            ++failures;
        }
        printf("  %s: %llu states, %llu terminal\n", scenarios[i].name, explored, terminals);
        total += explored;
        total_terminals += terminals;
    }
    for (size_t i = 0; i < sizeof(controls) / sizeof(controls[0]); ++i) {
        const char *v = explore(&controls[i]);
        char prefix[3] = {0, 0, 0};
        if (v) memcpy(prefix, v, 2);
        if (!v || !strstr(control_finds[i], prefix)) {
            printf("FAIL combat_queue_race %s: expected a %s violation, found %s\n", controls[i].name, control_finds[i], v ? v : "none");
            ++failures;
        } else
            printf("  %s: found \"%s\"\n", controls[i].name, v);
    }
    free(visited);
    free(stack);
    if (failures) return 1;
    printf("PASS combat_queue_race: %llu states explored, %llu terminal, over %zu scenarios; I1-I7 hold in every "
           "ordering, and each of the %zu negative controls finds its violation\n",
           total, total_terminals, sizeof(scenarios) / sizeof(scenarios[0]), sizeof(controls) / sizeof(controls[0]));
    return 0;
}
