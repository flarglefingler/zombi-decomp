#include <algorithm>
#include <cmath>

#include "Sound/Snf/BindGeometry.h"
#include "Sound/Snf/BindPerimeter.h"
#include "Sound/Snf/BindShape.h"

// BindProgress: how far a listener has gone through a bind (a door between two sound areas), and where its sides are.
// For each bind shape type this file holds the progression (vt+8: 0 on side 0, 1 on side 1, 0.5 at the door quad,
// plus the angle to the door and the positions the sound is heard from), the side points (vt+0xC) and the values
// computed once when a shape is loaded (finishBindShape). The shape types are the exe's classes, one function each.
// Specified in docs/formats/sound.md, Sound fields; the inside tests are in BindShape.cpp, the plane geometry in
// BindGeometry.cpp, the type 4 polygon in BindPerimeter.cpp.
//
// The bind shapes' progression through the bind (vt+8) and their side points (vt+0xC), transcribed from
// the exe's classes (vtables 0xCB16B8 type 0, 0xCB16D0 type 2, 0xCB171C type 5, 0xCB1734 type 6,
// 0xCB174C type 7), in the exe's single-precision operation order (CMakeLists.txt, no fused
// multiply-adds). Every progression ends with the open level (0x84C080).
namespace LyN::Sound {

namespace {

using namespace Bindgeo;

// The shape types (SoundField::Bind::type, m_loadedBindType) and the exe's class that progresses each.
constexpr u32 kShapeSegments = 0;   // 0x84C970 (vtable 0xCB16B8): the segment between a point pair
constexpr u32 kShapeDoorQuad = 2;   // 0x84CBC0 (vtable 0xCB16D0): a door quad with transition zones
constexpr u32 kShapePerimeter = 4;  // 0x8512A0: a polygon (BindPerimeter.cpp)
constexpr u32 kShapeLine = 5;       // 0x852B40 (vtable 0xCB171C): a line with a falloff
constexpr u32 kShapeMidQuad = 6;    // 0x8546C0 (vtable 0xCB1734): a quad with a mid-line
constexpr u32 kShapeEllipses = 7;   // 0x8562F0 (vtable 0xCB174C): a quad with a half-ellipse on each face

// Type 6 and 7 shapes hold six points: the quad p0 p1 p2 p3 and the mid-line p4 p5 (0x854390, 0x8577B0).
constexpr size_t kMidLineShapePointCount = 6;

// mu_TransitionFlag bit 0: the shape also writes the angle to the door (0x84E2C0).
constexpr u32 kTransitionAngleBit = 1;

// The type 5 shape's falloff curve is the eighth entry of its curve list (0x852D00).
constexpr size_t kLineFalloffCurveIndex = 7;

// What the exe puts in place of a zero length or depth before it divides by it.
constexpr f32 kZeroGuard = 1e-05f;

// Radians to degrees (0x84E2C0).
constexpr f32 kDegreesPerRadian = 57.295776f;

f32 clamp01(f32 value) {
    // The exe's two-step clamp: `v − 0 < 0` then `1 − v < 0`
    f32 result = value;
    if (value - 0.0f < 0.0f) result = 0.0f;
    if (1.0f - value < 0.0f) result = 1.0f;

    return result;
}

V3 lerp(const V3& from, const V3& to, f32 t) {
    // `a · (1 − t) + b · t`
    const f32 weightFrom = 1.0f - t;
    return {from.x * weightFrom + to.x * t, from.y * weightFrom + to.y * t, from.z * weightFrom + to.z * t};
}

// 0x84E2C0: the angle (degrees) between the listener's facing and the direction to the door, which
// the shapes whose transition flag has bit 0 write beside the progression. `t` is the final
// progression: the line it takes is the p0p1 face before the middle, p2p3 after it, and at exactly 0.5
// the line between the faces at the listener's place along the middle.
f32 doorAngle(const V3& p0, const V3& p1, const V3& p2, const V3& p3, f32 t, const V3& listenerPosition,
              Gear::Vec3 listenerForward) {
    const V3 listener{listenerPosition.x, listenerPosition.y, 0.0f};
    const V3 flat0{p0.x, p0.y, 0.0f}, flat1{p1.x, p1.y, 0.0f}, flat2{p2.x, p2.y, 0.0f}, flat3{p3.x, p3.y, 0.0f};
    const V3 facing{listenerForward.x, listenerForward.y, 0.0f};
    V3 lineStart, lineEnd;

    if (0.5f <= t) {
        if (t <= 0.5f) {
            const V3 middle01{(flat0.x + flat1.x) * 0.5f, (flat0.y + flat1.y) * 0.5f, (flat0.z + flat1.z) * 0.5f};
            const V3 middle23{(flat2.x + flat3.x) * 0.5f, (flat2.y + flat3.y) * 0.5f, (flat2.z + flat3.z) * 0.5f};
            const f32 share = clamp01(alongFraction(listener, middle01, middle23));

            lineStart = lerp(flat0, flat2, share);
            lineEnd = lerp(flat1, flat3, share);
        } else {
            lineStart = flat2;
            lineEnd = flat3;
        }
    } else {
        lineStart = flat0;
        lineEnd = flat1;
    }

    const f32 fraction = alongFraction(listener, lineStart, lineEnd);
    V3 toward;
    if (0.0f <= fraction) {
        if (fraction <= 1.0f) {
            // 0x498B10: (l1 − l0) × z, normalized (0x498C00)
            const V3 direction{lineEnd.x - lineStart.x, lineEnd.y - lineStart.y, lineEnd.z - lineStart.z};
            toward = normalized(cross(direction, V3{0, 0, 1}));
        } else {
            toward = {lineEnd.x - listener.x, lineEnd.y - listener.y, lineEnd.z - listener.z};
            if (0.5f < t) toward = {listener.x - lineEnd.x, listener.y - lineEnd.y, listener.z - lineEnd.z};
        }
    } else {
        toward = {lineStart.x - listener.x, lineStart.y - listener.y, lineStart.z - listener.z};
        if (0.5f < t) toward = {listener.x - lineStart.x, listener.y - lineStart.y, listener.z - lineStart.z};
    }

    const f32 angle = signedAngle(facing, toward);
    return angle * kDegreesPerRadian;
}

// 0x84C970
void progressionSegments(const SoundField::Bind& shape, f32 open, const V3& listenerPosition, BindFrame& out) {
    V3 segmentStart, segmentEnd;
    zeroSegment(shape, listenerPosition, segmentStart, segmentEnd);

    const f32 t = alongFraction(listenerPosition, segmentStart, segmentEnd);
    out.progression = bindShapeOpenProgression(clamp01(t), open);
}

// 0x852D00: the falloff with the distance from the line
f32 lineFalloff(const SoundField::Bind& shape, const V3& listenerPosition, const BindCurveFn& curve) {
    f32 falloff = 1.0f;
    const f32 outerDepth = at(shape.depths, 0), innerDepth = at(shape.depths, 1);
    if (innerDepth <= outerDepth && outerDepth != innerDepth) {
        const V3 lineStart = v3(point(shape, 0)), lineEnd = v3(point(shape, 1));
        const V3 direction = normalized(V3{lineEnd.x - lineStart.x, lineEnd.y - lineStart.y, lineEnd.z - lineStart.z});
        const V3 fromStart{listenerPosition.x - lineStart.x, listenerPosition.y - lineStart.y,
                           listenerPosition.z - lineStart.z};
        const f32 distanceToLine = std::sqrt(lengthSq(cross(direction, fromStart)));

        if (innerDepth < distanceToLine) {
            if (distanceToLine < outerDepth)
                falloff = (outerDepth - distanceToLine) / (outerDepth - innerDepth);
            else
                falloff = 0.0f;
        } else {
            falloff = 1.0f;
        }
    }

    if (shape.curves.size() > kLineFalloffCurveIndex && shape.curves[kLineFalloffCurveIndex])
        falloff = curve(shape.curves[kLineFalloffCurveIndex], falloff);

    return clamp01(falloff);
}

// 0x852B40
void progressionLine(const SoundField::Bind& shape, f32 open, const V3& listenerPosition, const BindCurveFn& curve,
                     BindFrame& out) {
    const V3 lineStart = v3(point(shape, 0)), lineEnd = v3(point(shape, 1));
    f32 t = alongFraction(listenerPosition, lineStart, lineEnd);
    t = t * lineFalloff(shape, listenerPosition, curve);
    t = clamp01(t);

    out.points[0] = point(shape, 0);
    out.written[0] = true;
    out.points[1] = point(shape, 1);
    out.written[1] = true;
    out.progression = bindShapeOpenProgression(t, open);
}

// 0x84CBC0 (type 2): the quad p0 p1 p3 p2 is the middle of the door (0.5), the transition zones fall
// towards side 0 on the p0p1 face and 1 on the p2p3 face, the corner sectors fall radially, and beyond
// all of them the progression steps (1 on one side of the middle line, 0 on the other).
// One routine of the exe, kept whole: the quad, zone A, zone B, the four sectors, then the step.
void progressionDoorQuad(const SoundField::Bind& shape, f32 open, const V3& listenerPosition,
                         Gear::Vec3 listenerForward, BindFrame& out) {
    const V3 listener = flat(vec(listenerPosition));
    const V3 p0 = flat(point(shape, 0)), p1 = flat(point(shape, 1)), p2 = flat(point(shape, 2)),
             p3 = flat(point(shape, 3));
    f32 t;

    if (inQuad(listener, p0, p1, p3, p2)) {
        t = 0.5f;
    } else {
        V3 edge01 = {p1.x - p0.x, p1.y - p0.y, p1.z - p0.z};
        f32 length01 = std::sqrt(lengthSq(edge01));
        if (length01 == 0.0f) length01 = kZeroGuard;

        const f32 inverseLength01 = length01 != 0.0f ? 1.0f / length01 : 0.0f;
        const V3 unit01{edge01.x * inverseLength01, edge01.y * inverseLength01, edge01.z * inverseLength01};
        const V3 normal01 = upCross(unit01);
        const f32 depth0 = at(shape.depths, 0), depth1 = at(shape.depths, 1), depth2 = at(shape.depths, 2),
                  depth3 = at(shape.depths, 3);
        const V3 outer0 = offset(p0, normal01, depth0), outer1 = offset(p1, normal01, depth1);

        if (inQuad(listener, p0, outer0, outer1, p1)) {
            // zone A, beside the p0p1 face: towards side 0
            const V3 relative{listener.x - p0.x, listener.y - p0.y, listener.z - p0.z};

            // the fraction along the face: (p − p0) · (the unit edge) over the edge length
            f32 along = (relative.x * unit01.x + relative.y * unit01.y + relative.z * unit01.z) / length01;
            along = std::clamp(along, 0.0f, 1.0f);

            const V3 foot = lerp(p0, p1, along);
            out.points[1] = vec(foot);
            out.written[1] = true;

            f32 depth = (1.0f - along) * depth0 + depth1 * along;
            if (depth == 0.0f) depth = kZeroGuard;

            f32 across = (relative.x * normal01.x + relative.y * normal01.y + relative.z * 0.0f) / depth;
            across = std::clamp(across, 0.0f, 1.0f);
            t = (1.0f - across) * 0.5f;
        } else {
            V3 edge32{p2.x - p3.x, p2.y - p3.y, p2.z - p3.z};
            f32 length32 = std::sqrt(lengthSq(edge32));
            if (length32 == 0.0f) length32 = kZeroGuard;

            const f32 inverseLength32 = length32 != 0.0f ? 1.0f / length32 : 0.0f;
            const V3 unit32{edge32.x * inverseLength32, edge32.y * inverseLength32, edge32.z * inverseLength32};
            const V3 normal32 = upCross(unit32);
            const V3 outer2 = offset(p2, normal32, depth2), outer3 = offset(p3, normal32, depth3);

            if (inQuad(listener, outer2, p2, p3, outer3)) {
                // zone B, beside the p2p3 face: towards side 1
                const V3 relative{listener.x - p3.x, listener.y - p3.y, listener.z - p3.z};
                f32 along = (relative.x * unit32.x + relative.y * unit32.y + relative.z * unit32.z) / length32;
                along = std::clamp(along, 0.0f, 1.0f);

                const V3 foot = lerp(p3, p2, along);
                out.points[0] = vec(foot);
                out.written[0] = true;

                f32 depth = (1.0f - along) * depth3 + depth2 * along;
                if (depth == 0.0f) depth = kZeroGuard;

                f32 across = (relative.x * normal32.x + relative.y * normal32.y + relative.z * 0.0f) / depth;
                across = std::clamp(across, 0.0f, 1.0f);
                t = across * 0.5f + 0.5f;
            } else if (inSector(listener, p0, outer0, depth0, at(shape.angles, 0))) {
                t = (1.0f - distance(p0, listener) / depth0) * 0.5f;
                out.points[1] = vec(p0);
                out.written[1] = true;
            } else if (inSector(listener, p1, outer1, depth1, -at(shape.angles, 1))) {
                t = (1.0f - distance(p1, listener) / depth1) * 0.5f;
                out.points[1] = vec(p1);
                out.written[1] = true;
            } else if (inSector(listener, p2, outer2, depth2, -at(shape.angles, 2))) {
                t = distance(p2, listener) / depth2 * 0.5f + 0.5f;

                out.points[0] = vec(p2);
                out.written[0] = true;
            } else if (inSector(listener, p3, outer3, depth3, at(shape.angles, 3))) {
                t = distance(p3, listener) / depth3 * 0.5f + 0.5f;
                out.points[0] = vec(p3);
                out.written[0] = true;
            } else {
                // beyond everything: on which side of the line between the faces' middles
                const V3 middle02{(p0.x + p2.x) * 0.5f, (p0.y + p2.y) * 0.5f, (p0.z + p2.z) * 0.5f};
                const V3 middle13{(p1.x + p3.x) * 0.5f, (p1.y + p3.y) * 0.5f, (p1.z + p3.z) * 0.5f};
                const V3 middleLine{middle13.x - middle02.x, middle13.y - middle02.y, middle13.z - middle02.z};
                const V3 lineNormal = upCross(normalized(middleLine));
                const f32 side = (listener.x - middle02.x) * lineNormal.x + (listener.y - middle02.y) * lineNormal.y +
                                 (listener.z - middle02.z) * 0.0f;

                t = side <= 0.0f ? 1.0f : 0.0f;
            }
        }
    }

    if (shape.transitionFlag & kTransitionAngleBit)
        out.angle = doorAngle(v3(point(shape, 0)), v3(point(shape, 1)), v3(point(shape, 2)), v3(point(shape, 3)), t,
                              listenerPosition, listenerForward);
    out.progression = bindShapeOpenProgression(t, open);
}

// 0x8546C0 (type 6): the quad p0 p1 p3 p2's two halves around the mid-line p4p5, then the zones beyond
// each face, each interpolating the corner progressions (shape +0x50..+0x5C).
// One routine of the exe, kept whole. In it `u` runs along a face and `v` from the face towards the
// quad's other side (the coordinates quadCoordinates returns).
void progressionMidQuad(const SoundField::Bind& shape, f32 open, const V3& listenerPosition, Gear::Vec3 listenerForward,
                        BindFrame& out) {
    const V3 q0 = v3(point(shape, 0)), q1 = v3(point(shape, 1)), q2 = v3(point(shape, 2)), q3 = v3(point(shape, 3)),
             q4 = v3(point(shape, 4)), q5 = v3(point(shape, 5));
    const f32 corner0 = shape.corner[0], corner1 = shape.corner[1], corner2 = shape.corner[2],
              corner3 = shape.corner[3];
    const f32 depth0 = at(shape.depths, 0), depth1 = at(shape.depths, 1), depth2 = at(shape.depths, 2),
              depth3 = at(shape.depths, 3);
    f32 t;
    f32 u = 0, v = 0;

    if (inQuad(listenerPosition, q0, q1, q5, q4)) {
        quadCoordinates(q1, q0, q4, q5, listenerPosition, u, v);
        const f32 faceProgression = (1.0f - u) * corner0 + u * corner1;
        t = (1.0f - v) * faceProgression + v * 0.5f;
    } else if (inQuad(listenerPosition, q4, q5, q3, q2)) {
        quadCoordinates(q5, q4, q2, q3, listenerPosition, u, v);
        const f32 faceProgression = (1.0f - u) * corner3 + u * corner2;
        t = (1.0f - v) * 0.5f + faceProgression * v;
    } else {
        // the zone beyond the p2p3 face
        const V3 edge23{q3.x - q2.x, q3.y - q2.y, q3.z - q2.z};
        const V3 normal23 = normalized(cross(edge23, V3{0, 0, 1}));
        const V3 outer2 = {q2.x + normal23.x * depth2, q2.y + normal23.y * depth2, q2.z + normal23.z * depth2};
        const V3 outer3 = {q3.x + normal23.x * depth3, q3.y + normal23.y * depth3, q3.z + normal23.z * depth3};

        if (inQuad(listenerPosition, q2, q3, outer3, outer2)) {
            quadCoordinates(q3, q2, outer2, outer3, listenerPosition, u, v);
            const f32 faceProgression = (1.0f - u) * corner3 + u * corner2;
            t = (1.0f - v) * faceProgression + v * 1.0f;

            const V3 foot = lerp(q3, q2, u);
            out.points[0] = vec(foot);
            out.written[0] = true;
        } else {
            // the zone beyond the p0p1 face
            const V3 edge10{q0.x - q1.x, q0.y - q1.y, q0.z - q1.z};
            const V3 normal01 = normalized(cross(edge10, V3{0, 0, 1}));
            const V3 outer0 = {q0.x + normal01.x * depth0, q0.y + normal01.y * depth0, q0.z + normal01.z * depth0};
            const V3 outer1 = {q1.x + normal01.x * depth1, q1.y + normal01.y * depth1, q1.z + normal01.z * depth1};

            if (inQuad(listenerPosition, q0, outer0, outer1, q1)) {
                quadCoordinates(outer1, outer0, q0, q1, listenerPosition, u, v);
                const f32 faceProgression = (1.0f - u) * corner1 + u * corner0;
                t = (1.0f - v) * 0.0f + faceProgression * v;

                const V3 foot = lerp(q1, q0, u);
                out.points[1] = vec(foot);
                out.written[1] = true;
            } else {
                // the exe sets the probe's z to the first corner's
                const V3 probe{listenerPosition.x, listenerPosition.y, q0.z};

                if (inSector(probe, q0, outer0, depth0, at(shape.angles, 0))) {
                    const f32 radialShare = distance(q0, probe) / depth0;
                    t = (1.0f - radialShare) * corner0 + radialShare * 0.0f;
                    out.points[1] = vec(q0);
                    out.written[1] = true;
                } else if (inSector(probe, q1, outer1, depth1, -at(shape.angles, 1))) {
                    const f32 radialShare = distance(q1, probe) / depth1;
                    t = (1.0f - radialShare) * corner1 + radialShare * 0.0f;
                    out.points[1] = vec(q1);
                    out.written[1] = true;
                } else if (inSector(probe, q2, outer2, depth2, -at(shape.angles, 2))) {
                    const f32 radialShare = distance(q2, probe) / depth2;
                    t = (1.0f - radialShare) * corner2 + radialShare * 1.0f;
                    out.points[0] = vec(q2);
                    out.written[0] = true;
                } else if (inSector(probe, q3, outer3, depth3, at(shape.angles, 3))) {
                    const f32 radialShare = distance(q3, probe) / depth3;
                    t = (1.0f - radialShare) * corner3 + radialShare * 1.0f;
                    out.points[0] = vec(q3);
                    out.written[0] = true;
                } else {
                    const V3 middle02{(q0.x + q2.x) * 0.5f, (q0.y + q2.y) * 0.5f, (q0.z + q2.z) * 0.5f};
                    const V3 middle13{(q1.x + q3.x) * 0.5f, (q1.y + q3.y) * 0.5f, (q1.z + q3.z) * 0.5f};
                    const V3 middleLine{middle13.x - middle02.x, middle13.y - middle02.y, middle13.z - middle02.z};
                    const V3 lineNormal = upCross(middleLine);  // only its sign is used
                    const f32 side = (probe.x - middle02.x) * lineNormal.x + (probe.y - middle02.y) * lineNormal.y +
                                     (probe.z - middle02.z) * 0.0f;

                    t = side <= 0.0f ? 1.0f : 0.0f;
                }
            }
        }
    }

    out.progression = bindShapeOpenProgression(t, open);
    if (shape.transitionFlag & kTransitionAngleBit)
        out.angle = doorAngle(q0, q1, q2, q3, t, listenerPosition, listenerForward);
}

// 0x8562F0 (type 7): 0.5 inside the quad p0 p1 p2 p3 (both halves interpolate the corner progressions
// towards it), the half-ellipses beyond the faces fall from 0.5 to 0 (p0p1) and rise to 1 (p2p3).
// In it `u` runs along a half of the quad and `v` across it (the coordinates quadCoordinates returns).
void progressionEllipses(const SoundField::Bind& shape, f32 open, const V3& listenerPosition,
                         Gear::Vec3 listenerForward, BindFrame& out) {
    // the copy is kept: without it the compiler inlines the routine differently (checked with the object compare)
    const V3 position = listenerPosition;
    const V3 q0 = v3(point(shape, 0)), q1 = v3(point(shape, 1)), q2 = v3(point(shape, 2)), q3 = v3(point(shape, 3));
    f32 t = 0.0f;

    if (!inQuad(position, q0, q1, q2, q3)) {
        // ([I] a face the position isn't over writes no point: the exe stores whatever its stack held)
        V3 hit;
        const f32 depthsFace01[3] = {at(shape.depths, 0), at(shape.depths, 1), at(shape.depths, 2)};
        const f32 depthsFace23[3] = {at(shape.depths, 3), at(shape.depths, 4), at(shape.depths, 5)};
        const f32 inside01 = halfEllipse(flat(vec(position)), q0, q1, depthsFace01, &hit);

        if (inside01 <= 0.0f) {
            const f32 inside23 = halfEllipse(flat(vec(position)), q2, q3, depthsFace23, &hit);
            t = 1.0f - inside23 * 0.5f;
            if (inside23 > 0.0f) {
                out.points[0] = vec(hit);
                out.written[0] = true;
            }
        } else {
            t = inside01 * 0.5f;
            out.points[1] = vec(hit);
            out.written[1] = true;
        }
    } else {
        const V3 middle01{(q0.x + q1.x) * 0.5f, (q0.y + q1.y) * 0.5f, (q0.z + q1.z) * 0.5f};
        const V3 middle23{(q2.x + q3.x) * 0.5f, (q2.y + q3.y) * 0.5f, (q2.z + q3.z) * 0.5f};
        f32 u = 0, v = 0;

        t = 0.5f;
        if (!inQuad(position, q0, middle01, middle23, q3)) {
            quadCoordinates(q1, middle01, middle23, q2, position, u, v);
            t = (1.0f - v) * ((1.0f - u) * shape.corner[1] + u * 0.5f) + ((1.0f - u) * shape.corner[2] + u * 0.5f) * v;
        } else {
            quadCoordinates(middle01, q0, q3, middle23, position, u, v);
            t = (1.0f - v) * ((1.0f - u) * 0.5f + u * shape.corner[0]) + ((1.0f - u) * 0.5f + u * shape.corner[3]) * v;
        }
    }

    if (shape.transitionFlag & kTransitionAngleBit) out.angle = doorAngle(q1, q0, q2, q3, t, position, listenerForward);
    out.progression = bindShapeOpenProgression(t, open);
}

// 0x856AB0: a face's anchors: its middle pulled back along the face by the along-start depth, pushed
// across by the middle depth, pushed on by the along-end depth
void faceAnchors(const SoundField::Bind& shape, size_t startPoint, size_t endPoint, size_t firstDepth,
                 Gear::Vec3* anchors) {
    const V3 start = v3(point(shape, startPoint)), end = v3(point(shape, endPoint));
    const V3 direction = normalized(V3{end.x - start.x, end.y - start.y, end.z - start.z});
    const V3 middle{(end.x + start.x) * 0.5f, (end.y + start.y) * 0.5f, (end.z + start.z) * 0.5f};
    const f32 alongStart = at(shape.depths, firstDepth), across = at(shape.depths, firstDepth + 1),
              alongEnd = at(shape.depths, firstDepth + 2);

    anchors[0] = {middle.x - direction.x * alongStart, middle.y - direction.y * alongStart,
                  middle.z - direction.z * alongStart};
    anchors[2] = {middle.x + direction.x * alongEnd, middle.y + direction.y * alongEnd,
                  middle.z + direction.z * alongEnd};

    const V3 normal = upCross(direction);
    anchors[1] = {middle.x + normal.x * across, middle.y + normal.y * across, middle.z + normal.z * across};
}

}  // namespace

void bindShapeProgression(const SoundField::Bind& shape, f32 openLevel, Gear::Vec3 local, Gear::Vec3 forward,
                          const BindCurveFn& curve, BindFrame& out) {
    const V3 listenerPosition = v3(local);
    switch (shape.type) {
        case kShapeSegments:
            progressionSegments(shape, openLevel, listenerPosition, out);
            break;
        case kShapeDoorQuad:
            progressionDoorQuad(shape, openLevel, listenerPosition, forward, out);
            break;
        case kShapePerimeter:
            perimeterProgression(shape, local, forward, out);
            break;
        case kShapeLine:
            progressionLine(shape, openLevel, listenerPosition, curve, out);
            break;
        case kShapeMidQuad:
            progressionMidQuad(shape, openLevel, listenerPosition, forward, out);
            break;
        case kShapeEllipses:
            progressionEllipses(shape, openLevel, listenerPosition, forward, out);
            break;
        default:
            break;
    }
}

int bindShapeSidePoints(const SoundField::Bind& shape, Gear::Vec3 (&points)[4]) {
    switch (shape.type) {
        case kShapeSegments:
            points[0] = point(shape, 0);
            points[1] = point(shape, 1);
            return 2;
        case kShapePerimeter:
            return perimeterSidePoints(shape, points);
        case kShapeLine:
            points[0] = point(shape, 2);
            points[1] = point(shape, 3);
            return 2;
        case kShapeDoorQuad:
        case kShapeMidQuad: {
            // 0x853210: beyond each face, at the end of its transition zone, along the line from the
            // far face's p3 to p1
            const V3 p0 = v3(point(shape, 0)), p1 = v3(point(shape, 1)), p2 = v3(point(shape, 2)),
                     p3 = v3(point(shape, 3));
            const V3 span{p3.x - p1.x, p3.y - p1.y, p3.z - p1.z};
            const V3 outward = upCross(normalized(upCross(span)));
            const f32 depth0 = at(shape.depths, 0), depth1 = at(shape.depths, 1), depth2 = at(shape.depths, 2),
                      depth3 = at(shape.depths, 3);
            const V3 end0 = {p0.x + outward.x * depth0, p0.y + outward.y * depth0, p0.z + outward.z * depth0};
            const V3 end1 = {p1.x + outward.x * depth1, p1.y + outward.y * depth1, p1.z + outward.z * depth1};

            points[0] = {(end0.x + end1.x) * 0.5f, (end0.y + end1.y) * 0.5f, (end0.z + end1.z) * 0.5f};
            points[1] = {((p2.x - outward.x * depth2) + (p3.x - outward.x * depth3)) * 0.5f,
                         ((p2.y - outward.y * depth2) + (p3.y - outward.y * depth3)) * 0.5f,
                         ((p2.z - outward.z * depth2) + (p3.z - outward.z * depth3)) * 0.5f};

            return 2;
        }
        case kShapeEllipses:
            points[0] = shape.apex[1];
            points[1] = shape.apex[4];
            return 2;
        default:
            return 0;
    }
}

void finishBindShape(SoundField::Bind& shape) {
    if (shape.type != kShapeMidQuad && shape.type != kShapeEllipses) return;
    if (shape.vects.size() < kMidLineShapePointCount) shape.vects.resize(kMidLineShapePointCount);
    if (shape.type == kShapeMidQuad) {
        // 0x854390: the mid-line p4 p5 across the quad
        const f32 t0 = shape.midFraction[0], t1 = shape.midFraction[1];
        const f32 rest0 = 1.0f - t0, rest1 = 1.0f - t1;
        const Gear::Vec3 p0 = shape.vects[0], p1 = shape.vects[1], p2 = shape.vects[2], p3 = shape.vects[3];

        shape.vects[4] = {p0.x * t0 + p2.x * rest0, p0.y * t0 + p2.y * rest0, p0.z * t0 + p2.z * rest0};
        shape.vects[5] = {p1.x * t1 + p3.x * rest1, p1.y * t1 + p3.y * rest1, p1.z * t1 + p3.z * rest1};

        // 0x854200
        f32 total = at(shape.depths, 0) + at(shape.depths, 2) + distance(v3(p0), v3(p2));
        shape.corner[0] = at(shape.depths, 0) / total;
        shape.corner[2] = (total - at(shape.depths, 2)) / total;
        total = at(shape.depths, 1) + at(shape.depths, 3) + distance(v3(p3), v3(p1));
        shape.corner[1] = at(shape.depths, 1) / total;
        shape.corner[3] = (total - at(shape.depths, 3)) / total;

        return;
    }

    // type 7. 0x8577B0: p5 = p0 · (1 − t0) + p3 · t0, p4 = p1 · (1 − t1) + p2 · t1
    {
        const f32 t0 = shape.midFraction[0], t1 = shape.midFraction[1];
        const f32 rest0 = 1.0f - t0, rest1 = 1.0f - t1;
        const Gear::Vec3 p0 = shape.vects[0], p1 = shape.vects[1], p2 = shape.vects[2], p3 = shape.vects[3];

        shape.vects[5] = {p0.x * rest0 + p3.x * t0, p0.y * rest0 + p3.y * t0, p0.z * rest0 + p3.z * t0};
        shape.vects[4] = {p1.x * rest1 + p2.x * t1, p1.y * rest1 + p2.y * t1, p1.z * rest1 + p2.z * t1};
    }

    // 0x856120: the face corners
    const f32 face01Length = distance(v3(shape.vects[1]), v3(shape.vects[0]));
    shape.corner[0] = (1.0f - (face01Length * 0.5f) / at(shape.depths, 0)) * 0.5f;
    shape.corner[1] = (1.0f - (face01Length * 0.5f) / at(shape.depths, 2)) * 0.5f;

    const f32 face23Length = distance(v3(shape.vects[3]), v3(shape.vects[2]));
    shape.corner[2] = 1.0f - (1.0f - (face23Length * 0.5f) / at(shape.depths, 3)) * 0.5f;
    shape.corner[3] = 1.0f - (1.0f - (face23Length * 0.5f) / at(shape.depths, 5)) * 0.5f;

    // 0x857AE0: the anchors of both faces
    faceAnchors(shape, 0, 1, 0, &shape.apex[0]);
    faceAnchors(shape, 2, 3, 3, &shape.apex[3]);
}

}  // namespace LyN::Sound
