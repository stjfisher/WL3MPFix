/* combat_move_sync's game side: this file reads the game's objects, calls their methods and logs; the rules and each
 * character's state are combat_move_sync_logic.c's. */
#include "../game/netmsg.h"
#include "../game/players.h"
#include "ui_api.h"
#include "combat_phase_api.h"
#include "combat_move_sync_api.h"
#include "combat_move_sync_logic.h"
#include "combat_turnlog_logic.h"
#include "net_echo_api.h"
#include "pos_sync_api.h"
#include <math.h>
#include <stdio.h>
#include <string.h>

#define F(t, p, o) (*(t *)((unsigned char *)(p) + (o)))
#define MOB_SQUARE_SHAPE 0x80u
#define MOB_IN_COMBAT 0x84u
#define MOB_ZONE 0x88u
#define MOB_AGENT 0x98u
#define MOB_STATE 0x10Cu
#define MOB_AP 0x110u
#define MOB_ACTION_STATE 0x120u
#define MOB_SQUARE 0x128u
#define MOB_FACTION 0x164u
#define NETAI_MOB 0x30u
#define ACTION_MOB 0x10u
#define ACTION_ACTIVE 0x21u
#define AIB_MOB 0x30u
#define AIB_ACTIONS 0x38u
#define LIST_ITEMS 0x10u
#define LIST_SIZE 0x18u
#define ZONE_ASTAR 0x30u
#define INPUT_SELECTED_PC 0x58u
#define READER_BUFFER 0x10u
#define BUFFER_BYTES 0x10u
#define BUFFER_POS 0x18u
#define ARRAY_LENGTH 0x18u
#define ARRAY_DATA 0x20u
#define IDLE_STATE 2
#define CHARACTERS 32u
#define SWEEP_MS 1000u

static wl3_feature combat_move_sync, combat_move_sync_3p;

typedef struct {
    uint32_t net;
    uint64_t seen_ms;
    wl3_ms_record r;
} character;
static character characters[CHARACTERS];
static wl3_ms_stats_book book;
static wl3_ms_stats scratch;
static uint64_t last_sweep;
static bool applying = true;
static size_t echo_rows[2];
static wl3_turnlog_rate host_rate, guest_rate, wire_rate, stats_rate, push_rate, push_rare_rate;
static wl3_ms_command_observer command_observer;
static wl3_ms_look_observer look_observer;
static wl3_ms_crouch_observer crouch_observer;

static Il2CppClass *pc_class, *car_class, *pc_combat_class, *input_class, *ambush_class, *reload_class;
static FieldInfo *input_field;
static Il2CppClass *(*class_of)(Il2CppObject *);
static bool (*assignable)(Il2CppClass *, Il2CppClass *);
static const MethodInfo *(*virtual_of)(Il2CppObject *, const MethodInfo *);
static const MethodInfo *netid_m, *node_position_m, *transform_m, *position_m, *find_m, *active_m, *warp_m, *square_m, *cover_m, *drift_m, *moved_m,
    *exited_m, *entered_m, *remove_m, *add_m, *refresh_m, *range_m, *frame_m, *ap_event_m, *publish_m;

/* ---- logging ---- */
static bool admit_line(wl3_turnlog_rate *rate, const char *kind) {
    unsigned dropped = 0;
    wl3_turnlog_verdict verdict = wl3_turnlog_rate_take(rate, GetTickCount64(), &dropped);
    if (verdict == WL3_TURNLOG_DROP) return false;
    if (dropped) wl3_log("combat_move_sync: %u %s lines were dropped by the rate limit", dropped, kind);
    if (verdict == WL3_TURNLOG_WRITE_LAST) wl3_log("combat_move_sync: the %s lines reach their limit after this one", kind);
    return true;
}
static bool is_host(void);
static unsigned held_in(uint32_t zone_id, uint32_t phase) {
    unsigned n = 0;
    for (size_t i = 0; i < CHARACTERS; ++i)
        n += characters[i].net && characters[i].r.held.held && characters[i].r.held.w.zone_id == zone_id && characters[i].r.held.w.phase == phase;
    return n;
}
static unsigned ap_held_in(uint32_t zone_id, uint32_t phase) {
    unsigned n = 0;
    for (size_t i = 0; i < CHARACTERS; ++i)
        n += characters[i].net && characters[i].r.ap_held.held && characters[i].r.ap_held.w.zone_id == zone_id && characters[i].r.ap_held.w.phase == phase;
    return n;
}
static void stats_line(const wl3_ms_stats *s) {
    unsigned held, sum;
    if (!s->zone_id || !admit_line(&stats_rate, "count")) return;
    if (is_host()) {
        if (wl3_ms_stats_host_events(s))
            wl3_log("combat_move_sync: fight %u phase %u on the host: path ends armed: move %u, kodiak %u, melee walk %u, interaction %u; armed after a "
                    "turn's end %u; sent %u, superseded %u, dropped %u, send failed %u; not corrected under another AI %u; late events of an "
                    "earlier phase %u; AP pushes sent %u, dropped %u",
                    s->zone_id, s->phase, s->armed[WL3_MS_CLASS_MOVE], s->armed[WL3_MS_CLASS_CAR], s->armed[WL3_MS_CLASS_MELEE],
                    s->armed[WL3_MS_CLASS_INTERACT], s->armed[WL3_MS_CLASS_TURN_END], s->sent, s->superseded, s->host_dropped, s->send_failed, s->other_ai,
                    s->late, s->ap_sent, s->ap_dropped);
        return;
    }
    if (s->received || s->late) {
        held = held_in(s->zone_id, s->phase);
        wl3_log("combat_move_sync: fight %u phase %u: received %u, fired %u (own copy %u, turn end %u), AP only %u, agreed %u, not applied %u, stale %u, "
                "rebased %u, rebased down %u; dropped for a newer command %u, turn %u, AP %u, state %u, grid %u, other %u, scripted warp %u, left "
                "combat %u, timed out %u, switched off %u, replaced by a newer correction %u, still held %u; left off %u; did not stick %u, moved "
                "again %u; longest hold %llu ms; late events of an earlier phase %u",
                s->zone_id, s->phase, s->received, s->fired, s->own_fired, s->turn_end_fired, s->ap_only, s->agreed, s->apply_failed, s->stale, s->rebased,
                s->rebased_down, s->newer[WL3_MS_CAUSE_COMMAND], s->newer[WL3_MS_CAUSE_TURN], s->newer[WL3_MS_CAUSE_AP], s->newer[WL3_MS_CAUSE_STATE],
                s->newer[WL3_MS_CAUSE_GRID], s->newer[WL3_MS_CAUSE_OTHER], s->warped, s->left, s->timeout, s->switched_off, s->replaced,
                held, s->left_off, s->unsticky, s->moved_again, (unsigned long long)s->longest_hold_ms, s->late);
        if ((sum = wl3_ms_stats_outcomes(s, held)) != s->received)
            wl3_log("combat_move_sync: fight %u phase %u: received %u, but the outcome fields sum to %u", s->zone_id, s->phase, s->received, sum);
    }
    if (s->ap_received) {
        held = ap_held_in(s->zone_id, s->phase);
        wl3_log("combat_move_sync: fight %u phase %u: AP pushes received %u, applied %u, agreed %u, not applied %u, replaced by a newer push %u, left "
                "combat %u, switched off %u, still held %u",
                s->zone_id, s->phase, s->ap_received, s->ap_applied, s->ap_agreed, s->ap_failed, s->ap_replaced, s->ap_left, s->ap_switched_off, held);
        if ((sum = wl3_ms_stats_ap_outcomes(s, held)) != s->ap_received)
            wl3_log("combat_move_sync: fight %u phase %u: AP pushes received %u, but the outcome fields sum to %u", s->zone_id, s->phase, s->ap_received, sum);
    }
}
static wl3_ms_stats *stats_at(uint32_t zone_id, uint32_t phase) {
    bool late;
    wl3_ms_stats flushed, *s = wl3_ms_stats_for(&book, zone_id, phase, GetTickCount64(), &flushed, &late);
    stats_line(&flushed);
    if (s && late) ++s->late;
    if (s && !late) return s;
    memset(&scratch, 0, sizeof(scratch));
    return &scratch;
}
static void stats_tick(uint64_t now) {
    for (size_t i = 0; i < WL3_MS_FIGHTS; ++i) {
        wl3_ms_stats *s = &book.fight[i];
        void *zone = s->zone_id ? wl3_combat_phase_zone(s->zone_id) : NULL;
        const wl3_phase *phase = zone ? wl3_combat_phase_view(zone, NULL) : NULL;
        if (!wl3_ms_stats_quiet(s, phase && phase->id == s->phase, now)) continue;
        stats_line(s);
        memset(s, 0, sizeof(*s));
    }
}
static void stats_flush_fight(uint32_t zone_id) {
    for (size_t i = 0; i < WL3_MS_FIGHTS; ++i)
        if (zone_id && book.fight[i].zone_id == zone_id) {
            stats_line(&book.fight[i]);
            memset(&book.fight[i], 0, sizeof(book.fight[i]));
        }
}
static void stats_flush_all(void) {
    for (size_t i = 0; i < WL3_MS_FIGHTS; ++i) stats_line(&book.fight[i]);
    memset(&book, 0, sizeof(book));
}

/* ---- the game's objects ---- */
static bool running(void) { return wl3_feature_active(&combat_move_sync) && wl3_feature_active(&combat_move_sync_3p); }
static bool is_host(void) { return wl3_local_faction() == 0; }
static bool is_a(Il2CppClass *k, void *object) { return object && k && class_of && assignable && assignable(k, class_of((Il2CppObject *)object)); }
static bool is_pc(void *object) { return is_a(pc_class, object); }
static uint32_t net_id_of(void *behaviour) {
    return behaviour && netid_m ? ((uint32_t(*)(void *, const MethodInfo *))wl3_method_pointer(netid_m))(behaviour, netid_m) : 0u;
}
static void *zone_of(void *mob) { return mob && F(bool, mob, MOB_IN_COMBAT) ? F(void *, mob, MOB_ZONE) : NULL; }
static bool idle(void *aib) {
    void *list = aib ? F(void *, aib, AIB_ACTIONS) : NULL;
    return !list || F(int, list, LIST_SIZE) <= 0;
}
static uint32_t frame_now(void) { return frame_m ? (uint32_t)((int (*)(const MethodInfo *))wl3_method_pointer(frame_m))(frame_m) : 0u; }
/* An ambush stays listed while it watches but has already paid at AIAction_Ambush.Activate. */
static bool settled(void *aib, bool *reload) {
    void *list = aib ? F(void *, aib, AIB_ACTIONS) : NULL, *items = list ? F(void *, list, LIST_ITEMS) : NULL;
    int n = list ? F(int, list, LIST_SIZE) : 0;
    bool all = true;
    *reload = false;
    if (n <= 0) return true;
    if (!items || (size_t)n > F(size_t, items, ARRAY_LENGTH)) return false;
    for (int i = 0; i < n; ++i) {
        void *action = F(void *, items, ARRAY_DATA + (size_t)i * sizeof(void *));
        if (is_a(reload_class, action)) *reload = true;
        if (!is_a(ambush_class, action) || !F(bool, action, ACTION_ACTIVE)) all = false;
    }
    return all;
}
static bool node_position(void *node, float out[3]) {
    void *boxed = NULL, *v;
    if (!node || !wl3_ui_invoke_checked(node_position_m, node, NULL, &boxed) || !(v = wl3_ui_unbox(boxed))) return false;
    memcpy(out, v, sizeof(float) * 3);
    return isfinite(out[0]) && isfinite(out[1]) && isfinite(out[2]);
}
static bool transform_position(void *component, float out[3]) {
    void *t = NULL, *boxed = NULL, *v;
    if (!wl3_ui_invoke_checked(transform_m, component, NULL, &t) || !t || !wl3_ui_invoke_checked(position_m, t, NULL, &boxed) ||
        !(v = wl3_ui_unbox(boxed)))
        return false;
    memcpy(out, v, sizeof(float) * 3);
    return true;
}
static bool square_position(void *mob, float out[3]) {
    return node_position(F(void *, mob, MOB_SQUARE), out) || transform_position(mob, out);
}
static float distance(const float a[3], const float b[3]) {
    float dx = a[0] - b[0], dy = a[1] - b[1], dz = a[2] - b[2];
    return sqrtf(dx * dx + dy * dy + dz * dz);
}
static void *selected_pc(void) {
    void *input = NULL;
    return input_class && input_field && wl3_static_read(input_class, input_field, &input) && input ? F(void *, input, INPUT_SELECTED_PC) : NULL;
}
/* Mob.GetActiveAI is virtual: a companion gone rogue answers its AIBehaviour_RogueCnpcCombat, whose AiUpdate isn't hooked. */
static bool runs_pc_combat(void *mob) {
    const MethodInfo *m = virtual_of && active_m ? virtual_of((Il2CppObject *)mob, active_m) : NULL;
    void *ai = NULL;
    return m && wl3_ui_invoke_checked(m, mob, NULL, &ai) && class_of && ai && class_of((Il2CppObject *)ai) == pc_combat_class;
}
/* Read before the body deserializes it. */
static void *argument_mob(void *reader, size_t skip) {
    void *buffer = reader ? F(void *, reader, READER_BUFFER) : NULL, *bytes = buffer ? F(void *, buffer, BUFFER_BYTES) : NULL, *go = NULL, *args[1];
    uint32_t net = 0;
    size_t pos = buffer ? F(uint32_t, buffer, BUFFER_POS) : 0, length = bytes ? F(size_t, bytes, ARRAY_LENGTH) : 0;
    if (!bytes || pos > length || !wl3_ms_read_packed((const unsigned char *)bytes + ARRAY_DATA, length, pos + skip, &net) || !net) return NULL;
    args[0] = &net;
    return wl3_ui_invoke_checked(find_m, NULL, args, &go) && go ? wl3_ui_component(go, "", "Mob") : NULL;
}

