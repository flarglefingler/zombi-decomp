#pragma once

#include <openxr/openxr.h>

#include "Abi/Input.h"
#include "VR/EyeCamera.h"

// Controllers: the headset's two controllers read through OpenXR as one Xbox pad, whose table the game has
// (docs/player.md, The pad; the mapping is in docs/after-finishing/vr.md). Ours, not the game's.
namespace Host::VR {

// Where the two controllers are, in the headset's space
struct HandPoses {
    enum Hand { kLeft, kRight, kHandCount };
    bool valid[kHandCount] = {};
    Pose aim[kHandCount];   // looks where the controller points
    Pose grip[kHandCount];  // in the middle of the handle
    f64 time = 0;           // seconds on the headset's clock

    // The grips' motion as their sensors have it, when the runtime gives it: metres and radians a second
    bool moving[kHandCount] = {};
    Gear::Vec3 linear[kHandCount], angular[kHandCount];

    // Where they will be so many seconds later, by that motion
    HandPoses after(f32 seconds) const;
};

struct ControllerState {
    ::io::XInputPad pad;  // connected while a controller is tracked
    f32 rightX = 0;       // the right stick, whose use depends on the game's state (PadMap)
    f32 rightY = 0;
    bool rightGrip = false;
    bool leftGrip = false;  // in play the left hand's hold (PadMap)
    bool leftTrigger = false;
};

// The pad the game gets. In play the right stick up and down is the D-pad's (its x turns the view, HeadAim), the right grip
// is Back (the inventory), or LB when it closes at the edge of the pad in the left hand, the left trigger is LB (the scanner) and the left grip is the left hand's hold, not the pad's; in
// a menu they are the right stick with the whole D-pad, RB, LT and LB
class PadMap {
public:
    ::io::XInputPad pad(const ControllerState& state, bool menu, bool padEdge);

private:
    u16 grip_ =
        0;  // the right grip's button, chosen as it goes down: the press that opens the bag must not turn its page
    bool leftGrip_ = false, leftGripPages_ = false;  // the left one's too: down, and as LB since then
};

class Controllers {
public:
    // The actions and their bindings, once per instance; then the session's
    bool create(XrInstance instance);
    bool attach(XrSession session);

    // Once a frame, on the session's thread
    ControllerState read(XrSession session);

    // After `read`: the poses in `space` at `time`
    HandPoses poses(XrSpace space, XrTime time) const;
    void detach();  // before the session ends

private:
    enum Button { kA, kB, kX, kY, kLeftClick, kRightClick, kMenu, kButtonCount };
    enum Axis { kLeftTrigger, kRightTrigger, kLeftGrip, kRightGrip, kAxisCount };
    enum Stick { kLeftStick, kRightStick, kStickCount };

    XrActionSet set_ = XR_NULL_HANDLE;
    XrAction buttons_[kButtonCount] = {};
    XrAction axes_[kAxisCount] = {};
    XrAction sticks_[kStickCount] = {};
    enum PoseKind { kAim, kGrip, kPoseCount };
    XrAction poseActions_[HandPoses::kHandCount][kPoseCount] = {};
    XrSpace poseSpaces_[HandPoses::kHandCount][kPoseCount] = {};
    u32 packet_ = 0;

    // The run: a click of the left stick starts it, and it lasts while the stick is held forward (the game's is a held button)
    void run(bool clicked, XrVector2f& move, ::io::XInputPad& pad);
    bool running_ = false;
};

}  // namespace Host::VR
