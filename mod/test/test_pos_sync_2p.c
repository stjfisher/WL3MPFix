/* pos_sync_2p.c, pos_sync's 0x7EA4 transport in two-player sessions, on the UNET fixture (unet_fixture.h) and through
 * its public functions only: registration on each side, frames isolated to a peer until it has sent a valid frame and
 * plain after, a busy channel refusing an isolated frame, the host's broadcast filter, the receive gates, a rejoin,
 * the local-test vanilla mode and a collision. The frames are pinned byte for byte. --offsets: a UNET field at another
 * offset; --refused: a RegisterHandler that adds nothing. */
#include <windows.h>
static DWORD now_fixture=0x10000u;
static DWORD fixture_tick(void){return now_fixture;}
#define GetTickCount fixture_tick
#include "../src/features/pos_sync_2p.c"
#include "unet_fixture.h"

static int errors,checks;
#define CHECK(x) do { ++checks; if(!(x)) {printf("FAIL pos_sync_2p line %d: %s\n",__LINE__,#x); ++errors;} } while(0)

static int max_fixture=2,peer_fixture=1,valid_fixture=1,handled,last_sender=-9;
static size_t last_len;static void *last_conn;
int wl3_max_players(void){return max_fixture;}
int wl3_mo_peer_capable(void){return peer_fixture;}
static int on_report(void *conn,const unsigned char *p,size_t n,int sender) {
    (void)p;++handled;last_conn=conn;last_len=n;last_sender=sender;return valid_fixture;
}
static unsigned char wire[32];
static void world(const char *scenario) {fx_reset();fx_scenario(scenario);max_fixture=2;peer_fixture=1;valid_fixture=1;}
static void tick_after(DWORD ms) {now_fixture+=ms;wl3_pos2_tick();}
static void forget_sends(void) {int i;for(i=0;i<FX_CONNS;++i){fx.sends[i]=0;fx.closed_n[i]=0;memset(&fx.open[i],0,sizeof(fx.open[i]));}}
static int isolated_to(int conn,size_t prefix) {return fx.closed_n[conn]==1 && fx_packet_ends_with(conn,0,0x7EA4,wire,sizeof(wire)) && fx.closed[conn][0].len==prefix+4+sizeof(wire) && !fx.open[conn].len;}
static int plain_to(int conn) {return !fx.closed_n[conn] && fx_open_holds(conn,0,0x7EA4,wire,sizeof(wire));}
static wl3_pos2_stats stats(void) {wl3_pos2_stats s;wl3_pos2_query(&s);return s;}

