/* combat_move_sync's core (combat_move_sync_logic.c): the wire and the packed reader, the host's send rule, the guests'
 * arrival and apply rules, the per-character state machine's transitions, the per-fight counts and the counted-RPC
 * table. With --sites it prints the counted table and the RPCs examined and not counted as JSON for
 * mod/tools/verify_move_sync_sites.py and mod/tools/gen_move_sync_hooks.py. */
#include "../src/features/combat_move_sync_logic.h"
#include <math.h>
#include <stdio.h>
#include <string.h>

static int checks, failures;
#define CHECK(expr) do { ++checks; if (!(expr)) { printf("FAIL combat_move_sync %s (line %d)\n", #expr, __LINE__); ++failures; } } while (0)

/* The RPCs of the party character's classes, of its own components and of LocalPlayerPartyInput, and every other RPC
 * that takes a GameObject, examined (one call level of each body) and not counted: none moves the character, changes its
 * AP or starts or stops what it does on its own. */
typedef struct {
    const char *klass, *rpc, *why;
} uncounted_rpc;
static const uncounted_rpc uncounted[] = {
    {"Mob", "RpcFireBullet", "a bullet's effect"},
    {"Mob", "RpcReactionGrunt", "a sound"},
    {"Mob", "RpcSetPursuit", "an AI flag"},
    {"Mob", "RpcSetShouldEffectsTick", "status effects' ticking"},
    {"Mob", "RpcSetStormer", "an appearance flag"},
    {"Mob", "RpcTriggerDeathAbility_Client", "a death's ability, after RpcSetState"},
    {"Mob", "RpcUpdateTooltipForAttack", "the tooltip"},
    {"Mob", "Rpc_DEBUG_SetCanLoseAP", "debug"},
    {"Mob", "Rpc_DEBUG_SetCanTakeDamage", "debug"},
    {"Mob", "Rpc_DEBUG_SetInfiniteAmmo", "debug"},
    {"Pc", "RpcChangeGender", "appearance"},
    {"Pc", "RpcDisplayDevastation", "an effect"},
    {"Pc", "RpcGiveSkillPoints", "skills"},
    {"Pc", "RpcLeveledUp", "experience"},
    {"Pc", "RpcOnClient_DoPurchaseAttributeLevel", "attributes"},
    {"Pc", "RpcOnClient_DoPurchaseSkillLevel", "skills"},
    {"Pc", "RpcOnClient_GrantSkillLevel", "skills"},
    {"Pc", "RpcPerkGiveFreeNextAttack", "the next attack's cost, not the AP"},
    {"Pc", "RpcPermanentDeath", "a death, after RpcSetState"},
    {"Pc", "RpcPlayHeroicStatusFX", "an effect"},
    {"Pc", "RpcRecoverFromIncapacitatedSFX", "a sound"},
    {"Pc", "RpcRemoveFromDownedList", "the downed list, beside RpcSetState"},
    {"Pc", "RpcRemoveSkillPoints", "skills"},
    {"Pc", "RpcSetTurnsUnconscious", "the bleed-out count"},
    {"Pc", "RpcShowUnconsciousCountDownEffect", "an effect"},
    {"Pc", "RpcXpUpdated", "experience"},
    {"Pc", "Rpc_DEBUG_MaxPerception", "debug"},
    {"Pc", "Rpc_DEBUG_MaxSkills", "debug"},
    {"Pc", "Rpc_DEBUG_RefillAmmo", "debug"},
    {"Cnpc", "RpcGoingRogue", "a companion's AI switch; its moves are NetworkAI RPCs"},
    {"Targetable", "RpcClientTakeDamage", "its body only runs the attack's callback"},
    {"Targetable", "RpcDie", "its body only runs the callback"},
    {"Targetable", "RpcHeal", "its body only runs the callback"},
    {"Targetable", "Rpc_DEBUG_TakeDamage", "debug"},
    {"LocalPlayerPartyInput", "RpcAddCnpcToParty", "a companion joins the party"},
    {"LocalPlayerPartyInput", "RpcAddFollower", "a follower joins a character"},
    {"LocalPlayerPartyInput", "RpcAddFollowerFromObject", "a follower joins a character"},
    {"LocalPlayerPartyInput", "RpcAddPcToRoster", "the roster's character data"},
    {"LocalPlayerPartyInput", "RpcAssignNpcIDAndAddToParty", "a follower's id, then RpcAddFollower"},
    {"LocalPlayerPartyInput", "RpcDischargeAnimalFromKennel", "the kennel"},
    {"LocalPlayerPartyInput", "RpcEnsureCharacterOwnership", "which player owns which character"},
    {"LocalPlayerPartyInput", "RpcFindNewPcToFollow", "which character a follower follows"},
    {"LocalPlayerPartyInput", "RpcIncreaseRetrainingCost", "the retraining cost"},
    {"LocalPlayerPartyInput", "RpcRefundRetrainingCost", "the retraining cost"},
    {"LocalPlayerPartyInput", "RpcRemoveCnpcFromParty", "a companion leaves the party"},
    {"LocalPlayerPartyInput", "RpcRemoveFollower", "a follower leaves"},
    {"LocalPlayerPartyInput", "RpcRemoveFollowerForPC", "a follower leaves"},
    {"LocalPlayerPartyInput", "RpcRemoveFollowerFromKennel", "the kennel"},
    {"LocalPlayerPartyInput", "RpcRemovePcFromParty", "a character leaves the party"},
    {"LocalPlayerPartyInput", "RpcRemovePcFromRoster", "the roster"},
    {"LocalPlayerPartyInput", "RpcResetTimeToNextBanter", "the banter timer"},
    {"LocalPlayerPartyInput", "RpcRetrainPc", "skills, perks and stats"},
    {"LocalPlayerPartyInput", "RpcRetrainPcData", "the roster's character data"},
    {"LocalPlayerPartyInput", "RpcSetNewPcToFollow", "which character a follower follows"},
    {"LocalPlayerPartyInput", "RpcSwapFactionIdsForPlayer", "which player owns a character"},
    {"CombatZone", "RpcAddMobToCombat", "the fight's lists, and the square from where the mob already stands"},
    {"CombatZone", "RpcRemoveMobFromCombat", "the fight's lists and the grid's closed squares"},
    {"CombatZone", "RpcAddCarToCombat", "the fight's lists and the move grid's redraw"},
    {"CombatZone", "RpcRemoveCarFromCombat", "the move grid's redraw"},
    {"CombatZone", "RpcSetLastAttackingNpcWaitingToFinishTurn", "an NPC's turn"},
    {"CutsceneZone", "RpcAddMobToCutscene",
     "a cutscene's cast; for the local party's characters it issues LocalPlayerPartyInput.CommandClearAI, which every peer runs as the counted RpcClearAI"},
    {"LocalPlayer", "RpcNpcRegisterLoot", "an NPC's loot"},
    {"StatusEffects", "RpcFailedToAddStatusEffect", "an event and a callback"},
    {"StatusEffects", "RpcAddStatusEffect",
     "AddStatusEffect_Client: the effect list, Stats.RecalculateAllStats (Stats' own fields; its handlers are UI, an unequip Cmd and a server-only "
     "collider), VFX and scale, the added event (UI, barks, an NPC's charm check); damage, death and AP go to the server as Cmds"},
    {"StatusEffects", "RpcTickStatusEffect", "returns on the host; TickStatusEffect_Client: the effect's VFX and the ticked event (UI); damage only on the server"},
    {"StatusEffects", "RpcRemoveStatusEffect",
     "RemoveStatusEffect_Client: the effect list, Stats.RecalculateAllStats, VFX, scale, the status idle animation's end, the removed event (UI, a "
     "perk's Cmd); the death at an effect's end and the stacks only on the server"},
    {"StatusEffects", "RpcInstantlyRemoveStatusEffect", "RemoveStatusEffect_Client without the fade, as RpcRemoveStatusEffect"},
    {"StatusEffects", "RpcRemoveStatusEffectByCategory", "StatusEffectInstance.Removed for each effect of the category, then Stats.RecalculateAllStats"},
    {"StatusEffects", "RpcRefreshData", "reloads the list through AddStatusEffect_Client, as RpcAddStatusEffect, then Stats.RecalculateAllStats"},
    {"Abilities", "RpcAddHiddenAbilities", "abilities added to the list"},
    {"Abilities", "RpcAddAbility", "an ability added, and an event"},
    {"Abilities", "RpcRemoveAbility", "an ability removed, and an event"},
    {"Abilities", "RpcTickAbility", "an ability's cooldown"},
    {"Equipment", "RpcSwapPrimaryAndSecondaryWeapons", "the weapon slots, the swap's animation and callbacks"},
    {"Equipment", "RpcSwapUsableItems", "the usable items' slots, and an event"},
    {"Equipment", "RpcTakeBulletsOnClientOnly", "the loaded ammo"},
    {"Equipment", "RpcReload", "the loaded ammo and the reload's floating text (Equipment.ReloadWeapon)"},
    {"Equipment", "RpcRemoveItems", "unequipped items: the stats and the visuals"},
    {"Equipment", "RpcRemoveItem", "an unequipped item: the stats and the visuals"},
    {"Equipment", "RpcAddItems", "equipped items: the stats and the visuals"},
    {"Equipment", "RpcAddItemsExclusive", "equipped items: the stats and the visuals"},
    {"Equipment", "RpcAddItem", "an equipped item: the stats and the visuals"},
    {"Equipment", "RpcModEquipment", "a mod attached"},
    {"Equipment", "RpcSyncCheck", "an empty body"},
    {"Equipment", "RpcLoadData", "the saved equipment"},
    {"InXile.Inventory.Inventory", "RpcAddItem", "the inventory's contents"},
    {"InXile.Inventory.Inventory", "RpcAddInstance", "the inventory's contents"},
    {"InXile.Inventory.Inventory", "RpcAddTemplates", "the inventory's contents"},
    {"InXile.Inventory.Inventory", "RpcAddItems", "the inventory's contents"},
    {"InXile.Inventory.Inventory", "RpcAddItemToSlot", "the inventory's contents"},
    {"InXile.Inventory.Inventory", "RpcAddInstanceToSlot", "the inventory's contents"},
    {"InXile.Inventory.Inventory", "RpcTakeItem", "the inventory's contents"},
    {"InXile.Inventory.Inventory", "RpcTakeInstance", "the inventory's contents"},
    {"InXile.Inventory.Inventory", "RpcTakeTemplate", "the inventory's contents"},
    {"InXile.Inventory.Inventory", "RpcTakeTemplateItems", "the inventory's contents"},
    {"InXile.Inventory.Inventory", "RpcTakeFromSlot", "the inventory's contents"},
    {"InXile.Inventory.Inventory", "RpcTransferFrom", "the inventory's contents"},
    {"InXile.Inventory.Inventory", "RpcSwapSlots", "the inventory's contents"},
    {"InXile.Inventory.Inventory", "RpcSwapSlotWithOtherInventory", "the inventory's contents"},
    {"InXile.Inventory.Inventory", "RpcSwapItems", "the inventory's contents"},
    {"InXile.Inventory.Inventory", "RpcSwapItemsWithOtherInventory", "the inventory's contents"},
    {"InXile.Inventory.Inventory", "RpcClear", "the inventory's contents"},
    {"InXile.Inventory.Inventory", "RpcModEquipment", "a mod attached to a carried item"},
    {"InXile.Inventory.Inventory", "RpcSyncCheck", "an empty body"},
    {"InXile.Character.MobPerks", "RpcAddPerk", "a perk added, and its callback"},
    {"InXile.Character.MobPerks", "RpcPurchasePerk", "a perk added, and its callback"},
    {"InXile.Character.MobPerks", "RpcRemovePerk", "a perk's callback"},
    {"InXile.Character.MobPerks", "RpcAddPerkPoint", "perk points, and a callback"},
    {"InXile.Character.MobPerks", "RpcSelectQuirk", "a quirk's perk and the stats"},
    {"InXile.Character.MobPerks", "RpcSelectCharacterBackground", "a background's perk and the stats"},
    {"InXile.Character.PrecisionStrikeController", "RpcSetMeter", "the precision strike meter and its effect"},
};

