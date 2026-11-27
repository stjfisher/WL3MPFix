/* t43-squad-load: a three-seat trade must not turn D8's temporary host control into a new intended owner.
 * Compiles the actual own_trade.c against the shared checked-layout fixtures. Built by build.bat, run by run_tests.bat. */
#include "../src/features/own_trade.c"
#include "test_own_runtime_stubs.h"
static int sends;
static void send_stub(void *s,void *a,void *b,uint64_t c,const MethodInfo *m) {(void)s;(void)a;(void)b;(void)c;(void)m;++sends;}
static int remembered(int id) {int i;for(i=0;i<test_remember_count && i<16;++i)if(test_remember_id[i]==id)return test_remember_f[i];return -1;}
int main(void) {
    int i;
    test_setup();trade_root=wl3_gc_handle((void *)test_trade,0);
    /* Session-G shape: host 0, guest A absent, guest B 232 present. PC1 is A's ranger, controlled by the host (D8). */
    test_present=5;OF(int,test_pc[1],0x164)=0;
    for(i=0;i<3;++i)OF(int,test_pc[i],0x440)=-1; /* rangers */
    target_count=0;rebuild(test_trade);finalizing=true;
    assert(valid(test_trade));
    /* Unchanged trade (everyone pressed Ready): nothing becomes a new intended owner. */
    test_remember_count=0;broadcast(NULL,NULL,NULL,0,NULL,send_stub);
    assert(test_remember_count==0);
    /* An explicit move made in this trade is a decision and is remembered (t08-ownership-D12). */
    assert(set_owner(test_pc[1],232));rebuild(test_trade);
    test_remember_count=0;broadcast(NULL,NULL,NULL,0,NULL,send_stub);
    assert(test_remember_count==1 && remembered(1)==232);
    /* All present, nothing moved: nothing remembered either (current == intended already). */
    test_present=7;OF(int,test_pc[1],0x164)=1;target_count=0;rebuild(test_trade);
    test_remember_count=0;broadcast(NULL,NULL,NULL,0,NULL,send_stub);
    assert(test_remember_count==0);
    /* Not finalizing: refused before anything is remembered. */
    finalizing=false;test_remember_count=0;broadcast(NULL,NULL,NULL,0,NULL,send_stub);assert(test_remember_count==0);
    (void)sends;
    puts("PASS own_trade broadcast keeps an absent player's saved owner; explicit moves are remembered");
    return 0;
}
