#include "MotionLibrary/Joints/JointSpherical.h"

#include <cmath>

#include "CRuntime/Msvcr110.h"
#include "MotionLibrary/Body.h"
#include "MotionLibrary/Joints/JointRows.h"
#include "MotionLibrary/RigidBody.h"
#include "MotionLibrary/MotWorld.h"

// JointSpherical (source): the spherical joint (a ball joint with a swing cone, a twist limit and an orientation
// motor) and the cone's maths.
//   - Spherical::Spherical swaps the description's A and B parts when the bodies were swapped.
//   - Spherical::clampedTarget keeps the motor's target rotation inside the cone and the twist limit.
//   - Spherical::setupRows adds the joint's rows each step: the anchor block, the swing limit, the twist limits and the
//     motor.
//   - coneLimit gives the swing limit row (axis and error), circular or elliptical; ellipseClosestPoint and
//     ellipseNormal are its ellipse maths.
// Was: joint_spherical.cpp, cone_limit.cpp.
// Specified in docs/formats/motion_library.md 5.1, 5.2 and 5.4.

namespace LyN::MotionLibrary {

namespace {

// The "nearly zero" length and angle the joint's tests use, 1e−4 less one rounding (0xD25064, 0xD251D0)
constexpr f32 kNearZero = 9.9999997e-05f;

// A swing angle (or its component) below which the swing counts as none, so the ellipse is skipped (0xCB28A0)
constexpr f32 kTinySwing = 9.9999997e-06f;

// A quarter turn: the angle between the swing's axis and the direction the cone's radius is taken in
constexpr f32 kQuarterTurn = 1.5707964f;

// The Newton iteration of the ellipse's nearest point stops after this many steps (0x955E30)
constexpr i32 kEllipseMaxSteps = 19;

M34 rowsOf(const Matrix3& matrix) {
    return {V4::from(matrix.row[0]), V4::from(matrix.row[1]), V4::from(matrix.row[2])};
}

// Whether the vector's length is under the near-zero length in every lane (it is a splat)
bool tiny(V4 vector) {
    const V4 length = sqrt4(dot4(vector, vector));
    const f32 limit = kNearZero;  // 0xD251D0

    return length.x < limit && length.y < limit && length.z < limit;
}

// COMISS first, second then JC: first below second, or unordered
bool below(f32 first, f32 second) { return !(first >= second); }

}  // namespace

Spherical::Spherical(Body& first, Body* second, const SphericalDesc& description)
    : Constraint(first, second), desc(description) {
    if (!swapped) return;
    std::swap(desc.anchorA, desc.anchorB);
    std::swap(desc.axisA, desc.axisB);
    std::swap(desc.secondaryA, desc.secondaryB);
}

// 0x8F11B0 (through 0x8F1680), kept whole: the swing's clamp and the twist's clamp share the swing axis and angle.
Matrix3 Spherical::clampedTarget() const {
    const SphericalDesc& description = desc;
    Matrix3 target = description.target;
    const M34 targetRows = rowsOf(target);
    const V4 axisThroughTarget = mulRows(targetRows, description.axisA);
    const V4 secondaryThroughTarget = mulRows(targetRows, description.secondaryA);

    // The swing: the angle of A's axis (through the target) from B's
    const V4 swingCross = cross4(axisThroughTarget, description.axisB);
    const V4 swingCrossLength = sqrt4(dot4(swingCross, swingCross));
    const V4 swingAxis =
        kNearZero > swingCrossLength.x ? description.secondaryB : swingCross / V4::splat(swingCrossLength.x);
    const V4 swing = angleAbout(swingAxis, description.axisB, axisThroughTarget);
    const f32 smaller = description.cone2 - description.cone1 >= 0.0f ? description.cone1 : description.cone2;

    if (swing.x > smaller) {
        // The cone's radius in the swing's direction (its angle about B's axis from the swing's axis turned by π/2)
        const Matrix3 quarter = axisAngle(swingAxis.xyz(), kQuarterTurn);
        const V4 quarterAxis = mulRows(rowsOf(quarter), description.axisB);
        const V4 phi = angleAbout(description.axisB, description.secondaryB, quarterAxis);
        const f32 cosineTerm = LyN::CRuntime::libm_sse2_cosf(phi.x) * description.cone1;
        const f32 sineTerm = LyN::CRuntime::libm_sse2_sinf(phi.x) * description.cone2;
        const f32 radius =
            (description.cone2 * description.cone1) / std::sqrt(sineTerm * sineTerm + cosineTerm * cosineTerm);

        if (swing.x > radius) target = product(target, axisAngle(swingAxis.xyz(), radius - swing.x));
    }

    if (!description.useTwistLimit) return target;

    // The twist: B's secondary axis against A's, the swing undone
    const V4 turned = mulRows(rowsOf(axisAngle(swingAxis.xyz(), swing.x)), secondaryThroughTarget);
    const f32 twist = angleAbout(description.axisB, description.secondaryB, turned).x;
    f32 correction;

    if (twist > description.twistLimit) {
        correction = description.twistLimit - twist;
    } else if (-description.twistLimit > twist) {
        correction = -twist - description.twistLimit;
    } else {
        return target;
    }

    return product(target, axisAngle(axisThroughTarget.xyz(), correction));
}

// 0x9363C0, kept whole: the rows are added in the exe's order, and the swing's values feed the twist and the motor.
void Spherical::setupRows(JointRowContext& context) {
    const JointBodies bodies = JointBodies::of(*bodyA, *bodyB);
    const SphericalDesc& description = desc;
    const M34 rotationA = bodies.fa.rotation();
    const M34 rotationB = bodies.fb.rotation();
    const V4 axisA = mulRows(rotationA, description.axisA);
    const V4 axisB = mulRows(rotationB, description.axisB);
    const V4 secondaryAxisA = mulRows(rotationA, description.secondaryA);
    const V4 secondaryAxisB = mulRows(rotationB, description.secondaryB);

    addAnchorBlock(context, bodies, description.anchorA, description.anchorB);

    // The swing's axis A × B (B × X, then B × Y, when the axes are within 1e−4 of parallel)
    V4 axis = cross4(axisA, axisB);
    if (tiny(axis)) {
        axis = cross4(axisB, V4{1, 0, 0, 0});
        if (tiny(axis)) axis = cross4(axisB, V4{0, 1, 0, 0});
    }

    axis = (V4::splat(1.0f) / sqrt4(dot4(axis, axis))) * axis;
    const V4 swing = angleAbout(axis, axisA, axisB);
    const V4 cone1 = V4::splat(description.cone1);
    const V4 cone2 = V4::splat(description.cone2);
    ConeLimit cone;

    if (!swapped) {
        const V4 phi = angleAbout(axisB, secondaryAxisB, axis);
        cone = coneLimit(-swing, phi, cone1, cone2, axis, axisA);
    } else {
        const V4 phi = angleAbout(axisA, secondaryAxisA, axis);
        cone = coneLimit(-swing, phi, cone1, cone2, axis, axisB);
    }

    addLimitRow(context, bodies, cone.axis, cone.error, V4::splat(1.0f), V4{0, 0, 0, 0});
    if (description.useTwistLimit) {
        // B's secondary axis with the swing undone, its angle from A's about A's axis; limited both
        // ways about each body's axis
        const V4 turned = mulRows(rowsOf(axisAngle(axis.xyz(), swing.x)), secondaryAxisB);
        const V4 twist = angleAbout(axisA, secondaryAxisA, turned);
        const V4 limit = V4::splat(description.twistLimit);
        const V4 plus = V4::splat(1.0f);
        const V4 minus = V4::splat(-1.0f);

        addLimitRow(context, bodies, axisA, twist, plus, limit);
        addLimitRow(context, bodies, axisA, twist, minus, limit);
        addLimitRow(context, bodies, axisB, twist, plus, limit);
        addLimitRow(context, bodies, axisB, twist, minus, limit);
    }

    if (!description.motorOn) return;
    Matrix3 target = clampedTarget();
    if (swapped) target = invert(target);  // 0x8E82F0
    const M34 relativeRows = mulBA(inverse3(rotationB), rotationA);
    const Matrix3 relative{{relativeRows.r0.xyz(), relativeRows.r1.xyz(), relativeRows.r2.xyz()}};
    addOrientationMotor(context, bodies, V4::splat(description.maxVelocity), V4::splat(description.maxForce), target,
                        relative, rotationA);

    // 0x8782E0(2) on body A in an island: the listeners' event 2, a wake (0x890C60)
    if (bodyA->island)
        if (World* world = bodyA->world()) world->wakeBody(*bodyA);
}

// 0x955E30, kept whole: the axes' cases and the Newton loop share the squared radii and the reciprocals.
// Legend: (x, y) the point, (radiusX, radiusY) the ellipse's semi-axes (the exe's a and b), the squares
// radiusXSquared and radiusYSquared (a², b²); denominatorX = t + a², denominatorY = t + b² in the Newton loop.
void ellipseClosestPoint(f32 x, f32 y, f32 radiusX, f32 radiusY, f32& nearestX, f32& nearestY) {
    const f32 xSquared = x * x;
    const f32 ySquared = y * y;
    const f32 absX = std::fabs(x);
    const f32 radiusXSquared = radiusX * radiusX;
    const f32 radiusYSquared = radiusY * radiusY;

    if (!below(kNearZero, absX)) {
        // On the y axis: the nearest point off the axis when the ellipse is taller and the point
        // inside its evolute, else the vertex (0, ±b)
        if (below(radiusX, radiusY)) {
            const f32 inverseRadiusY = 1.0f / radiusY;
            const f32 threshold = radiusY - inverseRadiusY * radiusXSquared;
            if (below(std::fabs(y), threshold)) {
                nearestY = (radiusYSquared * y) / (radiusYSquared - radiusXSquared);
                f32 ratio = nearestY * inverseRadiusY;
                ratio = ratio * ratio;
                const f32 magnitude = std::sqrt(std::fabs(1.0f - ratio)) * radiusX;
                nearestX = below(x, 0.0f) ? -magnitude : magnitude;

                return;
            }
        }

        nearestX = 0.0f;
        nearestY = below(y, 0.0f) ? -radiusY : radiusY;
        return;
    }

    if (!below(kNearZero, std::fabs(y))) {
        // On the x axis, likewise
        if (below(radiusY, radiusX)) {
            const f32 inverseRadiusX = 1.0f / radiusX;
            const f32 threshold = radiusX - inverseRadiusX * radiusYSquared;
            if (below(absX, threshold)) {
                nearestX = (radiusXSquared * x) / (radiusXSquared - radiusYSquared);
                f32 ratio = nearestX * inverseRadiusX;
                ratio = ratio * ratio;
                const f32 magnitude = std::sqrt(std::fabs(1.0f - ratio)) * radiusY;
                nearestY = below(y, 0.0f) ? -magnitude : magnitude;

                return;
            }
        }

        nearestY = 0.0f;
        nearestX = below(x, 0.0f) ? -radiusX : radiusX;
        return;
    }

    const f32 weightedX = xSquared * radiusXSquared;  // [EBP−8]
    const f32 weightedY = ySquared * radiusYSquared;  // [EBP−0xC]
    const f32 inverseRadiusX = 1.0f / radiusX;
    const f32 inverseRadiusY = 1.0f / radiusY;
    const f32 scaledX = inverseRadiusX * x;
    const f32 scaledY = inverseRadiusY * y;
    const f32 ellipseValue = scaledY * scaledY + scaledX * scaledX;
    f32 t = 0.0f;

    if (!(1.0f > ellipseValue)) {
        const f32 largerRadius = below(radiusY - radiusX, 0.0f) ? radiusX : radiusY;
        t = std::sqrt(ySquared + xSquared) * largerRadius;
    }

    f32 denominatorY = 0;
    f32 denominatorX = 0;
    int i = 0;

    for (;;) {
        denominatorY = t + radiusYSquared;
        denominatorX = t + radiusXSquared;
        const f32 denominatorYSquared = denominatorY * denominatorY;
        const f32 denominatorXSquared = denominatorX * denominatorX;
        const f32 residual = (denominatorYSquared * denominatorXSquared - denominatorYSquared * weightedX) -
                             denominatorXSquared * weightedY;

        if (kNearZero > std::fabs(residual)) break;
        f32 derivative = (denominatorY + denominatorX) * (denominatorY * denominatorX);
        derivative = derivative - denominatorY * weightedX;
        derivative = derivative - denominatorX * weightedY;
        derivative = derivative * 2.0f;
        t = t - residual / derivative;
        if (++i >= kEllipseMaxSteps) break;
    }

    if (std::fabs(denominatorX) > std::fabs(denominatorY)) {
        nearestX = (radiusXSquared * x) / denominatorX;
        f32 ratio = nearestX * inverseRadiusX;
        ratio = ratio * ratio;
        f32 remaining = 1.0f - ratio;
        if (!below(-remaining, 0.0f)) remaining = 0.0f;
        const f32 magnitude = std::sqrt(remaining) * radiusY;
        nearestY = below(denominatorY * y, 0.0f) ? -magnitude : magnitude;

        return;
    }

    nearestY = (radiusYSquared * y) / denominatorY;
    f32 ratio = nearestY * inverseRadiusY;
    ratio = ratio * ratio;
    f32 remaining = 1.0f - ratio;
    if (!below(-remaining, 0.0f)) remaining = 0.0f;
    const f32 magnitude = std::sqrt(remaining) * radiusX;
    nearestX = below(denominatorX * x, 0.0f) ? -magnitude : magnitude;
}

void ellipseNormal(f32 radiusX, f32 radiusY, f32 pointX, f32 pointY, f32& normalX, f32& normalY) {
    normalX = pointX;
    normalY = ((radiusX * radiusX) * pointY) / (radiusY * radiusY);
    const f32 inverseLength = 1.0f / std::sqrt(normalX * normalX + normalY * normalY);
    normalX = inverseLength * normalX;
    normalY = inverseLength * normalY;
}

ConeLimit coneLimit(V4 swing, V4 phi, V4 cone1, V4 cone2, V4 swingAxis, V4 base) {
    ConeLimit result{swingAxis, V4{0, 0, 0, 0}};
    const V4 deviation = abs4(cone1 / cone2 - V4::splat(1.0f));
    if (deviation.x <= kNearZero && deviation.y <= kNearZero && deviation.z <= kNearZero && deviation.w <= kNearZero) {
        result.error = cone1 - swing;
        return result;
    }

    if (swing.x < kTinySwing && swing.y < kTinySwing && swing.z < kTinySwing) return result;
    const f32 swingAngle = swing.x;
    const f32 x = LyN::CRuntime::libm_sse2_cosf(phi.x) * swingAngle;
    const f32 y = LyN::CRuntime::libm_sse2_sinf(phi.x) * swingAngle;
    f32 nearestX = 0;
    f32 nearestY = 0;
    f32 normalX = 0;
    f32 normalY = 0;

    ellipseClosestPoint(x, y, cone1.x, cone2.x, nearestX, nearestY);
    ellipseNormal(cone1.x, cone2.x, nearestX, nearestY, normalX, normalY);
    const f32 distanceAlongNormal = (nearestX - x) * normalX + (nearestY - y) * normalY;
    const f32 inverseSwing = 1.0f / swingAngle;
    const f32 turnComponent = (inverseSwing * y) * normalX - (inverseSwing * x) * normalY;
    f32 sine = (-1.0f - turnComponent >= 0.0f) ? -1.0f : turnComponent;

    if (!(1.0f - sine >= 0.0f)) sine = 1.0f;
    const Matrix3 turn = axisAngle(base.xyz(), LyN::CRuntime::libm_sse2_asinf(sine));
    const M34 rows{V4::from(turn.row[0]), V4::from(turn.row[1]), V4::from(turn.row[2])};
    result.axis = mulRows(rows, swingAxis).masked();
    result.error = V4::splat(distanceAlongNormal);

    return result;
}

}  // namespace LyN::MotionLibrary
