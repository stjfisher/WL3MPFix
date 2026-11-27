#pragma once
#include "car_path_probe.h"

/* Main thread. The last GenerateClosed car_path_trace saw for the zone's closed set; not known when it saw none there. */
wl3_cpg_built wl3_car_path_last_build(const void *zone);