static int print_sites(void) {
    printf("{\"counted\":[");
    for (size_t i = 0; i < wl3_ms_counted_count; ++i)
        printf("%s{\"class\":\"%s\",\"rpc\":\"%s\",\"rva\":%u,\"kind\":%u,\"hooked\":%s}", i ? "," : "", wl3_ms_counted[i].klass, wl3_ms_counted[i].rpc,
               (unsigned)wl3_ms_counted[i].rva, (unsigned)wl3_ms_counted[i].kind, wl3_ms_counted[i].net_echo ? "false" : "true");
    printf("],\"uncounted\":[");
    for (size_t i = 0; i < sizeof(uncounted) / sizeof(uncounted[0]); ++i)
        printf("%s{\"class\":\"%s\",\"rpc\":\"%s\"}", i ? "," : "", uncounted[i].klass, uncounted[i].rpc);
    printf("]}\n");
    return 0;
}

/* ---- the wire ---- */
static wl3_ms_wire sample(void) {
    wl3_ms_wire w;
    memset(&w, 0, sizeof(w));
    w.kind = WL3_MS_KIND_CORRECTION;
    w.zone_id = 7001;
    w.phase = 12;
    w.character = 345;
    w.count = 0xFFFFFFF0u;
    w.pos[0] = -19.25f;
    w.pos[1] = 32.5f;
    w.pos[2] = 68.75f;
    w.ap = 7;
    return w;
}
static bool decodes_after(const unsigned char *wire, size_t at, unsigned char value) {
    unsigned char copy[WL3_MS_WIRE];
    wl3_ms_wire out;
    memcpy(copy, wire, sizeof(copy));
    copy[at] = value;
    return wl3_ms_decode(copy, sizeof(copy), &out);
}
static void test_wire(void) {
    unsigned char wire[WL3_MS_WIRE];
    wl3_ms_wire w = sample(), out;
    CHECK(wl3_ms_encode(wire, &w) == WL3_MS_WIRE);
    CHECK(wl3_ms_decode(wire, sizeof(wire), &out));
    CHECK(out.kind == w.kind && out.zone_id == w.zone_id && out.phase == w.phase && out.character == w.character && out.count == w.count && out.ap == w.ap);
    CHECK(out.pos[0] == w.pos[0] && out.pos[1] == w.pos[1] && out.pos[2] == w.pos[2]);
    CHECK(wire[0] == 'C' && wire[1] == 'M' && wire[2] == WL3_MS_VERSION && wire[3] == WL3_MS_KIND_CORRECTION);
    CHECK(!wl3_ms_decode(wire, sizeof(wire) - 1, &out));
    CHECK(!decodes_after(wire, 0, 'X'));
    CHECK(!decodes_after(wire, 1, 'X'));
    CHECK(!decodes_after(wire, 2, WL3_MS_VERSION + 1));
    CHECK(!decodes_after(wire, 3, WL3_MS_KIND_AP)); /* an AP push carries no square */
    CHECK(!decodes_after(wire, 3, 4));
    CHECK(!decodes_after(wire, 3, 0));
    CHECK(!decodes_after(wire, 3, WL3_MS_KIND_POSITION)); /* a position-only correction carries AP 0 */
    CHECK(!decodes_after(wire, 34, 1));
    CHECK(!decodes_after(wire, 35, 1));
    CHECK(!decodes_after(wire, 33, 0x80)); /* a negative AP */
    {
        wl3_ms_wire bad = w;
        bad.pos[1] = NAN;
        CHECK(!wl3_ms_encode(wire, &bad));
        bad = w;
        bad.character = 0;
        CHECK(!wl3_ms_encode(wire, &bad));
        bad = w;
        bad.zone_id = 0;
        CHECK(!wl3_ms_encode(wire, &bad));
        bad = w;
        bad.ap = -1;
        CHECK(!wl3_ms_encode(wire, &bad));
        bad = w;
        bad.kind = 0;
        CHECK(!wl3_ms_encode(wire, &bad));
        bad = w;
        bad.kind = WL3_MS_KIND_POSITION;
        CHECK(!wl3_ms_encode(wire, &bad));
        bad.ap = 0;
        CHECK(wl3_ms_encode(wire, &bad) == WL3_MS_WIRE && wire[3] == WL3_MS_KIND_POSITION && wl3_ms_decode(wire, sizeof(wire), &out) &&
              out.kind == WL3_MS_KIND_POSITION && out.ap == 0);
    }
    {
        unsigned char nan_wire[WL3_MS_WIRE];
        float nan_value = NAN;
        uint32_t bits;
        CHECK(wl3_ms_encode(nan_wire, &w) == WL3_MS_WIRE);
        memcpy(&bits, &nan_value, 4);
        for (int i = 0; i < 4; ++i) nan_wire[24 + i] = (unsigned char)(bits >> (8 * i));
        CHECK(!wl3_ms_decode(nan_wire, sizeof(nan_wire), &out));
    }
}
/* UNET's WritePackedUInt32, the writer of the bytes wl3_ms_read_packed reads. */
static size_t write_packed(unsigned char *out, uint32_t v) {
    if (v <= 240) {
        out[0] = (unsigned char)v;
        return 1;
    }
    if (v <= 2287) {
        out[0] = (unsigned char)((v - 240) / 256 + 241);
        out[1] = (unsigned char)((v - 240) % 256);
        return 2;
    }
    if (v <= 67823) {
        out[0] = 249;
        out[1] = (unsigned char)((v - 2288) / 256);
        out[2] = (unsigned char)((v - 2288) % 256);
        return 3;
    }
    if (v <= 16777215) {
        out[0] = 250;
        out[1] = (unsigned char)v;
        out[2] = (unsigned char)(v >> 8);
        out[3] = (unsigned char)(v >> 16);
        return 4;
    }
    out[0] = 251;
    out[1] = (unsigned char)v;
    out[2] = (unsigned char)(v >> 8);
    out[3] = (unsigned char)(v >> 16);
    out[4] = (unsigned char)(v >> 24);
    return 5;
}
static void test_packed(void) {
    static const uint32_t values[] = {0, 1, 130, 240, 241, 2287, 2288, 2289, 67823, 67824, 16777215, 16777216, 0xFFFFFFFFu};
    unsigned char buf[16];
    uint32_t got;
    for (size_t i = 0; i < sizeof(values) / sizeof(values[0]); ++i) {
        size_t n;
        memset(buf, 0xAA, sizeof(buf));
        buf[0] = 1; /* a bool before it, as RpcMove's fromServer */
        n = write_packed(buf + 1, values[i]);
        got = 0;
        CHECK(wl3_ms_read_packed(buf, 1 + n, 1, &got) == n && got == values[i]);
        CHECK(wl3_ms_read_packed(buf, n, 1, &got) == 0); /* one byte short */
    }
    CHECK(wl3_ms_read_packed(buf, 4, 4, &got) == 0 && wl3_ms_read_packed(NULL, 4, 0, &got) == 0);
}

