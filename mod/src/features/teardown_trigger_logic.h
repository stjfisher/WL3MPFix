#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* What Mob.MoveToGrid_Server reads, in its order, before it queues the walk whose finish callback is
 * Mob.<MoveToGrid_Server>b__396_0, then what LocalPlayerPartyInput.CommandMove and AIBehaviour_Base.CommandMove need,
 * in theirs, to queue that walk. `placed` is the trigger's own: whether the positions it judges the distance by read. */
typedef struct {
    bool server, zone, square, no_combat_anim, agent, run_speed, standing, crouched, off_mesh_link, placed;
    float sqr_distance;
    bool hates_party, one_square, input, spawned, active_ai, able_to_move, unity_agent, skips_move;
} wl3_tdt_facts;

/* InxileUtils.SqrDistance between the mob and its square above which MoveToGrid_Server warps instead of walking. */
#define WL3_TDT_MAX_SQR_DISTANCE 9.0f

typedef enum {
    WL3_TDT_CALLBACK_WALK,
    WL3_TDT_NOT_SERVER,
    WL3_TDT_NO_ZONE,
    WL3_TDT_NO_SQUARE,
    WL3_TDT_NO_COMBAT_ANIM,
    WL3_TDT_NO_AGENT,
    WL3_TDT_NO_RUN_SPEED,
    WL3_TDT_NOT_STANDING,
    WL3_TDT_CROUCHED,
    WL3_TDT_OFF_MESH_LINK,
    WL3_TDT_NO_POSITION,
    WL3_TDT_TOO_FAR,
    WL3_TDT_NO_HATE,
    WL3_TDT_WIDE,
    WL3_TDT_NO_INPUT,
    WL3_TDT_NOT_SPAWNED,
    WL3_TDT_NO_ACTIVE_AI,
    WL3_TDT_CANNOT_MOVE,
    WL3_TDT_NO_UNITY_AGENT,
    WL3_TDT_SKIPS_MOVE
} wl3_tdt_branch;
wl3_tdt_branch wl3_tdt_branch_of(const wl3_tdt_facts *facts);
const char *wl3_tdt_branch_code(wl3_tdt_branch branch);
const char *wl3_tdt_branch_text(wl3_tdt_branch branch);

typedef enum { WL3_TDT_IDLE, WL3_TDT_ARMED, WL3_TDT_WALKING } wl3_tdt_phase;
const char *wl3_tdt_phase_code(wl3_tdt_phase phase);

typedef enum { WL3_TDT_WAIT, WL3_TDT_FIRE, WL3_TDT_GONE, WL3_TDT_NO_CALLBACK } wl3_tdt_tick;
wl3_tdt_tick wl3_tdt_tick_for(wl3_tdt_phase phase, bool loading, bool npc_alive);

/* No AI update runs while the game loads (Mob.DoMobUpdates returns first, VA 0x18081A11A), so the queued walk can't
 * finish and its callback runs only from AIAction_Move.Shutdown: the NPC's teardown, or any other shutdown of the walk
 * during the load (another AIBehaviour_Base.Clear, AIBehaviour.RemoveActiveAction), which the hook can't tell apart. */
typedef enum { WL3_TDT_PASS, WL3_TDT_AT_TEARDOWN, WL3_TDT_FINISHED_EARLY } wl3_tdt_callback;
wl3_tdt_callback wl3_tdt_callback_for(wl3_tdt_phase phase, bool armed_npc, bool loading);

/* What the callback reads, in its order: animManager (null raises), MobAnimManager.HasSpawnInAnimation (returns), the
 * nearest live PC in Game.pcs, then LocalPlayer.instance.input; a missing PC or input raises. */
typedef struct {
    bool anim_manager, spawn_in;
    int live_pcs;
    bool party_hidden, input;
} wl3_tdt_callback_facts;
bool wl3_tdt_callback_throws(const wl3_tdt_callback_facts *facts);

typedef struct {
    const char *name, *uid;
    uint32_t net;
} wl3_tdt_who;
size_t wl3_tdt_format_armed(char *out, size_t cap, const wl3_tdt_who *who, bool hide_party);
size_t wl3_tdt_format_fired(char *out, size_t cap, const wl3_tdt_who *who, wl3_tdt_branch branch, bool queued,
                             const wl3_tdt_who *walkers, int kept, int total);
size_t wl3_tdt_format_callback(char *out, size_t cap, const wl3_tdt_who *who, wl3_tdt_callback kind, const wl3_tdt_callback_facts *facts);
size_t wl3_tdt_format_dropped(char *out, size_t cap, const wl3_tdt_who *who, wl3_tdt_tick why, bool loading);
size_t wl3_tdt_format_off(char *out, size_t cap, const wl3_tdt_who *who, wl3_tdt_phase phase);
