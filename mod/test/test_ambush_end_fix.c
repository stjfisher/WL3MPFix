/* ambush_end_fix: the rules and the lines; then the real Shutdown hook inside models of the base game's
 * AIBehaviour.AiUpdate and AIBehaviour_Base.Clear, of the commands that list an ambush or a move, and of Mob.RpcEndCombat,
 * around models of AIAction_Ambush's Activate, IsComplete, OnServerUpdate and Shutdown and of the handlers of their
 * events, each scenario with the feature off (the base game) and on, on the host and on a guest; post_init and the
 * descriptor; and, against GameAssembly.dll (the first argument), the hook window and the base game's code the hook and
 * its lines rely on.
 * Usage: test_ambush_end_fix [GameAssembly.dll]. */
#include <windows.h>
#include "../src/features/ambush_end_fix.c"
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const char *scenario = "";
static int checks, failures;
#define CHECK(expr)                                                                                                       \
    do {                                                                                                                  \
        ++checks;                                                                                                         \
        if (!(expr)) {                                                                                                    \
            printf("FAIL ambush_end_fix %s: %s (line %d)\n", scenario, #expr, __LINE__);                                 \
            ++failures;                                                                                                   \
        }                                                                                                                 \
    } while (0)

/* ---- the game's layouts (dump.cs) and return addresses ---- */
#define G_ACTION_MOB 0x10u
#define G_ACTION_INITIALIZED 0x20u
#define G_ACTION_ACTIVE 0x21u
#define G_AMBUSH_COMPLETE 0x40u
#define G_AMBUSH_ENEMY 0x50u
#define G_MOB_IN_COMBAT 0x84u
#define G_MOB_ZONE 0x88u
#define G_MOB_ACTION_STATE 0x120u
#define G_MOB_CHAIN 0x1E2u
#define G_OBJECT_NATIVE 0x10u
#define G_BEHAVIOUR_VIEW 0x28u
#define G_IDENTITY_NET_ID 0x34u
#define SHUTDOWN_RVA 0xEAC420u
#define DO_SHUTDOWN_RVA 0xEB3C10u
#define OP_EQUALITY_RVA 0x25451A0u
#define RET_AI_UPDATE 0xEBE1EDu
#define RET_BASE_CLEAR 0xEBE6E0u
#define RET_NO_FIGHT_BRANCH 0xEAC35Eu
#define STATE_STARTED 1
#define STATE_FINISHED 4

/* ---- stand-ins ---- */
#define MANAGED_NRE 0xE04E5245u
typedef struct {
    unsigned char raw[0x300];
    unsigned char identity[0x40];
    unsigned char native_token;
    char name[32];
} fmob;
typedef struct {
    unsigned char raw[0x20];
    unsigned char native_token;
} fzone;
typedef enum { K_AMBUSH, K_AOO, K_MOVE, K_SHOT } fkind;
typedef struct {
    unsigned char raw[0x60];
    fkind kind;
    int updates, trigger_at;
} faction;
#define AI_ROOM 8
typedef struct {
    fmob *mob;
    faction *items[AI_ROOM];
    int count;
} fai;
#define POOL 64
static char ambush_klass[] = "AIAction_Ambush", aoo_klass[] = "AIAction_AttackOfOpportunity", move_klass[] = "AIAction_Path",
            shot_klass[] = "AIAction_Attack";
static fmob pc;
static fzone zone;
static fai explore_ai, combat_ai;
static faction pool[POOL];
static int pooled;
static bool server = true;

/* What the game would show: each event's publish and its handlers' effects (the status display's ambush icon,
 * ReactionBarkController.OnMobExecutedAmbush's barks for this PC, Mob.OnChainAmbushEnded and the NPCs' chain waits).
 * Only the one PC is modelled, so the executed-ambush bark of a mob that isn't a Pc isn't. */
typedef struct {
    int nres, entered, exited_live, exited_null, executed, not_executed, chain_ended, ambush_barks, aoo_barks, npc_waits_ended, attacks,
        enter_sounds;
    bool icon;
} fgame;
static fgame game;
static fmob *pending_rearm;

static bool active = true;
static uint32_t fake_caller;
static char log_text[16384];
static int lines;
static uint64_t now_ms = 1000;
int wl3_feature_active(const wl3_feature *f) { return f == &ambush_end_fix && active; }
void wl3_log(const char *fmt, ...) {
    va_list a;
    size_t used = strlen(log_text);
    va_start(a, fmt);
    vsnprintf(log_text + used, sizeof(log_text) - used, fmt, a);
    va_end(a);
    used = strlen(log_text);
    if (used + 1 < sizeof(log_text)) {
        log_text[used] = '\n';
        log_text[used + 1] = 0;
    }
    ++lines;
}
static bool logged(const char *text) { return strstr(log_text, text) != NULL; }
static int count_of(const char *text) {
    int n = 0;
    for (const char *p = log_text; (p = strstr(p, text)) != NULL; p += strlen(text)) ++n;
    return n;
}
static uint64_t fake_clock(void) { return now_ms; }
DWORD wl3_rva_of(const void *address) {
    (void)address;
    return fake_caller;
}
static char object_klass, name_method;
static bool names_bound = true;
Il2CppClass *wl3_class(const char *ns, const char *name) {
    return !strcmp(ns, "UnityEngine") && !strcmp(name, "Object") ? (Il2CppClass *)&object_klass : NULL;
}
const MethodInfo *wl3_method(Il2CppClass *k, const char *name, int argc) {
    return names_bound && k == (Il2CppClass *)&object_klass && !strcmp(name, "get_name") && !argc ? (const MethodInfo *)&name_method : NULL;
}
static Il2CppClass *fake_object_class(Il2CppObject *o) { return o ? *(Il2CppClass **)o : NULL; }
static const char *fake_class_name(Il2CppClass *k) { return (const char *)k; }
FARPROC wl3_il2cpp_export(const char *name) {
    if (!names_bound) return NULL;
    if (!strcmp(name, "il2cpp_object_get_class")) return (FARPROC)fake_object_class;
    if (!strcmp(name, "il2cpp_class_get_name")) return (FARPROC)fake_class_name;
    return NULL;
}
int wl3_ui_invoke_quiet(const MethodInfo *m, void *object, void **args, void **result) {
    (void)args;
    *result = m == (const MethodInfo *)&name_method && object ? ((fmob *)object)->name : NULL;
    return *result != NULL;
}
void wl3_ui_utf8(void *s, char *out, size_t n) { snprintf(out, n, "%s", s ? (const char *)s : ""); }

/* ---- the base game's code, as decompiled ---- */
static void raise_nre(void) { RaiseException(MANAGED_NRE, 0, 0, NULL); }
static int nre_filter(EXCEPTION_POINTERS *p) {
    return p->ExceptionRecord->ExceptionCode == MANAGED_NRE ? EXCEPTION_EXECUTE_HANDLER : EXCEPTION_CONTINUE_SEARCH;
}
static bool unity_alive(const void *o) { return o && F(void *, o, G_OBJECT_NATIVE) != NULL; }
static fmob *mob_of(const faction *a) { return F(fmob *, a, G_ACTION_MOB); }

/* The exit event's handlers; ReactionBarkController.OnMobExecutedAmbush (0x180AF39D0): for its own mob and
 * ExecutedAmbush, a Pc's attack of opportunity tries bark 0x3B, anything else bark 0xC. */
static void publish_exited(fmob *mob, bool executed, bool aoo) {
    if (!mob) {
        ++game.exited_null;
        return;
    }
    ++game.exited_live;
    if (executed) ++game.executed;
    else ++game.not_executed;
    if (mob == &pc) {
        game.icon = false;
        if (executed && aoo) ++game.aoo_barks;
        else if (executed) ++game.ambush_barks;
    }
}
static void publish_chain_ended(fmob *mob) {
    ++game.chain_ended;
    ++game.npc_waits_ended;
    if (mob == &pc) F(bool, &pc, G_MOB_CHAIN) = false;
}
/* AIAction_Ambush.Shutdown (0x180EAC420). */
static void model_shutdown(void *self, const MethodInfo *m) {
    faction *a = self;
    fmob *mob = mob_of(a);
    (void)m;
    publish_exited(mob, F(bool, a, G_AMBUSH_COMPLETE), a->kind == K_AOO);
    if (!mob) raise_nre();
    if (F(bool, mob, G_MOB_CHAIN)) publish_chain_ended(mob);
    F(void *, a, G_ACTION_MOB) = NULL;
    F(void *, a, G_AMBUSH_ENEMY) = NULL;
}
/* AIAction_Attack.Shutdown's Chain Ambush branch: a kill re-arms through CallCmdAmbush, with no fight test. */
static void shot_shutdown(faction *a) {
    pending_rearm = mob_of(a);
    F(void *, a, G_ACTION_MOB) = NULL;
}
static void v_shutdown(faction *a) {
    switch (a->kind) {
    case K_AMBUSH:
    case K_AOO: shutdown_detour(a, NULL); break;
    case K_SHOT: shot_shutdown(a); break;
    case K_MOVE: break;
    }
}
/* AIAction_Ambush.OnServerUpdate (0x180EABC60): the no-fight branch, a trigger (CallCmdAttack, then complete) once an
 * enemy walks into the cone, otherwise a watch. */
static void model_server_update(faction *a) {
    fmob *mob = mob_of(a);
    if (!mob) raise_nre();
    if (!unity_alive(F(void *, mob, G_MOB_ZONE))) {
        fake_caller = RET_NO_FIGHT_BRANCH;
        v_shutdown(a);
        return;
    }
    if (a->trigger_at && ++a->updates >= a->trigger_at) {
        F(bool, mob, G_MOB_CHAIN) = true;
        ++game.attacks;
        F(bool, a, G_AMBUSH_COMPLETE) = true;
    }
}
/* AIAction_Ambush.IsComplete (0x180EABAE0). */
static bool model_is_complete(faction *a) {
    fmob *mob = mob_of(a);
    int32_t state;
    if (!unity_alive(mob)) {
        F(bool, a, G_AMBUSH_COMPLETE) = true;
        return true;
    }
    state = F(int32_t, mob, G_MOB_ACTION_STATE);
    if (state >= 1 && state <= 3) {
        F(bool, a, G_AMBUSH_COMPLETE) = true;
        return true;
    }
    return F(bool, a, G_AMBUSH_COMPLETE);
}
static bool v_is_complete(faction *a) {
    switch (a->kind) {
    case K_AMBUSH:
    case K_AOO: return model_is_complete(a);
    case K_SHOT: return a->trigger_at && a->updates >= a->trigger_at;
    case K_MOVE: return a->updates >= 3;
    }
    return false;
}
/* AIAction.DoUpdate (0x180EB3CF0): OnServerUpdate only on the server; AIAction_Ambush overrides no OnClientUpdate. */
static void v_update(faction *a) {
    switch (a->kind) {
    case K_AMBUSH:
    case K_AOO:
        if (server) model_server_update(a);
        break;
    case K_SHOT:
    case K_MOVE: ++a->updates; break;
    }
}
/* AIAction_Ambush.Activate (0x180EAB6E0). */
static void v_activate(faction *a) {
    F(bool, a, G_ACTION_ACTIVE) = true;
    if ((a->kind == K_AMBUSH || a->kind == K_AOO) && !F(bool, a, G_AMBUSH_COMPLETE)) {
        ++game.entered;
        ++game.enter_sounds;
        if (mob_of(a) == &pc) game.icon = true;
    }
}
static void remove_item(fai *ai, faction *a) {
    for (int i = 0; i < ai->count; ++i)
        if (ai->items[i] == a) {
            memmove(ai->items + i, ai->items + i + 1, (size_t)(ai->count - i - 1) * sizeof(ai->items[0]));
            --ai->count;
            return;
        }
}
/* AIBehaviour.AiUpdate (0x180EBE100): from the top, init, activate, then update the first incomplete action, or shut a
 * complete one down (AIAction.DoShutdown's tail jump into Shutdown) and remove it. */
static void ai_update(fai *ai) {
    for (int i = ai->count - 1; i >= 0; --i) {
        faction *a = ai->items[i];
        if (!F(bool, a, G_ACTION_INITIALIZED)) {
            F(void *, a, G_ACTION_MOB) = ai->mob;
            F(bool, a, G_ACTION_INITIALIZED) = true;
        }
        if (!F(bool, a, G_ACTION_ACTIVE)) v_activate(a);
        if (!v_is_complete(a)) {
            v_update(a);
            return;
        }
        fake_caller = RET_AI_UPDATE;
        v_shutdown(a);
        if (i < ai->count) remove_item(ai, a);
    }
}
/* AIBehaviour_Base.Clear (0x180EBE5C0): every action shut down from the top, the list cleared only after the loop. */
static void ai_clear(fai *ai) {
    for (int i = ai->count - 1; i >= 0; --i) {
        fake_caller = RET_BASE_CLEAR;
        v_shutdown(ai->items[i]);
    }
    ai->count = 0;
}
static faction *new_action(fkind kind) {
    faction *a;
    CHECK(pooled < POOL);
    if (pooled >= POOL) abort();
    a = &pool[pooled++];
    memset(a, 0, sizeof(*a));
    a->kind = kind;
    F(void *, a, 0) = kind == K_AMBUSH ? ambush_klass : kind == K_AOO ? aoo_klass : kind == K_MOVE ? move_klass : shot_klass;
    return a;
}
static void add(fai *ai, faction *a) { ai->items[ai->count++] = a; }
/* AIBehaviour_Base.CommandAmbush (0x180EBFC20) and the commands that clear before listing their action. */
static void command(fai *ai, fkind kind) {
    ai_clear(ai);
    add(ai, new_action(kind));
    if (kind == K_AMBUSH) F(int32_t, ai->mob, G_MOB_ACTION_STATE) = STATE_FINISHED;
}
/* Mob.GetActiveAI (0x18081F350). */
static fai *active_ai(fmob *mob) {
    return F(bool, mob, G_MOB_IN_COMBAT) && unity_alive(F(void *, mob, G_MOB_ZONE)) ? &combat_ai : &explore_ai;
}
/* Mob.RpcEndCombat (0x18082E7D0): inCombat cleared, combatAi.Clear, then EndCombat_Client nulls combatZone. */
static void end_combat(fmob *mob) {
    F(bool, mob, G_MOB_IN_COMBAT) = false;
    ai_clear(&combat_ai);
    F(void *, mob, G_MOB_ZONE) = NULL;
}
/* What a frame's managed handler (UNET's message loop, LifeCycleManager.Update) does with a throw: logs it and goes on. */
typedef enum { STEP_AI_UPDATE, STEP_COMMAND_MOVE, STEP_END_COMBAT, STEP_REARM, STEP_TURN_START } fstep;
static bool run(fstep step) {
    __try {
        switch (step) {
        case STEP_AI_UPDATE: ai_update(active_ai(&pc)); break;
        case STEP_COMMAND_MOVE: command(active_ai(&pc), K_MOVE); break;
        case STEP_END_COMBAT: end_combat(&pc); break;
        case STEP_REARM:
            if (pending_rearm) command(active_ai(pending_rearm), K_AMBUSH);
            pending_rearm = NULL;
            break;
        case STEP_TURN_START: F(int32_t, &pc, G_MOB_ACTION_STATE) = STATE_STARTED; break;
        }
        return true;
    } __except (nre_filter(GetExceptionInformation())) {
        ++game.nres;
        return false;
    }
}
static void frames(int n) {
    for (int i = 0; i < n; ++i) {
        now_ms += 16;
        (void)run(STEP_AI_UPDATE);
    }
}

static void reset(const char *name, bool on) {
    scenario = name;
    active = on;
    server = true;
    memset(&pc, 0, sizeof(pc));
    memset(&zone, 0, sizeof(zone));
    memset(&explore_ai, 0, sizeof(explore_ai));
    memset(&combat_ai, 0, sizeof(combat_ai));
    memset(&game, 0, sizeof(game));
    memset(&rate, 0, sizeof(rate));
    pooled = 0;
    skipped = 0;
    pending_rearm = NULL;
    snprintf(pc.name, sizeof(pc.name), "Nova");
    F(void *, &pc, G_OBJECT_NATIVE) = &pc.native_token;
    F(void *, &zone, G_OBJECT_NATIVE) = &zone.native_token;
    F(void *, &pc, G_BEHAVIOUR_VIEW) = pc.identity;
    F(uint32_t, pc.identity, G_IDENTITY_NET_ID) = 1843u;
    explore_ai.mob = combat_ai.mob = &pc;
    shutdown_original = model_shutdown;
    clock_ms = fake_clock;
    names_bound = true;
    (void)post();
    log_text[0] = 0;
    lines = 0;
}
static void in_fight(void) {
    F(bool, &pc, G_MOB_IN_COMBAT) = true;
    F(void *, &pc, G_MOB_ZONE) = &zone;
}
static bool same_game(const fgame *a, const fgame *b) {
    return a->nres == b->nres && a->entered == b->entered && a->exited_live == b->exited_live && a->exited_null == b->exited_null &&
           a->executed == b->executed && a->not_executed == b->not_executed && a->chain_ended == b->chain_ended &&
           a->ambush_barks == b->ambush_barks && a->aoo_barks == b->aoo_barks && a->npc_waits_ended == b->npc_waits_ended &&
           a->attacks == b->attacks && a->enter_sounds == b->enter_sounds && a->icon == b->icon;
}

/* ---- the rules ---- */
static bool named(uint32_t rva, const char *name) {
    const char *got = wl3_aef_caller_name(rva);
    return got && !strcmp(got, name);
}
static void rules(void) {
    char text[512];
    wl3_aef_who w = {"Nova", 1843u, 4, false, true, false};
    scenario = "rules: a shutdown is skipped only with no mob";
    CHECK(wl3_aef_shutdown_step(true, false) == WL3_AEF_SHUTDOWN_SKIP);
    CHECK(wl3_aef_shutdown_step(true, true) == WL3_AEF_SHUTDOWN_RUN);
    CHECK(wl3_aef_shutdown_step(false, false) == WL3_AEF_SHUTDOWN_RUN);
    scenario = "rules: only the no-fight branch's own Shutdown, with its mob, names the character";
    CHECK(wl3_aef_names_no_fight(true, true, RET_NO_FIGHT_BRANCH));
    CHECK(!wl3_aef_names_no_fight(false, true, RET_NO_FIGHT_BRANCH) && !wl3_aef_names_no_fight(true, false, RET_NO_FIGHT_BRANCH));
    CHECK(!wl3_aef_names_no_fight(true, true, RET_AI_UPDATE) && !wl3_aef_names_no_fight(true, true, RET_BASE_CLEAR) &&
          !wl3_aef_names_no_fight(true, true, RET_NO_FIGHT_BRANCH + 1u) && !wl3_aef_names_no_fight(true, true, 0));
    scenario = "rules: DoShutdown's callers by their return addresses";
    CHECK(named(RET_AI_UPDATE, "AIBehaviour.AiUpdate") && named(RET_BASE_CLEAR, "AIBehaviour_Base.Clear"));
    CHECK(named(0xEC5870u, "AIBehaviour.Clear") && named(0xEC5F00u, "AIBehaviour.RemoveActiveAction"));
    CHECK(named(0x1164A1Du, "AIBehaviour_CombatZone.AiUpdate"));
    CHECK(wl3_aef_caller_name(RET_AI_UPDATE - 5u) == NULL && wl3_aef_caller_name(RET_NO_FIGHT_BRANCH) == NULL && wl3_aef_caller_name(0) == NULL);
    {
        char unknown[512];
        wl3_aef_format_skipped(unknown, sizeof(unknown), "AIAction_Ambush", 0x123456u, 1, false);
        CHECK(strstr(unknown, "returned at once (1 on this peer)") && !strstr(unknown, "goes on to drop"));
    }
    scenario = "rules: the lines";
    CHECK(wl3_aef_format_no_fight(text, sizeof(text), &w) > 0 &&
          strstr(text, "\"Nova\" net=1843: AIAction_Ambush.OnServerUpdate found no fight and shuts the ambush down itself (inCombat=0 "
                       "combatActionState=4 isChainAmbushing=1; MobExitedAmbushMode, then MobEndedChainAmbush), leaving it listed with no mob") &&
          !strstr(text, "dropped"));
    w.chain = false;
    w.name = "";
    w.last = true;
    CHECK(wl3_aef_format_no_fight(text, sizeof(text), &w) > 0 && strstr(text, "\"?\" net=1843:") && strstr(text, "isChainAmbushing=0; MobExitedAmbushMode)") &&
          strstr(text, "later lines of ambush_end_fix are dropped"));
    CHECK(wl3_aef_format_skipped(text, sizeof(text), "AIAction_AttackOfOpportunity", RET_BASE_CLEAR, 3u, false) > 0 &&
          strstr(text, "AIAction_AttackOfOpportunity.Shutdown from AIBehaviour_Base.Clear on an action with no mob") &&
          strstr(text, "so AIBehaviour_Base.Clear goes on to drop it from the list (3 on this peer)") && !strstr(text, "dropped"));
    CHECK(wl3_aef_format_skipped(text, sizeof(text), NULL, 0x123u, 1u, true) > 0 && strstr(text, "?.Shutdown from the caller at return RVA 0x123") &&
          strstr(text, "later lines of ambush_end_fix are dropped"));
    CHECK(wl3_aef_format_skipped(text, 8, NULL, 0, 1u, false) == 7 && strlen(text) == 7);
    CHECK(wl3_aef_format_no_fight(NULL, 0, &w) == 0 && wl3_aef_format_skipped(NULL, 0, NULL, 0, 0, false) == 0);
}

/* ---- the incident: a Chain Ambush shot ends the fight and re-arms the ambush ---- */
static void chain_kill_ends_fight(const char *name, bool on) {
    faction *shot;
    reset(name, on);
    in_fight();
    F(bool, &pc, G_MOB_CHAIN) = true;
    shot = new_action(K_SHOT);
    add(&combat_ai, shot);
    F(void *, shot, G_ACTION_MOB) = &pc;
    F(bool, shot, G_ACTION_INITIALIZED) = true;
    F(bool, shot, G_ACTION_ACTIVE) = true;
    CHECK(run(STEP_END_COMBAT) && pending_rearm == &pc && combat_ai.count == 0 && !F(bool, &pc, G_MOB_IN_COMBAT));
    CHECK(run(STEP_REARM) && explore_ai.count == 1 && explore_ai.items[0]->kind == K_AMBUSH && F(int32_t, &pc, G_MOB_ACTION_STATE) == STATE_FINISHED);
}
static void incident(void) {
    faction *stray;
    fgame base_first;
    chain_kill_ends_fight("the incident, base game", false);
    stray = explore_ai.items[0];
    frames(1);
    CHECK(game.entered == 1 && game.exited_live == 1 && game.not_executed == 1 && game.chain_ended == 1 && !F(bool, &pc, G_MOB_CHAIN));
    CHECK(mob_of(stray) == NULL && explore_ai.count == 1 && game.nres == 0 && game.ambush_barks == 0 && game.aoo_barks == 0);
    base_first = game;
    frames(9);
    CHECK(game.nres == 9 && game.exited_null == 9 && explore_ai.count == 1 && explore_ai.items[0] == stray);
    CHECK(!run(STEP_COMMAND_MOVE) && game.nres == 10 && explore_ai.count == 1 && explore_ai.items[0] == stray);
    CHECK(lines == 0);

    chain_kill_ends_fight("the incident, fixed: the first update is the base game's own shutdown, with the naming line", true);
    stray = explore_ai.items[0];
    frames(1);
    CHECK(same_game(&game, &base_first) && game.not_executed == 1 && game.executed == 0 && game.ambush_barks == 0);
    CHECK(mob_of(stray) == NULL && explore_ai.count == 1 && !game.icon);
    CHECK(count_of("ambush_end_fix: \"Nova\" net=1843: AIAction_Ambush.OnServerUpdate found no fight and shuts the ambush down itself "
                   "(inCombat=0 combatActionState=4 isChainAmbushing=1; MobExitedAmbushMode, then MobEndedChainAmbush)") == 1 &&
          lines == 1);
    frames(1);
    scenario = "the incident, fixed: the next update's shutdown is the guard's, and the list drops the ambush";
    CHECK(explore_ai.count == 0 && game.nres == 0 && game.exited_null == 0 && game.exited_live == 1 && game.chain_ended == 1 && skipped == 1u);
    CHECK(count_of("ambush_end_fix: AIAction_Ambush.Shutdown from AIBehaviour.AiUpdate on an action with no mob") == 1 &&
          logged("so AIBehaviour.AiUpdate goes on to drop it from the list (1 on this peer)") && lines == 2);
    frames(10);
    scenario = "the incident, fixed: nothing more, and the character takes its next command";
    CHECK(game.nres == 0 && game.exited_live == 1 && game.entered == 1 && game.enter_sounds == 1 && lines == 2);
    CHECK(run(STEP_COMMAND_MOVE) && explore_ai.count == 1 && explore_ai.items[0]->kind == K_MOVE);
    frames(5);
    CHECK(game.nres == 0 && explore_ai.count == 0 && pool[pooled - 1].updates == 3);
    scenario = "the incident, fixed: the state left";
    CHECK(F(int32_t, &pc, G_MOB_ACTION_STATE) == STATE_FINISHED && !F(bool, &pc, G_MOB_CHAIN) && game.ambush_barks == 0 && game.attacks == 0);
}
static void command_between(void) {
    chain_kill_ends_fight("a command between the base game's shutdown and the next update: its Clear meets the guard", true);
    frames(1);
    CHECK(run(STEP_COMMAND_MOVE) && explore_ai.count == 1 && explore_ai.items[0]->kind == K_MOVE && game.nres == 0 && game.exited_null == 0);
    CHECK(count_of("AIAction_Ambush.Shutdown from AIBehaviour_Base.Clear on an action with no mob") == 1 && count_of("found no fight") == 1);
}
static void destroyed_zone(void) {
    for (int on = 0; on <= 1; ++on) {
        reset(on ? "a destroyed zone, fixed" : "a destroyed zone, base game", on != 0);
        F(void *, &pc, G_MOB_ZONE) = &zone;
        F(void *, &zone, G_OBJECT_NATIVE) = NULL;
        command(&explore_ai, K_AMBUSH);
        frames(3);
        CHECK(game.exited_live == 1 && game.exited_null == (on ? 0 : 2) && game.nres == (on ? 0 : 2) && explore_ai.count == (on ? 0 : 1));
        CHECK(count_of("found no fight") == on && count_of("on an action with no mob") == on);
    }
}
static void no_view(void) {
    chain_kill_ends_fight("a character with no NetworkIdentity reads net=0", true);
    F(void *, &pc, G_BEHAVIOUR_VIEW) = NULL;
    frames(2);
    CHECK(logged("ambush_end_fix: \"Nova\" net=0: AIAction_Ambush.OnServerUpdate found no fight") && explore_ai.count == 0 && game.nres == 0);
}

/* ---- a guest's copy: no OnServerUpdate, so the stray ambush waits for the next command's Clear ---- */
static fgame guest_run(bool on, int *list_after_frames) {
    chain_kill_ends_fight(on ? "a guest's copy, fixed" : "a guest's copy, base game", on);
    server = false;
    frames(5);
    *list_after_frames = explore_ai.count;
    CHECK(explore_ai.count == 1 && mob_of(explore_ai.items[0]) == &pc && game.exited_live == 0 && game.exited_null == 0);
    CHECK(run(STEP_COMMAND_MOVE) && explore_ai.count == 1 && explore_ai.items[0]->kind == K_MOVE);
    CHECK(game.exited_live == 1 && game.not_executed == 1 && game.exited_null == 0 && game.nres == 0 && lines == 0);
    return game;
}
static void guest(void) {
    int off_list = 0, on_list = 0;
    fgame off = guest_run(false, &off_list), on = guest_run(true, &on_list);
    scenario = "a guest's copy: the same events and list off and on";
    CHECK(same_game(&off, &on) && off_list == on_list);
}

/* ---- the guard: an ambush with no mob ---- */
static faction *stuck(fkind kind) {
    faction *a = new_action(kind);
    add(&explore_ai, a);
    F(bool, a, G_ACTION_INITIALIZED) = true;
    F(bool, a, G_ACTION_ACTIVE) = true;
    F(bool, a, G_AMBUSH_COMPLETE) = true;
    return a;
}
static void guard(void) {
    reset("the guard, base game: a stuck ambush raises every update and every command", false);
    (void)stuck(K_AMBUSH);
    frames(3);
    CHECK(game.nres == 3 && game.exited_null == 3 && explore_ai.count == 1);
    CHECK(!run(STEP_COMMAND_MOVE) && explore_ai.count == 1);

    reset("the guard: a stuck ambush is removed at the next update, with no event", true);
    (void)stuck(K_AMBUSH);
    frames(1);
    CHECK(game.nres == 0 && explore_ai.count == 0 && game.exited_live == 0 && game.exited_null == 0 && game.chain_ended == 0);
    CHECK(count_of("ambush_end_fix: AIAction_Ambush.Shutdown from AIBehaviour.AiUpdate on an action with no mob") == 1 && lines == 1);
    CHECK(run(STEP_COMMAND_MOVE) && explore_ai.count == 1 && explore_ai.items[0]->kind == K_MOVE);

    reset("the guard: a command clears a stuck attack of opportunity under a live action", true);
    (void)stuck(K_AOO);
    add(&explore_ai, new_action(K_MOVE));
    CHECK(run(STEP_COMMAND_MOVE) && explore_ai.count == 1 && explore_ai.items[0]->kind == K_MOVE && game.nres == 0 && game.exited_null == 0);
    CHECK(logged("AIAction_AttackOfOpportunity.Shutdown from AIBehaviour_Base.Clear on an action with no mob"));

    reset("the guard: a listed ambush that never got its mob is cleared by a command", true);
    add(&explore_ai, new_action(K_AMBUSH));
    CHECK(run(STEP_COMMAND_MOVE) && explore_ai.count == 1 && explore_ai.items[0]->kind == K_MOVE && game.nres == 0 && game.exited_null == 0);
    reset("the guard, base game: the same clear raises and lists nothing", false);
    add(&explore_ai, new_action(K_AMBUSH));
    CHECK(!run(STEP_COMMAND_MOVE) && explore_ai.count == 1 && explore_ai.items[0]->kind == K_AMBUSH && game.exited_null == 1);

    reset("the guard: the lines name another caller by its return RVA and a class the export doesn't give as ?", true);
    object_class = NULL;
    (void)stuck(K_AMBUSH);
    fake_caller = 0x4242u;
    shutdown_detour(explore_ai.items[0], NULL);
    CHECK(logged("ambush_end_fix: ?.Shutdown from the caller at return RVA 0x4242 on an action with no mob"));
}

/* ---- the cases the guard leaves as they were: the same events, state and list with the feature off and on ---- */
typedef struct {
    fgame game;
    int list, combat_list;
    int32_t state;
    bool chain;
} foutcome;
static foutcome outcome(void) {
    foutcome o;
    memset(&o, 0, sizeof(o));
    o.game = game;
    o.list = explore_ai.count;
    o.combat_list = combat_ai.count;
    o.state = F(int32_t, &pc, G_MOB_ACTION_STATE);
    o.chain = F(bool, &pc, G_MOB_CHAIN);
    return o;
}
static bool same(const foutcome *a, const foutcome *b) {
    return same_game(&a->game, &b->game) && a->list == b->list && a->combat_list == b->combat_list && a->state == b->state && a->chain == b->chain;
}
typedef enum { CASE_WATCH, CASE_TRIGGER, CASE_FIGHT_ENDS, CASE_TURN_START, CASE_REARM_IN_FIGHT, CASE_COUNT } fcase;
static const char *const case_names[CASE_COUNT] = {"unchanged: an in-fight ambush that watches", "unchanged: an ambush that ends by its own trigger",
                                                   "unchanged: a fight that ends with the character still in ambush",
                                                   "unchanged: an ambush that ends at the character's next turn start",
                                                   "unchanged: a Chain Ambush kill of an enemy who isn't the last re-arms in the fight"};
static foutcome play(fcase c, bool on) {
    foutcome o;
    reset(case_names[c], on);
    in_fight();
    if (c == CASE_REARM_IN_FIGHT) {
        faction *shot = new_action(K_SHOT);
        add(&combat_ai, shot);
        shot->trigger_at = 2;
        F(bool, &pc, G_MOB_CHAIN) = true;
        frames(3);
        CHECK(pending_rearm == &pc && combat_ai.count == 0);
        (void)run(STEP_REARM);
    } else {
        command(&combat_ai, K_AMBUSH);
        if (c == CASE_TRIGGER) combat_ai.items[0]->trigger_at = 3;
    }
    frames(6);
    if (c == CASE_FIGHT_ENDS) (void)run(STEP_END_COMBAT);
    if (c == CASE_TURN_START) (void)run(STEP_TURN_START);
    frames(4);
    o = outcome();
    CHECK(o.game.nres == 0 && lines == 0);
    return o;
}
static void unchanged(void) {
    for (int c = CASE_WATCH; c < CASE_COUNT; ++c) {
        foutcome off = play((fcase)c, false), on = play((fcase)c, true);
        CHECK(same(&off, &on));
        switch ((fcase)c) {
        case CASE_WATCH: CHECK(on.combat_list == 1 && on.game.entered == 1 && on.game.exited_live == 0 && on.game.icon); break;
        case CASE_TRIGGER:
            CHECK(on.combat_list == 0 && on.game.attacks == 1 && on.game.exited_live == 1 && on.game.executed == 1 && on.game.chain_ended == 1 &&
                  on.game.ambush_barks == 1);
            break;
        case CASE_FIGHT_ENDS:
            CHECK(on.combat_list == 0 && on.list == 0 && on.game.exited_live == 1 && on.game.not_executed == 1 && !on.game.icon);
            break;
        case CASE_TURN_START: CHECK(on.combat_list == 0 && on.game.exited_live == 1 && on.game.executed == 1); break;
        case CASE_REARM_IN_FIGHT:
            CHECK(on.combat_list == 1 && combat_ai.items[0]->kind == K_AMBUSH && on.game.entered == 1 && on.game.exited_live == 0 && on.chain);
            break;
        case CASE_COUNT: break;
        }
    }
    scenario = "unchanged: an executed attack of opportunity of the PC barks 0x3B, not the ambush bark";
    reset(scenario, true);
    in_fight();
    add(&combat_ai, new_action(K_AOO));
    combat_ai.items[0]->trigger_at = 2;
    frames(4);
    CHECK(game.exited_live == 1 && game.executed == 1 && game.aoo_barks == 1 && game.ambush_barks == 0 && lines == 0);
}

/* ---- the lines' rate ---- */
static void stuck_update(faction *a) {
    explore_ai.count = 0;
    add(&explore_ai, a);
    F(void *, a, G_ACTION_MOB) = NULL;
    (void)run(STEP_AI_UPDATE);
}
static void rate_limit(void) {
    faction *a;
    reset("lines: a burst with the clock still, then one per refill with a note of what was dropped, then the last line", true);
    a = stuck(K_AMBUSH);
    for (unsigned i = 0; i < WL3_TURNLOG_BURST + 5u; ++i) stuck_update(a);
    CHECK(explore_ai.count == 0 && skipped == WL3_TURNLOG_BURST + 5u && lines == (int)WL3_TURNLOG_BURST);
    now_ms += WL3_TURNLOG_REFILL_MS;
    stuck_update(a);
    CHECK(logged("ambush_end_fix: 5 lines were dropped by the rate limit") && count_of("on an action with no mob") == (int)WL3_TURNLOG_BURST + 1);
    rate.written = WL3_TURNLOG_TOTAL - 1u;
    now_ms += WL3_TURNLOG_REFILL_MS;
    stuck_update(a);
    CHECK(count_of("later lines of ambush_end_fix are dropped") == 1 && count_of("on an action with no mob") == (int)WL3_TURNLOG_BURST + 2);
    now_ms += WL3_TURNLOG_REFILL_MS;
    stuck_update(a);
    CHECK(count_of("on an action with no mob") == (int)WL3_TURNLOG_BURST + 2 && skipped == WL3_TURNLOG_BURST + 8u && game.nres == 0);
}

/* ---- post_init and the descriptor ---- */
static void descriptor(void) {
    scenario = "descriptor: flags 0, one entry hook, ui_api";
    CHECK(ambush_end_fix.flags == 0 && ambush_end_fix.hook_count == 1 && ambush_end_fix.patch_count == 0 && ambush_end_fix.post_init == post);
    CHECK(ambush_end_fix.dependency_count == 1 && !strcmp(ambush_end_fix.dependencies[0], "ui_api"));
    CHECK(hooks[0].site.rva == SHUTDOWN_RVA && hooks[0].stolen == 5 && hooks[0].detour == (void *)shutdown_detour &&
          hooks[0].original_storage == (void *)&shutdown_original);
    scenario = "descriptor: the offset table holds the fields and offsets copied here from dump.cs (the image test pins only some reads)";
    {
        static const struct {
            const char *ns, *klass, *field;
            size_t at;
        } want[] = {
            {"", "AIAction", "mob", G_ACTION_MOB},
            {"", "Mob", "inCombat", G_MOB_IN_COMBAT},
            {"", "Mob", "combatActionState", G_MOB_ACTION_STATE},
            {"", "Mob", "isChainAmbushing", G_MOB_CHAIN},
            {"UnityEngine.Networking", "NetworkBehaviour", "m_MyView", G_BEHAVIOUR_VIEW},
            {"UnityEngine.Networking", "NetworkIdentity", "m_NetId", G_IDENTITY_NET_ID},
        };
        CHECK(ambush_end_fix.offsets == offsets && ambush_end_fix.offset_count == WL3_COUNT(want));
        for (size_t i = 0; i < WL3_COUNT(want) && i < WL3_COUNT(offsets); ++i)
            CHECK(!strcmp(offsets[i].namespaze, want[i].ns) && !strcmp(offsets[i].klass, want[i].klass) && !strcmp(offsets[i].field, want[i].field) &&
                  offsets[i].expected == want[i].at);
    }
    scenario = "post_init: names bound";
    names_bound = true;
    log_text[0] = 0;
    lines = 0;
    CHECK(post() == 1 && lines == 1 && logged("ambush_end_fix ready:") && name_m == (const MethodInfo *)&name_method && object_class && class_name);
    scenario = "post_init: unbound names leave the fix on, with a line";
    names_bound = false;
    log_text[0] = 0;
    lines = 0;
    CHECK(post() == 1 && lines == 2 && logged("didn't bind") && logged("ambush_end_fix ready:") && !name_m && !object_class);
    names_bound = true;
    (void)post();
}

/* ---- the image ---- */
static int read_image(FILE *f, uint32_t rva, unsigned char *out, size_t n) {
    unsigned char header[4096];
    uint32_t pe, count, optional, i;
    if (_fseeki64(f, 0, SEEK_SET) || fread(header, 1, sizeof(header), f) != sizeof(header)) return 0;
    pe = *(uint32_t *)(header + 0x3c);
    count = *(uint16_t *)(header + pe + 6);
    optional = *(uint16_t *)(header + pe + 20);
    for (i = 0; i < count; i++) {
        unsigned char *s = header + pe + 24 + optional + 40 * i;
        uint32_t vsize = *(uint32_t *)(s + 8), va = *(uint32_t *)(s + 12), raw = *(uint32_t *)(s + 20);
        if (rva >= va && rva + n <= va + vsize) return !_fseeki64(f, (long long)raw + (rva - va), SEEK_SET) && fread(out, 1, n, f) == n;
    }
    return 0;
}
static bool at(FILE *f, uint32_t rva, const unsigned char *expected, size_t n) {
    unsigned char bytes[128];
    return n <= sizeof(bytes) && read_image(f, rva, bytes, n) && !memcmp(bytes, expected, n);
}
static uint32_t rel32_target(FILE *f, uint32_t operand_rva) {
    int32_t rel = 0;
    return read_image(f, operand_rva, (unsigned char *)&rel, sizeof(rel)) ? operand_rva + 4u + (uint32_t)rel : 0u;
}
/* OnServerUpdate: mob = [rbx+10h], zone = [mob+88h], op_Equality(zone, 0), jne to the branch; the branch is the vtable
 * call at +1D0h, whose return the naming line keys on, and a jump to the epilogue (restores, add rsp,0C0h; pop rbx; ret). */
static const unsigned char upd_mob[] = {0x48, 0x8b, 0x43, 0x10};
static const unsigned char upd_zone[] = {0x4c, 0x8b, 0xa8, 0x88, 0x00, 0x00, 0x00};
static const unsigned char upd_test[] = {0x45, 0x33, 0xc0, 0x33, 0xd2, 0x49, 0x8b, 0xcd, 0xe8};
static const unsigned char upd_jne[] = {0x84, 0xc0, 0x0f, 0x85};
static const unsigned char upd_branch[] = {0x48, 0x8b, 0x03, 0x48, 0x8b, 0xcb, 0x48, 0x8b, 0x90, 0xd8, 0x01, 0x00, 0x00};
static const unsigned char upd_call[] = {0xff, 0x90, 0xd0, 0x01, 0x00, 0x00, 0xe9};
static const unsigned char upd_epilogue_end[] = {0x48, 0x81, 0xc4, 0xc0, 0x00, 0x00, 0x00, 0x5b, 0xc3};
/* IsComplete: op_Equality(mob, 0), jne to the path that sets complete at [rbx+40h] and answers true. */
static const unsigned char done_mob[] = {0x48, 0x8b, 0x7b, 0x10};
static const unsigned char done_test[] = {0x45, 0x33, 0xc0, 0x33, 0xd2, 0x48, 0x8b, 0xcf, 0xe8};
static const unsigned char done_jne[] = {0x84, 0xc0, 0x75, 0x30};
static const unsigned char done_set[] = {0xc6, 0x43, 0x40, 0x01, 0xb0, 0x01};
/* Shutdown: complete as ExecutedAmbush; after the exit event, mob = [rbx+10h], je to the raise; isChainAmbushing at
 * [mob+1E2h]. */
static const unsigned char shut_executed[] = {0x0f, 0xb6, 0x53, 0x40};
static const unsigned char shut_mob_test[] = {0x48, 0x8b, 0x4b, 0x10, 0x48, 0x85, 0xc9, 0x74, 0x58, 0x80, 0xb9, 0xe2, 0x01, 0x00, 0x00, 0x00};
/* DoShutdown's tail: jmp [rax+1D0h], the slot the branch calls. DoUpdate: OnServerUpdate (+210h) only while
 * NetworkServer.s_Active, else OnClientUpdate (+220h). */
static const unsigned char do_shutdown_tail[] = {0x48, 0x8b, 0x03, 0x48, 0x8b, 0xcb, 0x48, 0x8b, 0x90, 0xd8, 0x01, 0x00,
                                                 0x00, 0x48, 0x83, 0xc4, 0x20, 0x5b, 0x48, 0xff, 0xa0, 0xd0, 0x01, 0x00, 0x00};
static const unsigned char do_update_server[] = {0x48, 0x8b, 0x80, 0xb8, 0x00, 0x00, 0x00, 0x48, 0x8b, 0xcb, 0x4c, 0x8b, 0x03, 0x80, 0x38, 0x00,
                                                 0x75, 0x13, 0x49, 0x8b, 0x90, 0x28, 0x02, 0x00, 0x00, 0x48, 0x83, 0xc4, 0x20, 0x5b, 0x49, 0xff,
                                                 0xa0, 0x20, 0x02, 0x00, 0x00, 0x49, 0x8b, 0x90, 0x18, 0x02, 0x00, 0x00, 0x48, 0x83, 0xc4, 0x20,
                                                 0x5b, 0x49, 0xff, 0xa0, 0x10, 0x02, 0x00, 0x00};
#define NETWORK_SERVER_TYPEINFO_RVA 0x3C33420u
static bool image(const char *path) {
    FILE *f = NULL;
    unsigned char e8 = 0;
    scenario = "image";
    if (!path) {
        printf("SKIP ambush_end_fix sites against the image: no GameAssembly.dll given\n");
        return false;
    }
    if (fopen_s(&f, path, "rb") || !f) {
        printf("FAIL ambush_end_fix: cannot open %s\n", path);
        ++failures;
        return false;
    }
    scenario = "image: the hook window, once in the image";
    CHECK(!hooks[0].site.mask && at(f, hooks[0].site.rva, hooks[0].site.expected, hooks[0].site.length));
    {
        long long size = 0;
        unsigned char *whole;
        int found = 0;
        CHECK(!_fseeki64(f, 0, SEEK_END) && (size = _ftelli64(f)) > 0 && !_fseeki64(f, 0, SEEK_SET));
        whole = size > 0 ? malloc((size_t)size) : NULL;
        CHECK(whole && fread(whole, 1, (size_t)size, f) == (size_t)size);
        for (long long o = 0; whole && o + (long long)hooks[0].site.length <= size; ++o)
            if (whole[o] == hooks[0].site.expected[0] && !memcmp(whole + o, hooks[0].site.expected, hooks[0].site.length)) ++found;
        CHECK(found == 1);
        free(whole);
    }
    scenario = "image: OnServerUpdate's no-fight branch calls Shutdown with the return the naming line keys on";
    CHECK(at(f, 0xEABC87u, upd_mob, sizeof(upd_mob)) && at(f, 0xEABCD3u, upd_zone, sizeof(upd_zone)) && at(f, 0xEABCF1u, upd_test, sizeof(upd_test)));
    CHECK(rel32_target(f, 0xEABCFAu) == OP_EQUALITY_RVA && at(f, 0xEABCFEu, upd_jne, sizeof(upd_jne)) && rel32_target(f, 0xEABD02u) == 0xEAC34Bu);
    CHECK(at(f, 0xEAC34Bu, upd_branch, sizeof(upd_branch)) && at(f, WL3_AEF_RET_NO_FIGHT - 6u, upd_call, sizeof(upd_call)) &&
          rel32_target(f, WL3_AEF_RET_NO_FIGHT + 1u) == 0xEABE8Fu && at(f, 0xEABE8Fu + 0x38u, upd_epilogue_end, sizeof(upd_epilogue_end)));
    scenario = "image: IsComplete answers true for a null mob";
    CHECK(at(f, 0xEABB0Fu, done_mob, sizeof(done_mob)) && at(f, 0xEABB2Au, done_test, sizeof(done_test)) && rel32_target(f, 0xEABB33u) == OP_EQUALITY_RVA);
    CHECK(at(f, 0xEABB37u, done_jne, sizeof(done_jne)) && at(f, 0xEABB6Bu, done_set, sizeof(done_set)));
    scenario = "image: Shutdown passes complete as ExecutedAmbush and raises at a null mob";
    CHECK(at(f, 0xEAC478u, shut_executed, sizeof(shut_executed)) && at(f, 0xEAC4B0u, shut_mob_test, sizeof(shut_mob_test)));
    scenario = "image: DoShutdown tail-jumps to the branch's slot, and its five calls return where the caller table says";
    CHECK(at(f, 0xEB3CCFu, do_shutdown_tail, sizeof(do_shutdown_tail)));
    {
        static const uint32_t returns[] = {0xEBE1EDu, 0xEBE6E0u, 0xEC5870u, 0xEC5F00u, 0x1164A1Du};
        for (size_t i = 0; i < WL3_COUNT(returns); ++i)
            CHECK(read_image(f, returns[i] - 5u, &e8, 1) && e8 == 0xe8 && rel32_target(f, returns[i] - 4u) == DO_SHUTDOWN_RVA &&
                  wl3_aef_caller_name(returns[i]) != NULL);
    }
    scenario = "image: DoUpdate calls OnServerUpdate only while NetworkServer.s_Active";
    CHECK(rel32_target(f, 0xEB3D8Eu) == NETWORK_SERVER_TYPEINFO_RVA && at(f, 0xEB3D92u, do_update_server, sizeof(do_update_server)));
    fclose(f);
    return true;
}

int main(int argc, char **argv) {
    bool imaged;
    setvbuf(stdout, NULL, _IONBF, 0);
    rules();
    descriptor();
    incident();
    command_between();
    destroyed_zone();
    no_view();
    guest();
    guard();
    unchanged();
    rate_limit();
    imaged = image(argc > 1 ? argv[1] : NULL);
    if (failures) return 1;
    printf("PASS ambush_end_fix (%d checks): a Chain Ambush kill that ends the fight re-arms an ambush whose OnServerUpdate shuts it down "
           "while listed (both events once, ExecutedAmbush false, no executed-ambush bark, a line naming the character); in the base game "
           "every later update and command then raises, with the guard the next update's or command's Shutdown returns and the list drops "
           "it, and the character's next command runs; a destroyed zone takes the same path; a guest's copy is unchanged and silent; a stuck "
           "ambush, a stuck attack of opportunity and one never initialized leave their lists; an in-fight watch, a trigger, a fight's end "
           "in ambush, a turn start and an in-fight Chain Ambush re-arm give the base game's events and state with no line; the lines are "
           "rate-limited%s\n",
           checks, imaged ? "; the hook window and the base game's code the hook and its lines rely on match the image" : "");
    return 0;
}
