/* deferred_crouch_guard and anim_crouch_api: the skip rule; anim_crouch_api's real hook on fake objects, with the guard
 * and an observer, and MobAnimManager.Crouch's original as the base game runs it (it raises combatCrouch); post_init and
 * the two features' descriptors; and, against the image, the hook's window, Crouch's one direct call (Mob.SetCrouched's),
 * the image's one reference to Crouch's MethodInfo (the deferred Crouch's Action, in SetAnimationController) and the
 * delegate returns after System.Action.Invoke's four indirect calls, which LifeCycleManager.LateUpdate calls.
 * Usage: test_deferred_crouch_guard [GameAssembly.dll]. */
#include <windows.h>
#include "../src/features/anim_crouch_api.c"
#include "../src/features/deferred_crouch_guard.c"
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
            printf("FAIL deferred_crouch_guard %s: %s (line %d)\n", scenario, #expr, __LINE__);                           \
            ++failures;                                                                                                   \
        }                                                                                                                 \
    } while (0)

/* ---- the game's layouts (dump.cs) and return addresses ---- */
#define G_ANIM_MOB 0x50u
#define G_MOB_IS_CROUCHED 0x228u
#define RET_SET_CROUCHED 0x82FD2Fu
#define CROUCH_RVA 0xAB9D80u
#define SET_BOOL_RVA 0x2AB8A50u
#define CALL_AFTER_REAL_TIME_RVA 0x286F6F0u
#define METHOD_CROUCH_RVA 0x3C75BB0u
#define ACTION_INVOKE_RVA 0x8E5190u
#define ACTION_INVOKE_END 0x8E531Bu

/* ---- stand-ins ---- */
typedef struct {
    unsigned char raw[0x300];
    uint32_t net;
    bool combat_crouch;
} fobj;
static fobj pc, anim;
static bool api_on = true, guard_on = true, netid_bound = true, netid_raises, netid_no_box, unbox_unbound;
static char log_text[16384];
static int lines;
int wl3_feature_active(const wl3_feature *f) { return (f == &anim_crouch_api && api_on) || (f == &deferred_crouch_guard && guard_on); }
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
static char behaviour_klass, netid_method;
Il2CppClass *wl3_class(const char *ns, const char *name) {
    return !strcmp(ns, "UnityEngine.Networking") && !strcmp(name, "NetworkBehaviour") ? (Il2CppClass *)&behaviour_klass : NULL;
}
const MethodInfo *wl3_method(Il2CppClass *k, const char *name, int argc) {
    return netid_bound && k == (Il2CppClass *)&behaviour_klass && !strcmp(name, "get_netId") && !argc ? (const MethodInfo *)&netid_method : NULL;
}
/* As ui_api answers: no result for a method that didn't bind or a call that raised; unbox NULL for no box, and for every
 * box while its il2cpp_object_unbox export is unbound. */
int wl3_ui_invoke_quiet(const MethodInfo *m, void *object, void **args, void **result) {
    (void)args;
    *result = NULL;
    if (m != (const MethodInfo *)&netid_method || !object || netid_raises) return 0;
    if (!netid_no_box) *result = &((fobj *)object)->net;
    return 1;
}
void *wl3_ui_unbox(void *o) { return o && !unbox_unbound ? o : NULL; }
/* The detour's caller: the return address the game's call into it would leave. */
static uint32_t caller_rva;
DWORD wl3_rva_of(const void *address) {
    (void)address;
    return caller_rva;
}
static uint64_t now;
static uint64_t fake_clock(void) { return now; }

