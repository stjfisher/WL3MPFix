#include "combat_move_sync_logic.h"
#include <math.h>
#include <string.h>

#define C(rpc, rva, starts, lists) {"NetworkAI", "RpcCommand" rpc, rva, WL3_MS_RPC_COMMAND, starts, WL3_MS_ON_NETWORK_AI, 0, false, lists}
#define M(rpc, rva, kind) {"Mob", rpc, rva, kind, WL3_MS_CLASS_OTHER, WL3_MS_ON_MOB, 0, false, WL3_MS_LISTS_OTHER}
#define P(rpc, rva, kind, skip, echo) {"LocalPlayerPartyInput", rpc, rva, kind, WL3_MS_CLASS_OTHER, WL3_MS_ON_ARGUMENT, skip, echo, WL3_MS_LISTS_OTHER}
#define OTHER WL3_MS_LISTS_OTHER
#define ATTACK WL3_MS_LISTS_ATTACK
#define LATER WL3_MS_LISTS_LATER
const wl3_ms_counted_rpc wl3_ms_counted[] = {
    C("LookAtPosition", 0x93E7E0, WL3_MS_CLASS_OTHER, OTHER),
    C("Ambush", 0x93D4F0, WL3_MS_CLASS_OTHER, OTHER),
    C("FullTurnAmbush", 0x93E430, WL3_MS_CLASS_OTHER, OTHER),
    C("ExitFullTurnAmbush", 0x93E0A0, WL3_MS_CLASS_OTHER, OTHER),
    C("Path", 0x93F250, WL3_MS_CLASS_MOVE, OTHER),
    C("FreeAvoidancePath", 0x93E220, WL3_MS_CLASS_MOVE, OTHER),
    C("PathCar", 0x93F020, WL3_MS_CLASS_CAR, OTHER),
    C("PathCarWithPushes", 0x93EDD0, WL3_MS_CLASS_CAR, OTHER),
    C("PushToPosition", 0x93F690, WL3_MS_CLASS_OTHER, OTHER),
    C("WaitForAmbush", 0x93FD90, WL3_MS_CLASS_OTHER, OTHER),
    C("WaitForCamera", 0x940150, WL3_MS_CLASS_OTHER, OTHER),
    C("WaitForCameraFrame", 0x93FF40, WL3_MS_CLASS_OTHER, OTHER),
    C("Wait", 0x940710, WL3_MS_CLASS_OTHER, OTHER),
    C("PlayCustomIdleAnimation", 0x93F480, WL3_MS_CLASS_OTHER, OTHER),
    C("Reload", 0x93F860, WL3_MS_CLASS_OTHER, LATER),
    C("Crouch", 0x93DED0, WL3_MS_CLASS_OTHER, OTHER),
    C("Uncrouch", 0x93FBC0, WL3_MS_CLASS_OTHER, OTHER),
    C("SwapWeapons", 0x93FA30, WL3_MS_CLASS_OTHER, OTHER),
    C("Attack", 0x93D9F0, WL3_MS_CLASS_OTHER, ATTACK),
    C("AreaAttack", 0x93D670, WL3_MS_CLASS_OTHER, ATTACK),
    C("MoveAndMeleeAttack", 0x93EA90, WL3_MS_CLASS_MELEE, ATTACK),
    C("AbilityAttack", 0x93D0B0, WL3_MS_CLASS_OTHER, ATTACK),
    C("AbilityAttackFromInventory", 0x93CE50, WL3_MS_CLASS_OTHER, ATTACK),
    C("AbilityAreaAttack", 0x93C920, WL3_MS_CLASS_OTHER, ATTACK),
    C("AbilityAreaAttackWithThrow", 0x93C680, WL3_MS_CLASS_OTHER, ATTACK),
    C("AbilityMoveAndMeleeAttack", 0x93D310, WL3_MS_CLASS_MELEE, ATTACK),
    C("AbilityAreaSpawn", 0x93CC70, WL3_MS_CLASS_OTHER, ATTACK),
    C("Interact", 0x93E5B0, WL3_MS_CLASS_INTERACT, OTHER),
    C("WaitForConversation", 0x940320, WL3_MS_CLASS_OTHER, OTHER),
    C("WaitForScriptedConversation", 0x940510, WL3_MS_CLASS_OTHER, OTHER),
    C("Cower", 0x93DD40, WL3_MS_CLASS_OTHER, OTHER),
    {"NetworkAI", "RpcDebugWarp", 0x9408E0, WL3_MS_RPC_COMMAND, WL3_MS_CLASS_OTHER, WL3_MS_ON_NETWORK_AI, 0, false, OTHER},
    M("RpcAddActionPoints", 0x823C10, WL3_MS_RPC_AP),
    M("RpcStartCombatTurn", 0x8253F0, WL3_MS_RPC_TURN_START),
    M("RpcEndCombatTurn", 0x823DF0, WL3_MS_RPC_TURN_END),
    M("RpcStartCombat", 0x8255B0, WL3_MS_RPC_FIGHT),
    M("RpcEndCombat", 0x823FA0, WL3_MS_RPC_FIGHT),
    M("RpcSetState", 0x824EA0, WL3_MS_RPC_STATE),
    M("RpcWarp", 0x826010, WL3_MS_RPC_GRID),
    M("RpcWarpFromUnderCar", 0x825DB0, WL3_MS_RPC_GRID),
    M("RpcWarpFromUnderCarByGridLocation", 0x825B40, WL3_MS_RPC_GRID),
    M("RpcMoveToGrid", 0x8243F0, WL3_MS_RPC_GRID),
    M("RpcSetCombatStartPosition", 0x824770, WL3_MS_RPC_GRID),
    P("RpcStop", 0xC4CBD0, WL3_MS_RPC_COMMAND, 0, false),
    P("RpcMove", 0xC4B1B0, WL3_MS_RPC_MOVE, 1, true),
    P("RpcClearAI", 0xC4A610, WL3_MS_RPC_COMMAND, 0, true),
};
#undef C
#undef M
#undef P
#undef OTHER
#undef ATTACK
#undef LATER
const size_t wl3_ms_counted_count = sizeof(wl3_ms_counted) / sizeof(wl3_ms_counted[0]);

