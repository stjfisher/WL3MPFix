#include "refill_return_fix_logic.h"
#include "consumable_log_logic.h"
#include <stdio.h>
#include <string.h>

bool wl3_rrf_marks_use(bool in_fight, int slot, int count) { return in_fight && wl3_csl_usable_slot(slot) && count == 1; }

bool wl3_rrf_any(const wl3_rrf_marks *marks) {
    if (!marks) return false;
    for (unsigned i = 0; i < WL3_RRF_MARKS; ++i)
        if (marks->slot[i].state != WL3_RRF_FREE) return true;
    return false;
}
wl3_rrf_mark *wl3_rrf_claim(wl3_rrf_marks *marks) {
    wl3_rrf_mark *oldest;
    if (!marks) return NULL;
    oldest = &marks->slot[0];
    for (unsigned i = 0; i < WL3_RRF_MARKS; ++i) {
        if (marks->slot[i].state == WL3_RRF_FREE) return &marks->slot[i];
        if (marks->slot[i].since_ms < oldest->since_ms) oldest = &marks->slot[i];
    }
    return oldest;
}
typedef enum { BY_PENDING_SLOT, BY_PENDING_ITEM, BY_RESULT } mark_key;
static wl3_rrf_mark *find(wl3_rrf_marks *marks, mark_key key, const void *value, int slot) {
    if (!marks || !value) return NULL;
    for (unsigned i = 0; i < WL3_RRF_MARKS; ++i) {
        wl3_rrf_mark *m = &marks->slot[i];
        if (m->state == WL3_RRF_FREE) continue;
        switch (key) {
        case BY_PENDING_SLOT:
            if (m->state == WL3_RRF_PENDING && m->user == value && m->slot == slot) return m;
            break;
        case BY_PENDING_ITEM:
            if (m->state == WL3_RRF_PENDING && m->item == value) return m;
            break;
        case BY_RESULT:
            if (m->result == value) return m;
            break;
        }
    }
    return NULL;
}
wl3_rrf_mark *wl3_rrf_pending_of_slot(wl3_rrf_marks *marks, const void *user, int slot) {
    return find(marks, BY_PENDING_SLOT, user, slot);
}
wl3_rrf_mark *wl3_rrf_pending_item(wl3_rrf_marks *marks, const void *item) { return find(marks, BY_PENDING_ITEM, item, 0); }
wl3_rrf_mark *wl3_rrf_by_result(wl3_rrf_marks *marks, const void *result) { return find(marks, BY_RESULT, result, 0); }
wl3_rrf_mark *wl3_rrf_by_use(wl3_rrf_marks *marks, const void *result, bool (*action_built)(const void *action, const void *result)) {
    wl3_rrf_mark *m = wl3_rrf_by_result(marks, result);
    if (m || !marks || !result || !action_built) return m;
    for (unsigned i = 0; i < WL3_RRF_MARKS; ++i) {
        m = &marks->slot[i];
        if (m->state != WL3_RRF_FREE && m->kind == WL3_RRF_COMMAND && m->action && action_built(m->action, result)) return m;
    }
    return NULL;
}

wl3_rrf_age wl3_rrf_age_of(wl3_rrf_state state, uint64_t age_ms, bool user_alive, bool in_fight) {
    switch (state) {
    case WL3_RRF_FREE: return WL3_RRF_KEEP;
    case WL3_RRF_PENDING:
        if (!user_alive) return WL3_RRF_DROP_GONE;
        if (!in_fight) return WL3_RRF_DROP_FIGHT_OVER;
        break;
    case WL3_RRF_SPENT:
        if (!user_alive) return WL3_RRF_DROP_GONE;
        break;
    }
    return age_ms > WL3_RRF_BOUND_MS ? WL3_RRF_DROP_BOUND : WL3_RRF_KEEP;
}

static const uint32_t remove_rpc_returns[] = {0xCC9F74u, 0xCD1E64u};
bool wl3_rrf_from_remove_rpc(uint32_t return_rva) {
    for (size_t i = 0; i < sizeof(remove_rpc_returns) / sizeof(remove_rpc_returns[0]); ++i)
        if (remove_rpc_returns[i] == return_rva) return true;
    return false;
}
wl3_rrf_remove wl3_rrf_on_remove(bool from_remove_rpc, int count) {
    if (!from_remove_rpc) return WL3_RRF_REMOVE_PASS;
    return count > 0 ? WL3_RRF_REMOVE_SPEND : WL3_RRF_REMOVE_CLEAR;
}
wl3_rrf_use wl3_rrf_on_use(wl3_rrf_state state) {
    switch (state) {
    case WL3_RRF_FREE:
    case WL3_RRF_PENDING: return WL3_RRF_USE_RUN_AND_CLEAR;
    case WL3_RRF_SPENT: return WL3_RRF_USE_SKIP_AND_CLEAR;
    }
    return WL3_RRF_USE_RUN_AND_CLEAR;
}

