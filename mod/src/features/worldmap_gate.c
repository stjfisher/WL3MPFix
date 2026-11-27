/* worldmap_gate (t62-worldmap-save): the world-map rover no longer locks when the HOST has no living character.
 *
 * Field report (session 8, rc13, owner = host): "Got stuck on world map after saving, wheel continually spinning,
 * couldn't move rover. Did a regular save, but still had to load". Logs and saves: agents/t62-worldmap-save/REPORT.md.
 * The host's only ranger (Ajax, faction 0) and guest A's (Alexandra, 1) were at 0 HP after the yy_worms_ambush world-map
 * encounter; only guest B's Nova (232) was alive. Both world-map saves (Quicksave 1, Colorado) show exactly that.
 *
 * Vanilla mechanism (re/out/t62_save_flow.c, t62_worldmap_move.c, t13-integration_fix1_world_confirm.c; disassembly):
 *  - Game.IsAnyHostPcAlive (RVA 0x9EDBB0) = "some Game.pcs entry has faction(+0x164)==0 and mobState(+0x10C)==Alive".
 *    Its only callers are three WorldMapManager handlers (re/xrefs.py; no metadata/reflection use):
 *  - WorldMapManager.OnWindowHidden (0xD47630): on the server, in the world map, once no window is open, tail-jumps to
 *    HandlePlayerCanMove_Server(IsAnyHostPcAlive()).
 *  - WorldMapManager.OnMobDied (0xD46E00): a PC died in the world map and !IsAnyHostPcAlive -> HandlePlayerCanMove(false).
 *  - WorldMapManager.OnMobHitpointsChanged (0xD46F40): a PC's HP changed and IsAnyHostPcAlive -> HandlePlayerCanMove(true).
 *  - HandlePlayerCanMove_Server (0xD46470) is the only sender of RpcHandleCanMove (string-literal xrefs), which sets the rover
 *    NavMeshAgent.enabled on every peer; RpcSetDestination (0xD49520) silently returns while the agent is disabled. Only a
 *    scene load re-enables it (WorldMapPlayerMarker.OnSceneLoadedAndReady 0xD49490 -> Behaviour.set_enabled(true)).
 *  So with no living host-owned PC, closing ANY window on the host (inventory, pause menu, the save window...) locks the
 *  rover for all three players, reloading only helps until the next window closes, and the rest of the party (guest PCs)
 *  is ignored. In vanilla single player every PC is faction 0, so the test means "any party member alive"; in 2- and
 *  3-player co-op it wrongly ignores the guests' characters. The mod's 1-ranger-per-player parties make it likely.
 *
 * Fix: the three call sites call party_alive() instead, which answers "is any PLAYER-owned character
 * (wl3_is_player_faction: 0/1, and 232 with MaxPlayers=3) alive". It calls the original IsAnyHostPcAlive first, so its exact
 * behaviour (including exceptions) is kept, and its answer is only widened: vanilla true implies a living faction-0 PC, so
 * the result never goes from true to false. Single player is unchanged (every PC is faction 0). A total party wipe still
 * blocks movement as before. The call sites are patched rather than the function's prologue because the harness-only
 * own_debugcmd already hooks that prologue (a second hook there would be refused as overlapping). Host-side only (every
 * caller acts on the server); no wire, save or fingerprint change; active for every player count as a vanilla co-op bug
 * fix (lcm_bound_fix precedent).
 * Diagnostics: a log line whenever the vanilla answer would have locked the rover, and every multiplayer RpcHandleCanMove
 * broadcast that changes the rover's movement state (observer hook on HandlePlayerCanMove_Server, no behaviour change).
 * Byte mismatch: the framework installs none of the four sites (all-or-nothing) and logs; the game keeps vanilla behaviour. */
#include "../game/fields.h"
#include "../game/players.h"
#include <stdbool.h>

static wl3_feature worldmap_gate;
typedef bool (*alive_fn)(void *, const MethodInfo *);
typedef void (*canmove_fn)(void *, bool, const MethodInfo *);
typedef bool (*static_bool_fn)(const MethodInfo *);
static alive_fn alive_original;
static canmove_fn canmove_original;
static static_bool_fn is_multiplayer;
static const MethodInfo *m_multiplayer;
static Il2CppClass *(*object_class)(void *);
static Il2CppClass *checked_list_class;

/* dump/il2cpp.h + dump.cs: Game.pcs 0x78 (List<Pc>), Mob.<mobState>k__BackingField 0x10C (Mob.MobState Alive=0),
 * Mob.faction 0x164; List<T>._items 0x10 / _size 0x18 (checked per concrete class below); Il2CppArray length 0x18,
 * first element 0x20 (as own_runtime.c). */
