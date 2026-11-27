/* combat_aim_pose's real redirect, hooks, handlers and observers on fake game objects (characters, their animation
 * managers and AIs, the cursor and the input manager) and a fake network: each peer's part runs in turn with its own
 * local faction, and the messages one part sends are handed to the next. Never runs game code. The first argument is
 * GameAssembly.dll, for the sites' bytes and the scan of every call into the methods the caller table classifies. */
#include <windows.h>
static ULONGLONG fake_now = 100000;
#define GetTickCount64() (fake_now)
#include "../src/features/combat_aim_pose.c"
#include "../src/features/combat_move_sync_logic.h"
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>

static const char *scenario;
static int checks, failures;
#define CHECK(expr) do { ++checks; if (!(expr)) { printf("FAIL combat_aim_pose_runtime %s: %s (line %d)\n", scenario, #expr, __LINE__); ++failures; } } while (0)

enum { HOST = 0, GUEST_A = 1, GUEST_B = 232, ENEMY = 4 };
#define CONN_HOST ((void *)(uintptr_t)0xC0)
#define CONN_A ((void *)(uintptr_t)0xC1)
#define CONN_B ((void *)(uintptr_t)0xC2)
#define CONN_STRANGER ((void *)(uintptr_t)0xC9)
#define ZONE_ID 41u
#define OTHER_ZONE_ID 77u
#define FIND_M ((const MethodInfo *)(uintptr_t)0x91)
#define SET_AIM_M ((const MethodInfo *)(uintptr_t)0x92)
#define CLEAR_HIGH_M ((const MethodInfo *)(uintptr_t)0x93)
#define FRAME_M ((const MethodInfo *)(uintptr_t)0x94)
#define NETID_M ((const MethodInfo *)(uintptr_t)0x95)
#define OTHER_M ((const MethodInfo *)(uintptr_t)0x9F)
#define INVOKER_RVA 0x2B1000u /* where il2cpp_runtime_invoke's invoker returns into a method it calls */
#define ENTER_COVER_RET (0xABB3B8u + 5u)
#define PC_UNSELECT_RET (0x7FF776u + 5u)
#define MOB_UNSELECT_RET (0x834842u + 5u)
#define RIGHT_CLICK_RET (0xBD3E1Du + 5u)
#define TOGGLE_ATTACK_MODE_RET (0xBD9D7Fu + 5u)
#define ENTER_ATTACK_MODE_RET (0xBD2C6Cu + 5u)
#define CLEAR_ABILITY_MODE_RET (0xBC68DEu + 5u)
#define ABILITY_BUTTON_RET (0xA9A689u + 5u)
#define ACTIVATE_TOGGLE_RET (0x9290ADu + 5u)
#define ESCAPE_TOGGLE_RET (0xBD2AF8u + 5u)

typedef struct fobj {
    unsigned char raw[0x200];
    struct fobj *view, *anim, *mob, *go, *aib, *list;
    int answer;
    bool can_aim, alive, cover_ready, last_instant;
    unsigned set_calls, aim_calls, clears;
    float last_point[3];
} fobj;
static fobj pool[64];
static int used;
static char k_pc, k_npc;
static fobj *new_obj(void) {
    fobj *o = &pool[used++];
    memset(o, 0, sizeof(*o));
    o->alive = true;
    return o;
}
static fobj *new_view(uint32_t net) {
    fobj *v = new_obj();
    F(uint32_t, v, IDENTITY_NET_ID) = net;
    return v;
}
static fobj *zone, *other_zone, *cursor, *input;
typedef struct { fobj *mob; uint32_t net; } character_fixture;
static character_fixture host_pc, a_pc, b_pc, npc;
static fobj *new_character(uint32_t net, int faction, char *klass) {
    fobj *m = new_obj(), *anim = new_obj(), *aib = new_obj(), *list = new_obj(), *go = new_obj();
    *(Il2CppClass **)m->raw = (Il2CppClass *)klass;
    m->view = new_view(net);
    F(void *, m, BEHAVIOUR_VIEW) = m->view;
    F(int, m, MOB_FACTION) = faction;
    F(bool, m, MOB_IN_COMBAT) = true;
    F(void *, m, MOB_ZONE) = zone;
    F(void *, m, MOB_ANIM) = anim;
    F(bool, m, MOB_IN_COVER) = true;
    F(int, m, MOB_COVER_TYPE) = COVER_SHORT;
    F(int, m, MOB_ACTION_STATE) = 2;
    F(void *, anim, ANIM_MOB) = m;
    anim->answer = WL3_AIM_STATE_LOW_COVER;
    m->can_aim = true;
    m->anim = anim;
    m->aib = aib;
    m->go = go;
    go->mob = m;
    F(void *, aib, AIB_MOB) = m;
    F(void *, aib, AIB_ACTIONS) = list;
    aib->list = list;
    return m;
}
static void world(void) {
    used = 0;
    zone = new_obj();
    zone->view = new_view(ZONE_ID);
    F(void *, zone, BEHAVIOUR_VIEW) = zone->view;
    other_zone = new_obj();
    other_zone->view = new_view(OTHER_ZONE_ID);
    F(void *, other_zone, BEHAVIOUR_VIEW) = other_zone->view;
    cursor = new_obj();
    input = new_obj();
    host_pc = (character_fixture){new_character(3021u, HOST, &k_pc), 3021u};
    a_pc = (character_fixture){new_character(4021u, GUEST_A, &k_pc), 4021u};
    b_pc = (character_fixture){new_character(5021u, GUEST_B, &k_pc), 5021u};
    npc = (character_fixture){new_character(7001u, ENEMY, &k_npc), 7001u};
}
static fobj *by_net(uint32_t net) {
    character_fixture *all[] = {&host_pc, &a_pc, &b_pc, &npc};
    for (size_t i = 0; i < 4; ++i)
        if (all[i]->net == net) return all[i]->mob;
    return NULL;
}
static void enter_ready(fobj *mob) { F(int, mob->anim, ANIM_AIM_READY) = mob->anim->answer; }
static void busy(fobj *mob, int actions, int state) {
    F(int, mob->aib->list, LIST_SIZE) = actions;
    F(int, mob, MOB_ACTION_STATE) = state;
}

