#pragma once

#include "abi/ai_model.h"
#include "abi/reflx.h"
#include "rabbids/sound/sound_kit_player.h"
#include "rabbids/reflx/reflection.h"

// sharedLib::TriggerExec (hash 0x719E1ED3; registration 0x10027890, 76 methods): the generic script
// execs, an AI model on the kit objects the triggers name (Triggers.obj in _kit_fixe, Dominapse_TrigExec
// in _kit_interne), whose methods act on the objects their parameters name (docs/gameplay/flow/
// scripts.md 2). The methods are its class's records in the class registrator; each forwards to a body
// that decodes its parameters (the trigger's m_fileBuffer) and acts. Their families:
// rabbids/scripts/trigger_exec_objects.cpp (the objects', the teleports, the sounds, the fade),
// rabbids/scripts/trigger_exec_missions.cpp (the missions'),
// rabbids/scripts/trigger_exec_inventory.cpp (the inventory's and the Prepper pad's) and
// rabbids/scripts/trigger_exec_dialog.cpp (the voice played beside the dialogue manager's).
namespace sharedLib {

class TriggerExec final : public ai::Model {
public:
    static constexpr const char* kClassName = "sharedLib::TriggerExec";

    explicit TriggerExec(const reflx::View& values);

    // 0x10027890: the class's methods registered (vt+0x28), those mirrored ([I] docs/deviations.md)
    static void methodsRegister();

