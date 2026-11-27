/* combat_phase_hover: other players' hovered combat squares during a shared player phase, each in its owner's colour
 * (docs/COMBAT.md, "Shared player turns"; the rules in combat_phase_hover_logic.c).
 *
 * CombatPathManager.SendPendingCombatMovementChangedEvent publishes the latest pending square event; the base game runs
 * it on every peer every timeBetweenSendingCombatMovementIndicatorEventsToOtherPlayer game seconds
 * (CombatPathManager.SceneStart), and every GlobalEventInfo_CombatMovementIndicatorChanged.Create caller leaves its event
 * there through SetPendingCombatMovementIndicatorChanged. At its entry a phase member's pending square is taken instead
 * (sent while it acts, dropped once it has ended) and disposed of through SetPending(NULL), the base game's own path for
 * a replaced event.
 *
 * A copy is a GameObject under CombatPathManager's transform holding instances of the movementIndicatorPrefab's
 * remote-look parts (parts[]). Never the prefab's root, whose CombatMovementIndicator.OnDisable publishes a hide
 * through SetPending that would replace this peer's own pending square. */
#include "../core/il2cpp.h"
#include "../game/netmsg.h"
#include "../game/players.h"
#include "ui_api.h"
#include "ping_logic.h"
#include "combat_phase_api.h"
#include "combat_phase_hover_api.h"
#include "combat_phase_hover_logic.h"
#include "combat_turnlog_logic.h"
#include <stdio.h>
#include <string.h>

#define F(t,p,o) (*(t *)((unsigned char *)(p)+(o)))
#define PATH_INTERVAL 0x98u
#define PATH_PENDING 0x120u
#define EVENT_POSITION 0x18u
#define EVENT_SHAPE 0x24u
#define EVENT_SHOWN 0x28u
#define GAME_STATE 0x38u
#define GAME_SCENE_NAME 0x50u
#define GAME_STATE_GAMEPLAY 2
#define MAX_SQUARES 64u
#define MAX_COUNTED 64u
#define MAX_DEPTH 8
#define LCM_GAME_TIMER 0x1Cu

static wl3_feature combat_phase_hover;
static wl3_hover_seen relayed, received;
static wl3_hover_copies copies;
static wl3_hover_sender sender;
static uint32_t own_seq, announced_phase;
static uint64_t game_ms;
static double game_seconds;
static float last_timer;
static bool timer_read;
static struct {
    uint32_t root, part[WL3_HOVER_PARTS], scene;
    bool painted[WL3_HOVER_PARTS];
    wl3_ui_color colour[WL3_HOVER_PARTS];
} objects[WL3_PHASE_SLOTS];
static struct { uintptr_t zone; unsigned sent, beats, dropped, redirected, base_while_shown, relayed, refused, shown, hidden, built; } stats;
static wl3_turnlog_rate info_rate, race_rate, build_rate;
static Il2CppClass *game_object_class, *lifecycle_class;
static const MethodInfo *set_pending_m, *instantiate_m, *destroy_m, *go_ctor_m;

static bool five_look(void *prefab, void *holder, void *copy);
static const struct { const char *field, *label; bool (*look)(void *prefab, void *source, void *copy); } parts[WL3_HOVER_PARTS] = {
    {"multiplayer", "one-tile", NULL}, {"fiveByFiveSquareHolder", "5x5", five_look}};

