#pragma once
#include "../core/il2cpp.h"
#include "packet_isolate_logic.h"

typedef void (*wl3_pi_reader_fn)(void *connection, void *reader, int received, int channel, const MethodInfo *method);

/* post_init, main thread. 0, after its line, leaves every packet to the base game's loop. */
int wl3_packet_isolate_bind(void);
bool wl3_packet_isolate_bound(void);

#define WL3_PI_COUNT_IN_READER 0u
/* NetworkConnection.HandleReader(reader, received, channel) on connection, with each message's handler run through
 * il2cpp_runtime_invoke, so a throw is logged and drops only its message. original (the base loop) runs instead when
 * the sender's side isn't isolated or the loop isn't bound, and gets the rest of the packet where its own code takes the
 * step (a type with no handler, logNetworkMessages set) or the loop can't (a handler table of another class than the one
 * whose methods it binds). number is the first message's position in its packet (1 for a whole packet) and total the
 * packet's count, for the lines; WL3_PI_COUNT_IN_READER counts them from the reader's position. */
void wl3_packet_isolate_read(void *connection, void *reader, int received, int channel, const MethodInfo *method, wl3_pi_reader_fn original,
                             unsigned number, unsigned total);
