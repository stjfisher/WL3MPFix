/* door_sync: after each answer about a door and each change of one outside an interaction, the host sends the door's
 * open state (message 0x7EA9), and a guest sets its copy to that state with the base game's own setter and obstacle
 * sync, never a flip (docs/COMBAT.md, "Doors").
 * Evidence: re/out/t131_toggle.c (OnClientActivate and OnClientDeactivate write active first), s9i6_door1.c
 * (OnClientSyncObstacleStates), s9i6_interact1.c (StartInteraction stores a new Action in actionDelayStartInteraction),
 * StartInteractionImpl's disassembly (every exit stores 0 there at 0x180C6AC28; a throw skips it), t132_route.c
 * (NetworkCustomDelegate.InvokeHandlers gives an event to every subscriber with its id). Main thread. */
#include "../core/framework.h"
#include "../core/il2cpp.h"
#include "../game/players.h"
#include "combat_turnlog_logic.h"
#include "door_log_api.h"
#include "door_sync_api.h"
#include "door_sync_logic.h"
#include "door_sync_net.h"
#include "ui_api.h"
#include <stdio.h>
#include <string.h>

#define F(t, p, o) (*(t *)((unsigned char *)(p) + (o)))
#define DS_DELAY 0x18u
#define DS_DESTROYED 0x50u
#define DS_ACTIVE 0xD0u
#define DS_ARRAY_LENGTH 0x18u
#define DS_ARRAY_ITEMS 0x20u
#define DS_UNIQUE_ID_RVA 0xC6B5A0u
#define DS_ACTIVATE_RVA 0xCE10D0u
#define DS_DEACTIVATE_RVA 0xCE1130u
#define DS_SYNC_RVA 0xC5CD90u
#define DS_UNKNOWN_LINES 32u

static wl3_feature door_sync;
static wl3_ds_host ds_host;
static wl3_ds_guest ds_guest;
static wl3_ds_counts ds_counts;
static wl3_turnlog_rate ds_rate;
static uint64_t ds_unknown_logged[DS_UNKNOWN_LINES];
static unsigned ds_unknown_next, ds_keyless, ds_destroyed_unsent, ds_sends;
static uint32_t ds_host_epoch;
static Il2CppClass *ds_door_class;
static const void *(*ds_class_type)(Il2CppClass *);
static void *(*ds_type_object)(const void *);
static const MethodInfo *ds_unique_id_m, *ds_activate_m, *ds_deactivate_m, *ds_sync_m, *ds_find_m;
static uint64_t ds_tick_ms(void) { return GetTickCount64(); }
static uint64_t (*ds_clock_ms)(void) = ds_tick_ms;

static bool ds_admit(void) {
    unsigned dropped = 0;
    wl3_turnlog_verdict verdict = wl3_turnlog_rate_take(&ds_rate, ds_clock_ms(), &dropped);
    if (verdict == WL3_TURNLOG_DROP) return false;
    if (dropped) wl3_log("door_sync: %u lines were dropped by the rate limit", dropped);
    if (verdict == WL3_TURNLOG_WRITE_LAST) wl3_log("door_sync: its lines reach their limit after this one");
    return true;
}
bool wl3_door_sync_position(void *component, float at[3]) {
    void *transform = component ? wl3_ui_call(component, "get_transform", 0, NULL) : NULL;
    void *value = transform ? wl3_ui_unbox(wl3_ui_call(transform, "get_position", 0, NULL)) : NULL;
    if (value) memcpy(at, value, 3 * sizeof(float));
    return value != NULL;
}
static void ds_where(void *door, const char *id, wl3_dl_where *w) {
    memset(w, 0, sizeof(*w));
    w->id = id;
    w->has_at = wl3_door_sync_position(door, w->at);
}
bool wl3_door_sync_unique_id(void *door, char *out, size_t size) {
    void *text = NULL;
    if (!size) return false;
    memset(out, 0, size);
    if (!door || !ds_unique_id_m || !wl3_ui_invoke_checked(ds_unique_id_m, door, NULL, &text)) return false;
    wl3_ui_utf8(text, out, size);
    return true;
}
bool wl3_door_sync_is_open(void *door) { return door && F(bool, door, DS_ACTIVE); }

