/* revive_portrait: the real SetState_Alive and Heal_Client detours around controlled originals, over fake portrait
 * panels (local, remote and copied, one copy hidden) and a fake clock. No native game code is executed. */
#include <windows.h>
static ULONGLONG clock_now=1000000;
static ULONGLONG test_tick(void){return clock_now;}
#define GetTickCount64 test_tick
#include "../src/features/revive_portrait.c"
#include <stdarg.h>
#include <string.h>

static int errors;
#define CHECK(x) do{if(!(x)){printf("FAIL revive_portrait line %d: %s\n",__LINE__,#x);++errors;}}while(0)

#define UPDATE_M ((const MethodInfo *)(uintptr_t)0x51)
#define IS_OPEN_M ((const MethodInfo *)(uintptr_t)0x52)
#define FIND_ALL_M ((const MethodInfo *)(uintptr_t)0x53)
#define NETID_M ((const MethodInfo *)(uintptr_t)0x54)
#define PANEL_CLASS ((Il2CppClass *)(uintptr_t)0x61)
#define REMOTE_CLASS ((Il2CppClass *)(uintptr_t)0x62)
#define PANEL_TYPE ((const void *)(uintptr_t)0x71)
#define PANEL_TYPE_OBJECT ((void *)(uintptr_t)0x72)
#define NETID_AT 0x1F0u
#define EXTRA_PCS WL3_UI_REVIVE_SLOTS

typedef struct { void *pc; int updates, state_at_update; } portrait;
typedef struct { Il2CppClass *klass; bool active; int count; portrait *items[4]; } panel;
typedef struct { unsigned char nova[0x200],other[0x200],extra[EXTRA_PCS][0x200]; } party;

static int active=1,alive_calls,heal_calls,handles;
static bool crafting_open;
static char output[32768];
static panel *copies_shown[4];
static int copy_count_shown;
static unsigned char found[0x20+8*8];

int wl3_feature_active(const wl3_feature *f){CHECK(f==&revive_portrait);return active;}
void wl3_log(const char *fmt,...) {
    char line[1024];va_list args;size_t used=strlen(output),n;
    va_start(args,fmt);vsnprintf(line,sizeof(line),fmt,args);va_end(args);
    n=strlen(line);
    if(used+n+2<sizeof(output)){memcpy(output+used,line,n);output[used+n]='\n';output[used+n+1]=0;}
}
void *wl3_ui_unbox(void *o){return o;}
int wl3_ui_alive(void *o){return o!=NULL;}
void *wl3_ui_get(void *o,const char *field) {
    if(!o)return NULL;
    if(!strcmp(field,"activePortraits"))return o;
    if(!strcmp(field,"pc"))return ((portrait *)o)->pc;
    return NULL;
}
int wl3_ui_read(void *o,const char *field,void *out){(void)o;(void)field;(void)out;return 0;}
int wl3_ui_count(void *list){return list?((panel *)list)->count:0;}
void *wl3_ui_item(void *list,int i){return ((panel *)list)->items[i];}
void *wl3_ui_call(void *o,const char *name,int argc,void **args) {
    (void)argc;(void)args;
    if(!o)return NULL;
    if(!strcmp(name,"get_gameObject"))return o;
    if(!strcmp(name,"get_activeInHierarchy"))return &((panel *)o)->active;
    return NULL;
}
int wl3_ui_invoke_checked(const MethodInfo *m,void *o,void **args,void **result) {
    if(m==NETID_M){*result=(unsigned char *)o+NETID_AT;return 1;}
    if(m==FIND_ALL_M){CHECK(o==NULL && args[0]==PANEL_TYPE_OBJECT);*result=found;return 1;}
    if(m==UPDATE_M) {
        portrait *e=(portrait *)o;
        CHECK(result==NULL);++e->updates;e->state_at_update=WL3_FIELD(uint8_t,e->pc,MOB_STATE);return 1;
    }
    return 0;
}
void *wl3_ui_invoke(const MethodInfo *m,void *o,void **args){CHECK(m==IS_OPEN_M && o==NULL && *(int *)args[0]==CRAFTING_WINDOW);return &crafting_open;}
int wl3_ui_copied_panels(void **out,int capacity) {
    int i;for(i=0;i<copy_count_shown && i<capacity;i++)out[i]=copies_shown[i];
    return i;
}
uint32_t wl3_gc_handle(Il2CppObject *o,int pinned){CHECK(o==(Il2CppObject *)found && !pinned);++handles;return 7;}
void wl3_gc_free(uint32_t h){CHECK(h==7);--handles;}
DWORD wl3_rva_of(const void *address){(void)address;return 0;}
Il2CppClass *wl3_class(const char *ns,const char *name){(void)ns;(void)name;return NULL;}
const MethodInfo *wl3_method(Il2CppClass *c,const char *name,int argc){(void)c;(void)name;(void)argc;return NULL;}
const MethodInfo *wl3_ui_method_rva(Il2CppClass *c,const char *name,DWORD rva){(void)c;(void)name;(void)rva;return NULL;}
FARPROC wl3_il2cpp_export(const char *name){(void)name;return NULL;}
static const void *class_type_stub(Il2CppClass *c){CHECK(c==PANEL_CLASS);return PANEL_TYPE;}
static void *type_object_stub(const void *t){CHECK(t==PANEL_TYPE);return PANEL_TYPE_OBJECT;}
static Il2CppClass *object_class_stub(void *o){return ((panel *)o)->klass;}

