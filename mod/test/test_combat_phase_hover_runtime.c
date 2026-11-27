/* combat_phase_hover's real hook, handlers and copies on fake Unity objects (a CombatPathManager with a pending square
 * event, its movementIndicatorPrefab's parts, the copies Instantiate makes) and a fake network; the phases of two fights
 * are stand-ins for combat_phase's view. Never runs game code. The first argument is GameAssembly.dll, for the hook's
 * bytes. */
#include <windows.h>
static ULONGLONG fake_now = 100000;
#define GetTickCount64() (fake_now)
#include "../src/features/combat_phase_hover.c"
#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>

static const char *scenario;
static int checks;
static void (*volatile stop)(int) = exit;
#define CHECK(expr) do { ++checks; if (!(expr)) { printf("FAIL combat_phase_hover_runtime %s: %s (line %d)\n", scenario, #expr, __LINE__); stop(1); } } while (0)

enum { HOST = 0, GUEST_A = 1, GUEST_B = 232, ENEMY = 4 };
#define ZONE ((void *)(uintptr_t)0x5000)
#define OTHER_ZONE ((void *)(uintptr_t)0x6000)
#define ZONE_ID 41u
#define OTHER_ZONE_ID 77u
#define CONN_HOST ((void *)(uintptr_t)0xC0)
#define CONN_A ((void *)(uintptr_t)0xC1)
#define CONN_B ((void *)(uintptr_t)0xC2)
#define METHOD ((const MethodInfo *)(uintptr_t)0x91)
#define SET_PENDING_M ((const MethodInfo *)(uintptr_t)0xA1)
#define INSTANTIATE_M ((const MethodInfo *)(uintptr_t)0xA2)
#define DESTROY_M ((const MethodInfo *)(uintptr_t)0xA3)
#define GO_CTOR_M ((const MethodInfo *)(uintptr_t)0xA5)
#define TICK_MS 250u /* this world's base send interval */

/* ---- fake Unity objects: GameObjects with a transform each, components on a GameObject ---- */
typedef enum { K_GO = 1, K_T, K_COMP } kind;
typedef struct fobj {
    unsigned char raw[0x140]; /* scalar fields read at their offsets (the manager's pending event and interval, the event's) */
    kind kind;
    struct fobj *go, *t, *parent, *child[6], *source;
    int children, index, paints, decal_paints, painted_owner, layer;
    bool active, alive, has_indicator, has_renderer, has_decal, enabled;
    float pos[3], rot[4], scale[3];
    char name[40];
} fobj;
static fobj pool[192];
static int used;
static fobj *new_obj(kind k) {
    fobj *o;
    if (used >= (int)(sizeof(pool) / sizeof(pool[0]))) {
        puts("FAIL combat_phase_hover_runtime: fake object pool exhausted");
        exit(1);
    }
    o = &pool[used++];
    memset(o, 0, sizeof(*o));
    o->kind = k;
    o->alive = true;
    o->active = true;
    o->painted_owner = -9;
    return o;
}
static fobj *new_go(const char *name) {
    fobj *go = new_obj(K_GO), *t = new_obj(K_T);
    go->go = go;
    go->t = t;
    t->go = go;
    t->scale[0] = t->scale[1] = t->scale[2] = 1.0f;
    t->rot[3] = 1.0f;
    snprintf(go->name, sizeof(go->name), "%s", name);
    return go;
}
static void attach(fobj *child_go, fobj *parent_go) {
    fobj *t = child_go->t, *p = parent_go->t;
    t->parent = p;
    t->index = p->children;
    p->child[p->children++] = t;
}
static fobj *component_on(fobj *go) {
    fobj *c = new_obj(K_COMP);
    c->go = go;
    c->t = go->t;
    return c;
}
static fobj *go_of(void *o) { return o ? ((fobj *)o)->go : NULL; }
static fobj *clone_tree(fobj *src, fobj *parent_t) {
    fobj *go = new_go(src->name);
    go->active = src->active;
    go->has_indicator = src->has_indicator;
    go->has_renderer = src->has_renderer;
    go->has_decal = src->has_decal;
    go->enabled = src->enabled;
    go->layer = src->layer;
    go->source = src;
    go->t->parent = parent_t;
    if (parent_t) parent_t->child[parent_t->children++] = go->t;
    for (int i = 0; i < src->t->children; ++i) {
        fobj *c = clone_tree(src->t->child[i]->go, go->t);
        c->t->index = i;
    }
    return go;
}
static void kill_tree(fobj *go) {
    go->alive = false;
    for (int i = 0; i < go->t->children; ++i) kill_tree(go->t->child[i]->go);
}
static bool active_in_hierarchy(fobj *go) {
    for (fobj *t = go->t; t; t = t->parent)
        if (!t->go->active) return false;
    return true;
}

/* ---- the world ---- */
typedef struct { unsigned char head[0x18]; size_t length; void *element[4]; } fake_array;
static fobj *manager_go, *manager, *prefab_go, *prefab, *mp, *holder, *big_multi_go, *big_go, *square_go[2], *big_multi, *big, *square[2];
/* Under the multilayer square: an enabled and a disabled renderer and decal, and one of each under an inactive object. */
static fobj *look_go[4], *hidden_go, *hidden_look[2];
static fobj *input, *pc, *game, *event;
static fake_array squares, found;
static char scene_name[32];
static void *selected_zone_value;
static wl3_phase phase, other_phase;
static bool phase_known, other_known, prefab_missing, dispose_fails, dispose_leaves, instantiate_fails, components_fail, register_ok,
    parent_fails, broadcast_fails;
static int local, active, base_publishes, recycles, destroys, frees, logs, registers, instantiated_active;
static float colour_shift;
static uint32_t wire_zone;
static char log_text[16384];
static size_t log_used;
typedef struct { uint16_t type; unsigned char wire[64]; size_t len; void *except; bool broadcast; } frame;
static frame frames[16];
static int frame_count;
static struct { uint16_t type; unsigned flags; wl3_netmsg_handler fn; } registered[4];

static void build_world(void) {
    used = 0;
    manager_go = new_go("CombatPathManager");
    manager = component_on(manager_go);
    prefab_go = new_go("MovementIndicator");
    prefab = component_on(prefab_go);
    prefab_go->t->rot[0] = 0.5f;
    prefab_go->t->rot[3] = 0.5f;
    prefab_go->t->scale[0] = prefab_go->t->scale[1] = prefab_go->t->scale[2] = 2.0f;
    mp = new_go("multiplayer");
    mp->active = false;
    attach(mp, prefab_go);
    holder = new_go("fiveByFiveSquareHolder");
    holder->active = false;
    attach(holder, prefab_go);
    big_multi_go = new_go("big multilayer");
    big_multi_go->active = false;
    attach(big_multi_go, holder);
    big_go = new_go("big");
    attach(big_go, holder);
    for (int i = 0; i < 2; ++i) {
        square_go[i] = new_go("square");
        attach(square_go[i], holder);
        square[i] = component_on(square_go[i]);
        squares.element[i] = square[i];
    }
    squares.length = 2;
    big_multi = component_on(big_multi_go);
    big = component_on(big_go);
    for (int i = 0; i < 4; ++i) {
        look_go[i] = new_go(i < 2 ? "renderer" : "decal");
        look_go[i]->has_renderer = i < 2;
        look_go[i]->has_decal = i >= 2;
        look_go[i]->enabled = i % 2 == 0;
        attach(look_go[i], big_multi_go);
    }
    hidden_go = new_go("hidden");
    hidden_go->active = false;
    attach(hidden_go, big_multi_go);
    for (int i = 0; i < 2; ++i) {
        hidden_look[i] = new_go("hidden look");
        hidden_look[i]->has_renderer = i == 0;
        hidden_look[i]->has_decal = i == 1;
        hidden_look[i]->enabled = true;
        attach(hidden_look[i], hidden_go);
    }
    holder->layer = 5;
    input = new_go("InputManager");
    pc = new_go("Pc");
    game = new_go("Game");
    event = new_obj(K_COMP);
    F(float, manager, PATH_INTERVAL) = (float)TICK_MS / 1000.0f;
    F(int, game, GAME_STATE) = GAME_STATE_GAMEPLAY;
    F(void *, game, GAME_SCENE_NAME) = scene_name;
}

