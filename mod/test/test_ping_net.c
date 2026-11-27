/* ping.c's two-player transport (0x7EC0 request, 0x7EC1 show, 0x7EC2 HELLO/HELLO_ACK) on the UNET fixture
 * (unet_fixture.h), driven through ping's own entry points: its UNET post-init, its per-frame tick
 * (CursorManager.RunUpdate's detour), a local ping and the delegate the fixture's HandleReader model calls. Pinned:
 * registration of the three ids on each side, the guest's HELLO ending its packet after 5 s and its one retry, the
 * host's plain HELLO_ACK and shows to capable guests only, the guest's plain request after the ACK, the receive
 * gates and their lines, a capable guest leaving, a rejoin and the local-test vanilla mode. The display runs with
 * every UI lookup absent (no marker, sound, name, minimap or edge), and the input hooks and the 3P path aren't
 * driven. A collision is sticky for the process, so each is its own run (--collision host-first|host-late|guest-late),
 * as are a refused registration (--refused) and a first registration check past 2^31 ms of uptime (--late-uptime). */
#include <windows.h>
static DWORD now_fixture=0x30000u;
static DWORD fixture_tick(void){return now_fixture;}
#define GetTickCount fixture_tick
#include "../src/features/ping.c"
#include "unet_fixture.h"

static int errors,checks;
#define CHECK(x) do { ++checks; if(!(x)) {printf("FAIL ping_net line %d: %s\n",__LINE__,#x); ++errors;} } while(0)

static int local_fixture=1,frame_fixture;
static fx_obj game_obj,cursor_obj;
int wl3_feature_active(const wl3_feature *f){return f==&ping;}
int wl3_max_players(void){return 2;}
int wl3_local_faction(void){return local_fixture;}
int wl3_faction_for_connection(const void *c){(void)c;return WL3_FACTION_PENDING;}
void *wl3_ui_singleton(const char *ns,const char *type){(void)ns;return !strcmp(type,"Game")?&game_obj:NULL;}
void wl3_ui_utf8(void *s,char *out,size_t size){(void)s;strcpy_s(out,size,"a1001_RangerHQ");}
int wl3_ui_read(void *o,const char *f,void *out){(void)o;(void)f;(void)out;return 0;}
int wl3_ui_alive(void *o){(void)o;return 0;}
void *wl3_ui_components(void *o,const char *ns,const char *t){(void)o;(void)ns;(void)t;return NULL;}
Il2CppString *wl3_ui_display_name(int f){(void)f;return NULL;}
void wl3_ui_label(void *l,int f){(void)l;(void)f;}
int wl3_ui_player_color(int f,wl3_ui_color *out){(void)f;(void)out;return 0;}
int wl3_ui_invoke_checked(const MethodInfo *m,void *o,void **a,void **r){(void)m;(void)o;(void)a;if(r)*r=NULL;return 0;}
Il2CppString *wl3_string_new(const char *s){(void)s;return NULL;}
void *wl3_rva(DWORD rva){(void)rva;return NULL;}
int wl3_netmsg_register(uint16_t id,wl3_netmsg_handler h,unsigned flags){(void)id;(void)h;(void)flags;return 1;}
int wl3_netmsg_send_to_server(uint16_t id,const void *p,size_t n){(void)id;(void)p;(void)n;CHECK(!"no 3P send in 2P");return 0;}
int wl3_netmsg_broadcast_to_clients(uint16_t id,const void *p,size_t n,void *e){(void)id;(void)p;(void)n;(void)e;CHECK(!"no 3P broadcast in 2P");return 0;}
int wl3_netmsg_sender_faction(void *c){(void)c;return -1;}
static bool not_world_map(void *g,const MethodInfo *m){(void)g;(void)m;return false;}
static bool multiplayer(const MethodInfo *m){(void)m;return true;}
static int next_frame(const MethodInfo *m){(void)m;return ++frame_fixture;}
static void no_original(void *self,const MethodInfo *m){(void)self;(void)m;}

