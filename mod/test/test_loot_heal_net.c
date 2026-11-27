/* loot_heal_net.c, the loot-claim drop (0x7EA5) and doctor revive (0x7EA6) transport, on the UNET fixture
 * (unet_fixture.h) and through its public functions, its post-init and its UNetStaticUpdate tick only: one id per
 * side, plain frames only to peers mod options found capable, the receive gates and their lines, a rejoin, the 3P
 * registry path and a collision. The frames are pinned byte for byte. --refused: a RegisterHandler that adds nothing. */
#include <windows.h>
static DWORD now_fixture=0x20000u;
static DWORD fixture_tick(void){return now_fixture;}
#define GetTickCount fixture_tick
#include "../src/features/loot_heal_net.c"
#include "unet_fixture.h"

static int errors,checks;
#define CHECK(x) do { ++checks; if(!(x)) {printf("FAIL loot_heal_net line %d: %s\n",__LINE__,#x); ++errors;} } while(0)

static int max_fixture=2,peer_fixture=1,local_fixture=0,drops,revives,revive_sender=-9,registry_sends,registry_broadcasts,sender_fixture;
static size_t drop_len,revive_len;
int wl3_feature_active(const wl3_feature *f){(void)f;return 1;}
int wl3_max_players(void){return max_fixture;}
int wl3_mo_peer_capable(void){return peer_fixture;}
int wl3_local_faction(void){return local_fixture;}
bool wl3_is_guest_faction(int f){return f==1 || f==232;}
int wl3_netmsg_register(uint16_t id,wl3_netmsg_handler h,unsigned flags){CHECK(h && ((id==WL3_LOOT_DROP_TYPE && flags==WL3_NETMSG_HOST_TO_CLIENT)||(id==WL3_HEAL_REVIVE_TYPE && flags==WL3_NETMSG_CLIENT_TO_HOST)));return 1;}
int wl3_netmsg_send_to_server(uint16_t id,const void *p,size_t n){(void)p;CHECK(id==WL3_HEAL_REVIVE_TYPE && n==8);++registry_sends;return 1;}
int wl3_netmsg_broadcast_to_clients(uint16_t id,const void *p,size_t n,void *except){(void)p;(void)n;CHECK(id==WL3_LOOT_DROP_TYPE && !except);++registry_broadcasts;return 1;}
int wl3_netmsg_sender_faction(void *c){(void)c;return sender_fixture;}
static void on_drop(const unsigned char *p,size_t n){(void)p;++drops;drop_len=n;}
static void on_revive(int sender,const unsigned char *p,size_t n){(void)p;++revives;revive_sender=sender;revive_len=n;}
static void no_original(const MethodInfo *m){(void)m;}

static unsigned char drop_wire[29],revive_wire[8];
static void world(const char *scenario) {fx_reset();fx_scenario(scenario);max_fixture=2;peer_fixture=1;local_fixture=0;}
static void tick_after(DWORD ms) {now_fixture+=ms;tick_detour(NULL);}
static void forget_sends(void) {int i;for(i=0;i<FX_CONNS;++i){fx.sends[i]=0;fx.closed_n[i]=0;memset(&fx.open[i],0,sizeof(fx.open[i]));}}

