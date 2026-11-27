# Native control-message registry

Include `mod/src/game/netmsg.h`. Reserve a unique type in [docs/PROTOCOL_IDS.md](../../docs/PROTOCOL_IDS.md) before writing a protocol. Add **`"netmsg_core"`** to your feature's dependency table. Do not hook UNET receive functions: `netmsg_core` owns that path for these messages, and `unet_public.h` with two players. Fault isolation of the base game's receive loops is allowed: `packet_isolate` in this file's `HandleReader` hook ([NETFIX.md](../../docs/NETFIX.md#a-received-packets-messages)) and `local_queue_isolate` on the host's `LocalClient.ProcessInternalMessages` ([NETFIX.md](../../docs/NETFIX.md#the-hosts-local-client-queue)).

`mod/src/features/netmsg_core.c` is the sole owner of `NetworkConnection.HandleReader` (RVA 0x1D69200), in two features. `netmsg_reader` (flags 0, every player count) holds the hook, whose complete exact signature is checked before installation, and runs each packet's ordinary messages through `packet_isolate`, which runs each one on its own ([NETFIX.md](../../docs/NETFIX.md#a-received-packets-messages)). `netmsg_core`, the registry, is mandatory, requires MaxPlayers=3 and depends on `netmsg_reader`; its runtime offsets/metadata are checked before activation, and a failure of either triggers the framework's three-player fallback. With MaxPlayers=2 the registry is absent and sends fail; the hook routes nothing, and every message goes through UNET's handler table as in the base game, so two-player messages use UNET's public handlers ([Two-player sessions](#two-player-sessions)).

## Feature API

```c
typedef void (*wl3_netmsg_handler)(void *connection,
                                 const unsigned char *payload, size_t len);
int wl3_netmsg_register(uint16_t type, wl3_netmsg_handler fn, unsigned flags);
int wl3_netmsg_send(void *connection, uint16_t type, const void *payload, size_t len);
int wl3_netmsg_send_to_server(uint16_t type, const void *payload, size_t len);
int wl3_netmsg_broadcast_to_clients(uint16_t type, const void *payload,
                                  size_t len, void *except_connection);
int wl3_netmsg_sender_faction(void *connection);
```

Flags are `WL3_NETMSG_HOST_TO_CLIENT`, `WL3_NETMSG_CLIENT_TO_HOST`, or their combination `WL3_NETMSG_BOTH`. They describe allowed **sender direction**, not which process calls register. Register the same handler/type/flags on every peer in feature `post_init` (or an earlier serialized startup phase). Registration uses no managed APIs and can precede core binding. Zero/unknown flags, NULL handlers, out-of-range IDs and conflicting registrations return 0 and log. Repeating the identical registration is harmless and returns 1. Registration becomes immutable at first control dispatch/send; a new late registration is refused. There is no unregister or dynamic plugin-unload support; handler code must live for the process lifetime.

Example (pick/reserve your actual assigned ID):

```c
#include "../game/netmsg.h"
static wl3_feature own_feature;
static void on_request(void *connection,const unsigned char *bytes,size_t len) {
    int faction;
    if(!wl3_feature_active(&own_feature))return;
    faction=wl3_netmsg_sender_faction(connection);
    if(faction!=1 && faction!=232)return;
    /* Validate length/version/fields and authority BEFORE applying the request.
       Do not trust faction, connection ID or target ownership in its payload. */
    /* ... */
}
static int post(void) {
    /* Resolve/check everything else first; registration is the last step. */
    return wl3_netmsg_register(MY_RESERVED_TYPE,on_request,WL3_NETMSG_CLIENT_TO_HOST);
}
static const char *const dependencies[]={"netmsg_core"};
```

Every handler must check its own feature's activation **before reading fields or applying effects**. Registration may survive a later feature post-init failure; mandatory fallback disables the entire core, while an optional failed feature still needs this guard. A registry entry itself does not establish application authorization, validate a payload schema, or prove that a player owns a referenced character.

## Authentication and directions

On a host, a valid sender must be one of the current `NetworkServer.connections` objects and have a positive connection ID. Local host connection 0 and retired/foreign objects are rejected. Host role takes priority over its local client role. Before calling a handler, the registry requires CLIENT_TO_HOST in its flags. `wl3_netmsg_sender_faction(connection)` uses t05's `wl3_faction_for_connection` and returns 1/232 for an assigned guest or -1 if still unassigned. A legitimate current connection can exist before faction assignment; handlers requiring a player identity must reject -1.

On a guest, a valid sender must be exactly the connected `NetworkManager.singleton.client.get_connection()` object. The registry requires HOST_TO_CLIENT flags; the faction helper returns 0 only for that verified host. A stale/foreign sender yields -1 and cannot dispatch. This works before lobby references exist, so gameplay protocols do not depend on lobby UI state.

For a mixed packet, the dispatcher authenticates the original connection and captures its direction before executing any frame. It rechecks that same peer and original direction after **every callback**, including forwarded ordinary/vanilla frames. Retirement, upstream replacement, role change or dispatcher deactivation abandons the complete remaining packet, whether the next frame is ordinary or custom. The baseline is never reset to a new role later in the packet. Do not change network session state from a handler and expect subsequent frames from the old packet to execute.

## Sending and return values

All control frames use reliable **channel 0**. Payloads may be 0..`WL3_NETMSG_MAX_PAYLOAD` (**4096**) bytes. A NULL payload is accepted only at length zero. Registration is required for sending too; outgoing flags and current peer membership are enforced. Unknown types, wrong direction, stale peers, inactive core, wrong thread and oversized payloads fail without calling SendBytes.

- `send` / `send_to_server` return 1 if native UNET `SendBytes` accepted the frame, else 0. This is not an application acknowledgement.
- `send_to_server` works on a guest with a current connected upstream. On a host it returns 0; call your server implementation directly for the host's own action rather than sending through the local host connection.
- `broadcast_to_clients` is host-only, skips connection 0, holes and `except_connection`, and returns the number of successful SendBytes calls. It returns -1 for invalid arguments, registration/direction failure, inactive core or non-host use. A valid host with no recipients returns 0. Partial failures are logged; callers can compare the count with their expected recipients if their protocol needs retries.
- Payload bytes are copied synchronously before return, so a caller may use a stack buffer. No payload pointer is retained. The registry supplies framing; do not prepend a UNET header yourself.

## Wire routing and coexistence with identity

UNET framing remains `[u16 little-endian payload length][u16 little-endian type][payload]`. The registry handles **0x7E32..0x7EFF**. The existing 0x7E32 lobby departure payload remains `L3D1<UniqueId>` and is now a normal registered HOST_TO_CLIENT handler.

All unregistered types in **0x7E33..0x7EFF**, as well as an unregistered 0x7E32, are consumed and logged; they are never passed to vanilla. Known control messages on a channel other than 0, with invalid sender direction or with oversized bodies are also consumed/logged. Types outside this interval go to `packet_isolate`, the isolated loop over the base game's steps (`docs/NETFIX.md`, "A received packet's messages"). Ordinary-only valid packets go to it whole, without buffer copies. Mixed packets preserve exact frame order; each non-control frame goes to it on its own, one at a time, on the original channel, and a throw in one is numbered by its place in the whole packet. The whole framing is checked before dispatch so a truncated tail cannot partially execute the control portion. Malformed packets are dropped/logged.

**0x7E31 is not a registry ID.** t05 owns TransportReceive/HandleBytes at RVA 0x1D68EF0, consumes identity HELLO/assignment/roster, and can queue immutable ordinary wire frames until assignment. Its original path tail-calls HandleReader. After t05 releases a frame, `netmsg_core` routes it; no t05 hook, protocol or queue was changed. A 0x7E31 reaching HandleReader remains outside the registry and is not reinterpreted. All participants must run compatible feature schemas; the registry does not negotiate payload versions automatically.

## Threading, lifetime and GC rules

The backend binds during `netmsg_core.post_init` on Unity's managed initialization thread. Dispatch/send helpers accept only that same main/network thread, where this game's UNET update/HandleReader runs. Handlers are synchronous on the receive thread, never a worker. The implementation does not post commands or wait for another thread. Wrong-thread sends return failure and control dispatch is consumed/logged without executing a handler. Worker features must schedule their work onto the game thread themselves; attaching a worker to IL2CPP does not make Unity/network methods safe there.

The handler's payload is an immutable **borrowed native buffer**, stable for the callback only. Copy bytes you need after return. The sending `connection` is a borrowed managed object; do not retain its pointer across callbacks/frames. If needed, create/free an explicit non-pinned `wl3_gc_handle`, then revalidate current membership with the helper on later use. Never dereference `wl3_player.connection` comparison tokens yourself; passing a candidate token to `send` is checked against live membership before the backend dereferences it.

Managed connections, source reader buffers retained across callbacks, and send/forward arrays are explicitly rooted. Mixed-frame payloads are copied to native memory before callbacks that can allocate or reenter. Transient handles and the native copy are released after dispatch/send on every path, including a managed exception that leaves the hook (where the isolation doesn't apply). No session-specific managed object is stored in a native global. Classes/MethodInfo are runtime metadata; their cached pointers remain valid for process lifetime. Handlers must not throw managed exceptions across the C hook or block waiting for networking. Do not modify an incoming buffer or call the infrastructure binding/framing APIs from a feature.

The registry protects its startup table with an SRW lock, releases it before invoking callbacks, and supports a handler sending synchronously/reentrantly. The transport adapter is serialized on the main thread. Its process-lifetime backend and handler registrations are never swapped during gameplay.

## Two-player sessions

With MaxPlayers=2 the registry isn't loaded, so two-player messages go through UNET's public handler API instead (`NetworkServer.RegisterHandler` on the host, `NetworkClient.RegisterHandler` on a guest). `mod/src/features/unet_public.h` is that path for every feature that uses it (ping, mod options, loot and doctor, position sync, two-way line of sight); a feature doesn't call those UNET methods itself. The decisions are pure functions in `unet_public_logic.c`.
Door sync (`door_sync_2p` in `door_sync_net.c`) uses it too, and registers its guest handler and sends its waiting frames from mod_options' frame tick (`wl3_mo_add_tick_observer`), since it has no frame hook of its own: a guest registers on a 500 ms check, like the other endpoints.

A feature describes its messages with a `wl3_up_endpoint`: a method name for its delegate, the types it handles on the host and on a guest, its largest payload, a receive function and a switch, `consumes_after_collision` (below). `wl3_up_init` binds UNET's metadata once for every endpoint and builds the endpoint's `NetworkMessageDelegate`. When a class or method is missing (the line names it), or a field it reads isn't at the expected offset, it logs one line and returns 0, and the feature keeps its two-player messages off: its host-local or vanilla paths still apply, except for ping, whose `ping_post` needs it, so the whole feature fails. The two `UnregisterHandler` methods are optional: without them the local vanilla simulation leaves the handlers registered. An endpoint the helper can't set up (a payload above `WL3_UP_MAX_RECEIVE`, too many types) is refused with a line naming it.

`wl3_up_register` registers whichever of the endpoint's types are missing from the current handler table. A new `NetworkClient` (a rejoin) and a restarted server start with UNET's own table, so each feature calls it from its periodic tick; `new_client` reports the first call on a new client. A type another delegate already holds is a collision: nothing is registered, and the endpoint stays off for the process (`wl3_up_collided`, and later calls return `WL3_UP_REG_OFF`), so the feature logs it once and never takes the type over. An endpoint with `consumes_after_collision` (loot and doctor) still registers on a later table where no other delegate holds one of its types, and drops what arrives there, because its peer may keep sending plain frames on mod options' capability alone. A registration that RegisterHandler doesn't complete is `WL3_UP_REG_FAILED`, and the next check tries again. Ping and mod options say HELLO, and line of sight sends its proof, only with their handlers registered, so a reply never reaches a peer without one. `wl3_up_unregister` removes only the endpoint's own handlers.

Every delegate's target is the helper's own: `NetworkMessageDelegate.Invoke` passes the delegate's MethodInfo, which is its endpoint's copy, so the helper finds the endpoint and delivers nothing after a collision or under MaxPlayers=3. The receive function gets the connection, the type, the sender's verdict (`WL3_UP_FROM_GUEST` for a current guest connection on the host, `WL3_UP_FROM_HOST` for a guest's own upstream connection, otherwise `WL3_UP_FROM_UNKNOWN`), a copy of the payload when it is 1 to `max_payload` bytes long (else NULL) and the payload's length, also when there is no copy. The copy is valid for the callback only, and the connection is borrowed as with the registry.

`wl3_up_send` writes one frame with `NetworkConnection.SendBytes` on reliable channel 0 and returns 1 when UNET accepted it, 0 when it failed and -1 when an isolated frame was refused. A plain frame joins whatever packet is open. An isolated frame ends its packet: it is sent only into a clear channel 0 (reliable, not broken, no packets queued) and flushed right after with `ChannelBuffer.SendInternalBuffer`, and the caller retries a refused one later. A frame a peer without the feature may receive is sent isolated, because that peer's UNET `HandleReader` stops reading a packet at a type nobody registered and loses the rest of the packet, vanilla frames included; with packets queued, `SendInternalBuffer` sends none of the open packet, so the frame wouldn't end it.

| Feature | Isolated | Plain |
|---|---|---|
| ping | HELLO | HELLO_ACK, requests, shows (shows only to guests that said HELLO) |
| mod options | HELLO | ACK, state (only to capable guests), requests |
| position sync | every frame to a peer until a valid frame has come from it | frames to a peer that has sent one |
| two-way line of sight | every frame, proof and acknowledgement included | none |
| loot and doctor | none | every frame, only to peers mod options found capable (a drop isn't retried, and an isolated frame can be refused while packets are queued) |
| door sync | every frame, to guests mod options found capable; one the channel refuses waits in a per-door outbox, a newer frame for the door replacing it, and goes from the next frame tick | none |

`wl3_up_peers` holds up to `WL3_UP_PEERS` GC-rooted connections, each matched by object and `connectionId`, so a reused connection object with a new id is another peer. `wl3_up_peers_prune` drops departed ones (on the host those no longer in `NetworkServer.connections`, on a guest all but the current upstream) and returns their ids for the feature's log line. `wl3_up_each_guest` walks the host's guest connections from the last index down, skips the local connection 0 and returns -1 when the collection can't be read.

Two-player types are reserved in [docs/PROTOCOL_IDS.md](../../docs/PROTOCOL_IDS.md) like any other. An isolated build with `WL3_FEATURES` must list `src\features\unet_public.c` and `src\features\unet_public_logic.c` with the features that use them.

`test_unet_public.exe` tests the helper, and `test_ping_net`, `test_mod_options_transport`, `test_loot_heal_net`, `test_pos_sync_2p` and `test_two_way_los_net` pin each feature's frames byte for byte. The bind's cases, the collisions, the refused registrations and the other cases that change a process's state for what follows run as separate invocations, listed in `mod/test/run_tests.bat`. They run on a fake UNET (`mod/test/unet_fixture.h`) that models the handler tables, channel 0's packets and the connections from the disassembly; a real Steam P2P session isn't exercised.
`test_door_sync_net` pins door sync's frames the same way, with its outbox, the tick and the host epoch it hands door_sync (`--guest-collision` and `--tick-taken` run apart).

## Validation

`test_netmsg_reader.exe` runs the hook itself (with only `netmsg_reader` active, and with the registry routing ordinary-only and mixed packets on a guest and on the host) over the real registry and `packet_isolate`, and the registry's drops for malformed framing and reader bounds, and checks that every GC handle and the packet's native copy are freed on every path: each acquisition failing in turn, and a handler's throw that leaves the hook. `test_netmsg.exe` uses the actual registry/framing implementation with a fake transport. It covers collision/late/invalid registration, both one-way directions and BOTH, foreign peers, unknown reserved types, 0x7E31/outside-window passthrough, two registered handlers in mixed frames, malformed packet preflight, payload bounds, send/broadcast/exclusion, faction lookup, wrong-thread sends and handler-triggered connection retirement. It runs in build.bat and run_tests.bat.

The R-010 regression matrix also covers ordinary-first and custom-first mixed packets where an ordinary callback retires the peer, changes role, replaces the upstream while remaining a client, or disables dispatch. It asserts that **neither ordinary nor custom tail frames** execute. Matching custom-callback transitions and forwarding failure are covered too; unchanged sessions retain the existing full mixed-frame ordering checks.

When using `WL3_FEATURES` for an isolated build, explicitly include `src\features\netmsg_core.c` alongside its consumers, with `packet_isolate.c`, `packet_isolate_logic.c`, `handler_throw.c`, `handler_throw_logic.c`, `managed_exception.c`, `managed_exception_logic.c`, `ui_api.c` and `identity_api.c` (`netmsg_reader` depends on the `ui_api` feature, which depends on `identity_api`). The shared `src\game\netmsg.c` is already included by the game-source wildcard. Omitting the core feature causes dependency failure and mandatory three-player fallback; linking the API alone is insufficient.

The live regression is `python agents/t03-lobby/fix1_live.py --build-dir build/t03-lobby`, which checks B leave/rejoin and A leave on all three instances. Evidence and current full-build results are in the **Fix round 2** section of `agents/t03-lobby/REPORT.md`.
