#include "combat_phase_camera_sites.h"

#define CALL false
#define JMP true
#define WALK WL3_CAM_ROW_WALK
#define AMBUSH WL3_CAM_ROW_AMBUSH
#define FRAME WL3_CAM_ROW_FRAME
#define PERCEIVED WL3_CAM_ROW_PERCEIVED
#define TRIGGER WL3_CAM_ROW_TRIGGER
#define COVERED WL3_CAM_ROW_COVERED
#define INPUT WL3_CAM_ROW_INPUT
#define CUTSCENE WL3_CAM_ROW_CUTSCENE
#define SCRIPT WL3_CAM_ROW_SCRIPT
#define NPC WL3_CAM_ROW_NPC
#define NPC_EVENT WL3_CAM_ROW_NPC_EVENT
#define AUTOMATION WL3_CAM_ROW_AUTOMATION
#define CONVERSATION WL3_CAM_ROW_CONVERSATION
#define FIGHT_END WL3_CAM_ROW_FIGHT_END
#define ROGUE WL3_CAM_ROW_ROGUE
#define INTERNAL WL3_CAM_ROW_INTERNAL

/* The movers combat_phase_camera's rules judge: CameraManager's follows, snaps and combat framings, and
 * CombatManager.ShouldFocusCamera. The camera also moves outside them, through paths whose callers the scan doesn't
 * check: TriggerLookAt's CutsceneSnap and LookAtTriggerResetCameraAngle, the conversation movers
 * (StartNonCinematicConversationWithSpeaker, ShowCinematicCamera, ShowCinematicConversation), FreeLook, the
 * precision-strike camera (EngagePrecisionStrikeCamera, RetargetPrecisionStrikeCamera), the scripts' look-ats
 * (SetLookAtSnapAndZoomCoroutine, SetLookAtSnapToPointCoroutine, SetCameraAngleToVector3) and DoCombatMobFollow's
 * per-frame follow of the mob a Follow set. Each name carries its parameter types as re/allmethods.tsv's signature gives
 * them. */
const wl3_cam_target wl3_cam_targets[] = {
    {"CameraManager$$Follow(Pc,bool)", 0xFEE0F0},
    {"CameraManager$$Follow(Mob,bool)", 0xFEE160},
    {"CameraManager$$Follow(Pc,bool,bool)", 0xFEE270},
    {"CameraManager$$Follow(UnityEngine_GameObject,bool)", 0xFEE2F0},
    {"CombatManager$$ShouldFocusCamera(Mob,Targetable)", 0x10A4E30},
    {"CameraManager$$Snap(Pc,bool,bool)", 0xFFA250},
    {"CameraManager$$Snap(UnityEngine_Vector3,bool,bool,bool)", 0xFFA2B0},
    {"CameraManager$$SnapOnPc(Pc,bool,bool)", 0xFF9D10},
    {"CameraManager$$ToCombatFrame(TransformFrameInfo,UnityEngine_Vector3,int32_t)", 0xFFAEA0},
    {"CameraManager$$ToCombatFrame(TransformFrameInfo)", 0xFFAF90},
    {"CameraManager$$ToCombatFrame(UnityEngine_Vector3,int32_t)", 0xFFB0A0},
    {"CameraManager$$ToCombatFrame()", 0xFFB230},
    {"CameraManager$$CombatFrameAMover(Mob)", 0xFEAF20},
    {"CameraManager$$CombatFrameAPosition(UnityEngine_Vector3,int32_t)", 0xFEB040},
    {"CameraManager$$CombatFrameAnAttackPair(Mob,UnityEngine_Vector3,bool)", 0xFEB0B0},
    {"CameraManager$$CombatFrameAnAttacker(Mob)", 0xFEB360},
};
const size_t wl3_cam_target_count = sizeof(wl3_cam_targets) / sizeof(wl3_cam_targets[0]);

/* Sorted by RVA, as mod/tools/verify_camera_sites.py --list prints the rows it finds; the build checks the binary
 * against them. */
