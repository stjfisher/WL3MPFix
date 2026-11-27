#pragma once
#include <stdbool.h>
#include <stddef.h>

/* Main thread. */
/* Every active door with this UniqueId (NULL: every active door), up to capacity of them; returns how many there are,
 * 0 also while door_sync is inactive. */
int wl3_door_sync_find(const char *unique_id, void **doors, int capacity);
/* Sets this PC's copy of the door through door_sync's own path (setter, then obstacle sync), with no door_sync line: 1
 * set, 0 already so, -1 door_sync inactive, no door, or a call raised. On the host the setter's
 * EventInfo_InteractableToggle.Create reaches door_log's change observer, so door_sync sends the new state to every
 * guest as a change outside an interaction (kind 3); a guest's set sends nothing. */
int wl3_door_sync_set(void *door, bool open);
bool wl3_door_sync_is_open(void *door);
/* false, with "" in out, when it can't be read. */
bool wl3_door_sync_unique_id(void *door, char *out, size_t size);
bool wl3_door_sync_position(void *component, float at[3]);
/* Door states door_sync has handed to its transport since the process started. */
unsigned wl3_door_sync_sends(void);