/* ---- the framework, the runtime, the game's methods and the network, faked ---- */
static int local = HOST, active = 1;
static bool present[3] = {true, true, true}, debug_on = true;
static uint32_t frame = 500, caller_rva;
static char log_text[32768], debug_text[65536];
static size_t log_used, debug_used;
static void append(char *buffer, size_t size, size_t *used_now, const char *fmt, va_list a) {
    char line[1024];
    vsnprintf(line, sizeof(line), fmt, a);
    if (*used_now + strlen(line) + 2 < size) *used_now += (size_t)snprintf(buffer + *used_now, size - *used_now, "%s\n", line);
}
void wl3_log(const char *fmt, ...) {
    va_list a;
    va_start(a, fmt);
    append(log_text, sizeof(log_text), &log_used, fmt, a);
    va_end(a);
}
void wl3_debug(const char *fmt, ...) {
    va_list a;
    va_start(a, fmt);
    append(debug_text, sizeof(debug_text), &debug_used, fmt, a);
    va_end(a);
}
int wl3_debug_enabled(void) { return debug_on; }
static bool logged(const char *text) { return strstr(log_text, text) != NULL; }
static bool debug_logged(const char *text) { return strstr(debug_text, text) != NULL; }
static unsigned occurrences(const char *text, const char *what) {
    unsigned n = 0;
    for (const char *p = strstr(text, what); p; p = strstr(p + 1, what)) ++n;
    return n;
}
int wl3_feature_active(const wl3_feature *f) { return f == &combat_aim_pose && active; }
int wl3_local_faction(void) { return local; }
bool wl3_is_player_faction(int f) { return f == HOST || f == GUEST_A || f == GUEST_B; }
bool wl3_player_present(int f) { return wl3_phase_slot(f) >= 0 && present[wl3_phase_slot(f)]; }
static void (*session_observer)(void);
static bool sessions_full;
bool wl3_players_observe_sessions(void (*observer)(void)) {
    if (sessions_full) return false;
    session_observer = observer;
    return true;
}
static wl3_ms_ai_update_observer ai_observer;
static bool ai_taken;
bool wl3_move_sync_set_ai_update_observer(wl3_ms_ai_update_observer o) {
    if (o && ai_taken) return false;
    ai_observer = o;
    return true;
}
static uint32_t rpc_count[4], rpc_ran[4][WL3_MS_RECENT];
static uint64_t rpc_ran_ms[4][WL3_MS_RECENT];
static int fixture_of(uint32_t net) {
    static const uint32_t nets[4] = {3021u, 4021u, 5021u, 7001u};
    for (int i = 0; i < 4; ++i)
        if (nets[i] == net) return i;
    return -1;
}
bool wl3_move_sync_query(uint32_t net, wl3_ms_info *out) {
    int i = fixture_of(net);
    memset(out, 0, sizeof(*out));
    if (i < 0 || !rpc_count[i]) return false;
    out->known = true;
    out->count = rpc_count[i];
    return true;
}
bool wl3_move_sync_ran_at(uint32_t net, uint32_t count, uint64_t *ms) {
    int i = fixture_of(net);
    if (i < 0 || !rpc_count[i] || rpc_ran[i][count % WL3_MS_RECENT] != count) return false;
    *ms = rpc_ran_ms[i][count % WL3_MS_RECENT];
    return true;
}
static void counted_rpc(character_fixture *c) {
    int i = fixture_of(c->net);
    uint32_t n = ++rpc_count[i];
    rpc_ran[i][n % WL3_MS_RECENT] = n;
    rpc_ran_ms[i][n % WL3_MS_RECENT] = fake_now;
}
static wl3_cq_action_observer action_observer;
static bool action_taken;
int wl3_combat_queue_set_action_added_observer(wl3_cq_action_observer o) {
    if (o && action_taken) return 0;
    action_observer = o;
    return 1;
}
static Il2CppClass *fake_class_of(Il2CppObject *o) { return *(Il2CppClass **)o; }
static bool fake_assignable(Il2CppClass *k, Il2CppClass *c) { return k == c; }
FARPROC wl3_il2cpp_export(const char *name) {
    if (!strcmp(name, "il2cpp_object_get_class")) return (FARPROC)fake_class_of;
    if (!strcmp(name, "il2cpp_class_is_assignable_from")) return (FARPROC)fake_assignable;
    return NULL;
}
static char k_mob, k_anim, k_input, k_behaviour, k_scene, k_time, k_aib;
Il2CppClass *wl3_class(const char *ns, const char *name) {
    if (!*ns && !strcmp(name, "Pc")) return (Il2CppClass *)&k_pc;
    if (!*ns && !strcmp(name, "Mob")) return (Il2CppClass *)&k_mob;
    if (!*ns && !strcmp(name, "MobAnimManager")) return (Il2CppClass *)&k_anim;
    if (!*ns && !strcmp(name, "InputManager")) return (Il2CppClass *)&k_input;
    if (!*ns && !strcmp(name, "AIBehaviour")) return (Il2CppClass *)&k_aib;
    if (!strcmp(ns, "UnityEngine.Networking") && !strcmp(name, "NetworkBehaviour")) return (Il2CppClass *)&k_behaviour;
    if (!strcmp(ns, "UnityEngine.Networking") && !strcmp(name, "ClientScene")) return (Il2CppClass *)&k_scene;
    if (!strcmp(ns, "UnityEngine") && !strcmp(name, "Time")) return (Il2CppClass *)&k_time;
    return NULL;
}
const MethodInfo *wl3_method(Il2CppClass *k, const char *name, int argc) {
    return k == (Il2CppClass *)&k_behaviour && !strcmp(name, "get_netId") && !argc ? NETID_M : NULL;
}
static const char *missing_method;
const MethodInfo *wl3_ui_method_rva(Il2CppClass *k, const char *name, DWORD rva) {
    static const struct { Il2CppClass *k; const char *name; DWORD rva; const MethodInfo *m; } methods[] = {
        {(Il2CppClass *)&k_scene, "FindLocalObject", 0x1D4D980, FIND_M},
        {(Il2CppClass *)&k_time, "get_frameCount", 0x299A4F0, FRAME_M},
        {(Il2CppClass *)&k_mob, "SetAimAnimation_LocalClientOnly", 0x82FB70, SET_AIM_M},
        {(Il2CppClass *)&k_mob, "ClearHighCoverAimPosition", 0x8185F0, CLEAR_HIGH_M},
        {(Il2CppClass *)&k_anim, "SetCoverReady", 0xABF6B0, OTHER_M},
        {(Il2CppClass *)&k_anim, "ClearCoverReady", 0xAB9A20, OTHER_M},
        {(Il2CppClass *)&k_input, "ClearActiveAbility", 0xBC6730, OTHER_M},
        {(Il2CppClass *)&k_input, "SetAttackMode", 0xBD6930, OTHER_M},
        {(Il2CppClass *)&k_input, "ToggleAttackMode", 0xBD9D10, OTHER_M},
        {(Il2CppClass *)&k_pc, "EndCombat_Client", 0x7EEF00, OTHER_M},
    };
    for (size_t i = 0; i < sizeof(methods) / sizeof(methods[0]); ++i)
        if (methods[i].k == k && !strcmp(methods[i].name, name) && methods[i].rva == rva)
            return missing_method && !strcmp(missing_method, name) ? NULL : methods[i].m;
    return NULL;
}
int wl3_list_field_layout_ok(Il2CppClass *k, const char *field) { return k == (Il2CppClass *)&k_aib && !strcmp(field, "actions"); }
static int fake_frame_count(const MethodInfo *m) { return m == FRAME_M ? (int)frame : -1; }
void *wl3_method_pointer(const MethodInfo *m) { return m == FRAME_M ? (void *)fake_frame_count : NULL; }
void *wl3_ui_singleton(const char *ns, const char *type) { return !*ns && !strcmp(type, "CursorManager") ? cursor : NULL; }
void *wl3_ui_unbox(void *o) { return o; }
int wl3_ui_alive(void *o) { return o && ((fobj *)o)->alive; }
void *wl3_ui_component(void *go, const char *ns, const char *type) { return !*ns && !strcmp(type, "Mob") && go ? ((fobj *)go)->mob : NULL; }
int wl3_ui_invoke_quiet(const MethodInfo *m, void *o, void **args, void **out) {
    (void)m, (void)o, (void)args, (void)out;
    return 0;
}
DWORD wl3_rva_of(const void *address) {
    (void)address;
    return caller_rva;
}
/* MobAnimManager.SetCoverReady: the bools and Aim for the answer; aimReadyState is the animator's to write. */
static int32_t fake_set_cover_ready(void *anim, const float *point, bool instant, const MethodInfo *m) {
    fobj *a = anim;
    (void)m;
    ++a->set_calls;
    a->cover_ready = true;
    a->last_instant = instant;
    memcpy(a->last_point, point, sizeof(a->last_point));
    return a->answer;
}
void *wl3_rva(DWORD rva) { return rva == SET_COVER_READY_RVA ? (void *)fake_set_cover_ready : NULL; }
static void fake_clear_cover(void *anim, const MethodInfo *m) {
    fobj *a = anim;
    (void)m;
    ++a->clears;
    a->cover_ready = false;
    F(int, a, ANIM_AIM_READY) = 0;
}
static bool throws;
int wl3_ui_invoke_checked(const MethodInfo *m, void *o, void **args, void **out) {
    fobj *mob = o;
    if (out) *out = NULL;
    if (throws) return 0;
    if (m == FIND_M) {
        fobj *found = by_net(*(uint32_t *)args[0]);
        if (out) *out = found ? found->go : NULL;
        return 1;
    }
    if (m == SET_AIM_M) {
        /* Mob.SetAimAnimation_LocalClientOnly: in low or tall cover, SetCoverReady when CanAimOutOfCoverReady(true) says yes;
         * out of cover, MobAnimManager.Aim. */
        int cover = F(int, mob, MOB_COVER_TYPE);
        if (F(bool, mob, MOB_IN_COVER) && (cover == 0 || cover == 1)) {
            if (mob->can_aim) (void)prearm_redirect(mob->anim, (const float *)args[0], *(bool *)args[1], NULL);
        } else {
            ++mob->anim->aim_calls;
        }
        return 1;
    }
    if (m == CLEAR_HIGH_M) {
        uint32_t was = caller_rva;
        caller_rva = INVOKER_RVA;
        clear_cover_detour(mob->anim, NULL);
        caller_rva = was;
        return 1;
    }
    return 0;
}
typedef struct {
    uint16_t type;
    unsigned flags;
    wl3_netmsg_handler fn;
} registration;
static registration registered[4];
static int registers;
static bool register_fails;
int wl3_netmsg_register(uint16_t type, wl3_netmsg_handler fn, unsigned flags) {
    if (register_fails || registers >= 4) return 0;
    registered[registers++] = (registration){type, flags, fn};
    return 1;
}
typedef struct {
    uint16_t type;
    size_t len;
    unsigned char wire[64];
    void *except;
    bool broadcast;
} sent_frame;
static sent_frame frames[32];
static unsigned frame_count, guests_reached = 2;
static bool send_fails;
static void record_frame(uint16_t type, const void *payload, size_t len, void *except, bool broadcast) {
    sent_frame *f = &frames[frame_count++ % 32];
    f->type = type;
    f->len = len;
    memcpy(f->wire, payload, len < sizeof(f->wire) ? len : sizeof(f->wire));
    f->except = except;
    f->broadcast = broadcast;
}
int wl3_netmsg_send_to_server(uint16_t type, const void *payload, size_t len) {
    if (local == HOST || send_fails) return 0;
    record_frame(type, payload, len, NULL, false);
    return 1;
}
int wl3_netmsg_broadcast_to_clients(uint16_t type, const void *payload, size_t len, void *except) {
    if (local != HOST || send_fails) return -1;
    record_frame(type, payload, len, except, true);
    return (int)guests_reached;
}
int wl3_netmsg_sender_faction(void *c) { return c == CONN_HOST ? 0 : c == CONN_A ? 1 : c == CONN_B ? 232 : -1; }
static wl3_netmsg_handler handler(uint16_t type) {
    for (int i = 0; i < registers; ++i)
        if (registered[i].type == type) return registered[i].fn;
    return NULL;
}
static const sent_frame *last_frame(void) { return frame_count ? &frames[(frame_count - 1) % 32] : NULL; }