/* ---- the wire ---- */
static void put32(unsigned char *p, uint32_t v) {
    p[0] = (unsigned char)v;
    p[1] = (unsigned char)(v >> 8);
    p[2] = (unsigned char)(v >> 16);
    p[3] = (unsigned char)(v >> 24);
}
static uint32_t get32(const unsigned char *p) { return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24; }
static bool no_square(const float p[3]) { return p[0] == 0.0f && p[1] == 0.0f && p[2] == 0.0f; }
static bool kind_carries(uint8_t kind, int16_t ap, const float pos[3]) {
    return ap >= 0 && (kind == WL3_MS_KIND_CORRECTION || (kind == WL3_MS_KIND_POSITION && ap == 0) || (kind == WL3_MS_KIND_AP && no_square(pos)));
}
static bool finite3(const float p[3]) { return isfinite(p[0]) && isfinite(p[1]) && isfinite(p[2]); }

size_t wl3_ms_encode(unsigned char out[WL3_MS_WIRE], const wl3_ms_wire *w) {
    uint32_t bits;
    if (!out || !w || !w->character || !w->zone_id || !finite3(w->pos) || !kind_carries(w->kind, w->ap, w->pos)) return 0;
    memset(out, 0, WL3_MS_WIRE);
    out[0] = 'C';
    out[1] = 'M';
    out[2] = WL3_MS_VERSION;
    out[3] = w->kind;
    put32(out + 4, w->zone_id);
    put32(out + 8, w->phase);
    put32(out + 12, w->character);
    put32(out + 16, w->count);
    for (int i = 0; i < 3; ++i) {
        memcpy(&bits, &w->pos[i], 4);
        put32(out + 20 + 4 * i, bits);
    }
    out[32] = (unsigned char)(uint16_t)w->ap;
    out[33] = (unsigned char)((uint16_t)w->ap >> 8);
    return WL3_MS_WIRE;
}
bool wl3_ms_decode(const unsigned char *in, size_t len, wl3_ms_wire *w) {
    uint32_t bits;
    if (!in || !w || len != WL3_MS_WIRE || in[0] != 'C' || in[1] != 'M' || in[2] != WL3_MS_VERSION || in[34] || in[35]) return false;
    memset(w, 0, sizeof(*w));
    w->kind = in[3];
    w->zone_id = get32(in + 4);
    w->phase = get32(in + 8);
    w->character = get32(in + 12);
    w->count = get32(in + 16);
    for (int i = 0; i < 3; ++i) {
        bits = get32(in + 20 + 4 * i);
        memcpy(&w->pos[i], &bits, 4);
    }
    w->ap = (int16_t)(uint16_t)((unsigned)in[32] | (unsigned)in[33] << 8);
    return w->zone_id && w->character && finite3(w->pos) && kind_carries(w->kind, w->ap, w->pos);
}
size_t wl3_ms_read_packed(const unsigned char *data, size_t length, size_t pos, uint32_t *value) {
    unsigned char b0;
    size_t n;
    if (!data || !value || pos >= length) return 0;
    b0 = data[pos];
    n = b0 <= 0xF0 ? 1u : b0 <= 0xF8 ? 2u : b0 == 0xF9 ? 3u : b0 == 0xFA ? 4u : 5u;
    if (n > length - pos) return 0;
    data += pos;
    switch (n) {
    case 1: *value = b0; break;
    case 2: *value = 240u + 256u * (uint32_t)(b0 - 241u) + data[1]; break;
    case 3: *value = 2288u + 256u * (uint32_t)data[1] + data[2]; break;
    case 4: *value = (uint32_t)data[1] | (uint32_t)data[2] << 8 | (uint32_t)data[3] << 16; break;
    default: *value = get32(data + 1); break;
    }
    return n;
}

