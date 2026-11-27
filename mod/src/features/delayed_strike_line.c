/* delayed_strike_line: the AI fires a delayed straight-line strike (the Scorpitron's Lock On, the NPC rocket launchers and
 * mortars) only along a clear line, and a cast whose impact is still off its aim is sent with the aim as its impact, so
 * that every peer draws the marker and the explosion where the strike lands. The rules are in
 * delayed_strike_line_logic.h; docs/COMBAT.md, "A delayed strike's line". Every player count, single player included
 * (flags 0); the server alone acts, so a guest without the mod gets the moved impact in the cast's RPC.
 *
 * Sites:
 * - AbilityInstance.CalculateAoeAimPosition (RVA 0xEEB030), the AI's aim for one candidate target (callers
 *   AbilityInstance.GetAoeScore x3 and GetCombatSquareAimScore x2): a refused candidate returns no targets, which
 *   AbilityInstance.ScoreAoeAimingResult scores -1, as the base game does for a candidate out of range. The line is cast
 *   again here with isDirectAim false: the base result's impact comes from the cursor's shared TargetingStraightLine,
 *   whose isDirect is left from the host player's last aim (TargetingStraightLine.ActivateAimingAoe), and with it set
 *   GetImpactPoint returns the aim without a Linecast.
 * - NetworkAI.CallRpcCommandAbilityAreaAttack (RVA 0x938720), sent only by the server's LocalPlayerPartyInput
 *   CmdAbilityAreaAttack, CmdAreaAttack and CmdAttack, with the hash those resolved: the ability is looked up as every
 *   receiver's NetworkAI.RpcCommandAbilityAreaAttack looks it up (Mob.GetAbility). */
#include "../core/framework.h"
#include "../core/il2cpp.h"
#include "combat_turnlog_logic.h"
#include "delayed_strike_line_logic.h"
#include "ui_api.h"
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#define F(t, p, o) (*(t *)((unsigned char *)(p) + (o)))
#define ABILITY_TEMPLATE 0x10u
#define TEMPLATE_DELAYED 0xA0u
#define TEMPLATE_AIMING 0xD8u
#define NETAI_MOB 0x30u
#define ARRAY_LENGTH 0x18u
#define MOB_GET_ABILITY_RVA 0x81EE20u
#define IS_SERVER_RVA 0x947750u
#define OBJECT_GET_NAME_RVA 0x2545130u
#define GET_IMPACT_POINT_RVA 0x9A4E00u
#define TARGETING_BLOCKED_MASK 0xC200 /* Layers.TargetingBlockedMask, the mask every straight-line aim casts with */
#define NAME_BYTES 96u

typedef struct {
    bool valid;
    wl3_dsl_point aim, hit;
    void *targets;
    int reason;
    float throw_angle;
} aiming_result;
_Static_assert(sizeof(aiming_result) == 0x30 && offsetof(aiming_result, hit) == 0x10 && offsetof(aiming_result, targets) == 0x20,
               "AimingResult, dump.cs TypeDefIndex 10862");

typedef aiming_result (*aim_fn)(void *ability, void *mob, wl3_dsl_point origin, wl3_dsl_point target, bool recalculate, bool *did_calculate,
                                const MethodInfo *m);
typedef void (*area_rpc_fn)(void *network_ai, int32_t hash, void *targets, wl3_dsl_point impact, wl3_dsl_point aim, bool lucky, bool override_hit,
                            bool hit, bool override_kill, bool override_death, int32_t death_type, bool scripted, uint64_t on_complete,
                            const MethodInfo *m);
typedef bool (*server_fn)(const MethodInfo *m);

static wl3_feature delayed_strike_line;
static aim_fn aim_original;
static area_rpc_fn area_original;
static server_fn server_get;
static const MethodInfo *server_m, *mob_ability_m, *netid_m, *name_m, *impact_m;
static unsigned refused, moved;
static wl3_dsl_recent recent;
static wl3_turnlog_rate refusal_rate, move_rate;
static bool impact_failure_logged;

