#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef enum { WL3_RRT_IDLE, WL3_RRT_ARMED, WL3_RRT_FIRED, WL3_RRT_HELD, WL3_RRT_AWAITING_REFILL } wl3_rrt_phase;
const char *wl3_rrt_phase_code(wl3_rrt_phase phase);
typedef enum { WL3_RRT_AT_UNEQUIP, WL3_RRT_AFTER_REFILL } wl3_rrt_mode;
const char *wl3_rrt_mode_code(wl3_rrt_mode mode);
typedef enum { WL3_RRT_THROW, WL3_RRT_BULLETLESS } wl3_rrt_kind;
const char *wl3_rrt_kind_code(wl3_rrt_kind kind);

#define WL3_RRT_FLIGHT_BOUND_MS 8000u
#define WL3_RRT_HOLD_BOUND_MS 5000u

/* The host refills only a slot whose stack the use-complete empties, so only a use of the slot's last item is armed. */
typedef struct {
    bool pc, usable_slot;
    int count;
} wl3_rrt_fire_facts;
typedef enum { WL3_RRT_FIRE_IGNORE, WL3_RRT_FIRE_RECORD, WL3_RRT_FIRE_NOT_LAST } wl3_rrt_fire;
wl3_rrt_fire wl3_rrt_on_fire(wl3_rrt_phase phase, const wl3_rrt_fire_facts *facts);
/* For a BULLETLESS arm. A ranged ability's use-complete comes from its bullet (a THROW's arm); a command this peer
 * dropped (queued false) brings no use-complete here. */
typedef enum {
    WL3_RRT_COMMAND_IGNORE,
    WL3_RRT_COMMAND_RECORD,
    WL3_RRT_COMMAND_NOT_LAST,
    WL3_RRT_COMMAND_RANGED,
    WL3_RRT_COMMAND_NOT_QUEUED
} wl3_rrt_command;
wl3_rrt_command wl3_rrt_on_command(wl3_rrt_phase phase, const wl3_rrt_fire_facts *facts, bool ranged, bool queued);

typedef enum { WL3_RRT_USE_RUN, WL3_RRT_USE_HOLD, WL3_RRT_USE_ELSEWHERE } wl3_rrt_use;
wl3_rrt_use wl3_rrt_on_use(wl3_rrt_phase phase, bool impact_of_armed_use, bool reaches_armed_item);

typedef enum { WL3_RRT_UNEQUIP_NONE, WL3_RRT_UNEQUIP_RELEASE, WL3_RRT_UNEQUIP_AWAIT_REFILL, WL3_RRT_UNEQUIP_FIRST, WL3_RRT_UNEQUIP_REFUSED } wl3_rrt_unequip;
wl3_rrt_unequip wl3_rrt_on_unequip(wl3_rrt_phase phase, wl3_rrt_mode mode, bool armed_slot, bool done);

typedef enum {
    WL3_RRT_RELEASE_UNEQUIP,
    WL3_RRT_RELEASE_REFILL,
    WL3_RRT_RELEASE_BOUND,
    WL3_RRT_RELEASE_LOAD,
    WL3_RRT_RELEASE_FIGHT_END,
    WL3_RRT_RELEASE_OFF
} wl3_rrt_release;
const char *wl3_rrt_release_code(wl3_rrt_release why);
typedef enum { WL3_RRT_DROP_LOAD, WL3_RRT_DROP_OFF, WL3_RRT_DROP_NO_USE } wl3_rrt_drop;

/* elapsed_ms: since the fire or the command while FIRED, since the hold while HELD or AWAITING_REFILL. refilled: the
 * user's ability now names an item in the armed slot other than the held one. */
typedef struct {
    uint64_t elapsed_ms;
    bool loading, fight_over, refilled;
} wl3_rrt_frame;
typedef enum {
    WL3_RRT_TICK_WAIT,
    WL3_RRT_TICK_RELEASE_REFILL,
    WL3_RRT_TICK_RELEASE_BOUND,
    WL3_RRT_TICK_RELEASE_LOAD,
    WL3_RRT_TICK_RELEASE_FIGHT_END,
    WL3_RRT_TICK_DROP_LOAD,
    WL3_RRT_TICK_DROP_NO_USE
} wl3_rrt_tick;
wl3_rrt_tick wl3_rrt_on_tick(wl3_rrt_phase phase, const wl3_rrt_frame *frame);

typedef enum { WL3_RRT_OFF_NONE, WL3_RRT_OFF_DISARM, WL3_RRT_OFF_RELEASE } wl3_rrt_off;
wl3_rrt_off wl3_rrt_on_off(wl3_rrt_phase phase);

typedef enum { WL3_RRT_RAN_HELD, WL3_RRT_RAN_OTHER, WL3_RRT_RAN_NOTHING, WL3_RRT_RAN_FAILED } wl3_rrt_ran;
wl3_rrt_ran wl3_rrt_ran_of(bool target_found, bool call_ran, bool target_is_held);

typedef struct {
    const char *peer, *uid, *name;
    uint32_t net;
    int slot;
    wl3_rrt_kind kind;
} wl3_rrt_who;
size_t wl3_rrt_format_armed(char *out, size_t cap, const char *peer, wl3_rrt_mode mode, wl3_rrt_kind kind);
size_t wl3_rrt_format_not_last(char *out, size_t cap, const wl3_rrt_who *who, int count);
size_t wl3_rrt_format_ranged(char *out, size_t cap, const wl3_rrt_who *who);
size_t wl3_rrt_format_not_queued(char *out, size_t cap, const wl3_rrt_who *who);
size_t wl3_rrt_format_fired(char *out, size_t cap, const wl3_rrt_who *who, wl3_rrt_mode mode);
size_t wl3_rrt_format_held(char *out, size_t cap, const wl3_rrt_who *who, wl3_rrt_mode mode);
size_t wl3_rrt_format_elsewhere(char *out, size_t cap, const wl3_rrt_who *who, const char *reached_uid);
size_t wl3_rrt_format_first(char *out, size_t cap, const wl3_rrt_who *who, const char *caller);
size_t wl3_rrt_format_refused(char *out, size_t cap, const wl3_rrt_who *who, const char *caller);
size_t wl3_rrt_format_awaiting(char *out, size_t cap, const wl3_rrt_who *who, const char *caller);
size_t wl3_rrt_format_released(char *out, size_t cap, const wl3_rrt_who *who, wl3_rrt_release why, const char *caller, uint64_t held_ms,
                               wl3_rrt_ran ran, const char *ran_uid);
size_t wl3_rrt_format_dropped(char *out, size_t cap, const wl3_rrt_who *who, wl3_rrt_phase phase, wl3_rrt_drop why);
