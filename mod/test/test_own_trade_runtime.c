#include "../src/features/own_trade.c"
#include "test_own_runtime_stubs.h"
static void deliver(void *sender,unsigned op,unsigned epoch,unsigned rev,unsigned id,unsigned dst,unsigned yes) {
    uint32_t w[]={2,op,epoch,rev,id,dst,yes};trade_receive_request(sender,(unsigned char *)w,sizeof(w));
}
static void modified_stub(void *self,void *event,const MethodInfo *m) {(void)self;(void)event;(void)m;}
static int legacy_participants(void *self,const MethodInfo *m) {(void)self;(void)m;return 2;}
static int registration_bookkeeping;
static void registered_stub(void *self,void *event,const MethodInfo *m) {
    (void)event;(void)m;
    /* Native guard at 2B8EDB0..2B8EDBF, before PCsCreatedDuringTrade bookkeeping. */
    if(OF(int,self,0x48)!=participants_detour(self,NULL))return;
    ++registration_bookkeeping;
}
static void staging_regression(void) {
    int i;participants_original=legacy_participants;registered_original=registered_stub;
    OF(int,test_trade,0x48)=3;
    assert(legacy_participants(test_trade,NULL)==2); /* pre-fix: 3 != 2, registration returns */
    assert(participants_detour(test_trade,NULL)==3);
    test_present=5;assert(participants_detour(test_trade,NULL)==2);
    test_present=3;assert(participants_detour(test_trade,NULL)==2);
    test_present=1;assert(participants_detour(test_trade,NULL)==1);
    test_present=0;assert(participants_detour(test_trade,NULL)==2); /* delegates to vanilla fixture */
    test_present=7;test_active=0;assert(participants_detour(test_trade,NULL)==2);test_active=1;
    OF(int,test_pc[3],0x360)=3;OF(int,test_pc[3],0x164)=232;
    test_pcs.items[test_pcs.count++]=test_pc[3];registered_detour(test_trade,test_event,NULL);
    assert(registration_bookkeeping==1 && own_count(&test_guest)==3 && ballot.revision==2);
    /* Host's table can precede a guest spawn; that guest explicitly syncs now. */
    test_local=232;registered_detour(test_trade,test_event,NULL);assert(test_sent==1);test_local=0;
    for(i=4;i<7;++i) {OF(int,test_pc[i],0x360)=i;OF(int,test_pc[i],0x164)=232;OF(int,test_pc[i],0x438)=-1;OF(int,test_pc[i],0x440)=1;}
    test_pcs.items[test_pcs.count++]=test_pc[4];test_pcs.items[test_pcs.count++]=test_pc[5];rebuild(test_trade);
    assert(valid(test_trade)); /* four created rangers + two companions, six total */
    OF(int,test_pc[4],0x440)=0;assert(!valid(test_trade));OF(int,test_pc[4],0x440)=1; /* fifth created */
    test_guest.items[test_guest.count++]=test_pc[6];assert(!valid(test_trade)); /* seventh total */
    test_pcs.count=3;test_sent=0;target_count=0;ballot=(wl3_own_ballot){42,1,7,0,0,0,0};rebuild(test_trade);
}
int main(void) {
    uint32_t oldrev;wl3_own_ballot before;test_setup();trade_root=wl3_gc_handle((void *)test_trade,0);finish_original=test_finish;
    ballot=(wl3_own_ballot){42,1,7,0,0,0,0};rebuild(test_trade);
    staging_regression();
    modified_original=modified_stub;ballot.votes=2;modified_detour(test_trade,test_event,NULL);
    assert(ballot.revision==2 && ballot.votes==0);ballot.revision=1;
    /* Actual receiver: unknown transport is rejected even for a valid packet. */
    before=ballot;deliver((void *)99,2,42,1,0,0,1);assert(!memcmp(&before,&ballot,sizeof(ballot)));
    deliver((void *)3,3,42,1,1,0,0);assert(owner(test_pc[1])==1 && ballot.revision==1);
    deliver((void *)3,3,42,1,2,0,0);assert(owner(test_pc[2])==-1 && ballot.revision==2 && !ballot.votes);
    deliver((void *)2,2,42,1,0,0,1);assert(!ballot.votes); /* delayed consent before removal */
    deliver((void *)3,4,42,2,2,232,0);assert(owner(test_pc[2])==232 && ballot.revision==3);
    deliver((void *)3,4,42,3,2,UINT32_MAX-1,0);assert(owner(test_pc[2])==232 && ballot.revision==3);
    ballot=(wl3_own_ballot){42,1,7,0,0,0,0};target_count=0;rebuild(test_trade);
    deliver((void *)3,1,42,1,1,232,0);assert(owner(test_pc[1])==1 && ballot.revision==1);
    deliver((void *)3,2,42,1,0,0,1);deliver((void *)3,2,42,1,1,0,1);deliver((void *)3,2,42,1,232,0,1);
    assert(ballot.votes==4 && !test_finished); /* attacker can't claim other seats */
    oldrev=ballot.revision;
    /* Host builds valid P1; A's delayed P0 accept arrives afterwards. */
    assert(trade_request(1,0,232,false));assert(trade_request(1,2,1,false));assert(trade_request(1,1,0,false));
    assert(ballot.revision==oldrev+3 && ballot.votes==0);
    deliver((void *)2,2,42,oldrev,0,0,1);assert(ballot.votes==0);
    assert(trade_request(2,0,0,true));deliver((void *)3,2,42,ballot.revision,0,0,1);assert(ballot.votes==5 && !test_finished);
    /* Unversioned native event handlers are no longer a backdoor. */
    accept_detour(test_trade,test_event,NULL);transfer_detour(test_trade,test_event,NULL);finish_detour(test_trade,NULL);
    add_detour(test_trade,test_event,NULL);remove_detour(test_trade,test_event,NULL);
    assert(ballot.votes==5 && !test_finished);
    deliver((void *)2,2,42,ballot.revision,0,0,1);assert(ballot.votes==7 && ballot.closed && test_finished==1);
    deliver((void *)2,2,42,ballot.revision,0,0,1);assert(test_finished==1);
    ballot=(wl3_own_ballot){43,1,7,0,0,0,0};finalizing=false;
    deliver((void *)2,2,42,1,0,0,1);assert(!ballot.votes);
    {uint32_t w[]={2,43,1,7,7,1,3,0,232,1,0,2,1};
     test_local=1;before=ballot;
     trade_receive_state((void *)3,(const unsigned char *)w,sizeof(w));assert(!memcmp(&before,&ballot,sizeof(ballot)) && test_finished==1);
     trade_receive_state((void *)1,(const unsigned char *)w,sizeof(w)-1);assert(!memcmp(&before,&ballot,sizeof(ballot)));
     trade_receive_state((void *)1,(const unsigned char *)w,sizeof(w));assert(ballot.closed && test_finished==2);
     trade_receive_state((void *)1,(const unsigned char *)w,sizeof(w));assert(test_finished==2);}
    puts("PASS actual own_trade receivers: transport authentication, foreign character refusal, stale P0 consent, prior trade, legacy bypass, single finalization");return 0;
}
