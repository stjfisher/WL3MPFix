/* unet_public.c, the two-player UNET message helper, and its pure decisions (unet_public_logic.c), on the UNET
 * fixture (unet_fixture.h): frame bytes, isolation into a clear channel only, a send that raises, registration with
 * its collision, a refused registration and a new client, the owner-checked unregister, delivery to the right
 * endpoint with the sender's verdict and the payload bounds, the guest enumeration and the peer table.
 * The bind runs once per process, so each of its failures is its own run: --bind offsets|no-field|donor|missing|flush|optional. */
#include "../src/features/unet_public.h"
#include "unet_fixture.h"

static int errors,checks;
#define CHECK(x) do { ++checks; if(!(x)) {printf("FAIL unet_public line %d: %s\n",__LINE__,#x); ++errors;} } while(0)

static int max_fixture=2;
int wl3_max_players(void){return max_fixture;}

static struct { int calls; void *conn; uint16_t type; wl3_up_from from; size_t len; int had_payload; unsigned char first; } got;
static int third_calls;
static void on_frame(void *conn,uint16_t type,wl3_up_from from,const unsigned char *p,size_t n) {
    ++got.calls;got.conn=conn;got.type=type;got.from=from;got.len=n;got.had_payload=p!=NULL;got.first=p && n?p[0]:0;
}
static void on_third(void *conn,uint16_t type,wl3_up_from from,const unsigned char *p,size_t n) {(void)conn;(void)type;(void)from;(void)p;(void)n;++third_calls;}
static wl3_up_endpoint ep={.method_name="WL3_TestReceive",.host_types={0x7E99,0x7E9A},.host_count=2,.guest_types={0x7E9B},.guest_count=1,
                           .max_payload=8,.receive=on_frame};
static wl3_up_endpoint other={.method_name="WL3_OtherReceive",.host_types={0x7E9C},.host_count=1,.guest_types={0x7E9C},.guest_count=1,
                              .max_payload=4,.receive=on_frame};
static wl3_up_endpoint consumer={.method_name="WL3_ConsumerReceive",.host_types={0x7E9E},.host_count=1,.guest_types={0x7E9E},.guest_count=1,
                                 .max_payload=4,.receive=on_frame,.consumes_after_collision=1};
static wl3_up_endpoint server_consumer={.method_name="WL3_ServerConsumerReceive",.host_types={0x7E9F},.host_count=1,.guest_types={0x7E9F},
                                        .guest_count=1,.max_payload=4,.receive=on_frame,.consumes_after_collision=1};
static wl3_up_endpoint third={.method_name="WL3_ThirdReceive",.host_types={0x7E9D},.host_count=1,.guest_types={0x7E9D},.guest_count=1,
                              .max_payload=4,.receive=on_third};

