#include "../src/features/ui_api.c"
#include "../src/features/managed_exception.c"
#include "../src/features/own_internal.h"
#include <stdarg.h>

static const char *scenario;
static int checks, failed;
#define CHECK(expr)                                                                                                       \
    do {                                                                                                                  \
        ++checks;                                                                                                         \
        if (!(expr)) {                                                                                                    \
            printf("FAIL invoke_failure %s: %s (line %d)\n", scenario, #expr, __LINE__);                                  \
            ++failed;                                                                                                     \
        }                                                                                                                 \
    } while (0)

extern wl3_feature *const wl3_reg_own_runtime;

typedef struct {
    const char *ns, *name;
} fclass;
typedef struct {
    const fclass *klass;
    const char *message;
} fexception;
typedef struct {
    const fclass *klass;
    const char *name;
    DWORD rva;
} fmethod;
typedef struct {
    size_t n;
    uint16_t chars[8192];
} fstring;

static const fclass object_c = {"UnityEngine", "Object"}, game_object_c = {"UnityEngine", "GameObject"}, exception_c = {"System", "Exception"},
                    int32_c = {"System", "Int32"}, format_c = {"System", "FormatException"}, null_c = {"System", "NullReferenceException"},
                    invalid_c = {"System", "InvalidOperationException"}, trade_c = {"InXile.Trade", "PartyMemberTrade"}, other_c = {"", "Model"};
static const fclass *const classes[] = {&object_c, &game_object_c, &exception_c, &int32_c, &trade_c, &other_c};
static const fmethod methods[] = {
    {&object_c, "Instantiate", 0x2544300u},       {&game_object_c, "GetComponent", 0x2299B90u}, {&game_object_c, "GetComponentsInChildren", 0x2299C90u},
    {&exception_c, "get_StackTrace", 0x1A09DF0u}, {&int32_c, "Parse", 0x22B4F70u},             {&other_c, "Explode", 0x1000u},
    {&other_c, "get_Fine", 0x2000u},              {&trade_c, "IsPlayerCreatedCharacter", 0x3000u}, {&other_c, "Collapse", 0x4000u},
    {&other_c, "Split", 0x5000u},                 {&other_c, "Recurse", 0x6000u},
};
#define STACK_GETTER (&methods[3])
#define PARSE (&methods[4])
#define EXPLODE (&methods[5])
#define FINE (&methods[6])
#define COLLAPSE (&methods[8])
#define SPLIT (&methods[9])
#define RECURSE (&methods[10])
static fexception format_error = {&format_c, "Input string was not in a correct format."},
                  null_error = {&null_c, "Object reference not set to an instance of an object."},
                  split_error = {&format_c, "first line\r\nsecond line"}, deep_error = {&invalid_c, "deep"};
static fstring trace;
static int boxed_fine = 7, stack_reads;
static bool stack_getter_throws;
static const char *missing_export;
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

static void wide(fstring *s, const char *text) {
    s->n = strlen(text);
    for (size_t i = 0; i < s->n; ++i) s->chars[i] = (unsigned char)text[i];
}
static Il2CppObject *fake_invoke(const MethodInfo *m, void *o, void **args, Il2CppObject **exc) {
    const fmethod *f = (const fmethod *)m;
    char text[8192];
    (void)args;
    *exc = NULL;
    if (f == PARSE || f == COLLAPSE) *exc = (Il2CppObject *)&format_error;
    else if (f == EXPLODE) *exc = (Il2CppObject *)&null_error;
    else if (f == SPLIT) *exc = (Il2CppObject *)&split_error;
    else if (f == RECURSE) *exc = (Il2CppObject *)&deep_error;
    else if (f == FINE) return (Il2CppObject *)&boxed_fine;
    else if (f == STACK_GETTER) {
        const fexception *e = (const fexception *)o;
        ++stack_reads;
        if (stack_getter_throws) {
            *exc = (Il2CppObject *)&null_error;
            return NULL;
        }
        snprintf(text, sizeof(text), "  at Model.%sSite () [0x00000] in <00>:0 \r\n  at Model.Caller () [0x00000] in <00>:0 ", e->klass->name);
        for (int frame = 0; e == &deep_error && frame < 80; ++frame) {
            size_t at = strlen(text);
            snprintf(text + at, sizeof(text) - at, "\r\n  at Model.Frame%02d () [0x00000] in <00>:0 ", frame);
        }
        wide(&trace, text);
        return (Il2CppObject *)&trace;
    }
    return NULL;
}
static const MethodInfo *fake_next(Il2CppClass *c, void **it) {
    size_t i = (size_t)(uintptr_t)*it;
    for (; i < WL3_COUNT(methods); ++i)
        if ((const fclass *)c == methods[i].klass) {
            *it = (void *)(uintptr_t)(i + 1);
            return (const MethodInfo *)&methods[i];
        }
    *it = (void *)(uintptr_t)i;
    return NULL;
}
static const char *fake_method_name(const MethodInfo *m) { return ((const fmethod *)m)->name; }
static uint32_t fake_param_count(const MethodInfo *m) { return (const fmethod *)m == PARSE; }
static Il2CppClass *fake_class_of(Il2CppObject *o) { return (Il2CppClass *)((const fexception *)o)->klass; }
static Il2CppClass *fake_parent(Il2CppClass *c) { (void)c; return NULL; }
static const char *fake_class_name(Il2CppClass *c) { return ((const fclass *)c)->name; }
static const char *fake_class_namespace(Il2CppClass *c) { return ((const fclass *)c)->ns; }
static int fake_length(void *s) { return (int)((fstring *)s)->n; }
static const uint16_t *fake_chars(void *s) { return ((fstring *)s)->chars; }
static void *fake_unbox(Il2CppObject *o) { return o; }
static void fake_format(Il2CppObject *e, char *out, int n) {
    char text[512];
    const fexception *x = (const fexception *)e;
    int i = 0;
    snprintf(text, sizeof(text), "%s.%s: %s", x->klass->ns, x->klass->name, x->message);
    for (; i < n && text[i]; ++i) out[i] = text[i];
    for (; i < n; ++i) out[i] = 0;
}
static void unused_export(void) {}
FARPROC wl3_il2cpp_export(const char *name) {
    static const struct {
        const char *name;
        FARPROC fn;
    } table[] = {
        {"il2cpp_object_get_class", (FARPROC)fake_class_of},     {"il2cpp_class_get_parent", (FARPROC)fake_parent},
        {"il2cpp_runtime_invoke", (FARPROC)fake_invoke},         {"il2cpp_class_get_methods", (FARPROC)fake_next},
        {"il2cpp_method_get_name", (FARPROC)fake_method_name},   {"il2cpp_method_get_param_count", (FARPROC)fake_param_count},
        {"il2cpp_object_unbox", (FARPROC)fake_unbox},            {"il2cpp_string_chars", (FARPROC)fake_chars},
        {"il2cpp_string_length", (FARPROC)fake_length},          {"il2cpp_format_exception", (FARPROC)fake_format},
        {"il2cpp_class_get_name", (FARPROC)fake_class_name},     {"il2cpp_class_get_namespace", (FARPROC)fake_class_namespace},
        {"il2cpp_class_get_field_from_name", (FARPROC)unused_export}, {"il2cpp_field_get_value", (FARPROC)unused_export},
        {"il2cpp_field_set_value", (FARPROC)unused_export},     {"il2cpp_field_get_offset", (FARPROC)unused_export},
        {"il2cpp_object_get_virtual_method", (FARPROC)unused_export}, {"il2cpp_class_get_type", (FARPROC)unused_export},
        {"il2cpp_type_get_object", (FARPROC)unused_export},
    };
    if (missing_export && !strcmp(name, missing_export)) return NULL;
    for (size_t i = 0; i < WL3_COUNT(table); ++i)
        if (!strcmp(name, table[i].name)) return table[i].fn;
    return NULL;
}
Il2CppClass *wl3_class(const char *ns, const char *name) {
    for (size_t i = 0; i < WL3_COUNT(classes); ++i)
        if (!strcmp(ns, classes[i]->ns) && !strcmp(name, classes[i]->name)) return (Il2CppClass *)classes[i];
    return NULL;
}
void *wl3_rva(DWORD rva) { return (void *)(uintptr_t)(0x180000000ull + rva); }
void *wl3_method_pointer(const MethodInfo *m) { return m ? wl3_rva(((const fmethod *)m)->rva) : NULL; }
const MethodInfo *wl3_method(Il2CppClass *c, const char *name, int argc) {
    (void)argc;
    return (const fclass *)c == &trade_c && !strcmp(name, "IsPlayerCreatedCharacter") ? (const MethodInfo *)&methods[7] : NULL;
}
const MethodInfo *wl3_method_quiet(Il2CppClass *c, const char *name, int argc) { return wl3_method(c, name, argc); }

int wl3_local_faction(void) { return 0; }
bool wl3_player_present(int f) { (void)f; return false; }
int wl3_player_faction_count(void) { return 1; }
int wl3_max_players(void) { return 3; }
bool wl3_is_player_faction(int f) { return f == 0 || f == 1 || f == 232; }
int wl3_own_slot(int f) { return f == 0 ? 0 : f == 1 ? 1 : f == 232 ? 2 : -1; }
size_t wl3_players_snapshot(wl3_player *out, size_t capacity) { (void)out; (void)capacity; return 0; }
int wl3_faction_for_connection(const void *c) { (void)c; return -1; }
const char *wl3_debug_player_slot(void) { return NULL; }
int wl3_feature_active(const wl3_feature *f) { (void)f; return 1; }
int wl3_static_get(Il2CppClass *c, const char *name, void *out) { (void)c; (void)name; (void)out; return 0; }
ptrdiff_t wl3_field_offset(Il2CppClass *c, const char *name) { (void)c; (void)name; return -1; }
Il2CppObject *wl3_gc_target(uint32_t h) { (void)h; return NULL; }
uint32_t wl3_gc_handle(Il2CppObject *o, int pinned) { (void)o; (void)pinned; return 0; }
void wl3_gc_free(uint32_t h) { (void)h; }
Il2CppObject *wl3_object_new(Il2CppClass *c) { (void)c; return NULL; }
int wl3_store_reference(Il2CppObject *owner, void **slot, void *value) { (void)owner; *slot = value; return 1; }
Il2CppString *wl3_string_new(const char *utf8) { (void)utf8; return NULL; }

static const char *text_of(const char *fmt, ...) {
    static char text[1700];
    va_list a;
    va_start(a, fmt);
    vsnprintf(text, sizeof(text), fmt, a);
    va_end(a);
    return text;
}
static bool lines_from(int first, int count) { return logs == first + count; }
static bool starts(const char *s, const char *prefix) { return !strncmp(s, prefix, strlen(prefix)); }
static int ui_call(const fmethod *m, void **out) { return wl3_ui_invoke_checked((const MethodInfo *)m, NULL, NULL, out); }
static bool own_call_ok(const fmethod *m) {
    bool ok = true;
    (void)own_invoke((const MethodInfo *)m, NULL, NULL, &ok);
    return ok;
}
static const char *ui_head(const fmethod *m, const fexception *e) {
    return text_of("ui managed invocation failed method=%p name=%s exception=%p", (const void *)m, m->name, (const void *)e);
}

static void before_init(void) {
    void *out = &boxed_fine;
    scenario = "before ui_api's post_init (a call before init): the call fails with no line";
    CHECK(!ui_call(PARSE, &out) && !out && !logs);
    scenario = "own_invoke once own_runtime's post_init ran but before the reader is bound: the pointer-only line, no stack";
    CHECK(wl3_reg_own_runtime->post_init() == 1 && !logs);
    CHECK(!own_call_ok(EXPLODE) && lines_from(0, 1) &&
          !strcmp(log_at(0), text_of("ownership managed invocation failed method=%p exception=%p", (void *)EXPLODE, (void *)&null_error)));
}
static void ui_lines(void) {
    void *out = NULL;
    int at;
    scenario = "ui_api's post_init binds the reader and writes no details line when every part is there";
    at = logs;
    CHECK(post() == 1 && logs == at);
    scenario = "a ui call that throws: the pointer-only line, then the exception's type and message; then its stack as one line";
    at = logs;
    CHECK(!ui_call(PARSE, &out) && !out && lines_from(at, 2));
    CHECK(!strcmp(log_at(at), text_of("ui managed invocation failed method=%p name=Parse exception=%p: System.FormatException: Input string was not in a "
                                      "correct format.",
                                      (void *)PARSE, (void *)&format_error)));
    CHECK(!strcmp(log_at(at + 1), "ui managed invocation: its stack: at Model.FormatExceptionSite () [0x00000] in <00>:0 | at Model.Caller () [0x00000] in <00>:0"));
    scenario = "a ui call that succeeds returns its result and writes nothing";
    at = logs;
    CHECK(ui_call(FINE, &out) == 1 && out == &boxed_fine && logs == at);
    scenario = "the same ui failure again writes its whole line again, without reading or writing a stack";
    at = logs;
    stack_reads = 0;
    CHECK(!ui_call(PARSE, &out) && lines_from(at, 1) && !stack_reads && !strcmp(log_at(at), log_at(at - 2)));
    scenario = "a message with a line break stays on the failure's one line";
    at = logs;
    CHECK(!ui_call(SPLIT, NULL) && lines_from(at, 2) &&
          !strcmp(log_at(at), text_of("%s: System.FormatException: first line  second line", ui_head(SPLIT, &split_error))));
    scenario = "a stack longer than the log keeps, through ui_api: cut to fit the line, ending with ...";
    at = logs;
    CHECK(!ui_call(RECURSE, NULL) && lines_from(at, 2));
    {
        size_t n = strlen(log_at(at + 1));
        CHECK(starts(log_at(at + 1), "ui managed invocation: its stack: at Model.InvalidOperationExceptionSite ()") && n <= WL3_LOG_MESSAGE_CHARS &&
              n > WL3_LOG_MESSAGE_CHARS - 50 && !strcmp(log_at(at + 1) + n - 3, "..."));
    }
    scenario = "a stack getter that throws in turn: the stack reads ?, and that throw writes no failure line of its own";
    at = logs;
    stack_reads = 0;
    stack_getter_throws = true;
    CHECK(!ui_call(COLLAPSE, NULL) && lines_from(at, 2) && stack_reads == 1 && !strcmp(log_at(at + 1), "ui managed invocation: its stack: ?"));
    stack_getter_throws = false;
}
static void own_lines(void) {
    int at = logs;
    scenario = "own_invoke after the bind: the pointer-only line, then the exception's type and message; then its stack";
    CHECK(!own_call_ok(EXPLODE) && lines_from(at, 2));
    CHECK(!strcmp(log_at(at), text_of("ownership managed invocation failed method=%p exception=%p: System.NullReferenceException: Object reference not set "
                                      "to an instance of an object.",
                                      (void *)EXPLODE, (void *)&null_error)));
    CHECK(starts(log_at(at + 1), "ownership managed invocation: its stack: at Model.NullReferenceExceptionSite ()"));
    scenario = "own_invoke failing again writes its line again, without a stack";
    at = logs;
    CHECK(!own_call_ok(EXPLODE) && lines_from(at, 1) && starts(log_at(at), "ownership managed invocation failed method="));
    scenario = "own_invoke with no method keeps its own line every time";
    at = logs;
    CHECK(!own_call_ok(NULL) && !own_call_ok(NULL) && lines_from(at, 2) &&
          !strcmp(log_at(at + 1), text_of("ownership managed invocation failed method=%p exception=%p", NULL, NULL)));
    scenario = "the two callers' stack kinds are apart: a method ui_api already gave a stack still gets ownership's";
    at = logs;
    CHECK(!own_call_ok(PARSE) && lines_from(at, 2) &&
          starts(log_at(at), text_of("ownership managed invocation failed method=%p exception=%p: System.FormatException", (void *)PARSE, (void *)&format_error)) &&
          starts(log_at(at + 1), "ownership managed invocation: its stack: "));
}
static void missing_format(void) {
    int at = logs;
    scenario = "ui_api without il2cpp_format_exception says so at load, and its failure line is the pointer-only line";
    missing_export = "il2cpp_format_exception";
    CHECK(post() == 1 && lines_from(at, 1) &&
          !strcmp(log_at(at), "ui_api: some details of the ui and ownership managed invocation failure lines can't be read (Exception.get_StackTrace=1 "
                              "il2cpp_format_exception=0 class name=1 string=1); those lines leave those parts out"));
    at = logs;
    CHECK(!ui_call(EXPLODE, NULL) && lines_from(at, 2) && !strcmp(log_at(at), ui_head(EXPLODE, &null_error)) &&
          starts(log_at(at + 1), "ui managed invocation: its stack: at Model.NullReferenceExceptionSite ()"));
    missing_export = NULL;
    CHECK(post() == 1);
}

int main(void) {
    setvbuf(stdout, NULL, _IONBF, 0);
    before_init();
    ui_lines();
    own_lines();
    missing_format();
    if (failed) return 1;
    printf("PASS invoke_failure (%d checks): before init a ui call fails with no line, and before the reader is bound ownership's line is the "
           "pointer-only line; once ui_api's post_init binds it, every failed ui or ownership call writes the pointer-only line with the "
           "exception's type and message on one line, and the first of each kind a stack line cut to the log's length; the callers' kinds "
           "are apart; a missing method keeps ownership's own line; without il2cpp_format_exception ui_api says so at load and the line is "
           "the pointer-only line\n",
           checks);
    return 0;
}
