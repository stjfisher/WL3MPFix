/* retrain_guard: PartyMemberTrade.DoRetrainFX levels up only characters that can still be levelled up, and a save load
 * empties the retrain lists, so a stale retrain entry can't throw.
 *
 * Base game (re/out/s10squad_mod.c, s10squad_retrain.c, s10squad_pmt.c, s10squad_stats.c, t115_levelup.c):
 * - PartyMemberTrade.OnPCModified (0x2B8ECB0) appends a retrained PC to pcsRetrained, or the event's PcData to
 *   pcDataRetrained when the PC is gone, with or without a trade open. EventInfo_PCModified is local, so each peer
 *   keeps its own lists. Only DoStartPartyTrade (0x2B8D220) and DoRetrainFX empty them (DoRetrainRemovedPCs, 0x2B8D080,
 *   takes out the characters a trade removes).
 * - CancelTrade (0x2B8BF40) and DoFinalizeTrade (0x2B8C860) run DoRetrainFX (0x2B8CD50) 0.5 s later through
 *   LifeCycleManager.CallAfterGameTimeSeconds. DoRetrainFX calls Pc.DoLevelUp(level, 0, 0, fanfare) on each
 *   pcsRetrained entry, then on the Game.pcs member whose DisplayName equals each record's displayName, and clears both
 *   lists only after both loops.
 * - It throws on a null entry, Pc.DoLevelUp (0x7EE840) on a null Mob.stats, Stats.RecalculateAllStatsPc (0x105CB40) on
 *   a PC a load tore down (seen in the field; which field is null there isn't logged), and the record loop on a null
 *   record, a missing Game or Game.pcs or a null Game.pcs element.
 *   LifeCycleManager.LateUpdate (0x2870300) has no handler round its timers, so a throw skips its removal pass:
 *   DoRetrainFX runs again every frame and the other game-time timers misfire or starve.
 * Guard: DoRetrainFX's entry hook first removes what it can't level up: each pcsRetrained entry that is null, destroyed,
 * outside Game.pcs or without Stats, and each null record (every record while Game.pcs is missing or holds a member
 * DoLevelUp can't take). What stays is a live party member with its Stats, as after a retrain in the squad screen.
 * Load clear: TransitionManager.OnClientStartFadeDown (0x9AA760, which TransitionManager.Init subscribes; the host runs
 * it through its local client) clears both lists when the message's To.TransitionType is SaveGameRestore.
 * LoadSavedGameRoutine calls TransitionData.SetSaveGame before OnServerExitGameplayAndReEnter sends
 * GlobalEventInfo_TransitioningStartFadeDown with TransitionManager.To (re/out/t115_exit.c, t115_reenter.c,
 * t115_tminit.c); area travel sends LevelLoad. A guest's own To isn't set from that message, so
 * EventInfo_SceneChangingCleanup.isNewSession can't tell a guest that a save is loading. A load from the main menu or
 * the lobby sends no fade-down.
 * The lists are local and nothing goes on the wire. */
#include "../core/framework.h"
#include "../core/il2cpp.h"
#include "../game/players.h"
#include "retrain_guard_api.h"
#include "ui_api.h"
#include <string.h>

#define F(t, p, o) (*(t *)((unsigned char *)(p) + (o)))
#define OBJECT_NATIVE 0x10u
#define BEHAVIOUR_VIEW 0x28u
#define IDENTITY_NET_ID 0x34u
#define GAME_PCS 0x78u
#define MOB_STATS 0xB0u
#define PC_RUNTIME_ID 0x360u
#define RECORD_NAME 0x30u
#define TRADE_PCS 0x30u
#define TRADE_RECORDS 0x38u
#define FADE_TO 0x20u
#define TRANSITION_TYPE 0x10u
#define TRANSITION_SAVE_GAME_RESTORE 2
#define LIST_ITEMS 0x10u
#define LIST_SIZE 0x18u
#define ARRAY_LENGTH 0x18u
#define ARRAY_ITEMS 0x20u
#define NAME_BYTES 64u
#define PARTY_FACTS 64