static bool is_host(void) { return wl3_local_faction() == 0; }
static void count_for(void *zone) {
    if (!stats.zone) stats.zone = (uintptr_t)zone;
}
static bool any_shown(void) {
    for (int slot = 0; slot < WL3_PHASE_SLOTS; ++slot)
        if (copies.shown[slot]) return true;
    return false;
}
static bool take(wl3_turnlog_rate *rate, bool debug) {
    unsigned dropped = 0;
    if (wl3_turnlog_rate_take(rate, GetTickCount64(), &dropped) == WL3_TURNLOG_DROP) return false;
    if (dropped && debug) wl3_debug("combat_phase_hover: %u debug lines were dropped by the rate limit", dropped);
    else if (dropped) wl3_log("combat_phase_hover: %u lines were dropped by the rate limit", dropped);
    return true;
}
static bool admit(wl3_turnlog_rate *rate) { return take(rate, false); }
static void log_counts(void *zone, const char *why) {
    if (!zone || stats.zone != (uintptr_t)zone) return;
    wl3_log("combat_phase_hover: a phase ended here (zone=%p, %s): own squares sent %u (repeats %u), dropped %u, redirected %u; relayed %u, "
            "refused %u; other players' squares shown %u, hidden %u, copies built %u; base events published while a copy showed %u",
            zone, why, stats.sent, stats.beats, stats.dropped, stats.redirected, stats.relayed, stats.refused, stats.shown, stats.hidden,
            stats.built, stats.base_while_shown);
    memset(&stats, 0, sizeof(stats));
}
static uint32_t scene_token(void) {
    void *game = wl3_ui_singleton("", "Game");
    char name[160];
    if (!game || F(int, game, GAME_STATE) != GAME_STATE_GAMEPLAY) return 0;
    wl3_ui_utf8(F(void *, game, GAME_SCENE_NAME), name, sizeof(name));
    return name[0] ? wl3_ping_scene_token(name) : 0;
}
static void *selected_zone(void) {
    void *pc = wl3_ui_get(wl3_ui_singleton("", "InputManager"), "currentSelectedPc");
    return pc ? wl3_ui_get(pc, "combatZone") : NULL;
}
static float interval_of(void *manager) { return F(float, manager, PATH_INTERVAL); }
/* LifeCycleManager.gameTimer of <Instance>k__BackingField, the clock SendPending's repeat runs on. A timer that goes back
 * adds nothing, so game_ms only grows. */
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

