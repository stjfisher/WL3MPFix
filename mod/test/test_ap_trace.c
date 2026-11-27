/* ap_trace: the rules (the attack book, a completion's outcome, a command's verdict, the remover frames), and the real
 * hooks and observers on fake objects (Pcs and an NPC, their active AI's action list, attacks, the command observer's
 * call and the charge observer as combat_move_sync and combat_prepare make them), and against the image: the hooks'
 * windows, AIAction.DoShutdown's tail jump and its five callers, and every named frame at a function entry with the
 * name re/allmethods.tsv gives it. Usage: test_ap_trace [GameAssembly.dll [allmethods.tsv]]; the table defaults to the
 * one beside the DLL. */
#include <windows.h>
#include "../src/features/ap_trace.c"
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
            printf("FAIL ap_trace %s: %s (line %d)\n", scenario, #expr, __LINE__);                                        \
            ++failures;                                                                                                   \
        }                                                                                                                 \
    } while (0)

/* ---- the rules ---- */
static void test_book(void) {
    wl3_apt_book b;
    wl3_apt_attack was, *e;
    scenario = "book";
    memset(&b, 0, sizeof(b));
    CHECK(wl3_apt_find(&b, 0x100) == NULL && wl3_apt_track(&b, 0, 1, 1) == NULL);
    e = wl3_apt_track(&b, 0x100, 21, 3);
    CHECK(e && e->action == 0x100 && e->net == 21 && e->rpc_count == 3 && !e->commanded && !e->activated && !e->completed);
    e->activated = true;
    CHECK(wl3_apt_track(&b, 0x100, 99, 9) == e && e->net == 21 && e->rpc_count == 3 && e->activated); /* tracked once */
    CHECK(wl3_apt_forget(&b, 0x100, &was) && was.action == 0x100 && was.activated && wl3_apt_find(&b, 0x100) == NULL);
    CHECK(!wl3_apt_forget(&b, 0x100, &was) && was.action == 0 && !was.activated);
    for (uintptr_t a = 1; a <= WL3_APT_ATTACKS; ++a) (void)wl3_apt_track(&b, a * 0x10, 21, (uint32_t)a);
    CHECK(wl3_apt_find(&b, 0x10) && wl3_apt_find(&b, WL3_APT_ATTACKS * 0x10));
    e = wl3_apt_track(&b, 0x9990, 21, 99); /* full: the one made longest ago gives way */
    CHECK(e && e->rpc_count == 99 && wl3_apt_find(&b, 0x10) == NULL && wl3_apt_find(&b, 0x20) && wl3_apt_find(&b, 0x9990) == e);
    (void)wl3_apt_track(&b, 0x9991, 21, 100);
    CHECK(wl3_apt_find(&b, 0x20) == NULL && wl3_apt_find(&b, 0x30));
    (void)wl3_apt_forget(&b, 0x30, NULL); /* a freed entry is reused before an old one gives way */
    (void)wl3_apt_track(&b, 0x9992, 21, 101);
    CHECK(wl3_apt_find(&b, 0x40) && wl3_apt_find(&b, 0x9992));
    (void)wl3_apt_track(&b, 0x9993, 21, 102); /* the newest, in a reused slot, stays: 0x40 is now the oldest */
    CHECK(wl3_apt_find(&b, 0x40) == NULL && wl3_apt_find(&b, 0x9992) && wl3_apt_find(&b, 0x50) && wl3_apt_find(&b, 0x9993));
    for (uintptr_t a = 5; a <= WL3_APT_ATTACKS; ++a) CHECK(wl3_apt_find(&b, a * 0x10) != NULL);
}
static void test_rules(void) {
    char text[64];
    uint32_t chain[] = {0xEBE5C0u, 0xEBF050u, 0x93D9F0u}, outside[] = {0xEBE100u, 0};
    scenario = "rules";
    CHECK(wl3_apt_completion(true, false, false) == WL3_APT_SKIPPED && wl3_apt_completion(true, true, false) == WL3_APT_SKIPPED);
    CHECK(wl3_apt_completion(false, false, true) == WL3_APT_CHARGED && wl3_apt_completion(false, true, false) == WL3_APT_LUCKY);
    CHECK(wl3_apt_completion(false, false, false) == WL3_APT_UNCHARGED);
    CHECK(wl3_apt_command_verdict(true, true) == WL3_APT_QUEUED && wl3_apt_command_verdict(false, true) == WL3_APT_ALREADY_ATTACKING &&
          wl3_apt_command_verdict(false, false) == WL3_APT_NOT_QUEUED);
    CHECK(wl3_apt_frame_name(0xEB3C10u) == NULL && wl3_apt_frame_name(0xEBE5C0u) &&
          !strcmp(wl3_apt_frame_name(0xEBE5C0u), "AIBehaviour_Base.Clear") && wl3_apt_frame_name(0xEBE5C1u) == NULL);
    CHECK(!strcmp(wl3_apt_frame_name(wl3_apt_frames[0].rva), wl3_apt_frames[0].name) &&
          !strcmp(wl3_apt_frame_name(wl3_apt_frames[wl3_apt_frame_count - 1].rva), wl3_apt_frames[wl3_apt_frame_count - 1].name));
    {
        char wide[256];
        CHECK(wl3_apt_frames_text(wide, sizeof(wide), chain, 3) > 0 &&
              !strcmp(wide, "AIBehaviour_Base.Clear < AIBehaviour_Base.CommandAbilityAttack < 0x93D9F0"));
        CHECK(wl3_apt_frames_text(wide, sizeof(wide), outside, 2) > 0 && !strcmp(wide, "AIBehaviour.AiUpdate < ?"));
        CHECK(wl3_apt_frames_text(wide, sizeof(wide), chain, 0) == 0 && wide[0] == 0);
    }
    CHECK(wl3_apt_frames_text(text, 16, chain, 3) == 15 && strlen(text) == 15); /* cut, still terminated */
}