/* ---- the host ---- */
static wl3_ms_arm count_rpc(wl3_ms_record *r, wl3_ms_rpc_kind kind, wl3_ms_class starts, bool host, uintptr_t zone, uint64_t now) {
    wl3_ms_count_facts f;
    memset(&f, 0, sizeof(f));
    f.host = host;
    f.in_phase = true;
    f.standing = host;
    f.zone = zone;
    f.zone_id = 7001;
    f.phase = 12;
    f.now_ms = now;
    return wl3_ms_on_counted(r, kind, starts, &f);
}
static wl3_ms_host_facts host_idle(uint32_t count, uintptr_t zone, uint64_t now) {
    wl3_ms_host_facts f;
    memset(&f, 0, sizeof(f));
    f.count = count;
    f.idle = f.standing = f.in_fight = f.has_position = true;
    f.zone = zone;
    f.position[0] = 5.25f;
    f.position[1] = 1.5f;
    f.position[2] = -3.0f;
    f.ap = 6;
    f.now_ms = now;
    return f;
}
static wl3_ms_path_facts path_facts(uintptr_t zone, uint64_t now) {
    wl3_ms_path_facts f;
    memset(&f, 0, sizeof(f));
    f.host = f.in_phase = true;
    f.zone = zone;
    f.zone_id = 7001;
    f.phase = 12;
    f.now_ms = now;
    return f;
}
static void test_host_rule(void) {
    wl3_ms_record r;
    wl3_ms_pending p, none;
    wl3_ms_host_facts f;
    memset(&r, 0, sizeof(r));
    memset(&none, 0, sizeof(none));
    r.count = 41;
    r.starts = WL3_MS_CLASS_MELEE;
    {
        wl3_ms_path_facts pf = path_facts(0x1000, 5000);
        (void)wl3_ms_on_path_end(&r, &pf);
    }
    p = r.pending;
    f = host_idle(41, 0x1000, 5000);
    CHECK(p.armed && !p.position_only && p.count == 41 && p.klass == WL3_MS_CLASS_MELEE && p.zone_id == 7001 && p.phase == 12);
    CHECK(wl3_ms_host_due(&p, &f) == WL3_MS_HOST_SEND);
    CHECK(wl3_ms_host_due(&none, &f) == WL3_MS_HOST_WAIT);
    f.idle = false; /* the melee walk's attack still runs */
    CHECK(wl3_ms_host_due(&p, &f) == WL3_MS_HOST_WAIT);
    f.now_ms = 5000 + WL3_MS_PENDING_MS - 1;
    CHECK(wl3_ms_host_due(&p, &f) == WL3_MS_HOST_WAIT);
    f.now_ms = 5000 + WL3_MS_PENDING_MS;
    CHECK(wl3_ms_host_due(&p, &f) == WL3_MS_HOST_TIMEOUT);
    f = host_idle(42, 0x1000, 5100); /* a newer RPC ran on the host's copy */
    CHECK(wl3_ms_host_due(&p, &f) == WL3_MS_HOST_SUPERSEDED);
    f = host_idle(41, 0x1000, 5100);
    f.standing = false;
    CHECK(wl3_ms_host_due(&p, &f) == WL3_MS_HOST_DOWN);
    f = host_idle(41, 0x2000, 5100); /* merged into another fight */
    CHECK(wl3_ms_host_due(&p, &f) == WL3_MS_HOST_LEFT);
    f = host_idle(41, 0x1000, 5100);
    f.in_fight = false;
    CHECK(wl3_ms_host_due(&p, &f) == WL3_MS_HOST_LEFT);
    f = host_idle(41, 0x1000, 5100);
    f.has_position = false;
    CHECK(wl3_ms_host_due(&p, &f) == WL3_MS_HOST_NO_SQUARE);
    f = host_idle(41, 0x1000, 5100);
    f.position[2] = INFINITY; /* only a position it can send */
    CHECK(wl3_ms_host_due(&p, &f) == WL3_MS_HOST_NO_SQUARE);
    f = host_idle(42, 0x1000, 5100);
    f.standing = false; /* the count decides first: the RPC that downed it is newer */
    CHECK(wl3_ms_host_due(&p, &f) == WL3_MS_HOST_SUPERSEDED);
    p.position_only = true; /* a turn end's correction takes the count at its send */
    CHECK(wl3_ms_host_due(&p, &f) == WL3_MS_HOST_DOWN);
}
static void test_host_machine(void) {
    wl3_ms_record r;
    wl3_ms_path_facts pf;
    wl3_ms_path_outcome po;
    wl3_ms_host_facts f;
    wl3_ms_host_outcome ho;
    wl3_ms_arm a;
    memset(&r, 0, sizeof(r));
    a = count_rpc(&r, WL3_MS_RPC_COMMAND, WL3_MS_CLASS_MELEE, true, 0x1000, 100);
    CHECK(!a.armed && r.count == 1 && r.ran[1].count == 1 && r.ran[1].ms == 100 && r.starts == WL3_MS_CLASS_MELEE);
    (void)count_rpc(&r, WL3_MS_RPC_AP, WL3_MS_CLASS_OTHER, true, 0x1000, 110);
    CHECK(r.count == 2 && r.starts == WL3_MS_CLASS_MELEE); /* only a command records what it starts */
    pf = path_facts(0x1000, 200);
    po = wl3_ms_on_path_end(&r, &pf);
    CHECK(po.verdict == WL3_MS_PATH_ARMED && po.klass == WL3_MS_CLASS_MELEE && !po.arm.replaced && r.pending.armed && r.pending.count == 2);
    CHECK(r.walked_in_phase.set && r.walked_in_phase.zone == 0x1000 && r.walked_in_phase.zone_id == 7001 && wl3_ms_busy(&r));
    f = host_idle(2, 0x1000, 450);
    ho = wl3_ms_host_step(&r, &f, 21);
    CHECK(ho.verdict == WL3_MS_HOST_SEND && !r.pending.armed && !wl3_ms_busy(&r) && ho.was.armed_ms == 200);
    CHECK(ho.w.kind == WL3_MS_KIND_CORRECTION && ho.w.character == 21 && ho.w.count == 2 && ho.w.zone_id == 7001 && ho.w.phase == 12 && ho.w.ap == 6 &&
          ho.w.pos[0] == 5.25f && ho.w.pos[2] == -3.0f);
    f.ap = 40000;
    r.pending = ho.was;
    CHECK(wl3_ms_host_step(&r, &f, 21).w.ap == INT16_MAX);

    /* the class: the Kodiak's own IsComplete, a melee walk or an interaction as such, anything else a move */
    memset(&r, 0, sizeof(r));
    r.starts = WL3_MS_CLASS_CAR;
    pf.car = false;
    CHECK(wl3_ms_on_path_end(&r, &pf).klass == WL3_MS_CLASS_MOVE);
    pf.car = true;
    CHECK(wl3_ms_on_path_end(&r, &pf).klass == WL3_MS_CLASS_CAR);
    pf.car = false;
    r.starts = WL3_MS_CLASS_INTERACT;
    po = wl3_ms_on_path_end(&r, &pf);
    CHECK(po.klass == WL3_MS_CLASS_INTERACT && po.arm.replaced && po.arm.was.klass == WL3_MS_CLASS_CAR);
    r.starts = WL3_MS_CLASS_OTHER;
    CHECK(wl3_ms_on_path_end(&r, &pf).klass == WL3_MS_CLASS_MOVE);

    /* no arm on a guest, outside a phase, or under another AI */
    memset(&r, 0, sizeof(r));
    pf = path_facts(0x1000, 200);
    pf.host = false;
    CHECK(wl3_ms_on_path_end(&r, &pf).verdict == WL3_MS_PATH_GUEST && !r.pending.armed && !r.walked_in_phase.set);
    pf = path_facts(0x1000, 200);
    pf.in_phase = false;
    CHECK(wl3_ms_on_path_end(&r, &pf).verdict == WL3_MS_PATH_NO_PHASE && !r.pending.armed);
    pf = path_facts(0x1000, 200);
    pf.other_ai = true;
    CHECK(wl3_ms_on_path_end(&r, &pf).verdict == WL3_MS_PATH_OTHER_AI && !r.pending.armed && !r.walked_in_phase.set);

    /* the turn's end after a path in the phase: a position-only correction at the count then, which absorbs later RPCs */
    memset(&r, 0, sizeof(r));
    (void)count_rpc(&r, WL3_MS_RPC_COMMAND, WL3_MS_CLASS_MOVE, true, 0x1000, 100);
    pf = path_facts(0x1000, 300);
    (void)wl3_ms_on_path_end(&r, &pf);
    a = count_rpc(&r, WL3_MS_RPC_TURN_END, WL3_MS_CLASS_OTHER, true, 0x1000, 310);
    CHECK(a.armed && a.replaced && a.was.count == 1 && !a.was.position_only);
    CHECK(r.pending.armed && r.pending.position_only && r.pending.count == 2 && r.pending.klass == WL3_MS_CLASS_TURN_END && r.pending.zone_id == 7001 &&
          r.pending.phase == 12 && r.pending.armed_ms == 310 && !r.walked_in_phase.set && r.after_turn_end.set);
    a = count_rpc(&r, WL3_MS_RPC_COMMAND, WL3_MS_CLASS_OTHER, true, 0x1000, 320); /* a deferred Prepare's attack */
    CHECK(!a.armed && r.pending.armed_ms == 310);
    f = host_idle(3, 0x1000, 900);
    ho = wl3_ms_host_step(&r, &f, 21);
    CHECK(ho.verdict == WL3_MS_HOST_SEND && ho.w.kind == WL3_MS_KIND_POSITION && ho.w.count == 3 && ho.w.ap == 0 && !r.pending.armed);
    /* sent: an RPC that was still in flight to the host's own client re-arms it, until the next turn's start */
    a = count_rpc(&r, WL3_MS_RPC_AP, WL3_MS_CLASS_OTHER, true, 0x1000, 1000);
    CHECK(a.armed && !a.replaced && r.pending.position_only && r.pending.count == 4 && r.pending.zone_id == 7001);
    a = count_rpc(&r, WL3_MS_RPC_STATE, WL3_MS_CLASS_OTHER, true, 0x1000, 1010);
    CHECK(!a.armed && r.pending.armed); /* an armed one takes the count at its send */
    f = host_idle(5, 0x1000, 1050);
    CHECK(wl3_ms_host_step(&r, &f, 21).w.count == 5);
    a = count_rpc(&r, WL3_MS_RPC_TURN_START, WL3_MS_CLASS_OTHER, true, 0x1000, 1100);
    CHECK(a.armed && r.pending.position_only && r.pending.count == 6 && !r.after_turn_end.set && !r.walked_in_phase.set); /* counted in, then closed */
    r.pending.armed = false;
    CHECK(!count_rpc(&r, WL3_MS_RPC_AP, WL3_MS_CLASS_OTHER, true, 0x1000, 1200).armed);
    /* a fight's start or end closes it without one */
    memset(&r, 0, sizeof(r));
    (void)wl3_ms_on_path_end(&r, &pf);
    r.pending.armed = false;
    (void)count_rpc(&r, WL3_MS_RPC_TURN_END, WL3_MS_CLASS_OTHER, true, 0x1000, 1300);
    r.pending.armed = false;
    CHECK(!count_rpc(&r, WL3_MS_RPC_FIGHT, WL3_MS_CLASS_OTHER, true, 0x1000, 1400).armed && !r.after_turn_end.set);
    /* the turn may end while the host's copy still walks: the path's command marks it */
    memset(&r, 0, sizeof(r));
    (void)count_rpc(&r, WL3_MS_RPC_COMMAND, WL3_MS_CLASS_MELEE, true, 0x1000, 100);
    CHECK(r.walked_in_phase.set && !r.pending.armed);
    CHECK(count_rpc(&r, WL3_MS_RPC_TURN_END, WL3_MS_CLASS_OTHER, true, 0x1000, 200).armed && r.pending.count == 2);
    {
        wl3_ms_count_facts cf;
        memset(&r, 0, sizeof(r));
        memset(&cf, 0, sizeof(cf));
        cf.host = true;
        cf.zone = 0x1000;
        cf.now_ms = 100;
        (void)wl3_ms_on_counted(&r, WL3_MS_RPC_COMMAND, WL3_MS_CLASS_MOVE, &cf); /* no phase runs */
        CHECK(!r.walked_in_phase.set);
        cf.in_phase = true;
        (void)wl3_ms_on_counted(&r, WL3_MS_RPC_COMMAND, WL3_MS_CLASS_OTHER, &cf); /* no path */
        CHECK(!r.walked_in_phase.set);
    }
    /* none without a walk in the phase, in another fight, on a guest, or after the turn's or fight's start */
    memset(&r, 0, sizeof(r));
    CHECK(!count_rpc(&r, WL3_MS_RPC_TURN_END, WL3_MS_CLASS_OTHER, true, 0x1000, 100).armed);
    (void)wl3_ms_on_path_end(&r, &pf);
    r.pending.armed = false;
    CHECK(!count_rpc(&r, WL3_MS_RPC_TURN_END, WL3_MS_CLASS_OTHER, true, 0x2000, 400).armed && !r.walked_in_phase.set && !r.after_turn_end.set);
    (void)wl3_ms_on_path_end(&r, &pf);
    r.pending.armed = false;
    CHECK(!count_rpc(&r, WL3_MS_RPC_TURN_END, WL3_MS_CLASS_OTHER, false, 0x1000, 400).armed && !r.after_turn_end.set);
    memset(&r, 0, sizeof(r));
    (void)wl3_ms_on_path_end(&r, &pf);
    r.pending.armed = false;
    (void)count_rpc(&r, WL3_MS_RPC_AP, WL3_MS_CLASS_OTHER, true, 0x1000, 400);
    CHECK(r.walked_in_phase.set && !r.pending.armed); /* another RPC keeps the mark */
    (void)count_rpc(&r, WL3_MS_RPC_TURN_START, WL3_MS_CLASS_OTHER, true, 0x1000, 400);
    CHECK(!r.walked_in_phase.set && !count_rpc(&r, WL3_MS_RPC_TURN_END, WL3_MS_CLASS_OTHER, true, 0x1000, 500).armed);
    (void)wl3_ms_on_path_end(&r, &pf);
    r.pending.armed = false;
    (void)count_rpc(&r, WL3_MS_RPC_FIGHT, WL3_MS_CLASS_OTHER, true, 0x1000, 400);
    CHECK(!r.walked_in_phase.set && !count_rpc(&r, WL3_MS_RPC_TURN_END, WL3_MS_CLASS_OTHER, true, 0x1000, 500).armed);
}

