#include "Math/Matrices.h"

#include <algorithm>
#include <bit>
#include <cmath>

#include "Math/Float.h"

// Matrices (source): MTH's matrix and quaternion routines (the declarations are in Matrices.h).
//  - Mat4 operations (invertAffine, mul, mulAffine, rigidInverse, mulRigidInverse, rotationFromAxisAngle,
//    fromYAxis, mul3x3, orthonormalize), each in the exe's operation order with the exe's address on its first line.
//  - The action tree's SSE quaternions (matrixToQuat, slerp, matrixInterp), computed lane by lane with the
//    rsqrtps estimates exact (docs/deviations.md #8).
//  - The scalar quaternions (slerp, quatMatrix, matrixQuat, eulerQuaternion), last in the file.
// The file is built with -ffp-contract=off. The scalar quaternions were an unflagged source whose multiply-adds the
// exe fuses, so they sit under their own `#pragma clang fp contract(on)` at the end: keep them last.
// Was: matrix.cpp (the Mat4 operations), matrix_interp.cpp (the SSE quaternions), quaternion.cpp (the scalar
// quaternions).
// Specified in docs/formats/animation.md (the action tree's magic box).

namespace LyN::Math {

namespace {

// A Mat4 is four rows of four floats: the axes X, Y, Z and the translation T (m[0..3] X, m[12..15] T).
constexpr int kRowSize = 4;                // floats per row
constexpr int kRowCount = 4;               // rows per matrix
constexpr int kAxisCount = 3;              // the rotation rows X, Y, Z
constexpr int kMatrixSize = 16;            // floats per matrix
constexpr int kTranslationRow = 3;         // the row index of T
constexpr int kXRowOffset = 0;             // the element offset of row X
constexpr int kYRowOffset = 4;             // the element offset of row Y
constexpr int kZRowOffset = 8;             // the element offset of row Z
constexpr int kTranslationRowOffset = 12;  // the element offset of row T

// The sine polynomial of slerp's sine (0xD0E0C0, 0xD0E0D0): sin(m) = m · (1 + c1·m² + c2·m⁴ + c3·m⁶ + c4·m⁸ +
// c5·m¹⁰) on m = min(|α|, π − |α|); the coefficients are the exe's single-precision values (near −1/3!, 1/5!,
// −1/7!, 1/9!, −1/11!), given here as their IEEE bit patterns.
constexpr f32 kPiRadians = std::bit_cast<f32>(0x40490FDBu);              // π
constexpr f32 kSinePolyM2Pow1 = std::bit_cast<f32>(0xBE2AAAABu);  // c1, the m² term
constexpr f32 kSinePolyM2Pow2 = std::bit_cast<f32>(0x3C088887u);  // c2, the m⁴ term
constexpr f32 kSinePolyM2Pow3 = std::bit_cast<f32>(0xB9500C03u);  // c3, the m⁶ term
constexpr f32 kSinePolyM2Pow4 = std::bit_cast<f32>(0x3638B94Fu);  // c4, the m⁸ term
constexpr f32 kSinePolyM2Pow5 = std::bit_cast<f32>(0xB2CD4CA8u);  // c5, the m¹⁰ term

// 0x498B70: (x·k, k·y, z·k), k = 1/√((x² + y²) + z²); a zero length gives zero
Gear::Vec3 normalize498(const Gear::Vec3& vector) {
    const f32 length = std::sqrt((vector.x * vector.x + vector.y * vector.y) + vector.z * vector.z);
    if (length == 0.0f) return {0.0f, 0.0f, 0.0f};

    const f32 scale = 1.0f / length;
    return {vector.x * scale, scale * vector.y, vector.z * scale};
}

// 0x498B10: a × b as (a.y·b.z − b.y·a.z, b.x·a.z − a.x·b.z, b.y·a.x − a.y·b.x)
Gear::Vec3 cross498(const Gear::Vec3& a, const Gear::Vec3& b) {
    return {a.y * b.z - b.y * a.z, b.x * a.z - a.x * b.z, b.y * a.x - a.y * b.x};
}

// The rsqrtps estimate, exact (docs/deviations.md #8)
f32 rsqrt(f32 x) { return 1.0f / std::sqrt(x); }

}  // namespace

Gear::Mat4 invertAffine(const Gear::Mat4& matrix) {
    // 0x4B0A90
    const f32* elements = matrix.m;

    // The cofactors c00, c10, c20 of the X row's elements m[0], m[1], m[2], kept for the determinant
    f32 c00 = elements[5] * elements[10] - elements[9] * elements[6];
    f32 c10 = elements[6] * elements[8] - elements[4] * elements[10];
    f32 c20 = elements[9] * elements[4] - elements[5] * elements[8];
    const f32 determinant = (elements[0] * c00 + elements[1] * c10) + elements[2] * c20;
    f32 result[kMatrixSize] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};

