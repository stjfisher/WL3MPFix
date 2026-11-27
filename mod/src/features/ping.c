/* t32-ping: a map ping every player sees and hears, in every game (three players, two players, single player).
 *
 * Input (fix round 1, agents/t32-ping/DECISIONS.md D14-D17): hold Alt (left or right) and RIGHT-click the world.
 * InputManager.OnButtonDown (RVA 0xBD2280) and OnButtonUp (0xBD2DC0) are the game's handlers for Rewired's
 * RightClick action (67), called by InputEventManager.Update (re/out/t32_iem.c). When Alt is held and
 * wl3_ping_click_decide (ping_logic.c) says the click is a ping, the press is consumed (returns true: the game's
 * OnRightClickDown never runs, InputEventManager stops propagation and consumes the action) and the matching release
 * is consumed too, so neither the move/cancel of a short right click nor the hold-to-move/free-look of a long one
 * happens. In every other case (no Alt, over the HUD, not this window, ability/attack targeting, no world point,
 * world map, menus, conversations, cutscenes) the original handler runs untouched. No game action is bound to Alt
 * (live GameInput.GetBindingKeyCodes dump over every action, D1). Alt is "held" only when Unity's
 * Input.GetKey(LeftAlt|RightAlt) AND the OS (GetAsyncKeyState(VK_MENU)) agree, so an Alt key Unity missed releasing
 * after Alt+Tab cannot turn plain right clicks into pings. The ping point is CursorManager.raycastHit.point (+0xE8)
 * when didHit (+0x114): CursorManager.RunUpdate's own cursor ray-cast (Physics.Raycast(GetRay(), out raycastHit,
 * 150, currentMouseMask, Collide), re/out/t32_input.c), which leaves didHit false whenever the game's world cursor
 * is off (HUD, conversation window, cutscene, paused combat, precision strike, inspection, gamepad).
 * CursorManager.RunUpdate (0x92FD80) stays hooked for the per-frame tick (animation, handshake, stale-release guard).
 *
 * Network, by session mode (wl3_ping_session_mode):
 *  - MaxPlayers=3 build (NETMSG): 0x7EC0 request guest->host, 0x7EC1 show host->guests through mod/src/game/netmsg.h
 *    (every peer passed the lobby protocol check, protocol token ping:1, unchanged since round 1). The host
 *    authorises the request (transport sender faction == claimed owner, sane position, same scene, 3 pings / 3 s per
 *    player), assigns an id and relays it to every guest including the sender; every peer then shows it.
 *  - MaxPlayers=2 build (UNET): the same messages through UNET's public NetworkServer/NetworkClient.RegisterHandler
 *    (a native NetworkMessageDelegate) and NetworkConnection.SendBytes, but only between
 *    peers that proved they have the feature: a guest sends one HELLO (0x7EC2) to the host, flushed so it is the last
 *    frame of its packet (vanilla HandleReader logs "Unknown message ID" and drops the rest of a packet at an unknown
 *    id, re/out/t05-identity_transport.c; nothing after the HELLO is in that packet), at most twice per connection;
 *    the host answers with HELLO_ACK and from then on relays pings to that guest. A modded host never sends anything
 *    to a guest that did not say HELLO. Without a capable peer, pings are shown locally only.
 *  - Single player (LOCAL): the local marker and sound only.
 * Nothing is saved.
 *
 * Display on every peer (D9-D11): one-shot Wwise UI event Play_UI_MP_Chat_Message_Received on the camera object
 * exactly like the game's 2D sound path (GlobalEventListener.OnPlaySound, re/out/t32_sound.c; InXileScripts.
 * AudioEvent2D is NOT used because it publishes a networked GlobalEventInfo_PlaySound); the game's multiplayer
 * selection-circle decals (GlobalFx.remoteLeaderPcCircle centre + 3 expanding GlobalFx.remotePcCircle rings) in the
 * pinging player's colour (inXileDecal.SetMaterialProperty(_EmissionColor), as Mob.DoColorizeProjectionRenderer)
 * for 4 s; the player's name as floating text (FloatingTextManager.Print); a minimap marker
 * (MiniMapElement.AddMapMarker); an off-screen edge indicator (copy of OffscreenPOIIndicatorManager.entryPrefab).
 * Everything is runtime only (Unity also destroys the objects by itself after 5 s).
 */
#include "../game/fields.h"
#include "../game/netmsg.h"
#include "ui_api.h"
#include "ping_api.h"
#include "ping_logic.h"
#include "unet_public.h"
#include <math.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define PING_REQUEST_TYPE 0x7EC0u
#define PING_SHOW_TYPE 0x7EC1u
#define PING_HELLO_TYPE 0x7EC2u /* MaxPlayers=2 only: HELLO (guest->host) and HELLO_ACK (host->that guest) */
#define PING_REGISTER_CHECK_MS 1000u
#define KEY_LEFT_ALT 308        /* UnityEngine.KeyCode.LeftAlt (dump.cs) */
#define KEY_RIGHT_ALT 307       /* UnityEngine.KeyCode.RightAlt */
#define MOUSE_RIGHT 1           /* Input.GetMouseButton: 0 left, 1 right, 2 middle */
#define WIN_VK_MENU 0x12        /* either Alt key, GetAsyncKeyState */
#define INPUT_ATTACK_MODE 0x170 /* InputManager.isInAttackMode; isInPrecisionStrikeMode 0x171, isInTargetingMode 0x172 */
#define MOB_ACTIVE_ABILITY 0x258
/* UNET (dump.cs / il2cpp.h; checked by the offsets table) */
#define CHANNEL_PACKET_POSITION 0x18 /* ChannelBuffer.m_CurrentPacket (ChannelPacket, first field m_Position) */
#define CHANNEL_MAX_DELAY 0x50
/* Wwise event ids are FNV-1 32 of the lower-case event name (Wwise.Internal.Events, dump.cs). */
#define PING_SOUND_DEFAULT 1285499997u /* Play_UI_MP_Chat_Message_Received */
#define CURSOR_RAYCAST_HIT 0xE8
#define CURSOR_DID_HIT 0x114
#define CURSOR_MOUSE_MASK 0x9C
#define GAME_STATE 0x38
#define GAME_SCENE_NAME 0x50
#define CAMERA_SCRIPT 0x50
#define INPUT_SELECTED_PC 0x58
#define MAX_PINGS 9

static wl3_feature ping, ping_3p;
typedef struct { float x, y, z; } pv3;
typedef struct { pv3 origin, direction; } pray;
typedef struct { pv3 point, normal; uint32_t face; float distance; float uv[2]; int32_t collider; } phit;

typedef void (*runupdate_fn)(void *, const MethodInfo *);
static runupdate_fn runupdate_original;
typedef bool (*input_button_fn)(void *, int, const MethodInfo *); /* InputManager.OnButtonDown / OnButtonUp */
static input_button_fn button_down_original, button_up_original;
typedef int (*int_static_fn)(const MethodInfo *);
typedef bool (*button_fn)(int, const MethodInfo *);
typedef bool (*static_bool_fn)(const MethodInfo *);
typedef pv3 *(*mouse_position_fn)(pv3 *, const MethodInfo *);   /* Vector3 returned through a hidden pointer */
typedef bool (*clicked_on_app_fn)(float, float, int, const MethodInfo *);
typedef uint32_t (*post_event_fn)(uint32_t, void *, const MethodInfo *);
typedef void (*set_v3_fn)(void *, pv3, const MethodInfo *);
typedef void (*set_bool_fn)(void *, bool, const MethodInfo *);
typedef void *(*object_fn)(void *, const MethodInfo *);
typedef bool (*bool_fn)(void *, const MethodInfo *);
typedef short (*async_key_fn)(int);
static int_static_fn frame_count;
static button_fn get_key, mouse_button;
static static_bool_fn is_multiplayer_game;
static mouse_position_fn mouse_position;
static clicked_on_app_fn clicked_on_app;
static async_key_fn async_key_state;
static post_event_fn post_event;
static set_v3_fn set_local_scale;
static set_bool_fn set_active;
static object_fn component_game_object, game_object_transform;
static bool_fn in_world_map, combat_paused, in_cutscene, active_in_hierarchy, over_gui;
static const MethodInfo *m_frame, *m_key, *m_mouse_button, *m_multiplayer, *m_mouse_position, *m_clicked_on_app, *m_post, *m_scale,
    *m_active, *m_go, *m_transform, *m_world, *m_paused, *m_cutscene, *m_hierarchy, *m_over_gui, *m_button_down, *m_button_up;
static Il2CppClass *update_cache_class;
static const MethodInfo *m_instantiate, *m_go_ctor, *m_set_position, *m_set_local_position, *m_destroy_after,
    *m_destroy, *m_property_id, *m_decal_color, *m_print, *m_add_marker, *m_release_marker, *m_world_to_screen,
    *m_screen_ray, *m_raycast;
/* Off-screen edge indicator (a copy of OffscreenPOIIndicatorManager.entryPrefab positioned like its LateUpdate). */
static const MethodInfo *m_instantiate_plain, *m_move_to_layer, *m_anchor_min, *m_anchor_max, *m_anchored_position, *m_pivot,
    *m_local_rotation, *m_euler, *m_alpha, *m_screen_width, *m_screen_height, *m_ui_camera, *m_ui_instance,
    *m_root_distance, *m_screen_to_world, *m_alignment, *m_last_sibling, *m_graphic_color;
static Il2CppClass *game_object_class, *minimap_class, *conversation_class, *offscreen_class;

/* Visual style: GlobalFx prefab field names (agents/t32-ping/DECISIONS.md D5). */
static char center_field[48] = "remoteLeaderPcCircle", ring_field[48] = "remotePcCircle", minimap_sprite[48] = "worldPOISprite";
static float emission_gain = 1.0f; /* peak channel of the decals' _EmissionColor (wl3_ping_emission) */
static uint32_t sound_event = PING_SOUND_DEFAULT;
static int emission_id = -1;