/* ---- names ---- */
#define MOVES (WL3_MS_RPC_COMMAND | WL3_MS_RPC_MOVE | WL3_MS_RPC_GRID)
wl3_ms_cause wl3_ms_cause_of(unsigned kinds) {
    if (kinds & (WL3_MS_RPC_COMMAND | WL3_MS_RPC_MOVE)) return WL3_MS_CAUSE_COMMAND;
    if (kinds & (WL3_MS_RPC_TURN_START | WL3_MS_RPC_TURN_END | WL3_MS_RPC_FIGHT)) return WL3_MS_CAUSE_TURN;
    if (kinds & WL3_MS_RPC_AP) return WL3_MS_CAUSE_AP;
    if (kinds & WL3_MS_RPC_STATE) return WL3_MS_CAUSE_STATE;
    if (kinds & WL3_MS_RPC_GRID) return WL3_MS_CAUSE_GRID;
    return WL3_MS_CAUSE_OTHER;
}
const char *wl3_ms_cause_name(wl3_ms_cause cause) {
    switch (cause) {
    case WL3_MS_CAUSE_COMMAND: return "newer command";
    case WL3_MS_CAUSE_TURN: return "turn or fight start or end";
    case WL3_MS_CAUSE_AP: return "AP change";
    case WL3_MS_CAUSE_STATE: return "state change";
    case WL3_MS_CAUSE_GRID: return "grid move";
    case WL3_MS_CAUSE_OTHER:
    case WL3_MS_CAUSES: break;
    }
    return "count change";
}
const char *wl3_ms_class_name(wl3_ms_class c) {
    switch (c) {
    case WL3_MS_CLASS_MOVE: return "move";
    case WL3_MS_CLASS_CAR: return "kodiak";
    case WL3_MS_CLASS_MELEE: return "melee walk";
    case WL3_MS_CLASS_INTERACT: return "interaction";
    case WL3_MS_CLASS_TURN_END: return "turn end";
    case WL3_MS_CLASS_OTHER:
    case WL3_MS_CLASSES: break;
    }
    return "other";
}
const char *wl3_ms_host_verdict_name(wl3_ms_host_verdict v) {
    switch (v) {
    case WL3_MS_HOST_WAIT: return "wait";
    case WL3_MS_HOST_SEND: return "send";
    case WL3_MS_HOST_SUPERSEDED: return "superseded";
    case WL3_MS_HOST_DOWN: return "down";
    case WL3_MS_HOST_LEFT: return "left the fight";
    case WL3_MS_HOST_NO_SQUARE: return "no square";
    case WL3_MS_HOST_TIMEOUT: return "timeout";
    }
    return "?";
}
const char *wl3_ms_peer_verdict_name(wl3_ms_peer_verdict v) {
    switch (v) {
    case WL3_MS_PEER_WAIT: return "wait";
    case WL3_MS_PEER_APPLY: return "apply";
    case WL3_MS_PEER_NEWER: return "newer";
    case WL3_MS_PEER_LEFT: return "left combat";
    case WL3_MS_PEER_TIMEOUT: return "timeout";
    }
    return "?";
}

/* ---- the record ---- */
bool wl3_ms_busy(const wl3_ms_record *r) {
    return r && (r->pending.armed || r->held.held || r->stick.on || r->measure.armed || r->ap_due.armed || r->ap_held.held || r->late.on);
}

static wl3_ms_arm arm(wl3_ms_record *r, wl3_ms_pending next) {
    wl3_ms_arm a;
    a.armed = true;
    a.replaced = r->pending.armed;
    a.was = r->pending;
    r->pending = next;
    return a;
}
static wl3_ms_pending pending_of(bool position_only, uint32_t count, uintptr_t zone, uint32_t zone_id, uint32_t phase, uint64_t now_ms,
                                 wl3_ms_class klass) {
    wl3_ms_pending p;
    p.armed = true;
    p.position_only = position_only;
    p.rearm = false;
    p.count = count;
    p.zone = zone;
    p.zone_id = zone_id;
    p.phase = phase;
    p.armed_ms = now_ms;
    p.klass = klass;
    return p;
}

