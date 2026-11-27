/* door_sync on fake objects, through door_log's real detours (the answer and change observers) and its own receive
 * function: the frame codec, the host's table and sequence, the guest's rules, the outbox and the line; the host's
 * frames byte for byte; a guest's set (setter, then obstacle sync) at receipt, parked behind a pending answer and set
 * again after it, dropped when stale or superseded; an answer that throws; doors sharing an id; a setter that raises;
 * destroyed doors on either side; the rate limit; the image's StartInteractionImpl exits. The transport
 * (door_sync_net.c) is replaced by a recorder. */
#include <windows.h>
#include "../src/features/door_log.c"
#include "../src/features/door_sync.c"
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
            printf("FAIL door_sync %s: %s (line %d)\n", scenario, #expr, __LINE__);                                       \
            ++failures;                                                                                                   \
        }                                                                                                                 \
    } while (0)

/* ---- the game's layouts (dump.cs) and addresses ---- */
#define G_DELAY 0x18u
#define G_DESTROYED 0x50u
#define G_CURRENT_MOB_OBJECT 0x78u
#define G_ACTIVE 0xD0u
#define G_MOB_FACTION 0x164u
#define START_IMPL_RVA 0xC6A970u
#define START_IMPL_NULL_STORE 0xC6AC28u
#define LISTENER_THROW 0xE0444C47u

/* ---- stand-ins ---- */
typedef struct fobj {
    unsigned char raw[0x200];
    char klass;
    const char *text;
    float at[3];
    uint32_t net;
    bool object_active, dead;
    struct fobj *mob;
} fobj;
static char door_class_tag, toggle_class_tag, interactable_class_tag, object_class_tag, mob_class_tag, other_class_tag;
static char unique_id_m_tag, activate_m_tag, deactivate_m_tag, sync_m_tag, find_m_tag, type_tag;
static fobj door, twin, other_door, crate, nova, nova_go, crowd[WL3_DS_SAME_ID + 2];
static void *scene[16];
static int scene_count;
static unsigned char scene_array[0x20 + 16 * sizeof(void *)];
static bool active_on = true, sync_active_on = true, unwinding, raise_setter, raise_sync, raise_find;
static const fobj *raise_unique_id_of;
static int local_faction, managed_while_unwinding, setter_calls, sync_calls, find_calls;
static void *last_setter_door;
static bool last_setter_open, last_play_animations;
static char events[4096];
static char log_text[32768];
static int lines;
static char action_a, action_b;

static void event(const char *what) { strcat_s(events, sizeof(events), what); }
int wl3_feature_active(const wl3_feature *f) { return f == &door_log ? active_on : f == &door_sync ? sync_active_on : 0; }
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
static void managed(void) { managed_while_unwinding += unwinding; }
static Il2CppClass *fake_class_of(Il2CppObject *o) { return (Il2CppClass *)&((fobj *)o)->klass; }
static bool fake_assignable(Il2CppClass *to, Il2CppClass *from) { return to == (Il2CppClass *)&door_class_tag && *(char *)from == 'D'; }
static const void *fake_class_type(Il2CppClass *k) { return k == (Il2CppClass *)&door_class_tag ? &type_tag : NULL; }
static void *fake_type_object(const void *t) { return t == &type_tag ? &type_tag : NULL; }
FARPROC wl3_il2cpp_export(const char *name) {
    if (!strcmp(name, "il2cpp_object_get_class")) return (FARPROC)fake_class_of;
    if (!strcmp(name, "il2cpp_class_is_assignable_from")) return (FARPROC)fake_assignable;
    if (!strcmp(name, "il2cpp_class_get_type")) return (FARPROC)fake_class_type;
    if (!strcmp(name, "il2cpp_type_get_object")) return (FARPROC)fake_type_object;
    return NULL;
}
Il2CppClass *wl3_class(const char *ns, const char *name) {
    if (!*ns && !strcmp(name, "InteractableDoor")) return (Il2CppClass *)&door_class_tag;
    if (!*ns && !strcmp(name, "InteractableToggle")) return (Il2CppClass *)&toggle_class_tag;
    if (!*ns && !strcmp(name, "Interactable")) return (Il2CppClass *)&interactable_class_tag;
    if (!*ns && !strcmp(name, "Mob")) return (Il2CppClass *)&mob_class_tag;
    if (!strcmp(ns, "UnityEngine") && !strcmp(name, "Object")) return (Il2CppClass *)&object_class_tag;
    return (Il2CppClass *)&other_class_tag;
}
static bool find_bound = true;
const MethodInfo *wl3_method(Il2CppClass *k, const char *name, int argc) {
    if (k == (Il2CppClass *)&object_class_tag && !strcmp(name, "FindObjectsOfType") && argc == 1) return find_bound ? (const MethodInfo *)&find_m_tag : NULL;
    return NULL;
}
const MethodInfo *wl3_ui_method_rva(Il2CppClass *k, const char *name, DWORD rva) {
    if (k == (Il2CppClass *)&interactable_class_tag && !strcmp(name, "get_UniqueId") && rva == 0xC6B5A0u) return (const MethodInfo *)&unique_id_m_tag;
    if (k == (Il2CppClass *)&toggle_class_tag && !strcmp(name, "OnClientActivate") && rva == 0xCE10D0u) return (const MethodInfo *)&activate_m_tag;
    if (k == (Il2CppClass *)&toggle_class_tag && !strcmp(name, "OnClientDeactivate") && rva == 0xCE1130u) return (const MethodInfo *)&deactivate_m_tag;
    if (k == (Il2CppClass *)&door_class_tag && !strcmp(name, "OnClientSyncObstacleStates") && rva == 0xC5CD90u) return (const MethodInfo *)&sync_m_tag;
    return NULL;
}
int wl3_ui_invoke_quiet(const MethodInfo *m, void *object, void **args, void **result) {
    (void)m, (void)object, (void)args;
    managed();
    *result = NULL;
    return 0;
}
void *wl3_ui_invoke(const MethodInfo *m, void *object, void **args) {
    (void)m, (void)object, (void)args;
    managed();
    return NULL;
}
static void *create_from(uint32_t ret, bool open, void *toggle);
int wl3_ui_invoke_checked(const MethodInfo *m, void *o, void **args, void **out) {
    managed();
    if (out) *out = NULL;
    if (m == (const MethodInfo *)&find_m_tag) {
        ++find_calls;
        if (!args || args[0] != &type_tag || raise_find) return 0;
        F(size_t, scene_array, 0x18) = (size_t)scene_count;
        memcpy(scene_array + 0x20, scene, sizeof(scene));
        *out = scene_array;
        return 1;
    }
    if (m == (const MethodInfo *)&unique_id_m_tag) {
        if (o == raise_unique_id_of) return 0;
        *out = (void *)((fobj *)o)->text;
        return 1;
    }
    /* OnClientActivate and OnClientDeactivate as re/out/t131_toggle.c reads: active first, then Create; a raise comes
     * after. */
    if (m == (const MethodInfo *)&activate_m_tag || m == (const MethodInfo *)&deactivate_m_tag) {
        bool open = m == (const MethodInfo *)&activate_m_tag;
        ++setter_calls;
        last_setter_door = o, last_setter_open = open, last_play_animations = *(bool *)args[0];
        event(open ? "activate;" : "deactivate;");
        F(bool, o, G_ACTIVE) = open;
        create_from(open ? WL3_DL_RET_ACTIVATE : WL3_DL_RET_DEACTIVATE, open, o);
        if (raise_setter) {
            wl3_log("ui managed invocation failed method=setter");
            return 0;
        }
        return 1;
    }
    if (m == (const MethodInfo *)&sync_m_tag) {
        ++sync_calls;
        event("sync;");
        return !raise_sync;
    }
    return 0;
}
int wl3_ui_count(void *list) {
    (void)list;
    return 0;
}
void *wl3_ui_item(void *list, int i) {
    (void)list, (void)i;
    return NULL;
}
void *wl3_ui_unbox(void *o) { return o; }
int wl3_ui_alive(void *o) { return o && !((fobj *)o)->dead; }
void *wl3_ui_call(void *object, const char *name, int argc, void **args) {
    fobj *o = object;
    (void)argc, (void)args;
    managed();
    if (!o) return NULL;
    if (!strcmp(name, "get_UniqueId") || !strcmp(name, "get_DisplayName") || !strcmp(name, "get_name")) return (void *)o->text;
    if (!strcmp(name, "get_transform") || !strcmp(name, "get_gameObject")) return o;
    if (!strcmp(name, "get_position")) return o->at;
    if (!strcmp(name, "get_activeInHierarchy")) return &o->object_active;
    return NULL;
}
void wl3_ui_utf8(void *string, char *out, size_t size) {
    managed();
    out[0] = 0;
    if (string) strncpy_s(out, size, (const char *)string, _TRUNCATE);
}
void *wl3_ui_component(void *object, const char *ns, const char *type) {
    fobj *o = object;
    (void)ns;
    return o && !strcmp(type, "Mob") ? o->mob : NULL;
}
int wl3_local_faction(void) {
    managed();
    return local_faction;
}
int wl3_faction_for_connection(const void *connection) {
    (void)connection;
    return -1;
}
void wl3_door_vision_set_scene_observer(wl3_door_vision_scene_fn observer) { (void)observer; }
int wl3_combat_queue_set_interact_observer(wl3_cq_interact_observer observer) {
    (void)observer;
    return 1;
}
int wl3_combat_queue_set_interact_receipt_observer(wl3_cq_interact_receipt_observer observer) {
    (void)observer;
    return 1;
}
static uint32_t caller_rva;
DWORD wl3_rva_of(const void *address) {
    (void)address;
    return caller_rva;
}
static uint64_t now;
static uint64_t fake_clock(void) { return now; }

