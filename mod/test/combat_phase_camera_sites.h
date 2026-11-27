#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* Every call or jump in GameAssembly.dll 1.6.9 into the movers combat_phase_camera's rules judge, with the class that
 * says whether a shared phase gates it and why the others pass, and the methods combat_phase_camera hooks at their
 * entry or invokes. The build-time scan (mod/tools/verify_camera_sites.py) checks the tables against the binary. */
typedef enum {
    WL3_CAM_ROW_WALK,         /* gated: a PC's or the Kodiak's walk-follow */
    WL3_CAM_ROW_AMBUSH,       /* gated: the ambush freeze's follow of its walker */
    WL3_CAM_ROW_FRAME,        /* gated: an attack's framing (AIAction_Attack.Activate) */
    WL3_CAM_ROW_PERCEIVED,    /* gated: the host's snap to an enemy noticing a character */
    WL3_CAM_ROW_TRIGGER,      /* a camera trigger's framing and its undo, behind the trigger's entry hook */
    WL3_CAM_ROW_COVERED,      /* runs only past a gate: combat_phase's FOLLOW gate, or the FRAME or PERCEIVED gate */
    WL3_CAM_ROW_INPUT,        /* the local player's own click, key, gamepad, targeting or selection */
    WL3_CAM_ROW_CUTSCENE,     /* cutscenes, look-ats and their restore */
    WL3_CAM_ROW_SCRIPT,       /* scripted and NPC camera waits, a scripted pause's follow */
    WL3_CAM_ROW_NPC,          /* an NPC's walk (its own, a script's or a warp's; a push from the Kodiak's ram frames no
                               * camera, as CombatFrameAMover frames only an AIAction_Path), turn framing or chain ambush */
    WL3_CAM_ROW_NPC_EVENT,    /* an NPC starting a fight */
    WL3_CAM_ROW_AUTOMATION,   /* the game's automation hooks */
    WL3_CAM_ROW_CONVERSATION, /* a multiplayer conversation's snap, which the owners keep */
    WL3_CAM_ROW_FIGHT_END,    /* the fight is over */
    WL3_CAM_ROW_ROGUE,        /* the rogue companion's follow */
    WL3_CAM_ROW_INTERNAL,     /* one camera mover calling another */
    WL3_CAM_ROW_CLASSES
} wl3_cam_row_class;
typedef struct {
    uint32_t rva;
    bool jump;
    const char *target; /* a wl3_cam_targets name */
    const char *caller; /* re/allmethods.tsv's alphabetically first name at the containing method's start */
    wl3_cam_row_class klass;
} wl3_cam_row;
typedef struct {
    const char *name; /* the method's name with its parameter types, as mod/tools/pe_scan.py labels re/allmethods.tsv's signature */
    uint32_t rva;
} wl3_cam_target;
typedef enum {
    WL3_CAM_ENTRY_HOOKED,     /* one of combat_phase_camera's entry hooks */
    WL3_CAM_ENTRY_LOCAL_TEST, /* combat_phase_camera_debugcmd's entry hook */
    WL3_CAM_ENTRY_INVOKED     /* run by combat_phase_camera through its MethodInfo */
} wl3_cam_entry_class;
typedef struct {
    const char *method;
    uint32_t rva;
    wl3_cam_entry_class klass;
} wl3_cam_entry;

extern const wl3_cam_target wl3_cam_targets[];
extern const size_t wl3_cam_target_count;
extern const wl3_cam_row wl3_cam_rows[];
extern const size_t wl3_cam_row_count;
extern const wl3_cam_entry wl3_cam_entries[];
extern const size_t wl3_cam_entry_count;
const char *wl3_cam_row_class_name(wl3_cam_row_class klass);
const char *wl3_cam_entry_class_name(wl3_cam_entry_class klass);
bool wl3_cam_row_gated(wl3_cam_row_class klass);
