#pragma once
/* t61-loot-doc: transport for loot_share (0x7EA5, host -> client) and heal_party (0x7EA6, client -> host).
 * - Three-player sessions: netmsg.h, feature loot_heal_3p (WL3_REQUIRES_3P). Every 3P peer runs the same protocol.
 * - Two-player sessions: public UNET handlers, feature loot_heal_2p, used only with a peer that proved t51's 2P
 *   capability (t59's read-only wl3_mo_peer_capable(): mod-options HELLO/ACK). Nothing is ever sent to a
 *   peer without it, and no second HELLO exists. Without a ready peer the callers fall back to their host-local or
 *   vanilla paths.
 * Main thread only. */
#include <stddef.h>
#include <stdint.h>

typedef void (*wl3_lh_drop_fn)(const unsigned char *p,size_t n);                  /* client: from the host */
typedef void (*wl3_lh_revive_fn)(int sender_faction,const unsigned char *p,size_t n); /* host: from that guest */
void wl3_lh_bind_drop(wl3_lh_drop_fn fn);
void wl3_lh_bind_revive(wl3_lh_revive_fn fn);
/* Host: the guest of `faction` can receive 0x7EA5 and is trusted for 0x7EA6. */
int wl3_lh_peer_ready(int faction);
/* Host: every connected guest is ready (vacuously true without guests). */
int wl3_lh_all_ready(void);
/* Client: the host can receive 0x7EA6 (and runs loot_share / heal_party). */
int wl3_lh_host_ready(void);
int wl3_lh_send_drop(int target_faction,const unsigned char *p,size_t n); /* host; 0 when not sent */
int wl3_lh_send_revive(const unsigned char *p,size_t n);                  /* client; 0 when not sent */
/* 0 none, 2 = two-player public UNET, 3 = three-player netmsg (diagnostics). */
int wl3_lh_mode(void);
