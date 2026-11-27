#pragma once
#include <stdbool.h>
#include <stdint.h>

/* Local-test read-out, switch and placement for combat_move_sync. Main thread only. */
typedef struct {
    bool known, pending, position_only, held, down, warped, ap_pending, ap_held;
    uint32_t count, pending_count, held_count, ap_held_count;
    int ap_held_ap;
    uint64_t held_ms;
} wl3_ms_info;
bool wl3_move_sync_query(uint32_t net, wl3_ms_info *out);
bool wl3_move_sync_applying(void);
/* Off: this peer drops every correction and AP push it would apply (the live negative control). */
void wl3_move_sync_set_applying(bool on);
/* The apply's placement of this peer's copy of a mob on pos (the Kodiak's footprint included); false when the warp
 * didn't run. */
bool wl3_move_sync_place(void *mob, const float pos[3]);

/* The body of a NetworkAI command RPC that queues an AIAction_Attack (RpcCommandAttack, the area, melee-walk, ability,
 * item and spawn commands), on every peer for a party character, after this feature has counted it (count: the
 * character's RPC count, 0 when the count doesn't run: below MaxPlayers 3). The observer runs the body once through
 * wl3_move_sync_run_command, so it can read the character before and after; a body the observer didn't run is run after
 * it. One observer: a second one is refused (false); NULL clears it. Main thread. */
typedef struct wl3_ms_command_call wl3_ms_command_call;
typedef void (*wl3_ms_command_observer)(void *mob, uint32_t net, uint32_t count, const char *rpc, wl3_ms_command_call *call);
bool wl3_move_sync_set_command_observer(wl3_ms_command_observer observer);
void wl3_move_sync_run_command(wl3_ms_command_call *call);

/* NetworkAI.RpcCommandLookAtPosition, which its invoker inlines, on every peer for a party character, after this
 * feature has counted it and before the body runs: its NetworkReader is still at the first argument. count as for the
 * command observer. One observer: a second one is refused (false); NULL clears it. Main thread. */
typedef void (*wl3_ms_look_observer)(void *mob, uint32_t net, uint32_t count, void *reader);
bool wl3_move_sync_set_look_observer(wl3_ms_look_observer observer);

/* NetworkAI.RpcCommandCrouch (crouch true) and RpcCommandUncrouch, which their invokers inline, on every peer for a party
 * character, after this feature has counted them and before the body runs. count as for the command observer. One
 * observer: a second one is refused (false); NULL clears it. Main thread. */
typedef void (*wl3_ms_crouch_observer)(void *mob, uint32_t net, uint32_t count, bool crouch);
bool wl3_move_sync_set_crouch_observer(wl3_ms_crouch_observer observer);

/* Every peer, after each AIBehaviour_PcCombat.AiUpdate (the original has run), while combat_move_sync is active, in every
 * player count, with that AI. One observer: a second one is refused (false); NULL clears it. Main thread. */
typedef void (*wl3_ms_ai_update_observer)(void *aib);
bool wl3_move_sync_set_ai_update_observer(wl3_ms_ai_update_observer observer);

/* When this peer ran that character's counted RPC number count (GetTickCount64 ms): false when it isn't among the last
 * WL3_MS_RECENT counted here, the window wl3_ms_on_arrival's staleness rule reads. Main thread. */
bool wl3_move_sync_ran_at(uint32_t net, uint32_t count, uint64_t *ms);

/* True when the host's AP push decides this copy's AP: this peer is a guest running combat_move_sync_3p, and mob is a
 * Pc standing in a fight whose phase runs here under its own combat AI (AIBehaviour_PcCombat; the host arms no push for
 * one under another). Then net is its network id, count its RPC count and taken the count of the last AP push it took
 * (0 with none). Main thread; a managed call. */
typedef struct {
    uint32_t net, count, taken;
} wl3_ms_ap_answer;
bool wl3_move_sync_ap_answer(void *mob, wl3_ms_ap_answer *out);
/* The count of the last AP push net took here, 0 with none; reads the record only. Main thread. */
uint32_t wl3_move_sync_ap_taken(uint32_t net);
/* False when no AP push can decide a copy's AP here (the host, single player, combat_move_sync_3p off), with no managed
 * call. */
bool wl3_move_sync_ap_pushes_here(void);
