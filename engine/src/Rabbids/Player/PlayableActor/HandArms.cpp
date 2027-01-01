#include "Rabbids/Player/PlayableActor/HandArms.h"

#include <algorithm>
#include <cmath>

#include "Abi/AiFunctionTable.h"
#include "Rabbids/Library/Library.h"
#include "Rabbids/Puppet/HumanPuppet.h"
#include "Rabbids/Weapons/Weapon_Entity/Weapon_Entity.h"

// HandArms (ZD_VR builds): the sampling of the arms' actions and the two-bone arms. The bones' places and axes are the
// survivors' skeleton's at bind (Puppet_HM_First's): X along the limb, a hand's -Y to the thumb, its palm on +Z (right)
// or -Z (left).
#ifdef ZD_VR

namespace Rabbids {
namespace {

constexpr u32 kSpine2 = 0x1630ABF4, kNeck = 0x8023796D;

constexpr int kFingers = 5, kFingerJoints = 3;

struct ArmBones {
    u32 shoulder, arm, armRoll, foreArm, foreArmRoll, hand, prop;
    u32 fingers[kFingers * kFingerJoints];  // index, middle, ring, little finger, thumb
};

constexpr ArmBones kArms[kHandSides] = {
    {0x2D4660A8,
     0xEB830ADA,
     0xED8FB1A3,
     0x89B93A80,
     0xEB4165F8,
     0xB675F36C,
     0xFA3E2E67,
     {0x1E679ED0, 0x876ECF6A, 0xF069FFFC, 0x911FBACF, 0x0816EB75, 0x7F11DBE3, 0xD34048CF, 0x4A491975, 0x3D4E29E3,
      0xF4A6EDBC, 0x6DAFBC06, 0x1AA88C90, 0x78F4E1AC, 0xE1FDB016, 0x96FA8080}},
    {0xF60647E5,
     0x6BB3F727,
     0x16612A89,
     0x7257A1AA,
     0x3F1A8845,
     0x75F94D30,
     0x9820BF06,
     {0xFEBAC1B3, 0x67B39009, 0x10B4A09F, 0x45445772, 0xDC4D06C8, 0xAB4A365E, 0xDBF635C5, 0x42FF647F, 0x35F854E9,
      0x147BB2DF, 0x8D72E365, 0xFA75D3F3, 0x9829BECF, 0x0120EF75, 0x7627DFE3}},
};

// The arms' actions (docs/gameplay/firearms.md 3.4)
constexpr i32 kWeaponWait = 39, kIronSightWait = 42;

// Metres, from the skeleton at bind
constexpr f32 kUpperArm = 0.2914f, kForeArm = 0.2837f, kRollAlong = 0.25f;
constexpr f32 kCollarOut = 0.0415f, kCollarLength = 0.1356f, kCollarDown = 0.021f;  // from the neck's foot
constexpr f32 kSpine2Down = 0.2233f, kSpine2Ahead = 0.0115f;
constexpr f32 kEyeAhead = 0.107f, kEyeUp = 0.144f;  // from the neck's foot, turning with the head
constexpr f32 kPalmAlong = 0.07f, kPalmOut = 0.035f;  // from the wrist to the middle of what the fist holds

constexpr f32 kShoulderReach = 0.1f;  // how far a shoulder follows a hand out of reach; past it the arm lengthens
constexpr f32 kStraight = 0.995f;     // of the arm's length, which keeps a trace of the elbow
constexpr f32 kFolded = 0.08f;        // the least from the shoulder to the wrist
constexpr f32 kHandsTurn = 0.6f;      // how much the hands turn the chest, next to the head
constexpr f32 kForeArmTwist = 0.3f, kRollTwist = 0.8f;  // of the hand's turn, along the forearm

// A hand's fingers, the index to the thumb: the first joint in the left hand's axes (the right hand's have the other Z), and
// the bends of the three joints
struct FingerPose {
    Gear::Vec3 along, side;
    f32 bend[kFingerJoints];  // degrees
};

// At rest: the skeleton's at bind, bent a little more, as a hand hangs [I]
constexpr FingerPose kFingersRest[kFingers] = {
    {{0.97f, -0.11f, -0.21f}, {-0.19f, 0.09f, -0.98f}, {8, 24, 18}},
    {{0.97f, -0.02f, -0.26f}, {-0.25f, 0.04f, -0.97f}, {12, 28, 18}},
    {{0.95f, 0.05f, -0.31f}, {-0.30f, -0.01f, -0.96f}, {15, 30, 18}},
    {{0.94f, 0.14f, -0.33f}, {-0.30f, -0.09f, -0.95f}, {17, 30, 18}},
    {{0.68f, -0.69f, -0.29f}, {0.66f, 0.72f, -0.18f}, {4, 20, 10}},
};

// The index out and the others closed [I]
constexpr FingerPose kFingersPoint[kFingers] = {
    {{0.995f, -0.08f, -0.05f}, {-0.05f, 0.05f, -0.997f}, {0, 5, 4}},
    {{0.97f, -0.02f, -0.26f}, {-0.25f, 0.04f, -0.97f}, {55, 85, 45}},
    {{0.95f, 0.05f, -0.31f}, {-0.30f, -0.01f, -0.96f}, {58, 85, 45}},
    {{0.94f, 0.14f, -0.33f}, {-0.30f, -0.09f, -0.95f}, {60, 85, 45}},
    {{0.68f, -0.55f, -0.48f}, {0.56f, 0.82f, -0.15f}, {10, 35, 40}},
};
constexpr f32 kFingertip = 0.024f;  // metres past the last joint

// On the scanner: the third-person body's in its action 351, the only one that holds the pad (measured in a run without a
// headset; the first-person arms' has no place for it). Then the right hand on the pad, in the aim's axes
constexpr FingerPose kFingersPad[kFingers] = {
    {{0.479f, -0.282f, -0.831f}, {-0.859f, 0.046f, -0.510f}, {0, 115, -9}},
    {{0.138f, -0.019f, -0.990f}, {-0.987f, 0.085f, -0.139f}, {0, 92, -6.5f}},
    {{-0.142f, -0.017f, -0.990f}, {-0.972f, -0.186f, 0.143f}, {0, 72, -10}},
    {{-0.022f, -0.018f, -1.0f}, {-0.936f, -0.351f, 0.027f}, {0, 84, -5.5f}},
    {{0.778f, -0.627f, 0.029f}, {0.563f, 0.677f, -0.474f}, {0, 0, -15.6f}},
};
constexpr Gear::Vec3 kPadHandAlong{0.410f, 0.689f, 0.598f}, kPadHandSide{0.573f, 0.315f, -0.757f};

constexpr f32 kDegrees = 3.14159265f / 180.0f;

i64 key(u32 hash) { return i64(i32(hash)); }

Gear::Vec3 unit(Gear::Vec3 value, Gear::Vec3 otherwise) {
    const f32 length = std::sqrt(Gear::dot(value, value));
    return length > 1e-5f ? value * (1.0f / length) : otherwise;
}

Gear::Vec3 across(Gear::Vec3 value, Gear::Vec3 axis) { return value - axis * Gear::dot(value, axis); }

Gear::Vec3 turned(Gear::Vec3 value, Gear::Vec3 axis, f32 angle) {
    const f32 c = std::cos(angle), s = std::sin(angle);
    return value * c + Gear::cross(axis, value) * s + axis * (Gear::dot(axis, value) * (1 - c));
}

Gear::Mat4 frameOf(Gear::Vec3 x, Gear::Vec3 y, Gear::Vec3 place) {
    Gear::Mat4 frame;
    axisSet(frame, kAxisRight, x);
    axisSet(frame, kAxisAhead, y);
    axisSet(frame, kAxisUp, Gear::cross(x, y));
    axisSet(frame, kAxisPlace, place);
    return frame;
}

// A bone of an action at its start, against its parent; the skeleton's own where the action has none
Gear::Mat4 sampled(const HumanPuppet& arms, i32 action, u32 bone) {
    Gear::Mat4 local;
    g_AIFunctionTable->SKL_LocalGet(arms.skeleton(), key(bone), &local);
    g_AIFunctionTable->ACT_ActionItemBonePosGet(arms.actions().kit(), action, 0, 0, key(bone), &local);
    return local;
}

struct Chest {
    Gear::Vec3 right, ahead, neck;
};

Chest chestUnder(const Gear::Mat4& head, const Gear::Mat4 (&hands)[kHandSides]) {
    // Looking straight down or up, the head's own up is what points ahead or back
    const Gear::Vec3 ahead = axisOf(head, kAxisAhead), up = axisOf(head, kAxisUp);
    Gear::Vec3 facing = ahead - up * ahead.z;
    facing.z = 0;
    facing = unit(facing, {0, 1, 0});

    Chest chest;
    chest.neck = axisOf(head, kAxisPlace) - ahead * kEyeAhead - up * kEyeUp;
    Gear::Vec3 reach =
        (axisOf(hands[kLeftHand], kAxisPlace) + axisOf(hands[kRightHand], kAxisPlace)) * 0.5f - chest.neck;
    reach.z = 0;
    chest.ahead = unit(facing + reach * kHandsTurn, facing);
    chest.right = {chest.ahead.y, -chest.ahead.x, 0};
    return chest;
}

void armPose(MDF* skeleton, HandSide side, const Chest& chest, const Gear::Mat4& hand) {
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    const ArmBones& bones = kArms[side];
    const Gear::Vec3 up{0, 0, 1};
    const Gear::Vec3 out = chest.right * (side == kLeftHand ? -1.0f : 1.0f);
    const Gear::Vec3 collar = chest.neck + out * kCollarOut - up * kCollarDown;
    const Gear::Vec3 wrist = axisOf(hand, kAxisPlace);

    // The shoulder, a little toward a hand out of reach
    Gear::Vec3 shoulder = collar + out * kCollarLength;
    Gear::Vec3 toWrist = unit(wrist - shoulder, chest.ahead);
    f32 distance = Gear::dot(wrist - shoulder, toWrist);
    const f32 length = (kUpperArm + kForeArm) * kStraight;
    if (distance > length) {
        const f32 moved = std::min(distance - length, kShoulderReach);
        shoulder = shoulder + toWrist * moved;
        distance -= moved;
    }

    const f32 stretch = std::max(1.0f, distance / length);
    const f32 upper = kUpperArm * stretch, fore = kForeArm * stretch;
    const Gear::Vec3 collarAlong = unit(shoulder - collar, out);
    const Gear::Mat4 collarBone = frameOf(collarAlong, unit(across(chest.ahead * -1.0f, collarAlong), up), collar);
    ai.SKL_GlobalSet(skeleton, key(bones.shoulder), &collarBone);

    // The elbow
    const f32 span = std::max(distance, kFolded);
    const f32 cosine = std::clamp((upper * upper + span * span - fore * fore) / (2 * upper * span), -1.0f, 1.0f);
    const Gear::Vec3 bend =
        unit(across(up * -0.8f + out * 0.5f - chest.ahead * 0.35f, toWrist), unit(across(out, toWrist), chest.right));
    const Gear::Vec3 elbow = shoulder + toWrist * (upper * cosine) + bend * (upper * std::sqrt(1 - cosine * cosine));

    const Gear::Vec3 armAlong = unit(elbow - shoulder, toWrist);
    const Gear::Vec3 armSide = unit(across(bend, armAlong), chest.right);
    const Gear::Mat4 arm = frameOf(armAlong, armSide, shoulder);
    Gear::Mat4 armRoll = arm;
    axisSet(armRoll, kAxisPlace, shoulder + armAlong * (kRollAlong * stretch));

    // The forearm bends about the same axis, and takes a part of the hand's turn along its length
    const Gear::Vec3 hinge = axisOf(arm, kAxisUp);
    const Gear::Vec3 foreAlong = unit(wrist - elbow, toWrist);
    const Gear::Vec3 foreSide = Gear::cross(hinge, foreAlong);
    const Gear::Vec3 handSide = across(axisOf(hand, kAxisAhead), foreAlong);
    const f32 twist = std::atan2(Gear::dot(Gear::cross(foreSide, handSide), foreAlong), Gear::dot(foreSide, handSide));
    const Gear::Mat4 foreArm = frameOf(foreAlong, turned(foreSide, foreAlong, twist * kForeArmTwist), elbow);
    const Gear::Mat4 foreArmRoll =
        frameOf(foreAlong, turned(foreSide, foreAlong, twist * kRollTwist), elbow + foreAlong * (kRollAlong * stretch));

    ai.SKL_GlobalSet(skeleton, key(bones.arm), &arm);
    ai.SKL_GlobalSet(skeleton, key(bones.armRoll), &armRoll);
    ai.SKL_GlobalSet(skeleton, key(bones.foreArm), &foreArm);
    ai.SKL_GlobalSet(skeleton, key(bones.foreArmRoll), &foreArmRoll);
    ai.SKL_GlobalSet(skeleton, key(bones.hand), &hand);
}

void fingersSet(const HumanPuppet& arms, HandSide side, const FingerPose (&fingers)[kFingers]) {
    if (!arms.skeleton()) return;
    const f32 mirror = side == kLeftHand ? 1.0f : -1.0f;
    for (int finger = 0; finger < kFingers; ++finger) {
        const FingerPose& pose = fingers[finger];
        for (int joint = 0; joint < kFingerJoints; ++joint) {
            const u32 bone = kArms[side].fingers[finger * kFingerJoints + joint];
            Gear::Mat4 local;
            g_AIFunctionTable->SKL_LocalGet(arms.skeleton(), key(bone), &local);
            Gear::Vec3 along{1, 0, 0}, across{0, 1, 0};
            if (joint == 0) {
                along = Gear::normalize({pose.along.x, pose.along.y, pose.along.z * mirror});
                across = Gear::normalize({pose.side.x, pose.side.y, pose.side.z * mirror});
            }

            // Each bends about its own Z, toward its Y
            const f32 c = std::cos(pose.bend[joint] * kDegrees), s = std::sin(pose.bend[joint] * kDegrees);
            local = frameOf(along * c + across * s, across * c - along * s, axisOf(local, kAxisPlace));
            g_AIFunctionTable->SKL_LocalSet(arms.skeleton(), key(bone), &local);
        }
    }
}

}  // namespace

Gear::Vec3 axisOf(const Gear::Mat4& matrix, HandAxis axis) {
    return {matrix.m[axis * 4], matrix.m[axis * 4 + 1], matrix.m[axis * 4 + 2]};
}

void axisSet(Gear::Mat4& matrix, HandAxis axis, Gear::Vec3 value) {
    matrix.m[axis * 4] = value.x;
    matrix.m[axis * 4 + 1] = value.y;
    matrix.m[axis * 4 + 2] = value.z;
}

Gear::Mat4 turnedToward(const Gear::Mat4& matrix, Gear::Vec3 about, Gear::Vec3 from, Gear::Vec3 to, f32 part) {
    const Gear::Vec3 a = unit(from, {}), b = unit(to, {});
    const Gear::Vec3 normal = Gear::cross(a, b);
    const f32 sine = std::sqrt(Gear::dot(normal, normal));
    if (sine < 1e-5f) return matrix;
    const Gear::Vec3 axis = normal * (1 / sine);
    const f32 angle = std::atan2(sine, Gear::dot(a, b)) * part;
    Gear::Mat4 result = matrix;
    for (const HandAxis row : {kAxisRight, kAxisAhead, kAxisUp})
        axisSet(result, row, turned(axisOf(matrix, row), axis, angle));
    axisSet(result, kAxisPlace, about + turned(axisOf(matrix, kAxisPlace) - about, axis, angle));
    return result;
}

WeaponHold HandArms::holdOf(const HumanPuppet& arms, const Weapon_Entity& weapon, bool aimed) {
    WeaponHold hold;
    const i32 attach = weapon.attachIndex();
    const i32 action = aimed ? kIronSightWait : kWeaponWait;
    MDF* kit = arms.actions().kit();
    if (!arms.skeleton() || !kit || attach < 0 || attach >= kHandSides ||
        !g_AIFunctionTable->ACT_ActionExists(kit, action))
        return hold;

    // Against Spine2, which carries both arms
    const auto handOf = [&](const ArmBones& bones) {
        return sampled(arms, action, bones.shoulder) * sampled(arms, action, bones.arm) *
               sampled(arms, action, bones.foreArm) * sampled(arms, action, bones.hand);
    };
    const Gear::Mat4 hands[kHandSides] = {handOf(kArms[kLeftHand]), handOf(kArms[kRightHand])};
    const Gear::Mat4 toWeapon = (hands[attach] * sampled(arms, action, kArms[attach].prop)).inverse();
    for (int side = 0; side < kHandSides; ++side) hold.hand[side] = toWeapon * hands[side];
    hold.valid = true;
    return hold;
}

Gear::Mat4 HandArms::handOnGrip(HandSide side, const Gear::Mat4& grip) {
    Gear::Mat4 hand = frameOf(axisOf(grip, kAxisUp) * -1.0f, axisOf(grip, kAxisAhead) * -1.0f, {});
    axisSet(hand, kAxisPlace, axisOf(grip, kAxisPlace) - palmOf(side, hand));
    return hand;
}

Gear::Vec3 HandArms::palmOf(HandSide side, const Gear::Mat4& hand) {
    return axisOf(hand, kAxisPlace) + axisOf(hand, kAxisRight) * kPalmAlong +
           axisOf(hand, kAxisUp) * (side == kLeftHand ? -kPalmOut : kPalmOut);
}

Gear::Mat4 HandArms::handPointing(const Gear::Mat4& grip, const Gear::Mat4& aim) {
    const Gear::Vec3 along = axisOf(aim, kAxisAhead);
    Gear::Mat4 hand = frameOf(along, unit(across(axisOf(grip, kAxisAhead) * -1.0f, along), axisOf(aim, kAxisUp)), {});
    axisSet(hand, kAxisPlace, axisOf(grip, kAxisPlace) - palmOf(kRightHand, hand));
    return hand;
}

Gear::Vec3 HandArms::fingertip(const HumanPuppet& arms, const Gear::Mat4& hand) {
    // The finger straight, as fingersPoint has it
    const auto offset = [&](int joint) {
        Gear::Mat4 local;
        g_AIFunctionTable->SKL_LocalGet(arms.skeleton(), key(kArms[kRightHand].fingers[joint]), &local);
        return axisOf(local, kAxisPlace);
    };
    const Gear::Vec3 second = offset(1), third = offset(2);
    const Gear::Vec3 along = kFingersPoint[0].along;
    const f32 length = std::sqrt(Gear::dot(second, second)) + std::sqrt(Gear::dot(third, third)) + kFingertip;
    return hand.transformPoint(offset(0) + Gear::normalize({along.x, along.y, -along.z}) * length);
}

Gear::Mat4 HandArms::handOnPad(const Gear::Mat4& edge) {
    const auto inWorld = [&](Gear::Vec3 value) {
        return axisOf(edge, kAxisRight) * value.x + axisOf(edge, kAxisAhead) * value.y +
               axisOf(edge, kAxisUp) * value.z;
    };
    const Gear::Vec3 along = Gear::normalize(inWorld(kPadHandAlong));
    Gear::Mat4 hand = frameOf(along, unit(across(inWorld(kPadHandSide), along), axisOf(edge, kAxisUp) * -1.0f), {});
    axisSet(hand, kAxisPlace, axisOf(edge, kAxisPlace) - palmOf(kRightHand, hand));
    return hand;
}

Gear::Mat4 HandArms::eased(const Gear::Mat4& offset, f32 kept) {
    const Gear::Mat4 none;
    const auto row = [&](HandAxis axis) { return axisOf(none, axis) * (1 - kept) + axisOf(offset, axis) * kept; };
    const Gear::Vec3 right = unit(row(kAxisRight), {1, 0, 0});
    const Gear::Vec3 up = unit(Gear::cross(right, row(kAxisAhead)), {0, 0, 1});
    Gear::Mat4 result;
    axisSet(result, kAxisRight, right);
    axisSet(result, kAxisAhead, Gear::cross(up, right));
    axisSet(result, kAxisUp, up);
    axisSet(result, kAxisPlace, axisOf(offset, kAxisPlace) * kept);
    return result;
}

Gear::Mat4 HandArms::padHand(HandSide side, const Gear::Mat4& pad, Gear::Vec3 grip) {
    // The left one is the right one across the pad's middle
    const Gear::Vec3 right = axisOf(pad, kAxisRight);
    const f32 across = side == kLeftHand ? 2 * Gear::dot(axisOf(pad, kAxisPlace) - grip, right) : 0;
    Gear::Mat4 edge = pad;
    axisSet(edge, kAxisPlace, grip + right * across);
    const Gear::Mat4 hand = handOnPad(edge);
    return side == kLeftHand ? mirrored(hand, pad) : hand;
}

Gear::Mat4 HandArms::mirrored(const Gear::Mat4& hand, const Gear::Mat4& middle) {
    const Gear::Vec3 normal = axisOf(middle, kAxisRight);
    const auto over = [&](Gear::Vec3 value) { return value - normal * (2 * Gear::dot(value, normal)); };
    const Gear::Vec3 place = axisOf(middle, kAxisPlace);
    // The bones' Z changes side with the palm (frameOf's cross product)
    return frameOf(over(axisOf(hand, kAxisRight)), over(axisOf(hand, kAxisAhead)),
                   place + over(axisOf(hand, kAxisPlace) - place));
}

void HandArms::pose(const HumanPuppet& arms, const Gear::Mat4& head, const Gear::Mat4 (&hands)[kHandSides]) {
    MDF* skeleton = arms.skeleton();
    if (!skeleton) return;
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    const Chest chest = chestUnder(head, hands);
    const Gear::Vec3 up{0, 0, 1};

    // The chest under the shoulders, without the neck: the camera's bone stays the game's
    Gear::Mat4 neck;
    ai.SKL_GlobalGet(skeleton, key(kNeck), &neck);
    const Gear::Mat4 spine = frameOf(up, chest.ahead, chest.neck - up * kSpine2Down + chest.ahead * kSpine2Ahead);
    ai.SKL_GlobalSet(skeleton, key(kSpine2), &spine);
    ai.SKL_GlobalSet(skeleton, key(kNeck), &neck);
    armPose(skeleton, kLeftHand, chest, hands[kLeftHand]);
    armPose(skeleton, kRightHand, chest, hands[kRightHand]);
}

void HandArms::fingersAim(const HumanPuppet& arms, HandSide side) {
    if (!arms.skeleton() || !arms.actions().kit()) return;
    for (const u32 bone : kArms[side].fingers) {
        const Gear::Mat4 local = sampled(arms, kIronSightWait, bone);
        g_AIFunctionTable->SKL_LocalSet(arms.skeleton(), key(bone), &local);
    }
}

void HandArms::fingersPad(const HumanPuppet& arms, HandSide side) { fingersSet(arms, side, kFingersPad); }

void HandArms::fingersPoint(const HumanPuppet& arms, HandSide side) { fingersSet(arms, side, kFingersPoint); }

void HandArms::fingersRest(const HumanPuppet& arms, HandSide side) { fingersSet(arms, side, kFingersRest); }

}  // namespace Rabbids

#endif