/* ---- stand-ins ---- */
typedef struct fobj {
    unsigned char raw[0x480];
    int kind;
    uint32_t net;
} fobj;
enum { K_PC = 1, K_NPC, K_ATTACK, K_PATH, K_AI, K_LIST, K_ITEMS, K_BOX };
static fobj pool[96];
static int used;
static fobj *obj(int kind) {
    fobj *o = &pool[used++];
    if (used > (int)(sizeof(pool) / sizeof(pool[0]))) {
        puts("FAIL ap_trace: the pool is exhausted");
        exit(1);
    }
    memset(o, 0, sizeof(*o));
    o->kind = kind;
    return o;
}
typedef struct {
    fobj *mob, *ai, *list, *items;
} character_fake;
static character_fake pc_a, npc_b;
static fobj *npc_target;
static bool feature_on, layout_ok, observer_free, command_observer_free, sessions_free, attacking_now;
static uint32_t query_count;
static char log_text[16384];
static int lines;
int wl3_feature_active(const wl3_feature *f) { return f == &ap_trace && feature_on; }
void wl3_log(const char *fmt, ...) {
    va_list a;
    size_t n = strlen(log_text);
    va_start(a, fmt);
    vsnprintf(log_text + n, sizeof(log_text) - n, fmt, a);
    va_end(a);
    n = strlen(log_text);
    if (n + 1 < sizeof(log_text)) {
        log_text[n] = '\n';
        log_text[n + 1] = 0;
    }
    ++lines;
}
static bool logged(const char *text) { return strstr(log_text, text) != NULL; }
static char k_pc, k_mob, k_attack, k_other, k_aib, k_nb;
static bool classes_bound = true;
Il2CppClass *wl3_class(const char *ns, const char *name) {
    (void)ns;
    if (!classes_bound) return NULL;
    if (!strcmp(name, "Pc")) return (Il2CppClass *)&k_pc;
    if (!strcmp(name, "Mob")) return (Il2CppClass *)&k_mob;
    if (!strcmp(name, "AIAction_Attack")) return (Il2CppClass *)&k_attack;
    if (!strcmp(name, "AIBehaviour")) return (Il2CppClass *)&k_aib;
    if (!strcmp(name, "NetworkBehaviour")) return (Il2CppClass *)&k_nb;
    return NULL;
}
int wl3_list_field_layout_ok(Il2CppClass *owner, const char *field) { return layout_ok && owner == (Il2CppClass *)&k_aib && !strcmp(field, "actions"); }
static Il2CppClass *fake_class_of(Il2CppObject *o) {
    switch (((fobj *)o)->kind) {
    case K_PC: return (Il2CppClass *)&k_pc;
    case K_NPC: return (Il2CppClass *)&k_mob;
    case K_ATTACK: return (Il2CppClass *)&k_attack;
    default: return (Il2CppClass *)&k_other;
    }
}
static bool fake_assignable(Il2CppClass *to, Il2CppClass *from) { return to == from || (to == (Il2CppClass *)&k_mob && from == (Il2CppClass *)&k_pc); }
static int m_netid, m_attacking, m_active_ai;
static const MethodInfo *fake_virtual(void *o, const MethodInfo *m) { return o ? m : NULL; }
FARPROC wl3_il2cpp_export(const char *name) {
    if (!strcmp(name, "il2cpp_object_get_class")) return (FARPROC)fake_class_of;
    if (!strcmp(name, "il2cpp_class_is_assignable_from")) return (FARPROC)fake_assignable;
    if (!strcmp(name, "il2cpp_object_get_virtual_method")) return (FARPROC)fake_virtual;
    return NULL;
}
const MethodInfo *wl3_method(Il2CppClass *k, const char *name, int argc) {
    (void)k;
    (void)argc;
    return !strcmp(name, "get_netId") ? (const MethodInfo *)&m_netid : NULL;
}
const MethodInfo *wl3_ui_method_rva(Il2CppClass *k, const char *name, DWORD rva) {
    if (k != (Il2CppClass *)&k_mob) return NULL;
    if (!strcmp(name, "IsCurrentlyAttacking") && rva == 0x826AD0) return (const MethodInfo *)&m_attacking;
    if (!strcmp(name, "GetActiveAI") && rva == 0x81F350) return (const MethodInfo *)&m_active_ai;
    return NULL;
}
static bool boxed_attacking;
int wl3_ui_invoke_checked(const MethodInfo *m, void *object, void **args, void **result) {
    fobj *o = (fobj *)object;
    (void)args;
    *result = NULL;
    if (!o) return 0;
    if (m == (const MethodInfo *)&m_netid) *result = &o->net;
    else if (m == (const MethodInfo *)&m_attacking) {
        boxed_attacking = attacking_now;
        *result = &boxed_attacking;
    } else if (m == (const MethodInfo *)&m_active_ai) *result = o == pc_a.mob ? pc_a.ai : o == npc_b.mob ? npc_b.ai : NULL;
    return *result != NULL;
}
void *wl3_ui_unbox(void *o) { return o; }
static wl3_ms_command_observer command_observer;
static wl3_prepare_charge_observer prepare_observer;
bool wl3_move_sync_set_command_observer(wl3_ms_command_observer o) {
    if (o && !command_observer_free) return false;
    command_observer = o;
    return true;
}
static void (*session_observer)(void);
bool wl3_players_observe_sessions(void (*o)(void)) {
    if (!sessions_free) return false;
    session_observer = o;
    return true;
}
bool wl3_combat_prepare_set_charge_observer(wl3_prepare_charge_observer o) {
    if (o && !observer_free) return false;
    prepare_observer = o;
    return true;
}
bool wl3_move_sync_query(uint32_t net, wl3_ms_info *out) {
    memset(out, 0, sizeof(*out));
    out->known = net == 21;
    out->count = query_count;
    return out->known;
}
static HMODULE self;
DWORD wl3_rva_of(const void *address) {
    MEMORY_BASIC_INFORMATION mbi;
    if (!address || !VirtualQuery(address, &mbi, sizeof(mbi)) || mbi.AllocationBase != (void *)self) return 0;
    return (DWORD)((uintptr_t)address - (uintptr_t)self);
}