/* ---- the host ---- */
static void ds_skip_keyless(const char *id) {
    if (ds_keyless++) return;
    wl3_log("door_sync: door %s has no id a guest could find it by, so the host sends no state for it (the first such door this "
            "session); a guest keeps the base game's flips for it local=0",
            id && *id ? id : "(no id)");
}
static void ds_send(void *door, const char *id, uint64_t key, wl3_ds_kind kind, uint64_t uid) {
    wl3_ds_message m;
    unsigned char frame[WL3_DS_FRAME_MAX];
    size_t n;
    if (key == WL3_DL_NO_KEY) {
        ds_skip_keyless(id);
        return;
    }
    memset(&m, 0, sizeof(m));
    m.state.kind = kind;
    m.state.open = F(bool, door, DS_ACTIVE);
    m.state.uid = uid;
    strncpy_s(m.id, sizeof(m.id), id, _TRUNCATE);
    m.seq = wl3_ds_host_take_seq(&ds_host);
    if ((n = wl3_ds_encode(frame, &m)) == 0) return;
    ++ds_sends;
    wl3_ds_net_send(key, frame, n);
}
unsigned wl3_door_sync_sends(void) { return ds_sends; }

/* ---- a guest ---- */
static void ds_set_calls(void *door, bool open, bool *setter_raised, bool *sync_raised) {
    bool play_animations = true;
    void *args[1] = {&play_animations};
    *setter_raised = !wl3_ui_invoke_checked(open ? ds_activate_m : ds_deactivate_m, door, args, NULL);
    *sync_raised = !wl3_ui_invoke_checked(ds_sync_m, door, NULL, NULL);
}
static wl3_ds_set_line ds_line(const char *id, wl3_ds_state state, wl3_ds_when when, uint64_t answer_uid, int local) {
    wl3_ds_set_line s;
    memset(&s, 0, sizeof(s));
    s.door.id = id;
    s.state = state;
    s.when = when;
    s.answer_uid = answer_uid;
    s.local = local;
    return s;
}
static void ds_assert(void *door, wl3_ds_set_line *s) {
    char line[1024];
    bool open = s->state.open;
    if (F(bool, door, DS_ACTIVE) == open) {
        ++ds_counts.already;
        return;
    }
    if (F(bool, door, DS_DESTROYED)) {
        ++ds_counts.destroyed;
        if (ds_admit())
            wl3_log("door_sync: door %s is destroyed on this PC, so the host's %s state isn't set on it (destroyed=%u) local=%d", s->door.id,
                    open ? "open" : "closed", ds_counts.destroyed, s->local);
        return;
    }
    ds_set_calls(door, open, &s->setter_raised, &s->sync_raised);
    ++ds_counts.changed;
    if (s->setter_raised || s->sync_raised) ++ds_counts.failed;
    if (!ds_admit()) return;
    ds_where(door, s->door.id, &s->door);
    s->counts = ds_counts;
    wl3_ds_format_set(line, sizeof(line), s);
    wl3_log("%s", line);
}
static int ds_doors_with(const char *id, void **doors, int capacity) {
    void *args[1], *all = NULL;
    char got[WL3_DL_ID_SIZE];
    int total = 0;
    size_t n;
    args[0] = ds_type_object(ds_class_type(ds_door_class));
    if (!args[0] || !wl3_ui_invoke_checked(ds_find_m, NULL, args, &all) || !all) return 0;
    n = F(size_t, all, DS_ARRAY_LENGTH);
    for (size_t i = 0; i < n; ++i) {
        void *door = F(void *, all, DS_ARRAY_ITEMS + i * sizeof(void *));
        if (!door) continue;
        if (id && (!wl3_door_sync_unique_id(door, got, sizeof(got)) || strcmp(got, id))) continue;
        if (total < capacity) doors[total] = door;
        ++total;
    }
    return total;
}
static void ds_follow_host(uint32_t host_epoch) {
    if (host_epoch == ds_host_epoch) return;
    ds_host_epoch = host_epoch;
    wl3_ds_guest_forget_host(&ds_guest);
}
static void ds_unknown(uint64_t key, const char *id, int local) {
    ++ds_counts.unknown;
    for (unsigned i = 0; i < DS_UNKNOWN_LINES; ++i)
        if (ds_unknown_logged[i] == key) return;
    ds_unknown_logged[ds_unknown_next++ % DS_UNKNOWN_LINES] = key;
    if (ds_admit())
        wl3_log("door_sync: no active door on this PC has id %s (another scene, still loading, or inactive), so its state is dropped "
                "(unknown=%u) local=%d",
                id, ds_counts.unknown, local);
}
static bool ds_receive(uint32_t host_epoch, const unsigned char *p, size_t n) {
    wl3_ds_message m;
    wl3_ds_frame frame;
    void *doors[WL3_DS_SAME_ID];
    bool parked = false;
    int total, local;
    if (!wl3_feature_active(&door_sync) || (local = wl3_local_faction()) == WL3_FACTION_HOST) return false;
    if ((frame = wl3_ds_decode(p, n, &m)) != WL3_DS_FRAME_OK) {
        ++ds_counts.malformed;
        if (ds_admit())
            wl3_log("door_sync: a %zu-byte door-state message from the host has %s, so it is dropped (malformed=%u) local=%d", n,
                    wl3_ds_frame_name(frame), ds_counts.malformed, local);
        return false;
    }
    ds_follow_host(host_epoch);
    ++ds_counts.received;
    if (!(total = ds_doors_with(m.id, doors, (int)WL3_DS_SAME_ID))) {
        ds_unknown(m.key, m.id, local);
        return true;
    }
    if (total > 1) {
        ++ds_counts.shared;
        if (ds_admit())
            wl3_log("door_sync: %d doors on this PC have id %s; the host's state goes to each of the first %u, as the base game's events "
                    "for that id reach each (shared=%u) local=%d",
                    total, m.id, WL3_DS_SAME_ID, ds_counts.shared, local);
    }
    switch (wl3_ds_receive(&ds_guest, &m, ds_clock_ms())) {
    case WL3_DS_STALE: ++ds_counts.stale; return true;
    case WL3_DS_SUPERSEDED: ++ds_counts.superseded; return true;
    case WL3_DS_KEPT: break;
    }
    for (int i = 0; i < total && i < (int)WL3_DS_SAME_ID; ++i) {
        wl3_ds_set_line s;
        if (wl3_ds_pending(&ds_guest, m.key, doors[i], F(uintptr_t, doors[i], DS_DELAY))) {
            parked = true;
            continue;
        }
        s = ds_line(m.id, m.state, WL3_DS_AT_RECEIPT, 0, local);
        ds_assert(doors[i], &s);
    }
    if (parked) ++ds_counts.parked;
    return true;
}