typedef void (*fx_fn)(void *, const MethodInfo *);
typedef void (*fade_fn)(void *, void *, const MethodInfo *);
typedef const void *(*class_type_fn)(Il2CppClass *);
typedef void *(*type_object_fn)(const void *);

static wl3_feature retrain_guard;
static fx_fn fx_original;
static fade_fn fade_original;
static Il2CppClass *trade_class, *game_class;
static FieldInfo *game_instance;
static const MethodInfo *find_all_m;
static class_type_fn class_type;
static type_object_fn type_object;
static unsigned lines_written;

static bool alive(void *o) { return o && F(void *, o, OBJECT_NATIVE) != NULL; }
static int list_size(void *list) {
    int n = list ? F(int, list, LIST_SIZE) : 0;
    return n > 0 ? n : 0;
}
static void *list_item(void *list, int i) {
    void *items = F(void *, list, LIST_ITEMS);
    return items && (size_t)i < F(size_t, items, ARRAY_LENGTH) ? F(void *, items, ARRAY_ITEMS + (size_t)i * sizeof(void *)) : NULL;
}
static bool in_list(void *list, const void *o) {
    for (int i = 0, n = list_size(list); i < n; ++i)
        if (list_item(list, i) == o) return true;
    return false;
}
static bool remove_at(void *list, int index) {
    void *args[1] = {&index};
    return wl3_ui_invoke_quiet(wl3_ui_method(list, "RemoveAt", 1), list, args, NULL) != 0;
}
static bool clear(void *list) { return !list || wl3_ui_invoke_quiet(wl3_ui_method(list, "Clear", 0), list, NULL, NULL) != 0; }

static void *party_list(void) {
    void *game = NULL;
    return wl3_static_read(game_class, game_instance, &game) && game ? F(void *, game, GAME_PCS) : NULL;
}
static wl3_rg_pc_facts facts_of(void *pc, void *party) {
    wl3_rg_pc_facts f;
    f.present = pc != NULL;
    f.alive = alive(pc);
    f.in_party = pc && in_list(party, pc);
    f.has_stats = pc && alive(F(void *, pc, MOB_STATS));
    return f;
}
static wl3_rg_party party_of(void *party) {
    wl3_rg_pc_facts members[PARTY_FACTS];
    int i, n = list_size(party);
    bool listed = party && n <= PARTY_FACTS;
    for (i = 0; listed && i < n; ++i) members[i] = facts_of(list_item(party, i), party);
    return wl3_rg_party_state(members, listed ? (size_t)n : 0u, listed);
}
static wl3_rg_dropped_pc dropped_pc(void *pc, wl3_rg_verdict why) {
    wl3_rg_dropped_pc d = {why, 0u, -1};
    void *view = pc ? F(void *, pc, BEHAVIOUR_VIEW) : NULL;
    if (view) d.net = F(uint32_t, view, IDENTITY_NET_ID);
    if (pc) d.runtime = F(int, pc, PC_RUNTIME_ID);
    return d;
}

static void report(wl3_rg_line *line) {
    char text[768];
    wl3_log_cap_verdict verdict = wl3_log_cap_admit(lines_written, WL3_RG_LOG_LIMIT);
    if (verdict == WL3_LOG_CAP_DROP) return;
    ++lines_written;
    line->last = verdict == WL3_LOG_CAP_WRITE_LAST;
    (void)wl3_rg_format(text, sizeof(text), line);
    wl3_log("retrain_guard: %s", text);
}