/* ---- the transport, recorded ---- */
static int sendable = 1;
static uint32_t upstream_epoch = 1;
static wl3_ds_receive_fn net_receive;
static unsigned char sent[16][WL3_DS_FRAME_MAX];
static size_t sent_len[16];
static uint64_t sent_key[16];
static int sends;
void wl3_ds_net_set_receiver(wl3_ds_receive_fn receive) { net_receive = receive; }
uint32_t wl3_ds_net_upstream_epoch(void) {
    managed();
    return upstream_epoch;
}
int wl3_ds_net_sendable(void) { return sendable; }
void wl3_ds_net_send(uint64_t key, const unsigned char *frame, size_t len) {
    event("send;");
    if (sends < 16) {
        memcpy(sent[sends], frame, len);
        sent_len[sends] = len;
        sent_key[sends] = key;
    }
    ++sends;
}

/* ---- the game's calls ---- */
static void *model_create(bool open, void *toggle, const MethodInfo *m) {
    (void)open, (void)toggle, (void)m;
    return &action_a;
}
static void *create_from(uint32_t ret, bool open, void *toggle) {
    void *e;
    uint32_t outer = caller_rva;
    caller_rva = ret;
    e = dl_toggle_event_detour(open, toggle, NULL);
    caller_rva = outer;
    return e;
}
/* Interactable.StartInteraction: a new Action in actionDelayStartInteraction (s9i6_interact1.c). */
static void start_interaction(fobj *d, char *action) { F(void *, d, G_DELAY) = action; }
/* StartInteractionImpl as its disassembly reads: with okToInteract set a door flips (Create from the toggle), and
 * every exit that returns stores 0 to actionDelayStartInteraction at 0x180C6AC28; a throw skips the store. */
static bool throw_after_toggle;
static void model_start(void *self, void *mob, uint64_t uid, bool ok, int32_t type, const MethodInfo *m) {
    fobj *d = self;
    (void)mob, (void)uid, (void)type, (void)m;
    event("start;");
    if (ok) {
        F(bool, d, G_ACTIVE) = !F(bool, d, G_ACTIVE);
        create_from(WL3_DL_RET_TOGGLE, F(bool, d, G_ACTIVE), d);
        if (throw_after_toggle) {
            unwinding = true;
            RaiseException(LISTENER_THROW, 0, 0, NULL);
        }
    }
    F(void *, d, G_DELAY) = NULL;
}
static void answer(fobj *d, uint64_t uid, bool ok) { dl_start_detour(d, &nova, uid, ok, 0, NULL); }
static bool answer_throws(fobj *d, uint64_t uid, bool ok) {
    bool threw = false;
    throw_after_toggle = true;
    __try {
        answer(d, uid, ok);
    } __except (GetExceptionCode() == LISTENER_THROW ? EXCEPTION_EXECUTE_HANDLER : EXCEPTION_CONTINUE_SEARCH) {
        threw = true;
    }
    unwinding = throw_after_toggle = false;
    return threw;
}
static bool deliver_in(uint32_t host_epoch, const wl3_ds_message *m) {
    unsigned char frame[WL3_DS_FRAME_MAX];
    size_t n = wl3_ds_encode(frame, m);
    return net_receive(host_epoch, frame, n);
}
static bool deliver(const wl3_ds_message *m) { return deliver_in(1, m); }
static wl3_ds_message message(wl3_ds_kind kind, bool open, uint64_t uid, uint32_t seq, const char *id) {
    wl3_ds_message m;
    memset(&m, 0, sizeof(m));
    m.state.kind = kind, m.state.open = open, m.state.uid = uid, m.seq = seq;
    strcpy_s(m.id, sizeof(m.id), id);
    m.key = wl3_dl_key(id);
    return m;
}

static void make(fobj *o, char klass, const char *text) {
    memset(o, 0, sizeof(*o));
    o->klass = klass;
    o->text = text;
    o->object_active = true;
}
static void set_scene(int n, ...) {
    va_list a;
    va_start(a, n);
    scene_count = n;
    memset(scene, 0, sizeof(scene));
    for (int i = 0; i < n; ++i) scene[i] = va_arg(a, void *);
    va_end(a);
}
static void reset(const char *name) {
    scenario = name;
    make(&door, 'D', "_IDcdf102e7");
    door.at[0] = -26.25f, door.at[1] = 37.5f, door.at[2] = -12.0f;
    make(&twin, 'D', "_IDcdf102e7");
    make(&other_door, 'D', "_IDsecond");
    make(&crate, 'C', "_IDcrate");
    make(&nova, 'M', "Nova");
    nova.net = 5940;
    F(int, &nova, G_MOB_FACTION) = 232;
    make(&nova_go, 'G', "Pc_Nova");
    nova_go.mob = &nova;
    for (size_t i = 0; i < WL3_COUNT(crowd); ++i) make(&crowd[i], 'D', "_IDcrowd");
    set_scene(2, &door, &other_door);
    active_on = sync_active_on = find_bound = true;
    unwinding = raise_setter = raise_sync = raise_find = throw_after_toggle = false;
    raise_unique_id_of = NULL;
    local_faction = 232;
    managed_while_unwinding = setter_calls = sync_calls = find_calls = sends = 0;
    sendable = 1;
    upstream_epoch = 1;
    last_setter_door = NULL;
    events[0] = 0;
    memset(&dl_book, 0, sizeof(dl_book));
    memset(&dl_rate, 0, sizeof(dl_rate));
    memset(&dl_interacting, 0, sizeof(dl_interacting));
    memset(&ds_host, 0, sizeof(ds_host));
    memset(&ds_guest, 0, sizeof(ds_guest));
    memset(&ds_counts, 0, sizeof(ds_counts));
    memset(&ds_rate, 0, sizeof(ds_rate));
    memset(ds_unknown_logged, 0, sizeof(ds_unknown_logged));
    ds_unknown_next = ds_keyless = ds_destroyed_unsent = 0;
    ds_host_epoch = 0;
    dl_answer_observer = NULL;
    dl_change_observer = NULL;
    dl_start_original = model_start;
    dl_toggle_event_original = model_create;
    caller_rva = 0;
    now = 10000;
    dl_clock_ms = fake_clock;
    ds_clock_ms = fake_clock;
    CHECK(dl_post() == 1 && ds_post() == 1);
    clear_log();
}
static int door_sync_lines(void) { return count_of("door_sync"); }

