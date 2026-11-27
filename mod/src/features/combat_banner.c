/* combat_banner: the turn banner's coroutines no longer fade a newer turn's banner (base-game bug, every peer and player
 * count, flags 0).
 *
 * The banner, InXile.UI.WL3.CombatTurnStartedElement, presents a turn through two coroutines it starts on
 * Game.instance, which the StopAllCoroutines(this) in its OnCombatTurnStarted doesn't stop (re/out/s9i2_ui.c):
 * FadeOutAndStartNextTurn (<FadeOutAndStartNextTurn>d__36, after another player's or the enemies' turn) fades the old
 * banner out and calls StartNextTurn delayOnFadeOut later; StartNextTurn starts MoveOrFade (<MoveOrFade>d__37), which
 * moves the banner up after delayAfterFadeIn and, on the local player's own turn, fades it out 3 s later
 * (re/out/t78c3_banner.c). Neither step checks that it still belongs to the latest turn start, so an own turn ended
 * within those seconds fades the next turn's banner, and a turn start during another's fade-out presents twice. A
 * banner's latest run is the coroutine whose first step ran last on it: StartCoroutine runs that step at once, so every
 * StartNextTurn marks its MoveOrFade before it returns (re/out/s9i2c_misc.c). A later step of any other run on that
 * banner ends its coroutine instead of animating it; on a banner with no run recorded, the base game's steps run.
 *
 * MoveOrFade's first step, and its step that fades an own turn (the banner rests at the top then), are passed on to
 * combat_waiting_label (wl3_combat_waiting_label_banner).
 *
 * No wire change, not in the protocol fingerprint. A byte or offset mismatch leaves the base game and logs. */
#include "../core/framework.h"
#include "../core/il2cpp.h"
#include <stdbool.h>

#define F(t,p,o) (*(t *)((unsigned char *)(p)+(o)))
#define RUN_STATE 0x10u       /* <>1__state of both coroutines */
#define RUN_BANNER 0x20u      /* <>4__this of both coroutines */
#define BANNERS 8u

void wl3_combat_waiting_label_banner(void *banner, bool at_rest); /* combat_waiting_label.c */

typedef struct { const void *banner[BANNERS]; const void *run[BANNERS]; unsigned next; } banner_runs;

static void run_started(banner_runs *r, const void *banner, const void *run) {
    unsigned slot = BANNERS;
    for (unsigned i = 0; i < BANNERS; ++i)
        if (r->banner[i] == banner) slot = i;
    if (slot == BANNERS) {
        slot = r->next;
        r->next = (r->next + 1) % BANNERS;
    }
    r->banner[slot] = banner;
    r->run[slot] = run;
}
static bool run_stale(const banner_runs *r, const void *banner, const void *run) {
    for (unsigned i = 0; i < BANNERS; ++i)
        if (r->banner[i] == banner) return r->run[i] != run;
    return false;
}

static wl3_feature combat_banner;
static banner_runs runs;
static unsigned skipped;
static bool (*move_original)(void *, const MethodInfo *);
static bool (*fade_original)(void *, const MethodInfo *);

static bool stale_step(void *run, void *banner, const char *what) {
    if (!run_stale(&runs, banner, run)) return false;
    F(int, run, RUN_STATE) = -1;
    if (skipped < 200) {
        ++skipped;
        wl3_debug("combat_banner: the turn banner's %s of an older turn start is skipped; a newer one runs on it", what);
    }
    return true;
}
static bool move_detour(void *run, const MethodInfo *m) {
    void *banner = run ? F(void *, run, RUN_BANNER) : NULL;
    int state = run ? F(int, run, RUN_STATE) : -1;
    if (!banner || !wl3_feature_active(&combat_banner)) return move_original(run, m);
    if (state == 0) run_started(&runs, banner, run);
    else if ((state == 1 || state == 2) && stale_step(run, banner, state == 1 ? "move up" : "fade-out")) return false;
    if (state == 0 || state == 2) wl3_combat_waiting_label_banner(banner, state == 2);
    return move_original(run, m);
}
static bool fade_detour(void *run, const MethodInfo *m) {
    void *banner = run ? F(void *, run, RUN_BANNER) : NULL;
    int state = run ? F(int, run, RUN_STATE) : -1;
    if (!banner || !wl3_feature_active(&combat_banner)) return fade_original(run, m);
    if (state == 0) run_started(&runs, banner, run);
    else if (state == 1 && stale_step(run, banner, "delayed turn start")) return false;
    return fade_original(run, m);
}

/* hookgen.py 0xF62E40 --min 5 --expect 32 (<MoveOrFade>d__37.MoveNext): push rdi; sub rsp,40h; cmp byte [rip+...],0 */
static const unsigned char move_expected[] = {0x40, 0x57, 0x48, 0x83, 0xec, 0x40, 0x80, 0x3d, 0x0d, 0x0a, 0xc8, 0x02, 0x00, 0x48, 0x8b, 0xf9,
                                              0x75, 0x12, 0x8b, 0x0d, 0x50, 0x96, 0x4c, 0x02, 0xe8, 0x93, 0xe2, 0x38, 0xff, 0xc6, 0x05, 0xf6};
/* hookgen.py 0xF62D00 --min 5 --expect 32 (<FadeOutAndStartNextTurn>d__36.MoveNext): mov [rsp+8],rbx; push rdi; ... */
static const unsigned char fade_expected[] = {0x48, 0x89, 0x5c, 0x24, 0x08, 0x57, 0x48, 0x83, 0xec, 0x40, 0x80, 0x3d, 0x47, 0x0b, 0xc8, 0x02,
                                              0x00, 0x48, 0x8b, 0xf9, 0x75, 0x12, 0x8b, 0x0d, 0xa0, 0x44, 0x4c, 0x02, 0xe8, 0xcf, 0xe3, 0x38};
static const wl3_hook hooks[] = {
    {{"combat_banner.move_or_fade", 0xF62E40, move_expected, NULL, sizeof(move_expected), NULL, 0}, 6, (void *)move_detour, &move_original},
    {{"combat_banner.fade_out", 0xF62D00, fade_expected, NULL, sizeof(fade_expected), NULL, 0}, 5, (void *)fade_detour, &fade_original},
};
static const wl3_offset_check offsets[] = {
    {"InXile.UI.WL3", "CombatTurnStartedElement.<MoveOrFade>d__37", "<>1__state", RUN_STATE},
    {"InXile.UI.WL3", "CombatTurnStartedElement.<MoveOrFade>d__37", "<>4__this", RUN_BANNER},
    {"InXile.UI.WL3", "CombatTurnStartedElement.<FadeOutAndStartNextTurn>d__36", "<>1__state", RUN_STATE},
    {"InXile.UI.WL3", "CombatTurnStartedElement.<FadeOutAndStartNextTurn>d__36", "<>4__this", RUN_BANNER},
};
static int post(void) {
    wl3_log("combat_banner ready: a turn banner's older fade or turn start no longer runs over a newer turn start");
    return 1;
}
static wl3_feature combat_banner = {"combat_banner", 0, NULL, 0, hooks, WL3_COUNT(hooks), offsets, WL3_COUNT(offsets), post, NULL, 0, 0, 0};
WL3_REGISTER(combat_banner);