static void prune(void *trade) {
    void *pcs = F(void *, trade, TRADE_PCS), *records = F(void *, trade, TRADE_RECORDS), *party = party_list();
    wl3_rg_party state = party_of(party);
    wl3_rg_dropped_pc named_pcs[WL3_RG_NAMED];
    wl3_rg_dropped_record named_records[WL3_RG_NAMED];
    char names[WL3_RG_NAMED][NAME_BYTES];
    wl3_rg_line line;
    int i, n;
    memset(&line, 0, sizeof(line));
    line.pcs = named_pcs;
    line.records = named_records;
    for (i = 0, n = list_size(pcs); i < n; ++i) {
        void *pc = list_item(pcs, i);
        wl3_rg_verdict why = wl3_rg_pc_verdict(facts_of(pc, party), state);
        if (why == WL3_RG_KEEP) continue;
        if (line.pcs_dropped < WL3_RG_NAMED) named_pcs[line.pcs_dropped] = dropped_pc(pc, why);
        ++line.pcs_dropped;
    }
    line.pcs_total = (size_t)n;
    for (i = 0, n = list_size(records); i < n; ++i) {
        void *record = list_item(records, i);
        wl3_rg_verdict why = wl3_rg_record_verdict(record != NULL, state);
        if (why == WL3_RG_KEEP) continue;
        if (line.records_dropped < WL3_RG_NAMED) {
            names[line.records_dropped][0] = 0;
            if (record) wl3_ui_utf8(F(void *, record, RECORD_NAME), names[line.records_dropped], NAME_BYTES);
            named_records[line.records_dropped].why = why;
            named_records[line.records_dropped].name = names[line.records_dropped];
        }
        ++line.records_dropped;
    }
    line.records_total = (size_t)n;
    if (!line.pcs_dropped && !line.records_dropped) return;
    for (i = list_size(pcs) - 1; i >= 0; --i)
        if (wl3_rg_pc_verdict(facts_of(list_item(pcs, i), party), state) != WL3_RG_KEEP && !remove_at(pcs, i)) ++line.unremoved;
    for (i = list_size(records) - 1; i >= 0; --i)
        if (wl3_rg_record_verdict(list_item(records, i) != NULL, state) != WL3_RG_KEEP && !remove_at(records, i)) ++line.unremoved;
    report(&line);
}

static void fx_detour(void *trade, const MethodInfo *m) {
    if (wl3_feature_active(&retrain_guard) && trade) prune(trade);
    fx_original(trade, m);
}

static int clear_all(wl3_rg_cleared *c) {
    void *args[1], *found = NULL;
    size_t i, n;
    if (!(args[0] = type_object(class_type(trade_class))) || !wl3_ui_invoke_quiet(find_all_m, NULL, args, &found) || !found) return 0;
    for (i = 0, n = F(size_t, found, ARRAY_LENGTH); i < n; ++i) {
        void *trade = F(void *, found, ARRAY_ITEMS + i * sizeof(void *)), *pcs, *records;
        if (!trade) continue;
        pcs = F(void *, trade, TRADE_PCS);
        records = F(void *, trade, TRADE_RECORDS);
        c->characters += (size_t)list_size(pcs);
        c->records += (size_t)list_size(records);
        if (!clear(pcs) || !clear(records)) return 0;
        ++c->trades;
    }
    return 1;
}
int wl3_retrain_guard_clear(wl3_rg_occasion occasion) {
    wl3_rg_cleared c = {0, 0, 0};
    char text[320];
    bool done;
    if (!wl3_feature_active(&retrain_guard)) return 0;
    done = clear_all(&c) != 0;
    if (wl3_rg_format_clear(text, sizeof(text), occasion, done, &c, wl3_local_faction() == 0)) wl3_log("retrain_guard: %s", text);
    return done;
}

static void fade_detour(void *manager, void *msg, const MethodInfo *m) {
    void *to = msg ? F(void *, msg, FADE_TO) : NULL;
    if (wl3_feature_active(&retrain_guard) && to && F(int, to, TRANSITION_TYPE) == TRANSITION_SAVE_GAME_RESTORE)
        (void)wl3_retrain_guard_clear(WL3_RG_ON_SAVE_LOAD);
    fade_original(manager, msg, m);
}

