#include "combat_queue_logic.h"
#include <string.h>

const char *wl3_cq_class_name(int klass) {
    switch (klass) {
    case WL3_CQ_ATTACK: return "attack";
    case WL3_CQ_AREA: return "area";
    case WL3_CQ_ITEM: return "item";
    case WL3_CQ_MELEE_WALK: return "melee-walk";
    case WL3_CQ_RELOAD: return "reload";
    case WL3_CQ_CROUCH: return "crouch";
    case WL3_CQ_AMBUSH: return "ambush";
    case WL3_CQ_INTERACT: return "interact";
    case WL3_CQ_CONVERSATION: return "conversation";
    case WL3_CQ_V_MOVE: return "move";
    case WL3_CQ_V_CHANGE: return "equipment";
    }
    return "?";
}

bool wl3_cq_reason_valid(int reason) {
    return (reason >= 1 && reason <= WL3_CQ_GAME_REASONS) || (reason >= WL3_CQ_U_FIRST && reason <= WL3_CQ_U_LAST) ||
           (reason >= WL3_CQ_R_ENDED && reason <= WL3_CQ_R_LAST);
}
const char *wl3_cq_reason_text(int reason) {
    switch (reason) {
    case WL3_CQ_R_ENDED: return "turn ended";
    case WL3_CQ_R_DOWN: return "character is down";
    case WL3_CQ_R_GONE: return "target is gone";
    case WL3_CQ_R_FIGHT_ENDED: return "fight ended";
    case WL3_CQ_R_FULL: return "too many actions queued";
    case WL3_CQ_R_REPLAY: return "could not start";
    case WL3_CQ_R_BUSY: return "character is busy";
    }
    return NULL;
}
static const char *const use_names[] = {"ability-ap",    "ability-cooldown",   "ability-combat-state", "ability-weapon-type",
                                       "ability-ammo",  "ability-health",     "ability-skill",        "ability-on-death",
                                       "ability-item",  "ability-status",     "ability-hacked",       "ability-revenge"};
_Static_assert(sizeof(use_names) / sizeof(use_names[0]) == WL3_CQ_U_LAST - WL3_CQ_U_BASE, "one name per CanUseAbilityReason");
int wl3_cq_use_reason(int game) { return game >= 1 && game <= WL3_CQ_U_LAST - WL3_CQ_U_BASE ? WL3_CQ_U_BASE + game : 0; }
int wl3_cq_use_reason_game(int reason) { return reason >= WL3_CQ_U_FIRST && reason <= WL3_CQ_U_LAST ? reason - WL3_CQ_U_BASE : 0; }
/* The ids InputManager.Interact passes to GUIUtils.GetText_UI for a refusal within range and out of range. */
int wl3_cq_reason_ui_text(int reason) {
    switch (reason) {
    case WL3_CQ_R_CANT_INTERACT: return 0x12E;
    case WL3_CQ_R_OUT_OF_REACH: return 0x158;
    }
    return 0;
}
const char *wl3_cq_reason_name(int reason) {
    if (wl3_cq_use_reason_game(reason)) return use_names[reason - WL3_CQ_U_FIRST];
    switch (reason) {
    case WL3_CQ_OK: return "ok";
    case WL3_CQ_G_INVALID_TARGET: return "invalid-target";
    case WL3_CQ_G_OUT_OF_RANGE: return "out-of-range";
    case WL3_CQ_G_OUT_OF_SIGHT: return "out-of-sight";
    case WL3_CQ_G_NO_AP: return "no-ap";
    case WL3_CQ_G_OUT_OF_AMMO: return "out-of-ammo";
    case WL3_CQ_G_JAMMED: return "jammed";
    case WL3_CQ_G_AOE_NOT_ALLOWED: return "aoe-not-allowed";
    case WL3_CQ_G_CONE_HITS_FRIENDS: return "cone-hits-friends";
    case WL3_CQ_R_ENDED: return "ended";
    case WL3_CQ_R_DOWN: return "down";
    case WL3_CQ_R_GONE: return "gone";
    case WL3_CQ_R_FIGHT_ENDED: return "fight-ended";
    case WL3_CQ_R_FULL: return "full";
    case WL3_CQ_R_REPLAY: return "replay-failed";
    case WL3_CQ_R_BUSY: return "busy";
    case WL3_CQ_R_LEFT: return "left";
    case WL3_CQ_R_CANT_INTERACT: return "cant-interact";
    case WL3_CQ_R_OUT_OF_REACH: return "out-of-reach";
    }
    return "?";
}

