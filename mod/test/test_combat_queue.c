/* combat_queue's rules (combat_queue_logic.c): admission, held moves and equipment changes,
 * End Turn's wait, the tick (what drops, finishes, ends, runs and starts, in which order, who hears it, and which
 * questions it asks the shell), a record's lifecycle on the host's copy and its backstops, holds, the waiting cue, the
 * issue counts, the issuing peer's open counts, and the verdict message.
 * Values come from the named constants, so a retuned bound changes no expectation. */
#include "../src/features/combat_queue_logic.h"
#include <stdio.h>
#include <string.h>

static int failures, checks;
static const char *scenario;
#define CHECK(expr) do { ++checks; if (!(expr)) { printf("FAIL combat_queue %s: %s (line %d)\n", scenario, #expr, __LINE__); ++failures; } } while (0)

enum { HOST = 0, GUEST_A = 1, GUEST_B = 232, ENEMY = 4 };
enum { HOST_PC = 101, HOST_PC2 = 102, A_PC = 201, A_PC2 = 202, B_PC = 301, TURRET = 401, TALKER = 402 };

static wl3_phase players_phase(void) {
    return wl3_phase_begin(7, 2, HOST, wl3_phase_bit(HOST) | wl3_phase_bit(GUEST_A) | wl3_phase_bit(GUEST_B), 0, false);
}
static wl3_phase allies_phase(void) {
    return wl3_phase_begin(7, 2, HOST, wl3_phase_bit(HOST) | wl3_phase_bit(GUEST_A) | wl3_phase_bit(GUEST_B), 0, true);
}
static wl3_cq_submit cmd(wl3_cq_class klass, int faction, uint32_t character) {
    wl3_cq_submit s;
    memset(&s, 0, sizeof(s));
    s.klass = klass;
    s.faction = faction;
    s.character = character;
    s.issue = 5;
    s.guest = faction != HOST;
    s.standing = true;
    s.is_free = true;
    s.room = true;
    s.now_ms = 1000;
    s.frame = 50;
    return s;
}
static wl3_cq_admission admit(wl3_cq_queue *q, const wl3_phase *p, wl3_cq_submit s) { return wl3_cq_admit(q, p, &s); }
static wl3_cq_change_submit change(wl3_cq_change kind, int faction, uint32_t character, uint64_t now_ms) {
    wl3_cq_change_submit s;
    memset(&s, 0, sizeof(s));
    s.kind = kind;
    s.faction = faction;
    s.character = character;
    s.now_ms = now_ms;
    s.room = true;
    return s;
}
static wl3_cq_change_admission change_in(wl3_cq_queue *q, const wl3_phase *p, wl3_cq_change_submit s) { return wl3_cq_change_admit(q, p, &s); }
static wl3_cq_record *record_of(wl3_cq_queue *q, uint32_t character) {
    int i = wl3_cq_find(q, character);
    return i >= 0 ? &q->rec[i] : NULL;
}
static wl3_cq_hold hold(uintptr_t action, uint32_t mob, uint64_t since_ms) {
    wl3_cq_hold h;
    memset(&h, 0, sizeof(h));
    h.action = action;
    h.mob_net_id = mob;
    h.owner = mob;
    h.since_ms = since_ms;
    h.bound_ms = WL3_CQ_TIMEOUT_MS;
    return h;
}
static bool hold_add(wl3_cq_queue *q, uintptr_t action, uint32_t mob, uint64_t since_ms) {
    wl3_cq_hold h = hold(action, mob, since_ms);
    return wl3_cq_hold_add(q, &h);
}
static bool carried_add(wl3_cq_queue *q, uintptr_t action, uint32_t mob, int faction, uint64_t since_ms) {
    wl3_cq_hold h = hold(action, mob, since_ms);
    h.faction = faction;
    h.carried = true;
    return wl3_cq_hold_add(q, &h);
}
/* A queue with one running (armed) command of the host's character. */
static void running_host(wl3_cq_queue *q, const wl3_phase *p) {
    memset(q, 0, sizeof(*q));
    admit(q, p, cmd(WL3_CQ_ATTACK, HOST, HOST_PC));
}

static void admission(void) {
    wl3_cq_queue q;
    wl3_phase p = players_phase(), off;
    wl3_cq_admission a, b;
    memset(&q, 0, sizeof(q));
    memset(&off, 0, sizeof(off));

    scenario = "admission: no phase, or a character whose owner isn't a member, passes to the base game";
    CHECK(admit(&q, NULL, cmd(WL3_CQ_ATTACK, GUEST_A, A_PC)).kind == WL3_CQ_PASS);
    CHECK(admit(&q, &off, cmd(WL3_CQ_ATTACK, GUEST_A, A_PC)).kind == WL3_CQ_PASS);
    CHECK(admit(&q, &p, cmd(WL3_CQ_ATTACK, ENEMY, TURRET)).kind == WL3_CQ_PASS);
    CHECK(q.count == 0 && wl3_cq_idle(&q));

    scenario = "admission: an idle queue in the players' stage runs a free character's command at once, armed";
    CHECK(wl3_cq_may_run_now(&q, &p) && !wl3_cq_may_run_now(&q, &off) && !wl3_cq_may_run_now(&q, NULL));
    a = admit(&q, &p, cmd(WL3_CQ_RELOAD, GUEST_A, A_PC));
    CHECK(a.kind == WL3_CQ_RUN && a.id != 0 && a.reason == 0 && q.count == 1);
    CHECK(record_of(&q, A_PC) && record_of(&q, A_PC)->state == WL3_CQ_ARMED && record_of(&q, A_PC)->issue == 5 && record_of(&q, A_PC)->guest);
    CHECK(record_of(&q, A_PC) && record_of(&q, A_PC)->started_frame == 50 && record_of(&q, A_PC)->started_ms == 1000 && record_of(&q, A_PC)->left_acting_frame == -1);
    CHECK(wl3_cq_running(&q) == 0 && !wl3_cq_idle(&q) && !wl3_cq_may_run_now(&q, &p));

    scenario = "admission: behind a running command another character's queues, in arrival order, with its own id, place and what it waits behind";
    b = admit(&q, &p, cmd(WL3_CQ_ATTACK, GUEST_B, B_PC));
    CHECK(b.kind == WL3_CQ_QUEUE && b.id != a.id && record_of(&q, B_PC) && record_of(&q, B_PC)->state == WL3_CQ_QUEUED && q.rec[1].character == B_PC);
    CHECK(record_of(&q, B_PC) && record_of(&q, B_PC)->sent_place == 1 && record_of(&q, B_PC)->sent_behind == A_PC);
    CHECK(admit(&q, &p, cmd(WL3_CQ_CROUCH, HOST, HOST_PC)).kind == WL3_CQ_QUEUE && q.rec[2].character == HOST_PC && q.rec[2].sent_place == 2);

    scenario = "admission: a second command for a character with one queued or running is refused as busy";
    CHECK(admit(&q, &p, cmd(WL3_CQ_ATTACK, GUEST_A, A_PC)).reason == WL3_CQ_R_BUSY);
    CHECK(admit(&q, &p, cmd(WL3_CQ_ATTACK, GUEST_B, B_PC)).reason == WL3_CQ_R_BUSY && q.count == 3);

    scenario = "admission: an ended member's command is refused as ended, a down character's as down";
    p.ended |= wl3_phase_bit(GUEST_B);
    a = admit(&q, &p, cmd(WL3_CQ_ATTACK, GUEST_B, 302));
    CHECK(a.kind == WL3_CQ_REFUSE && a.reason == WL3_CQ_R_ENDED && a.id == 0);
    {
        wl3_cq_submit s = cmd(WL3_CQ_ATTACK, GUEST_A, A_PC2);
        s.standing = false;
        CHECK(admit(&q, &p, s).reason == WL3_CQ_R_DOWN);
    }
    CHECK(q.count == 3);

    scenario = "admission: a full queue refuses the next command";
    memset(&q, 0, sizeof(q));
    p = players_phase();
    for (uint32_t c = 0; c < WL3_CQ_RECORDS; ++c) admit(&q, &p, cmd(WL3_CQ_ATTACK, GUEST_A, 1000 + c));
    CHECK(q.count == WL3_CQ_RECORDS && admit(&q, &p, cmd(WL3_CQ_ATTACK, GUEST_A, 5000)).reason == WL3_CQ_R_FULL);

    scenario = "admission: with no room in the shell a member's command is refused as too many queued, after the ended, down and busy reasons";
    memset(&q, 0, sizeof(q));
    p = players_phase();
    admit(&q, &p, cmd(WL3_CQ_ATTACK, GUEST_A, A_PC));
    {
        wl3_cq_submit s = cmd(WL3_CQ_ATTACK, GUEST_A, A_PC2);
        s.room = false;
        a = admit(&q, &p, s);
        CHECK(a.kind == WL3_CQ_REFUSE && a.reason == WL3_CQ_R_FULL && a.id == 0 && q.count == 1);
        s.character = A_PC;
        CHECK(admit(&q, &p, s).reason == WL3_CQ_R_BUSY);
        s.standing = false;
        CHECK(admit(&q, &p, s).reason == WL3_CQ_R_DOWN);
        s.faction = GUEST_B;
        s.character = B_PC;
        p.ended |= wl3_phase_bit(GUEST_B);
        CHECK(admit(&q, &p, s).reason == WL3_CQ_R_ENDED && q.count == 1);
        p = players_phase();
        s = cmd(WL3_CQ_ATTACK, ENEMY, TURRET);
        s.room = false;
        CHECK(admit(&q, &p, s).kind == WL3_CQ_PASS);
    }

    scenario = "admission: a hold, a queued command or a busy character makes the next one queue, not run";
    memset(&q, 0, sizeof(q));
    hold_add(&q, 0xA0, TURRET, 900);
    CHECK(!wl3_cq_may_run_now(&q, &p) && admit(&q, &p, cmd(WL3_CQ_ATTACK, GUEST_A, A_PC)).kind == WL3_CQ_QUEUE);
    CHECK(record_of(&q, A_PC) && record_of(&q, A_PC)->sent_behind == TURRET);
    wl3_cq_hold_end(&q, 0);
    CHECK(admit(&q, &p, cmd(WL3_CQ_ATTACK, GUEST_B, B_PC)).kind == WL3_CQ_QUEUE);
    memset(&q, 0, sizeof(q));
    {
        wl3_cq_submit s = cmd(WL3_CQ_ATTACK, GUEST_A, A_PC);
        s.is_free = false;
        CHECK(admit(&q, &p, s).kind == WL3_CQ_QUEUE && record_of(&q, A_PC) && record_of(&q, A_PC)->state == WL3_CQ_QUEUED);
    }

    scenario = "admission: in the allies' stage a member's command queues for the players' stage";
    memset(&q, 0, sizeof(q));
    p = allies_phase();
    CHECK(p.stage == WL3_PHASE_ALLIES && !wl3_cq_may_run_now(&q, &p) && admit(&q, &p, cmd(WL3_CQ_ATTACK, GUEST_A, A_PC)).kind == WL3_CQ_QUEUE);

    scenario = "admission: ids skip 0 when the counter wraps";
    memset(&q, 0, sizeof(q));
    p = players_phase();
    q.next_id = UINT32_MAX;
    CHECK(admit(&q, &p, cmd(WL3_CQ_ATTACK, GUEST_A, A_PC)).id == 1);
}

