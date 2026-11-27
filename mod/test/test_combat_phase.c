/* combat_phase: the shared player phase's rules (combat_phase_logic.c), run through a model of one fight on the host
 * that applies them the way combat_phase.c does: the phase start, each member's end, the turn loop's states and the
 * switch after the last member. */
#include "../src/features/combat_phase_logic.h"
#include <stdio.h>
#include <string.h>

static int failures, checks;
#define CHECK(expr) do { ++checks; if(!(expr)) { printf("FAIL combat_phase %s: %s (line %d)\n",scenario,#expr,__LINE__); ++failures; } } while(0)
static const char *scenario;

enum { HOST = 0, GUEST_A = 1, GUEST_B = 232, ENEMY = 4 };
static const int players[3] = {HOST, GUEST_A, GUEST_B};
static int slot(int f) { return wl3_phase_slot(f); }

/* One fight as the host sees it: the turn order, currentFaction, playerRequestedEndTurn, the turn loop's state, and what
 * the base game's calls did to each player (by slot). */
typedef struct {
    int order[8];
    size_t count;
    int round, current, state;
    bool flag, in_combat, option, available, queue_idle;
    unsigned present_guests;
    wl3_phase phase;
    uint32_t next_id;
    int base_ends[3], swapped_ends[3], starts[3], ticks[3], removed[3];
    int allies[3], allies_added, group, proceeded_to;
    wl3_phase_member_fight fight[3];
    bool leader_kept;
    wl3_phase_entry entry;
} fight;

static void fight_init(fight *f, const int *order, size_t count, int round) {
    memset(f, 0, sizeof(*f));
    memcpy(f->order, order, count * sizeof(int));
    f->count = count;
    f->round = round;
    f->in_combat = true;
    f->option = true;
    f->available = true;
    f->queue_idle = true;
    f->present_guests = wl3_phase_bit(GUEST_A) | wl3_phase_bit(GUEST_B);
    f->proceeded_to = -1;
    f->next_id = 1;
    for (int i = 0; i < 3; ++i) f->fight[i] = (wl3_phase_member_fight){true, false, true, false};
}
/* combat_phase.c's turn-start hook: latch, plan, the members' starts, the ally group, then the phase. */
static bool fight_start(fight *f, int leader, int leader_allies) {
    wl3_phase_start_plan plan;
    unsigned taken;
    f->current = leader;
    f->group = leader_allies;
    f->flag = f->leader_kept;
    if (wl3_phase_latch_for(f->option, f->available, true, true) != WL3_PHASE_LATCH_ON) {
        f->phase.stage = WL3_PHASE_OFF;
        return false;
    }
    taken = wl3_phase_turns_taken(&f->entry, f->round);
    wl3_phase_note_turns(&f->entry, f->round, wl3_phase_bit(leader));
    plan = wl3_phase_plan_start(f->order, f->count, leader, f->round == 1, f->leader_kept, taken, f->fight);
    if (!plan.members) {
        f->phase.stage = WL3_PHASE_OFF;
        return false;
    }
    wl3_phase_note_turns(&f->entry, f->round, plan.members);
    for (int s = 0; s < 3; ++s) {
        if (plan.start[s].start) ++f->starts[s];
        if (plan.start[s].tick) ++f->ticks[s];
        if (plan.start[s].remove) ++f->removed[s];
        if (plan.start[s].allies) {
            f->allies_added += f->allies[s];
            f->group += f->allies[s];
        }
    }
    f->phase = wl3_phase_begin(f->next_id++, f->round, leader, plan.members, plan.ended, f->group > 0);
    f->phase.base_start = plan.base_start;
    f->flag = wl3_phase_flag(&f->phase);
    f->state = f->phase.stage == WL3_PHASE_ALLIES ? WL3_PHASE_STATE_SWITCH
               : leader == HOST                   ? WL3_PHASE_STATE_HOST_WAIT
                                                  : WL3_PHASE_STATE_GUEST_WAIT;
    return true;
}
/* combat_turnflow's End Turn commands and RemoveMobFromCombat_Server's call, deathturn's and the after-death check. */
static wl3_phase_end_verdict fight_end(fight *f, int faction, wl3_phase_cause cause) {
    wl3_phase_end_verdict verdict = wl3_phase_judge_end(&f->phase, faction, cause);
    wl3_phase_end_plan plan = wl3_phase_plan_end(&f->phase, faction, cause);
    if (verdict != WL3_PHASE_END_ACCEPT) return verdict;
    CHECK(wl3_phase_mark_ended(&f->phase, faction, cause));
    if (plan.base_end) {
        int before = f->current;
        if (plan.swap) f->current = faction;
        ++f->base_ends[slot(faction)];
        if (plan.swap) ++f->swapped_ends[slot(faction)];
        CHECK(f->current == faction);
        f->current = before;
    }
    f->flag = wl3_phase_flag(&f->phase);
    return verdict;
}
static void fight_absent(fight *f, int guest) {
    unsigned gone;
    f->present_guests &= ~wl3_phase_bit(guest);
    gone = wl3_phase_absent(&f->phase, f->present_guests);
    for (int s = 0; s < 3; ++s)
        if (gone & (1u << s)) fight_end(f, players[s], WL3_PHASE_BY_DISCONNECT);
}
/* One MoveNext entry of the turn loop at f->state, then what the base loop does from there. */
static wl3_phase_loop_action fight_loop(fight *f) {
    wl3_phase_loop_step step = wl3_phase_loop(&f->phase, f->state, f->flag, f->in_combat, f->queue_idle);
    switch (step.action) {
    case WL3_PHASE_LOOP_REWIND:
        f->state = step.wait_state;
        f->flag = wl3_phase_flag(&f->phase);
        break;
    case WL3_PHASE_LOOP_PROCEED: {
        int last = wl3_phase_proceed_faction(&f->phase, f->order, f->count);
        if (last >= 0) f->current = last;
        f->proceeded_to = f->current;
        break;
    }
    case WL3_PHASE_LOOP_CLEAR_ALLIES:
        f->group = 0;
        break;
    case WL3_PHASE_LOOP_NONE:
        break;
    }
    if ((f->state == WL3_PHASE_STATE_HOST_WAIT || f->state == WL3_PHASE_STATE_GUEST_WAIT) && f->flag) {
        f->flag = false;
        f->state = WL3_PHASE_STATE_SWITCH;
    }
    return step.action;
}
static int ended_count(const fight *f) { return (int)wl3_phase_count(f->phase.ended); }

static const int order_abc[] = {HOST, GUEST_A, GUEST_B, ENEMY};

