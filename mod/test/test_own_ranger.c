/* Actual shared classifier entry; the fixture models native virtual dispatch,
 * deliberately disagreeing with the cached Pc.companionId field. */
#include "../src/features/own_runtime.c"
#include <assert.h>
#include <stdio.h>
static int calls;
typedef struct {int cached,virtual_id;} fake_pc;
static bool native_ranger(void *self,void *pc,const MethodInfo *m) {
    fake_pc *p=pc;assert(!self && m==(const MethodInfo *)1);++calls;
    return p->virtual_id==-1 || p->virtual_id==0;
}
void *wl3_method_pointer(const MethodInfo *m) {assert(m==(const MethodInfo *)1);return (void *)native_ranger;}
void wl3_log(const char *s,...) {(void)s;}
int wl3_feature_active(const wl3_feature *f) {(void)f;return 1;}
bool wl3_is_player_faction(int f) {return f==0 || f==1 || f==232;}
int wl3_own_slot(int f) {return f==0?0:f==1?1:f==232?2:-1;}
size_t wl3_players_snapshot(wl3_player *p,size_t n) {(void)p;(void)n;return 0;}
const MethodInfo *wl3_method(Il2CppClass *c,const char *n,int a) {(void)c;(void)n;(void)a;return NULL;}
const MethodInfo *wl3_method_quiet(Il2CppClass *c,const char *n,int a) {return wl3_method(c,n,a);}
Il2CppClass *wl3_class(const char *s,const char *n) {(void)s;(void)n;return NULL;}
ptrdiff_t wl3_field_offset(Il2CppClass *c,const char *n) {(void)c;(void)n;return -1;}
int wl3_static_get(Il2CppClass *c,const char *n,void *p) {(void)c;(void)n;(void)p;return 0;}
FARPROC wl3_il2cpp_export(const char *n) {(void)n;return NULL;}
int main(void) {
    fake_pc kwon={-1,9},ranger={-1,-1},zero={-1,0},wrong_cache={43,-1};
    ranger_method=(const MethodInfo *)1;
    assert(!wl3_own_is_ranger(&kwon));assert(kwon.cached==-1);
    assert(wl3_own_is_ranger(&ranger));assert(wl3_own_is_ranger(&zero));assert(wl3_own_is_ranger(&wrong_cache));
    assert(!wl3_own_is_ranger(NULL));assert(calls==4);ranger_method=NULL;assert(!wl3_own_is_ranger(&ranger));
    puts("PASS actual owner ranger classifier delegates to native virtual predicate; cached -1 companion is not a ranger");return 0;
}