/* ---- the framework, UI and network stand-ins ---- */
int wl3_feature_active(const wl3_feature *f) { return f == &combat_phase_hover && active; }
void wl3_log(const char *fmt, ...) {
    va_list a;
    char line[512];
    va_start(a, fmt);
    vsnprintf(line, sizeof(line), fmt, a);
    va_end(a);
    ++logs;
    if (log_used + strlen(line) + 2 < sizeof(log_text)) log_used += (size_t)snprintf(log_text + log_used, sizeof(log_text) - log_used, "%s\n", line);
}
static char debug_text[4096];
static size_t debug_used;
void wl3_debug(const char *fmt, ...) {
    va_list a;
    char line[512];
    va_start(a, fmt);
    vsnprintf(line, sizeof(line), fmt, a);
    va_end(a);
    if (debug_used + strlen(line) + 2 < sizeof(debug_text))
        debug_used += (size_t)snprintf(debug_text + debug_used, sizeof(debug_text) - debug_used, "%s\n", line);
}
static bool debug_logged(const char *text) { return strstr(debug_text, text) != NULL; }
static bool debug_logging = true;
int wl3_debug_enabled(void) { return debug_logging; }
static bool logged(const char *text) { return strstr(log_text, text) != NULL; }
static void clear_log(void) {
    logs = 0;
    log_used = 0;
    log_text[0] = 0;
    debug_used = 0;
    debug_text[0] = 0;
}
int wl3_local_faction(void) { return local; }
static unsigned char classes[4][8];
static unsigned char lifecycle[0x40];
static bool lifecycle_missing;
#define GAME_TIMER (F(float, lifecycle, LCM_GAME_TIMER))
int wl3_static_get(Il2CppClass *k, const char *name, void *out) {
    if (k != (Il2CppClass *)classes[3] || strcmp(name, "<Instance>k__BackingField")) return 0;
    *(void **)out = lifecycle_missing ? NULL : lifecycle;
    return 1;
}
Il2CppClass *wl3_class(const char *ns, const char *name) {
    if (!strcmp(ns, "InXile.Threading") && !strcmp(name, "LifeCycleManager")) return (Il2CppClass *)classes[3];
    if (!strcmp(ns, "UnityEngine") && !strcmp(name, "Object")) return (Il2CppClass *)classes[0];
    if (!strcmp(ns, "UnityEngine") && !strcmp(name, "GameObject")) return (Il2CppClass *)classes[1];
    if (!strcmp(ns, "") && !strcmp(name, "CombatPathManager")) return (Il2CppClass *)classes[2];
    return NULL;
}
static DWORD set_pending_rva = 0x10ACA30;
const MethodInfo *wl3_ui_method_rva(Il2CppClass *k, const char *name, DWORD rva) {
    if (k == (Il2CppClass *)classes[2] && !strcmp(name, "SetPendingCombatMovementIndicatorChanged") && rva == set_pending_rva) return SET_PENDING_M;
    if (k == (Il2CppClass *)classes[0] && !strcmp(name, "Instantiate") && rva == 0x2544C10) return INSTANTIATE_M;
    if (k == (Il2CppClass *)classes[0] && !strcmp(name, "Destroy") && rva == 0x2543C60) return DESTROY_M;
    if (k == (Il2CppClass *)classes[1] && !strcmp(name, ".ctor") && rva == 0x229A730) return GO_CTOR_M;
    return NULL;
}
void *wl3_ui_singleton(const char *ns, const char *type) {
    (void)ns;
    if (!strcmp(type, "Game")) return game;
    if (!strcmp(type, "InputManager")) return input;
    if (!strcmp(type, "CombatPathManager")) return manager;
    return NULL;
}
void *wl3_ui_get(void *o, const char *name) {
    if (o == manager && !strcmp(name, "movementIndicatorPrefab")) return prefab_missing ? NULL : prefab;
    if (o == prefab && !strcmp(name, "multiplayer")) return mp;
    if (o == prefab && !strcmp(name, "fiveByFiveSquareHolder")) return holder;
    if (o == prefab && !strcmp(name, "big5x5SquareMultilayer")) return big_multi;
    if (o == prefab && !strcmp(name, "big5x5Square")) return big;
    if (o == prefab && !strcmp(name, "squares5x5")) return &squares;
    if (o == input && !strcmp(name, "currentSelectedPc")) return pc;
    if (o == pc && !strcmp(name, "combatZone")) return selected_zone_value;
    return NULL;
}
void *wl3_ui_call(void *object, const char *name, int argc, void **args) {
    fobj *o = (fobj *)object;
    (void)argc;
    if (!o) return NULL;
    if (!strcmp(name, "get_transform")) return o->kind == K_T ? o : o->t;
    if (o->kind == K_GO) {
        static bool answer;
        if (!strcmp(name, "get_gameObject")) return o;
        if (!strcmp(name, "get_enabled")) return &o->enabled;
        if (!strcmp(name, "get_layer")) return &o->layer;
        answer = !strcmp(name, "get_isActiveAndEnabled") ? o->enabled && active_in_hierarchy(o) : active_in_hierarchy(o);
        return !strcmp(name, "get_isActiveAndEnabled") || !strcmp(name, "get_activeInHierarchy") ? &answer : NULL;
    }
    if (o->kind != K_T) return NULL;
    if (!strcmp(name, "get_position")) return o->pos;
    if (!strcmp(name, "get_lossyScale")) return o->scale;
    if (!strcmp(name, "get_parent")) return o->parent;
    if (!strcmp(name, "SetParent") && !*(bool *)args[1] && !parent_fails) o->parent = (fobj *)args[0];
    if (!strcmp(name, "get_localRotation")) return o->rot;
    if (!strcmp(name, "get_localScale")) return o->scale;
    if (!strcmp(name, "set_localRotation")) memcpy(o->rot, args[0], sizeof(o->rot));
    if (!strcmp(name, "set_localScale")) memcpy(o->scale, args[0], sizeof(o->scale));
    if (!strcmp(name, "set_position")) memcpy(o->pos, args[0], sizeof(o->pos));
    if (!strcmp(name, "GetSiblingIndex")) return &o->index;
    if (!strcmp(name, "GetChild")) return *(int *)args[0] < o->children ? o->child[*(int *)args[0]] : NULL;
    return NULL;
}
void wl3_ui_active(void *o, int on) {
    if (o) go_of(o)->active = on != 0;
}
void *wl3_ui_unbox(void *o) { return o; }
int wl3_ui_alive(void *o) { return o && ((fobj *)o)->alive; }
void wl3_ui_utf8(void *s, char *out, size_t n) { snprintf(out, n, "%s", s ? (const char *)s : ""); }
const char *wl3_ui_short_label(int f) { return f == 0 ? "P1" : f == 1 ? "P2" : "P3"; }
typedef struct { unsigned char head[0x18]; size_t length; void *element[80]; } fake_list;
static fake_list looks;
static int look_queries, look_frees;
#define LOOKS_HANDLE 0xFFFFu
static bool look_flood;
static void collect(fobj *go, bool decal) {
    if ((decal ? go->has_decal : go->has_renderer) && looks.length < 80) looks.element[looks.length++] = go;
    for (int i = 0; i < go->t->children; ++i) collect(go->t->child[i]->go, decal);
}
void *wl3_ui_components(void *go, const char *ns, const char *type) {
    bool renderer = !strcmp(ns, "UnityEngine") && !strcmp(type, "Renderer"), decal = !strcmp(ns, "Decals") && !strcmp(type, "inXileDecal");
    if (renderer || decal) {
        ++look_queries;
        looks.length = 0;
        collect(go_of(go), decal);
        while (look_flood && renderer && looks.length && looks.length < 70) looks.element[looks.length++] = looks.element[0];
        return &looks;
    }
    if (components_fail || strcmp(ns, "") || strcmp(type, "CombatMovementIndicator")) return NULL;
    found.length = go_of(go)->has_indicator ? 1 : 0;
    return &found;
}
int wl3_ui_player_color(int faction, wl3_ui_color *out) {
    int slot = wl3_phase_slot(faction);
    if (slot < 0) return 0;
    out->r = 0.25f * (float)slot + colour_shift;
    out->g = 0.5f;
    out->b = 0.75f;
    out->a = 1.0f;
    return 1;
}
int wl3_ui_paint_indicator(void *go, int owner) {
    go_of(go)->painted_owner = owner;
    ++go_of(go)->paints;
    return 1;
}
int wl3_ui_paint_indicator_decals(void *go, int owner) {
    go_of(go)->painted_owner = owner;
    ++go_of(go)->decal_paints;
    return 1;
}
int wl3_ui_invoke_checked(const MethodInfo *m, void *o, void **args, void **out) {
    if (out) *out = NULL;
    if (m == SET_PENDING_M) {
        if (dispose_fails || o != manager || args[0]) return 0;
        ++recycles;
        if (!dispose_leaves) F(void *, manager, PATH_PENDING) = NULL;
        return 1;
    }
    if (m == INSTANTIATE_M) {
        if (instantiate_fails) return 0;
        if (active_in_hierarchy(go_of(args[1]))) ++instantiated_active;
        *out = clone_tree((fobj *)args[0], (fobj *)args[1]);
        return 1;
    }
    if (m == DESTROY_M) {
        ++destroys;
        kill_tree(go_of(args[0]));
        return 1;
    }
    if (m == GO_CTOR_M) {
        snprintf(((fobj *)o)->name, sizeof(((fobj *)o)->name), "%s", (const char *)args[0]);
        return 1;
    }
    return 0;
}
Il2CppObject *wl3_object_new(Il2CppClass *k) { return k == (Il2CppClass *)classes[1] ? (Il2CppObject *)new_go("") : NULL; }
static char string_buffer[64];
Il2CppString *wl3_string_new(const char *utf8) {
    snprintf(string_buffer, sizeof(string_buffer), "%s", utf8);
    return (Il2CppString *)string_buffer;
}
uint32_t wl3_gc_handle(Il2CppObject *o, int pinned) {
    (void)pinned;
    if (o == (Il2CppObject *)&looks) return LOOKS_HANDLE;
    return o ? (uint32_t)((fobj *)o - pool) + 1u : 0;
}
Il2CppObject *wl3_gc_target(uint32_t h) { return h ? (Il2CppObject *)&pool[h - 1] : NULL; }
void wl3_gc_free(uint32_t h) {
    if (h == LOOKS_HANDLE) {
        ++look_frees;
        return;
    }
    ++frees;
}
int wl3_netmsg_register(uint16_t type, wl3_netmsg_handler fn, unsigned flags) {
    if (!register_ok || registers >= 4) return 0;
    registered[registers].type = type;
    registered[registers].flags = flags;
    registered[registers++].fn = fn;
    return 1;
}
static void record(uint16_t type, const void *payload, size_t len, void *except, bool broadcast) {
    frame *f = &frames[frame_count++ % 16];
    f->type = type;
    f->len = len;
    memcpy(f->wire, payload, len < sizeof(f->wire) ? len : sizeof(f->wire));
    f->except = except;
    f->broadcast = broadcast;
}
int wl3_netmsg_send_to_server(uint16_t type, const void *payload, size_t len) {
    if (local == HOST) return 0;
    record(type, payload, len, NULL, false);
    return 1;
}
int wl3_netmsg_broadcast_to_clients(uint16_t type, const void *payload, size_t len, void *except) {
    if (local != HOST || broadcast_fails) return -1;
    record(type, payload, len, except, true);
    return except ? 1 : 2;
}
int wl3_netmsg_sender_faction(void *c) { return c == CONN_HOST ? 0 : c == CONN_A ? 1 : c == CONN_B ? 232 : -1; }
const wl3_phase *wl3_combat_phase_view(void *zone, uint32_t *net_id) {
    const wl3_phase *view = NULL;
    uint32_t id = 0;
    if (zone == ZONE && phase_known && wl3_phase_running(&phase)) {
        view = &phase;
        id = ZONE_ID;
    }
    if (zone == OTHER_ZONE && other_known && wl3_phase_running(&other_phase)) {
        view = &other_phase;
        id = OTHER_ZONE_ID;
    }
    if (net_id) *net_id = id;
    return view;
}
void *wl3_combat_phase_zone(uint32_t net_id) {
    void *zone = net_id == ZONE_ID ? ZONE : net_id == OTHER_ZONE_ID ? OTHER_ZONE : NULL;
    return zone && wl3_combat_phase_view(zone, NULL) ? zone : NULL;
}
static void base_send(void *self, const MethodInfo *m) {
    if (self == manager && m == METHOD && F(void *, manager, PATH_PENDING)) {
        ++base_publishes;
        F(void *, manager, PATH_PENDING) = NULL;
    }
}

