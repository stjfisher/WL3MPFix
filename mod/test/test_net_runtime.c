/* Exercise the actual detours with synthetic managed objects and a narrow IL2CPP bridge. */
#include <stdarg.h>
#include <string.h>
#include "../src/features/net_logic.c"
#include "../src/features/net_fixes.c"
static int errors,active=1,role,original_calls;
static Il2CppObject *roots[1024];
static unsigned char sender_mem[128],message_mem[64],peer_mem[4][128],cache_mem[64];
static unsigned char view_mem[32],list_mem[48];
static struct { net_array h; Il2CppObject *items[8]; } conn_array;
static struct { net_array h; int values[8]; } ack_array;
static struct { net_array h; Il2CppObject *items[2]; } chunk_array;
#define OBJ(p) ((Il2CppObject *)(p))
#define ASSERT(x) do { if(!(x)) {printf("FAIL net runtime line %d: %s\n",__LINE__,#x); ++errors;} } while(0)
void wl3_log(const char *fmt,...) { (void)fmt; }
void wl3_debug(const char *fmt,...) { (void)fmt; }
int wl3_feature_active(const wl3_feature *f) { (void)f;return active; }
uint32_t wl3_gc_handle(Il2CppObject *o,int pinned) { unsigned i;(void)pinned;for(i=1;i<WL3_COUNT(roots);i++) if(!roots[i]) {roots[i]=o;return i;} return 0; }
Il2CppObject *wl3_gc_target(uint32_t h) {return h<WL3_COUNT(roots)?roots[h]:NULL;}
void wl3_gc_free(uint32_t h) {if(h<WL3_COUNT(roots))roots[h]=NULL;}
int wl3_store_reference(Il2CppObject *o,void **slot,void *v) {(void)o;*slot=v;return 1;}
Il2CppArray *wl3_array_new(Il2CppClass *c,size_t n) {(void)c;if(n>8)return NULL;ack_array.h.length=n;return (Il2CppArray *)&ack_array;}
int wl3_static_get(Il2CppClass *c,const char *n,void *o) {(void)c;(void)n;*(Il2CppObject **)o=OBJ(cache_mem);return 1;}
Il2CppClass *wl3_class(const char *n,const char *c) {(void)n;(void)c;return NULL;}
const MethodInfo *wl3_method(Il2CppClass *c,const char *n,int a) {(void)c;(void)n;(void)a;return NULL;}
void *wl3_method_pointer(const MethodInfo *m) {(void)m;return NULL;}
ptrdiff_t wl3_field_offset(Il2CppClass *c,const char *n) {(void)c;(void)n;return -1;}
FARPROC wl3_il2cpp_export(const char *n) {(void)n;return NULL;}
static Il2CppObject *fake_connections(const MethodInfo *m) {(void)m;return OBJ(view_mem);}
static void fake_chunks(Il2CppObject *s,const MethodInfo *m) {(void)s;(void)m;}
static bool fake_step(Il2CppObject *s,const MethodInfo *m) {
    int i,state=WL3_FIELD(int,s,0x24),count=WL3_FIELD(int,s,0x20);(void)m;
    if(state==1) WL3_FIELD(int,s,0x24)=3;
    if(state==3 && WL3_FIELD(int,s,0x28)>=count) {
        for(i=0;i<count;i++)ack_array.values[i]=-1;
        chunks_detour(s,NULL); /* native MoveNext calls this before setting state=4 */
        WL3_FIELD(int,s,0x24)=4;
    }
    if(state==4) {
        for(i=0;i<count;i++) if(ack_array.values[i]<1) return true;
        WL3_FIELD(int,s,0x28)=0;WL3_FIELD(int,s,0x24)=5;
    }
    if(state==5 && WL3_FIELD(int,s,0x28)>=count) WL3_FIELD(int,s,0x24)=6;
    return WL3_FIELD(int,s,0x24)!=6;
}
static void fake_reset(Il2CppObject *s,const MethodInfo *m) {(void)s;(void)m;}
static bool fake_active(const MethodInfo *m) {(void)m;return role!=0;}
static uint64_t fake_action(Il2CppObject *s,Il2CppObject *a,const MethodInfo *m) {(void)m;++original_calls;return a?++WL3_FIELD(uint64_t,s,0x20):0;}
static void fake_connected(Il2CppObject *s,Il2CppObject *e,const MethodInfo *m) {(void)e;(void)m;WL3_FIELD(uint64_t,s,0x20)=0;}
static LONG WINAPI fake_random(void *h,unsigned char *p,ULONG n,ULONG f) {static uint64_t v=0x123400; (void)h;(void)f;if(n!=8)return -1;++v;memcpy(p,&v,8);return 0;}
static bool fake_server(Il2CppObject *s,const MethodInfo *m) {(void)m;return WL3_FIELD(unsigned char,s,0)!=0;}
static bool fake_local(Il2CppObject *s,const MethodInfo *m) {(void)m;return WL3_FIELD(unsigned char,s,1)!=0;}
static bool fake_authority(Il2CppObject *s,const MethodInfo *m) {(void)m;return WL3_FIELD(unsigned char,s,2)!=0;}
static void setup(int id) {
    int i;
    memset(sender_mem,0,sizeof(sender_mem));memset(message_mem,0,sizeof(message_mem));
    memset(&conn_array,0,sizeof(conn_array));memset(&ack_array,0,sizeof(ack_array));
    conn_array.h.length=8;ack_array.h.length=6;chunk_array.h.length=2;
    for(i=0;i<4;i++) WL3_FIELD(int,peer_mem[i],0x60)=i==0?0:i==1?2:5;
    conn_array.items[0]=OBJ(peer_mem[0]);conn_array.items[2]=OBJ(peer_mem[1]);conn_array.items[5]=OBJ(peer_mem[2]);
    WL3_FIELD(void *,view_mem,0x10)=list_mem;WL3_FIELD(void *,list_mem,0x10)=&conn_array;
    WL3_FIELD(int,list_mem,0x18)=6;
    WL3_FIELD(int,sender_mem,0x14)=id;WL3_FIELD(int,sender_mem,0x20)=6;WL3_FIELD(int,sender_mem,0x24)=1;
    WL3_FIELD(void *,sender_mem,0x30)=&ack_array;WL3_FIELD(void *,sender_mem,0x48)=&chunk_array;
    get_connections=fake_connections;step_original=fake_step;chunks_original=fake_chunks;reset_original=fake_reset;
}
static void ack_peer(int peer,int phase) {
    WL3_FIELD(void *,message_mem,0x10)=peer<0?NULL:peer_mem[peer];
    WL3_FIELD(int,message_mem,0x18)=WL3_FIELD(int,sender_mem,0x14);
    manager_receive(OBJ(message_mem),phase);
}
static int root_count(void) {int n=0;size_t i;for(i=0;i<WL3_COUNT(roots);i++)if(roots[i])++n;return n;}
int main(void) {
    uint64_t a,b,c,oldprefix;
    setup(10);ack_array.h.length=2; /* allocation predates third guest, raw list now has holes */
    ASSERT(step_detour(OBJ(sender_mem),NULL));
    ASSERT(ack_array.h.length==3);
    ASSERT(WL3_FIELD(int,sender_mem,0x20)==3 && root_count()==4);
    ack_peer(-1,3);ack_peer(1,3);ack_peer(1,3);
    ASSERT(WL3_FIELD(int,sender_mem,0x24)==3 && WL3_FIELD(int,sender_mem,0x28)==2);
    ack_peer(2,3);ASSERT(WL3_FIELD(int,sender_mem,0x24)==4);
    ack_peer(2,4);ASSERT(ack_array.values[2]==0 && ack_array.values[1]==-1);
    ack_peer(1,4);ack_peer(-1,4);
    ack_peer(2,4);ack_peer(1,4);ack_peer(-1,4);
    ASSERT(WL3_FIELD(int,sender_mem,0x24)==5);
    ack_peer(-1,5);ack_peer(1,5);ack_peer(2,5);
    ASSERT(WL3_FIELD(int,sender_mem,0x24)==6 && transfers==NULL && root_count()==0);
    puts("PASS net runtime queued third-guest growth, three-peer header/chunk/validation flow and root cleanup");
    setup(11);step_detour(OBJ(sender_mem),NULL);ack_peer(-1,3);
    conn_array.items[5]=OBJ(peer_mem[3]); /* new connection object reuses departed ID 5 */
    ack_peer(3,3);ASSERT(WL3_FIELD(int,sender_mem,0x24)==3);
    ack_peer(1,3);ASSERT(WL3_FIELD(int,sender_mem,0x24)==4 && ack_array.values[2]==2);
    ack_peer(3,4);ASSERT(ack_array.values[2]==2);
    ack_peer(-1,4);ack_peer(1,4);ack_peer(-1,4);ack_peer(1,4);
    ack_peer(-1,5);ack_peer(1,5);
    ASSERT(WL3_FIELD(int,sender_mem,0x24)==6 && root_count()==0);
    puts("PASS net runtime disconnect during header, sparse IDs, ID reuse exclusion, retired window");
    setup(12);step_detour(OBJ(sender_mem),NULL);reset_detour(NULL,NULL);
    ASSERT(root_count()==0 && transfers==NULL);
    WL3_FIELD(void *,message_mem,0x10)=peer_mem[1];local_message(OBJ(message_mem));
    ASSERT(WL3_FIELD(void *,message_mem,0x10)==NULL);
    puts("PASS net runtime reset cleanup and pooled event provenance clearing");
    get_active=fake_active;random_bytes=fake_random;action_original=fake_action;connected_original=fake_connected;
    role=0;a=static_take_detour(OBJ(message_mem),NULL);b=action_detour(OBJ(cache_mem),OBJ(message_mem),NULL);
    ASSERT(a && b==a+1 && original_calls==2);
    connected_detour(OBJ(cache_mem),NULL,NULL);c=take_detour(OBJ(cache_mem),NULL);ASSERT(c==b+1);
    WL3_FIELD(uint64_t,cache_mem,0x20)=0;c=static_take_detour(OBJ(message_mem),NULL);ASSERT(c==b+2);
    ASSERT(static_take_detour(NULL,NULL)==0 && original_calls==3);
    oldprefix=guest_prefix;guest_sequence=65535;c=next_ticket();ASSERT(c && guest_prefix!=oldprefix && guest_sequence==1);
    role=1;c=take_detour(OBJ(cache_mem),NULL);ASSERT(c>>63 && !(a>>63));
    oldprefix=host_prefix;host_sequence=65535;c=next_ticket();ASSERT(c && c>>63 && host_prefix!=oldprefix && host_sequence==1);
    role=0;c=next_ticket();ASSERT(c && !(c>>63)); /* old host tickets retain a different random namespace */
    puts("PASS net runtime all allocation entries, reset/reconnect monotonicity, range rotation and host partition");
    get_server=fake_server;get_local=fake_local;get_authority=fake_authority;
    memset(message_mem,0,sizeof(message_mem));ASSERT(adjusted_from(OBJ(message_mem),false));
    message_mem[1]=1;ASSERT(!adjusted_from(OBJ(message_mem),false));message_mem[1]=0;message_mem[2]=1;ASSERT(!adjusted_from(OBJ(message_mem),false));
    message_mem[0]=1;ASSERT(!adjusted_from(OBJ(message_mem),false));ASSERT(adjusted_from(OBJ(message_mem),true));
    puts("PASS net runtime issuer-object echo gate");
    while(ranges) {ticket_range *r=ranges;ranges=r->next;free(r);}
    printf("net runtime tests: %d failures\n",errors);
    return errors?1:0;
}
