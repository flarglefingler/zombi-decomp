#include "FIRe/ScaleRotation.h"

#include "FIRe/ActionScript/X87.h"
#include "FIRe/Tessellation/trig.h"

namespace LyN::FIRe {

namespace {

constexpr f64 kUnit = 1.52587890625e-05;  // 2^-16

i32 absolute(i32 v) { return i32(u32(v ^ (v >> 31)) - u32(v >> 31)); }

// |element| x 100 as an int, times 2^-16 (the length of an axis with a zero off-element)
f64 axisLength(i32 element) { return f64(i32(u32(absolute(element)) * 100u)) * kUnit; }

// 0xB04130's table is indexed by the ratio of the shorter to the longer of the magnitudes; with an
// element of -2^31 (its magnitude negative as a signed int) the exe's index runs past the table into
// other data, which no shipped matrix or script's number reaches (a scale of 32768 times); clamped here
f64 hypotLength(i32 x, i32 y) {
    if (x == i32(0x80000000u)) x = 0x7FFFFFFF;
    if (y == i32(0x80000000u)) y = 0x7FFFFFFF;
    return f64(i32(u32(Tessellation::hypot16(x, y)) * 100u)) * kUnit;
}

// ftol(value x 65536) with the multiplication in the registers
i32 fixedOf(f64 value) {
    const ActionScript::x87::Precision p = ActionScript::x87::precision();
    return ActionScript::x87::ftol(ActionScript::x87::Extended::mul(
        ActionScript::x87::Extended::fromDouble(value), ActionScript::x87::Extended::fromDouble(65536.0), p));
}

// ftol(percent / 100 x 65536)
i32 fixedOfPercent(f64 percent) {
    const ActionScript::x87::Precision p = ActionScript::x87::precision();
    const ActionScript::x87::Extended scale = ActionScript::x87::Extended::div(
        ActionScript::x87::Extended::fromDouble(percent), ActionScript::x87::Extended::fromDouble(100.0), p);

    return ActionScript::x87::ftol(
        ActionScript::x87::Extended::mul(scale, ActionScript::x87::Extended::fromDouble(65536.0), p));
}

i32 negated(i32 v) { return i32(0u - u32(v)); }

}  // namespace

ScaleRotation scaleRotationOf(const Matrix& m) {
    ScaleRotation s;
    if (m.b == 0) {
        s.xscale = axisLength(m.a);
        s.rotation16 = (0 < m.a ? 0 : -1) & 0xB40000;
    } else {
        s.xscale = hypotLength(m.a, m.b);
        s.rotation16 = Tessellation::atan16(m.b, m.a);
    }

    s.rotation = f64(s.rotation16) * kUnit;
    if (m.c == 0) {
        s.yscale = axisLength(m.d);
        s.yRotation16 = (0 < m.d ? 0 : -1) & 0xB40000;
    } else {
        s.yscale = hypotLength(m.c, m.d);
        s.yRotation16 = Tessellation::atan16(negated(m.c), m.d);
    }

    return s;
}

Matrix matrixFromScaleRotation(const Matrix& current, const ScaleRotation& s) {
    const i32 xscale = fixedOfPercent(s.xscale);
    const i32 yscale = fixedOfPercent(s.yscale);
    const i32 angle = fixedOf(s.rotation);
    const i32 skewed = i32(u32(s.skew16()) + u32(angle));
    Matrix m = current;

    m.a = fixedMultiply(xscale, Tessellation::cos16(angle));
    m.b = fixedMultiply(Tessellation::sin16(angle), xscale);
    m.c = negated(fixedMultiply(yscale, Tessellation::sin16(skewed)));
    m.d = fixedMultiply(Tessellation::cos16(skewed), yscale);

    return m;
}

Matrix unitScaleMatrix(const Matrix& current, const ScaleRotation& s) {
    const i32 angle = fixedOf(s.rotation);
    const i32 skewed = i32(u32(s.skew16()) + u32(angle));
    Matrix m = current;

    m.a = fixedMultiply(Matrix::kOne, Tessellation::cos16(angle));
    m.b = fixedMultiply(Matrix::kOne, Tessellation::sin16(angle));
    m.c = negated(fixedMultiply(Matrix::kOne, Tessellation::sin16(skewed)));
    m.d = fixedMultiply(Matrix::kOne, Tessellation::cos16(skewed));

    return m;
}

}  // namespace LyN::FIRe
