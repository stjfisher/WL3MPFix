#include "refill_race_trigger_logic.h"
#include <stdio.h>

const char *wl3_rrt_phase_code(wl3_rrt_phase phase) {
    switch (phase) {
    case WL3_RRT_IDLE: return "idle";
    case WL3_RRT_ARMED: return "armed";
    case WL3_RRT_FIRED: return "fired";
    case WL3_RRT_HELD: return "held";
    case WL3_RRT_AWAITING_REFILL: return "awaiting_refill";
    }
    return "?";
}
const char *wl3_rrt_mode_code(wl3_rrt_mode mode) {
    switch (mode) {
    case WL3_RRT_AT_UNEQUIP: return "unequip";
    case WL3_RRT_AFTER_REFILL: return "after_refill";
    }
    return "?";
}

const char *wl3_rrt_kind_code(wl3_rrt_kind kind) {
    switch (kind) {
    case WL3_RRT_THROW: return "throw";
    case WL3_RRT_BULLETLESS: return "bulletless";
    }
    return "?";
}

wl3_rrt_fire wl3_rrt_on_fire(wl3_rrt_phase phase, const wl3_rrt_fire_facts *f) {
    if (phase != WL3_RRT_ARMED || !f || !f->pc || !f->usable_slot) return WL3_RRT_FIRE_IGNORE;
    return f->count == 1 ? WL3_RRT_FIRE_RECORD : WL3_RRT_FIRE_NOT_LAST;
}
wl3_rrt_command wl3_rrt_on_command(wl3_rrt_phase phase, const wl3_rrt_fire_facts *f, bool ranged, bool queued) {
    if (phase != WL3_RRT_ARMED || !f || !f->pc || !f->usable_slot) return WL3_RRT_COMMAND_IGNORE;
    if (ranged) return WL3_RRT_COMMAND_RANGED;
    if (f->count != 1) return WL3_RRT_COMMAND_NOT_LAST;
    return queued ? WL3_RRT_COMMAND_RECORD : WL3_RRT_COMMAND_NOT_QUEUED;
}

wl3_rrt_use wl3_rrt_on_use(wl3_rrt_phase phase, bool impact_of_armed_use, bool reaches_armed_item) {
    if (phase != WL3_RRT_FIRED || !impact_of_armed_use) return WL3_RRT_USE_RUN;
    return reaches_armed_item ? WL3_RRT_USE_HOLD : WL3_RRT_USE_ELSEWHERE;
}

wl3_rrt_unequip wl3_rrt_on_unequip(wl3_rrt_phase phase, wl3_rrt_mode mode, bool armed_slot, bool done) {
    if (!armed_slot || (phase != WL3_RRT_FIRED && phase != WL3_RRT_HELD)) return WL3_RRT_UNEQUIP_NONE;
    if (!done) return WL3_RRT_UNEQUIP_REFUSED;
    if (phase == WL3_RRT_FIRED) return WL3_RRT_UNEQUIP_FIRST;
    return mode == WL3_RRT_AFTER_REFILL ? WL3_RRT_UNEQUIP_AWAIT_REFILL : WL3_RRT_UNEQUIP_RELEASE;
}

const char *wl3_rrt_release_code(wl3_rrt_release why) {
    switch (why) {
    case WL3_RRT_RELEASE_UNEQUIP: return "unequip";
    case WL3_RRT_RELEASE_REFILL: return "refill";
    case WL3_RRT_RELEASE_BOUND: return "bound";
    case WL3_RRT_RELEASE_LOAD: return "load";
    case WL3_RRT_RELEASE_FIGHT_END: return "fight_end";
    case WL3_RRT_RELEASE_OFF: return "off";
    }
    return "?";
}

wl3_rrt_tick wl3_rrt_on_tick(wl3_rrt_phase phase, const wl3_rrt_frame *f) {
    if (!f) return WL3_RRT_TICK_WAIT;
    switch (phase) {
    case WL3_RRT_IDLE: break;
    case WL3_RRT_ARMED:
        if (f->loading) return WL3_RRT_TICK_DROP_LOAD;
        break;
    case WL3_RRT_FIRED:
        if (f->loading) return WL3_RRT_TICK_DROP_LOAD;
        if (f->elapsed_ms > WL3_RRT_FLIGHT_BOUND_MS) return WL3_RRT_TICK_DROP_NO_USE;
        break;
    case WL3_RRT_HELD:
    case WL3_RRT_AWAITING_REFILL:
        if (f->loading) return WL3_RRT_TICK_RELEASE_LOAD;
        if (phase == WL3_RRT_AWAITING_REFILL && f->refilled) return WL3_RRT_TICK_RELEASE_REFILL;
        if (f->fight_over) return WL3_RRT_TICK_RELEASE_FIGHT_END;
        if (f->elapsed_ms >= WL3_RRT_HOLD_BOUND_MS) return WL3_RRT_TICK_RELEASE_BOUND;
        break;
    }
    return WL3_RRT_TICK_WAIT;
}