static void changes(void) {
    wl3_cq_queue q;
    wl3_phase p = players_phase(), off;
    wl3_cq_change_admission a, b;
    memset(&off, 0, sizeof(off));
    running_host(&q, &p);
    admit(&q, &p, cmd(WL3_CQ_ATTACK, GUEST_A, A_PC));

    scenario = "changes: with no phase every move and equipment change passes";
    CHECK(change_in(&q, &off, change(WL3_CQ_CHANGE_MOVE, HOST, HOST_PC, 0)).kind == WL3_CQ_CHANGE_ADMIT_PASS);
    CHECK(change_in(&q, NULL, change(WL3_CQ_CHANGE_EQUIPMENT, GUEST_A, A_PC, 0)).kind == WL3_CQ_CHANGE_ADMIT_PASS && q.helds == 0);
    scenario = "changes: a character with no command changes at once; a fight with no queue holds nothing";
    CHECK(change_in(&q, &p, change(WL3_CQ_CHANGE_MOVE, GUEST_A, A_PC2, 0)).kind == WL3_CQ_CHANGE_ADMIT_PASS);
    CHECK(change_in(NULL, &p, change(WL3_CQ_CHANGE_MOVE, GUEST_A, A_PC, 0)).kind == WL3_CQ_CHANGE_ADMIT_PASS && q.helds == 0);
    scenario = "changes: a move, an equipment change or a fitted mod for a character with a running or queued command waits, in arrival order";
    a = change_in(&q, &p, change(WL3_CQ_CHANGE_MOVE, HOST, HOST_PC, 100));
    b = change_in(&q, &p, change(WL3_CQ_CHANGE_MOD, GUEST_A, A_PC, 200));
    CHECK(a.kind == WL3_CQ_CHANGE_ADMIT_HOLD && b.kind == WL3_CQ_CHANGE_ADMIT_HOLD && a.id && b.id && a.id != b.id && q.helds == 2);
    CHECK(q.held[0].character == HOST_PC && q.held[0].kind == WL3_CQ_CHANGE_MOVE && q.held[0].id == a.id && q.held[0].faction == HOST);
    CHECK(q.held[1].character == A_PC && q.held[1].kind == WL3_CQ_CHANGE_MOD && q.held[1].since_ms == 200 && wl3_cq_held_find(&q, A_PC) == 1);
    CHECK(change_in(&q, &p, change(WL3_CQ_CHANGE_EQUIPMENT, GUEST_A, A_PC, 300)).kind == WL3_CQ_CHANGE_ADMIT_HOLD && q.helds == 3);
    CHECK(wl3_cq_find_id(&q, a.id) == -1 && wl3_cq_held_find(&q, B_PC) == -1);
    scenario = "changes: an equip from the inventory and the game's grants pass at once beside the command";
    CHECK(change_in(&q, &p, change(WL3_CQ_CHANGE_TAKEN, GUEST_A, A_PC, 400)).kind == WL3_CQ_CHANGE_ADMIT_PASS);
    CHECK(change_in(&q, &p, change(WL3_CQ_CHANGE_GRANT, GUEST_A, A_PC, 400)).kind == WL3_CQ_CHANGE_ADMIT_PASS && q.helds == 3);
    scenario = "changes: a change for a character whose earlier change still waits waits behind it, though its command has gone";
    wl3_cq_remove(&q, (unsigned)wl3_cq_find(&q, HOST_PC));
    CHECK(change_in(&q, &p, change(WL3_CQ_CHANGE_EQUIPMENT, HOST, HOST_PC, 500)).kind == WL3_CQ_CHANGE_ADMIT_HOLD && q.helds == 4);
    scenario = "changes: a command for a character with a change waiting is refused as busy";
    CHECK(admit(&q, &p, cmd(WL3_CQ_RELOAD, HOST, HOST_PC)).reason == WL3_CQ_R_BUSY && wl3_cq_find(&q, HOST_PC) == -1);
    scenario = "changes: with no room to keep it a move or an equipment change is refused as busy, a mod passes";
    {
        wl3_cq_change_submit s = change(WL3_CQ_CHANGE_MOVE, GUEST_A, A_PC, 600);
        s.room = false;
        a = wl3_cq_change_admit(&q, &p, &s);
        CHECK(a.kind == WL3_CQ_CHANGE_ADMIT_REFUSE && a.reason == WL3_CQ_R_BUSY);
        s.kind = WL3_CQ_CHANGE_EQUIPMENT;
        CHECK(wl3_cq_change_admit(&q, &p, &s).kind == WL3_CQ_CHANGE_ADMIT_REFUSE);
        s.kind = WL3_CQ_CHANGE_MOD;
        CHECK(wl3_cq_change_admit(&q, &p, &s).kind == WL3_CQ_CHANGE_ADMIT_PASS && q.helds == 4);
    }
    scenario = "changes: a full table does the same";
    while (q.helds < WL3_CQ_HELD) change_in(&q, &p, change(WL3_CQ_CHANGE_EQUIPMENT, GUEST_A, A_PC, 700));
    CHECK(change_in(&q, &p, change(WL3_CQ_CHANGE_MOVE, GUEST_A, A_PC, 800)).reason == WL3_CQ_R_BUSY);
    CHECK(change_in(&q, &p, change(WL3_CQ_CHANGE_MOD, GUEST_A, A_PC, 800)).kind == WL3_CQ_CHANGE_ADMIT_PASS && q.helds == WL3_CQ_HELD);

    scenario = "changes: an ended member's move is refused as ended, with or without a queue; its equipment change waits beside its command";
    running_host(&q, &p);
    admit(&q, &p, cmd(WL3_CQ_ATTACK, GUEST_B, B_PC));
    p.ended |= wl3_phase_bit(GUEST_B);
    a = change_in(&q, &p, change(WL3_CQ_CHANGE_MOVE, GUEST_B, B_PC, 0));
    CHECK(a.kind == WL3_CQ_CHANGE_ADMIT_REFUSE && a.reason == WL3_CQ_R_ENDED);
    CHECK(change_in(NULL, &p, change(WL3_CQ_CHANGE_MOVE, GUEST_B, B_PC, 0)).reason == WL3_CQ_R_ENDED);
    CHECK(change_in(&q, &p, change(WL3_CQ_CHANGE_EQUIPMENT, GUEST_B, B_PC, 0)).kind == WL3_CQ_CHANGE_ADMIT_HOLD);
    CHECK(change_in(&q, &p, change(WL3_CQ_CHANGE_EQUIPMENT, GUEST_B, 302, 0)).kind == WL3_CQ_CHANGE_ADMIT_PASS);
    scenario = "changes: a member whose End Turn waits has its move refused as ended";
    CHECK(wl3_cq_defer_end(&q, HOST));
    CHECK(change_in(&q, &p, change(WL3_CQ_CHANGE_MOVE, HOST, HOST_PC2, 0)).reason == WL3_CQ_R_ENDED);
    scenario = "changes: a non-member's moves are the base game's";
    CHECK(change_in(&q, &p, change(WL3_CQ_CHANGE_MOVE, ENEMY, TURRET, 0)).kind == WL3_CQ_CHANGE_ADMIT_PASS);
    scenario = "changes: the row each kind follows (a mod's item leaves the inventory after it, an equip's before it; only a move is refused for an ended member or behind another)";
    CHECK(wl3_cq_rule_for(WL3_CQ_CHANGE_MOVE)->rule == WL3_CQ_HOLD_THEN_REFUSE && wl3_cq_rule_for(WL3_CQ_CHANGE_EQUIPMENT)->rule == WL3_CQ_HOLD_THEN_REFUSE);
    CHECK(wl3_cq_rule_for(WL3_CQ_CHANGE_MOD)->rule == WL3_CQ_HOLD_THEN_RUN && wl3_cq_rule_for(WL3_CQ_CHANGE_TAKEN)->rule == WL3_CQ_PASS_AT_ONCE &&
          wl3_cq_rule_for(WL3_CQ_CHANGE_GRANT)->rule == WL3_CQ_PASS_AT_ONCE);
    CHECK(wl3_cq_rule_for(WL3_CQ_CHANGE_MOVE)->ended_refuses && wl3_cq_rule_for(WL3_CQ_CHANGE_MOVE)->one_waiting);
    for (int k = WL3_CQ_CHANGE_EQUIPMENT; k <= WL3_CQ_CHANGE_GRANT; ++k)
        CHECK(!wl3_cq_rule_for((wl3_cq_change)k)->ended_refuses && !wl3_cq_rule_for((wl3_cq_change)k)->one_waiting);
    scenario = "changes: a move for a character whose earlier move still waits is refused as busy; behind any other change it waits";
    memset(&q, 0, sizeof(q));
    p = players_phase();
    admit(&q, &p, cmd(WL3_CQ_ATTACK, GUEST_A, A_PC));
    CHECK(change_in(&q, &p, change(WL3_CQ_CHANGE_EQUIPMENT, GUEST_A, A_PC, 0)).kind == WL3_CQ_CHANGE_ADMIT_HOLD);
    CHECK(change_in(&q, &p, change(WL3_CQ_CHANGE_MOVE, GUEST_A, A_PC, 10)).kind == WL3_CQ_CHANGE_ADMIT_HOLD);
    a = change_in(&q, &p, change(WL3_CQ_CHANGE_MOVE, GUEST_A, A_PC, 20));
    CHECK(a.kind == WL3_CQ_CHANGE_ADMIT_REFUSE && a.reason == WL3_CQ_R_BUSY && q.helds == 2);
    CHECK(change_in(&q, &p, change(WL3_CQ_CHANGE_MOD, GUEST_A, A_PC, 30)).kind == WL3_CQ_CHANGE_ADMIT_HOLD && q.helds == 3);
    scenario = "changes: a running command a merge carried in, a carried hold its character owns, holds that character's change as a command does";
    memset(&q, 0, sizeof(q));
    p = players_phase();
    carried_add(&q, 0xC0, A_PC, GUEST_A, 0);
    CHECK(wl3_cq_has_command(&q, A_PC) && !wl3_cq_has_command(&q, A_PC2));
    CHECK(change_in(&q, &p, change(WL3_CQ_CHANGE_MOD, GUEST_A, A_PC, 0)).kind == WL3_CQ_CHANGE_ADMIT_HOLD && q.helds == 1);
    CHECK(change_in(&q, &p, change(WL3_CQ_CHANGE_MOVE, GUEST_A, A_PC2, 0)).kind == WL3_CQ_CHANGE_ADMIT_PASS);
    scenario = "changes: any other hold a character owns (a listener's conversation wait, its end-of-turn Prepare) isn't its command: its move and mod pass";
    memset(&q, 0, sizeof(q));
    {
        wl3_cq_hold listener = hold(0xD0, A_PC, 0);
        listener.bound_ms = WL3_CQ_CONVERSATION_MS;
        wl3_cq_hold_add(&q, &listener);
    }
    hold_add(&q, 0xE0, A_PC2, 0);
    CHECK(!wl3_cq_has_command(&q, A_PC) && !wl3_cq_has_command(&q, A_PC2));
    CHECK(change_in(&q, &p, change(WL3_CQ_CHANGE_MOVE, GUEST_A, A_PC, 0)).kind == WL3_CQ_CHANGE_ADMIT_PASS);
    CHECK(change_in(&q, &p, change(WL3_CQ_CHANGE_MOD, GUEST_A, A_PC2, 0)).kind == WL3_CQ_CHANGE_ADMIT_PASS && q.helds == 0);
    scenario = "changes: a held change keeps the queue from being idle";
    memset(&q, 0, sizeof(q));
    p = players_phase();
    admit(&q, &p, cmd(WL3_CQ_ATTACK, GUEST_A, A_PC));
    change_in(&q, &p, change(WL3_CQ_CHANGE_MOD, GUEST_A, A_PC, 0));
    wl3_cq_remove(&q, 0);
    CHECK(q.count == 0 && q.holds == 0 && q.helds == 1 && !wl3_cq_idle(&q));
}

/* ---- the tick against a scripted host copy ---- */
typedef struct {
    uint32_t character;
    int reason, recheck;
    bool busy, down, talking;
    int action_state;
    unsigned live;
} fake_char;
typedef struct {
    fake_char c[8];
    unsigned n;
    uintptr_t listed[8];
    unsigned listed_n;
    uint32_t asked_free[16], asked_check[16];
    unsigned free_n, check_n, observed;
} fake_host;
static fake_char *char_of(fake_host *h, uint32_t character) {
    for (unsigned i = 0; i < h->n; ++i)
        if (h->c[i].character == character) return &h->c[i];
    memset(&h->c[h->n], 0, sizeof(h->c[0]));
    h->c[h->n].character = character;
    h->c[h->n].action_state = WL3_CQ_ACTING_STATE;
    h->c[h->n].live = 1;
    return &h->c[h->n++];
}
static int fake_queued_reason(void *ctx, const wl3_cq_record *r) { return char_of(ctx, r->character)->reason; }
static void fake_observe(void *ctx, const wl3_cq_record *r, wl3_cq_obs *o) {
    fake_char *c = char_of(ctx, r->character);
    ++((fake_host *)ctx)->observed;
    o->standing = !c->down;
    o->action_state = c->action_state;
    o->live = c->live;
    o->talking = c->talking;
    o->frame = -999;
}
static bool fake_hold_listed(void *ctx, const wl3_cq_hold *h) {
    fake_host *f = ctx;
    for (unsigned i = 0; i < f->listed_n; ++i)
        if (f->listed[i] == h->action) return true;
    return false;
}
static bool fake_is_free(void *ctx, const wl3_cq_record *r) {
    fake_host *f = ctx;
    if (f->free_n < 16) f->asked_free[f->free_n] = r->character;
    ++f->free_n;
    return !char_of(f, r->character)->busy;
}
static int fake_recheck(void *ctx, const wl3_cq_record *r) {
    fake_host *f = ctx;
    if (f->check_n < 16) f->asked_check[f->check_n] = r->character;
    ++f->check_n;
    return char_of(f, r->character)->recheck;
}
static int owner_faction(uint32_t character) { return character / 100 == 1 ? HOST : character / 100 == 2 ? GUEST_A : character / 100 == 3 ? GUEST_B : ENEMY; }
static bool fake_acting(void *ctx, int faction, uint32_t *who) {
    fake_host *f = ctx;
    for (unsigned i = 0; i < f->n; ++i)
        if (owner_faction(f->c[i].character) == faction && !f->c[i].down && f->c[i].action_state == WL3_CQ_ACTING_STATE) {
            *who = f->c[i].character;
            return true;
        }
    return false;
}
static wl3_cq_facts facts_of(fake_host *h) {
    wl3_cq_facts f = {h, fake_queued_reason, fake_observe, fake_hold_listed, fake_is_free, fake_recheck, fake_acting};
    return f;
}
static wl3_cq_effects fx;
static void ticked(wl3_cq_queue *q, const wl3_phase *p, fake_host *h, uint64_t now_ms, int frame) {
    wl3_cq_facts f = facts_of(h);
    h->free_n = h->check_n = h->observed = 0;
    wl3_cq_tick(q, p, now_ms, frame, &f, &fx);
}
/* The character whose record the last tick started; 0 for none, and for more than one. */
static uint32_t started(void) {
    unsigned n = 0;
    uint32_t who = 0;
    for (unsigned i = 0; i < fx.n; ++i)
        if (fx.fx[i].kind == WL3_CQ_FX_START) {
            who = fx.fx[i].rec.character;
            ++n;
        }
    return n == 1 ? who : 0;
}
static const wl3_cq_effect *effect(wl3_cq_fx_kind kind, uint32_t character) {
    for (unsigned i = 0; i < fx.n; ++i)
        if (fx.fx[i].kind == kind && (fx.fx[i].kind == WL3_CQ_FX_HOLD_END || fx.fx[i].rec.character == character)) return &fx.fx[i];
    return NULL;
}
static unsigned effects_of(wl3_cq_fx_kind kind) {
    unsigned n = 0;
    for (unsigned i = 0; i < fx.n; ++i) n += fx.fx[i].kind == kind;
    return n;
}
/* The held changes run or are refused in arrival order, so they rank together. */
static int rank(wl3_cq_fx_kind kind) { return kind == WL3_CQ_FX_CHANGE_REFUSE ? WL3_CQ_FX_CHANGE_RUN : (int)kind; }
static bool fx_in_order(void) {
    for (unsigned i = 1; i < fx.n; ++i)
        if (rank(fx.fx[i].kind) < rank(fx.fx[i - 1].kind)) return false;
    return true;
}
static int index_of(wl3_cq_fx_kind kind, uint32_t who) {
    for (unsigned i = 0; i < fx.n; ++i) {
        const wl3_cq_effect *e = &fx.fx[i];
        uint32_t of = kind == WL3_CQ_FX_END ? (uint32_t)e->faction
                      : kind == WL3_CQ_FX_CHANGE_RUN || kind == WL3_CQ_FX_CHANGE_REFUSE ? e->held.character
                                                                                        : e->rec.character;
        if (e->kind == kind && of == who) return (int)i;
    }
    return -1;
}
static const wl3_cq_effect *of_kind(wl3_cq_fx_kind kind, uint32_t who) {
    int i = index_of(kind, who);
    return i >= 0 ? &fx.fx[i] : NULL;
}

