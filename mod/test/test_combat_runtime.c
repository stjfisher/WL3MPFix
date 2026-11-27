/* Executes the real generated register-preserving gates, then tests dispatch
 * against synthetic checked layouts. It never invokes game code. */
#include "../src/features/combat_turns.c"
#include "../src/features/combat_turnflow.c"
#include "combat_phase_stubs.h"
#include "../src/features/combat_gate.c"
#include "../src/features/combat_policy.c"
#include <assert.h>
#include <stdarg.h>
#include <stdio.h>
static int active,local_faction=WL3_FACTION_GUEST_B;
static bool guest_present=true;
static void *test_endpoint;
void *wl3_ui_selected_pc(int f){(void)f;return NULL;}
const MethodInfo *wl3_ui_method_rva(Il2CppClass *c,const char *name,DWORD rva){(void)c;(void)name;(void)rva;return NULL;}
void wl3_combat_turnlog_request(const char *source,void *zone,int faction,int current,bool requested,const char *reason,bool phase_member){(void)source;(void)zone;(void)faction;(void)current;(void)requested;(void)reason;(void)phase_member;}
int wl3_feature_active(const wl3_feature *f){(void)f;return active;}
bool wl3_is_player_faction(int f){return f==0 || f==1 || f==WL3_FACTION_GUEST_B;}
bool wl3_is_guest_faction(int f){return wl3_is_player_faction(f) && f!=0;}
bool wl3_player_present(int f){return f==0 || guest_present;}
int wl3_local_faction(void){return local_faction;}
static int log_lines;
static char last_log[256];
void wl3_log(const char *fmt,...){va_list ap;va_start(ap,fmt);vsnprintf(last_log,sizeof(last_log),fmt,ap);va_end(ap);++log_lines;}
void wl3_debug(const char *fmt,...){(void)fmt;}
void *wl3_rva(DWORD rva){return test_endpoint?test_endpoint:(void *)(uintptr_t)rva;}
Il2CppClass *wl3_class(const char *ns,const char *name){(void)ns;(void)name;return NULL;}
const MethodInfo *wl3_method(Il2CppClass *c,const char *name,int n){(void)c;(void)name;(void)n;return NULL;}
void *wl3_method_pointer(const MethodInfo *m){return m?*(void **)m:NULL;}
FARPROC wl3_il2cpp_export(const char *name){(void)name;return NULL;}
int wl3_static_get(Il2CppClass *c,const char *name,void *out){(void)c;(void)name;*(void **)out=NULL;return 0;}
ptrdiff_t wl3_field_offset(Il2CppClass *c,const char *name){(void)c;(void)name;return -1;}
int wl3_ui_invoke_checked(const MethodInfo *m,void *o,void **a,void **r){(void)m;(void)o;(void)a;if(r)*r=NULL;return 0;}
int wl3_local_test(void){return 0;}
const wl3_config *wl3_settings(void){static wl3_config c;return &c;}
static void init_list(unsigned char *list,unsigned char *array,int n) {
    F(void *,list,0x10)=array;F(int,list,0x18)=n;F(size_t,array,0x18)=(size_t)n;
}
static void test_machine_gate(void) {
    unsigned char *code=VirtualAlloc(NULL,4096,MEM_COMMIT|MEM_RESERVE,PAGE_READWRITE),*p=code;
    unsigned char state[160]={0};DWORD old;uintptr_t ptr=(uintptr_t)(gates+AOE*256);
    const unsigned char setup[]={0x48,0x83,0xec,0x28,0xb8,0x78,0x56,0x34,0x12,0xba,0x33,0x22,0x11,0,0x41,0xb8,0x44,0x33,0x22,0,0x41,0xb9,0x55,0x44,0x33,0};
    const unsigned char finish[]={0x48,0x83,0xc4,0x28,0xc3};
    const unsigned char snapshot[]={0x48,0x89,0x01,0x48,0x89,0x51,8,0x4c,0x89,0x41,16,0x4c,0x89,0x49,24};
    assert(code);emit(&p,setup,sizeof(setup));
    for(unsigned char k=0;k<6;++k){unsigned char b[]={0x66,0x0f,0x6e,(unsigned char)(0xc0+8*k)};emit(&p,b,sizeof(b));}
    *p++=0x49;*p++=0xbb;emit(&p,(unsigned char *)&ptr,8);*p++=0x39;*p++=0xc0; /* cmp eax,eax */
    *p++=0x41;*p++=0xff;*p++=0xd3;emit(&p,finish,sizeof(finish));
    gate_original[AOE]=p;emit(&p,snapshot,sizeof(snapshot));
    for(unsigned char k=0;k<6;++k){unsigned char b[]={0xf3,0x0f,0x7f,(unsigned char)(0x41+8*k),(unsigned char)(32+16*k)};emit(&p,b,sizeof(b));}
    {const unsigned char b[]={0x9c,0x58,0x48,0x89,0x81,0x80,0,0,0,0xc3};emit(&p,b,sizeof(b));}
    p=code+512;
    {const unsigned char b[]={0x57,0x48,0x89,0xcf,0x48,0x83,0xec,0x20,0x48,0xb8};emit(&p,b,sizeof(b));}
    emit(&p,(unsigned char *)&ptr,8);
    {const unsigned char b[]={0xff,0xd0,0x48,0x83,0xc4,0x20,0x5f,0xc3};emit(&p,b,sizeof(b));}
    code[1024]=0xc3;
    assert(VirtualProtect(code,4096,PAGE_EXECUTE_READ,&old));assert(FlushInstructionCache(GetCurrentProcess(),code,4096));
    active=0;((void (*)(void *))code)(state);
    assert(F(uint64_t,state,0)==0x12345678 && F(uint64_t,state,8)==0x112233);
    assert(F(uint64_t,state,16)==0x223344 && F(uint64_t,state,24)==0x334455);
    for(int k=0;k<6;++k){assert(F(uint32_t,state,32+16*k)==0x12345678);assert(F(uint64_t,state,40+16*k)==0);}
    assert((F(uint64_t,state,128)&0x8d5)==0x44); /* ZF/PF, no CF/SF/OF/AF */
    active=1;test_endpoint=code+1024;
    {unsigned char pc[512]={0};
     for(int f=-1;f<256;++f){F(int,pc,0x164)=f;assert(((int (*)(void *))(code+512))(pc)==(int)wl3_is_player_faction(f));}}
    test_endpoint=NULL;
    assert(VirtualFree(code,0,MEM_RELEASE));
    puts("PASS combat executable gate preserves volatile GPRs, XMM0-5, flags, stack, inactive trampoline and active AOE branch for every faction");
}
static void *vanilla_mob;
static void *current_stub(void *self,const MethodInfo *m){(void)self;(void)m;return vanilla_mob;}
/* t44 (orchestrator-D-kodiak-A, supersedes t29-D2): the standing car in this fight keeps the host's turn even
 * with no host character in it (combat_car then hands the host a playable Kodiak turn or ends it at once).
 * t29-D4 unchanged: GetCurrentMob never returns NULL where vanilla has an object (field test 4: NRE in
 * AddMobToExistingCombat_Server <- Npc.TakeDamage_Server <- Bullet.Impact). */
