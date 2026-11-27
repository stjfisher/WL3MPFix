/* two_way_los_net.c, the fight message transport, on the UNET fixture (unet_fixture.h) and through its public
 * functions only: the guest's receive gates, handler registration and collision, the guest's proof and the host's
 * proven connections, the host's broadcast filter, isolated sends (only into an empty reliable channel 0, flushed so
 * they end their packet), a rejoin, and the 3P registry path. The frames are pinned byte for byte. A collision is
 * sticky for the process, so the guest's is its own run (--guest-collision), as is a refused registration (--refused). */
#include "../src/features/two_way_los_net.c"
#include "../src/features/two_way_los_logic.c"
#include "unet_fixture.h"

static int errors,checks;
#define CHECK(x) do { ++checks; if(!(x)) {printf("FAIL two_way_los_net line %d: %s\n",__LINE__,#x); ++errors;} } while(0)

static int max_fixture=2,peer_fixture=1,feature3_fixture=1,sender_fixture,received,registry_broadcasts,registry_registered;
static unsigned char received_payload[64];static size_t received_len;
static uint64_t now_fixture=1000;
int wl3_feature_active(const wl3_feature *f) {return f==&two_way_los_3p?feature3_fixture:1;}
int wl3_max_players(void) {return max_fixture;}
int wl3_mo_peer_capable(void) {return peer_fixture;}
int wl3_netmsg_register(uint16_t id,wl3_netmsg_handler h,unsigned flags) {
    CHECK(id==WL3_LOS_FIGHT_TYPE && h && flags==WL3_NETMSG_HOST_TO_CLIENT);++registry_registered;return 1;
}
int wl3_netmsg_broadcast_to_clients(uint16_t id,const void *p,size_t n,void *except) {
    (void)p;CHECK(id==WL3_LOS_FIGHT_TYPE && n==WL3_LOS_MESSAGE_SIZE && !except);++registry_broadcasts;return 1;
}
int wl3_netmsg_sender_faction(void *c) {(void)c;return sender_fixture;}
static void on_fight(const unsigned char *p,size_t n) {++received;received_len=n;memcpy(received_payload,p,n<64?n:64);}

static void world(const char *scenario) {
    fx_reset();fx_scenario(scenario);
    max_fixture=2;peer_fixture=1;feature3_fixture=1;sender_fixture=0;received=0;registry_broadcasts=0;
}
/* A guest on a client of its own, so its proof starts afresh: each scenario is a new client (a rejoin). */
static int guest_client=1;
static void as_new_guest(const char *scenario) {world(scenario);guest_client=3-guest_client;fx_new_client(guest_client);}
static int up(void) {return guest_client;}
static int proofs_sent(void) {return fx.sends[up()];}
static int proof_ends_packet(size_t k) {unsigned char p[WL3_LOS_PROOF_SIZE];wl3_los_encode_proof(p);return fx_packet_ends_with(up(),k,WL3_LOS_PROOF_TYPE,p,sizeof(p));}
static void deliver_to_guest(int from,uint16_t type,const unsigned char *p,size_t n) {fx_deliver(&fx_conn[from],type,p,n);}
static uint64_t spend_every_attempt(void) {
    uint64_t t=now_fixture;unsigned k;
    for(k=0;k<WL3_LOS_PROOF_ATTEMPTS;++k){wl3_los_net_tick(t);t+=wl3_los_proof_wait_ms(k+1);}
    return t;
}