/* combat_move_sync's command call: the RPC body, which queues new_listed into the active AI's list. */
struct wl3_ms_command_call {
    character_fake *c;
    fobj *queue;
    bool ran;
    int bodies;
};
static void list_put(character_fake *c, fobj *const *actions, int n) {
    for (int i = 0; i < n; ++i) F(void *, c->items, ARRAY_DATA + (size_t)i * sizeof(void *)) = actions[i];
    F(int, c->list, LIST_SIZE) = n;
}
void wl3_move_sync_run_command(wl3_ms_command_call *call) {
    if (call->ran) return;
    call->ran = true;
    ++call->bodies;
    if (call->queue) list_put(call->c, &call->queue, 1); /* AIBehaviour_Base.CommandAbilityAttack clears the list, then adds the attack */
}
static int command(character_fake *c, uint32_t count, fobj *attack) {
    wl3_ms_command_call call = {c, attack, false, 0};
    if (command_observer) command_observer(c->mob, c->mob->net, count, "RpcCommandAttack", &call);
    wl3_move_sync_run_command(&call);
    return call.bodies;
}

/* AIAction_Attack.IsComplete and Shutdown as the base game runs them: a Pc's charge goes through combat_prepare. */
static bool complete_returns, complete_charges;
static int completes, shutdowns, frees;
static bool complete_stub(void *attack, const MethodInfo *m) {
    fobj *mob = F(fobj *, attack, ACTION_MOB);
    (void)m;
    ++completes;
    if (complete_returns && complete_charges && prepare_observer) {
        wl3_prepare_charge c = {F(int, attack, ATTACK_AP), F(int, attack, ATTACK_AP), F(int, mob, MOB_AP), F(int, mob, MOB_AP) - F(int, attack, ATTACK_AP),
                                F(bool, mob, PC_FREE_ATTACK), false};
        F(int, mob, MOB_AP) = c.ap_after;
        prepare_observer(mob, &c);
        F(bool, mob, PC_FREE_ATTACK) = false;
    }
    return complete_returns;
}
static void shutdown_stub(void *attack, const MethodInfo *m) {
    (void)attack;
    (void)m;
    ++shutdowns;
}
static void free_stub(void *pc, void *reader, const MethodInfo *m) {
    (void)reader;
    (void)m;
    ++frees;
    F(bool, pc, PC_FREE_ATTACK) = true;
}
static uint32_t fake_frames[REMOVERS];
static size_t fake_nframes;
static size_t fake_removers(uint32_t *out, size_t max) {
    size_t n = fake_nframes < max ? fake_nframes : max;
    memcpy(out, fake_frames, n * sizeof(*out));
    return n;
}

