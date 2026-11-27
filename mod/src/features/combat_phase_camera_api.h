#pragma once
#include "combat_phase_camera_logic.h"
#include <stdbool.h>
#include <stdint.h>

/* combat_phase_camera's sites, counters and local-test switches. */
typedef enum {
    WL3_CAM_SITE_WALK,
    WL3_CAM_SITE_WALK_CAR,
    WL3_CAM_SITE_AMBUSH,
    WL3_CAM_SITE_FRAME,
    WL3_CAM_SITE_PERCEIVED,
    WL3_CAM_SITE_TRIGGER, /* the first site that isn't a gate; the gates are the sites before it */
    WL3_CAM_SITE_PREPHASE_FOLLOW,
    WL3_CAM_SITES
} wl3_cam_site;
typedef struct {
    unsigned refused[WL3_CAM_SITES];
    unsigned bypassed[WL3_CAM_SITES];
    unsigned paced;
    unsigned strike_windows, framing_done, framing_skipped;
} wl3_cam_counters;
const char *wl3_cam_site_name(wl3_cam_site site);
/* A NetworkBehaviour's net id through its cached NetworkIdentity, or 0 before anything has asked for it. */
uint32_t wl3_cam_net_id(void *behaviour);
int wl3_cam_faction_of(void *object);
int wl3_combat_phase_camera_active(void);
/* Milliseconds for which get_IsFramingFinished's base answer has been false on this peer since launch
 * (wl3_cam_wait_clock), so the difference of two readings is the camera's framing wait between them; while the feature
 * isn't active, returns 0, *out untouched. */
int wl3_combat_phase_camera_framing_wait_ms(uint64_t *out);
/* Told at each AIAction_Attack.Update call the no-wait rule answered done while this peer's camera was still framing (the
 * base answer false), with that call's attack. One observer: another is refused (0); the same one again and NULL are
 * taken. */
typedef void (*wl3_cam_skip_observer)(void *attack);
int wl3_combat_phase_camera_set_skip_observer(wl3_cam_skip_observer observer);
void wl3_combat_phase_camera_read(wl3_cam_counters *out);
/* Local tests only (--wl3-local-test and DebugHooks=1); -1 refused. bypass (-1 asks): this peer's sites run the base
 * game's camera and count what they'd refuse. arm (-1 asks) with pace_ms, the paced arm's hold: what refusing another
 * player's framing does (wl3_cam_arm). triggers_anywhere (-1 asks): the trigger rule applies with no phase too. */
int wl3_combat_phase_camera_debug_bypass(int on);
int wl3_combat_phase_camera_debug_arm(int arm, unsigned pace_ms);
int wl3_combat_phase_camera_debug_triggers_anywhere(int on);
unsigned wl3_combat_phase_camera_pace_ms(void);