static void test_vehicle(void) {
    unsigned char zone[384]={0},other[384]={0},car[512]={0},host[512]={0},guest[512]={0},list[48]={0},array[64]={0};
    wl3_combat_frame r={0};
    active=1;guest_present=true;local_faction=0;
    init_list(list,array,1);F(void *,array,0x20)=guest;F(int,guest,0x164)=WL3_FACTION_GUEST_B;
    F(void *,zone,0x60)=list;F(void *,zone,0x68)=car;F(int,car,0x164)=0;F(void *,car,0x88)=zone;
    F(int,zone,0xb4)=0;r.rbx=(uintptr_t)zone;
    /* field case: only B's character fights next to the host's car: the car keeps the host's turn */
    assert(turnflow_dispatch(&r,WIPE)==0x10be3de && r.rsi==1 && r.rbp==0);
    /* a car that is not (or no longer) in this fight, or not the turn owner's, never keeps it */
    F(void *,car,0x88)=other;assert(turnflow_dispatch(&r,WIPE)==0x10be3cd && r.rsi==0 && r.rbp==1);
    F(void *,car,0x88)=zone;F(int,car,0x164)=1;assert(turnflow_dispatch(&r,WIPE)==0x10be3cd && r.rsi==0 && r.rbp==1);
    F(int,car,0x164)=0;
    /* a host character is in the fight (any state): the standing car keeps the turn as before */
    init_list(list,array,2);F(void *,array,0x28)=host;F(int,host,0x164)=0;
    for(unsigned char state=0;state<4;++state){F(unsigned char,host,0x10c)=state;
        assert(turnflow_dispatch(&r,WIPE)==0x10be3de && r.rsi==1 && r.rbp==0);}
    /* a destroyed car never keeps the turn */
    F(unsigned char,car,0x10c)=3;F(unsigned char,host,0x10c)=3;
    assert(turnflow_dispatch(&r,WIPE)==0x10be3cd && r.rsi==0 && r.rbp==1);
    F(unsigned char,car,0x10c)=2;init_list(list,array,1);
    assert(turnflow_dispatch(&r,WIPE)==0x10be3cd && r.rsi==0 && r.rbp==1);
    F(unsigned char,car,0x10c)=0;
    /* GetCurrentMob: car-only host turn returns the zone's car, otherwise vanilla's own object, never NULL */
    current_original=current_stub;vanilla_mob=guest;init_list(list,array,1);
    assert(current_detour(zone,NULL)==car);
    F(void *,zone,0x68)=NULL;assert(current_detour(zone,NULL)==guest);
    vanilla_mob=NULL;assert(current_detour(zone,NULL)==NULL);
    F(int,zone,0xb4)=WL3_FACTION_GUEST_B;vanilla_mob=host;F(unsigned char,guest,0x10c)=0;F(void *,guest,0x88)=zone;
    assert(current_detour(zone,NULL)==guest);
    F(unsigned char,guest,0x10c)=1;assert(current_detour(zone,NULL)==host);
    active=0;vanilla_mob=car;assert(current_detour(zone,NULL)==car);
    puts("PASS combat vehicle: car in this fight keeps the host turn without host characters, foreign/absent/destroyed car never does, GetCurrentMob car/vanilla fallback never NULL");
}
/* t60 (item 11, owner rule "2P too"): the first-turn pick ignores the car, exactly as vanilla's 2P picker does: with a
 * car-only host the guest with initiative goes first and the Kodiak's first turn opens the next round. */
