#include "combat_queue_sites.h"
#include <string.h>

#define CALL false
#define JMP true
#define HOST_UI WL3_CQ_ROW_HOST_UI
#define HOST_AI WL3_CQ_ROW_HOST_AI
#define SCRIPT WL3_CQ_ROW_SCRIPT
#define MOVE WL3_CQ_ROW_MOVE
#define FACING WL3_CQ_ROW_FACING
#define EQUIPMENT WL3_CQ_ROW_EQUIPMENT
#define INVENTORY WL3_CQ_ROW_INVENTORY
#define END_TURN WL3_CQ_ROW_END_TURN
#define CLIENT_ONLY WL3_CQ_ROW_CLIENT_ONLY
#define CONVERSATION_JOIN WL3_CQ_ROW_CONVERSATION_JOIN
#define OUT_OF_COMBAT WL3_CQ_ROW_OUT_OF_COMBAT

/* Sorted by RVA, as mod/tools/verify_command_sites.py --list prints the rows it finds; the build checks the binary
 * against them. HOST_UI: a player's clicks, which the host's queue holds and a guest's open counts track (a guest counts
 * every row's send, as the host counts every arrival); every other class passes (HOST_AI: host AI and ability effects,
 * behind the server test; CLIENT_ONLY: Equipment.Reload, which sends only off the server). */
