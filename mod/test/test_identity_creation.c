/* Real creation-resume protocol/snapshot implementation with managed endpoints mocked. */
#include "../src/features/own_creation_resume.c"
#include <assert.h>
#include <stdio.h>
static int local=0,enabled=1,sends,stored;
static bool editor,flush_fail;static int flushes,panel_fixture,window_fixture;
static unsigned char pcs[3][1024],data[3][512],array[64],save[160],game[224];
static void *roots[64],*dict_values[6];static unsigned next_root=1,live_roots;
static int dict;
int wl3_feature_active(const wl3_feature *f) {(void)f;return enabled;}
int wl3_local_faction(void) {return local;}
bool wl3_own_creation_active(void) {return true;}
bool wl3_is_player_faction(int f) {return f==0 || f==1 || f==232;}
int wl3_own_slot(int f) {return f==0?0:f==1?1:f==232?2:-1;}
int wl3_own_faction(void *p) {return OF(int,p,0x164);}
size_t wl3_own_pcs(int f,void **out,size_t cap) {int s=wl3_own_slot(f);assert(cap>=1);if(s<0)return 0;out[0]=pcs[s];return 1;}
unsigned own_present(void) {return 7;}
int wl3_player_faction_count(void) {return 3;}
void wl3_own_creation_reset_ready(void) {}
void wl3_own_remember(int id,int f) {assert(id>=0 && id<3 && f==(id==2?232:id));}
void wl3_log(const char *s,...) {(void)s;}
int wl3_netmsg_sender_faction(void *c) {int f=(int)(intptr_t)c;return wl3_is_player_faction(f)?f:-1;}
int wl3_netmsg_send_to_server(uint16_t t,const void *p,size_t n) {(void)p;assert(t==0x7ea3 && (n==6 || n==10 || n==14));if(editor && n==14)assert(flushes==2);++sends;return 1;}
int wl3_netmsg_broadcast_to_clients(uint16_t t,const void *p,size_t n,void *e) {(void)p;(void)e;assert(t==0x7ea3 && n==30);++sends;return 2;}
int wl3_netmsg_register(uint16_t t,wl3_netmsg_handler h,unsigned f) {(void)t;(void)h;(void)f;return 1;}
uint32_t wl3_gc_handle(Il2CppObject *o,int pin) {(void)pin;assert(next_root<64);roots[next_root]=o;++live_roots;return next_root++;}
Il2CppObject *wl3_gc_target(uint32_t h) {return roots[h];}
void wl3_gc_free(uint32_t h) {assert(roots[h]);roots[h]=NULL;--live_roots;}
Il2CppClass *wl3_class(const char *ns,const char *c) {(void)ns;(void)c;return NULL;}
const MethodInfo *wl3_method(Il2CppClass *c,const char *m,int n) {(void)c;(void)m;(void)n;return NULL;}
FARPROC wl3_il2cpp_export(const char *s) {(void)s;return NULL;}
int wl3_static_get(Il2CppClass *c,const char *n,void *v) {(void)c;(void)n;*(void **)v=editor?&window_fixture:NULL;return 1;}
void *own_game(void) {return game;}
void *own_singleton(const char *n,const char *c) {(void)n;(void)c;return NULL;}
void *own_invoke(const MethodInfo *m,void *s,void **a,bool *ok) {(void)m;(void)s;(void)a;*ok=false;return NULL;}
bool own_call(void *o,const char *name,int n,void **args) {
    if(o==&panel_fixture && !strcmp(name,"ApplyChangesToCharacter")) {flushes=1;return !flush_fail;}
    if(o==&panel_fixture && !strcmp(name,"SyncCharacterDataForMultiplayer")) {assert(flushes==1);flushes=2;return true;}
    if(o==&dict && !strcmp(name,"set_Item") && n==2) {int i=*(int *)args[0];assert(i>=0 && i<6);dict_values[i]=args[1];++stored;return true;}
    return false;
}
void *wl3_ui_get(void *o,const char *field) {if(o==save && !strcmp(field,"pcs"))return array;if(o==game && !strcmp(field,"pcData"))return &dict;if(o==&window_fixture && !strcmp(field,"selectedCharacter"))return pcs[wl3_own_slot(local)];return NULL;}
int wl3_ui_read(void *o,const char *field,void *v) {if(!strcmp(field,"faction")) {*(int *)v=OF(int,o,0x124);return 1;}if(o==&panel_fixture && !strcmp(field,"panelType")) {*(int *)v=4;return 1;}return 0;}
int wl3_ui_write_value(void *o,const char *field,void *v) {(void)o;(void)field;(void)v;return 0;}
void *wl3_ui_call(void *o,const char *name,int n,void **args) {(void)n;(void)args;if(o==&window_fixture && !strcmp(name,"get_CurrentPanel"))return &panel_fixture;return NULL;}
void *wl3_ui_unbox(void *o) {return o;}
int wl3_ui_alive(void *o) {return o!=NULL;}
static void step(int f,int panel,int selected) {unsigned char p[10]={1,1};memcpy(p+2,&panel,4);memcpy(p+6,&selected,4);receive((void *)(intptr_t)f,p,10);}
static void ack(int f,uint32_t id,int panel,int selected) {unsigned char p[14]={1,5};memcpy(p+2,&id,4);memcpy(p+6,&panel,4);memcpy(p+10,&selected,4);receive((void *)(intptr_t)f,p,14);}
int main(void) {
    int i;unsigned char p[30];
    for(i=0;i<3;++i) {OF(int,pcs[i],0x164)=i==2?232:i;OF(int,pcs[i],0x360)=i;OF(int,data[i],0x124)=i==2?232:i;OF(void *,array,0x20+i*8)=data[i];}
    OF(size_t,array,0x18)=3;
    step(232,8,2);assert(panels[2]==8);step(1,5,2);assert(panels[1]==0);step(232,10,2);assert(panels[2]==8);
    assert(wl3_own_creation_resume_begin(99)==-1);
    ack(1,98,4,1);assert(frozen_mask==1);ack(1,99,4,2);assert(frozen_mask==1);
    ack(1,99,4,1);assert(wl3_own_creation_resume_begin(99)==-1);
    ack(232,99,-1,-1);assert(wl3_own_creation_resume_begin(99)==1 && panels[2]==8 && panels[1]==4);
    assert(wl3_own_creation_resume_snapshot(save) && live_roots==1);
    OF(int,data[2],0x124)=77;assert(!wl3_own_creation_resume_snapshot(save) && live_roots==1);OF(int,data[2],0x124)=232;
    assert(wl3_own_creation_resume_seed() && stored==3);
    for(i=0;i<3;++i)assert(dict_values[i]==data[i]);
    wl3_own_creation_resume_finish(false);assert(!token && !live_roots);
    puts("PASS creation resume authenticated panel capture, frozen-peer quorum, exact edited PcData seed, abort roots");
    local=232;wire(p,2,101);receive((void *)1,p,30);assert(!token);
    receive(NULL,p,30);assert(token==101 && !pending_show);
    wire(p,3,100);receive(NULL,p,30);assert(!pending_show);wire(p,3,101);receive(NULL,p,30);assert(pending_show);
    wire(p,4,101);receive(NULL,p,30);assert(!token);
    editor=true;wire(p,2,102);receive(NULL,p,30);assert(token==102 && flushes==2);
    wire(p,4,102);receive(NULL,p,30);flush_fail=true;wire(p,2,103);receive(NULL,p,30);assert(!token && flushes==1);editor=false;
    puts("PASS current editor ApplyChanges + native data sync precede frozen ACK; failed flush refuses capture");
    enabled=0;{int before=sends;receive(NULL,p,30);wl3_own_creation_resume_tick();assert(sends==before && !wl3_own_creation_resume_active());}
    puts("PASS creation resume host-only lifecycle, stale-token rejection and inactive/2P no-op");return 0;
}
