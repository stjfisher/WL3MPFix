/* net_echo's RpcMove and RpcClearAI invoker detours with recording originals and a registered observer: the observer
 * gets the party input, the reader and which RPC once, before the original, and nothing while net_echo is inactive or
 * with no observer. The game's getters are stand-ins (the host's, so net_echo's own rewrite returns at once). */
#include "../src/features/net_echo.c"
#include <stdio.h>
#include <string.h>

static const char *scenario;
static int checks, failures;
#define CHECK(expr)                                                                                                       \
    do {                                                                                                                  \
        ++checks;                                                                                                         \
        if (!(expr)) {                                                                                                    \
            printf("FAIL net_echo_runtime %s: %s (line %d)\n", scenario, #expr, __LINE__);                                \
            ++failures;                                                                                                   \
        }                                                                                                                 \
    } while (0)

static bool echo_on = true;
int wl3_feature_active(const wl3_feature *f) { return f == &net_echo && echo_on; }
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
int wl3_static_get(Il2CppClass *k, const char *name, void *out) {
    (void)k;
    (void)name;
    (void)out;
    return 0;
}
static bool host_getter(Il2CppObject *o, const MethodInfo *m) {
    (void)o;
    (void)m;
    return true;
}

static int order, original_at, observed_at, observed_calls;
static void *original_input, *original_reader, *observed_input, *observed_reader;
static wl3_net_echo_rpc observed_rpc;
static void original_stub(Il2CppObject *input, Il2CppObject *reader, const MethodInfo *m) {
    (void)m;
    original_at = ++order;
    original_input = input;
    original_reader = reader;
}
static void observer_stub(void *input, void *reader, wl3_net_echo_rpc rpc) {
    observed_at = ++order;
    ++observed_calls;
    observed_input = input;
    observed_reader = reader;
    observed_rpc = rpc;
}
static void reset(const char *name) {
    scenario = name;
    order = original_at = observed_at = observed_calls = 0;
    original_input = original_reader = observed_input = observed_reader = NULL;
    observed_rpc = (wl3_net_echo_rpc)-1;
}

int main(void) {
    unsigned char input[0x100], reader[0x40];
    move_original = clear_original = original_stub;
    get_server = host_getter;
    CHECK(hooks[0].detour == (void *)move_detour && hooks[1].detour == (void *)clear_detour && hooks[0].site.rva == 0xC4B1B0 && hooks[1].site.rva == 0xC4A610);

    reset("RpcMove: the observer gets the input, the reader and the RPC once, before the original");
    wl3_net_echo_set_observer(observer_stub);
    move_detour((Il2CppObject *)input, (Il2CppObject *)reader, NULL);
    CHECK(observed_calls == 1 && observed_at == 1 && observed_input == input && observed_reader == reader && observed_rpc == WL3_NET_ECHO_MOVE);
    CHECK(original_at == 2 && original_input == input && original_reader == reader);
    reset("RpcClearAI: the same, with its own RPC");
    clear_detour((Il2CppObject *)input, (Il2CppObject *)reader, NULL);
    CHECK(observed_calls == 1 && observed_at == 1 && observed_rpc == WL3_NET_ECHO_CLEAR_AI && original_at == 2 && original_reader == reader);

    reset("nothing while net_echo is inactive; the original still runs");
    echo_on = false;
    move_detour((Il2CppObject *)input, (Il2CppObject *)reader, NULL);
    clear_detour((Il2CppObject *)input, (Il2CppObject *)reader, NULL);
    CHECK(observed_calls == 0 && original_at == 2);
    echo_on = true;

    reset("NULL clears the observer");
    wl3_net_echo_set_observer(NULL);
    move_detour((Il2CppObject *)input, (Il2CppObject *)reader, NULL);
    CHECK(observed_calls == 0 && original_at == 1);

    if (failures) return 1;
    printf("PASS net_echo_runtime (%d checks): the RpcMove and RpcClearAI invoker detours call the observer once with the party input, the reader "
           "and the RPC before the original; none while net_echo is inactive or with the observer cleared\n",
           checks);
    return 0;
}
