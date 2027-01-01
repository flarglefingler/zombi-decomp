#pragma once

#include "Gear/Math/Math.h"

// HandArms: the first-person arms on the player's own hands (ZD_VR builds, docs/after-finishing/vr.md). Ours, not the
// game's: how the character holds a weapon, read from its aiming animation, and the arms' bones set from the shoulders,
// under the head, to where the hands are.
#ifdef ZD_VR

namespace Rabbids {

class HumanPuppet;
class Weapon_Entity;

enum HandSide { kLeftHand, kRightHand, kHandSides };

// The axes of a matrix, as the game has them: X right, Y ahead, Z up, and the place
enum HandAxis { kAxisRight, kAxisAhead, kAxisUp, kAxisPlace };
Gear::Vec3 axisOf(const Gear::Mat4& matrix, HandAxis axis);
void axisSet(Gear::Mat4& matrix, HandAxis axis, Gear::Vec3 value);

// `matrix` turned about the point `about` by the shortest turn from the direction `from` to `to`, or by a part of it
Gear::Mat4 turnedToward(const Gear::Mat4& matrix, Gear::Vec3 about, Gear::Vec3 from, Gear::Vec3 to, f32 part = 1);

// The character's hand bones on a weapon, in the weapon's axes
struct WeaponHold {
    bool valid = false;
    Gear::Mat4 hand[kHandSides];
};

class HandArms {
public:
    // From the arms' actions for the weapon in hand: how it is aimed, or how a hand's weapon or a thrown one is carried.
    // Nothing is played
    static WeaponHold holdOf(const HumanPuppet& arms, const Weapon_Entity& weapon, bool aimed);

    // The hand bone of a fist around a controller's handle, and the middle of a hand bone's palm
    static Gear::Mat4 handOnGrip(HandSide side, const Gear::Mat4& grip);
    static Gear::Vec3 palmOf(HandSide side, const Gear::Mat4& hand);

    // The right hand pointing along a controller's aim, and the tip of its index finger
    static Gear::Mat4 handPointing(const Gear::Mat4& grip, const Gear::Mat4& aim);
    static Gear::Vec3 fingertip(const HumanPuppet& arms, const Gear::Mat4& hand);

    // The right hand on the scanner's right edge, its palm at the place of `edge`, whose axes are the scanner's aim
    static Gear::Mat4 handOnPad(const Gear::Mat4& edge);

    // `offset` with so much of it left, the rest of the way to none
    static Gear::Mat4 eased(const Gear::Mat4& offset, f32 kept);

    // Either hand on its edge of the pad, whose middle and axes are `pad`'s, its palm at `grip`
    static Gear::Mat4 padHand(HandSide side, const Gear::Mat4& pad, Gear::Vec3 grip);

    // The hand on the other side of a thing held by both, across the plane of `middle`'s X
    static Gear::Mat4 mirrored(const Gear::Mat4& hand, const Gear::Mat4& middle);

    // The arms' bones from the shoulders to the hands, in the world. The elbows are ours: down, out and a little back
    static void pose(const HumanPuppet& arms, const Gear::Mat4& head, const Gear::Mat4 (&hands)[kHandSides]);

    // The hand's fingers: as in the aiming animation, on the scanner's edge, or an empty hand's, or with the index out
    static void fingersAim(const HumanPuppet& arms, HandSide side);
    static void fingersPad(const HumanPuppet& arms, HandSide side);
    static void fingersRest(const HumanPuppet& arms, HandSide side);
    static void fingersPoint(const HumanPuppet& arms, HandSide side);
};

}  // namespace Rabbids

#endif
