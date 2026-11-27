/* combat_end_pc_guard: the site table (each read's bytes and the jump that replaces its throw) and the Create detour's
 * line, on a fake fight. Never runs game code. */
#include "../src/features/combat_end_pc_guard.c"
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const char *scenario;
static int checks;
static void (*volatile stop)(int) = exit;
#define CHECK(expr) do { ++checks; if (!(expr)) { printf("FAIL combat_end_pc_guard %s: %s (line %d)\n", scenario, #expr, __LINE__); stop(1); } } while (0)

#define METHOD ((const MethodInfo *)(uintptr_t)0x51)
#define THROW_RVA 0x242D1E0u
static int active = 1, logs, creates;
static char last_log[256];
int wl3_feature_active(const wl3_feature *f) { CHECK(f == &combat_end_pc_guard); return active; }
void wl3_log(const char *fmt, ...) {
    va_list a;
    va_start(a, fmt);
    vsnprintf(last_log, sizeof(last_log), fmt, a);
    va_end(a);
    ++logs;
}
static unsigned char zone[0x100], pcs[0x20], event[0x20];
static void *created_zone;
static bool created_won;
static void *fake_create(void *z, bool won, const MethodInfo *m) {
    (void)m;
    created_zone = z;
    created_won = won;
    ++creates;
    return event;
}
/* Every return path of each handler (its epilogue), read from the disassembly. */
static const struct { DWORD read; DWORD epilogue; } expected_sites[] = {
    {0x159334E, 0x15934DD}, {0x10D909F, 0x10D90ED}, {0x1546006, 0x1546A8B}, {0x1546062, 0x1546A8B}, {0x15461BB, 0x1546A8B},
    {0x15467BC, 0x1546A8B}, {0x1546A19, 0x1546A8B}, {0x154A136, 0x154A1E6}, {0x154B8D6, 0x154B99D}, {0x154B931, 0x154B99D},
    {0x154B9CC, 0x154B99D}, {0x154BA2A, 0x154B99D}, {0x154BABA, 0x154B99D},
};

static void sites(void) {
    int32_t rel;
    scenario = "sites: each read's throw becomes a jump to its handler's epilogue";
    CHECK(combat_end_pc_guard.flags == 0 && WL3_COUNT(patches) == WL3_COUNT(expected_sites) && WL3_COUNT(hooks) == 1);
    for (size_t i = 0; i < WL3_COUNT(patches); ++i) {
        const wl3_patch *p = &patches[i];
        const unsigned char *b = p->site.expected;
        CHECK(p->site.rva == expected_sites[i].read && p->site.length == 13 && p->kind == WL3_BYTES && p->offset == 6 && p->length == 7);
        /* cmp dword [reg+18h],0 (83 /7 ib) or cmp [reg+18h],r12d (44 39 /r disp8), then ja +7; xor ecx,ecx; call */
        CHECK((b[0] == 0x83 && b[2] == 0x18 && b[3] == 0x00) || (b[0] == 0x44 && b[1] == 0x39 && b[3] == 0x18));
        CHECK(b[4] == 0x77 && b[5] == 0x07 && b[6] == 0x33 && b[7] == 0xc9 && b[8] == 0xe8);
        memcpy(&rel, b + 9, sizeof(rel));
        CHECK(p->site.rva + 13 + (int64_t)rel == THROW_RVA);
        CHECK(p->bytes[0] == 0xe9 && p->bytes[5] == 0x90 && p->bytes[6] == 0x90);
        memcpy(&rel, p->bytes + 1, sizeof(rel));
        CHECK(p->site.rva + 6 + 5 + (int64_t)rel == expected_sites[i].epilogue);
    }
    CHECK(hooks[0].site.rva == 0xD59480 && hooks[0].stolen == 5 && hooks[0].detour == (void *)create_detour);
}
static void reset(const char *name, int pc_count) {
    scenario = name;
    F(void *, zone, ZONE_PCS) = pcs;
    F(int, pcs, LIST_SIZE) = pc_count;
    created_zone = NULL;
    created_won = false;
    creates = logs = 0;
    last_log[0] = 0;
    active = 1;
    lines = 0;
    create_original = fake_create;
}
static void line(void) {
    reset("a fight that ends with no PC in its list is logged, and the event is made as before", 0);
    CHECK(create_detour(zone, true, METHOD) == event && created_zone == zone && created_won && creates == 1);
    CHECK(logs == 1 && strstr(last_log, "ended with no PC in its list") && !strstr(last_log, "merge"));
    reset("no PC list counts as no PC", 0);
    F(void *, zone, ZONE_PCS) = NULL;
    CHECK(create_detour(zone, false, METHOD) == event && logs == 1);
    reset("a fight with a PC isn't logged", 1);
    CHECK(create_detour(zone, true, METHOD) == event && logs == 0);
    reset("no zone, no line", 0);
    CHECK(create_detour(NULL, true, METHOD) == event && created_zone == NULL && logs == 0);
    reset("inactive, no line", 0);
    active = 0;
    CHECK(create_detour(zone, true, METHOD) == event && logs == 0);
    reset("the line is rate-capped", 0);
    lines = MAX_LINES - 1u;
    create_detour(zone, true, METHOD);
    create_detour(zone, true, METHOD);
    CHECK(logs == 1 && creates == 2);
}

int main(void) {
    sites();
    line();
    printf("PASS combat_end_pc_guard (%d checks): in the five combat-end handlers, each of the 13 reads of the ended fight's first PC "
           "jumps to its handler's epilogue instead of ThrowArgumentOutOfRangeException when the list is empty; a fight that ends with "
           "no PC in its list is logged at EventInfo_CombatEnded.Create, which runs unchanged\n",
           checks);
    return 0;
}
