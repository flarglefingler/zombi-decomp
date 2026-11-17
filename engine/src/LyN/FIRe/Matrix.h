#pragma once

#include "Gear/Types.h"

// FIRe's matrices (docs/formats/fire.md 8.13), the 16.16 integer arithmetic of the exe's own matrix code.
// Matrix: the six-integer matrix with its product, inverse and point transforms. StageRect: a rectangle of the
// stage or the display. Affine: the float matrix the render device takes. ScaleRotation: a display object's
// _xscale / _yscale / _rotation, with the functions that read them from a matrix and build the matrix back.
// Was: Matrix.h / ScaleRotation.h.

namespace LyN::FIRe {

// FIRe's matrix (docs/formats/fire.md 8.13): six 32-bit integers, 24 bytes: a, b, c, d in 16.16 fixed
// point and the translation tx, ty in whole units (twips in a node's own matrix; the stage's matrix
// maps twips to quarter pixels, 0xADF8F0, so a world matrix is in quarter pixels). The SWF's MATRIX
// record is this representation exactly (16.16 scale and rotate-skew, twip translation). Every function
// below is the exe's integer code and is checked against it by `zd_fire --matrix-check` and
// tools/fire_matrix_golden.py (regress fire_matrix).
//
// x' = a x + c y + tx, y' = b x + d y + ty (the exe's words [0] to [5] are a, b, c, d, tx, ty).
struct Matrix {
    static constexpr i32 kOne = 0x10000;

    i32 a = kOne;
    i32 b = 0;
    i32 c = 0;
    i32 d = kOne;
    i32 tx = 0;
    i32 ty = 0;

    // 0xB034D0: {0x10000, 0, 0, 0x10000, 0, 0}
    static Matrix identity() { return {}; }

    // 0xB02EA0: `first` applied first, then `second`, each product on the 16-bit halves of its factors
    // (the low halves' product rounded by 0x8000 and shifted, the others summed), 32-bit wrapping; the
    // translation is summed as whole units
    static Matrix concat(const Matrix& first, const Matrix& second);

    // this after `inner`: (this * inner)(p) = this(inner(p)), i.e. concat(inner, this) as the draw's
    // world = local then parent
    Matrix operator*(const Matrix& inner) const { return concat(inner, *this); }

    // 0xB03510, with its helpers 0xB04B70, 0xB02E50, 0xADE030, 0xADC920 and 0xB032E0: the inverse; a
    // matrix with no determinant (after scaling it to the high bits) gives the identity, and a
    // diagonal one (b = c = 0) divides its elements directly
    Matrix inverse() const;

    // 0xB03BC0: the point (x, y) through the matrix, in integers
    void apply(i32 x, i32 y, i32& outX, i32& outY) const;

    // 0xB032E0: the vector (x, y) through the matrix without its translation
    void applyVector(i32 x, i32 y, i32& outX, i32& outY) const;

    bool operator==(const Matrix& other) const {
        return a == other.a && b == other.b && c == other.c && d == other.d && tx == other.tx && ty == other.ty;
    }

    // The elements as numbers (16.16 elements / 65536) for the places that work in floating point
    // (the scripts' scale and rotation, the display's float matrix)
    f64 aReal() const { return f64(a) / kOne; }
    f64 bReal() const { return f64(b) / kOne; }
    f64 cReal() const { return f64(c) / kOne; }
    f64 dReal() const { return f64(d) / kOne; }