static bool any_busy(void) {
    for (size_t i = 0; i < CHARACTERS; ++i)
        if (characters[i].net && wl3_ms_busy(&characters[i].r)) return true;
    return false;
}
static character *find(uint32_t net, bool create) {
    size_t i, free_slot = CHARACTERS, oldest = 0;
    for (i = 0; i < CHARACTERS; ++i) {
        if (characters[i].net == net) return &characters[i];
        if (!characters[i].net && free_slot == CHARACTERS) free_slot = i;
        if (characters[i].seen_ms < characters[oldest].seen_ms) oldest = i;
    }
    if (!create || !net) return NULL;
    i = free_slot < CHARACTERS ? free_slot : oldest;
    memset(&characters[i], 0, sizeof(characters[i]));
    characters[i].net = net;
    return &characters[i];
}
/* A guest joining a host, and a host starting, begin from no counts: a count kept from an earlier session would be
 * ahead of the new host's and make every correction stale. */
static void reset_lines(wl3_turnlog_rate *rate, const char *kind) {
    if (rate->suppressed) wl3_log("combat_move_sync: %u %s lines were dropped by the rate limit before the session changed", rate->suppressed, kind);
    memset(rate, 0, sizeof(*rate));
}
static void session_changed(void) {
    stats_flush_all();
    memset(characters, 0, sizeof(characters));
    reset_lines(&host_rate, "host");
    reset_lines(&guest_rate, "guest");
    reset_lines(&wire_rate, "wire");
    reset_lines(&stats_rate, "count");
    reset_lines(&push_rate, "AP push");
    reset_lines(&push_rare_rate, "AP push drop and wait");
}

/* ---- the count ---- */
static void superseded(const character *c, const wl3_ms_pending *was, const char *by) {
    ++stats_at(was->zone_id, was->phase)->superseded;
    if (admit_line(&host_rate, "host"))
        wl3_log("combat_move_sync: net=%u: the correction armed at count %u is dropped (superseded by the %s; count now %u)", c->net, was->count, by,
                c->r.count);
}
static void measure_check(character *c, void *mob, bool now_ok);
static void other_ai_line(uint32_t net, void *mob) {
    if (admit_line(&host_rate, "host"))
        wl3_log("combat_move_sync: net=%u owner=%d is under another AI than AIBehaviour_PcCombat (a rogue companion): not corrected", net,
                F(int, mob, MOB_FACTION));
}
/* No combat update follows a fight's end, so each party character's end closes its correction in that fight there, and
 * the fight's counts are written once none is left open (the first character's end would lose the others' drops). */
static void fight_ended(character *c, void *mob, bool host, uint64_t now) {
    void *zone = zone_of(mob);
    uint32_t zone_id = zone ? net_id_of(zone) : 0;
    if (host) {
        wl3_ms_ap_due due = wl3_ms_ap_disarm(&c->r);
        wl3_ms_pending was = wl3_ms_disarm(&c->r);
        if (due.armed) {
            ++stats_at(due.zone_id, due.phase)->ap_dropped;
            wl3_debug("combat_move_sync: net=%u: the armed AP push is dropped (fight's end)", c->net);
        }
        if (was.armed) superseded(c, &was, "fight's end");
    } else {
        wl3_ms_ap_value push = wl3_ms_ap_drop_held(&c->r);
        wl3_ms_peer_outcome o;
        if (push.held) {
            ++stats_at(push.w.zone_id, push.w.phase)->ap_left;
            if (admit_line(&push_rare_rate, "AP push drop and wait"))
                wl3_log("combat_move_sync: net=%u: the AP push at rpc count %u (AP %d) is dropped (left combat; rpc count now %u, held %llu ms)", c->net,
                        push.w.count, push.w.ap, c->r.count, (unsigned long long)(now - push.arrived_ms));
        }
        if (c->r.measure.armed) measure_check(c, mob, true);
        o = wl3_ms_on_fight_end(&c->r, now);
        if (o.verdict == WL3_MS_PEER_LEFT) {
            ++stats_at(o.was.w.zone_id, o.was.w.phase)->left;
            if (admit_line(&guest_rate, "guest"))
                wl3_log("combat_move_sync: net=%u: the correction at count %u is dropped (left combat; count now %u, held %llu ms)", c->net, o.was.w.count,
                        c->r.count, (unsigned long long)(now - o.was.arrived_ms));
            measure_check(c, mob, true);
        }
    }
    for (size_t i = 0; i < CHARACTERS; ++i)
        if (characters[i].net && wl3_ms_open_in_fight(&characters[i].r, zone_id)) return;
    stats_flush_fight(zone_id);
}
static void ap_arm(character *c, void *mob, wl3_ms_rpc_kind kind, const wl3_phase *phase, uint32_t zone_id, const wl3_ms_count_facts *cf) {
    wl3_ms_ap_arm_facts f;
    memset(&f, 0, sizeof(f));
    f.host = cf->host;
    f.in_phase = phase != NULL;
    f.standing = cf->standing;
    f.kind = kind;
    f.zone = cf->zone;
    f.zone_id = zone_id;
    f.phase = phase ? phase->id : 0;
    f.now_ms = cf->now_ms;
    f.other_ai = f.host && f.in_phase && f.standing && !c->r.ap_due.armed && !runs_pc_combat(mob);
    if (wl3_ms_ap_on_counted(&c->r, &f) == WL3_MS_AP_ARMED)
        wl3_debug("combat_move_sync: net=%u: the AP push is armed in fight %u at rpc count %u", c->net, zone_id, c->r.count);
}
static character *rpc_ran(size_t row, void *object, void *reader) {
    const wl3_ms_counted_rpc *r = &wl3_ms_counted[row];
    void *mob = NULL;
    character *c;
    uint32_t net, zone_id = 0;
    const wl3_phase *phase = NULL;
    wl3_ms_count_facts f;
    wl3_ms_arm arm;
    if (!running() || !object) return NULL;
    switch (r->subject) {
    case WL3_MS_ON_NETWORK_AI: mob = F(void *, object, NETAI_MOB); break;
    case WL3_MS_ON_MOB: mob = object; break;
    case WL3_MS_ON_ARGUMENT: mob = argument_mob(reader, r->skip); break;
    }
    if (!is_pc(mob) || !(net = net_id_of(mob)) || !(c = find(net, true))) return NULL;
    c->seen_ms = GetTickCount64();
    memset(&f, 0, sizeof(f));
    f.host = is_host();
    f.zone = (uintptr_t)zone_of(mob);
    f.standing = f.host && F(unsigned char, mob, MOB_STATE) == 0;
    f.now_ms = c->seen_ms;
    if (f.host && f.zone) phase = wl3_combat_phase_view((void *)f.zone, &zone_id);
    if (f.host && f.zone && r->kind == WL3_MS_RPC_COMMAND && r->starts != WL3_MS_CLASS_OTHER) {
        f.zone_id = zone_id;
        f.in_phase = phase != NULL;
        f.phase = phase ? phase->id : 0;
    }
    arm = wl3_ms_on_counted(&c->r, r->kind, r->starts, &f);
    wl3_debug("combat_move_sync: net=%u count %u after %s.%s", net, c->r.count, r->klass, r->rpc);
    if (r->lists == WL3_MS_LISTS_LATER && f.zone) wl3_ms_late_add_started(&c->r, frame_now());
    ap_arm(c, mob, r->kind, phase, zone_id, &f);
    if (r->kind == WL3_MS_RPC_FIGHT && !strcmp(r->rpc, "RpcEndCombat")) fight_ended(c, mob, f.host, f.now_ms);
    if (!arm.armed) return c;
    if (arm.replaced) superseded(c, &arm.was, "RPC after the turn's end");
    if (!runs_pc_combat(mob)) {
        wl3_ms_pending was = wl3_ms_on_other_ai(&c->r);
        ++stats_at(was.zone_id, was.phase)->other_ai;
        other_ai_line(net, mob);
        return c;
    }
    ++stats_at(c->r.pending.zone_id, c->r.pending.phase)->armed[WL3_MS_CLASS_TURN_END];
    if (arm.rearm)
        wl3_debug("combat_move_sync: armed net=%u again (turn end, position only) at count %u after %s.%s", net, c->r.count, r->klass, r->rpc);
    else if (admit_line(&host_rate, "host"))
        wl3_log("combat_move_sync: armed net=%u owner=%d (turn end, position only) in fight %u at count %u", net, F(int, mob, MOB_FACTION),
                c->r.pending.zone_id, c->r.count);
    return c;
}
static void party_rpc(void *input, void *reader, wl3_net_echo_rpc rpc) {
    if ((size_t)rpc < WL3_COUNT(echo_rows)) (void)rpc_ran(echo_rows[rpc], input, reader);
}

