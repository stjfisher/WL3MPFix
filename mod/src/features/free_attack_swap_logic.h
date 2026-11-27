#pragma once
#include <stdbool.h>

/* A weapon switch's arrival on a peer (Equipment.OnClientSwapPrimaryAndSecondaryWeapons, which only
 * Equipment.RpcSwapPrimaryAndSecondaryWeapons and its invoker call, so every peer runs it in the order of the host's
 * RPCs): a swap it accepts ends Draw!'s free attack, which PerkInstance_QuickDraw.OnSwitchWeapon clears at the swap's
 * EventInfo_WeaponsSwapped. In a fight with no window open that event comes only after the holster animation, at each
 * copy's own moment; the free attack is cleared at the arrival instead. */
typedef enum { WL3_FAS_NOT_PC, WL3_FAS_REFUSED, WL3_FAS_NO_FREE_ATTACK, WL3_FAS_CLEAR } wl3_fas_verdict;
/* free_attack: Pc.nextAttackFree after the call, already cleared when the swap ran at once. */
wl3_fas_verdict wl3_fas_after_swap(bool pc, bool accepted, bool free_attack);
const char *wl3_fas_verdict_name(wl3_fas_verdict v);
