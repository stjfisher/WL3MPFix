#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

size_t wl3_exception_trace_text(const uint16_t *chars, size_t n, char *out, size_t cap);

#define WL3_INVOKE_STACK_KINDS 16u
typedef struct {
    const void *method;
    char exception_class[96];
} wl3_invoke_kind;
typedef struct {
    wl3_invoke_kind seen[WL3_INVOKE_STACK_KINDS];
    unsigned count;
} wl3_invoke_kinds;
bool wl3_invoke_kind_add(wl3_invoke_kinds *kinds, const wl3_invoke_kind *kind);
size_t wl3_invoke_format_failure(char *out, size_t cap, const char *head, const char *exception_text);
