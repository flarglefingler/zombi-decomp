#include "FIRe/Tessellation/coverage.h"
#include "FIRe/Tessellation/Stroke.h"

#include <algorithm>
#include <vector>

#include "FIRe/Tessellation/fix16.h"
#include "FIRe/Tessellation/trig.h"

namespace LyN::FIRe::Tessellation {

namespace {

// the device byte +0x12E (docs/formats/fire.md 4.1): with it at 4 a stroke is never under 4 units
// (a pixel), so the thin strokes of 0xB49680 and 0xB49980 aren't reached
constexpr i32 kQuality = 4;

// 0xB03BC0 with no translation: a point through the matrix
Point2 transform(const i32 m[4], i32 x, i32 y) {
    Point2 p;
    p.x = fixMul(u32(m[0]), u32(x)) + fixMul(u32(m[2]), u32(y));
    p.y = fixMul(u32(m[1]), u32(x)) + fixMul(u32(m[3]), u32(y));
    return p;
}

i32 absWrap(i32 v) { return v < 0 ? i32(0u - u32(v)) : v; }

// 0xB407F0: a curve that bends enough to be cut before it's offset (the control point 7 or more
// from the chord's middle, the chord shorter than twice that)
bool bendsEnough(const Segment& s) {
    if (s.straight) return false;
    const Point2 mid{(s.x0 + s.x1) >> 1, (s.y0 + s.y1) >> 1};
    const i32 d = octagonDistance({s.cx, s.cy}, mid);
    if (d < 7) return false;

    return octagonDistance({s.x0, s.y0}, {s.x1, s.y1}) < d * 2;
}

// 0xB40670, as the stroker uses it
void halve(const Segment& s, Segment& first, Segment& second) {
    const i32 ax = (s.x0 + s.cx) >> 1;
    const i32 bx = (s.x1 + s.cx) >> 1;
    const i32 by = (s.y1 + s.cy) >> 1;
    const i32 ay = (s.y0 + s.cy) >> 1;
    const i32 mx = (bx + ax) >> 1;
    const i32 my = (by + ay) >> 1;

    first = {s.x0, s.y0, ax, ay, mx, my, s.straight};
    second = {mx, my, bx, by, s.x1, s.y1, s.straight};
}

// 0xB404F0: the offset curve from a to b, its control point the first tangent (or the last, the
// longer of the two) scaled by the ratio of the offset chord to the chord
Segment offsetCurve(const Segment& s, const Point2& a, const Point2& b) {
    i32 ratio;
    const i32 chord = hypot16(s.x0 - s.x1, s.y0 - s.y1);
    if (chord <= 0) {
        ratio = 0x10000;
    } else {
        const i32 offsetChord = hypot16(a.x - b.x, a.y - b.y);
        if (offsetChord == 0 || chord == 0x7FFFFFFF || chord == i32(0x80000000))
            ratio = 0;
        else
            ratio = fixDiv(offsetChord, chord);
    }

    const Point2 startTangent{s.cx - s.x0, s.cy - s.y0};
    const Point2 endTangent{s.cx - s.x1, s.cy - s.y1};
    Point2 control;

    if (octagonLength(startTangent.x, startTangent.y) > octagonLength(endTangent.x, endTangent.y)) {
        const Point2 t = scaleBy(startTangent, ratio);
        control = {a.x + t.x, a.y + t.y};
    } else {
        const Point2 t = scaleBy(endTangent, ratio);
        control = {b.x + t.x, b.y + t.y};
    }

    return {a.x, a.y, control.x, control.y, b.x, b.y, false};
}

Segment line(const Point2& a, const Point2& b) {
    return {a.x, a.y, (a.x + b.x) >> 1, (a.y + b.y) >> 1, b.x, b.y, true};
}

class Stroker {
public:
    explicit Stroker(SegmentSink& sink) : sink_(sink) {}

    // 0xB490A0: a path begins
    void begin(i32 width) {
        started_ = false;
        width_ = std::max(kQuality, width);
        last_ = {i32(0x80000000), i32(0x80000000)};
    }

    // 0xB48DE0: a curve of the path
    void add(const Segment& s) {
        if (s.x0 == s.x1 && s.y0 == s.y1 && s.x0 == s.cx && s.y0 == s.cy) return;
        if (!s.straight) {
            coverage().strokeCurves++;
            offset(s);
        } else {
            coverage().strokeLines++;

            // a line straight along a row or a column, of 4 or 12 units (a pixel, three) snapped to
            // the centres of the pixels, of 8 to their edges
            Segment h = s;
            if (width_ == 4 || width_ == 0xC) {
                if (h.x0 == h.x1 && absWrap(h.y0 - h.y1) > 0xC) {
                    h.x0 = i32((u32(h.x0) & 0xFFFFFFFCu) + 2);
                    h.x1 = h.x0;
                } else if (h.y0 == h.y1 && absWrap(h.x0 - h.x1) > 0xC) {
                    h.y0 = i32((u32(h.y0) & 0xFFFFFFFCu) + 2);
                    h.y1 = h.y0;
                }
            } else if (width_ == 8) {
                if (h.x0 == h.x1 && absWrap(h.y0 - h.y1) > 0xC) {
                    h.x0 = i32((u32(h.x0) + 2) & 0xFFFFFFFCu);
                    h.x1 = h.x0;
                } else if (h.y0 == h.y1 && absWrap(h.x0 - h.x1) > 0xC) {
                    h.y0 = i32((u32(h.y0) + 2) & 0xFFFFFFFCu);
                    h.y1 = h.y0;
                }
            }

            if (h.x0 != s.x0 || h.y0 != s.y0) coverage().strokeHinted++;
            offset(h);
        }

        last_ = {s.x1, s.y1};
    }