static void tick_drops(void) {
    wl3_cq_queue q;
    wl3_phase p = players_phase();
    fake_host h;
    const wl3_cq_effect *e;
    memset(&h, 0, sizeof(h));
    running_host(&q, &p);
    admit(&q, &p, cmd(WL3_CQ_ATTACK, GUEST_A, A_PC));
    admit(&q, &p, cmd(WL3_CQ_ATTACK, GUEST_A, A_PC2));
    admit(&q, &p, cmd(WL3_CQ_ATTACK, GUEST_B, B_PC));
    admit(&q, &p, cmd(WL3_CQ_RELOAD, HOST, HOST_PC2));
    scenario = "tick drops: queued records stay while their member acts and the shell has no reason";
    ticked(&q, &p, &h, 1000, 60);
    CHECK(!started() && effects_of(WL3_CQ_FX_DROP) == 0 && q.count == 5);
    scenario = "tick drops: an ended member's queued records drop as ended, its issuer told";
    p.ended |= wl3_phase_bit(GUEST_A);
    ticked(&q, &p, &h, 1000, 61);
    e = effect(WL3_CQ_FX_DROP, A_PC);
    CHECK(e && e->why == WL3_CQ_R_ENDED && e->at == WL3_CQ_AT_QUEUED && e->notify && e->rec.issue == 5 && e->rec.guest);
    CHECK(effect(WL3_CQ_FX_DROP, A_PC2) && effects_of(WL3_CQ_FX_DROP) == 2 && q.count == 3 && !record_of(&q, A_PC));
    scenario = "tick drops: a member no longer in the phase drops as ended";
    p.members &= ~wl3_phase_bit(GUEST_B);
    ticked(&q, &p, &h, 1000, 62);
    CHECK(effect(WL3_CQ_FX_DROP, B_PC) && effect(WL3_CQ_FX_DROP, B_PC)->why == WL3_CQ_R_ENDED);
    scenario = "tick drops: the shell's own reason drops it; a guest who left is dropped untold";
    p = players_phase();
    admit(&q, &p, cmd(WL3_CQ_ATTACK, GUEST_A, A_PC));
    admit(&q, &p, cmd(WL3_CQ_ATTACK, GUEST_B, B_PC));
    char_of(&h, HOST_PC2)->reason = WL3_CQ_R_GONE;
    char_of(&h, B_PC)->reason = WL3_CQ_R_LEFT;
    ticked(&q, &p, &h, 1000, 63);
    CHECK(effect(WL3_CQ_FX_DROP, HOST_PC2) && effect(WL3_CQ_FX_DROP, HOST_PC2)->why == WL3_CQ_R_GONE && effect(WL3_CQ_FX_DROP, HOST_PC2)->notify);
    CHECK(effect(WL3_CQ_FX_DROP, B_PC) && !effect(WL3_CQ_FX_DROP, B_PC)->notify && q.count == 2 && record_of(&q, A_PC));
    scenario = "tick drops: the running record isn't judged as a queued one";
    p.ended |= wl3_phase_bit(HOST);
    ticked(&q, &p, &h, 1000, 64);
    CHECK(!effect(WL3_CQ_FX_DROP, HOST_PC) && record_of(&q, HOST_PC));
}

static void tick_running(void) {
    wl3_cq_queue q;
    wl3_phase p = players_phase();
    fake_host h;
    memset(&h, 0, sizeof(h));
    running_host(&q, &p);
    wl3_cq_added(&q.rec[0]);
    admit(&q, &p, cmd(WL3_CQ_ATTACK, GUEST_A, A_PC));
    scenario = "tick running: the running record is observed with the tick's frame and time; while it runs nothing starts and no free test is asked";
    ticked(&q, &p, &h, 2000, 70);
    CHECK(!started() && h.observed == 1 && h.free_n == 0 && h.check_n == 0 && fx.n == 0);
    scenario = "tick running: once its actions are gone it finishes, and the first queued one starts in the same tick";
    char_of(&h, HOST_PC)->live = 0;
    ticked(&q, &p, &h, 2100, 71);
    CHECK(started() == A_PC && effect(WL3_CQ_FX_FINISH, HOST_PC) && effect(WL3_CQ_FX_FINISH, HOST_PC)->why == WL3_CQ_DONE_ACTIONS);
    CHECK(effect(WL3_CQ_FX_START, A_PC) && q.rec[0].state == WL3_CQ_ARMED && q.rec[0].started_ms == 2100 && q.rec[0].started_frame == 71);
    CHECK(effect(WL3_CQ_FX_START, A_PC) && effect(WL3_CQ_FX_START, A_PC)->rec.state == WL3_CQ_ARMED && fx_in_order());
    scenario = "tick running: an armed record past the arming grace out of the acting state finishes as not started";
    char_of(&h, A_PC)->action_state = 2;
    char_of(&h, A_PC)->live = 0;
    ticked(&q, &p, &h, 2200, 71 + WL3_CQ_ARMING_FRAMES - 1);
    CHECK(!started() && q.count == 1);
    ticked(&q, &p, &h, 2200, 71 + WL3_CQ_ARMING_FRAMES);
    CHECK(effect(WL3_CQ_FX_FINISH, A_PC) && effect(WL3_CQ_FX_FINISH, A_PC)->why == WL3_CQ_DONE_NO_ACTION && q.count == 0);
}

static void tick_holds(void) {
    wl3_cq_queue q;
    wl3_phase p = players_phase();
    fake_host h;
    wl3_cq_hold talk = hold(0xC0, TURRET, 100);
    memset(&h, 0, sizeof(h));
    memset(&q, 0, sizeof(q));
    hold_add(&q, 0xA0, TURRET, 100);
    hold_add(&q, 0xB0, 402, 100);
    talk.bound_ms = WL3_CQ_CONVERSATION_MS;
    wl3_cq_hold_add(&q, &talk);
    admit(&q, &p, cmd(WL3_CQ_ATTACK, GUEST_A, A_PC));
    h.listed[h.listed_n++] = 0xA0;
    h.listed[h.listed_n++] = 0xC0;
    scenario = "tick holds: a hold whose action left its list ends; the listed ones stay and keep the queue from starting";
    ticked(&q, &p, &h, 200, 80);
    CHECK(!started() && effects_of(WL3_CQ_FX_HOLD_END) == 1 && effect(WL3_CQ_FX_HOLD_END, 0)->hold.action == 0xB0);
    CHECK(effect(WL3_CQ_FX_HOLD_END, 0) && effect(WL3_CQ_FX_HOLD_END, 0)->why == WL3_CQ_HOLD_LEFT && q.holds == 2 && h.free_n == 0);
    scenario = "tick holds: a listed hold ends at its own bound: an attack's timeout, a conversation's wait its longer one";
    ticked(&q, &p, &h, 100 + WL3_CQ_TIMEOUT_MS - 1, 81);
    CHECK(effects_of(WL3_CQ_FX_HOLD_END) == 0);
    ticked(&q, &p, &h, 100 + WL3_CQ_TIMEOUT_MS, 82);
    CHECK(effects_of(WL3_CQ_FX_HOLD_END) == 1 && effect(WL3_CQ_FX_HOLD_END, 0)->why == WL3_CQ_HOLD_TIMED_OUT && q.holds == 1 && q.hold[0].action == 0xC0);
    CHECK(!effect(WL3_CQ_FX_START, A_PC));
    ticked(&q, &p, &h, 100 + WL3_CQ_CONVERSATION_MS, 83);
    CHECK(effect(WL3_CQ_FX_HOLD_END, 0) && effect(WL3_CQ_FX_HOLD_END, 0)->hold.action == 0xC0 && q.holds == 0);
    scenario = "tick holds: with the last hold gone the queued command starts in the same tick";
    CHECK(effect(WL3_CQ_FX_START, A_PC) && fx_in_order());
}

static void tick_release(void) {
    wl3_cq_queue q;
    wl3_phase p = players_phase(), allies = allies_phase();
    fake_host h;
    const wl3_cq_effect *e;
    memset(&h, 0, sizeof(h));
    memset(&q, 0, sizeof(q));
    hold_add(&q, 0xA0, TURRET, 0);
    admit(&q, &p, cmd(WL3_CQ_ATTACK, GUEST_A, A_PC));
    admit(&q, &p, cmd(WL3_CQ_ATTACK, GUEST_B, B_PC));
    admit(&q, &p, cmd(WL3_CQ_ATTACK, HOST, HOST_PC));
    wl3_cq_hold_end(&q, 0);
    scenario = "tick release: in the allies' stage nothing starts and nobody is asked if free";
    ticked(&q, &allies, &h, 0, 90);
    CHECK(!started() && h.free_n == 0 && q.count == 3);
    scenario = "tick release: a busy head (walking) doesn't hold the free command behind it, asked in arrival order";
    char_of(&h, A_PC)->busy = true;
    ticked(&q, &p, &h, 0, 91);
    CHECK(started() == B_PC && h.free_n == 2 && h.asked_free[0] == A_PC && h.asked_free[1] == B_PC);
    CHECK(h.check_n == 1 && h.asked_check[0] == B_PC && effect(WL3_CQ_FX_START, B_PC) && q.rec[1].state == WL3_CQ_ARMED);
    scenario = "tick release: the head that waited hears it is now behind the started one; the host's own record hears nothing";
    e = effect(WL3_CQ_FX_QUEUED, A_PC);
    CHECK(e && e->rec.sent_place == 1 && e->rec.sent_behind == B_PC && !effect(WL3_CQ_FX_QUEUED, HOST_PC) && fx_in_order());
    scenario = "tick release: a queued guest whose place and what it waits behind are unchanged hears nothing more";
    ticked(&q, &p, &h, 0, 92);
    CHECK(fx.n == 0);

    scenario = "tick release: a failed re-check drops the record, its issuer told, and the next free one is tried in the same tick";
    memset(&h, 0, sizeof(h));
    memset(&q, 0, sizeof(q));
    hold_add(&q, 0xA0, TURRET, 0);
    admit(&q, &p, cmd(WL3_CQ_ATTACK, GUEST_A, A_PC));
    admit(&q, &p, cmd(WL3_CQ_ATTACK, GUEST_B, B_PC));
    admit(&q, &p, cmd(WL3_CQ_ATTACK, HOST, HOST_PC));
    wl3_cq_hold_end(&q, 0);
    char_of(&h, A_PC)->recheck = WL3_CQ_G_OUT_OF_RANGE;
    char_of(&h, B_PC)->recheck = WL3_CQ_R_GONE;
    ticked(&q, &p, &h, 0, 93);
    CHECK(started() == HOST_PC && h.check_n == 3 && effect(WL3_CQ_FX_START, HOST_PC) && q.count == 1);
    e = effect(WL3_CQ_FX_DROP, A_PC);
    CHECK(e && e->why == WL3_CQ_G_OUT_OF_RANGE && e->at == WL3_CQ_AT_RECHECK && e->notify && effect(WL3_CQ_FX_DROP, B_PC));
    scenario = "tick release: nobody free starts nothing";
    memset(&q, 0, sizeof(q));
    hold_add(&q, 0xA0, TURRET, 0);
    admit(&q, &p, cmd(WL3_CQ_ATTACK, GUEST_A, A_PC));
    wl3_cq_hold_end(&q, 0);
    char_of(&h, A_PC)->busy = true;
    char_of(&h, A_PC)->recheck = 0;
    ticked(&q, &p, &h, 0, 94);
    CHECK(!started() && h.free_n == 1 && h.check_n == 0 && q.rec[0].state == WL3_CQ_QUEUED);
}