/* ---- host -------------------------------------------------------------------------------------------------------- */
static void host_registers_and_sends_plain_drops(void) {
    int mark;
    world("host: registers 0x7EA6 on NetworkServer, once, and sends drops plain to every guest");fx_host(2);
    mark=fx.lines;tick_after(500);
    CHECK(fx_ours(0,WL3_HEAL_REVIVE_TYPE) && fx.tables[0].n==1 && fx.lines==mark+1 && strstr(fx.last_line,"0x7EA6 registered on NetworkServer"));
    CHECK(wl3_lh_mode()==2 && wl3_lh_all_ready() && wl3_lh_peer_ready(1) && !wl3_lh_peer_ready(232) && !wl3_lh_host_ready());
    tick_after(100);tick_after(400);CHECK(fx.tables[0].n==1 && fx.lines==mark+1);
    fx_restart_server();tick_after(500);CHECK(fx_ours(0,WL3_HEAL_REVIVE_TYPE) && fx.lines==mark+1);
    fx.pending[1]=2;fx_vanilla(1,3);
    CHECK(wl3_lh_send_drop(1,drop_wire,sizeof(drop_wire))==1);
    CHECK(fx_open_holds(1,3,WL3_LOOT_DROP_TYPE,drop_wire,sizeof(drop_wire)) && fx_open_holds(2,0,WL3_LOOT_DROP_TYPE,drop_wire,sizeof(drop_wire)));
    CHECK(!fx.sends[0] && !fx.closed_n[1] && !fx.closed_n[2]);
    forget_sends();
    CHECK(!wl3_lh_send_drop(232,drop_wire,sizeof(drop_wire)) && !wl3_lh_send_drop(1,drop_wire,0) && !fx.sends[1]);
    { static unsigned char big[513];CHECK(!wl3_lh_send_drop(1,big,sizeof(big)) && wl3_lh_send_drop(1,big,512)==1 && fx.open[1].len==516 && fx.open[1].bytes[1]==2); }
    forget_sends();peer_fixture=0;CHECK(!wl3_lh_send_drop(1,drop_wire,sizeof(drop_wire)) && !wl3_lh_all_ready() && !fx.sends[1]);peer_fixture=1;
    fx.send_fails=1;CHECK(!wl3_lh_send_drop(1,drop_wire,sizeof(drop_wire)));fx.send_fails=0;
    CHECK(!wl3_lh_send_revive(revive_wire,sizeof(revive_wire)));
}
static void host_takes_revives_only_from_a_ready_member(void) {
    int n,mark;
    world("host: a revive request reaches the handler only from a member guest while every guest is ready");fx_host(1);tick_after(500);
    n=revives;fx_deliver(&fx_conn[1],WL3_HEAL_REVIVE_TYPE,revive_wire,sizeof(revive_wire));
    CHECK(revives==n+1 && revive_sender==1 && revive_len==sizeof(revive_wire));
    mark=fx.lines;fx_deliver(&fx_conn[2],WL3_HEAL_REVIVE_TYPE,revive_wire,sizeof(revive_wire));
    CHECK(revives==n+1 && fx.lines==mark+1 && strstr(fx.last_line,"2P revive request ignored: guest not ready (2, 8)"));
    fx_deliver(&fx_conn[0],WL3_HEAL_REVIVE_TYPE,revive_wire,sizeof(revive_wire));CHECK(revives==n+1 && fx.lines==mark+2);
    peer_fixture=0;fx_deliver(&fx_conn[1],WL3_HEAL_REVIVE_TYPE,revive_wire,sizeof(revive_wire));CHECK(revives==n+1 && fx.lines==mark+3);peer_fixture=1;
    fx_deliver(&fx_conn[1],WL3_HEAL_REVIVE_TYPE,revive_wire,0);CHECK(revives==n+1 && fx.lines==mark+3);
    { static unsigned char big[513];fx_deliver(&fx_conn[1],WL3_HEAL_REVIVE_TYPE,big,sizeof(big));CHECK(revives==n+1);
      fx_deliver(&fx_conn[1],WL3_HEAL_REVIVE_TYPE,big,512);CHECK(revives==n+2 && revive_len==512); }
    fx_deliver_at(&fx_conn[1],WL3_HEAL_REVIVE_TYPE,revive_wire,sizeof(revive_wire),9);fx_deliver_empty_reader(&fx_conn[1],WL3_HEAL_REVIVE_TYPE);CHECK(revives==n+2);
    max_fixture=3;fx_deliver(&fx_conn[1],WL3_HEAL_REVIVE_TYPE,revive_wire,sizeof(revive_wire));CHECK(revives==n+2);max_fixture=2;
    fx_deliver(&fx_conn[1],WL3_LOOT_DROP_TYPE,drop_wire,sizeof(drop_wire));CHECK(fx.unknown==1 && !drops);
}