/* ---- the pure parts ---- */
static void test_codec(void) {
    unsigned char f[WL3_DS_FRAME_MAX + 8], bad[WL3_DS_FRAME_MAX + 8];
    wl3_ds_message m = message(WL3_DS_REFUSED, true, 0x0102030405060708ull, 0xA1B2C3D4u, "_IDcdf102e7"), got;
    char long_id[WL3_DS_ID_MAX + 2];
    size_t n;
    scenario = "codec: a message round trips, at 20 bytes plus its id, little endian, and decode fills its key";
    n = wl3_ds_encode(f, &m);
    CHECK(n == 20 + 11 && f[0] == 'D' && f[1] == 'S' && f[2] == 1 && f[3] == 2 && f[4] == 1 && f[5] == 0 && f[6] == 11 && f[7] == 0);
    CHECK(f[8] == 0x08 && f[15] == 0x01 && f[16] == 0xD4 && f[19] == 0xA1 && !memcmp(f + 20, "_IDcdf102e7", 11));
    CHECK(wl3_ds_decode(f, n, &got) == WL3_DS_FRAME_OK && got.state.kind == WL3_DS_REFUSED && got.state.open && got.state.uid == m.state.uid &&
          got.seq == m.seq && !strcmp(got.id, m.id) && got.key == wl3_dl_key("_IDcdf102e7"));
    scenario = "codec: each kind and both states round trip";
    for (int k = WL3_DS_ACCEPTED; k <= WL3_DS_CHANGED; ++k)
        for (int o = 0; o < 2; ++o) {
            m.state.kind = (wl3_ds_kind)k, m.state.open = o != 0;
            n = wl3_ds_encode(f, &m);
            CHECK(wl3_ds_decode(f, n, &got) == WL3_DS_FRAME_OK && got.state.kind == (wl3_ds_kind)k && got.state.open == (o != 0));
        }
    scenario = "codec: the longest id door_log keys fits, one byte more doesn't; no id, Guid.Empty's string, no frame";
    memset(long_id, 'x', sizeof(long_id));
    long_id[WL3_DS_ID_MAX] = 0;
    m = message(WL3_DS_ACCEPTED, false, 1, 1, long_id);
    n = wl3_ds_encode(f, &m);
    CHECK(n == WL3_DS_FRAME_MAX && WL3_DS_ID_MAX == 158u && wl3_dl_key(long_id) != WL3_DL_NO_KEY && wl3_ds_decode(f, n, &got) == WL3_DS_FRAME_OK &&
          !strcmp(got.id, long_id));
    long_id[WL3_DS_ID_MAX] = 'x';
    long_id[WL3_DS_ID_MAX + 1] = 0;
    CHECK(wl3_dl_key(long_id) == WL3_DL_NO_KEY);
    m = message(WL3_DS_ACCEPTED, false, 1, 1, "");
    CHECK(wl3_ds_encode(f, &m) == 0);
    m = message(WL3_DS_ACCEPTED, false, 1, 1, "00000000-0000-0000-0000-000000000000");
    CHECK(wl3_ds_encode(f, &m) == 0);
    scenario = "codec: each rejection, which leaves the message empty";
    m = message(WL3_DS_ACCEPTED, true, 7, 9, "_IDd");
    n = wl3_ds_encode(f, &m);
    CHECK(wl3_ds_decode(NULL, n, &got) == WL3_DS_FRAME_SHORT && wl3_ds_decode(f, WL3_DS_HEADER - 1, &got) == WL3_DS_FRAME_SHORT);
    CHECK(wl3_ds_decode(NULL, WL3_DS_FRAME_MAX + 1, &got) == WL3_DS_FRAME_LENGTH);
#define MUTATE(at, value, verdict)                                                                                        \
    do {                                                                                                                  \
        memcpy(bad, f, n);                                                                                                \
        bad[at] = (unsigned char)(value);                                                                                 \
        CHECK(wl3_ds_decode(bad, n, &got) == (verdict) && !got.id[0] && !got.state.uid && !got.key);                      \
    } while (0)
    MUTATE(0, 'd', WL3_DS_FRAME_MAGIC);
    MUTATE(1, 'X', WL3_DS_FRAME_MAGIC);
    MUTATE(2, 2, WL3_DS_FRAME_VERSION);
    MUTATE(2, 0, WL3_DS_FRAME_VERSION);
    MUTATE(3, 0, WL3_DS_FRAME_KIND);
    MUTATE(3, 4, WL3_DS_FRAME_KIND);
    MUTATE(4, 2, WL3_DS_FRAME_OPEN);
    MUTATE(5, 1, WL3_DS_FRAME_PAD);
    MUTATE(6, 0, WL3_DS_FRAME_ID_LENGTH);
    MUTATE(6, WL3_DS_ID_MAX + 1, WL3_DS_FRAME_ID_LENGTH);
    MUTATE(6, 5, WL3_DS_FRAME_LENGTH);
    MUTATE(6, 3, WL3_DS_FRAME_LENGTH);
    MUTATE(WL3_DS_HEADER + 1, 0, WL3_DS_FRAME_ID);
#undef MUTATE
    memcpy(bad, f, n);
    bad[n] = 'x';
    CHECK(wl3_ds_decode(bad, n + 1, &got) == WL3_DS_FRAME_LENGTH && wl3_ds_decode(f, n - 1, &got) == WL3_DS_FRAME_LENGTH);
    m = message(WL3_DS_ACCEPTED, true, 7, 9, "00000000-0000-0000-0000-00000000000x");
    n = wl3_ds_encode(f, &m);
    f[WL3_DS_HEADER + 35] = '0';
    CHECK(wl3_ds_decode(f, n, &got) == WL3_DS_FRAME_ID && !got.id[0] && !got.key);
    scenario = "codec: every verdict has a name";
    for (int v = WL3_DS_FRAME_OK; v <= WL3_DS_FRAME_ID; ++v) CHECK(strcmp(wl3_ds_frame_name((wl3_ds_frame)v), "?") != 0);
    scenario = "codec: sequences compare across the wrap";
    CHECK(wl3_ds_newer(2, 1) && !wl3_ds_newer(1, 2) && !wl3_ds_newer(5, 5) && wl3_ds_newer(0, 0xFFFFFFFFu) && !wl3_ds_newer(0xFFFFFFFFu, 0));
}

static void test_host_table(void) {
    wl3_ds_host h;
    memset(&h, 0, sizeof(h));
    scenario = "host table: an unknown door's last uid is 0; an answer sets it and a later one replaces it; no key, no entry";
    CHECK(wl3_ds_host_last_uid(&h, 5) == 0);
    wl3_ds_host_answered(&h, 5, 70);
    wl3_ds_host_answered(&h, 6, 71);
    wl3_ds_host_answered(&h, 5, 72);
    CHECK(wl3_ds_host_last_uid(&h, 5) == 72 && wl3_ds_host_last_uid(&h, 6) == 71);
    wl3_ds_host_answered(&h, WL3_DL_NO_KEY, 80);
    CHECK(wl3_ds_host_last_uid(&h, WL3_DL_NO_KEY) == 0);
    scenario = "host table: a full table gives a new door the entry answered longest ago";
    memset(&h, 0, sizeof(h));
    for (uint64_t k = 0; k < WL3_DS_HOST_DOORS; ++k) wl3_ds_host_answered(&h, 100 + k, 1000 + k);
    wl3_ds_host_answered(&h, 100, 2000);
    wl3_ds_host_answered(&h, 7, 3000);
    CHECK(wl3_ds_host_last_uid(&h, 7) == 3000 && wl3_ds_host_last_uid(&h, 100) == 2000 && wl3_ds_host_last_uid(&h, 101) == 0 &&
          wl3_ds_host_last_uid(&h, 102) == 1002);
    scenario = "host table: one sequence for every message, from 1";
    CHECK(wl3_ds_host_take_seq(&h) == 1 && wl3_ds_host_take_seq(&h) == 2);
}

