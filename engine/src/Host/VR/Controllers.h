#pragma once

#include <openxr/openxr.h>

#include "Abi/Input.h"

// Controllers: the headset's two controllers read through OpenXR as one Xbox pad, whose table the game has
// (docs/player.md, The pad; the mapping is in docs/after-finishing/vr.md). Ours, not the game's.
namespace Host::VR {

struct ControllerState {
    ::io::XInputPad pad;  // connected while a controller is tracked
    f32 rightX = 0;       // the right stick, whose use depends on the game's state (PadMap)
    f32 rightY = 0;
    bool rightGrip = false;
};

// The pad the game gets. In play the right stick up and down is the D-pad's (its x turns the view, HeadAim) and the right
// grip is Back, the inventory; in a menu they are the right stick with the whole D-pad, and RB
class PadMap {
public:
    ::io::XInputPad pad(const ControllerState& state, bool menu);

private:
    u16 grip_ =
        0;  // the right grip's button, chosen as it goes down: the press that opens the bag must not turn its page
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

    XrActionSet set_ = XR_NULL_HANDLE;
    XrAction buttons_[kButtonCount] = {};
    XrAction axes_[kAxisCount] = {};
    XrAction sticks_[kStickCount] = {};
    u32 packet_ = 0;

    // The run: a click of the left stick starts it, and it lasts while the stick is held forward (the game's is a held button)
    void run(bool clicked, XrVector2f& move, ::io::XInputPad& pad);
    bool clickHeld_ = false;
    bool running_ = false;
};

}  // namespace Host::VR