/* MobAnimManager.Crouch (0xAB9D80): Animator.SetBool(animator, animParams.combatCrouch, true). */
static int crouches;
static void *crouch_got;
static const MethodInfo *crouch_m_got;
static void model_crouch(void *manager, const MethodInfo *m) {
    ++crouches;
    crouch_got = manager;
    crouch_m_got = m;
    if (manager) ((fobj *)manager)->combat_crouch = true;
}
#define CROUCH_M ((const MethodInfo *)(uintptr_t)0x77)
static void crouch_from(uint32_t ret, void *manager) {
    caller_rva = ret;
    anim_crouch_detour(manager, CROUCH_M);
    caller_rva = 0;
}
typedef enum { OBSERVE_RUN, OBSERVE_RUN_TWICE, OBSERVE_NONE } observe_kind;
static observe_kind observe;
static int observed;
static uint32_t observed_caller;
static bool observed_ran, observed_again, bool_before, bool_after;
static void test_observer(void *manager, uint32_t caller, wl3_anim_crouch_call *call) {
    ++observed;
    observed_caller = caller;
    bool_before = ((fobj *)manager)->combat_crouch;
    if (observe != OBSERVE_NONE) observed_ran = wl3_anim_crouch_run(call);
    if (observe == OBSERVE_RUN_TWICE) observed_again = wl3_anim_crouch_run(call);
    bool_after = ((fobj *)manager)->combat_crouch;
}
static void other_observer(void *manager, uint32_t caller, wl3_anim_crouch_call *call) { (void)manager, (void)caller, (void)call; }
static bool other_guard(void *manager, uint32_t caller) { return manager && caller; }
static void reset(const char *name) {
    scenario = name;
    memset(&pc, 0, sizeof(pc));
    memset(&anim, 0, sizeof(anim));
    pc.net = 4021;
    F(void *, &anim, G_ANIM_MOB) = &pc;
    clear_log();
    api_on = guard_on = netid_bound = true;
    netid_raises = netid_no_box = unbox_unbound = false;
    crouches = observed = 0;
    crouch_got = NULL;
    crouch_m_got = NULL;
    observe = OBSERVE_RUN;
    observed_caller = 0;
    observed_ran = observed_again = bool_before = bool_after = false;
    anim_crouch_original = model_crouch;
    (void)wl3_anim_crouch_set_guard(NULL);
    (void)wl3_anim_crouch_set_observer(NULL);
    memset(&dcg_rate, 0, sizeof(dcg_rate));
    dcg_skipped = 0;
    now = 10000;
    dcg_clock_ms = fake_clock;
}
static void crouched(bool on) { F(bool, &pc, G_MOB_IS_CROUCHED) = on; }
static void guard_registered(void) {
    CHECK(dcg_post() && anim_crouch_guard_slot == dcg_guard);
    clear_log();
}

static void test_rule(void) {
    scenario = "rule: a Crouch through a delegate doesn't run while the character isn't crouched; crouched, it runs";
    for (unsigned i = 0; i < WL3_ACTION_INVOKE_CALLS; ++i)
        CHECK(wl3_dcg_skips(wl3_action_invoke_returns[i], false) && !wl3_dcg_skips(wl3_action_invoke_returns[i], true));
    scenario = "rule: every other caller runs, crouched or not: Mob.SetCrouched's, an unlisted one, none, an indirect call's own address";
    CHECK(!wl3_dcg_skips(RET_SET_CROUCHED, false) && !wl3_dcg_skips(0x1234567u, false) && !wl3_dcg_skips(0, false) && !wl3_dcg_skips(0x8E5228u, false));
    CHECK(wl3_through_action_invoke(0x8E52EFu) && !wl3_through_action_invoke(0x8E52EEu) && !wl3_through_action_invoke(0x8E52F0u));
}