typedef struct {
    int used, owner, minimap, name, parts;
    uint32_t id, scene, sound, root, center, rings[WL3_PING_RINGS], widget, edge;
    int ring_visible[WL3_PING_RINGS], edge_shown, edge_align;
    DWORD start;
    float pos[3];
    wl3_ui_color color;
} ping_slot;
static ping_slot slots[MAX_PINGS];
static wl3_ping_limiter local_limit, host_limit[3];
static uint32_t request_seq, host_ping_id, local_ping_id;
static int last_frame = -1, pending_inject;
static float inject_x, inject_y;
static wl3_ping_stats stats;
static wl3_ping_record recent[16];
static size_t recent_next;
/* Input: the release that belongs to a consumed Alt+right press is consumed as well. */
static int swallow_up, swallow_released_frames;
/* Local-test overrides (ping_debugcmd.c only; never set by release code): -1 = real input. */
static int debug_alt = -1, debug_buttons, debug_right_held;
static int simulate_vanilla; /* local test: behave like a peer without this feature (MaxPlayers=2 proof) */

static int faction_slot(int f) { return f == 0 ? 0 : f == 1 ? 1 : f == 232 ? 2 : -1; }
static bool unbox_bool(void *boxed) { void *v = wl3_ui_unbox(boxed); return v && *(bool *)v; }

/* ---- game state ---------------------------------------------------------------------------------------------- */
static void *game_instance(void) { return wl3_ui_singleton("", "Game"); }
static int in_gameplay(void) {
    void *game = game_instance();
    return game && WL3_FIELD(int, game, GAME_STATE) == 2 && !in_world_map(game, m_world);
}
static uint32_t scene_token(void) {
    void *game = game_instance();
    char name[160];
    if (!game || WL3_FIELD(int, game, GAME_STATE) != 2) return 0;
    wl3_ui_utf8(WL3_FIELD(void *, game, GAME_SCENE_NAME), name, sizeof(name));
    return name[0] ? wl3_ping_scene_token(name) : 0;
}
static void *main_camera(void) { return wl3_ui_get(wl3_ui_singleton("", "CameraManager"), "cameraScript"); }
/* NetworkUtils.get_IsMultiplayerGame (0x9475C0, re/out/t32_fr1.c): false in single player (no LobbyManager2, or
 * StartASinglePlayerGame with fewer than two players), else WastelandNetworkManager.client is connected. */
static int session_mode(void) {
    int mode;
    /* Gameplay first: get_IsMultiplayerGame goes through WastelandNetworkManager.GetInstance, which also runs
     * CheckNetworkTransport; only ask it where the game itself asks it all the time (main thread, gameplay). */
    if (simulate_vanilla || !in_gameplay()) return WL3_PING_MODE_OFF;
    mode = wl3_ping_session_mode(wl3_max_players(), is_multiplayer_game(m_multiplayer) != 0, 1);
    /* MaxPlayers=3 without its transport (ping_3p failed): netmsg_core drops 0x7EC0-0x7EC2 as reserved, so local only */
    return mode == WL3_PING_MODE_NETMSG && !wl3_feature_active(&ping_3p) ? WL3_PING_MODE_LOCAL : mode;
}

/* ---- display ------------------------------------------------------------------------------------------------- */
static void *new_game_object(const char *name) {
    void *go = wl3_object_new(game_object_class), *args[1];
    if (!go) return NULL;
    args[0] = wl3_string_new(name);
    return wl3_ui_invoke_checked(m_go_ctor, go, args, NULL) ? go : NULL;
}
static void color_decals(void *go, const wl3_ui_color *c) {
    void *array = wl3_ui_components(go, "Decals", "inXileDecal"), *args[2];
    uint32_t root = array ? wl3_gc_handle(array, 0) : 0;
    size_t i, n = array ? *(size_t *)((char *)array + 0x18) : 0;
    wl3_ui_color value;
    wl3_ping_emission(&c->r, emission_gain, &value.r);
    if (emission_id == -1) {
        void *name[1], *id;
        name[0] = wl3_string_new("_EmissionColor");
        id = wl3_ui_unbox(wl3_ui_invoke(m_property_id, NULL, name));
        if (id) emission_id = *(int *)id;
    }
    for (i = 0; root && emission_id != -1 && i < n && i < 16; ++i) {
        void *decal = *(void **)((char *)array + 0x20 + i * sizeof(void *));
        if (!decal) continue;
        args[0] = &emission_id; args[1] = &value;
        wl3_ui_invoke_checked(m_decal_color, decal, args, NULL);
    }
    if (root) wl3_gc_free(root);
}
static uint32_t spawn_part(void *prefab, void *parent_transform, const wl3_ui_color *c, int active) {
    void *args[2], *copy = NULL, *go;
    uint32_t handle;
    if (!prefab || !parent_transform) return 0;
    args[0] = prefab; args[1] = parent_transform;
    if (!wl3_ui_invoke_checked(m_instantiate, NULL, args, &copy) || !copy) return 0;
    go = copy; /* Instantiate(GameObject) returns the GameObject clone */
    handle = wl3_gc_handle(go, 0);
    if (!handle) return 0;
    {   pv3 zero = {0.0f, 0.0f, 0.0f};
        void *t = game_object_transform(go, m_transform), *a[1];
        a[0] = &zero;
        if (t) wl3_ui_invoke_checked(m_set_local_position, t, a, NULL); }
    color_decals(go, c);
    if (!active) set_active(go, false, m_active);
    return handle;
}
static void *global_fx_prefab(const char *field) {
    void *fx = wl3_ui_singleton("", "GlobalFx");
    return fx && field[0] && strcmp(field, "none") ? wl3_ui_get(fx, field) : NULL;
}
static int build_marker(ping_slot *s) {
    void *root = new_game_object("WL3MPFix Ping"), *t, *args[1];
    pv3 at = {s->pos[0], s->pos[1], s->pos[2]};
    float life = WL3_PING_DURATION + 1.0f;
    int k, parts = 0;
    if (!root || !(s->root = wl3_gc_handle(root, 0))) return 0;
    t = game_object_transform(root, m_transform);
    args[0] = &at;
    if (!t || !wl3_ui_invoke_checked(m_set_position, t, args, NULL)) return 0;
    /* Safety net: Unity destroys the marker even if this feature's tick stops (cutscene, scene change). */
    {   void *d[2]; d[0] = root; d[1] = &life; wl3_ui_invoke_checked(m_destroy_after, NULL, d, NULL); }
    if ((s->center = spawn_part(global_fx_prefab(center_field), t, &s->color, 1)) != 0) ++parts;
    for (k = 0; k < WL3_PING_RINGS; ++k)
        if ((s->rings[k] = spawn_part(global_fx_prefab(ring_field), t, &s->color, 0)) != 0) ++parts;
    return parts;
}
static int print_name(const ping_slot *s) {
    void *ftm = wl3_ui_singleton("InXile.UI", "FloatingTextManager"), *args[3];
    pv3 above = {s->pos[0], s->pos[1] + 2.0f, s->pos[2]};
    wl3_ui_color c = s->color;
    void *name = wl3_ui_display_name(s->owner);
    if (!ftm || !name) return 0;
    args[0] = &above; args[1] = name; args[2] = &c;
    return wl3_ui_invoke_checked(m_print, ftm, args, NULL);
}
static void *minimap_instance(void) { void *mm = NULL; return wl3_static_get(minimap_class, "instance", &mm) ? mm : NULL; }
static int add_minimap(ping_slot *s) {
    void *mm = minimap_instance(), *root = wl3_gc_target(s->root), *args[4], *widget = NULL;
    wl3_ui_color c = s->color;
    if (!mm || !root || !wl3_ui_get(mm, "levelInfo") || !wl3_ui_alive(mm)) return 0;
    args[0] = root; args[1] = wl3_ui_get(mm, minimap_sprite); args[2] = wl3_ui_display_name(s->owner); args[3] = &c;
    if (!args[1] || !wl3_ui_invoke_checked(m_add_marker, mm, args, &widget) || !widget) return 0;
    s->widget = wl3_gc_handle(widget, 0);
    return s->widget != 0;
}
static void remove_minimap(ping_slot *s) {
    void *mm = minimap_instance(), *widget = s->widget ? wl3_gc_target(s->widget) : NULL, *root = s->root ? wl3_gc_target(s->root) : NULL;
    if (mm && widget && root && wl3_ui_alive(mm) && wl3_ui_alive(widget) && wl3_ui_get(widget, "linkedObject") == root) {
        /* Released widgets are pooled and reused: only release it while it is still ours and still active
         * (MiniMapElement.DoCleanup/PopulateData may already have released it). */
        void *list = wl3_ui_get(mm, "activeObjects"), *args[1];
        args[0] = widget;
        if (list && unbox_bool(wl3_ui_call(list, "Remove", 1, args))) wl3_ui_invoke_checked(m_release_marker, mm, args, NULL);
    }
    if (s->widget) wl3_gc_free(s->widget);
    s->widget = 0;
}
static uint32_t play_sound(void) {
    /* GlobalEventListener.OnPlaySound 2D branch: requires WwiseGlobal.initialized, posts on the camera object. */
    void *wwise = wl3_ui_singleton("Wwise", "WwiseGlobal"), *camera = main_camera(), *go;
    bool initialized = false;
    if (!wwise || !wl3_ui_read(wwise, "initialized", &initialized) || !initialized || !camera) return 0;
    go = component_game_object(camera, m_go);
    return go ? post_event(sound_event, go, m_post) : 0;
}
/* Off-screen edge indicator. The game's own OffscreenPOIIndicatorManager only tracks POIs and the marked quest
 * objective, so the ping uses its own copy of the manager's entryPrefab, set up like GetOrCreateObject (0xF38E10:
 * Instantiate, SortingLayersUtil.MoveToLayer(Game), centred anchors, scale 1, last sibling) and positioned every
 * frame like LateUpdate (0xF39400): hidden while the point is on screen, otherwise clamped to a 54 px screen margin
 * along the line from the screen centre, the arrow rotated towards the point, the label placed on the inner side. */
