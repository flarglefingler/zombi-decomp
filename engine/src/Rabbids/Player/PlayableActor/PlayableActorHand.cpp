#include "Rabbids/Player/PlayableActor/PlayableActor.h"

#include <algorithm>
#include <cmath>

#include "Abi/AiFunctionTable.h"
#include "Abi/Input.h"
#include "Rabbids/Behaviours/Behaviour.h"
#include "Rabbids/Camera/CAM_PlayableActorCamera.h"
#include "Rabbids/Library/Library.h"
#include "Rabbids/Puppet/HumanPuppet.h"
#include "Rabbids/UserInterface/GamePad/AppAim/APPAim.h"
#include "Rabbids/UserInterface/GamePad/DrcManager/DRCManager.h"
#include "Rabbids/Weapons/Weapon_Entity/Weapon_Entity.h"
#include "Rabbids/Weapons/Weapon_Entity/Weapon_Entity_HandToHand.h"

// PlayableActor's weapon in the player's own hand (ZD_VR builds, docs/after-finishing/vr.md). Ours, not the game's: with a
// tracked right hand the first-person weapon leaves the arms, which are hidden, and follows the hand; its aim is the
// hand's instead of the camera's, and a swing of the hand is a swing of the bat.
#ifdef ZD_VR

namespace Rabbids {
namespace {

constexpr int kFirstPersonKind = 1;
constexpr u32 kAimChannel = 0x40;
constexpr int kStaminaHandToHandBash = 2;   // updateStamina's kind
constexpr u32 kFirstView = 1;               // the player's view, in a viewport mask
constexpr f32 kMuzzleReach = 0.2f;          // metres: a muzzle further from the weapon's own line is not taken
constexpr f32 kBatSlide = 0.08f;            // metres: one fist near the end, not the upper of two
constexpr f32 kSwingRunning = 9.0f;  // metres a second: in a run, over what the pumping arms do
constexpr f32 kPathKept = 0.3f;      // seconds
constexpr f32 kPathJump = 0.7f;      // metres between two places of the bat's end: the view turned in a step
constexpr f32 kPathEnd = 0.9f;       // metres from the hand to that end

enum Axis { kRight, kAhead, kUp, kPlace };

Gear::Vec3 axisOf(const Gear::Mat4& matrix, Axis axis) {
    return {matrix.m[axis * 4], matrix.m[axis * 4 + 1], matrix.m[axis * 4 + 2]};
}

void axisSet(Gear::Mat4& matrix, Axis axis, Gear::Vec3 value) {
    matrix.m[axis * 4] = value.x;
    matrix.m[axis * 4 + 1] = value.y;
    matrix.m[axis * 4 + 2] = value.z;
}

}  // namespace

void PlayableActor::handUpdate(f32 dt) {
    HumanPuppet* arms = puppet();
    const io::Hands& hand = g_io_Interface->hands();
    const bool tracked = hand.tracked && camera_ && arms && arms->kind() == kFirstPersonKind;
    const bool scans = scannerRaised_ && scannerInHand_;
    handArmsHide(tracked || scans);
    Gear::Mat4 camera;
    if (tracked) {
        camera_->object->matrixGetM44(&camera);
        handAim_ = hand.aim;
        axisSet(handAim_, kPlace, axisOf(hand.aim, kPlace) + axisOf(camera, kPlace));
    }

    const Gear::Vec3 eye = axisOf(camera, kPlace);
    DRCManager* drc = scans ? DRCManager::instance() : nullptr;
    APPAim* scanner = drc ? dynamic_cast<APPAim*>(drc->applicationAt(DRCManager::kAim)) : nullptr;
    if (scanner && scanner->held()) {
        handWeaponLeave();
        if (tracked) scanner->hold(handAim_, axisOf(hand.grip, kPlace) + eye);  // else where it was
        g_io_Interface->handUseSet(io::HandUse::Scanning);
        return;
    }

    // Put away, the weapon in use is not the arms' (0x100E62B0)
    Weapon_Entity* weapon = arms && arms->weapon() == weaponInUse_ ? weaponInUse_ : nullptr;
    if (!tracked || !weapon || !weapon->puppet() || weapon->puppet()->kind() != kFirstPersonKind) {
        handWeaponLeave();
        g_io_Interface->handUseSet(io::HandUse::Free);
        return;
    }

    // The aim's channel, without which nothing shoots or swings (0x100DC1F0): the hand always aims
    behaviourMaskSet(behaviours().mask() | kAimChannel);
    if (!handWeapon_) handPath_.clear();
    handWeapon_ = true;
    arms->weaponLinkBreak();

    // The arms' visibility went to what was linked to them
    const u32 shown = arms->viewportMask();
    g_AIFunctionTable->OBJ_SetViewportVisibility(weapon->puppet()->object, shown, ~shown);
    // Nor is it drawn before the level (the depth range of the first person's): it is at its place
    if (weapon->puppet()->hasDepthRange()) weapon->puppet()->depthRangeSet(false, false);
    if (weapon->handToHand()) {
        g_io_Interface->handUseSet(io::HandUse::Swinging);
        handSwing(*weapon, hand.grip, eye, dt);
    } else {
        g_io_Interface->handUseSet(io::HandUse::Pointing);
        handGunPlace(*weapon, axisOf(hand.grip, kPlace) + eye);
    }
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

void PlayableActor::handArmsHide(bool hidden) {
    HumanPuppet* arms = puppet();
    if (!arms || (!hidden && !handArmsHidden_)) return;
    handArmsHidden_ = hidden;
    const u32 shown = hidden ? arms->viewportMask() & ~kFirstView : arms->viewportMask();
    g_AIFunctionTable->OBJ_SetViewportVisibility(arms->object, shown, ~shown);
}

void PlayableActor::handGunPlace(Weapon_Entity& weapon, Gear::Vec3 grip) {
    // The barrel on the aim's line, the handle as far along it as the hand is
    OBJ* object = weapon.puppet()->object;
    Gear::Mat4 now;
    object->matrixGetM44(&now);
    weapon.matrixUpdate();
    const Gear::Vec3 muzzle = axisOf(weapon.matrix(), kPlace) - axisOf(now, kPlace);
    f32 side = Gear::dot(muzzle, axisOf(now, kRight)), height = Gear::dot(muzzle, axisOf(now, kUp));
    if (std::fabs(side) > kMuzzleReach || std::fabs(height) > kMuzzleReach) side = height = 0;

    const Gear::Vec3 from = axisOf(handAim_, kPlace), ahead = axisOf(handAim_, kAhead);
    Gear::Mat4 place = handAim_;
    axisSet(place, kPlace,
            from + ahead * Gear::dot(grip - from, ahead) - axisOf(handAim_, kRight) * side -
                axisOf(handAim_, kUp) * height);
    object->matrixSetM44(&place);
}

void PlayableActor::handSwing(Weapon_Entity& weapon, const Gear::Mat4& grip, Gear::Vec3 eye, f32 dt) {
    // The trigger's swing is the arms': the bat goes with their bone while it plays
    OBJ* object = weapon.puppet()->object;
    auto* bat = dynamic_cast<Weapon_Entity_HandToHand*>(weapon.handToHand());
    if (isRunning(kBehaviourMeleeAttack) || !bat) {
        handSwinging_ = false;
        handPath_.clear();
        Gear::Mat4 bone;
        if (puppet()->weaponBoneGet(weapon, bone)) object->matrixSetM44(&bone);
        return;
    }

    const Gear::Vec3 along = axisOf(grip, kAhead);
    Gear::Mat4 place = grip;  // the bat's length is its Z
    axisSet(place, kUp, along);
    axisSet(place, kAhead, axisOf(grip, kUp) * -1.0f);
    axisSet(place, kPlace, axisOf(grip, kPlace) + eye + along * kBatSlide);
    object->matrixSetM44(&place);
    if (dt <= 0) return;
    if (!handPath_.empty()) {
        const Gear::Mat4& last = handPath_.back().place;
        const Gear::Vec3 moved =
            axisOf(place, kPlace) + axisOf(place, kUp) * kPathEnd - axisOf(last, kPlace) - axisOf(last, kUp) * kPathEnd;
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
