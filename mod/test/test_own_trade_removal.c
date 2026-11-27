/* t58-squad-screen: a three-seat trade that removes a character must still send the ownership RPC, because that RPC
 * carries the host's completion callback (OnCharacterSwapComplete closes the host's squad screen). Field test 8: the
 * removal of Lucia (A's companion) left only the host in the squad screen.
 * Compiles the actual own_trade.c against the shared checked-layout fixtures. Built by build.bat, run by run_tests.bat. */
#include "../src/features/own_trade.c"
#include "test_own_runtime_stubs.h"
static int sends;
static void *sent_a;
static uint64_t sent_callback;
static void send_stub(void *s,void *a,void *b,uint64_t c,const MethodInfo *m) {(void)s;(void)b;(void)m;++sends;sent_a=a;sent_callback=c;}
int main(void) {
    wl3_own_entry entries[WL3_OWN_MAX],old[4];uint32_t ids[WL3_OWN_MAX],owners[WL3_OWN_MAX+2];int i,removed;bool overflow;size_t n;
    test_setup();trade_root=wl3_gc_handle((void *)test_trade,0);
    /* Session-8 shape: host 0, A 1, B 232 (one ranger each) and A's companion, still in Game.pcs while its removal
     * RPC is queued (DoRemoveCharactersFromParty runs before CallCmdEnsureCharacterOwnership). */
    OF(int,test_pc[3],0x360)=3;OF(int,test_pc[3],0x164)=1;OF(int,test_pc[3],0x440)=1; /* companion, not a ranger */
    test_pcs.items[test_pcs.count++]=test_pc[3];
    target_count=0;rebuild(test_trade);assert(own_count(&test_guest)==3);
    assert(set_owner(test_pc[3],-1));rebuild(test_trade);finalizing=true;
    assert(own_count(&test_host)+own_count(&test_guest)==3 && valid(test_trade));
    /* Pre-fix witness: encoding every Game.pcs entry includes the staged -1 and fails. */
    for(i=0;i<4;++i) {old[i].net_id=net_id(test_pc[i]);old[i].faction=owner(test_pc[i]);}
    assert(!wl3_own_encode(old,4,ids,owners));
    /* The table lists the three characters that stay. */
    n=table_entries(&test_pcs,entries,&removed,&overflow);
    assert(n==3 && removed==1 && !overflow && wl3_own_encode(entries,n,ids,owners));
    for(i=0;i<3;++i)assert(entries[i].faction>=0 && entries[i].net_id!=net_id(test_pc[3]));
    assert(test_remember_count==0); /* nobody changed owner */
    /* The RPC is never dropped: with no managed arrays (this fixture) the native completion is still sent once,
     * with the native arrays and the host's callback ticket. */
    sends=0;broadcast(NULL,(void *)1,(void *)2,77,NULL,send_stub);
    assert(sends==1 && sent_a==(void *)1 && sent_callback==77);
    /* A removal plus a move in the same trade: the move is remembered, the removed character is not. */
    assert(set_owner(test_pc[1],232));rebuild(test_trade);test_remember_count=0;
    n=table_entries(&test_pcs,entries,&removed,&overflow);
    assert(n==3 && removed==1 && test_remember_count==1 && test_remember_id[0]==1 && test_remember_f[0]==232);
    /* Unauthorised callers are still refused without sending. */
    finalizing=false;sends=0;broadcast(NULL,(void *)1,(void *)2,77,NULL,send_stub);assert(sends==0);
    puts("PASS own_trade removal: the ownership table skips staged removals and the completion RPC is always sent");
    return 0;
}