static void test_car_first(void) {
    unsigned char zone[384]={0},car[512]={0},guest[512]={0},list[48]={0},array[64]={0},flist[48]={0},farray[64]={0};
    wl3_combat_frame r={0};
    active=1;
    init_list(list,array,1);F(void *,array,0x20)=guest;F(int,guest,0x164)=1;
    init_list(flist,farray,2);F(int,farray,0x20)=0;F(int,farray,0x24)=1;
    F(void *,zone,0x60)=list;F(void *,zone,0x98)=flist;F(void *,zone,0x68)=car;
    F(int,car,0x164)=0;F(void *,car,0x88)=zone;r.rbx=(uintptr_t)zone;
    F(int,zone,0xb4)=0;assert(dispatch(&r,FIRST)==0x10bdd1e && F(int,zone,0xb4)==1 && F(int,zone,0xb0)==1);
    puts("PASS combat t60 first-turn pick: the car is not a first-turn participant (same as vanilla 2P)");
}
/* t60 follow-up (orchestrator-D-turns): a faction whose only PC in the fight is downed (moved from zone.pcs to
 * zone.downedPcs) is kept and its turn skipped (vanilla 2P); only incapacitated members remove it. Other factions'
 * PCs never count (t07-D2). */
static void test_downed_member(void) {
    unsigned char zone[384]={0},a[512]={0},b[512]={0},pcs[48]={0},pcsarr[64]={0},down[48]={0},downarr[64]={0},inc[48]={0},incarr[64]={0},fl[48]={0},farr[64]={0};
    wl3_combat_frame r={0};
    active=1;guest_present=true;
    init_list(pcs,pcsarr,1);F(void *,pcsarr,0x20)=b;F(int,b,0x164)=WL3_FACTION_GUEST_B;            /* B standing */
    init_list(down,downarr,1);F(void *,downarr,0x20)=a;F(int,a,0x164)=1;F(unsigned char,a,0x10c)=1; /* A downed */
    init_list(inc,incarr,0);init_list(fl,farr,2);F(int,farr,0x20)=1;F(int,farr,0x24)=WL3_FACTION_GUEST_B;
    F(void *,zone,0x60)=pcs;F(void *,zone,0x88)=down;F(void *,zone,0x90)=inc;F(void *,zone,0x98)=fl;r.rbx=(uintptr_t)zone;
    F(int,zone,0xb4)=1;assert(turnflow_dispatch(&r,WIPE)==0x10be3de && r.rsi==0 && r.rbp==0);              /* kept, skipped */
    F(unsigned char,a,0x10c)=3;init_list(down,downarr,0);init_list(inc,incarr,1);F(void *,incarr,0x20)=a;
    assert(turnflow_dispatch(&r,WIPE)==0x10be3cd && r.rsi==0 && r.rbp==1);                                   /* incapacitated: removed */
    init_list(inc,incarr,0);assert(turnflow_dispatch(&r,WIPE)==0x10be3cd && r.rbp==1);                       /* none left: removed */
    F(int,zone,0xb4)=WL3_FACTION_GUEST_B;assert(turnflow_dispatch(&r,WIPE)==0x10be3de && r.rsi==1);          /* B standing: turn */
    puts("PASS combat t60 WIPE: downed-only faction kept (turn skipped), incapacitated/absent removed, standing plays, per-faction only");
}
/* RemoveMobFromCombat_Server's NPC branch (VA 0x1810BAA88): the leaving NPC's faction template decides whether the
 * branch returns or goes on to remove that faction from the order once no NPC of the template is left. */