static const float here[3]={12.5f,3.0f,-40.25f};
static void world(const char *scenario) {fx_reset();fx_scenario(scenario);}
/* One game frame: CursorManager.RunUpdate's detour, which ticks the transport in a two-player session. */
static void frame_after(DWORD ms) {now_fixture+=ms;runupdate_detour(&cursor_obj,NULL);}
static void forget_sends(void) {int i;for(i=0;i<FX_CONNS;++i){fx.sends[i]=0;fx.closed_n[i]=0;memset(&fx.open[i],0,sizeof(fx.open[i]));}}
static wl3_ping_stats ping_stats(void) {wl3_ping_stats s;wl3_ping_debug_stats(&s);return s;}
static void say_hello(unsigned char out[WL3_PING_WIRE_LEN],int kind,int owner) {CHECK(wl3_ping_encode_hello(out,kind,owner));}
static uint32_t t_scene(void) {return wl3_ping_scene_token("a1001_RangerHQ");}
static int sent_frame_is(int conn,size_t prefix,uint16_t type,int kind,uint32_t seq,int32_t owner) {
    unsigned char want[WL3_PING_WIRE_LEN];
    return wl3_ping_encode(want,kind,seq,owner,t_scene(),here) && fx_open_holds(conn,prefix,type,want,sizeof(want));
}

