/* packet_isolate: the real loop over a model of a received packet (a NetworkConnection with its handler table and shared
 * NetworkMessage, the NetworkReader over the transport's buffer, readers that throw past their buffer's end as
 * NetBuffer.ReadByte and ReadBytes do), with handlers that run, throw (an SEH exception carrying the exception object, as
 * IL2CPP's throw carries it, caught by a model of il2cpp_runtime_invoke) or change the connection under the loop. The base
 * game's HandleReader is modelled from re/out/t130_reader.c as the negative control, under a model of Unity's per-frame
 * catch; the scenarios that compare the two run both. */
#include <windows.h>
#include "../src/features/packet_isolate.c"
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>

static const char *scenario;
static int checks, failures;
#define CHECK(expr)                                                                                                       \
    do {                                                                                                                  \
        ++checks;                                                                                                         \
        if (!(expr)) {                                                                                                    \
            printf("FAIL packet_isolate %s: %s (line %d)\n", scenario, #expr, __LINE__);                                  \
            ++failures;                                                                                                   \
        }                                                                                                                 \
    } while (0)

#define MANAGED_THROW 0xE04D5448u
#define POOL 256
#define USER_TYPE 0x7E50
#define UNKNOWN_TYPE 0x7E51
#define NULL_TYPE 0x7E52
#define CHANNEL 1
#define GUEST_ID 2

typedef struct {
    void *klass, *monitor, *bounds;
    size_t length;
    unsigned char data[160];
} fbytes;
typedef struct {
    void *klass, *monitor;
    fbytes *bytes;
    uint32_t pos, pad;
} fnetbuf;
typedef struct {
    void *klass, *monitor;
    fnetbuf *buf;
} freader;
typedef struct {
    Il2CppClass *klass;
    void *monitor;
    int n;
    int16_t types[32];
    void *handlers[32];
} ftable;
typedef struct {
    unsigned char raw[0x90];
} fraw;
typedef struct {
    Il2CppClass *klass;
    unsigned id;
} fexception;
typedef struct {
    void *code, *invoker;
} fake_method;

typedef enum { RUNS, THROWS, THROWS_INDEX, SETS_LOG, DROPS_TABLE, DROPS_MESSAGE, NESTS } action;
static action script[POOL];
static fbytes arrays[POOL];
static fnetbuf netbufs[POOL];
static freader readers[POOL];
static fexception exceptions[POOL];
static int array_count, netbuf_count, reader_count;
static fraw conn, message;
static ftable table;
static char handler_tag, table_class_tag, other_table_tag, reader_class_tag, conn_class_tag, server_class_tag, behaviour_class_tag, delegate_class_tag,
    time_class_tag, exception_class_tag, null_class_tag, index_class_tag, active_field_tag, invoker_tag;
static fexception read_past_end = {(Il2CppClass *)&index_class_tag, 0};
static bool hosting, alloc_fails, stack_fails, bad_offsets;
static int unity_caught, invokes, base_unknown_lines, base_message_logs, stamps, class_inits;
static bool server_initialized;
static const char *handler_kind = "ClientRpc";
static float clock_s;
static uint64_t fake_ms;
static struct {
    unsigned id;
    int16_t type;
    void *conn;
    int32_t channel;
} ran[POOL];
static int ran_count;
static int logs;
static char log_lines[128][1600];

static uint64_t fake_now(void) { return fake_ms; }
void wl3_log(const char *fmt, ...) {
    va_list a;
    va_start(a, fmt);
    vsnprintf(log_lines[logs % 128], sizeof(log_lines[0]), fmt, a);
    va_end(a);
    ++logs;
}
static const char *last_log(void) { return logs ? log_lines[(logs - 1) % 128] : ""; }
static int lines_with(const char *text) {
    int n = 0;
    for (int i = 0; i < logs && i < 128; ++i)
        if (strstr(log_lines[i], text)) ++n;
    return n;
}
static void f_set_field(Il2CppObject *owner, void **slot, void *value) {
    (void)owner;
    *slot = value;
}

/* ---- managed throws and the model's objects ---- */
static void raise_managed(fexception *e) {
    ULONG_PTR info[1] = {(ULONG_PTR)e};
    RaiseException(MANAGED_THROW, 0, 1, info);
}
static int managed(EXCEPTION_POINTERS *p, fexception **out) {
    if (p->ExceptionRecord->ExceptionCode != MANAGED_THROW) return EXCEPTION_CONTINUE_SEARCH;
    *out = (fexception *)p->ExceptionRecord->ExceptionInformation[0];
    return EXCEPTION_EXECUTE_HANDLER;
}
static fbytes *new_array(size_t length) {
    fbytes *b = &arrays[array_count++];
    memset(b, 0, sizeof(*b));
    b->length = length;
    return b;
}
static freader *reader_over(fbytes *b) {
    freader *r = &readers[reader_count++];
    fnetbuf *n = &netbufs[netbuf_count++];
    memset(n, 0, sizeof(*n));
    n->bytes = b;
    r->klass = &reader_class_tag;
    r->buf = n;
    return r;
}
static Il2CppObject *f_object_new(Il2CppClass *klass) {
    freader *r;
    if (alloc_fails || klass != (Il2CppClass *)&reader_class_tag) return NULL;
    r = &readers[reader_count++];
    memset(r, 0, sizeof(*r));
    r->klass = &reader_class_tag;
    return (Il2CppObject *)r;
}

typedef struct {
    fbytes *buffer;
    size_t used;
} packet_model;
static void put(packet_model *p, int16_t type, const unsigned char *payload, size_t n) {
    unsigned char *at = p->buffer->data + p->used;
    at[0] = (unsigned char)n;
    at[1] = (unsigned char)(n >> 8);
    at[2] = (unsigned char)(type & 0xFF);
    at[3] = (unsigned char)((uint16_t)type >> 8);
    memcpy(at + 4, payload, n);
    p->used += 4 + n;
}
static void message_of(packet_model *p, unsigned id, action what) {
    unsigned char payload[1] = {(unsigned char)id};
    script[id] = what;
    put(p, USER_TYPE, payload, 1);
}
static packet_model new_packet(size_t buffer_length) {
    packet_model p = {new_array(buffer_length), 0};
    return p;
}

/* ---- the reader methods, the handler table, the handlers ---- */
static uint8_t read_byte(fnetbuf *n) {
    if (!n->bytes || n->pos >= n->bytes->length) raise_managed(&read_past_end);
    return n->bytes->data[n->pos++];
}
static int16_t f_read_int16(void *reader, const MethodInfo *m) {
    fnetbuf *n = ((freader *)reader)->buf;
    uint8_t lo, hi;
    (void)m;
    lo = read_byte(n);
    hi = read_byte(n);
    return (int16_t)(lo | hi << 8);
}
static void *f_read_bytes(void *reader, int32_t count, const MethodInfo *m) {
    fnetbuf *n = ((freader *)reader)->buf;
    fbytes *out;
    (void)m;
    if (count < 0 || n->pos + (uint32_t)count > n->bytes->length) raise_managed(&read_past_end);
    out = new_array((size_t)count);
    memcpy(out->data, n->bytes->data + n->pos, (size_t)count);
    n->pos += (uint32_t)count;
    return out;
}
static void f_reader_ctor(void *reader, void *bytes, const MethodInfo *m) {
    fnetbuf *n = &netbufs[netbuf_count++];
    (void)m;
    memset(n, 0, sizeof(*n));
    n->bytes = bytes;
    ((freader *)reader)->buf = n;
}
static int find_type(const ftable *t, int16_t type) {
    for (int i = 0; i < t->n; ++i)
        if (t->types[i] == type) return i;
    return -1;
}
static bool f_contains(void *t, int16_t type, const MethodInfo *m) {
    (void)m;
    return find_type(t, type) >= 0;
}
static void *f_item(void *t, int16_t type, const MethodInfo *m) {
    int i = find_type(t, type);
    (void)m;
    return i >= 0 ? ((ftable *)t)->handlers[i] : NULL;
}
static float f_time(const MethodInfo *m) {
    (void)m;
    return clock_s;
}
static void nested_packet(void);
static void model_handler(void *delegate, void *msg) {
    freader *r = F(freader *, msg, MESSAGE_READER);
    unsigned id = r->buf->bytes->length ? r->buf->bytes->data[r->buf->bytes->length - 1] : 0;
    (void)delegate;
    ran[ran_count].id = id;
    ran[ran_count].type = F(int16_t, msg, MESSAGE_TYPE);
    ran[ran_count].conn = F(void *, msg, MESSAGE_CONN);
    ran[ran_count++].channel = F(int32_t, msg, MESSAGE_CHANNEL);
    clock_s += 1.0f;
    if (!r->buf->bytes->length) raise_managed(&read_past_end);
    switch (script[id]) {
    case RUNS: break;
    case THROWS:
    case THROWS_INDEX:
        exceptions[id].id = id;
        exceptions[id].klass = script[id] == THROWS_INDEX ? (Il2CppClass *)&index_class_tag : (Il2CppClass *)&null_class_tag;
        raise_managed(&exceptions[id]);
        break;
    case SETS_LOG: F(bool, &conn, CONN_LOG_MESSAGES) = true; break;
    case DROPS_TABLE: F(void *, &conn, CONN_HANDLERS) = NULL; break;
    case DROPS_MESSAGE: F(void *, &conn, CONN_NETMSG) = NULL; break;
    case NESTS: nested_packet(); break;
    }
}
static fake_method read_int16_method = {(void *)f_read_int16}, read_bytes_method = {(void *)f_read_bytes}, reader_ctor_method = {(void *)f_reader_ctor},
                   contains_method = {(void *)f_contains}, item_method = {(void *)f_item}, time_method = {(void *)f_time},
                   delegate_invoke_method = {NULL, &invoker_tag}, bare_delegate_invoke_method, handler_name_method, stack_trace_method;
static Il2CppObject *fake_invoke(const MethodInfo *m, void *o, void **args, Il2CppObject **exc) {
    fexception *caught = NULL;
    *exc = NULL;
    if (m != (const MethodInfo *)&delegate_invoke_method) return NULL;
    ++invokes;
    __try {
        model_handler(o, args[0]);
    } __except (managed(GetExceptionInformation(), &caught)) {
        *exc = (Il2CppObject *)caught;
    }
    return NULL;
}

/* ---- the base game's loop, modelled from NetworkConnection.HandleReader (re/out/t130_reader.c), and Unity's catch ---- */
static int16_t base_type_logged;
static void base_reader(void *self, void *reader, int received, int channel, const MethodInfo *m) {
    (void)m;
    while ((int64_t)((freader *)reader)->buf->pos < (int64_t)received) {
        uint16_t size = (uint16_t)f_read_int16(reader, NULL);
        int16_t type = f_read_int16(reader, NULL);
        void *bytes = f_read_bytes(reader, size, NULL), *msg_reader, *handler, *msg;
        msg_reader = f_object_new((Il2CppClass *)&reader_class_tag);
        f_reader_ctor(msg_reader, bytes, NULL);
        if (F(bool, self, CONN_LOG_MESSAGES)) ++base_message_logs;
        if (!F(void *, self, CONN_HANDLERS)) raise_managed(&exceptions[0]);
        handler = f_contains(F(void *, self, CONN_HANDLERS), type, NULL) ? f_item(F(void *, self, CONN_HANDLERS), type, NULL) : NULL;
        if (!handler) {
            ++base_unknown_lines;
            base_type_logged = type;
            return;
        }
        if (!(msg = F(void *, self, CONN_NETMSG))) raise_managed(&exceptions[0]);
        F(int16_t, msg, MESSAGE_TYPE) = type;
        F(void *, msg, MESSAGE_READER) = msg_reader;
        F(void *, msg, MESSAGE_CONN) = self;
        F(int32_t, msg, MESSAGE_CHANNEL) = channel;
        ++invokes;
        model_handler(handler, msg);
        F(float, self, CONN_LAST_TIME) = clock_s;
        ++stamps;
    }
}
typedef enum { BASE_LOOP, ISOLATED } loop_kind;
static void read_packet(loop_kind k, freader *r, int received) {
    fexception *caught = NULL;
    __try {
        if (k == BASE_LOOP)
            base_reader(&conn, r, received, CHANNEL, NULL);
        else
            wl3_packet_isolate_read(&conn, r, received, CHANNEL, NULL, base_reader, 1, WL3_PI_COUNT_IN_READER);
    } __except (managed(GetExceptionInformation(), &caught)) {
        ++unity_caught;
    }
}
static void nested_packet(void) {
    packet_model p = new_packet(16);
    message_of(&p, 90, RUNS);
    message_of(&p, 91, RUNS);
    wl3_packet_isolate_read(&conn, reader_over(p.buffer), (int)p.used, CHANNEL, NULL, base_reader, 1, WL3_PI_COUNT_IN_READER);
}

/* ---- the bind's lookups ---- */
static enum {
    RESOLVE_ALL,
    NO_READER,
    NO_ACTIVE_FIELD,
    NO_READ_INT16,
    NO_READ_BYTES,
    NO_READER_CTOR,
    NO_CONTAINS,
    NO_ITEM,
    NO_DELEGATE_INVOKE,
    NO_INVOKER,
    NO_TIME,
    NO_RUNTIME_INVOKE,
    NO_OBJECT_NEW,
    NO_SET_FIELD,
    NO_STATIC_GET,
    NO_CLASS_INIT,
    NO_FIELD_TYPES,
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
        if (!strcmp(name, "NetworkReader")) return unresolved == NO_READER ? NULL : (Il2CppClass *)&reader_class_tag;
        if (!strcmp(name, "NetworkConnection")) return (Il2CppClass *)&conn_class_tag;
        if (!strcmp(name, "NetworkServer")) return (Il2CppClass *)&server_class_tag;
        if (!strcmp(name, "NetworkBehaviour")) return (Il2CppClass *)&behaviour_class_tag;
        if (!strcmp(name, "NetworkMessageDelegate")) return (Il2CppClass *)&delegate_class_tag;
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
    } rows[] = {
        {&reader_class_tag, "ReadInt16", 0x1F6B730u, &read_int16_method, NO_READ_INT16},
        {&reader_class_tag, "ReadBytes", 0x1F6B0B0u, &read_bytes_method, NO_READ_BYTES},
        {&reader_class_tag, ".ctor", 0x1F6CA90u, &reader_ctor_method, NO_READER_CTOR},
        {&table_class_tag, "ContainsKey", 0x225A0D0u, &contains_method, NO_CONTAINS},
        {&table_class_tag, "get_Item", 0x2820D60u, &item_method, NO_ITEM},
        {&delegate_class_tag, "Invoke", 0x9903F0u, &delegate_invoke_method, NO_DELEGATE_INVOKE},
        {&time_class_tag, "get_time", 0x299A640u, &time_method, NO_TIME},
        {&behaviour_class_tag, "GetCmdHashHandlerName", 0x1D5D070u, &handler_name_method, NO_HANDLER_NAME},
        {&exception_class_tag, "get_StackTrace", 0x1A09DF0u, &stack_trace_method, NO_STACK_TRACE},
    };
    for (size_t i = 0; i < WL3_COUNT(rows); ++i)
        if (c == (Il2CppClass *)rows[i].klass && !strcmp(name, rows[i].name) && rva == rows[i].rva) {
            if (rows[i].m == &delegate_invoke_method && unresolved == NO_INVOKER) return (const MethodInfo *)&bare_delegate_invoke_method;
            return (int)unresolved == rows[i].missing ? NULL : (const MethodInfo *)rows[i].m;
        }
    return NULL;
}
void *wl3_method_pointer(const MethodInfo *m) { return m ? ((const fake_method *)m)->code : NULL; }
FieldInfo *wl3_static_field(Il2CppClass *c, const char *name) {
    return c == (Il2CppClass *)&server_class_tag && !strcmp(name, "s_Active") && unresolved != NO_ACTIVE_FIELD ? (FieldInfo *)&active_field_tag : NULL;
}
static void f_static_get(FieldInfo *f, void *out) { *(unsigned char *)out = f == (FieldInfo *)&active_field_tag && server_initialized && hosting; }
static void f_class_init(Il2CppClass *c) {
    if (c != (Il2CppClass *)&server_class_tag) return;
    ++class_inits;
    server_initialized = true;
}
int wl3_check_offsets(const wl3_offset_check *c, size_t n) {
    (void)c;
    (void)n;
    return !bad_offsets;
}
static FieldInfo *fake_field(Il2CppClass *owner, const char *name) {
    return owner == (Il2CppClass *)&conn_class_tag && !strcmp(name, "m_MessageHandlersDict") && unresolved != NO_FIELD_TYPES ? (FieldInfo *)&table_class_tag
                                                                                                                              : NULL;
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
static const char *f_class_name(Il2CppClass *c) {
    return c == (Il2CppClass *)&index_class_tag ? "IndexOutOfRangeException" : c == (Il2CppClass *)&null_class_tag ? "NullReferenceException" : "?";
}
static const char *f_class_namespace(Il2CppClass *c) {
    (void)c;
    return "System";
}
static Il2CppClass *f_class_of(Il2CppObject *o) { return ((fexception *)o)->klass; }
static void fake_format_exception(Il2CppObject *e, char *out, int n) {
    const fexception *x = (const fexception *)e;
    snprintf(out, (size_t)n, "System.%s: model throw %u", f_class_name(x->klass), x->id);
}
FARPROC wl3_il2cpp_export(const char *name) {
    if (!strcmp(name, "il2cpp_runtime_invoke")) return unresolved == NO_RUNTIME_INVOKE ? NULL : (FARPROC)fake_invoke;
    if (!strcmp(name, "il2cpp_object_new")) return unresolved == NO_OBJECT_NEW ? NULL : (FARPROC)f_object_new;
    if (!strcmp(name, "il2cpp_gc_wbarrier_set_field")) return unresolved == NO_SET_FIELD ? NULL : (FARPROC)f_set_field;
    if (!strcmp(name, "il2cpp_field_static_get_value")) return unresolved == NO_STATIC_GET ? NULL : (FARPROC)f_static_get;
    if (!strcmp(name, "il2cpp_runtime_class_init")) return unresolved == NO_CLASS_INIT ? NULL : (FARPROC)f_class_init;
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
static void wide(fstring *s, const char *text) {
    s->n = strlen(text);
    for (size_t i = 0; i < s->n; ++i) s->chars[i] = (unsigned char)text[i];
}
int wl3_ui_invoke_quiet(const MethodInfo *m, void *o, void **args, void **out) {
    if (m == (const MethodInfo *)&handler_name_method) {
        snprintf(handler_name.text, sizeof(handler_name.text), "%s:InvokeModel%d", handler_kind, *(int32_t *)args[0]);
        *out = &handler_name;
        return 1;
    }
    if (m == (const MethodInfo *)&stack_trace_method && !stack_fails) {
        char text[256];
        snprintf(text, sizeof(text), "  at Model.Handler%u () [0x00000] in <00>:0 \r\n  at Model.Loop () [0x00000] in <00>:0 ", ((fexception *)o)->id);
        wide(&trace, text);
        *out = &trace;
        return 1;
    }
    return 0;
}
void wl3_ui_utf8(void *s, char *out, size_t n) { snprintf(out, n, "%s", s ? ((fstring *)s)->text : ""); }

/* ---- setup and queries ---- */
static void handle(int16_t type, void *handler) {
    table.types[table.n] = type;
    table.handlers[table.n++] = handler;
}
static void reset(const char *name, bool host, wl3_pi_policy sides) {
    scenario = name;
    memset(script, 0, sizeof(script));
    memset(&conn, 0, sizeof(conn));
    memset(&message, 0, sizeof(message));
    memset(&table, 0, sizeof(table));
    array_count = netbuf_count = reader_count = 0;
    unity_caught = invokes = base_unknown_lines = base_message_logs = stamps = ran_count = class_inits = 0;
    server_initialized = false;
    handler_kind = "ClientRpc";
    base_type_logged = 0;
    clock_s = 10.0f;
    fake_ms = 1000000;
    hosting = host;
    alloc_fails = stack_fails = bad_offsets = false;
    unresolved = RESOLVE_ALL;
    memset(&reports.budget, 0, sizeof(reports.budget));
    reports.lost_lines = 0;
    memset(unisolated_noted, 0, sizeof(unisolated_noted));
    CHECK(wl3_packet_isolate_bind() == 1);
    policy = sides;
    wl3_ht_now_ms = fake_now;
    logs = 0;
    table.klass = (Il2CppClass *)&table_class_tag;
    handle(USER_TYPE, &handler_tag);
    handle(WL3_HT_MSG_RPC, &handler_tag);
    handle(NULL_TYPE, NULL);
    F(void *, &conn, CONN_HANDLERS) = &table;
    F(void *, &conn, CONN_NETMSG) = &message;
    F(int32_t, &conn, CONN_ID) = host ? GUEST_ID : 0;
}
static const wl3_pi_policy BOTH = {true, true};
static const char *ran_ids(void) {
    static char text[256];
    size_t used = 0;
    text[0] = 0;
    for (int i = 0; i < ran_count; ++i) used += (size_t)snprintf(text + used, sizeof(text) - used, "%s%u", used ? "," : "", ran[i].id);
    return text;
}
static void throw_mid_packet(loop_kind k) {
    packet_model p = new_packet(64);
    message_of(&p, 1, RUNS);
    message_of(&p, 2, THROWS);
    message_of(&p, 3, RUNS);
    read_packet(k, reader_over(p.buffer), (int)p.used);
}
static bool isolated_outcome(const char *batch) {
    char line[256];
    snprintf(line, sizeof(line), "packet_isolate: message 2 of 3 %s (msgType 32336, channel 1) threw; it is dropped and the rest of the packet runs: "
                                 "System.NullReferenceException: model throw 2",
             batch);
    return !strcmp(ran_ids(), "1,2,3") && !unity_caught && lines_with(line) == 1 && lines_with("packet_isolate: its stack: at Model.Handler2 ()") == 1;
}
static bool base_outcome(void) { return !strcmp(ran_ids(), "1,2") && unity_caught == 1 && !lines_with("threw;"); }

/* ---- scenarios ---- */
static void base_game(void) {
    reset("the base loop (negative control): a throw loses the rest of the packet and leaves the loop", false, BOTH);
    throw_mid_packet(BASE_LOOP);
    CHECK(base_outcome() && stamps == 1);
}
static void one_throw_each_side(void) {
    reset("a guest reading the host's packet: the thrower is logged and dropped, the rest runs in order", false, BOTH);
    throw_mid_packet(ISOLATED);
    CHECK(isolated_outcome("in a packet from the host"));
    CHECK(ran[0].type == USER_TYPE && ran[2].conn == &conn && ran[2].channel == CHANNEL && F(void *, &message, MESSAGE_CONN) == &conn);
    CHECK(F(float, &conn, CONN_LAST_TIME) == clock_s && invokes == 3);
    CHECK(readers[0].buf->pos == 3 * 5 && logs == 2 && class_inits == 1);
    reset("a thrower still stamps lastMessageTime, as each message the loop reads does", false, BOTH);
    {
        packet_model p = new_packet(32);
        message_of(&p, 1, RUNS);
        message_of(&p, 2, THROWS);
        read_packet(ISOLATED, reader_over(p.buffer), (int)p.used);
    }
    CHECK(!strcmp(ran_ids(), "1,2") && !unity_caught && clock_s == 12.0f && F(float, &conn, CONN_LAST_TIME) == clock_s);
    reset("the host reading a guest's packet: the same, the line naming the guest's connection", true, BOTH);
    throw_mid_packet(ISOLATED);
    CHECK(isolated_outcome("in a packet from guest connection 2"));
}
static void each_setting(void) {
    static const struct {
        const char *name;
        wl3_pi_policy sides;
        bool guest_isolated, host_isolated;
    } rows[] = {{"sides: both (the owner's ruling, WL3_PI_POLICY)", WL3_PI_POLICY, true, true},
                {"sides: a guest's reading only", {true, false}, true, false},
                {"sides: the host's reading only", {false, true}, false, true},
                {"sides: neither", {false, false}, false, false}};
    for (size_t i = 0; i < WL3_COUNT(rows); ++i) {
        reset(rows[i].name, false, rows[i].sides);
        throw_mid_packet(ISOLATED);
        CHECK(rows[i].guest_isolated ? isolated_outcome("in a packet from the host") : base_outcome());
        reset(rows[i].name, true, rows[i].sides);
        throw_mid_packet(ISOLATED);
        CHECK(rows[i].host_isolated ? isolated_outcome("in a packet from guest connection 2") : base_outcome());
    }
    scenario = "sides: the owner's ruling is both";
    {
        wl3_pi_policy ruling = WL3_PI_POLICY;
        CHECK(ruling.from_host && ruling.from_guests);
    }
}
static void throws_in_a_row(void) {
    reset("two throwers and a last one: every other message runs, each kind reported once", false, BOTH);
    {
        packet_model p = new_packet(64);
        message_of(&p, 1, THROWS);
        message_of(&p, 2, THROWS_INDEX);
        message_of(&p, 3, THROWS);
        message_of(&p, 4, RUNS);
        read_packet(ISOLATED, reader_over(p.buffer), (int)p.used);
    }
    CHECK(!strcmp(ran_ids(), "1,2,3,4") && !unity_caught && lines_with("threw;") == 2 && lines_with("message 1 of 4") == 1 &&
          lines_with("message 2 of 4") == 1 && lines_with("IndexOutOfRangeException") == 1);
    reset("the next packet runs as usual after a throw", false, BOTH);
    throw_mid_packet(ISOLATED);
    ran_count = 0;
    {
        packet_model p = new_packet(32);
        message_of(&p, 5, RUNS);
        message_of(&p, 6, RUNS);
        read_packet(ISOLATED, reader_over(p.buffer), (int)p.used);
    }
    CHECK(!strcmp(ran_ids(), "5,6") && !unity_caught);
}
static void base_game_steps(void) {
    loop_kind k;
    for (k = BASE_LOOP; k <= ISOLATED; ++k) {
        reset(k == BASE_LOOP ? "a type with no handler (base): logged, the rest of the packet dropped"
                             : "a type with no handler: the base loop gets it and drops the rest, as the base game does",
              false, BOTH);
        {
            packet_model p = new_packet(64);
            unsigned char payload[1] = {9};
            message_of(&p, 1, RUNS);
            put(&p, UNKNOWN_TYPE, payload, 1);
            message_of(&p, 3, RUNS);
            read_packet(k, reader_over(p.buffer), (int)p.used);
        }
        CHECK(!strcmp(ran_ids(), "1") && base_unknown_lines == 1 && base_type_logged == UNKNOWN_TYPE && !unity_caught);
        reset(k == BASE_LOOP ? "a null handler (base): as an unknown type" : "a null handler in the table: the base loop's unknown-type stop", false, BOTH);
        {
            packet_model p = new_packet(64);
            unsigned char payload[1] = {9};
            put(&p, NULL_TYPE, payload, 1);
            message_of(&p, 3, RUNS);
            read_packet(k, reader_over(p.buffer), (int)p.used);
        }
        CHECK(!ran_count && base_unknown_lines == 1 && base_type_logged == NULL_TYPE && !unity_caught);
        reset(k == BASE_LOOP ? "logNetworkMessages set (base)"
                             : "logNetworkMessages set: the base loop logs and runs the packet itself, with a line the first time a session",
              false, BOTH);
        F(bool, &conn, CONN_LOG_MESSAGES) = true;
        throw_mid_packet(k);
        CHECK(base_outcome() && base_message_logs == 2);
        CHECK(k == BASE_LOOP || (logs == 1 && lines_with("packet_isolate: message 1 of 3 in a packet from the host goes to the base game's loop with the "
                                                          "2 after it, unisolated, as its connection's logNetworkMessages is set") == 1));
        ran_count = unity_caught = 0;
        throw_mid_packet(k);
        CHECK(base_outcome() && base_message_logs == 4 && logs == (k == BASE_LOOP ? 0 : 1));
        reset(k == BASE_LOOP ? "a handler sets logNetworkMessages (base)" : "a handler sets logNetworkMessages: the base loop takes the next message on",
              false, BOTH);
        {
            packet_model p = new_packet(64);
            message_of(&p, 1, SETS_LOG);
            message_of(&p, 2, RUNS);
            message_of(&p, 3, RUNS);
            read_packet(k, reader_over(p.buffer), (int)p.used);
        }
        CHECK(!strcmp(ran_ids(), "1,2,3") && base_message_logs == 2 && !unity_caught);
        CHECK(k == BASE_LOOP || lines_with("message 2 of 3 in a packet from the host goes to the base game's loop with the 1 after it, unisolated") == 1);
        reset(k == BASE_LOOP ? "a message past receivedSize but inside the buffer (base): read and run"
                             : "a message past receivedSize but inside the buffer: read and run, as the base game does",
              false, BOTH);
        {
            packet_model p = new_packet(32);
            message_of(&p, 1, RUNS);
            message_of(&p, 2, RUNS);
            message_of(&p, 3, RUNS);
            read_packet(k, reader_over(p.buffer), 6);
        }
        CHECK(!strcmp(ran_ids(), "1,2") && !unity_caught && readers[0].buf->pos == 10);
        reset(k == BASE_LOOP ? "a reader already at receivedSize (base): nothing" : "a reader already at receivedSize: nothing runs", false, BOTH);
        {
            packet_model p = new_packet(32);
            freader *r;
            message_of(&p, 1, RUNS);
            r = reader_over(p.buffer);
            r->buf->pos = 5;
            read_packet(k, r, 5);
            read_packet(k, r, -1);
        }
        CHECK(!ran_count && !unity_caught && !logs);
    }
}
static void where_the_base_game_raises(void) {
    loop_kind k;
    for (k = BASE_LOOP; k <= ISOLATED; ++k) {
        bool iso = k == ISOLATED;
        reset(iso ? "a message past the buffer's end: earlier ones run, it is dropped with a line instead of the reader's raise"
                  : "a message past the buffer's end (base): earlier ones run, then the reader raises",
              false, BOTH);
        {
            packet_model p = new_packet(13);
            unsigned char payload[6] = {2, 0, 0, 0, 0, 0};
            message_of(&p, 1, RUNS);
            put(&p, USER_TYPE, payload, 6);
            read_packet(k, reader_over(p.buffer), (int)p.used);
        }
        CHECK(!strcmp(ran_ids(), "1") && unity_caught == (iso ? 0 : 1));
        CHECK(!iso || lines_with("packet_isolate: message 2 of 2 in a packet from the host runs past the end of its reader's buffer (8 bytes left there, and "
                                 "its header gives 6 bytes after it); it is dropped, and nothing can be read after it") == 1);
        reset(iso ? "a header cut by the buffer's end: dropped with a line" : "a header cut by the buffer's end (base): the reader raises", true, BOTH);
        {
            packet_model p = new_packet(7);
            message_of(&p, 1, RUNS);
            p.buffer->data[5] = 3;
            read_packet(k, reader_over(p.buffer), 7);
        }
        CHECK(!strcmp(ran_ids(), "1") && unity_caught == (iso ? 0 : 1));
        CHECK(!iso || lines_with("message 2 of 2 in a packet from guest connection 2 runs past the end of its reader's buffer (2 bytes left there, short of "
                                 "its 4-byte header)") == 1);
        reset(iso ? "a handler drops the handler table: the rest is dropped with a line" : "a handler drops the handler table (base): it raises", false,
              BOTH);
        {
            packet_model p = new_packet(64);
            message_of(&p, 1, DROPS_TABLE);
            message_of(&p, 2, RUNS);
            message_of(&p, 3, RUNS);
            read_packet(k, reader_over(p.buffer), (int)p.used);
        }
        CHECK(!strcmp(ran_ids(), "1") && unity_caught == (iso ? 0 : 1));
        CHECK(!iso || lines_with("packet_isolate: message 2 of 3 in a packet from the host is dropped with the 1 after it, as the connection has no handler "
                                 "table (the base game raises a NullReferenceException there)") == 1);
        reset(iso ? "a handler drops the NetworkMessage: the rest is dropped with a line" : "a handler drops the NetworkMessage (base): it raises", false,
              BOTH);
        {
            packet_model p = new_packet(64);
            message_of(&p, 1, DROPS_MESSAGE);
            message_of(&p, 2, RUNS);
            read_packet(k, reader_over(p.buffer), (int)p.used);
        }
        CHECK(!strcmp(ran_ids(), "1") && unity_caught == (iso ? 0 : 1));
        CHECK(!iso || lines_with("as the connection has no NetworkMessage") == 1);
    }
    reset("a reader with no buffer: one line, nothing runs", false, BOTH);
    {
        freader r = {&reader_class_tag, NULL, NULL};
        read_packet(ISOLATED, &r, 4);
    }
    CHECK(!ran_count && !unity_caught && lines_with("packet_isolate: the reader at message 1 of 1 in a packet from the host has no buffer, so nothing more "
                                                     "is read from it") == 1);
    reset("no NetworkReader can be made: the rest is dropped with a line", false, BOTH);
    alloc_fails = true;
    throw_mid_packet(ISOLATED);
    CHECK(!ran_count && !unity_caught && lines_with("message 1 of 3 in a packet from the host is dropped with the 2 after it, as no NetworkReader") == 1);
    reset("a handler table of another class: the base loop gets the packet, with a line the first time a session", false, BOTH);
    table.klass = (Il2CppClass *)&other_table_tag;
    throw_mid_packet(ISOLATED);
    CHECK(base_outcome() && logs == 1 &&
          lines_with("packet_isolate: message 1 of 3 in a packet from the host goes to the base game's loop with the 2 after it, unisolated, as its "
                     "connection's handler table is of another class") == 1);
    ran_count = unity_caught = 0;
    throw_mid_packet(ISOLATED);
    CHECK(base_outcome() && logs == 1);
    reset("each cause of a hand-over has its own line", false, BOTH);
    table.klass = (Il2CppClass *)&other_table_tag;
    throw_mid_packet(ISOLATED);
    F(bool, &conn, CONN_LOG_MESSAGES) = true;
    throw_mid_packet(ISOLATED);
    CHECK(logs == 2 && lines_with("unisolated, as its connection's handler table") == 1 && lines_with("unisolated, as its connection's logNetworkMessages") == 1);
    reset("the lines for the base game's raises are capped", false, BOTH);
    for (unsigned i = 0; i < WL3_HT_LOST_LINES + 4; ++i) {
        packet_model p = new_packet(64);
        message_of(&p, 1, DROPS_TABLE);
        message_of(&p, 2, RUNS);
        read_packet(ISOLATED, reader_over(p.buffer), (int)p.used);
        F(void *, &conn, CONN_HANDLERS) = &table;
    }
    CHECK(lines_with("as the connection has no handler table") == (int)WL3_HT_LOST_LINES && lines_with("; later lines like this are dropped") == 1);
}
static size_t call_payload(int32_t hash, uint32_t net, unsigned id, unsigned char *out) {
    size_t n = wl3_ht_pack_u32((uint32_t)hash, out);
    n += wl3_ht_pack_u32(net, out + n);
    out[n++] = (unsigned char)id;
    script[id] = THROWS;
    return n;
}
static void call_lines(void) {
    unsigned char payload[12];
    size_t n;
    reset("an Rpc's netId, hash and handler name in its line", false, BOTH);
    n = wl3_ht_pack_u32((uint32_t)-77, payload);
    n += wl3_ht_pack_u32(1843, payload + n);
    payload[n++] = 7;
    script[7] = THROWS;
    {
        packet_model p = new_packet(64);
        message_of(&p, 1, RUNS);
        put(&p, WL3_HT_MSG_RPC, payload, n);
        message_of(&p, 3, RUNS);
        read_packet(ISOLATED, reader_over(p.buffer), (int)p.used);
    }
    CHECK(!strcmp(ran_ids(), "1,7,3") && !unity_caught);
    CHECK(lines_with("packet_isolate: message 2 of 3 in a packet from the host (msgType 2 Rpc, netId 1843, hash -77 ClientRpc:InvokeModel-77, "
                     "channel 1) threw; it is dropped and the rest of the packet runs: System.NullReferenceException: model throw 7") == 1);
    reset("a guest's Commands on the host: each line names its netId, hash and handler, and two Commands of one exception class are two kinds", true,
          BOTH);
    handler_kind = "Command";
    handle(WL3_HT_MSG_COMMAND, &handler_tag);
    {
        packet_model p = new_packet(64);
        n = call_payload(-78, 1843, 8, payload);
        put(&p, WL3_HT_MSG_COMMAND, payload, n);
        n = call_payload(-79, 1844, 9, payload);
        put(&p, WL3_HT_MSG_COMMAND, payload, n);
        message_of(&p, 3, RUNS);
        read_packet(ISOLATED, reader_over(p.buffer), (int)p.used);
    }
    CHECK(!strcmp(ran_ids(), "8,9,3") && !unity_caught && lines_with("threw;") == 2);
    CHECK(lines_with("packet_isolate: message 1 of 3 in a packet from guest connection 2 (msgType 5 Command, netId 1843, hash -78 Command:InvokeModel-78, "
                     "channel 1) threw; it is dropped and the rest of the packet runs: System.NullReferenceException: model throw 8") == 1);
    CHECK(lines_with("message 2 of 3 in a packet from guest connection 2 (msgType 5 Command, netId 1844, hash -79 Command:InvokeModel-79, channel 1) "
                     "threw") == 1);
}
static void line_budget(void) {
    enum { COUNTED = 3 };
    char count_line[320];
    reset("each kind of throw gets one full report up to the total; the rest are counted on a line at most once a window", true, BOTH);
    for (unsigned i = 1; i <= WL3_HT_FULL_REPORTS + COUNTED; ++i) {
        packet_model p = new_packet(16);
        unsigned char payload[1] = {(unsigned char)i};
        script[i] = THROWS;
        handle((int16_t)(USER_TYPE + 0x10 + i), &handler_tag);
        put(&p, (int16_t)(USER_TYPE + 0x10 + i), payload, 1);
        read_packet(ISOLATED, reader_over(p.buffer), (int)p.used);
    }
    CHECK(!unity_caught && lines_with("threw;") == (int)WL3_HT_FULL_REPORTS && lines_with("; later throws are counted, not written") == 1);
    fake_ms += WL3_HT_SUMMARY_MS;
    {
        packet_model p = new_packet(16);
        message_of(&p, 1, RUNS);
        read_packet(ISOLATED, reader_over(p.buffer), (int)p.used);
    }
    snprintf(count_line, sizeof(count_line),
             "packet_isolate: %d more handler throws in packets this PC received since the last count line, each dropped like the ones above (%u in "
             "all); the last: msgType %d, System.NullReferenceException",
             COUNTED, WL3_HT_FULL_REPORTS + COUNTED, USER_TYPE + 0x10 + (int)WL3_HT_FULL_REPORTS + COUNTED);
    CHECK(lines_with(count_line) == 1);
}
/* packet_throw's packets (test_packet_isolate_debugcmd pins their bytes); each handler's first read throws at an empty
 * payload, as OnRPCMessage, OnUpdateVarsMessage, OnCommandMessage and HandleTransform do. */
static void assist_packet(loop_kind k, bool host, const unsigned char *bytes, int16_t first, int16_t second) {
    packet_model p;
    reset(host ? "packet_throw's packet to the host" : "packet_throw's packet to a guest", host, BOTH);
    p = new_packet(16);
    handle(first, &handler_tag);
    handle(second, &handler_tag);
    memcpy(p.buffer->data, bytes, 8);
    read_packet(k, reader_over(p.buffer), 8);
}
static void assist_packets(void) {
    static const unsigned char to_guest[] = {0, 0, 2, 0, 0, 0, 8, 0}, to_host[] = {0, 0, 5, 0, 0, 0, 6, 0};
    assist_packet(BASE_LOOP, false, to_guest, WL3_HT_MSG_RPC, 8);
    CHECK(ran_count == 1 && unity_caught == 1);
    assist_packet(ISOLATED, false, to_guest, WL3_HT_MSG_RPC, 8);
    CHECK(ran_count == 2 && !unity_caught);
    CHECK(lines_with("packet_isolate: message 1 of 2 in a packet from the host (msgType 2 Rpc, channel 1) threw; it is dropped and the rest of the packet "
                     "runs: System.IndexOutOfRangeException: model throw 0") == 1);
    CHECK(lines_with("packet_isolate: message 2 of 2 in a packet from the host (msgType 8 UpdateVars, channel 1) threw") == 1);
    assist_packet(BASE_LOOP, true, to_host, 5, 6);
    CHECK(ran_count == 1 && unity_caught == 1);
    assist_packet(ISOLATED, true, to_host, 5, 6);
    CHECK(ran_count == 2 && !unity_caught);
    CHECK(lines_with("packet_isolate: message 1 of 2 in a packet from guest connection 2 (msgType 5 Command, channel 1) threw") == 1);
    CHECK(lines_with("packet_isolate: message 2 of 2 in a packet from guest connection 2 (msgType 6 LocalPlayerTransform, channel 1) threw") == 1);
}
static void forwarded_frame(void) {
    reset("a frame forwarded on its own numbers its line by its place in the packet", false, BOTH);
    {
        packet_model p = new_packet(8);
        message_of(&p, 4, THROWS);
        wl3_packet_isolate_read(&conn, reader_over(p.buffer), (int)p.used, 0, NULL, base_reader, 3, 5);
    }
    CHECK(lines_with("message 3 of 5 in a packet from the host (msgType 32336, channel 0) threw") == 1);
}
static void nested(void) {
    reset("a handler that reads another packet: both run in order", false, BOTH);
    {
        packet_model p = new_packet(64);
        message_of(&p, 1, RUNS);
        message_of(&p, 2, NESTS);
        message_of(&p, 3, RUNS);
        read_packet(ISOLATED, reader_over(p.buffer), (int)p.used);
    }
    CHECK(!strcmp(ran_ids(), "1,2,90,91,3") && !unity_caught);
}
static void unbound(void) {
    reset("unbound: the base loop", false, BOTH);
    bound = false;
    throw_mid_packet(ISOLATED);
    CHECK(base_outcome());
}

static void rules(void) {
    scenario = "rules: the sides condition";
    {
        wl3_pi_policy p = {true, false};
        CHECK(wl3_pi_isolates(&p, WL3_PI_FROM_HOST) && !wl3_pi_isolates(&p, WL3_PI_FROM_GUEST));
        p.from_host = false;
        p.from_guests = true;
        CHECK(!wl3_pi_isolates(&p, WL3_PI_FROM_HOST) && wl3_pi_isolates(&p, WL3_PI_FROM_GUEST));
    }
    scenario = "rules: one step of the loop";
    {
        static const unsigned char frames[] = {2, 0, 0x50, 0x7E, 1, 2, 0, 0, 3, 0};
        wl3_pi_step s = wl3_pi_next(frames, sizeof(frames), 10);
        CHECK(s.kind == WL3_PI_MESSAGE && s.size == 2 && s.type == 0x7E50);
        CHECK(wl3_pi_next(frames, sizeof(frames), 0).kind == WL3_PI_DONE && wl3_pi_next(frames, sizeof(frames), -5).kind == WL3_PI_DONE);
        s = wl3_pi_next(frames, 5, 10);
        CHECK(s.kind == WL3_PI_PAYLOAD_PAST_BUFFER && s.size == 2 && wl3_pi_next(frames, 6, 1).kind == WL3_PI_MESSAGE);
        CHECK(wl3_pi_next(frames, 3, 10).kind == WL3_PI_SHORT_HEADER && wl3_pi_next(NULL, 0, 10).kind == WL3_PI_SHORT_HEADER);
        s = wl3_pi_next(frames + 6, 4, 4);
        CHECK(s.kind == WL3_PI_MESSAGE && s.size == 0 && s.type == 3);
        CHECK(wl3_pi_next(frames + 6, 3, 4).kind == WL3_PI_SHORT_HEADER);
        {
            static const unsigned char empty[] = {0, 0, 2, 0};
            CHECK(wl3_pi_next(empty, 4, 4).kind == WL3_PI_MESSAGE && wl3_pi_next(empty, 4, 4).type == 2);
        }
    }
    scenario = "rules: the count of messages the loop starts";
    {
        static const unsigned char frames[] = {2, 0, 0x50, 0x7E, 1, 2, 0, 0, 3, 0, 9, 9, 9, 9};
        CHECK(wl3_pi_count(frames, 6, 6) == 1 && wl3_pi_count(frames, 10, 10) == 2 && wl3_pi_count(frames, 10, 6) == 1 && wl3_pi_count(frames, 10, 7) == 2);
        CHECK(wl3_pi_count(frames, 14, 14) == 3 && wl3_pi_count(frames, 14, 0) == 0 && wl3_pi_count(NULL, 0, 3) == 1 && wl3_pi_count(frames, 8, 8) == 2);
    }
    scenario = "rules: a message's index in its packet is the count of messages that start before it";
    {
        static const unsigned char frames[] = {2, 0, 0x50, 0x7E, 1, 2, 0, 0, 3, 0, 9, 9, 9, 9};
        CHECK(wl3_pi_index_at(frames, 14, 0) == 0 && wl3_pi_index_at(frames, 14, 6) == 1 && wl3_pi_index_at(frames, 14, 10) == 2);
        CHECK(wl3_pi_index_at(frames, 14, 7) == 2 && wl3_pi_index_at(frames, 14, 14) == 3 && wl3_pi_index_at(frames, 14, 99) == 3);
    }
}

static void bind_checks(void) {
    scenario = "bind: every method resolves at its RVA and the layouts hold";
    unresolved = RESOLVE_ALL;
    logs = 0;
    CHECK(wl3_packet_isolate_bind() == 1 && logs == 1 && strstr(last_log(), "packet_isolate ready:") && strstr(last_log(), "the host's packets: on") &&
          strstr(last_log(), "each guest's: on") && wl3_packet_isolate_bound());
    CHECK(read_int16 == f_read_int16 && read_bytes == f_read_bytes && reader_ctor == f_reader_ctor && contains == f_contains && item == f_item &&
          time_now == f_time && invoke == fake_invoke && table_class == (Il2CppClass *)&table_class_tag);
    CHECK(object_new == f_object_new && set_field == f_set_field && static_get == f_static_get && class_init == f_class_init);
    reset("bind: NetworkServer's class init runs before each packet's s_Active read, not at the bind", true, BOTH);
    CHECK(!class_inits);
    throw_mid_packet(ISOLATED);
    CHECK(class_inits == 1 && lines_with("packet_isolate: message 2 of 3 in a packet from guest connection 2 (") == 1);
    ran_count = 0;
    throw_mid_packet(ISOLATED);
    CHECK(class_inits == 2 && !strcmp(ran_ids(), "1,2,3") && !unity_caught);
    for (int u = NO_READER; u < REQUIRED_CASES; ++u) {
        scenario = "bind: each lookup the loop needs that fails leaves it unbound with a line";
        unresolved = u;
        logs = 0;
        CHECK(wl3_packet_isolate_bind() == 0 && !wl3_packet_isolate_bound() && logs == 1 && strstr(last_log(), "packet_isolate post_init FAIL") &&
              strstr(last_log(), "keep the base game's loop"));
    }
    scenario = "bind: a field that isn't where HandleReader reads it leaves it unbound";
    unresolved = RESOLVE_ALL;
    bad_offsets = true;
    logs = 0;
    CHECK(wl3_packet_isolate_bind() == 0 && logs == 1 && strstr(last_log(), "isn't where HandleReader reads it"));
    bad_offsets = false;
    for (int u = REQUIRED_CASES; u < RESOLVE_CASES; ++u) {
        reset("bind: a lookup only the lines use that fails leaves it bound, says so, and the throw line is still written", false, BOTH);
        unresolved = u;
        logs = 0;
        CHECK(wl3_packet_isolate_bind() == 1 && logs == 2 && strstr(log_lines[0], "some details of its throw lines can't be read") &&
              strstr(last_log(), "ready:"));
        CHECK(u != NO_HANDLER_NAME || !strcmp(log_lines[0], "packet_isolate: some details of its throw lines can't be read (GetCmdHashHandlerName=0 "
                                                            "Exception.get_StackTrace=1 il2cpp_format_exception=1 class name=1 string=1); those parts "
                                                            "read ? or are left out, and received packets are isolated as usual"));
        throw_mid_packet(ISOLATED);
        CHECK(!strcmp(ran_ids(), "1,2,3") && !unity_caught && lines_with("message 2 of 3 in a packet from the host (msgType 32336, channel 1) threw") == 1);
    }
    unresolved = RESOLVE_ALL;
}

/* ---- the base loop's calls and offsets, against the image ---- */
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
static void image(const char *path) {
    FILE *f = NULL;
    unsigned char bytes[8];
    scenario = "image";
    if (!path) {
        printf("SKIP packet_isolate against the image: no GameAssembly.dll given\n");
        return;
    }
    if (fopen_s(&f, path, "rb") || !f) {
        printf("FAIL packet_isolate: cannot open %s\n", path);
        ++failures;
        return;
    }
    scenario = "image: HandleReader calls the methods the loop binds, in this order";
    CHECK(calls(f, 0x1D69265u, 0x139D2A0u) && calls(f, 0x1D6927Au, READ_INT16_RVA) && calls(f, 0x1D69288u, READ_INT16_RVA) &&
          calls(f, 0x1D6929Du, READ_BYTES_RVA) && calls(f, 0x1D692BDu, READER_CTOR_RVA));
    CHECK(calls(f, 0x1D6954Cu, CONTAINS_KEY_RVA) && calls(f, 0x1D69571u, GET_ITEM_RVA) && calls(f, 0x1D695E6u, DELEGATE_INVOKE_RVA) &&
          calls(f, 0x1D695EDu, TIME_RVA));
    scenario = "image: HandleReader's field offsets and the reader's (logNetworkMessages +74h, m_MessageHandlersDict +38h, m_NetMsg +20h, msgType "
               "+10h, reader +20h, conn +18h, channelId +28h, lastMessageTime +70h; NetworkReader.m_buf +10h, NetBuffer.m_Pos +18h)";
    {
        static const struct {
            uint32_t at;
            unsigned char b[5];
            size_t n;
        } fields[] = {{0x1D692C2u, {0x80, 0x7e, 0x74, 0x00}, 4}, {0x1D69534u, {0x48, 0x8b, 0x4e, 0x38}, 4},      {0x1D69582u, {0x48, 0x8b, 0x4e, 0x20}, 4},
                      {0x1D6958Fu, {0x66, 0x44, 0x89, 0x79, 0x10}, 5}, {0x1D695A1u, {0x48, 0x83, 0xc1, 0x20}, 4}, {0x1D695BDu, {0x48, 0x83, 0xc1, 0x18}, 4},
                      {0x1D695D9u, {0x89, 0x68, 0x28}, 3},             {0x1D695FFu, {0xf3, 0x0f, 0x11, 0x46, 0x70}, 5},
                      {0x139D2A4u, {0x48, 0x8b, 0x41, 0x10}, 4},       {0x139D2ADu, {0x8b, 0x40, 0x18}, 3}};
        for (size_t i = 0; i < WL3_COUNT(fields); ++i) CHECK(read_image(f, fields[i].at, bytes, fields[i].n) && !memcmp(bytes, fields[i].b, fields[i].n));
    }
    scenario = "image: the reads raise only past the buffer's end (NetBuffer.ReadByte: m_Pos >= m_Buffer.Length; ReadBytes: m_Pos + count > Length)";
    {
        static const struct {
            uint32_t at;
            unsigned char b[5];
            size_t n;
        } reads[] = {{0x1D59214u, {0x48, 0x8b, 0x53, 0x10}, 4}, {0x1D5921Du, {0x8b, 0x4b, 0x18}, 3}, {0x1D59220u, {0x48, 0x63, 0x42, 0x18}, 4},
                     {0x1D59224u, {0x48, 0x3b, 0xc8, 0x7d, 0x31}, 5}, {0x1D592FCu, {0x8b, 0x56, 0x18}, 3}, {0x1D592FFu, {0x49, 0x63, 0x40, 0x18}, 4},
                     {0x1D59303u, {0x8d, 0x0c, 0x2a}, 3},             {0x1D59306u, {0x48, 0x3b, 0xc8, 0x0f, 0x8f}, 5}};
        for (size_t i = 0; i < WL3_COUNT(reads); ++i) CHECK(read_image(f, reads[i].at, bytes, reads[i].n) && !memcmp(bytes, reads[i].b, reads[i].n));
        CHECK(calls(f, 0x1F6B748u, 0x1D591F0u) && calls(f, 0x1F6B75Bu, 0x1D591F0u) && calls(f, 0x1F6B106u, 0x1D592C0u));
    }
    fclose(f);
}

int main(int argc, char **argv) {
    setvbuf(stdout, NULL, _IONBF, 0);
    rules();
    base_game();
    one_throw_each_side();
    each_setting();
    throws_in_a_row();
    base_game_steps();
    where_the_base_game_raises();
    call_lines();
    line_budget();
    assist_packets();
    forwarded_frame();
    nested();
    unbound();
    bind_checks();
    image(argc > 1 ? argv[1] : NULL);
    if (failures) {
        printf("packet_isolate: %d of %d checks failed\n", failures, checks);
        return 1;
    }
    printf("PASS packet_isolate (%d checks): where the base game's HandleReader loses the rest of a packet after a throwing handler, the loop runs every "
           "other message in order on a guest and on the host, logs the thrower (type, an Rpc's or a Command's target, the exception and its stack), "
           "stamps it and doesn't leave; each setting of the sides condition isolates exactly its side; a type with no handler, logNetworkMessages and "
           "a table of another class go to the base loop, the last two with a line once a session; a message past receivedSize but inside the buffer "
           "runs; where the base game raises (past the buffer, no handler table or NetworkMessage) the loop stops with a capped line counting only "
           "what its reader held; each kind is reported once up to the total, the rest counted; the bind needs every step's method, the delegate's "
           "invoker and the exports the loop calls, and keeps the fix when only a line's detail is missing; HandleReader's calls and offsets match "
           "the image\n",
           checks);
    return 0;
}
