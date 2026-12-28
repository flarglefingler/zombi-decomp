#include "VR/Controllers.h"

#include <cmath>
#include <cstring>
#include <iterator>
#include <vector>

#include "Gear/Logging/Log.h"

namespace Host::VR {
namespace {

constexpr char kProfile[] = "/interaction_profiles/oculus/touch_controller";
constexpr f32 kPressed = 0.5f;       // a grip as a button
constexpr f32 kStickAsButton = 0.7f;  // the right stick up and down as the D-pad's
constexpr auto kLongPress = std::chrono::milliseconds(500);
constexpr auto kStartLasts =
    std::chrono::milliseconds(100);  // some game frames: the game reads presses from held states

// XINPUT_GAMEPAD_*
constexpr u16 kPadUp = 0x1, kPadDown = 0x2, kPadStart = 0x10, kPadBack = 0x20, kPadLeftClick = 0x40,
              kPadRightClick = 0x80, kPadLB = 0x100, kPadA = 0x1000, kPadB = 0x2000, kPadX = 0x4000, kPadY = 0x8000;

struct Binding {
    const char* name;
    const char* path;
};

// In the order of Controllers' Button, Axis and Stick
constexpr Binding kButtons[] = {
    {"a", "/user/hand/right/input/a/click"},
    {"b", "/user/hand/right/input/b/click"},
    {"x", "/user/hand/left/input/x/click"},
    {"y", "/user/hand/left/input/y/click"},
    {"left_stick_click", "/user/hand/left/input/thumbstick/click"},
    {"right_stick_click", "/user/hand/right/input/thumbstick/click"},
    {"menu", "/user/hand/left/input/menu/click"},
};
constexpr Binding kAxes[] = {
    {"left_trigger", "/user/hand/left/input/trigger/value"},
    {"right_trigger", "/user/hand/right/input/trigger/value"},
    {"left_grip", "/user/hand/left/input/squeeze/value"},
    {"right_grip", "/user/hand/right/input/squeeze/value"},
};
constexpr Binding kSticks[] = {
    {"left_stick", "/user/hand/left/input/thumbstick"},
    {"right_stick", "/user/hand/right/input/thumbstick"},
};

bool ok(XrResult result, const char* what) {
    if (XR_SUCCEEDED(result)) return true;
    LOG_ERROR("vr: %s failed (%d)", what, int(result));
    return false;
}

i16 stickValue(f32 value) { return i16(std::lround(std::fmin(1.0f, std::fmax(-1.0f, value)) * 32767.0f)); }
u8 triggerValue(f32 value) { return u8(std::lround(std::fmin(1.0f, std::fmax(0.0f, value)) * 255.0f)); }

}  // namespace

bool Controllers::create(XrInstance instance) {
    XrActionSetCreateInfo setInfo{XR_TYPE_ACTION_SET_CREATE_INFO};
    std::strcpy(setInfo.actionSetName, "game");
    std::strcpy(setInfo.localizedActionSetName, "Game");
    if (!ok(xrCreateActionSet(instance, &setInfo, &set_), "xrCreateActionSet")) return false;

    std::vector<XrActionSuggestedBinding> suggested;
    const auto make = [&](const Binding& binding, XrActionType type, XrAction& action) {
        XrActionCreateInfo info{XR_TYPE_ACTION_CREATE_INFO};
        info.actionType = type;
        std::strcpy(info.actionName, binding.name);
        std::strcpy(info.localizedActionName, binding.name);
        XrPath path = XR_NULL_PATH;
        if (!ok(xrCreateAction(set_, &info, &action), "xrCreateAction") ||
            !ok(xrStringToPath(instance, binding.path, &path), "xrStringToPath"))
            return false;
        suggested.push_back({action, path});
        return true;
    };

    static_assert(std::size(kButtons) == kButtonCount && std::size(kAxes) == kAxisCount &&
                  std::size(kSticks) == kStickCount);
    for (int i = 0; i < kButtonCount; ++i)
        if (!make(kButtons[i], XR_ACTION_TYPE_BOOLEAN_INPUT, buttons_[i])) return false;
    for (int i = 0; i < kAxisCount; ++i)
        if (!make(kAxes[i], XR_ACTION_TYPE_FLOAT_INPUT, axes_[i])) return false;
    for (int i = 0; i < kStickCount; ++i)
        if (!make(kSticks[i], XR_ACTION_TYPE_VECTOR2F_INPUT, sticks_[i])) return false;

    XrInteractionProfileSuggestedBinding profile{XR_TYPE_INTERACTION_PROFILE_SUGGESTED_BINDING};
    if (!ok(xrStringToPath(instance, kProfile, &profile.interactionProfile), "xrStringToPath")) return false;
    profile.countSuggestedBindings = u32(suggested.size());
    profile.suggestedBindings = suggested.data();
    return ok(xrSuggestInteractionProfileBindings(instance, &profile), "xrSuggestInteractionProfileBindings");
}

bool Controllers::attach(XrSession session) {
    XrSessionActionSetsAttachInfo info{XR_TYPE_SESSION_ACTION_SETS_ATTACH_INFO};
    info.countActionSets = 1;
    info.actionSets = &set_;
    return ok(xrAttachSessionActionSets(session, &info), "xrAttachSessionActionSets");
}

// Start and Back share the one menu button the headset leaves to a game
void Controllers::menuButton(bool held, ::io::XInputPad& pad) {
    const Clock::time_point now = Clock::now();
    if (held && !menuHeld_) menuSince_ = now;
    if (held && now - menuSince_ >= kLongPress) pad.buttons |= kPadBack;
    if (!held && menuHeld_ && now - menuSince_ < kLongPress) startUntil_ = now + kStartLasts;
    if (now < startUntil_) pad.buttons |= kPadStart;
    menuHeld_ = held;
}

ControllerState Controllers::read(XrSession session) {
    ControllerState state;
    const XrActiveActionSet active{set_, XR_NULL_PATH};
    XrActionsSyncInfo sync{XR_TYPE_ACTIONS_SYNC_INFO};
    sync.countActiveActionSets = 1;
    sync.activeActionSets = &active;
    if (xrSyncActions(session, &sync) != XR_SUCCESS) return state;  // not the headset's focus: nothing is held

    const auto infoOf = [](XrAction action) {
        XrActionStateGetInfo info{XR_TYPE_ACTION_STATE_GET_INFO};
        info.action = action;
        return info;
    };
    const auto button = [&](Button which) {
        const XrActionStateGetInfo info = infoOf(buttons_[which]);
        XrActionStateBoolean value{XR_TYPE_ACTION_STATE_BOOLEAN};
        return XR_SUCCEEDED(xrGetActionStateBoolean(session, &info, &value)) && value.isActive && value.currentState;
    };
    const auto axis = [&](Axis which) {
        const XrActionStateGetInfo info = infoOf(axes_[which]);
        XrActionStateFloat value{XR_TYPE_ACTION_STATE_FLOAT};
        return XR_SUCCEEDED(xrGetActionStateFloat(session, &info, &value)) && value.isActive ? value.currentState
                                                                                             : 0.0f;
    };
    const auto stick = [&](Stick which) {
        const XrActionStateGetInfo info = infoOf(sticks_[which]);
        XrActionStateVector2f value{XR_TYPE_ACTION_STATE_VECTOR2F};
        if (XR_FAILED(xrGetActionStateVector2f(session, &info, &value)) || !value.isActive) return XrVector2f{0, 0};
        state.pad.connected = true;
        return value.currentState;
    };

    const XrVector2f move = stick(kLeftStick);
    const XrVector2f turn = stick(kRightStick);
    ::io::XInputPad& pad = state.pad;
    if (!pad.connected) return state;

    pad.packet = ++packet_;
    pad.thumbLX = stickValue(move.x);
    pad.thumbLY = stickValue(move.y);
    pad.leftTrigger = triggerValue(axis(kLeftTrigger));
    pad.rightTrigger = triggerValue(axis(kRightTrigger));
    state.turnStick = std::fabs(turn.x) > std::fabs(turn.y) ? turn.x : 0.0f;

    const auto set = [&pad](bool held, u16 mask) {
        if (held) pad.buttons |= mask;
    };
    set(button(kA), kPadA);
    set(button(kB), kPadB);
    set(button(kX), kPadX);
    set(button(kY), kPadY);
    set(button(kLeftClick), kPadLeftClick);
    set(button(kRightClick), kPadRightClick);
    set(axis(kLeftGrip) > kPressed, kPadLB);
    state.turnAround = axis(kRightGrip) > kPressed;
    set(turn.y > kStickAsButton && state.turnStick == 0, kPadUp);
    set(turn.y < -kStickAsButton && state.turnStick == 0, kPadDown);
    menuButton(button(kMenu), pad);
    return state;
}

}  // namespace Host::VR
