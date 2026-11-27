#include "../src/features/own_api.h"
#include <stdio.h>
#include <string.h>
#define CHECK(x) do {if(!(x)) {printf("FAIL ownership line %d: %s\n",__LINE__,#x);return 1;}} while(0)
static int hardening(void) {
    wl3_own_ballot s={10,1,7,0,0,0,0},saved;unsigned legacy;
    /* R-004 witness: the old bare mask finalizes P1 with delayed P0 consent. */
    legacy=0; /* B edits, invalidating P0 */
    legacy|=2;legacy|=1|4;CHECK(wl3_own_quorum(7,legacy));
    CHECK(wl3_own_ballot_vote(&s,1,10,1,true));
    CHECK(wl3_own_ballot_edit(&s));CHECK(s.revision==2 && s.votes==0);
    saved=s;CHECK(!wl3_own_ballot_vote(&s,1,10,1,true));CHECK(!memcmp(&s,&saved,sizeof(s)));
    CHECK(wl3_own_ballot_vote(&s,0,10,2,true));CHECK(wl3_own_ballot_vote(&s,232,10,2,true));
    CHECK(!wl3_own_quorum(7,s.votes));CHECK(wl3_own_ballot_vote(&s,1,10,2,true));CHECK(wl3_own_quorum(7,s.votes));
    s.epoch=11;s.votes=0;CHECK(!wl3_own_ballot_vote(&s,1,10,2,true)); /* previous trade */
    s.closed=1;CHECK(!wl3_own_ballot_vote(&s,1,11,2,true));CHECK(!wl3_own_ballot_edit(&s));s.closed=0;
    s.revision=UINT32_MAX;CHECK(!wl3_own_ballot_edit(&s));s.revision=1;
    /* R-007: caller uses transport sender, never a claimed faction. B cannot
     * move A/host, and a proposed future owner does not gain current control. */
    CHECK(!wl3_own_can_propose(232,1,232,7));CHECK(!wl3_own_can_propose(232,0,1,7));
    CHECK(wl3_own_can_propose(232,232,1,7));CHECK(wl3_own_can_propose(0,232,1,7));
    CHECK(!wl3_own_can_propose(-1,0,1,7));CHECK(!wl3_own_can_propose(232,232,1,3));
    CHECK(!wl3_own_can_propose(1,1,232,3));
    CHECK(wl3_own_ballot_vote(&s,232,11,1,true));CHECK(s.votes==4);
    CHECK(wl3_own_ballot_vote(&s,232,11,1,true));CHECK(s.votes==4); /* forged payload has no sender field */
    CHECK(!wl3_own_ballot_vote(&s,-1,11,1,true));
    /* R-008: positive confirmation requires the current preparing round;
     * only a local host operation can reset another seat's readiness. */
    CHECK(!wl3_own_ballot_confirm(&s,232,11,1));
    CHECK(wl3_own_ballot_vote(&s,0,11,1,true));CHECK(wl3_own_ballot_vote(&s,1,11,1,true));s.preparing=1;
    CHECK(wl3_own_ballot_confirm(&s,232,11,1));CHECK(s.confirmed==4);
    saved=s;CHECK(!wl3_own_ballot_reset(&s,232,3));CHECK(!memcmp(&s,&saved,sizeof(s)));
    CHECK(!wl3_own_ballot_confirm(&s,1,10,1));CHECK(!wl3_own_ballot_confirm(&s,1,11,2));
    CHECK(wl3_own_ballot_reset(&s,0,6));CHECK(s.revision==2 && s.votes==1 && !s.confirmed && !s.preparing);
    CHECK(!wl3_own_ballot_confirm(&s,232,11,1));
    CHECK(wl3_own_ballot_vote(&s,1,11,2,true));CHECK(wl3_own_ballot_vote(&s,232,11,2,true));s.preparing=1;
    CHECK(wl3_own_ballot_confirm(&s,0,11,2));CHECK(wl3_own_ballot_confirm(&s,1,11,2));
    CHECK(!wl3_own_quorum(7,s.confirmed));CHECK(wl3_own_ballot_confirm(&s,232,11,2));CHECK(wl3_own_quorum(7,s.confirmed));
    puts("PASS ownership h1 R-004 delayed P0/P1 consent, R-007 controller authentication, R-008 host reset and creation generation");return 0;
}
int main(void) {
    wl3_own_entry src[6]={{100,0},{101,0},{102,1},{103,1},{104,232},{105,232}},out[6],before[6];
    uint32_t ids[6],owners[8];unsigned p,r;int i;
    CHECK(hardening()==0);
    CHECK(wl3_own_encode(src,6,ids,owners));CHECK(wl3_own_decode(ids,6,owners,8,out));CHECK(!memcmp(src,out,sizeof(src)));
    /* Host -> B, B -> A; receive the same full table twice, without flips. */
    src[0].faction=232;src[4].faction=1;
    CHECK(wl3_own_encode(src,6,ids,owners));CHECK(wl3_own_decode(ids,6,owners,8,out));CHECK(!memcmp(src,out,sizeof(src)));
    CHECK(wl3_own_decode(ids,6,owners,8,out));CHECK(!memcmp(src,out,sizeof(src)));
    memcpy(before,out,sizeof(out));owners[7]=88;CHECK(!wl3_own_decode(ids,6,owners,8,out));CHECK(!memcmp(before,out,sizeof(out)));
    owners[7]=232;ids[4]=ids[0];CHECK(!wl3_own_decode(ids,6,owners,8,out));CHECK(!memcmp(before,out,sizeof(out)));
    ids[4]=104;CHECK(!wl3_own_decode(ids,7,owners,8,out));CHECK(!wl3_own_decode(ids,6,owners,7,out));
    owners[1]=2;CHECK(!wl3_own_decode(ids,6,owners,8,out));owners[1]=1;owners[0]=0;CHECK(!wl3_own_decode(ids,6,owners,8,out));
    CHECK(!wl3_own_encode(src,0,ids,owners));src[0].net_id=0;CHECK(!wl3_own_encode(src,6,ids,owners));
    CHECK(wl3_own_next(0,7)==1);CHECK(wl3_own_next(1,7)==232);CHECK(wl3_own_next(232,7)==0);
    CHECK(wl3_own_next(0,5)==232);CHECK(wl3_own_next(232,5)==0);CHECK(wl3_own_next(0,1)==-1);CHECK(wl3_own_next(88,7)==-1);
    for(p=1;p<8;++p)for(r=0;r<8;++r)CHECK(wl3_own_quorum(p,r)==((p&r)==p));
    CHECK(!wl3_own_quorum(0,7));CHECK(!wl3_own_quorum(8,15));
    for(i=2;i<232;++i)CHECK(wl3_own_slot(i)==-1);
    CHECK(wl3_own_controller(232,3)==0);CHECK(wl3_own_controller(232,7)==232);
    CHECK(wl3_own_controller(1,5)==0);CHECK(wl3_own_controller(1,7)==1);
    CHECK(wl3_own_controller(0,7)==0);CHECK(wl3_own_controller(88,7)==-1);
    CHECK(wl3_own_parse_int("232",&i)&&i==232);CHECK(wl3_own_parse_int("2147483647",&i)&&i==2147483647);
    CHECK(!wl3_own_parse_int("2147483648",&i));CHECK(!wl3_own_parse_int("-1",&i));CHECK(!wl3_own_parse_int("",&i));
    CHECK(!wl3_own_parse_int(" 1",&i));CHECK(!wl3_own_parse_int("1x",&i));CHECK(!wl3_own_parse_int("1",NULL));
    puts("PASS ownership full-table codec, replay, host->B/B->A, transactional malformed refusal, faction cycles and all 56 quorum combinations");return 0;
}