static void test_guard(void) {
    char line[200];
    reset("guard: the deferred Crouch on a standing character doesn't run, and the skip is an info line naming the character");
    guard_registered();
    crouched(false);
    crouch_from(wl3_action_invoke_returns[0], &anim);
    CHECK(crouches == 0 && !anim.combat_crouch && dcg_skipped == 1 &&
          !strcmp(log_text, "deferred_crouch_guard: net=4021: the deferred MobAnimManager.Crouch didn't run, as Mob.isCrouched is 0 (1 skipped on this peer)\n"));
    reset("guard: on a crouched character the deferred Crouch runs, through each of the four returns, with its own arguments and no line");
    guard_registered();
    crouched(true);
    for (unsigned i = 0; i < WL3_ACTION_INVOKE_CALLS; ++i) crouch_from(wl3_action_invoke_returns[i], &anim);
    CHECK(crouches == 4 && crouch_got == &anim && crouch_m_got == CROUCH_M && anim.combat_crouch && lines == 0 && dcg_skipped == 0);
    reset("guard: Mob.SetCrouched's Crouch and an unlisted caller's run, with isCrouched read 0 too");
    guard_registered();
    crouched(false);
    crouch_from(RET_SET_CROUCHED, &anim);
    crouch_from(0x1234567u, &anim);
    CHECK(crouches == 2 && anim.combat_crouch && lines == 0 && dcg_skipped == 0);
    reset("guard: a manager with no mob, and no manager, run as in the base game");
    guard_registered();
    F(void *, &anim, G_ANIM_MOB) = NULL;
    crouch_from(wl3_action_invoke_returns[0], &anim);
    crouch_from(wl3_action_invoke_returns[0], NULL);
    CHECK(crouches == 2 && crouch_got == NULL && lines == 0 && dcg_skipped == 0);
    reset("guard: with the guard's feature inactive the deferred Crouch on a standing character runs, as in the base game");
    guard_registered();
    guard_on = false;
    crouched(false);
    crouch_from(wl3_action_invoke_returns[1], &anim);
    CHECK(crouches == 1 && anim.combat_crouch && lines == 0 && dcg_skipped == 0);
    reset("guard: get_netId unbound, raising, answering no box, or the unbox export unbound: the skip still happens and its line reads net=0");
    netid_bound = false;
    guard_registered();
    crouched(false);
    crouch_from(wl3_action_invoke_returns[0], &anim);
    netid_bound = true;
    CHECK(dcg_post());
    netid_raises = true;
    crouch_from(wl3_action_invoke_returns[1], &anim);
    netid_raises = false;
    netid_no_box = true;
    crouch_from(wl3_action_invoke_returns[2], &anim);
    netid_no_box = false;
    unbox_unbound = true;
    crouch_from(wl3_action_invoke_returns[3], &anim);
    CHECK(crouches == 0 && !anim.combat_crouch && dcg_skipped == 4 && count_of("deferred_crouch_guard: net=0: the deferred MobAnimManager.Crouch didn't run") == 4 &&
          count_of("deferred_crouch_guard: net=") == 4);
    reset("guard: with no guard registered (its offset check failed, so its post_init never ran) every call runs");
    crouched(false);
    crouch_from(wl3_action_invoke_returns[2], &anim);
    CHECK(crouches == 1 && anim.combat_crouch);
    reset("guard: past the line burst a skip still skips and its line drops; the next line says how many were dropped");
    guard_registered();
    crouched(false);
    for (unsigned i = 0; i < WL3_TURNLOG_BURST + 2u; ++i) crouch_from(wl3_action_invoke_returns[3], &anim);
    CHECK(crouches == 0 && dcg_skipped == WL3_TURNLOG_BURST + 2u && count_of("didn't run") == (int)WL3_TURNLOG_BURST);
    now += WL3_TURNLOG_REFILL_MS;
    crouch_from(wl3_action_invoke_returns[3], &anim);
    snprintf(line, sizeof(line), "deferred_crouch_guard: 2 lines were dropped by the rate limit\ndeferred_crouch_guard: net=4021: "
                                 "the deferred MobAnimManager.Crouch didn't run, as Mob.isCrouched is 0 (%u skipped on this peer)\n",
             WL3_TURNLOG_BURST + 3u);
    CHECK(crouches == 0 && logged(line));
    reset("guard: the last line before the total says so");
    guard_registered();
    crouched(false);
    dcg_rate.primed = true;
    dcg_rate.stamp = now;
    dcg_rate.tokens = 1;
    dcg_rate.written = WL3_TURNLOG_TOTAL - 1u;
    crouch_from(wl3_action_invoke_returns[0], &anim);
    crouch_from(wl3_action_invoke_returns[0], &anim);
    CHECK(crouches == 0 && lines == 2 && logged("(1 skipped on this peer)\ndeferred_crouch_guard: the lines reach their limit after this one\n"));
}

