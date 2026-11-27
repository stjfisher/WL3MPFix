/* engine.c's trampoline for a hook that steals a call rel32, reached through a combat_gate page whose dispatcher runs
 * the original call (every call gate's base path): the callee returns to the call site in the game function, so the
 * return address it sees belongs to that function's .pdata entry, and an exception it raises unwinds through that
 * frame into a __try/__except two frames up with the handler's own non-volatile registers. A callee that returned
 * into the trampoline, which no RUNTIME_FUNCTION covers, would be unwound as a leaf from the game function's stack. */
#include "../src/core/framework.h"
#include "../src/features/combat_gate.h"
#include <intrin.h>
#include <stdio.h>
#include <stdarg.h>
#include <string.h>

#define RAISED 0xE0001234u
static int failures, checks;
#define CHECK(expr, what) do { ++checks; if (!(expr)) { printf("FAIL gate_unwind %s: %s (line %d)\n", what, #expr, __LINE__); ++failures; } } while (0)

static volatile int raise_now;
static int (*middle_original)(int, int);
static unsigned int dispatches;
static const void *callee_return;
static PRUNTIME_FUNCTION callee_return_entry;
static ULONG64 callee_return_base;
static CONTEXT before_call, in_handler;

__declspec(noinline) static int callee(int x) {
    callee_return = _ReturnAddress();
    callee_return_entry = RtlLookupFunctionEntry((ULONG64)(uintptr_t)callee_return, &callee_return_base, NULL);
    if (raise_now) RaiseException(RAISED, 0, 0, NULL);
    return x * 3;
}
/* a, b and the products stay live across the call, so the compiler keeps them in non-volatile registers it has to
 * save and the unwind has to give back. */
__declspec(noinline) static int middle(int a, int b) {
    int p = a * 5 + b, q = b * 11 - a, s = a ^ (b << 3);
    int r = callee(a + p);
    return r + p * 7 + q * 13 + s * 17 + a + b;
}
static int expected_middle(int a, int b) {
    int p = a * 5 + b, q = b * 11 - a, s = a ^ (b << 3);
    return (a + p) * 3 + p * 7 + q * 13 + s * 17 + a + b;
}
__declspec(noinline) static int outer(int a, int b, int *handled) {
    int r = -1;
    __try {
        RtlCaptureContext(&before_call);
        r = middle(a, b);
    } __except (GetExceptionCode() == RAISED ? EXCEPTION_EXECUTE_HANDLER : EXCEPTION_CONTINUE_SEARCH) {
        RtlCaptureContext(&in_handler);
        *handled = 1;
    }
    return r;
}

static uintptr_t original_path(wl3_combat_frame *frame, unsigned int id) {
    (void)frame;
    (void)id;
    ++dispatches;
    return (uintptr_t)middle_original;
}
__declspec(align(4096)) static unsigned char gate_page[4096];
static void logfn(const char *fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    vprintf(fmt, ap);
    puts("");
    va_end(ap);
}
static unsigned char *call_site(void) {
    unsigned char *code = (unsigned char *)middle;
    for (int i = 0; i < 256; ++i) {
        int32_t d;
        if (code[i] != 0xe8) continue;
        memcpy(&d, code + i + 1, 4);
        if (code + i + 5 + d == (unsigned char *)callee) return code + i;
    }
    return NULL;
}
/* The callee's return address is the instruction after the stolen call, and the frame an exception unwinds from it is
 * middle's. */