const wl3_cq_row wl3_cq_rows[] = {
    {0x7E75EF, CALL, "CallCmdAbilityAttackFromInventory", "Pc$$ActivateAbilityFromInventory", HOST_UI},
    {0x7EC55F, JMP, "CallCmdChangePCGender", "Pc$$ChangeGender", OUT_OF_COMBAT},
    {0x7EC8AF, CALL, "CallCmdEndCombatTurn", "Pc$$CheckForAutoSwitchOrEndTurn", END_TURN},
    {0x7FEBCC, CALL, "CallCmdMovePcToRosterAndDischarge", "Pc$$TriggerPermanentDeath", OUT_OF_COMBAT},
    {0x7FED3F, CALL, "CallCmdRemoveCnpcFromParty", "Pc$$TriggerPermanentDeath", OUT_OF_COMBAT},
    {0x8346AD, CALL, "CallCmdLookAtPositionClearAI", "Mob$$<MoveToGrid_Server>b__396_0", HOST_AI},
    {0x83921B, CALL, "CallCmdSpawnPc", "LocalPlayerPartyInput.<>c__DisplayClass137_0$$<CmdCreateAndSpawnPc>b__0", OUT_OF_COMBAT},
    {0x8392AA, CALL, "CallCmdRequestSpawnPcFromData", "LocalPlayerPartyInput.<>c__DisplayClass139_0$$<CmdRecruitAndSpawnPcFromData>b__0", OUT_OF_COMBAT},
    {0x8EBA4E, CALL, "CallCmdLookAtPosition", "InXile.UI.WL3.ConversationWindow$$Initialize", FACING},
    {0x8EBB0D, CALL, "CallCmdLookAtPositionClearAI", "InXile.UI.WL3.ConversationWindow$$Initialize", FACING},
    {0x90DD18, CALL, "CallCmdMovePcToRoster", "InXile.UI.WL3.HireCompanionWindow$$ReplaceSelectedCharacter", OUT_OF_COMBAT},
    {0x90DD70, CALL, "CallCmdRemoveCnpcFromParty", "InXile.UI.WL3.HireCompanionWindow$$ReplaceSelectedCharacter", OUT_OF_COMBAT},
    {0x929C1A, CALL, "CallCmdLookAtPositionClearAI", "CursorManager$$AdjustCharacterToAimPoint", FACING},
    {0x94EC8A, CALL, "CallCmdDischargeAnimalFromKennel", "Npc$$OnMobDied", OUT_OF_COMBAT},
    {0x94F689, CALL, "CallCmd_AnimalCompanionSpawnedForClient", "Npc$$OnPostSpawned", HOST_AI},
    {0x95A810, JMP, "CallCmdCrouch", "InXile.UI.WL3.ActionButtonUtil$$OnCrouchClicked", HOST_UI},
    {0x95A872, JMP, "CallCmdUncrouch", "InXile.UI.WL3.ActionButtonUtil$$OnCrouchClicked", HOST_UI},
    {0x95AB8B, CALL, "CallCmdEndCombatTurn", "InXile.UI.WL3.ActionButtonUtil$$OnEndTurnClicked", END_TURN},
    {0x95ADE4, JMP, "CallCmdAmbush", "InXile.UI.WL3.ActionButtonUtil$$OnOverwatchClicked", HOST_UI},
    {0x95B522, CALL, "CallCmdReload", "InXile.UI.WL3.ActionButtonUtil$$OnReloadClicked", HOST_UI},
    {0x9681B5, CALL, "CallCmdDischargeAnimalFromKennel", "InXile.UI.WL3.AnimalKennelWindow$$OnReleaseConfirm", OUT_OF_COMBAT},
    {0x968B2E, CALL, "CallCmd_SpawnFollowerAndAddToParty", "InXile.UI.WL3.AnimalKennelWindow$$OnTakeClicked", OUT_OF_COMBAT},
    {0x968BF9, CALL, "CallCmdAddFollower", "InXile.UI.WL3.AnimalKennelWindow$$OnTakeClicked", OUT_OF_COMBAT},
    {0x96968C, JMP, "CallCmdRemoveFollowerFromKennel", "InXile.UI.WL3.AnimalKennelWindow$$RemoveFollower", OUT_OF_COMBAT},
    {0x9B0655, JMP, "CallCmdCancelTrade", "InXile.UI.WL3.TradeWindow$$OnCloseClicked", OUT_OF_COMBAT},
    {0x9CEE6D, CALL, "CallCmdAbilityAttack", "InXile.UI.WL3.PrecisionStrikeWindow$$DoUseAbility", HOST_UI},
    {0x9EA064, CALL, "CallCmd_DEBUG_SetCanTakeDamage", "Game$$Automation_PreCapture", OUT_OF_COMBAT},
    {0xA0F8F8, CALL, "CallCmdLookAtPositionClearAI", "InXile.UI.WL3.GamePadInputController$$HandleFreeMovement", FACING},
    {0xA164D1, CALL, "CallCmdJoinConversationFromPortrait", "InXile.UI.WL3.PartyPortraitElement$$AttemptToJoinConversation", CONVERSATION_JOIN},
    {0xA1CD42, CALL, "CallCmdRemovePcFromRoster", "InXile.UI.WL3.PartyRecruitmentWindow$$OnConfirmDischarge", OUT_OF_COMBAT},
    {0xA1D00D, JMP, "CallCmdCreateAndSpawnPc", "InXile.UI.WL3.PartyRecruitmentWindow$$OnCreateCustomConfirmed", OUT_OF_COMBAT},
    {0xA1D33A, CALL, "CallCmdSpawnPcFromData", "InXile.UI.WL3.PartyRecruitmentWindow$$OnEditCharacterClicked", OUT_OF_COMBAT},
    {0xA1DE70, JMP, "CallCmdRecruitAndSpawnPcFromData", "InXile.UI.WL3.PartyRecruitmentWindow$$OnRecruitCharacterConfirmed", OUT_OF_COMBAT},
    {0xA1E4A9, CALL, "CallCmdMovePcFromRosterToParty", "InXile.UI.WL3.PartyRecruitmentWindow$$OnSelectCharacterClicked", OUT_OF_COMBAT},
    {0xA1E7AC, CALL, "CallCmdRequestAddPCToTrade", "InXile.UI.WL3.PartyRecruitmentWindow$$OnSelectCharacterClicked", OUT_OF_COMBAT},
    {0xA3A931, CALL, "CallCmdRefundRetrainingCost", "InXile.UI.WL3.CharacterCreationWindow$$OnConfirmCancel", OUT_OF_COMBAT},
    {0xA3EFAB, CALL, "CallCmdMovePcToRoster", "InXile.UI.WL3.CharacterInfoWindow$$OnConfirmAddToRoster", OUT_OF_COMBAT},
    {0xA3F022, CALL, "CallCmdRemoveCnpcFromParty", "InXile.UI.WL3.CharacterInfoWindow$$OnConfirmAddToRoster", OUT_OF_COMBAT},
    {0xB097BF, CALL, "CallCmdAbilityAttackFromInventory", "GlobalEventListener$$CheckTryScotchmoBoozeTheft", SCRIPT},
    {0xB35C82, CALL, "CallCmdAddFollower", "InXileScripts$$AddFollowerInstanceToParty", SCRIPT},
    {0xB35D1E, CALL, "CallCmdAddFollower", "InXileScripts$$AddFollowerToParty", SCRIPT},
    {0xB362A1, CALL, "CallCmdAddCnpcToParty", "InXileScripts$$AddToPartyByName", SCRIPT},
    {0xB4EAED, JMP, "CallCmdRemoveFollower", "InXileScripts$$RemoveFollowerFromParty", SCRIPT},
    {0xB4EB7B, JMP, "CallCmdRemoveFollowerInstance", "InXileScripts$$RemoveFollowerInstanceFromParty", SCRIPT},
    {0xB4EE5D, CALL, "CallCmdRemoveCnpcFromParty", "InXileScripts$$RemoveFromPartyByName", SCRIPT},
    {0xB60FF0, CALL, "CallCmdAddPerk", "InXile.Character.MobPerks$$AddPerk", OUT_OF_COMBAT},
    {0xB63F27, CALL, "CallCmdPurchasePerk", "InXile.Character.MobPerks$$PurchasePerk", OUT_OF_COMBAT},
    {0xB640B7, CALL, "CallCmdRemovePerk", "InXile.Character.MobPerks$$RemovePerk", OUT_OF_COMBAT},
    {0xB64CB3, JMP, "CallCmdSelectCharacterBackground", "InXile.Character.MobPerks$$SelectCharacterBackground", OUT_OF_COMBAT},
    {0xB64D53, JMP, "CallCmdSelectQuirk", "InXile.Character.MobPerks$$SelectQuirk", OUT_OF_COMBAT},
    {0xB7EC4B, JMP, "CallCmdReload", "InXile.UI.WL3.EndTurnButtonContainerElement$$DoReload", HOST_UI},
    {0xB7EE0F, CALL, "CallCmdEndCombatTurn", "InXile.UI.WL3.EndTurnButtonContainerElement$$EndTurnWhenCombatActionIsDoneAndResetClick", END_TURN},
    {0xB803C7, CALL, "CallCmdEndCombatTurn", "InXile.UI.WL3.EndTurnButtonContainerElement$$OnEndTurnClicked", END_TURN},
    {0xBA7F4B, JMP, "CallCmdReload", "InXile.UI.WL3.BaseHUDControlPanelElement$$DoReload", HOST_UI},
    {0xBC1CB1, CALL, "CallCmdAreaAttack", "InputManager$$AbilityOrAreaAttack", HOST_UI},
    {0xBC1E15, CALL, "CallCmdAbilityAttackMeleePath", "InputManager$$AbilityOrAreaAttack", HOST_UI},
    {0xBC1EAD, CALL, "CallCmdAbilityAttack", "InputManager$$AbilityOrAreaAttack", HOST_UI},
    {0xBC1FF1, CALL, "CallCmdAbilityAreaAttackWithThrow", "InputManager$$AbilityOrAreaAttack", HOST_UI},
    {0xBC351B, CALL, "CallCmdAbilityAttackMeleePath", "InputManager$$AttackCurrentTarget", HOST_UI},
    {0xBC3666, CALL, "CallCmdAttackMeleePath", "InputManager$$AttackCurrentTarget", HOST_UI},
    {0xBC395D, CALL, "CallCmdAttack", "InputManager$$AttackCurrentTarget", HOST_UI},
    {0xBC3A9C, CALL, "CallCmdAreaAttack", "InputManager$$AttackCurrentTarget", HOST_UI},
    {0xBC3BC5, CALL, "CallCmdAbilityAttackMeleePath", "InputManager$$AttackCurrentTarget", HOST_UI},
    {0xBC3C68, CALL, "CallCmdAbilityAttack", "InputManager$$AttackCurrentTarget", HOST_UI},
    {0xBC3EF3, CALL, "CallCmdAbilityAreaAttack", "InputManager$$AttackCurrentTarget", HOST_UI},
    {0xBC4295, CALL, "CallCmdAttack", "InputManager$$AttackCurrentTarget", HOST_UI},
    {0xBC43D4, CALL, "CallCmdAreaAttack", "InputManager$$AttackCurrentTarget", HOST_UI},
    {0xBC4503, CALL, "CallCmdAttackMeleePath", "InputManager$$AttackCurrentTarget", HOST_UI},
    {0xBCE777, CALL, "CallCmdStartConversation", "InputManager$$Interact", HOST_UI},
    {0xBCEE76, CALL, "CallCmdAbilityAttack", "InputManager$$Interact", HOST_UI},
    {0xBCEFF8, CALL, "CallCmdAbilityAttackMeleePath", "InputManager$$Interact", HOST_UI},
    {0xBCF4DF, CALL, "CallCmdInteract", "InputManager$$Interact", HOST_UI},
    {0xBD19C0, CALL, "CallCmdPath", "InputManager$$Move", MOVE},
    {0xBD1CAB, CALL, "CallCmdPathCar", "InputManager$$Move", MOVE},
    {0xBD1F6E, CALL, "CallCmdSetWorldMapDestination", "InputManager$$Move", OUT_OF_COMBAT},
    {0xBD4820, CALL, "CallCmdReload", "InputManager$$PerformReload", HOST_UI},
    {0xBD8E19, CALL, "CallCmdLookAtPositionClearAI", "InputManager$$SetTarget", FACING},
    {0xBDCE53, CALL, "CallCmdSpawnNpc", "InXileScripts.<SpawnNpcAndMoveInCombatImpl>d__99$$MoveNext", SCRIPT},
    {0xBDD27C, CALL, "CallCmdSpawnNpc", "InXileScripts.<SpawnNpcImpl>d__97$$MoveNext", SCRIPT},
    {0xBDE4ED, CALL, "CallCmdWaitForScriptedConversation", "InXileScripts.<StartToWaitForScriptedConversationImpl>d__108$$MoveNext", SCRIPT},
    {0xBF21D9, CALL, "CallCmdSummonCar", "CarWaypointSystem$$SummonCar", SCRIPT},
    {0xBF22EF, CALL, "CallCmdCarWaypointPath", "CarWaypointSystem$$TravelToHubIndex", SCRIPT},
    {0xBF2410, CALL, "CallCmdCarWaypointPath", "CarWaypointSystem$$TravelToHub", SCRIPT},
    {0xBFABA9, CALL, "CallCmdStop", "CinemachineVista$$OnTriggerEnter", SCRIPT},
    {0xBFB1FC, CALL, "CallCmdStop", "CinemachineVista$$StopPCMovement", SCRIPT},
    {0xC085A5, JMP, "CallCmdReportReadyForTrade", "InXile.Trade.NetworkTrade$$OnAcceptTradeClicked", OUT_OF_COMBAT},
    {0xC08615, JMP, "CallCmdReportNotReadyForTrade", "InXile.Trade.NetworkTrade$$OnDenyTradeClicked", OUT_OF_COMBAT},
    {0xC08691, JMP, "CallCmdReportUnacceptTrade", "InXile.Trade.NetworkTrade$$OnInventoryContentsChanged", OUT_OF_COMBAT},
    {0xC09360, CALL, "CallCmdReportNotReadyForTrade", "InXile.Trade.NetworkTrade$$RpcRequestTrade", OUT_OF_COMBAT},
    {0xC09452, CALL, "CallCmdReportReadyForTrade", "InXile.Trade.NetworkTrade$$RpcRequestTrade", OUT_OF_COMBAT},
    {0xC095EF, JMP, "CallCmdReportUnacceptTrade", "InXile.Trade.NetworkTrade$$SetTradeAcceptance", OUT_OF_COMBAT},
    {0xC09634, JMP, "CallCmdReportAcceptTrade", "InXile.Trade.NetworkTrade$$SetTradeAcceptance", OUT_OF_COMBAT},
    {0xC1A510, CALL, "CallCmdAddFollower", "LocalPlayerPartyInput$$AddFollowerInstanceToParty", OUT_OF_COMBAT},
    {0xC34D6C, JMP, "CallCmdRemoveFollowerForPC", "LocalPlayerPartyInput$$CmdRemoveFollowerForPC", OUT_OF_COMBAT},
    {0xC355BE, CALL, "CallCmdRetrainPcData", "LocalPlayerPartyInput$$CmdRetrainPcData", OUT_OF_COMBAT},
    {0xC3577E, CALL, "CallCmdRetrainPc", "LocalPlayerPartyInput$$CmdRetrainPc", OUT_OF_COMBAT},
    {0xC37698, JMP, "CallCmdAddCnpcToParty", "LocalPlayerPartyInput$$Cmd_DEBUG_SpawnCompanionAndAddToParty", OUT_OF_COMBAT},
    {0xC37FBF, CALL, "CallCmdSendClearAI", "LocalPlayerPartyInput$$CommandClearAI", MOVE},
    {0xC38294, CALL, "CallCmdSendMove", "LocalPlayerPartyInput$$CommandMove", MOVE},
    {0xC38571, CALL, "CallCmdStop", "LocalPlayerPartyInput$$CommandStopLocalParty", MOVE},
    {0xC43733, CALL, "CallCmdRemoveFollowerForPC", "LocalPlayerPartyInput$$InvokeCmdCmdRemoveFollowerForPC", OUT_OF_COMBAT},
    {0xC5A736, CALL, "CallCmdWaitForConversation", "InteractableConversation$$ExecuteInteraction", SCRIPT},
    {0xC6BE07, CALL, "CallCmdEndCombatTurn", "InputManager.<EndTurnWhenCombatActionIsDone>d__132$$MoveNext", END_TURN},
    {0xC7DA3F, CALL, "CallCmdModInventoryItem", "InXile.UI.WL3.ModEquipmentWindow$$DoApplyModsToActualEquipment", EQUIPMENT},
    {0xC7DB26, CALL, "CallCmdModEquippedItem", "InXile.UI.WL3.ModEquipmentWindow$$DoApplyModsToActualEquipment", EQUIPMENT},
    {0xCB42CE, CALL, "CallCmdResetTimeToNextBanter", "BanterManager$$OnPlayBanter", OUT_OF_COMBAT},
    {0xCB4476, JMP, "CallCmdResetTimeToNextBanter", "BanterManager$$PlayBanterAtPosition", OUT_OF_COMBAT},
    {0xCB45A2, JMP, "CallCmdResetTimeToNextBanter", "BanterManager$$PlayBanter", OUT_OF_COMBAT},
    {0xCB4F50, CALL, "CallCmdResetTimeToNextBanter", "BanterManager$$PlayWorldMapFirstBanter", OUT_OF_COMBAT},
    {0xCB5303, JMP, "CallCmdResetTimeToNextBanter", "BanterManager$$Update", OUT_OF_COMBAT},
    {0xCC5435, CALL, "CallCmdEquipmentEquipItemsExclusive", "Equipment$$EquipExclusive", EQUIPMENT},
    {0xCC56CB, JMP, "CallCmdEquipmentEquipItems", "Equipment$$Equip", EQUIPMENT},
    {0xCC5961, CALL, "CallCmdEquipmentEquip", "Equipment$$Equip", EQUIPMENT},
    {0xCD1651, JMP, "CallCmdReload", "Equipment$$Reload", CLIENT_ONLY},
    {0xCD16B9, JMP, "CallCmdReloadInvisible", "Equipment$$Reload", CLIENT_ONLY},
    {0xCD348B, CALL, "CallCmdEquipmentSwapPrimaryAndSecondaryWeapons", "Equipment$$SwapPrimaryAndSecondaryWeapon", EQUIPMENT},
    {0xCD37E1, CALL, "CallCmdEquipmentSwapUsableItems", "Equipment$$SwapUsableItems", EQUIPMENT},
    {0xCD3C68, CALL, "CallCmdEquipmentUnequip", "Equipment$$UnEquip", EQUIPMENT},
    {0xCD3D5B, JMP, "CallCmdEquipmentUnequipSlots", "Equipment$$UnEquip", EQUIPMENT},
    {0xCD3FC4, CALL, "CallCmdEquipmentUnequip", "Equipment$$UnEquip", EQUIPMENT},
    {0xCE2676, CALL, "CallCmdSetWorldMapDestination", "InteractableWorldMapPOI$$OnClientCanInteract", OUT_OF_COMBAT},
    {0xD45B70, CALL, "CallCmdSetWorldMapDestination", "WorldMapManager$$DoRelativeMovementFrom2DInput", OUT_OF_COMBAT},
    {0xD73AD9, CALL, "CallCmdInventoryAddItems", "InXile.Inventory.Inventory$$AsyncAddItems", INVENTORY},
    {0xD73D67, CALL, "CallCmdInventoryAddInstanceToSlot", "InXile.Inventory.Inventory$$AsyncAddToSlot", INVENTORY},
    {0xD73FDA, CALL, "CallCmdInventoryAddItemToSlot", "InXile.Inventory.Inventory$$AsyncAddToSlot", INVENTORY},
    {0xD74239, CALL, "CallCmdInventoryAddInstance", "InXile.Inventory.Inventory$$AsyncAdd", INVENTORY},
    {0xD7458F, CALL, "CallCmdInventoryAddTemplate", "InXile.Inventory.Inventory$$AsyncAdd", INVENTORY},
    {0xD746E4, CALL, "CallCmdInventoryAddItem", "InXile.Inventory.Inventory$$AsyncAdd", INVENTORY},
    {0xD74D05, CALL, "CallCmdInventorSwapItemsWithOtherInventory", "InXile.Inventory.Inventory$$AsyncSwapItemsWithOtherInventory", INVENTORY},
    {0xD74FB4, CALL, "CallCmdInventoryRpcSwapItems", "InXile.Inventory.Inventory$$AsyncSwapItems", INVENTORY},
    {0xD751B0, CALL, "CallCmdInventorySwapSlotWithOtherInventory", "InXile.Inventory.Inventory$$AsyncSwapSlotWithOtherInventory", INVENTORY},
    {0xD752E4, CALL, "CallCmdInventorySwapSlots", "InXile.Inventory.Inventory$$AsyncSwapSlots", INVENTORY},
    {0xD753F3, CALL, "CallCmdInventoryTakeFromSlot", "InXile.Inventory.Inventory$$AsyncTakeFromSlot", INVENTORY},
    {0xD7555F, CALL, "CallCmdInventoryRpcTakeItem", "InXile.Inventory.Inventory$$AsyncTake", INVENTORY},
    {0xD756F3, CALL, "CallCmdInventoryRpcTakeTemplateItems", "InXile.Inventory.Inventory$$AsyncTake", INVENTORY},
    {0xD75906, CALL, "CallCmdInventoryRpcTakeTemplate", "InXile.Inventory.Inventory$$AsyncTake", INVENTORY},
    {0xD75B45, CALL, "CallCmdInventoryRpcTakeInstance", "InXile.Inventory.Inventory$$AsyncTake", INVENTORY},
    {0xD75CB8, CALL, "CallCmdInventoryTransferFrom", "InXile.Inventory.Inventory$$AsyncTransferFrom", INVENTORY},
    {0xD7C533, CALL, "CallCmdAddAmmoAfterUnequip", "InXile.Inventory.Inventory$$OnClientAddAmmo", INVENTORY},
    {0xD7E9F0, CALL, "CallCmdInventorSetLinkedContainer", "InXile.Inventory.Inventory$$SetLinkedContainer", INVENTORY},
    {0xDC1733, CALL, "CallCmdStop", "TriggerGeneric$$StopPCMovement", SCRIPT},
    {0xDC282D, CALL, "CallCmdStop", "TriggerLookAt$$Activate", SCRIPT},
    {0xEAC053, CALL, "CallCmdAttack", "AIAction_Ambush$$OnServerUpdate", HOST_AI},
    {0xEAECA9, CALL, "CallCmdAbilityAttack", "AIAction_Attack$$CheckForRevengeAbility", HOST_AI},
    {0xEB219F, CALL, "CallCmdAmbush", "AIAction_Attack$$Shutdown", HOST_AI},
    {0xEB6677, CALL, "CallCmdPushToPosition", "AIAction_PathCar$$DamageTarget_Server", HOST_AI},
    {0xEC0C2B, CALL, "CallCmdWaitForConversation", "AIBehaviour_Base$$CommandInteract", HOST_AI},
    {0xEE2CA5, CALL, "CallCmdAddAbility", "Abilities$$AddAbility", HOST_AI},
    {0xEE2D93, CALL, "CallCmdAddAbility", "Abilities$$AddAbility", HOST_AI},
    {0xEE5264, CALL, "CallCmdRemoveAbility", "Abilities$$RemoveAbility", HOST_AI},
    {0xEE856D, CALL, "CallCmdAddFollowerFromObject", "AbilityEffect$$PlayEffect", HOST_AI},
    {0xEE9056, CALL, "CallCmdFullTurnAmbush", "AbilityEffect$$PlayEffect", HOST_AI},
    {0xEE90C4, CALL, "CallCmdExitFullTurnAmbush", "AbilityEffect$$PlayEffect", HOST_AI},
    {0xEE97C2, CALL, "CallCmdFullTurnAmbush", "AbilityEffect$$PlayEffect", HOST_AI},
    {0xEE982F, CALL, "CallCmdExitFullTurnAmbush", "AbilityEffect$$PlayEffect", HOST_AI},
    {0x101311E, CALL, "CallCmdVehicleCombatPathChange", "ExplorerVehicle.Vehicle$$EngageCombatPathing", MOVE},
    {0x1015927, CALL, "CallCmdVehicleCombatPathChange", "ExplorerVehicle.Vehicle$$SetAndEngageCombatPathing", MOVE},
    {0x1018B82, CALL, "CallCmdVehicleCombatPathChange", "ExplorerVehicle.Vehicle$$UpdatePathing", MOVE},
    {0x102CE9A, CALL, "CallCmdFreeAvoidancePath", "CombatAStarZone$$MoveNpcsOutOfPCCarPath", HOST_AI},
    {0x102D30B, CALL, "CallCmdFreeAvoidancePath", "CombatAStarZone$$MovePcsOutOfCarPath", HOST_AI},
    {0x102DA28, CALL, "CallCmdFreeAvoidancePath", "CombatAStarZone$$PrepareToMoveMobsOutOfCarPath", HOST_AI},
    {0x10480A1, CALL, "CallCmdWaitForConversation", "MultiplayerTriggerableConversation$$ExecuteTriggerable", SCRIPT},
    {0x11530DC, CALL, "CallCmdWait", "InXileScripts.<AiWaitImpl>d__423$$MoveNext", SCRIPT},
    {0x1156ADF, CALL, "CallCmdLookAtPosition", "InXileScripts.<FacePointFollowersInConversationImpl>d__432$$MoveNext", SCRIPT},
    {0x1156D56, CALL, "CallCmdLookAtPosition", "InXileScripts.<FacePointImpl>d__425$$MoveNext", SCRIPT},
    {0x1157084, CALL, "CallCmdLookAtPosition", "InXileScripts.<FacePointPartyImpl>d__428$$MoveNext", SCRIPT},
    {0x1157463, CALL, "CallCmdLookAtPosition", "InXileScripts.<FacePointSquadImpl>d__430$$MoveNext", SCRIPT},
    {0x1159769, CALL, "CallCmdAddPerkPoint", "InXileScripts.<GivePerkPointsToPcImpl>d__533$$MoveNext", SCRIPT},
    {0x1159B45, CALL, "CallCmdAddPerk", "InXileScripts.<GivePerkToPcImpl>d__535$$MoveNext", SCRIPT},
    {0x115CCF1, CALL, "CallCmdAreaAttack", "InXileScripts.<LaunchAreaAttackImpl>d__21$$MoveNext", SCRIPT},
    {0x115D0FF, CALL, "CallCmdAttack", "InXileScripts.<LaunchAttackImpl>d__19$$MoveNext", SCRIPT},
    {0x115D1C8, CALL, "CallCmdAttackMeleePath", "InXileScripts.<LaunchAttackImpl>d__19$$MoveNext", SCRIPT},
    {0x115D3C8, CALL, "CallCmdAreaAttack", "InXileScripts.<LaunchAttackImpl>d__19$$MoveNext", SCRIPT},
    {0x11617C5, CALL, "CallCmdRemovePerk", "InXileScripts.<RemovePerkFromPcImpl>d__534$$MoveNext", SCRIPT},
    {0x11663E5, CALL, "CallCmdLookAtPosition", "AIBehaviour_NpcBase$$ExecuteNextPatrol", HOST_AI},
    {0x116714D, CALL, "CallCmdPlayCustomIdleAnimation", "AIBehaviour_NpcBase$$OnFinishedFacing", HOST_AI},
    {0x11676AC, CALL, "CallCmdWait", "AIBehaviour_NpcBase$$OnFinishedFacing", HOST_AI},
    {0x1167B16, CALL, "CallCmdLookAtPosition", "AIBehaviour_NpcBase$$OnFinishedMoving", HOST_AI},
    {0x1170DD9, CALL, "CallCmdAbilityAreaSpawn", "AIBehaviour_NpcCombat$$RunAbilityAttack", HOST_AI},
    {0x1170F2F, CALL, "CallCmdAbilityAreaAttack", "AIBehaviour_NpcCombat$$RunAbilityAttack", HOST_AI},
    {0x1170FDB, CALL, "CallCmdAbilityAttack", "AIBehaviour_NpcCombat$$RunAbilityAttack", HOST_AI},
    {0x11711B2, CALL, "CallCmdAbilityAreaAttack", "AIBehaviour_NpcCombat$$RunAbilityMove", HOST_AI},
    {0x117167F, CALL, "CallCmdAttack", "AIBehaviour_NpcCombat$$RunAttack", HOST_AI},
    {0x1171765, CALL, "CallCmdCower", "AIBehaviour_NpcCombat$$RunCower", HOST_AI},
    {0x1171857, CALL, "CallCmdAbilityAttack", "AIBehaviour_NpcCombat$$RunDefend", HOST_AI},
    {0x1171A1E, CALL, "CallCmdLookAtPosition", "AIBehaviour_NpcCombat$$RunFaceBestTarget", HOST_AI},
    {0x1171C78, CALL, "CallCmdPathCarWithPushes", "AIBehaviour_NpcCombat$$RunPathCar", HOST_AI},
    {0x1171DFF, CALL, "CallCmdPath", "AIBehaviour_NpcCombat$$RunPath", HOST_AI},
    {0x1171F07, CALL, "CallCmdAbilityAttack", "AIBehaviour_NpcCombat$$RunPrepare", HOST_AI},
    {0x1171FB2, CALL, "CallCmdReload", "AIBehaviour_NpcCombat$$RunReload", HOST_AI},
    {0x11720CE, CALL, "CallCmdWaitForCamera", "AIBehaviour_NpcCombat$$RunWaitForCamera", HOST_AI},
    {0x1179996, CALL, "CallCmdAmbush", "AIBehaviour_NpcCombat.<RunAILogic>d__51$$MoveNext", HOST_AI},
    {0x117B9F5, CALL, "CallCmdAmbush", "AIBehaviour_RogueCnpcCombat.<RunAILogic>d__7$$MoveNext", HOST_AI},
    {0x117BB01, CALL, "CallCmdAbilityAttack", "AIBehaviour_RogueCnpcCombat.<RunAILogic>d__7$$MoveNext", HOST_AI},
    {0x127264B, CALL, "CallCmdAbilityAreaAttack", "Cutscene_d1001_LevelIntro_PostConversation.<AbilityOnObject>d__60$$MoveNext", SCRIPT},
    {0x127E75B, CALL, "CallCmdAbilityAreaAttack", "Cutscene_d1001_GhostsInScrapyardEscape.<UseAbilityOnTransform>d__13$$MoveNext", SCRIPT},
    {0x137822D, CALL, "CallCmdAbilityAttack", "Drama_e4001_OnLoad.<StandardClone>d__143$$MoveNext", SCRIPT},
    {0x147D261, CALL, "CallCmdAbilityAreaAttack", "Cutscene_q1001_PayasosVsGodfishers.<StartCutsceneImpl>d__15$$MoveNext", SCRIPT},
    {0x1598419, CALL, "CallCmdAbilityAreaAttack", "Drama_a5201_OnLoad.<CorditeBlastsCellDoor>d__40$$MoveNext", SCRIPT},
    {0x1749BBF, CALL, "CallCmdMovePcToRosterAndDischarge", "Cutscene_e6001_RitualIntro.<StartCutsceneImpl>d__18$$MoveNext", SCRIPT},
    {0x1839193, CALL, "CallCmdAbilityAreaAttack", "Cutscene_a2011_StatueExplosion.<StartCutsceneImpl>d__22$$MoveNext", SCRIPT},
    {0x183983C, CALL, "CallCmdAbilityAreaAttack", "Cutscene_a2011_StatueExplosion.<StartCutsceneImpl>d__22$$MoveNext", SCRIPT},
    {0x183A4BF, CALL, "CallCmdAbilityAreaAttack", "Cutscene_a2011_StatueExplosion.<StartCutsceneImpl>d__22$$MoveNext", SCRIPT},
    {0x183AB0A, CALL, "CallCmdAbilityAreaAttack", "Cutscene_a2011_StatueExplosion.<StartCutsceneImpl>d__22$$MoveNext", SCRIPT},
    {0x2B8CCA0, CALL, "CallCmdMovePcToRosterAndDischarge", "InXile.Trade.PartyMemberTrade$$DoRemoveCharactersFromParty", OUT_OF_COMBAT},
    {0x2B8CD06, CALL, "CallCmdRemoveCnpcFromParty", "InXile.Trade.PartyMemberTrade$$DoRemoveCharactersFromParty", OUT_OF_COMBAT},
    {0x2B8D91D, CALL, "CallCmdEnsureCharacterOwnership", "InXile.Trade.PartyMemberTrade$$DoSwapCharacters", OUT_OF_COMBAT},
};
const size_t wl3_cq_row_count = sizeof(wl3_cq_rows) / sizeof(wl3_cq_rows[0]);

