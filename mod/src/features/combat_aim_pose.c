/* combat_aim_pose: a player's aim pose on the other peers' copies of its character, so an aimed attack starts from the
 * same pose on every copy, and the aim's cancel clears it (docs/COMBAT.md, "A shot's timing on each peer"; the rules in
 * combat_aim_pose_logic.c).
 *
 * - The pre-arm: Mob.SetAimAnimation_LocalClientOnly's call of MobAnimManager.SetCoverReady comes here. That method's only
 *   caller is CursorManager.AdjustCharacterToAimPoint, the aimed cursor modes' local lean-out, and the call is reached
 *   only in low or tall cover with Mob.CanAimOutOfCoverReady(true). For the local player's own character in a fight its
 *   answer goes to the other peers (0x7E45 to the host, which checks and relays it as 0x7E46).
 * - MobAnimManager.ClearCoverReady's entry sees every clear of a ready pose on this peer; the local-only ones of an own
 *   character (a selection change, the aim's cancel) send a clear.
 * - The entries of InputManager.ClearActiveAbility and InputManager.SetAttackMode, for the cancel fix, and of
 *   InputManager.ToggleAttackMode, whose caller tells the SetAttackMode it makes a cancel from a switch.
 * - combat_move_sync's AIBehaviour_PcCombat.AiUpdate hook and combat_queue's AIBehaviour.AddAction hook report each copy's
 *   update and each action it lists; a copy applies a received pose with Mob.SetAimAnimation_LocalClientOnly, or a clear
 *   with Mob.ClearHighCoverAimPosition, at an update that finds it settled.
 * No action is listed, no combatActionState is written, and nothing goes through an RPC or the command queue. */
#include "../core/il2cpp.h"
#include "../game/netmsg.h"
#include "../game/players.h"
#include "ui_api.h"
#include "combat_aim_pose_logic.h"
#include "combat_move_sync_api.h"
#include "combat_queue_api.h"
#include "combat_turnlog_logic.h"
#include <intrin.h>
#include <string.h>
#pragma intrinsic(_ReturnAddress)

#define F(t, p, o) (*(t *)((unsigned char *)(p) + (o)))
#define ANIM_MOB 0x50u
#define ANIM_AIM_READY 0x78u
#define MOB_IN_COMBAT 0x84u
#define MOB_ZONE 0x88u
#define MOB_ANIM 0xC0u
#define MOB_ACTION_STATE 0x120u
#define MOB_IN_COVER 0x138u
#define MOB_COVER_TYPE 0x13Cu
#define MOB_FACTION 0x164u
#define AIB_MOB 0x30u
#define AIB_ACTIONS 0x38u
#define LIST_SIZE 0x18u
#define CURSOR_AIMING 0xA8u
#define INPUT_SELECTED_PC 0x58u
#define INPUT_ATTACK_MODE 0x170u
#define BEHAVIOUR_VIEW 0x28u
#define IDENTITY_NET_ID 0x34u
#define DOING_ACTION 3
#define COVER_SHORT 0
#define COVER_TALL 1
#define SET_COVER_READY_RVA 0xABF6B0u
#define CHARACTERS 32u

typedef int32_t (*set_cover_ready_fn)(void *anim, const float *aim_position, bool instant_aim, const MethodInfo *m);
static wl3_feature combat_aim_pose;

typedef struct {
    uint32_t net, zone_id;
    uint64_t seen_ms;
    wl3_aim_sender send;
    wl3_aim_cancel_mark cancel;
    wl3_aim_copy copy;
} character;
static character characters[CHARACTERS];
static unsigned waiting, holding;
static wl3_aim_seen seen;
static uint32_t own_seq;
static wl3_aim_stats_book book;
static wl3_turnlog_rate info_rate, debug_rate, count_rate;
static bool applying, cancelling, apply_reached;
static int apply_state;
static uint32_t toggle_ret_rva;
static Il2CppClass *pc_class;
static Il2CppClass *(*class_of)(Il2CppObject *);
static bool (*assignable)(Il2CppClass *, Il2CppClass *);
static const MethodInfo *netid_m, *find_m, *set_aim_m, *clear_high_m, *frame_m;

