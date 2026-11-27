/* t43-squad-load: the load-time squad-screen policy (squad_load_logic.c). No game code runs.
 * Built by build.bat, run by run_tests.bat. */
#include "../src/features/squad_load_api.h"
#include <stdio.h>
#include <string.h>

static int errors, checks;
#define ASSERT(x) do { ++checks; if (!(x)) { printf("FAIL squad_load line %d: %s\n", __LINE__, #x); ++errors; } } while (0)
#define ALL 7u      /* host, A, B */
#define HOST_A 3u   /* B absent */
#define HOST_B 5u   /* A absent */
#define HOST 1u

static int decide(int setting, int local, unsigned present, const wl3_sq_pc *p, size_t n, int *settled) {
    return wl3_sq_decide(setting, local, present, p, n, settled);
}

static void test_three_player_saves(void) {
    /* Owner's Sans Luxe Apartments shape: host ranger, A ranger + companion, B ranger. */
    wl3_sq_pc save[] = {{0, 0, 1}, {1, 1, 1}, {1, 1, 0}, {232, 232, 1}};
    int settled = -1;
    ASSERT(decide(0, 0, ALL, save, 4, &settled) == WL3_SQ_SKIP && settled == 1);
    ASSERT(decide(1, 0, ALL, save, 4, &settled) == WL3_SQ_SETTING && settled == 0);
    ASSERT(decide(0, 1, ALL, save, 4, NULL) == WL3_SQ_NOT_HOST);
    ASSERT(decide(0, 232, ALL, save, 4, NULL) == WL3_SQ_NOT_HOST);
    /* B absent: identity_orphans already gave B's PCs to the host before spawning (current 0, intended 232). */
    {
        wl3_sq_pc b_absent[] = {{0, 0, 1}, {1, 1, 1}, {1, 1, 0}, {0, 232, 1}};
        ASSERT(decide(0, 0, HOST_A, b_absent, 4, &settled) == WL3_SQ_SKIP && settled == 1);
    }
    /* A absent: A's PCs spawn as 1 and wait for own_save's D8 reconcile (InGame) -> host. Allowed, not settled. */
    {
        wl3_sq_pc a_absent[] = {{0, 0, 1}, {1, 1, 1}, {1, 1, 0}, {232, 232, 1}};
        ASSERT(decide(0, 0, HOST_B, a_absent, 4, &settled) == WL3_SQ_SKIP && settled == 0);
    }
    /* Both guests absent (host alone in a multiplayer session). */
    {
        wl3_sq_pc alone[] = {{0, 0, 1}, {1, 1, 1}, {1, 1, 0}, {0, 232, 1}};
        ASSERT(decide(0, 0, HOST, alone, 4, &settled) == WL3_SQ_SKIP && settled == 0);
    }
    /* Six PCs, four rangers, two companions: the caps themselves are fine. */
    {
        wl3_sq_pc six[] = {{0, 0, 1}, {0, 0, 0}, {1, 1, 1}, {1, 1, 0}, {232, 232, 1}, {232, 232, 1}};
        ASSERT(decide(0, 0, ALL, six, 6, &settled) == WL3_SQ_SKIP && settled == 1);
    }
}