const wl3_cq_entry wl3_cq_entries[] = {
    {"AbilityAreaAttack", 0xC39BF0, WL3_CQ_ENTRY_HOLD, "ReadPackedUInt32 ReadGameObject ReadVector3 ReadVector3 _ReadArrayGameObject_None", "queued (area)"},
    {"AbilityAreaAttackWithThrow", 0xC39960, WL3_CQ_ENTRY_HOLD, "ReadPackedUInt32 ReadGameObject ReadVector3 ReadVector3 ReadSingle _ReadArrayGameObject_None", "queued (area)"},
    {"AbilityAreaSpawn", 0xC39E50, WL3_CQ_ENTRY_PASS, "", "NPC AI is its only caller"},
    {"AbilityAttack", 0xC3A3F0, WL3_CQ_ENTRY_HOLD, "ReadPackedUInt32 ReadGameObject ReadGameObject ReadBoolean", "queued (attack)"},
    {"AbilityAttackFromInventory", 0xC3A020, WL3_CQ_ENTRY_HOLD, "ReadPackedUInt32 ReadGameObject ReadGameObject ReadBoolean ReadPackedUInt32", "queued (item)"},
    {"AbilityAttackMeleePath", 0xC3A220, WL3_CQ_ENTRY_HOLD, "ReadPackedUInt32 ReadGameObject ReadGameObject", "queued (melee-walk)"},
    {"AddAbility", 0xC3A5E0, WL3_CQ_ENTRY_PASS, "", "passes"},
    {"AddAmmoAfterUnequip", 0xC3A7D0, WL3_CQ_ENTRY_PASS, "", "passes"},
    {"AddCnpcToParty", 0xC3A9B0, WL3_CQ_ENTRY_PASS, "", "passes"},
    {"AddFollower", 0xC3AD60, WL3_CQ_ENTRY_PASS, "", "passes"},
    {"AddFollowerFromObject", 0xC3AB80, WL3_CQ_ENTRY_PASS, "", "passes"},
    {"AddPerk", 0xC3B100, WL3_CQ_ENTRY_PASS, "", "passes"},
    {"AddPerkPoint", 0xC3AF30, WL3_CQ_ENTRY_PASS, "", "passes"},
    {"Ambush", 0xC3B2D0, WL3_CQ_ENTRY_HOLD, "ReadGameObject", "queued (ambush)"},
    {"AreaAttack", 0xC3B4B0, WL3_CQ_ENTRY_HOLD, "ReadGameObject ReadVector3 ReadVector3 _ReadArrayGameObject_None ReadBoolean ReadBoolean ReadBoolean ReadBoolean ReadInt32 ReadBoolean ReadBoolean ReadPackedUInt64", "queued (area)"},
    {"Attack", 0xC3BAB0, WL3_CQ_ENTRY_HOLD, "ReadGameObject ReadGameObject ReadBoolean ReadBoolean ReadBoolean ReadBoolean ReadBoolean ReadInt32 ReadBoolean ReadBoolean ReadPackedUInt64", "queued (attack)"},
    {"AttackMeleePath", 0xC3B800, WL3_CQ_ENTRY_HOLD, "ReadGameObject ReadGameObject ReadBoolean ReadBoolean ReadBoolean ReadBoolean ReadInt32 ReadBoolean ReadBoolean ReadPackedUInt64", "queued (melee-walk)"},
    {"CancelTrade", 0xC3BD80, WL3_CQ_ENTRY_PASS, "", "passes"},
    {"CarWaypointPath", 0xC3BF50, WL3_CQ_ENTRY_PASS, "", "passes"},
    {"ChangePCGender", 0xC3C140, WL3_CQ_ENTRY_PASS, "", "passes"},
    {"Cower", 0xC3C300, WL3_CQ_ENTRY_PASS, "", "NPC AI is its only caller"},
    {"CreateAndSpawnPc", 0xC3C4E0, WL3_CQ_ENTRY_PASS, "", "passes"},
    {"Crouch", 0xC3C6A0, WL3_CQ_ENTRY_HOLD, "ReadGameObject", "queued (crouch)"},
    {"DischargeAnimalFromKennel", 0xC3C850, WL3_CQ_ENTRY_PASS, "", "passes"},
    {"EndCombatTurn", 0xC3CA20, WL3_CQ_ENTRY_END_TURN, "", "combat_turnflow owns its tail jump"},
    {"EnsureCharacterOwnership", 0xC3CC10, WL3_CQ_ENTRY_PASS, "", "passes"},
    {"EquipmentEquip", 0xC3D1E0, WL3_CQ_ENTRY_TAKEN, "ReadGameObject _ReadItemData_None ReadInt32", "passes: its item has left the inventory before the command is sent, so a refusal would lose it"},
    {"EquipmentEquipItems", 0xC3CFD0, WL3_CQ_ENTRY_GRANT, "ReadGameObject _ReadArrayItemData_None", "passes: items the game grants (a quirk, a specialization, a new look), not from the inventory"},
    {"EquipmentEquipItemsExclusive", 0xC3CDF0, WL3_CQ_ENTRY_GRANT, "ReadGameObject _ReadArrayItemData_None _ReadArrayEquipmentSlot_None", "passes: items the game grants (a quirk, a specialization, a new look), not from the inventory"},
    {"EquipmentSwapPrimaryAndSecondaryWeapons", 0xC3D400, WL3_CQ_ENTRY_CHANGE, "ReadGameObject ReadPackedUInt64", "held for a character with a command, refused past the bound"},
    {"EquipmentSwapUsableItems", 0xC3D610, WL3_CQ_ENTRY_CHANGE, "ReadGameObject ReadInt32 ReadInt32 ReadPackedUInt64", "held for a character with a command, refused past the bound"},
    {"EquipmentUnequip", 0xC3DA10, WL3_CQ_ENTRY_CHANGE, "ReadGameObject ReadInt32 ReadPackedUInt64", "held for a character with a command, refused past the bound"},
    {"EquipmentUnequipSlots", 0xC3D800, WL3_CQ_ENTRY_CHANGE, "ReadGameObject _ReadArrayEquipmentSlot_None", "held for a character with a command, refused past the bound"},
    {"ExitFullTurnAmbush", 0xC3DBF0, WL3_CQ_ENTRY_PASS, "", "only AbilityEffect.PlayEffect calls it"},
    {"FreeAvoidancePath", 0xC3DDD0, WL3_CQ_ENTRY_PASS, "", "passes"},
    {"FullTurnAmbush", 0xC3E040, WL3_CQ_ENTRY_PASS, "", "only AbilityEffect.PlayEffect calls it"},
    {"Interact", 0xC3E220, WL3_CQ_ENTRY_HOLD, "ReadGameObject ReadGameObject ReadInt32 ReadVector3 ReadPackedUInt64", "queued (interact)"},
    {"InventorSetLinkedContainer", 0xC3E450, WL3_CQ_ENTRY_PASS, "", "passes"},
    {"InventorSwapItemsWithOtherInventory", 0xC3E630, WL3_CQ_ENTRY_PASS, "", "passes"},
    {"InventoryAddInstance", 0xC3EBA0, WL3_CQ_ENTRY_PASS, "", "passes"},
    {"InventoryAddInstanceToSlot", 0xC3E920, WL3_CQ_ENTRY_PASS, "", "passes"},
    {"InventoryAddItem", 0xC3F090, WL3_CQ_ENTRY_PASS, "", "passes"},
    {"InventoryAddItemToSlot", 0xC3EE10, WL3_CQ_ENTRY_PASS, "", "passes"},
    {"InventoryAddItems", 0xC3F2F0, WL3_CQ_ENTRY_PASS, "", "passes"},
    {"InventoryAddTemplate", 0xC3F4E0, WL3_CQ_ENTRY_PASS, "", "passes"},
    {"InventoryAddTemplates", 0xC3F6D0, WL3_CQ_ENTRY_PASS, "", "passes"},
    {"InventoryRpcSwapItems", 0xC3F8B0, WL3_CQ_ENTRY_PASS, "", "passes"},
    {"InventoryRpcTakeInstance", 0xC3FB80, WL3_CQ_ENTRY_PASS, "", "passes"},
    {"InventoryRpcTakeItem", 0xC3FDF0, WL3_CQ_ENTRY_PASS, "", "passes"},
    {"InventoryRpcTakeTemplate", 0xC40250, WL3_CQ_ENTRY_PASS, "", "passes"},
    {"InventoryRpcTakeTemplateItems", 0xC40060, WL3_CQ_ENTRY_PASS, "", "passes"},
    {"InventorySwapSlotWithOtherInventory", 0xC40430, WL3_CQ_ENTRY_PASS, "", "passes"},
    {"InventorySwapSlots", 0xC40630, WL3_CQ_ENTRY_PASS, "", "passes"},
    {"InventoryTakeFromSlot", 0xC40820, WL3_CQ_ENTRY_PASS, "", "passes"},
    {"InventoryTransferFrom", 0xC40A00, WL3_CQ_ENTRY_PASS, "", "passes"},
    {"JoinConversationFromPortrait", 0xC40BE0, WL3_CQ_ENTRY_PASS, "", "joins a conversation that already holds the queue"},
    {"LookAtPosition", 0xC41020, WL3_CQ_ENTRY_PASS, "", "facing: the body forwards blockedByDoingAction"},
    {"LookAtPositionClearAI", 0xC40D70, WL3_CQ_ENTRY_PASS, "", "facing: the body forwards blockedByDoingAction"},
    {"ModEquippedItem", 0xC412B0, WL3_CQ_ENTRY_CHANGE, "ReadGameObject ReadPackedUInt32 _ReadItemData_None", "held for a character with a command, then fitted: its item leaves the inventory in a command after this one, so it is never refused"},
    {"ModInventoryItem", 0xC41530, WL3_CQ_ENTRY_PASS, "", "passes"},
    {"MovePcFromRosterToParty", 0xC41800, WL3_CQ_ENTRY_PASS, "", "passes"},
    {"MovePcToRoster", 0xC41BA0, WL3_CQ_ENTRY_PASS, "", "passes"},
    {"MovePcToRosterAndDischarge", 0xC419C0, WL3_CQ_ENTRY_PASS, "", "passes"},
    {"Path", 0xC42270, WL3_CQ_ENTRY_MOVE, "ReadGameObject ReadVector3 ReadVector3", "refused for an ended or ending member; held for a character with a command, refused past the bound"},
    {"PathCar", 0xC41FF0, WL3_CQ_ENTRY_MOVE, "ReadGameObject ReadVector3 ReadVector3 _ReadArrayGameObject_None", "refused for an ended or ending member; held for a character with a command, refused past the bound"},
    {"PathCarWithPushes", 0xC41D50, WL3_CQ_ENTRY_PASS, "", "NPC AI is its only caller"},
    {"PlayCustomIdleAnimation", 0xC42500, WL3_CQ_ENTRY_PASS, "", "passes"},
    {"PurchasePerk", 0xC42710, WL3_CQ_ENTRY_PASS, "", "passes"},
    {"PushToPosition", 0xC428E0, WL3_CQ_ENTRY_PASS, "", "passes"},
    {"RecruitAndSpawnPcFromData", 0xC42B10, WL3_CQ_ENTRY_PASS, "", "passes"},
    {"RefundRetrainingCost", 0xC42CD0, WL3_CQ_ENTRY_PASS, "", "passes"},
    {"Reload", 0xC43050, WL3_CQ_ENTRY_HOLD, "ReadGameObject", "queued (reload)"},
    {"ReloadInvisible", 0xC42E70, WL3_CQ_ENTRY_PASS, "", "only Equipment.Reload off the server (the fight's end)"},
    {"RemoveAbility", 0xC43200, WL3_CQ_ENTRY_PASS, "", "passes"},
    {"RemoveCnpcFromParty", 0xC433F0, WL3_CQ_ENTRY_PASS, "", "passes"},
    {"RemoveFollower", 0xC43B30, WL3_CQ_ENTRY_PASS, "", "passes"},
    {"RemoveFollowerForPC", 0xC435D0, WL3_CQ_ENTRY_PASS, "", "passes"},
    {"RemoveFollowerFromKennel", 0xC437B0, WL3_CQ_ENTRY_PASS, "", "passes"},
    {"RemoveFollowerInstance", 0xC43970, WL3_CQ_ENTRY_PASS, "", "passes"},
    {"RemovePcFromRoster", 0xC43CE0, WL3_CQ_ENTRY_PASS, "", "passes"},
    {"RemovePerk", 0xC43E80, WL3_CQ_ENTRY_PASS, "", "passes"},
    {"ReportAcceptTrade", 0xC44060, WL3_CQ_ENTRY_PASS, "", "passes"},
    {"ReportNotReadyForTrade", 0xC441D0, WL3_CQ_ENTRY_PASS, "", "passes"},
    {"ReportReadyForTrade", 0xC44340, WL3_CQ_ENTRY_PASS, "", "passes"},
    {"ReportUnacceptTrade", 0xC44510, WL3_CQ_ENTRY_PASS, "", "passes"},
    {"RequestAddPCToTrade", 0xC44680, WL3_CQ_ENTRY_PASS, "", "passes"},
    {"RequestPcRefresh", 0xC44840, WL3_CQ_ENTRY_PASS, "", "passes"},
    {"RequestSpawnPcFromData", 0xC44A20, WL3_CQ_ENTRY_PASS, "", "passes"},
    {"RequestTrade", 0xC44BE0, WL3_CQ_ENTRY_PASS, "", "passes"},
    {"ResetTimeToNextBanter", 0xC44D50, WL3_CQ_ENTRY_PASS, "", "passes"},
    {"RetrainPc", 0xC450C0, WL3_CQ_ENTRY_PASS, "", "passes"},
    {"RetrainPcData", 0xC44F20, WL3_CQ_ENTRY_PASS, "", "passes"},
    {"SelectCharacterBackground", 0xC45270, WL3_CQ_ENTRY_PASS, "", "passes"},
    {"SelectQuirk", 0xC45460, WL3_CQ_ENTRY_PASS, "", "passes"},
    {"SendClearAI", 0xC45650, WL3_CQ_ENTRY_PASS, "", "passes"},
    {"SendMove", 0xC45820, WL3_CQ_ENTRY_PASS, "", "passes"},
    {"SetWorldMapDestination", 0xC45B90, WL3_CQ_ENTRY_PASS, "", "passes"},
    {"SpawnNpc", 0xC45D70, WL3_CQ_ENTRY_PASS, "", "passes"},
    {"SpawnPc", 0xC46110, WL3_CQ_ENTRY_PASS, "", "passes"},
    {"SpawnPcFromData", 0xC45F50, WL3_CQ_ENTRY_PASS, "", "passes"},
    {"StartConversation", 0xC462D0, WL3_CQ_ENTRY_HOLD, "ReadGameObject ReadGameObject", "queued (conversation)"},
    {"Stop", 0xC46640, WL3_CQ_ENTRY_PASS, "", "passes"},
    {"StopMoveIfMovingFreeform", 0xC46490, WL3_CQ_ENTRY_PASS, "", "passes"},
    {"SummonCar", 0xC467F0, WL3_CQ_ENTRY_PASS, "", "passes"},
    {"SwapFactionIdsForPlayer", 0xC469F0, WL3_CQ_ENTRY_PASS, "", "passes"},
    {"SwapWeapons", 0xC46B90, WL3_CQ_ENTRY_PASS, "", "no CallCmd caller"},
    {"Uncrouch", 0xC46D70, WL3_CQ_ENTRY_HOLD, "ReadGameObject", "queued (crouch)"},
    {"VehicleCombatPathChange", 0xC46F20, WL3_CQ_ENTRY_PASS, "", "passes"},
    {"Wait", 0xC47960, WL3_CQ_ENTRY_PASS, "", "passes"},
    {"WaitForCamera", 0xC47360, WL3_CQ_ENTRY_PASS, "", "passes"},
    {"WaitForCameraFrame", 0xC470F0, WL3_CQ_ENTRY_PASS, "", "passes"},
    {"WaitForConversation", 0xC47590, WL3_CQ_ENTRY_PASS, "", "passes"},
    {"WaitForScriptedConversation", 0xC47770, WL3_CQ_ENTRY_PASS, "", "passes"},
    {"Warp", 0xC47B40, WL3_CQ_ENTRY_PASS, "", "passes"},
    {"_AnimalCompanionSpawnedForClient", 0xC47D70, WL3_CQ_ENTRY_PASS, "", "passes"},
    {"_DEBUG_Add_SkillPoint", 0xC47F20, WL3_CQ_ENTRY_PASS, "", "passes"},
    {"_DEBUG_Add_XP", 0xC480E0, WL3_CQ_ENTRY_PASS, "", "passes"},
    {"_DEBUG_DamageTarget", 0xC482A0, WL3_CQ_ENTRY_PASS, "", "passes"},
    {"_DEBUG_DisruptTarget", 0xC48460, WL3_CQ_ENTRY_PASS, "", "passes"},
    {"_DEBUG_Heal", 0xC48610, WL3_CQ_ENTRY_PASS, "", "passes"},
    {"_DEBUG_MaxPerception", 0xC487D0, WL3_CQ_ENTRY_PASS, "", "passes"},
    {"_DEBUG_MaxSkills", 0xC48980, WL3_CQ_ENTRY_PASS, "", "passes"},
    {"_DEBUG_RefillAmmo", 0xC48B30, WL3_CQ_ENTRY_PASS, "", "passes"},
    {"_DEBUG_RemoveInjuries", 0xC48CE0, WL3_CQ_ENTRY_PASS, "", "passes"},
    {"_DEBUG_Remove_SkillPoint", 0xC48E90, WL3_CQ_ENTRY_PASS, "", "passes"},
    {"_DEBUG_SetCanLoseAP", 0xC49050, WL3_CQ_ENTRY_PASS, "", "passes"},
    {"_DEBUG_SetCanTakeDamage", 0xC49220, WL3_CQ_ENTRY_PASS, "", "passes"},
    {"_DEBUG_SetInfiniteAmmo", 0xC493F0, WL3_CQ_ENTRY_PASS, "", "passes"},
    {"_DEBUG_SpawnCompanionAndAddToParty", 0xC495C0, WL3_CQ_ENTRY_PASS, "", "passes"},
    {"_DEBUG_SpawnFollowerAndAddToParty", 0xC49820, WL3_CQ_ENTRY_PASS, "", "passes"},
    {"_SpawnFollowerAndAddToParty", 0xC49A40, WL3_CQ_ENTRY_PASS, "", "passes"},
};
const size_t wl3_cq_entry_count = sizeof(wl3_cq_entries) / sizeof(wl3_cq_entries[0]);

