#include "FIRe/Matrix.h"

#include <cmath>

#include "FIRe/ActionScript/X87.h"
#include "FIRe/Tessellation/Fix16Math.h"

// FIRe's matrices as the exe computes them (docs/formats/fire.md 8.13): the 16.16 integer arithmetic of the
// Matrix class (product, inverse, point and vector transforms, the stage's matrix, the device's float matrix)
// and the conversions between a matrix and a display object's _xscale / _yscale / _rotation (ScaleRotation).
// Every product and quotient is done on 32-bit wrapping words as the exe's code does; the names of the masks and
// the shifts below say what each step of that arithmetic is.
// Was: Matrix.cpp / ScaleRotation.cpp (their headers Matrix.h / ScaleRotation.h are folded into Matrix.h).
// Specified by docs/formats/fire.md 8.13.

namespace LyN::FIRe {

namespace {

namespace x87 = ActionScript::x87;

// The 32-bit words of the exe's arithmetic
constexpr u32 kLowHalfMask = 0xFFFF;  // the low 16 bits of a word
constexpr i32 kHalfBits = 16;         // the width of a half: the halves' shifts and the 16.16 point
constexpr i32 kWordBits = 32;
constexpr u32 kShiftCountMask = 31;  // the x86 shifts wrap their counts at 32
constexpr u32 kRoundHalf = 0x8000;   // half of a half's range: the product's rounding (0xADC920)
constexpr i32 kInt32Max = 0x7FFFFFFF;
constexpr u32 kInt32MinBits = 0x80000000u;  // -2^31 as bits; the x87's "integer indefinite" result

// 0xB03510's working scale of the elements (the inverse)
constexpr u32 kTopByteMask = 0xFF000000u;       // the leading-zero count's coarse test, six bits a step
constexpr u32 kTopThreeBitsMask = 0xE0000000u;  // its fine test, one bit a step
constexpr i32 kCoarseZeroStep = 6;
constexpr i32 kInverseScaleBase = 0x10;  // the working scale is (0x10 - leading zeros) * 2, then 0x10 - scale

// The twip: a pixel is 20 of them (0xAFDAE0, the stage's own size in pixels)
constexpr i32 kTwipsPerPixel = 20;
constexpr f64 kInt32MaxDouble = 2147483647.0;
constexpr f64 kInt32MinDouble = -2147483648.0;
constexpr f64 kInt32RangeDouble = 2147483648.0;  // 2^31, the exclusive top of an int
constexpr f64 kFixedOneDouble = 65536.0;         // the 16.16 one as a double

// The stage's matrix (0xADF8F0): the least extent of the stage and of the display (16 units), the scale mode in
// the low nibble of `mode`, the align bits above it. An extent under 0x11 (below kMinExtent + 1) is set to 0x10
constexpr i32 kMinExtent = 0x10;
constexpr u32 kScaleModeMask = 0xF;
constexpr u32 kScaleModeShowAll = 0;
constexpr u32 kScaleModeNoBorder = 1;
constexpr u32 kScaleModeNoScale = 3;
constexpr u32 kAlignLeftBit = 0x10;
constexpr u32 kAlignRightBit = 0x20;
constexpr u32 kAlignTopBit = 0x40;
constexpr u32 kAlignBottomBit = 0x80;

// The scale and rotation of an axis (0xAEA030)
constexpr u32 kPercentScale = 100u;               // an axis' length in percent
constexpr f64 kPercentDivisor = 100.0;            // a percent as a number (0xAED0A0)
constexpr i32 kHalfTurn16 = 0xB40000;             // 180 degrees as a 16.16 angle (0xB4 = 180)
constexpr f64 kOneOver65536 = 1.52587890625e-05;  // 2^-16, a 16.16 number's value of its low bit

// The exe's words are 32-bit and wrap: the products are done on unsigned values
u32 lowHalf(i32 x) { return u32(x) & kLowHalfMask; }
i32 highHalf(i32 x) { return i32(i16(u32(x) >> kHalfBits)); }

// (x << 16) / y, the signed 64-bit division __alldiv does, the low 32 bits (0xADE030 without the
// divisor guard)
i32 divide64(i32 x, i32 y) {
    const i64 numerator = i64(x) * i64(Matrix::kOne);

    return i32(u32(u64(numerator / i64(y))));
}

// The shift 0xB03510 applies to the elements to bring them to its working scale (a left shift, or an
// arithmetic right shift for a negative count; the counts wrap at 32 as the x86's do)
i32 shifted(i32 x, i32 count) {
    if (count < 0) return x >> (u32(-count) & kShiftCountMask);

    return i32(u32(x) << (u32(count) & kShiftCountMask));
}

// 0xB04B70: x * y >> bits (bits 1 to 31) on the halves of the factors, rounding by half
i32 multiplyShifted(i32 x, i32 y, i32 bits) {
    const u32 xLow = lowHalf(x);
    const u32 yLow = lowHalf(y);
    const i32 xHigh = highHalf(x);
    const i32 yHigh = highHalf(y);

    if (bits > kHalfBits) {
        const u32 high = u32(xHigh) * u32(yHigh) << (u32(kWordBits - bits) & kShiftCountMask);
        const u32 sum = (u32(1) << (u32(bits - (kHalfBits + 1)) & kShiftCountMask)) + ((xLow * yLow) >> kHalfBits) +
                        yLow * u32(xHigh) + xLow * u32(yHigh);

        return i32(high + u32(i32(sum) >> (u32(bits - kHalfBits) & kShiftCountMask)));
    }

    const u32 low = ((u32(1) << (u32(bits - 1) & kShiftCountMask)) + xLow * yLow) >> (u32(bits) & kShiftCountMask);
    const u32 cross = (yLow * u32(xHigh) + xLow * u32(yHigh)) << (u32(kHalfBits - bits) & kShiftCountMask);
    const u32 high = u32(xHigh) * u32(yHigh) << (u32(kWordBits - bits) & kShiftCountMask);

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

i32 negated(i32 value) { return i32(0u - u32(value)); }

// |element| x 100 as an int, times 2^-16 (the length of an axis with a zero off-element)
f64 axisLength(i32 element) { return f64(i32(u32(absolute(element)) * kPercentScale)) * kOneOver65536; }

// 0xB04130's table is indexed by the ratio of the shorter to the longer of the magnitudes; with an
// element of -2^31 (its magnitude negative as a signed int) the exe's index runs past the table into
// other data, which no shipped matrix or script's number reaches (a scale of 32768 times); clamped here
f64 hypotLength(i32 x, i32 y) {
    if (x == i32(kInt32MinBits)) x = kInt32Max;
    if (y == i32(kInt32MinBits)) y = kInt32Max;

    return f64(i32(u32(Tessellation::hypot16(x, y)) * kPercentScale)) * kOneOver65536;
}

// ftol(value x 65536) with the multiplication in the registers. The calls stay nested as the exe's sequence is:
// named intermediates for the x87 values change the stack slots the compiler gives them (checked)
i32 fixedOf(f64 value) {
    const x87::Precision precision = x87::precision();

    return x87::ftol(
        x87::Extended::mul(x87::Extended::fromDouble(value), x87::Extended::fromDouble(kFixedOneDouble), precision));
}

// ftol(percent / 100 x 65536)
i32 fixedOfPercent(f64 percent) {
    const x87::Precision precision = x87::precision();
    const x87::Extended scale =
        x87::Extended::div(x87::Extended::fromDouble(percent), x87::Extended::fromDouble(kPercentDivisor), precision);

    return x87::ftol(x87::Extended::mul(scale, x87::Extended::fromDouble(kFixedOneDouble), precision));
}

}  // namespace

i32 toTwips(f64 pixels) {
    const f64 twips = pixels * f64(kTwipsPerPixel);
    if (std::fabs(pixels) * f64(kTwipsPerPixel) > kInt32MaxDouble) return 0;

    return i32(twips);
}

i32 toFixed16(f64 value) {
    const f64 scaled = value * kFixedOneDouble;
    if (!(scaled >= kInt32MinDouble && scaled < kInt32RangeDouble)) return i32(kInt32MinBits);

    return i32(scaled);
}

i32 fixedMultiply(i32 x, i32 y) {
    const u32 xLow = lowHalf(x);
    const u32 yLow = lowHalf(y);
    const u32 xHigh = u32(highHalf(x));
    const u32 yHigh = u32(highHalf(y));

    return i32(((xLow * yLow + kRoundHalf) >> kHalfBits) + yLow * xHigh + xLow * yHigh + (xHigh * yHigh << kHalfBits));
}

i32 fixedDivide(i32 x, i32 y) {
    if (y == kInt32Max || y == i32(kInt32MinBits)) return 0;

    return divide64(x, y);
}

Matrix Matrix::concat(const Matrix& first, const Matrix& second) {
    Matrix result;
    auto wrappingSum = [](i32 addend1, i32 addend2, i32 addend3) {
        return i32(u32(addend1) + u32(addend2) + u32(addend3));
    };

    result.a = wrappingSum(fixedMultiply(first.a, second.a), fixedMultiply(first.b, second.c), 0);
    result.d = wrappingSum(fixedMultiply(first.d, second.d), fixedMultiply(first.c, second.b), 0);
    result.b = wrappingSum(fixedMultiply(first.a, second.b), fixedMultiply(first.b, second.d), 0);
    result.c = wrappingSum(fixedMultiply(first.c, second.a), fixedMultiply(first.d, second.c), 0);
    result.tx = wrappingSum(fixedMultiply(first.tx, second.a), fixedMultiply(first.ty, second.c), second.tx);
    result.ty = wrappingSum(fixedMultiply(first.ty, second.d), fixedMultiply(first.tx, second.b), second.ty);

    // 0xB02EA0's short path (b and c of both zero) leaves the cross terms out: they are zero products
    return result;
}

Matrix Matrix::scaled(i32 factor) const {
    Matrix result;

    result.a = fixedMultiply(a, factor);
    result.d = fixedMultiply(d, factor);
    result.b = b == 0 ? 0 : fixedMultiply(b, factor);
    result.c = c == 0 ? 0 : fixedMultiply(c, factor);
    result.tx = fixedMultiply(tx, factor);
    result.ty = fixedMultiply(ty, factor);

    return result;
}

Matrix Matrix::inverse() const {
    Matrix result;

    if (b == 0 && c == 0) {
        // 0xB03510's diagonal case
        result.b = result.c = 0;
        if (a == 0 || d == 0) {
            result.a = result.d = 0;
            result.tx = result.ty = 0;

            return result;
        }

        result.a = fixedDivide(kOne, a);
        result.d = fixedDivide(kOne, d);
        result.tx = tx == 0 ? 0 : negated(fixedMultiply(kOne, fixedDivide(tx, a)));
        result.ty = ty == 0 ? 0 : negated(fixedMultiply(kOne, fixedDivide(ty, d)));

        return result;
    }

    // the elements' magnitude brings the working scale: the leading zeros of their OR, in sixes then ones
    u32 bits = u32(absolute(d)) | u32(absolute(a)) | u32(absolute(c)) | u32(absolute(b));
    if (bits != 0) {
        i32 zeros = 0;
        for (; (bits & kTopByteMask) == 0; bits <<= kCoarseZeroStep) zeros += kCoarseZeroStep;
        for (; (bits & kTopThreeBitsMask) == 0; bits <<= 1) zeros += 1;

        i32 scale = (kInverseScaleBase - zeros) * 2;
        i32 determinant;
        if (scale < 1) {
            determinant = i32(u32(d) * u32(a) - u32(c) * u32(b));
            scale = 0;
        } else {
            determinant = i32(u32(multiplyShifted(a, d, scale)) - u32(multiplyShifted(b, c, scale)));
        }

        if (determinant != 0) {
            const i32 shift = kInverseScaleBase - scale;

            result.a = divideOrZero(shifted(d, shift), determinant);
            result.b = negated(divideOrZero(shifted(b, shift), determinant));
            result.c = negated(divideOrZero(shifted(c, shift), determinant));
            result.d = divideOrZero(shifted(a, shift), determinant);

            i32 vectorX = tx;
            i32 vectorY = ty;
            result.applyVector(vectorX, vectorY, vectorX, vectorY);
            result.tx = negated(vectorX);
            result.ty = negated(vectorY);

            return result;
        }
    }

    return identity();
}

void Matrix::apply(i32 x, i32 y, i32& outX, i32& outY) const {
    i32 pointX = fixedMultiply(a, x);
    pointX = i32(u32(pointX) + u32(tx));
    if (c != 0) pointX = i32(u32(pointX) + u32(fixedMultiply(c, y)));

    i32 pointY = i32(u32(fixedMultiply(d, y)) + u32(ty));
    if (b != 0) pointY = i32(u32(pointY) + u32(fixedMultiply(b, x)));

    outX = pointX;
    outY = pointY;
}

void Matrix::applyVector(i32 x, i32 y, i32& outX, i32& outY) const {
    i32 vectorX = fixedMultiply(a, x);
    if (c != 0) vectorX = i32(u32(vectorX) + u32(fixedMultiply(c, y)));

    i32 vectorY = fixedMultiply(d, y);
    if (b != 0) vectorY = i32(u32(vectorY) + u32(fixedMultiply(b, x)));

    outX = vectorX;
    outY = vectorY;
}

Matrix computeStageMatrix(const StageRect& stage, const StageRect& display, u32 shift, u32 mode, const Matrix& user) {
    const i32 unit = i32(u32(1) << (shift & kShiftCountMask));  // sub-pixel units a pixel holds

    i32 displayLeft = display.xMin;
    i32 displayRight = display.xMax;
    i32 displayTop = display.yMin;
    i32 displayBottom = display.yMax;

    if (displayLeft == i32(kInt32MinBits) || displayRight == displayLeft || displayBottom == displayTop) {
        // no display: the stage's own size in pixels (twips / 20, truncating)
        displayLeft = stage.xMin / kTwipsPerPixel;
        displayRight = stage.xMax / kTwipsPerPixel;
        displayTop = stage.yMin / kTwipsPerPixel;
        displayBottom = stage.yMax / kTwipsPerPixel;
    }

    displayLeft = multiplyWrap(displayLeft, unit);
    displayRight = multiplyWrap(displayRight, unit);
    displayTop = multiplyWrap(displayTop, unit);
    displayBottom = multiplyWrap(displayBottom, unit);

    // the ratios (16.16): display units over stage twips, each extent at least 16
    i32 stageWidth = i32(u32(stage.xMax) - u32(stage.xMin));
    if (stageWidth < kMinExtent + 1) stageWidth = kMinExtent;

    i32 displayWidth = i32(u32(displayRight) - u32(displayLeft));
    if (displayWidth < kMinExtent + 1) displayWidth = kMinExtent;

    i32 ratioX = (stageWidth == kInt32Max || stageWidth == i32(kInt32MinBits)) ? 0 : divide64(displayWidth, stageWidth);

    i32 stageHeight = i32(u32(stage.yMax) - u32(stage.yMin));
    if (stageHeight < kMinExtent + 1) stageHeight = kMinExtent;

    i32 displayHeight = i32(u32(displayBottom) - u32(displayTop));
    if (displayHeight < kMinExtent + 1) displayHeight = kMinExtent;

    i32 ratioY =
        (stageHeight == kInt32Max || stageHeight == i32(kInt32MinBits)) ? 0 : divide64(displayHeight, stageHeight);

    i32 scaleX = ratioX;
    i32 scaleY = ratioY;
    const u32 scaleMode = mode & kScaleModeMask;

    if (scaleMode == kScaleModeShowAll) {  // show all: the smaller ratio on both axes
        scaleX = scaleY = ratioY <= ratioX ? ratioY : ratioX;
    } else if (scaleMode == kScaleModeNoBorder) {  // no border: the larger
        scaleX = scaleY = ratioX <= ratioY ? ratioY : ratioX;
    } else if (scaleMode == kScaleModeNoScale) {  // no scale: one pixel a pixel (unit 16.16 over 20 twips)
        scaleX = scaleY = i32((u32(unit) << kHalfBits)) / kTwipsPerPixel;
    }

    // the stage's anchor in twips and the display's in sub-pixel units: left / centre / right, top / centre / bottom
    i32 stageX = stage.xMin;
    i32 displayX = displayLeft;
    if ((mode & kAlignLeftBit) == 0) {
        if ((mode & kAlignRightBit) == 0) {
            stageX = (stage.xMin + stage.xMax) >> 1;
            displayX = (displayLeft + displayRight) >> 1;
        } else {
            stageX = stage.xMax;
            displayX = displayRight;
        }
    }

    i32 stageY = stage.yMin;
    i32 displayY = displayTop;
    if ((mode & kAlignTopBit) == 0) {
        if (mode & kAlignBottomBit) {
            stageY = stage.yMax;
            displayY = displayBottom;
        } else {
            stageY = (stage.yMin + stage.yMax) >> 1;
            displayY = (displayTop + displayBottom) >> 1;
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

    Matrix result = Matrix::concat(scale, own);
    result.tx &= ~(unit - 1);
    result.ty &= ~(unit - 1);

    return result;
}

Affine deviceMatrix(const Matrix& world) {
    const f32 element = 1.0f / f32(Matrix::kOne << kSubPixelShift);  // 16.16 sub-pixel units per twip
    const f32 unit = 1.0f / f32(1 << kSubPixelShift);
    Affine result;

    result.a = f32(world.a) * element;
    result.b = f32(world.b) * element;
    result.c = f32(world.c) * element;
    result.d = f32(world.d) * element;
    result.tx = f32(world.tx) * unit;
    result.ty = f32(world.ty) * unit;

    return result;
}

ScaleRotation scaleRotationOf(const Matrix& matrix) {
    ScaleRotation result;

    if (matrix.b == 0) {
        result.xscale = axisLength(matrix.a);
        result.rotation16 = (0 < matrix.a ? 0 : -1) & kHalfTurn16;
    } else {
        result.xscale = hypotLength(matrix.a, matrix.b);
        result.rotation16 = Tessellation::atan16(matrix.b, matrix.a);
    }

    result.rotation = f64(result.rotation16) * kOneOver65536;
    if (matrix.c == 0) {
        result.yscale = axisLength(matrix.d);
        result.yRotation16 = (0 < matrix.d ? 0 : -1) & kHalfTurn16;
    } else {
        result.yscale = hypotLength(matrix.c, matrix.d);
        result.yRotation16 = Tessellation::atan16(negated(matrix.c), matrix.d);
    }

    return result;
}

Matrix matrixFromScaleRotation(const Matrix& current, const ScaleRotation& scaleRotation) {
    const i32 xScaleFixed = fixedOfPercent(scaleRotation.xscale);
    const i32 yScaleFixed = fixedOfPercent(scaleRotation.yscale);
    const i32 angle = fixedOf(scaleRotation.rotation);
    const i32 skewed = i32(u32(scaleRotation.skew16()) + u32(angle));
    Matrix result = current;

    result.a = fixedMultiply(xScaleFixed, Tessellation::cos16(angle));
    result.b = fixedMultiply(Tessellation::sin16(angle), xScaleFixed);
    result.c = negated(fixedMultiply(yScaleFixed, Tessellation::sin16(skewed)));
    result.d = fixedMultiply(Tessellation::cos16(skewed), yScaleFixed);

    return result;
}

Matrix unitScaleMatrix(const Matrix& current, const ScaleRotation& scaleRotation) {
    const i32 angle = fixedOf(scaleRotation.rotation);
    const i32 skewed = i32(u32(scaleRotation.skew16()) + u32(angle));
    Matrix result = current;

    result.a = fixedMultiply(Matrix::kOne, Tessellation::cos16(angle));
    result.b = fixedMultiply(Matrix::kOne, Tessellation::sin16(angle));
    result.c = negated(fixedMultiply(Matrix::kOne, Tessellation::sin16(skewed)));
    result.d = fixedMultiply(Matrix::kOne, Tessellation::cos16(skewed));

    return result;
}

}  // namespace LyN::FIRe