    if (determinant != 0.0f) {
        const f32 inverseDeterminant = 1.0f / determinant;
        result[0] = c00 * inverseDeterminant;
        result[8] = c20 * inverseDeterminant;
        result[1] = (elements[2] * elements[9] - elements[1] * elements[10]) * inverseDeterminant;
        result[4] = c10 * inverseDeterminant;
        result[2] = (elements[1] * elements[6] - elements[2] * elements[5]) * inverseDeterminant;
        result[6] = (elements[2] * elements[4] - elements[0] * elements[6]) * inverseDeterminant;
        result[9] = (elements[1] * elements[8] - elements[0] * elements[9]) * inverseDeterminant;
        result[10] = (elements[0] * elements[5] - elements[1] * elements[4]) * inverseDeterminant;
        result[5] = (elements[0] * elements[10] - elements[2] * elements[8]) * inverseDeterminant;
    }

    // T' = −T through the inverted 3x3
    const f32 negatedX = -elements[12];
    const f32 negatedY = -elements[13];
    const f32 negatedZ = -elements[14];

    result[12] = (negatedY * result[4] + negatedX * result[0]) + result[8] * negatedZ;
    result[13] = (negatedY * result[5] + negatedX * result[1]) + result[9] * negatedZ;
    result[14] = (negatedY * result[6] + negatedX * result[2]) + result[10] * negatedZ;

    Gear::Mat4 inverse;
    for (int i = 0; i < kMatrixSize; i++) {
        inverse.m[i] = result[i];
    }

    return inverse;
}

Gear::Mat4 mul(const Gear::Mat4& left, const Gear::Mat4& right) {
    // 0x4B0EE0
    Gear::Mat4 product;
    for (int i = 0; i < kRowCount; i++) {
        const int row = kRowSize * i;
        for (int j = 0; j < kAxisCount; j++) {
            f32 value = (left.m[row] * right.m[kXRowOffset + j] + left.m[row + 1] * right.m[kYRowOffset + j]) +
                        left.m[row + 2] * right.m[kZRowOffset + j];
            if (i == kTranslationRow) value = value + right.m[kTranslationRowOffset + j];
            product.m[row + j] = value;
        }
    }

    // (the original is a chain `m[3] = m[7] = m[11] = 0`, which stores right to left)
    product.m[11] = 0;
    product.m[7] = 0;
    product.m[3] = 0;
    product.m[15] = 1;

    return product;
}

Gear::Mat4 mulAffine(const Gear::Mat4& left, const Gear::Mat4& right) {
    // 0xB6AD40
    Gear::Mat4 product;
    for (int i = 0; i < kRowCount; i++) {
        const int row = kRowSize * i;
        for (int j = 0; j < kRowSize; j++) {
            f32 value = (left.m[row] * right.m[kXRowOffset + j] + left.m[row + 1] * right.m[kYRowOffset + j]) +
                        left.m[row + 2] * right.m[kZRowOffset + j];
            if (i == kTranslationRow) value = value + right.m[kTranslationRowOffset + j];
            product.m[row + j] = value;
        }
    }

    return product;
}

