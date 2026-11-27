#pragma once
#include <stdbool.h>
#include <stdint.h>

/* A fire of a consumable usable item on this peer (Mob.RpcFireBullet), before the bullet is made; the pointers and texts
 * are valid for the call only. item is the item the bullet's use-complete will reach, in a slot when slot isn't -1. */
typedef struct {
    void *mob, *item, *result;
    uint32_t net;
    bool pc;
    int slot, count;
    const char *uid, *name;
} wl3_csl_fire;

/* A host's ability command of a consumable usable in a usable slot, once its body has run on this peer
 * (refill_return_fix's command sites); the pointers and texts are valid for the call only. action is the AIAction_Attack
 * this peer queued for it, NULL when it dropped the command; ranged: the ability's use-complete comes from a bullet,
 * which is a fire. */
typedef struct {
    void *mob, *item, *action;
    uint32_t net;
    bool pc, ranged;
    int slot, count;
    const char *uid, *name;
} wl3_csl_command;

typedef enum { WL3_CSL_RUN_IT, WL3_CSL_HOLD_IT } wl3_csl_verdict;

/* One observer, main thread, told of every consumable fire, usable-slot command, use-complete and usable-slot unequip,
 * whether or not a line is written for it. used is asked at every ItemInstance_Usable.OnItemUsed of a consumable;
 * impact_result is the AttackResult of the AbilityInstance.PlayImpactEffects that reached it (NULL outside one). HOLD_IT
 * skips the decrement until wl3_csl_run_use. unequipped follows Equipment.OnClientUnequip once it has returned; done is
 * what it returned (false: the unequip was refused and the slot keeps its item). */
typedef struct {
    void (*fired)(const wl3_csl_fire *fire);
    wl3_csl_verdict (*used)(void *item, void *impact_result);
    void (*unequipped)(void *mob, int slot, const char *caller, bool done);
    void (*commanded)(const wl3_csl_command *command);
} wl3_csl_observer;
int wl3_csl_set_observer(const wl3_csl_observer *observer);
/* The ItemInstance_Usable a use-complete of result's ability by mob reaches now: the item of the user's Abilities entry
 * for the template (the lookup Bullet.Impact makes before its zone fallback). NULL when the user is gone, has no such
 * entry or its source isn't a usable item; *slot is the item's equipped slot, or -1. */
void *wl3_csl_use_target(void *mob, void *result, int *slot);
/* Runs ItemInstance_Usable.OnItemUsed on item through the hook as the use-complete of result's use: the use hook's own
 * lookups and anything else hooking OnItemUsed see result as the impact's AttackResult. The observer isn't asked for
 * it. The hook logs it as released for why. */
int wl3_csl_run_use(void *item, void *result, const char *why);
