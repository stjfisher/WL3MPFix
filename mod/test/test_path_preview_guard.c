/* path_preview_guard: the real gates run on executable copies of the six path loads (the image's instructions from
 * each load up to its continuation, entered through a stand-in for the base game's own branch to that continuation and
 * hooked by the engine as the game's sites are); the AP bar's sites through the real entry detour and a model of the
 * rest of UpdatePreviewCost; the load-time checks; the line rule; a negative control with the decision inverted; and,
 * with the DLL, every window and the code around the gate sites against the image.
 * Usage: test_path_preview_guard [GameAssembly.dll] */
#include <windows.h>
static ULONGLONG fake_now = 100000;
#define GetTickCount64() (fake_now)
#include "../src/features/path_preview_guard_logic.c"
#include "../src/features/combat_gate.h"
#include <stdbool.h>

static bool mutant, gates_fail;
static wl3_ppg_verdict decision_under_test(bool has_path) {
    wl3_ppg_verdict v = wl3_ppg_decide(has_path);
    return mutant ? (v == WL3_PPG_ADD_PATH ? WL3_PPG_SKIP_PATH : WL3_PPG_ADD_PATH) : v;
}
static int gates_make_under_test(unsigned char *page, size_t size, unsigned int count, wl3_combat_gate_dispatch dispatch) {
    return gates_fail ? 0 : wl3_combat_gates_make(page, size, count, dispatch);
}
#define wl3_ppg_decide decision_under_test
#define wl3_combat_gates_make gates_make_under_test
#include "../src/features/path_preview_guard.c"
#undef wl3_ppg_decide
#undef wl3_combat_gates_make
#include <setjmp.h>
#include <stdarg.h>

static int errors, checks;
#define CHECK(x) do { ++checks; if (!(x)) { printf("FAIL path_preview_guard line %d: %s\n", __LINE__, #x); ++errors; } } while (0)

/* ---- framework stubs ------------------------------------------------------------------------------------------ */
typedef struct { unsigned char b[0x400]; } object;
static object alexandra, kodiak, raider, nameless, viewless, bar, input, medhypo, cannon, old_path;
static object alexandra_view, kodiak_view, raider_view, nameless_view;
static int active = 1, logs;
static char last_line[512];
static char input_class_object, input_field_object;
static bool input_missing, instance_unreadable;
static unsigned char *mapped[PPG_SITES];
int wl3_feature_active(const wl3_feature *f) { (void)f; return active; }
void wl3_log(const char *fmt, ...) { va_list a; va_start(a, fmt); vsnprintf(last_line, sizeof(last_line), fmt, a); va_end(a); ++logs; }
void *wl3_rva(DWORD rva) {
    for (int i = 0; i < (int)PPG_SITES; ++i) if (rva == hooks[i].site.rva) return mapped[i];
    return NULL;
}
Il2CppClass *wl3_class(const char *ns, const char *name) {
    return !*ns && !strcmp(name, "InputManager") && !input_missing ? (Il2CppClass *)&input_class_object : NULL;
}
FieldInfo *wl3_static_field(Il2CppClass *c, const char *name) {
    return c == (Il2CppClass *)&input_class_object && !strcmp(name, "instance") ? (FieldInfo *)&input_field_object : NULL;
}
int wl3_static_read(Il2CppClass *c, FieldInfo *f, void *out) {
    if (instance_unreadable || c != (Il2CppClass *)&input_class_object || f != (FieldInfo *)&input_field_object) return 0;
    *(void **)out = &input;
    return 1;
}
static const struct { const object *o; const char *getter, *text; } names[] = {
    {&alexandra, "get_DisplayName", "Alexandra"}, {&kodiak, "get_DisplayName", "Kodiak"}, {&raider, "get_DisplayName", "Gippers Raider"},
    {&medhypo, "get_TemplateName", "ABL_Item_Consumable_Healing_MedHypo"}, {&cannon, "get_TemplateName", "ABL_Kodiak_Cannon"}};
void *wl3_ui_call(void *o, const char *getter, int argc, void **args) {
    (void)argc; (void)args;
    for (size_t i = 0; i < WL3_COUNT(names); ++i) if (o == names[i].o && !strcmp(getter, names[i].getter)) return (void *)names[i].text;
    return NULL;
}
void wl3_ui_utf8(void *s, char *out, size_t n) { snprintf(out, n, "%s", s ? (const char *)s : ""); }
static void engine_log(const char *fmt, ...) { va_list a; va_start(a, fmt); vprintf(fmt, a); va_end(a); puts(""); }

/* ---- the sites, made executable ------------------------------------------------------------------------------- */
#define PREVIEW_COST 0x48u
#define PATH_AP 0x18u
#define ABILITY_COST 2
#define ATTACK_AP 3
#define OLD_PATH_AP 4
#define ALEXANDRA_NET 5u
#define KODIAK_NET 9u
#define RAIDER_NET 412u
#define NAMELESS_NET 77u
#define JE_AT 0x0Au
/* The image as the test reads it, apart from the feature's table: each path load, the base game's own branch to its
 * continuation, and how many of the image's bytes from the load a copy runs. */
