#include "combat_phase_logic.h"
#include <string.h>

static const int slot_factions[WL3_PHASE_SLOTS] = {0, 1, 232};

int wl3_phase_slot(int faction) {
    for (int i = 0; i < WL3_PHASE_SLOTS; ++i)
        if (slot_factions[i] == faction) return i;
    return -1;
}
int wl3_phase_slot_faction(int slot) { return slot >= 0 && slot < WL3_PHASE_SLOTS ? slot_factions[slot] : -1; }
unsigned wl3_phase_bit(int faction) {
    int slot = wl3_phase_slot(faction);
    return slot < 0 ? 0u : 1u << slot;
}
unsigned wl3_phase_count(unsigned mask) {
    unsigned n = 0;
    for (; mask; mask &= mask - 1) ++n;
    return n;
}

unsigned wl3_phase_members(const int *order, size_t count, int leader, bool first_round, unsigned taken) {
    unsigned mask = 0;
    size_t at = count;
    if (!order || !wl3_phase_bit(leader)) return 0;
    for (size_t i = 0; i < count && at == count; ++i)
        if (order[i] == leader) at = i;
    if (at == count) return 0;
    if (first_round) {
        for (size_t i = 0; i < count; ++i) mask |= wl3_phase_bit(order[i]);
    } else {
        for (size_t i = at; i < count && wl3_phase_bit(order[i]); ++i) mask |= wl3_phase_bit(order[i]);
    }
    mask &= ~(taken & ~wl3_phase_bit(leader));
    return wl3_phase_count(mask) >= 2 ? mask : 0;
}

wl3_phase_latch wl3_phase_latch_for(bool option_on, bool available, bool host, bool three_player_rules) {
    if (!host) return WL3_PHASE_LATCH_NOT_HOST;
    if (!three_player_rules) return WL3_PHASE_LATCH_NO_THREE_PLAYER_RULES;
    if (!available) return WL3_PHASE_LATCH_UNAVAILABLE;
    if (!option_on) return WL3_PHASE_LATCH_OPTION_OFF;
    return WL3_PHASE_LATCH_ON;
}
const char *wl3_phase_latch_name(wl3_phase_latch latch) {
    switch (latch) {
    case WL3_PHASE_LATCH_ON: return "on";
    case WL3_PHASE_LATCH_OPTION_OFF: return "option-off";
    case WL3_PHASE_LATCH_UNAVAILABLE: return "unavailable";
    case WL3_PHASE_LATCH_NOT_HOST: return "not-host";
    case WL3_PHASE_LATCH_NO_THREE_PLAYER_RULES: return "no-three-player-rules";
    }
    return "?";
}

wl3_phase_member_start wl3_phase_start_member(wl3_phase_member_fight fight) {
    wl3_phase_member_start start = {false, false, false, false, false};
    if (fight.alive && fight.present) {
        start.start = true;
        start.allies = true;
        return start;
    }
    start.tick = true;
    start.ended = true;
    start.allies = fight.kept;
    start.remove = fight.dead && !fight.kept;
    return start;
}

wl3_phase_start_plan wl3_phase_plan_start(const int *order, size_t count, int leader, bool first_round, bool leader_kept,
                                          unsigned taken, const wl3_phase_member_fight fight[WL3_PHASE_SLOTS]) {
    wl3_phase_start_plan plan;
    memset(&plan, 0, sizeof(plan));
    plan.members = wl3_phase_members(order, count, leader, first_round, taken);
    if (!plan.members) return plan;
    if (leader_kept) plan.ended |= wl3_phase_bit(leader);
    for (int slot = 0; slot < WL3_PHASE_SLOTS; ++slot) {
        int faction = slot_factions[slot];
        if (!(plan.members & (1u << slot)) || faction == leader) continue;
        plan.start[slot] = wl3_phase_start_member(fight[slot]);
        if (plan.start[slot].ended) plan.ended |= 1u << slot;
        if (fight[slot].alive || fight[slot].kept) plan.base_start |= 1u << slot;
    }
    plan.base_start |= wl3_phase_bit(leader);
    if (first_round)
        for (size_t i = 0; i < count && order[i] != leader; ++i) {
            int slot = wl3_phase_slot(order[i]);
            if (slot >= 0) plan.start[slot].tick = false;
        }
    return plan;
}
bool wl3_phase_repeat_start(const wl3_phase *running, int leader, int round) {
    return wl3_phase_running(running) && running->leader == leader && running->round == round;
}

