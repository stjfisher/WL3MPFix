/* shared_xp: the pure rules and the line; then the real Pc.CmdAddXp detour and frame tick around a model of the base
 * game's CmdAddXp, CallRpcXpUpdated, LevelUp_Server and LevelXpTable, with a copy of every character as the other
 * peers see it, so each scenario shows what every machine would show; post_init and the descriptor; and, against
 * GameAssembly.dll (the first argument), the hook window and the base game's code the raise copies.
 * Usage: test_shared_xp [GameAssembly.dll]. */
#include <windows.h>
#include "../src/features/shared_xp_logic.c"
#include "../src/features/shared_xp.c"
#include <math.h>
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
            printf("FAIL shared_xp %s: %s (line %d)\n", scenario, #expr, __LINE__);                                      \
            ++failures;                                                                                                   \
        }                                                                                                                 \
    } while (0)
#define F(t, p, o) (*(t *)((unsigned char *)(p) + (o)))

/* ---- the game's layouts (dump.cs) ---- */
#define G_PC_XP 0x364u
#define G_MOB_LEVEL 0x78u
#define G_MOB_STATS 0xB0u
#define G_BEHAVIOUR_VIEW 0x28u
#define G_IDENTITY_NET_ID 0x34u

/* ---- the base game, as decompiled (re/out/t135_xp.c, t135_lvl.c) ---- */
/* LevelXpTable.xpToLevel stand-in: the XP each level 1..10 needs. */
static const int xp_table[] = {0, 1000, 2500, 4500, 7000, 10000, 13500, 17500, 22000, 27000};
#define LEVELS ((int)(sizeof(xp_table) / sizeof(xp_table[0])))
static int xp_to_level(int level) { return xp_table[(level < 1 ? 1 : level > LEVELS ? LEVELS : level) - 1]; }
static int level_at_xp(int xp) {
    int level = 1;
    while (level < LEVELS && xp_table[level] <= xp) ++level;
    return level;
}
/* What the other peers hold for one character: RpcXpUpdated sets the XP; RpcLeveledUp sets the level and adds its
 * points; MobPerks.RpcAddPerkPoint adds perk points. */
typedef struct { int xp, level, skill, attribute, perk, xp_rpcs, level_rpcs, last_added; } fcopy;
typedef struct {
    unsigned char raw[0x400];
    unsigned char identity[0x40];
    unsigned char stats[0x10];
    const char *name;
    bool car;
    float bonus;
    int skill, attribute, perk, level_ups, fanfares;
    fcopy peer;
} fpc;
typedef struct { int n; void *item[32]; } flist;
static flist party;
#define CROWD (WL3_SXP_MAX + 4)
static fpc marshal, lucia, pizepi, kwon, kodiak, statless, crowd[CROWD];
static int base_adds, raise_rpcs;

/* The host's own client gets the RPC frames later, through its local queue, so the host's field isn't set here. */
static void rpc_xp_updated(fpc *p, int added, int current) {
    p->peer.xp = current;
    p->peer.last_added = added;
    ++p->peer.xp_rpcs;
}
/* Pc.LevelUp_Server: the level from the XP, one attribute point for each level from max(old + 1, 3), a perk point for
 * each even one of those, 3 skill points per level, one RpcLeveledUp. */
static void level_up(fpc *p, bool fanfare) {
    int old = F(int, p, G_MOB_LEVEL), now = level_at_xp(F(int, p, G_PC_XP)), from = old + 1 > 3 ? old + 1 : 3;
    int attributes = 0, perks = 0, skills = (now - old) * 3;
    for (int l = from; l <= now; ++l) {
        ++attributes;
        if (!(l & 1)) ++perks;
    }
    F(int, p, G_MOB_LEVEL) = now;
    p->skill += skills;
    p->attribute += attributes;
    p->perk += perks;
    p->peer.level = now;
    p->peer.skill += skills;
    p->peer.attribute += attributes;
    p->peer.perk += perks;
    ++p->peer.level_rpcs;
    ++p->level_ups;
    p->fanfares += fanfare;
}
/* Pc.CmdAddXp (0x7ED590): a Car returns at once; no Stats throws (here: nothing happens). */
static void base_add(void *pc, int32_t amount, uint64_t on_complete, const MethodInfo *m) {
    fpc *p = pc;
    int added;
    (void)on_complete;
    (void)m;
    ++base_adds;
    if (p->car || !F(void *, p, G_MOB_STATS)) return;
    added = (int)floorf((p->bonus / 100.0f + 1.0f) * (float)amount);
    F(int, p, G_PC_XP) += added;
    rpc_xp_updated(p, added, F(int, p, G_PC_XP));
    if (F(int, p, G_PC_XP) >= xp_to_level(F(int, p, G_MOB_LEVEL) + 1)) level_up(p, true);
}
/* A grant on the host: Pc.CallCmdAddXp's server branch, or a guest's command, tail-jumps to the hooked CmdAddXp. */
static void grant(fpc *p, int amount) { add_detour(p, amount, 0, NULL); }
/* Npc.Die_Server, Quest.OnServerGiveExperienceReward and the others: one grant per Game.pcs entry, in one loop. */
static void party_grant(int amount) {
    for (int i = 0; i < party.n; ++i) grant(party.item[i], amount);
}