Gear::Mat4 rigidInverse(const Gear::Mat4& matrix) {
    // The 3x3 transposed (UNPCKLPS / UNPCKHPS with the table's (0, 0, 0, 1)): X' = (X.x, Y.x, Z.x,
    // 0), Y', Z'; T' = ((X'·(−T.x) + (0, 0, 0, 1)) + Y'·(−T.y)) + Z'·(−T.z) (the T row negated by
    // XORPS with the sign mask)
    Gear::Mat4 inverse;
    for (int j = 0; j < kAxisCount; j++) {
        const int row = kRowSize * j;
        inverse.m[row + 0] = matrix.m[kXRowOffset + j];
        inverse.m[row + 1] = matrix.m[kYRowOffset + j];
        inverse.m[row + 2] = matrix.m[kZRowOffset + j];
        inverse.m[row + 3] = 0.0f;
    }

    const f32 negatedX = -matrix.m[kTranslationRowOffset];
    const f32 negatedY = -matrix.m[kTranslationRowOffset + 1];
    const f32 negatedZ = -matrix.m[kTranslationRowOffset + 2];

    for (int j = 0; j < kRowSize; j++) {
        const f32 tableLane = j == 3 ? 1.0f : 0.0f;  // the (0, 0, 0, 1) table
        inverse.m[kTranslationRowOffset + j] =
            ((inverse.m[kXRowOffset + j] * negatedX + tableLane) + inverse.m[kYRowOffset + j] * negatedY) +
            inverse.m[kZRowOffset + j] * negatedZ;
    }

    return inverse;
}

Gear::Mat4 mulRigidInverse(const Gear::Mat4& left, const Gear::Mat4& right) {
    // Rows i < 3: (a.i.x·X' + a.i.y·Y') + a.i.z·Z'; T: ((a.T.x·X' + a.T.y·Y') + a.T.z·Z') + T'
    const Gear::Mat4 inverseRight = rigidInverse(right);
    Gear::Mat4 product;
    for (int i = 0; i < kRowCount; i++) {
        const int row = kRowSize * i;
        for (int j = 0; j < kRowSize; j++) {
            f32 value =
                (left.m[row] * inverseRight.m[kXRowOffset + j] + left.m[row + 1] * inverseRight.m[kYRowOffset + j]) +
                left.m[row + 2] * inverseRight.m[kZRowOffset + j];

            if (i == kTranslationRow) value = value + inverseRight.m[kTranslationRowOffset + j];
            product.m[row + j] = value;
        }
    }

    return product;
}

Gear::Mat4 rotationFromAxisAngle(const Gear::Vec3& axis, f32 angle) {
    // 0xB62C90
    const f32 halfAngle = angle * 0.5f;
    const f32 sine = std::sin(halfAngle);
    const f32 cosine = std::cos(halfAngle);

    // The quaternion (x, y, z, cosine): the axis through the half angle's sine; then the doubled products
    const f32 x = axis.x * sine;
    const f32 y = axis.y * sine;
    const f32 z = axis.z * sine;
    const f32 y2 = y * 2.0f;
    const f32 z2 = z * 2.0f;
    const f32 cx2 = cosine * x * 2.0f;
    const f32 xx2 = x * x * 2.0f;
    const f32 zz2 = z * z2;
    Gear::Mat4 rotation;

    rotation.m[0] = 1.0f - (y * y2 + zz2);
    rotation.m[1] = x * y2 + cosine * z2;
    rotation.m[2] = x * z2 - cosine * y2;
    rotation.m[4] = x * y2 - cosine * z2;
    rotation.m[5] = 1.0f - (xx2 + zz2);
    rotation.m[6] = y * z2 + cx2;
    rotation.m[8] = x * z2 + cosine * y2;
    rotation.m[9] = y * z2 - cx2;
    rotation.m[10] = 1.0f - (xx2 + y * y2);

    // (the original is a chain `m[3] = m[7] = ... = m[14] = 0`, which stores right to left)
    rotation.m[14] = 0.0f;
    rotation.m[13] = 0.0f;
    rotation.m[12] = 0.0f;
    rotation.m[11] = 0.0f;
    rotation.m[7] = 0.0f;
    rotation.m[3] = 0.0f;
    rotation.m[15] = 1.0f;

    return rotation;
}

