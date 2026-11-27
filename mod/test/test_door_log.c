#include <windows.h>
#include "../src/features/door_log.c"
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const char *scenario = "";
static int checks, failures;
#define CHECK(expr)                                                                                                       \
    do {                                                                                                                  \
        ++checks;                                                                                                         \
        if (!(expr)) {                                                                                                    \
            printf("FAIL door_log %s: %s (line %d)\n", scenario, #expr, __LINE__);                                        \
            ++failures;                                                                                                   \
        }                                                                                                                 \
    } while (0)

/* ---- the game's layouts (dump.cs) and addresses ---- */
#define G_DESTROYED 0x50u
#define G_CURRENT_MOB_OBJECT 0x78u
#define G_DONE 0xC1u
#define G_ACTIVE 0xD0u
#define G_MOB_FACTION 0x164u
#define G_CONNECTION_ID 0x60u
#define START_IMPL_RVA 0xC6A970u
#define START_IMPL_CALL 0xC6D8FDu /* Interactable.<>c__DisplayClass92_0.<StartInteraction>b__0 */
#define CREATE_RVA 0xD5BB70u
#define LISTENER_THROW 0xE0444C47u

/* ---- stand-ins ---- */
typedef struct fobj {
    unsigned char raw[0x200];
    char klass;
    const char *text;
    float at[3];
    uint32_t net;
    int faction;
    bool object_active, dead;
    struct fobj *mob, *door;
} fobj;
static char door_class_tag, mob_class_tag, behaviour_tag, server_tag, other_class_tag, netid_method, connections_method;
static fobj door, door2, crate, nova, nova_go, ajax, ajax_go, door_go, crate_go, conn0, conn1, conn2, many[12];
static fobj *connections[16];
static int connection_count;
static bool active_on = true, classes_bound = true, netid_bound = true, connections_bound = true, modifiers_allow = true;
static int local_faction;
static char log_text[32768];
static int lines;
int wl3_feature_active(const wl3_feature *f) { return f == &door_log && active_on; }
void wl3_log(const char *fmt, ...) {
    va_list a;
    size_t used = strlen(log_text);
    va_start(a, fmt);
    vsnprintf(log_text + used, sizeof(log_text) - used, fmt, a);
    va_end(a);
    used = strlen(log_text);
    if (used + 1 < sizeof(log_text)) {
        log_text[used] = '\n';
        log_text[used + 1] = 0;
    }
    ++lines;
}
static bool logged(const char *text) { return strstr(log_text, text) != NULL; }
static int count_of(const char *text) {
    int n = 0;
    for (const char *p = log_text; (p = strstr(p, text)) != NULL; p += strlen(text)) ++n;
    return n;
}
static void clear_log(void) {
    log_text[0] = 0;
    lines = 0;
}
static Il2CppClass *fake_class_of(Il2CppObject *o) { return (Il2CppClass *)&((fobj *)o)->klass; }
static bool fake_assignable(Il2CppClass *to, Il2CppClass *from) { return to == (Il2CppClass *)&door_class_tag && *(char *)from == 'D'; }
FARPROC wl3_il2cpp_export(const char *name) {
    if (!classes_bound) return NULL;
    if (!strcmp(name, "il2cpp_object_get_class")) return (FARPROC)fake_class_of;
    if (!strcmp(name, "il2cpp_class_is_assignable_from")) return (FARPROC)fake_assignable;
    return NULL;
}
Il2CppClass *wl3_class(const char *ns, const char *name) {
    if (!*ns && !strcmp(name, "InteractableDoor")) return classes_bound ? (Il2CppClass *)&door_class_tag : NULL;
    if (!*ns && !strcmp(name, "Mob")) return (Il2CppClass *)&mob_class_tag;
    if (!strcmp(ns, "UnityEngine.Networking") && !strcmp(name, "NetworkBehaviour")) return (Il2CppClass *)&behaviour_tag;
    if (!strcmp(ns, "UnityEngine.Networking") && !strcmp(name, "NetworkServer")) return (Il2CppClass *)&server_tag;
    return (Il2CppClass *)&other_class_tag;
}
const MethodInfo *wl3_method(Il2CppClass *k, const char *name, int argc) {
    if (k == (Il2CppClass *)&behaviour_tag && !strcmp(name, "get_netId") && !argc) return netid_bound ? (const MethodInfo *)&netid_method : NULL;
    if (k == (Il2CppClass *)&server_tag && !strcmp(name, "get_connections") && !argc) return connections_bound ? (const MethodInfo *)&connections_method : NULL;
    return NULL;
}
int wl3_ui_invoke_quiet(const MethodInfo *m, void *object, void **args, void **result) {
    (void)args;
    *result = NULL;
    if (m != (const MethodInfo *)&netid_method || !object) return 0;
    *result = &((fobj *)object)->net;
    return 1;
}
void *wl3_ui_invoke(const MethodInfo *m, void *object, void **args) {
    (void)object, (void)args;
    return m == (const MethodInfo *)&connections_method ? (void *)connections : NULL;
}
int wl3_ui_count(void *list) { return list == (void *)connections ? connection_count : 0; }
void *wl3_ui_item(void *list, int i) { return list == (void *)connections && i >= 0 && i < connection_count ? connections[i] : NULL; }
void *wl3_ui_unbox(void *o) { return o; }
int wl3_ui_alive(void *o) { return o && !((fobj *)o)->dead; }
void *wl3_ui_call(void *object, const char *name, int argc, void **args) {
    fobj *o = object;
    (void)argc, (void)args;
    if (!o) return NULL;
    if (!strcmp(name, "get_UniqueId") || !strcmp(name, "get_DisplayName") || !strcmp(name, "get_name")) return (void *)o->text;
    if (!strcmp(name, "get_transform") || !strcmp(name, "get_gameObject")) return o;
    if (!strcmp(name, "get_position")) return o->at;
    if (!strcmp(name, "get_activeInHierarchy")) return &o->object_active;
    return NULL;
}
void wl3_ui_utf8(void *string, char *out, size_t size) {
    out[0] = 0;
    if (string) strncpy_s(out, size, (const char *)string, _TRUNCATE);
}
void *wl3_ui_component(void *object, const char *ns, const char *type) {
    fobj *o = object;
    (void)ns;
    if (!o) return NULL;
    if (!strcmp(type, "Mob")) return o->mob;
    if (!strcmp(type, "InteractableDoor")) return o->door;
    return NULL;
}
int wl3_local_faction(void) { return local_faction; }
int wl3_faction_for_connection(const void *connection) { return connection ? ((const fobj *)connection)->faction : -1; }
static wl3_door_vision_scene_fn scene_slot;
void wl3_door_vision_set_scene_observer(wl3_door_vision_scene_fn observer) { scene_slot = observer; }
static wl3_cq_interact_observer click_slot;
static wl3_cq_interact_receipt_observer receipt_slot;
static bool click_slot_taken, receipt_slot_taken;
int wl3_combat_queue_set_interact_observer(wl3_cq_interact_observer observer) {
    if (click_slot_taken) return 0;
    click_slot = observer;
    return 1;
}
int wl3_combat_queue_set_interact_receipt_observer(wl3_cq_interact_receipt_observer observer) {
    if (receipt_slot_taken) return 0;
    receipt_slot = observer;
    return 1;
}
static uint32_t caller_rva;
DWORD wl3_rva_of(const void *address) {
    (void)address;
    return caller_rva;
}
static uint64_t now;
static uint64_t fake_clock(void) { return now; }

static int creates;
static char event_object;
static void *model_create(bool open, void *toggle, const MethodInfo *m) {
    (void)open, (void)toggle, (void)m;
    ++creates;
    return &event_object;
}
static void *create_from(uint32_t ret, bool open, void *toggle) {
    void *e;
    caller_rva = ret;
    e = dl_toggle_event_detour(open, toggle, NULL);
    caller_rva = 0;
    return e;
}
/* StartInteractionImpl as the disassembly reads: with okToInteract clear nothing changes (with a character it runs
 * FailedToInteract, which writes nothing); with it set currentMobObj = mob.gameObject, then InteractWithModifiers, then
 * ExecuteInteraction, which for a door flips active and calls Create from OnClientExecuteToggleInteraction. */
static int starts;
static bool throw_after_toggle, throw_before_toggle, listener_writes_back, listener_republishes;
static void model_start(void *self, void *mob, uint64_t uid, bool ok, int32_t type, const MethodInfo *m) {
    fobj *d = self;
    (void)uid, (void)type, (void)m;
    ++starts;
    if (!ok) return;
    if (mob) F(void *, d, G_CURRENT_MOB_OBJECT) = mob == &nova ? &nova_go : &ajax_go;
    if (throw_before_toggle) RaiseException(LISTENER_THROW, 0, 0, NULL);
    if (listener_republishes) create_from(WL3_DL_RET_PUBLISH, F(bool, d, G_ACTIVE), d);
    if (!modifiers_allow) return;
    F(bool, d, G_ACTIVE) = !F(bool, d, G_ACTIVE);
    create_from(WL3_DL_RET_TOGGLE, F(bool, d, G_ACTIVE), d);
    if (throw_after_toggle) RaiseException(LISTENER_THROW, 0, 0, NULL);
    if (listener_writes_back) {
        F(bool, d, G_ACTIVE) = !F(bool, d, G_ACTIVE);
        create_from(F(bool, d, G_ACTIVE) ? WL3_DL_RET_ACTIVATE : WL3_DL_RET_DEACTIVATE, F(bool, d, G_ACTIVE), d);
    }
}
static void interact(void *d, void *mob, uint64_t uid, bool ok) { dl_start_detour(d, mob, uid, ok, 0, NULL); }
static bool interact_caught(void *d, void *mob, uint64_t uid, bool ok) {
    __try {
        interact(d, mob, uid, ok);
    } __except (GetExceptionCode() == LISTENER_THROW ? EXCEPTION_EXECUTE_HANDLER : EXCEPTION_CONTINUE_SEARCH) {
        return true;
    }
    return false;
}
static void *got_self, *got_mob;
static uint64_t got_uid;
static bool got_ok;
static int32_t got_type;
static const MethodInfo *got_m;
static void capture_start(void *self, void *mob, uint64_t uid, bool ok, int32_t type, const MethodInfo *m) {
    got_self = self, got_mob = mob, got_uid = uid, got_ok = ok, got_type = type, got_m = m;
}

static void make(fobj *o, char klass, const char *text) {
    memset(o, 0, sizeof(*o));
    o->klass = klass;
    o->text = text;
    o->object_active = true;
}
static void reset(const char *name) {
    scenario = name;
    make(&door, 'D', "_IDcdf102e7");
    door.at[0] = -26.25f, door.at[1] = 37.5f, door.at[2] = -12.0f;
    make(&door2, 'D', "_IDsecond");
    make(&crate, 'C', "_IDcrate");
    make(&nova, 'M', "Nova");
    nova.net = 5940;
    F(int, &nova, G_MOB_FACTION) = 232;
    make(&nova_go, 'G', "Pc_Nova");
    nova_go.mob = &nova;
    make(&ajax, 'M', "Ajax");
    ajax.net = 5942;
    make(&ajax_go, 'G', "Pc_Ajax");
    ajax_go.mob = &ajax;
    make(&door_go, 'G', "Door");
    door_go.door = &door;
    make(&crate_go, 'G', "Crate");
    make(&conn0, 'N', NULL);
    make(&conn1, 'N', NULL);
    F(int, &conn1, G_CONNECTION_ID) = 1;
    conn1.faction = 1;
    make(&conn2, 'N', NULL);
    F(int, &conn2, G_CONNECTION_ID) = 2;
    conn2.faction = 232;
    connections[0] = &conn0, connections[1] = NULL, connections[2] = &conn1, connections[3] = &conn2;
    connection_count = 4;
    active_on = classes_bound = netid_bound = connections_bound = modifiers_allow = true;
    throw_after_toggle = throw_before_toggle = listener_writes_back = listener_republishes = false;
    click_slot_taken = receipt_slot_taken = false;
    local_faction = 232;
    clear_log();
    memset(&dl_book, 0, sizeof(dl_book));
    memset(&dl_rate, 0, sizeof(dl_rate));
    memset(&dl_scene_rate, 0, sizeof(dl_scene_rate));
    memset(&dl_interacting, 0, sizeof(dl_interacting));
    dl_start_original = model_start;
    dl_toggle_event_original = model_create;
    creates = starts = 0;
    caller_rva = 0;
    now = 10000;
    dl_clock_ms = fake_clock;
    CHECK(dl_post() == 1);
    clear_log();
}

static bool refusal_is(const wl3_dl_door_facts *f, const char *text) {
    const char *r = wl3_dl_refusal(f);
    return r && !strcmp(r, text);
}
static void test_rules(void) {
    wl3_dl_book book;
    wl3_dl_step s;
    wl3_dl_door_facts f;
    uint64_t a = wl3_dl_key("_IDa"), b = wl3_dl_key("_IDb");
    unsigned keyless;
    char long_id[WL3_DL_ID_SIZE];
    scenario = "rules: each Create return address names its path, any other address none";
    CHECK(wl3_dl_path_of(WL3_DL_RET_TOGGLE) == WL3_DL_BY_TOGGLE && wl3_dl_path_of(WL3_DL_RET_ACTIVATE) == WL3_DL_BY_ACTIVATE &&
          wl3_dl_path_of(WL3_DL_RET_DEACTIVATE) == WL3_DL_BY_DEACTIVATE && wl3_dl_path_of(WL3_DL_RET_UNLOCK) == WL3_DL_BY_UNLOCK &&
          wl3_dl_path_of(WL3_DL_RET_PUBLISH) == WL3_DL_BY_PUBLISH && wl3_dl_path_of(0xCDD96Fu) == WL3_DL_BY_OTHER && wl3_dl_path_of(0) == WL3_DL_BY_OTHER);
    scenario = "rules: keys differ per id; an empty or missing id has none";
    CHECK(a != b && a != WL3_DL_NO_KEY && b != WL3_DL_NO_KEY && wl3_dl_key(NULL) == WL3_DL_NO_KEY && wl3_dl_key("") == WL3_DL_NO_KEY);
    scenario = "rules: Guid.Empty's string has no key; a door id of zeros and a GUID one digit off have one";
    CHECK(wl3_dl_key("00000000-0000-0000-0000-000000000000") == WL3_DL_NO_KEY && wl3_dl_key("_ID00000000") != WL3_DL_NO_KEY &&
          wl3_dl_key("_IDcdf102e7") != WL3_DL_NO_KEY && wl3_dl_key("00000000-0000-0000-0000-000000000001") != WL3_DL_NO_KEY);
    scenario = "rules: an id that fills the label's buffer has no key; one a byte shorter has one";
    memset(long_id, 'x', sizeof(long_id));
    long_id[WL3_DL_ID_SIZE - 1u] = 0;
    CHECK(wl3_dl_key(long_id) == WL3_DL_NO_KEY);
    long_id[WL3_DL_ID_SIZE - 2u] = 0;
    CHECK(wl3_dl_key(long_id) != WL3_DL_NO_KEY);
    scenario = "rules: a door the book lacks has no earlier state unless the caller gives one; the next state is judged against it";
    memset(&book, 0, sizeof(book));
    s = wl3_dl_observe(&book, a, true, WL3_DL_EARLIER_FROM_BOOK);
    CHECK(!s.known && !s.changed && s.counted && s.changes == 0);
    s = wl3_dl_observe(&book, a, true, WL3_DL_EARLIER_FROM_BOOK);
    CHECK(s.known && s.was_open && !s.changed && s.changes == 0);
    s = wl3_dl_observe(&book, a, false, WL3_DL_EARLIER_FROM_BOOK);
    CHECK(s.known && s.was_open && s.changed && s.changes == 1);
    scenario = "rules: a state the caller knows stands for the earlier one, over the book's";
    s = wl3_dl_observe(&book, a, true, WL3_DL_EARLIER_OPEN);
    CHECK(s.known && s.was_open && !s.changed && s.changes == 1);
    s = wl3_dl_observe(&book, b, true, WL3_DL_EARLIER_CLOSED);
    CHECK(s.known && !s.was_open && s.changed && s.changes == 1);
    scenario = "rules: a scene start sets the state and starts the count again";
    wl3_dl_scene_start(&book, a, false);
    s = wl3_dl_observe(&book, a, true, WL3_DL_EARLIER_FROM_BOOK);
    CHECK(s.known && !s.was_open && s.changed && s.changes == 1);
    scenario = "rules: a door with no key gets no entry: no earlier state from the book, nothing counted, even after its scene start";
    wl3_dl_scene_start(&book, WL3_DL_NO_KEY, false);
    s = wl3_dl_observe(&book, WL3_DL_NO_KEY, true, WL3_DL_EARLIER_FROM_BOOK);
    CHECK(!s.known && !s.counted);
    s = wl3_dl_observe(&book, WL3_DL_NO_KEY, true, WL3_DL_EARLIER_FROM_BOOK);
    CHECK(!s.known && !s.counted);
    s = wl3_dl_observe(&book, WL3_DL_NO_KEY, false, WL3_DL_EARLIER_OPEN);
    CHECK(s.known && s.changed && !s.counted && s.changes == 0);
    keyless = 0;
    for (unsigned i = 0; i < WL3_DL_DOORS; ++i) keyless += book.door[i].used && book.door[i].key == WL3_DL_NO_KEY;
    CHECK(keyless == 0);
    scenario = "rules: outside an interaction a toggle's earlier state is the other one, any other path's the book's; a line for a change "
               "or no earlier state, none for a known unchanged state";
    memset(&book, 0, sizeof(book));
    CHECK(wl3_dl_change_wants_line(&book, a, true, WL3_DL_BY_TOGGLE, &s) && s.known && !s.was_open && s.changed && s.changes == 1);
    CHECK(wl3_dl_change_wants_line(&book, b, true, WL3_DL_BY_UNLOCK, &s) && !s.known);
    CHECK(!wl3_dl_change_wants_line(&book, b, true, WL3_DL_BY_PUBLISH, &s) && s.known && !s.changed);
    CHECK(wl3_dl_change_wants_line(&book, b, false, WL3_DL_BY_DEACTIVATE, &s) && s.changed && s.changes == 1);
    CHECK(wl3_dl_change_wants_line(&book, WL3_DL_NO_KEY, true, WL3_DL_BY_TOGGLE, &s) && s.known && !s.was_open && s.changed && !s.counted);
    CHECK(wl3_dl_change_wants_line(&book, WL3_DL_NO_KEY, true, WL3_DL_BY_PUBLISH, &s) && wl3_dl_change_wants_line(&book, WL3_DL_NO_KEY, true, WL3_DL_BY_PUBLISH, &s) &&
          !s.known);
    scenario = "rules: a full book gives a new door the entry touched longest ago, and keeps the rest";
    memset(&book, 0, sizeof(book));
    for (unsigned i = 0; i < WL3_DL_DOORS; ++i) wl3_dl_scene_start(&book, 1000u + i, true);
    (void)wl3_dl_observe(&book, 1000u, true, WL3_DL_EARLIER_FROM_BOOK);
    wl3_dl_scene_start(&book, 5u, false);
    s = wl3_dl_observe(&book, 1001u, true, WL3_DL_EARLIER_FROM_BOOK);
    CHECK(!s.known);
    s = wl3_dl_observe(&book, 1000u, false, WL3_DL_EARLIER_FROM_BOOK);
    CHECK(s.known && s.changed);
    s = wl3_dl_observe(&book, 5u, true, WL3_DL_EARLIER_FROM_BOOK);
    CHECK(s.known && !s.was_open && s.changed);
    scenario = "rules: a state that moved is applied, accepted or not; one that didn't is a refusal, or accepted and changed back when a "
               "Create inside moved it, else accepted and not applied";
    CHECK(wl3_dl_outcome_of(true, false, true, false) == WL3_DL_APPLIED && wl3_dl_outcome_of(false, false, true, false) == WL3_DL_REFUSED_BUT_APPLIED &&
          wl3_dl_outcome_of(true, true, false, true) == WL3_DL_APPLIED && wl3_dl_outcome_of(false, false, false, false) == WL3_DL_REFUSED &&
          wl3_dl_outcome_of(false, false, false, true) == WL3_DL_REFUSED && wl3_dl_outcome_of(true, false, false, false) == WL3_DL_NOT_APPLIED &&
          wl3_dl_outcome_of(true, true, true, false) == WL3_DL_NOT_APPLIED && wl3_dl_outcome_of(true, false, false, true) == WL3_DL_CHANGED_BACK);
    scenario = "rules: with a character the host asks open, destroyed, held, the object's activity, then a finishing interaction, in that order";
    memset(&f, 0, sizeof(f));
    f.has_mob = f.object_active = true;
    CHECK(wl3_dl_refusal(&f) == NULL);
    f.done = true;
    CHECK(refusal_is(&f, "an interaction with the door is finishing"));
    f.object_active = false;
    CHECK(refusal_is(&f, "the door's object is inactive"));
    f.held = true;
    CHECK(refusal_is(&f, "another interaction holds the door"));
    f.destroyed = true;
    CHECK(refusal_is(&f, "the door is destroyed"));
    f.open = true;
    CHECK(refusal_is(&f, "the door is open"));
    scenario = "rules: with no character only destroyed and the object's activity count, destroyed first";
    memset(&f, 0, sizeof(f));
    f.open = f.held = f.done = f.object_active = true;
    CHECK(wl3_dl_refusal(&f) == NULL);
    f.object_active = false;
    CHECK(refusal_is(&f, "the door's object is inactive"));
    f.destroyed = true;
    CHECK(refusal_is(&f, "the door is destroyed"));
}

static void test_lines(void) {
    char out[1024];
    wl3_dl_guests guests = {{1, 2}, {1, 232}, 2, true, false}, none = {{0}, {0}, 0, true, false}, unread = {{0}, {0}, 0, false, false};
    wl3_dl_step counted = {true, false, true, true, 1}, uncounted = {true, false, true, false, 0};
    wl3_dl_interaction i;
    wl3_dl_change c;
    wl3_dl_thrown t;
    wl3_dl_request r;
    wl3_dl_receipt rc;
    wl3_dl_where w = {"_IDd", {1.0f, 2.0f, 3.0f}, true}, bare = {"_IDd", {0}, false};
    wl3_dl_who nova_who = {"Nova", 5940, 232, true};
    memset(&i, 0, sizeof(i));
    i.door = w, i.by = nova_who, i.uid = 77, i.outcome = WL3_DL_APPLIED, i.after_open = true, i.step = counted, i.local = 232;
    scenario = "lines: an accepted interaction as a guest receives it";
    wl3_dl_format_interaction(out, sizeof(out), &i);
    CHECK(!strcmp(out, "door_log: door _IDd at (1.00,2.00,3.00) closed -> open, change 1 since its scene start: interaction uid=77 type=0 by "
                       "Nova (net=5940 faction=232), accepted; the host's answer as received here local=232"));
    scenario = "lines: a door with no id is uncounted";
    i.step = uncounted;
    wl3_dl_format_interaction(out, sizeof(out), &i);
    CHECK(strstr(out, " closed -> open, uncounted (no UniqueId): interaction uid=77") != NULL);
    scenario = "lines: a refused answer that changed the state anyway says so";
    i.step = counted, i.outcome = WL3_DL_REFUSED_BUT_APPLIED;
    wl3_dl_format_interaction(out, sizeof(out), &i);
    CHECK(strstr(out, " closed -> open, change 1 since its scene start: interaction uid=77 type=0 by Nova (net=5940 faction=232), refused but "
                      "applied; the host's answer as received here") != NULL);
    scenario = "lines: the host's refusal names its reason, the holder and the guest connections it sees";
    i.outcome = WL3_DL_REFUSED, i.after_open = false, i.host = true, i.local = 0, i.refusal = "another interaction holds the door", i.holder = "Ajax",
    i.guests = &guests;
    wl3_dl_format_interaction(out, sizeof(out), &i);
    CHECK(!strcmp(out, "door_log: door _IDd at (1.00,2.00,3.00) stays closed: interaction uid=77 type=0 by Nova (net=5940 faction=232), refused "
                       "(here: another interaction holds the door, held by Ajax); the host's answer, guest connections now: 1 (faction 1), 2 (faction "
                       "232) local=0"));
    scenario = "lines: a refusal whose tests all pass here says so; no guest connection, and connections not readable";
    i.refusal = NULL, i.holder = "", i.guests = &none;
    wl3_dl_format_interaction(out, sizeof(out), &i);
    CHECK(strstr(out, "refused (here: every refusal test passes); the host's answer, guest connections now: none local=0") != NULL);
    i.guests = &unread;
    wl3_dl_format_interaction(out, sizeof(out), &i);
    CHECK(strstr(out, "; the host's answer, guest connections not readable local=0") != NULL);
    i.guests = NULL;
    wl3_dl_format_interaction(out, sizeof(out), &i);
    CHECK(strstr(out, "; the host's answer, guest connections not readable local=0") != NULL);
    scenario = "lines: past the connection cap the list says there are more";
    guests.more = true;
    i.guests = &guests;
    wl3_dl_format_interaction(out, sizeof(out), &i);
    CHECK(strstr(out, "guest connections now: 1 (faction 1), 2 (faction 232), more local=0") != NULL);
    guests.more = false;
    scenario = "lines: accepted but not applied, accepted and changed back, an open door that closes, no character, no position";
    i.outcome = WL3_DL_NOT_APPLIED, i.host = false, i.local = 1;
    wl3_dl_format_interaction(out, sizeof(out), &i);
    CHECK(strstr(out, " stays closed: interaction uid=77 type=0 by Nova (net=5940 faction=232), accepted but not applied here; the host's "
                      "answer as received here local=1") != NULL);
    i.outcome = WL3_DL_CHANGED_BACK;
    wl3_dl_format_interaction(out, sizeof(out), &i);
    CHECK(strstr(out, " stays closed: interaction uid=77 type=0 by Nova (net=5940 faction=232), accepted, applied and changed back here; "
                      "the host's answer as received here local=1") != NULL);
    i.outcome = WL3_DL_APPLIED, i.before_open = true, i.after_open = false, i.step.changes = 3, i.by.present = false, i.door = bare, i.type = 4;
    wl3_dl_format_interaction(out, sizeof(out), &i);
    CHECK(!strcmp(out, "door_log: door _IDd open -> closed, change 3 since its scene start: interaction uid=77 type=4 by no character (a trigger "
                       "or an instant interaction), accepted; the host's answer as received here local=1"));
    scenario = "lines: an answer that threw while it was applied gives the uid and the state now";
    memset(&t, 0, sizeof(t));
    t.door = w, t.uid = 78, t.now_open = true, t.step = counted, t.local = 1;
    wl3_dl_format_thrown(out, sizeof(out), &t);
    CHECK(!strcmp(out, "door_log: door _IDd at (1.00,2.00,3.00) closed -> open, change 1 since its scene start: interaction uid=78 threw while "
                       "applying it here local=1"));
    t.now_open = false;
    wl3_dl_format_thrown(out, sizeof(out), &t);
    CHECK(strstr(out, " stays closed: interaction uid=78 threw while applying it here local=1") != NULL);
    scenario = "lines: a change outside an interaction names Create's caller; an unknown earlier state says so; another caller gives its address";
    memset(&c, 0, sizeof(c));
    c.door = bare, c.path = WL3_DL_BY_ACTIVATE, c.caller = WL3_DL_RET_ACTIVATE, c.destroyed = true, c.open = true, c.step = counted;
    c.step.changes = 2;
    wl3_dl_format_change(out, sizeof(out), &c);
    CHECK(!strcmp(out, "door_log: door _IDd closed -> open, change 2 since its scene start: InteractableToggle.OnClientActivate, destroyed=1, no "
                       "interaction local=0"));
    c.destroyed = false;
    wl3_dl_format_change(out, sizeof(out), &c);
    CHECK(strstr(out, ": InteractableToggle.OnClientActivate, no interaction local=0") != NULL);
    c.path = WL3_DL_BY_DEACTIVATE, c.open = false, c.step.was_open = true;
    wl3_dl_format_change(out, sizeof(out), &c);
    CHECK(strstr(out, " open -> closed, change 2 since its scene start: InteractableToggle.OnClientDeactivate, no interaction") != NULL);
    c.path = WL3_DL_BY_UNLOCK, c.step.known = false, c.open = true;
    wl3_dl_format_change(out, sizeof(out), &c);
    CHECK(!strcmp(out, "door_log: door _IDd now open (no earlier state on this PC): InteractableToggle.OnClientUnlock, no interaction local=0"));
    c.path = WL3_DL_BY_PUBLISH;
    wl3_dl_format_change(out, sizeof(out), &c);
    CHECK(strstr(out, ": InteractableToggle.PublishToggleEvent, no interaction") != NULL);
    c.path = WL3_DL_BY_OTHER, c.caller = 0xABCDEu;
    wl3_dl_format_change(out, sizeof(out), &c);
    CHECK(strstr(out, ": a call returning to 0xABCDE, no interaction") != NULL);
    c.path = WL3_DL_BY_TOGGLE;
    wl3_dl_format_change(out, sizeof(out), &c);
    CHECK(strstr(out, ": InteractableToggle.OnClientExecuteToggleInteraction, no interaction") != NULL);
    scenario = "lines: on the host a change outside an interaction lists the guest connections it sees";
    c.host = true, c.guests = &guests;
    wl3_dl_format_change(out, sizeof(out), &c);
    CHECK(strstr(out, ", no interaction; on the host, guest connections now: 1 (faction 1), 2 (faction 232) local=0") != NULL);
    scenario = "lines: a scene start's open door";
    wl3_dl_format_scene_start(out, sizeof(out), &w, 1);
    CHECK(!strcmp(out, "door_log: door _IDd at (1.00,2.00,3.00) is open at its scene start local=1"));
    scenario = "lines: a click sent to the host, the host's own, one combat_queue held";
    memset(&r, 0, sizeof(r));
    r.door = w, r.by = nova_who, r.runs_now = true, r.local = 232;
    wl3_dl_format_request(out, sizeof(out), &r);
    CHECK(!strcmp(out, "door_log: door _IDd at (1.00,2.00,3.00) request: Nova (net=5940 faction=232) clicked it (type=0), here closed; sent "
                       "to the host local=232"));
    r.host = true, r.local = 0, r.open = true;
    wl3_dl_format_request(out, sizeof(out), &r);
    CHECK(strstr(out, " clicked it (type=0), here open; the host's own, runs now local=0") != NULL);
    r.runs_now = false;
    wl3_dl_format_request(out, sizeof(out), &r);
    CHECK(strstr(out, " here open; held or refused by combat_queue, whose lines say which local=0") != NULL);
    scenario = "lines: a guest's request as the host receives it, run now or held";
    memset(&rc, 0, sizeof(rc));
    rc.door = w, rc.by = nova_who, rc.runs_now = true, rc.sender = 232, rc.local = 0;
    wl3_dl_format_receipt(out, sizeof(out), &rc);
    CHECK(!strcmp(out, "door_log: door _IDd at (1.00,2.00,3.00) request received from faction 232: Nova (net=5940 faction=232), here closed; the "
                       "host runs it now local=0"));
    rc.runs_now = false, rc.open = true;
    wl3_dl_format_receipt(out, sizeof(out), &rc);
    CHECK(strstr(out, ", here open; held or refused by combat_queue, whose lines say which local=0") != NULL);
    scenario = "lines: a line cut at the buffer ends terminated, and a door with no id says so";
    w.id = "";
    CHECK(wl3_dl_format_scene_start(out, 24, &w, 1) == 23 && strlen(out) == 23 && !strncmp(out, "door_log: door (no id) ", 23));
}

static void test_interactions(void) {
    reset("interaction: a guest's accepted one is one line, from StartInteractionImpl, with the uid; Create's call inside it adds none");
    interact(&door, &nova, 9001, true);
    CHECK(starts == 1 && creates == 1 && F(bool, &door, G_ACTIVE) && lines == 1 &&
          logged("door_log: door _IDcdf102e7 at (-26.25,37.50,-12.00) closed -> open, change 1 since its scene start: interaction uid=9001 "
                 "type=0 by Nova (net=5940 faction=232), accepted; the host's answer as received here local=232\n"));
    reset("interaction: the host's line for the same answer names the guest connections, the host's own and the empty slot left out");
    local_faction = 0;
    interact(&door, &nova, 9001, true);
    CHECK(lines == 1 && logged("accepted; the host's answer, guest connections now: 1 (faction 1), 2 (faction 232) local=0\n"));
    reset("interaction: the host lists at most the cap of guest connections, then says there are more");
    local_faction = 0;
    for (unsigned k = 0; k < WL3_DL_CONNECTIONS + 2u; ++k) {
        make(&many[k], 'N', NULL);
        F(int, &many[k], G_CONNECTION_ID) = 10 + (int)k;
        many[k].faction = 1;
        connections[k + 1] = &many[k];
    }
    connection_count = (int)WL3_DL_CONNECTIONS + 3;
    interact(&door, &nova, 9001, true);
    CHECK(lines == 1 && logged("guest connections now: 10 (faction 1), ") && count_of(" (faction 1)") == (int)WL3_DL_CONNECTIONS &&
          logged(" (faction 1), more local=0\n"));
    reset("interaction: without get_connections the host's line says the connections can't be read");
    local_faction = 0;
    connections_bound = false;
    CHECK(dl_post() == 1);
    clear_log();
    interact(&door, &nova, 9001, true);
    CHECK(lines == 1 && logged("guest connections not readable local=0\n"));
    reset("interaction: a door open on the host and shut on a guest: the host refuses because it is open, and the guest's copy fails no test");
    local_faction = 0;
    F(bool, &door, G_ACTIVE) = true;
    interact(&door, &nova, 9002, false);
    local_faction = 232;
    F(bool, &door, G_ACTIVE) = false;
    interact(&door, &nova, 9002, false);
    CHECK(starts == 2 && creates == 0 && lines == 2 &&
          logged("stays open: interaction uid=9002 type=0 by Nova (net=5940 faction=232), refused (here: the door is open); the host's answer, guest") &&
          logged("stays closed: interaction uid=9002 type=0 by Nova (net=5940 faction=232), refused (here: every refusal test passes); the host's "
                 "answer as received here local=232\n"));
    reset("interaction: a refusal while another character holds the door names that character");
    F(void *, &door, G_CURRENT_MOB_OBJECT) = &ajax_go;
    interact(&door, &nova, 9003, false);
    CHECK(lines == 1 && logged("refused (here: another interaction holds the door, held by Ajax); "));
    reset("interaction: a holder with no Mob is named by its object, and one with no name says so");
    F(void *, &door, G_CURRENT_MOB_OBJECT) = &crate_go;
    interact(&door, &nova, 9004, false);
    crate_go.text = NULL;
    interact(&door, &nova, 9005, false);
    CHECK(lines == 2 && logged("held by Crate); ") && logged("held by an object with no name); "));
    reset("interaction: a holder destroyed on the Unity side doesn't hold the door, and isn't named");
    F(void *, &door, G_CURRENT_MOB_OBJECT) = &ajax_go;
    ajax_go.dead = true;
    interact(&door, &nova, 9011, false);
    CHECK(lines == 1 && logged("uid=9011 type=0 by Nova (net=5940 faction=232), refused (here: every refusal test passes); "));
    reset("interaction: a closed door with a character and a finishing interaction gives that reason");
    F(bool, &door, G_DONE) = true;
    interact(&door, &nova, 9012, false);
    CHECK(lines == 1 && logged("uid=9012 type=0 by Nova (net=5940 faction=232), refused (here: an interaction with the door is finishing); "));
    reset("interaction: a destroyed door, and with no character an inactive object");
    F(bool, &door, G_DESTROYED) = true;
    interact(&door, &nova, 9006, false);
    F(bool, &door, G_DESTROYED) = false;
    door.object_active = false;
    interact(&door, NULL, 9007, false);
    CHECK(lines == 2 && logged("uid=9006 type=0 by Nova (net=5940 faction=232), refused (here: the door is destroyed)") &&
          logged("uid=9007 type=0 by no character (a trigger or an instant interaction), refused (here: the door's object is inactive)"));
    reset("interaction: a character destroyed on the Unity side is judged as none, as the game's op_Inequality does");
    F(bool, &door, G_ACTIVE) = true;
    nova.dead = true;
    interact(&door, &nova, 9013, false);
    CHECK(lines == 1 && logged("stays open: interaction uid=9013 type=0 by Nova (net=5940 faction=232), refused (here: every refusal test passes)"));
    reset("interaction: accepted but stopped by the door's modifiers on this PC: no Create, the state kept, one line");
    modifiers_allow = false;
    interact(&door, &nova, 9008, true);
    CHECK(creates == 0 && !F(bool, &door, G_ACTIVE) && lines == 1 && logged("stays closed: interaction uid=9008") &&
          logged("accepted but not applied here; "));
    reset("interaction: a Create inside that reports the state as it was is still not applied");
    modifiers_allow = false;
    listener_republishes = true;
    interact(&door, &nova, 9014, true);
    CHECK(creates == 1 && lines == 1 && logged("stays closed: interaction uid=9014") && logged("accepted but not applied here; "));
    reset("interaction: a listener that writes the door back inside the answer: applied and changed back, one line, no change counted");
    listener_writes_back = true;
    interact(&door, &nova, 9015, true);
    CHECK(creates == 2 && !F(bool, &door, G_ACTIVE) && lines == 1 &&
          logged("stays closed: interaction uid=9015 type=0 by Nova (net=5940 faction=232), accepted, applied and changed back here; "));
    F(void *, &door, G_CURRENT_MOB_OBJECT) = NULL;
    listener_writes_back = false;
    interact(&door, &nova, 9016, true);
    CHECK(logged("closed -> open, change 1 since its scene start: interaction uid=9016"));
    reset("interaction: two answers count the door's changes; a scene start starts the count again");
    interact(&door, &nova, 1, true);
    F(void *, &door, G_CURRENT_MOB_OBJECT) = NULL;
    interact(&door, &nova, 2, true);
    CHECK(logged("closed -> open, change 1 since") && logged("open -> closed, change 2 since"));
    dl_scene_seen(&door);
    interact(&door, &nova, 3, true);
    CHECK(count_of("change 1 since") == 2);
    reset("interaction: a door with no UniqueId is uncounted, every time");
    door.text = "";
    dl_scene_seen(&door);
    interact(&door, &nova, 4, true);
    F(void *, &door, G_CURRENT_MOB_OBJECT) = NULL;
    interact(&door, &nova, 5, true);
    CHECK(lines == 2 && count_of(", uncounted (no UniqueId): interaction uid=") == 2 && logged("door_log: door (no id) at (-26.25,37.50,-12.00) closed -> open"));
    reset("interaction: a door whose UniqueId is Guid.Empty's string is uncounted, every time, and its line gives that string");
    door.text = "00000000-0000-0000-0000-000000000000";
    dl_scene_seen(&door);
    interact(&door, &nova, 6, true);
    F(void *, &door, G_CURRENT_MOB_OBJECT) = NULL;
    interact(&door, &nova, 7, true);
    CHECK(lines == 2 && count_of(", uncounted (no UniqueId): interaction uid=") == 2 &&
          logged("door_log: door 00000000-0000-0000-0000-000000000000 at (-26.25,37.50,-12.00) open -> closed, uncounted (no UniqueId): "
                 "interaction uid=7"));
    reset("interaction: another interactable runs as in the base game with no line, and so does a door while door_log is inactive");
    interact(&crate, &nova, 5, true);
    active_on = false;
    interact(&door, &nova, 6, true);
    CHECK(starts == 2 && creates == 2 && lines == 0 && F(bool, &crate, G_ACTIVE) && F(bool, &door, G_ACTIVE));
    reset("interaction: the original gets the call's own arguments");
    dl_start_original = capture_start;
    dl_start_detour(&door, &nova, 0x123456789ull, true, 4, (const MethodInfo *)&netid_method);
    CHECK(got_self == &door && got_mob == &nova && got_uid == 0x123456789ull && got_ok && got_type == 4 && got_m == (const MethodInfo *)&netid_method);
}

static void test_throws(void) {
    reset("throw: a listener throws after the toggle: the exception goes on, one line with the uid and the state now, the door released");
    throw_after_toggle = true;
    CHECK(interact_caught(&door, &nova, 9020, true));
    CHECK(F(bool, &door, G_ACTIVE) && creates == 1 && lines == 1 && dl_interacting.door == NULL &&
          logged("door_log: door _IDcdf102e7 at (-26.25,37.50,-12.00) closed -> open, change 1 since its scene start: interaction uid=9020 threw "
                 "while applying it here local=232\n"));
    scenario = "throw: the door's next Create is its own line, against the state the throw's line recorded";
    F(bool, &door, G_ACTIVE) = false;
    create_from(WL3_DL_RET_DEACTIVATE, false, &door);
    CHECK(lines == 2 && logged("open -> closed, change 2 since its scene start: InteractableToggle.OnClientDeactivate"));
    reset("throw: before any change: the state stays, and the line says so");
    throw_before_toggle = true;
    CHECK(interact_caught(&door, &nova, 9021, true));
    CHECK(!F(bool, &door, G_ACTIVE) && creates == 0 && lines == 1 && dl_interacting.door == NULL &&
          logged("stays closed: interaction uid=9021 threw while applying it here local=232\n"));
    reset("throw: an interaction with another door outside it is restored after the throw");
    dl_interacting.door = &door2;
    throw_after_toggle = true;
    CHECK(interact_caught(&door, &nova, 9022, true) && dl_interacting.door == &door2);
}

static void test_changes(void) {
    reset("change: a door destroyed outside an interaction, after its scene start: one line with Create's caller and the count; the event returned");
    dl_scene_seen(&door);
    F(bool, &door, G_DESTROYED) = true;
    F(bool, &door, G_ACTIVE) = true;
    CHECK(create_from(WL3_DL_RET_ACTIVATE, true, &door) == &event_object && creates == 1 && lines == 1 &&
          logged("door_log: door _IDcdf102e7 at (-26.25,37.50,-12.00) closed -> open, change 1 since its scene start: "
                 "InteractableToggle.OnClientActivate, destroyed=1, no interaction local=232\n"));
    reset("change: an activate, then an unlock that leaves it open (no line), then a deactivate");
    dl_scene_seen(&door);
    F(bool, &door, G_ACTIVE) = true;
    create_from(WL3_DL_RET_ACTIVATE, true, &door);
    create_from(WL3_DL_RET_UNLOCK, true, &door);
    F(bool, &door, G_ACTIVE) = false;
    create_from(WL3_DL_RET_DEACTIVATE, false, &door);
    CHECK(creates == 3 && lines == 2 && logged("closed -> open, change 1 since its scene start: InteractableToggle.OnClientActivate, no interaction") &&
          logged("open -> closed, change 2 since its scene start: InteractableToggle.OnClientDeactivate, no interaction"));
    reset("change: on the host it lists the guest connections");
    local_faction = 0;
    dl_scene_seen(&door);
    F(bool, &door, G_ACTIVE) = true;
    create_from(WL3_DL_RET_ACTIVATE, true, &door);
    CHECK(lines == 1 && logged("no interaction; on the host, guest connections now: 1 (faction 1), 2 (faction 232) local=0\n"));
    reset("change: a door with no scene start in the book: its first unlock says so, the next state is judged against it");
    F(bool, &door, G_ACTIVE) = true;
    create_from(WL3_DL_RET_UNLOCK, true, &door);
    create_from(WL3_DL_RET_PUBLISH, true, &door);
    CHECK(lines == 1 && logged("door_log: door _IDcdf102e7 at (-26.25,37.50,-12.00) now open (no earlier state on this PC): "
                               "InteractableToggle.OnClientUnlock"));
    reset("change: a door with no UniqueId has no earlier state outside a toggle, and every Create on it is a line");
    door.text = "";
    dl_scene_seen(&door);
    F(bool, &door, G_ACTIVE) = true;
    create_from(WL3_DL_RET_PUBLISH, true, &door);
    create_from(WL3_DL_RET_PUBLISH, true, &door);
    CHECK(lines == 2 && count_of("door_log: door (no id) at (-26.25,37.50,-12.00) now open (no earlier state on this PC): "
                                 "InteractableToggle.PublishToggleEvent, no interaction") == 2);
    create_from(WL3_DL_RET_TOGGLE, false, &door);
    CHECK(lines == 3 && logged("door_log: door (no id) at (-26.25,37.50,-12.00) open -> closed, uncounted (no UniqueId): "
                               "InteractableToggle.OnClientExecuteToggleInteraction, no interaction"));
    reset("change: a toggle outside an interaction knows its earlier state without the book");
    F(bool, &door, G_ACTIVE) = true;
    create_from(WL3_DL_RET_TOGGLE, true, &door);
    CHECK(lines == 1 && logged("closed -> open, change 1 since its scene start: InteractableToggle.OnClientExecuteToggleInteraction"));
    reset("change: an unknown caller gives its address");
    dl_scene_seen(&door);
    create_from(0xABCDEu, true, &door);
    CHECK(lines == 1 && logged(": a call returning to 0xABCDE, no interaction"));
    reset("change: a Create for another door during an interaction is that door's own line");
    dl_scene_seen(&door2);
    dl_interacting.door = &door;
    create_from(WL3_DL_RET_ACTIVATE, true, &door2);
    CHECK(lines == 1 && logged("door_log: door _IDsecond at (0.00,0.00,0.00) closed -> open"));
    reset("change: after an interaction's line a Create on the same door is its own line again");
    interact(&door, &nova, 9010, true);
    F(bool, &door, G_ACTIVE) = false;
    create_from(WL3_DL_RET_DEACTIVATE, false, &door);
    CHECK(dl_interacting.door == NULL && lines == 2 && logged("open -> closed, change 2 since its scene start: InteractableToggle.OnClientDeactivate"));
    reset("change: a Create for no door, and for a door while door_log is inactive: the event returned and no line");
    CHECK(create_from(WL3_DL_RET_ACTIVATE, true, &crate) == &event_object);
    CHECK(create_from(WL3_DL_RET_ACTIVATE, true, NULL) == &event_object);
    active_on = false;
    CHECK(create_from(WL3_DL_RET_ACTIVATE, true, &door) == &event_object && creates == 3 && lines == 0);
}

static void test_scene_and_click(void) {
    reset("scene start: an open door is a line, a closed one none; both are in the book for the next change");
    F(bool, &door, G_ACTIVE) = true;
    scene_slot(&door);
    scene_slot(&door2);
    CHECK(lines == 1 && logged("door_log: door _IDcdf102e7 at (-26.25,37.50,-12.00) is open at its scene start local=232\n"));
    F(bool, &door2, G_ACTIVE) = true;
    create_from(WL3_DL_RET_ACTIVATE, true, &door2);
    CHECK(lines == 2 && logged("door_log: door _IDsecond at (0.00,0.00,0.00) closed -> open, change 1 since its scene start"));
    reset("scene start: not a door, or door_log inactive: no line");
    scene_slot(&crate);
    active_on = false;
    F(bool, &door, G_ACTIVE) = true;
    scene_slot(&door);
    CHECK(lines == 0);
    reset("scene start: its lines have their own budget, so a scene of open doors leaves the change lines theirs");
    F(bool, &door, G_ACTIVE) = true;
    for (unsigned k = 0; k < WL3_TURNLOG_BURST + 3u; ++k) scene_slot(&door);
    CHECK(count_of("is open at its scene start") == (int)WL3_TURNLOG_BURST);
    interact(&door, &nova, 7, true);
    CHECK(logged("open -> closed, change 1 since its scene start: interaction uid=7"));
    reset("click: a guest's click on a door, sent to the host; on the host one combat_queue held");
    click_slot(&nova_go, &door_go, 0, true);
    local_faction = 0;
    F(bool, &door, G_ACTIVE) = true;
    click_slot(&nova_go, &door_go, 0, false);
    CHECK(lines == 2 &&
          logged("door_log: door _IDcdf102e7 at (-26.25,37.50,-12.00) request: Nova (net=5940 faction=232) clicked it (type=0), here closed; sent to "
                 "the host local=232\n") &&
          logged("clicked it (type=0), here open; held or refused by combat_queue, whose lines say which local=0\n"));
    reset("click: the host's own click sent on; a click with no character object");
    local_faction = 0;
    click_slot(&ajax_go, &door_go, 0, true);
    click_slot(NULL, &door_go, 0, true);
    CHECK(lines == 2 && logged("request: Ajax (net=5942 faction=0) clicked it (type=0), here closed; the host's own, runs now local=0") &&
          logged("request: no character (a trigger or an instant interaction) clicked it"));
    reset("click: on something else, on nothing, and with door_log inactive: no line");
    click_slot(&nova_go, &crate_go, 0, true);
    click_slot(&nova_go, NULL, 0, true);
    active_on = false;
    click_slot(&nova_go, &door_go, 0, true);
    CHECK(lines == 0);
    reset("receipt: a guest's request on the host, run now and held");
    local_faction = 0;
    receipt_slot(&nova_go, &door_go, 232, true);
    receipt_slot(&nova_go, &door_go, 232, false);
    CHECK(lines == 2 &&
          logged("door_log: door _IDcdf102e7 at (-26.25,37.50,-12.00) request received from faction 232: Nova (net=5940 faction=232), here closed; "
                 "the host runs it now local=0\n") &&
          logged("request received from faction 232: Nova (net=5940 faction=232), here closed; held or refused by combat_queue, whose lines say which "
                 "local=0\n"));
    reset("receipt: bytes that named no object, something else, and door_log inactive: no line");
    local_faction = 0;
    receipt_slot(NULL, NULL, 1, true);
    receipt_slot(&nova_go, &crate_go, 1, true);
    active_on = false;
    receipt_slot(&nova_go, &door_go, 1, true);
    CHECK(lines == 0);
}

static void test_rate(void) {
    char line[200];
    reset("rate: past the burst the lines drop and the book still follows; the next line says how many dropped");
    for (unsigned k = 0; k < WL3_TURNLOG_BURST + 2u; ++k) {
        F(void *, &door, G_CURRENT_MOB_OBJECT) = NULL;
        interact(&door, &nova, k, true);
    }
    CHECK(count_of("interaction uid=") == (int)WL3_TURNLOG_BURST && lines == (int)WL3_TURNLOG_BURST);
    now += WL3_TURNLOG_REFILL_MS;
    F(void *, &door, G_CURRENT_MOB_OBJECT) = NULL;
    interact(&door, &nova, 99, true);
    snprintf(line, sizeof(line), "door_log: 2 door lines were dropped by the rate limit\ndoor_log: door _IDcdf102e7 at (-26.25,37.50,-12.00) "
                                 "closed -> open, change %u since",
             WL3_TURNLOG_BURST + 3u);
    CHECK(logged(line));
    reset("rate: the last line before the total says so");
    dl_rate.primed = true;
    dl_rate.stamp = now;
    dl_rate.tokens = 1;
    dl_rate.written = WL3_TURNLOG_TOTAL - 1u;
    interact(&door, &nova, 1, false);
    interact(&door, &nova, 2, false);
    CHECK(lines == 2 && logged("uid=1 ") && logged("door_log: the door lines reach their limit after this one\n") && !logged("uid=2 "));
}

static wl3_door_log_answer seen_answer[4];
static int seen_answers, seen_changes, lines_at_answer;
static char seen_change_id[64];
static uint64_t seen_change_key;
static void record_answer(const wl3_door_log_answer *a) {
    lines_at_answer = lines;
    if (seen_answers < 4) seen_answer[seen_answers] = *a;
    ++seen_answers;
}
static void record_change(void *d, const char *id, uint64_t key) {
    (void)d;
    strcpy_s(seen_change_id, sizeof(seen_change_id), id);
    seen_change_key = key;
    ++seen_changes;
}
static void other_answer(const wl3_door_log_answer *a) { (void)a; }
static void test_observers(void) {
    reset("observers: an answer is told after its line, with the id and its key read before the original, the uid, ok and this PC's faction");
    seen_answers = seen_changes = 0;
    CHECK(wl3_door_log_set_answer_observer(record_answer) && wl3_door_log_set_change_observer(record_change));
    interact(&door, &nova, 9101, true);
    CHECK(seen_answers == 1 && lines_at_answer == 1 && seen_answer[0].door == &door && !strcmp(seen_answer[0].unique_id, "_IDcdf102e7") &&
          seen_answer[0].key == wl3_dl_key("_IDcdf102e7") && seen_answer[0].uid == 9101 && seen_answer[0].ok && !seen_answer[0].threw &&
          seen_answer[0].local == 232 && seen_changes == 0);
    scenario = "observers: an answer whose line the rate limit drops is still told";
    dl_rate.primed = true;
    dl_rate.stamp = now;
    dl_rate.tokens = 0;
    F(void *, &door, G_CURRENT_MOB_OBJECT) = NULL;
    interact(&door, &nova, 9102, false);
    CHECK(seen_answers == 2 && seen_answer[1].uid == 9102 && !seen_answer[1].ok && lines == 1);
    reset("observers: an answer that throws is told once, with threw set, from the unwinding");
    seen_answers = 0;
    CHECK(wl3_door_log_set_answer_observer(record_answer));
    throw_after_toggle = true;
    CHECK(interact_caught(&door, &nova, 9103, true));
    CHECK(seen_answers == 1 && seen_answer[0].threw && seen_answer[0].uid == 9103 && seen_answer[0].key == wl3_dl_key("_IDcdf102e7") &&
          lines_at_answer == 1);
    reset("observers: a change outside an interaction is told after its line with the id and its key, also when it writes no line; none "
          "inside one");
    seen_changes = 0;
    CHECK(wl3_door_log_set_change_observer(record_change));
    F(bool, &door, G_ACTIVE) = true;
    create_from(WL3_DL_RET_ACTIVATE, true, &door);
    create_from(WL3_DL_RET_ACTIVATE, true, &door);
    CHECK(seen_changes == 2 && !strcmp(seen_change_id, "_IDcdf102e7") && seen_change_key == wl3_dl_key("_IDcdf102e7") && lines == 1);
    interact(&door, &nova, 9104, true);
    create_from(WL3_DL_RET_ACTIVATE, true, &crate);
    CHECK(seen_changes == 2);
    scenario = "observers: each slot holds one observer; the same one again, or clearing it, is accepted";
    CHECK(wl3_door_log_set_answer_observer(record_answer) && !wl3_door_log_set_answer_observer(other_answer) &&
          wl3_door_log_set_answer_observer(NULL) && wl3_door_log_set_answer_observer(other_answer));
    CHECK(wl3_door_log_set_change_observer(record_change) && wl3_door_log_set_change_observer(NULL));
    dl_answer_observer = NULL;
}

static bool declared(const char *ns, const char *klass, const char *field, size_t at) {
    for (size_t i = 0; i < WL3_COUNT(dl_offsets); ++i)
        if (!strcmp(dl_offsets[i].namespaze, ns) && !strcmp(dl_offsets[i].klass, klass) && !strcmp(dl_offsets[i].field, field))
            return dl_offsets[i].expected == at;
    return false;
}
static void test_post(void) {
    reset("post_init: the three observers registered and a ready line");
    CHECK(scene_slot == dl_scene_seen && click_slot == dl_click_seen && receipt_slot == dl_receipt_seen && dl_netid_m && dl_connections_m);
    scene_slot = NULL, click_slot = NULL, receipt_slot = NULL;
    CHECK(dl_post() == 1 && scene_slot == dl_scene_seen && click_slot == dl_click_seen && receipt_slot == dl_receipt_seen &&
          logged("door_log ready: each PC logs every change"));
    reset("post_init: without InteractableDoor or the class exports it fails and registers nothing");
    scene_slot = NULL, click_slot = NULL, receipt_slot = NULL;
    classes_bound = false;
    CHECK(dl_post() == 0 && !scene_slot && !click_slot && !receipt_slot && logged("door_log post_init FAIL: InteractableDoor or the class exports unresolved"));
    reset("post_init: get_netId unbound reads net=0; combat_queue's observers taken leave those lines out, and each says so");
    netid_bound = false;
    click_slot_taken = receipt_slot_taken = true;
    click_slot = NULL, receipt_slot = NULL;
    CHECK(dl_post() == 1 && !dl_netid_m && !click_slot && !receipt_slot && logged("door_log: NetworkBehaviour.get_netId didn't bind, so its lines read net=0") &&
          logged("door_log: combat_queue's interaction observer is another feature's, so a click on a door has no line") &&
          logged("door_log: combat_queue's interaction receipt observer is another feature's, so a guest's request on the host has no line"));
    interact(&door, &nova, 3, true);
    CHECK(logged("by Nova (net=0 faction=232)"));
    scenario = "post_init: the setters' link fallbacks register nothing and report success for an observer";
    CHECK(dl_no_interact_observer(dl_click_seen) == 1 && dl_no_receipt_observer(dl_receipt_seen) == 1 && dl_no_interact_observer(NULL) == 1 &&
          dl_no_receipt_observer(NULL) == 1);
    dl_no_scene_observer(dl_scene_seen);
    scenario = "descriptor: flags 0, the two hooks on their entries with 5 stolen bytes, the offsets dump.cs gives, after ui_api only";
    CHECK(door_log.flags == 0 && door_log.hook_count == 2 && !door_log.patch_count && door_log.post_init == dl_post && door_log.dependency_count == 1 &&
          !strcmp(dl_deps[0], "ui_api"));
    CHECK(dl_hooks[0].site.rva == START_IMPL_RVA && dl_hooks[0].stolen == 5 && dl_hooks[0].detour == (void *)dl_start_detour &&
          dl_hooks[0].original_storage == (void *)&dl_start_original && !dl_hooks[0].site.mask && !dl_hooks[0].site.fixup_count);
    CHECK(dl_hooks[1].site.rva == CREATE_RVA && dl_hooks[1].stolen == 5 && dl_hooks[1].detour == (void *)dl_toggle_event_detour &&
          dl_hooks[1].original_storage == (void *)&dl_toggle_event_original && !dl_hooks[1].site.mask && !dl_hooks[1].site.fixup_count);
    CHECK(door_log.offset_count == 6 && declared("", "Interactable", "destroyed", G_DESTROYED) &&
          declared("", "Interactable", "currentMobObj", G_CURRENT_MOB_OBJECT) && declared("", "Interactable", "amDoneInteraction", G_DONE) &&
          declared("", "InteractableToggle", "active", G_ACTIVE) && declared("", "Mob", "faction", G_MOB_FACTION) &&
          declared("UnityEngine.Networking", "NetworkConnection", "connectionId", G_CONNECTION_ID));
}

/* ---- the image ---- */
typedef struct {
    uint32_t va, size, raw;
} section;
static unsigned char *image;
static section sections[32];
static unsigned section_count;
static bool load_image(const char *path) {
    FILE *f = NULL;
    size_t size;
    uint32_t pe, count, optional;
    if (fopen_s(&f, path, "rb") || !f) return false;
    _fseeki64(f, 0, SEEK_END);
    size = (size_t)_ftelli64(f);
    _fseeki64(f, 0, SEEK_SET);
    image = malloc(size);
    if (!image || fread(image, 1, size, f) != size) {
        fclose(f);
        return false;
    }
    fclose(f);
    pe = *(uint32_t *)(image + 0x3c);
    count = *(uint16_t *)(image + pe + 6);
    optional = *(uint16_t *)(image + pe + 20);
    for (uint32_t i = 0; i < count && section_count < 32; i++) {
        unsigned char *s = image + pe + 24 + optional + 40 * i;
        if (memcmp(s, ".text", 5) && memcmp(s, "il2cpp", 6)) continue;
        sections[section_count].va = *(uint32_t *)(s + 12);
        sections[section_count].size = *(uint32_t *)(s + 16);
        sections[section_count].raw = *(uint32_t *)(s + 20);
        ++section_count;
    }
    return section_count > 0;
}
static const unsigned char *at_rva(uint32_t rva, size_t n) {
    for (unsigned i = 0; i < section_count; ++i)
        if (rva >= sections[i].va && rva + n <= sections[i].va + sections[i].size) return image + sections[i].raw + (rva - sections[i].va);
    return NULL;
}
static bool branch_to(uint32_t rva, unsigned char opcode, uint32_t target) {
    const unsigned char *code = at_rva(rva, 5);
    return code && code[0] == opcode && rva + 5u + (uint32_t) * (const int32_t *)(code + 1) == target;
}
static unsigned matches(const unsigned char *window, size_t n) {
    unsigned found = 0;
    for (unsigned i = 0; i < section_count; ++i)
        for (uint32_t at = 0; at + n <= sections[i].size; ++at) found += image[sections[i].raw + at] == window[0] && !memcmp(image + sections[i].raw + at, window, n);
    return found;
}
static unsigned branches_to(uint32_t target, uint32_t *at_out, unsigned capacity) {
    unsigned n = 0;
    for (unsigned i = 0; i < section_count; ++i)
        for (uint32_t at = 0; at + 5 <= sections[i].size; ++at) {
            const unsigned char *code = image + sections[i].raw + at;
            if ((code[0] == 0xE8 || code[0] == 0xE9) && sections[i].va + at + 5u + (uint32_t) * (const int32_t *)(code + 1) == target) {
                if (n < capacity) at_out[n] = sections[i].va + at;
                ++n;
            }
        }
    return n;
}
static void test_image(const char *path) {
    static const uint32_t create_calls[] = {0xCDD96Au, 0xCDDA6Bu, 0xCDDC64u, 0xCE10EFu, 0xCE116Au, 0xCE144Bu, 0xCE1834u, 0xCE1951u};
    static const uint32_t returns[] = {WL3_DL_RET_TOGGLE, WL3_DL_RET_ACTIVATE, WL3_DL_RET_DEACTIVATE, WL3_DL_RET_UNLOCK, WL3_DL_RET_PUBLISH};
    uint32_t found[16] = {0};
    unsigned n;
    scenario = "image";
    if (!path) {
        printf("SKIP door_log image checks: no GameAssembly.dll given\n");
        return;
    }
    if (!load_image(path)) {
        printf("FAIL door_log: cannot read %s\n", path);
        ++failures;
        return;
    }
    scenario = "image: each hook's window is its function's entry, exact and found once";
    for (unsigned h = 0; h < WL3_COUNT(dl_hooks); ++h) {
        const wl3_site *s = &dl_hooks[h].site;
        const unsigned char *bytes = at_rva(s->rva, s->length);
        CHECK(bytes && !memcmp(bytes, s->expected, s->length) && matches(s->expected, s->length) == 1);
    }
    scenario = "image: StartInteractionImpl's one direct call is the delayed StartInteraction's";
    CHECK(branches_to(START_IMPL_RVA, found, 16) == 1 && found[0] == START_IMPL_CALL && branch_to(START_IMPL_CALL, 0xE8, START_IMPL_RVA));
    scenario = "image: Create has exactly its eight direct calls, InteractablePowerSource's three and InteractableToggle's five";
    n = branches_to(CREATE_RVA, found, 16);
    CHECK(n == WL3_COUNT(create_calls));
    for (unsigned k = 0; k < WL3_COUNT(create_calls) && k < n; ++k) CHECK(found[k] == create_calls[k] && branch_to(create_calls[k], 0xE8, CREATE_RVA));
    scenario = "image: each path's return address follows one of InteractableToggle's calls to Create";
    for (unsigned k = 0; k < WL3_COUNT(returns); ++k) CHECK(branch_to(returns[k] - 5u, 0xE8, CREATE_RVA));
    free(image);
}

int main(int argc, char **argv) {
    setvbuf(stdout, NULL, _IONBF, 0);
    test_rules();
    test_lines();
    test_interactions();
    test_throws();
    test_changes();
    test_scene_and_click();
    test_rate();
    test_observers();
    test_post();
    test_image(argc > 1 ? argv[1] : NULL);
    if (failures) {
        printf("FAIL door_log: %d of %d checks\n", failures, checks);
        return 1;
    }
    printf("PASS door_log (%d checks): the book (no entry for a door with no UniqueId), the change, outcome and refusal rules and the lines; "
           "through the two hooks an interaction's answer about a door is one line on each PC with its uid, its change counted, a refusal's "
           "reason and holder (Unity's null judged as none), the host's guest connections up to their cap, and Create's calls inside it no "
           "second line (a change made and undone inside it said so); an answer that throws is one line and releases the door; a change outside an interaction is one line naming "
           "Create's caller, none when the state didn't move; the scene start's open doors, a click on a door and its receipt on the host "
           "through the observers; other objects and an inactive door_log leave no line; the rate limit; door_log's own answer and change "
           "observers (told after the line, also when it is dropped or the answer throws); post_init, the link fallbacks and "
           "the descriptor; both windows match the image once, StartInteractionImpl's one caller, Create's eight callers and the paths' "
           "return addresses\n",
           checks);
    return 0;
}