static bool path_bearing(wl3_ms_class c) { return c == WL3_MS_CLASS_MOVE || c == WL3_MS_CLASS_CAR || c == WL3_MS_CLASS_MELEE || c == WL3_MS_CLASS_INTERACT; }
static void walked_in(wl3_ms_phase_walk *w, uintptr_t zone, uint32_t zone_id, uint32_t phase) {
    w->set = true;
    w->zone = zone;
    w->zone_id = zone_id;
    w->phase = phase;
}
wl3_ms_arm wl3_ms_on_counted(wl3_ms_record *r, wl3_ms_rpc_kind kind, wl3_ms_class starts, const wl3_ms_count_facts *f) {
    wl3_ms_arm a;
    memset(&a, 0, sizeof(a));
    if (!r || !f) return a;
    ++r->count;
    r->ran[r->count % WL3_MS_RECENT].count = r->count;
    r->ran[r->count % WL3_MS_RECENT].ms = f->now_ms;
    r->warped = false;
    if (kind == WL3_MS_RPC_COMMAND) r->starts = starts;
    if (r->held.held) r->held_kinds |= (unsigned)kind;
    if (r->stick.on && kind == WL3_MS_RPC_MOVE) r->stick.moved_again = true;
    if (kind & MOVES) r->measure.armed = false;
    if (kind == WL3_MS_RPC_FIGHT) r->late.on = false;
    if (!f->host) return a;
    if (kind == WL3_MS_RPC_COMMAND && path_bearing(starts) && f->in_phase) walked_in(&r->walked_in_phase, f->zone, f->zone_id, f->phase);
    if (kind == WL3_MS_RPC_FIGHT) {
        r->walked_in_phase.set = r->after_turn_end.set = false;
        return a;
    }
    if (kind == WL3_MS_RPC_TURN_END) {
        if (r->walked_in_phase.set && f->zone && r->walked_in_phase.zone == f->zone) r->after_turn_end = r->walked_in_phase;
        r->walked_in_phase.set = false;
    }
    if (r->after_turn_end.set && f->standing && !(r->pending.armed && r->pending.position_only)) {
        a = arm(r, pending_of(true, r->count, r->after_turn_end.zone, r->after_turn_end.zone_id, r->after_turn_end.phase, f->now_ms, WL3_MS_CLASS_TURN_END));
        a.rearm = r->pending.rearm = kind != WL3_MS_RPC_TURN_END;
    }
    if (kind == WL3_MS_RPC_TURN_START) r->walked_in_phase.set = r->after_turn_end.set = false;
    return a;
}
wl3_ms_pending wl3_ms_disarm(wl3_ms_record *r) {
    wl3_ms_pending p;
    memset(&p, 0, sizeof(p));
    if (!r) return p;
    p = r->pending;
    r->pending.armed = false;
    return p;
}
wl3_ms_pending wl3_ms_on_other_ai(wl3_ms_record *r) {
    wl3_ms_pending p = wl3_ms_disarm(r);
    if (r) r->walked_in_phase.set = r->after_turn_end.set = false;
    return p;
}

wl3_ms_path_outcome wl3_ms_on_path_end(wl3_ms_record *r, const wl3_ms_path_facts *f) {
    wl3_ms_path_outcome o;
    memset(&o, 0, sizeof(o));
    if (!r || !f) return o;
    if (!f->host) o.verdict = WL3_MS_PATH_GUEST;
    else if (!f->in_phase) o.verdict = WL3_MS_PATH_NO_PHASE;
    else if (f->other_ai) o.verdict = WL3_MS_PATH_OTHER_AI;
    else o.verdict = WL3_MS_PATH_ARMED;
    if (f->car) o.klass = WL3_MS_CLASS_CAR;
    else if (r->starts == WL3_MS_CLASS_MELEE || r->starts == WL3_MS_CLASS_INTERACT) o.klass = r->starts;
    else o.klass = WL3_MS_CLASS_MOVE;
    if (o.verdict == WL3_MS_PATH_OTHER_AI) r->walked_in_phase.set = false;
    if (o.verdict != WL3_MS_PATH_ARMED) return o;
    o.arm = arm(r, pending_of(false, r->count, f->zone, f->zone_id, f->phase, f->now_ms, o.klass));
    walked_in(&r->walked_in_phase, f->zone, f->zone_id, f->phase);
    return o;
}