/* ---- framework, mod_options and IL2CPP stand-ins ---- */
static int active = 1, option = 1, host = 1, playing = 1, table_fails, level_fails, slot_full, looks, logs, reset_lines;
static const fpc *rpc_fails_for;
static char last[1600], all[64][1600];
static void (*observer)(void);
static int provided_option = -1;
static const wl3_feature *provided_by;
static uint64_t now_ms = 1000000;
static uint64_t fake_clock(void) { return now_ms; }
int wl3_feature_active(const wl3_feature *f) {
    (void)f;
    return active;
}
void wl3_log(const char *fmt, ...) {
    va_list a;
    va_start(a, fmt);
    vsnprintf(last, sizeof(last), fmt, a);
    va_end(a);
    strcpy_s(all[logs % 64], sizeof(all[0]), last);
    ++logs;
}
int wl3_mo_value(int o) { return o == WL3_MO_SHARED_XP && option; }
void wl3_mo_provide(int o, const struct wl3_feature *f) {
    provided_option = o;
    provided_by = f;
}
int wl3_mo_add_tick_observer(void (*fn)(void)) {
    if (slot_full || !fn) return 0;
    observer = fn;
    return 1;
}
int wl3_mo_in_play(void) {
    ++looks;
    return playing;
}
static char game_obj, method_box[4];
#define M_XP_UPDATED ((const MethodInfo *)&method_box[0])
#define M_LEVEL_UP ((const MethodInfo *)&method_box[1])
#define M_XP_TO_LEVEL ((const MethodInfo *)&method_box[2])
#define M_IS_SERVER ((const MethodInfo *)&method_box[3])
void *wl3_ui_singleton(const char *ns, const char *type) { return !*ns && !strcmp(type, "Game") ? (void *)&game_obj : NULL; }
void *wl3_ui_get(void *o, const char *field) {
    if (o == &game_obj) return !strcmp(field, "pcs") ? (void *)&party : NULL;
    return o && !strcmp(field, "displayName") ? (void *)((fpc *)o)->name : NULL;
}
void wl3_ui_utf8(void *s, char *out, size_t n) {
    if (n) strncpy_s(out, n, s ? (const char *)s : "", _TRUNCATE);
}
int wl3_ui_count(void *l) { return l ? ((flist *)l)->n : 0; }
void *wl3_ui_item(void *l, int i) { return l && i >= 0 && i < ((flist *)l)->n ? ((flist *)l)->item[i] : NULL; }
void *wl3_ui_unbox(void *o) { return o; }
static bool bool_box;
static int int_box;
int wl3_ui_invoke_checked(const MethodInfo *m, void *o, void **args, void **out) {
    if (out) *out = NULL;
    if (m == M_IS_SERVER) {
        bool_box = host != 0;
        if (out) *out = &bool_box;
        return 1;
    }
    if (m == M_XP_TO_LEVEL) {
        if (table_fails || o) return 0;
        int_box = xp_to_level(*(int *)args[0]);
        if (out) *out = &int_box;
        return 1;
    }
    if (m == M_XP_UPDATED) {
        if (o == rpc_fails_for || *(uint64_t *)args[2]) return 0;
        ++raise_rpcs;
        rpc_xp_updated(o, *(int *)args[0], *(int *)args[1]);
        return 1;
    }
    if (m == M_LEVEL_UP) {
        if (level_fails) return 0;
        level_up(o, *(bool *)args[0]);
        return 1;
    }
    return 0;
}
static char pc_class, car_class_fake, table_class, utils_class;
static enum { RESOLVE_ALL, NO_XP_UPDATED, NO_LEVEL_UP, NO_XP_TO_LEVEL, NO_SERVER, NO_CAR, NO_EXPORTS, RESOLVE_CASES } missing;
Il2CppClass *wl3_class(const char *ns, const char *name) {
    if (*ns) return NULL;
    if (!strcmp(name, "Pc")) return (Il2CppClass *)&pc_class;
    if (!strcmp(name, "Car")) return missing == NO_CAR ? NULL : (Il2CppClass *)&car_class_fake;
    if (!strcmp(name, "LevelXpTable")) return (Il2CppClass *)&table_class;
    if (!strcmp(name, "NetworkUtils")) return (Il2CppClass *)&utils_class;
    return NULL;
}
const MethodInfo *wl3_ui_method_rva(Il2CppClass *c, const char *name, DWORD rva) {
    if (c == (Il2CppClass *)&pc_class && !strcmp(name, "CallRpcXpUpdated") && rva == 0x7EBA80u)
        return missing == NO_XP_UPDATED ? NULL : M_XP_UPDATED;
    if (c == (Il2CppClass *)&pc_class && !strcmp(name, "LevelUp_Server") && rva == 0x7F4460u)
        return missing == NO_LEVEL_UP ? NULL : M_LEVEL_UP;
    if (c == (Il2CppClass *)&table_class && !strcmp(name, "GetXpToLevel") && rva == 0x9811E0u)
        return missing == NO_XP_TO_LEVEL ? NULL : M_XP_TO_LEVEL;
    if (c == (Il2CppClass *)&utils_class && !strcmp(name, "get_IsServer") && rva == 0x947750u)
        return missing == NO_SERVER ? NULL : M_IS_SERVER;
    return NULL;
}
static Il2CppClass *fake_class_of(Il2CppObject *o) {
    return ((fpc *)o)->car ? (Il2CppClass *)&car_class_fake : (Il2CppClass *)&pc_class;
}
/* Car derives from Pc (dump.cs): a Car is a Pc, a Pc isn't a Car. */
static bool fake_assignable(Il2CppClass *to, Il2CppClass *from) {
    return to && (to == from || (to == (Il2CppClass *)&pc_class && from == (Il2CppClass *)&car_class_fake));
}
FARPROC wl3_il2cpp_export(const char *name) {
    if (missing == NO_EXPORTS) return NULL;
    if (!strcmp(name, "il2cpp_object_get_class")) return (FARPROC)fake_class_of;
    if (!strcmp(name, "il2cpp_class_is_assignable_from")) return (FARPROC)fake_assignable;
    return NULL;
}

