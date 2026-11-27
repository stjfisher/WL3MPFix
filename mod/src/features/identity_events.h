#pragma once
#include <stdbool.h>
/* Main-thread, one authenticated rejoin transaction at a time. */
bool wl3_rejoin_events_begin(void *connection);
bool wl3_rejoin_events_healthy(void);
bool wl3_rejoin_events_finish(bool commit);
