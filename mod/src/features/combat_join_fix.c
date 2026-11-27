/* combat_join_fix: a character already in one running fight is no longer also listed in a second one (base-game bug
 * with two fights at once, so 2P and 3P).
 *
 * CombatZone.AddMobToExistingCombat_Server (RVA 0x10AE3D0) refuses a mob already in its own fight's <mobs> list but not
 * one listed in another fight (re/out/s9i2_join.c). Two of its callers add NPCs without asking whether they fight
 * elsewhere: CombatZone.AddCombatGroupToExistingCombat_Server adds every NPC of the group in Game.npcs (call at VA
 * 0x1810ADB2D; reached from Npc.CheckForCombat_Server, and from CombatManager.StartCombatDetermineInitiative_Server and
 * StartCombat_Server when the PC is in a fight), and CombatZone.OnAddMobToCombat runs the scripts'
 * InXileScripts.AddMobToCombat (call at VA 0x1810B8D82). With two fights running, AIBehaviour_NpcCombat.FindTargets puts
 * every fight's <mobs> into one target list, so a character listed in both is there twice, and
 * AbilityInstance.GetAoeScore's Dictionary<Targetable,float>.Add throws on the repeat (re/out/t78c3_find.c,
 * re/out/t78c3_aoe.c).
 *
 * At those two calls, a character whose combatZone is another fight that is running, isn't being merged and lists it, is
 * added to that fight instead: AddMobToExistingCombat_Server finds it there and completes the callback as for a character
 * already in its fight. The fights still meet the base game's way, through MergeCombats. Host only (the method is
 * server-only); no wire change, not in the protocol fingerprint. A byte mismatch leaves the base game and logs.
 *
 * The other callers of AddMobToExistingCombat_Server aren't known to add a character fighting elsewhere (re/xrefs.py lists
 * 19). So that a double listing names the join that made it, every call combat_car's entry hook lets through
 * is checked after it: a character the fight its combatZone named before the call still lists, and the joined fight now
 * lists too, is logged with its faction, both fights and the call's return RVA. A listing made another way, or without
 * combat_car's hook, isn't seen. */
#include "../core/framework.h"
#include "../core/il2cpp.h"
#include <intrin.h>
#include <stdbool.h>
#include <stdint.h>
#pragma intrinsic(_ReturnAddress)

#define F(t,p,o) (*(t *)((unsigned char *)(p)+(o)))
#define ADD_MOB_RVA 0x10AE3D0u
#define MOB_FACTION 0x164u     /* Mob.faction */
#define MOB_ZONE 0x88u         /* Mob.combatZone */
#define ZONE_IN_COMBAT 0x4Au   /* CombatZone.inCombat */
#define ZONE_MOBS 0x50u        /* CombatZone.<mobs>k__BackingField */
#define ZONE_MERGING 0xF0u     /* CombatZone.mergingCombat */
#define LIST_ITEMS 0x10u
#define LIST_SIZE 0x18u
#define ARRAY_LENGTH 0x18u
#define ARRAY_DATA 0x20u
#define MAX_LINES 200u

typedef void (*add_mob_fn)(void *zone, void *mob, uint64_t on_complete, const MethodInfo *m);
static wl3_feature combat_join_fix;
static add_mob_fn add_mob;
static unsigned lines, listed_lines;
static DWORD join_return; /* while join_call runs: its call's return RVA, as add_mob returns into this file */