/* ---- scenario helpers ---- */
static void make(fpc *p, const char *name, uint32_t net, int xp, float bonus) {
    memset(p, 0, sizeof(*p));
    p->name = name;
    p->bonus = bonus;
    F(void *, p, G_BEHAVIOUR_VIEW) = p->identity;
    F(uint32_t, p->identity, G_IDENTITY_NET_ID) = net;
    F(void *, p, G_MOB_STATS) = p->stats;
    F(int, p, G_PC_XP) = xp;
    F(int, p, G_MOB_LEVEL) = level_at_xp(xp);
    p->peer.xp = xp;
    p->peer.level = level_at_xp(xp);
}
static int xp_of(const fpc *p) { return F(int, p, G_PC_XP); }
static int level_of(const fpc *p) { return F(int, p, G_MOB_LEVEL); }
static void join(fpc *p) { party.item[party.n++] = p; }
static unsigned frame_ms;
static void frame_end(void) {
    now_ms += frame_ms;
    if (observer) observer();
}
static void frames_end(unsigned n) {
    while (n--) frame_end();
}
static void settle(void) { frames_end(WL3_SXP_QUIET_FRAMES); }
static void wait_and_tick(void) {
    now_ms += WL3_SXP_LOOK_MS + 34;
    frame_end();
}
static void loading(void) { playing = 0; }
static void in_gameplay(void) { playing = 1; }
static void forget_lines(void) {
    logs = 0;
    last[0] = 0;
}
static bool line_is(const char *expected) {
    if (!strcmp(last, expected)) return true;
    printf("  expected: %s\n  written:  %s\n", expected, last);
    return false;
}
static bool any_line_with(const char *text) {
    for (int i = 0; i < logs && i < 64; ++i)
        if (strstr(all[i], text)) return true;
    return false;
}
/* Three players' characters at the same XP, in gameplay with the option on, after the load's sync (nobody raised). */
static void reset(const char *name) {
    scenario = name;
    memset(&party, 0, sizeof(party));
    memset(&grants, 0, sizeof(grants));
    memset(&memory, 0, sizeof(memory));
    memset(&rate, 0, sizeof(rate));
    grants_waiting = false;
    next_look = 0;
    syncs = 0;
    active = option = host = 1;
    table_fails = level_fails = slot_full = 0;
    rpc_fails_for = NULL;
    base_adds = raise_rpcs = 0;
    frame_ms = 16;
    in_gameplay();
    make(&marshal, "Marshal", 301, 1000, 0.0f);
    make(&lucia, "Lucia", 302, 1000, 10.0f);
    make(&pizepi, "Pizepi", 303, 1000, 0.0f);
    join(&marshal);
    join(&lucia);
    join(&pizepi);
    add_original = base_add;
    xp_updated_m = M_XP_UPDATED;
    level_up_m = M_LEVEL_UP;
    xp_to_level_m = M_XP_TO_LEVEL;
    is_server_m = M_IS_SERVER;
    car_class = (Il2CppClass *)&car_class_fake;
    class_of = fake_class_of;
    assignable = fake_assignable;
    clock_ms = fake_clock;
    observer = tick;
    forget_lines();
    frame_end();
    reset_lines = logs;
    forget_lines();
    raise_rpcs = 0;
}
static bool all_at(int xp) {
    for (int i = 0; i < party.n; ++i) {
        const fpc *p = party.item[i];
        if (!p->car && (xp_of(p) != xp || p->peer.xp != xp)) return false;
    }
    return true;
}