#define GAME_PCS 0x78
#define MOB_STATE 0x10C
#define LIST_ITEMS 0x10
#define LIST_SIZE 0x18
#define ARRAY_LENGTH 0x18
#define ARRAY_FIRST 0x20
#define MAX_SCAN 64

typedef struct { int total, alive[3], other_alive; } living;
static int slot_of(int faction) { return faction == WL3_FACTION_HOST ? 0 : faction == WL3_FACTION_GUEST_A ? 1 : faction == WL3_FACTION_GUEST_B ? 2 : -1; }
static bool scan_party(void *game, living *c) {
    void *list, *items; int size, i; Il2CppClass *klass;
    c->total = c->alive[0] = c->alive[1] = c->alive[2] = c->other_alive = 0;
    if (!game || !object_class) return false;
    list = WL3_FIELD(void *, game, GAME_PCS);
    if (!list) return false;
    klass = object_class(list);
    if (!klass) return false;
    if (klass != checked_list_class) {
        if (wl3_field_offset(klass, "_items") != LIST_ITEMS || wl3_field_offset(klass, "_size") != LIST_SIZE) return false;
        checked_list_class = klass;
    }
    items = WL3_FIELD(void *, list, LIST_ITEMS); size = WL3_FIELD(int, list, LIST_SIZE);
    if (!items || size < 0 || size > MAX_SCAN || (size_t)size > WL3_FIELD(size_t, items, ARRAY_LENGTH)) return false;
    for (i = 0; i < size; ++i) {
        void *pc = WL3_FIELD(void *, items, ARRAY_FIRST + (size_t)i * 8);
        int faction, slot;
        if (!pc) continue;
        ++c->total;
        if (WL3_FIELD(unsigned char, pc, MOB_STATE) != 0) continue;
        faction = WL3_FIELD(int, pc, WL3_MOB_FACTION);
        slot = slot_of(faction);
        if (slot >= 0 && wl3_is_player_faction(faction)) ++c->alive[slot]; else ++c->other_alive;
    }
    return true;
}
static int living_players(const living *c) { return c->alive[0] + c->alive[1] + c->alive[2]; }

/* Main thread only (Unity event handlers). Log once per distinct situation, never per call. */
static int last_note = -1, last_counts = -1, scan_failed_logged;
static bool party_alive(void *game, const MethodInfo *method) {
    bool vanilla = alive_original(game, method), result;
    living c; int note, counts;
    if (!wl3_feature_active(&worldmap_gate)) return vanilla;
    if (!scan_party(game, &c)) {
        if (!scan_failed_logged) { scan_failed_logged = 1; wl3_log("worldmap_gate: party scan unavailable; vanilla rover gate kept (living host PC required)"); }
        return vanilla;
    }
    result = vanilla || living_players(&c) > 0;
    note = vanilla ? 0 : result ? 1 : 2;
    counts = c.alive[0] | c.alive[1] << 8 | c.alive[2] << 16;
    /* Guests evaluate OnMobHitpointsChanged/OnMobDied too but never act (the callers check IsServer): log on the host only. */
    if (wl3_local_faction() == WL3_FACTION_HOST && (note != last_note || (note && counts != last_counts))) {
        if (note == 1)
            wl3_log("worldmap_gate: no living host character; vanilla would lock the rover for everyone. Allowed: living player characters host=%d guestA=%d guestB=%d (party %d)",
                    c.alive[0], c.alive[1], c.alive[2], c.total);
        else if (note == 2)
            wl3_log("worldmap_gate: no living player character (party %d); rover movement stays blocked as in vanilla", c.total);
        else if (last_note > 0)
            wl3_log("worldmap_gate: a host character is alive again (host=%d guestA=%d guestB=%d); vanilla gate agrees", c.alive[0], c.alive[1], c.alive[2]);
        last_note = note; last_counts = counts;
    }
    return result;
}

/* Observer: HandlePlayerCanMove_Server is the only RpcHandleCanMove sender. Log multiplayer changes of the broadcast
 * state (single player sends false for every window shown, by design, and is not logged). */
static void *last_manager;
static int last_can_move = -1;
static void canmove_detour(void *manager, bool can_move, const MethodInfo *method) {
    canmove_original(manager, can_move, method);
    if (!wl3_feature_active(&worldmap_gate)) return;
    if (manager != last_manager) { last_manager = manager; last_can_move = -1; }
    if (last_can_move == (int)can_move || (last_can_move < 0 && can_move)) { last_can_move = can_move; return; }
    if (!is_multiplayer(m_multiplayer)) { last_can_move = can_move; return; }
    last_can_move = can_move;
    wl3_log("worldmap_gate: host broadcast RpcHandleCanMove(%s): world-map rover movement %s for every player",
            can_move ? "true" : "false", can_move ? "re-enabled" : "DISABLED");
}

