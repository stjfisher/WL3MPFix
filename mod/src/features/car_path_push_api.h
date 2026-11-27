#pragma once
#include "car_path_push_logic.h"

int wl3_cpush_debug_bypass(int on);
bool wl3_cpush_active(void);
void wl3_cpush_read(wl3_cpush_counts *out);
