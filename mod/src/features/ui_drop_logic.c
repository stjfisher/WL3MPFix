#include "ui_drop_logic.h"
#include <string.h>

static const char *const slot_names[] = {
    "None", "WeaponSlot1", "WeaponSlot2", "ArmorChest", "Trinket", "Torso", "Legs", "CyberneticArms_DEPRECATED",
    "CyberneticLegs_DEPRECATED", "CyberneticImplant", "CyberneticHead_DEPRECATED", "Helmet", "Head", "Hair", "Beard",
    "Feet_DEPRECATED", "Hands_DEPRECATED", "VehicleBumper", "VehicleArmorPlating", "VehicleHoodOrnament", "VehicleRims",
    "VehicleHorn", "VehicleUtility", "UsableSlot1", "UsableSlot2", "UsableSlot3", "ArmorLegs", "ArmorFace", "ArmorHelmet",
    "UsableSlot4", "UsableSlot5", "VehicleChassis", "VehicleMortar", "VehicleAIModule",
};
#define SLOT_LAST ((int)(sizeof(slot_names) / sizeof(slot_names[0])) - 1)

const char *wl3_uidrop_slot_name(int slot) { return slot >= 1 && slot <= SLOT_LAST ? slot_names[slot] : NULL; }

int wl3_uidrop_slot_parse(const char *text) {
    int value = 0, i;
    const char *p;
    if (!text || !*text) return 0;
    if (*text >= '0' && *text <= '9') {
        for (p = text; *p; ++p) {
            if (*p < '0' || *p > '9') return 0;
            value = value * 10 + (*p - '0');
            if (value > SLOT_LAST) return 0;
        }
        return value;
    }
    for (i = 1; i <= SLOT_LAST; ++i)
        if (!strcmp(text, slot_names[i])) return i;
    return 0;
}

static bool window_of(const char *text, wl3_uidrop_window *out) {
    if (!strcmp(text, "merchant")) *out = WL3_UIDROP_MERCHANT;
    else if (!strcmp(text, "inventory")) *out = WL3_UIDROP_INVENTORY;
    else return false;
    return true;
}

static bool uid_ok(const char *uid) {
    size_t n = strlen(uid);
    return n >= 1 && n <= WL3_UIDROP_UID_MAX;
}

static int steps_of(const char *direction, const char *count) {
    int n = 0;
    const char *p;
    if (!*count) return 0;
    for (p = count; *p; ++p) {
        if (*p < '0' || *p > '9') return 0;
        n = n * 10 + (*p - '0');
        if (n > WL3_UIDROP_MAX_DOLL_STEPS) return 0;
    }
    if (!strcmp(direction, "next")) return n;
    if (!strcmp(direction, "previous")) return -n;
    return 0;
}

const char *wl3_uidrop_parse_drop(int argc, const char *const *argv, wl3_uidrop_request *out) {
    wl3_uidrop_request r = {WL3_UIDROP_LIST, WL3_UIDROP_MERCHANT, NULL, 0, 0};
    if ((argc != 1 && argc != 3 && argc != 5) || !window_of(argv[0], &r.window)) return WL3_UIDROP_DROP_USAGE;
    if (argc >= 3) {
        r.action = WL3_UIDROP_DROP;
        r.uid = argv[1];
        r.slot = wl3_uidrop_slot_parse(argv[2]);
        if (!uid_ok(r.uid) || !r.slot) return WL3_UIDROP_DROP_USAGE;
    }
    if (argc == 5 && !(r.doll_steps = steps_of(argv[3], argv[4]))) return WL3_UIDROP_DROP_USAGE;
    *out = r;
    return NULL;
}

const char *wl3_uidrop_parse_double_click(int argc, const char *const *argv, wl3_uidrop_request *out) {
    wl3_uidrop_request r = {WL3_UIDROP_DOUBLE_CLICK, WL3_UIDROP_INVENTORY, NULL, 0, 0};
    if (argc != 2 || strcmp(argv[0], "inventory") || !uid_ok(argv[1])) return WL3_UIDROP_CLICK_USAGE;
    r.uid = argv[1];
    *out = r;
    return NULL;
}