static void the_pure_decisions(void) {
    unsigned char out[400],p[300];wl3_up_channel_facts f={1,1,0,0};size_t len=0,i,foreign=9;
    int present[3]={1,0,1},ours[3]={1,0,0};
    for(i=0;i<sizeof(p);++i)p[i]=(unsigned char)i;
    CHECK(wl3_up_frame(out,sizeof(out),0x7EA7,p,8)==12 && out[0]==8 && out[1]==0 && out[2]==0xA7 && out[3]==0x7E && !memcmp(out+4,p,8));
    CHECK(wl3_up_frame(out,sizeof(out),0x7EC2,p,300)==304 && out[0]==0x2C && out[1]==1 && out[303]==p[299]);
    CHECK(wl3_up_frame(out,sizeof(out),0x7EC2,NULL,0)==4 && out[0]==0 && out[1]==0);
    CHECK(!wl3_up_frame(out,11,0x7EA7,p,8) && !wl3_up_frame(out,sizeof(out),1,NULL,3) && !wl3_up_frame(NULL,64,1,p,1));
    CHECK(wl3_up_channel_clear(f));
    f.pending=1;CHECK(!wl3_up_channel_clear(f));f.pending=-1;CHECK(!wl3_up_channel_clear(f));f.pending=0;
    f.broken=1;CHECK(!wl3_up_channel_clear(f));f.broken=0;f.reliable=0;CHECK(!wl3_up_channel_clear(f));f.reliable=1;
    f.present=0;CHECK(!wl3_up_channel_clear(f));
    CHECK(wl3_up_payload_span(8,0,8,&len)==1 && len==8);
    CHECK(wl3_up_payload_span(9,0,8,&len)==0 && len==9);
    CHECK(wl3_up_payload_span(0,0,8,&len)==0 && len==0);
    CHECK(wl3_up_payload_span(20,12,8,&len)==1 && len==8);
    CHECK(wl3_up_payload_span(8,9,8,&len)==-1);
    CHECK(wl3_up_table_ids(present,ours,3,&foreign)==WL3_UP_IDS_FOREIGN && foreign==2);
    ours[2]=1;CHECK(wl3_up_table_ids(present,ours,3,&foreign)==WL3_UP_IDS_MISSING);
    present[1]=ours[1]=1;CHECK(wl3_up_table_ids(present,ours,3,&foreign)==WL3_UP_IDS_OURS);
    CHECK(wl3_up_table_ids(present,ours,0,&foreign)==WL3_UP_IDS_OURS);
    present[0]=1;ours[0]=0;present[1]=ours[1]=0;
    CHECK(wl3_up_reg_step(1,1,wl3_up_table_ids(present,ours,2,&foreign))==WL3_UP_STEP_STAY_OFF && foreign==0);
    {   static const struct { int collided,consumes; wl3_up_ids scan; wl3_up_step step; } steps[]={
            {0,0,WL3_UP_IDS_OURS,WL3_UP_STEP_OK},{0,0,WL3_UP_IDS_MISSING,WL3_UP_STEP_REGISTER},{0,0,WL3_UP_IDS_FOREIGN,WL3_UP_STEP_COLLIDE},
            {0,1,WL3_UP_IDS_OURS,WL3_UP_STEP_OK},{0,1,WL3_UP_IDS_MISSING,WL3_UP_STEP_REGISTER},{0,1,WL3_UP_IDS_FOREIGN,WL3_UP_STEP_COLLIDE},
            {1,0,WL3_UP_IDS_OURS,WL3_UP_STEP_STAY_OFF},{1,0,WL3_UP_IDS_MISSING,WL3_UP_STEP_STAY_OFF},{1,0,WL3_UP_IDS_FOREIGN,WL3_UP_STEP_STAY_OFF},
            {1,1,WL3_UP_IDS_OURS,WL3_UP_STEP_STAY_OFF},{1,1,WL3_UP_IDS_MISSING,WL3_UP_STEP_REGISTER_SILENTLY},
            {1,1,WL3_UP_IDS_FOREIGN,WL3_UP_STEP_STAY_OFF}};
        for(i=0;i<sizeof(steps)/sizeof(steps[0]);++i)
            if(wl3_up_reg_step(steps[i].collided,steps[i].consumes,steps[i].scan)!=steps[i].step)
                {printf("FAIL unet_public reg_step row %u: collided=%d consumes=%d scan=%d\n",(unsigned)i,steps[i].collided,steps[i].consumes,
                        (int)steps[i].scan);++errors;}
        checks+=(int)i;}
    CHECK(wl3_up_sender(1,1,0)==WL3_UP_FROM_GUEST && wl3_up_sender(1,0,1)==WL3_UP_FROM_UNKNOWN);
    CHECK(wl3_up_sender(0,0,1)==WL3_UP_FROM_HOST && wl3_up_sender(0,1,0)==WL3_UP_FROM_UNKNOWN);
}