/* ---- the guests ---- */
static wl3_ms_wire wire_at(uint32_t count, uint8_t kind, int ap) {
    wl3_ms_wire w = sample();
    w.count = count;
    w.kind = kind;
    w.ap = (int16_t)ap;
    return w;
}
static wl3_ms_peer_facts peer(uint32_t count, bool idle, uint64_t now) {
    wl3_ms_peer_facts f;
    f.count = count;
    f.idle = idle;
    f.in_fight = true;
    f.now_ms = now;
    return f;
}
static void test_peer_rules(void) {
    wl3_ms_held h, none;
    wl3_ms_peer_facts f;
    memset(&h, 0, sizeof(h));
    memset(&none, 0, sizeof(none));
    h.held = true;
    h.expect = 9;
    h.w = wire_at(9, WL3_MS_KIND_CORRECTION, 5);
    h.arrived_ms = 1000;
    CHECK(wl3_ms_peer_arrive(9, 9) == WL3_MS_ARRIVE_MATCH);
    CHECK(wl3_ms_peer_arrive(10, 9) == WL3_MS_ARRIVE_STALE);
    CHECK(wl3_ms_peer_arrive(7, 9) == WL3_MS_ARRIVE_REBASE);
    CHECK(wl3_ms_peer_arrive(2, 0xFFFFFFFEu) == WL3_MS_ARRIVE_STALE); /* across the counter's wrap */
    CHECK(wl3_ms_peer_arrive(0xFFFFFFFEu, 2) == WL3_MS_ARRIVE_REBASE);
    f = peer(9, true, 1000);
    CHECK(wl3_ms_peer_due(&h, &f) == WL3_MS_PEER_APPLY && wl3_ms_peer_due(&none, &f) == WL3_MS_PEER_WAIT);
    f = peer(9, false, 1000); /* its copy still walks */
    CHECK(wl3_ms_peer_due(&h, &f) == WL3_MS_PEER_WAIT);
    f.now_ms = 1000 + WL3_MS_HOLD_MS - 1;
    CHECK(wl3_ms_peer_due(&h, &f) == WL3_MS_PEER_WAIT);
    f.now_ms = 1000 + WL3_MS_HOLD_MS;
    CHECK(wl3_ms_peer_due(&h, &f) == WL3_MS_PEER_TIMEOUT);
    f = peer(10, true, 1200);
    CHECK(wl3_ms_peer_due(&h, &f) == WL3_MS_PEER_NEWER);
    f = peer(9, true, 1200);
    f.in_fight = false;
    CHECK(wl3_ms_peer_due(&h, &f) == WL3_MS_PEER_LEFT);
    h.expect = 14; /* a hold that rebases down compares the count it had */
    f = peer(14, true, 1200);
    CHECK(wl3_ms_peer_due(&h, &f) == WL3_MS_PEER_APPLY);
    CHECK(wl3_ms_cause_of(WL3_MS_RPC_TURN_END | WL3_MS_RPC_COMMAND) == WL3_MS_CAUSE_COMMAND && wl3_ms_cause_of(WL3_MS_RPC_MOVE) == WL3_MS_CAUSE_COMMAND);
    CHECK(wl3_ms_cause_of(WL3_MS_RPC_TURN_START) == WL3_MS_CAUSE_TURN && wl3_ms_cause_of(WL3_MS_RPC_FIGHT | WL3_MS_RPC_AP) == WL3_MS_CAUSE_TURN);
    CHECK(wl3_ms_cause_of(WL3_MS_RPC_AP | WL3_MS_RPC_STATE) == WL3_MS_CAUSE_AP && wl3_ms_cause_of(WL3_MS_RPC_STATE | WL3_MS_RPC_GRID) == WL3_MS_CAUSE_STATE);
    CHECK(wl3_ms_cause_of(WL3_MS_RPC_GRID) == WL3_MS_CAUSE_GRID && wl3_ms_cause_of(0) == WL3_MS_CAUSE_OTHER);
    CHECK(!strcmp(wl3_ms_cause_name(WL3_MS_CAUSE_COMMAND), "newer command") && !strcmp(wl3_ms_cause_name(WL3_MS_CAUSE_TURN), "turn or fight start or end"));
}
static void test_guest_machine(void) {
    wl3_ms_record r;
    wl3_ms_wire w;
    wl3_ms_arrival_outcome a;
    wl3_ms_peer_facts f;
    wl3_ms_peer_outcome o;
    wl3_ms_measure m;
    memset(&r, 0, sizeof(r));
    (void)count_rpc(&r, WL3_MS_RPC_COMMAND, WL3_MS_CLASS_MOVE, false, 0x1000, 100);
    w = wire_at(1, WL3_MS_KIND_CORRECTION, 5);
    a = wl3_ms_on_arrival(&r, &w, 300);
    CHECK(a.verdict == WL3_MS_ARRIVAL_HELD && !a.rebased && !a.down && !a.replaced && r.held.held && r.held.expect == 1 && r.held.arrived_ms == 300);
    (void)count_rpc(&r, WL3_MS_RPC_AP, WL3_MS_CLASS_OTHER, false, 0x1000, 310);
    (void)count_rpc(&r, WL3_MS_RPC_STATE, WL3_MS_CLASS_OTHER, false, 0x1000, 320);
    CHECK(r.held_kinds == (WL3_MS_RPC_AP | WL3_MS_RPC_STATE));
    f = peer(3, true, 330);
    o = wl3_ms_guest_step(&r, &f);
    CHECK(o.verdict == WL3_MS_PEER_NEWER && o.cause == WL3_MS_CAUSE_AP && !r.held.held && o.was.w.count == 1);
    CHECK(r.measure.armed && r.measure.why == WL3_MS_PEER_NEWER && r.measure.pos[0] == w.pos[0] && r.measure.zone_id == 7001 && wl3_ms_busy(&r));
    CHECK(!wl3_ms_measure_take(&r, false, &m) && wl3_ms_measure_take(&r, true, &m) && m.cause == WL3_MS_CAUSE_AP && !r.measure.armed);
    /* a newer command moves the copy itself: nothing to measure */
    w = wire_at(3, WL3_MS_KIND_CORRECTION, 5);
    (void)wl3_ms_on_arrival(&r, &w, 400);
    (void)count_rpc(&r, WL3_MS_RPC_GRID, WL3_MS_CLASS_OTHER, false, 0x1000, 410);
    f = peer(4, true, 420);
    o = wl3_ms_guest_step(&r, &f);
    CHECK(o.verdict == WL3_MS_PEER_NEWER && o.cause == WL3_MS_CAUSE_GRID && !r.measure.armed);
    /* a measurement armed by a turn's end ends at the next move */
    w = wire_at(4, WL3_MS_KIND_CORRECTION, 5);
    (void)wl3_ms_on_arrival(&r, &w, 500);
    (void)count_rpc(&r, WL3_MS_RPC_TURN_END, WL3_MS_CLASS_OTHER, false, 0x1000, 510);
    f = peer(5, false, 520);
    (void)wl3_ms_guest_step(&r, &f);
    CHECK(r.measure.armed);
    (void)count_rpc(&r, WL3_MS_RPC_COMMAND, WL3_MS_CLASS_MOVE, false, 0x1000, 530);
    CHECK(!r.measure.armed);
    /* and at a new correction's arrival */
    w = wire_at(6, WL3_MS_KIND_CORRECTION, 5);
    (void)wl3_ms_on_arrival(&r, &w, 600);
    (void)count_rpc(&r, WL3_MS_RPC_TURN_END, WL3_MS_CLASS_OTHER, false, 0x1000, 610);
    f = peer(7, true, 620);
    (void)wl3_ms_guest_step(&r, &f);
    CHECK(r.measure.armed);
    w = wire_at(7, WL3_MS_KIND_POSITION, 0);
    (void)wl3_ms_on_arrival(&r, &w, 630);
    CHECK(!r.measure.armed && r.held.held);
    f = peer(7, true, 640);
    o = wl3_ms_guest_step(&r, &f);
    CHECK(o.verdict == WL3_MS_PEER_APPLY && !o.rebased_down && r.count == 7);

    /* stale while the RPC after the message's count could still be in flight to the host's own client; held to rebase
     * down once it ran here WL3_MS_IN_FLIGHT_MS ago */
    memset(&r, 0, sizeof(r));
    r.count = 19;
    (void)count_rpc(&r, WL3_MS_RPC_COMMAND, WL3_MS_CLASS_MOVE, false, 0x1000, 1000); /* 20 */
    (void)count_rpc(&r, WL3_MS_RPC_AP, WL3_MS_CLASS_OTHER, false, 0x1000, 1000 + WL3_MS_IN_FLIGHT_MS - 10); /* 21 */
    w = wire_at(19, WL3_MS_KIND_CORRECTION, 5);
    a = wl3_ms_on_arrival(&r, &w, 1000 + WL3_MS_IN_FLIGHT_MS - 1);
    CHECK(a.verdict == WL3_MS_ARRIVAL_STALE && !r.held.held && r.count == 21);
    a = wl3_ms_on_arrival(&r, &w, 1000 + WL3_MS_IN_FLIGHT_MS); /* keyed on RPC 20, not on the newer 21 */
    CHECK(a.verdict == WL3_MS_ARRIVAL_HELD && a.down && a.ahead_kept && a.ahead_ms == WL3_MS_IN_FLIGHT_MS && r.held.down && r.held.expect == 21 &&
          r.count == 21);
    f = peer(21, false, 1000 + WL3_MS_IN_FLIGHT_MS + 5);
    CHECK(wl3_ms_guest_step(&r, &f).verdict == WL3_MS_PEER_WAIT);
    f.idle = true;
    o = wl3_ms_guest_step(&r, &f);
    CHECK(o.verdict == WL3_MS_PEER_APPLY && o.rebased_down && o.count_before == 21 && r.count == 19);
    /* an earlier session's count: the RPC after the message's never ran here, however recent the last one */
    memset(&r, 0, sizeof(r));
    r.count = 900;
    (void)count_rpc(&r, WL3_MS_RPC_COMMAND, WL3_MS_CLASS_MOVE, false, 0x1000, 3000);
    w = wire_at(20, WL3_MS_KIND_CORRECTION, 5);
    a = wl3_ms_on_arrival(&r, &w, 3010);
    CHECK(a.verdict == WL3_MS_ARRIVAL_HELD && a.down && !a.ahead_kept && r.held.expect == 901);
    /* ahead by more than the RPCs kept */
    memset(&r, 0, sizeof(r));
    for (int i = 0; i < (int)WL3_MS_RECENT + 2; ++i) (void)count_rpc(&r, WL3_MS_RPC_AP, WL3_MS_CLASS_OTHER, false, 0x1000, 4000);
    w = wire_at(1, WL3_MS_KIND_CORRECTION, 5);
    a = wl3_ms_on_arrival(&r, &w, 4001);
    CHECK(a.verdict == WL3_MS_ARRIVAL_HELD && a.down && !a.ahead_kept);
    /* a counted RPC during that hold drops it, the count left as it was */
    memset(&r, 0, sizeof(r));
    r.count = 900;
    w = wire_at(20, WL3_MS_KIND_CORRECTION, 5);
    CHECK(wl3_ms_on_arrival(&r, &w, 50000).down);
    (void)count_rpc(&r, WL3_MS_RPC_COMMAND, WL3_MS_CLASS_MOVE, false, 0x1000, 50010);
    f = peer(901, true, 50020);
    o = wl3_ms_guest_step(&r, &f);
    CHECK(o.verdict == WL3_MS_PEER_NEWER && !o.rebased_down && r.count == 901);

    /* a rebase, a replacement, and a scripted warp's drop before the next counted RPC */
    memset(&r, 0, sizeof(r));
    r.count = 2;
    w = wire_at(5, WL3_MS_KIND_CORRECTION, 5);
    a = wl3_ms_on_arrival(&r, &w, 100);
    CHECK(a.rebased && a.count_before == 2 && r.count == 5 && r.held.expect == 5);
    w.pos[0] = 1.0f;
    a = wl3_ms_on_arrival(&r, &w, 150);
    CHECK(a.replaced && a.replaced_count == 5 && r.held.w.pos[0] == 1.0f && r.held.arrived_ms == 150);
    CHECK(a.replaced_zone_id == w.zone_id && a.replaced_phase == w.phase);
    CHECK(wl3_ms_on_scripted_warp(&r, false).verdict == WL3_MS_WARP_DROPPED_HELD && !r.held.held && r.warped);
    a = wl3_ms_on_arrival(&r, &w, 200);
    CHECK(a.verdict == WL3_MS_ARRIVAL_WARPED && !r.held.held);
    w = wire_at(9, WL3_MS_KIND_CORRECTION, 5);
    a = wl3_ms_on_arrival(&r, &w, 210);
    CHECK(a.verdict == WL3_MS_ARRIVAL_WARPED && a.rebased && r.count == 9); /* the rebase still happens */
    (void)count_rpc(&r, WL3_MS_RPC_COMMAND, WL3_MS_CLASS_MOVE, false, 0x1000, 220);
    w = wire_at(10, WL3_MS_KIND_CORRECTION, 5);
    CHECK(!r.warped && wl3_ms_on_arrival(&r, &w, 230).verdict == WL3_MS_ARRIVAL_HELD);
    CHECK(wl3_ms_on_scripted_warp(&r, false).verdict == WL3_MS_WARP_DROPPED_HELD);
    CHECK(wl3_ms_on_scripted_warp(&r, false).verdict == WL3_MS_WARP_NOTHING);
    /* the host drops its armed correction, never holds */
    memset(&r, 0, sizeof(r));
    {
        wl3_ms_path_facts pf = path_facts(0x1000, 100);
        (void)wl3_ms_on_path_end(&r, &pf);
    }
    CHECK(wl3_ms_on_scripted_warp(&r, true).verdict == WL3_MS_WARP_DROPPED_ARMED && !r.pending.armed && !r.warped);
    CHECK(wl3_ms_on_scripted_warp(&r, true).verdict == WL3_MS_WARP_NOTHING);
}
static void test_apply_and_stick(void) {
    wl3_ms_wire w = wire_at(1, WL3_MS_KIND_CORRECTION, 3), p = wire_at(1, WL3_MS_KIND_POSITION, 0);
    wl3_ms_apply a = wl3_ms_plan_apply(&w, 0.0f, 3);
    wl3_ms_record r;
    CHECK(!a.move && a.ap_delta == 0 && !a.redraw);
    a = wl3_ms_plan_apply(&w, WL3_MS_SAME_SQUARE, 5);
    CHECK(!a.move && a.ap_delta == -2 && !a.redraw);
    a = wl3_ms_plan_apply(&w, WL3_MS_SAME_SQUARE * 2.0f + 0.75f, 1);
    CHECK(a.move && a.ap_delta == 2 && a.redraw);
    a = wl3_ms_plan_apply(&w, 0.75f, 3); /* moved at equal AP */
    CHECK(a.move && a.ap_delta == 0 && a.redraw);
    a = wl3_ms_plan_apply(&w, 0.75f, 5); /* moved and lowered: Pc.RemoveActionPoints redraws */
    CHECK(a.move && a.ap_delta == -2 && !a.redraw);
    a = wl3_ms_plan_apply(&w, 0.0f, 1); /* a raise on the square */
    CHECK(!a.move && a.ap_delta == 2 && a.redraw);
    a = wl3_ms_plan_apply(&p, 0.75f, 8); /* a position-only correction leaves the AP */
    CHECK(a.move && a.ap_delta == 0 && a.redraw);
    a = wl3_ms_plan_apply(&w, INFINITY, 3);
    CHECK(a.move);
    CHECK(wl3_ms_same_square(0.0f) && wl3_ms_same_square(WL3_MS_SAME_SQUARE) && !wl3_ms_same_square(0.75f));

    memset(&r, 0, sizeof(r));
    r.count = 4;
    wl3_ms_on_applied(&r, &w, 1000);
    CHECK(r.stick.on && r.stick.count == 4 && r.stick.due_ms == 1000 + WL3_MS_STICK_MS && r.stick.zone_id == 7001 && wl3_ms_busy(&r));
    CHECK(!wl3_ms_stick_due(&r, 1000 + WL3_MS_STICK_MS - 1) && wl3_ms_stick_due(&r, 1000 + WL3_MS_STICK_MS));
    CHECK(wl3_ms_stick_end(&r, true, 0.0f) == WL3_MS_STUCK && !r.stick.on);
    wl3_ms_on_applied(&r, &w, 1000);
    CHECK(wl3_ms_stick_end(&r, true, 0.75f) == WL3_MS_UNSTUCK);
    wl3_ms_on_applied(&r, &w, 1000);
    CHECK(wl3_ms_stick_end(&r, false, 0.0f) == WL3_MS_STICK_UNKNOWN);
    wl3_ms_on_applied(&r, &w, 1000);
    (void)count_rpc(&r, WL3_MS_RPC_COMMAND, WL3_MS_CLASS_MOVE, false, 0, 1100);
    CHECK(wl3_ms_stick_end(&r, true, 0.75f) == WL3_MS_COUNTED_SINCE);
    wl3_ms_on_applied(&r, &w, 1000);
    (void)count_rpc(&r, WL3_MS_RPC_MOVE, WL3_MS_CLASS_OTHER, false, 0, 1100); /* the drift check's walk-back */
    CHECK(wl3_ms_stick_end(&r, true, 0.75f) == WL3_MS_MOVED_AGAIN);
    wl3_ms_on_applied(&r, &w, 1000); /* the next apply's check starts afresh */
    (void)count_rpc(&r, WL3_MS_RPC_AP, WL3_MS_CLASS_OTHER, false, 0, 1100);
    CHECK(wl3_ms_stick_end(&r, true, 0.75f) == WL3_MS_COUNTED_SINCE);
    r.measure.armed = true;
    wl3_ms_on_applied(&r, &w, 1000);
    CHECK(!r.measure.armed); /* an apply ends a dropped correction's measurement */
    r.measure.armed = true;
    (void)wl3_ms_on_scripted_warp(&r, false);
    CHECK(!r.measure.armed); /* and so does a scripted warp */
    r.warped = false;
    wl3_ms_on_applied(&r, &w, 1000);
    CHECK(wl3_ms_on_scripted_warp(&r, false).verdict == WL3_MS_WARP_NOTHING && !r.stick.on); /* a scripted warp ends the check */
    r.warped = false;
    wl3_ms_on_applied(&r, &w, 1000);
    w.count = r.count;
    CHECK(wl3_ms_on_arrival(&r, &w, 1100).verdict == WL3_MS_ARRIVAL_HELD && !r.stick.on); /* so does a new hold */
}
static void test_expiry(void) {
    wl3_ms_record r;
    wl3_ms_wire w = wire_at(1, WL3_MS_KIND_CORRECTION, 3);
    wl3_ms_path_facts pf = path_facts(0x1000, 1000);
    wl3_ms_expiry e;
    memset(&r, 0, sizeof(r));
    (void)wl3_ms_on_path_end(&r, &pf);
    e = wl3_ms_expire(&r, 1000 + WL3_MS_PENDING_MS - 1);
    CHECK(!e.pending_dropped && r.pending.armed);
    e = wl3_ms_expire(&r, 1000 + WL3_MS_PENDING_MS);
    CHECK(e.pending_dropped && e.pending.count == 0 && !r.pending.armed);
    memset(&r, 0, sizeof(r));
    r.count = 1;
    (void)wl3_ms_on_arrival(&r, &w, 2000);
    e = wl3_ms_expire(&r, 2000 + WL3_MS_HOLD_MS - 1);
    CHECK(!e.held_dropped && r.held.held);
    e = wl3_ms_expire(&r, 2000 + WL3_MS_HOLD_MS);
    CHECK(e.held_dropped && !r.held.held && r.measure.armed && r.measure.why == WL3_MS_PEER_TIMEOUT);
    e = wl3_ms_expire(&r, 2000 + 2 * WL3_MS_HOLD_MS);
    CHECK(!r.measure.armed && !wl3_ms_busy(&r));
    wl3_ms_on_applied(&r, &w, 5000);
    (void)wl3_ms_expire(&r, 5000 + 2 * WL3_MS_STICK_MS - 1);
    CHECK(r.stick.on);
    (void)wl3_ms_expire(&r, 5000 + 2 * WL3_MS_STICK_MS);
    CHECK(!r.stick.on);
}

