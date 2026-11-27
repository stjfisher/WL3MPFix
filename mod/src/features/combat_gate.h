#pragma once
#include <stddef.h>
#include <stdint.h>

/* Mid-function gates. A gate saves every GPR, RFLAGS and XMM0-5, calls its feature's dispatcher with the saved frame
 * and the gate's id, restores the frame (with any register the dispatcher wrote in it) and returns into the
 * continuation the dispatcher picked; the hook's original trampoline is the inactive path. A dispatcher runs in the
 * middle of game code: it only reads checked fields or the native roster and picks a verified continuation, with no
 * managed allocation, invocation or exception, and keeps no managed pointer. */
typedef struct {
    uintptr_t r15,r14,r13,r12,r11,r10,r9,r8,rdi,rsi,rbp,rbx,rdx,rcx,rax,flags,target;
} wl3_combat_frame;
typedef uintptr_t (*wl3_combat_gate_dispatch)(wl3_combat_frame *frame,unsigned int id);
#define WL3_COMBAT_GATE_BYTES 256u
#define WL3_COMBAT_GATE_PAGE 4096u
/* page must be WL3_COMBAT_GATE_PAGE-aligned, size a non-zero multiple of it, and the pages hold nothing else: they are
 * made execute-read, so it can be built once. Returns 0 without writing when page or size isn't whole pages or count
 * gates don't fit. */
int wl3_combat_gates_make(unsigned char *page,size_t size,unsigned int count,wl3_combat_gate_dispatch dispatch);