static const struct {
    uint32_t site, branch, continuation;
    bool rel32;
    unsigned char jcc;
    size_t run;
} base[PPG_SITES] = {
    [PPG_BAR_ABILITY] = {0x95E0BC, 0x95E0BA, 0x95E0D2, false, 0x75, 0x16},
    [PPG_BAR_MELEE] = {0x95E049, 0x95E047, 0x95E05D, false, 0x75, 0x18},
    [PPG_TOOLTIP_DIRECT] = {0x93228A, 0x932288, 0x9322C2, false, 0x75, 0x38},
    [PPG_TOOLTIP_HOSTILE] = {0x933138, 0x933136, 0x93314C, false, 0x74, 0x14},
    [PPG_TAME_TOOLTIP] = {0x93431B, 0x934315, 0x934410, true, 0x85, 0x18},
    [PPG_TAME_PROMPT] = {0xAA2901, 0xAA28FF, 0xAA2914, false, 0x75, 0x13},
};
/* A copy is entered as int copy(copy_regs *): rbx, rdi, rsi, rax and r14 from the struct and stack_target at
 * [rsp+0B0h]; then a test r9b,r9b on `taken` and a jcc with the base game's opcode at the base game's offset from the
 * path load, standing in for its branch to the continuation (an xor first flips `taken` for a je); then the image's
 * bytes from the load. The continuation, at the base game's offset, stores esi, r14d and ebx and sets end; the je to
 * the raise returns 1 where the game raises the NullReferenceException. */
typedef struct {
    uint64_t rbx, rdi, rsi, rax, r14, stack_target;
    int32_t taken, esi, r14d, ebx, end;
} copy_regs;
_Static_assert(offsetof(copy_regs, stack_target) == 0x28 && offsetof(copy_regs, taken) == 0x30 && offsetof(copy_regs, esi) == 0x34 &&
               offsetof(copy_regs, r14d) == 0x38 && offsetof(copy_regs, ebx) == 0x3c && offsetof(copy_regs, end) == 0x40,
               "the stubs' displacements");
typedef int (*copy_fn)(copy_regs *regs);
static const unsigned char enter[] = {0x53, 0x57, 0x56, 0x41, 0x54, 0x41, 0x55, 0x41, 0x56, 0x48, 0x81, 0xec, 0xb8, 0x00, 0x00, 0x00,
    0x49, 0x89, 0xcd, 0x49, 0x8b, 0x5d, 0x00, 0x49, 0x8b, 0x7d, 0x08, 0x49, 0x8b, 0x75, 0x10, 0x49, 0x8b, 0x45, 0x18, 0x4d, 0x8b, 0x75,
    0x20, 0x4d, 0x8b, 0x55, 0x28, 0x4c, 0x89, 0x94, 0x24, 0xb0, 0x00, 0x00, 0x00, 0x45, 0x8b, 0x4d, 0x30};
static const unsigned char flip[] = {0x41, 0x83, 0xf1, 0x01};
static const unsigned char test_taken[] = {0x45, 0x84, 0xc9};
static const unsigned char leave[] = {0x48, 0x81, 0xc4, 0xb8, 0x00, 0x00, 0x00, 0x41, 0x5e, 0x41, 0x5d, 0x41, 0x5c, 0x5e, 0x5f, 0x5b, 0xc3};
static const unsigned char continued[] = {0x41, 0x89, 0x75, 0x34, 0x45, 0x89, 0x75, 0x38, 0x41, 0x89, 0x5d, 0x3c, 0x41, 0xc7, 0x45, 0x40,
    0x01, 0x00, 0x00, 0x00, 0x31, 0xc0};
static const unsigned char raised[] = {0xb8, 0x01, 0x00, 0x00, 0x00};
#define COPY_BYTES 0x300u
static unsigned char *code_page, *site_of[PPG_SITES];
static copy_fn copy_of[PPG_SITES];
static unsigned char windows[PPG_SITES][16];
static wl3_hook test_hooks[PPG_SITES];
static wl3_plan plans[PPG_SITES];
static void *fake_vtable[0x700 / sizeof(void *)];
static int fake_attack_ap(void *pc, bool a, bool b, void *c, const void *m) { (void)pc; (void)a; (void)b; (void)c; (void)m; return ATTACK_AP; }

static unsigned char *put(unsigned char *p, const unsigned char *bytes, size_t n) { memcpy(p, bytes, n); return p + n; }
static unsigned char *copy_site(unsigned char *p, ppg_site s) {
    size_t branch_back = base[s].site - base[s].branch, branch_len = base[s].rel32 ? 6 : 2;
    size_t continuation = base[s].continuation - base[s].site;
    unsigned char *site, *branch, *raise_at;
    int32_t rel;
    copy_of[s] = (copy_fn)(void *)p;
    p = put(p, enter, sizeof(enter));
    if (base[s].jcc == 0x74 || base[s].jcc == 0x84) p = put(p, flip, sizeof(flip));
    p = put(p, test_taken, sizeof(test_taken));
    branch = p;
    site = branch + branch_back;
    memset(branch, 0x90, branch_back);
    if (base[s].rel32) { branch[0] = 0x0f; branch[1] = base[s].jcc; }
    else { branch[0] = base[s].jcc; }
    p = put(site, hooks[s].site.expected, base[s].run);
    if (continuation > base[s].run) { memset(p, 0xcc, continuation - base[s].run); p = site + continuation; }
    p = put(put(p, continued, sizeof(continued)), leave, sizeof(leave));
    raise_at = p;
    p = put(put(p, raised, sizeof(raised)), leave, sizeof(leave));
    rel = (int32_t)(site + continuation - (branch + branch_len));
    if (base[s].rel32) memcpy(branch + 2, &rel, 4);
    else branch[1] = (unsigned char)rel;
    rel = (int32_t)(raise_at - (site + JE_AT + 6));
    memcpy(site + JE_AT + 2, &rel, 4);
    site_of[s] = site;
    return p;
}
static bool make_sites(void) {
    code_page = VirtualAlloc(NULL, COPY_BYTES * PPG_SITES, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE);
    if (!code_page) return false;
    fake_vtable[0x690 / sizeof(void *)] = (void *)fake_attack_ap;
    for (int s = 0; s < (int)PPG_SITES; ++s) {
        CHECK(copy_site(code_page + COPY_BYTES * s, (ppg_site)s) <= code_page + COPY_BYTES * (s + 1));
        CHECK(site_of[s][JE_AT] == 0x0f && site_of[s][JE_AT + 1] == 0x84);
        memcpy(windows[s], site_of[s], sizeof(windows[s]));
        test_hooks[s] = hooks[s];
        test_hooks[s].site.expected = windows[s];
        test_hooks[s].site.length = sizeof(windows[s]);
        if (!wl3_build_hook_at(site_of[s], &test_hooks[s], &plans[s], engine_log) || !wl3_commit(&plans[s], 1, engine_log)) return false;
    }
    return true;
}

