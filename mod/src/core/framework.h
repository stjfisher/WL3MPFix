#pragma once
#include <windows.h>
#include <stdint.h>
#include <stddef.h>
#ifdef WL3_VERSION_RAW /* release builds: build.bat passes /DWL3_VERSION_RAW=2.0.0-rc1 (WL3_VERSION_STR) */
#define WL3_STR_(x) #x
#define WL3_STR(x) WL3_STR_(x)
#define WL3_VERSION WL3_STR(WL3_VERSION_RAW)
#else
#define WL3_VERSION "2.0.0-dev"
#endif
#define WL3_COUNT(a) (sizeof(a)/sizeof((a)[0]))
#define WL3_MAX_BYTES 128
#define WL3_MAX_SITES 1024
#define WL3_REQUIRES_3P 1u
#define WL3_DEBUG_ONLY 2u
#define WL3_MANDATORY 4u
#define WL3_LOCAL_ONLY 8u /* t06: also require --wl3-local-test, except offline verify */

typedef void (*wl3_log_fn)(const char *, ...);
/* offset is the encoded operand, end is the next instruction offset. */
typedef enum { WL3_RIP32, WL3_REL32, WL3_REL8, WL3_UNSUPPORTED } wl3_fix_kind;
typedef struct { unsigned offset, end; wl3_fix_kind kind; } wl3_fixup;
typedef struct {
    const char *name;
    DWORD rva;
    const unsigned char *expected, *mask; /* NULL mask means all exact */
    size_t length;
    const wl3_fixup *fixups; size_t fixup_count; /* also explains mask wildcards */
} wl3_site;
typedef enum { WL3_BYTES, WL3_NOP, WL3_VALUE, WL3_CALL } wl3_patch_kind;
typedef struct {
    wl3_site site;
    size_t offset, length;
    wl3_patch_kind kind;
    const unsigned char *bytes;
    uint64_t value; /* little endian immediate/displacement, width 1/2/4/8 */
    void *callee;
} wl3_patch;
typedef struct {
    wl3_site site;
    size_t stolen;
    void *detour;
    void *original_storage; /* address of an EXACTLY typed function pointer; published by memcpy */
} wl3_hook;
typedef struct {
    const char *namespaze, *klass, *field;
    size_t expected;
} wl3_offset_check;
typedef struct wl3_feature {
    const char *name; unsigned flags;
    const wl3_patch *patches; size_t patch_count;
    const wl3_hook *hooks; size_t hook_count;
    const wl3_offset_check *offsets; size_t offset_count;
    int (*post_init)(void);
    const char *const *dependencies; size_t dependency_count;
    volatile LONG active; /* use wl3_feature_active, never write */
    int state; /* framework-owned */
} wl3_feature;
#pragma section("wl3$a", read)
#pragma section("wl3$m", read)
#pragma section("wl3$z", read)
#define WL3_REGISTER(id) __declspec(allocate("wl3$m")) wl3_feature *const wl3_reg_##id = &(id)

typedef struct { int max_players, debug_hooks, log_level, verbose; } wl3_config;
void wl3_log(const char *fmt, ...);
#define WL3_LOG_MESSAGE_CHARS 1599u
void wl3_debug(const char *fmt, ...);
int wl3_debug_enabled(void);
void wl3_log_init(void);
void wl3_log_attach(void);
void wl3_config_load(void);
const wl3_config *wl3_settings(void);
int wl3_max_players(void);
/* STARTUP ONLY: lowers effective limit; not a live uninstaller. Use fail_closed for runtime faults. */
void wl3_fallback(const char *why);
/* Sticky process-lifetime admission failure. Does NOT change MaxPlayers, deactivate hooks or uninstall patches. */
void wl3_fail_closed(const char *reason);
int wl3_failed_closed(void);
int wl3_feature_active(const wl3_feature *feature);
/* Startup only: no threads may be executing the target sites. strict scans all code. */
int wl3_features_install(HMODULE module, int include_all, int strict, wl3_log_fn log);
void wl3_features_post_init(void);
int wl3_features_verify_applied(wl3_log_fn log);
wl3_feature *const *wl3_registry_begin(void);
wl3_feature *const *wl3_registry_end(void);

/* Engine API, also usable in synthetic tests. Prepared plans own their allocation. */
typedef struct {
    const wl3_site *site;
    unsigned char *match, *target;
    size_t length;
    unsigned char before[WL3_MAX_BYTES], after[WL3_MAX_BYTES];
    void *allocation, *trampoline, *original_storage;
    int already, applied;
    int match_count; /* locator diagnostics: 0, 1, or 2 (at least two) */
    DWORD protection;
    wl3_feature *owner;
} wl3_plan;
int wl3_prepare_patch(HMODULE module, const wl3_patch *patch, int strict, wl3_plan *plan, wl3_log_fn log);
int wl3_prepare_hook(HMODULE module, const wl3_hook *hook, int strict, wl3_plan *plan, wl3_log_fn log);
int wl3_build_hook_at(unsigned char *target, const wl3_hook *hook, wl3_plan *plan, wl3_log_fn log);
int wl3_plans_overlap(const wl3_plan *a, const wl3_plan *b);
int wl3_commit(wl3_plan *plans, size_t count, wl3_log_fn log);
int wl3_restore(wl3_plan *plan, wl3_log_fn log);
void wl3_plan_discard(wl3_plan *plan);
void *wl3_alloc_near(const void *target, size_t size);