/* ---- guest ----------------------------------------------------------------------------------------------------- */
static void guest_registers_its_handler_and_is_ready(void) {
    as_new_guest("guest: registers its handler and is ready");
    CHECK(wl3_los_net_status()==WL3_LOS_NET_HANDLER_NOT_REGISTERED);
    peer_fixture=0;wl3_los_net_tick(now_fixture);
    CHECK(fx_ours(up(),WL3_LOS_FIGHT_TYPE) && !fx_handler(up(),WL3_LOS_PROOF_TYPE) && wl3_los_net_status()==WL3_LOS_NET_READY);
    CHECK(strstr(fx.last_line,"0x7EA7 registered on NetworkClient"));
    wl3_los_net_tick(now_fixture);CHECK(fx.tables[up()].n==1 && !fx.sends[up()]);
}
static void guest_accepts_only_the_hosts_fight_message(void) {
    unsigned char p[WL3_LOS_MESSAGE_SIZE],big[65],proof[WL3_LOS_PROOF_SIZE];
    as_new_guest("guest: accepts only the host's fight message");wl3_los_net_tick(now_fixture);
    wl3_los_encode(p,501,WL3_LOS_AND);memset(big,'L',sizeof(big));wl3_los_encode_proof(proof);
    deliver_to_guest(up(),WL3_LOS_FIGHT_TYPE+1,p,sizeof(p));CHECK(!received && fx.unknown==1);
    deliver_to_guest(up(),WL3_LOS_PROOF_TYPE,proof,sizeof(proof));CHECK(!received && fx.unknown==2);
    deliver_to_guest(3,WL3_LOS_FIGHT_TYPE,p,sizeof(p));CHECK(!received);
    peer_fixture=0;deliver_to_guest(up(),WL3_LOS_FIGHT_TYPE,p,sizeof(p));CHECK(!received);peer_fixture=1;
    deliver_to_guest(up(),WL3_LOS_FIGHT_TYPE,p,0);CHECK(!received);
    deliver_to_guest(up(),WL3_LOS_FIGHT_TYPE,big,sizeof(big));CHECK(!received);
    fx_deliver_at(&fx_conn[up()],WL3_LOS_FIGHT_TYPE,p,sizeof(p),(uint32_t)sizeof(p)+1);CHECK(!received);
    fx_deliver_empty_reader(&fx_conn[up()],WL3_LOS_FIGHT_TYPE);CHECK(!received);
    max_fixture=3;deliver_to_guest(up(),WL3_LOS_FIGHT_TYPE,p,sizeof(p));CHECK(!received);max_fixture=2;
    deliver_to_guest(up(),WL3_LOS_FIGHT_TYPE,p,sizeof(p));
    CHECK(received==1 && received_len==sizeof(p) && !memcmp(received_payload,p,sizeof(p)));
    fx_deliver_at(&fx_conn[up()],WL3_LOS_FIGHT_TYPE,big,sizeof(big),(uint32_t)(sizeof(big)-sizeof(p)));
    CHECK(received==2 && received_len==sizeof(p));
}
static void the_ack_round_trips_and_differs_from_the_other_frames(void) {
    unsigned char ack[WL3_LOS_ACK_SIZE],bad[WL3_LOS_ACK_SIZE],proof[WL3_LOS_PROOF_SIZE],fight[WL3_LOS_MESSAGE_SIZE];size_t i;
    wl3_los_encode_ack(ack);
    CHECK(wl3_los_decode_ack(ack,sizeof(ack)) && !wl3_los_decode_ack(ack,sizeof(ack)-1) && !wl3_los_decode_ack(NULL,sizeof(ack)));
    for(i=0;i<sizeof(ack);++i){memcpy(bad,ack,sizeof(bad));bad[i]^=0x40;CHECK(!wl3_los_decode_ack(bad,sizeof(bad)));}
    wl3_los_encode_proof(proof);wl3_los_encode(fight,501,WL3_LOS_OR);
    CHECK(!wl3_los_decode_ack(proof,sizeof(proof)) && !wl3_los_decode_proof(ack,sizeof(ack)) && !wl3_los_decode_ack(fight,sizeof(fight)));
    CHECK(!wl3_los_decode(ack,sizeof(ack),NULL,NULL));
}
static void the_proof_waits_for_the_hosts_ack_of_its_hello(void) {
    as_new_guest("guest: the proof waits for the host's ACK of its HELLO, then ends a packet");peer_fixture=0;
    wl3_los_net_tick(now_fixture);CHECK(fx_ours(up(),WL3_LOS_FIGHT_TYPE) && !proofs_sent());
    peer_fixture=1;fx_vanilla(up(),6);wl3_los_net_tick(now_fixture);
    CHECK(proofs_sent()==1 && fx.closed_n[up()]==1 && proof_ends_packet(0) && fx.closed[up()][0].len==6+4+WL3_LOS_PROOF_SIZE);
    CHECK(!fx.open[up()].len && !fx.other_channel && strstr(fx.last_line,"attempt 1 of"));
}
static void a_busy_channel_delays_the_proof_without_spending_an_attempt(void) {
    as_new_guest("guest: a busy channel delays the proof without spending an attempt");fx.pending[up()]=1;
    wl3_los_net_tick(now_fixture);CHECK(!proofs_sent());
    fx.pending[up()]=0;wl3_los_net_tick(now_fixture);
    CHECK(proofs_sent()==1 && proof_ends_packet(0) && strstr(fx.last_line,"attempt 1 of"));
}
static void the_proof_is_resent_on_the_named_backoff(void) {
    uint64_t t=now_fixture,wait=WL3_LOS_PROOF_BACKOFF_FIRST_MS;unsigned k;
    as_new_guest("guest: the proof is resent on the named backoff");wl3_los_net_tick(t);CHECK(proofs_sent()==1);
    for(k=1;k<WL3_LOS_PROOF_ATTEMPTS;++k) {
        CHECK(wl3_los_proof_wait_ms(k)==wait);
        wl3_los_net_tick(t+wait-1);CHECK(proofs_sent()==(int)k);
        t+=wait;wl3_los_net_tick(t);CHECK(proofs_sent()==(int)k+1 && proof_ends_packet(k));
        wait=wait*2<WL3_LOS_PROOF_BACKOFF_CAP_MS?wait*2:WL3_LOS_PROOF_BACKOFF_CAP_MS;
    }
    CHECK(wl3_los_proof_wait_ms(WL3_LOS_PROOF_ATTEMPTS)==wait && wl3_los_proof_wait_ms(1000)==WL3_LOS_PROOF_BACKOFF_CAP_MS);
}
static void the_proof_stops_at_the_cap_with_one_line(void) {
    uint64_t t;int mark;
    as_new_guest("guest: the proof stops at the cap with one line");t=spend_every_attempt();
    CHECK(proofs_sent()==WL3_LOS_PROOF_ATTEMPTS);
    mark=fx.lines;wl3_los_net_tick(t-1);CHECK(fx.lines==mark);
    wl3_los_net_tick(t);CHECK(proofs_sent()==WL3_LOS_PROOF_ATTEMPTS && fx.lines==mark+1 && strstr(fx.last_line,"unanswered"));
    wl3_los_net_tick(t+WL3_LOS_PROOF_BACKOFF_CAP_MS);CHECK(proofs_sent()==WL3_LOS_PROOF_ATTEMPTS && fx.lines==mark+1);
}
static void the_hosts_ack_stops_the_proof(void) {
    unsigned char ack[WL3_LOS_ACK_SIZE];int mark;
    as_new_guest("guest: the host's acknowledgement stops the proof");wl3_los_net_tick(now_fixture);wl3_los_encode_ack(ack);
    mark=fx.lines;deliver_to_guest(up(),WL3_LOS_FIGHT_TYPE,ack,sizeof(ack));
    CHECK(fx.lines==mark+1 && strstr(fx.last_line,"acknowledged") && !received);
    deliver_to_guest(up(),WL3_LOS_FIGHT_TYPE,ack,sizeof(ack));CHECK(fx.lines==mark+1 && !received);
    (void)spend_every_attempt();wl3_los_net_tick(now_fixture+WL3_LOS_PROOF_ATTEMPTS*WL3_LOS_PROOF_BACKOFF_CAP_MS);
    CHECK(proofs_sent()==1 && fx.lines==mark+1);
}
static void only_the_upstream_connection_can_ack(void) {
    unsigned char ack[WL3_LOS_ACK_SIZE];
    as_new_guest("guest: only the upstream connection can acknowledge");wl3_los_net_tick(now_fixture);wl3_los_encode_ack(ack);
    deliver_to_guest(3,WL3_LOS_FIGHT_TYPE,ack,sizeof(ack));
    peer_fixture=0;deliver_to_guest(up(),WL3_LOS_FIGHT_TYPE,ack,sizeof(ack));peer_fixture=1;
    deliver_to_guest(up(),WL3_LOS_PROOF_TYPE,ack,sizeof(ack));
    wl3_los_net_tick(now_fixture+wl3_los_proof_wait_ms(1));
    CHECK(proofs_sent()==2 && !received);
}
static void a_new_client_starts_the_proof_over(void) {
    unsigned char ack[WL3_LOS_ACK_SIZE];uint64_t t;int first;
    as_new_guest("guest rejoin: a new client re-registers and starts the proof over");first=up();
    t=spend_every_attempt();wl3_los_net_tick(t);CHECK(fx.sends[first]==WL3_LOS_PROOF_ATTEMPTS);
    guest_client=3-guest_client;fx_new_client(guest_client);
    wl3_los_net_tick(t);CHECK(fx_ours(up(),WL3_LOS_FIGHT_TYPE) && proofs_sent()==1 && strstr(fx.last_line,"attempt 1 of"));
    wl3_los_encode_ack(ack);deliver_to_guest(up(),WL3_LOS_FIGHT_TYPE,ack,sizeof(ack));
    guest_client=3-guest_client;fx_new_client(guest_client);fx.sends[up()]=0;
    wl3_los_net_tick(t);CHECK(proofs_sent()==1);
}

