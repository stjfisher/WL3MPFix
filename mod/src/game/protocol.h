#pragma once
#include <stdint.h>
#include <stddef.h>
#define WL3_EXIT_FLAGS_PROTOCOL_VERSION 2u /* exit-flags:2: host generation + request-bound canonical masks */
#define WL3_PROTOCOL_EPOCH "p2"
#define WL3_CONVERSATION_PROTOCOL_VERSION 4u /* conversation-carrier:4: t52 authored script-add policy; registry 0x7E60/61 */
/* Compatibility, not authentication. Hash sorted schema tokens AND the linked
 * production 3P feature set. Bump an entry for every wire/semantic change. */
uint32_t wl3_protocol_hash_tokens(const char *const *tokens,size_t count);
uint32_t wl3_protocol_fingerprint(void);
void wl3_protocol_fingerprint_text(char out[9]);
int wl3_protocol_matches(const char *epoch,const char *fingerprint);
/* Empty in explicit 2P; unavailable after a runtime fail-closed fault. */
void wl3_protocol_suffix(char out[64]);
