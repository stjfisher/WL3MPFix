/* Compatibility entry point retained for the shipped ammo CPU regression tests. */
#include "patch.h"
#include "core/framework.h"
extern const wl3_patch wl3_ammo_patch;
wl3_patch_result wl3_apply_patches(HMODULE base,wl3_log_fn log) {
    wl3_plan plan;
    if(!wl3_prepare_patch(base,&wl3_ammo_patch,0,&plan,log)) return plan.match_count>1?WL3_PATCH_AMBIGUOUS:WL3_PATCH_NOT_FOUND;
    if(plan.already) {log("ammo fix already applied");return WL3_PATCH_ALREADY_APPLIED;}
    if(!wl3_commit(&plan,1,log))return WL3_PATCH_PROTECT_FAILED;
    log("ammo fix applied at RVA 0xEB0155");return WL3_PATCH_APPLIED;
}
