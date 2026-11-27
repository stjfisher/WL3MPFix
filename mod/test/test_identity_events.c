/* Execute the real sender queue against managed endpoint fixtures. */
#include <windows.h>
static ULONGLONG clock_now=1000000;
static ULONGLONG test_tick(void) {return clock_now;}
#define GetTickCount64 test_tick
#include "../src/features/identity_events.c"
#include <assert.h>
#include <stdio.h>
static unsigned char peer[128],local[128],other[128],transport[64],event[64],writer[32],array[128],replay[128];
static void *roots[4096];static unsigned next_root=1;
static unsigned char expected_bytes[1024];
static bool yes=true,present=true,send_ok=true,serialize_ok=true;
static int ordinary,delivered,replayed;
static bool slow_send;
void wl3_log(const char *fmt,...) {(void)fmt;}
int wl3_feature_active(const wl3_feature *f) {(void)f;return 1;}
Il2CppClass *wl3_class(const char *n,const char *c) {(void)n;(void)c;return (Il2CppClass *)1;}
const MethodInfo *wl3_method(Il2CppClass *c,const char *n,int a) {(void)c;(void)n;(void)a;return NULL;}
void *wl3_method_pointer(const MethodInfo *m) {(void)m;return NULL;}
FARPROC wl3_il2cpp_export(const char *n) {(void)n;return NULL;}
uint32_t wl3_gc_handle(Il2CppObject *o,int pin) {(void)pin;assert(next_root<WL3_COUNT(roots));roots[next_root]=o;return next_root++;}
Il2CppObject *wl3_gc_target(uint32_t h) {return roots[h];}
void wl3_gc_free(uint32_t h) {assert(roots[h]);roots[h]=NULL;}
Il2CppObject *wl3_object_new(Il2CppClass *c) {(void)c;return (Il2CppObject *)writer;}
Il2CppArray *wl3_array_new(Il2CppClass *c,size_t n) {(void)c;assert(n<=96);F(size_t,replay,0x18)=n;return (Il2CppArray *)replay;}
bool wl3_is_guest_faction(int f) {return f==1 || f==232;}
int wl3_faction_for_connection(const void *c) {return c==peer?232:-1;}
int wl3_ui_count(void *o) {(void)o;return 3;}
void *wl3_ui_item(void *o,int i) {(void)o;return i==0?local:i==1?other:present?peer:NULL;}
void *wl3_ui_unbox(void *o) {return o;}
void *wl3_ui_call(void *o,const char *n,int c,void **a) {(void)o;(void)n;(void)c;(void)a;return NULL;}
void wl3_ui_utf8(void *s,char *out,size_t n) {(void)s;strcpy_s(out,n,"fixture");}
static const MethodInfo *virt(void *o,const MethodInfo *m) {(void)o;return m;}
int wl3_ui_invoke_checked(const MethodInfo *m,void *o,void **a,void **out) {
    if(out)*out=NULL;
    if(m==serialize && !serialize_ok)return 0;
    if(m==to_array && out)*out=array;
    if(m==send_m){assert(o==local || o==other);assert(*(short *)a[0]==0x2c1a);++delivered;if(out)*out=&yes;}
    if(m==send_bytes_m){assert(o==peer);assert(*(int *)a[1]==8);assert(((unsigned char *)a[0])[0x24]==expected_bytes[replayed]);++replayed;if(slow_send)clock_now+=251;if(out)*out=&send_ok;}
    return 1;
}
void *wl3_ui_invoke(const MethodInfo *m,void *o,void **a) {(void)m;(void)o;(void)a;return local;}
static bool original_send(int16_t t,void *o,const MethodInfo *m) {(void)t;(void)o;(void)m;++ordinary;return true;}
void *wl3_rva(DWORD rva) {assert(rva==0x1F79EC0);return (void *)original_send;}
static void setup(void) {
    size_t i;for(i=0;i<WL3_COUNT(event_types);++i)event_types[i].klass=(Il2CppClass *)(uintptr_t)(100+i);
    F(Il2CppClass *,event,0)=event_types[0].klass;F(void *,transport,0x20)=event;
    writer_ctor=(const MethodInfo *)1;start_message=(const MethodInfo *)2;finish_message=(const MethodInfo *)3;
    serialize=(const MethodInfo *)4;to_array=(const MethodInfo *)5;send_m=(const MethodInfo *)6;send_bytes_m=(const MethodInfo *)7;
    virtual_method=virt;F(int,peer,0x60)=2;F(size_t,array,0x18)=8;array[0x24]=42;
    ordinary=delivered=replayed=0;present=serialize_ok=send_ok=true;slow_send=false;memset(expected_bytes,42,sizeof(expected_bytes));
}
int main(void) {
    setup();assert(send_all(0x2c1a,transport,NULL) && ordinary==1);
    assert(wl3_rejoin_events_begin(peer) && !wl3_rejoin_events_begin(peer));
    assert(send_all(0x2c1a,transport,NULL) && delivered==2 && !replayed && pending_count==1);
    array[0x24]=99;assert(wl3_rejoin_events_finish(true) && replayed==1 && !peer_root);
    puts("PASS T17 native local/A delivery; B deferred immutable bytes replay once after commit");
    setup();assert(wl3_rejoin_events_begin(peer));send_all(0x2c1a,transport,NULL);assert(wl3_rejoin_events_finish(false) && !replayed && !peer_root);
    setup();assert(wl3_rejoin_events_begin(peer));send_all(0x2c1a,transport,NULL);present=false;assert(!wl3_rejoin_events_finish(true) && !replayed);
    setup();assert(wl3_rejoin_events_begin(peer));send_all(0x2c1a,transport,NULL);send_ok=false;assert(!wl3_rejoin_events_finish(true));
    puts("PASS T17 abort discards, retired peer never receives, failed replay refuses commit");
    setup();assert(wl3_rejoin_events_begin(peer));serialize_ok=false;send_all(0x2c1a,transport,NULL);assert(!wl3_rejoin_events_healthy() && delivered==2);wl3_rejoin_events_finish(false);
    setup();assert(wl3_rejoin_events_begin(peer));pending_count=WL3_COUNT(pending);send_all(0x2c1a,transport,NULL);assert(!wl3_rejoin_events_healthy());wl3_rejoin_events_finish(false);
    setup();assert(wl3_rejoin_events_begin(peer));F(Il2CppClass *,event,0)=(Il2CppClass *)2;send_all(0x2c1a,transport,NULL);assert(ordinary==1 && !pending_count);wl3_rejoin_events_finish(false);
    puts("PASS T17 bounded queue/serialization fail closed; unrelated events unchanged");
    setup();assert(wl3_rejoin_events_begin(peer));
    {size_t i;for(i=0;i<WL3_COUNT(event_types);++i) {
        F(Il2CppClass *,event,0)=event_types[i].klass;array[0x24]=(unsigned char)i;expected_bytes[i]=(unsigned char)i;
        assert(send_all(0x2c1a,transport,NULL));
        /* Bootstrap/control types bypass the queue without draining it. */
        F(Il2CppClass *,event,0)=(Il2CppClass *)0xffff;assert(send_all(0x2c1a,transport,NULL));
     }
     assert(pending_count==WL3_COUNT(event_types)-1 && delivered==2*(int)WL3_COUNT(event_types));
     memset(array+0x20,0xff,8);assert(wl3_rejoin_events_finish(true));assert(replayed==(int)WL3_COUNT(event_types)-1);}
    puts("PASS T17 fix1 72 scene classes replay immutable FIFO; control passes; joining cosmetic omitted only on B");
    setup();assert(wl3_rejoin_events_begin(peer));F(size_t,array,0x18)=4097;send_all(0x2c1a,transport,NULL);assert(!wl3_rejoin_events_healthy());wl3_rejoin_events_finish(false);
    setup();assert(wl3_rejoin_events_begin(peer));started=GetTickCount64()-180001;assert(!wl3_rejoin_events_healthy());assert(!wl3_rejoin_events_finish(true));
    setup();assert(wl3_rejoin_events_begin(peer));send_all(0x2c1a,transport,NULL);send_all(0x2c1a,transport,NULL);slow_send=true;
    assert(!wl3_rejoin_events_finish(true) && replayed==1 && !peer_root);
    setup();assert(wl3_rejoin_events_begin(peer));send_all(0x2c1a,transport,NULL);slow_send=true;
    assert(!wl3_rejoin_events_finish(true) && replayed==1 && !peer_root);
    {size_t i;for(i=1;i<next_root;++i)assert(!roots[i]);}
    puts("PASS T17 fix1 oversize/180s expiry/250ms replay budget refuse rejoin, all retained roots released");
    return 0;
}