wl3_ms_host_verdict wl3_ms_host_due(const wl3_ms_pending *p, const wl3_ms_host_facts *f) {
    if (!p || !p->armed || !f) return WL3_MS_HOST_WAIT;
    if (!p->position_only && f->count != p->count) return WL3_MS_HOST_SUPERSEDED;
    if (!f->standing) return WL3_MS_HOST_DOWN;
    if (!f->in_fight || f->zone != p->zone) return WL3_MS_HOST_LEFT;
    if (f->idle) return f->has_position && finite3(f->position) ? WL3_MS_HOST_SEND : WL3_MS_HOST_NO_SQUARE;
    return f->now_ms - p->armed_ms >= WL3_MS_PENDING_MS ? WL3_MS_HOST_TIMEOUT : WL3_MS_HOST_WAIT;
}
wl3_ms_host_outcome wl3_ms_host_step(wl3_ms_record *r, const wl3_ms_host_facts *f, uint32_t character) {
    wl3_ms_host_outcome o;
    memset(&o, 0, sizeof(o));
    if (!r || !f || (o.verdict = wl3_ms_host_due(&r->pending, f)) == WL3_MS_HOST_WAIT) return o;
    o.was = r->pending;
    r->pending.armed = false;
    if (o.verdict != WL3_MS_HOST_SEND) return o;
    o.w.kind = o.was.position_only ? WL3_MS_KIND_POSITION : WL3_MS_KIND_CORRECTION;
    o.w.zone_id = o.was.zone_id;
    o.w.phase = o.was.phase;
    o.w.character = character;
    o.w.count = f->count;
    memcpy(o.w.pos, f->position, sizeof(o.w.pos));
    o.w.ap = o.was.position_only ? 0 : (int16_t)(f->ap < 0 ? 0 : f->ap > INT16_MAX ? INT16_MAX : f->ap);
    return o;
}

wl3_ms_arrival wl3_ms_peer_arrive(uint32_t count_here, uint32_t message_count) {
    int32_t ahead = (int32_t)(count_here - message_count);
    return ahead > 0 ? WL3_MS_ARRIVE_STALE : ahead < 0 ? WL3_MS_ARRIVE_REBASE : WL3_MS_ARRIVE_MATCH;
}
wl3_ms_arrival_outcome wl3_ms_on_arrival(wl3_ms_record *r, const wl3_ms_wire *w, uint64_t now_ms) {
    wl3_ms_arrival_outcome o;
    memset(&o, 0, sizeof(o));
    o.verdict = WL3_MS_ARRIVAL_STALE;
    if (!r || !w) return o;
    o.count_before = r->count;
    switch (wl3_ms_peer_arrive(r->count, w->count)) {
    case WL3_MS_ARRIVE_STALE: {
        const wl3_ms_ran *next = &r->ran[(w->count + 1u) % WL3_MS_RECENT];
        o.ahead_kept = next->count == w->count + 1u;
        o.ahead_ms = o.ahead_kept ? now_ms - next->ms : 0;
        if (o.ahead_kept && o.ahead_ms < WL3_MS_IN_FLIGHT_MS) return o;
        o.down = true;
        break;
    }
    case WL3_MS_ARRIVE_REBASE:
        o.rebased = true;
        r->count = w->count;
        break;
    case WL3_MS_ARRIVE_MATCH: break;
    }
    if (r->warped) {
        o.verdict = WL3_MS_ARRIVAL_WARPED;
        return o;
    }
    o.verdict = WL3_MS_ARRIVAL_HELD;
    o.replaced = r->held.held;
    o.replaced_count = r->held.w.count;
    o.replaced_zone_id = r->held.w.zone_id;
    o.replaced_phase = r->held.w.phase;
    r->held.held = true;
    r->held.down = o.down;
    r->held.expect = o.down ? r->count : w->count;
    r->held.w = *w;
    r->held.arrived_ms = now_ms;
    r->held_kinds = 0;
    r->stick.on = false;
    r->measure.armed = false;
    return o;
}

