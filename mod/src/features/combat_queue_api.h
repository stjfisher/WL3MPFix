#pragma once
#include <stdbool.h>
#include <stdint.h>
/* The count that names the character's last held command in this peer's queue lines and verdicts (on the host its
 * owner's last arrival, from the guest of that faction; on a guest its own last send), or 0. */
uint32_t wl3_combat_queue_count_of(uint32_t character, int faction);
/* Called on every peer after AIBehaviour.AddAction has added an AIAction_Attack to a mob's actions (the host's own copy,
 * with or without a phase, and each guest's), while combat_queue is active, with the mob and the action. held: a held
 * command issued it, as far as this peer knows: on the host the queue credited the action to a running command; on a
 * guest the character has a held send of its own still without a terminal verdict (the host sends a command's started
 * verdict after the command's RPCs, on the same channel). One observer: a second is refused (0); the same one again or
 * NULL is taken. Main thread. */
typedef void (*wl3_cq_attack_observer)(void *mob, void *action, bool held);
int wl3_combat_queue_set_attack_added_observer(wl3_cq_attack_observer observer);
/* The same place, for every action AIBehaviour.AddAction adds to any mob's actions, with the mob and the action. One
 * observer: a second is refused (0); the same one again or NULL is taken. Main thread. */
typedef void (*wl3_cq_action_observer)(void *mob, void *action);
int wl3_combat_queue_set_action_added_observer(wl3_cq_action_observer observer);
/* Called on every peer at each LocalPlayerPartyInput.CallCmdInteract while combat_queue is active (its local player's
 * interaction click, and a held one when the queue replays it), with the click's character and interactable
 * GameObjects, its interaction type, and whether the call goes on to the game now (false: the queue holds or refuses
 * it). One observer: a second is refused (0); the same one again or NULL is taken. Main thread. */
typedef void (*wl3_cq_interact_observer)(void *mob_object, void *interactable_object, int32_t type, bool runs_now);
int wl3_combat_queue_set_interact_observer(wl3_cq_interact_observer observer);
/* Called on the host at each guest's InvokeCmdCmdInteract as it arrives while combat_queue is active (not when the
 * queue replays a held one), with the command's character and interactable GameObjects (NULL when its bytes don't
 * decode or an object isn't found), the sender's faction, and whether the command goes on to the game now (false:
 * the queue holds or refuses it). One observer: a second is refused (0); the same one again or NULL is taken. Main
 * thread. */
typedef void (*wl3_cq_interact_receipt_observer)(void *mob_object, void *interactable_object, int sender, bool runs_now);
int wl3_combat_queue_set_interact_receipt_observer(wl3_cq_interact_receipt_observer observer);