/* ---- logging ---- */
static bool admit(wl3_turnlog_rate *rate, const char *kind, bool debug) {
    unsigned dropped = 0;
    wl3_turnlog_verdict verdict;
    if (debug && !wl3_debug_enabled()) return false;
    verdict = wl3_turnlog_rate_take(rate, GetTickCount64(), &dropped);
    if (verdict == WL3_TURNLOG_DROP) return false;
    if (dropped) wl3_log("combat_aim_pose: %u %s lines were dropped by the rate limit", dropped, kind);
    if (verdict == WL3_TURNLOG_WRITE_LAST) wl3_log("combat_aim_pose: the %s lines reach their limit after this one", kind);
    return true;
}
static bool admit_info(void) { return admit(&info_rate, "info", false); }
static bool admit_debug(void) { return admit(&debug_rate, "debug", true); }
static void reset_lines(wl3_turnlog_rate *rate, const char *kind) {
    if (rate->suppressed) wl3_log("combat_aim_pose: %u %s lines were dropped by the rate limit before the session changed", rate->suppressed, kind);
    memset(rate, 0, sizeof(*rate));
}
static void write_stats(const wl3_aim_stats *s, const char *why) {
    if (!s->zone_id) return;
    if (s->late && admit(&count_rate, "count", false))
        wl3_log("combat_aim_pose: fight %u on this peer: %u events after its line was written", s->zone_id, s->late);
    if (s->written || !wl3_aim_stats_any(s) || !admit(&count_rate, "count", false)) return;
    wl3_log("combat_aim_pose: fight %u on this peer (%s): own poses sent %u (held by the rate limit %u, of them sent at the gap's end %u), "
            "clears sent %u (aim cancels %u, attack mode cancels %u, restored after a re-arm in the cancel's frame %u), send failures %u; "
            "received %u, relayed %u (failed %u), replaced while waiting %u; applied poses %u, clears %u; refused at the apply: %s %u, %s %u, "
            "%s %u; waiting dropped: %s %u, %s %u, %s %u, %s %u, %s %u; refused: %s %u, %s %u, %s %u, %s %u, %s %u, %s %u, %s %u, %s %u",
            s->zone_id, why, s->poses_sent, s->held, s->held_sent, s->clears_sent, s->cancels, s->mode_cancels, s->restored, s->send_failed,
            s->received, s->relayed, s->relay_failed, s->replaced, s->applied_poses, s->applied_clears,
            wl3_aim_refusal_name(WL3_AIM_REFUSE_NOT_IN_COVER), s->refused_at_apply[WL3_AIM_REFUSE_NOT_IN_COVER],
            wl3_aim_refusal_name(WL3_AIM_REFUSE_CANNOT_AIM), s->refused_at_apply[WL3_AIM_REFUSE_CANNOT_AIM], wl3_aim_refusal_name(WL3_AIM_REFUSE_CALL),
            s->refused_at_apply[WL3_AIM_REFUSE_CALL], wl3_aim_drop_name(WL3_AIM_DROP_ACTION), s->dropped[WL3_AIM_DROP_ACTION],
            wl3_aim_drop_name(WL3_AIM_DROP_CLEAR_ARRIVED), s->dropped[WL3_AIM_DROP_CLEAR_ARRIVED], wl3_aim_drop_name(WL3_AIM_DROP_FIGHT_END),
            s->dropped[WL3_AIM_DROP_FIGHT_END], wl3_aim_drop_name(WL3_AIM_DROP_OTHER_FIGHT), s->dropped[WL3_AIM_DROP_OTHER_FIGHT],
            wl3_aim_drop_name(WL3_AIM_DROP_BEHIND), s->dropped[WL3_AIM_DROP_BEHIND], wl3_aim_verdict_name(WL3_AIM_NOT_PLAYER),
            s->refused[WL3_AIM_NOT_PLAYER], wl3_aim_verdict_name(WL3_AIM_FORGED), s->refused[WL3_AIM_FORGED], wl3_aim_verdict_name(WL3_AIM_OWN),
            s->refused[WL3_AIM_OWN], wl3_aim_verdict_name(WL3_AIM_NO_CHARACTER), s->refused[WL3_AIM_NO_CHARACTER],
            wl3_aim_verdict_name(WL3_AIM_NOT_OWNERS), s->refused[WL3_AIM_NOT_OWNERS], wl3_aim_verdict_name(WL3_AIM_NOT_IN_FIGHT),
            s->refused[WL3_AIM_NOT_IN_FIGHT], wl3_aim_verdict_name(WL3_AIM_STALE), s->refused[WL3_AIM_STALE], wl3_aim_verdict_name(WL3_AIM_BEHIND),
            s->refused[WL3_AIM_BEHIND]);
}
static wl3_aim_stats *counts(uint32_t zone_id) {
    static wl3_aim_stats scratch;
    wl3_aim_stats flushed, *s = wl3_aim_stats_for(&book, zone_id, GetTickCount64(), &flushed);
    write_stats(&flushed, "moved out for a later fight");
    if (s) return s;
    memset(&scratch, 0, sizeof(scratch));
    return &scratch;
}
static void flush_all_counts(const char *why) {
    for (size_t i = 0; i < WL3_AIM_FIGHTS; ++i) write_stats(&book.fight[i], why);
    memset(&book, 0, sizeof(book));
}

/* ---- the game's objects ---- */
static bool host(void) { return wl3_local_faction() == 0; }
static bool session_live(void) {
    int local = wl3_local_faction();
    if (!wl3_is_player_faction(local)) return false;
    for (int slot = 0; slot < WL3_PHASE_SLOTS; ++slot) {
        int f = wl3_phase_slot_faction(slot);
        if (f != local && wl3_player_present(f)) return true;
    }
    return false;
}
static bool is_pc(void *o) { return o && class_of && assignable && assignable(pc_class, class_of((Il2CppObject *)o)); }
/* m_MyView stays null until NetworkBehaviour.get_netId first looks the identity up (GetComponent, which can raise for a
 * destroyed object), so that call goes through an invoke that catches. */