/* ---- helpers ---- */
static void reset(const char *name, int who) {
    scenario = name;
    memset(&relayed, 0, sizeof(relayed));
    memset(&received, 0, sizeof(received));
    memset(&copies, 0, sizeof(copies));
    memset(&sender, 0, sizeof(sender));
    memset(objects, 0, sizeof(objects));
    memset(&stats, 0, sizeof(stats));
    memset(&info_rate, 0, sizeof(info_rate));
    memset(&race_rate, 0, sizeof(race_rate));
    memset(&build_rate, 0, sizeof(build_rate));
    own_seq = announced_phase = 0;
    game_ms = 0;
    game_seconds = 0.0;
    timer_read = false;
    lifecycle_missing = false;
    GAME_TIMER = 100.0f;
    lifecycle_class = (Il2CppClass *)classes[3];
    build_world();
    snprintf(scene_name, sizeof(scene_name), "%s", "Colorado Springs");
    selected_zone_value = ZONE;
    phase = wl3_phase_begin(7, 2, HOST, 7, 0, false);
    other_phase = wl3_phase_begin(3, 1, HOST, 7, 0, false);
    phase_known = true;
    other_known = false;
    prefab_missing = dispose_fails = dispose_leaves = instantiate_fails = components_fail = parent_fails = broadcast_fails = false;
    debug_logging = true;
    look_flood = false;
    look_queries = look_frees = 0;
    register_ok = true;
    local = who;
    active = 1;
    base_publishes = recycles = destroys = frees = registers = frame_count = instantiated_active = 0;
    colour_shift = 0.0f;
    wire_zone = ZONE_ID;
    clear_log();
    fake_now = 100000;
    send_original = base_send;
    game_object_class = (Il2CppClass *)classes[1];
    set_pending_m = SET_PENDING_M;
    instantiate_m = INSTANTIATE_M;
    destroy_m = DESTROY_M;
    go_ctor_m = GO_CTOR_M;
    advance_clock();
}
static void pend(float x, int shape, bool shown) {
    memset(event->raw, 0, sizeof(event->raw));
    F(float, event, EVENT_POSITION) = x;
    F(float, event, EVENT_POSITION + 4) = 0.5f;
    F(float, event, EVENT_POSITION + 8) = -x;
    F(int, event, EVENT_SHAPE) = shape;
    F(bool, event, EVENT_SHOWN) = shown;
    F(void *, manager, PATH_PENDING) = event;
}
static void tick_now(void) {
    GAME_TIMER += (float)TICK_MS / 1000.0f;
    send_detour(manager, METHOD);
}
static void ticks(unsigned n) {
    while (n--) tick_now();
}
static wl3_hover_square frame_square(int index, unsigned kind) {
    wl3_hover_square s;
    memset(&s, 0, sizeof(s));
    CHECK(index >= 0 && index < frame_count && wl3_hover_decode(frames[index % 16].wire, frames[index % 16].len, kind, &s));
    return s;
}
static wl3_hover_square last_square(unsigned kind) { return frame_square(frame_count - 1, kind); }
static wl3_hover_square square_at(int owner, uint32_t seq, float x, int shape, bool shown) {
    wl3_hover_square s;
    memset(&s, 0, sizeof(s));
    s.zone_id = wire_zone;
    s.phase = wire_zone == OTHER_ZONE_ID ? other_phase.id : phase.id;
    s.seq = seq;
    s.owner = owner;
    s.shape = shape;
    s.shown = shown;
    s.pos[0] = x;
    s.pos[1] = 0.5f;
    s.pos[2] = -x;
    return s;
}
static void wire_of(unsigned char out[WL3_HOVER_WIRE_SIZE], unsigned kind, int owner, uint32_t seq, float x, int shape, bool shown) {
    wl3_hover_square s = square_at(owner, seq, x, shape, shown);
    CHECK(wl3_hover_encode(out, kind, &s));
}
static void relayed_from_host(int owner, uint32_t seq, float x, int shape, bool shown) {
    unsigned char w[WL3_HOVER_WIRE_SIZE];
    wire_of(w, WL3_HOVER_KIND_SHOW, owner, seq, x, shape, shown);
    on_show(CONN_HOST, w, sizeof(w));
}
static void request_from(void *connection, int owner, uint32_t seq, float x, bool shown) {
    unsigned char w[WL3_HOVER_WIRE_SIZE];
    wire_of(w, WL3_HOVER_KIND_REQUEST, owner, seq, x, WL3_HOVER_SHAPE_ONE, shown);
    on_request(connection, w, sizeof(w));
}
static fobj *root_of(int owner) {
    uint32_t h = objects[wl3_phase_slot(owner)].root;
    return h ? &pool[h - 1] : NULL;
}
static fobj *part_of(int owner, int five) {
    uint32_t h = objects[wl3_phase_slot(owner)].part[five];
    return h ? &pool[h - 1] : NULL;
}
/* What the peer's player sees of owner's square: its one-tile or 5x5 part active in a live copy at x. */
static bool shows(int owner, int five, float x) {
    fobj *root = root_of(owner), *part = part_of(owner, five);
    return root && part && root->alive && part->alive && active_in_hierarchy(part) && root->t->pos[0] == x && part->painted_owner == owner;
}
static bool shows_nothing(int owner) {
    fobj *root = root_of(owner);
    return !root || !root->alive || !root->active;
}
static fobj *copy_of(fobj *part_copy, fobj *source) {
    for (int i = 0; i < part_copy->t->children; ++i)
        if (part_copy->t->child[i]->go->source == source) return part_copy->t->child[i]->go;
    return NULL;
}

/* ---- scenarios ---- */
static void sending(void) {
    wl3_hover_square s;
    reset("an acting guest: its pending square goes to the host as 0x7E41, not as the base event", GUEST_A);
    pend(2.0f, WL3_HOVER_SHAPE_ONE, true);
    tick_now();
    CHECK(base_publishes == 0 && recycles == 1 && !F(void *, manager, PATH_PENDING));
    CHECK(frame_count == 1 && frames[0].type == WL3_HOVER_REQUEST && !frames[0].broadcast);
    s = last_square(WL3_HOVER_KIND_REQUEST);
    CHECK(s.owner == GUEST_A && s.zone_id == ZONE_ID && s.phase == 7 && s.shown && s.shape == WL3_HOVER_SHAPE_ONE && s.pos[0] == 2.0f && s.pos[2] == -2.0f);
    CHECK(logged("phase 7: this player's square goes to the host as message 0x7E41, at the base game's interval of 0.250 s") &&
          !logged("longer than"));
    scenario = "an acting guest: its hide goes the same way, with a later seq";
    pend(2.0f, WL3_HOVER_SHAPE_ONE, false);
    tick_now();
    CHECK(base_publishes == 0 && recycles == 2 && frame_count == 2);
    {
        wl3_hover_square h = last_square(WL3_HOVER_KIND_REQUEST);
        CHECK(!h.shown && h.seq > s.seq);
    }
    scenario = "an acting guest: nothing pending, nothing sent";
    tick_now();
    CHECK(frame_count == 2 && base_publishes == 0);
    scenario = "an acting guest: a 5x5 square keeps its shape";
    pend(4.0f, WL3_HOVER_SHAPE_FIVE, true);
    tick_now();
    CHECK(frame_count == 3 && last_square(WL3_HOVER_KIND_REQUEST).shape == WL3_HOVER_SHAPE_FIVE);

    reset("an acting guest: a square no message can carry (no finite point, an unknown shape) is dropped, and nothing is repeated", GUEST_A);
    pend(2.0f, WL3_HOVER_SHAPE_ONE, true);
    tick_now();
    pend(NAN, WL3_HOVER_SHAPE_ONE, true);
    tick_now();
    pend(2.0f, 7, true);
    tick_now();
    CHECK(frame_count == 1 && base_publishes == 0 && recycles == 3 && stats.dropped == 2 && stats.sent == 1);
    ticks(2u * WL3_HOVER_HEARTBEAT_MS / TICK_MS);
    CHECK(frame_count == 1);

    reset("an interval longer than the lease's margin allows for is logged at the phase's first send", GUEST_A);
    F(float, manager, PATH_INTERVAL) = 2.0f * (float)WL3_HOVER_TICK_MAX_MS / 1000.0f;
    pend(2.0f, WL3_HOVER_SHAPE_ONE, true);
    tick_now();
    CHECK(logged("that interval is longer than the 1000 ms the lease's margin allows for"));

    reset("the acting host: its square goes to both guests with owner 0, and it shows no copy of its own", HOST);
    pend(1.0f, WL3_HOVER_SHAPE_ONE, true);
    tick_now();
    CHECK(base_publishes == 0 && recycles == 1 && frame_count == 1 && frames[0].type == WL3_HOVER_SHOW && frames[0].broadcast && !frames[0].except);
    s = last_square(WL3_HOVER_KIND_SHOW);
    CHECK(s.owner == HOST && s.pos[0] == 1.0f && !root_of(HOST));
    CHECK(logged("this player's square goes to the guests as message 0x7E42"));
}

