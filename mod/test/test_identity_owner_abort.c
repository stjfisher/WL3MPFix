/* Compile the REAL ownership map implementation to verify the R003 interaction.
 * Suppress feature registration only: this fixture calls the real load detour. */
#include "../src/core/framework.h"
#undef WL3_REGISTER
#define WL3_REGISTER(id)
#pragma warning(disable:4505)
#include "../src/features/own_save.c"
#include <assert.h>
#include <stdio.h>
int wl3_feature_active(const wl3_feature *f) {(void)f;return 1;}
void wl3_log(const char *fmt,...) {(void)fmt;}
int wl3_own_slot(int f) {return f==0?0:f==1?1:f==232?2:-1;}
void *wl3_rva(DWORD r) {(void)r;return NULL;}
Il2CppClass *wl3_class(const char *s,const char *n) {(void)s;(void)n;return NULL;}
const MethodInfo *wl3_method(Il2CppClass *c,const char *n,int a) {(void)c;(void)n;(void)a;return NULL;}
void *wl3_method_pointer(const MethodInfo *m) {(void)m;return NULL;}
ptrdiff_t wl3_field_offset(Il2CppClass *c,const char *n) {(void)c;(void)n;return -1;}
bool wl3_is_player_faction(int f) {return wl3_own_slot(f)>=0;}
int wl3_local_faction(void) {return 0;}
bool wl3_player_present(int f) {(void)f;return true;}
int wl3_own_faction(void *p) {(void)p;return 0;}
int wl3_own_controller(int f,unsigned p) {(void)p;return f;}
bool wl3_own_sync_owners(const wl3_own_entry *e,size_t n) {(void)e;(void)n;return true;}
Il2CppClass *own_class(void *o) {(void)o;return NULL;}
void *own_game(void) {return NULL;}
void *own_singleton(const char *ns,const char *n) {(void)ns;(void)n;return NULL;}
int own_count(void *o) {(void)o;return 0;}
void *own_item(void *o,int i) {(void)o;(void)i;return NULL;}
unsigned own_present(void) {return 7;}
static void load_mock(void *s,void *d,const MethodInfo *m) {(void)s;(void)d;(void)m;}
int main(void) {
    unsigned char data[256]={0},pcs[64]={0},pc0[512]={0},pc1[512]={0},pc2[512]={0};
    wl3_own_remember(41,0);wl3_own_remember(58,1);wl3_own_remember(77,232);
    OF(void *,data,0x88)=pcs;OF(size_t,pcs,0x18)=3;
    OF(void *,pcs,0x20)=pc0;OF(void *,pcs,0x28)=pc1;OF(void *,pcs,0x30)=pc2;
    OF(int,pc1,0x124)=1;OF(int,pc2,0x124)=232;load_original=load_mock;
    load_detour(NULL,data,NULL);
    assert(desired(77,0)==0 && intended_count==3 && desired(2,0)==232);
    puts("REPRO R003 real own_save load replaces sparse runtime IDs before reentry; abort needs checkpoint registration");
    return 0;
}