static uint32_t net_id_of(void *behaviour) {
    void *view = behaviour ? F(void *, behaviour, BEHAVIOUR_VIEW) : NULL, *boxed = NULL;
    uint32_t *value;
    if (view) return F(uint32_t, view, IDENTITY_NET_ID);
    if (!behaviour || !wl3_ui_invoke_quiet(netid_m, behaviour, NULL, &boxed) || (value = wl3_ui_unbox(boxed)) == NULL) return 0;
    return *value;
}
static uint32_t zone_id_of(void *mob) {
    void *zone = mob && F(bool, mob, MOB_IN_COMBAT) ? F(void *, mob, MOB_ZONE) : NULL;
    return zone ? net_id_of(zone) : 0;
}
static uint32_t count_of(uint32_t net) {
    wl3_ms_info info;
    return wl3_move_sync_query(net, &info) ? info.count : 0;
}
static uint32_t frame_now(void) { return (uint32_t)((int (*)(const MethodInfo *))wl3_method_pointer(frame_m))(frame_m); }
static bool cursor_aiming(void) {
    void *cursor = wl3_ui_singleton("", "CursorManager");
    return cursor && F(bool, cursor, CURSOR_AIMING);
}
static void *mob_for(uint32_t net) {
    void *args[1], *go = NULL;
    args[0] = &net;
    if (!net || !wl3_ui_invoke_checked(find_m, NULL, args, &go) || !go || !wl3_ui_alive(go)) return NULL;
    return wl3_ui_component(go, "", "Mob");
}
static bool settled(void *aib, void *mob) {
    void *list = F(void *, aib, AIB_ACTIONS);
    return (!list || F(int, list, LIST_SIZE) <= 0) && F(int, mob, MOB_ACTION_STATE) != DOING_ACTION;
}
static void count_flags(void) {
    waiting = holding = 0;
    for (size_t i = 0; i < CHARACTERS; ++i) {
        waiting += characters[i].net && characters[i].copy.pending;
        holding += characters[i].net && characters[i].send.held;
    }
}
static character *find(uint32_t net, bool create) {
    size_t i, free_slot = CHARACTERS, oldest = 0;
    if (!net) return NULL;
    for (i = 0; i < CHARACTERS; ++i) {
        if (characters[i].net == net) {
            characters[i].seen_ms = GetTickCount64();
            return &characters[i];
        }
        if (!characters[i].net && free_slot == CHARACTERS) free_slot = i;
        if (characters[i].seen_ms < characters[oldest].seen_ms) oldest = i;
    }
    if (!create) return NULL;
    i = free_slot < CHARACTERS ? free_slot : oldest;
    memset(&characters[i], 0, sizeof(characters[i]));
    characters[i].net = net;
    characters[i].seen_ms = GetTickCount64();
    count_flags();
    return &characters[i];
}
static void session_changed(void) {
    flush_all_counts("the session changed");
    memset(characters, 0, sizeof(characters));
    memset(&seen, 0, sizeof(seen));
    waiting = holding = 0;
    own_seq = (uint32_t)GetTickCount64();
    reset_lines(&info_rate, "info");
    reset_lines(&debug_rate, "debug");
    reset_lines(&count_rate, "count");
}

/* ---- sending (the aimer's peer) ---- */
static bool send_msg(const wl3_aim_msg *m) {
    unsigned char wire[WL3_AIM_WIRE_SIZE];
    if (wl3_aim_route_for(host(), m->owner, wl3_local_faction()) == WL3_AIM_TO_HOST)
        return wl3_aim_encode(wire, WL3_AIM_KIND_REQUEST, m) && wl3_netmsg_send_to_server(WL3_AIM_REQUEST, wire, sizeof(wire));
    return wl3_aim_encode(wire, WL3_AIM_KIND_SHOW, m) && wl3_netmsg_broadcast_to_clients(WL3_AIM_SHOW, wire, sizeof(wire), NULL) >= 0;
}
static bool send_own(character *c, wl3_aim_what what, uint32_t zone_id, int state, const float *point, const char *why) {
    wl3_aim_msg m;
    wl3_aim_stats *s = counts(zone_id);
    memset(&m, 0, sizeof(m));
    m.zone_id = zone_id;
    m.character = c->net;
    m.seq = ++own_seq;
    m.owner = wl3_local_faction();
    m.what = what;
    m.state = what == WL3_AIM_POSE ? state : WL3_AIM_STATE_NONE;
    if (what == WL3_AIM_POSE) memcpy(m.point, point, sizeof(m.point));
    m.count = count_of(c->net);
    if (!send_msg(&m)) {
        ++s->send_failed;
        if (admit_info()) wl3_log("combat_aim_pose: net=%u: this player's %s could not be sent", c->net, wl3_aim_what_name(what));
        return false;
    }
    if (what == WL3_AIM_POSE) ++s->poses_sent;
    else ++s->clears_sent;
    if (admit_debug())
        wl3_debug("combat_aim_pose: net=%u: sent %s %s state=%d seq=%u count=%u fight=%u to %s", c->net, wl3_aim_what_name(what), why, m.state, m.seq,
                  m.count, zone_id, host() ? "the guests" : "the host");
    return true;
}
static void own_prearm(void *anim, void *mob, const float *point, int state) {
    uint32_t zone_id, now_frame;
    character *c;
    int restore;
    wl3_aim_send due;
    if (F(int, mob, MOB_FACTION) != wl3_local_faction() || !is_pc(mob) || !session_live() || !(zone_id = zone_id_of(mob))) return;
    if (!(c = find(net_id_of(mob), true))) return;
    c->zone_id = zone_id;
    now_frame = frame_now();
    if ((restore = wl3_aim_restore_state(&c->cancel, now_frame, state)) != 0) {
        F(int, anim, ANIM_AIM_READY) = restore;
        ++counts(zone_id)->restored;
        if (admit_debug()) wl3_debug("combat_aim_pose: net=%u: re-armed in the cancel's frame %u, so its ready state %d is put back", c->net, now_frame, restore);
    }
    c->cancel.set = false;
    due = wl3_aim_prearm_due(&c->send, zone_id, state, point, GetTickCount64());
    if (due == WL3_AIM_SEND_HELD) ++counts(zone_id)->held;
    if ((due == WL3_AIM_SEND_START || due == WL3_AIM_SEND_CHANGE) && send_own(c, WL3_AIM_POSE, zone_id, state, point, wl3_aim_send_name(due)))
        wl3_aim_pose_sent(&c->send, zone_id, state, GetTickCount64());
    count_flags();
}
static int32_t prearm_redirect(void *anim, const float *point, bool instant, const MethodInfo *m) {
    int32_t state = ((set_cover_ready_fn)wl3_rva(SET_COVER_READY_RVA))(anim, point, instant, m);
    void *mob;
    if (!wl3_feature_active(&combat_aim_pose)) return state;
    if (applying) {
        apply_reached = true;
        apply_state = state;
        return state;
    }
    if (anim && point && (mob = F(void *, anim, ANIM_MOB)) != NULL) own_prearm(anim, mob, point, state);
    return state;
}
static void own_updated(character *c, void *aib, void *mob) {
    uint32_t zone_id = zone_id_of(mob);
    if (!wl3_aim_held_due(&c->send, zone_id, GetTickCount64())) return;
    if (!settled(aib, mob) || !session_live()) {
        c->send.held = false;
    } else if (send_own(c, WL3_AIM_POSE, zone_id, c->send.held_state, c->send.held_point, "held change")) {
        ++counts(zone_id)->held_sent;
        wl3_aim_pose_sent(&c->send, zone_id, c->send.held_state, GetTickCount64());
    }
    count_flags();
}

