/* combat_queue: the host's command queue in a shared player phase (docs/COMBAT.md, "Shared player turns"). While a phase
 * runs in a fight, players' commands other than moves run there one at a time, in the order the host gets them, beside
 * everyone's moves and the host's own reactions, turrets and NPCs; with no phase in the fight every site gives the base
 * game's behaviour. combat_queue (flags 0) owns the sites; combat_queue_3p carries the verdict message to the issuing
 * guest. The rules, the tick included, are in combat_queue_logic.c, the guests' argument decoders in
 * combat_queue_args.c, and every path into a command, classified, in combat_queue_sites.c.
 *
 * Host:
 *  - a guest's held command (14 InvokeCmdCmd* entries) runs at once when nothing waits, runs or holds in its fight, its
 *    character is free and the re-check below passes (a failed one is dropped as at a release); otherwise its argument
 *    bytes are kept, and replayed through the entry over a new NetworkReader once its turn comes;
 *  - the host player's held click (14 CallCmd* entries and 5 tail jumps into them), classified by its return address,
 *    runs at once or is kept as typed arguments and replayed through CallCmd*;
 *  - a queued command is re-checked when its turn comes: its objects, then a weapon attack's, a reload's, a crouch's or an
 *    Ambush's AP against what the host's copy will charge, then the game's own tests (a weapon attack's target or area,
 *    an ability's (or an item's) as each copy's RPC resolves it, an interaction's or a conversation's reach);
 *  - a guest's move, weapon swap, unequip or fitted mod (7 entries) for a character with a command waits beside the
 *    queue, its bytes kept, until that command has finished on the host's copy, then runs through its entry; past the
 *    bound a mod still runs and the others are refused (wl3_cq_rule_for). A move is refused for a member that has ended
 *    or whose End Turn waits. At a merge one whose character is now in another phase fight waits there; at the fight's
 *    cleanup a mod is fitted and the others are refused. A mod whose player has left is fitted through the host's own
 *    input object. An equip from the inventory passes, logged, and so do the
 *    game's grants (3 entries);
 *  - a member's End Turn waits until its queued and running commands and held changes have run and its characters
 *    have left the acting state (combat_phase asks defer_end; the tick reports it due and runs it through
 *    wl3_combat_phase_end_deferred);
 *  - the game's end-of-turn Prepare (Pc.TryActivatePrepareAbility) isn't queued: the owners ruled that it fires at once
 *    as in the base game; its attack is a hold once AddAction adds it (below);
 *  - AIBehaviour.AddAction asks wl3_cq_on_added whose each added action is: the running command's (an action on its
 *    character other than a wait, or for a conversation a wait whose character that is), a hold (any other
 *    AIAction_Attack or conversation wait whose character is in a phase fight) or neither; a wait's character is its
 *    conversingWithPc, or the mob it's added to when that is null (owner_of). combat_phase's turn loop calls the tick,
 *    whose decisions are wl3_cq_tick's and whose game facts are asked here.
 * Guests count each held send per character, as the host counts their arrivals, so the host's verdict names the command
 * it answers. A dropped or refused command shows "Action cancelled: <reason>" over its character with the game's refusal
 * sound, and a refused move releases combat_moveguard's guard.
 * Every peer: a local character is busy while a command of its waits in the host's queue or its member's End Turn waits
 * (the host), or while a command of its has no terminal verdict yet (a guest's open counts, in the view of the fight it
 * was made in). For a busy character InputManager.CanCommandPC, ActionButtonUtil.CanActivateRightNow (but End Turn's),
 * the equip check (but under the equip RPC's apply, Equipment.OnClientEquip), the weapon swap and the mod window's
 * apply say no, as the game does there where it has a refusal (the mod window has none, and shows "Action cancelled:
 * character is busy"). The top-centre label (combat_waiting_label) names what the player's first queued command waits
 * behind. Every gate, its callers classified, is in combat_queue_sites.c. */
#include "../core/il2cpp.h"
#include "../game/netmsg.h"
#include "../game/players.h"
#include "ui_api.h"
#include "combat_phase_api.h"
#include "combat_queue_api.h"
#include "combat_queue_args.h"
#include "combat_queue_logic.h"
#include "combat_queue_sites.h"
#include "combat_turnlog_logic.h"
#include <intrin.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#pragma intrinsic(_ReturnAddress)

#define F(t, p, o) (*(t *)((unsigned char *)(p) + (o)))
#define MOB_IN_COMBAT 0x84u
#define MOB_ZONE 0x88u
#define MOB_STATE 0x10Cu
#define MOB_AP 0x110u
#define MOB_ACTION_STATE 0x120u
#define MOB_FACTION 0x164u
#define ZONE_PCS 0x60u
#define AIB_MOB 0x30u
#define AIB_ACTIONS 0x38u
#define WAIT_PC 0x40u
#define READER_BUFFER 0x10u
#define NETBUF_BYTES 0x10u
#define NETBUF_POS 0x18u
#define LCM_GAME_TIMER 0x1Cu
#define SIDES 48u
#define SIDE_ACTIONS 16u
#define FREE_STATE_IDLE 2
#define FREE_STATE_AMBUSH 4
#define EQUIPMENT_MOB 0x80u
#define INPUT_SELECTED_PC 0x58u
#define MOD_WINDOW_PC 0x148u
#define APPLY_MODS_RVA 0xC7D7D0u
/* GUIUtils.GetText_UI ids of the equip check's own refusals */
#define TEXT_EQUIP_BLOCKED 0x93C
#define TEXT_UNEQUIP_BLOCKED 0x9DB
/* CanUseAbilityReason.DoesNotHaveRequiredItem */
#define USE_NO_ITEM 9
/* AIAction_Crouch.IsComplete's RemoveActionPoints(2) in combat (0xEB3550), which ActionButtonUtil.ShouldEnableCrouchButton
 * asks of the AP */
#define CROUCH_AP 2

void wl3_combat_moveguard_disarm(uint32_t net_id);
void wl3_combat_waiting_label_queued(const char *(*text)(void));
int wl3_combat_waiting_label_update(void);

typedef struct { float x, y, z; } v3;
static wl3_feature combat_queue, combat_queue_3p;

/* A held command's CallCmd* arguments as il2cpp_runtime_invoke takes them for the replay. P_OBJS: a GameObject[] (not
 * a UnityEngine.Object, so never asked if alive). */
typedef enum { P_OBJ, P_OBJS, P_BOOL, P_I32, P_F32, P_V3, P_U64 } param_kind;
static param_kind param_of(wl3_cq_field field) {
    switch (field) {
    case WL3_CQ_F_GAME_OBJECT: return P_OBJ;
    case WL3_CQ_F_GAME_OBJECTS: return P_OBJS;
    case WL3_CQ_F_BOOLEAN: return P_BOOL;
    case WL3_CQ_F_INT32:
    case WL3_CQ_F_PACKED32: return P_I32;
    case WL3_CQ_F_SINGLE: return P_F32;
    case WL3_CQ_F_VECTOR3: return P_V3;
    case WL3_CQ_F_PACKED64: return P_U64;
    }
    return P_U64;
}

/* ---- state ---- */
typedef struct {
    uintptr_t zone;
    uint32_t net_id, phase;
    wl3_cq_queue q;
    unsigned queued, started, dropped, holds_added;
    uint64_t wait_ms[WL3_CQ_CLASSES], run_ms[WL3_CQ_CLASSES];
} fight;
/* FROM_CHANGE: a guest's held move or equipment change, kept by its wl3_cq_held id; the others are records. */
typedef enum { FROM_GUEST, FROM_HOST, FROM_CHANGE } origin;
typedef struct {
    bool used;
    origin from;
    uintptr_t zone;
    uint32_t id;
    int command;
    int sender_faction;
    uint32_t mob, input, connection;
    wl3_cq_args args;
    uint32_t object[WL3_CQ_MAX_FIELDS];
    unsigned char value[WL3_CQ_MAX_FIELDS][16];
    size_t length;
    unsigned char bytes[WL3_NETMSG_MAX_PAYLOAD];
    uint32_t aib[SIDE_ACTIONS], action[SIDE_ACTIONS];
    unsigned actions;
    int first_add;
    bool free_threw;
    bool judged; /* the last re-check reached its AP verdict, on judged_ap and judged_cost (-1: unknown) */
    int judged_ap, judged_cost;
} side;
static fight fights[WL3_PHASE_ZONES];
static side sides[SIDES];
static wl3_cq_counts guest_counts[2];
static wl3_cq_counts sent_counts;
static wl3_cq_blocks blocks;
static int replaying, releasing, applying;
static uint64_t game_ms;
static double game_seconds;
static float last_timer;
static bool timer_read;
static wl3_turnlog_rate queue_rate, hold_rate, refuse_rate, wire_rate, caller_rate;
typedef struct {
    uint32_t character, count, behind;
    unsigned place;
} cue_entry;
static cue_entry cues[WL3_CQ_BLOCKS];
static uint32_t label_behind, gate_noted[WL3_CQ_GATES];
static char label_text[192];

static Il2CppClass *pc_class, *mob_class, *attack_class, *talk_class, *lifecycle_class, *byte_class, *reader_class, *input_class,
    *local_player_class;
static FieldInfo *input_field;
static Il2CppClass *(*class_of)(Il2CppObject *);
static bool (*assignable)(Il2CppClass *, Il2CppClass *);
static const char *(*class_name)(Il2CppClass *);
static const MethodInfo *(*virtual_of)(Il2CppObject *, const MethodInfo *);
static const MethodInfo *netid_m, *find_local_m, *connection_m, *can_command_m, *can_attack_m, *can_move_attack_m, *reload_ap_m, *attack_ap_m, *ambush_ap_m,
    *reason_text_m, *print_m, *negative_m, *reader_ctor_m, *frame_m, *position_m, *transform_m, *ui_instance_m, *show_error_m,
    *text_ui_m, *ability_m, *item_ability_m, *can_activate_m, *use_reason_m, *use_text_m, *can_interact_m, *can_talk_m;
static const MethodInfo *callcmd_m[WL3_CQ_E_HELD], *invoke_m[WL3_CQ_E_COUNT];

/* ---- logging ---- */
static bool admit_line(wl3_turnlog_rate *rate, const char *kind) {
    unsigned dropped = 0;
    wl3_turnlog_verdict verdict = wl3_turnlog_rate_take(rate, GetTickCount64(), &dropped);
    if (verdict == WL3_TURNLOG_DROP) return false;
    if (dropped) wl3_log("combat_queue: %u %s lines were dropped by the rate limit", dropped, kind);
    if (verdict == WL3_TURNLOG_WRITE_LAST) wl3_log("combat_queue: the %s lines reach their limit after this one", kind);
    return true;
}

/* ---- the game's objects ---- */
static bool is_host(void) { return wl3_local_faction() == 0; }
static bool is_a(void *object, Il2CppClass *klass) {
    return object && klass && class_of && assignable && assignable(klass, class_of((Il2CppObject *)object));
}
static const char *type_name(void *object) {
    const char *n = object && class_of && class_name ? class_name(class_of((Il2CppObject *)object)) : NULL;
    return n ? n : "?";
}
static wl3_cq_added_kind added_kind(void *action) {
    return is_a(action, talk_class) ? WL3_CQ_ADDED_WAIT : is_a(action, attack_class) ? WL3_CQ_ADDED_ATTACK : WL3_CQ_ADDED_OTHER;
}
/* A wait whose conversingWithPc is null is the mob's: CommandInteract sends each party PC near the talker a wait,
 * through CmdWaitForConversation with the NPC, whose GetComponent<Pc> is null. */
static void *owner_of(void *aib, void *action, wl3_cq_added_kind kind) {
    void *pc = kind == WL3_CQ_ADDED_WAIT ? F(void *, action, WAIT_PC) : NULL;
    return pc ? pc : F(void *, aib, AIB_MOB);
}
static uint32_t net_id_of(void *behaviour) {
    return behaviour && netid_m ? ((uint32_t(*)(void *, const MethodInfo *))wl3_method_pointer(netid_m))(behaviour, netid_m) : 0u;
}
static void *live(uint32_t handle) {
    void *o = handle ? wl3_gc_target(handle) : NULL;
    return o && wl3_ui_alive(o) ? o : NULL;
}
static void *mob_of(void *game_object) { return game_object && wl3_ui_alive(game_object) ? wl3_ui_component(game_object, "", "Mob") : NULL; }
static void *targetable_of(void *game_object) {
    return game_object && wl3_ui_alive(game_object) ? wl3_ui_component(game_object, "", "Targetable") : NULL;
}
static void *object_for(uint32_t net_id) {
    void *args[1], *go = NULL;
    args[0] = &net_id;
    if (!net_id || !wl3_ui_invoke_checked(find_local_m, NULL, args, &go)) return NULL;
    return go;
}
static bool standing(void *mob) { return F(unsigned char, mob, MOB_STATE) == 0; }
static int faction_of(void *mob) { return F(int, mob, MOB_FACTION); }
static void *zone_of(void *mob) { return mob && F(bool, mob, MOB_IN_COMBAT) ? F(void *, mob, MOB_ZONE) : NULL; }
static int frame_now(void) { return frame_m ? ((int (*)(const MethodInfo *))wl3_method_pointer(frame_m))(frame_m) : 0; }
static void advance_clock(void) {
    void *lifecycle = NULL;
    float now;
    if (!lifecycle_class || !wl3_static_get(lifecycle_class, "<Instance>k__BackingField", &lifecycle) || !lifecycle) {
        timer_read = false;
        return;
    }
    now = F(float, lifecycle, LCM_GAME_TIMER);
    if (timer_read && now > last_timer) game_seconds += (double)(now - last_timer);
    last_timer = now;
    timer_read = true;
    game_ms = (uint64_t)(game_seconds * 1000.0);
}
static bool position(void *component, v3 *out) {
    void *t = NULL, *p = NULL;
    if (!wl3_ui_invoke_checked(transform_m, component, NULL, &t) || !t || !wl3_ui_invoke_checked(position_m, t, NULL, &p) || !p)
        return false;
    *out = *(v3 *)wl3_ui_unbox(p);
    return true;
}
/* A character that isn't a Pc takes the action-state test (none is known: the Kodiak is a Pc). CanCommandPC's own gate
 * passes this call through (releasing), or it would hold up the host's own release of a queued command. */
static bool free_to_act(void *mob, bool *threw) {
    void *input = NULL, *args[1], *answer = NULL, *v;
    int state = F(int, mob, MOB_ACTION_STATE), ok;
    *threw = false;
    if (is_a(mob, pc_class) && wl3_static_read(input_class, input_field, &input) && input) {
        args[0] = mob;
        ++releasing;
        ok = wl3_ui_invoke_quiet(can_command_m, input, args, &answer);
        --releasing;
        if (!ok) {
            *threw = true;
            return false;
        }
        return (v = wl3_ui_unbox(answer)) != NULL && *(bool *)v;
    }
    return state == FREE_STATE_IDLE || state == FREE_STATE_AMBUSH;
}
static uint8_t ap_of(void *mob) {
    int ap = mob ? F(int, mob, MOB_AP) : 0;
    return (uint8_t)(ap < 0 ? 0 : ap > 255 ? 255 : ap);
}

/* ---- "Action cancelled: <reason>" over the character, as InputManager prints the game's own refusals ---- */
static void cancelled(void *mob, int reason) {
    void *ftm = wl3_ui_singleton("InXile.UI", "FloatingTextManager"), *sfx = wl3_ui_singleton("InXile.UI.WL3", "GUISFXHelper");
    void *args[2], *text = NULL;
    char why[192], line[256];
    const char *own = wl3_cq_reason_text(reason);
    int game = wl3_cq_use_reason_game(reason), ui = wl3_cq_reason_ui_text(reason);
    why[0] = 0;
    if (reason >= 1 && reason <= WL3_CQ_GAME_REASONS) {
        args[0] = &reason;
        if (wl3_ui_invoke_checked(reason_text_m, NULL, args, &text)) wl3_ui_utf8(text, why, sizeof(why));
    } else if (game) {
        args[0] = &game;
        if (wl3_ui_invoke_checked(use_text_m, NULL, args, &text)) wl3_ui_utf8(text, why, sizeof(why));
    } else if (ui) {
        args[0] = &ui;
        if (wl3_ui_invoke_checked(text_ui_m, NULL, args, &text)) wl3_ui_utf8(text, why, sizeof(why));
    } else if (own)
        snprintf(why, sizeof(why), "%s", own);
    /* GUIUtils.GetCanUseAbilityReasonDisplayString gives String.Empty for 9-12, and a text that can't be read is empty
     * too: those show "could not start". */
    if (!why[0]) snprintf(why, sizeof(why), "%s", wl3_cq_reason_text(WL3_CQ_R_REPLAY));
    if (!mob || !ftm) return;
    snprintf(line, sizeof(line), "Action cancelled: %s", why);
    args[0] = mob;
    args[1] = wl3_string_new(line);
    if (args[1]) wl3_ui_invoke_checked(print_m, ftm, args, NULL);
    if (sfx) wl3_ui_invoke_checked(negative_m, sfx, NULL, NULL);
}