/* ---- guest ------------------------------------------------------------------------------------------------------- */
static int guest_client=1;
static void as_new_guest(const char *scenario) {world(scenario);local_fixture=1;guest_client=3-guest_client;fx_new_client(guest_client);}
static int up(void) {return guest_client;}
static void guest_registers_and_says_hello_twice(void) {
    unsigned char h[WL3_PING_WIRE_LEN];wl3_ping_stats s0=ping_stats();
    as_new_guest("guest: registers 0x7EC0-0x7EC2 on its client, HELLO after 5 s ending its packet, one retry after 20 s");
    frame_after(16);
    CHECK(fx_ours(up(),0x7EC0) && fx_ours(up(),0x7EC1) && fx_ours(up(),0x7EC2) && fx.tables[up()].n==3 && ping_stats().unet_registrations==s0.unet_registrations+1);
    CHECK(strstr(fx.last_line,"registered on NetworkClient") && !fx.sends[up()]);
    frame_after(WL3_PING_HELLO_DELAY_MS-100);CHECK(!fx.sends[up()]);
    fx_vanilla(up(),4);frame_after(100);say_hello(h,WL3_PING_KIND_HELLO,1);
    CHECK(fx.sends[up()]==1 && fx.closed_n[up()]==1 && fx_packet_ends_with(up(),0,0x7EC2,h,sizeof(h)) && fx.closed[up()][0].len==4+4+WL3_PING_WIRE_LEN);
    CHECK(strstr(fx.last_line,"HELLO 1/2 to the host") && ping_stats().hello_sent==s0.hello_sent+1);
    CHECK(fx_logged("isolated frame 0x7EC2 sent on reliable channel 0 (maxDelay 0.010): flushed=1, bytes left in the packet buffer=0\n"));
    frame_after(1000);CHECK(fx.tables[up()].n==3 && fx.sends[up()]==1);
    fx.pending[up()]=1;frame_after(WL3_PING_HELLO_RETRY_MS);CHECK(fx.sends[up()]==1 && ping_stats().hello_deferred==s0.hello_deferred+1);
    fx.pending[up()]=0;frame_after(16);CHECK(fx.sends[up()]==2 && fx_packet_ends_with(up(),1,0x7EC2,h,sizeof(h)));
    frame_after(3*WL3_PING_HELLO_RETRY_MS);CHECK(fx.sends[up()]==2 && !ping_stats().host_capable);
    fx_scenario("guest: without the host's ACK a ping stays local");
    forget_sends();local_ping(here,"test");CHECK(!fx.sends[up()] && strstr(fx.last_line,"ping shown"));
}
static void guest_requests_after_the_ack_and_shows_the_hosts_pings(void) {
    unsigned char h[WL3_PING_WIRE_LEN],show[WL3_PING_WIRE_LEN];wl3_ping_stats s0=ping_stats();
    as_new_guest("guest: after the host's ACK its pings go to the host plain; the host's shows are shown, others dropped");
    frame_after(16);frame_after(WL3_PING_HELLO_DELAY_MS);
    say_hello(h,WL3_PING_KIND_HELLO_ACK,0);fx_deliver(&fx_conn[3],0x7EC2,h,sizeof(h));CHECK(!ping_stats().host_capable && strstr(fx.last_line,"role 0"));
    fx_deliver(&fx_conn[up()],0x7EC2,h,sizeof(h));CHECK(ping_stats().host_capable && strstr(fx.last_line,"pings go through the host"));
    fx_deliver(&fx_conn[up()],0x7EC2,h,sizeof(h));CHECK(ping_stats().hello_acks_received==s0.hello_acks_received+2);
    forget_sends();fx.pending[up()]=1;fx_vanilla(up(),2);local_ping(here,"test");
    CHECK(fx.sends[up()]==1 && sent_frame_is(up(),2,0x7EC0,WL3_PING_KIND_REQUEST,request_seq,1) && !fx.closed_n[up()] && strstr(fx.last_line,"sent=1"));
    fx.pending[up()]=0;
    CHECK(wl3_ping_encode(show,WL3_PING_KIND_SHOW,77,0,t_scene(),here));
    fx_deliver(&fx_conn[up()],0x7EC1,show,sizeof(show));CHECK(ping_stats().shows_received==s0.shows_received+1 && strstr(fx.last_line,"ping shown id=77 owner=0"));
    fx_deliver(&fx_conn[3],0x7EC1,show,sizeof(show));CHECK(strstr(fx.last_line,"dropped MaxPlayers=2 message 0x7EC1 (len 28, mode 3, role 0)"));
    fx_deliver(&fx_conn[up()],0x7EC1,show,27);CHECK(strstr(fx.last_line,"(len 27, mode 3, role 2)"));
    { unsigned char big[29];memcpy(big,show,28);big[28]=0;fx_deliver(&fx_conn[up()],0x7EC1,big,sizeof(big));CHECK(strstr(fx.last_line,"(len 29, mode 3, role 2)")); }
    fx_deliver(&fx_conn[up()],0x7EC1,show,0);CHECK(strstr(fx.last_line,"(len 0, mode 3, role 2)"));
    CHECK(wl3_ping_encode(show,WL3_PING_KIND_SHOW,78,0,t_scene()+1,here));
    fx_deliver(&fx_conn[up()],0x7EC1,show,sizeof(show));CHECK(strstr(fx.last_line,"ping show dropped id=78"));
    fx_deliver(&fx_conn[up()],0x7EC0,show,sizeof(show));CHECK(strstr(fx.last_line,"from the wrong side (role 2)"));
    say_hello(h,WL3_PING_KIND_HELLO,1);fx_deliver(&fx_conn[up()],0x7EC2,h,sizeof(h));CHECK(strstr(fx.last_line,"unexpected handshake message (role 2)"));
    {   wl3_ping_stats b=ping_stats();int lines=fx.lines;
        fx_deliver_at(&fx_conn[up()],0x7EC1,show,sizeof(show),(uint32_t)sizeof(show)+1);fx_deliver_empty_reader(&fx_conn[up()],0x7EC1);
        CHECK(ping_stats().unet_received==b.unet_received && ping_stats().unet_dropped==b.unet_dropped && fx.lines==lines); }
}
static void a_rejoin_starts_over(void) {
    unsigned char h[WL3_PING_WIRE_LEN];
    as_new_guest("guest rejoin: a new client re-registers, and the new connection gets its own HELLO");
    frame_after(16);frame_after(WL3_PING_HELLO_DELAY_MS);say_hello(h,WL3_PING_KIND_HELLO_ACK,0);fx_deliver(&fx_conn[up()],0x7EC2,h,sizeof(h));
    CHECK(ping_stats().host_capable);
    guest_client=3-guest_client;fx_new_client(guest_client);
    frame_after(1000);CHECK(fx.tables[up()].n==3 && strstr(fx.last_line,"registered on NetworkClient") && !ping_stats().host_capable);
    frame_after(WL3_PING_HELLO_DELAY_MS-100);CHECK(!fx.sends[up()]);
    frame_after(200);say_hello(h,WL3_PING_KIND_HELLO,1);CHECK(fx.sends[up()]==1 && fx_packet_ends_with(up(),0,0x7EC2,h,sizeof(h)));
}

