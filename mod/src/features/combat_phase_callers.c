#include "combat_phase_callers.h"

#define CALL WL3_PHASE_SITE_CALL
#define JMP WL3_PHASE_SITE_JMP
#define FIELD WL3_PHASE_SITE_FIELD
#define LOCAL WL3_PHASE_TARGET_LOCAL
#define REMOTE WL3_PHASE_TARGET_REMOTE
#define FOR_FACTION WL3_PHASE_TARGET_FOR_FACTION
#define CURRENT_MOB WL3_PHASE_TARGET_CURRENT_MOB
#define CURRENT WL3_PHASE_TARGET_FIELD
#define ENGINE WL3_PHASE_CLASS_ENGINE
#define PEER WL3_PHASE_CLASS_PEER
#define PREVIEW WL3_PHASE_CLASS_PREVIEW
#define PEER_DONE WL3_PHASE_CLASS_PEER_DONE
#define CHARACTER WL3_PHASE_CLASS_CHARACTER
#define FACTION WL3_PHASE_CLASS_FACTION
#define SELECTION WL3_PHASE_CLASS_SELECTION
#define COVER WL3_PHASE_CLASS_COVER
#define JOINER WL3_PHASE_CLASS_JOINER
#define HUD_ONLY WL3_PHASE_CLASS_HUD_ONLY
#define CAMERA WL3_PHASE_CLASS_CAMERA
#define OWN_TURN WL3_PHASE_CLASS_OWN_TURN
#define ITEM_OWNER WL3_PHASE_CLASS_ITEM_OWNER

/* Sorted by RVA. ENGINE: the host's turn loop and switch, the death and joiner paths, the scripted reinforcement waves
 * and AttackResult.CheckHitTarget, which pair IsLocalPlayersTurn with IsRemotePlayersTurn ("a player's turn"), so the
 * base answer keeps meaning "a player phase is running". The leader stays currentFaction, so the field compares in
 * OnMobDied and SwitchToNextGroup_Server act on the leader, and combat_phase covers the other members itself. */