static void test_guest_rules(void) {
    wl3_ds_guest g;
    wl3_ds_message m;
    wl3_ds_answer_step s;
    const uint64_t key = wl3_dl_key("_IDd"), t = 1000, w = WL3_DS_RECENT_MS;
    const void *d1 = &door, *d2 = &twin;
    memset(&g, 0, sizeof(g));
    scenario = "guest rules: a first message is kept; one with the same or an older sequence is stale, a newer one kept";
    m = message(WL3_DS_ACCEPTED, true, 50, 10, "_IDd");
    CHECK(wl3_ds_receive(&g, &m, t) == WL3_DS_KEPT);
    CHECK(wl3_ds_receive(&g, &m, t) == WL3_DS_STALE);
    m.seq = 9;
    CHECK(wl3_ds_receive(&g, &m, t) == WL3_DS_STALE);
    m.seq = 11, m.state.uid = 40;
    CHECK(wl3_ds_receive(&g, &m, t) == WL3_DS_KEPT);
    scenario = "guest rules: another door's sequence is its own";
    m = message(WL3_DS_ACCEPTED, true, 40, 1, "_IDother");
    CHECK(wl3_ds_receive(&g, &m, t) == WL3_DS_KEPT);
    scenario = "guest rules: an answer with a higher uid here supersedes a message up to the window's end; the same uid doesn't";
    memset(&g, 0, sizeof(g));
    (void)wl3_ds_answered(&g, key, d1, 60, false, 0, t);
    m = message(WL3_DS_ACCEPTED, true, 59, 1, "_IDd");
    CHECK(wl3_ds_receive(&g, &m, t + w) == WL3_DS_SUPERSEDED);
    m.seq = 2, m.state.uid = 60;
    CHECK(wl3_ds_receive(&g, &m, t + w) == WL3_DS_KEPT);
    scenario = "guest rules: a superseded message's sequence still counts, so an older one after it is stale";
    memset(&g, 0, sizeof(g));
    (void)wl3_ds_answered(&g, key, d1, 60, false, 0, t);
    m = message(WL3_DS_ACCEPTED, true, 59, 5, "_IDd");
    CHECK(wl3_ds_receive(&g, &m, t) == WL3_DS_SUPERSEDED);
    m.seq = 4;
    CHECK(wl3_ds_receive(&g, &m, t) == WL3_DS_STALE);
    scenario = "guest rules: past the window an older answer no longer supersedes";
    memset(&g, 0, sizeof(g));
    (void)wl3_ds_answered(&g, key, d1, 60, false, 0, t);
    m = message(WL3_DS_CHANGED, false, 0, 1, "_IDd");
    CHECK(wl3_ds_receive(&g, &m, t + w + 1) == WL3_DS_KEPT);
    scenario = "guest rules: answers out of uid order keep the highest within the window, so a message between them is superseded";
    memset(&g, 0, sizeof(g));
    (void)wl3_ds_answered(&g, key, d1, 80, false, 0, t);
    (void)wl3_ds_answered(&g, key, d1, 75, false, 0, t + 10);
    m = message(WL3_DS_ACCEPTED, true, 78, 1, "_IDd");
    CHECK(wl3_ds_receive(&g, &m, t + 20) == WL3_DS_SUPERSEDED);
    scenario = "guest rules: an answer past the window replaces a higher uid kept before it";
    memset(&g, 0, sizeof(g));
    (void)wl3_ds_answered(&g, key, d1, 80, false, 0, t);
    (void)wl3_ds_answered(&g, key, d1, 75, false, 0, t + w + 1);
    CHECK(wl3_ds_receive(&g, &m, t + w + 2) == WL3_DS_KEPT);
    scenario = "guest rules: after a kept message an answer up to its uid sets it again, one above forgets it";
    memset(&g, 0, sizeof(g));
    m = message(WL3_DS_REFUSED, true, 70, 1, "_IDd");
    (void)wl3_ds_receive(&g, &m, t);
    s = wl3_ds_answered(&g, key, d1, 70, false, 0, t + 100);
    CHECK(s.what == WL3_DS_REASSERT && s.state.open && s.state.kind == WL3_DS_REFUSED && s.state.uid == 70);
    s = wl3_ds_answered(&g, key, d1, 69, false, 0, t + 100);
    CHECK(s.what == WL3_DS_REASSERT);
    s = wl3_ds_answered(&g, key, d1, 71, false, 0, t + 100);
    CHECK(s.what == WL3_DS_FORGOTTEN && s.state.uid == 70);
    s = wl3_ds_answered(&g, key, d1, 70, false, 0, t + 100);
    CHECK(s.what == WL3_DS_NOTHING_KEPT);
    scenario = "guest rules: an answer that throws holds the message (no set while unwinding), a later answer sets it";
    memset(&g, 0, sizeof(g));
    (void)wl3_ds_receive(&g, &m, t);
    s = wl3_ds_answered(&g, key, d1, 70, true, (uintptr_t)&action_a, t + 100);
    CHECK(s.what == WL3_DS_HELD);
    s = wl3_ds_answered(&g, key, d1, 70, false, 0, t + 200);
    CHECK(s.what == WL3_DS_REASSERT);
    scenario = "guest rules: a kept message has no window of its own: an answer up to its uid sets it again however late";
    memset(&g, 0, sizeof(g));
    (void)wl3_ds_receive(&g, &m, t);
    s = wl3_ds_answered(&g, key, d1, 70, false, 0, t + 10 * w);
    CHECK(s.what == WL3_DS_REASSERT && s.state.uid == 70);
    s = wl3_ds_answered(&g, key, d1, 70, false, 0, t + 20 * w);
    CHECK(s.what == WL3_DS_REASSERT);
    scenario = "guest rules: pending is a set field that isn't what the door's last answer left there";
    memset(&g, 0, sizeof(g));
    CHECK(!wl3_ds_pending(&g, key, d1, 0) && wl3_ds_pending(&g, key, d1, (uintptr_t)&action_a));
    (void)wl3_ds_answered(&g, key, d1, 70, true, (uintptr_t)&action_a, t);
    CHECK(!wl3_ds_pending(&g, key, d1, (uintptr_t)&action_a) && wl3_ds_pending(&g, key, d1, (uintptr_t)&action_b));
    CHECK(wl3_ds_pending(&g, key, d2, (uintptr_t)&action_a));
    (void)wl3_ds_answered(&g, key, d1, 71, false, 0, t);
    CHECK(wl3_ds_pending(&g, key, d1, (uintptr_t)&action_a));
    scenario = "guest rules: another host connection drops every sequence record and kept message, and keeps this PC's answers";
    memset(&g, 0, sizeof(g));
    m = message(WL3_DS_ACCEPTED, true, 70, 50, "_IDd");
    (void)wl3_ds_receive(&g, &m, t);
    (void)wl3_ds_answered(&g, wl3_dl_key("_IDother"), d1, 90, true, (uintptr_t)&action_a, t);
    wl3_ds_guest_forget_host(&g);
    CHECK(wl3_ds_answered(&g, key, d1, 70, false, 0, t).what == WL3_DS_NOTHING_KEPT);
    m.seq = 1;
    CHECK(wl3_ds_receive(&g, &m, t) == WL3_DS_KEPT);
    m = message(WL3_DS_ACCEPTED, true, 89, 1, "_IDother");
    CHECK(wl3_ds_receive(&g, &m, t) == WL3_DS_SUPERSEDED && !wl3_ds_pending(&g, m.key, d1, (uintptr_t)&action_a));
    scenario = "guest rules: a full table gives a new door the entry touched longest ago";
    memset(&g, 0, sizeof(g));
    m = message(WL3_DS_ACCEPTED, true, 1, 100, "_IDd");
    for (uint64_t k = 0; k < WL3_DS_GUEST_DOORS; ++k) {
        m.key = 1000 + k;
        (void)wl3_ds_receive(&g, &m, t);
    }
    m.key = 1000;
    CHECK(wl3_ds_receive(&g, &m, t) == WL3_DS_STALE);
    m.key = 5;
    CHECK(wl3_ds_receive(&g, &m, t) == WL3_DS_KEPT);
    m.key = 1001;
    CHECK(wl3_ds_receive(&g, &m, t) == WL3_DS_KEPT);
    m.key = 1000;
    CHECK(wl3_ds_receive(&g, &m, t) == WL3_DS_STALE);
}

static void test_outbox(void) {
    wl3_ds_outbox o;
    unsigned char a[4] = {1, 2, 3, 4}, b[3] = {9, 9, 9};
    memset(&o, 0, sizeof(o));
    scenario = "outbox: a door's newer frame replaces its queued one; drop removes it";
    CHECK(!wl3_ds_outbox_oldest(&o));
    CHECK(wl3_ds_outbox_put(&o, 5, a, sizeof(a)) && wl3_ds_outbox_put(&o, 5, b, sizeof(b)) && wl3_ds_outbox_count(&o) == 1);
    for (size_t i = 0; i < WL3_DS_OUTBOX; ++i)
        if (o.slot[i].used) CHECK(o.slot[i].len == 3 && o.slot[i].frame[0] == 9);
    wl3_ds_outbox_drop(&o, 5);
    CHECK(wl3_ds_outbox_count(&o) == 0);
    scenario = "outbox: the oldest is the frame queued longest ago, whatever its slot";
    CHECK(wl3_ds_outbox_put(&o, 1, a, sizeof(a)) && wl3_ds_outbox_put(&o, 2, a, sizeof(a)) && wl3_ds_outbox_put(&o, 3, a, sizeof(a)));
    wl3_ds_outbox_drop(&o, 1);
    CHECK(wl3_ds_outbox_put(&o, 4, b, sizeof(b)) && wl3_ds_outbox_oldest(&o)->key == 2);
    wl3_ds_outbox_drop(&o, 2);
    CHECK(wl3_ds_outbox_oldest(&o)->key == 3);
    CHECK(wl3_ds_outbox_put(&o, 3, b, sizeof(b)) && wl3_ds_outbox_oldest(&o)->key == 4);
    scenario = "outbox: clear empties it";
    wl3_ds_outbox_clear(&o);
    CHECK(wl3_ds_outbox_count(&o) == 0 && !wl3_ds_outbox_oldest(&o));
    scenario = "outbox: full, a new door's frame takes the slot queued longest ago and says so";
    for (uint64_t k = 0; k < WL3_DS_OUTBOX; ++k) CHECK(wl3_ds_outbox_put(&o, 100 + k, a, sizeof(a)));
    CHECK(!wl3_ds_outbox_put(&o, 7, b, sizeof(b)) && wl3_ds_outbox_count(&o) == WL3_DS_OUTBOX);
    for (size_t i = 0; i < WL3_DS_OUTBOX; ++i) CHECK(o.slot[i].key != 100);
    CHECK(wl3_ds_outbox_oldest(&o)->key == 101);
}