/* ---- guest ------------------------------------------------------------------------------------------------------- */
static int guest_client=1;
static void as_new_guest(const char *scenario) {world(scenario);local_fixture=1;guest_client=3-guest_client;fx_new_client(guest_client);}
static int up(void) {return guest_client;}
static void guest_registers_and_sends_plain_revives(void) {
    int mark;
    as_new_guest("guest: registers 0x7EA5 on its client and sends revive requests plain to the host");
    CHECK(!wl3_lh_host_ready());
    mark=fx.lines;tick_after(500);
    CHECK(fx_ours(up(),WL3_LOOT_DROP_TYPE) && fx.tables[up()].n==1 && fx.lines==mark+1 && strstr(fx.last_line,"0x7EA5 registered on NetworkClient"));
    CHECK(wl3_lh_host_ready() && !wl3_lh_all_ready() && !wl3_lh_peer_ready(1));
    fx.pending[up()]=1;fx_vanilla(up(),2);
    CHECK(wl3_lh_send_revive(revive_wire,sizeof(revive_wire))==1 && fx_open_holds(up(),2,WL3_HEAL_REVIVE_TYPE,revive_wire,sizeof(revive_wire)) && !fx.closed_n[up()]);
    CHECK(!wl3_lh_send_drop(1,drop_wire,sizeof(drop_wire)));
    peer_fixture=0;CHECK(!wl3_lh_host_ready() && !wl3_lh_send_revive(revive_wire,sizeof(revive_wire)));peer_fixture=1;
    tick_after(500);CHECK(fx.lines==mark+1);
}
static void guest_takes_drops_only_from_a_ready_host(void) {
    int n,mark;
    as_new_guest("guest: a drop reaches the handler only from its upstream while the host is ready");tick_after(500);
    n=drops;fx_deliver(&fx_conn[up()],WL3_LOOT_DROP_TYPE,drop_wire,sizeof(drop_wire));CHECK(drops==n+1 && drop_len==sizeof(drop_wire));
    mark=fx.lines;fx_deliver(&fx_conn[3],WL3_LOOT_DROP_TYPE,drop_wire,sizeof(drop_wire));
    CHECK(drops==n+1 && fx.lines==mark+1 && strstr(fx.last_line,"2P drop ignored: not from a ready host (0, 29)"));
    peer_fixture=0;fx_deliver(&fx_conn[up()],WL3_LOOT_DROP_TYPE,drop_wire,sizeof(drop_wire));CHECK(drops==n+1 && fx.lines==mark+2);peer_fixture=1;
    fx_deliver(&fx_conn[up()],WL3_HEAL_REVIVE_TYPE,revive_wire,sizeof(revive_wire));CHECK(fx.unknown==1);
}
static void a_rejoin_registers_on_the_new_client(void) {
    int mark;
    as_new_guest("guest rejoin: a new client gets the handler and its line again");tick_after(500);
    guest_client=3-guest_client;fx_new_client(guest_client);
    mark=fx.lines;tick_after(500);
    CHECK(fx_ours(up(),WL3_LOOT_DROP_TYPE) && fx.lines==mark+1 && strstr(fx.last_line,"registered on NetworkClient") && wl3_lh_host_ready());
    fx_drop_client();tick_after(500);CHECK(!wl3_lh_host_ready());fx_guest(up());tick_after(500);CHECK(wl3_lh_host_ready() && fx.lines==mark+2);
}
static void three_player_sessions_use_the_registry(void) {
    int d=drops,r=revives;
    world("3P: the registry");max_fixture=3;
    CHECK(post3() && wl3_lh_mode()==3 && wl3_lh_peer_ready(232) && wl3_lh_all_ready());
    CHECK(wl3_lh_send_drop(1,drop_wire,sizeof(drop_wire))==1 && registry_broadcasts==1);
    local_fixture=1;CHECK(wl3_lh_host_ready() && wl3_lh_send_revive(revive_wire,sizeof(revive_wire)) && registry_sends==1);
    sender_fixture=0;drop3(&fx_conn[1],drop_wire,sizeof(drop_wire));CHECK(drops==d+1);
    local_fixture=0;sender_fixture=232;revive3(&fx_conn[2],revive_wire,sizeof(revive_wire));CHECK(revives==r+1 && revive_sender==232);
    CHECK(!fx.sends[1] && !fx.sends[2]);
}
/* Last: a collision keeps the 2P transport off for the process. */
static void a_foreign_handler_is_a_collision(void) {
    int mark;
    as_new_guest("collision: a foreign handler on 0x7EA5 keeps the 2P transport off");fx_foreign_holder(up(),WL3_LOOT_DROP_TYPE);
    mark=fx.lines;tick_after(500);
    CHECK(fx.lines==mark+1 && strstr(fx.last_line,"0x7EA5 already owned by another handler") && wl3_lh_mode()==0 && !wl3_lh_host_ready());
    tick_after(500);CHECK(fx.lines==mark+1 && fx_handler(up(),WL3_LOOT_DROP_TYPE)==&fx_foreign);
    fx_deliver(&fx_conn[up()],WL3_LOOT_DROP_TYPE,drop_wire,sizeof(drop_wire));
}
static void a_later_client_takes_the_handler_and_drops(void) {
    int d=drops,mark;
    guest_client=3-guest_client;fx_new_client(guest_client);
    mark=fx.lines;tick_after(LOOT_REGISTER_CHECK_MS);
    CHECK(fx_ours(up(),WL3_LOOT_DROP_TYPE) && fx.lines==mark && wl3_lh_mode()==0 && !wl3_lh_host_ready());
    fx_deliver(&fx_conn[up()],WL3_LOOT_DROP_TYPE,drop_wire,sizeof(drop_wire));
    CHECK(drops==d && !fx.unknown && !fx.sends[up()]);
}
static void a_refused_registration_keeps_the_transport_off(void) {
    as_new_guest("guest: a refused registration leaves the transport off");fx.refuse_register=1;tick_after(LOOT_REGISTER_CHECK_MS);
    CHECK(!fx_handler(up(),WL3_LOOT_DROP_TYPE) && !wl3_lh_host_ready() && !wl3_lh_send_revive(revive_wire,sizeof(revive_wire)) && !fx.sends[up()]);
    world("host: a refused registration leaves the transport off");fx_host(1);fx.refuse_register=1;tick_after(LOOT_REGISTER_CHECK_MS);
    CHECK(!fx_handler(0,WL3_HEAL_REVIVE_TYPE) && !wl3_lh_all_ready() && !wl3_lh_send_drop(1,drop_wire,sizeof(drop_wire)) && !fx.sends[1]);
}

