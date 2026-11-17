// Stroke: the exe's stroker, the part of FIRe's tessellator that draws a line style's paths as an outline
// (docs/formats/fire.md 8.7, item 6). Two functions are the public face:
//   strokeWidth  the width of a line in the units of the matrix's output (0xB03F40);
//   strokeEdges  a style's paths through the matrix, offset to both sides by half the width, closed or capped
//                with arcs, and handed to the segment sink as the outline's edges (0xB521E0).
// The `Stroker` below (0xB48D10..0xB4A, with the helpers above it) does the offsetting: a path is begun, its curves
// are added one by one, and it is ended (closed where it began, or capped); joins and caps are round arcs whatever
// the line style says. All of it is 16.16 fixed point in 32-bit wrap-around arithmetic, as the exe does it.
// Specified by docs/formats/fire.md 8.7 (the golden cases of `zd_fire --tess-check` check it to the bit).
#include "FIRe/Tessellation/Mesh.h"
#include "FIRe/Tessellation/Stroke.h"

#include <algorithm>
#include <vector>

#include "FIRe/Tessellation/Fix16Math.h"

namespace LyN::FIRe::Tessellation {

namespace {

// the device byte +0x12E (docs/formats/fire.md 4.1): with it at 4 a stroke is never under 4 units
// (a pixel), so the thin strokes of 0xB49680 and 0xB49980 aren't reached
constexpr i32 kQuality = 4;

// 16.16 fixed point: 1.0 (0x10000), as the stroker's ratios use it; and 360 degrees (0x1680000), angles being
// degrees in 16.16
constexpr i32 kStrokeFixedOne = 0x10000;
constexpr u32 kStrokeFullTurn = 0x1680000u;

// the largest and the smallest 32-bit integer, which the exe's fixed-point divide and the path's "no point yet" use
constexpr i32 kStrokeInt32Max = 0x7FFFFFFF;
constexpr i32 kStrokeInt32Min = i32(0x80000000);

// the stroker's "no point yet" value of a coordinate (+0x4C: the last point of a path that has none)
constexpr i32 kStrokeNoPoint = kStrokeInt32Min;

// 0xB407F0: a curve bends enough to be cut when its control point is this far (octagon distance) from the chord's
// middle, and the chord is shorter than twice that distance
constexpr i32 kStrokeBendMinDistance = 7;

// 0xB49410: a curve is halved up to this many pieces deep
constexpr size_t kStrokeMaxSplitDepth = 5;

// 0xB48DE0: the widths (in units, 4 to the pixel) at which a line along a row or a column is snapped, and the least
// length (twelve units, three pixels) such a line has to have to be snapped
constexpr i32 kStrokePixelWidth = 4;         // one pixel: snapped to the pixel centres
constexpr i32 kStrokeTwoPixelWidth = 8;      // two pixels: snapped to the pixel edges
constexpr i32 kStrokeThreePixelWidth = 0xC;  // three pixels: snapped to the pixel centres
constexpr i32 kStrokeMinSnapLength = 0xC;

// 0xB48DE0: the pixel grid the snap works on: a pixel is 4 units, so `& ~3` is its start and `+ 2` its centre
constexpr u32 kStrokePixelMask = 0xFFFFFFFCu;  // ~3
constexpr u32 kStrokeHalfPixel = 2u;

// 0xB49260: the join's arc from one point to the other, in angles of 16.16 degrees
constexpr i32 kStrokeJoinLineDistance = 5;        // points closer than this (octagon distance) are joined by a line
constexpr i32 kStrokeArcStepAngle = 0x2D0000;     // 45 degrees: the longest step of an arc
constexpr i32 kStrokeArcStepRounding = 0x2C0000;  // 44 degrees: added before the division, rounding the steps up
constexpr u32 kStrokeArcMinAngle = 0x10001u;      // an arc of a degree (0x10000) or less is a line
constexpr u32 kStrokeArcAngleSpan = 0xB2FFFFu;    // the arcs from that up to 180 degrees (0xB40000) are arcs
constexpr i32 kStrokeMaxArcSteps = 16;            // the corner array's size (a half circle needs four)

// 0xB03F40: 1 / sqrt 2 in 16.16 (0xB505 = 46341)
constexpr u32 kStrokeInverseSqrt2 = 0xB505u;

// 0xB521E0 gives the sink the winding rule (the fill-rule level of an EdgeNode: 1 even-odd, 2 winding)
constexpr u8 kStrokeWindingLevel = 2;

// 0xB03BC0 with no translation: a point through the matrix
Point2 transform(const i32 matrix[4], i32 x, i32 y) {
    Point2 point;
    point.x = fixMul(u32(matrix[0]), u32(x)) + fixMul(u32(matrix[2]), u32(y));
    point.y = fixMul(u32(matrix[1]), u32(x)) + fixMul(u32(matrix[3]), u32(y));

    return point;
}

i32 absWrap(i32 value) { return value < 0 ? i32(0u - u32(value)) : value; }

// 0xB407F0: a curve that bends enough to be cut before it's offset (the control point 7 or more
// from the chord's middle, the chord shorter than twice that)
bool bendsEnough(const Segment& curve) {
    if (curve.straight) return false;

    const Point2 chordMiddle{(curve.x0 + curve.x1) >> 1, (curve.y0 + curve.y1) >> 1};
    const i32 bend = octagonDistance({curve.cx, curve.cy}, chordMiddle);
    if (bend < kStrokeBendMinDistance) return false;

    return octagonDistance({curve.x0, curve.y0}, {curve.x1, curve.y1}) < bend * 2;
}

// 0xB40670, as the stroker uses it
void halve(const Segment& curve, Segment& first, Segment& second) {
    const i32 firstControlX = (curve.x0 + curve.cx) >> 1;
    const i32 secondControlX = (curve.x1 + curve.cx) >> 1;
    const i32 secondControlY = (curve.y1 + curve.cy) >> 1;
    const i32 firstControlY = (curve.y0 + curve.cy) >> 1;
    const i32 middleX = (secondControlX + firstControlX) >> 1;
    const i32 middleY = (secondControlY + firstControlY) >> 1;

    first = {curve.x0, curve.y0, firstControlX, firstControlY, middleX, middleY, curve.straight};
    second = {middleX, middleY, secondControlX, secondControlY, curve.x1, curve.y1, curve.straight};
}

// 0xB404F0: the offset curve from a to b, its control point the first tangent (or the last, the
// longer of the two) scaled by the ratio of the offset chord to the chord
Segment offsetCurve(const Segment& curve, const Point2& from, const Point2& to) {
    i32 ratio;
    const i32 chord = hypot16(curve.x0 - curve.x1, curve.y0 - curve.y1);
    if (chord <= 0) {
        ratio = kStrokeFixedOne;
    } else {
        const i32 offsetChord = hypot16(from.x - to.x, from.y - to.y);
        if (offsetChord == 0 || chord == kStrokeInt32Max || chord == kStrokeInt32Min)
            ratio = 0;
        else
            ratio = fixDiv(offsetChord, chord);
    }

    const Point2 startTangent{curve.cx - curve.x0, curve.cy - curve.y0};
    const Point2 endTangent{curve.cx - curve.x1, curve.cy - curve.y1};
    Point2 control;

    if (octagonLength(startTangent.x, startTangent.y) > octagonLength(endTangent.x, endTangent.y)) {
        const Point2 scaled = scaleBy(startTangent, ratio);
        control = {from.x + scaled.x, from.y + scaled.y};
    } else {
        const Point2 scaled = scaleBy(endTangent, ratio);
        control = {to.x + scaled.x, to.y + scaled.y};
    }

    return {from.x, from.y, control.x, control.y, to.x, to.y, false};
}

Segment line(const Point2& from, const Point2& to) {
    return {from.x, from.y, (from.x + to.x) >> 1, (from.y + to.y) >> 1, to.x, to.y, true};
}

class Stroker {
public:
    explicit Stroker(SegmentSink& sink) : sink_(sink) {}