/* ---- copies (every peer) ---- */
static void *live(uint32_t handle) {
    void *o = handle ? wl3_gc_target(handle) : NULL;
    return o && wl3_ui_alive(o) ? o : NULL;
}
static void destroy_object(void *o) {
    void *args[1];
    args[0] = o;
    if (o) wl3_ui_invoke_checked(destroy_m, NULL, args, NULL);
}
static void destroy_copy(int slot) {
    destroy_object(live(objects[slot].root));
    if (objects[slot].root) wl3_gc_free(objects[slot].root);
    for (int k = 0; k < WL3_HOVER_PARTS; ++k)
        if (objects[slot].part[k]) wl3_gc_free(objects[slot].part[k]);
    memset(&objects[slot], 0, sizeof(objects[slot]));
}
static bool copy_stale(int slot, uint32_t scene) { return objects[slot].root && (objects[slot].scene != scene || !live(objects[slot].root)); }
static void drop_if_stale(int slot, uint32_t scene) {
    if (!copy_stale(slot, scene)) return;
    destroy_copy(slot);
    wl3_hover_lost(&copies, slot);
}
static void *transform_of(void *o) { return o ? wl3_ui_call(o, "get_transform", 0, NULL) : NULL; }
static void copy_vector(void *from, void *to, const char *getter, const char *setter) {
    void *v = wl3_ui_unbox(wl3_ui_call(from, getter, 0, NULL)), *args[1];
    args[0] = v;
    if (v) wl3_ui_call(to, setter, 1, args);
}
/* Under the manager's transform with the prefab root's local rotation and scale, as Init's instance of the prefab. */
static void *new_root(int slot, void *manager, void *prefab, uint32_t scene) {
    void *go = wl3_object_new(game_object_class), *t, *parent, *prefab_t, *args[2];
    bool world = false;
    char name[40];
    snprintf(name, sizeof(name), "WL3MPFix Hover %s", wl3_ui_short_label(wl3_phase_slot_faction(slot)));
    args[0] = wl3_string_new(name);
    if (!go || !args[0] || !wl3_ui_invoke_checked(go_ctor_m, go, args, NULL) || !(objects[slot].root = wl3_gc_handle(go, 0))) return NULL;
    objects[slot].scene = scene;
    t = transform_of(go);
    parent = transform_of(manager);
    prefab_t = transform_of(prefab);
    args[0] = parent;
    args[1] = &world;
    if (t && parent) wl3_ui_call(t, "SetParent", 2, args);
    if (!t || !parent || !prefab_t || wl3_ui_call(t, "get_parent", 0, NULL) != parent) {
        destroy_copy(slot);
        return NULL;
    }
    copy_vector(prefab_t, t, "get_localRotation", "set_localRotation");
    copy_vector(prefab_t, t, "get_localScale", "set_localScale");
    return go;
}
static int path_to(void *t, void *ancestor, int path[MAX_DEPTH]) {
    int depth = 0;
    while (t && t != ancestor && depth < MAX_DEPTH) {
        void *index = wl3_ui_unbox(wl3_ui_call(t, "GetSiblingIndex", 0, NULL));
        if (!index) return -1;
        path[depth++] = *(int *)index;
        t = wl3_ui_call(t, "get_parent", 0, NULL);
    }
    return t && t == ancestor ? depth : -1;
}
static bool set_in_copy(void *holder_t, void *copy_t, void *part, bool on) {
    int path[MAX_DEPTH], depth = path_to(transform_of(part), holder_t, path);
    void *t = copy_t, *args[1];
    if (depth < 0) return false;
    for (int i = depth - 1; i >= 0 && t; --i) {
        args[0] = &path[i];
        t = wl3_ui_call(t, "GetChild", 1, args);
    }
    if (!t) return false;
    wl3_ui_active(t, on);
    return true;
}
/* ShowMultiplayerIndicator's FiveByFive branch (0x10A7A90). */
static bool five_look(void *prefab, void *holder, void *copy) {
    void *holder_t = transform_of(holder), *copy_t = transform_of(copy), *squares = wl3_ui_get(prefab, "squares5x5");
    size_t n = squares ? F(size_t, squares, 0x18) : 0;
    if (!set_in_copy(holder_t, copy_t, wl3_ui_get(prefab, "big5x5SquareMultilayer"), true)) return false;
    set_in_copy(holder_t, copy_t, wl3_ui_get(prefab, "big5x5Square"), false);
    for (size_t i = 0; i < n && i < MAX_SQUARES; ++i) set_in_copy(holder_t, copy_t, F(void *, squares, 0x20 + i * 8), false);
    return true;
}
static void *new_part(int slot, void *root, void *prefab, int k) {
    void *source = wl3_ui_get(prefab, parts[k].field), *copy = NULL, *found, *args[2];
    const char *why = NULL;
    args[0] = source;
    args[1] = transform_of(root);
    if (!source || !args[1] || !wl3_ui_invoke_checked(instantiate_m, NULL, args, &copy) || !copy) why = "it could not be instantiated";
    else if (!(found = wl3_ui_components(copy, "", "CombatMovementIndicator"))) why = "its components could not be listed";
    else if (F(size_t, found, 0x18)) why = "it has a CombatMovementIndicator";
    else if (parts[k].look && !parts[k].look(prefab, source, copy)) why = "big5x5SquareMultilayer isn't under fiveByFiveSquareHolder";
    if (why) {
        destroy_object(copy);
        if (admit(&build_rate))
            wl3_log("combat_phase_hover: faction %d's %s square isn't shown: %s", wl3_phase_slot_faction(slot), parts[k].label, why);
        return NULL;
    }
    wl3_ui_active(copy, 0);
    if (objects[slot].part[k]) wl3_gc_free(objects[slot].part[k]);
    objects[slot].part[k] = wl3_gc_handle(copy, 0);
    objects[slot].painted[k] = false;
    if (objects[slot].part[k]) ++stats.built;
    wl3_debug("combat_phase_hover: faction %d's %s copy built from movementIndicatorPrefab (no CombatMovementIndicator in it)",
              wl3_phase_slot_faction(slot), parts[k].label);
    return objects[slot].part[k] ? copy : NULL;
}
static void paint(int slot, int k, void *part, int owner) {
    wl3_ui_color colour;
    memset(&colour, 0, sizeof(colour));
    wl3_ui_player_color(owner, &colour);
    if (objects[slot].painted[k] && !memcmp(&colour, &objects[slot].colour[k], sizeof(colour))) {
        wl3_ui_paint_indicator_decals(part, owner);
        return;
    }
    wl3_ui_paint_indicator(part, owner);
    objects[slot].painted[k] = true;
    objects[slot].colour[k] = colour;
}
static bool yes(void *boxed) {
    bool *v = wl3_ui_unbox(boxed);
    return v && *v;
}
static int enabled_under(void *go, const char *ns, const char *type, bool behaviour, int *checked, size_t *found) {
    void *array = wl3_ui_components(go, ns, type);
    uint32_t root = array ? wl3_gc_handle(array, 0) : 0;
    size_t n = root ? F(size_t, array, 0x18) : 0;
    int on = 0;
    *checked = 0;
    *found = n;
    for (size_t i = 0; i < n && i < MAX_COUNTED; ++i) {
        void *c = F(void *, array, 0x20 + i * sizeof(void *));
        if (!c) continue;
        ++*checked;
        if (behaviour ? yes(wl3_ui_call(c, "get_isActiveAndEnabled", 0, NULL))
                      : (yes(wl3_ui_call(c, "get_enabled", 0, NULL)) &&
                         yes(wl3_ui_call(wl3_ui_call(c, "get_gameObject", 0, NULL), "get_activeInHierarchy", 0, NULL))))
            ++on;
    }
    if (root) wl3_gc_free(root);
    return on;
}
static void read_vector(void *t, const char *getter, float out[3]) {
    const float *v = t ? wl3_ui_unbox(wl3_ui_call(t, getter, 0, NULL)) : NULL;
    if (v) memcpy(out, v, 3 * sizeof(float));
}
static void log_first_show(int slot, int k, void *part, void *prefab) {
    float at[3] = {0.0f, 0.0f, 0.0f}, scale[3] = {0.0f, 0.0f, 0.0f};
    int layer = -1, renderers, decals, live_renderers, live_decals;
    size_t renderers_found, decals_found;
    const int *boxed_layer;
    void *t, *source_t;
    bool under_root;
    if (!wl3_debug_enabled()) return;
    t = transform_of(part);
    read_vector(t, "get_position", at);
    read_vector(t, "get_lossyScale", scale);
    if ((boxed_layer = wl3_ui_unbox(wl3_ui_call(part, "get_layer", 0, NULL))) != NULL) layer = *boxed_layer;
    source_t = transform_of(wl3_ui_get(prefab, parts[k].field));
    under_root = source_t && wl3_ui_call(source_t, "get_parent", 0, NULL) == transform_of(prefab);
    live_renderers = enabled_under(part, "UnityEngine", "Renderer", false, &renderers, &renderers_found);
    live_decals = enabled_under(part, "Decals", "inXileDecal", true, &decals, &decals_found);
    if (renderers_found > MAX_COUNTED || decals_found > MAX_COUNTED)
        wl3_debug("combat_phase_hover: faction %d's %s copy has %zu renderers and %zu decals; only the first %u of each are counted",
                  wl3_phase_slot_faction(slot), parts[k].label, renderers_found, decals_found, MAX_COUNTED);
    wl3_debug("combat_phase_hover: faction %d's %s copy shows at (%.2f, %.2f, %.2f), world scale (%.2f, %.2f, %.2f), layer %d; its source "
              "%s the prefab root's child; %d of %d renderers and %d of %d decals under it are enabled in active objects",
              wl3_phase_slot_faction(slot), parts[k].label, (double)at[0], (double)at[1], (double)at[2], (double)scale[0], (double)scale[1],
              (double)scale[2], layer, under_root ? "is" : "isn't", live_renderers, renderers, live_decals, decals);
}
static void hide_copy(int slot) {
    void *root = live(objects[slot].root);
    if (root) wl3_ui_active(root, 0);
}
static void show_copy(int slot, const wl3_hover_square *square, int k, uint32_t scene) {
    void *manager = wl3_ui_singleton("", "CombatPathManager"), *prefab = manager ? wl3_ui_get(manager, "movementIndicatorPrefab") : NULL;
    void *root = live(objects[slot].root), *part, *args[1];
    float at[3];
    if (!root && !prefab) {
        if (admit(&build_rate)) wl3_log("combat_phase_hover: faction %d's square isn't shown: no CombatPathManager.movementIndicatorPrefab", square->owner);
        wl3_hover_lost(&copies, slot);
        return;
    }
    if (!root && !(root = new_root(slot, manager, prefab, scene))) {
        if (admit(&build_rate)) wl3_log("combat_phase_hover: faction %d's square isn't shown: its copy could not be placed", square->owner);
        wl3_hover_lost(&copies, slot);
        return;
    }
    if (!(part = live(objects[slot].part[k]))) {
        wl3_ui_active(root, 0);
        if (!prefab || !(part = new_part(slot, root, prefab, k))) {
            wl3_hover_lost(&copies, slot);
            return;
        }
    }
    memcpy(at, square->pos, sizeof(at));
    args[0] = at;
    wl3_ui_call(transform_of(root), "set_position", 1, args);
    for (int other = 0; other < WL3_HOVER_PARTS; ++other) {
        void *off = other != k ? live(objects[slot].part[other]) : NULL;
        if (off) wl3_ui_active(off, 0);
    }
    wl3_ui_active(part, 1);
    wl3_ui_active(root, 1);
    if (!objects[slot].painted[k]) log_first_show(slot, k, part, prefab);
    paint(slot, k, part, square->owner);
    ++stats.shown;
}
static void hide_mask(unsigned mask) {
    for (int slot = 0; slot < WL3_PHASE_SLOTS; ++slot)
        if (mask & (1u << slot)) {
            hide_copy(slot);
            ++stats.hidden;
        }
}
static void draw(void *zone, const wl3_hover_square *square) {
    int slot = wl3_phase_slot(square->owner), k;
    uint32_t scene = scene_token();
    bool was;
    drop_if_stale(slot, scene);
    was = copies.shown[slot];
    count_for(zone);
    if ((k = wl3_hover_apply(&copies, (uintptr_t)zone, square, game_ms)) != WL3_HOVER_PART_NONE) {
        show_copy(slot, square, k, scene);
        return;
    }
    hide_copy(slot);
    if (was) ++stats.hidden;
}