/* ---- the rules ---- */
static wl3_sxp_world world(bool host_, bool in_game_, bool on) {
    wl3_sxp_world w;
    w.host = host_;
    w.in_game = in_game_;
    w.option_on = on;
    return w;
}
static void test_settle(void) {
    scenario = "settle";
    CHECK(!wl3_sxp_settled(100, 100, 100));
    CHECK(!wl3_sxp_settled(100 + WL3_SXP_QUIET_FRAMES - 1, 100, 100));
    CHECK(wl3_sxp_settled(100 + WL3_SXP_QUIET_FRAMES, 100, 100));
    CHECK(!wl3_sxp_settled(100 + WL3_SXP_CAP_FRAMES - 1, 100, 100 + WL3_SXP_CAP_FRAMES - 2));
    CHECK(wl3_sxp_settled(100 + WL3_SXP_CAP_FRAMES, 100, 100 + WL3_SXP_CAP_FRAMES - 1));
    CHECK(!wl3_sxp_settled(5, 0xFFFFFFF0u, 3) && wl3_sxp_settled(3 + WL3_SXP_QUIET_FRAMES, 0xFFFFFFF0u, 3));
    printf("PASS shared_xp settle: a grant's sync waits for %u frames without a grant, at most %u frames from the "
           "first; the frame count may wrap\n",
           WL3_SXP_QUIET_FRAMES, WL3_SXP_CAP_FRAMES);
}
static void test_decide(void) {
    wl3_sxp_memory m = {0};
    wl3_sxp_verdict v;
    scenario = "decide";
    v = wl3_sxp_decide(world(true, false, true), 0, &m);
    CHECK(!v.triggers && !v.keep_grants && m.seen && !m.in_game && m.option_on);
    v = wl3_sxp_decide(world(true, false, true), 2, &m);
    CHECK(!v.triggers && v.keep_grants); /* grants made while loading wait */
    v = wl3_sxp_decide(world(true, true, true), 2, &m);
    CHECK(v.triggers == (WL3_SXP_LOAD | WL3_SXP_GRANT) && !v.keep_grants);
    v = wl3_sxp_decide(world(true, true, true), 0, &m);
    CHECK(!v.triggers); /* once per load */
    v = wl3_sxp_decide(world(true, true, true), 1, &m);
    CHECK(v.triggers == WL3_SXP_GRANT);
    v = wl3_sxp_decide(world(true, true, false), 3, &m);
    CHECK(!v.triggers && !v.keep_grants); /* off: the grants are dropped */
    v = wl3_sxp_decide(world(true, true, true), 0, &m);
    CHECK(v.triggers == WL3_SXP_TURNED_ON);
    v = wl3_sxp_decide(world(true, true, true), 0, &m);
    CHECK(!v.triggers);
    /* turned on outside gameplay: the load's sync covers it */
    v = wl3_sxp_decide(world(true, false, false), 0, &m);
    v = wl3_sxp_decide(world(true, false, true), 0, &m);
    CHECK(!v.triggers && !v.keep_grants);
    v = wl3_sxp_decide(world(true, true, true), 0, &m);
    CHECK(v.triggers == WL3_SXP_LOAD);
    /* a load the option was off for, then turned on in gameplay */
    v = wl3_sxp_decide(world(true, false, false), 0, &m);
    v = wl3_sxp_decide(world(true, true, false), 0, &m);
    CHECK(!v.triggers);
    v = wl3_sxp_decide(world(true, true, true), 0, &m);
    CHECK(v.triggers == WL3_SXP_TURNED_ON);
    /* a guest never syncs and keeps nothing */
    memset(&m, 0, sizeof(m));
    v = wl3_sxp_decide(world(false, false, true), 4, &m);
    CHECK(!v.triggers && !v.keep_grants);
    v = wl3_sxp_decide(world(false, true, true), 4, &m);
    CHECK(!v.triggers && !v.keep_grants);
    /* the first look, already in gameplay, counts as a load */
    memset(&m, 0, sizeof(m));
    v = wl3_sxp_decide(world(true, true, true), 0, &m);
    CHECK(v.triggers == WL3_SXP_LOAD);
    printf("PASS shared_xp rules: a sync after grants, once at the end of each load (grants made while loading wait for "
           "it), when the option is turned on in gameplay; nothing on a guest or with the option off\n");
}
static wl3_sxp_pc entry(const void *pc, wl3_sxp_kind kind, int xp, int next) {
    wl3_sxp_pc e;
    e.pc = pc;
    e.kind = kind;
    e.xp = xp;
    e.next_level_xp = next;
    return e;
}
static void test_plan(void) {
    static char a, b, c, d, e;
    wl3_sxp_pc pcs[WL3_SXP_MAX + 4];
    wl3_sxp_plan plan;
    scenario = "plan";
    pcs[0] = entry(&a, WL3_SXP_TAKES_XP, 900, 1000);
    pcs[1] = entry(&b, WL3_SXP_TAKES_XP, 2600, 4500);
    pcs[2] = entry(&c, WL3_SXP_KODIAK, 99999, 0);
    pcs[3] = entry(&d, WL3_SXP_TAKES_XP, 2600, 4500);
    pcs[4] = entry(&e, WL3_SXP_NO_STATS, 0, 0);
    pcs[5] = entry(&a, WL3_SXP_TAKES_XP, 900, 1000);
    pcs[6] = entry(&e, WL3_SXP_LEVEL_UNKNOWN, 5, 0);
    wl3_sxp_plan_build(pcs, 7, 2, &plan);
    CHECK(plan.count == 7 && plan.unread == 2 && plan.takers == 3 && plan.has_highest && plan.highest == 1);
    CHECK(plan.raise_count == 1 && plan.raise[0].index == 0 && plan.raise[0].from == 900 && plan.raise[0].to == 2600 &&
          plan.raise[0].levels_up);
    pcs[0].next_level_xp = 2601;
    wl3_sxp_plan_build(pcs, 7, 0, &plan);
    CHECK(plan.raise_count == 1 && !plan.raise[0].levels_up);
    pcs[0].next_level_xp = 2600;
    wl3_sxp_plan_build(pcs, 7, 0, &plan);
    CHECK(plan.raise[0].levels_up); /* CmdAddXp's own test: xp >= GetXpToLevel(level + 1) */
    pcs[0].xp = 2600;
    wl3_sxp_plan_build(pcs, 4, 0, &plan);
    CHECK(plan.raise_count == 0 && plan.highest == 0); /* everyone at the highest: nothing to do, the first one named */
    pcs[0].xp = 3000;
    wl3_sxp_plan_build(pcs, 4, 0, &plan);
    CHECK(plan.raise_count == 2 && plan.raise[0].index == 1 && plan.raise[1].index == 3); /* never lowered */
    wl3_sxp_plan_build(pcs + 2, 1, 0, &plan);
    CHECK(!plan.has_highest && !plan.raise_count && !plan.takers);
    for (int i = 0; i < WL3_SXP_MAX + 4; ++i) pcs[i] = entry(&pcs[i], WL3_SXP_TAKES_XP, i, 100000);
    wl3_sxp_plan_build(pcs, WL3_SXP_MAX + 4, 1, &plan);
    CHECK(plan.count == WL3_SXP_MAX && plan.unread == 5 && plan.highest == WL3_SXP_MAX - 1 &&
          plan.raise_count == WL3_SXP_MAX - 1);
    printf("PASS shared_xp plan: the first taker with the most XP sets the target; only takers below it are raised, each "
           "with CmdAddXp's level-up test; the Kodiak, no Stats, an unreadable level and repeats are left out; past %d "
           "entries the rest are counted\n",
           WL3_SXP_MAX);
}
static void test_line(void) {
    static char a, b, c, d;
    wl3_sxp_pc pcs[4] = {entry(&a, WL3_SXP_TAKES_XP, 900, 1000), entry(&b, WL3_SXP_TAKES_XP, 2600, 4500),
                         entry(&c, WL3_SXP_KODIAK, 50, 0), entry(&d, WL3_SXP_TAKES_XP, 100, 1000)};
    wl3_sxp_seen seen[4] = {{"Marshal", 301, 1, 3, false, false},
                            {"Lucia", 302, 3, 3, false, false},
                            {"Kodiak", 290, 1, 1, false, false},
                            {"", 304, 1, 1, true, false}};
    wl3_sxp_cause cause = {WL3_SXP_GRANT, 1, "Lucia", 302, 110};
    wl3_sxp_plan plan;
    char line[1600];
    scenario = "line";
    wl3_sxp_plan_build(pcs, 4, 0, &plan);
    wl3_sxp_line(7, &cause, pcs, seen, &plan, line, sizeof(line));
    strcpy_s(last, sizeof(last), line);
    CHECK(line_is("shared_xp: sync #7 after a grant (Lucia net=302 +110): highest 2600 (Lucia net=302); raised 2 of 3 "
                  "[Marshal net=301 900->2600 level 1->3, ? net=304 100->2600 (RpcXpUpdated FAILED: put back for the next "
                  "sync)]; "
                  "skipped [Kodiak net=290 (the Kodiak)]"));
    cause.triggers = WL3_SXP_LOAD | WL3_SXP_GRANT;
    cause.grants = 3;
    seen[0].level_up_failed = true;
    wl3_sxp_plan_build(pcs, 2, 4, &plan);
    wl3_sxp_line(8, &cause, pcs, seen, &plan, line, sizeof(line));
    strcpy_s(last, sizeof(last), line);
    CHECK(line_is("shared_xp: sync #8 after a load or area change and 3 grants (the first: Lucia net=302 +110): "
                  "highest 2600 (Lucia net=302); raised 1 of 2 [Marshal net=301 900->2600 level 1->3 (LevelUp_Server "
                  "FAILED)]; 4 more not looked at"));
    cause.triggers = WL3_SXP_TURNED_ON;
    wl3_sxp_plan_build(pcs + 2, 1, 0, &plan);
    wl3_sxp_line(9, &cause, pcs + 2, seen + 2, &plan, line, sizeof(line));
    strcpy_s(last, sizeof(last), line);
    CHECK(line_is("shared_xp: sync #9 after the option was turned on: no character takes XP; skipped [Kodiak net=290 (the "
                  "Kodiak)]"));
    CHECK(wl3_sxp_line(9, &cause, pcs + 2, seen + 2, &plan, line, 12) == 11 && !strcmp(line, "shared_xp: "));
    printf("PASS shared_xp line: the cause (grants with the first one, a load or area change, the option turned on), "
           "the highest and whose, each raise with its level change and failures, the skipped, the unread count, "
           "truncation\n");
}

