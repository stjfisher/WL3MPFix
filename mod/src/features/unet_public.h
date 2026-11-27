#pragma once
/* Mod messages in two-player sessions, over UNET's public message API: NetworkServer.RegisterHandler on the host,
 * NetworkClient.RegisterHandler on a guest, NetworkConnection.SendBytes on reliable channel 0 with the frame
 * [u16 length][u16 type][payload]. Three-player sessions use netmsg.h instead (netmsg_core routes its frames out of
 * HandleReader there).
 *
 * In a two-player session the other peer may run the base game or another build of the mod, and UNET's HandleReader
 * (0x1D69200) stops reading a packet at a message type it has no handler for: everything after that frame in the
 * packet is lost. So a frame that the peer may not handle is sent isolated: only into a reliable channel 0 with no
 * packets queued, and flushed at once (ChannelBuffer.SendInternalBuffer), so that it is the last frame of its packet
 * and the peer loses nothing but the frame. That holds end to end because P2PSteamTransport keeps packet boundaries
 * (one Send is one Steam packet and one Receive, re/out/t32_fr1_steam.c). Each feature decides per send which frames
 * those are, after the handshake or the proof that tells it the peer handles them; see mod/docs/NETMSG.md.
 *
 * Main thread only. An endpoint is one feature's set of message types, its delegate and its registration state; it
 * lives for the process. */
#include "../core/il2cpp.h"
#include "unet_public_logic.h"
#include <stddef.h>
#include <stdint.h>

#define WL3_UP_MAX_RECEIVE 512u
#define WL3_UP_MAX_SEND 0xFFF0u
#define WL3_UP_MAX_TYPES 4
#define WL3_UP_ENDPOINTS 8
#define WL3_UP_PEERS 4

/* payload is a copy valid for the call, NULL when the frame is empty or longer than the endpoint's max_payload; len
 * is always the frame's length. Called for every frame of the endpoint's types that reaches its delegate, whoever
 * sent it, with MaxPlayers=2 and no collision. */
typedef void (*wl3_up_receive_fn)(void *connection, uint16_t type, wl3_up_from from, const unsigned char *payload, size_t len);
typedef struct {
    const char *method_name;
    uint16_t host_types[WL3_UP_MAX_TYPES]; size_t host_count;
    uint16_t guest_types[WL3_UP_MAX_TYPES]; size_t guest_count;
    size_t max_payload;
    wl3_up_receive_fn receive;
    /* After a collision, still registers on a later handler table where no other delegate holds an id, so a peer
     * that keeps sending loses only those frames, which are dropped. */
    int consumes_after_collision;
    /* the helper's own */
    unsigned char method[0x50];
    uint32_t delegate, client;
    int collision;
} wl3_up_endpoint;

/* Binds UNET's metadata once for every endpoint, then builds this endpoint's delegate (named method_name). Repeating it
 * is harmless. Returns 0, with a line, when the metadata or a field it reads doesn't match or the endpoint can't be set
 * up; the endpoint then stays off. */
int wl3_up_init(wl3_up_endpoint *endpoint);

typedef enum {
    WL3_UP_REG_NONE,      /* no handler table read: no delegate, before the bind, a guest without a client, or the read failed */
    WL3_UP_REG_OK,        /* every id already holds this endpoint's delegate */
    WL3_UP_REG_ADDED,     /* the missing ids were registered, and every id now holds it */
    WL3_UP_REG_FAILED,    /* an id is still missing after RegisterHandler */
    WL3_UP_REG_COLLISION, /* another delegate holds an id; the endpoint stays off from now on */
    WL3_UP_REG_OFF        /* a collision earlier */
} wl3_up_reg;
typedef struct {
    wl3_up_reg verdict;
    int on_server;
    int new_client;     /* a guest whose client object differs from the one of the last registration */
    uint16_t collided;  /* COLLISION: the id another delegate holds */
} wl3_up_reg_result;
/* Registers the current side's types; a collision keeps the endpoint off for the process. */
wl3_up_reg_result wl3_up_register(wl3_up_endpoint *endpoint);
/* Local tests: removes the current side's entries that hold this endpoint's delegate. Does nothing when UNET's
 * UnregisterHandler didn't bind. */
void wl3_up_unregister(wl3_up_endpoint *endpoint);
int wl3_up_collided(const wl3_up_endpoint *endpoint);

typedef struct { int flushed; void *channel; } wl3_up_sent;
/* 1 sent (SendBytes took it), 0 failed, -1 refused because isolate was asked and channel 0 isn't clear. With
 * isolate, sent (optional) gets the flush's result and the channel it flushed (borrowed). */
int wl3_up_send(void *connection, uint16_t type, const void *payload, size_t len, int isolate, wl3_up_sent *sent);
typedef struct { const unsigned char *p; size_t n; } wl3_up_bytes;

int wl3_up_is_host(void);
void *wl3_up_upstream(void);                      /* a connected guest's connection to the host, else NULL */
int wl3_up_guest_member(void *connection);        /* one of NetworkServer.connections, connectionId > 0 */
int wl3_up_connection_id(void *connection);
/* Calls fn for each guest connection, last index first, re-reading the count before each; returns how many calls
 * returned nonzero, or -1 when the count can't be read. */
int wl3_up_each_guest(int (*fn)(void *connection, void *context), void *context);

/* Peers that proved something (a handshake, a proof frame), by connection object and connectionId, GC-rooted. */
typedef struct { struct { uint32_t root; int id; } slot[WL3_UP_PEERS]; } wl3_up_peers;
int wl3_up_peer_index(const wl3_up_peers *peers, void *connection);  /* -1 none */
/* 1 added, 0 already there, -1 not recorded (the table is full, no connection, or no GC handle). */
int wl3_up_peer_add(wl3_up_peers *peers, void *connection);
/* Drops every peer that is no longer this role's peer (a member guest on the host, the upstream on a guest) or whose
 * connectionId changed; writes up to capacity of their ids and returns how many were dropped. */
int wl3_up_peers_prune(wl3_up_peers *peers, int *dropped_ids, int capacity);
void wl3_up_peers_clear(wl3_up_peers *peers);
int wl3_up_peers_count(const wl3_up_peers *peers);
