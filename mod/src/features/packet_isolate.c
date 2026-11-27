/* packet_isolate: each message of a received packet runs on its own, on a guest (the host's packets) and on the host
 * (each guest's packets), in every player count.
 *
 * Base game: HandleReader (VA 0x181D69200) loops while the reader's position is below receivedSize: ReadInt16
 * (VA 0x181F6B730) for the size and again for msgType, ReadBytes(size) (VA 0x181F6B0B0), a NetworkReader over those bytes
 * (VA 0x181F6CA90), a Debug.Log of them when the connection's logNetworkMessages is set, then m_MessageHandlersDict's
 * ContainsKey (VA 0x18225A0D0) and get_Item (VA 0x182820D60); a type with no entry, or a null one, ends the packet with
 * LogFilter.logError's "Unknown message ID". Otherwise m_NetMsg gets msgType, reader, conn and channelId, the delegate's
 * Invoke (VA 0x1809903F0) runs with it, and lastMessageTime takes Time.time (VA 0x18299A640). Nothing on the way up to
 * NetworkIdentity.UNetStaticUpdate has an exception handler (the image's unwind data), so a handler that throws loses
 * every message after it in the packet.
 *
 * Fix: the same steps in the same order, with the delegate's Invoke run through il2cpp_runtime_invoke, which returns a
 * managed exception instead of unwinding; the thrower is logged and the rest of the packet runs. The table lookups come
 * before the reads (they only read the table), so that at the two steps the base loop takes in code of its own, a type
 * with no handler and logNetworkMessages, the base loop gets the rest of the packet from that message's start. The
 * managed calls the loop makes directly (the reads, the reader's allocation) can still raise as they do in the base
 * game. */
#include "packet_isolate.h"
#include "../core/framework.h"
#include "handler_throw.h"
#include "ui_api.h"
#include <stdio.h>
#include <string.h>

#define F(t, p, o) (*(t *)((unsigned char *)(p) + (o)))
#define READER_BUF 0x10u
#define BUF_BYTES 0x10u
#define BUF_POS 0x18u
#define ARRAY_LENGTH 0x18u
#define ARRAY_DATA 0x20u
#define CONN_NETMSG 0x20u
#define CONN_HANDLERS 0x38u
#define CONN_ID 0x60u
#define CONN_LAST_TIME 0x70u
#define CONN_LOG_MESSAGES 0x74u
#define MESSAGE_TYPE 0x10u
#define MESSAGE_CONN 0x18u
#define MESSAGE_READER 0x20u
#define MESSAGE_CHANNEL 0x28u
#define READ_INT16_RVA 0x1F6B730u
#define READ_BYTES_RVA 0x1F6B0B0u
#define READER_CTOR_RVA 0x1F6CA90u
#define CONTAINS_KEY_RVA 0x225A0D0u
#define GET_ITEM_RVA 0x2820D60u
#define DELEGATE_INVOKE_RVA 0x9903F0u
#define TIME_RVA 0x299A640u

typedef int16_t (*read_int16_fn)(void *, const MethodInfo *);
typedef void *(*read_bytes_fn)(void *, int32_t, const MethodInfo *);
typedef void (*reader_ctor_fn)(void *, void *, const MethodInfo *);
typedef bool (*contains_fn)(void *, int16_t, const MethodInfo *);
typedef void *(*item_fn)(void *, int16_t, const MethodInfo *);
typedef float (*time_fn)(const MethodInfo *);
typedef Il2CppObject *(*invoke_fn)(const MethodInfo *, void *, void **, Il2CppObject **);
typedef Il2CppObject *(*object_new_fn)(Il2CppClass *);
typedef void (*set_field_fn)(Il2CppObject *, void **, void *);
typedef void (*static_get_fn)(FieldInfo *, void *);
typedef void (*class_init_fn)(Il2CppClass *);
typedef FieldInfo *(*field_fn)(Il2CppClass *, const char *);
typedef const void *(*field_type_fn)(FieldInfo *);
typedef Il2CppClass *(*class_from_fn)(const void *);