wl3_phase wl3_phase_begin(uint32_t id, int round, int leader, unsigned members, unsigned ended, bool allies) {
    wl3_phase phase;
    phase.id = id;
    phase.round = round;
    phase.leader = leader;
    phase.members = members;
    phase.ended = ended & members;
    phase.base_start = members & ~phase.ended;
    phase.stage = allies ? WL3_PHASE_ALLIES : WL3_PHASE_PLAYERS;
    phase.merging = false;
    phase.allies_first = allies;
    return phase;
}
bool wl3_phase_running(const wl3_phase *phase) { return phase && phase->stage != WL3_PHASE_OFF && phase->members; }
bool wl3_phase_starts(const wl3_phase *before, const wl3_phase *view) {
    return wl3_phase_running(view) && (!wl3_phase_running(before) || before->id != view->id);
}
bool wl3_phase_member(const wl3_phase *phase, int faction) {
    return wl3_phase_running(phase) && (phase->members & wl3_phase_bit(faction)) != 0;
}
bool wl3_phase_has_ended(const wl3_phase *phase, int faction) {
    return wl3_phase_member(phase, faction) && (phase->ended & wl3_phase_bit(faction)) != 0;
}
bool wl3_phase_all_ended(const wl3_phase *phase) {
    return wl3_phase_running(phase) && (phase->ended & phase->members) == phase->members;
}
bool wl3_phase_acting(const wl3_phase *phase, int faction) {
    return wl3_phase_member(phase, faction) && !wl3_phase_has_ended(phase, faction) && phase->stage == WL3_PHASE_PLAYERS;
}
bool wl3_phase_flag(const wl3_phase *phase) {
    return wl3_phase_running(phase) && (phase->stage == WL3_PHASE_ALLIES || wl3_phase_all_ended(phase));
}

const char *wl3_phase_cause_name(wl3_phase_cause cause) {
    switch (cause) {
    case WL3_PHASE_BY_COMMAND: return "end-turn";
    case WL3_PHASE_BY_DOWNED: return "last-character-left";
    case WL3_PHASE_BY_DEATH: return "death";
    case WL3_PHASE_BY_DISCONNECT: return "disconnect";
    case WL3_PHASE_BY_MERGE: return "merge";
    case WL3_PHASE_BY_START: return "nobody-to-act";
    }
    return "?";
}
wl3_phase_end_verdict wl3_phase_judge_end(const wl3_phase *phase, int faction, wl3_phase_cause cause) {
    if (!wl3_phase_running(phase)) return WL3_PHASE_END_NO_PHASE;
    if (!wl3_phase_member(phase, faction)) return WL3_PHASE_END_NOT_MEMBER;
    if (wl3_phase_has_ended(phase, faction)) return WL3_PHASE_END_ALREADY_ENDED;
    if (cause == WL3_PHASE_BY_COMMAND && phase->stage == WL3_PHASE_ALLIES) return WL3_PHASE_END_ALLIES_ACTING;
    return WL3_PHASE_END_ACCEPT;
}
const char *wl3_phase_end_verdict_name(wl3_phase_end_verdict verdict) {
    switch (verdict) {
    case WL3_PHASE_END_ACCEPT: return "accept";
    case WL3_PHASE_END_NO_PHASE: return "no-phase";
    case WL3_PHASE_END_NOT_MEMBER: return "not-member";
    case WL3_PHASE_END_ALREADY_ENDED: return "already-ended";
    case WL3_PHASE_END_ALLIES_ACTING: return "allies-acting";
    }
    return "?";
}
wl3_phase_end_plan wl3_phase_plan_end(const wl3_phase *phase, int faction, wl3_phase_cause cause) {
    wl3_phase_end_plan plan = {false, false};
    if (wl3_phase_judge_end(phase, faction, cause) != WL3_PHASE_END_ACCEPT) return plan;
    switch (cause) {
    case WL3_PHASE_BY_COMMAND:
    case WL3_PHASE_BY_DOWNED:
        plan.base_end = true;
        plan.swap = faction != phase->leader;
        break;
    case WL3_PHASE_BY_DEATH:
    case WL3_PHASE_BY_DISCONNECT:
    case WL3_PHASE_BY_MERGE:
    case WL3_PHASE_BY_START:
        break;
    }
    return plan;
}
bool wl3_phase_end_waits_for_commands(wl3_phase_cause cause) { return cause == WL3_PHASE_BY_COMMAND; }
bool wl3_phase_mark_ended(wl3_phase *phase, int faction, wl3_phase_cause cause) {
    if (wl3_phase_judge_end(phase, faction, cause) != WL3_PHASE_END_ACCEPT) return false;
    phase->ended |= wl3_phase_bit(faction);
    return true;
}