static void routes(void) {
    reset("a member that has ended: its pending square (a hide too) is disposed of and goes nowhere", GUEST_A);
    phase.ended = wl3_phase_bit(GUEST_A);
    pend(2.0f, WL3_HOVER_SHAPE_ONE, false);
    tick_now();
    CHECK(base_publishes == 0 && recycles == 1 && frame_count == 0 && stats.dropped == 1);
    reset("the ally stage: members' squares go nowhere", HOST);
    phase = wl3_phase_begin(7, 2, HOST, 7, 0, true);
    pend(2.0f, WL3_HOVER_SHAPE_ONE, true);
    tick_now();
    CHECK(base_publishes == 0 && recycles == 1 && frame_count == 0);
    reset("a player who isn't a member keeps the base event", GUEST_B);
    phase = wl3_phase_begin(7, 2, HOST, wl3_phase_bit(HOST) | wl3_phase_bit(GUEST_A), 0, false);
    pend(3.0f, WL3_HOVER_SHAPE_ONE, true);
    tick_now();
    CHECK(base_publishes == 1 && recycles == 0 && frame_count == 0);
    reset("a member whose selected character is in another fight keeps the base event", GUEST_A);
    selected_zone_value = OTHER_ZONE;
    pend(2.0f, WL3_HOVER_SHAPE_ONE, true);
    tick_now();
    CHECK(base_publishes == 1 && recycles == 0 && frame_count == 0);
    reset("no phase known here: the base event", GUEST_A);
    phase_known = false;
    pend(2.0f, WL3_HOVER_SHAPE_ONE, true);
    tick_now();
    CHECK(base_publishes == 1 && frame_count == 0);
    reset("a pending square that can't be disposed of is published by the base game", GUEST_A);
    dispose_fails = true;
    pend(2.0f, WL3_HOVER_SHAPE_ONE, true);
    tick_now();
    CHECK(base_publishes == 1 && frame_count == 0);
    reset("a pending square the dispose call left in place is published by the base game", GUEST_A);
    dispose_leaves = true;
    pend(2.0f, WL3_HOVER_SHAPE_ONE, true);
    tick_now();
    CHECK(base_publishes == 1 && recycles == 1 && frame_count == 0);
    reset("the feature off: the base game's send, untouched", GUEST_A);
    active = 0;
    pend(2.0f, WL3_HOVER_SHAPE_ONE, true);
    tick_now();
    CHECK(base_publishes == 1 && recycles == 0 && frame_count == 0);
    request_from(CONN_A, GUEST_A, 1, 2.0f, true);
    relayed_from_host(GUEST_A, 1, 2.0f, WL3_HOVER_SHAPE_ONE, true);
    CHECK(frame_count == 0 && !root_of(GUEST_A));
}

static void leaving(void) {
    wl3_hover_square hide, show;
    reset("the owner selects a character in another fight: its pending hide goes to the fight it left, and no repeat brings the square back",
          GUEST_A);
    pend(2.0f, WL3_HOVER_SHAPE_ONE, true);
    tick_now();
    selected_zone_value = OTHER_ZONE;
    pend(2.0f, WL3_HOVER_SHAPE_ONE, false);
    tick_now();
    hide = last_square(WL3_HOVER_KIND_REQUEST);
    CHECK(frame_count == 2 && !hide.shown && hide.zone_id == ZONE_ID && hide.phase == 7 && hide.seq == 2 && base_publishes == 0 && recycles == 2);
    CHECK(stats.redirected == 1 && stats.dropped == 0);
    ticks(3u * WL3_HOVER_HEARTBEAT_MS / TICK_MS);
    CHECK(frame_count == 2);
    scenario = "the owner selects a character in another fight: its next square there is the base event";
    pend(5.0f, WL3_HOVER_SHAPE_ONE, true);
    tick_now();
    CHECK(frame_count == 2 && base_publishes == 1);

    reset("the owner selects a character in no fight: a hide to the fight it left first, then its pending show as the base event", GUEST_A);
    pend(2.0f, WL3_HOVER_SHAPE_ONE, true);
    tick_now();
    selected_zone_value = NULL;
    pend(4.0f, WL3_HOVER_SHAPE_ONE, true);
    tick_now();
    hide = last_square(WL3_HOVER_KIND_REQUEST);
    CHECK(frame_count == 2 && !hide.shown && hide.zone_id == ZONE_ID && base_publishes == 1);
    ticks(3u * WL3_HOVER_HEARTBEAT_MS / TICK_MS);
    CHECK(frame_count == 2);

    reset("the owner selects a character in another fight's phase: a hide to the first fight, its square to the second", GUEST_A);
    other_known = true;
    pend(2.0f, WL3_HOVER_SHAPE_ONE, true);
    tick_now();
    selected_zone_value = OTHER_ZONE;
    pend(3.0f, WL3_HOVER_SHAPE_ONE, true);
    tick_now();
    hide = frame_square(1, WL3_HOVER_KIND_REQUEST);
    show = frame_square(2, WL3_HOVER_KIND_REQUEST);
    CHECK(frame_count == 3 && !hide.shown && hide.zone_id == ZONE_ID && show.shown && show.zone_id == OTHER_ZONE_ID &&
          show.phase == other_phase.id && show.seq > hide.seq);

    reset("a move within the fight sends no hide", GUEST_A);
    pend(2.0f, WL3_HOVER_SHAPE_ONE, true);
    tick_now();
    pend(3.0f, WL3_HOVER_SHAPE_ONE, true);
    tick_now();
    show = last_square(WL3_HOVER_KIND_REQUEST);
    CHECK(frame_count == 2 && show.shown && show.pos[0] == 3.0f);
    reset("the owner away from the fight with nothing pending, for longer than the lease: no heartbeat brings its square back on return",
          GUEST_A);
    pend(2.0f, WL3_HOVER_SHAPE_ONE, true);
    tick_now();
    selected_zone_value = OTHER_ZONE;
    ticks(WL3_HOVER_LEASE_MS / TICK_MS + 2u);
    selected_zone_value = ZONE;
    ticks(2u * WL3_HOVER_HEARTBEAT_MS / TICK_MS);
    CHECK(frame_count == 1);
    reset("the owner away from the fight with nothing pending, briefly: the heartbeat keeps its square on return", GUEST_A);
    pend(2.0f, WL3_HOVER_SHAPE_ONE, true);
    tick_now();
    selected_zone_value = OTHER_ZONE;
    ticks(4);
    selected_zone_value = ZONE;
    ticks((WL3_HOVER_HEARTBEAT_MS + TICK_MS - 1u) / TICK_MS);
    CHECK(frame_count == 2 && last_square(WL3_HOVER_KIND_REQUEST).shown);
    reset("the owner's fight is cleaned up: its last square there is never repeated", GUEST_A);
    pend(2.0f, WL3_HOVER_SHAPE_ONE, true);
    tick_now();
    wl3_combat_phase_hover_forget(ZONE, ZONE_ID);
    ticks(2u * WL3_HOVER_HEARTBEAT_MS / TICK_MS);
    CHECK(frame_count == 1);
    reset("another fight's cleanup leaves the owner's last square", GUEST_A);
    pend(2.0f, WL3_HOVER_SHAPE_ONE, true);
    tick_now();
    wl3_combat_phase_hover_forget(OTHER_ZONE, OTHER_ZONE_ID);
    ticks((WL3_HOVER_HEARTBEAT_MS + TICK_MS - 1u) / TICK_MS);
    CHECK(frame_count == 2);

    reset("the owner leaves a fight where it has ended: its copies are hidden there already, nothing is sent", GUEST_A);
    pend(2.0f, WL3_HOVER_SHAPE_ONE, true);
    tick_now();
    phase.ended = wl3_phase_bit(GUEST_A);
    selected_zone_value = OTHER_ZONE;
    pend(2.0f, WL3_HOVER_SHAPE_ONE, false);
    tick_now();
    CHECK(frame_count == 1 && base_publishes == 1);
}

