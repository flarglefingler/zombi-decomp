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
constexpr f32 kRunStick = 0.4f;       // a click runs with the left stick this far forward
constexpr f32 kRunStickKept = 0.2f;   // and the run lasts until it is less than this: a click moves the stick

// XINPUT_GAMEPAD_*
constexpr u16 kPadUp = 0x1, kPadDown = 0x2, kPadLeft = 0x4, kPadRight = 0x8, kPadStart = 0x10, kPadBack = 0x20,
              kPadLeftClick = 0x40, kPadRightClick = 0x80, kPadLB = 0x100, kPadRB = 0x200, kPadA = 0x1000,
              kPadB = 0x2000, kPadX = 0x4000, kPadY = 0x8000;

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

// By hand and pose
constexpr Binding kPoses[] = {
    {"left_aim", "/user/hand/left/input/aim/pose"},
    {"left_grip_pose", "/user/hand/left/input/grip/pose"},
    {"right_aim", "/user/hand/right/input/aim/pose"},
    {"right_grip_pose", "/user/hand/right/input/grip/pose"},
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

    static_assert(std::size(kPoses) == size_t(HandPoses::kHandCount) * size_t(kPoseCount));
    for (int i = 0; i < int(std::size(kPoses)); ++i)
        if (!make(kPoses[i], XR_ACTION_TYPE_POSE_INPUT, poseActions_[i / kPoseCount][i % kPoseCount])) return false;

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
    if (!ok(xrAttachSessionActionSets(session, &info), "xrAttachSessionActionSets")) return false;
    for (int hand = 0; hand < HandPoses::kHandCount; ++hand)
        for (int kind = 0; kind < kPoseCount; ++kind) {
            XrActionSpaceCreateInfo space{XR_TYPE_ACTION_SPACE_CREATE_INFO};
            space.action = poseActions_[hand][kind];
            space.poseInActionSpace.orientation.w = 1;
            if (!ok(xrCreateActionSpace(session, &space, &poseSpaces_[hand][kind]), "xrCreateActionSpace"))
                return false;
        }

    return true;
}

void Controllers::detach() {
    for (auto& hand : poseSpaces_)
        for (XrSpace& space : hand) {
            if (space) xrDestroySpace(space);
            space = XR_NULL_HANDLE;
        }
}

HandPoses HandPoses::after(f32 seconds) const {
    HandPoses later = *this;
    for (int hand = 0; hand < kHandCount; ++hand) {
        if (!moving[hand]) continue;
        const f32 speed = std::sqrt(Gear::dot(angular[hand], angular[hand]));
        const f32 half = 0.5f * speed * seconds;
        Pose turn;
        if (speed > 1e-4f) {
            const Gear::Vec3 axis = angular[hand] * (std::sin(half) / speed);
            turn.orientation[0] = axis.x;
            turn.orientation[1] = axis.y;
            turn.orientation[2] = axis.z;
            turn.orientation[3] = std::cos(half);
        }

        later.grip[hand].position = grip[hand].position + linear[hand] * seconds;
        later.aim[hand].position = later.grip[hand].position + turned(turn, aim[hand].position - grip[hand].position);
        for (Pose* pose : {&later.grip[hand], &later.aim[hand]}) {
            const f32 *a = turn.orientation,
                      b[4] = {pose->orientation[0], pose->orientation[1], pose->orientation[2], pose->orientation[3]};
            pose->orientation[0] = a[3] * b[0] + a[0] * b[3] + a[1] * b[2] - a[2] * b[1];
            pose->orientation[1] = a[3] * b[1] - a[0] * b[2] + a[1] * b[3] + a[2] * b[0];
            pose->orientation[2] = a[3] * b[2] + a[0] * b[1] - a[1] * b[0] + a[2] * b[3];
            pose->orientation[3] = a[3] * b[3] - a[0] * b[0] - a[1] * b[1] - a[2] * b[2];
        }
    }

    return later;
}

