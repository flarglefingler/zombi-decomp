#pragma once

#include "Abi/Input.h"
#include "Gear/Types.h"
#include "VR/EyeCamera.h"

// HeadAim: the head aims the player, and the right stick turns the view in steps (docs/after-finishing/vr.md). Ours, not the
// game's. The view follows the head alone; the player's sight is brought to it with the game's own mouse look, so the torch,
// the shots and the interactions go through the game's code. Angles are radians: yaw to the left and pitch up are positive.
namespace Host::VR {

// The head in the headset's space, its yaw from the origin's (HeadOrigin)
struct HeadLook {
    bool valid = false;
    u32 origin = 0;  // changes when the origin is set again
    f32 yaw = 0;
    f32 pitch = 0;
};

// Where the game looks after its last frame
struct GameLook {
    ::io::HandUse handUse = ::io::HandUse::Free;
    bool player = false;     // there is a player to aim
    bool looks = false;      // the player takes the look input: not in a vault, on a ladder or in a menu
    bool cinematic = false;  // the game moves the camera by itself
    bool menu = false;       // the buttons are a menu's
    f32 yaw = 0;          // the player's sight
    f32 pitch = 0;
    f32 cameraYaw = 0;  // the view's camera: the player's, or a cinematic's
    f32 cameraPitch = 0;
};

struct MouseMove {
    f32 x = 0;  // the game's mouse counts: x right, y down
    f32 y = 0;
};

class HeadAim {
public:
    // Once a game frame, before it: the mouse move that brings the player's sight to the head's. `turnStick` is the right
    // stick's x, -1 to 1
    MouseMove update(const HeadLook& head, const GameLook& game, f32 turnStick, f32 dt);

    // The game direction that the headset's origin looks along: without a player it is the menu camera's
    ViewHeading heading() const { return {heading_, tilt_}; }

    // The largest angle between the head and the player's sight since the last call
    f32 largestErrorTake();

private:
    // One axis of the mouse look: how far the game turns for what is asked (its sensitivity and inversion options)
    struct Axis {
        f32 response = 1;
        bool known = false;
        f32 asked = 0;
        f32 last = 0;
        f32 measured = 0;
        f32 measuredAsk = 0;
        int agreed = 0;  // measurements in a row, each of another ask, that say the same

        void measure(f32 now, bool inverts);
        f32 ask(f32 error);
    };

    void turnStep(f32 turnStick);
    void followCamera(const GameLook& game, f32 wantedYaw, f32 dt);

    static constexpr int kAsksKept = 8;

    bool started_ = false;
    u32 origin_ = 0;
    f32 heading_ = 0;
    f32 tilt_ = 0;
    bool stickArmed_ = true;
    bool cinematic_ = false;
    Axis yaw_, pitch_;
    f32 asks_[kAsksKept] = {};  // the yaw asked for in the last frames: a camera may show it later
    int askNext_ = 0;
    f32 cameraLast_ = 0;
    f32 apartFor_ = 0;  // seconds the camera has been away from the head's direction
    f32 largestError_ = 0;
};

}  // namespace Host::VR
