#pragma once
#include "framework.h"
/* Startup-only; hashes the loaded module's file, outside DllMain/loader lock.
   No cached success and no production override. All registry installation paths use this gate. */
int wl3_image_supported(HMODULE module,wl3_log_fn log);
