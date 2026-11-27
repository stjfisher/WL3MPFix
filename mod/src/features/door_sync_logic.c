#include "door_sync_logic.h"
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

static void put16(unsigned char *p, uint16_t v) {
    p[0] = (unsigned char)v;
    p[1] = (unsigned char)(v >> 8);
}
static void put32(unsigned char *p, uint32_t v) {
    for (int i = 0; i < 4; ++i) p[i] = (unsigned char)(v >> (8 * i));
}
static void put64(unsigned char *p, uint64_t v) {
    for (int i = 0; i < 8; ++i) p[i] = (unsigned char)(v >> (8 * i));
}
static uint16_t get16(const unsigned char *p) { return (uint16_t)(p[0] | p[1] << 8); }
static uint32_t get32(const unsigned char *p) {
    uint32_t v = 0;
    for (int i = 3; i >= 0; --i) v = v << 8 | p[i];
    return v;
}
static uint64_t get64(const unsigned char *p) {
    uint64_t v = 0;
    for (int i = 7; i >= 0; --i) v = v << 8 | p[i];
    return v;
}

size_t wl3_ds_encode(unsigned char out[WL3_DS_FRAME_MAX], const wl3_ds_message *m) {
    size_t n = strnlen(m->id, sizeof(m->id));
    if (wl3_dl_key(m->id) == WL3_DL_NO_KEY || n > WL3_DS_ID_MAX) return 0;
    out[0] = 'D';
    out[1] = 'S';
    out[2] = WL3_DS_VERSION;
    out[3] = (unsigned char)m->state.kind;
    out[4] = m->state.open ? 1u : 0u;
    out[5] = 0;
    put16(out + 6, (uint16_t)n);
    put64(out + 8, m->state.uid);
    put32(out + 16, m->seq);
    memcpy(out + WL3_DS_HEADER, m->id, n);
    return WL3_DS_HEADER + n;
}

wl3_ds_frame wl3_ds_decode(const unsigned char *p, size_t n, wl3_ds_message *m) {
    size_t id_len;
    memset(m, 0, sizeof(*m));
    if (n > WL3_DS_FRAME_MAX) return WL3_DS_FRAME_LENGTH;
    if (!p || n < WL3_DS_HEADER) return WL3_DS_FRAME_SHORT;
    if (p[0] != 'D' || p[1] != 'S') return WL3_DS_FRAME_MAGIC;
    if (p[2] != WL3_DS_VERSION) return WL3_DS_FRAME_VERSION;
    if (p[3] < WL3_DS_ACCEPTED || p[3] > WL3_DS_CHANGED) return WL3_DS_FRAME_KIND;
    if (p[4] > 1) return WL3_DS_FRAME_OPEN;
    if (p[5]) return WL3_DS_FRAME_PAD;
    id_len = get16(p + 6);
    if (!id_len || id_len > WL3_DS_ID_MAX) return WL3_DS_FRAME_ID_LENGTH;
    if (n != WL3_DS_HEADER + id_len) return WL3_DS_FRAME_LENGTH;
    if (memchr(p + WL3_DS_HEADER, 0, id_len)) return WL3_DS_FRAME_ID;
    memcpy(m->id, p + WL3_DS_HEADER, id_len);
    m->key = wl3_dl_key(m->id);
    if (m->key == WL3_DL_NO_KEY) {
        memset(m, 0, sizeof(*m));
        return WL3_DS_FRAME_ID;
    }
    m->state.kind = (wl3_ds_kind)p[3];
    m->state.open = p[4] != 0;
    m->state.uid = get64(p + 8);
    m->seq = get32(p + 16);
    return WL3_DS_FRAME_OK;
}

const char *wl3_ds_frame_name(wl3_ds_frame f) {
    switch (f) {
    case WL3_DS_FRAME_OK: return "valid";
    case WL3_DS_FRAME_SHORT: return "shorter than its header";
    case WL3_DS_FRAME_MAGIC: return "not 'DS'";
    case WL3_DS_FRAME_VERSION: return "another version";
    case WL3_DS_FRAME_KIND: return "an unknown kind";
    case WL3_DS_FRAME_OPEN: return "an open byte other than 0 or 1";
    case WL3_DS_FRAME_PAD: return "a nonzero pad byte";
    case WL3_DS_FRAME_ID_LENGTH: return "an id length out of range";
    case WL3_DS_FRAME_LENGTH: return "a length other than its header and id";
    case WL3_DS_FRAME_ID: return "an id no door can have";
    }
    return "?";
}

