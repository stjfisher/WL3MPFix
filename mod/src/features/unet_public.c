#include "unet_public.h"
#include "ui_api.h"
#include <stdbool.h>
#include <string.h>

#define FIELD(type,obj,off) (*(type *)((unsigned char *)(obj)+(off)))
#define MESSAGE_TYPE 0x10
#define MESSAGE_CONNECTION 0x18
#define MESSAGE_READER 0x20
#define READER_BUFFER 0x10
#define BUFFER_ARRAY 0x10
#define BUFFER_POSITION 0x18
#define CONNECTION_ID 0x60
#define CHANNEL_RELIABLE 0x3C
#define CHANNEL_BROKEN 0x3E
#define DELEGATE_METHOD_PTR 0x10
#define DELEGATE_INVOKE_IMPL 0x18
#define DELEGATE_METHOD 0x28
#define ARRAY_LENGTH 0x18
#define ARRAY_DATA 0x20
#define NS "UnityEngine.Networking"

static struct {
    int tried, ok;
    Il2CppClass *server, *manager, *byte_class, *delegate_class;
    const MethodInfo *connections, *connected, *connection, *send, *flush, *server_register, *client_register;
    const MethodInfo *server_unregister, *client_unregister, *server_handlers, *client_handlers, *donor;
    const MethodInfo *(*virtual_of)(void *, const MethodInfo *);
} unet;
static wl3_up_endpoint *endpoints[WL3_UP_ENDPOINTS];
static size_t endpoint_count;

static const struct { const char *ns, *klass; Il2CppClass **slot; } classes[] = {
    {NS, "NetworkServer", &unet.server}, {NS, "NetworkManager", &unet.manager}, {"System", "Byte", &unet.byte_class},
    {NS, "NetworkMessageDelegate", &unet.delegate_class}};
/* RVAs from dump.cs. */
static const struct { const char *klass, *name; DWORD rva; int args; const MethodInfo **slot; const char *optional; } methods[] = {
    {"NetworkServer", "get_connections", 0x1F7E500, 0, &unet.connections, NULL},
    {"NetworkClient", "get_isConnected", 0x1D67F90, 0, &unet.connected, NULL},
    {"NetworkClient", "get_connection", 0x964A40, 0, &unet.connection, NULL},
    {"NetworkConnection", "SendBytes", 0, 3, &unet.send, NULL},
    {"NetworkServer", "RegisterHandler", 0x1F78380, 0, &unet.server_register, NULL},
    {"NetworkClient", "RegisterHandler", 0x1D655F0, 0, &unet.client_register, NULL},
    {"NetworkServer", "get_handlers", 0x1F7E5D0, 0, &unet.server_handlers, NULL},
    {"NetworkClient", "get_handlers", 0x1D67F70, 0, &unet.client_handlers, NULL},
    {"ClientScene", "OnObjectDestroy", 0, 1, &unet.donor, NULL},
    {"ChannelBuffer", "SendInternalBuffer", 0x1D4B6D0, 0, &unet.flush, NULL},
    {"NetworkServer", "UnregisterHandler", 0x1F7DBE0, 0, &unet.server_unregister, "the local vanilla simulation keeps the host's handlers"},
    {"NetworkClient", "UnregisterHandler", 0x1D665C0, 0, &unet.client_unregister, "the local vanilla simulation keeps a guest's handlers"}};
static const struct { const char *ns, *klass, *field; size_t offset; } read_offsets[] = {
    {NS, "NetworkMessage", "msgType", MESSAGE_TYPE}, {NS, "NetworkMessage", "conn", MESSAGE_CONNECTION},
    {NS, "NetworkMessage", "reader", MESSAGE_READER}, {NS, "NetworkReader", "m_buf", READER_BUFFER},
    {NS, "NetBuffer", "m_Buffer", BUFFER_ARRAY}, {NS, "NetBuffer", "m_Pos", BUFFER_POSITION},
    {NS, "NetworkConnection", "connectionId", CONNECTION_ID}, {NS, "ChannelBuffer", "m_IsReliable", CHANNEL_RELIABLE},
    {NS, "ChannelBuffer", "m_IsBroken", CHANNEL_BROKEN}, {"System", "Delegate", "method_ptr", DELEGATE_METHOD_PTR},
    {"System", "Delegate", "invoke_impl", DELEGATE_INVOKE_IMPL}, {"System", "Delegate", "method", DELEGATE_METHOD}};

