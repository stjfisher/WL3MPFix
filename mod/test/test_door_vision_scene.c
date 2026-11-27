#include <windows.h>
#include "../src/features/door_vision.c"
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

static const char *scenario = "";
static int checks, failures;
#define CHECK(expr)                                                                                                       \
    do {                                                                                                                  \
        ++checks;                                                                                                         \
        if (!(expr)) {                                                                                                    \
            printf("FAIL door_vision_scene %s: %s (line %d)\n", scenario, #expr, __LINE__);                               \
            ++failures;                                                                                                   \
        }                                                                                                                 \
    } while (0)

typedef struct {
    bool active;
    int original_runs;
} fdoor;
static bool feature_on = true;
static int order, original_at, observed_at, observed, static_reads;
static void *observed_door;
int wl3_feature_active(const wl3_feature *f) { return f == &door_vision && feature_on; }
void wl3_log(const char *fmt, ...) { (void)fmt; }
int wl3_local_faction(void) { return 0; }
int wl3_ui_read(void *object, const char *field, void *out) {
    if (!object || strcmp(field, "active")) return 0;
    *(unsigned char *)out = ((fdoor *)object)->active;
    return 1;
}
int wl3_static_get(Il2CppClass *klass, const char *name, void *out) {
    (void)klass, (void)name, (void)out;
    ++static_reads;
    return 0;
}
int wl3_ui_alive(void *object) { return object != NULL; }
void *wl3_ui_call(void *object, const char *name, int argc, void **args) {
    (void)object, (void)name, (void)argc, (void)args;
    return NULL;
}
void *wl3_ui_unbox(void *object) { return object; }
int wl3_ui_invoke_checked(const MethodInfo *method, void *object, void **args, void **result) {
    (void)method, (void)object, (void)args, (void)result;
    return 0;
}
void wl3_ui_utf8(void *string, char *out, size_t size) {
    (void)string;
    if (size) out[0] = 0;
}
Il2CppClass *wl3_class(const char *ns, const char *name) {
    (void)ns, (void)name;
    return NULL;
}
const MethodInfo *wl3_ui_method_rva(Il2CppClass *klass, const char *name, DWORD rva) {
    (void)klass, (void)name, (void)rva;
    return NULL;
}
static void model_scene(void *door, const MethodInfo *m) {
    (void)m;
    ++((fdoor *)door)->original_runs;
    original_at = ++order;
}
static void observe(void *door) {
    ++observed;
    observed_door = door;
    observed_at = ++order;
}
static void reset(const char *name) {
    scenario = name;
    feature_on = true;
    order = original_at = observed_at = observed = static_reads = 0;
    observed_door = NULL;
    scene_original = model_scene;
    wl3_door_vision_set_scene_observer(observe);
}

int main(void) {
    fdoor shut = {false, 0}, open = {true, 0};
    reset("a closed door: the original, then the observer with the door, and no resample");
    scene_detour(&shut, NULL);
    CHECK(shut.original_runs == 1 && observed == 1 && observed_door == &shut && original_at == 1 && observed_at == 2 && static_reads == 0);
    reset("an open door: the observer with the door, and the resample");
    scene_detour(&open, NULL);
    CHECK(open.original_runs == 1 && observed == 1 && observed_door == &open && observed_at == 2 && static_reads == 1);
    reset("door_vision inactive: the original alone");
    feature_on = false;
    scene_detour(&open, NULL);
    CHECK(open.original_runs == 2 && observed == 0 && static_reads == 0);
    reset("no observer registered: the original and the resample as before");
    wl3_door_vision_set_scene_observer(NULL);
    scene_detour(&open, NULL);
    CHECK(open.original_runs == 3 && observed == 0 && static_reads == 1);
    if (failures) {
        printf("FAIL door_vision_scene: %d of %d checks\n", failures, checks);
        return 1;
    }
    printf("PASS door_vision_scene (%d checks): the scene-start observer gets each door once after OnSceneStart's original, "
           "and not while door_vision is inactive or with none registered\n",
           checks);
    return 0;
}
