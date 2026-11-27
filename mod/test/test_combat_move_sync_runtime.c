/* combat_move_sync's real hooks, handlers and apply on fake Unity objects: party characters (Pcs, the Kodiak as a Car)
 * and a character that isn't a Pc, their NetworkAI, AIBehaviour and action lists, path actions, the party input's RPC
 * readers, fights with their grids, squares with positions, navmesh agents, the InputManager's selection, the
 * CursorManager and the CombatAStar singleton, the phase as a stand-in for combat_phase's view, the session and
 * net_echo observers, and a fake network that records the broadcast and plays the host's frames to the guest's handler.
 * The game's methods are recorded calls with their arguments, in order. Never runs game code. The first argument is
 * GameAssembly.dll, for the hooks' bytes. */
#include <windows.h>
static ULONGLONG fake_now = 100000;
#define GetTickCount64() (fake_now)
#include "../src/features/combat_move_sync.c"
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>

static const char *scenario;
static int checks, failures;
#define CHECK(expr)                                                                                                       \
    do {                                                                                                                  \
        ++checks;                                                                                                         \
        if (!(expr)) {                                                                                                    \
            printf("FAIL combat_move_sync_runtime %s: %s (line %d)\n", scenario, #expr, __LINE__);                        \
            ++failures;                                                                                                   \
        }                                                                                                                 \
    } while (0)

/* ---- fake objects ---- */
typedef enum {
    K_NONE, K_MOB, K_NETAI, K_ACTION, K_AIB, K_ROGUE_AI, K_LIST, K_ZONE, K_ASTAR, K_GRID, K_AGENT, K_NODE, K_INPUT, K_CURSOR, K_BOX, K_READER,
    K_BUFFER, K_BYTES, K_PARTY_INPUT, K_EVENT
} kind;
typedef struct fobj {
    unsigned char raw[0x400];
    kind kind;
    bool pc, car, rogue, broken, ambush, reload;
    uint32_t net;
    float pos[3]; /* a node's position, a mob's transform */
} fobj;
static fobj pool[160];
static int used;
static uint32_t taken_at_remove; /* wl3_move_sync_ap_taken for the mob whose Pc.RemoveActionPoints ran, as it ran */
static fobj *obj(kind k) {
    fobj *o;
    if (used >= (int)(sizeof(pool) / sizeof(pool[0]))) {
        puts("FAIL combat_move_sync_runtime: fake object pool exhausted");
        exit(1);
    }
    o = &pool[used++];
    memset(o, 0, sizeof(*o));
    o->kind = k;
    return o;
}
static bool is_pool(const void *p) { return (const fobj *)p >= pool && (const fobj *)p < pool + sizeof(pool) / sizeof(pool[0]); }
static fobj boxes[16];
static int box_next;
static fobj *box(const void *value, size_t size) {
    fobj *b = &boxes[box_next++ % 16];
    memset(b, 0, sizeof(*b));
    b->kind = K_BOX;
    memcpy(b->raw, value, size);
    return b;
}

/* ---- the world ---- */
typedef struct {
    fobj *mob, *ai, *aib, *list, *agent, *square;
} character_fake;
static fobj *zone_obj, *zone_b, *astar, *grid, *input_manager, *cursor, *party_input, *rogue_ai;
static character_fake host_pc, a_pc, car_pc, npc;
static bool feature_on, transport_on, phase_on, phase_b_on, debug_on;
static int local, broadcast_result;
static uint32_t phase_net_id;
static wl3_phase phase, phase_b;
static wl3_pos_sync_warp_observer observer;
static wl3_net_echo_observer echo_observer;
static void (*session_observer)(void);
static wl3_netmsg_handler handler;
static unsigned handler_flags;
static uint16_t handler_type;
static int sender = 0, node_reads;
static bool method_moved;

static void character_make(character_fake *c, uint32_t net, int faction, bool pc, bool car) {
    c->mob = obj(K_MOB);
    c->mob->pc = pc;
    c->mob->car = car;
    c->mob->net = net;
    c->ai = obj(K_NETAI);
    c->aib = obj(K_AIB);
    c->list = obj(K_LIST);
    c->agent = obj(K_AGENT);
    c->square = obj(K_NODE);
    F(void *, c->ai, NETAI_MOB) = c->mob;
    F(void *, c->aib, AIB_MOB) = c->mob;
    F(void *, c->aib, AIB_ACTIONS) = c->list;
    F(void *, c->mob, MOB_AGENT) = c->agent;
    F(void *, c->mob, MOB_SQUARE) = c->square;
    F(int, c->mob, MOB_SQUARE_SHAPE) = car ? 2 : 0;
    F(int, c->mob, MOB_FACTION) = faction;
    F(int, c->mob, MOB_AP) = 8;
    F(int, c->mob, MOB_ACTION_STATE) = IDLE_STATE;
    F(bool, c->mob, MOB_IN_COMBAT) = true;
    F(void *, c->mob, MOB_ZONE) = zone_obj;
}
static fobj *square_of(const character_fake *c) { return (fobj *)F(void *, c->mob, MOB_SQUARE); }
static void at(character_fake *c, float x, float y, float z) {
    fobj *s = square_of(c);
    s->pos[0] = c->mob->pos[0] = x;
    s->pos[1] = c->mob->pos[1] = y;
    s->pos[2] = c->mob->pos[2] = z;
}
/* The copy's action list holding actions other than an ambush or a reload. */
static void busy_list(character_fake *c, int actions) {
    fobj *items = actions > 0 ? obj(K_BYTES) : NULL;
    if (items) {
        fobj *a = obj(K_ACTION);
        F(void *, a, ACTION_MOB) = c->mob;
        F(size_t, items, ARRAY_LENGTH) = 4;
        for (int i = 0; i < actions && i < 4; ++i) F(void *, items, ARRAY_DATA + (size_t)i * sizeof(void *)) = a;
    }
    F(void *, c->list, LIST_ITEMS) = items;
    F(int, c->list, LIST_SIZE) = actions;
}
/* The copy's action list holding one action: an ambush that has activated or not, or another action. */
static fobj *listed(character_fake *c, bool ambush, bool active) {
    fobj *a = obj(K_ACTION), *items = obj(K_BYTES);
    a->ambush = ambush;
    F(void *, a, ACTION_MOB) = c->mob;
    F(bool, a, ACTION_ACTIVE) = active;
    F(size_t, items, ARRAY_LENGTH) = 4;
    F(void *, items, ARRAY_DATA) = a;
    F(void *, c->list, LIST_ITEMS) = items;
    F(int, c->list, LIST_SIZE) = 1;
    return a;
}
static void reload_listed(character_fake *c) { listed(c, false, true)->reload = true; }
static fobj *path_action(character_fake *c) {
    fobj *a = obj(K_ACTION);
    F(void *, a, ACTION_MOB) = c->mob;
    return a;
}
/* An RPC's reader at the invoker's entry: three bytes already read, then skip bytes (a bool) and the packed net id. */
static fobj *reader_for(uint32_t net, size_t skip) {
    fobj *reader = obj(K_READER), *buffer = obj(K_BUFFER), *bytes = obj(K_BYTES);
    unsigned char *data = bytes->raw + ARRAY_DATA;
    size_t n = 3;
    data[0] = data[1] = data[2] = 0x7F;
    while (skip--) data[n++] = 1;
    if (net <= 240) data[n++] = (unsigned char)net;
    else {
        data[n++] = (unsigned char)((net - 240) / 256 + 241);
        data[n++] = (unsigned char)((net - 240) % 256);
    }
    data[n++] = 0x55; /* the rest of the arguments */
    F(void *, reader, READER_BUFFER) = buffer;
    F(void *, buffer, BUFFER_BYTES) = bytes;
    F(uint32_t, buffer, BUFFER_POS) = 3;
    F(size_t, bytes, ARRAY_LENGTH) = n;
    return reader;
}

/* ---- recorded calls ---- */
enum {
    FM_NETID = 1, FM_TRANSFORM, FM_POSITION, FM_NODE, FM_WARP, FM_SQUARE, FM_COVER, FM_DRIFT, FM_MOVED, FM_REMOVE, FM_ADD, FM_REFRESH, FM_RANGE, FM_FIND,
    FM_ACTIVE, FM_EXITED, FM_ENTERED, FM_FRAME, FM_EVENT, FM_PUBLISH, FM_NAMED = 32
};
static const MethodInfo *fm(int id) { return (const MethodInfo *)(uintptr_t)(0x10000 + id); }
static int fm_id(const MethodInfo *m) { return (int)((uintptr_t)m - 0x10000); }
typedef struct {
    int id;
    void *object, *a0, *a1;
    float v[3];
    int i0;
    bool b0, b1;
} call;
static call calls[64];
static int ncalls, throw_at, ap_max;
static int calls_of(int id) {
    int n = 0;
    for (int i = 0; i < ncalls; ++i) n += calls[i].id == id;
    return n;
}
static const call *call_of(int id) {
    for (int i = 0; i < ncalls; ++i)
        if (calls[i].id == id) return &calls[i];
    return NULL;
}
static bool in_order(const int *ids, int n) {
    int at_ = 0;
    for (int i = 0; i < ncalls && at_ < n; ++i)
        if (calls[i].id == ids[at_]) ++at_;
    return at_ == n;
}

/* ---- originals ---- */
static int original_calls;
static uint32_t count_in_body;
static void *original_object, *original_reader;
static bool path_result;
static bool path_original_stub(void *action, const MethodInfo *m) {
    (void)m;
    ++original_calls;
    original_object = action;
    return path_result;
}
static void ai_original_stub(void *aib, const MethodInfo *m) {
    (void)m;
    ++original_calls;
    original_object = aib;
}
static void invoker_original_stub(void *object, void *reader, const MethodInfo *m) {
    const character *c = find(21, false);
    (void)m;
    ++original_calls;
    count_in_body = c ? c->r.count : 0;
    original_object = object;
    original_reader = reader;
}
static void bind_originals(void) {
    void *p = (void *)path_original_stub, *a = (void *)ai_original_stub, *inv = (void *)invoker_original_stub;
    memcpy(sync_hooks[0].original_storage, &p, sizeof(p));
    memcpy(sync_hooks[1].original_storage, &p, sizeof(p));
    memcpy(sync_hooks[2].original_storage, &a, sizeof(a));
    for (size_t i = 3; i < WL3_COUNT(sync_hooks); ++i) memcpy(sync_hooks[i].original_storage, &inv, sizeof(inv));
}
typedef void (*invoker_fn)(void *, void *, const MethodInfo *);
static invoker_fn invoker_detour_of(size_t row) { return (invoker_fn)sync_hooks[3 + row].detour; }
static size_t row_named(const char *rpc) {
    for (size_t i = 0; i < wl3_ms_counted_count; ++i)
        if (!strcmp(wl3_ms_counted[i].rpc, rpc)) return i;
    printf("FAIL combat_move_sync_runtime: no row %s\n", rpc);
    exit(1);
}
/* As each peer's UNET invoker runs it: through this feature's hook, or net_echo's observer for the rows it hooks. */
static void rpc(const char *name, character_fake *c) {
    size_t row = row_named(name);
    const wl3_ms_counted_rpc *r = &wl3_ms_counted[row];
    if (r->subject == WL3_MS_ON_ARGUMENT) {
        fobj *reader = reader_for(c->mob->net, r->skip);
        if (r->net_echo) {
            if (echo_observer) echo_observer(party_input, reader, !strcmp(r->rpc, "RpcMove") ? WL3_NET_ECHO_MOVE : WL3_NET_ECHO_CLEAR_AI);
        } else
            invoker_detour_of(row)(party_input, reader, NULL);
        return;
    }
    invoker_detour_of(row)(r->subject == WL3_MS_ON_NETWORK_AI ? (void *)c->ai : (void *)c->mob, (void *)0x5150, NULL);
}

/* ---- the framework, il2cpp, UI, phase and network stand-ins ---- */
int wl3_feature_active(const wl3_feature *f) { return (f == &combat_move_sync && feature_on) || (f == &combat_move_sync_3p && transport_on); }
static char log_text[131072];
static size_t log_used;
static void append_log(const char *fmt, va_list a) {
    char line[1024];
    vsnprintf(line, sizeof(line), fmt, a);
    if (log_used + strlen(line) + 2 < sizeof(log_text)) log_used += (size_t)snprintf(log_text + log_used, sizeof(log_text) - log_used, "%s\n", line);
}
void wl3_log(const char *fmt, ...) {
    va_list a;
    va_start(a, fmt);
    append_log(fmt, a);
    va_end(a);
}
void wl3_debug(const char *fmt, ...) {
    va_list a;
    if (!debug_on) return;
    va_start(a, fmt);
    append_log(fmt, a);
    va_end(a);
}
int wl3_debug_enabled(void) { return debug_on; }
static bool logged(const char *text) { return strstr(log_text, text) != NULL; }
static int logged_times(const char *text) {
    int n = 0;
    for (const char *p = log_text; (p = strstr(p, text)) != NULL; ++p) ++n;
    return n;
}
static void clear_log(void) {
    log_used = 0;
    log_text[0] = 0;
}
/* The guest per-fight lines in the log: their number, or -1 when one's received isn't the sum of its outcome fields. */
static int guest_lines_balance(void) {
    int lines = 0;
    if (strstr(log_text, "but the outcome fields sum to")) return -1;
    for (const char *p = log_text; (p = strstr(p, "combat_move_sync: fight ")) != NULL; ++p) {
        unsigned v[24], sum = 0;
        if (sscanf_s(p,
                   "combat_move_sync: fight %u phase %u: received %u, fired %u (own copy %u, turn end %u), AP only %u, agreed %u, not applied %u, stale %u, "
                   "rebased %u, rebased down %u; dropped for a newer command %u, turn %u, AP %u, state %u, grid %u, other %u, scripted warp %u, left "
                   "combat %u, timed out %u, switched off %u, replaced by a newer correction %u, still held %u;",
                   &v[0], &v[1], &v[2], &v[3], &v[4], &v[5], &v[6], &v[7], &v[8], &v[9], &v[10], &v[11], &v[12], &v[13], &v[14], &v[15], &v[16], &v[17],
                   &v[18], &v[19], &v[20], &v[21], &v[22], &v[23]) != 24)
            continue; /* a host line */
        ++lines;
        sum = v[3] + v[6] + v[7] + v[8] + v[9]; /* fired (own copy and turn end are part of it), AP only, agreed, not applied, stale */
        for (int i = 12; i < 24; ++i) sum += v[i]; /* every drop, the scripted warps, left, timed out, switched off, replaced, still held */
        if (sum != v[2]) return -1;
    }
    return lines;
}
int wl3_local_faction(void) { return local; }
static const char *const class_names[] = {"?", "Pc", "Mob", "Car", "InputManager", "NetworkBehaviour", "Component", "Transform", "CombatAStarNode",
                                          "MobNetworkNavMeshAgent", "CombatAStarZone", "CursorManager", "AIAction_Path", "AIAction_PathCar",
                                          "AIBehaviour_PcCombat", "NetworkAI", "ClientScene", "CombatAStar", "LocalPlayerPartyInput", "Other",
                                          "AIAction_Ambush", "AIBehaviour", "AIAction_Reload", "Time", "EventInfo_MobActionPointsChanged",
                                          "EventInfoBase"};
enum {
    C_PC = 1, C_MOB, C_CAR, C_INPUT, C_NB, C_COMPONENT, C_TRANSFORM, C_NODE, C_AGENT, C_ASTAR, C_CURSOR, C_PATH, C_PATH_CAR, C_PC_COMBAT, C_NETAI,
    C_SCENE, C_GRID, C_PARTY, C_OTHER, C_AMBUSH, C_AIB, C_RELOAD, C_TIME, C_AP_EVENT, C_EVENT_BASE, C_COUNT
};
static Il2CppClass *klass(int id) { return (Il2CppClass *)(uintptr_t)(0x20000 + id); }
static bool list_layout_ok = true;
int wl3_list_field_layout_ok(Il2CppClass *owner, const char *field) { return list_layout_ok && owner == klass(C_AIB) && !strcmp(field, "actions"); }
Il2CppClass *wl3_class(const char *ns, const char *name) {
    (void)ns;
    for (int i = 1; i < C_COUNT; ++i)
        if (!strcmp(class_names[i], name)) return klass(i);
    return NULL;
}
static uint32_t fake_netid(void *o, const MethodInfo *m) {
    (void)m;
    return o && is_pool(o) ? ((fobj *)o)->net : 0;
}
static int frame_count = 1000;
static int fake_frame(const MethodInfo *m) {
    (void)m;
    return frame_count;
}
void *wl3_method_pointer(const MethodInfo *m) { return fm_id(m) == FM_NETID ? (void *)fake_netid : fm_id(m) == FM_FRAME ? (void *)fake_frame : (void *)m; }
const MethodInfo *wl3_method(Il2CppClass *k, const char *name, int argc) {
    if (!strcmp(name, "PublishAndRelease")) return k == klass(C_EVENT_BASE) && argc == 0 ? fm(FM_PUBLISH) : NULL;
    (void)argc;
    if (!strcmp(name, "get_netId")) return fm(FM_NETID);
    if (!strcmp(name, "get_transform")) return fm(FM_TRANSFORM);
    if (!strcmp(name, "get_position")) return fm(FM_POSITION);
    return NULL;
}
static const struct {
    const char *name;
    DWORD rva;
    int id;
} bound[] = {{"get_position", 0xFCCBD0, FM_NODE},         {"Warp", 0x1039BF0, FM_WARP},          {"SetCurrentSquareToPosition", 0x82FD70, FM_SQUARE},
             {"AdjustToCover", 0x810FE0, FM_COVER},       {"ResetDrift", 0x82E5D0, FM_DRIFT},    {"HandleMobMoved", 0x1029C10, FM_MOVED},
             {"RemoveActionPoints", 0x7F9B40, FM_REMOVE}, {"AddActionPoints", 0x7E7AF0, FM_ADD}, {"Refresh", 0x92FA90, FM_REFRESH},
             {"ShowMovementRange", 0x7FD530, FM_RANGE},   {"FindLocalObject", 0x1D4D980, FM_FIND}, {"GetActiveAI", 0x81F350, FM_ACTIVE},
             {"CarExitedSquare", 0x1032420, FM_EXITED},   {"CarEnteredSquare", 0x10322B0, FM_ENTERED}, {"get_frameCount", 0x299A4F0, FM_FRAME},
             {"Create", 0xD5CD80, FM_EVENT}};
static int named_lookups;
const MethodInfo *wl3_ui_method_rva(Il2CppClass *k, const char *name, DWORD rva) {
    (void)k;
    for (size_t i = 0; i < sizeof(bound) / sizeof(bound[0]); ++i)
        if (!strcmp(bound[i].name, name)) return rva == bound[i].rva ? fm(bound[i].id) : NULL;
    if (!strcmp(name, "IsComplete") && (rva == 0xEB88B0 || rva == 0xEB6B90)) return fm(FM_NAMED);
    if (!strcmp(name, "AiUpdate") && rva == 0x1173F80) return fm(FM_NAMED);
    for (size_t i = 0; i < wl3_ms_counted_count; ++i) {
        char full[96];
        snprintf(full, sizeof(full), "InvokeRpc%s", wl3_ms_counted[i].rpc);
        if (!strcmp(full, name)) {
            ++named_lookups;
            return rva == wl3_ms_counted[i].rva && !(method_moved && i == 4) ? fm(FM_NAMED) : NULL;
        }
    }
    return NULL;
}
static Il2CppClass *fake_class_of(Il2CppObject *o) {
    const fobj *f = (const fobj *)o;
    if (!is_pool(o)) return NULL;
    if (f->kind == K_MOB) return klass(f->car ? C_CAR : f->pc ? C_PC : C_MOB);
    if (f->kind == K_AIB) return klass(C_PC_COMBAT);
    if (f->kind == K_ACTION && f->ambush) return klass(C_AMBUSH);
    if (f->kind == K_ACTION && f->reload) return klass(C_RELOAD);
    return klass(C_OTHER);
}
static Il2CppClass *fake_parent(Il2CppClass *k) { return k == klass(C_CAR) ? klass(C_PC) : k == klass(C_PC) ? klass(C_MOB) : NULL; }
static bool fake_assignable(Il2CppClass *k, Il2CppClass *of) {
    for (; of; of = fake_parent(of))
        if (of == k) return true;
    return false;
}
static int virtual_lookups;
static const MethodInfo *fake_virtual(Il2CppObject *o, const MethodInfo *m) {
    ++virtual_lookups;
    return o && is_pool(o) ? m : NULL;
}
FARPROC wl3_il2cpp_export(const char *name) {
    if (!strcmp(name, "il2cpp_object_get_class")) return (FARPROC)fake_class_of;
    if (!strcmp(name, "il2cpp_class_is_assignable_from")) return (FARPROC)fake_assignable;
    if (!strcmp(name, "il2cpp_object_get_virtual_method")) return (FARPROC)fake_virtual;
    return NULL;
}
static int instance_field;
FieldInfo *wl3_static_field(Il2CppClass *k, const char *name) { return k == klass(C_INPUT) && !strcmp(name, "instance") ? (FieldInfo *)&instance_field : NULL; }
int wl3_static_read(Il2CppClass *k, FieldInfo *field, void *out) {
    if (k != klass(C_INPUT) || field != (FieldInfo *)&instance_field) return 0;
    *(void **)out = input_manager;
    return 1;
}
void *wl3_ui_singleton(const char *ns, const char *type) {
    (void)ns;
    return !strcmp(type, "CursorManager") ? cursor : !strcmp(type, "CombatAStar") ? grid : NULL;
}
void *wl3_ui_unbox(void *o) { return o && ((fobj *)o)->kind == K_BOX ? ((fobj *)o)->raw : NULL; }
void *wl3_ui_component(void *game_object, const char *ns, const char *type) {
    (void)ns;
    return game_object && is_pool(game_object) && ((fobj *)game_object)->kind == K_MOB && !strcmp(type, "Mob") ? game_object : NULL;
}
static fobj *mob_with_net(uint32_t net) {
    for (int i = 0; i < used; ++i)
        if (pool[i].kind == K_MOB && pool[i].net == net) return &pool[i];
    return NULL;
}
int wl3_ui_invoke_checked(const MethodInfo *m, void *object, void **args, void **result) {
    int id = fm_id(m);
    call c;
    fobj *o = (fobj *)object;
    if (result) *result = NULL;
    if (id == FM_NODE || id == FM_POSITION) {
        node_reads += id == FM_NODE;
        if (!o || !is_pool(o) || o->broken) return 0;
        if (result) *result = box(o->pos, sizeof(o->pos));
        return 1;
    }
    if (id == FM_TRANSFORM) {
        if (result) *result = object; /* the mob stands for its own transform */
        return 1;
    }
    memset(&c, 0, sizeof(c));
    c.id = id;
    c.object = object;
    switch (id) {
    case FM_WARP:
    case FM_SQUARE: memcpy(c.v, args[0], sizeof(c.v)); break;
    case FM_COVER:
        c.b0 = *(bool *)args[0];
        c.b1 = *(bool *)args[1];
        break;
    case FM_DRIFT:
    case FM_REFRESH:
    case FM_RANGE: c.b0 = *(bool *)args[0]; break;
    case FM_MOVED:
        c.a0 = args[0];
        c.a1 = args[1];
        break;
    case FM_REMOVE:
    case FM_ADD:
        c.i0 = *(int *)args[0];
        c.b0 = *(bool *)args[1];
        break;
    case FM_FIND: c.i0 = (int)*(uint32_t *)args[0]; break;
    case FM_EVENT: c.a0 = args[0]; break;
    case FM_EXITED:
    case FM_ENTERED:
        c.a0 = args[0];
        c.i0 = *(int *)args[1];
        break;
    }
    if (ncalls < 64) calls[ncalls++] = c;
    if (throw_at == id) return 0;
    /* the game's effects the shell reads back */
    if (id == FM_FIND) {
        if (result) *result = mob_with_net(*(uint32_t *)args[0]);
        return 1;
    }
    if (id == FM_ACTIVE) {
        for (int i = 0; i < used; ++i)
            if (pool[i].kind == K_AIB && F(void *, &pool[i], AIB_MOB) == object && result) *result = o->rogue ? rogue_ai : &pool[i];
        return 1;
    }
    if (id == FM_WARP) {
        fobj *mob = NULL;
        for (int i = 0; i < used; ++i)
            if (pool[i].kind == K_MOB && F(void *, &pool[i], MOB_AGENT) == object) mob = &pool[i];
        if (mob) memcpy(mob->pos, c.v, sizeof(c.v));
    }
    if (id == FM_SQUARE) { /* Mob.SetCurrentSquareToPosition puts the mob on the node at its position */
        fobj *node = obj(K_NODE);
        memcpy(node->pos, c.v, sizeof(c.v));
        F(void *, o, MOB_SQUARE) = node;
    }
    if (id == FM_REMOVE) {
        F(int, o, MOB_AP) -= c.i0;
        taken_at_remove = wl3_move_sync_ap_taken(o->net);
    }
    if (id == FM_ADD) F(int, o, MOB_AP) = F(int, o, MOB_AP) + c.i0 < ap_max ? F(int, o, MOB_AP) + c.i0 : ap_max; /* Mob.AddActionPoints' cap */
    if (id == FM_EVENT && result) {
        fobj *event = obj(K_EVENT);
        event->net = ((fobj *)args[0])->net;
        *result = event;
    }
    return 1;
}
const wl3_phase *wl3_combat_phase_view(void *z, uint32_t *net_id) {
    const wl3_phase *p = phase_on && z == zone_obj ? &phase : phase_b_on && z == zone_b ? &phase_b : NULL;
    if (net_id) *net_id = p == &phase ? phase_net_id : p ? 7002u : 0u;
    return p;
}
void *wl3_combat_phase_zone(uint32_t net_id) { return phase_on && net_id == 7001 ? zone_obj : phase_b_on && net_id == 7002 ? zone_b : NULL; }
void wl3_pos_sync_set_warp_observer(wl3_pos_sync_warp_observer o) { observer = o; }
void wl3_net_echo_set_observer(wl3_net_echo_observer o) { echo_observer = o; }
bool wl3_players_observe_sessions(void (*o)(void)) {
    session_observer = o;
    return true;
}
int wl3_netmsg_register(uint16_t type, wl3_netmsg_handler h, unsigned flags) {
    handler_type = type;
    handler = h;
    handler_flags = flags;
    return 1;
}
static unsigned char sent[16][WL3_NETMSG_MAX_PAYLOAD];
static size_t sent_len[16];
static int nsent, npushes;
static wl3_ms_wire pushes[16];
int wl3_netmsg_broadcast_to_clients(uint16_t type, const void *payload, size_t len, void *except) {
    wl3_ms_wire w;
    (void)except;
    if (type != WL3_MS_MESSAGE || broadcast_result < 0) return -1;
    if (wl3_ms_decode(payload, len, &w) && w.kind == WL3_MS_KIND_AP) {
        if (npushes >= 16) return -1;
        pushes[npushes++] = w;
        return broadcast_result;
    }
    if (nsent >= 16) return -1;
    memcpy(sent[nsent], payload, len);
    sent_len[nsent++] = len;
    return broadcast_result;
}
int wl3_netmsg_sender_faction(void *connection) {
    (void)connection;
    return sender;
}

/* ---- scenario helpers ---- */
static void reset(const char *name, int faction) {
    scenario = name;
    used = 0;
    memset(characters, 0, sizeof(characters));
    memset(&book, 0, sizeof(book));
    memset(&host_rate, 0, sizeof(host_rate));
    memset(&guest_rate, 0, sizeof(guest_rate));
    memset(&wire_rate, 0, sizeof(wire_rate));
    memset(&stats_rate, 0, sizeof(stats_rate));
    memset(&push_rate, 0, sizeof(push_rate));
    memset(&push_rare_rate, 0, sizeof(push_rare_rate));
    last_sweep = 0;
    applying = true;
    zone_obj = obj(K_ZONE);
    zone_b = obj(K_ZONE);
    astar = obj(K_ASTAR);
    grid = obj(K_GRID);
    zone_obj->net = 7001;
    zone_b->net = 7002;
    F(void *, zone_obj, ZONE_ASTAR) = astar;
    F(void *, zone_b, ZONE_ASTAR) = astar;
    input_manager = obj(K_INPUT);
    cursor = obj(K_CURSOR);
    party_input = obj(K_PARTY_INPUT);
    rogue_ai = obj(K_ROGUE_AI);
    character_make(&host_pc, 11, 0, true, false);
    character_make(&a_pc, 21, 1, true, false);
    character_make(&car_pc, 41, 1, true, true);
    character_make(&npc, 61, 6, false, false);
    at(&host_pc, 1.0f, 0.0f, 1.0f);
    at(&a_pc, 2.0f, 0.0f, 2.0f);
    at(&car_pc, 3.0f, 0.0f, 3.0f);
    at(&npc, 4.0f, 0.0f, 4.0f);
    feature_on = transport_on = phase_on = true;
    phase_b_on = debug_on = false;
    memset(&phase, 0, sizeof(phase));
    phase.id = 12;
    memset(&phase_b, 0, sizeof(phase_b));
    phase_b.id = 3;
    phase_net_id = 7001;
    local = faction;
    sender = 0;
    broadcast_result = 2;
    ncalls = nsent = npushes = 0;
    list_layout_ok = true;
    throw_at = 0;
    ap_max = 99;
    frame_count = 1000;
    original_calls = 0;
    node_reads = virtual_lookups = 0;
    path_result = true;
    clear_log();
    fake_now = 100000;
}
static void ai_update(character_fake *c) { ai_update_detour(c->aib, NULL); }
static void path_end(character_fake *c) {
    path_result = true;
    if (c->mob->car) car_complete_detour(path_action(c), NULL);
    else path_complete_detour(path_action(c), NULL);
}
static wl3_ms_wire last_sent(void) {
    wl3_ms_wire w;
    memset(&w, 0, sizeof(w));
    if (nsent) (void)wl3_ms_decode(sent[nsent - 1], sent_len[nsent - 1], &w);
    return w;
}
static void deliver(const wl3_ms_wire *w) {
    unsigned char wire[WL3_MS_WIRE];
    CHECK(wl3_ms_encode(wire, w) == WL3_MS_WIRE);
    handler((void *)0x77, wire, sizeof(wire));
}
static wl3_ms_wire correction(uint32_t character_net, uint32_t count, float x, float z, int ap) {
    wl3_ms_wire w;
    memset(&w, 0, sizeof(w));
    w.kind = WL3_MS_KIND_CORRECTION;
    w.zone_id = 7001;
    w.phase = 12;
    w.character = character_net;
    w.count = count;
    w.pos[0] = x;
    w.pos[2] = z;
    w.ap = (int16_t)ap;
    return w;
}
static const character *record_of(uint32_t net) { return find(net, false); }
static size_t hooked_rows(void) {
    size_t n = 0;
    for (size_t i = 0; i < wl3_ms_counted_count; ++i) n += !wl3_ms_counted[i].net_echo;
    return n;
}

/* ---- scenarios ---- */
static void sites(const char *path) {
    reset("sites: the hooks' rows follow the counted table", 0);
    CHECK(WL3_COUNT(sync_hooks) == 3 + hooked_rows() && hooked_rows() == wl3_ms_counted_count - 2 && combat_move_sync.hooks == sync_hooks &&
          combat_move_sync.hook_count == WL3_COUNT(sync_hooks));
    CHECK(sync_hooks[0].site.rva == 0xEB88B0 && sync_hooks[1].site.rva == 0xEB6B90 && sync_hooks[2].site.rva == 0x1173F80);
    for (size_t i = 0; i < hooked_rows(); ++i) {
        char name[96];
        snprintf(name, sizeof(name), "combat_move_sync.%s.%s", wl3_ms_counted[i].klass, wl3_ms_counted[i].rpc);
        CHECK(!wl3_ms_counted[i].net_echo && sync_hooks[3 + i].site.rva == wl3_ms_counted[i].rva && !strcmp(sync_hooks[3 + i].site.name, name));
        CHECK(sync_hooks[3 + i].stolen >= 5 && sync_hooks[3 + i].stolen < sync_hooks[3 + i].site.length && !sync_hooks[3 + i].site.fixup_count);
    }
    scenario = "sites: the dependency chain combat_move_sync_3p -> combat_move_sync -> combat_phase, pos_sync; and net_echo";
    CHECK(WL3_COUNT(transport_deps) == 3 && !strcmp(transport_deps[0], "combat_move_sync") && !strcmp(transport_deps[1], "netmsg_core") &&
          !strcmp(transport_deps[2], "net_echo"));
    CHECK(WL3_COUNT(sync_deps) == 3 && !strcmp(sync_deps[0], "combat_phase") && !strcmp(sync_deps[2], "pos_sync"));
    CHECK(combat_move_sync.flags == 0 && combat_move_sync_3p.flags == WL3_REQUIRES_3P);
    scenario = "sites: each window matches GameAssembly.dll at its RVA, once in the executable sections";
    {
        FILE *f = path ? fopen(path, "rb") : NULL;
        static unsigned char image[0x6000000];
        size_t n = f ? fread(image, 1, sizeof(image), f) : 0;
        uint32_t pe;
        uint16_t count, optional;
        if (f) fclose(f);
        CHECK(n > 0x1000 && n < sizeof(image));
        if (n <= 0x1000) return;
        memcpy(&pe, image + 0x3c, 4);
        memcpy(&count, image + pe + 6, 2);
        memcpy(&optional, image + pe + 20, 2);
        for (size_t k = 0; k < WL3_COUNT(sync_hooks); ++k) {
            const wl3_site *s = &sync_hooks[k].site;
            unsigned matches = 0;
            size_t found = 0;
            for (uint16_t i = 0; i < count; ++i) {
                const unsigned char *sec = image + pe + 24 + optional + 40u * i;
                uint32_t va, vsize, raw_size, raw, flags;
                memcpy(&vsize, sec + 8, 4);
                memcpy(&va, sec + 12, 4);
                memcpy(&raw_size, sec + 16, 4);
                memcpy(&raw, sec + 20, 4);
                memcpy(&flags, sec + 36, 4);
                if (s->rva >= va && s->rva < va + raw_size) found = raw + s->rva - va;
                if (flags & 0x20000000u)
                    for (size_t p = raw; p + s->length <= raw + (raw_size < vsize ? raw_size : vsize); ++p)
                        if (image[p] == s->expected[0] && !memcmp(image + p, s->expected, s->length)) ++matches;
            }
            CHECK(found && !memcmp(image + found, s->expected, s->length) && matches == 1);
        }
    }
}
static void post(void) {
    reset("post: binds the game's methods, checks every hooked and observed name and registers the warp and session observers", 0);
    observer = NULL;
    session_observer = NULL;
    named_lookups = 0;
    CHECK(sync_post() == 1 && logged("combat_move_sync ready") && observer == scripted_warp && session_observer == session_changed &&
          named_lookups == (int)wl3_ms_counted_count);
    CHECK(warp_m == fm(FM_WARP) && remove_m == fm(FM_REMOVE) && add_m == fm(FM_ADD) && node_position_m == fm(FM_NODE) && find_m == fm(FM_FIND) &&
          active_m == fm(FM_ACTIVE) && exited_m == fm(FM_EXITED) && entered_m == fm(FM_ENTERED) && input_field != NULL && virtual_of != NULL);
    CHECK(frame_m == fm(FM_FRAME) && ap_event_m == fm(FM_EVENT) && publish_m == fm(FM_PUBLISH) && reload_class == klass(C_RELOAD));
    CHECK(!strcmp(wl3_ms_counted[echo_rows[WL3_NET_ECHO_MOVE]].rpc, "RpcMove") && !strcmp(wl3_ms_counted[echo_rows[WL3_NET_ECHO_CLEAR_AI]].rpc, "RpcClearAI"));
    scenario = "post: an invoker that moved leaves the feature off";
    method_moved = true;
    clear_log();
    CHECK(sync_post() == 0 && logged("post_init FAIL"));
    method_moved = false;
    CHECK(sync_post() == 1);
    scenario = "post: an unexpected AIBehaviour.actions layout leaves the feature off";
    list_layout_ok = false;
    clear_log();
    CHECK(sync_post() == 0 && logged("combat_move_sync post_init FAIL: AIBehaviour.actions layout unexpected"));
    list_layout_ok = true;
    CHECK(sync_post() == 1);
    scenario = "post: the transport registers 0x7E44, host to client, and the party input's observer";
    echo_observer = NULL;
    CHECK(transport_post() == 1 && handler_type == WL3_MS_MESSAGE && handler == receive && handler_flags == WL3_NETMSG_HOST_TO_CLIENT &&
          echo_observer == party_rpc);
}
static void off(void) {
    reset("off: with the transport off (MaxPlayers=2, a 2P install) every detour calls its original once with its own arguments", 0);
    transport_on = false;
    for (size_t i = 0; i < hooked_rows(); ++i) {
        original_calls = 0;
        invoker_detour_of(i)(host_pc.ai, (void *)0x5150, NULL);
        CHECK(original_calls == 1 && original_object == host_pc.ai && original_reader == (void *)0x5150);
    }
    rpc("RpcMove", &a_pc);
    rpc("RpcStop", &a_pc);
    original_calls = 0;
    path_end(&host_pc);
    ai_update(&host_pc);
    CHECK(original_calls == 2 && original_object == host_pc.aib);
    CHECK(find(11, false) == NULL && find(21, false) == NULL && nsent == 0 && ncalls == 0);
    scenario = "off: a guest ignores a correction";
    local = 1;
    {
        wl3_ms_wire w = correction(21, 0, 9.0f, 9.0f, 3);
        deliver(&w);
    }
    CHECK(find(21, false) == NULL && ncalls == 0);
    reset("off: no phase in the fight: counted, never armed or sent", 0);
    phase_on = false;
    rpc("RpcCommandPath", &a_pc);
    path_end(&a_pc);
    CHECK(record_of(21) && record_of(21)->r.count == 1 && !record_of(21)->r.pending.armed && !record_of(21)->r.walked_in_phase.set && !any_busy());
    rpc("RpcEndCombatTurn", &a_pc);
    ai_update(&a_pc);
    CHECK(nsent == 0 && !record_of(21)->r.pending.armed && virtual_lookups == 0);
}
static void host(void) {
    wl3_ms_wire w;
    unsigned dropped;
    reset("host: every counted RPC counts once for its party character, at the invoker, before the body", 0);
    for (size_t i = 0; i < wl3_ms_counted_count; ++i) {
        original_calls = 0;
        rpc(wl3_ms_counted[i].rpc, &a_pc);
        CHECK(record_of(21) && record_of(21)->r.count == (uint32_t)i + 1);
        if (!wl3_ms_counted[i].net_echo) CHECK(original_calls == 1 && count_in_body == (uint32_t)i + 1);
    }
    scenario = "host: a party input RPC's character is its GameObject argument, found by the net id after the bytes before it";
    ncalls = 0;
    rpc("RpcMove", &host_pc);
    CHECK(record_of(11) && record_of(11)->r.count == 1 && call_of(FM_FIND) && call_of(FM_FIND)->i0 == 11);
    {
        fobj *reader = reader_for(11, 0); /* no fromServer byte before the id: RpcMove reads the next byte, 85, no such character */
        echo_observer(party_input, reader, WL3_NET_ECHO_MOVE);
        CHECK(record_of(11)->r.count == 1 && find(85, false) == NULL);
        reader = reader_for(11, 1);
        F(size_t, F(void *, F(void *, reader, READER_BUFFER), BUFFER_BYTES), ARRAY_LENGTH) = 4; /* cut short */
        echo_observer(party_input, reader, WL3_NET_ECHO_MOVE);
        CHECK(record_of(11)->r.count == 1);
        reader = reader_for(11, 1);
        F(uint32_t, F(void *, reader, READER_BUFFER), BUFFER_POS) = 200; /* a position past the bytes */
        echo_observer(party_input, reader, WL3_NET_ECHO_MOVE);
        CHECK(record_of(11)->r.count == 1);
    }
    scenario = "host: a mob that isn't a Pc isn't counted; the Kodiak (a Car) is";
    rpc("RpcCommandPath", &npc);
    rpc("RpcWarp", &npc);
    rpc("RpcMove", &npc);
    rpc("RpcCommandPathCar", &car_pc);
    CHECK(find(61, false) == NULL && record_of(41) && record_of(41)->r.count == 1);

    reset("host: a path's end in a phase fight arms; the copy's first idle update sends its square, AP and count", 0);
    rpc("RpcCommandPath", &a_pc);
    CHECK(virtual_lookups == 1 && calls_of(FM_ACTIVE) == 1 && record_of(21)->r.ap_due.armed); /* the AP push's first arm asks for the AI */
    rpc("RpcCommandPath", &a_pc);
    CHECK(virtual_lookups == 1);
    busy_list(&a_pc, 1);
    path_end(&a_pc);
    CHECK(record_of(21)->r.pending.armed && record_of(21)->r.pending.count == 2 && logged("armed net=21 owner=1 (move) in fight 7001 at count 2"));
    CHECK(virtual_lookups == 2 && calls_of(FM_ACTIVE) == 2 && calls[ncalls - 1].id == FM_ACTIVE && calls[ncalls - 1].object == a_pc.mob);
    ai_update(&a_pc); /* the walk's next action still runs */
    CHECK(nsent == 0 && node_reads == 1); /* the square is read for the send only once the copy is idle */
    busy_list(&a_pc, 0);
    at(&a_pc, 5.25f, 1.5f, -3.0f);
    a_pc.mob->pos[0] = 99.0f; /* the square's node, not the transform */
    F(int, a_pc.mob, MOB_AP) = 6;
    fake_now += 400;
    ai_update(&a_pc);
    w = last_sent();
    CHECK(nsent == 1 && sent_len[0] == WL3_MS_WIRE && w.kind == WL3_MS_KIND_CORRECTION && w.zone_id == 7001 && w.phase == 12 && w.character == 21 &&
          w.count == 2);
    CHECK(w.pos[0] == 5.25f && w.pos[1] == 1.5f && w.pos[2] == -3.0f && w.ap == 6 && !record_of(21)->r.pending.armed && !any_busy());
    CHECK(logged("sent net=21 count 2") && logged("400 ms after its path ended, to 2 guests"));
    ai_update(&a_pc);
    CHECK(nsent == 1);
    scenario = "host: a path end that returns false arms nothing";
    path_result = false;
    path_complete_detour(path_action(&host_pc), NULL);
    CHECK(find(11, false) == NULL || !record_of(11)->r.pending.armed);

    reset("host: an RPC counted after the arm supersedes it", 0);
    rpc("RpcCommandMoveAndMeleeAttack", &a_pc);
    path_end(&a_pc);
    rpc("RpcAddActionPoints", &a_pc);
    ai_update(&a_pc);
    CHECK(nsent == 0 && !record_of(21)->r.pending.armed && logged("superseded"));
    scenario = "host: a downed copy, or one moved to another fight, drops it";
    path_end(&a_pc);
    F(unsigned char, a_pc.mob, MOB_STATE) = 1;
    ai_update(&a_pc);
    CHECK(nsent == 0 && !record_of(21)->r.pending.armed && logged("(down;"));
    F(unsigned char, a_pc.mob, MOB_STATE) = 0;
    path_end(&a_pc);
    F(void *, a_pc.mob, MOB_ZONE) = zone_b;
    ai_update(&a_pc);
    CHECK(nsent == 0 && !record_of(21)->r.pending.armed && logged("(left the fight;"));
    F(void *, a_pc.mob, MOB_ZONE) = zone_obj;
    scenario = "host: a square whose position can't be read sends nothing";
    path_end(&a_pc);
    square_of(&a_pc)->broken = true;
    ai_update(&a_pc);
    CHECK(nsent == 0 && !record_of(21)->r.pending.armed && logged("(no square;"));
    square_of(&a_pc)->broken = false;
    scenario = "host: the Kodiak's own IsComplete arms as a kodiak move";
    rpc("RpcCommandPathCar", &car_pc);
    path_end(&car_pc);
    CHECK(record_of(41)->r.pending.armed && record_of(41)->r.pending.klass == WL3_MS_CLASS_CAR && logged("(kodiak)"));
    scenario = "host: a scripted warp drops the armed correction";
    dropped = book.fight[0].host_dropped;
    observer(car_pc.mob);
    ai_update(&car_pc);
    CHECK(nsent == 0 && !record_of(41)->r.pending.armed && logged("the armed correction is dropped (scripted warp)") &&
          book.fight[0].host_dropped == dropped + 1);
    scenario = "host: an armed correction whose copy's AI stops updating ends at the pending bound";
    rpc("RpcCommandPath", &a_pc);
    path_end(&a_pc);
    busy_list(&a_pc, 1);
    fake_now += WL3_MS_PENDING_MS;
    ai_update(&host_pc); /* another character's update runs the sweep */
    CHECK(!record_of(21)->r.pending.armed && !any_busy() && logged("the armed correction is dropped (timeout)") && book.fight[0].host_dropped == dropped + 2);

    reset("host: a copy's fight's end drops its armed correction as superseded and writes the fight's counts", 0);
    rpc("RpcCommandPath", &a_pc);
    busy_list(&a_pc, 1);
    path_end(&a_pc);
    CHECK(record_of(21)->r.pending.armed);
    rpc("RpcEndCombat", &a_pc);
    CHECK(!record_of(21)->r.pending.armed && logged("superseded by the fight's end") && book.fight[0].zone_id == 0 &&
          logged("fight 7001 phase 12 on the host: path ends armed: move 1,") && logged("sent 0, superseded 1,"));
    busy_list(&a_pc, 0);

    reset("host: a companion under another AI (gone rogue) isn't armed, and is logged", 0);
    a_pc.mob->rogue = true;
    rpc("RpcCommandPath", &a_pc);
    path_end(&a_pc);
    CHECK(!record_of(21)->r.pending.armed && logged("net=21 owner=1 is under another AI") && book.fight[0].other_ai == 1);
    rpc("RpcEndCombatTurn", &a_pc); /* its walk no longer opens the turn-end window */
    CHECK(!record_of(21)->r.pending.armed && !record_of(21)->r.after_turn_end.set && !logged("(turn end, position only)"));
    scenario = "host: a failed broadcast is its own drop and line";
    a_pc.mob->rogue = false;
    path_end(&a_pc);
    broadcast_result = -1;
    ai_update(&a_pc);
    CHECK(nsent == 0 && logged("could not be sent") && !logged("sent net=21") && book.fight[0].send_failed == 1 && book.fight[0].sent == 0);
    broadcast_result = 2;
    scenario = "host: a correction the wire can't carry gets its own line";
    phase_net_id = 0; /* a phase view without a fight id */
    path_end(&a_pc);
    ai_update(&a_pc);
    CHECK(nsent == 0 && logged("could not be encoded (fight 0"));
    phase_net_id = 7001;

    reset("host: a turn's end after a walk in the phase arms a position-only correction, sent at the idle copy's update", 0);
    rpc("RpcCommandPath", &a_pc);
    CHECK(record_of(21)->r.walked_in_phase.set);
    path_end(&a_pc);
    ai_update(&a_pc);
    CHECK(nsent == 1 && last_sent().kind == WL3_MS_KIND_CORRECTION);
    rpc("RpcEndCombatTurn", &a_pc);
    CHECK(record_of(21)->r.pending.armed && record_of(21)->r.pending.position_only && logged("armed net=21 owner=1 (turn end, position only) in fight 7001 at count 2"));
    busy_list(&a_pc, 1); /* the end-of-turn Prepare's attack plays */
    rpc("RpcCommandAttack", &a_pc);
    ai_update(&a_pc);
    CHECK(nsent == 1);
    busy_list(&a_pc, 0);
    at(&a_pc, 6.0f, 0.0f, 6.0f);
    ai_update(&a_pc);
    w = last_sent();
    CHECK(nsent == 2 && w.kind == WL3_MS_KIND_POSITION && w.count == 3 && w.ap == 0 && w.pos[0] == 6.0f && logged("position only") &&
          logged("after the turn's end"));
    scenario = "host: an RPC that was in flight to the host's own client at the send re-arms it, until the next turn's start";
    rpc("RpcAddActionPoints", &a_pc);
    ai_update(&a_pc);
    CHECK(nsent == 3 && last_sent().kind == WL3_MS_KIND_POSITION && last_sent().count == 4);
    rpc("RpcStartCombatTurn", &a_pc);
    ai_update(&a_pc);
    CHECK(nsent == 4 && last_sent().count == 5); /* armed by the start's own count, then closed */
    rpc("RpcAddActionPoints", &a_pc);
    ai_update(&a_pc);
    CHECK(nsent == 4 && !record_of(21)->r.pending.armed);
    CHECK(logged_times("armed net=21 owner=1 (turn end, position only)") == 1 && logged_times("after the turn's end") == 1); /* re-arms at debug */
    scenario = "host: no turn-end correction for a character that didn't walk in the phase";
    rpc("RpcEndCombatTurn", &host_pc);
    ai_update(&host_pc);
    CHECK(nsent == 4 && !record_of(11)->r.pending.armed);
    scenario = "host: no turn-end correction for a downed copy, whose AI doesn't update";
    rpc("RpcCommandPath", &host_pc);
    F(unsigned char, host_pc.mob, MOB_STATE) = 1;
    rpc("RpcEndCombatTurn", &host_pc);
    CHECK(!record_of(11)->r.pending.armed && record_of(11)->r.after_turn_end.set);
    F(unsigned char, host_pc.mob, MOB_STATE) = 0;

    reset("host: a companion that goes rogue before its turn's end gets no turn-end correction", 0);
    rpc("RpcCommandPath", &a_pc);
    a_pc.mob->rogue = true;
    rpc("RpcEndCombatTurn", &a_pc);
    CHECK(!record_of(21)->r.pending.armed && !record_of(21)->r.after_turn_end.set && book.fight[0].other_ai == 1 && logged("net=21 owner=1 is under another AI"));
    rpc("RpcAddActionPoints", &a_pc);
    CHECK(!record_of(21)->r.pending.armed && book.fight[0].other_ai == 1);
    a_pc.mob->rogue = false;
}
static void host_counts(void) {
    reset("host: a path end's correction that the turn's end replaces for a companion gone rogue is counted as superseded", 0);
    rpc("RpcCommandPath", &a_pc);
    busy_list(&a_pc, 1);
    path_end(&a_pc);
    CHECK(record_of(21)->r.pending.armed && !record_of(21)->r.pending.position_only);
    a_pc.mob->rogue = true;
    rpc("RpcEndCombatTurn", &a_pc);
    CHECK(!record_of(21)->r.pending.armed && book.fight[0].superseded == 1 && book.fight[0].other_ai == 1 &&
          logged("superseded by the RPC after the turn's end") && logged("net=21 owner=1 is under another AI"));
    a_pc.mob->rogue = false;
    busy_list(&a_pc, 0);

    reset("host counts: a phase's line has its per-class arms and their ends, logged when the fight's next phase has an event", 0);
    rpc("RpcCommandPath", &host_pc); /* a move, sent */
    path_end(&host_pc);
    ai_update(&host_pc);
    rpc("RpcCommandMoveAndMeleeAttack", &a_pc); /* a melee walk, superseded */
    path_end(&a_pc);
    busy_list(&a_pc, 1);
    rpc("RpcAddActionPoints", &a_pc);
    ai_update(&a_pc);
    busy_list(&a_pc, 0);
    rpc("RpcCommandInteract", &host_pc); /* an interaction, dropped */
    path_end(&host_pc);
    F(unsigned char, host_pc.mob, MOB_STATE) = 1;
    ai_update(&host_pc);
    F(unsigned char, host_pc.mob, MOB_STATE) = 0;
    rpc("RpcCommandPathCar", &car_pc); /* the Kodiak, sent */
    path_end(&car_pc);
    ai_update(&car_pc);
    rpc("RpcCommandPath", &host_pc); /* a second move, whose correction the turn's end replaces */
    path_end(&host_pc);
    rpc("RpcEndCombatTurn", &host_pc);
    ai_update(&host_pc); /* the turn end's own, sent */
    CHECK(nsent == 3 && !logged("fight 7001 phase 12 on the host"));
    phase.id = 13;
    rpc("RpcCommandPath", &a_pc);
    path_end(&a_pc);
    CHECK(logged("combat_move_sync: fight 7001 phase 12 on the host: path ends armed: move 2, kodiak 1, melee walk 1, interaction 1; armed after a turn's "
                 "end 1; sent 3, superseded 2, dropped 1, send failed 0; not corrected under another AI 0; late events of an earlier phase 0"));
    CHECK(!logged("fight 7001 phase 12: received"));
}
static void guest(void) {
    wl3_ms_wire w;
    unsigned off;
    static const int sequence[] = {FM_WARP, FM_SQUARE, FM_COVER, FM_DRIFT, FM_MOVED, FM_REMOVE};
    reset("guest: a correction is held until its copy is idle, then applied in the game's order", 1);
    rpc("RpcCommandPath", &a_pc);
    busy_list(&a_pc, 1);
    w = correction(21, 1, 9.0f, -4.5f, 5);
    deliver(&w);
    CHECK(record_of(21)->r.held.held && ncalls == 0);
    ai_update(&a_pc);
    CHECK(ncalls == 0);
    busy_list(&a_pc, 0);
    fake_now += 250;
    ai_update(&a_pc);
    CHECK(in_order(sequence, 6) && ncalls == 6 && !record_of(21)->r.held.held);
    CHECK(call_of(FM_WARP)->object == a_pc.agent && call_of(FM_WARP)->v[0] == 9.0f && call_of(FM_WARP)->v[2] == -4.5f);
    CHECK(call_of(FM_SQUARE)->object == a_pc.mob && call_of(FM_SQUARE)->v[0] == 9.0f);
    CHECK(call_of(FM_COVER)->b0 && call_of(FM_COVER)->b1 && call_of(FM_DRIFT)->b0);
    CHECK(call_of(FM_MOVED)->object == astar && call_of(FM_MOVED)->a0 == a_pc.mob && call_of(FM_MOVED)->a1 == NULL);
    CHECK(call_of(FM_REMOVE)->object == a_pc.mob && call_of(FM_REMOVE)->i0 == 3 && F(int, a_pc.mob, MOB_AP) == 5);
    CHECK(calls_of(FM_REFRESH) == 0 && book.fight[0].fired == 1 && book.fight[0].own_fired == 1 && book.fight[0].longest_hold_ms == 250);
    CHECK(logged("applied net=21 count 1") && logged("held 250 ms (own copy)"));
    scenario = "guest: another player's copy isn't its own";
    rpc("RpcCommandPath", &host_pc);
    w = correction(11, 1, 7.0f, 7.0f, 8);
    deliver(&w);
    ai_update(&host_pc);
    CHECK(book.fight[0].fired == 2 && book.fight[0].own_fired == 1 && logged("applied net=11 count 1"));
    scenario = "guest: its own copy's path end is logged with its square only with debug logging on";
    node_reads = 0;
    path_end(&a_pc);
    CHECK(!record_of(21)->r.pending.armed && node_reads == 0 && !logged("ended its path here") && virtual_lookups == 0);
    debug_on = true;
    path_end(&a_pc);
    CHECK(node_reads == 1 && logged("net=21 ended its path here at (9.00,0.00,-4.50)"));
    debug_on = false;

    reset("guest: a lowering of the selected idle PC leaves the grid to Pc.RemoveActionPoints; a raise redraws it, without floating text", 1);
    F(void *, input_manager, INPUT_SELECTED_PC) = a_pc.mob;
    rpc("RpcCommandPath", &a_pc);
    w = correction(21, 1, 9.0f, 9.0f, 4);
    deliver(&w);
    ai_update(&a_pc);
    CHECK(calls_of(FM_WARP) == 1 && calls_of(FM_REMOVE) == 1 && calls_of(FM_REFRESH) == 0);
    ncalls = 0;
    rpc("RpcCommandPath", &a_pc);
    w = correction(21, 2, 1.0f, 9.0f, 10);
    deliver(&w);
    ai_update(&a_pc);
    CHECK(call_of(FM_ADD) && call_of(FM_ADD)->i0 == 6 && !call_of(FM_ADD)->b0 && F(int, a_pc.mob, MOB_AP) == 10);
    CHECK(calls_of(FM_REFRESH) == 1 && calls_of(FM_RANGE) == 1 && call_of(FM_REFRESH)->object == cursor && call_of(FM_RANGE)->object == a_pc.mob);
    scenario = "guest: a move at equal AP redraws once";
    ncalls = 0;
    rpc("RpcCommandPath", &a_pc);
    w = correction(21, 3, 4.0f, 4.0f, 10);
    deliver(&w);
    ai_update(&a_pc);
    CHECK(calls_of(FM_WARP) == 1 && calls_of(FM_REMOVE) + calls_of(FM_ADD) == 0 && calls_of(FM_REFRESH) == 1 && calls_of(FM_RANGE) == 1);
    scenario = "guest: an AP raise on the host's square redraws";
    ncalls = 0;
    rpc("RpcCommandPath", &a_pc);
    F(int, a_pc.mob, MOB_AP) = 7;
    w = correction(21, 4, 4.0f, 4.0f, 10);
    deliver(&w);
    ai_update(&a_pc);
    CHECK(calls_of(FM_WARP) == 0 && calls_of(FM_ADD) == 1 && calls_of(FM_REFRESH) == 1);
    scenario = "guest: at 0 AP nothing is drawn";
    ncalls = 0;
    rpc("RpcCommandPath", &a_pc);
    F(int, a_pc.mob, MOB_AP) = 0;
    w = correction(21, 5, 8.0f, 8.0f, 0);
    deliver(&w);
    ai_update(&a_pc);
    CHECK(calls_of(FM_WARP) == 1 && calls_of(FM_REFRESH) == 0 && calls_of(FM_RANGE) == 0);
    scenario = "guest: another peer's character, or one not idle in state 2, isn't redrawn";
    ncalls = 0;
    F(int, a_pc.mob, MOB_AP) = 8;
    rpc("RpcCommandPath", &host_pc);
    w = correction(11, 1, 7.0f, 7.0f, 8);
    deliver(&w);
    ai_update(&host_pc);
    CHECK(calls_of(FM_WARP) == 1 && calls_of(FM_REFRESH) == 0);
    ncalls = 0;
    F(int, a_pc.mob, MOB_ACTION_STATE) = 4;
    rpc("RpcCommandPath", &a_pc);
    w = correction(21, 6, 3.0f, 3.0f, 8);
    deliver(&w);
    ai_update(&a_pc);
    CHECK(calls_of(FM_WARP) == 1 && calls_of(FM_REFRESH) == 0);

    reset("guest: on the host's square only the AP is set; equal AP changes nothing", 1);
    rpc("RpcCommandAttack", &a_pc);
    w = correction(21, 1, 2.0f, 2.0f, 6);
    deliver(&w);
    ai_update(&a_pc);
    CHECK(ncalls == 1 && call_of(FM_REMOVE) && call_of(FM_REMOVE)->i0 == 2 && book.fight[0].ap_only == 1 && logged("AP only net=21"));
    ncalls = 0;
    rpc("RpcCommandPath", &a_pc);
    w = correction(21, 2, 2.0f, 2.0f, 6);
    deliver(&w);
    ai_update(&a_pc);
    CHECK(ncalls == 0 && book.fight[0].agreed == 1 && logged("agreed net=21"));
    scenario = "guest: a position-only correction moves the copy and leaves its AP";
    ncalls = 0;
    rpc("RpcEndCombatTurn", &a_pc);
    w = correction(21, 3, 9.0f, 9.0f, 0);
    w.kind = WL3_MS_KIND_POSITION;
    deliver(&w);
    ai_update(&a_pc);
    CHECK(calls_of(FM_WARP) == 1 && calls_of(FM_REMOVE) + calls_of(FM_ADD) == 0 && F(int, a_pc.mob, MOB_AP) == 6 && book.fight[0].turn_end_fired == 1 &&
          logged("(position only)"));
    scenario = "guest: an agreeing position-only correction logs only at debug";
    rpc("RpcAddActionPoints", &a_pc);
    w = correction(21, 4, 9.0f, 9.0f, 0);
    w.kind = WL3_MS_KIND_POSITION;
    deliver(&w);
    ai_update(&a_pc);
    CHECK(book.fight[0].agreed == 2 && !logged("agreed net=21 count 4"));

    reset("guest: a newer RPC reached the copy first: stale, never held", 1);
    rpc("RpcCommandPath", &a_pc);
    rpc("RpcCommandPath", &a_pc);
    w = correction(21, 1, 9.0f, 9.0f, 5);
    deliver(&w);
    CHECK(!record_of(21)->r.held.held && book.fight[0].stale == 1 && logged("stale correction at count 1 (here 2)"));
    scenario = "guest: a count below the message's (a rejoin) is rebased, then applied";
    w = correction(21, 5, 9.0f, 9.0f, 5);
    deliver(&w);
    ai_update(&a_pc);
    CHECK(record_of(21)->r.count == 5 && book.fight[0].rebased == 1 && calls_of(FM_WARP) == 1 && logged("rebased the count from 2 to 5"));
    scenario = "guest: a command counted during the hold drops it as a newer command, a Mob RPC with its own cause";
    ncalls = 0;
    busy_list(&a_pc, 1);
    w = correction(21, 5, 1.0f, 1.0f, 5);
    deliver(&w);
    rpc("RpcCommandReload", &a_pc);
    busy_list(&a_pc, 0);
    ai_update(&a_pc);
    CHECK(ncalls == 0 && book.fight[0].newer[WL3_MS_CAUSE_COMMAND] == 1 && logged("dropped (newer command"));
    w = correction(21, 6, 1.0f, 1.0f, 5);
    deliver(&w);
    rpc("RpcEndCombatTurn", &a_pc);
    ai_update(&a_pc);
    CHECK(ncalls == 0 && book.fight[0].newer[WL3_MS_CAUSE_TURN] == 1 && book.fight[0].newer[WL3_MS_CAUSE_COMMAND] == 1 &&
          logged("dropped (turn or fight start or end"));
    scenario = "guest: the party input's RpcMove, RpcStop and RpcClearAI drop it as newer commands";
    w = correction(21, 7, 1.0f, 1.0f, 5);
    deliver(&w);
    rpc("RpcMove", &a_pc);
    ai_update(&a_pc);
    w = correction(21, 8, 1.0f, 1.0f, 5);
    deliver(&w);
    rpc("RpcStop", &a_pc);
    ai_update(&a_pc);
    w = correction(21, 9, 1.0f, 1.0f, 5);
    deliver(&w);
    rpc("RpcClearAI", &a_pc);
    ai_update(&a_pc);
    CHECK(calls_of(FM_WARP) == 0 && book.fight[0].newer[WL3_MS_CAUSE_COMMAND] == 4 && record_of(21)->r.count == 10);
    scenario = "guest: the copy's fight's end drops the held correction there and measures it; the fight's counts are logged there";
    off = book.fight[0].left_off;
    w = correction(21, 10, 1.0f, 1.0f, 5);
    busy_list(&a_pc, 1);
    deliver(&w);
    rpc("RpcEndCombat", &a_pc); /* counted before its body, so the copy still stands in fight 7001; no combat update follows */
    CHECK(calls_of(FM_WARP) == 0 && !record_of(21)->r.held.held && logged("is dropped (left combat") &&
          logged("of its dropped correction (left combat)") && book.fight[0].zone_id == 0);
    {
        char line[160];
        snprintf(line, sizeof(line), "left combat 1, timed out 0, switched off 0, replaced by a newer correction 0, still held 0; left off %u;", off + 1);
        CHECK(logged(line) && guest_lines_balance() == 1);
    }
    scenario = "guest: the next fight's first update measures nothing of the last";
    F(void *, a_pc.mob, MOB_ZONE) = zone_b;
    busy_list(&a_pc, 0);
    clear_log();
    ai_update(&a_pc);
    CHECK(!logged("stands") && !record_of(21)->r.measure.armed && !record_of(21)->r.held.held);
    F(void *, a_pc.mob, MOB_ZONE) = zone_obj;
    scenario = "guest: a second correction for a held one replaces it, with a line";
    w = correction(21, 11, 1.0f, 1.0f, 5);
    busy_list(&a_pc, 1);
    deliver(&w);
    w.pos[0] = 2.0f;
    deliver(&w);
    CHECK(record_of(21)->r.held.held && record_of(21)->r.held.w.pos[0] == 2.0f && logged("the correction at count 11 replaces the one held at count 11"));
    busy_list(&a_pc, 0);
    scenario = "guest: a correction held past the bound is dropped, also by another character's update (the sweep)";
    w = correction(21, 11, 1.0f, 1.0f, 5);
    busy_list(&a_pc, 1);
    deliver(&w);
    fake_now += WL3_MS_HOLD_MS;
    ai_update(&host_pc);
    CHECK(!record_of(21)->r.held.held && book.fight[0].timeout == 1);
    scenario = "guest: the fight's counts wait for the last copy holding a correction at its end";
    w = correction(21, record_of(21)->r.count, 1.0f, 1.0f, 5);
    busy_list(&a_pc, 1);
    deliver(&w);
    rpc("RpcCommandPath", &host_pc);
    w = correction(11, record_of(11)->r.count, 2.0f, 2.0f, 5);
    busy_list(&host_pc, 1);
    deliver(&w);
    rpc("RpcEndCombat", &a_pc);
    CHECK(!record_of(21)->r.held.held && record_of(11)->r.held.held && book.fight[0].zone_id == 7001 && book.fight[0].left == 1);
    rpc("RpcEndCombat", &host_pc);
    CHECK(!record_of(11)->r.held.held && book.fight[0].zone_id == 0 && logged("left combat 2, timed out 1, switched off 0, replaced by a newer correction 2, still held 0;"));
    CHECK(guest_lines_balance() == 1);
    busy_list(&a_pc, 0);
    busy_list(&host_pc, 0);

    reset("guest: only the host's frames count, and only well-formed ones", 1);
    w = correction(21, 0, 1.0f, 1.0f, 5);
    sender = 1;
    deliver(&w);
    CHECK(find(21, false) == NULL && logged("malformed or misrouted"));
    sender = 0;
    {
        unsigned char bad[WL3_MS_WIRE];
        CHECK(wl3_ms_encode(bad, &w) == WL3_MS_WIRE);
        bad[34] = 1;
        handler((void *)0x77, bad, sizeof(bad));
        handler((void *)0x77, bad, sizeof(bad) - 1);
        CHECK(find(21, false) == NULL);
    }
    scenario = "guest: the host never applies a correction";
    local = 0;
    deliver(&w);
    CHECK(find(21, false) == NULL);

    reset("guest: a scripted warp drops the held correction, and one that arrives before the next counted RPC", 1);
    rpc("RpcCommandPath", &a_pc);
    busy_list(&a_pc, 1);
    w = correction(21, 1, 9.0f, 9.0f, 5);
    deliver(&w);
    observer(a_pc.mob);
    busy_list(&a_pc, 0);
    ai_update(&a_pc);
    CHECK(ncalls == 0 && logged("is dropped (scripted warp)") && book.fight[0].warped == 1);
    deliver(&w);
    ai_update(&a_pc);
    CHECK(ncalls == 0 && !record_of(21)->r.held.held && logged("scripted warp since the last counted RPC") && book.fight[0].warped == 2);
    rpc("RpcCommandPath", &a_pc);
    w = correction(21, 2, 9.0f, 9.0f, 5);
    deliver(&w);
    ai_update(&a_pc);
    CHECK(calls_of(FM_WARP) == 1);
    scenario = "guest: the observer ignores a mob that isn't a Pc";
    observer(npc.mob);
    CHECK(find(61, false) == NULL);
}
static void guest_apply_steps(void) {
    wl3_ms_wire w;
    reset("apply: a step after the warp that throws still resets the drift check and tells the grid; the AP is left", 1);
    rpc("RpcCommandPath", &a_pc);
    w = correction(21, 1, 9.0f, 9.0f, 2);
    throw_at = FM_SQUARE;
    deliver(&w);
    ai_update(&a_pc);
    CHECK(calls_of(FM_WARP) == 1 && calls_of(FM_SQUARE) == 1 && calls_of(FM_COVER) == 1 && calls_of(FM_DRIFT) == 1 && calls_of(FM_MOVED) == 1 &&
          calls_of(FM_REMOVE) == 0 && F(int, a_pc.mob, MOB_AP) == 8);
    CHECK(logged("Mob.SetCurrentSquareToPosition failed") && logged("; Mob.SetCurrentSquareToPosition failed, so the AP was left") &&
          book.fight[0].fired == 1 && book.fight[0].apply_failed == 0 && record_of(21)->r.stick.on);
    scenario = "apply: a warp that throws stops the apply there";
    ncalls = 0;
    throw_at = FM_WARP;
    rpc("RpcCommandPath", &a_pc);
    w = correction(21, 2, 7.0f, 7.0f, 2);
    deliver(&w);
    ai_update(&a_pc);
    CHECK(calls_of(FM_WARP) == 1 && ncalls == 1 && F(int, a_pc.mob, MOB_AP) == 8 && book.fight[0].fired == 1 && book.fight[0].apply_failed == 1 &&
          logged("the correction at count 2 wasn't applied (MobNetworkNavMeshAgent.Warp failed)"));
    throw_at = 0;

    reset("apply: the Kodiak leaves its footprint on the old square's neighbours and takes it on the new one's", 1);
    {
        static const int car_sequence[] = {FM_EXITED, FM_WARP, FM_SQUARE, FM_ENTERED, FM_COVER, FM_DRIFT, FM_MOVED};
        fobj *old = square_of(&car_pc);
        rpc("RpcCommandPathCar", &car_pc);
        w = correction(41, 1, 12.0f, 12.0f, 8);
        deliver(&w);
        ai_update(&car_pc);
        CHECK(in_order(car_sequence, 7) && ncalls == 7);
        CHECK(call_of(FM_EXITED)->object == grid && call_of(FM_EXITED)->a0 == old && call_of(FM_EXITED)->i0 == 2);
        CHECK(call_of(FM_ENTERED)->object == grid && call_of(FM_ENTERED)->a0 == square_of(&car_pc) && square_of(&car_pc) != old &&
              call_of(FM_ENTERED)->i0 == 2 && square_of(&car_pc)->pos[0] == 12.0f);
    }
    scenario = "apply: a Kodiak warp that throws puts the footprint back on its square";
    {
        fobj *old = square_of(&car_pc);
        ncalls = 0;
        throw_at = FM_WARP;
        rpc("RpcCommandPathCar", &car_pc);
        w = correction(41, 2, 15.0f, 15.0f, 8);
        deliver(&w);
        ai_update(&car_pc);
        CHECK(ncalls == 3 && calls[0].id == FM_EXITED && calls[1].id == FM_WARP && calls[2].id == FM_ENTERED && calls[2].a0 == old);
        throw_at = 0;
    }
    scenario = "apply: a Kodiak whose CarExitedSquare throws isn't moved";
    {
        unsigned fired = book.fight[0].fired, failed = book.fight[0].apply_failed;
        ncalls = 0;
        throw_at = FM_EXITED;
        rpc("RpcCommandPathCar", &car_pc);
        w = correction(41, record_of(41)->r.count, 18.0f, 18.0f, 8);
        deliver(&w);
        ai_update(&car_pc);
        CHECK(ncalls == 1 && calls[0].id == FM_EXITED && calls_of(FM_WARP) + calls_of(FM_ENTERED) == 0 && book.fight[0].fired == fired &&
              book.fight[0].apply_failed == failed + 1 && logged("CombatAStar.CarExitedSquare failed") &&
              logged("wasn't applied (CombatAStar.CarExitedSquare failed)"));
        throw_at = 0;
    }
    scenario = "apply: a Kodiak with no current square isn't moved";
    {
        fobj *square = square_of(&car_pc);
        unsigned failed = book.fight[0].apply_failed;
        ncalls = 0;
        rpc("RpcCommandPathCar", &car_pc);
        F(void *, car_pc.mob, MOB_SQUARE) = NULL;
        w = correction(41, record_of(41)->r.count, 18.0f, 18.0f, 8);
        deliver(&w);
        ai_update(&car_pc);
        CHECK(ncalls == 0 && book.fight[0].apply_failed == failed + 1 && logged("wasn't applied (the Kodiak's CombatAStar or current square failed)"));
        F(void *, car_pc.mob, MOB_SQUARE) = square;
    }
    scenario = "apply: a Pc's copy has no footprint";
    ncalls = 0;
    rpc("RpcCommandPath", &a_pc);
    w = correction(21, 1, 6.0f, 6.0f, 8);
    deliver(&w);
    ai_update(&a_pc);
    CHECK(calls_of(FM_WARP) == 1 && calls_of(FM_EXITED) + calls_of(FM_ENTERED) == 0);

    reset("apply: with the switch off nothing is applied", 1);
    wl3_move_sync_set_applying(false);
    CHECK(!wl3_move_sync_applying());
    rpc("RpcCommandPath", &a_pc);
    w = correction(21, 1, 9.0f, 9.0f, 2);
    deliver(&w);
    ai_update(&a_pc);
    CHECK(ncalls == 0 && logged("(switched off;"));
    wl3_move_sync_set_applying(true);
    CHECK(wl3_move_sync_applying());
    {
        wl3_ms_info info;
        CHECK(wl3_move_sync_query(21, &info) && info.known && info.count == 1 && !info.held && !wl3_move_sync_query(99, &info));
    }
    scenario = "apply: when each of the last WL3_MS_RECENT counted RPCs ran";
    {
        uint64_t ms = 0, first = fake_now;
        CHECK(wl3_move_sync_ran_at(21, 1, &ms) && ms == first && !wl3_move_sync_ran_at(21, 2, &ms) && !wl3_move_sync_ran_at(99, 1, &ms));
        for (unsigned i = 0; i < WL3_MS_RECENT; ++i) {
            fake_now += 10;
            rpc("RpcCommandPath", &a_pc);
        }
        CHECK(wl3_move_sync_ran_at(21, 1u + WL3_MS_RECENT, &ms) && ms == fake_now && !wl3_move_sync_ran_at(21, 1, &ms));
    }
    scenario = "apply: the local-test placement is the apply's";
    ncalls = 0;
    {
        float to[3] = {3.0f, 0.0f, 4.0f};
        CHECK(wl3_move_sync_place(car_pc.mob, to) && calls_of(FM_EXITED) == 1 && calls_of(FM_WARP) == 1 && calls_of(FM_DRIFT) == 1 && calls_of(FM_ENTERED) == 1);
        throw_at = FM_WARP;
        CHECK(!wl3_move_sync_place(a_pc.mob, to));
        throw_at = 0;
    }
}
static void guest_checks(void) {
    wl3_ms_wire w;
    reset("stick: WL3_MS_STICK_MS after an apply, a copy off the corrected square with no counted RPC since is logged", 1);
    rpc("RpcCommandPath", &a_pc);
    w = correction(21, 1, 9.0f, 9.0f, 8);
    deliver(&w);
    ai_update(&a_pc);
    CHECK(record_of(21)->r.stick.on);
    square_of(&a_pc)->pos[0] = 12.0f;
    fake_now += WL3_MS_STICK_MS - 1;
    ai_update(&a_pc);
    CHECK(book.fight[0].unsticky == 0 && record_of(21)->r.stick.on);
    fake_now += 1;
    ai_update(&a_pc);
    {
        char line[160];
        snprintf(line, sizeof(line), "did not stick: 3.00 units off the corrected square %u ms after its apply", WL3_MS_STICK_MS);
        CHECK(book.fight[0].unsticky == 1 && logged(line) && !record_of(21)->r.stick.on && !any_busy());
    }
    scenario = "stick: a counted RPC after the apply clears the check";
    rpc("RpcCommandPath", &a_pc);
    w = correction(21, 2, 9.0f, 9.0f, 8);
    deliver(&w);
    ai_update(&a_pc);
    rpc("RpcCommandPath", &a_pc);
    square_of(&a_pc)->pos[0] = 12.0f;
    fake_now += WL3_MS_STICK_MS;
    ai_update(&a_pc);
    CHECK(book.fight[0].unsticky == 1 && book.fight[0].moved_again == 0);
    scenario = "stick: a LocalPlayerPartyInput.RpcMove after the apply (the drift check's walk-back) is logged as moved again";
    w = correction(21, 3, 9.0f, 9.0f, 8);
    deliver(&w);
    ai_update(&a_pc);
    rpc("RpcMove", &a_pc);
    square_of(&a_pc)->pos[0] = 10.0f;
    fake_now += WL3_MS_STICK_MS;
    ai_update(&a_pc);
    CHECK(book.fight[0].moved_again == 1 && book.fight[0].unsticky == 1 && logged("net=21 moved again") && logged("now 1.00 units off"));
    scenario = "stick: a scripted warp ends the check";
    rpc("RpcCommandPath", &a_pc);
    w = correction(21, 5, 9.0f, 9.0f, 8);
    deliver(&w);
    ai_update(&a_pc);
    CHECK(record_of(21)->r.stick.on);
    observer(a_pc.mob);
    square_of(&a_pc)->pos[0] = 12.0f;
    fake_now += WL3_MS_STICK_MS;
    ai_update(&a_pc);
    CHECK(book.fight[0].unsticky == 1 && book.fight[0].moved_again == 1 && !record_of(21)->r.stick.on);

    reset("left off: a correction dropped for a turn's end with its copy elsewhere is measured at its next idle update", 1);
    rpc("RpcCommandPath", &a_pc);
    busy_list(&a_pc, 1);
    w = correction(21, 1, 9.0f, 9.0f, 8);
    deliver(&w);
    rpc("RpcEndCombatTurn", &a_pc);
    ai_update(&a_pc);
    CHECK(logged("dropped (turn or fight start or end") && !logged("stands") && record_of(21)->r.measure.armed);
    busy_list(&a_pc, 0);
    ai_update(&a_pc);
    CHECK(book.fight[0].left_off == 1 && logged("net=21 stands 9.90 units off the host's square of its dropped correction (turn or fight start or end)") &&
          !record_of(21)->r.measure.armed);
    scenario = "left off: a copy on the host's square isn't counted; a drop for a newer command isn't measured";
    rpc("RpcCommandPath", &a_pc);
    w = correction(21, 3, 2.0f, 2.0f, 8);
    deliver(&w);
    rpc("RpcAddActionPoints", &a_pc);
    ai_update(&a_pc);
    CHECK(book.fight[0].left_off == 1 && book.fight[0].newer[WL3_MS_CAUSE_AP] == 1);
    w = correction(21, 4, 9.0f, 9.0f, 8);
    deliver(&w);
    rpc("RpcCommandPath", &a_pc);
    ai_update(&a_pc);
    CHECK(book.fight[0].left_off == 1 && !record_of(21)->r.measure.armed);
    scenario = "left off: a timed-out hold is measured when the copy next stands still";
    w = correction(21, 5, 9.0f, 9.0f, 8);
    busy_list(&a_pc, 1);
    deliver(&w);
    fake_now += WL3_MS_HOLD_MS;
    ai_update(&a_pc);
    CHECK(book.fight[0].timeout == 1 && book.fight[0].left_off == 1);
    busy_list(&a_pc, 0);
    ai_update(&a_pc);
    CHECK(book.fight[0].left_off == 2 && logged("(timeout)"));
    scenario = "left off: a timed-out hold whose copy stands still only in another fight isn't measured";
    w = correction(21, record_of(21)->r.count, 9.0f, 9.0f, 8);
    busy_list(&a_pc, 1);
    deliver(&w);
    fake_now += WL3_MS_HOLD_MS;
    ai_update(&a_pc);
    CHECK(book.fight[0].timeout == 2 && record_of(21)->r.measure.armed);
    F(void *, a_pc.mob, MOB_ZONE) = zone_b;
    busy_list(&a_pc, 0);
    ai_update(&a_pc);
    CHECK(book.fight[0].left_off == 2 && !record_of(21)->r.measure.armed);
    F(void *, a_pc.mob, MOB_ZONE) = zone_obj;
    scenario = "left off: a measurement armed earlier in the fight is taken at its end";
    {
        int measured;
        w = correction(21, record_of(21)->r.count, 9.0f, 9.0f, 8);
        busy_list(&a_pc, 1);
        deliver(&w);
        fake_now += WL3_MS_HOLD_MS;
        ai_update(&a_pc);
        CHECK(record_of(21)->r.measure.armed && !record_of(21)->r.held.held);
        measured = logged_times("of its dropped correction (timeout)");
        rpc("RpcEndCombat", &a_pc); /* the copy still walks: no combat update would measure it */
        CHECK(!record_of(21)->r.measure.armed && logged_times("of its dropped correction (timeout)") == measured + 1);
        busy_list(&a_pc, 0);
    }
}
static void sessions(void) {
    wl3_ms_wire w;
    reset("session: a guest whose count starts above the host's (an earlier session) drops every correction as stale", 1);
    for (int i = 0; i < 5; ++i) rpc("RpcCommandPath", &a_pc);
    w = correction(21, 2, 9.0f, 9.0f, 8);
    deliver(&w);
    ai_update(&a_pc);
    CHECK(calls_of(FM_WARP) == 0 && book.fight[0].stale == 1);
    scenario = "session: joining a host clears every count and the counts' lines are logged; its next correction rebases and applies";
    session_observer();
    CHECK(find(21, false) == NULL && logged("fight 7001 phase 12: received 1, fired 0") && book.fight[0].zone_id == 0);
    deliver(&w);
    ai_update(&a_pc);
    CHECK(calls_of(FM_WARP) == 1 && record_of(21)->r.count == 2 && logged("rebased the count from 0 to 2"));
    scenario = "session: a host starting clears its counts";
    local = 0;
    rpc("RpcCommandPath", &host_pc);
    CHECK(record_of(11)->r.count == 1);
    session_observer();
    CHECK(find(11, false) == NULL && find(21, false) == NULL);

    reset("session: a guest ahead from an earlier session rebases down at its move's correction, 3 s after the move's command", 1);
    for (int i = 0; i < 4; ++i) rpc("RpcCommandPath", &a_pc); /* an earlier session's count */
    fake_now += 60000;
    rpc("RpcCommandPath", &a_pc); /* the move: 5 here, 1 on the host */
    fake_now += 3000;
    w = correction(21, 1, 9.0f, 9.0f, 8);
    deliver(&w);
    CHECK(record_of(21)->r.held.held && record_of(21)->r.held.down && logged("held to rebase the count down from 5 (RPC 2 ran here 63000 ms ago)"));
    busy_list(&a_pc, 1);
    ai_update(&a_pc);
    CHECK(calls_of(FM_WARP) == 0 && record_of(21)->r.count == 5);
    busy_list(&a_pc, 0);
    ai_update(&a_pc);
    CHECK(calls_of(FM_WARP) == 1 && record_of(21)->r.count == 1 && book.fight[0].rebased_down == 1 && logged("rebased the count down from 5 to 1"));
    scenario = "session: a newer RPC still in flight to the host's own client keeps a correction stale";
    rpc("RpcCommandPath", &a_pc);
    rpc("RpcCommandReload", &a_pc);
    fake_now += 10;
    w = correction(21, 2, 9.0f, 9.0f, 8);
    deliver(&w);
    CHECK(!record_of(21)->r.held.held && book.fight[0].stale == 1);
    scenario = "session: a counted RPC during a rebase-down hold drops it, the count left";
    fake_now += 5000;
    w = correction(21, 1, 9.0f, 9.0f, 8); /* RPC 2 ran 5 s ago */
    deliver(&w);
    CHECK(record_of(21)->r.held.down);
    rpc("RpcCommandReload", &a_pc);
    ai_update(&a_pc);
    CHECK(!record_of(21)->r.held.held && record_of(21)->r.count == 4 && book.fight[0].rebased_down == 1);
    scenario = "session: the line limiters start afresh, after reporting what they suppressed";
    for (int i = 0; i < 40; ++i) (void)admit_line(&host_rate, "host");
    {
        char line[120];
        CHECK(host_rate.suppressed > 0);
        snprintf(line, sizeof(line), "%u host lines were dropped by the rate limit before the session changed", host_rate.suppressed);
        session_observer();
        CHECK(logged(line) && !logged("guest lines were dropped by the rate limit before"));
    }
    CHECK(!host_rate.primed && host_rate.written == 0 && host_rate.suppressed == 0 && !guest_rate.primed && !stats_rate.primed && !wire_rate.primed);
}
static void fight_counts(void) {
    wl3_ms_wire w;
    reset("counts: a guest's line has every cause by value, logged once the fight's next phase has an event", 1);
    F(int, host_pc.mob, MOB_FACTION) = 0;
    /* fired: own copy 1, another player's 1, at a turn end 1 */
    rpc("RpcCommandPath", &a_pc);
    w = correction(21, 1, 9.0f, 9.0f, 8);
    deliver(&w);
    ai_update(&a_pc);
    rpc("RpcCommandPath", &host_pc);
    w = correction(11, 1, 9.0f, 9.0f, 8);
    deliver(&w);
    ai_update(&host_pc);
    rpc("RpcEndCombatTurn", &host_pc);
    w = correction(11, 2, 1.0f, 1.0f, 0);
    w.kind = WL3_MS_KIND_POSITION;
    deliver(&w);
    ai_update(&host_pc);
    /* one drop per cause: command, turn, AP, state, grid */
    {
        static const char *const causes[] = {"RpcCommandReload", "RpcStartCombatTurn", "RpcAddActionPoints", "RpcSetState", "RpcMoveToGrid"};
        for (int i = 0; i < 5; ++i) {
            w = correction(21, record_of(21)->r.count, 2.0f, 2.0f, 8);
            deliver(&w);
            rpc(causes[i], &a_pc);
            ai_update(&a_pc);
        }
    }
    /* a scripted warp, held and at arrival */
    w = correction(21, record_of(21)->r.count, 2.0f, 2.0f, 8);
    deliver(&w);
    observer(a_pc.mob);
    deliver(&w);
    rpc("RpcCommandPath", &a_pc);
    /* stale, rebased, AP only, agreed, timed out */
    w = correction(21, record_of(21)->r.count - 1, 2.0f, 2.0f, 8);
    deliver(&w);
    w = correction(21, record_of(21)->r.count + 2, square_of(&a_pc)->pos[0], square_of(&a_pc)->pos[2], 5);
    deliver(&w);
    ai_update(&a_pc);
    w = correction(21, record_of(21)->r.count, square_of(&a_pc)->pos[0], square_of(&a_pc)->pos[2], 5);
    deliver(&w);
    ai_update(&a_pc);
    w = correction(21, record_of(21)->r.count, 2.0f, 2.0f, 5);
    deliver(&w);
    busy_list(&a_pc, 1);
    fake_now += 400;
    ai_update(&a_pc);
    fake_now += WL3_MS_HOLD_MS;
    ai_update(&a_pc);
    busy_list(&a_pc, 0);
    CHECK(!logged("fight 7001 phase 12: received"));
    w = correction(21, 999, 2.0f, 2.0f, 5);
    w.phase = 13;
    deliver(&w);
    CHECK(logged("combat_move_sync: fight 7001 phase 12: received 14, fired 3 (own copy 1, turn end 1), AP only 1, agreed 1, not applied 0, stale 1, "
                 "rebased 1, rebased down 0; dropped for a newer command 1, turn 1, AP 1, state 1, grid 1, other 0, scripted warp 2, left combat 0, timed "
                 "out 1, switched off 0, replaced by a newer correction 0, still held 0;"));
    CHECK(book.fight[0].phase == 13 && book.fight[0].received == 1);
    CHECK(guest_lines_balance() == 1);

    reset("counts: a correction switched off, one replaced by a newer one and one still held each have their field", 1);
    rpc("RpcCommandPath", &a_pc);
    wl3_move_sync_set_applying(false);
    w = correction(21, 1, 9.0f, 9.0f, 8);
    deliver(&w);
    ai_update(&a_pc); /* switched off */
    wl3_move_sync_set_applying(true);
    busy_list(&a_pc, 1);
    deliver(&w);
    w.pos[0] = 8.0f;
    deliver(&w); /* replaces the held one */
    busy_list(&a_pc, 0);
    ai_update(&a_pc); /* the newer one applies */
    busy_list(&a_pc, 1);
    w = correction(21, 1, 7.0f, 7.0f, 8);
    deliver(&w); /* held when the line is written */
    rpc("RpcCommandPath", &host_pc);
    w = correction(11, 1, 9.0f, 9.0f, 8);
    w.phase = 13;
    deliver(&w);
    CHECK(logged("combat_move_sync: fight 7001 phase 12: received 4, fired 1 (own copy 1, turn end 0), AP only 0, agreed 0, not applied 0, stale 0, "
                 "rebased 0, rebased down 0; dropped for a newer command 0, turn 0, AP 0, state 0, grid 0, other 0, scripted warp 0, left combat 0, timed "
                 "out 0, switched off 1, replaced by a newer correction 1, still held 1;"));
    CHECK(guest_lines_balance() == 1);
    busy_list(&a_pc, 0);
    ai_update(&a_pc); /* the held one's outcome lands in phase 13's counts as late */
    CHECK(book.fight[0].phase == 13 && book.fight[0].late == 1 && book.fight[0].fired == 0);

    reset("counts: an earlier phase's late event is counted in the fight's current line as late", 1);
    rpc("RpcCommandPath", &a_pc);
    busy_list(&a_pc, 1);
    w = correction(21, 1, 9.0f, 9.0f, 8);
    deliver(&w); /* held in phase 12 */
    rpc("RpcCommandPath", &host_pc);
    w = correction(11, 1, 9.0f, 9.0f, 8);
    w.phase = 13;
    deliver(&w); /* phase 13's first event writes phase 12's line */
    CHECK(logged_times("fight 7001 phase 12: received 1,") == 1 && book.fight[0].phase == 13 && guest_lines_balance() == 1);
    ai_update(&host_pc); /* applied in phase 13 */
    fake_now += WL3_MS_HOLD_MS;
    ai_update(&host_pc); /* the phase-12 hold times out */
    CHECK(book.fight[0].phase == 13 && book.fight[0].late == 1 && book.fight[0].timeout == 0 && logged_times("fight 7001 phase 12:") == 1);
    busy_list(&a_pc, 0);

    reset("counts: a correction replaced by one of the next phase counts in its own phase's line (still held there), late here", 1);
    rpc("RpcCommandPath", &a_pc);
    busy_list(&a_pc, 1);
    w = correction(21, 1, 9.0f, 9.0f, 8);
    deliver(&w);
    w.phase = 13;
    deliver(&w);
    CHECK(logged("fight 7001 phase 12: received 1,") && logged("replaced by a newer correction 0, still held 1;") && guest_lines_balance() == 1);
    CHECK(book.fight[0].phase == 13 && book.fight[0].received == 1 && book.fight[0].replaced == 0 && book.fight[0].late == 1);
    busy_list(&a_pc, 0);

    reset("counts: a correction held from an earlier phase isn't still held in a later phase's line", 1);
    rpc("RpcCommandPath", &a_pc);
    busy_list(&a_pc, 1);
    w = correction(21, 1, 9.0f, 9.0f, 8);
    deliver(&w); /* held in phase 12 */
    rpc("RpcCommandPath", &host_pc);
    w = correction(11, 1, 9.0f, 9.0f, 8);
    w.phase = 13;
    deliver(&w);
    ai_update(&host_pc);
    w = correction(11, record_of(11)->r.count, 9.0f, 9.0f, 8);
    w.phase = 14;
    deliver(&w); /* writes phase 13's line while phase 12's correction is held */
    CHECK(logged("fight 7001 phase 12: received 1,") && logged("fight 7001 phase 13: received 1, fired 1 ") && guest_lines_balance() == 2);
    busy_list(&a_pc, 0);

    reset("counts: a correction held in another fight's phase of the same number isn't still held in this fight's line", 1);
    phase_b_on = true;
    phase_b.id = 12;
    rpc("RpcCommandPath", &a_pc);
    busy_list(&a_pc, 1);
    w = correction(21, 1, 9.0f, 9.0f, 8);
    w.zone_id = 7002;
    deliver(&w); /* held in fight 7002, phase 12 */
    rpc("RpcCommandPath", &host_pc);
    w = correction(11, 1, 9.0f, 9.0f, 8);
    deliver(&w);
    ai_update(&host_pc);
    w = correction(11, record_of(11)->r.count, 9.0f, 9.0f, 8);
    w.phase = 13;
    deliver(&w); /* writes fight 7001's phase 12 line */
    CHECK(logged("fight 7001 phase 12: received 1, fired 1 ") && !logged("fight 7002") && guest_lines_balance() == 1);
    busy_list(&a_pc, 0);
    phase_b_on = false;

    reset("counts: a line whose outcome fields don't add up to received is followed by a line saying so", 1);
    rpc("RpcCommandPath", &a_pc);
    w = correction(21, 1, 9.0f, 9.0f, 8);
    deliver(&w);
    ai_update(&a_pc);
    ++book.fight[0].received;
    w = correction(21, record_of(21)->r.count, 9.0f, 9.0f, 8);
    w.phase = 13;
    deliver(&w);
    CHECK(logged("fight 7001 phase 12: received 2, but the outcome fields sum to 1") && guest_lines_balance() == -1);

    reset("counts: two fights at once keep their own counts; a quiet fight whose phase no longer runs is logged once", 1);
    phase_b_on = true;
    rpc("RpcCommandPath", &a_pc);
    w = correction(21, 1, 9.0f, 9.0f, 8);
    deliver(&w);
    ai_update(&a_pc);
    w = correction(11, 0, 1.0f, 1.0f, 8);
    w.zone_id = 7002;
    w.phase = 3;
    for (int i = 0; i < 3; ++i) {
        rpc("RpcCommandPath", &a_pc);
        deliver(&w); /* alternating with fight 7001's events */
        w.count = 0;
        {
            wl3_ms_wire v = correction(21, record_of(21)->r.count, 2.0f, 2.0f, 8);
            deliver(&v);
        }
    }
    CHECK(!logged("fight 7001 phase 12:") && !logged("fight 7002 phase 3:"));
    ai_update(&a_pc); /* both applied: the last events of each fight */
    ai_update(&host_pc);
    phase_b_on = false;
    fake_now += WL3_MS_PENDING_MS - 1000;
    ai_update(&a_pc);
    CHECK(!logged("fight 7002 phase 3:"));
    fake_now += 1000;
    ai_update(&a_pc);
    CHECK(logged_times("fight 7002 phase 3: received 3,") == 1 && !logged("fight 7001 phase 12:")); /* 7001's phase still runs */
    fake_now += 1000;
    ai_update(&a_pc);
    CHECK(logged_times("fight 7002 phase 3:") == 1);
    scenario = "counts: a fight whose phase moved on with no event here is logged once quiet";
    rpc("RpcCommandPath", &a_pc);
    w = correction(21, record_of(21)->r.count, 9.0f, 9.0f, 8);
    deliver(&w);
    ai_update(&a_pc);
    phase.id = 13;
    fake_now += WL3_MS_PENDING_MS + 1000;
    ai_update(&host_pc);
    CHECK(logged_times("fight 7001 phase 12: received 5,") == 1 && book.fight[0].zone_id == 0 && book.fight[1].zone_id == 0);
    CHECK(guest_lines_balance() == 2);
    phase.id = 12;
    scenario = "counts: the session's end logs what is open";
    rpc("RpcCommandPath", &a_pc);
    w = correction(21, record_of(21)->r.count, 9.0f, 9.0f, 8);
    deliver(&w);
    session_observer();
    CHECK(logged_times("fight 7001 phase 12: received 1,") == 1 && guest_lines_balance() == 3);
    scenario = "counts: the summary lines have their own limiter";
    clear_log();
    rpc("RpcCommandPath", &a_pc);
    w = correction(21, 3, 9.0f, 9.0f, 8);
    deliver(&w);
    for (int i = 0; i < 40; ++i) (void)admit_line(&stats_rate, "count");
    session_observer();
    CHECK(!logged("fight 7001 phase 12: received") && logged("rebased the count"));
}

static wl3_ms_wire ap_push(uint32_t character_net, uint32_t count, int ap) {
    wl3_ms_wire w = correction(character_net, count, 0.0f, 0.0f, ap);
    w.kind = WL3_MS_KIND_AP;
    return w;
}
static void ap_pushes_host(void) {
    reset("AP push, host: a counted RPC in a phase fight arms it; the copy's next settled update sends its AP with the count at the send", 0);
    debug_on = true;
    rpc("RpcCommandAttack", &a_pc);
    CHECK(record_of(21)->r.ap_due.armed && npushes == 0);
    busy_list(&a_pc, 1); /* the attack runs */
    ai_update(&a_pc);
    CHECK(npushes == 0);
    F(int, a_pc.mob, MOB_AP) = 1; /* charged at its IsComplete */
    busy_list(&a_pc, 0);
    rpc("RpcCommandLookAtPosition", &a_pc);
    fake_now += 300;
    ai_update(&a_pc);
    CHECK(npushes == 1 && pushes[0].character == 21 && pushes[0].count == 2 && pushes[0].ap == 1 && pushes[0].zone_id == 7001 && pushes[0].phase == 12);
    CHECK(nsent == 0 && !record_of(21)->r.ap_due.armed && !any_busy());
    CHECK(logged("combat_move_sync: AP push sent net=21 owner=1 rpc count 2 AP 1 in fight 7001, 300 ms after its last counted RPC, to 2 guests"));
    ai_update(&a_pc);
    CHECK(npushes == 1);
    scenario = "AP push, host: every party character's, the host's own and the Kodiak's included";
    rpc("RpcCommandSwapWeapons", &host_pc);
    rpc("RpcCommandCrouch", &car_pc);
    rpc("RpcCommandAttack", &npc);
    ai_update(&host_pc);
    ai_update(&car_pc);
    CHECK(npushes == 3 && pushes[1].character == 11 && pushes[1].ap == 8 && pushes[2].character == 41 && find(61, false) == NULL);
    scenario = "AP push, host: an activated ambush has paid, so it doesn't hold the push; an ambush not yet active or another action does";
    rpc("RpcCommandAmbush", &a_pc);
    listed(&a_pc, true, false);
    ai_update(&a_pc);
    CHECK(npushes == 3);
    listed(&a_pc, false, true);
    ai_update(&a_pc);
    CHECK(npushes == 3);
    listed(&a_pc, true, true);
    ai_update(&a_pc);
    CHECK(npushes == 4 && pushes[3].count == 3);
    busy_list(&a_pc, 0);
    scenario = "AP push, host: a copy at 0 AP is pushed at 0";
    F(int, a_pc.mob, MOB_AP) = 0;
    rpc("RpcCommandAttack", &a_pc);
    ai_update(&a_pc);
    CHECK(npushes == 5 && pushes[4].ap == 0);
    scenario = "AP push, host: the host's line counts the pushes";
    rpc("RpcEndCombat", &a_pc);
    rpc("RpcEndCombat", &host_pc);
    rpc("RpcEndCombat", &car_pc);
    CHECK(logged("combat_move_sync: fight 7001 phase 12 on the host:") && logged("AP pushes sent 5, dropped 0"));

    reset("AP push, host: the sent line is a debug line", 0);
    rpc("RpcCommandLookAtPosition", &a_pc);
    ai_update(&a_pc);
    CHECK(npushes == 1 && !logged("AP push sent"));

    reset("AP push, host: not armed outside a phase fight, by a fight's start or end, or under another AI", 0);
    phase_on = false;
    rpc("RpcCommandAttack", &a_pc);
    CHECK(!record_of(21)->r.ap_due.armed);
    phase_on = true;
    rpc("RpcStartCombat", &a_pc);
    CHECK(!record_of(21)->r.ap_due.armed);
    a_pc.mob->rogue = true;
    rpc("RpcCommandAttack", &a_pc);
    CHECK(!record_of(21)->r.ap_due.armed);
    a_pc.mob->rogue = false;
    F(unsigned char, a_pc.mob, MOB_STATE) = 1;
    rpc("RpcCommandAttack", &a_pc);
    CHECK(!record_of(21)->r.ap_due.armed && npushes == 0);
    F(unsigned char, a_pc.mob, MOB_STATE) = 0;
    local = 1;
    rpc("RpcCommandAttack", &a_pc);
    CHECK(!record_of(21)->r.ap_due.armed); /* a guest never sends */

    reset("AP push, host: dropped when the copy is downed, leaves the fight, its fight ends, or past its bound; a failed broadcast is logged", 0);
    rpc("RpcCommandAttack", &a_pc);
    busy_list(&a_pc, 1);
    F(unsigned char, a_pc.mob, MOB_STATE) = 1;
    ai_update(&a_pc);
    CHECK(npushes == 0 && !record_of(21)->r.ap_due.armed && logged("combat_move_sync: net=21: the AP push is dropped (down; rpc count 1"));
    F(unsigned char, a_pc.mob, MOB_STATE) = 0;
    rpc("RpcCommandAttack", &a_pc);
    F(void *, a_pc.mob, MOB_ZONE) = zone_b;
    ai_update(&a_pc);
    CHECK(logged("the AP push is dropped (left the fight; rpc count 2"));
    F(void *, a_pc.mob, MOB_ZONE) = zone_obj;
    rpc("RpcCommandAttack", &a_pc);
    rpc("RpcEndCombat", &a_pc);
    CHECK(!record_of(21)->r.ap_due.armed && npushes == 0);
    CHECK(logged("AP pushes sent 0, dropped 3"));
    rpc("RpcCommandAttack", &a_pc);
    fake_now += WL3_MS_PENDING_MS;
    last_sweep = fake_now; /* the copy's own update, before the sweep's bound */
    ai_update(&a_pc);
    {
        char line[96];
        snprintf(line, sizeof(line), "the AP push is dropped (timeout; rpc count 5, %u ms after its last counted RPC)", WL3_MS_PENDING_MS);
        CHECK(!record_of(21)->r.ap_due.armed && logged(line));
    }
    rpc("RpcCommandAttack", &host_pc); /* a copy whose AI stopped updating: the sweep's bound */
    busy_list(&host_pc, 1);
    fake_now += WL3_MS_PENDING_MS + SWEEP_MS;
    ai_update(&a_pc);
    CHECK(!record_of(11)->r.ap_due.armed && logged("combat_move_sync: net=11: the armed AP push is dropped (timeout)"));
    busy_list(&host_pc, 0);
    busy_list(&a_pc, 0);
    broadcast_result = -1;
    rpc("RpcCommandAttack", &a_pc);
    ai_update(&a_pc);
    CHECK(npushes == 0 && !record_of(21)->r.ap_due.armed && logged("combat_move_sync: net=21: the AP push at rpc count 6 could not be sent"));
    CHECK(book.fight[0].ap_dropped == 3 && book.fight[0].ap_sent == 0);
    scenario = "AP push, host: drops have their own limiter, so routine push lines can't use up their budget";
    broadcast_result = 2;
    for (unsigned i = 0; i < WL3_TURNLOG_BURST; ++i) (void)admit_line(&push_rate, "AP push");
    CHECK(!admit_line(&push_rate, "AP push"));
    rpc("RpcCommandAttack", &a_pc);
    F(unsigned char, a_pc.mob, MOB_STATE) = 1;
    ai_update(&a_pc);
    CHECK(logged("the AP push is dropped (down; rpc count 7"));
    F(unsigned char, a_pc.mob, MOB_STATE) = 0;

    reset("AP push, host: an RPC that isn't a command (the kill's Mob.RpcAddActionPoints, after the attack settled) arms another push", 0);
    rpc("RpcCommandAttack", &a_pc);
    F(int, a_pc.mob, MOB_AP) = 3;
    ai_update(&a_pc);
    CHECK(npushes == 1 && pushes[0].count == 1 && pushes[0].ap == 3);
    F(int, a_pc.mob, MOB_AP) = 6; /* the server's own copy got the grant before the host's client counted the RPC */
    rpc("RpcAddActionPoints", &a_pc);
    CHECK(record_of(21)->r.ap_due.armed);
    ai_update(&a_pc);
    CHECK(npushes == 2 && pushes[1].count == 2 && pushes[1].ap == 6);
    rpc("RpcSetState", &a_pc);
    ai_update(&a_pc);
    CHECK(npushes == 3 && pushes[2].count == 3);

    reset("AP push, host: a reload lists its action a frame after its RPC, so the push waits for it, then for its charge", 0);
    rpc("RpcCommandReload", &a_pc);
    ai_update(&a_pc); /* the RPC's own frame, the list still empty */
    rpc("RpcCommandLookAtPosition", &a_pc); /* another counted RPC before the add doesn't end the wait */
    ai_update(&a_pc);
    CHECK(npushes == 0 && record_of(21)->r.ap_due.armed && record_of(21)->r.late.on);
    ++frame_count;
    ai_update(&a_pc); /* the next frame's update, before the coroutine lists the reload */
    CHECK(npushes == 0 && record_of(21)->r.late.on);
    reload_listed(&a_pc);
    ++frame_count;
    ai_update(&a_pc);
    CHECK(npushes == 0 && !record_of(21)->r.late.on);
    busy_list(&a_pc, 0);
    F(int, a_pc.mob, MOB_AP) = 4; /* AIAction_Reload.IsComplete charged */
    ++frame_count;
    ai_update(&a_pc);
    CHECK(npushes == 1 && pushes[0].count == 2 && pushes[0].ap == 4);
    scenario = "AP push, host: a reload that lists nothing (a weapon that isn't ranged) holds it for WL3_MS_LATE_FRAMES settled frames";
    rpc("RpcCommandReload", &a_pc);
    for (uint32_t i = 0; i < WL3_MS_LATE_FRAMES; ++i) {
        ai_update(&a_pc);
        CHECK(npushes == 1);
        ++frame_count;
    }
    ai_update(&a_pc);
    CHECK(npushes == 2 && pushes[1].count == 3 && !record_of(21)->r.late.on && !any_busy());
    scenario = "AP push, host: a fight's end ends a reload's wait; a reload outside a fight starts none";
    rpc("RpcCommandReload", &a_pc);
    rpc("RpcEndCombat", &a_pc);
    CHECK(!record_of(21)->r.late.on);
    F(bool, host_pc.mob, MOB_IN_COMBAT) = false;
    rpc("RpcCommandReload", &host_pc);
    CHECK(!record_of(11)->r.late.on);
}
static void ap_pushes_guest(void) {
    wl3_ms_wire w;
    wl3_ms_info info;
    reset("AP push, guest: held until its copy is settled at the push's count, then set through Pc.RemoveActionPoints", 1);
    rpc("RpcCommandAttack", &a_pc);
    busy_list(&a_pc, 1);
    w = ap_push(21, 1, 2);
    deliver(&w);
    CHECK(record_of(21)->r.ap_held.held && wl3_move_sync_query(21, &info) && info.ap_held && info.ap_held_count == 1 && info.ap_held_ap == 2);
    ai_update(&a_pc);
    CHECK(ncalls == 0); /* its own attack hasn't charged yet */
    busy_list(&a_pc, 0);
    F(int, a_pc.mob, MOB_AP) = 5; /* this copy skipped the charge */
    fake_now += 120;
    ai_update(&a_pc);
    CHECK(ncalls == 1 && call_of(FM_REMOVE) && call_of(FM_REMOVE)->object == a_pc.mob && call_of(FM_REMOVE)->i0 == 3 && !call_of(FM_REMOVE)->b0);
    CHECK(F(int, a_pc.mob, MOB_AP) == 2 && !record_of(21)->r.ap_held.held && !any_busy() && book.fight[0].ap_applied == 1);
    CHECK(logged("combat_move_sync: AP push applied net=21 rpc count 1: AP 5 -> 2 (the host's 2), held 120 ms (own copy)"));
    scenario = "AP push, guest: a raise goes through Pc.AddActionPoints; an equal AP is agreed with no call";
    ncalls = 0;
    F(int, a_pc.mob, MOB_AP) = 0;
    w = ap_push(21, 1, 3);
    deliver(&w);
    ai_update(&a_pc);
    CHECK(call_of(FM_ADD) && call_of(FM_ADD)->i0 == 3 && F(int, a_pc.mob, MOB_AP) == 3);
    ncalls = 0;
    deliver(&w);
    ai_update(&a_pc);
    CHECK(ncalls == 0 && book.fight[0].ap_agreed == 1 && !record_of(21)->r.ap_held.held);
    scenario = "AP push, guest: a push to 0 lowers through Pc.RemoveActionPoints, the call whose 0 ends the turn (Auto End Turn)";
    ncalls = 0;
    w = ap_push(21, 1, 0);
    deliver(&w);
    ai_update(&a_pc);
    CHECK(ncalls == 1 && call_of(FM_REMOVE) && call_of(FM_REMOVE)->i0 == 3 && F(int, a_pc.mob, MOB_AP) == 0);
    scenario = "AP push, guest: another player's copy";
    rpc("RpcCommandAttack", &host_pc);
    F(int, host_pc.mob, MOB_AP) = 8;
    w = ap_push(11, 1, 6);
    deliver(&w);
    ai_update(&host_pc);
    CHECK(F(int, host_pc.mob, MOB_AP) == 6 && logged("AP push applied net=11 rpc count 1: AP 8 -> 6 (the host's 6), held 0 ms\n"));
    scenario = "AP push, guest: a raise past Stats.maxActionPoints (Mob.AddActionPoints' cap) writes the host's AP and publishes the change";
    ncalls = 0;
    ap_max = 6;
    F(int, host_pc.mob, MOB_AP) = 2;
    w = ap_push(11, 1, 9);
    deliver(&w);
    ai_update(&host_pc);
    CHECK(call_of(FM_ADD) && call_of(FM_ADD)->i0 == 7 && F(int, host_pc.mob, MOB_AP) == 9 && call_of(FM_EVENT) && call_of(FM_EVENT)->a0 == host_pc.mob);
    CHECK(call_of(FM_PUBLISH) && ((fobj *)call_of(FM_PUBLISH)->object)->kind == K_EVENT && ((fobj *)call_of(FM_PUBLISH)->object)->net == 11);
    CHECK(book.fight[0].ap_applied == 5 && logged("AP push applied net=11 rpc count 1: AP 2 -> 9 (the host's 9)"));
    scenario = "AP push, guest: a raise within the cap publishes nothing itself (Mob.AddActionPoints did)";
    ncalls = 0;
    F(int, host_pc.mob, MOB_AP) = 2;
    w = ap_push(11, 1, 5);
    deliver(&w);
    ai_update(&host_pc);
    CHECK(F(int, host_pc.mob, MOB_AP) == 5 && calls_of(FM_EVENT) == 0 && calls_of(FM_PUBLISH) == 0);
    scenario = "AP push, guest: a removal or an add that throws is counted as not applied, with its line";
    ncalls = 0;
    throw_at = FM_REMOVE;
    w = ap_push(11, 1, 1);
    deliver(&w);
    ai_update(&host_pc);
    CHECK(F(int, host_pc.mob, MOB_AP) == 5 && book.fight[0].ap_failed == 1 && book.fight[0].ap_applied == 6 &&
          logged("combat_move_sync: net=11: the AP push at rpc count 1 (AP 1) wasn't applied, AP 5"));
    throw_at = FM_ADD;
    w = ap_push(11, 1, 7);
    deliver(&w);
    ai_update(&host_pc);
    CHECK(F(int, host_pc.mob, MOB_AP) == 5 && book.fight[0].ap_failed == 2 && book.fight[0].ap_applied == 6 &&
          logged("combat_move_sync: net=11: the AP push at rpc count 1 (AP 7) wasn't applied, AP 5"));
    throw_at = 0;
    scenario = "AP push, guest: the end-of-move correction's raise past the cap writes the field too (the shared set_ap)";
    ncalls = 0;
    F(int, host_pc.mob, MOB_AP) = 2;
    rpc("RpcCommandPath", &host_pc);
    w = correction(11, record_of(11)->r.count, square_of(&host_pc)->pos[0], square_of(&host_pc)->pos[2], 9);
    deliver(&w);
    ai_update(&host_pc);
    CHECK(F(int, host_pc.mob, MOB_AP) == 9 && call_of(FM_ADD) && call_of(FM_EVENT) && call_of(FM_PUBLISH) && calls_of(FM_WARP) == 0);
    CHECK(logged("combat_move_sync: AP only net=11 count 2 on the host's square, AP 2 -> 9"));
    scenario = "AP push, guest: a raise past the cap whose EventInfo_MobActionPointsChanged.Create fails is logged, its AP left written";
    ncalls = 0;
    F(int, host_pc.mob, MOB_AP) = 2;
    throw_at = FM_EVENT;
    w = ap_push(11, 2, 9);
    deliver(&w);
    ai_update(&host_pc);
    throw_at = 0;
    CHECK(F(int, host_pc.mob, MOB_AP) == 9 && call_of(FM_EVENT) && calls_of(FM_PUBLISH) == 0 && book.fight[0].ap_applied == 7 && book.fight[0].ap_failed == 2);
    CHECK(logged("combat_move_sync: net=11: EventInfo_MobActionPointsChanged.Create failed") &&
          logged("AP push applied net=11 rpc count 2: AP 2 -> 9 (the host's 9)"));
    ap_max = 99;

    reset("AP push, guest: the count of the push a copy took is set before Pc.RemoveActionPoints runs, so Auto End Turn there finds it", 1);
    {
        wl3_ms_ap_answer answer;
        CHECK(wl3_move_sync_ap_answer(a_pc.mob, &answer) && answer.net == 21 && answer.count == 0 && answer.taken == 0);
        rpc("RpcCommandAttack", &a_pc);
        CHECK(wl3_move_sync_ap_answer(a_pc.mob, &answer) && answer.count == 1 && answer.taken == 0 && wl3_move_sync_ap_taken(21) == 0);
        rpc("RpcAddActionPoints", &a_pc);
        ncalls = 0;
        w = ap_push(21, 1, 0);
        deliver(&w);
        ai_update(&a_pc);
        CHECK(ncalls == 0 && wl3_move_sync_ap_taken(21) == 0); /* the push at count 1 waits behind count 2: nothing is taken */
        taken_at_remove = 0;
        w = ap_push(21, 2, 3);
        deliver(&w);
        ai_update(&a_pc);
        CHECK(call_of(FM_REMOVE) && taken_at_remove == 2 && wl3_move_sync_ap_taken(21) == 2);
        CHECK(wl3_move_sync_ap_answer(a_pc.mob, &answer) && answer.count == 2 && answer.taken == 2);
        rpc("RpcCommandAttack", &a_pc);
        CHECK(wl3_move_sync_ap_taken(21) == 2);
        ncalls = 0;
        w = ap_push(21, 3, 3);
        deliver(&w);
        ai_update(&a_pc);
        CHECK(ncalls == 0 && wl3_move_sync_ap_taken(21) == 3 && book.fight[0].ap_agreed == 1);
        scenario = "AP push, guest: no push decides the AP of a downed copy, a companion gone rogue, a copy outside a phase fight, an NPC, "
                   "or any copy on the host or with the transport off";
        F(unsigned char, a_pc.mob, MOB_STATE) = 1;
        CHECK(!wl3_move_sync_ap_answer(a_pc.mob, &answer) && answer.net == 0);
        F(unsigned char, a_pc.mob, MOB_STATE) = 0;
        a_pc.mob->rogue = true;
        CHECK(!wl3_move_sync_ap_answer(a_pc.mob, &answer) && answer.net == 0);
        a_pc.mob->rogue = false;
        phase_on = false;
        CHECK(!wl3_move_sync_ap_answer(a_pc.mob, &answer));
        phase_on = true;
        CHECK(!wl3_move_sync_ap_answer(npc.mob, &answer) && !wl3_move_sync_ap_answer(NULL, &answer) && !wl3_move_sync_ap_answer(a_pc.mob, NULL));
        CHECK(wl3_move_sync_ap_pushes_here());
        transport_on = false;
        CHECK(!wl3_move_sync_ap_answer(a_pc.mob, &answer) && !wl3_move_sync_ap_pushes_here());
        transport_on = true;
        local = 0;
        CHECK(!wl3_move_sync_ap_answer(a_pc.mob, &answer) && !wl3_move_sync_ap_pushes_here() && wl3_move_sync_ap_taken(99) == 0 &&
              wl3_move_sync_ap_taken(0) == 0);
        local = 1;
        CHECK(wl3_move_sync_ap_answer(a_pc.mob, &answer) && wl3_move_sync_ap_pushes_here());
    }

    reset("AP push, guest: one older than its copy's count waits (logged once) and the next push replaces it; the newest applies", 1);
    rpc("RpcCommandAttack", &a_pc);
    rpc("RpcAddActionPoints", &a_pc); /* the kill's bonus, here before the host's own client counted it */
    F(int, a_pc.mob, MOB_AP) = 9;
    w = ap_push(21, 1, 4);
    deliver(&w);
    ai_update(&a_pc);
    ai_update(&a_pc);
    CHECK(ncalls == 0 && record_of(21)->r.ap_held.held);
    CHECK(logged_times("combat_move_sync: AP push net=21 rpc count 1 (AP 4) waits: this copy's rpc count is 2, so the host pushes again") == 1);
    w = ap_push(21, 2, 4);
    deliver(&w);
    CHECK(logged("combat_move_sync: AP push net=21 rpc count 2 (AP 4) replaces the one held at rpc count 1 (AP 4)") && book.fight[0].ap_replaced == 1);
    ai_update(&a_pc);
    CHECK(call_of(FM_REMOVE) && call_of(FM_REMOVE)->i0 == 5 && F(int, a_pc.mob, MOB_AP) == 4 && !record_of(21)->r.ap_held.held);
    scenario = "AP push, guest: a held push is never applied stale: a newer RPC here first, then the copy settles";
    ncalls = 0;
    rpc("RpcCommandAttack", &a_pc);
    w = ap_push(21, 3, 1);
    deliver(&w);
    rpc("RpcCommandLookAtPosition", &a_pc);
    ai_update(&a_pc);
    CHECK(ncalls == 0 && record_of(21)->r.ap_held.held && record_of(21)->r.ap_held.w.count == 3);
    fake_now += 10u * (WL3_MS_PENDING_MS + WL3_MS_HOLD_MS); /* no bound while it's the newest */
    ai_update(&a_pc);
    CHECK(ncalls == 0 && record_of(21)->r.ap_held.held);
    w = ap_push(21, 4, 1);
    deliver(&w);
    ai_update(&a_pc);
    CHECK(calls_of(FM_REMOVE) == 1 && F(int, a_pc.mob, MOB_AP) == 1);
    scenario = "AP push, guest: one ahead of its count (RPCs it never got) takes the push's count";
    ncalls = 0;
    w = ap_push(21, 9, 0);
    deliver(&w);
    CHECK(record_of(21)->r.count == 9 && logged("combat_move_sync: net=21: rebased the rpc count from 4 to 9 (AP push)"));
    ai_update(&a_pc);
    CHECK(calls_of(FM_REMOVE) == 1 && F(int, a_pc.mob, MOB_AP) == 0);

    reset("AP push, guest: a correction and a push at one count both apply, the push last", 1);
    rpc("RpcCommandPath", &a_pc);
    busy_list(&a_pc, 1);
    w = correction(21, 1, 9.0f, 9.0f, 5);
    deliver(&w);
    w = ap_push(21, 1, 3);
    deliver(&w);
    busy_list(&a_pc, 0);
    ai_update(&a_pc);
    CHECK(calls_of(FM_WARP) == 1 && calls_of(FM_REMOVE) == 2 && calls[ncalls - 1].id == FM_REMOVE && calls[ncalls - 1].i0 == 2);
    CHECK(F(int, a_pc.mob, MOB_AP) == 3 && !record_of(21)->r.held.held && !record_of(21)->r.ap_held.held);

    reset("AP push, guest: the switch drops it; the fight's end drops it as having left combat; its line balances", 1);
    rpc("RpcCommandAttack", &a_pc);
    wl3_move_sync_set_applying(false);
    w = ap_push(21, 1, 3);
    deliver(&w);
    ai_update(&a_pc);
    CHECK(ncalls == 0 && !record_of(21)->r.ap_held.held && book.fight[0].ap_switched_off == 1);
    wl3_move_sync_set_applying(true);
    busy_list(&a_pc, 1);
    deliver(&w);
    fake_now += 50;
    rpc("RpcEndCombat", &a_pc);
    CHECK(!record_of(21)->r.ap_held.held && ncalls == 0);
    CHECK(logged("combat_move_sync: net=21: the AP push at rpc count 1 (AP 3) is dropped (left combat; rpc count now 2, held 50 ms)"));
    CHECK(logged("combat_move_sync: fight 7001 phase 12: AP pushes received 2, applied 0, agreed 0, not applied 0, replaced by a newer push 0, left "
                 "combat 1, switched off 1, still held 0") &&
          !logged("but the outcome fields sum to") && !logged("fight 7001 phase 12: received"));
    busy_list(&a_pc, 0);

    reset("AP push, guest: an activated ambush has paid, so the push applies while it's listed; one not yet active holds it", 1);
    rpc("RpcCommandAmbush", &a_pc);
    listed(&a_pc, true, false);
    F(int, a_pc.mob, MOB_AP) = 2;
    w = ap_push(21, 1, 0);
    deliver(&w);
    ai_update(&a_pc);
    CHECK(ncalls == 0 && record_of(21)->r.ap_held.held);
    listed(&a_pc, true, true);
    ai_update(&a_pc);
    CHECK(call_of(FM_REMOVE) && call_of(FM_REMOVE)->i0 == 2 && F(int, a_pc.mob, MOB_AP) == 0 && !record_of(21)->r.ap_held.held);

    reset("AP push, guest: a reload lists its action a frame late, so a push at its count waits for the reload's charge", 1);
    rpc("RpcCommandReload", &a_pc);
    w = ap_push(21, 1, 4);
    deliver(&w);
    ai_update(&a_pc);
    ++frame_count;
    ai_update(&a_pc);
    CHECK(ncalls == 0 && record_of(21)->r.ap_held.held);
    reload_listed(&a_pc);
    ++frame_count;
    ai_update(&a_pc);
    CHECK(ncalls == 0 && record_of(21)->r.ap_held.held);
    busy_list(&a_pc, 0);
    F(int, a_pc.mob, MOB_AP) = 4;
    ++frame_count;
    ai_update(&a_pc);
    CHECK(ncalls == 0 && !record_of(21)->r.ap_held.held && book.fight[0].ap_agreed == 1); /* both copies charged it once */
    scenario = "AP push, guest: a reload that arrived during a walk waits past the walk's end for its own add";
    rpc("RpcCommandPath", &a_pc);
    busy_list(&a_pc, 1);
    rpc("RpcCommandReload", &a_pc);
    w = ap_push(21, 3, 0);
    deliver(&w);
    ++frame_count;
    ai_update(&a_pc);
    busy_list(&a_pc, 0); /* the walk ends: TryStartReload lists the reload in a later frame */
    ++frame_count;
    ai_update(&a_pc);
    CHECK(ncalls == 0 && record_of(21)->r.ap_held.held);
    reload_listed(&a_pc);
    ++frame_count;
    ai_update(&a_pc);
    busy_list(&a_pc, 0);
    F(int, a_pc.mob, MOB_AP) = 0;
    ++frame_count;
    ai_update(&a_pc);
    CHECK(ncalls == 0 && !record_of(21)->r.ap_held.held && book.fight[0].ap_agreed == 2);
    scenario = "AP push, guest: the routine limiter used up, a wait is still logged";
    for (unsigned i = 0; i < WL3_TURNLOG_BURST; ++i) (void)admit_line(&push_rate, "AP push");
    CHECK(!admit_line(&push_rate, "AP push"));
    rpc("RpcCommandAttack", &a_pc);
    rpc("RpcCommandLookAtPosition", &a_pc);
    w = ap_push(21, 4, 0);
    deliver(&w);
    ai_update(&a_pc);
    CHECK(logged("AP push net=21 rpc count 4 (AP 0) waits: this copy's rpc count is 5"));

    reset("AP push, guest: a session change clears a held push", 1);
    rpc("RpcCommandAttack", &a_pc);
    rpc("RpcCommandAttack", &a_pc);
    w = ap_push(21, 1, 3);
    deliver(&w);
    session_changed();
    CHECK(find(21, false) == NULL && logged("AP pushes received 1, applied 0, agreed 0, not applied 0, replaced by a newer push 0, left combat 0, "
                                            "switched off 0, still held 1"));
}
static int observed, observer_ran_body;
static uint32_t observed_net, observed_count;
static const char *observed_rpc;
static bool observer_runs;
static void observer_stub(void *mob, uint32_t net, uint32_t count, const char *rpc_name, wl3_ms_command_call *call) {
    ++observed;
    (void)mob;
    observed_net = net;
    observed_count = count;
    observed_rpc = rpc_name;
    if (!observer_runs) return;
    wl3_move_sync_run_command(call);
    observer_ran_body = original_calls;
    wl3_move_sync_run_command(call);
}
static void other_observer(void *mob, uint32_t net, uint32_t count, const char *rpc_name, wl3_ms_command_call *call) {
    (void)mob;
    (void)net;
    (void)count;
    (void)rpc_name;
    (void)call;
}
static void command_observers(void) {
    static const char *const attack_rpcs[] = {"RpcCommandAttack",
                                              "RpcCommandAreaAttack",
                                              "RpcCommandMoveAndMeleeAttack",
                                              "RpcCommandAbilityAttack",
                                              "RpcCommandAbilityAttackFromInventory",
                                              "RpcCommandAbilityAreaAttack",
                                              "RpcCommandAbilityAreaAttackWithThrow",
                                              "RpcCommandAbilityMoveAndMeleeAttack",
                                              "RpcCommandAbilityAreaSpawn"};
    reset("command observer: an attack RPC for a Pc reaches it after the count; it runs the body once", 1);
    CHECK(wl3_move_sync_set_command_observer(observer_stub) && wl3_move_sync_set_command_observer(observer_stub));
    CHECK(!wl3_move_sync_set_command_observer(other_observer) && command_observer == observer_stub); /* a second one is refused */
    observed = observer_ran_body = original_calls = 0;
    observer_runs = true;
    rpc("RpcCommandAttack", &a_pc);
    CHECK(observed == 1 && observed_net == 21 && observed_count == 1 && !strcmp(observed_rpc, "RpcCommandAttack") && observer_ran_body == 1 &&
          original_calls == 1 && count_in_body == 1);
    scenario = "command observer: a body the observer doesn't run is run after it";
    observer_runs = false;
    original_calls = 0;
    rpc("RpcCommandAbilityAreaSpawn", &a_pc);
    CHECK(observed == 2 && original_calls == 1 && !strcmp(observed_rpc, "RpcCommandAbilityAreaSpawn"));
    scenario = "command observer: every row that queues an attack, and no other";
    for (size_t i = 0; i < hooked_rows(); ++i) {
        bool attack = false;
        int before = observed;
        if (wl3_ms_counted[i].subject != WL3_MS_ON_NETWORK_AI) continue;
        for (size_t k = 0; k < WL3_COUNT(attack_rpcs); ++k) attack |= !strcmp(wl3_ms_counted[i].rpc, attack_rpcs[k]);
        rpc(wl3_ms_counted[i].rpc, &a_pc);
        CHECK(observed == before + (attack ? 1 : 0));
    }
    observed = 0;
    rpc("RpcCommandPath", &a_pc);
    rpc("RpcCommandLookAtPosition", &a_pc);
    rpc("RpcAddActionPoints", &a_pc);
    rpc("RpcCommandAttack", &npc);
    CHECK(observed == 0);
    scenario = "command observer: below MaxPlayers 3 it still sees the attack, with count 0; with the feature off it doesn't";
    transport_on = false;
    rpc("RpcCommandAttack", &a_pc);
    CHECK(observed == 1 && observed_count == 0);
    feature_on = false;
    original_calls = 0;
    rpc("RpcCommandAttack", &a_pc);
    CHECK(observed == 1 && original_calls == 1);
    CHECK(wl3_move_sync_set_command_observer(NULL) && wl3_move_sync_set_command_observer(other_observer));
    CHECK(wl3_move_sync_set_command_observer(NULL));
    feature_on = transport_on = true;
    original_calls = 0;
    rpc("RpcCommandAttack", &a_pc);
    CHECK(observed == 1 && original_calls == 1);
}
static int looks, looks_before_body;
static void *looked_mob, *looked_reader;
static uint32_t looked_net, looked_count;
static void look_stub(void *mob, uint32_t net, uint32_t count, void *reader) {
    ++looks;
    looks_before_body = original_calls;
    looked_mob = mob;
    looked_net = net;
    looked_count = count;
    looked_reader = reader;
}
static void other_look(void *mob, uint32_t net, uint32_t count, void *reader) { (void)mob, (void)net, (void)count, (void)reader; }
static void look_observers(void) {
    reset("look observer: RpcCommandLookAtPosition for a Pc reaches it after the count, with its reader, before the body", 1);
    CHECK(wl3_move_sync_set_look_observer(look_stub) && wl3_move_sync_set_look_observer(look_stub));
    CHECK(!wl3_move_sync_set_look_observer(other_look) && look_observer == look_stub);
    looks = original_calls = 0;
    rpc("RpcCommandAttack", &a_pc);
    rpc("RpcCommandLookAtPosition", &a_pc);
    CHECK(looks == 1 && looked_mob == a_pc.mob && looked_net == 21 && looked_count == 2 && looked_reader == (void *)0x5150 && looks_before_body == 1 &&
          original_calls == 2);
    scenario = "look observer: no other row reaches it, nor an NPC's look-at";
    looks = 0;
    for (size_t i = 0; i < hooked_rows(); ++i)
        if (strcmp(wl3_ms_counted[i].rpc, "RpcCommandLookAtPosition")) rpc(wl3_ms_counted[i].rpc, &a_pc);
    rpc("RpcCommandLookAtPosition", &npc);
    CHECK(looks == 0);
    scenario = "look observer: below MaxPlayers 3 it still sees the look-at, with count 0; with the feature off it doesn't, and the body runs";
    transport_on = false;
    rpc("RpcCommandLookAtPosition", &a_pc);
    CHECK(looks == 1 && looked_count == 0);
    feature_on = false;
    original_calls = 0;
    rpc("RpcCommandLookAtPosition", &a_pc);
    CHECK(looks == 1 && original_calls == 1);
    CHECK(wl3_move_sync_set_look_observer(NULL) && wl3_move_sync_set_look_observer(other_look) && wl3_move_sync_set_look_observer(NULL));
    feature_on = transport_on = true;
    original_calls = 0;
    rpc("RpcCommandLookAtPosition", &a_pc);
    CHECK(looks == 1 && original_calls == 1);
}
static int crouches, crouches_before_body;
static void *crouched_mob;
static uint32_t crouched_net, crouched_count;
static bool crouched_crouch;
static void crouch_stub(void *mob, uint32_t net, uint32_t count, bool crouch) {
    ++crouches;
    crouches_before_body = original_calls;
    crouched_mob = mob;
    crouched_net = net;
    crouched_count = count;
    crouched_crouch = crouch;
}
static void other_crouch(void *mob, uint32_t net, uint32_t count, bool crouch) { (void)mob, (void)net, (void)count, (void)crouch; }
static void crouch_observers(void) {
    reset("crouch observer: RpcCommandCrouch and RpcCommandUncrouch for a Pc reach it after the count, before the body", 1);
    CHECK(wl3_move_sync_set_crouch_observer(crouch_stub) && wl3_move_sync_set_crouch_observer(crouch_stub));
    CHECK(!wl3_move_sync_set_crouch_observer(other_crouch));
    crouches = original_calls = 0;
    rpc("RpcCommandAttack", &a_pc);
    rpc("RpcCommandCrouch", &a_pc);
    CHECK(crouches == 1 && crouched_mob == a_pc.mob && crouched_net == 21 && crouched_count == 2 && crouched_crouch && crouches_before_body == 1 &&
          original_calls == 2);
    rpc("RpcCommandUncrouch", &a_pc);
    CHECK(crouches == 2 && crouched_count == 3 && !crouched_crouch && crouches_before_body == 2 && original_calls == 3);
    scenario = "crouch observer: no other row reaches it, nor an NPC's crouch";
    crouches = 0;
    for (size_t i = 0; i < hooked_rows(); ++i)
        if (strcmp(wl3_ms_counted[i].rpc, "RpcCommandCrouch") && strcmp(wl3_ms_counted[i].rpc, "RpcCommandUncrouch")) rpc(wl3_ms_counted[i].rpc, &a_pc);
    rpc("RpcCommandCrouch", &npc);
    CHECK(crouches == 0);
    scenario = "crouch observer: below MaxPlayers 3 it still sees the crouch, with count 0; with the feature off it doesn't, and the body runs";
    transport_on = false;
    rpc("RpcCommandCrouch", &a_pc);
    CHECK(crouches == 1 && crouched_count == 0);
    feature_on = false;
    original_calls = 0;
    rpc("RpcCommandUncrouch", &a_pc);
    CHECK(crouches == 1 && original_calls == 1);
    CHECK(wl3_move_sync_set_crouch_observer(NULL) && wl3_move_sync_set_crouch_observer(other_crouch) && wl3_move_sync_set_crouch_observer(NULL));
    feature_on = transport_on = true;
    original_calls = 0;
    rpc("RpcCommandCrouch", &a_pc);
    CHECK(crouches == 1 && original_calls == 1);
}
static int ai_seen;
static void *ai_seen_aib;
static unsigned ai_seen_after;
static void observe_ai(void *aib) {
    ++ai_seen;
    ai_seen_aib = aib;
    ai_seen_after = original_calls;
}
static void other_ai_observer(void *aib) { (void)aib; }
static void ai_update_observers(void) {
    reset("AI update observer: after each AiUpdate's original, in every player count; not with the feature off", 1);
    CHECK(wl3_move_sync_set_ai_update_observer(observe_ai) && wl3_move_sync_set_ai_update_observer(observe_ai));
    CHECK(!wl3_move_sync_set_ai_update_observer(other_ai_observer));
    ai_seen = 0;
    original_calls = 0;
    ai_update(&a_pc);
    CHECK(ai_seen == 1 && ai_seen_aib == a_pc.aib && ai_seen_after == 1);
    transport_on = false;
    ai_update(&a_pc);
    CHECK(ai_seen == 2);
    feature_on = false;
    ai_update(&a_pc);
    CHECK(ai_seen == 2);
    feature_on = transport_on = true;
    CHECK(wl3_move_sync_set_ai_update_observer(NULL) && wl3_move_sync_set_ai_update_observer(other_ai_observer) &&
          wl3_move_sync_set_ai_update_observer(NULL));
    ai_update(&a_pc);
    CHECK(ai_seen == 2);
}
int main(int argc, char **argv) {
    setvbuf(stdout, NULL, _IONBF, 0);
    reset("setup", 0);
    bind_originals();
    sites(argc > 1 ? argv[1] : NULL);
    post();
    off();
    host();
    host_counts();
    guest();
    guest_apply_steps();
    guest_checks();
    sessions();
    fight_counts();
    ap_pushes_host();
    ap_pushes_guest();
    command_observers();
    look_observers();
    crouch_observers();
    ai_update_observers();
    if (failures) return 1;
    printf("PASS combat_move_sync_runtime (%d checks): the %zu sites at the table's RVAs, their windows unique in GameAssembly.dll, the dependency "
           "chain; the binding and each hooked and observed invoker's name checked at its RVA; with the transport off every detour calls its "
           "original once and nothing is counted, held or sent; every counted RPC counts once per Pc (the Kodiak included, an NPC not) before its "
           "body, the party input's from its GameObject argument; the host arms at a path's end in a phase fight (not under another AI) and, for a standing copy under its own AI, at a turn's end after a walk there, sends the idle copy's square, AP and count, re-arms a turn end's correction for an RPC in flight, drops "
           "a superseded, downed, moved, unplaceable or warped one and one past its bound, and logs a failed broadcast and an unencodable one; its "
           "per-phase line by value; a guest holds a correction until its copy is idle, then warps, sets the square, re-takes cover, resets the "
           "drift check and tells the grid (the Kodiak's footprint moved, the drift reset and the grid kept after a failed step; a placement that "
           "didn't run counted as not applied), sets AP through "
           "Pc.RemoveActionPoints or Pc.AddActionPoints or leaves it for a position-only one, redraws only its own selected idle PC when it moved "
           "or its AP rose, drops stale, newer (by cause), left (at its fight's end), timed-out, misrouted, malformed and warped ones, rebases up "
           "and down (keyed on the RPC it is ahead by), measures a dropped correction's divergence in its own fight, checks the apply stuck or moved "
           "again, obeys the switch; sessions clear the counts and the line limiters; per-fight lines by value through their own limiter, written "
           "at the fight's end and once quiet, with an earlier phase's events late, each guest line's received the sum of its outcomes (a "
           "switched-off drop, a correction replaced by a newer one and one still held included); the AP push: armed by a counted RPC in a "
           "phase fight (a kill's RpcAddActionPoints included; not by a fight's start or end, not under another AI, never on a guest), sent "
           "at the copy's next settled update (an activated ambush settled; a reload's late add waited for, until listed or for "
           "WL3_MS_LATE_FRAMES settled frames) with the count at the send, for every party character, dropped down, moved, at the fight's "
           "end, past its bound and on a failed broadcast, its drops under their own limiter; a guest holds the newest, applies it at its "
           "settled matching count through Pc.RemoveActionPoints or Pc.AddActionPoints (0 included, and past the cap by writing the field "
           "and publishing the change, a failed Create logged), counts a call that throws as not applied, waits out an older one (logged once, under the drops' "
           "limiter) until a newer replaces it, never applies a stale one, takes a newer count, applies after a correction at the same "
           "count, under an activated ambush and after its own reload's charge, obeys the switch, drops it at the fight's end and its line "
           "balances; the command observer sees each attack RPC once after the count, runs its body once, and a second one is refused; the "
           "look-at observer sees a Pc's RpcCommandLookAtPosition once, after the count and before its body, with its reader; the crouch observer "
           "sees a Pc's RpcCommandCrouch and RpcCommandUncrouch once each, after the count and before the body\n",
           checks, WL3_COUNT(sync_hooks));
    return 0;
}