static void relaying(void) {
    fobj *root, *part;
    wl3_hover_square s;
    reset("the host relays an acting guest's square to the other guest and shows it in its owner's colour", HOST);
    request_from(CONN_A, GUEST_A, 3, 2.0f, true);
    CHECK(frame_count == 1 && frames[0].type == WL3_HOVER_SHOW && frames[0].broadcast && frames[0].except == CONN_A);
    s = last_square(WL3_HOVER_KIND_SHOW);
    CHECK(s.owner == GUEST_A && s.seq == 3 && s.pos[0] == 2.0f);
    CHECK(shows(GUEST_A, 0, 2.0f) && !part_of(GUEST_A, 1));
    root = root_of(GUEST_A);
    part = part_of(GUEST_A, 0);
    scenario = "the copy: under the manager's transform with the prefab root's rotation and scale";
    CHECK(root->t->parent == manager_go->t && root->t->rot[0] == 0.5f && root->t->scale[1] == 2.0f && !strcmp(root->name, "WL3MPFix Hover P2"));
    CHECK(part->source == mp && part->t->parent == root->t && !part->has_indicator && instantiated_active == 0);
    scenario = "the host refuses: an ended member, a forged owner, an unassigned sender, a malformed frame";
    phase.ended = wl3_phase_bit(GUEST_B);
    request_from(CONN_B, GUEST_B, 1, 3.0f, true);
    request_from(CONN_B, GUEST_A, 9, 3.0f, true);
    request_from(NULL, GUEST_A, 9, 3.0f, true);
    {
        unsigned char w[WL3_HOVER_WIRE_SIZE];
        wire_of(w, WL3_HOVER_KIND_SHOW, GUEST_A, 9, 3.0f, WL3_HOVER_SHAPE_ONE, true);
        on_request(CONN_A, w, sizeof(w));
        on_request(CONN_A, w, sizeof(w) - 1);
    }
    CHECK(frame_count == 1 && shows(GUEST_A, 0, 2.0f) && !root_of(GUEST_B) && logged("malformed square"));
    scenario = "the host refuses a square older than the last one it relayed";
    request_from(CONN_A, GUEST_A, 2, 6.0f, true);
    CHECK(frame_count == 1 && shows(GUEST_A, 0, 2.0f));
    scenario = "the host ignores a relayed square: it only comes from the host";
    relayed_from_host(GUEST_A, 9, 3.0f, WL3_HOVER_SHAPE_ONE, true);
    CHECK(shows(GUEST_A, 0, 2.0f));
    reset("a guest drops a request: only the host relays", GUEST_B);
    request_from(CONN_A, GUEST_A, 1, 7.0f, true);
    CHECK(frame_count == 0 && !root_of(GUEST_A));

    reset("the host records every square it accepted, also one it couldn't relay", HOST);
    s = square_at(HOST, 5, 1.0f, WL3_HOVER_SHAPE_ONE, true);
    broadcast_fails = true;
    relay(NULL, 0, &s);
    CHECK(frame_count == 0 && logged("square could not be relayed"));
    broadcast_fails = false;
    relay(NULL, 0, &s);
    CHECK(frame_count == 0);
}

static void showing(void) {
    fobj *root;
    reset("a guest shows the relayed square of each other acting player at once", GUEST_B);
    relayed_from_host(HOST, 1, 1.0f, WL3_HOVER_SHAPE_ONE, true);
    relayed_from_host(GUEST_A, 1, 2.0f, WL3_HOVER_SHAPE_ONE, true);
    CHECK(shows(HOST, 0, 1.0f) && shows(GUEST_A, 0, 2.0f) && root_of(HOST) != root_of(GUEST_A));
    CHECK(part_of(GUEST_A, 0)->paints == 1 && part_of(GUEST_A, 0)->decal_paints == 0);
    scenario = "a move moves the same copy and repaints only its decals";
    root = root_of(GUEST_A);
    relayed_from_host(GUEST_A, 2, 5.0f, WL3_HOVER_SHAPE_ONE, true);
    CHECK(shows(GUEST_A, 0, 5.0f) && root_of(GUEST_A) == root && part_of(GUEST_A, 0)->paints == 1 && part_of(GUEST_A, 0)->decal_paints == 1);
    scenario = "the owner's colour changes (who is present changed): the renderers are painted again";
    colour_shift = 0.125f;
    relayed_from_host(GUEST_A, 3, 5.0f, WL3_HOVER_SHAPE_ONE, true);
    CHECK(part_of(GUEST_A, 0)->paints == 2 && part_of(GUEST_A, 0)->decal_paints == 1);
    relayed_from_host(GUEST_A, 4, 5.0f, WL3_HOVER_SHAPE_ONE, true);
    CHECK(part_of(GUEST_A, 0)->paints == 2 && part_of(GUEST_A, 0)->decal_paints == 2);
    scenario = "a hide hides that copy only";
    relayed_from_host(GUEST_A, 5, 5.0f, WL3_HOVER_SHAPE_ONE, false);
    CHECK(shows_nothing(GUEST_A) && shows(HOST, 0, 1.0f));
    scenario = "an older show doesn't bring it back";
    relayed_from_host(GUEST_A, 4, 6.0f, WL3_HOVER_SHAPE_ONE, true);
    CHECK(shows_nothing(GUEST_A));
    scenario = "a relayed square not from the host, or its own, is ignored; its own is logged";
    {
        unsigned char w[WL3_HOVER_WIRE_SIZE];
        wire_of(w, WL3_HOVER_KIND_SHOW, GUEST_A, 9, 8.0f, WL3_HOVER_SHAPE_ONE, true);
        on_show(CONN_A, w, sizeof(w));
        CHECK(shows_nothing(GUEST_A));
        wire_of(w, WL3_HOVER_KIND_SHOW, GUEST_B, 9, 8.0f, WL3_HOVER_SHAPE_ONE, true);
        on_show(CONN_HOST, w, sizeof(w));
        CHECK(!root_of(GUEST_B) && logged("refused: own-square"));
    }
    scenario = "a show again after a hide uses the same copy and repaints its decals";
    relayed_from_host(GUEST_A, 6, 6.0f, WL3_HOVER_SHAPE_ONE, true);
    CHECK(shows(GUEST_A, 0, 6.0f) && root_of(GUEST_A) == root && part_of(GUEST_A, 0)->decal_paints == 3);

    reset("a player outside the fight (its selected character in no fight) shows the members' squares", GUEST_B);
    selected_zone_value = NULL;
    phase = wl3_phase_begin(7, 2, HOST, wl3_phase_bit(HOST) | wl3_phase_bit(GUEST_A), 0, false);
    relayed_from_host(GUEST_A, 1, 2.0f, WL3_HOVER_SHAPE_ONE, true);
    CHECK(shows(GUEST_A, 0, 2.0f));
}