int wl3_cq_find(const wl3_cq_queue *q, uint32_t character) {
    for (unsigned i = 0; i < q->count; ++i)
        if (q->rec[i].character == character) return (int)i;
    return -1;
}
int wl3_cq_find_id(const wl3_cq_queue *q, uint32_t id) {
    for (unsigned i = 0; i < q->count; ++i)
        if (q->rec[i].id == id) return (int)i;
    return -1;
}
int wl3_cq_running(const wl3_cq_queue *q) {
    for (unsigned i = 0; i < q->count; ++i)
        if (q->rec[i].state != WL3_CQ_QUEUED) return (int)i;
    return -1;
}
bool wl3_cq_idle(const wl3_cq_queue *q) { return q->count == 0 && q->holds == 0 && q->helds == 0; }
void wl3_cq_remove(wl3_cq_queue *q, unsigned index) {
    if (index >= q->count) return;
    memmove(&q->rec[index], &q->rec[index + 1], (q->count - index - 1) * sizeof(q->rec[0]));
    --q->count;
}
bool wl3_cq_waiting(const wl3_cq_queue *q, uint32_t character) {
    int index = wl3_cq_find(q, character);
    return index >= 0 && q->rec[index].state == WL3_CQ_QUEUED;
}
int wl3_cq_held_find(const wl3_cq_queue *q, uint32_t character) {
    for (unsigned i = 0; i < q->helds; ++i)
        if (q->held[i].character == character) return (int)i;
    return -1;
}
bool wl3_cq_ending(const wl3_cq_queue *q, int faction) { return (q->ending & wl3_phase_bit(faction)) != 0; }
static bool has_work(const wl3_cq_queue *q, int faction) {
    for (unsigned i = 0; i < q->count; ++i)
        if (q->rec[i].faction == faction) return true;
    for (unsigned i = 0; i < q->holds; ++i)
        if (q->hold[i].carried && q->hold[i].faction == faction) return true;
    for (unsigned i = 0; i < q->helds; ++i)
        if (q->held[i].faction == faction) return true;
    return false;
}
static bool has_command(const wl3_cq_queue *q, uint32_t character) {
    if (wl3_cq_find(q, character) >= 0) return true;
    for (unsigned i = 0; i < q->holds; ++i)
        if (q->hold[i].carried && q->hold[i].owner == character) return true;
    return false;
}
bool wl3_cq_has_command(const wl3_cq_queue *q, uint32_t character) { return has_command(q, character); }
bool wl3_cq_defer_end(wl3_cq_queue *q, int faction) {
    if (!wl3_cq_ending(q, faction) && !has_work(q, faction)) return false;
    q->ending |= wl3_phase_bit(faction);
    return true;
}
/* Records and held changes share these ids: the shell keys what it keeps for each by (fight, id). */
static uint32_t next_id(wl3_cq_queue *q) {
    if (++q->next_id == 0) q->next_id = 1;
    return q->next_id;
}