static void character_make(character_fake *c, int kind, uint32_t net) {
    c->mob = obj(kind);
    c->mob->net = net;
    c->ai = obj(K_AI);
    c->list = obj(K_LIST);
    c->items = obj(K_ITEMS);
    F(void *, c->ai, AIB_ACTIONS) = c->list;
    F(void *, c->list, LIST_ITEMS) = c->items;
    F(size_t, c->items, ARRAY_LENGTH) = 8;
    F(bool, c->mob, MOB_IN_COMBAT) = true;
    F(int, c->mob, MOB_AP) = 6;
}
static fobj *attack_of(character_fake *c, int cost, fobj *target) {
    fobj *a = obj(K_ATTACK);
    F(void *, a, ACTION_MOB) = c->mob;
    F(int, a, ATTACK_AP) = cost;
    F(void *, a, ATTACK_TARGET) = target;
    return a;
}
static void reset(const char *name) {
    scenario = name;
    used = 0;
    memset(&book, 0, sizeof(book));
    memset(&rate, 0, sizeof(rate));
    memset(&rare_rate, 0, sizeof(rare_rate));
    log_text[0] = 0;
    lines = completes = shutdowns = frees = 0;
    feature_on = layout_ok = observer_free = command_observer_free = sessions_free = classes_bound = true;
    attacking_now = false;
    complete_returns = complete_charges = false;
    completing_attack = NULL;
    query_count = 3;
    character_make(&pc_a, K_PC, 21);
    character_make(&npc_b, K_NPC, 61);
    npc_target = npc_b.mob;
    complete_original = complete_stub;
    shutdown_original = shutdown_stub;
    free_original = free_stub;
    remover_frames = fake_removers;
    fake_nframes = 0;
    CHECK(post() == 1);
}
static bool completes_now(fobj *attack) { return complete_detour(attack, NULL); }