static void *edge_instance(ping_slot *s) { return s->edge ? wl3_gc_target(s->edge) : NULL; }
static int create_edge(ping_slot *s) {
    void *manager = wl3_ui_singleton("InXile.UI.WL3", "OffscreenPOIIndicatorManager"), *prefab, *copy = NULL, *rect, *args[2], *icon, *go;
    float half[2] = {0.5f, 0.5f}, zero2[2] = {0.0f, 0.0f}, life = WL3_PING_DURATION + 1.0f, alpha = 0.0f;
    pv3 one = {1.0f, 1.0f, 1.0f};
    int layer = 1; /* SortingLayersUtil.SortingLayer.Game, as GetOrCreateObject */
    wl3_ui_color c = s->color;
    if (!manager || !(prefab = wl3_ui_get(manager, "entryPrefab"))) return 0;
    args[0] = prefab;
    if (!wl3_ui_invoke_checked(m_instantiate_plain, NULL, args, &copy) || !copy || !(s->edge = wl3_gc_handle(copy, 0))) return 0;
    go = component_game_object(copy, m_go);
    rect = go ? game_object_transform(go, m_transform) : NULL;
    if (!rect) return 0;
    args[0] = go; args[1] = &life; wl3_ui_invoke_checked(m_destroy_after, NULL, args, NULL); /* the UI layer survives scene loads */
    args[0] = rect; args[1] = &layer;
    if (!wl3_ui_invoke_checked(m_move_to_layer, NULL, args, NULL)) return 0;
    args[0] = half; wl3_ui_invoke_checked(m_anchor_min, rect, args, NULL); wl3_ui_invoke_checked(m_anchor_max, rect, args, NULL);
    args[0] = zero2; wl3_ui_invoke_checked(m_anchored_position, rect, args, NULL);
    set_local_scale(rect, one, m_scale);
    wl3_ui_invoke_checked(m_last_sibling, rect, NULL, NULL);
    wl3_ui_label(wl3_ui_get(copy, "label"), s->owner); /* player name in the player's colour */
    if ((icon = wl3_ui_get(copy, "iconImage")) != NULL) {
        void *marked = wl3_ui_get(copy, "markedSprite");
        if (marked) { args[0] = marked; wl3_ui_call(icon, "set_sprite", 1, args); }
        args[0] = &c; wl3_ui_invoke_checked(m_graphic_color, icon, args, NULL);
    }
    args[0] = &alpha; wl3_ui_invoke_checked(m_alpha, wl3_ui_get(copy, "canvasGroup"), args, NULL);
    s->edge_shown = 0; s->edge_align = 0;
    return 1;
}
static int screen_int(const MethodInfo *m) { void *v = wl3_ui_unbox(wl3_ui_invoke(m, NULL, NULL)); return v ? *(int *)v : 0; }
static void update_edge(ping_slot *s) {
    void *ind = edge_instance(s), *camera = main_camera(), *ui_camera, *ui, *args[2], *v, *container, *arrow;
    pv3 world = {s->pos[0], s->pos[1], s->pos[2]}, screen, at;
    float width, height, dx, dy, hx, hy, k, angle, alpha, distance = 0.0f;
    int show, align;
    if (!ind || !camera || !wl3_ui_alive(ind)) return;
    width = (float)screen_int(m_screen_width); height = (float)screen_int(m_screen_height);
    args[0] = &world;
    if (!(v = wl3_ui_unbox(wl3_ui_invoke(m_world_to_screen, camera, args))) || width < 200.0f || height < 200.0f) return;
    memcpy(&screen, v, sizeof(screen));
    show = !(screen.z > 0.0f && screen.x >= 0.0f && screen.y >= 0.0f && screen.x < width && screen.y < height);
    if (show != s->edge_shown) {
        alpha = show ? 1.0f : 0.0f;
        args[0] = &alpha; wl3_ui_invoke_checked(m_alpha, wl3_ui_get(ind, "canvasGroup"), args, NULL);
        s->edge_shown = show;
    }
    if (!show) return;
    if (screen.z <= 0.0f) { screen.x = width - screen.x; screen.y = height - screen.y; } /* behind the camera: mirror */
    dx = screen.x - width * 0.5f; dy = screen.y - height * 0.5f;
    if (fabsf(dx) < 1e-3f && fabsf(dy) < 1e-3f) dy = -1.0f;
    hx = width * 0.5f - 54.0f; hy = height * 0.5f - 54.0f;
    k = fminf(fabsf(dx) > 1e-3f ? hx / fabsf(dx) : 1e9f, fabsf(dy) > 1e-3f ? hy / fabsf(dy) : 1e9f);
    at.x = width * 0.5f + dx * k; at.y = height * 0.5f + dy * k;
    ui_camera = wl3_ui_invoke(m_ui_camera, NULL, NULL);
    ui = wl3_ui_invoke(m_ui_instance, NULL, NULL);
    if (!ui_camera || !ui || !(v = wl3_ui_unbox(wl3_ui_invoke(m_root_distance, ui, NULL)))) return;
    distance = *(float *)v;
    at.z = distance;
    args[0] = &at;
    if (!(v = wl3_ui_unbox(wl3_ui_invoke(m_screen_to_world, ui_camera, args)))) return;
    memcpy(&at, v, sizeof(at));
    if ((container = wl3_ui_get(ind, "containerTransform")) != NULL) { args[0] = &at; wl3_ui_invoke_checked(m_set_position, container, args, NULL); }
    /* 0 deg = pointing up, counter-clockwise (the manager's label rule: < 45 label below, < 135 right, < 225 above) */
    angle = atan2f(-dx, dy) * 57.29578f;
    if (angle < 0.0f) angle += 360.0f;
    if ((arrow = wl3_ui_get(ind, "arrowTransform")) != NULL) {
        float zero = 0.0f;
        void *e[3], *q;
        e[0] = &zero; e[1] = &zero; e[2] = &angle;
        if ((q = wl3_ui_unbox(wl3_ui_invoke(m_euler, NULL, e))) != NULL) { args[0] = q; wl3_ui_invoke_checked(m_local_rotation, arrow, args, NULL); }
    }
    align = angle < 45.0f ? 0x102 : angle < 135.0f ? 0x201 : angle < 225.0f ? 0x402 : angle < 315.0f ? 0x204 : 0x102;
    if (align != s->edge_align) {
        static const char *const pivots[] = {"pivotTop", "pivotLeft", "pivotBottom", "pivotRight"};
        static const char *const offsets_by_align[] = {"textOffsetBelow", "textOffsetRight", "textOffsetAbove", "textOffsetLeft"};
        int i = align == 0x102 ? 0 : align == 0x201 ? 1 : align == 0x402 ? 2 : 3;
        float pivot[2], offset[2];
        void *label_container = wl3_ui_get(ind, "labelContainerTransform"), *label = wl3_ui_get(ind, "label");
        if (label_container && wl3_static_get(offscreen_class, pivots[i], pivot) && wl3_static_get(offscreen_class, offsets_by_align[i], offset)) {
            args[0] = pivot; wl3_ui_invoke_checked(m_pivot, label_container, args, NULL);
            args[0] = offset; wl3_ui_invoke_checked(m_anchored_position, label_container, args, NULL);
        }
        if (label) { args[0] = &align; wl3_ui_invoke_checked(m_alignment, label, args, NULL); }
        s->edge_align = align;
    }
}
static void destroy_edge(ping_slot *s) {
    void *ind = edge_instance(s), *go, *args[1];
    if (ind && wl3_ui_alive(ind) && (go = component_game_object(ind, m_go)) != NULL) { args[0] = go; wl3_ui_invoke_checked(m_destroy, NULL, args, NULL); }
    if (s->edge) wl3_gc_free(s->edge);
    s->edge = 0;
}
static void release_slot(ping_slot *s, const char *why) {
    void *root = s->root ? wl3_gc_target(s->root) : NULL;
    int k;
    remove_minimap(s);
    destroy_edge(s);
    if (root && wl3_ui_alive(root)) { void *args[1]; args[0] = root; wl3_ui_invoke_checked(m_destroy, NULL, args, NULL); }
    if (s->center) wl3_gc_free(s->center);
    for (k = 0; k < WL3_PING_RINGS; ++k) if (s->rings[k]) wl3_gc_free(s->rings[k]);
    if (s->root) wl3_gc_free(s->root);
    wl3_debug("ping marker released id=%u owner=%d (%s)", s->id, s->owner, why);
    memset(s, 0, sizeof(*s));
    ++stats.expired;
}
/* single_player: the local party colour whatever the faction reads, no floating name (there is nobody to tell apart). */
static void show_ping(int owner, uint32_t id, const float pos[3], uint32_t scene, int single_player) {
    ping_slot *s = NULL;
    size_t i;
    int local = wl3_local_faction();
    if (!in_gameplay()) { ++stats.shows_dropped; return; }
    for (i = 0; i < MAX_PINGS && !s; ++i) if (!slots[i].used) s = &slots[i];
    if (!s) { /* evict the oldest */
        s = &slots[0];
        for (i = 1; i < MAX_PINGS; ++i) if (slots[i].start - s->start > 0x80000000u) s = &slots[i];
        release_slot(s, "evicted");
    }
    memset(s, 0, sizeof(*s));
    s->used = 1; s->owner = owner; s->id = id; s->scene = scene; s->start = GetTickCount();
    memcpy(s->pos, pos, sizeof(s->pos));
    if (single_player ? !wl3_ui_read(wl3_ui_singleton("InXile.UI.WL3", "UIColorManager"), "localPartyColor", &s->color)
                      : !wl3_ui_player_color(owner, &s->color)) s->color = (wl3_ui_color){1.0f, 1.0f, 1.0f, 1.0f};
    s->sound = play_sound();
    s->parts = build_marker(s);
    s->name = single_player ? 0 : print_name(s);
    s->minimap = add_minimap(s);
    if (!create_edge(s)) destroy_edge(s);
    ++stats.shown;
    if (s->sound) ++stats.sound_ok; else ++stats.sound_fail;
    if (s->parts) ++stats.markers;
    if (s->name) ++stats.names;
    if (s->minimap) ++stats.minimap;
    {   wl3_ping_record *r = &recent[recent_next++ % WL3_COUNT(recent)];
        r->owner = owner; r->id = id; memcpy(r->pos, pos, sizeof(r->pos)); r->sound = s->sound; r->marker_parts = s->parts;
        r->minimap = s->minimap; r->name = s->name; r->age_ms = s->start; }
    wl3_log("ping shown id=%u owner=%d local=%d pos=(%.2f,%.2f,%.2f) color=(%.2f,%.2f,%.2f) sound=%u(event %u) marker_parts=%d name=%d minimap=%d edge=%d",
        id, owner, local, (double)pos[0], (double)pos[1], (double)pos[2], (double)s->color.r, (double)s->color.g, (double)s->color.b,
        s->sound, sound_event, s->parts, s->name, s->minimap, s->edge != 0);
}
static void animate(void) {
    DWORD now = GetTickCount();
    uint32_t scene = 0;
    int gameplay = in_gameplay(), k;
    size_t i;
    for (i = 0; i < MAX_PINGS; ++i) {
        ping_slot *s = &slots[i];
        void *root, *go;
        float t, scale;
        int visible;
        if (!s->used) continue;
        if (!scene) scene = scene_token();
        t = (float)(now - s->start) / 1000.0f;
        root = s->root ? wl3_gc_target(s->root) : NULL;
        if (!gameplay || scene != s->scene || t >= WL3_PING_DURATION || !root || !wl3_ui_alive(root)) {
            release_slot(s, !gameplay || scene != s->scene ? "left scene" : "expired");
            continue;
        }
        if (s->center && (go = wl3_gc_target(s->center)) != NULL) {
            void *tr = game_object_transform(go, m_transform);
            wl3_ping_ring_state(t, -1, &scale, &visible);
            if (tr) set_local_scale(tr, (pv3){scale, scale, scale}, m_scale);
        }
        for (k = 0; k < WL3_PING_RINGS; ++k) {
            void *tr;
            if (!s->rings[k] || !(go = wl3_gc_target(s->rings[k]))) continue;
            wl3_ping_ring_state(t, k, &scale, &visible);
            if (visible != s->ring_visible[k]) {
                set_active(go, visible != 0, m_active);
                /* Re-enabling a decal re-registers it with the asset colour (t20, InstancedDecalBatch.AddDecal). */
                if (visible) color_decals(go, &s->color);
                s->ring_visible[k] = visible;
            }
            if (visible && (tr = game_object_transform(go, m_transform)) != NULL) set_local_scale(tr, (pv3){scale, scale, scale}, m_scale);
        }
        if (s->edge) { update_edge(s); if (s->edge_shown) ++stats.edge_frames; }
    }
    stats.active = 0;
    for (i = 0; i < MAX_PINGS; ++i) stats.active += slots[i].used;
}

