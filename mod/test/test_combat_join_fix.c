/* combat_join_fix: the real join redirect on synthetic CombatZone/Mob/List objects laid out at the checked offsets,
 * with AddMobToExistingCombat_Server replaced by a recording stand-in. No native game code is executed. */
#include "../src/features/combat_join_fix.c"
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

static int errors, checks;
static const char *scenario;
#define CHECK(x) do { ++checks; if (!(x)) { printf("FAIL combat_join_fix %s: %s (line %d)\n", scenario, #x, __LINE__); ++errors; } } while (0)

static int active = 1, logs;
static char last_log[256];
int wl3_feature_active(const wl3_feature *f) { CHECK(f == &combat_join_fix); return active; }
void wl3_log(const char *fmt, ...) {
    va_list a;
    va_start(a, fmt);
    vsnprintf(last_log, sizeof(last_log), fmt, a);
    va_end(a);
    ++logs;
}
void *wl3_rva(DWORD rva) { return (void *)(0x7ff600000000ull + rva); }
#define GROUP_RETURN 0x10ADB32u
static DWORD caller_rva = GROUP_RETURN;
DWORD wl3_rva_of(const void *address) { (void)address; return caller_rva; }

#define METHOD ((const MethodInfo *)(uintptr_t)0x51)
#define TICKET 0x1234ull
static _Alignas(16) unsigned char zone_a[0x100], zone_b[0x100], list_a[0x20], list_b[0x20], items_a[0x60], items_b[0x60];
static _Alignas(16) unsigned char cordite[0x200], merc[0x200];
static struct { int calls; void *zone, *mob; uint64_t ticket; const MethodInfo *m; } added;

static void fake_add(void *zone, void *mob, uint64_t ticket, const MethodInfo *m) {
    ++added.calls; added.zone = zone; added.mob = mob; added.ticket = ticket; added.m = m;
}
static void *list_of(void *zone) { return zone == zone_a ? (void *)list_a : zone == zone_b ? (void *)list_b : NULL; }
/* The base join as combat_car's hook sees it from inside join_call: the character is appended to the fight's list and
 * the check gets the hook's return address, which is in the mod (RVA 0), and the fight its combatZone named before. */
static void hooked_add(void *zone, void *mob, uint64_t ticket, const MethodInfo *m) {
    void *prior = F(void *, mob, MOB_ZONE), *list = list_of(zone), *items = F(void *, list, LIST_ITEMS);
    fake_add(zone, mob, ticket, m);
    F(void *, items, ARRAY_DATA + (size_t)F(int, list, LIST_SIZE)++ * sizeof(void *)) = mob;
    F(void *, mob, MOB_ZONE) = zone;
    wl3_combat_join_note(zone, mob, prior, 0);
}
static void set_list(unsigned char *zone, unsigned char *list, unsigned char *items, void *first, int size) {
    F(void *, zone, ZONE_MOBS) = list;
    F(void *, list, LIST_ITEMS) = items;
    F(int, list, LIST_SIZE) = size;
    F(size_t, items, ARRAY_LENGTH) = 4;
    F(void *, items, ARRAY_DATA) = first;
}
/* Fight B lists Cordite (faction 132) and is running; fight A is the one a group or script join adds him to. */
static void reset(const char *name) {
    scenario = name;
    memset(&added, 0, sizeof(added));
    memset(zone_a, 0, sizeof(zone_a)); memset(zone_b, 0, sizeof(zone_b));
    memset(cordite, 0, sizeof(cordite)); memset(merc, 0, sizeof(merc));
    set_list(zone_a, list_a, items_a, merc, 1);
    set_list(zone_b, list_b, items_b, cordite, 1);
    F(bool, zone_a, ZONE_IN_COMBAT) = true;
    F(bool, zone_b, ZONE_IN_COMBAT) = true;
    F(void *, cordite, MOB_ZONE) = zone_b;
    F(int, cordite, MOB_FACTION) = 132;
    F(void *, merc, MOB_ZONE) = zone_a;
    active = 1; logs = 0; last_log[0] = 0;
    lines = listed_lines = 0;
    caller_rva = GROUP_RETURN;
    add_mob = fake_add;
}
static bool added_to(void *zone, void *mob) {
    return added.calls == 1 && added.zone == zone && added.mob == mob && added.ticket == TICKET && added.m == METHOD;
}