static const MethodInfo *read_int16_m, *read_bytes_m, *reader_ctor_m, *contains_m, *item_m, *delegate_invoke_m, *time_m;
static read_int16_fn read_int16;
static read_bytes_fn read_bytes;
static reader_ctor_fn reader_ctor;
static contains_fn contains;
static item_fn item;
static time_fn time_now;
static invoke_fn invoke;
static object_new_fn object_new;
static set_field_fn set_field;
static static_get_fn static_get;
static class_init_fn class_init;
static Il2CppClass *reader_class, *table_class, *server_class;
static FieldInfo *server_active;
static wl3_pi_policy policy = WL3_PI_POLICY;
static wl3_ht_reports reports = {.prefix = "packet_isolate",
                                  .rest = "packet",
                                  .count_place = "in packets this PC received",
                                  .details_ending = "received packets are isolated as usual"};
typedef enum { UNISOLATED_LOGGING, UNISOLATED_TABLE_CLASS, UNISOLATED_CAUSES } unisolated_cause;
static bool unisolated_noted[UNISOLATED_CAUSES];
static bool bound;

typedef struct {
    void *conn, *reader;
    int received, channel;
    const MethodInfo *method;
    wl3_pi_reader_fn original;
    wl3_pi_sender sender;
    unsigned number, total;
} packet;
typedef struct {
    const unsigned char *at;
    size_t avail;
    int64_t remaining;
} position;

static void store(void *owner, size_t offset, void *value) { set_field((Il2CppObject *)owner, (void **)((unsigned char *)owner + offset), value); }

static bool read_position(const packet *p, position *out) {
    void *buf = F(void *, p->reader, READER_BUF), *bytes = buf ? F(void *, buf, BUF_BYTES) : NULL;
    uint32_t pos;
    size_t length;
    if (!bytes) return false;
    pos = F(uint32_t, buf, BUF_POS);
    length = F(size_t, bytes, ARRAY_LENGTH);
    out->at = pos <= length ? (const unsigned char *)bytes + ARRAY_DATA + pos : NULL;
    out->avail = pos <= length ? length - pos : 0;
    out->remaining = (int64_t)p->received - (int64_t)pos;
    return true;
}
static wl3_pi_sender sender_of(void) {
    unsigned char active = 0;
    class_init(server_class);
    static_get(server_active, &active);
    return active ? WL3_PI_FROM_GUEST : WL3_PI_FROM_HOST;
}
static void batch_text(const packet *p, char *out, size_t cap) {
    if (p->sender == WL3_PI_FROM_HOST)
        snprintf(out, cap, "in a packet from the host");
    else
        snprintf(out, cap, "in a packet from guest connection %d", F(int32_t, p->conn, CONN_ID));
}

static void after_text(const position *at, char *out, size_t cap) {
    unsigned after = wl3_pi_count(at->at, at->avail, at->remaining) - 1u;
    if (after)
        snprintf(out, cap, " with the %u after it", after);
    else
        out[0] = 0;
}

static void note_lost(const packet *p, const position *at, const char *why, const char *base_exception) {
    char batch[64], after[40];
    bool last;
    if (!wl3_ht_admit_lost_line(&reports, &last)) return;
    batch_text(p, batch, sizeof(batch));
    after_text(at, after, sizeof(after));
    wl3_log("packet_isolate: message %u of %u %s is dropped%s, as %s (the base game raises %s there)%s", p->number, p->total, batch, after, why,
            base_exception, last ? "; later lines like this are dropped" : "");
}
static void note_no_buffer(const packet *p) {
    char batch[64];
    bool last;
    if (!wl3_ht_admit_lost_line(&reports, &last)) return;
    batch_text(p, batch, sizeof(batch));
    wl3_log("packet_isolate: the reader at message %u of %u %s has no buffer, so nothing more is read from it (the base game raises a "
            "NullReferenceException there)%s",
            p->number, p->total, batch, last ? "; later lines like this are dropped" : "");
}
static void note_past_buffer(const packet *p, const position *at, const char *need) {
    char batch[64];
    bool last;
    if (!wl3_ht_admit_lost_line(&reports, &last)) return;
    batch_text(p, batch, sizeof(batch));
    wl3_log("packet_isolate: message %u of %u %s runs past the end of its reader's buffer (%zu bytes left there, %s); it is dropped, and nothing "
            "can be read after it (the base game's NetworkReader raises an IndexOutOfRangeException there)%s",
            p->number, p->total, batch, at->avail, need, last ? "; later lines like this are dropped" : "");
}

