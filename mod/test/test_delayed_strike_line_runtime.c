#include <windows.h>
static ULONGLONG fake_now = 100000;
#define GetTickCount64() (fake_now)
#include "../src/features/delayed_strike_line.c"
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>

static const char *scenario = "";
static int checks, failures;
#define CHECK(expr)                                                                                                       \
    do {                                                                                                                  \
        ++checks;                                                                                                         \
        if (!(expr)) {                                                                                                    \
            printf("FAIL delayed_strike_line_runtime %s: %s (line %d)\n", scenario, #expr, __LINE__);                     \
            ++failures;                                                                                                   \
        }                                                                                                                 \
    } while (0)

/* ---- stand-ins ---- */
typedef struct {
    unsigned char raw[0x100];
    uint32_t net;
    const char *name;
    int32_t hashes[4];
    void *abilities[4];
} fobj;
static fobj lockon, lockon_strike, arc_mortar, arc_strike, plain_line, scorpitron, other_caster, lockon_ability, arc_ability, plain_ability,
    scorpitron_ai, targets3, targets1, targets0;
static const int32_t LOCKON_HASH = 41001, ARC_HASH = 41002, PLAIN_HASH = 41003, UNKNOWN_HASH = 41004, RAISING_HASH = 41005;
static bool feature_on, server, bound_ability, bound_server, bound_netid, bound_name, bound_impact;
static int lookups, ui_failures;
static char log_text[65536];
static int lines;

int wl3_feature_active(const wl3_feature *f) { return f == &delayed_strike_line && feature_on; }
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
static int times_logged(const char *text) {
    int n = 0;
    for (const char *at = strstr(log_text, text); at; at = strstr(at + 1, text)) ++n;
    return n;
}

static char mob_klass, utils_klass, object_klass, behaviour_klass, line_klass;
static int ability_method, server_method, netid_method, name_method, impact_method;
Il2CppClass *wl3_class(const char *ns, const char *name) {
    (void)ns;
    if (!strcmp(name, "Mob")) return (Il2CppClass *)&mob_klass;
    if (!strcmp(name, "NetworkUtils")) return (Il2CppClass *)&utils_klass;
    if (!strcmp(name, "Object")) return (Il2CppClass *)&object_klass;
    if (!strcmp(name, "NetworkBehaviour")) return (Il2CppClass *)&behaviour_klass;
    if (!strcmp(name, "TargetingStraightLine")) return (Il2CppClass *)&line_klass;
    return NULL;
}
const MethodInfo *wl3_ui_method_rva(Il2CppClass *k, const char *name, DWORD rva) {
    if (k == (Il2CppClass *)&mob_klass && !strcmp(name, "GetAbility") && rva == 0x81EE20u && bound_ability) return (const MethodInfo *)&ability_method;
    if (k == (Il2CppClass *)&utils_klass && !strcmp(name, "get_IsServer") && rva == 0x947750u && bound_server) return (const MethodInfo *)&server_method;
    if (k == (Il2CppClass *)&object_klass && !strcmp(name, "get_name") && rva == 0x2545130u && bound_name) return (const MethodInfo *)&name_method;
    if (k == (Il2CppClass *)&line_klass && !strcmp(name, "GetImpactPoint") && rva == 0x9A4E00u && bound_impact)
        return (const MethodInfo *)&impact_method;
    return NULL;
}
const MethodInfo *wl3_method(Il2CppClass *k, const char *name, int argc) {
    return k == (Il2CppClass *)&behaviour_klass && !strcmp(name, "get_netId") && argc == 0 && bound_netid ? (const MethodInfo *)&netid_method : NULL;
}
static bool fake_is_server(const MethodInfo *m) { return m == (const MethodInfo *)&server_method && server; }
void *wl3_method_pointer(const MethodInfo *m) { return m == (const MethodInfo *)&server_method ? (void *)fake_is_server : NULL; }

/* One candidate as the base game's CalculateAoeAimPosition computes it: the target's position is the aim, the impact is
 * where the caster's Linecast to it stops, and the targets are those around the impact. When the base game refused it
 * (out of range or under aiMinimumDistance: a zeroed result, targets NULL), points_kept returns the points anyway, a
 * result the base game doesn't make. */
typedef struct {
    wl3_dsl_point target, impact;
    fobj *targets;
    bool points_kept;
} candidate;
static const candidate *next_candidate;
static bool shared_line_direct;
static bool line_raises;
static wl3_dsl_point line_result;
static struct {
    int calls;
    void *object, *mob;
    wl3_dsl_point aim;
    int32_t mask;
    bool direct;
} line_seen;
static int invoke_fake(const MethodInfo *m, void *object, void **args, void **result) {
    fobj *o = object;
    if (m == (const MethodInfo *)&ability_method) {
        int32_t hash = *(int32_t *)args[0];
        ++lookups;
        if (hash == RAISING_HASH) return 0;
        *result = NULL;
        for (int i = 0; i < 4; ++i)
            if (o->abilities[i] && o->hashes[i] == hash) *result = o->abilities[i];
        return 1;
    }
    if (m == (const MethodInfo *)&impact_method) {
        ++line_seen.calls;
        line_seen.object = object;
        line_seen.mob = args[0];
        line_seen.aim = *(wl3_dsl_point *)args[1];
        line_seen.mask = *(int32_t *)args[3];
        line_seen.direct = *(bool *)args[4];
        if (line_raises) return 0;
        line_result = line_seen.direct ? line_seen.aim : next_candidate->impact;
        *result = &line_result;
        return 1;
    }
    if (m == (const MethodInfo *)&netid_method) {
        *result = &o->net;
        return 1;
    }
    if (m == (const MethodInfo *)&name_method) {
        *result = o->name ? o : NULL;
        return 1;
    }
    return 0;
}
int wl3_ui_invoke_checked(const MethodInfo *m, void *object, void **args, void **result) {
    int ok = invoke_fake(m, object, args, result);
    ui_failures += !ok;
    return ok;
}
int wl3_ui_invoke_quiet(const MethodInfo *m, void *object, void **args, void **result) { return invoke_fake(m, object, args, result); }
void *wl3_ui_unbox(void *o) { return o; }
void wl3_ui_utf8(void *string, char *out, size_t size) { strcpy_s(out, size, string ? ((fobj *)string)->name : ""); }

static const wl3_dsl_point AIM = {12.0f, 3.0f, -18.0f}, BLOCKED = {3.0f, 3.0f, -14.0f};
static wl3_dsl_point shifted(wl3_dsl_point p, float dx, float dz) { return (wl3_dsl_point){p.x + dx, p.y, p.z + dz}; }
static bool same(wl3_dsl_point a, wl3_dsl_point b) { return !memcmp(&a, &b, sizeof(a)); }

static struct {
    int calls;
    void *ability, *mob;
    wl3_dsl_point origin, target;
    bool recalculate;
    bool *did;
    const MethodInfo *m;
} aim_seen;
static void set_template(fobj *t, const char *name, int aiming_mode, fobj *delayed) {
    memset(t, 0, sizeof(*t));
    t->name = name;
    F(int, t, TEMPLATE_AIMING) = aiming_mode;
    F(void *, t, TEMPLATE_DELAYED) = delayed;
}
static void set_array(fobj *a, size_t length) {
    memset(a, 0, sizeof(*a));
    F(size_t, a, ARRAY_LENGTH) = length;
}
static void reset(const char *name) {
    scenario = name;
    set_template(&lockon_strike, "ABL_Scorpitron_MissileSalvo_Result", 1, NULL);
    set_template(&lockon, "ABL_Scorpitron_MissileSalvo", 1, &lockon_strike);
    set_template(&arc_strike, "ABL_Arc_Result", 3, NULL);
    set_template(&arc_mortar, "ABL_Arc_Mortar", 3, &arc_strike);
    set_template(&plain_line, "ABL_Plain_Line", 1, NULL);
    memset(&lockon_ability, 0, sizeof(lockon_ability));
    memset(&arc_ability, 0, sizeof(arc_ability));
    memset(&plain_ability, 0, sizeof(plain_ability));
    F(void *, &lockon_ability, ABILITY_TEMPLATE) = &lockon;
    F(void *, &arc_ability, ABILITY_TEMPLATE) = &arc_mortar;
    F(void *, &plain_ability, ABILITY_TEMPLATE) = &plain_line;
    memset(&scorpitron, 0, sizeof(scorpitron));
    scorpitron.net = 1027;
    scorpitron.name = "Scorpitron";
    scorpitron.hashes[0] = LOCKON_HASH;
    scorpitron.abilities[0] = &lockon_ability;
    scorpitron.hashes[1] = ARC_HASH;
    scorpitron.abilities[1] = &arc_ability;
    scorpitron.hashes[2] = PLAIN_HASH;
    scorpitron.abilities[2] = &plain_ability;
    memset(&other_caster, 0, sizeof(other_caster));
    other_caster.net = 77;
    memset(&scorpitron_ai, 0, sizeof(scorpitron_ai));
    F(void *, &scorpitron_ai, NETAI_MOB) = &scorpitron;
    set_array(&targets3, 3);
    set_array(&targets1, 1);
    set_array(&targets0, 0);
    feature_on = server = bound_ability = bound_server = bound_netid = bound_name = bound_impact = true;
    shared_line_direct = line_raises = false;
    lookups = lines = ui_failures = 0;
    impact_failure_logged = false;
    log_text[0] = 0;
    fake_now = 100000;
    memset(&aim_seen, 0, sizeof(aim_seen));
    memset(&line_seen, 0, sizeof(line_seen));
    refused = moved = 0;
    memset(&recent, 0, sizeof(recent));
    memset(&refusal_rate, 0, sizeof(refusal_rate));
    memset(&move_rate, 0, sizeof(move_rate));
    mob_ability_m = (const MethodInfo *)&ability_method;
    server_m = (const MethodInfo *)&server_method;
    netid_m = (const MethodInfo *)&netid_method;
    name_m = (const MethodInfo *)&name_method;
    impact_m = (const MethodInfo *)&impact_method;
    server_get = fake_is_server;
}

/* ---- the AI's side ---- */

static aiming_result aim_stub(void *ability, void *mob, wl3_dsl_point origin, wl3_dsl_point target, bool recalculate, bool *did_calculate,
                              const MethodInfo *m) {
    aiming_result r;
    memset(&r, 0, sizeof(r));
    ++aim_seen.calls;
    aim_seen.ability = ability;
    aim_seen.mob = mob;
    aim_seen.origin = origin;
    aim_seen.target = target;
    aim_seen.recalculate = recalculate;
    aim_seen.did = did_calculate;
    aim_seen.m = m;
    *did_calculate = next_candidate->targets != NULL;
    if (!next_candidate->targets && !next_candidate->points_kept) return r;
    r.aim = target;
    r.hit = shared_line_direct ? target : next_candidate->impact;
    r.valid = same(r.aim, r.hit);
    r.targets = next_candidate->targets;
    r.reason = 7;
    r.throw_angle = 0.25f;
    return r;
}
static aiming_result aim_at(void *ability, void *mob, const candidate *c) {
    const wl3_dsl_point eye = {20.0f, 4.5f, -10.0f};
    bool did = false;
    next_candidate = c;
    aim_original = aim_stub;
    return aim_detour(ability, mob, eye, c->target, true, &did, (const MethodInfo *)(uintptr_t)0x55);
}
/* AbilityInstance.GetAoeScore's choice among single-target candidates (re/out/scorp_aim.c, the aiMinimumAoeTargets < 2
 * branch): ScoreAoeAimingResult gives -1 for no targets and otherwise the targets' scores (1 each here); a candidate wins
 * with a score above the best so far, starting at -1, and at least min_targets targets. Returns the winner, or -1. */
static int ai_pick(void *ability, void *mob, const candidate *c, int n, int min_targets) {
    float best = -1.0f;
    int pick = -1;
    for (int i = 0; i < n; ++i) {
        aiming_result r = aim_at(ability, mob, &c[i]);
        float score = r.targets ? (float)F(size_t, r.targets, ARRAY_LENGTH) : -1.0f;
        if (best < score && r.targets && (int)F(size_t, r.targets, ARRAY_LENGTH) >= min_targets) {
            best = score;
            pick = i;
        }
    }
    return pick;
}

static const candidate BLOCKED_THREE = {{12.0f, 3.0f, -18.0f}, {3.0f, 3.0f, -14.0f}, &targets3},
                       CLEAR_ONE = {{30.0f, 3.0f, -2.0f}, {30.0f, 3.0f, -2.0f}, &targets1},
                       BLOCKED_ONE = {{-4.0f, 3.0f, 9.0f}, {16.0f, 3.0f, -9.0f}, &targets1};

static void test_ai_pick(void) {
    const candidate both[] = {BLOCKED_THREE, CLEAR_ONE}, all_blocked[] = {BLOCKED_THREE, BLOCKED_ONE};

    reset("the base game's choice (control): Lock On goes along the blocked line, where more targets stand");
    feature_on = false;
    CHECK(ai_pick(&lockon_ability, &scorpitron, both, 2, 1) == 0 && lines == 0 && line_seen.calls == 0);
    reset("Lock On is fired only along a clear line");
    CHECK(ai_pick(&lockon_ability, &scorpitron, both, 2, 1) == 1);
    reset("with every line blocked the AI has no Lock On to fire");
    CHECK(ai_pick(&lockon_ability, &scorpitron, all_blocked, 2, 1) == -1);
    reset("any caster is held to the same line: the hook doesn't ask who casts");
    CHECK(ai_pick(&lockon_ability, &other_caster, both, 2, 1) == 1 && logged("for net=77 needs a clear line"));
    reset("a straight-line ability without a delayed strike keeps the base game's choice, with no Linecast of its own");
    CHECK(ai_pick(&plain_ability, &scorpitron, both, 2, 1) == 0 && lines == 0 && line_seen.calls == 0);
    reset("a delayed ability aimed another way (an arc) keeps the base game's choice");
    CHECK(ai_pick(&arc_ability, &scorpitron, both, 2, 1) == 0 && lines == 0 && line_seen.calls == 0);
    reset("on a guest nothing changes");
    server = false;
    CHECK(ai_pick(&lockon_ability, &scorpitron, both, 2, 1) == 0 && lines == 0 && line_seen.calls == 0);
}

static void test_shared_line_direct(void) {
    const candidate both[] = {BLOCKED_THREE, CLEAR_ONE};
    reset("the host's cursor left isDirect on the shared line (control): the base result reads every line as clear");
    shared_line_direct = true;
    feature_on = false;
    CHECK(ai_pick(&lockon_ability, &scorpitron, both, 2, 1) == 0);
    reset("with isDirect left on the shared line, the AI still needs a clear line");
    shared_line_direct = true;
    CHECK(ai_pick(&lockon_ability, &scorpitron, both, 2, 1) == 1);
    CHECK(logged("the AI's ABL_Scorpitron_MissileSalvo for net=1027 needs a clear line: aim (12.00,3.00,-18.00), impact (3.00,3.00,-14.00)"));
    reset("the rule casts the caster's own line to the aim, with the targeting mask and no direct aim");
    shared_line_direct = true;
    (void)aim_at(&lockon_ability, &scorpitron, &BLOCKED_THREE);
    CHECK(line_seen.calls == 1 && !line_seen.object && line_seen.mob == &scorpitron && same(line_seen.aim, AIM));
    CHECK(line_seen.mask == 0xC200 && !line_seen.direct);
    reset("a Linecast that fails leaves the base result's impact to judge, and says so once, through the quiet call");
    line_raises = true;
    CHECK(!aim_at(&lockon_ability, &scorpitron, &BLOCKED_THREE).targets && line_seen.calls == 1);
    shared_line_direct = true;
    CHECK(aim_at(&lockon_ability, &scorpitron, &BLOCKED_THREE).targets == &targets3 && line_seen.calls == 2);
    CHECK(times_logged("TargetingStraightLine.GetImpactPoint failed") == 1 && ui_failures == 0);
    CHECK(logged("delayed_strike_line: TargetingStraightLine.GetImpactPoint failed for net=1027; a candidate whose line can't be cast is "
                 "judged by the base result's impact (this line is written once)"));
}

static void test_candidate_fields(void) {
    const candidate clear_near = {AIM, {AIM.x + WL3_DSL_TOLERANCE / 2, AIM.y + 1.0f, AIM.z - WL3_DSL_TOLERANCE / 2}, &targets3},
                    out_of_range = {AIM, BLOCKED, NULL, false}, no_targets_apart = {AIM, BLOCKED, NULL, true};
    aiming_result r;
    bool did = false;

    reset("a clear line within the player's tolerance: the base result, with the base call's arguments, once");
    r = aim_at(&lockon_ability, &scorpitron, &clear_near);
    CHECK(aim_seen.calls == 1 && aim_seen.ability == &lockon_ability && aim_seen.mob == &scorpitron && aim_seen.recalculate &&
          aim_seen.m == (const MethodInfo *)(uintptr_t)0x55);
    CHECK(same(aim_seen.origin, (wl3_dsl_point){20.0f, 4.5f, -10.0f}) && same(aim_seen.target, AIM));
    CHECK(r.targets == &targets3 && same(r.aim, AIM) && same(r.hit, clear_near.impact) && !r.valid && r.reason == 7 && r.throw_angle == 0.25f);
    CHECK(lines == 0);

    reset("a blocked line: no targets, the rest of the result and the call's didCalculate as the base game left them");
    next_candidate = &BLOCKED_THREE;
    aim_original = aim_stub;
    r = aim_detour(&lockon_ability, &scorpitron, AIM, AIM, false, &did, NULL);
    CHECK(!r.targets && did && same(r.aim, AIM) && same(r.hit, BLOCKED) && r.reason == 7 && r.throw_angle == 0.25f && !aim_seen.recalculate);
    CHECK(line_seen.calls == 1 && same(line_seen.aim, AIM));
    CHECK(logged("delayed_strike_line: the AI's ABL_Scorpitron_MissileSalvo for net=1027 needs a clear line: aim (12.00,3.00,-18.00), "
                 "impact (3.00,3.00,-14.00), 3 targets there; candidate refused (since the game started, candidate evaluations "
                 "refused: 1, impacts moved: 0)"));

    reset("a candidate the base game refused stays its refusal, with no line and no Linecast");
    r = aim_at(&lockon_ability, &scorpitron, &out_of_range);
    CHECK(!r.targets && lines == 0);
    r = aim_at(&lockon_ability, &scorpitron, &no_targets_apart);
    CHECK(!r.targets && same(r.hit, BLOCKED) && lines == 0 && line_seen.calls == 0);
    r = aim_at(&lockon_ability, &scorpitron, &BLOCKED_THREE);
    CHECK(logged("(since the game started, candidate evaluations refused: 1, impacts moved: 0)"));

    reset("inactive: the base result, and the ability's fields aren't read");
    feature_on = false;
    F(void *, &lockon_ability, ABILITY_TEMPLATE) = (void *)(uintptr_t)0x8;
    r = aim_at(&lockon_ability, &scorpitron, &BLOCKED_THREE);
    CHECK(r.targets == &targets3 && lines == 0);

    reset("no ability: the base result");
    r = aim_at(NULL, &scorpitron, &BLOCKED_THREE);
    CHECK(r.targets == &targets3 && lines == 0);
}

static void test_candidate_lines(void) {
    const candidate empty = {{-4.0f, 3.0f, 9.0f}, {16.0f, 3.0f, -9.0f}, &targets0};
    reset("the same refusal for each square the AI scores is one line, and every evaluation counts");
    for (int square = 0; square < 30; ++square) CHECK(!aim_at(&lockon_ability, &scorpitron, &BLOCKED_THREE).targets);
    CHECK(lines == 1);
    (void)aim_at(&lockon_ability, &scorpitron, &empty);
    CHECK(lines == 2 && logged("impact (16.00,3.00,-9.00), 0 targets there; candidate refused (since the game started, candidate "
                               "evaluations refused: 31, impacts moved: 0)"));
    reset("the same refusal logs again once WL3_DSL_REPEAT_MS has passed");
    (void)aim_at(&lockon_ability, &scorpitron, &BLOCKED_THREE);
    fake_now += WL3_DSL_REPEAT_MS - 1;
    (void)aim_at(&lockon_ability, &scorpitron, &BLOCKED_THREE);
    CHECK(lines == 1);
    fake_now += 1;
    (void)aim_at(&lockon_ability, &scorpitron, &BLOCKED_THREE);
    CHECK(lines == 2 && logged("(since the game started, candidate evaluations refused: 3,"));
    reset("a template without a name logs ?");
    lockon.name = NULL;
    (void)aim_at(&lockon_ability, &scorpitron, &BLOCKED_THREE);
    CHECK(logged("the AI's ? for net=1027"));
    reset("refusal lines are rate-limited, and the next one after a refill says how many were dropped");
    {
        const unsigned dropped = 8;
        char expected[96];
        for (unsigned i = 0; i < WL3_TURNLOG_BURST + dropped; ++i) {
            candidate c = {shifted(AIM, (float)i, 0.0f), BLOCKED, &targets1};
            CHECK(!aim_at(&lockon_ability, &scorpitron, &c).targets);
        }
        CHECK(lines == (int)WL3_TURNLOG_BURST);
        fake_now += WL3_TURNLOG_REFILL_MS;
        {
            candidate c = {shifted(AIM, -50.0f, 0.0f), BLOCKED, &targets1};
            (void)aim_at(&lockon_ability, &scorpitron, &c);
        }
        snprintf(expected, sizeof(expected), "delayed_strike_line: %u refusal lines were dropped by the rate limit", dropped);
        CHECK(lines == (int)WL3_TURNLOG_BURST + 2 && logged(expected));
    }
    reset("the refusal lines say when they reach their limit, and stop after it");
    refusal_rate.written = WL3_TURNLOG_TOTAL - 1;
    (void)aim_at(&lockon_ability, &scorpitron, &BLOCKED_THREE);
    CHECK(lines == 2 && logged("delayed_strike_line: the refusal lines reach their limit after this one") && logged("needs a clear line"));
    (void)aim_at(&lockon_ability, &scorpitron, &empty);
    CHECK(lines == 2);
}

/* ---- the server's side ---- */

typedef struct {
    int calls;
    void *network_ai, *targets;
    int32_t hash;
    wl3_dsl_point impact, aim;
    bool lucky, override_hit, hit, override_kill, override_death, scripted;
    int32_t death_type;
    uint64_t on_complete;
    const MethodInfo *m;
} area_call;
static area_call sent;
static void area_stub(void *network_ai, int32_t hash, void *targets, wl3_dsl_point impact, wl3_dsl_point aim, bool lucky, bool override_hit,
                      bool hit, bool override_kill, bool override_death, int32_t death_type, bool scripted, uint64_t on_complete,
                      const MethodInfo *m) {
    ++sent.calls;
    sent.network_ai = network_ai;
    sent.hash = hash;
    sent.targets = targets;
    sent.impact = impact;
    sent.aim = aim;
    sent.lucky = lucky;
    sent.override_hit = override_hit;
    sent.hit = hit;
    sent.override_kill = override_kill;
    sent.override_death = override_death;
    sent.death_type = death_type;
    sent.scripted = scripted;
    sent.on_complete = on_complete;
    sent.m = m;
}
static void cast_by(void *network_ai, int32_t hash, wl3_dsl_point impact, wl3_dsl_point aim) {
    memset(&sent, 0, sizeof(sent));
    area_original = area_stub;
    area_detour(network_ai, hash, &targets3, impact, aim, true, false, true, false, true, 3, false, 0xABCDull, (const MethodInfo *)(uintptr_t)0x66);
}
static void cast(int32_t hash, wl3_dsl_point impact, wl3_dsl_point aim) { cast_by(&scorpitron_ai, hash, impact, aim); }
static bool sent_unchanged_but(wl3_dsl_point impact) {
    return sent.calls == 1 && sent.network_ai == &scorpitron_ai && sent.targets == &targets3 && same(sent.impact, impact) && same(sent.aim, AIM) &&
           sent.lucky && !sent.override_hit && sent.hit && !sent.override_kill && sent.override_death && sent.death_type == 3 && !sent.scripted &&
           sent.on_complete == 0xABCDull && sent.m == (const MethodInfo *)(uintptr_t)0x66;
}
/* Every peer draws the cast's marker and the strike's explosion at the impact it receives, and the strike damages around
 * the aim (AIAction_Attack.GenerateAttackResult, AIBehaviour_CombatZone.AddAIForDelayedAbility, AIAction_Attack.Init). */
static bool drawn_where_it_strikes(void) { return same(sent.impact, sent.aim); }

static void test_cast_sent(void) {
    const wl3_dsl_point near_aim = {AIM.x + WL3_DSL_TOLERANCE / 2, AIM.y + 0.4f, AIM.z};
    reset("the base game's send (control): the marker sits off where the strike lands");
    feature_on = false;
    cast(LOCKON_HASH, BLOCKED, AIM);
    CHECK(sent_unchanged_but(BLOCKED) && !drawn_where_it_strikes() && lookups == 0 && lines == 0);
    reset("a Lock On cast along a blocked line is sent with the aim as its impact, everything else as it was");
    cast(LOCKON_HASH, BLOCKED, AIM);
    CHECK(sent_unchanged_but(AIM) && drawn_where_it_strikes() && lookups == 1 && sent.hash == LOCKON_HASH);
    CHECK(logged("delayed_strike_line: ABL_Scorpitron_MissileSalvo (hash 41001) cast by net=1027: impact (3.00,3.00,-14.00) moved to the aim "
                 "(12.00,3.00,-18.00), where it strikes (since the game started, candidate evaluations refused: 0, impacts moved: 1)"));
    reset("a cast on its aim goes out as it came, with no lookup");
    cast(LOCKON_HASH, near_aim, AIM);
    CHECK(sent_unchanged_but(near_aim) && lookups == 0 && lines == 0);
    cast(LOCKON_HASH, AIM, AIM);
    CHECK(sent_unchanged_but(AIM) && lookups == 0);
    reset("a straight-line attack without a delayed strike keeps its impact");
    cast(PLAIN_HASH, BLOCKED, AIM);
    CHECK(sent_unchanged_but(BLOCKED) && lookups == 1 && lines == 0);
    reset("a delayed ability aimed another way keeps its impact");
    cast(ARC_HASH, BLOCKED, AIM);
    CHECK(sent_unchanged_but(BLOCKED) && lines == 0);
    reset("an ability the caster doesn't have, or a lookup that raises, keeps the impact");
    cast(UNKNOWN_HASH, BLOCKED, AIM);
    CHECK(sent_unchanged_but(BLOCKED) && lookups == 1);
    cast(RAISING_HASH, BLOCKED, AIM);
    CHECK(sent_unchanged_but(BLOCKED) && lookups == 2 && lines == 0);
    reset("a NetworkAI with no mob keeps the impact");
    F(void *, &scorpitron_ai, NETAI_MOB) = NULL;
    cast(LOCKON_HASH, BLOCKED, AIM);
    CHECK(sent_unchanged_but(BLOCKED) && lookups == 0);
    reset("no NetworkAI: the call goes on as it came");
    cast_by(NULL, LOCKON_HASH, BLOCKED, AIM);
    CHECK(sent.calls == 1 && !sent.network_ai && same(sent.impact, BLOCKED) && same(sent.aim, AIM) && lookups == 0 && lines == 0);
    reset("off the server nothing is looked up or changed");
    server = false;
    cast(LOCKON_HASH, BLOCKED, AIM);
    CHECK(sent_unchanged_but(BLOCKED) && lookups == 0 && lines == 0);
    reset("move lines are rate-limited, and every such cast is moved");
    for (int i = 0; i < 40; ++i) {
        cast(LOCKON_HASH, shifted(BLOCKED, (float)i, 0.0f), AIM);
        CHECK(drawn_where_it_strikes());
    }
    CHECK(lines == (int)WL3_TURNLOG_BURST);
    cast(LOCKON_HASH, BLOCKED, AIM);
    CHECK(drawn_where_it_strikes());
    reset("the move lines say when they reach their limit");
    move_rate.written = WL3_TURNLOG_TOTAL - 1;
    cast(LOCKON_HASH, BLOCKED, AIM);
    CHECK(drawn_where_it_strikes() && logged("delayed_strike_line: the moved impact lines reach their limit after this one"));
    reset("moves and refusals share the counts");
    (void)aim_at(&lockon_ability, &scorpitron, &BLOCKED_THREE);
    cast(LOCKON_HASH, BLOCKED, AIM);
    CHECK(logged("(since the game started, candidate evaluations refused: 1, impacts moved: 1)"));
}

static void test_post(void) {
    reset("post");
    mob_ability_m = server_m = netid_m = name_m = impact_m = NULL;
    server_get = NULL;
    CHECK(post() == 1 && logged("delayed_strike_line ready: on the host, the AI fires a delayed straight-line strike only along a clear line"));
    CHECK(mob_ability_m == (const MethodInfo *)&ability_method && server_m == (const MethodInfo *)&server_method &&
          netid_m == (const MethodInfo *)&netid_method && name_m == (const MethodInfo *)&name_method &&
          impact_m == (const MethodInfo *)&impact_method && server_get == fake_is_server);
    for (int missing = 0; missing < 5; ++missing) {
        reset("post without one binding");
        bound_ability = missing != 0;
        bound_server = missing != 1;
        bound_netid = missing != 2;
        bound_name = missing != 3;
        bound_impact = missing != 4;
        CHECK(post() == 0 && logged("delayed_strike_line post_init FAIL") && !logged("ready"));
    }
    scenario = "descriptor: every player count, not mandatory, not in the lobby fingerprint";
    CHECK(delayed_strike_line.flags == 0 && delayed_strike_line.hook_count == 2 && delayed_strike_line.patch_count == 0);
    CHECK(WL3_COUNT(deps) == 1 && !strcmp(deps[0], "ui_api"));
}

static const wl3_offset_check dump_fields[] = {
    {"", "AbilityInstance", "template", 0x10},
    {"", "AbilityTemplate", "delayedAbility", 0xA0},
    {"", "AbilityTemplate", "aimingMode", 0xD8},
    {"", "NetworkAI", "mob", 0x30},
};
static void test_offsets(void) {
    scenario = "every declared offset is dump.cs's";
    CHECK(delayed_strike_line.offset_count == WL3_COUNT(dump_fields));
    for (size_t i = 0; i < WL3_COUNT(offsets); ++i) {
        bool known = false;
        for (size_t k = 0; k < WL3_COUNT(dump_fields); ++k)
            if (!strcmp(offsets[i].namespaze, dump_fields[k].namespaze) && !strcmp(offsets[i].klass, dump_fields[k].klass) &&
                !strcmp(offsets[i].field, dump_fields[k].field))
                known = offsets[i].expected == dump_fields[k].expected;
        if (!known) printf("FAIL delayed_strike_line_runtime: offset %s.%s 0x%zX isn't dump.cs's\n", offsets[i].klass, offsets[i].field, offsets[i].expected);
        CHECK(known);
    }
}

/* ---- the image ---- */
static unsigned char image[0x6000000];
static size_t image_size;
typedef struct {
    uint32_t va, vsize, raw_size, raw, flags;
} section;
static section sections[32];
static uint16_t nsections;
static bool load(const char *path) {
    FILE *f = path ? fopen(path, "rb") : NULL;
    uint32_t pe;
    uint16_t optional;
    if (!f) return false;
    image_size = fread(image, 1, sizeof(image), f);
    fclose(f);
    if (image_size < 0x1000 || image_size >= sizeof(image)) return false;
    memcpy(&pe, image + 0x3c, 4);
    memcpy(&nsections, image + pe + 6, 2);
    memcpy(&optional, image + pe + 20, 2);
    for (uint16_t i = 0; i < nsections && i < 32; ++i) {
        const unsigned char *s = image + pe + 24 + optional + 40u * i;
        memcpy(&sections[i].vsize, s + 8, 4);
        memcpy(&sections[i].va, s + 12, 4);
        memcpy(&sections[i].raw_size, s + 16, 4);
        memcpy(&sections[i].raw, s + 20, 4);
        memcpy(&sections[i].flags, s + 36, 4);
    }
    return true;
}
static const unsigned char *at_rva(uint32_t rva) {
    for (uint16_t i = 0; i < nsections; ++i)
        if (rva >= sections[i].va && rva < sections[i].va + sections[i].raw_size) return image + sections[i].raw + (rva - sections[i].va);
    return NULL;
}
static bool bytes_at(uint32_t rva, const unsigned char *expected, size_t length) {
    const unsigned char *p = at_rva(rva);
    return p && !memcmp(p, expected, length);
}
static uint32_t rel32_target(uint32_t rva) {
    const unsigned char *p = at_rva(rva);
    int32_t rel;
    if (!p) return 0;
    memcpy(&rel, p + 1, 4);
    return rva + 5 + (uint32_t)rel;
}
static unsigned window_matches(const wl3_site *s) {
    unsigned matches = 0;
    for (uint16_t i = 0; i < nsections; ++i)
        if (sections[i].flags & 0x20000000u)
            for (size_t q = sections[i].raw; q + s->length <= sections[i].raw + sections[i].raw_size; ++q)
                matches += image[q] == s->expected[0] && !memcmp(image + q, s->expected, s->length);
    return matches;
}
static unsigned direct_callers(uint32_t rva, uint32_t *found, unsigned capacity) {
    unsigned n = 0;
    for (uint16_t i = 0; i < nsections; ++i) {
        if (!(sections[i].flags & 0x20000000u)) continue;
        for (uint32_t off = 0; off + 5 <= sections[i].raw_size; ++off) {
            const unsigned char *q = image + sections[i].raw + off;
            int32_t rel;
            if (q[0] != 0xE8 && q[0] != 0xE9) continue;
            memcpy(&rel, q + 1, 4);
            if (sections[i].va + off + 5 + (uint32_t)rel == rva) {
                if (n < capacity) found[n] = sections[i].va + off;
                ++n;
            }
        }
    }
    return n;
}
static void test_image(const char *path) {
    scenario = "image";
    CHECK(load(path));
    if (!image_size) return;
    scenario = "image: each hook's window matches GameAssembly.dll once, at its RVA";
    for (size_t h = 0; h < WL3_COUNT(hooks); ++h) {
        const wl3_site *s = &hooks[h].site;
        CHECK(bytes_at(s->rva, s->expected, s->length) && !s->fixup_count && window_matches(s) == 1);
    }
    CHECK(hooks[0].site.rva == 0xEEB030u && hooks[0].stolen == 7 && hooks[1].site.rva == 0x938720u && hooks[1].stolen == 5);
    scenario = "image: CalculateAoeAimPosition is called only by the AI's scoring (GetAoeScore x3, GetCombatSquareAimScore x2)";
    {
        uint32_t found[8];
        const uint32_t expected[] = {0xEEBCD1u, 0xEEBE32u, 0xEEBF8Bu, 0xEECC0Bu, 0xEECD78u}; /* re/xrefs.py */
        unsigned n = direct_callers(0xEEB030u, found, 8);
        CHECK(n == 5 && !memcmp(found, expected, sizeof(expected)));
        for (unsigned i = 0; i < n && i < 8; ++i) CHECK(*at_rva(found[i]) == 0xE8);
        CHECK(found[0] > 0xEEB860u && found[2] < 0xEEC7B0u && found[3] > 0xEEC7B0u); /* GetAoeScore, then GetCombatSquareAimScore */
    }
    scenario = "image: its StraightLine case (AimingCursor.targetingLine) takes the impact from TargetingStraightLine.CalculateTargetsInRadius";
    {
        static const unsigned char read_mode[] = {0x48, 0x63, 0x88, 0xD8, 0x00, 0x00, 0x00};         /* movsxd rcx,[rax+0D8h], aimingMode */
        static const unsigned char dispatch[] = {0x8B, 0x8C, 0x8A, 0xB4, 0xB5, 0xEE, 0x00};          /* mov ecx,[rdx+rcx*4+0EEB5B4h] */
        static const unsigned char read_line[] = {0x48, 0x8B, 0x78, 0x28};                           /* mov rdi,[rax+28h] */
        const unsigned char *entry = at_rva(0xEEB5B4u + 4u * WL3_DSL_STRAIGHT_LINE);
        uint32_t target = 0;
        if (entry) memcpy(&target, entry, 4);
        CHECK(bytes_at(0xEEB15Eu, read_mode, sizeof(read_mode)) && bytes_at(0xEEB175u, dispatch, sizeof(dispatch)) && target == 0xEEB181u);
        CHECK(bytes_at(0xEEB1CCu, read_line, sizeof(read_line)));
        CHECK(*at_rva(0xEEB269u) == 0xE8 && rel32_target(0xEEB269u) == 0x9A4110u);
    }
    scenario = "image: CallRpcCommandAbilityAreaAttack is called only by the server's CmdAbilityAreaAttack, CmdAreaAttack and CmdAttack";
    {
        uint32_t found[8];
        const uint32_t expected[] = {0xC2FFD0u + 0x237u, 0xC315B0u + 0x381u, 0xC31BD0u + 0x80Au};
        unsigned n = direct_callers(0x938720u, found, 8);
        CHECK(n == 3 && !memcmp(found, expected, sizeof(expected)));
        for (unsigned i = 0; i < n && i < 8; ++i) CHECK(*at_rva(found[i]) == 0xE8);
    }
    scenario = "image: each receiver looks the ability up with Mob.GetAbility(int) at 0x81EE20, the method the detour calls";
    CHECK(*at_rva(0x940D48u) == 0xE8 && rel32_target(0x940D48u) == MOB_GET_ABILITY_RVA);
    scenario = "image: TargetingStraightLine.SetAimPointDirectly takes the impact from GetImpactPoint(Mob, ...) and compares its x and z "
               "with the aim's against the tolerance";
    {
        static const unsigned char load_constant[] = {0xF3, 0x0F, 0x10, 0x1D}, compare[] = {0x0F, 0x2F, 0xC3};
        static const unsigned char aim_xy[] = {0xF2, 0x0F, 0x11, 0x45, 0xD0}, aim_z[] = {0x89, 0x45, 0xD8};      /* [rbp-30h], [rbp-28h] */
        static const unsigned char impact_xy[] = {0xF2, 0x0F, 0x11, 0x75, 0xC0}, impact_z[] = {0x89, 0x5D, 0xC8}; /* [rbp-40h], [rbp-38h] */
        static const unsigned char read_aim[] = {0xF2, 0x41, 0x0F, 0x10, 0x06}, read_aim_z[] = {0x41, 0x8B, 0x46, 0x08}; /* [r14]: aimPoint */
        static const unsigned char x_load[] = {0xF3, 0x0F, 0x10, 0x45, 0xC0}, x_sub[] = {0xF3, 0x0F, 0x5C, 0x45, 0xD0};
        static const unsigned char z_load[] = {0xF3, 0x0F, 0x10, 0x45, 0xC8}, z_sub[] = {0xF3, 0x0F, 0x5C, 0x45, 0xD8};
        static const unsigned char x_over[] = {0x76, 0x04}, z_over[] = {0x0F, 0x97, 0xC1}; /* jbe (x within), seta cl (z over) */
        const unsigned char *p = at_rva(0x9A5454u);
        int32_t disp = 0;
        float constant = 0.0f;
        CHECK(*at_rva(0x9A53D9u) == 0xE8 && rel32_target(0x9A53D9u) == GET_IMPACT_POINT_RVA);
        CHECK(bytes_at(0x9A53E5u, read_aim, sizeof(read_aim)) && bytes_at(0x9A53EAu, aim_xy, sizeof(aim_xy)));
        CHECK(bytes_at(0x9A5401u, read_aim_z, sizeof(read_aim_z)) && bytes_at(0x9A5405u, aim_z, sizeof(aim_z)));
        CHECK(bytes_at(0x9A5408u, impact_xy, sizeof(impact_xy)) && bytes_at(0x9A540Du, impact_z, sizeof(impact_z)));
        CHECK(bytes_at(0x9A5442u, x_load, sizeof(x_load)) && bytes_at(0x9A5447u, x_sub, sizeof(x_sub)));
        CHECK(bytes_at(0x9A546Fu, z_load, sizeof(z_load)) && bytes_at(0x9A5474u, z_sub, sizeof(z_sub)));
        CHECK(bytes_at(0x9A5466u, compare, sizeof(compare)) && bytes_at(0x9A5469u, x_over, sizeof(x_over)));
        CHECK(bytes_at(0x9A5483u, compare, sizeof(compare)) && bytes_at(0x9A5486u, z_over, sizeof(z_over)));
        CHECK(p && !memcmp(p, load_constant, sizeof(load_constant)));
        if (p) memcpy(&disp, p + 4, 4);
        p = at_rva(0x9A545Cu + (uint32_t)disp);
        CHECK(p != NULL);
        if (p) memcpy(&constant, p, 4);
        CHECK(constant == WL3_DSL_TOLERANCE);
    }
}

static LONG WINAPI crashed(EXCEPTION_POINTERS *e) {
    printf("FAIL delayed_strike_line_runtime %s: crashed (exception 0x%08lX)\n", scenario, (unsigned long)e->ExceptionRecord->ExceptionCode);
    return EXCEPTION_EXECUTE_HANDLER;
}

int main(int argc, char **argv) {
    setvbuf(stdout, NULL, _IONBF, 0);
    SetUnhandledExceptionFilter(crashed);
    test_ai_pick();
    test_shared_line_direct();
    test_candidate_fields();
    test_candidate_lines();
    test_cast_sent();
    test_post();
    test_offsets();
    test_image(argc > 1 ? argv[1] : NULL);
    if (failures) {
        printf("FAIL delayed_strike_line_runtime: %d of %d checks\n", failures, checks);
        return 1;
    }
    printf("PASS delayed_strike_line_runtime (%d checks): in a model of GetAoeScore's choice the AI fires Lock On only along a clear "
           "line, none with every line blocked, whoever casts, also with isDirect left on the cursor's shared line, while a "
           "non-delayed or arc ability, a guest and the feature off keep the base choice; a refused candidate keeps the rest of its "
           "result; a Lock On cast off its aim is sent with the aim as its impact and nothing else changed, while casts on their aim, "
           "other abilities, unknown or raising lookups, no NetworkAI and a guest send as they came; lines once per refusal and "
           "window, rate-limited with their dropped and limit lines; post-init; offsets as dump.cs; both windows match "
           "GameAssembly.dll once, the AI scoring and the three server commands are the only callers, the StraightLine case, the "
           "receivers' Mob.GetAbility and the player's x/z check against the tolerance are where the image has them\n",
           checks);
    return 0;
}
