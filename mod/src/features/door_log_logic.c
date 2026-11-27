#include "door_log_logic.h"
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

wl3_dl_path wl3_dl_path_of(uint32_t return_rva) {
    switch (return_rva) {
    case WL3_DL_RET_TOGGLE: return WL3_DL_BY_TOGGLE;
    case WL3_DL_RET_ACTIVATE: return WL3_DL_BY_ACTIVATE;
    case WL3_DL_RET_DEACTIVATE: return WL3_DL_BY_DEACTIVATE;
    case WL3_DL_RET_UNLOCK: return WL3_DL_BY_UNLOCK;
    case WL3_DL_RET_PUBLISH: return WL3_DL_BY_PUBLISH;
    default: return WL3_DL_BY_OTHER;
    }
}

uint64_t wl3_dl_key(const char *unique_id) {
    uint64_t h = 1469598103934665603ull;
    if (!unique_id || !*unique_id) return WL3_DL_NO_KEY;
    if (!strcmp(unique_id, WL3_DL_EMPTY_GUID) || strnlen(unique_id, WL3_DL_ID_SIZE) >= WL3_DL_ID_SIZE - 1u) return WL3_DL_NO_KEY;
    for (const unsigned char *p = (const unsigned char *)unique_id; *p; ++p) h = (h ^ *p) * 1099511628211ull;
    return h == WL3_DL_NO_KEY ? 1u : h;
}

static wl3_dl_door *entry_for(wl3_dl_book *book, uint64_t key, bool *found) {
    wl3_dl_door *oldest = &book->door[0];
    for (size_t i = 0; i < WL3_DL_DOORS; ++i) {
        wl3_dl_door *d = &book->door[i];
        if (d->used && d->key == key) {
            *found = true;
            return d;
        }
        if (!d->used) {
            if (oldest->used) oldest = d;
        } else if (oldest->used && d->touched < oldest->touched) {
            oldest = d;
        }
    }
    *found = false;
    memset(oldest, 0, sizeof(*oldest));
    oldest->key = key;
    oldest->used = true;
    return oldest;
}

void wl3_dl_scene_start(wl3_dl_book *book, uint64_t key, bool open) {
    bool found;
    wl3_dl_door *d;
    if (key == WL3_DL_NO_KEY) return;
    d = entry_for(book, key, &found);
    d->open = open;
    d->changes = 0;
    d->touched = ++book->clock;
}

wl3_dl_step wl3_dl_observe(wl3_dl_book *book, uint64_t key, bool open, wl3_dl_earlier earlier) {
    wl3_dl_step s = {0};
    bool found = false;
    wl3_dl_door *d = key == WL3_DL_NO_KEY ? NULL : entry_for(book, key, &found);
    switch (earlier) {
    case WL3_DL_EARLIER_CLOSED:
    case WL3_DL_EARLIER_OPEN:
        s.known = true;
        s.was_open = earlier == WL3_DL_EARLIER_OPEN;
        break;
    case WL3_DL_EARLIER_FROM_BOOK:
        s.known = found;
        s.was_open = found && d->open;
        break;
    }
    s.changed = s.known && s.was_open != open;
    if (!d) return s;
    if (s.changed) ++d->changes;
    d->open = open;
    d->touched = ++book->clock;
    s.counted = true;
    s.changes = d->changes;
    return s;
}

bool wl3_dl_change_wants_line(wl3_dl_book *book, uint64_t key, bool open, wl3_dl_path path, wl3_dl_step *step) {
    *step = wl3_dl_observe(book, key, open,
                           path != WL3_DL_BY_TOGGLE ? WL3_DL_EARLIER_FROM_BOOK : open ? WL3_DL_EARLIER_CLOSED : WL3_DL_EARLIER_OPEN);
    return step->changed || !step->known;
}

wl3_dl_outcome wl3_dl_outcome_of(bool ok, bool before_open, bool after_open, bool moved) {
    if (before_open != after_open) return ok ? WL3_DL_APPLIED : WL3_DL_REFUSED_BUT_APPLIED;
    if (!ok) return WL3_DL_REFUSED;
    return moved ? WL3_DL_CHANGED_BACK : WL3_DL_NOT_APPLIED;
}

