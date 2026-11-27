/* t31-modding: pure logic of mod_skill (mod/src/features/mod_skill_logic.c). */
#include "../src/features/mod_skill_api.h"
#include <stdio.h>
#include <stdlib.h>

static int failures;
#define CHECK(c) do{if(!(c)){printf("FAIL %s:%d %s\n",__FILE__,__LINE__,#c);++failures;}}while(0)

int main(void) {
    /* Slot -> skill, as CanApplyMod 0xC7D240 (slot <= 6 Weaponsmithing, else ArmorModding). */
    {int s;for(s=0;s<=6;++s)CHECK(wl3_mod_skill_for_slot(s)==WL3_MOD_SKILL_WEAPON);
     for(s=7;s<=9;++s)CHECK(wl3_mod_skill_for_slot(s)==WL3_MOD_SKILL_ARMOR);}
    _Static_assert(WL3_MOD_SKILL_WEAPON==320 && WL3_MOD_SKILL_ARMOR==560,"Skill enum values (dump.cs)");

    /* Vanilla pick: first strictly-greater wins; empty/NULL -> -1. */
    {int none[1]={0};CHECK(wl3_mod_skill_pick(none,0)==-1);CHECK(wl3_mod_skill_pick(NULL,3)==-1);}
    {int one[1]={0};CHECK(wl3_mod_skill_pick(one,1)==0);}            /* skill 0 still beats -1 */
    {int tie[3]={2,2,2};CHECK(wl3_mod_skill_pick(tie,3)==0);}        /* first max */
    {int up[4]={0,1,3,3};CHECK(wl3_mod_skill_pick(up,4)==2);}

    /* Party order is local first, then remote: a remote PC is chosen only when strictly better. */
    {int party[3]={1,1,2};      /* host view of the campaign save: Ajax(0) local; Alexandra, Nova remote */
     CHECK(wl3_mod_skill_pick(party,1)==0);  /* vanilla local-only: Ajax */
     CHECK(wl3_mod_skill_pick(party,3)==2);} /* party-wide: Nova */
    {int party[3]={4,1,4};CHECK(wl3_mod_skill_pick(party,3)==0);}     /* local wins a tie */

    /* Gate: required <= best. */
    CHECK(wl3_mod_skill_allows(0,0));CHECK(wl3_mod_skill_allows(2,2));CHECK(!wl3_mod_skill_allows(3,2));
    CHECK(wl3_mod_skill_allows(1,4));CHECK(!wl3_mod_skill_allows(1,0));

    /* Stale equippedSlot repair: only when the item really is at another array index. */
    CHECK(wl3_mod_skill_repair_slot(1,1)==1);   /* consistent */
    CHECK(wl3_mod_skill_repair_slot(1,2)==2);   /* swapped to secondary, cache still says primary */
    CHECK(wl3_mod_skill_repair_slot(2,1)==1);
    CHECK(wl3_mod_skill_repair_slot(3,-1)==3);  /* not in the array (inventory item): vanilla */
    CHECK(wl3_mod_skill_repair_slot(0,0)==0);   /* slot None is never an array target */
    CHECK(wl3_mod_skill_repair_slot(5,0)==5);

    if(failures){printf("test_mod_skill: %d failure(s)\n",failures);return 1;}
    printf("test_mod_skill: all checks passed\n");
    return 0;
}
