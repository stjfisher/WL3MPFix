/* Optional negative build reproduces the exact pre-h1 Init failure branch. */
#ifdef WL3_TEST_LEGACY_FALLBACK
#define wl3_fail_closed wl3_fallback
#endif
#include "../src/features/identity_faction232.c"
#ifdef WL3_TEST_LEGACY_FALLBACK
#undef wl3_fail_closed
#endif
#include <assert.h>
#include <stdio.h>
static int failed,fallen,original_calls,number=233;
void wl3_fail_closed(const char *why) {(void)why;failed=1;}
void wl3_fallback(const char *why) {(void)why;fallen=1;}
int wl3_feature_active(const wl3_feature *f) {(void)f;return 1;}
int wl3_max_players(void) {return fallen?2:3;}
void wl3_log(const char *fmt,...) {(void)fmt;}
int wl3_local_faction(void) {return 0;}
bool wl3_is_player_faction(int f) {return f==0 || f==1 || f==232;}
Il2CppClass *wl3_class(const char *ns,const char *n) {(void)ns;(void)n;return NULL;}
const MethodInfo *wl3_method(Il2CppClass *c,const char *n,int count) {(void)c;(void)n;(void)count;return NULL;}
void *wl3_method_pointer(const MethodInfo *m) {(void)m;return NULL;}
FARPROC wl3_il2cpp_export(const char *n) {(void)n;return NULL;}
int wl3_static_set(Il2CppClass *c,const char *n,void *v) {(void)c;(void)n;number=*(int *)v;return 1;}
Il2CppString *wl3_string_new(const char *t) {(void)t;return NULL;}
Il2CppArray *wl3_array_new(Il2CppClass *c,size_t n) {(void)c;(void)n;return NULL;}
int wl3_store_reference(Il2CppObject *o,void **p,void *v) {(void)o;*p=v;return 1;}
uint32_t wl3_gc_handle(Il2CppObject *o,int p) {(void)o;(void)p;return 0;}
Il2CppObject *wl3_gc_target(uint32_t h) {(void)h;return NULL;}
void wl3_gc_free(uint32_t h) {(void)h;}
static void original(void *s,const MethodInfo *m) {(void)s;(void)m;++original_calls;}
int main(void) {
    unsigned char manager[256]={0};init_original=original;
    init_detour(manager,NULL);
    assert(failed && !fallen && wl3_max_players()==3 && number==232 && original_calls==1);
    puts("PASS R001 actual faction Init allocation/validation failure keeps 3P hooks active and fails closed");return 0;
}
