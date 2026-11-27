#include "shared_xp_logic.h"
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

bool wl3_sxp_settled(uint32_t frame, uint32_t first_grant, uint32_t last_grant) {
    return frame - last_grant >= WL3_SXP_QUIET_FRAMES || frame - first_grant >= WL3_SXP_CAP_FRAMES;
}

wl3_sxp_verdict wl3_sxp_decide(wl3_sxp_world now, unsigned grants, wl3_sxp_memory *last) {
    wl3_sxp_verdict v = {0u, false};
    bool entered = now.in_game && (!last->seen || !last->in_game);
    bool switched_on = now.in_game && !entered && now.option_on && !last->option_on;
    if (now.host && now.option_on) {
        if (!now.in_game)
            v.keep_grants = grants > 0;
        else {
            if (entered) v.triggers |= WL3_SXP_LOAD;
            if (switched_on) v.triggers |= WL3_SXP_TURNED_ON;
            if (grants) v.triggers |= WL3_SXP_GRANT;
        }
    }
    last->seen = true;
    last->in_game = now.in_game;
    last->option_on = now.option_on;
    return v;
}

const char *wl3_sxp_kind_label(wl3_sxp_kind kind) {
    switch (kind) {
    case WL3_SXP_TAKES_XP: return "takes XP";
    case WL3_SXP_KODIAK: return "the Kodiak";
    case WL3_SXP_NO_STATS: return "no Stats";
    case WL3_SXP_LEVEL_UNKNOWN: return "its next level's XP couldn't be read";
    }
    return "?";
}

static bool repeats_earlier(const wl3_sxp_pc *pcs, size_t i) {
    for (size_t j = 0; j < i; ++j)
        if (pcs[j].pc == pcs[i].pc) return true;
    return false;
}
static bool listed(const wl3_sxp_pc *pcs, size_t i) { return pcs[i].pc && !repeats_earlier(pcs, i); }
static bool taker(const wl3_sxp_pc *pcs, size_t i) { return listed(pcs, i) && pcs[i].kind == WL3_SXP_TAKES_XP; }

void wl3_sxp_plan_build(const wl3_sxp_pc *pcs, size_t n, size_t unread, wl3_sxp_plan *plan) {
    size_t i;
    int top;
    memset(plan, 0, sizeof(*plan));
    if (n > WL3_SXP_MAX) {
        unread += n - WL3_SXP_MAX;
        n = WL3_SXP_MAX;
    }
    plan->count = n;
    plan->unread = unread;
    for (i = 0; i < n; ++i) {
        if (!taker(pcs, i)) continue;
        ++plan->takers;
        if (!plan->has_highest || pcs[i].xp > pcs[plan->highest].xp) {
            plan->has_highest = true;
            plan->highest = i;
        }
    }
    if (!plan->has_highest) return;
    top = pcs[plan->highest].xp;
    for (i = 0; i < n; ++i) {
        wl3_sxp_raise *r;
        if (!taker(pcs, i) || pcs[i].xp >= top) continue;
        r = &plan->raise[plan->raise_count++];
        r->index = i;
        r->from = pcs[i].xp;
        r->to = top;
        r->levels_up = top >= pcs[i].next_level_xp;
    }
}

typedef struct { char *out; size_t capacity, length; } text;
static void add(text *t, const char *fmt, ...) {
    va_list ap;
    int n;
    if (t->length + 1 >= t->capacity) return;
    va_start(ap, fmt);
    n = _vsnprintf_s(t->out + t->length, t->capacity - t->length, _TRUNCATE, fmt, ap);
    va_end(ap);
    t->length = n < 0 ? t->capacity - 1 : t->length + (size_t)n;
}
static void who(text *t, const char *name, uint32_t net) { add(t, "%s net=%u", name && *name ? name : "?", net); }
static void cause_text(text *t, const wl3_sxp_cause *c) {
    const char *joint = "";
    if (c->triggers & WL3_SXP_LOAD) {
        add(t, "a load or area change");
        joint = " and ";
    }
    if (c->triggers & WL3_SXP_TURNED_ON) {
        add(t, "%sthe option was turned on", joint);
        joint = " and ";
    }
    if (c->triggers & WL3_SXP_GRANT) {
        if (c->grants > 1)
            add(t, "%s%u grants (the first: ", joint, c->grants);
        else
            add(t, "%sa grant (", joint);
        who(t, c->first_name, c->first_net);
        add(t, " +%d)", c->first_added);
    }
}
size_t wl3_sxp_line(unsigned sync, const wl3_sxp_cause *cause, const wl3_sxp_pc *pcs, const wl3_sxp_seen *seen,
                    const wl3_sxp_plan *plan, char *out, size_t capacity) {
    text t = {out, capacity, 0};
    size_t i, k;
    if (!out || !capacity) return 0;
    out[0] = 0;
    add(&t, "shared_xp: sync #%u after ", sync);
    cause_text(&t, cause);
    if (!plan->has_highest)
        add(&t, ": no character takes XP");
    else {
        add(&t, ": highest %d (", pcs[plan->highest].xp);
        who(&t, seen[plan->highest].name, seen[plan->highest].net);
        add(&t, "); raised %zu of %zu [", plan->raise_count, plan->takers);
        for (k = 0; k < plan->raise_count; ++k) {
            const wl3_sxp_raise *r = &plan->raise[k];
            const wl3_sxp_seen *s = &seen[r->index];
            add(&t, k ? ", " : "");
            who(&t, s->name, s->net);
            add(&t, " %d->%d", r->from, r->to);
            if (s->level_to != s->level_from) add(&t, " level %d->%d", s->level_from, s->level_to);
            if (s->xp_rpc_failed) add(&t, " (RpcXpUpdated FAILED: put back for the next sync)");
            if (s->level_up_failed) add(&t, " (LevelUp_Server FAILED)");
        }
        add(&t, "]");
    }
    for (i = k = 0; i < plan->count; ++i) {
        if (!listed(pcs, i) || pcs[i].kind == WL3_SXP_TAKES_XP) continue;
        add(&t, k++ ? ", " : "; skipped [");
        who(&t, seen[i].name, seen[i].net);
        add(&t, " (%s)", wl3_sxp_kind_label(pcs[i].kind));
    }
    if (k) add(&t, "]");
    if (plan->unread) add(&t, "; %zu more not looked at", plan->unread);
    return t.length;
}
