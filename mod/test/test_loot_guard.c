#include "../src/features/loot_share.c"
#include <stdio.h>

typedef struct { unsigned char raw[0x100]; const char *uid; } test_lootable;
typedef struct { unsigned char raw[0x168]; uint32_t net; } test_mob;
static void *dead_objects[16];
static int dead_count,feature_on=1,local_faction_value,vanilla_result,vanilla_calls,reference_stores,log_count,errors;
static void *holder_during_vanilla;
static char last_log[600];
static int inventory_token,uid_method_token,netid_method_token;
#define CHECK(x) do {if(!(x)){printf("FAIL test_loot_guard line %d: %s\n",__LINE__,#x);++errors;}}while(0)

int wl3_feature_active(const wl3_feature *f){CHECK(f==&loot_share);return feature_on;}
void wl3_log(const char *fmt,...){va_list ap;va_start(ap,fmt);_vsnprintf_s(last_log,sizeof(last_log),_TRUNCATE,fmt,ap);va_end(ap);++log_count;}
int wl3_local_faction(void){return local_faction_value;}
bool wl3_is_player_faction(int f){return f==0 || f==1 || f==232;}
int wl3_store_reference(Il2CppObject *owner,void **slot,void *value){(void)owner;*slot=value;++reference_stores;return 1;}
int wl3_ui_invoke_checked(const MethodInfo *m,void *o,void **args,void **out){(void)args;if(out)*out=m==uid_m?o:NULL;return 1;}
void wl3_ui_utf8(void *s,char *out,size_t n){strcpy_s(out,n,((test_lootable *)s)->uid);}
void *wl3_ui_invoke(const MethodInfo *m,void *o,void **args){(void)args;return m==netid_m?&((test_mob *)o)->net:NULL;}
void *wl3_ui_unbox(void *o){return o;}
int wl3_lh_peer_ready(int f){(void)f;return 1;}
int wl3_lh_all_ready(void){return 1;}
FARPROC wl3_il2cpp_export(const char *name){(void)name;return NULL;}
void *wl3_rva(DWORD rva){(void)rva;return NULL;}
Il2CppClass *wl3_class(const char *ns,const char *name){(void)ns;(void)name;return NULL;}
const MethodInfo *wl3_method(Il2CppClass *c,const char *name,int argc){(void)c;(void)name;(void)argc;return NULL;}
Il2CppArray *wl3_array_new(Il2CppClass *c,size_t n){(void)c;(void)n;return NULL;}
uint32_t wl3_gc_handle(Il2CppObject *o,int pinned){(void)o;(void)pinned;return 0;}
void wl3_gc_free(uint32_t h){(void)h;}
void *wl3_ui_get(void *o,const char *field){(void)o;(void)field;return NULL;}
void *wl3_ui_singleton(const char *ns,const char *type){(void)ns;(void)type;return NULL;}
int wl3_ui_count(void *list){(void)list;return 0;}
void *wl3_ui_item(void *list,int i){(void)list;(void)i;return NULL;}
void *wl3_ui_call(void *o,const char *name,int argc,void **args){(void)o;(void)name;(void)argc;(void)args;return NULL;}
const MethodInfo *wl3_ui_method_rva(Il2CppClass *c,const char *name,DWORD rva){(void)c;(void)name;(void)rva;return NULL;}
int wl3_lh_send_drop(int f,const unsigned char *p,size_t n){(void)f;(void)p;(void)n;return 0;}
int wl3_lh_mode(void){return 3;}
void wl3_lh_bind_drop(wl3_lh_drop_fn fn){(void)fn;}

static bool unity_alive(void *o,void *null_object,const MethodInfo *m) {
    int i;(void)null_object;(void)m;
    for(i=0;i<dead_count;++i)if(dead_objects[i]==o)return false;
    return o!=NULL;
}
static bool vanilla_can(void *self,void *mob,const MethodInfo *m) {
    (void)mob;(void)m;++vanilla_calls;holder_during_vanilla=WL3_FIELD(void *,self,LOOTING_MOB);return vanilla_result;
}
static void destroy(void *o){dead_objects[dead_count++]=o;}
static void container(test_lootable *l,const char *uid,int has_inventory,void *looter) {
    memset(l,0,sizeof(*l));l->uid=uid;
    WL3_FIELD(void *,l,LOOT_INVENTORY)=has_inventory?(void *)&inventory_token:NULL;
    WL3_FIELD(void *,l,LOOTING_MOB)=looter;
}
/* InteractableLootable.OnDestroy: Unity-destroyed, inventory cleared, lootingMob left as it was. */
static void destroyed_container(test_lootable *l,const char *uid,void *looter){container(l,uid,0,looter);destroy(l);}
static void pc(test_mob *m,int faction,uint32_t net){memset(m,0,sizeof(*m));WL3_FIELD(int,m,WL3_MOB_FACTION)=faction;m->net=net;}
static int reaches_base_game(test_lootable *l,test_mob *clicker,bool *result) {
    int before=vanilla_calls;
    *result=can_detour(l,clicker,NULL);
    return vanilla_calls!=before;
}

