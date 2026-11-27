#include "managed_exception_logic.h"
#include <stdio.h>
#include <string.h>

size_t wl3_exception_trace_text(const uint16_t *chars, size_t n, char *out, size_t cap) {
    size_t used = 0, i;
    bool line_start = true, cut = false;
    if (!out || !cap) return 0;
    for (i = 0; chars && i < n; ++i) {
        uint16_t c = chars[i];
        if (c == '\r' || c == '\n') {
            line_start = true;
            continue;
        }
        if (line_start && (c == ' ' || c == '\t')) continue;
        if (line_start && used) {
            while (used && out[used - 1] == ' ') --used;
            if (used + 3 >= cap) {
                cut = true;
                break;
            }
            memcpy(out + used, " | ", 3);
            used += 3;
        }
        line_start = false;
        if (used + 1 >= cap) {
            cut = true;
            break;
        }
        out[used++] = c >= 0x20 && c < 0x7F ? (char)c : '?';
    }
    while (used && out[used - 1] == ' ') --used;
    if (cut && cap > 3) {
        while (used + 3 >= cap) --used;
        while (used && out[used - 1] == ' ') --used;
        memcpy(out + used, "...", 3);
        used += 3;
    }
    out[used] = 0;
    return used;
}

bool wl3_invoke_kind_add(wl3_invoke_kinds *kinds, const wl3_invoke_kind *kind) {
    unsigned i;
    for (i = 0; i < kinds->count; ++i)
        if (kinds->seen[i].method == kind->method && !strcmp(kinds->seen[i].exception_class, kind->exception_class)) return false;
    if (kinds->count >= WL3_INVOKE_STACK_KINDS) return false;
    kinds->seen[kinds->count++] = *kind;
    return true;
}

static size_t written(char *out, size_t cap, int n) {
    if (n < 0) {
        out[0] = 0;
        return 0;
    }
    return (size_t)n < cap ? (size_t)n : cap - 1;
}

/* A line break in the message would split the log record. */
size_t wl3_invoke_format_failure(char *out, size_t cap, const char *head, const char *exception_text) {
    size_t n, i;
    if (!out || !cap) return 0;
    if (!head) head = "";
    if (!exception_text || !*exception_text) return written(out, cap, snprintf(out, cap, "%s", head));
    n = written(out, cap, snprintf(out, cap, "%s: %s", head, exception_text));
    for (i = strlen(head) + 2; i < n; ++i)
        if ((unsigned char)out[i] < 0x20) out[i] = ' ';
    return n;
}
