/* combat_ooc_ap_fix: a character already in a fight who attacks an NPC outside it no longer pays that attack's AP a
 * second time at its next turn start (docs/COMBAT.md, "An attack on an NPC outside the fight"). A base-game bug, so
 * flags 0: every player count, single player included. Host only by construction: both callers of the hooked method
 * are on Npc.TakeDamage_Server's server path. No wire change.
 *
 * Base game: Npc.StoreAPSpentOutOfCombat (VA 0x180951D50) sets the attacking PC's Mob.apSpentOutOfCombat to the
 * attack's cost (the weapon's attack AP; an ability's apCost, plus the weapon's attack AP when its apAdjustment is 1;
 * or the whole turn-start AP for an ability that ends the turn), and Mob.StartCombatTurn_Server subtracts it from that
 * PC's next turn start, then clears it. Npc.TakeDamage_Server calls the store where the hit NPC's fight takes in an
 * attacker that isn't in a fight (its Mob.get_isInCombat test), and where an NPC outside any fight turns its group
 * hostile, with no test of the attacker; CombatManager.StartCombat_Server then adds that group to the fight of an
 * attacker that is in one (the same test). That attacker paid the attack from its turn's AP, so the store charged it
 * twice.
 *
 * The original runs so the line names the AP the game itself would have stored, and a store that raises still raises.
 * Rejected: skipping the original and working the cost out here, which would copy the game's cost rule. */
#include "../core/framework.h"
#include "../core/il2cpp.h"
#include "combat_ooc_ap_fix_logic.h"
#include "combat_turnlog_logic.h"
#include "ui_api.h"
#include <intrin.h>
#include <stdbool.h>
#include <stdint.h>

#pragma intrinsic(_ReturnAddress)

#define F(t, p, o) (*(t *)((unsigned char *)(p) + (o)))
#define MOB_AP_SPENT_OUT_OF_COMBAT 0x11Cu
#define MOB_FACTION 0x164u
#define STORE_RVA 0x951D50u
#define IN_COMBAT_RVA 0x836F30u
#define NAME_BYTES 96u

typedef void (*store_fn)(void *npc, void *attacker, void *result, const MethodInfo *m);
typedef bool (*in_combat_fn)(void *mob, const MethodInfo *m);

static wl3_feature combat_ooc_ap_fix;
static store_fn store_original;
static in_combat_fn in_combat;
static const MethodInfo *netid_m;
static wl3_turnlog_rate rate;
static unsigned skips;
static uint64_t tick_ms(void) { return GetTickCount64(); }
static uint64_t (*clock_ms)(void) = tick_ms;

static uint32_t net_of(void *object) {
    void *boxed = NULL, *value;
    if (!object || !netid_m || !wl3_ui_invoke_quiet(netid_m, object, NULL, &boxed)) return 0u;
    value = wl3_ui_unbox(boxed);
    return value ? *(uint32_t *)value : 0u;
}
static void report(void *npc, void *attacker, int would_store, int kept, uint32_t caller_rva) {
    char name[NAME_BYTES], text[640];
    void *boxed = NULL;
    const MethodInfo *name_m;
    wl3_ooc_line l = {0};
    wl3_turnlog_verdict verdict;
    unsigned dropped = 0;
    ++skips;
    verdict = wl3_turnlog_rate_take(&rate, clock_ms(), &dropped);
    if (verdict == WL3_TURNLOG_DROP) return;
    if (dropped) wl3_log("combat_ooc_ap_fix: %u lines were dropped by the rate limit", dropped);
    name[0] = 0;
    name_m = wl3_ui_method(attacker, "get_DisplayName", 0);
    if (name_m && wl3_ui_invoke_quiet(name_m, attacker, NULL, &boxed)) wl3_ui_utf8(boxed, name, sizeof(name));
    l.name = name;
    l.net = net_of(attacker);
    l.faction = F(int, attacker, MOB_FACTION);
    l.npc_net = net_of(npc);
    l.would_store = would_store;
    l.kept = kept;
    l.caller_rva = caller_rva;
    l.count = skips;
    l.last = verdict == WL3_TURNLOG_WRITE_LAST;
    (void)wl3_ooc_format(text, sizeof(text), &l);
    wl3_log("combat_ooc_ap_fix: %s", text);
}

static void store_detour(void *npc, void *attacker, void *result, const MethodInfo *m) {
    uint32_t caller = wl3_rva_of(_ReturnAddress());
    int kept, would_store;
    if (!wl3_feature_active(&combat_ooc_ap_fix) || !attacker || !in_combat(attacker, NULL)) {
        store_original(npc, attacker, result, m);
        return;
    }
    kept = F(int, attacker, MOB_AP_SPENT_OUT_OF_COMBAT);
    store_original(npc, attacker, result, m);
    would_store = F(int, attacker, MOB_AP_SPENT_OUT_OF_COMBAT);
    F(int, attacker, MOB_AP_SPENT_OUT_OF_COMBAT) = kept;
    report(npc, attacker, would_store, kept, caller);
}

/* hookgen.py 'Npc$$StoreAPSpentOutOfCombat' --min 5 --expect 23: mov [rsp+10h],rbx; push rdi; sub rsp,30h;
 * cmp byte [rip+...],0; mov rdi,r8; mov rbx,rdx */
static const unsigned char store_entry[] = {0x48, 0x89, 0x5c, 0x24, 0x10, 0x57, 0x48, 0x83, 0xec, 0x30, 0x80, 0x3d,
                                            0x22, 0x5e, 0x23, 0x03, 0x00, 0x49, 0x8b, 0xf8, 0x48, 0x8b, 0xda};
static const wl3_hook hooks[] = {
    {{"combat_ooc_ap_fix.store", STORE_RVA, store_entry, NULL, sizeof(store_entry), NULL, 0}, 5, (void *)store_detour, &store_original},
};
static const wl3_offset_check offsets[] = {
    {"", "Mob", "apSpentOutOfCombat", MOB_AP_SPENT_OUT_OF_COMBAT},
    {"", "Mob", "faction", MOB_FACTION},
};

static int post(void) {
    if (!wl3_ui_method_rva(wl3_class("", "Npc"), "StoreAPSpentOutOfCombat", STORE_RVA) ||
        !wl3_ui_method_rva(wl3_class("", "Mob"), "get_isInCombat", IN_COMBAT_RVA)) {
        wl3_log("combat_ooc_ap_fix post_init FAIL: Npc.StoreAPSpentOutOfCombat or Mob.get_isInCombat isn't at its RVA");
        return 0;
    }
    in_combat = (in_combat_fn)wl3_rva(IN_COMBAT_RVA);
    netid_m = wl3_method(wl3_class("UnityEngine.Networking", "NetworkBehaviour"), "get_netId", 0);
    if (!netid_m) wl3_log("combat_ooc_ap_fix: NetworkBehaviour.get_netId didn't bind, so its lines read net=0");
    wl3_log("combat_ooc_ap_fix ready: a character already in a fight who hits an NPC outside it keeps its out-of-combat AP "
            "field, so its next turn start doesn't charge that attack again (only the host stores the field, so only the host "
            "writes skip lines: one per skip through the shared rate limit, each with the running skip count)");
    return 1;
}
static const char *const deps[] = {"ui_api"};
static wl3_feature combat_ooc_ap_fix = {"combat_ooc_ap_fix", 0, NULL, 0, hooks, WL3_COUNT(hooks), offsets, WL3_COUNT(offsets), post, deps,
                                        WL3_COUNT(deps), 0, 0};
WL3_REGISTER(combat_ooc_ap_fix);
