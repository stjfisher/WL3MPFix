/* shared_xp: the host's Mod Option "Shared XP" (WL3_MO_SHARED_XP, ini SharedXp). While it is on, the host raises every
 * character in Game.pcs whose XP is below the highest to that XP: once XP grants have stopped, at the end of each load
 * or area change, and when the option is turned on. Flags 0: every player count and single player. The game's own
 * Pc.CallRpcXpUpdated and Pc.LevelUp_Server carry each raise to every peer, a guest without the mod included; nothing
 * new goes on the wire.
 *
 * Evidence (re/out/t135_xp.c, t135_lvl.c, t135_load.c, t135_stages.c, t135_group.c; disassembly):
 *  - Every grant on the host ends in Pc.CmdAddXp (VA 0x1807ED590): Pc.CallCmdAddXp's server branch and
 *    Pc.InvokeCmdCmdAddXp (a guest's command) both tail-jump to it (jmp at 0x1807E9A6F and 0x1807F192B; re/xrefs.py
 *    lists no other caller). It returns at once for a Car, adds FloorToInt((experienceBonus/100+1)*amount) to Pc.xp,
 *    calls CallRpcXpUpdated(added, xp, onComplete), then LevelUp_Server(true) when xp >= GetXpToLevel(level+1).
 *  - The party-wide grants (Npc.Die_Server, Quest.EnterState, Quest.OnServerGiveExperienceReward,
 *    WorldMapReward.RewardPlayer, GlobalEventListener.OnServerGiveCombatXpFromCode over Game.pcs; the conversation
 *    skill check; InXileScripts.GiveXpToPcsImpl through DoToGroupImpl) call CallCmdAddXp once per character in one
 *    synchronous loop. A raise inside that loop would be added to by each later grant, so the detour only counts the
 *    grant and the raise runs from mod_options' frame tick. InXileScripts.<GiveXpToPcImpl>d__530 gives one character
 *    XP and waits for its RpcXpUpdated callback, so a script giving XP that way to each character spreads the grants
 *    over frames: the raise waits until they have stopped (wl3_sxp_settled).
 *  - LevelUp_Server sets the level from the XP (LevelXpTable.GetLevelAtXp) and awards every level crossed in one
 *    RpcLeveledUp, which each peer adds to its copy of the character.
 *  - The load: Game.SpawnPc_Server copies the saved PcData (XP included) before NetworkServer.Spawn, the spawn stage
 *    spawns every player's party in one step, and the later LastNotification stage sets Game's state to Gameplay or
 *    WorldMap and the TransitionManager's to InGame (13); wl3_mo_in_play also waits for character creation to close. */
#include "../core/framework.h"
#include "../core/il2cpp.h"
#include "../game/fields.h"
#include "combat_turnlog_logic.h"
#include "mod_options_api.h"
#include "shared_xp_logic.h"
#include "ui_api.h"
#include <stdbool.h>
#include <string.h>

#define CMD_ADD_XP_RVA 0x7ED590u
#define XP_UPDATED_RVA 0x7EBA80u
#define LEVEL_UP_RVA 0x7F4460u
#define XP_TO_LEVEL_RVA 0x9811E0u
#define IS_SERVER_RVA 0x947750u
#define PC_XP 0x364u
#define MOB_LEVEL 0x78u
#define MOB_STATS 0xB0u
#define BEHAVIOUR_VIEW 0x28u
#define IDENTITY_NET_ID 0x34u
#define NAME_BYTES 48u

typedef void (*add_fn)(void *, int32_t, uint64_t, const MethodInfo *);
static wl3_feature shared_xp;
static add_fn add_original;
static const MethodInfo *xp_updated_m, *level_up_m, *xp_to_level_m, *is_server_m;
static Il2CppClass *car_class;
static Il2CppClass *(*class_of)(Il2CppObject *);
static bool (*assignable)(Il2CppClass *, Il2CppClass *);
static struct {
    unsigned count;
    char name[NAME_BYTES];
    uint32_t net;
    int added;
    uint32_t first_frame, last_frame;
} grants;
static uint32_t frames;
static bool grants_waiting;
static wl3_sxp_memory memory;
static uint64_t next_look;
static unsigned syncs;
static wl3_turnlog_rate rate;
static uint64_t tick_ms(void) { return GetTickCount64(); }
static uint64_t (*clock_ms)(void) = tick_ms;

static uint32_t net_of(void *pc) {
    void *view = WL3_FIELD(void *, pc, BEHAVIOUR_VIEW);
    return view ? WL3_FIELD(uint32_t, view, IDENTITY_NET_ID) : 0u;
}
static void name_of(void *pc, char *out, size_t size) { wl3_ui_utf8(wl3_ui_get(pc, "displayName"), out, size); }
static bool invoke_bool(const MethodInfo *m, void *o) {
    void *r = NULL, *v;
    return wl3_ui_invoke_checked(m, o, NULL, &r) && (v = wl3_ui_unbox(r)) != NULL && *(bool *)v;
}

