#include <cmath>

#include "Rabbids/Player/HumanPuppetFPS/HumanPuppetFPS.h"
#include "Rabbids/Math/Curves.h"
#include "Rabbids/Library/Interfaces.h"
#include "Rabbids/Math/Matrix.h"
#include "Rabbids/Player/PlayableActor/PlayableActor.h"
#include "Rabbids/Reflection/Tuning.h"
#include "Rabbids/Weapons/Weapon_Entity/Weapon_Entity.h"

// HumanPuppetFPSArms (source): see the parts below.
// Folded together in wave 4 from the files below (docs/after-finishing/target-structure.csv); each part keeps its
// own comments, addresses and markers:
//   HumanPuppetFPSArms.cpp          (no class of its own)
//   HumanPuppetFPSArms.cpp       (no class of its own)

namespace Rabbids {

// rabbids::HumanPuppetFPS's arms in the IK (0x10079530): the strafe's tilt of Spine2 (0x10078E90)
// and the offsets 0x10076760 moves Spine2 by while CamProp1 stays: the strafe's and the turns' lag
// (the weapon in hand's m_IKStrafeCoef / m_IKRotationCoef, aiming or not), the crouch's and the
// landing's camera curves; and the free look's angles. They move the arms and the gun, not the
// view. docs/player.md, Camera; docs/gameplay/firearms.md 7.3.
namespace {
f32 clampUnit(f32 v) {
    if (v - -1.0f < 0.0f) v = -1.0f;
    if (1.0f - v < 0.0f) v = 1.0f;
    return v;
}
}  // namespace

void HumanPuppetFPS::armsFieldsRead(const reflx::View& values) {
    Tuning t(values, kClassName);
    m_IK_Rotation_MaxSpeed = t.f("m_IK_Rotation_MaxSpeed");
    m_IK_Rotation_MaxOffset = t.f("m_IK_Rotation_MaxOffset");
    m_IK_Straff_MaxSpeed = t.f("m_IK_Straff_MaxSpeed");
    m_IK_Straff_Blend = t.f("m_IK_Straff_Blend");
    m_IK_Straff_MaxAngle = t.f("m_IK_Straff_MaxAngle");
    m_IK_Straff_MaxOffset = t.f("m_IK_Straff_MaxOffset");
    m_IK_Landing_CameraCurve = curveGet(t.key("m_IK_Landing_CameraCurve"));
    m_IK_Jumping_CameraCurve = curveGet(t.key("m_IK_Jumping_CameraCurve"));
}

f32 HumanPuppetFPS::weaponIkCoef(bool strafe, f32 value) const {
    // The weapon in hand's (+0x27C) coefficient on `value` when the actor (+0xBC, its vt+0xAC) is
    // there: its m_IKStrafeCoef / m_IKRotationCoef, aiming (the actor's vt+0x1CC) or not
    if (!weapon_ || !actor_) return value;
    const PlayableActor* pa = dynamic_cast<const PlayableActor*>(actor_);
    const bool aiming = pa && pa->aiming();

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
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    const Gear::Vec3 v = steering_.measuredVelocity();
    Gear::Vec3 local;

    ai.OBJ_VecGlobalToLocal(object, &v, &local);
    f32 k = m_IK_Straff_Blend * dt;
    if (k < 0.0f) k = 0.0f;
    if (1.0f - k < 0.0f) k = 1.0f;
    strafe_ = (local.x - strafe_) * k + strafe_;
    const f32 angle = clampUnit(strafe_ / m_IK_Straff_MaxSpeed) * weaponIkCoef(true, m_IK_Straff_MaxAngle);
    if (!(0.001f < std::fabs(angle))) return;
    const Gear::Vec3 axis{0.0f, 1.0f, 0.0f};
    Gear::Mat4 r;
    ai.MTH_M44FromRotation(&axis, angle, &r);
    Gear::Mat4 rotation = spine;
    rotation.m[12] = rotation.m[13] = rotation.m[14] = 0.0f;
    const Gear::Mat4 turned = mulRows(rotation, r);
    for (int i = 0; i < 12; i++) spine.m[i] = turned.m[i];
}

bool HumanPuppetFPS::armsOffset(f32 dt, Gear::Vec3& arms) {
    // 0x10076760's offsets (the world vector local_14 / local_10 / local_c, from DAT_1039A3B0), in
    // its order; true when the strafe's is there, which applies them even when they're null
#pragma clang fp contract(off)
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    bool force = false;

    // The strafe's offset along the object's X: clamp(+0x720 / m_IK_Straff_MaxSpeed) ×
    // m_IK_Straff_MaxOffset × the weapon's strafe coefficient
    if (strafe_ != 0.0f) {
        const f32 f = clampUnit(strafe_ / m_IK_Straff_MaxSpeed) * weaponIkCoef(true, m_IK_Straff_MaxOffset);
        const Gear::Vec3 x = right();  // vt+0x24
        arms = {x.x * f + arms.x, x.y * f + arms.y, x.z * f + arms.z};
        force = true;
    }

    // The crouch's camera curves, and its clock (HumanPuppetFPSMotion.cpp)
    crouchClock(dt, arms);

    // The landing's camera curve × the landing's coefficient along world Z (DAT_1035C0E8), and the
    // landing's clock (TIME_GetDT): past the hips curve's last x, both −1
    if (0.0f <= landT_) {
        const f32 f = ai.MTH_FloatCurve(m_IK_Landing_CameraCurve, landT_) * landCoef_;
        arms = {f * 0.0f + arms.x, f * 0.0f + arms.y, f * 1.0f + arms.z};
        landT_ = ai.TIME_GetDT() + landT_;
        if (ai.MTH_FloatCurveMaxXGet(m_IK_Landing_HipsCurve) < landT_) landT_ = landCoef_ = -1.0f;
    }

    // The turns' lag: +0x718 toward the yaw speed (+0x268) at m_IK_Rotation_Blend·dt (at most 1),
    // along the object's X × clamp(it / m_IK_Rotation_MaxSpeed) × m_IK_Rotation_MaxOffset × the
    // weapon's rotation coefficient
    f32 k = m_IK_Rotation_Blend * dt;
    if (k < 0.0f) k = 0.0f;
    if (1.0f - k < 0.0f) k = 1.0f;
    const f32 reach = weaponIkCoef(false, m_IK_Rotation_MaxOffset);
    lagYaw_ = (yawSpeed_ - lagYaw_) * k + lagYaw_;
    {
        const Gear::Vec3 x = right();
        const f32 f = clampUnit(lagYaw_ / m_IK_Rotation_MaxSpeed) * reach;
        arms = {f * x.x + arms.x, x.y * f + arms.y, x.z * f + arms.z};
    }

    // The free look's angles (+0x73C toward the yaw from the look to the sight, +0x6C0, and +0x740
    // toward the pitch, +0x6A0) in the view mode 1 (a ladder's), with the pitch's lag 0; in the
    // others both back toward 0 and the pitch's lag (+0x71C) toward −the pitch speed (+0x26C), along
    // the object's Z like the yaw's
    if (viewMode_ == 1) {
        lagPitch_ = 0.0f;
        freeLookYawIk_ = (freeLookYaw_ - freeLookYawIk_) * k + freeLookYawIk_;
        freeLookPitchIk_ = (pitch_ - freeLookPitchIk_) * k + freeLookPitchIk_;
    } else {
        freeLookYawIk_ = -freeLookYawIk_ * k + freeLookYawIk_;
        freeLookPitchIk_ = -freeLookPitchIk_ * k + freeLookPitchIk_;
        lagPitch_ = (-pitchSpeed_ - lagPitch_) * k + lagPitch_;
        const Gear::Vec3 z = up();  // vt+0x34
        const f32 f = clampUnit(lagPitch_ / m_IK_Rotation_MaxSpeed) * reach;
        arms = {f * z.x + arms.x, z.y * f + arms.y, z.z * f + arms.z};
    }

    // The jump's camera curve along world Z at +0x724, which starts (0) the first time the puppet is
    // in the air (vt+0x180, 0x1007A570) and plays to its last x; no other writer of +0x724 is known,
    // so it plays once
    if (jumpT_ < 0.0f && inAir()) jumpT_ = 0.0f;
    if (0.0f <= jumpT_ && jumpT_ <= ai.MTH_FloatCurveMaxXGet(m_IK_Jumping_CameraCurve)) {
        const f32 f = ai.MTH_FloatCurve(m_IK_Jumping_CameraCurve, jumpT_);
        arms = {f * 0.0f + arms.x, f * 0.0f + arms.y, f * 1.0f + arms.z};
        jumpT_ = dt + jumpT_;
    }

    return force;
}

bool HumanPuppetFPS::inAir() {
    // 0x1007A570
    if (g_AIFunctionTable->DYN_HasGroundReport(dyn_) != 0) return jumped_;
    jumped_ = false;
    return true;
}

void HumanPuppetFPS::jumpSpeedSet(f32 z) {
    // 0x1007A500: +0x6D4 set, then the DYN's speed with z replaced
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    jumped_ = true;
    Gear::Vec3 speed;
    ai.DYN_SpeedGet(dyn_, &speed);
    speed.z = z;
    ai.DYN_SpeedSet(dyn_, &speed);
}

}  // namespace Rabbids
