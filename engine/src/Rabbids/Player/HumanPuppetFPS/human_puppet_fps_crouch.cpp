// rabbids::HumanPuppetFPS's crouch: the switch between standing and crouched, its headroom test,
// the DYN's head and torso spheres sliding down to the feet sphere, and the hips curves that lower
// the body (0x10077E10, from the IK 0x10079530), then the clock (0x10076760). docs/player.md,
// Crouch.

#include <cmath>

#include "Rabbids/Player/HumanPuppetFPS/human_puppet_fps.h"
#include "Rabbids/Library/interfaces.h"

namespace rabbids {

namespace {
constexpr i64 kSignalNoCrouch = 6009;  // 0x1779: an action with this signal list keeps the body up
constexpr i32 kGrabCrouchEscape = 0x10B;
constexpr core::Vec3 kX{1, 0, 0}, kY{0, 1, 0}, kZ{0, 0, 1};  // DAT_1035C0D0 / C0DC / C0E8

f32 curveAt(MathCurve* c, f32 t) { return g_AIFunctionTable->MTH_FloatCurve(c, t); }
f32 curveMaxX(MathCurve* c) { return g_AIFunctionTable->MTH_FloatCurveMaxXGet(c); }
}  // namespace

bool HumanPuppetFPS::crouchAllowed() const {
    // FUN_10075D00
    if (signalNow(kSignalNoCrouch)) return false;
    return (actions_.customFlags() & 0x40u) == 0 && actions_.action() != kGrabCrouchEscape;
}

bool HumanPuppetFPS::headroomBlocked() {
    // 0x10077E10: from 0.4 m (the head sphere's radius + 0.05) over the feet to the head sphere's
    // standing centre, through the object's axes (OBJ_VecLocalToGlobal), a sphere of the head's
    // radius; blocked when it hits before 0.9 of that local length. The stable branch makes the
    // shape through 0x10062230 and runs it with 0x10064DA0 (world 0, one hit); the switch branch
    // makes the same calls itself.
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    const f32 c = head_.radius + 0.05f;
    core::Vec3 a{0.0f, 0.0f, c};

    ai.OBJ_VecLocalToGlobal(object, &a, &a);
    const core::Vec3 p = position();
    a = {a.x + p.x, p.y + a.y, p.z + a.z};
    core::Vec3 b = head_.centre;
    ai.OBJ_VecLocalToGlobal(object, &b, &b);
    b = {b.x + p.x, p.y + b.y, p.z + b.z};
    if (std::fabs(b.x - a.x) <= 1e-07f && std::fabs(b.y - a.y) <= 1e-07f && std::fabs(b.z - a.z) <= 1e-07f)
        return false;
    physics::Interface& physics = *g_physics_Interface;
    physics::QueryParams* params = physics.queryParamsNew();
    physics::SphereSweep* sweep = physics.sphereSweepNew();
    const core::Vec3 delta{b.x - a.x, b.y - a.y, b.z - a.z};

    sweep->set(head_.radius, &a, &delta);
    params->ignoreObject(object);
    params->queryMaskSet(2, 0);  // +0x10 = 2, +0x14 = 0
    physics::World* world = physics.worldGet(0);
    sweep->commit();
    params->commit();
    physics::Result* result = physics.castSphereSweepWorld(0, world, sweep, 1, params);
    physics.queriesRun(0);
    bool blocked = false;
    if (result && result->countGet() != 0) {
        const physics::CastHit* hit = result->hitGet(0);

        // 0.9 of the local length: sqrt((−C.x)² + (−C.y)² + (c − C.z)²), 1.0 for the player
        const core::Vec3 cc = head_.centre;
        const f32 limit = std::sqrt(-cc.y * -cc.y + -cc.x * -cc.x + (c - cc.z) * (c - cc.z)) * 0.9f;
        if (hit && hit->distance < limit) blocked = true;
    }

    // 0x10062630
    if (result) physics.resultRelease(result);
    physics.queryParamsRelease(params);
    physics.sphereSweepRelease(sweep);

    return blocked;
}

void HumanPuppetFPS::crouchUpdate(core::Vec3& hips) {
    // 0x10077E10's crouch part
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    const f32 c = head_.radius + 0.05f;  // 0.35f + 0.05f = 0.4f
    if (crouchRequested_ == crouchApplied_) {
        if (crouchRequested_ && standTest_) {
            // Crouched with a stand-up pending: the headroom, every frame (none with custom flag
            // 0x100)
            canStand_ = true;
            if ((actions_.customFlags() & 0x100u) == 0) {
                if (headroomBlocked()) canStand_ = false;
            } else {
                canStand_ = false;
            }
        }
    } else if (!crouchApplied_) {
        // Stand -> crouch: from the mirrored point of a stand-up that hadn't finished (Up_Z's end)
        bool remapped = false;
        if (m_IK_CrouchingUp_HipsCurve[2] && m_IK_CrouchingDown_HipsCurve[2]) {
            const f32 upMax = curveMaxX(m_IK_CrouchingUp_HipsCurve[2]);
            if (crouchT_ < upMax) {
                crouchT_ = (1.0f - crouchT_ / curveMaxX(m_IK_CrouchingUp_HipsCurve[2])) *
                           curveMaxX(m_IK_CrouchingDown_HipsCurve[2]);
                remapped = true;
            }
        }

        if (!remapped) crouchT_ = 0.0f;
        crouchApplied_ = crouchRequested_;
    } else {
        // Crouch -> stand, only with headroom (the custom flag 0x100 isn't tested here)
        canStand_ = true;
        if (headroomBlocked()) canStand_ = false;
        if (canStand_) {
            // The head and torso spheres back on
            ai.DYN_ZDMFlagsSet(dyn_, head_.index, 0, 2);
            ai.DYN_ZDMFlagsSet(dyn_, torso_.index, 0, 2);
            bool remapped = false;
            if (m_IK_CrouchingDown_HipsCurve[2] && m_IK_CrouchingUp_HipsCurve[2]) {
                const f32 downMax = curveMaxX(m_IK_CrouchingDown_HipsCurve[2]);
                if (crouchT_ < downMax) {
                    // (Down_Z's end, 0.7 s, though the curve settles at 0.5 s: docs/known-bugs.md)
                    crouchT_ = (1.0f - crouchT_ / curveMaxX(m_IK_CrouchingDown_HipsCurve[2])) *
                               curveMaxX(m_IK_CrouchingUp_HipsCurve[2]);
                    remapped = true;
                }
            }

            if (!remapped) crouchT_ = 0.0f;
            crouchApplied_ = crouchRequested_;
        }
        // (blocked: still crouched, the request pending, tested again next frame)
    }

    const f32 t = crouchT_;
    auto add = [&](MathCurve* curve, core::Vec3 axis) {
        if (!curve) return;
        const f32 v = curveAt(curve, t);
        hips = {v * axis.x + hips.x, v * axis.y + hips.y, v * axis.z + hips.z};
    };

    if (!crouchApplied_) {
        // Standing, or rising: the Up hips curves and the spheres sliding back up over 0.5 s, while
        // a stand-up's test is on and passed
        if (standTest_ && canStand_) {
            if (crouchAllowed()) {
                add(m_IK_CrouchingUp_HipsCurve[0], kX);
                add(m_IK_CrouchingUp_HipsCurve[1], kY);
                add(m_IK_CrouchingUp_HipsCurve[2], kZ);
            }

            f32 k = t * 2.0f;
            if (1.0f - k < 0.0f) k = 1.0f;
            f32 f = k < 0.0f ? 0.0f : k;
            if (1.0f - k < 0.0f) f = 1.0f;
            const core::Vec3 hc{head_.centre.x * f, head_.centre.y * f, (head_.centre.z - c) * f + c};
            ai.DYN_ZDMLocalPosSet(dyn_, head_.index, &hc);
            const core::Vec3 tc{torso_.centre.x * f, torso_.centre.y * f, (torso_.centre.z - c) * f + c};
            ai.DYN_ZDMLocalPosSet(dyn_, torso_.index, &tc);
            if (1.0f <= k) standTest_ = false;  // the rise is over
        }
    } else {
        // Crouched, or going down: the Down hips curves; the spheres slide to (0, 0, 0.4) over
        // 0.5 s and are off after it
        if (crouchAllowed()) {  // (inline here, the same tests)
            add(m_IK_CrouchingDown_HipsCurve[0], kX);
            add(m_IK_CrouchingDown_HipsCurve[1], kY);
            add(m_IK_CrouchingDown_HipsCurve[2], kZ);
        }

        if (1.0f < t * 2.0f) {
            ai.DYN_ZDMFlagsSet(dyn_, head_.index, 2, 0);
            ai.DYN_ZDMFlagsSet(dyn_, torso_.index, 2, 0);
        }

        auto lerpDown = [&](const Zdm& z) {
            f32 k = t * 2.0f;
            if (1.0f - k < 0.0f) k = 1.0f;
            f32 f = k < 0.0f ? 0.0f : k;
            if (1.0f - k < 0.0f) f = 1.0f;
            const core::Vec3 v{-z.centre.x * f + z.centre.x, -z.centre.y * f + z.centre.y,
                               (c - z.centre.z) * f + z.centre.z};
            ai.DYN_ZDMLocalPosSet(dyn_, z.index, &v);
        };

        lerpDown(head_);
        lerpDown(torso_);
    }
}

void HumanPuppetFPS::crouchClock(f32 dt, core::Vec3& armsOffset) {
    // 0x10076760's crouch part: the "_Camera" curves move the arms (Spine2) by −curve along the
    // object's axes, while standing only with can-stand (+0x6D2); then the clock advances, the only
    // place it does
    if (crouchT_ < 0.0f) return;
    if (!crouchApplied_ && !canStand_) return;  // frozen
    MathCurve* const* curves = crouchApplied_ ? m_IK_CrouchingDown_CameraCurve : m_IK_CrouchingUp_CameraCurve;
    if (crouchAllowed()) {
        const core::Vec3 x = right(), y = sight(), z = up();  // the object's vt+0x24 / +0x2C / +0x34
        for (int i = 0; i < 3; i++) {
            if (!curves[i]) continue;
            const f32 v = curveAt(curves[i], crouchT_);
            const core::Vec3 axis = i == 0 ? x : (i == 1 ? y : z);
            armsOffset = {armsOffset.x - v * axis.x, armsOffset.y - v * axis.y, armsOffset.z - v * axis.z};
        }
    }

    crouchT_ = crouchT_ + dt;
}

}  // namespace rabbids