/* ---- post-init ------------------------------------------------------------------------------------------------ */
/* Every failing case runs first: the gate page is made execute-read on the one success. */
static bool test_post(void) {
    static unsigned char unhooked[2 + sizeof(bar_ability_bytes)], foreign[16], foreign_relay[14];
    unsigned char *tame_branch = site_of[PPG_TAME_TOOLTIP] - 6;
    void *elsewhere = &errors;
    int32_t rel;
    bool ready;
    unhooked[0] = 0x75; unhooked[1] = (unsigned char)sites[PPG_BAR_ABILITY].skip;
    memcpy(unhooked + 2, bar_ability_bytes, sizeof(bar_ability_bytes));
    foreign[0] = 0x75; foreign[1] = (unsigned char)sites[PPG_BAR_ABILITY].skip; foreign[2] = 0xe9;
    rel = (int32_t)(foreign_relay - (foreign + 7));
    memcpy(foreign + 3, &rel, 4);
    memcpy(foreign_relay, "\xff\x25\x00\x00\x00\x00", 6);
    memcpy(foreign_relay + 6, &elsewhere, sizeof(elsewhere));
    for (int s = 0; s < (int)PPG_SITES; ++s) {
        mapped[s] = site_of[s];
        CHECK(hooks[s].site.rva == base[s].site);
    }

    input_missing = true;
    CHECK(!post() && strstr(last_line, "post_init FAIL: InputManager.instance"));
    input_missing = false;
    mapped[PPG_BAR_ABILITY] = unhooked + 2;
    CHECK(!post() && strstr(last_line, "post_init FAIL: path_preview_guard.bar_ability isn't hooked"));
    mapped[PPG_BAR_ABILITY] = foreign + 2;
    CHECK(!post() && strstr(last_line, "post_init FAIL: path_preview_guard.bar_ability isn't hooked"));
    mapped[PPG_BAR_ABILITY] = site_of[PPG_BAR_ABILITY];
    site_of[PPG_BAR_ABILITY][-2] = 0x74;
    CHECK(!post() && strstr(last_line, "post_init FAIL: path_preview_guard.bar_ability isn't hooked"));
    site_of[PPG_BAR_ABILITY][-2] = 0x75;
    site_of[PPG_BAR_MELEE][-1] ^= 2;
    CHECK(!post() && strstr(last_line, "post_init FAIL: path_preview_guard.bar_melee isn't hooked"));
    site_of[PPG_BAR_MELEE][-1] ^= 2;
    tame_branch[0] = 0x90;
    CHECK(!post() && strstr(last_line, "post_init FAIL: path_preview_guard.tame_tooltip isn't hooked"));
    tame_branch[0] = 0x0f;
    tame_branch[1] = 0x84;
    CHECK(!post() && strstr(last_line, "post_init FAIL: path_preview_guard.tame_tooltip isn't hooked"));
    tame_branch[1] = 0x85;
    tame_branch[2] ^= 1;
    CHECK(!post() && strstr(last_line, "post_init FAIL: path_preview_guard.tame_tooltip isn't hooked"));
    tame_branch[2] ^= 1;
    gates_fail = true;
    CHECK(!post() && strstr(last_line, "post_init FAIL: gate page"));
    gates_fail = false;
    ready = post() && strstr(last_line, "path_preview_guard ready");
    CHECK(ready);
    for (int s = 0; s < (int)PPG_SITES; ++s) CHECK(skip_to[s] == (uintptr_t)(site_of[s] + (base[s].continuation - base[s].site)));
    printf("PASS path_preview_guard post-init: InputManager.instance resolved, each gate site hooked at its RVA (its E9 "
           "reaching a relay to its own gate) with the base game's branch, as the copies place it, landing on its "
           "continuation; a missing hook, another relay, another opcode or 0F prefix, another rel8 or rel32, or the gate "
           "page failing fails the guard\n");
    return ready;
}