static void hand_over(const packet *p) { p->original(p->conn, p->reader, p->received, p->channel, p->method); }
static void hand_over_unisolated(const packet *p, const position *at, unisolated_cause cause) {
    static const char *const why[UNISOLATED_CAUSES] = {
        "its connection's logNetworkMessages is set (the base loop writes each message it reads to Unity's log)",
        "its connection's handler table is of another class than the one whose ContainsKey and get_Item the loop binds"};
    if (!unisolated_noted[cause]) {
        char batch[64], after[40];
        unisolated_noted[cause] = true;
        batch_text(p, batch, sizeof(batch));
        after_text(at, after, sizeof(after));
        wl3_log("packet_isolate: message %u of %u %s goes to the base game's loop%s, unisolated, as %s; later hand-overs for this reason aren't "
                "written",
                p->number, p->total, batch, after, why[cause]);
    }
    hand_over(p);
}

static void *handler_for(void *table, int16_t type) { return contains(table, type, contains_m) ? item(table, type, item_m) : NULL; }

static bool run_one(packet *p, const position *at, const wl3_pi_step *s) {
    unsigned char head[WL3_HT_KEY_BYTES];
    size_t head_n = WL3_HT_HEADER_BYTES + (size_t)s->size < sizeof(head) ? WL3_HT_HEADER_BYTES + (size_t)s->size : sizeof(head);
    void *table = F(void *, p->conn, CONN_HANDLERS), *handler, *bytes, *message_reader, *message, *args[1];
    Il2CppObject *thrown = NULL;
    if (F(bool, p->conn, CONN_LOG_MESSAGES)) {
        hand_over_unisolated(p, at, UNISOLATED_LOGGING);
        return false;
    }
    if (!table) {
        note_lost(p, at, "the connection has no handler table", "a NullReferenceException");
        return false;
    }
    if (*(Il2CppClass **)table != table_class) {
        hand_over_unisolated(p, at, UNISOLATED_TABLE_CLASS);
        return false;
    }
    if (!(handler = handler_for(table, s->type))) {
        hand_over(p);
        return false;
    }
    memcpy(head, at->at, head_n);
    (void)read_int16(p->reader, read_int16_m);
    (void)read_int16(p->reader, read_int16_m);
    bytes = read_bytes(p->reader, s->size, read_bytes_m);
    if (!(message_reader = object_new(reader_class))) {
        note_lost(p, at, "no NetworkReader could be made for it", "an OutOfMemoryException");
        return false;
    }
    reader_ctor(message_reader, bytes, reader_ctor_m);
    if (!(message = F(void *, p->conn, CONN_NETMSG))) {
        note_lost(p, at, "the connection has no NetworkMessage", "a NullReferenceException");
        return false;
    }
    F(int16_t, message, MESSAGE_TYPE) = s->type;
    store(message, MESSAGE_READER, message_reader);
    store(message, MESSAGE_CONN, p->conn);
    F(int32_t, message, MESSAGE_CHANNEL) = p->channel;
    args[0] = message;
    (void)invoke(delegate_invoke_m, handler, args, &thrown);
    if (thrown) {
        char batch[64];
        batch_text(p, batch, sizeof(batch));
        wl3_ht_report(&reports, head, head_n, batch, p->number - 1u, p->total, p->channel, thrown);
    }
    F(float, p->conn, CONN_LAST_TIME) = time_now(time_m);
    return true;
}