static void arrival_recheck(void) {
    wl3_cq_queue q;
    wl3_phase p = players_phase();
    const wl3_cq_effect *e;
    wl3_cq_admission a;
    scenario = "arrival re-check: the AP verdict: enough and exactly enough run, short and none drop as no-ap, a free attack runs at 0";
    CHECK(wl3_cq_ap_reason(4, 6) == 0 && wl3_cq_ap_reason(4, 4) == 0);
    CHECK(wl3_cq_ap_reason(7, 5) == WL3_CQ_G_NO_AP && wl3_cq_ap_reason(7, 0) == WL3_CQ_G_NO_AP && wl3_cq_ap_reason(1, 0) == WL3_CQ_G_NO_AP);
    CHECK(wl3_cq_ap_reason(0, 0) == 0);
    scenario = "arrival re-check: a cost the shell can't read leaves the AP to the game's own test";
    CHECK(wl3_cq_ap_reason(-1, 0) == 0);

    scenario = "arrival re-check: a command the queue runs at once is armed";
    memset(&q, 0, sizeof(q));
    a = admit(&q, &p, cmd(WL3_CQ_ATTACK, GUEST_A, A_PC));
    CHECK(a.kind == WL3_CQ_RUN && record_of(&q, A_PC) && record_of(&q, A_PC)->state == WL3_CQ_ARMED && !wl3_cq_idle(&q));

    scenario = "arrival re-check: short AP drops it on arrival as no-ap, its issuer told as at a release, and the queue is idle for the next";
    memset(&q, 0, sizeof(q));
    a = admit(&q, &p, cmd(WL3_CQ_ATTACK, GUEST_A, A_PC));
    wl3_cq_drop_on_arrival(&q, a.id, wl3_cq_ap_reason(7, 5), &fx);
    e = effect(WL3_CQ_FX_DROP, A_PC);
    CHECK(fx.n == 1 && e && e->why == WL3_CQ_G_NO_AP && e->at == WL3_CQ_AT_ARRIVAL && e->notify && e->rec.issue == 5 && e->rec.guest &&
          e->rec.faction == GUEST_A && e->rec.klass == WL3_CQ_ATTACK && e->rec.character == A_PC);
    CHECK(q.count == 0 && !record_of(&q, A_PC) && wl3_cq_idle(&q) && wl3_cq_may_run_now(&q, &p));
    scenario = "arrival re-check: guest B's command after the drop runs at once";
    a = admit(&q, &p, cmd(WL3_CQ_ATTACK, GUEST_B, B_PC));
    CHECK(a.kind == WL3_CQ_RUN && record_of(&q, B_PC) && record_of(&q, B_PC)->state == WL3_CQ_ARMED);

    scenario = "arrival re-check: at 0 AP a paid attack drops";
    memset(&q, 0, sizeof(q));
    a = admit(&q, &p, cmd(WL3_CQ_ATTACK, GUEST_B, B_PC));
    wl3_cq_drop_on_arrival(&q, a.id, wl3_cq_ap_reason(7, 0), &fx);
    CHECK(fx.n == 1 && effect(WL3_CQ_FX_DROP, B_PC) && effect(WL3_CQ_FX_DROP, B_PC)->why == WL3_CQ_G_NO_AP && q.count == 0);

    scenario = "arrival re-check: any other failed re-check drops with its own reason; a guest who left is told nothing";
    memset(&q, 0, sizeof(q));
    a = admit(&q, &p, cmd(WL3_CQ_ATTACK, GUEST_A, A_PC));
    wl3_cq_drop_on_arrival(&q, a.id, WL3_CQ_G_OUT_OF_SIGHT, &fx);
    CHECK(fx.n == 1 && effect(WL3_CQ_FX_DROP, A_PC) && effect(WL3_CQ_FX_DROP, A_PC)->why == WL3_CQ_G_OUT_OF_SIGHT &&
          effect(WL3_CQ_FX_DROP, A_PC)->notify && effect(WL3_CQ_FX_DROP, A_PC)->at == WL3_CQ_AT_ARRIVAL);
    a = admit(&q, &p, cmd(WL3_CQ_RELOAD, GUEST_A, A_PC));
    wl3_cq_drop_on_arrival(&q, a.id, WL3_CQ_R_LEFT, &fx);
    CHECK(fx.n == 1 && effect(WL3_CQ_FX_DROP, A_PC) && !effect(WL3_CQ_FX_DROP, A_PC)->notify && q.count == 0);
    scenario = "arrival re-check: an id the queue doesn't hold emits nothing";
    wl3_cq_drop_on_arrival(&q, 9999, WL3_CQ_G_NO_AP, &fx);
    CHECK(fx.n == 0);
    CHECK(!strcmp(wl3_cq_reason_name(WL3_CQ_G_NO_AP), "no-ap"));
}

static void tick_failures_and_retire(void) {
    wl3_cq_queue q;
    wl3_phase p = players_phase();
    const wl3_cq_effect *e;
    running_host(&q, &p);
    admit(&q, &p, cmd(WL3_CQ_ATTACK, GUEST_A, A_PC));
    hold_add(&q, 0xA0, TURRET, 0);
    hold_add(&q, 0xB0, 402, 0);
    scenario = "run failed: the started record drops as could not start, at its run, its issuer told";
    wl3_cq_run_failed(&q, q.rec[0].id, &fx);
    e = effect(WL3_CQ_FX_DROP, HOST_PC);
    CHECK(fx.n == 1 && e && e->why == WL3_CQ_R_REPLAY && e->at == WL3_CQ_AT_RUN && e->notify && q.count == 1 && wl3_cq_running(&q) == -1);
    wl3_cq_run_failed(&q, 9999, &fx);
    CHECK(fx.n == 0 && q.count == 1);
    scenario = "retire: the queued drop as the fight's end, the running one finishes with the phase, every hold ends";
    running_host(&q, &p);
    admit(&q, &p, cmd(WL3_CQ_ATTACK, GUEST_A, A_PC));
    hold_add(&q, 0xA0, TURRET, 0);
    hold_add(&q, 0xB0, 402, 0);
    wl3_cq_retire(&q, &fx);
    e = effect(WL3_CQ_FX_DROP, A_PC);
    CHECK(e && e->why == WL3_CQ_R_FIGHT_ENDED && e->at == WL3_CQ_AT_PHASE_END && e->notify);
    CHECK(effect(WL3_CQ_FX_FINISH, HOST_PC) && effect(WL3_CQ_FX_FINISH, HOST_PC)->why == WL3_CQ_DONE_PHASE_ENDED);
    CHECK(effects_of(WL3_CQ_FX_HOLD_END) == 2 && effect(WL3_CQ_FX_HOLD_END, 0)->why == WL3_CQ_HOLD_PHASE_ENDED && wl3_cq_idle(&q));
}

static void tick_changes(void) {
    wl3_cq_queue q;
    wl3_phase p = players_phase();
    fake_host h;
    const wl3_cq_effect *e;
    memset(&h, 0, sizeof(h));
    running_host(&q, &p);
    wl3_cq_added(&q.rec[0]);
    admit(&q, &p, cmd(WL3_CQ_ATTACK, GUEST_A, A_PC));
    change_in(&q, &p, change(WL3_CQ_CHANGE_MOVE, HOST, HOST_PC, 0));
    change_in(&q, &p, change(WL3_CQ_CHANGE_MOD, GUEST_A, A_PC, 0));
    change_in(&q, &p, change(WL3_CQ_CHANGE_EQUIPMENT, HOST, HOST_PC, 0));
    scenario = "tick changes: while their characters' commands run or wait, held changes wait";
    ticked(&q, &p, &h, 1000, 10);
    CHECK(effects_of(WL3_CQ_FX_CHANGE_RUN) == 0 && effects_of(WL3_CQ_FX_CHANGE_REFUSE) == 0 && q.helds == 3);
    scenario = "tick changes: once a command has finished its character's changes run in arrival order, before the next command starts";
    char_of(&h, HOST_PC)->live = 0;
    ticked(&q, &p, &h, 1100, 11);
    CHECK(effects_of(WL3_CQ_FX_CHANGE_RUN) == 2 && fx.n == 4 && fx.fx[0].kind == WL3_CQ_FX_FINISH && fx.fx[3].kind == WL3_CQ_FX_START);
    CHECK(fx.fx[1].held.kind == WL3_CQ_CHANGE_MOVE && fx.fx[2].held.kind == WL3_CQ_CHANGE_EQUIPMENT && fx.fx[1].why == WL3_CQ_CHANGE_FREE);
    CHECK(fx.fx[3].rec.character == A_PC && fx_in_order() && q.helds == 1 && q.held[0].character == A_PC);
    scenario = "tick changes: past the bound a mod runs; a move or an equipment change is refused as busy";
    change_in(&q, &p, change(WL3_CQ_CHANGE_MOVE, GUEST_A, A_PC, 1100));
    ticked(&q, &p, &h, WL3_CQ_CHANGE_HOLD_MS - 1, 12);
    CHECK(effects_of(WL3_CQ_FX_CHANGE_RUN) == 0 && effects_of(WL3_CQ_FX_CHANGE_REFUSE) == 0 && q.helds == 2);
    ticked(&q, &p, &h, WL3_CQ_CHANGE_HOLD_MS, 13);
    e = of_kind(WL3_CQ_FX_CHANGE_RUN, A_PC);
    CHECK(e && e->why == WL3_CQ_CHANGE_TIMED_OUT && e->held.kind == WL3_CQ_CHANGE_MOD && fx.n == 1 && q.helds == 1);
    ticked(&q, &p, &h, 1100 + WL3_CQ_CHANGE_HOLD_MS, 14);
    e = of_kind(WL3_CQ_FX_CHANGE_REFUSE, A_PC);
    CHECK(e && e->why == WL3_CQ_R_BUSY && e->held.kind == WL3_CQ_CHANGE_MOVE && q.helds == 0 && record_of(&q, A_PC));
    scenario = "tick changes: a held move whose member has ended meanwhile is refused as ended; its equipment change waits on";
    change_in(&q, &p, change(WL3_CQ_CHANGE_MOVE, GUEST_A, A_PC, 2000));
    change_in(&q, &p, change(WL3_CQ_CHANGE_EQUIPMENT, GUEST_A, A_PC, 2000));
    p.ended |= wl3_phase_bit(GUEST_A);
    ticked(&q, &p, &h, 2001, 15);
    e = of_kind(WL3_CQ_FX_CHANGE_REFUSE, A_PC);
    CHECK(e && e->why == WL3_CQ_R_ENDED && e->held.kind == WL3_CQ_CHANGE_MOVE && q.helds == 1 && q.held[0].kind == WL3_CQ_CHANGE_EQUIPMENT);
    scenario = "retire: the held changes run with the phase's end";
    wl3_cq_retire(&q, &fx);
    e = of_kind(WL3_CQ_FX_CHANGE_RUN, A_PC);
    CHECK(e && e->why == WL3_CQ_CHANGE_PHASE_ENDED && q.helds == 0 && wl3_cq_idle(&q) && fx_in_order());

    scenario = "tick changes: a change held behind a carried hold its character owns runs once the hold has ended, in the same tick";
    memset(&q, 0, sizeof(q));
    memset(&h, 0, sizeof(h));
    p = players_phase();
    carried_add(&q, 0xC0, A_PC, GUEST_A, 0);
    h.listed[h.listed_n++] = 0xC0;
    change_in(&q, &p, change(WL3_CQ_CHANGE_MOD, GUEST_A, A_PC, 0));
    ticked(&q, &p, &h, 100, 1);
    CHECK(effects_of(WL3_CQ_FX_CHANGE_RUN) == 0 && q.helds == 1 && q.holds == 1);
    h.listed_n = 0;
    ticked(&q, &p, &h, 200, 2);
    e = of_kind(WL3_CQ_FX_CHANGE_RUN, A_PC);
    CHECK(effects_of(WL3_CQ_FX_HOLD_END) == 1 && e && e->why == WL3_CQ_CHANGE_FREE && q.helds == 0 && fx_in_order());

    scenario = "cleanup: each held change goes as at its bound, in arrival order: a mod is fitted, a move or an equipment change is refused as the fight's end";
    memset(&q, 0, sizeof(q));
    admit(&q, &p, cmd(WL3_CQ_ATTACK, GUEST_A, A_PC));
    change_in(&q, &p, change(WL3_CQ_CHANGE_MOVE, GUEST_A, A_PC, 0));
    change_in(&q, &p, change(WL3_CQ_CHANGE_MOD, GUEST_A, A_PC, 0));
    change_in(&q, &p, change(WL3_CQ_CHANGE_EQUIPMENT, GUEST_A, A_PC, 0));
    wl3_cq_drop_changes(&q, &fx);
    CHECK(fx.n == 3 && q.helds == 0 && q.count == 1);
    CHECK(fx.fx[0].kind == WL3_CQ_FX_CHANGE_REFUSE && fx.fx[0].why == WL3_CQ_R_FIGHT_ENDED && fx.fx[0].held.kind == WL3_CQ_CHANGE_MOVE);
    CHECK(fx.fx[1].kind == WL3_CQ_FX_CHANGE_RUN && fx.fx[1].why == WL3_CQ_CHANGE_CLEANED_UP && fx.fx[1].held.kind == WL3_CQ_CHANGE_MOD);
    CHECK(fx.fx[2].kind == WL3_CQ_FX_CHANGE_REFUSE && fx.fx[2].why == WL3_CQ_R_FIGHT_ENDED && fx.fx[2].held.kind == WL3_CQ_CHANGE_EQUIPMENT);
    wl3_cq_drop_changes(&q, &fx);
    CHECK(fx.n == 0);
}

