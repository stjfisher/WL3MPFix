#include "teardown_trigger_logic.h"
#include <stdarg.h>
#include <stdio.h>

wl3_tdt_branch wl3_tdt_branch_of(const wl3_tdt_facts *f) {
    if (!f->server) return WL3_TDT_NOT_SERVER;
    if (!f->zone) return WL3_TDT_NO_ZONE;
    if (!f->square) return WL3_TDT_NO_SQUARE;
    if (f->no_combat_anim) return WL3_TDT_NO_COMBAT_ANIM;
    if (!f->agent) return WL3_TDT_NO_AGENT;
    if (!f->run_speed) return WL3_TDT_NO_RUN_SPEED;
    if (!f->standing) return WL3_TDT_NOT_STANDING;
    if (f->crouched) return WL3_TDT_CROUCHED;
    if (f->off_mesh_link) return WL3_TDT_OFF_MESH_LINK;
    if (!f->placed) return WL3_TDT_NO_POSITION;
    if (!(f->sqr_distance <= WL3_TDT_MAX_SQR_DISTANCE)) return WL3_TDT_TOO_FAR;
    if (!f->hates_party) return WL3_TDT_NO_HATE;
    if (!f->one_square) return WL3_TDT_WIDE;
    if (!f->input) return WL3_TDT_NO_INPUT;
    if (!f->spawned) return WL3_TDT_NOT_SPAWNED;
    if (!f->active_ai) return WL3_TDT_NO_ACTIVE_AI;
    if (!f->able_to_move) return WL3_TDT_CANNOT_MOVE;
    if (!f->unity_agent) return WL3_TDT_NO_UNITY_AGENT;
    if (f->skips_move) return WL3_TDT_SKIPS_MOVE;
    return WL3_TDT_CALLBACK_WALK;
}

typedef struct {
    const char *code, *text;
} branch_words;
static branch_words words_of(wl3_tdt_branch b) {
    branch_words w = {"?", "?"};
    switch (b) {
    case WL3_TDT_CALLBACK_WALK:
        w.code = "callback_walk";
        w.text = "walks it to its own square with the <MoveToGrid_Server>b__396_0 callback";
        break;
    case WL3_TDT_NOT_SERVER:
        w.code = "not_server";
        w.text = "returns at once: this peer isn't the server";
        break;
    case WL3_TDT_NO_ZONE:
        w.code = "no_zone";
        w.text = "returns at once: the NPC isn't in a fight (no combatZone)";
        break;
    case WL3_TDT_NO_SQUARE:
        w.code = "no_square";
        w.text = "raises: the NPC has no current square";
        break;
    case WL3_TDT_NO_COMBAT_ANIM:
        w.code = "no_combat_anim";
        w.text = "warps it: Npc.noCombatAnim is set";
        break;
    case WL3_TDT_NO_AGENT:
        w.code = "no_agent";
        w.text = "raises: the NPC has no navMeshAgent";
        break;
    case WL3_TDT_NO_RUN_SPEED:
        w.code = "no_run_speed";
        w.text = "warps it: its navMeshAgent's runSpeed is 0";
        break;
    case WL3_TDT_NOT_STANDING:
        w.code = "not_standing";
        w.text = "returns at once: the NPC isn't standing (mobState)";
        break;
    case WL3_TDT_CROUCHED:
        w.code = "crouched";
        w.text = "warps it: the NPC is crouched";
        break;
    case WL3_TDT_OFF_MESH_LINK:
        w.code = "off_mesh_link";
        w.text = "warps it: the NPC is on an off-mesh link";
        break;
    case WL3_TDT_NO_POSITION:
        w.code = "no_position";
        w.text = "isn't called: the NPC's or its square's position doesn't read, so its distance can't be judged";
        break;
    case WL3_TDT_TOO_FAR:
        w.code = "too_far";
        w.text = "warps it: the NPC stands more than 3 m from its square";
        break;
    case WL3_TDT_NO_HATE:
        w.code = "no_hate";
        w.text = "walks it with no callback: the NPC doesn't hate the party (HatesParty)";
        break;
    case WL3_TDT_WIDE:
        w.code = "wide";
        w.text = "walks it with no callback: the NPC is wider than one square";
        break;
    case WL3_TDT_NO_INPUT:
        w.code = "no_input";
        w.text = "raises: LocalPlayer.instance has no input";
        break;
    case WL3_TDT_NOT_SPAWNED:
        w.code = "not_spawned";
        w.text = "queues nothing and runs the callback at once: the NPC hasn't finished spawning (FinishedSpawned), so "
                 "LocalPlayerPartyInput.CommandMove calls its callbacks instead";
        break;
    case WL3_TDT_NO_ACTIVE_AI:
        w.code = "no_active_ai";
        w.text = "queues nothing: the NPC has no active AI, so LocalPlayerPartyInput.CommandMove only logs it";
        break;
    case WL3_TDT_CANNOT_MOVE:
        w.code = "cannot_move";
        w.text = "queues nothing: IsAbleToMove is false, so AIBehaviour_Base.CommandMove returns";
        break;
    case WL3_TDT_NO_UNITY_AGENT:
        w.code = "no_unity_agent";
        w.text = "raises: its navMeshAgent has no Unity NavMeshAgent";
        break;
    case WL3_TDT_SKIPS_MOVE:
        w.code = "skips_move";
        w.text = "queues nothing: ShouldSkipNextCommandMove is set, so AIBehaviour_Base.CommandMove skips the walk";
        break;
    }
    return w;
}
const char *wl3_tdt_branch_code(wl3_tdt_branch b) { return words_of(b).code; }
const char *wl3_tdt_branch_text(wl3_tdt_branch b) { return words_of(b).text; }

