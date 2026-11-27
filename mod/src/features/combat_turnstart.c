/* combat_turnstart (t60-combat-hud follow-up, orchestrator-D-turns): one turn start after a skipped or removed player
 * faction. MaxPlayers 2 and 3 (flags 0), server side only (the code runs only in CombatZone.SwitchToNextGroup_Server),
 * no wire change.
 *
 * Vanilla bug (disassembly of CombatZone.SwitchToNextGroup_Server, RVA 0x10BD7D0, re/disasm.py 0x1810BE3C8..0x1810BE519):
 *   1810be3c8  test bpl,bpl ; je be3de                 (faction not wiped out)
 *   1810be3cd  call CallRpcRemoveFactionFromCombat     (faction wiped out: removed)
 *   1810be3de  test sil,sil ; jne be519                (someone standing: normal turn start)
 *   1810be3e7  ... downed tick loop (TickDownedPcs_Server for the skipped faction's downed PCs)
 *   1810be50f  xor edx,edx ; mov rcx,rbx
 *   1810be514  call SwitchToNextGroup_Server           (recursion: picks the NEXT faction and fully starts its turn:
 *                                                       StartCombatTurn_Server for its PCs/car, NPC grouping and the
 *                                                       tail call CallRpcSelectNextGroup, the function's only exit)
 *   1810be519  mov rax,[rbx+60h] ...                   <- the recursion FALLS THROUGH into the turn-start block for
 *                                                       currentFaction, which the recursion has already set to the
 *                                                       next faction: StartCombatTurn_Server runs a second time for
 *                                                       its PCs and RpcSelectNextGroup is sent twice.
 * The second StartCombatTurn_Server recomputes the turn's AP from scratch, so AP carried into the turn (prepared /
 * carried-over AP, consumed by the first start) is lost. Field test 8 host log 16:13:25: Nova server-before ap=0 ->
 * server-after ap=13 (11 + 2 prepared), then server-before ap=13 -> server-after ap=11; two `combat_ap group` lines in
 * the same millisecond. t56 counted 7 such doubles in session 8 (every skipped/removed player faction). In 2P the same
 * vanilla path runs whenever a player's party is all down or incapacitated.
 *
 * Fix: a gate replaces the 10 bytes at 0x1810BE50F (`xor edx,edx; mov rcx,rbx; call SwitchToNextGroup_Server`). When
 * active it continues at a stub that makes the same recursive call and then leaves the function through its own
 * epilogue (the register restores of 0x1810BEBCE..0x1810BEC06: xmm6, r15, r14, rdi, rsi, rbp from the frame slots that
 * every path stores at 0x1810BD82B..0x1810BD85F; add rsp,0A0h; pop r13; pop r12; pop rbx) with a plain ret instead of
 * the second CallRpcSelectNextGroup. The recursion is the whole turn change; nothing after it is skipped that the
 * recursion did not already do for the same currentFaction. Only jumps INTO the site target its first byte
 * (0x1810BE3FC jle, 0x1810BE405 js: the empty and finished downed-tick loop), so the gate sees every path.
 * Inactive / failed: the gate continues at the original 10 bytes (vanilla). Byte, layout or fixup mismatch: feature off.
 *
 * Turn keeper (wl3_combat_turnstart_set_turn_keeper): called first, once per skip and only here, where its answer is
 * honoured; true = it has kept the skipped faction's turn (ended it already and recorded it), so the gate continues at
 * 0x1810BE519, the turn-start block, for the current faction (no recursion, so still one turn start). The local-test
 * bypass doesn't apply to it. */
#include "../core/framework.h"
#include "../core/il2cpp.h"
#include "../game/players.h"
#include <string.h>

#define F(t,p,o) (*(t *)((unsigned char *)(p)+(o)))
static wl3_feature combat_turnstart;
__declspec(align(4096)) static unsigned char page[4096];
static void *gate_original;
static unsigned stubs_ready,fired;
static volatile LONG bypass; /* local-test A/B switch, set only by the debug-only t60 command */
void wl3_combat_turnstart_set_bypass(int on) {InterlockedExchange(&bypass,on?1:0);}
int wl3_combat_turnstart_bypassed(void) {return bypass!=0;}
bool wl3_combat_single_turn_start(bool active,bool bypassed);
static bool (*keep_turn)(void *zone);
void wl3_combat_turnstart_set_turn_keeper(bool (*keeper)(void *zone)) {keep_turn=keeper;}