/* ---- host -------------------------------------------------------------------------------------------------------- */
static void as_host(const char *scenario,int guests) {world(scenario);fx_host(guests);fx.count=1;wl3_los_net_tick(now_fixture);fx.count=1+guests;}
static void proof_from(int conn) {
    unsigned char proof[WL3_LOS_PROOF_SIZE];int sent=fx.sends[conn];
    wl3_los_encode_proof(proof);fx_deliver(&fx_conn[conn],WL3_LOS_PROOF_TYPE,proof,sizeof(proof));
    CHECK(fx.sends[conn]==sent+1);
}
static void forget_sends(void) {int i;for(i=0;i<FX_CONNS;++i){fx.sends[i]=0;fx.closed_n[i]=0;}}
static void host_registers_the_proof_handler(void) {
    world("host: registers the proof handler on NetworkServer");fx_restart_server();memset(&fx.tables[1],0,sizeof(fx.tables[1]));fx_host(1);
    wl3_los_net_tick(now_fixture);
    CHECK(fx_ours(0,WL3_LOS_PROOF_TYPE) && fx.tables[0].n==1 && !fx_handler(1,WL3_LOS_FIGHT_TYPE) && strstr(fx.last_line,"NetworkServer"));
    wl3_los_net_tick(now_fixture);CHECK(fx.tables[0].n==1);
}
static void host_accepts_a_proof_only_from_a_guest_connection(void) {
    unsigned char proof[WL3_LOS_PROOF_SIZE],bad[WL3_LOS_PROOF_SIZE],fight[WL3_LOS_MESSAGE_SIZE];
    as_host("host: takes a proof only from a guest connection",1);wl3_los_encode_proof(proof);memcpy(bad,proof,sizeof(bad));bad[2]=2;
    wl3_los_encode(fight,501,WL3_LOS_OR);
    fx_deliver(&fx_conn[0],WL3_LOS_PROOF_TYPE,proof,sizeof(proof));CHECK(!fx.sends[0]);
    fx_deliver(&fx_conn[2],WL3_LOS_PROOF_TYPE,proof,sizeof(proof));CHECK(!fx.sends[2]);
    fx_deliver(&fx_conn[1],WL3_LOS_PROOF_TYPE,bad,sizeof(bad));CHECK(!fx.sends[1]);
    fx_deliver(&fx_conn[1],WL3_LOS_PROOF_TYPE,proof,sizeof(proof)-1);CHECK(!fx.sends[1]);
    fx_deliver(&fx_conn[1],WL3_LOS_FIGHT_TYPE,proof,sizeof(proof));CHECK(!fx.sends[1] && fx.unknown==1);
    CHECK(wl3_los_net_status()==WL3_LOS_NET_GUEST_UNPROVEN && !wl3_los_net_owed());
    wl3_los_net_broadcast(fight,sizeof(fight));CHECK(!fx.sends[1]);
    proof_from(1);CHECK(strstr(fx.last_line,"connection 1 proved") && wl3_los_net_status()==WL3_LOS_NET_READY);
}
static void host_acknowledges_every_accepted_proof(void) {
    unsigned char ack[WL3_LOS_ACK_SIZE];int mark;
    as_host("host: acknowledges every proof it takes, isolated, on 0x7EA7",1);wl3_los_encode_ack(ack);
    mark=fx.lines;fx_vanilla(1,9);proof_from(1);proof_from(1);
    CHECK(fx.closed_n[1]==2 && fx_packet_ends_with(1,0,WL3_LOS_FIGHT_TYPE,ack,sizeof(ack)) && fx.closed[1][0].len==9+4+WL3_LOS_ACK_SIZE);
    CHECK(fx_packet_ends_with(1,1,WL3_LOS_FIGHT_TYPE,ack,sizeof(ack)) && fx.closed[1][1].len==4+WL3_LOS_ACK_SIZE && fx.lines==mark+1);
}
static void host_is_ready_only_when_every_guest_has_proved(void) {
    as_host("host: ready only once every connected guest has proved",2);
    CHECK(wl3_los_net_status()==WL3_LOS_NET_GUEST_UNPROVEN);
    proof_from(1);CHECK(wl3_los_net_status()==WL3_LOS_NET_GUEST_UNPROVEN);
    proof_from(2);CHECK(wl3_los_net_status()==WL3_LOS_NET_READY);
    fx.count=2;CHECK(wl3_los_net_status()==WL3_LOS_NET_READY);
    fx.count_fail=1;CHECK(wl3_los_net_status()==WL3_LOS_NET_GUEST_UNPROVEN);
}
static void host_sends_only_to_proven_guests(void) {
    unsigned char p[WL3_LOS_MESSAGE_SIZE];
    as_host("host: sends only to proven guests while peers are capable",2);wl3_los_encode(p,501,WL3_LOS_AND);proof_from(1);forget_sends();
    CHECK(wl3_los_net_owed());
    wl3_los_net_broadcast(p,sizeof(p));
    CHECK(fx.sends[1]==1 && !fx.sends[2] && !fx.sends[0] && fx_packet_ends_with(1,0,WL3_LOS_FIGHT_TYPE,p,sizeof(p)) && !wl3_los_net_owed());
    proof_from(2);forget_sends();peer_fixture=0;wl3_los_net_broadcast(p,sizeof(p));CHECK(!fx.sends[1] && !fx.sends[2]);peer_fixture=1;
    fx.server=0;wl3_los_net_broadcast(p,sizeof(p));CHECK(!fx.sends[1] && !fx.sends[2]);fx.server=1;
    fx.count_fail=1;wl3_los_net_broadcast(p,sizeof(p));CHECK(!fx.sends[1] && !fx.sends[2]);fx.count_fail=0;
}
static void every_send_is_flushed_last_in_its_packet_on_channel_zero(void) {
    unsigned char p[WL3_LOS_MESSAGE_SIZE];
    as_host("host: every fight message ends its packet on channel 0",2);proof_from(1);proof_from(2);forget_sends();wl3_los_encode(p,501,WL3_LOS_OR);
    fx_vanilla(1,3);fx_vanilla(2,5);wl3_los_net_broadcast(p,sizeof(p));
    CHECK(fx_packet_ends_with(1,0,WL3_LOS_FIGHT_TYPE,p,sizeof(p)) && fx.closed[1][0].len==3+4+sizeof(p));
    CHECK(fx_packet_ends_with(2,0,WL3_LOS_FIGHT_TYPE,p,sizeof(p)) && fx.closed[2][0].len==5+4+sizeof(p));
    CHECK(!fx.open[1].len && !fx.open[2].len && !fx.other_channel && strstr(fx.last_line,"sent isolated"));
}
static void a_skipped_send_is_owed_until_one_goes_through(void) {
    unsigned char p[WL3_LOS_MESSAGE_SIZE];int before;
    as_host("host: a skipped send is owed until one goes through",1);proof_from(1);forget_sends();wl3_los_encode(p,501,WL3_LOS_OR);
    CHECK(wl3_los_net_owed());
    fx.pending[1]=1;before=fx.lines;wl3_los_net_broadcast(p,sizeof(p));
    CHECK(!fx.sends[1] && fx.lines==before+1 && strstr(fx.last_line,"skipped") && wl3_los_net_owed());
    wl3_los_net_broadcast(p,sizeof(p));CHECK(!fx.sends[1] && fx.lines==before+1);
    fx.pending[1]=0;wl3_los_net_broadcast(p,sizeof(p));
    CHECK(fx.sends[1]==1 && fx_packet_ends_with(1,0,WL3_LOS_FIGHT_TYPE,p,sizeof(p)) && !wl3_los_net_owed());
}
static void an_unusable_channel_skips_the_send(void) {
    unsigned char p[WL3_LOS_MESSAGE_SIZE];
    as_host("host: an unusable channel skips the send",2);proof_from(1);proof_from(2);forget_sends();wl3_los_encode(p,501,WL3_LOS_OR);
    FXF(bool,&fx_channel[1],0x3C)=false;FXF(bool,&fx_channel[2],0x3E)=true;
    wl3_los_net_broadcast(p,sizeof(p));CHECK(!fx.sends[1] && !fx.sends[2]);
    FXF(bool,&fx_channel[1],0x3C)=true;FXF(bool,&fx_channel[2],0x3E)=false;
    FXF(size_t,&fx_channels[1],0x18)=0;FXF(void *,&fx_channels[2],0x20)=NULL;
    wl3_los_net_broadcast(p,sizeof(p));CHECK(!fx.sends[1] && !fx.sends[2]);
    FXF(size_t,&fx_channels[1],0x18)=1;FXF(void *,&fx_channels[2],0x20)=&fx_channel[2];fx.pending_unreadable=1;
    wl3_los_net_broadcast(p,sizeof(p));CHECK(!fx.sends[1] && !fx.sends[2]);
}
static void a_dropped_connection_loses_its_proof(void) {
    unsigned char p[WL3_LOS_MESSAGE_SIZE];
    as_host("host: a dropped connection loses its proof",2);proof_from(1);proof_from(2);forget_sends();wl3_los_encode(p,501,WL3_LOS_OR);
    fx.count=2;wl3_los_net_tick(now_fixture);fx.count=3;
    CHECK(wl3_los_net_status()==WL3_LOS_NET_GUEST_UNPROVEN);
    wl3_los_net_broadcast(p,sizeof(p));CHECK(fx.sends[1]==1 && !fx.sends[2]);
    FXF(int,&fx_conn[1],0x60)=3;wl3_los_net_tick(now_fixture);FXF(int,&fx_conn[1],0x60)=1;
    forget_sends();wl3_los_net_broadcast(p,sizeof(p));CHECK(!fx.sends[1] && !fx.sends[2] && !wl3_los_net_owed());
    fx.server=0;fx_guest(1);wl3_los_net_tick(now_fixture);fx_host(2);
    CHECK(!wl3_los_net_owed() && wl3_los_net_status()==WL3_LOS_NET_GUEST_UNPROVEN);
}
static void three_player_sessions_use_the_registry(void) {
    unsigned char p[WL3_LOS_MESSAGE_SIZE];int sent;
    world("3P: the registry");max_fixture=3;wl3_los_encode(p,501,WL3_LOS_OR);sent=fx.sends[1];
    CHECK(post3() && registry_registered==1 && wl3_los_net_status()==WL3_LOS_NET_READY && !wl3_los_net_owed());
    wl3_los_net_broadcast(p,sizeof(p));CHECK(registry_broadcasts==1 && fx.sends[1]==sent);
    receive3(&fx_conn[1],p,sizeof(p));CHECK(received==1);
    sender_fixture=1;receive3(&fx_conn[1],p,sizeof(p));CHECK(received==1);
    feature3_fixture=0;sender_fixture=0;receive3(&fx_conn[1],p,sizeof(p));wl3_los_net_broadcast(p,sizeof(p));
    CHECK(received==1 && registry_broadcasts==1 && wl3_los_net_status()==WL3_LOS_NET_3P_INACTIVE);
}
/* Last: a collision keeps the 2P transport off for the process. */
static void a_foreign_handler_is_a_collision(void) {
    unsigned char p[WL3_LOS_MESSAGE_SIZE];int mark;
    world("collision: a foreign handler on the proof id keeps the 2P transport off");fx_restart_server();fx_foreign_holder(0,WL3_LOS_PROOF_TYPE);fx_host(1);
    mark=fx.lines;wl3_los_net_tick(now_fixture);
    CHECK(fx_handler(0,WL3_LOS_PROOF_TYPE)==&fx_foreign && wl3_los_net_status()==WL3_LOS_NET_UNAVAILABLE && fx.lines==mark+1 && strstr(fx.last_line,"0x7EA8"));
    wl3_los_net_tick(now_fixture);CHECK(fx.lines==mark+1);
    wl3_los_encode(p,501,WL3_LOS_OR);wl3_los_net_broadcast(p,sizeof(p));CHECK(!fx.sends[1]);
    guest_client=3-guest_client;fx_new_client(guest_client);wl3_los_net_tick(now_fixture);
    CHECK(!fx_handler(up(),WL3_LOS_FIGHT_TYPE) && wl3_los_net_status()==WL3_LOS_NET_UNAVAILABLE && !proofs_sent());
}
static void a_failed_init_leaves_the_transport_unavailable(void) {
    world("init: before wl3_los_net_init the 2P transport is unavailable");
    CHECK(wl3_los_net_status()==WL3_LOS_NET_UNAVAILABLE);
}