static void arm(wl3_cq_record *r, uint64_t now_ms, int frame) {
    r->state = WL3_CQ_ARMED;
    r->started_ms = now_ms;
    r->started_frame = frame;
    r->left_acting_frame = -1;
    r->talking = false;
}
bool wl3_cq_may_run_now(const wl3_cq_queue *q, const wl3_phase *phase) {
    return wl3_phase_running(phase) && phase->stage == WL3_PHASE_PLAYERS && wl3_cq_idle(q);
}
wl3_cq_admission wl3_cq_admit(wl3_cq_queue *q, const wl3_phase *phase, const wl3_cq_submit *s) {
    wl3_cq_admission a = {WL3_CQ_PASS, 0, 0};
    wl3_cq_record r;
    if (!wl3_phase_member(phase, s->faction)) return a;
    a.kind = WL3_CQ_REFUSE;
    if (wl3_phase_has_ended(phase, s->faction)) a.reason = WL3_CQ_R_ENDED;
    else if (wl3_cq_ending(q, s->faction)) a.reason = WL3_CQ_R_ENDED;
    else if (!s->standing) a.reason = WL3_CQ_R_DOWN;
    else if (wl3_cq_find(q, s->character) >= 0) a.reason = WL3_CQ_R_BUSY;
    else if (wl3_cq_held_find(q, s->character) >= 0) a.reason = WL3_CQ_R_BUSY;
    else if (!s->room || q->count >= WL3_CQ_RECORDS) a.reason = WL3_CQ_R_FULL;
    if (a.reason) return a;
    memset(&r, 0, sizeof(r));
    r.id = next_id(q);
    r.character = s->character;
    r.issue = s->issue;
    r.faction = s->faction;
    r.klass = s->klass;
    r.guest = s->guest;
    r.state = WL3_CQ_QUEUED;
    r.queued_ms = s->now_ms;
    r.left_acting_frame = -1;
    if (wl3_cq_may_run_now(q, phase) && s->is_free) {
        arm(&r, s->now_ms, s->frame);
        a.kind = WL3_CQ_RUN;
    } else {
        a.kind = WL3_CQ_QUEUE;
        r.sent_behind = wl3_cq_behind(q);
        r.sent_place = 1;
        for (unsigned i = 0; i < q->count; ++i) r.sent_place += q->rec[i].state == WL3_CQ_QUEUED;
    }
    a.id = r.id;
    q->rec[q->count++] = r;
    return a;
}
const char *wl3_cq_admit_name(int kind) {
    switch (kind) {
    case WL3_CQ_PASS: return "pass";
    case WL3_CQ_RUN: return "run";
    case WL3_CQ_QUEUE: return "queue";
    case WL3_CQ_REFUSE: return "refuse";
    }
    return "?";
}
static const wl3_cq_change_row change_rows[] = {
    /* one_waiting: a move sent before the earlier one's RPC came back starts from the same square; run after it, the
     * game warps the character to the first path's end and walks it back (combat_moveguard's race). */
    [WL3_CQ_CHANGE_MOVE] = {WL3_CQ_HOLD_THEN_REFUSE, true, true},
    [WL3_CQ_CHANGE_EQUIPMENT] = {WL3_CQ_HOLD_THEN_REFUSE, false, false},
    /* Its item leaves the inventory in a command after this one, and Equipment.RpcModEquipment has no combat test, so a
     * late fit loses nothing. */
    [WL3_CQ_CHANGE_MOD] = {WL3_CQ_HOLD_THEN_RUN, false, false},
    /* Not held: its item has already left the inventory on the issuer's peer, so a refusal at the bound would lose it.
     * The owners ruled it passes at once, as in the base game. */
    [WL3_CQ_CHANGE_TAKEN] = {WL3_CQ_PASS_AT_ONCE, false, false},
    [WL3_CQ_CHANGE_GRANT] = {WL3_CQ_PASS_AT_ONCE, false, false},
};
_Static_assert(sizeof(change_rows) / sizeof(change_rows[0]) == WL3_CQ_CHANGE_KINDS, "one row per change kind");
const wl3_cq_change_row *wl3_cq_rule_for(wl3_cq_change kind) { return &change_rows[kind]; }
static bool waiting_of_kind(const wl3_cq_queue *q, uint32_t character, wl3_cq_change kind) {
    for (unsigned i = 0; i < q->helds; ++i)
        if (q->held[i].character == character && q->held[i].kind == kind) return true;
    return false;
}
wl3_cq_change_admission wl3_cq_change_admit(wl3_cq_queue *q, const wl3_phase *phase, const wl3_cq_change_submit *s) {
    wl3_cq_change_admission a = {WL3_CQ_CHANGE_ADMIT_PASS, 0, 0};
    const wl3_cq_change_row *row = wl3_cq_rule_for(s->kind);
    wl3_cq_held *h;
    if (!wl3_phase_running(phase)) return a;
    if (row->ended_refuses && (wl3_phase_has_ended(phase, s->faction) || (q && wl3_cq_ending(q, s->faction)))) {
        a.kind = WL3_CQ_CHANGE_ADMIT_REFUSE;
        a.reason = WL3_CQ_R_ENDED;
        return a;
    }
    if (!q || row->rule == WL3_CQ_PASS_AT_ONCE || (!has_command(q, s->character) && wl3_cq_held_find(q, s->character) < 0)) return a;
    if (row->one_waiting && waiting_of_kind(q, s->character, s->kind)) {
        a.kind = WL3_CQ_CHANGE_ADMIT_REFUSE;
        a.reason = WL3_CQ_R_BUSY;
        return a;
    }
    if (!s->room || q->helds >= WL3_CQ_HELD) {
        if (row->rule == WL3_CQ_HOLD_THEN_REFUSE) {
            a.kind = WL3_CQ_CHANGE_ADMIT_REFUSE;
            a.reason = WL3_CQ_R_BUSY;
        }
        return a;
    }
    h = &q->held[q->helds++];
    memset(h, 0, sizeof(*h));
    h->id = next_id(q);
    h->character = s->character;
    h->faction = s->faction;
    h->kind = s->kind;
    h->since_ms = s->now_ms;
    a.kind = WL3_CQ_CHANGE_ADMIT_HOLD;
    a.id = h->id;
    return a;
}

