#pragma once
#include "shot_timing_logic.h"

/* The game and Unity reads behind shot_timing's probe fields. Main thread only. Each read fails to its unread value
 * (-1, NULL or known false) for a missing object, a method or field offset that didn't bind, or a managed exception
 * (every call goes through il2cpp_runtime_invoke, which returns the exception), never to a crash. */

void wl3_shot_probe_bind(void);
bool wl3_shot_probe_fields_bound(void);
void wl3_shot_probe_anim(void *mob, wl3_shot_anim *out);
void wl3_shot_probe_pose(void *mob, wl3_shot_anim *out);
void wl3_shot_probe_view(void *mob, int *cull, int *visible, int *renderers);
wl3_shot_float wl3_shot_probe_facing(void *mob, void *attack_result);
wl3_shot_float wl3_shot_probe_aim_param(void *mob);
int wl3_shot_probe_in_cover(void *mob);
int wl3_shot_probe_param(void *mob, wl3_shot_param param);
int wl3_shot_probe_manager_param(void *manager, wl3_shot_param param);
void *wl3_shot_probe_manager_mob(void *manager);
int wl3_shot_probe_is_crouched(void *mob);
/* Mob.combatZone and Mob.currentSquare non-null (the fields, not Unity's destroyed-object test). */
int wl3_shot_probe_has_zone(void *mob);
int wl3_shot_probe_has_square(void *mob);
int wl3_shot_probe_action_state(void *mob);
/* blockedByDoingAction from a look-at RPC's NetworkReader, positioned at its first argument. */
int wl3_shot_probe_look_blocked(void *reader);
/* SetReadyStateMachine's state to write, and its cached mob (NULL until an OnStateEnter has looked it up). */
int wl3_shot_probe_ready_state(void *behaviour);
void *wl3_shot_probe_ready_mob(void *behaviour);
