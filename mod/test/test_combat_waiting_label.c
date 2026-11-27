/* combat_waiting_label on fake Unity objects: the copy of the banner's label, where it goes, when it shows and hides,
 * what a refused bind or a failed show leaves, and the queue's text shown in its place. Never runs game code. */
#include "../src/features/combat_waiting_label.c"
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>

static const char *scenario;
static int checks;
static void (*volatile stop)(int) = exit;
#define CHECK(expr) do { ++checks; if (!(expr)) { printf("FAIL combat_waiting_label %s: %s (line %d)\n", scenario, #expr, __LINE__); stop(1); } } while (0)

#define METHOD ((const MethodInfo *)(uintptr_t)0x71)
#define FIND_ALL ((const MethodInfo *)(uintptr_t)0xF1D)
static int active = 1, debugs;
int wl3_feature_active(const wl3_feature *f) { CHECK(f == &combat_waiting_label); return active; }
void wl3_log(const char *fmt, ...) { (void)fmt; }
void wl3_debug(const char *fmt, ...) { (void)fmt; ++debugs; }
Il2CppClass *wl3_class(const char *ns, const char *name) { (void)ns; (void)name; return NULL; }
const MethodInfo *wl3_method(Il2CppClass *k, const char *name, int argc) { (void)k; (void)name; (void)argc; return NULL; }
FARPROC wl3_il2cpp_export(const char *name) { (void)name; return NULL; }