static void test_command(void) {
    fobj *a, *path;
    reset("command: an attack queued by the body, read after it ran once");
    path = obj(K_PATH);
    list_put(&pc_a, &path, 1);
    F(bool, pc_a.mob, PC_FREE_ATTACK) = true;
    a = attack_of(&pc_a, 0, npc_target);
    F(bool, a, ACTION_LUCKY) = true;
    CHECK(command(&pc_a, 3, a) == 1 && F(int, pc_a.list, LIST_SIZE) == 1);
    CHECK(logged("ap_trace: net=21 rpc count 3 RpcCommandAttack queued an attack (cost 0, lucky 1, target net=61 state 0): nextAttackFree 1, AP 6, "
                 "attacking before 0"));
    CHECK(wl3_apt_find(&book, (uintptr_t)a) && wl3_apt_find(&book, (uintptr_t)a)->commanded && wl3_apt_find(&book, (uintptr_t)a)->rpc_count == 3);
    reset("command: a stale entry at the new attack's address (an attack that never reached Shutdown) starts clean");
    a = attack_of(&pc_a, 4, npc_target);
    {
        wl3_apt_attack *stale = wl3_apt_track(&book, (uintptr_t)a, 99, 40);
        stale->activated = stale->completed = stale->charged = true;
    }
    (void)command(&pc_a, 5, a);
    CHECK(wl3_apt_find(&book, (uintptr_t)a) && wl3_apt_find(&book, (uintptr_t)a)->net == 21 && wl3_apt_find(&book, (uintptr_t)a)->rpc_count == 5 &&
          wl3_apt_find(&book, (uintptr_t)a)->commanded && !wl3_apt_find(&book, (uintptr_t)a)->activated &&
          !wl3_apt_find(&book, (uintptr_t)a)->completed);
    F(bool, a, ACTION_ACTIVE) = true;
    (void)completes_now(a);
    CHECK(logged("ap_trace: net=21 rpc count 5 attack active"));
    reset("command: dropped as already attacking");
    attacking_now = true;
    CHECK(command(&pc_a, 4, NULL) == 1 && logged("ap_trace: net=21 rpc count 4 RpcCommandAttack dropped as already attacking: nextAttackFree 0, AP 6, attacking before 1"));
    reset("command: none queued");
    CHECK(command(&pc_a, 5, NULL) == 1 && logged("rpc count 5 RpcCommandAttack queued no attack: nextAttackFree 0, AP 6, attacking before 0"));
    reset("command: the target's state, -1 for one that isn't a mob");
    F(unsigned char, npc_target, MOB_STATE) = 2;
    (void)command(&pc_a, 6, attack_of(&pc_a, 4, npc_target));
    CHECK(logged("(cost 4, lucky 0, target net=61 state 2)"));
    {
        fobj *door = obj(K_PATH);
        door->net = 77;
        (void)command(&pc_a, 7, attack_of(&pc_a, 4, door));
        CHECK(logged("(cost 4, lucky 0, target net=77 state -1)"));
    }
    reset("command: an NPC, a Pc out of a fight, or inactive: the body runs once, nothing logged");
    CHECK(command(&npc_b, 1, attack_of(&npc_b, 3, pc_a.mob)) == 1);
    F(bool, pc_a.mob, MOB_IN_COMBAT) = false;
    CHECK(command(&pc_a, 1, attack_of(&pc_a, 3, npc_target)) == 1);
    F(bool, pc_a.mob, MOB_IN_COMBAT) = true;
    feature_on = false;
    CHECK(command(&pc_a, 1, attack_of(&pc_a, 3, npc_target)) == 1);
    CHECK(lines == 1 && logged("ap_trace ready"));
}
static void test_attack(void) {
    fobj *a;
    reset("attack: the activation, read once at the first IsComplete with bActive set");
    a = attack_of(&pc_a, 4, npc_target);
    (void)command(&pc_a, 3, a);
    lines = 0;
    CHECK(!completes_now(a) && completes == 1 && lines == 0); /* not active yet */
    F(bool, a, ACTION_ACTIVE) = true;
    F(bool, pc_a.mob, PC_FREE_ATTACK) = true;
    CHECK(!completes_now(a) && !completes_now(a) && completes == 3 && lines == 1);
    CHECK(logged("ap_trace: net=21 rpc count 3 attack active: target net=61 state 0, skipInvalidAttack 0, cost 4, lucky 0, nextAttackFree 1, AP 6"));
    scenario = "attack: the charge inside IsComplete, then no completion line";
    complete_returns = complete_charges = true;
    CHECK(completes_now(a) && lines == 2 && F(int, pc_a.mob, MOB_AP) == 2);
    CHECK(logged("ap_trace: net=21 rpc count 3 attack charged: AP 6 -> 2, cost 4 (asked 4), nextAttackFree 1 before its clear"));
    CHECK(wl3_apt_find(&book, (uintptr_t)a)->completed && wl3_apt_find(&book, (uintptr_t)a)->charged && completing_attack == NULL);
    scenario = "attack: its Shutdown after completing is silent and leaves the book";
    fake_frames[0] = 0xEBE100u;
    fake_nframes = 1;
    shutdown_detour(a, NULL);
    CHECK(shutdowns == 1 && lines == 2 && wl3_apt_find(&book, (uintptr_t)a) == NULL);

    reset("attack: an invalid attack completes uncharged with its free attack kept");
    a = attack_of(&pc_a, 4, npc_target);
    F(bool, a, ACTION_ACTIVE) = F(bool, a, ATTACK_SKIP_INVALID) = true;
    F(unsigned char, npc_target, MOB_STATE) = 1;
    F(bool, pc_a.mob, PC_FREE_ATTACK) = true;
    complete_returns = true;
    CHECK(completes_now(a));
    CHECK(logged("ap_trace: net=21 rpc count 3 attack active: target net=61 state 1, skipInvalidAttack 1, cost 4"));
    CHECK(logged("ap_trace: net=21 rpc count 3 attack complete: skipped as invalid, no charge and the free attack kept (cost 4, nextAttackFree 1, AP 6)"));
    reset("attack: a lucky one completes uncharged");
    a = attack_of(&pc_a, 4, npc_target);
    F(bool, a, ACTION_ACTIVE) = F(bool, a, ACTION_LUCKY) = true;
    complete_returns = true;
    query_count = 9;
    CHECK(completes_now(a) && logged("rpc count 9 attack complete: a lucky action, no charge (cost 4"));

    reset("attack: one removed before completing names the functions that removed it");
    a = attack_of(&pc_a, 4, npc_target);
    (void)command(&pc_a, 3, a);
    F(bool, a, ACTION_ACTIVE) = true;
    (void)completes_now(a);
    fake_frames[0] = 0xEBE5C0u;
    fake_frames[1] = 0xEBF050u;
    fake_frames[2] = 0x93D9F0u;
    fake_nframes = 3;
    query_count = 4;
    shutdown_detour(a, NULL);
    CHECK(shutdowns == 1 && wl3_apt_find(&book, (uintptr_t)a) == NULL);
    CHECK(logged("ap_trace: net=21 rpc count 3 attack left its list without completing (seen at its command, active, started 0, skipInvalidAttack 0, "
                 "cost 4; rpc count now 4, AP 6): removed by AIBehaviour_Base.Clear < AIBehaviour_Base.CommandAbilityAttack < 0x93D9F0"));
    scenario = "attack: one never seen, and one with no game frame";
    a = attack_of(&pc_a, 2, npc_target);
    fake_nframes = 0;
    shutdown_detour(a, NULL);
    CHECK(logged("ap_trace: net=21 rpc count 4 attack left its list without completing (not seen at a command, never active, started 0, "
                 "skipInvalidAttack 0, cost 2; rpc count now 4, AP 6): removed by ?"));
    scenario = "attack: out of a fight it leaves the book silently; an NPC's and inactive are only the base calls";
    a = attack_of(&pc_a, 2, npc_target);
    (void)command(&pc_a, 5, a);
    F(bool, pc_a.mob, MOB_IN_COMBAT) = false;
    lines = 0;
    shutdown_detour(a, NULL);
    CHECK(lines == 0 && wl3_apt_find(&book, (uintptr_t)a) == NULL);
    a = attack_of(&npc_b, 2, pc_a.mob);
    F(bool, a, ACTION_ACTIVE) = true;
    complete_returns = complete_charges = true;
    CHECK(completes_now(a) && lines == 0 && wl3_apt_find(&book, (uintptr_t)a) == NULL);
    shutdown_detour(a, NULL);
    feature_on = false;
    F(bool, pc_a.mob, MOB_IN_COMBAT) = true;
    a = attack_of(&pc_a, 2, npc_target);
    F(bool, a, ACTION_ACTIVE) = true;
    CHECK(completes_now(a) && lines == 0);
    shutdown_detour(a, NULL);
    CHECK(lines == 0 && shutdowns == 5);

    reset("attack: a charge outside an IsComplete, or of another character, isn't the attack's");
    {
        wl3_prepare_charge c = {2, 2, 6, 4, false, false};
        prepare_observer(pc_a.mob, &c);
        a = attack_of(&npc_b, 2, pc_a.mob);
        completing_attack = a;
        prepare_observer(pc_a.mob, &c);
        completing_attack = NULL;
        CHECK(lines == 1);
    }
}
static void test_free(void) {
    reset("free attack: the RPC's arrival on a Pc in a fight");
    free_detour(pc_a.mob, NULL, NULL);
    CHECK(frees == 1 && logged("ap_trace: net=21 rpc count 3 Pc.RpcPerkGiveFreeNextAttack arrived: nextAttackFree 0 -> 1, AP 6"));
    free_detour(pc_a.mob, NULL, NULL);
    CHECK(frees == 2 && logged("nextAttackFree 1 -> 1"));
    F(bool, pc_a.mob, MOB_IN_COMBAT) = false;
    lines = 0;
    free_detour(pc_a.mob, NULL, NULL);
    feature_on = false;
    F(bool, pc_a.mob, MOB_IN_COMBAT) = true;
    free_detour(pc_a.mob, NULL, NULL);
    CHECK(frees == 4 && lines == 0);
}
static void test_post(void) {
    reset("post: binds and registers both observers and the session observer");
    CHECK(command_observer == command_seen && prepare_observer == charge_seen && session_observer == session_changed && pc_class == (Il2CppClass *)&k_pc &&
          attacking_m && active_ai_m);
    scenario = "post: a missing binding, the list's layout or a taken charge observer leaves it off";
    classes_bound = false;
    CHECK(post() == 0 && logged("ap_trace post_init FAIL: binding"));
    classes_bound = true;
    layout_ok = false;
    CHECK(post() == 0 && logged("AIBehaviour.actions layout unexpected"));
    layout_ok = true;
    observer_free = false;
    CHECK(post() == 0 && logged("combat_prepare's charge observer is taken"));
    observer_free = true;
    command_observer_free = false;
    prepare_observer = NULL;
    CHECK(post() == 0 && logged("ap_trace post_init FAIL: combat_move_sync's command observer is taken") && prepare_observer == NULL);
    command_observer_free = true;
    sessions_free = false;
    command_observer = NULL;
    CHECK(post() == 0 && logged("ap_trace post_init FAIL: no room for a session observer") && prepare_observer == NULL && command_observer == NULL);
    sessions_free = true;
    CHECK(ap_trace.flags == 0 && WL3_COUNT(deps) == 3 && !strcmp(deps[1], "combat_prepare") && !strcmp(deps[2], "combat_move_sync"));
    reset("post: the rate limit, the rare lines under their own");
    lines = 0;
    for (int i = 0; i < 40; ++i) free_detour(pc_a.mob, NULL, NULL);
    CHECK(lines == (int)WL3_TURNLOG_BURST);
    reset("post: the attack lines used up, an early removal is still logged");
    for (unsigned i = 0; i < WL3_TURNLOG_BURST; ++i) (void)line(&rate, "attack");
    CHECK(!line(&rate, "attack"));
    shutdown_detour(attack_of(&pc_a, 2, npc_target), NULL);
    CHECK(logged("attack left its list without completing"));
    reset("post: a session change empties the book and starts the limiters afresh, after reporting what they suppressed");
    (void)command(&pc_a, 3, attack_of(&pc_a, 2, npc_target));
    for (int i = 0; i < 40; ++i) (void)line(&rare_rate, "rare");
    CHECK(rare_rate.suppressed > 0);
    {
        char text[96];
        snprintf(text, sizeof(text), "ap_trace: %u rare lines were dropped by the rate limit before the session changed", rare_rate.suppressed);
        session_observer();
        CHECK(logged(text));
    }
    CHECK(rare_rate.suppressed == 0 && !rare_rate.primed && !rate.primed);
    for (size_t i = 0; i < WL3_APT_ATTACKS; ++i) CHECK(book.a[i].action == 0);
}
static __declspec(noinline) int probe(int x) {
    char buf[64];
    snprintf(buf, sizeof(buf), "%d", x);
    return (int)strlen(buf);
}
static void test_chained_unwind(void) {
    static uint32_t space[64];
    unsigned char *base = (unsigned char *)space, *own = base, *middle = base + 0x10, *last = base + 0x30;
    RUNTIME_FUNCTION f, *got;
    scenario = "frame entry: a chunk's chained unwind info leads to its function's own entry";
    memset(space, 0, sizeof(space));
    own[0] = 1; /* version 1, no flags: the function's own */
    middle[0] = 1 | 4 << 3; /* UNW_FLAG_CHAININFO */
    middle[2] = 3; /* three codes, padded to four */
    f.BeginAddress = 0x1000;
    f.EndAddress = 0x1100;
    f.UnwindData = 0x00;
    memcpy(middle + 4 + 4 * 2, &f, sizeof(f));
    last[0] = 1 | 4 << 3;
    last[2] = 2; /* two codes */
    f.BeginAddress = 0x2000;
    f.EndAddress = 0x2080;
    f.UnwindData = 0x10;
    memcpy(last + 4 + 2 * 2, &f, sizeof(f));
    f.BeginAddress = 0x3000;
    f.EndAddress = 0x3040;
    f.UnwindData = 0x30;
    got = primary_entry((DWORD64)(uintptr_t)base, &f);
    CHECK(got && got->BeginAddress == 0x1000 && got->EndAddress == 0x1100);
    f.UnwindData = 0x10;
    CHECK(primary_entry((DWORD64)(uintptr_t)base, &f)->BeginAddress == 0x1000);
    f.UnwindData = 0x00;
    CHECK(primary_entry((DWORD64)(uintptr_t)base, &f) == &f); /* no chain: the entry itself */
}
static void test_frame_entry(void) {
    scenario = "frame entry: a frame inside a function maps to its entry";
    self = GetModuleHandleA(NULL);
    CHECK(probe(12345) == 5);
    CHECK(frame_entry_of((unsigned char *)probe + 6) == wl3_rva_of((const void *)probe) && wl3_rva_of((const void *)probe) != 0);
    CHECK(frame_entry_of((void *)GetProcAddress(GetModuleHandleA("kernel32.dll"), "GetTickCount64")) == 0); /* outside the image */
}