bool wl3_ds_newer(uint32_t a, uint32_t b) { return (int32_t)(a - b) > 0; }

static void *slot_for(void *table, size_t count, size_t stride, uint64_t key, uint32_t *clock) {
    unsigned char *base = table;
    wl3_ds_slot *pick = (wl3_ds_slot *)base;
    for (size_t i = 0; i < count; ++i) {
        wl3_ds_slot *s = (wl3_ds_slot *)(base + i * stride);
        if (s->used && s->key == key) {
            s->touched = ++*clock;
            return s;
        }
        if (pick->used && (!s->used || s->touched < pick->touched)) pick = s;
    }
    memset(pick, 0, stride);
    pick->key = key;
    pick->used = true;
    pick->touched = ++*clock;
    return pick;
}
static const void *slot_find(const void *table, size_t count, size_t stride, uint64_t key) {
    const unsigned char *base = table;
    for (size_t i = 0; i < count; ++i) {
        const wl3_ds_slot *s = (const wl3_ds_slot *)(base + i * stride);
        if (s->used && s->key == key) return s;
    }
    return NULL;
}

void wl3_ds_host_answered(wl3_ds_host *h, uint64_t key, uint64_t uid) {
    wl3_ds_host_door *d;
    if (key == WL3_DL_NO_KEY) return;
    d = slot_for(h->door, WL3_DS_HOST_DOORS, sizeof(h->door[0]), key, &h->clock);
    d->uid = uid;
}
uint64_t wl3_ds_host_last_uid(const wl3_ds_host *h, uint64_t key) {
    const wl3_ds_host_door *d = slot_find(h->door, WL3_DS_HOST_DOORS, sizeof(h->door[0]), key);
    return d ? d->uid : 0;
}
uint32_t wl3_ds_host_take_seq(wl3_ds_host *h) { return ++h->seq; }

static wl3_ds_guest_door *guest_entry(wl3_ds_guest *g, uint64_t key) {
    return slot_for(g->door, WL3_DS_GUEST_DOORS, sizeof(g->door[0]), key, &g->clock);
}
static bool recent(uint64_t since, uint64_t now_ms) { return now_ms >= since && now_ms - since <= WL3_DS_RECENT_MS; }

wl3_ds_receipt wl3_ds_receive(wl3_ds_guest *g, const wl3_ds_message *m, uint64_t now_ms) {
    wl3_ds_guest_door *d = guest_entry(g, m->key);
    if (d->has_seq && !wl3_ds_newer(m->seq, d->seq)) return WL3_DS_STALE;
    d->has_seq = true;
    d->seq = m->seq;
    if (d->has_answer && recent(d->answer_ms, now_ms) && d->answer_uid > m->state.uid) return WL3_DS_SUPERSEDED;
    d->has_message = true;
    d->message = m->state;
    return WL3_DS_KEPT;
}

static uintptr_t left_by(const wl3_ds_guest_door *d, const void *door) {
    for (unsigned i = 0; i < WL3_DS_SAME_ID; ++i)
        if (d->left[i].door == door) return d->left[i].delay;
    return 0;
}
static void leave(wl3_ds_guest_door *d, const void *door, uintptr_t delay) {
    unsigned i;
    for (i = 0; i < WL3_DS_SAME_ID; ++i)
        if (d->left[i].door == door) break;
    if (i == WL3_DS_SAME_ID) {
        if (!delay) return;
        i = d->left_next++ % WL3_DS_SAME_ID;
    }
    d->left[i].door = delay ? door : NULL;
    d->left[i].delay = delay;
}

bool wl3_ds_pending(const wl3_ds_guest *g, uint64_t key, const void *door, uintptr_t delay_now) {
    const wl3_ds_guest_door *d;
    if (!delay_now) return false;
    d = slot_find(g->door, WL3_DS_GUEST_DOORS, sizeof(g->door[0]), key);
    return !d || left_by(d, door) != delay_now;
}

wl3_ds_answer_step wl3_ds_answered(wl3_ds_guest *g, uint64_t key, const void *door, uint64_t uid, bool threw, uintptr_t delay_after,
                                   uint64_t now_ms) {
    wl3_ds_answer_step s = {WL3_DS_NOTHING_KEPT, {WL3_DS_ACCEPTED, false, 0}};
    wl3_ds_guest_door *d = guest_entry(g, key);
    leave(d, door, delay_after);
    if (!d->has_answer || !recent(d->answer_ms, now_ms) || uid > d->answer_uid) d->answer_uid = uid;
    d->has_answer = true;
    d->answer_ms = now_ms;
    if (!d->has_message) return s;
    s.state = d->message;
    if (uid > d->message.uid) {
        d->has_message = false;
        s.what = WL3_DS_FORGOTTEN;
        return s;
    }
    s.what = threw ? WL3_DS_HELD : WL3_DS_REASSERT;
    return s;
}
void wl3_ds_guest_forget_host(wl3_ds_guest *g) {
    for (size_t i = 0; i < WL3_DS_GUEST_DOORS; ++i) g->door[i].has_seq = g->door[i].has_message = false;
}

