#pragma once
#include "../core/il2cpp.h"
#include "managed_exception_logic.h"

typedef struct {
    bool stack_trace, format, class_name, strings;
} wl3_exception_parts;
wl3_exception_parts wl3_exception_bind(void);
void wl3_exception_class(Il2CppObject *exception, char *out, size_t cap);
void wl3_exception_text(Il2CppObject *exception, char *out, size_t cap);
bool wl3_exception_stack(Il2CppObject *exception, char *out, size_t cap); /* false: the stack reader isn't bound */

/* Main thread only. head is the caller's whole failure line up to the exception's text. */
typedef struct {
    const char *label;
    wl3_invoke_kinds stacked;
} wl3_invoke_failures;
void wl3_invoke_failed(wl3_invoke_failures *f, const char *head, const MethodInfo *method, Il2CppObject *exception);