    // 0xB490A0: a path begins
    void begin(i32 width) {
        started_ = false;
        width_ = std::max(kQuality, width);
        last_ = {kStrokeNoPoint, kStrokeNoPoint};
    }

    // 0xB48DE0: a curve of the path
    void add(const Segment& curve) {
        if (curve.x0 == curve.x1 && curve.y0 == curve.y1 && curve.x0 == curve.cx && curve.y0 == curve.cy) return;

        if (!curve.straight) {
            coverage().strokeCurves++;
            offset(curve);
        } else {
            coverage().strokeLines++;

            // a line straight along a row or a column, of 4 or 12 units (a pixel, three) snapped to
            // the centres of the pixels, of 8 to their edges
            Segment snapped = curve;
            if (width_ == kStrokePixelWidth || width_ == kStrokeThreePixelWidth) {
                if (snapped.x0 == snapped.x1 && absWrap(snapped.y0 - snapped.y1) > kStrokeMinSnapLength) {
                    snapped.x0 = i32((u32(snapped.x0) & kStrokePixelMask) + kStrokeHalfPixel);
                    snapped.x1 = snapped.x0;
                } else if (snapped.y0 == snapped.y1 && absWrap(snapped.x0 - snapped.x1) > kStrokeMinSnapLength) {
                    snapped.y0 = i32((u32(snapped.y0) & kStrokePixelMask) + kStrokeHalfPixel);
                    snapped.y1 = snapped.y0;
                }
            } else if (width_ == kStrokeTwoPixelWidth) {
                if (snapped.x0 == snapped.x1 && absWrap(snapped.y0 - snapped.y1) > kStrokeMinSnapLength) {
                    snapped.x0 = i32((u32(snapped.x0) + kStrokeHalfPixel) & kStrokePixelMask);
                    snapped.x1 = snapped.x0;
                } else if (snapped.y0 == snapped.y1 && absWrap(snapped.x0 - snapped.x1) > kStrokeMinSnapLength) {
                    snapped.y0 = i32((u32(snapped.y0) + kStrokeHalfPixel) & kStrokePixelMask);
                    snapped.y1 = snapped.y0;
                }
            }

            if (snapped.x0 != curve.x0 || snapped.y0 != curve.y0) coverage().strokeHinted++;
            offset(snapped);
        }

        last_ = {curve.x1, curve.y1};
    }