/* ---- helpers ---- */
static void fake_clear_ability(void *im, const MethodInfo *m) {
    (void)m;
    F(bool, cursor, CURSOR_AIMING) = false;
    if (F(bool, im, INPUT_ATTACK_MODE)) {
        uint32_t was = caller_rva;
        caller_rva = CLEAR_ABILITY_MODE_RET;
        mode_detour(im, false, false, false, true, NULL);
        caller_rva = was;
    }
}
static unsigned mode_calls, toggles;
static void fake_set_attack_mode(void *im, bool attacking, bool starting, bool precision, bool clear_ability, const MethodInfo *m) {
    (void)starting, (void)precision, (void)clear_ability, (void)m;
    ++mode_calls;
    F(bool, im, INPUT_ATTACK_MODE) = attacking;
    F(bool, cursor, CURSOR_AIMING) = false;
}
static void fake_toggle(void *im, bool precision, bool clear_ability, const MethodInfo *m) {
    uint32_t was = caller_rva;
    (void)m;
    ++toggles;
    caller_rva = TOGGLE_ATTACK_MODE_RET;
    mode_detour(im, !F(bool, im, INPUT_ATTACK_MODE), false, precision, clear_ability, NULL);
    caller_rva = was;
}
static unsigned inner_toggles;
static void fake_set_attack_mode_toggling(void *im, bool attacking, bool starting, bool precision, bool clear_ability, const MethodInfo *m) {
    uint32_t was = caller_rva;
    fake_set_attack_mode(im, attacking, starting, precision, clear_ability, m);
    if (!inner_toggles) return;
    --inner_toggles;
    caller_rva = ESCAPE_TOGGLE_RET;
    toggle_detour(im, false, true, NULL);
    caller_rva = was;
}
static unsigned ends;
static void fake_end_combat(void *pc, bool won, const MethodInfo *m) {
    (void)won, (void)m;
    ++ends;
    F(bool, pc, MOB_IN_COMBAT) = false;
}
static void reset(const char *name, int who) {
    scenario = name;
    local = who;
    active = 1;
    for (int i = 0; i < 3; ++i) present[i] = true;
    frame = 500;
    caller_rva = 0;
    throws = send_fails = false;
    guests_reached = 2;
    frame_count = 0;
    mode_calls = toggles = inner_toggles = ends = 0;
    toggle_ret_rva = 0;
    memset(rpc_count, 0, sizeof(rpc_count));
    memset(rpc_ran, 0, sizeof(rpc_ran));
    memset(rpc_ran_ms, 0, sizeof(rpc_ran_ms));
    world();
    session_changed();
    log_used = debug_used = 0;
    log_text[0] = debug_text[0] = 0;
    clear_cover_original = fake_clear_cover;
    clear_ability_original = fake_clear_ability;
    mode_original = fake_set_attack_mode;
    toggle_original = fake_toggle;
    end_combat_original = fake_end_combat;
}
static wl3_aim_stats *stats_of(uint32_t zone_id) {
    static wl3_aim_stats none;
    for (size_t i = 0; i < WL3_AIM_FIGHTS; ++i)
        if (book.fight[i].zone_id == zone_id) return &book.fight[i];
    memset(&none, 0, sizeof(none));
    return &none;
}
#define stats (*stats_of(ZONE_ID))
static void aim(fobj *mob, const float point[3]) {
    bool yes = true;
    void *args[2] = {(void *)point, &yes};
    (void)wl3_ui_invoke_checked(SET_AIM_M, mob, args, NULL);
}
static const float AIM_AT[3] = {10.0f, 0.5f, -3.0f};
static const float AIM_AT2[3] = {11.0f, 0.5f, -3.0f};
static bool decode_last(unsigned kind, wl3_aim_msg *m) {
    const sent_frame *f = last_frame();
    return f && wl3_aim_decode(f->wire, f->len, kind, m);
}
static void ai_update(fobj *mob) { ai_updated(mob->aib); }
static void deliver_request(void *from, const sent_frame *f) { handler(WL3_AIM_REQUEST)(from, f->wire, f->len); }
static void deliver_show(void *from, const sent_frame *f) { handler(WL3_AIM_SHOW)(from, f->wire, f->len); }
static sent_frame frame_from(unsigned kind, const wl3_aim_msg *m) {
    sent_frame f;
    memset(&f, 0, sizeof(f));
    f.type = kind == WL3_AIM_KIND_REQUEST ? (uint16_t)WL3_AIM_REQUEST : (uint16_t)WL3_AIM_SHOW;
    f.len = WL3_AIM_WIRE_SIZE;
    (void)wl3_aim_encode(f.wire, kind, m);
    return f;
}
static wl3_aim_msg pose_for(uint32_t character, int owner, uint32_t seq) {
    wl3_aim_msg m;
    memset(&m, 0, sizeof(m));
    m.zone_id = ZONE_ID;
    m.character = character;
    m.seq = seq;
    m.owner = owner;
    m.what = WL3_AIM_POSE;
    m.state = WL3_AIM_STATE_LOW_COVER;
    memcpy(m.point, AIM_AT, sizeof(AIM_AT));
    return m;
}
static wl3_aim_msg clear_for(uint32_t character, int owner, uint32_t seq) {
    wl3_aim_msg m = pose_for(character, owner, seq);
    m.what = WL3_AIM_CLEAR;
    m.state = 0;
    memset(m.point, 0, sizeof(m.point));
    return m;
}
static void request(void *from, const wl3_aim_msg *m) {
    sent_frame f = frame_from(WL3_AIM_KIND_REQUEST, m);
    deliver_request(from, &f);
}
static void send_req(void *from, wl3_aim_msg m) { request(from, &m); }
static void cancel_from(uint32_t caller) {
    caller_rva = caller;
    clear_ability_detour(input, NULL);
    caller_rva = 0;
}
static void set_attack_mode_from(uint32_t caller, bool attacking, bool starting) {
    caller_rva = caller;
    mode_detour(input, attacking, starting, false, true, NULL);
    caller_rva = 0;
}
static void toggle_from(uint32_t caller) {
    caller_rva = caller;
    toggle_detour(input, false, true, NULL);
    caller_rva = 0;
}
static void clear_from(fobj *mob, uint32_t caller) {
    caller_rva = caller;
    clear_cover_detour(mob->anim, NULL);
    caller_rva = 0;
}
static void aiming_guest_a(void) {
    F(void *, input, INPUT_SELECTED_PC) = a_pc.mob;
    aim(a_pc.mob, AIM_AT);
    enter_ready(a_pc.mob);
    F(bool, cursor, CURSOR_AIMING) = true;
}

/* ---- post_init ---- */
static void test_post(void) {
    reset("post_init", HOST);
    registers = 0;
    ai_taken = action_taken = sessions_full = register_fails = false;
    missing_method = NULL;
    CHECK(aim_post() == 1);
    CHECK(ai_observer == ai_updated && action_observer == action_added && session_observer == session_changed);
    CHECK(registers == 2 && registered[0].type == WL3_AIM_REQUEST && registered[0].flags == WL3_NETMSG_CLIENT_TO_HOST &&
          registered[1].type == WL3_AIM_SHOW && registered[1].flags == WL3_NETMSG_HOST_TO_CLIENT);
    CHECK(logged("combat_aim_pose ready"));

    reset("post_init: combat_queue's observer taken", HOST);
    action_taken = true;
    ai_observer = NULL;
    CHECK(aim_post() == 0 && ai_observer == NULL && logged("action-added observer is another feature's"));
    action_taken = false;

    reset("post_init: combat_move_sync's observer taken", HOST);
    ai_taken = true;
    action_observer = NULL;
    CHECK(aim_post() == 0 && action_observer == NULL && logged("AI update observer is another feature's"));
    ai_taken = false;

    reset("post_init: a method not at its RVA", HOST);
    missing_method = "SetAttackMode";
    CHECK(aim_post() == 0 && logged("post_init FAIL: binding"));
    missing_method = "ClearHighCoverAimPosition";
    CHECK(aim_post() == 0);
    missing_method = "ToggleAttackMode";
    CHECK(aim_post() == 0);
    missing_method = NULL;

    reset("post_init: registration", HOST);
    register_fails = true;
    CHECK(aim_post() == 0 && ai_observer == NULL && action_observer == NULL);
    register_fails = false;
    registers = 0;
    CHECK(aim_post() == 1);
}

