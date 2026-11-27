// Test for the WL3MPFix patches against a real GameAssembly.dll.
//   test_patch.exe <path to GameAssembly.dll>
// Maps the DLL without running it, applies the patches, checks re-application is detected, then
// executes the patched instructions on the CPU to check numberofAttacksRemaining for many inputs.
#include <windows.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include "../src/patch.h"

#define PATCH_RVA 0xEB0155
#define PATCH_LEN 19

static int failures;

static void log_fn(const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    printf("  log: ");
    vprintf(fmt, ap);
    printf("\n");
    va_end(ap);
}

static void check(int ok, const char *what)
{
    printf("%s  %s\n", ok ? "PASS" : "FAIL", what);
    if (!ok) failures++;
}

typedef void (*thunk_fn)(int ammo, int rounds, unsigned char *action);

// Wraps the patched bytes so they run with esi = ammo, r14d = rounds, rbx = action.
static thunk_fn make_thunk(const unsigned char *code)
{
    static const unsigned char pre[] = {
        0x53,                   // push rbx
        0x56,                   // push rsi
        0x41, 0x56,             // push r14
        0x89, 0xCE,             // mov  esi, ecx
        0x41, 0x89, 0xD6,       // mov  r14d, edx
        0x4C, 0x89, 0xC3,       // mov  rbx, r8
    };
    static const unsigned char post[] = {
        0x41, 0x5E,             // pop  r14
        0x5E,                   // pop  rsi
        0x5B,                   // pop  rbx
        0xC3,                   // ret
    };
    unsigned char *mem = VirtualAlloc(NULL, 4096, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE);
    memcpy(mem, pre, sizeof(pre));
    memcpy(mem + sizeof(pre), code, PATCH_LEN);
    memcpy(mem + sizeof(pre) + PATCH_LEN, post, sizeof(post));
    return (thunk_fn)mem;
}

int main(int argc, char **argv)
{
    if (argc < 2) { printf("usage: test_patch <GameAssembly.dll>\n"); return 2; }
    HMODULE ga = LoadLibraryExA(argv[1], NULL, DONT_RESOLVE_DLL_REFERENCES);
    check(ga != NULL, "map GameAssembly.dll");
    if (!ga) return 1;
    unsigned char *site = (unsigned char *)ga + PATCH_RVA;

    unsigned char before[PATCH_LEN];
    memcpy(before, site, PATCH_LEN);
    static const unsigned char expect_before[PATCH_LEN] = {
        0x45, 0x33, 0xC0, 0x8B, 0xD6, 0x41, 0x8B, 0xCE, 0xE8, 0xBE, 0x7F, 0x3F, 0x01,
        0x89, 0x83, 0xE4, 0x00, 0x00, 0x00};
    check(memcmp(before, expect_before, PATCH_LEN) == 0, "original bytes at patch site");

    check(wl3_apply_patches(ga, log_fn) == WL3_PATCH_APPLIED, "first application reports APPLIED");
    check(memcmp(before, site, PATCH_LEN) != 0, "bytes changed");
    check(wl3_apply_patches(ga, log_fn) == WL3_PATCH_ALREADY_APPLIED, "second application reports ALREADY_APPLIED");

    thunk_fn run = make_thunk(site);
    unsigned char action[0x100];
    int ammos[] = {0, 1, 2, 3, 7, 30};
    int rounds[] = {1, 2, 3, 6};
    int all_ok = 1;
    for (int i = 0; i < (int)(sizeof(ammos) / sizeof(ammos[0])); i++) {
        for (int j = 0; j < (int)(sizeof(rounds) / sizeof(rounds[0])); j++) {
            memset(action, 0xCC, sizeof(action));
            *(int *)(action + 0xE4) = rounds[j];   // the game stores RoundsPerAttack here first
            run(ammos[i], rounds[j], action);
            int got = *(int *)(action + 0xE4);
            int min = ammos[i] < rounds[j] ? ammos[i] : rounds[j];
            int want = min < 1 ? 1 : min;
            if (got != want) {
                printf("  ammo=%d rounds=%d -> %d, want %d\n", ammos[i], rounds[j], got, want);
                all_ok = 0;
            }
            // nothing else in the object may be touched
            for (int k = 0; k < (int)sizeof(action); k++) {
                if ((k < 0xE4 || k >= 0xE8) && action[k] != 0xCC) { all_ok = 0; printf("  stray write at +0x%X\n", k); break; }
            }
        }
    }
    check(all_ok, "numberofAttacksRemaining == max(1, min(ammoLoaded, RoundsPerAttack)) for all inputs");

    printf(failures ? "\n%d FAILED\n" : "\nall passed\n", failures);
    return failures ? 1 : 0;
}
