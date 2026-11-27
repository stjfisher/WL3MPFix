#pragma once
#include <stdbool.h>
#include <stdint.h>

/* MobAnimManager.Crouch, which raises the Animator's combatCrouch bool, on every peer for every MobAnimManager, through
 * this feature's entry hook. Its callers are Mob.SetCrouched's call and the deferred Crouch: a delegate that
 * MobAnimManager.SetAnimationController(RuntimeAnimatorController, bool) schedules and LifeCycleManager.LateUpdate runs
 * through System.Action.Invoke. caller_rva is the call's return address as an RVA (0 outside GameAssembly.dll).
 *
 * One guard and one observer, main thread; a second of either is refused (false), and NULL clears it. The guard answers
 * true to skip a call, which Crouch then doesn't run. The observer gets each call and runs it once through
 * wl3_anim_crouch_run, so it can read the character before and after; a call the observer didn't run is run after it. */
typedef struct wl3_anim_crouch_call wl3_anim_crouch_call;
typedef bool (*wl3_anim_crouch_guard)(void *manager, uint32_t caller_rva);
typedef void (*wl3_anim_crouch_observer)(void *manager, uint32_t caller_rva, wl3_anim_crouch_call *call);
bool wl3_anim_crouch_set_guard(wl3_anim_crouch_guard guard);
bool wl3_anim_crouch_set_observer(wl3_anim_crouch_observer observer);
/* Crouch with the call's own arguments unless the guard skips it; true when it ran. A call runs once: a later run
 * answers as the first did. */
bool wl3_anim_crouch_run(wl3_anim_crouch_call *call);

/* The return addresses of the four indirect calls in System.Action.Invoke (RVA 0x8E5190), through which a delegate on a
 * class method runs: a call returning to one of them came through a delegate (an interface method's delegate returns
 * to 0x8E5284 or 0x8E52CC instead, after the tail-jumping dispatch helpers; Crouch and Uncrouch aren't interface
 * methods). That body is the folded Invoke of 32
 * no-argument, no-result delegate types (re/allmethods.tsv), UnityEngine.Events.UnityAction among them, so a call from
 * any of those counts too. */
#define WL3_ACTION_INVOKE_CALLS 4u
static const uint32_t wl3_action_invoke_returns[WL3_ACTION_INVOKE_CALLS] = {0x8E522Au, 0x8E52ACu, 0x8E52E5u, 0x8E52EFu};
static inline bool wl3_through_action_invoke(uint32_t caller_rva) {
    for (unsigned i = 0; i < WL3_ACTION_INVOKE_CALLS; ++i)
        if (wl3_action_invoke_returns[i] == caller_rva) return true;
    return false;
}