static void run(packet *p) {
    for (;; ++p->number) {
        position at;
        wl3_pi_step s;
        char need[64];
        if (!read_position(p, &at)) {
            note_no_buffer(p);
            return;
        }
        s = wl3_pi_next(at.at, at.avail, at.remaining);
        switch (s.kind) {
        case WL3_PI_DONE: return;
        case WL3_PI_SHORT_HEADER:
            snprintf(need, sizeof(need), "short of its %u-byte header", WL3_HT_HEADER_BYTES);
            note_past_buffer(p, &at, need);
            return;
        case WL3_PI_PAYLOAD_PAST_BUFFER:
            snprintf(need, sizeof(need), "and its header gives %u bytes after it", (unsigned)s.size);
            note_past_buffer(p, &at, need);
            return;
        case WL3_PI_MESSAGE:
            if (!run_one(p, &at, &s)) return;
            break;
        }
    }
}

static bool isolates(packet *p) {
    if (!bound || !p->conn || !p->reader) return false;
    p->sender = sender_of();
    return wl3_pi_isolates(&policy, p->sender);
}

void wl3_packet_isolate_read(void *conn, void *reader, int received, int channel, const MethodInfo *method, wl3_pi_reader_fn original,
                             unsigned number, unsigned total) {
    packet p = {conn, reader, received, channel, method, original, WL3_PI_FROM_HOST, number, total};
    position at;
    if (!isolates(&p)) {
        original(conn, reader, received, channel, method);
        return;
    }
    wl3_ht_write_due_count(&reports);
    if (total == WL3_PI_COUNT_IN_READER) p.total = number - 1u + (read_position(&p, &at) ? wl3_pi_count(at.at, at.avail, at.remaining) : 1u);
    run(&p);
}

bool wl3_packet_isolate_bound(void) { return bound; }