/* ---- the AP push ---- */
static wl3_ms_ap_arm_facts ap_arm_at(uint64_t now) {
    wl3_ms_ap_arm_facts f;
    memset(&f, 0, sizeof(f));
    f.host = f.in_phase = f.standing = true;
    f.kind = WL3_MS_RPC_COMMAND;
    f.zone = 0x1000;
    f.zone_id = 7001;
    f.phase = 12;
    f.now_ms = now;
    return f;
}
static void ap_arm(wl3_ms_record *r, uint64_t now) {
    wl3_ms_ap_arm_facts f = ap_arm_at(now);
    (void)wl3_ms_ap_on_counted(r, &f);
}
static wl3_ms_ap_host_facts ap_host(bool settled, int ap, uint32_t count, uint64_t now) {
    wl3_ms_ap_host_facts f;
    memset(&f, 0, sizeof(f));
    f.settled = settled;
    f.standing = f.in_fight = true;
    f.zone = 0x1000;
    f.ap = ap;
    f.count = count;
    f.now_ms = now;
    return f;
}
static wl3_ms_ap_host_verdict ap_host_verdict(wl3_ms_record *r, wl3_ms_ap_host_facts f) { return wl3_ms_ap_host_step(r, &f, 21).verdict; }
static wl3_ms_wire ap_push(uint32_t count, int ap) {
    wl3_ms_wire w = wire_at(count, WL3_MS_KIND_AP, ap);
    memset(w.pos, 0, sizeof(w.pos));
    return w;
}
static void ap_arrives(wl3_ms_record *r, uint32_t count, int ap, uint64_t now) {
    wl3_ms_wire w = ap_push(count, ap);
    (void)wl3_ms_ap_on_arrival(r, &w, now);
}
static wl3_ms_ap_peer_facts ap_peer(uint32_t count, bool settled) {
    wl3_ms_ap_peer_facts f;
    f.count = count;
    f.zone_id = 7001;
    f.settled = settled;
    f.in_fight = true;
    return f;
}
static wl3_ms_ap_peer_outcome ap_guest(wl3_ms_record *r, uint32_t count, bool settled) {
    wl3_ms_ap_peer_facts f = ap_peer(count, settled);
    return wl3_ms_ap_guest_step(r, &f);
}
static void test_ap_wire(void) {
    unsigned char wire[WL3_MS_WIRE];
    wl3_ms_wire w = ap_push(9, 0), out;
    CHECK(wl3_ms_encode(wire, &w) == WL3_MS_WIRE && wire[2] == WL3_MS_VERSION && wire[3] == WL3_MS_KIND_AP);
    CHECK(wl3_ms_decode(wire, sizeof(wire), &out) && out.kind == WL3_MS_KIND_AP && out.count == 9 && out.ap == 0 && out.character == 345);
    CHECK(!decodes_after(wire, 2, 1)); /* a release that sends version 1 knows no AP push */
    CHECK(!decodes_after(wire, 20, 0x3F)); /* an AP push carries no square */
    w.ap = 12;
    CHECK(wl3_ms_encode(wire, &w) == WL3_MS_WIRE && wl3_ms_decode(wire, sizeof(wire), &out) && out.ap == 12);
    w.pos[2] = 1.0f;
    CHECK(!wl3_ms_encode(wire, &w));
    w = ap_push(9, -1);
    CHECK(!wl3_ms_encode(wire, &w));
}
static void test_ap_host(void) {
    wl3_ms_record r;
    wl3_ms_ap_arm_facts a;
    wl3_ms_ap_host_outcome o;
    wl3_ms_ap_host_facts f;
    wl3_ms_ap_due due;
    memset(&r, 0, sizeof(r));
    a = ap_arm_at(100);
    a.host = false;
    CHECK(wl3_ms_ap_on_counted(&r, &a) == WL3_MS_AP_NO_ARM);
    a = ap_arm_at(100);
    a.in_phase = false;
    CHECK(wl3_ms_ap_on_counted(&r, &a) == WL3_MS_AP_NO_ARM);
    a = ap_arm_at(100);
    a.standing = false;
    CHECK(wl3_ms_ap_on_counted(&r, &a) == WL3_MS_AP_NO_ARM);
    a = ap_arm_at(100);
    a.kind = WL3_MS_RPC_FIGHT;
    CHECK(wl3_ms_ap_on_counted(&r, &a) == WL3_MS_AP_NO_ARM);
    a = ap_arm_at(100);
    a.other_ai = true;
    CHECK(wl3_ms_ap_on_counted(&r, &a) == WL3_MS_AP_NO_ARM && !r.ap_due.armed && !wl3_ms_busy(&r));
    a = ap_arm_at(100);
    CHECK(wl3_ms_ap_on_counted(&r, &a) == WL3_MS_AP_ARMED && r.ap_due.armed && r.ap_due.zone_id == 7001 && r.ap_due.phase == 12 &&
          r.ap_due.armed_ms == 100 && wl3_ms_busy(&r) && wl3_ms_open_in_fight(&r, 7001) && !wl3_ms_open_in_fight(&r, 7002));
    a = ap_arm_at(250);
    a.kind = WL3_MS_RPC_AP; /* any counted RPC re-arms; the AI is asked only before the first arm */
    a.other_ai = true;
    CHECK(wl3_ms_ap_on_counted(&r, &a) == WL3_MS_AP_REARMED && r.ap_due.armed_ms == 250);

    CHECK(ap_host_verdict(&r, ap_host(false, 5, 3, 300)) == WL3_MS_AP_WAIT && r.ap_due.armed); /* the copy still has an action listed */
    f = ap_host(true, 4, 4, 310);
    o = wl3_ms_ap_host_step(&r, &f, 21);
    CHECK(o.verdict == WL3_MS_AP_SEND && !r.ap_due.armed && o.was.armed_ms == 250 && !wl3_ms_busy(&r));
    CHECK(o.w.kind == WL3_MS_KIND_AP && o.w.character == 21 && o.w.count == 4 && o.w.ap == 4 && o.w.zone_id == 7001 && o.w.phase == 12 &&
          o.w.pos[0] == 0.0f && o.w.pos[1] == 0.0f && o.w.pos[2] == 0.0f);
    {
        unsigned char wire[WL3_MS_WIRE];
        CHECK(wl3_ms_encode(wire, &o.w) == WL3_MS_WIRE);
    }
    CHECK(ap_host_verdict(&r, ap_host(true, 4, 4, 320)) == WL3_MS_AP_WAIT); /* one push per arm */

    ap_arm(&r, 400);
    f = ap_host(true, 0, 5, 410);
    o = wl3_ms_ap_host_step(&r, &f, 21);
    CHECK(o.verdict == WL3_MS_AP_SEND && o.w.ap == 0); /* a copy at 0 AP is pushed at 0 */
    ap_arm(&r, 400);
    f = ap_host(true, -3, 5, 410);
    CHECK(wl3_ms_ap_host_step(&r, &f, 21).w.ap == 0);
    ap_arm(&r, 400);
    f = ap_host(true, 40000, 5, 410);
    CHECK(wl3_ms_ap_host_step(&r, &f, 21).w.ap == INT16_MAX);

    ap_arm(&r, 500);
    f = ap_host(true, 4, 5, 510);
    f.standing = false;
    CHECK(ap_host_verdict(&r, f) == WL3_MS_AP_DOWN && !r.ap_due.armed);
    ap_arm(&r, 500);
    f = ap_host(true, 4, 5, 510);
    f.zone = 0x2000; /* merged into another fight */
    CHECK(ap_host_verdict(&r, f) == WL3_MS_AP_LEFT);
    ap_arm(&r, 500);
    f = ap_host(true, 4, 5, 510);
    f.in_fight = false;
    CHECK(ap_host_verdict(&r, f) == WL3_MS_AP_LEFT);
    ap_arm(&r, 1000);
    CHECK(ap_host_verdict(&r, ap_host(false, 4, 5, 1000 + WL3_MS_PENDING_MS - 1)) == WL3_MS_AP_WAIT);
    CHECK(ap_host_verdict(&r, ap_host(false, 4, 5, 1000 + WL3_MS_PENDING_MS)) == WL3_MS_AP_TIMEOUT && !r.ap_due.armed);

    ap_arm(&r, 2000); /* the sweep's bound for a copy whose AI stopped updating */
    CHECK(!wl3_ms_ap_expire(&r, 2000 + WL3_MS_PENDING_MS - 1).armed && r.ap_due.armed);
    due = wl3_ms_ap_expire(&r, 2000 + WL3_MS_PENDING_MS);
    CHECK(due.armed && due.zone_id == 7001 && due.armed_ms == 2000 && !r.ap_due.armed);
    CHECK(!wl3_ms_ap_expire(&r, 2000 + 2 * WL3_MS_PENDING_MS).armed);
    ap_arm(&r, 3000);
    due = wl3_ms_ap_disarm(&r);
    CHECK(due.armed && due.armed_ms == 3000 && due.zone_id == 7001 && !r.ap_due.armed && !wl3_ms_ap_disarm(&r).armed);
    CHECK(!strcmp(wl3_ms_ap_host_verdict_name(WL3_MS_AP_LEFT), "left the fight") && !strcmp(wl3_ms_ap_host_verdict_name(WL3_MS_AP_TIMEOUT), "timeout"));
}
static void test_ap_guest(void) {
    wl3_ms_record r;
    wl3_ms_wire w;
    wl3_ms_ap_arrival a;
    wl3_ms_ap_peer_outcome o;
    wl3_ms_ap_peer_facts f;
    wl3_ms_ap_value dropped;
    wl3_ms_apply plan;
    memset(&r, 0, sizeof(r));
    r.count = 5;
    w = ap_push(5, 3);
    a = wl3_ms_ap_on_arrival(&r, &w, 100);
    CHECK(!a.rebased && !a.replaced && r.ap_held.held && r.ap_held.arrived_ms == 100 && wl3_ms_busy(&r) && wl3_ms_open_in_fight(&r, 7001));
    CHECK(ap_guest(&r, 5, false).verdict == WL3_MS_AP_PEER_SETTLING && r.ap_held.held); /* waits while its copy is busy */
    o = ap_guest(&r, 5, true);
    CHECK(o.verdict == WL3_MS_AP_PEER_APPLY && o.was.w.ap == 3 && !o.was.waited && !r.ap_held.held && !wl3_ms_busy(&r));
    CHECK(ap_guest(&r, 5, true).verdict == WL3_MS_AP_PEER_NONE);

    /* a push older than the copy's count waits; the next push replaces it, and that one applies at the matching count */
    memset(&r, 0, sizeof(r));
    r.count = 7;
    ap_arrives(&r, 6, 4, 200);
    o = ap_guest(&r, 7, true);
    CHECK(o.verdict == WL3_MS_AP_PEER_COUNT && o.first_wait && r.ap_held.held);
    for (int i = 0; i < 100; ++i) CHECK(ap_guest(&r, 7, true).verdict == WL3_MS_AP_PEER_COUNT && r.ap_held.held); /* never dropped while newest */
    CHECK(!ap_guest(&r, 7, true).first_wait);
    (void)wl3_ms_expire(&r, 200 + 100u * WL3_MS_PENDING_MS);
    CHECK(!wl3_ms_ap_expire(&r, 200 + 100u * WL3_MS_PENDING_MS).armed && r.ap_held.held);
    w = ap_push(7, 2);
    a = wl3_ms_ap_on_arrival(&r, &w, 300);
    CHECK(a.replaced && a.was.count == 6 && a.was.ap == 4 && !a.rebased && r.ap_held.w.count == 7 && !r.ap_held.waited && r.ap_held.arrived_ms == 300);
    o = ap_guest(&r, 7, true);
    CHECK(o.verdict == WL3_MS_AP_PEER_APPLY && o.was.w.ap == 2 && !r.ap_held.held);

    /* never a stale value: a push the copy's count has passed is held, never applied */
    memset(&r, 0, sizeof(r));
    r.count = 3;
    ap_arrives(&r, 3, 6, 400);
    r.count = 4; /* an RPC counted here before the copy settled */
    CHECK(ap_guest(&r, 4, true).verdict == WL3_MS_AP_PEER_COUNT && ap_guest(&r, 4, false).verdict == WL3_MS_AP_PEER_COUNT);
    CHECK(r.ap_taken_count == 0);
    ap_arrives(&r, 4, 2, 410);
    CHECK(ap_guest(&r, 4, false).verdict == WL3_MS_AP_PEER_SETTLING && r.ap_taken_count == 0);
    CHECK(ap_guest(&r, 4, true).verdict == WL3_MS_AP_PEER_APPLY && r.ap_taken_count == 4);
    /* the count of the push the copy took is what an Auto End Turn awaits; outside the push's fight none is taken */
    r.count = 5;
    ap_arrives(&r, 5, 0, 420);
    f = ap_peer(5, true);
    f.zone_id = 7002;
    CHECK(wl3_ms_ap_guest_step(&r, &f).verdict == WL3_MS_AP_PEER_FIGHT && r.ap_taken_count == 4);
    CHECK(ap_guest(&r, 5, true).verdict == WL3_MS_AP_PEER_APPLY && r.ap_taken_count == 5 && ap_guest(&r, 5, true).verdict == WL3_MS_AP_PEER_NONE &&
          r.ap_taken_count == 5);

    /* a guest behind the push missed RPCs (one ordered channel): it takes the push's count, as a correction does */
    memset(&r, 0, sizeof(r));
    r.count = 3;
    w = ap_push(5, 1);
    a = wl3_ms_ap_on_arrival(&r, &w, 500);
    CHECK(a.rebased && a.count_before == 3 && r.count == 5 && ap_guest(&r, 5, true).verdict == WL3_MS_AP_PEER_APPLY);

    /* outside the push's fight it waits; the fight's end drops it */
    memset(&r, 0, sizeof(r));
    r.count = 2;
    ap_arrives(&r, 2, 4, 600);
    f = ap_peer(2, true);
    f.in_fight = false;
    CHECK(wl3_ms_ap_guest_step(&r, &f).verdict == WL3_MS_AP_PEER_FIGHT && r.ap_held.held);
    f = ap_peer(2, true);
    f.zone_id = 7002;
    CHECK(wl3_ms_ap_guest_step(&r, &f).verdict == WL3_MS_AP_PEER_FIGHT && r.ap_held.held);
    dropped = wl3_ms_ap_drop_held(&r);
    CHECK(dropped.held && dropped.w.count == 2 && dropped.w.ap == 4 && !r.ap_held.held && !wl3_ms_busy(&r));
    CHECK(!wl3_ms_ap_drop_held(&r).held);

    /* the apply: a push to 0 lowers through the removal (no redraw; Pc.RemoveActionPoints redraws and checks the turn's end) */
    w = ap_push(1, 0);
    plan = wl3_ms_plan_apply(&w, 0.0f, 3);
    CHECK(!plan.move && plan.ap_delta == -3 && !plan.redraw);
    w = ap_push(1, 5);
    plan = wl3_ms_plan_apply(&w, 0.0f, 0);
    CHECK(!plan.move && plan.ap_delta == 5 && plan.redraw);
    w = ap_push(1, 4);
    plan = wl3_ms_plan_apply(&w, 0.0f, 4);
    CHECK(!plan.move && plan.ap_delta == 0 && !plan.redraw);
}