static void test_line(void) {
    char out[1024];
    wl3_ds_set_line s;
    memset(&s, 0, sizeof(s));
    s.door.id = "_IDd", s.door.at[0] = 1, s.door.at[1] = 2, s.door.at[2] = 3, s.door.has_at = true;
    s.state.open = true, s.state.kind = WL3_DS_REFUSED, s.state.uid = 77, s.when = WL3_DS_AT_RECEIPT, s.local = 1;
    s.counts.received = 4, s.counts.changed = 1, s.counts.already = 2, s.counts.parked = 3, s.counts.superseded = 5, s.counts.stale = 6;
    s.counts.held = 10, s.counts.forgotten = 11, s.counts.unknown = 7, s.counts.failed = 8, s.counts.shared = 9;
    scenario = "line: a refusal's state set at receipt";
    wl3_ds_format_set(out, sizeof(out), &s);
    CHECK(!strcmp(out, "door_sync: door _IDd at (1.00,2.00,3.00) closed -> open: set to the host's state after its answer to uid=77 (refused), "
                       "at receipt; here received=4 changed=1 already=2 parked=3 superseded=5 stale=6 held=10 forgotten=11 unknown=7 failed=8 "
                       "shared=9 local=1"));
    scenario = "line: an accepted answer's state set after this PC's answer, a change's, the raises, no position";
    s.state.kind = WL3_DS_ACCEPTED, s.when = WL3_DS_AFTER_ANSWER, s.answer_uid = 76, s.state.open = false, s.door.has_at = false;
    wl3_ds_format_set(out, sizeof(out), &s);
    CHECK(strstr(out, "door_sync: door _IDd open -> closed: set to the host's state after its answer to uid=77 (accepted), after this PC's "
                      "answer to uid=76; here") != NULL);
    s.state.kind = WL3_DS_CHANGED, s.setter_raised = s.sync_raised = true;
    wl3_ds_format_set(out, sizeof(out), &s);
    CHECK(strstr(out, "after a change outside an interaction (host's last uid=77), after this PC's answer to uid=76; its setter raised, so the "
                      "state may be only partly applied; its obstacle sync raised; here") != NULL);
    scenario = "line: a line cut at the buffer ends terminated";
    CHECK(wl3_ds_format_set(out, 24, &s) == 23 && strlen(out) == 23);
}

/* ---- the host, through door_log's detours ---- */
static bool frame_is(int k, wl3_ds_kind kind, bool open, uint64_t uid, uint32_t seq, const char *id) {
    wl3_ds_message want = message(kind, open, uid, seq, id);
    unsigned char f[WL3_DS_FRAME_MAX];
    size_t n = wl3_ds_encode(f, &want);
    return k < sends && sent_len[k] == n && !memcmp(sent[k], f, n) && sent_key[k] == wl3_dl_key(id);
}
static void test_host(void) {
    static const unsigned char bytes[] = {'D', 'S', 1, 1, 1, 0, 11, 0, 0x29, 0x23, 0, 0, 0, 0, 0, 0, 1, 0, 0, 0,
                                          '_', 'I', 'D', 'c', 'd', 'f', '1', '0', '2', 'e', '7'};
    reset("host: an accepted answer is one frame, after the original, with the state it left");
    local_faction = 0;
    answer(&door, 9001, true);
    CHECK(sends == 1 && sent_len[0] == sizeof(bytes) && !memcmp(sent[0], bytes, sizeof(bytes)) && !strcmp(events, "start;send;"));
    CHECK(door_sync_lines() == 0 && logged("door_log: door _IDcdf102e7"));
    reset("host: a refusal is kind 2 with the state as it stays; the sequence goes on across doors");
    local_faction = 0;
    F(bool, &door, G_ACTIVE) = true;
    answer(&door, 9002, false);
    answer(&other_door, 9003, true);
    CHECK(sends == 2 && frame_is(0, WL3_DS_REFUSED, true, 9002, 1, "_IDcdf102e7") && frame_is(1, WL3_DS_ACCEPTED, true, 9003, 2, "_IDsecond"));
    reset("host: a change outside an interaction is kind 3 with the door's last answer uid, 0 for a door with none");
    local_faction = 0;
    answer(&door, 9004, true);
    F(bool, &door, G_ACTIVE) = false;
    create_from(WL3_DL_RET_DEACTIVATE, false, &door);
    F(bool, &other_door, G_ACTIVE) = true;
    create_from(WL3_DL_RET_ACTIVATE, true, &other_door);
    CHECK(sends == 3 && frame_is(1, WL3_DS_CHANGED, false, 9004, 2, "_IDcdf102e7") && frame_is(2, WL3_DS_CHANGED, true, 0, 3, "_IDsecond"));
    reset("host: a change that leaves the state as it was still sends it, so a guest that differs is set");
    local_faction = 0;
    F(bool, &door, G_ACTIVE) = true;
    create_from(WL3_DL_RET_ACTIVATE, true, &door);
    create_from(WL3_DL_RET_ACTIVATE, true, &door);
    CHECK(sends == 2 && frame_is(1, WL3_DS_CHANGED, true, 0, 2, "_IDcdf102e7"));
    reset("host: the opening of a door destroyed on the host (InteractableDoor.Destroyed calls OnClientActivate) isn't sent, as "
          "each PC destroys its own copy; counted, with a line");
    local_faction = 0;
    F(bool, &door, G_DESTROYED) = true;
    F(bool, &door, G_ACTIVE) = true;
    create_from(WL3_DL_RET_ACTIVATE, true, &door);
    create_from(WL3_DL_RET_ACTIVATE, true, &door);
    CHECK(sends == 0 && ds_destroyed_unsent == 2 &&
          logged("door_sync: door _IDcdf102e7 was destroyed on the host, so its state isn't sent: each PC destroys its own copy (unsent=2) local=0"));
    scenario = "host: an answer about a destroyed door is still sent, so a guest's intact copy follows the refusal";
    answer(&door, 9009, false);
    CHECK(sends == 1 && frame_is(0, WL3_DS_REFUSED, true, 9009, 1, "_IDcdf102e7"));
    reset("host: with no guest to send to (single player, a host alone) nothing is sent and door_sync writes no line");
    local_faction = 0;
    sendable = 0;
    answer(&door, 9005, true);
    create_from(WL3_DL_RET_DEACTIVATE, false, &door);
    F(bool, &door, G_DESTROYED) = true;
    create_from(WL3_DL_RET_ACTIVATE, true, &door);
    F(bool, &door, G_DESTROYED) = false;
    CHECK(sends == 0 && door_sync_lines() == 0 && find_calls == 0);
    scenario = "host: the uid table still follows, so the next change carries the last answer's uid";
    sendable = 1;
    create_from(WL3_DL_RET_ACTIVATE, true, &door);
    CHECK(sends == 1 && frame_is(0, WL3_DS_CHANGED, true, 9005, 1, "_IDcdf102e7"));
    reset("host: an answer that throws sends nothing, but its uid is the door's last for the next change");
    local_faction = 0;
    CHECK(answer_throws(&door, 9006, true));
    CHECK(sends == 0 && managed_while_unwinding == 0);
    F(bool, &door, G_ACTIVE) = false;
    create_from(WL3_DL_RET_DEACTIVATE, false, &door);
    CHECK(sends == 1 && frame_is(0, WL3_DS_CHANGED, false, 9006, 1, "_IDcdf102e7"));
    reset("host: a door with no id a guest could find (empty, Guid.Empty's string) sends nothing, and the first says so once");
    local_faction = 0;
    door.text = "";
    answer(&door, 9007, true);
    door.text = "00000000-0000-0000-0000-000000000000";
    answer(&door, 9008, true);
    CHECK(sends == 0 && count_of("door_sync: door") == 1 && logged("door_sync: door (no id) has no id a guest could find it by"));
    reset("host: another interactable, and a door while door_sync is inactive, send nothing");
    local_faction = 0;
    dl_start_detour(&crate, &nova, 1, true, 0, NULL);
    sync_active_on = false;
    answer(&door, 2, true);
    create_from(WL3_DL_RET_ACTIVATE, true, &door);
    CHECK(sends == 0 && door_sync_lines() == 0);
    reset("host: a message reaching the host is ignored and isn't taken as valid");
    local_faction = 0;
    {
        wl3_ds_message m = message(WL3_DS_ACCEPTED, true, 1, 1, "_IDcdf102e7");
        CHECK(!deliver(&m));
    }
    CHECK(setter_calls == 0 && find_calls == 0 && ds_counts.received == 0);
}

