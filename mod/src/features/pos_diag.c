/* t25-pos-desync: release-safe field diagnostic for party/position desyncs. Logging only, no behaviour change.
 *
 * InXileScripts.GetPartyWithinRangeFromPc (RVA 0xB42A60; only direct caller AIBehaviour_Base.CommandInteract
 * +0x903, i.e. every peer running a conversation interaction RPC) logs the misleading Unity error
 * "GetPartyWithinRangeFromPc - Cannot find Pc object in local or remote squad list" both when the PC is in
 * neither Game list (GetPartyFromPc returned null) and when no member of its party is within range of the
 * interactable (re/out/t11-scripts_participant_callers.c:1734-1789). Field test 3 hit the second case on guest B:
 * guest A's PC was stale/far on B. This wrapper calls the original and, when the result is null or empty,
 * writes one bounded info line with the PC's runtime id, net id, owner faction, this peer's view of its position,
 * the origin, horizontal distance vs range and which Game list holds it, so a future field log shows the exact
 * failure. Rate-limited (one line per 2 s, 64 per process). Active with 2 and 3 players: it only logs.
 */
#include "../game/fields.h"
#include "ui_api.h"
#include <math.h>
#include <stdbool.h>

typedef struct { float x, y, z; } diag_vec3;
typedef Il2CppObject *(*range_fn)(Il2CppObject *, diag_vec3, float, bool, const MethodInfo *);
static range_fn range_original;
static wl3_feature pos_diag;
static unsigned emitted;
static DWORD last_tick;

static int list_has(void *list, void *pc) {
    int i, n = list ? wl3_ui_count(list) : 0;
    for (i = 0; i < n && i < 64; ++i) if (wl3_ui_item(list, i) == pc) return 1;
    return 0;
}
static void report(Il2CppObject *pc, diag_vec3 origin, float range_sqr, bool include_combat, Il2CppObject *result) {
    void *game = wl3_ui_singleton("", "Game"), *transform, *value, *net;
    float p[3] = {NAN, NAN, NAN}, dx, dz;
    int faction = -1, runtime = -1, count = result ? WL3_FIELD(int, result, 0x18) : -1;
    const char *list = "none";
    bool combat = false;
    DWORD now = GetTickCount();
    if (emitted >= 64 || (emitted && now - last_tick < 2000)) return;
    ++emitted; last_tick = now;
    if (!pc) { wl3_log("pos_diag party-in-range miss: null pc local=%d", wl3_local_faction()); return; }
    faction = WL3_FIELD(int, pc, WL3_MOB_FACTION);
    runtime = WL3_FIELD(int, pc, 0x360);
    transform = wl3_ui_call(pc, "get_transform", 0, NULL);
    value = transform ? wl3_ui_unbox(wl3_ui_call(transform, "get_position", 0, NULL)) : NULL;
    if (value) { p[0] = ((float *)value)[0]; p[1] = ((float *)value)[1]; p[2] = ((float *)value)[2]; }
    net = wl3_ui_unbox(wl3_ui_call(pc, "get_netId", 0, NULL));
    value = wl3_ui_unbox(wl3_ui_call(pc, "get_isInCombat", 0, NULL));
    if (value) combat = *(bool *)value;
    if (game && list_has(wl3_ui_get(game, "localParty"), pc)) list = "local";
    else if (game && list_has(wl3_ui_get(game, "remoteParty"), pc)) list = "remote";
    dx = p[0] - origin.x; dz = p[2] - origin.z;
    wl3_log("pos_diag party-in-range %s: pc runtime=%d net=%u owner=%d local=%d list=%s pos=(%.2f,%.2f,%.2f) origin=(%.2f,%.2f,%.2f) hdist=%.2f range=%.2f inCombat=%d includeInCombat=%d",
        result ? "empty" : "null", runtime, net ? *(uint32_t *)net : 0u, faction, wl3_local_faction(), list,
        (double)p[0], (double)p[1], (double)p[2], (double)origin.x, (double)origin.y, (double)origin.z,
        (double)sqrtf(dx * dx + dz * dz), (double)sqrtf(range_sqr > 0 ? range_sqr : 0), combat ? 1 : 0, include_combat ? 1 : 0);
    (void)count;
}
static Il2CppObject *range_detour(Il2CppObject *pc, diag_vec3 origin, float range_sqr, bool include_combat, const MethodInfo *method) {
    Il2CppObject *result = range_original(pc, origin, range_sqr, include_combat, method);
    if (wl3_feature_active(&pos_diag) && (!result || WL3_FIELD(int, result, 0x18) <= 0)) report(pc, origin, range_sqr, include_combat, result);
    return result;
}
/* RVA 0xB42A60 InXileScripts$$GetPartyWithinRangeFromPc (hookgen; returns List<Pc>, _size at 0x18)
 * B42A60 40 53 push rbx | 41 56 push r14 | 41 57 push r15 | 48 83 ec 60 sub rsp,0x60
 * B42A6A 80 3d 54 ea 09 03 00 cmp byte ptr [rip+0x309ea54],0 */
static const unsigned char range_expected[] = {0x40,0x53,0x41,0x56,0x41,0x57,0x48,0x83,0xec,0x60,0x80,0x3d,0x54,0xea,0x09,0x03,0x00};
static const unsigned char range_mask[] = {1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1};
static const wl3_fixup range_fixups[] = {{12, 17, WL3_RIP32}};
static const wl3_hook hooks[] = {
    {{"InXileScripts$$GetPartyWithinRangeFromPc", 0xB42A60, range_expected, range_mask, sizeof(range_expected), range_fixups, WL3_COUNT(range_fixups)},
     17, (void *)range_detour, &range_original}
};
static const wl3_offset_check offsets[] = {
    {"", "Mob", "faction", WL3_MOB_FACTION},
    {"", "Pc", "runtimeUniqueId", 0x360}
};
static int diag_post(void) { return wl3_class("", "Game") != NULL; }
static const char *const deps[] = {"ui_api"};
static wl3_feature pos_diag = {"pos_diag", 0, NULL, 0, hooks, WL3_COUNT(hooks), offsets, WL3_COUNT(offsets), diag_post, deps, WL3_COUNT(deps), 0, 0};
WL3_REGISTER(pos_diag);