/* ---- MaxPlayers=2 transport (UNET's public handler API) ---------------------------------------------------------- */
/* Only used in WL3_PING_MODE_UNET. netmsg_core's registry is absent in MaxPlayers=2, so pings use
 * UNET's own message API through unet_public.h. */
static void on_frame(void *conn, uint16_t type, wl3_up_from from, const unsigned char *payload, size_t len);
static wl3_up_endpoint endpoint = {
    .method_name = "WL3MPFix_PingReceive",
    .host_types = {(uint16_t)PING_REQUEST_TYPE, (uint16_t)PING_SHOW_TYPE, (uint16_t)PING_HELLO_TYPE}, .host_count = 3,
    .guest_types = {(uint16_t)PING_REQUEST_TYPE, (uint16_t)PING_SHOW_TYPE, (uint16_t)PING_HELLO_TYPE}, .guest_count = 3,
    .max_payload = WL3_PING_WIRE_LEN, .receive = on_frame};
static DWORD next_register_check;
static int unet_registered, unet_refused;
static wl3_ping_hello_state hello;                    /* guest side, per connection */
static uintptr_t hello_conn;                          /* comparison token, never dereferenced */
static int hello_conn_id = -1;
static wl3_up_peers capable;                          /* host side: guest connections that said HELLO */

static void prune_capable(void) {
    int ids[WL3_UP_PEERS], n = wl3_up_peers_prune(&capable, ids, WL3_UP_PEERS), k;
    for (k = 0; k < n && k < WL3_UP_PEERS; ++k) wl3_log("ping: capable guest connection %d left", ids[k]);
}
static int unet_send(void *conn, uint16_t type, const unsigned char *payload, size_t len, int isolate) {
    wl3_up_sent sent;
    int r = wl3_up_send(conn, type, payload, len, isolate, &sent);
    if (r == 1 && isolate && sent.channel) {
        int left = WL3_FIELD(int, sent.channel, CHANNEL_PACKET_POSITION);
        wl3_log("ping: isolated frame 0x%04X sent on reliable channel 0 (maxDelay %.3f): flushed=%d, bytes left in the packet buffer=%d%s",
            type, (double)WL3_FIELD(float, sent.channel, CHANNEL_MAX_DELAY), sent.flushed, left, left ? " (transport refused it; it stays queued)" : "");
    }
    return r;
}
static int show_to(void *conn, void *context) {
    if (wl3_up_peer_index(&capable, conn) < 0) { ++stats.unet_skipped_incapable; return 0; }
    return unet_send(conn, (uint16_t)PING_SHOW_TYPE, (const unsigned char *)context, WL3_PING_WIRE_LEN, 0) == 1;
}
static int unet_broadcast_show(const unsigned char wire[WL3_PING_WIRE_LEN]) {
    int sent = wl3_up_each_guest(show_to, (void *)wire);
    return sent < 0 ? 0 : sent;
}
/* Host: NetworkServer's handler table (shared by every connection); guest: the NetworkClient's. Re-checked because a
 * new NetworkClient (rejoin) or a restarted server starts with the vanilla table. */
static void unet_register(void) {
    wl3_up_reg_result r = wl3_up_register(&endpoint);
    const char *where = r.on_server ? "NetworkServer" : "NetworkClient";
    if (r.verdict == WL3_UP_REG_COLLISION) {
        unet_registered = 0;
        wl3_up_peers_clear(&capable);
        hello.capable = 0;
        wl3_log("ping: MaxPlayers=2 id 0x%04X already owned by another handler on %s; pings stay local from now on", r.collided, where);
        return;
    }
    if (r.verdict == WL3_UP_REG_FAILED) {
        unet_registered = 0;
        if (!unet_refused)
            wl3_log("ping: MaxPlayers=2 handlers 0x7EC0-0x7EC2 not registered on %s (RegisterHandler refused one); %s", where,
                r.on_server ? "a guest's ping frames for the missing id are lost" : "no HELLO");
        unet_refused = 1;
        return;
    }
    if (r.verdict == WL3_UP_REG_NONE || r.verdict == WL3_UP_REG_OFF) return;
    unet_registered = r.verdict == WL3_UP_REG_OK || r.verdict == WL3_UP_REG_ADDED;
    if (!unet_registered) return;
    unet_refused = 0;
    if (r.verdict == WL3_UP_REG_OK && !r.new_client) return;
    ++stats.unet_registrations;
    wl3_log("ping: MaxPlayers=2 handlers 0x7EC0-0x7EC2 registered on %s", where);
}
static void unet_unregister(void) {
    wl3_up_unregister(&endpoint);
    wl3_up_peers_clear(&capable);
    unet_registered = 0;
    memset(&hello, 0, sizeof(hello)); hello_conn = 0; hello_conn_id = -1;
}
static void send_hello(void *conn, DWORD now) {
    unsigned char wire[WL3_PING_WIRE_LEN];
    int local = wl3_local_faction(), r;
    if (!wl3_ping_encode_hello(wire, WL3_PING_KIND_HELLO, local == 1 || local == 232 ? local : 1)) return;
    r = unet_send(conn, (uint16_t)PING_HELLO_TYPE, wire, sizeof(wire), 1);
    if (r < 0) { ++stats.hello_deferred; return; } /* channel 0 busy: next frame */
    ++hello.attempts; hello.last = now;
    if (r) ++stats.hello_sent;
    wl3_log("ping: HELLO %d/%d to the host on connection %d (sent=%d); local faction %d", hello.attempts, WL3_PING_HELLO_MAX,
        wl3_up_connection_id(conn), r, local);
}
/* The host's HELLO_ACK and shows are plain frames: a guest without the three handlers would lose the rest of each such
 * packet. */
