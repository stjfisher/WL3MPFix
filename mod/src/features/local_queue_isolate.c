/* local_queue_isolate: on the host, each message of UNET's LocalClient queue runs on its own.
 *
 * Base game: everything the server sends the host's own connection (ULocalConnectionToClient's Send overrides) is
 * queued by LocalClient.PostInternalMessage (VA 0x181D57450) on m_InternalMsgs. LocalClient.ProcessInternalMessages
 * (VA 0x181D57520, its only caller LocalClient.Update's tail jump) does tmp = m_InternalMsgs; m_InternalMsgs =
 * m_InternalMsgs2, runs NetworkConnection.InvokeHandler(NetworkMessage) (VA 0x181D69B80) for each message of tmp, and
 * only after the loop sets m_InternalMsgs = tmp, clears it and moves m_InternalMsgs2's messages in. Nothing on that path
 * has an exception handler (the image's unwind data). A handler that throws loses the rest of the frame's batch and leaves
 * both fields on one list; a second throw leaves that list uncleared, so each later frame runs the messages before the
 * thrower again and never reaches one after it.
 *
 * Fix: the hook runs the same loop, with the base game's state handling, and calls InvokeHandler through
 * il2cpp_runtime_invoke, which returns a managed exception instead of unwinding. A throwing message is logged (its type,
 * an Rpc's target, the exception and its stack) and dropped; the rest run and the epilogue runs. Messages a handler queues
 * land on m_InternalMsgs2 and run next frame, as in the base game. A pair already on one list (or a missing second list)
 * gets a fresh second list first. The hook's own checks raise nothing: a missing connection or message drops the rest of
 * the batch, and a buffer too short for its header drops that message, where the base game's NullReferenceException or
 * IndexOutOfRangeException would leave the loop. The other managed calls the loop makes (the free stack, a list growing)
 * can still raise as in the base game; the next frame's repair then puts the lists apart. Only a host has a LocalClient
 * (ClientScene.ConnectLocalServer, from NetworkManager.StartHost), so a guest never reaches the hook. */
#include "../core/framework.h"
#include "../core/il2cpp.h"
#include "handler_throw.h"
#include "ui_api.h"
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#define F(t, p, o) (*(t *)((unsigned char *)(p) + (o)))
#define CLIENT_CONNECTION 0x60u
#define CLIENT_MSGS 0x88u
#define CLIENT_MSGS2 0x90u
#define CLIENT_FREE 0x98u
#define CLIENT_MESSAGE 0xB0u
#define MESSAGE_TYPE 0x10u
#define MESSAGE_CONN 0x18u
#define MESSAGE_READER 0x20u
#define MESSAGE_CHANNEL 0x28u
#define CONN_LAST_TIME 0x70u
#define LIST_ITEMS 0x10u
#define LIST_SIZE 0x18u
#define ARRAY_LENGTH 0x18u
#define ARRAY_DATA 0x20u
#define INVOKE_HANDLER_RVA 0x1D69B80u
#define READER_CTOR_RVA 0x1F6CA90u
#define READER_REPLACE_RVA 0x1F6C9E0u
#define READ_INT16_RVA 0x1F6B730u
#define TIME_RVA 0x299A640u
#define LIST_CTOR_RVA 0x1D896F0u
#define LIST_ADD_RVA 0x2761140u
#define LIST_CLEAR_RVA 0x1D84C90u
#define STACK_PUSH_RVA 0x28A8630u

typedef struct {
    void *buffer;
    int32_t channel, pad;
} queued; /* LocalClient.InternalMsg */

typedef void (*process_fn)(void *, const MethodInfo *);
typedef void (*object_arg_fn)(void *, void *, const MethodInfo *);
typedef int16_t (*read_int16_fn)(void *, const MethodInfo *);
typedef float (*time_fn)(const MethodInfo *);
typedef void (*item_fn)(void *, const queued *, const MethodInfo *);
typedef void (*plain_fn)(void *, const MethodInfo *);
typedef Il2CppObject *(*invoke_fn)(const MethodInfo *, void *, void **, Il2CppObject **);
typedef FieldInfo *(*field_fn)(Il2CppClass *, const char *);
typedef const void *(*field_type_fn)(FieldInfo *);
typedef Il2CppClass *(*class_from_fn)(const void *);