/* ---- the image ---- */
static unsigned char image[0x6000000];
static size_t image_size;
typedef struct {
    uint32_t va, vsize, raw_size, raw, flags;
} section;
static section sections[32];
static uint16_t nsections;
static uint32_t pdata_rva, pdata_size;
static bool load(const char *path) {
    FILE *f = path ? fopen(path, "rb") : NULL;
    uint32_t pe;
    uint16_t optional;
    if (!f) return false;
    image_size = fread(image, 1, sizeof(image), f);
    fclose(f);
    if (image_size < 0x1000 || image_size >= sizeof(image)) return false;
    memcpy(&pe, image + 0x3c, 4);
    memcpy(&nsections, image + pe + 6, 2);
    memcpy(&optional, image + pe + 20, 2);
    memcpy(&pdata_rva, image + pe + 24 + 112 + 3 * 8, 4); /* IMAGE_DIRECTORY_ENTRY_EXCEPTION, PE32+ */
    memcpy(&pdata_size, image + pe + 24 + 112 + 3 * 8 + 4, 4);
    for (uint16_t i = 0; i < nsections && i < 32; ++i) {
        const unsigned char *s = image + pe + 24 + optional + 40u * i;
        memcpy(&sections[i].vsize, s + 8, 4);
        memcpy(&sections[i].va, s + 12, 4);
        memcpy(&sections[i].raw_size, s + 16, 4);
        memcpy(&sections[i].raw, s + 20, 4);
        memcpy(&sections[i].flags, s + 36, 4);
    }
    return true;
}
static const unsigned char *at_rva(uint32_t rva) {
    for (uint16_t i = 0; i < nsections; ++i)
        if (rva >= sections[i].va && rva < sections[i].va + sections[i].raw_size) return image + sections[i].raw + (rva - sections[i].va);
    return NULL;
}
/* The .pdata entry holding rva, NULL for none: its BeginAddress, EndAddress and UnwindData. */
static const uint32_t *pdata_at(uint32_t rva) {
    const uint32_t *t = (const uint32_t *)at_rva(pdata_rva);
    size_t lo = 0, hi = pdata_size / 12u;
    while (t && lo < hi) {
        size_t mid = lo + (hi - lo) / 2;
        if (rva < t[mid * 3]) hi = mid;
        else if (rva >= t[mid * 3 + 1]) lo = mid + 1;
        else return t + mid * 3;
    }
    return NULL;
}
static void test_image(const char *dll, const char *methods) {
    scenario = "image: each hook's window matches once in the executable sections";
    CHECK(load(dll));
    if (!image_size) return;
    for (size_t k = 0; k < WL3_COUNT(hooks); ++k) {
        const wl3_site *s = &hooks[k].site;
        const unsigned char *p = at_rva(s->rva);
        unsigned matches = 0;
        CHECK(p && !memcmp(p, s->expected, s->length) && hooks[k].stolen >= 5 && hooks[k].stolen < s->length && !s->fixup_count);
        CHECK(pdata_at(s->rva) && pdata_at(s->rva)[0] == s->rva); /* a function's entry */
        for (uint16_t i = 0; i < nsections; ++i)
            if (sections[i].flags & 0x20000000u)
                for (size_t q = sections[i].raw; q + s->length <= sections[i].raw + sections[i].raw_size; ++q)
                    matches += image[q] == s->expected[0] && !memcmp(image + q, s->expected, s->length);
        CHECK(matches == 1);
    }
    scenario = "image: AIAction.DoShutdown tail-jumps into Shutdown, and its five callers are named frames";
    {
        static const unsigned char tail[] = {0x48, 0x83, 0xc4, 0x20, 0x5b, 0x48, 0xff, 0xa0, 0xd0, 0x01, 0x00, 0x00}; /* add rsp,20h; pop rbx; jmp [rax+1D0h] */
        static const uint32_t calls[] = {0xEBE1E8u, 0xEBE6DBu, 0xEC586Bu, 0xEC5EFBu, 0x1164A18u};
        const unsigned char *p = at_rva(0xEB3CDCu);
        CHECK(p && !memcmp(p, tail, sizeof(tail)));
        for (size_t i = 0; i < WL3_COUNT(calls); ++i) {
            const unsigned char *c = at_rva(calls[i]);
            const uint32_t *f = pdata_at(calls[i]);
            int32_t rel = 0;
            if (c) memcpy(&rel, c + 1, 4);
            CHECK(c && c[0] == 0xE8 && calls[i] + 5u + (uint32_t)rel == 0xEB3C10u && f && wl3_apt_frame_name(f[0]) != NULL);
        }
    }
    scenario = "image: every named frame is a function's entry with re/allmethods.tsv's name";
    {
        FILE *f = methods ? fopen(methods, "rb") : NULL;
        static char tsv[0x4000000];
        size_t n = f ? fread(tsv, 1, sizeof(tsv) - 1, f) : 0;
        if (f) fclose(f);
        tsv[n] = 0;
        CHECK(n > 0);
        for (size_t i = 0; i < wl3_apt_frame_count; ++i) {
            char want[160], name[128];
            const char *dot = strchr(wl3_apt_frames[i].name, '.');
            const uint32_t *pd = pdata_at(wl3_apt_frames[i].rva);
            CHECK(i == 0 || wl3_apt_frames[i - 1].rva < wl3_apt_frames[i].rva);
            CHECK(pd && pd[0] == wl3_apt_frames[i].rva);
            if (!dot) {
                CHECK(dot != NULL);
                continue;
            }
            snprintf(name, sizeof(name), "%.*s$$%s", (int)(dot - wl3_apt_frames[i].name), wl3_apt_frames[i].name, dot + 1);
            snprintf(want, sizeof(want), "\n%x\t%s\t", (unsigned)wl3_apt_frames[i].rva, name);
            CHECK(n && strstr(tsv, want) != NULL);
        }
    }
}