const wl3_phase_caller wl3_phase_callers[] = {
    {0x7ECD1A, FIELD, CURRENT, CHARACTER, true, "Pc.CheckForLuckyAction"},
    {0x7EEC64, CALL, LOCAL, PEER, false, "Pc.DoTrySelectNextPC"},
    {0x7F0659, CALL, REMOTE, CHARACTER, true, "Pc.GetSelectionCirclePrefab"},
    {0x7F52E2, CALL, LOCAL, PEER, false, "Pc.OnCombatTurnStarted"},
    {0x7FD0B0, CALL, FOR_FACTION, FACTION, false, "Pc.ShouldShowNonLeaderSelectionCircle"},
    {0x7FD5CF, CALL, LOCAL, PEER, false, "Pc.ShowMovementRange"},
    {0x7FE77C, CALL, CURRENT_MOB, SELECTION, false, "Pc.StartedMoving"},
    {0x8109E4, CALL, CURRENT_MOB, COVER, true, "Mob.AdjustForCoverDestroyed"},
    {0x831DE6, FIELD, CURRENT, JOINER, true, "Mob.StartCombat_Client"},
    {0x903B7A, CALL, LOCAL, PEER, false, "HUDController.OnButtonUp"},
    {0x903CB2, CALL, LOCAL, PEER, false, "HUDController.OnButtonUp"},
    {0x9040C6, CALL, LOCAL, PEER, false, "HUDController.OnRadialCombatActionClicked"},
    {0x904243, CALL, LOCAL, PEER, false, "HUDController.OnRadialStanceActionClicked"},
    {0x90468A, JMP, LOCAL, PEER, false, "HUDController.ShouldAllowRadialStanceWindowOpen"},
    {0x90474E, JMP, LOCAL, PEER, false, "HUDController.ShouldAllowRadialWindowOpen"},
    {0x90AFD2, CALL, LOCAL, PEER, false, "HideDuringEnemyTurn.CheckVisiblity"},
    {0x90AFE5, CALL, REMOTE, PEER_DONE, false, "HideDuringEnemyTurn.CheckVisiblity"},
    {0x90F8DE, CALL, LOCAL, PEER, false, "HotkeyButtonLinker.CanAcceptInput"},
    {0x90FE7E, CALL, LOCAL, PEER, false, "HotkeyButtonLinker.OnButtonDown"},
    {0x932122, CALL, LOCAL, PEER, false, "CursorManager.SetCurrentTransform"},
    {0x93293F, CALL, LOCAL, PEER, false, "CursorManager.SetCurrentTransform"},
    {0x932F30, CALL, LOCAL, PEER, false, "CursorManager.SetCurrentTransform"},
    {0x933941, CALL, LOCAL, PEER, false, "CursorManager.SetCursor"},
    {0x93423C, CALL, LOCAL, PEER, false, "CursorManager.SetInteractTooltipText"},
    {0x934636, CALL, LOCAL, PEER, false, "CursorManager.SetTameOrHackTooltipText"},
    {0x951C2C, CALL, CURRENT_MOB, ENGINE, false, "Npc.StartedMoving"},
    {0x95A3C4, CALL, LOCAL, PEER, false, "ActionButtonUtil.CanActivateRightNow"},
    {0x95A6C5, CALL, LOCAL, PEER, false, "ActionButtonUtil.IsActionBlockedByCombatTurn"},
    {0x95AA88, CALL, LOCAL, PEER, false, "ActionButtonUtil.OnEndTurnClicked"},
    {0x95AEF4, CALL, LOCAL, PEER, false, "ActionButtonUtil.OnPrecisionStrikeClicked"},
    {0x95BD4B, CALL, LOCAL, PEER, false, "ActionButtonUtil.ShouldEnableEndTurnButton"},
    {0x95C032, CALL, LOCAL, PEER, false, "ActionButtonUtil.ShouldEnablePrecisionStrikeButton"},
    {0x95CDCA, CALL, LOCAL, PEER, false, "ActionPointDisplayBarElement.OnCursorOverObjectChanged"},
    {0x95DDC1, CALL, LOCAL, PEER, false, "ActionPointDisplayBarElement.UpdatePreviewCost"},
    {0xA102B4, FIELD, CURRENT, CHARACTER, true, "GamePadInputController.IsMyTurnInCombat"},
    {0xA1A1FA, CALL, LOCAL, PEER, false, "PartyPortraitElement.UpdateDownedState"},
    {0xA5B196, CALL, LOCAL, PEER, false, "MenusButtonPromptElement.Refresh"},
    {0xA9C879, CALL, LOCAL, PEER, false, "InspectKeybindingDisplay.ShouldBeVisible"},
    {0xAA0579, CALL, LOCAL, PEER, false, "InteractionPromptElement.CanSelectedCharacterInteract"},
    {0xAA287C, CALL, LOCAL, PEER, false, "InteractionPromptElement.GetTameOrHackAbilityInteractionText"},
    {0xB7D684, CALL, LOCAL, PEER, false, "EndTurnButtonAnimatorController.IsLocalPartyCombatTurn"},
    {0xB7DA44, CALL, LOCAL, PEER, false, "EndTurnButtonAnimatorController.ShouldAnimationBeActive"},
    {0xB7E913, CALL, LOCAL, PEER, false, "EndTurnButtonContainerElement.CanEndTurn"},
    {0xB7F244, CALL, LOCAL, PEER, false, "EndTurnButtonContainerElement.IsInCombatAndIsLocalPlayersTurn"},
    {0xB7F473, CALL, LOCAL, PEER, false, "EndTurnButtonContainerElement.IsNPCTurn"},
    {0xB80295, CALL, LOCAL, PEER, false, "EndTurnButtonContainerElement.OnEndTurnClicked"},
    {0xB81EBC, CALL, LOCAL, PEER, false, "EndTurnKeybindingDisplay.ShouldGlowBeEnabled"},
    {0xBA21CD, CALL, LOCAL, PEER, false, "SpecialActionButtonController.OnMouseOverDefaultAttack"},
    {0xBA8054, CALL, LOCAL, PEER, false, "BaseHUDControlPanelElement.IsInCombatAndIsLocalPlayersTurn"},
    {0xBC21ED, CALL, LOCAL, PEER, false, "InputManager.AcceptInputAtPoint"},
    {0xBC506E, CALL, LOCAL, PEER, false, "InputManager.CanDoCombatPathing"},
    {0xBC52E4, FIELD, CURRENT, CHARACTER, true, "InputManager.CanShowCombatTargetingWindow"},
    {0xBCCC70, CALL, LOCAL, PEER, false, "InputManager.HandleCameraMovementInput"},
    {0xBD7EB7, CALL, LOCAL, PEER, false, "InputManager.SetSelectedPc"},
    {0xBD86C6, CALL, LOCAL, PEER, false, "InputManager.SetTarget"},
    {0xBD8C08, CALL, LOCAL, PEER, false, "InputManager.SetTarget"},
    {0xBD9D54, CALL, LOCAL, PEER, false, "InputManager.ToggleAttackMode"},
    {0xBF454F, CALL, CURRENT_MOB, SELECTION, false, "Car.StartedMoving"},
    {0xC71F04, JMP, FOR_FACTION, FACTION, false, "MobTooltipElement.IsInCombatAndIsMobsTurn"},
    {0xC72056, JMP, LOCAL, PEER, false, "MobTooltipElement.IsInCombatAndLocalPlayersTurn"},
    {0xC73D30, CALL, FOR_FACTION, FACTION, false, "MobTooltipElement.ShouldNameUseInactiveColor"},
    {0xC744B1, CALL, LOCAL, PEER, false, "MobTooltipElement.ShouldShowDamagePreview"},
    {0xC74CA4, CALL, LOCAL, PEER, false, "MobTooltipElement.ShouldShowHitChance"},
    {0xC78D6D, CALL, FOR_FACTION, FACTION, false, "MobTooltipElement.UpdateName"},
    {0xC7A290, CALL, LOCAL, PEER, false, "MobUIStateController.DetermineMobState"},
    {0xC7B0B6, JMP, FOR_FACTION, FACTION, false, "MobUIStateController.IsInCombatAndIsMobsTurn"},
    {0xC7B3D5, JMP, LOCAL, PEER, false, "MobUIStateController.IsLocalPlayersTurn"},
    {0xC9B3DA, JMP, FOR_FACTION, FACTION, false, "MobArmorFeedback.IsMobEnemyAndTheirTurn"},
    {0xCAB568, CALL, LOCAL, ENGINE, false, "AttackResult.CheckHitTarget"},
    {0xCAB583, CALL, REMOTE, ENGINE, false, "AttackResult.CheckHitTarget"},
    {0xD17767, CALL, CURRENT_MOB, ITEM_OWNER, false, "ItemInfoWindow.IsItemUseBlockedByCombatState"},
    {0xD65A66, CALL, REMOTE, CHARACTER, true, "CombatItemEquipChecker.IsItemEquipBlockedByCombat"},
    {0xD65A78, CALL, LOCAL, PEER, false, "CombatItemEquipChecker.IsItemEquipBlockedByCombat"},
    {0xDAE808, CALL, LOCAL, PEER, false, "TargetableObjectTooltipElement.ShouldShowHitChance"},
    {0xDAF1B3, CALL, LOCAL, PEER, false, "TargetableObjectTooltipElement.UpdateHitChance"},
    {0xEA9727, CALL, LOCAL, ENGINE, false, "CombatZone_01.<DoSequence_DamCombatReinforcements>d__12.MoveNext"},
    {0xEA9743, CALL, REMOTE, ENGINE, false, "CombatZone_01.<DoSequence_DamCombatReinforcements>d__12.MoveNext"},
    {0xEA9F04, CALL, LOCAL, ENGINE, false, "CombatZone.<RunCombat_Server>d__146.MoveNext"},
    {0xEAA2DF, CALL, LOCAL, ENGINE, false, "CombatZone.<RunCombat_Server>d__146.MoveNext"},
    {0xEAA2ED, CALL, REMOTE, ENGINE, false, "CombatZone.<RunCombat_Server>d__146.MoveNext"},
    {0xEAA50D, CALL, LOCAL, ENGINE, false, "CombatZone.<RunCombat_Server>d__146.MoveNext"},
    {0xEAA51F, CALL, REMOTE, ENGINE, false, "CombatZone.<RunCombat_Server>d__146.MoveNext"},
    {0xEAA536, CALL, REMOTE, ENGINE, false, "CombatZone.<RunCombat_Server>d__146.MoveNext"},
    {0xEAA570, CALL, LOCAL, ENGINE, false, "CombatZone.<RunCombat_Server>d__146.MoveNext"},
    {0xEAA57E, CALL, REMOTE, ENGINE, false, "CombatZone.<RunCombat_Server>d__146.MoveNext"},
    {0xF5094C, FIELD, CURRENT, HUD_ONLY, false, "CombatTargetingKeybindingDisplay.ShouldBeVisible"},
    {0xF53842, FIELD, CURRENT, OWN_TURN, true, "CombatTurnBannerElement.CheckText"},
    {0xFEA9CF, CALL, LOCAL, PEER, false, "CameraManager.CanSnapOrFollow"},
    {0xFF2E9F, CALL, REMOTE, CAMERA, true, "CameraManager.OnClientSelectedPc"},
    {0xFF499F, CALL, LOCAL, PEER, false, "CameraManager.OnPCSelected"},
    {0xFFE304, CALL, LOCAL, PEER, false, "CameraManager.get_IsFramingFinished"},
    {0x1069D2F, CALL, FOR_FACTION, FACTION, false, "StatusEffects.CmdAddStatusEffectWithResistance"},
    {0x10822FC, CALL, LOCAL, PEER, false, "AoeAim.AcceptingPlayerInput"},
    {0x10A281F, CALL, LOCAL, ENGINE, false, "CombatManager.DoCheckForHostileNpcInFrame_Server"},
    {0x10A2831, CALL, REMOTE, ENGINE, false, "CombatManager.DoCheckForHostileNpcInFrame_Server"},
    {0x10A351A, FIELD, CURRENT, HUD_ONLY, false, "CombatManager.MergeCombats (the merge event's CurrentFaction)"},
    {0x10ABE07, CALL, LOCAL, PREVIEW, false, "CombatPathManager.OnCombatMovementIndicatorChanged"},
    {0x10AC086, CALL, LOCAL, PEER, false, "CombatPathManager.OnCurrentTargetChanged"},
    {0x10AEC31, CALL, LOCAL, ENGINE, false, "CombatZone.AddMobToExistingCombat_Server"},
    {0x10AEC3F, CALL, REMOTE, ENGINE, false, "CombatZone.AddMobToExistingCombat_Server"},
    {0x10AEC5E, CALL, CURRENT_MOB, ENGINE, false, "CombatZone.AddMobToExistingCombat_Server"},
    {0x10B3CBA, FIELD, CURRENT, ENGINE, false, "CombatZone.EndPlayersTurn_Server"},
    {0x10B3CFD, CALL, REMOTE, ENGINE, false, "CombatZone.EndPlayersTurn_Server"},
    {0x10B488D, FIELD, CURRENT, ENGINE, false, "CombatZone.GetCurrentMob"},
    {0x10B48A0, CALL, REMOTE, ENGINE, false, "CombatZone.GetCurrentMob"},
    {0x10B868E, FIELD, CURRENT, ENGINE, false, "CombatZone.IsLocalPlayersTurn"},
    {0x10B879A, FIELD, CURRENT, ENGINE, false, "CombatZone.IsRemotePlayersTurn"},
    {0x10B87CD, FIELD, CURRENT, ENGINE, false, "CombatZone.IsRemotePlayersTurn"},
    {0x10B9189, FIELD, CURRENT, ENGINE, false, "CombatZone.OnMobCompletedAttack"},
    {0x10B91AB, FIELD, CURRENT, ENGINE, false, "CombatZone.OnMobCompletedAttack"},
    {0x10B91EF, FIELD, CURRENT, ENGINE, false, "CombatZone.OnMobCompletedAttack"},
    {0x10B93CE, CALL, LOCAL, ENGINE, false, "CombatZone.OnMobDied"},
    {0x10B93DC, CALL, REMOTE, ENGINE, false, "CombatZone.OnMobDied"},
    {0x10B93F6, FIELD, CURRENT, ENGINE, false, "CombatZone.OnMobDied"},
    {0x10B9704, FIELD, CURRENT, ENGINE, false, "CombatZone.OnMobDied"},
    {0x10B972F, FIELD, CURRENT, ENGINE, false, "CombatZone.OnMobDied"},
    {0x10BA3DD, FIELD, CURRENT, PEER, true, "CombatZone.RedrawPlayerMoveGrid"},
    {0x10BBFD3, CALL, CURRENT_MOB, ENGINE, false, "CombatZone.RpcRemoveMobFromCombat"},
    {0x10BDE5D, FIELD, CURRENT, ENGINE, false, "CombatZone.SwitchToNextGroup_Server"},
    {0x10BDE83, FIELD, CURRENT, ENGINE, false, "CombatZone.SwitchToNextGroup_Server"},
    {0x10BDEC3, FIELD, CURRENT, ENGINE, false, "CombatZone.SwitchToNextGroup_Server"},
    {0x10BDFB7, FIELD, CURRENT, ENGINE, false, "CombatZone.SwitchToNextGroup_Server"},
    {0x10BE459, FIELD, CURRENT, ENGINE, false, "CombatZone.SwitchToNextGroup_Server"},
    {0x10BE49C, CALL, REMOTE, ENGINE, false, "CombatZone.SwitchToNextGroup_Server"},
    {0x10BE56A, FIELD, CURRENT, ENGINE, false, "CombatZone.SwitchToNextGroup_Server"},
    {0x10BEA0D, FIELD, CURRENT, ENGINE, false, "CombatZone.SwitchToNextGroup_Server"},
    {0x12593F5, CALL, LOCAL, PEER, false, "Drama_m2001_TutorialManager.CheckTut_PrecisionStrike"},
    {0x1259442, CALL, REMOTE, PEER_DONE, false, "Drama_m2001_TutorialManager.CheckTut_PrecisionStrike"},
    {0x1259D18, FIELD, CURRENT, HUD_ONLY, false, "Drama_m2001_TutorialManager.Handle_CombatTurnStarted"},
    {0x13B8757, CALL, LOCAL, ENGINE, false, "Drama_CombatZone_01_BackUp.<DoSequence_GodfisherCombatReinforcementsW1>d__10.MoveNext"},
    {0x13B8773, CALL, REMOTE, ENGINE, false, "Drama_CombatZone_01_BackUp.<DoSequence_GodfisherCombatReinforcementsW1>d__10.MoveNext"},
    {0x13FB966, CALL, LOCAL, ENGINE, false, "Drama_a2011_PatriarchTankBattle.<DoSequence_SpawnWave>d__26.MoveNext"},
    {0x13FB982, CALL, REMOTE, ENGINE, false, "Drama_a2011_PatriarchTankBattle.<DoSequence_SpawnWave>d__26.MoveNext"},
    {0x14FA0F9, CALL, LOCAL, ENGINE, false, "Drama_x3801_WaveCombat.<DoSequence_DamCombatReinforcementsW1>d__10.MoveNext"},
    {0x14FA118, CALL, REMOTE, ENGINE, false, "Drama_x3801_WaveCombat.<DoSequence_DamCombatReinforcementsW1>d__10.MoveNext"},
    {0x14FAC5E, CALL, LOCAL, ENGINE, false, "Drama_x3401_WaveCombat.<DoSequence_DamCombatReinforcementsW3>d__22.MoveNext"},
    {0x14FAC7A, CALL, REMOTE, ENGINE, false, "Drama_x3401_WaveCombat.<DoSequence_DamCombatReinforcementsW3>d__22.MoveNext"},
    {0x1554F87, CALL, LOCAL, ENGINE, false, "Drama_x3401_WaveCombat.<DoSequence_DamCombatReinforcementsW1>d__20.MoveNext"},
    {0x1554FA3, CALL, REMOTE, ENGINE, false, "Drama_x3401_WaveCombat.<DoSequence_DamCombatReinforcementsW1>d__20.MoveNext"},
    {0x1555B70, CALL, LOCAL, ENGINE, false, "Drama_x3401_WaveCombat.<DoSequence_DamCombatReinforcementsW2>d__21.MoveNext"},
    {0x1555B8C, CALL, REMOTE, ENGINE, false, "Drama_x3401_WaveCombat.<DoSequence_DamCombatReinforcementsW2>d__21.MoveNext"},
    {0x2B9D606, CALL, LOCAL, PEER, false, "InXile.Tutorials.TutorialEventTrigger.Handle_CombatTurnStarted"},
    {0x2B9D614, CALL, REMOTE, PEER_DONE, false, "InXile.Tutorials.TutorialEventTrigger.Handle_CombatTurnStarted"},
    {0x2B9D82C, CALL, LOCAL, PEER, false, "InXile.Tutorials.TutorialEventTrigger.Handle_CombatTurnStarted"},
    {0x2B9D83A, CALL, REMOTE, PEER_DONE, false, "InXile.Tutorials.TutorialEventTrigger.Handle_CombatTurnStarted"},
    {0x2B9DA52, CALL, LOCAL, PEER, false, "InXile.Tutorials.TutorialEventTrigger.Handle_CombatTurnStarted"},
    {0x2B9DA60, CALL, REMOTE, PEER_DONE, false, "InXile.Tutorials.TutorialEventTrigger.Handle_CombatTurnStarted"},
    {0x2B9DBCE, CALL, LOCAL, PEER, false, "InXile.Tutorials.TutorialEventTrigger.Handle_CombatTurnStarted"},
    {0x2B9DBDC, CALL, REMOTE, PEER_DONE, false, "InXile.Tutorials.TutorialEventTrigger.Handle_CombatTurnStarted"},
    {0x2B9DC9C, CALL, LOCAL, PEER, false, "InXile.Tutorials.TutorialEventTrigger.Handle_CombatTurnStarted"},
    {0x2B9DCAA, CALL, REMOTE, PEER_DONE, false, "InXile.Tutorials.TutorialEventTrigger.Handle_CombatTurnStarted"},
    {0x2B9FFC4, CALL, LOCAL, PEER, false, "InXile.Tutorials.TutorialEventTrigger.TryShowPrecisionStrikeTutorial"},
    {0x2B9FFDB, CALL, REMOTE, PEER_DONE, false, "InXile.Tutorials.TutorialEventTrigger.TryShowPrecisionStrikeTutorial"},
};
const size_t wl3_phase_caller_count = sizeof(wl3_phase_callers) / sizeof(wl3_phase_callers[0]);