const wl3_cq_method wl3_cq_hooked_calls[] = {
    {"CallCmdAttack", 0xC1CC80},
    {"CallCmdAbilityAttack", 0xC1B230},
    {"CallCmdAbilityAttackFromInventory", 0xC1ADA0},
    {"CallCmdAreaAttack", 0xC1C5C0},
    {"CallCmdAbilityAreaAttack", 0xC1A8B0},
    {"CallCmdAbilityAreaAttackWithThrow", 0xC1A5C0},
    {"CallCmdAttackMeleePath", 0xC1C970},
    {"CallCmdAbilityAttackMeleePath", 0xC1B000},
    {"CallCmdReload", 0xC25050},
    {"CallCmdCrouch", 0xC1DA10},
    {"CallCmdUncrouch", 0xC297C0},
    {"CallCmdAmbush", 0xC1C3D0},
    {"CallCmdInteract", 0xC1F860},
    {"CallCmdStartConversation", 0xC28B60},
};
const size_t wl3_cq_hooked_call_count = sizeof(wl3_cq_hooked_calls) / sizeof(wl3_cq_hooked_calls[0]);

#define UI WL3_CQ_GATE_UI
#define THROUGH WL3_CQ_GATE_THROUGH
static const wl3_cq_gate_row can_command_rows[] = {
    {0xBC4F17, JMP, "InputManager$$CanCommandSelectedPC", UI},
    {0xBD06A3, CALL, "InputManager$$MovePartyTo", UI},
    {0xBD9380, CALL, "InputManager$$ShouldAcceptInputActions", UI},
};
static const wl3_cq_gate_row can_activate_rows[] = {
    {0x956FE6, CALL, "InXile.UI.WL3.AbilityButton$$CanInteract", UI},
    {0x95A0D9, CALL, "InXile.UI.WL3.ActionButtonUtil$$ActivateFinalActionAbilityInstance", UI},
    {0x95A757, CALL, "InXile.UI.WL3.ActionButtonUtil$$OnCrouchClicked", UI},
    {0x95A8A1, CALL, "InXile.UI.WL3.ActionButtonUtil$$OnDefaultAttackClicked", UI},
    {0x95A9A1, CALL, "InXile.UI.WL3.ActionButtonUtil$$OnEndTurnClicked", WL3_CQ_GATE_END_TURN},
    {0x95ABE1, CALL, "InXile.UI.WL3.ActionButtonUtil$$OnOverwatchClicked", UI},
    {0x95AE11, CALL, "InXile.UI.WL3.ActionButtonUtil$$OnPrecisionStrikeClicked", UI},
    {0x95B3C1, CALL, "InXile.UI.WL3.ActionButtonUtil$$OnReloadClicked", UI},
    {0x95B7B1, CALL, "InXile.UI.WL3.ActionButtonUtil$$OnSwapWeaponClicked", UI},
    {0x95B951, CALL, "InXile.UI.WL3.ActionButtonUtil$$OnUnjamClicked", UI},
    {0x9D9972, CALL, "InXile.UI.WL3.RadialAbilityWindow$$OnAbilityClicked", UI},
};
static const wl3_cq_gate_row equip_blocked_rows[] = {
    {0x9FFEAD, CALL, "InXile.UI.WL3.EquipmentSetButton$$TryUnequip", UI},
    {0xAABC06, CALL, "InXile.UI.WL3.InventoryEquipmentPanel$$UpdateEquipmentFeedbackHighlights", UI},
    {0xAAC655, CALL, "InXile.UI.WL3.InventoryEquipmentSlot$$CanAcceptDrop", UI},
    {0xAB1562, CALL, "InXile.UI.WL3.InventoryWindow$$CanDrop", UI},
    {0xAB589C, CALL, "InXile.UI.WL3.InventoryWindow$$OnItemInteractClicked", UI},
    {0xB21577, CALL, "InXile.UI.WL3.PCInventoryPanel$$CanAcceptDrop", UI},
    {0xB86C18, CALL, "InXile.UI.WL3.EquipmentAccepter$$CanAcceptDrop", UI},
    {0xCC2F8C, CALL, "Equipment$$CanEquip", THROUGH},
    {0xD0F114, CALL, "InXile.UI.WL3.ItemContextWindow$$CanUnequip", UI},
    {0xD0F224, CALL, "InXile.UI.WL3.ItemContextWindow$$CanUse", UI},
    {0xD0F9A7, CALL, "InXile.UI.WL3.ItemContextWindow$$EquipItem", UI},
    {0xD0FF2D, CALL, "InXile.UI.WL3.ItemContextWindow$$GetUseButtonText", UI},
    {0xD13BAC, CALL, "InXile.UI.WL3.ItemContextWindow$$SetDisplay", UI},
    {0xD16C3C, CALL, "InXile.UI.WL3.ItemInfoWindow$$CanEquip", UI},
    {0xD16F3E, CALL, "InXile.UI.WL3.ItemInfoWindow$$CanUnequip", UI},
};
/* The context menu's "equip as secondary" reaches the equip check through ItemContextWindow.CanEquip's tail jump. */
static const wl3_cq_gate_row can_equip_rows[] = {
    {0xAB5975, CALL, "InXile.UI.WL3.InventoryWindow$$OnItemInteractClicked", UI},
    {0xCC2CED, JMP, "Equipment$$CanEquip", THROUGH},
    {0xCCC8BA, CALL, "Equipment$$OnClientEquip", THROUGH},
    {0xD0EC58, JMP, "InXile.UI.WL3.ItemContextWindow$$CanEquip", UI},
    {0xD0FA26, CALL, "InXile.UI.WL3.ItemContextWindow$$EquipItem", UI},
    {0xD16C5A, CALL, "InXile.UI.WL3.ItemInfoWindow$$CanEquip", UI},
};
static const wl3_cq_gate_row can_equip_item_rows[] = {
    {0xB86C9A, CALL, "InXile.UI.WL3.EquipmentAccepter$$CanAcceptDrop", UI},
};
#define APPLY WL3_CQ_GATE_APPLY
static const wl3_cq_gate_row client_equip_rows[] = {
    {0xCC4EC7, CALL, "Equipment$$DoClientLoadEquip", APPLY},
    {0xCCCD94, CALL, "Equipment$$OnClientEquip", THROUGH},
    {0xCCD2E3, CALL, "Equipment$$OnClientLoadData", APPLY},
    {0xCCD2FD, CALL, "Equipment$$OnClientLoadData", APPLY},
    {0xCD1941, CALL, "Equipment$$RpcAddItem", APPLY},
};
static const wl3_cq_gate_row client_equip_item_rows[] = {
    {0xC627A2, CALL, "InteractableLootable$$PostSetupAsCorpse", APPLY},
    {0xCC4AA4, CALL, "Equipment$$CopyOverItemsFromEquipmentForPreview", APPLY},
    {0xCC4B13, CALL, "Equipment$$CopyOverItemsFromEquipmentForPreview", APPLY},
    {0xCC942D, CALL, "Equipment$$InvokeRpcRpcAddItemsExclusive", APPLY},
    {0xCC96ED, CALL, "Equipment$$InvokeRpcRpcAddItems", APPLY},
    {0xCD1ADE, CALL, "Equipment$$RpcAddItemsExclusive", APPLY},
    {0xCD1C2A, CALL, "Equipment$$RpcAddItems", APPLY},
    {0x2B80E0C, CALL, "SpawnerUtility$$AssignEquipmentAndAbilities", APPLY},
};
static const wl3_cq_gate_row swap_rows[] = {
    {0x907BB8, CALL, "InXile.UI.WL3.HUDWeaponPanelElement$$OnSwitchWeaponClicked", UI},
    {0x95B911, CALL, "InXile.UI.WL3.ActionButtonUtil$$OnSwapWeaponClicked", UI},
    {0xAACDF9, JMP, "InXile.UI.WL3.InventoryEquipmentSlot$$SwapItems", UI},
};
static const wl3_cq_gate_row apply_mods_rows[] = {
    {0xC7F06E, CALL, "InXile.UI.WL3.ModEquipmentWindow$$OnButtonDown", WL3_CQ_GATE_PATCHED},
    {0xC7F461, CALL, "InXile.UI.WL3.ModEquipmentWindow$$OnConfirmClicked", WL3_CQ_GATE_PATCHED},
};
#define GATE(method, rva, kind, rows) {method, rva, kind, rows, sizeof(rows) / sizeof(rows[0])}
const wl3_cq_gate wl3_cq_gates[WL3_CQ_GATES] = {
    [WL3_CQ_GID_CAN_COMMAND] = GATE("InputManager$$CanCommandPC", 0xBC4E00, WL3_CQ_HOOKED, can_command_rows),
    [WL3_CQ_GID_CAN_ACTIVATE] = GATE("InXile.UI.WL3.ActionButtonUtil$$CanActivateRightNow", 0x95A2A0, WL3_CQ_HOOKED, can_activate_rows),
    [WL3_CQ_GID_EQUIP_BLOCKED] = GATE("InXile.Inventory.CombatItemEquipChecker$$IsItemEquipBlockedByCombat", 0xD65930, WL3_CQ_HOOKED, equip_blocked_rows),
    [WL3_CQ_GID_CAN_EQUIP] = GATE("Equipment$$CanEquip", 0xCC2D10, WL3_CQ_SCANNED, can_equip_rows),
    [WL3_CQ_GID_CAN_EQUIP_ITEM] = GATE("Equipment$$CanEquip", 0xCC2C60, WL3_CQ_SCANNED, can_equip_item_rows),
    [WL3_CQ_GID_CLIENT_EQUIP] = GATE("Equipment$$OnClientEquip", 0xCCC770, WL3_CQ_HOOKED, client_equip_rows),
    [WL3_CQ_GID_CLIENT_EQUIP_ITEM] = GATE("Equipment$$OnClientEquip", 0xCCCD50, WL3_CQ_SCANNED, client_equip_item_rows),
    [WL3_CQ_GID_SWAP] = GATE("Equipment$$SwapPrimaryAndSecondaryWeapon", 0xCD31F0, WL3_CQ_HOOKED, swap_rows),
    [WL3_CQ_GID_APPLY_MODS] = GATE("InXile.UI.WL3.ModEquipmentWindow$$DoApplyModsToActualEquipment", 0xC7D7D0, WL3_CQ_PATCHED_CALLS, apply_mods_rows),
};

