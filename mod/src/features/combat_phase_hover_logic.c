#include "combat_phase_hover_logic.h"
#include "ping_logic.h"
#include <string.h>

_Static_assert(WL3_HOVER_LEASE_MS > 2u * WL3_HOVER_HEARTBEAT_MS + 2u * WL3_HOVER_TICK_MAX_MS,
               "a still owner's copy outlives one lost heartbeat while the base send runs at least every WL3_HOVER_TICK_MAX_MS");

int wl3_hover_part_for(int shape) {
    switch (shape) {
    case WL3_HOVER_SHAPE_ONE: return WL3_HOVER_PART_ONE;
    case WL3_HOVER_SHAPE_FIVE: return WL3_HOVER_PART_FIVE;
    case WL3_HOVER_SHAPE_THREE:
    case WL3_HOVER_SHAPE_THREE_BY_FIVE: return WL3_HOVER_PART_KEEP;
    default: return WL3_HOVER_PART_NONE;
    }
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
bool wl3_hover_square_ok(const wl3_hover_square *s) {
    return s && s->zone_id && s->phase && wl3_phase_slot(s->owner) >= 0 && s->shape >= 0 && s->shape < WL3_HOVER_SHAPES &&
           wl3_ping_position_ok(s->pos);
}
bool wl3_hover_encode(unsigned char out[WL3_HOVER_WIRE_SIZE], unsigned kind, const wl3_hover_square *square) {
    if (!out || (kind != WL3_HOVER_KIND_REQUEST && kind != WL3_HOVER_KIND_SHOW) || !wl3_hover_square_ok(square)) return false;
    memset(out, 0, WL3_HOVER_WIRE_SIZE);
    out[0] = 'C';
    out[1] = 'H';
    out[2] = WL3_HOVER_WIRE_VERSION;
    out[3] = (unsigned char)kind;
    put32(out + 4, square->zone_id);
    put32(out + 8, square->phase);
    put32(out + 12, square->seq);
    out[16] = (unsigned char)wl3_phase_slot(square->owner);
    out[17] = (unsigned char)square->shape;
    out[18] = square->shown ? 1u : 0u;
    memcpy(out + 20, square->pos, sizeof(square->pos));
    return true;
}
bool wl3_hover_decode(const unsigned char *in, size_t length, unsigned kind, wl3_hover_square *square) {
    wl3_hover_square s;
    if (!in || !square || length != WL3_HOVER_WIRE_SIZE || in[0] != 'C' || in[1] != 'H' || in[2] != WL3_HOVER_WIRE_VERSION ||
        in[3] != kind || in[18] > 1u || in[19])
        return false;
    memset(&s, 0, sizeof(s));
    s.zone_id = get32(in + 4);
    s.phase = get32(in + 8);
    s.seq = get32(in + 12);
    s.owner = wl3_phase_slot_faction(in[16]);
    s.shape = in[17];
    s.shown = in[18] != 0;
    memcpy(s.pos, in + 20, sizeof(s.pos));
    if (!wl3_hover_square_ok(&s)) return false;
    *square = s;
    return true;
}

wl3_hover_route wl3_hover_route_for(const wl3_phase *view, int local) {
    if (!wl3_phase_member(view, local)) return WL3_HOVER_ROUTE_BASE;
    return wl3_phase_acting(view, local) ? WL3_HOVER_ROUTE_SEND : WL3_HOVER_ROUTE_DROP;
}

const char *wl3_hover_verdict_name(wl3_hover_verdict verdict) {
    switch (verdict) {
    case WL3_HOVER_ACCEPT: return "accept";
    case WL3_HOVER_NOT_PLAYER: return "not-a-player";
    case WL3_HOVER_FORGED: return "another-owner";
    case WL3_HOVER_OWN: return "own-square";
    case WL3_HOVER_NO_PHASE: return "no-phase";
    case WL3_HOVER_OTHER_PHASE: return "other-phase";
    case WL3_HOVER_NOT_ACTING: return "not-acting";
    case WL3_HOVER_STALE: return "stale";
    }
    return "?";
}
static wl3_hover_verdict judge_phase_and_seq(const wl3_hover_seen *seen, const wl3_phase *view, const wl3_hover_square *square) {
    int slot = wl3_phase_slot(square->owner);
    bool same = seen->zone_id[slot] == square->zone_id && seen->phase[slot] == square->phase;
    if (!wl3_phase_running(view)) return WL3_HOVER_NO_PHASE;
    if (view->id != square->phase) return WL3_HOVER_OTHER_PHASE;
    if (!wl3_phase_acting(view, square->owner)) return WL3_HOVER_NOT_ACTING;
    if (same && square->seq <= seen->seq[slot]) return WL3_HOVER_STALE;
    return WL3_HOVER_ACCEPT;
}
wl3_hover_verdict wl3_hover_host_judge(const wl3_hover_seen *seen, const wl3_phase *view, int sender, const wl3_hover_square *square) {
    if (wl3_phase_slot(sender) < 0) return WL3_HOVER_NOT_PLAYER;
    if (square->owner != sender) return WL3_HOVER_FORGED;
    return judge_phase_and_seq(seen, view, square);
}
wl3_hover_verdict wl3_hover_peer_judge(const wl3_hover_seen *seen, const wl3_phase *view, int local, const wl3_hover_square *square) {
    if (square->owner == local) return WL3_HOVER_OWN;
    return judge_phase_and_seq(seen, view, square);
}
void wl3_hover_record(wl3_hover_seen *seen, const wl3_hover_square *square) {
    int slot = wl3_phase_slot(square->owner);
    seen->zone_id[slot] = square->zone_id;
    seen->phase[slot] = square->phase;
    seen->seq[slot] = square->seq;
}
void wl3_hover_seen_forget(wl3_hover_seen *seen, uint32_t zone_id) {
    for (int slot = 0; slot < WL3_PHASE_SLOTS; ++slot)
        if (zone_id && seen->zone_id[slot] == zone_id) seen->zone_id[slot] = seen->phase[slot] = seen->seq[slot] = 0;
}

int wl3_hover_apply(wl3_hover_copies *copies, uintptr_t zone, const wl3_hover_square *square, uint64_t now) {
    int slot = wl3_phase_slot(square->owner), part = wl3_hover_part_for(square->shape);
    if (part == WL3_HOVER_PART_KEEP) {
        part = copies->has_look[slot] ? copies->look[slot] : WL3_HOVER_PART_NONE;
    } else if (square->shown && part != WL3_HOVER_PART_NONE) {
        copies->look[slot] = part;
        copies->has_look[slot] = true;
    }
    copies->zone[slot] = zone;
    copies->phase[slot] = square->phase;
    copies->shown_at[slot] = now;
    copies->shown[slot] = square->shown && part != WL3_HOVER_PART_NONE;
    return copies->shown[slot] ? part : WL3_HOVER_PART_NONE;
}
unsigned wl3_hover_view_hides(wl3_hover_copies *copies, uintptr_t zone, const wl3_phase *view) {
    unsigned hides = 0;
    for (int slot = 0; slot < WL3_PHASE_SLOTS; ++slot) {
        if (!copies->shown[slot] || !zone || copies->zone[slot] != zone) continue;
        if (wl3_phase_acting(view, wl3_phase_slot_faction(slot)) && view->id == copies->phase[slot]) continue;
        copies->shown[slot] = false;
        hides |= 1u << slot;
    }
    return hides;
}
unsigned wl3_hover_forget(wl3_hover_copies *copies, uintptr_t zone) {
    unsigned hides = 0;
    for (int slot = 0; slot < WL3_PHASE_SLOTS; ++slot) {
        if (!zone || copies->zone[slot] != zone) continue;
        if (copies->shown[slot]) hides |= 1u << slot;
        copies->shown[slot] = false;
    }
    return hides;
}
void wl3_hover_lost(wl3_hover_copies *copies, int slot) {
    if (slot < 0 || slot >= WL3_PHASE_SLOTS) return;
    copies->shown[slot] = false;
    copies->has_look[slot] = false;
}
unsigned wl3_hover_expired(wl3_hover_copies *copies, uint64_t now) {
    unsigned hides = 0;
    for (int slot = 0; slot < WL3_PHASE_SLOTS; ++slot)
        if (copies->shown[slot] && now - copies->shown_at[slot] > WL3_HOVER_LEASE_MS) {
            copies->shown[slot] = false;
            hides |= 1u << slot;
        }
    return hides;
}

void wl3_hover_sent(wl3_hover_sender *sender, const wl3_hover_square *square, uint64_t now) {
    sender->last = *square;
    sender->sent_at = now;
    sender->sent = true;
    sender->away = false;
}
void wl3_hover_withdraw(wl3_hover_sender *sender) {
    sender->last.shown = false;
    sender->away = false;
}
bool wl3_hover_heartbeat_due(const wl3_hover_sender *sender, const wl3_phase *view, uint32_t zone_id, int local, uint64_t now) {
    return sender->sent && sender->last.shown && sender->last.zone_id == zone_id && wl3_phase_running(view) &&
           view->id == sender->last.phase && wl3_hover_route_for(view, local) == WL3_HOVER_ROUTE_SEND &&
           now - sender->sent_at >= WL3_HOVER_HEARTBEAT_MS;
}
bool wl3_hover_left_behind(const wl3_hover_sender *sender, const wl3_phase *last_view, int local, wl3_hover_route route, uint32_t zone_id) {
    return sender->sent && sender->last.shown && wl3_phase_acting(last_view, local) && last_view->id == sender->last.phase &&
           !(route == WL3_HOVER_ROUTE_SEND && zone_id == sender->last.zone_id);
}
wl3_hover_action wl3_hover_pending_action(const wl3_hover_sender *sender, const wl3_phase *view, uint32_t zone_id, int local,
                                          const wl3_phase *last_view, bool shown) {
    wl3_hover_action action;
    action.route = wl3_hover_route_for(view, local);
    action.hide_left_behind = wl3_hover_left_behind(sender, last_view, local, action.route, zone_id);
    action.redirected = action.hide_left_behind && !shown;
    if (action.redirected) action.route = WL3_HOVER_ROUTE_DROP;
    return action;
}
void wl3_hover_track(wl3_hover_sender *sender, wl3_hover_route route, uint32_t zone_id, uint64_t now) {
    if (!sender->sent || !sender->last.shown || (route == WL3_HOVER_ROUTE_SEND && zone_id == sender->last.zone_id)) {
        sender->away = false;
        return;
    }
    if (!sender->away) {
        sender->away = true;
        sender->away_since = now;
    } else if (now - sender->away_since > WL3_HOVER_LEASE_MS) {
        wl3_hover_withdraw(sender);
    }
}
void wl3_hover_sender_forget(wl3_hover_sender *sender, uint32_t zone_id) {
    if (zone_id && sender->last.zone_id == zone_id) wl3_hover_withdraw(sender);
}
