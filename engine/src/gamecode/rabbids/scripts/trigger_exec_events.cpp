#include "rabbids/scripts/trigger_exec.h"

#include <cstdio>

#include "rabbids/scripts/activator_event.h"
#include "rabbids/camera/cam_base_camera.h"
#include "rabbids/class_registration.h"
#include "rabbids/flow/flow_log.h"
#include "rabbids/flow/game_flow.h"
#include "rabbids/hud/hud.h"
#include "rabbids/managers/drc_manager.h"
#include "rabbids/managers/game_manager.h"
#include "rabbids/interfaces.h"
#include "rabbids/managers/viewport_manager.h"
#include "rabbids/scripts/methods.h"

namespace sharedLib::exec {

namespace {
// Tools only (the flow log, deviations.md #7): the game flow's cinematic camera bit as a script
// left it
void cameraBitNote(const rabbids::zd_GameFlow& flow) {
    zd_FlowEvent e{zd_FlowEvent::kNote};
    std::snprintf(e.text, sizeof(e.text), "cinematic camera bit %s (flags %X)",
                  (flow.flags() & rabbids::zd_GameFlow::kFlagCinematicCamera) ? "on" : "off", flow.flags());
    rabbids::zd_FlowLogAdd(e);
}

// 0x1001ADD0 looks for the target object's class-0x45 modifier whose
// model derives from rabbids::ActivatorEvent. The reflected parameter
// structs all have m_ActivatorEvent at +0 and their bool at +8
// (registrations 0x10025130..0x100254A0).
rabbids::ActivatorEvent* eventParam(const reflx::zd_MethodParams* params) {
    const reflx::View* view = rabbids::methodParams(params);
    zd_OBJ* object = view ? rabbids::paramObject(*view, "m_ActivatorEvent") : nullptr;
    return object ? rabbids::instanceOf<rabbids::ActivatorEvent>(object) : nullptr;
}
}

i32 activatorEventLockInputs(ai::Model*, const reflx::zd_MethodParams* params) {
    // 0x1001B3A0 -> 0x1001ED60, m_LockPlayerInputs -> event +0x28.
    const reflx::View* view = rabbids::methodParams(params);
    if (!view) return 0;
    if (auto* event = eventParam(params))
        event->zd_LockInputsSet(view->boolField("m_LockPlayerInputs").value_or(false));
    return 0;
}

i32 activatorEventLockPlayer(ai::Model*, const reflx::zd_MethodParams* params) {
    // 0x1001B3D0 -> 0x1001EE00, m_LockPlayer -> event +0x29.
    const reflx::View* view = rabbids::methodParams(params);
    if (!view) return 0;
    if (auto* event = eventParam(params))
        event->zd_LockPlayersSet(view->boolField("m_LockPlayer").value_or(false));
    return 0;
}

i32 activatorEventHidePlayer(ai::Model*, const reflx::zd_MethodParams* params) {
    // 0x1001B370 -> 0x1001ECB0: m_HidePlayer writes the event's +0x2A,
    // then 0x102DF440 lays out the views again.
    const reflx::View* view = rabbids::methodParams(params);
    if (!view) return 0;
    if (auto* event = eventParam(params)) {
        event->zd_HidePlayersSet(view->boolField("m_HidePlayer").value_or(false));
        if (auto* views = rabbids::ViewportManager::instance()) views->layout();
    }
    return 0;
}

i32 activatorEventDrcUnlockDoorPlaceholder(ai::Model*, const reflx::zd_MethodParams* params) {
    // 0x1001B2B0 -> 0x1001EA30 {m_Source} (0x50DB69AA; the SCR stock's object at +0x28): a Wii U GamePad "unlock
    // the door" hook that was never finished. The DRC manager opens its application 6 (0x102AC4B0(6, 1): current
    // when entry 6's group, 0 since the table never fills 6, is nonzero, none is current or the current one's group
    // is nonzero), then hands the object to entry 6's application (0x102AABF0(6) -> 0x101CF4F0: the reference at
    // +0xB0). No application is listed for 6 (APPDefend's class is not the table's; the fills skip 6), so the entry
    // is null and the DLL writes through address 0xB0: an access violation. No shipped object names the method
    // (census.md 1), so retail never reaches it. [I] Here the call stops after the open: the manager's current
    // application is 6 (nothing opens afterwards, entry 6's group being 0), and the write isn't made
    // (known-bugs.md 236)
    const reflx::View* view = rabbids::methodParams(params);
    if (!view && rabbids::methodStock(params).empty()) return 0;  // 0x1001EA30's `*param == 0`
    if (rabbids::DRCManager* drc = rabbids::DRCManager::instance()) drc->applicationOpen(6);
    return 0;
}

i32 activatorEventHideHUD(ai::Model*, const reflx::zd_MethodParams* params) {
    // 0x1001B310 -> 0x1001EB60 -> 0x1014E200, m_HideHUD -> event +0x2D
    // and a refresh of the cinematic player mask.
    const reflx::View* view = rabbids::methodParams(params);
    if (!view) return 0;
    if (auto* event = eventParam(params))
        event->zd_HideHUDSet(view->boolField("m_HideHUD").value_or(false));
    return 0;
}

i32 activatorEventHideCrosshair(ai::Model*, const reflx::zd_MethodParams* params) {
    // 0x1001B2E0 -> 0x1001EAC0, m_HideCrosshair -> event +0x2E.
    const reflx::View* view = rabbids::methodParams(params);
    if (!view) return 0;
    if (auto* event = eventParam(params))
        event->zd_HideCrosshairSet(view->boolField("m_HideCrosshair").value_or(false));
    return 0;
}

i32 displayIntroCinematicText(ai::Model*, const reflx::zd_MethodParams*) {
    // 0x1001B580 -> 0x1001F700 tail-calls FIRe's vt+0x0C on player 9
    // (HUD_VIDEO), with this exact event and no arguments. The movie's own
    // ActionScript controls its text and timing.
    return rabbids::g_FIRe_FIRe_Interface &&
           rabbids::g_FIRe_FIRe_Interface->zd_EventCall(9, "displayIntroTextEvent", 0, nullptr);
}

i32 setGameInPause(ai::Model*, const reflx::zd_MethodParams* params) {
    // 0x1001BC10 -> 0x10022880: PauseParam (registration 0x10026760)
    // contains m_on. Unpause is withheld while GameFlow+0x84 has bit 0x100
    // (loading), but pause is always applied immediately to world level 0.
    const reflx::View* view = rabbids::methodParams(params);
    if (!view) return 0;
    if (view->boolField("m_on").value_or(false))
        rabbids::g_AIFunctionTable->WOR_PauseApply(0, 0, 1, 0);
    else if (const rabbids::zd_GameFlow* flow = rabbids::zd_GameFlow::instance();
             !flow || !(flow->flags() & rabbids::zd_GameFlow::kFlagLoading))
        rabbids::g_AIFunctionTable->WOR_UnPauseApply(0, 0, 1, 0);
    return 0;
}

i32 launchCredits(ai::Model*, const reflx::zd_MethodParams*) {
    // 0x1001B8E0 -> 0x10020F00: no parameters, returns 1.
    if (auto* flow = rabbids::zd_GameFlow::instance()) flow->launchCredits();
    return 1;
}

i32 saveAndGoToMainMenu(ai::Model*, const reflx::zd_MethodParams*) {
    // 0x1001BBB0 -> 0x10022080: no parameters, returns 1 (CineEVT_Outro_EvacFinal's and
    // CineEVT_BK_FinalEVAC_EndVideo's stop lists).
    if (auto* flow = rabbids::zd_GameFlow::instance()) flow->saveAndGoToMainMenu();
    return 1;
}

i32 startRebirthLoading(ai::Model*, const reflx::zd_MethodParams*) {
    // 0x1001BD90 -> 0x10022E70 calls GameFlow::rebirthLoad at 0x101A0C70
    // with no stock and returns 1. FailedEvacHd_Death's cue reaches it.
    if (auto* flow = rabbids::zd_GameFlow::instance()) flow->rebirthLoad();
    return 1;
}

i32 renderParamActivate(ai::Model*, const reflx::zd_MethodParams* params) {
    // 0x1001BAF0 -> 0x10021E40: the reflected {m_Active, m_RdpId}
    // becomes WOR_MDFGetByID(class 0x28, id) then MDF_ControlApplySet.
    // The DLL returns 0 even when the modifier is present.
    const reflx::View* view = rabbids::methodParams(params);
    if (!view) return 0;
    const i64 id = view->i32Field("m_RdpId").value_or(-1);
    if (zd_MDF* modifier = rabbids::g_AIFunctionTable->WOR_MDFGetByID(0x28, id))
        rabbids::g_AIFunctionTable->MDF_ControlApplySet(
            modifier, view->boolField("m_Active").value_or(false) ? 1 : 0);
    return 0;
}

i32 displayRebirthMessage(ai::Model*, const reflx::zd_MethodParams* params) {
    // 0x1001B5E0 -> 0x1001F7A0 {m_Display +0, m_Time +4} (DisplayRebirthParams, registration
    // 0x10025BC0, decoded by 0x10019C00); from the SCR stock, m_Display the line key's word 0 not
    // 0 and m_Time its +0x14. With the game manager's HUD (its +0x508): the duration (+0x28) and
    // the state (+0x1C, 1 or 0) written; 1 in any case but no parameters.
    bool display = false;
    f32 time = 0.0f;
    if (const auto stock = rabbids::methodStock(params); !stock.empty()) {
        display = rabbids::stockWord(stock, 0) != 0;
        time = rabbids::stockFloat(stock, 0x14);
    } else {
        const reflx::View* view = rabbids::methodParams(params);
        if (!view) return 0;
        display = view->boolField("m_Display").value_or(false);
        time = view->f32Field("m_Time").value_or(0.0f);
    }
    if (rabbids::zd_Hud* hud = rabbids::zd_GameHud()) hud->rebirthMessageSet(display, time);
    return 1;
}

i32 startCinematicCamera(ai::Model*, const reflx::zd_MethodParams* params) {
    // 0x1001BCD0 -> 0x10022B80: CinematicCamera (registration 0x10025820)
    // selects m_CameraObject's CAM_BaseCamera, gives it m_TargetViewport, sets
    // the game flow's +0x84 bit 0x200 ([Universe+0x10CC]+0x84, the word holding
    // the loading bit 0x100), then 0x102E07D0 takes that screen.
    const reflx::View* view = rabbids::methodParams(params);
    if (!view) return 0;
    zd_OBJ* object = rabbids::paramObject(*view, "m_CameraObject");
    auto* camera = object ? rabbids::instanceOf<rabbids::CAM_BaseCamera>(object) : nullptr;
    auto* views = rabbids::ViewportManager::instance();
    if (!object || !views) return 0;
    if (auto* flow = rabbids::zd_GameFlow::instance()) {
        flow->flagsSet(rabbids::zd_GameFlow::kFlagCinematicCamera, true);
        cameraBitNote(*flow);
    }
    if (camera) {
        camera->displayTarget = view->i32Field("m_TargetViewport").value_or(0);
        views->cinematicCameraStart(camera, view->f32Field("m_BlendDuration").value_or(0));
    }
    return 1;
}

i32 stopCinematicCamera(ai::Model*, const reflx::zd_MethodParams* params) {
    // 0x1001BDC0 -> 0x10022E90: only the active m_CameraObject is removed
    // (0x102DF780); the game flow's +0x84 bit 0x200 is cleared first, and
    // 0x102E0890 restores the player's camera with the requested blend.
    const reflx::View* view = rabbids::methodParams(params);
    if (!view) return 0;
    zd_OBJ* object = rabbids::paramObject(*view, "m_CameraObject");
    auto* camera = object ? rabbids::instanceOf<rabbids::CAM_BaseCamera>(object) : nullptr;
    auto* views = rabbids::ViewportManager::instance();
    if (!object || !views) return 0;
    if (auto* flow = rabbids::zd_GameFlow::instance()) {
        flow->flagsSet(rabbids::zd_GameFlow::kFlagCinematicCamera, false);
        cameraBitNote(*flow);
    }
    return camera && views->cinematicCameraStop(
                         camera, view->f32Field("m_BlendDuration").value_or(0)) ? 1 : 0;
}

}  // namespace sharedLib::exec