static void unet_tick(void) {
    DWORD now = GetTickCount();
    void *conn;
    if (!next_register_check || (int)(now - next_register_check) >= 0) {
        next_register_check = now + PING_REGISTER_CHECK_MS;
        unet_register();
        if (wl3_up_is_host()) prune_capable();
    }
    if (wl3_up_is_host() || !(conn = wl3_up_upstream())) return;
    if ((uintptr_t)conn != hello_conn || wl3_up_connection_id(conn) != hello_conn_id) {
        memset(&hello, 0, sizeof(hello));
        hello_conn = (uintptr_t)conn; hello_conn_id = wl3_up_connection_id(conn);
        hello.started = 1; hello.since = now;
    }
    if (unet_registered && wl3_ping_hello_due(&hello, now)) send_hello(conn, now);
}
/* ---- host authority -------------------------------------------------------------------------------------------- */
static void host_handle(int mode, int sender, int32_t claimed, uint32_t claimed_scene, const float pos[3], uint32_t seq) {
    unsigned char wire[WL3_PING_WIRE_LEN];
    uint32_t scene = scene_token(), id;
    int verdict = wl3_ping_host_check(sender, claimed, claimed_scene, scene, pos), relayed = 0;
    if (verdict == WL3_PING_OK &&
        !wl3_ping_rate_allow(&host_limit[faction_slot(sender)], GetTickCount(), sender == 0 ? WL3_PING_WINDOW_MS : WL3_PING_WINDOW_MS - WL3_PING_HOST_SLACK_MS))
        verdict = WL3_PING_RATE;
    if (verdict != WL3_PING_OK) {
        if (verdict > 0 && verdict < WL3_PING_VERDICTS) ++stats.host_refused[verdict];
        wl3_log("ping refused: %s (transport sender faction %d, claimed owner %d, seq %u, scene %08x/%08x, pos=(%.2f,%.2f,%.2f))",
            wl3_ping_verdict_name(verdict), sender, claimed, seq, claimed_scene, scene, (double)pos[0], (double)pos[1], (double)pos[2]);
        return;
    }
    id = ++host_ping_id;
    if (!wl3_ping_encode(wire, WL3_PING_KIND_SHOW, id, sender, scene, pos)) return;
    if (mode == WL3_PING_MODE_NETMSG) relayed = wl3_netmsg_broadcast_to_clients((uint16_t)PING_SHOW_TYPE, wire, sizeof(wire), NULL);
    else if (mode == WL3_PING_MODE_UNET) relayed = unet_broadcast_show(wire);
    ++stats.host_accepted;
    wl3_log("ping accepted id=%u owner=%d seq=%u relayed_to=%d (%s)", id, sender, seq, relayed,
        mode == WL3_PING_MODE_NETMSG ? "netmsg" : "MaxPlayers=2, capable guests only");
    show_ping(sender, id, pos, scene, 0);
}
static void request_from(int mode, int sender, const unsigned char *payload, size_t len) {
    uint32_t seq, scene;
    int32_t owner;
    float pos[3];
    if (wl3_local_faction() != 0) return;
    if (!wl3_ping_decode(payload, len, WL3_PING_KIND_REQUEST, &seq, &owner, &scene, pos)) {
        wl3_log("ping refused: malformed request len=%zu from sender faction %d", len, sender);
        return;
    }
    host_handle(mode, sender, owner, scene, pos, seq);
}
static void show_from_host(const unsigned char *payload, size_t len) {
    uint32_t id, scene, local_scene;
    int32_t owner;
    float pos[3];
    if (!wl3_ping_decode(payload, len, WL3_PING_KIND_SHOW, &id, &owner, &scene, pos) || !wl3_ping_player_faction(owner) || !wl3_ping_position_ok(pos)) {
        ++stats.shows_dropped;
        wl3_log("ping show dropped: malformed (len=%zu)", len);
        return;
    }
    local_scene = scene_token();
    if (scene != local_scene) {
        ++stats.shows_dropped;
        wl3_log("ping show dropped id=%u owner=%d: scene %08x, local %08x", id, owner, scene, local_scene);
        return;
    }
    ++stats.shows_received;
    show_ping(owner, id, pos, scene, 0);
}
/* netmsg (MaxPlayers=3) handlers */
static void on_request(void *connection, const unsigned char *payload, size_t len) {
    if (!wl3_feature_active(&ping) || session_mode() != WL3_PING_MODE_NETMSG) return;
    request_from(WL3_PING_MODE_NETMSG, wl3_netmsg_sender_faction(connection), payload, len);
}
static void on_show(void *connection, const unsigned char *payload, size_t len) {
    if (!wl3_feature_active(&ping)) return;
    if (wl3_netmsg_sender_faction(connection) != 0) { ++stats.shows_dropped; wl3_log("ping show dropped: not from the host"); return; }
    show_from_host(payload, len);
}
static void on_frame(void *conn, uint16_t type, wl3_up_from from, const unsigned char *payload, size_t len) {
    int mode;
    ++stats.unet_received;
    mode = wl3_feature_active(&ping) ? session_mode() : WL3_PING_MODE_OFF;
    if (len != WL3_PING_WIRE_LEN || !payload || mode != WL3_PING_MODE_UNET || from == WL3_UP_FROM_UNKNOWN) {
        ++stats.unet_dropped;
        wl3_log("ping: dropped MaxPlayers=2 message 0x%04X (len %zu, mode %d, role %d)", type, len, mode, (int)from);
        return;
    }
    if (type == PING_HELLO_TYPE) {
        uint32_t caps;
        int32_t owner;
        if (from == WL3_UP_FROM_GUEST && wl3_ping_decode_hello(payload, len, WL3_PING_KIND_HELLO, &caps, &owner)) {
            unsigned char ack[WL3_PING_WIRE_LEN];
            ++stats.hello_received;
            if (wl3_up_peer_add(&capable, conn) < 0) {
                wl3_log("ping: guest connection %d has the ping feature, but its HELLO couldn't be recorded (no free slot or GC handle): no HELLO_ACK, its pings stay local",
                    wl3_up_connection_id(conn));
                return;
            }
            if (wl3_ping_encode_hello(ack, WL3_PING_KIND_HELLO_ACK, 0) && unet_send(conn, (uint16_t)PING_HELLO_TYPE, ack, sizeof(ack), 0) == 1) ++stats.hello_acks_sent;
            wl3_log("ping: guest connection %d has the ping feature (caps %u, faction %d): HELLO_ACK sent, pings relayed to it from now on",
                wl3_up_connection_id(conn), caps, owner);
        } else if (from == WL3_UP_FROM_HOST && wl3_ping_decode_hello(payload, len, WL3_PING_KIND_HELLO_ACK, &caps, &owner)) {
            if (!hello.capable) wl3_log("ping: the host has the ping feature (caps %u): pings go through the host from now on", caps);
            hello.capable = 1;
            ++stats.hello_acks_received;
        } else {
            ++stats.unet_dropped;
            wl3_log("ping: unexpected handshake message (role %d)", (int)from);
        }
    } else if (type == PING_REQUEST_TYPE && from == WL3_UP_FROM_GUEST) {
        /* MaxPlayers=2 has exactly one guest: if the vanilla lobby reader cannot map the connection, it is faction 1. */
        int sender = wl3_faction_for_connection(conn);
        request_from(WL3_PING_MODE_UNET, sender < 0 ? 1 : sender, payload, len);
    } else if (type == PING_SHOW_TYPE && from == WL3_UP_FROM_HOST) {
        show_from_host(payload, len);
    } else {
        ++stats.unet_dropped;
        wl3_log("ping: dropped MaxPlayers=2 message 0x%04X from the wrong side (role %d)", type, (int)from);
    }
}

/* ---- local input ----------------------------------------------------------------------------------------------- */
static void local_ping(const float pos[3], const char *source) {
    unsigned char wire[WL3_PING_WIRE_LEN];
    int mode = session_mode(), local = wl3_local_faction(), ok = 0;
    uint32_t scene = scene_token();
    if (mode == WL3_PING_MODE_OFF || !scene) return;
    if (mode == WL3_PING_MODE_LOCAL || (mode == WL3_PING_MODE_UNET && local != 0 && !hello.capable)) {
        int owner = wl3_ping_player_faction(local) ? local : 0;
        if (!wl3_ping_rate_allow(&local_limit, GetTickCount(), WL3_PING_WINDOW_MS)) {
            ++stats.local_rate;
            wl3_log("ping not shown (%s): local rate limit, %d per %u ms", source, WL3_PING_BURST, WL3_PING_WINDOW_MS);
            return;
        }
        ++stats.local_only;
        wl3_log("ping input (%s) local only (%s) pos=(%.2f,%.2f,%.2f)", source, mode == WL3_PING_MODE_LOCAL ? "single player" : "the host has not answered the ping handshake",
            (double)pos[0], (double)pos[1], (double)pos[2]);
        show_ping(owner, 0x80000000u | ++local_ping_id, pos, scene, mode == WL3_PING_MODE_LOCAL);
        return;
    }
    if (!wl3_ping_player_faction(local)) return;
    if (local == 0) { wl3_log("ping input (%s) host pos=(%.2f,%.2f,%.2f)", source, (double)pos[0], (double)pos[1], (double)pos[2]); host_handle(mode, 0, 0, scene, pos, 0); return; }
    if (!wl3_ping_rate_allow(&local_limit, GetTickCount(), WL3_PING_WINDOW_MS)) {
        ++stats.local_rate;
        wl3_log("ping not sent (%s): local rate limit, %d per %u ms", source, WL3_PING_BURST, WL3_PING_WINDOW_MS);
        return;
    }
    if (!wl3_ping_encode(wire, WL3_PING_KIND_REQUEST, ++request_seq, local, scene, pos)) return;
    if (mode == WL3_PING_MODE_NETMSG) ok = wl3_netmsg_send_to_server((uint16_t)PING_REQUEST_TYPE, wire, sizeof(wire));
    else ok = unet_send(wl3_up_upstream(), (uint16_t)PING_REQUEST_TYPE, wire, sizeof(wire), 0) == 1;
    if (ok) ++stats.requests_sent; else ++stats.request_send_fail;
    wl3_log("ping request (%s) seq=%u owner=%d pos=(%.2f,%.2f,%.2f) sent=%d", source, request_seq, local, (double)pos[0], (double)pos[1], (double)pos[2], ok);
}
/* The world-cursor gate CursorManager.RunUpdate applies before its cursor ray-cast (re/out/t32_input.c): gameplay,
 * combat not paused, the selected PC not in a cutscene, no ConversationWindow showing. Used by the Alt+right
 * decision (with the freshness check below) and by the local-test injection. */
