#pragma once
/* t31-modding: weapon/armor modding uses the best modder of the whole party.
 * Pure helpers (mod_skill_logic.c) are unit-tested by mod/test/test_mod_skill.c.
 * Evidence: re/out/t31_modwin.c (ModEquipmentWindow.CanApplyMod 0xC7D240,
 * GetPCWithHighestWeaponsmithingSkill 0xC7E280, GetPCWithHighestArmorsmithingSkill 0xC7E150). */

#define WL3_MOD_SKILL_WEAPON 320 /* Skill.Weaponsmithing ("Weapon Modding") */
#define WL3_MOD_SKILL_ARMOR 560  /* Skill.ArmorModding */

/* Vanilla CanApplyMod: ModSlot <= 6 (Barrel..ShotgunChoke) uses Weaponsmithing, 7..9 armor. */
int wl3_mod_skill_for_slot(int mod_slot);

/* Index of the PC the gate uses, with vanilla's rule: start at best=-1, take a candidate only when
 * its skill is strictly greater, so the first maximum wins. Candidates are ordered local party
 * first, then remote party: a local PC wins a tie. Returns -1 for an empty list. */
int wl3_mod_skill_pick(const int *skills, int count);

/* Vanilla gate: required <= skill of the chosen PC. */
int wl3_mod_skill_allows(int required, int best_skill);

/* Equipment-slot repair for ModEquipmentWindow.DoApplyModsToActualEquipment (t31 fix 2).
 * actual_index is the equippedItems index whose reference equals the item (-1 if none).
 * Returns the slot to send: actual_index when the item really is in the array and the cached
 * ItemInstance_Equipment.equippedSlot disagrees; otherwise the cached value (vanilla). */
int wl3_mod_skill_repair_slot(int cached_slot, int actual_index);

/* Production feature state for the debug harness and logs (0 while the local-test bypass is on). */
int wl3_mod_skill_active(void);
/* --wl3-local-test + DebugHooks=1 only: 1 = run vanilla (A/B comparison), 0 = feature, -1 = query.
 * Returns the current bypass or -1 when not allowed. */
int wl3_mod_skill_debug_bypass(int bypass);
/* mod_lock (3P only) A/B switch, same gating; -2 when mod_lock is inactive (MaxPlayers=2). */
int wl3_mod_lock_debug_bypass(int bypass);
/* Party-wide best PC for a skill (local party first). Main thread. Returns the PC or NULL and
 * writes its skill to *value. local_only=1 reproduces the vanilla localParty-only choice. */
void *wl3_mod_skill_best(int skill, int local_only, int *value);
/* Pc.GetSkill (virtual slot 130) of one PC, -1 when unavailable. Main thread. */
int wl3_mod_skill_of(void *pc,int skill);
