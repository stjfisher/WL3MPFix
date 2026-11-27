/* pos_sync's Mob.OnWarpToLocation detour with a recording original and a registered warp observer: the observer gets
 * the warped mob once, after the game's handler, and nothing while pos_sync is inactive or with no observer. Every game
 * call is a stand-in; with no transport pos_sync's own warp handling returns at once. */
#include "../src/features/pos_sync.c"
#include <stdio.h>
#include <stdlib.h>

static const char *scenario;
static int checks, failures;
#define CHECK(expr)                                                                                                       \
    do {                                                                                                                  \
        ++checks;                                                                                                         \
        if (!(expr)) {                                                                                                    \
            printf("FAIL pos_sync_runtime %s: %s (line %d)\n", scenario, #expr, __LINE__);                                \
            ++failures;                                                                                                   \
        }                                                                                                                 \
    } while (0)

/* ---- stand-ins ---- */
static bool sync_on = true;
int wl3_feature_active(const wl3_feature *f) { return f == &pos_sync && sync_on; }
int wl3_max_players(void) { return 3; }
int wl3_local_faction(void) { return 1; }
void wl3_log(const char *fmt, ...) { (void)fmt; }
void wl3_debug(const char *fmt, ...) { (void)fmt; }
Il2CppClass *wl3_class(const char *ns, const char *name) {
    (void)ns;
    (void)name;
    return NULL;
}
const MethodInfo *wl3_method(Il2CppClass *k, const char *name, int argc) {
    (void)k;
    (void)name;
    (void)argc;
    return NULL;
}
void *wl3_method_pointer(const MethodInfo *m) { return (void *)m; }
void *wl3_rva(DWORD rva) { return (void *)(uintptr_t)rva; }
int wl3_static_get(Il2CppClass *k, const char *name, void *out) {
    (void)k;
    (void)name;
    (void)out;
    return 0;
}
int wl3_netmsg_register(uint16_t type, wl3_netmsg_handler h, unsigned flags) {
    (void)type;
    (void)h;
    (void)flags;
    return 0;
}
int wl3_netmsg_broadcast_to_clients(uint16_t type, const void *payload, size_t len, void *except) {
    (void)type;
    (void)payload;
    (void)len;
    (void)except;
    return -1;
}
int wl3_netmsg_send(void *connection, uint16_t type, const void *payload, size_t len) {
    (void)connection;
    (void)type;
    (void)payload;
    (void)len;
    return 0;
}
int wl3_netmsg_send_to_server(uint16_t type, const void *payload, size_t len) {
    (void)type;
    (void)payload;
    (void)len;
    return 0;
}
int wl3_netmsg_sender_faction(void *connection) {
    (void)connection;
    return -1;
}
int wl3_pos2_ready(void) { return 0; }
void wl3_pos2_tick(void) {}
int wl3_pos2_init(wl3_pos2_handler handler) {
    (void)handler;
    return 0;
}
int wl3_pos2_broadcast(const unsigned char *wire, size_t len, void *except) {
    (void)wire;
    (void)len;
    (void)except;
    return 0;
}
int wl3_pos2_send_to(void *connection, const unsigned char *wire, size_t len) {
    (void)connection;
    (void)wire;
    (void)len;
    return 0;
}
int wl3_pos2_send_up(const unsigned char *wire, size_t len) {
    (void)wire;
    (void)len;
    return 0;
}
void *wl3_ui_singleton(const char *ns, const char *type) {
    (void)ns;
    (void)type;
    return NULL;
}
void *wl3_ui_get(void *object, const char *name) {
    (void)object;
    (void)name;
    return NULL;
}
void *wl3_ui_call(void *object, const char *name, int argc, void **args) {
    (void)object;
    (void)name;
    (void)argc;
    (void)args;
    return NULL;
}
int wl3_ui_count(void *list) {
    (void)list;
    return 0;
}
void *wl3_ui_item(void *list, int index) {
    (void)list;
    (void)index;
    return NULL;
}
void *wl3_ui_unbox(void *boxed) {
    (void)boxed;
    return NULL;
}

/* ---- the original and the observer ---- */
static int order, original_at, observed_at, observed_calls;
static void *original_self, *original_event, *observed_mob;
static void original_stub(void *self, void *event_info, const MethodInfo *m) {
    (void)m;
    original_at = ++order;
    original_self = self;
    original_event = event_info;
}
static void observer_stub(void *mob) {
    observed_at = ++order;
    ++observed_calls;
    observed_mob = mob;
}
static void reset(const char *name) {
    scenario = name;
    order = original_at = observed_at = observed_calls = 0;
    original_self = original_event = observed_mob = NULL;
}

int main(void) {
    unsigned char mob[0x200], event[0x40];
    void *stub = (void *)original_stub;
    memset(mob, 0, sizeof(mob));
    memcpy(&warp_event_original, &stub, sizeof(stub));
    CHECK(hooks[1].site.rva == 0x82B7A0 && hooks[1].detour == (void *)warp_event_detour && hooks[1].original_storage == (void *)&warp_event_original);

    reset("an observer gets the warped mob once, after the game's handler");
    wl3_pos_sync_set_warp_observer(observer_stub);
    warp_event_detour(mob, event, NULL);
    CHECK(original_at == 1 && original_self == mob && original_event == event);
    CHECK(observed_calls == 1 && observed_mob == mob && observed_at == 2);

    reset("nothing while pos_sync is inactive; the original still runs");
    sync_on = false;
    warp_event_detour(mob, event, NULL);
    CHECK(original_at == 1 && observed_calls == 0);
    sync_on = true;

    reset("NULL clears the observer");
    wl3_pos_sync_set_warp_observer(NULL);
    warp_event_detour(mob, event, NULL);
    CHECK(original_at == 1 && observed_calls == 0);

    if (failures) return 1;
    printf("PASS pos_sync_runtime (%d checks): the Mob.OnWarpToLocation detour calls the game's handler, then the warp observer once with the warped "
           "mob; none while pos_sync is inactive or with the observer cleared\n",
           checks);
    return 0;
}