static int bind_classes(void) {
    size_t i;
    for (i = 0; i < WL3_COUNT(classes); ++i)
        if (!(*classes[i].slot = wl3_class(classes[i].ns, classes[i].klass))) {
            wl3_log("unet_public: class %s.%s not found; two-player mod messages are off", classes[i].ns, classes[i].klass);
            return 0;
        }
    return 1;
}
static int bind_methods(void) {
    size_t i;
    for (i = 0; i < WL3_COUNT(methods); ++i) {
        Il2CppClass *klass = wl3_class(NS, methods[i].klass);
        *methods[i].slot = !klass ? NULL : methods[i].rva ? wl3_ui_method_rva(klass, methods[i].name, methods[i].rva)
                                                          : wl3_method(klass, methods[i].name, methods[i].args);
        if (*methods[i].slot) continue;
        if (methods[i].rva) wl3_log("unet_public: %s.%s not found at RVA 0x%X; %s", methods[i].klass, methods[i].name, (unsigned)methods[i].rva,
                                    methods[i].optional ? methods[i].optional : "two-player mod messages are off");
        else wl3_log("unet_public: %s.%s (%d arguments) not found; %s", methods[i].klass, methods[i].name, methods[i].args,
                     methods[i].optional ? methods[i].optional : "two-player mod messages are off");
        if (!methods[i].optional) return 0;
    }
    return 1;
}
static int offsets_match(void) {
    size_t i;
    for (i = 0; i < WL3_COUNT(read_offsets); ++i) {
        ptrdiff_t got = wl3_field_offset(wl3_class(read_offsets[i].ns, read_offsets[i].klass), read_offsets[i].field);
        if (got >= 0 && (size_t)got == read_offsets[i].offset) continue;
        if (got < 0) wl3_log("unet_public: %s.%s not found (expected at 0x%zX); two-player mod messages are off", read_offsets[i].klass,
                             read_offsets[i].field, read_offsets[i].offset);
        else wl3_log("unet_public: %s.%s is at 0x%zX, not 0x%zX; two-player mod messages are off", read_offsets[i].klass,
                     read_offsets[i].field, (size_t)got, read_offsets[i].offset);
        return 0;
    }
    return 1;
}
static int bind_unet(void) {
    const MethodInfo *donor;
    if (unet.tried) return unet.ok;
    unet.tried = 1;
    if (!bind_classes() || !bind_methods()) return 0;
    unet.virtual_of = (const MethodInfo *(*)(void *, const MethodInfo *))wl3_il2cpp_export("il2cpp_object_get_virtual_method");
    if (!unet.virtual_of) {
        wl3_log("unet_public: il2cpp_object_get_virtual_method not exported; two-player mod messages are off");
        return 0;
    }
    donor = unet.donor;
    /* Each delegate's method is a copy of the donor's MethodInfo, so the donor must be static, non-virtual and take one
     * argument. */
    if (!(FIELD(uint16_t, donor, 0x44) & 0x10) || FIELD(uint16_t, donor, 0x48) != 0xFFFF || FIELD(uint8_t, donor, 0x4A) != 1) {
        wl3_log("unet_public: ClientScene.OnObjectDestroy is not a static non-virtual one-argument method; two-player mod messages are off");
        return 0;
    }
    if (!offsets_match()) return 0;
    unet.ok = 1;
    return 1;
}
static int truth(void *v) { v = wl3_ui_unbox(v); return v && *(bool *)v; }
int wl3_up_is_host(void) { bool v = false; return unet.server && wl3_static_get(unet.server, "s_Active", &v) && v; }
static void *client(void) { void *m = NULL; return unet.manager && wl3_static_get(unet.manager, "singleton", &m) && m ? wl3_ui_get(m, "client") : NULL; }
void *wl3_up_upstream(void) {
    void *c = wl3_up_is_host() ? NULL : client();
    return c && truth(wl3_ui_invoke(unet.connected, c, NULL)) ? wl3_ui_invoke(unet.connection, c, NULL) : NULL;
}
int wl3_up_connection_id(void *connection) { return connection ? FIELD(int, connection, CONNECTION_ID) : -1; }
static void *connections(void) { return unet.ok ? wl3_ui_invoke(unet.connections, NULL, NULL) : NULL; }
/* NetworkServer.connections is a ReadOnlyCollection<NetworkConnection>, so not own_count/own_item: those read it as
 * zero connections. An unreadable count fails closed (t51-mod-options-D20). */
