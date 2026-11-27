#include <assert.h>
#include <stdio.h>
#include "../src/game/players.h"
static int max_players=3;
bool wl3_is_player_faction(int f) {return f==WL3_FACTION_HOST || f==WL3_FACTION_GUEST_A || (max_players==3 && f==WL3_FACTION_GUEST_B);}
#include "../src/features/combat_policy.c"
enum { STANDING=0, DOWNED=1, DEAD=2, INCAPACITATED=3 };
typedef enum { TURN_PLAYS, TURN_SKIPPED, LEAVES_ORDER } turn_verdict;
static turn_verdict owner_verdict(const unsigned char *members,size_t n,bool car_keeps_turn,bool present) {
    bool alive,dead;
    wl3_combat_turn_owner(members,n,car_keeps_turn,present,&alive,&dead);
    assert(!(alive && dead));
    return alive?TURN_PLAYS:dead?LEAVES_ORDER:TURN_SKIPPED;
}
#define VERDICT(members,car,present) owner_verdict((members),sizeof(members),(car),(present))
static void test_turn_owner(void) {
    const unsigned char one_up[]={DOWNED,STANDING},downed[]={DOWNED,DOWNED},incapacitated[]={INCAPACITATED,INCAPACITATED};
    const unsigned char dead_only[]={DEAD},incapacitated_and_downed[]={INCAPACITATED,DOWNED},standing[]={STANDING};
    assert(VERDICT(one_up,false,true)==TURN_PLAYS);
    assert(VERDICT(downed,false,true)==TURN_SKIPPED);
    assert(VERDICT(incapacitated,false,true)==LEAVES_ORDER);
    assert(VERDICT(dead_only,false,true)==TURN_SKIPPED);
    assert(VERDICT(incapacitated_and_downed,false,true)==TURN_SKIPPED);
    assert(owner_verdict(NULL,0,false,true)==LEAVES_ORDER);
    /* the host's standing car in the fight keeps the turn with nobody of the host here, or nobody standing */
    assert(owner_verdict(NULL,0,true,true)==TURN_PLAYS && VERDICT(incapacitated,true,true)==TURN_PLAYS);
    /* a guest who isn't connected has nobody standing; with everyone there incapacitated it still leaves the order */
    assert(VERDICT(standing,false,false)==TURN_SKIPPED && VERDICT(one_up,false,false)==TURN_SKIPPED);
    assert(VERDICT(incapacitated,false,false)==LEAVES_ORDER && owner_verdict(NULL,0,false,false)==LEAVES_ORDER);
    puts("PASS combat turn owner: someone standing plays (or the host's car in the fight), downed or dead only is skipped, all incapacitated or nobody left leaves the order, an absent player plays no turn");
}
static void test_presence_rule(void) {
    const unsigned char groups[][2]={{STANDING,DOWNED},{DOWNED,DOWNED},{INCAPACITATED,INCAPACITATED},{DEAD,INCAPACITATED},{INCAPACITATED,STANDING}};
    assert(wl3_combat_roster_decides_presence(true,true));
    assert(!wl3_combat_roster_decides_presence(true,false));
    assert(!wl3_combat_roster_decides_presence(false,true) && !wl3_combat_roster_decides_presence(false,false));
    for(size_t g=0;g<sizeof(groups)/sizeof(groups[0]);++g)
        for(size_t n=0;n<=2;++n)
            for(int car=0;car<2;++car) {
                bool standing,dead,alive,owner_dead;
                wl3_combat_fight_standing(groups[g],n,car!=0,&standing,&dead);
                wl3_combat_turn_owner(groups[g],n,car!=0,true,&alive,&owner_dead);
                assert(standing==alive && dead==owner_dead);
                wl3_combat_turn_owner(groups[g],n,car!=0,false,&alive,&owner_dead);
                assert(!alive && dead==owner_dead);
            }
    puts("PASS combat presence rule: only a guest under the three-player rules is judged by the lobby roster (under the two-player rules a guest counts as present, the host always does); the members' verdict before presence is the turn owner's verdict for a present player, and absence only takes the turn away");
}
int main(void) {
    test_turn_owner();
    test_presence_rule();
    int in[]={77,WL3_FACTION_GUEST_B,88,WL3_FACTION_GUEST_A,0,3},out[16];
    bool hostile[]={true,false,false,false,false,true};
    const int want[]={0,WL3_FACTION_GUEST_A,WL3_FACTION_GUEST_B,77,3,88};
    size_t n=wl3_combat_order(in,hostile,6,false,0,0,out);
    assert(n==6);for(size_t i=0;i<n;++i)assert(out[i]==want[i]);
    { int joining[]={77,1,0};bool h[]={true,false,false};
      n=wl3_combat_order(joining,h,3,true,1,WL3_FACTION_GUEST_B,out);
      assert(n==4 && out[0]==1 && out[1]==0 && out[2]==WL3_FACTION_GUEST_B && out[3]==77);
      n=wl3_combat_order(joining,h,3,true,77,WL3_FACTION_GUEST_B,out);
      assert(n==4 && out[0]==77 && out[1]==0 && out[2]==1 && out[3]==WL3_FACTION_GUEST_B);
    }
    for(unsigned mask=0;mask<8;++mask) {
        int f[]={0,1,WL3_FACTION_GUEST_B};bool eligible[3];int wanted=77;
        for(int i=2;i>=0;--i){eligible[i]=(mask&(1u<<i))!=0;if(eligible[i])wanted=f[i];}
        assert(wl3_combat_first(f,eligible,3,77)==wanted);
    }
    for(int turn=-1;turn<256;++turn)for(int owner=-1;owner<256;++owner)
        assert(wl3_combat_bleed(owner,turn)==(owner==turn && (owner==0 || owner==1 || owner==WL3_FACTION_GUEST_B)));
    assert(wl3_combat_first(NULL,NULL,0,77)==77);
    max_players=2;assert(wl3_combat_rank(WL3_FACTION_GUEST_B)==3);
    assert(!wl3_combat_bleed(WL3_FACTION_GUEST_B,WL3_FACTION_GUEST_B));
    { /* t44 vehicle rules (orchestrator-D-kodiak-A, supersedes t29-D1/D2) */
      int owners[]={WL3_FACTION_GUEST_B,1,0,77};float d[]={1.0f,-1.0f,-1.0f,1.0f};
      max_players=3;
      /* any player's character within the radius pulls the car in; NPCs and unmeasured/dead (<0) never do */
      assert(wl3_combat_car_may_join(0,owners,d,4,900.0f));          /* guest B next to the car: field case */
      assert(!wl3_combat_car_may_join(1,owners,d,4,900.0f));         /* but not while its owner fights elsewhere */
      d[0]=900.5f;assert(!wl3_combat_car_may_join(0,owners,d,4,900.0f)); /* 30.008 u: too far; NPC 77 at 1 u ignored */
      d[0]=900.0f;assert(wl3_combat_car_may_join(0,owners,d,1,900.0f));  /* exactly 30 u */
      d[0]=-1.0f;d[1]=4.0f;assert(wl3_combat_car_may_join(0,owners,d,4,900.0f));  /* guest A */
      d[1]=-1.0f;d[2]=0.0f;assert(wl3_combat_car_may_join(0,owners,d,4,900.0f));  /* the host itself */
      d[2]=-1.0f;assert(!wl3_combat_car_may_join(0,owners,d,4,900.0f));
      assert(!wl3_combat_car_may_join(0,NULL,NULL,0,900.0f));
      max_players=2;d[0]=1.0f;assert(!wl3_combat_car_may_join(0,owners,d,1,900.0f)); /* 232 is no player in 2P */
      d[1]=1.0f;assert(wl3_combat_car_may_join(0,owners,d,2,900.0f));
      max_players=3;
      for(int f=-1;f<256;++f)for(int s=0;s<2;++s)
          assert(wl3_combat_vehicle_keeps_turn(f,s!=0)==(f==0 && s));
      /* host turn hand-over: every combination of the inputs */
      for(int local=-1;local<=WL3_FACTION_GUEST_B;local+=(local==1?WL3_FACTION_GUEST_B-1:1))
      for(int turn=-1;turn<=WL3_FACTION_GUEST_B;turn+=(turn==1?WL3_FACTION_GUEST_B-1:1))
      for(unsigned m=0;m<16;++m) {
          bool here=(m&1)!=0,car=(m&2)!=0,own=(m&4)!=0,mid=(m&8)!=0;
          int expect=0;
          if(local==0 && turn==0 && here && !car && !own)expect=mid?2:1;
          assert(wl3_combat_car_turn_action(local,0,turn,here,car,own,mid)==expect);
      }
      assert(wl3_combat_car_turn_action(1,1,1,true,false,false,false)==1); /* rule follows the car's owner */
      assert(wl3_combat_car_turn_action(1,0,0,true,false,false,false)==0); /* guests never act for the host's car */
      puts("PASS combat vehicle: joins next to any player's character within 30 u unless its owner fights elsewhere; car keeps the host turn; host Kodiak turn select/end matrix");
    }
    { /* t44 move-click guard (orchestrator-D-moveguard) */
      for(unsigned m=0;m<32;++m) {
          bool pending=(m&1)!=0,same=(m&2)!=0,combat=(m&4)!=0,car=(m&8)!=0,young=(m&16)!=0;
          unsigned long long age=young?999ull:1000ull;
          assert(wl3_combat_moveguard_swallow(pending,age,1000ull,same,combat,car)==(pending && same && combat && !car && young));
          assert(wl3_combat_moveguard_arm(combat,pending,same,young,car)==(combat && pending && same && !young && !car));
      }
      assert(wl3_combat_moveguard_swallow(true,0ull,1000ull,true,true,false));     /* the double click itself */
      assert(!wl3_combat_moveguard_swallow(true,5000ull,1000ull,true,true,false)); /* RPC lost: never blocks for long */
      assert(!wl3_combat_moveguard_swallow(false,0ull,1000ull,true,true,false));   /* RPC arrived: next move goes */
      assert(!wl3_combat_moveguard_swallow(true,0ull,1000ull,false,true,false));   /* new turn or round */
      puts("PASS combat move-click guard: swallows only an in-flight same-turn order of a non-car PC in combat, arms only on a real send");
    }
    { /* t60 (items 11, 7, 9) */
      const int owners[]={-1,0,1,WL3_FACTION_GUEST_B,2,88,231};
      max_players=3;
      for(size_t i=0;i<sizeof(owners)/sizeof(owners[0]);++i)for(unsigned m=0;m<32;++m) {
          int f=owners[i];bool standing=(m&1)!=0,ord=(m&2)!=0,own=(m&4)!=0,noap=(m&8)!=0,player=wl3_is_player_faction(f);
          (void)own;(void)noap;
          assert(wl3_combat_car_start_needs_faction(standing,f,ord)==(standing && player && !ord));
      }
      assert(wl3_combat_car_start_needs_faction(true,0,false));   /* field case: car-only host, faction 0 missing */
      assert(!wl3_combat_car_start_needs_faction(true,0,true));   /* host PC already gave the turn: vanilla untouched */
      assert(!wl3_combat_car_start_needs_faction(false,0,false)); /* destroyed or foreign car */
      for(int local=-1;local<=WL3_FACTION_GUEST_B;++local)for(int owner=-1;owner<=WL3_FACTION_GUEST_B;owner+=(owner==2?WL3_FACTION_GUEST_B-2:1))
      for(unsigned m=0;m<4;++m) {
          bool ord=(m&1)!=0,here=(m&2)!=0;
          assert(wl3_combat_spectator_banner(local,ord,owner,here)==(wl3_is_player_faction(local) && !ord && owner==local && here));
      }
      for(unsigned m=0;m<4;++m)assert(wl3_combat_downed_end_skip((m&1)!=0,(m&2)!=0)==(m==1));
      max_players=2;
      assert(!wl3_combat_car_start_needs_faction(true,WL3_FACTION_GUEST_B,false)); /* 232 is no player in 2P */
      assert(wl3_combat_car_start_needs_faction(true,0,false));                    /* 2P host's car: same fix */
      assert(wl3_combat_spectator_banner(1,false,1,true) && !wl3_combat_spectator_banner(WL3_FACTION_GUEST_B,false,WL3_FACTION_GUEST_B,true));
      max_players=3;
      /* follow-up (orchestrator-D-turns): WIPE membership rule and the single turn start */
      for(unsigned m=0;m<256;++m) {
          unsigned char st[4];bool alive,dead,ea=false,ed=true;size_t cnt=m>>6; /* 0..3 members, states from the low bits */
          for(size_t i=0;i<cnt;++i){st[i]=(unsigned char)((m>>(2*i))&3);if(st[i]!=3)ed=false;if(st[i]==0)ea=true;}
          wl3_combat_wipe(st,cnt,&alive,&dead);assert(alive==ea && dead==ed);
      }
      { unsigned char down[]={1},dead2[]={2},incap[]={3,3},mix[]={3,1};bool a,d;
        wl3_combat_wipe(down,1,&a,&d);assert(!a && !d);   /* downed only: kept, turn skipped (vanilla 2P) */
        wl3_combat_wipe(dead2,1,&a,&d);assert(!a && !d);  /* dead only: kept, skipped (vanilla keeps a Dead member's party) */
        wl3_combat_wipe(incap,2,&a,&d);assert(!a && d);   /* all incapacitated: removed (vanilla) */
        wl3_combat_wipe(mix,2,&a,&d);assert(!a && !d);
        wl3_combat_wipe(NULL,0,&a,&d);assert(!a && d); }   /* nobody of that faction left in the fight */
      assert(wl3_combat_single_turn_start(true,false) && !wl3_combat_single_turn_start(true,true) && !wl3_combat_single_turn_start(false,false));
      for(unsigned m=0;m<8;++m){bool o=(m&1)!=0,z=(m&2)!=0,c=(m&4)!=0;assert(wl3_combat_endturn_in_combat(o,z,c)==(o && (!z || c)));}
      assert(!wl3_combat_endturn_in_combat(true,true,false));  /* t65 case: stale zone of an ended fight -> hidden */
      assert(wl3_combat_endturn_in_combat(true,true,true));    /* during a fight: unchanged */
      puts("PASS combat t60: fight-start vehicle turn slot, spectator banner rule, combat-end downed-marker guard, vanilla WIPE membership, single turn start, End Turn needs a fight in progress (2P and 3P)");
    }
    puts("PASS combat turn ordering, NPC bucket stability, mid-fight joins, all initiative subsets, bleed-out owner isolation and 2P membership");
    return 0;
}