static void test_screen_needed(void) {
    int settled = -1;
    /* A two-player save loaded by three players: B owns nothing, so Ready could not finalize. */
    {
        wl3_sq_pc two[] = {{0, 0, 1}, {0, 0, 0}, {1, 1, 1}, {1, 1, 0}};
        ASSERT(decide(0, 0, ALL, two, 4, &settled) == WL3_SQ_NO_RANGER && settled == 0);
        ASSERT(decide(0, 0, HOST_A, two, 4, &settled) == WL3_SQ_SKIP && settled == 1);
    }
    /* A guest whose only characters are companions. */
    {
        wl3_sq_pc comp[] = {{0, 0, 1}, {0, 0, 1}, {1, 1, 0}, {232, 232, 1}};
        ASSERT(decide(0, 0, ALL, comp, 4, NULL) == WL3_SQ_NO_RANGER);
    }
    /* A single-player save loaded in multiplayer: vanilla's 50/50 split gave A PCs whose saved owner is the host. */
    {
        wl3_sq_pc split[] = {{0, 0, 1}, {1, 0, 1}, {0, 0, 0}, {1, 0, 0}};
        ASSERT(decide(0, 0, HOST_A, split, 4, &settled) == WL3_SQ_REDISTRIBUTED && settled == 0);
    }
    /* A present player holding a character whose saved owner is the absent player (never vanilla; stay safe). */
    {
        wl3_sq_pc odd[] = {{0, 0, 1}, {1, 1, 1}, {1, 232, 1}};
        ASSERT(decide(0, 0, HOST_A, odd, 3, NULL) == WL3_SQ_REDISTRIBUTED);
    }
    /* Non-player owners. */
    {
        wl3_sq_pc npc[] = {{0, 0, 1}, {1, 1, 1}, {88, 88, 0}};
        wl3_sq_pc saved_npc[] = {{0, 0, 1}, {1, 1, 1}, {1, 5, 0}};
        wl3_sq_pc unknown[] = {{0, 0, 1}, {1, 1, 1}, {-1, -1, 0}};
        ASSERT(decide(0, 0, HOST_A, npc, 3, NULL) == WL3_SQ_OWNER);
        ASSERT(decide(0, 0, HOST_A, saved_npc, 3, NULL) == WL3_SQ_OWNER);
        ASSERT(decide(0, 0, HOST_A, unknown, 3, NULL) == WL3_SQ_OWNER);
    }
    /* Caps (checked before the per-player ranger rule). */
    {
        wl3_sq_pc rangers[] = {{0, 0, 1}, {0, 0, 1}, {1, 1, 1}, {1, 1, 1}, {232, 232, 1}};
        wl3_sq_pc four_companions[] = {{0, 0, 1}, {0, 0, 0}, {0, 0, 0}, {1, 1, 1}, {1, 1, 0}, {1, 1, 0}};
        wl3_sq_pc five_companions[] = {{0, 0, 1}, {0, 0, 0}, {0, 0, 0}, {1, 1, 0}, {1, 1, 0}, {1, 1, 0}};
        wl3_sq_pc a_companions_only[] = {{0, 0, 1}, {0, 0, 1}, {1, 1, 0}, {1, 1, 0}, {1, 1, 0}, {1, 1, 0}};
        wl3_sq_pc seven[] = {{0, 0, 1}, {0, 0, 1}, {0, 0, 0}, {1, 1, 1}, {1, 1, 0}, {232, 232, 1}, {232, 232, 0}};
        ASSERT(decide(0, 0, ALL, rangers, 5, NULL) == WL3_SQ_CAPS);
        ASSERT(decide(0, 0, HOST_A, four_companions, 6, NULL) == WL3_SQ_SKIP);
        ASSERT(decide(0, 0, HOST_A, five_companions, 6, NULL) == WL3_SQ_CAPS);
        ASSERT(decide(0, 0, HOST_A, a_companions_only, 6, NULL) == WL3_SQ_NO_RANGER);
        ASSERT(decide(0, 0, ALL, seven, 7, NULL) == WL3_SQ_PARTY_SIZE);
    }
    /* Roster and size. */
    {
        wl3_sq_pc one[] = {{0, 0, 1}};
        ASSERT(decide(0, 0, 0u, one, 1, NULL) == WL3_SQ_ROSTER);
        ASSERT(decide(0, 0, 6u, one, 1, NULL) == WL3_SQ_ROSTER);   /* host missing from the roster */
        ASSERT(decide(0, 0, 9u, one, 1, NULL) == WL3_SQ_ROSTER);   /* unknown seat bit */
        ASSERT(decide(0, 0, HOST, one, 0, NULL) == WL3_SQ_PARTY_SIZE);
        ASSERT(decide(0, 0, HOST, NULL, 1, NULL) == WL3_SQ_PARTY_SIZE);
        ASSERT(decide(0, 0, HOST, one, 1, NULL) == WL3_SQ_SKIP);
    }
}

static void test_helpers(void) {
    int v = -1, r;
    ASSERT(wl3_sq_effective(232, HOST_A) == 0);
    ASSERT(wl3_sq_effective(232, ALL) == 232);
    ASSERT(wl3_sq_effective(1, HOST_B) == 0);
    ASSERT(wl3_sq_effective(0, 0u) == 0);
    ASSERT(wl3_sq_effective(5, ALL) == -1);
    ASSERT(wl3_sq_parse_flag("0", &v) && v == 0);
    ASSERT(wl3_sq_parse_flag("1", &v) && v == 1);
    ASSERT(wl3_sq_parse_flag(" 1 \r\n", &v) && v == 1);
    ASSERT(wl3_sq_parse_flag("\t0", &v) && v == 0);
    v = 7;
    ASSERT(!wl3_sq_parse_flag("2", &v) && v == 7);
    ASSERT(!wl3_sq_parse_flag("", &v));
    ASSERT(!wl3_sq_parse_flag("on", &v));
    ASSERT(!wl3_sq_parse_flag("10", &v));
    ASSERT(!wl3_sq_parse_flag(NULL, &v));
    ASSERT(!wl3_sq_parse_flag("1", NULL));
    for (r = 0; r < WL3_SQ_REASON_COUNT; ++r) ASSERT(wl3_sq_reason_text(r) && strcmp(wl3_sq_reason_text(r), "unknown"));
    ASSERT(!strcmp(wl3_sq_reason_text(-1), "unknown") && !strcmp(wl3_sq_reason_text(WL3_SQ_REASON_COUNT), "unknown"));
}

int main(void) {
    test_three_player_saves();
    test_screen_needed();
    test_helpers();
    if (errors) { printf("squad_load: %d of %d checks FAILED\n", errors, checks); return 1; }
    printf("PASS squad_load policy (%d checks)\n", checks);
    return 0;
}