uint32_t wl3_cq_hold_bound(wl3_cq_added_kind kind) { return kind == WL3_CQ_ADDED_WAIT ? WL3_CQ_CONVERSATION_MS : WL3_CQ_TIMEOUT_MS; }
wl3_cq_attribution wl3_cq_on_added(const wl3_cq_queue *q, uint32_t character, wl3_cq_added_kind kind) {
    wl3_cq_attribution a = {WL3_CQ_ADD_IGNORE, -1, 0};
    int running = q ? wl3_cq_running(q) : -1;
    if (running >= 0 && q->rec[running].character == character && (kind != WL3_CQ_ADDED_WAIT || q->rec[running].klass == WL3_CQ_CONVERSATION)) {
        a.kind = WL3_CQ_ADD_CREDIT;
        a.index = running;
    } else if (kind != WL3_CQ_ADDED_OTHER) {
        a.kind = WL3_CQ_ADD_HOLD;
        a.bound_ms = wl3_cq_hold_bound(kind);
    }
    return a;
}
void wl3_cq_added(wl3_cq_record *r) {
    if (r->state == WL3_CQ_ARMED) r->state = WL3_CQ_CONFIRMED;
}
wl3_cq_progress wl3_cq_observe(wl3_cq_record *r, const wl3_cq_obs *o) {
    uint64_t since;
    if (r->state == WL3_CQ_QUEUED) return WL3_CQ_RUNNING;
    if (!o->standing) return WL3_CQ_DONE_DOWN;
    if (o->talking) {
        if (!r->talking) r->talk_first_ms = o->now_ms;
        r->talking = true;
        r->talk_last_ms = o->now_ms;
        if (o->now_ms - r->talk_first_ms >= WL3_CQ_CONVERSATION_MS) return WL3_CQ_DONE_CONVERSATION;
    }
    if (r->klass == WL3_CQ_AMBUSH && o->action_state == WL3_CQ_AMBUSH_STATE) return WL3_CQ_DONE_AMBUSH;
    if (r->state == WL3_CQ_ARMED) {
        if (o->action_state != WL3_CQ_ACTING_STATE && o->frame - r->started_frame >= WL3_CQ_ARMING_FRAMES) return WL3_CQ_DONE_NO_ACTION;
    } else {
        if (!o->live) return WL3_CQ_DONE_ACTIONS;
        if (o->action_state == WL3_CQ_ACTING_STATE || o->action_state == WL3_CQ_TURN_END_STATE || o->talking)
            r->left_acting_frame = -1;
        else if (r->left_acting_frame < 0)
            r->left_acting_frame = o->frame;
        else if (o->frame - r->left_acting_frame >= WL3_CQ_OUT_OF_ACTING_FRAMES)
            return WL3_CQ_DONE_STATE;
    }
    since = r->talking && r->talk_last_ms > r->started_ms ? r->talk_last_ms : r->started_ms;
    return o->now_ms - since >= WL3_CQ_TIMEOUT_MS ? WL3_CQ_DONE_TIMEOUT : WL3_CQ_RUNNING;
}
const char *wl3_cq_progress_name(int progress) {
    switch (progress) {
    case WL3_CQ_RUNNING: return "running";
    case WL3_CQ_DONE_ACTIONS: return "actions";
    case WL3_CQ_DONE_AMBUSH: return "ambush";
    case WL3_CQ_DONE_NO_ACTION: return "no-action";
    case WL3_CQ_DONE_DOWN: return "down";
    case WL3_CQ_DONE_STATE: return "state";
    case WL3_CQ_DONE_TIMEOUT: return "timeout";
    case WL3_CQ_DONE_CONVERSATION: return "conversation";
    case WL3_CQ_DONE_PHASE_ENDED: return "phase-ended";
    }
    return "?";
}

int wl3_cq_hold_find(const wl3_cq_queue *q, uintptr_t action) {
    for (unsigned i = 0; i < q->holds; ++i)
        if (q->hold[i].action == action) return (int)i;
    return -1;
}
bool wl3_cq_hold_add(wl3_cq_queue *q, const wl3_cq_hold *h) {
    if (wl3_cq_hold_find(q, h->action) >= 0) return true;
    if (q->holds >= WL3_CQ_HOLDS) return false;
    q->hold[q->holds++] = *h;
    return true;
}
void wl3_cq_hold_end(wl3_cq_queue *q, unsigned index) {
    if (index >= q->holds) return;
    memmove(&q->hold[index], &q->hold[index + 1], (q->holds - index - 1) * sizeof(q->hold[0]));
    --q->holds;
}
bool wl3_cq_hold_expired(const wl3_cq_hold *h, uint64_t now_ms) { return now_ms - h->since_ms >= h->bound_ms; }