/* ---- the aimer's peer ---- */
static void test_sender(void) {
    wl3_aim_msg m;
    reset("sender: guest A's pre-arm goes to the host once per aim, with A's count", GUEST_A);
    rpc_count[1] = 9;
    for (int f = 0; f < 20; ++f, ++frame, fake_now += 16) aim(a_pc.mob, AIM_AT);
    CHECK(frame_count == 1 && !frames[0].broadcast && frames[0].type == WL3_AIM_REQUEST);
    CHECK(decode_last(WL3_AIM_KIND_REQUEST, &m) && m.character == 4021u && m.zone_id == ZONE_ID && m.owner == GUEST_A && m.what == WL3_AIM_POSE &&
          m.state == WL3_AIM_STATE_LOW_COVER && !memcmp(m.point, AIM_AT, sizeof(AIM_AT)) && m.count == 9);
    CHECK(a_pc.mob->anim->set_calls == 20);
    CHECK(stats.zone_id == ZONE_ID && stats.poses_sent == 1);

    reset("sender: a tall cover's side change is sent after the gap", GUEST_A);
    F(int, a_pc.mob, MOB_COVER_TYPE) = COVER_TALL;
    a_pc.mob->anim->answer = WL3_AIM_STATE_HIGH_RIGHT;
    aim(a_pc.mob, AIM_AT);
    a_pc.mob->anim->answer = WL3_AIM_STATE_HIGH_LEFT;
    fake_now += WL3_AIM_GAP_MS - 1;
    aim(a_pc.mob, AIM_AT2);
    CHECK(frame_count == 1 && stats.held == 1);
    fake_now += 1;
    aim(a_pc.mob, AIM_AT);
    CHECK(frame_count == 2 && decode_last(WL3_AIM_KIND_REQUEST, &m) && m.state == WL3_AIM_STATE_HIGH_LEFT);

    reset("sender: a held side change goes out at the own copy's AI update once the gap has passed, with a still cursor", GUEST_A);
    F(int, a_pc.mob, MOB_COVER_TYPE) = COVER_TALL;
    a_pc.mob->anim->answer = WL3_AIM_STATE_HIGH_RIGHT;
    aim(a_pc.mob, AIM_AT);
    a_pc.mob->anim->answer = WL3_AIM_STATE_HIGH_LEFT;
    fake_now += 20;
    aim(a_pc.mob, AIM_AT2);
    CHECK(frame_count == 1 && holding == 1);
    ai_update(a_pc.mob);
    CHECK(frame_count == 1);
    fake_now += WL3_AIM_GAP_MS;
    ai_update(a_pc.mob);
    CHECK(frame_count == 2 && decode_last(WL3_AIM_KIND_REQUEST, &m) && m.state == WL3_AIM_STATE_HIGH_LEFT && !memcmp(m.point, AIM_AT2, sizeof(AIM_AT2)));
    CHECK(holding == 0 && stats.held_sent == 1 && debug_logged("sent pose held change"));
    fake_now += WL3_AIM_GAP_MS;
    ai_update(a_pc.mob);
    CHECK(frame_count == 2);
    aim(a_pc.mob, AIM_AT2);
    CHECK(frame_count == 2 && stats.poses_sent == 2);

    reset("sender: a held change is dropped when the own copy is acting at the gap's end", GUEST_A);
    F(int, a_pc.mob, MOB_COVER_TYPE) = COVER_TALL;
    a_pc.mob->anim->answer = WL3_AIM_STATE_HIGH_RIGHT;
    aim(a_pc.mob, AIM_AT);
    a_pc.mob->anim->answer = WL3_AIM_STATE_HIGH_LEFT;
    aim(a_pc.mob, AIM_AT2);
    busy(a_pc.mob, 1, DOING_ACTION);
    fake_now += WL3_AIM_GAP_MS;
    ai_update(a_pc.mob);
    CHECK(frame_count == 1 && holding == 0);
    busy(a_pc.mob, 0, 2);
    fake_now += WL3_AIM_GAP_MS;
    ai_update(a_pc.mob);
    CHECK(frame_count == 1);

    reset("sender: a held change is dropped when the own copy lists an action", GUEST_A);
    F(int, a_pc.mob, MOB_COVER_TYPE) = COVER_TALL;
    a_pc.mob->anim->answer = WL3_AIM_STATE_HIGH_RIGHT;
    aim(a_pc.mob, AIM_AT);
    a_pc.mob->anim->answer = WL3_AIM_STATE_HIGH_LEFT;
    aim(a_pc.mob, AIM_AT2);
    CHECK(holding == 1);
    action_added(a_pc.mob, (void *)(uintptr_t)0xAC7);
    fake_now += WL3_AIM_GAP_MS;
    ai_update(a_pc.mob);
    CHECK(frame_count == 1 && holding == 0);

    reset("sender: the host's own aim goes to every guest", HOST);
    aim(host_pc.mob, AIM_AT);
    CHECK(frame_count == 1 && frames[0].broadcast && frames[0].except == NULL && frames[0].type == WL3_AIM_SHOW);
    CHECK(decode_last(WL3_AIM_KIND_SHOW, &m) && m.owner == HOST && m.character == 3021u);

    reset("sender: nothing for another player's character, an NPC, a mob of this player's that isn't a Pc, outside a fight, or alone", GUEST_A);
    aim(b_pc.mob, AIM_AT);
    aim(npc.mob, AIM_AT);
    F(int, npc.mob, MOB_FACTION) = GUEST_A;
    aim(npc.mob, AIM_AT);
    F(bool, a_pc.mob, MOB_IN_COMBAT) = false;
    aim(a_pc.mob, AIM_AT);
    F(bool, a_pc.mob, MOB_IN_COMBAT) = true;
    present[0] = present[2] = false;
    aim(a_pc.mob, AIM_AT);
    enter_ready(a_pc.mob);
    clear_from(a_pc.mob, PC_UNSELECT_RET);
    present[0] = present[2] = true;
    active = 0;
    aim(a_pc.mob, AIM_AT);
    CHECK(frame_count == 0 && stats.clears_sent == 0);
    CHECK(a_pc.mob->anim->set_calls == 3);

    reset("sender: a failed send is retried at the next pre-arm", GUEST_A);
    send_fails = true;
    aim(a_pc.mob, AIM_AT);
    send_fails = false;
    CHECK(frame_count == 0 && stats.send_failed == 1 && logged("could not be sent"));
    aim(a_pc.mob, AIM_AT);
    CHECK(frame_count == 1);

    reset("sender: each own message gets a newer seq, and the host takes both", GUEST_A);
    {
        sent_frame first, second;
        aim(a_pc.mob, AIM_AT);
        enter_ready(a_pc.mob);
        clear_from(a_pc.mob, PC_UNSELECT_RET);
        CHECK(frame_count == 2);
        first = frames[0];
        second = frames[1];
        reset("sender: each own message gets a newer seq, and the host takes both", HOST);
        deliver_request(CONN_A, &first);
        deliver_request(CONN_A, &second);
        CHECK(stats.received == 2 && stats.refused[WL3_AIM_STALE] == 0);
    }
}

