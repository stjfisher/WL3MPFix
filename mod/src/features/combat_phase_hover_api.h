#pragma once
#include "combat_phase_logic.h"

/* This peer's view of zone's phase changed (view NULL or not running: the phase ended here). */
void wl3_combat_phase_hover_view(void *zone, const wl3_phase *view);
/* The fight with that network id is dropped; zone may be freed after the call. */
void wl3_combat_phase_hover_forget(void *zone, uint32_t net_id);