/* ---- the host ---- */
static void path_done(void *mob, bool car) {
    void *zone;
    character *c;
    uint32_t net, zone_id = 0;
    const wl3_phase *phase;
    wl3_ms_path_facts f;
    wl3_ms_path_outcome o;
    float at[3] = {0, 0, 0};
    if (!is_pc(mob) || !(net = net_id_of(mob)) || !(c = find(net, true))) return;
    zone = zone_of(mob);
    memset(&f, 0, sizeof(f));
    f.host = is_host();
    f.car = car;
    f.zone = (uintptr_t)zone;
    f.now_ms = GetTickCount64();
    phase = f.host && zone ? wl3_combat_phase_view(zone, &zone_id) : NULL;
    f.in_phase = phase != NULL;
    f.zone_id = zone_id;
    f.phase = phase ? phase->id : 0;
    f.other_ai = f.in_phase && !runs_pc_combat(mob);
    o = wl3_ms_on_path_end(&c->r, &f);
    switch (o.verdict) {
    case WL3_MS_PATH_GUEST:
        if (zone && wl3_debug_enabled()) {
            (void)square_position(mob, at);
            wl3_debug("combat_move_sync: net=%u ended its path here at (%.2f,%.2f,%.2f), count %u", net, (double)at[0], (double)at[1], (double)at[2],
                      c->r.count);
        }
        return;
    case WL3_MS_PATH_NO_PHASE: return;
    case WL3_MS_PATH_OTHER_AI:
        ++stats_at(f.zone_id, f.phase)->other_ai;
        other_ai_line(net, mob);
        return;
    case WL3_MS_PATH_ARMED: break;
    }
    if (o.arm.replaced) superseded(c, &o.arm.was, "path's end");
    ++stats_at(f.zone_id, f.phase)->armed[o.klass];
    if (admit_line(&host_rate, "host")) {
        (void)square_position(mob, at);
        wl3_log("combat_move_sync: armed net=%u owner=%d (%s) in fight %u at count %u, square (%.2f,%.2f,%.2f)", net, F(int, mob, MOB_FACTION),
                wl3_ms_class_name(o.klass), f.zone_id, c->r.count, (double)at[0], (double)at[1], (double)at[2]);
    }
}
static void send_correction(const character *c, const wl3_ms_host_outcome *o, wl3_ms_stats *s, uint64_t now) {
    unsigned char wire[WL3_MS_WIRE];
    const wl3_ms_wire *w = &o->w;
    int peers;
    if (!wl3_ms_encode(wire, w)) {
        if (admit_line(&host_rate, "host"))
            wl3_log("combat_move_sync: net=%u: the correction at count %u could not be encoded (fight %u, kind %u, AP %d); nothing sent", c->net, w->count,
                    w->zone_id, (unsigned)w->kind, w->ap);
        return;
    }
    if ((peers = wl3_netmsg_broadcast_to_clients((uint16_t)WL3_MS_MESSAGE, wire, sizeof(wire), NULL)) < 0) {
        ++s->send_failed;
        if (admit_line(&host_rate, "host"))
            wl3_log("combat_move_sync: net=%u: the correction at count %u could not be sent (not the host, or no session); dropped", c->net, w->count);
        return;
    }
    ++s->sent;
    if (o->was.rearm) {
        wl3_debug("combat_move_sync: sent net=%u count %u position only again, to %d guests", c->net, w->count, peers);
        return;
    }
    if (!admit_line(&host_rate, "host")) return;
    if (w->kind == WL3_MS_KIND_POSITION)
        wl3_log("combat_move_sync: sent net=%u count %u square (%.2f,%.2f,%.2f) position only, %llu ms after the turn's end, to %d guests", c->net, w->count,
                (double)w->pos[0], (double)w->pos[1], (double)w->pos[2], (unsigned long long)(now - o->was.armed_ms), peers);
    else
        wl3_log("combat_move_sync: sent net=%u count %u square (%.2f,%.2f,%.2f) AP %d, %llu ms after its path ended, to %d guests", c->net, w->count,
                (double)w->pos[0], (double)w->pos[1], (double)w->pos[2], w->ap, (unsigned long long)(now - o->was.armed_ms), peers);
}
static void host_due(character *c, void *mob, void *aib, uint64_t now) {
    wl3_ms_host_facts f;
    wl3_ms_host_outcome o;
    wl3_ms_stats *s;
    if (!c->r.pending.armed) return;
    memset(&f, 0, sizeof(f));
    f.count = c->r.count;
    f.idle = idle(aib);
    f.standing = F(unsigned char, mob, MOB_STATE) == 0;
    f.zone = (uintptr_t)zone_of(mob);
    f.in_fight = f.zone != 0;
    f.has_position = f.idle && node_position(F(void *, mob, MOB_SQUARE), f.position);
    f.ap = F(int, mob, MOB_AP);
    f.now_ms = now;
    if ((o = wl3_ms_host_step(&c->r, &f, c->net)).verdict == WL3_MS_HOST_WAIT) return;
    s = stats_at(o.was.zone_id, o.was.phase);
    if (o.verdict == WL3_MS_HOST_SEND) {
        send_correction(c, &o, s, now);
        return;
    }
    if (o.verdict == WL3_MS_HOST_SUPERSEDED) ++s->superseded;
    else ++s->host_dropped;
    if (admit_line(&host_rate, "host"))
        wl3_log("combat_move_sync: net=%u: the correction armed at count %u is dropped (%s; count now %u, %llu ms after its %s)", c->net, o.was.count,
                wl3_ms_host_verdict_name(o.verdict), c->r.count, (unsigned long long)(now - o.was.armed_ms),
                o.was.position_only ? "turn's end" : "path ended");
}

static void host_ap_due(character *c, void *mob, bool settled_now, uint64_t now) {
    wl3_ms_ap_host_facts f;
    wl3_ms_ap_host_outcome o;
    wl3_ms_stats *s;
    unsigned char wire[WL3_MS_WIRE];
    int peers;
    if (!c->r.ap_due.armed) return;
    memset(&f, 0, sizeof(f));
    f.settled = settled_now;
    f.standing = F(unsigned char, mob, MOB_STATE) == 0;
    f.zone = (uintptr_t)zone_of(mob);
    f.in_fight = f.zone != 0;
    f.ap = F(int, mob, MOB_AP);
    f.count = c->r.count;
    f.now_ms = now;
    if ((o = wl3_ms_ap_host_step(&c->r, &f, c->net)).verdict == WL3_MS_AP_WAIT) return;
    s = stats_at(o.was.zone_id, o.was.phase);
    if (o.verdict != WL3_MS_AP_SEND) {
        ++s->ap_dropped;
        if (admit_line(&push_rare_rate, "AP push drop and wait"))
            wl3_log("combat_move_sync: net=%u: the AP push is dropped (%s; rpc count %u, %llu ms after its last counted RPC)", c->net,
                    wl3_ms_ap_host_verdict_name(o.verdict), c->r.count, (unsigned long long)(now - o.was.armed_ms));
        return;
    }
    if (!wl3_ms_encode(wire, &o.w) || (peers = wl3_netmsg_broadcast_to_clients((uint16_t)WL3_MS_MESSAGE, wire, sizeof(wire), NULL)) < 0) {
        ++s->ap_dropped;
        if (admit_line(&push_rare_rate, "AP push drop and wait"))
            wl3_log("combat_move_sync: net=%u: the AP push at rpc count %u could not be sent", c->net, o.w.count);
        return;
    }
    ++s->ap_sent;
    wl3_debug("combat_move_sync: AP push sent net=%u owner=%d rpc count %u AP %d in fight %u, %llu ms after its last counted RPC, to %d guests", c->net,
              F(int, mob, MOB_FACTION), o.w.count, o.w.ap, o.w.zone_id, (unsigned long long)(now - o.was.armed_ms), peers);
}

/* ---- the guests ---- */
static bool invoke(const MethodInfo *m, void *object, void **args, const char *step, uint32_t net) {
    if (wl3_ui_invoke_checked(m, object, args, NULL)) return true;
    if (admit_line(&guest_rate, "guest")) wl3_log("combat_move_sync: net=%u: %s failed", net, step);
    return false;
}
typedef enum { NOT_PLACED, PLACED, PLACED_PARTLY } place_result;
typedef struct {
    place_result result;
    const char *failed;
} placement;
static void place_step(placement *p, bool ran, const char *name) {
    if (ran) return;
    if (!p->failed) p->failed = name;
    if (p->result == PLACED) p->result = PLACED_PARTLY;
}
/* Composed from what Mob.RpcWarp (Warp, AdjustToCover), Mob.OnWarpToLocation (Warp, the square) and Car.StartedMoving
 * and FinishedMoving (the Kodiak's footprint on the grid) do; once the warp has run, ResetDrift (without it
 * Mob.DoMobUpdates' drift check walks the copy back and sends the host a move for it) and HandleMobMoved run whatever
 * failed before them. */
static placement place(void *mob, uint32_t net, const float to[3]) {
    placement p = {NOT_PLACED, NULL};
    bool yes = true, car = is_a(car_class, mob);
    int shape = F(int, mob, MOB_SQUARE_SHAPE);
    float pos[3];
    void *agent = F(void *, mob, MOB_AGENT), *zone = F(void *, mob, MOB_ZONE), *grid = zone ? F(void *, zone, ZONE_ASTAR) : NULL;
    void *astar = car ? wl3_ui_singleton("", "CombatAStar") : NULL, *args[2];
    memcpy(pos, to, sizeof(pos));
    args[1] = &shape;
    if (car) {
        args[0] = F(void *, mob, MOB_SQUARE);
        if (!astar || !args[0]) {
            p.failed = "the Kodiak's CombatAStar or current square";
            return p;
        }
        if (!invoke(exited_m, astar, args, "CombatAStar.CarExitedSquare", net)) {
            p.failed = "CombatAStar.CarExitedSquare";
            return p;
        }
    }
    args[0] = pos;
    if (!agent || !invoke(warp_m, agent, args, "MobNetworkNavMeshAgent.Warp", net)) {
        p.failed = "MobNetworkNavMeshAgent.Warp";
        args[0] = F(void *, mob, MOB_SQUARE);
        args[1] = &shape;
        if (car) (void)invoke(entered_m, astar, args, "CombatAStar.CarEnteredSquare", net);
        return p;
    }
    p.result = PLACED;
    place_step(&p, invoke(square_m, mob, args, "Mob.SetCurrentSquareToPosition", net), "Mob.SetCurrentSquareToPosition");
    if (car) {
        args[0] = F(void *, mob, MOB_SQUARE);
        args[1] = &shape;
        place_step(&p, args[0] && invoke(entered_m, astar, args, "CombatAStar.CarEnteredSquare", net), "CombatAStar.CarEnteredSquare");
    }
    args[0] = &yes;
    args[1] = &yes;
    place_step(&p, invoke(cover_m, mob, args, "Mob.AdjustToCover", net), "Mob.AdjustToCover");
    place_step(&p, invoke(drift_m, mob, args, "Mob.ResetDrift", net), "Mob.ResetDrift");
    args[0] = mob;
    args[1] = NULL;
    place_step(&p, grid && invoke(moved_m, grid, args, "CombatAStarZone.HandleMobMoved", net), "CombatAStarZone.HandleMobMoved");
    return p;
}
/* A lower value through Pc.RemoveActionPoints (at 0 the owner's Auto Switch and Auto End Turn settings act on its own
 * peer, the owners' ruling), a higher one through Pc.AddActionPoints without its floating text. Mob.AddActionPoints caps
 * at Stats.maxActionPoints and a turn's start doesn't (Mob.StartCombatTurn_Server adds the prepared and lucky AP
 * uncapped), so a raise left short writes the field and publishes the change, as Mob.RpcStartCombatTurn does on a
 * client. */
static bool set_ap(void *mob, uint32_t net, int to) {
    bool text = false;
    int delta = to - F(int, mob, MOB_AP), amount = delta < 0 ? -delta : delta;
    void *args[2], *event = NULL;
    args[0] = &amount;
    args[1] = &text;
    if (!delta) return true;
    if (delta < 0) return invoke(remove_m, mob, args, "Pc.RemoveActionPoints", net);
    if (!invoke(add_m, mob, args, "Pc.AddActionPoints", net)) return false;
    if (F(int, mob, MOB_AP) >= to) return true;
    F(int, mob, MOB_AP) = to;
    args[0] = mob;
    if (wl3_ui_invoke_checked(ap_event_m, NULL, args, &event) && event)
        (void)invoke(virtual_of((Il2CppObject *)event, publish_m), event, NULL, "EventInfo_MobActionPointsChanged.PublishAndRelease", net);
    else if (admit_line(&guest_rate, "guest"))
        wl3_log("combat_move_sync: net=%u: EventInfo_MobActionPointsChanged.Create failed", net);
    return true;
}
/* The pair the idle transition draws the move grid with (AIBehaviour_PcCombat.AiUpdate), for this peer's selected
 * character once it has gone idle. */