    // 0xB490E0: the path ends, closed where it began or capped
    void end() {
        if (!started_) {
            if (last_.x != i32(0x80000000)) {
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
    void offset(const Segment& in) {
        std::vector<Segment> stack{in};
        while (!stack.empty()) {
            const Segment top = stack.back();
            if (stack.size() - 1 < 5 && bendsEnough(top)) {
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

    void emit(const Segment& s) {
        const i32 half = width_ >> 1;
        Point2 v0{s.cy - s.y0, s.x0 - s.cx};
        if (v0.x == 0 && v0.y == 0) v0 = {s.y1 - s.y0, s.x0 - s.x1};
        scaleToLength(v0, half);
        Point2 v1 = v0;
        if (!s.straight) {
            v1 = {s.y1 - s.cy, s.cx - s.x1};
            if (v1.x == 0 && v1.y == 0) v1 = {s.y1 - s.y0, s.x0 - s.x1};
            scaleToLength(v1, half);
        }

        const Point2 leftStart{v0.x + s.x0, v0.y + s.y0}, rightStart{s.x0 - v0.x, s.y0 - v0.y};
        const Point2 leftEnd{v1.x + s.x1, v1.y + s.y1}, rightEnd{s.x1 - v1.x, s.y1 - v1.y};
        if (!s.straight) {
            Segment left = offsetCurve(s, leftStart, leftEnd);
            std::swap(left.x0, left.x1);
            std::swap(left.y0, left.y1);
            sink_.add(left);
            sink_.add(offsetCurve(s, rightStart, rightEnd));
        } else {
            sink_.add(line(leftEnd, leftStart));
            sink_.add(line(rightStart, rightEnd));
        }

        if (!started_) {
            firstLeft_ = leftStart;
            startPoint_ = {s.x0, s.y0};
            firstRight_ = rightStart;
            started_ = true;
        } else {
            join(leftStart, lastLeft_, endPoint_);
            join(lastRight_, rightStart, endPoint_);
        }

        lastLeft_ = leftEnd;
        endPoint_ = {s.x1, s.y1};
        lastRight_ = rightEnd;
    }

    // 0xB49260: the arc from a to b about the centre, in steps of 45 degrees at most, each a curve
    // whose control point is where the tangents meet; a line where the points are under 5 apart or
    // the arc is under a degree or over 180
    void join(const Point2& a, const Point2& b, const Point2& centre) {
        if (octagonDistance(a, b) < 5) {
            coverage().joinLines++;
            sink_.add(line(a, b));
            return;
        }

        i32 angleA = angleOf(a, centre);
        const i32 angleB = angleOf(b, centre);
        if (angleA < angleB)
            angleA = i32(u32(angleA) + 0x1680000u + ((u32(angleB - angleA) - 1u) / 0x1680000u) * 0x1680000u);
        i32 delta = angleA - angleB;
        if (0xB2FFFFu < u32(delta) - 0x10001u) {
            coverage().joinLines++;
            sink_.add(line(a, b));
            return;
        }

        coverage().joinArcs++;
        i32 steps = (delta + 0x2C0000) / 0x2D0000;
        if (steps < 1) steps = 1;
        const i32 step = -(delta / steps);
        const i32 halfStep = step >> 1;
        const i32 radius = fixDiv(width_ >> 1, cos16(halfStep));
        i32 angle = angleA + halfStep;
        Point2 corners[16];

        for (i32 k = 0; k < steps; k++) {
            corners[k] = onCircle(radius, angle, centre);
            angle += step;
        }

        Point2 from = a;
        for (i32 k = 0; k < steps; k++) {
            Point2 to = k == steps - 1
                            ? b
                            : Point2{(corners[k + 1].x + corners[k].x) >> 1, (corners[k + 1].y + corners[k].y) >> 1};

            sink_.add({from.x, from.y, corners[k].x, corners[k].y, to.x, to.y, false});
            from = to;
        }
    }

    SegmentSink& sink_;
    i32 width_ = kQuality;
    bool started_ = false;
    Point2 last_{i32(0x80000000), i32(0x80000000)};  // +0x4C
    Point2 firstLeft_, startPoint_, firstRight_;     // +0x1C, +0x24, +0x2C
    Point2 lastLeft_, endPoint_, lastRight_;         // +0x34, +0x3C, +0x44
};

}  // namespace

i32 strokeWidth(const i32 m[4], u16 widthTwips) {
    const Point2 across = transform(m, widthTwips, widthTwips);
    const i32 h = hypot16(across.x, across.y);
    const i32 w = fixMul(u32(h), 0xB505u);

    if (widthTwips < 1 || w > 0) return w;
    return 1;
}

EdgeNode* strokeEdges(Arena& arena, const i32 m[4], const FillPaths& record, u16 widthTwips) {
    coverage().strokes++;
    SegmentSink sink(arena, 2);
    Stroker stroker(sink);
    const i32 width = strokeWidth(m, widthTwips);

    for (const Path& path : record.paths) {
        Point2 previous = transform(m, path.x0, path.y0);
        stroker.begin(width);
        for (const PathNode& n : path.nodes) {
            Segment s;
            s.x0 = previous.x;
            s.y0 = previous.y;
            const Point2 control = transform(m, n.cx, n.cy);
            s.cx = control.x;
            s.cy = control.y;
            if (n.cx == n.ex && n.cy == n.ey) {
                s.x1 = control.x;
                s.y1 = control.y;
                s.straight = true;
            } else {
                const Point2 end = transform(m, n.ex, n.ey);
                s.x1 = end.x;
                s.y1 = end.y;
                s.straight = false;
            }

            stroker.add(s);
            previous = {s.x1, s.y1};
        }

        stroker.end();
    }

    return sink.finish();
}

}  // namespace LyN::FIRe::Tessellation