static void phase_start(void) {
    fight f;
    scenario = "phase start";
    fight_init(&f, order_abc, 4, 2);
    CHECK(fight_start(&f, HOST, 0));
    CHECK(f.phase.members == 7u && f.phase.ended == 0u && f.phase.stage == WL3_PHASE_PLAYERS);
    CHECK(f.phase.base_start == 7u && !f.phase.allies_first);
    CHECK(!f.flag && f.current == HOST);
    CHECK(f.starts[slot(HOST)] == 0 && f.starts[slot(GUEST_A)] == 1 && f.starts[slot(GUEST_B)] == 1);
    CHECK(wl3_phase_acting(&f.phase, HOST) && wl3_phase_acting(&f.phase, GUEST_A) && wl3_phase_acting(&f.phase, GUEST_B));
    CHECK(!wl3_phase_member(&f.phase, ENEMY));
    scenario = "phase start, the player wait holds until everyone has ended";
    f.state = WL3_PHASE_STATE_HOST_WAIT;
    CHECK(fight_loop(&f) == WL3_PHASE_LOOP_NONE && f.state == WL3_PHASE_STATE_HOST_WAIT);

    scenario = "phase start, a guest leading";
    {
        static const int order[] = {ENEMY, GUEST_A, GUEST_B, HOST};
        fight_init(&f, order, 4, 3);
        CHECK(fight_start(&f, GUEST_A, 0));
        CHECK(f.phase.members == 7u && f.starts[slot(HOST)] == 1 && f.starts[slot(GUEST_A)] == 0);
    }
    scenario = "phase start, one player in the run";
    {
        static const int order[] = {HOST, ENEMY, GUEST_A};
        fight_init(&f, order, 3, 2);
        CHECK(!fight_start(&f, HOST, 0) && !wl3_phase_running(&f.phase));
    }
    scenario = "phase start, allies first";
    fight_init(&f, order_abc, 4, 2);
    f.allies[slot(GUEST_A)] = 2;
    f.allies[slot(GUEST_B)] = 2;
    CHECK(fight_start(&f, HOST, 1));
    CHECK(f.phase.stage == WL3_PHASE_ALLIES && f.flag && f.group == 5 && f.allies_added == 4 && f.phase.allies_first);
    CHECK(!wl3_phase_acting(&f.phase, HOST) && !wl3_phase_acting(&f.phase, GUEST_A));
    CHECK(fight_end(&f, GUEST_A, WL3_PHASE_BY_COMMAND) == WL3_PHASE_END_ALLIES_ACTING && f.base_ends[slot(GUEST_A)] == 0);
    /* the base loop skips the wait on the flag, runs the allies' NPC phase and reaches the pending switch */
    f.state = WL3_PHASE_STATE_SWITCH;
    CHECK(fight_loop(&f) == WL3_PHASE_LOOP_REWIND && f.state == WL3_PHASE_STATE_HOST_WAIT && !f.flag);
    CHECK(f.phase.stage == WL3_PHASE_PLAYERS && wl3_phase_acting(&f.phase, HOST) && wl3_phase_acting(&f.phase, GUEST_B));
    CHECK(f.phase.allies_first);
    scenario = "phase start, allies first, a guest leading";
    {
        static const int order[] = {GUEST_A, GUEST_B, ENEMY};
        fight_init(&f, order, 3, 2);
        CHECK(fight_start(&f, GUEST_A, 1));
        CHECK(fight_loop(&f) == WL3_PHASE_LOOP_REWIND && f.state == WL3_PHASE_STATE_GUEST_WAIT);
    }
    scenario = "phase start, a guest not connected";
    {
        fight_init(&f, order_abc, 4, 2);
        f.fight[slot(GUEST_B)] = (wl3_phase_member_fight){true, false, false, false};
        CHECK(fight_start(&f, HOST, 0));
        CHECK(f.starts[slot(GUEST_B)] == 0 && wl3_phase_has_ended(&f.phase, GUEST_B) && f.removed[slot(GUEST_B)] == 0);
        /* the base game starts its turn (a character stands), and combat_turns' absent-guest rule ends it */
        CHECK(f.phase.base_start == 7u);
    }
    scenario = "phase start, a guest not connected and nobody of it standing";
    {
        fight_init(&f, order_abc, 4, 2);
        f.fight[slot(GUEST_B)] = (wl3_phase_member_fight){false, false, false, false};
        CHECK(fight_start(&f, HOST, 0));
        CHECK(wl3_phase_has_ended(&f.phase, GUEST_B) && f.phase.base_start == (wl3_phase_bit(HOST) | wl3_phase_bit(GUEST_A)));
    }
}

static void member_end(void) {
    fight f;
    scenario = "member end, End Turn button";
    fight_init(&f, order_abc, 4, 2);
    fight_start(&f, HOST, 0);
    f.state = WL3_PHASE_STATE_HOST_WAIT;
    CHECK(fight_end(&f, GUEST_A, WL3_PHASE_BY_COMMAND) == WL3_PHASE_END_ACCEPT);
    CHECK(f.base_ends[slot(GUEST_A)] == 1 && f.swapped_ends[slot(GUEST_A)] == 1 && f.current == HOST && !f.flag);
    CHECK(!wl3_phase_acting(&f.phase, GUEST_A) && wl3_phase_acting(&f.phase, GUEST_B));
    CHECK(fight_end(&f, HOST, WL3_PHASE_BY_COMMAND) == WL3_PHASE_END_ACCEPT);
    CHECK(f.base_ends[slot(HOST)] == 1 && f.swapped_ends[slot(HOST)] == 0 && !f.flag);
    CHECK(fight_loop(&f) == WL3_PHASE_LOOP_NONE && f.state == WL3_PHASE_STATE_HOST_WAIT);
    CHECK(fight_end(&f, GUEST_B, WL3_PHASE_BY_COMMAND) == WL3_PHASE_END_ACCEPT && f.flag);

    scenario = "member end, Auto End Turn's second request";
    fight_init(&f, order_abc, 4, 2);
    fight_start(&f, HOST, 0);
    CHECK(fight_end(&f, GUEST_B, WL3_PHASE_BY_COMMAND) == WL3_PHASE_END_ACCEPT);
    CHECK(fight_end(&f, GUEST_B, WL3_PHASE_BY_COMMAND) == WL3_PHASE_END_ALREADY_ENDED);
    CHECK(f.base_ends[slot(GUEST_B)] == 1 && ended_count(&f) == 1);

    scenario = "member end, a faction outside the phase";
    CHECK(fight_end(&f, ENEMY, WL3_PHASE_BY_COMMAND) == WL3_PHASE_END_NOT_MEMBER);
    f.phase.stage = WL3_PHASE_OFF;
    CHECK(fight_end(&f, HOST, WL3_PHASE_BY_COMMAND) == WL3_PHASE_END_NO_PHASE);

    scenario = "member end, death";
    fight_init(&f, order_abc, 4, 2);
    fight_start(&f, HOST, 0);
    /* OnMobDied's own rule for the leader comes through combat_deathturn as a mark */
    CHECK(!wl3_phase_death_ends(&f.phase, HOST, false, false));
    CHECK(fight_end(&f, HOST, WL3_PHASE_BY_DEATH) == WL3_PHASE_END_ACCEPT && f.base_ends[slot(HOST)] == 0 && !f.flag);
    CHECK(!wl3_phase_death_ends(&f.phase, GUEST_A, true, false));
    CHECK(!wl3_phase_death_ends(&f.phase, HOST, false, false));
    CHECK(wl3_phase_death_ends(&f.phase, GUEST_A, false, false));
    fight_end(&f, GUEST_A, WL3_PHASE_BY_DEATH);
    CHECK(f.base_ends[slot(GUEST_A)] == 0 && !f.flag);
    scenario = "member end, death, the host's Kodiak still able to act";
    {
        static const int order[] = {GUEST_A, HOST, ENEMY};
        fight_init(&f, order, 3, 2);
        fight_start(&f, GUEST_A, 0);
        CHECK(!wl3_phase_death_ends(&f.phase, HOST, false, true) && wl3_phase_death_ends(&f.phase, HOST, false, false));
    }

    scenario = "member end, disconnect";
    fight_init(&f, order_abc, 4, 2);
    fight_start(&f, HOST, 0);
    fight_absent(&f, GUEST_B);
    CHECK(wl3_phase_has_ended(&f.phase, GUEST_B) && f.base_ends[slot(GUEST_B)] == 0 && !f.flag);
    scenario = "member end, a reconnect doesn't reopen the member's part";
    f.present_guests |= wl3_phase_bit(GUEST_B);
    CHECK(wl3_phase_absent(&f.phase, f.present_guests) == 0 && wl3_phase_has_ended(&f.phase, GUEST_B));
    fight_absent(&f, GUEST_A);
    CHECK(ended_count(&f) == 2 && !f.flag);
    CHECK(fight_end(&f, HOST, WL3_PHASE_BY_COMMAND) == WL3_PHASE_END_ACCEPT && f.flag);

    scenario = "member end, merge";
    fight_init(&f, order_abc, 4, 2);
    fight_start(&f, HOST, 0);
    CHECK(fight_end(&f, GUEST_A, WL3_PHASE_BY_MERGE) == WL3_PHASE_END_ACCEPT);
    CHECK(f.base_ends[slot(GUEST_A)] == 0 && wl3_phase_has_ended(&f.phase, GUEST_A));

    scenario = "member end: only an End Turn command waits for the member's queued and running commands";
    for (int c = WL3_PHASE_BY_COMMAND; c <= WL3_PHASE_BY_START; ++c)
        CHECK(wl3_phase_end_waits_for_commands((wl3_phase_cause)c) == (c == WL3_PHASE_BY_COMMAND));
}