int main(int argc,char **argv) {
    size_t i;int mark,refused=argc>1 && !strcmp(argv[argc-1],"--refused");
    if(argc>1 && !refused)fx_transcript_open(argv[1]);
    for(i=0;i<sizeof(drop_wire);++i)drop_wire[i]=(unsigned char)(0x20+i);
    for(i=0;i<sizeof(revive_wire);++i)revive_wire[i]=(unsigned char)(0x70+i);
    wl3_lh_bind_drop(on_drop);wl3_lh_bind_revive(on_revive);tick_original=no_original;
    CHECK(wl3_lh_mode()==0);
    mark=fx.lines;CHECK(post2() && fx.lines==mark+1 && strstr(fx.last_line,"loot_heal_2p ready"));
    if(refused) {
        a_refused_registration_keeps_the_transport_off();
        puts("PASS loot_heal_net refused registration: no handler, not ready, nothing sent, on either side");
    } else {
        host_registers_and_sends_plain_drops();
        host_takes_revives_only_from_a_ready_member();
        puts("PASS loot_heal_net 2P host: 0x7EA6 on NetworkServer with one line, drops plain to every guest while every guest "
             "is capable (1-512 bytes), revive requests only from a member guest while ready, the others logged");
        guest_registers_and_sends_plain_revives();
        guest_takes_drops_only_from_a_ready_host();
        a_rejoin_registers_on_the_new_client();
        puts("PASS loot_heal_net 2P guest: 0x7EA5 on its client with one line per client, revive requests plain to a capable "
             "host, drops only from its upstream, the others logged");
        three_player_sessions_use_the_registry();
        a_foreign_handler_is_a_collision();
        puts("PASS loot_heal_net: 3P registry; a foreign handler is a collision with one line");
        /* The checks below stay out of the transcript, which is compared line for line with builds that predate them. */
        if(fx_out)fclose(fx_out);
        fx_out=NULL;
        a_later_client_takes_the_handler_and_drops();
        puts("PASS loot_heal_net after a collision: a clean later client gets the handler, which drops what arrives, with the transport off");
    }
    if(errors){printf("loot_heal_net tests: %d failures of %d checks\n",errors,checks);return 1;}
    printf("PASS loot_heal_net: %d checks\n",checks);return 0;
}
