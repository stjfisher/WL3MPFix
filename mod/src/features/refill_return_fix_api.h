#pragma once
#include "../core/il2cpp.h"
#include <stdbool.h>
#include <stdint.h>

typedef void (*wl3_rrf_rpc_fire_bullet_fn)(void *mob, void *result, bool from_inventory, int32_t item_slot, void *position,
                                           void *rotation, bool arc, bool damage, const MethodInfo *m);
typedef void (*wl3_rrf_play_impact_effects_fn)(void *ability, void *attack_result, const MethodInfo *m);
typedef void (*wl3_rrf_on_item_used_fn)(void *item, const MethodInfo *m);
typedef bool (*wl3_rrf_on_client_unequip_fn)(void *equipment, int32_t slot, bool refresh, void *being_equipped, const MethodInfo *m);
/* The host's ability command of a consumable usable in a usable slot (NetworkAI.RpcCommandAbilityAttack, one of its
 * three area routes or its move-and-melee route), once its body has run on this peer: the ability's ItemAbilitySource
 * item with the slot and count it had before the command, whether the ability's template is an AbilityTemplateRanged,
 * and the AIAction_Attack this peer queued for it (NULL when AIBehaviour_Base.CommandAbilityAttack dropped it, the mob
 * still attacking here). Valid for the call only. */
typedef struct {
    void *mob, *item, *action;
    int slot, count;
    bool ranged;
} wl3_rrf_command;
typedef void (*wl3_rrf_ability_commanded_fn)(const wl3_rrf_command *command);
typedef struct {
    wl3_rrf_rpc_fire_bullet_fn rpc_fire_bullet;
    wl3_rrf_play_impact_effects_fn play_impact_effects;
    wl3_rrf_on_item_used_fn on_item_used;
    wl3_rrf_on_client_unequip_fn on_client_unequip;
} wl3_rrf_layer;

/* Registers the one client layer around the fix at its sites and returns the layer to call in place of the game's
 * methods. The client runs first: a use-complete it holds never reaches the fix's skip, and the counts it reads at an
 * unequip come before the fix spends the item. commanded is told of each such command once its body has run, after the
 * fix's own mark if it makes one. NULL when another layer is registered. */
const wl3_rrf_layer *wl3_rrf_wrap(const wl3_rrf_layer *outer, wl3_rrf_ability_commanded_fn commanded);
/* The return RVA of the call that entered the innermost running Equipment.OnClientUnequip hook; a layer's own return
 * address is the hook's. */
uint32_t wl3_rrf_unequip_return_rva(void);
/* Runs ItemInstance_Usable.OnItemUsed on item through the hook with result as the impact's AttackResult, as the
 * use-complete of result's use would. 0 when it didn't run. */
int wl3_rrf_run_use(void *item, void *result);
/* An AIAction_Attack builds its attackResults at its Init on this peer, and Mob.ExecuteAttack presents
 * attackResults[currentAttack] as the impact's AttackResult. */
bool wl3_rrf_result_of(const void *action, const void *result);
/* Called on every peer, the host's own client included, at the entry of Mob.RpcFireBullet's body, before the layers and
 * the bullet, while the fix is active, with the shooting mob. One observer: a second is refused (0); the same one again or
 * NULL is taken. Main thread. */
typedef void (*wl3_rrf_fire_observer)(void *mob);
int wl3_rrf_set_fire_observer(wl3_rrf_fire_observer observer);
/* Local tests with DebugHooks only, else -1: 1 turns the fix off on this peer (no mark, spend or skip; its marks are
 * dropped as it turns off), 0 on again, -1 reads. Returns the state. */
int wl3_rrf_debug_bypass(int bypass);