/* ---- fights and records ---- */
static fight *fight_find(uintptr_t zone) {
    for (unsigned i = 0; i < WL3_PHASE_ZONES; ++i)
        if (fights[i].zone == zone) return &fights[i];
    return NULL;
}
static fight *fight_for(void *zone, const wl3_phase *view, uint32_t net_id) {
    fight *f = fight_find((uintptr_t)zone);
    if (f) return f;
    if (!(f = fight_find(0))) return NULL;
    memset(f, 0, sizeof(*f));
    f->zone = (uintptr_t)zone;
    f->net_id = net_id;
    f->phase = view->id;
    return f;
}
static fight *phase_fight_elsewhere(void *mob, const fight *besides) {
    void *zone = zone_of(mob);
    uint32_t zone_id = 0;
    const wl3_phase *view = zone && (void *)besides->zone != zone ? wl3_combat_phase_view(zone, &zone_id) : NULL;
    return view ? fight_for(zone, view, zone_id) : NULL;
}
static side *side_find(uintptr_t zone, uint32_t id) {
    for (unsigned i = 0; i < SIDES; ++i)
        if (sides[i].used && sides[i].zone == zone && sides[i].id == id) return &sides[i];
    return NULL;
}
static side *side_free(void) {
    for (unsigned i = 0; i < SIDES; ++i)
        if (!sides[i].used) return &sides[i];
    return NULL;
}
static void release_handle(uint32_t *h) {
    if (*h) wl3_gc_free(*h);
    *h = 0;
}
static void side_drop(side *s) {
    release_handle(&s->mob);
    release_handle(&s->input);
    release_handle(&s->connection);
    for (unsigned i = 0; i < WL3_CQ_MAX_FIELDS; ++i) release_handle(&s->object[i]);
    for (unsigned i = 0; i < s->actions; ++i) {
        release_handle(&s->aib[i]);
        release_handle(&s->action[i]);
    }
    memset(s, 0, sizeof(*s));
}
static void hold_free(wl3_cq_hold h) {
    release_handle(&h.aib_handle);
    release_handle(&h.action_handle);
}
static bool hold_add(fight *f, void *aib, void *action, uint32_t mob_net_id, uint32_t owner, int faction, bool carried, uint32_t bound_ms) {
    wl3_cq_hold h;
    if (wl3_cq_hold_find(&f->q, (uintptr_t)action) >= 0) return true;
    memset(&h, 0, sizeof(h));
    h.action = (uintptr_t)action;
    h.mob_net_id = mob_net_id;
    h.owner = owner;
    h.faction = faction;
    h.carried = carried;
    h.since_ms = game_ms;
    h.bound_ms = bound_ms;
    h.aib_handle = wl3_gc_handle((Il2CppObject *)aib, 0);
    h.action_handle = wl3_gc_handle((Il2CppObject *)action, 0);
    if (!wl3_cq_hold_add(&f->q, &h)) {
        hold_free(h);
        return false;
    }
    ++f->holds_added;
    return true;
}
static void **list_items(void *list, int *n) {
    void *items;
    if (!list || !(items = F(void *, list, 0x10))) return NULL;
    *n = F(int, list, 0x18);
    if (*n < 0 || (size_t)*n > F(size_t, items, 0x18)) return NULL;
    return (void **)((unsigned char *)items + 0x20);
}
static bool listed(void *aib, void *action) {
    int n = 0;
    void **items = list_items(aib ? F(void *, aib, AIB_ACTIONS) : NULL, &n);
    for (int i = 0; items && i < n; ++i)
        if (items[i] == action) return true;
    return false;
}
static unsigned live_actions(const side *s, bool *talking) {
    unsigned n = 0;
    *talking = false;
    for (unsigned i = 0; i < s->actions; ++i) {
        void *aib = live(s->aib[i]), *action = wl3_gc_target(s->action[i]);
        if (aib && action && listed(aib, action)) {
            ++n;
            if (is_a(action, talk_class)) *talking = true;
        }
    }
    return n;
}

/* ---- verdicts (host -> the issuing guest) ---- */
static void send_to(void *conn, const fight *f, wl3_cq_verdict_kind kind, const wl3_cq_record *r, int reason, void *mob) {
    unsigned char wire[WL3_CQ_WIRE_SIZE];
    wl3_cq_verdict v;
    memset(&v, 0, sizeof(v));
    if (!conn || !wl3_feature_active(&combat_queue_3p)) return;
    v.kind = kind;
    v.zone = f->net_id;
    v.phase = f->phase;
    v.character = r->character;
    v.count = r->issue;
    v.reason = (uint8_t)reason;
    v.klass = (uint8_t)r->klass;
    v.ap = ap_of(mob);
    if (kind == WL3_CQ_V_QUEUED) {
        v.behind = r->sent_behind;
        v.place = (uint8_t)r->sent_place;
    }
    if (!wl3_cq_encode(wire, &v) || wl3_netmsg_send(conn, WL3_CQ_MESSAGE, wire, sizeof(wire)) < 0) {
        if (admit_line(&wire_rate, "message"))
            wl3_log("combat_queue: the %s verdict for net=%u count %u could not be sent", wl3_cq_verdict_name(kind), r->character, r->issue);
    }
}
static void send_verdict(const fight *f, const side *s, wl3_cq_verdict_kind kind, const wl3_cq_record *r, int reason) {
    if (s && s->from == FROM_GUEST) send_to(wl3_gc_target(s->connection), f, kind, r, reason, live(s->mob));
}
static void send_refusal(void *conn, uint32_t zone_id, uint32_t phase, uint32_t character, bool move, int reason, void *mob) {
    unsigned char wire[WL3_CQ_WIRE_SIZE];
    wl3_cq_verdict v;
    memset(&v, 0, sizeof(v));
    if (!conn || !wl3_feature_active(&combat_queue_3p)) return;
    v.kind = WL3_CQ_V_REFUSED;
    v.zone = zone_id;
    v.phase = phase;
    v.character = character;
    v.reason = (uint8_t)reason;
    v.klass = move ? WL3_CQ_V_MOVE : WL3_CQ_V_CHANGE;
    v.ap = ap_of(mob);
    if (wl3_cq_encode(wire, &v)) wl3_netmsg_send(conn, WL3_CQ_MESSAGE, wire, sizeof(wire));
}

/* ---- the tick's effects ---- */
static const char *drop_stage_name(wl3_cq_drop_stage at) {
    switch (at) {
    case WL3_CQ_AT_QUEUED: return "while queued";
    case WL3_CQ_AT_RECHECK: return "at its re-check";
    case WL3_CQ_AT_RUN: return "when it was run";
    case WL3_CQ_AT_PHASE_END: return "with the phase";
    case WL3_CQ_AT_ARRIVAL: return "at its re-check on arrival";
    }
    return "?";
}
static void ap_note(char *out, size_t size, const side *s) {
    out[0] = 0;
    if (!s || !s->judged) return;
    if (s->judged_cost >= 0) snprintf(out, size, " (host AP %d, cost %d)", s->judged_ap, s->judged_cost);
    else snprintf(out, size, " (host AP %d, cost ?)", s->judged_ap);
}
static void dropped(fight *f, const wl3_cq_effect *e, side *s) {
    const wl3_cq_record *r = &e->rec;
    if (s && e->notify) switch (s->from) {
        case FROM_GUEST: send_verdict(f, s, WL3_CQ_V_DROPPED, r, e->why); break;
        case FROM_HOST: cancelled(live(s->mob), e->why); break;
        case FROM_CHANGE: break;
        }
    ++f->dropped;
    if (admit_line(&queue_rate, "queue")) {
        char note[48] = "";
        if (e->at == WL3_CQ_AT_RECHECK || e->at == WL3_CQ_AT_ARRIVAL) ap_note(note, sizeof(note), s);
        wl3_log("combat_queue: zone %u: %s %s of net=%u (faction %d, count %u) dropped %s: %s%s", f->net_id, r->guest ? "guest" : "host",
                wl3_cq_class_name(r->klass), r->character, r->faction, r->issue, drop_stage_name(e->at), wl3_cq_reason_name(e->why), note);
    }
    if (s) side_drop(s);
}
static void finished(fight *f, const wl3_cq_effect *e, side *s) {
    const wl3_cq_record *r = &e->rec;
    uint64_t run = game_ms - r->started_ms;
    if (e->why == WL3_CQ_DONE_PHASE_ENDED && s) {
        fight *to = phase_fight_elsewhere(live(s->mob), f);
        for (unsigned i = 0; to && i < s->actions; ++i) {
            void *aib = live(s->aib[i]), *action = wl3_gc_target(s->action[i]);
            if (aib && action && listed(aib, action) &&
                hold_add(to, aib, action, net_id_of(F(void *, aib, AIB_MOB)), r->character, r->faction, true, wl3_cq_hold_bound(added_kind(action))) &&
                admit_line(&hold_rate, "hold"))
                wl3_log("combat_queue: zone %u: net=%u's running %s moved here with a merge; it holds the queue until it ends", to->net_id,
                        r->character, wl3_cq_class_name(r->klass));
        }
    } else if (e->why != WL3_CQ_DONE_ACTIONS && e->why != WL3_CQ_DONE_AMBUSH && admit_line(&queue_rate, "queue")) {
        void *mob = s ? live(s->mob) : NULL;
        bool talking;
        wl3_log("combat_queue: zone %u: backstop %s for net=%u's %s (action state %d, %u actions still listed)", f->net_id,
                wl3_cq_progress_name(e->why), r->character, wl3_cq_class_name(r->klass), mob ? F(int, mob, MOB_ACTION_STATE) : 0,
                s ? live_actions(s, &talking) : 0u);
    }
    if (run > f->run_ms[r->klass]) f->run_ms[r->klass] = run;
    if (admit_line(&queue_rate, "queue"))
        wl3_log("combat_queue: zone %u: %s %s of net=%u finished %s (run %llu ms, first action after %d frames, %u actions)", f->net_id,
                r->guest ? "guest" : "host", wl3_cq_class_name(r->klass), r->character, wl3_cq_progress_name(e->why), (unsigned long long)run,
                s ? s->first_add : -1, s ? s->actions : 0u);
    if (s) side_drop(s);
}
static void hold_ended(fight *f, const wl3_cq_effect *e) {
    const wl3_cq_hold *h = &e->hold;
    void *aib = live(h->aib_handle), *action = wl3_gc_target(h->action_handle);
    if (e->why == WL3_CQ_HOLD_PHASE_ENDED) {
        fight *to = aib ? phase_fight_elsewhere(owner_of(aib, action, added_kind(action)), f) : NULL;
        if (to && action && listed(aib, action)) hold_add(to, aib, action, h->mob_net_id, h->owner, h->faction, h->carried, h->bound_ms);
    } else if (admit_line(&hold_rate, "hold"))
        wl3_log("combat_queue: zone %u: the hold of %s on net=%u ended (%s after %llu ms)", f->net_id, type_name(action), h->mob_net_id,
                e->why == WL3_CQ_HOLD_LEFT ? "left its list" : "timed out", (unsigned long long)(game_ms - h->since_ms));
    hold_free(*h);
}
static bool replay(side *s);
static bool replay_bytes(side *s, void *input);
static bool apply(fight *f, const wl3_cq_effects *fx);
static const char *change_why_name(int why) {
    switch (why) {
    case WL3_CQ_CHANGE_FREE: return "its command has finished";
    case WL3_CQ_CHANGE_TIMED_OUT: return "its wait ran out";
    case WL3_CQ_CHANGE_PHASE_ENDED: return "the phase ended";
    case WL3_CQ_CHANGE_CLEANED_UP: return "the fight was cleaned up";
    }
    return "?";
}
static bool change_can_run(const side *s) {
    void *conn = wl3_gc_target(s->connection);
    return live(s->mob) && live(s->input) && conn && wl3_netmsg_sender_faction(conn) == s->sender_faction;
}
static void refuse_change(const fight *f, const wl3_cq_held *h, int reason, side *s) {
    if (s) send_refusal(wl3_gc_target(s->connection), f->net_id, f->phase, h->character, h->kind == WL3_CQ_CHANGE_MOVE, reason, live(s->mob));
    if (admit_line(&refuse_rate, "refusal"))
        wl3_log("combat_queue: zone %u: guest %s of net=%u refused after %llu ms: %s", f->net_id, s ? wl3_cq_schema_of(s->command)->name : "change",
                h->character, (unsigned long long)(game_ms - h->since_ms), wl3_cq_reason_name(reason));
    if (s) side_drop(s);
}
static bool change_carried(const fight *f, const wl3_cq_held *h, side *s) {
    fight *to = phase_fight_elsewhere(live(s->mob), f);
    const wl3_phase *view = to ? wl3_combat_phase_view((void *)to->zone, NULL) : NULL;
    wl3_cq_change_submit sub;
    wl3_cq_change_admission a;
    if (!view) return false;
    memset(&sub, 0, sizeof(sub));
    sub.kind = h->kind;
    sub.faction = h->faction;
    sub.character = h->character;
    sub.now_ms = h->since_ms;
    sub.room = true;
    a = wl3_cq_change_admit(&to->q, view, &sub);
    switch (a.kind) {
    case WL3_CQ_CHANGE_ADMIT_PASS: return false;
    case WL3_CQ_CHANGE_ADMIT_HOLD:
        s->zone = to->zone;
        s->id = a.id;
        if (admit_line(&queue_rate, "queue"))
            wl3_log("combat_queue: zone %u: guest %s of net=%u moved here with a merge; it waits for its command to finish", to->net_id,
                    wl3_cq_schema_of(s->command)->name, h->character);
        return true;
    case WL3_CQ_CHANGE_ADMIT_REFUSE: refuse_change(to, h, a.reason, s); return true;
    }
    return false;
}
static void *local_input(void) {
    void *lp = NULL;
    return wl3_static_get(local_player_class, "instance", &lp) && lp ? wl3_ui_get(lp, "input") : NULL;
}
static void change_released(fight *f, const wl3_cq_effect *e, side *s) {
    const wl3_cq_held *h = &e->held;
    const char *name = s ? wl3_cq_schema_of(s->command)->name : "change";
    void *stand_in = NULL;
    bool can, ran;
    if (e->why == WL3_CQ_CHANGE_PHASE_ENDED && s && change_carried(f, h, s)) return;
    can = s && change_can_run(s);
    /* A held mod's item has left the inventory on its player's peer, so it is fitted though that player has left:
     * CmdModEquippedItem's body is the character's Equipment.CallRpcModEquipment and doesn't read its input object. */
    if (!can && s && h->kind == WL3_CQ_CHANGE_MOD && live(s->mob)) stand_in = local_input();
    ran = can ? replay(s) : stand_in && replay_bytes(s, stand_in);
    if (admit_line(&queue_rate, "queue"))
        wl3_log("combat_queue: zone %u: guest %s of net=%u %s after %llu ms (%s)", f->net_id, name, h->character,
                ran ? (stand_in ? "is fitted through the host's own input: its player has left" : "runs")
                : can || stand_in ? "could not be run"
                                  : "is dropped: its player or character is gone",
                (unsigned long long)(game_ms - h->since_ms), change_why_name(e->why));
    if (can && !ran) send_refusal(wl3_gc_target(s->connection), f->net_id, f->phase, h->character, h->kind == WL3_CQ_CHANGE_MOVE, WL3_CQ_R_REPLAY, live(s->mob));
    if (s) side_drop(s);
}
static void end_released(fight *f, const wl3_cq_effect *e) {
    bool runs = e->why == WL3_CQ_END_DUE || e->why == WL3_CQ_END_UNSETTLED;
    if (admit_line(&queue_rate, "queue")) switch (e->why) {
        case WL3_CQ_END_DUE: wl3_log("combat_queue: zone %u: faction %d's End Turn runs now: its commands have run", f->net_id, e->faction); break;
        case WL3_CQ_END_UNSETTLED:
            wl3_log("combat_queue: zone %u: faction %d's End Turn runs now: its commands have run, but net=%u still acts after %u ms", f->net_id,
                    e->faction, e->rec.character, WL3_CQ_SETTLE_MS);
            break;
        case WL3_CQ_END_CANCELLED:
            wl3_log("combat_queue: zone %u: faction %d's waiting End Turn is dropped: the member has ended otherwise", f->net_id, e->faction);
            break;
        case WL3_CQ_END_PHASE_ENDED:
            wl3_log("combat_queue: zone %u: faction %d's waiting End Turn is dropped: the phase has ended", f->net_id, e->faction);
            break;
        }
    wl3_combat_phase_end_deferred((void *)f->zone, e->faction, runs);
}
static bool start_ran(fight *f, const wl3_cq_effect *e, side *s) {
    static wl3_cq_effects failed;
    const wl3_cq_record *r = &e->rec;
    uint64_t wait = game_ms - r->queued_ms;
    if (wait > f->wait_ms[r->klass]) f->wait_ms[r->klass] = wait;
    if (admit_line(&queue_rate, "queue"))
        wl3_log("combat_queue: zone %u: %s %s of net=%u released after %llu ms", f->net_id, r->guest ? "guest" : "host", wl3_cq_class_name(r->klass),
                r->character, (unsigned long long)wait);
    if (!s || !replay(s)) {
        wl3_cq_run_failed(&f->q, r->id, &failed);
        apply(f, &failed);
        return false;
    }
    ++f->started;
    send_verdict(f, s, WL3_CQ_V_STARTED, r, 0);
    return true;
}
/* True when a start's replay failed, to tick again. wl3_cq_tick works out the queued verdicts as if its start ran, so
 * that tick's are skipped. */