/* ---- door_log's observers ---- */
static void ds_answered(const wl3_door_log_answer *a) {
    wl3_ds_answer_step step;
    wl3_ds_set_line s;
    if (!wl3_feature_active(&door_sync)) return;
    if (a->local == WL3_FACTION_HOST) {
        wl3_ds_host_answered(&ds_host, a->key, a->uid);
        if (!a->threw && wl3_ds_net_sendable()) ds_send(a->door, a->unique_id, a->key, a->ok ? WL3_DS_ACCEPTED : WL3_DS_REFUSED, a->uid);
        return;
    }
    if (a->key == WL3_DL_NO_KEY) return;
    /* Interactable.globalUids starts again at 1 under another host process, and this PC's first answers there can come
     * before the new host's first frame, so a message kept from the last host would be set again by them. */
    if (!a->threw) ds_follow_host(wl3_ds_net_upstream_epoch());
    step = wl3_ds_answered(&ds_guest, a->key, a->door, a->uid, a->threw, F(uintptr_t, a->door, DS_DELAY), ds_clock_ms());
    switch (step.what) {
    case WL3_DS_NOTHING_KEPT: break;
    case WL3_DS_FORGOTTEN: ++ds_counts.forgotten; break;
    case WL3_DS_HELD: ++ds_counts.held; break;
    case WL3_DS_REASSERT:
        s = ds_line(a->unique_id, step.state, WL3_DS_AFTER_ANSWER, a->uid, a->local);
        ds_assert(a->door, &s);
        break;
    }
}
static void ds_changed(void *door, const char *id, uint64_t key) {
    if (!wl3_feature_active(&door_sync) || wl3_local_faction() != WL3_FACTION_HOST || !wl3_ds_net_sendable()) return;
    if (F(bool, door, DS_DESTROYED)) {
        ++ds_destroyed_unsent;
        if (ds_admit())
            wl3_log("door_sync: door %s was destroyed on the host, so its state isn't sent: each PC destroys its own copy (unsent=%u) local=0",
                    id && *id ? id : "(no id)", ds_destroyed_unsent);
        return;
    }
    ds_send(door, id, key, WL3_DS_CHANGED, wl3_ds_host_last_uid(&ds_host, key));
}

