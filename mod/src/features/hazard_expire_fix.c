/* hazard_expire_fix: Hazard.Expire on a hazard with no collider skips the collider step instead of raising
 * (docs/COMBAT.md, "A hazard with no collider in a dying NPC"). Flags 0: any peer can reach the throw (a guest with its
 * own unspawned copy, the host for a hazard whose collider isn't set yet), whatever the player count.
 *
 * Base game: Hazard.Expire (VA 0x180FD5E30) calls Game.HazardExpired, then, for a hazard that isn't a trail, disables
 * hazardCollider and raises a NullReferenceException when that is null, before its NetworkServer.active test (a client
 * logs "RPC Function RpcExpire called on client." and returns; the server sends RpcExpire). Mob.DeathActions (VA
 * 0x180819570) expires every child Hazard of the dying mob as its last step, on a guest from Npc.Die_Client through
 * Mob.Die_Client's tail jump (and from Pc.Die_Client), so a raise skips the mob's remaining hazards and its caller's
 * later steps, and since NetworkConnection.HandleReader has no handler, the rest of the guest's packet.
 *
 * Fix: the null branch goes where the isTrail branch goes, the instruction after the collider call, so the rest of
 * Expire is the base game's own code, for every caller. hazard_expire_log, an observe-only feature with entry hooks on
 * Expire and DeathActions, writes a line for each such expiry; a failure there leaves the fix on. */
#include "../core/framework.h"
#include "../core/il2cpp.h"
#include "hazard_expire_api.h"
#include "hazard_expire_fix_logic.h"
#include "log_cap.h"
#include "ui_api.h"
#include <intrin.h>
#include <stdbool.h>
#include <stdint.h>

#pragma intrinsic(_ReturnAddress)

#define F(t, p, o) (*(t *)((unsigned char *)(p) + (o)))
#define HAZARD_COLLIDER 0x70u
#define HAZARD_IS_TRAIL 0x8Eu
#define BEHAVIOUR_VIEW 0x28u
#define IDENTITY_NET_ID 0x34u
#define NAME_BYTES 96u

/* Hazard.Expire from VA 0x180FD5E9F, right after Game.HazardExpired returns:
 *   +00 cmp byte [rdi+8Eh],0            isTrail
 *   +07 jne to +20h (0x180FD5EBF)       a trail hazard has no collider step
 *   +09 mov rcx,[rdi+70h]               hazardCollider
 *   +0D test rcx,rcx
 *   +10 je 0x180FD6051                  call 0x1802F1270, the NullReferenceException raiser
 *   +16 xor r8d,r8d; +19 xor edx,edx; +1B call Collider.set_enabled (VA 0x182B11C10)
 *   +20                                 the NetworkServer.active test */
#define EXPIRE_COLLIDER_RVA 0xFD5E9Fu
#define EXPIRE_NULL_JE_OPERAND 18u
#define EXPIRE_NULL_JE_TO_TRAIL_PATH 0xAu
static const unsigned char expire_collider_bytes[] = {0x80, 0xbf, 0x8e, 0x00, 0x00, 0x00, 0x00, 0x75, 0x17, 0x48, 0x8b, 0x4f, 0x70, 0x48, 0x85, 0xc9,
                                                      0x0f, 0x84, 0x9c, 0x01, 0x00, 0x00, 0x45, 0x33, 0xc0, 0x33, 0xd2, 0xe8, 0x51, 0xbd, 0xb3, 0x01};
static const wl3_fixup expire_collider_fixups[] = {{8, 9, WL3_REL8}, {18, 22, WL3_REL32}, {28, 32, WL3_REL32}};
static const wl3_patch fix_patches[] = {
    {{"hazard_expire_fix.null_collider_branch", EXPIRE_COLLIDER_RVA, expire_collider_bytes, NULL, sizeof(expire_collider_bytes), expire_collider_fixups,
      WL3_COUNT(expire_collider_fixups)},
     EXPIRE_NULL_JE_OPERAND, 4, WL3_VALUE, NULL, EXPIRE_NULL_JE_TO_TRAIL_PATH, NULL},
};
static wl3_feature hazard_expire_fix = {"hazard_expire_fix", 0, fix_patches, WL3_COUNT(fix_patches), NULL, 0, NULL, 0, NULL, NULL, 0, 0, 0};
WL3_REGISTER(hazard_expire_fix);

typedef void (*expire_fn)(void *, const MethodInfo *);
typedef void (*death_actions_fn)(void *, void *, const MethodInfo *);
typedef struct dying {
    struct dying *outer;
    void *mob;
} dying;

static wl3_feature hazard_expire_log;
static expire_fn expire_original;
static death_actions_fn death_actions_original;
static const MethodInfo *name_m;
static __declspec(thread) dying *current;
static unsigned missing, lines_written;

unsigned wl3_hzx_missing_count(void) { return missing; }
bool wl3_hzx_fix_active(void) { return wl3_feature_active(&hazard_expire_fix) != 0; }
bool wl3_hzx_log_active(void) { return wl3_feature_active(&hazard_expire_log) != 0; }

