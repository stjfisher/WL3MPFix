#include "ap_trace_logic.h"
#include <stdio.h>
#include <string.h>

wl3_apt_attack *wl3_apt_find(wl3_apt_book *b, uintptr_t action) {
    if (!b || !action) return NULL;
    for (size_t i = 0; i < WL3_APT_ATTACKS; ++i)
        if (b->a[i].action == action) return &b->a[i];
    return NULL;
}
wl3_apt_attack *wl3_apt_track(wl3_apt_book *b, uintptr_t action, uint32_t net, uint32_t rpc_count) {
    wl3_apt_attack *e = wl3_apt_find(b, action);
    if (e || !b || !action) return e;
    for (size_t i = 0; i < WL3_APT_ATTACKS && !e; ++i)
        if (!b->a[i].action) e = &b->a[i];
    if (!e) {
        e = &b->a[0];
        for (size_t i = 1; i < WL3_APT_ATTACKS; ++i)
            if ((int32_t)(b->a[i].made - e->made) < 0) e = &b->a[i];
    }
    memset(e, 0, sizeof(*e));
    e->action = action;
    e->net = net;
    e->rpc_count = rpc_count;
    e->made = ++b->made;
    return e;
}
bool wl3_apt_forget(wl3_apt_book *b, uintptr_t action, wl3_apt_attack *was) {
    wl3_apt_attack *e = wl3_apt_find(b, action);
    if (was) memset(was, 0, sizeof(*was));
    if (!e) return false;
    if (was) *was = *e;
    memset(e, 0, sizeof(*e));
    return true;
}

wl3_apt_outcome wl3_apt_completion(bool skip_invalid, bool lucky, bool charged) {
    if (skip_invalid) return WL3_APT_SKIPPED;
    if (charged) return WL3_APT_CHARGED;
    return lucky ? WL3_APT_LUCKY : WL3_APT_UNCHARGED;
}
const char *wl3_apt_outcome_name(wl3_apt_outcome o) {
    switch (o) {
    case WL3_APT_CHARGED: return "charged";
    case WL3_APT_LUCKY: return "a lucky action, no charge";
    case WL3_APT_SKIPPED: return "skipped as invalid, no charge and the free attack kept";
    case WL3_APT_UNCHARGED: return "no charge seen";
    }
    return "?";
}
wl3_apt_command wl3_apt_command_verdict(bool queued, bool attacking_before) {
    if (queued) return WL3_APT_QUEUED;
    return attacking_before ? WL3_APT_ALREADY_ATTACKING : WL3_APT_NOT_QUEUED;
}
const char *wl3_apt_command_name(wl3_apt_command c) {
    switch (c) {
    case WL3_APT_QUEUED: return "queued an attack";
    case WL3_APT_ALREADY_ATTACKING: return "dropped as already attacking";
    case WL3_APT_NOT_QUEUED: return "queued no attack";
    }
    return "?";
}