/* ---- the detour and the tick on the model ---- */
static void a_kill_gives_everyone_the_best_result_not_the_sum(void) {
    reset("party kill");
    party_grant(100);
    CHECK(xp_of(&marshal) == 1100 && xp_of(&lucia) == 1110 && xp_of(&pizepi) == 1100 && !raise_rpcs);
    settle();
    CHECK(all_at(1110) && raise_rpcs == 2 && base_adds == 3);
    CHECK(!marshal.level_ups && !marshal.peer.level_rpcs && !pizepi.level_ups && !pizepi.peer.level_rpcs);
    CHECK(marshal.peer.last_added == 10 && pizepi.peer.last_added == 10 && lucia.peer.xp_rpcs == 1);
    CHECK(line_is("shared_xp: sync #2 after 3 grants (the first: Marshal net=301 +100): highest 1110 (Lucia net=302); "
                  "raised 2 of 3 [Marshal net=301 1100->1110, Pizepi net=303 1100->1110]"));
    party_grant(100);
    settle();
    CHECK(all_at(1220) && base_adds == 6);
    settle();
    CHECK(all_at(1220) && logs == 2); /* nothing more without a grant */
}
static void one_characters_grant_raises_the_others_with_their_level_ups(void) {
    reset("lockpick");
    grant(&pizepi, 1600); /* a guest B character's lockpick, paid by the host: 2600, level 3 */
    CHECK(level_of(&pizepi) == 3 && pizepi.level_ups == 1);
    settle();
    CHECK(all_at(2600) && level_of(&marshal) == 3 && level_of(&lucia) == 3);
    CHECK(marshal.level_ups == 1 && lucia.level_ups == 1 && marshal.fanfares == 1);
    CHECK(marshal.peer.level == 3 && marshal.peer.skill == 3 && marshal.peer.attribute == 1 && marshal.peer.perk == 0);
    CHECK(lucia.peer.level == 3 && lucia.peer.skill == pizepi.peer.skill && lucia.peer.attribute == pizepi.peer.attribute);
    CHECK(line_is("shared_xp: sync #2 after a grant (Pizepi net=303 +1600): highest 2600 (Pizepi net=303); raised 2 of 3 "
                  "[Marshal net=301 1000->2600 level 2->3, Lucia net=302 1000->2600 level 2->3]"));
}
static void a_raise_over_several_levels_levels_up_once_with_every_level(void) {
    reset("several levels");
    make(&kwon, "Kwon", 304, 0, 0.0f);
    join(&kwon);
    grant(&marshal, 3600);
    settle();
    CHECK(all_at(4600) && level_of(&kwon) == 4 && kwon.level_ups == 1 && kwon.peer.level_rpcs == 1);
    CHECK(kwon.peer.level == 4 && kwon.peer.skill == 9 && kwon.peer.attribute == 2 && kwon.peer.perk == 1);
    CHECK(kwon.skill == kwon.peer.skill && kwon.attribute == kwon.peer.attribute);
}
static void nobody_is_lowered_and_the_kodiak_is_left_alone(void) {
    reset("kodiak");
    make(&kodiak, "Kodiak", 290, 50000, 0.0f);
    kodiak.car = true;
    make(&statless, "Ghost", 330, 0, 0.0f);
    F(void *, &statless, G_MOB_STATS) = NULL;
    join(&kodiak);
    join(&statless);
    grant(&kodiak, 500);  /* CmdAddXp returns for a Car: no grant counted */
    grant(&lucia, 1000);
    settle();
    CHECK(xp_of(&kodiak) == 50000 && !kodiak.peer.xp_rpcs && xp_of(&statless) == 0 && !statless.peer.xp_rpcs);
    CHECK(xp_of(&lucia) == 2100 && lucia.peer.xp_rpcs == 1 && xp_of(&marshal) == 2100 && xp_of(&pizepi) == 2100);
    CHECK(line_is("shared_xp: sync #2 after a grant (Lucia net=302 +1100): highest 2100 (Lucia net=302); raised 2 of 3 "
                  "[Marshal net=301 1000->2100, Pizepi net=303 1000->2100]; skipped [Kodiak net=290 (the Kodiak), Ghost "
                  "net=330 (no Stats)]"));
}
static void the_end_of_a_load_lines_up_a_save(void) {
    reset("load");
    loading();
    frame_end();
    make(&marshal, "Marshal", 301, 300, 0.0f); /* the save's XP, spawned during the load */
    make(&lucia, "Lucia", 302, 7200, 10.0f);
    make(&pizepi, "Pizepi", 303, 2500, 0.0f);
    wait_and_tick();
    CHECK(!raise_rpcs && xp_of(&marshal) == 300); /* nothing while loading */
    in_gameplay();
    wait_and_tick();
    CHECK(all_at(7200) && level_of(&marshal) == 5 && level_of(&pizepi) == 5 && marshal.level_ups == 1);
    CHECK(strstr(last, "shared_xp: sync #2 after a load or area change: highest 7200 (Lucia net=302); raised 2 of 3") ==
          last);
    wait_and_tick();
    CHECK(logs == 1); /* once per load */
}
static void grants_made_while_loading_wait_for_the_load_sync(void) {
    int before;
    reset("grant while loading");
    loading();
    wait_and_tick();
    grant(&lucia, 200);
    settle();
    CHECK(xp_of(&marshal) == 1000 && !raise_rpcs);
    before = looks;
    frames_end((WL3_SXP_LOOK_MS - 1) / frame_ms);
    CHECK(looks == before && !raise_rpcs);
    in_gameplay();
    wait_and_tick();
    CHECK(all_at(1220) && logs == 1);
    CHECK(strstr(last, "after a load or area change and a grant (Lucia net=302 +220): highest 1220 (Lucia net=302); "
                       "raised 2 of 3") != NULL);
}
static void turning_the_option_on_lines_everyone_up(void) {
    reset("turned on");
    option = 0;
    wait_and_tick();
    grant(&marshal, 500); /* off: base game only */
    frame_end();
    wait_and_tick();
    CHECK(xp_of(&marshal) == 1500 && xp_of(&lucia) == 1000 && !raise_rpcs && !logs);
    option = 1;
    frame_end();
    CHECK(!raise_rpcs); /* seen within a look */
    wait_and_tick();
    CHECK(all_at(1500));
    CHECK(line_is("shared_xp: sync #2 after the option was turned on: highest 1500 (Marshal net=301); raised 2 of 3 [Lucia "
                  "net=302 1000->1500, Pizepi net=303 1000->1500]"));
}
static void off_on_a_guest_or_inactive_nothing_is_raised(void) {
    reset("off");
    option = 0;
    grant(&marshal, 500);
    option = 1;
    settle();
    wait_and_tick();
    CHECK(xp_of(&lucia) == 1000 && !raise_rpcs && !logs); /* a grant made while off isn't counted */
    reset("guest");
    host = 0;
    grant(&marshal, 500);
    settle();
    loading();
    wait_and_tick();
    in_gameplay();
    wait_and_tick();
    CHECK(xp_of(&lucia) == 1000 && !raise_rpcs && !logs);
    reset("inactive");
    active = 0;
    grant(&marshal, 500);
    active = 1;
    settle();
    CHECK(xp_of(&lucia) == 1000 && !raise_rpcs && base_adds == 1);
}
static void a_raise_never_goes_through_cmd_add_xp(void) {
    reset("no re-entry");
    party_grant(100);
    settle();
    party_grant(250);
    settle();
    CHECK(base_adds == 6 && raise_rpcs == 4 && grants.count == 0);
}
static void a_failed_call_is_in_the_line_and_the_rest_go_on(void) {
    reset("failures");
    rpc_fails_for = &marshal;
    grant(&lucia, 1500);
    settle();
    CHECK(xp_of(&marshal) == 1000 && marshal.peer.xp == 1000 && !marshal.level_ups && level_of(&marshal) == 2);
    CHECK(pizepi.peer.xp == 2650 && level_of(&pizepi) == 3);
    CHECK(strstr(last, "[Marshal net=301 1000->2650 (RpcXpUpdated FAILED: put back for the next sync), Pizepi net=303 "
                       "1000->2650 level 2->3]") != NULL);
    rpc_fails_for = NULL;
    grant(&pizepi, 10);
    settle();
    CHECK(all_at(2660) && level_of(&marshal) == 3 && marshal.level_ups == 1 && marshal.peer.level == 3 &&
          marshal.peer.skill == pizepi.peer.skill);
    CHECK(strstr(last, "[Marshal net=301 1000->2660 level 2->3, Lucia net=302 2650->2660]") != NULL);
    reset("level-up fails");
    level_fails = 1;
    grant(&lucia, 1500);
    settle();
    level_fails = 0;
    CHECK(strstr(last, "Marshal net=301 1000->2650 (LevelUp_Server FAILED)") != NULL);
    reset("table fails");
    grant(&lucia, 1500);
    table_fails = 1;
    settle();
    CHECK(xp_of(&marshal) == 1000 && !raise_rpcs);
    CHECK(strstr(last, ": no character takes XP; skipped [Marshal net=301 (its next level's XP couldn't be read)") != NULL);
}
static void a_repeat_is_raised_once_and_a_crowd_is_capped(void) {
    char unread[64];
    int before;
    reset("repeat");
    join(&marshal);
    grant(&lucia, 100);
    settle();
    CHECK(marshal.peer.xp_rpcs == 1 && all_at(1110) && strstr(last, "raised 2 of 3 [") != NULL);
    reset("crowd");
    before = party.n;
    for (int i = 0; i < CROWD; ++i) {
        make(&crowd[i], "Extra", 400u + (uint32_t)i, 0, 0.0f);
        join(&crowd[i]);
    }
    grant(&marshal, 100);
    settle();
    snprintf(unread, sizeof(unread), "; %d more not looked at", before + CROWD - WL3_SXP_MAX);
    CHECK(xp_of(&crowd[WL3_SXP_MAX - before - 1]) == 1100 && xp_of(&crowd[WL3_SXP_MAX - before]) == 0 &&
          strstr(last, unread) != NULL);
}
static void the_lines_are_rate_limited_but_every_sync_runs(void) {
    const unsigned n = WL3_TURNLOG_BURST + 8;
    unsigned written;
    char dropped[96];
    reset("rate");
    written = WL3_TURNLOG_BURST - (unsigned)reset_lines;
    frame_ms = 0;
    for (unsigned i = 0; i < n; ++i) {
        grant(&marshal, 10);
        settle();
    }
    CHECK(all_at(1000 + 10 * (int)n) && syncs == n + 1 && logs == (int)written);
    now_ms += WL3_TURNLOG_REFILL_MS;
    grant(&marshal, 10);
    settle();
    snprintf(dropped, sizeof(dropped), "shared_xp: %u lines were dropped by the rate limit", n - written);
    CHECK(all_at(1010 + 10 * (int)n) && any_line_with(dropped) && logs == (int)written + 2);
}
static void the_game_is_looked_at_only_every_look_ms_when_idle(void) {
    int before;
    reset("throttle");
    before = looks;
    frames_end((WL3_SXP_LOOK_MS - 1) / frame_ms);
    CHECK(looks == before);
    grant(&marshal, 10);
    settle();
    CHECK(all_at(1010));
}
static void grants_a_few_frames_apart_count_as_one(void) {
    reset("one at a time");
    make(&kwon, "Kwon", 304, 1000, 0.0f);
    join(&kwon);
    for (int i = 0; i < party.n; ++i) {
        if (i) frames_end(WL3_SXP_GRANT_GAP_FRAMES);
        grant(party.item[i], 100);
    }
    frames_end(WL3_SXP_QUIET_FRAMES - 1);
    CHECK(!raise_rpcs && xp_of(&marshal) == 1100 && syncs == 1);
    frame_end();
    CHECK(all_at(1110) && raise_rpcs == 3 && syncs == 2);
    CHECK(line_is("shared_xp: sync #2 after 4 grants (the first: Marshal net=301 +100): highest 1110 (Lucia net=302); "
                  "raised 3 of 4 [Marshal net=301 1100->1110, Pizepi net=303 1100->1110, Kwon net=304 1100->1110]"));
    grant(&pizepi, 100);
    settle();
    CHECK(all_at(1210) && syncs == 3 && strstr(last, "shared_xp: sync #3 after a grant (Pizepi net=303 +100)") == last);
}
static void a_steady_stream_is_synced_at_the_cap(void) {
    unsigned k, synced_at = 0;
    char cause[96];
    reset("cap");
    grant(&marshal, 10);
    for (k = 1; k <= WL3_SXP_CAP_FRAMES && !synced_at; ++k) {
        frame_end();
        if (syncs > 1)
            synced_at = k;
        else if (k % WL3_SXP_GRANT_GAP_FRAMES == 0)
            grant(&marshal, 10);
    }
    snprintf(cause, sizeof(cause), "after %u grants (the first: Marshal net=301 +10)",
             WL3_SXP_CAP_FRAMES / WL3_SXP_GRANT_GAP_FRAMES);
    CHECK(synced_at == WL3_SXP_CAP_FRAMES && all_at(xp_of(&marshal)) && strstr(last, cause) != NULL);
}