/* ---- the host and the other guest ---- */
static void test_receivers(void) {
    sent_frame captured, show;
    wl3_aim_msg m;
    reset("host: guest A's pose, judged, applied to the host's copy while settled, relayed to guest B", GUEST_A);
    aim(a_pc.mob, AIM_AT);
    captured = frames[0];
    reset("host: guest A's pose, judged, applied to the host's copy while settled, relayed to guest B", HOST);
    deliver_request(CONN_A, &captured);
    CHECK(frame_count == 1 && frames[0].broadcast && frames[0].except == CONN_A && frames[0].type == WL3_AIM_SHOW);
    CHECK(decode_last(WL3_AIM_KIND_SHOW, &m) && m.owner == GUEST_A && m.character == 4021u);
    CHECK(a_pc.mob->anim->set_calls == 0 && waiting == 1);
    ai_update(a_pc.mob);
    CHECK(a_pc.mob->anim->set_calls == 1 && !memcmp(a_pc.mob->anim->last_point, AIM_AT, sizeof(AIM_AT)) && a_pc.mob->anim->last_instant && waiting == 0);
    CHECK(frame_count == 1);
    CHECK(stats.received == 1 && stats.relayed == 2 && stats.applied_poses == 1);
    show = frames[0];

    reset("host: applying a received pose leaves the host's own aim free to send", HOST);
    deliver_request(CONN_A, &captured);
    ai_update(a_pc.mob);
    aim(host_pc.mob, AIM_AT);
    CHECK(frame_count == 2 && decode_last(WL3_AIM_KIND_SHOW, &m) && m.owner == HOST && stats.poses_sent == 1);

    reset("guest B: the relayed pose is applied to guest A's copy, once", GUEST_B);
    deliver_show(CONN_HOST, &show);
    ai_update(a_pc.mob);
    CHECK(a_pc.mob->anim->set_calls == 1 && stats.applied_poses == 1 && frame_count == 0);
    deliver_show(CONN_A, &show);
    CHECK(stats.received == 1);
    deliver_show(CONN_HOST, &show);
    CHECK(stats.received == 1 && stats.refused[WL3_AIM_STALE] == 1);

    reset("guest A: its own pose relayed back is refused", GUEST_A);
    deliver_show(CONN_HOST, &show);
    CHECK(stats.refused[WL3_AIM_OWN] == 1 && logged("refused: own-pose"));

    reset("guest: a malformed relayed pose is dropped", GUEST_B);
    show.len = WL3_AIM_WIRE_SIZE - 1;
    deliver_show(CONN_HOST, &show);
    show.len = WL3_AIM_WIRE_SIZE;
    CHECK(waiting == 0 && logged("a malformed relayed pose (35 bytes) was dropped"));

    reset("host: never applied while the copy acts; dropped when an action starts", HOST);
    busy(a_pc.mob, 1, DOING_ACTION);
    deliver_request(CONN_A, &captured);
    for (int f = 0; f < 5; ++f, ++frame) ai_update(a_pc.mob);
    CHECK(a_pc.mob->anim->set_calls == 0 && waiting == 1);
    busy(a_pc.mob, 0, DOING_ACTION);
    ai_update(a_pc.mob);
    CHECK(a_pc.mob->anim->set_calls == 0);
    busy(a_pc.mob, 1, 2);
    ai_update(a_pc.mob);
    CHECK(a_pc.mob->anim->set_calls == 0);
    action_added(a_pc.mob, (void *)(uintptr_t)0xAC7);
    CHECK(waiting == 0 && stats.dropped[WL3_AIM_DROP_ACTION] == 1);
    busy(a_pc.mob, 0, 2);
    ai_update(a_pc.mob);
    CHECK(a_pc.mob->anim->set_calls == 0);

    reset("host: an action of another character drops nothing", HOST);
    busy(a_pc.mob, 1, DOING_ACTION);
    deliver_request(CONN_A, &captured);
    action_added(b_pc.mob, (void *)(uintptr_t)0xAC7);
    action_added(npc.mob, (void *)(uintptr_t)0xAC8);
    CHECK(waiting == 1);
    busy(a_pc.mob, 0, 2);
    ai_update(a_pc.mob);
    CHECK(a_pc.mob->anim->set_calls == 1);

    reset("host: a pose sent before a command the host's copy has run is refused, and not relayed", HOST);
    counted_rpc(&a_pc);
    deliver_request(CONN_A, &captured);
    CHECK(waiting == 0 && stats.refused[WL3_AIM_BEHIND] == 1 && frame_count == 0 && debug_logged("refused: behind-the-copy"));
    m = pose_for(4021u, GUEST_A, 900000001u);
    m.count = 1;
    request(CONN_A, &m);
    CHECK(waiting == 1 && frame_count == 1);

    reset("host: a waiting pose is dropped once the copy runs a later command", HOST);
    busy(a_pc.mob, 1, DOING_ACTION);
    deliver_request(CONN_A, &captured);
    counted_rpc(&a_pc);
    busy(a_pc.mob, 0, 2);
    ai_update(a_pc.mob);
    CHECK(a_pc.mob->anim->set_calls == 0 && waiting == 0 && stats.dropped[WL3_AIM_DROP_BEHIND] == 1);

    reset("host: a pose from a guest whose count lags by RPCs it missed is refused until the next RPC ran WL3_MS_IN_FLIGHT_MS ago, then taken and relayed", HOST);
    counted_rpc(&a_pc);
    counted_rpc(&a_pc);
    fake_now += WL3_MS_IN_FLIGHT_MS - 1;
    deliver_request(CONN_A, &captured);
    CHECK(waiting == 0 && stats.refused[WL3_AIM_BEHIND] == 1);
    fake_now += 1;
    m = pose_for(4021u, GUEST_A, 900000001u);
    request(CONN_A, &m);
    CHECK(waiting == 1 && frame_count == 1 && stats.refused[WL3_AIM_BEHIND] == 1 && stats.relayed == 2);
    ai_update(a_pc.mob);
    CHECK(a_pc.mob->anim->set_calls == 1 && stats.applied_poses == 1);
    send_req(CONN_A, clear_for(4021u, GUEST_A, 900000002u));
    CHECK(waiting == 1 && frame_count == 2 && stats.refused[WL3_AIM_BEHIND] == 1);

    reset("host: a lagging guest's waiting pose is kept at the update, and dropped once the copy runs a later command", HOST);
    counted_rpc(&a_pc);
    fake_now += WL3_MS_IN_FLIGHT_MS;
    busy(a_pc.mob, 1, DOING_ACTION);
    deliver_request(CONN_A, &captured);
    ai_update(a_pc.mob);
    CHECK(waiting == 1 && stats.dropped[WL3_AIM_DROP_BEHIND] == 0);
    counted_rpc(&a_pc);
    busy(a_pc.mob, 0, 2);
    ai_update(a_pc.mob);
    CHECK(a_pc.mob->anim->set_calls == 0 && waiting == 0 && stats.dropped[WL3_AIM_DROP_BEHIND] == 1);

    reset("host: a waiting pose whose copy moved to another fight is dropped", HOST);
    busy(a_pc.mob, 1, DOING_ACTION);
    deliver_request(CONN_A, &captured);
    F(void *, a_pc.mob, MOB_ZONE) = other_zone;
    busy(a_pc.mob, 0, 2);
    ai_update(a_pc.mob);
    CHECK(a_pc.mob->anim->set_calls == 0 && waiting == 0 && stats.dropped[WL3_AIM_DROP_OTHER_FIGHT] == 1);

    reset("host: the copy's own refusals", HOST);
    a_pc.mob->can_aim = false;
    deliver_request(CONN_A, &captured);
    ai_update(a_pc.mob);
    CHECK(stats.refused_at_apply[WL3_AIM_REFUSE_CANNOT_AIM] == 1 && a_pc.mob->anim->set_calls == 0);
    a_pc.mob->can_aim = true;
    F(bool, a_pc.mob, MOB_IN_COVER) = false;
    m = pose_for(4021u, GUEST_A, 900000001u);
    request(CONN_A, &m);
    ai_update(a_pc.mob);
    CHECK(stats.refused_at_apply[WL3_AIM_REFUSE_NOT_IN_COVER] == 1 && a_pc.mob->anim->aim_calls == 0);
    F(bool, a_pc.mob, MOB_IN_COVER) = true;
    m.seq++;
    request(CONN_A, &m);
    throws = true;
    ai_update(a_pc.mob);
    throws = false;
    CHECK(stats.refused_at_apply[WL3_AIM_REFUSE_CALL] == 1 && logged("could not be applied"));
    F(int, a_pc.mob, MOB_COVER_TYPE) = 2; /* Cover.CoverType.Stealth */
    m.seq++;
    request(CONN_A, &m);
    ai_update(a_pc.mob);
    CHECK(stats.refused_at_apply[WL3_AIM_REFUSE_NOT_IN_COVER] == 2 && a_pc.mob->anim->aim_calls == 0 && a_pc.mob->anim->set_calls == 0);

    reset("host: what the host refuses", HOST);
    {
        wl3_aim_msg forged = pose_for(5021u, GUEST_B, 5), others = pose_for(5021u, GUEST_A, 6), fight = pose_for(4021u, GUEST_A, 7);
        wl3_aim_msg unknown = pose_for(9999u, GUEST_A, 8), enemy = pose_for(7001u, GUEST_A, 9);
        sent_frame f;
        request(CONN_A, &forged);
        request(CONN_A, &others);
        F(void *, a_pc.mob, MOB_ZONE) = other_zone;
        request(CONN_A, &fight);
        F(void *, a_pc.mob, MOB_ZONE) = zone;
        request(CONN_A, &unknown);
        request(CONN_A, &enemy);
        f = frame_from(WL3_AIM_KIND_REQUEST, &fight);
        deliver_request(CONN_STRANGER, &f);
        f.len = 31;
        deliver_request(CONN_A, &f);
        request(CONN_A, &fight);
        request(CONN_A, &fight);
        CHECK(stats.refused[WL3_AIM_FORGED] == 1 && stats.refused[WL3_AIM_NOT_OWNERS] == 1 && stats.refused[WL3_AIM_NOT_IN_FIGHT] == 1 &&
              stats.refused[WL3_AIM_NOT_PLAYER] == 1 && stats.refused[WL3_AIM_STALE] == 1 && stats.refused[WL3_AIM_NO_CHARACTER] == 2 &&
              stats.received == 1);
        CHECK(logged("refused: another-owner") && logged("refused: not-the-owners") && logged("malformed pose (31 bytes)"));
        CHECK(frame_count == 1);
    }

    reset("host: a relay that reaches nobody is counted and logged", HOST);
    send_fails = true;
    deliver_request(CONN_A, &captured);
    send_fails = false;
    CHECK(stats.received == 1 && stats.relay_failed == 1 && stats.relayed == 0 && logged("could not be relayed"));

    reset("guest: a pose not from the host is ignored", GUEST_B);
    show = frame_from(WL3_AIM_KIND_SHOW, &(wl3_aim_msg){ZONE_ID, 4021u, 3u, GUEST_A, WL3_AIM_POSE, 1, {1.0f, 0.0f, 1.0f}, 0});
    deliver_show(CONN_A, &show);
    CHECK(waiting == 0 && stats.received == 0);
    local = HOST;
    deliver_show(CONN_HOST, &show);
    CHECK(waiting == 0);
}