static void last_death_of_a_non_leader(void) {
    fight f;
    scenario = "non-leader's last character down";
    fight_init(&f, order_abc, 4, 2);
    fight_start(&f, HOST, 0);
    scenario = "RemoveMobFromCombat_Server's request: the base end with the member current";
    CHECK(fight_end(&f, GUEST_B, WL3_PHASE_BY_DOWNED) == WL3_PHASE_END_ACCEPT);
    CHECK(f.base_ends[slot(GUEST_B)] == 1 && f.swapped_ends[slot(GUEST_B)] == 1 && f.current == HOST);
    scenario = "OnMobDied's rule after the request: already ended";
    CHECK(!wl3_phase_death_ends(&f.phase, GUEST_B, false, false));
    CHECK(fight_end(&f, GUEST_B, WL3_PHASE_BY_DEATH) == WL3_PHASE_END_ALREADY_ENDED);
    CHECK(wl3_phase_acting(&f.phase, HOST) && wl3_phase_acting(&f.phase, GUEST_A) && !f.flag);
    scenario = "non-leader down across two rounds";
    fight_init(&f, order_abc, 4, 2);
    f.fight[slot(GUEST_A)] = (wl3_phase_member_fight){false, false, true, false};
    fight_start(&f, HOST, 0);
    CHECK(f.ticks[slot(GUEST_A)] == 1 && f.starts[slot(GUEST_A)] == 0 && wl3_phase_has_ended(&f.phase, GUEST_A));
    CHECK(f.phase.base_start == (wl3_phase_bit(HOST) | wl3_phase_bit(GUEST_B)));
    f.round = 3;
    fight_end(&f, HOST, WL3_PHASE_BY_COMMAND);
    fight_end(&f, GUEST_B, WL3_PHASE_BY_COMMAND);
    fight_start(&f, HOST, 0);
    CHECK(f.ticks[slot(GUEST_A)] == 2 && f.removed[slot(GUEST_A)] == 0);
    scenario = "non-leader all incapacitated";
    fight_init(&f, order_abc, 4, 2);
    f.fight[slot(GUEST_B)] = (wl3_phase_member_fight){false, true, true, false};
    fight_start(&f, HOST, 0);
    CHECK(f.removed[slot(GUEST_B)] == 1 && f.ticks[slot(GUEST_B)] == 1 && wl3_phase_has_ended(&f.phase, GUEST_B));
}

static void downed_owner_with_turret(void) {
    fight f;
    scenario = "downed owner with a turret";
    fight_init(&f, order_abc, 4, 2);
    f.fight[slot(GUEST_A)] = (wl3_phase_member_fight){false, false, true, true};
    f.allies[slot(GUEST_A)] = 1;
    fight_start(&f, HOST, 0);
    CHECK(f.phase.stage == WL3_PHASE_ALLIES && f.group == 1 && wl3_phase_has_ended(&f.phase, GUEST_A));
    CHECK(f.ticks[slot(GUEST_A)] == 1 && f.removed[slot(GUEST_A)] == 0);
    /* combat_allyturn gives the kept member its turn start for the turret */
    CHECK(f.phase.base_start == 7u);
    fight_loop(&f);
    CHECK(f.phase.stage == WL3_PHASE_PLAYERS && !wl3_phase_acting(&f.phase, GUEST_A) && wl3_phase_acting(&f.phase, HOST));
    CHECK(fight_end(&f, GUEST_A, WL3_PHASE_BY_COMMAND) == WL3_PHASE_END_ALREADY_ENDED && f.base_ends[slot(GUEST_A)] == 0);
    scenario = "downed owner with a turret: the ally group is emptied at the wait's exit";
    fight_end(&f, HOST, WL3_PHASE_BY_COMMAND);
    fight_end(&f, GUEST_B, WL3_PHASE_BY_COMMAND);
    f.group = 1;
    CHECK(fight_loop(&f) == WL3_PHASE_LOOP_CLEAR_ALLIES && f.group == 0 && f.state == WL3_PHASE_STATE_SWITCH);
    CHECK(fight_loop(&f) == WL3_PHASE_LOOP_PROCEED);
    scenario = "downed leader with a turret";
    fight_init(&f, order_abc, 4, 2);
    f.leader_kept = true;
    fight_start(&f, HOST, 1);
    CHECK(wl3_phase_has_ended(&f.phase, HOST) && f.phase.stage == WL3_PHASE_ALLIES && f.flag && f.phase.base_start == 7u);
    fight_loop(&f);
    CHECK(wl3_phase_acting(&f.phase, GUEST_A) && !wl3_phase_acting(&f.phase, HOST) && !f.flag);
    scenario = "downed owner whose turn combat_allyturn doesn't keep";
    fight_init(&f, order_abc, 4, 2);
    f.fight[slot(GUEST_B)] = (wl3_phase_member_fight){false, false, true, false};
    f.allies[slot(GUEST_B)] = 1;
    fight_start(&f, HOST, 0);
    CHECK(f.allies_added == 0 && f.phase.stage == WL3_PHASE_PLAYERS && wl3_phase_has_ended(&f.phase, GUEST_B));
    CHECK(f.phase.base_start == (wl3_phase_bit(HOST) | wl3_phase_bit(GUEST_A)));
    scenario = "incapacitated owner with a turret";
    fight_init(&f, order_abc, 4, 2);
    f.fight[slot(GUEST_B)] = (wl3_phase_member_fight){false, true, true, true};
    f.allies[slot(GUEST_B)] = 1;
    fight_start(&f, HOST, 0);
    CHECK(f.removed[slot(GUEST_B)] == 0 && f.ticks[slot(GUEST_B)] == 1 && f.allies_added == 1 && wl3_phase_has_ended(&f.phase, GUEST_B));
}

static void proceed_past(void) {
    fight f;
    scenario = "proceed past";
    fight_init(&f, order_abc, 4, 2);
    fight_start(&f, HOST, 0);
    fight_loop(&f);
    fight_end(&f, GUEST_B, WL3_PHASE_BY_COMMAND);
    fight_end(&f, GUEST_A, WL3_PHASE_BY_COMMAND);
    fight_end(&f, HOST, WL3_PHASE_BY_COMMAND);
    CHECK(f.flag);
    CHECK(fight_loop(&f) == WL3_PHASE_LOOP_CLEAR_ALLIES && f.state == WL3_PHASE_STATE_SWITCH);
    CHECK(fight_loop(&f) == WL3_PHASE_LOOP_PROCEED && f.proceeded_to == GUEST_B && !wl3_phase_running(&f.phase));
    scenario = "proceed past, a command still running";
    fight_init(&f, order_abc, 4, 2);
    fight_start(&f, HOST, 0);
    f.queue_idle = false;
    for (int s = 0; s < 3; ++s) fight_end(&f, players[s], WL3_PHASE_BY_COMMAND);
    CHECK(fight_loop(&f) == WL3_PHASE_LOOP_CLEAR_ALLIES);
    scenario = "proceed past: the loop waits at its pending switch while commands run";
    CHECK(fight_loop(&f) == WL3_PHASE_LOOP_REWIND && wl3_phase_running(&f.phase) && f.state == WL3_PHASE_STATE_SWITCH);
    CHECK(fight_loop(&f) == WL3_PHASE_LOOP_REWIND);
    f.queue_idle = true;
    CHECK(fight_loop(&f) == WL3_PHASE_LOOP_PROCEED);
    scenario = "proceed past, the last member left the order";
    {
        static const int order[] = {GUEST_A, HOST, ENEMY};
        wl3_phase p = wl3_phase_begin(1, 2, HOST, 7u, 7u, false);
        CHECK(wl3_phase_proceed_faction(&p, order, 3) == HOST);
        CHECK(wl3_phase_proceed_faction(&p, order + 2, 1) == -1);
    }
    scenario = "proceed past, the fight ended";
    fight_init(&f, order_abc, 4, 2);
    fight_start(&f, HOST, 0);
    f.in_combat = false;
    CHECK(fight_loop(&f) == WL3_PHASE_LOOP_NONE && !wl3_phase_running(&f.phase));
}

