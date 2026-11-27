/* netmsg_core.c's HandleReader hook: the netmsg_reader and netmsg_core descriptors; the hook with only netmsg_reader
 * active (two players, or a three-player fallback), with netmsg_core routing a packet of ordinary frames and a mixed
 * packet (the real registry, game/netmsg.c, dispatching a custom frame between forwarded ones), on a guest and on the
 * host, and dropping a packet with malformed framing or reader bounds; and the GC handles and the native copy the mixed
 * path takes, freed on every path: each acquisition failing in turn, and a handler's throw that leaves the hook where the
 * isolation doesn't apply. The packet's messages run through the real packet_isolate over a model connection, as in
 * test_packet_isolate, and the base loop is modelled from the decompile. */
#include <windows.h>
#include <stdbool.h>
static int heap_allocs, heap_frees;
static bool heap_fails;
static LPVOID counted_alloc(HANDLE heap, DWORD flags, SIZE_T n) {
    if (heap_fails) return NULL;
    ++heap_allocs;
    return HeapAlloc(heap, flags, n);
}
static BOOL counted_free(HANDLE heap, DWORD flags, LPVOID p) {
    ++heap_frees;
    return HeapFree(heap, flags, p);
}
#define HeapAlloc counted_alloc
#define HeapFree counted_free
#include "../src/features/netmsg_core.c"
#include "../src/features/handler_throw.h"
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>