static void stays_in_its_fight(void) {
    reset("a character listed in another running fight is added to that fight, where the base game finds it");
    join_call(zone_a, cordite, TICKET, METHOD);
    CHECK(added_to(zone_b, cordite));
    CHECK(logs == 1 && strstr(last_log, "faction 132 character fighting in") && strstr(last_log, "stays out of the fight"));
}
static void base_join_kept(void) {
    void *stale;
    reset("a character in no fight joins as in the base game");
    F(void *, cordite, MOB_ZONE) = NULL;
    join_call(zone_a, cordite, TICKET, METHOD);
    CHECK(added_to(zone_a, cordite) && logs == 0);
    reset("a character already in this fight is passed on as in the base game");
    join_call(zone_a, merc, TICKET, METHOD);
    CHECK(added_to(zone_a, merc) && logs == 0);
    reset("a fight that has ended doesn't hold the character");
    F(bool, zone_b, ZONE_IN_COMBAT) = false;
    join_call(zone_a, cordite, TICKET, METHOD);
    CHECK(added_to(zone_a, cordite) && logs == 0);
    reset("a fight being merged doesn't hold the character (MergeCombats moves it)");
    F(bool, zone_b, ZONE_MERGING) = true;
    join_call(zone_a, cordite, TICKET, METHOD);
    CHECK(added_to(zone_a, cordite) && logs == 0);
    reset("a combatZone that doesn't list the character doesn't hold it");
    stale = merc;
    F(void *, items_b, ARRAY_DATA) = stale;
    join_call(zone_a, cordite, TICKET, METHOD);
    CHECK(added_to(zone_a, cordite) && logs == 0);
    reset("the character is found anywhere in the list");
    F(int, list_b, LIST_SIZE) = 3;
    F(void *, items_b, ARRAY_DATA) = merc;
    F(void *, items_b, ARRAY_DATA + 8) = NULL;
    F(void *, items_b, ARRAY_DATA + 16) = cordite;
    join_call(zone_a, cordite, TICKET, METHOD);
    CHECK(added_to(zone_b, cordite));
    reset("a full list is read to its last item");
    F(int, list_b, LIST_SIZE) = 4;
    F(void *, items_b, ARRAY_DATA) = merc;
    F(void *, items_b, ARRAY_DATA + 24) = cordite;
    join_call(zone_a, cordite, TICKET, METHOD);
    CHECK(added_to(zone_b, cordite));
    reset("a list size past its array isn't read");
    F(int, list_b, LIST_SIZE) = 5;
    F(void *, items_b, ARRAY_DATA) = merc;
    F(void *, items_b, ARRAY_DATA + 32) = cordite;
    join_call(zone_a, cordite, TICKET, METHOD);
    CHECK(added_to(zone_a, cordite));
    reset("a fight with no list doesn't hold the character");
    F(void *, zone_b, ZONE_MOBS) = NULL;
    join_call(zone_a, cordite, TICKET, METHOD);
    CHECK(added_to(zone_a, cordite));
    reset("inactive, the base game's join");
    active = 0;
    join_call(zone_a, cordite, TICKET, METHOD);
    CHECK(added_to(zone_a, cordite) && logs == 0);
    reset("no zone or no character is passed on unread");
    join_call(NULL, cordite, TICKET, METHOD);
    CHECK(added_to(NULL, cordite));
    reset("no character");
    join_call(zone_a, NULL, TICKET, METHOD);
    CHECK(added_to(zone_a, NULL));
}
static void lines_capped(void) {
    reset("the line is rate-capped");
    lines = MAX_LINES - 1u;
    join_call(zone_a, cordite, TICKET, METHOD);
    join_call(zone_a, cordite, TICKET, METHOD);
    CHECK(logs == 1 && added.calls == 2 && added.zone == zone_b);
    lines = 0;
}
static void double_listing(void) {
    reset("a join that lists a character in two fights is logged with both fights and its call's return RVA");
    F(bool, zone_b, ZONE_IN_COMBAT) = false;
    add_mob = hooked_add;
    join_call(zone_a, cordite, TICKET, METHOD);
    CHECK(added_to(zone_a, cordite) && logs == 1 && strstr(last_log, "faction 132 character") && strstr(last_log, "in two fights' lists"));
    CHECK(strstr(last_log, "(running 0, merging 0)") && strstr(last_log, "RVA 0x10ADB32") && join_return == 0);
    {
        char a[32], b[32];
        snprintf(a, sizeof(a), "%p (running", (void *)zone_b);
        snprintf(b, sizeof(b), "and %p,", (void *)zone_a);
        CHECK(strstr(last_log, a) && strstr(last_log, b));
    }
    reset("a hooked call from the game names its own return RVA");
    wl3_combat_join_note(zone_a, cordite, zone_b, 0x10AE9CAu);
    CHECK(logs == 0);
    F(void *, items_a, ARRAY_DATA + 8) = cordite;
    F(int, list_a, LIST_SIZE) = 2;
    wl3_combat_join_note(zone_a, cordite, zone_b, 0x10AE9CAu);
    CHECK(logs == 1 && strstr(last_log, "(running 1, merging 0)") && strstr(last_log, "RVA 0x10AE9CA"));
    reset("no line when the fight before the call doesn't list it any more");
    F(void *, items_a, ARRAY_DATA + 8) = cordite;
    F(int, list_a, LIST_SIZE) = 2;
    F(void *, items_b, ARRAY_DATA) = merc;
    wl3_combat_join_note(zone_a, cordite, zone_b, 0x10AE9CAu);
    CHECK(logs == 0);
    reset("no line for a join to the same fight, from no fight, or that didn't add it");
    wl3_combat_join_note(zone_b, cordite, zone_b, 0x10AE9CAu);
    wl3_combat_join_note(zone_a, cordite, NULL, 0x10AE9CAu);
    wl3_combat_join_note(zone_a, cordite, zone_b, 0x10AE9CAu);
    wl3_combat_join_note(NULL, cordite, zone_b, 0x10AE9CAu);
    wl3_combat_join_note(zone_a, NULL, zone_b, 0x10AE9CAu);
    CHECK(logs == 0);
    reset("the redirected join lists it once, so no line");
    add_mob = hooked_add;
    join_call(zone_a, cordite, TICKET, METHOD);
    CHECK(added_to(zone_b, cordite) && logs == 1 && strstr(last_log, "stays out of the fight"));
    reset("inactive, no line");
    F(void *, items_a, ARRAY_DATA + 8) = cordite;
    F(int, list_a, LIST_SIZE) = 2;
    active = 0;
    wl3_combat_join_note(zone_a, cordite, zone_b, 0x10AE9CAu);
    CHECK(logs == 0);
    reset("the double-listing line is rate-capped on its own");
    F(void *, items_a, ARRAY_DATA + 8) = cordite;
    F(int, list_a, LIST_SIZE) = 2;
    lines = MAX_LINES;
    listed_lines = MAX_LINES - 1u;
    wl3_combat_join_note(zone_a, cordite, zone_b, 0x10AE9CAu);
    wl3_combat_join_note(zone_a, cordite, zone_b, 0x10AE9CAu);
    CHECK(logs == 1);
    reset("a nested join keeps the outer join's return RVA");
    join_return = 0x10B8D87u;
    add_mob = fake_add;
    join_call(zone_a, merc, TICKET, METHOD);
    CHECK(join_return == 0x10B8D87u);
    join_return = 0;
}
static void sites(void) {
    int32_t rel;
    scenario = "sites";
    CHECK(combat_join_fix.flags == 0 && WL3_COUNT(patches) == 2 && combat_join_fix.hook_count == 0);
    for (int i = 0; i < 2; ++i) {
        const wl3_patch *p = &patches[i];
        CHECK(p->kind == WL3_CALL && p->length == 5 && p->callee == (void *)join_call && p->site.expected[p->offset] == 0xe8);
        CHECK(p->site.fixup_count == 1 && p->site.fixups[0].offset == p->offset + 1 && p->site.fixups[0].end == p->offset + 5 && p->site.fixups[0].kind == WL3_REL32);
        memcpy(&rel, p->site.expected + p->offset + 1, sizeof(rel));
        CHECK(p->site.rva + p->offset + 5 + (int64_t)rel == ADD_MOB_RVA);
    }
    CHECK(patches[0].site.rva + patches[0].offset == 0x10ADB2D && patches[1].site.rva + patches[1].offset == 0x10B8D82);
    CHECK(post() == 1 && add_mob == (add_mob_fn)wl3_rva(ADD_MOB_RVA));
}

int main(void) {
    stays_in_its_fight();
    base_join_kept();
    lines_capped();
    double_listing();
    sites();
    if (!errors)
        printf("PASS combat_join_fix (%d checks): at a group or script join, a character listed in another running fight that isn't being merged is "
               "added to that fight instead, so it is never in two fights' lists; every other join, an ended or merging fight, a stale combatZone and "
               "the inactive feature keep the base game's join; a join that leaves a character in two fights' lists is logged with both fights and "
               "its call's return RVA (join_call's own for its two sites); site bytes call AddMobToExistingCombat_Server\n",
               checks);
    return errors ? 1 : 0;
}
