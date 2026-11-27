#include "unet_public_logic.h"
#include <string.h>

size_t wl3_up_frame(unsigned char *out, size_t capacity, uint16_t type, const unsigned char *payload, size_t len) {
    if (!out || len > 0xFFFFu || capacity < len + 4 || (len && !payload)) return 0;
    out[0] = (unsigned char)len;
    out[1] = (unsigned char)(len >> 8);
    out[2] = (unsigned char)type;
    out[3] = (unsigned char)(type >> 8);
    if (len) memcpy(out + 4, payload, len);
    return len + 4;
}
/* ChannelBuffer.SendInternalBuffer (0x1D4B6D0) sends none of the open packet while a reliable channel has packets
 * queued, so a frame flushed then would be followed by the next frames written; a broken channel drops it. */
int wl3_up_channel_clear(wl3_up_channel_facts facts) {
    return facts.present && facts.reliable && !facts.broken && facts.pending == 0;
}
int wl3_up_payload_span(size_t total, uint32_t pos, size_t max, size_t *len) {
    if ((size_t)pos > total) return -1;
    *len = total - pos;
    return *len && *len <= max;
}
wl3_up_ids wl3_up_table_ids(const int *present, const int *ours, size_t count, size_t *foreign) {
    size_t i;
    int missing = 0;
    for (i = 0; i < count; ++i) {
        if (present[i] && !ours[i]) {
            *foreign = i;
            return WL3_UP_IDS_FOREIGN;
        }
        if (!present[i]) missing = 1;
    }
    return missing ? WL3_UP_IDS_MISSING : WL3_UP_IDS_OURS;
}
wl3_up_step wl3_up_reg_step(int collided, int consumes_after_collision, wl3_up_ids scan) {
    if (collided) return consumes_after_collision && scan == WL3_UP_IDS_MISSING ? WL3_UP_STEP_REGISTER_SILENTLY : WL3_UP_STEP_STAY_OFF;
    switch (scan) {
    case WL3_UP_IDS_FOREIGN: return WL3_UP_STEP_COLLIDE;
    case WL3_UP_IDS_OURS: return WL3_UP_STEP_OK;
    case WL3_UP_IDS_MISSING: return WL3_UP_STEP_REGISTER;
    }
    return WL3_UP_STEP_STAY_OFF;
}
wl3_up_from wl3_up_sender(int host, int member, int upstream) {
    if (host) return member ? WL3_UP_FROM_GUEST : WL3_UP_FROM_UNKNOWN;
    return upstream ? WL3_UP_FROM_HOST : WL3_UP_FROM_UNKNOWN;
}
