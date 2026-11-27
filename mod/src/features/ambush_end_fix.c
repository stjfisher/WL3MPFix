/* ambush_end_fix: a Shutdown of an AIAction_Ambush whose mob is already gone returns at once, so the action leaves its
 * AI's list (docs/COMBAT.md, "An ambush after its fight's end"). Flags 0: every player count, single player included,
 * every peer; nothing goes on the wire.
 *
 * Base game: AIAction_Ambush.OnServerUpdate (VA 0x180EABC60), for an action whose mob has no fight
 * (UnityEngine.Object.op_Equality(mob.combatZone, null) at 0x180EABCF9), calls Shutdown through the vtable
 * (0x180EAC358, slot 10, the one AIAction.DoShutdown tail-jumps to) and returns with the action still listed. Shutdown
 * (VA 0x180EAC420) publishes MobExitedAmbushMode and, while Mob.isChainAmbushing, MobEndedChainAmbush, then nulls the
 * action's mob. IsComplete (VA 0x180EABAE0) answers true for the null mob, AIBehaviour.AiUpdate's DoShutdown runs
 * Shutdown again, and it raises at its mob test (0x180EAC4B0) before AiUpdate's List.Remove; AIBehaviour_Base.Clear
 * raises the same way before it clears the list, so every later AI update, command and the scene's teardown of that
 * character raise. A Chain Ambush shot that kills a fight's last enemy gets there: Mob.RpcEndCombat clears inCombat
 * before combatAi.Clear shuts the listed shot down, AIAction_Attack.Shutdown re-arms the ambush through
 * LocalPlayerPartyInput.CallCmdAmbush, and NetworkAI.RpcCommandAmbush lists it on the exploration AI.
 *
 * Fix: an entry hook on Shutdown, which AIAction_AttackOfOpportunity inherits. With no mob it returns at once, so the
 * caller's removal or list clear runs. The branch's own Shutdown, the only one with the character still known, writes
 * a line naming it. */
#include "../core/framework.h"
#include "../core/il2cpp.h"
#include "ambush_end_fix_logic.h"
#include "combat_turnlog_logic.h"
#include "ui_api.h"
#include <intrin.h>
#include <stdbool.h>
#include <stdint.h>

#pragma intrinsic(_ReturnAddress)

#define F(t, p, o) (*(t *)((unsigned char *)(p) + (o)))
#define ACTION_MOB 0x10u
#define MOB_IN_COMBAT 0x84u
#define MOB_ACTION_STATE 0x120u
#define MOB_CHAIN 0x1E2u
#define BEHAVIOUR_VIEW 0x28u
#define IDENTITY_NET_ID 0x34u
#define NAME_BYTES 96u

typedef void (*action_fn)(void *, const MethodInfo *);
typedef Il2CppClass *(*object_class_fn)(Il2CppObject *);
typedef const char *(*class_name_fn)(Il2CppClass *);

static wl3_feature ambush_end_fix;
static action_fn shutdown_original;
static const MethodInfo *name_m;
static object_class_fn object_class;
static class_name_fn class_name;
static wl3_turnlog_rate rate;
static unsigned skipped;
static uint64_t tick_ms(void) { return GetTickCount64(); }
static uint64_t (*clock_ms)(void) = tick_ms;

static bool admit(bool *last) {
    unsigned dropped = 0;
    wl3_turnlog_verdict verdict = wl3_turnlog_rate_take(&rate, clock_ms(), &dropped);
    if (verdict == WL3_TURNLOG_DROP) return false;
    if (dropped) wl3_log("ambush_end_fix: %u lines were dropped by the rate limit", dropped);
    *last = verdict == WL3_TURNLOG_WRITE_LAST;
    return true;
}
static wl3_aef_who who_of(void *mob, char *name, size_t cap) {
    void *boxed = NULL, *view = F(void *, mob, BEHAVIOUR_VIEW);
    wl3_aef_who w = {0};
    name[0] = 0;
    if (wl3_ui_invoke_quiet(name_m, mob, NULL, &boxed)) wl3_ui_utf8(boxed, name, cap);
    w.name = name;
    w.net = view ? F(uint32_t, view, IDENTITY_NET_ID) : 0u;
    w.action_state = F(int32_t, mob, MOB_ACTION_STATE);
    w.in_combat = F(bool, mob, MOB_IN_COMBAT);
    w.chain = F(bool, mob, MOB_CHAIN);
    return w;
}
static void log_no_fight(void *mob) {
    char name[NAME_BYTES], text[512];
    wl3_aef_who w;
    bool last;
    if (!admit(&last)) return;
    w = who_of(mob, name, sizeof(name));
    w.last = last;
    (void)wl3_aef_format_no_fight(text, sizeof(text), &w);
    wl3_log("ambush_end_fix: %s", text);
}
static void log_skipped(void *action, uint32_t caller) {
    char text[512];
    Il2CppClass *klass;
    bool last;
    if (!admit(&last)) return;
    klass = object_class ? object_class((Il2CppObject *)action) : NULL;
    (void)wl3_aef_format_skipped(text, sizeof(text), klass && class_name ? class_name(klass) : NULL, caller, skipped, last);
    wl3_log("ambush_end_fix: %s", text);
}