static int connection_count(void *all) {
    void *v = all ? wl3_ui_unbox(wl3_ui_call(all, "get_Count", 0, NULL)) : NULL;
    int n;
    if (!v) return -1;
    n = *(int *)v;
    return n >= 0 && n <= 64 ? n : -1;
}
int wl3_up_guest_member(void *connection) {
    void *all = connections();
    int i, n = connection_count(all);
    for (i = 0; i < n; ++i)
        if (wl3_ui_item(all, i) == connection) return connection && wl3_up_connection_id(connection) > 0;
    return 0;
}
int wl3_up_each_guest(int (*fn)(void *connection, void *context), void *context) {
    void *all = connections(), *connection;
    uint32_t root;
    int i, n = connection_count(all), hits = 0;
    if (n < 0 || !(root = wl3_gc_handle(all, 0))) return -1;
    for (i = n - 1; i >= 0; --i) {
        all = wl3_gc_target(root);
        if (i >= connection_count(all) || !(connection = wl3_ui_item(all, i)) || wl3_up_connection_id(connection) <= 0) continue;
        hits += fn(connection, context) != 0;
    }
    wl3_gc_free(root);
    return hits;
}
static wl3_up_from sender_of(void *connection) {
    int host = wl3_up_is_host();
    return wl3_up_sender(host, host && wl3_up_guest_member(connection), !host && connection && connection == wl3_up_upstream());
}

static void deliver(wl3_up_endpoint *ep, void *message) {
    unsigned char copy[WL3_UP_MAX_RECEIVE];
    void *connection, *reader, *buffer, *array;
    size_t len = 0;
    int span;
    if (!message || ep->collision || wl3_max_players() >= 3) return;
    connection = FIELD(void *, message, MESSAGE_CONNECTION);
    reader = FIELD(void *, message, MESSAGE_READER);
    buffer = reader ? FIELD(void *, reader, READER_BUFFER) : NULL;
    array = buffer ? FIELD(void *, buffer, BUFFER_ARRAY) : NULL;
    if (!array) return;
    span = wl3_up_payload_span(FIELD(size_t, array, ARRAY_LENGTH), FIELD(uint32_t, buffer, BUFFER_POSITION), ep->max_payload, &len);
    if (span < 0) return;
    if (span) memcpy(copy, (unsigned char *)array + ARRAY_DATA + FIELD(uint32_t, buffer, BUFFER_POSITION), len);
    ep->receive(connection, FIELD(uint16_t, message, MESSAGE_TYPE), sender_of(connection), span ? copy : NULL, len);
}
/* Every endpoint's delegate target: NetworkMessageDelegate.Invoke (0x1809903F0) calls method_ptr(message, method), and
 * method is the endpoint's own copy. */
static void receive(void *message, const MethodInfo *method) {
    size_t i;
    for (i = 0; i < endpoint_count; ++i)
        if ((const MethodInfo *)endpoints[i]->method == method) { deliver(endpoints[i], message); return; }
}
static int refuse(const wl3_up_endpoint *ep, const char *why) {
    wl3_log("unet_public: endpoint %s %s; its two-player messages are off", ep->method_name ? ep->method_name : "(unnamed)", why);
    return 0;
}
int wl3_up_init(wl3_up_endpoint *ep) {
    void *d;
    if (!ep) return 0;
    if (ep->delegate) return 1;
    if (!bind_unet()) return 0;
    if (!ep->method_name || !ep->receive) return refuse(ep, "has no method name or receive function");
    if (ep->max_payload > WL3_UP_MAX_RECEIVE || ep->host_count > WL3_UP_MAX_TYPES || ep->guest_count > WL3_UP_MAX_TYPES)
        return refuse(ep, "asks for more than WL3_UP_MAX_RECEIVE bytes or WL3_UP_MAX_TYPES types");
    if (endpoint_count >= WL3_UP_ENDPOINTS) return refuse(ep, "is past WL3_UP_ENDPOINTS");
    memcpy(ep->method, unet.donor, sizeof(ep->method));
    FIELD(void *, ep->method, 0) = (void *)receive;
    FIELD(const char *, ep->method, 0x10) = ep->method_name;
    if (!(d = wl3_object_new(unet.delegate_class))) return refuse(ep, "got no NetworkMessageDelegate");
    FIELD(void *, d, DELEGATE_METHOD_PTR) = (void *)receive;
    FIELD(void *, d, DELEGATE_INVOKE_IMPL) = (void *)receive;
    FIELD(void *, d, DELEGATE_METHOD) = ep->method;
    if (!(ep->delegate = wl3_gc_handle(d, 0))) return refuse(ep, "got no GC handle for its delegate");
    endpoints[endpoint_count++] = ep;
    return 1;
}