/* ---- clears (every peer) ---- */
static void own_clear(void *mob, wl3_aim_clear_kind kind, int before) {
    uint32_t zone_id;
    bool posed = before != WL3_AIM_STATE_NONE;
    character *c = find(net_id_of(mob), wl3_aim_clear_sends(NULL, kind, posed));
    if (!c) return;
    zone_id = zone_id_of(mob);
    if (kind == WL3_AIM_CLEAR_CANCEL) {
        c->cancel.set = true;
        c->cancel.frame = frame_now();
        c->cancel.state = before;
    }
    if (zone_id && wl3_aim_clear_sends(&c->send, kind, posed) && session_live()) send_own(c, WL3_AIM_CLEAR, zone_id, WL3_AIM_STATE_NONE, NULL, wl3_aim_clear_kind_name(kind));
    wl3_aim_sender_cleared(&c->send);
    count_flags();
}
static void observe_clear(void *anim, uint32_t ret_rva) {
    void *mob = F(void *, anim, ANIM_MOB);
    wl3_aim_clear_kind kind = wl3_aim_clear_kind_at(ret_rva, cancelling);
    int faction;
    character *c;
    if (!mob || !is_pc(mob) || !wl3_is_player_faction(faction = F(int, mob, MOB_FACTION))) return;
    if (faction == wl3_local_faction()) {
        own_clear(mob, kind, F(int, anim, ANIM_AIM_READY));
        return;
    }
    if ((c = find(net_id_of(mob), true)) != NULL) wl3_aim_on_local_clear(&c->copy, frame_now());
}
static void (*clear_cover_original)(void *, const MethodInfo *);
static void clear_cover_detour(void *anim, const MethodInfo *m) {
    uint32_t ret_rva = wl3_rva_of(_ReturnAddress());
    if (wl3_feature_active(&combat_aim_pose) && anim) observe_clear(anim, ret_rva);
    clear_cover_original(anim, m);
}

/* ---- the cancel fix ---- */
static void cancel_lean_out(void *input, uint32_t ret_rva, const char *how) {
    void *pc;
    uint32_t zone_id;
    if (!session_live() || !(pc = F(void *, input, INPUT_SELECTED_PC)) || !(zone_id = zone_id_of(pc))) return;
    cancelling = true;
    if (wl3_ui_invoke_checked(clear_high_m, pc, NULL, NULL)) {
        wl3_aim_stats *s = counts(zone_id);
        if (how) ++s->mode_cancels;
        else ++s->cancels;
        if (admit_debug())
            wl3_debug("combat_aim_pose: net=%u: the aim was cancelled%s (caller 0x%X), so its lean-out is cleared", net_id_of(pc), how ? how : "", ret_rva);
    } else if (admit_info()) {
        wl3_log("combat_aim_pose: net=%u: Mob.ClearHighCoverAimPosition failed after the aim's cancel", net_id_of(pc));
    }
    cancelling = false;
}
static void (*clear_ability_original)(void *, const MethodInfo *);
static void clear_ability_detour(void *input, const MethodInfo *m) {
    uint32_t ret_rva = wl3_rva_of(_ReturnAddress());
    bool aiming;
    if (!wl3_feature_active(&combat_aim_pose) || !input) {
        clear_ability_original(input, m);
        return;
    }
    aiming = cursor_aiming();
    clear_ability_original(input, m);
    if (wl3_aim_cancel_clears(aiming, ret_rva)) cancel_lean_out(input, ret_rva, NULL);
}
static void (*mode_original)(void *, bool, bool, bool, bool, const MethodInfo *);
static void mode_detour(void *input, bool attacking, bool starting_attack, bool precision, bool clear_ability, const MethodInfo *m) {
    uint32_t ret_rva = wl3_rva_of(_ReturnAddress());
    bool aiming, was_attack_mode;
    if (!wl3_feature_active(&combat_aim_pose) || !input) {
        mode_original(input, attacking, starting_attack, precision, clear_ability, m);
        return;
    }
    aiming = cursor_aiming();
    was_attack_mode = F(bool, input, INPUT_ATTACK_MODE);
    mode_original(input, attacking, starting_attack, precision, clear_ability, m);
    if (wl3_aim_mode_exit_clears(aiming, was_attack_mode, attacking, starting_attack, ret_rva, toggle_ret_rva))
        cancel_lean_out(input, ret_rva, " by leaving attack mode");
}
static void (*toggle_original)(void *, bool, bool, const MethodInfo *);
static void toggle_detour(void *input, bool precision, bool clear_ability, const MethodInfo *m) {
    uint32_t outer = toggle_ret_rva;
    if (!wl3_feature_active(&combat_aim_pose)) {
        toggle_original(input, precision, clear_ability, m);
        return;
    }
    toggle_ret_rva = wl3_rva_of(_ReturnAddress());
    toggle_original(input, precision, clear_ability, m);
    toggle_ret_rva = outer;
}

