/* door_log: a line on each PC for each change of a door's open state, each interaction's answer about a door, each door
 * open at a scene start, and each click on a door with its arrival on the host; log only (docs/COMBAT.md, "Doors").
 * Evidence: re/out/t131_toggle.c, t131_interact.c, t131_cmd.c, t131_trap.c, t131_sources.c, t131_publish.c,
 * t131_gpublish.c, s9i6_door1.c, s9i6_interact1.c and StartInteractionImpl's disassembly. Main thread. */
#include "../core/framework.h"
#include "../core/il2cpp.h"
#include "../game/players.h"
#include "combat_queue_api.h"
#include "combat_turnlog_logic.h"
#include "door_log_api.h"
#include "door_log_logic.h"
#include "door_vision_api.h"
#include "ui_api.h"
#include <intrin.h>
#include <stdio.h>
#include <string.h>

/* A WL3_FEATURES build without door_vision.c or combat_queue.c links these instead, and that part has no lines. */
void dl_no_scene_observer(wl3_door_vision_scene_fn observer) { (void)observer; }
#pragma comment(linker, "/alternatename:wl3_door_vision_set_scene_observer=dl_no_scene_observer")
int dl_no_interact_observer(wl3_cq_interact_observer observer) {
    (void)observer;
    return 1;
}
#pragma comment(linker, "/alternatename:wl3_combat_queue_set_interact_observer=dl_no_interact_observer")
int dl_no_receipt_observer(wl3_cq_interact_receipt_observer observer) {
    (void)observer;
    return 1;
}
#pragma comment(linker, "/alternatename:wl3_combat_queue_set_interact_receipt_observer=dl_no_receipt_observer")

#define F(t, p, o) (*(t *)((unsigned char *)(p) + (o)))
#define DL_DESTROYED 0x50u
#define DL_CURRENT_MOB_OBJECT 0x78u
#define DL_DONE 0xC1u
#define DL_ACTIVE 0xD0u
#define DL_MOB_FACTION 0x164u
#define DL_CONNECTION_ID 0x60u

static wl3_feature door_log;
static wl3_dl_book dl_book;
static wl3_turnlog_rate dl_rate, dl_scene_rate;
static Il2CppClass *dl_door_class;
static Il2CppClass *(*dl_class_of)(Il2CppObject *);
static bool (*dl_assignable)(Il2CppClass *, Il2CppClass *);
static const MethodInfo *dl_netid_m, *dl_connections_m;
static uint64_t dl_tick_ms(void) { return GetTickCount64(); }
static uint64_t (*dl_clock_ms)(void) = dl_tick_ms;
static wl3_door_log_answer_fn dl_answer_observer;
static wl3_door_log_change_fn dl_change_observer;
int wl3_door_log_set_answer_observer(wl3_door_log_answer_fn observer) {
    if (dl_answer_observer && observer && dl_answer_observer != observer) return 0;
    dl_answer_observer = observer;
    return 1;
}
int wl3_door_log_set_change_observer(wl3_door_log_change_fn observer) {
    if (dl_change_observer && observer && dl_change_observer != observer) return 0;
    dl_change_observer = observer;
    return 1;
}

/* The interaction StartInteractionImpl is running: its line reports the door's change, so Create's detour leaves that
 * door out and only notes whether a Create moved it from its state before. */
typedef struct {
    void *door;
    bool was_open, moved;
} dl_running;
static dl_running dl_interacting;

static bool dl_admit(wl3_turnlog_rate *rate, const char *kind) {
    unsigned dropped = 0;
    wl3_turnlog_verdict verdict = wl3_turnlog_rate_take(rate, dl_clock_ms(), &dropped);
    if (verdict == WL3_TURNLOG_DROP) return false;
    if (dropped) wl3_log("door_log: %u %s lines were dropped by the rate limit", dropped, kind);
    if (verdict == WL3_TURNLOG_WRITE_LAST) wl3_log("door_log: the %s lines reach their limit after this one", kind);
    return true;
}
static bool dl_is_door(void *object) {
    return object && dl_door_class && dl_class_of && dl_assignable && dl_assignable(dl_door_class, dl_class_of((Il2CppObject *)object));
}
static bool dl_open(void *door) { return F(bool, door, DL_ACTIVE); }
static bool dl_is_host(void) { return wl3_local_faction() == WL3_FACTION_HOST; }

