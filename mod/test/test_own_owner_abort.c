/* Compile the REAL ownership map implementation to verify the R003 interaction.
 * Suppress feature registration only: this fixture calls the real load detour. */
#include "../src/core/framework.h"
#undef WL3_REGISTER
#define WL3_REGISTER(id)
#pragma warning(disable:4505)
#include "../src/features/own_save.c"
bool wl3_own_creation_active(void) {return false;}
#include <assert.h>
#include <stdio.h>
static unsigned char game_fixture[256],actor_fixture[3][0x400];
static int actors_live;
static uint32_t fake_netid(void *p,const MethodInfo *m) {(void)m;return OF(uint32_t,p,0x20);}
int wl3_feature_active(const wl3_feature *f) {(void)f;return 1;}
void wl3_log(const char *fmt,...) {(void)fmt;}
int wl3_own_slot(int f) {return f==0?0:f==1?1:f==232?2:-1;}
void *wl3_rva(DWORD r) {(void)r;return NULL;}
Il2CppClass *wl3_class(const char *s,const char *n) {(void)s;(void)n;return NULL;}
const MethodInfo *wl3_method(Il2CppClass *c,const char *n,int a) {(void)c;(void)n;(void)a;return (const MethodInfo *)1;}
void *wl3_method_pointer(const MethodInfo *m) {(void)m;return (void *)fake_netid;}
ptrdiff_t wl3_field_offset(Il2CppClass *c,const char *n) {(void)c;(void)n;return -1;}
bool wl3_is_player_faction(int f) {return wl3_own_slot(f)>=0;}
int wl3_local_faction(void) {return 0;}
bool wl3_player_present(int f) {(void)f;return true;}
int wl3_own_faction(void *p) {(void)p;return 0;}
int wl3_own_controller(int f,unsigned p) {(void)p;return f;}
bool wl3_own_sync_owners(const wl3_own_entry *e,size_t n) {(void)e;(void)n;return true;}
Il2CppClass *own_class(void *o) {(void)o;return NULL;}
void *own_game(void) {return actors_live?game_fixture:NULL;}
void *own_singleton(const char *ns,const char *n) {(void)ns;(void)n;return NULL;}
int own_count(void *o) {return o==actor_fixture?3:0;}
void *own_item(void *o,int i) {return o==actor_fixture && i>=0 && i<3?actor_fixture[i]:NULL;}
unsigned own_present(void) {return 7;}
static void load_mock(void *s,void *d,const MethodInfo *m) {(void)s;(void)d;(void)m;}
static int (*checkpoint)(int,uint32_t);
void wl3_identity_set_owner_checkpoint(int (*cb)(int,uint32_t)) {checkpoint=cb;}
static void reset_mock(void *s,const MethodInfo *m) {(void)s;(void)m;}
static void refresh_mock(void *s,bool revive,const MethodInfo *m) {(void)s;(void)revive;(void)m;}
int main(void) {
    unsigned char data[256]={0},pcs[64]={0},pc0[512]={0},pc1[512]={0},pc2[512]={0};
    unsigned char before[sizeof(intended)],after[sizeof(intended)];size_t count;int i;
    wl3_own_remember(41,0);wl3_own_remember(58,1);wl3_own_remember(77,232);
    memcpy(before,intended,sizeof(before));count=intended_count;
    OF(void *,data,0x88)=pcs;OF(size_t,pcs,0x18)=3;
    OF(void *,pcs,0x20)=pc0;OF(void *,pcs,0x28)=pc1;OF(void *,pcs,0x30)=pc2;
    OF(int,pc1,0x124)=1;OF(int,pc2,0x124)=232;load_original=load_mock;reset_original=reset_mock;
    assert(post() && checkpoint==rejoin_checkpoint);
    actors_live=1;OF(void *,game_fixture,0x78)=actor_fixture;refresh_original=refresh_mock;
    for(i=0;i<3;++i) {OF(uint32_t,actor_fixture[i],0x20)=(uint32_t)(100+i);OF(int,actor_fixture[i],0x360)=intended[i].id;}
    assert(!checkpoint(WL3_REJOIN_OWNER_BEGIN,0));
    assert(checkpoint(WL3_REJOIN_OWNER_BEGIN,10));
    load_detour(NULL,data,NULL);assert(desired(77,0)==0 && intended_count==3 && desired(2,0)==232);
    refresh_detour(game_fixture,false,NULL);assert(intended_count==count && !memcmp(before,intended,sizeof(before)));
    load_detour(NULL,data,NULL);memcpy(after,intended,sizeof(after));
    for(i=0;i<3;++i) {OF(uint32_t,actor_fixture[i],0x20)=(uint32_t)(200+i);OF(int,actor_fixture[i],0x360)=i;}
    refresh_detour(game_fixture,false,NULL);assert(!memcmp(after,intended,sizeof(after))); /* never rebase respawned actors */
    memset(intended+3,0x5a,sizeof(intended)-3*sizeof(intended[0])); /* prove full backing-array rollback too */
    assert(checkpoint(WL3_REJOIN_OWNER_BEGIN,10)); /* duplicate must NOT overwrite old map */
    assert(!checkpoint(WL3_REJOIN_OWNER_BEGIN,11));assert(!checkpoint(WL3_REJOIN_OWNER_ABORT,11));
    assert(!checkpoint(99,10));assert(owner_backup_token==10);
    reset_detour(NULL,NULL);assert(!intended_count && owner_backup_token==10);
    assert(checkpoint(WL3_REJOIN_OWNER_ABORT,10));assert(intended_count==count && !memcmp(before,intended,sizeof(before)));
    assert(!owner_backup_token && !owner_backup_count);assert(!checkpoint(WL3_REJOIN_OWNER_ABORT,10));
    assert(checkpoint(WL3_REJOIN_OWNER_BEGIN,12));reset_detour(NULL,NULL);load_detour(NULL,data,NULL);
    memcpy(after,intended,sizeof(after));count=intended_count;
    assert(checkpoint(WL3_REJOIN_OWNER_COMMIT,12));assert(intended_count==count && !memcmp(after,intended,sizeof(after)));
    assert(!owner_backup_token && !owner_backup_count);assert(!checkpoint(WL3_REJOIN_OWNER_ABORT,12));
    assert(!memcmp(after,intended,sizeof(after)));assert(checkpoint(WL3_REJOIN_OWNER_BEGIN,13));
    assert(checkpoint(WL3_REJOIN_OWNER_ABORT,13));assert(!memcmp(after,intended,sizeof(after)));
    puts("PASS owner checkpoint: registered, real load sparse-ID replacement, byte-exact abort across reset, commit, duplicate begin, conflicting/stale/zero token and cleanup");return 0;
}