int main(int argc, char **argv) {
    static char beside[MAX_PATH];
    const char *methods = argc > 2 ? argv[2] : NULL;
    if (!methods && argc > 1 && strlen(argv[1]) < sizeof(beside)) {
        char *cut, *slash;
        strcpy_s(beside, sizeof(beside), argv[1]);
        cut = strrchr(beside, '\\');
        slash = strrchr(beside, '/');
        if (slash > cut) cut = slash;
        if (cut && (size_t)(cut + 1 - beside) + sizeof("allmethods.tsv") <= sizeof(beside)) {
            strcpy_s(cut + 1, sizeof(beside) - (size_t)(cut + 1 - beside), "allmethods.tsv");
            methods = beside;
        }
    }
    self = GetModuleHandleA(NULL);
    test_book();
    test_rules();
    test_command();
    test_attack();
    test_free();
    test_post();
    test_frame_entry();
    test_chained_unwind();
    test_image(argc > 1 ? argv[1] : NULL, methods);
    if (failures) {
        printf("FAIL ap_trace: %d of %d checks\n", failures, checks);
        return 1;
    }
    printf("PASS ap_trace (%d checks): the attack book (once per attack, the one made longest ago gives way, freed entries reused), "
           "outcomes, verdicts and the remover frames' text; an attack command's body run once with its queued attack (a stale entry at its "
           "address started clean), a drop as already attacking or none; the activation once with its target's state and "
           "skipInvalidAttack, the charge inside IsComplete, an uncharged completion (invalid, lucky), a removal before completing with the "
           "functions that removed it; the free attack's arrival; only Pcs in a fight, rate-limited with the rare lines under their own "
           "limiter; a session change empties the book; post-init, a taken observer refused; a frame maps to its function's entry, through "
           "chained unwind info; the windows, DoShutdown's tail jump and callers, and every named frame against the image and "
           "re/allmethods.tsv\n",
           checks);
    return 0;
}
