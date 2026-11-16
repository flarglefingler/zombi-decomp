#include "Rabbids/UserInterface/GamePad/MountedWeapon/app_mounted_weapon.h"

#include "Rabbids/Library/interfaces.h"

#include <cmath>
#include <numeric>

#include "Rabbids/Math/curves.h"
#include "Rabbids/Gameplay/MountedWeapon/mounted_weapon.h"
#include "Rabbids/Player/PlayerManager/player_manager.h"
#include "Rabbids/Math/vector.h"

namespace rabbids {
namespace {
constexpr f32 kRadians = 0.017453292f;

f32 sign(f32 value) { return value < 0 ? -1.0f : value > 0 ? 1.0f : 0.0f; }

// 0x1020A1D0's two identical rotation frames: sight Y, horizontal X, their cross product Z.
core::Mat4 rotation(core::Vec3 sight) {
    const core::Vec3 y = sight * (1.0f / core::length(sight));
    core::Vec3 x{y.y, -y.x, 0};
    x = x * (1.0f / core::length(x));
    core::Vec3 z = core::cross(x, y);
    z = z * (1.0f / core::length(z));
    core::Mat4 matrix = core::Mat4::identity();
    matrix.m[0] = x.x;
    matrix.m[1] = x.y;
    matrix.m[2] = x.z;
    matrix.m[4] = y.x;
    matrix.m[5] = y.y;
    matrix.m[6] = y.z;
    matrix.m[8] = z.x;
    matrix.m[9] = z.y;
    matrix.m[10] = z.z;

    return matrix;
}

// Slow only the outward motion in the outer portion of the gun's allowed angle.
f32 anglePillow(f32 angle, f32 previous, f32 maximum, f32 fraction) {
    const f32 absolute = std::fabs(angle);
    const f32 inner = (maximum - fraction * maximum) * kRadians;
    const f32 limit = maximum * kRadians;

    if (absolute < limit && inner < absolute && std::fabs(previous) - absolute < 0)
        return 1.0f - std::fabs(absolute - std::fabs(inner)) / std::fabs(limit - inner);
    return 1.0f;
}

f32 sampleAverage(std::vector<f32>& samples, f32 value, u32 count) {
    // The DLL removes one only when the old size is greater than count, then appends.
    if (samples.size() > count) samples.erase(samples.begin());
    samples.push_back(value);
    return std::accumulate(samples.begin(), samples.end(), 0.0f) / f32(samples.size());
}
}  // namespace

void AppMountedWeapon::lookUpdate(f32 dt) {
    // 0x1020A1D0. The gun's bone rotations are independent of the actor's walking look.
    if (!player_ || !controller_ || !weapon_) return;
    if (!flag193_ && controller_->held(30)) {
        flag193_ = true;
        controller_->touchFlagsAdd(0x200000);
    }

    core::Vec3 stick;
    const bool available = controller_->lookStick(&stick);
    f32 tolerance = padTolerance_;

    if (tolerance < 0 && g_io_Interface) tolerance = g_io_Interface->padDeadZone();
    const bool noStick = !available || core::dot(stick, stick) <= tolerance;
    f32 yaw = 0, pitch = 0;
    if (!noStick) {
        if (stick.x == 0 && stick.y == 0 && stick.z == 0)
            idleTime_ += dt;
        else
            idleTime_ = 0;
        if (idleTime_ <= stopDelay_)
            accelerationTime_ += dt;
        else
            accelerationTime_ = 0;
        if (core::dot(stick, stick) < 0.99f || std::fabs(stick.x) < horizontalThreshold_)
            horizontalTime_ = 0;
        else
            horizontalTime_ += dt;

        const f32 angle = std::fabs(vecAngle(stick, {sign(stick.x), 0, 0}, {0, 0, 1})) * 57.295776f;
        const f32 horizontal = evalCurve(acceleration_, accelerationTime_, 0) *
                               evalCurve(horizontalAcceleration_, horizontalTime_, 0) * horizontalSpeed_;

        stick.x += evalCurve(diagonalCurve_, angle, 0) * stick.x;
        yaw = sign(stick.x) * std::fabs(stick.x) * horizontal * evalCurve(horizontalCurve_, std::fabs(stick.x), 0) *
              0.5f * padCoefficient_;
        stick.y += evalCurve(diagonalCurve_, angle, 0) * stick.y;
        pitch = padCoefficient_ * sign(stick.y) * -1.0f * std::fabs(stick.y) *
                evalCurve(verticalCurve_, std::fabs(stick.y), 0) * verticalSpeed_;
    } else {
        // 0x101989F0 resets +0x2CF8/+0x2CFC every frame. It fills them only for controller
        // types 4/6 (Wii U motion); PC types 1/2 leave both zero. 0x10197E80(3) changes
        // those motion-controller coefficients, with no effect on PC axes.
        if (gyroSamples_ != 0) {
            yaw = sampleAverage(gyroYawSamples_, yaw * 2.0f, u32(gyroSamples_));
            pitch = sampleAverage(gyroPitchSamples_, pitch * 2.0f, u32(gyroSamples_));
        }
    }

    core::Vec3 mouse;
    controller_->lookMouse(&mouse);
    yaw += mouse.x * 0.0002f;
    pitch -= mouse.y * 0.0002f;
    movementMaximum_ = 0.65f;
    movement_ = (std::fabs(pitch) + std::fabs(yaw)) * 0.5f;

    const auto& ai = *g_AIFunctionTable;
    core::Vec3 horizon;
    ai.SKL_LocalHorizonGet(weapon_->skeleton_, 0x4CA613DD, &horizon);
    const f32 oldPitch = vecAngle(weapon_->barrelSight_, barrelAxis_, horizon);
    const f32 pitchFactor = anglePillow(oldPitch, previousPitch_, weapon_->maxVerticalAngle_, anglePillow_);
    previousPitch_ = oldPitch;
    const core::Vec3 barrel = rotateCW(barrelAxis_, pitchFactor * pitch * dt, horizon);
    if (std::fabs(vecAngle(weapon_->barrelSight_, barrel, horizon)) >= weapon_->maxVerticalAngle_ * kRadians) {
        if (noStick) {
            movement_ = yaw * 0.5f;
        } else {
            stick.y = 0;
            movement_ = core::length(stick);
        }
    } else {
        barrelAxis_ = barrel;
        const core::Mat4 matrix = rotation(barrel);
        ai.SKL_LocalRotationSet(weapon_->skeleton_, 0x4CA613DD, &matrix);
    }

    const f32 oldYaw = vecAngle(weapon_->rootSight_, rootAxis_, up_);
    const f32 yawFactor = anglePillow(oldYaw, previousYaw_, weapon_->maxHorizontalAngle_, anglePillow_);
    previousYaw_ = oldYaw;
    const core::Vec3 root = rotateCW(rootAxis_, yawFactor * yaw * dt, up_);
    if (std::fabs(vecAngle(weapon_->rootSight_, root, up_)) >= weapon_->maxHorizontalAngle_ * kRadians) {
        movement_ = noStick ? pitch * 0.5f : std::sqrt(stick.y * stick.y + stick.z * stick.z);
        return;
    }

    rootAxis_ = root;
    const core::Mat4 matrix = rotation(root);
    ai.SKL_LocalRotationSet(weapon_->skeleton_, 0x00596A66, &matrix);
}

}  // namespace rabbids
