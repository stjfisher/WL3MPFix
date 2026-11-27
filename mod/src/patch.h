// Locating and applying the Wasteland 3 multiplayer fixes inside a loaded GameAssembly.dll image.
#pragma once
#include "core/framework.h"



typedef enum {
    WL3_PATCH_APPLIED = 0,
    WL3_PATCH_ALREADY_APPLIED,
    WL3_PATCH_NOT_FOUND,      // code doesn't match this game build; nothing was changed
    WL3_PATCH_AMBIGUOUS,      // pattern matched more than once; nothing was changed
    WL3_PATCH_PROTECT_FAILED,
} wl3_patch_result;

// Applies every fix to the module mapped at `base`. Returns the worst result.
wl3_patch_result wl3_apply_patches(HMODULE base, wl3_log_fn log);