/* Entry RVAs and names as re/allmethods.tsv lists them. */
const wl3_apt_frame wl3_apt_frames[] = {
    {0x81CC10, "Mob.EndCombatTurn_Client"},
    {0x81CCE0, "Mob.EndCombatTurn_Server"},
    {0x81D190, "Mob.EndCombat_Client"},
    {0x81D260, "Mob.EndCombat_Server"},
    {0x82E7D0, "Mob.RpcEndCombat"},
    {0x82F1C0, "Mob.RpcSetState"},
    {0x82F420, "Mob.RpcStartCombatTurn"},
    {0x940AB0, "NetworkAI.RpcCommandAbilityAreaAttackWithThrow"},
    {0x940CF0, "NetworkAI.RpcCommandAbilityAreaAttack"},
    {0x940F60, "NetworkAI.RpcCommandAbilityAreaSpawn"},
    {0x9411B0, "NetworkAI.RpcCommandAbilityAttackFromInventory"},
    {0x9413F0, "NetworkAI.RpcCommandAbilityAttack"},
    {0x941620, "NetworkAI.RpcCommandAbilityMoveAndMeleeAttack"},
    {0x941830, "NetworkAI.RpcCommandAmbush"},
    {0x941870, "NetworkAI.RpcCommandAreaAttack"},
    {0x941980, "NetworkAI.RpcCommandAttack"},
    {0x941A80, "NetworkAI.RpcCommandCower"},
    {0x941AC0, "NetworkAI.RpcCommandCrouch"},
    {0x941B00, "NetworkAI.RpcCommandExitFullTurnAmbush"},
    {0x941B40, "NetworkAI.RpcCommandFreeAvoidancePath"},
    {0x941BD0, "NetworkAI.RpcCommandFullTurnAmbush"},
    {0x941C10, "NetworkAI.RpcCommandInteract"},
    {0x941E40, "NetworkAI.RpcCommandLookAtPosition"},
    {0x941F10, "NetworkAI.RpcCommandMoveAndMeleeAttack"},
    {0x942030, "NetworkAI.RpcCommandPathCarWithPushes"},
    {0x9421B0, "NetworkAI.RpcCommandPathCar"},
    {0x942320, "NetworkAI.RpcCommandPath"},
    {0x9423C0, "NetworkAI.RpcCommandPlayCustomIdleAnimation"},
    {0x942430, "NetworkAI.RpcCommandPushToPosition"},
    {0x942490, "NetworkAI.RpcCommandReload"},
    {0x9424D0, "NetworkAI.RpcCommandSwapWeapons"},
    {0x942510, "NetworkAI.RpcCommandUncrouch"},
    {0x942550, "NetworkAI.RpcCommandWaitForAmbush"},
    {0x9425F0, "NetworkAI.RpcCommandWaitForCameraFrame"},
    {0x942680, "NetworkAI.RpcCommandWaitForCamera"},
    {0x9426E0, "NetworkAI.RpcCommandWaitForConversation"},
    {0x942730, "NetworkAI.RpcCommandWaitForScriptedConversation"},
    {0x9427A0, "NetworkAI.RpcCommandWait"},
    {0xC4F050, "LocalPlayerPartyInput.RpcClearAI"},
    {0xC4F420, "LocalPlayerPartyInput.RpcMove"},
    {0xC500A0, "LocalPlayerPartyInput.RpcStop"},
    {0xEBE100, "AIBehaviour.AiUpdate"},
    {0xEBE5C0, "AIBehaviour_Base.Clear"},
    {0xEBE720, "AIBehaviour_Base.CommandAbilityAreaAttack"},
    {0xEBF050, "AIBehaviour_Base.CommandAbilityAttack"},
    {0xEBF800, "AIBehaviour_Base.CommandAbilityMoveAndMeleeAttack"},
    {0xEBFC20, "AIBehaviour_Base.CommandAmbush"},
    {0xEBFCC0, "AIBehaviour_Base.CommandAreaAttack"},
    {0xEBFD90, "AIBehaviour_Base.CommandAttack"},
    {0xEBFE50, "AIBehaviour_Base.CommandCower"},
    {0xEBFED0, "AIBehaviour_Base.CommandCrouch"},
    {0xEBFF80, "AIBehaviour_Base.CommandExitFullTurnAmbush"},
    {0xEBFFF0, "AIBehaviour_Base.CommandFullTurnAmbush"},
    {0xEC0090, "AIBehaviour_Base.CommandInteract"},
    {0xEC0130, "AIBehaviour_Base.CommandInteract"},
    {0xEC0C50, "AIBehaviour_Base.CommandLookAtPosition"},
    {0xEC1040, "AIBehaviour_Base.CommandMoveAndMeleeAttack"},
    {0xEC10E0, "AIBehaviour_Base.CommandMove"},
    {0xEC1640, "AIBehaviour_Base.CommandPathCarWithPushes"},
    {0xEC19F0, "AIBehaviour_Base.CommandPathCar"},
    {0xEC1D50, "AIBehaviour_Base.CommandPath"},
    {0xEC2410, "AIBehaviour_Base.CommandPath"},
    {0xEC2690, "AIBehaviour_Base.CommandPlayCustomIdleAnimation"},
    {0xEC2750, "AIBehaviour_Base.CommandPushToPosition"},
    {0xEC2810, "AIBehaviour_Base.CommandReload"},
    {0xEC28A0, "AIBehaviour_Base.CommandStopMoveIfMovingFreeform"},
    {0xEC29A0, "AIBehaviour_Base.CommandStopMove"},
    {0xEC2A30, "AIBehaviour_Base.CommandSwapWeapons"},
    {0xEC2B40, "AIBehaviour_Base.CommandUncrouch"},
    {0xEC2BD0, "AIBehaviour_Base.CommandWaitForAmbush"},
    {0xEC2C70, "AIBehaviour_Base.CommandWaitForCameraFrame"},
    {0xEC2D80, "AIBehaviour_Base.CommandWaitForCamera"},
    {0xEC2EB0, "AIBehaviour_Base.CommandWaitForChainAmbush"},
    {0xEC2FA0, "AIBehaviour_Base.CommandWaitForConversation"},
    {0xEC33E0, "AIBehaviour_Base.CommandWaitForScriptedConversation"},
    {0xEC37C0, "AIBehaviour_Base.CommandWait"},
    {0xEC5760, "AIBehaviour.Clear"},
    {0xEC5E80, "AIBehaviour.RemoveActiveAction"},
    {0x1164930, "AIBehaviour_CombatZone.AiUpdate"},
    {0x1173F80, "AIBehaviour_PcCombat.AiUpdate"},
};
const size_t wl3_apt_frame_count = sizeof(wl3_apt_frames) / sizeof(wl3_apt_frames[0]);
const char *wl3_apt_frame_name(uint32_t entry_rva) {
    size_t lo = 0, hi = wl3_apt_frame_count;
    while (lo < hi) {
        size_t mid = lo + (hi - lo) / 2;
        if (wl3_apt_frames[mid].rva == entry_rva) return wl3_apt_frames[mid].name;
        if (wl3_apt_frames[mid].rva < entry_rva) lo = mid + 1;
        else hi = mid;
    }
    return NULL;
}
size_t wl3_apt_frames_text(char *out, size_t size, const uint32_t *entry_rvas, size_t n) {
    size_t used = 0;
    if (!out || !size) return 0;
    out[0] = 0;
    for (size_t i = 0; i < n && entry_rvas; ++i) {
        const char *name = wl3_apt_frame_name(entry_rvas[i]);
        int w;
        if (name) w = snprintf(out + used, size - used, "%s%s", i ? " < " : "", name);
        else if (entry_rvas[i]) w = snprintf(out + used, size - used, "%s0x%X", i ? " < " : "", (unsigned)entry_rvas[i]);
        else w = snprintf(out + used, size - used, "%s?", i ? " < " : "");
        if (w < 0 || (size_t)w >= size - used) {
            out[size - 1] = 0;
            return size - 1;
        }
        used += (size_t)w;
    }
    return used;
}