typedef struct {
    uintptr_t r15,r14,r13,r12,r11,r10,r9,r8,rdi,rsi,rbp,rbx,rdx,rcx,rax,flags,target;
} turnstart_frame;
#define GATE_OFFSET 0u
#define STUB_OFFSET 512u
#define TURN_START_RVA 0x10BE519u
static uintptr_t dispatch(turnstart_frame *r) {
    void *zone=(void *)r->rbx;
    if(stubs_ready && wl3_feature_active(&combat_turnstart) && keep_turn && keep_turn(zone))return (uintptr_t)wl3_rva(TURN_START_RVA);
    if(!stubs_ready || !wl3_combat_single_turn_start(wl3_feature_active(&combat_turnstart)!=0,bypass!=0))return (uintptr_t)gate_original;
    if(++fired<=50)wl3_log("combat_turnstart: the turn of faction %d is skipped (nobody standing) or it left the fight; the next turn is started once (vanilla starts it a second time and loses that turn's carried AP)",
                            zone?F(int,zone,0xb4):-1);
    return (uintptr_t)(page+STUB_OFFSET);
}
static void emit(unsigned char **p,const unsigned char *s,size_t n){memcpy(*p,s,n);*p+=n;}
static int make_stubs(void) {
    DWORD old;unsigned char *p=page;uintptr_t fn=(uintptr_t)dispatch,next=(uintptr_t)wl3_rva(0x10BD7D0);
    /* Gate: identical register-preserving shape to combat_turns' gates (placeholder slot, flags, 15 GPRs, aligned
     * scratch with XMM0-5 saved), then `ret` into the continuation dispatch returned. */
    static const unsigned char head[]={0x6a,0,0x9c,0x50,0x51,0x52,0x53,0x55,0x56,0x57,0x41,0x50,0x41,0x51,0x41,0x52,0x41,0x53,0x41,0x54,0x41,0x55,0x41,0x56,0x41,0x57,0x48,0x89,0xe3,0x48,0x83,0xe4,0xf0,0x48,0x81,0xec,0x80,0,0,0};
    static const unsigned char tail[]={0x48,0x89,0xdc,0x41,0x5f,0x41,0x5e,0x41,0x5d,0x41,0x5c,0x41,0x5b,0x41,0x5a,0x41,0x59,0x41,0x58,0x5f,0x5e,0x5d,0x5b,0x5a,0x59,0x58,0x9d,0xc3};
    /* Stub: the vanilla recursive call, then SwitchToNextGroup_Server's own register restores and a ret. */
    static const unsigned char call_head[]={0x33,0xd2,0x48,0x8b,0xcb,0x48,0xb8};               /* xor edx,edx; mov rcx,rbx; mov rax,imm64 */
    static const unsigned char call_tail[]={0xff,0xd0,                                          /* call rax */
        0x0f,0x28,0x74,0x24,0x70,                                                               /* movaps xmm6,[rsp+70h] */
        0x4c,0x8b,0xbc,0x24,0x80,0x00,0x00,0x00,                                                /* mov r15,[rsp+80h] */
        0x4c,0x8b,0xb4,0x24,0x88,0x00,0x00,0x00,                                                /* mov r14,[rsp+88h] */
        0x48,0x8b,0xbc,0x24,0x90,0x00,0x00,0x00,                                                /* mov rdi,[rsp+90h] */
        0x48,0x8b,0xb4,0x24,0x98,0x00,0x00,0x00,                                                /* mov rsi,[rsp+98h] */
        0x48,0x8b,0xac,0x24,0xc8,0x00,0x00,0x00,                                                /* mov rbp,[rsp+0C8h] */
        0x48,0x81,0xc4,0xa0,0x00,0x00,0x00,                                                     /* add rsp,0A0h */
        0x41,0x5d,0x41,0x5c,0x5b,0xc3};                                                         /* pop r13; pop r12; pop rbx; ret */
    emit(&p,head,sizeof(head));
    for(unsigned char k=0;k<6;++k){unsigned char s[]={0xf3,0x0f,0x7f,(unsigned char)(0x44+8*k),0x24,(unsigned char)(32+16*k)};emit(&p,s,sizeof(s));}
    {const unsigned char s[]={0x48,0x89,0xd9};emit(&p,s,sizeof(s));}                          /* mov rcx,rbx (frame) */
    *p++=0x48;*p++=0xb8;emit(&p,(unsigned char *)&fn,8);*p++=0xff;*p++=0xd0;
    {const unsigned char s[]={0x48,0x89,0x83,0x80,0,0,0};emit(&p,s,sizeof(s));}                /* mov [rbx+80h],rax */
    for(unsigned char k=0;k<6;++k){unsigned char s[]={0xf3,0x0f,0x6f,(unsigned char)(0x44+8*k),0x24,(unsigned char)(32+16*k)};emit(&p,s,sizeof(s));}
    emit(&p,tail,sizeof(tail));
    if(p>page+STUB_OFFSET)return 0;
    p=page+STUB_OFFSET;
    emit(&p,call_head,sizeof(call_head));emit(&p,(unsigned char *)&next,8);emit(&p,call_tail,sizeof(call_tail));
    if(!VirtualProtect(page,sizeof(page),PAGE_EXECUTE_READ,&old))return 0;
    return FlushInstructionCache(GetCurrentProcess(),page,sizeof(page))!=0;
}
/* hookgen.py 0x10BE50F --min 10 --expect 24: xor edx,edx; mov rcx,rbx; call SwitchToNextGroup_Server (rel32 fixup);
 * mov rax,[rbx+60h]; test rax,rax; je ... */
