#include <windows.h>
#include "../src/features/combat_ooc_ap_fix.c"
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const char *scenario;
static int checks, failures;
#define CHECK(expr)                                                                                                       \
    do {                                                                                                                  \
        ++checks;                                                                                                         \
        if (!(expr)) {                                                                                                    \
            printf("FAIL combat_ooc_ap_fix %s: %s (line %d)\n", scenario, #expr, __LINE__);                              \
            ++failures;                                                                                                   \
        }                                                                                                                 \
    } while (0)

#define MANAGED_THROW 0xE04D5448u
#define MOB_IN_COMBAT 0x84u
#define MOB_ZONE 0x88u
#define MOB_AP 0x110u
#define MOB_PREPARED 0x114u
#define TAKE_DAMAGE_RVA 0x952220u
#define TAKE_DAMAGE_END 0x952910u
#define SET_FIELD_RVA 0x836FC0u
#define SET_FIELD_TAIL_JUMP_RVA 0x951E80u
#define START_COMBAT_RVA 0x10A5430u
#define ADD_MOB_RVA 0x10AE3D0u
#define ADD_GROUP_RVA 0x10AD9F0u
#define FIELD MOB_AP_SPENT_OUT_OF_COMBAT

typedef struct {
    char text[64];
} fstring;
typedef struct {
    bool alive;
} fzone;
typedef struct fmob {
    unsigned char raw[0x200];
    fstring name;
    uint32_t net;
    int turn_start_ap, weapon_cost;
    bool merged;
} fmob;
typedef enum { WEAPON, ABILITY, ABILITY_ENDS_TURN } attack_kind;
typedef struct {
    attack_kind kind;
    int ap_cost;
} fresult;

static bool active, bindings_broken, netid_unbound;
static uint32_t caller_rva;
static uint64_t now;
static int logs, store_runs;
static char last_log[800], first_log[800], previous_log[800], expected[400];
static char npc_token, mob_token, behaviour_token, name_method, netid_method;
static fzone fights[WL3_TURNLOG_BURST + 16];
static int fight_count;

int wl3_feature_active(const wl3_feature *f) { return f == &combat_ooc_ap_fix && active; }
void wl3_log(const char *fmt, ...) {
    va_list a;
    memcpy(previous_log, last_log, sizeof(previous_log));
    va_start(a, fmt);
    vsnprintf(last_log, sizeof(last_log), fmt, a);
    va_end(a);
    if (!logs) memcpy(first_log, last_log, sizeof(first_log));
    ++logs;
}
DWORD wl3_rva_of(const void *address) {
    (void)address;
    return caller_rva;
}
static uint64_t fake_clock(void) { return now; }
static bool model_in_combat(void *mob, const MethodInfo *m) {
    fzone *zone = F(fzone *, mob, MOB_ZONE);
    (void)m;
    return F(bool, mob, MOB_IN_COMBAT) && zone && zone->alive;
}
void *wl3_rva(DWORD rva) { return rva == IN_COMBAT_RVA ? (void *)model_in_combat : NULL; }
Il2CppClass *wl3_class(const char *ns, const char *name) {
    if (!strcmp(ns, "") && !strcmp(name, "Npc")) return (Il2CppClass *)&npc_token;
    if (!strcmp(ns, "") && !strcmp(name, "Mob")) return (Il2CppClass *)&mob_token;
    if (!strcmp(ns, "UnityEngine.Networking") && !strcmp(name, "NetworkBehaviour")) return (Il2CppClass *)&behaviour_token;
    return NULL;
}
const MethodInfo *wl3_method(Il2CppClass *c, const char *name, int argc) {
    return c == (Il2CppClass *)&behaviour_token && !strcmp(name, "get_netId") && !argc && !netid_unbound ? (const MethodInfo *)&netid_method : NULL;
}
const MethodInfo *wl3_ui_method_rva(Il2CppClass *c, const char *name, DWORD rva) {
    if (bindings_broken) return NULL;
    if (c == (Il2CppClass *)&npc_token && !strcmp(name, "StoreAPSpentOutOfCombat") && rva == 0x951D50u) return (const MethodInfo *)&npc_token;
    if (c == (Il2CppClass *)&mob_token && !strcmp(name, "get_isInCombat") && rva == 0x836F30u) return (const MethodInfo *)&mob_token;
    return NULL;
}
const MethodInfo *wl3_ui_method(void *o, const char *name, int argc) {
    return o && !strcmp(name, "get_DisplayName") && !argc ? (const MethodInfo *)&name_method : NULL;
}
int wl3_ui_invoke_quiet(const MethodInfo *m, void *o, void **args, void **out) {
    fmob *mob = o;
    (void)args;
    *out = NULL;
    if (m == (const MethodInfo *)&name_method) *out = &mob->name;
    if (m == (const MethodInfo *)&netid_method) *out = &mob->net;
    return *out != NULL;
}
void *wl3_ui_unbox(void *o) { return o; }
void wl3_ui_utf8(void *s, char *out, size_t n) { snprintf(out, n, "%s", s ? ((fstring *)s)->text : ""); }

static const char *with(const char *fmt, ...) {
    va_list a;
    va_start(a, fmt);
    vsnprintf(expected, sizeof(expected), fmt, a);
    va_end(a);
    return expected;
}
static bool logged(const char *text) { return strstr(last_log, text) != NULL; }

static void raise_nre(void) { RaiseException(MANAGED_THROW, 0, 0, NULL); }
static int managed(EXCEPTION_POINTERS *p) { return p->ExceptionRecord->ExceptionCode == MANAGED_THROW ? EXCEPTION_EXECUTE_HANDLER : EXCEPTION_CONTINUE_SEARCH; }

/* Npc.StoreAPSpentOutOfCombat without apAdjustment (the detour reads back the game's own value). */
static void model_store(void *npc, void *attacker, void *result, const MethodInfo *m) {
    fmob *a = attacker;
    fresult *r = result;
    int cost = 0;
    (void)npc;
    (void)m;
    ++store_runs;
    if (!r || !a) {
        raise_nre();
        return;
    }
    switch (r->kind) {
    case WEAPON:
        cost = a->weapon_cost;
        break;
    case ABILITY:
        cost = r->ap_cost;
        break;
    case ABILITY_ENDS_TURN:
        cost = a->turn_start_ap;
        break;
    }
    F(int, a, FIELD) = cost > 0 ? cost : 0;
}

static fzone *new_fight(void) {
    fzone *z = &fights[fight_count++];
    z->alive = true;
    return z;
}
static void join(fmob *m, fzone *z) {
    F(bool, m, MOB_IN_COMBAT) = true;
    F(fzone *, m, MOB_ZONE) = z;
}
/* Npc.TakeDamage_Server's two stores (VA 0x180952220), simplified; sites() pins the calls. */
static void npc_hit(fmob *npc, fmob *attacker, fresult *r) {
    if (model_in_combat(npc, NULL)) {
        if (!model_in_combat(attacker, NULL)) {
            caller_rva = WL3_OOC_RET_JOIN;
            store_detour(npc, attacker, r, NULL);
            join(attacker, F(fzone *, npc, MOB_ZONE));
        }
        return;
    }
    caller_rva = WL3_OOC_RET_START;
    store_detour(npc, attacker, r, NULL);
    if (model_in_combat(attacker, NULL))
        join(npc, F(fzone *, attacker, MOB_ZONE));
    else {
        fzone *z = new_fight();
        join(npc, z);
        join(attacker, z);
    }
}
/* AIAction_Attack.IsComplete charges a PC the attack's actionPoints (Pc.RemoveActionPointsNoEndTurnCheck); for an ability
 * that ends the turn AIBehaviour_Base.SetActionPoints made that Mathf.Max(apCost, the PC's AP). */
static void charge(fmob *a, const fresult *r) {
    int ap = F(int, a, MOB_AP), cost = r->kind == WEAPON ? a->weapon_cost : r->ap_cost;
    if (r->kind == ABILITY_ENDS_TURN && ap > cost) cost = ap;
    F(int, a, MOB_AP) = ap - cost;
}
/* Mob.StartCombatTurn_Server (re/out/s9i2_ap.c), without lucky AP and shouldHaveNoAPOnTurnStart. */
static int turn_start(fmob *m) {
    if (!m->merged)
        F(int, m, MOB_AP) = m->turn_start_ap - F(int, m, FIELD) + F(int, m, MOB_PREPARED);
    else
        m->merged = false;
    F(int, m, MOB_PREPARED) = 0;
    F(int, m, FIELD) = 0;
    return F(int, m, MOB_AP);
}

static void reset(bool on) {
    active = on;
    bindings_broken = netid_unbound = false;
    caller_rva = 0;
    now = 0;
    logs = store_runs = 0;
    last_log[0] = first_log[0] = previous_log[0] = 0;
    memset(fights, 0, sizeof(fights));
    fight_count = 0;
    memset(&rate, 0, sizeof(rate));
    skips = 0;
    clock_ms = fake_clock;
    store_original = model_store;
    in_combat = model_in_combat;
    netid_m = (const MethodInfo *)&netid_method;
}
static fmob *character(fmob *m, const char *name, uint32_t net, int faction, int turn_start_ap, int weapon_cost) {
    memset(m, 0, sizeof(*m));
    snprintf(m->name.text, sizeof(m->name.text), "%s", name);
    m->net = net;
    m->turn_start_ap = turn_start_ap;
    m->weapon_cost = weapon_cost;
    F(int, m, MOB_FACTION) = faction;
    return m;
}
static fmob *npc(fmob *m, uint32_t net) { return character(m, "Raider", net, 55, 10, 4); }
static fmob *fighting(fmob *pc, int ap) {
    join(pc, new_fight());
    F(int, pc, MOB_AP) = ap;
    return pc;
}
static const char *who(const fmob *pc, const fmob *hit) {
    return with("\"%s\" net=%u faction %d is already in a fight and hit net=%u", pc->name.text, pc->net, F(int, pc, MOB_FACTION), hit->net);
}

static int outsider_shot_next_turn(bool fixed, fmob *nova, fmob *raider) {
    fresult shot = {WEAPON, 0};
    reset(fixed);
    fighting(character(nova, "Nova", 1956, 232, 14, 7), 9);
    npc(raider, 1892);
    charge(nova, &shot);
    npc_hit(raider, nova, &shot);
    CHECK(F(fzone *, raider, MOB_ZONE) == F(fzone *, nova, MOB_ZONE) && fight_count == 1);
    return turn_start(nova);
}
static void in_fight_attack(void) {
    fmob nova, raider;
    int next;
    scenario = "base game: the in-fight shot is charged from the turn and again at the next turn start";
    next = outsider_shot_next_turn(false, &nova, &raider);
    CHECK(next == nova.turn_start_ap - nova.weapon_cost && logs == 0 && store_runs == 1);
    scenario = "fixed: the next turn starts with its full AP and one line names the skip";
    next = outsider_shot_next_turn(true, &nova, &raider);
    CHECK(next == nova.turn_start_ap && store_runs == 1 && logs == 1 && skips == 1);
    CHECK(logged(with("combat_ooc_ap_fix: #1 ")) && logged(who(&nova, &raider)));
    CHECK(logged(with("store of %d is skipped (the field stays 0)", nova.weapon_cost)));
    CHECK(logged(with("%s, return RVA 0x%X", wl3_ooc_caller_name(WL3_OOC_RET_START), WL3_OOC_RET_START)));
    CHECK(!logged("dropped"));
}
static void ends_turn_ability(void) {
    fmob pc, raider;
    fresult blast = {ABILITY_ENDS_TURN, 4};
    int prepared = 2;
    for (int fixed = 0; fixed < 2; ++fixed) {
        reset(fixed != 0);
        scenario = fixed ? "fixed: an ability that ends the turn costs this turn's AP only" : "base game: an ability that ends the turn costs the whole next turn too";
        fighting(character(&pc, "Ajax", 1957, 0, 11, 3), blast.ap_cost + 2);
        npc(&raider, 1893);
        charge(&pc, &blast);
        CHECK(F(int, &pc, MOB_AP) == 0);
        F(int, &pc, MOB_PREPARED) = prepared;
        npc_hit(&raider, &pc, &blast);
        CHECK(turn_start(&pc) == (fixed ? pc.turn_start_ap + prepared : prepared));
        CHECK(fixed ? logged(with("store of %d is skipped", pc.turn_start_ap)) : logs == 0);
    }
}
static void openers(void) {
    fmob pc, raider, guard;
    fresult shot = {WEAPON, 0}, aimed = {ABILITY, 5};
    reset(true);
    scenario = "control: an opening shot from outside any fight is still charged at the new fight's first turn, with no line";
    character(&pc, "Nova", 221, 232, 14, 7);
    npc(&raider, 300);
    npc_hit(&raider, &pc, &shot);
    CHECK(fight_count == 1 && model_in_combat(&pc, NULL) && F(int, &pc, FIELD) == pc.weapon_cost);
    CHECK(turn_start(&pc) == pc.turn_start_ap - pc.weapon_cost && logs == 0 && skips == 0);
    scenario = "control: an attacker from outside joining the hit NPC's fight is charged at its next turn start, with no line";
    reset(true);
    character(&pc, "Alexandra", 1433, 1, 11, 3);
    npc(&guard, 1450);
    join(&guard, new_fight());
    npc_hit(&guard, &pc, &shot);
    CHECK(F(fzone *, &pc, MOB_ZONE) == &fights[0] && turn_start(&pc) == pc.turn_start_ap - pc.weapon_cost && logs == 0);
    scenario = "control: an ability opener stores its apCost";
    reset(true);
    character(&pc, "Ajax", 220, 0, 11, 3);
    npc(&raider, 301);
    npc_hit(&raider, &pc, &aimed);
    CHECK(F(int, &pc, FIELD) == aimed.ap_cost && turn_start(&pc) == pc.turn_start_ap - aimed.ap_cost && logs == 0);
}
static void pending_opener(void) {
    fmob pc, guard, raider;
    fresult shot = {WEAPON, 0};
    int opener;
    reset(true);
    scenario = "fixed: an opener's charge still pending when the attacker, now in the fight, hits another outsider is kept";
    character(&pc, "Alexandra", 1433, 1, 11, 3);
    opener = pc.weapon_cost;
    npc(&guard, 1450);
    join(&guard, new_fight());
    npc_hit(&guard, &pc, &shot);
    pc.weapon_cost = opener + 4;
    npc_hit(npc(&raider, 1460), &pc, &shot);
    CHECK(F(int, &pc, FIELD) == opener && logged(with("store of %d is skipped (the field stays %d)", pc.weapon_cost, opener)));
    CHECK(turn_start(&pc) == pc.turn_start_ap - opener && F(fzone *, &raider, MOB_ZONE) == &fights[0] && fight_count == 1);
}
static void fight_state(void) {
    fmob pc, raider;
    fresult shot = {WEAPON, 0};
    int carried = 5;
    scenario = "a character whose fight is gone (combatZone no longer alive) is out of a fight, as the game reads it, so it stores";
    reset(true);
    fighting(character(&pc, "Nova", 1956, 232, 14, 7), 9);
    fights[0].alive = false;
    npc_hit(npc(&raider, 1892), &pc, &shot);
    CHECK(F(int, &pc, FIELD) == pc.weapon_cost && logs == 0 && fight_count == 2 && F(fzone *, &pc, MOB_ZONE) == &fights[1]);
    scenario = "a character with inCombat cleared stores too";
    reset(true);
    fighting(character(&pc, "Nova", 1956, 232, 14, 7), 9);
    F(bool, &pc, MOB_IN_COMBAT) = false;
    npc_hit(npc(&raider, 1892), &pc, &shot);
    CHECK(F(int, &pc, FIELD) == pc.weapon_cost && logs == 0);
    scenario = "a merge's carried-over AP still skip the subtraction and clear the field";
    reset(false);
    fighting(character(&pc, "Nova", 1956, 232, 14, 7), carried);
    pc.merged = true;
    F(int, &pc, FIELD) = pc.weapon_cost;
    CHECK(turn_start(&pc) == carried && F(int, &pc, FIELD) == 0);
}
static void raises(void) {
    fmob pc, raider;
    bool caught = false;
    int pending = 3;
    reset(true);
    scenario = "a store that raises (no AttackResult) raises through the detour, leaves the field and writes no line";
    fighting(character(&pc, "Nova", 1956, 232, 14, 7), 9);
    F(int, &pc, FIELD) = pending;
    __try {
        npc_hit(npc(&raider, 1892), &pc, NULL);
    } __except (managed(GetExceptionInformation())) {
        caught = true;
    }
    CHECK(caught && store_runs == 1 && F(int, &pc, FIELD) == pending && logs == 0 && skips == 0);
    scenario = "no attacker: the original runs (and raises, as the base game's does) without the detour reading it";
    caught = false;
    __try {
        caller_rva = WL3_OOC_RET_START;
        store_detour(&raider, NULL, &(fresult){WEAPON, 0}, NULL);
    } __except (managed(GetExceptionInformation())) {
        caught = true;
    }
    CHECK(caught && store_runs == 2 && logs == 0);
}
static void skip_one(fmob *pc, uint32_t net) {
    fmob raider;
    fresult shot = {WEAPON, 0};
    fighting(character(pc, "Nova", net, 232, 14, 7), 9);
    npc_hit(npc(&raider, 1892), pc, &shot);
}
static void rate_limit(void) {
    static fmob pcs[WL3_TURNLOG_BURST + 3];
    fmob late;
    bool kept = true;
    int before;
    reset(true);
    scenario = "a burst of skips past the rate limit writes the limit's lines, and every skip is counted and restores its field";
    for (unsigned i = 0; i < WL3_COUNT(pcs); ++i) {
        skip_one(&pcs[i], 2000 + i);
        kept = kept && F(int, &pcs[i], FIELD) == 0;
    }
    CHECK(kept && logs == (int)WL3_TURNLOG_BURST && skips == WL3_COUNT(pcs));
    scenario = "after a refill the next line says how many were dropped, and its count includes them";
    now += WL3_TURNLOG_REFILL_MS;
    skip_one(&late, 3000);
    CHECK(logs == (int)WL3_TURNLOG_BURST + 2 && F(int, &late, FIELD) == 0);
    CHECK(strstr(previous_log, with("combat_ooc_ap_fix: %u lines were dropped by the rate limit", (unsigned)(WL3_COUNT(pcs) - WL3_TURNLOG_BURST))) != NULL);
    CHECK(logged(with("#%u ", (unsigned)WL3_COUNT(pcs) + 1u)) && !logged("later lines"));
    scenario = "the limit's last line of the session says so, and later skips write nothing but are still counted";
    rate.written = WL3_TURNLOG_TOTAL - 1;
    now += WL3_TURNLOG_REFILL_MS;
    skip_one(&late, 3001);
    CHECK(logged("; later lines of combat_ooc_ap_fix are dropped"));
    before = logs;
    now += WL3_TURNLOG_REFILL_MS;
    skip_one(&late, 3002);
    CHECK(logs == before && skips == WL3_COUNT(pcs) + 3u && F(int, &late, FIELD) == 0);
}
static void inactive(void) {
    fmob pc, raider;
    fresult shot = {WEAPON, 0};
    reset(false);
    scenario = "inactive: the original runs as the base game's, with no line";
    fighting(character(&pc, "Nova", 1956, 232, 14, 7), 9);
    npc_hit(npc(&raider, 1892), &pc, &shot);
    CHECK(F(int, &pc, FIELD) == pc.weapon_cost && logs == 0 && skips == 0);
}
static void lines(void) {
    char out[400];
    wl3_ooc_line l = {"", 7, 1, 8, 4, 0, 0x123456u, 3, false};
    scenario = "line: an unknown name and caller";
    wl3_ooc_format(out, sizeof(out), &l);
    CHECK(strstr(out, with("#%u \"?\" net=%u faction %d is already in a fight and hit net=%u", l.count, l.net, l.faction, l.npc_net)) &&
          strstr(out, with("the caller at return RVA 0x%X", l.caller_rva)));
    l.caller_rva = 0;
    wl3_ooc_format(out, sizeof(out), &l);
    CHECK(strstr(out, "a caller outside GameAssembly") != NULL);
    l.caller_rva = WL3_OOC_RET_JOIN;
    wl3_ooc_format(out, sizeof(out), &l);
    CHECK(strstr(out, with("CombatZone.AddMobToExistingCombat_Server next), return RVA 0x%X", WL3_OOC_RET_JOIN)) != NULL);
    scenario = "line: a short buffer ends within it";
    CHECK(wl3_ooc_format(out, 16, &l) == 15 && strlen(out) == 15 && !wl3_ooc_format(out, 0, &l));
    scenario = "line: only the two return sites have names";
    CHECK(wl3_ooc_caller_name(WL3_OOC_RET_START) && wl3_ooc_caller_name(WL3_OOC_RET_JOIN) && !wl3_ooc_caller_name(WL3_OOC_RET_START - 5u));
}
static void post_checks(void) {
    fmob pc, raider;
    fresult shot = {WEAPON, 0};
    scenario = "post_init binds both methods by name and RVA and writes the ready line on any peer";
    reset(true);
    in_combat = NULL;
    netid_m = NULL;
    CHECK(post() == 1 && in_combat == model_in_combat && netid_m == (const MethodInfo *)&netid_method && logged("combat_ooc_ap_fix ready:") &&
          logged("only the host writes skip lines"));
    scenario = "post_init fails when either method isn't at its RVA";
    reset(true);
    bindings_broken = true;
    CHECK(post() == 0 && logged("post_init FAIL"));
    scenario = "post_init without get_netId still succeeds, and its lines read net=0";
    reset(true);
    netid_unbound = true;
    CHECK(post() == 1 && strstr(first_log, "get_netId didn't bind") != NULL);
    fighting(character(&pc, "Nova", 1956, 232, 14, 7), 9);
    npc_hit(npc(&raider, 1892), &pc, &shot);
    CHECK(logged(with("\"%s\" net=0 faction %d is already in a fight and hit net=0", pc.name.text, F(int, &pc, MOB_FACTION))));
    scenario = "descriptor: flags 0 (every player count), one 5-byte entry hook, two offsets, ui_api";
    CHECK(combat_ooc_ap_fix.flags == 0 && combat_ooc_ap_fix.hook_count == 1 && !combat_ooc_ap_fix.patch_count && combat_ooc_ap_fix.offset_count == 2 &&
          combat_ooc_ap_fix.post_init == post && combat_ooc_ap_fix.dependency_count == 1 && !strcmp(combat_ooc_ap_fix.dependencies[0], "ui_api"));
    CHECK(hooks[0].site.rva == STORE_RVA && hooks[0].stolen == 5 && !hooks[0].site.mask && hooks[0].site.length == 23 && !hooks[0].site.fixup_count &&
          hooks[0].detour == (void *)store_detour && hooks[0].original_storage == (void *)&store_original);
    CHECK(offsets[0].expected == 0x11C && !strcmp(offsets[0].field, "apSpentOutOfCombat") && offsets[1].expected == 0x164);
}

typedef struct {
    unsigned char *data;
    long long size;
} image;
static uint32_t rel32_target(const unsigned char *w, uint32_t rva, size_t operand, size_t end) {
    int32_t rel;
    memcpy(&rel, w + operand, sizeof(rel));
    return rva + (uint32_t)end + (uint32_t)rel;
}
static bool image_at(const image *im, uint32_t rva, unsigned char *out, size_t n, bool *executable) {
    uint32_t pe = *(uint32_t *)(im->data + 0x3c), count = *(uint16_t *)(im->data + pe + 6), optional = *(uint16_t *)(im->data + pe + 20);
    for (uint32_t i = 0; i < count; i++) {
        unsigned char *s = im->data + pe + 24 + optional + 40 * i;
        uint32_t va = *(uint32_t *)(s + 12), rsize = *(uint32_t *)(s + 16), raw = *(uint32_t *)(s + 20), flags = *(uint32_t *)(s + 36);
        if (rva >= va && rva + n <= va + rsize) {
            memcpy(out, im->data + raw + (rva - va), n);
            if (executable) *executable = (flags & IMAGE_SCN_MEM_EXECUTE) != 0;
            return true;
        }
    }
    return false;
}
static int occurrences(const image *im, const unsigned char *bytes, size_t n) {
    int found = 0;
    for (long long at = 0; at + (long long)n <= im->size; ++at)
        if (im->data[at] == bytes[0] && !memcmp(im->data + at, bytes, n)) ++found;
    return found;
}
static void references(const image *im, uint32_t target, uint32_t *rets, int *calls, uint32_t *jumps, int *jump_count, int cap) {
    uint32_t pe = *(uint32_t *)(im->data + 0x3c), count = *(uint16_t *)(im->data + pe + 6), optional = *(uint16_t *)(im->data + pe + 20);
    *calls = *jump_count = 0;
    for (uint32_t i = 0; i < count; i++) {
        unsigned char *s = im->data + pe + 24 + optional + 40 * i;
        uint32_t va = *(uint32_t *)(s + 12), rsize = *(uint32_t *)(s + 16), raw = *(uint32_t *)(s + 20), flags = *(uint32_t *)(s + 36);
        if (!(flags & IMAGE_SCN_MEM_EXECUTE)) continue;
        for (uint32_t at = 0; at + 5 <= rsize; ++at) {
            unsigned char op = im->data[raw + at];
            if ((op != 0xe8 && op != 0xe9) || rel32_target(im->data + raw, va, at + 1, at + 5) != target) continue;
            if (op == 0xe8 && *calls < cap) rets[(*calls)++] = va + at + 5;
            if (op == 0xe9 && *jump_count < cap) jumps[(*jump_count)++] = va + at;
        }
    }
}
static bool calls_to(const image *im, uint32_t call_rva, uint32_t target) {
    unsigned char b[5];
    return image_at(im, call_rva, b, 5, NULL) && b[0] == 0xe8 && rel32_target(b, call_rva, 1, 5) == target;
}
static bool bytes_at(const image *im, uint32_t rva, const unsigned char *want, size_t n) {
    unsigned char b[16];
    return n <= sizeof(b) && image_at(im, rva, b, n, NULL) && !memcmp(b, want, n);
}
static void sites(const char *path) {
    FILE *f = NULL;
    image im = {NULL, 0};
    unsigned char window[sizeof(store_entry)];
    bool executable = false;
    uint32_t rets[8], jumps[8];
    int calls, jump_count;
    if (!path) {
        printf("SKIP combat_ooc_ap_fix sites against the image: no GameAssembly.dll given\n");
        return;
    }
    if (fopen_s(&f, path, "rb") || !f) {
        printf("FAIL combat_ooc_ap_fix: cannot open %s\n", path);
        ++failures;
        return;
    }
    CHECK(!_fseeki64(f, 0, SEEK_END) && (im.size = _ftelli64(f)) > 0 && !_fseeki64(f, 0, SEEK_SET));
    im.data = im.size > 0 ? malloc((size_t)im.size) : NULL;
    CHECK(im.data && fread(im.data, 1, (size_t)im.size, f) == (size_t)im.size);
    fclose(f);
    if (!im.data) return;
    scenario = "sites: the hook window matches the image byte for byte and occurs once in it";
    CHECK(image_at(&im, STORE_RVA, window, sizeof(window), &executable) && executable && !memcmp(window, store_entry, sizeof(window)));
    CHECK(occurrences(&im, store_entry, sizeof(store_entry)) == 1);
    scenario = "sites: the image's calls of the store are the caller table's two, both in Npc.TakeDamage_Server, and none jumps there";
    references(&im, STORE_RVA, rets, &calls, jumps, &jump_count, 8);
    CHECK(calls == 2 && !jump_count);
    for (int i = 0; i < calls; ++i) CHECK(wl3_ooc_caller_name(rets[i]) && rets[i] > TAKE_DAMAGE_RVA && rets[i] < TAKE_DAMAGE_END);
    scenario = "sites: Mob.set_APSpentOutOfCombat is reached only by the store's tail jump, and writes the field after Math.Max";
    references(&im, SET_FIELD_RVA, rets, &calls, jumps, &jump_count, 8);
    CHECK(!calls && jump_count == 1 && jumps[0] == SET_FIELD_TAIL_JUMP_RVA);
    CHECK(bytes_at(&im, 0x837019u, (const unsigned char[]){0x89, 0x87, 0x1c, 0x01, 0x00, 0x00}, 6) && calls_to(&im, 0x83700Fu, 0x1F95F60u));
    scenario = "sites: the first call is gated by Mob.get_isInCombat on the attacker it passes, the second by none; what follows each";
    CHECK(calls_to(&im, 0x95287Bu, IN_COMBAT_RVA) && bytes_at(&im, 0x952878u, (const unsigned char[]){0x48, 0x8b, 0xce}, 3) &&
          bytes_at(&im, 0x9528DCu, (const unsigned char[]){0x48, 0x8b, 0xd6}, 3));
    CHECK(calls_to(&im, WL3_OOC_RET_JOIN - 5u, STORE_RVA) && calls_to(&im, 0x9528FCu, ADD_MOB_RVA));
    CHECK(calls_to(&im, WL3_OOC_RET_START - 5u, STORE_RVA) && calls_to(&im, 0x952841u, START_COMBAT_RVA));
    scenario = "sites: StartCombat_Server's join of an attacker's own fight follows the same getter on that attacker";
    CHECK(calls_to(&im, 0x10A554Eu, IN_COMBAT_RVA) && calls_to(&im, 0x10A55A3u, ADD_GROUP_RVA));
    scenario = "sites: the getter reads inCombat (+84h) and combatZone (+88h), as the model does";
    CHECK(bytes_at(&im, 0x836F54u, (const unsigned char[]){0x80, 0xbb, 0x84, 0x00, 0x00, 0x00, 0x00}, 7) &&
          bytes_at(&im, 0x836F6Cu, (const unsigned char[]){0x48, 0x8b, 0x9b, 0x88, 0x00, 0x00, 0x00}, 7));
    free(im.data);
}

int main(int argc, char **argv) {
    setvbuf(stdout, NULL, _IONBF, 0);
    in_fight_attack();
    ends_turn_ability();
    openers();
    pending_opener();
    fight_state();
    raises();
    rate_limit();
    inactive();
    lines();
    post_checks();
    sites(argc > 1 ? argv[1] : NULL);
    if (failures) return 1;
    printf("PASS combat_ooc_ap_fix (%d checks): through the hooked store, a character in a fight who hits an NPC outside it "
           "starts its next turn with full AP (the base game's store charges the shot again, or the whole turn for an ability "
           "that ends it), with a line naming the attacker, the NPC, the skipped AP, the kept field and the caller, through the "
           "shared rate limit with a running count and the dropped lines counted; "
           "an opener from outside a fight, a join from outside and a character whose fight is gone still store; a pending "
           "opener's charge is kept; a raising store raises through with no line; the window matches the image once, the "
           "image's two calls of the store are the table's in Npc.TakeDamage_Server, the setter is reached only by the store's "
           "tail jump, and the first call and StartCombat_Server's join test the same getter\n",
           checks);
    return 0;
}