/* ---- clears ---- */
static void test_clears(void) {
    wl3_aim_msg m;
    reset("clears: a selection change clears guest A's pose on the other copies, once", GUEST_A);
    aim(a_pc.mob, AIM_AT);
    enter_ready(a_pc.mob);
    clear_from(a_pc.mob, MOB_UNSELECT_RET);
    clear_from(a_pc.mob, PC_UNSELECT_RET);
    CHECK(frame_count == 2 && decode_last(WL3_AIM_KIND_REQUEST, &m) && m.what == WL3_AIM_CLEAR && m.state == 0);
    CHECK(a_pc.mob->anim->clears == 2 && stats.clears_sent == 1);

    reset("clears: a clear every copy runs sends nothing, and the next aim starts again", GUEST_A);
    aim(a_pc.mob, AIM_AT);
    enter_ready(a_pc.mob);
    clear_from(a_pc.mob, ENTER_COVER_RET);
    CHECK(frame_count == 1);
    aim(a_pc.mob, AIM_AT);
    CHECK(frame_count == 2 && decode_last(WL3_AIM_KIND_REQUEST, &m) && m.what == WL3_AIM_POSE);

    reset("clears: an unselect after a tall cover attack's lean-out (no aim sent) still clears the others", GUEST_A);
    enter_ready(a_pc.mob);
    clear_from(a_pc.mob, PC_UNSELECT_RET);
    CHECK(frame_count == 1 && decode_last(WL3_AIM_KIND_REQUEST, &m) && m.what == WL3_AIM_CLEAR);
    clear_from(b_pc.mob, PC_UNSELECT_RET);
    CHECK(frame_count == 1);

    reset("clears: an unselect marks no cancel, so a pre-arm in its frame puts nothing back", GUEST_A);
    aim(a_pc.mob, AIM_AT);
    enter_ready(a_pc.mob);
    clear_from(a_pc.mob, PC_UNSELECT_RET);
    aim(a_pc.mob, AIM_AT2);
    CHECK(F(int, a_pc.mob->anim, ANIM_AIM_READY) == 0 && stats.restored == 0 && frame_count == 3);

    reset("clears: the host applies a received clear while settled; a pose after it waits WL3_AIM_HOLD_FRAMES frames", HOST);
    F(int, a_pc.mob->anim, ANIM_AIM_READY) = 1;
    send_req(CONN_A, clear_for(4021u, GUEST_A, 10));
    ai_update(a_pc.mob);
    CHECK(a_pc.mob->anim->clears == 1 && F(int, a_pc.mob->anim, ANIM_AIM_READY) == 0 && stats.applied_clears == 1);
    m = pose_for(4021u, GUEST_A, 11);
    request(CONN_A, &m);
    for (uint32_t f = 0; f < WL3_AIM_HOLD_FRAMES; ++f, ++frame) {
        ai_update(a_pc.mob);
        CHECK(a_pc.mob->anim->set_calls == 0);
    }
    ai_update(a_pc.mob);
    CHECK(a_pc.mob->anim->set_calls == 1);

    reset("clears: a copy's own clear holds a pose that comes after it, on a copy with no record yet", HOST);
    clear_from(a_pc.mob, ENTER_COVER_RET);
    m = pose_for(4021u, GUEST_A, 11);
    request(CONN_A, &m);
    ai_update(a_pc.mob);
    CHECK(a_pc.mob->anim->set_calls == 0 && waiting == 1);
    frame += WL3_AIM_HOLD_FRAMES;
    ai_update(a_pc.mob);
    CHECK(a_pc.mob->anim->set_calls == 1);

    reset("clears: a clear arriving drops a waiting pose", HOST);
    busy(a_pc.mob, 1, DOING_ACTION);
    send_req(CONN_A, pose_for(4021u, GUEST_A, 10));
    send_req(CONN_A, clear_for(4021u, GUEST_A, 11));
    CHECK(stats.dropped[WL3_AIM_DROP_CLEAR_ARRIVED] == 1 && waiting == 1);
    busy(a_pc.mob, 0, 2);
    ai_update(a_pc.mob);
    CHECK(a_pc.mob->anim->set_calls == 0 && a_pc.mob->anim->clears == 1);

    reset("clears: a waiting clear dropped at an action leaves the copy leaned out until its next clear", HOST);
    send_req(CONN_A, pose_for(4021u, GUEST_A, 10));
    ai_update(a_pc.mob);
    enter_ready(a_pc.mob);
    CHECK(a_pc.mob->anim->cover_ready);
    send_req(CONN_A, clear_for(4021u, GUEST_A, 11));
    action_added(a_pc.mob, (void *)(uintptr_t)0xAC7);
    ai_update(a_pc.mob);
    CHECK(a_pc.mob->anim->clears == 0 && a_pc.mob->anim->cover_ready && F(int, a_pc.mob->anim, ANIM_AIM_READY) == 1);
    CHECK(stats.dropped[WL3_AIM_DROP_ACTION] == 1 && waiting == 0);

    reset("clears: a clear sent before a command the host's copy has run is refused", HOST);
    counted_rpc(&a_pc);
    send_req(CONN_A, clear_for(4021u, GUEST_A, 10));
    CHECK(waiting == 0 && stats.refused[WL3_AIM_BEHIND] == 1);
}

/* ---- the cancel fix ---- */
/* From the disassembly: ClearActiveAbility's calls after an attack's command, and SetAttackMode's calls that aren't
 * ToggleAttackMode's (an attack's, ClearActiveAbility's own, OnButtonDown's entry, SetSelectedPc's). */