/* ---- Unity objects: two banners, each with its label, and up to four copies ---- */
#define COPIES 4
typedef struct { unsigned char head[0x18]; size_t length; void *element[2]; } fake_array;
static unsigned char banner[2][0x80], parent[2][0x10], source[2][0x10], copy[COPIES][0x10];
static fake_array found;
static float rest[3] = {960.0f, 1010.0f, 0.0f}, rect[4] = {-200.0f, -30.0f, 400.0f, 60.0f};
/* A disabled label's rect, as the field showed it: squeezed, with its place moved too. */
static float off_at[3] = {960.0f, 1040.0f, 0.0f}, off_rect[4] = {0.0f, 0.0f, 0.0f, 0.0f};
static bool drawn_answer;
static float *source_at[2];
static int copies, binds, accept_bind = 1, active_at_bind = -1;
static void *bound, *copy_parent;
static int copy_active[COPIES], copy_enabled[COPIES], copy_bound[COPIES], source_enabled[2], alive_copy[COPIES], alive_source[2];
static char copy_text[COPIES][128], made[128];
static int texts;
Il2CppString *wl3_string_new(const char *utf8) {
    snprintf(made, sizeof(made), "%s", utf8);
    return (Il2CppString *)made;
}
static struct { float position[3], size[2], scale[3], anchor_min[2], anchor_max[2]; int set; } at[COPIES];
static int copy_of(void *o) {
    for (int i = 0; i < COPIES; ++i)
        if (o == copy[i]) return i;
    return -1;
}
static int source_of(void *o) { return o == source[0] ? 0 : o == source[1] ? 1 : -1; }
int wl3_ui_invoke_checked(const MethodInfo *m, void *o, void **args, void **out) {
    (void)o;
    (void)args;
    if (m == FIND_ALL && out) {
        *out = &found;
        return 1;
    }
    return 0;
}
void *wl3_ui_call(void *o, const char *name, int argc, void **args) {
    int c = copy_of(o), s = source_of(o);
    (void)argc;
    if (!strcmp(name, "get_transform")) return o;
    if (!strcmp(name, "get_parent")) return o == banner[0] ? parent[0] : o == banner[1] ? parent[1] : NULL;
    if (!strcmp(name, "get_position")) return s >= 0 ? source_enabled[s] == 1 ? source_at[s] : off_at : NULL;
    if (!strcmp(name, "get_rect")) return s >= 0 ? source_enabled[s] == 1 ? rect : off_rect : NULL;
    if (!strcmp(name, "get_isActiveAndEnabled")) {
        drawn_answer = s >= 0 && source_enabled[s] == 1;
        return s >= 0 ? &drawn_answer : NULL;
    }
    if (!strcmp(name, "set_enabled")) {
        if (c >= 0) copy_enabled[c] = *(bool *)args[0];
        if (s >= 0) source_enabled[s] = *(bool *)args[0];
    }
    if (c >= 0) {
        if (!strcmp(name, "set_text")) {
            snprintf(copy_text[c], sizeof(copy_text[c]), "%s", (const char *)args[0]);
            ++texts;
        }
        if (!strcmp(name, "set_position")) memcpy(at[c].position, args[0], sizeof(at[c].position)), ++at[c].set;
        if (!strcmp(name, "set_sizeDelta")) memcpy(at[c].size, args[0], sizeof(at[c].size));
        if (!strcmp(name, "set_localScale")) memcpy(at[c].scale, args[0], sizeof(at[c].scale));
        if (!strcmp(name, "set_anchorMin")) memcpy(at[c].anchor_min, args[0], sizeof(at[c].anchor_min));
        if (!strcmp(name, "set_anchorMax")) memcpy(at[c].anchor_max, args[0], sizeof(at[c].anchor_max));
    }
    return NULL;
}
void *wl3_ui_unbox(void *o) { return o; }
int wl3_ui_alive(void *o) {
    int c = copy_of(o), s = source_of(o);
    return c >= 0 ? alive_copy[c] : s >= 0 ? alive_source[s] : o != NULL;
}
/* Instantiate keeps the source's active and enabled state. */
void *wl3_ui_clone(void *from, void *to, const char *name, float dy) {
    int s = source_of(from);
    (void)dy;
    if (s < 0 || strcmp(name, "WL3WaitingLabel") || copies >= COPIES) return NULL;
    copy_parent = to;
    copy_active[copies] = 1;
    copy_enabled[copies] = source_enabled[s];
    alive_copy[copies] = 1;
    return copy[copies++];
}
void wl3_ui_active(void *o, int on) {
    int c = copy_of(o);
    if (c >= 0) copy_active[c] = on;
}
int wl3_ui_bind_waiting(int context, void *label) {
    int c = copy_of(label);
    ++binds;
    active_at_bind = c >= 0 ? copy_active[c] : -1;
    if (!accept_bind || context != WL3_UI_WAIT_COMBAT || c < 0) return 0;
    copy_bound[c] = 1;
    bound = label;
    return 1;
}
void wl3_ui_unbind_waiting(void *label) {
    int c = copy_of(label);
    if (c >= 0) copy_bound[c] = 0;
}
uint32_t wl3_gc_handle(Il2CppObject *o, int pinned) {
    int c = copy_of(o), s = source_of(o);
    (void)pinned;
    return c >= 0 ? (uint32_t)(c + 1) : s >= 0 ? (uint32_t)(100 + s) : 0;
}
Il2CppObject *wl3_gc_target(uint32_t h) {
    if (h >= 100 && h <= 101) return (Il2CppObject *)source[h - 100];
    return h >= 1 && h <= COPIES ? (Il2CppObject *)copy[h - 1] : NULL;
}
void wl3_gc_free(uint32_t h) { (void)h; }
static const void *type_of(Il2CppClass *k) { return k; }
static void *object_of(const void *t) { return (void *)t; }
static unsigned char class_object[8];
static int canvases;
static void canvas_stub(void *b, const MethodInfo *m) { (void)b; (void)m; ++canvases; }
static float moving[3] = {960.0f, 540.0f, 0.0f};

