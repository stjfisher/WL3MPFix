#pragma once
#include <stdint.h>

/* Asked before an End Turn command (the host's own, or a guest's) reaches CombatZone.EndPlayersTurn_Server: a reason
 * withholds the command, NULL lets it through. A query only: combat_turnflow skips the call and has the turn log write
 * the line. */
void wl3_combat_turnflow_set_end_command_filter(const char *(*refusal)(void *zone,int faction));
typedef struct {
    int stop_ready;
    uint32_t loop_stops,loop_ends,turn_ends,turn_end_failures,loop_would_stop,absorbed_resumes,dropped_commands;
} wl3_turnflow_counters;
int wl3_combat_turnflow_active(void);
void wl3_combat_turnflow_read(wl3_turnflow_counters *out);
/* Local tests with DebugHooks only, else -1: the turn loop's stop after a fight's end writes its line and leaves the
 * loop to the base game. */
int wl3_combat_turnflow_debug_bypass(int bypass);