HandPoses Controllers::poses(XrSpace space, XrTime time) const {
    constexpr XrSpaceLocationFlags kNeeded =
        XR_SPACE_LOCATION_ORIENTATION_VALID_BIT | XR_SPACE_LOCATION_POSITION_VALID_BIT;
    constexpr XrSpaceVelocityFlags kMeasured = XR_SPACE_VELOCITY_LINEAR_VALID_BIT | XR_SPACE_VELOCITY_ANGULAR_VALID_BIT;
    HandPoses poses;
    poses.time = f64(time) * 1e-9;
    for (int hand = 0; hand < HandPoses::kHandCount; ++hand) {
        const auto locate = [&](PoseKind kind, Pose& pose) {
            XrSpaceVelocity velocity{XR_TYPE_SPACE_VELOCITY};
            XrSpaceLocation location{XR_TYPE_SPACE_LOCATION};
            location.next = &velocity;
            if (!poseSpaces_[hand][kind] || XR_FAILED(xrLocateSpace(poseSpaces_[hand][kind], space, time, &location)) ||
                (location.locationFlags & kNeeded) != kNeeded)
                return false;
            const XrPosef& at = location.pose;
            pose.position = {at.position.x, at.position.y, at.position.z};
            pose.orientation[0] = at.orientation.x;
            pose.orientation[1] = at.orientation.y;
            pose.orientation[2] = at.orientation.z;
            pose.orientation[3] = at.orientation.w;
            if (kind == kGrip) {
                poses.moving[hand] = (velocity.velocityFlags & kMeasured) == kMeasured;
                poses.linear[hand] = {velocity.linearVelocity.x, velocity.linearVelocity.y, velocity.linearVelocity.z};
                poses.angular[hand] = {velocity.angularVelocity.x, velocity.angularVelocity.y,
                                       velocity.angularVelocity.z};
            }

            return true;
        };
        poses.valid[hand] = locate(kAim, poses.aim[hand]) && locate(kGrip, poses.grip[hand]);
    }

    return poses;
}

void Controllers::run(bool clicked, XrVector2f& move, ::io::XInputPad& pad) {
    const f32 length = std::sqrt(move.x * move.x + move.y * move.y);
    if (move.y < kRunStickKept)
        running_ = false;
    else if (clicked && move.y > kRunStick)
        running_ = true;
    if (!running_) return;

    // The game runs on a full stick only
    move.x /= length;
    move.y /= length;
    pad.buttons |= kPadLeftClick;
}

::io::XInputPad PadMap::pad(const ControllerState& state, bool menu, bool padEdge) {
    ::io::XInputPad pad = state.pad;
    if (!state.rightGrip)
        grip_ = 0;
    else if (!grip_)
        grip_ = menu ? kPadRB : padEdge ? kPadLB : kPadBack;
    // RB in play is the U-turn, and LB in a menu turns its page
    if (grip_ != (menu ? kPadLB : kPadRB)) pad.buttons |= grip_;

    if (state.leftGrip != leftGrip_) leftGripPages_ = state.leftGrip && menu;
    leftGrip_ = state.leftGrip;
    if (menu ? leftGripPages_ : state.leftTrigger) pad.buttons |= kPadLB;

    const bool sideways = std::fabs(state.rightX) > std::fabs(state.rightY);
    if (!sideways && state.rightY > kStickAsButton) pad.buttons |= kPadUp;
    if (!sideways && state.rightY < -kStickAsButton) pad.buttons |= kPadDown;
    if (!menu) {
        pad.leftTrigger = 0;
        return pad;
    }

    if (sideways && state.rightX > kStickAsButton) pad.buttons |= kPadRight;
    if (sideways && state.rightX < -kStickAsButton) pad.buttons |= kPadLeft;
    pad.thumbRX = stickValue(state.rightX);
    pad.thumbRY = stickValue(state.rightY);
    return pad;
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

    XrVector2f move = stick(kLeftStick);
    const XrVector2f turn = stick(kRightStick);
    ::io::XInputPad& pad = state.pad;
    if (!pad.connected) return state;

    pad.packet = ++packet_;
    run(button(kLeftClick), move, pad);
    pad.thumbLX = stickValue(move.x);
    pad.thumbLY = stickValue(move.y);
    pad.leftTrigger = triggerValue(axis(kLeftTrigger));
    pad.rightTrigger = triggerValue(axis(kRightTrigger));
    state.rightX = turn.x;
    state.rightY = turn.y;

    const auto set = [&pad](bool held, u16 mask) {
        if (held) pad.buttons |= mask;
    };
    set(button(kA), kPadA);
    set(button(kB), kPadB);
    set(button(kX), kPadX);
    set(button(kY), kPadY);
    set(button(kRightClick), kPadRightClick);
    state.rightGrip = axis(kRightGrip) > kPressed;
    state.leftGrip = axis(kLeftGrip) > kPressed;
    state.leftTrigger = axis(kLeftTrigger) > kPressed;
    set(button(kMenu), kPadStart);
    return state;
}

}  // namespace Host::VR