unsigned wl3_phase_absent(const wl3_phase *phase, unsigned present_guests) {
    const unsigned guests = wl3_phase_bit(1) | wl3_phase_bit(232);
    if (!wl3_phase_running(phase)) return 0;
    return phase->members & ~phase->ended & guests & ~present_guests;
}

bool wl3_phase_death_ends(const wl3_phase *phase, int faction, bool standing_with_ap, bool car_can_act) {
    return wl3_phase_judge_end(phase, faction, WL3_PHASE_BY_DEATH) == WL3_PHASE_END_ACCEPT && faction != phase->leader &&
           !standing_with_ap && !car_can_act;
}

bool wl3_phase_joiner_acts(const wl3_phase *phase, int faction, bool merge_joiner) {
    return wl3_phase_member(phase, faction) && !wl3_phase_has_ended(phase, faction) && !merge_joiner && !phase->merging;
}

wl3_phase_loop_step wl3_phase_loop(wl3_phase *phase, int state, bool flag, bool in_combat, bool queue_idle) {
    wl3_phase_loop_step step = {WL3_PHASE_LOOP_NONE, 0};
    if (!wl3_phase_running(phase)) return step;
    if (!in_combat) {
        phase->stage = WL3_PHASE_OFF;
        return step;
    }
    step.wait_state = phase->leader == 0 ? WL3_PHASE_STATE_HOST_WAIT : WL3_PHASE_STATE_GUEST_WAIT;
    if (state == WL3_PHASE_STATE_SWITCH || state == WL3_PHASE_STATE_SWITCH_PAUSED) {
        phase->stage = WL3_PHASE_PLAYERS;
        if (wl3_phase_all_ended(phase) && queue_idle) {
            step.action = WL3_PHASE_LOOP_PROCEED;
            phase->stage = WL3_PHASE_OFF;
        } else
            step.action = WL3_PHASE_LOOP_REWIND;
    } else if ((state == WL3_PHASE_STATE_HOST_WAIT || state == WL3_PHASE_STATE_GUEST_WAIT) &&
               phase->stage == WL3_PHASE_PLAYERS && flag)
        step.action = WL3_PHASE_LOOP_CLEAR_ALLIES;
    return step;
}

int wl3_phase_proceed_faction(const wl3_phase *phase, const int *order, size_t count) {
    int last = -1;
    if (!phase || !order) return -1;
    for (size_t i = 0; i < count; ++i)
        if (phase->members & wl3_phase_bit(order[i])) last = order[i];
    return last;
}