wl3_rrt_off wl3_rrt_on_off(wl3_rrt_phase phase) {
    switch (phase) {
    case WL3_RRT_IDLE: return WL3_RRT_OFF_NONE;
    case WL3_RRT_ARMED:
    case WL3_RRT_FIRED: return WL3_RRT_OFF_DISARM;
    case WL3_RRT_HELD:
    case WL3_RRT_AWAITING_REFILL: return WL3_RRT_OFF_RELEASE;
    }
    return WL3_RRT_OFF_NONE;
}

wl3_rrt_ran wl3_rrt_ran_of(bool target_found, bool call_ran, bool target_is_held) {
    if (!target_found) return WL3_RRT_RAN_NOTHING;
    if (!call_ran) return WL3_RRT_RAN_FAILED;
    return target_is_held ? WL3_RRT_RAN_HELD : WL3_RRT_RAN_OTHER;
}

static const char *text(const char *s) { return s && *s ? s : "?"; }
static size_t clipped(int n, size_t cap) { return n < 0 ? 0 : (size_t)n < cap ? (size_t)n : cap ? cap - 1 : 0; }
#define WHO(w) text((w)->name), text((w)->uid), (w)->slot, (w)->net
static bool bulletless(const wl3_rrt_who *w) { return w->kind == WL3_RRT_BULLETLESS; }
static const char *used_verb(const wl3_rrt_who *w) { return bulletless(w) ? "was commanded to use" : "fired"; }
static const char *the_use_complete(const wl3_rrt_who *w) { return bulletless(w) ? "the use-complete" : "the bullet's use-complete"; }
static const char *user_noun(const wl3_rrt_who *w) { return bulletless(w) ? "user" : "thrower"; }

