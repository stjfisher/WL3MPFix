#pragma once
#include <windows.h>
typedef struct { int enabled; int slot; wchar_t dir[MAX_PATH]; } wl3_local_options;
/* Slots: disabled=-1, host=0, guest-a=1, guest-b=2. No Steam identity spoofing. */
int wl3_split_args(wchar_t *text,wchar_t **args,int capacity);
int wl3_parse_local(const wchar_t *command,wl3_local_options *out);
int wl3_early_init(void);
int wl3_local_test(void);
int wl3_local_slot(void);
const wchar_t *wl3_local_dir(void);
int wl3_local_path(wchar_t *out,const wchar_t *relative);
int wl3_sha256_file(const wchar_t *path,unsigned char digest[32]);
/* Startup-only import transaction: exact expected pointer, CAS, rollback on failure.
   enabled=0 returns success without inspecting or changing the image. */
typedef struct {const char *name;void *expected;void *replacement;} wl3_iat_redirect;
int wl3_early_redirect_iat(HMODULE image,const char *dll,const wl3_iat_redirect *entries,size_t count,int enabled);
int wl3_early_redirect_delay_iat(HMODULE image,const char *dll,const wl3_iat_redirect *entries,size_t count,int enabled);
int wl3_early_finish_input(void); /* 1=ready/disabled, 2=DXGI not loaded yet, 0=unsupported/conflict */
const char *wl3_early_input_error(void);
int wl3_nonactivating_show(int command);
UINT wl3_nonactivating_position(UINT flags);
int wl3_block_inactive_focus(DWORD target_pid,DWORD foreground_pid,DWORD own_pid);
typedef struct {LONG installed,clip_calls,clip_release_failures,warp_calls,foreground_calls,show_remaps,clip_rect_requests,clip_probe_requests,position_remaps,dxgi_installed,focus_calls,focus_blocked;} wl3_input_stats;
void wl3_early_input_stats(wl3_input_stats *out);
/* Safe diagnostic: request confinement ONLY through a slot still owned by no_clip. */
int wl3_early_probe_clip(void);
/* t26: local-test PlayerPrefs guard on UnityPlayer's RegSetValueExA/RegDeleteValueA imports.
   Guarded names (display, quality, Unity session counter) are dropped with ERROR_SUCCESS. */
int wl3_prefs_guarded(const char *hashed_value_name);
typedef struct {LONG installed,blocked,passed;} wl3_prefs_stats;
void wl3_early_prefs_stats(wl3_prefs_stats *out);
/* Distinct base names seen (passed=0: blocked, 1: written through); 0 past the end. */
int wl3_early_prefs_name(int passed,size_t index,char *out,size_t capacity);
/* t41: local-test PlayerPrefs sandbox. UnityPlayer's open/create/delete of the owner's PlayerPrefs key
   (HKCU\Software\InxileEntertainment\Wasteland 3) go to HKCU\<root>\<slot> instead; the t26 name guard above
   still drops display/quality/session names. Installed only with --wl3-local-test, all-or-nothing, in DllMain. */
#define WL3_PREFS_SANDBOX_ROOT L"Software\\WL3MPFix-LocalTest\\PlayerPrefs"
typedef struct {LONG installed,redirects,open_failures,track_overflow,writes,reads,refused_writes,refused_reads,
    deletes,refused_deletes,owner_refusals,tracked_now,tracked_peak;} wl3_prefs_sandbox_stats;
void wl3_early_prefs_sandbox_stats(wl3_prefs_sandbox_stats *out);
const wchar_t *wl3_early_prefs_sandbox_key(void); /* HKCU-relative sandbox key; L"" when not installed */
/* Pure path rules (unit tested). hkcu_relative: a path below HKEY_CURRENT_USER. */
size_t wl3_prefs_owner_prefix(const wchar_t *hkcu_relative); /* length of the owner-key prefix, 0 = not the owner key */
/* 1 = owner key (or a subkey): out = sandbox + remainder; 0 = not the owner key; -1 = invalid/overflow. */
int wl3_prefs_sandbox_map(const wchar_t *hkcu_relative,const wchar_t *sandbox,wchar_t *out,size_t capacity);
/* Kernel key name "\REGISTRY\USER\<hive>\rest" -> "rest" ("" for the hive root); 0 when not under \REGISTRY\USER. */
int wl3_prefs_kernel_relative(const wchar_t *kernel_name,size_t length,wchar_t *out,size_t capacity);
