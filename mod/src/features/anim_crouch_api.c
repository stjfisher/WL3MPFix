/* anim_crouch_api: the one entry hook on MobAnimManager.Crouch, with a guard slot and an observer slot
 * (anim_crouch_api.h). The framework's overlap check refuses a second hook on one site, so the guard and the observer
 * share this one, and it is a feature of its own so that each of them keeps working while the other's feature is off or
 * has failed. */
#include "../core/framework.h"
#include "../core/il2cpp.h"
#include "anim_crouch_api.h"
#include <intrin.h>
#pragma intrinsic(_ReturnAddress)

typedef void (*anim_crouch_fn)(void *manager, const MethodInfo *m);
struct wl3_anim_crouch_call {
    void *manager;
    const MethodInfo *m;
    uint32_t caller_rva;
    bool done, ran;
};
static wl3_feature anim_crouch_api;
static anim_crouch_fn anim_crouch_original;
static wl3_anim_crouch_guard anim_crouch_guard_slot;
static wl3_anim_crouch_observer anim_crouch_observer_slot;

bool wl3_anim_crouch_set_guard(wl3_anim_crouch_guard guard) {
    if (guard && anim_crouch_guard_slot && anim_crouch_guard_slot != guard) return false;
    anim_crouch_guard_slot = guard;
    return true;
}
bool wl3_anim_crouch_set_observer(wl3_anim_crouch_observer observer) {
    if (observer && anim_crouch_observer_slot && anim_crouch_observer_slot != observer) return false;
    anim_crouch_observer_slot = observer;
    return true;
}
bool wl3_anim_crouch_run(wl3_anim_crouch_call *call) {
    if (!call->done) {
        call->done = true;
        call->ran = !(anim_crouch_guard_slot && anim_crouch_guard_slot(call->manager, call->caller_rva));
        if (call->ran) anim_crouch_original(call->manager, call->m);
    }
    return call->ran;
}
static void anim_crouch_detour(void *manager, const MethodInfo *m) {
    wl3_anim_crouch_call call = {manager, m, wl3_rva_of(_ReturnAddress()), false, false};
    if (!wl3_feature_active(&anim_crouch_api)) {
        anim_crouch_original(manager, m);
        return;
    }
    if (anim_crouch_observer_slot) anim_crouch_observer_slot(manager, call.caller_rva, &call);
    (void)wl3_anim_crouch_run(&call);
}

/* MobAnimManager$$Crouch RVA 0xAB9D80, a hookgen.py window, exact, no relative operand in the stolen bytes, found once
 * in the image: sub rsp,28h / mov rax,[rcx+18h] (8 stolen) / test rax,rax / je / mov rcx,[rcx+60h] / test rcx,rcx / je /
 * mov edx,[rax+60h] / xor r9d,r9d / mov r8b,1 (31 bytes, as the first 28 are also Uncrouch's), then the tail jump to
 * Animator.SetBool: the method is SetBool(animator, animParams.combatCrouch, true), or the null-reference raise with no
 * animParams or animator. Not virtual; its one direct call is Mob.SetCrouched's (0x18082FD2A), and the deferred Crouch's
 * delegate calls the entry through System.Action.Invoke. */
static const unsigned char anim_crouch_bytes[] = {0x48, 0x83, 0xec, 0x28, 0x48, 0x8b, 0x41, 0x18, 0x48, 0x85, 0xc0, 0x74, 0x1b, 0x48, 0x8b, 0x49,
                                                  0x60, 0x48, 0x85, 0xc9, 0x74, 0x12, 0x8b, 0x50, 0x60, 0x45, 0x33, 0xc9, 0x41, 0xb0, 0x01};
static const wl3_hook anim_crouch_hooks[] = {
    {{"MobAnimManager$$Crouch", 0xAB9D80, anim_crouch_bytes, NULL, sizeof(anim_crouch_bytes), NULL, 0}, 8, (void *)anim_crouch_detour,
     &anim_crouch_original},
};
static wl3_feature anim_crouch_api = {"anim_crouch_api", 0, NULL, 0, anim_crouch_hooks, WL3_COUNT(anim_crouch_hooks), NULL, 0, NULL, NULL, 0, 0, 0};
WL3_REGISTER(anim_crouch_api);
