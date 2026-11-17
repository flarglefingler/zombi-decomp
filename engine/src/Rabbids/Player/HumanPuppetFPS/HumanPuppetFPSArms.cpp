#include <cmath>

#include "Rabbids/Player/HumanPuppetFPS/HumanPuppetFPS.h"
#include "Rabbids/Math/Vector.h"
#include "Rabbids/Library/Library.h"
#include "Rabbids/Math/Matrix.h"
#include "Rabbids/Player/PlayableActor/PlayableActor.h"
#include "Rabbids/Reflection/Reflection.h"
#include "Rabbids/Weapons/Weapon_Entity/Weapon_Entity.h"

// HumanPuppetFPSArms: the first-person puppet's arm IK offsets (class comment below). It reads the nine reflected
// IK fields (armsFieldsRead), tells the weapon in hand's coefficient (weaponIkCoef), tilts Spine2 with the strafe
// (strafeTilt, 0x10078E90), adds up the offsets the arms and the gun move by (armsOffset, 0x10076760: strafe,
// crouch, landing, turns' lag, free look, jump) and keeps the jump's air test and speed (inAir, jumpSpeedSet).
// Built with -ffp-contract=off (CMake) and the pragmas below: keep both with their code.
// docs/player.md, Camera; docs/gameplay/firearms.md 7.3.
// Was: HumanPuppetFPSArms.cpp, human_puppet_fps_arms.cpp

