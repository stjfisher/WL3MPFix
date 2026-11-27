/* combat_banner: the real coroutine detours on fake banners and coroutine objects, with the base game's MoveNext steps
 * replaced by recording stand-ins. Never runs game code. */
#include "../src/features/combat_banner.c"
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const char *scenario;
static int checks;
static void (*volatile stop)(int) = exit;
#define CHECK(expr) do { ++checks; if (!(expr)) { printf("FAIL combat_banner %s: %s (line %d)\n", scenario, #expr, __LINE__); stop(1); } } while (0)

#define METHOD ((const MethodInfo *)(uintptr_t)0x71)
static int active = 1, debugs;
int wl3_feature_active(const wl3_feature *f) { CHECK(f == &combat_banner); return active; }
void wl3_log(const char *fmt, ...) { (void)fmt; }
void wl3_debug(const char *fmt, ...) { (void)fmt; ++debugs; }
static int notices, rest_notices;
static void *noticed;
void wl3_combat_waiting_label_banner(void *banner, bool at_rest) {
    ++notices;
    rest_notices += at_rest;
    noticed = banner;
}

/* ---- the base game's coroutine steps ---- */
#define RUNS 12
static unsigned char banners[10][0x80], run[RUNS][0x40];
static bool own[RUNS];
static int moves[RUNS], fades[RUNS];
static void *next_run; /* the MoveOrFade a FadeOutAndStartNextTurn's StartNextTurn starts */
static int run_index(void *r) {
    for (int i = 0; i < RUNS; ++i)
        if (r == run[i]) return i;
    return -1;
}
/* MoveOrFade: state 0 waits, 1 moves up (another's turn: done; own turn: waits 3 s), 2 fades. */
static bool fake_move(void *r, const MethodInfo *m) {
    int s = F(int, r, RUN_STATE), i = run_index(r);
    (void)m;
    ++moves[i];
    F(int, r, RUN_STATE) = s == 0 ? 1 : s == 1 && own[i] ? 2 : -1;
    return s == 0 || (s == 1 && own[i]);
}
/* StartNextTurn: starts MoveOrFade, whose first step runs at once (StartCoroutine). */
static void turn_start(void *b, void *r) {
    F(void *, r, RUN_BANNER) = b;
    F(int, r, RUN_STATE) = 0;
    move_detour(r, METHOD);
}
/* FadeOutAndStartNextTurn: state 0 fades the old banner out and waits, 1 starts the next turn. */
static bool fake_fade(void *r, const MethodInfo *m) {
    int s = F(int, r, RUN_STATE);
    (void)m;
    ++fades[run_index(r)];
    F(int, r, RUN_STATE) = s == 0 ? 1 : -1;
    if (s == 1) turn_start(F(void *, r, RUN_BANNER), next_run);
    return s == 0;
}
static void fade_start(void *b, void *r) {
    F(void *, r, RUN_BANNER) = b;
    F(int, r, RUN_STATE) = 0;
    fade_detour(r, METHOD);
}

static void reset(const char *name) {
    scenario = name;
    memset(&runs, 0, sizeof(runs));
    memset(run, 0, sizeof(run));
    memset(own, 0, sizeof(own));
    memset(moves, 0, sizeof(moves));
    memset(fades, 0, sizeof(fades));
    debugs = notices = rest_notices = 0;
    noticed = next_run = NULL;
    skipped = 0;
    active = 1;
    move_original = fake_move;
    fade_original = fake_fade;
}