uint32_t wl3_cq_behind(const wl3_cq_queue *q) {
    int running = wl3_cq_running(q);
    if (running >= 0) return q->rec[running].character;
    return q->holds ? q->hold[0].owner : 0;
}
uint32_t wl3_cq_waits_behind(const wl3_cq_queue *q, int faction) {
    for (unsigned i = 0; i < q->count; ++i)
        if (q->rec[i].state == WL3_CQ_QUEUED && q->rec[i].faction == faction) return wl3_cq_behind(q);
    return 0;
}
uint32_t wl3_cq_cue_behind(const wl3_cq_cue *cues, unsigned n) {
    const wl3_cq_cue *first = NULL;
    for (unsigned i = 0; i < n; ++i)
        if (cues[i].place && (!first || cues[i].place < first->place)) first = &cues[i];
    return first ? first->behind : 0;
}
unsigned wl3_cq_place(const wl3_cq_queue *q, unsigned index) {
    unsigned place = 0;
    if (index >= q->count || q->rec[index].state != WL3_CQ_QUEUED) return 0;
    for (unsigned i = 0; i <= index; ++i)
        if (q->rec[i].state == WL3_CQ_QUEUED) ++place;
    return place;
}

static wl3_cq_effect *emit(wl3_cq_effects *fx, wl3_cq_fx_kind kind, const wl3_cq_record *r, const wl3_cq_hold *h, int why) {
    wl3_cq_effect *e;
    if (fx->n >= WL3_CQ_EFFECTS) return NULL;
    e = &fx->fx[fx->n++];
    memset(e, 0, sizeof(*e));
    e->kind = kind;
    if (r) e->rec = *r;
    if (h) e->hold = *h;
    e->why = why;
    return e;
}
static void drop(wl3_cq_queue *q, unsigned index, int reason, wl3_cq_drop_stage at, wl3_cq_effects *fx) {
    wl3_cq_effect *e = emit(fx, WL3_CQ_FX_DROP, &q->rec[index], NULL, reason);
    if (e) {
        e->at = at;
        e->notify = reason != WL3_CQ_R_LEFT;
    }
    wl3_cq_remove(q, index);
}
static int judge_queued(const wl3_cq_record *r, const wl3_phase *phase) {
    if (!wl3_phase_member(phase, r->faction)) return WL3_CQ_R_ENDED;
    return wl3_phase_has_ended(phase, r->faction) ? WL3_CQ_R_ENDED : 0;
}
static void release_held(wl3_cq_queue *q, unsigned index, wl3_cq_fx_kind kind, int why, wl3_cq_effects *fx) {
    wl3_cq_effect *e = emit(fx, kind, NULL, NULL, why);
    if (e) e->held = q->held[index];
    memmove(&q->held[index], &q->held[index + 1], (q->helds - index - 1) * sizeof(q->held[0]));
    --q->helds;
}
static void release_changes(wl3_cq_queue *q, const wl3_phase *phase, uint64_t now_ms, wl3_cq_effects *fx) {
    for (unsigned i = 0; i < q->helds;) {
        const wl3_cq_held *h = &q->held[i];
        const wl3_cq_change_row *row = wl3_cq_rule_for(h->kind);
        bool ran_out = now_ms - h->since_ms >= WL3_CQ_CHANGE_HOLD_MS, runs = row->rule == WL3_CQ_HOLD_THEN_RUN;
        if (row->ended_refuses && (!wl3_phase_member(phase, h->faction) || wl3_phase_has_ended(phase, h->faction)))
            release_held(q, i, WL3_CQ_FX_CHANGE_REFUSE, WL3_CQ_R_ENDED, fx);
        else if (!has_command(q, h->character))
            release_held(q, i, WL3_CQ_FX_CHANGE_RUN, WL3_CQ_CHANGE_FREE, fx);
        else if (ran_out)
            release_held(q, i, runs ? WL3_CQ_FX_CHANGE_RUN : WL3_CQ_FX_CHANGE_REFUSE, runs ? WL3_CQ_CHANGE_TIMED_OUT : WL3_CQ_R_BUSY, fx);
        else
            ++i;
    }
}
static void end_due(wl3_cq_queue *q, const wl3_phase *phase, uint64_t now_ms, const wl3_cq_facts *facts, wl3_cq_effects *fx) {
    for (int slot = 0; slot < WL3_PHASE_SLOTS; ++slot) {
        int faction = wl3_phase_slot_faction(slot);
        unsigned bit = wl3_phase_bit(faction);
        bool acting = wl3_phase_member(phase, faction) && !wl3_phase_has_ended(phase, faction);
        uint32_t who = 0;
        int why = acting ? WL3_CQ_END_DUE : WL3_CQ_END_CANCELLED;
        wl3_cq_effect *e;
        if (!wl3_cq_ending(q, faction)) continue;
        if (acting && has_work(q, faction)) {
            q->unsettled &= ~bit;
            continue;
        }
        if (acting && facts->acting(facts->ctx, faction, &who)) {
            if (!(q->unsettled & bit)) {
                q->unsettled |= bit;
                q->unsettled_since_ms[slot] = now_ms;
            }
            if (now_ms - q->unsettled_since_ms[slot] < WL3_CQ_SETTLE_MS) continue;
            why = WL3_CQ_END_UNSETTLED;
        }
        q->ending &= ~bit;
        q->unsettled &= ~bit;
        if ((e = emit(fx, WL3_CQ_FX_END, NULL, NULL, why)) != NULL) {
            e->faction = faction;
            e->rec.character = why == WL3_CQ_END_UNSETTLED ? who : 0;
        }
    }
}
void wl3_cq_tick(wl3_cq_queue *q, const wl3_phase *phase, uint64_t now_ms, int frame, const wl3_cq_facts *facts, wl3_cq_effects *fx) {
    int running;
    uint32_t behind;
    fx->n = 0;
    for (unsigned i = q->count; i-- > 0;) {
        int reason;
        if (q->rec[i].state != WL3_CQ_QUEUED) continue;
        reason = judge_queued(&q->rec[i], phase);
        if (!reason) reason = facts->queued_reason(facts->ctx, &q->rec[i]);
        if (reason) drop(q, i, reason, WL3_CQ_AT_QUEUED, fx);
    }
    if ((running = wl3_cq_running(q)) >= 0) {
        wl3_cq_obs o;
        wl3_cq_progress how;
        memset(&o, 0, sizeof(o));
        facts->observe(facts->ctx, &q->rec[running], &o);
        o.frame = frame;
        o.now_ms = now_ms;
        how = wl3_cq_observe(&q->rec[running], &o);
        if (how != WL3_CQ_RUNNING) {
            emit(fx, WL3_CQ_FX_FINISH, &q->rec[running], NULL, how);
            wl3_cq_remove(q, (unsigned)running);
        }
    }
    for (unsigned i = q->holds; i-- > 0;) {
        bool listed = facts->hold_listed(facts->ctx, &q->hold[i]), expired = wl3_cq_hold_expired(&q->hold[i], now_ms);
        if (listed && !expired) continue;
        emit(fx, WL3_CQ_FX_HOLD_END, NULL, &q->hold[i], listed ? WL3_CQ_HOLD_TIMED_OUT : WL3_CQ_HOLD_LEFT);
        wl3_cq_hold_end(q, i);
    }
    release_changes(q, phase, now_ms, fx);
    end_due(q, phase, now_ms, facts, fx);
    if (phase->stage == WL3_PHASE_PLAYERS && !q->holds && wl3_cq_running(q) < 0)
        for (unsigned i = 0; i < q->count;) {
            int reason;
            if (!facts->is_free(facts->ctx, &q->rec[i])) {
                ++i;
                continue;
            }
            if ((reason = facts->recheck(facts->ctx, &q->rec[i])) != 0) {
                drop(q, i, reason, WL3_CQ_AT_RECHECK, fx);
                continue;
            }
            arm(&q->rec[i], now_ms, frame);
            emit(fx, WL3_CQ_FX_START, &q->rec[i], NULL, 0);
            break;
        }
    behind = wl3_cq_behind(q);
    for (unsigned i = 0; i < q->count; ++i) {
        wl3_cq_record *r = &q->rec[i];
        unsigned place;
        if (r->state != WL3_CQ_QUEUED || !r->guest) continue;
        place = wl3_cq_place(q, i);
        if (place == r->sent_place && behind == r->sent_behind) continue;
        r->sent_place = place;
        r->sent_behind = behind;
        emit(fx, WL3_CQ_FX_QUEUED, r, NULL, 0);
    }
}
void wl3_cq_run_failed(wl3_cq_queue *q, uint32_t id, wl3_cq_effects *fx) {
    int index = wl3_cq_find_id(q, id);
    fx->n = 0;
    if (index >= 0) drop(q, (unsigned)index, WL3_CQ_R_REPLAY, WL3_CQ_AT_RUN, fx);
}
void wl3_cq_drop_on_arrival(wl3_cq_queue *q, uint32_t id, int reason, wl3_cq_effects *fx) {
    int index = wl3_cq_find_id(q, id);
    fx->n = 0;
    if (index >= 0) drop(q, (unsigned)index, reason, WL3_CQ_AT_ARRIVAL, fx);
}
int wl3_cq_ap_reason(int cost, int ap) { return cost >= 0 && cost > ap ? WL3_CQ_G_NO_AP : 0; }
void wl3_cq_retire(wl3_cq_queue *q, wl3_cq_effects *fx) {
    fx->n = 0;
    while (q->count) {
        unsigned last = q->count - 1;
        if (q->rec[last].state == WL3_CQ_QUEUED) {
            drop(q, last, WL3_CQ_R_FIGHT_ENDED, WL3_CQ_AT_PHASE_END, fx);
            continue;
        }
        emit(fx, WL3_CQ_FX_FINISH, &q->rec[last], NULL, WL3_CQ_DONE_PHASE_ENDED);
        wl3_cq_remove(q, last);
    }
    while (q->holds) {
        emit(fx, WL3_CQ_FX_HOLD_END, NULL, &q->hold[q->holds - 1], WL3_CQ_HOLD_PHASE_ENDED);
        wl3_cq_hold_end(q, q->holds - 1);
    }
    while (q->helds) release_held(q, 0, WL3_CQ_FX_CHANGE_RUN, WL3_CQ_CHANGE_PHASE_ENDED, fx);
    for (int slot = 0; slot < WL3_PHASE_SLOTS; ++slot) {
        int faction = wl3_phase_slot_faction(slot);
        wl3_cq_effect *e;
        if (!wl3_cq_ending(q, faction)) continue;
        if ((e = emit(fx, WL3_CQ_FX_END, NULL, NULL, WL3_CQ_END_PHASE_ENDED)) != NULL) e->faction = faction;
    }
    q->ending = q->unsettled = 0;
}
void wl3_cq_drop_changes(wl3_cq_queue *q, wl3_cq_effects *fx) {
    fx->n = 0;
    while (q->helds) {
        bool runs = wl3_cq_rule_for(q->held[0].kind)->rule == WL3_CQ_HOLD_THEN_RUN;
        release_held(q, 0, runs ? WL3_CQ_FX_CHANGE_RUN : WL3_CQ_FX_CHANGE_REFUSE, runs ? WL3_CQ_CHANGE_CLEANED_UP : WL3_CQ_R_FIGHT_ENDED, fx);
    }
}