static void note_grant(void *pc, int added) {
    if (added <= 0) return;
    grants.last_frame = frames;
    if (!grants.count++) {
        name_of(pc, grants.name, sizeof(grants.name));
        grants.net = net_of(pc);
        grants.added = added;
        grants.first_frame = frames;
    }
}
static void add_detour(void *pc, int32_t amount, uint64_t on_complete, const MethodInfo *m) {
    bool watch = pc && wl3_feature_active(&shared_xp) && wl3_mo_value(WL3_MO_SHARED_XP);
    int before = watch ? WL3_FIELD(int, pc, PC_XP) : 0;
    add_original(pc, amount, on_complete, m);
    if (watch) note_grant(pc, WL3_FIELD(int, pc, PC_XP) - before);
}

static void read_pc(void *pc, wl3_sxp_pc *out) {
    void *r = NULL, *v, *args[1];
    int next_level;
    out->pc = pc;
    out->xp = WL3_FIELD(int, pc, PC_XP);
    out->next_level_xp = 0;
    if (assignable(car_class, class_of((Il2CppObject *)pc))) {
        out->kind = WL3_SXP_KODIAK;
        return;
    }
    if (!WL3_FIELD(void *, pc, MOB_STATS)) {
        out->kind = WL3_SXP_NO_STATS;
        return;
    }
    next_level = WL3_FIELD(int, pc, MOB_LEVEL) + 1;
    args[0] = &next_level;
    if (!wl3_ui_invoke_checked(xp_to_level_m, NULL, args, &r) || !(v = wl3_ui_unbox(r))) {
        out->kind = WL3_SXP_LEVEL_UNKNOWN;
        return;
    }
    out->kind = WL3_SXP_TAKES_XP;
    out->next_level_xp = *(int *)v;
}
/* Pc.CmdAddXp's order after its add: LevelUp_Server reads the level from Pc.xp, so the XP is set first. */
static void raise_pc(void *pc, const wl3_sxp_raise *r, wl3_sxp_seen *seen) {
    int added = r->to - r->from, current = r->to;
    uint64_t no_callback = 0;
    bool fanfare = true;
    void *xp_args[3] = {&added, &current, &no_callback}, *level_args[1] = {&fanfare};
    WL3_FIELD(int, pc, PC_XP) = r->to;
    seen->xp_rpc_failed = !wl3_ui_invoke_checked(xp_updated_m, pc, xp_args, NULL);
    /* A sync raises only those below the highest: left in place, this raise would reach the peers only with that
     * character's own next grant. */
    if (seen->xp_rpc_failed)
        WL3_FIELD(int, pc, PC_XP) = r->from;
    else if (r->levels_up)
        seen->level_up_failed = !wl3_ui_invoke_checked(level_up_m, pc, level_args, NULL);
    seen->level_to = WL3_FIELD(int, pc, MOB_LEVEL);
}
static bool admit(void) {
    unsigned dropped = 0;
    wl3_turnlog_verdict verdict = wl3_turnlog_rate_take(&rate, clock_ms(), &dropped);
    if (verdict == WL3_TURNLOG_DROP) return false;
    if (dropped) wl3_log("shared_xp: %u lines were dropped by the rate limit", dropped);
    if (verdict == WL3_TURNLOG_WRITE_LAST) wl3_log("shared_xp: its lines reach their limit after this one");
    return true;
}
static void sync_party(unsigned triggers) {
    void *list = wl3_ui_get(wl3_ui_singleton("", "Game"), "pcs");
    wl3_sxp_pc pcs[WL3_SXP_MAX];
    wl3_sxp_seen seen[WL3_SXP_MAX];
    char names[WL3_SXP_MAX][NAME_BYTES], line[1500];
    wl3_sxp_plan plan;
    wl3_sxp_cause cause;
    size_t i, n = 0, unread = 0;
    int count = wl3_ui_count(list);
    for (int k = 0; k < count; ++k) {
        void *pc = wl3_ui_item(list, k);
        if (!pc) continue;
        if (n == WL3_SXP_MAX) {
            ++unread;
            continue;
        }
        read_pc(pc, &pcs[n]);
        name_of(pc, names[n], sizeof(names[n]));
        memset(&seen[n], 0, sizeof(seen[n]));
        seen[n].name = names[n];
        seen[n].net = net_of(pc);
        seen[n].level_from = seen[n].level_to = WL3_FIELD(int, pc, MOB_LEVEL);
        ++n;
    }
    wl3_sxp_plan_build(pcs, n, unread, &plan);
    for (i = 0; i < plan.raise_count; ++i) raise_pc((void *)pcs[plan.raise[i].index].pc, &plan.raise[i], &seen[plan.raise[i].index]);
    cause.triggers = triggers;
    cause.grants = grants.count;
    cause.first_name = grants.name;
    cause.first_net = grants.net;
    cause.first_added = grants.added;
    ++syncs;
    if (!admit()) return;
    wl3_sxp_line(syncs, &cause, pcs, seen, &plan, line, sizeof(line));
    wl3_log("%s", line);
}
static void tick(void) {
    wl3_sxp_world world;
    wl3_sxp_verdict verdict;
    uint64_t now;
    if (!wl3_feature_active(&shared_xp)) return;
    ++frames;
    if (grants.count && !wl3_sxp_settled(frames, grants.first_frame, grants.last_frame)) return;
    now = clock_ms();
    if ((!grants.count || grants_waiting) && next_look && now < next_look) return;
    next_look = now + WL3_SXP_LOOK_MS;
    world.host = invoke_bool(is_server_m, NULL);
    world.option_on = wl3_mo_value(WL3_MO_SHARED_XP) != 0;
    world.in_game = wl3_mo_in_play() != 0;
    verdict = wl3_sxp_decide(world, grants.count, &memory);
    if (verdict.triggers) sync_party(verdict.triggers);
    grants_waiting = verdict.keep_grants;
    if (!verdict.keep_grants) memset(&grants, 0, sizeof(grants));
}

