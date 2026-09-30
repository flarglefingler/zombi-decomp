#pragma once

#include <cmath>

#include "core/math.h"

// The vector helpers the gamecode's controller uses, with their exact conventions.
namespace rabbids {

// The signed angle from a to b (rad): acos of the normalised dot, negative when axis·(a×b) < 0,
// so counter-clockwise about the axis is positive. A zero vector gives π/2. MTH_VecAngle (ABI
// 810, exe 0xB6BCD0) and the DLL's FUN_10300540 compute the same.
inline f32 vecAngle(core::Vec3 a, core::Vec3 b, core::Vec3 axis) {
    const f32 lengths = core::dot(a, a) * core::dot(b, b);
    f32 c = -lengths < 0.0f ? core::dot(a, b) / std::sqrt(lengths) : 0.0f;
    c = std::fmin(1.0f, std::fmax(-1.0f, c));
    const f32 angle = std::acos(c);
    return core::dot(core::cross(a, b), axis) < 0.0f ? -angle : angle;
}

// v rotated about the axis by `angle`, clockwise (the sine term is (perp × axis)): MTH_VecRotate
// (ABI 830, exe 0xB6C9A0) and the DLL's FUN_10301500. A counter-clockwise turn by θ is
// rotateCW(v, -θ, axis).
inline core::Vec3 rotateCW(core::Vec3 v, f32 angle, core::Vec3 axis) {
    const f32 axisLen2 = core::dot(axis, axis);
    const core::Vec3 para = axis * (core::dot(axis, v) / axisLen2);
    const core::Vec3 perp = v - para;
    const core::Vec3 unit = axisLen2 == 0.0f ? core::Vec3{} : axis * (1.0f / std::sqrt(axisLen2));
    return perp * std::cos(angle) + core::cross(perp, unit) * std::sin(angle) + para;
}

}  // namespace rabbids