static void joiners(void) {
    wl3_phase p = wl3_phase_begin(9, 2, HOST, wl3_phase_bit(HOST) | wl3_phase_bit(GUEST_A), wl3_phase_bit(GUEST_A), false);
    scenario = "joiner rule";
    CHECK(wl3_phase_joiner_acts(&p, HOST, false));
    CHECK(!wl3_phase_joiner_acts(&p, GUEST_A, false));
    CHECK(!wl3_phase_joiner_acts(&p, GUEST_B, false));
    CHECK(!wl3_phase_joiner_acts(&p, ENEMY, false));
    CHECK(!wl3_phase_joiner_acts(&p, HOST, true));
    p.merging = true;
    CHECK(!wl3_phase_joiner_acts(&p, HOST, false));
    CHECK(wl3_phase_answer_for(WL3_PHASE_CLASS_JOINER, &p, HOST) == WL3_PHASE_ANSWER_FALSE);
    p.merging = false;
    CHECK(wl3_phase_answer_for(WL3_PHASE_CLASS_JOINER, &p, HOST) == WL3_PHASE_ANSWER_TRUE);
    CHECK(wl3_phase_answer_with(WL3_PHASE_CLASS_JOINER, &p, HOST, true) == WL3_PHASE_ANSWER_FALSE);
    scenario = "joiner rule, a walk-in during the ally stage";
    p.stage = WL3_PHASE_ALLIES;
    CHECK(wl3_phase_answer_for(WL3_PHASE_CLASS_JOINER, &p, HOST) == WL3_PHASE_ANSWER_TRUE);
    CHECK(wl3_phase_answer_for(WL3_PHASE_CLASS_CHARACTER, &p, HOST) == WL3_PHASE_ANSWER_FALSE);
    CHECK(wl3_phase_answer_for(WL3_PHASE_CLASS_PEER, &p, HOST) == WL3_PHASE_ANSWER_FALSE);
    p.stage = WL3_PHASE_PLAYERS;
    CHECK(wl3_phase_answer_for(WL3_PHASE_CLASS_CHARACTER, &p, HOST) == WL3_PHASE_ANSWER_TRUE);
    p.stage = WL3_PHASE_OFF;
    CHECK(wl3_phase_answer_for(WL3_PHASE_CLASS_JOINER, &p, HOST) == WL3_PHASE_ANSWER_BASE);
}

static void round_one(void) {
    fight f;
    scenario = "round 1, the picker passed over the host";
    fight_init(&f, order_abc, 4, 1);
    CHECK(fight_start(&f, GUEST_A, 0));
    CHECK(f.phase.members == 7u && f.starts[slot(HOST)] == 1 && f.starts[slot(GUEST_B)] == 1 && f.starts[slot(GUEST_A)] == 0);
    for (int s = 0; s < 3; ++s) fight_end(&f, players[s], WL3_PHASE_BY_COMMAND);
    fight_loop(&f);
    CHECK(fight_loop(&f) == WL3_PHASE_LOOP_PROCEED && f.proceeded_to == GUEST_B);
    scenario = "round 1, a member ahead of the leader nobody of can act gets no second tick";
    {
        static const int order[] = {GUEST_A, HOST, GUEST_B, ENEMY};
        wl3_phase_member_fight fights[3];
        wl3_phase_start_plan plan;
        memset(fights, 0, sizeof(fights));
        fights[slot(GUEST_A)].present = fights[slot(GUEST_B)].present = true;
        plan = wl3_phase_plan_start(order, 4, HOST, true, false, 0u, fights);
        CHECK(plan.members == 7u && !plan.start[slot(GUEST_A)].tick && plan.start[slot(GUEST_B)].tick);
        CHECK(plan.ended == (wl3_phase_bit(GUEST_A) | wl3_phase_bit(GUEST_B)));
        plan = wl3_phase_plan_start(order, 4, HOST, false, false, 0u, fights);
        CHECK(plan.members == (wl3_phase_bit(HOST) | wl3_phase_bit(GUEST_B)) && plan.start[slot(GUEST_B)].tick);
    }
    scenario = "round 2, the same order";
    f.round = 2;
    CHECK(fight_start(&f, HOST, 0) && f.phase.members == 7u);
    scenario = "round 2 from the second player";
    CHECK(wl3_phase_members(order_abc, 4, GUEST_A, false, 0u) == (wl3_phase_bit(GUEST_A) | wl3_phase_bit(GUEST_B)));
    scenario = "round 1, enemies first";
    {
        static const int order[] = {ENEMY, GUEST_B, HOST, GUEST_A};
        CHECK(wl3_phase_members(order, 4, GUEST_B, true, 0u) == 7u);
        CHECK(wl3_phase_members(order, 4, ENEMY, true, 0u) == 0u);
        CHECK(wl3_phase_members(order, 4, GUEST_A, false, 0u) == 0u);
    }
    scenario = "round 1, a faction that had its turn this round isn't a member again, the leader excepted";
    CHECK(wl3_phase_members(order_abc, 4, GUEST_B, true, wl3_phase_bit(HOST)) == (wl3_phase_bit(GUEST_A) | wl3_phase_bit(GUEST_B)));
    CHECK(wl3_phase_members(order_abc, 4, GUEST_B, true, wl3_phase_bit(HOST) | wl3_phase_bit(GUEST_A)) == 0u);
    CHECK(wl3_phase_members(order_abc, 4, HOST, false, wl3_phase_bit(HOST)) == 7u);
}

/* CombatManager.MergeCombats puts the absorbed fight's player after the others in the order, mid-round. */
static void merge_in_round_one(void) {
    static const int before_merge[] = {GUEST_A, HOST, ENEMY};
    static const int after_merge[] = {HOST, GUEST_A, GUEST_B, ENEMY};
    fight f;
    wl3_phase_entry other;
    scenario = "a merge in round 1: the phase of the two players in the fight";
    fight_init(&f, before_merge, 3, 1);
    CHECK(fight_start(&f, GUEST_A, 0) && f.phase.members == (wl3_phase_bit(HOST) | wl3_phase_bit(GUEST_A)));
    fight_end(&f, GUEST_A, WL3_PHASE_BY_COMMAND);
    fight_end(&f, HOST, WL3_PHASE_BY_COMMAND);
    memcpy(f.order, after_merge, sizeof(after_merge));
    f.count = 4;
    fight_loop(&f);
    CHECK(fight_loop(&f) == WL3_PHASE_LOOP_PROCEED && f.proceeded_to == GUEST_A && !wl3_phase_running(&f.phase));
    scenario = "a merge in round 1: the merged player's turn next is its own, as in the base game";
    memset(f.starts, 0, sizeof(f.starts));
    CHECK(!fight_start(&f, GUEST_B, 0) && !wl3_phase_running(&f.phase) && f.starts[slot(HOST)] == 0 && f.starts[slot(GUEST_A)] == 0);
    scenario = "a merge in round 1: the next round's phase has every player";
    f.round = 2;
    CHECK(fight_start(&f, HOST, 0) && f.phase.members == 7u);
    scenario = "the turns taken: per round, and per fight";
    memset(&other, 0, sizeof(other));
    wl3_phase_note_turns(&other, 3, wl3_phase_bit(HOST));
    wl3_phase_note_turns(&other, 3, wl3_phase_bit(GUEST_A));
    CHECK(wl3_phase_turns_taken(&other, 3) == (wl3_phase_bit(HOST) | wl3_phase_bit(GUEST_A)) && wl3_phase_turns_taken(&other, 4) == 0u);
    wl3_phase_note_turns(&other, 4, wl3_phase_bit(GUEST_B));
    CHECK(wl3_phase_turns_taken(&other, 4) == wl3_phase_bit(GUEST_B) && wl3_phase_turns_taken(NULL, 4) == 0u);
}

