#include "Rabbids/Player/PlayableActor/PlayableActor.h"

#include <algorithm>
#include <cmath>

#include "Abi/AiFunctionTable.h"
#include "Abi/Input.h"
#include "Rabbids/Behaviours/Behaviour.h"
#include "Rabbids/Camera/CAM_PlayableActorCamera.h"
#include "Rabbids/Library/Library.h"
#include "Rabbids/Player/PlayableActor/HandArms.h"
#include "Rabbids/Puppet/HumanPuppet.h"
#include "Rabbids/UserInterface/GamePad/AppAim/APPAim.h"
#include "Rabbids/UserInterface/GamePad/DrcManager/DRCManager.h"
#include "Rabbids/Weapons/Weapon_Entity/Weapon_Entity.h"
#include "Rabbids/Weapons/Weapon_Entity/Weapon_Entity_HandToHand.h"

// PlayableActor's weapon and arms in the player's own hands (ZD_VR builds, docs/after-finishing/vr.md). Ours, not the game's:
// while the player moves freely and the right hand is tracked, the first-person arms are on the hands (HandArms), the
// weapon is held by the right one as the character holds it, and the left one can take it too. The aim is the weapon's
// instead of the camera's, and a swing of the hand is a swing of the bat.
#ifdef ZD_VR