/* ---- the host's relay ---- */
/* NOT_PLAYER, FORGED and OWN mean a peer sent what no peer of this build sends (the host relays a square to every guest
 * but its owner); the others are the ordinary races of a member's end or a phase's change. */
static void refused(void *zone, const wl3_hover_square *square, int sender_faction, wl3_hover_verdict verdict) {
    bool loud = verdict == WL3_HOVER_NOT_PLAYER || verdict == WL3_HOVER_FORGED || verdict == WL3_HOVER_OWN;
    if (zone && stats.zone == (uintptr_t)zone) ++stats.refused;
    if (!take(loud ? &info_rate : &race_rate, !loud)) return;
    if (loud)
        wl3_log("combat_phase_hover: faction %d's square (phase %u, seq %u, sender %d) refused: %s", square->owner, square->phase, square->seq,
                sender_faction, wl3_hover_verdict_name(verdict));
    else
        wl3_debug("combat_phase_hover: faction %d's square (phase %u, seq %u, sender %d) refused: %s", square->owner, square->phase,
                  square->seq, sender_faction, wl3_hover_verdict_name(verdict));
}
static void relay(void *connection, int sender_faction, const wl3_hover_square *square) {
    unsigned char wire[WL3_HOVER_WIRE_SIZE];
    void *zone = wl3_combat_phase_zone(square->zone_id);
    wl3_hover_verdict verdict = wl3_hover_host_judge(&relayed, zone ? wl3_combat_phase_view(zone, NULL) : NULL, sender_faction, square);
    if (zone) count_for(zone);
    if (verdict != WL3_HOVER_ACCEPT) {
        refused(zone, square, sender_faction, verdict);
        return;
    }
    if (wl3_hover_encode(wire, WL3_HOVER_KIND_SHOW, square) && wl3_netmsg_broadcast_to_clients(WL3_HOVER_SHOW, wire, sizeof(wire), connection) >= 0)
        ++stats.relayed;
    else if (admit(&info_rate))
        wl3_log("combat_phase_hover: faction %d's square could not be relayed", square->owner);
    if (square->owner != wl3_local_faction()) draw(zone, square);
    wl3_hover_record(&relayed, square);
}
static void on_request(void *connection, const unsigned char *payload, size_t length) {
    wl3_hover_square square;
    int sender_faction;
    if (!wl3_feature_active(&combat_phase_hover) || !is_host()) return;
    sender_faction = wl3_netmsg_sender_faction(connection);
    if (!wl3_hover_decode(payload, length, WL3_HOVER_KIND_REQUEST, &square)) {
        if (admit(&info_rate)) wl3_log("combat_phase_hover: a malformed square (%zu bytes) from faction %d was dropped", length, sender_faction);
        return;
    }
    relay(connection, sender_faction, &square);
}
static void on_show(void *connection, const unsigned char *payload, size_t length) {
    wl3_hover_square square;
    wl3_hover_verdict verdict;
    void *zone;
    if (!wl3_feature_active(&combat_phase_hover) || is_host() || wl3_netmsg_sender_faction(connection) != 0) return;
    if (!wl3_hover_decode(payload, length, WL3_HOVER_KIND_SHOW, &square)) {
        if (admit(&info_rate)) wl3_log("combat_phase_hover: a malformed relayed square (%zu bytes) was dropped", length);
        return;
    }
    zone = wl3_combat_phase_zone(square.zone_id);
    if (zone) count_for(zone);
    verdict = wl3_hover_peer_judge(&received, zone ? wl3_combat_phase_view(zone, NULL) : NULL, wl3_local_faction(), &square);
    if (verdict != WL3_HOVER_ACCEPT) {
        refused(zone, &square, 0, verdict);
        return;
    }
    draw(zone, &square);
    wl3_hover_record(&received, &square);
}