static void reset(const char *name) {
    scenario = name;
    memset(&wait, 0, sizeof(wait));
    memset(at, 0, sizeof(at));
    memset(copy_active, 0, sizeof(copy_active));
    memset(copy_enabled, 0, sizeof(copy_enabled));
    memset(copy_bound, 0, sizeof(copy_bound));
    memset(alive_copy, 0, sizeof(alive_copy));
    memset(copy_text, 0, sizeof(copy_text));
    copies = binds = debugs = canvases = texts = 0;
    queued_text = NULL;
    queued_shown[0] = 0;
    active_at_bind = -1;
    lines = kept_lines = 0;
    accept_bind = active = 1;
    bound = copy_parent = NULL;
    for (int i = 0; i < 2; ++i) {
        F(void *, banner[i], BANNER_LABEL) = source[i];
        source_enabled[i] = alive_source[i] = 1;
        source_at[i] = rest;
    }
    found.length = 1;
    found.element[0] = banner[0];
    canvas_original = canvas_stub;
    banner_class = (Il2CppClass *)class_object;
    find_all_m = FIND_ALL;
    class_type = type_of;
    type_object = object_of;
}
static bool placed_at_rest(int c) {
    return at[c].position[0] == 960.0f && at[c].position[1] == 1010.0f && at[c].size[0] == 400.0f && at[c].size[1] == 60.0f &&
           at[c].scale[0] == 1.0f && at[c].scale[1] == 1.0f && at[c].scale[2] == 1.0f && at[c].anchor_min[0] == 0.5f &&
           at[c].anchor_min[1] == 0.5f && at[c].anchor_max[0] == 0.5f && at[c].anchor_max[1] == 0.5f;
}