#define NPC_BRANCH_RETURNS 0x10ba849u
#define NPC_BRANCH_GOES_ON 0x10baa91u
static void test_npc_leave(void) {
    unsigned char faction_template[64]={0};wl3_combat_frame r={0};
    static const int player_factions[]={WL3_FACTION_HOST,WL3_FACTION_GUEST_A,WL3_FACTION_GUEST_B},npc_factions[]={2,5,77,231,233};
    active=1;r.rax=(uintptr_t)faction_template;
    for(size_t i=0;i<WL3_COUNT(player_factions);++i) {
        F(int,faction_template,0x20)=player_factions[i];assert(dispatch(&r,NPC_LEAVE)==NPC_BRANCH_RETURNS);
    }
    for(size_t i=0;i<WL3_COUNT(npc_factions);++i) {
        F(int,faction_template,0x20)=npc_factions[i];assert(dispatch(&r,NPC_LEAVE)==NPC_BRANCH_GOES_ON);
    }
    active=0;gate_original[NPC_LEAVE]=(void *)(uintptr_t)0x5555;F(int,faction_template,0x20)=WL3_FACTION_GUEST_B;
    assert(dispatch(&r,NPC_LEAVE)==0x5555);
    active=1;
    puts("PASS combat NPC leaving a fight: a player faction's NPC (host, guest A and guest B) takes the base game's return, so its faction stays in the order; an NPC faction's goes on to the removal; inactive = the original compare");
}
static int run_calls;
static void *run_self;
static const MethodInfo *run_method;
static bool run_saw_end;
/* Models RunCombat_Server consuming the end request: it clears playerRequestedEndTurn and yields again before the turn
 * switches, with currentFaction unchanged. */