static void shapes(void) {
    fobj *part;
    reset("5x5: the holder's copy, made under an inactive copy, the multilayer big square on, the local big square and 5x5 squares off",
          GUEST_B);
    relayed_from_host(GUEST_A, 1, 2.0f, WL3_HOVER_SHAPE_ONE, true);
    relayed_from_host(GUEST_A, 2, 3.0f, WL3_HOVER_SHAPE_FIVE, true);
    part = part_of(GUEST_A, 1);
    CHECK(shows(GUEST_A, 1, 3.0f) && part->source == holder && instantiated_active == 0);
    CHECK(active_in_hierarchy(copy_of(part, big_multi_go)) && !copy_of(part, big_go)->active && !copy_of(part, square_go[0])->active &&
          !copy_of(part, square_go[1])->active);
    CHECK(!active_in_hierarchy(part_of(GUEST_A, 0)));
    CHECK(debug_logged("faction 1's one-tile copy shows at") && debug_logged("faction 1's 5x5 copy shows at") &&
          debug_logged("layer 0; its source is the prefab root's child; 0 of 0 renderers and 0 of 0 decals under it are enabled in active objects"));
    CHECK(debug_logged("layer 5; its source is the prefab root's child; 1 of 3 renderers and 1 of 3 decals under it are enabled in active objects") &&
          !debug_logged("are counted") && look_queries == 4 && look_frees == 4);
    scenario = "back to one tile: the 5x5 copy off";
    relayed_from_host(GUEST_A, 3, 4.0f, WL3_HOVER_SHAPE_ONE, true);
    CHECK(shows(GUEST_A, 0, 4.0f) && !active_in_hierarchy(part_of(GUEST_A, 1)));
    scenario = "3x3 and 3x5 move the look last shown to the new point, in its owner's colour";
    relayed_from_host(GUEST_A, 4, 5.0f, 1, true);
    CHECK(shows(GUEST_A, 0, 5.0f) && !active_in_hierarchy(part_of(GUEST_A, 1)));
    clear_log();
    relayed_from_host(GUEST_A, 5, 6.0f, WL3_HOVER_SHAPE_FIVE, true);
    CHECK(!debug_logged("copy shows at"));
    relayed_from_host(GUEST_A, 6, 7.0f, 3, true);
    CHECK(shows(GUEST_A, 1, 7.0f) && !active_in_hierarchy(part_of(GUEST_A, 0)) && part_of(GUEST_A, 1)->decal_paints == 2);
    scenario = "3x3 and 3x5: a hide hides, and the next one shows the same look again";
    relayed_from_host(GUEST_A, 7, 7.0f, 3, false);
    CHECK(shows_nothing(GUEST_A));
    relayed_from_host(GUEST_A, 8, 8.0f, 1, true);
    CHECK(shows(GUEST_A, 1, 8.0f));
    reset("3x3 and 3x5: a copy that has shown no look yet shows nothing", GUEST_B);
    relayed_from_host(GUEST_A, 1, 2.0f, 1, true);
    relayed_from_host(GUEST_A, 2, 3.0f, 3, true);
    CHECK(shows_nothing(GUEST_A) && !copies.shown[1] && !root_of(GUEST_A));
    scenario = "3x3 and 3x5: a copy rebuilt after a scene change has no look to keep";
    relayed_from_host(GUEST_A, 3, 4.0f, WL3_HOVER_SHAPE_ONE, true);
    snprintf(scene_name, sizeof(scene_name), "%s", "Denver");
    tick_now();
    relayed_from_host(GUEST_A, 4, 5.0f, 1, true);
    CHECK(shows_nothing(GUEST_A) && !copies.shown[1]);
    scenario = "3x3 and 3x5: a show right after a scene change, before any tick, has no look to keep either";
    relayed_from_host(GUEST_A, 5, 4.0f, WL3_HOVER_SHAPE_ONE, true);
    snprintf(scene_name, sizeof(scene_name), "%s", "Aspen");
    relayed_from_host(GUEST_A, 6, 5.0f, WL3_HOVER_SHAPE_THREE, true);
    CHECK(shows_nothing(GUEST_A) && !copies.shown[1]);

    reset("5x5: a multilayer square outside the holder shows nothing", GUEST_B);
    big_multi_go->t->parent = NULL; /* a top-level object at sibling index 2, not under the holder */
    big_multi_go->t->index = 2;
    relayed_from_host(GUEST_A, 1, 3.0f, WL3_HOVER_SHAPE_FIVE, true);
    CHECK(shows_nothing(GUEST_A) && !part_of(GUEST_A, 1) && logged("big5x5SquareMultilayer isn't under fiveByFiveSquareHolder"));
    reset("5x5: the first show's line counts the first 64 renderers and says so", GUEST_B);
    look_flood = true;
    relayed_from_host(GUEST_A, 1, 3.0f, WL3_HOVER_SHAPE_FIVE, true);
    CHECK(debug_logged("faction 1's 5x5 copy has 70 renderers and 3 decals; only the first 64 of each are counted") &&
          debug_logged("62 of 64 renderers and 1 of 3 decals"));
    reset("5x5: with debug logging off, the first show reads nothing for its line", GUEST_B);
    debug_logging = false;
    relayed_from_host(GUEST_A, 1, 3.0f, WL3_HOVER_SHAPE_FIVE, true);
    CHECK(shows(GUEST_A, 1, 3.0f) && look_queries == 0 && !debug_logged("copy shows at"));
    reset("5x5: a holder deeper in the prefab than its root's children is named in the first show's line", GUEST_B);
    holder->t->parent = mp->t;
    relayed_from_host(GUEST_A, 1, 3.0f, WL3_HOVER_SHAPE_FIVE, true);
    CHECK(shows(GUEST_A, 1, 3.0f) && debug_logged("faction 1's 5x5 copy shows at") && debug_logged("its source isn't the prefab root's child"));

    reset("a part that carries a CombatMovementIndicator isn't shown and is destroyed", GUEST_B);
    mp->has_indicator = true;
    relayed_from_host(GUEST_A, 1, 2.0f, WL3_HOVER_SHAPE_ONE, true);
    CHECK(shows_nothing(GUEST_A) && !part_of(GUEST_A, 0) && destroys == 1 && logged("it has a CombatMovementIndicator"));
    reset("a part whose components can't be listed isn't shown", GUEST_B);
    components_fail = true;
    relayed_from_host(GUEST_A, 1, 2.0f, WL3_HOVER_SHAPE_ONE, true);
    CHECK(shows_nothing(GUEST_A) && !part_of(GUEST_A, 0));
    reset("no prefab: nothing is shown", GUEST_B);
    prefab_missing = true;
    relayed_from_host(GUEST_A, 1, 2.0f, WL3_HOVER_SHAPE_ONE, true);
    CHECK(!root_of(GUEST_A) && !copies.shown[1] && logged("no CombatPathManager.movementIndicatorPrefab"));
    reset("a copy that can't be put under the manager is destroyed and shows nothing", GUEST_B);
    parent_fails = true;
    relayed_from_host(GUEST_A, 1, 2.0f, WL3_HOVER_SHAPE_ONE, true);
    CHECK(!root_of(GUEST_A) && !copies.shown[1] && destroys == 1 && logged("its copy could not be placed"));
    reset("Instantiate fails: nothing is shown", GUEST_B);
    instantiate_fails = true;
    relayed_from_host(GUEST_A, 1, 2.0f, WL3_HOVER_SHAPE_ONE, true);
    CHECK(shows_nothing(GUEST_A) && !copies.shown[1]);
}

static void refusals(void) {
    reset("refusals: a forged or unassigned square is logged, an ordinary race only at debug level", HOST);
    phase.ended = wl3_phase_bit(GUEST_B);
    request_from(CONN_B, GUEST_B, 1, 3.0f, true);
    CHECK(logs == 0);
    request_from(CONN_B, GUEST_A, 2, 3.0f, true);
    CHECK(logs == 1 && logged("refused: another-owner"));
    scenario = "refusals: the races' lines don't use up the budget of the lines that are always written";
    for (uint32_t seq = 2; seq < 2u + WL3_TURNLOG_BURST + 8u; ++seq) request_from(CONN_B, GUEST_B, seq, 3.0f, true);
    clear_log();
    request_from(CONN_B, GUEST_A, 99, 3.0f, true);
    CHECK(logs == 1 && logged("refused: another-owner"));
    scenario = "refusals: the races' lines dropped by their limit are reported at debug level";
    fake_now += WL3_TURNLOG_REFILL_MS;
    request_from(CONN_B, GUEST_B, 100, 3.0f, true);
    {
        char expect[80];
        snprintf(expect, sizeof(expect), "%u debug lines were dropped by the rate limit", 1u + (WL3_TURNLOG_BURST + 8u) - WL3_TURNLOG_BURST);
        CHECK(debug_logged(expect) && !logged("lines were dropped"));
    }
}