static bool apply(fight *f, const wl3_cq_effects *fx) {
    bool failed = false;
    for (unsigned i = 0; i < fx->n; ++i) {
        const wl3_cq_effect *e = &fx->fx[i];
        switch (e->kind) {
        case WL3_CQ_FX_DROP: dropped(f, e, side_find(f->zone, e->rec.id)); break;
        case WL3_CQ_FX_FINISH: finished(f, e, side_find(f->zone, e->rec.id)); break;
        case WL3_CQ_FX_HOLD_END: hold_ended(f, e); break;
        case WL3_CQ_FX_START:
            if (!start_ran(f, e, side_find(f->zone, e->rec.id))) failed = true;
            break;
        case WL3_CQ_FX_QUEUED: break;
        case WL3_CQ_FX_CHANGE_RUN: change_released(f, e, side_find(f->zone, e->held.id)); break;
        case WL3_CQ_FX_CHANGE_REFUSE: refuse_change(f, &e->held, e->why, side_find(f->zone, e->held.id)); break;
        case WL3_CQ_FX_END: end_released(f, e); break;
        }
    }
    for (unsigned i = 0; i < fx->n && !failed; ++i)
        if (fx->fx[i].kind == WL3_CQ_FX_QUEUED) send_verdict(f, side_find(f->zone, fx->fx[i].rec.id), WL3_CQ_V_QUEUED, &fx->fx[i].rec, 0);
    return failed;
}
static void log_counts(const fight *f) {
    char text[512];
    size_t used = 0;
    text[0] = 0;
    for (int k = 0; k < WL3_CQ_CLASSES; ++k)
        if (f->wait_ms[k] || f->run_ms[k]) {
            int n = snprintf(text + used, sizeof(text) - used, "%s %s wait<=%llu run<=%llu", used ? ";" : "", wl3_cq_class_name(k),
                             (unsigned long long)f->wait_ms[k], (unsigned long long)f->run_ms[k]);
            if (n < 0 || (size_t)n >= sizeof(text) - used) break;
            used += (size_t)n;
        }
    if (f->queued || f->started || f->dropped || f->holds_added)
        wl3_log("combat_queue: zone %u phase %u: %u queued, %u started from the queue, %u dropped, %u holds (ms:%s)", f->net_id, f->phase,
                f->queued, f->started, f->dropped, f->holds_added, used ? text : " -");
}
/* The fight's phase has ended (the fight is over, or a merge absorbed it); a running command's actions and the holds
 * still listed become holds of the fight their characters are in now, if a phase runs there. */
static void retire(fight *f) {
    static wl3_cq_effects fx;
    wl3_cq_retire(&f->q, &fx);
    apply(f, &fx);
    log_counts(f);
    memset(f, 0, sizeof(*f));
}
static void refresh_label(void);
static void forget(void *zone) {
    static wl3_cq_effects fx;
    fight *f = fight_find((uintptr_t)zone);
    if (!f) {
        refresh_label();
        return;
    }
    wl3_cq_drop_changes(&f->q, &fx);
    apply(f, &fx);
    for (unsigned i = 0; i < SIDES; ++i)
        if (sides[i].used && sides[i].zone == (uintptr_t)zone) side_drop(&sides[i]);
    for (unsigned i = 0; i < f->q.holds; ++i) hold_free(f->q.hold[i]);
    log_counts(f);
    memset(f, 0, sizeof(*f));
    refresh_label();
}

/* ---- admission ---- */
typedef struct {
    bool run_now;
    fight *tracking;
    uint32_t id;
    int refusal;
} plan;
typedef struct {
    int command, sender;
    const wl3_cq_args *args;
    void *input, *connection;
} guest_from;
static int recheck(side *s);
static plan refused_on_arrival(fight *f, uint32_t id, int reason) {
    static wl3_cq_effects fx;
    plan p = {false, NULL, 0, reason};
    wl3_cq_drop_on_arrival(&f->q, id, reason, &fx);
    apply(f, &fx);
    return p;
}
static plan admit_command(void *mob, void *zone, const wl3_phase *view, uint32_t zone_id, wl3_cq_class klass, uint32_t issue,
                          const guest_from *g, side **made) {
    fight *f = fight_for(zone, view, zone_id);
    side *s = side_free();
    wl3_cq_submit sub;
    wl3_cq_admission a;
    plan p = {true, NULL, 0, 0};
    uint32_t character = net_id_of(mob);
    bool may_run, threw = false, guest = g != NULL;
    int reason;
    *made = NULL;
    advance_clock();
    if (!character) {
        if (admit_line(&queue_rate, "queue")) wl3_log("combat_queue: a %s for a character with no net id runs as in the base game", wl3_cq_class_name(klass));
        return p;
    }
    if (!f) {
        if (admit_line(&queue_rate, "queue"))
            wl3_log("combat_queue: no room to track another fight for net=%u's %s; it runs as in the base game", character, wl3_cq_class_name(klass));
        return p;
    }
    may_run = wl3_cq_may_run_now(&f->q, view);
    memset(&sub, 0, sizeof(sub));
    sub.klass = klass;
    sub.faction = faction_of(mob);
    sub.character = character;
    sub.issue = issue;
    sub.guest = guest;
    sub.standing = standing(mob);
    sub.is_free = may_run && sub.standing && free_to_act(mob, &threw);
    sub.now_ms = game_ms;
    sub.frame = frame_now();
    sub.room = s != NULL;
    a = wl3_cq_admit(&f->q, view, &sub);
    p.tracking = f;
    p.id = a.id;
    switch (a.kind) {
    case WL3_CQ_PASS:
        p.tracking = NULL;
        return p;
    case WL3_CQ_REFUSE:
        p.run_now = false;
        if (admit_line(&refuse_rate, "refusal"))
            wl3_log("combat_queue: zone %u: %s %s of net=%u (faction %d, count %u) refused: %s", zone_id, guest ? "guest" : "host",
                    wl3_cq_class_name(klass), character, sub.faction, issue, wl3_cq_reason_name(a.reason));
        p.refusal = a.reason;
        return p;
    case WL3_CQ_RUN:
    case WL3_CQ_QUEUE:
        break;
    }
    memset(s, 0, sizeof(*s));
    s->used = true;
    s->zone = (uintptr_t)zone;
    s->id = a.id;
    s->first_add = -1;
    s->free_threw = threw;
    s->mob = wl3_gc_handle((Il2CppObject *)mob, 0);
    if (g) {
        s->from = FROM_GUEST;
        s->command = g->command;
        s->sender_faction = g->sender;
        s->args = *g->args;
        s->input = wl3_gc_handle((Il2CppObject *)g->input, 0);
        s->connection = wl3_gc_handle((Il2CppObject *)g->connection, 0);
    }
    p.run_now = a.kind == WL3_CQ_RUN;
    /* The host's own clicks aren't re-checked at once: its UI asks the same tests of the same copy, the authority, in the
     * same frame (InputManager.AttackCurrentTarget asks Mob.CanAttackWithReason before LocalPlayerPartyInput.CallCmdAttack). */
    if (g && p.run_now && (reason = recheck(s)) != 0) return refused_on_arrival(f, a.id, reason);
    *made = s;
    if (a.kind == WL3_CQ_QUEUE) ++f->queued;
    if (admit_line(&queue_rate, "queue")) {
        char note[48] = "";
        if (g && p.run_now) ap_note(note, sizeof(note), s);
        wl3_log("combat_queue: zone %u: %s %s of net=%u (faction %d, count %u) %s%s%s", zone_id, guest ? "guest" : "host",
                wl3_cq_class_name(klass),
                character, sub.faction, issue, p.run_now ? "runs now" : "queued",
                threw ? " (busy: CanCommandPC threw)" : !p.run_now && may_run && !sub.is_free ? " (busy)" : "", note);
    }
    return p;
}

/* ---- guests' commands on the host (InvokeCmdCmd* entries) ---- */
static bool reader_bytes(void *reader, const unsigned char **data, size_t *length) {
    void *buffer = reader ? F(void *, reader, READER_BUFFER) : NULL, *array = buffer ? F(void *, buffer, NETBUF_BYTES) : NULL;
    size_t pos, size;
    if (!array) return false;
    pos = F(uint32_t, buffer, NETBUF_POS);
    size = F(size_t, array, 0x18);
    if (pos > size || size - pos > WL3_NETMSG_MAX_PAYLOAD) return false;
    *data = (const unsigned char *)array + 0x20 + pos;
    *length = size - pos;
    return true;
}
static int guest_slot(int faction) { return faction == WL3_FACTION_GUEST_A ? 0 : faction == WL3_FACTION_GUEST_B ? 1 : -1; }
uint32_t wl3_combat_queue_count_of(uint32_t character, int faction) {
    int slot;
    if (!wl3_feature_active(&combat_queue) || !character) return 0;
    if (!is_host()) return wl3_cq_count_peek(&sent_counts, character);
    slot = guest_slot(faction);
    return slot < 0 ? 0 : wl3_cq_count_peek(&guest_counts[slot], character);
}
typedef struct {
    void *obj, *conn, *zone, *mob;
    const wl3_phase *view;
    uint32_t zone_id, character;
    int sender;
    const unsigned char *data;
    size_t length;
} arrival;
static plan change_entry(int entry, const arrival *in) {
    const wl3_cq_schema *schema = wl3_cq_schema_of(entry);
    fight *f = fight_find((uintptr_t)in->zone);
    side *s = side_free();
    wl3_cq_change_submit sub;
    wl3_cq_change_admission a;
    plan p = {true, NULL, 0, 0};
    advance_clock();
    memset(&sub, 0, sizeof(sub));
    sub.kind = schema->change;
    sub.faction = faction_of(in->mob);
    sub.character = in->character;
    sub.now_ms = game_ms;
    sub.room = s != NULL;
    a = wl3_cq_change_admit(f ? &f->q : NULL, in->view, &sub);
    switch (a.kind) {
    case WL3_CQ_CHANGE_ADMIT_PASS:
        if (schema->change == WL3_CQ_CHANGE_TAKEN && f && wl3_cq_has_command(&f->q, in->character) && admit_line(&queue_rate, "queue"))
            wl3_log("combat_queue: zone %u: guest %s of net=%u passes beside its command: its item has already left the inventory, so a refusal "
                    "would lose it",
                    in->zone_id, schema->name, in->character);
        return p;
    case WL3_CQ_CHANGE_ADMIT_HOLD:
        memset(s, 0, sizeof(*s));
        s->used = true;
        s->from = FROM_CHANGE;
        s->zone = (uintptr_t)in->zone;
        s->id = a.id;
        s->command = entry;
        s->sender_faction = in->sender;
        s->first_add = -1;
        s->mob = wl3_gc_handle((Il2CppObject *)in->mob, 0);
        s->input = wl3_gc_handle((Il2CppObject *)in->obj, 0);
        s->connection = wl3_gc_handle((Il2CppObject *)in->conn, 0);
        memcpy(s->bytes, in->data, in->length);
        s->length = in->length;
        p.run_now = false;
        if (admit_line(&queue_rate, "queue"))
            wl3_log("combat_queue: zone %u: guest %s of net=%u (faction %d) waits for its command to finish", in->zone_id, schema->name, in->character,
                    sub.faction);
        return p;
    case WL3_CQ_CHANGE_ADMIT_REFUSE:
        p.run_now = false;
        send_refusal(in->conn, in->zone_id, in->view->id, in->character, schema->change == WL3_CQ_CHANGE_MOVE, a.reason, in->mob);
        if (admit_line(&refuse_rate, "refusal"))
            wl3_log("combat_queue: zone %u: guest %s of net=%u (faction %d) refused: %s", in->zone_id, schema->name, in->character, sub.faction,
                    wl3_cq_reason_name(a.reason));
        return p;
    }
    return p;
}
static plan guest_entry(int entry, void *obj, void *reader) {
    const wl3_cq_schema *schema = wl3_cq_schema_of(entry);
    const unsigned char *data = NULL;
    size_t length = 0;
    wl3_cq_args args;
    void *mob, *zone, *conn = NULL;
    const wl3_phase *view;
    uint32_t zone_id = 0, character = 0, issue = 0;
    int sender, slot;
    plan pass = {true, NULL, 0, 0};
    if (replaying || !wl3_feature_active(&combat_queue) || !is_host() || !obj) return pass;
    if (!reader_bytes(reader, &data, &length) || !wl3_cq_decode_character(entry, data, length, &character)) {
        if (admit_line(&wire_rate, "message"))
            wl3_log("combat_queue: a guest's %s command names no character (%zu bytes); it runs as in the base game", schema->name, length);
        return pass;
    }
    if (!wl3_ui_invoke_checked(connection_m, obj, NULL, &conn) || !conn || (slot = guest_slot(sender = wl3_netmsg_sender_faction(conn))) < 0)
        return pass;
    /* Counted at arrival, before the full decode and in every mode, as the guest counts its sends, so the counts agree
     * whatever each side knew of the phase. */
    if (wl3_cq_entry_held(entry)) issue = wl3_cq_count(&guest_counts[slot], (uintptr_t)obj, character);
    if (!wl3_cq_decode_args(entry, data, length, &args)) {
        if (admit_line(&wire_rate, "message"))
            wl3_log("combat_queue: a guest's %s command didn't decode (%zu bytes); it runs as in the base game", schema->name, length);
        return pass;
    }
    mob = mob_of(object_for(character));
    if (!mob || !(zone = zone_of(mob)) || !(view = wl3_combat_phase_view(zone, &zone_id))) return pass;
    if (!wl3_cq_entry_held(entry)) {
        const arrival in = {obj, conn, zone, mob, view, zone_id, character, sender, data, length};
        return change_entry(entry, &in);
    }
    {
        side *s = NULL;
        const guest_from from = {entry, sender, &args, obj, conn};
        plan p = admit_command(mob, zone, view, zone_id, schema->klass, issue, &from, &s);
        int index;
        if (!p.tracking) return p;
        if (!s) {
            wl3_cq_record r;
            memset(&r, 0, sizeof(r));
            r.character = character;
            r.issue = issue;
            r.klass = schema->klass;
            send_to(conn, p.tracking, WL3_CQ_V_DROPPED, &r, p.refusal, mob);
            return p;
        }
        if (p.run_now) return p;
        memcpy(s->bytes, data, length);
        s->length = length;
        if ((index = wl3_cq_find_id(&p.tracking->q, p.id)) >= 0) send_verdict(p.tracking, s, WL3_CQ_V_QUEUED, &p.tracking->q.rec[index], 0);
        return p;
    }
}
/* After a guest's command ran at once: its issuer hears it started (on channel 0, after the handler's RPCs). */
static void guest_ran(const plan *p) {
    int index;
    if (!p->tracking || (index = wl3_cq_find_id(&p->tracking->q, p->id)) < 0) return;
    send_verdict(p->tracking, side_find(p->tracking->zone, p->id), WL3_CQ_V_STARTED, &p->tracking->q.rec[index], 0);
}
static wl3_cq_interact_receipt_observer interact_received;
int wl3_combat_queue_set_interact_receipt_observer(wl3_cq_interact_receipt_observer observer) {
    if (observer && interact_received && interact_received != observer) return 0;
    interact_received = observer;
    return 1;
}
static void tell_interact_received(void *obj, void *reader, bool runs_now) {
    const unsigned char *data = NULL;
    size_t length = 0;
    wl3_cq_args args;
    void *conn = NULL, *mob = NULL, *with = NULL;
    int sender;
    if (!interact_received || replaying || !wl3_feature_active(&combat_queue) || !is_host() || !obj) return;
    if (!wl3_ui_invoke_checked(connection_m, obj, NULL, &conn) || !conn || (sender = wl3_netmsg_sender_faction(conn)) == WL3_FACTION_HOST)
        return;
    if (reader_bytes(reader, &data, &length) && wl3_cq_decode_args(WL3_CQ_E_INTERACT, data, length, &args)) {
        mob = object_for(args.character);
        with = object_for(args.target);
    }
    interact_received(mob, with, sender, runs_now);
}
static void (*inv_interact_original)(void *, void *, const MethodInfo *);
static void inv_interact_detour(void *obj, void *reader, const MethodInfo *m) {
    plan p = guest_entry(WL3_CQ_E_INTERACT, obj, reader);
    tell_interact_received(obj, reader, p.run_now);
    if (!p.run_now) return;
    inv_interact_original(obj, reader, m);
    guest_ran(&p);
}
#define INVOKE(id, name)                                                                                                   \
    static void (*name##_original)(void *, void *, const MethodInfo *);                                                \
    static void name##_detour(void *obj, void *reader, const MethodInfo *m) {                                          \
        plan p = guest_entry(id, obj, reader);                                                                          \
        if (!p.run_now) return;                                                                                         \
        name##_original(obj, reader, m);                                                                                \
        guest_ran(&p);                                                                                                  \
    }
