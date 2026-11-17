#include "FIRe/Tessellation/Edge.h"

#include "FIRe/Tessellation/Fix16Math.h"

// The edges of the tessellator's sweep (docs/formats/fire.md 8.7): EdgeRec is the walker that cuts
// one curve into 2^k steps and moves along them by forward differences (0xB3FDF0, 0xB40120,
// 0xB3FF70); ActiveEdge::start and advanceTo set up and advance the sweep's record of an edge
// (0xB40300, 0xB40480). The structs are in Edge.h.

namespace LyN::FIRe::Tessellation {

namespace {

// EdgeRec::init (0xB3FDF0): how many steps a curve is cut into. The curve's second difference,
// reduced by 14 bits (like the tolerance), times 0x5A83 (about 2^14 x sqrt 2) and divided by the
// reduced tolerance, is the bound 4^k x 65536 must reach; k is at most 14.
constexpr int kStepBoundShift = 14;
constexpr i32 kStepBoundScale = 0x5A83;
constexpr i16 kMaxStepShift = 14;
constexpr int kStepBoundGrowthShift = 2;              // the bound grows by 4 for each k
constexpr int kControlDoubleShift = kFix16Shift + 1;  // twice a control offset, in 16.16

// ActiveEdge::start (0xB40300): a curve is walked in two steps per row; its differences are the
// curve's 1 / steps (as 2^24 / steps, a 16.16 number with 8 more bits: kDifferenceExtraBits) and the
// square of that, made from the reciprocal's halves
constexpr i32 kCurveStepsPerRow = 2;
constexpr i32 kReciprocalNumerator = 0x1000000;  // 2^24
constexpr u32 kReciprocalRoundHalf = 0x80;       // half of the 8 bits cut off the square
constexpr int kDifferenceExtraBits = 8;          // the forward differences carry 8 more fraction bits
constexpr i32 kReciprocalSquareScale = 0x100;    // 2^8, the square's high part is scaled to match

// The wrap-around product the exe's 32-bit integer multiply makes
i32 multiplyWrapping(i32 a, i32 b) { return i32(u32(a) * u32(b)); }

i32 shiftLeft(i32 value, int count) { return i32(u32(value) << count); }

i32 absoluteWrapping(i32 value) { return value < 0 ? i32(0u - u32(value)) : value; }

}  // namespace

// 0xB3FDF0: the walker of a curve, its forward differences in 16.16. The curve is cut into 2^k
// steps, k the least with 4^k x 65536 >= max |P0 - 2C + P2| x 0x5A83 / (tolerance / 65536), at most 14.
void EdgeRec::init(EdgeNode* edgeNode, i32 tolerance) {
    node = edgeNode;
    bucketNext = nullptr;
    if (edgeNode->x0 < edgeNode->x1) {
        minX = edgeNode->x0;
        maxX = edgeNode->x1;
    } else {
        minX = edgeNode->x1;
        maxX = edgeNode->x0;
    }

    if (!edgeNode->straight) {
        if (edgeNode->cx < minX)
            minX = edgeNode->cx;
        else if (maxX < edgeNode->cx)
            maxX = edgeNode->cx;
    }

    x = shiftLeft(edgeNode->x0, kFix16Shift);
    y = shiftLeft(edgeNode->y0, kFix16Shift);
    index = 0;
    done = false;
    if (edgeNode->straight) {
        count = 1;
        dx = shiftLeft(edgeNode->x1 - edgeNode->x0, kFix16Shift);
        dy = shiftLeft(edgeNode->y1 - edgeNode->y0, kFix16Shift);
        dx0 = dx;
        dy0 = dy;

        return;
    }

    // the second differences P0 - 2C + P2 in 16.16, and the larger of the two
    const i32 secondDiffX = shiftLeft(edgeNode->x1 - 2 * edgeNode->cx + edgeNode->x0, kFix16Shift);
    const i32 secondDiffY = shiftLeft(edgeNode->y1 - 2 * edgeNode->cy + edgeNode->y0, kFix16Shift);
    i32 widest = absoluteWrapping(secondDiffX);
    const i32 widestY = absoluteWrapping(secondDiffY);

    if (widest <= widestY) widest = widestY;
    const i32 stepBound = multiplyWrapping(widest >> kStepBoundShift, kStepBoundScale) / (tolerance >> kStepBoundShift);

    // the least shift k whose 4^k x 65536 reaches the bound
    shift = 0;
    u32 limit = kFix16One;
    if (u32(stepBound) > kFix16One) {
        do {
            shift++;
            if (shift == kMaxStepShift) break;
            limit <<= kStepBoundGrowthShift;
        } while (limit < u32(stepBound));
    }

    const i32 stepSecondX = secondDiffX >> shift;
    const i32 stepSecondY = secondDiffY >> shift;
    count = 1 << shift;
    dx = shiftLeft(edgeNode->cx - edgeNode->x0, kControlDoubleShift) + stepSecondX;
    dy = shiftLeft(edgeNode->cy - edgeNode->y0, kControlDoubleShift) + stepSecondY;
    ddx = stepSecondX * 2;
    ddy = stepSecondY * 2;
    dx0 = dx;
    dy0 = dy;
}

// 0xB40120
bool EdgeRec::at(i32 rowStart, i32 rowEnd, i32& outX, i32& outY, i32& frac) {
    if (shiftLeft(node->y1, kFix16Shift) <= rowStart || rowEnd <= shiftLeft(node->y0, kFix16Shift)) return false;
    if (rowStart < y) {
        x = shiftLeft(node->x0, kFix16Shift);
        y = shiftLeft(node->y0, kFix16Shift);
        dx = dx0;
        dy = dy0;
        index = 0;
    }

    done = false;
    if (node->straight) {
        outX = x;
        outY = y;
        if (rowStart <= y) {
            frac = 0;
            return true;
        }

        frac = fixMul(u32(rowStart - y), u32(dx / hi16(u32(dy))));
        return true;
    }

    i32 currentY = y;
    if (currentY < rowStart) {
        i32 currentX = x;
        i32 stepY = dy;
        i32 stepX = dx;
        i32 nextX = currentX + (stepX >> shift);
        i32 nextY = currentY + (stepY >> shift);

        if (nextY <= rowStart) {
            i32 stepIndex = index;
            i32 nextStepY = stepY + ddy;
            do {
                currentX = nextX;
                currentY = nextY;
                stepY = nextStepY;
                stepX = ddx + stepX;
                stepIndex++;
                nextX = currentX + (stepX >> shift);
                nextY = currentY + (stepY >> shift);
                nextStepY = stepY + ddy;
            } while (nextY <= rowStart);
            index = stepIndex;
        }

        x = currentX;
        dx = stepX;
        dy = stepY;
        y = currentY;
        outX = currentX;
        outY = currentY;
        if (0 < nextY - currentY) {
            frac = fixMul(u32(rowStart - currentY), u32(fixDiv(nextX - currentX, nextY - currentY)));
            return true;
        }
    } else {
        outX = x;
        outY = y;
    }

    frac = 0;
    return true;
}

// 0xB3FF70
bool EdgeRec::next(i32 rowLimit, i32& outX, i32& outY, i32& stepX, i32& stepY) {
    if (done) return false;
    if (!node->straight) {
        const i32 currentY = y;
        const i32 currentX = x;
        const i32 nextY = currentY + (dy >> shift);
        const i32 nextX = (dx >> shift) + currentX;

        if (nextY <= rowLimit) {
            index++;
            dy += ddy;
            x = nextX;
            dx += ddx;
            y = nextY;
            stepX = nextX - currentX;
            stepY = nextY - currentY;
            outX = nextX;
            outY = nextY;
            done = count <= index;
            goto finishStep;
        }

        stepX = nextX - currentX;
        stepY = nextY - currentY;
        if (stepY < 1) {
            outX = currentX;
            outY = rowLimit;
        } else {
            outX = fixMul(u32(rowLimit - currentY), u32(fixDiv(stepX, stepY))) + currentX;
            outY = rowLimit;
        }
    } else {
        const u32 rowOffset = u32(rowLimit - y);
        if (i32(rowOffset) < dy) {
            const i32 slope = dx / (dy >> kFix16Shift);
            outX = fixMul(u32(slope), rowOffset) + x;
        } else {
            outX = shiftLeft(node->x1, kFix16Shift);
            rowLimit = shiftLeft(node->y1, kFix16Shift);
        }

        outY = rowLimit;
        stepX = dx;
        stepY = dy;
    }

    done = true;
finishStep:
    if (stepY < 1) {
        stepX = 0;
        stepY = 1;
    }

    return true;
}

// 0xB40300
void ActiveEdge::start(const EdgeNode& edge, i32 row) {
    if (!edge.straight) {
        type = kTypeCurve;
        steps = (edge.y1 - edge.y0) * kCurveStepsPerRow;

        // the reciprocal of the step count, then its square from its two halves
        const i64 reciprocal = kReciprocalNumerator / i64(steps);
        const u32 low = u32(reciprocal);
        const i16 high = i16(u32(reciprocal) >> kFix16Shift);
        const u32 lowPart = low & kFix16LowMask;
        const i32 scale =
            i32((u32(i32(high) + i32(high)) * lowPart + ((lowPart * lowPart) >> kFix16Shift) + kReciprocalRoundHalf) >>
                kDifferenceExtraBits) +
            multiplyWrapping(multiplyWrapping(high, high), kReciprocalSquareScale);

        f10 = multiplyWrapping(multiplyWrapping(edge.x1 + edge.x0 - 2 * edge.cx, 2), scale);
        f14 = multiplyWrapping(multiplyWrapping(edge.y0 + edge.y1 - 2 * edge.cy, 2), scale);
        f8 = i32(low * u32((edge.cx - edge.x0) * 2) + u32(f10 >> 1));
        fC = i32(low * u32((edge.cy - edge.y0) * 2) + u32(f14 >> 1));
        x = shiftLeft(edge.x0, kFix16Shift);
        xPrev = x;
        y = shiftLeft(edge.y0, kFix16Shift);
        if (edge.y0 < row) advanceTo(shiftLeft(row, kFix16Shift));
        yEnd = edge.y1;

        return;
    }

    const i32 width = edge.x1 - edge.x0;
    if (width == 0) {
        type = kTypeVertical;
        f8 = 0;
        x = shiftLeft(edge.x0, kFix16Shift);
        xPrev = x;
        yEnd = edge.y1;

        return;
    }

    i32 slope = shiftLeft(width, kFix16Shift);
    type = kTypeLine;
    const i32 height = edge.y1 - edge.y0;
    if (height != 1) slope = slope / height;
    x = shiftLeft(edge.x0, kFix16Shift);
    xPrev = x;
    const i32 rows = row - edge.y0;
    if (rows != 0) x += multiplyWrapping(rows, slope);
    f8 = slope;
    yEnd = edge.y1;
}

// 0xB40480: the curve's x and y are 16.16 and advance by differences with 8 more fraction bits
void ActiveEdge::advanceTo(i32 rowRaw) {
    i32 currentX = x;
    i32 currentY = y;
    i32 stepsLeft = steps;
    i32 stepX = f8;
    i32 stepY = fC;

    xPrev = currentX;
    for (; currentY < rowRaw && -1 < stepsLeft; stepsLeft--) {
        currentY += stepY >> kDifferenceExtraBits;
        currentX += stepX >> kDifferenceExtraBits;
        stepX += f10;
        stepY += f14;
    }

    fC = stepY;
    y = currentY;
    f8 = stepX;
    x = currentX;
    steps = stepsLeft;
}

}  // namespace LyN::FIRe::Tessellation
