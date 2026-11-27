#include "combat_aim_pose_logic.h"
#include "combat_move_sync_logic.h"
#include "ping_logic.h"
#include <string.h>

static void put32(unsigned char *p, uint32_t v) {
    p[0] = (unsigned char)v;
    p[1] = (unsigned char)(v >> 8);
    p[2] = (unsigned char)(v >> 16);
    p[3] = (unsigned char)(v >> 24);
}
static uint32_t get32(const unsigned char *p) {
    return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}
static bool ready_state(int state) { return state > WL3_AIM_STATE_NONE && state <= WL3_AIM_STATE_HIGH_BACK; }
const char *wl3_aim_what_name(wl3_aim_what what) {
    switch (what) {
    case WL3_AIM_POSE: return "pose";
    case WL3_AIM_CLEAR: return "clear";
    }
    return "?";
}
bool wl3_aim_msg_ok(const wl3_aim_msg *m) {
    static const float origin[3] = {0.0f, 0.0f, 0.0f};
    if (!m || !m->zone_id || !m->character || wl3_phase_slot(m->owner) < 0) return false;
    switch (m->what) {
    case WL3_AIM_POSE: return ready_state(m->state) && wl3_ping_position_ok(m->point);
    case WL3_AIM_CLEAR: return m->state == WL3_AIM_STATE_NONE && !memcmp(m->point, origin, sizeof(origin));
    }
    return false;
}
bool wl3_aim_encode(unsigned char out[WL3_AIM_WIRE_SIZE], unsigned kind, const wl3_aim_msg *m) {
    if (!out || (kind != WL3_AIM_KIND_REQUEST && kind != WL3_AIM_KIND_SHOW) || !wl3_aim_msg_ok(m)) return false;
    memset(out, 0, WL3_AIM_WIRE_SIZE);
    out[0] = 'C';
    out[1] = 'A';
    out[2] = WL3_AIM_WIRE_VERSION;
    out[3] = (unsigned char)kind;
    put32(out + 4, m->zone_id);
    put32(out + 8, m->character);
    put32(out + 12, m->seq);
    out[16] = (unsigned char)wl3_phase_slot(m->owner);
    out[17] = (unsigned char)m->what;
    out[18] = (unsigned char)m->state;
    memcpy(out + 20, m->point, sizeof(m->point));
    put32(out + 32, m->count);
    return true;
}
bool wl3_aim_decode(const unsigned char *in, size_t length, unsigned kind, wl3_aim_msg *m) {
    wl3_aim_msg d;
    if (!in || !m || length != WL3_AIM_WIRE_SIZE || in[0] != 'C' || in[1] != 'A' || in[2] != WL3_AIM_WIRE_VERSION || in[3] != kind || in[19])
        return false;
    memset(&d, 0, sizeof(d));
    d.zone_id = get32(in + 4);
    d.character = get32(in + 8);
    d.seq = get32(in + 12);
    d.owner = wl3_phase_slot_faction(in[16]);
    d.what = (wl3_aim_what)in[17];
    d.state = in[18];
    memcpy(d.point, in + 20, sizeof(d.point));
    d.count = get32(in + 32);
    if (!wl3_aim_msg_ok(&d)) return false;
    *m = d;
    return true;
}
bool wl3_aim_behind(uint32_t copy_count, uint32_t msg_count, bool next_ran, uint64_t next_age_ms) {
    return (int32_t)(copy_count - msg_count) > 0 && next_ran && next_age_ms < WL3_MS_IN_FLIGHT_MS;
}

