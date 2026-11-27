/* mob_destroy_finish: the route and the lines, then the real entry hooks and call stub around models of Npc.OnDestroy and
 * Pc.OnDestroy (the patched Mob.OnDestroy call, then each one's later steps), of il2cpp_runtime_invoke's catch, of the raise
 * and of Unity's handler around OnDestroy, with the feature off and on; then post_init's checks, and the sites against
 * GameAssembly.dll (the first argument), mapped without running it. */
#include <windows.h>
#include "../src/features/mob_destroy_finish.c"
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>

static const char *scenario;
static int checks, failures;
#define CHECK(expr)                                                                                                       \
    do {                                                                                                                  \
        ++checks;                                                                                                         \
        if (!(expr)) {                                                                                                    \
            printf("FAIL mob_destroy_finish %s: %s (line %d)\n", scenario, #expr, __LINE__);                             \
            ++failures;                                                                                                   \
        }                                                                                                                 \
    } while (0)

/* A managed throw in the models: an SEH exception carrying the exception object, as IL2CPP's C++ throw carries it. */
#define MANAGED_THROW 0xE04D5448u
#define MOBS ((int)WL3_MDF_LOG_LIMIT + 2)
#define NPC_DESTROY_RVA 0x94E330u
#define PC_DESTROY_RVA 0x7F5A20u
#define NPC_DETECTION_DESTROYED_RVA 0xB67690u
#define NPC_UNSUBSCRIBE_RVA 0x952A60u
#define PC_HOVER_CIRCLE_RVA 0x7FF8E0u
#define FIRST_NET 800u
static const unsigned char load_npc_detection[] = {0x48, 0x8b, 0x8b, 0x48, 0x05, 0x00, 0x00};

typedef struct {
    char text[64];
} fstring;
typedef struct {
    unsigned char raw[0x40];
} fidentity;
typedef struct {
    Il2CppClass *klass;
} fexception;
typedef struct fmob {
    unsigned char raw[0x600];
    wl3_mdf_kind kind;
    fstring name, uid;
    fidentity identity;
    bool throws, tail_throws, destroyed;
    fexception mob_exception, tail_exception;
    struct fmob *destroys;
} fmob;

static char nre_class[] = "NullReferenceException", other_class[] = "InvalidOperationException";
static fmob mobs[MOBS];

typedef struct {
    fmob *items[MOBS];
    int count;
} roster;
static roster npc_handlers, detection_handlers, game_npcs, pc_handlers, game_pcs;
static int mob_runs, tail_runs, invokes, name_reads, raises, handles_live, handles_in_tail, handles_at_raise, logs, unity_caught;
static fexception *unity_exception, *unity_first;
static char last_log[640], prev_log[640], first_log[640];

static void add(roster *r, fmob *n) { r->items[r->count++] = n; }
static bool has(const roster *r, const fmob *n) {
    for (int i = 0; i < r->count; ++i)
        if (r->items[i] == n) return true;
    return false;
}
static void drop(roster *r, const fmob *n) {
    for (int i = 0; i < r->count; ++i)
        if (r->items[i] == n) {
            r->items[i] = r->items[--r->count];
            return;
        }
}
static int destroyed_in(const roster *r) {
    int n = 0;
    for (int i = 0; i < r->count; ++i)
        if (r->items[i]->destroyed) ++n;
    return n;
}
/* A destroyed NPC's conversation handlers raise (get_gameObject); what a destroyed PC's handlers do is unread, so a PC
 * still subscribed is counted apart. */
static int conversation_nres(void) { return destroyed_in(&npc_handlers); }
static int subscribed_destroyed_pcs(void) { return destroyed_in(&pc_handlers); }

static bool active;
int wl3_feature_active(const wl3_feature *f) { return f == &mob_destroy_finish && active; }
void wl3_log(const char *fmt, ...) {
    va_list a;
    memcpy(prev_log, last_log, sizeof(prev_log));
    va_start(a, fmt);
    vsnprintf(last_log, sizeof(last_log), fmt, a);
    va_end(a);
    if (!logs) memcpy(first_log, last_log, sizeof(first_log));
    ++logs;
}
uint32_t wl3_gc_handle(Il2CppObject *o, int pinned) {
    (void)pinned;
    if (!o) return 0;
    ++handles_live;
    return 1u;
}
void wl3_gc_free(uint32_t h) {
    if (h) --handles_live;
}
static void raise_managed(fexception *e) {
    ULONG_PTR info[1];
    info[0] = (ULONG_PTR)e;
    RaiseException(MANAGED_THROW, 0, 1, info);
}
static int managed(EXCEPTION_POINTERS *p, fexception **out) {
    if (p->ExceptionRecord->ExceptionCode != MANAGED_THROW) return EXCEPTION_CONTINUE_SEARCH;
    *out = (fexception *)p->ExceptionRecord->ExceptionInformation[0];
    return EXCEPTION_EXECUTE_HANDLER;
}

static void unity_destroy(fmob *n);
static void model_mob_destroy(void *self, const MethodInfo *m) {
    fmob *n = self;
    (void)m;
    ++mob_runs;
    if (n->destroys) unity_destroy(n->destroys);
    if (n->throws) raise_managed(&n->mob_exception);
}
static void model_npc_destroy(void *self, const MethodInfo *m) {
    fmob *n = self;
    (void)m;
    mob_destroy_call(n, NULL);
    handles_in_tail = handles_live;
    drop(&detection_handlers, n);
    drop(&npc_handlers, n);
    if (n->tail_throws) raise_managed(&n->tail_exception);
    drop(&game_npcs, n);
    ++tail_runs;
}
static void model_pc_destroy(void *self, const MethodInfo *m) {
    fmob *n = self;
    (void)m;
    mob_destroy_call(n, NULL);
    handles_in_tail = handles_live;
    drop(&pc_handlers, n);
    if (n->tail_throws) raise_managed(&n->tail_exception);
    drop(&game_pcs, n);
    ++tail_runs;
}
/* Unity's call of OnDestroy logs an exception that leaves it and goes on destroying the object. */
static void unity_destroy(fmob *n) {
    fexception *caught = NULL;
    __try {
        if (n->kind == WL3_MDF_PC) pc_destroy_detour(n, NULL);
        else npc_destroy_detour(n, NULL);
    } __except (managed(GetExceptionInformation(), &caught)) {
        if (!unity_caught++) unity_first = caught;
        unity_exception = caught;
    }
    n->destroyed = true;
}

typedef struct {
    void *code;
} fake_method;
static fake_method mob_method = {(void *)model_mob_destroy}, name_method;
static char mob_class, object_class_token;
static Il2CppObject *fake_invoke(const MethodInfo *m, void *o, void **args, Il2CppObject **exc) {
    fexception *caught = NULL;
    (void)args;
    ++invokes;
    *exc = NULL;
    __try {
        ((destroy_fn)wl3_method_pointer(m))(o, m);
    } __except (managed(GetExceptionInformation(), &caught)) {
        *exc = (Il2CppObject *)caught;
    }
    return NULL;
}
static void fake_raise(Il2CppObject *e) {
    ++raises;
    handles_at_raise = handles_live;
    raise_managed((fexception *)e);
}
static Il2CppClass *fake_object_class(Il2CppObject *o) { return o ? ((fexception *)o)->klass : NULL; }
static const char *fake_class_name(Il2CppClass *c) { return (const char *)c; }

static unsigned char fake_code[0x80];
#define FAKE_RAISE 0x10
#define FAKE_PREPARE 0x40
static void put_rel32(unsigned char *operand, const unsigned char *target) {
    int32_t rel = (int32_t)(target - (operand + 4));
    memcpy(operand, &rel, sizeof(rel));
}
static void fake_raise_path(void) {
    memset(fake_code, 0xcc, sizeof(fake_code));
    memcpy(fake_code, raise_export, sizeof(raise_export));
    put_rel32(fake_code + sizeof(raise_export), fake_code + FAKE_RAISE);
    memcpy(fake_code + FAKE_RAISE, raise_body, sizeof(raise_body));
    put_rel32(fake_code + FAKE_RAISE + sizeof(raise_body), fake_code + FAKE_PREPARE);
    memcpy(fake_code + FAKE_PREPARE, prepare_head, sizeof(prepare_head));
}
void *wl3_rva(DWORD rva) {
    if (rva == EXCEPTION_RAISE_RVA) return fake_code + FAKE_RAISE;
    if (rva == PREPARE_FOR_THROW_RVA) return fake_code + FAKE_PREPARE;
    return (void *)(uintptr_t)(0x180000000ull + rva);
}

static enum { RESOLVE_ALL, NO_MOB, NO_NAME, NO_INVOKE, NO_RAISE, NO_CLASS, NO_CLASS_NAME, RESOLVE_CASES } unresolved;
Il2CppClass *wl3_class(const char *ns, const char *name) {
    if (!*ns && !strcmp(name, "Mob")) return (Il2CppClass *)&mob_class;
    if (!strcmp(ns, "UnityEngine") && !strcmp(name, "Object")) return (Il2CppClass *)&object_class_token;
    return NULL;
}
const MethodInfo *wl3_method(Il2CppClass *c, const char *name, int argc) {
    return c == (Il2CppClass *)&object_class_token && !strcmp(name, "get_name") && !argc && unresolved != NO_NAME ? (const MethodInfo *)&name_method
                                                                                                                 : NULL;
}
const MethodInfo *wl3_ui_method_rva(Il2CppClass *c, const char *name, DWORD rva) {
    return c == (Il2CppClass *)&mob_class && !strcmp(name, "OnDestroy") && rva == MOB_DESTROY_RVA && unresolved != NO_MOB ? (const MethodInfo *)&mob_method
                                                                                                                          : NULL;
}
void *wl3_method_pointer(const MethodInfo *m) { return m ? ((const fake_method *)m)->code : NULL; }
FARPROC wl3_il2cpp_export(const char *name) {
    if (!strcmp(name, "il2cpp_runtime_invoke")) return unresolved == NO_INVOKE ? NULL : (FARPROC)fake_invoke;
    if (!strcmp(name, "il2cpp_raise_exception")) return unresolved == NO_RAISE ? NULL : (FARPROC)(uintptr_t)fake_code;
    if (!strcmp(name, "il2cpp_object_get_class")) return unresolved == NO_CLASS ? NULL : (FARPROC)fake_object_class;
    if (!strcmp(name, "il2cpp_class_get_name")) return unresolved == NO_CLASS_NAME ? NULL : (FARPROC)fake_class_name;
    return NULL;
}
int wl3_ui_invoke_quiet(const MethodInfo *m, void *o, void **args, void **out) {
    (void)args;
    if (m == (const MethodInfo *)&name_method) ++name_reads;
    *out = m == (const MethodInfo *)&name_method && o ? &((fmob *)o)->name : NULL;
    return *out != NULL;
}
void wl3_ui_utf8(void *s, char *out, size_t n) { snprintf(out, n, "%s", s ? ((fstring *)s)->text : ""); }

static fmob *spawn(int i, wl3_mdf_kind kind, const char *name, uint32_t net) {
    fmob *n = &mobs[i];
    void *uid = &n->uid, *identity = &n->identity;
    memset(n, 0, sizeof(*n));
    n->kind = kind;
    n->mob_exception.klass = (Il2CppClass *)nre_class;
    n->tail_exception.klass = (Il2CppClass *)other_class;
    snprintf(n->name.text, sizeof(n->name.text), "%s", name);
    snprintf(n->uid.text, sizeof(n->uid.text), "_ID%04d", i);
    memcpy(n->raw + TARGETABLE_UID, &uid, sizeof(uid));
    memcpy(n->raw + BEHAVIOUR_VIEW, &identity, sizeof(identity));
    memcpy(n->identity.raw + IDENTITY_NET_ID, &net, sizeof(net));
    if (kind == WL3_MDF_PC) {
        add(&pc_handlers, n);
        add(&game_pcs, n);
    } else {
        add(&npc_handlers, n);
        add(&detection_handlers, n);
        add(&game_npcs, n);
    }
    return n;
}
static bool kept_nothing(const fmob *n) {
    return !has(&npc_handlers, n) && !has(&detection_handlers, n) && !has(&game_npcs, n) && !has(&pc_handlers, n) && !has(&game_pcs, n);
}
static bool kept_everything(const fmob *n) {
    return n->kind == WL3_MDF_PC ? has(&pc_handlers, n) && has(&game_pcs, n) : has(&npc_handlers, n) && has(&detection_handlers, n) && has(&game_npcs, n);
}
static void reset(const char *name, bool on) {
    scenario = name;
    memset(&npc_handlers, 0, sizeof(npc_handlers));
    memset(&detection_handlers, 0, sizeof(detection_handlers));
    memset(&game_npcs, 0, sizeof(game_npcs));
    memset(&pc_handlers, 0, sizeof(pc_handlers));
    memset(&game_pcs, 0, sizeof(game_pcs));
    mob_runs = tail_runs = invokes = name_reads = raises = handles_live = handles_in_tail = handles_at_raise = logs = unity_caught = 0;
    unity_exception = unity_first = NULL;
    last_log[0] = prev_log[0] = first_log[0] = 0;
    lines_written = 0;
    current = NULL;
    active = on;
    unresolved = RESOLVE_ALL;
    fake_raise_path();
    CHECK(post() == 1);
    raise_exception = fake_raise;
    npc_destroy_original = model_npc_destroy;
    pc_destroy_original = model_pc_destroy;
    logs = 0;
    first_log[0] = 0;
}

static void rules(void) {
    int a, b;
    char text[512];
    wl3_mdf_line l = {WL3_MDF_NPC, "NullReferenceException", "Merc_Rifle(Clone)", "_IDab12", 507, false};
    size_t n;
    scenario = "rules: Mob.OnDestroy is caught only inside the hook's own OnDestroy for that character";
    CHECK(wl3_mdf_route_for(true, &a, &a) == WL3_MDF_CAUGHT);
    CHECK(wl3_mdf_route_for(false, &a, &a) == WL3_MDF_DIRECT);
    CHECK(wl3_mdf_route_for(true, NULL, &a) == WL3_MDF_DIRECT);
    CHECK(wl3_mdf_route_for(true, &b, &a) == WL3_MDF_DIRECT);
    CHECK(wl3_mdf_route_for(true, NULL, NULL) == WL3_MDF_DIRECT);
    scenario = "rules: the caught line names the character, the exception and its class's steps that still run";
    n = wl3_mdf_format_caught(text, sizeof(text), &l);
    CHECK(n == strlen(text));
    CHECK(!strcmp(text, "NPC \"Merc_Rifle(Clone)\" (uid _IDab12, net 507): Mob.OnDestroy threw a NullReferenceException; Npc.OnDestroy's own steps "
                        "after it run next (NpcDetection.OnNpcDestroyed, UnsubscribeFromNpcEvents, Game.UnregisterNpc), and the exception is raised "
                        "again once they return"));
    l.kind = WL3_MDF_PC;
    l.name = "Nova";
    (void)wl3_mdf_format_caught(text, sizeof(text), &l);
    CHECK(!strcmp(text, "PC \"Nova\" (uid _IDab12, net 507): Mob.OnDestroy threw a NullReferenceException; Pc.OnDestroy's own steps after it run next "
                        "(its event unsubscribes, Game.OnClientUnRegisterPc), and the exception is raised again once they return"));
    scenario = "rules: the replaced line says the caught exception isn't raised again";
    (void)wl3_mdf_format_replaced(text, sizeof(text), &l);
    CHECK(!strcmp(text, "PC \"Nova\" (uid _IDab12, net 507): a later step of Pc.OnDestroy threw too, so the NullReferenceException from Mob.OnDestroy "
                        "isn't raised again; the later step's exception goes on instead"));
    l.kind = WL3_MDF_NPC;
    (void)wl3_mdf_format_replaced(text, sizeof(text), &l);
    CHECK(strstr(text, "NPC \"Nova\"") && strstr(text, "a later step of Npc.OnDestroy threw too"));
    scenario = "rules: a missing name, uid or class is written as ?, and the last line says later ones are dropped";
    l.last = true;
    l.name = "";
    l.uid = NULL;
    l.exception = NULL;
    (void)wl3_mdf_format_caught(text, sizeof(text), &l);
    CHECK(strstr(text, "NPC \"?\" (uid ?, net 507): Mob.OnDestroy threw a ?;"));
    CHECK(strstr(text, "once they return; later lines like this are dropped"));
    (void)wl3_mdf_format_replaced(text, sizeof(text), &l);
    CHECK(strstr(text, "so the ? from Mob.OnDestroy") && strstr(text, "goes on instead; later lines like this are dropped"));
    CHECK(wl3_mdf_format_caught(text, 8, &l) == 7 && strlen(text) == 7 && wl3_mdf_format_caught(text, 0, &l) == 0 && wl3_mdf_format_caught(NULL, 8, &l) == 0);
    CHECK(wl3_mdf_format_replaced(text, 8, &l) == 7 && strlen(text) == 7 && wl3_mdf_format_replaced(NULL, 8, &l) == 0);
}

static void base_game(void) {
    fmob *a;
    reset("base game: an NPC's Mob.OnDestroy that throws skips the rest, and the NPC answers every later conversation event", false);
    a = spawn(0, WL3_MDF_NPC, "Merc_Rifle(Clone)", 507);
    a->throws = true;
    unity_destroy(a);
    CHECK(mob_runs == 1 && !invokes && !tail_runs && kept_everything(a));
    CHECK(unity_caught == 1 && unity_exception == &a->mob_exception && !logs);
    CHECK(conversation_nres() == 1);
    reset("base game: a PC's throwing Mob.OnDestroy leaves it subscribed and in Game's lists", false);
    a = spawn(0, WL3_MDF_PC, "Nova", 301);
    a->throws = true;
    unity_destroy(a);
    CHECK(mob_runs == 1 && !invokes && !tail_runs && kept_everything(a));
    CHECK(unity_caught == 1 && unity_exception == &a->mob_exception && subscribed_destroyed_pcs() == 1);
}

static void throw_case(wl3_mdf_kind kind, bool throws, bool tail_throws) {
    const bool pc = kind == WL3_MDF_PC;
    const char *owner = pc ? "Pc.OnDestroy" : "Npc.OnDestroy";
    const char *who = pc ? "PC \"Nova\" (uid _ID0000, net 301)" : "NPC \"Merc_Rifle(Clone)\" (uid _ID0000, net 507)";
    const char *steps = pc ? "its event unsubscribes, Game.OnClientUnRegisterPc" : "NpcDetection.OnNpcDestroyed, UnsubscribeFromNpcEvents, Game.UnregisterNpc";
    char title[160], caught[400], replaced[400];
    fmob *a;
    snprintf(title, sizeof(title), "with the fix, %s: Mob.OnDestroy %s and a later step %s", pc ? "a PC" : "an NPC", throws ? "throws" : "returns",
             tail_throws ? "throws" : "returns");
    snprintf(caught, sizeof(caught),
             "mob_destroy_finish: %s: Mob.OnDestroy threw a NullReferenceException; %s's own steps after it run next (%s), and the exception is "
             "raised again once they return",
             who, owner, steps);
    snprintf(replaced, sizeof(replaced),
             "mob_destroy_finish: %s: a later step of %s threw too, so the NullReferenceException from Mob.OnDestroy isn't raised again; the later "
             "step's exception goes on instead",
             who, owner);
    reset(title, true);
    a = spawn(0, kind, pc ? "Nova" : "Merc_Rifle(Clone)", pc ? 301u : 507u);
    a->throws = throws;
    a->tail_throws = tail_throws;
    unity_destroy(a);
    CHECK(mob_runs == 1 && invokes == 1 && tail_runs == !tail_throws);
    CHECK(unity_exception == (tail_throws ? &a->tail_exception : throws ? &a->mob_exception : NULL));
    CHECK(unity_caught == (throws || tail_throws) && raises == (throws && !tail_throws));
    CHECK(pc ? !has(&pc_handlers, a) : !has(&npc_handlers, a) && !has(&detection_handlers, a));
    CHECK(has(pc ? &game_pcs : &game_npcs, a) == tail_throws);
    CHECK(!conversation_nres() && !subscribed_destroyed_pcs());
    CHECK(handles_in_tail == (int)throws && !handles_at_raise && !handles_live && !current);
    CHECK(name_reads == (int)throws);
    CHECK(logs == (int)throws + (throws && tail_throws));
    CHECK(!throws || !strcmp(first_log, caught));
    CHECK(!(throws && tail_throws) || !strcmp(last_log, replaced));
}
static void throw_cases(void) {
    for (int k = 0; k < 2; ++k)
        for (int c = 0; c < 4; ++c) throw_case(k ? WL3_MDF_PC : WL3_MDF_NPC, (c & 1) != 0, (c & 2) != 0);

    reset("a character with no network view is logged with net 0", true);
    {
        fmob *a = spawn(0, WL3_MDF_NPC, "Unspawned(Clone)", 999);
        memset(a->raw + BEHAVIOUR_VIEW, 0, sizeof(void *));
        a->throws = true;
        unity_destroy(a);
        CHECK(logs == 1 && strstr(last_log, "\"Unspawned(Clone)\" (uid _ID0000, net 0):") && tail_runs == 1 && unity_caught == 1);
    }
}

static void frames(void) {
    fmob *a, *b;
    fexception *escaped = NULL;
    reset("an NPC destroyed inside a PC's Mob.OnDestroy gets its own frame; the outer one's throw stays the outer one's", true);
    a = spawn(0, WL3_MDF_PC, "Nova", 601);
    b = spawn(1, WL3_MDF_NPC, "Inner(Clone)", 602);
    a->destroys = b;
    a->throws = true;
    b->throws = true;
    unity_destroy(a);
    CHECK(mob_runs == 2 && invokes == 2 && tail_runs == 2 && kept_nothing(a) && kept_nothing(b));
    CHECK(unity_caught == 2 && raises == 2 && unity_first == &b->mob_exception && unity_exception == &a->mob_exception && logs == 2);
    CHECK(strstr(first_log, "NPC \"Inner(Clone)\"") && strstr(last_log, "PC \"Nova\""));
    CHECK(!handles_live && !current && conversation_nres() == 0);
    reset("an inner throw doesn't make a clean outer teardown raise", true);
    a = spawn(0, WL3_MDF_NPC, "Outer(Clone)", 601);
    b = spawn(1, WL3_MDF_NPC, "Inner(Clone)", 602);
    a->destroys = b;
    b->throws = true;
    unity_destroy(a);
    CHECK(tail_runs == 2 && kept_nothing(a) && kept_nothing(b) && unity_caught == 1 && raises == 1 && logs == 1 && strstr(last_log, "\"Inner(Clone)\""));
    CHECK(unity_exception == &b->mob_exception && !handles_live && !current);

    reset("outside the hook's frame, or in another character's, the call stays direct and nothing is caught", true);
    a = spawn(0, WL3_MDF_NPC, "Loose(Clone)", 700);
    b = spawn(1, WL3_MDF_PC, "Other", 701);
    a->throws = true;
    __try {
        mob_destroy_call(a, NULL);
    } __except (managed(GetExceptionInformation(), &escaped)) {
    }
    CHECK(escaped == &a->mob_exception && mob_runs == 1 && !invokes && !logs);
    {
        teardown other = {NULL};
        other.mob = b;
        escaped = NULL;
        current = &other;
        __try {
            mob_destroy_call(a, NULL);
        } __except (managed(GetExceptionInformation(), &escaped)) {
        }
        current = NULL;
        CHECK(escaped == &a->mob_exception && mob_runs == 2 && !invokes && !other.thrown && !handles_live);
    }

    reset("with the feature off the hooks are the base game's calls", false);
    a = spawn(0, WL3_MDF_NPC, "Raider(Clone)", 501);
    b = spawn(1, WL3_MDF_PC, "Nova", 301);
    unity_destroy(a);
    unity_destroy(b);
    CHECK(mob_runs == 2 && !invokes && tail_runs == 2 && kept_nothing(a) && kept_nothing(b) && !current);
}

static void cap(void) {
    char last_net[32];
    int i;
    reset("the lines stop at the limit, the last one saying so, and the characters past it are still finished", true);
    snprintf(last_net, sizeof(last_net), "net %u)", FIRST_NET + WL3_MDF_LOG_LIMIT - 1u);
    for (i = 0; i < MOBS; ++i) {
        fmob *n = spawn(i, i % 2 ? WL3_MDF_PC : WL3_MDF_NPC, "Merc(Clone)", FIRST_NET + (uint32_t)i);
        n->throws = true;
        unity_destroy(n);
        if (i + 1 == (int)WL3_MDF_LOG_LIMIT) CHECK(strstr(last_log, "; later lines like this are dropped") && strstr(last_log, last_net));
        if (i + 2 == (int)WL3_MDF_LOG_LIMIT) CHECK(!strstr(last_log, "later lines"));
    }
    CHECK(logs == (int)WL3_MDF_LOG_LIMIT && name_reads == (int)WL3_MDF_LOG_LIMIT);
    CHECK(tail_runs == MOBS && raises == MOBS && unity_caught == MOBS && !npc_handlers.count && !game_npcs.count && !pc_handlers.count && !game_pcs.count);
}
static fmob *spawn_thrower(int i, wl3_mdf_kind kind, const char *name, bool tail_throws) {
    fmob *n = spawn(i, kind, name, FIRST_NET + (uint32_t)i);
    n->throws = true;
    n->tail_throws = tail_throws;
    return n;
}
static void cap_second_line(void) {
    fmob *n;
    int i, reads;
    reset("a later step's line counts toward the same limit: in the last place it says it's the last, and past it no line is written", true);
    for (i = 0; i + 2 < (int)WL3_MDF_LOG_LIMIT; ++i) unity_destroy(spawn_thrower(i, i % 2 ? WL3_MDF_PC : WL3_MDF_NPC, "Merc(Clone)", false));
    CHECK(logs == (int)WL3_MDF_LOG_LIMIT - 2 && !strstr(last_log, "later lines"));
    n = spawn_thrower(i++, WL3_MDF_PC, "Both(Clone)", true);
    unity_destroy(n);
    CHECK(logs == (int)WL3_MDF_LOG_LIMIT && unity_exception == &n->tail_exception);
    CHECK(strstr(prev_log, "PC \"Both(Clone)\"") && strstr(prev_log, "Mob.OnDestroy threw a NullReferenceException;") && !strstr(prev_log, "later lines"));
    CHECK(strstr(last_log, "PC \"Both(Clone)\"") && strstr(last_log, "a later step of Pc.OnDestroy threw too"));
    CHECK(strstr(last_log, "goes on instead; later lines like this are dropped"));
    n = spawn_thrower(i, WL3_MDF_NPC, "Past(Clone)", true);
    reads = name_reads;
    unity_destroy(n);
    CHECK(logs == (int)WL3_MDF_LOG_LIMIT && name_reads == reads && unity_exception == &n->tail_exception && !handles_live && !current);

    reset("when the caught line takes the last place, a later step's line is dropped", true);
    for (i = 0; i + 1 < (int)WL3_MDF_LOG_LIMIT; ++i) unity_destroy(spawn_thrower(i, i % 2 ? WL3_MDF_PC : WL3_MDF_NPC, "Merc(Clone)", false));
    n = spawn_thrower(i, WL3_MDF_NPC, "Both(Clone)", true);
    unity_destroy(n);
    CHECK(logs == (int)WL3_MDF_LOG_LIMIT && raises == (int)WL3_MDF_LOG_LIMIT - 1 && unity_exception == &n->tail_exception);
    CHECK(strstr(last_log, "NPC \"Both(Clone)\"") && strstr(last_log, "once they return; later lines like this are dropped"));
    CHECK(!handles_live && !current && !has(&npc_handlers, n));
}

static void post_checks(void) {
    scenario = "post_init: every name resolves, the raise path is the one that keeps a trace, and the original is Mob.OnDestroy";
    fake_raise_path();
    unresolved = RESOLVE_ALL;
    logs = 0;
    mob_destroy_original = NULL;
    CHECK(post() == 1 && logs == 1 && strstr(last_log, "mob_destroy_finish ready:"));
    CHECK(mob_destroy_original == model_mob_destroy && mob_destroy_m == (const MethodInfo *)&mob_method && invoke == fake_invoke &&
          raise_exception == (raise_fn)(uintptr_t)fake_code && name_m == (const MethodInfo *)&name_method);
    scenario = "post_init: each name or export that doesn't resolve fails the feature with a line";
    for (int u = NO_MOB; u < RESOLVE_CASES; ++u) {
        unresolved = u;
        logs = 0;
        CHECK(post() == 0 && logs == 1 && strstr(last_log, "mob_destroy_finish post_init FAIL: Mob.OnDestroy at RVA 0x82A460"));
    }
    unresolved = RESOLVE_ALL;
    scenario = "post_init: a raise that isn't the trace-keeping one is refused, part by part";
    {
        static const size_t at[] = {0, 1, 2, FAKE_RAISE, FAKE_RAISE + 9, FAKE_PREPARE, FAKE_PREPARE + 18, FAKE_PREPARE + 20, FAKE_PREPARE + 28, FAKE_PREPARE + 32};
        for (size_t i = 0; i < WL3_COUNT(at); ++i) {
            fake_raise_path();
            fake_code[at[i]] ^= 0x01;
            logs = 0;
            CHECK(post() == 0 && logs == 1 && strstr(last_log, "keeps an exception's trace"));
        }
        fake_raise_path();
        put_rel32(fake_code + sizeof(raise_export), fake_code + FAKE_RAISE + 1);
        CHECK(post() == 0);
        fake_raise_path();
        put_rel32(fake_code + FAKE_RAISE + sizeof(raise_body), fake_code + FAKE_PREPARE + 1);
        CHECK(post() == 0);
    }
    fake_raise_path();
    CHECK(post() == 1);

    scenario = "descriptor: flags 0, two entry hooks, two call patches on the same stub, ui_api";
    CHECK(mob_destroy_finish.flags == 0 && mob_destroy_finish.hook_count == 2 && mob_destroy_finish.patch_count == 2 &&
          mob_destroy_finish.offset_count == 3 && mob_destroy_finish.post_init == post);
    CHECK(mob_destroy_finish.dependency_count == 1 && !strcmp(mob_destroy_finish.dependencies[0], "ui_api"));
    CHECK(hooks[0].detour == (void *)npc_destroy_detour && hooks[0].stolen == 6 && hooks[0].original_storage == (void *)&npc_destroy_original);
    CHECK(hooks[1].detour == (void *)pc_destroy_detour && hooks[1].stolen == 5 && hooks[1].original_storage == (void *)&pc_destroy_original);
    for (size_t i = 0; i < WL3_COUNT(patches); ++i)
        CHECK(patches[i].kind == WL3_CALL && patches[i].offset == 5 && patches[i].length == 5 && patches[i].callee == (void *)mob_destroy_call);
}

static int read_image(FILE *f, uint32_t rva, unsigned char *out, size_t n) {
    unsigned char header[4096];
    uint32_t pe, count, optional, i;
    if (_fseeki64(f, 0, SEEK_SET) || fread(header, 1, sizeof(header), f) != sizeof(header)) return 0;
    pe = *(uint32_t *)(header + 0x3c);
    count = *(uint16_t *)(header + pe + 6);
    optional = *(uint16_t *)(header + pe + 20);
    for (i = 0; i < count; i++) {
        unsigned char *s = header + pe + 24 + optional + 40 * i;
        uint32_t vsize = *(uint32_t *)(s + 8), va = *(uint32_t *)(s + 12), raw = *(uint32_t *)(s + 20);
        if (rva >= va && rva + n <= va + vsize) return !_fseeki64(f, (long long)raw + (rva - va), SEEK_SET) && fread(out, 1, n, f) == n;
    }
    return 0;
}
static uint32_t call_target(const wl3_site *s, size_t offset) {
    int32_t rel;
    memcpy(&rel, s->expected + offset + 1, sizeof(rel));
    return s->rva + (uint32_t)offset + 5u + (uint32_t)rel;
}
static bool inside(const wl3_hook *entry, const wl3_site *call) {
    return call->rva >= entry->site.rva + entry->site.length && call->rva - entry->site.rva < 0x100u;
}
static void sites(const char *path) {
    FILE *f = NULL;
    unsigned char bytes[128];
    const wl3_site *all[] = {&hooks[0].site, &hooks[1].site, &patches[0].site, &patches[1].site};
    const wl3_site *npc = &patches[0].site, *pc = &patches[1].site;
    HMODULE image;
    scenario = "sites";
    CHECK(hooks[0].site.rva == NPC_DESTROY_RVA && hooks[1].site.rva == PC_DESTROY_RVA && inside(&hooks[0], npc) && inside(&hooks[1], pc));
    CHECK(npc->expected[5] == 0xe8 && call_target(npc, 5) == MOB_DESTROY_RVA);
    CHECK(npc->expected[24] == 0xe8 && call_target(npc, 24) == NPC_DETECTION_DESTROYED_RVA);
    CHECK(npc->expected[34] == 0xe8 && call_target(npc, 34) == NPC_UNSUBSCRIBE_RVA);
    CHECK(!memcmp(npc->expected + 10, load_npc_detection, sizeof(load_npc_detection)));
    CHECK(pc->expected[5] == 0xe8 && call_target(pc, 5) == MOB_DESTROY_RVA);
    CHECK(pc->expected[35] == 0xe8 && call_target(pc, 35) == PC_HOVER_CIRCLE_RVA);
    if (!path) {
        printf("SKIP mob_destroy_finish sites against the image: no GameAssembly.dll given\n");
        return;
    }
    if (fopen_s(&f, path, "rb") || !f) {
        printf("FAIL mob_destroy_finish: cannot open %s\n", path);
        ++failures;
        return;
    }
    for (size_t i = 0; i < WL3_COUNT(all); ++i)
        CHECK(all[i]->length <= sizeof(bytes) && !all[i]->mask && read_image(f, all[i]->rva, bytes, all[i]->length) && !memcmp(bytes, all[i]->expected, all[i]->length));
    {
        /* A strict install scans the whole image, so each window must occur once. */
        long long size = 0;
        unsigned char *whole;
        CHECK(!_fseeki64(f, 0, SEEK_END) && (size = _ftelli64(f)) > 0 && !_fseeki64(f, 0, SEEK_SET));
        whole = size > 0 ? malloc((size_t)size) : NULL;
        CHECK(whole && fread(whole, 1, (size_t)size, f) == (size_t)size);
        for (size_t i = 0; whole && i < WL3_COUNT(all); ++i) {
            int found = 0;
            for (long long at = 0; at + (long long)all[i]->length <= size; ++at)
                if (whole[at] == all[i]->expected[0] && !memcmp(whole + at, all[i]->expected, all[i]->length)) ++found;
            CHECK(found == 1);
        }
        free(whole);
    }
    fclose(f);
    scenario = "sites: the image's il2cpp_raise_exception is the raise that keeps a trace";
    image = LoadLibraryExA(path, NULL, DONT_RESOLVE_DLL_REFERENCES);
    CHECK(image != NULL);
    if (image) {
        const unsigned char *base = (const unsigned char *)image, *export = (const unsigned char *)(uintptr_t)GetProcAddress(image, "il2cpp_raise_exception");
        CHECK(export && raise_keeps_trace(export, base + EXCEPTION_RAISE_RVA, base + PREPARE_FOR_THROW_RVA));
        FreeLibrary(image);
    }
}

int main(int argc, char **argv) {
    setvbuf(stdout, NULL, _IONBF, 0);
    rules();
    base_game();
    throw_cases();
    frames();
    cap();
    cap_second_line();
    post_checks();
    sites(argc > 1 ? argv[1] : NULL);
    if (failures) return 1;
    printf("PASS mob_destroy_finish (%d checks): an NPC or PC whose Mob.OnDestroy throws still runs its Npc.OnDestroy or Pc.OnDestroy steps after it, "
           "so no later conversation event finds it and Game drops it, where the base game leaves it subscribed and registered; the same exception "
           "then reaches Unity's handler; across the four throw cases of both classes, a clean teardown keeps the base game's order with no line "
           "and no name read, and a later step's own throw goes on, with a second line when it replaces a caught one; nested teardowns keep "
           "their own frames and exceptions; outside the hook's frame nothing is caught; both lines share one cap, the name read only for a "
           "written line; post_init resolves every name and "
           "refuses a raise path that doesn't keep a trace; the sites match the image byte for byte, each window once in it, and the image's raise "
           "keeps a trace\n",
           checks);
    return 0;
}
