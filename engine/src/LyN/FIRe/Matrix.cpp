#include "FIRe/Matrix.h"

#include <cmath>

#include "FIRe/ActionScript/X87.h"
#include "FIRe/Tessellation/trig.h"

// Matrix (source): see the parts below.
// Folded together in wave 5 from the files below (docs/after-finishing/target-structure.csv); each part keeps its
// own comments, addresses and markers:
//   Matrix.cpp                         (no class of its own)
//   ScaleRotation.cpp                  (no class of its own)

namespace LyN::FIRe {

namespace {

// The exe's words are 32-bit and wrap: the products are done on unsigned values
u32 lowHalf(i32 x) { return u32(x) & 0xFFFF; }
i32 highHalf(i32 x) { return i32(i16(u32(x) >> 16)); }

// (x << 16) / y, the signed 64-bit division __alldiv does, the low 32 bits (0xADE030 without the
// divisor guard)
i32 divide64(i32 x, i32 y) {
    const i64 numerator = i64(x) * 65536;
    return i32(u32(u64(numerator / i64(y))));
}

// The shift 0xB03510 applies to the elements to bring them to its working scale (a left shift, or an
// arithmetic right shift for a negative count; the counts wrap at 32 as the x86's do)
i32 shifted(i32 x, i32 count) {
    if (count < 0) return x >> (u32(-count) & 31);
    return i32(u32(x) << (u32(count) & 31));
}

// 0xB04B70: x * y >> bits (bits 1 to 31) on the halves of the factors, rounding by half
i32 multiplyShifted(i32 x, i32 y, i32 bits) {
    const u32 xl = lowHalf(x), yl = lowHalf(y);
    const i32 xh = highHalf(x), yh = highHalf(y);
    if (bits > 16) {
        const u32 high = u32(xh) * u32(yh) << (u32(32 - bits) & 31);
        const u32 sum = (u32(1) << (u32(bits - 17) & 31)) + ((xl * yl) >> 16) + yl * u32(xh) + xl * u32(yh);
        return i32(high + u32(i32(sum) >> (u32(bits - 16) & 31)));
    }

    const u32 low = ((u32(1) << (u32(bits - 1) & 31)) + xl * yl) >> (u32(bits) & 31);
    const u32 cross = (yl * u32(xh) + xl * u32(yh)) << (u32(16 - bits) & 31);
    const u32 high = u32(xh) * u32(yh) << (u32(32 - bits) & 31);

    return i32(low + cross + high);
}

// 0xB02E50: 0 for a zero numerator, else 0xADE030
i32 divideOrZero(i32 numerator, i32 divisor) {
    if (numerator == 0) return 0;
    return fixedDivide(numerator, divisor);
}

// a signed 32-bit product wrapping as the x86's IMUL does
i32 multiplyWrap(i32 x, i32 y) { return i32(u32(x) * u32(y)); }

i32 absolute(i32 x) {
    const i32 sign = x >> 31;
    return i32(u32(x ^ sign) - u32(sign));
}

}  // namespace

i32 toTwips(f64 pixels) {
    const f64 twips = pixels * 20.0;
    if (std::fabs(pixels) * 20.0 > 2147483647.0) return 0;
    return i32(twips);
}

i32 toFixed16(f64 value) {
    const f64 scaled = value * 65536.0;
    if (!(scaled >= -2147483648.0 && scaled < 2147483648.0)) return i32(0x80000000u);
    return i32(scaled);
}

i32 fixedMultiply(i32 x, i32 y) {
    const u32 xl = lowHalf(x), yl = lowHalf(y);
    const u32 xh = u32(highHalf(x)), yh = u32(highHalf(y));
    return i32(((xl * yl + 0x8000) >> 16) + yl * xh + xl * yh + (xh * yh << 16));
}

i32 fixedDivide(i32 x, i32 y) {
    if (y == 0x7FFFFFFF || y == i32(0x80000000u)) return 0;
    return divide64(x, y);
}

Matrix Matrix::concat(const Matrix& p1, const Matrix& p2) {
    Matrix r;
    auto sum = [](i32 x, i32 y, i32 z) { return i32(u32(x) + u32(y) + u32(z)); };
    r.a = sum(fixedMultiply(p1.a, p2.a), fixedMultiply(p1.b, p2.c), 0);
    r.d = sum(fixedMultiply(p1.d, p2.d), fixedMultiply(p1.c, p2.b), 0);
    r.b = sum(fixedMultiply(p1.a, p2.b), fixedMultiply(p1.b, p2.d), 0);
    r.c = sum(fixedMultiply(p1.c, p2.a), fixedMultiply(p1.d, p2.c), 0);
    r.tx = sum(fixedMultiply(p1.tx, p2.a), fixedMultiply(p1.ty, p2.c), p2.tx);
    r.ty = sum(fixedMultiply(p1.ty, p2.d), fixedMultiply(p1.tx, p2.b), p2.ty);

    // 0xB02EA0's short path (b and c of both zero) leaves the cross terms out: they are zero products
    return r;
}

Matrix Matrix::scaled(i32 factor) const {
    Matrix r;
    r.a = fixedMultiply(a, factor);
    r.d = fixedMultiply(d, factor);
    r.b = b == 0 ? 0 : fixedMultiply(b, factor);
    r.c = c == 0 ? 0 : fixedMultiply(c, factor);
    r.tx = fixedMultiply(tx, factor);
    r.ty = fixedMultiply(ty, factor);

    return r;
}

Matrix Matrix::inverse() const {
    Matrix r;
    if (b == 0 && c == 0) {
        // 0xB03510's diagonal case
        r.b = r.c = 0;
        if (a == 0 || d == 0) {
            r.a = r.d = 0;
            r.tx = r.ty = 0;
            return r;
        }

        r.a = fixedDivide(kOne, a);
        r.d = fixedDivide(kOne, d);
        r.tx = tx == 0 ? 0 : i32(0u - u32(fixedMultiply(kOne, fixedDivide(tx, a))));
        r.ty = ty == 0 ? 0 : i32(0u - u32(fixedMultiply(kOne, fixedDivide(ty, d))));

        return r;
    }

    // the elements' magnitude brings the working scale: the leading zeros of their OR, in sixes then ones
    u32 bits = u32(absolute(d)) | u32(absolute(a)) | u32(absolute(c)) | u32(absolute(b));
    if (bits != 0) {
        i32 zeros = 0;
        for (; (bits & 0xFF000000u) == 0; bits <<= 6) zeros += 6;
        for (; (bits & 0xE0000000u) == 0; bits <<= 1) zeros += 1;
        i32 scale = (0x10 - zeros) * 2;
        i32 det;
        if (scale < 1) {
            det = i32(u32(d) * u32(a) - u32(c) * u32(b));
            scale = 0;
        } else {
            det = i32(u32(multiplyShifted(a, d, scale)) - u32(multiplyShifted(b, c, scale)));
        }

        if (det != 0) {
            const i32 shift = 0x10 - scale;
            r.a = divideOrZero(shifted(d, shift), det);
            r.b = i32(0u - u32(divideOrZero(shifted(b, shift), det)));
            r.c = i32(0u - u32(divideOrZero(shifted(c, shift), det)));
            r.d = divideOrZero(shifted(a, shift), det);
            i32 vx = tx, vy = ty;
            r.applyVector(vx, vy, vx, vy);
            r.tx = i32(0u - u32(vx));
            r.ty = i32(0u - u32(vy));

            return r;
        }
    }

    return identity();
}

void Matrix::apply(i32 x, i32 y, i32& outX, i32& outY) const {
    i32 px = fixedMultiply(a, x);
    px = i32(u32(px) + u32(tx));
    if (c != 0) px = i32(u32(px) + u32(fixedMultiply(c, y)));
    i32 py = i32(u32(fixedMultiply(d, y)) + u32(ty));
    if (b != 0) py = i32(u32(py) + u32(fixedMultiply(b, x)));
    outX = px;
    outY = py;
}

void Matrix::applyVector(i32 x, i32 y, i32& outX, i32& outY) const {
    i32 px = fixedMultiply(a, x);
    if (c != 0) px = i32(u32(px) + u32(fixedMultiply(c, y)));
    i32 py = fixedMultiply(d, y);
    if (b != 0) py = i32(u32(py) + u32(fixedMultiply(b, x)));
    outX = px;
    outY = py;
}

Matrix computeStageMatrix(const StageRect& stage, const StageRect& display, u32 shift, u32 mode, const Matrix& user) {
    const i32 unit = i32(u32(1) << (shift & 31));  // sub-pixel units a pixel holds
    i32 x0 = display.xMin, x1 = display.xMax, y0 = display.yMin, y1 = display.yMax;
    if (x0 == i32(0x80000000u) || x1 == x0 || y1 == y0) {
        // no display: the stage's own size in pixels (twips / 20, truncating)
        x0 = stage.xMin / 20;
        x1 = stage.xMax / 20;
        y0 = stage.yMin / 20;
        y1 = stage.yMax / 20;
    }

    x0 = multiplyWrap(x0, unit);
    x1 = multiplyWrap(x1, unit);
    y0 = multiplyWrap(y0, unit);
    y1 = multiplyWrap(y1, unit);

    // the ratios (16.16): display units over stage twips, each extent at least 16
    i32 stageWidth = i32(u32(stage.xMax) - u32(stage.xMin));
    if (stageWidth < 0x11) stageWidth = 0x10;
    i32 displayWidth = i32(u32(x1) - u32(x0));
    if (displayWidth < 0x11) displayWidth = 0x10;
    i32 ratioX = (stageWidth == 0x7FFFFFFF || stageWidth == i32(0x80000000u)) ? 0 : divide64(displayWidth, stageWidth);

    i32 stageHeight = i32(u32(stage.yMax) - u32(stage.yMin));
    if (stageHeight < 0x11) stageHeight = 0x10;
    i32 displayHeight = i32(u32(y1) - u32(y0));
    if (displayHeight < 0x11) displayHeight = 0x10;
    i32 ratioY =
        (stageHeight == 0x7FFFFFFF || stageHeight == i32(0x80000000u)) ? 0 : divide64(displayHeight, stageHeight);

    i32 scaleX = ratioX, scaleY = ratioY;
    const u32 scaleMode = mode & 0xF;
    if (scaleMode == 0) {  // show all: the smaller ratio on both axes
        scaleX = scaleY = ratioY <= ratioX ? ratioY : ratioX;
    } else if (scaleMode == 1) {  // no border: the larger
        scaleX = scaleY = ratioX <= ratioY ? ratioY : ratioX;
    } else if (scaleMode == 3) {  // no scale: one pixel a pixel (unit 16.16 over 20 twips)
        scaleX = scaleY = i32((u32(unit) << 16)) / 20;
    }

    // the stage's anchor in twips and the display's in sub-pixel units: left / centre / right, top / centre / bottom
    i32 stageX = stage.xMin, displayX = x0;
    if ((mode & 0x10) == 0) {
        if ((mode & 0x20) == 0) {
            stageX = (stage.xMin + stage.xMax) >> 1;
            displayX = (x0 + x1) >> 1;
        } else {
            stageX = stage.xMax;
            displayX = x1;
        }
    }

    i32 stageY = stage.yMin, displayY = y0;
    if ((mode & 0x40) == 0) {
        if (mode & 0x80) {
            stageY = stage.yMax;
            displayY = y1;
        } else {
            stageY = (stage.yMin + stage.yMax) >> 1;
            displayY = (y0 + y1) >> 1;
        }
    }

    Matrix scale;
    scale.a = scaleX;
    scale.b = scale.c = 0;
    scale.d = scaleY;
    scale.tx = i32(u32(displayX) - u32(fixedMultiply(stageX, scaleX)));
    scale.ty = i32(u32(displayY) - u32(fixedMultiply(stageY, scaleY)));

    // then the player's own matrix (its translation in sub-pixel units), the result floored to whole pixels
    Matrix own = user;
    own.tx = multiplyWrap(own.tx, unit);
    own.ty = multiplyWrap(own.ty, unit);
    Matrix m = Matrix::concat(scale, own);
    m.tx &= ~(unit - 1);
    m.ty &= ~(unit - 1);

    return m;
}

Affine deviceMatrix(const Matrix& world) {
    const f32 element = 1.0f / f32(Matrix::kOne << kSubPixelShift);  // 16.16 sub-pixel units per twip
    const f32 unit = 1.0f / f32(1 << kSubPixelShift);
    Affine m;

    m.a = f32(world.a) * element;
    m.b = f32(world.b) * element;
    m.c = f32(world.c) * element;
    m.d = f32(world.d) * element;
    m.tx = f32(world.tx) * unit;
    m.ty = f32(world.ty) * unit;

    return m;
}

namespace {

constexpr f64 kUnit = 1.52587890625e-05;  // 2^-16

i32 absoluteElement(i32 v) { return i32(u32(v ^ (v >> 31)) - u32(v >> 31)); }

// |element| x 100 as an int, times 2^-16 (the length of an axis with a zero off-element)
f64 axisLength(i32 element) { return f64(i32(u32(absoluteElement(element)) * 100u)) * kUnit; }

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