wl3_log_cap_verdict wl3_rrf_admit(unsigned written[WL3_RRF_LINE_KINDS], wl3_rrf_line_kind kind) {
    wl3_log_cap_verdict verdict;
    if (!written || kind >= WL3_RRF_LINE_KINDS) return WL3_LOG_CAP_DROP;
    verdict = wl3_log_cap_admit(written[kind], WL3_RRF_LINE_LIMIT);
    if (verdict != WL3_LOG_CAP_DROP) ++written[kind];
    return verdict;
}

typedef struct {
    char text[16];
} number;
static number num(int value) {
    number n;
    if (value < 0)
        snprintf(n.text, sizeof(n.text), "-");
    else
        snprintf(n.text, sizeof(n.text), "%d", value);
    return n;
}
static const char *text(const char *s) { return s && *s ? s : "?"; }
static const char *tail(wl3_rrf_line_kind kind, bool last) {
    static const char *const words[WL3_RRF_LINE_KINDS] = {"; later spent lines aren't logged", "; later skipped lines aren't logged",
                                                          "; later unspent lines aren't logged"};
    return last ? words[kind] : "";
}
static size_t clipped(int n, size_t cap) { return n < 0 ? 0 : (size_t)n < cap ? (size_t)n : cap ? cap - 1 : 0; }
static const char *caller_text(const wl3_rrf_remove_line *l, char buf[16]) {
    if (l->caller) return l->caller;
    snprintf(buf, 16, "0x%X", l->return_rva);
    return buf;
}

static const char *use_of_item(wl3_rrf_kind kind) {
    return kind == WL3_RRF_COMMAND ? "use of its item" : "landing of its thrown item";
}
size_t wl3_rrf_format_spent(char *out, size_t cap, const wl3_rrf_remove_line *l, unsigned n, bool last) {
    char rva[16];
    if (!out || !cap || !l) return 0;
    return clipped(snprintf(out, cap,
                            "refill_return_fix: %s slot %d's remove (%s) came before this peer's %s (uid %s): spent it here, count "
                            "%s->%s, as on the host%s n=%u%s",
                            text(l->peer), l->slot, caller_text(l, rva), use_of_item(l->kind), text(l->uid), num(l->count_before).text,
                            num(l->count_after).text, l->no_use ? ", and this peer queued no use of it" : "", n,
                            tail(WL3_RRF_LINE_SPENT, last)),
                   cap);
}
size_t wl3_rrf_format_unspent(char *out, size_t cap, const wl3_rrf_remove_line *l, unsigned n, bool last) {
    char rva[16];
    if (!out || !cap || !l) return 0;
    return clipped(snprintf(out, cap,
                            "refill_return_fix: %s slot %d's remove (%s) came before this peer's %s (uid %s), but its count didn't "
                            "drop (count %s->%s): it goes back as in the base game n=%u%s",
                            text(l->peer), l->slot, caller_text(l, rva), use_of_item(l->kind), text(l->uid), num(l->count_before).text,
                            num(l->count_after).text, n, tail(WL3_RRF_LINE_UNSPENT, last)),
                   cap);
}
size_t wl3_rrf_format_skipped(char *out, size_t cap, const wl3_rrf_skip_line *l, unsigned n, bool last) {
    if (!out || !cap || !l) return 0;
    return clipped(snprintf(out, cap,
                            "refill_return_fix: %s skipped the late use-complete of slot %d's %s (uid %s) on uid %s (count %s), "
                            "which the remove had spent here n=%u%s",
                            text(l->peer), l->slot, l->kind == WL3_RRF_COMMAND ? "use" : "throw", text(l->uid), text(l->reached_uid),
                            num(l->count).text, n, tail(WL3_RRF_LINE_SKIPPED, last)),
                   cap);
}
size_t wl3_rrf_format_dropped(char *out, size_t cap, const char *peer, const wl3_rrf_mark *m, wl3_rrf_age why) {
    char reason[48] = "";
    const char *who;
    if (!out || !cap || !m) return 0;
    who = m->kind == WL3_RRF_COMMAND ? "user" : "thrower";
    switch (why) {
    case WL3_RRF_KEEP: return 0;
    case WL3_RRF_DROP_GONE: snprintf(reason, sizeof(reason), "the %s is gone", who); break;
    case WL3_RRF_DROP_FIGHT_OVER: snprintf(reason, sizeof(reason), "the %s's fight is over", who); break;
    case WL3_RRF_DROP_BOUND: snprintf(reason, sizeof(reason), "older than %u ms", WL3_RRF_BOUND_MS); break;
    }
    return clipped(snprintf(out, cap, "refill_return_fix: %s dropped slot %d's mark (uid %s, %s): %s", text(peer), m->slot, text(m->uid),
                            m->state == WL3_RRF_SPENT     ? "spent, before its late use-complete"
                            : m->kind == WL3_RRF_COMMAND ? "before its use or remove"
                                                         : "before its landing or remove",
                            reason),
                   cap);
}