const char *wl3_aim_send_name(wl3_aim_send send) {
    switch (send) {
    case WL3_AIM_SEND_NONE: return "none";
    case WL3_AIM_SEND_START: return "start";
    case WL3_AIM_SEND_CHANGE: return "change";
    case WL3_AIM_SEND_HELD: return "held";
    }
    return "?";
}
wl3_aim_send wl3_aim_prearm_due(wl3_aim_sender *s, uint32_t zone_id, int state, const float point[3], uint64_t now_ms) {
    if (!ready_state(state) || !zone_id) return WL3_AIM_SEND_NONE;
    if (!s->armed || s->zone_id != zone_id) return WL3_AIM_SEND_START;
    if (s->state == state) {
        s->held = false;
        return WL3_AIM_SEND_NONE;
    }
    if (now_ms - s->sent_ms >= WL3_AIM_GAP_MS) return WL3_AIM_SEND_CHANGE;
    s->held = true;
    s->held_state = state;
    memcpy(s->held_point, point, sizeof(s->held_point));
    return WL3_AIM_SEND_HELD;
}
bool wl3_aim_held_due(const wl3_aim_sender *s, uint32_t zone_id, uint64_t now_ms) {
    return s->held && s->armed && zone_id && s->zone_id == zone_id && now_ms - s->sent_ms >= WL3_AIM_GAP_MS;
}
void wl3_aim_pose_sent(wl3_aim_sender *s, uint32_t zone_id, int state, uint64_t now_ms) {
    s->armed = true;
    s->held = false;
    s->zone_id = zone_id;
    s->state = state;
    s->sent_ms = now_ms;
}
void wl3_aim_sender_cleared(wl3_aim_sender *s) {
    s->armed = s->held = false;
    s->state = WL3_AIM_STATE_NONE;
}

/* Each row: the call or jump's VA - 0x180000000, from re/xrefs.py and disassembly (the runtime test checks them against
 * the image). */