size_t wl3_rrt_format_armed(char *out, size_t cap, const char *peer, wl3_rrt_mode mode, wl3_rrt_kind kind) {
    if (!out || !cap) return 0;
    return clipped(snprintf(out, cap,
                            "refill_race_trigger: %s armed: the next use-complete of a consumable a PC %s as the last item of a "
                            "usable slot waits here for %s",
                            text(peer), kind == WL3_RRT_BULLETLESS ? "uses without a bullet" : "throws",
                            mode == WL3_RRT_AFTER_REFILL ? "that slot's unequip and refill"
                                                         : "an unequip of that slot (normally the host's RpcRemoveItem)"),
                   cap);
}
size_t wl3_rrt_format_not_last(char *out, size_t cap, const wl3_rrt_who *w, int count) {
    if (!out || !cap || !w) return 0;
    return clipped(snprintf(out, cap,
                            "refill_race_trigger: %s PC net %u %s %s (uid %s) from slot %d with %d in the stack; the host empties "
                            "no slot for it, so still armed",
                            text(w->peer), w->net, used_verb(w), text(w->name), text(w->uid), w->slot, count),
                   cap);
}
size_t wl3_rrt_format_ranged(char *out, size_t cap, const wl3_rrt_who *w) {
    if (!out || !cap || !w) return 0;
    return clipped(snprintf(out, cap,
                            "refill_race_trigger: %s PC net %u %s %s (uid %s) from slot %d, whose ability is ranged: its use-complete "
                            "comes from its bullet, so still armed (arm without bulletless to hold it)",
                            text(w->peer), w->net, used_verb(w), text(w->name), text(w->uid), w->slot),
                   cap);
}
size_t wl3_rrt_format_not_queued(char *out, size_t cap, const wl3_rrt_who *w) {
    if (!out || !cap || !w) return 0;
    return clipped(snprintf(out, cap,
                            "refill_race_trigger: %s PC net %u %s its last %s (uid %s) from slot %d, but this peer dropped the command "
                            "(the character was still attacking here), so no use-complete of it comes here; disarmed",
                            text(w->peer), w->net, used_verb(w), text(w->name), text(w->uid), w->slot),
                   cap);
}
size_t wl3_rrt_format_fired(char *out, size_t cap, const wl3_rrt_who *w, wl3_rrt_mode mode) {
    if (!out || !cap || !w) return 0;
    return clipped(snprintf(out, cap,
                            "refill_race_trigger: %s PC net %u %s its last %s (uid %s) from slot %d; its use-complete on this peer "
                            "will wait for %s of slot %d",
                            text(w->peer), w->net, used_verb(w), text(w->name), text(w->uid), w->slot,
                            mode == WL3_RRT_AFTER_REFILL ? "the unequip and refill" : "an unequip", w->slot),
                   cap);
}
size_t wl3_rrt_format_held(char *out, size_t cap, const wl3_rrt_who *w, wl3_rrt_mode mode) {
    if (!out || !cap || !w) return 0;
    return clipped(snprintf(out, cap, "refill_race_trigger: %s held the use-complete of %s (uid %s, slot %d, net %u) until %s (bound %u ms)",
                            text(w->peer), WHO(w),
                            mode == WL3_RRT_AFTER_REFILL ? "the slot's refill gives the ability a new item here"
                                                         : "an unequip of the slot applies here",
                            WL3_RRT_HOLD_BOUND_MS),
                   cap);
}
size_t wl3_rrt_format_elsewhere(char *out, size_t cap, const wl3_rrt_who *w, const char *reached_uid) {
    if (!out || !cap || !w) return 0;
    return clipped(snprintf(out, cap,
                            "refill_race_trigger: %s %s reached uid %s, not the %s %s (uid %s, slot %d, net %u); ran it and disarmed",
                            text(w->peer), the_use_complete(w), text(reached_uid), bulletless(w) ? "commanded" : "fired", WHO(w)),
                   cap);
}
size_t wl3_rrt_format_first(char *out, size_t cap, const wl3_rrt_who *w, const char *caller) {
    if (!out || !cap || !w) return 0;
    return clipped(snprintf(out, cap,
                            "refill_race_trigger: %s slot %d's unequip (%s) applied before %s (uid %s, net %u): the race went that "
                            "way by itself; nothing held, disarmed",
                            text(w->peer), w->slot, text(caller), the_use_complete(w), text(w->uid), w->net),
                   cap);
}
size_t wl3_rrt_format_refused(char *out, size_t cap, const wl3_rrt_who *w, const char *caller) {
    if (!out || !cap || !w) return 0;
    return clipped(snprintf(out, cap,
                            "refill_race_trigger: %s slot %d's unequip (%s) was refused here, so the slot keeps its item; nothing "
                            "released",
                            text(w->peer), w->slot, text(caller)),
                   cap);
}
size_t wl3_rrt_format_awaiting(char *out, size_t cap, const wl3_rrt_who *w, const char *caller) {
    if (!out || !cap || !w) return 0;
    return clipped(snprintf(out, cap,
                            "refill_race_trigger: %s slot %d's unequip (%s) applied here; the use-complete of %s (uid %s, slot %d, net "
                            "%u) waits for the refill to give the ability a new slot-%d item",
                            text(w->peer), w->slot, text(caller), WHO(w), w->slot),
                   cap);
}
size_t wl3_rrt_format_released(char *out, size_t cap, const wl3_rrt_who *w, wl3_rrt_release why, const char *caller, uint64_t held_ms,
                               wl3_rrt_ran ran, const char *ran_uid) {
    char after[96] = "", what[128] = "";
    if (!out || !cap || !w) return 0;
    switch (why) {
    case WL3_RRT_RELEASE_UNEQUIP: snprintf(after, sizeof(after), "slot %d's unequip applied here (%s)", w->slot, text(caller)); break;
    case WL3_RRT_RELEASE_REFILL: snprintf(after, sizeof(after), "the refill gave the ability a new slot-%d item", w->slot); break;
    case WL3_RRT_RELEASE_BOUND: snprintf(after, sizeof(after), "the %u ms bound", WL3_RRT_HOLD_BOUND_MS); break;
    case WL3_RRT_RELEASE_LOAD: snprintf(after, sizeof(after), "a load started"); break;
    case WL3_RRT_RELEASE_FIGHT_END: snprintf(after, sizeof(after), "the %s's fight ended", user_noun(w)); break;
    case WL3_RRT_RELEASE_OFF: snprintf(after, sizeof(after), "refill_race_trigger off"); break;
    }
    switch (ran) {
    case WL3_RRT_RAN_HELD: snprintf(what, sizeof(what), "ran it on the held item"); break;
    case WL3_RRT_RAN_OTHER: snprintf(what, sizeof(what), "ran it on uid %s, the item the %s's ability names now", text(ran_uid), user_noun(w)); break;
    case WL3_RRT_RAN_NOTHING: snprintf(what, sizeof(what), "the %s's ability names no usable item now, so nothing ran", user_noun(w)); break;
    case WL3_RRT_RAN_FAILED: snprintf(what, sizeof(what), "the call didn't run"); break;
    }
    return clipped(snprintf(out, cap, "refill_race_trigger: %s released the use-complete of %s (uid %s, slot %d, net %u) after %s (held %llu ms): %s",
                            text(w->peer), WHO(w), after, (unsigned long long)held_ms, what),
                   cap);
}
size_t wl3_rrt_format_dropped(char *out, size_t cap, const wl3_rrt_who *w, wl3_rrt_phase phase, wl3_rrt_drop why) {
    const char *reason = "?";
    if (!out || !cap || !w) return 0;
    switch (why) {
    case WL3_RRT_DROP_LOAD: reason = "a load started"; break;
    case WL3_RRT_DROP_OFF: reason = "refill_race_trigger off"; break;
    case WL3_RRT_DROP_NO_USE:
        return clipped(snprintf(out, cap,
                                "refill_race_trigger: %s no use-complete within %u ms of the %s of %s (uid %s, slot %d, net %u); "
                                "disarmed",
                                text(w->peer), WL3_RRT_FLIGHT_BOUND_MS, bulletless(w) ? "command" : "fire", WHO(w)),
                       cap);
    }
    if (phase == WL3_RRT_FIRED)
        return clipped(snprintf(out, cap, "refill_race_trigger: %s %s before the use-complete of %s (uid %s, slot %d, net %u); disarmed",
                                text(w->peer), reason, WHO(w)),
                       cap);
    return clipped(snprintf(out, cap, "refill_race_trigger: %s %s before any %s; disarmed", text(w->peer), reason,
                            bulletless(w) ? "command" : "fire"),
                   cap);
}