/* ---- the bind's failures, one per run ---------------------------------------------------------------------------- */
static int bind_fails_with(const char *line) {
    int off=!wl3_up_init(&ep) && fx_logged(line);
    return off && !wl3_up_init(&other) && !wl3_up_register(&ep).verdict && wl3_up_send(&fx_conn[1],0x7E99,"x",1,0,NULL)==0;
}
static void a_bind_failure(const char *mode) {
    fx_reset();fx_host(1);
    if(!strcmp(mode,"offsets")) {
        fx_scenario("bind: a field at another offset keeps every endpoint off, with one line");fx.connection_id_skew=8;
        CHECK(bind_fails_with("NetworkConnection.connectionId is at 0x68, not 0x60"));
    } else if(!strcmp(mode,"no-field")) {
        fx_scenario("bind: a field that isn't found is named as such");fx.field_missing="m_IsBroken";
        CHECK(bind_fails_with("ChannelBuffer.m_IsBroken not found (expected at 0x3E)"));
    } else if(!strcmp(mode,"donor")) {
        fx_scenario("bind: a donor that isn't a static one-argument method keeps every endpoint off");fx.donor_wrong=1;
        CHECK(bind_fails_with("ClientScene.OnObjectDestroy is not a static non-virtual one-argument method"));
    } else if(!strcmp(mode,"missing")) {
        fx_scenario("bind: a missing method is named with its RVA");fx.hidden_methods=1u<<FX_M_IS_CONNECTED;
        CHECK(bind_fails_with("NetworkClient.get_isConnected not found at RVA 0x1D67F90; two-player mod messages are off"));
    } else if(!strcmp(mode,"flush")) {
        fx_scenario("bind: the flush is required like the rest");fx.hidden_methods=1u<<FX_M_FLUSH;
        CHECK(bind_fails_with("ChannelBuffer.SendInternalBuffer not found at RVA 0x1D4B6D0; two-player mod messages are off"));
    } else if(!strcmp(mode,"optional")) {
        unsigned char p[4]={1,2,3,4};wl3_up_sent s;
        fx_scenario("bind: without the unregisters every endpoint works, and unregister leaves the handlers");
        fx.hidden_methods=(1u<<FX_M_S_UNREGISTER)|(1u<<FX_M_C_UNREGISTER);
        CHECK(wl3_up_init(&ep) && fx_logged("NetworkServer.UnregisterHandler not found at RVA 0x1F7DBE0; the local vanilla simulation keeps the host's handlers"));
        CHECK(fx_logged("NetworkClient.UnregisterHandler not found at RVA 0x1D665C0; the local vanilla simulation keeps a guest's handlers"));
        CHECK(wl3_up_register(&ep).verdict==WL3_UP_REG_ADDED && fx_ours(0,0x7E99));
        CHECK(wl3_up_send(&fx_conn[1],0x7E99,p,4,0,NULL)==1 && fx_open_holds(1,0,0x7E99,p,4));
        CHECK(wl3_up_send(&fx_conn[1],0x7E99,p,4,1,&s)==1 && s.flushed && fx_packet_ends_with(1,0,0x7E99,p,4));
        wl3_up_unregister(&ep);CHECK(fx_ours(0,0x7E99) && fx_ours(0,0x7E9A));
    } else CHECK(!"unknown --bind mode");
}