static void shutdown_detour(void *action, const MethodInfo *m) {
    uint32_t caller = wl3_rva_of(_ReturnAddress());
    void *mob = F(void *, action, ACTION_MOB);
    bool active = wl3_feature_active(&ambush_end_fix) != 0;
    if (wl3_aef_shutdown_step(active, mob != NULL) == WL3_AEF_SHUTDOWN_SKIP) {
        ++skipped;
        log_skipped(action, caller);
        return;
    }
    if (wl3_aef_names_no_fight(active, mob != NULL, caller)) log_no_fight(mob);
    shutdown_original(action, m);
}

/* hookgen.py 0xEAC420 --min 5 --expect 24 (AIAction_Ambush.Shutdown): mov [rsp+8],rbx; push rdi; sub rsp,20h;
 * cmp byte [rip+..],0; mov rbx,rcx; jne; mov ecx,[rip+..] */
static const unsigned char shutdown_expected[] = {0x48, 0x89, 0x5c, 0x24, 0x08, 0x57, 0x48, 0x83, 0xec, 0x20, 0x80, 0x3d,
                                                  0x79, 0x6e, 0xd3, 0x02, 0x00, 0x48, 0x8b, 0xd9, 0x75, 0x12, 0x8b, 0x0d};
static const wl3_hook hooks[] = {
    {{"ambush_end_fix.shutdown", 0xEAC420, shutdown_expected, NULL, sizeof(shutdown_expected), NULL, 0}, 5, (void *)shutdown_detour,
     &shutdown_original},
};
static const wl3_offset_check offsets[] = {
    {"", "AIAction", "mob", ACTION_MOB},
    {"", "Mob", "inCombat", MOB_IN_COMBAT},
    {"", "Mob", "combatActionState", MOB_ACTION_STATE},
    {"", "Mob", "isChainAmbushing", MOB_CHAIN},
    {"UnityEngine.Networking", "NetworkBehaviour", "m_MyView", BEHAVIOUR_VIEW},
    {"UnityEngine.Networking", "NetworkIdentity", "m_NetId", IDENTITY_NET_ID},
};

static int post(void) {
    name_m = wl3_method(wl3_class("UnityEngine", "Object"), "get_name", 0);
    object_class = (object_class_fn)wl3_il2cpp_export("il2cpp_object_get_class");
    class_name = (class_name_fn)wl3_il2cpp_export("il2cpp_class_get_name");
    if (!name_m || !object_class || !class_name)
        wl3_log("ambush_end_fix: UnityEngine.Object.get_name or an il2cpp class export didn't bind, so its lines read \"?\" for a name "
                "or a class");
    wl3_log("ambush_end_fix ready: AIAction_Ambush.Shutdown with no mob returns at once, so the action leaves its list; lines in a "
            "%u-line burst, one per %u ms after it, at most %u",
            WL3_TURNLOG_BURST, WL3_TURNLOG_REFILL_MS, WL3_TURNLOG_TOTAL);
    return 1;
}
static const char *const deps[] = {"ui_api"};
static wl3_feature ambush_end_fix = {"ambush_end_fix", 0, NULL, 0, hooks, WL3_COUNT(hooks), offsets, WL3_COUNT(offsets), post, deps,
                                     WL3_COUNT(deps), 0, 0};
WL3_REGISTER(ambush_end_fix);