Gear::Mat4 fromYAxis(const Gear::Vec3& yAxis) {
    // 0xB631A0
    const Gear::Vec3 yRow = normalize498(yAxis);

    // The smallest signed component of Y (ties going to x, then y), as the exe's two compares find it
    const f32 smallerYZ = 0.0f <= yRow.z - yRow.y ? yRow.y : yRow.z;
    const f32 smallest = smallerYZ - yRow.x < 0.0f ? smallerYZ : yRow.x;
    Gear::Vec3 zCandidate;

    if (smallest == yRow.x) {
        zCandidate = {0.0f, -yRow.z, yRow.y};
    } else if (smallest == yRow.y) {
        zCandidate = {-yRow.z, 0.0f, yRow.x};
    } else {
        zCandidate = {-yRow.y, yRow.x, 0.0f};
    }

    const Gear::Vec3 zRow = normalize498(zCandidate);
    const Gear::Vec3 xRow = cross498(yRow, zRow);
    Gear::Mat4 result = Gear::Mat4::identity();

    result.m[0] = xRow.x;
    result.m[1] = xRow.y;
    result.m[2] = xRow.z;
    result.m[3] = 0.0f;
    result.m[4] = yRow.x;
    result.m[5] = yRow.y;
    result.m[6] = yRow.z;
    result.m[7] = 0.0f;
    result.m[8] = zRow.x;
    result.m[9] = zRow.y;
    result.m[10] = zRow.z;
    result.m[11] = 0.0f;
    result.m[12] = 0.0f;
    result.m[13] = 0.0f;
    result.m[14] = 0.0f;
    result.m[15] = 1.0f;

    return result;
}

void MTH_M44FromRotation(const Gear::Vec3* axis, f32 angle, Gear::Mat4* out) {
    // 0x651CB0
    if (axis && out) *out = rotationFromAxisAngle(*axis, angle);
}

void mul3x3(Gear::Mat4& out, const Gear::Mat4& left, const Gear::Mat4& right) {
    // 0x4B0D20 (a and b may be out: the result is formed first)
    f32 product[kAxisCount * kAxisCount];
    for (int i = 0; i < kAxisCount; i++) {
        for (int j = 0; j < kAxisCount; j++) {
            product[kAxisCount * i + j] = (left.m[kRowSize * i] * right.m[kXRowOffset + j] +
                                           left.m[kRowSize * i + 1] * right.m[kYRowOffset + j]) +
                                          left.m[kRowSize * i + 2] * right.m[kZRowOffset + j];
        }
    }

    for (int i = 0; i < kAxisCount; i++) {
        for (int j = 0; j < kAxisCount; j++) {
            out.m[kRowSize * i + j] = product[kAxisCount * i + j];
        }
    }
}

void orthonormalize(Gear::Mat4& matrix) {
    // 0xB6B760 (packed: each lane computed alike; the w lanes follow the same arithmetic)
    const f32 xRow[4] = {matrix.m[0], matrix.m[1], matrix.m[2], matrix.m[3]};
    const f32 zRowIn[4] = {matrix.m[8], matrix.m[9], matrix.m[10], matrix.m[11]};

    // t = C·A.yzx − A·C.yzx, Y' = t.yzx (Z × X); A is the X row, C the Z row
    const f32 zxCross[4] = {zRowIn[0] * xRow[1] - xRow[0] * zRowIn[1], zRowIn[1] * xRow[2] - xRow[1] * zRowIn[2],
                            zRowIn[2] * xRow[0] - xRow[2] * zRowIn[0], zRowIn[3] * xRow[3] - xRow[3] * zRowIn[3]};
    const f32 yRow[4] = {zxCross[1], zxCross[2], zxCross[0], zxCross[3]};

    // u = A·Y'.yzx − Y'·A.yzx, Z' = u.yzx (X × Y')
    const f32 xyCross[4] = {xRow[0] * yRow[1] - yRow[0] * xRow[1], xRow[1] * yRow[2] - yRow[1] * xRow[2],
                            xRow[2] * yRow[0] - yRow[2] * xRow[0], xRow[3] * yRow[3] - yRow[3] * xRow[3]};
    const f32 zRowOut[4] = {xyCross[1], xyCross[2], xyCross[0], xyCross[3]};

    // The squared lengths: X's and Y''s (x + y) + z, Z''s x + (y + z)
    const f32 xSquaredLength = (xRow[0] * xRow[0] + xRow[1] * xRow[1]) + xRow[2] * xRow[2];
    const f32 ySquaredLength = (yRow[0] * yRow[0] + yRow[1] * yRow[1]) + yRow[2] * yRow[2];
    const f32 zSquaredLength = zRowOut[0] * zRowOut[0] + (zRowOut[1] * zRowOut[1] + zRowOut[2] * zRowOut[2]);

    // 1/√n: the rsqrtps estimate (exact here) and one Newton step, (0.5 − r²·(0.5·n))·r + r
    auto inverseRoot = [](f32 squaredLength) {
        const f32 estimate = rsqrtps(squaredLength);
        return (0.5f - (estimate * estimate) * (0.5f * squaredLength)) * estimate + estimate;
    };

    const f32 xScale = inverseRoot(xSquaredLength);
    const f32 zScale = inverseRoot(zSquaredLength);
    const f32 yScale = inverseRoot(ySquaredLength);

    for (int i = 0; i < 4; i++) {
        matrix.m[i] = xRow[i] * xScale;
        matrix.m[4 + i] = yRow[i] * yScale;
        matrix.m[8 + i] = zRowOut[i] * zScale;
    }
}

