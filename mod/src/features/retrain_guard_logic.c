#include "retrain_guard_api.h"
#include <stdarg.h>
#include <stdio.h>

wl3_rg_verdict wl3_rg_pc_verdict(wl3_rg_pc_facts f, wl3_rg_party party) {
    if (!f.present) return WL3_RG_EMPTY;
    if (!f.alive) return WL3_RG_DESTROYED;
    if (party == WL3_RG_PARTY_MISSING) return WL3_RG_NO_PARTY;
    if (!f.in_party) return WL3_RG_NOT_IN_PARTY;
    if (!f.has_stats) return WL3_RG_NO_STATS;
    return WL3_RG_KEEP;
}

wl3_rg_party wl3_rg_party_state(const wl3_rg_pc_facts *members, size_t count, bool listed) {
    size_t i;
    if (!listed) return WL3_RG_PARTY_MISSING;
    for (i = 0; i < count; ++i)
        if (wl3_rg_pc_verdict(members[i], WL3_RG_PARTY_OK) != WL3_RG_KEEP) return WL3_RG_PARTY_GAP;
    return WL3_RG_PARTY_OK;
}

wl3_rg_verdict wl3_rg_record_verdict(bool present, wl3_rg_party party) {
    if (!present) return WL3_RG_EMPTY;
    switch (party) {
    case WL3_RG_PARTY_MISSING: return WL3_RG_NO_PARTY;
    case WL3_RG_PARTY_GAP: return WL3_RG_PARTY_HAS_GAP;
    case WL3_RG_PARTY_OK: return WL3_RG_KEEP;
    }
    return WL3_RG_NO_PARTY;
}

const char *wl3_rg_verdict_text(wl3_rg_verdict v) {
    switch (v) {
    case WL3_RG_KEEP: return "kept";
    case WL3_RG_EMPTY: return "empty slot";
    case WL3_RG_DESTROYED: return "destroyed";
    case WL3_RG_NO_PARTY: return "no Game.pcs";
    case WL3_RG_NOT_IN_PARTY: return "not in Game.pcs";
    case WL3_RG_NO_STATS: return "no Stats";
    case WL3_RG_PARTY_HAS_GAP: return "Game.pcs holds a character that can't level up";
    }
    return "?";
}

static size_t add(char *out, size_t cap, size_t n, const char *fmt, ...) {
    va_list args;
    int written;
    if (n + 1 >= cap) return n;
    va_start(args, fmt);
    written = vsnprintf(out + n, cap - n, fmt, args);
    va_end(args);
    if (written < 0) {
        out[n] = 0;
        return n;
    }
    return n + (size_t)written < cap ? n + (size_t)written : cap - 1;
}

static size_t more(char *out, size_t cap, size_t n, size_t dropped) {
    if (dropped > WL3_RG_NAMED) n = add(out, cap, n, ", %zu more", dropped - WL3_RG_NAMED);
    return add(out, cap, n, ")");
}

size_t wl3_rg_format(char *out, size_t cap, const wl3_rg_line *l) {
    size_t n = 0, i;
    if (!out || !cap) return 0;
    out[0] = 0;
    n = add(out, cap, n, "dropped %zu of %zu retrained characters", l->pcs_dropped, l->pcs_total);
    if (l->pcs_dropped) {
        n = add(out, cap, n, " (");
        for (i = 0; i < l->pcs_dropped && i < WL3_RG_NAMED; ++i)
            n = add(out, cap, n, "%snetId=%u runtime=%d %s", i ? ", " : "", l->pcs[i].net, l->pcs[i].runtime, wl3_rg_verdict_text(l->pcs[i].why));
        n = more(out, cap, n, l->pcs_dropped);
    }
    n = add(out, cap, n, " and %zu of %zu retrained character records", l->records_dropped, l->records_total);
    if (l->records_dropped) {
        n = add(out, cap, n, " (");
        for (i = 0; i < l->records_dropped && i < WL3_RG_NAMED; ++i)
            n = add(out, cap, n, "%s\"%s\" %s", i ? ", " : "", l->records[i].name ? l->records[i].name : "", wl3_rg_verdict_text(l->records[i].why));
        n = more(out, cap, n, l->records_dropped);
    }
    n = add(out, cap, n, " before PartyMemberTrade.DoRetrainFX levels them up");
    if (l->unremoved) n = add(out, cap, n, "; %zu could not be removed (List.RemoveAt failed), so DoRetrainFX can still throw", l->unremoved);
    if (l->last) n = add(out, cap, n, "; later lines like this are dropped");
    return n;
}

size_t wl3_rg_format_clear(char *out, size_t cap, wl3_rg_occasion occasion, bool done, const wl3_rg_cleared *c, bool host) {
    static const wl3_rg_cleared none = {0, 0, 0};
    if (!out || !cap) return 0;
    out[0] = 0;
    if (!c) c = &none;
    switch (occasion) {
    case WL3_RG_ON_SAVE_LOAD:
        if (!done)
            return add(out, cap, 0, "a save is loading, but the retrain lists could not be cleared; DoRetrainFX still skips the characters the load "
                                    "destroys");
        return add(out, cap, 0,
                   "a save is loading: cleared the retrain lists on this %s (retrained characters=%zu, character records=%zu, PartyMemberTrade=%zu), "
                   "so no character from before the load gets the retrain fanfare",
                   host ? "host" : "guest", c->characters, c->records, c->trades);
    case WL3_RG_ON_SKIPPED_SCREEN:
        if (!done) return add(out, cap, 0, "the host was about to skip the squad screen after a load, but the retrain lists could not be cleared");
        if (!c->characters && !c->records) return 0;
        return add(out, cap, 0,
                   "the host skips the squad screen after a load: cleared the retrain lists its DoStartPartyTrade would have emptied (retrained "
                   "characters=%zu, character records=%zu, PartyMemberTrade=%zu)",
                   c->characters, c->records, c->trades);
    }
    return 0;
}