    // 0xB049A0: every element multiplied by a 16.16 factor (the stage's matrix by 0x4000 takes
    // quarter pixels to pixels, 0xADCE50)
    Matrix scaled(i32 factor) const;
};

// A number of pixels as the whole twips a node's translation holds (0xAFDAE0 cases 0 and 1: x20
// truncated by __ftol2, 0 when its magnitude x 20 comes over 2147483647)
i32 toTwips(f64 pixels);

// A number as 16.16 by x87 truncation (value x 65536 through __ftol2_sse, 0xAA23A0: an out-of-range
// value or NaN gives 0x80000000)
i32 toFixed16(f64 value);

// 0xADC920: the 16.16 product of two fixed-point numbers, rounded as the exe's (the low halves'
// product + 0x8000 >> 16, plus the cross terms, plus the high halves' << 16; 32-bit wrapping)
i32 fixedMultiply(i32 x, i32 y);

// 0xADE030: (x << 16) / y as a 64-bit signed division, the low 32 bits; 0 for a divisor of
// 0x7FFFFFFF or 0x80000000
i32 fixedDivide(i32 x, i32 y);

// The stage's matrix (0xADF8F0 for the scale modes, align bits and rounding): the movie's stage
// rectangle (twips) fitted to the display rectangle (pixels; 0x80000000 or an empty one for none:
// the stage's own size) in 1 << shift sub-pixel units per pixel (2: quarter pixels), by the scale
// mode (the low nibble: 0 shows all of the stage, 1 fills the display, 3 keeps the size, otherwise
// each axis alone), aligned by the mode's bits (0x10 left, 0x20 right, 0x40 top, 0x80 bottom, else
// centred), the translation floored to whole pixels, then followed by the player's own matrix
// (`user`, its translation in pixels, taken to sub-pixel units as the exe does)
struct StageRect {
    i32 xMin = 0;
    i32 xMax = 0;
    i32 yMin = 0;
    i32 yMax = 0;
};

Matrix computeStageMatrix(const StageRect& stage, const StageRect& display, u32 shift, u32 mode, const Matrix& user);

// FIRe's sub-pixel unit: the device keeps vertices in quarter pixels (the device byte +0x12E is 4,
// 1 << 2), which the stage's matrix and so every world matrix is in
constexpr u32 kSubPixelShift = 2;

// A float affine for the render device and the texture coordinates: x' = a x + c y + tx,
// y' = b x + d y + ty
struct Affine {
    f32 a = 1;
    f32 b = 0;
    f32 c = 0;
    f32 d = 1;
    f32 tx = 0;
    f32 ty = 0;

    void apply(f32 x, f32 y, f32& outX, f32& outY) const {
        outX = a * x + c * y + tx;
        outY = b * x + d * y + ty;
    }
};

// A world matrix (16.16 twips to sub-pixel units, the translation in sub-pixel units) as the float
// matrix of twips to the display's pixels
Affine deviceMatrix(const Matrix& world);

// A display object's _xscale, _yscale and _rotation (docs/formats/fire.md 8.13). FIRe keeps them in the
// object's script side, beside its matrix: three doubles (the scales in percent, the rotation in degrees:
// +0x30, +0x38, +0x28) and the x axis' and y axis' angles as 16.16 degrees (+0x8C, +0x90). The timeline's
// matrices refresh them (0xAEA030); a script's set stores its number as it is and rebuilds the matrix
// (0xAED0A0). Both are checked against the exe by `zd_fire --matrix-check`.
struct ScaleRotation {
    f64 xscale = 100;
    f64 yscale = 100;
    f64 rotation = 0;

    // the x axis' and the y axis' angles (+0x8C, +0x90)
    i32 rotation16 = 0;
    i32 yRotation16 = 0;

    i32 skew16() const { return i32(u32(yRotation16) - u32(rotation16)); }
};

// 0xAEA030: the x axis' length (a, b) as percent and its angle, the y axis' (c, d) likewise. An axis with
// nothing off it (b, or c, zero) has |a| (|d|) x 100 as an int for its length and an angle of 0 or 180
// degrees (0 for a positive element); else the length is 0xB04130's and the angle 0xB44050's (the y
// axis' from (-c, d)). The degrees double is the 16.16 angle x 2^-16.
ScaleRotation scaleRotationOf(const Matrix& matrix);

// The tail of 0xAED0A0, which every scale and rotation set ends in: the matrix's a, b, c, d from the three
// numbers. The scales are ftol(scale / 100 x 65536) and the angle ftol(rotation x 65536), in the x87's
// registers at the precision in force; a = xscale cos(angle), b = xscale sin(angle), c = -yscale
// sin(angle + skew), d = yscale cos(angle + skew) as 16.16 products (0xADC920), the skew being the two
// kept angles' difference. The translation is left as it is.
Matrix matrixFromScaleRotation(const Matrix& current, const ScaleRotation& scaleRotation);

// The a, b, c, d of 0xAED0A0's _width / _height branch before it measures: the unit scales at the
// kept angles
Matrix unitScaleMatrix(const Matrix& current, const ScaleRotation& scaleRotation);

}  // namespace LyN::FIRe
