#pragma once
#include <stdint.h>
/* statusfx_fix (t33-statusfx): a deferred Mob.ApplyExistingStatusEffects that fires after its
 * mob was destroyed no longer throws a NullReferenceException every frame on the host. */
typedef struct {
    uint64_t calls;     /* hooked calls seen while the feature was active (server and client) */
    uint64_t dropped;   /* calls dropped because the mob's StatusEffects component was destroyed */
    uint64_t dropped_alive; /* of those, calls whose Mob still had a native object (design step pending) */
} wl3_statusfx_counters;

/* Pure rule (shared with mod/test/test_statusfx.c). Nonzero when the deferred call must be
 * dropped: the server would run it (vanilla returns at once on a client), the mob has a
 * StatusEffects component, that component's serialized back-reference StatusEffects.mob has been
 * cleared (only StatusEffects.OnDestroy does that), and either Mob.designEffectsToApply is still
 * pending or the Mob's native object is gone (UnityEngine.Object.m_CachedPtr == 0). With the design
 * step pending, vanilla StatusEffects.ApplyDesignStatusEffects raises an NRE before applying
 * anything and designEffectsToApply stays set, so LifeCycleManager re-invokes the call every frame.
 * A live mob with nothing pending is left to vanilla. */
int wl3_statusfx_should_drop(int is_server,const void *status_effects,const void *status_effects_mob,
                             const void *design_effects,int native_alive);

int wl3_statusfx_active(void);
void wl3_statusfx_read(wl3_statusfx_counters *out);
/* Local-test diagnostics only (refused unless DebugHooks=1 and --wl3-local-test):
 * bypass=1 restores the vanilla call for a before/after proof (bypass<0 leaves it unchanged);
 * reset>0 clears the counters. */
int wl3_statusfx_debug(int bypass,int reset);
int wl3_statusfx_bypassed(void);