static bool is_server(void) { return server_get(server_m); }
static void *ability_of_hash(void *mob, int32_t hash) {
    void *ability = NULL, *args[1] = {&hash};
    return wl3_ui_invoke_checked(mob_ability_m, mob, args, &ability) ? ability : NULL;
}
static uint32_t net_of(void *behaviour) {
    void *boxed = NULL, *value;
    if (!wl3_ui_invoke_checked(netid_m, behaviour, NULL, &boxed) || !boxed) return 0u;
    value = wl3_ui_unbox(boxed);
    return value ? *(uint32_t *)value : 0u;
}
static void name_of(void *object, char out[NAME_BYTES]) {
    void *name = NULL;
    out[0] = 0;
    if (wl3_ui_invoke_checked(name_m, object, NULL, &name) && name) wl3_ui_utf8(name, out, NAME_BYTES);
    if (!out[0]) strcpy_s(out, NAME_BYTES, "?");
}
static wl3_dsl_point line_impact(void *mob, wl3_dsl_point aim, wl3_dsl_point fallback) {
    float range = 0.0f;
    int32_t mask = TARGETING_BLOCKED_MASK;
    bool direct = false;
    void *boxed = NULL, *value, *args[5] = {mob, &aim, &range, &mask, &direct};
    if (wl3_ui_invoke_quiet(impact_m, NULL, args, &boxed) && boxed && (value = wl3_ui_unbox(boxed))) return *(wl3_dsl_point *)value;
    if (!impact_failure_logged) {
        impact_failure_logged = true;
        wl3_log("delayed_strike_line: TargetingStraightLine.GetImpactPoint failed for net=%u; a candidate whose line can't be cast "
                "is judged by the base result's impact (this line is written once)",
                mob ? net_of(mob) : 0u);
    }
    return fallback;
}
static bool line(wl3_turnlog_rate *rate, const char *kind) {
    unsigned dropped = 0;
    wl3_turnlog_verdict verdict = wl3_turnlog_rate_take(rate, GetTickCount64(), &dropped);
    if (verdict == WL3_TURNLOG_DROP) return false;
    if (dropped) wl3_log("delayed_strike_line: %u %s lines were dropped by the rate limit", dropped, kind);
    if (verdict == WL3_TURNLOG_WRITE_LAST) wl3_log("delayed_strike_line: the %s lines reach their limit after this one", kind);
    return true;
}

static void note_refusal(void *ability_template, void *mob, wl3_dsl_point aim, wl3_dsl_point impact, void *targets) {
    wl3_dsl_key key = {(uintptr_t)mob, (uintptr_t)ability_template, aim, impact};
    char name[NAME_BYTES];
    if (wl3_dsl_repeat(&recent, &key, GetTickCount64()) || !line(&refusal_rate, "refusal")) return;
    name_of(ability_template, name);
    wl3_log("delayed_strike_line: the AI's %s for net=%u needs a clear line: aim (%.2f,%.2f,%.2f), impact (%.2f,%.2f,%.2f), "
            "%u targets there; candidate refused (since the game started, candidate evaluations refused: %u, impacts moved: %u)",
            name, mob ? net_of(mob) : 0u, (double)aim.x, (double)aim.y, (double)aim.z, (double)impact.x, (double)impact.y, (double)impact.z,
            (unsigned)F(size_t, targets, ARRAY_LENGTH), refused, moved);
}
static aiming_result aim_detour(void *ability, void *mob, wl3_dsl_point origin, wl3_dsl_point target, bool recalculate, bool *did_calculate,
                                const MethodInfo *m) {
    aiming_result r = aim_original(ability, mob, origin, target, recalculate, did_calculate, m);
    void *ability_template = ability && wl3_feature_active(&delayed_strike_line) ? F(void *, ability, ABILITY_TEMPLATE) : NULL, *targets;
    int aiming_mode;
    bool delayed, calculated;
    wl3_dsl_point impact;
    if (!ability_template) return r;
    aiming_mode = F(int, ability_template, TEMPLATE_AIMING);
    delayed = F(void *, ability_template, TEMPLATE_DELAYED) != NULL;
    if (!wl3_dsl_delayed_line(aiming_mode, delayed) || !is_server()) return r;
    calculated = r.targets != NULL;
    impact = calculated ? line_impact(mob, r.aim, r.hit) : r.hit;
    if (wl3_dsl_candidate(aiming_mode, delayed, calculated, r.aim, impact) != WL3_DSL_REFUSE) return r;
    targets = r.targets;
    r.targets = NULL;
    ++refused;
    note_refusal(ability_template, mob, r.aim, impact, targets);
    return r;
}

static void area_detour(void *network_ai, int32_t hash, void *targets, wl3_dsl_point impact, wl3_dsl_point aim, bool lucky, bool override_hit,
                        bool hit, bool override_kill, bool override_death, int32_t death_type, bool scripted, uint64_t on_complete,
                        const MethodInfo *m) {
    if (network_ai && wl3_feature_active(&delayed_strike_line) && wl3_dsl_off_aim(aim, impact) && is_server()) {
        void *mob = F(void *, network_ai, NETAI_MOB), *ability = mob ? ability_of_hash(mob, hash) : NULL;
        void *ability_template = ability ? F(void *, ability, ABILITY_TEMPLATE) : NULL;
        if (ability_template &&
            wl3_dsl_cast(F(int, ability_template, TEMPLATE_AIMING), F(void *, ability_template, TEMPLATE_DELAYED) != NULL, aim, impact) ==
                WL3_DSL_CAST_MOVE_IMPACT) {
            ++moved;
            if (line(&move_rate, "moved impact")) {
                char name[NAME_BYTES];
                name_of(ability_template, name);
                wl3_log("delayed_strike_line: %s (hash %d) cast by net=%u: impact (%.2f,%.2f,%.2f) moved to the aim (%.2f,%.2f,%.2f), where it "
                        "strikes (since the game started, candidate evaluations refused: %u, impacts moved: %u)",
                        name, hash, net_of(mob), (double)impact.x, (double)impact.y, (double)impact.z, (double)aim.x, (double)aim.y,
                        (double)aim.z, refused, moved);
            }
            impact = aim;
        }
    }
    area_original(network_ai, hash, targets, impact, aim, lucky, override_hit, hit, override_kill, override_death, death_type, scripted, on_complete,
                  m);
}

