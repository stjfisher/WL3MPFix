/* ui_waiting.c's combat context on fake labels: each peer sets it from its own fight's phase, so the host doesn't send
 * it and a guest ignores it on the wire, while a bound label still follows it; the save context next to it is sent and
 * taken as before. Never runs game code. */
#include "../src/features/ui_waiting.c"
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>

static const char *scenario;
static int checks;
/* Through a pointer, so a check the compiler can prove false doesn't make the rest of the test unreachable code. */
static void (*volatile stop)(int) = exit;
#define CHECK(expr) do { ++checks; if (!(expr)) { printf("FAIL ui_waiting %s: %s (line %d)\n", scenario, #expr, __LINE__); stop(1); } } while (0)

static int local = 0, broadcasts, last_context = -1;
static unsigned last_mask;
int wl3_feature_active(const wl3_feature *f) { (void)f; return 1; }
void wl3_log(const char *fmt, ...) { (void)fmt; }
void wl3_debug(const char *fmt, ...) { (void)fmt; }
int wl3_local_faction(void) { return local; }
int wl3_max_players(void) { return 3; }
int wl3_faction_for_connection(const void *connection) { (void)connection; return 0; }
int wl3_netmsg_register(uint16_t type, wl3_netmsg_handler h, unsigned flags) { (void)type; (void)h; (void)flags; return 1; }
int wl3_netmsg_broadcast_to_clients(uint16_t type, const void *payload, size_t len, void *except) {
    const unsigned char *wire = payload;
    (void)except;
    if (type == 0x7E70 && len == 5) {
        last_context = wire[3];
        last_mask = wire[4];
        ++broadcasts;
    }
    return 2;
}
int wl3_netmsg_sender_faction(void *c) { return c ? 0 : -1; }
static int distinct = 1;
int wl3_ui_distinct(void) { return distinct; }
void *wl3_ui_get(void *o, const char *field) { (void)o; (void)field; return NULL; }

/* ---- strings, labels and handles ---- */
typedef struct { unsigned char head[0x10]; char text[128]; } fake_string;
static fake_string strings[16], names[3], original = {{0}, "YOUR TURN"};
static int next_string;
static unsigned char label[0x20];
static fake_string *label_text = &original;
Il2CppString *wl3_string_new(const char *utf8) {
    fake_string *s = &strings[next_string++ % 16];
    snprintf(s->text, sizeof(s->text), "%s", utf8);
    return (Il2CppString *)s;
}
Il2CppString *wl3_ui_display_name(int faction) { return (Il2CppString *)&names[faction == 232 ? 2 : faction]; }
void wl3_ui_utf8(void *string, char *out, size_t size) { snprintf(out, size, "%s", string ? ((fake_string *)string)->text : ""); }
int wl3_ui_alive(void *o) { return o != NULL; }
void *wl3_ui_call(void *o, const char *name, int argc, void **args) {
    (void)argc;
    if (o == label && !strcmp(name, "get_text")) return label_text;
    if (o == label && !strcmp(name, "set_text")) label_text = args[0];
    return NULL;
}
static void *handles[32];
static uint32_t next_handle = 1;
uint32_t wl3_gc_handle(Il2CppObject *o, int pinned) {
    (void)pinned;
    handles[next_handle % 32] = o;
    return next_handle++;
}
Il2CppObject *wl3_gc_target(uint32_t h) { return h ? handles[h % 32] : NULL; }
void wl3_gc_free(uint32_t h) { handles[h % 32] = NULL; }

static void host_side(void) {
    scenario = "host: the combat context is set and shown, never sent; the save context is sent";
    local = 0;
    broadcasts = 0;
    CHECK(wl3_ui_bind_waiting(WL3_UI_WAIT_COMBAT, label) == 1);
    wl3_ui_set_waiting(WL3_UI_WAIT_COMBAT, 6u);
    CHECK(wl3_ui_get_waiting(WL3_UI_WAIT_COMBAT) == 6u && broadcasts == 0);
    CHECK(strcmp(label_text->text, "Waiting for Ann, Bea...") == 0);
    wl3_ui_set_waiting(WL3_UI_WAIT_COMBAT, 0u);
    CHECK(label_text == &original && broadcasts == 0);
    wl3_ui_set_waiting(WL3_UI_WAIT_SAVE, 2u);
    CHECK(broadcasts == 1 && last_context == WL3_UI_WAIT_SAVE && last_mask == 2u);
    wl3_ui_set_waiting(WL3_UI_WAIT_SAVE, 0u);
    puts("PASS ui_waiting host: the combat context's mask is set and a bound label shows and then drops its text, and nothing is sent for it; the save context is still sent");
}
static void guest_side(void) {
    unsigned char wire[5] = {'U', 'W', 1, WL3_UI_WAIT_COMBAT, 1u};
    scenario = "guest: a combat context on the wire is ignored, a save context is taken";
    local = 232;
    wl3_ui_set_waiting(WL3_UI_WAIT_COMBAT, 4u);
    receive_waiting((void *)(uintptr_t)1, wire, sizeof(wire));
    CHECK(wl3_ui_get_waiting(WL3_UI_WAIT_COMBAT) == 4u);
    wire[3] = WL3_UI_WAIT_SAVE;
    receive_waiting((void *)(uintptr_t)1, wire, sizeof(wire));
    CHECK(wl3_ui_get_waiting(WL3_UI_WAIT_SAVE) == 1u);
    puts("PASS ui_waiting guest: a combat context from the wire leaves the guest's own mask alone; a save context from the host is taken");
}

static void two_present(void) {
    scenario = "two players present: the combat context binds and names the one still acting; the others don't bind";
    local = 0;
    distinct = 0;
    wl3_ui_unbind_waiting(label);
    label_text = &original;
    CHECK(wl3_ui_bind_waiting(WL3_UI_WAIT_LOBBY, label) == 0 && wl3_ui_bind_waiting(WL3_UI_WAIT_SAVE, label) == 0);
    CHECK(wl3_ui_bind_waiting(WL3_UI_WAIT_COMBAT, label) == 1);
    wl3_ui_set_waiting(WL3_UI_WAIT_COMBAT, 2u);
    CHECK(strcmp(label_text->text, "Waiting for Ann...") == 0);
    wl3_ui_set_waiting(WL3_UI_WAIT_COMBAT, 0u);
    CHECK(label_text == &original);
    distinct = 1;
    puts("PASS ui_waiting two present: with a guest away the combat context still binds a label and names the player still acting; the "
         "contexts that replace base text don't bind");
}

int main(void) {
    snprintf(names[0].text, sizeof(names[0].text), "Host");
    snprintf(names[1].text, sizeof(names[1].text), "Ann");
    snprintf(names[2].text, sizeof(names[2].text), "Bea");
    host_side();
    guest_side();
    two_present();
    printf("PASS ui_waiting (%d checks)\n", checks);
    return 0;
}