static wl3_phase_answer answer(bool yes) { return yes ? WL3_PHASE_ANSWER_TRUE : WL3_PHASE_ANSWER_FALSE; }
wl3_phase_answer wl3_phase_answer_for(wl3_phase_class klass, const wl3_phase *view, int subject) {
    return wl3_phase_answer_with(klass, view, subject, false);
}
wl3_phase_answer wl3_phase_answer_with(wl3_phase_class klass, const wl3_phase *view, int subject, bool merge_joiner) {
    if (!wl3_phase_running(view)) return WL3_PHASE_ANSWER_BASE;
    switch (klass) {
    case WL3_PHASE_CLASS_UNKNOWN:
    case WL3_PHASE_CLASS_ENGINE:
    case WL3_PHASE_CLASS_HUD_ONLY:
        return WL3_PHASE_ANSWER_BASE;
    case WL3_PHASE_CLASS_PEER:
    case WL3_PHASE_CLASS_CHARACTER:
        return answer(wl3_phase_acting(view, subject));
    case WL3_PHASE_CLASS_PREVIEW:
        return WL3_PHASE_ANSWER_TRUE;
    case WL3_PHASE_CLASS_PEER_DONE:
        return answer(!wl3_phase_acting(view, subject));
    case WL3_PHASE_CLASS_FACTION:
        return answer(wl3_phase_member(view, subject) &&
                      (view->stage == WL3_PHASE_ALLIES || !wl3_phase_has_ended(view, subject)));
    case WL3_PHASE_CLASS_SELECTION:
    case WL3_PHASE_CLASS_COVER:
    case WL3_PHASE_CLASS_OWN_TURN:
        return wl3_phase_acting(view, subject) ? WL3_PHASE_ANSWER_TRUE : WL3_PHASE_ANSWER_BASE;
    case WL3_PHASE_CLASS_JOINER:
        return answer(wl3_phase_joiner_acts(view, subject, merge_joiner));
    case WL3_PHASE_CLASS_CAMERA:
        return WL3_PHASE_ANSWER_FALSE;
    case WL3_PHASE_CLASS_ITEM_OWNER:
        return answer(wl3_phase_acting(view, subject));
    }
    return WL3_PHASE_ANSWER_BASE;
}
bool wl3_phase_class_local_subject(wl3_phase_class klass) {
    switch (klass) {
    case WL3_PHASE_CLASS_PEER:
    case WL3_PHASE_CLASS_PREVIEW:
    case WL3_PHASE_CLASS_PEER_DONE:
    case WL3_PHASE_CLASS_SELECTION:
    case WL3_PHASE_CLASS_OWN_TURN:
    case WL3_PHASE_CLASS_ITEM_OWNER:
    case WL3_PHASE_CLASS_CAMERA:
        return true;
    default:
        return false;
    }
}
int wl3_phase_load_faction(wl3_phase_class klass, const wl3_phase *view, int local) {
    if (wl3_phase_answer_with(klass, view, local, false) == WL3_PHASE_ANSWER_TRUE) return local;
    if (klass != WL3_PHASE_CLASS_OWN_TURN || !wl3_phase_running(view) || view->leader != local) return -1;
    for (int slot = 0; slot < WL3_PHASE_SLOTS; ++slot)
        if (wl3_phase_acting(view, slot_factions[slot])) return slot_factions[slot];
    return -1;
}
const char *wl3_phase_class_name(wl3_phase_class klass) {
    switch (klass) {
    case WL3_PHASE_CLASS_UNKNOWN: return "unknown";
    case WL3_PHASE_CLASS_ENGINE: return "engine";
    case WL3_PHASE_CLASS_PEER: return "peer";
    case WL3_PHASE_CLASS_PREVIEW: return "preview";
    case WL3_PHASE_CLASS_PEER_DONE: return "peer-done";
    case WL3_PHASE_CLASS_CHARACTER: return "character";
    case WL3_PHASE_CLASS_FACTION: return "faction";
    case WL3_PHASE_CLASS_SELECTION: return "selection";
    case WL3_PHASE_CLASS_COVER: return "cover";
    case WL3_PHASE_CLASS_JOINER: return "joiner";
    case WL3_PHASE_CLASS_CAMERA: return "camera";
    case WL3_PHASE_CLASS_OWN_TURN: return "own-turn";
    case WL3_PHASE_CLASS_ITEM_OWNER: return "item-owner";
    case WL3_PHASE_CLASS_HUD_ONLY: return "hud-only";
    }
    return "?";
}