typedef struct {
    char id[WL3_DL_ID_SIZE];
    wl3_dl_where where;
    uint64_t key;
} dl_label;
static void dl_label_of(void *door, dl_label *l) {
    void *transform, *value;
    memset(l, 0, sizeof(*l));
    wl3_ui_utf8(wl3_ui_call(door, "get_UniqueId", 0, NULL), l->id, sizeof(l->id));
    l->where.id = l->id;
    l->key = wl3_dl_key(l->id);
    transform = wl3_ui_call(door, "get_transform", 0, NULL);
    value = transform ? wl3_ui_unbox(wl3_ui_call(transform, "get_position", 0, NULL)) : NULL;
    if (value) {
        memcpy(l->where.at, value, sizeof(l->where.at));
        l->where.has_at = true;
    }
}
static uint32_t dl_net_of(void *mob) {
    void *boxed = NULL, *value;
    if (!dl_netid_m || !wl3_ui_invoke_quiet(dl_netid_m, mob, NULL, &boxed)) return 0u;
    value = wl3_ui_unbox(boxed);
    return value ? *(uint32_t *)value : 0u;
}
static void dl_who_of(void *mob, char *name, size_t size, wl3_dl_who *who) {
    memset(who, 0, sizeof(*who));
    name[0] = 0;
    if (!mob) return;
    wl3_ui_utf8(wl3_ui_call(mob, "get_DisplayName", 0, NULL), name, size);
    who->name = name;
    who->net = dl_net_of(mob);
    who->faction = F(int, mob, DL_MOB_FACTION);
    who->present = true;
}
/* The door's interactor as the game tests it: Unity's null (op_Equality on currentMobObj) counts as none. */
static void *dl_holder(void *door) {
    void *holder = F(void *, door, DL_CURRENT_MOB_OBJECT);
    return holder && wl3_ui_alive(holder) ? holder : NULL;
}
static void dl_holder_name(void *holder, char *out, size_t size) {
    void *mob;
    out[0] = 0;
    if (!holder) return;
    mob = wl3_ui_component(holder, "", "Mob");
    wl3_ui_utf8(wl3_ui_call(mob ? mob : holder, mob ? "get_DisplayName" : "get_name", 0, NULL), out, size);
    if (!out[0]) snprintf(out, size, "an object with no name");
}
static bool dl_object_active(void *door) {
    void *object = wl3_ui_call(door, "get_gameObject", 0, NULL);
    void *value = object ? wl3_ui_unbox(wl3_ui_call(object, "get_activeInHierarchy", 0, NULL)) : NULL;
    return !value || *(bool *)value;
}
static void dl_guests_of(wl3_dl_guests *guests) {
    void *all;
    int n;
    memset(guests, 0, sizeof(*guests));
    if (!dl_connections_m || !(all = wl3_ui_invoke(dl_connections_m, NULL, NULL))) return;
    guests->readable = true;
    n = wl3_ui_count(all);
    for (int i = 0; i < n; ++i) {
        void *connection = wl3_ui_item(all, i);
        if (!connection || F(int, connection, DL_CONNECTION_ID) == 0) continue;
        if (guests->count == WL3_DL_CONNECTIONS) {
            guests->more = true;
            break;
        }
        guests->id[guests->count] = F(int, connection, DL_CONNECTION_ID);
        guests->faction[guests->count] = wl3_faction_for_connection(connection);
        ++guests->count;
    }
}