/* ---- this peer's own square ---- */
static void send_square(const wl3_hover_square *square, float interval) {
    unsigned char wire[WL3_HOVER_WIRE_SIZE];
    bool host = is_host();
    wl3_hover_sent(&sender, square, game_ms);
    ++stats.sent;
    if (announced_phase != square->phase) {
        announced_phase = square->phase;
        wl3_log("combat_phase_hover: phase %u: this player's square goes to %s as message 0x%X, at the base game's interval of %.3f s",
                square->phase, host ? "the guests" : "the host", host ? WL3_HOVER_SHOW : WL3_HOVER_REQUEST, (double)interval);
        if (!(interval * 1000.0f <= (float)WL3_HOVER_TICK_MAX_MS))
            wl3_log("combat_phase_hover: phase %u: that interval is longer than the %u ms the lease's margin allows for", square->phase,
                    WL3_HOVER_TICK_MAX_MS);
    }
    if (host) {
        relay(NULL, 0, square);
        return;
    }
    if (!wl3_hover_encode(wire, WL3_HOVER_KIND_REQUEST, square) || !wl3_netmsg_send_to_server(WL3_HOVER_REQUEST, wire, sizeof(wire))) {
        if (admit(&info_rate)) wl3_log("combat_phase_hover: phase %u: this player's square could not be sent", square->phase);
    }
}
/* Routed by the new selection this hide would go out as the base event, which the PREVIEW callers drop in the phase's
 * fight. */
