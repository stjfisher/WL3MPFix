#pragma once
#include <stdbool.h>
#include <stdint.h>

/* Interactable.StartInteractionImpl's answer about a door, after door_log's line. unique_id, key and local were read
 * before the original. With threw set the call comes from a __finally while the answer's managed exception unwinds, so
 * the observer calls no managed code. */
typedef struct {
    void *door;
    const char *unique_id;
    uint64_t key; /* wl3_dl_key(unique_id) */
    uint64_t uid;
    bool ok, threw;
    int local;
} wl3_door_log_answer;
typedef void (*wl3_door_log_answer_fn)(const wl3_door_log_answer *answer);
/* EventInfo_InteractableToggle.Create for a door outside an interaction, after door_log's line; key is
 * wl3_dl_key(unique_id). */
typedef void (*wl3_door_log_change_fn)(void *door, const char *unique_id, uint64_t key);
/* One observer each, while door_log is active; main thread. 0: another observer holds the slot. */
int wl3_door_log_set_answer_observer(wl3_door_log_answer_fn observer);
int wl3_door_log_set_change_observer(wl3_door_log_change_fn observer);
