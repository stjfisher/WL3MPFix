#include "combat_allyturn_logic.h"

wl3_allyturn_verdict wl3_allyturn_decide(const wl3_allyturn_fight *fight) {
    bool owner_standing = false, owner_down = false, party_standing = false;
    if (!fight->player_faction) return WL3_ALLYTURN_NOT_PLAYER;
    if (!fight->in_order) return WL3_ALLYTURN_LEFT_ORDER;
    if (!fight->player_present) return WL3_ALLYTURN_PLAYER_ABSENT;
    for (size_t i = 0; i < fight->pc_count; ++i) {
        const wl3_allyturn_mob *pc = fight->pcs + i;
        bool standing = pc->state == WL3_ALLYTURN_STANDING;
        if (standing && !pc->is_car) party_standing = true;
        if (pc->faction != fight->faction) continue;
        /* The faction's standing car counts as its own: that is a car turn (orchestrator-D-kodiak-A), never one to
         * end by itself. */
        if (standing) owner_standing = true;
        if (!pc->is_car && (pc->state == WL3_ALLYTURN_DOWNED || pc->state == WL3_ALLYTURN_INCAPACITATED)) owner_down = true;
    }
    if (owner_standing) return WL3_ALLYTURN_OWNER_STANDING;
    if (!wl3_allyturn_standing_allies(fight->npcs, fight->npc_count, fight->faction)) return WL3_ALLYTURN_NO_ALLY;
    if (!owner_down) return WL3_ALLYTURN_NONE_DOWN;
    if (!party_standing) return WL3_ALLYTURN_PARTY_DOWN;
    return WL3_ALLYTURN_KEEP;
}

const char *wl3_allyturn_verdict_name(wl3_allyturn_verdict verdict) {
    switch (verdict) {
    case WL3_ALLYTURN_NOT_PLAYER: return "not-player";
    case WL3_ALLYTURN_LEFT_ORDER: return "left-order";
    case WL3_ALLYTURN_PLAYER_ABSENT: return "player-absent";
    case WL3_ALLYTURN_OWNER_STANDING: return "owner-standing";
    case WL3_ALLYTURN_NO_ALLY: return "no-ally";
    case WL3_ALLYTURN_NONE_DOWN: return "none-down";
    case WL3_ALLYTURN_PARTY_DOWN: return "party-down";
    case WL3_ALLYTURN_KEEP: return "keep";
    }
    return "?";
}

size_t wl3_allyturn_standing_allies(const wl3_allyturn_mob *npcs, size_t count, int faction) {
    size_t standing = 0;
    for (size_t i = 0; i < count; ++i)
        if (npcs[i].faction == faction && npcs[i].state == WL3_ALLYTURN_STANDING) ++standing;
    return standing;
}

ptrdiff_t wl3_allyturn_first_ally(const wl3_allyturn_mob *npcs, size_t count, int faction) {
    for (size_t i = 0; i < count; ++i)
        if (npcs[i].faction == faction && npcs[i].state == WL3_ALLYTURN_STANDING) return (ptrdiff_t)i;
    return -1;
}

bool wl3_allyturn_needs_stand_in(bool ally_turn, bool current_present, int current_faction, int turn_faction) {
    return ally_turn && (!current_present || current_faction != turn_faction);
}

wl3_allyturn_end_verdict wl3_allyturn_judge_end_command(int requester, int current, bool turn_ended) {
    if (requester != current) return WL3_ALLYTURN_END_NOT_CURRENT;
    return turn_ended ? WL3_ALLYTURN_END_TURN_ENDED : WL3_ALLYTURN_END_ACCEPT;
}

const char *wl3_allyturn_end_verdict_name(wl3_allyturn_end_verdict verdict) {
    switch (verdict) {
    case WL3_ALLYTURN_END_ACCEPT: return "accept";
    case WL3_ALLYTURN_END_NOT_CURRENT: return "not-current";
    case WL3_ALLYTURN_END_TURN_ENDED: return "turn-ended";
    }
    return "?";
}

void wl3_allyturn_book_start(wl3_allyturn_book *book, uintptr_t zone, int faction, int round, unsigned allies) {
    unsigned slot = WL3_ALLYTURN_ZONES;
    for (unsigned i = 0; i < WL3_ALLYTURN_ZONES && slot == WL3_ALLYTURN_ZONES; ++i)
        if (book->entry[i].zone == zone) slot = i;
    for (unsigned i = 0; i < WL3_ALLYTURN_ZONES && slot == WL3_ALLYTURN_ZONES; ++i)
        if (!book->entry[i].zone) slot = i;
    if (slot == WL3_ALLYTURN_ZONES) slot = book->next++ % WL3_ALLYTURN_ZONES;
    book->entry[slot] = (wl3_allyturn_entry){zone, faction, round, allies};
}

const wl3_allyturn_entry *wl3_allyturn_book_find(const wl3_allyturn_book *book, uintptr_t zone, int faction, int round) {
    for (unsigned i = 0; i < WL3_ALLYTURN_ZONES; ++i) {
        const wl3_allyturn_entry *e = book->entry + i;
        if (zone && e->zone == zone) return e->faction == faction && e->round == round ? e : NULL;
    }
    return NULL;
}

void wl3_allyturn_book_end(wl3_allyturn_book *book, uintptr_t zone) {
    for (unsigned i = 0; i < WL3_ALLYTURN_ZONES; ++i)
        if (zone && book->entry[i].zone == zone) book->entry[i] = (wl3_allyturn_entry){0, 0, 0, 0};
}