Quat4 matrixToQuat(const Gear::Mat4& matrix) {
    // 0xBB8780: m_rc = M[r][c] (row r's lane c); m13 is the Y row's w lane
    auto element = [&](int row, int column) { return matrix.m[4 * row + column]; };
    const f32 trace = (element(0, 0) + element(1, 1)) + element(2, 2);
    const bool traceIsPositive = 0.0f < trace;
    const bool xIsLargest = element(1, 1) < element(0, 0) && element(2, 2) < element(0, 0);
    const bool yIsLargerThanZ = element(2, 2) < element(1, 1);

    // The signs flipped on the diagonal's lanes (only when the trace isn't positive)
    f32 signs[4] = {1, 1, 1, 1};
    if (!traceIsPositive) {
        if (xIsLargest) {
            signs[1] = -1;
            signs[2] = -1;
        } else if (yIsLargerThanZ) {
            signs[0] = -1;
            signs[2] = -1;
        } else {
            signs[0] = -1;
            signs[1] = -1;
        }
    }

    const f32 signedDiagonal[4] = {element(0, 0) * signs[0], element(1, 1) * signs[1], element(2, 2) * signs[2],
                                   1.0f * signs[3]};
    const f32 pairSums[4] = {signedDiagonal[0] + signedDiagonal[2], signedDiagonal[1] + signedDiagonal[3],
                             signedDiagonal[2] + signedDiagonal[0], signedDiagonal[3] + signedDiagonal[1]};
    const f32 radicand = pairSums[0] + pairSums[1];  // (every lane the same: 4 × the largest component squared)
    const f32 signedOffDiagonal[4] = {element(2, 1) * signs[0], element(0, 2) * signs[1], element(1, 0) * signs[2],
                                      element(1, 3) * signs[3]};
    const f32 differences[4] = {element(1, 2) - signedOffDiagonal[0], element(2, 0) - signedOffDiagonal[1],
                                element(0, 1) - signedOffDiagonal[2], radicand - signedOffDiagonal[3]};
    f32 selected[4];

    if (traceIsPositive) {
        selected[0] = differences[0];
        selected[1] = differences[1];
        selected[2] = differences[2];
        selected[3] = differences[3];
    } else if (xIsLargest) {
        selected[0] = differences[3];
        selected[1] = differences[2];
        selected[2] = differences[1];
        selected[3] = differences[0];
    } else if (yIsLargerThanZ) {
        selected[0] = differences[2];
        selected[1] = differences[3];
        selected[2] = differences[0];
        selected[3] = differences[1];
    } else {
        selected[0] = differences[1];
        selected[1] = differences[0];
        selected[2] = differences[3];
        selected[3] = differences[2];
    }

    const f32 inverseRoot = rsqrt(radicand);
    f32 quaternion[4];
    for (int i = 0; i < 4; i++) {
        const f32 halved = selected[i] * 0.5f;
        const f32 scaled = inverseRoot * halved;
        quaternion[i] = scaled + (0.5f - (inverseRoot * inverseRoot) * (0.5f * radicand)) * scaled;
    }

    return {quaternion[0], quaternion[1], quaternion[2], quaternion[3]};
}