uint32_t wl3_cq_count(wl3_cq_counts *c, uintptr_t connection, uint32_t character) {
    unsigned slot;
    if (c->connection != connection) {
        memset(c, 0, sizeof(*c));
        c->connection = connection;
    }
    for (unsigned i = 0; i < c->n; ++i)
        if (c->character[i] == character) return ++c->count[i];
    if (c->n < WL3_CQ_COUNTED) slot = c->n++;
    else {
        slot = c->next;
        c->next = (c->next + 1) % WL3_CQ_COUNTED;
    }
    c->character[slot] = character;
    c->count[slot] = 1;
    return 1;
}
uint32_t wl3_cq_count_peek(const wl3_cq_counts *c, uint32_t character) {
    for (unsigned i = 0; i < c->n; ++i)
        if (c->character[i] == character) return c->count[i];
    return 0;
}

static wl3_cq_block *block_of(wl3_cq_blocks *bs, uint32_t character) {
    for (unsigned i = 0; i < WL3_CQ_BLOCKS; ++i)
        if (bs->b[i].n && bs->b[i].character == character) return &bs->b[i];
    return NULL;
}
void wl3_cq_block_add(wl3_cq_blocks *bs, uint32_t character, uintptr_t fight, uint32_t count, uint64_t now_ms) {
    wl3_cq_block *b = block_of(bs, character);
    if (!b) {
        unsigned oldest = 0;
        for (unsigned i = 0; i < WL3_CQ_BLOCKS && !b; ++i)
            if (!bs->b[i].n) b = &bs->b[i];
            else if (bs->b[i].since_ms < bs->b[oldest].since_ms)
                oldest = i;
        if (!b) b = &bs->b[oldest];
        memset(b, 0, sizeof(*b));
        b->character = character;
    }
    if (!b->n) b->since_ms = now_ms;
    b->fight = fight;
    if (b->n == WL3_CQ_OPEN) {
        memmove(&b->open[0], &b->open[1], (WL3_CQ_OPEN - 1) * sizeof(b->open[0]));
        --b->n;
    }
    b->open[b->n++] = count;
}
bool wl3_cq_block_answer(wl3_cq_blocks *bs, uint32_t character, uint32_t count) {
    wl3_cq_block *b = block_of(bs, character);
    if (!b) return false;
    for (unsigned i = 0; i < b->n; ++i)
        if (b->open[i] == count) {
            memmove(&b->open[i], &b->open[i + 1], (b->n - i - 1) * sizeof(b->open[0]));
            --b->n;
            return true;
        }
    return false;
}
bool wl3_cq_blocked(const wl3_cq_blocks *bs, uint32_t character, uint64_t now_ms) {
    for (unsigned i = 0; i < WL3_CQ_BLOCKS; ++i)
        if (bs->b[i].n && bs->b[i].character == character) return now_ms - bs->b[i].since_ms < WL3_CQ_BLOCK_MS;
    return false;
}
unsigned wl3_cq_block_open(const wl3_cq_blocks *bs, uint32_t character) {
    for (unsigned i = 0; i < WL3_CQ_BLOCKS; ++i)
        if (bs->b[i].n && bs->b[i].character == character) return bs->b[i].n;
    return 0;
}
void wl3_cq_block_clear(wl3_cq_blocks *bs, uint32_t character) {
    for (unsigned i = 0; i < WL3_CQ_BLOCKS; ++i)
        if (!character || bs->b[i].character == character) memset(&bs->b[i], 0, sizeof(bs->b[i]));
}