/* ---- the sites' scenarios ------------------------------------------------------------------------------------- */
typedef struct {
    const char *name;
    ppg_site site;
    object *user, *target, *ability;
    bool has_path, taken;
} scenario;
static const scenario scenarios[] = {
    {"the MedHypo off her square's centre, no path since the load", PPG_BAR_ABILITY, &alexandra, &alexandra, &medhypo, false, false},
    {"the MedHypo off her square's centre after a far hover", PPG_BAR_ABILITY, &alexandra, &alexandra, &medhypo, true, false},
    {"the MedHypo on her square's centre, no path", PPG_BAR_ABILITY, &alexandra, &alexandra, &medhypo, false, true},
    {"an ability on an enemy out of range, with a path", PPG_BAR_ABILITY, &alexandra, &raider, &medhypo, true, false},
    {"an ability on an enemy out of range, no path", PPG_BAR_ABILITY, &alexandra, &raider, &medhypo, false, false},
    {"a melee attack out of reach, with a path", PPG_BAR_MELEE, &alexandra, &raider, NULL, true, false},
    {"a melee attack out of reach, no path", PPG_BAR_MELEE, &alexandra, &raider, NULL, false, false},
    {"a melee attack in reach, no path", PPG_BAR_MELEE, &alexandra, &raider, NULL, false, true},
    {"the Kodiak's attack out of range, no path", PPG_BAR_ABILITY, &kodiak, &raider, &cannon, false, false},
    {"an ability on the Kodiak out of range, no path", PPG_BAR_ABILITY, &alexandra, &kodiak, &medhypo, false, false},
    {"a melee hover on a direct target out of reach, with a path", PPG_TOOLTIP_DIRECT, &alexandra, &raider, NULL, true, false},
    {"a melee hover on a direct target out of reach, no path", PPG_TOOLTIP_DIRECT, &alexandra, &raider, NULL, false, false},
    {"a melee hover on a direct target in reach, no path", PPG_TOOLTIP_DIRECT, &alexandra, &raider, NULL, false, true},
    {"a hover on a hostile out of reach, with a path", PPG_TOOLTIP_HOSTILE, &alexandra, &raider, NULL, true, false},
    {"a hover on a hostile out of reach, no path", PPG_TOOLTIP_HOSTILE, &alexandra, &raider, NULL, false, false},
    {"a hover on a hostile with no move-and-use ability, no path", PPG_TOOLTIP_HOSTILE, &alexandra, &raider, NULL, false, true},
    {"a tame or hack tooltip on an NPC out of range, with a path", PPG_TAME_TOOLTIP, &alexandra, &raider, NULL, true, false},
    {"a tame or hack tooltip on an NPC out of range, no path", PPG_TAME_TOOLTIP, &alexandra, &raider, NULL, false, false},
    {"a tame or hack tooltip on an NPC in range, no path", PPG_TAME_TOOLTIP, &alexandra, &raider, NULL, false, true},
    {"a tame or hack prompt on an NPC out of range, with a path", PPG_TAME_PROMPT, &alexandra, &raider, NULL, true, false},
    {"a tame or hack prompt on an NPC out of range, no path", PPG_TAME_PROMPT, &alexandra, &raider, NULL, false, false},
    {"a tame or hack prompt on an NPC in range, no path", PPG_TAME_PROMPT, &alexandra, &raider, NULL, false, true},
};
static const scenario *find(ppg_site site, bool has_path, bool taken) {
    for (size_t i = 0; i < WL3_COUNT(scenarios); ++i)
        if (scenarios[i].site == site && scenarios[i].has_path == has_path && scenarios[i].taken == taken) return &scenarios[i];
    return NULL;
}
static const scenario *running;
static copy_regs regs;
static jmp_buf raised_env;
/* UpdatePreviewCost as far as the fix reads it: the ability's cost written before its addition, a melee attack's
 * preview zeroed at the start and its cost in r14d until the store; a raise unwinds past the entry detour. */
