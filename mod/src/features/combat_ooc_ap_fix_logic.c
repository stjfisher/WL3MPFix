#include "combat_ooc_ap_fix_logic.h"
#include <stdio.h>

static const struct {
    uint32_t rva;
    const char *name;
} callers[] = {
    {WL3_OOC_RET_START, "Npc.TakeDamage_Server, the hit NPC's group turning hostile (CombatManager.StartCombat_Server next)"},
    {WL3_OOC_RET_JOIN, "Npc.TakeDamage_Server, the hit NPC's own fight (CombatZone.AddMobToExistingCombat_Server next)"},
};
const char *wl3_ooc_caller_name(uint32_t return_rva) {
    for (size_t i = 0; i < sizeof(callers) / sizeof(callers[0]); ++i)
        if (callers[i].rva == return_rva) return callers[i].name;
    return NULL;
}

static size_t ended(size_t cap, int n) {
    if (n < 0) return 0;
    return (size_t)n < cap ? (size_t)n : cap - 1;
}
static void caller_text(char *out, size_t cap, uint32_t rva) {
    const char *name = wl3_ooc_caller_name(rva);
    if (name)
        snprintf(out, cap, "%s, return RVA 0x%X", name, rva);
    else if (rva)
        snprintf(out, cap, "the caller at return RVA 0x%X", rva);
    else
        snprintf(out, cap, "a caller outside GameAssembly");
}

size_t wl3_ooc_format(char *out, size_t cap, const wl3_ooc_line *l) {
    char caller[192];
    int n;
    if (!out || !cap) return 0;
    out[0] = 0;
    caller_text(caller, sizeof(caller), l->caller_rva);
    n = snprintf(out, cap,
                 "#%u \"%s\" net=%u faction %d is already in a fight and hit net=%u, an NPC outside it: its out-of-combat AP store of %d "
                 "is skipped (the field stays %d); from %s%s",
                 l->count, l->name && *l->name ? l->name : "?", l->net, l->faction, l->npc_net, l->would_store, l->kept, caller,
                 l->last ? "; later lines of combat_ooc_ap_fix are dropped" : "");
    if (n < 0) out[0] = 0;
    return ended(cap, n);
}