    // 0xB490E0: the path ends, closed where it began or capped
    void end() {
        if (!started_) {
            if (last_.x != kStrokeNoPoint) {
                // a dot: two half circles
                const i32 half = width_ >> 1;
                coverage().dots++;
                const Point2 top{last_.x, last_.y + (width_ - half)};
                const Point2 bottom{last_.x, last_.y - half};
                join(bottom, top, last_);
                join(top, bottom, last_);
            }

            return;
        }

        if (absWrap(startPoint_.x - endPoint_.x) < 1 && absWrap(startPoint_.y - endPoint_.y) < 1) {
            coverage().pathsClosed++;
            join(firstLeft_, lastLeft_, endPoint_);
            join(lastRight_, firstRight_, endPoint_);
        } else {
            coverage().capsOpen++;
            join(firstLeft_, firstRight_, startPoint_);
            join(lastRight_, lastLeft_, endPoint_);
        }

        started_ = false;
    }

private:
    // 0xB49410: a segment offset to both sides by half the width; a curve that bends is cut first
    void offset(const Segment& curve) {
        std::vector<Segment> stack{curve};
        while (!stack.empty()) {
            const Segment top = stack.back();
            if (stack.size() - 1 < kStrokeMaxSplitDepth && bendsEnough(top)) {
                Segment first, second;
                coverage().strokeSplits++;
                halve(top, first, second);
                stack.back() = second;
                stack.push_back(first);

                continue;
            }

            stack.pop_back();
            emit(top);
        }
    }

    // the offset of one piece to both sides (its ends' normals, half the width long), then the join to the piece before
    void emit(const Segment& curve) {
        const i32 half = width_ >> 1;
        Point2 startNormal{curve.cy - curve.y0, curve.x0 - curve.cx};
        if (startNormal.x == 0 && startNormal.y == 0) startNormal = {curve.y1 - curve.y0, curve.x0 - curve.x1};
        scaleToLength(startNormal, half);

        Point2 endNormal = startNormal;
        if (!curve.straight) {
            endNormal = {curve.y1 - curve.cy, curve.cx - curve.x1};
            if (endNormal.x == 0 && endNormal.y == 0) endNormal = {curve.y1 - curve.y0, curve.x0 - curve.x1};
            scaleToLength(endNormal, half);
        }

        const Point2 leftStart{startNormal.x + curve.x0, startNormal.y + curve.y0};
        const Point2 rightStart{curve.x0 - startNormal.x, curve.y0 - startNormal.y};
        const Point2 leftEnd{endNormal.x + curve.x1, endNormal.y + curve.y1};
        const Point2 rightEnd{curve.x1 - endNormal.x, curve.y1 - endNormal.y};

        if (!curve.straight) {
            Segment left = offsetCurve(curve, leftStart, leftEnd);
            std::swap(left.x0, left.x1);
            std::swap(left.y0, left.y1);
            sink_.add(left);
            sink_.add(offsetCurve(curve, rightStart, rightEnd));
        } else {
            sink_.add(line(leftEnd, leftStart));
            sink_.add(line(rightStart, rightEnd));
        }

        if (!started_) {
            firstLeft_ = leftStart;
            startPoint_ = {curve.x0, curve.y0};
            firstRight_ = rightStart;
            started_ = true;
        } else {
            join(leftStart, lastLeft_, endPoint_);
            join(lastRight_, rightStart, endPoint_);
        }

        lastLeft_ = leftEnd;
        endPoint_ = {curve.x1, curve.y1};
        lastRight_ = rightEnd;
    }