static void model_preview(void *element, void *target, const MethodInfo *m) {
    const scenario *s = running;
    (void)target; (void)m;
    F(int, element, PREVIEW_COST) = s->site == PPG_BAR_ABILITY ? ABILITY_COST : 0;
    if (copy_of[s->site](&regs)) longjmp(raised_env, 1);
}
static bool on_bar(ppg_site s) { return s == PPG_BAR_ABILITY || s == PPG_BAR_MELEE; }
typedef struct { bool raised; int value; int lines; } outcome;
static outcome hit(const scenario *s) {
    outcome o = {false, 0, 0};
    int before = logs;
    running = s;
    memset(&bar, 0, sizeof(bar));
    memset(&regs, 0, sizeof(regs));
    F(void *, &input, INPUT_SELECTED) = s->user;
    F(void *, s->user, MOB_ABILITY) = s->ability;
    F(void *, s->user, MOB_PATH) = s->has_path ? &old_path : NULL;
    F(int, &old_path, PATH_AP) = OLD_PATH_AP;
    regs.taken = s->taken;
    switch (s->site) {
    case PPG_BAR_ABILITY: case PPG_BAR_MELEE: regs.rbx = (uintptr_t)s->user; regs.rdi = (uintptr_t)&bar; regs.r14 = ATTACK_AP; break;
    case PPG_TOOLTIP_DIRECT: case PPG_TOOLTIP_HOSTILE:
        regs.rdi = (uintptr_t)s->user; regs.rbx = (uintptr_t)s->target; regs.rsi = ATTACK_AP; regs.r14 = ATTACK_AP; break;
    case PPG_TAME_TOOLTIP: regs.rdi = (uintptr_t)s->user; regs.stack_target = (uintptr_t)s->target; regs.rbx = ABILITY_COST; break;
    case PPG_TAME_PROMPT: regs.rbx = (uintptr_t)s->user; regs.r14 = (uintptr_t)s->target; regs.rsi = ABILITY_COST; break;
    case PPG_SITES: break;
    }
    guarded_site = -1;
    preview_original = model_preview;
    if (on_bar(s->site)) {
        if (!setjmp(raised_env)) preview_detour(&bar, s->target, NULL);
        else o.raised = true;
    } else o.raised = copy_of[s->site](&regs) != 0;
    switch (s->site) {
    case PPG_BAR_ABILITY: case PPG_BAR_MELEE: o.value = F(int, &bar, PREVIEW_COST); break;
    case PPG_TOOLTIP_DIRECT: case PPG_TAME_PROMPT: o.value = regs.esi; break;
    case PPG_TOOLTIP_HOSTILE: o.value = regs.r14d; break;
    case PPG_TAME_TOOLTIP: o.value = regs.ebx; break;
    case PPG_SITES: break;
    }
    o.lines = logs - before;
    return o;
}
static outcome run(const scenario *s) {
    memset(logged, 0, sizeof(logged));
    return hit(s);
}
static bool base_adds(const scenario *s) { return !s->taken && s->has_path; }
static bool base_raises(const scenario *s) { return !s->taken && !s->has_path; }
static int base_value(const scenario *s) {
    bool ability = s->site == PPG_BAR_ABILITY || s->site == PPG_TAME_TOOLTIP || s->site == PPG_TAME_PROMPT;
    return (ability ? ABILITY_COST : ATTACK_AP) + (base_adds(s) ? OLD_PATH_AP : 0);
}
static const char *display(const object *o) {
    for (size_t i = 0; i < WL3_COUNT(names); ++i) if (o == names[i].o) return names[i].text;
    return "?";
}
static void expected_line(const scenario *s, char *out, size_t n) {
    char target[32];
    const char *ability = s->ability ? display(s->ability) : "";
    if (on_bar(s->site)) snprintf(target, sizeof(target), "%s", display(s->target));
    else snprintf(target, sizeof(target), "net %u", RAIDER_NET);
    if (s->site == PPG_BAR_ABILITY)
        snprintf(out, n, "%s, AP preview for %s on %s (%s): no movement path", display(s->user), ability, target,
                 s->target == s->user ? "the user" : "not the user");
    else snprintf(out, n, "%s, %s %s (not the user): no movement path", display(s->user), sites[s->site].what, target);
}
static int fixed_failures(const scenario *s, const outcome *o, bool report_failures) {
    int bad = 0;
    char line[256];
    expected_line(s, line, sizeof(line));
    if (o->raised) { ++bad; if (report_failures) printf("FAIL path_preview_guard %s: raised\n", s->name); }
    if (o->value != base_value(s)) {
        ++bad;
        if (report_failures) printf("FAIL path_preview_guard %s: %d, expected %d\n", s->name, o->value, base_value(s));
    }
    if (o->lines != (base_raises(s) ? 1 : 0)) { ++bad; if (report_failures) printf("FAIL path_preview_guard %s: %d lines\n", s->name, o->lines); }
    if (base_raises(s) && o->lines == 1 && !strstr(last_line, line)) {
        ++bad;
        if (report_failures) printf("FAIL path_preview_guard %s: line \"%s\" lacks \"%s\"\n", s->name, last_line, line);
    }
    return bad;
}
static void set_names(void) {
    static const struct { object *o, *view; uint32_t net; } views[] = {
        {&alexandra, &alexandra_view, ALEXANDRA_NET}, {&kodiak, &kodiak_view, KODIAK_NET}, {&raider, &raider_view, RAIDER_NET},
        {&nameless, &nameless_view, NAMELESS_NET}};
    for (size_t i = 0; i < WL3_COUNT(views); ++i) {
        F(void *, views[i].o, BEHAVIOUR_VIEW) = views[i].view;
        F(uint32_t, views[i].view, IDENTITY_NET_ID) = views[i].net;
    }
    F(const char *, &alexandra, PC_NAME) = "Alexandra";
    F(const char *, &kodiak, PC_NAME) = "Kodiak";
    F(void *, &alexandra, 0) = fake_vtable;
}
static void test_guard(void) {
    for (size_t i = 0; i < WL3_COUNT(scenarios); ++i) {
        outcome o = run(&scenarios[i]);
        ++checks;
        if (fixed_failures(&scenarios[i], &o, true)) ++errors;
    }
    printf("PASS path_preview_guard gates: with no path, at each of the six path loads, the image's code continues at the "
           "base game's own continuation past the AP sum without the raise (an ability keeps its cost, a melee attack and "
           "the hover tooltips the attack AP) and one line names the user, the preview and the target (the Kodiak by name "
           "as user and target, a gate's target by net id); with a path, the base game's sum; the stand-in for the base "
           "game's own branch passes no gate\n");
}
static void test_base_when_inactive(void) {
    unsigned before[PPG_SITES];
    memcpy(before, guarded, sizeof(before));
    active = 0;
    for (size_t i = 0; i < WL3_COUNT(scenarios); ++i) {
        const scenario *s = &scenarios[i];
        outcome o = run(s);
        CHECK(o.raised == base_raises(s) && !o.lines);
        CHECK(o.raised || o.value == base_value(s));
    }
    active = 1;
    CHECK(!memcmp(before, guarded, sizeof(before)));
    printf("PASS path_preview_guard inactive: every gate runs the base game's code, which raises with no path\n");
}
static void test_inverted_decision_goes_red(void) {
    size_t red = 0, gated = 0, green = 0;
    mutant = true;
    for (size_t i = 0; i < WL3_COUNT(scenarios); ++i) {
        const scenario *s = &scenarios[i];
        outcome o = run(s);
        bool failed = fixed_failures(s, &o, false) != 0;
        if (!s->taken) {
            ++gated;
            if (failed) ++red;
        } else if (!failed) ++green;
    }
    mutant = false;
    CHECK(gated > 0 && red == gated);
    CHECK(green == WL3_COUNT(scenarios) - gated);
    printf("PASS path_preview_guard negative control: the inverted decision fails all %zu scenarios that reach a gate\n", gated);
}
static void test_line_fallbacks(void) {
    scenario s = *find(PPG_BAR_ABILITY, false, false);
    outcome o;
    instance_unreadable = true;
    o = run(&s);
    instance_unreadable = false;
    CHECK(!o.raised && o.value == ABILITY_COST && o.lines == 1);
    CHECK(strstr(last_line, "?, AP preview for ? on Alexandra (not the user): no movement path"));
    s.target = &nameless;
    o = run(&s);
    CHECK(!o.raised && o.value == ABILITY_COST && o.lines == 1);
    CHECK(strstr(last_line, "Alexandra, AP preview for ABL_Item_Consumable_Healing_MedHypo on ? (not the user)"));
    s = *find(PPG_TOOLTIP_DIRECT, false, false);
    s.target = &nameless;
    F(const char *, &alexandra, PC_NAME) = NULL;
    o = run(&s);
    F(const char *, &alexandra, PC_NAME) = "Alexandra";
    CHECK(!o.raised && o.value == ATTACK_AP && o.lines == 1 && strstr(last_line, "?, hover tooltip AP for a melee attack on net 77"));
    s.target = &viewless;
    o = run(&s);
    CHECK(!o.raised && o.lines == 1 && strstr(last_line, "Alexandra, hover tooltip AP for a melee attack on net 0 (not the user)"));
    s = *find(PPG_TAME_PROMPT, false, false);
    s.target = &alexandra;
    o = run(&s);
    CHECK(!o.raised && o.lines == 1 && strstr(last_line, "Alexandra, tame or hack prompt AP for a move then use on net 5 (the user)"));
    printf("PASS path_preview_guard line fallbacks: with InputManager.instance unreadable, a target with no name or no "
           "network view, or a user with no displayName, the preview is still fixed and the line still written, with ? or "
           "net 0 for what is missing; a gate whose target is its user says so\n");
}
static bool line_counts(ppg_site site) {
    char count[32];
    snprintf(count, sizeof(count), "(%u so far)", guarded[site]);
    return strstr(last_line, count) != NULL;
}
static void test_gate_lines(void) {
    const scenario *s = find(PPG_TOOLTIP_DIRECT, false, false);
    scenario other = *s, by_kodiak = *s;
    int before;
    unsigned guarded_before;
    other.target = &nameless;
    by_kodiak.user = &kodiak;
    CHECK(run(s).lines == 1 && line_counts(s->site));
    before = logs;
    guarded_before = guarded[s->site];
    for (int i = 0; i < 5; ++i) { fake_now += WL3_PPG_REPEAT_MS - 1; CHECK(!hit(s).raised); }
    CHECK(logs == before && guarded[s->site] == guarded_before + 5);
    fake_now += 16;
    CHECK(hit(&by_kodiak).lines == 1 && strstr(last_line, "Kodiak, hover tooltip AP for a melee attack on net 412") &&
          line_counts(s->site));
    fake_now += 16;
    CHECK(hit(&by_kodiak).lines == 0);
    fake_now += WL3_PPG_REPEAT_MS;
    CHECK(hit(&by_kodiak).lines == 1 && strstr(last_line, "Kodiak, hover tooltip AP for a melee attack on net 412"));
    memset(logged, 0, sizeof(logged));
    before = logs;
    for (unsigned i = 0; i < MAX_LINES + 4; ++i) {
        fake_now += 16;
        CHECK(!hit(i % 2 ? &other : s).raised);
    }
    CHECK(logs - before == (int)MAX_LINES && logged[s->site].lines == MAX_LINES);
    CHECK(strstr(last_line, "this preview's later lines are dropped"));
    printf("PASS path_preview_guard gate lines: hover hits that repeat the last line's user and target less than %u ms "
           "apart write nothing, however long they go on, but are counted; another user on the same target writes a line, "
           "with the count so far; so does the same pair after %u ms without hits, as after a reload; %u lines a site, the "
           "last one saying so\n", WL3_PPG_REPEAT_MS, WL3_PPG_REPEAT_MS, MAX_LINES);
}
static void test_bar_lines(void) {
    const scenario *s = find(PPG_BAR_ABILITY, false, false);
    scenario other = *s, by_kodiak = *s;
    int before;
    other.target = &nameless;
    by_kodiak.user = &kodiak;
    by_kodiak.ability = &cannon;
    CHECK(run(s).lines == 1 && line_counts(s->site));
    fake_now += 16;
    CHECK(hit(s).lines == 0);
    fake_now += 16;
    CHECK(hit(&by_kodiak).lines == 1 && strstr(last_line, "Kodiak, AP preview for ABL_Kodiak_Cannon on Alexandra (not the user)"));
    fake_now += WL3_PPG_REPEAT_MS;
    CHECK(hit(&by_kodiak).lines == 1);
    memset(logged, 0, sizeof(logged));
    before = logs;
    for (unsigned i = 0; i < MAX_LINES + 4; ++i) {
        fake_now += 16;
        CHECK(!hit(i % 2 ? &other : s).raised);
    }
    CHECK(logs - before == (int)MAX_LINES && logged[s->site].lines == MAX_LINES);
    CHECK(strstr(last_line, "this preview's later lines are dropped"));
    printf("PASS path_preview_guard AP bar lines: through the entry detour, a repeated preview writes nothing, another "
           "user or the same pair after %u ms without hits writes a line, and %u lines a site, the last one saying so\n",
           WL3_PPG_REPEAT_MS, MAX_LINES);
}
static void test_admit(void) {
    wl3_ppg_lines site = {0};
    CHECK(wl3_ppg_admit(&site, 1, 2, 50, 4) == WL3_PPG_WRITE);
    CHECK(wl3_ppg_admit(&site, 1, 2, 50 + WL3_PPG_REPEAT_MS - 1, 4) == WL3_PPG_QUIET);
    CHECK(wl3_ppg_admit(&site, 1, 2, 50 + 2 * WL3_PPG_REPEAT_MS - 2, 4) == WL3_PPG_QUIET);
    CHECK(wl3_ppg_admit(&site, 1, 2, 50 + 3 * WL3_PPG_REPEAT_MS - 2, 4) == WL3_PPG_WRITE);
    CHECK(wl3_ppg_admit(&site, 1, 4, 50 + 3 * WL3_PPG_REPEAT_MS, 4) == WL3_PPG_WRITE);
    CHECK(wl3_ppg_admit(&site, 3, 4, 50 + 3 * WL3_PPG_REPEAT_MS, 4) == WL3_PPG_WRITE_LAST);
    CHECK(wl3_ppg_admit(&site, 1, 2, 50 + 3 * WL3_PPG_REPEAT_MS, 4) == WL3_PPG_QUIET && site.lines == 4);
    printf("PASS path_preview_guard line rule: a repeat of the last line's pair is quiet while hits come less than %u ms "
           "apart and written again after that; another user or target writes; the budget's last line says so and "
           "nothing follows it\n", WL3_PPG_REPEAT_MS);
}