static void test_observer_hand_over(void) {
    reset("observer: it runs each call once through wl3_anim_crouch_run and reads the bool before and after; a skip answers false and "
          "leaves the bool down, a run answers true with the call's own arguments");
    guard_registered();
    CHECK(wl3_anim_crouch_set_observer(test_observer));
    crouched(false);
    crouch_from(wl3_action_invoke_returns[0], &anim);
    CHECK(observed == 1 && observed_caller == wl3_action_invoke_returns[0] && !observed_ran && !bool_before && !bool_after && crouches == 0);
    crouched(true);
    crouch_from(wl3_action_invoke_returns[0], &anim);
    CHECK(observed == 2 && observed_ran && !bool_before && bool_after && crouches == 1 && crouch_got == &anim && crouch_m_got == CROUCH_M);
    reset("observer: a second run of a call runs nothing and answers as the first, a run and a skip alike");
    CHECK(wl3_anim_crouch_set_observer(test_observer));
    observe = OBSERVE_RUN_TWICE;
    crouched(true);
    crouch_from(RET_SET_CROUCHED, &anim);
    CHECK(crouches == 1 && observed_ran && observed_again);
    guard_registered();
    crouched(false);
    anim.combat_crouch = false;
    crouch_from(wl3_action_invoke_returns[1], &anim);
    CHECK(crouches == 1 && !observed_ran && !observed_again && !anim.combat_crouch);
    reset("observer: a call the observer didn't run is run after it, and the guard still decides");
    CHECK(wl3_anim_crouch_set_observer(test_observer));
    observe = OBSERVE_NONE;
    crouched(false);
    crouch_from(wl3_action_invoke_returns[2], &anim);
    CHECK(observed == 1 && !bool_after && crouches == 1 && anim.combat_crouch);
    guard_registered();
    anim.combat_crouch = false;
    crouch_from(wl3_action_invoke_returns[2], &anim);
    CHECK(observed == 2 && crouches == 1 && !anim.combat_crouch && dcg_skipped == 1);
    reset("observer: with anim_crouch_api inactive every call runs with its own arguments, and neither slot is asked");
    guard_registered();
    CHECK(wl3_anim_crouch_set_observer(test_observer));
    api_on = false;
    crouched(false);
    crouch_from(wl3_action_invoke_returns[0], &anim);
    CHECK(crouches == 1 && crouch_got == &anim && crouch_m_got == CROUCH_M && anim.combat_crouch && observed == 0 && dcg_skipped == 0 && lines == 0);
    reset("slots: one guard and one observer; a second one is refused, the same one again and NULL are accepted");
    CHECK(wl3_anim_crouch_set_guard(dcg_guard) && wl3_anim_crouch_set_guard(dcg_guard) && !wl3_anim_crouch_set_guard(other_guard) &&
          anim_crouch_guard_slot == dcg_guard);
    CHECK(wl3_anim_crouch_set_guard(NULL) && wl3_anim_crouch_set_guard(other_guard) && anim_crouch_guard_slot == other_guard);
    CHECK(wl3_anim_crouch_set_observer(test_observer) && !wl3_anim_crouch_set_observer(other_observer) && anim_crouch_observer_slot == test_observer &&
          wl3_anim_crouch_set_observer(NULL) && wl3_anim_crouch_set_observer(other_observer) && anim_crouch_observer_slot == other_observer);
}