/* ---- host -------------------------------------------------------------------------------------------------------- */
static void host_acks_relays_and_forgets(void) {
    unsigned char h[WL3_PING_WIRE_LEN],ack[WL3_PING_WIRE_LEN],req[WL3_PING_WIRE_LEN];wl3_ping_stats s0=ping_stats();
    world("host: registers on NetworkServer, answers a HELLO with a plain ACK and relays shows to capable guests only");
    local_fixture=0;fx_host(2);fx_restart_server();
    frame_after(1000);CHECK(fx_ours(0,0x7EC0) && fx_ours(0,0x7EC1) && fx_ours(0,0x7EC2) && strstr(fx.last_line,"registered on NetworkServer"));
    frame_after(1000);CHECK(fx.tables[0].n==3 && ping_stats().unet_registrations==s0.unet_registrations+1);
    say_hello(h,WL3_PING_KIND_HELLO,1);say_hello(ack,WL3_PING_KIND_HELLO_ACK,0);fx.pending[1]=1;fx_vanilla(1,6);
    fx_deliver(&fx_conn[1],0x7EC2,h,sizeof(h));
    CHECK(fx.sends[1]==1 && fx_open_holds(1,6,0x7EC2,ack,sizeof(ack)) && !fx.closed_n[1] && strstr(fx.last_line,"guest connection 1 has the ping feature"));
    CHECK(ping_stats().capable_guests==1 && ping_stats().hello_acks_sent==s0.hello_acks_sent+1);
    fx.pending[1]=0;forget_sends();
    CHECK(wl3_ping_encode(req,WL3_PING_KIND_REQUEST,5,1,t_scene(),here));
    fx_deliver(&fx_conn[1],0x7EC0,req,sizeof(req));
    CHECK(fx.sends[1]==1 && sent_frame_is(1,0,0x7EC1,WL3_PING_KIND_SHOW,host_ping_id,1) && !fx.sends[2] && ping_stats().unet_skipped_incapable==s0.unet_skipped_incapable+1);
    CHECK(strstr(fx.last_line,"ping shown") && ping_stats().host_accepted==s0.host_accepted+1);
    forget_sends();local_ping(here,"test");CHECK(fx.sends[1]==1 && sent_frame_is(1,0,0x7EC1,WL3_PING_KIND_SHOW,host_ping_id,0) && !fx.sends[2]);
    fx_deliver(&fx_conn[2],0x7EC0,req,sizeof(req));
    CHECK(strstr(fx.last_line,"ping shown") && strstr(fx.last_line,"owner=1") && fx.sends[1]==2 && !fx.sends[2] && ping_stats().host_accepted==s0.host_accepted+3);
    fx_deliver(&fx_conn[3],0x7EC0,req,sizeof(req));CHECK(strstr(fx.last_line,"(len 28, mode 3, role 0)"));
    fx_deliver(&fx_conn[0],0x7EC2,h,sizeof(h));CHECK(strstr(fx.last_line,"role 0"));
    fx_deliver(&fx_conn[1],0x7EC1,req,sizeof(req));CHECK(strstr(fx.last_line,"from the wrong side (role 1)"));
    fx_deliver(&fx_conn[1],0x7EC2,ack,sizeof(ack));CHECK(strstr(fx.last_line,"unexpected handshake message (role 1)"));
    fx_scenario("host: a capable guest that leaves is forgotten, with its line");
    fx.count=1;frame_after(1000);CHECK(strstr(fx.last_line,"capable guest connection 1 left") && !ping_stats().capable_guests);
    fx.count=3;forget_sends();local_ping(here,"test");CHECK(!fx.sends[1] && !fx.sends[2]);
}
static void the_vanilla_mode(void) {
    unsigned char h[WL3_PING_WIRE_LEN];
    as_new_guest("local test: the vanilla mode removes the handlers and says nothing; off again, it registers and says HELLO");
    frame_after(1000);CHECK(fx.tables[up()].n==3);
    wl3_ping_debug_simulate_vanilla(1);CHECK(!fx.tables[up()].n && ping_stats().simulate_vanilla);
    frame_after(30000);CHECK(!fx.sends[up()] && !fx.tables[up()].n);
    wl3_ping_debug_simulate_vanilla(0);frame_after(1000);CHECK(fx.tables[up()].n==3);
    frame_after(WL3_PING_HELLO_DELAY_MS);say_hello(h,WL3_PING_KIND_HELLO,1);CHECK(fx.sends[up()]==1 && fx_packet_ends_with(up(),0,0x7EC2,h,sizeof(h)));
}

