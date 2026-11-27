#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* door_sync's transport for message 0x7EA9 (door_sync_net.c): the registry in three-player sessions (door_sync_3p),
 * UNET's public handlers in two-player ones (door_sync_2p). Main thread. */
/* host_epoch changes when a frame comes from another connection than the last one whose frame was valid. Return
 * whether the payload was a valid door state: only then does its connection become the host's. */
typedef bool (*wl3_ds_receive_fn)(uint32_t host_epoch, const unsigned char *payload, size_t len);
void wl3_ds_net_set_receiver(wl3_ds_receive_fn receive);
/* 1 while the session's transport is up and a guest is present (in 2P only on the host, with a guest mod options found
 * capable); door_sync sends only as the host. */
int wl3_ds_net_sendable(void);
/* On a guest, the host epoch a frame from its current upstream connection would carry; a managed call. */
uint32_t wl3_ds_net_upstream_epoch(void);
void wl3_ds_net_send(uint64_t key, const unsigned char *frame, size_t len);
