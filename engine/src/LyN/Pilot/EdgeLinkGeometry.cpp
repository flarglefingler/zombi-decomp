#include "Pilot/EdgeLinkGeometry.h"

#include <cmath>
#include <cstring>

#include "Pilot/Geometry.h"

namespace LyN::Pilot {

namespace {

constexpr f32 kEps = 9.99999997e-07f;  // 0xD25058, 0xD251B0

f32 bits(u32 v) {
    f32 f;
    std::memcpy(&f, &v, sizeof f);
    return f;
}

}  // namespace

// The triangle against the box by the separating axis test (touching counts as meeting): the box's
// three axes, the triangle's normal and the nine edge cross products, in the box's frame.
// [I] 0x409690 clips the triangle against the box slab by slab; the result is the same overlap
// test, not its operation order (a triangle that only grazes the box can differ).
bool boxMeetsTriangle(const BoxQuery& q, const Vec4& v0, const Vec4& v1, const Vec4& v2) {
    const f32 h[3] = {q.half.x, q.half.y, q.half.z};
    f32 p[3][3];
    const Vec4 vs[3] = {v0, v1, v2};

    for (int k = 0; k < 3; k++) {
        const Vec4 d = vs[k] - q.centre;
        for (int a = 0; a < 3; a++) p[k][a] = dot(d, q.axis[a]);
    }

    for (int a = 0; a < 3; a++) {
        const f32 lo = std::min({p[0][a], p[1][a], p[2][a]}), hi = std::max({p[0][a], p[1][a], p[2][a]});
        if (lo > h[a] || hi < -h[a]) return false;
    }

    f32 e[3][3];
    for (int k = 0; k < 3; k++)
        for (int a = 0; a < 3; a++) e[k][a] = p[(k + 1) % 3][a] - p[k][a];
    auto separated = [&](const f32 axis[3]) {
        const f32 r = h[0] * std::fabs(axis[0]) + h[1] * std::fabs(axis[1]) + h[2] * std::fabs(axis[2]);
        f32 d[3];
        for (int k = 0; k < 3; k++) d[k] = axis[0] * p[k][0] + axis[1] * p[k][1] + axis[2] * p[k][2];
        return std::min({d[0], d[1], d[2]}) > r || std::max({d[0], d[1], d[2]}) < -r;
    };

    const f32 n[3] = {e[0][1] * e[1][2] - e[0][2] * e[1][1], e[0][2] * e[1][0] - e[0][0] * e[1][2],
                      e[0][0] * e[1][1] - e[0][1] * e[1][0]};
    if (separated(n)) return false;
    for (int k = 0; k < 3; k++) {
        const f32 axes[3][3] = {{0, -e[k][2], e[k][1]}, {e[k][2], 0, -e[k][0]}, {-e[k][1], e[k][0], 0}};
        for (const auto& axis : axes)
            if (separated(axis)) return false;
    }

    return true;
}


// 0x44D8E0: whether point c, seen from the segment (a, b), adds to the overlap the caller is
// counting: the points the segment's ends or c's projection make are kept in `last`, up to two.
// `l` is the length the segment's inner part is weighed by. Returns the caller's final test (two
// points counted), and for a point projecting well inside the segment, true at once.
bool segmentCovers(const Vec4& a, const Vec4& b, const Vec4& c, u8* count, Vec4* last, f32 l) {
    const Vec4 ab = b - a;
    const f32 d = dot(c - a, ab);
    if (!(0.0001f < std::fabs(d - 0.0f))) {  // c projects on a
        if (nearlyEqual(*last, a, kEps)) return *count == 2;
        ++*count;
        *last = a;
        return *count == 2;
    }

    if (0.0f > d) return false;  // behind a
    const f32 dd = dot(ab, ab);
    if (!(0.0001f < std::fabs(d - dd))) {  // c projects on b
        if (nearlyEqual(*last, b, kEps)) return *count == 2;
        ++*count;
        *last = b;
        return *count == 2;
    }

    if (d > dd) return false;  // beyond b
    const f32 t = d / dd;
    f32 nearEnd = t;
    if (t > 0.5f) nearEnd = 1.0f - t;
    if (nearEnd * l > 0.02f) return true;  // well inside
    const Vec4& end = t > 0.5f ? b : a;
    if (nearlyEqual(*last, end, kEps)) return *count == 2;
    ++*count;
    *last = end;

    return *count == 2;
}

// 0x44DA90: the segment (a, b) of length len and the edge (v0, v1) of length elen overlap along
// their length: each one's ends against the other
bool segmentsOverlap(const Vec4& a, const Vec4& b, const Vec4& v0, const Vec4& v1, f32 len, f32 elen) {
    u8 count = 0;
    Vec4 last{};
    if (segmentCovers(a, b, v0, &count, &last, len)) return true;
    if (segmentCovers(a, b, v1, &count, &last, len)) return true;
    if (segmentCovers(v0, v1, a, &count, &last, elen)) return true;

    return segmentCovers(v0, v1, b, &count, &last, elen);
}

// 0x44ECE0: where the segment (a, b) leaves the triangle: its crossings with the edges, or the
// edge it runs along, into pts[*count..1]. True once two points are held.
bool clipEdges(const Vec4& a, const Vec4& b, const Vec4& dir, f32 len, const Vec4 v[3], u8* count, Vec4 pts[2]) {
    for (int e = 0; e < 3; e++) {
        const Vec4 v0 = v[e], v1 = v[(e + 1) % 3];
        const Vec4 ed = v1 - v0;
        const f32 elen = std::sqrt(dot(ed, ed));
        const Vec4 edir = ed / Vec4{elen, elen, elen, elen};
        const f32 along = std::fabs(dot(dir, edir));

        if (!(along > bits(0x3f7fd814))) {  // not along the edge: where they cross
            Vec4 hit;
            if (segmentIntersectXY(a, b, v0, v1, &hit)) {
                if (*count != 0 && nearlyEqual(hit, pts[0], kEps)) {
                    if (*count == 2) return true;
                    continue;
                }

                pts[*count] = hit;
                ++*count;
            }
        } else {
            const Vec4 unit = normalizeNewton(ed);
            const f32 t = dot(a - v0, unit);
            const Vec4 onEdge = unit * t + v0;
            const Vec4 off = onEdge - a;

            if (dot(off, off) <= 2.5e-5f) {  // a within 5 mm of the edge's line
                if (*count == 1) {
                    if (nearlyEqual(v0, pts[0], kEps)) {
                        if (segmentsOverlap(a, b, v0, v1, len, elen)) {
                            pts[*count] = v1;
                            ++*count;
                        }
                    } else if (nearlyEqual(v1, pts[0], kEps)) {
                        if (segmentsOverlap(a, b, v0, v1, len, elen)) {
                            pts[*count] = v0;
                            ++*count;
                        }
                    } else {
                        // the segment's end that isn't the held point, put on the edge
                        const Vec4& q = nearlyEqual(a, pts[0], kEps) ? b : a;
                        Vec4 c;
                        f32 s = 0;

                        closestOnSegment(q, v0, v1, &c, &s);
                        if (!nearlyEqual(c, q, kEps)) {
                            pts[*count] = c;
                            ++*count;
                        }
                    }
                } else {
                    f32 s = 0;
                    closestOnSegment(a, v0, v1, &pts[0], &s);
                    closestOnSegment(b, v0, v1, &pts[1], &s);
                    *count = 2;
                }
            }
        }

        if (*count == 2) return true;
    }

    return false;
}

// 0x44F100: failing that, a border edge (no neighbour) within 30° of the segment that it
// overlaps is the sub-segment
bool borderEdge(const NavMesh& mesh, u16 tri, const Vec4 v[3], const Vec4& a, const Vec4& b, const Vec4& dir, f32 len,
                Vec4* p0, Vec4* p1) {
    for (int e = 0; e < 3; e++) {
        u16 neighbourMesh = 0xFFFF, neighbourTri = 0xFFFF;
        mesh.neighbour(tri, u32(e), &neighbourMesh, &neighbourTri);  // vt+0x70
        if (neighbourTri != 0xFFFF) continue;
        const Vec4 v0 = v[e], v1 = v[(e + 1) % 3];
        const Vec4 ed = v1 - v0;
        const f32 elen = std::sqrt(dot(ed, ed));
        const Vec4 edir = ed / Vec4{elen, elen, elen, elen};

        if (bits(0x3f5db3d7) > std::fabs(dot(dir, edir))) continue;
        if (segmentsOverlap(a, b, v0, v1, len, elen)) {
            *p0 = v0;
            *p1 = v1;
            return true;
        }
    }

    return false;
}

// 0x402ED0 + 0x402CC0: the box's axes, the rows of a matrix whose second row is the direction and
// whose third starts as the up axis (or, along it, a diagonal), made orthonormal
void boxAxes(const Vec4& dir, Vec4 axis[3]) {
    Vec4 up{0, 0, 1, 0};
    if (!(0.0001f < std::fabs(std::fabs(dir.z) - std::fabs(up.z)))) {
        const f32 m = 0.0f > dir.z ? bits(0x3f3504f3) : bits(0xbf3504f3);
        up = {0, m, bits(0x3f3504f3), 0};
    }

    const Vec4 y = normalizeNewton(dir);
    const Vec4 x = normalizeNewton(cross(y, up));
    const Vec4 z = normalizeNewton(cross(x, y));

    axis[0] = x;
    axis[1] = y;
    axis[2] = z;
}

void segmentBox(const Vec4& start, const Vec4& dir, f32 len, f32 radius, BoxQuery* q) {
    const f32 least = bits(0x3d4ccccc);  // 0xD25088, 0.05 rounded down
    const f32 length = len > least ? len : least;
    const f32 width = radius > least ? radius : least;
    const f32 half = length * 0.5f;

    q->centre = dir * half + start;
    q->half = {width, half, width, 0};
    boxAxes(dir, q->axis);
    for (int i = 0; i < 3; i++) q->axis[i] = normalizeNewton(q->axis[i]);  // 0x405500
}

}  // namespace LyN::Pilot
