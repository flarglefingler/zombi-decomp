#pragma once

#include "core/math.h"

// MTH's 4x4 matrices as the skeleton uses them (JD4 MTH_tt_Matrix): rows X, Y, Z (the axes) and T
// (the translation), row vectors, which is core::Mat4's storage (m[0..3] X, m[12..15] T). The
// exe's operation order; built with -ffp-contract=off.
namespace mth {

// 0x4B0A90: the inverse of an affine matrix: the 3x3 by cofactors over the determinant
// ((m0·c00 + m1·c10) + m2·c20; identity when it's 0), T' = −T through it.
core::Mat4 invertAffine(const core::Mat4& m);
// 0x4B0EE0: a × b (row vectors: a's rows through b), the 3x3 and T; the last column (0, 0, 0, 1).
core::Mat4 mul(const core::Mat4& a, const core::Mat4& b);

}  // namespace mth