static void redraw(void *mob, uint32_t net) {
    bool yes = true;
    void *cursor = wl3_ui_singleton("", "CursorManager"), *args[1];
    if (selected_pc() != mob || F(int, mob, MOB_ACTION_STATE) != IDLE_STATE || F(int, mob, MOB_AP) <= 0 || !cursor) return;
    args[0] = &yes;
    if (invoke(refresh_m, cursor, args, "CursorManager.Refresh", net)) (void)invoke(range_m, mob, args, "Pc.ShowMovementRange", net);
}
static void apply(character *c, void *mob, const wl3_ms_held *h, wl3_ms_stats *s, uint64_t now) {
    const wl3_ms_wire *w = &h->w;
    float here[3] = {0, 0, 0};
    int ap = F(int, mob, MOB_AP);
    bool placed = square_position(mob, here), own = F(int, mob, MOB_FACTION) == wl3_local_faction(), position_only = w->kind == WL3_MS_KIND_POSITION;
    wl3_ms_apply plan = wl3_ms_plan_apply(w, placed ? distance(here, w->pos) : INFINITY, ap);
    uint64_t held_ms = now - h->arrived_ms;
    placement p = {PLACED, NULL};
    if (held_ms > s->longest_hold_ms) s->longest_hold_ms = held_ms;
    if (plan.move) {
        if ((p = place(mob, c->net, w->pos)).result == NOT_PLACED) {
            ++s->apply_failed;
            if (admit_line(&guest_rate, "guest"))
                wl3_log("combat_move_sync: net=%u: the correction at count %u wasn't applied (%s failed), held %llu ms", c->net, w->count, p.failed,
                        (unsigned long long)held_ms);
            return;
        }
        wl3_ms_on_applied(&c->r, w, now);
        ++s->fired;
        s->own_fired += own;
        s->turn_end_fired += position_only;
    }
    if (p.result == PLACED && (!plan.ap_delta || set_ap(mob, c->net, w->ap)) && plan.redraw) redraw(mob, c->net);
    if (!plan.move) {
        if (plan.ap_delta) ++s->ap_only;
        else ++s->agreed;
    }
    if (!plan.move && !plan.ap_delta && position_only) {
        wl3_debug("combat_move_sync: agreed net=%u count %u on the host's square (position only)", c->net, w->count);
        return;
    }
    if (!admit_line(&guest_rate, "guest")) return;
    if (plan.move)
        wl3_log("combat_move_sync: applied net=%u count %u from (%.2f,%.2f,%.2f) to (%.2f,%.2f,%.2f), %.2f units, AP %d -> %d, held %llu ms%s%s%s%s%s",
                c->net, w->count, (double)here[0], (double)here[1], (double)here[2], (double)w->pos[0], (double)w->pos[1], (double)w->pos[2],
                placed ? (double)distance(here, w->pos) : -1.0, ap, F(int, mob, MOB_AP), (unsigned long long)held_ms, position_only ? " (position only)" : "",
                own ? " (own copy)" : "", p.failed ? "; " : "", p.failed ? p.failed : "", p.failed ? " failed, so the AP was left" : "");
    else
        wl3_log("combat_move_sync: %s net=%u count %u on the host's square, AP %d -> %d, held %llu ms%s%s", plan.ap_delta ? "AP only" : "agreed", c->net,
                w->count, ap, F(int, mob, MOB_AP), (unsigned long long)held_ms, position_only ? " (position only)" : "", own ? " (own copy)" : "");
}
/* Only within the dropped correction's fight: a square in another fight is no measure of it. */
static void measure_check(character *c, void *mob, bool now_ok) {
    wl3_ms_measure m;
    float here[3];
    wl3_ms_stats *s;
    void *zone;
    if (!wl3_ms_measure_take(&c->r, now_ok, &m) || !(zone = zone_of(mob)) || net_id_of(zone) != m.zone_id || !square_position(mob, here) ||
        wl3_ms_same_square(distance(here, m.pos)))
        return;
    s = stats_at(m.zone_id, m.phase);
    ++s->left_off;
    if (admit_line(&guest_rate, "guest"))
        wl3_log("combat_move_sync: net=%u stands %.2f units off the host's square of its dropped correction (%s)", c->net, (double)distance(here, m.pos),
                m.why == WL3_MS_PEER_NEWER ? wl3_ms_cause_name(m.cause) : wl3_ms_peer_verdict_name(m.why));
}
static void guest_due(character *c, void *mob, void *aib, uint64_t now) {
    wl3_ms_peer_facts f;
    wl3_ms_peer_outcome o;
    wl3_ms_stats *s;
    if (!c->r.held.held) return;
    f.count = c->r.count;
    f.idle = idle(aib);
    f.in_fight = zone_of(mob) != NULL;
    f.now_ms = now;
    if ((o = wl3_ms_guest_step(&c->r, &f)).verdict == WL3_MS_PEER_WAIT) return;
    s = stats_at(o.was.w.zone_id, o.was.w.phase);
    if (o.rebased_down) {
        ++s->rebased_down;
        if (admit_line(&guest_rate, "guest")) wl3_log("combat_move_sync: net=%u: rebased the count down from %u to %u", c->net, o.count_before, c->r.count);
    }
    if (o.verdict == WL3_MS_PEER_APPLY && applying) {
        apply(c, mob, &o.was, s, now);
        return;
    }
    switch (o.verdict) {
    case WL3_MS_PEER_NEWER: ++s->newer[o.cause]; break;
    case WL3_MS_PEER_LEFT: ++s->left; break;
    case WL3_MS_PEER_TIMEOUT: ++s->timeout; break;
    case WL3_MS_PEER_APPLY: ++s->switched_off; break;
    case WL3_MS_PEER_WAIT: break;
    }
    if (admit_line(&guest_rate, "guest"))
        wl3_log("combat_move_sync: net=%u: the correction at count %u is dropped (%s; count now %u, held %llu ms)", c->net, o.was.w.count,
                o.verdict == WL3_MS_PEER_NEWER ? wl3_ms_cause_name(o.cause) : o.verdict == WL3_MS_PEER_APPLY ? "switched off" : wl3_ms_peer_verdict_name(o.verdict),
                c->r.count, (unsigned long long)(now - o.was.arrived_ms));
}
static void ap_applied(character *c, void *mob, const wl3_ms_ap_value *v, wl3_ms_stats *s, uint64_t now) {
    int ap = F(int, mob, MOB_AP);
    wl3_ms_apply plan = wl3_ms_plan_apply(&v->w, 0.0f, ap);
    bool own = F(int, mob, MOB_FACTION) == wl3_local_faction();
    uint64_t held_ms = now - v->arrived_ms;
    if (!plan.ap_delta) {
        ++s->ap_agreed;
        wl3_debug("combat_move_sync: AP push agreed net=%u rpc count %u AP %d, held %llu ms", c->net, v->w.count, ap, (unsigned long long)held_ms);
        return;
    }
    if (!set_ap(mob, c->net, v->w.ap) || F(int, mob, MOB_AP) != v->w.ap) {
        ++s->ap_failed;
        if (admit_line(&push_rare_rate, "AP push drop and wait"))
            wl3_log("combat_move_sync: net=%u: the AP push at rpc count %u (AP %d) wasn't applied, AP %d", c->net, v->w.count, v->w.ap,
                    F(int, mob, MOB_AP));
        return;
    }
    ++s->ap_applied;
    if (plan.redraw) redraw(mob, c->net);
    if (admit_line(&push_rate, "AP push"))
        wl3_log("combat_move_sync: AP push applied net=%u rpc count %u: AP %d -> %d (the host's %d), held %llu ms%s%s", c->net, v->w.count, ap,
                F(int, mob, MOB_AP), v->w.ap, (unsigned long long)held_ms, v->waited ? " (waited for this count)" : "", own ? " (own copy)" : "");
}
static void guest_ap_due(character *c, void *mob, bool settled_now, uint64_t now) {
    wl3_ms_ap_peer_facts f;
    wl3_ms_ap_peer_outcome o;
    void *zone;
    if (!c->r.ap_held.held) return;
    zone = zone_of(mob);
    f.count = c->r.count;
    f.zone_id = zone ? net_id_of(zone) : 0;
    f.in_fight = zone != NULL;
    f.settled = settled_now;
    o = wl3_ms_ap_guest_step(&c->r, &f);
    switch (o.verdict) {
    case WL3_MS_AP_PEER_APPLY:
        if (!applying) {
            ++stats_at(o.was.w.zone_id, o.was.w.phase)->ap_switched_off;
            return;
        }
        ap_applied(c, mob, &o.was, stats_at(o.was.w.zone_id, o.was.w.phase), now);
        return;
    case WL3_MS_AP_PEER_COUNT:
        if (o.first_wait && admit_line(&push_rare_rate, "AP push drop and wait"))
            wl3_log("combat_move_sync: AP push net=%u rpc count %u (AP %d) waits: this copy's rpc count is %u, so the host pushes again", c->net,
                    o.was.w.count, o.was.w.ap, c->r.count);
        return;
    case WL3_MS_AP_PEER_NONE:
    case WL3_MS_AP_PEER_SETTLING:
    case WL3_MS_AP_PEER_FIGHT: return;
    }
}
static void stick_check(character *c, void *mob, uint64_t now) {
    float here[3];
    bool has;
    uint64_t since;
    wl3_ms_stats *s;
    wl3_ms_stick_verdict v;
    if (!wl3_ms_stick_due(&c->r, now)) return;
    has = square_position(mob, here);
    since = now - (c->r.stick.due_ms - WL3_MS_STICK_MS);
    v = wl3_ms_stick_end(&c->r, has, has ? distance(here, c->r.stick.pos) : 0.0f);
    if (v != WL3_MS_UNSTUCK && v != WL3_MS_MOVED_AGAIN) return;
    s = stats_at(c->r.stick.zone_id, c->r.stick.phase);
    if (v == WL3_MS_UNSTUCK) ++s->unsticky;
    else ++s->moved_again;
    if (!admit_line(&guest_rate, "guest")) return;
    if (v == WL3_MS_UNSTUCK)
        wl3_log("combat_move_sync: net=%u did not stick: %.2f units off the corrected square %llu ms after its apply, with no counted RPC since", c->net,
                (double)distance(here, c->r.stick.pos), (unsigned long long)since);
    else
        wl3_log("combat_move_sync: net=%u moved again: a LocalPlayerPartyInput.RpcMove for it within %llu ms of its apply, now %.2f units off the "
                "corrected square",
                c->net, (unsigned long long)since, has ? (double)distance(here, c->r.stick.pos) : -1.0);
}
static void ap_received(character *c, const wl3_ms_wire *w, wl3_ms_stats *s, uint64_t now) {
    wl3_ms_ap_arrival o = wl3_ms_ap_on_arrival(&c->r, w, now);
    ++s->ap_received;
    if (o.rebased && admit_line(&guest_rate, "guest"))
        wl3_log("combat_move_sync: net=%u: rebased the rpc count from %u to %u (AP push)", c->net, o.count_before, w->count);
    wl3_debug("combat_move_sync: AP push net=%u rpc count %u AP %d held (rpc count here %u)", c->net, w->count, w->ap, c->r.count);
    if (!o.replaced) return;
    ++stats_at(o.was.zone_id, o.was.phase)->ap_replaced;
    if (admit_line(&push_rate, "AP push"))
        wl3_log("combat_move_sync: AP push net=%u rpc count %u (AP %d) replaces the one held at rpc count %u (AP %d)", c->net, w->count, w->ap,
                o.was.count, o.was.ap);
}
static void receive(void *connection, const unsigned char *payload, size_t len) {
    wl3_ms_wire w;
    character *c;
    wl3_ms_arrival_outcome o;
    wl3_ms_stats *s;
    uint64_t now = GetTickCount64();
    if (!running() || is_host()) return;
    if (wl3_netmsg_sender_faction(connection) != 0 || !wl3_ms_decode(payload, len, &w)) {
        if (admit_line(&wire_rate, "message")) wl3_log("combat_move_sync: a malformed or misrouted correction (%zu bytes) was ignored", len);
        return;
    }
    s = stats_at(w.zone_id, w.phase);
    c = find(w.character, true);
    c->seen_ms = now;
    if (w.kind == WL3_MS_KIND_AP) {
        ap_received(c, &w, s, now);
        return;
    }
    ++s->received;
    o = wl3_ms_on_arrival(&c->r, &w, now);
    if (o.rebased) {
        ++s->rebased;
        if (admit_line(&guest_rate, "guest")) wl3_log("combat_move_sync: net=%u: rebased the count from %u to %u", w.character, o.count_before, w.count);
    }
    switch (o.verdict) {
    case WL3_MS_ARRIVAL_STALE:
        ++s->stale;
        if (admit_line(&guest_rate, "guest")) wl3_log("combat_move_sync: net=%u: stale correction at count %u (here %u)", w.character, w.count, c->r.count);
        return;
    case WL3_MS_ARRIVAL_WARPED:
        ++s->warped;
        if (admit_line(&guest_rate, "guest"))
            wl3_log("combat_move_sync: net=%u: the correction at count %u is dropped (scripted warp since the last counted RPC)", w.character, w.count);
        return;
    case WL3_MS_ARRIVAL_HELD: break;
    }
    if (o.down && admit_line(&guest_rate, "guest")) {
        if (o.ahead_kept)
            wl3_log("combat_move_sync: net=%u: the correction at count %u is held to rebase the count down from %u (RPC %u ran here %llu ms ago)",
                    w.character, w.count, c->r.count, w.count + 1u, (unsigned long long)o.ahead_ms);
        else
            wl3_log("combat_move_sync: net=%u: the correction at count %u is held to rebase the count down from %u (RPC %u isn't among the last %u "
                    "counted here)",
                    w.character, w.count, c->r.count, w.count + 1u, WL3_MS_RECENT);
    }
    if (!o.replaced) return;
    ++stats_at(o.replaced_zone_id, o.replaced_phase)->replaced;
    if (admit_line(&guest_rate, "guest"))
        wl3_log("combat_move_sync: net=%u: the correction at count %u replaces the one held at count %u", w.character, w.count, o.replaced_count);
}