/* ---- the windows and the code around the gate sites, against the image ---------------------------------------- */
#define IS_TARGET_IN_RANGE_RVA 0x8289D0u
#define RAISE_HELPER_RVA 0x2F1270u
static int read_image(FILE *f, uint32_t rva, unsigned char *out, size_t n) {
    unsigned char header[4096];
    uint32_t pe, count, optional, i;
    if (_fseeki64(f, 0, SEEK_SET) || fread(header, 1, sizeof(header), f) != sizeof(header)) return 0;
    pe = *(uint32_t *)(header + 0x3c); count = *(uint16_t *)(header + pe + 6); optional = *(uint16_t *)(header + pe + 20);
    for (i = 0; i < count; i++) {
        unsigned char *sec = header + pe + 24 + optional + 40 * i;
        uint32_t vsize = *(uint32_t *)(sec + 8), va = *(uint32_t *)(sec + 12), raw = *(uint32_t *)(sec + 20);
        if (rva >= va && rva + n <= va + vsize) return !_fseeki64(f, (long long)raw + (rva - va), SEEK_SET) && fread(out, 1, n, f) == n;
    }
    return 0;
}
static uint32_t rel32_target(uint32_t rva, const unsigned char *operand, unsigned end) {
    int32_t rel;
    memcpy(&rel, operand, 4);
    return rva + end + (uint32_t)rel;
}
static uint32_t branch_target(FILE *f, uint32_t rva, bool rel32, unsigned char jcc) {
    unsigned char b[6];
    if (rel32) return read_image(f, rva, b, 6) && b[0] == 0x0f && b[1] == jcc ? rel32_target(rva, b + 2, 6) : 0;
    return read_image(f, rva, b, 2) && b[0] == jcc ? rva + 2 + (uint32_t)(int32_t)(signed char)b[1] : 0;
}
static bool calls(FILE *f, uint32_t rva, uint32_t callee) {
    unsigned char b[5];
    return read_image(f, rva, b, 5) && b[0] == 0xe8 && rel32_target(rva, b + 1, 5) == callee;
}
static bool reads(FILE *f, uint32_t rva, const char *bytes, size_t n) {
    unsigned char b[16];
    return n <= sizeof(b) && read_image(f, rva, b, n) && !memcmp(b, bytes, n);
}
/* From the AP bar ability's continuation (VA 0x18095E0D2): the saved registers restored, add rsp,0B0h, pop r14/rdi/rbp,
 * ret. */
