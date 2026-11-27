#pragma once

/* Called on every peer at the entry of LocalPlayerPartyInput's RpcMove or RpcClearAI invoker, before net_echo's own
 * handling and the body, with the party input and the RPC's NetworkReader at its arguments, while net_echo is active.
 * One observer; NULL clears it. Main thread. */
typedef enum { WL3_NET_ECHO_MOVE = 0, WL3_NET_ECHO_CLEAR_AI = 1 } wl3_net_echo_rpc;
typedef void (*wl3_net_echo_observer)(void *input, void *reader, wl3_net_echo_rpc rpc);
void wl3_net_echo_set_observer(wl3_net_echo_observer observer);
