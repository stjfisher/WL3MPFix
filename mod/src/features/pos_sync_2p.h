#pragma once
/* t64-pos-sync: MaxPlayers=2 transport for pos_sync message 0x7EA4 (pos_sync_2p.c). Main thread only. */
#include <stddef.h>
#include <stdint.h>
/* Receives one 0x7EA4 payload from the single remote peer (sender_faction: host 0, guest 1). Returns 1 when the
   payload was a valid frame, which proves the peer handles 0x7EA4. */
typedef int (*wl3_pos2_handler)(void *connection, const unsigned char *payload, size_t len, int sender_faction);
int wl3_pos2_init(wl3_pos2_handler handler);
void wl3_pos2_tick(void);   /* (re)registers the public UNET handler every 500 ms (MaxPlayers=2 only) */
int wl3_pos2_ready(void);   /* MaxPlayers=2, handler registered, and mod_options proved the remote peer capable */
int wl3_pos2_send_up(const unsigned char *payload, size_t len);                  /* guest -> host */
int wl3_pos2_send_to(void *connection, const unsigned char *payload, size_t len); /* host -> one guest connection */
int wl3_pos2_broadcast(const unsigned char *payload, size_t len, void *except);    /* host -> every capable guest */
typedef struct { int ready, registered, collision, vanilla, proven; unsigned long isolated, plain, refused, received; } wl3_pos2_stats;
void wl3_pos2_query(wl3_pos2_stats *out);
int wl3_pos2_test_vanilla(int on); /* local harness only: act like a peer without the 0x7EA4 handler */