static const unsigned char epilogue[] = {0x4c, 0x8b, 0xbc, 0x24, 0xa0, 0x00, 0x00, 0x00, 0x4c, 0x8b, 0xac, 0x24, 0xa8, 0x00, 0x00, 0x00, 0x4c, 0x8b,
    0xa4, 0x24, 0xe0, 0x00, 0x00, 0x00, 0x48, 0x8b, 0xb4, 0x24, 0xd8, 0x00, 0x00, 0x00, 0x0f, 0x28, 0xb4, 0x24, 0x90, 0x00, 0x00, 0x00, 0x48, 0x8b,
    0x9c, 0x24, 0xd0, 0x00, 0x00, 0x00, 0x48, 0x81, 0xc4, 0xb0, 0x00, 0x00, 0x00, 0x41, 0x5e, 0x5f, 0x5d, 0xc3};
static void test_image(const char *path) {
    FILE *f = NULL;
    unsigned char bytes[64];
    static const uint32_t raises[PPG_SITES] = {[PPG_BAR_ABILITY] = 0x95E29F, [PPG_BAR_MELEE] = 0x95E29F, [PPG_TOOLTIP_DIRECT] = 0x933721,
                                               [PPG_TOOLTIP_HOSTILE] = 0x933721, [PPG_TAME_TOOLTIP] = 0x934564,
                                               [PPG_TAME_PROMPT] = 0xAA2A4C};
    static const unsigned char loads[PPG_SITES][3] = {[PPG_BAR_ABILITY] = {0x48, 0x8b, 0x83}, [PPG_BAR_MELEE] = {0x48, 0x8b, 0x83},
        [PPG_TOOLTIP_DIRECT] = {0x48, 0x8b, 0x87}, [PPG_TOOLTIP_HOSTILE] = {0x48, 0x8b, 0x87}, [PPG_TAME_TOOLTIP] = {0x48, 0x8b, 0x87},
        [PPG_TAME_PROMPT] = {0x48, 0x8b, 0x83}};
    if (!path) { printf("SKIP path_preview_guard image: no GameAssembly.dll given\n"); return; }
    if (fopen_s(&f, path, "rb") || !f) { printf("FAIL path_preview_guard: cannot open %s\n", path); ++errors; return; }
    for (size_t i = 0; i < WL3_COUNT(hooks); ++i) {
        const wl3_site *w = &hooks[i].site;
        CHECK(w->length <= sizeof(bytes));
        CHECK(!w->mask && !w->fixup_count && hooks[i].stolen >= 5 && hooks[i].stolen <= w->length);
        CHECK(read_image(f, w->rva, bytes, w->length) && !memcmp(bytes, w->expected, w->length));
    }
    for (int s = 0; s < (int)PPG_SITES; ++s) {
        uint32_t rva = hooks[s].site.rva;
        /* the path load (mov r64,[mob+240h]), its test and its je to the function's raise */
        CHECK(!memcmp(hooks[s].site.expected, loads[s], 3) && !memcmp(hooks[s].site.expected + 3, "\x40\x02\x00\x00", 4));
        CHECK(hooks[s].site.expected[JE_AT] == 0x0f && hooks[s].site.expected[JE_AT + 1] == 0x84);
        CHECK(rel32_target(rva, hooks[s].site.expected + JE_AT + 2, JE_AT + 6) == raises[s] && calls(f, raises[s], RAISE_HELPER_RVA));
        CHECK(branch_target(f, base[s].branch, base[s].rel32, base[s].jcc) == base[s].continuation);
        CHECK(base[s].run <= hooks[s].site.length && base[s].branch + (base[s].rel32 ? 6 : 2) == base[s].site);
    }
    /* IsTargetInRange; test al,al right before the in-range jne (the hostile tooltip's is at VA 0x180933100) */
    CHECK(calls(f, 0x95E0B3, IS_TARGET_IN_RANGE_RVA) && calls(f, 0x95E040, IS_TARGET_IN_RANGE_RVA) && calls(f, 0x932281, IS_TARGET_IN_RANGE_RVA));
    CHECK(calls(f, 0x9330F9, IS_TARGET_IN_RANGE_RVA) && branch_target(f, 0x933100, false, 0x75) == 0x93314C);
    CHECK(calls(f, 0x93430E, IS_TARGET_IN_RANGE_RVA) && reads(f, 0x934313, "\x84\xc0", 2));
    CHECK(calls(f, 0xAA28F8, IS_TARGET_IN_RANGE_RVA) && reads(f, 0xAA28FD, "\x84\xc0", 2));
    /* the tame and hack texts' canMoveAndUse check (cmp byte [rax+71h],0) and its je to the continuation */
    CHECK(reads(f, 0x9342AF, "\x80\x78\x71\x00", 4) && branch_target(f, 0x9342B3, true, 0x84) == 0x934410);
    CHECK(reads(f, 0xAA28A2, "\x80\x78\x71\x00", 4) && branch_target(f, 0xAA28A6, false, 0x74) == 0xAA2914);
    CHECK(read_image(f, 0x95E0D2, bytes, sizeof(epilogue)) && !memcmp(bytes, epilogue, sizeof(epilogue)));
    /* the AP bar melee's continuation: mov [rdi+48h],r14d (previewCost); jmp to the epilogue */
    CHECK(read_image(f, 0x95E05D, bytes, 6) && !memcmp(bytes, "\x44\x89\x77\x48\xeb", 5) && 0x95E063u + bytes[5] == 0x95E0D2u);
    /* the tame tooltip's continuation reads the sum: test ebx,ebx */
    CHECK(reads(f, 0x934410, "\x85\xdb", 2));
    /* the mob registers: rbx = InputManager.instance's currentSelectedPc in UpdatePreviewCost and the tame prompt, rdi
     * in the tooltip branches and the tame tooltip */
    CHECK(reads(f, 0x95DD90, "\x48\x8b\x5b\x58", 4) && reads(f, 0xAA283E, "\x48\x8b\x5b\x58", 4));
    CHECK(reads(f, 0x9320DF, "\x48\x8b\x7f\x58", 4) && reads(f, 0x932E87, "\x48\x8b\x7f\x58", 4) && reads(f, 0x933FDA, "\x48\x8b\x7f\x58", 4));
    /* the tame targets: SetInteractTooltipText's prologue (mov [rsp+20h],r9d; four pushes; sub rsp,68h) and its
     * mov rdx,[rsp+0B0h] for IsTargetInRange; GetTameOrHackAbilityInteractionText's mov r14,rdx and mov rdx,r14 */
    CHECK(reads(f, 0x933F50, "\x44\x89\x4c\x24\x20\x53\x57\x41\x54\x41\x55\x48\x83\xec\x68", 15) &&
          reads(f, 0x9342DC, "\x48\x8b\x94\x24\xb0\x00\x00\x00", 8));
    CHECK(reads(f, 0xAA26E3, "\x4c\x8b\xf2", 3) && reads(f, 0xAA28E1, "\x49\x8b\xd6", 3));
    fclose(f);
    printf("PASS path_preview_guard image: the seven windows match the image; each gate site loads lastCombatPath through "
           "the selected character's register, its je reaches the function's raise, and the base game's branch the copies "
           "stand in for lands on the continuation they place (the AP bar's epilogue or cost store, past the tooltips' and "
           "the tame or hack texts' sums); the tame texts' targets are where the gates read them\n");
}

int main(int argc, char **argv) {
    setvbuf(stdout, NULL, _IONBF, 0);
    CHECK(wl3_ppg_decide(true) == WL3_PPG_ADD_PATH && wl3_ppg_decide(false) == WL3_PPG_SKIP_PATH);
    set_names();
    if (!make_sites()) { printf("FAIL path_preview_guard: the site copies could not be hooked\n"); return 1; }
    if (!test_post()) { printf("FAIL path_preview_guard: post_init refused the copies; nothing else can run\n"); return 1; }
    test_guard();
    test_base_when_inactive();
    test_inverted_decision_goes_red();
    test_line_fallbacks();
    test_admit();
    test_gate_lines();
    test_bar_lines();
    test_image(argc > 1 ? argv[1] : NULL);
    for (int s = 0; s < (int)PPG_SITES; ++s) CHECK(wl3_restore(&plans[s], engine_log));
    if (errors) { printf("path_preview_guard tests: %d failures of %d checks\n", errors, checks); return 1; }
    printf("PASS path_preview_guard: %d checks\n", checks);
    return 0;
}