static void send_hide_left_behind(float interval) {
    wl3_hover_square hide = sender.last;
    hide.shown = false;
    hide.seq = ++own_seq;
    send_square(&hide, interval);
}
static void read_pending(void *pending, wl3_hover_square *square) {
    memset(square, 0, sizeof(*square));
    memcpy(square->pos, (unsigned char *)pending + EVENT_POSITION, sizeof(square->pos));
    square->shape = F(int, pending, EVENT_SHAPE);
    square->shown = F(bool, pending, EVENT_SHOWN);
}
static bool dispose(void *manager) {
    void *args[1];
    args[0] = NULL;
    return wl3_ui_invoke_checked(set_pending_m, manager, args, NULL) && !F(void *, manager, PATH_PENDING);
}
static void tick(void *manager, const wl3_phase *view, uint32_t zone_id, wl3_hover_route route, int local) {
    uint32_t scene = 0;
    bool scene_read = false;
    for (int slot = 0; slot < WL3_PHASE_SLOTS; ++slot) {
        if (!objects[slot].root) continue;
        if (!scene_read) {
            scene = scene_token();
            scene_read = true;
        }
        drop_if_stale(slot, scene);
    }
    hide_mask(wl3_hover_expired(&copies, game_ms));
    wl3_hover_track(&sender, route, zone_id, game_ms);
    if (wl3_hover_heartbeat_due(&sender, view, zone_id, local, game_ms)) {
        wl3_hover_square again = sender.last;
        again.seq = ++own_seq;
        ++stats.beats;
        send_square(&again, interval_of(manager));
    }
}
static void (*send_original)(void *, const MethodInfo *);
static void send_detour(void *manager, const MethodInfo *m) {
    void *pending, *zone;
    const wl3_phase *view = NULL;
    uint32_t zone_id = 0;
    int local;
    wl3_hover_route route = WL3_HOVER_ROUTE_BASE;
    wl3_hover_square square;
    if (!manager || !wl3_feature_active(&combat_phase_hover)) {
        send_original(manager, m);
        return;
    }
    local = wl3_local_faction();
    advance_clock();
    pending = F(void *, manager, PATH_PENDING);
    if (pending || (sender.sent && sender.last.shown)) {
        zone = selected_zone();
        view = zone ? wl3_combat_phase_view(zone, &zone_id) : NULL;
        route = wl3_hover_route_for(view, local);
        if (route != WL3_HOVER_ROUTE_BASE) count_for(zone);
    }
    if (pending) {
        void *last_zone = wl3_combat_phase_zone(sender.last.zone_id);
        wl3_hover_action action;
        read_pending(pending, &square);
        action = wl3_hover_pending_action(&sender, view, zone_id, local, last_zone ? wl3_combat_phase_view(last_zone, NULL) : NULL, square.shown);
        if (action.hide_left_behind) send_hide_left_behind(interval_of(manager));
        if (action.route == WL3_HOVER_ROUTE_BASE || !dispose(manager)) {
            if (any_shown()) ++stats.base_while_shown;
            wl3_hover_withdraw(&sender);
            send_original(manager, m);
        } else {
            square.zone_id = zone_id;
            square.phase = view ? view->id : 0;
            square.owner = local;
            if (action.route == WL3_HOVER_ROUTE_SEND && wl3_hover_square_ok(&square)) {
                square.seq = ++own_seq;
                send_square(&square, interval_of(manager));
            } else {
                if (action.redirected) ++stats.redirected;
                else ++stats.dropped;
                wl3_hover_withdraw(&sender);
            }
        }
    }
    tick(manager, view, zone_id, route, local);
}