const char *wl3_dl_refusal(const wl3_dl_door_facts *f) {
    if (!f->has_mob) {
        if (f->destroyed) return "the door is destroyed";
        if (!f->object_active) return "the door's object is inactive";
        return NULL;
    }
    if (f->open) return "the door is open";
    if (f->destroyed) return "the door is destroyed";
    if (f->held) return "another interaction holds the door";
    if (!f->object_active) return "the door's object is inactive";
    if (f->done) return "an interaction with the door is finishing";
    return NULL;
}

static size_t add(char *out, size_t size, size_t at, const char *fmt, ...) {
    va_list a;
    int n;
    if (at >= size) return at;
    va_start(a, fmt);
    n = vsnprintf(out + at, size - at, fmt, a);
    va_end(a);
    if (n < 0) return at;
    return (size_t)n >= size - at ? size - 1 : at + (size_t)n;
}
static size_t add_door(char *out, size_t size, size_t at, const wl3_dl_where *w) {
    at = add(out, size, at, "door_log: door %s", w->id && *w->id ? w->id : "(no id)");
    if (w->has_at) at = add(out, size, at, " at (%.2f,%.2f,%.2f)", (double)w->at[0], (double)w->at[1], (double)w->at[2]);
    return at;
}
static size_t add_who(char *out, size_t size, size_t at, const wl3_dl_who *who) {
    if (!who->present) return add(out, size, at, "no character (a trigger or an instant interaction)");
    return add(out, size, at, "%s (net=%u faction=%d)", who->name && *who->name ? who->name : "(no name)", who->net, who->faction);
}
static const char *state(bool open) { return open ? "open" : "closed"; }
static size_t add_change(char *out, size_t size, size_t at, bool was_open, bool open, const wl3_dl_step *step) {
    at = add(out, size, at, " %s -> %s", state(was_open), state(open));
    if (step->counted) return add(out, size, at, ", change %u since its scene start", step->changes);
    return add(out, size, at, ", uncounted (no UniqueId)");
}
static size_t add_guests(char *out, size_t size, size_t at, const wl3_dl_guests *g) {
    if (!g || !g->readable) return add(out, size, at, "guest connections not readable");
    if (!g->count) return add(out, size, at, "guest connections now: none");
    at = add(out, size, at, "guest connections now:");
    for (size_t k = 0; k < g->count; ++k) at = add(out, size, at, "%s %d (faction %d)", k ? "," : "", g->id[k], g->faction[k]);
    return g->more ? add(out, size, at, ", more") : at;
}

size_t wl3_dl_format_interaction(char *out, size_t size, const wl3_dl_interaction *i) {
    size_t at;
    if (!size) return 0;
    out[0] = 0;
    at = add_door(out, size, 0, &i->door);
    switch (i->outcome) {
    case WL3_DL_APPLIED:
    case WL3_DL_REFUSED_BUT_APPLIED: at = add_change(out, size, at, i->before_open, i->after_open, &i->step); break;
    case WL3_DL_CHANGED_BACK:
    case WL3_DL_NOT_APPLIED:
    case WL3_DL_REFUSED: at = add(out, size, at, " stays %s", state(i->after_open)); break;
    }
    at = add(out, size, at, ": interaction uid=%llu type=%d by ", (unsigned long long)i->uid, i->type);
    at = add_who(out, size, at, &i->by);
    switch (i->outcome) {
    case WL3_DL_APPLIED: at = add(out, size, at, ", accepted"); break;
    case WL3_DL_REFUSED_BUT_APPLIED: at = add(out, size, at, ", refused but applied"); break;
    case WL3_DL_CHANGED_BACK: at = add(out, size, at, ", accepted, applied and changed back here"); break;
    case WL3_DL_NOT_APPLIED: at = add(out, size, at, ", accepted but not applied here"); break;
    case WL3_DL_REFUSED:
        at = add(out, size, at, ", refused (here: %s", i->refusal ? i->refusal : "every refusal test passes");
        if (i->holder && *i->holder) at = add(out, size, at, ", held by %s", i->holder);
        at = add(out, size, at, ")");
        break;
    }
    if (i->host) {
        at = add(out, size, at, "; the host's answer, ");
        at = add_guests(out, size, at, i->guests);
    } else {
        at = add(out, size, at, "; the host's answer as received here");
    }
    return add(out, size, at, " local=%d", i->local);
}