const uint32_t wl3_aim_target_rva[WL3_AIM_TARGETS] = {0xAB9A20u, 0x8185F0u, 0xBC6730u, 0xBD6930u, 0xBD9D10u};
const wl3_aim_site_row wl3_aim_site_rows[] = {
    {0x7FF776u, WL3_AIM_AT_CLEAR_COVER, WL3_AIM_CALLER_UNSELECT, "Pc$$Unselect"},
    {0x834842u, WL3_AIM_AT_CLEAR_COVER, WL3_AIM_CALLER_UNSELECT, "Mob$$Unselect"},
    {0xABB3B8u, WL3_AIM_AT_CLEAR_COVER, WL3_AIM_CALLER_SHARED, "MobAnimManager$$EnterCover"},
    {0xABB435u, WL3_AIM_AT_CLEAR_COVER, WL3_AIM_CALLER_SHARED, "MobAnimManager$$EnterCover"},
    {0xABB4C8u, WL3_AIM_AT_CLEAR_COVER, WL3_AIM_CALLER_SHARED, "MobAnimManager$$EnterCover"},
    {0xABB7BEu, WL3_AIM_AT_CLEAR_COVER, WL3_AIM_CALLER_SHARED, "MobAnimManager$$ExitCover"},
    {0xEB442Bu, WL3_AIM_AT_CLEAR_COVER, WL3_AIM_CALLER_SHARED, "AIAction_ExitCoverReadyAnimation$$Activate"},
    {0x818606u, WL3_AIM_AT_CLEAR_COVER, WL3_AIM_CALLER_JUMP, "Mob$$ClearHighCoverAimPosition"},
    {0xBC68B7u, WL3_AIM_AT_CLEAR_HIGH, WL3_AIM_CALLER_CANCEL, "InputManager$$ClearActiveAbility"},
    /* After an attack's command, with no ClearCursor before it: AbilityOrAreaAttack after
     * CallCmdAbilityAreaAttack(WithThrow); AttackCurrentTarget after CallCmdAttackMeleePath (+0x365), after the ability
     * attacks (+0xd70), and in the precision strike branch after CallCmdAttack (0x180BC4295), CallCmdAreaAttack
     * (0x180BC43D4) or CallCmdAttackMeleePath, through 0x180BC4604, and after its can't-attack print (+0x1449); the precision
     * strike window's closing fanfare after DoUseAbility. */
    {0xBC1FFBu, WL3_AIM_AT_CLEAR_ABILITY, WL3_AIM_CALLER_ATTACK, "InputManager$$AbilityOrAreaAttack"},
    {0xBC3525u, WL3_AIM_AT_CLEAR_ABILITY, WL3_AIM_CALLER_ATTACK, "InputManager$$AttackCurrentTarget"},
    {0xBC3F30u, WL3_AIM_AT_CLEAR_ABILITY, WL3_AIM_CALLER_ATTACK, "InputManager$$AttackCurrentTarget"},
    {0xBC4609u, WL3_AIM_AT_CLEAR_ABILITY, WL3_AIM_CALLER_ATTACK, "InputManager$$AttackCurrentTarget"},
    {0x9E2747u, WL3_AIM_AT_CLEAR_ABILITY, WL3_AIM_CALLER_ATTACK, "InXile.UI.WL3.PrecisionStrikeWindow.<DoClosingFanfare>d__61$$MoveNext"},
    /* AbilityInstance.Activate of the clicked ability follows, which reaches CursorManager.ActivateAbility's new aim. */
    {0xA9A689u, WL3_AIM_AT_CLEAR_ABILITY, WL3_AIM_CALLER_SWITCH, "InXile.UI.WL3.BaseAbilityButtonController$$OnButtonClicked"},
    /* No ability is activated and no aim started after these in their call. ActivateAbility's is its refusal of the ability
     * it activates (after the no-target text and the negative sound), on its way out. */
    {0x831D95u, WL3_AIM_AT_CLEAR_ABILITY, WL3_AIM_CALLER_CANCEL, "Mob$$StartCombat_Client"},
    {0x929648u, WL3_AIM_AT_CLEAR_ABILITY, WL3_AIM_CALLER_CANCEL, "CursorManager$$ActivateAbility"},
    {0x92F18Cu, WL3_AIM_AT_CLEAR_ABILITY, WL3_AIM_CALLER_CANCEL, "CursorManager$$OnCutsceneStateChange"},
    {0xBD2ABFu, WL3_AIM_AT_CLEAR_ABILITY, WL3_AIM_CALLER_CANCEL, "InputManager$$OnButtonDown"},
    {0xBD2B14u, WL3_AIM_AT_CLEAR_ABILITY, WL3_AIM_CALLER_CANCEL, "InputManager$$OnButtonDown"},
    {0xBD3E1Du, WL3_AIM_AT_CLEAR_ABILITY, WL3_AIM_CALLER_CANCEL, "InputManager$$OnRightClickDown"},
    {0xBD4444u, WL3_AIM_AT_CLEAR_ABILITY, WL3_AIM_CALLER_CANCEL, "InputManager$$OnRightClickUp"},
    {0xBD50DBu, WL3_AIM_AT_CLEAR_ABILITY, WL3_AIM_CALLER_CANCEL, "InputManager$$ResetToPc"},
    {0xBDA156u, WL3_AIM_AT_CLEAR_ABILITY, WL3_AIM_CALLER_CANCEL, "InputManager$$ToggleTargetingMode"},
    {0xCD33C3u, WL3_AIM_AT_CLEAR_ABILITY, WL3_AIM_CALLER_CANCEL, "Equipment$$SwapPrimaryAndSecondaryWeapon"},
    {0xF51D69u, WL3_AIM_AT_CLEAR_ABILITY, WL3_AIM_CALLER_CANCEL, "InXile.UI.WL3.CombatTargetingWindow$$Hide"},
    {0x9C848Fu, WL3_AIM_AT_CLEAR_ABILITY, WL3_AIM_CALLER_JUMP, "InXile.UI.WL3.Window$$OnCanvasEnable"},
    {0x9C8671u, WL3_AIM_AT_CLEAR_ABILITY, WL3_AIM_CALLER_JUMP, "InXile.UI.WL3.Window$$OnEnable"},
    /* SetAttackMode(false, startingAttack true) after an attack's command: AbilityOrAreaAttack's, AttackCurrentTarget's
     * after its ClearCursor, OnButtonDown's after AcceptInputAtPoint. */
    {0xBC201Fu, WL3_AIM_AT_SET_ATTACK_MODE, WL3_AIM_CALLER_ATTACK, "InputManager$$AbilityOrAreaAttack"},
    {0xBC4072u, WL3_AIM_AT_SET_ATTACK_MODE, WL3_AIM_CALLER_ATTACK, "InputManager$$AttackCurrentTarget"},
    {0xBD280Fu, WL3_AIM_AT_SET_ATTACK_MODE, WL3_AIM_CALLER_ATTACK, "InputManager$$OnButtonDown"},
    /* ClearActiveAbility's own (its hook covers it, and its ClearCursor ran first), OnButtonDown's SetAttackMode(true, ...),
     * SetSelectedPc's toggle at a selection change (Pc.Unselect's clear). */
    {0xBC68DEu, WL3_AIM_AT_SET_ATTACK_MODE, WL3_AIM_CALLER_OTHER, "InputManager$$ClearActiveAbility"},
    {0xBD2C6Cu, WL3_AIM_AT_SET_ATTACK_MODE, WL3_AIM_CALLER_OTHER, "InputManager$$OnButtonDown"},
    {0xBD7EDDu, WL3_AIM_AT_SET_ATTACK_MODE, WL3_AIM_CALLER_OTHER, "InputManager$$SetSelectedPc"},
    /* ToggleAttackMode's SetAttackMode(!isInAttackMode, false, ...), for its callers below. */
    {0xBD9D7Fu, WL3_AIM_AT_SET_ATTACK_MODE, WL3_AIM_CALLER_CANCEL, "InputManager$$ToggleAttackMode"},
    /* ToggleAttackMode's callers, told apart at its entry: the CANCEL above holds only while none of them follows an
     * attack's command, and not for a SWITCH. CANCEL may leave attack mode (OnButtonDown's Cancel, HUDController's
     * OnButtonUp, DoAttack's no-gamepad and precision toggles); CursorManager.ActivateAbility's comes after the new cone's
     * TargetingCone.ActivateAiming, with a gamepad; CombatTargetingWindow's two calls only enter it (each behind
     * isInAttackMode == 0). */
    {0x903DBEu, WL3_AIM_AT_TOGGLE_ATTACK_MODE, WL3_AIM_CALLER_CANCEL, "InXile.UI.WL3.HUDController$$OnButtonUp"},
    {0x9043D2u, WL3_AIM_AT_TOGGLE_ATTACK_MODE, WL3_AIM_CALLER_JUMP, "InXile.UI.WL3.HUDController$$OnToggleAttackModeClicked"},
    {0x9290ADu, WL3_AIM_AT_TOGGLE_ATTACK_MODE, WL3_AIM_CALLER_SWITCH, "CursorManager$$ActivateAbility"},
    {0xBC7151u, WL3_AIM_AT_TOGGLE_ATTACK_MODE, WL3_AIM_CALLER_JUMP, "InputManager$$DoAttack"},
    {0xBC7369u, WL3_AIM_AT_TOGGLE_ATTACK_MODE, WL3_AIM_CALLER_JUMP, "InputManager$$DoAttack"},
    {0xBC7615u, WL3_AIM_AT_TOGGLE_ATTACK_MODE, WL3_AIM_CALLER_CANCEL, "InputManager$$DoAttack"},
    {0xBD2AF8u, WL3_AIM_AT_TOGGLE_ATTACK_MODE, WL3_AIM_CALLER_CANCEL, "InputManager$$OnButtonDown"},
    {0xF51A64u, WL3_AIM_AT_TOGGLE_ATTACK_MODE, WL3_AIM_CALLER_OTHER, "InXile.UI.WL3.CombatTargetingWindow$$CheckIfCurrentTargetIsValid"},
    {0xF520E7u, WL3_AIM_AT_TOGGLE_ATTACK_MODE, WL3_AIM_CALLER_OTHER, "InXile.UI.WL3.CombatTargetingWindow$$InitAttackTarget"},
};
const size_t wl3_aim_site_row_count = sizeof(wl3_aim_site_rows) / sizeof(wl3_aim_site_rows[0]);
wl3_aim_caller wl3_aim_caller_at(wl3_aim_target target, uint32_t ret_rva) {
    for (size_t i = 0; i < wl3_aim_site_row_count; ++i) {
        const wl3_aim_site_row *r = &wl3_aim_site_rows[i];
        if (r->target == target && r->caller != WL3_AIM_CALLER_JUMP && r->site + 5u == ret_rva) return r->caller;
    }
    return WL3_AIM_CALLER_UNLISTED;
}
const char *wl3_aim_caller_name(wl3_aim_caller caller) {
    switch (caller) {
    case WL3_AIM_CALLER_UNLISTED: return "unlisted";
    case WL3_AIM_CALLER_CANCEL: return "cancel";
    case WL3_AIM_CALLER_SWITCH: return "switch";
    case WL3_AIM_CALLER_ATTACK: return "attack";
    case WL3_AIM_CALLER_SHARED: return "shared";
    case WL3_AIM_CALLER_UNSELECT: return "unselect";
    case WL3_AIM_CALLER_OTHER: return "other";
    case WL3_AIM_CALLER_JUMP: return "jump";
    }
    return "?";
}