INVOKE(WL3_CQ_E_ATTACK, inv_attack)
INVOKE(WL3_CQ_E_ABILITY_ATTACK, inv_ability_attack)
INVOKE(WL3_CQ_E_ABILITY_ATTACK_ITEM, inv_ability_attack_item)
INVOKE(WL3_CQ_E_AREA_ATTACK, inv_area_attack)
INVOKE(WL3_CQ_E_ABILITY_AREA, inv_ability_area)
INVOKE(WL3_CQ_E_ABILITY_AREA_THROW, inv_ability_area_throw)
INVOKE(WL3_CQ_E_ATTACK_MELEE, inv_attack_melee)
INVOKE(WL3_CQ_E_ABILITY_MELEE, inv_ability_melee)
INVOKE(WL3_CQ_E_RELOAD, inv_reload)
INVOKE(WL3_CQ_E_CROUCH, inv_crouch)
INVOKE(WL3_CQ_E_UNCROUCH, inv_uncrouch)
INVOKE(WL3_CQ_E_AMBUSH, inv_ambush)
INVOKE(WL3_CQ_E_CONVERSATION, inv_conversation)
INVOKE(WL3_CQ_E_PATH, inv_path)
INVOKE(WL3_CQ_E_PATH_CAR, inv_path_car)
INVOKE(WL3_CQ_E_SWAP_WEAPONS, inv_swap_weapons)
INVOKE(WL3_CQ_E_SWAP_USABLE, inv_swap_usable)
INVOKE(WL3_CQ_E_EQUIP, inv_equip)
INVOKE(WL3_CQ_E_EQUIP_ITEMS, inv_equip_items)
INVOKE(WL3_CQ_E_EQUIP_EXCLUSIVE, inv_equip_exclusive)
INVOKE(WL3_CQ_E_UNEQUIP, inv_unequip)
INVOKE(WL3_CQ_E_UNEQUIP_SLOTS, inv_unequip_slots)
INVOKE(WL3_CQ_E_MOD_EQUIPPED, inv_mod_equipped)

/* ---- clicks (CallCmd* entries): the host's queue, a guest's counts ---- */
static void cue_forget(uint32_t character, uint32_t count);
static void guest_sent(int command, const wl3_cq_row *row, void *self, void *mob) {
    void *zone = zone_of(mob);
    uint32_t character = net_id_of(mob), count;
    if (!character) return;
    count = wl3_cq_count(&sent_counts, (uintptr_t)self, character);
    for (unsigned i = 0; i < WL3_CQ_BLOCKS; ++i)
        if (blocks.b[i].n && !wl3_combat_phase_view((void *)blocks.b[i].fight, NULL)) {
            uint32_t ended = blocks.b[i].character;
            wl3_debug("combat_queue: net=%u's open commands are cleared: its fight's phase ended here", ended);
            wl3_cq_block_clear(&blocks, ended);
        }
    if (!row || row->klass != WL3_CQ_ROW_HOST_UI || !zone || !wl3_combat_phase_view(zone, NULL)) return;
    wl3_cq_block_add(&blocks, character, (uintptr_t)zone, count, GetTickCount64());
    cue_forget(character, count);
    wl3_log("combat_queue: %s for net=%u sent as count %u; %u open", wl3_cq_hooked_calls[command].name, character, count,
            wl3_cq_block_open(&blocks, character));
}
static const wl3_cq_row *row_for(int command, void *ret) {
    const wl3_cq_row *row = wl3_cq_row_returning(wl3_cq_hooked_calls[command].name, (uint32_t)wl3_rva_of(ret));
    if (!row && !replaying && admit_line(&caller_rate, "unclassified caller"))
        wl3_log("combat_queue: %s called from unclassified RVA 0x%lX; it passes", wl3_cq_hooked_calls[command].name, wl3_rva_of(ret));
    return row;
}
static const wl3_cq_row *row_at_jump(int command, uint32_t site) {
    const wl3_cq_row *row = wl3_cq_row_jumping(site);
    if (!row && admit_line(&caller_rate, "unclassified caller"))
        wl3_log("combat_queue: the tail jump at RVA 0x%X into %s has no row; it passes", site, wl3_cq_hooked_calls[command].name);
    return row;
}
static bool click_runs_now(int command, const wl3_cq_row *row, void *self, const void *const *v) {
    const wl3_cq_schema *schema = wl3_cq_schema_of(command);
    void *mob, *zone;
    const wl3_phase *view;
    uint32_t zone_id = 0;
    side *s = NULL;
    plan p;
    if (replaying || !wl3_feature_active(&combat_queue) || !self) return true;
    if (!is_host()) {
        if ((mob = mob_of(*(void *const *)v[schema->character])) != NULL) guest_sent(command, row, self, mob);
        return true;
    }
    if (!row || row->klass != WL3_CQ_ROW_HOST_UI || !(mob = mob_of(*(void *const *)v[schema->character])) || !(zone = zone_of(mob)) ||
        !(view = wl3_combat_phase_view(zone, &zone_id)))
        return true;
    p = admit_command(mob, zone, view, zone_id, schema->klass, 0, NULL, &s);
    if (!p.tracking) return p.run_now;
    if (!s) {
        cancelled(mob, p.refusal);
        return false;
    }
    s->from = FROM_HOST;
    s->command = command;
    s->input = wl3_gc_handle((Il2CppObject *)self, 0);
    if (p.run_now) return true;
    for (unsigned i = 0; i < schema->count; ++i) switch (param_of(schema->field[i])) {
        case P_OBJ:
        case P_OBJS: {
            void *o = *(void *const *)v[i];
            s->object[i] = o ? wl3_gc_handle((Il2CppObject *)o, 0) : 0;
            break;
        }
        case P_BOOL: s->value[i][0] = *(const unsigned char *)v[i]; break;
        case P_I32:
        case P_F32: memcpy(s->value[i], v[i], 4); break;
        case P_V3: memcpy(s->value[i], v[i], sizeof(v3)); break;
        case P_U64: memcpy(s->value[i], v[i], 8); break;
        }
    return false;
}
static void (*cmd_attack_original)(void *, void *, void *, bool, bool, bool, bool, bool, int32_t, bool, bool, uint64_t, const MethodInfo *);
static void cmd_attack_detour(void *self, void *mob, void *target, bool a, bool b, bool c, bool d, bool e, int32_t f, bool g, bool h, uint64_t i,
                              const MethodInfo *m) {
    const void *const v[] = {&mob, &target, &a, &b, &c, &d, &e, &f, &g, &h, &i};
    if (click_runs_now(WL3_CQ_E_ATTACK, row_for(WL3_CQ_E_ATTACK, _ReturnAddress()), self, v)) cmd_attack_original(self, mob, target, a, b, c, d, e, f, g, h, i, m);
}
static void (*cmd_area_attack_original)(void *, void *, const v3 *, const v3 *, void *, bool, bool, bool, bool, int32_t, bool, bool, uint64_t,
                                        const MethodInfo *);
static void cmd_area_attack_detour(void *self, void *mob, const v3 *impact, const v3 *aim, void *targets_go, bool a, bool b, bool c, bool d,
                                   int32_t e, bool f, bool g, uint64_t h, const MethodInfo *m) {
    const void *const v[] = {&mob, impact, aim, &targets_go, &a, &b, &c, &d, &e, &f, &g, &h};
    if (click_runs_now(WL3_CQ_E_AREA_ATTACK, row_for(WL3_CQ_E_AREA_ATTACK, _ReturnAddress()), self, v))
        cmd_area_attack_original(self, mob, impact, aim, targets_go, a, b, c, d, e, f, g, h, m);
}
static void (*cmd_attack_melee_original)(void *, void *, void *, bool, bool, bool, bool, int32_t, bool, bool, uint64_t, const MethodInfo *);
static void cmd_attack_melee_detour(void *self, void *mob, void *target, bool a, bool b, bool c, bool d, int32_t e, bool f, bool g, uint64_t h,
                                    const MethodInfo *m) {
    const void *const v[] = {&mob, &target, &a, &b, &c, &d, &e, &f, &g, &h};
    if (click_runs_now(WL3_CQ_E_ATTACK_MELEE, row_for(WL3_CQ_E_ATTACK_MELEE, _ReturnAddress()), self, v))
        cmd_attack_melee_original(self, mob, target, a, b, c, d, e, f, g, h, m);
}
static void (*cmd_ability_attack_original)(void *, int32_t, void *, void *, bool, const MethodInfo *);
static void cmd_ability_attack_detour(void *self, int32_t hash, void *mob, void *target, bool ambush, const MethodInfo *m) {
    const void *const v[] = {&hash, &mob, &target, &ambush};
    if (click_runs_now(WL3_CQ_E_ABILITY_ATTACK, row_for(WL3_CQ_E_ABILITY_ATTACK, _ReturnAddress()), self, v))
        cmd_ability_attack_original(self, hash, mob, target, ambush, m);
}
static void (*cmd_ability_attack_item_original)(void *, int32_t, void *, void *, bool, int32_t, const MethodInfo *);
static void cmd_ability_attack_item_detour(void *self, int32_t hash, void *mob, void *target, bool ambush, int32_t item, const MethodInfo *m) {
    const void *const v[] = {&hash, &mob, &target, &ambush, &item};
    if (click_runs_now(WL3_CQ_E_ABILITY_ATTACK_ITEM, row_for(WL3_CQ_E_ABILITY_ATTACK_ITEM, _ReturnAddress()), self, v))
        cmd_ability_attack_item_original(self, hash, mob, target, ambush, item, m);
}
static void (*cmd_ability_area_original)(void *, int32_t, void *, const v3 *, const v3 *, void *, const MethodInfo *);
static void cmd_ability_area_detour(void *self, int32_t hash, void *mob, const v3 *impact, const v3 *aim, void *targets_go, const MethodInfo *m) {
    const void *const v[] = {&hash, &mob, impact, aim, &targets_go};
    if (click_runs_now(WL3_CQ_E_ABILITY_AREA, row_for(WL3_CQ_E_ABILITY_AREA, _ReturnAddress()), self, v))
        cmd_ability_area_original(self, hash, mob, impact, aim, targets_go, m);
}
static void (*cmd_ability_area_throw_original)(void *, int32_t, void *, const v3 *, const v3 *, float, void *, const MethodInfo *);
static void cmd_ability_area_throw_detour(void *self, int32_t hash, void *mob, const v3 *impact, const v3 *aim, float angle, void *targets_go,
                                          const MethodInfo *m) {
    const void *const v[] = {&hash, &mob, impact, aim, &angle, &targets_go};
    if (click_runs_now(WL3_CQ_E_ABILITY_AREA_THROW, row_for(WL3_CQ_E_ABILITY_AREA_THROW, _ReturnAddress()), self, v))
        cmd_ability_area_throw_original(self, hash, mob, impact, aim, angle, targets_go, m);
}
static void (*cmd_ability_melee_original)(void *, int32_t, void *, void *, const MethodInfo *);
static void cmd_ability_melee_detour(void *self, int32_t hash, void *mob, void *target, const MethodInfo *m) {
    const void *const v[] = {&hash, &mob, &target};
    if (click_runs_now(WL3_CQ_E_ABILITY_MELEE, row_for(WL3_CQ_E_ABILITY_MELEE, _ReturnAddress()), self, v)) cmd_ability_melee_original(self, hash, mob, target, m);
}
static wl3_cq_interact_observer interact_seen;
int wl3_combat_queue_set_interact_observer(wl3_cq_interact_observer observer) {
    if (observer && interact_seen && interact_seen != observer) return 0;
    interact_seen = observer;
    return 1;
}
static void (*cmd_interact_original)(void *, void *, void *, int32_t, const v3 *, uint64_t, const MethodInfo *);
static void cmd_interact_detour(void *self, void *mob, void *with, int32_t type, const v3 *at, uint64_t done, const MethodInfo *m) {
    const void *const v[] = {&mob, &with, &type, at, &done};
    bool run = click_runs_now(WL3_CQ_E_INTERACT, row_for(WL3_CQ_E_INTERACT, _ReturnAddress()), self, v);
    if (interact_seen && wl3_feature_active(&combat_queue)) interact_seen(mob, with, type, run);
    if (run) cmd_interact_original(self, mob, with, type, at, done, m);
}
static void (*cmd_conversation_original)(void *, void *, void *, const MethodInfo *);
static void cmd_conversation_detour(void *self, void *mob, void *with, const MethodInfo *m) {
    const void *const v[] = {&mob, &with};
    if (click_runs_now(WL3_CQ_E_CONVERSATION, row_for(WL3_CQ_E_CONVERSATION, _ReturnAddress()), self, v)) cmd_conversation_original(self, mob, with, m);
}
/* The one-character commands, each with its tail-jump sites: a jump leaves its caller's caller as the return address,
 * so each jump site has its own hook, which names its row. */
