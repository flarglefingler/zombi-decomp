#pragma once

#include "FIRe/Matrix.h"

// A display object's _xscale, _yscale and _rotation (docs/formats/fire.md 8.13). FIRe keeps them in the
// object's script side, beside its matrix: three doubles (the scales in percent, the rotation in degrees:
// +0x30, +0x38, +0x28) and the x axis' and y axis' angles as 16.16 degrees (+0x8C, +0x90). The timeline's
// matrices refresh them (0xAEA030); a script's set stores its number as it is and rebuilds the matrix
// (0xAED0A0). Both are checked against the exe by `zd_fire --matrix-check`.
namespace LyN::FIRe {

struct ScaleRotation {
    f64 xscale = 100, yscale = 100, rotation = 0;
    i32 rotation16 = 0, yRotation16 = 0;  // the x axis' and the y axis' angles (+0x8C, +0x90)
    i32 skew16() const { return i32(u32(yRotation16) - u32(rotation16)); }
};

// 0xAEA030: the x axis' length (a, b) as percent and its angle, the y axis' (c, d) likewise. An axis with
// nothing off it (b, or c, zero) has |a| (|d|) x 100 as an int for its length and an angle of 0 or 180
// degrees (0 for a positive element); else the length is 0xB04130's and the angle 0xB44050's (the y
// axis' from (-c, d)). The degrees double is the 16.16 angle x 2^-16.
ScaleRotation scaleRotationOf(const Matrix& m);

// The tail of 0xAED0A0, which every scale and rotation set ends in: the matrix's a, b, c, d from the three
// numbers. The scales are ftol(scale / 100 x 65536) and the angle ftol(rotation x 65536), in the x87's
// registers at the precision in force; a = xscale cos(angle), b = xscale sin(angle), c = -yscale
// sin(angle + skew), d = yscale cos(angle + skew) as 16.16 products (0xADC920), the skew being the two
// kept angles' difference. The translation is left as it is.
Matrix matrixFromScaleRotation(const Matrix& current, const ScaleRotation& s);

// The a, b, c, d of 0xAED0A0's _width / _height branch before it measures: the unit scales at the
// kept angles
Matrix unitScaleMatrix(const Matrix& current, const ScaleRotation& s);

}  // namespace LyN::FIRe