/* ---- combat_phase's triggers (every peer) ---- */
void wl3_combat_phase_hover_view(void *zone, const wl3_phase *view) {
    if (!wl3_feature_active(&combat_phase_hover) || !zone) return;
    hide_mask(wl3_hover_view_hides(&copies, (uintptr_t)zone, view));
    if (!wl3_phase_running(view)) log_counts(zone, "the phase ended");
}
void wl3_combat_phase_hover_forget(void *zone, uint32_t net_id) {
    if (!wl3_feature_active(&combat_phase_hover) || !zone) return;
    hide_mask(wl3_hover_forget(&copies, (uintptr_t)zone));
    wl3_hover_seen_forget(&relayed, net_id);
    wl3_hover_seen_forget(&received, net_id);
    wl3_hover_sender_forget(&sender, net_id);
    log_counts(zone, "the fight is cleaned up");
}

/* ---- site ---- */
/* CombatPathManager.SendPendingCombatMovementChangedEvent, VA 0x1810AC500: push rbx; sub rsp,20h; lea rbx,[rcx+120h];
 * mov rcx,[rbx]; test rcx,rcx; je; mov rax,[rcx]; xor edx,edx; mov r8,[rax+188h]; call [rax+180h] (PublishAndRelease). */
static const unsigned char send_expected[] = {0x40, 0x53, 0x48, 0x83, 0xec, 0x20, 0x48, 0x8d, 0x99, 0x20, 0x01, 0x00, 0x00,
                                              0x48, 0x8b, 0x0b, 0x48, 0x85, 0xc9, 0x74, 0x28, 0x48, 0x8b, 0x01, 0x33, 0xd2,
                                              0x4c, 0x8b, 0x80, 0x88, 0x01, 0x00, 0x00, 0xff, 0x90, 0x80, 0x01, 0x00, 0x00};
