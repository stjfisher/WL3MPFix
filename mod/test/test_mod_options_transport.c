/* mod_options_transport.c, the 2P capability HELLO/ACK and the option messages, on the UNET fixture (unet_fixture.h)
 * and through its public functions only: registration of 0x7ED0-0x7ED2 on each side, the guest's isolated HELLO and
 * its two-attempt cap, the host's plain ACK, state and request authorisation, a version 2 (rc14) peer, a rejoin, the
 * local-test vanilla mode, the 3P registry path and a collision. The frames are pinned byte for byte. --refused: a
 * RegisterHandler that adds nothing. */
#include <windows.h>
static DWORD now_fixture=0xF0000000u;
static DWORD fixture_tick(void){return now_fixture;}
#define GetTickCount fixture_tick
#include "../src/features/mod_options_transport.c"
#include "unet_fixture.h"

static int errors,checks;
#define CHECK(x) do { ++checks; if(!(x)) {printf("FAIL mod_options_transport line %d: %s\n",__LINE__,#x); ++errors;} } while(0)

static int max_fixture=2,sender_fixture=1,received_states,requests,forgotten,registered,registry_sends,registry_broadcasts;
static const unsigned char rc14_hello[8]={'M','O',2,1,0,0,0,0},rc14_ack[8]={'M','O',2,2,0,0,0,0},request[8]={'M','R',1,0,42,0,0,0};
static const unsigned char rc15_hello[8]={'M','O',3,1,0,0,0,0},rc15_ack[8]={'M','O',3,2,0,0,0,0};
static const unsigned char rc22_hello[8]={'M','O',4,1,0,0,0,0},rc22_ack[8]={'M','O',4,2,0,0,0,0};
int wl3_feature_active(const wl3_feature *f){(void)f;return 1;}
int wl3_max_players(void){return max_fixture;}
/* The List-only helpers would read a ReadOnlyCollection as zero connections (t51-mod-options-D20). */
int own_count(void *o){(void)o;CHECK(!"ReadOnlyCollection passed to List-only own_count");return 0;}
void *own_item(void *o,int i){(void)o;(void)i;CHECK(!"ReadOnlyCollection passed to List-only own_item");return NULL;}
void wl3_mo_transport_forget(void){++forgotten;}
void wl3_mo_receive_state(const unsigned char *p,size_t n){unsigned bits;CHECK(wl3_mo_decode(p,n,&bits) && bits==6);++received_states;}
void wl3_mo_receive_request(int sender,const unsigned char *p,size_t n){CHECK(sender==1 && n==8 && p[0]=='M' && p[1]=='R');++requests;}
int wl3_netmsg_register(uint16_t id,wl3_netmsg_handler h,unsigned flags){CHECK(h && ((id==WL3_MO_REQUEST && flags==WL3_NETMSG_CLIENT_TO_HOST)||(id==WL3_MO_STATE && flags==WL3_NETMSG_HOST_TO_CLIENT)));++registered;return 1;}
int wl3_netmsg_send_to_server(uint16_t id,const void *p,size_t n){(void)p;CHECK(id==WL3_MO_REQUEST && n==8);++registry_sends;return 1;}
int wl3_netmsg_broadcast_to_clients(uint16_t id,const void *p,size_t n,void *except){(void)p;CHECK(id==WL3_MO_STATE && n==8 && !except);++registry_broadcasts;return 1;}
int wl3_netmsg_sender_faction(void *c){(void)c;return sender_fixture;}

static unsigned char mo(unsigned bits,unsigned char out[8]) {wl3_mo_encode(out,bits);return out[3];}
static void world(const char *scenario) {fx_reset();fx_scenario(scenario);max_fixture=2;}
static void tick_after(DWORD ms) {now_fixture+=ms;wl3_mo_transport_tick();}
static void forget_sends(void) {int i;for(i=0;i<FX_CONNS;++i){fx.sends[i]=0;fx.closed_n[i]=0;memset(&fx.open[i],0,sizeof(fx.open[i]));}}
static int plain_holds(int conn,uint16_t type,const unsigned char p[8]) {return fx_open_holds(conn,0,type,p,8) && !fx.closed_n[conn];}