static void mid_fight_toggle(void) {
    fight f;
    scenario = "mid-fight toggle, off during a phase";
    fight_init(&f, order_abc, 4, 2);
    fight_start(&f, HOST, 0);
    f.option = false;
    fight_end(&f, GUEST_A, WL3_PHASE_BY_COMMAND);
    fight_loop(&f);
    CHECK(wl3_phase_running(&f.phase) && wl3_phase_acting(&f.phase, GUEST_B) && f.base_ends[slot(GUEST_A)] == 1);
    fight_end(&f, HOST, WL3_PHASE_BY_COMMAND);
    fight_end(&f, GUEST_B, WL3_PHASE_BY_COMMAND);
    fight_loop(&f);
    CHECK(fight_loop(&f) == WL3_PHASE_LOOP_PROCEED);
    f.round = 3;
    CHECK(!fight_start(&f, HOST, 0) && f.starts[slot(GUEST_A)] == 1);
    scenario = "mid-fight toggle, on during a normal turn";
    f.option = true;
    f.round = 4;
    CHECK(fight_start(&f, HOST, 0) && f.starts[slot(GUEST_A)] == 2);
    scenario = "latch";
    CHECK(wl3_phase_latch_for(true, true, true, true) == WL3_PHASE_LATCH_ON);
    CHECK(wl3_phase_latch_for(false, true, true, true) == WL3_PHASE_LATCH_OPTION_OFF);
    CHECK(wl3_phase_latch_for(true, false, true, true) == WL3_PHASE_LATCH_UNAVAILABLE);
    CHECK(wl3_phase_latch_for(true, true, false, true) == WL3_PHASE_LATCH_NOT_HOST);
    CHECK(wl3_phase_latch_for(true, true, true, false) == WL3_PHASE_LATCH_NO_THREE_PLAYER_RULES);
}

static void repeat_start(void) {
    wl3_phase p = wl3_phase_begin(3, 2, HOST, 7u, 0u, false);
    scenario = "repeated turn start";
    CHECK(wl3_phase_repeat_start(&p, HOST, 2));
    CHECK(!wl3_phase_repeat_start(&p, HOST, 3) && !wl3_phase_repeat_start(&p, GUEST_A, 2));
    p.stage = WL3_PHASE_OFF;
    CHECK(!wl3_phase_repeat_start(&p, HOST, 2));
}

static void two_fights(void) {
    static wl3_phase_book book;
    fight one, two;
    wl3_phase_entry *e1, *e2;
    static const int order_two[] = {ENEMY, GUEST_A, GUEST_B};
    scenario = "two fights at once";
    memset(&book, 0, sizeof(book));
    fight_init(&one, order_abc, 4, 2);
    fight_init(&two, order_two, 3, 5);
    fight_start(&one, HOST, 0);
    fight_start(&two, GUEST_A, 0);
    e1 = wl3_phase_book_take(&book, 0x1000);
    e1->phase = one.phase;
    e1->net_id = 11;
    e2 = wl3_phase_book_take(&book, 0x2000);
    e2->phase = two.phase;
    e2->net_id = 22;
    CHECK(e1 != e2 && wl3_phase_book_running(&book) == 2);
    CHECK(wl3_phase_book_find(&book, 0x1000) == e1 && wl3_phase_book_find_id(&book, 22) == e2);
    CHECK(wl3_phase_book_find(&book, 0x3000) == NULL && wl3_phase_book_find_id(&book, 0) == NULL);
    fight_end(&two, GUEST_A, WL3_PHASE_BY_COMMAND);
    e2->phase = two.phase;
    CHECK(wl3_phase_acting(&e1->phase, GUEST_A) && !wl3_phase_acting(&e2->phase, GUEST_A));
    CHECK(wl3_phase_book_take(&book, 0x1000) == e1 && e1->phase.id == one.phase.id);
    scenario = "two fights: a full book reuses an entry whose phase isn't running first";
    wl3_phase_book_take(&book, 0x3000)->phase = one.phase;
    wl3_phase_book_take(&book, 0x4000)->phase = one.phase;
    e2->phase.stage = WL3_PHASE_OFF;
    CHECK(wl3_phase_book_take(&book, 0x5000) == e2 && e2->zone == 0x5000 && !wl3_phase_running(&e2->phase));
    CHECK(wl3_phase_book_find(&book, 0x1000) == e1 && wl3_phase_running(&e1->phase));
}