/* ---- every peer ---- */
static void scripted_warp(void *mob) {
    character *c;
    uint32_t net;
    wl3_ms_warp_outcome o;
    if (!running() || !is_pc(mob) || !(net = net_id_of(mob)) || !(c = find(net, true))) return;
    o = wl3_ms_on_scripted_warp(&c->r, is_host());
    if (o.verdict == WL3_MS_WARP_DROPPED_ARMED) {
        ++stats_at(o.pending.zone_id, o.pending.phase)->host_dropped;
        if (admit_line(&host_rate, "host")) wl3_log("combat_move_sync: net=%u: the armed correction is dropped (scripted warp)", net);
    } else if (o.verdict == WL3_MS_WARP_DROPPED_HELD) {
        ++stats_at(o.held.w.zone_id, o.held.w.phase)->warped;
        if (admit_line(&guest_rate, "guest")) wl3_log("combat_move_sync: net=%u: the correction at count %u is dropped (scripted warp)", net, o.held.w.count);
    }
}
static void sweep(uint64_t now) {
    for (size_t i = 0; i < CHARACTERS; ++i) {
        character *c = &characters[i];
        wl3_ms_expiry e;
        wl3_ms_ap_due due;
        if (!c->net) continue;
        if ((due = wl3_ms_ap_expire(&c->r, now)).armed) {
            ++stats_at(due.zone_id, due.phase)->ap_dropped;
            if (admit_line(&push_rare_rate, "AP push drop and wait")) wl3_log("combat_move_sync: net=%u: the armed AP push is dropped (timeout)", c->net);
        }
        e = wl3_ms_expire(&c->r, now);
        if (e.pending_dropped) {
            ++stats_at(e.pending.zone_id, e.pending.phase)->host_dropped;
            if (admit_line(&host_rate, "host")) wl3_log("combat_move_sync: net=%u: the armed correction is dropped (timeout)", c->net);
        }
        if (e.held_dropped) {
            ++stats_at(e.held.w.zone_id, e.held.w.phase)->timeout;
            if (admit_line(&guest_rate, "guest")) wl3_log("combat_move_sync: net=%u: the correction at count %u is dropped (timeout)", c->net, e.held.w.count);
        }
    }
}
static void ai_updated(void *aib) {
    uint64_t now = GetTickCount64();
    void *mob;
    character *c;
    uint32_t net;
    wl3_ms_late_add_facts late;
    bool ready;
    if (now - last_sweep >= SWEEP_MS) {
        last_sweep = now;
        sweep(now);
        stats_tick(now);
    }
    if (!any_busy() || !aib || !(mob = F(void *, aib, AIB_MOB)) || !(net = net_id_of(mob)) || !(c = find(net, false)) || !wl3_ms_busy(&c->r)) return;
    c->seen_ms = now;
    late.frame = frame_now();
    late.list_settled = settled(aib, &late.listed);
    ready = wl3_ms_late_add_step(&c->r, &late);
    if (is_host()) {
        host_due(c, mob, aib, now);
        host_ap_due(c, mob, ready, now);
        return;
    }
    guest_due(c, mob, aib, now);
    guest_ap_due(c, mob, ready, now);
    measure_check(c, mob, idle(aib));
    stick_check(c, mob, now);
}

/* ---- local test ---- */
bool wl3_move_sync_query(uint32_t net, wl3_ms_info *out) {
    const character *c = net ? find(net, false) : NULL;
    if (!out) return false;
    memset(out, 0, sizeof(*out));
    if (!c) return false;
    out->known = true;
    out->count = c->r.count;
    out->pending = c->r.pending.armed;
    out->position_only = c->r.pending.position_only;
    out->pending_count = c->r.pending.count;
    out->held = c->r.held.held;
    out->down = c->r.held.down;
    out->held_count = c->r.held.w.count;
    out->held_ms = c->r.held.held ? GetTickCount64() - c->r.held.arrived_ms : 0;
    out->warped = c->r.warped;
    out->ap_pending = c->r.ap_due.armed;
    out->ap_held = c->r.ap_held.held;
    out->ap_held_count = c->r.ap_held.w.count;
    out->ap_held_ap = c->r.ap_held.w.ap;
    return true;
}
bool wl3_move_sync_ran_at(uint32_t net, uint32_t count, uint64_t *ms) {
    const character *c = net ? find(net, false) : NULL;
    const wl3_ms_ran *ran;
    if (!c || !ms) return false;
    ran = &c->r.ran[count % WL3_MS_RECENT];
    if (ran->count != count) return false;
    *ms = ran->ms;
    return true;
}
bool wl3_move_sync_ap_answer(void *mob, wl3_ms_ap_answer *out) {
    void *zone;
    const character *c;
    if (!out) return false;
    memset(out, 0, sizeof(*out));
    if (!running() || is_host() || !is_pc(mob) || F(unsigned char, mob, MOB_STATE) != 0 || !(zone = zone_of(mob)) ||
        !wl3_combat_phase_view(zone, NULL) || !runs_pc_combat(mob) || !(out->net = net_id_of(mob)))
        return false;
    if ((c = find(out->net, false)) != NULL) {
        out->count = c->r.count;
        out->taken = c->r.ap_taken_count;
    }
    return true;
}
uint32_t wl3_move_sync_ap_taken(uint32_t net) {
    const character *c = net ? find(net, false) : NULL;
    return c ? c->r.ap_taken_count : 0u;
}
bool wl3_move_sync_ap_pushes_here(void) { return running() && !is_host(); }
bool wl3_move_sync_applying(void) { return applying; }
void wl3_move_sync_set_applying(bool on) { applying = on; }
bool wl3_move_sync_place(void *mob, const float pos[3]) { return mob && pos && place(mob, net_id_of(mob), pos).result != NOT_PLACED; }

/* ---- sites ---- */
static bool (*path_complete_original)(void *, const MethodInfo *);
static bool path_complete_detour(void *action, const MethodInfo *m) {
    bool done = path_complete_original(action, m);
    if (done && running() && action) path_done(F(void *, action, ACTION_MOB), false);
    return done;
}
static bool (*car_complete_original)(void *, const MethodInfo *);
static bool car_complete_detour(void *action, const MethodInfo *m) {
    bool done = car_complete_original(action, m);
    if (done && running() && action) path_done(F(void *, action, ACTION_MOB), true);
    return done;
}
static wl3_ms_ai_update_observer ai_update_observer;
bool wl3_move_sync_set_ai_update_observer(wl3_ms_ai_update_observer observer) {
    if (observer && ai_update_observer && ai_update_observer != observer) return false;
    ai_update_observer = observer;
    return true;
}
static void (*ai_update_original)(void *, const MethodInfo *);
static void ai_update_detour(void *aib, const MethodInfo *m) {
    ai_update_original(aib, m);
    if (running()) ai_updated(aib);
    if (ai_update_observer && wl3_feature_active(&combat_move_sync)) ai_update_observer(aib);
}
typedef void (*counted_invoker)(void *, void *, const MethodInfo *);
struct wl3_ms_command_call {
    counted_invoker original;
    void *object, *reader;
    const MethodInfo *m;
    bool ran;
};
bool wl3_move_sync_set_command_observer(wl3_ms_command_observer observer) {
    if (observer && command_observer && command_observer != observer) return false;
    command_observer = observer;
    return true;
}
void wl3_move_sync_run_command(wl3_ms_command_call *call) {
    if (!call || call->ran) return;
    call->ran = true;
    call->original(call->object, call->reader, call->m);
}
bool wl3_move_sync_set_look_observer(wl3_ms_look_observer observer) {
    if (observer && look_observer && look_observer != observer) return false;
    look_observer = observer;
    return true;
}
bool wl3_move_sync_set_crouch_observer(wl3_ms_crouch_observer observer) {
    if (observer && crouch_observer && crouch_observer != observer) return false;
    crouch_observer = observer;
    return true;
}
/* Counted before the body runs, so a body that throws still counts on every peer alike. */
static void invoke_counted(size_t row, void *object, void *reader, const MethodInfo *m, counted_invoker original) {
    character *c = rpc_ran(row, object, reader);
    wl3_ms_command_call call = {original, object, reader, m, false};
    const char *rpc = wl3_ms_counted[row].rpc;
    bool crouch = false;
    void *mob;
    uint32_t net;
    if (command_observer && wl3_ms_counted[row].lists == WL3_MS_LISTS_ATTACK && object && wl3_feature_active(&combat_move_sync) &&
        is_pc(mob = F(void *, object, NETAI_MOB)) && (net = c ? c->net : net_id_of(mob)) != 0)
        command_observer(mob, net, c ? c->r.count : 0, wl3_ms_counted[row].rpc, &call);
    if (look_observer && !strcmp(rpc, "RpcCommandLookAtPosition") && object && wl3_feature_active(&combat_move_sync) &&
        is_pc(mob = F(void *, object, NETAI_MOB)) && (net = c ? c->net : net_id_of(mob)) != 0)
        look_observer(mob, net, c ? c->r.count : 0, reader);
    if (crouch_observer && ((crouch = !strcmp(rpc, "RpcCommandCrouch")) || !strcmp(rpc, "RpcCommandUncrouch")) && object &&
        wl3_feature_active(&combat_move_sync) && is_pc(mob = F(void *, object, NETAI_MOB)) && (net = c ? c->net : net_id_of(mob)) != 0)
        crouch_observer(mob, net, c ? c->r.count : 0, crouch);
    wl3_move_sync_run_command(&call);
}
#define INVOKER(i)                                                                                                         \
    static counted_invoker invoker##i##_original;                                                                           \
    static void invoker##i##_detour(void *object, void *reader, const MethodInfo *m) { invoke_counted(i, object, reader, m, invoker##i##_original); }