/* ---- the bound helper ---------------------------------------------------------------------------------------------- */
static void init_builds_each_endpoints_delegate(void) {
    static wl3_up_endpoint big={.method_name="WL3_BigReceive",.host_types={0x7E98},.host_count=1,.max_payload=WL3_UP_MAX_RECEIVE+1,.receive=on_frame};
    fx_reset();fx_scenario("init: one delegate per endpoint, named after it; a misconfigured endpoint is refused by name");
    CHECK(wl3_up_init(&ep) && wl3_up_init(&ep) && wl3_up_init(&other) && wl3_up_init(&consumer) && wl3_up_init(&third)
          && wl3_up_init(&server_consumer) && fx_delegate_count==5);
    CHECK(FXF(const MethodInfo *,&fx_delegates[0],0x28)==(const MethodInfo *)ep.method && FXF(void *,&fx_delegates[0],0x10)==FXF(void *,ep.method,0));
    CHECK(FXF(void *,&fx_delegates[0],0x10)==FXF(void *,&fx_delegates[1],0x10) && !strcmp(FXF(const char *,ep.method,0x10),"WL3_TestReceive"));
    CHECK(!wl3_up_init(&big) && strstr(fx.last_line,"endpoint WL3_BigReceive asks for more than") && fx_delegate_count==5);
}
static void sends(void) {
    unsigned char p[8]={1,2,3,4,5,6,7,8};wl3_up_sent s;int roots;
    fx_reset();fx_scenario("send: plain frames join the open packet; isolated ones end it, only into a clear channel");fx_host(2);
    fx_vanilla(1,3);fx.pending[1]=1;
    CHECK(wl3_up_send(&fx_conn[1],0x7E99,p,sizeof(p),0,&s)==1 && fx_open_holds(1,3,0x7E99,p,sizeof(p)) && !s.channel && !fx.closed_n[1]);
    CHECK(wl3_up_send(&fx_conn[1],0x7E99,p,sizeof(p),1,&s)==-1 && fx.sends[1]==1);
    fx.pending[1]=0;CHECK(wl3_up_send(&fx_conn[1],0x7E99,p,sizeof(p),1,&s)==1 && s.flushed && s.channel==&fx_channel[1]);
    CHECK(fx.closed_n[1]==1 && fx_packet_ends_with(1,0,0x7E99,p,sizeof(p)) && fx.closed[1][0].len==3+12+12 && !fx.open[1].len && !fx.other_channel);
    FXF(bool,&fx_channel[1],0x3E)=true;CHECK(wl3_up_send(&fx_conn[1],0x7E99,p,sizeof(p),1,NULL)==-1);FXF(bool,&fx_channel[1],0x3E)=false;
    FXF(bool,&fx_channel[1],0x3C)=false;CHECK(wl3_up_send(&fx_conn[1],0x7E99,p,sizeof(p),1,NULL)==-1);FXF(bool,&fx_channel[1],0x3C)=true;
    fx.pending_unreadable=1;CHECK(wl3_up_send(&fx_conn[1],0x7E99,p,sizeof(p),1,NULL)==-1);fx.pending_unreadable=0;
    FXF(size_t,&fx_channels[1],0x18)=0;CHECK(wl3_up_send(&fx_conn[1],0x7E99,p,sizeof(p),1,NULL)==-1);FXF(size_t,&fx_channels[1],0x18)=1;
    CHECK(!wl3_up_send(NULL,0x7E99,p,sizeof(p),0,NULL) && !wl3_up_send(&fx_conn[1],0x7E99,NULL,3,0,NULL) && !wl3_up_send(&fx_conn[1],0x7E99,p,0xFFF1,0,NULL));
    CHECK(wl3_up_send(&fx_conn[2],0x7E99,NULL,0,0,NULL)==1 && fx_open_holds(2,0,0x7E99,NULL,0));
    fx.send_fails=1;CHECK(wl3_up_send(&fx_conn[1],0x7E99,p,sizeof(p),0,NULL)==0);fx.send_fails=0;
    fx_scenario("send: a flush the transport refuses is reported, the packet still open");
    memset(&fx.open[1],0,sizeof(fx.open[1]));fx.flush_fails=1;
    CHECK(wl3_up_send(&fx_conn[1],0x7E99,p,sizeof(p),1,&s)==1 && !s.flushed && s.channel==&fx_channel[1] && fx_open_holds(1,0,0x7E99,p,sizeof(p)));
    fx.flush_fails=0;
    fx_scenario("send: a SendBytes that raises fails the send with the invoke's line and leaks no GC handle");
    roots=fx_live_roots();fx.raise=FX_M_SEND;
    CHECK(wl3_up_send(&fx_conn[1],0x7E99,p,sizeof(p),1,&s)==0 && !s.flushed && strstr(fx.last_line,"ui managed invocation failed") && fx_live_roots()==roots);
}
static void registration(void) {
    wl3_up_reg_result r;
    fx_reset();fx_scenario("register: the host's types on NetworkServer, the guest's on its client, a new client, unregister");
    fx_host(1);fx_restart_server();
    r=wl3_up_register(&ep);CHECK(r.verdict==WL3_UP_REG_ADDED && r.on_server && !r.new_client && fx_ours(0,0x7E99) && fx_ours(0,0x7E9A) && fx.tables[0].n==2);
    r=wl3_up_register(&ep);CHECK(r.verdict==WL3_UP_REG_OK && fx.tables[0].n==2);
    fx_table_remove(&fx.tables[0],"server",0x7E9A);r=wl3_up_register(&ep);CHECK(r.verdict==WL3_UP_REG_ADDED && fx.tables[0].n==2);
    fx_drop_client();fx.server=0;r=wl3_up_register(&ep);CHECK(r.verdict==WL3_UP_REG_NONE && !r.on_server);
    fx_new_client(1);r=wl3_up_register(&ep);CHECK(r.verdict==WL3_UP_REG_ADDED && r.new_client && fx_ours(1,0x7E9B) && fx.tables[1].n==1);
    r=wl3_up_register(&ep);CHECK(r.verdict==WL3_UP_REG_OK && !r.new_client);
    fx_scenario("register: a RegisterHandler that adds nothing is FAILED, and the next check registers");
    fx_new_client(1);fx.refuse_register=1;r=wl3_up_register(&ep);CHECK(r.verdict==WL3_UP_REG_FAILED && !fx.tables[1].n);
    fx.refuse_register=0;r=wl3_up_register(&ep);CHECK(r.verdict==WL3_UP_REG_ADDED && fx_ours(1,0x7E9B));
    fx_new_client(2);r=wl3_up_register(&ep);CHECK(r.verdict==WL3_UP_REG_ADDED && r.new_client && fx_ours(2,0x7E9B));
    fx_foreign_holder(2,0x7E9C);
    wl3_up_unregister(&ep);CHECK(!fx_handler(2,0x7E9B) && fx_handler(2,0x7E9C)==&fx_foreign);
    r=wl3_up_register(&ep);CHECK(r.verdict==WL3_UP_REG_ADDED && r.new_client);
    fx_scenario("register: a foreign holder is a collision, and the endpoint stays off");
    r=wl3_up_register(&other);CHECK(r.verdict==WL3_UP_REG_COLLISION && r.collided==0x7E9C && wl3_up_collided(&other) && !fx_ours(2,0x7E9C));
    r=wl3_up_register(&other);CHECK(r.verdict==WL3_UP_REG_OFF);
    fx_new_client(1);r=wl3_up_register(&other);CHECK(r.verdict==WL3_UP_REG_OFF && !fx.tables[1].n);
    fx_scenario("register: after its collision a consuming endpoint still takes a later table nobody else holds");
    fx_new_client(2);fx_foreign_holder(2,0x7E9E);
    r=wl3_up_register(&consumer);CHECK(r.verdict==WL3_UP_REG_COLLISION && fx_handler(2,0x7E9E)==&fx_foreign);
    r=wl3_up_register(&consumer);CHECK(r.verdict==WL3_UP_REG_OFF && fx_handler(2,0x7E9E)==&fx_foreign);
    fx_new_client(1);r=wl3_up_register(&consumer);CHECK(r.verdict==WL3_UP_REG_OFF && r.new_client && fx_ours(1,0x7E9E));
    fx_scenario("register: so does one that collided on NetworkServer, once the server restarts");
    fx_host(1);fx_restart_server();fx_foreign_holder(0,0x7E9F);
    r=wl3_up_register(&server_consumer);CHECK(r.verdict==WL3_UP_REG_COLLISION && r.on_server && fx_handler(0,0x7E9F)==&fx_foreign);
    r=wl3_up_register(&server_consumer);CHECK(r.verdict==WL3_UP_REG_OFF && fx_handler(0,0x7E9F)==&fx_foreign);
    fx_restart_server();r=wl3_up_register(&server_consumer);CHECK(r.verdict==WL3_UP_REG_OFF && r.on_server && fx_ours(0,0x7E9F));
}
static void delivery(void) {
    unsigned char p[12]={0x41,2,3,4,5,6,7,8,9,10,11,12};
    fx_reset();fx_scenario("deliver: every frame reaches the endpoint with the sender's verdict; a long one with no copy");
    fx_host(2);(void)wl3_up_register(&ep);
    got.calls=0;fx_deliver(&fx_conn[1],0x7E99,p,8);
    CHECK(got.calls==1 && got.from==WL3_UP_FROM_GUEST && got.conn==&fx_conn[1] && got.type==0x7E99 && got.len==8 && got.had_payload && got.first==0x41);
    fx_deliver(&fx_conn[0],0x7E99,p,8);CHECK(got.calls==2 && got.from==WL3_UP_FROM_UNKNOWN);
    fx_deliver(&fx_conn[3],0x7E99,p,8);CHECK(got.calls==3 && got.from==WL3_UP_FROM_UNKNOWN);
    fx_deliver(&fx_conn[2],0x7E99,p,9);CHECK(got.calls==4 && got.len==9 && !got.had_payload);
    fx_deliver(&fx_conn[2],0x7E99,p,0);CHECK(got.calls==5 && got.len==0 && !got.had_payload);
    fx_deliver_at(&fx_conn[2],0x7E99,p,12,4);CHECK(got.calls==6 && got.len==8 && got.had_payload && got.first==5);
    fx_deliver_at(&fx_conn[2],0x7E99,p,8,9);fx_deliver_empty_reader(&fx_conn[2],0x7E99);CHECK(got.calls==6);
    max_fixture=3;fx_deliver(&fx_conn[2],0x7E99,p,8);CHECK(got.calls==6);max_fixture=2;
    fx_scenario("deliver: each endpoint's frames reach its own receive function");
    (void)wl3_up_register(&third);third_calls=0;
    fx_deliver(&fx_conn[1],0x7E9D,p,4);CHECK(third_calls==1 && got.calls==6);
    fx_new_client(1);(void)wl3_up_register(&ep);
    fx_deliver(&fx_conn[1],0x7E9B,p,8);CHECK(got.calls==7 && got.from==WL3_UP_FROM_HOST);
    fx_deliver(&fx_conn[2],0x7E9B,p,8);CHECK(got.calls==8 && got.from==WL3_UP_FROM_UNKNOWN);
    fx.connected[0]=0;fx_deliver(&fx_conn[1],0x7E9B,p,8);CHECK(got.calls==9 && got.from==WL3_UP_FROM_UNKNOWN);
    fx_scenario("deliver: nothing once the endpoint has collided, on an id it still holds or a later table it consumes");
    fx_host(2);fx_foreign_holder(0,0x7E9A);
    CHECK(wl3_up_register(&ep).verdict==WL3_UP_REG_COLLISION && fx_ours(0,0x7E99));
    fx_deliver(&fx_conn[1],0x7E99,p,8);CHECK(got.calls==9);
    {   int before;fx_guest(1);(void)wl3_up_register(&consumer);before=fx.delivered;
        fx_deliver(&fx_conn[1],0x7E9E,p,4);CHECK(fx_ours(1,0x7E9E) && fx.delivered==before+1 && got.calls==9);}
}
static int count_guest(void *conn,void *ctx) {int *order=ctx;order[order[0]++ +1]=wl3_up_connection_id(conn);return wl3_up_connection_id(conn)!=2;}
static int shrink(void *conn,void *ctx) {(void)ctx;if(wl3_up_connection_id(conn)==3)fx.count=2;return 1;}
static void guests_and_peers(void) {
    int order[8]={0},dropped[4]={0},n;wl3_up_peers peers,stray;
    fx_reset();fx_scenario("guests: last index first, the local connection skipped, a shrinking collection, an unreadable count");
    fx_host(3);
    CHECK(wl3_up_each_guest(count_guest,order)==2 && order[0]==3 && order[1]==3 && order[2]==2 && order[3]==1);
    CHECK(wl3_up_each_guest(shrink,NULL)==2 && !fx_logged("ui managed invocation failed"));fx.count=4;
    fx.count_fail=1;CHECK(wl3_up_each_guest(count_guest,order)==-1);fx.count_fail=0;
    CHECK(wl3_up_guest_member(&fx_conn[1]) && !wl3_up_guest_member(&fx_conn[0]) && !wl3_up_guest_member(NULL));
    fx.count=2;CHECK(!wl3_up_guest_member(&fx_conn[2]));
    FXF(int,&fx_conn[3],0x60)=1;CHECK(!wl3_up_guest_member(&fx_conn[3]));FXF(int,&fx_conn[3],0x60)=3;fx.count=4;
    fx_scenario("peers: by connection and id, four at most, pruned by role with the dropped ids");
    memset(&peers,0,sizeof(peers));
    CHECK(wl3_up_peer_add(&peers,&fx_conn[1])==1 && wl3_up_peer_add(&peers,&fx_conn[1])==0 && wl3_up_peer_index(&peers,&fx_conn[1])==0);
    CHECK(wl3_up_peer_add(&peers,&fx_conn[2])==1 && wl3_up_peer_add(&peers,&fx_conn[3])==1 && wl3_up_peer_add(&peers,&fx_conn[0])==1);
    CHECK(wl3_up_peer_add(&peers,&fx_clients[0])==-1 && wl3_up_peer_add(&peers,NULL)==-1 && wl3_up_peers_count(&peers)==4);
    FXF(int,&fx_conn[2],0x60)=7;CHECK(wl3_up_peer_index(&peers,&fx_conn[2])==-1);
    n=wl3_up_peers_prune(&peers,dropped,4);
    CHECK(n==2 && dropped[0]==2 && dropped[1]==0 && wl3_up_peers_count(&peers)==2);
    FXF(int,&fx_conn[2],0x60)=2;fx.count=2;n=wl3_up_peers_prune(&peers,dropped,1);CHECK(n==1 && dropped[0]==3);
    memset(&stray,0,sizeof(stray));FXF(int,&fx_conn[3],0x60)=1;
    CHECK(wl3_up_peer_add(&stray,&fx_conn[3])==1 && wl3_up_peers_prune(&stray,dropped,4)==1 && dropped[0]==1 && !wl3_up_peers_count(&stray));
    FXF(int,&fx_conn[3],0x60)=3;
    fx_guest(1);n=wl3_up_peers_prune(&peers,NULL,0);CHECK(!n && wl3_up_peers_count(&peers)==1 && wl3_up_peer_index(&peers,&fx_conn[1])==0);
    fx.connected[0]=0;n=wl3_up_peers_prune(&peers,NULL,0);CHECK(n==1);
    CHECK(wl3_up_peer_add(&peers,&fx_conn[1])==1);wl3_up_peers_clear(&peers);CHECK(!wl3_up_peers_count(&peers));
}