/* ---- host -------------------------------------------------------------------------------------------------------- */
static void host_registers_three_ids(void) {
    world("host: registers 0x7ED0-0x7ED2 on NetworkServer");fx_host(1);
    tick_after(1000);
    CHECK(fx_ours(0,WL3_MO_REQUEST) && fx_ours(0,WL3_MO_STATE) && fx_ours(0,WL3_MO_HELLO) && fx.tables[0].n==3);
    tick_after(500);CHECK(fx.tables[0].n==3 && !fx.sends[1]);
}
static void a_guest_is_capable_only_after_its_hello(void) {
    unsigned char p[8];
    world("host: a connected guest is not capable merely because it exists");fx_host(1);
    CHECK(!wl3_mo_transport_ready());
    fx.count_fail=1;CHECK(!wl3_mo_transport_ready());fx.count_fail=0;
    fx.count=65;CHECK(!wl3_mo_transport_ready());fx.count=2;
    mo(1,p);fx_deliver(&fx_conn[2],WL3_MO_HELLO,p,8);CHECK(!fx.sends[2] && !wl3_mo_transport_ready());
    mo(6,p);wl3_mo_transport_broadcast(p,8);CHECK(!fx.sends[1]);
}
static void a_version_2_hello_is_logged_once_per_connection(void) {
    int before;
    world("host: an rc14 (version 2) HELLO gets no ACK and one line per guest connection");fx_host(1);
    before=fx.lines;fx_deliver(&fx_conn[1],WL3_MO_HELLO,rc14_hello,8);tick_after(500);fx_deliver(&fx_conn[1],WL3_MO_HELLO,rc14_hello,8);
    CHECK(!fx.sends[1] && !wl3_mo_transport_ready() && fx.lines==before+1 && strstr(fx.last_line,"version 2 HELLO"));
    fx.count=1;tick_after(500);fx.count=2;
    fx_deliver(&fx_conn[1],WL3_MO_HELLO,rc14_hello,8);CHECK(!fx.sends[1] && fx.lines==before+2);
}
static void an_rc15_hello_stays_incapable(void) {
    int before;
    world("host: an rc15 (version 3) HELLO gets no ACK and one line, as an rc14 one does");fx_host(1);
    fx.count=1;tick_after(500);fx.count=2; /* the guest reconnects: its connection's earlier line is forgotten */
    before=fx.lines;fx_deliver(&fx_conn[1],WL3_MO_HELLO,rc15_hello,8);
    CHECK(!fx.sends[1] && !wl3_mo_transport_ready() && fx.lines==before+1 && strstr(fx.last_line,"version 3 HELLO (this build: 5)"));
}
static void an_rc22_hello_stays_incapable(void) {
    int before;
    world("host: an rc22 (version 4) HELLO gets no ACK and one line, as an rc15 one does");fx_host(1);
    fx.count=1;tick_after(500);fx.count=2;
    before=fx.lines;fx_deliver(&fx_conn[1],WL3_MO_HELLO,rc22_hello,8);
    CHECK(!fx.sends[1] && !wl3_mo_transport_ready() && fx.lines==before+1 && strstr(fx.last_line,"version 4 HELLO (this build: 5)"));
}
static void the_hello_gets_a_plain_ack(void) {
    unsigned char p[8],ack[8];int before;
    world("host: a version 5 HELLO gets a plain ACK, then state and requests flow");fx_host(1);
    before=fx.lines;mo(1,p);mo(2,ack);fx.pending[1]=1;fx_vanilla(1,4);
    fx_deliver(&fx_conn[1],WL3_MO_HELLO,p,8);
    CHECK(fx.sends[1]==1 && fx_open_holds(1,4,WL3_MO_HELLO,ack,8) && !fx.closed_n[1] && wl3_mo_transport_ready());
    CHECK(fx.lines==before+1 && strstr(fx.last_line,"connection 1 proved capability"));
    fx_deliver(&fx_conn[1],WL3_MO_HELLO,p,8);CHECK(fx.sends[1]==2 && fx.lines==before+1);
    forget_sends();fx.pending[1]=0;mo(6,p);wl3_mo_transport_broadcast(p,8);
    CHECK(fx.sends[1]==1 && plain_holds(1,WL3_MO_STATE,p));
    fx_deliver(&fx_conn[2],WL3_MO_REQUEST,request,8);CHECK(!requests);
    fx_deliver(&fx_conn[1],WL3_MO_REQUEST,request,8);CHECK(requests==1);
    fx_deliver(&fx_conn[1],WL3_MO_STATE,p,8);CHECK(!received_states);
    fx.count_fail=1;CHECK(!wl3_mo_transport_ready());fx.count_fail=0;
    fx.count=1;tick_after(500);fx.count=2;CHECK(!wl3_mo_transport_ready());
    forget_sends();wl3_mo_transport_broadcast(p,8);CHECK(!fx.sends[1]);
}