static void hiding(void) {
    reset("the owner ends: its copy hides at the view change, and a later show is refused", GUEST_B);
    relayed_from_host(HOST, 1, 1.0f, WL3_HOVER_SHAPE_ONE, true);
    relayed_from_host(GUEST_A, 1, 2.0f, WL3_HOVER_SHAPE_ONE, true);
    phase.ended = wl3_phase_bit(GUEST_A);
    wl3_combat_phase_hover_view(ZONE, &phase);
    CHECK(shows_nothing(GUEST_A) && shows(HOST, 0, 1.0f) && !logged("a phase ended here"));
    relayed_from_host(GUEST_A, 2, 3.0f, WL3_HOVER_SHAPE_ONE, true);
    CHECK(shows_nothing(GUEST_A));
    scenario = "another fight's view change leaves the copies";
    wl3_combat_phase_hover_view(OTHER_ZONE, NULL);
    CHECK(shows(HOST, 0, 1.0f));
    scenario = "the ally stage hides";
    phase = wl3_phase_begin(7, 2, HOST, 7, 0, true);
    wl3_combat_phase_hover_view(ZONE, &phase);
    CHECK(shows_nothing(HOST));

    reset("the phase ends: every copy hides, and the counts are logged once", GUEST_B);
    relayed_from_host(HOST, 1, 1.0f, WL3_HOVER_SHAPE_ONE, true);
    relayed_from_host(GUEST_A, 1, 2.0f, WL3_HOVER_SHAPE_ONE, true);
    phase.stage = WL3_PHASE_OFF;
    wl3_combat_phase_hover_view(ZONE, &phase);
    CHECK(shows_nothing(HOST) && shows_nothing(GUEST_A) && logged("the phase ended): ") &&
          logged("other players' squares shown 2, hidden 2, copies built 2"));
    clear_log();
    wl3_combat_phase_hover_view(ZONE, &phase);
    CHECK(logs == 0);
    scenario = "the counts: a fight without a phase activity of this peer logs nothing, also when it published base events";
    pend(2.0f, WL3_HOVER_SHAPE_ONE, true);
    tick_now();
    wl3_combat_phase_hover_view(OTHER_ZONE, NULL);
    CHECK(base_publishes == 1 && logs == 0);
    scenario = "the counts: base events published while a copy shows are counted";
    phase = wl3_phase_begin(8, 3, HOST, wl3_phase_bit(HOST) | wl3_phase_bit(GUEST_A), 0, false);
    relayed_from_host(GUEST_A, 1, 2.0f, WL3_HOVER_SHAPE_ONE, true);
    pend(3.0f, WL3_HOVER_SHAPE_ONE, true);
    tick_now();
    wl3_combat_phase_hover_view(OTHER_ZONE, NULL);
    CHECK(base_publishes == 2 && logs == 0 && shows(GUEST_A, 0, 2.0f));
    phase.stage = WL3_PHASE_OFF;
    wl3_combat_phase_hover_view(ZONE, &phase);
    CHECK(logs == 1 && logged("base events published while a copy showed 1"));
    reset("the counts: a 5x5 part made under the root an earlier phase made counts as a copy built", GUEST_B);
    relayed_from_host(GUEST_A, 1, 2.0f, WL3_HOVER_SHAPE_ONE, true);
    phase.stage = WL3_PHASE_OFF;
    wl3_combat_phase_hover_view(ZONE, &phase);
    CHECK(logged("shown 1, hidden 1, copies built 1"));
    clear_log();
    phase = wl3_phase_begin(8, 3, HOST, 7, 0, false);
    relayed_from_host(GUEST_A, 2, 3.0f, WL3_HOVER_SHAPE_FIVE, true);
    CHECK(shows(GUEST_A, 1, 3.0f) && root_of(GUEST_A) && part_of(GUEST_A, 0));
    phase.stage = WL3_PHASE_OFF;
    wl3_combat_phase_hover_view(ZONE, &phase);
    CHECK(logs == 1 && logged("shown 1, hidden 1, copies built 1"));

    reset("the counts on the host: its own sends and drops, the relays and the refusals, as this scenario made them", HOST);
    {
        unsigned sends = 0, drops = 0, accepted = 0, refused_here = 0;
        char expect[200];
        pend(1.0f, WL3_HOVER_SHAPE_ONE, true);
        tick_now();
        ++sends;
        pend(1.5f, WL3_HOVER_SHAPE_ONE, true);
        tick_now();
        ++sends;
        request_from(CONN_A, GUEST_A, 1, 2.0f, true);
        ++accepted;
        request_from(CONN_B, GUEST_A, 2, 3.0f, true);
        ++refused_here;
        request_from(CONN_A, GUEST_A, 1, 2.0f, true);
        ++refused_here;
        wire_zone = 99u; /* a fight with no phase here: not this phase's refusal */
        request_from(CONN_A, GUEST_A, 5, 2.0f, true);
        wire_zone = ZONE_ID;
        request_from(CONN_A, GUEST_A, 3, 2.0f, false);
        ++accepted;
        request_from(CONN_A, GUEST_A, 4, 2.0f, false); /* a second hide hides nothing more */
        ++accepted;
        phase.ended = wl3_phase_bit(HOST);
        wl3_combat_phase_hover_view(ZONE, &phase);
        pend(1.0f, WL3_HOVER_SHAPE_ONE, false);
        tick_now();
        ++drops;
        phase.stage = WL3_PHASE_OFF;
        wl3_combat_phase_hover_view(ZONE, &phase);
        snprintf(expect, sizeof(expect), "own squares sent %u (repeats 0), dropped %u, redirected 0; relayed %u, refused %u; other players' squares shown 1, hidden 1, copies built 1",
                 sends, drops, sends + accepted, refused_here);
        CHECK(logged(expect));
    }

    reset("the counts on an acting guest: its own sends, with no square from anyone else", GUEST_A);
    pend(2.0f, WL3_HOVER_SHAPE_ONE, true);
    tick_now();
    phase.stage = WL3_PHASE_OFF;
    wl3_combat_phase_hover_view(ZONE, &phase);
    CHECK(logged("own squares sent 1 (repeats 0), dropped 0, redirected 0; relayed 0, refused 0"));

    reset("the counts on a guest: a refusal before any square it showed", GUEST_B);
    phase.ended = wl3_phase_bit(GUEST_A);
    relayed_from_host(GUEST_A, 1, 2.0f, WL3_HOVER_SHAPE_ONE, true);
    phase.stage = WL3_PHASE_OFF;
    wl3_combat_phase_hover_view(ZONE, &phase);
    CHECK(logged("relayed 0, refused 1; other players' squares shown 0"));
    reset("the counts on a guest: a square for a fight it doesn't know counts for no fight", GUEST_B);
    wire_zone = 99u;
    relayed_from_host(GUEST_A, 1, 2.0f, WL3_HOVER_SHAPE_ONE, true);
    wire_zone = ZONE_ID;
    relayed_from_host(GUEST_A, 1, 2.0f, WL3_HOVER_SHAPE_ONE, true);
    phase.stage = WL3_PHASE_OFF;
    wl3_combat_phase_hover_view(ZONE, &phase);
    CHECK(logged("relayed 0, refused 0; other players' squares shown 1"));

    reset("the fight is cleaned up mid-phase: its copies hide and its counts are logged then", GUEST_B);
    relayed_from_host(GUEST_A, 5, 2.0f, WL3_HOVER_SHAPE_ONE, true);
    wl3_combat_phase_hover_forget(ZONE, ZONE_ID);
    CHECK(shows_nothing(GUEST_A) && logs == 1 && logged("the fight is cleaned up): ") && logged("shown 1, hidden 1, copies built 1"));
    scenario = "the fight is cleaned up mid-phase: a phase in another fight then logs its own counts";
    clear_log();
    other_known = true;
    wire_zone = OTHER_ZONE_ID;
    relayed_from_host(GUEST_A, 1, 4.0f, WL3_HOVER_SHAPE_ONE, true);
    CHECK(shows(GUEST_A, 0, 4.0f));
    other_phase.stage = WL3_PHASE_OFF;
    wl3_combat_phase_hover_view(OTHER_ZONE, &other_phase);
    CHECK(shows_nothing(GUEST_A) && logs == 1 && logged("the phase ended): ") && logged("shown 1, hidden 1, copies built 0"));

    reset("the fight is cleaned up: its records go, so a fight with its net id and phase id starts again at seq 1", GUEST_B);
    relayed_from_host(GUEST_A, 5, 2.0f, WL3_HOVER_SHAPE_ONE, true);
    relayed_from_host(GUEST_A, 1, 3.0f, WL3_HOVER_SHAPE_ONE, true);
    CHECK(shows(GUEST_A, 0, 2.0f));
    wl3_combat_phase_hover_forget(ZONE, ZONE_ID);
    relayed_from_host(GUEST_A, 1, 3.0f, WL3_HOVER_SHAPE_ONE, true);
    CHECK(shows(GUEST_A, 0, 3.0f));
    reset("the fight is cleaned up: the host's records go too", HOST);
    request_from(CONN_A, GUEST_A, 5, 2.0f, true);
    wl3_combat_phase_hover_forget(ZONE, ZONE_ID);
    request_from(CONN_A, GUEST_A, 1, 3.0f, true);
    CHECK(frame_count == 2 && shows(GUEST_A, 0, 3.0f));
    scenario = "the fight is cleaned up: with the feature off nothing happens";
    active = 0;
    wl3_combat_phase_hover_forget(ZONE, ZONE_ID);
    wl3_combat_phase_hover_view(ZONE, NULL);
    CHECK(shows(GUEST_A, 0, 3.0f));
}