static Il2CppClass *field_class(Il2CppClass *owner, const char *name) {
    field_fn field = (field_fn)wl3_il2cpp_export("il2cpp_class_get_field_from_name");
    field_type_fn type = (field_type_fn)wl3_il2cpp_export("il2cpp_field_get_type");
    class_from_fn from = (class_from_fn)wl3_il2cpp_export("il2cpp_class_from_type");
    FieldInfo *f = owner && field && type && from ? field(owner, name) : NULL;
    return f ? from(type(f)) : NULL;
}
static const wl3_offset_check offsets[] = {
    {"UnityEngine.Networking", "NetworkReader", "m_buf", READER_BUF},
    {"UnityEngine.Networking", "NetBuffer", "m_Buffer", BUF_BYTES},
    {"UnityEngine.Networking", "NetBuffer", "m_Pos", BUF_POS},
    {"UnityEngine.Networking", "NetworkConnection", "m_NetMsg", CONN_NETMSG},
    {"UnityEngine.Networking", "NetworkConnection", "m_MessageHandlersDict", CONN_HANDLERS},
    {"UnityEngine.Networking", "NetworkConnection", "connectionId", CONN_ID},
    {"UnityEngine.Networking", "NetworkConnection", "lastMessageTime", CONN_LAST_TIME},
    {"UnityEngine.Networking", "NetworkConnection", "logNetworkMessages", CONN_LOG_MESSAGES},
    {"UnityEngine.Networking", "NetworkMessage", "msgType", MESSAGE_TYPE},
    {"UnityEngine.Networking", "NetworkMessage", "conn", MESSAGE_CONN},
    {"UnityEngine.Networking", "NetworkMessage", "reader", MESSAGE_READER},
    {"UnityEngine.Networking", "NetworkMessage", "channelId", MESSAGE_CHANNEL},
};
/* il2cpp_runtime_invoke calls a method through its MethodInfo's invoker_method, the field after methodPointer. */
static bool has_invoker(const MethodInfo *m) { return m && ((void *const *)m)[1]; }
int wl3_packet_isolate_bind(void) {
    Il2CppClass *conn_class = wl3_class("UnityEngine.Networking", "NetworkConnection");
    bound = false;
    reader_class = wl3_class("UnityEngine.Networking", "NetworkReader");
    server_class = wl3_class("UnityEngine.Networking", "NetworkServer");
    table_class = field_class(conn_class, "m_MessageHandlersDict");
    server_active = server_class ? wl3_static_field(server_class, "s_Active") : NULL;
    read_int16_m = wl3_ui_method_rva(reader_class, "ReadInt16", READ_INT16_RVA);
    read_bytes_m = wl3_ui_method_rva(reader_class, "ReadBytes", READ_BYTES_RVA);
    reader_ctor_m = wl3_ui_method_rva(reader_class, ".ctor", READER_CTOR_RVA);
    contains_m = wl3_ui_method_rva(table_class, "ContainsKey", CONTAINS_KEY_RVA);
    item_m = wl3_ui_method_rva(table_class, "get_Item", GET_ITEM_RVA);
    delegate_invoke_m = wl3_ui_method_rva(wl3_class("UnityEngine.Networking", "NetworkMessageDelegate"), "Invoke", DELEGATE_INVOKE_RVA);
    time_m = wl3_ui_method_rva(wl3_class("UnityEngine", "Time"), "get_time", TIME_RVA);
    invoke = (invoke_fn)wl3_il2cpp_export("il2cpp_runtime_invoke");
    object_new = (object_new_fn)wl3_il2cpp_export("il2cpp_object_new");
    set_field = (set_field_fn)wl3_il2cpp_export("il2cpp_gc_wbarrier_set_field");
    static_get = (static_get_fn)wl3_il2cpp_export("il2cpp_field_static_get_value");
    class_init = (class_init_fn)wl3_il2cpp_export("il2cpp_runtime_class_init");
    if (!reader_class || !server_active || !read_int16_m || !read_bytes_m || !reader_ctor_m || !contains_m || !item_m || !has_invoker(delegate_invoke_m) ||
        !time_m || !invoke || !object_new || !set_field || !static_get || !class_init) {
        wl3_log("packet_isolate post_init FAIL: a HandleReader step (NetworkReader.ReadInt16, ReadBytes, .ctor, the handler table's ContainsKey and "
                "get_Item, NetworkMessageDelegate.Invoke and its invoker, Time.get_time at their RVAs, NetworkServer.s_Active) or an IL2CPP export the "
                "loop calls (il2cpp_runtime_invoke, object_new, gc_wbarrier_set_field, field_static_get_value, runtime_class_init) didn't resolve; "
                "received packets keep the base game's loop");
        return 0;
    }
    if (!wl3_check_offsets(offsets, WL3_COUNT(offsets))) {
        wl3_log("packet_isolate post_init FAIL: a NetworkReader, NetBuffer, NetworkConnection or NetworkMessage field isn't where HandleReader reads it; "
                "received packets keep the base game's loop");
        return 0;
    }
    read_int16 = (read_int16_fn)wl3_method_pointer(read_int16_m);
    read_bytes = (read_bytes_fn)wl3_method_pointer(read_bytes_m);
    reader_ctor = (reader_ctor_fn)wl3_method_pointer(reader_ctor_m);
    contains = (contains_fn)wl3_method_pointer(contains_m);
    item = (item_fn)wl3_method_pointer(item_m);
    time_now = (time_fn)wl3_method_pointer(time_m);
    wl3_ht_bind(&reports);
    bound = true;
    wl3_log("packet_isolate ready: each message of a received packet runs on its own (a guest reading the host's packets: %s; the host reading each "
            "guest's: %s), so a handler that throws loses only its own message (logged with its type and target)",
            policy.from_host ? "on" : "off", policy.from_guests ? "on" : "off");
    return 1;
}