static const unsigned char site_expected[]={0x33,0xd2,0x48,0x8b,0xcb,0xe8,0xb7,0xf2,0xff,0xff,0x48,0x8b,0x43,0x60,0x48,0x85,0xc0,0x0f,0x84,0xe6,0x06,0x00,0x00,0x4c};
static const wl3_fixup site_fixups[]={{6,10,WL3_REL32}};
static const wl3_hook hooks[]={
    {{"combat_turnstart.recursion",0x10BE50F,site_expected,NULL,sizeof(site_expected),site_fixups,WL3_COUNT(site_fixups)},10,page+GATE_OFFSET,&gate_original}
};
/* The epilogue the stub reproduces must still be the function's (0x1810BEBCE..0x1810BEC07) and the frame stores must
 * still be where every path makes them (0x1810BD82B..0x1810BD85F). */
static const unsigned char epilogue_expected[]={0x0f,0x28,0x74,0x24,0x70,0x4c,0x8b,0xbc,0x24,0x80,0x00,0x00,0x00,0x4c,0x8b,0xb4,0x24,0x88,0x00,0x00,0x00,
    0x48,0x8b,0xbc,0x24,0x90,0x00,0x00,0x00,0x48,0x8b,0xb4,0x24,0x98,0x00,0x00,0x00,0x48,0x8b,0xac,0x24,0xc8,0x00,0x00,0x00,
    0x48,0x81,0xc4,0xa0,0x00,0x00,0x00,0x41,0x5d,0x41,0x5c,0x5b};
static const unsigned char prologue_expected[]={0x40,0x53,0x41,0x54,0x41,0x55,0x48,0x81,0xec,0xa0,0x00,0x00,0x00};
/* 0x1810BD82B: mov [rsp+0C8h],rbp; lea rcx,[rbx+0C0h]; mov [rsp+98h],rsi; xor r12d,r12d; mov [rsp+90h],rdi; xor edx,edx;
 * mov [rsp+88h],r14; mov [rsp+80h],r15; movaps [rsp+70h],xmm6 (before any branch that can reach the recursion). */
static const unsigned char saves_expected[]={0x48,0x89,0xac,0x24,0xc8,0x00,0x00,0x00,0x48,0x8d,0x8b,0xc0,0x00,0x00,0x00,0x48,0x89,0xb4,0x24,0x98,0x00,0x00,0x00,
    0x45,0x33,0xe4,0x48,0x89,0xbc,0x24,0x90,0x00,0x00,0x00,0x33,0xd2,0x4c,0x89,0xb4,0x24,0x88,0x00,0x00,0x00,0x4c,0x89,0xbc,0x24,0x80,0x00,0x00,0x00,
    0x0f,0x29,0x74,0x24,0x70};
static int post(void) {
    if(memcmp(wl3_rva(0x10BEBCE),epilogue_expected,sizeof(epilogue_expected)) ||
       memcmp(wl3_rva(0x10BD7D0),prologue_expected,sizeof(prologue_expected)) ||
       memcmp(wl3_rva(0x10BD82B),saves_expected,sizeof(saves_expected))) {
        wl3_log("combat_turnstart: SwitchToNextGroup_Server frame layout mismatch; vanilla kept");
        return 0;
    }
    /* Built here like combat_turns' gates: install precedes post_init, and no combat turn can run in between. */
    if(!make_stubs()){wl3_log("combat_turnstart: stub page setup failed; vanilla kept");return 0;}
    stubs_ready=1;
    wl3_log("combat_turnstart ready: after a skipped or removed player faction the next turn starts once");
    return 1;
}
static wl3_feature combat_turnstart={"combat_turnstart",0,NULL,0,hooks,WL3_COUNT(hooks),NULL,0,post,NULL,0,0,0};
WL3_REGISTER(combat_turnstart);