/* The faction's attack has left its list and its End Turn waits; the character keeps char_of's acting state. */
static void waiting_end_after_attack(wl3_cq_queue *q, const wl3_phase *p, fake_host *h, int faction, uint32_t pc) {
    memset(q, 0, sizeof(*q));
    memset(h, 0, sizeof(*h));
    admit(q, p, cmd(WL3_CQ_ATTACK, faction, pc));
    wl3_cq_added(&q->rec[0]);
    wl3_cq_defer_end(q, faction);
    char_of(h, pc)->live = 0;
}
static void ending(void) {
    wl3_cq_queue q;
    wl3_phase p = players_phase();
    fake_host h;
    const wl3_cq_effect *e;
    memset(&h, 0, sizeof(h));
    memset(&q, 0, sizeof(q));
    scenario = "ending: End Turn for a member with nothing queued or running doesn't wait";
    CHECK(!wl3_cq_defer_end(&q, GUEST_A) && !wl3_cq_ending(&q, GUEST_A));
    scenario = "ending: a member's running or queued command makes its End Turn wait, however often it's asked; another member's doesn't";
    running_host(&q, &p);
    wl3_cq_added(&q.rec[0]);
    admit(&q, &p, cmd(WL3_CQ_ATTACK, GUEST_A, A_PC));
    CHECK(wl3_cq_defer_end(&q, HOST) && wl3_cq_defer_end(&q, HOST) && wl3_cq_ending(&q, HOST) && !wl3_cq_ending(&q, GUEST_A));
    CHECK(wl3_cq_defer_end(&q, GUEST_A) && !wl3_cq_defer_end(&q, GUEST_B) && !wl3_cq_ending(&q, GUEST_B));
    scenario = "ending: a member whose End Turn waits has a new command refused as ended";
    CHECK(admit(&q, &p, cmd(WL3_CQ_RELOAD, HOST, HOST_PC2)).reason == WL3_CQ_R_ENDED && q.count == 2);
    scenario = "ending: while its command runs nothing is due";
    ticked(&q, &p, &h, 1000, 10);
    CHECK(effects_of(WL3_CQ_FX_END) == 0 && wl3_cq_ending(&q, HOST));
    scenario = "ending: the End Turn is due in the tick its member's last command leaves with its character settled, after the finish and before the next start";
    char_of(&h, HOST_PC)->live = 0;
    char_of(&h, HOST_PC)->action_state = 2;
    ticked(&q, &p, &h, 1100, 11);
    e = of_kind(WL3_CQ_FX_END, HOST);
    CHECK(e && e->why == WL3_CQ_END_DUE && e->rec.character == 0 && !(q.unsettled & wl3_phase_bit(HOST)));
    CHECK(index_of(WL3_CQ_FX_END, HOST) < index_of(WL3_CQ_FX_START, A_PC) && fx_in_order() && !wl3_cq_ending(&q, HOST) && wl3_cq_ending(&q, GUEST_A));
    ticked(&q, &p, &h, 1200, 12);
    CHECK(effects_of(WL3_CQ_FX_END) == 0);
    scenario = "ending: a held change keeps its member's End Turn waiting until it has run, and runs first";
    change_in(&q, &p, change(WL3_CQ_CHANGE_MOD, GUEST_A, A_PC, 1200));
    char_of(&h, A_PC)->live = 0;
    char_of(&h, A_PC)->action_state = 2;
    wl3_cq_added(&q.rec[0]);
    ticked(&q, &p, &h, 1300, 13);
    CHECK(index_of(WL3_CQ_FX_FINISH, A_PC) >= 0 && index_of(WL3_CQ_FX_FINISH, A_PC) < index_of(WL3_CQ_FX_CHANGE_RUN, A_PC));
    CHECK(index_of(WL3_CQ_FX_CHANGE_RUN, A_PC) < index_of(WL3_CQ_FX_END, GUEST_A) && of_kind(WL3_CQ_FX_END, GUEST_A)->why == WL3_CQ_END_DUE);
    scenario = "ending: while its member's last command has left but that character still acts, the End Turn waits; it runs once the character settles";
    {
        wl3_cq_queue s;
        fake_host sh;
        waiting_end_after_attack(&s, &p, &sh, GUEST_B, B_PC);
        ticked(&s, &p, &sh, 4000, 18);
        CHECK(index_of(WL3_CQ_FX_FINISH, B_PC) >= 0 && effects_of(WL3_CQ_FX_END) == 0 && wl3_cq_ending(&s, GUEST_B) &&
              (s.unsettled & wl3_phase_bit(GUEST_B)));
        char_of(&sh, B_PC)->action_state = 2;
        ticked(&s, &p, &sh, 4001, 19);
        CHECK(of_kind(WL3_CQ_FX_END, GUEST_B) && of_kind(WL3_CQ_FX_END, GUEST_B)->why == WL3_CQ_END_DUE && !s.unsettled);
        scenario = "ending: a character that never settles holds the End Turn up to the settle bound from when the wait began, then it runs, naming it";
        waiting_end_after_attack(&s, &p, &sh, GUEST_B, B_PC);
        ticked(&s, &p, &sh, 5000, 20);
        ticked(&s, &p, &sh, 5000 + WL3_CQ_SETTLE_MS - 1, 21);
        CHECK(effects_of(WL3_CQ_FX_END) == 0 && wl3_cq_ending(&s, GUEST_B) && s.unsettled_since_ms[wl3_phase_slot(GUEST_B)] == 5000);
        ticked(&s, &p, &sh, 5000 + WL3_CQ_SETTLE_MS, 22);
        e = of_kind(WL3_CQ_FX_END, GUEST_B);
        CHECK(e && e->why == WL3_CQ_END_UNSETTLED && e->rec.character == B_PC && !wl3_cq_ending(&s, GUEST_B) && !s.unsettled);
        scenario = "ending: work that comes back during the settle wait starts the wait over once it has left";
        waiting_end_after_attack(&s, &p, &sh, GUEST_B, B_PC);
        ticked(&s, &p, &sh, 6000, 26);
        CHECK(effects_of(WL3_CQ_FX_END) == 0 && (s.unsettled & wl3_phase_bit(GUEST_B)));
        carried_add(&s, 0xF2, B_PC, GUEST_B, 6100);
        sh.listed[sh.listed_n++] = 0xF2;
        ticked(&s, &p, &sh, 6500, 27);
        CHECK(effects_of(WL3_CQ_FX_END) == 0 && wl3_cq_ending(&s, GUEST_B) && !(s.unsettled & wl3_phase_bit(GUEST_B)));
        sh.listed_n = 0;
        ticked(&s, &p, &sh, 6000 + WL3_CQ_SETTLE_MS + 500, 28);
        CHECK(effects_of(WL3_CQ_FX_END) == 0 && s.unsettled_since_ms[wl3_phase_slot(GUEST_B)] == 6000 + WL3_CQ_SETTLE_MS + 500);
        ticked(&s, &p, &sh, 6000 + 2 * WL3_CQ_SETTLE_MS + 499, 29);
        CHECK(effects_of(WL3_CQ_FX_END) == 0);
        ticked(&s, &p, &sh, 6000 + 2 * WL3_CQ_SETTLE_MS + 500, 30);
        e = of_kind(WL3_CQ_FX_END, GUEST_B);
        CHECK(e && e->why == WL3_CQ_END_UNSETTLED && e->rec.character == B_PC);
        scenario = "ending: a down character doesn't hold it, nor another member's acting one";
        waiting_end_after_attack(&s, &p, &sh, GUEST_B, B_PC);
        char_of(&sh, B_PC)->down = true;
        char_of(&sh, A_PC)->action_state = WL3_CQ_ACTING_STATE;
        ticked(&s, &p, &sh, 9000, 23);
        CHECK(of_kind(WL3_CQ_FX_END, GUEST_B) && of_kind(WL3_CQ_FX_END, GUEST_B)->why == WL3_CQ_END_DUE);
        scenario = "ending: a member that ends otherwise while its character settles has the wait cancelled";
        waiting_end_after_attack(&s, &p, &sh, GUEST_B, B_PC);
        ticked(&s, &p, &sh, 9000, 24);
        {
            wl3_phase ended = p;
            ended.ended |= wl3_phase_bit(GUEST_B);
            ticked(&s, &ended, &sh, 9100, 25);
        }
        CHECK(of_kind(WL3_CQ_FX_END, GUEST_B) && of_kind(WL3_CQ_FX_END, GUEST_B)->why == WL3_CQ_END_CANCELLED && !s.unsettled);
        scenario = "ending: a carried command of the member's character makes its End Turn wait until it has left; another member's, or a plain hold, doesn't";
        memset(&s, 0, sizeof(s));
        memset(&sh, 0, sizeof(sh));
        carried_add(&s, 0xF0, B_PC, GUEST_B, 0);
        hold_add(&s, 0xF1, A_PC, 0);
        CHECK(wl3_cq_defer_end(&s, GUEST_B) && !wl3_cq_defer_end(&s, GUEST_A));
        sh.listed[sh.listed_n++] = 0xF0;
        char_of(&sh, B_PC)->action_state = 2;
        ticked(&s, &p, &sh, 100, 1);
        CHECK(effects_of(WL3_CQ_FX_END) == 0 && wl3_cq_ending(&s, GUEST_B));
        sh.listed_n = 0;
        ticked(&s, &p, &sh, 200, 2);
        CHECK(of_kind(WL3_CQ_FX_END, GUEST_B) && of_kind(WL3_CQ_FX_END, GUEST_B)->why == WL3_CQ_END_DUE);
    }
    scenario = "ending: a held change alone makes End Turn wait";
    memset(&q, 0, sizeof(q));
    admit(&q, &p, cmd(WL3_CQ_ATTACK, GUEST_B, B_PC));
    change_in(&q, &p, change(WL3_CQ_CHANGE_EQUIPMENT, GUEST_B, B_PC, 0));
    wl3_cq_remove(&q, 0);
    CHECK(wl3_cq_defer_end(&q, GUEST_B));
    scenario = "ending: a member that ends otherwise while its End Turn waits has the wait cancelled, once";
    running_host(&q, &p);
    wl3_cq_added(&q.rec[0]);
    char_of(&h, HOST_PC)->live = 1;
    char_of(&h, HOST_PC)->action_state = WL3_CQ_ACTING_STATE;
    wl3_cq_defer_end(&q, HOST);
    p.ended |= wl3_phase_bit(HOST);
    ticked(&q, &p, &h, 1400, 14);
    e = of_kind(WL3_CQ_FX_END, HOST);
    CHECK(e && e->why == WL3_CQ_END_CANCELLED && !wl3_cq_ending(&q, HOST) && record_of(&q, HOST_PC));
    ticked(&q, &p, &h, 1500, 15);
    CHECK(effects_of(WL3_CQ_FX_END) == 0);
    scenario = "retire: each waiting End Turn is cancelled with the phase's end, once and last, and none waits after";
    p = players_phase();
    CHECK(wl3_cq_defer_end(&q, HOST) && !wl3_cq_ending(&q, GUEST_B));
    q.unsettled = wl3_phase_bit(HOST);
    wl3_cq_retire(&q, &fx);
    e = of_kind(WL3_CQ_FX_END, HOST);
    CHECK(e && e->why == WL3_CQ_END_PHASE_ENDED && effects_of(WL3_CQ_FX_END) == 1 && (unsigned)index_of(WL3_CQ_FX_END, HOST) == fx.n - 1 && !q.unsettled);
    CHECK(!wl3_cq_ending(&q, HOST) && fx_in_order());
    wl3_cq_retire(&q, &fx);
    CHECK(effects_of(WL3_CQ_FX_END) == 0);
}

