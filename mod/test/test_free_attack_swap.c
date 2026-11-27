/* free_attack_swap: the verdict, and the real hook on fake objects (a Pc's and an NPC's equipment, the swap's original
 * as the base game runs it: deferred in a fight, at once otherwise or refused), against the image: the hook's window,
 * and Equipment.OnClientSwapPrimaryAndSecondaryWeapons's only callers being the RPC's body and its invoker, so the
 * clear runs at the RPC's arrival on every peer. Usage: test_free_attack_swap [GameAssembly.dll]. */
#include <windows.h>
#include "../src/features/free_attack_swap.c"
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
            printf("FAIL free_attack_swap %s: %s (line %d)\n", scenario, #expr, __LINE__);                                \
            ++failures;                                                                                                   \
        }                                                                                                                 \
    } while (0)

/* ---- stand-ins ---- */
typedef struct {
    unsigned char raw[0x480];
    int kind;
    uint32_t net;
} fobj;
enum { K_PC = 1, K_NPC };
static fobj pc, npc, pc_equipment, npc_equipment;
static bool feature_on = true, bound = true;
static char log_text[8192];
static int lines;
int wl3_feature_active(const wl3_feature *f) { return f == &free_attack_swap && feature_on; }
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
static char pc_klass, npc_klass;
Il2CppClass *wl3_class(const char *ns, const char *name) {
    (void)ns;
    return bound && !strcmp(name, "Pc") ? (Il2CppClass *)&pc_klass : !strcmp(name, "NetworkBehaviour") ? (Il2CppClass *)&npc_klass : NULL;
}
static Il2CppClass *fake_class_of(Il2CppObject *o) { return ((fobj *)o)->kind == K_PC ? (Il2CppClass *)&pc_klass : (Il2CppClass *)&npc_klass; }
static bool fake_assignable(Il2CppClass *to, Il2CppClass *from) { return to == from; }
FARPROC wl3_il2cpp_export(const char *name) {
    if (!strcmp(name, "il2cpp_object_get_class")) return (FARPROC)fake_class_of;
    if (!strcmp(name, "il2cpp_class_is_assignable_from")) return (FARPROC)fake_assignable;
    return NULL;
}
static int netid_method;
const MethodInfo *wl3_method(Il2CppClass *k, const char *name, int argc) {
    (void)k;
    (void)argc;
    return !strcmp(name, "get_netId") ? (const MethodInfo *)&netid_method : NULL;
}
int wl3_ui_invoke_checked(const MethodInfo *m, void *object, void **args, void **result) {
    (void)args;
    if (m != (const MethodInfo *)&netid_method || !object) return 0;
    *result = &((fobj *)object)->net;
    return 1;
}
void *wl3_ui_unbox(void *o) { return o; }
bool wl3_move_sync_query(uint32_t net, wl3_ms_info *out) {
    memset(out, 0, sizeof(*out));
    out->known = net == 21;
    out->count = 7;
    return out->known;
}

/* The base game's Equipment.OnClientSwapPrimaryAndSecondaryWeapons: refused, deferred to the holster (in a fight with
 * no window open), or run at once, whose EventInfo_WeaponsSwapped clears the free attack inside the call. */
typedef enum { SWAP_REFUSED, SWAP_DEFERRED, SWAP_AT_ONCE } swap_kind;
static swap_kind next_swap;
static int originals;
static void *original_equipment;
static const MethodInfo *original_m;
static bool original_stub(void *equipment, const MethodInfo *m) {
    fobj *mob = F(fobj *, equipment, EQUIPMENT_MOB);
    ++originals;
    original_equipment = equipment;
    original_m = m;
    if (next_swap == SWAP_AT_ONCE && mob->kind == K_PC) F(bool, mob, PC_FREE_ATTACK) = false;
    return next_swap != SWAP_REFUSED;
}
static void reset(const char *name) {
    scenario = name;
    memset(&pc, 0, sizeof(pc));
    memset(&npc, 0, sizeof(npc));
    pc.kind = K_PC;
    pc.net = 21;
    npc.kind = K_NPC;
    npc.net = 61;
    F(void *, &pc_equipment, EQUIPMENT_MOB) = &pc;
    F(void *, &npc_equipment, EQUIPMENT_MOB) = &npc;
    F(bool, &pc, MOB_IN_COMBAT) = F(bool, &npc, MOB_IN_COMBAT) = true;
    F(int, &pc, MOB_AP) = 6;
    F(bool, &pc, PC_FREE_ATTACK) = true;
    F(bool, &npc, PC_FREE_ATTACK) = true;
    log_text[0] = 0;
    lines = originals = 0;
    feature_on = bound = true;
    next_swap = SWAP_DEFERRED;
    memset(&rate, 0, sizeof(rate));
    swap_original = original_stub;
    class_of = fake_class_of;
    assignable = fake_assignable;
    pc_class = (Il2CppClass *)&pc_klass;
    netid_m = (const MethodInfo *)&netid_method;
}
static bool arrives(fobj *equipment) { return swap_detour(equipment, (const MethodInfo *)(uintptr_t)0x77); }