/* ---- a guest ---- */
static void test_guest(void) {
    wl3_ds_message m;
    reset("guest: no answer pending: the host's state is set at receipt, setter then obstacle sync, with its animations, one line");
    m = message(WL3_DS_REFUSED, true, 9002, 1, "_IDcdf102e7");
    CHECK(deliver(&m));
    CHECK(F(bool, &door, G_ACTIVE) && setter_calls == 1 && sync_calls == 1 && last_setter_door == &door && last_setter_open &&
          last_play_animations && !strcmp(events, "activate;sync;"));
    CHECK(logged("door_log: door _IDcdf102e7 at (-26.25,37.50,-12.00) now open (no earlier state on this PC): InteractableToggle.OnClientActivate, "
                 "no interaction local=232\ndoor_sync: door _IDcdf102e7 at (-26.25,37.50,-12.00) closed -> open: set to the host's state after "
                 "its answer to uid=9002 (refused), at receipt; here received=1 changed=1 already=0 parked=0 superseded=0 stale=0 held=0 "
                 "forgotten=0 unknown=0 failed=0 shared=0 local=232\n"));
    reset("guest: a state that already matches makes no call and no line");
    F(bool, &door, G_ACTIVE) = true;
    m = message(WL3_DS_ACCEPTED, true, 9003, 1, "_IDcdf102e7");
    deliver(&m);
    CHECK(setter_calls == 0 && sync_calls == 0 && door_sync_lines() == 0 && ds_counts.already == 1);
    reset("guest: closing goes through OnClientDeactivate");
    F(bool, &door, G_ACTIVE) = true;
    m = message(WL3_DS_CHANGED, false, 0, 1, "_IDcdf102e7");
    deliver(&m);
    CHECK(!F(bool, &door, G_ACTIVE) && setter_calls == 1 && !last_setter_open && sync_calls == 1 &&
          logged("open -> closed: set to the host's state after a change outside an interaction (host's last uid=0), at receipt"));
    reset("guest: the host opens a door this PC has open (its use path): parked behind the pending flip, then set after it");
    F(bool, &door, G_ACTIVE) = true;
    start_interaction(&door, &action_a);
    m = message(WL3_DS_ACCEPTED, true, 9010, 1, "_IDcdf102e7");
    deliver(&m);
    CHECK(setter_calls == 0 && ds_counts.parked == 1 && F(bool, &door, G_ACTIVE));
    answer(&door, 9010, true);
    CHECK(F(bool, &door, G_ACTIVE) && setter_calls == 1 && sync_calls == 1 && !strcmp(events, "start;activate;sync;"));
    CHECK(logged("door_log: door _IDcdf102e7 at (-26.25,37.50,-12.00) open -> closed") &&
          logged("door_sync: door _IDcdf102e7 at (-26.25,37.50,-12.00) closed -> open: set to the host's state after its answer to uid=9010 "
                 "(accepted), after this PC's answer to uid=9010; here received=1 changed=1 already=0 parked=1"));
    reset("guest: a message parked behind an answer that runs long after it (a hitch) is still set after that answer");
    answer(&door, 9100, true);
    start_interaction(&door, &action_a);
    m = message(WL3_DS_ACCEPTED, true, 9101, 1, "_IDcdf102e7");
    deliver(&m);
    CHECK(ds_counts.parked == 1 && setter_calls == 0 && F(bool, &door, G_ACTIVE));
    now += 3 * WL3_DS_RECENT_MS;
    answer(&door, 9101, true);
    CHECK(F(bool, &door, G_ACTIVE) && setter_calls == 1 && logged("(accepted), after this PC's answer to uid=9101"));
    reset("guest: the same message with no divergence is parked and then already matches");
    start_interaction(&door, &action_a);
    m = message(WL3_DS_ACCEPTED, true, 9011, 1, "_IDcdf102e7");
    deliver(&m);
    answer(&door, 9011, true);
    CHECK(F(bool, &door, G_ACTIVE) && setter_calls == 0 && door_sync_lines() == 0 && ds_counts.already == 1);
    reset("guest: a late flip after the message is followed by setting the state again");
    m = message(WL3_DS_ACCEPTED, true, 9012, 1, "_IDcdf102e7");
    deliver(&m);
    CHECK(F(bool, &door, G_ACTIVE) && setter_calls == 1);
    answer(&door, 9012, true);
    CHECK(F(bool, &door, G_ACTIVE) && setter_calls == 2 && sync_calls == 2);
    reset("guest: this PC's newer answer supersedes an older message: no call");
    answer(&door, 9021, true);
    m = message(WL3_DS_ACCEPTED, false, 9020, 1, "_IDcdf102e7");
    deliver(&m);
    CHECK(F(bool, &door, G_ACTIVE) && setter_calls == 0 && ds_counts.superseded == 1);
    reset("guest: an answer newer than the parked message forgets it (counted), and the host's message for that answer sets the door");
    start_interaction(&door, &action_a);
    m = message(WL3_DS_ACCEPTED, false, 9030, 1, "_IDcdf102e7");
    deliver(&m);
    answer(&door, 9031, true);
    CHECK(F(bool, &door, G_ACTIVE) && setter_calls == 0 && ds_counts.forgotten == 1);
    m = message(WL3_DS_ACCEPTED, false, 9031, 2, "_IDcdf102e7");
    deliver(&m);
    CHECK(!F(bool, &door, G_ACTIVE) && setter_calls == 1 && logged("held=0 forgotten=1"));
}

static void test_guest_throw(void) {
    wl3_ds_message m;
    reset("guest throw: an answer that throws leaves the field set, and the next message is set at once");
    start_interaction(&door, &action_a);
    CHECK(answer_throws(&door, 9040, true));
    CHECK(F(bool, &door, G_ACTIVE) && F(void *, &door, G_DELAY) == &action_a && managed_while_unwinding == 0 && setter_calls == 0);
    m = message(WL3_DS_ACCEPTED, false, 9041, 1, "_IDcdf102e7");
    deliver(&m);
    CHECK(!F(bool, &door, G_ACTIVE) && setter_calls == 1 && ds_counts.parked == 0);
    reset("guest throw: after that throw a new pending interaction (another field value) parks the next message again");
    start_interaction(&door, &action_a);
    CHECK(answer_throws(&door, 9042, true));
    start_interaction(&door, &action_b);
    m = message(WL3_DS_ACCEPTED, false, 9043, 1, "_IDcdf102e7");
    deliver(&m);
    CHECK(setter_calls == 0 && ds_counts.parked == 1);
    reset("guest throw: a message parked when the answer throws is held (counted), not set while it unwinds; it waits for the next message");
    start_interaction(&door, &action_a);
    m = message(WL3_DS_ACCEPTED, false, 9044, 1, "_IDcdf102e7");
    deliver(&m);
    CHECK(answer_throws(&door, 9044, true));
    CHECK(setter_calls == 0 && managed_while_unwinding == 0 && F(bool, &door, G_ACTIVE) && ds_counts.held == 1);
    m = message(WL3_DS_CHANGED, false, 9044, 2, "_IDcdf102e7");
    deliver(&m);
    CHECK(setter_calls == 1 && !F(bool, &door, G_ACTIVE) && logged("held=1 forgotten=0"));
}