/* One AI update's step of a late add's wait: nothing listed, another action listed, or the late action listed. */
static bool settled_frame(wl3_ms_record *r, uint32_t frame) {
    wl3_ms_late_add_facts f = {.frame = frame, .list_settled = true};
    return wl3_ms_late_add_step(r, &f);
}
static bool busy_frame(wl3_ms_record *r, uint32_t frame) {
    wl3_ms_late_add_facts f = {.frame = frame};
    return wl3_ms_late_add_step(r, &f);
}
static bool listed_frame(wl3_ms_record *r, uint32_t frame) {
    wl3_ms_late_add_facts f = {.frame = frame, .listed = true};
    return wl3_ms_late_add_step(r, &f);
}

/* A reload lists its action a frame after its RPC (TryStartReload), so the copy isn't settled for a push until it does. */
static void test_late_add(void) {
    wl3_ms_record r;
    wl3_ms_count_facts f;
    uint32_t at;
    memset(&r, 0, sizeof(r));
    CHECK(settled_frame(&r, 10) && !busy_frame(&r, 10) && !wl3_ms_busy(&r) && !wl3_ms_late_add_step(&r, NULL));
    wl3_ms_late_add_started(&r, 100);
    CHECK(r.late.on && wl3_ms_busy(&r));
    CHECK(!settled_frame(&r, 100) && r.late.quiet == 0); /* the RPC's own frame doesn't count */
    CHECK(!settled_frame(&r, 101) && r.late.quiet == 1);
    CHECK(!settled_frame(&r, 101) && r.late.quiet == 1); /* a second update in one frame counts once */
    CHECK(!listed_frame(&r, 102) && !r.late.on); /* the reload is listed: the list itself now waits */
    CHECK(!busy_frame(&r, 103) && settled_frame(&r, 104));

    /* a weapon that isn't ranged lists nothing: WL3_MS_LATE_FRAMES consecutive settled frames end the wait */
    wl3_ms_late_add_started(&r, 200);
    for (uint32_t i = 1; i < WL3_MS_LATE_FRAMES; ++i) CHECK(!settled_frame(&r, 200 + i) && r.late.on);
    CHECK(settled_frame(&r, 200 + WL3_MS_LATE_FRAMES) && !r.late.on && !wl3_ms_busy(&r));

    /* behind a walk: an unsettled frame starts the count again, so the frames after the walk's end are counted */
    wl3_ms_late_add_started(&r, 300);
    for (at = 301; at < 300 + WL3_MS_LATE_FRAMES; ++at) CHECK(!settled_frame(&r, at));
    CHECK(r.late.quiet == WL3_MS_LATE_FRAMES - 1 && !busy_frame(&r, at) && r.late.quiet == 0);
    for (uint32_t i = 1; i < WL3_MS_LATE_FRAMES; ++i) CHECK(!settled_frame(&r, at + i));
    CHECK(settled_frame(&r, at + WL3_MS_LATE_FRAMES));

    /* a second reload starts the wait again; other counted RPCs leave it on; a fight's start or end ends it on every peer */
    wl3_ms_late_add_started(&r, 400);
    for (at = 401; at < 400 + WL3_MS_LATE_FRAMES; ++at) CHECK(!settled_frame(&r, at));
    wl3_ms_late_add_started(&r, at - 1); /* in the last update's frame, one frame short of the first reload's bound */
    CHECK(r.late.quiet == 0);
    for (uint32_t i = 0; i + 1 < WL3_MS_LATE_FRAMES; ++i) CHECK(!settled_frame(&r, at + i));
    CHECK(r.late.on && r.late.quiet == WL3_MS_LATE_FRAMES - 1);
    memset(&f, 0, sizeof(f));
    f.now_ms = 1;
    (void)wl3_ms_on_counted(&r, WL3_MS_RPC_COMMAND, WL3_MS_CLASS_OTHER, &f);
    (void)wl3_ms_on_counted(&r, WL3_MS_RPC_AP, WL3_MS_CLASS_OTHER, &f);
    CHECK(r.late.on);
    (void)wl3_ms_on_counted(&r, WL3_MS_RPC_FIGHT, WL3_MS_CLASS_OTHER, &f);
    CHECK(!r.late.on && settled_frame(&r, at + WL3_MS_LATE_FRAMES));
    f.host = true;
    wl3_ms_late_add_started(&r, 500);
    (void)wl3_ms_on_counted(&r, WL3_MS_RPC_FIGHT, WL3_MS_CLASS_OTHER, &f);
    CHECK(!r.late.on);

    /* the frame counter wraps */
    wl3_ms_late_add_started(&r, UINT32_MAX);
    CHECK(!settled_frame(&r, 0) && r.late.quiet == 1);
}