static void second_runs(wl3_cq_queue *q, wl3_cq_class klass) {
    wl3_phase p = players_phase();
    fake_host h;
    wl3_cq_submit busy = cmd(WL3_CQ_ATTACK, GUEST_A, A_PC2);
    memset(q, 0, sizeof(*q));
    memset(&h, 0, sizeof(h));
    busy.is_free = false;
    admit(q, &p, busy);
    admit(q, &p, cmd(klass, GUEST_A, A_PC));
    char_of(&h, A_PC2)->busy = true;
    ticked(q, &p, &h, 0, 1);
}
static void attribution(void) {
    wl3_cq_queue q;
    wl3_cq_attribution a;
    scenario = "attribution: with no queue an attack holds for the timeout, a conversation's wait for a conversation's bound, another action is nobody's";
    a = wl3_cq_on_added(NULL, A_PC, WL3_CQ_ADDED_ATTACK);
    CHECK(a.kind == WL3_CQ_ADD_HOLD && a.bound_ms == WL3_CQ_TIMEOUT_MS && a.bound_ms == wl3_cq_hold_bound(WL3_CQ_ADDED_ATTACK));
    a = wl3_cq_on_added(NULL, A_PC, WL3_CQ_ADDED_WAIT);
    CHECK(a.kind == WL3_CQ_ADD_HOLD && a.bound_ms == WL3_CQ_CONVERSATION_MS && a.bound_ms == wl3_cq_hold_bound(WL3_CQ_ADDED_WAIT));
    CHECK(wl3_cq_on_added(NULL, A_PC, WL3_CQ_ADDED_OTHER).kind == WL3_CQ_ADD_IGNORE);
    second_runs(&q, WL3_CQ_ATTACK);
    scenario = "attribution: a queued record's character gets nothing credited";
    CHECK(q.rec[0].state == WL3_CQ_QUEUED && q.rec[1].state == WL3_CQ_ARMED);
    CHECK(wl3_cq_on_added(&q, A_PC2, WL3_CQ_ADDED_ATTACK).kind == WL3_CQ_ADD_HOLD && wl3_cq_on_added(&q, A_PC2, WL3_CQ_ADDED_OTHER).kind == WL3_CQ_ADD_IGNORE);
    scenario = "attribution: any action on the running record's character is its own, at its index";
    a = wl3_cq_on_added(&q, A_PC, WL3_CQ_ADDED_ATTACK);
    CHECK(a.kind == WL3_CQ_ADD_CREDIT && a.index == 1);
    a = wl3_cq_on_added(&q, A_PC, WL3_CQ_ADDED_OTHER);
    CHECK(a.kind == WL3_CQ_ADD_CREDIT && a.index == 1);
    scenario = "attribution: another mob's attack holds, its other actions are nobody's";
    a = wl3_cq_on_added(&q, B_PC, WL3_CQ_ADDED_ATTACK);
    CHECK(a.kind == WL3_CQ_ADD_HOLD && a.bound_ms == WL3_CQ_TIMEOUT_MS && wl3_cq_on_added(&q, B_PC, WL3_CQ_ADDED_OTHER).kind == WL3_CQ_ADD_IGNORE);
    scenario = "attribution: a wait for the character of a running command that isn't a conversation holds, with a conversation's bound";
    a = wl3_cq_on_added(&q, A_PC, WL3_CQ_ADDED_WAIT);
    CHECK(a.kind == WL3_CQ_ADD_HOLD && a.bound_ms == WL3_CQ_CONVERSATION_MS);
    scenario = "attribution: a wait for the running conversation's character is its own; a wait for another PC's conversation holds";
    second_runs(&q, WL3_CQ_CONVERSATION);
    a = wl3_cq_on_added(&q, A_PC, WL3_CQ_ADDED_WAIT);
    CHECK(a.kind == WL3_CQ_ADD_CREDIT && a.index == 1);
    a = wl3_cq_on_added(&q, B_PC, WL3_CQ_ADDED_WAIT);
    CHECK(a.kind == WL3_CQ_ADD_HOLD && a.bound_ms == WL3_CQ_CONVERSATION_MS);
    a = wl3_cq_on_added(&q, A_PC, WL3_CQ_ADDED_ATTACK);
    CHECK(a.kind == WL3_CQ_ADD_CREDIT && a.index == 1);
}

/* ---- a running record watched frame by frame ---- */
static wl3_cq_record armed(wl3_cq_class klass) {
    wl3_cq_record r;
    memset(&r, 0, sizeof(r));
    r.klass = klass;
    r.character = A_PC;
    r.state = WL3_CQ_ARMED;
    r.started_ms = 10000;
    r.started_frame = 100;
    r.left_acting_frame = -1;
    return r;
}
static wl3_cq_obs at(int frames_after_start, int action_state, unsigned live) {
    wl3_cq_obs o;
    memset(&o, 0, sizeof(o));
    o.frame = 100 + frames_after_start;
    o.now_ms = 10000 + (uint64_t)frames_after_start * 16u;
    o.action_state = action_state;
    o.standing = true;
    o.live = live;
    return o;
}
static wl3_cq_obs at_ms(uint64_t ms_after_start, int action_state, unsigned live) {
    wl3_cq_obs o = at(1000, action_state, live);
    o.now_ms = 10000 + ms_after_start;
    return o;
}
static wl3_cq_progress seen(wl3_cq_record *r, wl3_cq_obs o) { return wl3_cq_observe(r, &o); }
static void lifecycle(void) {
    wl3_cq_record r;
    wl3_cq_obs o;

    scenario = "lifecycle: before its first action an armed command waits out the arming grace, then counts as not started";
    r = armed(WL3_CQ_ATTACK);
    CHECK(seen(&r, at(WL3_CQ_ARMING_FRAMES - 1, 2, 0)) == WL3_CQ_RUNNING);
    CHECK(seen(&r, at(WL3_CQ_ARMING_FRAMES, 2, 0)) == WL3_CQ_DONE_NO_ACTION);
    scenario = "lifecycle: an armed command in the acting state isn't done before its action exists, until the timeout";
    r = armed(WL3_CQ_ATTACK);
    CHECK(seen(&r, at(WL3_CQ_ARMING_FRAMES * 5, WL3_CQ_ACTING_STATE, 0)) == WL3_CQ_RUNNING);
    CHECK(seen(&r, at_ms(WL3_CQ_TIMEOUT_MS - 1, WL3_CQ_ACTING_STATE, 0)) == WL3_CQ_RUNNING);
    CHECK(seen(&r, at_ms(WL3_CQ_TIMEOUT_MS, WL3_CQ_ACTING_STATE, 0)) == WL3_CQ_DONE_TIMEOUT);

    scenario = "lifecycle: the first added action confirms it; it runs while one is listed and is done once none is";
    r = armed(WL3_CQ_ATTACK);
    wl3_cq_added(&r);
    CHECK(r.state == WL3_CQ_CONFIRMED);
    wl3_cq_added(&r);
    CHECK(r.state == WL3_CQ_CONFIRMED);
    r = armed(WL3_CQ_ATTACK);
    wl3_cq_added(&r);
    CHECK(seen(&r, at(1, WL3_CQ_ACTING_STATE, 2)) == WL3_CQ_RUNNING);
    CHECK(seen(&r, at(WL3_CQ_ARMING_FRAMES * 3, WL3_CQ_ACTING_STATE, 1)) == WL3_CQ_RUNNING);
    CHECK(seen(&r, at(WL3_CQ_ARMING_FRAMES * 3 + 1, 2, 0)) == WL3_CQ_DONE_ACTIONS);

    scenario = "lifecycle: overwatch is done once the character is ambushing, armed or confirmed";
    r = armed(WL3_CQ_AMBUSH);
    CHECK(seen(&r, at(1, WL3_CQ_AMBUSH_STATE, 0)) == WL3_CQ_DONE_AMBUSH);
    r = armed(WL3_CQ_AMBUSH);
    wl3_cq_added(&r);
    CHECK(seen(&r, at(1, WL3_CQ_AMBUSH_STATE, 1)) == WL3_CQ_DONE_AMBUSH);
    scenario = "lifecycle: another class in the ambush state with its action listed isn't done by that";
    r = armed(WL3_CQ_ATTACK);
    wl3_cq_added(&r);
    CHECK(seen(&r, at(1, WL3_CQ_AMBUSH_STATE, 1)) == WL3_CQ_RUNNING);

    scenario = "lifecycle: a character that goes down ends its command, armed or confirmed";
    r = armed(WL3_CQ_ATTACK);
    o = at(1, WL3_CQ_ACTING_STATE, 0);
    o.standing = false;
    CHECK(wl3_cq_observe(&r, &o) == WL3_CQ_DONE_DOWN);
    wl3_cq_added(&r);
    o.live = 1;
    CHECK(wl3_cq_observe(&r, &o) == WL3_CQ_DONE_DOWN);

    scenario = "lifecycle: out of the acting state with actions still listed, the state backstop fires after its frames";
    r = armed(WL3_CQ_RELOAD);
    wl3_cq_added(&r);
    CHECK(seen(&r, at(5, 2, 1)) == WL3_CQ_RUNNING && r.left_acting_frame == 105);
    CHECK(seen(&r, at(5 + WL3_CQ_OUT_OF_ACTING_FRAMES - 1, 2, 1)) == WL3_CQ_RUNNING);
    CHECK(seen(&r, at(5 + WL3_CQ_OUT_OF_ACTING_FRAMES, 2, 1)) == WL3_CQ_DONE_STATE);
    scenario = "lifecycle: back in the acting state the backstop starts over";
    r = armed(WL3_CQ_RELOAD);
    wl3_cq_added(&r);
    seen(&r, at(5, 2, 1));
    CHECK(seen(&r, at(6, WL3_CQ_ACTING_STATE, 1)) == WL3_CQ_RUNNING && r.left_acting_frame == -1);
    CHECK(seen(&r, at(5 + WL3_CQ_OUT_OF_ACTING_FRAMES, 2, 1)) == WL3_CQ_RUNNING);
    scenario = "lifecycle: a turn end's state (0) while the action runs isn't the backstop";
    r = armed(WL3_CQ_ATTACK);
    wl3_cq_added(&r);
    CHECK(seen(&r, at(5, WL3_CQ_TURN_END_STATE, 1)) == WL3_CQ_RUNNING &&
          seen(&r, at(5 + WL3_CQ_OUT_OF_ACTING_FRAMES * 4, WL3_CQ_TURN_END_STATE, 1)) == WL3_CQ_RUNNING);
    scenario = "lifecycle: a confirmed command still listed times out";
    CHECK(seen(&r, at_ms(WL3_CQ_TIMEOUT_MS, WL3_CQ_TURN_END_STATE, 1)) == WL3_CQ_DONE_TIMEOUT);

    scenario = "lifecycle: a conversation suspends the timeout and the state backstop, up to its own bound";
    r = armed(WL3_CQ_CONVERSATION);
    wl3_cq_added(&r);
    o = at_ms(100, 2, 2);
    o.talking = true;
    CHECK(wl3_cq_observe(&r, &o) == WL3_CQ_RUNNING && r.talking && r.talk_first_ms == 10100);
    o = at_ms(WL3_CQ_TIMEOUT_MS * 3, 2, 2);
    o.frame += WL3_CQ_OUT_OF_ACTING_FRAMES * 10;
    o.talking = true;
    CHECK(wl3_cq_observe(&r, &o) == WL3_CQ_RUNNING);
    o = at_ms(100 + WL3_CQ_CONVERSATION_MS - 1, 2, 2);
    o.talking = true;
    CHECK(wl3_cq_observe(&r, &o) == WL3_CQ_RUNNING);
    o = at_ms(100 + WL3_CQ_CONVERSATION_MS, 2, 2);
    o.talking = true;
    CHECK(wl3_cq_observe(&r, &o) == WL3_CQ_DONE_CONVERSATION);
    scenario = "lifecycle: after the conversation the timeout counts from its last frame";
    r = armed(WL3_CQ_CONVERSATION);
    wl3_cq_added(&r);
    o = at_ms(WL3_CQ_TIMEOUT_MS * 2, WL3_CQ_ACTING_STATE, 1);
    o.talking = true;
    wl3_cq_observe(&r, &o);
    CHECK(seen(&r, at_ms(WL3_CQ_TIMEOUT_MS * 2 + 1, WL3_CQ_ACTING_STATE, 1)) == WL3_CQ_RUNNING);
    CHECK(seen(&r, at_ms(WL3_CQ_TIMEOUT_MS * 3, WL3_CQ_ACTING_STATE, 1)) == WL3_CQ_DONE_TIMEOUT);
    CHECK(seen(&r, at_ms(WL3_CQ_TIMEOUT_MS * 2 + 2, WL3_CQ_ACTING_STATE, 0)) == WL3_CQ_DONE_ACTIONS);

    scenario = "lifecycle: a queued record isn't observed";
    r = armed(WL3_CQ_ATTACK);
    r.state = WL3_CQ_QUEUED;
    o = at(WL3_CQ_ARMING_FRAMES * 2, 2, 0);
    o.standing = false;
    CHECK(wl3_cq_observe(&r, &o) == WL3_CQ_RUNNING);
}