static const uint32_t attack_calls[] = {0xBC1FFBu, 0xBC3525u, 0xBC3F30u, 0xBC4609u, 0x9E2747u};
static const uint32_t mode_keep_calls[] = {0xBC201Fu, 0xBC4072u, 0xBD280Fu, 0xBC68DEu, 0xBD2C6Cu, 0xBD7EDDu};
static void test_cancel(void) {
    wl3_aim_msg m;
    reset("cancel: a right-click cancel clears the lean-out and tells the others", GUEST_A);
    aiming_guest_a();
    cancel_from(RIGHT_CLICK_RET);
    CHECK(a_pc.mob->anim->clears == 1 && F(int, a_pc.mob->anim, ANIM_AIM_READY) == 0 && !F(bool, cursor, CURSOR_AIMING));
    CHECK(frame_count == 2 && decode_last(WL3_AIM_KIND_REQUEST, &m) && m.what == WL3_AIM_CLEAR && stats.cancels == 1);

    reset("cancel: after a cancel, a clear every copy runs sends nothing and marks nothing", GUEST_A);
    aiming_guest_a();
    cancel_from(RIGHT_CLICK_RET);
    aim(a_pc.mob, AIM_AT);
    enter_ready(a_pc.mob);
    ++frame;
    clear_from(a_pc.mob, ENTER_COVER_RET);
    CHECK(frame_count == 3 && decode_last(WL3_AIM_KIND_REQUEST, &m) && m.what == WL3_AIM_POSE);
    CHECK(!find(4021u, false)->cancel.set);

    reset("cancel: every ATTACK caller's ClearActiveAbility keeps the pose", GUEST_A);
    aiming_guest_a();
    for (size_t i = 0; i < sizeof(attack_calls) / sizeof(attack_calls[0]); ++i) {
        F(bool, cursor, CURSOR_AIMING) = true;
        cancel_from(attack_calls[i] + 5u);
    }
    F(bool, cursor, CURSOR_AIMING) = true;
    cancel_from(INVOKER_RVA);
    CHECK(a_pc.mob->anim->clears == 0 && F(int, a_pc.mob->anim, ANIM_AIM_READY) == 1 && frame_count == 1);

    reset("cancel: not aiming, alone, or outside a fight, nothing", GUEST_A);
    F(void *, input, INPUT_SELECTED_PC) = a_pc.mob;
    cancel_from(RIGHT_CLICK_RET);
    F(bool, cursor, CURSOR_AIMING) = true;
    present[0] = present[2] = false;
    cancel_from(RIGHT_CLICK_RET);
    present[0] = present[2] = true;
    F(bool, cursor, CURSOR_AIMING) = true;
    F(bool, a_pc.mob, MOB_IN_COMBAT) = false;
    cancel_from(RIGHT_CLICK_RET);
    F(bool, a_pc.mob, MOB_IN_COMBAT) = true;
    F(bool, cursor, CURSOR_AIMING) = true;
    F(void *, input, INPUT_SELECTED_PC) = NULL;
    cancel_from(RIGHT_CLICK_RET);
    CHECK(a_pc.mob->anim->clears == 0);

    reset("cancel: a failed ClearHighCoverAimPosition is logged", GUEST_A);
    aiming_guest_a();
    throws = true;
    cancel_from(RIGHT_CLICK_RET);
    throws = false;
    CHECK(a_pc.mob->anim->clears == 0 && logged("Mob.ClearHighCoverAimPosition failed after the aim's cancel") && stats.cancels == 0);

    reset("cancel: a re-arm in the cancel's frame puts the ready state back; one a frame later doesn't", GUEST_A);
    aiming_guest_a();
    cancel_from(RIGHT_CLICK_RET);
    CHECK(F(int, a_pc.mob->anim, ANIM_AIM_READY) == 0);
    aim(a_pc.mob, AIM_AT2);
    CHECK(F(int, a_pc.mob->anim, ANIM_AIM_READY) == 1 && stats.restored == 1);
    CHECK(frame_count == 3 && decode_last(WL3_AIM_KIND_REQUEST, &m) && m.what == WL3_AIM_POSE);
    F(bool, cursor, CURSOR_AIMING) = true;
    cancel_from(RIGHT_CLICK_RET);
    ++frame;
    aim(a_pc.mob, AIM_AT);
    CHECK(F(int, a_pc.mob->anim, ANIM_AIM_READY) == 0 && stats.restored == 1);
    a_pc.mob->anim->answer = WL3_AIM_STATE_HIGH_RIGHT;
    F(bool, cursor, CURSOR_AIMING) = true;
    enter_ready(a_pc.mob);
    cancel_from(RIGHT_CLICK_RET);
    a_pc.mob->anim->answer = WL3_AIM_STATE_HIGH_LEFT;
    aim(a_pc.mob, AIM_AT2);
    CHECK(F(int, a_pc.mob->anim, ANIM_AIM_READY) == 0 && stats.restored == 1);

    reset("cancel: leaving attack mode through ToggleAttackMode while aiming clears the lean-out", GUEST_A);
    aiming_guest_a();
    F(bool, input, INPUT_ATTACK_MODE) = true;
    set_attack_mode_from(TOGGLE_ATTACK_MODE_RET, false, false);
    CHECK(mode_calls == 1 && a_pc.mob->anim->clears == 1 && F(int, a_pc.mob->anim, ANIM_AIM_READY) == 0);
    CHECK(frame_count == 2 && decode_last(WL3_AIM_KIND_REQUEST, &m) && m.what == WL3_AIM_CLEAR && stats.mode_cancels == 1);
    CHECK(debug_logged("by leaving attack mode"));

    reset("switch: aiming in attack mode, then another ability's button and its aim a frame later: no clear sent, the ready state kept for "
          "the throw",
          GUEST_A);
    aiming_guest_a();
    F(bool, input, INPUT_ATTACK_MODE) = true;
    cancel_from(ABILITY_BUTTON_RET);
    ++frame;
    aim(a_pc.mob, AIM_AT2);
    CHECK(mode_calls == 1 && !F(bool, input, INPUT_ATTACK_MODE) && a_pc.mob->anim->set_calls == 2);
    CHECK(a_pc.mob->anim->clears == 0 && a_pc.mob->anim->cover_ready && F(int, a_pc.mob->anim, ANIM_AIM_READY) == a_pc.mob->anim->answer);
    CHECK(frame_count == 1 && stats.cancels == 0 && stats.mode_cancels == 0 && stats.clears_sent == 0 && stats.restored == 0);
    CHECK(!debug_logged("the aim was cancelled"));

    reset("switch: CursorManager.ActivateAbility's attack mode toggle, after the new cone's aim, keeps the lean-out", GUEST_A);
    aiming_guest_a();
    F(bool, input, INPUT_ATTACK_MODE) = true;
    toggle_from(ACTIVATE_TOGGLE_RET);
    CHECK(toggles == 1 && mode_calls == 1 && !F(bool, input, INPUT_ATTACK_MODE) && toggle_ret_rva == 0);
    CHECK(a_pc.mob->anim->clears == 0 && F(int, a_pc.mob->anim, ANIM_AIM_READY) == a_pc.mob->anim->answer);
    CHECK(frame_count == 1 && stats.mode_cancels == 0);

    reset("switch: Escape's toggle, and a tail jump's whose return address no row names, still clear the lean-out", GUEST_A);
    aiming_guest_a();
    F(bool, input, INPUT_ATTACK_MODE) = true;
    toggle_from(ESCAPE_TOGGLE_RET);
    CHECK(a_pc.mob->anim->clears == 1 && frame_count == 2 && decode_last(WL3_AIM_KIND_REQUEST, &m) && m.what == WL3_AIM_CLEAR);
    ++frame;
    aiming_guest_a();
    F(bool, input, INPUT_ATTACK_MODE) = true;
    toggle_from(0x1234u);
    CHECK(toggles == 2 && a_pc.mob->anim->clears == 2 && frame_count == 4 && stats.mode_cancels == 2 && toggle_ret_rva == 0);

    reset("switch: a toggle nested inside ActivateAbility's leaves the outer one a switch once it returns", GUEST_A);
    aiming_guest_a();
    F(bool, input, INPUT_ATTACK_MODE) = true;
    mode_original = fake_set_attack_mode_toggling;
    inner_toggles = 1;
    toggle_from(ACTIVATE_TOGGLE_RET);
    CHECK(toggles == 2 && mode_calls == 2 && inner_toggles == 0 && toggle_ret_rva == 0);
    CHECK(a_pc.mob->anim->clears == 0 && F(int, a_pc.mob->anim, ANIM_AIM_READY) == a_pc.mob->anim->answer);
    CHECK(frame_count == 1 && stats.mode_cancels == 0);

    reset("cancel: SetAttackMode keeps the pose after an attack, when entering, when not aiming", GUEST_A);
    aiming_guest_a();
    for (size_t i = 0; i < sizeof(mode_keep_calls) / sizeof(mode_keep_calls[0]); ++i) {
        F(bool, input, INPUT_ATTACK_MODE) = true;
        F(bool, cursor, CURSOR_AIMING) = true;
        set_attack_mode_from(mode_keep_calls[i] + 5u, false, false);
    }
    F(bool, input, INPUT_ATTACK_MODE) = true;
    F(bool, cursor, CURSOR_AIMING) = true;
    set_attack_mode_from(TOGGLE_ATTACK_MODE_RET, false, true);
    F(bool, input, INPUT_ATTACK_MODE) = false;
    F(bool, cursor, CURSOR_AIMING) = true;
    set_attack_mode_from(TOGGLE_ATTACK_MODE_RET, true, false);
    F(bool, input, INPUT_ATTACK_MODE) = true;
    F(bool, cursor, CURSOR_AIMING) = false;
    set_attack_mode_from(TOGGLE_ATTACK_MODE_RET, false, false);
    F(bool, input, INPUT_ATTACK_MODE) = true;
    F(bool, cursor, CURSOR_AIMING) = true;
    set_attack_mode_from(ENTER_ATTACK_MODE_RET, true, false);
    CHECK(a_pc.mob->anim->clears == 0 && frame_count == 1 && stats.mode_cancels == 0);

    reset("inactive: every detour runs the base game's code once and nothing else", GUEST_A);
    aim(a_pc.mob, AIM_AT);
    enter_ready(a_pc.mob);
    active = 0;
    F(void *, input, INPUT_SELECTED_PC) = a_pc.mob;
    F(bool, cursor, CURSOR_AIMING) = true;
    cancel_from(RIGHT_CLICK_RET);
    F(bool, cursor, CURSOR_AIMING) = true;
    F(bool, input, INPUT_ATTACK_MODE) = true;
    toggle_from(ESCAPE_TOGGLE_RET);
    clear_from(a_pc.mob, PC_UNSELECT_RET);
    end_combat_detour(a_pc.mob, true, NULL);
    CHECK(toggles == 1 && mode_calls == 1 && toggle_ret_rva == 0 && ends == 1 && a_pc.mob->anim->clears == 1 && frame_count == 1);
    CHECK(find(4021u, false) && find(4021u, false)->send.armed && stats.clears_sent == 0 && !logged("combat_aim_pose: fight 41"));
}

/* ---- a fight's end and the session ---- */
static void test_end(void) {
    wl3_aim_msg m = pose_for(4021u, GUEST_A, 20);
    reset("fight end: a waiting pose is dropped and the fight's line is written once", HOST);
    busy(a_pc.mob, 1, DOING_ACTION);
    request(CONN_A, &m);
    end_combat_detour(a_pc.mob, true, NULL);
    CHECK(ends == 1 && !F(bool, a_pc.mob, MOB_IN_COMBAT));
    CHECK(waiting == 0 && logged("combat_aim_pose: fight 41 on this peer (a party character's fight ended)") && logged("received 1, relayed 2"));
    CHECK(logged("the fight ended 1"));
    busy(a_pc.mob, 0, 2);
    ai_update(a_pc.mob);
    CHECK(a_pc.mob->anim->set_calls == 0);
    busy(b_pc.mob, 1, DOING_ACTION);
    send_req(CONN_B, pose_for(5021u, GUEST_B, 30));
    end_combat_detour(host_pc.mob, true, NULL);
    end_combat_detour(b_pc.mob, true, NULL);
    CHECK(occurrences(log_text, "combat_aim_pose: fight 41 on this peer (") == 1);
    session_changed();
    CHECK(logged("combat_aim_pose: fight 41 on this peer: ") && logged("events after its line was written"));

    reset("fight end: the aimer's own sender and cancel mark are reset; a character that already left uses its last fight", GUEST_A);
    {
        wl3_aim_msg got;
        aiming_guest_a();
        cancel_from(RIGHT_CLICK_RET);
        CHECK(find(4021u, false)->cancel.set && frame_count == 2);
        F(bool, a_pc.mob, MOB_IN_COMBAT) = false;
        end_combat_detour(a_pc.mob, true, NULL);
        CHECK(!find(4021u, false)->cancel.set && logged("combat_aim_pose: fight 41 on this peer (a party"));
        F(bool, a_pc.mob, MOB_IN_COMBAT) = true;
        aim(a_pc.mob, AIM_AT);
        CHECK(find(4021u, false)->send.armed && frame_count == 3);
        end_combat_detour(a_pc.mob, true, NULL);
        CHECK(!find(4021u, false)->send.armed);
        F(bool, a_pc.mob, MOB_IN_COMBAT) = true;
        aim(a_pc.mob, AIM_AT);
        CHECK(frame_count == 4 && decode_last(WL3_AIM_KIND_REQUEST, &got) && got.what == WL3_AIM_POSE);
    }

    reset("fight end: a party character with no record here ends the fight's line too", HOST);
    request(CONN_A, &m);
    CHECK(find(3021u, false) == NULL);
    end_combat_detour(host_pc.mob, true, NULL);
    CHECK(logged("combat_aim_pose: fight 41 on this peer (a party character's fight ended)") && logged("received 1, relayed 2"));

    reset("fight end: another fight's end doesn't write this fight's line", HOST);
    request(CONN_A, &m);
    F(void *, b_pc.mob, MOB_ZONE) = other_zone;
    end_combat_detour(b_pc.mob, true, NULL);
    CHECK(!logged("combat_aim_pose: fight 41") && stats.received == 1);

    reset("fight counts: two fights at once keep one line each", HOST);
    request(CONN_A, &m);
    F(void *, b_pc.mob, MOB_ZONE) = other_zone;
    request(CONN_B, &(wl3_aim_msg){OTHER_ZONE_ID, 5021u, 31u, GUEST_B, WL3_AIM_POSE, 1, {1.0f, 0.0f, 1.0f}, 0});
    send_req(CONN_A, pose_for(4021u, GUEST_A, 21));
    request(CONN_B, &(wl3_aim_msg){OTHER_ZONE_ID, 5021u, 32u, GUEST_B, WL3_AIM_POSE, 1, {1.0f, 0.0f, 1.0f}, 0});
    CHECK(!logged("combat_aim_pose: fight") && stats.received == 2 && stats_of(OTHER_ZONE_ID)->received == 2);
    end_combat_detour(a_pc.mob, true, NULL);
    end_combat_detour(b_pc.mob, true, NULL);
    CHECK(logged("fight 41 on this peer (a party character's fight ended): own poses sent 0") && logged("fight 77 on this peer (a party"));
    CHECK(occurrences(log_text, "on this peer (") == 2);

    reset("session: a new session forgets every record and resets the line limits", HOST);
    request(CONN_A, &m);
    session_changed();
    CHECK(waiting == 0 && logged("(the session changed)"));
    request(CONN_A, &m);
    CHECK(waiting == 1);
    debug_rate.suppressed = 3;
    session_changed();
    CHECK(logged("3 debug lines were dropped by the rate limit before the session changed") && debug_rate.suppressed == 0);

    reset("lines: a limiter's last line says so", HOST);
    info_rate.written = WL3_TURNLOG_TOTAL - 1;
    send_req(CONN_A, pose_for(5021u, GUEST_B, 5));
    CHECK(logged("the info lines reach their limit after this one"));
}