const wl3_cam_row wl3_cam_rows[] = {
    {0x7EF060, CALL, "CameraManager$$Follow(Pc,bool)", "Pc$$EndCombat_Client", INPUT},
    {0x7FE814, CALL, "CameraManager$$Follow(Pc,bool)", "Pc$$StartedMoving", WALK},
    {0x807908, CALL, "CombatManager$$ShouldFocusCamera(Mob,Targetable)", "Npc.<InitiatingCombatSequence>d__192$$MoveNext", NPC_EVENT},
    {0x8079A9, CALL, "CameraManager$$Snap(UnityEngine_Vector3,bool,bool,bool)", "Npc.<InitiatingCombatSequence>d__192$$MoveNext", NPC_EVENT},
    {0x92C5DB, CALL, "CameraManager$$Snap(UnityEngine_Vector3,bool,bool,bool)", "CursorManager$$FollowCurrentTargetWithTargetingCursor", INPUT},
    {0x933CF0, CALL, "CameraManager$$Snap(UnityEngine_Vector3,bool,bool,bool)", "CursorManager$$SetCursor", INPUT},
    {0x9366E8, CALL, "CameraManager$$Snap(UnityEngine_Vector3,bool,bool,bool)", "CursorManager$$StartThrowAim", INPUT},
    {0x951A9A, CALL, "CameraManager$$CombatFrameAMover(Mob)", "Npc$$StartedMoving", NPC},
    {0x951D0F, CALL, "CameraManager$$Follow(Mob,bool)", "Npc$$StartedMoving", NPC},
    {0x9A1150, CALL, "CameraManager$$Snap(Pc,bool,bool)", "TargetingCone$$ActivateAiming", INPUT},
    {0x9E9B83, CALL, "CameraManager$$Snap(Pc,bool,bool)", "Game$$Automation_PostLevelLoadLate", AUTOMATION},
    {0x9EA499, CALL, "CameraManager$$Snap(Pc,bool,bool)", "Game$$Automation_ResetCamera", AUTOMATION},
    {0xA0E7E4, CALL, "CameraManager$$Follow(Pc,bool)", "InXile.UI.WL3.GamePadInputController$$FocusCameraForFreeMovement", INPUT},
    {0xA1872A, CALL, "CameraManager$$Follow(Pc,bool)", "InXile.UI.WL3.PartyPortraitElement$$OnEventTriggerClick", INPUT},
    {0xA18788, CALL, "CameraManager$$Snap(Pc,bool,bool)", "InXile.UI.WL3.PartyPortraitElement$$OnEventTriggerClick", INPUT},
    {0xAF4182, CALL, "CombatManager$$ShouldFocusCamera(Mob,Targetable)", "InXile.WL3.ReactionBarks.ReactionBarkController$$OnNpcPerceivedPlayer", COVERED},
    {0xAF4213, CALL, "CameraManager$$Snap(UnityEngine_Vector3,bool,bool,bool)", "InXile.WL3.ReactionBarks.ReactionBarkController$$OnNpcPerceivedPlayer", PERCEIVED},
    {0xBC6A9B, CALL, "CameraManager$$Snap(Pc,bool,bool)", "InputManager$$ClearCurrentTarget", INPUT},
    {0xBD169C, CALL, "CameraManager$$Follow(Pc,bool)", "InputManager$$Move", INPUT},
    {0xBD1D44, CALL, "CameraManager$$Follow(Pc,bool)", "InputManager$$Move", INPUT},
    {0xBD5E6C, CALL, "CameraManager$$Snap(UnityEngine_Vector3,bool,bool,bool)", "InputManager$$SelectNewTarget", INPUT},
    {0xBD60FD, CALL, "CameraManager$$Follow(UnityEngine_GameObject,bool)", "InputManager$$SelectNewTarget", INPUT},
    {0xBD81AC, CALL, "CameraManager$$Snap(Pc,bool,bool)", "InputManager$$SetSelectedPc", INPUT},
    {0xBD8B88, CALL, "CameraManager$$Snap(UnityEngine_Vector3,bool,bool,bool)", "InputManager$$SetTarget", INPUT},
    {0xBDA0E6, CALL, "CameraManager$$Follow(Pc,bool)", "InputManager$$ToggleTargetingMode", INPUT},
    {0xBF45CB, CALL, "CameraManager$$Follow(Pc,bool)", "Car$$StartedMoving", WALK},
    {0xC97502, CALL, "CameraManager$$Snap(UnityEngine_Vector3,bool,bool,bool)", "InXile.UI.WL3.MiniMapWindow$$OnPointerClick", INPUT},
    {0xCF154B, CALL, "CameraManager$$Follow(Pc,bool)", "PcSelection$$StopSelection", INPUT},
    {0xDC1D0F, CALL, "CameraManager$$Snap(Pc,bool,bool)", "TriggerIncludeInFrame$$Deactivate", TRIGGER},
    {0xDC1ECC, CALL, "CameraManager$$CombatFrameAPosition(UnityEngine_Vector3,int32_t)", "TriggerIncludeInFrame$$DoOnTriggerEnter", TRIGGER},
    {0xDC1FFA, CALL, "CameraManager$$CombatFrameAPosition(UnityEngine_Vector3,int32_t)", "TriggerIncludeInFrame$$DoOnTriggerEnter", TRIGGER},
    {0xEACEF0, CALL, "CombatManager$$ShouldFocusCamera(Mob,Targetable)", "AIAction_Attack$$Activate", FRAME},
    {0xEACF9C, CALL, "CameraManager$$CombatFrameAnAttackPair(Mob,UnityEngine_Vector3,bool)", "AIAction_Attack$$Activate", COVERED},
    {0xEBD06C, CALL, "CameraManager$$Follow(Mob,bool)", "AIAction_WaitForAmbushAttack$$IsComplete", AMBUSH},
    {0xEBD39E, CALL, "CombatManager$$ShouldFocusCamera(Mob,Targetable)", "AIAction_WaitForCamera$$Activate", SCRIPT},
    {0xEBD400, CALL, "CameraManager$$Follow(Mob,bool)", "AIAction_WaitForCamera$$Activate", SCRIPT},
    {0xEBD469, CALL, "CameraManager$$Snap(UnityEngine_Vector3,bool,bool,bool)", "AIAction_WaitForCamera$$Activate", SCRIPT},
    {0xEBD9CC, CALL, "CameraManager$$Follow(Mob,bool)", "AIAction_WaitForChainAmbush$$IsComplete", NPC},
    {0xF38771, CALL, "CameraManager$$Snap(Pc,bool,bool)", "InXile.UI.WL3.OffscreenMobIndicator$$OnClick", INPUT},
    {0xF51489, CALL, "CameraManager$$Follow(Pc,bool)", "InXile.UI.WL3.CombatTargetingWindow$$CheckForNewTarget", INPUT},
    {0xF51979, CALL, "CameraManager$$Follow(UnityEngine_GameObject,bool)", "InXile.UI.WL3.CombatTargetingWindow$$CheckForNewTarget", INPUT},
    {0xF51BC3, CALL, "CameraManager$$Follow(UnityEngine_GameObject,bool)", "InXile.UI.WL3.CombatTargetingWindow$$CheckIfCurrentTargetIsValid", INPUT},
    {0xF51F3A, CALL, "CameraManager$$Follow(UnityEngine_GameObject,bool)", "InXile.UI.WL3.CombatTargetingWindow$$InitAbilityTarget", INPUT},
    {0xF521CB, CALL, "CameraManager$$Follow(UnityEngine_GameObject,bool)", "InXile.UI.WL3.CombatTargetingWindow$$InitAttackTarget", INPUT},
    {0xF52279, CALL, "CameraManager$$Follow(UnityEngine_GameObject,bool)", "InXile.UI.WL3.CombatTargetingWindow$$InitAttackTarget", INPUT},
    {0xF52CC7, CALL, "CameraManager$$Follow(UnityEngine_GameObject,bool)", "InXile.UI.WL3.CombatTargetingWindow$$OnMobCompletedAttack", INPUT},
    {0xF53186, CALL, "CameraManager$$Follow(UnityEngine_GameObject,bool)", "InXile.UI.WL3.CombatTargetingWindow$$OnTargetableObjectDestroyed", INPUT},
    {0xF53581, CALL, "CameraManager$$Follow(UnityEngine_GameObject,bool)", "InXile.UI.WL3.CombatTargetingWindow$$SetTarget", INPUT},
    {0xFEB01F, CALL, "CameraManager$$ToCombatFrame(UnityEngine_Vector3,int32_t)", "CameraManager$$CombatFrameAMover", INTERNAL},
    {0xFEB090, CALL, "CameraManager$$ToCombatFrame(UnityEngine_Vector3,int32_t)", "CameraManager$$CombatFrameAPosition", INTERNAL},
    {0xFEB29F, CALL, "CameraManager$$ToCombatFrame()", "CameraManager$$CombatFrameAnAttackPair", INTERNAL},
    {0xFEB3D7, CALL, "CameraManager$$ToCombatFrame()", "CameraManager$$CombatFrameAnAttacker", INTERNAL},
    {0xFEDABD, CALL, "CameraManager$$Follow(Mob,bool)", "CameraManager$$ExecutePendingCutsceneAction", CUTSCENE},
    {0xFEDAD0, CALL, "CameraManager$$Follow(Pc,bool)", "CameraManager$$ExecutePendingCutsceneAction", CUTSCENE},
    {0xFEDAE7, CALL, "CameraManager$$Follow(UnityEngine_GameObject,bool)", "CameraManager$$ExecutePendingCutsceneAction", CUTSCENE},
    {0xFEE140, CALL, "CameraManager$$SnapOnPc(Pc,bool,bool)", "CameraManager$$Follow", INTERNAL},
    {0xFEE2CD, CALL, "CameraManager$$SnapOnPc(Pc,bool,bool)", "CameraManager$$Follow", INTERNAL},
    {0xFF2248, CALL, "CameraManager$$SnapOnPc(Pc,bool,bool)", "CameraManager$$OnButtonDown", INPUT},
    {0xFF2408, CALL, "CameraManager$$Follow(Pc,bool)", "CameraManager$$OnButtonUp", INPUT},
    {0xFF253E, CALL, "CameraManager$$SnapOnPc(Pc,bool,bool)", "CameraManager$$OnCameraFollowModeChanged", INPUT},
    {0xFF26CF, CALL, "CameraManager$$SnapOnPc(Pc,bool,bool)", "CameraManager$$OnCameraRefocusOnSelectedPcRequest", INPUT},
    {0xFF2F56, CALL, "CameraManager$$Follow(Pc,bool)", "CameraManager$$OnClientSelectedPc", COVERED},
    {0xFF32F6, CALL, "CameraManager$$Follow(Mob,bool)", "CameraManager$$OnClientSetCutsceneFollowCharacter", CUTSCENE},
    {0xFF333C, CALL, "CameraManager$$SnapOnPc(Pc,bool,bool)", "CameraManager$$OnClientSetCutsceneFollowCharacter", CUTSCENE},
    {0xFF3423, CALL, "CameraManager$$Follow(UnityEngine_GameObject,bool)", "CameraManager$$OnClientSetCutsceneFollowObject", CUTSCENE},
    {0xFF3B75, CALL, "CameraManager$$Follow(Mob,bool)", "CameraManager$$OnClientSetPausedCombatFollowCharacter", SCRIPT},
    {0xFF3BBB, CALL, "CameraManager$$SnapOnPc(Pc,bool,bool)", "CameraManager$$OnClientSetPausedCombatFollowCharacter", SCRIPT},
    {0xFF3CA7, CALL, "CameraManager$$SnapOnPc(Pc,bool,bool)", "CameraManager$$OnCombatEnd", FIGHT_END},
    {0xFF3DC3, CALL, "CameraManager$$SnapOnPc(Pc,bool,bool)", "CameraManager$$OnCombatEnded", FIGHT_END},
    {0xFF4493, CALL, "CameraManager$$Follow(Pc,bool)", "CameraManager$$OnInputModeChanged", INPUT},
    {0xFF4692, CALL, "CameraManager$$Follow(Pc,bool)", "CameraManager$$OnPCMadeLeader", INPUT},
    {0xFF476D, CALL, "CameraManager$$SnapOnPc(Pc,bool,bool)", "CameraManager$$OnPCMadeLeader", INPUT},
    {0xFF5576, CALL, "CameraManager$$SnapOnPc(Pc,bool,bool)", "CameraManager$$RecenterCameraOnParty", INPUT},
    {0xFF6284, CALL, "CameraManager$$Follow(Mob,bool)", "CameraManager$$RestoreCameraView", CUTSCENE},
    {0xFF62DF, CALL, "CameraManager$$Follow(Pc,bool)", "CameraManager$$RestoreCameraView", CUTSCENE},
    {0xFF9EF6, CALL, "CameraManager$$SnapOnPc(Pc,bool,bool)", "CameraManager$$SnapToSelectedPc", INPUT},
    {0xFFA293, CALL, "CameraManager$$SnapOnPc(Pc,bool,bool)", "CameraManager$$Snap", INTERNAL},
    {0xFFAECA, CALL, "CameraManager$$ToCombatFrame()", "CameraManager$$ToCombatFrame", INTERNAL},
    {0xFFAFAB, CALL, "CameraManager$$ToCombatFrame()", "CameraManager$$ToCombatFrame", INTERNAL},
    {0xFFB0C8, CALL, "CameraManager$$ToCombatFrame()", "CameraManager$$ToCombatFrame", INTERNAL},
    {0x101DB2F, CALL, "CameraManager$$Follow(Pc,bool)", "Cnpc$$RpcGoingRogue", ROGUE},
    {0x104811F, CALL, "CameraManager$$Snap(UnityEngine_Vector3,bool,bool,bool)", "MultiplayerTriggerableConversation$$ExecuteTriggerable", CONVERSATION},
    {0x10A3749, CALL, "CameraManager$$CombatFrameAnAttackPair(Mob,UnityEngine_Vector3,bool)", "CombatManager$$OnCombatFrameNpc", NPC},
    {0x10A6EB8, CALL, "CameraManager$$Follow(UnityEngine_GameObject,bool)", "CombatMovementIndicator$$SetCameraToFollow", INPUT},
    {0x10AC625, CALL, "CameraManager$$Follow(UnityEngine_GameObject,bool)", "CombatPathManager$$SetCameraToFollowMoveIndicator", INPUT},
    {0x15E8C30, CALL, "CameraManager$$Follow(UnityEngine_GameObject,bool)", "AimingCursor$$SetCameraToFollow", INPUT},
};
const size_t wl3_cam_row_count = sizeof(wl3_cam_rows) / sizeof(wl3_cam_rows[0]);