static int post(void) {
    const MethodInfo *alive = wl3_method(wl3_class("", "Game"), "IsAnyHostPcAlive", 0);
    object_class = (Il2CppClass *(*)(void *))wl3_il2cpp_export("il2cpp_object_get_class");
    /* The patched calls target RVA 0x9EDBB0 (rel32 operands in the signatures below); call it the same way. */
    alive_original = (alive_fn)wl3_rva(0x9EDBB0);
    m_multiplayer = wl3_method(wl3_class("", "NetworkUtils"), "get_IsMultiplayerGame", 0);
    is_multiplayer = (static_bool_fn)wl3_method_pointer(m_multiplayer);
    /* dump.cs: NetworkUtils.get_IsMultiplayerGame RVA 0x9475C0 (static, no arguments). */
    if (!object_class || !alive_original || wl3_method_pointer(alive) != (void *)alive_original ||
        !is_multiplayer || is_multiplayer != (static_bool_fn)wl3_rva(0x9475C0)) {
        wl3_log("worldmap_gate: runtime method check FAIL");
        return 0;
    }
    wl3_log("worldmap_gate ready: the world-map rover moves while any player's character is alive (vanilla required a living host character)");
    return 1;
}

/* Call sites of Game.IsAnyHostPcAlive (re/xrefs.py; disassembly via re/disasm.py, each signature unique in the image):
 *  WorldMapManager.OnMobDied            D46F00: 33 d2 xor edx,edx | e8 call 9EDBB0 | 84 c0 test al,al | 75 18 jne
 *  WorldMapManager.OnMobHitpointsChanged D47040: 33 d2 | e8 call 9EDBB0 | 84 c0 | 74 18 je
 *  WorldMapManager.OnWindowHidden       D47705: 33 d2 | e8 call 9EDBB0 | 45 33 c0 xor r8d,r8d | 0f b6 d0 movzx edx,al
 * Each rel32 call becomes a call through a near thunk to party_alive (same rcx/rdx arguments, bool in al). */
static const unsigned char died_expected[] = {0x33,0xd2,0xe8,0xa9,0x6c,0xca,0xff,0x84,0xc0,0x75,0x18};
static const unsigned char hp_expected[] = {0x33,0xd2,0xe8,0x69,0x6b,0xca,0xff,0x84,0xc0,0x74,0x18};
static const unsigned char hidden_expected[] = {0x33,0xd2,0xe8,0xa4,0x64,0xca,0xff,0x45,0x33,0xc0,0x0f,0xb6,0xd0};
static const wl3_fixup call_fix[] = {{3, 7, WL3_REL32}};
static const wl3_patch patches[] = {
    {{"WorldMapManager.OnMobDied: party-wide living check", 0xD46F00, died_expected, NULL, sizeof(died_expected), call_fix, 1}, 2, 5, WL3_CALL, NULL, 0, (void *)party_alive},
    {{"WorldMapManager.OnMobHitpointsChanged: party-wide living check", 0xD47040, hp_expected, NULL, sizeof(hp_expected), call_fix, 1}, 2, 5, WL3_CALL, NULL, 0, (void *)party_alive},
    {{"WorldMapManager.OnWindowHidden: party-wide living check", 0xD47705, hidden_expected, NULL, sizeof(hidden_expected), call_fix, 1}, 2, 5, WL3_CALL, NULL, 0, (void *)party_alive},
};
/* python mod/tools/hookgen.py 'WorldMapManager$$HandlePlayerCanMove_Server' --min 5 --expect 32 (1 alias; 16 bytes were
 * not unique, 32 are): D46470  48 89 5c 24 08  mov [rsp+8],rbx ; rest is signature only. */
static const unsigned char canmove_expected[] = {0x48,0x89,0x5c,0x24,0x08,0x48,0x89,0x74,0x24,0x10,0x57,0x48,0x83,0xec,0x30,0x80,
                                                 0x3d,0x28,0xc4,0xe9,0x02,0x00,0x0f,0xb6,0xf2,0x48,0x8b,0xd9,0x75,0x12,0x8b,0x0d};
static const wl3_hook hooks[] = {
    {{"WorldMapManager.HandlePlayerCanMove_Server observer", 0xD46470, canmove_expected, NULL, sizeof(canmove_expected), NULL, 0},
     5, (void *)canmove_detour, &canmove_original},
};
static const wl3_offset_check offsets[] = {
    {"", "Game", "pcs", GAME_PCS},
    {"", "Mob", "<mobState>k__BackingField", MOB_STATE},
    {"", "Mob", "faction", WL3_MOB_FACTION},
};
static wl3_feature worldmap_gate = {"worldmap_gate", 0, patches, WL3_COUNT(patches), hooks, WL3_COUNT(hooks), offsets, WL3_COUNT(offsets), post, NULL, 0, 0, 0};
WL3_REGISTER(worldmap_gate);