const char *wl3_phase_target_name(wl3_phase_target target) {
    switch (target) {
    case WL3_PHASE_TARGET_LOCAL: return "local";
    case WL3_PHASE_TARGET_REMOTE: return "remote";
    case WL3_PHASE_TARGET_FOR_FACTION: return "for_faction";
    case WL3_PHASE_TARGET_CURRENT_MOB: return "current_mob";
    case WL3_PHASE_TARGET_FIELD: return "field";
    }
    return "?";
}
const char *wl3_phase_site_kind_name(wl3_phase_site_kind kind) {
    switch (kind) {
    case WL3_PHASE_SITE_CALL: return "call";
    case WL3_PHASE_SITE_JMP: return "jmp";
    case WL3_PHASE_SITE_FIELD: return "field";
    }
    return "?";
}
const wl3_phase_caller *wl3_phase_caller_returning(wl3_phase_target target, uint32_t ret_rva) {
    size_t lo = 0, hi = wl3_phase_caller_count;
    uint32_t site;
    if (ret_rva < 5) return NULL;
    site = ret_rva - 5;
    while (lo < hi) {
        size_t mid = lo + (hi - lo) / 2;
        if (wl3_phase_callers[mid].rva < site) lo = mid + 1;
        else hi = mid;
    }
    if (lo < wl3_phase_caller_count && wl3_phase_callers[lo].rva == site && wl3_phase_callers[lo].kind == WL3_PHASE_SITE_CALL &&
        wl3_phase_callers[lo].target == target)
        return &wl3_phase_callers[lo];
    return NULL;
}