#define MOB_COMMAND(name, command)                                                                                        \
    enum { name##_command = command };                                                                                  \
    static void (*name##_original)(void *, void *, const MethodInfo *);                                                \
    static void name##_run(const wl3_cq_row *row, void *self, void *mob, const MethodInfo *m) {                        \
        const void *const v[] = {&mob};                                                                                 \
        if (click_runs_now(command, row, self, v)) name##_original(self, mob, m);                                       \
    }                                                                                                                   \
    static void name##_detour(void *self, void *mob, const MethodInfo *m) { name##_run(row_for(command, _ReturnAddress()), self, mob, m); }
MOB_COMMAND(cmd_reload, WL3_CQ_E_RELOAD)
MOB_COMMAND(cmd_crouch, WL3_CQ_E_CROUCH)
MOB_COMMAND(cmd_uncrouch, WL3_CQ_E_UNCROUCH)
MOB_COMMAND(cmd_ambush, WL3_CQ_E_AMBUSH)
#define JUMP_SITE(name, rva_value, command)                                                                               \
    enum { name##_site = rva_value };                                                                                   \
    static void (*name##_original)(void *, void *, const MethodInfo *);                                                \
    static void name##_detour(void *self, void *mob, const MethodInfo *m) {                                            \
        command##_run(row_at_jump(command##_command, name##_site), self, mob, m);                                       \
    }
JUMP_SITE(jmp_overwatch, 0x95ADE4, cmd_ambush)
JUMP_SITE(jmp_crouch, 0x95A810, cmd_crouch)
JUMP_SITE(jmp_uncrouch, 0x95A872, cmd_uncrouch)
JUMP_SITE(jmp_reload_end_turn, 0xB7EC4B, cmd_reload)
JUMP_SITE(jmp_reload_hud, 0xBA7F4B, cmd_reload)

/* ---- actions added: the attack observer on every peer, the attribution on the host's copy ---- */
static wl3_cq_attack_observer attack_added;
int wl3_combat_queue_set_attack_added_observer(wl3_cq_attack_observer observer) {
    if (observer && attack_added && attack_added != observer) return 0;
    attack_added = observer;
    return 1;
}
static void tell_attack_added(void *mob, void *action, bool host_credited) {
    if (!attack_added || !is_a(action, attack_class)) return;
    attack_added(mob, action, is_host() ? host_credited : wl3_cq_block_open(&blocks, net_id_of(mob)) > 0);
}
static wl3_cq_action_observer action_added;
int wl3_combat_queue_set_action_added_observer(wl3_cq_action_observer observer) {
    if (observer && action_added && action_added != observer) return 0;
    action_added = observer;
    return 1;
}
static void (*add_action_original)(void *, void *, const MethodInfo *);
static void add_action_detour(void *aib, void *action, const MethodInfo *m) {
    void *mob, *who, *zone;
    const wl3_phase *view;
    uint32_t zone_id = 0;
    fight *f;
    wl3_cq_added_kind kind;
    wl3_cq_attribution a;
    add_action_original(aib, action, m);
    if (!wl3_feature_active(&combat_queue) || !aib || !action || !(mob = F(void *, aib, AIB_MOB))) return;
    if (action_added) action_added(mob, action);
    if (!is_host()) {
        tell_attack_added(mob, action, false);
        return;
    }
    kind = added_kind(action);
    who = owner_of(aib, action, kind);
    if (!(zone = zone_of(who)) || !(view = wl3_combat_phase_view(zone, &zone_id))) {
        tell_attack_added(mob, action, false);
        return;
    }
    advance_clock();
    f = fight_find((uintptr_t)zone);
    a = wl3_cq_on_added(f ? &f->q : NULL, net_id_of(who), kind);
    tell_attack_added(mob, action, a.kind == WL3_CQ_ADD_CREDIT);
    switch (a.kind) {
    case WL3_CQ_ADD_IGNORE: return;
    case WL3_CQ_ADD_CREDIT: {
        wl3_cq_record *r = &f->q.rec[a.index];
        side *s = side_find(f->zone, r->id);
        if (!s) return;
        wl3_cq_added(r);
        if (s->first_add < 0) s->first_add = frame_now() - r->started_frame;
        if (s->actions < SIDE_ACTIONS) {
            s->aib[s->actions] = wl3_gc_handle((Il2CppObject *)aib, 0);
            s->action[s->actions] = wl3_gc_handle((Il2CppObject *)action, 0);
            ++s->actions;
        } else if (admit_line(&queue_rate, "queue"))
            wl3_log("combat_queue: zone %u: net=%u's %s added more than %u actions; the later ones aren't tracked", zone_id, r->character,
                    wl3_cq_class_name(r->klass), SIDE_ACTIONS);
        wl3_debug("combat_queue: zone %u: %s added to net=%u (inCombat %d) for net=%u's running %s (%d frames after its start)", zone_id,
                  type_name(action), net_id_of(mob), F(bool, mob, MOB_IN_COMBAT) ? 1 : 0, r->character, wl3_cq_class_name(r->klass),
                  frame_now() - r->started_frame);
        return;
    }
    case WL3_CQ_ADD_HOLD: break;
    }
    if (!f && !(f = fight_for(zone, view, zone_id))) {
        if (admit_line(&hold_rate, "hold"))
            wl3_log("combat_queue: zone %u: no room to track another fight, so %s on net=%u doesn't hold", zone_id, type_name(action), net_id_of(mob));
        return;
    }
    if (!hold_add(f, aib, action, net_id_of(mob), net_id_of(who), faction_of(who), false, a.bound_ms)) {
        if (admit_line(&hold_rate, "hold")) wl3_log("combat_queue: zone %u: no room to hold for %s on net=%u", zone_id, type_name(action), net_id_of(mob));
        return;
    }
    if (admit_line(&hold_rate, "hold"))
        wl3_log("combat_queue: zone %u: %s on net=%u (faction %d, inCombat %d) holds the queue until it ends", zone_id, type_name(action),
                net_id_of(mob), faction_of(mob), F(bool, mob, MOB_IN_COMBAT) ? 1 : 0);
}

/* ---- the issuing peer: busy characters and the waiting cue ---- */
static bool busy_here(void *mob) {
    void *zone;
    uint32_t character;
    if (!mob || !wl3_feature_active(&combat_queue) || faction_of(mob) != wl3_local_faction() || !(zone = zone_of(mob)) ||
        !wl3_combat_phase_view(zone, NULL) || !(character = net_id_of(mob)))
        return false;
    if (is_host()) {
        const fight *f = fight_find((uintptr_t)zone);
        return f && (wl3_cq_waiting(&f->q, character) || wl3_cq_ending(&f->q, wl3_local_faction()));
    }
    for (unsigned i = 0; i < WL3_CQ_BLOCKS; ++i)
        if (blocks.b[i].n && blocks.b[i].character == character)
            return (void *)blocks.b[i].fight == zone && wl3_cq_blocked(&blocks, character, GetTickCount64());
    return false;
}
static bool gated(int gate, void *mob) {
    bool busy = busy_here(mob);
    uint32_t character = busy ? net_id_of(mob) : 0;
    if (character && character != gate_noted[gate]) {
        gate_noted[gate] = character;
        wl3_debug("combat_queue: net=%u is busy (a command of its, or on the host its member's End Turn, waits); %s says no for it", character,
                  wl3_cq_gates[gate].method);
    }
    return busy;
}
static bool count_open(uint32_t character, uint32_t count) {
    for (unsigned i = 0; i < WL3_CQ_BLOCKS; ++i) {
        const wl3_cq_block *b = &blocks.b[i];
        if (!b->n || b->character != character) continue;
        if (!wl3_combat_phase_view((void *)b->fight, NULL)) return false;
        for (unsigned k = 0; k < b->n; ++k)
            if (b->open[k] == count) return true;
        return false;
    }
    return false;
}
static void cue_note(const wl3_cq_verdict *v) {
    cue_entry *slot = NULL;
    for (unsigned i = 0; i < WL3_CQ_BLOCKS && !slot; ++i)
        if (cues[i].character == v->character && cues[i].count == v->count) slot = &cues[i];
    for (unsigned i = 0; i < WL3_CQ_BLOCKS && !slot; ++i)
        if (!cues[i].character || !count_open(cues[i].character, cues[i].count)) slot = &cues[i];
    if (!slot) return;
    slot->character = v->character;
    slot->count = v->count;
    slot->behind = v->behind;
    slot->place = v->place;
}
static void cue_forget(uint32_t character, uint32_t count) {
    for (unsigned i = 0; i < WL3_CQ_BLOCKS; ++i)
        if (cues[i].character == character && cues[i].count == count) memset(&cues[i], 0, sizeof(cues[i]));
}
static uint32_t queued_behind(void) {
    wl3_cq_cue now[WL3_CQ_BLOCKS];
    unsigned n = 0;
    if (is_host()) {
        for (unsigned i = 0; i < WL3_PHASE_ZONES; ++i) {
            uint32_t behind;
            if (!fights[i].zone || !wl3_combat_phase_view((void *)fights[i].zone, NULL)) continue;
            if ((behind = wl3_cq_waits_behind(&fights[i].q, wl3_local_faction())) != 0) return behind;
        }
        return 0;
    }
    for (unsigned i = 0; i < WL3_CQ_BLOCKS; ++i)
        if (cues[i].character && count_open(cues[i].character, cues[i].count)) {
            now[n].character = cues[i].character;
            now[n].behind = cues[i].behind;
            now[n].place = cues[i].place;
            ++n;
        }
    return wl3_cq_cue_behind(now, n);
}
/* behind can be a hold's owner (a turret, an NPC), so the name is Mob's. */
static const char *queued_text(void) {
    uint32_t behind = wl3_feature_active(&combat_queue) ? queued_behind() : 0;
    void *mob = behind ? mob_of(object_for(behind)) : NULL, *name = mob ? wl3_ui_call(mob, "get_DisplayName", 0, NULL) : NULL;
    char who[96];
    if (!name) return NULL;
    wl3_ui_utf8(name, who, sizeof(who));
    if (!who[0]) return NULL;
    snprintf(label_text, sizeof(label_text), "Queued behind %s's action...", who);
    return label_text;
}
static void refresh_label(void) {
    uint32_t behind = wl3_feature_active(&combat_queue) ? queued_behind() : 0;
    if (behind == label_behind) return;
    label_behind = behind;
    wl3_debug("combat_queue: the local player's first queued command waits behind net=%u", behind);
    wl3_combat_waiting_label_update();
}

/* ---- the tick (host, from combat_phase's turn loop) ---- */
static bool invoke_with(const MethodInfo *method, void *object, void **args) {
    int ok;
    ++replaying;
    ok = wl3_ui_invoke_checked(method, object, args, NULL);
    --replaying;
    return ok != 0;
}
static int attack_reason(void *mob, void *target, v3 *aim, bool melee) {
    v3 eval;
    bool yes = true, no = false;
    void *args[9], *result = NULL, *v;
    int reason;
    if (!position(mob, &eval)) return 0;
    args[0] = target;
    args[1] = aim;
    args[2] = &eval;
    args[3] = &yes;
    args[4] = &no;
    args[5] = &yes;
    args[6] = &no;
    args[7] = &no;
    args[8] = NULL;
    if (!wl3_ui_invoke_checked(can_attack_m, mob, args, &result) || !(v = wl3_ui_unbox(result))) return 0;
    reason = *(int *)v;
    if (reason && melee) {
        void *margs[2], *moves = NULL;
        margs[0] = target;
        margs[1] = &no;
        if (wl3_ui_invoke_checked(can_move_attack_m, mob, margs, &moves) && (v = wl3_ui_unbox(moves)) && *(bool *)v) reason = 0;
    }
    return reason >= 1 && reason <= WL3_CQ_GAME_REASONS ? reason : 0;
}
/* The ability as each copy's RPC finds it (Mob.GetAbility by its hash, or by hash and inventory slot for an item's), and
 * the test the action bar asks (AbilityInstance.CanActivate: the AP, the cooldown, the item, a precision strike's
 * meter). A call that throws passes, but once CanActivate has said no, a reason that can't be read is "could not
 * start". */
static int ability_reason(void *mob, int32_t hash, bool from_inventory, int32_t slot) {
    void *args[3], *ability = NULL, *answer = NULL, *v;
    bool yes = true;
    int reason;
    args[0] = &hash;
    args[1] = &yes;
    args[2] = &slot;
    if (!wl3_ui_invoke_checked(from_inventory ? item_ability_m : ability_m, mob, args, &ability)) return 0;
    if (!ability) return from_inventory ? wl3_cq_use_reason(USE_NO_ITEM) : WL3_CQ_R_REPLAY;
    if (!wl3_ui_invoke_checked(can_activate_m, ability, NULL, &answer) || !(v = wl3_ui_unbox(answer)) || *(bool *)v) return 0;
    if (!wl3_ui_invoke_checked(use_reason_m, ability, NULL, &answer) || !(v = wl3_ui_unbox(answer)) || !(reason = wl3_cq_use_reason(*(int *)v)))
        return WL3_CQ_R_REPLAY;
    return reason;
}
/* InputManager.Interact's test before it sends the command: Mob.CanMoveAndInteract for the Interactable, or for the Npc
 * of a conversation. */
static int interact_reason(void *mob, void *target_go, bool talk) {
    void *with = wl3_ui_component(target_go, "", talk ? "Npc" : "Interactable"), *args[3], *answer = NULL, *v;
    bool out_of_range = false;
    v3 where = {0, 0, 0};
    if (!with) return 0;
    args[0] = with;
    args[1] = &out_of_range;
    args[2] = &where;
    if (!wl3_ui_invoke_checked(talk ? can_talk_m : can_interact_m, mob, args, &answer) || !(v = wl3_ui_unbox(answer)) || *(bool *)v) return 0;
    return talk || out_of_range ? WL3_CQ_R_OUT_OF_REACH : WL3_CQ_R_CANT_INTERACT;
}
/* What the host's copy will charge, or -1: for a weapon attack AIBehaviour_Base.CommandAbilityAttack's cost,
 * Mob.GetActionPointsToAttack(true, true, null) (virtual: Pc's answers 0 for a free attack), which
 * AIAction_Attack.IsComplete charges; for a reload Mob.GetActionPointsToReload, which AIAction_Reload.IsComplete
 * charges; for a crouch the CROUCH_AP AIAction_Crouch.IsComplete charges in combat (an uncrouch lists AIAction_Stand,
 * which charges nothing); for an Ambush Mob.GetActionPointsToAmbush (virtual), which Mob.CanAmbush asks of the AP before
 * AIAction_Ambush.Activate takes it all. An ability's AP is AbilityInstance.CanActivate's to judge, as an end-of-turn
 * ability takes only what is left (AIBehaviour_Base.SetActionPoints). */
static int ap_cost(void *mob, int command) {
    const wl3_cq_schema *schema = wl3_cq_schema_of(command);
    bool yes = true;
    void *args[3], *answer = NULL, *v;
    const MethodInfo *m = NULL;
    if (!mob || !schema) return -1;
    if (command == WL3_CQ_E_CROUCH) return CROUCH_AP;
    if (command == WL3_CQ_E_UNCROUCH) return 0;
    if (schema->klass == WL3_CQ_RELOAD) m = reload_ap_m;
    else if (schema->klass == WL3_CQ_AMBUSH) m = virtual_of ? virtual_of((Il2CppObject *)mob, ambush_ap_m) : NULL;
    else if (schema->weapon) m = virtual_of ? virtual_of((Il2CppObject *)mob, attack_ap_m) : NULL;
    if (!m) return -1;
    args[0] = &yes;
    args[1] = &yes;
    args[2] = NULL;
    if (!wl3_ui_invoke_checked(m, mob, schema->weapon ? args : NULL, &answer) || !(v = wl3_ui_unbox(answer))) return -1;
    return *(int *)v;
}
static int recheck(side *s) {
    const wl3_cq_schema *schema;
    void *mob = live(s->mob), *target_go = NULL, *target;
    int32_t hash = 0, slot = 0;
    v3 aim = {0, 0, 0};
    int reason;
    s->judged = false;
    if (!mob) return WL3_CQ_R_GONE;
    if (s->from == FROM_CHANGE) return 0;
    schema = wl3_cq_schema_of(s->command);
    if (s->from == FROM_GUEST) {
        void *conn = wl3_gc_target(s->connection);
        if (!live(s->input) || !conn || wl3_netmsg_sender_faction(conn) != s->sender_faction) return WL3_CQ_R_LEFT;
        if (s->args.target && !(target_go = object_for(s->args.target))) return WL3_CQ_R_GONE;
        hash = (int32_t)s->args.ability;
        slot = (int32_t)s->args.slot;
        memcpy(&aim, s->args.aim, sizeof(aim));
    } else {
        if (!live(s->input)) return WL3_CQ_R_GONE;
        for (unsigned i = 0; i < schema->count; ++i)
            if (param_of(schema->field[i]) == P_OBJ && s->object[i] && !live(s->object[i])) return WL3_CQ_R_GONE;
        if (schema->target >= 0) target_go = wl3_gc_target(s->object[schema->target]);
        if (schema->ability >= 0) memcpy(&hash, s->value[schema->ability], sizeof(hash));
        if (schema->slot >= 0) memcpy(&slot, s->value[schema->slot], sizeof(slot));
        if (schema->aim >= 0) memcpy(&aim, s->value[schema->aim], sizeof(aim));
    }
    s->judged = true;
    s->judged_ap = F(int, mob, MOB_AP);
    s->judged_cost = ap_cost(mob, s->command);
    if ((reason = wl3_cq_ap_reason(s->judged_cost, s->judged_ap)) != 0) return reason;
    /* An ability gets no range or sight check of its target or area: the owners ruled it, as Mob.CanAttackWithReason
     * with an ability reads the host's own aiming cursor for targeting mode 4, so it would judge a guest's ability by
     * the host's aim. */
    if (schema->ability >= 0 && (reason = ability_reason(mob, hash, schema->slot >= 0, slot)) != 0) return reason;
    if (schema->klass == WL3_CQ_RELOAD) return 0;
    if ((schema->klass == WL3_CQ_INTERACT || schema->klass == WL3_CQ_CONVERSATION) && target_go)
        return interact_reason(mob, target_go, schema->klass == WL3_CQ_CONVERSATION);
    if (!schema->weapon) return 0;
    if (schema->aim >= 0) return attack_reason(mob, NULL, &aim, false);
    if (!target_go) return 0;
    if (!(target = targetable_of(target_go)) || (is_a(target, mob_class) && !standing(target))) return WL3_CQ_R_GONE;
    if (!position(target, &aim)) return 0;
    return attack_reason(mob, target, &aim, schema->melee);
}
static bool replay_bytes(side *s, void *input) {
    Il2CppArray *bytes = wl3_array_new(byte_class, s->length);
    void *reader, *args[2];
    uint32_t root;
    bool ok;
    typedef void (*ctor_fn)(void *, void *, const MethodInfo *);
    if (!bytes || !invoke_m[s->command]) return false;
    memcpy((unsigned char *)bytes + 0x20, s->bytes, s->length);
    if (!(root = wl3_gc_handle((Il2CppObject *)bytes, 0))) return false;
    reader = wl3_object_new(reader_class);
    if (!reader) {
        wl3_gc_free(root);
        return false;
    }
    ((ctor_fn)wl3_method_pointer(reader_ctor_m))(reader, wl3_gc_target(root), reader_ctor_m);
    args[0] = input;
    args[1] = reader;
    ok = invoke_with(invoke_m[s->command], NULL, args);
    wl3_gc_free(root);
    return ok;
}
static bool replay(side *s) {
    switch (s->from) {
    case FROM_GUEST:
    case FROM_CHANGE: return replay_bytes(s, wl3_gc_target(s->input));
    case FROM_HOST: {
        const wl3_cq_schema *schema = wl3_cq_schema_of(s->command);
        void *args[WL3_CQ_MAX_FIELDS];
        for (unsigned i = 0; i < schema->count; ++i) {
            param_kind k = param_of(schema->field[i]);
            args[i] = k == P_OBJ || k == P_OBJS ? (s->object[i] ? wl3_gc_target(s->object[i]) : NULL) : (void *)s->value[i];
        }
        return invoke_with(callcmd_m[s->command], wl3_gc_target(s->input), args);
    }
    }
    return false;
}
static int queued_reason(void *ctx, const wl3_cq_record *r) {
    const fight *f = ctx;
    const side *s = side_find(f->zone, r->id);
    void *mob = s ? live(s->mob) : NULL;
    if (!mob || zone_of(mob) != (void *)f->zone) return WL3_CQ_R_GONE;
    if (!standing(mob)) return WL3_CQ_R_DOWN;
    if (s->from == FROM_GUEST && !wl3_player_present(s->sender_faction)) return WL3_CQ_R_LEFT;
    return 0;
}
static void observe_running(void *ctx, const wl3_cq_record *r, wl3_cq_obs *o) {
    const fight *f = ctx;
    const side *s = side_find(f->zone, r->id);
    void *mob = s ? live(s->mob) : NULL;
    o->standing = mob && standing(mob);
    o->action_state = mob ? F(int, mob, MOB_ACTION_STATE) : 0;
    o->live = s ? live_actions(s, &o->talking) : 0;
}
static bool hold_listed(void *ctx, const wl3_cq_hold *h) {
    void *aib = live(h->aib_handle), *action = wl3_gc_target(h->action_handle);
    (void)ctx;
    return aib && action && listed(aib, action);
}
static bool record_free(void *ctx, const wl3_cq_record *r) {
    const fight *f = ctx;
    side *s = side_find(f->zone, r->id);
    void *mob = s ? live(s->mob) : NULL;
    bool threw = false, is_free = mob && free_to_act(mob, &threw);
    if (threw && !s->free_threw) {
        s->free_threw = true;
        if (admit_line(&queue_rate, "queue"))
            wl3_log("combat_queue: zone %u: CanCommandPC threw for net=%u's queued %s; it counts as busy, and this command's later throws aren't logged",
                    f->net_id, r->character, wl3_cq_class_name(r->klass));
    }
    return is_free;
}
static bool member_still_acting(void *ctx, int faction, uint32_t *who) {
    const fight *f = ctx;
    int n = 0;
    void **pcs = list_items(F(void *, (void *)f->zone, ZONE_PCS), &n);
    for (int i = 0; pcs && i < n; ++i)
        if (pcs[i] && faction_of(pcs[i]) == faction && standing(pcs[i]) && F(int, pcs[i], MOB_ACTION_STATE) == WL3_CQ_ACTING_STATE) {
            *who = net_id_of(pcs[i]);
            return true;
        }
    return false;
}
static int record_recheck(void *ctx, const wl3_cq_record *r) {
    const fight *f = ctx;
    side *s = side_find(f->zone, r->id);
    return s ? recheck(s) : WL3_CQ_R_GONE;
}
static void tick(void *zone, const wl3_phase *view, uint32_t net_id) {
    static wl3_cq_effects fx;
    fight *f;
    bool retired = false;
    if (!wl3_feature_active(&combat_queue) || !is_host()) return;
    advance_clock();
    for (unsigned i = 0; i < WL3_PHASE_ZONES; ++i)
        if (fights[i].zone && fights[i].zone != (uintptr_t)zone && !wl3_combat_phase_view((void *)fights[i].zone, NULL)) {
            retire(&fights[i]);
            retired = true;
        }
    if (retired) refresh_label();
    if (!(f = fight_find((uintptr_t)zone))) return;
    if (!view) {
        retire(f);
        refresh_label();
        return;
    }
    f->net_id = net_id;
    f->phase = view->id;
    {
        const wl3_cq_facts facts = {f, queued_reason, observe_running, hold_listed, record_free, record_recheck, member_still_acting};
        do wl3_cq_tick(&f->q, view, game_ms, frame_now(), &facts, &fx);
        while (apply(f, &fx));
    }
    refresh_label();
}
static bool idle(void *zone) {
    fight *f = fight_find((uintptr_t)zone);
    return !f || wl3_cq_idle(&f->q);
}
static bool defer_end(void *zone, int faction) {
    fight *f = wl3_feature_active(&combat_queue) && is_host() ? fight_find((uintptr_t)zone) : NULL;
    return f && wl3_cq_defer_end(&f->q, faction);
}
static const wl3_phase_queue_ops ops = {idle, tick, forget, defer_end};

/* ---- verdicts on the issuing guest ---- */
static void receive_verdict(void *connection, const unsigned char *wire, size_t length) {
    wl3_cq_verdict v;
    void *mob;
    bool answered = false;
    (void)connection;
    if (is_host()) return;
    if (!wl3_cq_decode(wire, length, &v)) {
        if (admit_line(&wire_rate, "message")) wl3_log("combat_queue: a malformed verdict (%zu bytes) was ignored", length);
        return;
    }
    if (v.kind == WL3_CQ_V_STARTED || v.kind == WL3_CQ_V_DROPPED) {
        answered = wl3_cq_block_answer(&blocks, v.character, v.count);
        cue_forget(v.character, v.count);
    }
    if (v.kind == WL3_CQ_V_QUEUED) cue_note(&v);
    refresh_label();
    if (v.kind == WL3_CQ_V_QUEUED)
        wl3_debug("combat_queue: net=%u's %s (count %u) is queued behind net=%u, place %u (zone %u, phase %u)", v.character, wl3_cq_class_name(v.klass),
                  v.count, v.behind, v.place, v.zone, v.phase);
    else if (admit_line(&queue_rate, "queue"))
        wl3_log("combat_queue: the host %s net=%u's %s (count %u%s)%s%s (zone %u, phase %u, host AP %u)", wl3_cq_verdict_name(v.kind), v.character,
                wl3_cq_class_name(v.klass), v.count, answered ? ", answered" : "", v.reason ? ": " : "", v.reason ? wl3_cq_reason_name(v.reason) : "",
                v.zone, v.phase, v.ap);
    if (v.kind != WL3_CQ_V_DROPPED && v.kind != WL3_CQ_V_REFUSED) return;
    if (v.kind == WL3_CQ_V_REFUSED && v.klass == WL3_CQ_V_MOVE) wl3_combat_moveguard_disarm(v.character);
    mob = mob_of(object_for(v.character));
    if (mob) cancelled(mob, v.reason);
}

/* ---- gates on the issuing peer ---- */
static bool (*can_command_original)(void *, void *, const MethodInfo *);
static bool can_command_detour(void *input, void *pc, const MethodInfo *m) {
    return can_command_original(input, pc, m) && (releasing || replaying || !gated(WL3_CQ_GID_CAN_COMMAND, pc));
}
/* The action bar's test reads the selected character; End Turn's stays live, as combat_phase defers it. */
static bool (*can_activate_original)(const MethodInfo *);
static bool can_activate_detour(const MethodInfo *m) {
    void *ret = _ReturnAddress(), *input = NULL;
    const wl3_cq_gate_row *row;
    if (!can_activate_original(m)) return false;
    if (replaying || !wl3_feature_active(&combat_queue)) return true;
    row = wl3_cq_gate_returning(WL3_CQ_GID_CAN_ACTIVATE, (uint32_t)wl3_rva_of(ret));
    if (row && row->klass == WL3_CQ_GATE_END_TURN) return true;
    if (!wl3_static_read(input_class, input_field, &input) || !input || !gated(WL3_CQ_GID_CAN_ACTIVATE, F(void *, input, INPUT_SELECTED_PC))) return true;
    if (!row && admit_line(&caller_rate, "unclassified caller"))
        wl3_log("combat_queue: ActionButtonUtil.CanActivateRightNow called from unclassified RVA 0x%lX says no: it is gated as a player's action",
                wl3_rva_of(ret));
    return false;
}
static void show_error(int text) {
    void *args[1], *message = NULL, *ui = NULL;
    args[0] = &text;
    if (!wl3_ui_invoke_checked(text_ui_m, NULL, args, &message) || !message || !wl3_ui_invoke_checked(ui_instance_m, NULL, NULL, &ui) || !ui) return;
    args[0] = message;
    wl3_ui_invoke_checked(show_error_m, ui, args, NULL);
}
static bool (*equip_blocked_original)(void *, void *, bool, bool, bool, bool, const MethodInfo *);
static bool equip_blocked_detour(void *item, void *pc, bool use, bool unequip, bool show, bool usables, const MethodInfo *m) {
    if (applying || replaying || !gated(WL3_CQ_GID_EQUIP_BLOCKED, pc)) return equip_blocked_original(item, pc, use, unequip, show, usables, m);
    if (show) show_error(unequip ? TEXT_UNEQUIP_BLOCKED : TEXT_EQUIP_BLOCKED);
    return true;
}
/* An equip's apply on every peer (the RPC's, or a load's): it unequips the slot before Equipment.CanEquip asks the equip
 * check, so a "no" there would lose the item its peer already took from the inventory. */
static bool (*client_equip_original)(void *, void *, int32_t, bool, bool, const MethodInfo *);
static bool client_equip_detour(void *equipment, void *item, int32_t slot, bool refresh, bool overrides, const MethodInfo *m) {
    bool done = false;
    ++applying;
    __try {
        done = client_equip_original(equipment, item, slot, refresh, overrides, m);
    } __finally {
        --applying;
    }
    return done;
}
/* As the game answers a swap while its character attacks: onComplete(false), nothing sent. */
static void (*swap_original)(void *, void *, const MethodInfo *);
static void swap_detour(void *equipment, void *on_complete, const MethodInfo *m) {
    bool no = false;
    void *args[1];
    if (replaying || !equipment || !gated(WL3_CQ_GID_SWAP, F(void *, equipment, EQUIPMENT_MOB))) {
        swap_original(equipment, on_complete, m);
        return;
    }
    args[0] = &no;
    if (on_complete) wl3_ui_call(on_complete, "Invoke", 1, args);
}
/* The mod window's two calls into DoApplyModsToActualEquipment, redirected here; they go on to its entry, which mod_skill
 * hooks. */
typedef void (*apply_mods_fn)(void *, const MethodInfo *);
static void apply_mods_call(void *window, const MethodInfo *m) {
    void *pc = window ? F(void *, window, MOD_WINDOW_PC) : NULL;
    if (gated(WL3_CQ_GID_APPLY_MODS, pc)) {
        cancelled(pc, WL3_CQ_R_BUSY);
        return;
    }
    ((apply_mods_fn)wl3_rva(APPLY_MODS_RVA))(window, m);
}

/* ---- sites ---- */
/* 0xC3BAB0 push rbx; push rdi; sub rsp, 98h; then cmp byte [rip+...], 0 (the method's init flag), mov rdi, rdx;
 * mov rbx, rcx. The other entries open the same way, or with a mov [rsp+N], rbx; push rdi; sub rsp. */
static const unsigned char inv_attack_expected[] = {0x40, 0x53, 0x57, 0x48, 0x81, 0xec, 0x98, 0x00, 0x00, 0x00, 0x80, 0x3d, 0x76, 0x62, 0xfa, 0x02, 0x00, 0x48, 0x8b, 0xfa, 0x48, 0x8b, 0xd9, 0x75};
static const unsigned char inv_ability_attack_expected[] = {0x48, 0x89, 0x5c, 0x24, 0x20, 0x57, 0x48, 0x83, 0xec, 0x30, 0x80, 0x3d, 0x39, 0x79, 0xfa, 0x02, 0x00, 0x48, 0x8b, 0xfa, 0x48, 0x8b, 0xd9, 0x75};
static const unsigned char inv_ability_attack_item_expected[] = {0x40, 0x53, 0x57, 0x48, 0x83, 0xec, 0x48, 0x80, 0x3d, 0x0d, 0x7d, 0xfa, 0x02, 0x00, 0x48, 0x8b, 0xfa, 0x48, 0x8b, 0xd9, 0x75, 0x12, 0x8b, 0x0d};
static const unsigned char inv_area_attack_expected[] = {0x40, 0x53, 0x57, 0x48, 0x81, 0xec, 0xc8, 0x00, 0x00, 0x00, 0x80, 0x3d, 0x77, 0x68, 0xfa, 0x02, 0x00, 0x48, 0x8b, 0xfa, 0x48, 0x8b, 0xd9, 0x75};
static const unsigned char inv_ability_area_expected[] = {0x40, 0x53, 0x57, 0x48, 0x83, 0xec, 0x68, 0x80, 0x3d, 0x3e, 0x81, 0xfa, 0x02, 0x00, 0x48, 0x8b, 0xfa, 0x48, 0x8b, 0xd9, 0x75, 0x12, 0x8b, 0x0d};
static const unsigned char inv_ability_area_throw_expected[] = {0x40, 0x53, 0x57, 0x48, 0x81, 0xec, 0x98, 0x00, 0x00, 0x00, 0x80, 0x3d, 0xcc, 0x83, 0xfa, 0x02, 0x00, 0x48, 0x8b, 0xfa, 0x48, 0x8b, 0xd9, 0x75};
static const unsigned char inv_attack_melee_expected[] = {0x40, 0x53, 0x57, 0x48, 0x81, 0xec, 0x88, 0x00, 0x00, 0x00, 0x80, 0x3d, 0x28, 0x65, 0xfa, 0x02, 0x00, 0x48, 0x8b, 0xfa, 0x48, 0x8b, 0xd9, 0x75};
static const unsigned char inv_ability_melee_expected[] = {0x48, 0x89, 0x5c, 0x24, 0x18, 0x57, 0x48, 0x83, 0xec, 0x30, 0x80, 0x3d, 0x0d, 0x7b, 0xfa, 0x02, 0x00, 0x48, 0x8b, 0xfa, 0x48, 0x8b, 0xd9, 0x75};
static const unsigned char inv_reload_expected[] = {0x48, 0x89, 0x5c, 0x24, 0x10, 0x57, 0x48, 0x83, 0xec, 0x20, 0x80, 0x3d, 0xd0, 0xec, 0xf9, 0x02, 0x00, 0x48, 0x8b, 0xfa, 0x48, 0x8b, 0xd9, 0x75};
static const unsigned char inv_crouch_expected[] = {0x48, 0x89, 0x5c, 0x24, 0x10, 0x57, 0x48, 0x83, 0xec, 0x20, 0x80, 0x3d, 0x82, 0x56, 0xfa, 0x02, 0x00, 0x48, 0x8b, 0xfa, 0x48, 0x8b, 0xd9, 0x75};
static const unsigned char inv_uncrouch_expected[] = {0x48, 0x89, 0x5c, 0x24, 0x10, 0x57, 0x48, 0x83, 0xec, 0x20, 0x80, 0x3d, 0xb3, 0xaf, 0xf9, 0x02, 0x00, 0x48, 0x8b, 0xfa, 0x48, 0x8b, 0xd9, 0x75};
static const unsigned char inv_ambush_expected[] = {0x48, 0x89, 0x5c, 0x24, 0x08, 0x57, 0x48, 0x83, 0xec, 0x20, 0x80, 0x3d, 0x47, 0x6a, 0xfa, 0x02, 0x00, 0x48, 0x8b, 0xfa, 0x48, 0x8b, 0xd9, 0x75};
static const unsigned char inv_interact_expected[] = {0x40, 0x53, 0x57, 0x48, 0x83, 0xec, 0x58, 0x80, 0x3d, 0x12, 0x3b, 0xfa, 0x02, 0x00, 0x48, 0x8b, 0xfa, 0x48, 0x8b, 0xd9, 0x75, 0x12, 0x8b, 0x0d};
static const unsigned char inv_conversation_expected[] = {0x48, 0x89, 0x5c, 0x24, 0x18, 0x57, 0x48, 0x83, 0xec, 0x20, 0x80, 0x3d, 0x60, 0xba, 0xf9, 0x02, 0x00, 0x48, 0x8b, 0xfa, 0x48, 0x8b, 0xd9, 0x75};
static const unsigned char inv_path_expected[] = {0x48, 0x89, 0x5c, 0x24, 0x18, 0x57, 0x48, 0x83, 0xec, 0x50, 0x80, 0x3d, 0xa0, 0xfa, 0xf9, 0x02, 0x00, 0x48, 0x8b, 0xfa, 0x48, 0x8b, 0xd9, 0x75};
static const unsigned char inv_path_car_expected[] = {0x40, 0x53, 0x57, 0x48, 0x83, 0xec, 0x58, 0x80, 0x3d, 0x25, 0xfd, 0xf9, 0x02, 0x00, 0x48, 0x8b, 0xfa, 0x48, 0x8b, 0xd9, 0x75, 0x12, 0x8b, 0x0d};
static const unsigned char inv_swap_weapons_expected[] = {0x48, 0x89, 0x5c, 0x24, 0x18, 0x57, 0x48, 0x83, 0xec, 0x20, 0x80, 0x3d, 0x3e, 0x49, 0xfa, 0x02, 0x00, 0x48, 0x8b, 0xfa, 0x48, 0x8b, 0xd9, 0x75};
static const unsigned char inv_swap_usable_expected[] = {0x48, 0x89, 0x5c, 0x24, 0x20, 0x57, 0x48, 0x83, 0xec, 0x30, 0x80, 0x3d, 0x2f, 0x47, 0xfa, 0x02, 0x00, 0x48, 0x8b, 0xfa, 0x48, 0x8b, 0xd9, 0x75};
static const unsigned char inv_equip_expected[] = {0x48, 0x89, 0x5c, 0x24, 0x10, 0x57, 0x48, 0x81, 0xec, 0x90, 0x00, 0x00, 0x00, 0x80, 0x3d, 0x54, 0x4b, 0xfa, 0x02, 0x00, 0x48, 0x8b, 0xfa, 0x48};
static const unsigned char inv_equip_items_expected[] = {0x48, 0x89, 0x5c, 0x24, 0x18, 0x57, 0x48, 0x83, 0xec, 0x20, 0x80, 0x3d, 0x68, 0x4d, 0xfa, 0x02, 0x00, 0x48, 0x8b, 0xfa, 0x48, 0x8b, 0xd9, 0x75};
static const unsigned char inv_equip_exclusive_expected[] = {0x48, 0x89, 0x5c, 0x24, 0x18, 0x57, 0x48, 0x83, 0xec, 0x30, 0x80, 0x3d, 0x4b, 0x4f, 0xfa, 0x02, 0x00, 0x48, 0x8b, 0xfa, 0x48, 0x8b, 0xd9, 0x75};
static const unsigned char inv_unequip_expected[] = {0x48, 0x89, 0x5c, 0x24, 0x18, 0x57, 0x48, 0x83, 0xec, 0x30, 0x80, 0x3d, 0x2c, 0x43, 0xfa, 0x02, 0x00, 0x48, 0x8b, 0xfa, 0x48, 0x8b, 0xd9, 0x75};
static const unsigned char inv_unequip_slots_expected[] = {0x48, 0x89, 0x5c, 0x24, 0x18, 0x57, 0x48, 0x83, 0xec, 0x20, 0x80, 0x3d, 0x3d, 0x45, 0xfa, 0x02, 0x00, 0x48, 0x8b, 0xfa, 0x48, 0x8b, 0xd9, 0x75};
static const unsigned char inv_mod_equipped_expected[] = {0x48, 0x89, 0x5c, 0x24, 0x20, 0x57, 0x48, 0x81, 0xec, 0x80, 0x00, 0x00, 0x00, 0x80, 0x3d, 0x86, 0x0a, 0xfa, 0x02, 0x00, 0x48, 0x8b, 0xfa, 0x48};
/* The CallCmd* prologues: mov [rsp+10h], rbp (or rsi); mov [rsp+18h], rsi; ...; then the method's init-flag compare. */
static const unsigned char cmd_attack_expected[] = {0x48, 0x89, 0x6c, 0x24, 0x10, 0x48, 0x89, 0x74, 0x24, 0x18, 0x48, 0x89, 0x7c, 0x24, 0x20, 0x41, 0x56, 0x48, 0x83, 0xec, 0x70, 0x80, 0x3d, 0x1e};
static const unsigned char cmd_area_attack_expected[] = {0x48, 0x89, 0x6c, 0x24, 0x10, 0x48, 0x89, 0x74, 0x24, 0x18, 0x48, 0x89, 0x7c, 0x24, 0x20, 0x41, 0x56, 0x48, 0x81, 0xec, 0x90, 0x00, 0x00, 0x00, 0x80, 0x3d, 0xdc, 0x57};
static const unsigned char cmd_attack_melee_expected[] = {0x48, 0x89, 0x6c, 0x24, 0x10, 0x48, 0x89, 0x74, 0x24, 0x18, 0x48, 0x89, 0x7c, 0x24, 0x20, 0x41, 0x56, 0x48, 0x83, 0xec, 0x60, 0x80, 0x3d, 0x30};
static const unsigned char cmd_ability_attack_expected[] = {0x48, 0x89, 0x6c, 0x24, 0x10, 0x48, 0x89, 0x74, 0x24, 0x18, 0x48, 0x89, 0x7c, 0x24, 0x20, 0x41, 0x56, 0x48, 0x83, 0xec, 0x30, 0x80, 0x3d, 0x71, 0x6b, 0xfc, 0x02, 0x00};
static const unsigned char cmd_ability_attack_item_expected[] = {0x48, 0x89, 0x6c, 0x24, 0x10, 0x48, 0x89, 0x74, 0x24, 0x18, 0x48, 0x89, 0x7c, 0x24, 0x20, 0x41, 0x56, 0x48, 0x83, 0xec, 0x40, 0x80, 0x3d, 0x02};
static const unsigned char cmd_ability_area_expected[] = {0x48, 0x89, 0x6c, 0x24, 0x10, 0x48, 0x89, 0x74, 0x24, 0x18, 0x48, 0x89, 0x7c, 0x24, 0x20, 0x41, 0x56, 0x48, 0x83, 0xec, 0x60, 0x80, 0x3d, 0xf3};
static const unsigned char cmd_ability_area_throw_expected[] = {0x48, 0x89, 0x6c, 0x24, 0x10, 0x48, 0x89, 0x74, 0x24, 0x18, 0x48, 0x89, 0x7c, 0x24, 0x20, 0x41, 0x56, 0x48, 0x83, 0xec, 0x60, 0x80, 0x3d, 0xe4};
static const unsigned char cmd_ability_melee_expected[] = {0x48, 0x89, 0x6c, 0x24, 0x10, 0x48, 0x89, 0x74, 0x24, 0x18, 0x48, 0x89, 0x7c, 0x24, 0x20, 0x41, 0x56, 0x48, 0x83, 0xec, 0x30, 0x80, 0x3d, 0xa5, 0x6d, 0xfc, 0x02, 0x00};
static const unsigned char cmd_reload_expected[] = {0x48, 0x89, 0x74, 0x24, 0x10, 0x57, 0x48, 0x83, 0xec, 0x30, 0x80, 0x3d, 0x53, 0xcd, 0xfb, 0x02, 0x00, 0x48, 0x8b, 0xf2, 0x48, 0x8b, 0xf9, 0x75};
static const unsigned char cmd_crouch_expected[] = {0x48, 0x89, 0x74, 0x24, 0x10, 0x57, 0x48, 0x83, 0xec, 0x30, 0x80, 0x3d, 0x95, 0x43, 0xfc, 0x02, 0x00, 0x48, 0x8b, 0xf2, 0x48, 0x8b, 0xf9, 0x75};
static const unsigned char cmd_uncrouch_expected[] = {0x48, 0x89, 0x74, 0x24, 0x10, 0x57, 0x48, 0x83, 0xec, 0x30, 0x80, 0x3d, 0xe6, 0x85, 0xfb, 0x02, 0x00, 0x48, 0x8b, 0xf2, 0x48, 0x8b, 0xf9, 0x75};
static const unsigned char cmd_ambush_expected[] = {0x48, 0x89, 0x74, 0x24, 0x10, 0x57, 0x48, 0x83, 0xec, 0x30, 0x80, 0x3d, 0xca, 0x59, 0xfc, 0x02, 0x00, 0x48, 0x8b, 0xf2, 0x48, 0x8b, 0xf9, 0x75};
static const unsigned char cmd_interact_expected[] = {0x48, 0x89, 0x6c, 0x24, 0x10, 0x48, 0x89, 0x74, 0x24, 0x18, 0x48, 0x89, 0x7c, 0x24, 0x20, 0x41, 0x56, 0x48, 0x83, 0xec, 0x50, 0x80, 0x3d, 0x47};
static const unsigned char cmd_conversation_expected[] = {0x48, 0x89, 0x6c, 0x24, 0x10, 0x48, 0x89, 0x74, 0x24, 0x18, 0x57, 0x48, 0x83, 0xec, 0x30, 0x80, 0x3d, 0x4e, 0x92, 0xfb, 0x02, 0x00, 0x49, 0x8b};
/* The tail jumps (e9 rel32), each followed by another path or padding. */
static const unsigned char jmp_overwatch_expected[] = {0xe9, 0xe7, 0x15, 0x2c, 0x00, 0xe8, 0x82, 0x64, 0x99, 0xff, 0xcc, 0xcc, 0x48, 0x83, 0xec, 0x38, 0x80, 0x3d, 0x43, 0xcf, 0x22, 0x03, 0x00, 0x75};
static const unsigned char jmp_crouch_expected[] = {0xe9, 0xfb, 0x31, 0x2c, 0x00, 0x48, 0x8b, 0x05, 0xcc, 0x81, 0x2c, 0x03, 0xf6, 0x80, 0x2f, 0x01, 0x00, 0x00, 0x02, 0x74, 0x18, 0x83, 0xb8, 0xe0};
static const unsigned char jmp_uncrouch_expected[] = {0xe9, 0x49, 0xef, 0x2c, 0x00, 0xe8, 0xf4, 0x69, 0x99, 0xff, 0xcc, 0xcc, 0xcc, 0xcc, 0x48, 0x83, 0xec, 0x28, 0x80, 0x3d, 0xa1, 0xd4, 0x22, 0x03};
static const unsigned char jmp_reload_end_turn_expected[] = {0xe9, 0x00, 0x64, 0x0a, 0x00, 0xe8, 0x1b, 0x26, 0x77, 0xff, 0xcc, 0xcc, 0xcc, 0xcc, 0xcc, 0xcc, 0xcc, 0xcc, 0xcc, 0xcc, 0xcc, 0x48, 0x89, 0x5c};
static const unsigned char jmp_reload_hud_expected[] = {0xe9, 0x00, 0xd1, 0x07, 0x00, 0xe8, 0x1b, 0x93, 0x74, 0xff, 0xcc, 0xcc, 0xcc, 0xcc, 0xcc, 0xcc, 0xcc, 0xcc, 0xcc, 0xcc, 0xcc, 0x48, 0x89, 0x5c};
/* AIBehaviour.AddAction: mov [rsp+18h], rbx; push rdi; sub rsp, 20h; cmp byte [rip+...], 0; mov rbx, rdx; mov rdi, rcx */
static const unsigned char add_action_expected[] = {0x48, 0x89, 0x5c, 0x24, 0x18, 0x57, 0x48, 0x83, 0xec, 0x20, 0x80, 0x3d, 0xfa, 0x52, 0xd2, 0x02, 0x00, 0x48, 0x8b, 0xda, 0x48, 0x8b, 0xf9, 0x75};
/* The gates' prologues: register saves or pushes, sub rsp, then the init-flag compare. OnClientEquip opens with push
 * rbx (40 53), so 6 bytes are stolen there. */
static const unsigned char can_command_expected[] = {0x48, 0x89, 0x5c, 0x24, 0x08, 0x48, 0x89, 0x74, 0x24, 0x10, 0x57, 0x48, 0x83, 0xec, 0x20, 0x80, 0x3d, 0x0b, 0xcc, 0x01, 0x03, 0x00, 0x48, 0x8b};
static const unsigned char can_activate_expected[] = {0x48, 0x89, 0x5c, 0x24, 0x10, 0x57, 0x48, 0x83, 0xec, 0x20, 0x80, 0x3d, 0x78, 0xda, 0x22, 0x03, 0x00, 0x75, 0x12, 0x8b, 0x0d, 0xaf, 0xef, 0xb7};
static const unsigned char equip_blocked_expected[] = {0x48, 0x89, 0x6c, 0x24, 0x18, 0x56, 0x41, 0x56, 0x41, 0x57, 0x48, 0x83, 0xec, 0x20, 0x80, 0x3d, 0x82, 0xd3, 0xe7, 0x02, 0x00, 0x45, 0x0f, 0xb6};
static const unsigned char client_equip_expected[] = {0x40, 0x53, 0x56, 0x57, 0x41, 0x54, 0x48, 0x83, 0xec, 0x38, 0x80, 0x3d, 0x59, 0x5b, 0xf1, 0x02, 0x00, 0x45, 0x0f, 0xb6, 0xe1, 0x49, 0x63, 0xf0};
static const unsigned char swap_expected[] = {0x48, 0x89, 0x74, 0x24, 0x18, 0x57, 0x48, 0x83, 0xec, 0x30, 0x80, 0x3d, 0xb4, 0xf0, 0xf0, 0x02, 0x00, 0x48, 0x8b, 0xf2, 0x48, 0x8b, 0xf9, 0x75};
/* ModEquipmentWindow.OnButtonDown and OnConfirmClicked: xor edx, edx; call ...; xor edx, edx; mov rcx, rbx; call
 * DoApplyModsToActualEquipment (offset 12); mov rax, [rbx]; xor edx, edx */
static const unsigned char apply_mods_down_expected[] = {0x33, 0xd2, 0xe8, 0x47, 0x68, 0xd8, 0xff, 0x33, 0xd2, 0x48, 0x8b, 0xcb, 0xe8, 0x5d, 0xe7, 0xff, 0xff, 0x48, 0x8b, 0x03, 0x33, 0xd2};
static const unsigned char apply_mods_confirm_expected[] = {0x33, 0xd2, 0xe8, 0x54, 0x64, 0xd8, 0xff, 0x33, 0xd2, 0x48, 0x8b, 0xcb, 0xe8, 0x6a, 0xe3, 0xff, 0xff, 0x48, 0x8b, 0x03, 0x33, 0xd2};
static const wl3_fixup apply_mods_fixups[] = {{3, 7, WL3_REL32}, {13, 17, WL3_REL32}};
static const wl3_fixup rel32_first[] = {{1, 5, WL3_REL32}};
#define ENTRY(name, rva, stolen) {{"combat_queue." #name, rva, name##_expected, NULL, sizeof(name##_expected), NULL, 0}, stolen, (void *)name##_detour, &name##_original}
#define JUMP(name) {{"combat_queue." #name, name##_site, name##_expected, NULL, sizeof(name##_expected), rel32_first, WL3_COUNT(rel32_first)}, 5, (void *)name##_detour, &name##_original}
static const wl3_hook queue_hooks[] = {
    ENTRY(inv_attack, 0xC3BAB0, 10),
    ENTRY(inv_ability_attack, 0xC3A3F0, 5),
    ENTRY(inv_ability_attack_item, 0xC3A020, 7),
    ENTRY(inv_area_attack, 0xC3B4B0, 10),
    ENTRY(inv_ability_area, 0xC39BF0, 7),
    ENTRY(inv_ability_area_throw, 0xC39960, 10),
    ENTRY(inv_attack_melee, 0xC3B800, 10),
    ENTRY(inv_ability_melee, 0xC3A220, 5),
    ENTRY(inv_reload, 0xC43050, 5),
    ENTRY(inv_crouch, 0xC3C6A0, 5),
    ENTRY(inv_uncrouch, 0xC46D70, 5),
    ENTRY(inv_ambush, 0xC3B2D0, 5),
    ENTRY(inv_interact, 0xC3E220, 7),
    ENTRY(inv_conversation, 0xC462D0, 5),
    ENTRY(inv_path, 0xC42270, 5),
    ENTRY(inv_path_car, 0xC41FF0, 7),
    ENTRY(inv_swap_weapons, 0xC3D400, 5),
    ENTRY(inv_swap_usable, 0xC3D610, 5),
    ENTRY(inv_equip, 0xC3D1E0, 5),
    ENTRY(inv_equip_items, 0xC3CFD0, 5),
    ENTRY(inv_equip_exclusive, 0xC3CDF0, 5),
    ENTRY(inv_unequip, 0xC3DA10, 5),
    ENTRY(inv_unequip_slots, 0xC3D800, 5),
    ENTRY(inv_mod_equipped, 0xC412B0, 5),
    ENTRY(cmd_attack, 0xC1CC80, 5),
    ENTRY(cmd_ability_attack, 0xC1B230, 5),
    ENTRY(cmd_ability_attack_item, 0xC1ADA0, 5),
    ENTRY(cmd_area_attack, 0xC1C5C0, 5),
    ENTRY(cmd_ability_area, 0xC1A8B0, 5),
    ENTRY(cmd_ability_area_throw, 0xC1A5C0, 5),
    ENTRY(cmd_attack_melee, 0xC1C970, 5),
    ENTRY(cmd_ability_melee, 0xC1B000, 5),
    ENTRY(cmd_reload, 0xC25050, 5),
    ENTRY(cmd_crouch, 0xC1DA10, 5),
    ENTRY(cmd_uncrouch, 0xC297C0, 5),
    ENTRY(cmd_ambush, 0xC1C3D0, 5),
    ENTRY(cmd_interact, 0xC1F860, 5),
    ENTRY(cmd_conversation, 0xC28B60, 5),
    JUMP(jmp_overwatch),
    JUMP(jmp_crouch),
    JUMP(jmp_uncrouch),
    JUMP(jmp_reload_end_turn),
    JUMP(jmp_reload_hud),
    ENTRY(add_action, 0xEBE010, 5),
    ENTRY(can_command, 0xBC4E00, 5),
    ENTRY(can_activate, 0x95A2A0, 5),
    ENTRY(equip_blocked, 0xD65930, 5),
    ENTRY(client_equip, 0xCCC770, 6),
    ENTRY(swap, 0xCD31F0, 5),
};
#define APPLY_MODS(name, rva)                                                                                             \
    {{"combat_queue." #name, rva, name##_expected, NULL, sizeof(name##_expected), apply_mods_fixups, WL3_COUNT(apply_mods_fixups)}, 12, 5, WL3_CALL, \
     NULL, 0, (void *)apply_mods_call}
static const wl3_patch queue_patches[] = {APPLY_MODS(apply_mods_down, 0xC7F062), APPLY_MODS(apply_mods_confirm, 0xC7F455)};
static const wl3_offset_check queue_offsets[] = {
    {"", "Mob", "inCombat", MOB_IN_COMBAT},
    {"", "Mob", "combatZone", MOB_ZONE},
    {"", "Mob", "<mobState>k__BackingField", MOB_STATE},
    {"", "Mob", "actionPoints", MOB_AP},
    {"", "Mob", "combatActionState", MOB_ACTION_STATE},
    {"", "Mob", "faction", MOB_FACTION},
    {"", "CombatZone", "<pcs>k__BackingField", ZONE_PCS},
    {"", "AIBehaviour", "mob", AIB_MOB},
    {"", "AIBehaviour", "actions", AIB_ACTIONS},
    {"UnityEngine.Networking", "NetworkReader", "m_buf", READER_BUFFER},
    {"UnityEngine.Networking", "NetBuffer", "m_Buffer", NETBUF_BYTES},
    {"UnityEngine.Networking", "NetBuffer", "m_Pos", NETBUF_POS},
    {"InXile.Threading", "LifeCycleManager", "gameTimer", LCM_GAME_TIMER},
    {"", "AIAction_WaitForConversation", "conversingWithPc", WAIT_PC},
    {"", "Equipment", "mob", EQUIPMENT_MOB},
    {"", "InputManager", "currentSelectedPc", INPUT_SELECTED_PC},
    {"InXile.UI.WL3", "ModEquipmentWindow", "selectedCharacter", MOD_WINDOW_PC},
};
static int queue_post(void) {
    Il2CppClass *lppi = wl3_class("", "LocalPlayerPartyInput");
    Il2CppClass *component = wl3_class("UnityEngine", "Component"), *transform = wl3_class("UnityEngine", "Transform");
    const MethodInfo *(*next)(Il2CppClass *, void **) = (const MethodInfo *(*)(Il2CppClass *, void **))wl3_il2cpp_export("il2cpp_class_get_methods");
    const MethodInfo *it_m;
    void *it = NULL;
    char name[80];
    class_of = (Il2CppClass * (*)(Il2CppObject *)) wl3_il2cpp_export("il2cpp_object_get_class");
    assignable = (bool (*)(Il2CppClass *, Il2CppClass *))wl3_il2cpp_export("il2cpp_class_is_assignable_from");
    class_name = (const char *(*)(Il2CppClass *))wl3_il2cpp_export("il2cpp_class_get_name");
    virtual_of = (const MethodInfo *(*)(Il2CppObject *, const MethodInfo *))wl3_il2cpp_export("il2cpp_object_get_virtual_method");
    pc_class = wl3_class("", "Pc");
    mob_class = wl3_class("", "Mob");
    attack_class = wl3_class("", "AIAction_Attack");
    talk_class = wl3_class("", "AIAction_WaitForConversation");
    lifecycle_class = wl3_class("InXile.Threading", "LifeCycleManager");
    byte_class = wl3_class("System", "Byte");
    reader_class = wl3_class("UnityEngine.Networking", "NetworkReader");
    input_class = wl3_class("", "InputManager");
    local_player_class = wl3_class("", "LocalPlayer");
    input_field = input_class ? wl3_static_field(input_class, "instance") : NULL;
    netid_m = wl3_method(wl3_class("UnityEngine.Networking", "NetworkBehaviour"), "get_netId", 0);
    connection_m = wl3_method(wl3_class("UnityEngine.Networking", "NetworkBehaviour"), "get_connectionToClient", 0);
    find_local_m = wl3_ui_method_rva(wl3_class("UnityEngine.Networking", "ClientScene"), "FindLocalObject", 0x1D4D980);
    can_command_m = wl3_ui_method_rva(input_class, "CanCommandPC", 0xBC4E00);
    can_attack_m = wl3_ui_method_rva(mob_class, "CanAttackWithReason", 0x8153E0);
    can_move_attack_m = wl3_ui_method_rva(mob_class, "CanMoveAndAttack", 0x817190);
    reload_ap_m = wl3_ui_method_rva(mob_class, "GetActionPointsToReload", 0x81F200);
    attack_ap_m = wl3_ui_method_rva(mob_class, "GetActionPointsToAttack", 0x81F060);
    ambush_ap_m = wl3_ui_method_rva(mob_class, "GetActionPointsToAmbush", 0x81EFD0);
    reason_text_m = wl3_ui_method_rva(wl3_class("InXile.UI", "GUIUtils"), "GetCanAttackReasonDisplayString", 0xE71E00);
    print_m = wl3_ui_method_rva(wl3_class("InXile.UI", "FloatingTextManager"), "Print", 0xE6E960);
    negative_m = wl3_ui_method_rva(wl3_class("InXile.UI.WL3", "GUISFXHelper"), "PlayGenericNegativeSound", 0xA057E0);
    frame_m = wl3_ui_method_rva(wl3_class("UnityEngine", "Time"), "get_frameCount", 0x299A4F0);
    ui_instance_m = wl3_ui_method_rva(wl3_class("InXile.UI", "UIManager"), "get_Instance", 0x972700);
    show_error_m = wl3_ui_method_rva(wl3_class("InXile.UI", "UIManager"), "ShowErrorMessage", 0x9717D0);
    text_ui_m = wl3_ui_method_rva(wl3_class("InXile.UI", "GUIUtils"), "GetText_UI", 0xE78000);
    ability_m = wl3_ui_method_rva(mob_class, "GetAbility", 0x81EE20);
    item_ability_m = wl3_ui_method_rva(mob_class, "GetAbility", 0x81EBF0);
    can_activate_m = wl3_ui_method_rva(wl3_class("", "AbilityInstance"), "CanActivate", 0xEEB5D0);
    use_reason_m = wl3_ui_method_rva(wl3_class("", "AbilityInstance"), "GetCanUseAbilityReason", 0xEEC710);
    use_text_m = wl3_ui_method_rva(wl3_class("InXile.UI", "GUIUtils"), "GetCanUseAbilityReasonDisplayString", 0xE71FC0);
    can_interact_m = wl3_ui_method_rva(mob_class, "CanMoveAndInteract", 0x8176F0);
    can_talk_m = wl3_ui_method_rva(mob_class, "CanMoveAndInteract", 0x817AC0);
    transform_m = wl3_method(component, "get_transform", 0);
    position_m = wl3_method(transform, "get_position", 0);
    if (reader_class && next)
        while ((it_m = next(reader_class, &it)) != NULL)
            if (wl3_method_pointer(it_m) == wl3_rva(0x1F6CA90)) reader_ctor_m = it_m;
    for (int e = 0; e < WL3_CQ_E_COUNT; ++e) {
        const wl3_cq_entry *row = wl3_cq_entry_named(wl3_cq_schema_of(e)->name);
        if (e < WL3_CQ_E_HELD) callcmd_m[e] = wl3_ui_method_rva(lppi, wl3_cq_hooked_calls[e].name, wl3_cq_hooked_calls[e].rva);
        snprintf(name, sizeof(name), "InvokeCmdCmd%s", wl3_cq_schema_of(e)->name);
        invoke_m[e] = row ? wl3_ui_method_rva(lppi, name, row->rva) : NULL;
    }
    if (!class_of || !assignable || !class_name || !virtual_of || !pc_class || !mob_class || !attack_class || !talk_class || !lifecycle_class ||
        !byte_class || !reader_class || !input_class || !input_field || !netid_m || !connection_m || !find_local_m || !can_command_m ||
        !can_attack_m || !can_move_attack_m || !reload_ap_m || !attack_ap_m || !ambush_ap_m || !reason_text_m || !print_m || !negative_m || !frame_m || !transform_m ||
        !position_m || !reader_ctor_m || !ui_instance_m || !show_error_m || !text_ui_m || !ability_m || !item_ability_m || !can_activate_m ||
        !use_reason_m || !use_text_m || !can_interact_m || !can_talk_m || !local_player_class) {
        wl3_log("combat_queue post_init FAIL: binding (input=%p instance=%p find=%p command=%p attack=%p move-attack=%p reload=%p attack-ap=%p "
                "ambush-ap=%p virtual=%d text=%p print=%p sound=%p frame=%p reader=%p ui=%p error=%p ui-text=%p ability=%p item-ability=%p activate=%p "
                "use-reason=%p use-text=%p interact=%p talk=%p local-player=%p)",
                (void *)input_class, (void *)input_field, (void *)find_local_m, (void *)can_command_m, (void *)can_attack_m, (void *)can_move_attack_m,
                (void *)reload_ap_m, (void *)attack_ap_m, (void *)ambush_ap_m, virtual_of != NULL, (void *)reason_text_m, (void *)print_m, (void *)negative_m,
                (void *)frame_m, (void *)reader_ctor_m, (void *)ui_instance_m, (void *)show_error_m, (void *)text_ui_m, (void *)ability_m,
                (void *)item_ability_m, (void *)can_activate_m, (void *)use_reason_m, (void *)use_text_m, (void *)can_interact_m, (void *)can_talk_m,
                (void *)local_player_class);
        return 0;
    }
    for (int e = 0; e < WL3_CQ_E_COUNT; ++e)
        if ((e < WL3_CQ_E_HELD && !callcmd_m[e]) || !invoke_m[e]) {
            wl3_log("combat_queue post_init FAIL: LocalPlayerPartyInput's %s command isn't at the table's RVA", wl3_cq_schema_of(e)->name);
            return 0;
        }
    wl3_combat_phase_set_queue(&ops);
    wl3_combat_waiting_label_queued(queued_text);
    wl3_log("combat_queue ready: %zu command paths classified; in a shared player phase players' commands other than moves run one at a time on the host",
            wl3_cq_row_count + wl3_cq_entry_count);
    return 1;
}
static const char *const queue_deps[] = {"combat_phase", "ui_api"};
static wl3_feature combat_queue = {"combat_queue", 0, queue_patches, WL3_COUNT(queue_patches), queue_hooks, WL3_COUNT(queue_hooks), queue_offsets,
                                   WL3_COUNT(queue_offsets),
                                   queue_post, queue_deps, WL3_COUNT(queue_deps), 0, 0};
WL3_REGISTER(combat_queue);

static int transport_post(void) {
    if (!wl3_netmsg_register(WL3_CQ_MESSAGE, receive_verdict, WL3_NETMSG_HOST_TO_CLIENT)) return 0;
    wl3_log("combat_queue_3p ready: the host's command verdicts reach the issuing guest as message 0x%X", WL3_CQ_MESSAGE);
    return 1;
}
static const char *const transport_deps[] = {"combat_queue", "netmsg_core"};
static wl3_feature combat_queue_3p = {"combat_queue_3p", WL3_REQUIRES_3P, NULL, 0, NULL, 0, NULL, 0, transport_post, transport_deps,
                                      WL3_COUNT(transport_deps), 0, 0};
WL3_REGISTER(combat_queue_3p);