static int post(void) {
    Il2CppClass *pc_class = wl3_class("", "Pc");
    int tick_slot;
    xp_updated_m = wl3_ui_method_rva(pc_class, "CallRpcXpUpdated", XP_UPDATED_RVA);
    level_up_m = wl3_ui_method_rva(pc_class, "LevelUp_Server", LEVEL_UP_RVA);
    xp_to_level_m = wl3_ui_method_rva(wl3_class("", "LevelXpTable"), "GetXpToLevel", XP_TO_LEVEL_RVA);
    is_server_m = wl3_ui_method_rva(wl3_class("", "NetworkUtils"), "get_IsServer", IS_SERVER_RVA);
    car_class = wl3_class("", "Car");
    class_of = (Il2CppClass * (*)(Il2CppObject *)) wl3_il2cpp_export("il2cpp_object_get_class");
    assignable = (bool (*)(Il2CppClass *, Il2CppClass *))wl3_il2cpp_export("il2cpp_class_is_assignable_from");
    if (!xp_updated_m || !level_up_m || !xp_to_level_m || !is_server_m || !car_class || !class_of || !assignable) {
        wl3_log("shared_xp post_init FAIL: Pc.CallRpcXpUpdated=%p Pc.LevelUp_Server=%p LevelXpTable.GetXpToLevel=%p "
                "NetworkUtils.get_IsServer=%p Car=%p il2cpp exports=%d; the option stays off the tab",
                (void *)xp_updated_m, (void *)level_up_m, (void *)xp_to_level_m, (void *)is_server_m, (void *)car_class,
                class_of && assignable);
        return 0;
    }
    tick_slot = wl3_mo_add_tick_observer(tick);
    if (!tick_slot) {
        wl3_log("shared_xp post_init FAIL: mod_options' frame tick observers are all taken; the option stays off the tab");
        return 0;
    }
    wl3_mo_provide(WL3_MO_SHARED_XP, &shared_xp);
    wl3_log("shared_xp ready: with the host's \"Shared XP\" on, everyone in the party below the highest XP is raised to it "
            "once XP grants have stopped for %u frames (at most %u frames after the first), at the end of each load or "
            "area change and when the option is turned on; lines in a %u-line burst, one per %u ms after it, at most %u",
            WL3_SXP_QUIET_FRAMES, WL3_SXP_CAP_FRAMES, WL3_TURNLOG_BURST, WL3_TURNLOG_REFILL_MS, WL3_TURNLOG_TOTAL);
    return 1;
}

/* hookgen.py 'Pc$$CmdAddXp' --min 5 --expect 22: mov [rsp+8],rbx; mov [rsp+10h],rsi; push rdi; sub rsp,40h;
 * cmp byte [rip+3399724h],0 (its metadata flag at 0x183B86CCA, which makes the window unique). */
static const unsigned char add_expected[] = {0x48, 0x89, 0x5c, 0x24, 0x08, 0x48, 0x89, 0x74, 0x24, 0x10, 0x57,
                                             0x48, 0x83, 0xec, 0x40, 0x80, 0x3d, 0x24, 0x97, 0x39, 0x03, 0x00};
static const wl3_hook hooks[] = {
    {{"shared_xp.cmd_add_xp", CMD_ADD_XP_RVA, add_expected, NULL, sizeof(add_expected), NULL, 0}, 5, (void *)add_detour,
     &add_original},
};
static const wl3_offset_check offsets[] = {
    {"", "Pc", "xp", PC_XP},
    {"", "Mob", "level", MOB_LEVEL},
    {"", "Mob", "stats", MOB_STATS},
    {"UnityEngine.Networking", "NetworkBehaviour", "m_MyView", BEHAVIOUR_VIEW},
    {"UnityEngine.Networking", "NetworkIdentity", "m_NetId", IDENTITY_NET_ID},
};
static const char *const deps[] = {"ui_api", "mod_options"};
static wl3_feature shared_xp = {"shared_xp", 0, NULL, 0, hooks, WL3_COUNT(hooks), offsets, WL3_COUNT(offsets), post, deps,
                                WL3_COUNT(deps), 0, 0};
WL3_REGISTER(shared_xp);