bool wl3_cq_verdict_ok(const wl3_cq_verdict *v) {
    bool counted = v->kind == WL3_CQ_V_QUEUED || v->kind == WL3_CQ_V_STARTED || v->kind == WL3_CQ_V_DROPPED;
    bool with_reason = v->kind == WL3_CQ_V_DROPPED || v->kind == WL3_CQ_V_REFUSED;
    if (!counted && v->kind != WL3_CQ_V_REFUSED) return false;
    if (!v->zone || !v->character) return false;
    if (counted ? !v->count || v->klass >= WL3_CQ_CLASSES : v->count || (v->klass != WL3_CQ_V_MOVE && v->klass != WL3_CQ_V_CHANGE)) return false;
    if (with_reason ? !wl3_cq_reason_valid(v->reason) : v->reason != 0) return false;
    if (v->kind == WL3_CQ_V_QUEUED ? !v->place : v->place || v->behind) return false;
    return true;
}
const char *wl3_cq_verdict_name(int kind) {
    switch (kind) {
    case WL3_CQ_V_QUEUED: return "queued";
    case WL3_CQ_V_STARTED: return "started";
    case WL3_CQ_V_DROPPED: return "dropped";
    case WL3_CQ_V_REFUSED: return "refused";
    }
    return "?";
}
static void put32(unsigned char *p, uint32_t v) {
    p[0] = (unsigned char)v;
    p[1] = (unsigned char)(v >> 8);
    p[2] = (unsigned char)(v >> 16);
    p[3] = (unsigned char)(v >> 24);
}
static uint32_t get32(const unsigned char *p) { return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24; }
bool wl3_cq_encode(unsigned char out[WL3_CQ_WIRE_SIZE], const wl3_cq_verdict *v) {
    if (!wl3_cq_verdict_ok(v)) return false;
    out[0] = 'C';
    out[1] = 'Q';
    out[2] = WL3_CQ_WIRE_VERSION;
    out[3] = (unsigned char)v->kind;
    put32(out + 4, v->zone);
    put32(out + 8, v->phase);
    put32(out + 12, v->character);
    put32(out + 16, v->count);
    put32(out + 20, v->behind);
    out[24] = v->reason;
    out[25] = v->klass;
    out[26] = v->place;
    out[27] = v->ap;
    return true;
}
bool wl3_cq_decode(const unsigned char *in, size_t length, wl3_cq_verdict *v) {
    wl3_cq_verdict d;
    if (!in || length != WL3_CQ_WIRE_SIZE || in[0] != 'C' || in[1] != 'Q' || in[2] != WL3_CQ_WIRE_VERSION) return false;
    d.kind = (wl3_cq_verdict_kind)in[3];
    d.zone = get32(in + 4);
    d.phase = get32(in + 8);
    d.character = get32(in + 12);
    d.count = get32(in + 16);
    d.behind = get32(in + 20);
    d.reason = in[24];
    d.klass = in[25];
    d.place = in[26];
    d.ap = in[27];
    if (!wl3_cq_verdict_ok(&d)) return false;
    *v = d;
    return true;
}