static void a_foreign_handler_on_the_guests_id_is_a_collision(void) {
    int mark;
    as_new_guest("collision: a foreign handler on the guest's fight id keeps the 2P transport off");fx_foreign_holder(up(),WL3_LOS_FIGHT_TYPE);
    mark=fx.lines;wl3_los_net_tick(now_fixture);
    CHECK(fx_handler(up(),WL3_LOS_FIGHT_TYPE)==&fx_foreign && wl3_los_net_status()==WL3_LOS_NET_UNAVAILABLE && fx.lines==mark+1);
    CHECK(strstr(fx.last_line,"0x7EA7 already owned by another handler on NetworkClient"));
    wl3_los_net_tick(now_fixture+60000);CHECK(fx.lines==mark+1 && !proofs_sent());
}
static void a_refused_registration_sends_no_proof(void) {
    as_new_guest("guest: a refused registration isn't ready and sends no proof");fx.refuse_register=1;
    wl3_los_net_tick(now_fixture);wl3_los_net_tick(now_fixture+60000);
    CHECK(!fx.tables[up()].n && wl3_los_net_status()==WL3_LOS_NET_HANDLER_NOT_REGISTERED && !proofs_sent());
    fx.refuse_register=0;wl3_los_net_tick(now_fixture+60000);CHECK(fx_ours(up(),WL3_LOS_FIGHT_TYPE) && wl3_los_net_status()==WL3_LOS_NET_READY);
}

