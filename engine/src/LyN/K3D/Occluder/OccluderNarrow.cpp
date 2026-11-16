#include <cstring>

#include "K3D/Occluder/occluder.h"

namespace LyN::K3D {

namespace {

constexpr f32 kEps = 9.99999974737875e-06f;  // DAT_00D30400

}  // namespace

bool pointInStrip(const f32* p, const f32* a, const f32* b) {
    // 0x4A5CD0
    const f32 ax = a[0];
    const f32 px = p[0];
    if (ax - kEps <= px) {
        if (px <= b[0] + kEps) {
            const f32 t = (px - ax) / (b[0] - ax);
            const f32 z = ((b[2] - a[2]) * t + a[2]) - kEps;
            if (z < p[2] || z == p[2]) return p[1] <= (b[1] - a[1]) * t + a[1] + kEps;
        }
    }

    return false;
}

// 0x4A5D60 with this = *this (ecx) and `other` its argument. L, R are this's projected extremes
// (+0x94, +0xA4: x, y, z, w), OL, OR the other's. The names of the exe's decompile are kept so the
// two read side by side; the first half narrows this left extreme, the second the right one.
bool Occluder::narrowBy(const Occluder& other) {
    f32* L = leftProj;
    f32* R = rightProj;
    const f32* OL = other.leftProj;
    const f32* OR = other.rightProj;
    f32 fVar4, fVar8, fVar9, fVar10, fVar11, fVar12, fVar13, fVar14, fVar15, fVar16, fVar17, fVar18, fVar19;
    f32 local_c = 0, local_38 = 0, local_3c = 0, local_68 = 0, param_2 = 0;
    f32 local_60[2] = {}, local_58[2] = {}, local_1c[2] = {}, local_2c[2] = {};
    bool local_40 = false;

    fVar16 = OR[0];
    if (fVar16 + kEps < L[0]) return false;
    fVar11 = R[0];
    fVar12 = OL[0];
    if (fVar11 + kEps < fVar12) return false;
    fVar17 = fVar12;
    fVar18 = 1.0f;
    if (pointInStrip(L, OL, OR)) {
        fVar10 = R[0];
        fVar15 = R[2];
        fVar13 = (fVar10 - fVar17) / (fVar10 - L[0]);
        fVar8 = L[2] - fVar15;
        fVar17 = fVar8 * fVar13 + fVar15;
        if (1.0f < fVar17) {
            fVar13 = (1.0f - fVar15) / fVar8;
            fVar17 = fVar8 * fVar13 + fVar15;
        }

        if (fVar17 < 0.0f) {
            fVar13 = -fVar15 / fVar8;
            fVar17 = fVar8 * fVar13 + fVar15;
        }

        local_c = (L[1] - R[1]) * fVar13 + R[1];
        fVar8 = (L[0] - fVar10) * fVar13 + fVar10;
        fVar9 = 1.0f / R[3];
        local_60[0] = fVar8;
        local_60[1] = local_c;
        local_38 = 1.0f / ((1.0f / L[3] - fVar9) * fVar13 + fVar9);
        local_58[0] = fVar17;
        local_58[1] = local_38;

        if (fVar8 < L[0]) {
            if (OL[2] - kEps <= fVar17) {
                local_1c[0] = local_58[0];
                local_1c[1] = local_58[1];
                param_2 = OL[1];
            } else {
                fVar14 = fVar8 - fVar10;
                fVar19 = OL[0] - OR[0];
                fVar13 = (OL[2] - OR[2]) * fVar14 - (fVar17 - fVar15) * fVar19;
                if (fVar13 == 0.0f) goto right_half;
                fVar13 =
                    ((fVar15 * fVar8 - fVar10 * fVar17) * fVar19 - (OL[0] * OR[2] - OL[2] * OR[0]) * fVar14) / fVar13;
                fVar4 = fVar10;
                if (0.0f <= fVar10 - fVar8) fVar4 = fVar8;
                if (fVar13 < fVar4) goto right_half;
                if (0.0f <= fVar14) fVar10 = fVar8;
                if (fVar10 < fVar13) goto right_half;
                fVar10 = OL[0];
                fVar14 = fVar10;
                if (OR[0] - fVar10 < 0.0f) fVar14 = OR[0];
                if (fVar13 < fVar14) goto right_half;
                if (fVar19 < 0.0f) fVar10 = OR[0];
                if (fVar10 < fVar13) goto right_half;
                fVar10 = R[0];
                fVar14 = fVar17 - fVar15;
                fVar19 = (R[0] - fVar13) / (fVar10 - fVar8);
                fVar17 = fVar14 * fVar19 + fVar15;
                if (1.0f < fVar17) {
                    fVar19 = (1.0f - fVar15) / fVar14;
                    fVar17 = fVar14 * fVar19 + fVar15;
                }

                if (fVar17 < 0.0f) {
                    fVar19 = -fVar15 / fVar14;
                    fVar17 = fVar14 * fVar19 + fVar15;
                }

                fVar8 = (fVar8 - fVar10) * fVar19 + fVar10;
                local_c = (local_c - R[1]) * fVar19 + R[1];
                fVar14 = OL[2] - OR[2];
                local_38 = 1.0f / ((1.0f / local_38 - fVar9) * fVar19 + fVar9);
                local_1c[0] = fVar17;
                local_1c[1] = local_38;
                local_60[0] = fVar8;
                local_60[1] = local_c;
                fVar13 = (OR[0] - fVar13) / (OR[0] - OL[0]);
                fVar10 = fVar13 * fVar14 + OR[2];
                if (1.0f < fVar10) {
                    fVar13 = (1.0f - OR[2]) / fVar14;
                    fVar10 = fVar13 * fVar14 + OR[2];
                }

                if (fVar10 < 0.0f) fVar13 = -OR[2] / fVar14;
                fVar10 = fVar11;
                param_2 = (OL[1] - OR[1]) * fVar13 + OR[1];
            }

            if (fVar8 < L[0]) {
                if (kEps + param_2 < local_c) {
                    fVar11 = fVar8 - fVar10;
                    fVar13 = OL[0] - OR[0];
                    fVar14 = (OL[1] - OR[1]) * fVar11 - (local_c - R[1]) * fVar13;
                    if (fVar14 == 0.0f) goto right_half;
                    fVar14 = ((R[1] * fVar8 - fVar10 * local_c) * fVar13 - (OL[0] * OR[1] - OL[1] * OR[0]) * fVar11) /
                             fVar14;
                    fVar19 = fVar10;
                    if (0.0f <= fVar10 - fVar8) fVar19 = fVar8;
                    if (fVar14 < fVar19) goto right_half;
                    if (0.0f <= fVar11) fVar10 = fVar8;
                    if (fVar10 < fVar14) goto right_half;
                    if (OR[0] - OL[0] < 0.0f) {
                        param_2 = OR[0];
                    } else {
                        fVar12 = OL[0];
                        param_2 = fVar12;
                    }

                    if (fVar14 < param_2) goto right_half;
                    if (fVar13 < 0.0f) fVar12 = fVar16;
                    if (fVar12 < fVar14) goto right_half;
                    fVar16 = R[0];
                    fVar17 = fVar17 - fVar15;
                    fVar11 = (R[0] - fVar14) / (fVar16 - fVar8);
                    local_68 = fVar17 * fVar11 + fVar15;
                    if (1.0f < local_68) {
                        fVar11 = (1.0f - fVar15) / fVar17;
                        local_68 = fVar17 * fVar11 + fVar15;
                    }

                    if (local_68 < 0.0f) {
                        fVar11 = -fVar15 / fVar17;
                        local_68 = fVar17 * fVar11 + fVar15;
                    }

                    fVar8 = (fVar8 - fVar16) * fVar11 + fVar16;
                    local_60[0] = fVar8;
                    local_60[1] = (local_c - R[1]) * fVar11 + R[1];
                    local_1c[0] = local_68;
                    local_1c[1] = 1.0f / ((1.0f / local_38 - fVar9) * fVar11 + fVar9);
                }

                if (fVar8 < L[0]) {
                    L[0] = local_60[0];
                    L[1] = local_60[1];
                    L[2] = local_1c[0];
                    L[3] = local_1c[1];
                    local_40 = true;
                }
            }
        }
    }
right_half:
    fVar16 = 0.0f;
    if (pointInStrip(R, OL, OR)) {
        fVar11 = L[0];
        fVar12 = R[0];
        fVar17 = L[2];
        fVar15 = R[2] - fVar17;
        fVar8 = (OR[0] - fVar11) / (fVar12 - fVar11);
        fVar10 = fVar15 * fVar8 + fVar17;
        if (fVar18 < fVar10) {
            fVar8 = (fVar18 - fVar17) / fVar15;
            fVar10 = fVar15 * fVar8 + fVar17;
        }

        if (fVar10 < fVar16) {
            fVar8 = -fVar17 / fVar15;
            fVar10 = fVar15 * fVar8 + fVar17;
        }

        fVar17 = fVar18 / R[3];
        fVar16 = fVar18 / L[3];
        fVar11 = (fVar12 - fVar11) * fVar8 + fVar11;
        local_38 = fVar18 / ((fVar17 - fVar16) * fVar8 + fVar16);
        fVar15 = (R[1] - L[1]) * fVar8 + L[1];
        param_2 = OR[1];
        local_58[0] = fVar10;
        local_58[1] = local_38;
        fVar16 = R[0];
        local_60[0] = fVar11;
        local_60[1] = fVar15;

        if (fVar16 < fVar11) {
            local_2c[0] = local_58[0];
            local_2c[1] = local_58[1];
            if (fVar10 < OR[2] - kEps) {
                fVar16 = OL[0];
                fVar9 = fVar16 - OR[0];
                fVar8 = L[0] - fVar11;
                fVar13 = (OL[2] - OR[2]) * fVar8 - (L[2] - fVar10) * fVar9;
                if (fVar13 == 0.0f) return local_40;
                fVar14 = L[0];
                fVar13 = ((L[0] * fVar10 - L[2] * fVar11) * fVar9 - (OL[0] * OR[2] - OL[2] * OR[0]) * fVar8) / fVar13;
                fVar19 = fVar11;
                if (0.0f <= fVar11 - fVar14) fVar19 = fVar14;
                if (fVar13 < fVar19) return local_40;
                if (fVar8 < 0.0f) fVar14 = fVar11;
                if (fVar14 < fVar13) return local_40;
                fVar8 = OR[0];
                local_3c = fVar8;
                if (0.0f <= fVar8 - OL[0]) {
                    fVar16 = OL[0];
                    local_3c = fVar16;
                }

                if (fVar13 < local_3c) return local_40;
                if (0.0f <= fVar9) fVar8 = fVar16;
                if (fVar8 < fVar13) return local_40;
                fVar16 = R[2];
                fVar8 = fVar10 - fVar16;
                fVar9 = (R[0] - fVar13) / (R[0] - fVar11);
                fVar10 = fVar8 * fVar9 + fVar16;
                if (fVar18 < fVar10) {
                    fVar9 = (fVar18 - fVar16) / fVar8;
                    fVar10 = fVar8 * fVar9 + fVar16;
                }

                if (fVar10 < 0.0f) {
                    fVar9 = -fVar16 / fVar8;
                    fVar10 = fVar8 * fVar9 + fVar16;
                }

                fVar11 = (fVar11 - R[0]) * fVar9 + R[0];
                fVar15 = (fVar15 - R[1]) * fVar9 + R[1];
                local_38 = fVar18 / ((fVar18 / local_38 - fVar17) * fVar9 + fVar17);
                local_2c[0] = fVar10;
                local_2c[1] = local_38;
                fVar16 = OR[2];
                local_60[0] = fVar11;
                local_60[1] = fVar15;
                fVar9 = (OR[0] - fVar13) / (OR[0] - OL[0]);
                fVar8 = OL[2] - fVar16;
                fVar13 = fVar9 * fVar8 + fVar16;
                if (fVar18 < fVar13) {
                    fVar9 = (fVar18 - fVar16) / fVar8;
                    fVar13 = fVar9 * fVar8 + fVar16;
                }

                if (fVar13 < 0.0f) fVar9 = -fVar16 / fVar8;
                param_2 = (OL[1] - OR[1]) * fVar9 + OR[1];
                fVar16 = fVar12;
            }

            if (fVar16 < fVar11) {
                if (param_2 + kEps < fVar15) {
                    fVar18 = OL[0];
                    fVar16 = OR[0];
                    fVar8 = fVar18 - fVar16;
                    fVar9 = L[0] - fVar11;
                    fVar13 = (OL[1] - OR[1]) * fVar9 - (L[1] - fVar15) * fVar8;
                    if (fVar13 == 0.0f) return local_40;
                    fVar13 =
                        ((L[0] * fVar15 - L[1] * fVar11) * fVar8 - (OL[0] * OR[1] - OL[1] * fVar16) * fVar9) / fVar13;
                    param_2 = fVar11;
                    if (0.0f <= fVar11 - L[0]) param_2 = L[0];
                    if (fVar13 < param_2) return local_40;
                    fVar14 = L[0];
                    if (fVar9 < 0.0f) fVar14 = fVar11;
                    if (fVar14 < fVar13) return local_40;
                    param_2 = fVar16;
                    if (0.0f <= fVar16 - OL[0]) {
                        fVar18 = OL[0];
                        param_2 = fVar18;
                    }

                    if (fVar13 < param_2) return local_40;
                    if (fVar8 < 0.0f) fVar18 = fVar16;
                    if (fVar18 < fVar13) return local_40;
                    fVar16 = R[2];
                    fVar10 = fVar10 - fVar16;
                    fVar18 = (R[0] - fVar13) / (R[0] - fVar11);
                    local_68 = fVar10 * fVar18 + fVar16;
                    if (1.0f < local_68) {
                        fVar18 = (1.0f - fVar16) / fVar10;
                        local_68 = fVar10 * fVar18 + fVar16;
                    }

                    if (local_68 < 0.0f) {
                        fVar18 = -fVar16 / fVar10;
                        local_68 = fVar10 * fVar18 + fVar16;
                    }

                    fVar11 = (fVar11 - R[0]) * fVar18 + R[0];
                    local_60[0] = fVar11;
                    local_60[1] = (fVar15 - R[1]) * fVar18 + R[1];
                    local_2c[0] = local_68;
                    local_2c[1] = 1.0f / ((1.0f / local_38 - fVar17) * fVar18 + fVar17);
                    fVar16 = fVar12;
                }

                if (fVar16 < fVar11) {
                    R[0] = local_60[0];
                    R[1] = local_60[1];
                    R[2] = local_2c[0];
                    R[3] = local_2c[1];
                    local_40 = true;
                }
            }
        }
    }

    return local_40;
}

}  // namespace LyN::K3D