namespace Rabbids {

// rabbids::HumanPuppetFPS's arms in the IK (0x10079530): the strafe's tilt of Spine2 (0x10078E90)
// and the offsets 0x10076760 moves Spine2 by while CamProp1 stays: the strafe's and the turns' lag
// (the weapon in hand's m_IKStrafeCoef / m_IKRotationCoef, aiming or not), the crouch's and the
// landing's camera curves; and the free look's angles. They move the arms and the gun, not the
// view. docs/player.md, Camera; docs/gameplay/firearms.md 7.3.
namespace {

// 0x10078E90: the strafe tilts Spine2 only past 0.001 rad (the tilt's absolute angle).
constexpr f32 kStrafeTiltMinAngle = 0.001f;

// The first three rows of a Gear::Mat4 (the rotation and its padding column): 12 floats. The fourth row (m[12..14])
// is the translation, which the tilt zeroes before the rotation is applied.
constexpr int kRotationRowsFloatCount = 12;

// HumanPuppetFPS::viewMode_ (+0x6C4) 1: the view mode of a ladder, in which the free look follows the sight
// (0x10076760).
constexpr i32 kViewModeLadder = 1;

f32 clampUnit(f32 value) {
    if (value - -1.0f < 0.0f) value = -1.0f;
    if (1.0f - value < 0.0f) value = 1.0f;

    return value;
}

}  // namespace

void HumanPuppetFPS::armsFieldsRead(const reflx::View& values) {
    Tuning tuning(values, kClassName);

    m_IK_Rotation_MaxSpeed = tuning.readFloat("m_IK_Rotation_MaxSpeed");
    m_IK_Rotation_MaxOffset = tuning.readFloat("m_IK_Rotation_MaxOffset");
    m_IK_Straff_MaxSpeed = tuning.readFloat("m_IK_Straff_MaxSpeed");
    m_IK_Straff_Blend = tuning.readFloat("m_IK_Straff_Blend");
    m_IK_Straff_MaxAngle = tuning.readFloat("m_IK_Straff_MaxAngle");
    m_IK_Straff_MaxOffset = tuning.readFloat("m_IK_Straff_MaxOffset");
    m_IK_Landing_CameraCurve = curveGet(tuning.readKey("m_IK_Landing_CameraCurve"));
    m_IK_Jumping_CameraCurve = curveGet(tuning.readKey("m_IK_Jumping_CameraCurve"));
}

f32 HumanPuppetFPS::weaponIkCoef(bool strafe, f32 value) const {
    // The weapon in hand's (+0x27C) coefficient on `value` when the actor (+0xBC, its vt+0xAC) is
    // there: its m_IKStrafeCoef / m_IKRotationCoef, aiming (the actor's vt+0x1CC) or not
    if (!weapon_ || !actor_) return value;

    const PlayableActor* playableActor = dynamic_cast<const PlayableActor*>(actor_);
    const bool aiming = playableActor && playableActor->aiming();

    return (strafe ? weapon_->ikStrafeCoef(aiming) : weapon_->ikRotationCoef(aiming)) * value;
}

void HumanPuppetFPS::strafeTilt(f32 dt, Gear::Mat4& spine) {
    // 0x10078E90 after the run roll: the measured velocity (+0x4D8 × +0x500) in the object's axes
    // (OBJ_VecGlobalToLocal); the strafe (+0x720) toward its X at m_IK_Straff_Blend·dt (at most
    // 1); past 0.001 rad, Spine2's rotation turned by m_IK_Straff_MaxAngle × the weapon's coefficient
    // × clamp(the strafe / m_IK_Straff_MaxSpeed) about owner Y (MTH_M44FromRotation with
    // DAT_1035C0DC; Spine2's rows through it, SKL_OwnerRotationSet). CamProp1 was read before: it
    // doesn't tilt.
#pragma clang fp contract(off)
    const ai::AIFunctionTable& aiTable = *g_AIFunctionTable;
    const Gear::Vec3 velocity = steering_.measuredVelocity();
    Gear::Vec3 localVelocity;

    // The strafe follows the velocity's X in the object's axes.
    aiTable.OBJ_VecGlobalToLocal(object, &velocity, &localVelocity);
    f32 blend = m_IK_Straff_Blend * dt;
    if (blend < 0.0f) blend = 0.0f;
    if (1.0f - blend < 0.0f) blend = 1.0f;
    strafe_ = (localVelocity.x - strafe_) * blend + strafe_;

    // Too small a tilt is left out.
    const f32 angle = clampUnit(strafe_ / m_IK_Straff_MaxSpeed) * weaponIkCoef(true, m_IK_Straff_MaxAngle);
    if (!(kStrafeTiltMinAngle < std::fabs(angle))) return;

    // Spine2's rotation turned about owner Y by the angle (the translation row left out).
    const Gear::Vec3 axis{0.0f, 1.0f, 0.0f};
    Gear::Mat4 tilt;
    aiTable.MTH_M44FromRotation(&axis, angle, &tilt);

    Gear::Mat4 spineRotation = spine;
    spineRotation.m[12] = spineRotation.m[13] = spineRotation.m[14] = 0.0f;
    const Gear::Mat4 turned = mulRows(spineRotation, tilt);

    for (int i = 0; i < kRotationRowsFloatCount; i++) spine.m[i] = turned.m[i];
}

bool HumanPuppetFPS::armsOffset(f32 dt, Gear::Vec3& arms) {
    // 0x10076760's offsets (the world vector local_14 / local_10 / local_c, from DAT_1039A3B0), in
    // its order; true when the strafe's is there, which applies them even when they're null
#pragma clang fp contract(off)
    const ai::AIFunctionTable& aiTable = *g_AIFunctionTable;
    bool strafeOffsetApplied = false;

    // The strafe's offset along the object's X: clamp(+0x720 / m_IK_Straff_MaxSpeed) ×
    // m_IK_Straff_MaxOffset × the weapon's strafe coefficient
    if (strafe_ != 0.0f) {
        const f32 offset = clampUnit(strafe_ / m_IK_Straff_MaxSpeed) * weaponIkCoef(true, m_IK_Straff_MaxOffset);
        const Gear::Vec3 rightAxis = right();  // vt+0x24

        arms = {rightAxis.x * offset + arms.x, rightAxis.y * offset + arms.y, rightAxis.z * offset + arms.z};
        strafeOffsetApplied = true;
    }

    // The crouch's camera curves, and its clock (HumanPuppetFPSMotion.cpp)
    crouchClock(dt, arms);

    // The landing's camera curve × the landing's coefficient along world Z (DAT_1035C0E8), and the
    // landing's clock (TIME_GetDT): past the hips curve's last x, both −1
    if (0.0f <= landT_) {
        const f32 offset = aiTable.MTH_FloatCurve(m_IK_Landing_CameraCurve, landT_) * landCoef_;

        arms = {offset * 0.0f + arms.x, offset * 0.0f + arms.y, offset * 1.0f + arms.z};
        landT_ = aiTable.TIME_GetDT() + landT_;

        if (aiTable.MTH_FloatCurveMaxXGet(m_IK_Landing_HipsCurve) < landT_) landT_ = landCoef_ = -1.0f;
    }

    // The turns' lag: +0x718 toward the yaw speed (+0x268) at m_IK_Rotation_Blend·dt (at most 1),
    // along the object's X × clamp(it / m_IK_Rotation_MaxSpeed) × m_IK_Rotation_MaxOffset × the
    // weapon's rotation coefficient
    f32 blend = m_IK_Rotation_Blend * dt;
    if (blend < 0.0f) blend = 0.0f;
    if (1.0f - blend < 0.0f) blend = 1.0f;

    const f32 reach = weaponIkCoef(false, m_IK_Rotation_MaxOffset);
    lagYaw_ = (yawSpeed_ - lagYaw_) * blend + lagYaw_;
    {
        const Gear::Vec3 rightAxis = right();
        const f32 offset = clampUnit(lagYaw_ / m_IK_Rotation_MaxSpeed) * reach;

        arms = {offset * rightAxis.x + arms.x, rightAxis.y * offset + arms.y, rightAxis.z * offset + arms.z};
    }

    // The free look's angles (+0x73C toward the yaw from the look to the sight, +0x6C0, and +0x740
    // toward the pitch, +0x6A0) in the view mode 1 (a ladder's), with the pitch's lag 0; in the
    // others both back toward 0 and the pitch's lag (+0x71C) toward −the pitch speed (+0x26C), along
    // the object's Z like the yaw's
    if (viewMode_ == kViewModeLadder) {
        lagPitch_ = 0.0f;
        freeLookYawIk_ = (freeLookYaw_ - freeLookYawIk_) * blend + freeLookYawIk_;
        freeLookPitchIk_ = (pitch_ - freeLookPitchIk_) * blend + freeLookPitchIk_;
    } else {
        freeLookYawIk_ = -freeLookYawIk_ * blend + freeLookYawIk_;
        freeLookPitchIk_ = -freeLookPitchIk_ * blend + freeLookPitchIk_;
        lagPitch_ = (-pitchSpeed_ - lagPitch_) * blend + lagPitch_;

        const Gear::Vec3 upAxis = up();  // vt+0x34
        const f32 offset = clampUnit(lagPitch_ / m_IK_Rotation_MaxSpeed) * reach;

        arms = {offset * upAxis.x + arms.x, upAxis.y * offset + arms.y, upAxis.z * offset + arms.z};
    }

    // The jump's camera curve along world Z at +0x724, which starts (0) the first time the puppet is
    // in the air (vt+0x180, 0x1007A570) and plays to its last x; no other writer of +0x724 is known,
    // so it plays once
    if (jumpT_ < 0.0f && inAir()) jumpT_ = 0.0f;

    if (0.0f <= jumpT_ && jumpT_ <= aiTable.MTH_FloatCurveMaxXGet(m_IK_Jumping_CameraCurve)) {
        const f32 offset = aiTable.MTH_FloatCurve(m_IK_Jumping_CameraCurve, jumpT_);

        arms = {offset * 0.0f + arms.x, offset * 0.0f + arms.y, offset * 1.0f + arms.z};
        jumpT_ = dt + jumpT_;
    }

    return strafeOffsetApplied;
}

bool HumanPuppetFPS::inAir() {
    // 0x1007A570
    if (g_AIFunctionTable->DYN_HasGroundReport(dyn_) != 0) return jumped_;

    jumped_ = false;

    return true;
}

void HumanPuppetFPS::jumpSpeedSet(f32 z) {
    // 0x1007A500: +0x6D4 set, then the DYN's speed with z replaced
    const ai::AIFunctionTable& aiTable = *g_AIFunctionTable;

    jumped_ = true;

    Gear::Vec3 speed;
    aiTable.DYN_SpeedGet(dyn_, &speed);
    speed.z = z;
    aiTable.DYN_SpeedSet(dyn_, &speed);
}

}  // namespace Rabbids
