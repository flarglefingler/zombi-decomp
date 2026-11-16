#pragma once

#include "Gear/Core/Types.h"

// The scale a shape's mesh is built at (docs/formats/fire.md 8.7). The matrix is FIRe's, twips to
// quarter pixels, its four elements in 16.16.
namespace LyN::FIRe::Tessellation {

// 0xB53950: the square root of the matrix's determinant, |a d - b c|, as 16.16
u32 matrixScale(const i32 matrix[4]);

// 0xB539F0: the exponent of the cached scale (the first one asked for) that a request goes to:
// 0 up to twice it (and down to half of it), then 1, 2, ... where the request is more than that
// doubled, and -1, -2, ... below
int scaleExponent(i32 request, i32 cached);

// 0xB539B0: the cached scale shifted by the exponent, within 0x20 and 0x8000000
i32 scaleAtExponent(i32 cached, int exponent);

// 0xB3C8E0 (0xAA21D0 of (0, 1, scale)): 2^32 / scale, the factor that takes the mesh back to twips
// (x 1 / 65536)
u32 inverseScale(i32 scale);

}  // namespace LyN::FIRe::Tessellation