static wl3_feature local_queue_isolate;
static process_fn process_original;
static const MethodInfo *invoke_handler_m, *reader_ctor_m, *reader_replace_m, *read_int16_m, *time_m, *list_ctor_m, *list_add_m, *list_clear_m,
    *stack_push_m;
static object_arg_fn reader_ctor, reader_replace;
static read_int16_fn read_int16;
static time_fn time_now;
static plain_fn list_ctor, list_clear;
static item_fn list_add, stack_push;
static invoke_fn invoke;
static Il2CppClass *reader_class, *list_class;
static wl3_ht_reports reports = {.prefix = "local_queue_isolate",
                                  .rest = "queue",
                                  .count_place = "in the host's local queue",
                                  .details_ending = "the queue is isolated as usual"};
static bool unalias_noted;

static void store(void *owner, size_t offset, void *value) { (void)wl3_store_reference((Il2CppObject *)owner, (void **)((unsigned char *)owner + offset), value); }
static int32_t size_of(void *list) { return F(int32_t, list, LIST_SIZE); }
static queued item_at(void *list, int32_t i) { return ((const queued *)((unsigned char *)F(void *, list, LIST_ITEMS) + ARRAY_DATA))[i]; }
static size_t buffer_length(const queued *q) { return q->buffer ? F(size_t, q->buffer, ARRAY_LENGTH) : 0; }

static void report_throw(const queued *q, unsigned index, unsigned count, Il2CppObject *thrown) {
    wl3_ht_report(&reports, q->buffer ? (const unsigned char *)q->buffer + ARRAY_DATA : NULL, buffer_length(q), "this frame", index, count, q->channel,
                  thrown);
}

static void note_lost(unsigned index, unsigned count) {
    bool last;
    if (!wl3_ht_admit_lost_line(&reports, &last)) return;
    wl3_log("local_queue_isolate: the local client's connection, its shared NetworkMessage or that message's reader was gone at message %u of "
            "%u; that message and the %u after it are dropped (the base game raises a NullReferenceException there) and the lists are put back%s",
            index + 1u, count, count - index - 1u, last ? "; later lines like this are dropped" : "");
}
static void note_short(unsigned index, unsigned count, size_t n) {
    bool last;
    if (!wl3_ht_admit_lost_line(&reports, &last)) return;
    wl3_log("local_queue_isolate: message %u of %u this frame is %zu bytes, short of its %u-byte header (the base game's NetworkReader.ReadInt16 "
            "raises an IndexOutOfRangeException there); it is dropped and the rest of the queue runs%s",
            index + 1u, count, n, WL3_HT_HEADER_BYTES, last ? "; later lines like this are dropped" : "");
}
static void push_free(void *client, const queued *q) {
    void *free_list = F(void *, client, CLIENT_FREE);
    if (free_list) stack_push(free_list, q, stack_push_m);
}

static bool run_one(void *client, void *conn, void *message, const queued *q, unsigned index, unsigned count) {
    void *reader = F(void *, message, MESSAGE_READER), *args[1] = {message};
    Il2CppObject *thrown = NULL;
    if (buffer_length(q) < WL3_HT_HEADER_BYTES) {
        note_short(index, count, buffer_length(q));
        push_free(client, q);
        return true;
    }
    if (!reader) {
        if (!(reader = wl3_object_new(reader_class))) return false;
        reader_ctor(reader, q->buffer, reader_ctor_m);
        store(message, MESSAGE_READER, reader);
    } else
        reader_replace(reader, q->buffer, reader_replace_m);
    (void)read_int16(reader, read_int16_m);
    F(int32_t, message, MESSAGE_CHANNEL) = q->channel;
    store(message, MESSAGE_CONN, conn);
    F(int16_t, message, MESSAGE_TYPE) = read_int16(reader, read_int16_m);
    (void)invoke(invoke_handler_m, conn, args, &thrown);
    if (thrown) report_throw(q, index, count, thrown);
    push_free(client, q);
    if ((conn = F(void *, client, CLIENT_CONNECTION)) != NULL) F(float, conn, CONN_LAST_TIME) = time_now(time_m);
    return true;
}