wl3_ms_peer_verdict wl3_ms_peer_due(const wl3_ms_held *h, const wl3_ms_peer_facts *f) {
    if (!h || !h->held || !f) return WL3_MS_PEER_WAIT;
    if (f->count != h->expect) return WL3_MS_PEER_NEWER;
    if (!f->in_fight) return WL3_MS_PEER_LEFT;
    if (f->idle) return WL3_MS_PEER_APPLY;
    return f->now_ms - h->arrived_ms >= WL3_MS_HOLD_MS ? WL3_MS_PEER_TIMEOUT : WL3_MS_PEER_WAIT;
}
static void arm_measure(wl3_ms_record *r, wl3_ms_peer_verdict why, wl3_ms_cause cause, const wl3_ms_wire *w, uint64_t now_ms) {
    r->measure.armed = true;
    r->measure.why = why;
    r->measure.cause = cause;
    r->measure.zone_id = w->zone_id;
    r->measure.phase = w->phase;
    memcpy(r->measure.pos, w->pos, sizeof(r->measure.pos));
    r->measure.since_ms = now_ms;
}
wl3_ms_peer_outcome wl3_ms_guest_step(wl3_ms_record *r, const wl3_ms_peer_facts *f) {
    wl3_ms_peer_outcome o;
    memset(&o, 0, sizeof(o));
    if (!r || !f || (o.verdict = wl3_ms_peer_due(&r->held, f)) == WL3_MS_PEER_WAIT) return o;
    o.was = r->held;
    o.count_before = r->count;
    r->held.held = false;
    if (o.verdict == WL3_MS_PEER_APPLY) {
        if (o.was.down) {
            o.rebased_down = true;
            r->count = o.was.w.count;
        }
        return o;
    }
    o.cause = o.verdict == WL3_MS_PEER_NEWER ? wl3_ms_cause_of(r->held_kinds) : WL3_MS_CAUSE_OTHER;
    if (o.verdict != WL3_MS_PEER_NEWER || !(r->held_kinds & MOVES)) arm_measure(r, o.verdict, o.cause, &o.was.w, f->now_ms);
    return o;
}
wl3_ms_peer_outcome wl3_ms_on_fight_end(wl3_ms_record *r, uint64_t now_ms) {
    wl3_ms_peer_outcome o;
    memset(&o, 0, sizeof(o));
    if (!r || !r->held.held) return o;
    o.verdict = WL3_MS_PEER_LEFT;
    o.was = r->held;
    o.count_before = r->count;
    o.cause = WL3_MS_CAUSE_OTHER;
    r->held.held = false;
    arm_measure(r, WL3_MS_PEER_LEFT, WL3_MS_CAUSE_OTHER, &o.was.w, now_ms);
    return o;
}
bool wl3_ms_open_in_fight(const wl3_ms_record *r, uint32_t zone_id) {
    return r && zone_id &&
           ((r->held.held && r->held.w.zone_id == zone_id) || (r->pending.armed && r->pending.zone_id == zone_id) ||
            (r->ap_held.held && r->ap_held.w.zone_id == zone_id) || (r->ap_due.armed && r->ap_due.zone_id == zone_id));
}
bool wl3_ms_measure_take(wl3_ms_record *r, bool now, wl3_ms_measure *out) {
    if (!r || !r->measure.armed || !now) return false;
    if (out) *out = r->measure;
    r->measure.armed = false;
    return true;
}

bool wl3_ms_same_square(float distance) { return distance <= WL3_MS_SAME_SQUARE; }
wl3_ms_apply wl3_ms_plan_apply(const wl3_ms_wire *w, float square_distance, int ap_here) {
    wl3_ms_apply a;
    a.move = !wl3_ms_same_square(square_distance);
    a.ap_delta = !w || w->kind == WL3_MS_KIND_POSITION ? 0 : w->ap - ap_here;
    a.redraw = a.ap_delta > 0 || (a.move && a.ap_delta == 0);
    return a;
}
void wl3_ms_on_applied(wl3_ms_record *r, const wl3_ms_wire *w, uint64_t now_ms) {
    if (!r || !w) return;
    r->stick.on = true;
    r->stick.moved_again = false;
    r->stick.count = r->count;
    r->stick.zone_id = w->zone_id;
    r->stick.phase = w->phase;
    memcpy(r->stick.pos, w->pos, sizeof(r->stick.pos));
    r->stick.due_ms = now_ms + WL3_MS_STICK_MS;
    r->measure.armed = false;
}
bool wl3_ms_stick_due(const wl3_ms_record *r, uint64_t now_ms) { return r && r->stick.on && now_ms >= r->stick.due_ms; }
wl3_ms_stick_verdict wl3_ms_stick_end(wl3_ms_record *r, bool has_position, float distance) {
    if (!r) return WL3_MS_STICK_UNKNOWN;
    r->stick.on = false;
    if (r->count != r->stick.count) return r->stick.moved_again ? WL3_MS_MOVED_AGAIN : WL3_MS_COUNTED_SINCE;
    if (!has_position) return WL3_MS_STICK_UNKNOWN;
    return wl3_ms_same_square(distance) ? WL3_MS_STUCK : WL3_MS_UNSTUCK;
}

wl3_ms_warp_outcome wl3_ms_on_scripted_warp(wl3_ms_record *r, bool host) {
    wl3_ms_warp_outcome o;
    memset(&o, 0, sizeof(o));
    if (!r) return o;
    if (host) {
        if (!r->pending.armed) return o;
        o.verdict = WL3_MS_WARP_DROPPED_ARMED;
        o.pending = r->pending;
        r->pending.armed = false;
        return o;
    }
    r->warped = true;
    r->stick.on = false;
    r->measure.armed = false;
    if (!r->held.held) return o;
    o.verdict = WL3_MS_WARP_DROPPED_HELD;
    o.held = r->held;
    r->held.held = false;
    return o;
}

wl3_ms_expiry wl3_ms_expire(wl3_ms_record *r, uint64_t now_ms) {
    wl3_ms_expiry e;
    memset(&e, 0, sizeof(e));
    if (!r) return e;
    if (r->measure.armed && now_ms - r->measure.since_ms >= WL3_MS_HOLD_MS) r->measure.armed = false;
    if (r->pending.armed && now_ms - r->pending.armed_ms >= WL3_MS_PENDING_MS) {
        e.pending_dropped = true;
        e.pending = r->pending;
        r->pending.armed = false;
    }
    if (r->held.held && now_ms - r->held.arrived_ms >= WL3_MS_HOLD_MS) {
        e.held_dropped = true;
        e.held = r->held;
        r->held.held = false;
        arm_measure(r, WL3_MS_PEER_TIMEOUT, WL3_MS_CAUSE_OTHER, &e.held.w, now_ms);
    }
    if (r->stick.on && now_ms >= r->stick.due_ms + WL3_MS_STICK_MS) r->stick.on = false;
    return e;
}