int main(int argc,char **argv) {
    const char *bind_mode=argc>2 && !strcmp(argv[argc-2],"--bind")?argv[argc-1]:NULL;
    if(argc>1 && strncmp(argv[1],"--",2))fx_transcript_open(argv[1]);
    the_pure_decisions();
    puts("PASS unet_public logic: frame bytes (both length bytes), a clear channel, payload bounds, the table's ids, the registration step and sender verdicts");
    if(bind_mode) {
        a_bind_failure(bind_mode);
        printf("PASS unet_public bind (%s): %s\n",bind_mode,strcmp(bind_mode,"optional") ? "the failure is logged by name and every endpoint "
               "stays off" : "the missing unregisters are logged by name and the endpoints work");
    } else {
        init_builds_each_endpoints_delegate();
        sends();
        registration();
        delivery();
        guests_and_peers();
        puts("PASS unet_public: one delegate per endpoint, plain and isolated sends (only into a clear channel 0, ending the "
             "packet; a refused flush reported), a raising SendBytes, registration per side with new clients, a refused "
             "registration and sticky collisions (a consuming endpoint still taking a clean later client or restarted server), owner-checked "
             "unregister, delivery to the endpoint's own function with the sender's verdict and the payload bounds (len "
             "always the frame's) and none after a collision, the guest walk and the peer table (object and id)");
    }
    if(fx_out)fclose(fx_out);
    if(errors){printf("unet_public tests: %d failures of %d checks\n",errors,checks);return 1;}
    printf("PASS unet_public: %d checks\n",checks);return 0;
}