const char *wl3_tdt_phase_code(wl3_tdt_phase p) {
    switch (p) {
    case WL3_TDT_IDLE:
        return "idle";
    case WL3_TDT_ARMED:
        return "armed";
    case WL3_TDT_WALKING:
        return "walking";
    }
    return "?";
}

wl3_tdt_tick wl3_tdt_tick_for(wl3_tdt_phase phase, bool loading, bool npc_alive) {
    switch (phase) {
    case WL3_TDT_IDLE:
        return WL3_TDT_WAIT;
    case WL3_TDT_ARMED:
        if (!npc_alive) return WL3_TDT_GONE;
        return loading ? WL3_TDT_FIRE : WL3_TDT_WAIT;
    case WL3_TDT_WALKING:
        return npc_alive ? WL3_TDT_WAIT : WL3_TDT_NO_CALLBACK;
    }
    return WL3_TDT_WAIT;
}

wl3_tdt_callback wl3_tdt_callback_for(wl3_tdt_phase phase, bool armed_npc, bool loading) {
    if (phase != WL3_TDT_WALKING || !armed_npc) return WL3_TDT_PASS;
    return loading ? WL3_TDT_AT_TEARDOWN : WL3_TDT_FINISHED_EARLY;
}

bool wl3_tdt_callback_throws(const wl3_tdt_callback_facts *f) {
    if (!f->anim_manager) return true;
    if (f->spawn_in) return false;
    return f->party_hidden || f->live_pcs <= 0 || !f->input;
}

static const char *or_unknown(const char *s) { return s && *s ? s : "?"; }
static size_t ended(char *out, size_t cap, int n) {
    if (n < 0) {
        out[0] = 0;
        return 0;
    }
    return (size_t)n < cap ? (size_t)n : cap - 1;
}
static size_t appended(char *out, size_t cap, size_t at, const char *fmt, ...) {
    va_list a;
    int n;
    va_start(a, fmt);
    n = vsnprintf(out + at, cap - at, fmt, a);
    va_end(a);
    return at + ended(out + at, cap - at, n);
}
#define WHO_FORMAT "NPC \"%s\" (uid %s, net %u)"
#define WHO_ARGS(w) or_unknown((w)->name), or_unknown((w)->uid), (w)->net

size_t wl3_tdt_format_armed(char *out, size_t cap, const wl3_tdt_who *who, bool hide_party) {
    if (!out || !cap) return 0;
    return ended(out, cap,
                 snprintf(out, cap, WHO_FORMAT " armed: at the next load's first frame Mob.MoveToGrid_Server queues its walk with the "
                          "<MoveToGrid_Server>b__396_0 callback, which its teardown then runs%s",
                          WHO_ARGS(who), hide_party ? "; no_party: Game.pcs reads empty while that callback runs" : ""));
}