static void pure_decision(void) {
    wl3_loot_seen seen;int a,b,i;static int others[WL3_LOOT_SEEN_SLOTS];
    CHECK(!wl3_loot_guard_refuses(1,1));
    CHECK(wl3_loot_guard_refuses(0,1));CHECK(wl3_loot_guard_refuses(1,0));CHECK(wl3_loot_guard_refuses(0,0));
    memset(&seen,0,sizeof(seen));
    CHECK(wl3_loot_seen_first(&seen,&a));CHECK(!wl3_loot_seen_first(&seen,&a));CHECK(wl3_loot_seen_first(&seen,&b));
    CHECK(!wl3_loot_seen_first(&seen,NULL));
    for(i=0;i<WL3_LOOT_SEEN_SLOTS;++i)wl3_loot_seen_first(&seen,&others[i]);
    CHECK(wl3_loot_seen_first(&seen,&a));
}

int main(void) {
    test_lootable live,bag,held,live_no_inventory,dead_with_inventory,other;test_mob ajax,alexandra,nova;bool r;int k,logs_before;
    object_neq=unity_alive;can_original=vanilla_can;
    uid_m=(const MethodInfo *)&uid_method_token;netid_m=(const MethodInfo *)&netid_method_token;
    pc(&ajax,0,569);pc(&alexandra,1,568);pc(&nova,232,567);
    pure_decision();

    container(&live,"_ILNI_100",1,NULL);
    vanilla_result=1;CHECK(reaches_base_game(&live,&nova,&r) && r);
    vanilla_result=0;CHECK(reaches_base_game(&live,&nova,&r) && !r);
    CHECK(log_count==0);

    /* Base-game route: emptied and closed, so destroyed with no looter recorded. */
    destroyed_container(&bag,"_ILNI_578",NULL);vanilla_result=1;
    CHECK(!reaches_base_game(&bag,&nova,&r) && !r);
    CHECK(log_count==1 && strstr(last_log,"uid=_ILNI_578") && strstr(last_log,"clicker=232 net=567 looter=none local=0"));
    for(k=0;k<5;++k)CHECK(!reaches_base_game(&bag,&nova,&r) && !r);
    CHECK(log_count==1);

    /* Take-All route: Alexandra's area tab, emptied from her window, clicked by Ajax. While the container exists the
     * take still runs. */
    container(&held,"_ILNI_579",1,&alexandra);
    CHECK(reaches_base_game(&held,&ajax,&r) && r && holder_during_vanilla==NULL);
    CHECK(WL3_FIELD(void *,&held,LOOTING_MOB)==&alexandra && reference_stores==2);
    destroyed_container(&held,"_ILNI_579",&alexandra);
    CHECK(!reaches_base_game(&held,&ajax,&r) && !r);
    CHECK(reference_stores==2 && WL3_FIELD(void *,&held,LOOTING_MOB)==&alexandra);
    CHECK(log_count==2 && strstr(last_log,"uid=_ILNI_579") && strstr(last_log,"clicker=0 net=569 looter=1"));

    container(&live_no_inventory,"_ILNI_580",0,NULL);
    CHECK(!reaches_base_game(&live_no_inventory,&alexandra,&r) && !r);
    CHECK(log_count==3 && strstr(last_log,"alive=1 inventory=0"));
    container(&dead_with_inventory,"_ILNI_581",1,NULL);destroy(&dead_with_inventory);
    CHECK(!reaches_base_game(&dead_with_inventory,&alexandra,&r) && !r);
    CHECK(log_count==4 && strstr(last_log,"alive=0 inventory=1"));

    local_faction_value=232;destroyed_container(&other,"_ILNI_582",NULL);
    CHECK(!reaches_base_game(&other,&nova,&r) && !r);
    CHECK(log_count==5 && strstr(last_log,"local=232"));
    local_faction_value=0;

    logs_before=log_count;feature_on=0;
    CHECK(reaches_base_game(&bag,&nova,&r) && r && log_count==logs_before);
    feature_on=1;
    wl3_loot_share_set_bypass(1);logs_before=log_count;
    CHECK(reaches_base_game(&bag,&nova,&r) && r && log_count==logs_before);
    wl3_loot_share_set_bypass(0);
    CHECK(!reaches_base_game(&bag,&nova,&r) && !r);

    if(errors){printf("test_loot_guard: %d FAILED\n",errors);return 1;}
    printf("PASS loot guard (destroyed or inventory-less container refused before the base game on every peer; base-game and Take-All routes; one log line per container; inactive and loot_fix 0 reach the base game)\n");
    return 0;
}
