#pragma once

#include "Rabbids/Player/PlayableActor/HandArms.h"
#include "Rabbids/Player/PlayableActor/PlayableActor.h"

// PlayableActor::HandsHeld: the player's hands of a frame (ZD_VR builds, docs/after-finishing/vr.md). Ours, not the game's.
#ifdef ZD_VR

namespace Rabbids {

// In the world
struct PlayableActor::HandsHeld {
    Gear::Mat4 head, grip;  // the right one's
    Gear::Mat4 leftAim;
    Gear::Vec3 at[kHandSides];  // the middles of the fists
    Gear::Mat4 bone[kHandSides];  // the arms' hands
    bool leftTracked = false;
    bool leftHolds = false, leftCloses = false;  // closed, and just now
    f32 muzzle = 0;  // how far ahead a gun's is, in its axes
    bool fingersAim = false;  // the left one's are the aiming animation's
    bool arms = true;  // the arms go to the hands
    Gear::Vec3 fingertip;  // the right index's, pointing
    bool rightAtPad = false;  // by the free edge of the pad in the left hand
    bool rightOnPad = false;  // on it, the scanner not up yet
    bool rightLeaves = false;  // off it, the scanner not down yet
};

}  // namespace Rabbids

#endif