static int returned_to_the_call_site(const unsigned char *site) {
    ULONG64 base = 0;
    PRUNTIME_FUNCTION middle_entry = RtlLookupFunctionEntry((ULONG64)(uintptr_t)(unsigned char *)middle, &base, NULL);
    if (callee_return != site + 5) {
        printf("  the callee returned to %p, not the call site + 5 (%p)\n", callee_return, (const void *)(site + 5));
        return 0;
    }
    if (!callee_return_entry || callee_return_entry != middle_entry || callee_return_base != base) {
        printf("  RtlLookupFunctionEntry(%p) gave entry %p base %llx; middle's are %p and %llx\n", callee_return,
               (void *)callee_return_entry, callee_return_base, (void *)middle_entry, base);
        return 0;
    }
    return 1;
}
static int registers_restored(void) {
    const struct { const char *name; ULONG64 before, after; } regs[] = {
        {"rbx", before_call.Rbx, in_handler.Rbx}, {"rbp", before_call.Rbp, in_handler.Rbp},
        {"rsi", before_call.Rsi, in_handler.Rsi}, {"rdi", before_call.Rdi, in_handler.Rdi},
        {"r12", before_call.R12, in_handler.R12}, {"r13", before_call.R13, in_handler.R13},
        {"r14", before_call.R14, in_handler.R14}, {"r15", before_call.R15, in_handler.R15},
    };
    for (size_t i = 0; i < WL3_COUNT(regs); ++i)
        if (regs[i].before != regs[i].after) {
            printf("  %s: %llx before the call, %llx in the handler\n", regs[i].name, regs[i].before, regs[i].after);
            return 0;
        }
    return 1;
}

int main(void) {
    int handled = 0, a = 9, b = 4;
    unsigned char *site = call_site(), window[16];
    static const wl3_fixup rel32_first[] = {{1, 5, WL3_REL32}};
    wl3_hook hook;
    wl3_plan plan;
    setvbuf(stdout, NULL, _IONBF, 0);
    CHECK(site != NULL, "middle calls callee with a call rel32");
    if (!site) return 1;
    memcpy(window, site, sizeof(window));
    hook = (wl3_hook){{"gate_unwind.middle", 0, window, NULL, sizeof(window), rel32_first, 1}, 5, gate_page, &middle_original};

    raise_now = 1;
    CHECK(outer(a, b, &handled) == -1 && handled, "unhooked: the handler two frames up runs");
    CHECK(returned_to_the_call_site(site), "unhooked: the callee returns to the call site, in middle's unwind entry");
    CHECK(registers_restored(), "unhooked: the handler has outer's non-volatile registers");
    raise_now = 0;
    CHECK(outer(a, b, &handled) == expected_middle(a, b), "unhooked: middle's result");

    CHECK(wl3_build_hook_at(site, &hook, &plan, logfn) && wl3_commit(&plan, 1, logfn), "the call is hooked");
    CHECK(wl3_combat_gates_make(gate_page, sizeof(gate_page), 1, original_path), "the gate page is made");
    dispatches = 0;
    CHECK(outer(a, b, &handled) == expected_middle(a, b), "gated, no raise: middle's result through the original path");
    CHECK(returned_to_the_call_site(site), "gated, no raise: the callee returns to the call site, in middle's unwind entry");
    handled = 0;
    raise_now = 1;
    CHECK(outer(a, b, &handled) == -1 && handled, "gated: the handler two frames up runs");
    CHECK(returned_to_the_call_site(site), "gated: the callee returns to the call site, in middle's unwind entry");
    CHECK(registers_restored(), "gated: the handler has outer's non-volatile registers");
    handled = 0;
    CHECK(outer(a + 1, b + 2, &handled) == -1 && handled, "gated: again, with other values");
    CHECK(registers_restored(), "gated: again, the handler has outer's non-volatile registers");
    raise_now = 0;
    CHECK(outer(a + 3, b, &handled) == expected_middle(a + 3, b), "gated: middle's result after the exceptions");
    CHECK(dispatches == 4, "every gated call ran through the gate's dispatcher");
    CHECK(wl3_restore(&plan, logfn), "the hook is restored");
    if (failures) return 1;
    printf("PASS gate_unwind (%d checks): a callee reached through a gated call rel32 returns to the call site, with "
           "the calling function's unwind entry, and an exception it raises is caught two frames up with that "
           "handler's non-volatile registers intact, as without the hook\n", checks);
    return 0;
}