static void a_full_table_of_capable_guests_gets_no_ack(void) {
    unsigned char h[WL3_PING_WIRE_LEN];int k;
    world("host: with the table of capable guests full a HELLO gets no ACK and its own line");local_fixture=0;fx_host(1);
    frame_after(PING_REGISTER_CHECK_MS);
    say_hello(h,WL3_PING_KIND_HELLO,1);
    for(k=0;k<WL3_UP_PEERS;++k){FXF(int,&fx_conn[1],0x60)=10+k;fx_deliver(&fx_conn[1],0x7EC2,h,sizeof(h));}
    CHECK(ping_stats().capable_guests==WL3_UP_PEERS && fx.sends[1]==WL3_UP_PEERS);
    FXF(int,&fx_conn[1],0x60)=20;fx_deliver(&fx_conn[1],0x7EC2,h,sizeof(h));
    CHECK(fx.sends[1]==WL3_UP_PEERS && strstr(fx.last_line,"connection 20 has the ping feature, but its HELLO couldn't be recorded"));
    FXF(int,&fx_conn[1],0x60)=1;frame_after(PING_REGISTER_CHECK_MS);CHECK(!ping_stats().capable_guests);
}
static void a_foreign_handler_keeps_pings_local(void) {
    as_new_guest("collision: a foreign handler on 0x7EC0");fx_foreign_holder(up(),0x7EC0);
    frame_after(PING_REGISTER_CHECK_MS);
    CHECK(fx_handler(up(),0x7EC0)==&fx_foreign && !fx_handler(up(),0x7EC2) && strstr(fx.last_line,"0x7EC0 already owned by another handler"));
    frame_after(WL3_PING_HELLO_DELAY_MS+1000);frame_after(WL3_PING_HELLO_RETRY_MS+5000);CHECK(!fx.sends[up()]);
    local_ping(here,"test");CHECK(!fx.sends[up()] && strstr(fx.last_line,"ping shown"));
}
static void another_collision(const char *kind) {
    unsigned char h[WL3_PING_WIRE_LEN];
    if(!strcmp(kind,"host-first")) {
        world("host: a foreign handler on 0x7EC2 before ping registers: no id taken, no ACK");local_fixture=0;fx_host(1);fx_foreign_holder(0,0x7EC2);
        frame_after(PING_REGISTER_CHECK_MS);
        CHECK(!fx_handler(0,0x7EC0) && !fx_handler(0,0x7EC1) && fx_handler(0,0x7EC2)==&fx_foreign);
        CHECK(strstr(fx.last_line,"0x7EC2 already owned by another handler on NetworkServer"));
        say_hello(h,WL3_PING_KIND_HELLO,1);fx_deliver(&fx_conn[1],0x7EC2,h,sizeof(h));CHECK(!fx.sends[1] && !ping_stats().capable_guests);
        local_ping(here,"test");CHECK(!fx.sends[1] && strstr(fx.last_line,"ping shown"));
    } else if(!strcmp(kind,"host-late")) {
        world("host: a collision after a guest's HELLO forgets the guest, and pings stay local");local_fixture=0;fx_host(1);
        frame_after(PING_REGISTER_CHECK_MS);say_hello(h,WL3_PING_KIND_HELLO,1);fx_deliver(&fx_conn[1],0x7EC2,h,sizeof(h));
        CHECK(ping_stats().capable_guests==1);
        fx_foreign_holder(0,0x7EC1);frame_after(PING_REGISTER_CHECK_MS);
        CHECK(strstr(fx.last_line,"0x7EC1 already owned by another handler on NetworkServer") && !ping_stats().capable_guests);
        forget_sends();local_ping(here,"test");CHECK(!fx.sends[1] && strstr(fx.last_line,"ping shown"));
    } else if(!strcmp(kind,"guest-late")) {
        as_new_guest("guest: a collision after the host's ACK keeps its pings local");frame_after(16);frame_after(WL3_PING_HELLO_DELAY_MS);
        say_hello(h,WL3_PING_KIND_HELLO_ACK,0);fx_deliver(&fx_conn[up()],0x7EC2,h,sizeof(h));CHECK(ping_stats().host_capable);
        fx_foreign_holder(up(),0x7EC1);frame_after(PING_REGISTER_CHECK_MS);
        CHECK(strstr(fx.last_line,"0x7EC1 already owned by another handler on NetworkClient") && !ping_stats().host_capable);
        forget_sends();local_ping(here,"test");CHECK(!fx.sends[up()] && strstr(fx.last_line,"ping shown"));
    } else CHECK(!"unknown --collision kind");
}
static void a_refused_registration_says_no_hello(void) {
    int mark;
    as_new_guest("guest: a refused registration says no HELLO, with one line");fx.refuse_register=1;
    frame_after(16);CHECK(!fx.tables[up()].n && strstr(fx.last_line,"not registered on NetworkClient"));
    mark=fx.lines;frame_after(PING_REGISTER_CHECK_MS);frame_after(WL3_PING_HELLO_DELAY_MS);CHECK(!fx.sends[up()] && fx.lines==mark);
    fx.refuse_register=0;frame_after(PING_REGISTER_CHECK_MS);
    CHECK(fx.tables[up()].n==3 && fx.sends[up()]==1 && strstr(fx.last_line,"HELLO 1/2"));
    world("host: a refusal after a registration has its line again, with what it costs on the host");local_fixture=0;fx_host(1);
    fx.refuse_register=1;frame_after(PING_REGISTER_CHECK_MS);
    CHECK(!fx.tables[0].n && fx_logged("not registered on NetworkServer (RegisterHandler refused one); a guest's ping frames for the missing id are lost"));
}
static void a_late_uptime_still_registers(void) {
    unsigned char h[WL3_PING_WIRE_LEN];
    as_new_guest("guest: past 2^31 ms of uptime the first frame registers, and the checks go on");
    frame_after(16);CHECK(fx.tables[up()].n==3 && strstr(fx.last_line,"registered on NetworkClient"));
    fx_table_remove(&fx.tables[up()],"client",0x7EC1);frame_after(PING_REGISTER_CHECK_MS);CHECK(fx_ours(up(),0x7EC1));
    frame_after(WL3_PING_HELLO_DELAY_MS);say_hello(h,WL3_PING_KIND_HELLO,1);CHECK(fx.sends[up()]==1 && fx_packet_ends_with(up(),0,0x7EC2,h,sizeof(h)));
}

