#include "packet_isolate_logic.h"
#include "handler_throw_logic.h"

bool wl3_pi_isolates(const wl3_pi_policy *policy, wl3_pi_sender sender) {
    switch (sender) {
    case WL3_PI_FROM_HOST: return policy->from_host;
    case WL3_PI_FROM_GUEST: return policy->from_guests;
    }
    return false;
}

wl3_pi_step wl3_pi_next(const unsigned char *at, size_t avail, int64_t remaining) {
    wl3_pi_step s = {WL3_PI_DONE, 0, 0};
    if (remaining <= 0) return s;
    s.kind = WL3_PI_SHORT_HEADER;
    if (!at || avail < WL3_HT_HEADER_BYTES) return s;
    s.size = (uint16_t)(at[0] | at[1] << 8);
    s.type = (int16_t)(at[2] | at[3] << 8);
    s.kind = avail - WL3_HT_HEADER_BYTES >= s.size ? WL3_PI_MESSAGE : WL3_PI_PAYLOAD_PAST_BUFFER;
    return s;
}

unsigned wl3_pi_count(const unsigned char *at, size_t avail, int64_t remaining) {
    unsigned n = 0;
    for (;;) {
        wl3_pi_step s = wl3_pi_next(at, avail, remaining);
        size_t used;
        if (s.kind == WL3_PI_DONE) return n;
        ++n;
        if (s.kind != WL3_PI_MESSAGE) return n;
        used = WL3_HT_HEADER_BYTES + s.size;
        at += used;
        avail -= used;
        remaining -= (int64_t)used;
    }
}

unsigned wl3_pi_index_at(const unsigned char *packet, size_t length, size_t offset) {
    return wl3_pi_count(packet, length, (int64_t)(offset < length ? offset : length));
}
