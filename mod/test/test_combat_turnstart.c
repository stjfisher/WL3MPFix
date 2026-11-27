/* t60 follow-up (orchestrator-D-turns): executes combat_turnstart's real gate and recursion stub inside a synthetic
 * function frame laid out exactly like CombatZone.SwitchToNextGroup_Server's (push rbx/r12/r13; sub rsp,0A0h; rbp/rsi/
 * rdi/r14/r15/xmm6 stored to the same slots). Proves: active -> the recursive call runs exactly once (rcx = zone,
 * edx = 0) and the function returns to its caller with every non-volatile register restored, without the vanilla
 * fall-through; inactive or bypassed -> the original continuation (recursion + fall-through) runs; a registered turn
 * keeper that kept the turn -> the turn-start continuation runs for the same zone instead, with no recursion, and
 * returns through the function's epilogue with every register intact. Never runs game code. */
#include "../src/features/combat_turnstart.c"
#include "../src/game/players.h"
#include <assert.h>
#include <stdio.h>
static int active=1,logs;
int wl3_feature_active(const wl3_feature *f){(void)f;return active;}
void wl3_log(const char *fmt,...){(void)fmt;++logs;}
bool wl3_combat_single_turn_start(bool a,bool b){return a && !b;}
static int next_calls,fallthrough_calls,turn_start_calls,keeper_calls,seen_edx=-1;static void *seen_zone,*keeper_zone;
static bool keeper_answer;
static void *turn_start_code;
static void fake_next(void *zone,int edx){++next_calls;seen_zone=zone;seen_edx=edx;}
static void fake_fallthrough(void){++fallthrough_calls;}
static void fake_turn_start(void){++turn_start_calls;}
static bool fake_keeper(void *zone){++keeper_calls;keeper_zone=zone;return keeper_answer;}
void *wl3_rva(DWORD rva){return rva==0x10BD7D0?(void *)fake_next:rva==0x10BE519?turn_start_code:NULL;}
static const unsigned char outer_code[]={0x40,0x53,0x41,0x54,0x41,0x55,0x48,0x81,0xec,0xa0,0x00,0x00,0x00,0x48,0x89,0xac,0x24,0xc8,0x00,0x00,0x00,
    0x48,0x89,0xb4,0x24,0x98,0x00,0x00,0x00,0x48,0x89,0xbc,0x24,0x90,0x00,0x00,0x00,0x4c,0x89,0xb4,0x24,0x88,0x00,0x00,0x00,0x4c,0x89,0xbc,0x24,
    0x80,0x00,0x00,0x00,0x0f,0x29,0x74,0x24,0x70,0x48,0x89,0xcb,0x48,0xc7,0xc5,0x11,0x11,0x00,0x00,0x48,0xc7,0xc6,0x22,0x22,0x00,0x00,0x48,0xc7,
    0xc7,0x33,0x33,0x00,0x00,0x49,0xc7,0xc6,0x44,0x44,0x00,0x00,0x49,0xc7,0xc7,0x55,0x55,0x00,0x00,0x49,0xc7,0xc4,0x66,0x66,0x00,0x00,0x49,0xc7,
    0xc5,0x77,0x77,0x00,0x00,0x0f,0x57,0xf6,0x48,0xb8,0x11,0x11,0x11,0x11,0x11,0x11,0x11,0x11,0xff,0xe0};
#define OUTER_TARGET 0x73 /* imm64 of the final mov rax: the hooked site (the gate) */
static const unsigned char wrap_code[]={0x53,0x55,0x56,0x57,0x41,0x54,0x41,0x55,0x41,0x56,0x41,0x57,0x48,0x83,0xec,0x28,0x49,0x89,0xc8,0x48,0xc7,
    0xc3,0xb1,0x00,0x00,0x00,0x48,0xc7,0xc5,0xb2,0x00,0x00,0x00,0x48,0xc7,0xc6,0xb3,0x00,0x00,0x00,0x48,0xc7,0xc7,0xb4,0x00,0x00,0x00,0x49,0xc7,
    0xc4,0xb5,0x00,0x00,0x00,0x49,0xc7,0xc5,0xb6,0x00,0x00,0x00,0x49,0xc7,0xc6,0xb7,0x00,0x00,0x00,0x49,0xc7,0xc7,0xb8,0x00,0x00,0x00,0x4c,0x89,
    0xc1,0x48,0xb8,0x22,0x22,0x22,0x22,0x22,0x22,0x22,0x22,0xff,0xd0,0x31,0xc0,0x48,0x81,0xfb,0xb1,0x00,0x00,0x00,0x0f,0x95,0xc2,0x08,0xd0,0x48,
    0x81,0xfd,0xb2,0x00,0x00,0x00,0x0f,0x95,0xc2,0x08,0xd0,0x48,0x81,0xfe,0xb3,0x00,0x00,0x00,0x0f,0x95,0xc2,0x08,0xd0,0x48,0x81,0xff,0xb4,0x00,
    0x00,0x00,0x0f,0x95,0xc2,0x08,0xd0,0x49,0x81,0xfc,0xb5,0x00,0x00,0x00,0x0f,0x95,0xc2,0x08,0xd0,0x49,0x81,0xfd,0xb6,0x00,0x00,0x00,0x0f,0x95,
    0xc2,0x08,0xd0,0x49,0x81,0xfe,0xb7,0x00,0x00,0x00,0x0f,0x95,0xc2,0x08,0xd0,0x49,0x81,0xff,0xb8,0x00,0x00,0x00,0x0f,0x95,0xc2,0x08,0xd0,0x48,
    0x83,0xc4,0x28,0x41,0x5f,0x41,0x5e,0x41,0x5d,0x41,0x5c,0x5f,0x5e,0x5d,0x5b,0xc3};