static void shown_and_hidden(void) {
    reset("a copy of the banner's label next to the banner, at the place the banner rests at, bound to the combat text");
    wl3_combat_waiting_label_banner(banner[0], true);
    CHECK(wait.placed && wait.position[1] == 1010.0f && wait.size[0] == 400.0f && copies == 0);
    CHECK(wl3_combat_waiting_label(1) == 1 && copies == 1 && copy_parent == parent[0] && placed_at_rest(0));
    CHECK(copy_bound[0] && copy_active[0] && copy_enabled[0] && !source_enabled[0] && wait.showing);
    scenario = "shown again at the next change: the same copy, bound again";
    CHECK(wl3_combat_waiting_label(1) == 1 && copies == 1 && binds == 2 && copy_active[0]);
    scenario = "hidden when the player acts again or the phase ends, the banner's label back";
    CHECK(wl3_combat_waiting_label(0) == 1 && !copy_bound[0] && !copy_active[0] && source_enabled[0] && !wait.showing);
    CHECK(wl3_combat_waiting_label(0) == 0);
    reset("hidden after its banner's label was destroyed: nothing called on it");
    wl3_combat_waiting_label(1);
    alive_source[0] = 0;
    source_enabled[0] = -1;
    CHECK(wl3_combat_waiting_label(0) == 1 && source_enabled[0] == -1 && !copy_active[0]);
}
static void refused(void) {
    reset("a refused bind leaves the copy inactive and the banner's label as it was");
    accept_bind = 0;
    CHECK(wl3_combat_waiting_label(1) == 0 && copies == 1 && !copy_active[0] && source_enabled[0] == 1 && !wait.showing);
    CHECK(debugs == 1 && wl3_combat_waiting_label(0) == 0 && !copy_active[0] && source_enabled[0] == 1);
    reset("a refused bind while it shows hides it");
    wl3_combat_waiting_label(1);
    accept_bind = 0;
    CHECK(wl3_combat_waiting_label(1) == 0 && !copy_active[0] && !copy_bound[0] && source_enabled[0] && !wait.showing);
    reset("the copy is made inactive, so nothing shows before it is bound");
    accept_bind = 0;
    wl3_combat_waiting_label(1);
    CHECK(copies == 1 && binds == 1 && active_at_bind == 0 && copy_active[0] == 0);
}
static void retried(void) {
    reset("with no banner up the show fails, and is tried again at the next change, presentation or HUD re-show");
    found.length = 0;
    CHECK(wl3_combat_waiting_label(1) == 0 && copies == 0 && wait.wanted && !wait.showing && debugs == 1);
    found.length = 1;
    wl3_combat_waiting_label_banner(banner[0], false);
    CHECK(wait.showing && copies == 1 && copy_active[0]);
    reset("retried after a HUD re-show");
    accept_bind = 0;
    wl3_combat_waiting_label(1);
    accept_bind = 1;
    canvas_detour(banner[0], METHOD);
    CHECK(canvases == 1 && wait.showing && copy_active[0]);
    reset("a HUD re-show while it shows applies it again; nothing once it is hidden");
    wl3_combat_waiting_label(1);
    copy_active[0] = 0;
    canvas_detour(banner[0], METHOD);
    CHECK(copy_active[0] && binds == 2);
    wl3_combat_waiting_label(0);
    canvas_detour(banner[0], METHOD);
    wl3_combat_waiting_label_banner(banner[0], false);
    CHECK(binds == 2 && !copy_active[0]);
    reset("a label up stays up at a change while no banner is active");
    wl3_combat_waiting_label(1);
    found.length = 0;
    CHECK(wl3_combat_waiting_label(1) == 1 && wait.showing && copy_active[0] && binds == 2);
    reset("the failure line is rate-capped");
    found.length = 0;
    for (int i = 0; i < 30; ++i) wl3_combat_waiting_label(1);
    CHECK(debugs == (int)MAX_LINES);
}
static void placed(void) {
    reset("shown before its own turn's fade step: that step finds the banner's label off, and the label keeps its place and size");
    wl3_combat_waiting_label_banner(banner[0], true);
    CHECK(wl3_combat_waiting_label(1) == 1 && placed_at_rest(0) && !source_enabled[0] && debugs == 0);
    wl3_combat_waiting_label_banner(banner[0], true);
    CHECK(placed_at_rest(0) && wait.size[0] == 400.0f && wait.size[1] == 60.0f && wait.position[1] == 1010.0f && debugs == 1);
    CHECK(wait.showing && copy_active[0] && copy_bound[0] && copies == 1);
    scenario = "the line for a step that finds the banner's label off is rate-capped";
    for (int i = 0; i < 30; ++i) wl3_combat_waiting_label_banner(banner[0], true);
    CHECK(debugs == (int)MAX_LINES && placed_at_rest(0));
    reset("needed before the banner rested: the banner label's place now; moved to the resting place at the next fade step "
          "that finds the banner's label drawn, once the wait is over");
    source_at[0] = moving;
    CHECK(wl3_combat_waiting_label(1) == 1 && at[0].position[1] == 540.0f);
    source_at[0] = rest;
    wl3_combat_waiting_label_banner(banner[0], false);
    wl3_combat_waiting_label_banner(banner[0], true);
    CHECK(at[0].position[1] == 540.0f && wait.showing && copy_active[0]);
    wl3_combat_waiting_label(0);
    wl3_combat_waiting_label_banner(banner[0], true);
    CHECK(placed_at_rest(0) && !copy_active[0] && source_enabled[0]);
    CHECK(wl3_combat_waiting_label(1) == 1 && copies == 1 && placed_at_rest(0) && copy_active[0]);
    reset("a copy of a label that is disabled comes out enabled");
    source_enabled[0] = 0;
    CHECK(wl3_combat_waiting_label(1) == 1 && copy_enabled[0] && copy_active[0]);
    reset("a copy is made again when destroyed, from its source enabled again");
    wl3_combat_waiting_label(1);
    alive_copy[0] = 0;
    CHECK(wl3_combat_waiting_label(1) == 1 && copies == 2 && bound == copy[1] && copy_enabled[1] && copy_active[1]);
    CHECK(!source_enabled[0]);
    reset("another banner's label: the old copy hidden and unbound, its source back, a copy of the new one");
    wl3_combat_waiting_label(1);
    found.element[0] = banner[1];
    CHECK(wl3_combat_waiting_label(1) == 1 && copies == 2 && copy_parent == parent[1]);
    CHECK(!copy_active[0] && !copy_bound[0] && source_enabled[0] && copy_active[1] && copy_bound[1] && !source_enabled[1]);
    wl3_combat_waiting_label(0);
    CHECK(!copy_active[1] && source_enabled[1]);
    reset("inactive: no label, no notice taken");
    active = 0;
    CHECK(wl3_combat_waiting_label(1) == 0 && copies == 0);
    wl3_combat_waiting_label_banner(banner[0], true);
    CHECK(!wait.placed);
}
static const char *queued_now;
static const char *fake_queued(void) { return queued_now; }
static void queued(void) {
    reset("the queue's text shows while the player has a queued command, whether it has ended or not, not bound to the combat text");
    wl3_combat_waiting_label_queued(fake_queued);
    queued_now = "Queued behind Name 21's action...";
    CHECK(wl3_combat_waiting_label(0) == 1 && copies == 1 && copy_active[0] && !copy_bound[0] && binds == 0 && wait.showing);
    CHECK(!strcmp(copy_text[0], queued_now) && texts == 1 && !source_enabled[0] && placed_at_rest(0));
    scenario = "the same text isn't set again; a new one is";
    CHECK(wl3_combat_waiting_label_update() == 1 && texts == 1);
    queued_now = "Queued behind Name 31's action...";
    CHECK(wl3_combat_waiting_label_update() == 1 && texts == 2 && !strcmp(copy_text[0], queued_now));
    scenario = "once nothing is queued it hides, the banner's label back";
    queued_now = NULL;
    CHECK(wl3_combat_waiting_label_update() == 1 && !copy_active[0] && source_enabled[0] && !wait.showing);
    scenario = "after the player has ended the queued text shows until its command runs, then the combat text, bound";
    queued_now = "Queued behind Name 21's action...";
    CHECK(wl3_combat_waiting_label(1) == 1 && !copy_bound[0] && copy_active[0] && texts == 3);
    queued_now = NULL;
    CHECK(wl3_combat_waiting_label_update() == 1 && copy_bound[0] && copy_active[0] && binds == 1);
    scenario = "a queued text over the bound combat text unbinds it first, and is set though it was shown before";
    queued_now = "Queued behind Name 21's action...";
    CHECK(wl3_combat_waiting_label_update() == 1 && !copy_bound[0] && texts == 4 && !strcmp(copy_text[0], queued_now));
    scenario = "a HUD re-show after its copy was destroyed shows the queued text again, the player not ended";
    wl3_combat_waiting_label(0);
    alive_copy[0] = 0;
    canvas_detour(banner[0], METHOD);
    CHECK(canvases == 1 && copies == 2 && copy_active[1] && !strcmp(copy_text[1], queued_now));
    scenario = "a queued text that couldn't show for want of a banner shows at the banner's next step";
    reset("a queued text that couldn't show for want of a banner shows at the banner's next step");
    wl3_combat_waiting_label_queued(fake_queued);
    found.length = 0;
    CHECK(wl3_combat_waiting_label(0) == 0 && copies == 0 && !wait.showing);
    found.length = 1;
    wl3_combat_waiting_label_banner(banner[0], false);
    CHECK(copies == 1 && wait.showing && !strcmp(copy_text[0], queued_now));
    reset("with no text given, the label is as before");
    CHECK(wl3_combat_waiting_label(0) == 0 && copies == 0);
}
static void sites(void) {
    scenario = "sites";
    CHECK(combat_waiting_label.flags == WL3_REQUIRES_3P && WL3_COUNT(hooks) == 1 && WL3_COUNT(deps) == 2 && !strcmp(deps[0], "ui_waiting"));
    CHECK(!strcmp(deps[1], "ui_api") && hooks[0].site.rva == 0xF54110 && hooks[0].stolen == 6 && hooks[0].detour == (void *)canvas_detour);
}

int main(void) {
    shown_and_hidden();
    refused();
    retried();
    placed();
    queued();
    sites();
    printf("PASS combat_waiting_label (%d checks): the waiting label is a copy of the banner's label next to the banner, made inactive "
           "and shown only once bound to the combat text, at the banner's resting place (size, scale 1, centred anchors), with the "
           "banner's own label off; that place and size read only while the banner's label is drawn, so a fade step while it "
           "shows keeps them; hidden with that label back (not called once destroyed); a refused bind leaves nothing up; a "
           "failed show is tried again at each change, presentation and HUD re-show; a copy made again or for another banner's label; "
           "the queue's text in its place, ended or not, set once per text, unbinding the combat text, which comes back once nothing is queued\n",
           checks);
    return 0;
}