namespace Rabbids {
namespace {

constexpr int kFirstPersonKind = 1;
constexpr u32 kAimChannel = 0x40;
constexpr int kStaminaHandToHandBash = 2;  // updateStamina's kind
constexpr u32 kFirstView = 1;              // the player's view, in a viewport mask
constexpr f32 kMuzzleReach = 0.2f;         // metres: a muzzle further from the weapon's own line is not taken
constexpr f32 kSwingRunning = 9.0f;        // metres a second: in a run, over what the pumping arms do
constexpr f32 kPathKept = 0.3f;            // seconds
constexpr f32 kPathJump = 0.7f;            // metres between two places of the bat's end: the view turned in a step
constexpr f32 kPathEnd = 0.9f;             // metres from the bat's origin to that end

// The left hand on what the right one holds, in metres: how near the character's place for it closes on it, how far it lets
// go, and the distances between the hands from which it begins to turn it and turns it fully
constexpr f32 kSupportNear = 0.17f, kSupportLeft = 0.35f;
constexpr f32 kSupportTurns = 0.08f, kSupportTurnsFully = 0.2f;

// A scope's eyepiece in its weapon's axes, in metres, as the weapon's mesh has it (m_W02_Remington770.PC.geo and
// m_weaponCrossbow.PC.geo), and how far ahead the weapon ends
struct Eyepiece {
    i32 type;
    Gear::Vec3 glass;  // its middle, a millimetre to the eye's side
    f32 radius, end;
};
constexpr Eyepiece kEyepieces[] = {
    {0x12, {-0.0004f, -0.0021f, 0.0626f}, 0.0222f, 0.9f},  // the Remington 770
    {4, {0, -0.1168f, 0.1184f}, 0.0166f, 0.64f},  // the crossbow
};
constexpr f32 kScopeFov = 0.17f;  // radians: the game's own scope has 0.23 on the whole screen
constexpr f32 kScopeLarger = 1.7f;  // the picture than the glass, which is hard to see through in a headset
constexpr f32 kScopeNearer = 0.012f;  // metres from the glass to the head, clear of the eyepiece's rim
constexpr f32 kScopeSeen = 0.7f;  // metres from the head to the glass

// The types that are thrown or laid (HumanPuppetFPS.cpp, handIk's list)
bool thrown(i32 type) { return (type >= 0x51 && type <= 0x55) || type == 0x12E || type == 0x12F; }

Gear::Mat4 movedBy(Gear::Mat4 matrix, Gear::Vec3 offset) {
    axisSet(matrix, kAxisPlace, axisOf(matrix, kAxisPlace) + offset);
    return matrix;
}

// An untracked left hand: at the hip
Gear::Mat4 gripAtRest(const Gear::Mat4& head) {
    Gear::Vec3 right = axisOf(head, kAxisRight);
    right.z = 0;
    right = Gear::normalize(right);
    const Gear::Vec3 ahead{-right.y, right.x, 0};
    Gear::Mat4 grip;
    axisSet(grip, kAxisRight, right);
    axisSet(grip, kAxisAhead, {0, 0, 1});
    axisSet(grip, kAxisUp, ahead * -1.0f);
    axisSet(grip, kAxisPlace, axisOf(head, kAxisPlace) - right * 0.25f + ahead * 0.15f - Gear::Vec3{0, 0, 0.65f});
    return grip;
}

}  // namespace

// In the world
struct PlayableActor::HandsHeld {
    Gear::Mat4 head, grip;  // the right one's
    Gear::Vec3 at[kHandSides];  // the middles of the fists
    Gear::Mat4 bone[kHandSides];  // the arms' hands
    bool leftHolds = false, leftCloses = false;  // closed, and just now
    bool fingersAim = false;  // the left one's are the aiming animation's
    bool arms = true;  // the arms go to the hands
};

void PlayableActor::handUpdate(f32 dt) {
    HumanPuppet* arms = puppet();
    const io::Hands& input = g_io_Interface->hands();
    const bool tracked = input.tracked && camera_ && arms && arms->kind() == kFirstPersonKind;
    const bool free = tracked && input.control;
    const bool scans = scannerRaised_ && scannerInHand_;
    DRCManager* drc = scans ? DRCManager::instance() : nullptr;
    APPAim* scanner = drc ? dynamic_cast<APPAim*>(drc->applicationAt(DRCManager::kAim)) : nullptr;
    if (scanner && !scanner->held()) scanner = nullptr;  // not up yet

    // Put away, the weapon in use is not the arms' (0x100E62B0)
    Weapon_Entity* weapon = free && !scans && arms->weapon() == weaponInUse_ ? weaponInUse_ : nullptr;
    if (weapon && (!weapon->puppet() || weapon->puppet()->kind() != kFirstPersonKind)) weapon = nullptr;
    if (!weapon) handWeaponLeave();
    const void* const held = scanner ? static_cast<const void*>(scanner) : weapon;
    if (held != handHeld_) handSupports_ = false;
    handHeld_ = held;

    // Without a tracked hand the arms are the game's; without the player's control they are not shown
    handArmsShow(!free && input.eyes && (!input.control || scanner), free);
    // The scanner takes the weapon's place, which is back on the arms' bone
    if (weaponInUse_ && weaponInUse_->puppet() && arms && arms->kind() == kFirstPersonKind && (scans || handStowed_)) {
        const u32 shown = scans ? arms->viewportMask() & ~kFirstView : arms->viewportMask();
        g_AIFunctionTable->OBJ_SetViewportVisibility(weaponInUse_->puppet()->object, shown, ~shown);
    }

    handStowed_ = scans;
    handScoped_ = false;
    io::HandState state;
    state.use = scanner ? io::HandUse::Scanning : io::HandUse::Free;
    state.arms = free;
    if (!tracked) {
        g_io_Interface->handStateSet(state);
        return;
    }

    Gear::Mat4 camera;
    camera_->object->matrixGetM44(&camera);
    const Gear::Vec3 eye = axisOf(camera, kAxisPlace);
    const Gear::Mat4 aim = movedBy(input.aim, eye);
    handAim_ = aim;

    HandsHeld hands;
    hands.head = movedBy(input.head, eye);
    hands.grip = movedBy(input.grip, eye);
    const Gear::Mat4 leftGrip = input.leftTracked ? movedBy(input.leftGrip, eye) : gripAtRest(hands.head);
    hands.at[kLeftHand] = axisOf(leftGrip, kAxisPlace);
    hands.at[kRightHand] = axisOf(hands.grip, kAxisPlace);
    hands.bone[kLeftHand] = HandArms::handOnGrip(kLeftHand, leftGrip);
    hands.bone[kRightHand] = HandArms::handOnGrip(kRightHand, hands.grip);
    hands.leftHolds = input.leftTracked && input.leftHolds;
    hands.leftCloses = hands.leftHolds && !handClosed_;
    handClosed_ = hands.leftHolds;

    if (scanner) {
        handScannerHold(*scanner, hands);
    } else if (weapon) {
        state.use = weapon->handToHand() ? io::HandUse::Swinging : io::HandUse::Pointing;
        handWeaponHold(*weapon, hands, dt);
        state.aim = aim.inverse() * handAim_;
        state.scope = handScoped_;
    }

    state.both = handSupports_;
    if (free && hands.arms) {
        HandArms::pose(*arms, hands.head, hands.bone);
        if (!handSupports_)
            HandArms::fingersRest(*arms, kLeftHand);
        else if (scanner)
            HandArms::fingersPad(*arms, kLeftHand);
        else if (hands.fingersAim)
            HandArms::fingersAim(*arms, kLeftHand);
        if (scanner)
            HandArms::fingersPad(*arms, kRightHand);
        else if (!held)
            HandArms::fingersRest(*arms, kRightHand);
    }

    g_io_Interface->handStateSet(state);
}

void PlayableActor::handWeaponLeave() {
    if (!handWeapon_) return;
    if (!aiming_) behaviourMaskSet(behaviours().mask() & ~kAimChannel);
    if (weaponInUse_ && puppet() && puppet()->weapon() == weaponInUse_) {
        puppet()->weaponSet(weaponInUse_);  // back on the arms' bone
        if (weaponInUse_->puppet()) weaponInUse_->puppet()->depthRangeSet(true, false);
    }

    handWeapon_ = handSwinging_ = false;
}

void PlayableActor::handArmsShow(bool hidden, bool level) {
    // On the hands the arms are at their place in the level: not drawn before it, in the first person's depth range
    HumanPuppet* arms = puppet();
    if (!arms) return;
    if (arms->kind() != kFirstPersonKind) {
        // The whole body, seen by a camera of the game's (the backpack): never hidden. The change of puppet gave the arms
        // their masks and depth range again
        handArmsHidden_ = handArmsLevel_ = false;
        return;
    }

    if (level ? arms->hasDepthRange() : handArmsLevel_) arms->depthRangeSet(!level, true);
    handArmsLevel_ = level;

    if (!hidden && !handArmsHidden_) return;
    handArmsHidden_ = hidden;
    const u32 shown = hidden ? arms->viewportMask() & ~kFirstView : arms->viewportMask();
    g_AIFunctionTable->OBJ_SetViewportVisibility(arms->object, shown, ~shown);
}

// Whether the left hand holds what the right one does. `held` is that thing's place, `spot` where the character has the left
bool PlayableActor::handSupport(const HandsHeld& hands, const Gear::Mat4& held, Gear::Vec3 spot) {
    const Gear::Vec3 left = hands.at[kLeftHand], away = left - spot;
    const f32 distance = std::sqrt(Gear::dot(away, away));
    if (hands.leftCloses && distance < kSupportNear) {
        handSupports_ = true;
        handSupportAt_ = held.inverse().transformPoint(left);  // kept, so that taking it does not turn it
    } else if (!hands.leftHolds || distance > kSupportLeft) {
        handSupports_ = false;
    }

    return handSupports_;
}

void PlayableActor::handScannerHold(APPAim& scanner, HandsHeld& hands) {
    const Gear::Vec3 right = hands.at[kRightHand];
    Gear::Mat4 pad = handAim_;
    axisSet(pad, kAxisPlace, right);
    const Gear::Vec3 leftEdge = right - axisOf(pad, kAxisRight) * APPAim::handSpan();
    const bool both = handSupport(hands, pad, leftEdge);
    if (both) {
        const Gear::Vec3 from = pad.transformPoint(handSupportAt_) - right, to = hands.at[kLeftHand] - right;
        pad = turnedToward(pad, right, from, to);
    }

    hands.bone[kRightHand] = HandArms::handOnPad(pad);
    if (both) {
        const Gear::Vec3 toMiddle = axisOf(pad, kAxisRight) * (-0.5f * APPAim::handSpan());
        hands.bone[kLeftHand] = HandArms::mirrored(hands.bone[kRightHand], movedBy(pad, toMiddle));
    }

    scanner.hold(pad, right);
}

void PlayableActor::handWeaponHold(Weapon_Entity& weapon, HandsHeld& hands, f32 dt) {
    // The aim's channel, without which nothing shoots or swings (0x100DC1F0): the hand always aims
    HumanPuppet* arms = puppet();
    behaviourMaskSet(behaviours().mask() | kAimChannel);
    if (!handWeapon_) handPath_.clear();
    handWeapon_ = true;
    arms->weaponLinkBreak();

    // The arms' visibility went to what was linked to them
    const u32 shown = arms->viewportMask();
    OBJ* object = weapon.puppet()->object;
    g_AIFunctionTable->OBJ_SetViewportVisibility(object, shown, ~shown);
    // Nor is it drawn before the level (the depth range of the first person's): it is at its place
    if (weapon.puppet()->hasDepthRange()) weapon.puppet()->depthRangeSet(false, false);

    // The trigger's swing or throw is the arms': they and what they hold play it
    const bool bat = weapon.handToHand() != nullptr, throws = thrown(weapon.weaponType());
    Gear::Mat4 place;
    if (bat ? isRunning(kBehaviourMeleeAttack) : throws && !handThrows() && isRunning(kBehaviourShoot)) {
        handSwinging_ = false;
        handPath_.clear();
        hands.arms = false;
        if (arms->weaponBoneGet(weapon, place)) object->matrixSetM44(&place);
        return;
    }

    const bool gun = !bat && !throws;
    WeaponHold hold = HandArms::holdOf(*arms, weapon, gun);
    if (!hold.valid) hold.hand[kRightHand] = movedBy({}, HandArms::palmOf(kRightHand, {}) * -1.0f);
    const Gear::Vec3 right = hands.at[kRightHand];
    if (gun) {
        place = handGunPlace(weapon, hold, hands);
    } else {
        place = hands.bone[kRightHand] * hold.hand[kRightHand].inverse();
        // A bat along the controller's handle (its length is its Z)
        if (bat) place = turnedToward(place, right, axisOf(place, kAxisUp), axisOf(hands.grip, kAxisAhead));
    }

    const Gear::Vec3 spot = place.transformPoint(HandArms::palmOf(kLeftHand, hold.hand[kLeftHand]));
    if (hold.valid && (gun || bat) && handSupport(hands, place, spot)) {
        const Gear::Vec3 from = place.transformPoint(handSupportAt_) - right, to = hands.at[kLeftHand] - right;
        const f32 apart = std::sqrt(Gear::dot(from, from));
        const f32 part = std::clamp((apart - kSupportTurns) / (kSupportTurnsFully - kSupportTurns), 0.0f, 1.0f);
        place = turnedToward(place, right, from, to, part);
        if (gun) handAim_ = turnedToward(handAim_, right, from, to, part);
        hands.bone[kLeftHand] = place * hold.hand[kLeftHand];
        hands.fingersAim = gun;
    }

    hands.bone[kRightHand] = place * hold.hand[kRightHand];
    object->matrixSetM44(&place);
    if (bat) handSwing(weapon, place, dt);
    handScoped_ = gun && handScope(weapon, place, axisOf(hands.head, kAxisPlace));
    weapon.handSteadySet(gun && handSupports_ && weapon.drcHaveAimApplication());
}

bool PlayableActor::handScope(Weapon_Entity& weapon, const Gear::Mat4& place, Gear::Vec3 head) {
    const auto* eyepiece = std::ranges::find(kEyepieces, weapon.weaponType(), &Eyepiece::type);
    if (eyepiece == std::end(kEyepieces) || !weapon.drcHaveAimApplication()) return false;

    io::HandScreen scope;
    scope.screen = place;
    axisSet(scope.screen, kAxisPlace, place.transformPoint(eyepiece->glass));
    const Gear::Vec3 toHead = head - axisOf(scope.screen, kAxisPlace), ahead = axisOf(place, kAxisAhead);
    const f32 behind = -Gear::dot(toHead, ahead), distance = std::sqrt(Gear::dot(toHead, toHead));
    if (distance > kScopeSeen || behind < distance * 0.7f) return false;

    // The camera is on the bullet's own line, past the weapon: the middle is where it hits at any distance
    scope.width = scope.height = 2 * eyepiece->radius * kScopeLarger;
    axisSet(scope.screen, kAxisPlace, axisOf(scope.screen, kAxisPlace) - ahead * kScopeNearer);
    scope.view = handAim_;
    const Gear::Vec3 line = axisOf(handAim_, kAxisPlace), sight = axisOf(handAim_, kAxisAhead);
    const Gear::Vec3 end = place.transformPoint({0, eyepiece->end, 0});
    axisSet(scope.view, kAxisPlace, line + sight * Gear::dot(end - line, sight));
    scope.fovY = kScopeFov;
    g_io_Interface->handScreenSet(scope);
    return true;
}

Gear::Mat4 PlayableActor::handGunPlace(Weapon_Entity& weapon, const WeaponHold& hold, const HandsHeld& hands) {
    // The barrel parallel to the controller's aim, the character's right palm in the player's
    Gear::Mat4 now;
    weapon.puppet()->object->matrixGetM44(&now);
    weapon.matrixUpdate();
    const Gear::Vec3 muzzle = axisOf(weapon.matrix(), kAxisPlace) - axisOf(now, kAxisPlace);
    f32 side = Gear::dot(muzzle, axisOf(now, kAxisRight)), height = Gear::dot(muzzle, axisOf(now, kAxisUp));
    if (std::fabs(side) > kMuzzleReach || std::fabs(height) > kMuzzleReach) side = height = 0;

    const Gear::Vec3 right = hands.at[kRightHand];
    Gear::Mat4 place = handAim_;
    axisSet(place, kAxisPlace, {});
    axisSet(place, kAxisPlace, right - place.transformPoint(HandArms::palmOf(kRightHand, hold.hand[kRightHand])));

    // The aim is the barrel's line, from beside the hand
    const Gear::Vec3 ahead = axisOf(place, kAxisAhead);
    const Gear::Vec3 barrel =
        axisOf(place, kAxisPlace) + axisOf(place, kAxisRight) * side + axisOf(place, kAxisUp) * height;
    axisSet(handAim_, kAxisPlace, barrel + ahead * Gear::dot(right - barrel, ahead));
    return place;
}

void PlayableActor::handSwing(Weapon_Entity& weapon, const Gear::Mat4& place, f32 dt) {
    auto* bat = dynamic_cast<Weapon_Entity_HandToHand*>(weapon.handToHand());
    if (!bat || dt <= 0) return;
    if (!handPath_.empty()) {
        const Gear::Mat4& last = handPath_.back().place;
        const Gear::Vec3 moved = axisOf(place, kAxisPlace) + axisOf(place, kAxisUp) * kPathEnd -
                                 axisOf(last, kAxisPlace) - axisOf(last, kAxisUp) * kPathEnd;
        if (Gear::dot(moved, moved) > kPathJump * kPathJump) handPath_.clear();
    }

    for (HandPlace& kept : handPath_) kept.age += dt;
    std::erase_if(handPath_, [](const HandPlace& kept) { return kept.age > kPathKept; });
    handPath_.push_back({place, 0});

    const io::Hands& hand = g_io_Interface->hands();
    const bool swung = hand.swing > (isRunning(kBehaviourRun) ? kSwingRunning : 0.0f);
    if (handSwinging_) {
        updateStamina(kStaminaHandToHandBash, dt);  // as BehaviourMeleeAttack's update
        if (swung) {
            bat->handPathAdd(place);
        } else if (!bat->handPathWaits() || !weapon.shotRunning()) {
            handSwinging_ = false;
            if (weapon.shotRunning()) weapon.shotEnd();
        }
    } else if (swung && weapon.ready() && canDo(kBehaviourMeleeAttack, false)) {
        // The hits are looked for from where the motion began: a quick one is half over when it is known for a swing
        handSwinging_ = true;
        bat->handPathStart();
        for (const HandPlace& kept : handPath_)
            if (kept.age <= hand.swingAge) bat->handPathAdd(kept.place);
        shoot(0, {});
    }
}

}  // namespace Rabbids

#endif