static void older_fade(void) {
    reset("an own turn ended quickly: its fade-out doesn't fade the next turn's banner");
    own[0] = true;
    turn_start(banners[0], run[0]);
    CHECK(move_detour(run[0], METHOD) && F(int, run[0], RUN_STATE) == 2); /* moved up, 3 s to the fade */
    turn_start(banners[0], run[1]);                                       /* the next turn, another player's */
    CHECK(!move_detour(run[0], METHOD) && moves[0] == 2 && F(int, run[0], RUN_STATE) == -1 && debugs == 1);
    CHECK(!move_detour(run[1], METHOD) && moves[1] == 2 && F(int, run[1], RUN_STATE) == -1); /* moved up, stays up */
    reset("the other order: the newest turn start's own fade-out still runs");
    own[0] = own[1] = true;
    turn_start(banners[0], run[0]);
    turn_start(banners[0], run[1]);
    CHECK(!move_detour(run[0], METHOD) && moves[0] == 1); /* the older one's move up is skipped too */
    CHECK(move_detour(run[1], METHOD) && !move_detour(run[1], METHOD) && moves[1] == 3 && debugs == 1);
    reset("with no newer turn start the base game's fade-out runs");
    own[0] = true;
    turn_start(banners[0], run[0]);
    move_detour(run[0], METHOD);
    CHECK(!move_detour(run[0], METHOD) && moves[0] == 3 && debugs == 0);
}
static void fade_out_twice(void) {
    reset("a second turn start during a fade-out presents once");
    next_run = run[4];
    fade_start(banners[0], run[2]);
    fade_start(banners[0], run[3]);
    CHECK(!fade_detour(run[2], METHOD) && fades[2] == 1 && moves[4] == 0);
    CHECK(!fade_detour(run[3], METHOD) && fades[3] == 2 && moves[4] == 1 && F(void *, run[4], RUN_BANNER) == banners[0]);
    CHECK(!move_detour(run[4], METHOD) && moves[4] == 2); /* the turn it started runs: its move up */
    reset("a fade-out after an own turn makes its pending fade-out stale");
    own[0] = true;
    turn_start(banners[0], run[0]);
    move_detour(run[0], METHOD);
    fade_start(banners[0], run[2]);
    CHECK(!move_detour(run[0], METHOD) && moves[0] == 2);
    reset("a turn start during a fade-out's delay makes the delayed one stale");
    fade_start(banners[0], run[2]);
    turn_start(banners[0], run[0]);
    CHECK(!fade_detour(run[2], METHOD) && fades[2] == 1 && debugs == 1);
}
static void per_banner(void) {
    reset("each banner has its own latest run");
    own[0] = true;
    turn_start(banners[0], run[0]);
    move_detour(run[0], METHOD);
    turn_start(banners[1], run[1]);
    CHECK(!move_detour(run[0], METHOD) && moves[0] == 3);
    reset("a run on another banner leaves this banner's latest run as it was");
    own[0] = true;
    turn_start(banners[0], run[0]);
    move_detour(run[0], METHOD);
    turn_start(banners[0], run[1]);
    turn_start(banners[1], run[2]);
    CHECK(!move_detour(run[0], METHOD) && moves[0] == 2 && debugs == 1);
    reset("a coroutine on a banner with no run seen keeps the base game's steps");
    own[0] = true;
    F(void *, run[0], RUN_BANNER) = banners[0];
    F(int, run[0], RUN_STATE) = 2;
    CHECK(!move_detour(run[0], METHOD) && moves[0] == 1 && debugs == 0);
    reset("a banner past the table's size keeps the base game's steps, the others keep theirs");
    own[0] = own[9] = true;
    turn_start(banners[0], run[0]);
    move_detour(run[0], METHOD);
    for (int i = 1; i <= BANNERS; ++i) turn_start(banners[i], run[i]); /* eight more banners: banners[0] is dropped */
    turn_start(banners[BANNERS], run[9]);
    move_detour(run[9], METHOD);
    turn_start(banners[BANNERS], run[10]);
    CHECK(!move_detour(run[0], METHOD) && moves[0] == 3);              /* no run of its banner recorded: base fade */
    CHECK(!move_detour(run[9], METHOD) && moves[9] == 2 && debugs == 1); /* banners[8]'s older fade still skipped */
    reset("inactive, the base game's steps");
    own[0] = true;
    turn_start(banners[0], run[0]);
    move_detour(run[0], METHOD);
    turn_start(banners[0], run[1]);
    active = 0;
    CHECK(!move_detour(run[0], METHOD) && moves[0] == 3);
}
static void label_notices(void) {
    reset("the waiting label hears of a MoveOrFade's first step and of an own turn's fade (the banner at rest)");
    own[0] = true;
    turn_start(banners[0], run[0]);
    CHECK(notices == 1 && rest_notices == 0 && noticed == banners[0]);
    move_detour(run[0], METHOD);
    CHECK(notices == 1);
    move_detour(run[0], METHOD);
    CHECK(notices == 2 && rest_notices == 1);
    reset("no notice from a skipped step");
    own[0] = true;
    turn_start(banners[0], run[0]);
    move_detour(run[0], METHOD);
    turn_start(banners[0], run[1]);
    move_detour(run[0], METHOD);
    CHECK(notices == 2 && rest_notices == 0);
}
static void sites(void) {
    scenario = "sites";
    CHECK(combat_banner.flags == 0 && WL3_COUNT(hooks) == 2 && combat_banner.dependency_count == 0);
    CHECK(hooks[0].site.rva == 0xF62E40 && hooks[0].stolen == 6 && hooks[0].detour == (void *)move_detour);
    CHECK(hooks[1].site.rva == 0xF62D00 && hooks[1].stolen == 5 && hooks[1].detour == (void *)fade_detour);
}

int main(void) {
    older_fade();
    fade_out_twice();
    per_banner();
    label_notices();
    sites();
    printf("PASS combat_banner (%d checks): a turn banner's MoveOrFade or FadeOutAndStartNextTurn step whose run isn't the latest "
           "started on its banner is skipped and ends its coroutine (both orders, a fade-out's delay, per banner, base steps on a "
           "banner with no run seen or past the table, inactive); the waiting label hears of each first step and each own-turn fade\n",
           checks);
    return 0;
}