static int world_cursor_open(void) {
    void *input = wl3_ui_singleton("", "InputManager"), *pc, *window = NULL, *go;
    if (!in_gameplay() || !input || combat_paused(input, m_paused)) return 0;
    pc = WL3_FIELD(void *, input, INPUT_SELECTED_PC);
    if (pc && in_cutscene(pc, m_cutscene)) return 0;
    if (wl3_static_get(conversation_class, "Instance", &window) && window && wl3_ui_alive(window) &&
        (go = component_game_object(window, m_go)) != NULL && active_in_hierarchy(go, m_hierarchy)) return 0;
    return 1;
}
static int raycast_screen(void *cursor, float sx, float sy, float out[3]) {
    void *camera = main_camera(), *args[5], *boxed;
    pv3 screen = {sx, sy, 0.0f};
    pray ray;
    phit hit;
    float distance = 150.0f;
    int mask = WL3_FIELD(int, cursor, CURSOR_MOUSE_MASK), qti = 2; /* QueryTriggerInteraction.Collide, as RunUpdate */
    if (!camera) return 0;
    args[0] = &screen;
    boxed = wl3_ui_unbox(wl3_ui_invoke(m_screen_ray, camera, args));
    if (!boxed) return 0;
    memcpy(&ray, boxed, sizeof(ray));
    memset(&hit, 0, sizeof(hit));
    args[0] = &ray; args[1] = &hit; args[2] = &distance; args[3] = &mask; args[4] = &qti;
    if (!unbox_bool(wl3_ui_invoke(m_raycast, NULL, args))) return 0;
    out[0] = hit.point.x; out[1] = hit.point.y; out[2] = hit.point.z;
    return 1;
}
static void poll_injected(void *cursor) {
    float pos[3];
    if (!pending_inject) return;
    pending_inject = 0;
    ++stats.injected;
    if (!world_cursor_open()) { ++stats.gated; wl3_log("ping ignored (injected): world cursor gated (conversation, cutscene, pause or not gameplay)"); return; }
    if (!raycast_screen(cursor, inject_x, inject_y, pos)) { ++stats.no_ground; wl3_log("ping ignored (injected): nothing under screen (%.0f,%.0f)", (double)inject_x, (double)inject_y); return; }
    if (wl3_ping_position_ok(pos)) local_ping(pos, "injected");
}
static int alt_held(void) {
    if (debug_alt >= 0) return debug_alt;
    if (!get_key(KEY_LEFT_ALT, m_key) && !get_key(KEY_RIGHT_ALT, m_key)) return 0;
    return !async_key_state || (async_key_state(WIN_VK_MENU) & 0x8000) != 0;
}
static int targeting(void *input) {
    void *pc = WL3_FIELD(void *, input, INPUT_SELECTED_PC);
    return WL3_FIELD(bool, input, INPUT_ATTACK_MODE) || WL3_FIELD(bool, input, INPUT_ATTACK_MODE + 1) || WL3_FIELD(bool, input, INPUT_ATTACK_MODE + 2) ||
        (pc && WL3_FIELD(void *, pc, MOB_ACTIVE_ABILITY));
}
/* The vanilla right-click press filter (OnRightClickDown): ClickFilterHelper.IsClickedOnThisApp(Input.mousePosition,
 * UpdateCache.ScreenHeight). Called through the functions' entries, so local-test overrides apply. */
static int on_this_app(void) {
    pv3 at;
    int height = 0;
    if (!mouse_position(&at, m_mouse_position) || !wl3_static_get(update_cache_class, "ScreenHeight", &height)) return 0;
    return clicked_on_app(at.x, at.y, height, m_clicked_on_app) != 0;
}
static void *cursor_manager(void) { return wl3_ui_singleton("", "CursorManager"); }
/* 1 = this right press is a ping and is consumed; 0 = the game's handler runs unchanged. */
static int alt_right_press(void *input) {
    wl3_ping_click_in in;
    void *cursor;
    float pos[3];
    int d;
    memset(&in, 0, sizeof(in));
    in.action = WL3_PING_ACTION_RIGHT_CLICK;
    if (!(in.alt = alt_held())) return 0; /* plain right click: two key reads, then the original handler */
    in.mode = session_mode();
    if (in.mode != WL3_PING_MODE_OFF) {
        cursor = cursor_manager();
        in.gameplay = 1; /* session_mode is OFF outside gameplay (Game.currentState 2, not the world map) */
        in.over_gui = over_gui(input, m_over_gui);
        in.on_app = on_this_app();
        in.targeting = targeting(input);
        /* CursorManager's hit is only trusted when RunUpdate ray-cast it this frame or the previous one (it does not
         * run while InputManager.Update returns early, e.g. while a conversation starts: live run
         * 20261012-050740-056046 pinged a stale point there) and the world cursor is on. */
        in.did_hit = cursor && WL3_FIELD(bool, cursor, CURSOR_DID_HIT) && frame_count(m_frame) - last_frame <= 1 && world_cursor_open();
    } else cursor = NULL;
    d = wl3_ping_click_decide(&in);
    ++stats.alt_presses;
    if (d >= 0 && d < WL3_PING_CLICK_REASONS) ++stats.click_decisions[d];
    stats.last_decision = d;
    if (d != WL3_PING_CLICK_PING) {
        wl3_log("ping: Alt+right-click left to the game (%s)", wl3_ping_click_name(d));
        return 0;
    }
    memcpy(pos, (unsigned char *)cursor + CURSOR_RAYCAST_HIT, sizeof(pos)); /* RaycastHit.m_Point */
    if (!wl3_ping_position_ok(pos)) return 0;
    swallow_up = 1; swallow_released_frames = 0;
    ++stats.combos;
    local_ping(pos, "Alt+right-click");
    return 1;
}
/* InputManager.OnButtonDown (0xBD2280): every Rewired button press the InputEventManager dispatches to the game. */
static bool button_down_detour(void *self, int action, const MethodInfo *method) {
    if (action == WL3_PING_ACTION_RIGHT_CLICK && self && wl3_feature_active(&ping) && alt_right_press(self)) return true;
    return button_down_original(self, action, method);
}
/* InputManager.OnButtonUp (0xBD2DC0): the release of a consumed ping press never reaches OnRightClickUp. */
static bool button_up_detour(void *self, int action, const MethodInfo *method) {
    if (action == WL3_PING_ACTION_RIGHT_CLICK && swallow_up) {
        swallow_up = 0;
        ++stats.releases_swallowed;
        return true;
    }
    return button_up_original(self, action, method);
}
static int right_button_held(void) { return debug_buttons ? debug_right_held : mouse_button(MOUSE_RIGHT, m_mouse_button) != 0; }
static void runupdate_detour(void *self, const MethodInfo *method) {
    int frame, mode;
    runupdate_original(self, method);
    if (!wl3_feature_active(&ping) || !self) return;
    frame = frame_count(m_frame);
    if (frame == last_frame) return; /* Refresh/OnAttackComplete call RunUpdate again in the same frame */
    last_frame = frame;
    ++stats.polls;
    stats.cursor_did_hit = WL3_FIELD(bool, self, CURSOR_DID_HIT);
    if (stats.cursor_did_hit) ++stats.cursor_hit_frames;
    /* A consumed press whose release another handler took (or that never came) must not eat a later release. */
    if (swallow_up) {
        if (right_button_held()) swallow_released_frames = 0;
        else if (++swallow_released_frames > 2) { swallow_up = 0; ++stats.swallow_expired; wl3_log("ping: the consumed right press's release never reached InputManager; guard cleared"); }
    }
    animate();
    mode = session_mode();
    stats.mode = mode;
    if (mode == WL3_PING_MODE_UNET) unet_tick();
    poll_injected(self);
}

/* ---- local-test API (ping_debugcmd.c) --------------------------------------------------------------------------- */
int wl3_ping_debug_inject_screen(float sx, float sy) {
    if (!wl3_feature_active(&ping) || !isfinite(sx) || !isfinite(sy)) return 0;
    inject_x = sx; inject_y = sy; pending_inject = 1;
    return 1;
}
int wl3_ping_debug_world_to_screen(const float world[3], float out[3]) {
    void *camera = main_camera(), *args[1], *v;
    pv3 w = {world[0], world[1], world[2]};
    if (!wl3_feature_active(&ping) || !camera) return 0;
    args[0] = &w;
    v = wl3_ui_unbox(wl3_ui_invoke(m_world_to_screen, camera, args));
    if (!v) return 0;
    memcpy(out, v, 3 * sizeof(float));
    return 1;
}
int wl3_ping_debug_forge(int owner, const float pos[3], int count) {
    unsigned char wire[WL3_PING_WIRE_LEN];
    int i, sent = 0;
    if (!wl3_feature_active(&ping) || wl3_local_faction() == 0 || count < 1 || count > 20) return -1;
    for (i = 0; i < count; ++i) {
        if (!wl3_ping_encode(wire, WL3_PING_KIND_REQUEST, ++request_seq, owner, scene_token(), pos)) return -1;
        sent += session_mode() == WL3_PING_MODE_UNET ? unet_send(wl3_up_upstream(), (uint16_t)PING_REQUEST_TYPE, wire, sizeof(wire), 0) == 1
                                                     : wl3_netmsg_send_to_server((uint16_t)PING_REQUEST_TYPE, wire, sizeof(wire));
    }
    wl3_log("ping debug: sent %d raw request(s) claiming owner %d (local %d)", sent, owner, wl3_local_faction());
    return sent;
}
void wl3_ping_debug_stats(wl3_ping_stats *out) {
    stats.swallow_pending = swallow_up;
    stats.hello_attempts = hello.attempts; stats.host_capable = hello.capable;
    stats.capable_guests = wl3_up_peers_count(&capable);
    stats.simulate_vanilla = simulate_vanilla; stats.debug_alt = debug_alt;
    stats.alt_now = alt_held();
    *out = stats;
}
size_t wl3_ping_debug_recent(wl3_ping_record *out, size_t max) {
    size_t n = 0, i, total = recent_next < WL3_COUNT(recent) ? recent_next : WL3_COUNT(recent);
    DWORD now = GetTickCount();
    for (i = 0; i < total && n < max; ++i) {
        wl3_ping_record r = recent[(recent_next - 1 - i) % WL3_COUNT(recent)];
        r.age_ms = now - r.age_ms;
        out[n++] = r;
    }
    return n;
}
int wl3_ping_debug_parts(wl3_ping_part_fn fn, void *context) {
    ping_slot *newest = NULL;
    size_t i;
    int k, n = 0;
    void *o;
    if (!wl3_feature_active(&ping) || !fn) return 0;
    for (i = 0; i < MAX_PINGS; ++i) if (slots[i].used && (!newest || slots[i].start - newest->start < 0x80000000u)) newest = &slots[i];
    if (!newest) return 0;
    if (newest->root && (o = wl3_gc_target(newest->root)) != NULL) { fn("root", o, context); ++n; }
    if (newest->center && (o = wl3_gc_target(newest->center)) != NULL) { fn("center", o, context); ++n; }
    for (k = 0; k < WL3_PING_RINGS; ++k) if (newest->rings[k] && (o = wl3_gc_target(newest->rings[k])) != NULL) { fn("ring", o, context); ++n; }
    if (newest->widget && (o = wl3_gc_target(newest->widget)) != NULL) { fn("minimap", o, context); ++n; }
    if (newest->edge && (o = wl3_gc_target(newest->edge)) != NULL) { fn("edge", o, context); ++n; }
    return n;
}
/* Probe only: spawn one candidate visual at a world point for 6 s ("move" = a copy of InputManager's click-to-move
 * indicator prefab with its particles played; otherwise a GlobalFx field name). Returns the root GameObject. */
