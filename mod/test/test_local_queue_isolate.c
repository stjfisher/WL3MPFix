/* local_queue_isolate: the real ProcessInternalMessages hook over a model of the host's LocalClient (its two lists, whose
 * items move to a larger block as they grow, the free stack, the shared NetworkMessage and its reader, the connection), with
 * handlers that run, throw (an SEH exception carrying the exception object, as IL2CPP's throw carries it, caught by a
 * model of il2cpp_runtime_invoke) or queue a message the way PostInternalMessage does, and a reader that throws past its
 * buffer's end as NetBuffer.ReadByte does. The base game's loop is modelled from the decompile as the negative control,
 * under a model of Unity's per-frame catch. Then the pure rules, post_init, the descriptor and the site against
 * GameAssembly.dll. */
#include <windows.h>
#include "../src/features/local_queue_isolate.c"
#include "../src/features/managed_exception_logic.h"
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>

static const char *scenario;
static int checks, failures;
#define CHECK(expr)                                                                                                       \
    do {                                                                                                                  \
        ++checks;                                                                                                         \
        if (!(expr)) {                                                                                                    \
            printf("FAIL local_queue_isolate %s: %s (line %d)\n", scenario, #expr, __LINE__);                             \
            ++failures;                                                                                                   \
        }                                                                                                                 \
    } while (0)

#define MANAGED_THROW 0xE04D5448u
#define POOL 512
#define SMALL_BLOCK 8
#define LIST_CAP 96
#define USER_TYPE 0x7E50
#define NOBODY 0
#define POISON 250
#define FILLS_ITS_TEXT 249

typedef struct {
    void *klass, *monitor, *bounds;
    size_t length;
    unsigned char data[24];
} fbytes;
typedef struct {
    void *klass, *monitor, *bounds;
    size_t length;
    queued items[LIST_CAP];
} fitems;
typedef struct {
    void *klass, *monitor;
    fitems *items;
    int32_t size, version;
    fitems first, grown;
} flist;
typedef struct {
    void *klass, *monitor;
    fbytes *buffer;
    size_t pos;
} freader;
typedef struct {
    void *klass, *monitor;
    int pushes;
} fstack;
typedef struct {
    unsigned char raw[0xC0];
} fraw;
typedef struct {
    Il2CppClass *klass;
    unsigned id;
} fexception;

typedef enum { RUNS, THROWS, THROWS_INDEX, QUEUES, QUEUES_THEN_THROWS, DROPS_CONNECTION } action;
typedef struct {
    action what;
    unsigned queued_id;
} script_row;
static script_row script[POOL];

static fbytes buffers[POOL], poison_bytes;
static flist lists[8];
static freader readers[4];
static fexception exceptions[POOL];
static int buffer_count, list_count, reader_count;
static fraw client, message, connection;
static fstack free_stack;
static char list_class_tag, stack_class_tag, reader_class_tag, client_class_tag, conn_class_tag, behaviour_class_tag, time_class_tag, msg_class_tag,
    exception_class_tag, null_class_tag, index_class_tag;
static fexception read_past_end = {(Il2CppClass *)&index_class_tag, 0};
static bool active, alloc_fails, stack_fails, long_trace;
static int frame, unity_caught, invokes, stores, reader_ctors, clears, adds;
static float clock_s;
static uint64_t fake_ms;
static struct {
    int frame;
    unsigned id;
    void *conn;
} ran[POOL];
static int ran_count;
static int logs;
static char log_lines[64][1600];

static uint64_t fake_now(void) { return fake_ms; }
int wl3_feature_active(const wl3_feature *f) { return f == &local_queue_isolate && active; }
void wl3_log(const char *fmt, ...) {
    va_list a;
    va_start(a, fmt);
    vsnprintf(log_lines[logs % 64], sizeof(log_lines[0]), fmt, a);
    va_end(a);
    ++logs;
}
static const char *last_log(void) { return logs ? log_lines[(logs - 1) % 64] : ""; }
static const char *log_at(int i) { return log_lines[i % 64]; }
int wl3_store_reference(Il2CppObject *owner, void **slot, void *value) {
    (void)owner;
    ++stores;
    *slot = value;
    return 1;
}

/* ---- the model's managed objects ---- */
static void list_init(flist *l) {
    memset(l, 0, sizeof(*l));
    l->klass = &list_class_tag;
    l->items = &l->first;
}
static flist *new_list(void) {
    flist *l = &lists[list_count++];
    list_init(l);
    return l;
}
Il2CppObject *wl3_object_new(Il2CppClass *klass) {
    if (alloc_fails) return NULL;
    if (klass == (Il2CppClass *)&reader_class_tag) {
        freader *r = &readers[reader_count++];
        memset(r, 0, sizeof(*r));
        r->klass = &reader_class_tag;
        return (Il2CppObject *)r;
    }
    if (klass == (Il2CppClass *)&list_class_tag) {
        flist *l = &lists[list_count++];
        memset(l, 0xAB, sizeof(*l));
        return (Il2CppObject *)l;
    }
    return NULL;
}
static fbytes *message_bytes(int16_t type, const unsigned char *payload, size_t n) {
    fbytes *b = &buffers[buffer_count++];
    memset(b, 0, sizeof(*b));
    b->length = 4 + n;
    b->data[0] = (unsigned char)n;
    b->data[2] = (unsigned char)(type & 0xFF);
    b->data[3] = (unsigned char)((uint16_t)type >> 8);
    memcpy(b->data + 4, payload, n);
    return b;
}
/* List<T>.Add past its capacity: the items move to a new array, and the old one is left behind (here poisoned). */
static void append(flist *l, const queued *q) {
    if (l->items == &l->first && l->size == SMALL_BLOCK) {
        l->grown = l->first;
        l->items = &l->grown;
        for (int i = 0; i < SMALL_BLOCK; ++i) l->first.items[i].buffer = &poison_bytes;
    }
    l->items->items[l->size++] = *q;
}
static void post_message(fbytes *b, int32_t channel) {
    queued q = {b, channel, 0};
    append((flist *)F(void *, &client, CLIENT_MSGS), &q);
}
static fbytes *queue_user(unsigned id, int16_t type, action what, unsigned queued_id) {
    unsigned char payload[1] = {(unsigned char)id};
    script[id].what = what;
    script[id].queued_id = queued_id;
    return message_bytes(type, payload, 1);
}
static void queue(unsigned id, action what) { post_message(queue_user(id, USER_TYPE, what, NOBODY), 1); }
static void queue_typed(unsigned id, int16_t type, action what) { post_message(queue_user(id, type, what, NOBODY), 1); }
static void queue_after(unsigned id, action what, unsigned later) { post_message(queue_user(id, USER_TYPE, what, later), 1); }

static void raise_managed(fexception *e) {
    ULONG_PTR info[1] = {(ULONG_PTR)e};
    RaiseException(MANAGED_THROW, 0, 1, info);
}
static int managed(EXCEPTION_POINTERS *p, fexception **out) {
    if (p->ExceptionRecord->ExceptionCode != MANAGED_THROW) return EXCEPTION_CONTINUE_SEARCH;
    *out = (fexception *)p->ExceptionRecord->ExceptionInformation[0];
    return EXCEPTION_EXECUTE_HANDLER;
}

/* NetworkConnection.InvokeHandler and the handlers: the message reads its id after msgType. */
static void model_handler(void *conn, void *msg) {
    freader *r = F(freader *, msg, MESSAGE_READER);
    unsigned id = r->buffer->data[r->pos];
    script_row row = script[id];
    ran[ran_count].frame = frame;
    ran[ran_count].conn = conn;
    ran[ran_count++].id = id;
    if (row.what == QUEUES || row.what == QUEUES_THEN_THROWS) queue(row.queued_id, RUNS);
    if (row.what == DROPS_CONNECTION) {
        F(void *, &client, CLIENT_CONNECTION) = NULL;
        clock_s += 1.0f;
    }
    if (row.what == THROWS || row.what == QUEUES_THEN_THROWS || row.what == THROWS_INDEX) {
        exceptions[id].id = id;
        exceptions[id].klass = row.what == THROWS_INDEX ? (Il2CppClass *)&index_class_tag : (Il2CppClass *)&null_class_tag;
        raise_managed(&exceptions[id]);
    }
}

typedef struct {
    void *code;
} fake_method;
static void f_reader_ctor(void *reader, void *buffer, const MethodInfo *m) {
    (void)m;
    ++reader_ctors;
    ((freader *)reader)->buffer = buffer;
    ((freader *)reader)->pos = 0;
}
static void f_reader_replace(void *reader, void *buffer, const MethodInfo *m) {
    (void)m;
    ((freader *)reader)->buffer = buffer;
    ((freader *)reader)->pos = 0;
}
static int16_t f_read_int16(void *reader, const MethodInfo *m) {
    freader *r = reader;
    int16_t v;
    (void)m;
    if (!r->buffer || r->pos + 2 > r->buffer->length) raise_managed(&read_past_end);
    v = (int16_t)(r->buffer->data[r->pos] | r->buffer->data[r->pos + 1] << 8);
    r->pos += 2;
    return v;
}
static float f_time(const MethodInfo *m) {
    (void)m;
    return clock_s;
}
static void f_list_ctor(void *list, const MethodInfo *m) {
    (void)m;
    list_init(list);
}
static void f_list_add(void *list, const queued *q, const MethodInfo *m) {
    (void)m;
    ++adds;
    append(list, q);
}
static void f_list_clear(void *list, const MethodInfo *m) {
    (void)m;
    ++clears;
    ((flist *)list)->size = 0;
}
static void f_stack_push(void *stack, const queued *q, const MethodInfo *m) {
    (void)m;
    (void)q;
    ++((fstack *)stack)->pushes;
}
static fake_method invoke_handler_method, reader_ctor_method = {(void *)f_reader_ctor}, reader_replace_method = {(void *)f_reader_replace},
                   read_int16_method = {(void *)f_read_int16}, time_method = {(void *)f_time}, list_ctor_method = {(void *)f_list_ctor},
                   list_add_method = {(void *)f_list_add}, list_clear_method = {(void *)f_list_clear}, stack_push_method = {(void *)f_stack_push},
                   handler_name_method, stack_trace_method;
static Il2CppObject *fake_invoke(const MethodInfo *m, void *o, void **args, Il2CppObject **exc) {
    fexception *caught = NULL;
    *exc = NULL;
    if (m != (const MethodInfo *)&invoke_handler_method) return NULL;
    ++invokes;
    __try {
        model_handler(o, args[0]);
    } __except (managed(GetExceptionInformation(), &caught)) {
        *exc = (Il2CppObject *)caught;
    }
    return NULL;
}
static const char *f_class_name(Il2CppClass *c) {
    return c == (Il2CppClass *)&index_class_tag ? "IndexOutOfRangeException" : c == (Il2CppClass *)&null_class_tag ? "NullReferenceException" : "?";
}
static const char *f_class_namespace(Il2CppClass *c) {
    (void)c;
    return "System";
}
static Il2CppClass *f_class_of(Il2CppObject *o) { return ((fexception *)o)->klass; }
/* The CRT's strncpy, which both il2cpp format exports end in: no terminator when the text fills the size. */
static void copy_like_strncpy(char *out, const char *text, int n) {
    int i = 0;
    for (; i < n && text[i]; ++i) out[i] = text[i];
    for (; i < n; ++i) out[i] = 0;
}
static void fake_format_exception(Il2CppObject *e, char *out, int n) {
    static char text[4096];
    const fexception *x = (const fexception *)e;
    if (x->id == FILLS_ITS_TEXT) {
        memset(text, 'E', sizeof(text) - 1);
        text[sizeof(text) - 1] = 0;
    } else
        snprintf(text, sizeof(text), "%s: model throw %u", f_class_name(x->klass), x->id);
    copy_like_strncpy(out, text, n);
}

/* ---- the base game's loop, modelled from LocalClient.ProcessInternalMessages (s9i15_unet1.c), and Unity's catch ---- */
static void base_process(void *self, const MethodInfo *m) {
    flist *tmp = F(flist *, self, CLIENT_MSGS);
    (void)m;
    if (!tmp->size) return;
    F(void *, self, CLIENT_MSGS) = F(void *, self, CLIENT_MSGS2);
    for (int32_t i = 0; i < tmp->size; ++i) {
        queued q = tmp->items->items[i];
        void *msg = F(void *, self, CLIENT_MESSAGE);
        f_reader_replace(F(void *, msg, MESSAGE_READER), q.buffer, NULL);
        (void)f_read_int16(F(void *, msg, MESSAGE_READER), NULL);
        F(int32_t, msg, MESSAGE_CHANNEL) = q.channel;
        F(void *, msg, MESSAGE_CONN) = F(void *, self, CLIENT_CONNECTION);
        F(int16_t, msg, MESSAGE_TYPE) = f_read_int16(F(void *, msg, MESSAGE_READER), NULL);
        ++invokes;
        model_handler(F(void *, self, CLIENT_CONNECTION), msg);
        ++free_stack.pushes;
        F(float, F(void *, self, CLIENT_CONNECTION), CONN_LAST_TIME) = clock_s;
    }
    F(void *, self, CLIENT_MSGS) = tmp;
    tmp->size = 0;
    {
        flist *later = F(flist *, self, CLIENT_MSGS2);
        for (int32_t i = 0; i < later->size; ++i) append(F(flist *, self, CLIENT_MSGS), &later->items->items[i]);
        later->size = 0;
    }
}
/* One frame of UNetStaticUpdate as far as the queue goes: an exception that leaves the hook is caught and logged by Unity. */
static void run_frame(void) {
    fexception *caught = NULL;
    ++frame;
    __try {
        process_detour(&client, NULL);
    } __except (managed(GetExceptionInformation(), &caught)) {
        ++unity_caught;
    }
}

/* ---- post_init's lookups ---- */
static enum {
    RESOLVE_ALL,
    NO_INVOKE_HANDLER,
    NO_READER_CTOR,
    NO_REPLACE,
    NO_READ,
    NO_TIME,
    NO_LIST_CTOR,
    NO_ADD,
    NO_CLEAR,
    NO_PUSH,
    NO_RUNTIME_INVOKE,
    NO_FIELD_TYPES,
    BAD_LIST_LAYOUT,
    BAD_ITEM_LAYOUT,
    REQUIRED_CASES,
    NO_HANDLER_NAME = REQUIRED_CASES,
    NO_STACK_TRACE,
    NO_FORMAT,
    NO_CLASS_NAME,
    NO_STRING,
    RESOLVE_CASES
} unresolved;
Il2CppClass *wl3_class(const char *ns, const char *name) {
    if (!strcmp(ns, "UnityEngine.Networking")) {
        if (!strcmp(name, "LocalClient")) return (Il2CppClass *)&client_class_tag;
        if (!strcmp(name, "NetworkReader")) return (Il2CppClass *)&reader_class_tag;
        if (!strcmp(name, "NetworkConnection")) return (Il2CppClass *)&conn_class_tag;
        if (!strcmp(name, "NetworkBehaviour")) return (Il2CppClass *)&behaviour_class_tag;
        if (!strcmp(name, "LocalClient.InternalMsg")) return (Il2CppClass *)&msg_class_tag;
    }
    if (!strcmp(ns, "UnityEngine") && !strcmp(name, "Time")) return (Il2CppClass *)&time_class_tag;
    if (!strcmp(ns, "System") && !strcmp(name, "Exception")) return (Il2CppClass *)&exception_class_tag;
    return NULL;
}
const MethodInfo *wl3_ui_method_rva(Il2CppClass *c, const char *name, DWORD rva) {
    static const struct {
        void *klass;
        const char *name;
        DWORD rva;
        fake_method *m;
        int missing;
    } table[] = {
        {&conn_class_tag, "InvokeHandler", 0x1D69B80u, &invoke_handler_method, NO_INVOKE_HANDLER},
        {&reader_class_tag, ".ctor", 0x1F6CA90u, &reader_ctor_method, NO_READER_CTOR},
        {&reader_class_tag, "Replace", 0x1F6C9E0u, &reader_replace_method, NO_REPLACE},
        {&reader_class_tag, "ReadInt16", 0x1F6B730u, &read_int16_method, NO_READ},
        {&time_class_tag, "get_time", 0x299A640u, &time_method, NO_TIME},
        {&list_class_tag, ".ctor", 0x1D896F0u, &list_ctor_method, NO_LIST_CTOR},
        {&list_class_tag, "Add", 0x2761140u, &list_add_method, NO_ADD},
        {&list_class_tag, "Clear", 0x1D84C90u, &list_clear_method, NO_CLEAR},
        {&stack_class_tag, "Push", 0x28A8630u, &stack_push_method, NO_PUSH},
        {&behaviour_class_tag, "GetCmdHashHandlerName", 0x1D5D070u, &handler_name_method, NO_HANDLER_NAME},
        {&exception_class_tag, "get_StackTrace", 0x1A09DF0u, &stack_trace_method, NO_STACK_TRACE},
    };
    for (size_t i = 0; i < WL3_COUNT(table); ++i)
        if (c == (Il2CppClass *)table[i].klass && !strcmp(name, table[i].name) && rva == table[i].rva)
            return (int)unresolved == table[i].missing ? NULL : (const MethodInfo *)table[i].m;
    return NULL;
}
void *wl3_method_pointer(const MethodInfo *m) { return m ? ((const fake_method *)m)->code : NULL; }
static FieldInfo *fake_field(Il2CppClass *owner, const char *name) {
    if (owner != (Il2CppClass *)&client_class_tag || unresolved == NO_FIELD_TYPES) return NULL;
    return !strcmp(name, "m_InternalMsgs") ? (FieldInfo *)&list_class_tag : !strcmp(name, "m_FreeMessages") ? (FieldInfo *)&stack_class_tag : NULL;
}
static const void *fake_field_type(FieldInfo *f) { return f; }
static Il2CppClass *fake_class_from_type(const void *t) { return (Il2CppClass *)(uintptr_t)t; }
typedef struct {
    size_t n;
    uint16_t chars[4096];
    char text[64];
} fstring;
static fstring handler_name, trace;
static int32_t f_string_length(void *s) { return (int32_t)((fstring *)s)->n; }
static const uint16_t *f_string_chars(void *s) { return ((fstring *)s)->chars; }
FARPROC wl3_il2cpp_export(const char *name) {
    if (!strcmp(name, "il2cpp_runtime_invoke")) return unresolved == NO_RUNTIME_INVOKE ? NULL : (FARPROC)fake_invoke;
    if (!strcmp(name, "il2cpp_format_exception")) return unresolved == NO_FORMAT ? NULL : (FARPROC)fake_format_exception;
    if (!strcmp(name, "il2cpp_object_get_class")) return unresolved == NO_CLASS_NAME ? NULL : (FARPROC)f_class_of;
    if (!strcmp(name, "il2cpp_class_get_name")) return (FARPROC)f_class_name;
    if (!strcmp(name, "il2cpp_class_get_namespace")) return (FARPROC)f_class_namespace;
    if (!strcmp(name, "il2cpp_string_length")) return unresolved == NO_STRING ? NULL : (FARPROC)f_string_length;
    if (!strcmp(name, "il2cpp_string_chars")) return (FARPROC)f_string_chars;
    if (!strcmp(name, "il2cpp_class_get_field_from_name")) return (FARPROC)fake_field;
    if (!strcmp(name, "il2cpp_field_get_type")) return (FARPROC)fake_field_type;
    if (!strcmp(name, "il2cpp_class_from_type")) return (FARPROC)fake_class_from_type;
    return NULL;
}
int wl3_list_field_layout_ok(Il2CppClass *owner, const char *field) {
    return owner == (Il2CppClass *)&client_class_tag && (!strcmp(field, "m_InternalMsgs") || !strcmp(field, "m_InternalMsgs2")) && unresolved != BAD_LIST_LAYOUT;
}
ptrdiff_t wl3_field_offset(Il2CppClass *c, const char *name) {
    if (c != (Il2CppClass *)&msg_class_tag) return -1;
    if (!strcmp(name, "buffer")) return 0x10;
    if (!strcmp(name, "channelId")) return unresolved == BAD_ITEM_LAYOUT ? 0x1C : 0x18;
    return -1;
}
static void wide(fstring *s, const char *text) {
    s->n = strlen(text);
    for (size_t i = 0; i < s->n; ++i) s->chars[i] = (unsigned char)text[i];
}
/* Exception.get_StackTrace builds its text from the frames the throw recorded. */
int wl3_ui_invoke_quiet(const MethodInfo *m, void *o, void **args, void **out) {
    char text[4096];
    if (m == (const MethodInfo *)&handler_name_method) {
        snprintf(handler_name.text, sizeof(handler_name.text), "ClientRpc:InvokeRpcModel%d", *(int32_t *)args[0]);
        *out = &handler_name;
        return 1;
    }
    if (m == (const MethodInfo *)&stack_trace_method && !stack_fails) {
        snprintf(text, sizeof(text), "  at Model.Handler%u () [0x00000] in <00>:0 \r\n  at Model.Loop () [0x00000] in <00>:0 ", ((fexception *)o)->id);
        for (int frame_no = 0; long_trace && frame_no < 80; ++frame_no) {
            size_t at = strlen(text);
            snprintf(text + at, sizeof(text) - at, "\r\n  at Model.Frame%02d () [0x00000] in <00>:0 ", frame_no);
        }
        wide(&trace, text);
        *out = &trace;
        return 1;
    }
    return 0;
}
void wl3_ui_utf8(void *s, char *out, size_t n) { snprintf(out, n, "%s", s ? ((fstring *)s)->text : ""); }

/* ---- setup and queries ---- */
static void reset(const char *name, bool on) {
    scenario = name;
    memset(script, 0, sizeof(script));
    memset(&client, 0, sizeof(client));
    memset(&message, 0, sizeof(message));
    memset(&connection, 0, sizeof(connection));
    memset(&free_stack, 0, sizeof(free_stack));
    memset(&poison_bytes, 0, sizeof(poison_bytes));
    poison_bytes.length = 5;
    poison_bytes.data[4] = POISON;
    buffer_count = list_count = reader_count = 0;
    frame = unity_caught = invokes = stores = reader_ctors = clears = adds = ran_count = 0;
    clock_s = 10.0f;
    fake_ms = 1000000;
    alloc_fails = stack_fails = long_trace = false;
    unresolved = RESOLVE_ALL;
    memset(&reports.budget, 0, sizeof(reports.budget));
    unalias_noted = false;
    reports.lost_lines = 0;
    active = on;
    CHECK(post() == 1);
    process_original = base_process;
    wl3_ht_now_ms = fake_now;
    logs = 0;
    F(void *, &client, CLIENT_MSGS) = new_list();
    F(void *, &client, CLIENT_MSGS2) = new_list();
    F(void *, &client, CLIENT_FREE) = &free_stack;
    F(void *, &client, CLIENT_MESSAGE) = &message;
    F(void *, &client, CLIENT_CONNECTION) = &connection;
    {
        freader *r = (freader *)wl3_object_new((Il2CppClass *)&reader_class_tag);
        F(void *, &message, MESSAGE_READER) = r;
    }
}
static flist *msgs(void) { return F(flist *, &client, CLIENT_MSGS); }
static flist *msgs2(void) { return F(flist *, &client, CLIENT_MSGS2); }
static bool aliased(void) { return msgs() == msgs2(); }
static const char *ran_in(int f) {
    static char text[256];
    size_t used = 0;
    text[0] = 0;
    for (int i = 0; i < ran_count; ++i)
        if (ran[i].frame == f) used += (size_t)snprintf(text + used, sizeof(text) - used, "%s%u", used ? "," : "", ran[i].id);
    return text;
}
static int runs_of(unsigned id) {
    int n = 0;
    for (int i = 0; i < ran_count; ++i) n += ran[i].id == id;
    return n;
}
static bool every_handler_ran_on(const void *conn) {
    for (int i = 0; i < ran_count; ++i)
        if (ran[i].conn != conn) return false;
    return ran_count > 0;
}
static int lines_with(const char *needle) {
    int n = 0;
    for (int i = logs > 64 ? logs - 64 : 0; i < logs; ++i) n += strstr(log_at(i), needle) != NULL;
    return n;
}
static const char *line_with(const char *needle) {
    for (int i = logs > 64 ? logs - 64 : 0; i < logs; ++i)
        if (strstr(log_at(i), needle)) return log_at(i);
    return "";
}

/* ---- the base game, the negative control ---- */
static void base_game(void) {
    reset("base game: a throw loses the rest of its batch and leaves both fields on one list", false);
    queue(1, RUNS);
    queue(2, THROWS);
    queue(3, RUNS);
    run_frame();
    CHECK(!strcmp(ran_in(1), "1,2") && !runs_of(3) && unity_caught == 1 && aliased());
    reset("base game: a second throw then replays the messages before it every frame and never reaches one after it", false);
    queue(1, THROWS);
    run_frame();
    queue(4, RUNS);
    queue(5, THROWS);
    queue(6, RUNS);
    run_frame();
    queue(7, RUNS);
    run_frame();
    run_frame();
    CHECK(!strcmp(ran_in(2), "4,5") && !strcmp(ran_in(3), "4,5") && !strcmp(ran_in(4), "4,5"));
    CHECK(!runs_of(6) && !runs_of(7) && unity_caught == 4 && aliased() && msgs()->size == 4);
    reset("base game: a buffer shorter than its header throws in the reader and loses the rest of the batch", false);
    queue(1, RUNS);
    post_message(message_bytes(USER_TYPE, (const unsigned char *)"", 0), 1);
    buffers[buffer_count - 1].length = 3;
    queue(3, RUNS);
    run_frame();
    CHECK(!strcmp(ran_in(1), "1") && unity_caught == 1 && aliased());
    reset("with the feature off the hook is the base game's loop", false);
    queue(1, RUNS);
    queue(2, THROWS);
    queue(3, RUNS);
    run_frame();
    CHECK(!strcmp(ran_in(1), "1,2") && unity_caught == 1 && aliased() && !logs);
}

/* ---- the fix ---- */
static void one_throw(void) {
    reset("a message that throws mid-batch: the rest of the batch runs, the thrower is logged once and dropped, the lists stay apart", true);
    queue(1, RUNS);
    queue(2, THROWS);
    queue(3, RUNS);
    run_frame();
    CHECK(!strcmp(ran_in(1), "1,2,3") && !unity_caught && invokes == 3 && every_handler_ran_on(&connection));
    CHECK(!aliased() && !msgs()->size && !msgs2()->size);
    CHECK(logs == 2 && lines_with("message 2 of 3 this frame (msgType 32336, channel 1) threw; it is dropped and the rest of the queue runs: "
                                 "NullReferenceException: model throw 2") == 1);
    CHECK(!strcmp(log_at(1), "local_queue_isolate: its stack: at Model.Handler2 () [0x00000] in <00>:0 | at Model.Loop () [0x00000] in <00>:0"));
    run_frame();
    CHECK(!strcmp(ran_in(2), "") && runs_of(2) == 1 && logs == 2);
    reset("every message, the thrower too, goes back to the free stack and stamps lastMessageTime", true);
    queue(1, THROWS);
    queue(2, RUNS);
    clock_s = 42.5f;
    run_frame();
    CHECK(free_stack.pushes == 2 && F(float, &connection, CONN_LAST_TIME) == 42.5f);
    CHECK(F(int16_t, &message, MESSAGE_TYPE) == USER_TYPE && F(int32_t, &message, MESSAGE_CHANNEL) == 1 && F(void *, &message, MESSAGE_CONN) == &connection);
    reset("the exception text that fills its buffer (strncpy writes no terminator then) ends at the buffer", true);
    queue(FILLS_ITS_TEXT, THROWS);
    run_frame();
    {
        const char *at = strstr(line_with("threw;"), "runs: ");
        size_t run = 0;
        if (at) {
            at += 6;
            while (at[run] == 'E') ++run;
        }
        CHECK(at && run == 1023 && !at[run]);
    }
    reset("a stack longer than the log line keeps: cut to fit the line, ending with ...", true);
    long_trace = true;
    queue(1, THROWS);
    run_frame();
    {
        size_t n = strlen(last_log());
        CHECK(!strncmp(last_log(), "local_queue_isolate: its stack: at Model.Handler1 () [0x00000] in <00>:0 | at Model.Loop ()", 90) &&
              n <= WL3_LOG_MESSAGE_CHARS && n > WL3_LOG_MESSAGE_CHARS - 50 && !strcmp(last_log() + n - 3, "..."));
    }
    reset("a stack trace the getter can't give reads ?", true);
    stack_fails = true;
    queue(1, THROWS);
    run_frame();
    CHECK(lines_with(") threw;") == 1 && !strcmp(last_log(), "local_queue_isolate: its stack: ?"));
}
static void two_throws(void) {
    reset("throws in two successive frames: nothing runs twice and new messages run", true);
    queue(1, RUNS);
    queue(2, THROWS);
    queue(3, RUNS);
    run_frame();
    queue(4, RUNS);
    queue_typed(5, USER_TYPE + 1, THROWS);
    queue(6, RUNS);
    run_frame();
    queue(7, RUNS);
    run_frame();
    run_frame();
    CHECK(!strcmp(ran_in(1), "1,2,3") && !strcmp(ran_in(2), "4,5,6") && !strcmp(ran_in(3), "7") && !strcmp(ran_in(4), ""));
    CHECK(!unity_caught && !aliased() && !msgs()->size && lines_with(") threw; it is dropped") == 2);
}
static void aliased_at_entry(void) {
    flist *one;
    reset("a pair already on one list (the base game's state after a throw) is repaired before the batch runs", true);
    one = msgs();
    F(void *, &client, CLIENT_MSGS2) = one;
    queue(1, RUNS);
    queue_after(2, QUEUES, 9);
    queue(3, RUNS);
    run_frame();
    CHECK(!strcmp(ran_in(1), "1,2,3") && !aliased() && msgs() == one && msgs()->size == 1 && !msgs2()->size);
    CHECK(lines_with("had no second list of its own (both fields on one list") == 1);
    run_frame();
    CHECK(!strcmp(ran_in(2), "9") && !aliased());
    reset("a missing second list gets one too", true);
    F(void *, &client, CLIENT_MSGS2) = NULL;
    queue(1, RUNS);
    queue_after(2, QUEUES, 9);
    run_frame();
    CHECK(!strcmp(ran_in(1), "1,2") && msgs2() && !aliased() && msgs()->size == 1);
    run_frame();
    CHECK(!strcmp(ran_in(2), "9"));
    reset("a pair on one list that can't get a fresh list still drains, a queued message running in the same frame", true);
    one = msgs();
    F(void *, &client, CLIENT_MSGS2) = one;
    queue(1, THROWS);
    queue_after(2, QUEUES, 9);
    alloc_fails = true;
    run_frame();
    CHECK(!strcmp(ran_in(1), "1,2,9") && !unity_caught && !one->size && lines_with("no fresh list could be made") == 1);
    reset("the same, with the list growing past its first block during the loop: every message is read where the list now keeps it", true);
    one = msgs();
    F(void *, &client, CLIENT_MSGS2) = one;
    queue(1, RUNS);
    queue_after(2, QUEUES, 21);
    queue_after(3, QUEUES, 22);
    queue_after(4, QUEUES, 23);
    for (unsigned id = 5; id <= 7; ++id) queue(id, RUNS);
    alloc_fails = true;
    run_frame();
    CHECK(!strcmp(ran_in(1), "1,2,3,4,5,6,7,21,22,23") && one->items == &one->grown && !runs_of(POISON) && !one->size && !unity_caught);
    reset("a missing second list that can't be made: the batch runs on the one list, a queued message in the same frame, nothing raised", true);
    F(void *, &client, CLIENT_MSGS2) = NULL;
    queue(1, RUNS);
    queue_after(2, QUEUES, 9);
    alloc_fails = true;
    run_frame();
    CHECK(!strcmp(ran_in(1), "1,2,9") && !unity_caught && !msgs2() && !msgs()->size);
    reset("the repair line is written once", true);
    for (int i = 0; i < 3; ++i) {
        F(void *, &client, CLIENT_MSGS2) = msgs();
        queue(1, RUNS);
        run_frame();
    }
    CHECK(lines_with("had no second list of its own") == 1 && runs_of(1) == 3);
}
static void queued_during_the_loop(void) {
    reset("a message a handler queues runs next frame, after the batch", true);
    queue_after(1, QUEUES, 9);
    queue(2, RUNS);
    run_frame();
    CHECK(!strcmp(ran_in(1), "1,2") && msgs()->size == 1 && !msgs2()->size);
    run_frame();
    CHECK(!strcmp(ran_in(2), "9"));
    reset("a handler that queues a message and then throws: the message still runs next frame", true);
    queue_after(1, QUEUES_THEN_THROWS, 9);
    queue(2, RUNS);
    run_frame();
    run_frame();
    CHECK(!strcmp(ran_in(1), "1,2") && !strcmp(ran_in(2), "9") && !unity_caught);
    reset("base game: the same handler's message also runs next frame (the order the fix keeps)", false);
    queue_after(1, QUEUES_THEN_THROWS, 9);
    queue(2, RUNS);
    run_frame();
    run_frame();
    CHECK(!strcmp(ran_in(1), "1") && !strcmp(ran_in(2), "9") && unity_caught == 1);
}
static void empty_queue(void) {
    flist *a, *b;
    reset("an empty queue: nothing runs and nothing is touched", true);
    a = msgs();
    b = msgs2();
    run_frame();
    CHECK(!invokes && !stores && !clears && !adds && msgs() == a && msgs2() == b && !logs && !free_stack.pushes);
    reset("no m_InternalMsgs: nothing runs and nothing is raised", true);
    F(void *, &client, CLIENT_MSGS) = NULL;
    run_frame();
    CHECK(!invokes && !unity_caught && !logs);
}
static void short_buffer(void) {
    reset("a buffer shorter than its 4-byte header: that message is dropped with a line, goes back to the free stack, the rest run", true);
    queue(1, RUNS);
    post_message(message_bytes(USER_TYPE, (const unsigned char *)"", 0), 1);
    buffers[buffer_count - 1].length = 3;
    queue(3, RUNS);
    run_frame();
    CHECK(!strcmp(ran_in(1), "1,3") && !unity_caught && !aliased() && !msgs()->size && free_stack.pushes == 3);
    CHECK(logs == 1 && lines_with("message 2 of 3 this frame is 3 bytes, short of its 4-byte header") == 1 && lines_with("the rest of the queue runs") == 1);
    reset("no buffer at all: the same", true);
    post_message(NULL, 1);
    queue(2, RUNS);
    run_frame();
    CHECK(!strcmp(ran_in(1), "2") && !unity_caught && lines_with("message 1 of 2 this frame is 0 bytes") == 1);
}
static void lost_connection(void) {
    reset("a handler that drops the connection ends the batch: the rest are dropped, the lists put back, nothing raised", true);
    queue(1, RUNS);
    queue(2, DROPS_CONNECTION);
    queue(3, RUNS);
    queue(4, RUNS);
    run_frame();
    CHECK(!strcmp(ran_in(1), "1,2") && !unity_caught && !aliased() && !msgs()->size);
    CHECK(logs == 1 && lines_with("was gone at message 3 of 4; that message and the 1 after it are dropped") == 1);
    CHECK(F(float, &connection, CONN_LAST_TIME) == 10.0f && free_stack.pushes == 2);
    reset("no shared NetworkMessage: the batch is dropped the same way", true);
    F(void *, &client, CLIENT_MESSAGE) = NULL;
    queue(1, RUNS);
    run_frame();
    CHECK(!invokes && !unity_caught && !aliased() && !msgs()->size && lines_with("at message 1 of 1") == 1);
    reset("a message with no reader yet gets one made from its buffer", true);
    F(void *, &message, MESSAGE_READER) = NULL;
    queue(1, RUNS);
    queue(2, RUNS);
    run_frame();
    CHECK(!strcmp(ran_in(1), "1,2") && reader_ctors == 1 && F(void *, &message, MESSAGE_READER) != NULL);
    reset("no reader can be made: the batch is dropped, nothing raised", true);
    F(void *, &message, MESSAGE_READER) = NULL;
    alloc_fails = true;
    queue(1, RUNS);
    run_frame();
    CHECK(!invokes && !unity_caught && !msgs()->size && lines_with("or that message's reader was gone") == 1);
    reset("the lost-message lines stop at their cap, the last saying so", true);
    F(void *, &client, CLIENT_CONNECTION) = NULL;
    for (unsigned i = 0; i < WL3_HT_LOST_LINES + 2; ++i) {
        queue(1, RUNS);
        run_frame();
    }
    CHECK(logs == (int)WL3_HT_LOST_LINES && lines_with("was gone at message 1 of 1") == (int)WL3_HT_LOST_LINES &&
          strstr(last_log(), "; later lines like this are dropped"));
    CHECK(!strstr(log_at((int)WL3_HT_LOST_LINES - 2), "later lines") && !invokes && !unity_caught);
}
static void rpc_bytes(unsigned char *out, size_t *n, int32_t hash, uint32_t net) {
    *n = wl3_ht_pack_u32((uint32_t)hash, out);
    *n += wl3_ht_pack_u32(net, out + *n);
}
/* The model's handler reads its script row at the reader's position after msgType, which for an Rpc is the hash's first byte. */
static void rpc_lines(void) {
    unsigned char rpc[10], vars[2] = {7, 0};
    size_t n;
    reset("an Rpc's line names its netId, hash and handler; an UpdateVars line has neither", true);
    rpc_bytes(rpc, &n, -1234567, 1843);
    script[rpc[0]].what = THROWS;
    post_message(message_bytes(WL3_HT_MSG_RPC, rpc, n), 0);
    script[7].what = THROWS;
    post_message(message_bytes(8, vars, sizeof(vars)), 2);
    run_frame();
    CHECK(lines_with("message 1 of 2 this frame (msgType 2 Rpc, netId 1843, hash -1234567 ClientRpc:InvokeRpcModel-1234567, channel 0) threw") == 1);
    CHECK(lines_with("message 2 of 2 this frame (msgType 8 UpdateVars, channel 2) threw") == 1);
}
static void line_budget(void) {
    const unsigned extra = 3;
    char count_line[256];
    reset("a throw that repeats gets one full report; later ones are counted, a different throw still gets its own report, and the same "
          "Rpc on another netId is counted",
          true);
    queue(1, THROWS);
    run_frame();
    for (int i = 0; i < 20; ++i) {
        fake_ms += 16;
        queue(1, THROWS);
        run_frame();
    }
    CHECK(logs == 2 && runs_of(1) == 21 && !unity_caught);
    queue(2, THROWS_INDEX);
    run_frame();
    {
        unsigned char rpc[10];
        size_t n;
        rpc_bytes(rpc, &n, -77, 1843);
        script[rpc[0]].what = THROWS;
        post_message(message_bytes(WL3_HT_MSG_RPC, rpc, n), 0);
        run_frame();
        rpc_bytes(rpc, &n, -77, 1844);
        post_message(message_bytes(WL3_HT_MSG_RPC, rpc, n), 0);
        run_frame();
    }
    CHECK(logs == 6 && lines_with("IndexOutOfRangeException: model throw 2") == 1 && lines_with("netId 1843, hash -77") == 1 &&
          !lines_with("netId 1844"));
    fake_ms += WL3_HT_SUMMARY_MS;
    run_frame();
    CHECK(logs == 7 && strstr(last_log(), "local_queue_isolate: 21 more handler throws in the host's local queue since the last count line, each "
                                          "dropped like the ones above (24 in all); the last: msgType 2 Rpc, netId 1844, hash -77, "
                                          "System.NullReferenceException"));
    reset("the full reports stop at their total, the last saying so; the throws past it are counted and the count is written once a window", true);
    for (unsigned i = 1; i <= WL3_HT_FULL_REPORTS + extra; ++i) queue_typed(i, (int16_t)(USER_TYPE + i), THROWS);
    run_frame();
    CHECK(runs_of(WL3_HT_FULL_REPORTS + extra) == 1 && !unity_caught);
    CHECK(logs == 2 * (int)WL3_HT_FULL_REPORTS && strstr(log_at(2 * (int)WL3_HT_FULL_REPORTS - 2), "; later throws are counted, not written"));
    CHECK(!strstr(log_at(2 * (int)WL3_HT_FULL_REPORTS - 4), "later throws"));
    fake_ms += WL3_HT_SUMMARY_MS - 1;
    run_frame();
    CHECK(logs == 2 * (int)WL3_HT_FULL_REPORTS);
    fake_ms += 1;
    run_frame();
    snprintf(count_line, sizeof(count_line), "%u more handler throws in the host's local queue since the last count line, each dropped like the ones above (%u in all)",
             extra, WL3_HT_FULL_REPORTS + extra);
    CHECK(logs == 2 * (int)WL3_HT_FULL_REPORTS + 1 && strstr(last_log(), count_line));
    fake_ms += 10 * WL3_HT_SUMMARY_MS;
    run_frame();
    CHECK(logs == 2 * (int)WL3_HT_FULL_REPORTS + 1);
}

/* ---- the pure rules ---- */
static void rules(void) {
    uint32_t v = 0, h = 0, n = 0;
    unsigned char p[5];
    scenario = "rules: NetworkReader.ReadPackedUInt32's five forms and their edges";
    p[0] = 240;
    CHECK(wl3_ht_packed_u32(p, 1, &v) == 1 && v == 240);
    p[0] = 241, p[1] = 0;
    CHECK(wl3_ht_packed_u32(p, 2, &v) == 2 && v == 240);
    p[0] = 248, p[1] = 255;
    CHECK(wl3_ht_packed_u32(p, 2, &v) == 2 && v == 2287);
    p[0] = 249, p[1] = 0, p[2] = 0;
    CHECK(wl3_ht_packed_u32(p, 3, &v) == 3 && v == 2288);
    p[0] = 249, p[1] = 255, p[2] = 255;
    CHECK(wl3_ht_packed_u32(p, 3, &v) == 3 && v == 67823);
    p[0] = 250, p[1] = 1, p[2] = 2, p[3] = 3;
    CHECK(wl3_ht_packed_u32(p, 4, &v) == 4 && v == 0x030201);
    p[0] = 251, p[1] = 1, p[2] = 2, p[3] = 3, p[4] = 4;
    CHECK(wl3_ht_packed_u32(p, 5, &v) == 5 && v == 0x04030201);
    p[0] = 255;
    CHECK(wl3_ht_packed_u32(p, 5, &v) == 5 && v == 0x04030201);
    CHECK(!wl3_ht_packed_u32(p, 4, &v) && !wl3_ht_packed_u32(p, 0, &v) && !wl3_ht_packed_u32(NULL, 5, &v));
    p[0] = 241;
    CHECK(!wl3_ht_packed_u32(p, 1, &v));
    p[0] = 249;
    CHECK(!wl3_ht_packed_u32(p, 2, &v));
    p[0] = 250;
    CHECK(!wl3_ht_packed_u32(p, 3, &v));
    scenario = "rules: NetworkWriter.WritePackedUInt32's forms at each edge, and read back";
    {
        static const struct {
            uint32_t value;
            size_t n;
            unsigned char first;
        } rows[] = {{0, 1, 0},          {240, 1, 240},       {241, 2, 241},       {2287, 2, 248},           {2288, 3, 249},
                    {67823, 3, 249},    {67824, 4, 250},     {0xFFFFFFu, 4, 250}, {0x1000000u, 5, 251},     {0xFFFFFFFFu, 5, 251}};
        for (size_t i = 0; i < WL3_COUNT(rows); ++i) {
            unsigned char out[5];
            size_t used = wl3_ht_pack_u32(rows[i].value, out);
            CHECK(used == rows[i].n && out[0] == rows[i].first && wl3_ht_packed_u32(out, used, &v) == used && v == rows[i].value);
        }
    }
    scenario = "rules: an Rpc's and a Command's target is its hash, then its netId; other types (SyncEvent among them) and short buffers have none";
    {
        unsigned char rpc[] = {9, 0, 2, 0, 0x30, 0x40};
        CHECK(wl3_ht_call_target(rpc, sizeof(rpc), &h, &n) && h == 0x30 && n == 0x40);
        CHECK(!wl3_ht_call_target(rpc, 5, &h, &n) && !wl3_ht_call_target(rpc, 3, &h, &n) && !wl3_ht_call_target(NULL, 6, &h, &n));
        rpc[2] = WL3_HT_MSG_COMMAND;
        h = n = 0;
        CHECK(wl3_ht_call_target(rpc, sizeof(rpc), &h, &n) && h == 0x30 && n == 0x40 && !wl3_ht_call_target(rpc, 5, &h, &n));
        rpc[2] = 7;
        CHECK(!wl3_ht_call_target(rpc, sizeof(rpc), &h, &n));
        rpc[2] = 8;
        CHECK(!wl3_ht_call_target(rpc, sizeof(rpc), &h, &n));
        rpc[2] = 2, rpc[3] = 1;
        CHECK(!wl3_ht_call_target(rpc, sizeof(rpc), &h, &n));
    }
    scenario = "rules: a throw's key: its type, an Rpc's target and the exception's class";
    {
        unsigned char rpc[] = {9, 0, 2, 0, 0x30, 0x40}, partial[] = {9, 0, 2, 0, 0x30};
        wl3_ht_key k;
        wl3_ht_key_of(rpc, sizeof(rpc), "System.NullReferenceException", &k);
        CHECK(k.type == 2 && k.has_target && k.hash == 0x30 && k.net == 0x40 && !strcmp(k.exception_class, "System.NullReferenceException"));
        wl3_ht_key_of(partial, sizeof(partial), NULL, &k);
        CHECK(k.type == 2 && !k.has_target && !k.hash && !k.net && !k.exception_class[0]);
        wl3_ht_key_of(rpc, 3, "x", &k);
        CHECK(k.type == -1 && !k.has_target);
        wl3_ht_key_of(NULL, 0, "x", &k);
        CHECK(k.type == -1);
    }
    scenario = "rules: MsgType names, from dump.cs's UnityEngine.Networking.MsgType";
    CHECK(!strcmp(wl3_ht_msg_type_name(1), "ObjectDestroy") && !strcmp(wl3_ht_msg_type_name(2), "Rpc") && !strcmp(wl3_ht_msg_type_name(8), "UpdateVars"));
    CHECK(!strcmp(wl3_ht_msg_type_name(18), "PeerClientAuthority") && !strcmp(wl3_ht_msg_type_name(32), "Connect"));
    CHECK(!strcmp(wl3_ht_msg_type_name(39), "Scene") && !strcmp(wl3_ht_msg_type_name(47), "ReconnectPlayer"));
    CHECK(!wl3_ht_msg_type_name(0) && !wl3_ht_msg_type_name(19) && !wl3_ht_msg_type_name(31) && !wl3_ht_msg_type_name(48) && !wl3_ht_msg_type_name(-1) &&
          !wl3_ht_msg_type_name(0x7E31));
    scenario = "rules: the throw line";
    {
        char text[512];
        wl3_ht_key k = {2, true, -77, 1843, "System.NullReferenceException"};
        wl3_ht_throw t = {4, 9, "this frame", "queue", 0, &k, "ClientRpc:InvokeRpcRpcCommandInteract", "NullReferenceException: x", false};
        size_t written = wl3_ht_format_throw(text, sizeof(text), &t);
        CHECK(written == strlen(text));
        CHECK(!strcmp(text, "message 5 of 9 this frame (msgType 2 Rpc, netId 1843, hash -77 ClientRpc:InvokeRpcRpcCommandInteract, channel 0) threw; it is "
                            "dropped and the rest of the queue runs: NullReferenceException: x"));
        t.handler_name = "";
        t.is_last_report = true;
        t.exception_text = NULL;
        (void)wl3_ht_format_throw(text, sizeof(text), &t);
        CHECK(strstr(text, "hash -77, channel 0) threw") && strstr(text, "runs: ?; later throws are counted, not written"));
        k.has_target = false;
        k.type = 0x7E31;
        (void)wl3_ht_format_throw(text, sizeof(text), &t);
        CHECK(strstr(text, "(msgType 32305, channel 0) threw"));
        written = wl3_ht_format_throw(text, 8, &t);
        CHECK(written == 7 && strlen(text) == 7 && !wl3_ht_format_throw(NULL, 8, &t) && !wl3_ht_format_throw(text, 0, &t));
    }
    scenario = "rules: the count line names the last counted throw";
    {
        char text[512];
        wl3_ht_key k = {2, true, -77, 1843, "System.IndexOutOfRangeException"};
        size_t written = wl3_ht_format_count(text, sizeof(text), 5, 21, &k, "in the host's local queue");
        CHECK(written == strlen(text) &&
              !strcmp(text, "5 more handler throws in the host's local queue since the last count line, each dropped like the ones above (21 in all); the "
                            "last: msgType 2 Rpc, netId 1843, hash -77, System.IndexOutOfRangeException"));
        k.exception_class[0] = 0;
        k.has_target = false;
        (void)wl3_ht_format_count(text, sizeof(text), 1, 1, &k, "in the host's local queue");
        CHECK(strstr(text, "the last: msgType 2 Rpc, ?"));
    }
    scenario = "rules: the budget, one full report a key (an Rpc's netId not in it) up to the total";
    {
        wl3_ht_budget b = {0};
        unsigned long long since = 0, all = 0;
        wl3_ht_key k = {0};
        CHECK(wl3_ht_budget_note(&b, &k, 5) == WL3_HT_REPORT && wl3_ht_budget_note(&b, &k, 6) == WL3_HT_COUNT);
        k.has_target = true, k.hash = 1, k.net = 2;
        CHECK(wl3_ht_budget_note(&b, &k, 7) == WL3_HT_REPORT);
        k.net = 3;
        CHECK(wl3_ht_budget_note(&b, &k, 7) == WL3_HT_COUNT);
        k.hash = 9;
        CHECK(wl3_ht_budget_note(&b, &k, 7) == WL3_HT_REPORT);
        snprintf(k.exception_class, sizeof(k.exception_class), "System.Other");
        CHECK(wl3_ht_budget_note(&b, &k, 7) == WL3_HT_REPORT && b.reports == 4);
        for (int16_t t = 1; b.reports + 1 < WL3_HT_FULL_REPORTS; ++t) {
            k.type = t;
            CHECK(wl3_ht_budget_note(&b, &k, 8) == WL3_HT_REPORT);
        }
        k.type = 100;
        CHECK(wl3_ht_budget_note(&b, &k, 100) == WL3_HT_REPORT_LAST);
        k.type = 101;
        CHECK(wl3_ht_budget_note(&b, &k, 200) == WL3_HT_COUNT && !strcmp(b.last_counted.exception_class, "System.Other") && b.last_counted.type == 101);
        CHECK(!wl3_ht_budget_count_due(&b, 6 + WL3_HT_SUMMARY_MS - 1, &since, &all));
        CHECK(wl3_ht_budget_count_due(&b, 6 + WL3_HT_SUMMARY_MS, &since, &all) && since == 3 && all == WL3_HT_FULL_REPORTS + 3);
        CHECK(!wl3_ht_budget_count_due(&b, 6 + 3 * WL3_HT_SUMMARY_MS, &since, &all));
        CHECK(wl3_ht_budget_note(&b, &k, 10000000) == WL3_HT_COUNT && !wl3_ht_budget_count_due(&b, 10000000 + WL3_HT_SUMMARY_MS - 1, &since, &all));
    }
    scenario = "rules: a managed stack trace as one line";
    {
        static const char src[] = "  at A.B () [0x0] in <1>:0 \r\n  at C.D ()\n\tat E";
        uint16_t w[64];
        char text[128];
        size_t len = strlen(src);
        for (size_t i = 0; i < len; ++i) w[i] = (unsigned char)src[i];
        w[len] = 0xE9;
        size_t written = wl3_exception_trace_text(w, len + 1, text, sizeof(text));
        CHECK(written == strlen(text) && !strcmp(text, "at A.B () [0x0] in <1>:0 | at C.D () | at E?"));
        CHECK(wl3_exception_trace_text(w, len, text, 12) == 11 && !strcmp(text, "at A.B (..."));
        CHECK(wl3_exception_trace_text(w, len, text, 28) == 27 && !strcmp(text, "at A.B () [0x0] in <1>:0..."));
        CHECK(wl3_exception_trace_text(w, len, text, 3) == 2 && !strcmp(text, "at"));
        CHECK(!wl3_exception_trace_text(NULL, 5, text, sizeof(text)) && !text[0] && !wl3_exception_trace_text(w, len, NULL, 8) && !wl3_exception_trace_text(w, len, text, 0));
    }
}

static void post_checks(void) {
    scenario = "post_init: every method resolves at its RVA and the layouts hold";
    unresolved = RESOLVE_ALL;
    logs = 0;
    CHECK(post() == 1 && logs == 1 && strstr(last_log(), "local_queue_isolate ready:"));
    CHECK(list_add == f_list_add && list_clear == f_list_clear && list_ctor == f_list_ctor && stack_push == f_stack_push && invoke == fake_invoke &&
          read_int16 == f_read_int16 && reader_ctor == f_reader_ctor && reader_replace == f_reader_replace && time_now == f_time);
    for (int u = NO_INVOKE_HANDLER; u < REQUIRED_CASES; ++u) {
        scenario = "post_init: each lookup the loop needs that fails fails the feature with a line";
        unresolved = u;
        logs = 0;
        CHECK(post() == 0 && logs == 1 && strstr(last_log(), "local_queue_isolate post_init FAIL") && strstr(last_log(), "keeps the base game's loop"));
    }
    for (int u = REQUIRED_CASES; u < RESOLVE_CASES; ++u) {
        scenario = "post_init: a lookup only the lines use that fails leaves the fix on, says so, and the throw line is still written";
        reset(scenario, true);
        unresolved = u;
        logs = 0;
        CHECK(post() == 1 && logs == 2 && strstr(log_at(0), "some details of its throw lines can't be read") && strstr(last_log(), "ready:"));
        CHECK(u != NO_HANDLER_NAME || !strcmp(log_at(0), "local_queue_isolate: some details of its throw lines can't be read (GetCmdHashHandlerName=0 "
                                                         "Exception.get_StackTrace=1 il2cpp_format_exception=1 class name=1 string=1); those parts "
                                                         "read ? or are left out, and the queue is isolated as usual"));
        queue(1, THROWS);
        queue(2, RUNS);
        run_frame();
        CHECK(!strcmp(ran_in(1), "1,2") && !unity_caught && lines_with("message 1 of 2 this frame (msgType 32336, channel 1) threw") == 1);
        CHECK(lines_with("its stack: ") == 1);
    }
    reset("post_init: without the string exports or the getter, the stack line reads ?", true);
    unresolved = NO_STRING;
    (void)post();
    queue(1, THROWS);
    run_frame();
    CHECK(!strcmp(last_log(), "local_queue_isolate: its stack: ?"));
    reset("post_init: without il2cpp_format_exception, the exception text reads ?", true);
    unresolved = NO_FORMAT;
    (void)post();
    queue(1, THROWS);
    run_frame();
    CHECK(lines_with("the rest of the queue runs: ?") == 1);
    unresolved = RESOLVE_ALL;
    scenario = "descriptor: flags 0, the one hook with its original, ui_api its only dependency";
    CHECK(local_queue_isolate.flags == 0 && local_queue_isolate.hook_count == 1 && !local_queue_isolate.patch_count && local_queue_isolate.post_init == post);
    CHECK(local_queue_isolate.dependency_count == 1 && !strcmp(local_queue_isolate.dependencies[0], "ui_api"));
    CHECK(hooks[0].site.rva == 0x1D57520u && hooks[0].stolen == 6 && hooks[0].detour == (void *)process_detour &&
          hooks[0].original_storage == (void *)&process_original && !hooks[0].site.mask);
    CHECK(local_queue_isolate.offset_count == WL3_COUNT(offsets));
}

/* ---- the site and the base game's calls it re-makes, against the image ---- */
static int read_image(FILE *f, uint32_t rva, unsigned char *out, size_t n) {
    unsigned char header[4096];
    uint32_t pe, count, optional, i;
    if (_fseeki64(f, 0, SEEK_SET) || fread(header, 1, sizeof(header), f) != sizeof(header)) return 0;
    pe = *(uint32_t *)(header + 0x3c);
    count = *(uint16_t *)(header + pe + 6);
    optional = *(uint16_t *)(header + pe + 20);
    for (i = 0; i < count; i++) {
        unsigned char *s = header + pe + 24 + optional + 40 * i;
        uint32_t vsize = *(uint32_t *)(s + 8), va = *(uint32_t *)(s + 12), raw = *(uint32_t *)(s + 20);
        if (rva >= va && rva + n <= va + vsize) return !_fseeki64(f, (long long)raw + (rva - va), SEEK_SET) && fread(out, 1, n, f) == n;
    }
    return 0;
}
static bool calls(FILE *f, uint32_t at, uint32_t target) {
    unsigned char b[5];
    int32_t rel;
    if (!read_image(f, at, b, sizeof(b)) || b[0] != 0xe8) return false;
    memcpy(&rel, b + 1, sizeof(rel));
    return at + 5u + (uint32_t)rel == target;
}
static void sites(const char *path) {
    FILE *f = NULL;
    unsigned char bytes[64];
    const wl3_site *s = &hooks[0].site;
    scenario = "site";
    if (!path) {
        printf("SKIP local_queue_isolate site against the image: no GameAssembly.dll given\n");
        return;
    }
    if (fopen_s(&f, path, "rb") || !f) {
        printf("FAIL local_queue_isolate: cannot open %s\n", path);
        ++failures;
        return;
    }
    CHECK(s->length <= sizeof(bytes) && read_image(f, s->rva, bytes, s->length) && !memcmp(bytes, s->expected, s->length));
    scenario = "site: the base loop calls exactly the methods the hook binds (ProcessInternalMessages' and LocalClient..ctor's calls)";
    CHECK(calls(f, 0x1D57609u, READER_REPLACE_RVA) && calls(f, 0x1D5762Au, READER_CTOR_RVA) && calls(f, 0x1D57666u, READ_INT16_RVA) &&
          calls(f, 0x1D576C8u, READ_INT16_RVA));
    CHECK(calls(f, 0x1D576F1u, INVOKE_HANDLER_RVA) && calls(f, 0x1D57718u, STACK_PUSH_RVA) && calls(f, 0x1D57723u, TIME_RVA));
    CHECK(calls(f, 0x1D57766u, LIST_CLEAR_RVA) && calls(f, 0x1D577F7u, LIST_CLEAR_RVA) && calls(f, 0x1D577CAu, LIST_ADD_RVA) && calls(f, 0x1D57891u, LIST_CTOR_RVA));
    scenario = "site: the base loop's field offsets (m_InternalMsgs at +88h, m_InternalMsgs2 +90h, m_FreeMessages +98h, s_InternalMessage +B0h, "
               "m_Connection +60h, lastMessageTime +70h)";
    {
        static const struct {
            uint32_t at;
            unsigned char b[7];
            size_t n;
        } fields[] = {{0x1D57550u, {0x4c, 0x8d, 0xa3, 0x88, 0x00, 0x00, 0x00}, 7}, {0x1D57593u, {0x48, 0x8b, 0x93, 0x90, 0x00, 0x00, 0x00}, 7},
                      {0x1D576F6u, {0x48, 0x8b, 0x8b, 0x98, 0x00, 0x00, 0x00}, 7}, {0x1D575DBu, {0x48, 0x8b, 0xbb, 0xb0, 0x00, 0x00, 0x00}, 7},
                      {0x1D576DAu, {0x48, 0x8b, 0x4b, 0x60}, 4},                   {0x1D57733u, {0xf3, 0x0f, 0x11, 0x47, 0x70}, 5}};
        for (size_t i = 0; i < WL3_COUNT(fields); ++i) CHECK(read_image(f, fields[i].at, bytes, fields[i].n) && !memcmp(bytes, fields[i].b, fields[i].n));
    }
    {
        long long size = 0;
        unsigned char *whole;
        int found = 0;
        scenario = "site: the window occurs once in the image";
        CHECK(!_fseeki64(f, 0, SEEK_END) && (size = _ftelli64(f)) > 0 && !_fseeki64(f, 0, SEEK_SET));
        whole = size > 0 ? malloc((size_t)size) : NULL;
        CHECK(whole && fread(whole, 1, (size_t)size, f) == (size_t)size);
        for (long long at = 0; whole && at + (long long)s->length <= size; ++at)
            if (whole[at] == s->expected[0] && !memcmp(whole + at, s->expected, s->length)) ++found;
        CHECK(found == 1);
        free(whole);
    }
    fclose(f);
}

int main(int argc, char **argv) {
    setvbuf(stdout, NULL, _IONBF, 0);
    rules();
    base_game();
    one_throw();
    two_throws();
    aliased_at_entry();
    queued_during_the_loop();
    empty_queue();
    short_buffer();
    lost_connection();
    rpc_lines();
    line_budget();
    post_checks();
    sites(argc > 1 ? argv[1] : NULL);
    if (failures) return 1;
    printf("PASS local_queue_isolate (%d checks): where the base game's loop loses a throwing message's batch, then replays the messages before "
           "a second thrower every frame and never runs a later one, the hook runs every other message of the batch on the connection, logs "
           "the thrower (type, an Rpc's netId, hash and handler, the exception and the managed stack the getter builds) and leaves the two lists "
           "apart; successive throws replay nothing; a pair on one list or a missing second list is repaired first, and a list that grows "
           "during the loop is read where it now keeps its items; a handler's queued message runs next frame as in the base game; an empty "
           "queue is untouched; a buffer short of its header drops only itself; a lost connection drops the rest without raising, its lines "
           "capped; each throw key gets one full report up to their total, the rest counted once a window naming the last; post_init binds "
           "each method at its RVA and keeps the fix when only a line's detail is missing; the base loop's calls and offsets match the image "
           "and the site occurs once\n",
           checks);
    return 0;
}