/* ---- post_init and the descriptor ---- */
static void test_post(void) {
    static const wl3_offset_check expected[] = {{"", "Pc", "xp", 0x364},
                                                {"", "Mob", "level", 0x78},
                                                {"", "Mob", "stats", 0xB0},
                                                {"UnityEngine.Networking", "NetworkBehaviour", "m_MyView", 0x28},
                                                {"UnityEngine.Networking", "NetworkIdentity", "m_NetId", 0x34}};
    scenario = "post";
    missing = RESOLVE_ALL;
    observer = NULL;
    provided_option = -1;
    provided_by = NULL;
    CHECK(post() && observer == tick && provided_option == WL3_MO_SHARED_XP && provided_by == &shared_xp);
    CHECK(strstr(last, "shared_xp ready") && !strstr(last, "now on") && !strstr(last, "now off"));
    CHECK(xp_updated_m == M_XP_UPDATED && level_up_m == M_LEVEL_UP && xp_to_level_m == M_XP_TO_LEVEL && is_server_m == M_IS_SERVER);
    for (missing = NO_XP_UPDATED; missing < RESOLVE_CASES; ++missing) {
        observer = NULL;
        provided_option = -1;
        CHECK(!post() && !observer && provided_option == -1 && strstr(last, "shared_xp post_init FAIL"));
    }
    missing = RESOLVE_ALL;
    slot_full = 1;
    provided_option = -1;
    CHECK(!post() && provided_option == -1 && strstr(last, "frame tick observers are all taken"));
    slot_full = 0;
    CHECK(shared_xp.flags == 0 && shared_xp.hook_count == 1 && shared_xp.hooks == hooks && !shared_xp.patches &&
          shared_xp.post_init == post);
    CHECK(hooks[0].site.rva == 0x7ED590u && hooks[0].stolen == 5 && hooks[0].detour == (void *)add_detour &&
          hooks[0].original_storage == (void *)&add_original && !hooks[0].site.mask && !hooks[0].site.fixup_count);
    CHECK(shared_xp.dependency_count == 2 && !strcmp(deps[0], "ui_api") && !strcmp(deps[1], "mod_options"));
    CHECK(shared_xp.offsets == offsets && shared_xp.offset_count == WL3_COUNT(expected));
    for (size_t i = 0; i < WL3_COUNT(expected) && i < WL3_COUNT(offsets); ++i)
        CHECK(!strcmp(offsets[i].namespaze, expected[i].namespaze) && !strcmp(offsets[i].klass, expected[i].klass) &&
              !strcmp(offsets[i].field, expected[i].field) && offsets[i].expected == expected[i].expected);
    printf("PASS shared_xp post-init: CallRpcXpUpdated, LevelUp_Server, GetXpToLevel, get_IsServer, Car and the class "
           "exports resolved by name and RVA, the tick observer added and the option provided, with a ready line; any "
           "miss or a full tick fails the feature and leaves the row off the tab; flags 0, one hook, every field read "
           "offset-checked\n");
}

