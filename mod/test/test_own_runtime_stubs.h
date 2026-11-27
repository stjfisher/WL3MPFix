/* Shared checked-layout fixtures for actual ownership control receivers. */
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
static int test_local,test_active=1,test_finished,test_sent,test_closed;
static unsigned test_present=7;
static bool test_open=true;
static unsigned char test_game[256],test_trade[128],test_pc[7][0x450],test_event[64];
typedef struct {int count;void *items[6];} test_list;
static test_list test_pcs,test_host,test_guest;
static void *test_roots[64];
void wl3_log(const char *f,...) {(void)f;}
void wl3_fail_closed(const char *s) {(void)s;++test_closed;}
int wl3_feature_active(const wl3_feature *f) {(void)f;return test_active;}
int wl3_local_faction(void) {return test_local;}
bool wl3_player_present(int f) {int slot=wl3_own_slot(f);return slot>=0 && (test_present&(1u<<slot));}
bool wl3_is_player_faction(int f) {return wl3_own_slot(f)>=0;}
unsigned own_present(void) {return test_present;}
int wl3_own_faction(void *p) {return p?OF(int,p,0x164):-1;}
bool wl3_own_is_ranger(void *p) {return p && OF(int,p,0x440)<=0;} /* fixture virtual result differs from base cache */
/* t43-squad-load: records intended-owner writes (test_own_trade_remember.c checks them). */
static int test_remember_count,test_remember_id[16],test_remember_f[16];
void wl3_own_remember(int id,int f) {if(test_remember_count<16) {test_remember_id[test_remember_count]=id;test_remember_f[test_remember_count]=f;}++test_remember_count;}
void wl3_own_creation_prepare(void *s) {(void)s;}
Il2CppClass *own_class(void *p) {(void)p;return NULL;}
const MethodInfo *own_method(Il2CppClass *c,const char *n,int a) {(void)c;(void)n;(void)a;return NULL;}
void *own_invoke(const MethodInfo *m,void *s,void **a,bool *ok) {(void)m;(void)s;(void)a;*ok=true;return test_event;}
void *own_game(void) {return test_game;}
void *own_singleton(const char *ns,const char *n) {(void)ns;(void)n;return NULL;}
int own_count(void *p) {return p?((test_list *)p)->count:0;}
void *own_item(void *p,int i) {test_list *l=p;return l && i>=0 && i<l->count?l->items[i]:NULL;}
bool own_call(void *p,const char *n,int c,void **a) {
    test_list *l=p;(void)c;
    if(!strcmp(n,"Clear"))l->count=0;
    else if(!strcmp(n,"Add")) {assert(l->count<6);l->items[l->count++]=a[0];}
    return true;
}
bool own_publish(void *e,bool n) {(void)e;(void)n;return true;}
uint32_t wl3_gc_handle(Il2CppObject *p,int pin) {unsigned i;(void)pin;for(i=1;i<64;++i)if(!test_roots[i]) {test_roots[i]=p;return i;}return 0;}
Il2CppObject *wl3_gc_target(uint32_t h) {return h<64?test_roots[h]:NULL;}
void wl3_gc_free(uint32_t h) {if(h<64)test_roots[h]=NULL;}
Il2CppClass *wl3_class(const char *ns,const char *n) {(void)ns;(void)n;return NULL;}
const MethodInfo *wl3_method(Il2CppClass *c,const char *n,int a) {(void)c;(void)n;(void)a;return NULL;}
static uint32_t test_netid(void *p,const MethodInfo *m) {(void)m;return (uint32_t)OF(int,p,0x360)+100;}
void *wl3_method_pointer(const MethodInfo *m) {(void)m;return (void *)test_netid;}
Il2CppObject *wl3_object_new(Il2CppClass *c) {(void)c;return NULL;}
Il2CppArray *wl3_array_new(Il2CppClass *c,size_t n) {(void)c;(void)n;return NULL;}
FARPROC wl3_il2cpp_export(const char *s) {(void)s;return NULL;}
ptrdiff_t wl3_field_offset(Il2CppClass *c,const char *n) {(void)c;(void)n;return -1;}
int wl3_static_get(Il2CppClass *c,const char *n,void *out) {(void)c;(void)n;*(void **)out=NULL;return 0;}
int wl3_store_reference(Il2CppObject *p,void **s,void *v) {(void)p;*s=v;return 1;}
static bool test_isopen(void *p,const MethodInfo *m) {(void)p;(void)m;return test_open;}
void *wl3_rva(DWORD r) {assert(r==0x2b912e0);return (void *)test_isopen;}
void *wl3_ui_call(void *p,const char *n,int c,void **a) {(void)p;(void)n;(void)c;(void)a;return &test_open;}
void *wl3_ui_unbox(void *p) {return p;}
void *wl3_ui_get(void *p,const char *n) {(void)p;(void)n;return NULL;}
int wl3_ui_read(void *p,const char *n,void *out) {(void)p;(void)n;(void)out;return 0;}
int wl3_ui_store(void *p,const char *n,void *v) {(void)p;(void)n;(void)v;return 1;}
void wl3_ui_active(void *p,int a) {(void)p;(void)a;}
void wl3_ui_label(void *p,int f) {(void)p;(void)f;}
void *wl3_ui_clone(void *p,void *par,const char *name,float y) {(void)p;(void)par;(void)name;(void)y;return NULL;}
int wl3_netmsg_register(uint16_t t,wl3_netmsg_handler h,unsigned f) {(void)t;(void)h;(void)f;return 1;}
int wl3_netmsg_sender_faction(void *p) {return p==(void *)1?0:p==(void *)2?1:p==(void *)3?232:-1;}
int wl3_netmsg_send_to_server(uint16_t t,const void *p,size_t n) {(void)t;(void)p;(void)n;++test_sent;return 1;}
int wl3_netmsg_broadcast_to_clients(uint16_t t,const void *p,size_t n,void *e) {(void)t;(void)p;(void)n;(void)e;return 2;}
static void test_finish(void *p,const MethodInfo *m) {(void)p;(void)m;++test_finished;}
static void test_setup(void) {
    int i;test_pcs.count=3;for(i=0;i<3;++i) {test_pcs.items[i]=test_pc[i];OF(int,test_pc[i],0x360)=i;OF(int,test_pc[i],0x164)=i==2?232:i;}
    OF(void *,test_game,0x78)=&test_pcs;OF(void *,test_trade,0x18)=&test_host;OF(void *,test_trade,0x20)=&test_guest;
}