/* ---- host -------------------------------------------------------------------------------------------------------- */
static void as_host(const char *scenario,int guests) {world(scenario);fx_host(guests);fx.count=1;tick_after(500);fx.count=1+guests;forget_sends();}
static void host_registers_and_isolates_until_proven(void) {
    wl3_pos2_stats before;int n;
    world("host: registers 0x7EA4 on NetworkServer and is ready once the guests are capable");fx_host(1);
    CHECK(!wl3_pos2_ready());
    tick_after(500);CHECK(fx_ours(0,0x7EA4) && fx.tables[0].n==1 && wl3_pos2_ready());
    peer_fixture=0;CHECK(!wl3_pos2_ready());peer_fixture=1;
    tick_after(100);CHECK(fx.tables[0].n==1);
    fx_scenario("host: a frame to an unproven guest ends its packet; a busy channel refuses it");
    before=stats();fx_vanilla(1,7);CHECK(wl3_pos2_send_to(&fx_conn[1],wire,sizeof(wire))==1 && isolated_to(1,7));
    CHECK(stats().isolated==before.isolated+1);
    forget_sends();fx.pending[1]=1;CHECK(wl3_pos2_send_to(&fx_conn[1],wire,sizeof(wire))==0 && !fx.sends[1] && stats().refused==before.refused+1);
    fx.pending[1]=0;
    CHECK(!wl3_pos2_send_to(&fx_conn[1],wire,0) && !wl3_pos2_send_to(&fx_conn[1],NULL,sizeof(wire)) && !wl3_pos2_send_to(&fx_conn[2],wire,sizeof(wire)));
    { unsigned char big[65];memset(big,1,sizeof(big));CHECK(!wl3_pos2_send_to(&fx_conn[1],big,sizeof(big))); }
    CHECK(!wl3_pos2_send_up(wire,sizeof(wire)) && !fx.sends[1]);
    fx_scenario("host: a frame the handler rejects proves nothing; a valid one proves the guest, and frames to it go plain");
    n=handled;valid_fixture=0;fx_deliver(&fx_conn[1],0x7EA4,wire,sizeof(wire));CHECK(handled==n+1 && last_sender==1 && last_len==sizeof(wire));
    forget_sends();CHECK(wl3_pos2_send_to(&fx_conn[1],wire,sizeof(wire))==1 && isolated_to(1,0));
    valid_fixture=1;fx_deliver(&fx_conn[1],0x7EA4,wire,sizeof(wire));CHECK(strstr(fx.last_line,"connection 1 handles 0x7EA4") && stats().proven==1);
    forget_sends();fx.pending[1]=1;CHECK(wl3_pos2_send_to(&fx_conn[1],wire,sizeof(wire))==1 && plain_to(1) && stats().plain==before.plain+1);
    fx.pending[1]=0;
}
static void host_receive_gates(void) {
    unsigned char big[65];int n;
    as_host("host: frames reach the handler only from a member guest, 1-64 bytes, while ready",2);memset(big,2,sizeof(big));
    n=handled;
    fx_deliver(&fx_conn[0],0x7EA4,wire,sizeof(wire));fx_deliver(&fx_conn[3],0x7EA4,wire,sizeof(wire));CHECK(handled==n);
    peer_fixture=0;fx_deliver(&fx_conn[2],0x7EA4,wire,sizeof(wire));CHECK(handled==n);peer_fixture=1;
    fx_deliver(&fx_conn[2],0x7EA4,wire,0);fx_deliver(&fx_conn[2],0x7EA4,big,sizeof(big));CHECK(handled==n);
    fx_deliver_at(&fx_conn[2],0x7EA4,wire,sizeof(wire),(uint32_t)sizeof(wire)+1);fx_deliver_empty_reader(&fx_conn[2],0x7EA4);CHECK(handled==n);
    max_fixture=3;fx_deliver(&fx_conn[2],0x7EA4,wire,sizeof(wire));CHECK(handled==n);max_fixture=2;
    fx_deliver_at(&fx_conn[2],0x7EA4,big,sizeof(big),(uint32_t)(sizeof(big)-sizeof(wire)));
    CHECK(handled==n+1 && last_conn==&fx_conn[2] && last_len==sizeof(wire) && last_sender==1);
    fx_deliver(&fx_conn[2],0x7EA4+1,wire,sizeof(wire));CHECK(handled==n+1 && fx.unknown==1);
}
static void host_broadcast(void) {
    as_host("host: the broadcast skips the excepted connection and the host's own, each guest isolated until proven",3);
    fx_deliver(&fx_conn[2],0x7EA4,wire,sizeof(wire));forget_sends();
    CHECK(wl3_pos2_broadcast(wire,sizeof(wire),&fx_conn[3])==2);
    CHECK(isolated_to(1,0) && plain_to(2) && !fx.sends[3] && !fx.sends[0]);
    forget_sends();fx.count_fail=1;CHECK(wl3_pos2_broadcast(wire,sizeof(wire),NULL)==0);fx.count_fail=0;
    peer_fixture=0;CHECK(wl3_pos2_broadcast(wire,sizeof(wire),NULL)==0 && !fx.sends[1]);peer_fixture=1;
    fx_scenario("host: a dropped connection loses its proof");
    fx.count=2;tick_after(500);fx.count=4;forget_sends();
    CHECK(wl3_pos2_broadcast(wire,sizeof(wire),NULL)==3 && isolated_to(2,0) && stats().proven==0);
}

/* ---- guest ------------------------------------------------------------------------------------------------------- */
static int guest_client=1;
static void as_new_guest(const char *scenario) {world(scenario);guest_client=3-guest_client;fx_new_client(guest_client);}
static int up(void) {return guest_client;}
static void guest_isolates_until_the_host_proves(void) {
    int n;
    as_new_guest("guest: registers on its client, frames to the host end their packet until the host's frame proves it");
    tick_after(500);CHECK(fx_ours(up(),0x7EA4) && fx.tables[up()].n==1 && wl3_pos2_ready());
    fx_vanilla(up(),3);CHECK(wl3_pos2_send_up(wire,sizeof(wire))==1 && isolated_to(up(),3));
    CHECK(!wl3_pos2_send_to(&fx_conn[up()],wire,sizeof(wire)) && !wl3_pos2_broadcast(wire,sizeof(wire),NULL));
    n=handled;fx_deliver(&fx_conn[3],0x7EA4,wire,sizeof(wire));CHECK(handled==n);
    fx_deliver(&fx_conn[up()],0x7EA4,wire,sizeof(wire));CHECK(handled==n+1 && last_sender==0 && strstr(fx.last_line,"handles 0x7EA4"));
    forget_sends();CHECK(wl3_pos2_send_up(wire,sizeof(wire))==1 && plain_to(up()));
}
static void a_rejoin_isolates_again(void) {
    int first;
    as_new_guest("guest rejoin: a new client re-registers and its new upstream is unproven");first=up();
    tick_after(500);fx_deliver(&fx_conn[first],0x7EA4,wire,sizeof(wire));CHECK(stats().proven==1);
    guest_client=3-guest_client;fx_new_client(guest_client);
    tick_after(500);CHECK(fx_ours(up(),0x7EA4) && wl3_pos2_ready() && stats().proven==0);
    CHECK(wl3_pos2_send_up(wire,sizeof(wire))==1 && isolated_to(up(),0));
}
static void the_vanilla_mode(void) {
    as_new_guest("local test: the vanilla mode removes the handler and forgets proofs; off again, it registers");
    tick_after(500);fx_deliver(&fx_conn[up()],0x7EA4,wire,sizeof(wire));
    CHECK(wl3_pos2_test_vanilla(1) && !fx.tables[up()].n && !wl3_pos2_ready() && stats().proven==0 && stats().vanilla);
    tick_after(500);CHECK(!fx.tables[up()].n && !wl3_pos2_send_up(wire,sizeof(wire)));
    CHECK(wl3_pos2_test_vanilla(0) && !stats().vanilla);tick_after(500);CHECK(fx.tables[up()].n==1 && wl3_pos2_ready());
    fx_new_client(up());fx_foreign_holder(up(),0x7EA4);
    CHECK(wl3_pos2_test_vanilla(1) && fx_handler(up(),0x7EA4)==&fx_foreign);
    CHECK(wl3_pos2_test_vanilla(0));
    fx_new_client(up());tick_after(500);CHECK(fx.tables[up()].n==1);
}
/* Last: a collision keeps the 2P transport off for the process. */
static void a_foreign_handler_is_a_collision(void) {
    int mark;
    as_new_guest("collision: a foreign handler on 0x7EA4 keeps pos sync's 2P transport off");fx_foreign_holder(up(),0x7EA4);
    mark=fx.lines;tick_after(500);
    CHECK(fx.lines==mark+1 && strstr(fx.last_line,"collision on 0x7EA4") && !wl3_pos2_ready() && stats().collision);
    tick_after(500);CHECK(fx.lines==mark+1 && fx_handler(up(),0x7EA4)==&fx_foreign && !wl3_pos2_send_up(wire,sizeof(wire)));
}

