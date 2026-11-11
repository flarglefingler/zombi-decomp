#include <algorithm>
#include <cmath>

#include "snd/snf/bind_geometry.h"
#include "snd/snf/bind_shape.h"

// The bind shapes' progression through the bind (vt+8) and their side points (vt+0xC), transcribed from
// the exe's classes (vtables 0xCB16B8 type 0, 0xCB16D0 type 2, 0xCB171C type 5, 0xCB1734 type 6,
// 0xCB174C type 7), in the exe's single-precision operation order (CMakeLists.txt, no fused
// multiply-adds). Every progression ends with the open level (0x84C080).
namespace snd {

namespace {

using namespace bindgeo;

f32 clamp01(f32 v) {
    // The exe's two-step clamp: `v − 0 < 0` then `1 − v < 0`
    f32 r = v;
    if (v - 0.0f < 0.0f) r = 0.0f;
    if (1.0f - v < 0.0f) r = 1.0f;
    return r;
}

// 0x4B5CB0: the vector over its length (a null vector stays)
V3 normalized(const V3& v) {
    const f32 len = std::sqrt(lengthSq(v));
    if (len == 0.0f) return v;
    const f32 inv = 1.0f / len;
    return {v.x * inv, v.y * inv, v.z * inv};
}

f32 dot(const V3& a, const V3& b) { return a.x * b.x + a.y * b.y + a.z * b.z; }

// 0x498B10: a × b
V3 cross(const V3& a, const V3& b) {
    return {a.y * b.z - b.y * a.z, a.z * b.x - b.z * a.x, a.x * b.y - b.x * a.y};
}

V3 lerp(const V3& a, const V3& b, f32 t) {
    // `a · (1 − t) + b · t`
    const f32 g = 1.0f - t;
    return {a.x * g + b.x * t, a.y * g + b.y * t, a.z * g + b.z * t};
}

// 0x84E2C0: the angle (degrees) between the listener's facing and the direction to the door, which
// the shapes whose transition flag has bit 0 write beside the progression. `t` is the final
// progression: the line it takes is the p0p1 face before the middle, p2p3 after it, and at exactly 0.5
// the line between the faces at the listener's place along the middle.
f32 doorAngle(const V3& a, const V3& b, const V3& c, const V3& d, f32 t, const V3& pos, core::Vec3 forward) {
    const V3 p{pos.x, pos.y, 0.0f};
    const V3 A{a.x, a.y, 0.0f}, B{b.x, b.y, 0.0f}, C{c.x, c.y, 0.0f}, D{d.x, d.y, 0.0f};
    const V3 face{forward.x, forward.y, 0.0f};
    V3 l0, l1;
    if (0.5f <= t) {
        if (t <= 0.5f) {
            const V3 m0{(A.x + B.x) * 0.5f, (A.y + B.y) * 0.5f, (A.z + B.z) * 0.5f};
            const V3 m1{(C.x + D.x) * 0.5f, (C.y + D.y) * 0.5f, (C.z + D.z) * 0.5f};
            const f32 s = clamp01(alongFraction(p, m0, m1));
            l0 = lerp(A, C, s);
            l1 = lerp(B, D, s);
        } else {
            l0 = C;
            l1 = D;
        }
    } else {
        l0 = A;
        l1 = B;
    }
    const f32 f = alongFraction(p, l0, l1);
    V3 toward;
    if (0.0f <= f) {
        if (f <= 1.0f) {
            // 0x498B10: (l1 − l0) × z, normalized (0x498C00)
            const V3 dir{l1.x - l0.x, l1.y - l0.y, l1.z - l0.z};
            toward = normalized(cross(dir, V3{0, 0, 1}));
        } else {
            toward = {l1.x - p.x, l1.y - p.y, l1.z - p.z};
            if (0.5f < t) toward = {p.x - l1.x, p.y - l1.y, p.z - l1.z};
        }
    } else {
        toward = {l0.x - p.x, l0.y - p.y, l0.z - p.z};
        if (0.5f < t) toward = {p.x - l0.x, p.y - l0.y, p.z - l0.z};
    }
    // 0xB6BCD0: the signed angle between two vectors about z, in radians
    const f32 product = lengthSq(face) * lengthSq(toward);
    f32 cosine = 0.0f;
    if (-product < 0.0f) cosine = dot(face, toward) / std::sqrt(product);
    cosine = std::clamp(cosine, -1.0f, 1.0f);
    f32 angle = std::acos(cosine);
    const V3 turn = cross(face, toward);
    if (dot(turn, V3{0, 0, 1}) < 0.0f) angle = -angle;
    return angle * 57.295776f;
}

// 0x84C970
void progressionSegments(const SoundField::Bind& s, f32 open, const V3& pos, BindFrame& out) {
    V3 a, b;
    zeroSegment(s, pos, a, b);
    const f32 t = alongFraction(pos, a, b);
    out.progression = bindShapeOpenProgression(clamp01(t), open);
}

// 0x852D00: the falloff with the distance from the line
f32 lineFalloff(const SoundField::Bind& s, const V3& pos, const BindCurveFn& curve) {
    f32 v = 1.0f;
    const f32 d0 = at(s.depths, 0), d1 = at(s.depths, 1);
    if (d1 <= d0 && d0 != d1) {
        const V3 a = v3(point(s, 0)), b = v3(point(s, 1));
        const V3 dir = normalized(V3{b.x - a.x, b.y - a.y, b.z - a.z});
        const V3 rel{pos.x - a.x, pos.y - a.y, pos.z - a.z};
        const f32 dist = std::sqrt(lengthSq(cross(dir, rel)));
        if (d1 < dist) {
            if (dist < d0) v = (d0 - dist) / (d0 - d1);
            else v = 0.0f;
        } else {
            v = 1.0f;
        }
    }
    if (s.curves.size() > 7 && s.curves[7]) v = curve(s.curves[7], v);
    return clamp01(v);
}

// 0x852B40
void progressionLine(const SoundField::Bind& s, f32 open, const V3& pos, const BindCurveFn& curve, BindFrame& out) {
    const V3 a = v3(point(s, 0)), b = v3(point(s, 1));
    f32 t = alongFraction(pos, a, b);
    t = t * lineFalloff(s, pos, curve);
    t = clamp01(t);
    out.points[0] = point(s, 0);
    out.written[0] = true;
    out.points[1] = point(s, 1);
    out.written[1] = true;
    out.progression = bindShapeOpenProgression(t, open);
}

// 0x84CBC0 (type 2): the quad p0 p1 p3 p2 is the middle of the door (0.5), the transition zones fall
// towards side 0 on the p0p1 face and 1 on the p2p3 face, the corner sectors fall radially, and beyond
// all of them the progression steps (1 on one side of the middle line, 0 on the other).
void progressionDoorQuad(const SoundField::Bind& s, f32 open, const V3& posIn, core::Vec3 forward, BindFrame& out) {
    const V3 p = flat(vec(posIn));
    const V3 p0 = flat(point(s, 0)), p1 = flat(point(s, 1)), p2 = flat(point(s, 2)), p3 = flat(point(s, 3));
    f32 t;
    if (inQuad(p, p0, p1, p3, p2)) {
        t = 0.5f;
    } else {
        V3 e = {p1.x - p0.x, p1.y - p0.y, p1.z - p0.z};
        f32 len = std::sqrt(lengthSq(e));
        if (len == 0.0f) len = 1e-05f;
        const f32 inv = len != 0.0f ? 1.0f / len : 0.0f;
        const V3 eu{e.x * inv, e.y * inv, e.z * inv};
        const V3 nA = upCross(eu);
        const f32 d0 = at(s.depths, 0), d1 = at(s.depths, 1), d2 = at(s.depths, 2), d3 = at(s.depths, 3);
        const V3 e0 = offset(p0, nA, d0), e1 = offset(p1, nA, d1);
        if (inQuad(p, p0, e0, e1, p1)) {
            // zone A, beside the p0p1 face: towards side 0
            const V3 rel{p.x - p0.x, p.y - p0.y, p.z - p0.z};
            // the fraction along the face: (p − p0) · (the unit edge) over the edge length
            f32 along = (rel.x * eu.x + rel.y * eu.y + rel.z * eu.z) / len;
            along = std::clamp(along, 0.0f, 1.0f);
            const V3 foot = lerp(p0, p1, along);
            out.points[1] = vec(foot);
            out.written[1] = true;
            f32 depth = (1.0f - along) * d0 + d1 * along;
            if (depth == 0.0f) depth = 1e-05f;
            f32 across = (rel.x * nA.x + rel.y * nA.y + rel.z * 0.0f) / depth;
            across = std::clamp(across, 0.0f, 1.0f);
            t = (1.0f - across) * 0.5f;
        } else {
            V3 e2d{p2.x - p3.x, p2.y - p3.y, p2.z - p3.z};
            f32 len2 = std::sqrt(lengthSq(e2d));
            if (len2 == 0.0f) len2 = 1e-05f;
            const f32 inv2 = len2 != 0.0f ? 1.0f / len2 : 0.0f;
            const V3 eu2{e2d.x * inv2, e2d.y * inv2, e2d.z * inv2};
            const V3 nB = upCross(eu2);
            const V3 e2 = offset(p2, nB, d2), e3 = offset(p3, nB, d3);
            if (inQuad(p, e2, p2, p3, e3)) {
                // zone B, beside the p2p3 face: towards side 1
                const V3 rel{p.x - p3.x, p.y - p3.y, p.z - p3.z};
                f32 along = (rel.x * eu2.x + rel.y * eu2.y + rel.z * eu2.z) / len2;
                along = std::clamp(along, 0.0f, 1.0f);
                const V3 foot = lerp(p3, p2, along);
                out.points[0] = vec(foot);
                out.written[0] = true;
                f32 depth = (1.0f - along) * d3 + d2 * along;
                if (depth == 0.0f) depth = 1e-05f;
                f32 across = (rel.x * nB.x + rel.y * nB.y + rel.z * 0.0f) / depth;
                across = std::clamp(across, 0.0f, 1.0f);
                t = across * 0.5f + 0.5f;
            } else if (inSector(p, p0, e0, d0, at(s.angles, 0))) {
                t = (1.0f - distance(p0, p) / d0) * 0.5f;
                out.points[1] = vec(p0);
                out.written[1] = true;
            } else if (inSector(p, p1, e1, d1, -at(s.angles, 1))) {
                t = (1.0f - distance(p1, p) / d1) * 0.5f;
                out.points[1] = vec(p1);
                out.written[1] = true;
            } else if (inSector(p, p2, e2, d2, -at(s.angles, 2))) {
                t = distance(p2, p) / d2 * 0.5f + 0.5f;
                out.points[0] = vec(p2);
                out.written[0] = true;
            } else if (inSector(p, p3, e3, d3, at(s.angles, 3))) {
                t = distance(p3, p) / d3 * 0.5f + 0.5f;
                out.points[0] = vec(p3);
                out.written[0] = true;
            } else {
                // beyond everything: on which side of the line between the faces' middles
                const V3 m02{(p0.x + p2.x) * 0.5f, (p0.y + p2.y) * 0.5f, (p0.z + p2.z) * 0.5f};
                const V3 m13{(p1.x + p3.x) * 0.5f, (p1.y + p3.y) * 0.5f, (p1.z + p3.z) * 0.5f};
                const V3 v{m13.x - m02.x, m13.y - m02.y, m13.z - m02.z};
                const V3 n = upCross(normalized(v));
                const f32 side = (p.x - m02.x) * n.x + (p.y - m02.y) * n.y + (p.z - m02.z) * 0.0f;
                t = side <= 0.0f ? 1.0f : 0.0f;
            }
        }
    }
    if (s.transitionFlag & 1) out.angle = doorAngle(v3(point(s, 0)), v3(point(s, 1)), v3(point(s, 2)), v3(point(s, 3)), t, posIn, forward);
    out.progression = bindShapeOpenProgression(t, open);
}

// 0x8546C0 (type 6): the quad p0 p1 p3 p2's two halves around the mid-line p4p5, then the zones beyond
// each face, each interpolating the corner progressions (shape +0x50..+0x5C).
void progressionMidQuad(const SoundField::Bind& s, f32 open, const V3& pos, core::Vec3 forward, BindFrame& out) {
    const V3 q0 = v3(point(s, 0)), q1 = v3(point(s, 1)), q2 = v3(point(s, 2)), q3 = v3(point(s, 3)), q4 = v3(point(s, 4)),
             q5 = v3(point(s, 5));
    const f32 c0 = s.corner[0], c1 = s.corner[1], c2 = s.corner[2], c3 = s.corner[3];
    const f32 d0 = at(s.depths, 0), d1 = at(s.depths, 1), d2 = at(s.depths, 2), d3 = at(s.depths, 3);
    f32 t;
    f32 u = 0, v = 0;
    if (inQuad(pos, q0, q1, q5, q4)) {
        quadCoordinates(q1, q0, q4, q5, pos, u, v);
        const f32 side = (1.0f - u) * c0 + u * c1;
        t = (1.0f - v) * side + v * 0.5f;
    } else if (inQuad(pos, q4, q5, q3, q2)) {
        quadCoordinates(q5, q4, q2, q3, pos, u, v);
        const f32 side = (1.0f - u) * c3 + u * c2;
        t = (1.0f - v) * 0.5f + side * v;
    } else {
        // the zone beyond the p2p3 face
        const V3 edge{q3.x - q2.x, q3.y - q2.y, q3.z - q2.z};
        const V3 nB = normalized(cross(edge, V3{0, 0, 1}));
        const V3 e2 = {q2.x + nB.x * d2, q2.y + nB.y * d2, q2.z + nB.z * d2};
        const V3 e3 = {q3.x + nB.x * d3, q3.y + nB.y * d3, q3.z + nB.z * d3};
        if (inQuad(pos, q2, q3, e3, e2)) {
            quadCoordinates(q3, q2, e2, e3, pos, u, v);
            const f32 side = (1.0f - u) * c3 + u * c2;
            t = (1.0f - v) * side + v * 1.0f;
            const V3 foot = lerp(q3, q2, u);
            out.points[0] = vec(foot);
            out.written[0] = true;
        } else {
            // the zone beyond the p0p1 face
            const V3 edge2{q0.x - q1.x, q0.y - q1.y, q0.z - q1.z};
            const V3 nA = normalized(cross(edge2, V3{0, 0, 1}));
            const V3 e0 = {q0.x + nA.x * d0, q0.y + nA.y * d0, q0.z + nA.z * d0};
            const V3 e1 = {q1.x + nA.x * d1, q1.y + nA.y * d1, q1.z + nA.z * d1};
            if (inQuad(pos, q0, e0, e1, q1)) {
                quadCoordinates(e1, e0, q0, q1, pos, u, v);
                const f32 side = (1.0f - u) * c1 + u * c0;
                t = (1.0f - v) * 0.0f + side * v;
                const V3 foot = lerp(q1, q0, u);
                out.points[1] = vec(foot);
                out.written[1] = true;
            } else {
                const V3 probe{pos.x, pos.y, q0.z};  // the exe sets the probe's z to the first corner's
                if (inSector(probe, q0, e0, d0, at(s.angles, 0))) {
                    const f32 r = distance(q0, probe) / d0;
                    t = (1.0f - r) * c0 + r * 0.0f;
                    out.points[1] = vec(q0);
                    out.written[1] = true;
                } else if (inSector(probe, q1, e1, d1, -at(s.angles, 1))) {
                    const f32 r = distance(q1, probe) / d1;
                    t = (1.0f - r) * c1 + r * 0.0f;
                    out.points[1] = vec(q1);
                    out.written[1] = true;
                } else if (inSector(probe, q2, e2, d2, -at(s.angles, 2))) {
                    const f32 r = distance(q2, probe) / d2;
                    t = (1.0f - r) * c2 + r * 1.0f;
                    out.points[0] = vec(q2);
                    out.written[0] = true;
                } else if (inSector(probe, q3, e3, d3, at(s.angles, 3))) {
                    const f32 r = distance(q3, probe) / d3;
                    t = (1.0f - r) * c3 + r * 1.0f;
                    out.points[0] = vec(q3);
                    out.written[0] = true;
                } else {
                    const V3 m02{(q0.x + q2.x) * 0.5f, (q0.y + q2.y) * 0.5f, (q0.z + q2.z) * 0.5f};
                    const V3 m13{(q1.x + q3.x) * 0.5f, (q1.y + q3.y) * 0.5f, (q1.z + q3.z) * 0.5f};
                    const V3 w{m13.x - m02.x, m13.y - m02.y, m13.z - m02.z};
                    const V3 nn = upCross(w);  // only its sign is used
                    const f32 side = (probe.x - m02.x) * nn.x + (probe.y - m02.y) * nn.y + (probe.z - m02.z) * 0.0f;
                    t = side <= 0.0f ? 1.0f : 0.0f;
                }
            }
        }
    }
    out.progression = bindShapeOpenProgression(t, open);
    if (s.transitionFlag & 1) out.angle = doorAngle(q0, q1, q2, q3, t, pos, forward);
}

// 0x8562F0 (type 7): 0.5 inside the quad p0 p1 p2 p3 (both halves interpolate the corner progressions
// towards it), the half-ellipses beyond the faces fall from 0.5 to 0 (p0p1) and rise to 1 (p2p3).
void progressionEllipses(const SoundField::Bind& s, f32 open, const V3& posIn, core::Vec3 forward, BindFrame& out) {
    const V3 pos = posIn;
    const V3 q0 = v3(point(s, 0)), q1 = v3(point(s, 1)), q2 = v3(point(s, 2)), q3 = v3(point(s, 3));
    f32 t = 0.0f;
    if (!inQuad(pos, q0, q1, q2, q3)) {
        // ([I] a face the position isn't over writes no point: the exe stores whatever its stack held)
        V3 hit;
        const f32 dep0[3] = {at(s.depths, 0), at(s.depths, 1), at(s.depths, 2)};
        const f32 dep1[3] = {at(s.depths, 3), at(s.depths, 4), at(s.depths, 5)};
        const f32 h0 = halfEllipse(flat(vec(pos)), q0, q1, dep0, &hit);
        if (h0 <= 0.0f) {
            const f32 h1 = halfEllipse(flat(vec(pos)), q2, q3, dep1, &hit);
            t = 1.0f - h1 * 0.5f;
            if (h1 > 0.0f) {
                out.points[0] = vec(hit);
                out.written[0] = true;
            }
        } else {
            t = h0 * 0.5f;
            out.points[1] = vec(hit);
            out.written[1] = true;
        }
    } else {
        const V3 m01{(q0.x + q1.x) * 0.5f, (q0.y + q1.y) * 0.5f, (q0.z + q1.z) * 0.5f};
        const V3 m23{(q2.x + q3.x) * 0.5f, (q2.y + q3.y) * 0.5f, (q2.z + q3.z) * 0.5f};
        f32 a = 0, b = 0;
        t = 0.5f;
        if (!inQuad(pos, q0, m01, m23, q3)) {
            quadCoordinates(q1, m01, m23, q2, pos, a, b);
            t = (1.0f - b) * ((1.0f - a) * s.corner[1] + a * 0.5f) + ((1.0f - a) * s.corner[2] + a * 0.5f) * b;
        } else {
            quadCoordinates(m01, q0, q3, m23, pos, a, b);
            t = (1.0f - b) * ((1.0f - a) * 0.5f + a * s.corner[0]) + ((1.0f - a) * 0.5f + a * s.corner[3]) * b;
        }
    }
    if (s.transitionFlag & 1) out.angle = doorAngle(q1, q0, q2, q3, t, pos, forward);
    out.progression = bindShapeOpenProgression(t, open);
}

// 0x856AB0: a face's anchors: its middle pulled back along the face by the along-start depth, pushed
// across by the middle depth, pushed on by the along-end depth
void faceAnchors(const SoundField::Bind& s, size_t a, size_t b, size_t d, core::Vec3* out) {
    const V3 pa = v3(point(s, a)), pb = v3(point(s, b));
    const V3 dir = normalized(V3{pb.x - pa.x, pb.y - pa.y, pb.z - pa.z});
    const V3 mid{(pb.x + pa.x) * 0.5f, (pb.y + pa.y) * 0.5f, (pb.z + pa.z) * 0.5f};
    const f32 d0 = at(s.depths, d), d1 = at(s.depths, d + 1), d2 = at(s.depths, d + 2);
    out[0] = {mid.x - dir.x * d0, mid.y - dir.y * d0, mid.z - dir.z * d0};
    out[2] = {mid.x + dir.x * d2, mid.y + dir.y * d2, mid.z + dir.z * d2};
    const V3 n = upCross(dir);
    out[1] = {mid.x + n.x * d1, mid.y + n.y * d1, mid.z + n.z * d1};
}

}  // namespace

void bindShapeProgression(const SoundField::Bind& shape, f32 openLevel, core::Vec3 local, core::Vec3 forward,
                          const BindCurveFn& curve, BindFrame& out) {
    const V3 pos = v3(local);
    switch (shape.type) {
        case 0: progressionSegments(shape, openLevel, pos, out); break;
        case 2: progressionDoorQuad(shape, openLevel, pos, forward, out); break;
        case 5: progressionLine(shape, openLevel, pos, curve, out); break;
        case 6: progressionMidQuad(shape, openLevel, pos, forward, out); break;
        case 7: progressionEllipses(shape, openLevel, pos, forward, out); break;
        default: break;
    }
}

int bindShapeSidePoints(const SoundField::Bind& s, core::Vec3 (&points)[4]) {
    switch (s.type) {
        case 0:
            points[0] = point(s, 0);
            points[1] = point(s, 1);
            return 2;
        case 5:
            points[0] = point(s, 2);
            points[1] = point(s, 3);
            return 2;
        case 2:
        case 6: {
            // 0x853210: beyond each face, at the end of its transition zone, along the line from the
            // far face's p3 to p1
            const V3 p0 = v3(point(s, 0)), p1 = v3(point(s, 1)), p2 = v3(point(s, 2)), p3 = v3(point(s, 3));
            const V3 span{p3.x - p1.x, p3.y - p1.y, p3.z - p1.z};
            const V3 k = upCross(normalized(upCross(span)));
            const f32 d0 = at(s.depths, 0), d1 = at(s.depths, 1), d2 = at(s.depths, 2), d3 = at(s.depths, 3);
            const V3 a0 = {p0.x + k.x * d0, p0.y + k.y * d0, p0.z + k.z * d0};
            const V3 a1 = {p1.x + k.x * d1, p1.y + k.y * d1, p1.z + k.z * d1};
            points[0] = {(a0.x + a1.x) * 0.5f, (a0.y + a1.y) * 0.5f, (a0.z + a1.z) * 0.5f};
            points[1] = {((p2.x - k.x * d2) + (p3.x - k.x * d3)) * 0.5f, ((p2.y - k.y * d2) + (p3.y - k.y * d3)) * 0.5f,
                         ((p2.z - k.z * d2) + (p3.z - k.z * d3)) * 0.5f};
            return 2;
        }
        case 7:
            points[0] = s.apex[1];
            points[1] = s.apex[4];
            return 2;
        default: return 0;
    }
}

void finishBindShape(SoundField::Bind& s) {
    if (s.type != 6 && s.type != 7) return;
    if (s.vects.size() < 6) s.vects.resize(6);
    if (s.type == 6) {
        // 0x854390: the mid-line p4 p5 across the quad
        const f32 t0 = s.midFraction[0], t1 = s.midFraction[1];
        const f32 g0 = 1.0f - t0, g1 = 1.0f - t1;
        const core::Vec3 p0 = s.vects[0], p1 = s.vects[1], p2 = s.vects[2], p3 = s.vects[3];
        s.vects[4] = {p0.x * t0 + p2.x * g0, p0.y * t0 + p2.y * g0, p0.z * t0 + p2.z * g0};
        s.vects[5] = {p1.x * t1 + p3.x * g1, p1.y * t1 + p3.y * g1, p1.z * t1 + p3.z * g1};
        // 0x854200
        f32 sum = at(s.depths, 0) + at(s.depths, 2) + distance(v3(p0), v3(p2));
        s.corner[0] = at(s.depths, 0) / sum;
        s.corner[2] = (sum - at(s.depths, 2)) / sum;
        sum = at(s.depths, 1) + at(s.depths, 3) + distance(v3(p3), v3(p1));
        s.corner[1] = at(s.depths, 1) / sum;
        s.corner[3] = (sum - at(s.depths, 3)) / sum;
        return;
    }
    // type 7. 0x8577B0: p5 = p0 · (1 − t0) + p3 · t0, p4 = p1 · (1 − t1) + p2 · t1
    {
        const f32 t0 = s.midFraction[0], t1 = s.midFraction[1];
        const f32 g0 = 1.0f - t0, g1 = 1.0f - t1;
        const core::Vec3 p0 = s.vects[0], p1 = s.vects[1], p2 = s.vects[2], p3 = s.vects[3];
        s.vects[5] = {p0.x * g0 + p3.x * t0, p0.y * g0 + p3.y * t0, p0.z * g0 + p3.z * t0};
        s.vects[4] = {p1.x * g1 + p2.x * t1, p1.y * g1 + p2.y * t1, p1.z * g1 + p2.z * t1};
    }
    // 0x856120: the face corners
    const f32 face0 = distance(v3(s.vects[1]), v3(s.vects[0]));
    s.corner[0] = (1.0f - (face0 * 0.5f) / at(s.depths, 0)) * 0.5f;
    s.corner[1] = (1.0f - (face0 * 0.5f) / at(s.depths, 2)) * 0.5f;
    const f32 face1 = distance(v3(s.vects[3]), v3(s.vects[2]));
    s.corner[2] = 1.0f - (1.0f - (face1 * 0.5f) / at(s.depths, 3)) * 0.5f;
    s.corner[3] = 1.0f - (1.0f - (face1 * 0.5f) / at(s.depths, 5)) * 0.5f;
    // 0x857AE0: the anchors of both faces
    faceAnchors(s, 0, 1, 0, &s.apex[0]);
    faceAnchors(s, 2, 3, 3, &s.apex[3]);
}

}  // namespace snd
