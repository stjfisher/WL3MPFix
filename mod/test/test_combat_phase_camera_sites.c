/* combat_phase_camera's caller table. With --json it prints the tables for the build-time scan
 * (mod/tools/verify_camera_sites.py), which checks them against the binary. */
#include "combat_phase_camera_sites.h"
#include <stdio.h>
#include <string.h>

static int failures, checks;
#define CHECK(expr) do { ++checks; if (!(expr)) { printf("FAIL combat_phase_camera_sites %s (line %d)\n", #expr, __LINE__); ++failures; } } while (0)

static void string(const char *s) {
    putchar('"');
    for (; *s; ++s) {
        if (*s == '"' || *s == '\\') putchar('\\');
        putchar(*s);
    }
    putchar('"');
}
static void json(void) {
    printf("{\"targets\":[");
    for (size_t i = 0; i < wl3_cam_target_count; ++i) {
        printf("%s{\"name\":", i ? "," : "");
        string(wl3_cam_targets[i].name);
        printf(",\"rva\":%u}", wl3_cam_targets[i].rva);
    }
    printf("],\"rows\":[");
    for (size_t i = 0; i < wl3_cam_row_count; ++i) {
        const wl3_cam_row *r = &wl3_cam_rows[i];
        printf("%s{\"rva\":%u,\"kind\":\"%s\",\"target\":", i ? "," : "", r->rva, r->jump ? "jmp" : "call");
        string(r->target);
        printf(",\"caller\":");
        string(r->caller);
        printf(",\"class\":\"%s\",\"gated\":%s}", wl3_cam_row_class_name(r->klass), wl3_cam_row_gated(r->klass) ? "true" : "false");
    }
    printf("],\"entries\":[");
    for (size_t i = 0; i < wl3_cam_entry_count; ++i) {
        printf("%s{\"method\":", i ? "," : "");
        string(wl3_cam_entries[i].method);
        printf(",\"rva\":%u,\"class\":\"%s\"}", wl3_cam_entries[i].rva, wl3_cam_entry_class_name(wl3_cam_entries[i].klass));
    }
    printf("]}\n");
}