/* ---- the copies of other players' characters ---- */
static void refused_at_apply(character *c, uint32_t zone_id, wl3_aim_refusal why) {
    ++counts(zone_id)->refused_at_apply[why];
    if (why == WL3_AIM_REFUSE_CALL) {
        if (admit_info()) wl3_log("combat_aim_pose: net=%u: the received pose or clear could not be applied: %s", c->net, wl3_aim_refusal_name(why));
    } else if (admit_debug()) {
        wl3_debug("combat_aim_pose: net=%u: the received pose isn't applied here: %s", c->net, wl3_aim_refusal_name(why));
    }
}
static void apply(character *c, void *mob, const wl3_aim_step *step) {
    const wl3_aim_msg *m = &step->msg;
    void *args[2];
    float point[3];
    bool yes = true, ok;
    int cover = F(int, mob, MOB_COVER_TYPE);
    if (m->what == WL3_AIM_CLEAR) {
        if (!wl3_ui_invoke_checked(clear_high_m, mob, NULL, NULL)) {
            refused_at_apply(c, m->zone_id, WL3_AIM_REFUSE_CALL);
            return;
        }
        ++counts(m->zone_id)->applied_clears;
        if (admit_debug()) wl3_debug("combat_aim_pose: net=%u: owner %d's clear applied after %llu ms", c->net, m->owner, (unsigned long long)step->waited_ms);
        return;
    }
    if (!F(bool, mob, MOB_IN_COVER) || (cover != COVER_SHORT && cover != COVER_TALL)) {
        refused_at_apply(c, m->zone_id, WL3_AIM_REFUSE_NOT_IN_COVER);
        return;
    }
    memcpy(point, m->point, sizeof(point));
    args[0] = point;
    args[1] = &yes;
    applying = true;
    apply_reached = false;
    apply_state = WL3_AIM_STATE_NONE;
    ok = wl3_ui_invoke_checked(set_aim_m, mob, args, NULL);
    applying = false;
    if (!ok) refused_at_apply(c, m->zone_id, WL3_AIM_REFUSE_CALL);
    else if (!apply_reached) refused_at_apply(c, m->zone_id, WL3_AIM_REFUSE_CANNOT_AIM);
    else {
        ++counts(m->zone_id)->applied_poses;
        if (admit_debug())
            wl3_debug("combat_aim_pose: net=%u: owner %d's pose applied after %llu ms: state %d here, %d on the aimer's copy", c->net, m->owner,
                      (unsigned long long)step->waited_ms, apply_state, m->state);
    }
}
static void dropped(character *c, const wl3_aim_msg *m, wl3_aim_drop why) {
    ++counts(m->zone_id)->dropped[why];
    if (admit_debug()) wl3_debug("combat_aim_pose: net=%u: the waiting %s is dropped: %s", c->net, wl3_aim_what_name(m->what), wl3_aim_drop_name(why));
}
static void ai_updated(void *aib) {
    void *mob;
    character *c;
    wl3_aim_copy_facts facts;
    wl3_aim_step step;
    if (!(waiting || holding) || !wl3_feature_active(&combat_aim_pose) || !aib || !(mob = F(void *, aib, AIB_MOB))) return;
    if (!(c = find(net_id_of(mob), false))) return;
    if (c->send.held && F(int, mob, MOB_FACTION) == wl3_local_faction()) own_updated(c, aib, mob);
    if (!c->copy.pending) return;
    facts.settled = settled(aib, mob);
    facts.zone_id = zone_id_of(mob);
    facts.frame = frame_now();
    facts.count = count_of(c->net);
    step = wl3_aim_copy_step(&c->copy, &facts, GetTickCount64());
    switch (step.verdict) {
    case WL3_AIM_STEP_APPLY:
        count_flags();
        apply(c, mob, &step);
        return;
    case WL3_AIM_STEP_DROP:
        count_flags();
        dropped(c, &step.msg, step.why);
        return;
    case WL3_AIM_STEP_NONE:
    case WL3_AIM_STEP_WAIT:
    case WL3_AIM_STEP_HOLD:
        return;
    }
}
static void action_added(void *mob, void *action) {
    character *c;
    (void)action;
    if (!(waiting || holding) || !wl3_feature_active(&combat_aim_pose) || !mob || !(c = find(net_id_of(mob), false))) return;
    c->send.held = false;
    if (wl3_aim_on_action(&c->copy)) dropped(c, &c->copy.msg, WL3_AIM_DROP_ACTION);
    count_flags();
}
static void (*end_combat_original)(void *, bool, const MethodInfo *);
static void end_combat_detour(void *pc, bool won, const MethodInfo *m) {
    character *c;
    uint32_t zone_id;
    wl3_aim_stats ended;
    if (wl3_feature_active(&combat_aim_pose) && pc) {
        zone_id = zone_id_of(pc);
        if ((c = find(net_id_of(pc), false)) != NULL) {
            if (!zone_id) zone_id = c->copy.pending ? c->copy.msg.zone_id : c->zone_id;
            wl3_aim_sender_cleared(&c->send);
            c->cancel.set = false;
            if (wl3_aim_on_fight_end(&c->copy)) dropped(c, &c->copy.msg, WL3_AIM_DROP_FIGHT_END);
            count_flags();
        }
        if (wl3_aim_stats_end(&book, zone_id, GetTickCount64(), &ended)) write_stats(&ended, "a party character's fight ended");
    }
    end_combat_original(pc, won, m);
}