/* ---- the sites against GameAssembly.dll ---- */
typedef struct {
    uint32_t va, size, raw;
} section;
static unsigned char *image;
static size_t image_size;
static section sections[32];
static unsigned section_count;
static bool load_image(const char *path) {
    FILE *f = NULL;
    uint32_t pe, count, optional;
    if (fopen_s(&f, path, "rb") || !f) return false;
    _fseeki64(f, 0, SEEK_END);
    image_size = (size_t)_ftelli64(f);
    _fseeki64(f, 0, SEEK_SET);
    image = malloc(image_size);
    if (!image || fread(image, 1, image_size, f) != image_size) {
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
        sections[section_count++] = (section){*(uint32_t *)(s + 12), *(uint32_t *)(s + 16), *(uint32_t *)(s + 20)};
    }
    return section_count > 0;
}
static const unsigned char *at_rva(uint32_t rva, size_t n) {
    for (unsigned i = 0; i < section_count; ++i)
        if (rva >= sections[i].va && rva + n <= sections[i].va + sections[i].size) return image + sections[i].raw + (rva - sections[i].va);
    return NULL;
}
static unsigned matches(const unsigned char *window, size_t n) {
    unsigned found = 0;
    for (unsigned i = 0; i < section_count; ++i) {
        const unsigned char *code = image + sections[i].raw;
        for (uint32_t at = 0; at + n <= sections[i].size; ++at)
            if (code[at] == window[0] && !memcmp(code + at, window, n)) ++found;
    }
    return found;
}
static uint32_t branch_target(uint32_t rva, unsigned char opcode) {
    const unsigned char *b = at_rva(rva, 5);
    return b && b[0] == opcode ? rva + 5u + (uint32_t) * (const int32_t *)(b + 1) : 0u;
}
/* Every E8/E9 rel32 whose target is target, in the code sections: a byte scan, so a match inside another instruction
 * counts too, and the table must hold every one. */
static unsigned branches_to(uint32_t target, uint32_t *out, unsigned char *opcode, unsigned capacity) {
    unsigned n = 0;
    for (unsigned i = 0; i < section_count; ++i) {
        const unsigned char *code = image + sections[i].raw;
        for (uint32_t at = 0; at + 5 <= sections[i].size; ++at)
            if ((code[at] == 0xE8 || code[at] == 0xE9) && sections[i].va + at + 5u + (uint32_t) * (const int32_t *)(code + at + 1) == target) {
                if (n < capacity) {
                    out[n] = sections[i].va + at;
                    opcode[n] = code[at];
                }
                ++n;
            }
    }
    return n;
}
static const wl3_aim_site_row *row_for(wl3_aim_target target, uint32_t site) {
    for (size_t i = 0; i < wl3_aim_site_row_count; ++i)
        if (wl3_aim_site_rows[i].target == target && wl3_aim_site_rows[i].site == site) return &wl3_aim_site_rows[i];
    return NULL;
}
static void test_image(const char *path) {
    uint32_t sites[64];
    unsigned char ops[64];
    unsigned n;
    scenario = "image";
    if (!path) {
        printf("SKIP combat_aim_pose_runtime image checks: no GameAssembly.dll given\n");
        return;
    }
    if (!load_image(path)) {
        printf("FAIL combat_aim_pose_runtime: cannot read %s\n", path);
        ++failures;
        return;
    }
    for (size_t i = 0; i < WL3_COUNT(aim_hooks); ++i) {
        const wl3_site *s = &aim_hooks[i].site;
        const unsigned char *bytes = at_rva(s->rva, s->length);
        CHECK(s->length >= 24 && !s->mask && !s->fixup_count && (aim_hooks[i].stolen == 5 || aim_hooks[i].stolen == 6));
        CHECK(bytes && !memcmp(bytes, s->expected, s->length));
        CHECK(matches(s->expected, s->length) == 1);
    }
    {
        const wl3_site *s = &aim_patches[0].site;
        const unsigned char *bytes = at_rva(s->rva, s->length);
        CHECK(bytes && !memcmp(bytes, s->expected, s->length) && matches(s->expected, s->length) == 1);
        CHECK(aim_patches[0].kind == WL3_CALL && aim_patches[0].offset == 17 && aim_patches[0].length == 5);
        CHECK(branch_target(s->rva + 17u, 0xE8) == SET_COVER_READY_RVA);
    }
    n = branches_to(0x82FB70u, sites, ops, 64);
    CHECK(n == 1 && sites[0] == 0x929CBCu);
    n = branches_to(SET_COVER_READY_RVA, sites, ops, 64);
    CHECK(n == 2 && (sites[0] == 0x82FBE0u || sites[1] == 0x82FBE0u) && (sites[0] == 0xEB40E8u || sites[1] == 0xEB40E8u));

    for (int t = 0; t < WL3_AIM_TARGETS; ++t) {
        unsigned rows = 0;
        n = branches_to(wl3_aim_target_rva[t], sites, ops, 64);
        CHECK(n <= 64);
        for (unsigned i = 0; i < n && i < 64; ++i) {
            const wl3_aim_site_row *r = row_for((wl3_aim_target)t, sites[i]);
            if (!r) printf("  unclassified %s into 0x%X at 0x%X\n", ops[i] == 0xE9 ? "jump" : "call", wl3_aim_target_rva[t], sites[i]);
            CHECK(r != NULL);
            if (r) CHECK((ops[i] == 0xE9) == (r->caller == WL3_AIM_CALLER_JUMP));
        }
        for (size_t i = 0; i < wl3_aim_site_row_count; ++i) {
            const wl3_aim_site_row *r = &wl3_aim_site_rows[i];
            if ((int)r->target != t) continue;
            ++rows;
            if (branch_target(r->site, r->caller == WL3_AIM_CALLER_JUMP ? 0xE9 : 0xE8) != wl3_aim_target_rva[t]) printf("  row 0x%X isn't in the image\n", r->site);
            CHECK(branch_target(r->site, r->caller == WL3_AIM_CALLER_JUMP ? 0xE9 : 0xE8) == wl3_aim_target_rva[t]);
        }
        CHECK(rows == n);
    }
    free(image);
    printf("PASS combat_aim_pose_runtime image: the prearm call window and the five hook windows match the image byte for byte and "
           "are found once; SetAimAnimation_LocalClientOnly has one caller and SetCoverReady two; every call and jump into "
           "ClearCoverReady, ClearHighCoverAimPosition, ClearActiveAbility, SetAttackMode and ToggleAttackMode is a caller-table row of "
           "its kind, and every row is in the image\n");
}

int main(int argc, char **argv) {
    setvbuf(stdout, NULL, _IONBF, 0);
    test_post();
    test_sender();
    test_receivers();
    test_clears();
    test_cancel();
    test_end();
    test_image(argc > 1 ? argv[1] : NULL);
    if (failures) {
        printf("combat_aim_pose_runtime tests: %d failures of %d checks\n", failures, checks);
        return 1;
    }
    printf("PASS combat_aim_pose_runtime (%d checks): post_init and its failures, the sender's sends, gates and held change, the host's "
           "judge (the count included), apply and relay, guest B's apply, the settled-only apply and the drops, the clears and both cancel "
           "fixes with the restore and the switches, the inactive detours, the fight's end and its line, the session and the line limits\n",
           checks);
    return 0;
}