bool wl3_ds_outbox_put(wl3_ds_outbox *o, uint64_t key, const unsigned char *frame, size_t len) {
    wl3_ds_queued *slot = NULL, *oldest = NULL;
    bool room = true;
    if (len > WL3_DS_FRAME_MAX) return true;
    for (size_t i = 0; i < WL3_DS_OUTBOX && !slot; ++i) {
        wl3_ds_queued *q = &o->slot[i];
        if (q->used && q->key == key) slot = q;
    }
    for (size_t i = 0; i < WL3_DS_OUTBOX && !slot; ++i) {
        wl3_ds_queued *q = &o->slot[i];
        if (!q->used) slot = q;
        else if (!oldest || q->order < oldest->order) oldest = q;
    }
    if (!slot) {
        slot = oldest;
        room = false;
    }
    slot->key = key;
    slot->order = ++o->clock;
    slot->len = len;
    slot->used = true;
    memcpy(slot->frame, frame, len);
    return room;
}
void wl3_ds_outbox_drop(wl3_ds_outbox *o, uint64_t key) {
    for (size_t i = 0; i < WL3_DS_OUTBOX; ++i)
        if (o->slot[i].used && o->slot[i].key == key) o->slot[i].used = false;
}
void wl3_ds_outbox_clear(wl3_ds_outbox *o) { memset(o, 0, sizeof(*o)); }
const wl3_ds_queued *wl3_ds_outbox_oldest(const wl3_ds_outbox *o) {
    const wl3_ds_queued *oldest = NULL;
    for (size_t i = 0; i < WL3_DS_OUTBOX; ++i)
        if (o->slot[i].used && (!oldest || o->slot[i].order < oldest->order)) oldest = &o->slot[i];
    return oldest;
}
size_t wl3_ds_outbox_count(const wl3_ds_outbox *o) {
    size_t n = 0;
    for (size_t i = 0; i < WL3_DS_OUTBOX; ++i) n += o->slot[i].used;
    return n;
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
static const char *state(bool open) { return open ? "open" : "closed"; }

size_t wl3_ds_format_set(char *out, size_t size, const wl3_ds_set_line *s) {
    const wl3_ds_counts *c = &s->counts;
    size_t at;
    if (!size) return 0;
    out[0] = 0;
    at = add(out, size, 0, "door_sync: door %s", s->door.id && *s->door.id ? s->door.id : "(no id)");
    if (s->door.has_at) at = add(out, size, at, " at (%.2f,%.2f,%.2f)", (double)s->door.at[0], (double)s->door.at[1], (double)s->door.at[2]);
    at = add(out, size, at, " %s -> %s: set to the host's state ", state(!s->state.open), state(s->state.open));
    switch (s->state.kind) {
    case WL3_DS_ACCEPTED: at = add(out, size, at, "after its answer to uid=%llu (accepted)", (unsigned long long)s->state.uid); break;
    case WL3_DS_REFUSED: at = add(out, size, at, "after its answer to uid=%llu (refused)", (unsigned long long)s->state.uid); break;
    case WL3_DS_CHANGED:
        at = add(out, size, at, "after a change outside an interaction (host's last uid=%llu)", (unsigned long long)s->state.uid);
        break;
    }
    switch (s->when) {
    case WL3_DS_AT_RECEIPT: at = add(out, size, at, ", at receipt"); break;
    case WL3_DS_AFTER_ANSWER: at = add(out, size, at, ", after this PC's answer to uid=%llu", (unsigned long long)s->answer_uid); break;
    }
    if (s->setter_raised) at = add(out, size, at, "; its setter raised, so the state may be only partly applied");
    if (s->sync_raised) at = add(out, size, at, "; its obstacle sync raised");
    return add(out, size, at,
               "; here received=%u changed=%u already=%u parked=%u superseded=%u stale=%u held=%u forgotten=%u unknown=%u failed=%u "
               "shared=%u local=%d",
               c->received, c->changed, c->already, c->parked, c->superseded, c->stale, c->held, c->forgotten, c->unknown, c->failed,
               c->shared, s->local);
}