/* ---- receiving ---- */
static wl3_aim_character character_facts(uint32_t net, uint32_t msg_count) {
    wl3_aim_character facts;
    void *mob = mob_for(net);
    uint64_t ran_ms = 0;
    memset(&facts, 0, sizeof(facts));
    if (!mob || !is_pc(mob)) return facts;
    facts.found = true;
    facts.faction = F(int, mob, MOB_FACTION);
    facts.zone_id = zone_id_of(mob);
    facts.count = count_of(net);
    facts.next_ran = wl3_move_sync_ran_at(net, msg_count + 1u, &ran_ms);
    facts.next_age_ms = facts.next_ran ? GetTickCount64() - ran_ms : 0;
    return facts;
}
static void refused(const wl3_aim_msg *m, int sender, wl3_aim_verdict verdict) {
    bool loud = verdict == WL3_AIM_NOT_PLAYER || verdict == WL3_AIM_FORGED || verdict == WL3_AIM_OWN || verdict == WL3_AIM_NOT_OWNERS;
    ++counts(m->zone_id)->refused[verdict];
    if (loud ? admit_info() : admit_debug()) {
        if (loud)
            wl3_log("combat_aim_pose: owner %d's %s for net=%u (seq %u, sender %d) refused: %s", m->owner, wl3_aim_what_name(m->what), m->character, m->seq,
                    sender, wl3_aim_verdict_name(verdict));
        else
            wl3_debug("combat_aim_pose: owner %d's %s for net=%u (seq %u, count %u, sender %d) refused: %s", m->owner, wl3_aim_what_name(m->what),
                      m->character, m->seq, m->count, sender, wl3_aim_verdict_name(verdict));
    }
}
static void accept_for_copy(const wl3_aim_msg *m, uint32_t copy_count) {
    character *c = find(m->character, true);
    wl3_aim_stats *s = counts(m->zone_id);
    wl3_aim_arrival arrival;
    if (!c) return;
    c->zone_id = m->zone_id;
    ++s->received;
    arrival = wl3_aim_on_arrival(&c->copy, m, copy_count, GetTickCount64());
    if (arrival == WL3_AIM_ARRIVED_REPLACING) ++s->replaced;
    if (arrival == WL3_AIM_ARRIVED_CLEARING) ++s->dropped[WL3_AIM_DROP_CLEAR_ARRIVED];
    count_flags();
    if (admit_debug())
        wl3_debug("combat_aim_pose: net=%u: owner %d's %s (state %d, seq %u, count %u) waits for the copy's next settled update%s", m->character, m->owner,
                  wl3_aim_what_name(m->what), m->state, m->seq, m->count,
                  arrival == WL3_AIM_ARRIVED_CLEARING ? " and drops the pose that waited" : arrival == WL3_AIM_ARRIVED_REPLACING ? ", replacing the one that waited" : "");
}
static void on_request(void *connection, const unsigned char *payload, size_t length) {
    unsigned char wire[WL3_AIM_WIRE_SIZE];
    wl3_aim_msg m;
    wl3_aim_character facts;
    wl3_aim_verdict verdict;
    int sender, reached;
    if (!wl3_feature_active(&combat_aim_pose) || !host()) return;
    sender = wl3_netmsg_sender_faction(connection);
    if (!wl3_aim_decode(payload, length, WL3_AIM_KIND_REQUEST, &m)) {
        if (admit_info()) wl3_log("combat_aim_pose: a malformed pose (%zu bytes) from faction %d was dropped", length, sender);
        return;
    }
    facts = character_facts(m.character, m.count);
    if ((verdict = wl3_aim_host_judge(&seen, sender, &facts, &m)) != WL3_AIM_ACCEPT) {
        refused(&m, sender, verdict);
        return;
    }
    wl3_aim_record(&seen, &m);
    accept_for_copy(&m, facts.count);
    if (wl3_aim_encode(wire, WL3_AIM_KIND_SHOW, &m) && (reached = wl3_netmsg_broadcast_to_clients(WL3_AIM_SHOW, wire, sizeof(wire), connection)) >= 0) {
        counts(m.zone_id)->relayed += (unsigned)reached;
        return;
    }
    ++counts(m.zone_id)->relay_failed;
    if (admit_info()) wl3_log("combat_aim_pose: owner %d's %s for net=%u could not be relayed", m.owner, wl3_aim_what_name(m.what), m.character);
}
static void on_show(void *connection, const unsigned char *payload, size_t length) {
    wl3_aim_msg m;
    wl3_aim_character facts;
    wl3_aim_verdict verdict;
    if (!wl3_feature_active(&combat_aim_pose) || host() || wl3_netmsg_sender_faction(connection) != 0) return;
    if (!wl3_aim_decode(payload, length, WL3_AIM_KIND_SHOW, &m)) {
        if (admit_info()) wl3_log("combat_aim_pose: a malformed relayed pose (%zu bytes) was dropped", length);
        return;
    }
    facts = character_facts(m.character, m.count);
    if ((verdict = wl3_aim_peer_judge(&seen, wl3_local_faction(), &facts, &m)) != WL3_AIM_ACCEPT) {
        refused(&m, 0, verdict);
        return;
    }
    wl3_aim_record(&seen, &m);
    accept_for_copy(&m, facts.count);
}

/* ---- sites ---- */
/* Mob.SetAimAnimation_LocalClientOnly, VA 0x18082FBCF..0x18082FBE9: xor r9d,r9d (no MethodInfo); movzx r8d,sil (its
 * instantAim); movsd [rsp+20h],xmm0 and mov [rsp+28h],eax (the aim point's copy, which rdx points at); call
 * MobAnimManager.SetCoverReady (its answer is unused); mov rbx,[rsp+40h]. rcx is Mob.animManager, loaded at 0x18082FBB7
 * after the inCover, coverType 0/1 and CanAimOutOfCoverReady(true) tests. */
static const unsigned char prearm_expected[] = {0x45, 0x33, 0xc9, 0x44, 0x0f, 0xb6, 0xc6, 0xf2, 0x0f, 0x11, 0x44, 0x24, 0x20, 0x89,
                                                0x44, 0x24, 0x28, 0xe8, 0xcb, 0xfa, 0x28, 0x00, 0x48, 0x8b, 0x5c, 0x24, 0x40};
