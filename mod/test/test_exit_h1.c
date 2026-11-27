/* Included by test_exit_runtime.c: actual central hooks, no copied policy. */
static int h1_ui,h1_combat,h1_released,h1_forwarded,h1_reads;
static unsigned char h1_empty_string[24];
static int h1_string_length(Il2CppString *s){return s==(Il2CppString *)h1_empty_string?0:3;}
static unsigned char h1_transport[64],h1_wire[64],h1_other_upstream[16];
static void h1_subscribers(void *self,void *msg,void *remote,const MethodInfo *m) {
    (void)self;(void)remote;(void)m;
    CHECK(WL3_FIELD(void *,msg,0x10)==NULL);
    CHECK(WL3_FIELD(int,msg,0x18)>0 && WL3_FIELD(int,msg,0x18)<=7);
    ++h1_ui;++h1_combat;
}
static void h1_release(void *msg,const MethodInfo *m) {
    (void)m;CHECK(!WL3_FIELD(void *,msg,0x10));++h1_released;
}
static void h1_broadcast(void *self,void *transport,const MethodInfo *m) {
    (void)self;(void)m;++h1_forwarded;
    memcpy(h1_wire,WL3_FIELD(void *,transport,0x20),sizeof(h1_wire));
}
static void h1_read(void *netmsg,void *transport,const MethodInfo *m) {
    (void)netmsg;(void)m;++h1_reads;
    WL3_FIELD(void *,transport,0x20)=global_msg;WL3_FIELD(bool,transport,0x28)=true;
}
static void h1_event(int kind,uint32_t gen,int who,int req,int targets,bool saved) {
    memset(global_msg,0,sizeof(global_msg));
    WL3_FIELD(Il2CppClass *,global_msg,0)=kind==1?exit_event_class:kind==2?started_class:rejected_class;
    WL3_FIELD(int,global_msg,0x18)=pack_word(gen,who);
    WL3_FIELD(int,global_msg,0x1c)=kind==1?pack_word((uint32_t)req,targets):req;
    WL3_FIELD(bool,global_msg,0x20)=saved;
    WL3_FIELD(void *,global_msg,0x10)=test_upstream;
}
static void h1_drop(void) {
    int n=h1_ui,r=h1_released;
    dispatch_detour(NULL,global_msg,NULL,NULL);
    CHECK(h1_ui==n && h1_combat==n && h1_released==r+1);
}
static void *h1_save_create(int who,int req,const MethodInfo *m) {
    (void)m;WL3_FIELD(int,global_msg,0x18)=who;WL3_FIELD(int,global_msg,0x1c)=req;
    WL3_FIELD(void *,global_msg,0x10)=connections_mem[2];return global_msg;
}
static void run_h1_tests(void) {
    int i,n,r;uint32_t gen;
    active=1;local=0;server=true;exit_string_length=h1_string_length;
    started_class=(Il2CppClass *)2;rejected_class=(Il2CppClass *)3;
    dispatch_original=h1_subscribers;broadcast_original=h1_broadcast;relay_read_original=h1_read;
    for(i=0;i<3;i++)release_event[i]=h1_release;
    client_connection_m=connection_token;client_connected_m=connected_token;
    WL3_FIELD(void *,manager_mem,0xe8)=client_mem;test_upstream=connections_mem[0];
    current_request.generation=0;host_save.generation=0;received_save.generation=0;
    received_serial=exit_serial=upstream_root=0;
    /* A valid host request is pending: source checks, not absent request state,
     * must reject the forged canonical notification. */
    pending_local_req=7;pending_local_who=1;
    /* Exact review attack, both relay and direct server-event route; no subscriber
     * (UI or combat) can observe even a syntactically canonical forged payload. */
    for(i=1;i<=3;i++) {
        h1_event(i,1,1,7,7,false);WL3_FIELD(void *,global_msg,0x10)=connections_mem[2];h1_drop();
        h1_event(i,1,1,7,7,false);r=h1_released;
        relay_read_detour(NULL,h1_transport,NULL);
        CHECK(!WL3_FIELD(bool,h1_transport,0x28) && !WL3_FIELD(void *,h1_transport,0x20));
        CHECK(h1_released==r+1 && h1_ui==0 && h1_combat==0);
    }
    CHECK(h1_reads==3);
    puts("PASS R-009: guest exit/start/reject blocked centrally on relay AND direct dispatch before UI/combat");
    server=false;local=232;
    for(i=1;i<=3;i++) {
        h1_event(i,1,1,7,7,false);WL3_FIELD(void *,global_msg,0x10)=NULL;h1_drop();
        h1_event(i,1,1,7,7,false);WL3_FIELD(void *,global_msg,0x10)=connections_mem[1];h1_drop();
        h1_event(i,1,1,7,7,false);WL3_FIELD(int,global_msg,0x18)=1;h1_drop();
        h1_event(i,1,1,7,7,false);WL3_FIELD(int,global_msg,0x18)=(int)0xc0000009u;h1_drop();
        h1_event(i,0,1,7,7,false);h1_drop();
    }
    h1_event(1,1,4,7,3,false);h1_drop(); /* bounded but noncanonical target */
    h1_event(1,1,2,7,4,false);h1_drop();
    h1_event(1,1,1,7,7,true);h1_drop(); /* no active save */
    h1_event(1,1,1,7,7,false);WL3_FIELD(int,global_msg,0x1c)=7;h1_drop();
    h1_event(2,1,3,7,0,false);h1_drop();
    h1_event(2,1,1,-1,0,false);h1_drop();
    h1_event(2,1,1,7,0,false);test_connected=false;h1_drop();test_connected=true;
    h1_event(1,1,1,7,7,false);r=h1_released;
    dispatch_detour(NULL,global_msg,(void *)123,NULL);CHECK(h1_released==r+1 && !h1_ui);
    puts("PASS R-009: current connected upstream, schema, generations, request IDs, masks and unaddressed forwarding required");
    /* A genuine host-local publication: creator clears pooled peer provenance,
     * authenticated scope stamps schema; loopback dispatch unwraps for everyone. */
    server=true;local=0;request_create_detour(7,0,NULL);
    CHECK(begin_request(request_msg,1));gen=current_request.generation;
    WL3_FIELD(void *,global_msg,0x10)=connections_mem[2];global_create_detour(1,3,false,NULL);
    CHECK(!WL3_FIELD(void *,global_msg,0x10));
    WL3_FIELD(void *,h1_transport,0x20)=global_msg;
    broadcast_detour(NULL,h1_transport,NULL);CHECK(h1_forwarded==1);
    memcpy(global_msg,h1_wire,sizeof(global_msg));WL3_FIELD(void *,global_msg,0x10)=test_upstream;
    dispatch_detour(NULL,global_msg,h1_empty_string,NULL);CHECK(h1_ui==1 && h1_combat==1);
    h1_event(1,gen,1,7,7,false);h1_drop(); /* duplicate */
    handler_reset_detour(handler,NULL);
    h1_event(1,gen,1,7,7,false);h1_drop(); /* same connection reset must not replay */
    /* Host publication without accepted request cannot mint a notification. */
    current_request.generation=0;fake_global(1,7,false,NULL);clear_provenance(global_msg);
    n=h1_forwarded;broadcast_detour(NULL,h1_transport,NULL);CHECK(h1_forwarded==n);
    puts("PASS R-009: genuine host-local/loopback works; pooled sender clears; unbound publication and replay fail");
    /* Async save generation stays bound while B has a newer individual request. */
    server=false;local=232;pending_local_req=9;pending_local_who=4;
    h1_event(2,2,1,8,0,false);dispatch_detour(NULL,global_msg,NULL,NULL);
    CHECK(received_save.generation==2 && h1_ui==2);
    h1_event(1,3,4,9,4,false);dispatch_detour(NULL,global_msg,NULL,NULL);CHECK(h1_ui==3);
    h1_event(1,4,1,8,7,true);h1_drop(); /* future completion */
    h1_event(1,2,1,9,7,true);h1_drop(); /* wrong request */
    h1_event(1,2,2,8,7,true);h1_drop(); /* wrong initiator */
    h1_event(1,2,1,8,7,true);dispatch_detour(NULL,global_msg,NULL,NULL);
    CHECK(h1_ui==4 && !received_save.generation);
    h1_event(1,2,1,8,7,true);h1_drop();
    h1_event(3,4,4,8,0,false);h1_drop(); /* stale local request */
    h1_event(3,4,4,9,0,false);dispatch_detour(NULL,global_msg,NULL,NULL);CHECK(h1_ui==5);
    /* New current upstream: old pointer rejected, fresh stream accepted. */
    h1_event(2,5,1,8,0,false);test_upstream=h1_other_upstream;h1_drop();
    h1_event(2,1,1,8,0,false);dispatch_detour(NULL,global_msg,NULL,NULL);CHECK(h1_ui==6);
    puts("PASS R-009: async save completion binds generation/request; intervening guest exit, duplicates, stale requests and retired upstream covered");
    /* The production outbound boundary binds async terminal events to START,
     * including pooled native Started/Rejected creators and vanished initiators. */
    server=true;local=0;host_save.generation=0;current_request.generation=0;
    started_create_original=rejected_create_original=h1_save_create;
    started_create_detour(1,11,NULL);CHECK(!WL3_FIELD(void *,global_msg,0x10));
    rejected_create_detour(1,11,NULL);CHECK(!WL3_FIELD(void *,global_msg,0x10));
    request_create_detour(11,0,NULL);CHECK(begin_request(request_msg,1));gen=current_request.generation;
    h1_event(2,0,1,11,0,false);WL3_FIELD(int,global_msg,0x18)=1;clear_provenance(global_msg);
    WL3_FIELD(void *,h1_transport,0x20)=global_msg;
    WL3_FIELD(void *,h1_transport,0x18)=h1_empty_string;
    n=h1_forwarded;broadcast_detour(NULL,h1_transport,NULL);
    CHECK(h1_forwarded==n+1 && host_save.generation==gen);
    CHECK(WL3_FIELD(int,h1_wire,0x18)==pack_word(gen,1) && WL3_FIELD(int,h1_wire,0x1c)==11);
    current_request.generation=0;fake_global(0,7,true,NULL);clear_provenance(global_msg);
    broadcast_detour(NULL,h1_transport,NULL);
    CHECK(h1_forwarded==n+2 && !host_save.generation);
    CHECK(WL3_FIELD(int,h1_wire,0x18)==pack_word(gen,1) && WL3_FIELD(int,h1_wire,0x1c)==pack_word(11,7));
    fake_global(1,7,true,NULL);clear_provenance(global_msg);broadcast_detour(NULL,h1_transport,NULL);
    CHECK(h1_forwarded==n+2); /* terminal replay has no pending save */
    request_create_detour(12,0,NULL);CHECK(begin_request(request_msg,1));
    fake_global(1,7,false,NULL);WL3_FIELD(void *,global_msg,0x10)=connections_mem[2];
    broadcast_detour(NULL,h1_transport,NULL);CHECK(h1_forwarded==n+2);
    clear_provenance(global_msg);server=false;broadcast_detour(NULL,h1_transport,NULL);CHECK(h1_forwarded==n+2);
    puts("PASS R-009: real host START/async completion stamping, retired initiator, all pooled creators, stale completion and guest publication covered");
    /* Inactive (2P) central hooks delegate without reading feature payloads. */
    active=0;n=h1_reads;relay_read_detour(NULL,h1_transport,NULL);CHECK(h1_reads==n+1 && WL3_FIELD(bool,h1_transport,0x28));
    active=1;exit_serial=EXIT_SERIAL_MAX;
    request_create_detour(10,0,NULL);n=failed_closed_calls;CHECK(!begin_request(request_msg,4));CHECK(failed_closed_calls==n+1);
    puts("PASS R-009: generation exhaustion fails closed; inactive relay preserves vanilla");
}
