#pragma once
#include <stdbool.h>
#include <stddef.h>

typedef enum { WL3_UIDROP_MERCHANT, WL3_UIDROP_INVENTORY } wl3_uidrop_window;
typedef enum { WL3_UIDROP_LIST, WL3_UIDROP_DROP, WL3_UIDROP_DOUBLE_CLICK } wl3_uidrop_action;

typedef struct {
    wl3_uidrop_action action;
    wl3_uidrop_window window;
    const char *uid;
    int slot, doll_steps;
} wl3_uidrop_request;

#define WL3_UIDROP_UID_MAX 127u
#define WL3_UIDROP_MAX_DOLL_STEPS 12
#define WL3_UIDROP_DROP_USAGE                                                                                             \
    "usage: ui_drop <merchant|inventory> [<item uid> <doll slot: 1..33 or EquipmentSlot name> [next|previous <1..12>]]"
#define WL3_UIDROP_CLICK_USAGE "usage: ui_double_click inventory <item uid>"

const char *wl3_uidrop_parse_drop(int argc, const char *const *argv, wl3_uidrop_request *out);
const char *wl3_uidrop_parse_double_click(int argc, const char *const *argv, wl3_uidrop_request *out);

int wl3_uidrop_slot_parse(const char *text);
const char *wl3_uidrop_slot_name(int slot);

typedef struct { bool matches, shown; } wl3_uidrop_candidate;
typedef enum { WL3_UIDROP_FOUND, WL3_UIDROP_NONE, WL3_UIDROP_HIDDEN, WL3_UIDROP_AMBIGUOUS } wl3_uidrop_pick_kind;
typedef struct { wl3_uidrop_pick_kind kind; size_t index; } wl3_uidrop_pick;
wl3_uidrop_pick wl3_uidrop_pick_shown(const wl3_uidrop_candidate *candidates, size_t count);

typedef struct { bool started, step_failed, end_returned, dragging_at_end; } wl3_uidrop_drag_facts;
typedef struct {
    bool end_failed, keep_end_label;
    const char *suffix, *dragging_at_end;
} wl3_uidrop_drag_end;
wl3_uidrop_drag_end wl3_uidrop_report_drag_end(wl3_uidrop_drag_facts facts);

#define WL3_UIDROP_PATH_MAX 2047u
#define WL3_UIDROP_RAYCAST_USAGE "usage: ui_raycast <a GameObject's path, as ui_list gives it>"
#define WL3_UIDROP_ERROR_ANCHOR "Error Notification Anchor"
#define WL3_UIDROP_HIT_SIZE 0x48u
const char *wl3_uidrop_parse_raycast(int argc, const char *const *argv, const char **path);

typedef struct { void *object, *raycaster; int depth, sorting_layer, sorting_order; } wl3_uidrop_hit;
wl3_uidrop_hit wl3_uidrop_read_hit(const unsigned char *record);
bool wl3_uidrop_path_has_part(const char *path, const char *part);
void wl3_uidrop_corner_centre(const float corners[12], float centre[3]);