static const wl3_cam_target *target_named(const char *name) {
    for (size_t i = 0; i < wl3_cam_target_count; ++i)
        if (!strcmp(wl3_cam_targets[i].name, name)) return &wl3_cam_targets[i];
    return NULL;
}
static size_t per(wl3_cam_row_class klass) {
    size_t n = 0;
    for (size_t i = 0; i < wl3_cam_row_count; ++i) n += wl3_cam_rows[i].klass == klass;
    return n;
}
static void rows(void) {
    for (size_t i = 0; i < wl3_cam_row_count; ++i) {
        const wl3_cam_row *r = &wl3_cam_rows[i];
        if (i) CHECK(wl3_cam_rows[i - 1].rva < r->rva);
        CHECK(r->klass >= 0 && r->klass < WL3_CAM_ROW_CLASSES && target_named(r->target) && strstr(r->caller, "$$"));
    }
    /* GameAssembly.dll 1.6.9: 86 calls into the 16 movers, none a jump */
    CHECK(wl3_cam_row_count == 86 && wl3_cam_target_count == 16);
    CHECK(per(WL3_CAM_ROW_WALK) == 2 && per(WL3_CAM_ROW_AMBUSH) == 1 && per(WL3_CAM_ROW_FRAME) == 1 && per(WL3_CAM_ROW_PERCEIVED) == 1);
    CHECK(per(WL3_CAM_ROW_TRIGGER) == 3 && per(WL3_CAM_ROW_COVERED) == 3 && per(WL3_CAM_ROW_INPUT) == 40 && per(WL3_CAM_ROW_CUTSCENE) == 8);
    CHECK(per(WL3_CAM_ROW_SCRIPT) == 5 && per(WL3_CAM_ROW_NPC) == 4 && per(WL3_CAM_ROW_NPC_EVENT) == 2 && per(WL3_CAM_ROW_AUTOMATION) == 2);
    CHECK(per(WL3_CAM_ROW_CONVERSATION) == 1 && per(WL3_CAM_ROW_FIGHT_END) == 2 && per(WL3_CAM_ROW_ROGUE) == 1 && per(WL3_CAM_ROW_INTERNAL) == 10);
    for (size_t i = 0; i < wl3_cam_row_count; ++i) {
        const wl3_cam_row *r = &wl3_cam_rows[i];
        CHECK(!r->jump);
        /* each gate sits on the mover its rule judges */
        if (r->klass == WL3_CAM_ROW_WALK) CHECK(!strcmp(r->target, "CameraManager$$Follow(Pc,bool)"));
        if (r->klass == WL3_CAM_ROW_AMBUSH) CHECK(!strcmp(r->target, "CameraManager$$Follow(Mob,bool)") && !strcmp(r->caller, "AIAction_WaitForAmbushAttack$$IsComplete"));
        if (r->klass == WL3_CAM_ROW_FRAME) CHECK(!strcmp(r->target, "CombatManager$$ShouldFocusCamera(Mob,Targetable)") && !strcmp(r->caller, "AIAction_Attack$$Activate"));
        if (r->klass == WL3_CAM_ROW_PERCEIVED) CHECK(!strcmp(r->target, "CameraManager$$Snap(UnityEngine_Vector3,bool,bool,bool)"));
        if (r->klass == WL3_CAM_ROW_TRIGGER) CHECK(!strncmp(r->caller, "TriggerIncludeInFrame$$", 23));
        if (r->klass == WL3_CAM_ROW_INTERNAL) CHECK(!strncmp(r->caller, "CameraManager$$", 15));
    }
    {
        size_t gated = 0;
        for (size_t i = 0; i < wl3_cam_row_count; ++i) gated += wl3_cam_row_gated(wl3_cam_rows[i].klass);
        CHECK(gated == 5);
    }
    CHECK(!strcmp(wl3_cam_row_class_name(WL3_CAM_ROW_NPC_EVENT), "npc-event") && !strcmp(wl3_cam_row_class_name(WL3_CAM_ROW_INTERNAL), "internal") &&
          !strcmp(wl3_cam_row_class_name(WL3_CAM_ROW_CLASSES), "?"));
}
static void targets(void) {
    for (size_t i = 0; i < wl3_cam_target_count; ++i) {
        CHECK(strstr(wl3_cam_targets[i].name, "$$") && wl3_cam_targets[i].rva);
        for (size_t k = 0; k < i; ++k) CHECK(wl3_cam_targets[k].rva != wl3_cam_targets[i].rva && strcmp(wl3_cam_targets[k].name, wl3_cam_targets[i].name));
    }
}
static void entries(void) {
    size_t hooked = 0, local = 0, invoked = 0;
    for (size_t i = 0; i < wl3_cam_entry_count; ++i) {
        const wl3_cam_entry *e = &wl3_cam_entries[i];
        CHECK(strstr(e->method, "$$") && e->rva && strcmp(wl3_cam_entry_class_name(e->klass), "?"));
        hooked += e->klass == WL3_CAM_ENTRY_HOOKED;
        local += e->klass == WL3_CAM_ENTRY_LOCAL_TEST;
        invoked += e->klass == WL3_CAM_ENTRY_INVOKED;
    }
    CHECK(hooked == 5 && local == 1 && invoked == 2 && !strcmp(wl3_cam_entry_class_name((wl3_cam_entry_class)9), "?"));
}

int main(int argc, char **argv) {
    setvbuf(stdout, NULL, _IONBF, 0);
    if (argc == 2 && !strcmp(argv[1], "--json")) {
        json();
        return 0;
    }
    rows();
    targets();
    entries();
    if (failures) return 1;
    printf("PASS combat_phase_camera_sites (%d checks): %zu calls into the camera's %zu movers sorted and classified (5 gated: two "
           "walk-follows, the ambush follow, the framing, the perceived snap; 40 the local player's input), each gate on the mover "
           "its rule judges; the entry hooks and the invoked methods\n",
           checks, wl3_cam_row_count, wl3_cam_target_count);
    return 0;
}