wl3_aim_clear_kind wl3_aim_clear_kind_at(uint32_t ret_rva, bool own_cancel) {
    if (own_cancel) return WL3_AIM_CLEAR_CANCEL;
    switch (wl3_aim_caller_at(WL3_AIM_AT_CLEAR_COVER, ret_rva)) {
    case WL3_AIM_CALLER_UNSELECT: return WL3_AIM_CLEAR_UNSELECT;
    case WL3_AIM_CALLER_UNLISTED:
        return wl3_aim_caller_at(WL3_AIM_AT_CLEAR_HIGH, ret_rva) == WL3_AIM_CALLER_CANCEL ? WL3_AIM_CLEAR_CANCEL : WL3_AIM_CLEAR_SHARED;
    case WL3_AIM_CALLER_CANCEL:
    case WL3_AIM_CALLER_SWITCH:
    case WL3_AIM_CALLER_ATTACK:
    case WL3_AIM_CALLER_SHARED:
    case WL3_AIM_CALLER_OTHER:
    case WL3_AIM_CALLER_JUMP: break;
    }
    return WL3_AIM_CLEAR_SHARED;
}
const char *wl3_aim_clear_kind_name(wl3_aim_clear_kind kind) {
    switch (kind) {
    case WL3_AIM_CLEAR_SHARED: return "shared";
    case WL3_AIM_CLEAR_UNSELECT: return "unselect";
    case WL3_AIM_CLEAR_CANCEL: return "cancel";
    }
    return "?";
}
bool wl3_aim_clear_sends(const wl3_aim_sender *s, wl3_aim_clear_kind kind, bool posed) {
    return kind != WL3_AIM_CLEAR_SHARED && (posed || (s && s->armed));
}