/* ---- guest ------------------------------------------------------------------------------------------------------- */
static int guest_client=1;
static void as_new_guest(const char *scenario) {world(scenario);guest_client=3-guest_client;fx_new_client(guest_client);}
static int up(void) {return guest_client;}
static void guest_registers_and_sends_two_isolated_hellos(void) {
    unsigned char p[8];int before;
    as_new_guest("guest: registers 0x7ED0-0x7ED2 on its client, sends at most two HELLOs, each ending its packet");
    before=forgotten;mo(1,p);
    tick_after(1000);CHECK(fx_ours(up(),WL3_MO_HELLO) && fx.tables[up()].n==3 && !fx.sends[up()] && forgotten==before+1);
    tick_after(499);CHECK(!fx.sends[up()]);
    fx_vanilla(up(),5);tick_after(1);
    CHECK(fx.sends[up()]==1 && fx.closed_n[up()]==1 && fx_packet_ends_with(up(),0,WL3_MO_HELLO,p,8) && fx.closed[up()][0].len==5+12);
    CHECK(strstr(fx.last_line,"isolated 2P HELLO 1/2 connection") && strstr(fx.last_line,"sent=1"));
    tick_after(1499);CHECK(fx.sends[up()]==1);
    tick_after(1);CHECK(fx.sends[up()]==2 && fx_packet_ends_with(up(),1,WL3_MO_HELLO,p,8));
    tick_after(5000);CHECK(fx.sends[up()]==2 && !wl3_mo_transport_ready());
}
static void a_busy_channel_defers_the_hello(void) {
    as_new_guest("guest: a busy channel defers the HELLO without spending an attempt");
    tick_after(1000);fx.pending[up()]=1;tick_after(500);CHECK(!fx.sends[up()]);
    tick_after(2000);CHECK(!fx.sends[up()]);
    fx.pending[up()]=0;tick_after(1);CHECK(fx.sends[up()]==1 && strstr(fx.last_line,"HELLO 1/2"));
}
static void the_guest_takes_only_the_hosts_ack_and_state(void) {
    unsigned char p[8],big[65];int before;
    as_new_guest("guest: takes only its host's version 5 ACK, then its state; requests go plain");tick_after(1000);tick_after(500);
    memset(big,'M',sizeof(big));
    mo(6,p);fx_deliver(&fx_conn[up()],WL3_MO_STATE,p,8);CHECK(!received_states);
    mo(2,p);fx_deliver(&fx_conn[3],WL3_MO_HELLO,p,8);CHECK(!wl3_mo_transport_ready());
    fx_deliver(&fx_conn[up()],WL3_MO_HELLO,big,sizeof(big));CHECK(!wl3_mo_transport_ready());
    p[2]=1;fx_deliver(&fx_conn[up()],WL3_MO_HELLO,p,8);CHECK(!wl3_mo_transport_ready());
    before=fx.lines;fx_deliver(&fx_conn[up()],WL3_MO_HELLO,rc14_ack,8);
    CHECK(!wl3_mo_transport_ready() && !wl3_mo_transport_request(request,8) && fx.lines==before);
    fx_deliver(&fx_conn[up()],WL3_MO_HELLO,rc15_ack,8);
    CHECK(!wl3_mo_transport_ready() && !wl3_mo_transport_request(request,8) && fx.lines==before);
    fx_deliver(&fx_conn[up()],WL3_MO_HELLO,rc22_ack,8);
    CHECK(!wl3_mo_transport_ready() && !wl3_mo_transport_request(request,8) && fx.lines==before);
    mo(6,p);fx_deliver(&fx_conn[up()],WL3_MO_STATE,p,8);CHECK(!received_states);
    mo(2,p);fx_deliver(&fx_conn[up()],WL3_MO_HELLO,p,8);
    CHECK(wl3_mo_transport_ready() && fx.lines==before+1 && strstr(fx.last_line,"host acknowledged"));
    mo(6,p);fx_deliver(&fx_conn[3],WL3_MO_STATE,p,8);CHECK(!received_states);
    fx_deliver(&fx_conn[up()],WL3_MO_STATE,p,8);CHECK(received_states==1);
    before=requests;fx_deliver(&fx_conn[up()],WL3_MO_REQUEST,request,8);CHECK(requests==before);
    forget_sends();CHECK(wl3_mo_transport_request(request,8) && plain_holds(up(),WL3_MO_REQUEST,request));
    tick_after(5000);CHECK(fx.sends[up()]==1);
}
static void a_rejoin_starts_the_handshake_over(void) {
    unsigned char p[8];int first,before;
    as_new_guest("guest rejoin: a new client re-registers, forgets the host's ACK and says HELLO again");first=up();
    tick_after(1000);tick_after(500);mo(2,p);fx_deliver(&fx_conn[first],WL3_MO_HELLO,p,8);CHECK(wl3_mo_transport_ready());
    before=forgotten;guest_client=3-guest_client;fx_new_client(guest_client);
    tick_after(500);
    CHECK(fx_ours(up(),WL3_MO_HELLO) && fx.tables[up()].n==3 && !wl3_mo_transport_ready() && forgotten==before+1);
    tick_after(500);mo(1,p);CHECK(fx.sends[up()]==1 && fx_packet_ends_with(up(),0,WL3_MO_HELLO,p,8));
}
static void the_vanilla_mode_unregisters_and_sends_nothing(void) {
    unsigned char p[8];
    as_new_guest("local test: the vanilla mode removes the handlers and sends nothing; off again, it registers and says HELLO");
    tick_after(1000);CHECK(fx.tables[up()].n==3);
    CHECK(wl3_mo_test_vanilla(1) && !fx.tables[up()].n && !wl3_mo_transport_ready());
    tick_after(5000);CHECK(!fx.sends[up()] && !fx.tables[up()].n);
    mo(2,p);fx_deliver(&fx_conn[up()],WL3_MO_HELLO,p,8);CHECK(!wl3_mo_transport_ready());
    CHECK(wl3_mo_test_vanilla(0));tick_after(1);CHECK(fx.tables[up()].n==3);
    tick_after(500);mo(1,p);CHECK(fx.sends[up()]==1 && fx_packet_ends_with(up(),0,WL3_MO_HELLO,p,8));
    fx_new_client(up());fx_foreign_holder(up(),WL3_MO_STATE);
    CHECK(wl3_mo_test_vanilla(1) && fx_handler(up(),WL3_MO_STATE)==&fx_foreign);
    CHECK(wl3_mo_test_vanilla(0));
}
static void three_player_sessions_use_the_registry(void) {
    unsigned char p[8];int r0=requests,s0=received_states;
    world("3P: the registry");max_fixture=3;
    CHECK(post3() && registered==2 && wl3_mo_transport_ready());
    CHECK(wl3_mo_transport_request(request,8) && registry_sends==1);
    mo(6,p);wl3_mo_transport_broadcast(p,8);CHECK(registry_broadcasts==1 && !fx.sends[1]);
    request3(&fx_conn[1],request,8);CHECK(requests==r0+1);
    sender_fixture=0;mo(6,p);state3(&fx_conn[1],p,8);CHECK(received_states==s0+1);sender_fixture=1;
}
/* Last: a collision keeps the 2P options off for the process. One tick after it, the line has been written once. */
static void a_foreign_handler_is_a_collision(void) {
    unsigned char p[8];int before;
    as_new_guest("collision: a foreign handler on 0x7ED1 keeps the 2P options off");fx_foreign_holder(up(),WL3_MO_STATE);
    before=fx.lines;tick_after(1000);
    CHECK(fx.lines==before+1 && strstr(fx.last_line,"2P handler collision") && fx_handler(up(),WL3_MO_STATE)==&fx_foreign && !fx_handler(up(),WL3_MO_HELLO));
    tick_after(400);CHECK(!fx.sends[up()] && !wl3_mo_transport_ready());
    mo(2,p);fx_deliver(&fx_conn[up()],WL3_MO_HELLO,p,8);CHECK(!wl3_mo_transport_ready());
}

