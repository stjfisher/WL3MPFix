#include "handler_throw_logic.h"
#include <stdio.h>
#include <string.h>

const char *wl3_ht_msg_type_name(int16_t type) {
    static const char *const low[] = {NULL,          "ObjectDestroy", "Rpc",         "ObjectSpawn",          "Owner",
                                      "Command",     "LocalPlayerTransform", "SyncEvent", "UpdateVars",   "SyncList",
                                      "ObjectSpawnScene", "NetworkInfo", "SpawnFinished", "ObjectHide",   "CRC",
                                      "LocalClientAuthority", "LocalChildTransform", "Fragment", "PeerClientAuthority"};
    static const char *const high[] = {"Connect",   "Disconnect",          "Error",                 "Ready",
                                       "NotReady",  "AddPlayer",           "RemovePlayer",          "Scene",
                                       "Animation", "AnimationParameters", "AnimationTrigger",      "LobbyReadyToBegin",
                                       "LobbySceneLoaded", "LobbyAddPlayerFailed", "LobbyReturnToLobby", "ReconnectPlayer"};
    if (type >= 0 && (size_t)type < sizeof(low) / sizeof(low[0])) return low[type];
    if (type >= 32 && (size_t)(type - 32) < sizeof(high) / sizeof(high[0])) return high[type - 32];
    return NULL;
}

size_t wl3_ht_packed_u32(const unsigned char *p, size_t n, uint32_t *out) {
    uint32_t a0;
    if (!p || !n) return 0;
    a0 = p[0];
    if (a0 < 241) {
        *out = a0;
        return 1;
    }
    if (a0 <= 248) {
        if (n < 2) return 0;
        *out = 240u + 256u * (a0 - 241u) + p[1];
        return 2;
    }
    if (a0 == 249) {
        if (n < 3) return 0;
        *out = 2288u + 256u * p[1] + p[2];
        return 3;
    }
    if (a0 == 250) {
        if (n < 4) return 0;
        *out = p[1] | (uint32_t)p[2] << 8 | (uint32_t)p[3] << 16;
        return 4;
    }
    if (n < 5) return 0;
    *out = p[1] | (uint32_t)p[2] << 8 | (uint32_t)p[3] << 16 | (uint32_t)p[4] << 24;
    return 5;
}

bool wl3_ht_call_target(const unsigned char *bytes, size_t n, uint32_t *hash, uint32_t *net) {
    size_t at = WL3_HT_HEADER_BYTES, used;
    int16_t type;
    if (!bytes || n < at) return false;
    type = (int16_t)(bytes[2] | bytes[3] << 8);
    if (type != WL3_HT_MSG_RPC && type != WL3_HT_MSG_COMMAND) return false;
    if (!(used = wl3_ht_packed_u32(bytes + at, n - at, hash))) return false;
    at += used;
    return wl3_ht_packed_u32(bytes + at, n - at, net) != 0;
}

size_t wl3_ht_pack_u32(uint32_t value, unsigned char *out) {
    if (value <= 240) {
        out[0] = (unsigned char)value;
        return 1;
    }
    if (value <= 2287) {
        out[0] = (unsigned char)((value - 240) / 256 + 241);
        out[1] = (unsigned char)((value - 240) % 256);
        return 2;
    }
    if (value <= 67823) {
        out[0] = 249;
        out[1] = (unsigned char)((value - 2288) / 256);
        out[2] = (unsigned char)((value - 2288) % 256);
        return 3;
    }
    if (value <= 0xFFFFFFu) {
        out[0] = 250;
        out[1] = (unsigned char)value, out[2] = (unsigned char)(value >> 8), out[3] = (unsigned char)(value >> 16);
        return 4;
    }
    out[0] = 251;
    out[1] = (unsigned char)value, out[2] = (unsigned char)(value >> 8), out[3] = (unsigned char)(value >> 16), out[4] = (unsigned char)(value >> 24);
    return 5;
}