static void answers(void) {
    wl3_phase p = wl3_phase_begin(4, 2, HOST, 7u, wl3_phase_bit(GUEST_A), false);
    scenario = "predicate answers";
    CHECK(wl3_phase_answer_for(WL3_PHASE_CLASS_PEER, &p, HOST) == WL3_PHASE_ANSWER_TRUE);
    CHECK(wl3_phase_answer_for(WL3_PHASE_CLASS_PEER, &p, GUEST_A) == WL3_PHASE_ANSWER_FALSE);
    CHECK(wl3_phase_answer_for(WL3_PHASE_CLASS_PEER_DONE, &p, GUEST_A) == WL3_PHASE_ANSWER_TRUE);
    CHECK(wl3_phase_answer_for(WL3_PHASE_CLASS_PEER_DONE, &p, GUEST_B) == WL3_PHASE_ANSWER_FALSE);
    CHECK(wl3_phase_answer_for(WL3_PHASE_CLASS_CHARACTER, &p, GUEST_B) == WL3_PHASE_ANSWER_TRUE);
    CHECK(wl3_phase_answer_for(WL3_PHASE_CLASS_CHARACTER, &p, ENEMY) == WL3_PHASE_ANSWER_FALSE);
    CHECK(wl3_phase_answer_for(WL3_PHASE_CLASS_CHARACTER, &p, GUEST_A) == WL3_PHASE_ANSWER_FALSE);
    CHECK(wl3_phase_answer_for(WL3_PHASE_CLASS_FACTION, &p, GUEST_A) == WL3_PHASE_ANSWER_FALSE);
    CHECK(wl3_phase_answer_for(WL3_PHASE_CLASS_FACTION, &p, HOST) == WL3_PHASE_ANSWER_TRUE);
    CHECK(wl3_phase_answer_for(WL3_PHASE_CLASS_FACTION, &p, ENEMY) == WL3_PHASE_ANSWER_FALSE);
    CHECK(wl3_phase_answer_for(WL3_PHASE_CLASS_PREVIEW, &p, GUEST_A) == WL3_PHASE_ANSWER_TRUE);
    CHECK(wl3_phase_answer_for(WL3_PHASE_CLASS_SELECTION, &p, HOST) == WL3_PHASE_ANSWER_TRUE);
    CHECK(wl3_phase_answer_for(WL3_PHASE_CLASS_SELECTION, &p, GUEST_A) == WL3_PHASE_ANSWER_BASE);
    CHECK(wl3_phase_answer_for(WL3_PHASE_CLASS_COVER, &p, GUEST_B) == WL3_PHASE_ANSWER_TRUE);
    CHECK(wl3_phase_answer_for(WL3_PHASE_CLASS_COVER, &p, GUEST_A) == WL3_PHASE_ANSWER_BASE);
    CHECK(wl3_phase_answer_for(WL3_PHASE_CLASS_CAMERA, &p, HOST) == WL3_PHASE_ANSWER_FALSE);
    CHECK(wl3_phase_answer_for(WL3_PHASE_CLASS_CAMERA, &p, GUEST_A) == WL3_PHASE_ANSWER_FALSE);
    CHECK(wl3_phase_answer_for(WL3_PHASE_CLASS_OWN_TURN, &p, GUEST_B) == WL3_PHASE_ANSWER_TRUE);
    CHECK(wl3_phase_answer_for(WL3_PHASE_CLASS_OWN_TURN, &p, GUEST_A) == WL3_PHASE_ANSWER_BASE);
    CHECK(wl3_phase_answer_for(WL3_PHASE_CLASS_ITEM_OWNER, &p, HOST) == WL3_PHASE_ANSWER_TRUE);
    CHECK(wl3_phase_answer_for(WL3_PHASE_CLASS_ITEM_OWNER, &p, GUEST_A) == WL3_PHASE_ANSWER_FALSE);
    CHECK(wl3_phase_answer_for(WL3_PHASE_CLASS_ENGINE, &p, HOST) == WL3_PHASE_ANSWER_BASE);
    CHECK(wl3_phase_answer_for(WL3_PHASE_CLASS_HUD_ONLY, &p, HOST) == WL3_PHASE_ANSWER_BASE);
    CHECK(wl3_phase_answer_for(WL3_PHASE_CLASS_UNKNOWN, &p, HOST) == WL3_PHASE_ANSWER_BASE);
    scenario = "predicate answers, allies acting";
    p.stage = WL3_PHASE_ALLIES;
    CHECK(wl3_phase_answer_for(WL3_PHASE_CLASS_PEER, &p, HOST) == WL3_PHASE_ANSWER_FALSE);
    CHECK(wl3_phase_answer_for(WL3_PHASE_CLASS_FACTION, &p, GUEST_A) == WL3_PHASE_ANSWER_TRUE);
    CHECK(wl3_phase_answer_for(WL3_PHASE_CLASS_PEER_DONE, &p, HOST) == WL3_PHASE_ANSWER_TRUE);
    CHECK(wl3_phase_answer_for(WL3_PHASE_CLASS_CAMERA, &p, HOST) == WL3_PHASE_ANSWER_FALSE);
    CHECK(wl3_phase_answer_for(WL3_PHASE_CLASS_ITEM_OWNER, &p, HOST) == WL3_PHASE_ANSWER_FALSE);
    scenario = "predicate answers, no phase";
    for (int k = WL3_PHASE_CLASS_UNKNOWN; k <= WL3_PHASE_CLASS_HUD_ONLY; ++k) {
        CHECK(wl3_phase_answer_for((wl3_phase_class)k, NULL, HOST) == WL3_PHASE_ANSWER_BASE);
        CHECK(wl3_phase_load_faction((wl3_phase_class)k, NULL, HOST) == -1);
        CHECK(strcmp(wl3_phase_class_name((wl3_phase_class)k), "?") != 0);
    }
    scenario = "predicate answers, the classes asked for the local faction";
    {
        static const wl3_phase_class local[] = {WL3_PHASE_CLASS_PEER,      WL3_PHASE_CLASS_PREVIEW,  WL3_PHASE_CLASS_PEER_DONE,
                                                WL3_PHASE_CLASS_SELECTION, WL3_PHASE_CLASS_OWN_TURN, WL3_PHASE_CLASS_ITEM_OWNER,
                                                WL3_PHASE_CLASS_CAMERA};
        int n = 0;
        for (int k = WL3_PHASE_CLASS_UNKNOWN; k <= WL3_PHASE_CLASS_HUD_ONLY; ++k) {
            bool listed = false;
            for (size_t i = 0; i < sizeof(local) / sizeof(local[0]); ++i) listed |= local[i] == (wl3_phase_class)k;
            CHECK(wl3_phase_class_local_subject((wl3_phase_class)k) == listed);
            n += listed;
        }
        CHECK(n == 7);
    }
}

/* The gamepad banner's currentFaction load (CombatTurnBannerElement.CheckText). */
static void banner_faction(void) {
    wl3_phase p = wl3_phase_begin(6, 2, HOST, 7u, 0u, false);
    scenario = "banner faction, acting";
    CHECK(wl3_phase_load_faction(WL3_PHASE_CLASS_OWN_TURN, &p, GUEST_A) == GUEST_A);
    CHECK(wl3_phase_load_faction(WL3_PHASE_CLASS_OWN_TURN, &p, HOST) == HOST);
    scenario = "banner faction, the leader has ended";
    p.ended = wl3_phase_bit(HOST);
    CHECK(wl3_phase_load_faction(WL3_PHASE_CLASS_OWN_TURN, &p, HOST) == GUEST_A);
    p.ended = wl3_phase_bit(HOST) | wl3_phase_bit(GUEST_A);
    CHECK(wl3_phase_load_faction(WL3_PHASE_CLASS_OWN_TURN, &p, HOST) == GUEST_B);
    scenario = "banner faction, a member that isn't the leader has ended";
    p.ended = wl3_phase_bit(GUEST_A);
    CHECK(wl3_phase_load_faction(WL3_PHASE_CLASS_OWN_TURN, &p, GUEST_A) == -1);
    scenario = "banner faction, everyone ended, or the allies acting";
    p.ended = 7u;
    CHECK(wl3_phase_load_faction(WL3_PHASE_CLASS_OWN_TURN, &p, HOST) == -1);
    p.ended = wl3_phase_bit(HOST);
    p.stage = WL3_PHASE_ALLIES;
    CHECK(wl3_phase_load_faction(WL3_PHASE_CLASS_OWN_TURN, &p, HOST) == -1);
    scenario = "banner faction, other classes";
    p.stage = WL3_PHASE_PLAYERS;
    CHECK(wl3_phase_load_faction(WL3_PHASE_CLASS_PEER, &p, HOST) == -1);
    CHECK(wl3_phase_load_faction(WL3_PHASE_CLASS_PEER, &p, GUEST_A) == GUEST_A);
}

static void waiting_label(void) {
    wl3_phase p = wl3_phase_begin(5, 2, HOST, 7u, wl3_phase_bit(HOST), false);
    scenario = "waiting label";
    CHECK(wl3_phase_waiting(&p, HOST) == (wl3_phase_bit(GUEST_A) | wl3_phase_bit(GUEST_B)));
    CHECK(wl3_phase_waiting(&p, GUEST_A) == 0u);
    CHECK(wl3_phase_waiting(&p, ENEMY) == 0u);
    p.ended = 7u;
    CHECK(wl3_phase_waiting(&p, HOST) == 0u);
    p.ended = wl3_phase_bit(HOST);
    p.stage = WL3_PHASE_ALLIES;
    CHECK(wl3_phase_waiting(&p, HOST) == 0u);
}

static void own_preview(void) {
    wl3_phase p = wl3_phase_begin(5, 2, HOST, wl3_phase_bit(HOST) | wl3_phase_bit(GUEST_A), 0u, false);
    scenario = "own preview: kept at another player's character's unselect while this player acts";
    CHECK(wl3_phase_keeps_own_preview(&p, HOST, GUEST_A) && wl3_phase_keeps_own_preview(&p, GUEST_A, HOST));
    CHECK(wl3_phase_keeps_own_preview(&p, HOST, GUEST_B));
    scenario = "own preview: this player's own character, or a player that isn't a member, clears it";
    CHECK(!wl3_phase_keeps_own_preview(&p, HOST, HOST) && !wl3_phase_keeps_own_preview(&p, GUEST_B, HOST));
    scenario = "own preview: this player has ended; another has";
    p.ended = wl3_phase_bit(HOST);
    CHECK(!wl3_phase_keeps_own_preview(&p, HOST, GUEST_A) && wl3_phase_keeps_own_preview(&p, GUEST_A, HOST));
    scenario = "own preview: the ally stage, no phase";
    p.ended = 0u;
    p.stage = WL3_PHASE_ALLIES;
    CHECK(!wl3_phase_keeps_own_preview(&p, GUEST_A, HOST));
    p.stage = WL3_PHASE_OFF;
    CHECK(!wl3_phase_keeps_own_preview(&p, GUEST_A, HOST) && !wl3_phase_keeps_own_preview(NULL, GUEST_A, HOST));
}