void wl3_phase_peer_init(wl3_phase_peer *peer) {
    memset(peer, 0, sizeof(*peer));
    peer->pending_rpc = -1;
}
static bool same_view(const wl3_phase *a, const wl3_phase *b) {
    bool ra = wl3_phase_running(a), rb = wl3_phase_running(b);
    if (ra != rb) return false;
    return !ra || (a->id == b->id && a->members == b->members && a->ended == b->ended && a->stage == b->stage &&
                   a->leader == b->leader && a->merging == b->merging);
}
wl3_phase_peer_events wl3_phase_peer_step(wl3_phase_peer *peer, const wl3_phase *before, const wl3_phase *view, int local,
                                          bool host, int rpc_leader) {
    wl3_phase_peer_events events = {false, false, 0, false, false, false, false};
    bool running = wl3_phase_running(view), matched, acting;
    events.clear_npc = running && view->stage == WL3_PHASE_PLAYERS;
    if (rpc_leader >= 0) {
        if (running && view->leader == rpc_leader && peer->matched != view->id) peer->matched = view->id;
        else peer->pending_rpc = rpc_leader;
    } else if (wl3_phase_starts(before, view)) {
        if (!host && peer->pending_rpc == view->leader) peer->matched = view->id;
        peer->pending_rpc = -1;
    }
    matched = running && peer->matched == view->id;
    acting = matched && wl3_phase_acting(view, local);
    if (matched && peer->turn_events != view->id) {
        peer->turn_events = view->id;
        events.turn_events = view->base_start & view->members & ~wl3_phase_bit(view->leader);
    }
    if (acting && peer->started != view->id) {
        peer->started = view->id;
        events.part_starts = true;
        events.own_start = local != view->leader;
        events.show_turn = events.own_start || view->allies_first;
    }
    events.part_ends = peer->was_acting && !acting && matched;
    events.refresh = acting != peer->was_acting || events.turn_events || (rpc_leader < 0 && !same_view(before, view));
    peer->was_acting = acting;
    return events;
}
unsigned wl3_phase_waiting(const wl3_phase *view, int local) {
    unsigned acting = 0;
    if (!wl3_phase_member(view, local) || wl3_phase_acting(view, local)) return 0;
    for (int slot = 0; slot < WL3_PHASE_SLOTS; ++slot)
        if (wl3_phase_acting(view, slot_factions[slot])) acting |= 1u << slot;
    return acting;
}
bool wl3_phase_keeps_own_preview(const wl3_phase *view, int local, int owner) { return wl3_phase_acting(view, local) && owner != local; }