/* ---- the hook and the base game's code, against the image ---- */
typedef struct { uint32_t va, raw, size; } section;
static section exec_sections[8];
static size_t exec_count;
static unsigned char *image;
static size_t image_size;
static bool load_image(FILE *f) {
    uint32_t pe, count, optional;
    long long end;
    if (_fseeki64(f, 0, SEEK_END)) return false;
    end = _ftelli64(f);
    if (end <= 0 || _fseeki64(f, 0, SEEK_SET)) return false;
    image_size = (size_t)end;
    image = (unsigned char *)malloc(image_size);
    if (!image || fread(image, 1, image_size, f) != image_size) return false;
    pe = *(uint32_t *)(image + 0x3c);
    count = *(uint16_t *)(image + pe + 6);
    optional = *(uint16_t *)(image + pe + 20);
    for (uint32_t i = 0; i < count && exec_count < WL3_COUNT(exec_sections); i++) {
        unsigned char *s = image + pe + 24 + optional + 40 * i;
        if (*(uint32_t *)(s + 36) & 0x20000000u)
            exec_sections[exec_count++] = (section){*(uint32_t *)(s + 12), *(uint32_t *)(s + 20), *(uint32_t *)(s + 16)};
    }
    return exec_count > 0;
}
static const unsigned char *at(uint32_t rva, size_t n) {
    for (size_t i = 0; i < exec_count; ++i)
        if (rva >= exec_sections[i].va && rva + n <= exec_sections[i].va + exec_sections[i].size &&
            exec_sections[i].raw + (rva - exec_sections[i].va) + n <= image_size)
            return image + exec_sections[i].raw + (rva - exec_sections[i].va);
    return NULL;
}
static uint32_t rel32_target(uint32_t at_rva, const unsigned char *bytes) {
    int32_t rel;
    memcpy(&rel, bytes + 1, 4);
    return at_rva + 5u + (uint32_t)rel;
}
static bool calls(uint32_t at_rva, unsigned char opcode, uint32_t target) {
    const unsigned char *p = at(at_rva, 5);
    return p && p[0] == opcode && rel32_target(at_rva, p) == target;
}
static size_t callers(uint32_t target, uint32_t *found, size_t capacity) {
    size_t n = 0;
    for (size_t s = 0; s < exec_count; ++s) {
        const unsigned char *p = image + exec_sections[s].raw;
        size_t size = exec_sections[s].size;
        if (exec_sections[s].raw + size > image_size) size = image_size - exec_sections[s].raw;
        for (size_t i = 0; i + 5 <= size; ++i) {
            uint32_t rva = exec_sections[s].va + (uint32_t)i;
            if ((p[i] == 0xE8 || p[i] == 0xE9) && rel32_target(rva, p + i) == target) {
                if (n < capacity) found[n] = rva;
                ++n;
            }
        }
    }
    return n;
}
static size_t occurrences(const unsigned char *bytes, size_t length) {
    size_t n = 0;
    for (size_t s = 0; s < exec_count; ++s) {
        const unsigned char *p = image + exec_sections[s].raw;
        size_t size = exec_sections[s].size;
        if (exec_sections[s].raw + size > image_size) size = image_size - exec_sections[s].raw;
        for (size_t i = 0; i + length <= size; ++i)
            if (p[i] == bytes[0] && !memcmp(p + i, bytes, length)) ++n;
    }
    return n;
}
static void test_site(const char *path) {
    FILE *f = NULL;
    const wl3_site *site = &hooks[0].site;
    const unsigned char *window;
    uint32_t found[4];
    size_t n;
    scenario = "site";
    if (!path) {
        printf("SKIP shared_xp site: no GameAssembly.dll given\n");
        return;
    }
    if (fopen_s(&f, path, "rb") || !f) {
        printf("FAIL shared_xp: cannot open %s\n", path);
        ++failures;
        return;
    }
    CHECK(load_image(f));
    fclose(f);
    if (!image) return;
    window = at(site->rva, site->length);
    CHECK(window && !memcmp(window, site->expected, site->length) && occurrences(site->expected, site->length) == 1);
    CHECK(!memcmp(site->expected, "\x48\x89\x5c\x24\x08", 5)); /* the stolen 5 bytes: mov [rsp+8],rbx, whole */
    /* Every grant on the host reaches it: CallCmdAddXp's server branch and a guest's command tail-jump to it. */
    n = callers(CMD_ADD_XP_RVA, found, WL3_COUNT(found));
    CHECK(n == 2 && calls(0x7E9A6Fu, 0xE9, CMD_ADD_XP_RVA) && calls(0x7F192Bu, 0xE9, CMD_ADD_XP_RVA));
    /* The raise copies CmdAddXp after its add: xp at +0x364 (add [rbx+364h],eax), its RpcXpUpdated, the level at +0x78
     * (mov edi,[rbx+78h]) for GetXpToLevel(level + 1), and LevelUp_Server with includeFanfare true (mov dl,1). */
    CHECK(at(0x7ED668u, 6) && !memcmp(at(0x7ED668u, 6), "\x01\x83\x64\x03\x00\x00", 6));
    CHECK(at(0x7ED608u, 7) && !memcmp(at(0x7ED608u, 7), "\x48\x8b\x83\xb0\x00\x00\x00", 7));
    CHECK(calls(0x7ED686u, 0xE8, XP_UPDATED_RVA) && calls(0x7ED6D7u, 0xE8, XP_TO_LEVEL_RVA) && calls(0x7ED6E8u, 0xE8, LEVEL_UP_RVA));
    CHECK(at(0x7ED6B8u, 3) && !memcmp(at(0x7ED6B8u, 3), "\x8b\x7b\x78", 3) && at(0x7ED6D2u, 3) &&
          !memcmp(at(0x7ED6D2u, 3), "\x8d\x4f\x01", 3));
    CHECK(at(0x7ED6E3u, 2) && !memcmp(at(0x7ED6E3u, 2), "\xb2\x01", 2));
    free(image);
    image = NULL;
    printf("PASS shared_xp site: the window at 0x%X matches the image once, CallCmdAddXp and InvokeCmdCmdAddXp are its only "
           "callers (%zu tail jumps), and CmdAddXp's own add, RpcXpUpdated, level test and LevelUp_Server(true) are what "
           "the raise calls\n",
           site->rva, n);
}