static void *handler_table(int on_server, void *c) { return wl3_ui_invoke(on_server ? unet.server_handlers : unet.client_handlers, c, NULL); }
static int table_has(void *table, uint16_t id, void **holder) {
    void *a[1];
    a[0] = &id;
    if (!truth(wl3_ui_call(table, "ContainsKey", 1, a))) return 0;
    if (holder) *holder = wl3_ui_call(table, "get_Item", 1, a);
    return 1;
}
static void register_missing(int on_server, void *c, const uint16_t *ids, const int *present, size_t n, void *delegate) {
    void *a[2];
    size_t i;
    for (i = 0; i < n; ++i) {
        if (present[i]) continue;
        a[0] = (void *)&ids[i];
        a[1] = delegate;
        wl3_ui_invoke(on_server ? unet.server_register : unet.client_register, c, a);
    }
}
wl3_up_reg_result wl3_up_register(wl3_up_endpoint *ep) {
    wl3_up_reg_result r = {WL3_UP_REG_NONE, 0, 0, 0};
    int present[WL3_UP_MAX_TYPES], ours[WL3_UP_MAX_TYPES];
    const uint16_t *ids;
    void *c = NULL, *table, *delegate, *holder;
    size_t i, n, foreign = 0;
    if (!ep || !ep->delegate || !unet.ok) return r;
    r.on_server = wl3_up_is_host();
    if (ep->collision) r.verdict = WL3_UP_REG_OFF;
    if (!r.on_server) {
        if (!(c = client())) return r;
        if (!ep->client || wl3_gc_target(ep->client) != c) {
            if (ep->client) wl3_gc_free(ep->client);
            ep->client = wl3_gc_handle(c, 0);
            r.new_client = 1;
        }
    }
    if (!(table = handler_table(r.on_server, c))) return r;
    ids = r.on_server ? ep->host_types : ep->guest_types;
    n = r.on_server ? ep->host_count : ep->guest_count;
    delegate = wl3_gc_target(ep->delegate);
    for (i = 0; i < n; ++i) {
        holder = NULL;
        present[i] = table_has(table, ids[i], &holder);
        ours[i] = present[i] && holder == delegate;
    }
    switch (wl3_up_reg_step(ep->collision, ep->consumes_after_collision, wl3_up_table_ids(present, ours, n, &foreign))) {
    case WL3_UP_STEP_STAY_OFF:
        return r;
    case WL3_UP_STEP_REGISTER_SILENTLY:
        register_missing(r.on_server, c, ids, present, n, delegate);
        return r;
    case WL3_UP_STEP_COLLIDE:
        ep->collision = 1;
        r.verdict = WL3_UP_REG_COLLISION;
        r.collided = ids[foreign];
        return r;
    case WL3_UP_STEP_OK:
        r.verdict = WL3_UP_REG_OK;
        return r;
    case WL3_UP_STEP_REGISTER:
        break;
    }
    register_missing(r.on_server, c, ids, present, n, delegate);
    r.verdict = WL3_UP_REG_ADDED;
    for (i = 0; i < n; ++i)
        if (!table_has(table, ids[i], NULL)) r.verdict = WL3_UP_REG_FAILED;
    return r;
}
void wl3_up_unregister(wl3_up_endpoint *ep) {
    int on_server;
    const MethodInfo *remove;
    void *c, *table, *holder, *a[1];
    const uint16_t *ids;
    size_t i, n;
    if (!ep || !unet.ok) return;
    on_server = wl3_up_is_host();
    if (!(remove = on_server ? unet.server_unregister : unet.client_unregister)) return;
    c = on_server ? NULL : client();
    table = on_server || c ? handler_table(on_server, c) : NULL;
    ids = on_server ? ep->host_types : ep->guest_types;
    n = on_server ? ep->host_count : ep->guest_count;
    for (i = 0; table && i < n; ++i) {
        holder = NULL;
        if (!table_has(table, ids[i], &holder) || holder != wl3_gc_target(ep->delegate)) continue;
        a[0] = (void *)&ids[i];
        wl3_ui_invoke(remove, c, a);
    }
    if (ep->client) wl3_gc_free(ep->client);
    ep->client = 0;
}
int wl3_up_collided(const wl3_up_endpoint *ep) { return ep && ep->collision; }