static bool run_stub(void *self,const MethodInfo *m) {
    unsigned char *z=F(unsigned char *,self,0x20);
    ++run_calls;run_self=self;run_method=m;run_saw_end=z && F(bool,z,0xd0);
    if(run_saw_end)F(bool,z,0xd0)=false;
    return true;
}
static bool run_once(unsigned char *coroutine,const MethodInfo *m) {
    int calls=run_calls;bool r=run_detour(coroutine,m);
    return r && run_calls==calls+1 && run_self==coroutine && run_method==m;
}
static void test_absent_guest_end(void) {
    unsigned char coroutine[0x40]={0},zone[384]={0};const MethodInfo *method=(const MethodInfo *)(uintptr_t)0x91;
    run_original=run_stub;F(void *,coroutine,0x20)=zone;
    active=1;guest_present=false;F(int,zone,0xb4)=WL3_FACTION_GUEST_B;F(int,zone,0xd4)=3;log_lines=0;
    for(int i=0;i<3;++i)assert(run_once(coroutine,method) && run_saw_end && !F(bool,zone,0xd0) && F(int,zone,0xb4)==WL3_FACTION_GUEST_B);
    assert(log_lines==1 && strstr(last_log,"ended an absent guest's turn") && strstr(last_log,"round=3"));
    F(int,zone,0xd4)=4;
    assert(run_once(coroutine,method) && run_saw_end && run_once(coroutine,method) && log_lines==2 && strstr(last_log,"round=4"));
    F(int,zone,0xb4)=1;
    assert(run_once(coroutine,method) && run_saw_end && log_lines==3 && strstr(last_log,"faction=1 "));
    guest_present=true;
    assert(run_once(coroutine,method) && !run_saw_end && log_lines==3);
    guest_present=false;F(int,zone,0xb4)=0;F(int,zone,0xd4)=5;
    assert(run_once(coroutine,method) && !run_saw_end && log_lines==3);
    F(int,zone,0xb4)=WL3_FACTION_GUEST_B;active=0;
    assert(run_once(coroutine,method) && !run_saw_end && log_lines==3);
    active=1;guest_present=true;
    puts("PASS combat absent guest: its turn is ended on every pass and logged once per zone, faction and round while the coroutine clears the flag; present guests, the host's turn and inactive untouched");
}
int main(void) {
    unsigned char zone[384]={0},pc[3][512]={{0}},list[48]={0},array[64]={0},flist[48]={0},farray[64]={0};
    wl3_combat_frame r={0};int owners[]={0,1,WL3_FACTION_GUEST_B};
    assert(make_gates());test_machine_gate();active=1;
    init_list(list,array,3);init_list(flist,farray,3);
    F(void *,zone,0x60)=list;F(void *,zone,0x98)=flist;r.rbx=(uintptr_t)zone;
    for(int i=0;i<3;++i){F(void *,array,0x20+i*8)=pc[i];F(int,farray,0x20+i*4)=owners[i];F(int,pc[i],0x164)=owners[i];}
    F(bool,pc[0],0x190)=true;F(bool,pc[1],0x190)=true;
    assert(dispatch(&r,FIRST)==0x10bdd1e && F(int,zone,0xb4)==WL3_FACTION_GUEST_B);
    assert(F(int,zone,0xb0)==WL3_FACTION_GUEST_B && F(bool,zone,0x4c));
    assert(dispatch(&r,PLAYER)==0x10bdf44);
    assert(turnflow_dispatch(&r,WIPE)==0x10be3de && r.rsi==1);
    F(unsigned char,pc[2],0x10c)=2;
    assert(turnflow_dispatch(&r,WIPE)==0x10be3de && r.rsi==0 && r.rbp==0);
    F(unsigned char,pc[2],0x10c)=3;
    assert(turnflow_dispatch(&r,WIPE)==0x10be3cd && r.rsi==0 && r.rbp==1);
    r.rax=(uintptr_t)pc[2];assert(dispatch(&r,END_GUEST)==0x10b3d36);assert(dispatch(&r,SKIP_GUEST)==0x10be4d5);
    r.rax=(uintptr_t)pc[1];assert(dispatch(&r,END_GUEST)==0x10b3d67);assert(dispatch(&r,SKIP_GUEST)==0x10be506);
    F(unsigned char,pc[2],0x10c)=0;guest_present=false;
    assert(turnflow_dispatch(&r,WIPE)==0x10be3de && r.rsi==0);
    r.r12=WL3_FACTION_GUEST_B;assert(turnflow_dispatch(&r,RPC_LOCAL)==0x10bc23d);
    local_faction=77;r.r12=1;assert(turnflow_dispatch(&r,RPC_LOCAL)==0x10bc217 && F(int,zone,0xb4)==1);
    /* t53: every player's server gate reaches the SAME native AP-start loop;
     * RPC_LOCAL tracks that precise seat for every participating peer. Neither
     * gate changes any PC AP, initiative suppression, merge flag or action state. */
    {
        unsigned char saved[sizeof(pc)];
        for(int i=0;i<3;++i){F(int,pc[i],0x110)=i;F(bool,pc[i],0x190)=true;F(bool,pc[i],0x1bc)=true;F(int,pc[i],0x120)=3;}
        memcpy(saved,pc,sizeof(pc));
        for(int turn=0;turn<3;++turn) {
            F(int,zone,0xb4)=owners[turn];
            assert(dispatch(&r,PLAYER)==0x10bdf44 && r.rcx==(unsigned int)owners[turn]);
            for(int peer=0;peer<3;++peer) {
                local_faction=owners[peer];r.r12=(uintptr_t)owners[turn];
                assert(turnflow_dispatch(&r,RPC_LOCAL)==0x10bc23d && F(int,zone,0xb4)==owners[turn]);
            }
        }
        assert(!memcmp(saved,pc,sizeof(pc)));
        puts("PASS combat AP entry: all 3 server seats share the vanilla AP-start continuation; all 9 peer/turn RPC gates preserve PC AP/flags/state");
    }
    r.rdi=(uintptr_t)pc[2];assert(dispatch(&r,AOE)==0x1083ea9 && r.rax==1);
    r.rbx=(uintptr_t)pc[2];assert(dispatch(&r,SCORE)==0x1173609);
    F(int,pc[2],0x164)=77;assert(dispatch(&r,SCORE)==0x117364f);
    puts("PASS combat real dispatch: guest B initiative, per-owner wipes, disconnected turn skip, bleed isolation, RPC local presence, ally targeting");
    test_vehicle();
    test_car_first();
    test_downed_member();
    test_npc_leave();
    test_absent_guest_end();
    return 0;
}