bool wl3_aim_cancel_clears(bool aiming_at_entry, uint32_t ret_rva) {
    return aiming_at_entry && wl3_aim_caller_at(WL3_AIM_AT_CLEAR_ABILITY, ret_rva) == WL3_AIM_CALLER_CANCEL;
}
bool wl3_aim_mode_exit_clears(bool aiming_at_entry, bool was_attack_mode, bool attacking, bool starting_attack, uint32_t ret_rva,
                              uint32_t toggle_ret_rva) {
    return aiming_at_entry && was_attack_mode && !attacking && !starting_attack &&
           wl3_aim_caller_at(WL3_AIM_AT_SET_ATTACK_MODE, ret_rva) == WL3_AIM_CALLER_CANCEL &&
           wl3_aim_caller_at(WL3_AIM_AT_TOGGLE_ATTACK_MODE, toggle_ret_rva) != WL3_AIM_CALLER_SWITCH;
}
int wl3_aim_restore_state(const wl3_aim_cancel_mark *mark, uint32_t frame, int answer) {
    return mark && mark->set && mark->frame == frame && ready_state(mark->state) && mark->state == answer ? mark->state : 0;
}

wl3_aim_arrival wl3_aim_on_arrival(wl3_aim_copy *c, const wl3_aim_msg *m, uint32_t copy_count, uint64_t now_ms) {
    wl3_aim_arrival verdict = WL3_AIM_ARRIVED;
    if (c->pending) verdict = c->msg.what == WL3_AIM_POSE && m->what == WL3_AIM_CLEAR ? WL3_AIM_ARRIVED_CLEARING : WL3_AIM_ARRIVED_REPLACING;
    c->pending = true;
    c->msg = *m;
    c->arrived_ms = now_ms;
    c->taken_count = copy_count;
    return verdict;
}
const char *wl3_aim_drop_name(wl3_aim_drop why) {
    switch (why) {
    case WL3_AIM_DROP_ACTION: return "an action started";
    case WL3_AIM_DROP_CLEAR_ARRIVED: return "a clear arrived";
    case WL3_AIM_DROP_FIGHT_END: return "the fight ended";
    case WL3_AIM_DROP_OTHER_FIGHT: return "the copy is in another fight";
    case WL3_AIM_DROP_BEHIND: return "the copy ran a later command";
    case WL3_AIM_DROPS: break;
    }
    return "?";
}
static bool drop(wl3_aim_copy *c) {
    bool had = c->pending;
    c->pending = false;
    return had;
}
bool wl3_aim_on_action(wl3_aim_copy *c) { return drop(c); }
bool wl3_aim_on_fight_end(wl3_aim_copy *c) { return drop(c); }
void wl3_aim_on_local_clear(wl3_aim_copy *c, uint32_t frame) {
    c->cleared = true;
    c->cleared_frame = frame;
}
wl3_aim_step wl3_aim_copy_step(wl3_aim_copy *c, const wl3_aim_copy_facts *f, uint64_t now_ms) {
    wl3_aim_step step;
    memset(&step, 0, sizeof(step));
    if (!c->pending) return step;
    step.msg = c->msg;
    step.waited_ms = now_ms - c->arrived_ms;
    if (!f->zone_id || f->zone_id != c->msg.zone_id) {
        c->pending = false;
        step.verdict = WL3_AIM_STEP_DROP;
        step.why = WL3_AIM_DROP_OTHER_FIGHT;
    } else if ((int32_t)(f->count - c->taken_count) > 0) {
        c->pending = false;
        step.verdict = WL3_AIM_STEP_DROP;
        step.why = WL3_AIM_DROP_BEHIND;
    } else if (!f->settled) {
        step.verdict = WL3_AIM_STEP_WAIT;
    } else if (c->msg.what == WL3_AIM_POSE && c->cleared && f->frame - c->cleared_frame < WL3_AIM_HOLD_FRAMES) {
        step.verdict = WL3_AIM_STEP_HOLD;
    } else {
        c->pending = false;
        step.verdict = WL3_AIM_STEP_APPLY;
    }
    return step;
}

