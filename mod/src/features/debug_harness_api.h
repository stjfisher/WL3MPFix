#pragma once
#include "../core/framework.h"
/* Register from feature post_init, not DllMain. Strings are copied. Main-thread only.
   A failed registration returns 0 (disabled, duplicate, reserved name, full table).
   No replacement/unregistration: handlers/code must live until process exit. */
typedef struct wl3_harness_writer {
    void (*json)(const char *format,...); /* bounded JSON fragment, trusted format */
    void (*string)(const char *utf8);     /* escaped JSON string or null */
    void (*error)(const char *message);   /* fail response; discards partial JSON */
} wl3_harness_writer;
typedef struct wl3_harness_args {
    int argc;                           /* excludes command name */
    const char *const *argv;             /* decoded UTF-8, valid during callback */
    const char *arguments;               /* original argument text, same lifetime */
} wl3_harness_args;
typedef void (*wl3_harness_cmd_fn)(const wl3_harness_args *,const wl3_harness_writer *);
int wl3_harness_register_command(const char *name,wl3_harness_cmd_fn fn,const char *help);
/* Preferred for gameplay features: dispatch refuses a rolled-back/inactive owner. */
int wl3_harness_register_feature_command(const wl3_feature *owner,const char *name,wl3_harness_cmd_fn fn,const char *help);
/* Harness internal dispatch/query, also used by the standalone registry tests. */
int wl3_harness_dispatch(const char *name,const wl3_harness_args *,const wl3_harness_writer *);
size_t wl3_harness_command_count(void);
const char *wl3_harness_command_name(size_t index);
const char *wl3_harness_command_help(size_t index);
/* t41: per-frame callbacks, run on Unity's main thread from the harness's Game.LateUpdate hook before command
   polling. Same gating as commands (local test + DebugHooks); a rolled-back/inactive owner is skipped. Max 16. */
typedef void (*wl3_harness_tick_fn)(void);
int wl3_harness_register_tick(const wl3_feature *owner,wl3_harness_tick_fn fn);
void wl3_harness_run_ticks(void);
