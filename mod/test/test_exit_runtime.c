/* Executes real exit detours against small checked-layout fixtures. */
#include <stdio.h>
#include <stdarg.h>
#include "../src/features/exit_session.c"
static int errors,active=1,local,original_calls,save_calls,published,created_flags;
static int departed_calls,local_end_calls;
void wl3_conversation_departing(void){++departed_calls;}
static int rendered_who,rendered_targets;
static unsigned char manager_mem[256],client_mem[32];
static void *test_upstream,*rooted_conn;
static bool test_connected=true;
static int failed_closed_calls;
static const MethodInfo *connection_token=(const MethodInfo *)3,*connected_token=(const MethodInfo *)4;
void wl3_fail_closed(const char *why){(void)why;++failed_closed_calls;}
int wl3_static_get(Il2CppClass *c,const char *name,void *out) {
    (void)c;(void)name;*(void **)out=manager_mem;return 1;
}
uint32_t wl3_gc_handle(Il2CppObject *o,int pin){(void)pin;rooted_conn=o;return o?1:0;}
Il2CppObject *wl3_gc_target(uint32_t h){return h?(Il2CppObject *)rooted_conn:NULL;}
void wl3_gc_free(uint32_t h){(void)h;}
void *wl3_rva(DWORD rva){(void)rva;return NULL;}
static void *fake_connection(void *o,const MethodInfo *m){(void)o;(void)m;return test_upstream;}
static bool fake_connected(void *o,const MethodInfo *m){(void)o;(void)m;return test_connected;}
static bool server=true;
static unsigned char handler[64],request_msg[64],global_msg[64],save_state[32];
static unsigned char entries[3][48],connections_mem[3][16];
static int used[3];
static const MethodInfo *find_token=(const MethodInfo *)1,*publish_token=(const MethodInfo *)2;
#define CHECK(x) do {if(!(x)){printf("FAIL exit runtime line %d: %s\n",__LINE__,#x);++errors;}}while(0)
void wl3_log(const char *f,...) {(void)f;}
int wl3_feature_active(const wl3_feature *f) {(void)f;return active;}
int wl3_local_faction(void) {return local;}
int wl3_player_faction_count(void) {return 2;}
size_t wl3_players_snapshot(wl3_player *out,size_t cap) {
    if(cap<2)return 0;memset(out,0,sizeof(*out)*2);out[0].faction=0;out[1].faction=1;return 2;
}
int wl3_faction_for_connection(const void *p) {return p==connections_mem[0]?0:p==connections_mem[1]?1:p==connections_mem[2]?232:-1;}
int wl3_store_reference(Il2CppObject *o,void **s,void *v) {(void)o;*s=v;return 1;}
Il2CppClass *wl3_class(const char *ns,const char *name) {(void)ns;(void)name;return NULL;}
static Il2CppClass *fake_parent(Il2CppClass *c) {(void)c;return NULL;}
FARPROC wl3_il2cpp_export(const char *n) {(void)n;return (FARPROC)fake_parent;}
static bool fake_lookup(void *d,int bit,void **entry,const MethodInfo *m) {
    int i=wl3_exit_index(bit);(void)d;(void)m;
    if(i<0 || !used[i])return false;*entry=entries[i];return true;
}
static bool fake_remove(void *d,int bit,const MethodInfo *m) {
    int i=wl3_exit_index(bit);bool existed;(void)d;(void)m;
    if(i<0)return false;existed=used[i]!=0;used[i]=0;return existed;
}
static void fake_publish(void *msg,void *identifier,const MethodInfo *m) {
    (void)identifier;(void)m;++published;
    CHECK(WL3_FIELD(int,msg,0x18)==WL3_FIELD(int,msg,0x1c) || WL3_FIELD(int,msg,0x1c)==7);
}
const MethodInfo *wl3_method(Il2CppClass *c,const char *n,int count) {
    (void)c;(void)count;return strcmp(n,"TryGetValue")==0?find_token:publish_token;
}
const MethodInfo *wl3_method_quiet(Il2CppClass *c,const char *n,int count) {return wl3_method(c,n,count);}
void *wl3_method_pointer(const MethodInfo *m) {
    if(m==connection_token)return (void *)fake_connection;
    if(m==connected_token)return (void *)fake_connected;
    return m==find_token?(void *)fake_lookup:(void *)fake_publish;
}
static bool fake_server(const MethodInfo *m) {(void)m;return server;}
static bool fake_flags(int mask,const MethodInfo *m) {(void)m;return (mask&(local==0?1:2))!=0;}
static void *fake_create(int id,int where,const MethodInfo *m) {
    (void)m;WL3_FIELD(void *,request_msg,0x10)=connections_mem[2];
    WL3_FIELD(int,request_msg,0x18)=2;WL3_FIELD(int,request_msg,0x1c)=id;WL3_FIELD(int,request_msg,0x20)=where;
    return request_msg;
}
static void *fake_global(int who,int targets,bool saved,const MethodInfo *m) {
    (void)m;created_flags=targets;WL3_FIELD(void *,global_msg,0)=(void *)1;
    WL3_FIELD(int,global_msg,0x18)=who;WL3_FIELD(int,global_msg,0x1c)=targets;WL3_FIELD(bool,global_msg,0x20)=saved;
    return global_msg;
}
static void fake_record(void *self,int bit,int req,int type,int where,const MethodInfo *m) {
    int i=wl3_exit_index(bit);(void)self;(void)m;++original_calls;
    CHECK(i>=0);if(i<0)return;used[i]=1;
    WL3_FIELD(int,entries[i],0x10)=bit;WL3_FIELD(int,entries[i],0x14)=type;
    WL3_FIELD(int,entries[i],0x18)=req;WL3_FIELD(int,entries[i],0x1c)=where;
}
static void fake_request(void *self,void *msg,const MethodInfo *m) {(void)self;(void)msg;(void)m;++original_calls;}
static void fake_save(void *self,void *msg,const MethodInfo *m) {
    ++save_calls;record_detour(self,WL3_FIELD(int,msg,0x18),WL3_FIELD(int,msg,0x1c),1,WL3_FIELD(int,msg,0x20),m);
}
static void fake_render(void *self,void *msg,const MethodInfo *m) {
    (void)self;(void)m;++original_calls;rendered_who=WL3_FIELD(int,msg,0x18);rendered_targets=WL3_FIELD(int,msg,0x1c);
    CHECK(flags_detour(rendered_targets,NULL));
    CHECK(flags_detour(rendered_who,NULL)==(rendered_who!=0));
}
static void fake_object(void *self,const MethodInfo *m) {(void)self;(void)m;++original_calls;}
static void fake_end_local(void *self,const MethodInfo *m){(void)self;(void)m;++local_end_calls;}
static void fake_finish(void *self,bool success,const MethodInfo *m) {(void)self;(void)success;(void)m;++original_calls;}
static int fake_initiators(void *self,const MethodInfo *m) {(void)self;(void)m;return 1;}
static int reconcile_calls;
static int fake_reconcile(void) {++reconcile_calls;return 1;}
#include "test_exit_h1.c"
int main(void) {
    int before,i;
    request_create_original=fake_create;save_create_original=fake_create;global_create_original=fake_global;
    flags_original=fake_flags;record_original=fake_record;request_original=fake_request;save_original=fake_save;
    exit_original=fake_render;started_original=fake_request;disconnect_original=fake_request;
    evaluate_original=fake_object;finish_original=fake_finish;is_server=fake_server;initiators=fake_initiators;
    server_active=fake_server;
    exit_publish=fake_publish;publish_m=publish_token;
    request_lookup=fake_lookup;lookup_m=find_token;
    request_remove=fake_remove;
    combat_exit_original=fake_request;exit_event_class=(Il2CppClass *)1;
    conversation_end_original=fake_object;conversation_end_local=fake_end_local;handler_reset_original=fake_object;
    presence_original=fake_object;
    WL3_FIELD(void *,handler,0x20)=handler;WL3_FIELD(void *,handler,0x10)=save_state;
    local=232;request_create_detour(7,0,NULL);
    CHECK(WL3_FIELD(int,request_msg,0x18)==4 && WL3_FIELD(void *,request_msg,0x10)==NULL);
    local=1;save_create_detour(7,0,NULL);CHECK(WL3_FIELD(int,request_msg,0x18)==2);
    puts("PASS exit runtime: both pooled request Create paths clear stale transport provenance");
    local=0;
    for(i=1;i<3;i++) {
        WL3_FIELD(void *,request_msg,0x10)=connections_mem[i];WL3_FIELD(int,request_msg,0x18)=1; /* spoof host */
        save_detour(handler,request_msg,NULL);
        CHECK(WL3_FIELD(int,request_msg,0x18)==(1<<i));
    }
    CHECK(used[1] && used[2] && save_calls==2);
    CHECK(WL3_FIELD(int,entries[1],0x18)==7 && WL3_FIELD(int,entries[2],0x18)==7);
    WL3_FIELD(int,entries[1],0x20)=44;
    record_detour(handler,2,7,1,0,NULL);CHECK(WL3_FIELD(int,entries[1],0x20)==44);
    record_detour(handler,2,8,2,1,NULL);CHECK(WL3_FIELD(int,entries[1],0x20)==-1);
    CHECK(WL3_FIELD(int,entries[2],0x18)==7 && WL3_FIELD(int,entries[2],0x14)==1);
    WL3_FIELD(void *,request_msg,0x10)=(void *)123;save_detour(handler,request_msg,NULL);CHECK(save_calls==2);
    puts("PASS exit runtime: transport overrides spoofed initiator; equal guest IDs occupy separate dictionary slots");
    fake_global(4,4,false,NULL);before=original_calls;
    local=0;exit_detour(handler,global_msg,NULL);local=1;exit_detour(handler,global_msg,NULL);
    CHECK(original_calls==before);local=232;exit_detour(handler,global_msg,NULL);
    CHECK(original_calls==before+1 && rendered_who==2 && rendered_targets==2);
    CHECK(departed_calls==1 && individual_guest_exit);
    server=false;conversation_end_detour(handler,NULL);CHECK(local_end_calls==1);server=true;
    CHECK(WL3_FIELD(int,global_msg,0x18)==4 && WL3_FIELD(int,global_msg,0x1c)==4 && presentation_depth==0);
    fake_global(1,7,true,NULL);exit_detour(handler,global_msg,NULL);CHECK(rendered_who==0);
    CHECK(WL3_FIELD(int,global_msg,0x18)==1 && WL3_FIELD(int,global_msg,0x1c)==7);
    global_create_detour(4,3,true,NULL);CHECK(created_flags==7);
    local=0;fake_global(4,4,false,NULL);before=original_calls;combat_exit_detour(handler,global_msg,NULL);CHECK(original_calls==before);
    WL3_FIELD(void *,global_msg,0)=(void *)2;combat_exit_detour(handler,global_msg,NULL);CHECK(original_calls==before+1);
    WL3_FIELD(void *,global_msg,0)=(void *)1;local=232;combat_exit_detour(handler,global_msg,NULL);CHECK(original_calls==before+2);
    puts("PASS exit runtime: folded combat subscriber filters targeted ExitGame only; StartedSaveExit still cleans up");
    puts("PASS exit runtime: B-only exit reaches B; popup projection restores canonical flags; session broadcast includes B");
    local=0;WL3_FIELD(void *,request_msg,0x10)=connections_mem[2];
    before=published;request_detour(handler,request_msg,NULL);CHECK(published==before+1 && created_flags==4);
    CHECK(!used[2] && used[1]);
    before=original_calls;disconnect_detour(handler,request_msg,NULL);evaluate_detour(handler,NULL);CHECK(original_calls==before);
    WL3_FIELD(int,handler,0x28)=1;finish_detour(handler,true,NULL);CHECK(WL3_FIELD(int,handler,0x28)==1);
    CHECK(WL3_FIELD(bool,save_state,0x10) && WL3_FIELD(bool,save_state,0x11));
    before=published;finish_detour(handler,false,NULL);CHECK(published==before+1 && created_flags==7 && WL3_FIELD(int,handler,0x28)==2);
    puts("PASS exit runtime: guest exit/disconnect preserves host; successful host save waits for transfer completion");
    wl3_exit_set_ownership_reconciler(fake_reconcile);presence_detour(handler,NULL);CHECK(reconcile_calls==1);
    puts("PASS exit runtime: ownership reconciliation seam runs on periodic server callback");
    active=0;before=original_calls;
    request_detour(NULL,NULL,NULL);disconnect_detour(NULL,NULL,NULL);evaluate_detour(NULL,NULL);finish_detour(NULL,true,NULL);
    CHECK(original_calls==before+4);global_create_detour(2,3,true,NULL);CHECK(created_flags==3);
    puts("PASS exit runtime: inactive hooks preserve vanilla without reading feature fields");
    active=1;handler_reset_detour(handler,NULL);CHECK(!individual_guest_exit);
    puts("PASS exit runtime: individual guest departure delegates seat retirement/local end; next session clears scope");
    run_h1_tests();
    return errors?1:0;
}