const char *wl3_aim_verdict_name(wl3_aim_verdict verdict) {
    switch (verdict) {
    case WL3_AIM_ACCEPT: return "accept";
    case WL3_AIM_NOT_PLAYER: return "not-a-player";
    case WL3_AIM_FORGED: return "another-owner";
    case WL3_AIM_OWN: return "own-pose";
    case WL3_AIM_NO_CHARACTER: return "no-character";
    case WL3_AIM_NOT_OWNERS: return "not-the-owners";
    case WL3_AIM_NOT_IN_FIGHT: return "not-in-that-fight";
    case WL3_AIM_STALE: return "stale";
    case WL3_AIM_BEHIND: return "behind-the-copy";
    case WL3_AIM_VERDICTS: break;
    }
    return "?";
}
static wl3_aim_verdict judge_character_and_seq(const wl3_aim_seen *seen, const wl3_aim_character *c, const wl3_aim_msg *m) {
    int slot = wl3_phase_slot(m->owner);
    if (!c || !c->found) return WL3_AIM_NO_CHARACTER;
    if (c->faction != m->owner) return WL3_AIM_NOT_OWNERS;
    if (!c->zone_id || c->zone_id != m->zone_id) return WL3_AIM_NOT_IN_FIGHT;
    if (seen->zone_id[slot] == m->zone_id && (int32_t)(m->seq - seen->seq[slot]) <= 0) return WL3_AIM_STALE;
    if (wl3_aim_behind(c->count, m->count, c->next_ran, c->next_age_ms)) return WL3_AIM_BEHIND;
    return WL3_AIM_ACCEPT;
}
wl3_aim_verdict wl3_aim_host_judge(const wl3_aim_seen *seen, int sender, const wl3_aim_character *c, const wl3_aim_msg *m) {
    if (wl3_phase_slot(sender) < 0) return WL3_AIM_NOT_PLAYER;
    if (m->owner != sender) return WL3_AIM_FORGED;
    return judge_character_and_seq(seen, c, m);
}
wl3_aim_verdict wl3_aim_peer_judge(const wl3_aim_seen *seen, int local, const wl3_aim_character *c, const wl3_aim_msg *m) {
    if (m->owner == local) return WL3_AIM_OWN;
    return judge_character_and_seq(seen, c, m);
}
void wl3_aim_record(wl3_aim_seen *seen, const wl3_aim_msg *m) {
    int slot = wl3_phase_slot(m->owner);
    seen->zone_id[slot] = m->zone_id;
    seen->seq[slot] = m->seq;
}
wl3_aim_route wl3_aim_route_for(bool host, int owner, int local) {
    if (!host) return WL3_AIM_TO_HOST;
    return owner == local ? WL3_AIM_TO_ALL_GUESTS : WL3_AIM_TO_OTHER_GUESTS;
}