void *wl3_ping_debug_spawn(const char *what, const float pos[3], float scale) {
    void *prefab, *copy = NULL, *args[2], *go, *t;
    pv3 at = {pos[0], pos[1], pos[2]}, s = {scale, scale, scale};
    float life = 6.0f;
    wl3_ui_color c = {0.90f, 0.65f, 0.27f, 1.0f};
    if (!wl3_feature_active(&ping)) return NULL;
    prefab = !strcmp(what, "move") ? wl3_ui_get(wl3_ui_singleton("", "InputManager"), "movementIndicatorPrefab") : global_fx_prefab(what);
    if (!prefab) return NULL;
    args[0] = prefab;
    if (!wl3_ui_invoke_checked(m_instantiate_plain, NULL, args, &copy) || !copy) return NULL;
    go = copy;
    t = game_object_transform(go, m_transform);
    args[0] = &at; wl3_ui_invoke_checked(m_set_position, t, args, NULL);
    set_local_scale(t, s, m_scale);
    set_active(go, true, m_active);
    args[0] = go; args[1] = &life; wl3_ui_invoke_checked(m_destroy_after, NULL, args, NULL);
    if (!strcmp(what, "move")) {
        void *systems = wl3_ui_components(go, "UnityEngine", "ParticleSystem");
        size_t i, n = systems ? *(size_t *)((char *)systems + 0x18) : 0;
        bool with_children = true;
        for (i = 0; i < n && i < 8; ++i) { void *ps = *(void **)((char *)systems + 0x20 + i * sizeof(void *)); args[0] = &with_children; if (ps) wl3_ui_call(ps, "Play", 1, args); }
    } else color_decals(go, &c);
    wl3_log("ping debug: spawned %s at (%.2f,%.2f,%.2f) scale %.2f", what, (double)pos[0], (double)pos[1], (double)pos[2], (double)scale);
    return go;
}
uint32_t wl3_ping_debug_play(uint32_t event) {
    uint32_t saved = sound_event, id;
    if (!wl3_feature_active(&ping)) return 0;
    sound_event = event; id = play_sound(); sound_event = saved;
    wl3_log("ping debug: posted Wwise event %u -> playing id %u", event, id);
    return id;
}
int wl3_ping_debug_set(const char *key, const char *value) {
    char *end;
    if (!key || !value || strlen(value) >= sizeof(center_field)) return 0;
    if (!strcmp(key, "center")) strcpy_s(center_field, sizeof(center_field), value);
    else if (!strcmp(key, "ring")) strcpy_s(ring_field, sizeof(ring_field), value);
    else if (!strcmp(key, "sprite")) strcpy_s(minimap_sprite, sizeof(minimap_sprite), value);
    else if (!strcmp(key, "sound")) { unsigned long v = strtoul(value, &end, 10); if (*end || !v) return 0; sound_event = (uint32_t)v; }
    else if (!strcmp(key, "gain")) { double v = strtod(value, &end); if (*end || !(v > 0.0 && v <= 8.0)) return 0; emission_gain = (float)v; }
    else return 0;
    wl3_log("ping debug set center=%s ring=%s sprite=%s sound=%u gain=%.2f", center_field, ring_field, minimap_sprite, sound_event, (double)emission_gain);
    return 1;
}

/* Local-test input overrides: alt -1 = real keys, 0/1 forced; buttons 1 = right-button state comes from
 * wl3_ping_debug_button instead of Unity (the test windows never get real mouse input). */
void wl3_ping_debug_input(int alt, int buttons) {
    debug_alt = alt < 0 ? -1 : alt != 0;
    if (buttons >= 0) { debug_buttons = buttons != 0; if (!debug_buttons) debug_right_held = 0; }
    wl3_log("ping debug: input override alt=%d synthetic buttons=%d", debug_alt, debug_buttons);
}
/* Calls InputManager.OnButtonDown/OnButtonUp through their (hooked) entries with the InputManager singleton, as
 * InputEventManager.Update does for a real press. Returns the handler's result (0/1) or -1. */
int wl3_ping_debug_button(int action, int down) {
    void *input = wl3_ui_singleton("", "InputManager");
    input_button_fn entry = (input_button_fn)wl3_rva(down ? 0xBD2280 : 0xBD2DC0);
    if (!input || !entry) return -1;
    if (action == WL3_PING_ACTION_RIGHT_CLICK) debug_right_held = down != 0;
    return entry(input, action, down ? m_button_down : m_button_up) ? 1 : 0;
}
void wl3_ping_debug_right_held(int held) { debug_buttons = 1; debug_right_held = held != 0; }
/* Local test: behave like a peer without the feature (no handlers, no HELLO, Alt+right-click left to the game). */
void wl3_ping_debug_simulate_vanilla(int on) {
    simulate_vanilla = 0;
    if (on && wl3_max_players() < 3) unet_unregister();
    simulate_vanilla = on != 0;
    wl3_log("ping debug: simulate a peer without the ping feature = %d", simulate_vanilla);
}

/* ---- feature ----------------------------------------------------------------------------------------------------- */
/* RVA 0x92FD80 CursorManager$$RunUpdate (mod/tools/hookgen.py --expect 26; only alias is itself). Stolen 8 bytes:
 * 40 55 push rbp | 57 push rdi | 48 8d 6c 24 b1 lea rbp,[rsp-0x4f]; the guard continues through
 * sub rsp,0xa8 | cmp byte [rip+0x3257c6a],0 (method-init flag 0x183B87A00) | mov rdi,rcx | jne. The 16-byte guard
 * matched twice in the image (test_verify strict scan), the 26-byte one is unique. No RIP operand is stolen. */
static const unsigned char runupdate_expected[] = {0x40,0x55,0x57,0x48,0x8d,0x6c,0x24,0xb1,0x48,0x81,0xec,0xa8,0x00,0x00,0x00,0x80,0x3d,0x6a,0x7c,0x25,0x03,0x00,0x48,0x8b,0xf9,0x75};
static const unsigned char runupdate_mask[] = {1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1};
/* Fix round 1 (mod/tools/hookgen.py and scratchpad t32_guards.py: each guard is unique over every executable section,
 * each address has exactly one method alias; no RIP-relative operand is stolen):
 * RVA 0xBD2280 InputManager$$OnButtonDown(int action): stolen 5 bytes 48 89 5c 24 10 mov [rsp+0x10],rbx; the guard
 * continues 57 push rdi | 48 83 ec 60 sub rsp,0x60 | 80 3d 93 f7 00 03 .. cmp byte [rip+0x300f793],0 (method-init flag).
 * RVA 0xBD2DC0 InputManager$$OnButtonUp(int action): stolen 5 bytes 48 89 5c 24 08 mov [rsp+8],rbx; the guard continues
 * 57 push rdi | 48 81 ec b0 00 00 00 sub rsp,0xb0 | 8b fa mov edi,edx | 45 (xor r8d,r8d). */
static const unsigned char button_down_expected[] = {0x48,0x89,0x5c,0x24,0x10,0x57,0x48,0x83,0xec,0x60,0x80,0x3d,0x93,0xf7,0x00,0x03};
static const unsigned char button_up_expected[] = {0x48,0x89,0x5c,0x24,0x08,0x57,0x48,0x81,0xec,0xb0,0x00,0x00,0x00,0x8b,0xfa,0x45};
static const wl3_hook hooks[] = {
    {{"CursorManager$$RunUpdate (ping tick)", 0x92FD80, runupdate_expected, runupdate_mask, sizeof(runupdate_expected), NULL, 0},
     8, (void *)runupdate_detour, &runupdate_original},
    {{"InputManager$$OnButtonDown (ping Alt+right press)", 0xBD2280, button_down_expected, NULL, sizeof(button_down_expected), NULL, 0},
     5, (void *)button_down_detour, &button_down_original},
    {{"InputManager$$OnButtonUp (ping Alt+right release)", 0xBD2DC0, button_up_expected, NULL, sizeof(button_up_expected), NULL, 0},
     5, (void *)button_up_detour, &button_up_original}
};
static const wl3_offset_check offsets[] = {
    {"", "CursorManager", "raycastHit", CURSOR_RAYCAST_HIT},
    {"", "CursorManager", "didHit", CURSOR_DID_HIT},
    {"", "CursorManager", "currentMouseMask", CURSOR_MOUSE_MASK},
    {"", "Game", "currentState", GAME_STATE},
    {"", "Game", "<CurrentSceneName>k__BackingField", GAME_SCENE_NAME},
    {"", "CameraManager", "cameraScript", CAMERA_SCRIPT},
    {"", "InputManager", "currentSelectedPc", INPUT_SELECTED_PC},
    {"", "InputManager", "isInAttackMode", INPUT_ATTACK_MODE},
    {"", "InputManager", "isInPrecisionStrikeMode", INPUT_ATTACK_MODE + 1},
    {"", "InputManager", "isInTargetingMode", INPUT_ATTACK_MODE + 2},
    {"", "Mob", "activeAbility", MOB_ACTIVE_ABILITY},
    {"UnityEngine.Networking", "ChannelBuffer", "m_CurrentPacket", CHANNEL_PACKET_POSITION},
    {"UnityEngine.Networking", "ChannelBuffer", "maxDelay", CHANNEL_MAX_DELAY}
};
static const MethodInfo *exact(const char *ns, const char *klass, const char *name, DWORD rva) {
    const MethodInfo *m = wl3_ui_method_rva(wl3_class(ns, klass), name, rva);
    if (!m) wl3_log("ping missing %s.%s at RVA 0x%X", klass, name, (unsigned)rva);
    return m;
}
#define DIRECT(var, type, method_var, ns, klass, name, rva) \
    do { method_var = exact(ns, klass, name, rva); var = (type)wl3_method_pointer(method_var); if (!var) return 0; } while (0)
