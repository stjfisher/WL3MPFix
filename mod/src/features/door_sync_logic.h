#pragma once
#include "door_log_logic.h"
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* Message 0x7EA9 door-state:1 (docs/PROTOCOL_IDS.md), little endian: 'D' 'S', u8 version 1, u8 kind, u8 open, u8 0,
 * u16 n, u64 uid, u32 seq, n bytes of the door's UniqueId (UTF-8). A UniqueId door_log keys is 1 to
 * WL3_DL_ID_SIZE - 2 bytes (wl3_dl_key), so n covers every door door_log keys. */
#define WL3_DS_TYPE 0x7EA9u
#define WL3_DS_VERSION 1u
#define WL3_DS_HEADER 20u
#define WL3_DS_ID_MAX (WL3_DL_ID_SIZE - 2u)
#define WL3_DS_FRAME_MAX (WL3_DS_HEADER + WL3_DS_ID_MAX)
typedef enum { WL3_DS_ACCEPTED = 1, WL3_DS_REFUSED = 2, WL3_DS_CHANGED = 3 } wl3_ds_kind;
typedef struct {
    wl3_ds_kind kind;
    bool open;
    uint64_t uid; /* ACCEPTED and REFUSED: that answer's; CHANGED: the host's last answer for the door, 0 none */
} wl3_ds_state;
typedef struct {
    wl3_ds_state state;
    uint32_t seq;
    char id[WL3_DS_ID_MAX + 1];
    uint64_t key; /* wl3_dl_key(id), set by wl3_ds_decode; not on the wire */
} wl3_ds_message;
/* 0 for an id with no door_log key, which no frame carries. */
size_t wl3_ds_encode(unsigned char out[WL3_DS_FRAME_MAX], const wl3_ds_message *m);
typedef enum {
    WL3_DS_FRAME_OK,
    WL3_DS_FRAME_SHORT,
    WL3_DS_FRAME_MAGIC,
    WL3_DS_FRAME_VERSION,
    WL3_DS_FRAME_KIND,
    WL3_DS_FRAME_OPEN,
    WL3_DS_FRAME_PAD,
    WL3_DS_FRAME_ID_LENGTH,
    WL3_DS_FRAME_LENGTH,
    WL3_DS_FRAME_ID
} wl3_ds_frame;
wl3_ds_frame wl3_ds_decode(const unsigned char *p, size_t n, wl3_ds_message *m);
const char *wl3_ds_frame_name(wl3_ds_frame f);
bool wl3_ds_newer(uint32_t a, uint32_t b);

/* Every entry of the host's and the guest's tables starts with one: slot_for (door_sync_logic.c) finds, evicts and
 * zeroes entries through it. */
typedef struct {
    uint64_t key;
    uint32_t touched;
    bool used;
} wl3_ds_slot;

#define WL3_DS_HOST_DOORS 256u
typedef struct {
    wl3_ds_slot slot;
    uint64_t uid;
} wl3_ds_host_door;
typedef struct {
    wl3_ds_host_door door[WL3_DS_HOST_DOORS];
    uint32_t clock, seq;
} wl3_ds_host;
void wl3_ds_host_answered(wl3_ds_host *h, uint64_t key, uint64_t uid);
uint64_t wl3_ds_host_last_uid(const wl3_ds_host *h, uint64_t key);
uint32_t wl3_ds_host_take_seq(wl3_ds_host *h);

/* A guest, per door key. A message is dropped when its sequence isn't newer than the last one received for the door
 * (reordered or repeated), or when this PC ran an answer with a higher uid within WL3_DS_RECENT_MS (the host's
 * message for that answer follows). Otherwise it is kept: set at once on every door with the id that has no answer
 * pending, and set again after each later answer on this PC with a uid up to its own, since that answer flips. An
 * answer with a higher uid forgets it, and a newer message replaces it; it has no window of its own, so a message
 * parked behind a delayed answer still waits for it. Pending means Interactable.actionDelayStartInteraction is set and
 * isn't the value the door's last answer left there (an answer that throws leaves it set). */
#define WL3_DS_GUEST_DOORS 256u
#define WL3_DS_RECENT_MS 2000u
#define WL3_DS_SAME_ID 8u
typedef struct {
    const void *door;
    uintptr_t delay;
} wl3_ds_left;
typedef struct {
    wl3_ds_slot slot;
    bool has_seq, has_message, has_answer;
    uint32_t seq;
    wl3_ds_state message;
    uint64_t answer_uid, answer_ms;
    wl3_ds_left left[WL3_DS_SAME_ID];
    unsigned left_next;
} wl3_ds_guest_door;
typedef struct {
    wl3_ds_guest_door door[WL3_DS_GUEST_DOORS];
    uint32_t clock;
} wl3_ds_guest;
typedef enum { WL3_DS_STALE, WL3_DS_SUPERSEDED, WL3_DS_KEPT } wl3_ds_receipt;
wl3_ds_receipt wl3_ds_receive(wl3_ds_guest *g, const wl3_ds_message *m, uint64_t now_ms);
bool wl3_ds_pending(const wl3_ds_guest *g, uint64_t key, const void *door, uintptr_t delay_now);
typedef enum { WL3_DS_NOTHING_KEPT, WL3_DS_FORGOTTEN, WL3_DS_REASSERT, WL3_DS_HELD } wl3_ds_after;
typedef struct {
    wl3_ds_after what;
    wl3_ds_state state;
} wl3_ds_answer_step;
/* threw: the answer's managed exception is unwinding, so REASSERT is never returned (HELD keeps the message). */
wl3_ds_answer_step wl3_ds_answered(wl3_ds_guest *g, uint64_t key, const void *door, uint64_t uid, bool threw, uintptr_t delay_after,
                                   uint64_t now_ms);
/* Another host connection: its sequence starts afresh. */
void wl3_ds_guest_forget_host(wl3_ds_guest *g);

#define WL3_DS_OUTBOX 16u
typedef struct {
    uint64_t key;
    uint32_t order;
    size_t len;
    bool used;
    unsigned char frame[WL3_DS_FRAME_MAX];
} wl3_ds_queued;
typedef struct {
    wl3_ds_queued slot[WL3_DS_OUTBOX];
    uint32_t clock;
} wl3_ds_outbox;
/* A door's frame replaces its queued one. false: the outbox was full, and the frame queued longest ago (another
 * door's) was dropped for it. */
bool wl3_ds_outbox_put(wl3_ds_outbox *o, uint64_t key, const unsigned char *frame, size_t len);
void wl3_ds_outbox_drop(wl3_ds_outbox *o, uint64_t key);
void wl3_ds_outbox_clear(wl3_ds_outbox *o);
const wl3_ds_queued *wl3_ds_outbox_oldest(const wl3_ds_outbox *o);
size_t wl3_ds_outbox_count(const wl3_ds_outbox *o);

typedef struct {
    unsigned received, changed, already, parked, superseded, stale, held, forgotten, unknown, failed, shared, destroyed, malformed;
} wl3_ds_counts;
typedef enum { WL3_DS_AT_RECEIPT, WL3_DS_AFTER_ANSWER } wl3_ds_when;
typedef struct {
    wl3_dl_where door;
    wl3_ds_state state;
    wl3_ds_when when;
    uint64_t answer_uid;
    bool setter_raised, sync_raised;
    wl3_ds_counts counts;
    int local;
} wl3_ds_set_line;
size_t wl3_ds_format_set(char *out, size_t size, const wl3_ds_set_line *s);