static int post(void) {
    Il2CppClass *mob_class = wl3_class("", "Mob");
    mob_ability_m = mob_class ? wl3_ui_method_rva(mob_class, "GetAbility", MOB_GET_ABILITY_RVA) : NULL;
    server_m = wl3_ui_method_rva(wl3_class("", "NetworkUtils"), "get_IsServer", IS_SERVER_RVA);
    netid_m = wl3_method(wl3_class("UnityEngine.Networking", "NetworkBehaviour"), "get_netId", 0);
    name_m = wl3_ui_method_rva(wl3_class("UnityEngine", "Object"), "get_name", OBJECT_GET_NAME_RVA);
    impact_m = wl3_ui_method_rva(wl3_class("", "TargetingStraightLine"), "GetImpactPoint", GET_IMPACT_POINT_RVA);
    if (!mob_ability_m || !server_m || !netid_m || !name_m || !impact_m) {
        wl3_log("delayed_strike_line post_init FAIL: Mob.GetAbility at RVA 0x%X=%p, NetworkUtils.get_IsServer at 0x%X=%p, get_netId=%p, "
                "Object.get_name at 0x%X=%p, TargetingStraightLine.GetImpactPoint at 0x%X=%p; the base game's delayed strikes kept",
                MOB_GET_ABILITY_RVA, (const void *)mob_ability_m, IS_SERVER_RVA, (const void *)server_m, (const void *)netid_m,
                OBJECT_GET_NAME_RVA, (const void *)name_m, GET_IMPACT_POINT_RVA, (const void *)impact_m);
        return 0;
    }
    server_get = (server_fn)wl3_method_pointer(server_m);
    wl3_log("delayed_strike_line ready: on the host, the AI fires a delayed straight-line strike only along a clear line, and such a "
            "cast whose impact is off its aim is sent with the aim as its impact");
    return 1;
}

/* RVA 0xEEB030, AbilityInstance.CalculateAoeAimPosition: mov rax,rsp; mov [rax+10h],rbx (7 stolen) / mov [rax+18h],rsi;
 * push rbp; push rdi; push r12; push r13; push r14; lea rbp,[rax-3Fh]; sub rsp,0D0h; cmp byte [rip+2CF8498h],0. */
static const unsigned char aim_bytes[] = {0x48, 0x8b, 0xc4, 0x48, 0x89, 0x58, 0x10, 0x48, 0x89, 0x70, 0x18, 0x55, 0x57,
                                          0x41, 0x54, 0x41, 0x55, 0x41, 0x56, 0x48, 0x8d, 0x68, 0xc1, 0x48, 0x81, 0xec,
                                          0xd0, 0x00, 0x00, 0x00, 0x80, 0x3d, 0x98, 0x84, 0xcf, 0x02, 0x00};
/* RVA 0x938720, NetworkAI.CallRpcCommandAbilityAreaAttack: mov [rsp+10h],rbp (5 stolen) / mov [rsp+18h],rsi;
 * mov [rsp+20h],rdi; push r14; sub rsp,40h; cmp byte [rip+324F3E6h],0. */
static const unsigned char area_bytes[] = {0x48, 0x89, 0x6c, 0x24, 0x10, 0x48, 0x89, 0x74, 0x24, 0x18, 0x48, 0x89, 0x7c, 0x24,
                                           0x20, 0x41, 0x56, 0x48, 0x83, 0xec, 0x40, 0x80, 0x3d, 0xe6, 0xf3, 0x24, 0x03, 0x00};
static const wl3_hook hooks[] = {
    {{"delayed_strike_line.AbilityInstance.CalculateAoeAimPosition", 0xEEB030, aim_bytes, NULL, sizeof(aim_bytes), NULL, 0}, 7,
     (void *)aim_detour, &aim_original},
    {{"delayed_strike_line.NetworkAI.CallRpcCommandAbilityAreaAttack", 0x938720, area_bytes, NULL, sizeof(area_bytes), NULL, 0}, 5,
     (void *)area_detour, &area_original},
};
static const wl3_offset_check offsets[] = {
    {"", "AbilityInstance", "template", ABILITY_TEMPLATE},
    {"", "AbilityTemplate", "delayedAbility", TEMPLATE_DELAYED},
    {"", "AbilityTemplate", "aimingMode", TEMPLATE_AIMING},
    {"", "NetworkAI", "mob", NETAI_MOB},
};
static const char *const deps[] = {"ui_api"};
static wl3_feature delayed_strike_line = {"delayed_strike_line", 0, NULL, 0, hooks, WL3_COUNT(hooks), offsets, WL3_COUNT(offsets), post, deps,
                                          WL3_COUNT(deps), 0, 0};
WL3_REGISTER(delayed_strike_line);