static const wl3_fixup prearm_fixups[] = {{18, 22, WL3_REL32}};
static const wl3_patch aim_patches[] = {
    {{"combat_aim_pose.prearm_call", 0x82FBCFu, prearm_expected, NULL, sizeof(prearm_expected), prearm_fixups, WL3_COUNT(prearm_fixups)},
     17, 5, WL3_CALL, NULL, 0, (void *)prearm_redirect},
};
/* hookgen.py windows, all exact, one alias at each RVA, no relative operand in the stolen bytes:
 * MobAnimManager$$ClearCoverReady RVA 0xAB9A20: push rbx / sub rsp,20h (6 stolen) / cmp byte [rcx+68h],0 (HasAnimator) /
 * mov rbx,rcx / je / xor r8d,r8d / xor edx,edx / call ClearAiming. Its callers are wl3_aim_site_rows' CLEAR_COVER rows,
 * Mob.ClearHighCoverAimPosition's tail jump among them, so an entry hook sees every clear.
 * InputManager$$ClearActiveAbility RVA 0xBC6730: push rbx / sub rsp,30h (6 stolen) / cmp byte [rip+..],0 / mov rbx,rcx /
 * jne / mov ecx,[rip+..]. Its callers are the CLEAR_ABILITY rows: 17 calls and two tail jumps (Window.OnCanvasEnable,
 * Window.OnEnable).
 * InputManager$$SetAttackMode RVA 0xBD6930: push rbp / push rdi / push r12 (5 stolen) / push r15 / sub rsp,38h /
 * cmp byte [rip+..],0 / movzx ebp,r9b / movzx... Its callers are the 7 SET_ATTACK_MODE rows.
 * InputManager$$ToggleAttackMode RVA 0xBD9D10: mov [rsp+8],rbx (5 stolen) / mov [rsp+10h],rsi / push rdi / sub rsp,30h /
 * mov rbx,rcx / movzx edi,r8b / mov rcx,[rcx+58h]. Its callers are the 9 TOGGLE_ATTACK_MODE rows: 6 calls and 3 tail jumps.
 * Pc$$EndCombat_Client RVA 0x7EEF00: mov [rsp+8],rbx (5 stolen) / push rdi / sub rsp,30h / cmp byte [rip+..],0 /
 * movzx edi,dl / mov rbx,rcx / jne. Virtual; Car's and Cnpc's overrides call it. */
static const unsigned char clear_cover_expected[] = {0x40, 0x53, 0x48, 0x83, 0xec, 0x20, 0x80, 0x79, 0x68, 0x00, 0x48, 0x8b,
                                                     0xd9, 0x74, 0x51, 0x45, 0x33, 0xc0, 0x33, 0xd2, 0xe8, 0x67, 0xfe, 0xff};
static const unsigned char clear_ability_expected[] = {0x40, 0x53, 0x48, 0x83, 0xec, 0x30, 0x80, 0x3d, 0xc6, 0xb2, 0x01, 0x03,
                                                       0x00, 0x48, 0x8b, 0xd9, 0x75, 0x12, 0x8b, 0x0d, 0x94, 0xa8, 0x90, 0x02};
static const unsigned char mode_expected[] = {0x40, 0x55, 0x57, 0x41, 0x54, 0x41, 0x57, 0x48, 0x83, 0xec, 0x38, 0x80,
                                              0x3d, 0x11, 0xb1, 0x00, 0x03, 0x00, 0x41, 0x0f, 0xb6, 0xe9, 0x45, 0x0f};
static const unsigned char toggle_expected[] = {0x48, 0x89, 0x5c, 0x24, 0x08, 0x48, 0x89, 0x74, 0x24, 0x10, 0x57, 0x48,
                                                0x83, 0xec, 0x30, 0x48, 0x8b, 0xd9, 0x41, 0x0f, 0xb6, 0xf8, 0x48, 0x8b};
static const unsigned char end_combat_expected[] = {0x48, 0x89, 0x5c, 0x24, 0x08, 0x57, 0x48, 0x83, 0xec, 0x30, 0x80, 0x3d,
                                                    0xaa, 0x7d, 0x39, 0x03, 0x00, 0x0f, 0xb6, 0xfa, 0x48, 0x8b, 0xd9, 0x75};