    // +0x70: the sound helper Exec_PlaySnd plays through (its list +0x7C)
    rabbids::zd_SoundKitPlayer& sounds() { return sounds_; }
    rabbids::zd_SoundInstanceList& soundList() { return soundList_; }

private:
    rabbids::zd_SoundKitPlayer sounds_;
    rabbids::zd_SoundInstanceList soundList_;
};

// The method bodies (each `Exec_X` forwards to one, e.g. Exec_GaoControlFlagSet 0x1001B760 ->
// 0x100201C0): the parameters' struct read from the trigger, 0 without one
namespace exec {
i32 launchCredits(ai::Model*, const reflx::zd_MethodParams*);            // 0x10020F00
i32 saveAndGoToMainMenu(ai::Model*, const reflx::zd_MethodParams*);      // 0x10022080
i32 gaoControlFlagSet(ai::Model*, const reflx::zd_MethodParams*);        // 0x100201C0
i32 mdfActive(ai::Model*, const reflx::zd_MethodParams*);                // 0x10020F40
i32 mdfVisible(ai::Model*, const reflx::zd_MethodParams*);               // 0x10021040
i32 objMultipleCustomBitsSet(ai::Model*, const reflx::zd_MethodParams*); // 0x10021520
i32 teleport(ai::Model*, const reflx::zd_MethodParams*);                 // 0x100230B0
i32 teleportSight(ai::Model*, const reflx::zd_MethodParams*);            // 0x10023A60
i32 teleporter(ai::Model*, const reflx::zd_MethodParams*);               // 0x10023BA0
i32 duplicateObj(ai::Model*, const reflx::zd_MethodParams*);             // 0x1001FA60
i32 playSnd(ai::Model*, const reflx::zd_MethodParams*);                  // 0x10021870
i32 startFade(ai::Model*, const reflx::zd_MethodParams*);                // 0x10022C70

// (rabbids/scripts/trigger_exec_paf.cpp)
i32 sendPaf(ai::Model*, const reflx::zd_MethodParams*);  // 0x10022130

// (rabbids/scripts/trigger_exec_missions.cpp)
i32 activateMissionObjective(ai::Model*, const reflx::zd_MethodParams*);          // 0x1001E570
i32 validateMissionObjective(ai::Model*, const reflx::zd_MethodParams*);          // 0x10023F50
i32 resetMission(ai::Model*, const reflx::zd_MethodParams*);                      // 0x10021EC0
i32 validateMissionInSilence(ai::Model*, const reflx::zd_MethodParams*);          // 0x10023EE0
i32 validateMissionObjectiveInSilence(ai::Model*, const reflx::zd_MethodParams*); // 0x10023FF0

// (rabbids/scripts/trigger_exec_inventory.cpp)
i32 inventoryRemoveItem(ai::Model*, const reflx::zd_MethodParams*);  // 0x10020DD0
i32 inventoryAddItem(ai::Model*, const reflx::zd_MethodParams*);  // 0x10020C60
i32 drcUpgrade(ai::Model*, const reflx::zd_MethodParams*);        // 0x1001E300

// (rabbids/scripts/trigger_exec_shortcuts.cpp)
i32 shortcutLoadingLocking(ai::Model*, const reflx::zd_MethodParams*);  // 0x10022AF0

// (rabbids/scripts/trigger_exec_score.cpp)
i32 addSurvivorScorePoints(ai::Model*, const reflx::zd_MethodParams*);  // 0x1001F420

// (rabbids/scripts/trigger_exec_minimap.cpp)
i32 miniMapNavGeoGhostVisibleSet(ai::Model*, const reflx::zd_MethodParams*);  // 0x10021140
i32 miniMapVisibilitySet(ai::Model*, const reflx::zd_MethodParams*);          // 0x100212F0

// (rabbids/scripts/trigger_exec_scanner.cpp)
i32 miniMapObjectiveSetFloorId(ai::Model*, const reflx::zd_MethodParams*);  // 0x10021240
i32 resetScanState(ai::Model*, const reflx::zd_MethodParams*);              // 0x10021FD0
i32 forceItemHasBeenSeen(ai::Model*, const reflx::zd_MethodParams*);  // 0x1001FDC0

// (rabbids/scripts/trigger_exec_player.cpp)
i32 resetPlayerHealthAndFlashLight(ai::Model*, const reflx::zd_MethodParams*);  // 0x10021F30
i32 switchPlayerFlashLightMode(ai::Model*, const reflx::zd_MethodParams*);  // 0x10022F90
i32 startPlayerAction(ai::Model*, const reflx::zd_MethodParams*);           // 0x10022D20
i32 startPlayersound(ai::Model*, const reflx::zd_MethodParams*);            // 0x10022D90
i32 forcePlayerMovesSet(ai::Model*, const reflx::zd_MethodParams*);         // 0x1001FF30
i32 forcePlayerDyn(ai::Model*, const reflx::zd_MethodParams*);              // 0x1001FE40
i32 shakeCamOfPlayer(ai::Model*, const reflx::zd_MethodParams*);            // 0x10022A00
i32 teleportObjectToPlayerBone(ai::Model*, const reflx::zd_MethodParams*);  // 0x10023600

// (rabbids/scripts/trigger_exec_zombies.cpp)
i32 activatorAddInterestingPointForZombie(ai::Model*, const reflx::zd_MethodParams*);  // 0x1001E780
i32 allowFriendZombies(ai::Model*, const reflx::zd_MethodParams*);                      // 0x1001F490

// (rabbids/scripts/trigger_exec_physics.cpp)
i32 addLinearImpulse(ai::Model*, const reflx::zd_MethodParams*);  // 0x1001EEA0

// The event-track cinematic controls (0x1001EAC0..0x1001EE00).
i32 activatorEventLockInputs(ai::Model*, const reflx::zd_MethodParams*);
i32 activatorEventLockPlayer(ai::Model*, const reflx::zd_MethodParams*);
i32 activatorEventHidePlayer(ai::Model*, const reflx::zd_MethodParams*);
i32 activatorEventHideHUD(ai::Model*, const reflx::zd_MethodParams*);
i32 activatorEventDrcUnlockDoorPlaceholder(ai::Model*, const reflx::zd_MethodParams*);  // 0x1001EA30
i32 activatorEventHideCrosshair(ai::Model*, const reflx::zd_MethodParams*);
i32 displayIntroCinematicText(ai::Model*, const reflx::zd_MethodParams*);
i32 displayRebirthMessage(ai::Model*, const reflx::zd_MethodParams*);  // 0x1001F7A0
i32 displayText(ai::Model*, const reflx::zd_MethodParams*);            // 0x1001F880
i32 setGameInPause(ai::Model*, const reflx::zd_MethodParams*);  // 0x10022880
i32 setSpecificRebirthRule(ai::Model*, const reflx::zd_MethodParams*);  // 0x10022910
i32 cancelSpecificRebirthRule(ai::Model*, const reflx::zd_MethodParams*);  // 0x1001F4B0
i32 startRebirthLoading(ai::Model*, const reflx::zd_MethodParams*);  // 0x10022E70
i32 renderParamActivate(ai::Model*, const reflx::zd_MethodParams*);  // 0x10021E40
i32 startCinematicCamera(ai::Model*, const reflx::zd_MethodParams*);  // 0x10022B80
i32 stopCinematicCamera(ai::Model*, const reflx::zd_MethodParams*);   // 0x10022E90

// (rabbids/scripts/trigger_exec_dialog.cpp)
i32 dialDirectPlay(ai::Model*, const reflx::zd_MethodParams*);  // 0x1001F5D0
}  // namespace exec

}  // namespace sharedLib