/* Pc.SetState_Alive sets mobState 0; Pc.Heal_Client adds the hp first and revives a downed PC through the virtual
 * SetState, which reaches the hooked SetState_Alive. */
static void alive_stub(void *pc,bool is_server,const MethodInfo *m){(void)is_server;(void)m;++alive_calls;WL3_FIELD(uint8_t,pc,MOB_STATE)=0;}
static void heal_stub(void *pc,void *healer,int32_t amount,bool print,const MethodInfo *m) {
    uint8_t state=WL3_FIELD(uint8_t,pc,MOB_STATE);
    (void)healer;(void)print;(void)m;++heal_calls;
    WL3_FIELD(int32_t,pc,TARGETABLE_HP)+=amount;
    if(state==1 || state==3)alive_detour(pc,true,NULL);
}

typedef struct {
    party pcs;
    portrait nova_local,other_local,nova_remote,nova_copy,nova_hidden,other_hidden;
    panel local,remote,copy,hidden;
} hud;
static void make_pc(unsigned char *pc,int faction,uint32_t net,int state,int hp) {
    memset(pc,0,0x200);
    WL3_FIELD(int,pc,WL3_MOB_FACTION)=faction;WL3_FIELD(uint32_t,pc,NETID_AT)=net;
    WL3_FIELD(uint8_t,pc,MOB_STATE)=(uint8_t)state;WL3_FIELD(int32_t,pc,TARGETABLE_HP)=hp;
}
static void make_panel(panel *p,Il2CppClass *klass,bool shown,portrait *a,portrait *b) {
    memset(p,0,sizeof(*p));p->klass=klass;p->active=shown;
    p->items[p->count++]=a;if(b)p->items[p->count++]=b;
}
static void make_hud(hud *h) {
    int i;
    memset(h,0,sizeof(*h));
    make_pc(h->pcs.nova,232,2743,3,0);make_pc(h->pcs.other,1,2741,0,50);
    for(i=0;i<EXTRA_PCS;i++)make_pc(h->pcs.extra[i],0,3000u+(uint32_t)i,3,0);
    h->nova_local.pc=h->nova_remote.pc=h->nova_copy.pc=h->nova_hidden.pc=h->pcs.nova;
    h->other_local.pc=h->other_hidden.pc=h->pcs.other;
    make_panel(&h->local,PANEL_CLASS,true,&h->other_local,&h->nova_local);
    make_panel(&h->remote,REMOTE_CLASS,true,&h->nova_remote,NULL);
    make_panel(&h->copy,REMOTE_CLASS,true,&h->nova_copy,NULL);
    make_panel(&h->hidden,REMOTE_CLASS,false,&h->other_hidden,&h->nova_hidden);
    copies_shown[0]=&h->copy;copies_shown[1]=&h->hidden;copy_count_shown=2;
    /* FindObjectsOfType lists active panels only, the shown copy among them. */
    memset(found,0,sizeof(found));*(size_t *)(found+0x18)=3;
    *(void **)(found+0x20)=&h->local;*(void **)(found+0x28)=&h->remote;*(void **)(found+0x30)=&h->copy;
}
static void setup(void) {
    alive_original=alive_stub;heal_client_original=heal_stub;
    update_m=UPDATE_M;is_open_m=IS_OPEN_M;find_all_m=FIND_ALL_M;netid_m=NETID_M;
    panel_class=PANEL_CLASS;remote_class=REMOTE_CLASS;
    class_type=class_type_stub;type_object=type_object_stub;object_class=object_class_stub;
    memset(&pending,0,sizeof(pending));logs=0;active=1;clock_now+=1000u*WL3_UI_REVIVE_WAIT_MS;
}
static void reset_counts(hud *h) {
    portrait *all[]={&h->nova_local,&h->other_local,&h->nova_remote,&h->nova_copy,&h->nova_hidden,&h->other_hidden};
    for(size_t i=0;i<WL3_COUNT(all);i++)all[i]->updates=all[i]->state_at_update=0;
    alive_calls=heal_calls=0;output[0]=0;
}
static int nova_updated(hud *h,int updates) {
    portrait *nova[]={&h->nova_local,&h->nova_remote,&h->nova_copy,&h->nova_hidden};
    for(size_t i=0;i<WL3_COUNT(nova);i++)if(nova[i]->updates!=updates || (updates && nova[i]->state_at_update!=0))return 0;
    return h->other_local.updates==0 && h->other_hidden.updates==0 && handles==0;
}
static void revive(unsigned char *pc){alive_detour(pc,true,NULL);}
static void heal(unsigned char *pc,int32_t amount){heal_client_detour(pc,NULL,amount,false,NULL);}

