#include "ambush_end_fix_logic.h"
#include <stdio.h>

wl3_aef_shutdown wl3_aef_shutdown_step(bool active, bool has_mob) { return active && !has_mob ? WL3_AEF_SHUTDOWN_SKIP : WL3_AEF_SHUTDOWN_RUN; }
bool wl3_aef_names_no_fight(bool active, bool has_mob, uint32_t caller_rva) { return active && has_mob && caller_rva == WL3_AEF_RET_NO_FIGHT; }

/* The return addresses after AIAction.DoShutdown's five calls (re/xrefs.py 0x180EB3C10): DoShutdown tail-jumps into
 * Shutdown, so a Shutdown it runs returns there. */
static const struct {
    uint32_t rva;
    const char *name;
} callers[] = {
    {0xEBE1EDu, "AIBehaviour.AiUpdate"},
    {0xEBE6E0u, "AIBehaviour_Base.Clear"},
    {0xEC5870u, "AIBehaviour.Clear"},
    {0xEC5F00u, "AIBehaviour.RemoveActiveAction"},
    {0x1164A1Du, "AIBehaviour_CombatZone.AiUpdate"},
};
const char *wl3_aef_caller_name(uint32_t return_rva) {
    for (size_t i = 0; i < sizeof(callers) / sizeof(callers[0]); ++i)
        if (callers[i].rva == return_rva) return callers[i].name;
    return NULL;
}

static size_t ended(char *out, size_t cap, int n) {
    if (n < 0) {
        out[0] = 0;
        return 0;
    }
    return (size_t)n < cap ? (size_t)n : cap - 1;
}
static const char *or_unknown(const char *s) { return s && *s ? s : "?"; }
static const char *dropped(bool last) { return last ? "; later lines of ambush_end_fix are dropped" : ""; }
static void caller_text(char *out, size_t cap, uint32_t rva) {
    const char *name = wl3_aef_caller_name(rva);
    if (name)
        snprintf(out, cap, "%s", name);
    else
        snprintf(out, cap, "the caller at return RVA 0x%X", rva);
}

size_t wl3_aef_format_no_fight(char *out, size_t cap, const wl3_aef_who *w) {
    if (!out || !cap) return 0;
    return ended(out, cap,
                 snprintf(out, cap, "\"%s\" net=%u: AIAction_Ambush.OnServerUpdate found no fight and shuts the ambush down itself (inCombat=%d "
                          "combatActionState=%d isChainAmbushing=%d; MobExitedAmbushMode%s), leaving it listed with no mob; its AI's next "
                          "update or command shuts it down again, and the guard lets the list drop it%s",
                          or_unknown(w->name), w->net, w->in_combat, (int)w->action_state, w->chain, w->chain ? ", then MobEndedChainAmbush" : "",
                          dropped(w->last)));
}
size_t wl3_aef_format_skipped(char *out, size_t cap, const char *klass, uint32_t caller_rva, unsigned count, bool last) {
    char caller[96];
    if (!out || !cap) return 0;
    caller_text(caller, sizeof(caller), caller_rva);
    if (!wl3_aef_caller_name(caller_rva))
        return ended(out, cap,
                     snprintf(out, cap, "%s.Shutdown from %s on an action with no mob (an earlier Shutdown cleared it, or it never got one) "
                              "returned at once (%u on this peer)%s",
                              or_unknown(klass), caller, count, dropped(last)));
    return ended(out, cap,
                 snprintf(out, cap, "%s.Shutdown from %s on an action with no mob (an earlier Shutdown cleared it, or it never got one) "
                          "returned at once, so %s goes on to drop it from the list (%u on this peer)%s",
                          or_unknown(klass), caller, caller, count, dropped(last)));
}
