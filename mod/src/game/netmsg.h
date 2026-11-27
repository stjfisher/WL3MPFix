#pragma once
#include <stddef.h>
#include <stdint.h>

/* Native control messages, reliable channel 0. Reserve IDs in docs/PROTOCOL_IDS.md.
 * Register in feature post_init; depend on "netmsg_core". See mod/docs/NETMSG.md. */
#define WL3_NETMSG_HOST_TO_CLIENT 1u
#define WL3_NETMSG_CLIENT_TO_HOST 2u
#define WL3_NETMSG_BOTH 3u
#define WL3_NETMSG_FIRST 0x7E32u /* 0x7E31 remains t05's pre-deserialization gate. */
#define WL3_NETMSG_LAST 0x7EFFu
#define WL3_NETMSG_MAX_PAYLOAD 4096u
typedef void (*wl3_netmsg_handler)(void *connection,const unsigned char *payload,size_t len);
int wl3_netmsg_register(uint16_t type,wl3_netmsg_handler handler,unsigned flags);
int wl3_netmsg_send(void *connection,uint16_t type,const void *payload,size_t len);
int wl3_netmsg_send_to_server(uint16_t type,const void *payload,size_t len);
/* Number of successful SendBytes calls, or -1 on invalid/not-host/not-ready. */
int wl3_netmsg_broadcast_to_clients(uint16_t type,const void *payload,size_t len,void *except_connection);
/* Verified host=0; server-side authenticated guest=1/232; unknown/untrusted=-1. */
int wl3_netmsg_sender_faction(void *connection);

/* Infrastructure only: owned by netmsg_core and exercised by native unit tests.
 * Callbacks are synchronous; returned managed pointers are borrowed, not retained.
 * direction authenticates the CURRENT peer, not an ID supplied by a packet. */
typedef struct {
    int (*enabled)(void);
    unsigned (*direction)(void *connection);
    int (*send_frame)(void *connection,const unsigned char *frame,size_t len);
    void *(*server_connection)(void);
    int (*broadcast_frame)(const unsigned char *frame,size_t len,void *except_connection);
    int (*sender_faction)(void *connection);
} wl3_netmsg_backend;
int wl3_netmsg_bind(const wl3_netmsg_backend *backend);
int wl3_netmsg_is_reserved(uint16_t type);
/* -1 malformed; 0 no reserved type; 1 contains reserved type. No dispatch. */
int wl3_netmsg_scan_frames(const unsigned char *bytes,size_t len);
typedef int (*wl3_netmsg_forward)(void *context,const unsigned char *frame,size_t len);
/* 0 -> caller passes original reader unchanged; 1 -> consumed; -1 -> malformed/
 * forwarding failed. Prevalidates the whole packet, preserving mixed-frame order.
 * The original peer/direction must remain valid after EVERY callback, including
 * forward; otherwise the entire remaining packet is consumed without execution. */
int wl3_netmsg_dispatch_frames(void *connection,const unsigned char *bytes,size_t len,
                               int channel,wl3_netmsg_forward forward,void *context);
