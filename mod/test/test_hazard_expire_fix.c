#include <windows.h>
#include "../src/features/hazard_expire_fix.c"
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>

static const char *scenario;
static int checks, failures;
#define CHECK(expr)                                                                                                       \
    do {                                                                                                                  \
        ++checks;                                                                                                         \
        if (!(expr)) {                                                                                                    \
            printf("FAIL hazard_expire_fix %s: %s (line %d)\n", scenario, #expr, __LINE__);                              \
            ++failures;                                                                                                   \
        }                                                                                                                 \
    } while (0)

#define MANAGED_THROW 0xE04D5448u
#define EXPIRE_RVA 0xFD5E30u
#define DEATH_ACTIONS_RVA 0x819570u
#define RAISER_SITE_RVA 0xFD6051u
#define RAISER_RVA 0x2F1270u
#define SET_ENABLED_RVA 0x2B11C10u
#define WINDOW_BYTES 32u
#define TRAIL_PATH_RVA (EXPIRE_COLLIDER_RVA + WINDOW_BYTES)
#define HAZARDS 4
#define MOBS ((int)WL3_HZX_LOG_LIMIT + 3)

typedef struct {
    char text[64];
} fstring;
typedef struct {
    unsigned char raw[0x40];
} fidentity;
typedef struct fobj {
    unsigned char raw[0x100];
    fstring name;
    fidentity identity;
    int hazard_expired, collider_disabled;
    bool has_fx;
    struct fobj *children[HAZARDS];
    int child_count;
    struct fobj *inner_death;
    bool tail_ran;
} fobj;

static fobj hazards[MOBS * HAZARDS], mobs[MOBS], collider_token, *sent[MOBS * HAZARDS];
static unsigned char installed[WINDOW_BYTES];
static bool active, host, game_missing;
static uint32_t caller_rva;
static int logs, name_reads, sent_count, client_errors, lands_elsewhere, unity_caught, death_actions_runs, rpc_handled, handler_raises;
static bool fight_end_ran, revive_ran;
static char last_log[800], first_log[800];
static char fake_name_method, object_token;
static bool name_unbound;

int wl3_feature_active(const wl3_feature *f) { return (f == &hazard_expire_fix || f == &hazard_expire_log) && active; }
void wl3_log(const char *fmt, ...) {
    va_list a;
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
Il2CppClass *wl3_class(const char *ns, const char *name) { return !strcmp(ns, "UnityEngine") && !strcmp(name, "Object") ? (Il2CppClass *)&object_token : NULL; }
const MethodInfo *wl3_method(Il2CppClass *c, const char *name, int argc) {
    return c == (Il2CppClass *)&object_token && !strcmp(name, "get_name") && !argc && !name_unbound ? (const MethodInfo *)&fake_name_method : NULL;
}
int wl3_ui_invoke_quiet(const MethodInfo *m, void *o, void **args, void **out) {
    (void)args;
    if (m == (const MethodInfo *)&fake_name_method) ++name_reads;
    *out = m == (const MethodInfo *)&fake_name_method && o ? &((fobj *)o)->name : NULL;
    return *out != NULL;
}
void wl3_ui_utf8(void *s, char *out, size_t n) { snprintf(out, n, "%s", s ? ((fstring *)s)->text : ""); }

static uint32_t rel32_target(const unsigned char *w, uint32_t rva, size_t operand, size_t end) {
    int32_t rel;
    memcpy(&rel, w + operand, sizeof(rel));
    return rva + (uint32_t)end + (uint32_t)rel;
}
static uint32_t rel8_target(const unsigned char *w, uint32_t rva, size_t operand, size_t end) { return rva + (uint32_t)end + (uint32_t)(int32_t)(int8_t)w[operand]; }
static void apply_patch(const wl3_patch *p, unsigned char *w) {
    for (size_t i = 0; i < p->length; ++i) w[p->offset + i] = (unsigned char)(p->value >> (8 * i));
}
static void install(bool fixed) {
    memcpy(installed, expire_collider_bytes, WINDOW_BYTES);
    if (fixed) apply_patch(&fix_patches[0], installed);
}

static void raise_nre(void) { RaiseException(MANAGED_THROW, 0, 0, NULL); }
static int managed(EXCEPTION_POINTERS *p) { return p->ExceptionRecord->ExceptionCode == MANAGED_THROW ? EXCEPTION_EXECUTE_HANDLER : EXCEPTION_CONTINUE_SEARCH; }

/* The collider branch is decoded from the installed window's bytes, so the patch's own value decides whether a death
 * raises. */
static void model_expire(void *self, const MethodInfo *m) {
    fobj *h = self;
    uint32_t null_target = rel32_target(installed, EXPIRE_COLLIDER_RVA, EXPIRE_NULL_JE_OPERAND, 22);
    (void)m;
    if (game_missing) {
        raise_nre();
        return;
    }
    ++h->hazard_expired;
    if (installed[7] != 0x75 || rel8_target(installed, EXPIRE_COLLIDER_RVA, 8, 9) != TRAIL_PATH_RVA) {
        ++lands_elsewhere;
        return;
    }
    if (!F(bool, h, HAZARD_IS_TRAIL)) {
        if (F(void *, h, HAZARD_COLLIDER))
            ++h->collider_disabled;
        else if (null_target == RAISER_SITE_RVA) {
            raise_nre();
            return;
        } else if (null_target != TRAIL_PATH_RVA) {
            ++lands_elsewhere;
            return;
        }
    }
    if (host)
        sent[sent_count++] = h;
    else
        ++client_errors;
}
/* Hazard.RpcExpire on the host's own client: it raises for a hazard that isn't a trail with no hazardFx, or a trail
 * with no hazardTrail. */
static void local_client_rpcs(void) {
    for (int i = 0; i < sent_count; ++i) {
        __try {
            if (!sent[i]->has_fx) raise_nre();
            ++rpc_handled;
        } __except (managed(GetExceptionInformation())) {
            ++handler_raises;
        }
    }
}
static void model_death_actions(void *self, void *result, const MethodInfo *m) {
    fobj *mob = self;
    (void)result;
    (void)m;
    ++death_actions_runs;
    if (mob->inner_death) death_actions_detour(mob->inner_death, NULL, NULL);
    for (int i = 0; i < mob->child_count; ++i) {
        caller_rva = WL3_HZX_RET_DEATH_ACTIONS;
        expire_detour(mob->children[i], NULL);
    }
}
static void npc_die_client(fobj *npc) {
    death_actions_detour(npc, NULL, NULL);
    npc->tail_ran = true;
}
/* NetworkConnection.HandleReader has no handler, so a raise loses the rest of the packet. */
static void packet(fobj *npc) {
    __try {
        npc_die_client(npc);
        fight_end_ran = true;
        revive_ran = true;
    } __except (managed(GetExceptionInformation())) {
        ++unity_caught;
    }
}

static void set_name(fobj *o, const char *name) { snprintf(o->name.text, sizeof(o->name.text), "%s", name); }
static void set_net(fobj *o, uint32_t net) {
    void *view = &o->identity;
    memcpy(o->raw + BEHAVIOUR_VIEW, &view, sizeof(view));
    memcpy(o->identity.raw + IDENTITY_NET_ID, &net, sizeof(net));
}
static fobj *hazard_of(fobj *mob, const char *name, bool trail, bool collider) {
    fobj *h = &hazards[(mob - mobs) * HAZARDS + mob->child_count];
    void *c = collider ? &collider_token : NULL;
    memset(h, 0, sizeof(*h));
    set_name(h, name);
    h->raw[HAZARD_IS_TRAIL] = trail;
    h->has_fx = trail || collider;
    memcpy(h->raw + HAZARD_COLLIDER, &c, sizeof(c));
    mob->children[mob->child_count++] = h;
    return h;
}
static fobj *npc_at(int i, const char *name, uint32_t net) {
    fobj *n = &mobs[i];
    memset(n, 0, sizeof(*n));
    set_name(n, name);
    set_net(n, net);
    return n;
}
static void reset(const char *name, bool fixed, bool on) {
    scenario = name;
    install(fixed);
    active = on;
    host = game_missing = false;
    caller_rva = 0;
    logs = name_reads = sent_count = client_errors = lands_elsewhere = unity_caught = death_actions_runs = rpc_handled = handler_raises = 0;
    fight_end_ran = revive_ran = false;
    last_log[0] = first_log[0] = 0;
    missing = lines_written = 0;
    current = NULL;
    name_unbound = false;
    CHECK(log_post() == 1);
    logs = 0;
    first_log[0] = 0;
    expire_original = model_expire;
    death_actions_original = model_death_actions;
}

static bool named(uint32_t rva, const char *name) {
    const char *got = wl3_hzx_caller_name(rva);
    return got && !strcmp(got, name);
}
static void rules(void) {
    char text[640];
    size_t n;
    wl3_hzx_who dying = {"Raider(Clone)", 507, true}, unread = {NULL, 0, false};
    wl3_hzx_line l = {{"Hazard(Clone)", 0, false}, &dying, WL3_HZX_RET_DEATH_ACTIONS, 3, false};
    scenario = "rules: the collider step, as the patched branch takes it";
    CHECK(wl3_hzx_collider_step(false, true) == WL3_HZX_DISABLES_COLLIDER);
    CHECK(wl3_hzx_collider_step(false, false) == WL3_HZX_SKIPS_MISSING);
    CHECK(wl3_hzx_collider_step(true, false) == WL3_HZX_TRAIL_HAS_NONE && wl3_hzx_collider_step(true, true) == WL3_HZX_TRAIL_HAS_NONE);
    scenario = "rules: each caller by its return site, anything else has no name";
    CHECK(named(0x8197CDu, "Mob.DeathActions") && named(0x9F8F24u, "Game.<OnClientSetupScene>d__123.MoveNext"));
    CHECK(named(0xFD3AF1u, "HazardFx.ForceExpire") && named(0xFD85D6u, "Hazard.Tick_Server"));
    CHECK(named(0x118337Du, "Drama_e1001_OnLoad.HandleInteractableToggled"));
    CHECK(!wl3_hzx_caller_name(0x8197C8u) && !wl3_hzx_caller_name(0));
    scenario = "rules: the line says what Expire did with the hazard, and from DeathActions names the dying mob";
    n = wl3_hzx_format(text, sizeof(text), &l);
    CHECK(n == strlen(text));
    CHECK(!strcmp(text, "#3 Hazard \"Hazard(Clone)\" net=? has no collider to disable; Hazard.Expire skipped that step and returned; from "
                        "Mob.DeathActions for the dying \"Raider(Clone)\" net=507"));
    l.hazard.net_known = true;
    l.hazard.net = 912;
    l.dying = NULL;
    (void)wl3_hzx_format(text, sizeof(text), &l);
    CHECK(strstr(text, "\"Hazard(Clone)\" net=912 has") && strstr(text, "; from Mob.DeathActions (its dying mob wasn't recorded)"));
    l.dying = &dying;
    l.caller_rva = 0xFD85D6u;
    (void)wl3_hzx_format(text, sizeof(text), &l);
    CHECK(strstr(text, "; from Hazard.Tick_Server") && !strstr(text, "dying"));
    l.caller_rva = 0x2B6E4A1u;
    (void)wl3_hzx_format(text, sizeof(text), &l);
    CHECK(strstr(text, "; from the caller at return RVA 0x2B6E4A1"));
    l.caller_rva = 0;
    (void)wl3_hzx_format(text, sizeof(text), &l);
    CHECK(strstr(text, "; from a caller outside GameAssembly"));
    scenario = "rules: a missing name is ?, an unread net is ?, and the last line says later ones are dropped";
    l.caller_rva = WL3_HZX_RET_DEATH_ACTIONS;
    l.hazard.name = "";
    l.dying = &unread;
    l.last = true;
    (void)wl3_hzx_format(text, sizeof(text), &l);
    CHECK(strstr(text, "#3 Hazard \"?\" net=912 has") && strstr(text, "for the dying \"?\" net=?; later lines of hazard_expire_log are dropped"));
    CHECK(wl3_hzx_format(text, 8, &l) == 7 && strlen(text) == 7 && wl3_hzx_format(text, 0, &l) == 0 && wl3_hzx_format(NULL, 8, &l) == 0);
}

static fobj *conductive_beams_death(void) {
    fobj *npc = npc_at(0, "Raider(Clone)", 507);
    (void)hazard_of(npc, "Hazard(Clone)", false, false);
    (void)hazard_of(npc, "Fire(Clone)", false, true);
    (void)hazard_of(npc, "Trail(Clone)", true, false);
    return npc;
}
static void base_game(void) {
    fobj *npc;
    reset("base game: a guest's NPC with a collider-less hazard stops its death at that hazard and loses the rest of the packet", false, false);
    npc = conductive_beams_death();
    packet(npc);
    CHECK(unity_caught == 1 && npc->children[0]->hazard_expired == 1 && !npc->children[1]->hazard_expired && !npc->children[2]->hazard_expired);
    CHECK(!npc->tail_ran && !fight_end_ran && !revive_ran && !client_errors && !logs && !lands_elsewhere);
}
static void fixed_death(bool on, bool as_host) {
    fobj *npc;
    char title[220];
    snprintf(title, sizeof(title), "with the fix, the log %s, on the %s: every hazard expires, the death finishes and the packet goes on", on ? "on" : "off",
             as_host ? "host (whose RpcExpire for the hazard without FX raises on its own client)" : "guest");
    reset(title, true, on);
    host = as_host;
    npc = conductive_beams_death();
    packet(npc);
    local_client_rpcs();
    CHECK(!unity_caught && !lands_elsewhere && npc->tail_ran && fight_end_ran && revive_ran && death_actions_runs == 1);
    for (int i = 0; i < 3; ++i) CHECK(npc->children[i]->hazard_expired == 1);
    CHECK(!npc->children[0]->collider_disabled && npc->children[1]->collider_disabled == 1 && !npc->children[2]->collider_disabled);
    CHECK(as_host ? sent_count == 3 && !client_errors && rpc_handled == 2 && handler_raises == 1 : client_errors == 3 && !sent_count);
    CHECK(missing == (on ? 1u : 0u) && logs == (on ? 1 : 0) && name_reads == (on ? 2 : 0) && !current);
    CHECK(!on || !strcmp(last_log, "hazard_expire_log: #1 Hazard \"Hazard(Clone)\" net=? has no collider to disable; Hazard.Expire skipped that step "
                                   "and returned; from Mob.DeathActions for the dying \"Raider(Clone)\" net=507"));
}
static void raised_after_decision(void) {
    fobj *npc;
    reset("an Expire that raises after the hook's decision (no Game instance) writes no line and counts no skip", true, true);
    game_missing = true;
    npc = conductive_beams_death();
    packet(npc);
    CHECK(unity_caught == 1 && !logs && !missing && !name_reads && !current && !npc->tail_ran);
}
static void callers(void) {
    fobj *loose;
    static const uint32_t sites[] = {0x9F8F24u, 0xFD3AF1u, 0xFD85D6u, 0x118337Du};
    reset("another caller's expiry is named by its return site, with no dying mob", true, true);
    loose = npc_at(1, "Holder", 1);
    for (size_t i = 0; i < WL3_COUNT(sites); ++i) {
        fobj *h = hazard_of(loose, "Hazard(Clone)", false, false);
        set_net(h, 900u + (uint32_t)i);
        caller_rva = sites[i];
        expire_detour(h, NULL);
        CHECK(h->hazard_expired == 1 && wl3_hzx_caller_name(sites[i]) && strstr(last_log, wl3_hzx_caller_name(sites[i])) && !strstr(last_log, "dying"));
    }
    CHECK(logs == 4 && missing == 4 && strstr(last_log, "#4 Hazard \"Hazard(Clone)\" net=903 has"));
    reset("a DeathActions return site with no frame (the hook missed) says the mob wasn't recorded", true, true);
    loose = npc_at(1, "Holder", 1);
    caller_rva = WL3_HZX_RET_DEATH_ACTIONS;
    expire_detour(hazard_of(loose, "Hazard(Clone)", false, false), NULL);
    CHECK(logs == 1 && strstr(last_log, "from Mob.DeathActions (its dying mob wasn't recorded)") && name_reads == 1);
    reset("inside a death, an expiry from another site doesn't borrow the dying mob", true, true);
    {
        dying frame;
        frame.outer = NULL;
        frame.mob = npc_at(2, "Raider(Clone)", 507);
        loose = npc_at(1, "Holder", 1);
        current = &frame;
        caller_rva = 0xFD85D6u;
        expire_detour(hazard_of(loose, "Hazard(Clone)", false, false), NULL);
        current = NULL;
        CHECK(logs == 1 && strstr(last_log, "from Hazard.Tick_Server") && !strstr(last_log, "Raider") && name_reads == 1);
    }
    reset("a trail hazard and a hazard with a collider write no line", true, true);
    loose = npc_at(1, "Holder", 1);
    caller_rva = WL3_HZX_RET_DEATH_ACTIONS;
    expire_detour(hazard_of(loose, "Trail(Clone)", true, false), NULL);
    expire_detour(hazard_of(loose, "Fire(Clone)", false, true), NULL);
    CHECK(!logs && !missing && !name_reads && loose->children[0]->hazard_expired == 1 && loose->children[1]->collider_disabled == 1);
}
static void frames(void) {
    fobj *a, *b;
    reset("each death names its own mob, and the frame is gone after it", true, true);
    a = npc_at(0, "First(Clone)", 11);
    b = npc_at(1, "Second(Clone)", 12);
    (void)hazard_of(a, "Hazard(Clone)", false, false);
    (void)hazard_of(b, "Hazard(Clone)", false, false);
    packet(a);
    CHECK(strstr(last_log, "\"First(Clone)\" net=11") && !current);
    packet(b);
    CHECK(strstr(last_log, "\"Second(Clone)\" net=12") && strstr(last_log, "#2 ") && !current && a->tail_ran && b->tail_ran);
    reset("a death inside a death: the inner one's line names it, and the outer one's later lines name the outer mob", true, true);
    a = npc_at(0, "Outer(Clone)", 21);
    b = npc_at(1, "Inner(Clone)", 22);
    (void)hazard_of(a, "Hazard(Clone)", false, false);
    (void)hazard_of(b, "Hazard(Clone)", false, false);
    a->inner_death = b;
    packet(a);
    CHECK(logs == 2 && strstr(first_log, "for the dying \"Inner(Clone)\" net=22") && strstr(last_log, "for the dying \"Outer(Clone)\" net=21") && !current);
    reset("a death that raises (the fix not applied) writes no line and still drops its frame as it unwinds", false, true);
    a = npc_at(0, "Raider(Clone)", 507);
    (void)hazard_of(a, "Hazard(Clone)", false, false);
    packet(a);
    CHECK(unity_caught == 1 && !current && !a->tail_ran && !logs && !missing);
    reset("with the log off the hooks are the base game's calls: no frame, no line, no name read", true, false);
    a = conductive_beams_death();
    packet(a);
    CHECK(!logs && !name_reads && !missing && a->tail_ran && death_actions_runs == 1);
}
static void cap(void) {
    char last_count[16];
    int reads;
    reset("the lines stop at the limit, the last saying so; later skips are counted and still go on", true, true);
    snprintf(last_count, sizeof(last_count), "#%u ", WL3_HZX_LOG_LIMIT);
    for (int i = 0; i < MOBS; ++i) {
        fobj *n = npc_at(i, "Raider(Clone)", 600u + (uint32_t)i);
        (void)hazard_of(n, "Hazard(Clone)", false, false);
        reads = name_reads;
        packet(n);
        CHECK(n->tail_ran && n->children[0]->hazard_expired == 1);
        if (i + 1 == (int)WL3_HZX_LOG_LIMIT) CHECK(strstr(last_log, last_count) && strstr(last_log, "; later lines of hazard_expire_log are dropped"));
        if (i + 2 == (int)WL3_HZX_LOG_LIMIT) CHECK(!strstr(last_log, "later lines"));
        if (i >= (int)WL3_HZX_LOG_LIMIT) CHECK(name_reads == reads);
    }
    CHECK(logs == (int)WL3_HZX_LOG_LIMIT && missing == (unsigned)MOBS && wl3_hzx_missing_count() == (unsigned)MOBS && !unity_caught);
}
static void post_checks(void) {
    char limit_text[32];
    snprintf(limit_text, sizeof(limit_text), "at most %u lines", WL3_HZX_LOG_LIMIT);
    scenario = "post_init: get_name binds and the ready line names the limit; unbound, the feature still starts and says names read ?";
    name_unbound = false;
    logs = 0;
    CHECK(log_post() == 1 && logs == 1 && strstr(last_log, "hazard_expire_log ready:") && strstr(last_log, limit_text) &&
          name_m == (const MethodInfo *)&fake_name_method);
    name_unbound = true;
    logs = 0;
    CHECK(log_post() == 1 && logs == 2 && strstr(first_log, "get_name didn't bind") && !name_m);
    name_unbound = false;
    reset("an unbound get_name gives ? names and the line still goes", true, true);
    name_unbound = true;
    CHECK(log_post() == 1);
    logs = 0;
    packet(conductive_beams_death());
    CHECK(logs == 1 && strstr(last_log, "Hazard \"?\" net=? has") && strstr(last_log, "for the dying \"?\" net=507") && !name_reads);

    scenario = "descriptor: the fix is one value patch with no hooks, lookups or dependency; the log observes after it and ui_api";
    CHECK(hazard_expire_fix.flags == 0 && hazard_expire_fix.patch_count == 1 && !hazard_expire_fix.hook_count && !hazard_expire_fix.offset_count &&
          !hazard_expire_fix.post_init && !hazard_expire_fix.dependency_count);
    CHECK(fix_patches[0].kind == WL3_VALUE && fix_patches[0].offset == 18 && fix_patches[0].length == 4 && fix_patches[0].value == 0xA &&
          !fix_patches[0].site.mask && fix_patches[0].site.rva == EXPIRE_COLLIDER_RVA && fix_patches[0].site.length == WINDOW_BYTES);
    CHECK(hazard_expire_log.flags == 0 && hazard_expire_log.hook_count == 2 && !hazard_expire_log.patch_count && hazard_expire_log.offset_count == 4 &&
          hazard_expire_log.post_init == log_post && hazard_expire_log.dependency_count == 2 &&
          !strcmp(hazard_expire_log.dependencies[0], "hazard_expire_fix") && !strcmp(hazard_expire_log.dependencies[1], "ui_api"));
    CHECK(log_hooks[0].site.rva == EXPIRE_RVA && log_hooks[0].stolen == 6 && log_hooks[0].detour == (void *)expire_detour &&
          log_hooks[0].original_storage == (void *)&expire_original);
    CHECK(log_hooks[1].site.rva == DEATH_ACTIONS_RVA && log_hooks[1].stolen == 5 && log_hooks[1].detour == (void *)death_actions_detour &&
          log_hooks[1].original_storage == (void *)&death_actions_original);
}

typedef struct {
    unsigned char *data;
    long long size;
} image;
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
static int expire_calls(const image *im, uint32_t *rets, int cap, int *jumps) {
    uint32_t pe = *(uint32_t *)(im->data + 0x3c), count = *(uint16_t *)(im->data + pe + 6), optional = *(uint16_t *)(im->data + pe + 20);
    int n = 0;
    *jumps = 0;
    for (uint32_t i = 0; i < count; i++) {
        unsigned char *s = im->data + pe + 24 + optional + 40 * i;
        uint32_t va = *(uint32_t *)(s + 12), rsize = *(uint32_t *)(s + 16), raw = *(uint32_t *)(s + 20), flags = *(uint32_t *)(s + 36);
        if (!(flags & IMAGE_SCN_MEM_EXECUTE)) continue;
        for (uint32_t at = 0; at + 5 <= rsize; ++at) {
            unsigned char op = im->data[raw + at];
            if (op != 0xe8 && op != 0xe9) continue;
            if (rel32_target(im->data + raw, va, at + 1, at + 5) != EXPIRE_RVA) continue;
            if (op == 0xe9)
                ++*jumps;
            else if (n < cap)
                rets[n++] = va + at + 5;
        }
    }
    return n;
}
/* Each caller's method from dump.cs, ending where the next method in re/allmethods.tsv starts. */
static const struct {
    const char *name;
    uint32_t start, end;
} caller_methods[] = {
    {"Mob.DeathActions", 0x819570u, 0x819810u},
    {"Game.<OnClientSetupScene>d__123.MoveNext", 0x9F8200u, 0x9F9640u},
    {"HazardFx.ForceExpire", 0xFD3A80u, 0xFD3B10u},
    {"Hazard.Tick_Server", 0xFD84B0u, 0xFD87D0u},
    {"Drama_e1001_OnLoad.HandleInteractableToggled", 0x1182940u, 0x1183480u},
};
static bool inside_named_method(uint32_t ret) {
    const char *name = wl3_hzx_caller_name(ret);
    for (size_t i = 0; name && i < WL3_COUNT(caller_methods); ++i)
        if (!strcmp(caller_methods[i].name, name)) return ret > caller_methods[i].start && ret <= caller_methods[i].end;
    return false;
}
static void sites(const char *path) {
    FILE *f = NULL;
    image im = {NULL, 0};
    unsigned char bytes[64], patched[WINDOW_BYTES];
    bool executable = false;
    const wl3_site *all[] = {&fix_patches[0].site, &log_hooks[0].site, &log_hooks[1].site};
    /* inc ebx; cmp ebx,esi; jl the loop's head; then the epilogue's restores, add rsp,20h; pop rdi; ret */
    static const unsigned char after_death_call[] = {0xff, 0xc3, 0x3b, 0xde, 0x7c, 0xe1, 0x48, 0x8b, 0x6c, 0x24, 0x38, 0x48, 0x8b, 0x5c,
                                                     0x24, 0x30, 0x48, 0x8b, 0x74, 0x24, 0x40, 0x48, 0x83, 0xc4, 0x20, 0x5f, 0xc3};
    uint32_t rets[8];
    int jumps, calls;
    scenario = "sites: the window's branches, as declared";
    CHECK(sizeof(expire_collider_bytes) == WINDOW_BYTES && expire_collider_bytes[7] == 0x75 && expire_collider_bytes[16] == 0x0f &&
          expire_collider_bytes[17] == 0x84 && expire_collider_bytes[27] == 0xe8);
    CHECK(rel8_target(expire_collider_bytes, EXPIRE_COLLIDER_RVA, 8, 9) == TRAIL_PATH_RVA);
    CHECK(rel32_target(expire_collider_bytes, EXPIRE_COLLIDER_RVA, 18, 22) == RAISER_SITE_RVA);
    CHECK(rel32_target(expire_collider_bytes, EXPIRE_COLLIDER_RVA, 28, 32) == SET_ENABLED_RVA && EXPIRE_COLLIDER_RVA + 32u == TRAIL_PATH_RVA);
    scenario = "sites: the patch sends the null branch where the trail branch goes, the instruction after the collider call, and changes nothing else";
    memcpy(patched, expire_collider_bytes, WINDOW_BYTES);
    apply_patch(&fix_patches[0], patched);
    CHECK(rel32_target(patched, EXPIRE_COLLIDER_RVA, 18, 22) == rel8_target(patched, EXPIRE_COLLIDER_RVA, 8, 9));
    CHECK(!memcmp(patched, expire_collider_bytes, 18) && !memcmp(patched + 22, expire_collider_bytes + 22, WINDOW_BYTES - 22));
    CHECK(fix_patches[0].site.fixup_count == 3 && expire_collider_fixups[1].offset == EXPIRE_NULL_JE_OPERAND && expire_collider_fixups[1].end == 22 &&
          expire_collider_fixups[1].kind == WL3_REL32);
    scenario = "sites: each named return site lies inside its named method";
    {
        static const uint32_t table[] = {0x8197CDu, 0x9F8F24u, 0xFD3AF1u, 0xFD85D6u, 0x118337Du};
        for (size_t i = 0; i < WL3_COUNT(table); ++i) CHECK(inside_named_method(table[i]));
    }
    if (!path) {
        printf("SKIP hazard_expire_fix sites against the image: no GameAssembly.dll given\n");
        return;
    }
    if (fopen_s(&f, path, "rb") || !f) {
        printf("FAIL hazard_expire_fix: cannot open %s\n", path);
        ++failures;
        return;
    }
    CHECK(!_fseeki64(f, 0, SEEK_END) && (im.size = _ftelli64(f)) > 0 && !_fseeki64(f, 0, SEEK_SET));
    im.data = im.size > 0 ? malloc((size_t)im.size) : NULL;
    CHECK(im.data && fread(im.data, 1, (size_t)im.size, f) == (size_t)im.size);
    fclose(f);
    if (!im.data) return;
    scenario = "sites: each window matches the image byte for byte and occurs once in it (a strict install scans the whole image)";
    for (size_t i = 0; i < WL3_COUNT(all); ++i) {
        CHECK(!all[i]->mask && all[i]->length <= sizeof(bytes) && image_at(&im, all[i]->rva, bytes, all[i]->length, &executable) && executable &&
              !memcmp(bytes, all[i]->expected, all[i]->length));
        CHECK(occurrences(&im, all[i]->expected, all[i]->length) == 1);
    }
    scenario = "sites: the je's old target is the NullReferenceException raiser, as at DeathActions' own null checks";
    CHECK(image_at(&im, RAISER_SITE_RVA, bytes, 6, NULL) && bytes[0] == 0xe8 && rel32_target(bytes, RAISER_SITE_RVA, 1, 5) == RAISER_RVA && bytes[5] == 0xcc);
    CHECK(image_at(&im, 0x8197E8u, bytes, 5, NULL) && bytes[0] == 0xe8 && rel32_target(bytes, 0x8197E8u, 1, 5) == RAISER_RVA);
    scenario = "sites: the image's calls of Hazard.Expire are the caller table's, each inside its named method, and none jumps there";
    calls = expire_calls(&im, rets, (int)WL3_COUNT(rets), &jumps);
    CHECK(calls == 5 && !jumps);
    for (int i = 0; i < calls; ++i) CHECK(wl3_hzx_caller_name(rets[i]) && inside_named_method(rets[i]));
    scenario = "sites: DeathActions' hazard loop is its last step (after the call, the loop's test, then the epilogue's ret)";
    CHECK(image_at(&im, WL3_HZX_RET_DEATH_ACTIONS, bytes, sizeof(after_death_call), NULL) && !memcmp(bytes, after_death_call, sizeof(after_death_call)));
    CHECK(rel8_target(after_death_call, WL3_HZX_RET_DEATH_ACTIONS, 5, 6) == 0x8197B4u);
    free(im.data);
}

int main(int argc, char **argv) {
    setvbuf(stdout, NULL, _IONBF, 0);
    rules();
    base_game();
    for (int k = 0; k < 4; ++k) fixed_death((k & 1) != 0, (k & 2) != 0);
    raised_after_decision();
    callers();
    frames();
    cap();
    post_checks();
    sites(argc > 1 ? argv[1] : NULL);
    if (failures) return 1;
    printf("PASS hazard_expire_fix (%d checks): with the patch window as installed, a guest's NPC death whose hazard has no collider "
           "expires every hazard, runs Npc.Die_Client's later steps and the rest of the packet, where the base game's window raises at "
           "that hazard and loses them; on the host the same death sends RpcExpire, whose handler raises for the hazard without FX; the "
           "patch sends the null branch where the trail branch goes and changes only its displacement; the log writes one line per "
           "such expiry once Expire has returned (none when it raised), naming the hazard, the caller by return site and, from "
           "DeathActions, the dying mob (an inner death's frame doesn't outlive it), none for a trail hazard or one with a collider, "
           "capped with every skip counted; the sites match the image once each, the old target is the raiser, the image's five calls "
           "of Expire are the table's, each inside its named method, and the hazard loop is DeathActions' last step\n",
           checks);
    return 0;
}