size_t wl3_dl_format_thrown(char *out, size_t size, const wl3_dl_thrown *t) {
    size_t at;
    if (!size) return 0;
    out[0] = 0;
    at = add_door(out, size, 0, &t->door);
    if (t->before_open != t->now_open)
        at = add_change(out, size, at, t->before_open, t->now_open, &t->step);
    else
        at = add(out, size, at, " stays %s", state(t->now_open));
    return add(out, size, at, ": interaction uid=%llu threw while applying it here local=%d", (unsigned long long)t->uid, t->local);
}

static size_t add_path(char *out, size_t size, size_t at, wl3_dl_path path, bool destroyed, uint32_t caller) {
    switch (path) {
    case WL3_DL_BY_TOGGLE: return add(out, size, at, "InteractableToggle.OnClientExecuteToggleInteraction");
    case WL3_DL_BY_ACTIVATE: return add(out, size, at, "InteractableToggle.OnClientActivate%s", destroyed ? ", destroyed=1" : "");
    case WL3_DL_BY_DEACTIVATE: return add(out, size, at, "InteractableToggle.OnClientDeactivate");
    case WL3_DL_BY_UNLOCK: return add(out, size, at, "InteractableToggle.OnClientUnlock");
    case WL3_DL_BY_PUBLISH: return add(out, size, at, "InteractableToggle.PublishToggleEvent");
    case WL3_DL_BY_OTHER: break;
    }
    return add(out, size, at, "a call returning to 0x%X", caller);
}

size_t wl3_dl_format_change(char *out, size_t size, const wl3_dl_change *c) {
    size_t at;
    if (!size) return 0;
    out[0] = 0;
    at = add_door(out, size, 0, &c->door);
    if (c->step.known)
        at = add_change(out, size, at, c->step.was_open, c->open, &c->step);
    else
        at = add(out, size, at, " now %s (no earlier state on this PC)", state(c->open));
    at = add(out, size, at, ": ");
    at = add_path(out, size, at, c->path, c->destroyed, c->caller);
    at = add(out, size, at, ", no interaction");
    if (c->host) {
        at = add(out, size, at, "; on the host, ");
        at = add_guests(out, size, at, c->guests);
    }
    return add(out, size, at, " local=%d", c->local);
}

size_t wl3_dl_format_scene_start(char *out, size_t size, const wl3_dl_where *door, int local) {
    size_t at;
    if (!size) return 0;
    out[0] = 0;
    at = add_door(out, size, 0, door);
    return add(out, size, at, " is open at its scene start local=%d", local);
}

size_t wl3_dl_format_request(char *out, size_t size, const wl3_dl_request *r) {
    size_t at;
    if (!size) return 0;
    out[0] = 0;
    at = add_door(out, size, 0, &r->door);
    at = add(out, size, at, " request: ");
    at = add_who(out, size, at, &r->by);
    at = add(out, size, at, " clicked it (type=%d), here %s; %s", r->type, state(r->open),
             !r->runs_now ? "held or refused by combat_queue, whose lines say which" : r->host ? "the host's own, runs now" : "sent to the host");
    return add(out, size, at, " local=%d", r->local);
}

size_t wl3_dl_format_receipt(char *out, size_t size, const wl3_dl_receipt *r) {
    size_t at;
    if (!size) return 0;
    out[0] = 0;
    at = add_door(out, size, 0, &r->door);
    at = add(out, size, at, " request received from faction %d: ", r->sender);
    at = add_who(out, size, at, &r->by);
    at = add(out, size, at, ", here %s; %s", state(r->open),
             r->runs_now ? "the host runs it now" : "held or refused by combat_queue, whose lines say which");
    return add(out, size, at, " local=%d", r->local);
}
