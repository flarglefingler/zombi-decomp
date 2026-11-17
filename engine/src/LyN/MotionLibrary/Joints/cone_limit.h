#pragma once

#include "MotionLibrary/Math.h"

// A spherical joint's swing limit (docs/formats/motion_library.md 5.4): the cone the attached
// axis may swing in, circular when its two limits agree within 1e−4 (their ratio), else an
// ellipse in the swing's plane.
namespace LyN::MotionLibrary {

struct ConeLimit {
    V4 axis;   // the limit row's axis
    V4 error;  // the distance left to the limit (≥ 0 inside), splat
};

// 0x936E50: `swing` the swing angle (≥ 0), `phi` its direction about the base axis, `cone1` and
// `cone2` the limits, `c` the swing's axis, `base` the base body's main axis. A circular cone:
// the axis c, the error cone1 − swing. An ellipse (unless the swing is under 1e−5: then c and 0):
// the swing's point (cos φ, sin φ)·swing, its nearest point on the ellipse (0x955E30) and the
// normal there (0x956210), the error the distance along that normal, the axis c turned about the
// base axis by asin of the normal's angle to the point's direction (0x8E7FE0)
ConeLimit coneLimit(V4 swing, V4 phi, V4 cone1, V4 cone2, V4 c, V4 base);

// 0x955E30: the point of the ellipse x²/a² + y²/b² = 1 nearest (x, y): the axes' cases when
// |x| or |y| is under 1e−4, else Newton on t (at most 19 steps, until the residual is under 1e−4)
void ellipseClosestPoint(f32 x, f32 y, f32 a, f32 b, f32& px, f32& py);

// 0x956210: the ellipse's unit normal at (px, py): (px, a²·py/b²) normalised
void ellipseNormal(f32 a, f32 b, f32 px, f32 py, f32& nx, f32& ny);

}  // namespace LyN::MotionLibrary