static bool declared(const wl3_offset_check *o, size_t n, const char *klass, const char *field, size_t at) {
    for (size_t i = 0; i < n; ++i)
        if (!*o[i].namespaze && !strcmp(o[i].klass, klass) && !strcmp(o[i].field, field)) return o[i].expected == at;
    return false;
}
static void test_post(void) {
    reset("post_init: the guard registered, and a ready line with its line limit");
    CHECK(dcg_post() == 1 && anim_crouch_guard_slot == dcg_guard && dcg_netid_m == (const MethodInfo *)&netid_method &&
          logged("deferred_crouch_guard ready: the deferred MobAnimManager.Crouch runs only while its character is crouched, on every peer"));
    reset("post_init: get_netId unbound still registers the guard, and says its lines read net=0");
    netid_bound = false;
    CHECK(dcg_post() == 1 && anim_crouch_guard_slot == dcg_guard && !dcg_netid_m &&
          logged("deferred_crouch_guard: NetworkBehaviour.get_netId didn't bind, so its lines read net=0\ndeferred_crouch_guard ready: "));
    reset("post_init: anim_crouch_api's guard held by another feature fails, and leaves it there");
    CHECK(wl3_anim_crouch_set_guard(other_guard));
    CHECK(dcg_post() == 0 && anim_crouch_guard_slot == other_guard &&
          logged("deferred_crouch_guard post_init FAIL: anim_crouch_api's guard is another feature's"));
    scenario = "descriptors: the guard, flags 0, no sites, after anim_crouch_api and ui_api, its offsets dump.cs's; anim_crouch_api, flags 0, the one "
               "hook, no dependency, offset or post_init (so the framework activates it at its install)";
    CHECK(deferred_crouch_guard.flags == 0 && !deferred_crouch_guard.hook_count && !deferred_crouch_guard.patch_count && deferred_crouch_guard.post_init == dcg_post &&
          deferred_crouch_guard.dependency_count == 2 && !strcmp(dcg_deps[0], "anim_crouch_api") && !strcmp(dcg_deps[1], "ui_api"));
    CHECK(deferred_crouch_guard.offset_count == 2 && declared(dcg_offsets, WL3_COUNT(dcg_offsets), "MobAnimManager", "mob", G_ANIM_MOB) &&
          declared(dcg_offsets, WL3_COUNT(dcg_offsets), "Mob", "isCrouched", G_MOB_IS_CROUCHED));
    CHECK(anim_crouch_api.flags == 0 && anim_crouch_api.hook_count == 1 && !anim_crouch_api.patch_count && !anim_crouch_api.dependency_count &&
          !anim_crouch_api.offset_count && !anim_crouch_api.post_init && anim_crouch_hooks[0].site.rva == CROUCH_RVA && anim_crouch_hooks[0].stolen == 8 &&
          anim_crouch_hooks[0].detour == (void *)anim_crouch_detour && anim_crouch_hooks[0].original_storage == (void *)&anim_crouch_original);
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
static bool bytes_at(uint32_t rva, const char *expected, size_t n) {
    const unsigned char *code = at_rva(rva, n);
    return code && !memcmp(code, expected, n);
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
/* Every E8/E9 rel32 into target: a byte scan, so a match inside another instruction counts too. */
static unsigned branches_to(uint32_t target, uint32_t *first) {
    unsigned n = 0;
    for (unsigned i = 0; i < section_count; ++i)
        for (uint32_t at = 0; at + 5 <= sections[i].size; ++at) {
            const unsigned char *code = image + sections[i].raw + at;
            if ((code[0] == 0xE8 || code[0] == 0xE9) && sections[i].va + at + 5u + (uint32_t) * (const int32_t *)(code + 1) == target && n++ == 0) *first = sections[i].va + at;
        }
    return n;
}
/* Every 4 bytes that, read as a RIP-relative displacement ending its instruction, address target. */
static unsigned rip_refs_to(uint32_t target, uint32_t *first) {
    unsigned n = 0;
    for (unsigned i = 0; i < section_count; ++i)
        for (uint32_t at = 0; at + 4 <= sections[i].size; ++at)
            if (sections[i].va + at + 4u + (uint32_t) * (const int32_t *)(image + sections[i].raw + at) == target && n++ == 0) *first = sections[i].va + at;
    return n;
}
static void test_image(const char *path) {
    static const struct {
        uint32_t call;
        const char *bytes;
        size_t n;
    } invoke_calls[] = {{0x8E5228u, "\xff\xd7", 2}, {0x8E52A9u, "\x41\xff\xd0", 3}, {0x8E52E3u, "\xff\x10", 2}, {0x8E52EDu, "\xff\xd7", 2}};
    static const uint32_t late_update_calls[] = {0x2870824u, 0x2870A01u, 0x2870C30u, 0x287108Du};
    const wl3_site *s = &anim_crouch_hooks[0].site;
    const unsigned char *bytes;
    uint32_t first = 0;
    scenario = "image";
    if (!path) {
        printf("SKIP deferred_crouch_guard image checks: no GameAssembly.dll given\n");
        return;
    }
    if (!load_image(path)) {
        printf("FAIL deferred_crouch_guard: cannot read %s\n", path);
        ++failures;
        return;
    }
    scenario = "image: anim_crouch_api's window is MobAnimManager.Crouch's entry, exact and found once, and Crouch tail-jumps into Animator.SetBool";
    bytes = at_rva(s->rva, s->length);
    CHECK(bytes && !memcmp(bytes, s->expected, s->length) && !s->mask && !s->fixup_count && matches(s->expected, s->length) == 1);
    CHECK(bytes_at(0xAB9D9Cu, "\x41\xb0\x01", 3) && branch_to(0xAB9DA3u, 0xE9, SET_BOOL_RVA));
    scenario = "image: Crouch's one direct call is Mob.SetCrouched's, and the one reference to Crouch's MethodInfo builds the deferred Crouch's Action "
               "in SetAnimationController, before its CallAfterRealTimeSeconds";
    CHECK(branches_to(CROUCH_RVA, &first) == 1 && first == RET_SET_CROUCHED - 5u && branch_to(first, 0xE8, CROUCH_RVA));
    CHECK(rip_refs_to(METHOD_CROUCH_RVA, &first) == 1 && first == 0xABE2C2u && bytes_at(0xABE2BFu, "\x4c\x8b\x05", 3) &&
          branch_to(0xABE30Bu, 0xE8, CALL_AFTER_REAL_TIME_RVA));
    scenario = "image: System.Action.Invoke's body (0x8E5190, 0x18B bytes, the ret last) holds exactly as many indirect calls (FF /2) as the table, "
               "at the four calls below, and no far call or indirect jump (FF /3, FF /4)";
    {
        const unsigned char *body = at_rva(ACTION_INVOKE_RVA, ACTION_INVOKE_END - ACTION_INVOKE_RVA);
        unsigned calls = 0, jumps = 0, placed = 0;
        for (uint32_t k = 0; body && k + 1 < ACTION_INVOKE_END - ACTION_INVOKE_RVA; ++k) {
            unsigned reg = body[k + 1] >> 3 & 7u;
            if (body[k] != 0xFF) continue;
            if (reg == 2) {
                ++calls;
                for (unsigned i = 0; i < WL3_COUNT(invoke_calls); ++i)
                    placed += ACTION_INVOKE_RVA + k == invoke_calls[i].call + invoke_calls[i].n - 2u;
            }
            jumps += reg == 3 || reg == 4;
        }
        CHECK(body && calls == WL3_ACTION_INVOKE_CALLS && calls == WL3_COUNT(invoke_calls) && placed == calls && jumps == 0);
    }
    scenario = "image: the delegate returns follow System.Action.Invoke's four indirect calls, inside it, and LifeCycleManager.LateUpdate calls it";
    for (unsigned i = 0; i < WL3_ACTION_INVOKE_CALLS && i < WL3_COUNT(invoke_calls); ++i)
        CHECK(bytes_at(invoke_calls[i].call, invoke_calls[i].bytes, invoke_calls[i].n) &&
              wl3_action_invoke_returns[i] == invoke_calls[i].call + (uint32_t)invoke_calls[i].n && wl3_action_invoke_returns[i] > ACTION_INVOKE_RVA &&
              wl3_action_invoke_returns[i] < ACTION_INVOKE_END);
    CHECK(bytes_at(ACTION_INVOKE_END - 1u, "\xc3", 1));
    for (size_t i = 0; i < WL3_COUNT(late_update_calls); ++i) CHECK(branch_to(late_update_calls[i], 0xE8, ACTION_INVOKE_RVA));
    free(image);
}

int main(int argc, char **argv) {
    setvbuf(stdout, NULL, _IONBF, 0);
    test_rule();
    test_guard();
    test_observer_hand_over();
    test_post();
    test_image(argc > 1 ? argv[1] : NULL);
    if (failures) {
        printf("FAIL deferred_crouch_guard: %d of %d checks\n", failures, checks);
        return 1;
    }
    printf("PASS deferred_crouch_guard (%d checks): the rule; through anim_crouch_api's hook a Crouch from System.Action.Invoke doesn't run for "
           "a character with isCrouched 0 and is an info line (rate-limited; net=0 when get_netId gives no value), and every other call runs "
           "once with its own arguments, with the guard's feature or anim_crouch_api inactive and with no guard registered too; an observer "
           "runs each call once and a call it didn't run is run after it; one guard and one observer; post-init and the descriptors; the "
           "hook's window matches the image once, Crouch's one direct call is Mob.SetCrouched's, the one reference to Crouch's MethodInfo is "
           "the deferred Crouch's Action, System.Action.Invoke's body holds exactly the table's indirect calls, and the delegate returns "
           "follow them; LifeCycleManager.LateUpdate calls it\n",
           checks);
    return 0;
}
