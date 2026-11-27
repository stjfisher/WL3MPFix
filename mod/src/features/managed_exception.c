#include "managed_exception.h"
#include "ui_api.h"
#include <stdio.h>
#include <string.h>

#define STACK_TRACE_RVA 0x1A09DF0u

typedef void (*format_fn)(Il2CppObject *, char *, int);
typedef Il2CppClass *(*class_of_fn)(Il2CppObject *);
typedef const char *(*class_text_fn)(Il2CppClass *);
typedef int32_t (*string_length_fn)(void *);
typedef const uint16_t *(*string_chars_fn)(void *);

static const MethodInfo *stack_trace_m;
static format_fn format_exception;
static class_of_fn class_of;
static class_text_fn class_name, class_namespace;
static string_length_fn text_length;
static string_chars_fn text_chars;

wl3_exception_parts wl3_exception_bind(void) {
    wl3_exception_parts parts;
    stack_trace_m = wl3_ui_method_rva(wl3_class("System", "Exception"), "get_StackTrace", STACK_TRACE_RVA);
    format_exception = (format_fn)wl3_il2cpp_export("il2cpp_format_exception");
    class_of = (class_of_fn)wl3_il2cpp_export("il2cpp_object_get_class");
    class_name = (class_text_fn)wl3_il2cpp_export("il2cpp_class_get_name");
    class_namespace = (class_text_fn)wl3_il2cpp_export("il2cpp_class_get_namespace");
    text_length = (string_length_fn)wl3_il2cpp_export("il2cpp_string_length");
    text_chars = (string_chars_fn)wl3_il2cpp_export("il2cpp_string_chars");
    parts.stack_trace = stack_trace_m != NULL;
    parts.format = format_exception != NULL;
    parts.class_name = class_of && class_name && class_namespace;
    parts.strings = text_length && text_chars;
    return parts;
}

void wl3_exception_class(Il2CppObject *exception, char *out, size_t cap) {
    Il2CppClass *c = class_of ? class_of(exception) : NULL;
    const char *ns = c && class_namespace ? class_namespace(c) : NULL, *name = c && class_name ? class_name(c) : NULL;
    snprintf(out, cap, "%s%s%s", ns && *ns ? ns : "", ns && *ns ? "." : "", name ? name : "");
}

/* il2cpp_format_exception copies with strncpy, which writes no terminator when the text fills the size given. */
void wl3_exception_text(Il2CppObject *exception, char *out, size_t cap) {
    if (!cap) return;
    out[0] = 0;
    if (format_exception) format_exception(exception, out, (int)cap - 1);
    out[cap - 1] = 0;
}

/* il2cpp_format_stack_trace reads only Exception._stackTraceString, which IL2CPP's throw leaves unset (it fills
 * _stackTrace, the frames); the managed getter builds the text from those frames. It is called quietly so a getter
 * that throws can't re-enter wl3_invoke_failed. */
bool wl3_exception_stack(Il2CppObject *exception, char *out, size_t cap) {
    void *trace = NULL;
    int32_t n;
    if (cap) out[0] = 0;
    if (!stack_trace_m || !text_length || !text_chars) return false;
    if (cap && wl3_ui_invoke_quiet(stack_trace_m, exception, NULL, &trace) && trace && (n = text_length(trace)) > 0)
        (void)wl3_exception_trace_text(text_chars(trace), (size_t)n, out, cap);
    return true;
}

void wl3_invoke_failed(wl3_invoke_failures *f, const char *head, const MethodInfo *method, Il2CppObject *exception) {
    wl3_invoke_kind kind;
    char text[1024], line[WL3_LOG_MESSAGE_CHARS + 1];
    int n;
    size_t at;
    wl3_exception_text(exception, text, sizeof(text));
    (void)wl3_invoke_format_failure(line, sizeof(line), head, text);
    wl3_log("%s", line);
    memset(&kind, 0, sizeof(kind));
    kind.method = method;
    wl3_exception_class(exception, kind.exception_class, sizeof(kind.exception_class));
    if (!wl3_invoke_kind_add(&f->stacked, &kind)) return;
    n = snprintf(line, sizeof(line), "%s: its stack: ", f->label);
    at = n < 0 ? 0 : (size_t)n < sizeof(line) ? (size_t)n : sizeof(line) - 1;
    if (!wl3_exception_stack(exception, line + at, sizeof(line) - at)) return;
    if (!line[at]) (void)snprintf(line + at, sizeof(line) - at, "?");
    wl3_log("%s", line);
}