static void wire(void) {
    unsigned char b[WL3_PHASE_WIRE_SIZE], c[WL3_PHASE_WIRE_SIZE];
    uint32_t zone = 0;
    wl3_phase p = wl3_phase_begin(0x01020304u, 7, GUEST_B, 7u, wl3_phase_bit(HOST), true), q;
    scenario = "phase message";
    p.merging = true;
    wl3_phase_encode(b, 0xA1B2C3D4u, &p);
    CHECK(wl3_phase_decode(b, sizeof(b), &zone, &q) && zone == 0xA1B2C3D4u);
    CHECK(q.id == p.id && q.round == p.round && q.leader == GUEST_B && q.members == 7u && q.ended == wl3_phase_bit(HOST));
    CHECK(q.stage == WL3_PHASE_ALLIES && q.merging && q.allies_first && q.base_start == p.base_start && q.base_start == 6u);
    CHECK(!wl3_phase_decode(b, sizeof(b) - 1, &zone, &q));
    p.merging = false;
    p.allies_first = false;
    p.base_start = 7u;
    wl3_phase_encode(c, 9u, &p);
    CHECK(wl3_phase_decode(c, sizeof(c), &zone, &q) && !q.merging && !q.allies_first && q.base_start == 7u);
    p.merging = true;
    p.allies_first = true;
    p.base_start = 6u;
    for (size_t i = 0; i < sizeof(b); ++i) {
        static const size_t mutable_bytes[] = {8, 9, 10, 11, 12, 13, 14, 15};
        bool free_byte = false;
        for (size_t k = 0; k < sizeof(mutable_bytes) / sizeof(mutable_bytes[0]); ++k) free_byte |= mutable_bytes[k] == i;
        if (free_byte) continue;
        memcpy(c, b, sizeof(c));
        c[i] ^= 0x80u;
        CHECK(!wl3_phase_decode(c, sizeof(c), &zone, &q) || i == 4 || i == 5 || i == 6 || i == 7);
    }
    memcpy(c, b, sizeof(c));
    c[18] = 3;
    c[17] = 1;
    c[20] = 0;
    CHECK(!wl3_phase_decode(c, sizeof(c), &zone, &q));
    memcpy(c, b, sizeof(c));
    c[17] = (unsigned char)wl3_phase_bit(HOST);
    c[18] = 0;
    c[20] = c[17];
    CHECK(!wl3_phase_decode(c, sizeof(c), &zone, &q));
    memcpy(c, b, sizeof(c));
    c[16] = 0;
    CHECK(!wl3_phase_decode(c, sizeof(c), &zone, &q) || q.leader == HOST);
    memcpy(c, b, sizeof(c));
    c[8] = c[9] = c[10] = c[11] = 0;
    CHECK(!wl3_phase_decode(c, sizeof(c), &zone, &q));
    memcpy(c, b, sizeof(c));
    c[17] = (unsigned char)wl3_phase_bit(GUEST_B);
    c[18] = 0;
    c[20] = c[17];
    CHECK(!wl3_phase_decode(c, sizeof(c), &zone, &q));
    memcpy(c, b, sizeof(c));
    c[17] = (unsigned char)(wl3_phase_bit(HOST) | wl3_phase_bit(GUEST_A));
    c[18] = 0;
    c[20] = (unsigned char)wl3_phase_bit(GUEST_B);
    CHECK(!wl3_phase_decode(c, sizeof(c), &zone, &q));
    memcpy(c, b, sizeof(c));
    c[19] = 4;
    CHECK(!wl3_phase_decode(c, sizeof(c), &zone, &q));
    scenario = "phase message, the end of a phase";
    p.stage = WL3_PHASE_OFF;
    wl3_phase_encode(b, 77u, &p);
    CHECK(wl3_phase_decode(b, sizeof(b), &zone, &q) && zone == 77u && !wl3_phase_running(&q));
    b[17] = 7;
    CHECK(!wl3_phase_decode(b, sizeof(b), &zone, &q));
    b[17] = 0;
    b[20] = 1;
    CHECK(!wl3_phase_decode(b, sizeof(b), &zone, &q));
    wl3_phase_encode(b, 0u, NULL);
    CHECK(!wl3_phase_decode(b, sizeof(b), &zone, &q));
}