wl3_ms_ap_due wl3_ms_ap_expire(wl3_ms_record *r, uint64_t now_ms) {
    wl3_ms_ap_due was;
    memset(&was, 0, sizeof(was));
    if (!r || !r->ap_due.armed || now_ms - r->ap_due.armed_ms < WL3_MS_PENDING_MS) return was;
    return wl3_ms_ap_disarm(r);
}

/* ---- the AP push ---- */
wl3_ms_ap_arm_verdict wl3_ms_ap_on_counted(wl3_ms_record *r, const wl3_ms_ap_arm_facts *f) {
    bool again;
    if (!r || !f || !f->host || !f->in_phase || !f->standing || f->kind == WL3_MS_RPC_FIGHT) return WL3_MS_AP_NO_ARM;
    again = r->ap_due.armed;
    if (!again && f->other_ai) return WL3_MS_AP_NO_ARM;
    r->ap_due.armed = true;
    r->ap_due.zone = f->zone;
    r->ap_due.zone_id = f->zone_id;
    r->ap_due.phase = f->phase;
    r->ap_due.armed_ms = f->now_ms;
    return again ? WL3_MS_AP_REARMED : WL3_MS_AP_ARMED;
}
void wl3_ms_late_add_started(wl3_ms_record *r, uint32_t frame) {
    if (!r) return;
    r->late.on = true;
    r->late.last_frame = frame;
    r->late.quiet = 0;
}
bool wl3_ms_late_add_step(wl3_ms_record *r, const wl3_ms_late_add_facts *f) {
    wl3_ms_late_add *l;
    if (!f) return false;
    if (!r || !r->late.on) return f->list_settled;
    l = &r->late;
    if (f->listed) {
        l->on = false;
        return f->list_settled;
    }
    if (!f->list_settled) {
        l->quiet = 0;
        return false;
    }
    if ((int32_t)(f->frame - l->last_frame) > 0) {
        ++l->quiet;
        l->last_frame = f->frame;
    }
    if (l->quiet < WL3_MS_LATE_FRAMES) return false;
    l->on = false;
    return true;
}
const char *wl3_ms_ap_host_verdict_name(wl3_ms_ap_host_verdict v) {
    switch (v) {
    case WL3_MS_AP_WAIT: return "wait";
    case WL3_MS_AP_SEND: return "send";
    case WL3_MS_AP_DOWN: return "down";
    case WL3_MS_AP_LEFT: return "left the fight";
    case WL3_MS_AP_TIMEOUT: return "timeout";
    }
    return "?";
}
wl3_ms_ap_host_outcome wl3_ms_ap_host_step(wl3_ms_record *r, const wl3_ms_ap_host_facts *f, uint32_t character) {
    wl3_ms_ap_host_outcome o;
    memset(&o, 0, sizeof(o));
    if (!r || !f || !r->ap_due.armed) return o;
    if (!f->standing) o.verdict = WL3_MS_AP_DOWN;
    else if (!f->in_fight || f->zone != r->ap_due.zone) o.verdict = WL3_MS_AP_LEFT;
    else if (f->settled) o.verdict = WL3_MS_AP_SEND;
    else if (f->now_ms - r->ap_due.armed_ms >= WL3_MS_PENDING_MS) o.verdict = WL3_MS_AP_TIMEOUT;
    if (o.verdict == WL3_MS_AP_WAIT) return o;
    o.was = r->ap_due;
    r->ap_due.armed = false;
    if (o.verdict != WL3_MS_AP_SEND) return o;
    o.w.kind = WL3_MS_KIND_AP;
    o.w.zone_id = o.was.zone_id;
    o.w.phase = o.was.phase;
    o.w.character = character;
    o.w.count = f->count;
    o.w.ap = (int16_t)(f->ap < 0 ? 0 : f->ap > INT16_MAX ? INT16_MAX : f->ap);
    return o;
}
wl3_ms_ap_arrival wl3_ms_ap_on_arrival(wl3_ms_record *r, const wl3_ms_wire *w, uint64_t now_ms) {
    wl3_ms_ap_arrival o;
    memset(&o, 0, sizeof(o));
    if (!r || !w) return o;
    o.count_before = r->count;
    if (wl3_ms_peer_arrive(r->count, w->count) == WL3_MS_ARRIVE_REBASE) {
        o.rebased = true;
        r->count = w->count;
    }
    o.replaced = r->ap_held.held;
    o.was = r->ap_held.w;
    r->ap_held.held = true;
    r->ap_held.waited = false;
    r->ap_held.w = *w;
    r->ap_held.arrived_ms = now_ms;
    return o;
}
wl3_ms_ap_peer_outcome wl3_ms_ap_guest_step(wl3_ms_record *r, const wl3_ms_ap_peer_facts *f) {
    wl3_ms_ap_peer_outcome o;
    memset(&o, 0, sizeof(o));
    if (!r || !f || !r->ap_held.held) return o;
    if (!f->in_fight || f->zone_id != r->ap_held.w.zone_id) o.verdict = WL3_MS_AP_PEER_FIGHT;
    else if (f->count != r->ap_held.w.count) {
        o.verdict = WL3_MS_AP_PEER_COUNT;
        o.first_wait = !r->ap_held.waited;
        r->ap_held.waited = true;
    } else if (!f->settled) o.verdict = WL3_MS_AP_PEER_SETTLING;
    else o.verdict = WL3_MS_AP_PEER_APPLY;
    o.was = r->ap_held;
    if (o.verdict == WL3_MS_AP_PEER_APPLY) {
        r->ap_held.held = false;
        r->ap_taken_count = o.was.w.count;
    }
    return o;
}
wl3_ms_ap_due wl3_ms_ap_disarm(wl3_ms_record *r) {
    wl3_ms_ap_due was;
    memset(&was, 0, sizeof(was));
    if (!r) return was;
    was = r->ap_due;
    r->ap_due.armed = false;
    return was;
}
wl3_ms_ap_value wl3_ms_ap_drop_held(wl3_ms_record *r) {
    wl3_ms_ap_value was;
    memset(&was, 0, sizeof(was));
    if (!r) return was;
    was = r->ap_held;
    r->ap_held.held = false;
    return was;
}