static void holds(void) {
    wl3_cq_queue q;
    wl3_cq_hold h;
    memset(&q, 0, sizeof(q));
    scenario = "holds: an added attack holds once, however often it's reported, keeping the caller's handles";
    h = hold(0xA0, TURRET, 100);
    h.aib_handle = 7;
    h.action_handle = 8;
    CHECK(wl3_cq_hold_add(&q, &h) && hold_add(&q, 0xA0, TURRET, 200) && q.holds == 1 && q.hold[0].since_ms == 100);
    CHECK(q.hold[0].aib_handle == 7 && q.hold[0].action_handle == 8 && q.hold[0].mob_net_id == TURRET);
    CHECK(hold_add(&q, 0xB0, 402, 150) && wl3_cq_hold_find(&q, 0xB0) == 1 && wl3_cq_hold_find(&q, 0xC0) == -1);
    CHECK(!wl3_cq_idle(&q));
    scenario = "holds: ending one keeps the others in order";
    CHECK(hold_add(&q, 0xD0, 403, 160));
    wl3_cq_hold_end(&q, 0);
    CHECK(q.holds == 2 && q.hold[0].action == 0xB0 && q.hold[1].action == 0xD0);
    wl3_cq_hold_end(&q, 1);
    wl3_cq_hold_end(&q, 3);
    CHECK(q.holds == 1);
    scenario = "holds: a hold expires at its bound";
    CHECK(!wl3_cq_hold_expired(&q.hold[0], 150 + WL3_CQ_TIMEOUT_MS - 1) && wl3_cq_hold_expired(&q.hold[0], 150 + WL3_CQ_TIMEOUT_MS));
    q.hold[0].bound_ms = WL3_CQ_CONVERSATION_MS;
    CHECK(!wl3_cq_hold_expired(&q.hold[0], 150 + WL3_CQ_TIMEOUT_MS) && wl3_cq_hold_expired(&q.hold[0], 150 + WL3_CQ_CONVERSATION_MS));
    scenario = "holds: the table refuses more than it holds";
    memset(&q, 0, sizeof(q));
    for (uintptr_t a = 1; a <= WL3_CQ_HOLDS; ++a) CHECK(hold_add(&q, a, TURRET, 0));
    CHECK(!hold_add(&q, 999, TURRET, 0) && q.holds == WL3_CQ_HOLDS);
}

static void cue(void) {
    wl3_cq_queue q;
    wl3_phase p = players_phase();
    memset(&q, 0, sizeof(q));
    scenario = "cue: nothing ahead of an empty queue";
    CHECK(wl3_cq_behind(&q) == 0);
    scenario = "cue: a hold names its mob, a running command its character first";
    hold_add(&q, 0xA0, TURRET, 0);
    CHECK(wl3_cq_behind(&q) == TURRET);
    admit(&q, &p, cmd(WL3_CQ_ATTACK, GUEST_A, A_PC));
    admit(&q, &p, cmd(WL3_CQ_ATTACK, GUEST_B, B_PC));
    CHECK(wl3_cq_behind(&q) == TURRET);
    q.rec[0].state = WL3_CQ_ARMED;
    CHECK(wl3_cq_behind(&q) == A_PC);
    scenario = "cue: a queued command's place counts only the queued ahead of it";
    admit(&q, &p, cmd(WL3_CQ_ATTACK, HOST, HOST_PC));
    CHECK(wl3_cq_place(&q, 0) == 0 && wl3_cq_place(&q, 1) == 1 && wl3_cq_place(&q, 2) == 2 && wl3_cq_place(&q, 9) == 0);
    scenario = "cue: a queued record makes its character busy on its own peer; a running one is the game's to show";
    CHECK(wl3_cq_waiting(&q, B_PC) && wl3_cq_waiting(&q, HOST_PC) && !wl3_cq_waiting(&q, A_PC) && !wl3_cq_waiting(&q, A_PC2));
    scenario = "cue: what a member's first queued command waits behind; nothing for a member with none queued";
    CHECK(wl3_cq_waits_behind(&q, GUEST_B) == A_PC && wl3_cq_waits_behind(&q, HOST) == A_PC && wl3_cq_waits_behind(&q, GUEST_A) == 0);
    scenario = "cue: a hold names the character its action is for, not the mob it's added to";
    memset(&q, 0, sizeof(q));
    {
        wl3_cq_hold talk = hold(0xC0, TALKER, 0);
        talk.owner = A_PC;
        wl3_cq_hold_add(&q, &talk);
    }
    admit(&q, &p, cmd(WL3_CQ_ATTACK, GUEST_B, B_PC));
    CHECK(wl3_cq_behind(&q) == A_PC && wl3_cq_waits_behind(&q, GUEST_B) == A_PC);
    scenario = "cue: an issuer's cue names what its first in line waits behind";
    {
        const wl3_cq_cue cues[3] = {{A_PC, HOST_PC, 2}, {A_PC2, B_PC, 1}, {A_PC, TURRET, 0}};
        CHECK(wl3_cq_cue_behind(cues, 3) == B_PC && wl3_cq_cue_behind(cues, 1) == HOST_PC && wl3_cq_cue_behind(&cues[2], 1) == 0 &&
              wl3_cq_cue_behind(cues, 0) == 0);
    }
}

static void counts(void) {
    wl3_cq_counts guest, host;
    memset(&guest, 0, sizeof(guest));
    memset(&host, 0, sizeof(host));
    scenario = "counts: each character counts on its own";
    CHECK(wl3_cq_count(&guest, 0x10, A_PC) == 1 && wl3_cq_count(&guest, 0x10, A_PC) == 2 && wl3_cq_count(&guest, 0x10, A_PC2) == 1);
    CHECK(wl3_cq_count(&guest, 0x10, A_PC) == 3);
    scenario = "counts: a new input object starts over";
    CHECK(wl3_cq_count(&guest, 0x20, A_PC) == 1 && wl3_cq_count(&guest, 0x20, A_PC2) == 1);
    scenario = "counts: a peek gives the latest count the last count gave, and 0 for a character with none, counting nothing";
    CHECK(wl3_cq_count(&guest, 0x20, A_PC) == 2 && wl3_cq_count_peek(&guest, A_PC) == 2 && wl3_cq_count_peek(&guest, A_PC) == 2);
    CHECK(wl3_cq_count_peek(&guest, A_PC2) == 1 && wl3_cq_count_peek(&guest, 0xBEEF) == 0 && wl3_cq_count(&guest, 0x20, A_PC) == 3);
    scenario = "counts: past the table's size the oldest characters give way in turn, and the others keep counting";
    memset(&guest, 0, sizeof(guest));
    for (uint32_t c = 1; c <= WL3_CQ_COUNTED; ++c) wl3_cq_count(&guest, 0x10, c);
    CHECK(wl3_cq_count(&guest, 0x10, 1000) == 1 && wl3_cq_count(&guest, 0x10, 1001) == 1);
    CHECK(wl3_cq_count_peek(&guest, 1) == 0 && wl3_cq_count_peek(&guest, 2) == 0 && wl3_cq_count_peek(&guest, 3) == 1);
    CHECK(wl3_cq_count(&guest, 0x10, 1) == 1 && wl3_cq_count(&guest, 0x10, 10) == 2 && wl3_cq_count(&guest, 0x10, 1000) == 2);
    CHECK(wl3_cq_count(&guest, 0x10, 3) == 1 && wl3_cq_count(&guest, 0x10, 5) == 2);
    memset(&host, 0, sizeof(host));
    scenario = "counts: two ends fed the same sends agree, past the table's size";
    memset(&guest, 0, sizeof(guest));
    for (unsigned i = 0; i < WL3_CQ_COUNTED * 3; ++i) {
        uint32_t character = 1 + (i * 7u) % (WL3_CQ_COUNTED + 5u);
        CHECK(wl3_cq_count(&guest, 0x10, character) == wl3_cq_count(&host, 0x10, character));
    }
}

static void blocks(void) {
    wl3_cq_blocks bs;
    memset(&bs, 0, sizeof(bs));
    scenario = "blocks: a character's sends stay open until their own verdicts, with the fight they were made in";
    wl3_cq_block_add(&bs, A_PC, 0x51, 1, 100);
    wl3_cq_block_add(&bs, A_PC, 0x52, 2, 200);
    CHECK(wl3_cq_blocked(&bs, A_PC, 300) && wl3_cq_block_open(&bs, A_PC) == 2 && !wl3_cq_blocked(&bs, A_PC2, 300) && bs.b[0].fight == 0x52);
    scenario = "blocks: the older send's verdict leaves the newer one open";
    CHECK(wl3_cq_block_answer(&bs, A_PC, 1) && wl3_cq_blocked(&bs, A_PC, 300) && wl3_cq_block_open(&bs, A_PC) == 1);
    scenario = "blocks: a verdict for a count that isn't open (a script's send, a repeat) changes nothing";
    CHECK(!wl3_cq_block_answer(&bs, A_PC, 7) && !wl3_cq_block_answer(&bs, A_PC2, 2) && wl3_cq_block_open(&bs, A_PC) == 1);
    CHECK(wl3_cq_block_answer(&bs, A_PC, 2) && !wl3_cq_blocked(&bs, A_PC, 300) && !wl3_cq_block_answer(&bs, A_PC, 2));
    scenario = "blocks: a block stops counting at its bound from the oldest open send";
    wl3_cq_block_add(&bs, A_PC, 0x51, 3, 1000);
    wl3_cq_block_add(&bs, A_PC, 0x51, 4, 1000 + WL3_CQ_BLOCK_MS / 2);
    CHECK(wl3_cq_blocked(&bs, A_PC, 1000 + WL3_CQ_BLOCK_MS - 1) && !wl3_cq_blocked(&bs, A_PC, 1000 + WL3_CQ_BLOCK_MS));
    scenario = "blocks: clearing a character or everyone";
    wl3_cq_block_add(&bs, B_PC, 0x51, 1, 0);
    wl3_cq_block_clear(&bs, A_PC);
    CHECK(!wl3_cq_block_open(&bs, A_PC) && wl3_cq_block_open(&bs, B_PC) == 1);
    wl3_cq_block_clear(&bs, 0);
    CHECK(!wl3_cq_block_open(&bs, B_PC));
    scenario = "blocks: past its room a character's oldest open send is the one forgotten";
    for (uint32_t c = 1; c <= WL3_CQ_OPEN + 1; ++c) wl3_cq_block_add(&bs, A_PC, 0x51, c, c);
    CHECK(wl3_cq_block_open(&bs, A_PC) == WL3_CQ_OPEN && !wl3_cq_block_answer(&bs, A_PC, 1) && wl3_cq_block_answer(&bs, A_PC, WL3_CQ_OPEN + 1));
    scenario = "blocks: past the characters it tracks the oldest block gives way";
    memset(&bs, 0, sizeof(bs));
    for (uint32_t c = 1; c <= WL3_CQ_BLOCKS; ++c) wl3_cq_block_add(&bs, c, 0x51, 1, 10 + c);
    wl3_cq_block_add(&bs, 999, 0x51, 1, 5000);
    CHECK(wl3_cq_block_open(&bs, 999) == 1 && !wl3_cq_block_open(&bs, 1) && wl3_cq_block_open(&bs, 2) == 1);
    wl3_cq_block_add(&bs, 1000, 0x51, 1, 6000);
    CHECK(wl3_cq_block_open(&bs, 999) == 1 && wl3_cq_block_open(&bs, 1000) == 1 && !wl3_cq_block_open(&bs, 2) && wl3_cq_block_open(&bs, 3) == 1);
}