INVOKER(0) INVOKER(1) INVOKER(2) INVOKER(3) INVOKER(4) INVOKER(5)
INVOKER(6) INVOKER(7) INVOKER(8) INVOKER(9) INVOKER(10) INVOKER(11)
INVOKER(12) INVOKER(13) INVOKER(14) INVOKER(15) INVOKER(16) INVOKER(17)
INVOKER(18) INVOKER(19) INVOKER(20) INVOKER(21) INVOKER(22) INVOKER(23)
INVOKER(24) INVOKER(25) INVOKER(26) INVOKER(27) INVOKER(28) INVOKER(29)
INVOKER(30) INVOKER(31) INVOKER(32) INVOKER(33) INVOKER(34) INVOKER(35)
INVOKER(36) INVOKER(37) INVOKER(38) INVOKER(39) INVOKER(40) INVOKER(41)
INVOKER(42) INVOKER(43)
/* mod/tools/gen_move_sync_hooks.py writes these rows and sync_hooks' from the counted table and mod/tools/hookgen.py's
 * window at each RVA: every entry opens with a push or a store to the shadow space, then its method's init-flag
 * compare; no stolen byte is a relative operand. */
static const unsigned char invoker_expected[44][24] = {
    {0x40, 0x53, 0x57, 0x48, 0x83, 0xec, 0x68, 0x80, 0x3d, 0xfd, 0x92, 0x24, 0x03, 0x00, 0x48, 0x8b, 0xfa, 0x48, 0x8b, 0xd9, 0x75, 0x12, 0x8b, 0x0d}, /* NetworkAI.RpcCommandLookAtPosition */
    {0x40, 0x53, 0x48, 0x83, 0xec, 0x20, 0x80, 0x3d, 0xef, 0xa5, 0x24, 0x03, 0x00, 0x48, 0x8b, 0xd9, 0x75, 0x12, 0x8b, 0x0d, 0x54, 0x9c, 0xba, 0x02}, /* NetworkAI.RpcCommandAmbush */
    {0x40, 0x53, 0x48, 0x83, 0xec, 0x20, 0x80, 0x3d, 0xb0, 0x96, 0x24, 0x03, 0x00, 0x48, 0x8b, 0xd9, 0x75, 0x12, 0x8b, 0x0d, 0x30, 0x8e, 0xba, 0x02}, /* NetworkAI.RpcCommandFullTurnAmbush */
    {0x40, 0x53, 0x48, 0x83, 0xec, 0x20, 0x80, 0x3d, 0x41, 0x9a, 0x24, 0x03, 0x00, 0x48, 0x8b, 0xd9, 0x75, 0x12, 0x8b, 0x0d, 0x70, 0x91, 0xba, 0x02}, /* NetworkAI.RpcCommandExitFullTurnAmbush */
    {0x40, 0x53, 0x57, 0x48, 0x83, 0xec, 0x58, 0x80, 0x3d, 0x91, 0x88, 0x24, 0x03, 0x00, 0x48, 0x8b, 0xfa, 0x48, 0x8b, 0xd9, 0x75, 0x12, 0x8b, 0x0d}, /* NetworkAI.RpcCommandPath */
    {0x48, 0x89, 0x5c, 0x24, 0x18, 0x57, 0x48, 0x83, 0xec, 0x40, 0x80, 0x3d, 0xbf, 0x98, 0x24, 0x03, 0x00, 0x48, 0x8b, 0xfa, 0x48, 0x8b, 0xd9, 0x75}, /* NetworkAI.RpcCommandFreeAvoidancePath */
    {0x40, 0x53, 0x57, 0x48, 0x83, 0xec, 0x58, 0x80, 0x3d, 0xc3, 0x8a, 0x24, 0x03, 0x00, 0x48, 0x8b, 0xfa, 0x48, 0x8b, 0xd9, 0x75, 0x12, 0x8b, 0x0d}, /* NetworkAI.RpcCommandPathCar */
    {0x40, 0x53, 0x57, 0x48, 0x83, 0xec, 0x58, 0x80, 0x3d, 0x14, 0x8d, 0x24, 0x03, 0x00, 0x48, 0x8b, 0xfa, 0x48, 0x8b, 0xd9, 0x75, 0x12, 0x8b, 0x0d}, /* NetworkAI.RpcCommandPathCarWithPushes */
    {0x48, 0x89, 0x5c, 0x24, 0x10, 0x57, 0x48, 0x83, 0xec, 0x40, 0x80, 0x3d, 0x52, 0x84, 0x24, 0x03, 0x00, 0x48, 0x8b, 0xfa, 0x48, 0x8b, 0xd9, 0x75}, /* NetworkAI.RpcCommandPushToPosition */
    {0x48, 0x89, 0x5c, 0x24, 0x10, 0x57, 0x48, 0x83, 0xec, 0x20, 0x80, 0x3d, 0x53, 0x7d, 0x24, 0x03, 0x00, 0x48, 0x8b, 0xfa, 0x48, 0x8b, 0xd9, 0x75}, /* NetworkAI.RpcCommandWaitForAmbush */
    {0x48, 0x89, 0x5c, 0x24, 0x10, 0x57, 0x48, 0x83, 0xec, 0x40, 0x80, 0x3d, 0x94, 0x79, 0x24, 0x03, 0x00, 0x48, 0x8b, 0xfa, 0x48, 0x8b, 0xd9, 0x75}, /* NetworkAI.RpcCommandWaitForCamera */
    {0x48, 0x89, 0x5c, 0x24, 0x18, 0x57, 0x48, 0x83, 0xec, 0x40, 0x80, 0x3d, 0xa5, 0x7b, 0x24, 0x03, 0x00, 0x48, 0x8b, 0xfa, 0x48, 0x8b, 0xd9, 0x75}, /* NetworkAI.RpcCommandWaitForCameraFrame */
    {0x48, 0x89, 0x5c, 0x24, 0x10, 0x57, 0x48, 0x83, 0xec, 0x30, 0x80, 0x3d, 0xd6, 0x73, 0x24, 0x03, 0x00, 0x48, 0x8b, 0xfa, 0x48, 0x8b, 0xd9, 0x75}, /* NetworkAI.RpcCommandWait */
    {0x48, 0x89, 0x5c, 0x24, 0x18, 0x57, 0x48, 0x83, 0xec, 0x50, 0x80, 0x3d, 0x67, 0x86, 0x24, 0x03, 0x00, 0x48, 0x8b, 0xfa, 0x48, 0x8b, 0xd9, 0x75}, /* NetworkAI.RpcCommandPlayCustomIdleAnimation */
    {0x48, 0x89, 0x5c, 0x24, 0x10, 0x57, 0x48, 0x83, 0xec, 0x20, 0x80, 0x3d, 0x88, 0x82, 0x24, 0x03, 0x00, 0x48, 0x8b, 0xfa, 0x48, 0x8b, 0xd9, 0x75}, /* NetworkAI.RpcCommandReload */
    {0x48, 0x89, 0x5c, 0x24, 0x10, 0x57, 0x48, 0x83, 0xec, 0x20, 0x80, 0x3d, 0x19, 0x9c, 0x24, 0x03, 0x00, 0x48, 0x8b, 0xfa, 0x48, 0x8b, 0xd9, 0x75}, /* NetworkAI.RpcCommandCrouch */
    {0x48, 0x89, 0x5c, 0x24, 0x10, 0x57, 0x48, 0x83, 0xec, 0x20, 0x80, 0x3d, 0x2a, 0x7f, 0x24, 0x03, 0x00, 0x48, 0x8b, 0xfa, 0x48, 0x8b, 0xd9, 0x75}, /* NetworkAI.RpcCommandUncrouch */
    {0x40, 0x53, 0x48, 0x83, 0xec, 0x20, 0x80, 0x3d, 0xbf, 0x80, 0x24, 0x03, 0x00, 0x48, 0x8b, 0xd9, 0x75, 0x12, 0x8b, 0x0d, 0x08, 0x7a, 0xba, 0x02}, /* NetworkAI.RpcCommandSwapWeapons */
    {0x40, 0x53, 0x57, 0x48, 0x81, 0xec, 0xb8, 0x00, 0x00, 0x00, 0x80, 0x3d, 0xfc, 0xa0, 0x24, 0x03, 0x00, 0x48, 0x8b, 0xfa, 0x48, 0x8b, 0xd9, 0x75}, /* NetworkAI.RpcCommandAttack */
    {0x40, 0x53, 0x57, 0x48, 0x81, 0xec, 0xc8, 0x00, 0x00, 0x00, 0x80, 0x3d, 0x7d, 0xa4, 0x24, 0x03, 0x00, 0x48, 0x8b, 0xfa, 0x48, 0x8b, 0xd9, 0x75}, /* NetworkAI.RpcCommandAreaAttack */
    {0x40, 0x53, 0x57, 0x48, 0x81, 0xec, 0xb8, 0x00, 0x00, 0x00, 0x80, 0x3d, 0x5e, 0x90, 0x24, 0x03, 0x00, 0x48, 0x8b, 0xfa, 0x48, 0x8b, 0xd9, 0x75}, /* NetworkAI.RpcCommandMoveAndMeleeAttack */
    {0x40, 0x53, 0x57, 0x48, 0x83, 0xec, 0x68, 0x80, 0x3d, 0x42, 0xaa, 0x24, 0x03, 0x00, 0x48, 0x8b, 0xfa, 0x48, 0x8b, 0xd9, 0x75, 0x12, 0x8b, 0x0d}, /* NetworkAI.RpcCommandAbilityAttack */
    {0x40, 0x53, 0x57, 0x48, 0x83, 0xec, 0x68, 0x80, 0x3d, 0xa3, 0xac, 0x24, 0x03, 0x00, 0x48, 0x8b, 0xfa, 0x48, 0x8b, 0xd9, 0x75, 0x12, 0x8b, 0x0d}, /* NetworkAI.RpcCommandAbilityAttackFromInventory */
    {0x40, 0x53, 0x57, 0x48, 0x81, 0xec, 0xc8, 0x00, 0x00, 0x00, 0x80, 0x3d, 0xd1, 0xb1, 0x24, 0x03, 0x00, 0x48, 0x8b, 0xfa, 0x48, 0x8b, 0xd9, 0x75}, /* NetworkAI.RpcCommandAbilityAreaAttack */
    {0x40, 0x53, 0x57, 0x48, 0x81, 0xec, 0x98, 0x00, 0x00, 0x00, 0x80, 0x3d, 0x72, 0xb4, 0x24, 0x03, 0x00, 0x48, 0x8b, 0xfa, 0x48, 0x8b, 0xd9, 0x75}, /* NetworkAI.RpcCommandAbilityAreaAttackWithThrow */
    {0x48, 0x89, 0x5c, 0x24, 0x18, 0x57, 0x48, 0x83, 0xec, 0x30, 0x80, 0x3d, 0xe3, 0xa7, 0x24, 0x03, 0x00, 0x48, 0x8b, 0xfa, 0x48, 0x8b, 0xd9, 0x75}, /* NetworkAI.RpcCommandAbilityMoveAndMeleeAttack */
    {0x48, 0x89, 0x5c, 0x24, 0x18, 0x57, 0x48, 0x83, 0xec, 0x30, 0x80, 0x3d, 0x84, 0xae, 0x24, 0x03, 0x00, 0x48, 0x8b, 0xfa, 0x48, 0x8b, 0xd9, 0x75}, /* NetworkAI.RpcCommandAbilityAreaSpawn */
    {0x40, 0x53, 0x57, 0x48, 0x83, 0xec, 0x58, 0x80, 0x3d, 0x48, 0x95, 0x24, 0x03, 0x00, 0x48, 0x8b, 0xfa, 0x48, 0x8b, 0xd9, 0x75, 0x12, 0x8b, 0x0d}, /* NetworkAI.RpcCommandInteract */
    {0x48, 0x89, 0x5c, 0x24, 0x18, 0x57, 0x48, 0x83, 0xec, 0x20, 0x80, 0x3d, 0xd6, 0x77, 0x24, 0x03, 0x00, 0x48, 0x8b, 0xfa, 0x48, 0x8b, 0xd9, 0x75}, /* NetworkAI.RpcCommandWaitForConversation */
    {0x48, 0x89, 0x5c, 0x24, 0x18, 0x57, 0x48, 0x83, 0xec, 0x30, 0x80, 0x3d, 0xe7, 0x75, 0x24, 0x03, 0x00, 0x48, 0x8b, 0xfa, 0x48, 0x8b, 0xd9, 0x75}, /* NetworkAI.RpcCommandWaitForScriptedConversation */
    {0x40, 0x53, 0x48, 0x83, 0xec, 0x20, 0x80, 0x3d, 0xbd, 0x9d, 0x24, 0x03, 0x00, 0x48, 0x8b, 0xd9, 0x75, 0x12, 0x8b, 0x0d, 0x68, 0x94, 0xba, 0x02}, /* NetworkAI.RpcCommandCower */
    {0x48, 0x89, 0x5c, 0x24, 0x08, 0x57, 0x48, 0x83, 0xec, 0x40, 0x80, 0x3d, 0x18, 0x72, 0x24, 0x03, 0x00, 0x48, 0x8b, 0xfa, 0x48, 0x8b, 0xd9, 0x75}, /* NetworkAI.RpcDebugWarp */
    {0x48, 0x89, 0x5c, 0x24, 0x18, 0x57, 0x48, 0x83, 0xec, 0x20, 0x80, 0x3d, 0xe9, 0x32, 0x36, 0x03, 0x00, 0x48, 0x8b, 0xda, 0x48, 0x8b, 0xf9, 0x75}, /* Mob.RpcAddActionPoints */
    {0x48, 0x89, 0x5c, 0x24, 0x18, 0x57, 0x48, 0x83, 0xec, 0x20, 0x80, 0x3d, 0x0e, 0x1b, 0x36, 0x03, 0x00, 0x48, 0x8b, 0xfa, 0x48, 0x8b, 0xd9, 0x75}, /* Mob.RpcStartCombatTurn */
    {0x48, 0x89, 0x5c, 0x24, 0x10, 0x57, 0x48, 0x83, 0xec, 0x20, 0x80, 0x3d, 0x10, 0x31, 0x36, 0x03, 0x00, 0x48, 0x8b, 0xfa, 0x48, 0x8b, 0xd9, 0x75}, /* Mob.RpcEndCombatTurn */
    {0x48, 0x89, 0x5c, 0x24, 0x18, 0x57, 0x48, 0x83, 0xec, 0x20, 0x80, 0x3d, 0x4c, 0x19, 0x36, 0x03, 0x00, 0x48, 0x8b, 0xfa, 0x48, 0x8b, 0xd9, 0x75}, /* Mob.RpcStartCombat */
    {0x48, 0x89, 0x5c, 0x24, 0x10, 0x57, 0x48, 0x83, 0xec, 0x20, 0x80, 0x3d, 0x5d, 0x2f, 0x36, 0x03, 0x00, 0x48, 0x8b, 0xfa, 0x48, 0x8b, 0xd9, 0x75}, /* Mob.RpcEndCombat */
    {0x48, 0x89, 0x5c, 0x24, 0x10, 0x57, 0x48, 0x83, 0xec, 0x20, 0x80, 0x3d, 0x53, 0x20, 0x36, 0x03, 0x00, 0x48, 0x8b, 0xda, 0x48, 0x8b, 0xf9, 0x75}, /* Mob.RpcSetState */
    {0x48, 0x89, 0x5c, 0x24, 0x18, 0x57, 0x48, 0x83, 0xec, 0x30, 0x80, 0x3d, 0xe7, 0x0e, 0x36, 0x03, 0x00, 0x48, 0x8b, 0xda, 0x48, 0x8b, 0xf9, 0x75}, /* Mob.RpcWarp */
    {0x48, 0x89, 0x5c, 0x24, 0x10, 0x57, 0x48, 0x83, 0xec, 0x40, 0x80, 0x3d, 0x45, 0x11, 0x36, 0x03, 0x00, 0x48, 0x8b, 0xfa, 0x48, 0x8b, 0xd9, 0x75}, /* Mob.RpcWarpFromUnderCar */
    {0x40, 0x53, 0x57, 0x48, 0x83, 0xec, 0x38, 0x80, 0x3d, 0xb9, 0x13, 0x36, 0x03, 0x00, 0x48, 0x8b, 0xfa, 0x48, 0x8b, 0xd9, 0x75, 0x12, 0x8b, 0x0d}, /* Mob.RpcWarpFromUnderCarByGridLocation */
    {0x48, 0x89, 0x5c, 0x24, 0x10, 0x57, 0x48, 0x83, 0xec, 0x40, 0x80, 0x3d, 0x04, 0x2b, 0x36, 0x03, 0x00, 0x48, 0x8b, 0xfa, 0x48, 0x8b, 0xd9, 0x75}, /* Mob.RpcMoveToGrid */
    {0x48, 0x89, 0x5c, 0x24, 0x18, 0x56, 0x48, 0x83, 0xec, 0x20, 0x80, 0x3d, 0x88, 0x27, 0x36, 0x03, 0x00, 0x48, 0x8b, 0xda, 0x48, 0x8b, 0xf1, 0x75}, /* Mob.RpcSetCombatStartPosition */
    {0x48, 0x89, 0x5c, 0x24, 0x10, 0x57, 0x48, 0x83, 0xec, 0x20, 0x80, 0x3d, 0x41, 0x52, 0xf9, 0x02, 0x00, 0x48, 0x8b, 0xfa, 0x48, 0x8b, 0xd9, 0x75}, /* LocalPlayerPartyInput.RpcStop */
};
static const unsigned char path_complete_expected[] = {0x40, 0x53, 0x48, 0x83, 0xec, 0x30, 0x80, 0x3d, 0x28, 0xaa, 0xd2, 0x02, 0x00, 0x48, 0x8b, 0xd9, 0x75, 0x12, 0x8b, 0x0d, 0x94, 0x88, 0x61, 0x02};
static const unsigned char car_complete_expected[] = {0x40, 0x53, 0x48, 0x83, 0xec, 0x40, 0x80, 0x3d, 0x4f, 0xc7, 0xd2, 0x02, 0x00, 0x48, 0x8b, 0xd9, 0x75, 0x12, 0x8b, 0x0d, 0x0c, 0xa4, 0x61, 0x02};
static const unsigned char ai_update_expected[] = {0x40, 0x53, 0x48, 0x83, 0xec, 0x20, 0x80, 0x3d, 0xf4, 0x0e, 0xa7, 0x02, 0x00, 0x48, 0x8b, 0xd9, 0x75, 0x12, 0x8b, 0x0d, 0x2c, 0xf1, 0x35, 0x02};
#define BEHAVIOUR(name, rva, stolen)                                                                                     \
    {{"combat_move_sync." #name, rva, name##_expected, NULL, sizeof(name##_expected), NULL, 0}, stolen, (void *)name##_detour, &name##_original}
#define INVOKER_HOOK(i, name, rva, stolen)                                                                               \
    {{"combat_move_sync." name, rva, invoker_expected[i], NULL, sizeof(invoker_expected[i]), NULL, 0}, stolen, (void *)invoker##i##_detour,  \
     &invoker##i##_original}
static const wl3_hook sync_hooks[] = {
    BEHAVIOUR(path_complete, 0xEB88B0, 6),
    BEHAVIOUR(car_complete, 0xEB6B90, 6),
    BEHAVIOUR(ai_update, 0x1173F80, 6),
    INVOKER_HOOK(0, "NetworkAI.RpcCommandLookAtPosition", 0x93E7E0, 7),
    INVOKER_HOOK(1, "NetworkAI.RpcCommandAmbush", 0x93D4F0, 6),
    INVOKER_HOOK(2, "NetworkAI.RpcCommandFullTurnAmbush", 0x93E430, 6),
    INVOKER_HOOK(3, "NetworkAI.RpcCommandExitFullTurnAmbush", 0x93E0A0, 6),
    INVOKER_HOOK(4, "NetworkAI.RpcCommandPath", 0x93F250, 7),
    INVOKER_HOOK(5, "NetworkAI.RpcCommandFreeAvoidancePath", 0x93E220, 5),
    INVOKER_HOOK(6, "NetworkAI.RpcCommandPathCar", 0x93F020, 7),
    INVOKER_HOOK(7, "NetworkAI.RpcCommandPathCarWithPushes", 0x93EDD0, 7),
    INVOKER_HOOK(8, "NetworkAI.RpcCommandPushToPosition", 0x93F690, 5),
    INVOKER_HOOK(9, "NetworkAI.RpcCommandWaitForAmbush", 0x93FD90, 5),
    INVOKER_HOOK(10, "NetworkAI.RpcCommandWaitForCamera", 0x940150, 5),
    INVOKER_HOOK(11, "NetworkAI.RpcCommandWaitForCameraFrame", 0x93FF40, 5),
    INVOKER_HOOK(12, "NetworkAI.RpcCommandWait", 0x940710, 5),
    INVOKER_HOOK(13, "NetworkAI.RpcCommandPlayCustomIdleAnimation", 0x93F480, 5),
    INVOKER_HOOK(14, "NetworkAI.RpcCommandReload", 0x93F860, 5),
    INVOKER_HOOK(15, "NetworkAI.RpcCommandCrouch", 0x93DED0, 5),
    INVOKER_HOOK(16, "NetworkAI.RpcCommandUncrouch", 0x93FBC0, 5),
    INVOKER_HOOK(17, "NetworkAI.RpcCommandSwapWeapons", 0x93FA30, 6),
    INVOKER_HOOK(18, "NetworkAI.RpcCommandAttack", 0x93D9F0, 10),
    INVOKER_HOOK(19, "NetworkAI.RpcCommandAreaAttack", 0x93D670, 10),
    INVOKER_HOOK(20, "NetworkAI.RpcCommandMoveAndMeleeAttack", 0x93EA90, 10),
    INVOKER_HOOK(21, "NetworkAI.RpcCommandAbilityAttack", 0x93D0B0, 7),
    INVOKER_HOOK(22, "NetworkAI.RpcCommandAbilityAttackFromInventory", 0x93CE50, 7),
    INVOKER_HOOK(23, "NetworkAI.RpcCommandAbilityAreaAttack", 0x93C920, 10),
    INVOKER_HOOK(24, "NetworkAI.RpcCommandAbilityAreaAttackWithThrow", 0x93C680, 10),
    INVOKER_HOOK(25, "NetworkAI.RpcCommandAbilityMoveAndMeleeAttack", 0x93D310, 5),
    INVOKER_HOOK(26, "NetworkAI.RpcCommandAbilityAreaSpawn", 0x93CC70, 5),
    INVOKER_HOOK(27, "NetworkAI.RpcCommandInteract", 0x93E5B0, 7),
    INVOKER_HOOK(28, "NetworkAI.RpcCommandWaitForConversation", 0x940320, 5),
    INVOKER_HOOK(29, "NetworkAI.RpcCommandWaitForScriptedConversation", 0x940510, 5),
    INVOKER_HOOK(30, "NetworkAI.RpcCommandCower", 0x93DD40, 6),
    INVOKER_HOOK(31, "NetworkAI.RpcDebugWarp", 0x9408E0, 5),
    INVOKER_HOOK(32, "Mob.RpcAddActionPoints", 0x823C10, 5),
    INVOKER_HOOK(33, "Mob.RpcStartCombatTurn", 0x8253F0, 5),
    INVOKER_HOOK(34, "Mob.RpcEndCombatTurn", 0x823DF0, 5),
    INVOKER_HOOK(35, "Mob.RpcStartCombat", 0x8255B0, 5),
    INVOKER_HOOK(36, "Mob.RpcEndCombat", 0x823FA0, 5),
    INVOKER_HOOK(37, "Mob.RpcSetState", 0x824EA0, 5),
    INVOKER_HOOK(38, "Mob.RpcWarp", 0x826010, 5),
    INVOKER_HOOK(39, "Mob.RpcWarpFromUnderCar", 0x825DB0, 5),
    INVOKER_HOOK(40, "Mob.RpcWarpFromUnderCarByGridLocation", 0x825B40, 7),
    INVOKER_HOOK(41, "Mob.RpcMoveToGrid", 0x8243F0, 5),
    INVOKER_HOOK(42, "Mob.RpcSetCombatStartPosition", 0x824770, 5),
    INVOKER_HOOK(43, "LocalPlayerPartyInput.RpcStop", 0xC4CBD0, 5),
};
static const wl3_offset_check sync_offsets[] = {
    {"", "Mob", "squareShape", MOB_SQUARE_SHAPE},
    {"", "Mob", "inCombat", MOB_IN_COMBAT},
    {"", "Mob", "combatZone", MOB_ZONE},
    {"", "Mob", "navMeshAgent", MOB_AGENT},
    {"", "Mob", "<mobState>k__BackingField", MOB_STATE},
    {"", "Mob", "actionPoints", MOB_AP},
    {"", "Mob", "combatActionState", MOB_ACTION_STATE},
    {"", "Mob", "currentSquare", MOB_SQUARE},
    {"", "Mob", "faction", MOB_FACTION},
    {"", "NetworkAI", "mob", NETAI_MOB},
    {"", "AIAction", "mob", ACTION_MOB},
    {"", "AIAction", "bActive", ACTION_ACTIVE},
    {"", "AIBehaviour", "mob", AIB_MOB},
    {"", "AIBehaviour", "actions", AIB_ACTIONS},
    {"", "CombatZone", "<aStarZone>k__BackingField", ZONE_ASTAR},
    {"", "InputManager", "currentSelectedPc", INPUT_SELECTED_PC},
    {"UnityEngine.Networking", "NetworkReader", "m_buf", READER_BUFFER},
    {"UnityEngine.Networking", "NetBuffer", "m_Buffer", BUFFER_BYTES},
    {"UnityEngine.Networking", "NetBuffer", "m_Pos", BUFFER_POS},
};
static bool hooked_named(void) {
    char name[96];
    size_t hooked = 0;
    if (!wl3_ui_method_rva(wl3_class("", "AIAction_Path"), "IsComplete", 0xEB88B0) ||
        !wl3_ui_method_rva(wl3_class("", "AIAction_PathCar"), "IsComplete", 0xEB6B90) ||
        !wl3_ui_method_rva(wl3_class("", "AIBehaviour_PcCombat"), "AiUpdate", 0x1173F80))
        return false;
    for (size_t i = 0; i < wl3_ms_counted_count; ++i) {
        const wl3_ms_counted_rpc *r = &wl3_ms_counted[i];
        snprintf(name, sizeof(name), "InvokeRpc%s", r->rpc);
        if ((!r->net_echo && (i != hooked++ || sync_hooks[3 + i].site.rva != r->rva)) || !wl3_ui_method_rva(wl3_class("", r->klass), name, r->rva)) {
            wl3_log("combat_move_sync post_init FAIL: %s.%s isn't at RVA 0x%X or out of the hooks' order", r->klass, name, r->rva);
            return false;
        }
    }
    return hooked + 3 == WL3_COUNT(sync_hooks);
}
static bool bind_echo_rows(void) {
    bool move = false, clear = false;
    for (size_t i = 0; i < wl3_ms_counted_count; ++i) {
        if (!wl3_ms_counted[i].net_echo) continue;
        if (!strcmp(wl3_ms_counted[i].rpc, "RpcMove")) {
            echo_rows[WL3_NET_ECHO_MOVE] = i;
            move = true;
        } else if (!strcmp(wl3_ms_counted[i].rpc, "RpcClearAI")) {
            echo_rows[WL3_NET_ECHO_CLEAR_AI] = i;
            clear = true;
        } else
            return false;
    }
    return move && clear;
}
static int sync_post(void) {
    Il2CppClass *mob = wl3_class("", "Mob"), *pc, *astar = wl3_class("", "CombatAStar");
    class_of = (Il2CppClass * (*)(Il2CppObject *)) wl3_il2cpp_export("il2cpp_object_get_class");
    assignable = (bool (*)(Il2CppClass *, Il2CppClass *))wl3_il2cpp_export("il2cpp_class_is_assignable_from");
    virtual_of = (const MethodInfo *(*)(Il2CppObject *, const MethodInfo *))wl3_il2cpp_export("il2cpp_object_get_virtual_method");
    pc_class = pc = wl3_class("", "Pc");
    car_class = wl3_class("", "Car");
    pc_combat_class = wl3_class("", "AIBehaviour_PcCombat");
    ambush_class = wl3_class("", "AIAction_Ambush");
    reload_class = wl3_class("", "AIAction_Reload");
    frame_m = wl3_ui_method_rva(wl3_class("UnityEngine", "Time"), "get_frameCount", 0x299A4F0);
    ap_event_m = wl3_ui_method_rva(wl3_class("", "EventInfo_MobActionPointsChanged"), "Create", 0xD5CD80);
    publish_m = wl3_method(wl3_class("", "EventInfoBase"), "PublishAndRelease", 0);
    input_class = wl3_class("", "InputManager");
    input_field = input_class ? wl3_static_field(input_class, "instance") : NULL;
    netid_m = wl3_method(wl3_class("UnityEngine.Networking", "NetworkBehaviour"), "get_netId", 0);
    transform_m = wl3_method(wl3_class("UnityEngine", "Component"), "get_transform", 0);
    position_m = wl3_method(wl3_class("UnityEngine", "Transform"), "get_position", 0);
    find_m = wl3_ui_method_rva(wl3_class("UnityEngine.Networking", "ClientScene"), "FindLocalObject", 0x1D4D980);
    active_m = wl3_ui_method_rva(mob, "GetActiveAI", 0x81F350);
    node_position_m = wl3_ui_method_rva(wl3_class("", "CombatAStarNode"), "get_position", 0xFCCBD0);
    warp_m = wl3_ui_method_rva(wl3_class("", "MobNetworkNavMeshAgent"), "Warp", 0x1039BF0);
    square_m = wl3_ui_method_rva(mob, "SetCurrentSquareToPosition", 0x82FD70);
    cover_m = wl3_ui_method_rva(mob, "AdjustToCover", 0x810FE0);
    drift_m = wl3_ui_method_rva(mob, "ResetDrift", 0x82E5D0);
    moved_m = wl3_ui_method_rva(wl3_class("", "CombatAStarZone"), "HandleMobMoved", 0x1029C10);
    exited_m = wl3_ui_method_rva(astar, "CarExitedSquare", 0x1032420);
    entered_m = wl3_ui_method_rva(astar, "CarEnteredSquare", 0x10322B0);
    remove_m = wl3_ui_method_rva(pc, "RemoveActionPoints", 0x7F9B40);
    add_m = wl3_ui_method_rva(pc, "AddActionPoints", 0x7E7AF0);
    refresh_m = wl3_ui_method_rva(wl3_class("", "CursorManager"), "Refresh", 0x92FA90);
    range_m = wl3_ui_method_rva(pc, "ShowMovementRange", 0x7FD530);
    if (!class_of || !assignable || !virtual_of || !pc_class || !car_class || !pc_combat_class || !ambush_class || !reload_class || !input_class ||
        !input_field || !netid_m || !transform_m || !position_m || !find_m || !active_m || !node_position_m || !warp_m || !square_m || !cover_m ||
        !drift_m || !moved_m || !exited_m || !entered_m || !remove_m || !add_m || !refresh_m || !range_m || !frame_m || !ap_event_m || !publish_m) {
        wl3_log("combat_move_sync post_init FAIL: binding (pc=%p car=%p ai=%p ambush=%p reload=%p input=%p find=%p active=%p node=%p warp=%p "
                "square=%p cover=%p drift=%p moved=%p exited=%p entered=%p remove=%p add=%p refresh=%p range=%p frame=%p ap-event=%p publish=%p)",
                (void *)pc_class, (void *)car_class, (void *)pc_combat_class, (void *)ambush_class, (void *)reload_class, (void *)input_field,
                (void *)find_m, (void *)active_m, (void *)node_position_m, (void *)warp_m, (void *)square_m, (void *)cover_m, (void *)drift_m,
                (void *)moved_m, (void *)exited_m, (void *)entered_m, (void *)remove_m, (void *)add_m, (void *)refresh_m, (void *)range_m,
                (void *)frame_m, (void *)ap_event_m, (void *)publish_m);
        return 0;
    }
    if (!wl3_list_field_layout_ok(wl3_class("", "AIBehaviour"), "actions")) {
        wl3_log("combat_move_sync post_init FAIL: AIBehaviour.actions layout unexpected");
        return 0;
    }
    if (!hooked_named() || !bind_echo_rows()) {
        wl3_log("combat_move_sync post_init FAIL: a hooked method isn't the one the metadata names at its RVA, or the table and the hooks disagree");
        return 0;
    }
    if (!wl3_players_observe_sessions(session_changed)) {
        wl3_log("combat_move_sync post_init FAIL: no room for a session observer");
        return 0;
    }
    wl3_pos_sync_set_warp_observer(scripted_warp);
    wl3_log("combat_move_sync ready: %zu RPCs counted per party character on every peer", wl3_ms_counted_count);
    return 1;
}
static const char *const sync_deps[] = {"combat_phase", "ui_api", "pos_sync"};
static wl3_feature combat_move_sync = {"combat_move_sync", 0, NULL, 0, sync_hooks, WL3_COUNT(sync_hooks), sync_offsets, WL3_COUNT(sync_offsets),
                                       sync_post, sync_deps, WL3_COUNT(sync_deps), 0, 0};
WL3_REGISTER(combat_move_sync);

static int transport_post(void) {
    if (!wl3_netmsg_register((uint16_t)WL3_MS_MESSAGE, receive, WL3_NETMSG_HOST_TO_CLIENT)) return 0;
    wl3_net_echo_set_observer(party_rpc);
    wl3_log("combat_move_sync_3p ready: the host's end-of-move corrections reach the guests as message 0x%X", WL3_MS_MESSAGE);
    return 1;
}
static const char *const transport_deps[] = {"combat_move_sync", "netmsg_core", "net_echo"};
static wl3_feature combat_move_sync_3p = {"combat_move_sync_3p", WL3_REQUIRES_3P, NULL, 0, NULL, 0, NULL, 0, transport_post, transport_deps,
                                          WL3_COUNT(transport_deps), 0, 0};
WL3_REGISTER(combat_move_sync_3p);