/* The calls into LocalPlayerPartyInput Cmd* bodies from outside their CallCmd and InvokeCmdCmd doors. */
const wl3_cq_exception wl3_cq_body_exceptions[] = {
    {"InXile.UI.WL3.PartyManagementWindow$$OnConfirmRetrain", "CmdRetrainPc"},
    {"InXile.UI.WL3.PartyRecruitmentWindow$$OnConfirmRetrain", "CmdRetrainPc"},
    {"InXile.UI.WL3.PartyRecruitmentWindow$$OnConfirmRetrain", "CmdRetrainPcData"},
    {"RetrainCharacterUtil$$RemoveFollowersWithoutSkill", "CmdRemoveFollowerForPC"},
};
const size_t wl3_cq_body_exception_count = sizeof(wl3_cq_body_exceptions) / sizeof(wl3_cq_body_exceptions[0]);

/* The callers of NetworkBehaviour.SendCommandInternal other than the LocalPlayerPartyInput CallCmd* methods. */
const char *const wl3_cq_other_senders[] = {
    "Abilities$$CallCmdTickAbility",
    "Dissonance.Integrations.UNet_HLAPI.HlapiPlayer$$CallCmdSetPlayerName",
    "InXile.Character.PrecisionStrikeController$$CallCmdResetMeter",
    "LocalPlayer$$CallCmdAddLoot",
    "LocalPlayer$$CallCmdChangeVehicleAuthority",
    "LocalPlayer$$CallCmdCreateCombatZone",
    "LocalPlayer$$CallCmdDepawnnCharacterCreationPC",
    "LocalPlayer$$CallCmdDropDestroyedLootableLoot",
    "LocalPlayer$$CallCmdDropLoot",
    "LocalPlayer$$CallCmdDropNpcLoot",
    "LocalPlayer$$CallCmdDropUserLoot",
    "LocalPlayer$$CallCmdNpcUpdateRequiresMP",
    "LocalPlayer$$CallCmdSetFactionHateFaction",
    "Mob$$CallCmdAddActionPoints",
    "Mob$$CallCmdReactionGrunt",
    "Pc$$CallCmdAddXp",
    "Pc$$CallCmdGiveSkillPoints",
    "Pc$$CallCmdRemoveSkillPoints",
    "StatusEffects$$CallCmdAddStatusEffect",
    "StatusEffects$$CallCmdAddStatusEffectWithResistance",
    "StatusEffects$$CallCmdRemoveStatusEffect",
    "Targetable$$CallCmdDie",
    "Targetable$$CallCmdHeal",
    "Targetable$$CallCmdTakeDamage",
};
const size_t wl3_cq_other_sender_count = sizeof(wl3_cq_other_senders) / sizeof(wl3_cq_other_senders[0]);