int main(int argc,char **argv) {
    int guest_collision=argc>1 && !strcmp(argv[argc-1],"--guest-collision"),refused=argc>1 && !strcmp(argv[argc-1],"--refused");
    if(guest_collision || refused) {
        CHECK(wl3_los_net_init(on_fight));
        if(guest_collision)a_foreign_handler_on_the_guests_id_is_a_collision();
        else a_refused_registration_sends_no_proof();
        puts(guest_collision?"PASS two_way_los_net guest collision: a foreign handler on 0x7EA7 keeps the 2P transport off, with one line"
                            :"PASS two_way_los_net refused registration: no proof and not ready until the handler is registered");
        if(errors){printf("two_way_los_net tests: %d failures of %d checks\n",errors,checks);return 1;}
        return 0;
    }
    if(argc>1)fx_transcript_open(argv[1]);
    a_failed_init_leaves_the_transport_unavailable();
    CHECK(wl3_los_net_init(on_fight));
    guest_registers_its_handler_and_is_ready();
    guest_accepts_only_the_hosts_fight_message();
    the_ack_round_trips_and_differs_from_the_other_frames();
    the_proof_waits_for_the_hosts_ack_of_its_hello();
    a_busy_channel_delays_the_proof_without_spending_an_attempt();
    the_proof_is_resent_on_the_named_backoff();
    the_proof_stops_at_the_cap_with_one_line();
    the_hosts_ack_stops_the_proof();
    only_the_upstream_connection_can_ack();
    a_new_client_starts_the_proof_over();
    puts("PASS two_way_los_net 2P guest: accepts 0x7EA7 only of its type, from its upstream, after the ACK, 1-64 bytes, "
         "never in 3P; registers its handler (ready only then) and, once the host's ACK is in, proves it with a 0x7EA8 "
         "frame that ends its packet, re-sent on the named backoff until the host's acknowledgement (taken only from its "
         "upstream) or the attempt cap, which it logs once, and started over for a new client; a busy channel spends no attempt");
    host_registers_the_proof_handler();
    host_accepts_a_proof_only_from_a_guest_connection();
    host_acknowledges_every_accepted_proof();
    host_is_ready_only_when_every_guest_has_proved();
    host_sends_only_to_proven_guests();
    every_send_is_flushed_last_in_its_packet_on_channel_zero();
    a_skipped_send_is_owed_until_one_goes_through();
    an_unusable_channel_skips_the_send();
    a_dropped_connection_loses_its_proof();
    puts("PASS two_way_los_net 2P host: registers the proof handler on NetworkServer, takes a valid proof only from a guest "
         "connection and acknowledges every one it takes (ending its packet, on 0x7EA7), is ready only once every connected "
         "guest has proved, sends only to proven guests while peers are capable, each frame on channel 0 and ending its "
         "packet, owes a guest a send that was skipped (busy or unusable channel) until one goes through, forgets a proof "
         "when its connection goes or changes id");
    three_player_sessions_use_the_registry();
    puts("PASS two_way_los_net 3P: registry message host -> client, accepted only from the host, nothing while two_way_los_3p is inactive");
    a_foreign_handler_is_a_collision();
    puts("PASS two_way_los_net collision: a foreign handler on the host's proof id keeps the 2P transport off, with one line");
    if(fx_out)fclose(fx_out);
    if(errors){printf("two_way_los_net tests: %d failures of %d checks\n",errors,checks);return 1;}
    printf("PASS two_way_los_net: %d checks\n",checks);
    return 0;
}