#define INVOKED(method_var, ns, klass, name, rva) do { method_var = exact(ns, klass, name, rva); if (!method_var) return 0; } while (0)
static int ping_post_unet(void) {
    if (!wl3_up_init(&endpoint)) { wl3_log("ping: MaxPlayers=2 transport unavailable (UNET metadata)"); return 0; }
    return 1;
}
static int ping_post(void) {
    game_object_class = wl3_class("UnityEngine", "GameObject");
    minimap_class = wl3_class("InXile.UI.WL3", "MiniMapElement");
    conversation_class = wl3_class("InXile.UI.WL3", "ConversationWindow");
    offscreen_class = wl3_class("InXile.UI.WL3", "OffscreenPOIIndicatorManager");
    if (!game_object_class || !minimap_class || !conversation_class || !offscreen_class) { wl3_log("ping missing classes"); return 0; }
    DIRECT(frame_count, int_static_fn, m_frame, "UnityEngine", "Time", "get_frameCount", 0x299A4F0);
    DIRECT(get_key, button_fn, m_key, "UnityEngine", "Input", "GetKey", 0x2B66620);                     /* GetKey(KeyCode) */
    DIRECT(mouse_button, button_fn, m_mouse_button, "UnityEngine", "Input", "GetMouseButton", 0x2B66720);
    DIRECT(mouse_position, mouse_position_fn, m_mouse_position, "UnityEngine", "Input", "get_mousePosition", 0x2B66A60);
    DIRECT(clicked_on_app, clicked_on_app_fn, m_clicked_on_app, "", "ClickFilterHelper", "IsClickedOnThisApp", 0x101B980);
    DIRECT(is_multiplayer_game, static_bool_fn, m_multiplayer, "", "NetworkUtils", "get_IsMultiplayerGame", 0x9475C0);
    DIRECT(over_gui, bool_fn, m_over_gui, "", "InputManager", "IsOverGui", 0xBCFF10);
    INVOKED(m_button_down, "", "InputManager", "OnButtonDown", 0xBD2280);
    INVOKED(m_button_up, "", "InputManager", "OnButtonUp", 0xBD2DC0);
    if (!(update_cache_class = wl3_class("", "UpdateCache"))) { wl3_log("ping missing UpdateCache"); return 0; }
    /* Alt+Tab can leave Unity's Alt "held"; the OS key state is the second opinion (user32 is loaded by Unity). */
    {   HMODULE user32 = GetModuleHandleW(L"user32.dll");
        async_key_state = user32 ? (async_key_fn)(void *)GetProcAddress(user32, "GetAsyncKeyState") : NULL;
        if (!async_key_state) wl3_log("ping: GetAsyncKeyState unavailable, Alt from Unity's key state only"); }
    DIRECT(post_event, post_event_fn, m_post, "", "AkSoundEngine", "PostEvent", 0x14DAC60);
    DIRECT(set_local_scale, set_v3_fn, m_scale, "UnityEngine", "Transform", "set_localScale", 0x299F7B0);
    DIRECT(set_active, set_bool_fn, m_active, "UnityEngine", "GameObject", "SetActive", 0x229A400);
    DIRECT(component_game_object, object_fn, m_go, "UnityEngine", "Component", "get_gameObject", 0x23E8330);
    DIRECT(game_object_transform, object_fn, m_transform, "UnityEngine", "GameObject", "get_transform", 0x229AA60);
    DIRECT(in_world_map, bool_fn, m_world, "", "Game", "IsInWorldMap", 0x9EE310);
    DIRECT(combat_paused, bool_fn, m_paused, "", "InputManager", "IsCombatPaused", 0xBCFBB0);
    DIRECT(in_cutscene, bool_fn, m_cutscene, "", "Mob", "get_IsInCutscene", 0x836C30);
    DIRECT(active_in_hierarchy, bool_fn, m_hierarchy, "UnityEngine", "GameObject", "get_activeInHierarchy", 0x229A7C0);
    INVOKED(m_instantiate, "UnityEngine", "Object", "Instantiate", 0x2544C10);       /* Instantiate(Object, Transform) */
    INVOKED(m_go_ctor, "UnityEngine", "GameObject", ".ctor", 0x229A730);              /* GameObject(string) */
    INVOKED(m_set_position, "UnityEngine", "Transform", "set_position", 0x299F900);
    INVOKED(m_set_local_position, "UnityEngine", "Transform", "set_localPosition", 0x299F670);
    INVOKED(m_destroy_after, "UnityEngine", "Object", "Destroy", 0x2543C10);         /* Destroy(Object, float) */
    INVOKED(m_destroy, "UnityEngine", "Object", "Destroy", 0x2543C60);               /* Destroy(Object) */
    INVOKED(m_property_id, "UnityEngine", "Shader", "PropertyToID", 0x248B5C0);
    INVOKED(m_decal_color, "Decals", "inXileDecal", "SetMaterialProperty", 0x1109CD0); /* (int, Color) */
    INVOKED(m_print, "InXile.UI", "FloatingTextManager", "Print", 0xE6E980);           /* (Vector3, string, Color) */
    INVOKED(m_add_marker, "InXile.UI.WL3", "MiniMapElement", "AddMapMarker", 0xC89900); /* (GameObject, Sprite, string, Color) */
    INVOKED(m_release_marker, "InXile.UI.WL3", "MiniMapElement", "ReleaseObject", 0xC8EB10);
    INVOKED(m_world_to_screen, "UnityEngine", "Camera", "WorldToScreenPoint", 0x23E40A0);
    INVOKED(m_screen_ray, "UnityEngine", "Camera", "ScreenPointToRay", 0x23E3040);    /* (Vector3) */
    INVOKED(m_raycast, "UnityEngine", "Physics", "Raycast", 0x2B163D0);              /* (Ray, out RaycastHit, float, int, QTI) */
    INVOKED(m_instantiate_plain, "UnityEngine", "Object", "Instantiate", 0x2544300); /* Instantiate(Object) */
    INVOKED(m_move_to_layer, "InXile.UI.WL3", "SortingLayersUtil", "MoveToLayer", 0xB9EA80);
    INVOKED(m_anchor_min, "UnityEngine", "RectTransform", "set_anchorMin", 0x2550AF0);
    INVOKED(m_anchor_max, "UnityEngine", "RectTransform", "set_anchorMax", 0x2550A60);
    INVOKED(m_anchored_position, "UnityEngine", "RectTransform", "set_anchoredPosition", 0x2550C80);
    INVOKED(m_pivot, "UnityEngine", "RectTransform", "set_pivot", 0x2551280);
    INVOKED(m_local_rotation, "UnityEngine", "Transform", "set_localRotation", 0x299F710);
    INVOKED(m_euler, "UnityEngine", "Quaternion", "Euler", 0x254BF10);             /* Euler(float, float, float) */
    INVOKED(m_alpha, "UnityEngine", "CanvasGroup", "set_alpha", 0x2B50260);
    INVOKED(m_screen_width, "UnityEngine", "Screen", "get_width", 0x2488670);
    INVOKED(m_screen_height, "UnityEngine", "Screen", "get_height", 0x2488610);
    INVOKED(m_ui_camera, "InXile.UI", "UIManager", "get_Camera", 0x9721B0);
    INVOKED(m_ui_instance, "InXile.UI", "UIManager", "get_Instance", 0x972700);
    INVOKED(m_root_distance, "InXile.UI", "UIManager", "get_RootDistance", 0x972A80);
    INVOKED(m_screen_to_world, "UnityEngine", "Camera", "ScreenToWorldPoint", 0x23E33F0); /* (Vector3) */
    INVOKED(m_alignment, "TMPro", "TMP_Text", "set_alignment", 0x1236480);
    INVOKED(m_last_sibling, "UnityEngine", "Transform", "SetAsLastSibling", 0x299DA70);
    m_graphic_color = wl3_method(wl3_class("UnityEngine.UI", "Graphic"), "set_color", 1); /* virtual; Image does not override */
    if (!m_graphic_color) { wl3_log("ping missing Graphic.set_color"); return 0; }
    if (!ping_post_unet()) return 0;
    wl3_log("ping ready: Alt+right-click world ping (InputManager.OnButtonDown/OnButtonUp), MaxPlayers=%d: %s, %d per %u ms, sound event %u",
        wl3_max_players(), wl3_max_players() >= 3 ? "netmsg 0x7EC0/0x7EC1 (feature ping_3p)" : "UNET handlers 0x7EC0-0x7EC2 with HELLO handshake",
        WL3_PING_BURST, WL3_PING_WINDOW_MS, sound_event);
    return 1;
}
static const char *const deps[] = {"ui_api"};
/* No WL3_REQUIRES_3P since fix round 1: MaxPlayers=2 and single player get the ping too (D18-D20). */
static wl3_feature ping = {"ping", 0, NULL, 0, hooks, WL3_COUNT(hooks), offsets, WL3_COUNT(offsets), ping_post, deps, WL3_COUNT(deps), 0, 0};
WL3_REGISTER(ping);
/* The three-player transport is its own WL3_REQUIRES_3P feature so the lobby protocol fingerprint
 * (game/protocol.c: schema tokens + production 3P feature names) still tells a build with the ping from one
 * without it; netmsg registration must happen before netmsg_core seals its table (first dispatch). */
static int ping_3p_post(void) {
    return wl3_netmsg_register((uint16_t)PING_REQUEST_TYPE, on_request, WL3_NETMSG_CLIENT_TO_HOST) &&
        wl3_netmsg_register((uint16_t)PING_SHOW_TYPE, on_show, WL3_NETMSG_HOST_TO_CLIENT);
}
static const char *const deps_3p[] = {"ping", "netmsg_core"};
static wl3_feature ping_3p = {"ping_3p", WL3_REQUIRES_3P, NULL, 0, NULL, 0, NULL, 0, ping_3p_post, deps_3p, WL3_COUNT(deps_3p), 0, 0};
WL3_REGISTER(ping_3p);