const char *wl3_aim_refusal_name(wl3_aim_refusal why) {
    switch (why) {
    case WL3_AIM_REFUSE_NOT_IN_COVER: return "not in cover";
    case WL3_AIM_REFUSE_CANNOT_AIM: return "can't aim out of cover here";
    case WL3_AIM_REFUSE_CALL: return "the call failed";
    case WL3_AIM_REFUSALS: break;
    }
    return "?";
}
static void stats_start(wl3_aim_stats *s, uint32_t zone_id, uint64_t now_ms) {
    memset(s, 0, sizeof(*s));
    s->zone_id = zone_id;
    s->last_ms = now_ms;
}
bool wl3_aim_stats_any(const wl3_aim_stats *s) {
    wl3_aim_stats blank;
    memset(&blank, 0, sizeof(blank));
    blank.zone_id = s->zone_id;
    blank.written = s->written;
    blank.last_ms = s->last_ms;
    blank.written_ms = s->written_ms;
    blank.late = s->late;
    return memcmp(&blank, s, sizeof(blank)) != 0;
}
wl3_aim_stats *wl3_aim_stats_for(wl3_aim_stats_book *b, uint32_t zone_id, uint64_t now_ms, wl3_aim_stats *flushed) {
    size_t i, free_slot = WL3_AIM_FIGHTS, oldest = 0;
    wl3_aim_stats *s = NULL;
    memset(flushed, 0, sizeof(*flushed));
    if (!zone_id) return NULL;
    for (i = 0; i < WL3_AIM_FIGHTS && !s; ++i) {
        if (b->fight[i].zone_id == zone_id) s = &b->fight[i];
        else if (!b->fight[i].zone_id) {
            if (free_slot == WL3_AIM_FIGHTS) free_slot = i;
        } else if (!b->fight[oldest].zone_id || b->fight[i].last_ms < b->fight[oldest].last_ms)
            oldest = i;
    }
    if (s && s->written && now_ms - s->written_ms < WL3_AIM_LATE_MS) {
        ++s->late;
        return NULL;
    }
    if (s && !s->written) {
        s->last_ms = now_ms;
        return s;
    }
    if (!s) s = &b->fight[free_slot < WL3_AIM_FIGHTS ? free_slot : oldest];
    if (s->zone_id) *flushed = *s;
    stats_start(s, zone_id, now_ms);
    return s;
}
bool wl3_aim_stats_end(wl3_aim_stats_book *b, uint32_t zone_id, uint64_t now_ms, wl3_aim_stats *out) {
    memset(out, 0, sizeof(*out));
    for (size_t i = 0; zone_id && i < WL3_AIM_FIGHTS; ++i) {
        wl3_aim_stats *s = &b->fight[i];
        if (s->zone_id != zone_id || s->written) continue;
        *out = *s;
        stats_start(s, zone_id, now_ms);
        s->written = true;
        s->written_ms = now_ms;
        return true;
    }
    return false;
}
