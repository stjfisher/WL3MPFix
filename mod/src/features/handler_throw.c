#include "handler_throw.h"
#include "log_cap.h"
#include "managed_exception.h"
#include "ui_api.h"
#include <stdio.h>
#include <string.h>

#define HANDLER_NAME_RVA 0x1D5D070u
#define STACK_TEXT 2048u
#define STACK_LABEL ": its stack: "

static const MethodInfo *handler_name_m;
static uint64_t tick_ms(void) { return GetTickCount64(); }
uint64_t (*wl3_ht_now_ms)(void) = tick_ms;

void wl3_ht_bind(const wl3_ht_reports *r) {
    wl3_exception_parts e;
    handler_name_m = wl3_ui_method_rva(wl3_class("UnityEngine.Networking", "NetworkBehaviour"), "GetCmdHashHandlerName", HANDLER_NAME_RVA);
    e = wl3_exception_bind();
    if (!handler_name_m || !e.stack_trace || !e.format || !e.class_name || !e.strings)
        wl3_log("%s: some details of its throw lines can't be read (GetCmdHashHandlerName=%d Exception.get_StackTrace=%d il2cpp_format_exception=%d "
                "class name=%d string=%d); those parts read ? or are left out, and %s",
                r->prefix, handler_name_m != NULL, e.stack_trace, e.format, e.class_name, e.strings, r->details_ending);
}

bool wl3_ht_admit_lost_line(wl3_ht_reports *r, bool *last) {
    wl3_log_cap_verdict v = wl3_log_cap_admit(r->lost_lines, WL3_HT_LOST_LINES);
    if (v == WL3_LOG_CAP_DROP) return false;
    ++r->lost_lines;
    *last = v == WL3_LOG_CAP_WRITE_LAST;
    return true;
}

void wl3_ht_write_due_count(wl3_ht_reports *r) {
    unsigned long long since_last_line, all_throws;
    char line[640];
    if (!wl3_ht_budget_count_due(&r->budget, wl3_ht_now_ms(), &since_last_line, &all_throws)) return;
    (void)wl3_ht_format_count(line, sizeof(line), since_last_line, all_throws, &r->budget.last_counted, r->count_place);
    wl3_log("%s: %s", r->prefix, line);
}

void wl3_ht_report(wl3_ht_reports *r, const unsigned char *frame, size_t n, const char *batch, unsigned index, unsigned count, int32_t channel,
                   Il2CppObject *thrown) {
    wl3_ht_key key;
    wl3_ht_throw t = {0};
    char kind[96], exception[1024] = "", stack[STACK_TEXT], handler[160] = "", line[1500];
    size_t label = strlen(r->prefix) + sizeof(STACK_LABEL) - 1, stack_cap;
    wl3_ht_verdict verdict;
    wl3_exception_class(thrown, kind, sizeof(kind));
    wl3_ht_key_of(frame, n, kind, &key);
    if ((verdict = wl3_ht_budget_note(&r->budget, &key, wl3_ht_now_ms())) == WL3_HT_COUNT) return;
    if (key.has_target && handler_name_m) {
        void *args[1] = {&key.hash}, *name = NULL;
        if (wl3_ui_invoke_quiet(handler_name_m, NULL, args, &name)) wl3_ui_utf8(name, handler, sizeof(handler));
    }
    wl3_exception_text(thrown, exception, sizeof(exception));
    t.index_in_batch = index;
    t.batch_size = count;
    t.batch = batch;
    t.rest = r->rest;
    t.channel = channel;
    t.key = &key;
    t.handler_name = handler;
    t.exception_text = exception;
    t.is_last_report = verdict == WL3_HT_REPORT_LAST;
    (void)wl3_ht_format_throw(line, sizeof(line), &t);
    wl3_log("%s: %s", r->prefix, line);
    stack_cap = label < WL3_LOG_MESSAGE_CHARS ? WL3_LOG_MESSAGE_CHARS - label + 1 : 1;
    (void)wl3_exception_stack(thrown, stack, stack_cap < sizeof(stack) ? stack_cap : sizeof(stack));
    wl3_log("%s" STACK_LABEL "%s", r->prefix, stack[0] ? stack : "?");
}