static const wl3_hook aim_hooks[] = {
    {{"MobAnimManager$$ClearCoverReady", 0xAB9A20, clear_cover_expected, NULL, sizeof(clear_cover_expected), NULL, 0}, 6,
     (void *)clear_cover_detour, &clear_cover_original},
    {{"InputManager$$ClearActiveAbility", 0xBC6730, clear_ability_expected, NULL, sizeof(clear_ability_expected), NULL, 0}, 6,
     (void *)clear_ability_detour, &clear_ability_original},
    {{"InputManager$$SetAttackMode", 0xBD6930, mode_expected, NULL, sizeof(mode_expected), NULL, 0}, 5, (void *)mode_detour, &mode_original},
    {{"InputManager$$ToggleAttackMode", 0xBD9D10, toggle_expected, NULL, sizeof(toggle_expected), NULL, 0}, 5, (void *)toggle_detour,
     &toggle_original},
    {{"Pc$$EndCombat_Client", 0x7EEF00, end_combat_expected, NULL, sizeof(end_combat_expected), NULL, 0}, 5, (void *)end_combat_detour,
     &end_combat_original},
};
static const wl3_offset_check aim_offsets[] = {
    {"", "MobAnimManager", "mob", ANIM_MOB},
    {"", "MobAnimManager", "aimReadyState", ANIM_AIM_READY},
    {"", "Mob", "inCombat", MOB_IN_COMBAT},
    {"", "Mob", "combatZone", MOB_ZONE},
    {"", "Mob", "animManager", MOB_ANIM},
    {"", "Mob", "combatActionState", MOB_ACTION_STATE},
    {"", "Mob", "inCover", MOB_IN_COVER},
    {"", "Mob", "coverType", MOB_COVER_TYPE},
    {"", "Mob", "faction", MOB_FACTION},
    {"", "AIBehaviour", "mob", AIB_MOB},
    {"", "AIBehaviour", "actions", AIB_ACTIONS},
    {"", "CursorManager", "aiming", CURSOR_AIMING},
    {"", "InputManager", "currentSelectedPc", INPUT_SELECTED_PC},
    {"", "InputManager", "isInAttackMode", INPUT_ATTACK_MODE},
    {"UnityEngine.Networking", "NetworkBehaviour", "m_MyView", BEHAVIOUR_VIEW},
    {"UnityEngine.Networking", "NetworkIdentity", "m_NetId", IDENTITY_NET_ID},
};
static bool sites_named(void) {
    Il2CppClass *mob = wl3_class("", "Mob"), *anim = wl3_class("", "MobAnimManager"), *input = wl3_class("", "InputManager");
    return wl3_ui_method_rva(anim, "SetCoverReady", SET_COVER_READY_RVA) && wl3_ui_method_rva(anim, "ClearCoverReady", 0xAB9A20) &&
           wl3_ui_method_rva(input, "ClearActiveAbility", 0xBC6730) && wl3_ui_method_rva(input, "SetAttackMode", 0xBD6930) &&
           wl3_ui_method_rva(input, "ToggleAttackMode", 0xBD9D10) && wl3_ui_method_rva(pc_class, "EndCombat_Client", 0x7EEF00) &&
           (set_aim_m = wl3_ui_method_rva(mob, "SetAimAnimation_LocalClientOnly", 0x82FB70)) != NULL &&
           (clear_high_m = wl3_ui_method_rva(mob, "ClearHighCoverAimPosition", 0x8185F0)) != NULL;
}
static int aim_post(void) {
    class_of = (Il2CppClass * (*)(Il2CppObject *)) wl3_il2cpp_export("il2cpp_object_get_class");
    assignable = (bool (*)(Il2CppClass *, Il2CppClass *))wl3_il2cpp_export("il2cpp_class_is_assignable_from");
    pc_class = wl3_class("", "Pc");
    netid_m = wl3_method(wl3_class("UnityEngine.Networking", "NetworkBehaviour"), "get_netId", 0);
    find_m = wl3_ui_method_rva(wl3_class("UnityEngine.Networking", "ClientScene"), "FindLocalObject", 0x1D4D980);
    frame_m = wl3_ui_method_rva(wl3_class("UnityEngine", "Time"), "get_frameCount", 0x299A4F0);
    if (!class_of || !assignable || !pc_class || !netid_m || !find_m || !frame_m || !sites_named()) {
        wl3_log("combat_aim_pose post_init FAIL: binding (class test=%d Pc=%d get_netId=%d FindLocalObject=%d frameCount=%d, or a hooked or "
                "called method isn't at its RVA: SetAimAnimation_LocalClientOnly=%d ClearHighCoverAimPosition=%d)",
                class_of && assignable, pc_class != NULL, netid_m != NULL, find_m != NULL, frame_m != NULL, set_aim_m != NULL, clear_high_m != NULL);
        return 0;
    }
    if (!wl3_list_field_layout_ok(wl3_class("", "AIBehaviour"), "actions")) {
        wl3_log("combat_aim_pose post_init FAIL: AIBehaviour.actions layout unexpected");
        return 0;
    }
    if (!wl3_move_sync_set_ai_update_observer(ai_updated)) {
        wl3_log("combat_aim_pose post_init FAIL: combat_move_sync's AI update observer is another feature's");
        return 0;
    }
    if (!wl3_combat_queue_set_action_added_observer(action_added)) {
        (void)wl3_move_sync_set_ai_update_observer(NULL);
        wl3_log("combat_aim_pose post_init FAIL: combat_queue's action-added observer is another feature's");
        return 0;
    }
    if (!wl3_netmsg_register(WL3_AIM_REQUEST, on_request, WL3_NETMSG_CLIENT_TO_HOST) || !wl3_netmsg_register(WL3_AIM_SHOW, on_show, WL3_NETMSG_HOST_TO_CLIENT) ||
        !wl3_players_observe_sessions(session_changed)) {
        (void)wl3_move_sync_set_ai_update_observer(NULL);
        (void)wl3_combat_queue_set_action_added_observer(NULL);
        wl3_log("combat_aim_pose post_init FAIL: message registration or session observer");
        return 0;
    }
    own_seq = (uint32_t)GetTickCount64();
    wl3_log("combat_aim_pose ready: in a fight, a player's aim pose in cover reaches the other peers as messages 0x%X/0x%X (at most one change "
            "per %u ms after its start) and is applied to their copies only while the copy has nothing to do; an aim's cancel clears the lean-out",
            WL3_AIM_REQUEST, WL3_AIM_SHOW, WL3_AIM_GAP_MS);
    return 1;
}
static const char *const aim_deps[] = {"netmsg_core", "ui_api", "combat_move_sync", "combat_queue"};
static wl3_feature combat_aim_pose = {"combat_aim_pose", WL3_REQUIRES_3P, aim_patches, WL3_COUNT(aim_patches), aim_hooks, WL3_COUNT(aim_hooks),
                                      aim_offsets, WL3_COUNT(aim_offsets), aim_post, aim_deps, WL3_COUNT(aim_deps), 0, 0};
WL3_REGISTER(combat_aim_pose);
