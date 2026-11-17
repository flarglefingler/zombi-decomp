// OccluderNarrow: the two occluder routines of the merge step (0x4A52E0 calls them while it prunes): pointInStrip
// (0x4A5CD0) says whether a projected extreme lies inside another occluder's strip, and Occluder::narrowBy (0x4A5D60)
// moves one occluder's left and right extremes out to where the other's strip covers them.
// Was: occluder_narrow.cpp (one class, so only the name stays).
// docs/formats/world.md (Occluders).
#include <cstring>

#include "K3D/Occluder/Occluder.h"

namespace LyN::K3D {

namespace {

constexpr f32 kEps = 9.99999974737875e-06f;  // DAT_00D30400

}  // namespace

bool pointInStrip(const f32* point, const f32* stripLeft, const f32* stripRight) {
    // 0x4A5CD0
    const f32 stripLeftX = stripLeft[0];
    const f32 pointX = point[0];
    if (stripLeftX - kEps <= pointX) {
        if (pointX <= stripRight[0] + kEps) {
            const f32 t = (pointX - stripLeftX) / (stripRight[0] - stripLeftX);
            const f32 stripDepth = ((stripRight[2] - stripLeft[2]) * t + stripLeft[2]) - kEps;
            if (stripDepth < point[2] || stripDepth == point[2]) {
                return point[1] <= (stripRight[1] - stripLeft[1]) * t + stripLeft[1] + kEps;
            }
        }
    }

    return false;
}

// 0x4A5D60 with this = *this (ecx) and `other` its argument. L, R are this's projected extremes
// (+0x94, +0xA4: x, y, z, w), OL, OR the other's (here leftEnd, rightEnd, otherLeft, otherRight). The names of the
// exe's decompile (fVar8, local_60, param_2...) stand in the trailing comments so the two read side by side; the
// first half narrows this left extreme, the second the right one.
//
// This is the exe's one routine, about 300 lines of float arithmetic with jumps out of its middle, and it stays
// whole: the float operations keep the exe's order (the unit is built with -ffp-contract=off) and a step per
// phase would give the compiler other temporaries to place.
//
// x, y are the screen position of an extreme, z its depth in 0..1 and w the clip w. Each half:
//   1. extends this's edge (the right extreme through the left one, or the opposite) out to the x where the other's
//      strip begins (ends), its depth kept in 0..1: the candidate (extendedX, extendedY, extendedZ, extendedW, the
//      w interpolated in 1/w);
//   2. where the other's edge is nearer than the candidate in depth, cuts the candidate back to where the two edges
//      cross in (x, z) (inside both edges' x ranges, else the half ends);
//   3. where the other's top edge is lower than the candidate on the screen, cuts it back to where they cross in
//      (x, y);
//   4. the extreme takes the candidate when it still lies beyond the old one.
// Returns whether either extreme changed.
bool Occluder::narrowBy(const Occluder& other) {
    f32* leftEnd = leftProj;
    f32* rightEnd = rightProj;
    const f32* otherLeft = other.leftProj;
    const f32* otherRight = other.rightProj;
    bool changed = false;  // local_40

    // no overlap in x: nothing to widen
    const f32 otherRightX = otherRight[0];  // fVar16
    if (otherRightX + kEps < leftEnd[0]) return false;

    const f32 rightX = rightEnd[0];  // fVar11
    const f32 otherLeftX = otherLeft[0];  // fVar12
    if (rightX + kEps < otherLeftX) return false;

    // the left extreme
    if (pointInStrip(leftEnd, otherLeft, otherRight)) {
        // 1. the edge from the right extreme through the left one, out to the x of the other's left end
        const f32 rightZ = rightEnd[2];  // fVar15
        f32 edgeT = (rightX - otherLeftX) / (rightX - leftEnd[0]);  // fVar13
        const f32 leftDepthSpan = leftEnd[2] - rightZ;  // fVar8
        f32 extendedZ = leftDepthSpan * edgeT + rightZ;  // fVar17

        if (1.0f < extendedZ) {
            edgeT = (1.0f - rightZ) / leftDepthSpan;
            extendedZ = leftDepthSpan * edgeT + rightZ;
        }

        if (extendedZ < 0.0f) {
            edgeT = -rightZ / leftDepthSpan;
            extendedZ = leftDepthSpan * edgeT + rightZ;
        }

        f32 extendedY = (leftEnd[1] - rightEnd[1]) * edgeT + rightEnd[1];  // local_c
        f32 extendedX = (leftEnd[0] - rightX) * edgeT + rightX;  // fVar8
        const f32 rightInverseW = 1.0f / rightEnd[3];  // fVar9
        f32 candidateXY[2];  // local_60
        candidateXY[0] = extendedX;
        candidateXY[1] = extendedY;
        f32 extendedW = 1.0f / ((1.0f / leftEnd[3] - rightInverseW) * edgeT + rightInverseW);  // local_38
        f32 firstZW[2];  // local_58
        firstZW[0] = extendedZ;
        firstZW[1] = extendedW;
        f32 chosenZW[2] = {};  // local_1c
        f32 otherEdgeY = 0;  // param_2: the other's top edge's y at the candidate

        if (extendedX < leftEnd[0]) {
            if (otherLeft[2] - kEps <= extendedZ) {
                // the other's left end is no nearer than the candidate: the candidate stands
                chosenZW[0] = firstZW[0];
                chosenZW[1] = firstZW[1];
                otherEdgeY = otherLeft[1];
            } else {
                // 2. the other's edge is nearer: where the two edges cross in (x, z)
                const f32 edgeDx = extendedX - rightX;  // fVar14
                const f32 otherDx = otherLeft[0] - otherRight[0];  // fVar19
                const f32 crossDenominator =
                    (otherLeft[2] - otherRight[2]) * edgeDx - (extendedZ - rightZ) * otherDx;  // fVar13

                if (crossDenominator == 0.0f) goto narrowRightEnd;

                const f32 crossX = ((rightZ * extendedX - rightX * extendedZ) * otherDx -
                                    (otherLeft[0] * otherRight[2] - otherLeft[2] * otherRight[0]) * edgeDx) /
                                   crossDenominator;  // fVar13

                // the crossing must lie inside both edges' x ranges
                f32 edgeMinX = rightX;  // fVar4
                if (0.0f <= rightX - extendedX) edgeMinX = extendedX;
                if (crossX < edgeMinX) goto narrowRightEnd;

                f32 edgeMaxX = rightX;  // fVar10
                if (0.0f <= edgeDx) edgeMaxX = extendedX;
                if (edgeMaxX < crossX) goto narrowRightEnd;

                const f32 otherLeftEdgeX = otherLeft[0];  // fVar10
                f32 otherMinX = otherLeftEdgeX;  // fVar14
                if (otherRight[0] - otherLeftEdgeX < 0.0f) otherMinX = otherRight[0];
                if (crossX < otherMinX) goto narrowRightEnd;

                f32 otherMaxX = otherLeftEdgeX;  // fVar10
                if (otherDx < 0.0f) otherMaxX = otherRight[0];
                if (otherMaxX < crossX) goto narrowRightEnd;

                // the candidate moved back to the crossing (depth kept in 0..1), on this edge
                const f32 candidateDepthSpan = extendedZ - rightZ;  // fVar14
                f32 cutT = (rightX - crossX) / (rightX - extendedX);  // fVar19
                extendedZ = candidateDepthSpan * cutT + rightZ;
                if (1.0f < extendedZ) {
                    cutT = (1.0f - rightZ) / candidateDepthSpan;
                    extendedZ = candidateDepthSpan * cutT + rightZ;
                }

                if (extendedZ < 0.0f) {
                    cutT = -rightZ / candidateDepthSpan;
                    extendedZ = candidateDepthSpan * cutT + rightZ;
                }

                extendedX = (extendedX - rightX) * cutT + rightX;
                extendedY = (extendedY - rightEnd[1]) * cutT + rightEnd[1];
                const f32 otherDepthSpan = otherLeft[2] - otherRight[2];  // fVar14
                extendedW = 1.0f / ((1.0f / extendedW - rightInverseW) * cutT + rightInverseW);
                chosenZW[0] = extendedZ;
                chosenZW[1] = extendedW;
                candidateXY[0] = extendedX;
                candidateXY[1] = extendedY;

                // the other's top edge's y at the crossing (its depth kept in 0..1)
                f32 otherT = (otherRight[0] - crossX) / (otherRight[0] - otherLeft[0]);  // fVar13
                f32 otherEdgeZ = otherT * otherDepthSpan + otherRight[2];  // fVar10
                if (1.0f < otherEdgeZ) {
                    otherT = (1.0f - otherRight[2]) / otherDepthSpan;
                    otherEdgeZ = otherT * otherDepthSpan + otherRight[2];
                }

                if (otherEdgeZ < 0.0f) otherT = -otherRight[2] / otherDepthSpan;
                otherEdgeY = (otherLeft[1] - otherRight[1]) * otherT + otherRight[1];
            }

            if (extendedX < leftEnd[0]) {
                // 3. the candidate is above the other's top edge on the screen: where the edges cross in (x, y)
                if (kEps + otherEdgeY < extendedY) {
                    const f32 edgeDx = extendedX - rightX;  // fVar11
                    const f32 otherDx = otherLeft[0] - otherRight[0];  // fVar13
                    const f32 crossDenominator =
                        (otherLeft[1] - otherRight[1]) * edgeDx - (extendedY - rightEnd[1]) * otherDx;  // fVar14

                    if (crossDenominator == 0.0f) goto narrowRightEnd;

                    const f32 crossX = ((rightEnd[1] * extendedX - rightX * extendedY) * otherDx -
                                        (otherLeft[0] * otherRight[1] - otherLeft[1] * otherRight[0]) * edgeDx) /
                                       crossDenominator;  // fVar14

                    f32 edgeMinX = rightX;  // fVar19
                    if (0.0f <= rightX - extendedX) edgeMinX = extendedX;
                    if (crossX < edgeMinX) goto narrowRightEnd;

                    f32 edgeMaxX = rightX;  // fVar10
                    if (0.0f <= edgeDx) edgeMaxX = extendedX;
                    if (edgeMaxX < crossX) goto narrowRightEnd;

                    f32 otherMinX;  // param_2
                    f32 otherMaxX = otherLeftX;  // fVar12
                    if (otherRight[0] - otherLeft[0] < 0.0f) {
                        otherMinX = otherRight[0];
                    } else {
                        otherMaxX = otherLeft[0];
                        otherMinX = otherMaxX;
                    }

                    if (crossX < otherMinX) goto narrowRightEnd;
                    if (otherDx < 0.0f) otherMaxX = otherRightX;
                    if (otherMaxX < crossX) goto narrowRightEnd;

                    // the candidate moved back to the crossing (depth kept in 0..1), on this edge
                    const f32 candidateDepthSpan = extendedZ - rightZ;  // fVar17
                    f32 cutT = (rightX - crossX) / (rightX - extendedX);  // fVar11
                    f32 crossZ = candidateDepthSpan * cutT + rightZ;  // local_68

                    if (1.0f < crossZ) {
                        cutT = (1.0f - rightZ) / candidateDepthSpan;
                        crossZ = candidateDepthSpan * cutT + rightZ;
                    }

                    if (crossZ < 0.0f) {
                        cutT = -rightZ / candidateDepthSpan;
                        crossZ = candidateDepthSpan * cutT + rightZ;
                    }

                    extendedX = (extendedX - rightX) * cutT + rightX;
                    candidateXY[0] = extendedX;
                    candidateXY[1] = (extendedY - rightEnd[1]) * cutT + rightEnd[1];
                    chosenZW[0] = crossZ;
                    chosenZW[1] = 1.0f / ((1.0f / extendedW - rightInverseW) * cutT + rightInverseW);
                }

                // 4. the extreme takes the candidate
                if (extendedX < leftEnd[0]) {
                    leftEnd[0] = candidateXY[0];
                    leftEnd[1] = candidateXY[1];
                    leftEnd[2] = chosenZW[0];
                    leftEnd[3] = chosenZW[1];
                    changed = true;
                }
            }
        }
    }

narrowRightEnd:
    // the right extreme: the same with the roles of the two ends swapped (the edge from the left extreme through the
    // right one, out to the x of the other's right end)
    if (pointInStrip(rightEnd, otherLeft, otherRight)) {
        // 1. the candidate on this edge
        const f32 leftX = leftEnd[0];  // fVar11
        const f32 rightEdgeX = rightEnd[0];  // fVar12
        const f32 leftZ = leftEnd[2];  // fVar17
        const f32 depthSpan = rightEnd[2] - leftZ;  // fVar15
        f32 edgeT = (otherRight[0] - leftX) / (rightEdgeX - leftX);  // fVar8
        f32 extendedZ = depthSpan * edgeT + leftZ;  // fVar10

        if (1.0f < extendedZ) {
            edgeT = (1.0f - leftZ) / depthSpan;
            extendedZ = depthSpan * edgeT + leftZ;
        }

        if (extendedZ < 0.0f) {
            edgeT = -leftZ / depthSpan;
            extendedZ = depthSpan * edgeT + leftZ;
        }

        const f32 rightInverseW = 1.0f / rightEnd[3];  // fVar17
        const f32 leftInverseW = 1.0f / leftEnd[3];  // fVar16
        f32 extendedX = (rightEdgeX - leftX) * edgeT + leftX;  // fVar11
        f32 extendedW = 1.0f / ((rightInverseW - leftInverseW) * edgeT + leftInverseW);  // local_38
        f32 extendedY = (rightEnd[1] - leftEnd[1]) * edgeT + leftEnd[1];  // fVar15
        f32 otherEdgeY = otherRight[1];  // param_2: the other's top edge's y at the candidate
        f32 firstZW[2];  // local_58
        firstZW[0] = extendedZ;
        firstZW[1] = extendedW;
        f32 rightLimitX = rightEnd[0];  // fVar16: the candidate has to lie beyond this
        f32 candidateXY[2];  // local_60
        candidateXY[0] = extendedX;
        candidateXY[1] = extendedY;
        f32 chosenZW[2] = {};  // local_2c

        if (rightLimitX < extendedX) {
            chosenZW[0] = firstZW[0];
            chosenZW[1] = firstZW[1];
            if (extendedZ < otherRight[2] - kEps) {
                // 2. the other's edge is nearer: where the two edges cross in (x, z)
                const f32 otherLeftEdgeX = otherLeft[0];  // fVar16
                const f32 otherDx = otherLeftEdgeX - otherRight[0];  // fVar9
                const f32 edgeDx = leftEnd[0] - extendedX;  // fVar8
                const f32 crossDenominator =
                    (otherLeft[2] - otherRight[2]) * edgeDx - (leftEnd[2] - extendedZ) * otherDx;

                if (crossDenominator == 0.0f) return changed;

                f32 edgeMaxX = leftEnd[0];  // fVar14
                const f32 crossX = ((leftEnd[0] * extendedZ - leftEnd[2] * extendedX) * otherDx -
                                    (otherLeft[0] * otherRight[2] - otherLeft[2] * otherRight[0]) * edgeDx) /
                                   crossDenominator;  // fVar13

                // the crossing must lie inside both edges' x ranges
                f32 edgeMinX = extendedX;  // fVar19
                if (0.0f <= extendedX - edgeMaxX) edgeMinX = edgeMaxX;
                if (crossX < edgeMinX) return changed;

                if (edgeDx < 0.0f) edgeMaxX = extendedX;
                if (edgeMaxX < crossX) return changed;

                f32 otherMaxX = otherRight[0];  // fVar8
                f32 otherMinX = otherMaxX;  // local_3c
                f32 otherLowX = otherLeftEdgeX;  // fVar16

                if (0.0f <= otherMaxX - otherLeft[0]) {
                    otherLowX = otherLeft[0];
                    otherMinX = otherLowX;
                }

                if (crossX < otherMinX) return changed;
                if (0.0f <= otherDx) otherMaxX = otherLowX;
                if (otherMaxX < crossX) return changed;

                // the candidate moved back to the crossing (depth kept in 0..1), on this edge
                const f32 rightZ = rightEnd[2];  // fVar16
                const f32 candidateDepthSpan = extendedZ - rightZ;  // fVar8
                f32 cutT = (rightEnd[0] - crossX) / (rightEnd[0] - extendedX);  // fVar9

                extendedZ = candidateDepthSpan * cutT + rightZ;
                if (1.0f < extendedZ) {
                    cutT = (1.0f - rightZ) / candidateDepthSpan;
                    extendedZ = candidateDepthSpan * cutT + rightZ;
                }

                if (extendedZ < 0.0f) {
                    cutT = -rightZ / candidateDepthSpan;
                    extendedZ = candidateDepthSpan * cutT + rightZ;
                }

                extendedX = (extendedX - rightEnd[0]) * cutT + rightEnd[0];
                extendedY = (extendedY - rightEnd[1]) * cutT + rightEnd[1];
                extendedW = 1.0f / ((1.0f / extendedW - rightInverseW) * cutT + rightInverseW);
                chosenZW[0] = extendedZ;
                chosenZW[1] = extendedW;
                const f32 otherRightZ = otherRight[2];  // fVar16
                candidateXY[0] = extendedX;
                candidateXY[1] = extendedY;

                // the other's top edge's y at the crossing (its depth kept in 0..1)
                f32 otherT = (otherRight[0] - crossX) / (otherRight[0] - otherLeft[0]);  // fVar9
                const f32 otherDepthSpan = otherLeft[2] - otherRightZ;  // fVar8
                f32 otherEdgeZ = otherT * otherDepthSpan + otherRightZ;  // fVar13

                if (1.0f < otherEdgeZ) {
                    otherT = (1.0f - otherRightZ) / otherDepthSpan;
                    otherEdgeZ = otherT * otherDepthSpan + otherRightZ;
                }

                if (otherEdgeZ < 0.0f) otherT = -otherRightZ / otherDepthSpan;
                otherEdgeY = (otherLeft[1] - otherRight[1]) * otherT + otherRight[1];
                rightLimitX = rightEdgeX;
            }

            if (rightLimitX < extendedX) {
                // 3. the candidate is above the other's top edge on the screen: where the edges cross in (x, y)
                if (otherEdgeY + kEps < extendedY) {
                    f32 otherLowX = otherLeft[0];  // fVar18
                    const f32 otherHighX = otherRight[0];  // fVar16
                    const f32 otherDx = otherLowX - otherHighX;  // fVar8
                    const f32 edgeDx = leftEnd[0] - extendedX;  // fVar9
                    const f32 crossDenominator =
                        (otherLeft[1] - otherRight[1]) * edgeDx - (leftEnd[1] - extendedY) * otherDx;

                    if (crossDenominator == 0.0f) return changed;

                    const f32 crossX = ((leftEnd[0] * extendedY - leftEnd[1] * extendedX) * otherDx -
                                        (otherLeft[0] * otherRight[1] - otherLeft[1] * otherHighX) * edgeDx) /
                                       crossDenominator;  // fVar13

                    f32 edgeMinX = extendedX;  // param_2
                    if (0.0f <= extendedX - leftEnd[0]) edgeMinX = leftEnd[0];
                    if (crossX < edgeMinX) return changed;

                    f32 edgeMaxX = leftEnd[0];  // fVar14
                    if (edgeDx < 0.0f) edgeMaxX = extendedX;
                    if (edgeMaxX < crossX) return changed;

                    f32 otherMinX = otherHighX;  // param_2
                    if (0.0f <= otherHighX - otherLeft[0]) {
                        otherLowX = otherLeft[0];
                        otherMinX = otherLowX;
                    }

                    if (crossX < otherMinX) return changed;
                    if (otherDx < 0.0f) otherLowX = otherHighX;
                    if (otherLowX < crossX) return changed;

                    // the candidate moved back to the crossing (depth kept in 0..1), on this edge
                    const f32 rightZ = rightEnd[2];  // fVar16
                    const f32 candidateDepthSpan = extendedZ - rightZ;  // fVar10
                    f32 cutT = (rightEnd[0] - crossX) / (rightEnd[0] - extendedX);  // fVar18
                    f32 crossZ = candidateDepthSpan * cutT + rightZ;  // local_68

                    if (1.0f < crossZ) {
                        cutT = (1.0f - rightZ) / candidateDepthSpan;
                        crossZ = candidateDepthSpan * cutT + rightZ;
                    }

                    if (crossZ < 0.0f) {
                        cutT = -rightZ / candidateDepthSpan;
                        crossZ = candidateDepthSpan * cutT + rightZ;
                    }

                    extendedX = (extendedX - rightEnd[0]) * cutT + rightEnd[0];
                    candidateXY[0] = extendedX;
                    candidateXY[1] = (extendedY - rightEnd[1]) * cutT + rightEnd[1];
                    chosenZW[0] = crossZ;
                    chosenZW[1] = 1.0f / ((1.0f / extendedW - rightInverseW) * cutT + rightInverseW);
                    rightLimitX = rightEdgeX;
                }

                // 4. the extreme takes the candidate
                if (rightLimitX < extendedX) {
                    rightEnd[0] = candidateXY[0];
                    rightEnd[1] = candidateXY[1];
                    rightEnd[2] = chosenZW[0];
                    rightEnd[3] = chosenZW[1];
                    changed = true;
                }
            }
        }
    }

    return changed;
}

}  // namespace LyN::K3D
