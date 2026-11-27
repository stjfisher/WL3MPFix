/* t31-modding pure logic; see mod_skill_api.h. No IL2CPP access, unit-tested. */
#include "mod_skill_api.h"

int wl3_mod_skill_for_slot(int mod_slot) {
    /* CanApplyMod 0xC7D240: `if (slot < 6 || slot == 6)` -> 0x140, else 0x230. */
    return mod_slot <= 6 ? WL3_MOD_SKILL_WEAPON : WL3_MOD_SKILL_ARMOR;
}

int wl3_mod_skill_pick(const int *skills, int count) {
    /* GetPCWithHighest*Skill 0xC7E280: ebp=-1; `cmp eax,ebp; jle skip` keeps the first maximum. */
    int i, best = -1, index = -1;
    if (!skills) return -1;
    for (i = 0; i < count; ++i)
        if (skills[i] > best) { best = skills[i]; index = i; }
    return index;
}

int wl3_mod_skill_allows(int required, int best_skill) {
    return required <= best_skill;
}

int wl3_mod_skill_repair_slot(int cached_slot, int actual_index) {
    if (actual_index > 0 && actual_index != cached_slot) return actual_index;
    return cached_slot;
}