wl3_uidrop_pick wl3_uidrop_pick_shown(const wl3_uidrop_candidate *c, size_t count) {
    wl3_uidrop_pick pick = {WL3_UIDROP_NONE, 0};
    size_t i;
    for (i = 0; i < count; ++i) {
        if (!c[i].matches) continue;
        if (!c[i].shown) {
            if (pick.kind == WL3_UIDROP_NONE) pick.kind = WL3_UIDROP_HIDDEN;
            continue;
        }
        if (pick.kind == WL3_UIDROP_FOUND) {
            pick.kind = WL3_UIDROP_AMBIGUOUS;
            return pick;
        }
        pick.kind = WL3_UIDROP_FOUND;
        pick.index = i;
    }
    return pick;
}

#define REOPEN "close and reopen the window"

wl3_uidrop_drag_end wl3_uidrop_report_drag_end(wl3_uidrop_drag_facts f) {
    wl3_uidrop_drag_end r = {false, true, "", "null"};
    if (!f.started) return r;
    r.dragging_at_end = f.dragging_at_end ? "true" : "false";
    if (!f.step_failed) {
        r.end_failed = !f.end_returned;
        if (!f.dragging_at_end)
            r.suffix = f.end_returned ? "; the drag had ended before OnEndDrag ran (" REOPEN ")"
                                      : "; the drag had already ended before it (draggingAtEnd:false: " REOPEN ")";
        return r;
    }
    r.keep_end_label = false;
    if (f.dragging_at_end)
        r.suffix = f.end_returned ? "; then OnEndDrag ended the drag" : "; OnEndDrag, called to end the drag, failed too";
    else
        r.suffix = f.end_returned ? "; the drag had already ended, so OnEndDrag did nothing (draggingAtEnd:false: " REOPEN ")"
                                  : "; the drag had already ended, and OnEndDrag failed too (draggingAtEnd:false: " REOPEN ")";
    return r;
}

const char *wl3_uidrop_parse_raycast(int argc, const char *const *argv, const char **path) {
    size_t n;
    if (argc != 1) return WL3_UIDROP_RAYCAST_USAGE;
    n = strlen(argv[0]);
    if (!n || n > WL3_UIDROP_PATH_MAX) return WL3_UIDROP_RAYCAST_USAGE;
    *path = argv[0];
    return NULL;
}

/* RaycastResult (dump/dump.cs): m_GameObject 0x0, module 0x8, depth 0x18, sortingLayer 0x1C, sortingOrder 0x20. */
wl3_uidrop_hit wl3_uidrop_read_hit(const unsigned char *record) {
    wl3_uidrop_hit h;
    memcpy(&h.object, record, sizeof(h.object));
    memcpy(&h.raycaster, record + 0x8, sizeof(h.raycaster));
    memcpy(&h.depth, record + 0x18, sizeof(h.depth));
    memcpy(&h.sorting_layer, record + 0x1C, sizeof(h.sorting_layer));
    memcpy(&h.sorting_order, record + 0x20, sizeof(h.sorting_order));
    return h;
}

bool wl3_uidrop_path_has_part(const char *path, const char *part) {
    size_t n = strlen(part);
    const char *p = path;
    if (!n) return false;
    for (;;) {
        const char *end = strchr(p, '/');
        size_t length = end ? (size_t)(end - p) : strlen(p);
        if (length == n && !strncmp(p, part, n)) return true;
        if (!end) return false;
        p = end + 1;
    }
}

/* RectTransform.GetWorldCorners gives bottom left, top left, top right, bottom right: corners 0 and 2 are opposite. */
void wl3_uidrop_corner_centre(const float corners[12], float centre[3]) {
    int i;
    for (i = 0; i < 3; ++i) centre[i] = (corners[i] + corners[6 + i]) * 0.5f;
}