static void test_stats(void) {
    wl3_ms_stats_book b;
    wl3_ms_stats flushed, *s;
    bool late;
    memset(&b, 0, sizeof(b));
    CHECK(wl3_ms_stats_for(&b, 0, 1, 10, &flushed, &late) == NULL);
    s = wl3_ms_stats_for(&b, 7001, 12, 100, &flushed, &late);
    CHECK(s && s->zone_id == 7001 && s->phase == 12 && !flushed.zone_id);
    ++s->sent;
    s = wl3_ms_stats_for(&b, 7002, 3, 200, &flushed, &late); /* another fight at once keeps its own counts */
    ++s->received;
    CHECK(!flushed.zone_id && wl3_ms_stats_for(&b, 7001, 12, 300, &flushed, &late)->sent == 1 && !flushed.zone_id && !late);
    s = wl3_ms_stats_for(&b, 7001, 13, 400, &flushed, &late); /* the fight's next phase */
    CHECK(flushed.zone_id == 7001 && flushed.phase == 12 && flushed.sent == 1 && s->sent == 0 && s->phase == 13);
    CHECK(wl3_ms_stats_for(&b, 7001, 12, 450, &flushed, &late) == s && late && !flushed.zone_id && s->phase == 13); /* a late event of phase 12 */
    CHECK(wl3_ms_stats_for(&b, 7002, 3, 500, &flushed, &late)->received == 1 && !flushed.zone_id);
    (void)wl3_ms_stats_for(&b, 7003, 1, 600, &flushed, &late);
    (void)wl3_ms_stats_for(&b, 7004, 1, 700, &flushed, &late);
    CHECK(!flushed.zone_id);
    (void)wl3_ms_stats_for(&b, 7005, 1, 800, &flushed, &late); /* full: the fight seen least recently goes */
    CHECK(flushed.zone_id == 7001 && flushed.phase == 13);
    s = wl3_ms_stats_for(&b, 7002, 3, 900, &flushed, &late);
    CHECK(!wl3_ms_stats_quiet(s, false, 900 + WL3_MS_PENDING_MS - 1) && !wl3_ms_stats_quiet(s, true, 900 + WL3_MS_PENDING_MS) &&
          wl3_ms_stats_quiet(s, false, 900 + WL3_MS_PENDING_MS));
    CHECK(!wl3_ms_stats_host_events(s));
    s->armed[WL3_MS_CLASS_TURN_END] = 1;
    CHECK(wl3_ms_stats_host_events(s));
    s->armed[WL3_MS_CLASS_TURN_END] = 0;
    {
        unsigned *one[] = {&s->superseded, &s->host_dropped, &s->send_failed, &s->other_ai, &s->late}; /* each host event alone */
        for (size_t i = 0; i < sizeof(one) / sizeof(one[0]); ++i) {
            *one[i] = 1;
            CHECK(wl3_ms_stats_host_events(s));
            *one[i] = 0;
        }
    }
    CHECK(!wl3_ms_stats_host_events(s));
    {
        unsigned *outcome[] = {&s->fired, &s->ap_only, &s->agreed, &s->apply_failed, &s->stale, &s->warped, &s->left, &s->timeout,
                               &s->switched_off, &s->replaced, &s->newer[0], &s->newer[WL3_MS_CAUSES - 1]};
        unsigned *not_outcome[] = {&s->received, &s->own_fired, &s->turn_end_fired, &s->rebased, &s->rebased_down, &s->left_off, &s->unsticky,
                                   &s->moved_again, &s->late};
        CHECK(wl3_ms_stats_outcomes(s, 0) == 0 && wl3_ms_stats_outcomes(s, 2) == 2);
        for (size_t i = 0; i < sizeof(outcome) / sizeof(outcome[0]); ++i) {
            *outcome[i] = 1;
            CHECK(wl3_ms_stats_outcomes(s, 0) == 1);
            *outcome[i] = 0;
        }
        for (size_t i = 0; i < sizeof(not_outcome) / sizeof(not_outcome[0]); ++i) {
            *not_outcome[i] = 1;
            CHECK(wl3_ms_stats_outcomes(s, 0) == 0); /* received itself, the parts of fired, the annotations and the later measures */
            *not_outcome[i] = 0;
        }
    }
    {
        unsigned *host_ap[] = {&s->ap_sent, &s->ap_dropped};
        unsigned *ap_outcome[] = {&s->ap_applied, &s->ap_agreed, &s->ap_failed, &s->ap_replaced, &s->ap_left, &s->ap_switched_off};
        for (size_t i = 0; i < sizeof(host_ap) / sizeof(host_ap[0]); ++i) {
            *host_ap[i] = 1;
            CHECK(wl3_ms_stats_host_events(s) && wl3_ms_stats_ap_outcomes(s, 0) == 0);
            *host_ap[i] = 0;
        }
        CHECK(wl3_ms_stats_ap_outcomes(s, 0) == 0 && wl3_ms_stats_ap_outcomes(s, 3) == 3);
        for (size_t i = 0; i < sizeof(ap_outcome) / sizeof(ap_outcome[0]); ++i) {
            *ap_outcome[i] = 1;
            CHECK(wl3_ms_stats_ap_outcomes(s, 0) == 1 && wl3_ms_stats_outcomes(s, 0) == 0 && !wl3_ms_stats_host_events(s)); /* a push is no correction */
            *ap_outcome[i] = 0;
        }
        s->ap_received = 1;
        CHECK(wl3_ms_stats_ap_outcomes(s, 0) == 0 && wl3_ms_stats_outcomes(s, 0) == 0);
        s->ap_received = 0;
    }
}