static void the_collision_line_is_written_once(void) {
    int before=fx.lines,k;
    for(k=0;k<10;++k)tick_after(MO_REGISTER_CHECK_MS);
    CHECK(fx.lines==before);
}

static void a_refused_registration_says_no_hello(void) {
    as_new_guest("guest: a refused registration says no HELLO and isn't ready");fx.refuse_register=1;
    tick_after(MO_REGISTER_CHECK_MS);tick_after(MO_HELLO_DELAY_MS);tick_after(MO_HELLO_RETRY_MS);
    CHECK(!fx.tables[up()].n && !fx.sends[up()] && !wl3_mo_transport_ready() && !wl3_mo_transport_request(request,8));
    fx.refuse_register=0;tick_after(MO_REGISTER_CHECK_MS);CHECK(fx.tables[up()].n==3 && fx.sends[up()]==1 && strstr(fx.last_line,"HELLO 1/2"));
}

int main(int argc,char **argv){
    unsigned char p[8];int refused=argc>1 && !strcmp(argv[argc-1],"--refused");
    if(argc>1 && !refused)fx_transcript_open(argv[1]);
    CHECK(wl3_mo_transport_init());
    CHECK(mo(1,p)==1 && p[2]==5 && !p[4]);
    if(refused) {
        a_refused_registration_says_no_hello();
        puts("PASS mod_options transport refused registration: no HELLO and not ready until the handlers are registered");
        if(errors){printf("mod_options_transport tests: %d failures of %d checks\n",errors,checks);return 1;}
        printf("PASS mod_options_transport: %d checks\n",checks);return 0;
    }
    host_registers_three_ids();
    a_guest_is_capable_only_after_its_hello();
    a_version_2_hello_is_logged_once_per_connection();
    an_rc15_hello_stays_incapable();
    an_rc22_hello_stays_incapable();
    the_hello_gets_a_plain_ack();
    puts("PASS mod_options transport 2P host: three ids on NetworkServer, a guest capable only after its version 5 HELLO "
         "(answered with a plain ACK), a version 2 HELLO logged once per guest connection, rc15 version 3 and rc22 version 4 "
         "HELLOs left incapable with their lines, state only to capable guests, "
         "requests only from them, fail-closed connection count (ReadOnlyCollection)");
    guest_registers_and_sends_two_isolated_hellos();
    a_busy_channel_defers_the_hello();
    the_guest_takes_only_the_hosts_ack_and_state();
    a_rejoin_starts_the_handshake_over();
    the_vanilla_mode_unregisters_and_sends_nothing();
    puts("PASS mod_options transport 2P guest: three ids on its client, at most two HELLOs, each ending its packet, a busy "
         "channel spending none, only its host's version 5 ACK (an rc14, rc15 or rc22 ACK leaves it incapable without a line), state only "
         "after it, plain requests; a rejoin starts over; the vanilla mode removes only its own handlers");
    three_player_sessions_use_the_registry();
    a_foreign_handler_is_a_collision();
    puts("PASS mod_options transport: 3P registry; a foreign handler is a collision that keeps 2P options off");
    /* The checks below stay out of the transcript, which is compared line for line with builds that predate them. */
    if(fx_out)fclose(fx_out);
    fx_out=NULL;
    the_collision_line_is_written_once();
    puts("PASS mod_options transport: the collision line is written once, not at every registration check");
    if(errors){printf("mod_options_transport tests: %d failures of %d checks\n",errors,checks);return 1;}
    printf("PASS mod_options_transport: %d checks\n",checks);return 0;
}