static void run_batch(void *client, void *batch) {
    void *later = F(void *, client, CLIENT_MSGS2);
    int32_t i;
    store(client, CLIENT_MSGS, later ? later : batch);
    for (i = 0; i < size_of(batch); ++i) {
        void *conn = F(void *, client, CLIENT_CONNECTION), *message = F(void *, client, CLIENT_MESSAGE);
        queued q = item_at(batch, i);
        if (!conn || !message || !run_one(client, conn, message, &q, (unsigned)i, (unsigned)size_of(batch))) {
            note_lost((unsigned)i, (unsigned)size_of(batch));
            break;
        }
    }
    store(client, CLIENT_MSGS, batch);
    list_clear(batch, list_clear_m);
    if (!(later = F(void *, client, CLIENT_MSGS2))) return;
    for (i = 0; i < size_of(later); ++i) {
        queued q = item_at(later, i);
        list_add(F(void *, client, CLIENT_MSGS), &q, list_add_m);
    }
    list_clear(later, list_clear_m);
}

static void unalias(void *client) {
    void *fresh = wl3_object_new(list_class);
    if (fresh) {
        list_ctor(fresh, list_ctor_m);
        store(client, CLIENT_MSGS2, fresh);
    }
    if (unalias_noted) return;
    unalias_noted = true;
    wl3_log(fresh ? "local_queue_isolate: the host's local queue had no second list of its own (both fields on one list, the base game's "
                    "state after a handler threw); it got a fresh one"
                  : "local_queue_isolate: the host's local queue had no second list of its own and no fresh list could be made; it runs on "
                    "the one list, so messages a handler queues run in the same frame");
}

static void process_detour(void *client, const MethodInfo *m) {
    void *batch, *later;
    if (!wl3_feature_active(&local_queue_isolate) || !client) {
        process_original(client, m);
        return;
    }
    wl3_ht_write_due_count(&reports);
    if (!(batch = F(void *, client, CLIENT_MSGS)) || !size_of(batch)) return;
    if ((later = F(void *, client, CLIENT_MSGS2)) == batch || !later) unalias(client);
    run_batch(client, batch);
}

/* hookgen.py 0x1D57520: push rbx; push r12; push r13 (6 stolen, no relative operand); sub rsp,60h; cmp byte [rip+...],0 */
static const unsigned char process_expected[] = {0x40, 0x53, 0x41, 0x54, 0x41, 0x55, 0x48, 0x83, 0xec, 0x60, 0x80, 0x3d, 0xab, 0x73, 0xe9, 0x01};
static const wl3_hook hooks[] = {
    {{"local_queue_isolate.LocalClient.ProcessInternalMessages", 0x1D57520, process_expected, NULL, sizeof(process_expected), NULL, 0}, 6,
     (void *)process_detour, &process_original},
};
static const wl3_offset_check offsets[] = {
    {"UnityEngine.Networking", "NetworkClient", "m_Connection", CLIENT_CONNECTION},
    {"UnityEngine.Networking", "LocalClient", "m_InternalMsgs", CLIENT_MSGS},
    {"UnityEngine.Networking", "LocalClient", "m_InternalMsgs2", CLIENT_MSGS2},
    {"UnityEngine.Networking", "LocalClient", "m_FreeMessages", CLIENT_FREE},
    {"UnityEngine.Networking", "LocalClient", "s_InternalMessage", CLIENT_MESSAGE},
    {"UnityEngine.Networking", "NetworkMessage", "msgType", MESSAGE_TYPE},
    {"UnityEngine.Networking", "NetworkMessage", "conn", MESSAGE_CONN},
    {"UnityEngine.Networking", "NetworkMessage", "reader", MESSAGE_READER},
    {"UnityEngine.Networking", "NetworkMessage", "channelId", MESSAGE_CHANNEL},
    {"UnityEngine.Networking", "NetworkConnection", "lastMessageTime", CONN_LAST_TIME},
};

