/* Observer regression: real diagnostic wrappers around controlled originals.
 * Compare complete objects with direct original calls; AP loss/merge carryover
 * must remain unchanged. This does not claim to execute native game turn code. */
#include "../src/features/combat_aplog.c"
#include <assert.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>
static int active=1,local=1,calls,logs,last_round,last_supplied;
static void *last_self,*last_zone,*last_node,*last_event;
static const MethodInfo *last_method;
static uint64_t last_ticket;
static char output[16384];
int wl3_feature_active(const wl3_feature *f){(void)f;return active;}
bool wl3_is_player_faction(int f){return f==0 || f==1 || f==232;}
int wl3_local_faction(void){return local;}
void wl3_log(const char *fmt,...) {
    char line[1024];va_list args;size_t used=strlen(output);++logs;
    va_start(args,fmt);vsnprintf(line,sizeof(line),fmt,args);va_end(args);
    if(used+strlen(line)+2<sizeof(output)) {
        size_t n=strlen(line);memcpy(output+used,line,n);output[used+n]='\n';output[used+n+1]=0;
    }
}
Il2CppClass *wl3_class(const char *ns,const char *name){(void)ns;(void)name;return NULL;}
const MethodInfo *wl3_method(Il2CppClass *c,const char *name,int n){(void)c;(void)name;(void)n;return NULL;}
void *wl3_method_pointer(const MethodInfo *m){return m?*(void **)m:NULL;}
FARPROC wl3_il2cpp_export(const char *name){(void)name;return NULL;}
ptrdiff_t wl3_field_offset(Il2CppClass *c,const char *name){(void)c;(void)name;return -1;}
int wl3_ui_invoke_checked(const MethodInfo *m,void *o,void **a,void **r){(void)m;(void)o;(void)a;if(r)*r=NULL;return 0;}
void *wl3_ui_unbox(void *o){return o;}
static int seam_calls;
void wl3_cel_server_turn_start(void *mob,int round){(void)mob;(void)round;++seam_calls;}
static void reset(void){calls=logs=seam_calls=0;output[0]=0;lines=0;}
static void mark(void *self,const MethodInfo *m){++calls;last_self=self;last_method=m;}
static void start_stub(void *self,void *zone,void *node,uint64_t ticket,const MethodInfo *m) {
    mark(self,m);last_zone=zone;last_node=node;last_ticket=ticket;
    F(void *,self,0x88)=zone;F(void *,self,0x128)=node;
}
static void server_stub(void *self,int round,const MethodInfo *m) {
    mark(self,m);last_round=round;
    if(F(bool,self,0x190)){F(int,self,0x110)=0;F(bool,self,0x190)=false;}
    else if(F(bool,self,0x1bc))F(bool,self,0x1bc)=false;
    else F(int,self,0x110)=11;
    F(int,self,0x114)=0;F(int,self,0x11c)=0;F(int,self,0x120)=0;
}
static void rpc_stub(void *self,int supplied,int round,const MethodInfo *m) {
    mark(self,m);last_supplied=supplied;last_round=round;
    /* Match the authoritative host/non-server distinction of the native body. */
    if(local!=0)F(int,self,0x110)=supplied;
    F(int,self,0x120)=F(int,self,0x164)==local?2:1;
}
static void merge_stub(void *self,void *event,const MethodInfo *m) {
    mark(self,m);last_event=event;
    if(F(int,event,0x18)!=F(int,self,0x164))F(bool,self,0x1bc)=true;
}
static void test_original_parity(void) {
    unsigned char mob[512]={0},initial[512],expected[512],stats[256]={0},zone[384]={0},event[32]={0},node[32]={0};
    const MethodInfo *method=(const MethodInfo *)(uintptr_t)0x1234;
    int owners[]={0,1,232,88};
    start_original=start_stub;server_original=server_stub;rpc_original=rpc_stub;
    merge_original=merge_stub;
    F(void *,mob,0xb0)=stats;F(int,stats,0x80)=9;F(int,stats,0x7c)=12;
    F(void *,mob,0x88)=zone;F(int,zone,0xd4)=1;F(int,event,0x18)=0;F(int,event,0x1c)=1;
    for(int on=0;on<2;++on)for(size_t i=0;i<WL3_COUNT(owners);++i) {
        active=on;F(int,mob,0x164)=owners[i];
        for(int flags=0;flags<4;++flags) {
            F(bool,mob,0x190)=(flags&1)!=0;F(bool,mob,0x1bc)=(flags&2)!=0;
            F(int,mob,0x110)=0;F(int,mob,0x114)=2;F(int,mob,0x11c)=3;
            memcpy(initial,mob,sizeof(mob));server_stub(mob,7,method);memcpy(expected,mob,sizeof(mob));
            memcpy(mob,initial,sizeof(mob));reset();server_detour(mob,7,method);
            assert(calls==1 && last_self==mob && last_round==7 && last_method==method && seam_calls==1);
            assert(!memcmp(mob,expected,sizeof(mob)));
            assert(logs==(on && owners[i]!=88?2:0));
            if(logs){assert(strstr(output,"server-before") && strstr(output,"server-after"));assert(strstr(output,"turnAP=9 maxAP=12"));}
        }
        reset();start_detour(mob,zone,node,UINT64_C(0xf123456789abcdef),method);
        assert(calls==1 && last_zone==zone && last_node==node && last_ticket==UINT64_C(0xf123456789abcdef));
        assert(last_method==method && F(void *,mob,0x128)==node);
        F(bool,mob,0x1bc)=false;reset();merge_detour(mob,event,method);
        assert(calls==1 && last_event==event && last_method==method);
        assert(F(bool,mob,0x1bc)==(owners[i]!=0));
        for(int peer=0;peer<3;++peer)for(int supplied=0;supplied<=11;supplied+=11) {
            local=owners[peer];memcpy(initial,mob,sizeof(mob));rpc_stub(mob,supplied,8,method);memcpy(expected,mob,sizeof(mob));
            memcpy(mob,initial,sizeof(mob));reset();rpc_detour(mob,supplied,8,method);
            assert(calls==1 && last_supplied==supplied && last_round==8 && last_method==method);
            assert(!memcmp(mob,expected,sizeof(mob)));
            if(logs)assert(strstr(output,"rpc-before") && strstr(output,"rpc-after"));
        }
    }
    puts("PASS combat AP observer: exact-once originals and whole-object parity for every owner/peer, inactive mode, zero AP, initiative suppression and merge carryover");
}
static void test_group_and_budget(void) {
    unsigned char zone[384]={0},list[32]={0},array[64]={0},pc[3][512]={{0}},before[sizeof(pc)];
    int owners[]={0,1,232};
    active=1;local=232;F(void *,zone,0x60)=list;F(void *,list,0x10)=array;F(int,list,0x18)=3;F(size_t,array,0x18)=3;
    for(int i=0;i<3;++i){F(void *,array,0x20+i*8)=pc[i];F(int,pc[i],0x164)=owners[i];}
    /* t60: the RpcSelectNextGroup hook moved to combat_hud, which runs the original once and then calls this. */
    F(int,zone,0xb4)=1;memcpy(before,pc,sizeof(pc));reset();wl3_combat_aplog_group(zone,1,true);
    assert(calls==0 && logs==4);
    assert(F(int,zone,0xb4)==1 && !memcmp(pc,before,sizeof(pc)));
    assert(strstr(output,"owner=0") && strstr(output,"owner=1") && strstr(output,"owner=232"));
    assert(strstr(output,"incoming=1 applied=1"));
    F(int,list,0x18)=-1;reset();wl3_combat_aplog_group(zone,0,false);assert(calls==0 && logs==1);
    F(int,list,0x18)=65;reset();wl3_combat_aplog_group(zone,0,false);assert(calls==0 && logs==1);
    F(int,list,0x18)=3;F(size_t,array,0x18)=2;reset();wl3_combat_aplog_group(zone,0,false);assert(calls==0 && logs==1);
    reset();lines=APLOG_LIMIT-1;wl3_combat_aplog_group(zone,0,false);assert(calls==0 && logs==1 && lines==APLOG_LIMIT);
    active=0;reset();wl3_combat_aplog_group(zone,0,false);assert(calls==0 && logs==0);active=1;
    reset();lines=APLOG_LIMIT;server_detour(pc[0],1,NULL);assert(calls==1 && logs==0);
    puts("PASS combat AP observer: per-seat snapshots write no PCs; malformed list/budget/inactive never exceed the log cap");
}
int main(void){test_original_parity();test_group_and_budget();return 0;}