Quat4 slerp(Quat4 from, const Quat4& to, f32 t) {
    // 0xBB8FF0: d = (ax·bx + az·bz) + (ay·by + aw·bw) (MULPS, SHUFPS 0x4E, ADDPS, SHUFPS 0x11, ADDPS)
    const f32 dotProduct = (from.x * to.x + from.z * to.z) + (from.y * to.y + from.w * to.w);
    if (dotProduct <= 0.0f) from = {-from.x, -from.y, -from.z, -from.w};

    const f32 absDot = std::fabs(dotProduct);
    if (absDot > 0.998f) {  // the lanes' thresholds (0.995, 0.995, 0.998, 0.995, 0xD173F0) all passed
        return {(to.x - from.x) * t + from.x, (to.y - from.y) * t + from.y, (to.z - from.z) * t + from.z,
                (to.w - from.w) * t + from.w};
    }

    // θ = acos(|d|) (Math/Float.h; |d| isn't negative, so no π − θ), k = 1/√(1 − d²) refined, the two
    // angles (1 − t)·θ and t·θ (UNPCKLPS), each one's sine by the polynomial on min(|α|, π − |α|)
    // with α's sign (0xD0E0C0, 0xD0E0D0)
    const f32 theta = acosPoly(absDot) * sqrtOneMinus(absDot);
    const f32 inverseSine = rsqrtRefined(1.0f - absDot * absDot);
    auto sine = [](f32 alpha) {
        const f32 absAlpha = std::fabs(alpha);
        const f32 other = kPiRadians - absAlpha;
        const f32 reduced = absAlpha < other ? absAlpha : other;  // MINPS
        const f32 reducedSquared = reduced * reduced;
        const f32 poly = ((((reducedSquared * kSinePolyM2Pow5 + kSinePolyM2Pow4) * reducedSquared + kSinePolyM2Pow3) *
                               reducedSquared +
                           kSinePolyM2Pow2) *
                              reducedSquared +
                          kSinePolyM2Pow1) *
                             reducedSquared +
                         1.0f;

        return poly * std::copysign(reduced, alpha);  // ORPS with α's sign
    };

    const f32 weightFrom = sine((1.0f - t) * theta) * inverseSine;
    const f32 weightTo = sine(t * theta) * inverseSine;
    return {from.x * weightFrom + to.x * weightTo, from.y * weightFrom + to.y * weightTo,
            from.z * weightFrom + to.z * weightTo, from.w * weightFrom + to.w * weightTo};
}

Gear::Mat4 matrixInterp(const Gear::Mat4& from, const Gear::Mat4& to, f32 t) {
    // 0xBB8290
    const Quat4 rotation = slerp(matrixToQuat(from), matrixToQuat(to), t);
    f32 translation[4];
    for (int i = 0; i < 4; i++) {
        translation[i] = t * (to.m[12 + i] - from.m[12 + i]) + from.m[12 + i];
    }

    const f32 x = rotation.x;
    const f32 y = rotation.y;
    const f32 z = rotation.z;
    const f32 w = rotation.w;
    const f32 x2 = x + x;
    const f32 y2 = y + y;
    const f32 z2 = z + z;
    Gear::Mat4 result;
    const f32 rows[12] = {(1.0f - z * z2) - y * y2, x * y2 + z2 * w,          z * x2 - y2 * w,          0.0f,
                          x * y2 - z2 * w,          (1.0f - x * x2) - z * z2, y * z2 + x2 * w,          0.0f,
                          z * x2 + y2 * w,          y * z2 - x2 * w,          (1.0f - y * y2) - x * x2, 0.0f};

    for (int i = 0; i < 12; i++) {
        result.m[i] = rows[i];
    }

    for (int i = 0; i < 4; i++) {
        result.m[12 + i] = translation[i];
    }

    return result;
}

// The scalar quaternions below were an unflagged source (the exe fuses their multiply-adds); this file is built
// with -ffp-contract=off, so the fusing is switched back on for them.
#pragma clang fp contract(on)

Quat slerp(Quat from, Quat to, f32 t) {
    f32 dotProduct = from.x * to.x + from.y * to.y + from.z * to.z + from.w * to.w;
    dotProduct = std::clamp(dotProduct, -1.0f, 1.0f);
    if (dotProduct < 0) {
        to = {-to.x, -to.y, -to.z, -to.w};
        dotProduct = -dotProduct;
    }

    f32 weightFrom = 1 - t;
    f32 weightTo = t;
    if (std::abs(dotProduct - 1.0f) > 1e-7f) {
        const f32 angle = std::acos(dotProduct);
        const f32 inverseSine = 1.0f / std::sqrt(1.0f - dotProduct * dotProduct);
        weightFrom = std::sin((1 - t) * angle) * inverseSine;
        weightTo = std::sin(t * angle) * inverseSine;
    }

    Quat result{from.x * weightFrom + to.x * weightTo, from.y * weightFrom + to.y * weightTo,
                from.z * weightFrom + to.z * weightTo, from.w * weightFrom + to.w * weightTo};
    const f32 length = std::sqrt(result.x * result.x + result.y * result.y + result.z * result.z + result.w * result.w);

    if (length > 0) {
        result.x /= length;
        result.y /= length;
        result.z /= length;
        result.w /= length;
    }

    return result;
}