static void test_order(void) {
    wl3_ds_message m1, m2;
    unsigned char bad[4] = {'D', 'S', 1, 1};
    reset("order: a reordered older message after a newer one is stale and leaves the door at the newer state");
    m2 = message(WL3_DS_ACCEPTED, true, 9051, 2, "_IDcdf102e7");
    m1 = message(WL3_DS_ACCEPTED, false, 9050, 1, "_IDcdf102e7");
    deliver(&m2);
    deliver(&m1);
    CHECK(F(bool, &door, G_ACTIVE) && setter_calls == 1 && ds_counts.stale == 1);
    reset("order: a repeated message is stale");
    deliver(&m2);
    deliver(&m2);
    CHECK(setter_calls == 1 && ds_counts.stale == 1);
    reset("order: two changes outside an interaction with one uid (a trap fires, then it is disarmed) in order: the later state wins");
    m1 = message(WL3_DS_CHANGED, true, 9060, 5, "_IDcdf102e7");
    m2 = message(WL3_DS_CHANGED, false, 9060, 6, "_IDcdf102e7");
    deliver(&m1);
    deliver(&m2);
    CHECK(!F(bool, &door, G_ACTIVE) && setter_calls == 2 && ds_counts.stale == 0);
    reset("order: the same two the other way round: the later state still wins, the earlier is stale");
    deliver(&m2);
    deliver(&m1);
    CHECK(!F(bool, &door, G_ACTIVE) && setter_calls == 0 && ds_counts.stale == 1 && ds_counts.already == 1);
    reset("order: a new host epoch (another host connection) starts the table afresh, so its own sequence from 1 is taken");
    m2 = message(WL3_DS_ACCEPTED, true, 9070, 40, "_IDcdf102e7");
    deliver_in(1, &m2);
    m1 = message(WL3_DS_ACCEPTED, false, 5, 1, "_IDcdf102e7");
    deliver_in(1, &m1);
    CHECK(F(bool, &door, G_ACTIVE) && ds_counts.stale == 1);
    scenario = "order: a malformed frame in a new epoch is refused and resets nothing";
    CHECK(!net_receive(2, bad, sizeof(bad)) && ds_host_epoch == 1);
    deliver_in(1, &m1);
    CHECK(F(bool, &door, G_ACTIVE) && ds_counts.stale == 2);
    scenario = "order: a valid frame in the new epoch resets the records";
    CHECK(deliver_in(2, &m1) && ds_host_epoch == 2);
    CHECK(!F(bool, &door, G_ACTIVE) && setter_calls == 2);
    reset("order: a message kept from the last host isn't set again by this PC's first answer under a new host (its uids start at 1)");
    m2 = message(WL3_DS_ACCEPTED, true, 500, 40, "_IDcdf102e7");
    deliver_in(1, &m2);
    CHECK(F(bool, &door, G_ACTIVE) && setter_calls == 1);
    upstream_epoch = 2;
    answer(&door, 1, true);
    CHECK(!F(bool, &door, G_ACTIVE) && setter_calls == 1 && ds_host_epoch == 2);
    scenario = "order: the new host's first frame carries that epoch, and its sequence from 1 is taken";
    m1 = message(WL3_DS_ACCEPTED, true, 1, 1, "_IDcdf102e7");
    CHECK(deliver_in(2, &m1) && F(bool, &door, G_ACTIVE) && setter_calls == 2);
    reset("order: under the same host an answer still sets a kept message again");
    deliver_in(1, &m2);
    answer(&door, 499, true);
    CHECK(F(bool, &door, G_ACTIVE) && setter_calls == 2);
}

static void test_guest_edges(void) {
    char want[160];
    wl3_ds_message m;
    unsigned char bad[4] = {'D', 'S', 1, 1};
    reset("shared id: two doors with one id both get the host's state, and the message is counted and named once");
    set_scene(3, &door, &other_door, &twin);
    m = message(WL3_DS_ACCEPTED, true, 9080, 1, "_IDcdf102e7");
    deliver(&m);
    CHECK(F(bool, &door, G_ACTIVE) && F(bool, &twin, G_ACTIVE) && !F(bool, &other_door, G_ACTIVE) && setter_calls == 2 && sync_calls == 2);
    CHECK(ds_counts.shared == 1 && count_of("door_sync: 2 doors on this PC have id _IDcdf102e7") == 1 && count_of("door_sync: door _IDcdf102e7") == 2);
    scenario = "shared id: one pending twin is parked and set after its own answer, the other set at receipt";
    m = message(WL3_DS_ACCEPTED, false, 9081, 2, "_IDcdf102e7");
    start_interaction(&twin, &action_b);
    deliver(&m);
    CHECK(!F(bool, &door, G_ACTIVE) && F(bool, &twin, G_ACTIVE) && setter_calls == 3 && ds_counts.parked == 1);
    answer(&twin, 9081, false);
    CHECK(!F(bool, &twin, G_ACTIVE) && setter_calls == 4);
    reset("shared id: more doors with one id than the guest sets: the first WL3_DS_SAME_ID are set, and the line gives the count");
    scene_count = 0;
    for (size_t i = 0; i < WL3_COUNT(crowd); ++i) scene[scene_count++] = &crowd[i];
    m = message(WL3_DS_ACCEPTED, true, 9082, 1, "_IDcrowd");
    deliver(&m);
    CHECK(setter_calls == (int)WL3_DS_SAME_ID && F(bool, &crowd[WL3_DS_SAME_ID - 1], G_ACTIVE) && !F(bool, &crowd[WL3_DS_SAME_ID], G_ACTIVE));
    sprintf_s(want, sizeof(want), "door_sync: %u doors on this PC have id _IDcrowd; the host's state goes to each of the first %u",
              (unsigned)WL3_COUNT(crowd), WL3_DS_SAME_ID);
    CHECK(logged(want));
    reset("scan: a door whose get_UniqueId raises is passed over, and the scan goes on");
    set_scene(3, &door, &other_door, &twin);
    raise_unique_id_of = &door;
    m = message(WL3_DS_ACCEPTED, true, 9083, 1, "_IDcdf102e7");
    deliver(&m);
    CHECK(!F(bool, &door, G_ACTIVE) && F(bool, &twin, G_ACTIVE) && setter_calls == 1 && ds_counts.shared == 0);
    reset("scan: FindObjectsOfType raising finds no door, so the message counts as unknown");
    raise_find = true;
    m = message(WL3_DS_ACCEPTED, true, 9084, 1, "_IDcdf102e7");
    deliver(&m);
    CHECK(find_calls == 1 && setter_calls == 0 && ds_counts.unknown == 1 && logged("door_sync: no active door on this PC has id _IDcdf102e7"));
    reset("setter raises: active is already written, so the obstacle sync still runs; counted, and the line says so");
    raise_setter = true;
    m = message(WL3_DS_ACCEPTED, true, 9090, 1, "_IDcdf102e7");
    deliver(&m);
    CHECK(F(bool, &door, G_ACTIVE) && setter_calls == 1 && sync_calls == 1 && ds_counts.failed == 1 && ds_counts.changed == 1 &&
          logged("(accepted), at receipt; its setter raised, so the state may be only partly applied; here") && logged("failed=1"));
    reset("obstacle sync raises: counted, and the line says so");
    raise_sync = true;
    deliver(&m);
    CHECK(sync_calls == 1 && ds_counts.failed == 1 && logged("; its obstacle sync raised; here"));
    reset("destroyed: a door destroyed on this PC that differs isn't set, with a line");
    F(bool, &door, G_DESTROYED) = true;
    deliver(&m);
    CHECK(setter_calls == 0 && ds_counts.destroyed == 1 && logged("door_sync: door _IDcdf102e7 is destroyed on this PC, so the host's open state isn't set"));
    reset("destroyed: a destroyed copy already in the host's state counts as already, with no line");
    F(bool, &door, G_DESTROYED) = true;
    F(bool, &door, G_ACTIVE) = true;
    deliver(&m);
    CHECK(setter_calls == 0 && ds_counts.destroyed == 0 && ds_counts.already == 1 && door_sync_lines() == 0);
    reset("unknown: no door with the id: dropped, counted, one line per id");
    m = message(WL3_DS_ACCEPTED, true, 1, 1, "_IDelsewhere");
    deliver(&m);
    m.seq = 2;
    deliver(&m);
    CHECK(setter_calls == 0 && ds_counts.unknown == 2 && count_of("door_sync: no active door on this PC has id _IDelsewhere") == 1);
    scenario = "unknown: a door not found leaves no sequence behind, so it is set once found";
    set_scene(1, &other_door);
    other_door.text = "_IDelsewhere";
    m.seq = 1;
    deliver(&m);
    CHECK(F(bool, &other_door, G_ACTIVE) && setter_calls == 1);
    reset("malformed: dropped, counted, with its reason");
    CHECK(!net_receive(1, bad, sizeof(bad)));
    CHECK(setter_calls == 0 && find_calls == 0 && ds_counts.malformed == 1 && ds_counts.received == 0 &&
          logged("door_sync: a 4-byte door-state message from the host has shorter than its header, so it is dropped (malformed=1)"));
    reset("inactive: while door_sync is inactive a message changes nothing and isn't taken as valid");
    sync_active_on = false;
    m = message(WL3_DS_ACCEPTED, true, 1, 1, "_IDcdf102e7");
    CHECK(!deliver(&m));
    CHECK(setter_calls == 0 && find_calls == 0);
}

static void test_rate_limit(void) {
    wl3_ds_message m;
    reset("rate limit: corrections past the burst write no line until the bucket refills, and the next line counts the drop");
    for (uint32_t k = 0; k < WL3_TURNLOG_BURST + 3u; ++k) {
        m = message(WL3_DS_CHANGED, (k & 1u) == 0, 0, k + 1, "_IDcdf102e7");
        deliver(&m);
    }
    CHECK(setter_calls == (int)WL3_TURNLOG_BURST + 3 && count_of("door_sync: door _IDcdf102e7") == (int)WL3_TURNLOG_BURST &&
          !logged("dropped by the rate limit"));
    now += WL3_TURNLOG_REFILL_MS;
    m = message(WL3_DS_CHANGED, !F(bool, &door, G_ACTIVE), 0, WL3_TURNLOG_BURST + 4u, "_IDcdf102e7");
    deliver(&m);
    CHECK(count_of("door_sync: door _IDcdf102e7") == (int)WL3_TURNLOG_BURST + 1 && logged("door_sync: 3 lines were dropped by the rate limit"));
}