static void dl_log_interaction(void *door, const dl_label *l, void *mob, uint64_t uid, bool ok, int32_t type, bool before, bool moved) {
    char name[96], holder[96], line[1024];
    wl3_dl_guests guests;
    wl3_dl_interaction i;
    wl3_dl_door_facts facts;
    memset(&i, 0, sizeof(i));
    i.after_open = dl_open(door);
    i.before_open = before;
    i.outcome = wl3_dl_outcome_of(ok, before, i.after_open, moved);
    i.step = wl3_dl_observe(&dl_book, l->key, i.after_open, before ? WL3_DL_EARLIER_OPEN : WL3_DL_EARLIER_CLOSED);
    if (!dl_admit(&dl_rate, "door")) return;
    i.door = l->where;
    dl_who_of(mob, name, sizeof(name), &i.by);
    i.uid = uid;
    i.type = type;
    i.host = dl_is_host();
    i.local = wl3_local_faction();
    if (i.outcome == WL3_DL_REFUSED) {
        void *held = dl_holder(door);
        facts.has_mob = wl3_ui_alive(mob) != 0;
        facts.open = i.after_open;
        facts.destroyed = F(bool, door, DL_DESTROYED);
        facts.held = held != NULL;
        facts.done = F(bool, door, DL_DONE);
        facts.object_active = dl_object_active(door);
        i.refusal = wl3_dl_refusal(&facts);
        dl_holder_name(held, holder, sizeof(holder));
        i.holder = holder;
    }
    if (i.host) {
        dl_guests_of(&guests);
        i.guests = &guests;
    }
    wl3_dl_format_interaction(line, sizeof(line), &i);
    wl3_log("%s", line);
}
/* Calls no managed code: it runs from a __finally while a managed exception unwinds. */
static void dl_log_thrown(void *door, const dl_label *l, uint64_t uid, bool before, int local) {
    char line[512];
    wl3_dl_thrown t;
    memset(&t, 0, sizeof(t));
    t.now_open = dl_open(door);
    t.before_open = before;
    t.step = wl3_dl_observe(&dl_book, l->key, t.now_open, before ? WL3_DL_EARLIER_OPEN : WL3_DL_EARLIER_CLOSED);
    if (!dl_admit(&dl_rate, "door")) return;
    t.door = l->where;
    t.uid = uid;
    t.local = local;
    wl3_dl_format_thrown(line, sizeof(line), &t);
    wl3_log("%s", line);
}

static void dl_tell_answer(void *door, const dl_label *l, uint64_t uid, bool ok, bool threw, int local) {
    wl3_door_log_answer a;
    if (!dl_answer_observer) return;
    a.door = door;
    a.unique_id = l->id;
    a.key = l->key;
    a.uid = uid;
    a.ok = ok;
    a.threw = threw;
    a.local = local;
    dl_answer_observer(&a);
}

static void (*dl_start_original)(void *, void *, uint64_t, bool, int32_t, const MethodInfo *);
static void dl_start_detour(void *self, void *mob, uint64_t uid, bool ok, int32_t type, const MethodInfo *m) {
    dl_label l;
    dl_running outer;
    bool before, moved = false;
    int local;
    if (!wl3_feature_active(&door_log) || !dl_is_door(self)) {
        dl_start_original(self, mob, uid, ok, type, m);
        return;
    }
    before = dl_open(self);
    local = wl3_local_faction();
    dl_label_of(self, &l);
    outer = dl_interacting;
    dl_interacting.door = self;
    dl_interacting.was_open = before;
    dl_interacting.moved = false;
    __try {
        dl_start_original(self, mob, uid, ok, type, m);
    } __finally {
        moved = dl_interacting.moved;
        dl_interacting = outer;
        if (AbnormalTermination()) {
            dl_log_thrown(self, &l, uid, before, local);
            dl_tell_answer(self, &l, uid, ok, true, local);
        }
    }
    dl_log_interaction(self, &l, mob, uid, ok, type, before, moved);
    dl_tell_answer(self, &l, uid, ok, false, local);
}

static void dl_log_change(void *door, const dl_label *l, bool open, wl3_dl_path path, uint32_t caller) {
    char line[1024];
    wl3_dl_guests guests;
    wl3_dl_change c;
    memset(&c, 0, sizeof(c));
    if (!wl3_dl_change_wants_line(&dl_book, l->key, open, path, &c.step) || !dl_admit(&dl_rate, "door")) return;
    c.door = l->where;
    c.path = path;
    c.caller = caller;
    c.destroyed = F(bool, door, DL_DESTROYED);
    c.open = open;
    c.host = dl_is_host();
    c.local = wl3_local_faction();
    if (c.host) {
        dl_guests_of(&guests);
        c.guests = &guests;
    }
    wl3_dl_format_change(line, sizeof(line), &c);
    wl3_log("%s", line);
}

