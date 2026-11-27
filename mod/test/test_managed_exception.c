#include <windows.h>
#include "../src/features/managed_exception.c"
#include <stdarg.h>
#include <stdlib.h>

static const char *scenario;
static int checks, failures;
#define CHECK(expr)                                                                                                       \
    do {                                                                                                                  \
        ++checks;                                                                                                         \
        if (!(expr)) {                                                                                                    \
            printf("FAIL managed_exception %s: %s (line %d)\n", scenario, #expr, __LINE__);                               \
            ++failures;                                                                                                   \
        }                                                                                                                 \
    } while (0)

#define LABEL "test invocation"
#define FILLS_ITS_TEXT 1
#define TWO_LINES 2
#define PERCENT 3

typedef struct {
    const char *ns, *name;
} fclass;
typedef struct {
    fclass *klass;
    int id;
} fexception;
typedef struct {
    size_t n;
    uint16_t chars[8192];
} fstring;
typedef enum { STACK_GIVES, STACK_THROWS, STACK_NULL, STACK_EMPTY, STACK_LONG } stack_mode;
typedef enum { BIND_ALL, NO_STACK_TRACE, NO_FORMAT, NO_CLASS_OF, NO_CLASS_NAME, NO_CLASS_NAMESPACE, NO_STRING_LENGTH, NO_STRING_CHARS } bind_case;

static fclass format_class = {"System", "FormatException"}, null_class = {"System", "NullReferenceException"}, global_class = {"", "GameError"};
static fexception parse_error = {&format_class, 0}, null_error = {&null_class, 0}, big_error = {&format_class, FILLS_ITS_TEXT},
                  global_error = {&global_class, 0}, split_error = {&format_class, TWO_LINES}, percent_error = {&format_class, PERCENT};
static char exception_class_tag, stack_trace_method, method_a, method_b;
static bind_case unbound;
static stack_mode stack_is;
static int stack_reads;
static fstring trace;
static int logs;
static char log_lines[64][1700];

void wl3_log(const char *fmt, ...) {
    va_list a;
    va_start(a, fmt);
    vsnprintf(log_lines[logs % 64], sizeof(log_lines[0]), fmt, a);
    va_end(a);
    ++logs;
}
static const char *log_at(int i) { return log_lines[i % 64]; }
static const char *last_log(void) { return logs ? log_at(logs - 1) : ""; }

Il2CppClass *wl3_class(const char *ns, const char *name) {
    return !strcmp(ns, "System") && !strcmp(name, "Exception") ? (Il2CppClass *)&exception_class_tag : NULL;
}
const MethodInfo *wl3_ui_method_rva(Il2CppClass *c, const char *name, DWORD rva) {
    return c == (Il2CppClass *)&exception_class_tag && !strcmp(name, "get_StackTrace") && rva == 0x1A09DF0u && unbound != NO_STACK_TRACE
               ? (const MethodInfo *)&stack_trace_method
               : NULL;
}
/* The CRT's strncpy, which il2cpp_format_exception ends in: no terminator when the text fills the size. */
static void fake_format(Il2CppObject *e, char *out, int n) {
    static char text[4096];
    const fexception *x = (const fexception *)e;
    int i = 0;
    if (x->id == FILLS_ITS_TEXT) {
        memset(text, 'E', sizeof(text) - 1);
        text[sizeof(text) - 1] = 0;
    } else if (x->id == PERCENT)
        snprintf(text, sizeof(text), "%s.%s: 100%% done %%s", x->klass->ns, x->klass->name);
    else
        snprintf(text, sizeof(text), "%s%s%s: model message%s", x->klass->ns, *x->klass->ns ? "." : "", x->klass->name,
                 x->id == TWO_LINES ? "\r\nsecond line\tend" : "");
    for (; i < n && text[i]; ++i) out[i] = text[i];
    for (; i < n; ++i) out[i] = 0;
}
static Il2CppClass *fake_class_of(Il2CppObject *o) { return (Il2CppClass *)((fexception *)o)->klass; }
static const char *fake_class_name(Il2CppClass *c) { return ((fclass *)c)->name; }
static const char *fake_class_namespace(Il2CppClass *c) { return ((fclass *)c)->ns; }
static int32_t fake_length(void *s) { return (int32_t)((fstring *)s)->n; }
static const uint16_t *fake_chars(void *s) { return ((fstring *)s)->chars; }
FARPROC wl3_il2cpp_export(const char *name) {
    if (!strcmp(name, "il2cpp_format_exception")) return unbound == NO_FORMAT ? NULL : (FARPROC)fake_format;
    if (!strcmp(name, "il2cpp_object_get_class")) return unbound == NO_CLASS_OF ? NULL : (FARPROC)fake_class_of;
    if (!strcmp(name, "il2cpp_class_get_name")) return unbound == NO_CLASS_NAME ? NULL : (FARPROC)fake_class_name;
    if (!strcmp(name, "il2cpp_class_get_namespace")) return unbound == NO_CLASS_NAMESPACE ? NULL : (FARPROC)fake_class_namespace;
    if (!strcmp(name, "il2cpp_string_length")) return unbound == NO_STRING_LENGTH ? NULL : (FARPROC)fake_length;
    if (!strcmp(name, "il2cpp_string_chars")) return unbound == NO_STRING_CHARS ? NULL : (FARPROC)fake_chars;
    return NULL;
}
static void wide(fstring *s, const char *text) {
    s->n = strlen(text);
    for (size_t i = 0; i < s->n; ++i) s->chars[i] = (unsigned char)text[i];
}
int wl3_ui_invoke_quiet(const MethodInfo *m, void *o, void **args, void **out) {
    char text[8192];
    (void)args;
    *out = NULL;
    if (m != (const MethodInfo *)&stack_trace_method) return 0;
    ++stack_reads;
    if (stack_is == STACK_THROWS) return 0;
    if (stack_is == STACK_NULL) return 1;
    if (stack_is == STACK_EMPTY) {
        trace.n = 0;
        *out = &trace;
        return 1;
    }
    snprintf(text, sizeof(text), "  at Model.Thrower%d () [0x00000] in <00>:0 \r\n  at Model.Caller () [0x00000] in <00>:0 ", ((fexception *)o)->id);
    for (int frame = 0; stack_is == STACK_LONG && frame < 80; ++frame) {
        size_t at = strlen(text);
        snprintf(text + at, sizeof(text) - at, "\r\n  at Model.Frame%02d () [0x00000] in <00>:0 ", frame);
    }
    wide(&trace, text);
    *out = &trace;
    return 1;
}

static wl3_invoke_failures reporter;
static void reset(const char *name, bind_case b) {
    scenario = name;
    unbound = b;
    stack_is = STACK_GIVES;
    stack_reads = logs = 0;
    memset(&reporter, 0, sizeof(reporter));
    reporter.label = LABEL;
    (void)wl3_exception_bind();
}
static const char *head_of(const void *method, const fexception *e) {
    static char head[128];
    snprintf(head, sizeof(head), "test invocation failed method=%p exception=%p", method, (const void *)e);
    return head;
}
static void fail(const void *method, fexception *e) { wl3_invoke_failed(&reporter, head_of(method, e), (const MethodInfo *)method, (Il2CppObject *)e); }
static bool line_is(int i, const char *a, const char *b) {
    char want[1700];
    snprintf(want, sizeof(want), "%s%s", a, b);
    return !strcmp(log_at(i), want);
}
static bool reports_without_stack(int from, int count) {
    for (int i = from; i < from + count; ++i)
        if (strncmp(log_at(i), "test invocation failed method=", 30)) return false;
    return logs == from + count;
}

static void kinds(void) {
    wl3_invoke_kinds k = {0};
    wl3_invoke_kind a = {&method_a, "System.FormatException"};
    scenario = "kinds: a kind is the method and the exception's class; each is added once";
    CHECK(wl3_invoke_kind_add(&k, &a) && !wl3_invoke_kind_add(&k, &a));
    snprintf(a.exception_class, sizeof(a.exception_class), "System.NullReferenceException");
    CHECK(wl3_invoke_kind_add(&k, &a));
    a.method = &method_b;
    CHECK(wl3_invoke_kind_add(&k, &a) && k.count == 3);
    scenario = "kinds: past WL3_INVOKE_STACK_KINDS a new kind isn't added";
    for (unsigned i = 3; i < WL3_INVOKE_STACK_KINDS; ++i) {
        snprintf(a.exception_class, sizeof(a.exception_class), "Kind%u", i);
        CHECK(wl3_invoke_kind_add(&k, &a));
    }
    snprintf(a.exception_class, sizeof(a.exception_class), "PastTheLimit");
    CHECK(!wl3_invoke_kind_add(&k, &a) && k.count == WL3_INVOKE_STACK_KINDS);
}
static void lines(void) {
    char text[256];
    size_t written;
    scenario = "failure line: the caller's head, then the exception's text";
    written = wl3_invoke_format_failure(text, sizeof(text), "head method=1", "System.FormatException: x");
    CHECK(written == strlen(text) && !strcmp(text, "head method=1: System.FormatException: x"));
    scenario = "failure line: with no exception text, the head alone";
    (void)wl3_invoke_format_failure(text, sizeof(text), "head method=1", "");
    CHECK(!strcmp(text, "head method=1"));
    (void)wl3_invoke_format_failure(text, sizeof(text), "head method=1", NULL);
    CHECK(!strcmp(text, "head method=1"));
    scenario = "failure line: the text's control characters become spaces (the head's and other bytes stay)";
    (void)wl3_invoke_format_failure(text, sizeof(text), "head\x01", "a\r\nb\tc\x1f" "d\x7f\xc3\xa9");
    CHECK(!strcmp(text, "head\x01: a  b c d\x7f\xc3\xa9"));
    scenario = "failure line: cut to the buffer, which stays terminated";
    CHECK(wl3_invoke_format_failure(text, 8, "head method=1", "x") == 7 && !strcmp(text, "head me"));
    CHECK(wl3_invoke_format_failure(text, 18, "head", "a\r\nbcdefghijklmn") == 17 && !strcmp(text, "head: a  bcdefghi"));
    CHECK(!wl3_invoke_format_failure(NULL, 8, "h", "x") && !wl3_invoke_format_failure(text, 0, "h", "x"));
    scenario = "trace text: a managed stack's lines on one line";
    {
        static const char src[] = "  at A.B () \r\n  at C.D ()";
        uint16_t w[32];
        for (size_t i = 0; i < sizeof(src) - 1; ++i) w[i] = (unsigned char)src[i];
        written = wl3_exception_trace_text(w, sizeof(src) - 1, text, sizeof(text));
        CHECK(written == strlen(text) && !strcmp(text, "at A.B () | at C.D ()"));
    }
}

static void reader(void) {
    char text[1024], kind[96], stack[256];
    reset("reader: every part bound", BIND_ALL);
    {
        wl3_exception_parts p = wl3_exception_bind();
        CHECK(p.stack_trace && p.format && p.class_name && p.strings);
    }
    wl3_exception_class((Il2CppObject *)&parse_error, kind, sizeof(kind));
    wl3_exception_text((Il2CppObject *)&parse_error, text, sizeof(text));
    CHECK(wl3_exception_stack((Il2CppObject *)&parse_error, stack, sizeof(stack)));
    CHECK(!strcmp(kind, "System.FormatException") && !strcmp(text, "System.FormatException: model message") &&
          !strcmp(stack, "at Model.Thrower0 () [0x00000] in <00>:0 | at Model.Caller () [0x00000] in <00>:0"));
    scenario = "reader: a class in the empty namespace has no leading dot";
    wl3_exception_class((Il2CppObject *)&global_error, kind, sizeof(kind));
    CHECK(!strcmp(kind, "GameError"));
    scenario = "reader: a text that fills the buffer (strncpy then writes no terminator) ends at the buffer";
    wl3_exception_text((Il2CppObject *)&big_error, text, sizeof(text));
    CHECK(strlen(text) == sizeof(text) - 1 && text[0] == 'E' && text[sizeof(text) - 2] == 'E');
    scenario = "reader: the text keeps the message's line break (only the ui and ownership lines change it)";
    wl3_exception_text((Il2CppObject *)&split_error, text, sizeof(text));
    CHECK(!strcmp(text, "System.FormatException: model message\r\nsecond line\tend"));
    scenario = "reader: a stack getter that throws, gives no string or gives an empty one reads empty with the reader bound";
    stack_is = STACK_THROWS;
    CHECK(wl3_exception_stack((Il2CppObject *)&parse_error, stack, sizeof(stack)) && !stack[0]);
    stack_is = STACK_NULL;
    CHECK(wl3_exception_stack((Il2CppObject *)&parse_error, stack, sizeof(stack)) && !stack[0]);
    stack_is = STACK_EMPTY;
    CHECK(wl3_exception_stack((Il2CppObject *)&parse_error, stack, sizeof(stack)) && !stack[0]);
    {
        static const struct {
            bind_case missing;
            bool stack_trace, format, class_name, strings;
            const char *kind;
        } cases[] = {
            {NO_STACK_TRACE, false, true, true, true, "System.FormatException"},
            {NO_FORMAT, true, false, true, true, "System.FormatException"},
            {NO_CLASS_OF, true, true, false, true, ""},
            {NO_CLASS_NAME, true, true, false, true, "System."},
            {NO_CLASS_NAMESPACE, true, true, false, true, "FormatException"},
            {NO_STRING_LENGTH, true, true, true, false, "System.FormatException"},
            {NO_STRING_CHARS, true, true, true, false, "System.FormatException"},
        };
        for (size_t i = 0; i < WL3_COUNT(cases); ++i) {
            wl3_exception_parts p;
            bool stack_bound;
            reset("reader: each missing export is reported by the bind, and the part it serves reads what remains", cases[i].missing);
            p = wl3_exception_bind();
            CHECK(p.stack_trace == cases[i].stack_trace && p.format == cases[i].format && p.class_name == cases[i].class_name &&
                  p.strings == cases[i].strings);
            wl3_exception_class((Il2CppObject *)&parse_error, kind, sizeof(kind));
            wl3_exception_text((Il2CppObject *)&parse_error, text, sizeof(text));
            stack_bound = wl3_exception_stack((Il2CppObject *)&parse_error, stack, sizeof(stack));
            CHECK(!strcmp(kind, cases[i].kind) && !text[0] == !cases[i].format && stack_bound == (cases[i].stack_trace && cases[i].strings) &&
                  !stack[0] == !stack_bound);
        }
    }
}

static void reporter_lines(void) {
    reset("a failed call: its head with the exception's type and message, then its stack as one line", BIND_ALL);
    fail(&method_a, &parse_error);
    CHECK(logs == 2 && line_is(0, head_of(&method_a, &parse_error), ": System.FormatException: model message"));
    CHECK(!strcmp(log_at(1), LABEL ": its stack: at Model.Thrower0 () [0x00000] in <00>:0 | at Model.Caller () [0x00000] in <00>:0"));
    reset("a message with a line break stays on its one line", BIND_ALL);
    fail(&method_a, &split_error);
    CHECK(logs == 2 && line_is(0, head_of(&method_a, &split_error), ": System.FormatException: model message  second line end"));
    reset("a message with % in it is written as it is", BIND_ALL);
    fail(&method_a, &percent_error);
    CHECK(logs == 2 && line_is(0, head_of(&method_a, &percent_error), ": System.FormatException: 100% done %s"));
    reset("a stack getter that throws: the stack reads ?, and the throw writes no line of its own", BIND_ALL);
    stack_is = STACK_THROWS;
    fail(&method_a, &parse_error);
    CHECK(logs == 2 && stack_reads == 1 && !strcmp(last_log(), LABEL ": its stack: ?"));
    reset("a stack getter that gives an empty string: the stack reads ?", BIND_ALL);
    stack_is = STACK_EMPTY;
    fail(&method_a, &parse_error);
    CHECK(logs == 2 && stack_reads == 1 && !strcmp(last_log(), LABEL ": its stack: ?"));
    reset("a stack longer than the log keeps: cut to fit the line, ending with ...", BIND_ALL);
    stack_is = STACK_LONG;
    fail(&method_a, &parse_error);
    {
        size_t n = strlen(last_log());
        CHECK(!strncmp(last_log(), LABEL ": its stack: at Model.Thrower0 ()", 47) && n <= WL3_LOG_MESSAGE_CHARS && n > WL3_LOG_MESSAGE_CHARS - 50 &&
              !strcmp(last_log() + n - 3, "..."));
    }
    reset("a label as long as the log line: the stack line is cut to the line, nothing past it", BIND_ALL);
    {
        static char long_label[WL3_LOG_MESSAGE_CHARS + 10];
        memset(long_label, 'L', sizeof(long_label) - 1);
        reporter.label = long_label;
        fail(&method_a, &parse_error);
        CHECK(logs == 2 && strlen(last_log()) == WL3_LOG_MESSAGE_CHARS && last_log()[WL3_LOG_MESSAGE_CHARS - 1] == 'L');
    }
    reset("before the reader is bound (a call before init): the head alone, no stack line", BIND_ALL);
    format_exception = NULL;
    class_of = NULL;
    stack_trace_m = NULL;
    text_length = NULL;
    text_chars = NULL;
    fail(&method_a, &parse_error);
    CHECK(logs == 1 && !strcmp(log_at(0), head_of(&method_a, &parse_error)) && !stack_reads);
    reset("without il2cpp_format_exception: the head alone, then the stack", NO_FORMAT);
    fail(&method_a, &parse_error);
    CHECK(logs == 2 && !strcmp(log_at(0), head_of(&method_a, &parse_error)) && strstr(log_at(1), LABEL ": its stack: at Model.Thrower0"));
    reset("without the stack getter: the failure line and no stack line", NO_STACK_TRACE);
    fail(&method_a, &parse_error);
    CHECK(logs == 1 && line_is(0, head_of(&method_a, &parse_error), ": System.FormatException: model message"));
    reset("without the string exports: no stack line, and the getter isn't called", NO_STRING_CHARS);
    fail(&method_a, &parse_error);
    CHECK(logs == 1 && !stack_reads);
    reset("without the class exports the kinds are told apart by method alone", NO_CLASS_OF);
    fail(&method_a, &parse_error);
    fail(&method_a, &null_error);
    fail(&method_b, &null_error);
    CHECK(logs == 5 && strstr(log_at(2), head_of(&method_a, &null_error)) && strstr(log_at(4), LABEL ": its stack: "));
}
static void stack_budget(void) {
    reset("a call that fails every frame writes its line every time; only the first gets a stack line", BIND_ALL);
    for (int i = 0; i < 20; ++i) fail(&method_a, &parse_error);
    CHECK(logs == 21 && stack_reads == 1 && strstr(log_at(1), LABEL ": its stack: ") && reports_without_stack(2, 19));
    reset("another exception from the same method, or the same from another method, gets its own stack line", BIND_ALL);
    fail(&method_a, &parse_error);
    fail(&method_a, &null_error);
    fail(&method_b, &parse_error);
    CHECK(logs == 6 && strstr(log_at(2), head_of(&method_a, &null_error)) && strstr(log_at(5), LABEL ": its stack: "));
    reset("the stack lines stop at WL3_INVOKE_STACK_KINDS kinds; a later kind still writes its failure line", BIND_ALL);
    {
        static fclass classes[WL3_INVOKE_STACK_KINDS + 1];
        static fexception errors[WL3_INVOKE_STACK_KINDS + 1];
        static char names[WL3_INVOKE_STACK_KINDS + 1][16];
        for (unsigned i = 0; i <= WL3_INVOKE_STACK_KINDS; ++i) {
            snprintf(names[i], sizeof(names[i]), "Kind%u", i);
            classes[i].ns = "System";
            classes[i].name = names[i];
            errors[i].klass = &classes[i];
            fail(&method_a, &errors[i]);
        }
        CHECK(logs == 2 * (int)WL3_INVOKE_STACK_KINDS + 1 && stack_reads == (int)WL3_INVOKE_STACK_KINDS);
        {
            char want[64];
            snprintf(want, sizeof(want), ": System.%s: model message", names[WL3_INVOKE_STACK_KINDS]);
            CHECK(line_is(logs - 1, head_of(&method_a, &errors[WL3_INVOKE_STACK_KINDS]), want));
        }
    }
}

int main(void) {
    setvbuf(stdout, NULL, _IONBF, 0);
    kinds();
    lines();
    reader();
    reporter_lines();
    stack_budget();
    if (failures) return 1;
    printf("PASS managed_exception (%d checks): a failed call's kind is its method and exception class, each added once up to its "
           "total; the failure line is the caller's head, the exception's type and message with its control characters as spaces, and "
           "the stack line its frames on one line cut to the log's length; the reader names a class, ends a full text and reads empty "
           "for a part it hasn't bound, and a stack getter that throws reads ? with no line of its own; before the bind or without the "
           "format export the line is the head alone; every failure writes its line, only a kind's first its stack, up to the total\n",
           checks);
    return 0;
}