static void nets(void) {
    fobj *root;
    wl3_hover_square again;
    reset("a scene change: the next tick destroys the copies; the next show builds new ones", GUEST_B);
    relayed_from_host(GUEST_A, 1, 2.0f, WL3_HOVER_SHAPE_ONE, true);
    root = root_of(GUEST_A);
    tick_now();
    CHECK(root->alive);
    snprintf(scene_name, sizeof(scene_name), "%s", "Denver");
    tick_now();
    CHECK(!root->alive && !root_of(GUEST_A) && !copies.shown[1]);
    relayed_from_host(GUEST_A, 2, 3.0f, WL3_HOVER_SHAPE_ONE, true);
    CHECK(shows(GUEST_A, 0, 3.0f) && root_of(GUEST_A) != root);
    scenario = "a show right after a scene change, before any tick, builds a new copy";
    root = root_of(GUEST_A);
    snprintf(scene_name, sizeof(scene_name), "%s", "Aspen");
    relayed_from_host(GUEST_A, 3, 4.0f, WL3_HOVER_SHAPE_ONE, true);
    CHECK(!root->alive && root_of(GUEST_A) != root && shows(GUEST_A, 0, 4.0f));
    scenario = "a loading screen (not in gameplay) destroys them too";
    root = root_of(GUEST_A);
    F(int, game, GAME_STATE) = 1;
    tick_now();
    CHECK(!root->alive && !root_of(GUEST_A));

    reset("a copy destroyed outside this feature is rebuilt at the next show", GUEST_B);
    relayed_from_host(GUEST_A, 1, 2.0f, WL3_HOVER_SHAPE_ONE, true);
    root = root_of(GUEST_A);
    kill_tree(root);
    relayed_from_host(GUEST_A, 2, 3.0f, WL3_HOVER_SHAPE_ONE, true);
    CHECK(shows(GUEST_A, 0, 3.0f) && root_of(GUEST_A) != root && frees == 2);
    scenario = "a copy destroyed outside this feature is dropped at the next tick";
    kill_tree(root_of(GUEST_A));
    tick_now();
    CHECK(!root_of(GUEST_A) && !copies.shown[1] && frees == 4);

    reset("the lease: a copy whose owner sent nothing for the lease hides at the next tick", GUEST_B);
    relayed_from_host(GUEST_A, 1, 2.0f, WL3_HOVER_SHAPE_ONE, true);
    ticks(WL3_HOVER_LEASE_MS / TICK_MS);
    CHECK(shows(GUEST_A, 0, 2.0f));
    tick_now();
    CHECK(shows_nothing(GUEST_A) && root_of(GUEST_A)->alive && stats.hidden == 1);
    scenario = "the lease: its owner's repeat every heartbeat keeps the copy";
    for (uint32_t seq = 2; seq < 12; ++seq) {
        relayed_from_host(GUEST_A, seq, 2.0f, WL3_HOVER_SHAPE_ONE, true);
        ticks(WL3_HOVER_HEARTBEAT_MS / TICK_MS);
        CHECK(shows(GUEST_A, 0, 2.0f));
    }
    scenario = "the lease counts game time, not the wall clock";
    fake_now += 10u * WL3_HOVER_LEASE_MS;
    tick_now();
    CHECK(shows(GUEST_A, 0, 2.0f));
    reset("the lease counts the game timer, not the base interval", GUEST_B);
    F(float, manager, PATH_INTERVAL) = 100.0f;
    relayed_from_host(GUEST_A, 1, 2.0f, WL3_HOVER_SHAPE_ONE, true);
    ticks(WL3_HOVER_LEASE_MS / TICK_MS);
    CHECK(shows(GUEST_A, 0, 2.0f));
    tick_now();
    CHECK(shows_nothing(GUEST_A));
    reset("the lease: a run that finds the game timer further on counts all of it", GUEST_B);
    relayed_from_host(GUEST_A, 1, 2.0f, WL3_HOVER_SHAPE_ONE, true);
    GAME_TIMER += (float)WL3_HOVER_LEASE_MS / 1000.0f;
    tick_now();
    CHECK(shows_nothing(GUEST_A));
    reset("the lease: a game timer that went back adds nothing", GUEST_B);
    relayed_from_host(GUEST_A, 1, 2.0f, WL3_HOVER_SHAPE_ONE, true);
    GAME_TIMER -= 1000.0f;
    tick_now();
    ticks(WL3_HOVER_LEASE_MS / TICK_MS);
    CHECK(shows(GUEST_A, 0, 2.0f));
    tick_now();
    CHECK(shows_nothing(GUEST_A));
    reset("the lease: with no LifeCycleManager the clock stops, and starts again from its next reading", GUEST_B);
    relayed_from_host(GUEST_A, 1, 2.0f, WL3_HOVER_SHAPE_ONE, true);
    lifecycle_missing = true;
    ticks(2u * WL3_HOVER_LEASE_MS / TICK_MS);
    CHECK(shows(GUEST_A, 0, 2.0f));
    lifecycle_missing = false;
    ticks(WL3_HOVER_LEASE_MS / TICK_MS + 1u);
    CHECK(shows(GUEST_A, 0, 2.0f));
    tick_now();
    CHECK(shows_nothing(GUEST_A));

    reset("heartbeat: the acting member's shown square is sent again, with a new seq, once a heartbeat passed", GUEST_A);
    pend(2.0f, WL3_HOVER_SHAPE_ONE, true);
    tick_now();
    fake_now += 10u * WL3_HOVER_HEARTBEAT_MS;
    ticks((WL3_HOVER_HEARTBEAT_MS + TICK_MS - 1u) / TICK_MS - 1u);
    CHECK(frame_count == 1);
    tick_now();
    CHECK(frame_count == 2);
    again = last_square(WL3_HOVER_KIND_REQUEST);
    CHECK(again.seq == 2 && again.shown && again.pos[0] == 2.0f && again.owner == GUEST_A && stats.beats == 1);
    scenario = "heartbeat: not after the member ended";
    phase.ended = wl3_phase_bit(GUEST_A);
    ticks(2u * WL3_HOVER_HEARTBEAT_MS / TICK_MS);
    CHECK(frame_count == 2);
    reset("heartbeat: not for a hidden square", GUEST_A);
    pend(2.0f, WL3_HOVER_SHAPE_ONE, false);
    tick_now();
    ticks(2u * WL3_HOVER_HEARTBEAT_MS / TICK_MS);
    CHECK(frame_count == 1);
    reset("heartbeat: not once the next square went out as the base event", GUEST_A);
    pend(2.0f, WL3_HOVER_SHAPE_ONE, true);
    tick_now();
    dispose_fails = true;
    pend(3.0f, WL3_HOVER_SHAPE_ONE, true);
    tick_now();
    dispose_fails = false;
    ticks(2u * WL3_HOVER_HEARTBEAT_MS / TICK_MS);
    CHECK(frame_count == 1 && base_publishes == 1);
}

static void sites(void) {
    reset("sites: SendPendingCombatMovementChangedEvent's entry, six bytes stolen, no fixups", GUEST_A);
    CHECK(combat_phase_hover.flags == WL3_REQUIRES_3P && WL3_COUNT(hover_hooks) == 1 && hover_hooks[0].site.rva == 0x10AC500 &&
          hover_hooks[0].stolen == 6 && hover_hooks[0].site.length == 39 && !hover_hooks[0].site.fixup_count &&
          hover_hooks[0].detour == (void *)send_detour);
    CHECK(hover_offsets[0].expected == PATH_INTERVAL && hover_offsets[1].expected == PATH_PENDING && hover_offsets[2].expected == EVENT_POSITION &&
          hover_offsets[3].expected == EVENT_SHAPE && hover_offsets[4].expected == EVENT_SHOWN &&
          !strcmp(hover_offsets[7].klass, "LifeCycleManager") && !strcmp(hover_offsets[7].field, "gameTimer") &&
          hover_offsets[7].expected == LCM_GAME_TIMER);
    scenario = "sites: ui_presentation isn't a dependency (without it the copies keep the asset's look)";
    for (size_t i = 0; i < WL3_COUNT(hover_deps); ++i) CHECK(strcmp(hover_deps[i], "ui_presentation") != 0);
    scenario = "post: binds the methods and registers the request from guests and the show from the host";
    set_pending_m = instantiate_m = destroy_m = go_ctor_m = NULL;
    lifecycle_class = NULL;
    CHECK(hover_post() == 1 && set_pending_m == SET_PENDING_M && instantiate_m == INSTANTIATE_M && destroy_m == DESTROY_M && go_ctor_m == GO_CTOR_M &&
          lifecycle_class == (Il2CppClass *)classes[3]);
    CHECK(registers == 2 && registered[0].type == WL3_HOVER_REQUEST && registered[0].flags == WL3_NETMSG_CLIENT_TO_HOST &&
          registered[0].fn == on_request && registered[1].type == WL3_HOVER_SHOW && registered[1].flags == WL3_NETMSG_HOST_TO_CLIENT &&
          registered[1].fn == on_show);
    scenario = "post: a method elsewhere leaves the feature off, unregistered";
    registers = 0;
    set_pending_rva = 0x10ACA40;
    CHECK(hover_post() == 0 && registers == 0);
    set_pending_rva = 0x10ACA30;
    scenario = "post: a refused registration leaves the feature off";
    register_ok = false;
    CHECK(hover_post() == 0);
}

/* The hook's window in GameAssembly.dll: the bytes at RVA 0x10AC500 through the section table, and nowhere else. */
static void bytes(const char *path) {
    FILE *f = path ? fopen(path, "rb") : NULL;
    static unsigned char image[0x6000000];
    size_t n = f ? fread(image, 1, sizeof(image), f) : 0;
    uint32_t pe, at = 0;
    unsigned matches = 0;
    if (f) fclose(f);
    scenario = "bytes: the expected window at RVA 0x10AC500 of GameAssembly.dll, unique in the file";
    CHECK(n > 0x1000 && n < sizeof(image));
    memcpy(&pe, image + 0x3c, 4);
    {
        uint16_t count, optional;
        memcpy(&count, image + pe + 6, 2);
        memcpy(&optional, image + pe + 20, 2);
        for (uint16_t i = 0; i < count; ++i) {
            const unsigned char *s = image + pe + 24 + optional + 40u * i;
            uint32_t va, raw_size, raw;
            memcpy(&va, s + 12, 4);
            memcpy(&raw_size, s + 16, 4);
            memcpy(&raw, s + 20, 4);
            if (0x10AC500u >= va && 0x10AC500u < va + raw_size) at = raw + 0x10AC500u - va;
        }
    }
    CHECK(at && !memcmp(image + at, send_expected, sizeof(send_expected)));
    for (size_t i = 0; i + sizeof(send_expected) <= n; ++i)
        if (image[i] == send_expected[0] && !memcmp(image + i, send_expected, sizeof(send_expected))) ++matches;
    CHECK(matches == 1);
}

int main(int argc, char **argv) {
    sending();
    routes();
    leaving();
    relaying();
    showing();
    shapes();
    refusals();
    hiding();
    nets();
    sites();
    bytes(argc > 1 ? argv[1] : NULL);
    printf("PASS combat_phase_hover_runtime (%d checks): a phase member's pending square leaves as 0x7E41 (guest) or 0x7E42 (host) "
           "instead of the base event, an ended member's, the ally stage's and one no message can carry go nowhere, a "
           "non-member's and one that can't be disposed of stay the base event; a hide reaches the fight its owner's selection "
           "left; the host relays an acting guest's square to the other guest, records it only once it went out, and refuses an "
           "ended, forged, unassigned, older or malformed one; each peer shows a copy per owner from the prefab's remote-look "
           "parts in its owner's colour (renderers at the first show and a colour change, decals at each show; 5x5 with the "
           "multilayer square, made under an inactive copy; 3x3 and 3x5 with the look last shown; never a part with a "
           "CombatMovementIndicator), "
           "moves and hides it, and hides it when its owner stops acting, at the ally stage, the phase's end, the fight's "
           "cleanup (which also clears its records and logs its counts) and once its lease in game time runs out; "
           "the counts; a scene change and an outside destroy replace copies; the heartbeat and an owner away from its fight; the clock; the site and "
           "its bytes in GameAssembly.dll\n", checks);
    return 0;
}
