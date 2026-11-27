/* combat_phase's caller table: its shape and lookup. With --json it prints the table for the build-time scan, which
 * checks it against the binary. */
#include "../src/features/combat_phase_callers.h"
#include <stdio.h>
#include <string.h>

static int failures;
#define CHECK(expr) do { if(!(expr)) { printf("FAIL combat_phase_callers %s (line %d)\n",#expr,__LINE__); ++failures; } } while(0)

static void json(void) {
    printf("{\"targets\":{\"local\":%u,\"remote\":%u,\"for_faction\":%u,\"current_mob\":%u},\"sites\":[", WL3_PHASE_RVA_LOCAL,
           WL3_PHASE_RVA_REMOTE, WL3_PHASE_RVA_FOR_FACTION, WL3_PHASE_RVA_CURRENT_MOB);
    for (size_t i = 0; i < wl3_phase_caller_count; ++i) {
        const wl3_phase_caller *c = &wl3_phase_callers[i];
        printf("%s{\"rva\":%u,\"kind\":\"%s\",\"target\":\"%s\",\"class\":\"%s\",\"gated\":%s}", i ? "," : "", c->rva,
               wl3_phase_site_kind_name(c->kind), wl3_phase_target_name(c->target), wl3_phase_class_name(c->klass),
               c->gated ? "true" : "false");
    }
    puts("]}");
}

int main(int argc, char **argv) {
    size_t per_target[5] = {0, 0, 0, 0, 0}, gated = 0;
    if (argc == 2 && !strcmp(argv[1], "--json")) {
        json();
        return 0;
    }
    for (size_t i = 0; i < wl3_phase_caller_count; ++i) {
        const wl3_phase_caller *c = &wl3_phase_callers[i];
        if (i) CHECK(wl3_phase_callers[i - 1].rva < c->rva);
        CHECK(c->klass != WL3_PHASE_CLASS_UNKNOWN && c->where && *c->where);
        CHECK((c->kind == WL3_PHASE_SITE_FIELD) == (c->target == WL3_PHASE_TARGET_FIELD));
        if (c->kind == WL3_PHASE_SITE_JMP) CHECK(!c->gated);
        ++per_target[c->target];
        gated += c->gated;
        if (c->kind == WL3_PHASE_SITE_CALL) {
            CHECK(wl3_phase_caller_returning(c->target, c->rva + 5) == c);
            CHECK(wl3_phase_caller_returning((wl3_phase_target)((c->target + 1) % 4), c->rva + 5) == NULL);
            CHECK(wl3_phase_caller_returning(c->target, c->rva + 4) == NULL);
        } else
            CHECK(wl3_phase_caller_returning(c->target, c->rva + 5) == NULL);
    }
    CHECK(wl3_phase_caller_returning(WL3_PHASE_TARGET_LOCAL, 0) == NULL);
    CHECK(wl3_phase_caller_returning(WL3_PHASE_TARGET_LOCAL, 4) == NULL);
    /* the counts re/xrefs.py gives for GameAssembly.dll 1.6.9; the field reads: 11 near Mob.faction, 14 near the local
     * faction, 2 listed by hand */
    CHECK(per_target[WL3_PHASE_TARGET_LOCAL] == 83 && per_target[WL3_PHASE_TARGET_REMOTE] == 29);
    CHECK(per_target[WL3_PHASE_TARGET_FOR_FACTION] == 7 && per_target[WL3_PHASE_TARGET_CURRENT_MOB] == 7);
    CHECK(per_target[WL3_PHASE_TARGET_FIELD] == 27);
    if (failures) return 1;
    printf("PASS combat_phase_callers: %zu sites sorted by RVA, every one classified; calls found by their return address "
           "and only for their own predicate; jumps, gates (%zu) and compares are site hooks\n",
           wl3_phase_caller_count, gated);
    return 0;
}
