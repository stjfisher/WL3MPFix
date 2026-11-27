/* free_attack_swap: Draw!'s free attack ends at a weapon switch's arrival on every peer, not after that copy's holster
 * animation (free_attack_swap_logic.h; docs/COMBAT.md, "Shared player turns"). Every player count, every peer
 * (flags 0); the swap itself and its animation are the base game's.
 *
 * Site: Equipment.OnClientSwapPrimaryAndSecondaryWeapons's entry. After it returns, an accepted swap's Pc has
 * Pc.nextAttackFree cleared, as Pc.ClearFreeAttack does. */
#include "../core/framework.h"
#include "../core/il2cpp.h"
#include "combat_move_sync_api.h"
#include "combat_turnlog_logic.h"
#include "free_attack_swap_logic.h"
#include "ui_api.h"
#include <stdbool.h>
#include <stdint.h>

#define F(t, p, o) (*(t *)((unsigned char *)(p) + (o)))
#define EQUIPMENT_MOB 0x80u
#define MOB_IN_COMBAT 0x84u
#define MOB_AP 0x110u
#define PC_FREE_ATTACK 0x454u

typedef bool (*swap_fn)(void *equipment, const MethodInfo *m);

static wl3_feature free_attack_swap;
static swap_fn swap_original;
static Il2CppClass *pc_class;
static Il2CppClass *(*class_of)(Il2CppObject *);
static bool (*assignable)(Il2CppClass *, Il2CppClass *);
static const MethodInfo *netid_m;
static wl3_turnlog_rate rate;

static uint32_t net_of(void *behaviour) {
    void *boxed = NULL, *value;
    if (!wl3_ui_invoke_checked(netid_m, behaviour, NULL, &boxed) || !boxed) return 0u;
    value = wl3_ui_unbox(boxed);
    return value ? *(uint32_t *)value : 0u;
}
static bool line(void) {
    unsigned dropped = 0;
    wl3_turnlog_verdict verdict = wl3_turnlog_rate_take(&rate, GetTickCount64(), &dropped);
    if (verdict == WL3_TURNLOG_DROP) return false;
    if (dropped) wl3_log("free_attack_swap: %u lines were dropped by the rate limit", dropped);
    if (verdict == WL3_TURNLOG_WRITE_LAST) wl3_log("free_attack_swap: the lines reach their limit after this one");
    return true;
}
static bool swap_detour(void *equipment, const MethodInfo *m) {
    void *mob = equipment && wl3_feature_active(&free_attack_swap) ? F(void *, equipment, EQUIPMENT_MOB) : NULL;
    bool pc = mob && assignable(pc_class, class_of((Il2CppObject *)mob)), at_arrival = pc && F(bool, mob, PC_FREE_ATTACK), accepted;
    wl3_fas_verdict v;
    accepted = swap_original(equipment, m);
    if (!mob) return accepted;
    v = wl3_fas_after_swap(pc, accepted, pc && F(bool, mob, PC_FREE_ATTACK));
    if (v == WL3_FAS_CLEAR) F(bool, mob, PC_FREE_ATTACK) = false;
    if (pc && F(bool, mob, MOB_IN_COMBAT) && line()) {
        uint32_t net = net_of(mob);
        wl3_ms_info info;
        wl3_log("free_attack_swap: net=%u rpc count %u weapon switch arrived (%s): nextAttackFree %d -> %d, AP %d", net,
                wl3_move_sync_query(net, &info) ? info.count : 0u, wl3_fas_verdict_name(v), at_arrival, F(bool, mob, PC_FREE_ATTACK),
                F(int, mob, MOB_AP));
    }
    return accepted;
}

static int post(void) {
    pc_class = wl3_class("", "Pc");
    class_of = (Il2CppClass * (*)(Il2CppObject *)) wl3_il2cpp_export("il2cpp_object_get_class");
    assignable = (bool (*)(Il2CppClass *, Il2CppClass *))wl3_il2cpp_export("il2cpp_class_is_assignable_from");
    netid_m = wl3_method(wl3_class("UnityEngine.Networking", "NetworkBehaviour"), "get_netId", 0);
    if (!pc_class || !class_of || !assignable || !netid_m) {
        wl3_log("free_attack_swap post_init FAIL: binding (Pc=%p exports=%d get_netId=%p); the base game's clear after the holster kept",
                (void *)pc_class, class_of && assignable, (void *)netid_m);
        return 0;
    }
    wl3_log("free_attack_swap ready: a weapon switch ends Draw!'s free attack when it arrives, on every peer");
    return 1;
}

/* RVA 0xCCE200, Equipment.OnClientSwapPrimaryAndSecondaryWeapons: mov [rsp+18h],rbx; push rsi; sub rsp,20h (10 stolen) /
 * cmp byte [rip+..],0. */
static const unsigned char swap_bytes[] = {0x48, 0x89, 0x5c, 0x24, 0x18, 0x56, 0x48, 0x83, 0xec, 0x20, 0x80, 0x3d, 0xd4, 0x40, 0xf1, 0x02, 0x00};
static const wl3_hook hooks[] = {
    {{"free_attack_swap.Equipment.OnClientSwapPrimaryAndSecondaryWeapons", 0xCCE200, swap_bytes, NULL, sizeof(swap_bytes), NULL, 0}, 10,
     (void *)swap_detour, &swap_original},
};
static const wl3_offset_check offsets[] = {
    {"", "Equipment", "mob", EQUIPMENT_MOB},
    {"", "Mob", "inCombat", MOB_IN_COMBAT},
    {"", "Mob", "actionPoints", MOB_AP},
    {"", "Pc", "nextAttackFree", PC_FREE_ATTACK},
};
static const char *const deps[] = {"ui_api"};
static wl3_feature free_attack_swap = {"free_attack_swap", 0, NULL, 0, hooks, WL3_COUNT(hooks), offsets, WL3_COUNT(offsets), post, deps,
                                       WL3_COUNT(deps), 0, 0};
WL3_REGISTER(free_attack_swap);
