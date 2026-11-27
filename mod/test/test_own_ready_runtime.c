#include "../src/features/own_ready.c"
#include "test_own_runtime_stubs.h"
static void receive(void *sender,unsigned op,unsigned epoch,unsigned rev,unsigned value) {
    uint32_t w[]={2,0,op,epoch,rev,value};ready_receive_request(sender,(unsigned char *)w,sizeof(w));
}
static void done(void *self,void *e,const MethodInfo *m) {(void)e;test_finish(self,m);}
static void *create(const MethodInfo *m) {(void)m;OF(void *,test_event,0x10)=(void *)3;return test_event;}
int main(void) {
    wl3_own_ballot before;test_setup();helper.owner=wl3_gc_handle((void *)test_trade,0);hconfirm_original=done;prepcreate_original=create;
    helper.ballot=(wl3_own_ballot){50,1,7,0,0,0,0};
    windowtoggle_detour(test_trade,NULL);assert(helper.ballot.votes==1);
    windowtoggle_detour(test_trade,NULL);assert(helper.ballot.votes==0 && helper.ballot.revision==2);
    helper.ballot=(wl3_own_ballot){50,1,7,0,0,0,0};
    receive((void *)3,1,50,1,1);assert(helper.ballot.votes==4);
    receive((void *)3,1,50,1,1);assert(helper.ballot.votes==4);
    before=helper.ballot;receive((void *)99,1,50,1,1);assert(!memcmp(&before,&helper.ballot,sizeof(before)));
    receive((void *)3,3,50,1,3);assert(!memcmp(&before,&helper.ballot,sizeof(before))); /* forged cross-seat reset */
    receive((void *)3,2,50,1,0);assert(!helper.ballot.confirmed); /* before prepare */
    receive((void *)2,1,50,1,1);assert(ready_request(&helper,1,1));assert(helper.ballot.votes==7);
    OF(void *,test_event,0x10)=(void *)3;hprepare_detour(test_trade,test_event,NULL);assert(!helper.ballot.preparing); /* guest-origin prepare */
    test_local=232;(void)prepcreate_detour(NULL);assert(!helper.ballot.preparing);test_local=0;
    assert(prepcreate_detour(NULL)==test_event && !OF(void *,test_event,0x10));
    assert(helper.ballot.preparing && helper.ballot.confirmed==1);
    receive((void *)3,2,50,1,0);assert(helper.ballot.confirmed==5 && !test_finished);
    assert(ready_request(&helper,3,6));assert(helper.ballot.revision==2 && helper.ballot.votes==1 && !helper.ballot.confirmed);
    receive((void *)2,2,50,1,0);assert(!helper.ballot.confirmed); /* delayed old preparation */
    receive((void *)3,1,50,2,1);receive((void *)2,1,50,2,1);assert(ready_request(&helper,4,0));
    hchange_detour(test_trade,test_event,NULL);hconfirm_detour(test_trade,test_event,NULL);assert(helper.ballot.confirmed==1 && !test_finished);
    receive((void *)3,2,49,2,0);assert(helper.ballot.confirmed==1);
    receive((void *)3,2,50,2,0);assert(helper.ballot.confirmed==5 && !test_finished);
    receive((void *)2,2,50,2,0);assert(helper.ballot.closed && test_finished==1);
    receive((void *)2,2,50,2,0);assert(test_finished==1);
    {uint32_t w[]={2,0,51,1,7,7,0,1,0};test_local=1;before=helper.ballot;
     ready_receive_state((void *)3,(const unsigned char *)w,sizeof(w));assert(!memcmp(&before,&helper.ballot,sizeof(before)) && !test_sent);
     ready_receive_state((void *)1,(const unsigned char *)w,sizeof(w)-1);assert(!memcmp(&before,&helper.ballot,sizeof(before)));
     ready_receive_state((void *)1,(const unsigned char *)w,sizeof(w));assert(helper.ballot.epoch==51 && test_sent==1);
     ready_receive_state((void *)1,(const unsigned char *)w,sizeof(w));assert(test_sent==1);}
    puts("PASS actual own_ready receivers: own-seat-only ready/confirm, foreign transport, host-only cross-seat reset/prepare, pooled provenance, old creation generation and single launch");return 0;
}