/* The turn-end window's edges: another AI, a downed copy, the re-arms, and a guest's fight end. */
static void test_window_edges(void) {
    wl3_ms_record r;
    wl3_ms_path_facts pf = path_facts(0x1000, 300);
    wl3_ms_count_facts f;
    wl3_ms_pending was;
    wl3_ms_arm a;
    wl3_ms_peer_outcome o;
    wl3_ms_wire w;
    memset(&r, 0, sizeof(r));
    (void)count_rpc(&r, WL3_MS_RPC_COMMAND, WL3_MS_CLASS_MOVE, true, 0x1000, 100);
    CHECK(r.walked_in_phase.set);
    pf.other_ai = true;
    CHECK(wl3_ms_on_path_end(&r, &pf).verdict == WL3_MS_PATH_OTHER_AI && !r.walked_in_phase.set); /* its turn's end arms nothing */
    CHECK(!count_rpc(&r, WL3_MS_RPC_TURN_END, WL3_MS_CLASS_OTHER, true, 0x1000, 310).armed);
    /* a window armed before the other AI was seen is closed with its correction */
    memset(&r, 0, sizeof(r));
    (void)count_rpc(&r, WL3_MS_RPC_COMMAND, WL3_MS_CLASS_MOVE, true, 0x1000, 100);
    a = count_rpc(&r, WL3_MS_RPC_TURN_END, WL3_MS_CLASS_OTHER, true, 0x1000, 110);
    CHECK(a.armed && !a.rearm && !r.pending.rearm);
    a = count_rpc(&r, WL3_MS_RPC_AP, WL3_MS_CLASS_OTHER, true, 0x1000, 120);
    CHECK(!a.armed); /* taken in by the armed one */
    r.pending.armed = false;
    a = count_rpc(&r, WL3_MS_RPC_AP, WL3_MS_CLASS_OTHER, true, 0x1000, 130);
    CHECK(a.armed && a.rearm && r.pending.rearm);
    was = wl3_ms_on_other_ai(&r);
    CHECK(was.armed && was.position_only && !r.pending.armed && !r.after_turn_end.set && !r.walked_in_phase.set);
    CHECK(!count_rpc(&r, WL3_MS_RPC_AP, WL3_MS_CLASS_OTHER, true, 0x1000, 140).armed && !wl3_ms_on_other_ai(&r).armed);
    /* a downed copy gets no window arm */
    memset(&r, 0, sizeof(r));
    (void)count_rpc(&r, WL3_MS_RPC_COMMAND, WL3_MS_CLASS_MOVE, true, 0x1000, 100);
    memset(&f, 0, sizeof(f));
    f.host = true;
    f.zone = 0x1000;
    f.now_ms = 200;
    CHECK(!wl3_ms_on_counted(&r, WL3_MS_RPC_TURN_END, WL3_MS_CLASS_OTHER, &f).armed && r.after_turn_end.set);
    f.standing = true;
    CHECK(wl3_ms_on_counted(&r, WL3_MS_RPC_STATE, WL3_MS_CLASS_OTHER, &f).armed); /* a revive */
    /* a guest's fight end drops the held correction as having left combat, with its measurement */
    memset(&r, 0, sizeof(r));
    CHECK(wl3_ms_on_fight_end(&r, 100).verdict == WL3_MS_PEER_WAIT && !r.measure.armed);
    r.count = 3;
    w = wire_at(3, WL3_MS_KIND_CORRECTION, 5);
    (void)wl3_ms_on_arrival(&r, &w, 100);
    o = wl3_ms_on_fight_end(&r, 400);
    CHECK(o.verdict == WL3_MS_PEER_LEFT && o.was.w.count == 3 && !r.held.held && r.measure.armed && r.measure.why == WL3_MS_PEER_LEFT &&
          r.measure.zone_id == 7001 && r.measure.since_ms == 400);
    /* a fight stays open while a correction of it is held or armed; the host's is dropped at its copy's end */
    CHECK(!wl3_ms_open_in_fight(&r, 7001));
    r.held.held = true;
    CHECK(wl3_ms_open_in_fight(&r, 7001) && !wl3_ms_open_in_fight(&r, 7002) && !wl3_ms_open_in_fight(&r, 0) && !wl3_ms_open_in_fight(NULL, 7001));
    r.held.held = false;
    r.pending.armed = true;
    r.pending.zone_id = 7001;
    CHECK(wl3_ms_open_in_fight(&r, 7001) && !wl3_ms_open_in_fight(&r, 7002));
    was = wl3_ms_disarm(&r);
    CHECK(was.armed && was.zone_id == 7001 && !r.pending.armed && !wl3_ms_open_in_fight(&r, 7001) && !wl3_ms_disarm(&r).armed);
}

/* The command RPCs whose bodies queue an AIAction_Attack, through AIBehaviour_Base.CommandAbilityAttack (the weapon,
 * ability, item and melee-walk commands) or CommandAbilityAreaAttack (the area and spawn commands). */
static const char *const attack_rpcs[] = {"RpcCommandAttack",
                                          "RpcCommandAreaAttack",
                                          "RpcCommandMoveAndMeleeAttack",
                                          "RpcCommandAbilityAttack",
                                          "RpcCommandAbilityAttackFromInventory",
                                          "RpcCommandAbilityAreaAttack",
                                          "RpcCommandAbilityAreaAttackWithThrow",
                                          "RpcCommandAbilityMoveAndMeleeAttack",
                                          "RpcCommandAbilityAreaSpawn"};
static void test_table(void) {
    size_t network_ai = 0, mob = 0, party = 0, path_bearing = 0, echo = 0, attacks = 0, later = 0;
    bool echo_after = true;
    for (size_t i = 0; i < wl3_ms_counted_count; ++i) {
        const wl3_ms_counted_rpc *r = &wl3_ms_counted[i];
        if (!strcmp(r->klass, "NetworkAI")) {
            ++network_ai;
            CHECK(r->kind == WL3_MS_RPC_COMMAND && r->subject == WL3_MS_ON_NETWORK_AI && !r->net_echo);
        } else if (!strcmp(r->klass, "Mob")) {
            ++mob;
            CHECK(r->kind != WL3_MS_RPC_COMMAND && r->kind != WL3_MS_RPC_MOVE && r->starts == WL3_MS_CLASS_OTHER && r->subject == WL3_MS_ON_MOB && !r->net_echo);
        } else {
            ++party;
            CHECK(!strcmp(r->klass, "LocalPlayerPartyInput") && r->subject == WL3_MS_ON_ARGUMENT && r->starts == WL3_MS_CLASS_OTHER);
        }
        if (r->net_echo) ++echo;
        else if (echo) echo_after = false;
        if (r->starts != WL3_MS_CLASS_OTHER) ++path_bearing;
        if (r->lists == WL3_MS_LISTS_ATTACK) {
            bool named = false;
            for (size_t j = 0; j < sizeof(attack_rpcs) / sizeof(attack_rpcs[0]); ++j) named = named || !strcmp(attack_rpcs[j], r->rpc);
            CHECK(named && r->subject == WL3_MS_ON_NETWORK_AI);
            ++attacks;
        }
        if (r->lists == WL3_MS_LISTS_LATER) {
            CHECK(!strcmp(r->rpc, "RpcCommandReload")); /* AIBehaviour_Base.CommandReload starts TryStartReload */
            ++later;
        }
        for (size_t j = 0; j < i; ++j) CHECK(wl3_ms_counted[j].rva != r->rva && (strcmp(wl3_ms_counted[j].rpc, r->rpc) || strcmp(wl3_ms_counted[j].klass, r->klass)));
        for (size_t j = 0; j < sizeof(uncounted) / sizeof(uncounted[0]); ++j) CHECK(strcmp(uncounted[j].rpc, r->rpc) || strcmp(uncounted[j].klass, r->klass));
    }
    CHECK(network_ai == 32 && mob == 11 && party == 3 && echo == 2 && echo_after); /* the hooks mirror the rows before net_echo's */
    CHECK(path_bearing == 7); /* Path, FreeAvoidancePath, PathCar, PathCarWithPushes, two melee walks, Interact */
    CHECK(attacks == sizeof(attack_rpcs) / sizeof(attack_rpcs[0]) && later == 1);
    for (size_t i = 0; i < wl3_ms_counted_count; ++i) {
        const wl3_ms_counted_rpc *r = &wl3_ms_counted[i];
        if (!strcmp(r->rpc, "RpcMove")) CHECK(r->kind == WL3_MS_RPC_MOVE && r->skip == 1 && r->net_echo); /* (bool fromServer, GameObject mobObj, ...) */
        if (!strcmp(r->rpc, "RpcClearAI")) CHECK(r->kind == WL3_MS_RPC_COMMAND && r->skip == 0 && r->net_echo);
        if (!strcmp(r->rpc, "RpcStop")) CHECK(r->kind == WL3_MS_RPC_COMMAND && r->skip == 0 && !r->net_echo);
        if (!strcmp(r->rpc, "RpcEndCombatTurn")) CHECK(r->kind == WL3_MS_RPC_TURN_END);
        if (!strcmp(r->rpc, "RpcStartCombatTurn")) CHECK(r->kind == WL3_MS_RPC_TURN_START);
        if (!strcmp(r->rpc, "RpcCommandPath") || !strcmp(r->rpc, "RpcCommandFreeAvoidancePath")) CHECK(r->starts == WL3_MS_CLASS_MOVE);
        if (!strcmp(r->rpc, "RpcCommandPathCar") || !strcmp(r->rpc, "RpcCommandPathCarWithPushes")) CHECK(r->starts == WL3_MS_CLASS_CAR);
        if (strstr(r->rpc, "MoveAndMeleeAttack")) CHECK(r->starts == WL3_MS_CLASS_MELEE);
        if (!strcmp(r->rpc, "RpcCommandInteract")) CHECK(r->starts == WL3_MS_CLASS_INTERACT);
    }
    for (size_t i = 0; i < sizeof(uncounted) / sizeof(uncounted[0]); ++i)
        for (size_t j = 0; j < i; ++j) CHECK(strcmp(uncounted[j].rpc, uncounted[i].rpc) || strcmp(uncounted[j].klass, uncounted[i].klass));
    CHECK(!strcmp(wl3_ms_class_name(WL3_MS_CLASS_CAR), "kodiak") && !strcmp(wl3_ms_class_name(WL3_MS_CLASS_TURN_END), "turn end"));
}

int main(int argc, char **argv) {
    if (argc > 1 && !strcmp(argv[1], "--sites")) return print_sites();
    test_wire();
    test_packed();
    test_host_rule();
    test_host_machine();
    test_peer_rules();
    test_guest_machine();
    test_apply_and_stick();
    test_expiry();
    test_ap_wire();
    test_late_add();
    test_ap_host();
    test_ap_guest();
    test_stats();
    test_window_edges();
    test_table();
    if (failures) {
        printf("FAIL combat_move_sync: %d of %d checks\n", failures, checks);
        return 1;
    }
    printf("PASS combat_move_sync wire and packed reader, host send rule and arms (a path's end, a turn's end), guest arrival (rebase up and "
           "down), hold, drop measurement, apply plan, stick check, scripted warp, bounds, the AP push (arm, send, drops, newest wins, count "
           "wait, rebase, fight end, 0 AP), per-fight counts, counted RPC table (%d checks)\n",
           checks);
    return 0;
}