    // 0xB49260: the arc from a to b about the centre, in steps of 45 degrees at most, each a curve
    // whose control point is where the tangents meet; a line where the points are under 5 apart or
    // the arc is under a degree or over 180
    void join(const Point2& from, const Point2& to, const Point2& centre) {
        if (octagonDistance(from, to) < kStrokeJoinLineDistance) {
            coverage().joinLines++;
            sink_.add(line(from, to));

            return;
        }

        i32 angleFrom = angleOf(from, centre);
        const i32 angleTo = angleOf(to, centre);
        if (angleFrom < angleTo) {
            angleFrom = i32(u32(angleFrom) + kStrokeFullTurn +
                            ((u32(angleTo - angleFrom) - 1u) / kStrokeFullTurn) * kStrokeFullTurn);
        }

        const i32 delta = angleFrom - angleTo;
        if (kStrokeArcAngleSpan < u32(delta) - kStrokeArcMinAngle) {
            coverage().joinLines++;
            sink_.add(line(from, to));

            return;
        }

        coverage().joinArcs++;
        i32 steps = (delta + kStrokeArcStepRounding) / kStrokeArcStepAngle;
        if (steps < 1) steps = 1;

        const i32 step = -(delta / steps);
        const i32 halfStep = step >> 1;
        const i32 radius = fixDiv(width_ >> 1, cos16(halfStep));
        i32 angle = angleFrom + halfStep;
        Point2 corners[kStrokeMaxArcSteps];

        for (i32 k = 0; k < steps; k++) {
            corners[k] = onCircle(radius, angle, centre);
            angle += step;
        }

        Point2 arcStart = from;
        for (i32 k = 0; k < steps; k++) {
            Point2 arcEnd = to;
            if (k != steps - 1) {
                arcEnd = {(corners[k + 1].x + corners[k].x) >> 1, (corners[k + 1].y + corners[k].y) >> 1};
            }

            sink_.add({arcStart.x, arcStart.y, corners[k].x, corners[k].y, arcEnd.x, arcEnd.y, false});
            arcStart = arcEnd;
        }
    }

    SegmentSink& sink_;
    i32 width_ = kQuality;
    bool started_ = false;
    Point2 last_{kStrokeNoPoint, kStrokeNoPoint};  // +0x4C
    Point2 firstLeft_, startPoint_, firstRight_;   // +0x1C, +0x24, +0x2C
    Point2 lastLeft_, endPoint_, lastRight_;       // +0x34, +0x3C, +0x44
};

}  // namespace

i32 strokeWidth(const i32 matrix[4], u16 widthTwips) {
    const Point2 across = transform(matrix, widthTwips, widthTwips);
    const i32 acrossLength = hypot16(across.x, across.y);
    const i32 width = fixMul(u32(acrossLength), kStrokeInverseSqrt2);

    if (widthTwips < 1 || width > 0) return width;
    return 1;
}

EdgeNode* strokeEdges(Arena& arena, const i32 matrix[4], const FillPaths& record, u16 widthTwips) {
    coverage().strokes++;
    SegmentSink sink(arena, kStrokeWindingLevel);
    Stroker stroker(sink);
    const i32 width = strokeWidth(matrix, widthTwips);

    for (const Path& path : record.paths) {
        Point2 previous = transform(matrix, path.x0, path.y0);
        stroker.begin(width);
        for (const PathNode& node : path.nodes) {
            Segment segment;
            segment.x0 = previous.x;
            segment.y0 = previous.y;

            const Point2 control = transform(matrix, node.cx, node.cy);
            segment.cx = control.x;
            segment.cy = control.y;
            if (node.cx == node.ex && node.cy == node.ey) {
                segment.x1 = control.x;
                segment.y1 = control.y;
                segment.straight = true;
            } else {
                const Point2 end = transform(matrix, node.ex, node.ey);
                segment.x1 = end.x;
                segment.y1 = end.y;
                segment.straight = false;
            }

            stroker.add(segment);
            previous = {segment.x1, segment.y1};
        }

        stroker.end();
    }

    return sink.finish();
}

}  // namespace LyN::FIRe::Tessellation
