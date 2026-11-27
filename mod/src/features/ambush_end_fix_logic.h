#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef enum { WL3_AEF_SHUTDOWN_RUN, WL3_AEF_SHUTDOWN_SKIP } wl3_aef_shutdown;
wl3_aef_shutdown wl3_aef_shutdown_step(bool active, bool has_mob);

/* The return address of AIAction_Ambush.OnServerUpdate's own Shutdown call, in the branch it takes when the action's mob
 * has no fight (Mob.combatZone null or destroyed); that call leaves the action listed. */
#define WL3_AEF_RET_NO_FIGHT 0xEAC35Eu
bool wl3_aef_names_no_fight(bool active, bool has_mob, uint32_t caller_rva);

const char *wl3_aef_caller_name(uint32_t return_rva);

typedef struct {
    const char *name;
    uint32_t net;
    int32_t action_state;
    bool in_combat, chain, last;
} wl3_aef_who;
size_t wl3_aef_format_no_fight(char *out, size_t cap, const wl3_aef_who *who);
size_t wl3_aef_format_skipped(char *out, size_t cap, const char *klass, uint32_t caller_rva, unsigned count, bool last);