const wl3_cam_entry wl3_cam_entries[] = {
    {"TriggerIncludeInFrame$$DoOnTriggerEnter", 0xDC1D70, WL3_CAM_ENTRY_HOOKED},
    {"CameraManager$$get_IsFramingFinished", 0xFFE270, WL3_CAM_ENTRY_HOOKED},
    {"InXile.UI.WL3.PrecisionStrikeWindow$$OnEnable", 0x9CFB80, WL3_CAM_ENTRY_HOOKED},
    {"InXile.UI.WL3.PrecisionStrikeWindow$$OnDisable", 0x9CFAC0, WL3_CAM_ENTRY_HOOKED},
    {"AIAction_Attack$$Update", 0xEB22D0, WL3_CAM_ENTRY_HOOKED},
    {"TriggerGeneric$$DoOnTriggerEnter", 0xDC06D0, WL3_CAM_ENTRY_INVOKED},
    {"CameraManager$$FreeLook", 0xFEE8B0, WL3_CAM_ENTRY_INVOKED},
    {"AIAction_Attack$$Attack", 0xEAE610, WL3_CAM_ENTRY_LOCAL_TEST},
};
const size_t wl3_cam_entry_count = sizeof(wl3_cam_entries) / sizeof(wl3_cam_entries[0]);

const char *wl3_cam_row_class_name(wl3_cam_row_class klass) {
    static const char *const names[WL3_CAM_ROW_CLASSES] = {"walk",      "ambush",    "frame",      "perceived",    "trigger",   "covered",
                                                           "input",     "cutscene",  "script",     "npc",          "npc-event", "automation",
                                                           "conversation", "fight-end", "rogue",   "internal"};
    return klass >= 0 && klass < WL3_CAM_ROW_CLASSES ? names[klass] : "?";
}
const char *wl3_cam_entry_class_name(wl3_cam_entry_class klass) {
    switch (klass) {
    case WL3_CAM_ENTRY_HOOKED: return "hooked";
    case WL3_CAM_ENTRY_LOCAL_TEST: return "local-test";
    case WL3_CAM_ENTRY_INVOKED: return "invoked";
    }
    return "?";
}
bool wl3_cam_row_gated(wl3_cam_row_class klass) {
    return klass == WL3_CAM_ROW_WALK || klass == WL3_CAM_ROW_AMBUSH || klass == WL3_CAM_ROW_FRAME || klass == WL3_CAM_ROW_PERCEIVED;
}
