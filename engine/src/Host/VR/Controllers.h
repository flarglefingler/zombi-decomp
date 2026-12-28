#pragma once

#include <openxr/openxr.h>

#include <chrono>

#include "Abi/Input.h"

// Controllers: the headset's two controllers read through OpenXR as one Xbox pad, whose table the game has
// (docs/player.md, The pad; the mapping is in docs/after-finishing/vr.md). Ours, not the game's.
namespace Host::VR {

struct ControllerState {
    ::io::XInputPad pad;  // connected while a controller is tracked; its right stick stays 0
    f32 turnStick = 0;    // the right stick's x: the view's turn in steps (HeadAim)
    bool turnAround = false;  // the right grip: the view turned round at once, for the game's U-turn (RB)
};

class Controllers {
public:
    // The actions and their bindings, once per instance; then the session's
    bool create(XrInstance instance);
    bool attach(XrSession session);

    // Once a frame, on the session's thread
    ControllerState read(XrSession session);

private:
    enum Button { kA, kB, kX, kY, kLeftClick, kRightClick, kMenu, kButtonCount };
    enum Axis { kLeftTrigger, kRightTrigger, kLeftGrip, kRightGrip, kAxisCount };
    enum Stick { kLeftStick, kRightStick, kStickCount };

    void menuButton(bool held, ::io::XInputPad& pad);

    XrActionSet set_ = XR_NULL_HANDLE;
    XrAction buttons_[kButtonCount] = {};
    XrAction axes_[kAxisCount] = {};
    XrAction sticks_[kStickCount] = {};
    u32 packet_ = 0;

    // The menu button: a short press is Start, a long one Back
    using Clock = std::chrono::steady_clock;
    bool menuHeld_ = false;
    Clock::time_point menuSince_{};
    Clock::time_point startUntil_{};
};

}  // namespace Host::VR