static Il2CppClass *field_class(Il2CppClass *owner, const char *name) {
    field_fn field = (field_fn)wl3_il2cpp_export("il2cpp_class_get_field_from_name");
    field_type_fn type = (field_type_fn)wl3_il2cpp_export("il2cpp_field_get_type");
    class_from_fn from = (class_from_fn)wl3_il2cpp_export("il2cpp_class_from_type");
    FieldInfo *f = owner && field && type && from ? field(owner, name) : NULL;
    return f ? from(type(f)) : NULL;
}
/* InternalMsg is a value type: IL2CPP may report its offsets with the boxed header, so the check is their distance. */
static bool queued_layout_ok(void) {
    Il2CppClass *c = wl3_class("UnityEngine.Networking", "LocalClient.InternalMsg");
    ptrdiff_t buffer = c ? wl3_field_offset(c, "buffer") : -1, channel = c ? wl3_field_offset(c, "channelId") : -1;
    return buffer >= 0 && channel - buffer == (ptrdiff_t)offsetof(queued, channel);
}
static int post(void) {
    Il2CppClass *client = wl3_class("UnityEngine.Networking", "LocalClient"), *stack_class;
    reader_class = wl3_class("UnityEngine.Networking", "NetworkReader");
    list_class = field_class(client, "m_InternalMsgs");
    stack_class = field_class(client, "m_FreeMessages");
    invoke_handler_m = wl3_ui_method_rva(wl3_class("UnityEngine.Networking", "NetworkConnection"), "InvokeHandler", INVOKE_HANDLER_RVA);
    reader_ctor_m = wl3_ui_method_rva(reader_class, ".ctor", READER_CTOR_RVA);
    reader_replace_m = wl3_ui_method_rva(reader_class, "Replace", READER_REPLACE_RVA);
    read_int16_m = wl3_ui_method_rva(reader_class, "ReadInt16", READ_INT16_RVA);
    time_m = wl3_ui_method_rva(wl3_class("UnityEngine", "Time"), "get_time", TIME_RVA);
    list_ctor_m = wl3_ui_method_rva(list_class, ".ctor", LIST_CTOR_RVA);
    list_add_m = wl3_ui_method_rva(list_class, "Add", LIST_ADD_RVA);
    list_clear_m = wl3_ui_method_rva(list_class, "Clear", LIST_CLEAR_RVA);
    stack_push_m = wl3_ui_method_rva(stack_class, "Push", STACK_PUSH_RVA);
    invoke = (invoke_fn)wl3_il2cpp_export("il2cpp_runtime_invoke");
    if (!client || !reader_class || !invoke_handler_m || !reader_ctor_m || !reader_replace_m || !read_int16_m || !time_m || !list_ctor_m || !list_add_m ||
        !list_clear_m || !stack_push_m || !invoke) {
        wl3_log("local_queue_isolate post_init FAIL: a LocalClient queue method (InvokeHandler, NetworkReader, Time.get_time, List<InternalMsg>, "
                "Stack<InternalMsg> at their RVAs) or il2cpp_runtime_invoke didn't resolve; the host's queue keeps the base game's loop");
        return 0;
    }
    if (!wl3_list_field_layout_ok(client, "m_InternalMsgs") || !wl3_list_field_layout_ok(client, "m_InternalMsgs2") || !queued_layout_ok()) {
        wl3_log("local_queue_isolate post_init FAIL: List<InternalMsg> (_items 0x10, _size 0x18) or InternalMsg (buffer, then channelId 8 bytes on) "
                "isn't laid out as expected; the host's queue keeps the base game's loop");
        return 0;
    }
    reader_ctor = (object_arg_fn)wl3_method_pointer(reader_ctor_m);
    reader_replace = (object_arg_fn)wl3_method_pointer(reader_replace_m);
    read_int16 = (read_int16_fn)wl3_method_pointer(read_int16_m);
    time_now = (time_fn)wl3_method_pointer(time_m);
    list_ctor = (plain_fn)wl3_method_pointer(list_ctor_m);
    list_add = (item_fn)wl3_method_pointer(list_add_m);
    list_clear = (plain_fn)wl3_method_pointer(list_clear_m);
    stack_push = (item_fn)wl3_method_pointer(stack_push_m);
    wl3_ht_bind(&reports);
    wl3_log("local_queue_isolate ready: on the host each message of UNET's local-client queue runs on its own, so a handler that throws "
            "loses only its own message (logged with its type and target)");
    return 1;
}
static const char *const deps[] = {"ui_api"};
static wl3_feature local_queue_isolate = {"local_queue_isolate", 0, NULL, 0, hooks, WL3_COUNT(hooks), offsets, WL3_COUNT(offsets), post, deps,
                                          WL3_COUNT(deps), 0, 0};
WL3_REGISTER(local_queue_isolate);