static void *clear_channel(void *connection) {
    void *channels = wl3_ui_get(connection, "m_Channels"), *channel = NULL, *pending;
    wl3_up_channel_facts facts = {0, 0, 0, -1};
    if (channels && FIELD(size_t, channels, ARRAY_LENGTH)) channel = FIELD(void *, channels, ARRAY_DATA);
    if (channel) {
        facts.present = 1;
        facts.reliable = FIELD(bool, channel, CHANNEL_RELIABLE);
        facts.broken = FIELD(bool, channel, CHANNEL_BROKEN);
        pending = wl3_ui_unbox(wl3_ui_call(wl3_ui_get(channel, "m_PendingPackets"), "get_Count", 0, NULL));
        if (pending) facts.pending = *(int *)pending;
    }
    return wl3_up_channel_clear(facts) ? channel : NULL;
}
int wl3_up_send(void *connection, uint16_t type, const void *payload, size_t len, int isolate, wl3_up_sent *sent) {
    void *channel = NULL, *bytes, *args[3];
    uint32_t connection_root, bytes_root;
    int length, zero = 0, ok;
    if (sent) { sent->flushed = 0; sent->channel = NULL; }
    if (!unet.ok || !connection || len > WL3_UP_MAX_SEND || (len && !payload)) return 0;
    if (isolate && !(channel = clear_channel(connection))) return -1;
    if (!(connection_root = wl3_gc_handle(connection, 0))) return 0;
    bytes = wl3_array_new(unet.byte_class, len + 4);
    if (!bytes || !(bytes_root = wl3_gc_handle(bytes, 0))) { wl3_gc_free(connection_root); return 0; }
    (void)wl3_up_frame((unsigned char *)bytes + ARRAY_DATA, len + 4, type, (const unsigned char *)payload, len);
    length = (int)len + 4;
    args[0] = bytes; args[1] = &length; args[2] = &zero;
    connection = wl3_gc_target(connection_root);
    ok = truth(wl3_ui_invoke(unet.virtual_of(connection, unet.send), connection, args));
    if (ok && isolate) {
        int flushed = truth(wl3_ui_invoke(unet.flush, channel, NULL));
        if (sent) { sent->flushed = flushed; sent->channel = channel; }
    }
    wl3_gc_free(bytes_root);
    wl3_gc_free(connection_root);
    return ok;
}

int wl3_up_peer_index(const wl3_up_peers *peers, void *connection) {
    int k;
    for (k = 0; connection && k < WL3_UP_PEERS; ++k)
        if (peers->slot[k].root && wl3_gc_target(peers->slot[k].root) == connection && peers->slot[k].id == wl3_up_connection_id(connection)) return k;
    return -1;
}
int wl3_up_peer_add(wl3_up_peers *peers, void *connection) {
    int k;
    if (!connection) return -1;
    if (wl3_up_peer_index(peers, connection) >= 0) return 0;
    for (k = 0; k < WL3_UP_PEERS; ++k)
        if (!peers->slot[k].root) {
            if (!(peers->slot[k].root = wl3_gc_handle(connection, 0))) return -1;
            peers->slot[k].id = wl3_up_connection_id(connection);
            return 1;
        }
    return -1;
}
int wl3_up_peers_prune(wl3_up_peers *peers, int *dropped_ids, int capacity) {
    int k, n = 0, host = wl3_up_is_host();
    for (k = 0; k < WL3_UP_PEERS; ++k) {
        void *connection;
        if (!peers->slot[k].root) continue;
        connection = wl3_gc_target(peers->slot[k].root);
        if ((host ? wl3_up_guest_member(connection) : connection && connection == wl3_up_upstream()) &&
            wl3_up_connection_id(connection) == peers->slot[k].id) continue;
        if (dropped_ids && n < capacity) dropped_ids[n] = peers->slot[k].id;
        ++n;
        wl3_gc_free(peers->slot[k].root);
        peers->slot[k].root = 0;
        peers->slot[k].id = 0;
    }
    return n;
}
void wl3_up_peers_clear(wl3_up_peers *peers) {
    int k;
    for (k = 0; k < WL3_UP_PEERS; ++k) {
        if (peers->slot[k].root) wl3_gc_free(peers->slot[k].root);
        peers->slot[k].root = 0;
        peers->slot[k].id = 0;
    }
}
int wl3_up_peers_count(const wl3_up_peers *peers) {
    int k, n = 0;
    for (k = 0; k < WL3_UP_PEERS; ++k) n += peers->slot[k].root != 0;
    return n;
}
