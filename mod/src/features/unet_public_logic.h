#pragma once
#include <stddef.h>
#include <stdint.h>

/* [u16 little-endian length][u16 little-endian type][payload]. Returns the frame's size, 0 when it doesn't fit. */
size_t wl3_up_frame(unsigned char *out, size_t capacity, uint16_t type, const unsigned char *payload, size_t len);

/* Channel 0's state as read: present, m_IsReliable, m_IsBroken, m_PendingPackets.Count (-1 unreadable). */
typedef struct { int present, reliable, broken, pending; } wl3_up_channel_facts;
int wl3_up_channel_clear(wl3_up_channel_facts facts);

/* A received frame's payload, total bytes in the reader's buffer from position pos: -1 when pos is past the end,
 * 0 when the payload is empty or longer than max (no copy), 1 when it is copied. *len is total - pos either way. */
int wl3_up_payload_span(size_t total, uint32_t pos, size_t max, size_t *len);

typedef enum { WL3_UP_IDS_OURS, WL3_UP_IDS_MISSING, WL3_UP_IDS_FOREIGN } wl3_up_ids;
/* FOREIGN sets *foreign to the first foreign id's index. */
wl3_up_ids wl3_up_table_ids(const int *present, const int *ours, size_t count, size_t *foreign);

typedef enum {
    WL3_UP_STEP_STAY_OFF,
    WL3_UP_STEP_REGISTER_SILENTLY,
    WL3_UP_STEP_COLLIDE,
    WL3_UP_STEP_OK,
    WL3_UP_STEP_REGISTER
} wl3_up_step;
wl3_up_step wl3_up_reg_step(int collided, int consumes_after_collision, wl3_up_ids scan);

typedef enum { WL3_UP_FROM_UNKNOWN, WL3_UP_FROM_GUEST, WL3_UP_FROM_HOST } wl3_up_from;
/* host: this peer is the server; member: the sender is one of NetworkServer.connections with connectionId > 0;
 * upstream: the sender is this guest's NetworkClient connection. */
wl3_up_from wl3_up_sender(int host, int member, int upstream);