/* ---- per-fight counts ---- */
static void stats_start(wl3_ms_stats *s, uint32_t zone_id, uint32_t phase) {
    memset(s, 0, sizeof(*s));
    s->zone_id = zone_id;
    s->phase = phase;
}
wl3_ms_stats *wl3_ms_stats_for(wl3_ms_stats_book *b, uint32_t zone_id, uint32_t phase, uint64_t now_ms, wl3_ms_stats *flushed, bool *late) {
    size_t i, free_slot = WL3_MS_FIGHTS, oldest = 0;
    wl3_ms_stats *s = NULL;
    if (flushed) memset(flushed, 0, sizeof(*flushed));
    if (late) *late = false;
    if (!b || !zone_id) return NULL;
    for (i = 0; i < WL3_MS_FIGHTS && !s; ++i) {
        if (b->fight[i].zone_id == zone_id) s = &b->fight[i];
        else if (!b->fight[i].zone_id) {
            if (free_slot == WL3_MS_FIGHTS) free_slot = i;
        } else if (!b->fight[oldest].zone_id || b->fight[i].last_ms < b->fight[oldest].last_ms)
            oldest = i;
    }
    if (!s) s = &b->fight[free_slot < WL3_MS_FIGHTS ? free_slot : oldest];
    if (s->zone_id == zone_id && phase < s->phase) {
        if (late) *late = true;
        return s;
    }
    if (s->zone_id != zone_id || s->phase != phase) {
        if (s->zone_id && flushed) *flushed = *s;
        stats_start(s, zone_id, phase);
    }
    s->last_ms = now_ms;
    return s;
}
bool wl3_ms_stats_quiet(const wl3_ms_stats *s, bool phase_runs, uint64_t now_ms) {
    return s && s->zone_id && !phase_runs && now_ms - s->last_ms >= WL3_MS_PENDING_MS;
}
bool wl3_ms_stats_host_events(const wl3_ms_stats *s) {
    unsigned armed = 0;
    if (!s) return false;
    for (int i = 0; i < WL3_MS_CLASSES; ++i) armed += s->armed[i];
    return armed || s->sent || s->superseded || s->host_dropped || s->send_failed || s->other_ai || s->late || s->ap_sent || s->ap_dropped;
}
unsigned wl3_ms_stats_outcomes(const wl3_ms_stats *s, unsigned still_held) {
    unsigned sum = still_held;
    for (int i = 0; i < WL3_MS_CAUSES; ++i) sum += s->newer[i];
    return sum + s->fired + s->ap_only + s->agreed + s->apply_failed + s->stale + s->warped + s->left + s->timeout + s->switched_off + s->replaced;
}
unsigned wl3_ms_stats_ap_outcomes(const wl3_ms_stats *s, unsigned still_held) {
    return still_held + s->ap_applied + s->ap_agreed + s->ap_failed + s->ap_replaced + s->ap_left + s->ap_switched_off;
}