int main(int argc, char **argv) {
    setvbuf(stdout, NULL, _IONBF, 0);
    test_settle();
    test_decide();
    test_plan();
    test_line();
    a_kill_gives_everyone_the_best_result_not_the_sum();
    one_characters_grant_raises_the_others_with_their_level_ups();
    a_raise_over_several_levels_levels_up_once_with_every_level();
    nobody_is_lowered_and_the_kodiak_is_left_alone();
    the_end_of_a_load_lines_up_a_save();
    grants_made_while_loading_wait_for_the_load_sync();
    turning_the_option_on_lines_everyone_up();
    off_on_a_guest_or_inactive_nothing_is_raised();
    a_raise_never_goes_through_cmd_add_xp();
    a_failed_call_is_in_the_line_and_the_rest_go_on();
    a_repeat_is_raised_once_and_a_crowd_is_capped();
    the_lines_are_rate_limited_but_every_sync_runs();
    the_game_is_looked_at_only_every_look_ms_when_idle();
    grants_a_few_frames_apart_count_as_one();
    a_steady_stream_is_synced_at_the_cap();
    if (!failures)
        printf("PASS shared_xp scenarios: a party kill ends at the best result, not the sum; one character's grant raises "
               "the others with their level-ups on every peer, several levels in one; nobody lowered; the Kodiak and a "
               "character without Stats left alone; a load lines a save up once, grants made while loading included; "
               "turning the option on does too; nothing off, on a guest or inactive; no raise goes through CmdAddXp; "
               "a failed RpcXpUpdated put back and retried; failures in the line; repeats once; a crowd capped; lines "
               "rate-limited; the game looked at every %u ms when idle; grants a few frames apart synced once, a steady "
               "stream at the cap\n",
               WL3_SXP_LOOK_MS);
    test_post();
    test_site(argc > 1 ? argv[1] : NULL);
    if (failures) {
        printf("shared_xp tests: %d failures of %d checks\n", failures, checks);
        return 1;
    }
    printf("PASS shared_xp: %d checks\n", checks);
    return 0;
}
