#include "rabbids/scripts/trigger_exec.h"

#include "rabbids/scripts/activator_event.h"
#include "rabbids/class_registration.h"
#include "rabbids/interfaces.h"
#include "rabbids/scripts/methods.h"

namespace sharedLib::exec {

namespace {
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

}  // namespace sharedLib::exec
