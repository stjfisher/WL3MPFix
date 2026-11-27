#pragma once
/* t57-door-vision2: local-test A/B switch for the destroyed-obstacle fog resample in door_vision.c.
   on=1 bypasses it, on=0 restores it, on<0 only queries. Returns the current state. Main thread; used only by
   the WL3_DEBUG_ONLY|WL3_LOCAL_ONLY t57_debugcmd. Default 0 (fix active) in every session. */
int wl3_door_vision_test_bypass(int on);
/* Called after every TargetableDoor.RefreshBlockers while door_vision is active: the obstacle's vision blockers were
 * switched (Die_Client on every peer, LoadData, OnStartClient). One observer; main thread. */
typedef void (*wl3_door_vision_blockers_fn)(void *obstacle);
void wl3_door_vision_set_blockers_observer(wl3_door_vision_blockers_fn observer);
/* Called with the door after every InteractableDoor.OnSceneStart while door_vision is active. One observer; main
 * thread. */
typedef void (*wl3_door_vision_scene_fn)(void *door);
void wl3_door_vision_set_scene_observer(wl3_door_vision_scene_fn observer);
