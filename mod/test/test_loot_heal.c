/* t61-loot-doc: unit tests for the pure loot-claim and doctor-heal policy (src/features/loot_logic.c). */
#include "../src/features/loot_logic.h"
#include <stdio.h>
#include <string.h>

static int failures;
#define CHECK(c) do{if(!(c)){printf("FAIL %s:%d %s\n",__FILE__,__LINE__,#c);++failures;}}while(0)

int main(void) {
    int a=0,b=0,c=0,d=0,target;char uid[WL3_LOOT_UID_MAX+1];unsigned char wire[WL3_LOOT_DROP_HEADER+WL3_LOOT_UID_MAX+8];size_t n;uint32_t id;
    wl3_loot_primaries t;wl3_heal_rate r;
    /* steal: only another player's tab claim */
    CHECK(wl3_loot_steal_allowed(0,1,0));CHECK(wl3_loot_steal_allowed(1,232,0));CHECK(wl3_loot_steal_allowed(232,0,0));
    CHECK(!wl3_loot_steal_allowed(0,1,1));          /* explicit click stays exclusive */
    CHECK(!wl3_loot_steal_allowed(1,1,0));          /* same player: vanilla */
    CHECK(!wl3_loot_steal_allowed(-1,1,0));CHECK(!wl3_loot_steal_allowed(0,88,0));
    /* area claims never overwrite another player's claim */
    CHECK(wl3_loot_showui_refused(0,232));CHECK(wl3_loot_showui_refused(232,1));CHECK(!wl3_loot_showui_refused(1,1));CHECK(!wl3_loot_showui_refused(-1,0));
    /* 2P readiness matrix (follow-up D9): a vanilla guest's window is never changed */
    CHECK(wl3_loot_take_allowed(0,1,0,1,0,0));      /* guest takes the HOST's tab: host-local drop, any guest */
    CHECK(!wl3_loot_take_allowed(1,0,0,0,0,0));     /* host may not take a vanilla guest's tab */
    CHECK(wl3_loot_take_allowed(1,0,0,1,1,0));      /* ...but may take a ready guest's tab */
    CHECK(!wl3_loot_take_allowed(0,1,0,1,0,1));     /* vanilla 1 s gate still active (guest not ready) and pending */
    CHECK(wl3_loot_take_allowed(0,1,0,1,1,1));      /* gate off when every guest is ready */
    CHECK(!wl3_loot_take_allowed(0,1,1,1,1,0));     /* explicit click stays exclusive */
    CHECK(wl3_loot_area_refused(1,0,0));            /* host's own area claim over the guest's: host-local drop */
    CHECK(!wl3_loot_area_refused(0,1,0));           /* vanilla guest's area claim: vanilla overwrite */
    CHECK(wl3_loot_area_refused(0,1,1));CHECK(!wl3_loot_area_refused(1,1,1));
    /* primary records: newest explicit click per PC */
    wl3_loot_primary_clear(&t);
    CHECK(!wl3_loot_primary_is(&t,&a,&c));
    wl3_loot_primary_set(&t,&a,&c);CHECK(wl3_loot_primary_is(&t,&a,&c));CHECK(!wl3_loot_primary_is(&t,&a,&d));CHECK(!wl3_loot_primary_is(&t,&b,&c));
    wl3_loot_primary_set(&t,&b,&c);CHECK(wl3_loot_primary_is(&t,&b,&c));CHECK(!wl3_loot_primary_is(&t,&a,&c));
    wl3_loot_primary_set(&t,&a,&d);CHECK(wl3_loot_primary_is(&t,&a,&d));CHECK(wl3_loot_primary_is(&t,&b,&c));
    { static int pcs[40];int i;for(i=0;i<40;++i)wl3_loot_primary_set(&t,&a,&pcs[i]);CHECK(wl3_loot_primary_is(&t,&a,&pcs[39])); }
    /* drop wire */
    n=wl3_loot_drop_encode(232,"Lootable_Corpse_7",wire,sizeof(wire));CHECK(n==WL3_LOOT_DROP_HEADER+17);
    CHECK(wl3_loot_drop_decode(wire,n,&target,uid,sizeof(uid)) && target==232 && !strcmp(uid,"Lootable_Corpse_7"));
    CHECK(!wl3_loot_drop_decode(wire,n-1,&target,uid,sizeof(uid)));
    wire[2]=2;CHECK(!wl3_loot_drop_decode(wire,n,&target,uid,sizeof(uid)));wire[2]=1;
    wire[4]=88;CHECK(!wl3_loot_drop_decode(wire,n,&target,uid,sizeof(uid)));wire[4]=232;
    wire[WL3_LOOT_DROP_HEADER+3]=0;CHECK(!wl3_loot_drop_decode(wire,n,&target,uid,sizeof(uid)));
    CHECK(!wl3_loot_drop_encode(88,"x",wire,sizeof(wire)));CHECK(!wl3_loot_drop_encode(1,"",wire,sizeof(wire)));
    { char big[WL3_LOOT_UID_MAX+2];memset(big,'x',sizeof(big)-1);big[sizeof(big)-1]=0;CHECK(!wl3_loot_drop_encode(1,big,wire,sizeof(wire))); }
    CHECK(!wl3_loot_drop_decode(wire,n,&target,uid,WL3_LOOT_UID_MAX));
    /* revive wire and policy */
    n=wl3_heal_revive_encode(0x12345,wire,sizeof(wire));CHECK(n==WL3_HEAL_REVIVE_SIZE);
    CHECK(wl3_heal_revive_decode(wire,n,&id) && id==0x12345);
    CHECK(!wl3_heal_revive_decode(wire,n+1,&id));CHECK(!wl3_heal_revive_encode(0,wire,sizeof(wire)));
    wire[1]='X';CHECK(!wl3_heal_revive_decode(wire,WL3_HEAL_REVIVE_SIZE,&id));
    CHECK(wl3_heal_revive_allowed(1,3,0));CHECK(wl3_heal_revive_allowed(232,3,0));
    CHECK(!wl3_heal_revive_allowed(0,3,0));          /* the host never asks itself */
    CHECK(!wl3_heal_revive_allowed(-1,3,0));CHECK(!wl3_heal_revive_allowed(1,0,0));CHECK(!wl3_heal_revive_allowed(1,2,0));
    CHECK(!wl3_heal_revive_allowed(1,1,0));CHECK(!wl3_heal_revive_allowed(1,3,1));
    /* limiter: 8 per 5 s per sender, independent senders */
    memset(&r,0,sizeof(r));
    { int i,ok=0;for(i=0;i<10;++i)ok+=wl3_heal_rate_accept(&r,1,1000u+(uint32_t)i);CHECK(ok==8);
      CHECK(wl3_heal_rate_accept(&r,232,1010u));CHECK(!wl3_heal_rate_accept(&r,1,5999u));CHECK(wl3_heal_rate_accept(&r,1,6001u));
      CHECK(!wl3_heal_rate_accept(&r,88,1000u)); }
    if(failures){printf("test_loot_heal: %d FAILED\n",failures);return 1;}
    printf("PASS t61 loot claims (tab steal / exclusive click / area-claim refusal / 2P readiness matrix / drop wire) and doctor revive policy (wire, sender, state, combat, rate)\n");
    return 0;
}
