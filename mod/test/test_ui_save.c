/* Reuse t04's synthetic managed objects without changing its tests. */
#define main net_baseline_main
#include "test_net_runtime.c"
#undef main
static int ui_test_faction(const void *p) {return p==peer_mem[0]?0:p==peer_mem[1]?1:p==peer_mem[2]?232:-1;}
int main(void) {
    int result=net_baseline_main();if(result)return result;
    active=1;wl3_net_set_waiting_faction_reader(ui_test_faction);setup(101);step_detour(OBJ(sender_mem),NULL);
    ASSERT(wl3_net_save_waiting_factions()==7);
    ack_peer(-1,3);ASSERT(wl3_net_save_waiting_factions()==6);
    ack_peer(1,3);ASSERT(wl3_net_save_waiting_factions()==4);
    ack_peer(2,3);ASSERT(wl3_net_save_waiting_factions()==7);
    ack_peer(-1,4);ack_peer(-1,4);ASSERT(wl3_net_save_waiting_factions()==6);
    ack_peer(1,4);ack_peer(1,4);ASSERT(wl3_net_save_waiting_factions()==4);
    ack_peer(2,4);ack_peer(2,4);ASSERT(wl3_net_save_waiting_factions()==7);
    ack_peer(-1,5);ack_peer(1,5);ASSERT(wl3_net_save_waiting_factions()==4);
    conn_array.items[5]=OBJ(peer_mem[3]);step_detour(OBJ(sender_mem),NULL);
    ASSERT(wl3_net_save_waiting_factions()==0);ASSERT(root_count()==0);
    puts("PASS ui save waiting: exact snapshot identity across header/chunks/validation; retired/reused connection excluded");
    return errors?1:0;
}
