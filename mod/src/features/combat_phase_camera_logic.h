#pragma once
#include <stdbool.h>
#include <stdint.h>

/* Your camera during a shared player phase: it moves for your own characters' actions only. Each rule answers for one
 * camera move another unit's action would make on this peer: run it as the base game does, or refuse it. A unit's
 * owner is the player whose faction a PC of a player faction has (a PC, the Kodiak, a companion); every other unit,
 * a turret included, has none. */
#define WL3_CAM_NO_OWNER (-1)
/* present is false for no unit and for a Targetable that isn't a Mob. */
typedef struct {
    bool present;
    bool pc;
    int faction;
} wl3_cam_unit;
int wl3_cam_owner(wl3_cam_unit unit);

typedef enum { WL3_CAM_BASE, WL3_CAM_REFUSE, WL3_CAM_REFUSE_PACED } wl3_cam_verdict;
const char *wl3_cam_verdict_name(wl3_cam_verdict verdict);

/* A camera move that follows one unit. phase: a phase runs in that unit's fight on this peer. */
wl3_cam_verdict wl3_cam_follow(bool phase, int local, wl3_cam_unit unit);

/* Which CameraManager field holds what the camera follows: in Follow as FollowUpdate reads it (followMob while
 * isFollowingMob, else followObj while isFollowingObject), and in Snap what SnapUpdate hands over to once the snap ends:
 * pcSubject while centerOnPc is set (SnapOnPc sets both; for the Kodiak the hand-over follows pcSubject's GameObject),
 * else followMob, else followObj, a GameObject followed as an object. A has_ field is the game's own test of the
 * reference, so a destroyed Unity object counts as none. */
typedef enum {
    WL3_CAM_STATE_SNAP = 0,
    WL3_CAM_STATE_FOLLOW = 1,
    WL3_CAM_STATE_COMBAT_FRAME = 2,
    WL3_CAM_STATE_FREE_LOOK = 3,
    WL3_CAM_STATE_TRANSITIONING = 4
} wl3_cam_state; /* CameraManager.CameraState (dump.cs) */
typedef enum { WL3_CAM_FOLLOWS_NOTHING, WL3_CAM_FOLLOWS_MOB, WL3_CAM_FOLLOWS_OBJECT, WL3_CAM_FOLLOWS_SUBJECT } wl3_cam_follows;
typedef struct {
    int state;
    bool following_mob, following_object, has_mob, has_object, has_center;
} wl3_cam_follow_fields;
wl3_cam_follows wl3_cam_followed(wl3_cam_follow_fields camera);

/* Whose characters an attack's units include, accumulated one unit at a time (zero-initialised: nobody's). */
typedef struct {
    bool yours, others;
} wl3_cam_involved;
wl3_cam_involved wl3_cam_involve(wl3_cam_involved involved, int local, wl3_cam_unit unit);

/* What refusing the framing of other players' attacks does, a local-test switch (RULE by default): RULE refuses on
 * every peer; GUESTS lets the host frame them as the base game does; PACED refuses on every peer and has the host hold
 * its own copy of the attack as long as a framing would (WL3_CAM_REFUSE_PACED on the host); OFF never refuses. */
typedef enum { WL3_CAM_ARM_RULE, WL3_CAM_ARM_GUESTS, WL3_CAM_ARM_PACED, WL3_CAM_ARM_OFF, WL3_CAM_ARMS } wl3_cam_arm;
const char *wl3_cam_arm_name(wl3_cam_arm arm);
/* An attack's framing (AIAction_Attack.Activate) while a phase runs in the attacker's fight on this peer; targets:
 * the attack's target and every unit its area lists hold. */
wl3_cam_verdict wl3_cam_frame(int local, wl3_cam_arm arm, wl3_cam_unit attacker, wl3_cam_involved targets);

/* CameraManager.get_IsFramingFinished on this peer. A ranged attack waits in AIAction_Attack.Update while this peer's
 * camera has a framing in progress, and the bullets come from the host's copy alone, so a copy that waits for its own
 * camera plays its shot out of step with the bullets. While a precision-strike window is open the camera can't finish a
 * framing (CameraManager.Update returns before its state machine while the gameplay camera isn't live). */
typedef enum { WL3_CAM_FRAMING_BASE, WL3_CAM_FRAMING_DONE, WL3_CAM_FRAMING_HELD, WL3_CAM_FRAMING_NO_WAIT } wl3_cam_framing;
typedef struct {
    int local;
    bool strike_window, selected_in_phase;
    bool pacing;          /* the paced arm's hold */
    bool attack_in_phase; /* the call is AIAction_Attack.Update's, for an attack in a fight whose phase runs on this peer */
} wl3_cam_framing_facts;
wl3_cam_framing wl3_cam_framing_finished(wl3_cam_framing_facts facts);

/* get_IsFramingFinished's base answer is known only at its calls, so a run of false answers counts from its first false
 * call to the next call that isn't one, an answer this feature gives in the base game's place included
 * (wl3_cam_wait_close; zero-initialised: no run). */
typedef struct {
    uint64_t closed_ms, open_since_ms;
    bool open;
} wl3_cam_wait_clock;
void wl3_cam_wait_sample(wl3_cam_wait_clock *c, bool base_false, uint64_t now_ms);
void wl3_cam_wait_close(wl3_cam_wait_clock *c, uint64_t now_ms);
uint64_t wl3_cam_wait_ms(const wl3_cam_wait_clock *c, uint64_t now_ms);