static void test_assist_and_post(void) {
    unsigned before;
    void *found[4];
    char id[WL3_DL_ID_SIZE];
    float at[3];
    reset("assist: find by id or every door; set through the setter and the sync, with no door_sync line");
    set_scene(3, &door, &other_door, &twin);
    CHECK(wl3_door_sync_find("_IDcdf102e7", found, 4) == 2 && found[0] == &door && found[1] == &twin);
    CHECK(wl3_door_sync_find(NULL, found, 1) == 3 && found[0] == &door);
    CHECK(wl3_door_sync_set(&door, true) == 1 && F(bool, &door, G_ACTIVE) && sync_calls == 1 && wl3_door_sync_set(&door, true) == 0);
    raise_setter = true;
    CHECK(wl3_door_sync_set(&door, false) == -1 && !F(bool, &door, G_ACTIVE));
    CHECK(count_of("door_sync: door") == 0 && sends == 0);
    reset("assist: on the host the set reaches door_log's change observer, so the guests get it as a kind-3 change, counted");
    local_faction = 0;
    before = wl3_door_sync_sends();
    CHECK(wl3_door_sync_set(&door, true) == 1 && sends == 1 && frame_is(0, WL3_DS_CHANGED, true, 0, 1, "_IDcdf102e7") &&
          wl3_door_sync_sends() == before + 1);
    scenario = "assist: with no guest to send to the set sends nothing, and the count doesn't move";
    sendable = 0;
    CHECK(wl3_door_sync_set(&door, false) == 1 && sends == 1 && wl3_door_sync_sends() == before + 1);
    reset("assist: -1 also for no door or door_sync inactive; the readers");
    CHECK(wl3_door_sync_set(NULL, true) == -1);
    sync_active_on = false;
    CHECK(wl3_door_sync_set(&door, true) == -1 && wl3_door_sync_find(NULL, found, 4) == 0);
    sync_active_on = true;
    CHECK(wl3_door_sync_unique_id(&door, id, sizeof(id)) && !strcmp(id, "_IDcdf102e7"));
    raise_unique_id_of = &door;
    CHECK(!wl3_door_sync_unique_id(&door, id, sizeof(id)) && !id[0] && !wl3_door_sync_unique_id(NULL, id, sizeof(id)));
    CHECK(wl3_door_sync_position(&door, at) && at[0] == -26.25f && at[2] == -12.0f && !wl3_door_sync_position(NULL, at));
    F(bool, &door, G_ACTIVE) = true;
    CHECK(wl3_door_sync_is_open(&door) && !wl3_door_sync_is_open(&other_door) && !wl3_door_sync_is_open(NULL));
    reset("post: the observers and the receiver set up, and a ready line that names both transports");
    CHECK(dl_answer_observer == ds_answered && dl_change_observer == ds_changed && net_receive == ds_receive);
    clear_log();
    net_receive = NULL;
    CHECK(ds_post() == 1 && net_receive == ds_receive && logged("door_sync ready: ") && logged("door_sync_3p (three-player sessions) and door_sync_2p"));
    reset("post: door_log's observer slots held by another feature fail it, leaving the slots as they were");
    dl_answer_observer = NULL, dl_change_observer = (wl3_door_log_change_fn)test_line;
    CHECK(ds_post() == 0 && !dl_answer_observer && logged("door_sync post_init FAIL: door_log's change observer is another feature's"));
    dl_answer_observer = (wl3_door_log_answer_fn)test_line;
    CHECK(ds_post() == 0 && logged("door_sync post_init FAIL: door_log's answer observer is another feature's"));
    reset("post: a method that doesn't bind fails it");
    find_bound = false;
    dl_answer_observer = NULL, dl_change_observer = NULL;
    CHECK(ds_post() == 0 && !dl_answer_observer && logged("door_sync post_init FAIL: a class, export or method didn't bind"));
    scenario = "descriptor: flags 0, no site of its own, after door_log and ui_api, the offsets dump.cs gives";
    CHECK(door_sync.flags == 0 && !door_sync.hook_count && !door_sync.patch_count && door_sync.dependency_count == 2 && !strcmp(ds_deps[0], "door_log") &&
          !strcmp(ds_deps[1], "ui_api") && door_sync.offset_count == 3);
    CHECK(ds_offsets[0].expected == G_DELAY && !strcmp(ds_offsets[0].field, "actionDelayStartInteraction") && ds_offsets[1].expected == G_DESTROYED &&
          ds_offsets[2].expected == G_ACTIVE);
}

/* ---- the image: StartInteractionImpl's exits ---- */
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
/* je rel32, jmp rel32 or jmp rel8 at rva, to target. */
static bool jumps_to(uint32_t rva, uint32_t target) {
    const unsigned char *c = at_rva(rva, 6);
    if (!c) return false;
    if (c[0] == 0x0F && c[1] == 0x84) return rva + 6u + (uint32_t) * (const int32_t *)(c + 2) == target;
    if (c[0] == 0xE9) return rva + 5u + (uint32_t) * (const int32_t *)(c + 1) == target;
    if (c[0] == 0xEB) return rva + 2u + (uint32_t)(int32_t)(int8_t)c[1] == target;
    return false;
}
static void test_image(const char *path) {
    static const unsigned char null_store[] = {0x48, 0x8d, 0x4b, 0x18, 0x33, 0xd2, 0x48, 0xc7, 0x01, 0x00, 0x00, 0x00, 0x00};
    static const unsigned char last_call[] = {0x41, 0xff, 0x92, 0x40, 0x03, 0x00, 0x00};
    static const uint32_t exits[] = {0xC6A9E2u, 0xC6A9FCu, 0xC6AAC8u, 0xC6AADBu, 0xC6AAFBu, 0xC6AB5Bu, 0xC6AC13u};
    const unsigned char *code;
    scenario = "image";
    if (!path) {
        printf("SKIP door_sync image checks: no GameAssembly.dll given\n");
        return;
    }
    if (!load_image(path)) {
        printf("FAIL door_sync: cannot read %s\n", path);
        ++failures;
        return;
    }
    scenario = "image: StartInteractionImpl stores 0 to actionDelayStartInteraction (this+0x18) at 0x180C6AC28";
    CHECK((code = at_rva(START_IMPL_NULL_STORE, sizeof(null_store))) != NULL && !memcmp(code, null_store, sizeof(null_store)));
    scenario = "image: every other exit, the refusals and both modifier refusals among them, jumps there, and the server execute falls into it";
    for (unsigned k = 0; k < WL3_COUNT(exits); ++k) CHECK(jumps_to(exits[k], START_IMPL_NULL_STORE));
    CHECK((code = at_rva(START_IMPL_NULL_STORE - sizeof(last_call), sizeof(last_call))) != NULL && !memcmp(code, last_call, sizeof(last_call)));
    CHECK((code = at_rva(START_IMPL_RVA, 5)) != NULL && code[0] == 0x48 && code[1] == 0x89 && code[2] == 0x5c);
    free(image);
}

int main(int argc, char **argv) {
    setvbuf(stdout, NULL, _IONBF, 0);
    test_codec();
    test_host_table();
    test_guest_rules();
    test_outbox();
    test_line();
    test_host();
    test_guest();
    test_guest_throw();
    test_order();
    test_guest_edges();
    test_rate_limit();
    test_assist_and_post();
    test_image(argc > 1 ? argv[1] : NULL);
    if (failures) {
        printf("FAIL door_sync: %d of %d checks\n", failures, checks);
        return 1;
    }
    printf("PASS door_sync (%d checks): the codec and every rejection, the host's uid table and sequence, the guest's rules (stale, "
           "superseded, the highest answer uid in the window, kept with no window of its own, pending against what the door's last answer "
           "left, set again or forgotten after an answer, held when it throws, a full table), the outbox (oldest first, clear) and the line; "
           "through door_log's detours the host's frames byte for byte after its own copy ran (answers, refusals, changes outside an "
           "interaction, none for a door destroyed on the host, none with no guest or no usable id, none when it throws); a guest's set at "
           "receipt, parked behind a pending answer and set after it however late, superseded, reordered and repeated messages, a new host "
           "epoch (a malformed frame resets nothing), an answer that throws (no managed call, the next message set at once), doors sharing "
           "an id (beyond the cap too), a get_UniqueId or FindObjectsOfType that raises, a setter or sync that raises, a destroyed copy that "
           "differs or already matches, an unknown door, a malformed frame; the rate limit; the assist (a kind-3 change on the host), "
           "post_init and the descriptor; StartInteractionImpl's exits in the image\n",
           checks);
    return 0;
}