int main(int argc,char **argv) {
    const char *collision=argc>2 && !strcmp(argv[argc-2],"--collision")?argv[argc-1]:NULL;
    int refused=argc>1 && !strcmp(argv[argc-1],"--refused"),late=argc>1 && !strcmp(argv[argc-1],"--late-uptime");
    setvbuf(stdout,NULL,_IONBF,0);
    if(late)now_fixture=0x80030000u;
    if(argc>1 && strncmp(argv[1],"--",2))fx_transcript_open(argv[1]);
    FXF(int,&game_obj,GAME_STATE)=2;
    in_world_map=not_world_map;is_multiplayer_game=multiplayer;frame_count=next_frame;runupdate_original=no_original;
    CHECK(ping_post_unet());
    wl3_ping_debug_input(0,-1); /* the stats read Alt; Unity's key reads aren't bound here */
    if(collision || refused || late) {
        if(collision)another_collision(collision);
        else if(refused)a_refused_registration_says_no_hello();
        else a_late_uptime_still_registers();
        if(collision)printf("PASS ping 2P collision (%s): no id taken over, no HELLO_ACK or relay to a guest, pings local\n",collision);
        else if(refused)puts("PASS ping 2P refused registration: no HELLO, one line per refusal, until the handlers are registered");
        else puts("PASS ping 2P late uptime: the first registration check runs past 2^31 ms, and the next ones follow");
        if(errors){printf("ping_net tests: %d failures of %d checks\n",errors,checks);return 1;}
        return 0;
    }
    guest_registers_and_says_hello_twice();
    guest_requests_after_the_ack_and_shows_the_hosts_pings();
    a_rejoin_starts_over();
    the_vanilla_mode();
    puts("PASS ping 2P guest: 0x7EC0-0x7EC2 on its client, a HELLO 5 s after the connection appears ending its packet and "
         "one retry after 20 s (a busy channel defers it), local pings until the host's ACK, then plain requests; the "
         "host's shows shown, other senders, lengths, scenes and kinds dropped with a line; a rejoin starts over; the "
         "vanilla mode removes the handlers");
    host_acks_relays_and_forgets();
    puts("PASS ping 2P host: the three ids on NetworkServer, a plain HELLO_ACK to a guest's HELLO, shows relayed plain to "
         "capable guests only and shown locally, other senders and kinds dropped with a line, a departed guest forgotten "
         "with its line");
    /* The checks below stay out of the transcript, which is compared line for line with builds that predate them. */
    if(fx_out)fclose(fx_out);
    fx_out=NULL;
    a_full_table_of_capable_guests_gets_no_ack();
    puts("PASS ping 2P host: a HELLO the full table of capable guests can't record gets no ACK, with its line");
    a_foreign_handler_keeps_pings_local();
    puts("PASS ping 2P collision: a foreign handler on one id: no id taken over, no HELLO, pings local");
    if(errors){printf("ping_net tests: %d failures of %d checks\n",errors,checks);return 1;}
    printf("PASS ping_net: %d checks\n",checks);return 0;
}
