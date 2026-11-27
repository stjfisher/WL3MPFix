#include "hazard_expire_fix_logic.h"
#include <stdio.h>

wl3_hzx_step wl3_hzx_collider_step(bool is_trail, bool has_collider) {
    if (is_trail) return WL3_HZX_TRAIL_HAS_NONE;
    return has_collider ? WL3_HZX_DISABLES_COLLIDER : WL3_HZX_SKIPS_MISSING;
}

/* The return addresses of the direct calls of Hazard.Expire (re/xrefs.py "Hazard$$Expire"). Hazard.ExpireAtEndOfFrame
 * jumps into Tick_Server's body, so its expiries return to Tick_Server's site. */
static const struct {
    uint32_t rva;
    const char *name;
} callers[] = {
    {WL3_HZX_RET_DEATH_ACTIONS, "Mob.DeathActions"},
    {0x9F8F24u, "Game.<OnClientSetupScene>d__123.MoveNext"},
    {0xFD3AF1u, "HazardFx.ForceExpire"},
    {0xFD85D6u, "Hazard.Tick_Server"},
    {0x118337Du, "Drama_e1001_OnLoad.HandleInteractableToggled"},
};
const char *wl3_hzx_caller_name(uint32_t return_rva) {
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
static void net_text(char *out, size_t cap, const wl3_hzx_who *w) {
    if (w->net_known)
        snprintf(out, cap, "%u", w->net);
    else
        snprintf(out, cap, "?");
}
static void caller_text(char *out, size_t cap, const wl3_hzx_line *l) {
    const char *name = wl3_hzx_caller_name(l->caller_rva);
    char net[16];
    if (l->caller_rva == WL3_HZX_RET_DEATH_ACTIONS && l->dying) {
        net_text(net, sizeof(net), l->dying);
        snprintf(out, cap, "%s for the dying \"%s\" net=%s", name, or_unknown(l->dying->name), net);
    } else if (l->caller_rva == WL3_HZX_RET_DEATH_ACTIONS)
        snprintf(out, cap, "%s (its dying mob wasn't recorded)", name);
    else if (name)
        snprintf(out, cap, "%s", name);
    else if (l->caller_rva)
        snprintf(out, cap, "the caller at return RVA 0x%X", l->caller_rva);
    else
        snprintf(out, cap, "a caller outside GameAssembly");
}

size_t wl3_hzx_format(char *out, size_t cap, const wl3_hzx_line *l) {
    char caller[160], net[16];
    if (!out || !cap) return 0;
    caller_text(caller, sizeof(caller), l);
    net_text(net, sizeof(net), &l->hazard);
    return ended(out, cap,
                 snprintf(out, cap, "#%u Hazard \"%s\" net=%s has no collider to disable; Hazard.Expire skipped that step and returned; from %s%s",
                          l->count, or_unknown(l->hazard.name), net, caller, l->last ? "; later lines of hazard_expire_log are dropped" : ""));
}