Gear::Mat4 quatMatrix(Quat quaternion) {
    const f32 x = quaternion.x;
    const f32 y = quaternion.y;
    const f32 z = quaternion.z;
    const f32 w = quaternion.w;
    Gear::Mat4 matrix;

    matrix.at(0, 0) = 1 - 2 * (y * y + z * z);
    matrix.at(0, 1) = 2 * (x * y - z * w);
    matrix.at(0, 2) = 2 * (x * z + y * w);
    matrix.at(1, 0) = 2 * (x * y + z * w);
    matrix.at(1, 1) = 1 - 2 * (x * x + z * z);
    matrix.at(1, 2) = 2 * (y * z - x * w);
    matrix.at(2, 0) = 2 * (x * z - y * w);
    matrix.at(2, 1) = 2 * (y * z + x * w);
    matrix.at(2, 2) = 1 - 2 * (x * x + y * y);

    return matrix;
}

Quat matrixQuat(const Gear::Mat4& matrix) {
    const f32 x = matrix.at(0, 0);
    const f32 y = matrix.at(1, 1);
    const f32 z = matrix.at(2, 2);
    Quat quaternion{};

    if (x + y + z > 0) {
        const f32 root = std::sqrt(x + y + z + 1);
        const f32 scale = 0.5f / root;
        quaternion = {(matrix.at(2, 1) - matrix.at(1, 2)) * scale, (matrix.at(0, 2) - matrix.at(2, 0)) * scale,
                      (matrix.at(1, 0) - matrix.at(0, 1)) * scale, root * 0.5f};
    } else if (x >= y && x >= z) {
        const f32 root = std::sqrt(x + 1 - y - z);
        const f32 scale = 0.5f / root;
        quaternion = {root * 0.5f, (matrix.at(1, 0) + matrix.at(0, 1)) * scale,
                      (matrix.at(2, 0) + matrix.at(0, 2)) * scale, (matrix.at(2, 1) - matrix.at(1, 2)) * scale};
    } else if (y >= z) {
        const f32 root = std::sqrt(1 - x + y - z);
        const f32 scale = 0.5f / root;
        quaternion = {(matrix.at(0, 1) + matrix.at(1, 0)) * scale, root * 0.5f,
                      (matrix.at(2, 1) + matrix.at(1, 2)) * scale, (matrix.at(0, 2) - matrix.at(2, 0)) * scale};
    } else {
        const f32 root = std::sqrt(1 - x - y + z);
        const f32 scale = 0.5f / root;
        quaternion = {(matrix.at(0, 2) + matrix.at(2, 0)) * scale, (matrix.at(1, 2) + matrix.at(2, 1)) * scale,
                      root * 0.5f, (matrix.at(1, 0) - matrix.at(0, 1)) * scale};
    }

    const f32 length = std::sqrt(quaternion.x * quaternion.x + quaternion.y * quaternion.y +
                                 quaternion.z * quaternion.z + quaternion.w * quaternion.w);
    if (length > 0) {
        quaternion.x /= length;
        quaternion.y /= length;
        quaternion.z /= length;
        quaternion.w /= length;
    }

    return quaternion;
}

Quat eulerQuaternion(Gear::Vec3 degrees) {
    constexpr f32 halfRadians = 0.017453292f * 0.5f;
    const f32 sx = std::sin(degrees.x * halfRadians);
    const f32 cx = std::cos(degrees.x * halfRadians);
    const f32 sy = std::sin(degrees.y * halfRadians);
    const f32 cy = std::cos(degrees.y * halfRadians);
    const f32 sz = std::sin(degrees.z * halfRadians);
    const f32 cz = std::cos(degrees.z * halfRadians);

    return {sx * cy * cz - cx * sy * sz, cx * sy * cz + sx * cy * sz, cx * cy * sz - sx * sy * cz,
            cx * cy * cz + sx * sy * sz};
}

#pragma clang fp contract(off)

}  // namespace LyN::Math