void wl3_ht_key_of(const unsigned char *bytes, size_t n, const char *exception_class, wl3_ht_key *out) {
    uint32_t hash = 0, net = 0;
    memset(out, 0, sizeof(*out));
    out->type = bytes && n >= WL3_HT_HEADER_BYTES ? (int16_t)(bytes[2] | bytes[3] << 8) : -1;
    out->has_target = wl3_ht_call_target(bytes, n, &hash, &net);
    if (out->has_target) {
        out->hash = (int32_t)hash;
        out->net = net;
    }
    snprintf(out->exception_class, sizeof(out->exception_class), "%s", exception_class ? exception_class : "");
}
static bool same_key(const wl3_ht_key *a, const wl3_ht_key *b) {
    return a->type == b->type && a->has_target == b->has_target && (!a->has_target || a->hash == b->hash) &&
           !strcmp(a->exception_class, b->exception_class);
}

static const char *or_unknown(const char *s) { return s && *s ? s : "?"; }
static size_t ended(char *out, size_t cap, int n) {
    if (n < 0) {
        out[0] = 0;
        return 0;
    }
    return (size_t)n < cap ? (size_t)n : cap - 1;
}
static void target_text(char *out, size_t cap, const wl3_ht_key *k, const char *handler_name) {
    const char *name = wl3_ht_msg_type_name(k->type);
    char target[192] = "";
    if (k->has_target)
        snprintf(target, sizeof(target), ", netId %u, hash %d%s%s", k->net, k->hash, handler_name && *handler_name ? " " : "",
                 handler_name && *handler_name ? handler_name : "");
    snprintf(out, cap, "msgType %d%s%s%s", k->type, name ? " " : "", name ? name : "", target);
}

size_t wl3_ht_format_throw(char *out, size_t cap, const wl3_ht_throw *t) {
    char target[256];
    if (!out || !cap) return 0;
    target_text(target, sizeof(target), t->key, t->handler_name);
    return ended(out, cap,
                 snprintf(out, cap, "message %u of %u %s (%s, channel %d) threw; it is dropped and the rest of the %s runs: %s%s",
                          t->index_in_batch + 1u, t->batch_size, or_unknown(t->batch), target, t->channel, or_unknown(t->rest),
                          or_unknown(t->exception_text), t->is_last_report ? "; later throws are counted, not written" : ""));
}

wl3_ht_verdict wl3_ht_budget_note(wl3_ht_budget *b, const wl3_ht_key *key, uint64_t now_ms) {
    unsigned i = 0;
    ++b->total;
    while (i < b->reports && !same_key(&b->reported[i], key)) ++i;
    if (i == b->reports && b->reports < WL3_HT_FULL_REPORTS) {
        b->reported[b->reports++] = *key;
        return b->reports < WL3_HT_FULL_REPORTS ? WL3_HT_REPORT : WL3_HT_REPORT_LAST;
    }
    if (!b->counted++) b->counting_since_ms = now_ms;
    b->last_counted = *key;
    return WL3_HT_COUNT;
}

bool wl3_ht_budget_count_due(wl3_ht_budget *b, uint64_t now_ms, unsigned long long *since_last_line, unsigned long long *all_throws) {
    if (!b->counted || now_ms - b->counting_since_ms < WL3_HT_SUMMARY_MS) return false;
    *since_last_line = b->counted;
    *all_throws = b->total;
    b->counted = 0;
    return true;
}

size_t wl3_ht_format_count(char *out, size_t cap, unsigned long long since_last_line, unsigned long long all_throws, const wl3_ht_key *last,
                           const char *place) {
    char target[256];
    if (!out || !cap) return 0;
    target_text(target, sizeof(target), last, NULL);
    return ended(out, cap,
                 snprintf(out, cap,
                          "%llu more handler throws %s since the last count line, each dropped like the ones above (%llu in all); the last: %s, %s",
                          since_last_line, or_unknown(place), all_throws, target, or_unknown(last->exception_class)));
}