static void *(*dl_toggle_event_original)(bool, void *, const MethodInfo *);
static void *dl_toggle_event_detour(bool open, void *toggle, const MethodInfo *m) {
    void *event = dl_toggle_event_original(open, toggle, m);
    uint32_t caller;
    dl_label l;
    if (!wl3_feature_active(&door_log) || !dl_is_door(toggle)) return event;
    if (dl_interacting.door == toggle) {
        if (open != dl_interacting.was_open) dl_interacting.moved = true;
        return event;
    }
    caller = wl3_rva_of(_ReturnAddress());
    dl_label_of(toggle, &l);
    dl_log_change(toggle, &l, open, wl3_dl_path_of(caller), caller);
    if (dl_change_observer) dl_change_observer(toggle, l.id, l.key);
    return event;
}

static void dl_scene_seen(void *door) {
    dl_label l;
    char line[512];
    bool open;
    if (!wl3_feature_active(&door_log) || !dl_is_door(door)) return;
    open = dl_open(door);
    dl_label_of(door, &l);
    wl3_dl_scene_start(&dl_book, l.key, open);
    if (!open || !dl_admit(&dl_scene_rate, "scene-start")) return;
    wl3_dl_format_scene_start(line, sizeof(line), &l.where, wl3_local_faction());
    wl3_log("%s", line);
}

static void *dl_door_of(void *interactable_object) {
    void *door = interactable_object ? wl3_ui_component(interactable_object, "", "InteractableDoor") : NULL;
    return dl_is_door(door) ? door : NULL;
}
static void dl_click_seen(void *mob_object, void *interactable_object, int32_t type, bool runs_now) {
    void *door, *mob;
    dl_label l;
    char name[96], line[1024];
    wl3_dl_request r;
    if (!wl3_feature_active(&door_log) || !(door = dl_door_of(interactable_object)) || !dl_admit(&dl_rate, "door")) return;
    mob = mob_object ? wl3_ui_component(mob_object, "", "Mob") : NULL;
    dl_label_of(door, &l);
    memset(&r, 0, sizeof(r));
    r.door = l.where;
    dl_who_of(mob, name, sizeof(name), &r.by);
    r.open = dl_open(door);
    r.host = dl_is_host();
    r.runs_now = runs_now;
    r.type = type;
    r.local = wl3_local_faction();
    wl3_dl_format_request(line, sizeof(line), &r);
    wl3_log("%s", line);
}
static void dl_receipt_seen(void *mob_object, void *interactable_object, int sender, bool runs_now) {
    void *door, *mob;
    dl_label l;
    char name[96], line[1024];
    wl3_dl_receipt r;
    if (!wl3_feature_active(&door_log) || !(door = dl_door_of(interactable_object)) || !dl_admit(&dl_rate, "door")) return;
    mob = mob_object ? wl3_ui_component(mob_object, "", "Mob") : NULL;
    dl_label_of(door, &l);
    memset(&r, 0, sizeof(r));
    r.door = l.where;
    dl_who_of(mob, name, sizeof(name), &r.by);
    r.open = dl_open(door);
    r.runs_now = runs_now;
    r.sender = sender;
    r.local = wl3_local_faction();
    wl3_dl_format_receipt(line, sizeof(line), &r);
    wl3_log("%s", line);
}