static int post(void) {
    trade_class = wl3_class("InXile.Trade", "PartyMemberTrade");
    game_class = wl3_class("", "Game");
    game_instance = game_class ? wl3_static_field(game_class, "instance") : NULL;
    find_all_m = wl3_method(wl3_class("UnityEngine", "Object"), "FindObjectsOfType", 1);
    class_type = (class_type_fn)wl3_il2cpp_export("il2cpp_class_get_type");
    type_object = (type_object_fn)wl3_il2cpp_export("il2cpp_type_get_object");
    if (!trade_class || !game_instance || !find_all_m || !class_type || !type_object || !wl3_list_field_layout_ok(trade_class, "pcsRetrained") ||
        !wl3_list_field_layout_ok(trade_class, "pcDataRetrained") || !wl3_list_field_layout_ok(game_class, "pcs")) {
        wl3_log("retrain_guard post_init FAIL: PartyMemberTrade, Game.instance, Object.FindObjectsOfType, an il2cpp export or a List<T> layout "
                "(_items 0x10, _size 0x18) of pcsRetrained, pcDataRetrained or Game.pcs not resolved");
        return 0;
    }
    wl3_log("retrain_guard ready: PartyMemberTrade.DoRetrainFX skips retrained characters that are destroyed, outside Game.pcs or without "
            "Stats, and empty character records, so a stale entry can't make it throw every frame; a save load clears the retrain lists");
    return 1;
}

/* hookgen 'InXile.Trade.PartyMemberTrade$$DoRetrainFX' --min 5 --expect 24 (1 alias): 2B8CD50 mov [rsp+8],rcx (5 stolen) /
 * push rsi / sub rsp,80h / cmp byte [rip+10757BDh],0 / mov rsi,rcx / jne */
static const unsigned char fx_expected[] = {0x48, 0x89, 0x4c, 0x24, 0x08, 0x56, 0x48, 0x81, 0xec, 0x80, 0x00, 0x00,
                                            0x00, 0x80, 0x3d, 0xbd, 0x57, 0x07, 0x01, 0x00, 0x48, 0x8b, 0xf1, 0x75};
/* hookgen 'TransitionManager$$OnClientStartFadeDown' --min 5 --expect 24 (1 alias): 9AA760 mov [rsp+10h],rbx (5 stolen) /
 * mov [rsp+18h],rsi / push rdi / sub rsp,20h / cmp byte [rip+31DD87Fh],0 / mov rbx,rdx */
static const unsigned char fade_expected[] = {0x48, 0x89, 0x5c, 0x24, 0x10, 0x48, 0x89, 0x74, 0x24, 0x18, 0x57, 0x48,
                                              0x83, 0xec, 0x20, 0x80, 0x3d, 0x7f, 0xd8, 0x1d, 0x03, 0x00, 0x48, 0x8b};
static const wl3_hook hooks[] = {
    {{"PartyMemberTrade$$DoRetrainFX (retrain_guard)", 0x2B8CD50, fx_expected, NULL, sizeof(fx_expected), NULL, 0}, 5, (void *)fx_detour, &fx_original},
    {{"TransitionManager$$OnClientStartFadeDown (retrain_guard)", 0x9AA760, fade_expected, NULL, sizeof(fade_expected), NULL, 0}, 5,
     (void *)fade_detour, &fade_original},
};
static const wl3_offset_check offsets[] = {
    {"UnityEngine", "Object", "m_CachedPtr", OBJECT_NATIVE},
    {"UnityEngine.Networking", "NetworkBehaviour", "m_MyView", BEHAVIOUR_VIEW},
    {"UnityEngine.Networking", "NetworkIdentity", "m_NetId", IDENTITY_NET_ID},
    {"", "Game", "pcs", GAME_PCS},
    {"", "Mob", "stats", MOB_STATS},
    {"", "Pc", "runtimeUniqueId", PC_RUNTIME_ID},
    {"InXile.SaveLoad.SaveDatas", "PcData", "displayName", RECORD_NAME},
    {"InXile.Trade", "PartyMemberTrade", "pcsRetrained", TRADE_PCS},
    {"InXile.Trade", "PartyMemberTrade", "pcDataRetrained", TRADE_RECORDS},
    {"", "GlobalEventInfo_TransitioningStartFadeDown", "To", FADE_TO},
    {"InXile.Transitions", "TransitionData", "TransitionType", TRANSITION_TYPE},
};
static const char *const deps[] = {"ui_api"};
static wl3_feature retrain_guard = {"retrain_guard", 0, NULL, 0, hooks, WL3_COUNT(hooks), offsets, WL3_COUNT(offsets), post, deps, WL3_COUNT(deps), 0, 0};
WL3_REGISTER(retrain_guard);