static int a_mismatched_offset_keeps_the_transport_off(void) {
    fx_reset();fx.connection_id_skew=8;
    CHECK(!wl3_pos2_init(on_report) && strstr(fx.last_line,"NetworkConnection.connectionId is at 0x68"));
    fx_host(1);tick_after(POS2_REGISTER_CHECK_MS);CHECK(!wl3_pos2_ready() && !fx.tables[0].n && !wl3_pos2_send_to(&fx_conn[1],wire,sizeof(wire)));
    puts("PASS pos_sync_2p offsets: a mismatched UNET field offset keeps the 2P transport off");
    if(errors){printf("pos_sync_2p tests: %d failures of %d checks\n",errors,checks);return 1;}
    return 0;
}

static int a_refused_registration_keeps_the_transport_off(void) {
    CHECK(wl3_pos2_init(on_report));
    as_new_guest("guest: a refused registration leaves pos sync's 2P transport off");fx.refuse_register=1;tick_after(POS2_REGISTER_CHECK_MS);
    CHECK(!fx.tables[up()].n && !wl3_pos2_ready() && !stats().registered && !wl3_pos2_send_up(wire,sizeof(wire)) && !fx.sends[up()]);
    fx.refuse_register=0;tick_after(POS2_REGISTER_CHECK_MS);CHECK(fx_ours(up(),0x7EA4) && wl3_pos2_ready());
    puts("PASS pos_sync_2p refused registration: not ready and nothing sent until the handler is registered");
    if(errors){printf("pos_sync_2p tests: %d failures of %d checks\n",errors,checks);return 1;}
    return 0;
}

int main(int argc,char **argv) {
    size_t i;
    if(argc>1 && !strcmp(argv[argc-1],"--offsets"))return a_mismatched_offset_keeps_the_transport_off();
    if(argc>1 && !strcmp(argv[argc-1],"--refused"))return a_refused_registration_keeps_the_transport_off();
    if(argc>1)fx_transcript_open(argv[1]);
    for(i=0;i<sizeof(wire);++i)wire[i]=(unsigned char)(0x50+i);
    CHECK(!wl3_pos2_ready());
    CHECK(wl3_pos2_init(on_report) && wl3_pos2_init(on_report));
    host_registers_and_isolates_until_proven();
    host_receive_gates();
    host_broadcast();
    puts("PASS pos_sync_2p host: 0x7EA4 on NetworkServer, ready while the guests are capable, frames to a guest end their "
         "packet until it sends a frame the handler takes (then plain), a busy channel refuses an isolated frame and counts "
         "it, the broadcast skips the excepted and the local connection, a dropped connection loses its proof; frames reach "
         "the handler only from a member guest, 1-64 bytes, while ready, never in 3P");
    guest_isolates_until_the_host_proves();
    a_rejoin_isolates_again();
    the_vanilla_mode();
    a_foreign_handler_is_a_collision();
    puts("PASS pos_sync_2p guest: 0x7EA4 on its client, frames to the host end their packet until the host's frame proves "
         "it, a rejoin re-registers and isolates again, the vanilla mode removes only its own handler, a foreign handler is "
         "a collision with one line");
    if(fx_out)fclose(fx_out);
    if(errors){printf("pos_sync_2p tests: %d failures of %d checks\n",errors,checks);return 1;}
    printf("PASS pos_sync_2p: %d checks\n",checks);return 0;
}