static bool lists(void *zone, void *mob) {
    void *list = F(void *, zone, ZONE_MOBS), *items = list ? F(void *, list, LIST_ITEMS) : NULL;
    int n = items ? F(int, list, LIST_SIZE) : 0;
    if (items && (size_t)n > F(size_t, items, ARRAY_LENGTH)) return false;
    for (int i = 0; i < n; ++i)
        if (F(void *, items, ARRAY_DATA + (size_t)i * sizeof(void *)) == mob) return true;
    return false;
}
static void *fighting_elsewhere(void *zone, void *mob) {
    void *other = mob ? F(void *, mob, MOB_ZONE) : NULL;
    if (!other || other == zone || !F(bool, other, ZONE_IN_COMBAT) || F(bool, other, ZONE_MERGING) || !lists(other, mob)) return NULL;
    return other;
}
static void join_call(void *zone, void *mob, uint64_t on_complete, const MethodInfo *m) {
    void *other = zone && wl3_feature_active(&combat_join_fix) ? fighting_elsewhere(zone, mob) : NULL;
    if (other) {
        if (lines < MAX_LINES) {
            ++lines;
            wl3_log("combat_join_fix: a faction %d character fighting in %p stays out of the fight %p it was added to", F(int, mob, MOB_FACTION), other,
                    zone);
        }
        zone = other;
    }
    {
        DWORD outer = join_return;
        join_return = wl3_rva_of(_ReturnAddress());
        add_mob(zone, mob, on_complete, m);
        join_return = outer;
    }
}
/* Call after each AddMobToExistingCombat_Server call, with mob's combatZone from before it. */
void wl3_combat_join_note(void *zone, void *mob, void *prior, DWORD return_rva) {
    if (!zone || !mob || !prior || prior == zone || listed_lines >= MAX_LINES || !wl3_feature_active(&combat_join_fix) ||
        !lists(prior, mob) || !lists(zone, mob))
        return;
    ++listed_lines;
    wl3_log("combat_join_fix: a faction %d character %p is in two fights' lists after a join: %p (running %d, merging %d) and %p, "
            "which the call returning to RVA 0x%X added it to",
            F(int, mob, MOB_FACTION), mob, prior, F(bool, prior, ZONE_IN_COMBAT), F(bool, prior, ZONE_MERGING), zone,
            return_rva ? return_rva : join_return);
}

/* VA 0x1810ADB21, AddCombatGroupToExistingCombat_Server's loop: xor r9d,r9d; xor r8d,r8d; mov rdx,rax; mov rcx,r13;
 * call AddMobToExistingCombat_Server; inc edi; inc rsi */
static const unsigned char group_expected[] = {0x45, 0x33, 0xc9, 0x45, 0x33, 0xc0, 0x48, 0x8b, 0xd0, 0x49, 0x8b,
                                               0xcd, 0xe8, 0x9e, 0x08, 0x00, 0x00, 0xff, 0xc7, 0x48, 0xff, 0xc6};
static const wl3_fixup group_fixups[] = {{13, 17, WL3_REL32}};
/* VA 0x1810B8D75, OnAddMobToCombat: mov r8,[rbx+20h]; xor r9d,r9d; mov rdx,rax; mov rcx,rdi;
 * call AddMobToExistingCombat_Server; mov rbx,[rsp+30h] */
static const unsigned char script_expected[] = {0x4c, 0x8b, 0x43, 0x20, 0x45, 0x33, 0xc9, 0x48, 0x8b, 0xd0, 0x48, 0x8b,
                                                0xcf, 0xe8, 0x49, 0x56, 0xff, 0xff, 0x48, 0x8b, 0x5c, 0x24, 0x30};
static const wl3_fixup script_fixups[] = {{14, 18, WL3_REL32}};
static const wl3_patch patches[] = {
    {{"combat_join_fix.group_call", 0x10ADB21, group_expected, NULL, sizeof(group_expected), group_fixups, WL3_COUNT(group_fixups)},
     12, 5, WL3_CALL, NULL, 0, (void *)join_call},
    {{"combat_join_fix.script_call", 0x10B8D75, script_expected, NULL, sizeof(script_expected), script_fixups, WL3_COUNT(script_fixups)},
     13, 5, WL3_CALL, NULL, 0, (void *)join_call},
};
static const wl3_offset_check offsets[] = {
    {"", "Mob", "faction", MOB_FACTION},
    {"", "Mob", "combatZone", MOB_ZONE},
    {"", "CombatZone", "inCombat", ZONE_IN_COMBAT},
    {"", "CombatZone", "<mobs>k__BackingField", ZONE_MOBS},
    {"", "CombatZone", "mergingCombat", ZONE_MERGING},
};
static int post(void) {
    add_mob = (add_mob_fn)wl3_rva(ADD_MOB_RVA);
    wl3_log("combat_join_fix ready: a character already in a running fight stays out of a second one a group or script join adds it to; "
            "a join that lists a character in two fights is logged");
    return 1;
}
static wl3_feature combat_join_fix = {"combat_join_fix", 0, patches, WL3_COUNT(patches), NULL, 0, offsets, WL3_COUNT(offsets), post, NULL, 0, 0, 0};
WL3_REGISTER(combat_join_fix);