const char *wl3_cq_row_class_name(int klass) {
    static const char *const names[WL3_CQ_ROW_KINDS] = {"host-ui",   "host-ai",  "script",      "move",
                                                        "facing",    "equipment", "inventory",  "end-turn",
                                                        "client-only", "conversation-join", "out-of-combat"};
    return klass >= 0 && klass < WL3_CQ_ROW_KINDS ? names[klass] : "?";
}
const wl3_cq_row *wl3_cq_row_returning(const char *target, uint32_t ret_rva) {
    for (size_t i = 0; i < wl3_cq_row_count; ++i)
        if (!wl3_cq_rows[i].jump && wl3_cq_rows[i].rva + 5 == ret_rva && !strcmp(wl3_cq_rows[i].target, target)) return &wl3_cq_rows[i];
    return NULL;
}
const wl3_cq_row *wl3_cq_row_jumping(uint32_t site_rva) {
    for (size_t i = 0; i < wl3_cq_row_count; ++i)
        if (wl3_cq_rows[i].jump && wl3_cq_rows[i].rva == site_rva) return &wl3_cq_rows[i];
    return NULL;
}
const char *wl3_cq_entry_class_name(int klass) {
    switch (klass) {
    case WL3_CQ_ENTRY_HOLD: return "hold";
    case WL3_CQ_ENTRY_MOVE: return "move";
    case WL3_CQ_ENTRY_CHANGE: return "change";
    case WL3_CQ_ENTRY_TAKEN: return "taken";
    case WL3_CQ_ENTRY_GRANT: return "grant";
    case WL3_CQ_ENTRY_PASS: return "pass";
    case WL3_CQ_ENTRY_END_TURN: return "end-turn";
    }
    return "?";
}
const wl3_cq_entry *wl3_cq_entry_named(const char *name) {
    for (size_t i = 0; i < wl3_cq_entry_count; ++i)
        if (!strcmp(wl3_cq_entries[i].name, name)) return &wl3_cq_entries[i];
    return NULL;
}
const char *wl3_cq_gate_class_name(int klass) {
    switch (klass) {
    case WL3_CQ_GATE_UI: return "ui";
    case WL3_CQ_GATE_END_TURN: return "end-turn";
    case WL3_CQ_GATE_THROUGH: return "through";
    case WL3_CQ_GATE_APPLY: return "apply";
    case WL3_CQ_GATE_PATCHED: return "patched";
    }
    return "?";
}
const char *wl3_cq_gate_kind_name(int kind) {
    switch (kind) {
    case WL3_CQ_HOOKED: return "hooked";
    case WL3_CQ_PATCHED_CALLS: return "patched-calls";
    case WL3_CQ_SCANNED: return "scanned";
    }
    return "?";
}
const wl3_cq_gate_row *wl3_cq_gate_returning(int gate, uint32_t ret_rva) {
    if (gate < 0 || gate >= WL3_CQ_GATES) return NULL;
    for (size_t i = 0; i < wl3_cq_gates[gate].count; ++i)
        if (!wl3_cq_gates[gate].rows[i].jump && wl3_cq_gates[gate].rows[i].rva + 5 == ret_rva) return &wl3_cq_gates[gate].rows[i];
    return NULL;
}
