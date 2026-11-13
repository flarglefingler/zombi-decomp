// rabbids::PlayableActor's controller input (the move 0x100EEBC0 and the look 0x100EFA70), the
// walk's and the run's commands (0x100F5A50, 0x100F6020) and the arrival tests the behaviours use.
// docs/player.md, Movement and Behaviours.

#include <algorithm>
#include <cmath>

#include "rabbids/curves.h"
#include "rabbids/flow/cheat_gate.h"
#include "rabbids/player/human_puppet_fps.h"
#include "rabbids/interfaces.h"
#include "rabbids/player/playable_actor/playable_actor.h"
#include "rabbids/vector.h"
#include "rabbids/weapons/weapon_entity.h"

namespace rabbids {

namespace {
constexpr core::Vec3 kY{0, 1, 0}, kZ{0, 0, 1};  // DAT_1035C0DC / C0E8
constexpr f32 kUturnNudge = 0.05f;  // 0x100EFA70: the pad's turn seeded while a U-turn starts

// The walk's and the run's sight and look (0x100F5A50 / 0x100F6020): the body turned by the yaw
// input (cos / sin on its X and Y axes), the look taken into the body's frame (the matrix's
// transpose, 0x100246B0), pitched by the pitch input about X (FUN_10301500), and back through the
// turned axes, normalised. Both are exact.
void turnCommand(zd_EntityCommand& c, const core::Mat4& m, core::Vec3 look, f32 yaw, f32 pitch) {
    const f32* r = m.m;
    core::Vec3 l{r[1] * look.y + r[0] * look.x + r[2] * look.z, r[5] * look.y + r[4] * look.x + r[6] * look.z,
                 r[9] * look.y + r[8] * look.x + r[10] * look.z};
    const f32 cy = std::cos(yaw), sy = std::sin(yaw);
    const core::Vec3 x{r[4] * sy + r[0] * cy, r[5] * sy + r[1] * cy, r[6] * sy + r[2] * cy};
    const core::Vec3 y{r[4] * cy - r[0] * sy, r[5] * cy - r[1] * sy, r[6] * cy - r[2] * sy};
    const core::Vec3 z{r[8], r[9], r[10]};
    c.sight.direction(y);
    c.sight.exact = true;  // +0x80
    l = rotateCW(l, pitch * -1.0f, {1, 0, 0});
    const core::Vec3 w{y.x * l.y + x.x * l.x + z.x * l.z, y.y * l.y + x.y * l.x + z.y * l.z, y.z * l.y + x.z * l.x + z.z * l.z};
    const f32 n = 1.0f / std::sqrt((w.y * w.y + w.x * w.x) + w.z * w.z);
    c.look.direction({w.x * n, w.y * n, w.z * n});
    c.look.exact = true;  // +0xB4
}

// The move part: stay for a zero move (0x1025A5D0), else a relative move at its length
void moveCommand(zd_EntityCommand& c, core::Vec3 v) {
    if (v.x == 0.0f && v.y == 0.0f && v.z == 0.0f) {
        c.stay();
    } else {
        c.relativeMove(v);
        c.speed.value1(std::sqrt((v.y * v.y + v.x * v.x) + v.z * v.z));
    }
}
}  // namespace

void PlayableActor::walkCommand() {
    // 0x100F5A50. (The controller's modes 3 and 4, +0x1A0, take the yaw and pitch from a pad's
    // stick or from +0x198 / +0x19C: not the keyboard and mouse.)
    zd_EntityCommand c;
    core::Vec3 v = moveVelocity_;  // +0x864
    if (isRunning(0x46)) v = v * crouchSpeedFactor_;  // Crouched: × m_Crouch_SpeedFactor (+0x8E4)
    moveCommand(c, v);
    core::Mat4 m;
    object->zd_MatrixGetM44(&m);  // vt+0x3C
    const core::Vec3 look = puppet_ ? puppet()->look() : core::Vec3{m.m[4], m.m[5], m.m[6]};
    turnCommand(c, m, look, yaw_, pitch_);
    c.f50 = 2;
    commandSubmit(c);
}

void PlayableActor::runCommand() {
    // 0x100F6020: the walk's, without the crouch's factor (the sight before the move)
    zd_EntityCommand c;
    core::Mat4 m;
    object->zd_MatrixGetM44(&m);
    const core::Vec3 look = puppet_ ? puppet()->look() : core::Vec3{m.m[4], m.m[5], m.m[6]};
    turnCommand(c, m, look, yaw_, pitch_);
    moveCommand(c, moveVelocity_);
    c.f50 = 2;
    commandSubmit(c);
}


core::Vec3 PlayableActor::eye() const {
    // vt+0x5C (0x100534E0): the puppet's vt+0xF0, its cached CamProp1 position (+0x708); the
    // object's position without one
    if (!puppet_) return object->zd_PosGet();
    const core::Mat4& h = puppet()->headFrameCached();
    return {h.m[12], h.m[13], h.m[14]};
}

f32 PlayableActor::maxSpeed() const { return puppet_ ? puppet()->maxSpeed() : 0.0f; }

void PlayableActor::moveInput(f32 dt, const ControlInput& in) {
    // 0x100EEBC0 (its first argument, 1 from the explore state and state 8: may run). The stick is in
    // the body's frame: x right, y forward.
    HumanPuppet& puppet = *this->puppet();
    const bool canRun = true;
    const MoveTweakData& tw = tweak_;
    const bool canMove = true;   // FUN_100F38C0
    // FUN_100EC380: the Fly cheat's combination (0x100DD180: action 1, LB and RB, with m_CheatMode_Fly) blocks
    // the run and the U-turn while it is held and, every frame, tells the first-person puppet (vt+0xDC, 0x10072530)
    // whether the steering runs unbound: 3D, without the DYN. Its selector over the Cheat menu's list of objects
    // (+0x64: three lines of text and a teleport to the chosen one) has no list to show, nothing fills it
    // (docs/debug_features.md, Fly); with the flag off the whole function is the one false and a vt+0xDC(0) that
    // finds nothing to undo
    const bool blocked = zd_CheatFlyHeld(manager());
    if (HumanPuppet* first = static_cast<HumanPuppet*>(puppet.puppetOfKind(0)))
        if (blocked || first->unbound()) first->unboundSet(blocked);
    const bool runAllowed = canRun && !blocked;
    rawStick_ = {};
    core::Vec3 v = in.stick;  // (the calibration curve's factor, FUN_100E3290: 1 without one)
    if (!canMove) {
        v = {};
    } else {
        rawStick_ = v;
        if (std::fabs(v.x) < 0.2f) v.x = 0;
        if (std::fabs(v.y) < 0.2f) v.y = 0;
    }
    // The stick's angle from the X axis, folded into 0..90°, through the axis conversion curve
    // (it pulls the stick toward the nearest axis), unfolded
    const f32 len0 = std::sqrt(v.x * v.x + v.y * v.y + v.z * v.z);
    const core::Vec3 ref{len0, 0, 0};
    const f32 angle = vecAngle(ref, v, kZ) * 57.295776f;
    const f32 absAngle = std::fabs(angle);
    f32 a = absAngle;
    if (90.0f < absAngle) a = 180.0f - absAngle;
    a = evalCurve(tw.axeConvertionFromPadAngle, a, 0.0f);
    if (90.0f < absAngle) a = 180.0f - a;
    v = rotateCW(ref, (0.0f <= angle ? 1.0f : -1.0f) * a * -0.017453292f, kZ);
    // Each axis blends toward the input at BlendOnJoyForMove per second (a zero blend snaps)
    const f32 blend = std::fmin(1.0f, tw.blendOnJoyForMove * dt);
    blendX_ = blendX_ == 0.0f ? v.x : (v.x - blendX_) * blend + blendX_;
    blendY_ = blendY_ == 0.0f ? v.y : (v.y - blendY_) * blend + blendY_;
    v.x = blendX_;
    v.y = blendY_;
    f32 mag = std::sqrt(v.x * v.x + v.y * v.y + v.z * v.z);
    const f32 maxSpeed = puppet.maxSpeed();
    uturn_ = false;
    const f32 fromForward = vecAngle(v, kY, kZ);  // positive when the stick is right of forward
    // Running: a full stick, pushed forward, with the run action held
    run_ = false;
    if (0.8f <= mag && tw.runYmaxValue < blendY_) {
        shotReleaseLatch(true);  // 0x100EF10B: the result is not used
        run_ = in.run;
    }
    // 0x100EEBC0: the U-turn action (V, action 32) just pressed (held and changed), not in deep
    // water (0x10273F60 on the puppet of kind 0, vt+0x94(0)) and unblocked (FUN_100EC380); the
    // run-strafe branch below asks for it too
    const Puppet* kind0 = puppet.puppetOfKind(0);
    const bool deepWater = kind0 && kind0->zd_InDeepWater();
    if (!deepWater && in.uturn && !blocked) uturn_ = true;
    f32 strafe = 0;
    if (!runAllowed || !run_) {
        run_ = false;
        strafe = evalCurve(tw.strafeAngleFromPadAngle, std::fabs(fromForward), 0.0f);
    } else {
        f32 minPad = tw.runMinPadInputToConsiderStrafing;
        if (minPad == 0.0f) minPad = 0.1f;
        if (minPad < mag) {
            strafe = evalCurve(tw.runStrafeAngleFromPadAngle, std::fabs(fromForward), 0.0f);
            if (strafe < -0.3f) {
                strafe = 0;
                uturn_ = true;
            }
        }
        mag = 1.0f;
    }
    f32 k = evalCurve(tw.speedCoefFromPad, mag, mag) * maxSpeed;
    const core::Vec3 local = rotateCW(kY, (fromForward < 0.0f ? -1.0f : 1.0f) * strafe, kZ) * mag;
    f32 mods = 1.0f;
    for (f32 m : speedModifiers_) mods *= m;
    mods *= k;
    // The body's velocity (vt+0x70) and whether it's on the ground (vt+0xCC)
    core::Vec3 vel = puppet.steeringVelocity();
    vel.z = 0;
    const f32 hSpeed = std::sqrt(vel.x * vel.x + vel.y * vel.y);
    const bool inAir = !puppet.onGround();
    core::Vec3 dir;
    if (1e-7f < std::fabs(local.x) || 1e-7f < std::fabs(local.y) || 1e-7f < std::fabs(local.z)) {
        const core::Vec3 x = puppet.right(), y = puppet.sight();
        const core::Vec3 w = x * local.x + y * local.y;
        dir = w * (1.0f / std::sqrt(w.x * w.x + w.y * w.y + w.z * w.z));
    }
    // The time since the body started moving this way, up to 1 s
    if (inAir || std::fabs(hSpeed) <= 1e-7f || core::dot(vel, dir) < 0.0f) {
        timerSinceMoved_ = 0;
    } else {
        timerSinceMoved_ += dt;
        if (1.0f - timerSinceMoved_ < 0.0f) timerSinceMoved_ = 1.0f;
    }
    // The angle between the sight (horizontal) and the direction
    core::Vec3 sight = puppet.sight();
    sight.z = 0;
    if (std::fabs(sight.x) <= 1e-7f && std::fabs(sight.y) <= 1e-7f) sight = dir;
    const f32 lengths = core::dot(sight, sight) * core::dot(dir, dir);
    f32 strafeAngle;
    if (-lengths < 0.0f) {
        const f32 c = core::dot(sight, dir) / std::sqrt(lengths);
        strafeAngle = c < 1.0f ? (-1.0f < c ? std::acos(c) : 3.1415927f) : 0.0f;
    } else {
        strafeAngle = std::acos(0.0f);
    }
    f32 f = evalCurve(tw.speedFactorFromStrafeAngle, strafeAngle, 1.0f) * mods;
    const f32 depth = puppet.waterDepth();
    if (depth <= 0.0f) {
        if (inAir)
            f *= tw.speedFactorInAir != 0.0f ? tw.speedFactorInAir : 1.0f;
        else
            f *= evalCurve(tw.speedCoefFromTimerSinceMoved, timerSinceMoved_, 1.0f);
    } else {
        f *= evalCurve(tw.speedFactorInWater, depth, 1.0f);
    }
    // The steering's acceleration scale slews at 4/s toward 0.3 in the air
    f32 target = 1.0f;
    if (inAir) {
        target = tw.frictionCoefInAir != 0.0f ? tw.frictionCoefInAir : 1.0f;
    } else if (f < 0.01f) {
        target = tw.frictionCoefStoppingOnGround != 0.0f ? tw.frictionCoefStoppingOnGround : 1.0f;
    }
    const f32 current = puppet.accelScale();
    const f32 diff = target - current;
    if (1e-7f < std::fabs(diff)) {
        f32 step = std::fabs(diff);
        if (dt * 4.0f - step < 0.0f) step = dt * 4.0f;
        puppet.accelScaleSet(step * (diff < 0.0f ? -1.0f : 1.0f) + current);
    }
    moveVelocity_ = dir * f;
}

bool PlayableActor::shotReleaseLatch(bool start) {
    // 0x100DD0E0. The puppet's (vt+0xA8(0)) signal list 6012 (0x177C: authored on 15 animations of
    // 0.77 to 1.67 s, among them the Remington 870's shot, action 40; the weapon switches also wait
    // on it, inventory.md)
    HumanPuppet* p = puppet();
    const bool live = p && p->signalNow(0x177C);
    if (!shotLatchSeen_) {
        shotLatchSeen_ = live;
        if (!live) return false;
    }
    shotLatchNow_ = !live;
    if (!live && !shotLatchReleased_ && start) {
        // The release (0x100D8570 -> 0x10253DA0) into a handle let go at once (0x10024360)
        zd_BehaviourHandle h;
        startResumable(h, 0x21);
        shotLatchReleased_ = true;
        return true;
    }
    return false;
}

core::Vec2 PlayableActor::lookInput(const ControlInput& in) {
    // 0x100EFA70, the PC pad path (controller type 1, tweak index 0). 0x100F3CA0 first maps the
    // stick's length through rotationSpeedMaxFromToggle_Hor. 0x100EE740 remaps its acute angle
    // through rotationPadValueFromAngle; 0x100F3C20 gives its angular speed. The horizontal and
    // vertical rates blend at RotBlendIncrease/Decrease per second; the result is radians per
    // frame. The mouse joins after that and has neither acceleration nor a dt multiplier.
    const f32 dt = g_AIFunctionTable->TIME_GetDT();
    const int profile = aiming() ? 1 : 0;
    const RotationTweakData& t = rotationTweak_;
    const f32 x = in.padLook.x, y = in.padLook.y;
    const f32 length = std::hypot(x, y);
    f32 padX = 0, padY = 0;
    if (length > 0) {
        const f32 amount = evalCurve(t.speedMax[profile], length, 0.0f);
        const f32 theta = std::atan2(y, x);
        const f32 absDeg = std::fabs(theta) * (180.0f / 3.14159265358979323846f);
        const f32 acute = absDeg > 90.0f ? 180.0f - absDeg : absDeg;
        const f32 mapped = evalCurve(t.padValueFromAngle[profile], acute, acute);
        const f32 full = (absDeg > 90.0f ? 180.0f - mapped : mapped) * (3.14159265358979323846f / 180.0f);
        const f32 angle = std::copysign(full, theta);
        const f32 speed = evalCurve(t.speedFromAngle[profile], mapped, 0.0f);
        f32 modifier = in.run ? t.runningCoef : 1.0f;
        for (f32 value : rotationModifiers_) modifier *= value;  // controller +0x68, the shove's
        padX = -amount * std::cos(angle) * speed * modifier;
        padY = amount * std::sin(angle) * speed * modifier;
        // While aiming (vt+0x1CC), both rates are scaled by the weapon in use's m_AimRotationCoef (+0x2E8,
        // 1 without a weapon: 0x100F0D46, 0x100F1065; 1.75 in the three weapon files that set it, 1 elsewhere)
        if (aiming()) {
            const f32 coef = weaponInUse_ ? weaponInUse_->aimRotationCoef() : 1.0f;
            padX *= coef;
            padY *= coef;
        }
    }
    // 0x100EFA70 while the controller's U-turn latch (+0x1AC) is set: the pad's rotation blend
    // starts over (+0xB4 = 0, +0xB8 = 0, or 0.05 turned the way the last U-turn step went,
    // +0xC4C, when the look stick's x isn't 0: FUN_100F4460), and the pad's smoothed yaw below
    // (+0x16C and +0x168 = 0) takes no part in the actor's yaw or in +0xC14
    const bool uturnLatch = controller_.uturnLatch();
    if (uturnLatch) {
        padRate_.x = x == 0.0f ? 0.0f : (uturnStep_ < 0.0f ? -kUturnNudge : kUturnNudge);
        padRate_.y = 0.0f;
    }
    const f32 yawBlend = std::min(1.0f, (std::fabs(x) >= 0.001f ? t.blendIncrease[profile] : t.blendDecrease[profile]) * dt);
    const f32 pitchBlend = std::min(1.0f, (std::fabs(y) >= 0.001f ? t.blendIncrease[profile] : t.blendDecrease[profile]) * dt);
    padRate_.x += (padX - padRate_.x) * yawBlend;
    padRate_.y += (padY - padRate_.y) * pitchBlend;
    const f32 padYaw = padRate_.x * dt, padPitch = padRate_.y * dt;
    const f32 padS = in.padSensitivity;
    // 0x100F1856..0x100F18A6: the pad's smoothed yaw (a latch's 0) joins the mouse's turn; when it
    // isn't 0 it is kept at +0xC14, which the U-turn's direction reads
    const f32 smoothedYaw = uturnLatch ? 0.0f : padYaw;
    if (smoothedYaw != 0.0f) lastPadYaw_ = smoothedYaw;
    yaw_ = (smoothedYaw - in.mouse.x * 3.3333334e-05f) * padS;
    pitch_ = (in.mouse.y * 3.3333334e-05f + padPitch) * padS;
    // The controller's look (0x100F173F..0x100F1856, before the sensitivity): the pad's turn fmod
    // 2π (_CIfmod, in double, by 0x1032AF88) with the mouse's (1/30000 a count, 0x1032AF50)
    const f32 lookYaw = f32(std::fmod(double(padYaw), 6.2831854820251465));
    const f32 lookPitch = f32(std::fmod(double(padPitch), 6.2831854820251465));
    return {lookYaw - in.mouse.x * 3.3333334e-05f, in.mouse.y * 3.3333334e-05f + lookPitch};
}


}  // namespace rabbids