static void test_verdict(void) {
    scenario = "verdict";
    CHECK(wl3_fas_after_swap(false, true, true) == WL3_FAS_NOT_PC);
    CHECK(wl3_fas_after_swap(true, false, true) == WL3_FAS_REFUSED);
    CHECK(wl3_fas_after_swap(true, true, true) == WL3_FAS_CLEAR);
    CHECK(wl3_fas_after_swap(true, true, false) == WL3_FAS_NO_FREE_ATTACK);
    CHECK(!strcmp(wl3_fas_verdict_name(WL3_FAS_CLEAR), "accepted, free attack cleared"));
}
static void test_hook(void) {
    reset("a deferred swap in a fight clears the free attack at its arrival, once, with the base call's arguments and result");
    CHECK(arrives(&pc_equipment) && originals == 1 && original_equipment == &pc_equipment && original_m == (const MethodInfo *)(uintptr_t)0x77);
    CHECK(!F(bool, &pc, PC_FREE_ATTACK) && F(int, &pc, MOB_AP) == 6);
    CHECK(logged("free_attack_swap: net=21 rpc count 7 weapon switch arrived (accepted, free attack cleared): nextAttackFree 1 -> 0, AP 6"));
    reset("a swap that ran at once cleared it already");
    next_swap = SWAP_AT_ONCE;
    CHECK(arrives(&pc_equipment) && !F(bool, &pc, PC_FREE_ATTACK));
    CHECK(logged("weapon switch arrived (accepted, none left to clear): nextAttackFree 1 -> 0"));
    reset("a refused swap keeps it");
    next_swap = SWAP_REFUSED;
    CHECK(!arrives(&pc_equipment) && F(bool, &pc, PC_FREE_ATTACK) && logged("(refused): nextAttackFree 1 -> 1"));
    reset("no free attack: nothing changes, the arrival is logged");
    F(bool, &pc, PC_FREE_ATTACK) = false;
    CHECK(arrives(&pc_equipment) && !F(bool, &pc, PC_FREE_ATTACK) && logged("(accepted, none left to clear): nextAttackFree 0 -> 0"));
    reset("an NPC's swap: untouched, not logged");
    CHECK(arrives(&npc_equipment) && F(bool, &npc, PC_FREE_ATTACK) && lines == 0);
    reset("out of a fight: cleared, not logged");
    F(bool, &pc, MOB_IN_COMBAT) = false;
    CHECK(arrives(&pc_equipment) && !F(bool, &pc, PC_FREE_ATTACK) && lines == 0);
    reset("inactive: only the base call");
    feature_on = false;
    CHECK(arrives(&pc_equipment) && originals == 1 && F(bool, &pc, PC_FREE_ATTACK) && lines == 0);
    reset("rate-limited lines");
    for (int i = 0; i < 40; ++i) (void)arrives(&pc_equipment);
    CHECK(lines == (int)WL3_TURNLOG_BURST && originals == 40);
}
static void test_post(void) {
    reset("post");
    CHECK(post() == 1 && logged("free_attack_swap ready") && pc_class == (Il2CppClass *)&pc_klass && netid_m == (const MethodInfo *)&netid_method);
    bound = false;
    CHECK(post() == 0 && logged("free_attack_swap post_init FAIL"));
    CHECK(free_attack_swap.flags == 0 && free_attack_swap.hook_count == 1 && WL3_COUNT(deps) == 1 && !strcmp(deps[0], "ui_api"));
}

/* ---- the image ---- */
static unsigned char image[0x6000000];
static size_t image_size;
typedef struct {
    uint32_t va, vsize, raw_size, raw, flags;
} section;
static section sections[32];
static uint16_t nsections;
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
static void test_image(const char *path) {
    scenario = "image";
    CHECK(load(path));
    if (!image_size) return;
    {
        const wl3_site *s = &hooks[0].site;
        const unsigned char *p = at_rva(s->rva);
        unsigned matches = 0;
        CHECK(p && !memcmp(p, s->expected, s->length) && hooks[0].stolen == 10 && !s->fixup_count);
        for (uint16_t i = 0; i < nsections; ++i)
            if (sections[i].flags & 0x20000000u)
                for (size_t q = sections[i].raw; q + s->length <= sections[i].raw + sections[i].raw_size; ++q)
                    matches += image[q] == s->expected[0] && !memcmp(image + q, s->expected, s->length);
        CHECK(matches == 1);
    }
    scenario = "image: the only direct calls of OnClientSwapPrimaryAndSecondaryWeapons are in the RPC's invoker and body";
    {
        uint32_t found[8];
        unsigned n = 0;
        for (uint16_t i = 0; i < nsections; ++i) {
            if (!(sections[i].flags & 0x20000000u)) continue;
            for (uint32_t off = 0; off + 5 <= sections[i].raw_size; ++off) {
                const unsigned char *q = image + sections[i].raw + off;
                int32_t rel;
                if (q[0] != 0xE8 && q[0] != 0xE9) continue;
                memcpy(&rel, q + 1, 4);
                if (sections[i].va + off + 5 + (uint32_t)rel == 0xCCE200u && n < 8) found[n++] = sections[i].va + off;
            }
        }
        CHECK(n == 2 && found[0] == 0xCCA41Eu && found[1] == 0xCD2020u); /* +0x15E, +0x30 */
        CHECK(n == 2 && *at_rva(found[0]) == 0xE8 && *at_rva(found[1]) == 0xE8);
    }
}

int main(int argc, char **argv) {
    test_verdict();
    test_hook();
    test_post();
    test_image(argc > 1 ? argv[1] : NULL);
    if (failures) {
        printf("FAIL free_attack_swap: %d of %d checks\n", failures, checks);
        return 1;
    }
    printf("PASS free_attack_swap (%d checks): the verdict; a swap accepted for a Pc clears its free attack after the base call, "
           "once, keeping the call's arguments and result, a refused one keeps it, an NPC's is untouched, lines only in a fight and "
           "rate-limited; post-init; the window matches GameAssembly.dll once, and the RPC's invoker and body are its only callers\n",
           checks);
    return 0;
}
