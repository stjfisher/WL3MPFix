/* combat_refill: a used-up consumable's refill lands in its slot when the turn check would refuse it.
 *
 * Equipment.OnClientEquip(ItemInstance_Equipment, EquipmentSlot, bool, bool) empties the slot and then asks
 * Equipment.CanEquip(item, overrideUseablesInCombat); a refusal returns before the item is placed, and
 * Equipment.RpcAddItem, every peer's apply of the refill, ignores the result. That call comes here. */
#include "../core/il2cpp.h"
#include "../game/players.h"
#include "combat_refill_logic.h"
#include "mod_options_api.h"
#include "ui_api.h"
#include <stdbool.h>

#define F(t, p, o) (*(t *)((unsigned char *)(p) + (o)))
#define EQUIPMENT_MOB 0x80u
#define MOB_ZONE 0x88u
#define MOB_FACTION 0x164u
#define ZONE_CURRENT 0xB4u
#define ZONE_ROUND 0xD4u
#define CAN_EQUIP_RVA 0xCC2D10u
#define NAME_BYTES 96u

typedef int (*can_equip_fn)(void *equipment, void *item, bool override_usables, const MethodInfo *m);
static wl3_feature combat_refill;
static unsigned landed, refused, lines;

static const char *name_of(void *object, const char *getter, char out[NAME_BYTES]) {
    wl3_ui_utf8(object ? wl3_ui_call(object, getter, 0, NULL) : NULL, out, NAME_BYTES);
    return out[0] ? out : "?";
}
static void report(void *equipment, void *item, wl3_rfl_verdict verdict) {
    char who[NAME_BYTES], what[NAME_BYTES];
    void *mob = F(void *, equipment, EQUIPMENT_MOB), *zone = mob ? F(void *, mob, MOB_ZONE) : NULL;
    wl3_log_cap_verdict line = wl3_rfl_log_admit(lines);
    const char *last;
    if (line == WL3_LOG_CAP_DROP) return;
    ++lines;
    last = line == WL3_LOG_CAP_WRITE_LAST ? "; later refills aren't logged" : "";
    switch (verdict) {
    case WL3_RFL_LANDS:
        wl3_log("combat_refill: %s (faction %d) keeps the refill of %s, which the turn check refused here (current faction %d, round "
                "%d, this peer's faction %d) (%u so far)%s",
                name_of(mob, "get_DisplayName", who), mob ? F(int, mob, MOB_FACTION) : -1, name_of(item, "get_TemplateName", what),
                zone ? F(int, zone, ZONE_CURRENT) : -1, zone ? F(int, zone, ZONE_ROUND) : -1, wl3_local_faction(), landed, last);
        return;
    case WL3_RFL_STANDS:
        wl3_log("combat_refill: %s (faction %d) loses the refill of %s to the turn check, as in the base game: a connected peer "
                "isn't on this mod's options wire (%u so far)%s",
                name_of(mob, "get_DisplayName", who), mob ? F(int, mob, MOB_FACTION) : -1, name_of(item, "get_TemplateName", what),
                refused, last);
        return;
    }
}

static int refill_can_equip(void *equipment, void *item, bool override_usables, const MethodInfo *m) {
    int reason = ((can_equip_fn)wl3_rva(CAN_EQUIP_RVA))(equipment, item, override_usables, m);
    wl3_rfl_verdict verdict;
    if (!wl3_feature_active(&combat_refill) || !wl3_rfl_refused_refill(reason, override_usables)) return reason;
    verdict = wl3_rfl_decide(wl3_mo_peer_capable() != 0);
    switch (verdict) {
    case WL3_RFL_LANDS: ++landed; break;
    case WL3_RFL_STANDS: ++refused; break;
    }
    report(equipment, item, verdict);
    return wl3_rfl_answer(verdict, reason);
}

static int post(void) {
    const MethodInfo *can_equip = wl3_ui_method_rva(wl3_class("", "Equipment"), "CanEquip", CAN_EQUIP_RVA);
    /* refill_can_equip calls the fixed CAN_EQUIP_RVA, which a window the scan finds on another build would still reach:
     * this check is what keeps such a build from calling something else there. */
    if (!can_equip) {
        wl3_log("combat_refill post_init FAIL: Equipment.CanEquip(ItemInstance_Equipment, bool) not at RVA 0x%X; a refill keeps the "
                "base game's turn check",
                CAN_EQUIP_RVA);
        return 0;
    }
    wl3_log("combat_refill ready: a used-up consumable's refill lands in its slot when the turn check would refuse it, while "
            "every connected peer is on this mod's options wire");
    return 1;
}

/* OnClientEquip, VA 0x180CCC8A8..0x180CCC8C5: movzx r8d,byte [rsp+80h] (its overrideUseablesInCombat); xor r9d,r9d (no
 * MethodInfo); mov rdx,rdi (the item); mov rcx,rbx (this); call Equipment.CanEquip; test eax,eax; je to the placement
 * (VA 0x180CCC8DE); xor al,al (the refusal). */
static const unsigned char can_equip_expected[] = {0x44, 0x0f, 0xb6, 0x84, 0x24, 0x80, 0x00, 0x00, 0x00, 0x45, 0x33, 0xc9, 0x48, 0x8b, 0xd7,
                                                   0x48, 0x8b, 0xcb, 0xe8, 0x51, 0x64, 0xff, 0xff, 0x85, 0xc0, 0x74, 0x1b, 0x32, 0xc0};
static const wl3_fixup can_equip_fixups[] = {{19, 23, WL3_REL32}};
static const wl3_patch patches[] = {
    {{"combat_refill.can_equip_call", 0xCCC8A8u, can_equip_expected, NULL, sizeof(can_equip_expected), can_equip_fixups,
      WL3_COUNT(can_equip_fixups)},
     18, 5, WL3_CALL, NULL, 0, (void *)refill_can_equip},
};
static const wl3_offset_check offsets[] = {
    {"", "Equipment", "mob", EQUIPMENT_MOB}, {"", "Mob", "combatZone", MOB_ZONE},           {"", "Mob", "faction", MOB_FACTION},
    {"", "CombatZone", "currentFaction", ZONE_CURRENT}, {"", "CombatZone", "round", ZONE_ROUND},
};
static const char *const deps[] = {"ui_api", "mod_options"};
static wl3_feature combat_refill = {"combat_refill", 0, patches, WL3_COUNT(patches), NULL, 0, offsets, WL3_COUNT(offsets), post, deps,
                                    WL3_COUNT(deps), 0, 0};
WL3_REGISTER(combat_refill);
