#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* Who sent the packet that NetworkConnection.HandleReader reads: on a guest the host (its one connection), on the host
 * one of the guests (NetworkServer is active only there). */
typedef enum { WL3_PI_FROM_HOST, WL3_PI_FROM_GUEST } wl3_pi_sender;
typedef struct {
    bool from_host, from_guests;
} wl3_pi_policy;
/* Both sides, by the owner's ruling (docs/NETFIX.md, "A received packet's messages"). */
#define WL3_PI_POLICY {true, true}
bool wl3_pi_isolates(const wl3_pi_policy *policy, wl3_pi_sender sender);

/* One step of HandleReader's loop at the reader's position: avail bytes of the reader's buffer are left from there, and
 * remaining is receivedSize less the position, compared signed as the base loop compares them. The base loop stops when
 * remaining is not positive; its reads raise only past the buffer's end, so a message that runs past receivedSize but
 * not past the buffer is read and dispatched. */
typedef enum { WL3_PI_DONE, WL3_PI_SHORT_HEADER, WL3_PI_PAYLOAD_PAST_BUFFER, WL3_PI_MESSAGE } wl3_pi_step_kind;
typedef struct {
    wl3_pi_step_kind kind;
    uint16_t size;
    int16_t type;
} wl3_pi_step;
wl3_pi_step wl3_pi_next(const unsigned char *at, size_t avail, int64_t remaining);
/* The messages the loop starts from here. A message that runs past the buffer counts too, as the lines number it among
 * them. */
unsigned wl3_pi_count(const unsigned char *at, size_t avail, int64_t remaining);
unsigned wl3_pi_index_at(const unsigned char *packet, size_t length, size_t offset);