int wl3_door_sync_find(const char *unique_id, void **doors, int capacity) {
    return wl3_feature_active(&door_sync) ? ds_doors_with(unique_id, doors, capacity) : 0;
}
int wl3_door_sync_set(void *door, bool open) {
    bool setter_raised, sync_raised;
    if (!wl3_feature_active(&door_sync) || !door) return -1;
    if (F(bool, door, DS_ACTIVE) == open) return 0;
    ds_set_calls(door, open, &setter_raised, &sync_raised);
    return setter_raised || sync_raised ? -1 : 1;
}

static int ds_post(void) {
    Il2CppClass *toggle = wl3_class("", "InteractableToggle");
    ds_door_class = wl3_class("", "InteractableDoor");
    ds_class_type = (const void *(*)(Il2CppClass *))wl3_il2cpp_export("il2cpp_class_get_type");
    ds_type_object = (void *(*)(const void *))wl3_il2cpp_export("il2cpp_type_get_object");
    ds_unique_id_m = wl3_ui_method_rva(wl3_class("", "Interactable"), "get_UniqueId", DS_UNIQUE_ID_RVA);
    ds_activate_m = wl3_ui_method_rva(toggle, "OnClientActivate", DS_ACTIVATE_RVA);
    ds_deactivate_m = wl3_ui_method_rva(toggle, "OnClientDeactivate", DS_DEACTIVATE_RVA);
    ds_sync_m = wl3_ui_method_rva(ds_door_class, "OnClientSyncObstacleStates", DS_SYNC_RVA);
    ds_find_m = wl3_method(wl3_class("UnityEngine", "Object"), "FindObjectsOfType", 1);
    if (!ds_door_class || !ds_class_type || !ds_type_object || !ds_unique_id_m || !ds_activate_m || !ds_deactivate_m || !ds_sync_m || !ds_find_m) {
        wl3_log("door_sync post_init FAIL: a class, export or method didn't bind (door=%p uid=%p activate=%p deactivate=%p sync=%p find=%p)",
                (void *)ds_door_class, (void *)ds_unique_id_m, (void *)ds_activate_m, (void *)ds_deactivate_m, (void *)ds_sync_m, (void *)ds_find_m);
        return 0;
    }
    if (!wl3_door_log_set_answer_observer(ds_answered)) {
        wl3_log("door_sync post_init FAIL: door_log's answer observer is another feature's");
        return 0;
    }
    if (!wl3_door_log_set_change_observer(ds_changed)) {
        (void)wl3_door_log_set_answer_observer(NULL);
        wl3_log("door_sync post_init FAIL: door_log's change observer is another feature's");
        return 0;
    }
    wl3_ds_net_set_receiver(ds_receive);
    wl3_log("door_sync ready: after each answer about a door and each change of one outside an interaction the host sends its open "
            "state (0x7EA9), and a guest sets its copy to it; the transports are door_sync_3p (three-player sessions) and door_sync_2p "
            "(two-player ones), each with its own ready line; a %u-line burst, one line per %u ms after it, at most %u",
            WL3_TURNLOG_BURST, WL3_TURNLOG_REFILL_MS, WL3_TURNLOG_TOTAL);
    return 1;
}

static const wl3_offset_check ds_offsets[] = {
    {"", "Interactable", "actionDelayStartInteraction", DS_DELAY},
    {"", "Interactable", "destroyed", DS_DESTROYED},
    {"", "InteractableToggle", "active", DS_ACTIVE},
};
static const char *const ds_deps[] = {"door_log", "ui_api"};
static wl3_feature door_sync = {"door_sync", 0, NULL, 0, NULL, 0, ds_offsets, WL3_COUNT(ds_offsets), ds_post, ds_deps, WL3_COUNT(ds_deps), 0, 0};
WL3_REGISTER(door_sync);
