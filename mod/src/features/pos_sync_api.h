#pragma once
/* t64-pos-sync: local-test A/B switches for pos_sync.c, used only by the WL3_DEBUG_ONLY|WL3_LOCAL_ONLY t64_debugcmd.
   epoch_check: 1 = t64 warp-epoch rules (default in every session), 0 = rc13 report/receive rules, <0 = query only.
   delay_ms: hold this peer's outgoing position reports for that many ms (simulated network latency, max 10000),
   0 = off (default), <0 = query only. Returns (epoch_check ? 1 : 0) | (delay_ms << 1). Main thread only. */
int wl3_pos_sync_test(int epoch_check, int delay_ms);
#include <stdint.h>
/* Local-test read-out of pos_sync state for one PC netId (tracked=0 when this peer has no track for it) plus the
   session totals. Returns 1 when pos_sync is active. */
typedef struct { uint32_t epoch; int pending, idle, tracked, transport; unsigned long corrections, drops, reports; } wl3_pos_sync_info;
/* transport: 3 = MaxPlayers=3 netmsg, 2 = MaxPlayers=2 public UNET to a proven-modded peer, 0 = off */
int wl3_pos_sync_query(uint32_t net, wl3_pos_sync_info *out);
/* Called on every peer after the game has applied a scripted warp (Mob.OnWarpToLocation) to that mob, whatever pos_sync
 * itself tracks, while pos_sync is active. One observer; NULL clears it. Main thread. */
typedef void (*wl3_pos_sync_warp_observer)(void *mob);
void wl3_pos_sync_set_warp_observer(wl3_pos_sync_warp_observer observer);
