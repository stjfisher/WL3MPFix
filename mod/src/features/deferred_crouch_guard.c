/* deferred_crouch_guard: the deferred MobAnimManager.Crouch doesn't run for a character no longer crouched
 * (docs/COMBAT.md, "A shot's timing on each peer"). MobAnimManager.SetAnimationController(RuntimeAnimatorController,
 * bool) schedules Crouch 10 ms of real time ahead while the character is crouched, then, in a fight on a grid square,
 * ends with Mob.AdjustToCover, whose cover branch uncrouches it. The base game's deferred Crouch then raises combatCrouch
 * on the standing character, and every later SetUncrouched returns early (isCrouched already 0), so the bool stays up
 * and each cover-ready step from the crouched combat stance times out. A copy with no grid square at that call runs its
 * deferred Crouch while the character is still crouched, which is unchanged. Every peer, every player count, every
 * character (flags 0): each copy runs the race locally, and nothing goes on the wire. */
#include "../core/framework.h"
#include "../core/il2cpp.h"
#include "anim_crouch_api.h"
#include "combat_turnlog_logic.h"
#include "deferred_crouch_guard_logic.h"
#include "ui_api.h"

#define F(t, p, o) (*(t *)((unsigned char *)(p) + (o)))
#define DCG_ANIM_MOB 0x50u
#define DCG_MOB_IS_CROUCHED 0x228u

static wl3_feature deferred_crouch_guard;
static const MethodInfo *dcg_netid_m;
static wl3_turnlog_rate dcg_rate;
static unsigned dcg_skipped;
static uint64_t dcg_tick_ms(void) { return GetTickCount64(); }
static uint64_t (*dcg_clock_ms)(void) = dcg_tick_ms;

static uint32_t dcg_net_of(void *mob) {
    void *boxed = NULL, *value;
    if (!wl3_ui_invoke_quiet(dcg_netid_m, mob, NULL, &boxed)) return 0u;
    value = wl3_ui_unbox(boxed);
    return value ? *(uint32_t *)value : 0u;
}
static void dcg_log_skip(void *mob) {
    unsigned dropped = 0;
    wl3_turnlog_verdict verdict = wl3_turnlog_rate_take(&dcg_rate, dcg_clock_ms(), &dropped);
    if (verdict == WL3_TURNLOG_DROP) return;
    if (dropped) wl3_log("deferred_crouch_guard: %u lines were dropped by the rate limit", dropped);
    wl3_log("deferred_crouch_guard: net=%u: the deferred MobAnimManager.Crouch didn't run, as Mob.isCrouched is 0 (%u skipped on this peer)",
            dcg_net_of(mob), dcg_skipped);
    if (verdict == WL3_TURNLOG_WRITE_LAST) wl3_log("deferred_crouch_guard: the lines reach their limit after this one");
}
static bool dcg_guard(void *manager, uint32_t caller_rva) {
    void *mob = manager && wl3_feature_active(&deferred_crouch_guard) ? F(void *, manager, DCG_ANIM_MOB) : NULL;
    if (!mob || !wl3_dcg_skips(caller_rva, F(bool, mob, DCG_MOB_IS_CROUCHED))) return false;
    ++dcg_skipped;
    dcg_log_skip(mob);
    return true;
}

static int dcg_post(void) {
    if (!wl3_anim_crouch_set_guard(dcg_guard)) {
        wl3_log("deferred_crouch_guard post_init FAIL: anim_crouch_api's guard is another feature's; the base game's deferred Crouch kept");
        return 0;
    }
    dcg_netid_m = wl3_method(wl3_class("UnityEngine.Networking", "NetworkBehaviour"), "get_netId", 0);
    if (!dcg_netid_m) wl3_log("deferred_crouch_guard: NetworkBehaviour.get_netId didn't bind, so its lines read net=0");
    wl3_log("deferred_crouch_guard ready: the deferred MobAnimManager.Crouch runs only while its character is crouched, on every peer; "
            "each skip an info line (a %u-line burst, one line per %u ms after it, at most %u)",
            WL3_TURNLOG_BURST, WL3_TURNLOG_REFILL_MS, WL3_TURNLOG_TOTAL);
    return 1;
}
static const wl3_offset_check dcg_offsets[] = {
    {"", "MobAnimManager", "mob", DCG_ANIM_MOB},
    {"", "Mob", "isCrouched", DCG_MOB_IS_CROUCHED},
};
static const char *const dcg_deps[] = {"anim_crouch_api", "ui_api"};
static wl3_feature deferred_crouch_guard = {"deferred_crouch_guard", 0, NULL, 0, NULL, 0, dcg_offsets, WL3_COUNT(dcg_offsets), dcg_post, dcg_deps,
                                            WL3_COUNT(dcg_deps), 0, 0};
WL3_REGISTER(deferred_crouch_guard);