/* Each peer's HUD events from its own view (wl3_phase_peer_step): RPC = RpcSelectNextGroup's leader, -1 = a view change. */
static void peer_view(void) {
    wl3_phase_peer peer;
    wl3_phase off, p, q, later;
    wl3_phase_peer_events ev;
    memset(&off, 0, sizeof(off));
    scenario = "peer view, a guest";
    wl3_phase_peer_init(&peer);
    p = wl3_phase_begin(9, 2, HOST, 7u, wl3_phase_bit(GUEST_A), false);
    ev = wl3_phase_peer_step(&peer, &off, &off, GUEST_B, false, HOST);
    CHECK(!ev.part_starts && !ev.turn_events && !ev.refresh);
    ev = wl3_phase_peer_step(&peer, &off, &p, GUEST_B, false, -1);
    CHECK(ev.part_starts && ev.own_start && ev.turn_events == wl3_phase_bit(GUEST_B) && ev.refresh && !ev.part_ends);
    q = p;
    q.ended |= wl3_phase_bit(HOST);
    ev = wl3_phase_peer_step(&peer, &p, &q, GUEST_B, false, -1);
    CHECK(!ev.part_starts && !ev.part_ends && !ev.turn_events && ev.refresh && ev.clear_npc && !ev.show_turn);
    p = q;
    q.ended |= wl3_phase_bit(GUEST_B);
    ev = wl3_phase_peer_step(&peer, &p, &q, GUEST_B, false, -1);
    CHECK(ev.part_ends && ev.refresh && !ev.part_starts);
    scenario = "peer view, the leader's own peer";
    wl3_phase_peer_init(&peer);
    p = wl3_phase_begin(10, 2, HOST, 7u, 0u, false);
    ev = wl3_phase_peer_step(&peer, &off, &p, HOST, true, -1);
    CHECK(!ev.part_starts && !ev.turn_events);
    ev = wl3_phase_peer_step(&peer, &p, &p, HOST, true, HOST);
    CHECK(ev.part_starts && !ev.own_start && ev.turn_events == (wl3_phase_bit(GUEST_A) | wl3_phase_bit(GUEST_B)));
    scenario = "peer view, an RPC naming another leader";
    wl3_phase_peer_init(&peer);
    ev = wl3_phase_peer_step(&peer, &off, &p, GUEST_A, false, -1);
    CHECK(!ev.part_starts);
    ev = wl3_phase_peer_step(&peer, &p, &p, GUEST_A, false, GUEST_B);
    CHECK(!ev.part_starts && !ev.turn_events);
    ev = wl3_phase_peer_step(&peer, &p, &p, GUEST_A, false, HOST);
    CHECK(ev.part_starts && ev.own_start);
    scenario = "peer view, an RPC from an earlier turn";
    wl3_phase_peer_init(&peer);
    wl3_phase_peer_step(&peer, &off, &off, GUEST_A, false, HOST);
    ev = wl3_phase_peer_step(&peer, &off, &p, GUEST_A, false, -1);
    CHECK(ev.part_starts);
    q = p;
    q.stage = WL3_PHASE_OFF;
    wl3_phase_peer_step(&peer, &p, &q, GUEST_A, false, -1);
    later = wl3_phase_begin(11, 3, HOST, 7u, 0u, false);
    ev = wl3_phase_peer_step(&peer, &q, &later, GUEST_A, false, -1);
    CHECK(!ev.part_starts && !ev.turn_events);
    scenario = "peer view, the players' stage after the allies, on every member's peer";
    for (int s = 0; s < 3; ++s) {
        wl3_phase allies = wl3_phase_begin(12, 2, HOST, 7u, 0u, true), players_stage;
        bool host = players[s] == HOST;
        wl3_phase_peer_init(&peer);
        if (host) {
            wl3_phase_peer_step(&peer, &off, &allies, HOST, true, -1);
            ev = wl3_phase_peer_step(&peer, &allies, &allies, HOST, true, HOST);
        } else {
            wl3_phase_peer_step(&peer, &off, &off, players[s], false, HOST);
            ev = wl3_phase_peer_step(&peer, &off, &allies, players[s], false, -1);
        }
        CHECK(!ev.part_starts && !ev.show_turn && !ev.clear_npc);
        players_stage = allies;
        players_stage.stage = WL3_PHASE_PLAYERS;
        ev = wl3_phase_peer_step(&peer, &allies, &players_stage, players[s], host, -1);
        CHECK(ev.clear_npc && ev.part_starts && ev.show_turn && ev.own_start == !host);
    }
    scenario = "peer view, the players' stage after the allies, the ally stage's messages lost";
    for (int s = 1; s < 3; ++s) {
        wl3_phase players_stage = wl3_phase_begin(14, 2, players[s], 7u, 0u, true);
        players_stage.stage = WL3_PHASE_PLAYERS;
        wl3_phase_peer_init(&peer);
        wl3_phase_peer_step(&peer, &off, &off, players[s], false, players[s]);
        ev = wl3_phase_peer_step(&peer, &off, &players_stage, players[s], false, -1);
        CHECK(ev.clear_npc && ev.part_starts && ev.show_turn && !ev.own_start);
        ev = wl3_phase_peer_step(&peer, &players_stage, &players_stage, players[s], false, -1);
        CHECK(ev.clear_npc && !ev.part_starts && !ev.show_turn);
    }
    scenario = "peer view, the players' stage after the allies, a member ended at the start";
    {
        wl3_phase allies = wl3_phase_begin(13, 2, HOST, 7u, wl3_phase_bit(GUEST_A), true), players_stage;
        wl3_phase_peer_init(&peer);
        wl3_phase_peer_step(&peer, &off, &off, GUEST_A, false, HOST);
        wl3_phase_peer_step(&peer, &off, &allies, GUEST_A, false, -1);
        players_stage = allies;
        players_stage.stage = WL3_PHASE_PLAYERS;
        ev = wl3_phase_peer_step(&peer, &allies, &players_stage, GUEST_A, false, -1);
        CHECK(ev.clear_npc && !ev.part_starts && !ev.show_turn);
    }
    scenario = "peer view, a member's own start without allies shows its turn";
    wl3_phase_peer_init(&peer);
    wl3_phase_peer_step(&peer, &off, &off, GUEST_B, false, HOST);
    ev = wl3_phase_peer_step(&peer, &off, &p, GUEST_B, false, -1);
    CHECK(ev.own_start && ev.show_turn && ev.clear_npc);
    scenario = "peer view, the members' turn starts are the base game's";
    wl3_phase_peer_init(&peer);
    q = wl3_phase_begin(15, 2, HOST, 7u, wl3_phase_bit(GUEST_A) | wl3_phase_bit(GUEST_B), false);
    q.base_start = wl3_phase_bit(HOST) | wl3_phase_bit(GUEST_A);
    wl3_phase_peer_step(&peer, &off, &off, GUEST_A, false, HOST);
    ev = wl3_phase_peer_step(&peer, &off, &q, GUEST_A, false, -1);
    CHECK(ev.turn_events == wl3_phase_bit(GUEST_A) && !ev.part_starts);
    scenario = "peer view, no phase";
    ev = wl3_phase_peer_step(&peer, &q, &off, GUEST_A, false, -1);
    CHECK(!ev.clear_npc && !ev.turn_events);
}

static void phase_starts_here(void) {
    wl3_phase off, p, ended, next, stopped;
    memset(&off, 0, sizeof(off));
    p = wl3_phase_begin(9, 2, HOST, 7u, 0u, false);
    ended = p;
    ended.ended = wl3_phase_bit(GUEST_A);
    next = wl3_phase_begin(10, 3, HOST, 7u, 0u, false);
    stopped = p;
    stopped.stage = WL3_PHASE_OFF;
    scenario = "a phase starts on a peer when its view runs a phase it didn't before: from none, from another phase, from one that stopped";
    CHECK(wl3_phase_starts(&off, &p) && wl3_phase_starts(NULL, &p) && wl3_phase_starts(&p, &next) && wl3_phase_starts(&stopped, &p));
    scenario = "no start: the same phase changing (a member's end), a phase stopping, no phase either side";
    CHECK(!wl3_phase_starts(&p, &ended) && !wl3_phase_starts(&p, &p) && !wl3_phase_starts(&p, &stopped) && !wl3_phase_starts(&p, &off) &&
          !wl3_phase_starts(&off, &off) && !wl3_phase_starts(&p, NULL));
}

static void names(void) {
    scenario = "names";
    for (int c = WL3_PHASE_BY_COMMAND; c <= WL3_PHASE_BY_START; ++c) CHECK(strcmp(wl3_phase_cause_name((wl3_phase_cause)c), "?") != 0);
    for (int v = WL3_PHASE_END_ACCEPT; v <= WL3_PHASE_END_ALLIES_ACTING; ++v)
        CHECK(strcmp(wl3_phase_end_verdict_name((wl3_phase_end_verdict)v), "?") != 0);
    for (int l = WL3_PHASE_LATCH_ON; l <= WL3_PHASE_LATCH_NO_THREE_PLAYER_RULES; ++l)
        CHECK(strcmp(wl3_phase_latch_name((wl3_phase_latch)l), "?") != 0);
    CHECK(wl3_phase_slot(HOST) == 0 && wl3_phase_slot(GUEST_A) == 1 && wl3_phase_slot(GUEST_B) == 2 && wl3_phase_slot(ENEMY) == -1);
    CHECK(wl3_phase_slot_faction(2) == GUEST_B && wl3_phase_slot_faction(3) == -1 && wl3_phase_bit(ENEMY) == 0u);
}

int main(void) {
    phase_start();
    member_end();
    last_death_of_a_non_leader();
    downed_owner_with_turret();
    proceed_past();
    joiners();
    round_one();
    merge_in_round_one();
    mid_fight_toggle();
    repeat_start();
    two_fights();
    answers();
    banner_faction();
    waiting_label();
    own_preview();
    wire();
    peer_view();
    phase_starts_here();
    names();
    if (failures) return 1;
    printf("PASS combat_phase: start (host or guest leading, allies first), member end (End Turn, a repeated Auto End Turn, death, "
           "disconnect, merge), a non-leader's last character down and down across rounds, a downed owner with a turret, proceed "
           "past, the joiner rule (a walk-in during the ally stage acts from the players' stage), round 1 (no second downed tick "
           "ahead of the leader), a merge in round 1 (no second turn this round for a player that had one), a mid-fight toggle, a repeated turn start, two fights at once, the predicate answers (camera, own "
           "turn, item owner; the classes asked for the local faction), the gamepad banner's faction, the waiting label, the own "
           "preview kept at another player's character's unselect, the phase "
           "message, each peer's view (the players' stage after the allies shows every acting member's turn, with or without the "
           "ally stage seen; the members' turn starts are the base game's), a phase's start on a peer (%d checks)\n",
           checks);
    return 0;
}
