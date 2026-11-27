#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* UNET's name for an HLAPI message type (UnityEngine.Networking.MsgType), NULL for the game's and the mod's own. */
const char *wl3_ht_msg_type_name(int16_t type);

#define WL3_HT_MSG_RPC 2
#define WL3_HT_MSG_COMMAND 5
/* [uint16 size][int16 msgType], which the base loops read before the handler runs. */
#define WL3_HT_HEADER_BYTES 4u
/* A message's header and the most an Rpc's or a Command's packed hash and netId take after it: all a key reads. */
#define WL3_HT_KEY_BYTES (WL3_HT_HEADER_BYTES + 10u)
/* NetworkReader.ReadPackedUInt32's encoding. Returns the bytes it takes, 0 when they run past n. */
size_t wl3_ht_packed_u32(const unsigned char *p, size_t n, uint32_t *out);
/* NetworkWriter.WritePackedUInt32's encoding (out holds 5 bytes). */
size_t wl3_ht_pack_u32(uint32_t value, unsigned char *out);
/* A message is [uint16 size][int16 msgType][payload]; an Rpc's and a Command's payload start with the packed hash, then
 * the packed netId, the order ClientScene.OnRPCMessage and NetworkServer.OnCommandMessage read them. False when the
 * bytes are neither or run short. */
bool wl3_ht_call_target(const unsigned char *bytes, size_t n, uint32_t *hash, uint32_t *net);

typedef struct {
    int16_t type;
    bool has_target;
    int32_t hash;
    uint32_t net;
    char exception_class[96];
} wl3_ht_key;
void wl3_ht_key_of(const unsigned char *bytes, size_t n, const char *exception_class, wl3_ht_key *out);

typedef struct {
    unsigned index_in_batch, batch_size;
    const char *batch, *rest;
    int32_t channel;
    const wl3_ht_key *key;
    const char *handler_name;
    const char *exception_text;
    bool is_last_report;
} wl3_ht_throw;
size_t wl3_ht_format_throw(char *out, size_t cap, const wl3_ht_throw *t);

#define WL3_HT_FULL_REPORTS 16u
#define WL3_HT_SUMMARY_MS 60000u
typedef struct {
    wl3_ht_key reported[WL3_HT_FULL_REPORTS];
    unsigned reports;
    unsigned long long counted, total;
    uint64_t counting_since_ms;
    wl3_ht_key last_counted;
} wl3_ht_budget;
typedef enum { WL3_HT_REPORT, WL3_HT_REPORT_LAST, WL3_HT_COUNT } wl3_ht_verdict;
wl3_ht_verdict wl3_ht_budget_note(wl3_ht_budget *b, const wl3_ht_key *key, uint64_t now_ms);
bool wl3_ht_budget_count_due(wl3_ht_budget *b, uint64_t now_ms, unsigned long long *since_last_line, unsigned long long *all_throws);
size_t wl3_ht_format_count(char *out, size_t cap, unsigned long long since_last_line, unsigned long long all_throws, const wl3_ht_key *last,
                           const char *place);