static void doctor_revive_refreshes_twice(void) {
    hud h;setup();make_hud(&h);reset_counts(&h);
    revive(h.pcs.nova);
    CHECK(alive_calls==1 && nova_updated(&h,1));
    CHECK(strstr(output,"revive_portrait: revive via SetState_Alive net=2743 owner=232 state=3->0 hp=0 caller=outside"));
    CHECK(strstr(output,"refreshed local=1 remote=1 copy=2 (copies 2, hidden 1)") && strstr(output,"waiting_for_hp=1"));
    clock_now+=1000;output[0]=0;
    heal(h.pcs.nova,40);
    CHECK(heal_calls==1 && alive_calls==1 && nova_updated(&h,2));
    CHECK(strstr(output,"revive_portrait: hp restored via Heal_Client net=2743 owner=232 state=0->0 hp=40") && strstr(output,"waiting_for_hp=0"));
    heal(h.pcs.nova,5);
    CHECK(nova_updated(&h,2));
}
static void heal_client_revive_refreshes_once(void) {
    hud h;setup();make_hud(&h);WL3_FIELD(int32_t,h.pcs.nova,TARGETABLE_HP)=0;reset_counts(&h);
    heal(h.pcs.nova,40);
    CHECK(heal_calls==1 && alive_calls==1 && nova_updated(&h,1) && strstr(output,"revive via SetState_Alive") && !strstr(output,"Heal_Client"));
    WL3_FIELD(uint8_t,h.pcs.nova,MOB_STATE)=1;reset_counts(&h);
    revive(h.pcs.nova);
    CHECK(nova_updated(&h,1) && strstr(output,"state=1->0 hp=40") && strstr(output,"waiting_for_hp=0"));
}
static void other_transitions_refresh_nothing(void) {
    hud h;setup();make_hud(&h);reset_counts(&h);
    WL3_FIELD(uint8_t,h.pcs.nova,MOB_STATE)=2;revive(h.pcs.nova);
    CHECK(alive_calls==1 && nova_updated(&h,0) && !output[0]);
    revive(h.pcs.nova);heal(h.pcs.nova,40);
    CHECK(nova_updated(&h,0) && !output[0]);
    active=0;WL3_FIELD(uint8_t,h.pcs.nova,MOB_STATE)=3;reset_counts(&h);
    revive(h.pcs.nova);heal(h.pcs.nova,40);
    CHECK(alive_calls==1 && heal_calls==1 && WL3_FIELD(uint8_t,h.pcs.nova,MOB_STATE)==0 && nova_updated(&h,0) && !output[0]);
}
static void wait_for_hp_expires_unless_extended(void) {
    hud h;setup();make_hud(&h);reset_counts(&h);
    revive(h.pcs.nova);CHECK(nova_updated(&h,1));
    clock_now+=WL3_UI_REVIVE_WAIT_MS;heal(h.pcs.nova,40);
    CHECK(nova_updated(&h,1));
    make_hud(&h);reset_counts(&h);
    revive(h.pcs.nova);
    clock_now+=WL3_UI_REVIVE_WAIT_MS-1;heal(h.pcs.nova,0);
    CHECK(nova_updated(&h,1));
    clock_now+=WL3_UI_REVIVE_WAIT_MS-1;heal(h.pcs.nova,40);
    CHECK(nova_updated(&h,2));
}
static void full_table_refreshes_without_waiting(void) {
    hud h;int i;setup();make_hud(&h);reset_counts(&h);
    for(i=0;i<EXTRA_PCS;i++)revive(h.pcs.extra[i]);
    CHECK(nova_updated(&h,0));
    output[0]=0;revive(h.pcs.nova);
    CHECK(nova_updated(&h,1) && strstr(output,"hp=0") && strstr(output,"waiting_for_hp=0"));
    heal(h.pcs.nova,40);
    CHECK(nova_updated(&h,1));
    clock_now+=WL3_UI_REVIVE_WAIT_MS;WL3_FIELD(uint8_t,h.pcs.nova,MOB_STATE)=3;WL3_FIELD(int32_t,h.pcs.nova,TARGETABLE_HP)=0;
    reset_counts(&h);revive(h.pcs.nova);heal(h.pcs.nova,40);
    CHECK(nova_updated(&h,2));
}

int main(void) {
    doctor_revive_refreshes_twice();
    heal_client_revive_refreshes_once();
    other_transitions_refresh_nothing();
    wait_for_hp_expires_unless_extended();
    full_table_refreshes_without_waiting();
    printf("%s revive_portrait (doctor revive at 0 hp refreshes every portrait of the PC, copies hidden or shown and base panels, "
           "again when hp arrives; Heal_Client's own revive once; other PCs, other transitions and inactive untouched; "
           "the wait for hp expires unless extended; a full table still refreshes the revive)\n",errors?"FAIL":"PASS");
    return errors?1:0;
}