static const char *scenario;
static int checks, failures;
#define CHECK(expr)                                                                                                       \
    do {                                                                                                                  \
        ++checks;                                                                                                         \
        if (!(expr)) {                                                                                                    \
            printf("FAIL netmsg_reader %s: %s (line %d)\n", scenario, #expr, __LINE__);                                   \
            ++failures;                                                                                                   \
        }                                                                                                                 \
    } while (0)

#define F(t, p, o) (*(t *)((unsigned char *)(p) + (o)))
#define MANAGED_THROW 0xE04D5448u
#define POOL 256
#define USER_TYPE 1000
#define CUSTOM_TYPE 0x7E40
#define HANDLERS 0x38u
#define NETMSG 0x20u
#define LOG_MESSAGES 0x74u
#define LAST_TIME 0x70u
#define MSG_TYPE 0x10u
#define MSG_CONN 0x18u
#define MSG_READER 0x20u
#define MSG_CHANNEL 0x28u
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
    int16_t types[8];
    void *handlers[8];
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
typedef struct {
    Il2CppClass *klass;
    int n;
    void *items[4];
} flist;

typedef enum { RUNS, THROWS, RETIRES_AND_THROWS } action;
static action script[POOL];
static fbytes arrays[POOL];
static fnetbuf netbufs[POOL];
static freader readers[POOL];
static fexception exceptions[POOL];
static int array_count, netbuf_count, reader_count;
static fraw conn, other_conn, message, manager, client;
static ftable table;
static flist connection_list;
static char handler_tag, table_class_tag, reader_class_tag, conn_class_tag, server_class_tag, client_class_tag, manager_class_tag, byte_class_tag,
    behaviour_class_tag, delegate_class_tag, time_class_tag, exception_class_tag, null_class_tag, list_class_tag, active_field_tag, invoker_tag;
static bool reader_on, core_on, hosting, isolation_lookups_fail, byte_array_fails, reader_alloc_fails;
static int unity_caught, base_calls, live_handles, handles_taken, handle_calls, handle_fails_at;
static float clock_s;
static int16_t user_type = USER_TYPE;
/* packet_isolate.c's report budget and lost-line count are its own statics, kept for the whole process: the throw lines
 * the scenarios check are its first four kinds, and the lost lines its first two. */
_Static_assert(WL3_HT_FULL_REPORTS >= 4 && WL3_HT_LOST_LINES >= 2, "the scenarios' lines need four full reports and two lost lines");
static char ran[256];
static int logs;
static char log_lines[64][1600];

void wl3_log(const char *fmt, ...) {
    va_list a;
    va_start(a, fmt);
    vsnprintf(log_lines[logs % 64], sizeof(log_lines[0]), fmt, a);
    va_end(a);
    ++logs;
}
static int lines_with(const char *text) {
    int n = 0;
    for (int i = 0; i < logs && i < 64; ++i)
        if (strstr(log_lines[i], text)) ++n;
    return n;
}
int wl3_feature_active(const wl3_feature *f) { return (f == &netmsg_reader && reader_on) || (f == &netmsg_core && core_on); }
static void f_set_field(Il2CppObject *owner, void **slot, void *value) {
    (void)owner;
    *slot = value;
}
int wl3_faction_for_connection(const void *c) { return c == &conn ? 1 : -1; }

/* ---- GC handles, counted ---- */
static void *handle_targets[64];
uint32_t wl3_gc_handle(Il2CppObject *o, int pinned) {
    (void)pinned;
    if (++handle_calls == handle_fails_at) return 0;
    for (uint32_t i = 0; i < 64; ++i)
        if (!handle_targets[i]) {
            handle_targets[i] = o;
            ++live_handles;
            ++handles_taken;
            return i + 1;
        }
    return 0;
}
Il2CppObject *wl3_gc_target(uint32_t h) { return h && h <= 64 ? handle_targets[h - 1] : NULL; }
void wl3_gc_free(uint32_t h) {
    if (h && h <= 64 && handle_targets[h - 1]) {
        handle_targets[h - 1] = NULL;
        --live_handles;
    }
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
    if (klass != (Il2CppClass *)&reader_class_tag) return NULL;
    r = &readers[reader_count++];
    memset(r, 0, sizeof(*r));
    r->klass = &reader_class_tag;
    return (Il2CppObject *)r;
}
Il2CppObject *wl3_object_new(Il2CppClass *klass) { return reader_alloc_fails ? NULL : f_object_new(klass); }
Il2CppArray *wl3_array_new(Il2CppClass *element, size_t count) {
    return !byte_array_fails && element == (Il2CppClass *)&byte_class_tag && count <= sizeof(arrays[0].data) ? (Il2CppArray *)new_array(count) : NULL;
}
typedef struct {
    fbytes *buffer;
    size_t used;
} packet_model;
static void put(packet_model *p, int16_t type, unsigned id) {
    unsigned char *at = p->buffer->data + p->used;
    at[0] = 1;
    at[1] = 0;
    at[2] = (unsigned char)(type & 0xFF);
    at[3] = (unsigned char)((uint16_t)type >> 8);
    at[4] = (unsigned char)id;
    p->used += 5;
}
static void message_of(packet_model *p, unsigned id, action what) {
    script[id] = what;
    put(p, user_type, id);
}

/* ---- the reader methods, the table, the handlers ---- */
static uint8_t read_byte(fnetbuf *n) {
    if (!n->bytes || n->pos >= n->bytes->length) raise_managed(&exceptions[0]);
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
    if (count < 0 || n->pos + (uint32_t)count > n->bytes->length) raise_managed(&exceptions[0]);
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
static void note_ran(char kind, unsigned id) {
    size_t at = strlen(ran);
    snprintf(ran + at, sizeof(ran) - at, "%s%c%u", at ? "," : "", kind, id);
}
static void model_handler(void *msg) {
    freader *r = F(freader *, msg, MSG_READER);
    unsigned id = r->buf->bytes->data[0];
    note_ran('m', id);
    clock_s += 1.0f;
    if (script[id] == RETIRES_AND_THROWS) hosting = !hosting;
    if (script[id] == THROWS || script[id] == RETIRES_AND_THROWS) {
        exceptions[id].id = id;
        exceptions[id].klass = (Il2CppClass *)&null_class_tag;
        raise_managed(&exceptions[id]);
    }
}
static void custom_handler(void *c, const unsigned char *payload, size_t n) {
    (void)c;
    note_ran('c', n ? payload[0] : 0u);
}
static fake_method read_int16_method = {(void *)f_read_int16}, read_bytes_method = {(void *)f_read_bytes}, reader_ctor_method = {(void *)f_reader_ctor},
                   contains_method = {(void *)f_contains}, item_method = {(void *)f_item}, time_method = {(void *)f_time}, delegate_invoke_method,
                   handler_name_method, stack_trace_method;
static Il2CppObject *fake_invoke(const MethodInfo *m, void *o, void **args, Il2CppObject **exc) {
    fexception *caught = NULL;
    (void)o;
    *exc = NULL;
    if (m != (const MethodInfo *)&delegate_invoke_method) return NULL;
    __try {
        model_handler(args[0]);
    } __except (managed(GetExceptionInformation(), &caught)) {
        *exc = (Il2CppObject *)caught;
    }
    return NULL;
}

/* ---- the base loop (HandleReader, re/out/t130_reader.c) and Unity's catch ---- */
static void base_reader(void *self, void *reader, int received, int channel, const MethodInfo *m) {
    (void)m;
    ++base_calls;
    while ((int64_t)((freader *)reader)->buf->pos < (int64_t)received) {
        uint16_t size = (uint16_t)f_read_int16(reader, NULL);
        int16_t type = f_read_int16(reader, NULL);
        void *bytes = f_read_bytes(reader, size, NULL), *msg_reader = f_object_new((Il2CppClass *)&reader_class_tag), *handler, *msg;
        f_reader_ctor(msg_reader, bytes, NULL);
        handler = f_contains(F(void *, self, HANDLERS), type, NULL) ? f_item(F(void *, self, HANDLERS), type, NULL) : NULL;
        if (!handler) return;
        msg = F(void *, self, NETMSG);
        F(int16_t, msg, MSG_TYPE) = type;
        F(void *, msg, MSG_READER) = msg_reader;
        F(void *, msg, MSG_CONN) = self;
        F(int32_t, msg, MSG_CHANNEL) = channel;
        model_handler(msg);
        F(float, self, LAST_TIME) = clock_s;
    }
}
static void receive(void *from, freader *r, int received) {
    fexception *caught = NULL;
    __try {
        reader_detour(from, r, received, 0, NULL);
    } __except (managed(GetExceptionInformation(), &caught)) {
        ++unity_caught;
    }
}

/* ---- the IL2CPP surface both features bind ---- */
static fake_method connections_method, send_method, client_conn_method, client_connected_method, count_method, get_item_method;
static void *f_connections(const MethodInfo *m) {
    (void)m;
    return &connection_list;
}
static int f_count(void *list, const MethodInfo *m) {
    (void)m;
    return ((flist *)list)->n;
}
static void *f_get_item(void *list, int i, const MethodInfo *m) {
    (void)m;
    return ((flist *)list)->items[i];
}
static unsigned char f_client_connected(void *c, const MethodInfo *m) {
    (void)c;
    (void)m;
    return 1;
}
static void *f_client_conn(void *c, const MethodInfo *m) {
    (void)c;
    (void)m;
    return &conn;
}
Il2CppClass *wl3_class(const char *ns, const char *name) {
    if (!strcmp(ns, "UnityEngine.Networking")) {
        if (!strcmp(name, "NetworkReader")) return (Il2CppClass *)&reader_class_tag;
        if (!strcmp(name, "NetworkConnection")) return (Il2CppClass *)&conn_class_tag;
        if (!strcmp(name, "NetworkServer")) return (Il2CppClass *)&server_class_tag;
        if (!strcmp(name, "NetworkClient")) return (Il2CppClass *)&client_class_tag;
        if (!strcmp(name, "NetworkManager")) return (Il2CppClass *)&manager_class_tag;
        if (!strcmp(name, "NetworkBehaviour")) return (Il2CppClass *)&behaviour_class_tag;
        if (!strcmp(name, "NetworkMessageDelegate")) return (Il2CppClass *)&delegate_class_tag;
    }
    if (!strcmp(ns, "UnityEngine") && !strcmp(name, "Time")) return (Il2CppClass *)&time_class_tag;
    if (!strcmp(ns, "System") && !strcmp(name, "Exception")) return (Il2CppClass *)&exception_class_tag;
    if (!strcmp(ns, "System") && !strcmp(name, "Byte")) return (Il2CppClass *)&byte_class_tag;
    return NULL;
}
const MethodInfo *wl3_method(Il2CppClass *c, const char *name, int argc) {
    if (c == (Il2CppClass *)&server_class_tag && !strcmp(name, "get_connections") && !argc) return (const MethodInfo *)&connections_method;
    if (c == (Il2CppClass *)&conn_class_tag && !strcmp(name, "SendBytes") && argc == 3) return (const MethodInfo *)&send_method;
    if (c == (Il2CppClass *)&client_class_tag && !strcmp(name, "get_connection") && !argc) return (const MethodInfo *)&client_conn_method;
    if (c == (Il2CppClass *)&client_class_tag && !strcmp(name, "get_isConnected") && !argc) return (const MethodInfo *)&client_connected_method;
    if (c == (Il2CppClass *)&list_class_tag && !strcmp(name, "get_Count") && !argc) return (const MethodInfo *)&count_method;
    if (c == (Il2CppClass *)&list_class_tag && !strcmp(name, "get_Item") && argc == 1) return (const MethodInfo *)&get_item_method;
    return NULL;
}
const MethodInfo *wl3_ui_method_rva(Il2CppClass *c, const char *name, DWORD rva) {
    static const struct {
        void *klass;
        const char *name;
        DWORD rva;
        fake_method *m;
    } rows[] = {
        {&reader_class_tag, "ReadInt16", 0x1F6B730u, &read_int16_method},     {&reader_class_tag, "ReadBytes", 0x1F6B0B0u, &read_bytes_method},
        {&reader_class_tag, ".ctor", 0x1F6CA90u, &reader_ctor_method},       {&table_class_tag, "ContainsKey", 0x225A0D0u, &contains_method},
        {&table_class_tag, "get_Item", 0x2820D60u, &item_method},            {&delegate_class_tag, "Invoke", 0x9903F0u, &delegate_invoke_method},
        {&time_class_tag, "get_time", 0x299A640u, &time_method},             {&behaviour_class_tag, "GetCmdHashHandlerName", 0x1D5D070u, &handler_name_method},
        {&exception_class_tag, "get_StackTrace", 0x1A09DF0u, &stack_trace_method},
    };
    if (isolation_lookups_fail && c == (Il2CppClass *)&delegate_class_tag) return NULL;
    for (size_t i = 0; i < WL3_COUNT(rows); ++i)
        if (c == (Il2CppClass *)rows[i].klass && !strcmp(name, rows[i].name) && rva == rows[i].rva) return (const MethodInfo *)rows[i].m;
    return NULL;
}
void *wl3_method_pointer(const MethodInfo *m) { return m ? ((const fake_method *)m)->code : NULL; }
void *wl3_rva(DWORD rva) { return rva == 0x1F6CA90u ? (void *)f_reader_ctor : (void *)(uintptr_t)(0x180000000ull + rva); }
int wl3_static_get(Il2CppClass *c, const char *name, void *out) {
    if (c == (Il2CppClass *)&server_class_tag && !strcmp(name, "s_Active")) {
        *(unsigned char *)out = hosting;
        return 1;
    }
    if (c == (Il2CppClass *)&manager_class_tag && !strcmp(name, "singleton")) {
        *(void **)out = &manager;
        return 1;
    }
    return 0;
}
FieldInfo *wl3_static_field(Il2CppClass *c, const char *name) {
    return c == (Il2CppClass *)&server_class_tag && !strcmp(name, "s_Active") ? (FieldInfo *)&active_field_tag : NULL;
}
static void f_static_get(FieldInfo *f, void *out) { *(unsigned char *)out = f == (FieldInfo *)&active_field_tag && hosting; }
static void f_class_init(Il2CppClass *c) { (void)c; }
int wl3_check_offsets(const wl3_offset_check *c, size_t n) {
    (void)c;
    (void)n;
    return 1;
}
static FieldInfo *fake_field(Il2CppClass *owner, const char *name) {
    return owner == (Il2CppClass *)&conn_class_tag && !strcmp(name, "m_MessageHandlersDict") ? (FieldInfo *)&table_class_tag : NULL;
}
static const void *fake_field_type(FieldInfo *f) { return f; }
static Il2CppClass *fake_class_from_type(const void *t) { return (Il2CppClass *)(uintptr_t)t; }
static const MethodInfo *fake_methods(Il2CppClass *c, void **it) {
    if (c != (Il2CppClass *)&reader_class_tag || *it) return NULL;
    *it = &reader_ctor_method;
    return (const MethodInfo *)&reader_ctor_method;
}
static const MethodInfo *fake_virtual(void *o, const MethodInfo *m) {
    (void)o;
    return m;
}
static const char *f_class_name(Il2CppClass *c) { return c == (Il2CppClass *)&null_class_tag ? "NullReferenceException" : "?"; }
static const char *f_class_namespace(Il2CppClass *c) {
    (void)c;
    return "System";
}
static Il2CppClass *f_class_of(Il2CppObject *o) { return ((fexception *)o)->klass; }
static void fake_format_exception(Il2CppObject *e, char *out, int n) {
    snprintf(out, (size_t)n, "System.%s: model throw %u", f_class_name(((fexception *)e)->klass), ((fexception *)e)->id);
}
FARPROC wl3_il2cpp_export(const char *name) {
    if (!strcmp(name, "il2cpp_runtime_invoke")) return (FARPROC)fake_invoke;
    if (!strcmp(name, "il2cpp_object_new")) return (FARPROC)f_object_new;
    if (!strcmp(name, "il2cpp_gc_wbarrier_set_field")) return (FARPROC)f_set_field;
    if (!strcmp(name, "il2cpp_field_static_get_value")) return (FARPROC)f_static_get;
    if (!strcmp(name, "il2cpp_runtime_class_init")) return (FARPROC)f_class_init;
    if (!strcmp(name, "il2cpp_format_exception")) return (FARPROC)fake_format_exception;
    if (!strcmp(name, "il2cpp_object_get_class")) return (FARPROC)f_class_of;
    if (!strcmp(name, "il2cpp_class_get_name")) return (FARPROC)f_class_name;
    if (!strcmp(name, "il2cpp_class_get_namespace")) return (FARPROC)f_class_namespace;
    if (!strcmp(name, "il2cpp_class_get_field_from_name")) return (FARPROC)fake_field;
    if (!strcmp(name, "il2cpp_field_get_type")) return (FARPROC)fake_field_type;
    if (!strcmp(name, "il2cpp_class_from_type")) return (FARPROC)fake_class_from_type;
    if (!strcmp(name, "il2cpp_class_get_methods")) return (FARPROC)fake_methods;
    if (!strcmp(name, "il2cpp_object_get_virtual_method")) return (FARPROC)fake_virtual;
    return NULL;
}
int wl3_ui_invoke_quiet(const MethodInfo *m, void *o, void **args, void **out) {
    (void)m;
    (void)o;
    (void)args;
    (void)out;
    return 0;
}
void wl3_ui_utf8(void *s, char *out, size_t n) {
    (void)s;
    if (n) out[0] = 0;
}

/* ---- setup ---- */
static void bind_all(void) {
    delegate_invoke_method.code = NULL;
    delegate_invoke_method.invoker = &invoker_tag;
    connections_method.code = (void *)f_connections;
    client_conn_method.code = (void *)f_client_conn;
    client_connected_method.code = (void *)f_client_connected;
    count_method.code = (void *)f_count;
    get_item_method.code = (void *)f_get_item;
    reader_ctor_method.code = (void *)f_reader_ctor;
    CHECK(wl3_netmsg_register(CUSTOM_TYPE, custom_handler, WL3_NETMSG_BOTH) == 1);
    CHECK(reader_post() == 1 && wl3_packet_isolate_bound());
    CHECK(post() == 1);
}
static void reset(const char *name, bool host) {
    scenario = name;
    memset(script, 0, sizeof(script));
    memset(&conn, 0, sizeof(conn));
    memset(&message, 0, sizeof(message));
    memset(&table, 0, sizeof(table));
    memset(handle_targets, 0, sizeof(handle_targets));
    array_count = netbuf_count = reader_count = 0;
    unity_caught = base_calls = live_handles = handles_taken = handle_calls = handle_fails_at = heap_allocs = heap_frees = 0;
    heap_fails = byte_array_fails = reader_alloc_fails = false;
    ran[0] = 0;
    clock_s = 10.0f;
    hosting = host;
    reader_on = core_on = true;
    logs = 0;
    table.klass = (Il2CppClass *)&table_class_tag;
    table.types[0] = ++user_type;
    table.handlers[0] = &handler_tag;
    table.n = 1;
    F(void *, &conn, HANDLERS) = &table;
    F(void *, &conn, NETMSG) = &message;
    F(int32_t, &conn, 0x60) = host ? GUEST_ID : 0;
    F(void *, &manager, 0xE8) = &client;
    connection_list.klass = (Il2CppClass *)&list_class_tag;
    connection_list.n = 2;
    connection_list.items[0] = &other_conn;
    connection_list.items[1] = &conn;
}
static int receive_ordinary(void) {
    packet_model p = {new_array(64), 0};
    message_of(&p, 1, RUNS);
    message_of(&p, 2, THROWS);
    message_of(&p, 3, RUNS);
    receive(&conn, reader_over(p.buffer), (int)p.used);
    return (int)p.used;
}
static freader *receive_mixed(action second) {
    packet_model p = {new_array(64), 0};
    freader *r;
    message_of(&p, 1, RUNS);
    put(&p, CUSTOM_TYPE, 50);
    message_of(&p, 2, second);
    message_of(&p, 3, RUNS);
    r = reader_over(p.buffer);
    receive(&conn, r, (int)p.used);
    return r;
}

/* ---- scenarios ---- */
static const char *throw_line(unsigned number, unsigned total, const char *from) {
    static char text[160];
    snprintf(text, sizeof(text), "packet_isolate: message %u of %u in a packet from %s (msgType %d, channel 0) threw", number, total, from, user_type);
    return text;
}
static void descriptors(void) {
    scenario = "descriptors: netmsg_reader (flags 0) owns the hook; netmsg_core (three players, mandatory) has none and depends on it";
    CHECK(netmsg_reader.flags == 0 && netmsg_reader.hook_count == 1 && !netmsg_reader.patch_count && !netmsg_reader.offset_count &&
          netmsg_reader.post_init == reader_post && netmsg_reader.dependency_count == 1 && !strcmp(netmsg_reader.dependencies[0], "ui_api"));
    CHECK(hooks[0].site.rva == 0x1D69200u && hooks[0].stolen == 5 && hooks[0].detour == (void *)reader_detour &&
          hooks[0].original_storage == (void *)&reader_original && !hooks[0].site.mask && hooks[0].site.length == 34 &&
          !strcmp(hooks[0].site.name, "netmsg_reader HandleReader"));
    CHECK(netmsg_core.flags == (WL3_REQUIRES_3P | WL3_MANDATORY) && !netmsg_core.hook_count && !netmsg_core.patch_count &&
          netmsg_core.offset_count == WL3_COUNT(offsets) && netmsg_core.post_init == post && netmsg_core.dependency_count == 1 &&
          !strcmp(netmsg_core.dependencies[0], "netmsg_reader"));
}
static void paths(void) {
    reset("inactive: the base loop", false);
    reader_on = false;
    (void)receive_ordinary();
    CHECK(!strcmp(ran, "m1,m2") && unity_caught == 1 && base_calls == 1);
    reset("two players (netmsg_core off): the packet's messages run isolated, no handle taken", false);
    core_on = false;
    (void)receive_ordinary();
    CHECK(!strcmp(ran, "m1,m2,m3") && !unity_caught && !base_calls && !handles_taken &&
          lines_with(throw_line(2, 3, "the host")) == 1);
    reset("three players, ordinary frames only: isolated, no copy or handle", false);
    (void)receive_ordinary();
    CHECK(!strcmp(ran, "m1,m2,m3") && !unity_caught && !handles_taken && lines_with(throw_line(2, 3, "the host")) == 1);
    reset("three players, a mixed packet on a guest: the custom frame in its place, the forwarded thrower numbered in the whole packet", false);
    {
        freader *r = receive_mixed(THROWS);
        CHECK(!strcmp(ran, "m1,c50,m2,m3") && !unity_caught && !base_calls && r->buf->pos == 20);
    }
    CHECK(lines_with(throw_line(3, 4, "the host")) == 1);
    CHECK(handles_taken == 2 + 3 && live_handles == 0 && heap_allocs == 1 && heap_frees == 1);
    reset("three players, a mixed packet on the host from a guest", true);
    (void)receive_mixed(THROWS);
    CHECK(!strcmp(ran, "m1,c50,m2,m3") && !unity_caught && lines_with(throw_line(3, 4, "guest connection 2")) == 1 && live_handles == 0);
    reset("a forwarded frame that throws and changes the session: the rest is abandoned (the dispatcher revalidates the session), the handles freed",
          false);
    (void)receive_mixed(RETIRES_AND_THROWS);
    CHECK(!strcmp(ran, "m1,c50,m2") && !unity_caught && live_handles == 0 && heap_allocs == 1 && heap_frees == 1);
    reset("a mixed packet on a connection with no handler table: each forwarded frame's line drops only that frame, and the dispatcher goes on",
          false);
    F(void *, &conn, HANDLERS) = NULL;
    {
        packet_model p = {new_array(64), 0};
        put(&p, CUSTOM_TYPE, 50);
        message_of(&p, 1, RUNS);
        message_of(&p, 2, RUNS);
        receive(&conn, reader_over(p.buffer), (int)p.used);
    }
    CHECK(!strcmp(ran, "c50") && !unity_caught && !base_calls && live_handles == 0);
    CHECK(lines_with("packet_isolate: message 2 of 3 in a packet from the host is dropped, as the connection has no handler table (the base game "
                     "raises a NullReferenceException there)") == 1 &&
          lines_with("packet_isolate: message 3 of 3 in a packet from the host is dropped, as the connection has no handler table") == 1 &&
          !lines_with(" after it"));
}
static void route_drops(void) {
    reset("three players, a frame that runs past received: malformed framing, the packet dropped with nothing run or rooted", false);
    {
        packet_model p = {new_array(64), 0};
        message_of(&p, 1, RUNS);
        message_of(&p, 2, RUNS);
        p.buffer->data[5] = 20;
        receive(&conn, reader_over(p.buffer), (int)p.used);
    }
    CHECK(!ran[0] && !unity_caught && !base_calls && lines_with("netmsg malformed framing; dropped packet") == 1 && !handles_taken && !heap_allocs);
    {
        static const struct {
            const char *name;
            size_t length;
            uint32_t pos;
            int received;
            bool no_array;
        } rows[] = {
            {"three players, a reader position past received: invalid bounds, the packet dropped with nothing run or rooted", 64, 8, 5, false},
            {"three players, received past the reader's array: invalid bounds, the packet dropped with nothing run or rooted", 10, 0, 11, false},
            {"three players, a reader buffer with no array: invalid bounds, the packet dropped with nothing run or rooted", 64, 0, 10, true},
            {"three players, a negative received: invalid bounds, the packet dropped with nothing run or rooted", 64, 0, -1, false},
        };
        for (size_t i = 0; i < WL3_COUNT(rows); ++i) {
            packet_model p;
            freader *r;
            reset(rows[i].name, false);
            p.buffer = new_array(rows[i].length);
            p.used = 0;
            message_of(&p, 1, RUNS);
            message_of(&p, 2, RUNS);
            r = reader_over(p.buffer);
            r->buf->pos = rows[i].pos;
            if (rows[i].no_array) r->buf->bytes = NULL;
            receive(&conn, r, rows[i].received);
            CHECK(!ran[0] && !unity_caught && !base_calls && lines_with("netmsg invalid reader bounds; dropped packet") == 1 && !handles_taken &&
                  !heap_allocs);
        }
    }
}
static void frees_on_every_path(void) {
    static const struct {
        const char *name;
        int handle_fails_at;
        bool heap_fails, byte_array_fails, reader_alloc_fails;
        const char *ran, *line;
    } rows[] = {
        {"the packet's copy can't be allocated: nothing runs or is rooted", 0, true, false, false, "", "netmsg packet allocation failed"},
        {"the connection's handle fails: nothing runs, the packet's handle and copy are freed", 1, false, false, false, "", NULL},
        {"the packet's handle fails: nothing runs, the connection's handle and the copy are freed", 2, false, false, false, "", NULL},
        {"a forwarded frame's handle fails: the dispatch stops there, every handle and the copy freed", 3, false, false, false, "",
         "netmsg dispatch/forwarding failed"},
        {"a later forwarded frame's handle fails: the frames before it ran, every handle and the copy freed", 4, false, false, false, "m1,c50",
         "netmsg dispatch/forwarding failed"},
        {"a forwarded frame's bytes can't be allocated: the dispatch stops there, every handle and the copy freed", 0, false, true, false, "",
         "netmsg dispatch/forwarding failed"},
        {"a forwarded frame's reader can't be allocated: its handle is freed in the __finally, and every other handle and the copy", 0, false, false,
         true, "", "netmsg dispatch/forwarding failed"},
    };
    for (size_t i = 0; i < WL3_COUNT(rows); ++i) {
        reset(rows[i].name, false);
        handle_fails_at = rows[i].handle_fails_at;
        heap_fails = rows[i].heap_fails;
        byte_array_fails = rows[i].byte_array_fails;
        reader_alloc_fails = rows[i].reader_alloc_fails;
        (void)receive_mixed(RUNS);
        CHECK(!strcmp(ran, rows[i].ran) && !unity_caught && !base_calls && live_handles == 0 && heap_allocs == heap_frees);
        CHECK(heap_allocs == (rows[i].heap_fails ? 0 : 1) && (!rows[i].line || lines_with(rows[i].line) == 1));
    }
}
static void roots_on_every_path(void) {
    reset("a handler's throw that leaves the hook (logNetworkMessages: the base loop runs the frame) frees every handle", false);
    F(bool, &conn, LOG_MESSAGES) = true;
    (void)receive_mixed(THROWS);
    CHECK(!strcmp(ran, "m1,c50,m2") && unity_caught == 1 && base_calls == 2 && handles_taken > 0 && live_handles == 0 && heap_allocs == 1 &&
          heap_frees == 1);
    reset("the same with the isolation unbound: every handle freed", false);
    isolation_lookups_fail = true;
    CHECK(reader_post() == 1 && !wl3_packet_isolate_bound() && lines_with("packet_isolate post_init FAIL") == 1);
    (void)receive_mixed(THROWS);
    CHECK(!strcmp(ran, "m1,c50,m2") && unity_caught == 1 && live_handles == 0 && heap_allocs == 1 && heap_frees == 1);
    reset("unbound, ordinary frames: the base loop runs the packet", false);
    (void)receive_ordinary();
    CHECK(!strcmp(ran, "m1,m2") && unity_caught == 1 && live_handles == 0);
    isolation_lookups_fail = false;
    CHECK(reader_post() == 1 && wl3_packet_isolate_bound());
}

/* ---- the site against the image ---- */
static void site(const char *path) {
    FILE *f = NULL;
    long long size = 0;
    unsigned char *whole;
    int found = 0;
    const wl3_site *s = &hooks[0].site;
    scenario = "site: the window occurs once in the image";
    if (!path) {
        printf("SKIP netmsg_reader site against the image: no GameAssembly.dll given\n");
        return;
    }
    if (fopen_s(&f, path, "rb") || !f) {
        printf("FAIL netmsg_reader: cannot open %s\n", path);
        ++failures;
        return;
    }
    CHECK(!_fseeki64(f, 0, SEEK_END) && (size = _ftelli64(f)) > 0 && !_fseeki64(f, 0, SEEK_SET));
    whole = size > 0 ? malloc((size_t)size) : NULL;
    CHECK(whole && fread(whole, 1, (size_t)size, f) == (size_t)size);
    for (long long at = 0; whole && at + (long long)s->length <= size; ++at)
        if (whole[at] == s->expected[0] && !memcmp(whole + at, s->expected, s->length)) ++found;
    CHECK(found == 1);
    free(whole);
    fclose(f);
}

int main(int argc, char **argv) {
    setvbuf(stdout, NULL, _IONBF, 0);
    reader_original = base_reader;
    reset("bind", false);
    bind_all();
    descriptors();
    paths();
    route_drops();
    frees_on_every_path();
    roots_on_every_path();
    site(argc > 1 ? argv[1] : NULL);
    if (failures) {
        printf("netmsg_reader: %d of %d checks failed\n", failures, checks);
        return 1;
    }
    printf("PASS netmsg_reader (%d checks): netmsg_reader (flags 0) owns HandleReader and netmsg_core (three players) routes through it; with only "
           "netmsg_reader active and with netmsg_core routing a packet of ordinary frames, a throwing handler loses only its own message; a mixed "
           "packet keeps its custom frame in place and numbers a forwarded thrower by its place in the whole packet, on a guest and on the host, and a "
           "forwarded frame's drop line counts only that frame; malformed framing and reader bounds drop the packet unrun; each acquisition failing "
           "in turn, and a throw that still leaves the hook (logNetworkMessages, the isolation unbound), free every GC handle and the native copy the "
           "mixed path took; the site occurs once in the image\n",
           checks);
    return 0;
}