size_t wl3_tdt_format_fired(char *out, size_t cap, const wl3_tdt_who *who, wl3_tdt_branch branch, bool queued,
                             const wl3_tdt_who *walkers, int kept, int total) {
    size_t n;
    int i;
    if (!out || !cap) return 0;
    if (branch != WL3_TDT_CALLBACK_WALK)
        n = ended(out, cap, snprintf(out, cap, WHO_FORMAT ": the load started, but Mob.MoveToGrid_Server %s; disarmed", WHO_ARGS(who),
                                     wl3_tdt_branch_text(branch)));
    else if (!queued)
        n = ended(out, cap, snprintf(out, cap, WHO_FORMAT ": the load started, but Mob.MoveToGrid_Server left no walk with a finish "
                                     "callback in the NPC's AI; disarmed", WHO_ARGS(who)));
    else
        n = ended(out, cap,
                  snprintf(out, cap, WHO_FORMAT ": the load started; Mob.MoveToGrid_Server queued its walk with the "
                           "<MoveToGrid_Server>b__396_0 callback. No AI update runs while the game loads, so the walk stays queued "
                           "until the NPC's teardown (or another clear of its AI) shuts it down and runs the callback", WHO_ARGS(who)));
    n = appended(out, cap, n, "; walks with a finish callback already queued at this frame: %s", total > 0 ? "" : "none");
    for (i = 0; i < kept && i < total; ++i) n = appended(out, cap, n, "%s" WHO_FORMAT, i ? ", " : "", WHO_ARGS(&walkers[i]));
    if (total > kept) n = appended(out, cap, n, " and %d more", total - kept);
    return n;
}

size_t wl3_tdt_format_callback(char *out, size_t cap, const wl3_tdt_who *who, wl3_tdt_callback kind, const wl3_tdt_callback_facts *f) {
    const char *outcome;
    if (!out || !cap) return 0;
    switch (kind) {
    case WL3_TDT_PASS:
        out[0] = 0;
        return 0;
    case WL3_TDT_FINISHED_EARLY:
        return ended(out, cap, snprintf(out, cap, WHO_FORMAT ": its walk finished before any teardown (the game wasn't loading), so its "
                                        "callback ran as usual; armed again for the next load", WHO_ARGS(who)));
    case WL3_TDT_AT_TEARDOWN:
        break;
    }
    if (!f->anim_manager)
        outcome = "the NPC has no animManager, so the callback raises a NullReferenceException at its first read";
    else if (f->spawn_in)
        outcome = "the NPC has a spawn-in animation, so the callback returns at once and nothing throws";
    else if (wl3_tdt_callback_throws(f))
        outcome = f->party_hidden || f->live_pcs <= 0 ? "FindNearestPcInParty finds no PC, so the callback raises a NullReferenceException"
                                                       : "LocalPlayer.instance has no input, so the callback raises a NullReferenceException";
    else
        outcome = "FindNearestPcInParty finds a PC, so the callback runs to its end and nothing throws (a PC was live when the "
                  "callback ran while loading; if this was the NPC's teardown, arm again with no_party)";
    return ended(out, cap,
                 snprintf(out, cap, WHO_FORMAT ": <MoveToGrid_Server>b__396_0 runs while the game loads, with %d live PCs in Game.pcs%s; %s",
                          WHO_ARGS(who), f->live_pcs, f->party_hidden ? ", hidden by no_party" : "", outcome));
}

size_t wl3_tdt_format_dropped(char *out, size_t cap, const wl3_tdt_who *who, wl3_tdt_tick why, bool loading) {
    const char *text = "?";
    if (!out || !cap) return 0;
    switch (why) {
    case WL3_TDT_WAIT:
    case WL3_TDT_FIRE:
        out[0] = 0;
        return 0;
    case WL3_TDT_GONE:
        text = loading ? "was gone at the load's first frame, before its walk could be queued" : "is gone before any load";
        break;
    case WL3_TDT_NO_CALLBACK:
        text = "was torn down without its walk's callback running";
        break;
    }
    return ended(out, cap, snprintf(out, cap, WHO_FORMAT " %s; disarmed", WHO_ARGS(who), text));
}

size_t wl3_tdt_format_off(char *out, size_t cap, const wl3_tdt_who *who, wl3_tdt_phase phase) {
    const char *text = "?";
    if (!out || !cap) return 0;
    switch (phase) {
    case WL3_TDT_IDLE:
        out[0] = 0;
        return 0;
    case WL3_TDT_ARMED:
        text = "before any load";
        break;
    case WL3_TDT_WALKING:
        text = "with its walk still queued, so its teardown can still run the callback, with no teardown_trigger line";
        break;
    }
    return ended(out, cap, snprintf(out, cap, WHO_FORMAT " disarmed by teardown_trigger off %s", WHO_ARGS(who), text));
}