static wl3_cq_verdict verdict(wl3_cq_verdict_kind kind) {
    wl3_cq_verdict v;
    memset(&v, 0, sizeof(v));
    v.kind = kind;
    v.zone = 41;
    v.phase = 7;
    v.character = A_PC;
    v.count = kind == WL3_CQ_V_REFUSED ? 0 : 3;
    v.klass = kind == WL3_CQ_V_REFUSED ? WL3_CQ_V_MOVE : WL3_CQ_ATTACK;
    v.reason = kind == WL3_CQ_V_DROPPED ? 2 : kind == WL3_CQ_V_REFUSED ? WL3_CQ_R_BUSY : 0;
    if (kind == WL3_CQ_V_QUEUED) {
        v.behind = HOST_PC;
        v.place = 2;
    }
    v.ap = 9;
    return v;
}
static bool rejected(wl3_cq_verdict v) {
    unsigned char wire[WL3_CQ_WIRE_SIZE];
    return !wl3_cq_verdict_ok(&v) && !wl3_cq_encode(wire, &v);
}
static void wire(void) {
    unsigned char out[WL3_CQ_WIRE_SIZE], bad[WL3_CQ_WIRE_SIZE + 1];
    wl3_cq_verdict v, back;
    scenario = "wire: every kind round-trips";
    for (int k = WL3_CQ_V_QUEUED; k <= WL3_CQ_V_REFUSED; ++k) {
        v = verdict((wl3_cq_verdict_kind)k);
        CHECK(wl3_cq_encode(out, &v) && out[0] == 'C' && out[1] == 'Q' && out[2] == WL3_CQ_WIRE_VERSION && out[3] == (unsigned char)k);
        memset(&back, 0, sizeof(back));
        CHECK(wl3_cq_decode(out, sizeof(out), &back) && !memcmp(&back, &v, sizeof(v)));
    }
    v = verdict(WL3_CQ_V_REFUSED);
    v.klass = WL3_CQ_V_CHANGE;
    CHECK(wl3_cq_encode(out, &v) && wl3_cq_decode(out, sizeof(out), &back) && back.klass == WL3_CQ_V_CHANGE);
    v = verdict(WL3_CQ_V_DROPPED);
    v.reason = WL3_CQ_R_LAST;
    v.zone = 0xFFFFFFFFu;
    v.count = 0x01020304u;
    CHECK(wl3_cq_encode(out, &v) && wl3_cq_decode(out, sizeof(out), &back) && back.zone == 0xFFFFFFFFu && back.count == 0x01020304u &&
          back.reason == WL3_CQ_R_LAST);

    scenario = "wire: a malformed field is refused on both ends";
    v = verdict(WL3_CQ_V_STARTED); v.kind = (wl3_cq_verdict_kind)0; CHECK(rejected(v));
    v = verdict(WL3_CQ_V_STARTED); v.kind = (wl3_cq_verdict_kind)5; CHECK(rejected(v));
    v = verdict(WL3_CQ_V_STARTED); v.zone = 0; CHECK(rejected(v));
    v = verdict(WL3_CQ_V_STARTED); v.character = 0; CHECK(rejected(v));
    v = verdict(WL3_CQ_V_STARTED); v.count = 0; CHECK(rejected(v));
    v = verdict(WL3_CQ_V_STARTED); v.reason = 2; CHECK(rejected(v));
    v = verdict(WL3_CQ_V_STARTED); v.klass = WL3_CQ_CLASSES; CHECK(rejected(v));
    v = verdict(WL3_CQ_V_STARTED); v.behind = 5; CHECK(rejected(v));
    v = verdict(WL3_CQ_V_STARTED); v.place = 1; CHECK(rejected(v));
    v = verdict(WL3_CQ_V_QUEUED); v.place = 0; CHECK(rejected(v));
    v = verdict(WL3_CQ_V_QUEUED); v.reason = WL3_CQ_R_BUSY; CHECK(rejected(v));
    v = verdict(WL3_CQ_V_DROPPED); v.reason = 0; CHECK(rejected(v));
    v = verdict(WL3_CQ_V_DROPPED); v.reason = WL3_CQ_GAME_REASONS + 1; CHECK(rejected(v));
    v = verdict(WL3_CQ_V_DROPPED); v.reason = WL3_CQ_R_ENDED - 1; CHECK(rejected(v));
    v = verdict(WL3_CQ_V_DROPPED); v.reason = WL3_CQ_R_LAST + 1; CHECK(rejected(v));
    v = verdict(WL3_CQ_V_DROPPED); v.place = 1; CHECK(rejected(v));
    v = verdict(WL3_CQ_V_REFUSED); v.count = 1; CHECK(rejected(v));
    v = verdict(WL3_CQ_V_REFUSED); v.klass = WL3_CQ_ATTACK; CHECK(rejected(v));
    v = verdict(WL3_CQ_V_REFUSED); v.reason = 0; CHECK(rejected(v));
    v = verdict(WL3_CQ_V_REFUSED); v.behind = 1; CHECK(rejected(v));
    v = verdict(WL3_CQ_V_REFUSED); v.reason = 0; v.kind = (wl3_cq_verdict_kind)0; CHECK(rejected(v));
    v = verdict(WL3_CQ_V_REFUSED); v.reason = 0; v.kind = (wl3_cq_verdict_kind)5; CHECK(rejected(v));

    scenario = "wire: a wrong length, magic or version doesn't decode";
    v = verdict(WL3_CQ_V_STARTED);
    wl3_cq_encode(out, &v);
    memcpy(bad, out, sizeof(out));
    CHECK(!wl3_cq_decode(out, sizeof(out) - 1, &back) && !wl3_cq_decode(bad, sizeof(bad), &back) && !wl3_cq_decode(NULL, sizeof(out), &back));
    bad[0] = 'X';
    CHECK(!wl3_cq_decode(bad, sizeof(out), &back));
    memcpy(bad, out, sizeof(out));
    bad[1] = 'P';
    CHECK(!wl3_cq_decode(bad, sizeof(out), &back));
    memcpy(bad, out, sizeof(out));
    bad[2] = WL3_CQ_WIRE_VERSION + 1;
    CHECK(!wl3_cq_decode(bad, sizeof(out), &back));
    memcpy(bad, out, sizeof(out));
    bad[24] = 3; /* a started verdict with a reason */
    memset(&back, 0x5A, sizeof(back));
    CHECK(!wl3_cq_decode(bad, sizeof(out), &back) && back.zone == 0x5A5A5A5Au);
}

static void names(void) {
    scenario = "names: every class, reason, admission, progress and verdict has its name";
    for (int k = 0; k < WL3_CQ_CLASSES; ++k) CHECK(strcmp(wl3_cq_class_name(k), "?") != 0);
    CHECK(!strcmp(wl3_cq_class_name(WL3_CQ_V_MOVE), "move") && !strcmp(wl3_cq_class_name(WL3_CQ_V_CHANGE), "equipment") &&
          !strcmp(wl3_cq_class_name(WL3_CQ_CLASSES), "?"));
    for (int r = 0; r <= WL3_CQ_GAME_REASONS; ++r) CHECK(strcmp(wl3_cq_reason_name(r), "?") != 0 && !wl3_cq_reason_text(r));
    CHECK(!strcmp(wl3_cq_reason_name(WL3_CQ_G_NO_AP), "no-ap") && !strcmp(wl3_cq_reason_name(WL3_CQ_G_CONE_HITS_FRIENDS), "cone-hits-friends"));
    for (int r = WL3_CQ_R_ENDED; r <= WL3_CQ_R_LAST; ++r) CHECK(strcmp(wl3_cq_reason_name(r), "?") != 0 && wl3_cq_reason_valid(r));
    CHECK(!wl3_cq_reason_valid(0) && wl3_cq_reason_valid(1) && wl3_cq_reason_valid(WL3_CQ_GAME_REASONS) && !wl3_cq_reason_valid(WL3_CQ_GAME_REASONS + 1));
    CHECK(!wl3_cq_reason_valid(WL3_CQ_R_LAST + 1) && !strcmp(wl3_cq_reason_name(WL3_CQ_R_LAST + 1), "?") && !strcmp(wl3_cq_reason_name(9), "?"));
    scenario = "names: the game's CanUseAbilityReason values have a range of their own, each named and shown with the game's text";
    CHECK(wl3_cq_use_reason(0) == 0 && wl3_cq_use_reason(13) == 0 && wl3_cq_use_reason(-1) == 0);
    for (int g = 1; g <= 12; ++g) {
        int r = wl3_cq_use_reason(g);
        CHECK(r >= WL3_CQ_U_FIRST && r <= WL3_CQ_U_LAST && wl3_cq_use_reason_game(r) == g && wl3_cq_reason_valid(r) && strcmp(wl3_cq_reason_name(r), "?") &&
              !wl3_cq_reason_text(r) && !wl3_cq_reason_ui_text(r));
    }
    CHECK(!strcmp(wl3_cq_reason_name(wl3_cq_use_reason(1)), "ability-ap") && !strcmp(wl3_cq_reason_name(wl3_cq_use_reason(9)), "ability-item") &&
          !strcmp(wl3_cq_reason_name(wl3_cq_use_reason(12)), "ability-revenge"));
    CHECK(!wl3_cq_reason_valid(WL3_CQ_U_BASE) && !wl3_cq_reason_valid(WL3_CQ_U_LAST + 1) && wl3_cq_use_reason_game(WL3_CQ_U_BASE) == 0 &&
          wl3_cq_use_reason_game(WL3_CQ_R_ENDED) == 0 && wl3_cq_use_reason_game(WL3_CQ_G_NO_AP) == 0);
    scenario = "names: an interaction's refusals are shown with InputManager.Interact's own texts";
    CHECK(wl3_cq_reason_ui_text(WL3_CQ_R_CANT_INTERACT) == 0x12E && wl3_cq_reason_ui_text(WL3_CQ_R_OUT_OF_REACH) == 0x158 && wl3_cq_reason_ui_text(WL3_CQ_R_BUSY) == 0);
    CHECK(!wl3_cq_reason_text(WL3_CQ_R_CANT_INTERACT) && !wl3_cq_reason_text(WL3_CQ_R_OUT_OF_REACH) && !strcmp(wl3_cq_reason_name(WL3_CQ_R_OUT_OF_REACH), "out-of-reach"));
    scenario = "names: the approved texts (\"Action cancelled: <reason>\")";
    CHECK(!strcmp(wl3_cq_reason_text(WL3_CQ_R_ENDED), "turn ended") && !strcmp(wl3_cq_reason_text(WL3_CQ_R_DOWN), "character is down"));
    CHECK(!strcmp(wl3_cq_reason_text(WL3_CQ_R_GONE), "target is gone") && !strcmp(wl3_cq_reason_text(WL3_CQ_R_FIGHT_ENDED), "fight ended"));
    CHECK(!strcmp(wl3_cq_reason_text(WL3_CQ_R_FULL), "too many actions queued") && !strcmp(wl3_cq_reason_text(WL3_CQ_R_REPLAY), "could not start"));
    CHECK(!strcmp(wl3_cq_reason_text(WL3_CQ_R_BUSY), "character is busy") && !wl3_cq_reason_text(WL3_CQ_R_LEFT));
    for (int k = WL3_CQ_PASS; k <= WL3_CQ_REFUSE; ++k) CHECK(strcmp(wl3_cq_admit_name(k), "?") != 0);
    for (int k = WL3_CQ_RUNNING; k <= WL3_CQ_DONE_PHASE_ENDED; ++k) CHECK(strcmp(wl3_cq_progress_name(k), "?") != 0);
    for (int k = WL3_CQ_V_QUEUED; k <= WL3_CQ_V_REFUSED; ++k) CHECK(strcmp(wl3_cq_verdict_name(k), "?") != 0);
    CHECK(!strcmp(wl3_cq_admit_name(9), "?") && !strcmp(wl3_cq_progress_name(99), "?") && !strcmp(wl3_cq_verdict_name(0), "?"));
}

static void removal(void) {
    wl3_cq_queue q;
    wl3_phase p = players_phase();
    memset(&q, 0, sizeof(q));
    admit(&q, &p, cmd(WL3_CQ_ATTACK, HOST, HOST_PC));
    admit(&q, &p, cmd(WL3_CQ_ATTACK, GUEST_A, A_PC));
    admit(&q, &p, cmd(WL3_CQ_ATTACK, GUEST_B, B_PC));
    scenario = "removal: removing keeps the others in arrival order; a bad index changes nothing";
    wl3_cq_remove(&q, 1);
    CHECK(q.count == 2 && q.rec[0].character == HOST_PC && q.rec[1].character == B_PC);
    wl3_cq_remove(&q, 2);
    CHECK(q.count == 2 && wl3_cq_find_id(&q, q.rec[1].id) == 1 && wl3_cq_find_id(&q, 0) == -1 && wl3_cq_find(&q, A_PC) == -1);
}

int main(void) {
    setvbuf(stdout, NULL, _IONBF, 0);
    admission();
    changes();
    tick_drops();
    tick_running();
    tick_holds();
    tick_release();
    tick_failures_and_retire();
    arrival_recheck();
    tick_changes();
    ending();
    attribution();
    lifecycle();
    holds();
    cue();
    counts();
    blocks();
    wire();
    names();
    removal();
    if (failures) return 1;
    printf("PASS combat_queue (%d checks): admission (pass, run, queue, refuse: ended, down, busy, full or no room in the shell; the allies' stage queues), "
           "held moves and equipment changes (held in arrival order, the row per kind, no room, an ended or ending member's move, run "
           "after their command or a carried hold their character owns, passing beside another hold, refused or run past the bound, run with the phase, fitted or refused at the cleanup), End Turn's wait (due after its member's commands, "
           "carried commands and held changes once its characters have settled, or at the settle bound naming one still acting, the wait started over when work comes back, once, cancelled "
           "when it ends otherwise or the phase ends), the tick (an ended member's or the shell's drops, who is "
           "told, the running record observed and finished, holds ended at their list or bound, the first free record re-checked "
           "and started with the busy and the failed passed over, the free test asked only when a start can happen, the queued "
           "told again on a change, the effects' order), a failed run, a guest's command re-checked on arrival (the AP verdict: "
           "enough, exact, short, none, a free attack, an unread cost; dropped as at a release, a guest who left not told), the phase's end, whose an added action is (the running record's "
           "character's, its conversation's wait, holds and their bounds), the lifecycle (the arming grace, "
           "confirmation, actions, overwatch, down, the state backstop, the timeout, a conversation's suspension and bound), holds, "
           "the waiting cue, issue counts, the issuer's open counts, the verdict message and its rejections, the names and texts\n",
           checks);
    return 0;
}