static wl3_hzx_who who_of(void *object, char *name, size_t cap) {
    void *boxed = NULL, *view = F(void *, object, BEHAVIOUR_VIEW);
    wl3_hzx_who w = {0};
    name[0] = 0;
    if (name_m && wl3_ui_invoke_quiet(name_m, object, NULL, &boxed)) wl3_ui_utf8(boxed, name, cap);
    w.name = name;
    w.net_known = view != NULL;
    w.net = view ? F(uint32_t, view, IDENTITY_NET_ID) : 0u;
    return w;
}
static void report(void *hazard, uint32_t caller_rva) {
    char hazard_name[NAME_BYTES], mob_name[NAME_BYTES], text[640];
    wl3_hzx_who dying_mob;
    wl3_hzx_line l = {0};
    wl3_log_cap_verdict verdict;
    ++missing;
    verdict = wl3_log_cap_admit(lines_written, WL3_HZX_LOG_LIMIT);
    if (verdict == WL3_LOG_CAP_DROP) return;
    ++lines_written;
    l.hazard = who_of(hazard, hazard_name, sizeof(hazard_name));
    if (caller_rva == WL3_HZX_RET_DEATH_ACTIONS && current) {
        dying_mob = who_of(current->mob, mob_name, sizeof(mob_name));
        l.dying = &dying_mob;
    }
    l.caller_rva = caller_rva;
    l.count = missing;
    l.last = verdict == WL3_LOG_CAP_WRITE_LAST;
    (void)wl3_hzx_format(text, sizeof(text), &l);
    wl3_log("hazard_expire_log: %s", text);
}

/* The line is written once the original has returned: Expire can still raise around the collider step (Game.instance
 * null, or inside Game.HazardExpired), and a line written first would report a skip that never finished. */
static void expire_detour(void *hazard, const MethodInfo *m) {
    uint32_t caller = wl3_rva_of(_ReturnAddress());
    bool skips = wl3_feature_active(&hazard_expire_log) && hazard &&
                 wl3_hzx_collider_step(F(bool, hazard, HAZARD_IS_TRAIL), F(void *, hazard, HAZARD_COLLIDER) != NULL) == WL3_HZX_SKIPS_MISSING;
    expire_original(hazard, m);
    if (skips) report(hazard, caller);
}
static void death_actions_detour(void *mob, void *result, const MethodInfo *m) {
    dying d;
    if (!wl3_feature_active(&hazard_expire_log)) {
        death_actions_original(mob, result, m);
        return;
    }
    d.outer = current;
    d.mob = mob;
    current = &d;
    __try {
        death_actions_original(mob, result, m);
    } __finally {
        current = d.outer;
    }
}

/* hookgen.py 'Hazard$$Expire' --min 5: push rdi; sub rsp,30h; cmp byte [rip+...],0; mov rdi,rcx */
static const unsigned char expire_entry[] = {0x40, 0x57, 0x48, 0x83, 0xec, 0x30, 0x80, 0x3d, 0x5e, 0xe0, 0xc0, 0x02, 0x00, 0x48, 0x8b, 0xf9};
/* hookgen.py 'Mob$$DeathActions' --min 5 --expect 24: mov [rsp+18h],rsi; push rdi; sub rsp,20h; cmp byte [rip+...],0;
 * mov rsi,rdx; mov rdi,rcx */
static const unsigned char death_actions_entry[] = {0x48, 0x89, 0x74, 0x24, 0x18, 0x57, 0x48, 0x83, 0xec, 0x20, 0x80, 0x3d,
                                                    0x19, 0xd9, 0x36, 0x03, 0x00, 0x48, 0x8b, 0xf2, 0x48, 0x8b, 0xf9};
static const wl3_hook log_hooks[] = {
    {{"hazard_expire_log.expire", 0xFD5E30, expire_entry, NULL, sizeof(expire_entry), NULL, 0}, 6, (void *)expire_detour, &expire_original},
    {{"hazard_expire_log.death_actions", 0x819570, death_actions_entry, NULL, sizeof(death_actions_entry), NULL, 0}, 5, (void *)death_actions_detour,
     &death_actions_original},
};
static const wl3_offset_check log_offsets[] = {
    {"", "Hazard", "hazardCollider", HAZARD_COLLIDER},
    {"", "Hazard", "isTrail", HAZARD_IS_TRAIL},
    {"UnityEngine.Networking", "NetworkBehaviour", "m_MyView", BEHAVIOUR_VIEW},
    {"UnityEngine.Networking", "NetworkIdentity", "m_NetId", IDENTITY_NET_ID},
};

static int log_post(void) {
    name_m = wl3_method(wl3_class("UnityEngine", "Object"), "get_name", 0);
    if (!name_m) wl3_log("hazard_expire_log: UnityEngine.Object.get_name didn't bind, so its lines read \"?\" for a name");
    wl3_log("hazard_expire_log ready: a line for each Hazard.Expire that returns after skipping a missing collider (hazard_expire_fix's "
            "branch; at most %u lines; each line counts all of them)",
            WL3_HZX_LOG_LIMIT);
    return 1;
}
static const char *const log_deps[] = {"hazard_expire_fix", "ui_api"};
static wl3_feature hazard_expire_log = {"hazard_expire_log", 0, NULL, 0, log_hooks, WL3_COUNT(log_hooks), log_offsets, WL3_COUNT(log_offsets), log_post,
                                        log_deps, WL3_COUNT(log_deps), 0, 0};
WL3_REGISTER(hazard_expire_log);
