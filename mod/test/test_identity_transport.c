/* Exercise the real native queue/retirement implementation with a tiny managed
 * heap stand-in. No copied decision algorithm; game methods are mock endpoints. */
#include "../src/features/identity_assign.c"
#include "../src/game/protocol.c"
#include <assert.h>
#include <stdlib.h>
static void *test_roots[4096];
static unsigned test_next=1,test_live,test_delivered,test_disconnected;
static bool test_reset_during_receive;
static int test_failed_closed,test_max_players=3;
static wl3_feature *test_features[]={&identity_assign};
wl3_feature *const *wl3_registry_begin(void) {return test_features;}
wl3_feature *const *wl3_registry_end(void) {return test_features+WL3_COUNT(test_features);}
void wl3_fail_closed(const char *why) {(void)why;test_failed_closed=1;}
int wl3_failed_closed(void) {return test_failed_closed;}
void wl3_identity_rejoin_tick(void) { }
void wl3_identity_rejoin_disconnected(void) { }
int wl3_max_players(void) { return test_max_players; }
const wl3_config *wl3_settings(void) { static wl3_config c={3,0,1,0};return &c; }
int wl3_local_test(void) { return 0; }
int wl3_local_slot(void) { return -1; }
int wl3_local_path(wchar_t *out,const wchar_t *relative) { (void)out;(void)relative;return 0; }
void wl3_log(const char *fmt,...) { (void)fmt; }
void wl3_debug(const char *fmt,...) { (void)fmt; }
int wl3_feature_active(const wl3_feature *f) { (void)f;return test_max_players>=3; }
Il2CppClass *wl3_class(const char *ns,const char *name) { (void)ns;(void)name;return NULL; }
const MethodInfo *wl3_method(Il2CppClass *c,const char *name,int argc) { (void)c;(void)name;(void)argc;return NULL; }
void *wl3_method_pointer(const MethodInfo *m) { return m?*(void **)m:NULL; }
FARPROC wl3_il2cpp_export(const char *name) { (void)name;return NULL; }
Il2CppString *wl3_string_new(const char *s) {(void)s;return NULL;}
void *wl3_rva(DWORD rva) { (void)rva;return NULL; }
int wl3_static_get(Il2CppClass *c,const char *name,void *out) { (void)c;(void)name;*(bool *)out=false;return 1; }
Il2CppArray *wl3_array_new(Il2CppClass *c,size_t n) {
    void *a=calloc(1,n+32);(void)c;assert(a);F(size_t,a,0x18)=n;return a;
}
uint32_t wl3_gc_handle(Il2CppObject *o,int pinned) {
    unsigned n=test_next++;(void)pinned;assert(n<WL3_COUNT(test_roots));test_roots[n]=o;++test_live;return n;
}
Il2CppObject *wl3_gc_target(uint32_t h) { assert(h<WL3_COUNT(test_roots));return test_roots[h]; }
void wl3_gc_free(uint32_t h) { assert(h && h<test_next && test_roots[h]);test_roots[h]=NULL;--test_live; }
static void receive_mock(void *conn,void *buffer,int count,int channel,const MethodInfo *m) {
    (void)conn;(void)m;assert(channel==0 && count==25);
    assert(!memcmp((char *)buffer+32,"_lid3|1.6.9.420+3p|payload",25));++test_delivered;
    if(test_reset_during_receive)reset();
}
static void dispose_mock(void *conn,const MethodInfo *m) { (void)conn;(void)m; }
static void disconnect_mock(void *conn,const MethodInfo *m) { (void)conn;(void)m;++test_disconnected; }
static void update_mock(const MethodInfo *m) { (void)m; }
int main(void) {
    unsigned char connection[160]={0},replacement[160]={0};void *input=wl3_array_new(NULL,25);
    void (*disconnect_ptr)(void *,const MethodInfo *)=disconnect_mock;
    pending_peer *p;
    F(int,connection,0x60)=1;F(int,replacement,0x60)=1;
    receive_original=receive_mock;conn_dispose_original=dispose_mock;conn_disconnect_original=dispose_mock;update_original=update_mock;
    disconnect_method=(const MethodInfo *)&disconnect_ptr;
    wl3_players_begin(false);root_replace(&upstream_root,connection);
    memcpy((char *)input+32,"_lid3|1.6.9.420+3p|payload",25);
    deliver(connection,input,25,0,NULL);assert(deferred_count==1 && !test_delivered);
    /* Simulate recycling/mutating the original packet and its eventual event. */
    memset((char *)input+32,0,25);wl3_players_set_local(1,"_lid3");replay();
    assert(test_delivered==1 && !deferred_count && !deferred_bytes && test_live==1);
    puts("PASS identity pending wire snapshot survives source recycle and preserves original payload");
    wl3_players_set_local(-1,NULL);memcpy((char *)input+32,"_lid3|1.6.9.420+3p|payload",25);
    deliver(connection,input,25,0,NULL);deliver(connection,input,25,0,NULL);
    wl3_players_set_local(1,"_lid3");test_reset_during_receive=true;replay();
    assert(test_delivered==2 && !deferred_count && !test_live && !upstream_root);
    puts("PASS identity reentrant StopClient drains queued roots once and aborts remaining replay");
    hosting=true;wl3_players_begin(true);
    assert(wl3_players_assign("debug:guest-a","_lid3",connection,1)==1);
    p=peer(connection,true);p->assigned=true;strcpy_s(p->ref,sizeof(p->ref),"_lid3");
    conn_dispose_detour(connection,NULL);assert(wl3_faction_for_connection_id(1)==-1 && !peer(connection,false));
    assert(wl3_players_assign("debug:guest-b","_lid6",replacement,1)==1);
    conn_disconnect_detour(replacement,NULL);assert(wl3_faction_for_connection_id(1)==-1);
    p=peer(replacement,true);strcpy_s(p->ref,sizeof(p->ref),"_lid6");p->since=GetTickCount64()-TIMEOUT_MS-1;
    update_detour(NULL);assert(test_disconnected==1 && !peer(replacement,false));
    update_detour(NULL);assert(test_disconnected==1 && !test_live);
    puts("PASS identity transport disposal releases reused connection ID and timeout retires exactly once");
    free(input);return 0;
}