wl3_phase_entry *wl3_phase_book_find(wl3_phase_book *book, uintptr_t zone) {
    if (!zone) return NULL;
    for (unsigned i = 0; i < WL3_PHASE_ZONES; ++i)
        if (book->entry[i].zone == zone) return &book->entry[i];
    return NULL;
}
wl3_phase_entry *wl3_phase_book_find_id(wl3_phase_book *book, uint32_t net_id) {
    if (!net_id) return NULL;
    for (unsigned i = 0; i < WL3_PHASE_ZONES; ++i)
        if (book->entry[i].zone && book->entry[i].net_id == net_id) return &book->entry[i];
    return NULL;
}
wl3_phase_entry *wl3_phase_book_take(wl3_phase_book *book, uintptr_t zone) {
    wl3_phase_entry *e = wl3_phase_book_find(book, zone);
    if (e || !zone) return e;
    for (unsigned i = 0; i < WL3_PHASE_ZONES && !e; ++i)
        if (!book->entry[i].zone) e = &book->entry[i];
    for (unsigned i = 0; i < WL3_PHASE_ZONES && !e; ++i)
        if (!wl3_phase_running(&book->entry[i].phase)) e = &book->entry[i];
    if (!e) {
        e = &book->entry[book->next];
        book->next = (book->next + 1) % WL3_PHASE_ZONES;
    }
    memset(e, 0, sizeof(*e));
    e->zone = zone;
    wl3_phase_peer_init(&e->peer);
    return e;
}
unsigned wl3_phase_turns_taken(const wl3_phase_entry *e, int round) { return e && e->turns_round == round ? e->turns : 0u; }
void wl3_phase_note_turns(wl3_phase_entry *e, int round, unsigned factions) {
    if (!e) return;
    if (e->turns_round != round) e->turns = 0;
    e->turns_round = round;
    e->turns |= factions;
}
unsigned wl3_phase_book_running(const wl3_phase_book *book) {
    unsigned n = 0;
    for (unsigned i = 0; i < WL3_PHASE_ZONES; ++i)
        if (book->entry[i].zone && wl3_phase_running(&book->entry[i].phase)) ++n;
    return n;
}

static void put32(unsigned char *p, uint32_t v) {
    p[0] = (unsigned char)v;
    p[1] = (unsigned char)(v >> 8);
    p[2] = (unsigned char)(v >> 16);
    p[3] = (unsigned char)(v >> 24);
}
static uint32_t get32(const unsigned char *p) {
    return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}
void wl3_phase_encode(unsigned char out[WL3_PHASE_WIRE_SIZE], uint32_t zone_id, const wl3_phase *phase) {
    bool running = wl3_phase_running(phase);
    memset(out, 0, WL3_PHASE_WIRE_SIZE);
    out[0] = 'C';
    out[1] = 'P';
    out[2] = WL3_PHASE_WIRE_VERSION;
    out[3] = (unsigned char)(running ? phase->stage : WL3_PHASE_OFF);
    put32(out + 4, zone_id);
    if (!running) return;
    put32(out + 8, phase->id);
    put32(out + 12, (uint32_t)phase->round);
    out[16] = (unsigned char)wl3_phase_slot(phase->leader);
    out[17] = (unsigned char)phase->members;
    out[18] = (unsigned char)phase->ended;
    out[19] = (unsigned char)((phase->merging ? 1u : 0u) | (phase->allies_first ? 2u : 0u));
    out[20] = (unsigned char)phase->base_start;
}
bool wl3_phase_decode(const unsigned char *in, size_t length, uint32_t *zone_id, wl3_phase *phase) {
    wl3_phase p;
    if (!in || length != WL3_PHASE_WIRE_SIZE || in[0] != 'C' || in[1] != 'P' || in[2] != WL3_PHASE_WIRE_VERSION ||
        in[3] > WL3_PHASE_PLAYERS || (in[19] & ~3u) || (in[17] & ~7u) || (in[18] & ~in[17]) || (in[20] & ~in[17]) || !get32(in + 4))
        return false;
    memset(&p, 0, sizeof(p));
    p.stage = (wl3_phase_stage)in[3];
    if (p.stage != WL3_PHASE_OFF) {
        p.id = get32(in + 8);
        p.round = (int)get32(in + 12);
        p.leader = wl3_phase_slot_faction(in[16]);
        p.members = in[17];
        p.ended = in[18];
        p.merging = (in[19] & 1u) != 0;
        p.allies_first = (in[19] & 2u) != 0;
        p.base_start = in[20];
        if (!p.id || wl3_phase_count(p.members) < 2 || !(p.members & wl3_phase_bit(p.leader))) return false;
    } else if (get32(in + 8) || get32(in + 12) || in[16] || in[17] || in[18] || in[19] || in[20])
        return false;
    *zone_id = get32(in + 4);
    *phase = p;
    return true;
}