#define WRAP_TARGET 0x50 /* imm64 of mov rax before call rax: the outer function */
int main(void) {
    unsigned char *code=VirtualAlloc(NULL,4096,MEM_COMMIT|MEM_RESERVE,PAGE_READWRITE),*p,zone[384]={0};
    uintptr_t gate=(uintptr_t)(page+GATE_OFFSET),outer,orig,next=(uintptr_t)fake_next,fall=(uintptr_t)fake_fallthrough;
    uintptr_t start=(uintptr_t)fake_turn_start;
    DWORD old;int (*wrap)(void *);
    assert(code && make_stubs());stubs_ready=1;
    F(int,zone,0xb4)=1;
    /* the synthetic SwitchToNextGroup_Server: frame like the real one, then "reaches" the hooked site */
    memcpy(code,outer_code,sizeof(outer_code));memcpy(code+OUTER_TARGET,&gate,8);outer=(uintptr_t)code;
    /* the original continuation (what the trampoline does): the recursive call, then the vanilla fall-through
     * (marked by fake_fallthrough), then the function's own epilogue */
    p=code+512;orig=(uintptr_t)p;
    {const unsigned char a[]={0x33,0xd2,0x48,0x8b,0xcb,0x48,0xb8};memcpy(p,a,sizeof(a));p+=sizeof(a);memcpy(p,&next,8);p+=8;*p++=0xff;*p++=0xd0;}
    {const unsigned char a[]={0x48,0xb8};memcpy(p,a,2);p+=2;memcpy(p,&fall,8);p+=8;*p++=0xff;*p++=0xd0;}
    memcpy(p,epilogue_expected,sizeof(epilogue_expected));p+=sizeof(epilogue_expected);*p++=0xc3;
    gate_original=(void *)orig;
    /* the turn-start block 0x1810BE519, reduced to a marker, then the function's own epilogue */
    p=code+768;turn_start_code=p;
    {const unsigned char a[]={0x48,0xb8};memcpy(p,a,2);p+=2;memcpy(p,&start,8);p+=8;*p++=0xff;*p++=0xd0;}
    memcpy(p,epilogue_expected,sizeof(epilogue_expected));p+=sizeof(epilogue_expected);*p++=0xc3;
    memcpy(code+1024,wrap_code,sizeof(wrap_code));memcpy(code+1024+WRAP_TARGET,&outer,8);wrap=(int (*)(void *))(code+1024);
    assert(VirtualProtect(code,4096,PAGE_EXECUTE_READ,&old) && FlushInstructionCache(GetCurrentProcess(),code,4096));
    /* active: one recursion, no fall-through, all callee-saved registers intact */
    assert(wrap(zone)==0);
    assert(next_calls==1 && seen_zone==zone && seen_edx==0 && fallthrough_calls==0 && logs==1);
    /* inactive: vanilla continuation */
    active=0;assert(wrap(zone)==0);assert(next_calls==2 && fallthrough_calls==1);
    /* bypassed (local-test A/B switch): vanilla continuation */
    active=1;wl3_combat_turnstart_set_bypass(1);assert(wrap(zone)==0);assert(next_calls==3 && fallthrough_calls==2);
    wl3_combat_turnstart_set_bypass(0);assert(wrap(zone)==0);assert(next_calls==4 && fallthrough_calls==2);
    /* turn keeper registered, doesn't keep the turn: unchanged single turn start */
    wl3_combat_turnstart_set_turn_keeper(fake_keeper);keeper_answer=false;
    assert(wrap(zone)==0);
    assert(keeper_calls==1 && keeper_zone==zone && next_calls==5 && fallthrough_calls==2 && turn_start_calls==0);
    /* keeps it: the turn-start block for the same zone, no recursion, no fall-through, registers restored */
    keeper_answer=true;assert(wrap(zone)==0);
    assert(keeper_calls==2 && keeper_zone==zone && turn_start_calls==1 && next_calls==5 && fallthrough_calls==2);
    /* even while bypassed (the A/B switch covers only the single-start fix) */
    wl3_combat_turnstart_set_bypass(1);assert(wrap(zone)==0);
    assert(keeper_calls==3 && turn_start_calls==2 && next_calls==5 && fallthrough_calls==2);
    wl3_combat_turnstart_set_bypass(0);
    /* feature inactive: the keeper is not called, vanilla continuation */
    active=0;assert(wrap(zone)==0);
    assert(keeper_calls==3 && turn_start_calls==2 && next_calls==6 && fallthrough_calls==3);
    assert(VirtualFree(code,0,MEM_RELEASE));
    puts("PASS combat_turnstart: real gate + stub in a SwitchToNextGroup-shaped frame: active = one recursion (rcx=zone, edx=0), no fall-through, rbx/rbp/rsi/rdi/r12-r15 restored; inactive/bypassed = vanilla continuation; turn kept = turn-start continuation (no recursion), not kept = unchanged, inactive = keeper not called");
    return 0;
}