static const wl3_hook hover_hooks[] = {
    {{"combat_phase_hover.send", 0x10AC500, send_expected, NULL, sizeof(send_expected), NULL, 0}, 6, (void *)send_detour, &send_original}};
static const wl3_offset_check hover_offsets[] = {
    {"", "CombatPathManager", "timeBetweenSendingCombatMovementIndicatorEventsToOtherPlayer", PATH_INTERVAL},
    {"", "CombatPathManager", "pendingCombatMovementIndicatorChangedEvent", PATH_PENDING},
    {"", "GlobalEventInfo_CombatMovementIndicatorChanged", "<Position>k__BackingField", EVENT_POSITION},
    {"", "GlobalEventInfo_CombatMovementIndicatorChanged", "<Shape>k__BackingField", EVENT_SHAPE},
    {"", "GlobalEventInfo_CombatMovementIndicatorChanged", "<IsShown>k__BackingField", EVENT_SHOWN},
    {"", "Game", "currentState", GAME_STATE},
    {"", "Game", "<CurrentSceneName>k__BackingField", GAME_SCENE_NAME},
    {"InXile.Threading", "LifeCycleManager", "gameTimer", LCM_GAME_TIMER}};
static int hover_post(void) {
    Il2CppClass *object = wl3_class("UnityEngine", "Object");
    game_object_class = wl3_class("UnityEngine", "GameObject");
    lifecycle_class = wl3_class("InXile.Threading", "LifeCycleManager");
    set_pending_m = wl3_ui_method_rva(wl3_class("", "CombatPathManager"), "SetPendingCombatMovementIndicatorChanged", 0x10ACA30);
    instantiate_m = wl3_ui_method_rva(object, "Instantiate", 0x2544C10);
    destroy_m = wl3_ui_method_rva(object, "Destroy", 0x2543C60);
    go_ctor_m = wl3_ui_method_rva(game_object_class, ".ctor", 0x229A730);
    if (!game_object_class || !lifecycle_class || !set_pending_m || !instantiate_m || !destroy_m || !go_ctor_m) {
        wl3_log("combat_phase_hover post_init FAIL: method binding (set pending=%p instantiate=%p destroy=%p game object=%p "
                "LifeCycleManager=%p)",
                (void *)set_pending_m, (void *)instantiate_m, (void *)destroy_m, (void *)go_ctor_m, (void *)lifecycle_class);
        return 0;
    }
    if (!wl3_netmsg_register(WL3_HOVER_REQUEST, on_request, WL3_NETMSG_CLIENT_TO_HOST) ||
        !wl3_netmsg_register(WL3_HOVER_SHOW, on_show, WL3_NETMSG_HOST_TO_CLIENT))
        return 0;
    wl3_log("combat_phase_hover ready: during a shared player phase the acting players' squares travel as messages 0x%X/0x%X and "
            "show at once, each in its owner's colour",
            WL3_HOVER_REQUEST, WL3_HOVER_SHOW);
    return 1;
}
static const char *const hover_deps[] = {"combat_phase_3p", "netmsg_core", "ui_api"};
static wl3_feature combat_phase_hover = {"combat_phase_hover", WL3_REQUIRES_3P, NULL, 0, hover_hooks, WL3_COUNT(hover_hooks),
                                         hover_offsets, WL3_COUNT(hover_offsets), hover_post, hover_deps, WL3_COUNT(hover_deps), 0, 0};
WL3_REGISTER(combat_phase_hover);
