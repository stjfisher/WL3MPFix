#pragma once
#include <stdbool.h>

/* Main thread. Hazard.Expire calls this session on a non-trail hazard with no collider that skipped that step and
 * returned (hazard_expire_log's skips), whether or not their line was written. */
unsigned wl3_hzx_missing_count(void);
bool wl3_hzx_fix_active(void);
bool wl3_hzx_log_active(void);