static int dl_post(void) {
    dl_door_class = wl3_class("", "InteractableDoor");
    dl_class_of = (Il2CppClass * (*)(Il2CppObject *)) wl3_il2cpp_export("il2cpp_object_get_class");
    dl_assignable = (bool (*)(Il2CppClass *, Il2CppClass *))wl3_il2cpp_export("il2cpp_class_is_assignable_from");
    if (!dl_door_class || !dl_class_of || !dl_assignable) {
        wl3_log("door_log post_init FAIL: InteractableDoor or the class exports unresolved; no door lines");
        return 0;
    }
    dl_netid_m = wl3_method(wl3_class("UnityEngine.Networking", "NetworkBehaviour"), "get_netId", 0);
    if (!dl_netid_m) wl3_log("door_log: NetworkBehaviour.get_netId didn't bind, so its lines read net=0");
    dl_connections_m = wl3_method(wl3_class("UnityEngine.Networking", "NetworkServer"), "get_connections", 0);
    if (!dl_connections_m) wl3_log("door_log: NetworkServer.get_connections didn't bind, so the host's lines don't name the connections");
    wl3_door_vision_set_scene_observer(dl_scene_seen);
    if (!wl3_combat_queue_set_interact_observer(dl_click_seen))
        wl3_log("door_log: combat_queue's interaction observer is another feature's, so a click on a door has no line");
    if (!wl3_combat_queue_set_interact_receipt_observer(dl_receipt_seen))
        wl3_log("door_log: combat_queue's interaction receipt observer is another feature's, so a guest's request on the host has no line");
    wl3_log("door_log ready: each PC logs every change of a door's open state and every interaction's answer about a door "
            "(Interactable.StartInteractionImpl, EventInfo_InteractableToggle.Create), the doors open at a scene start "
            "(door_vision), a click on a door and its arrival on the host (combat_queue); a %u-line burst, one line per %u ms "
            "after it, at most %u",
            WL3_TURNLOG_BURST, WL3_TURNLOG_REFILL_MS, WL3_TURNLOG_TOTAL);
    return 1;
}

/* hookgen 'Interactable$$StartInteractionImpl' --min 5 --expect 24: mov [rsp+8],rbx (5 stolen, no relative
 * instruction); one alias at the address; reached only from Interactable.<>c__DisplayClass92_0.<StartInteraction>b__0
 * (re/xrefs.py). */
static const unsigned char dl_start_bytes[] = {0x48, 0x89, 0x5c, 0x24, 0x08, 0x48, 0x89, 0x6c, 0x24, 0x10, 0x48, 0x89,
                                               0x74, 0x24, 0x18, 0x57, 0x48, 0x83, 0xec, 0x30, 0x80, 0x3d, 0x1e, 0x75};
/* hookgen 'EventInfo_InteractableToggle$$Create' --min 5 --expect 24: mov [rsp+8],rbx (5 stolen, no relative
 * instruction); one alias at the address; its eight callers are InteractableToggle's five and InteractablePowerSource's
 * three (re/xrefs.py). */
static const unsigned char dl_toggle_event_bytes[] = {0x48, 0x89, 0x5c, 0x24, 0x08, 0x48, 0x89, 0x74, 0x24, 0x10, 0x57, 0x48,
                                                      0x83, 0xec, 0x20, 0x80, 0x3d, 0xcd, 0x6e, 0xe8, 0x02, 0x00, 0x48, 0x8b};
static const wl3_hook dl_hooks[] = {
    {{"Interactable$$StartInteractionImpl (door_log)", 0xC6A970, dl_start_bytes, NULL, sizeof(dl_start_bytes), NULL, 0}, 5,
     (void *)dl_start_detour, &dl_start_original},
    {{"EventInfo_InteractableToggle$$Create (door_log)", 0xD5BB70, dl_toggle_event_bytes, NULL, sizeof(dl_toggle_event_bytes), NULL, 0}, 5,
     (void *)dl_toggle_event_detour, &dl_toggle_event_original},
};
static const wl3_offset_check dl_offsets[] = {
    {"", "Interactable", "destroyed", DL_DESTROYED},
    {"", "Interactable", "currentMobObj", DL_CURRENT_MOB_OBJECT},
    {"", "Interactable", "amDoneInteraction", DL_DONE},
    {"", "InteractableToggle", "active", DL_ACTIVE},
    {"", "Mob", "faction", DL_MOB_FACTION},
    {"UnityEngine.Networking", "NetworkConnection", "connectionId", DL_CONNECTION_ID},
};
static const char *const dl_deps[] = {"ui_api"};
static wl3_feature door_log = {"door_log", 0, NULL, 0, dl_hooks, WL3_COUNT(dl_hooks), dl_offsets, WL3_COUNT(dl_offsets), dl_post, dl_deps,
                               WL3_COUNT(dl_deps), 0, 0};
WL3_REGISTER(door_log);
