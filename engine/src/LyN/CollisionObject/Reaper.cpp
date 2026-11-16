// The mesh reaper (COB_b_LaFaucheuse, 0x6B87A0 and the functions it calls), transcribed from the
// exe; built with -ffp-contract=off.
#include "CollisionObject/Reaper.h"

#include <cmath>

namespace LyN::CollisionObject {

using Gear::Vec3;

namespace {

constexpr f32 kNone = -100000.0f;  // 0xC7C35000: no crossing

Vec3 faceNormal(const Geometry& g, u32 element, u32 triangle) {
    const Geometry::Element& e = g.elements[element];
    return triangle < e.normals.size() ? e.normals[triangle] : Vec3{};
}

// The z of a world normal, as the exe writes it: (x·0 + y·0) + z·1.
f32 upness(Vec3 n) { return (n.x * 0.0f + n.y * 0.0f) + n.z * 1.0f; }

// 0x6B4E90 with no origin and plane 0: where the 2D ray from the origin along `dir` (x, y) crosses
// the segment start + s·edge. Sets s and the distance along dir (3D); false when parallel or when
// s is outside [−1e-5, 1.00001].
bool edgeRay(Vec3 edge, Vec3 start, Vec3 dir, f32& s, f32& dist) {
    const Vec3 o{0, 0, 0};
    dist = kNone;
    const f32 det = dir.x * edge.y - dir.y * edge.x;
    if (!(1e-5f <= std::fabs(det))) return false;
    s = ((o.y - start.y) * dir.x - (o.x - start.x) * dir.y) / det;
    if (-1e-5f > s || s > 1.00001f) return false;
    const Vec3 p{edge.x * s + start.x, edge.y * s + start.y, edge.z * s + start.z};
    dist = ((p.x - o.x) * dir.x + (p.y - o.y) * dir.y) + (p.z - o.z) * dir.z;

    return true;
}

// 0x6B57E0: one triangle of the walk. In a frame on the triangle with the current point at the
// origin, the walk direction is whichever of dirA / dirB lies more in the plane, pushed into it
// along the other; returns the edge it leaves through (info 0 AB, 1 AC, 2 BC) with pA / pB set to
// that edge's ends and t the position along it. The edge the walk came in through isn't tested.
bool step(Vec3 cur, Vec3 dirA, Vec3 dirB, u16 ia, u16 ib, u16 ic, Vec3& pA, Vec3& pB, Vec3& pC, u16 enter0, u16 enter1,
          f32& t, u32& info, u8 iter) {
    info = 0;
    const Vec3 a = pA, b = pB, c = pC;
    const Vec3 ab = b - a, ac = c - a;
    Vec3 n = LyN::Math::cross(ab, ac);
    const Vec3 e = LyN::Math::normalized(ab);

    n = LyN::Math::normalized(n);
    const f32 kB = LyN::Math::dot(n, dirB);
    const f32 kA = LyN::Math::dot(n, dirA);
    Vec3 inPlane, across;

    if (std::fabs(kA) <= std::fabs(kB)) {
        inPlane = dirA;
        across = dirB;
    } else {
        inPlane = dirB;
        across = dirA;
    }

    const Vec3 f = LyN::Math::cross(n, e);
    LyN::Math::TrMatrix frame;  // rows e, f, n at the current point (0x490CB0, 0x4B5EF0)
    const Vec3 rows[3] = {e, f, n};

    for (int i = 0; i < 3; i++) {
        frame.r[4 * i] = rows[i].x;
        frame.r[4 * i + 1] = rows[i].y;
        frame.r[4 * i + 2] = rows[i].z;
        frame.r[4 * i + 3] = 0;
    }

    for (int i = 0; i < 16; i++) frame.m[i] = frame.r[i];
    frame.t = cur;
    frame.flags = 0;
    const LyN::Math::TrMatrix toFrame = LyN::Math::invert(frame);
    const Vec3 la = LyN::Math::mulPoint(toFrame, a);
    const Vec3 lb = LyN::Math::mulPoint(toFrame, b);
    const Vec3 lc = LyN::Math::mulPoint(toFrame, c);
    const Vec3 d0 = LyN::Math::mulVector(toFrame, inPlane);
    const Vec3 d1 = LyN::Math::mulVector(toFrame, across);
    const f32 k = LyN::Math::dot(n, across);
    Vec3 dir;

    if (0.001 <= f64(std::fabs(k))) {  // compared in double
        const Vec3 diff = la - d0;
        const f32 s = diff.z / d1.z;
        const Vec3 pushed{d1.x * s + d0.x, d1.y * s + d0.y, d1.z * s + d0.z};

        dir = LyN::Math::normalized(pushed);
    } else {
        dir = LyN::Math::normalized(d1);
    }

    const Vec3 lab = lb - la, lac = lc - la, lbc = lc - lb;
    f32 tAB = kNone, tAC = kNone, tBC = kNone;
    f32 sAB = 0, sAC = 0, sBC = 0;

    if (!((enter0 == ia && enter1 == ib) || (enter0 == ib && enter1 == ia))) edgeRay(lab, la, dir, sAB, tAB);
    if (!((enter0 == ia && enter1 == ic) || (enter0 == ic && enter1 == ia))) edgeRay(lac, la, dir, sAC, tAC);
    if (!((enter0 == ic && enter1 == ib) || (enter0 == ib && enter1 == ic))) edgeRay(lbc, lb, dir, sBC, tBC);
    auto fail = [&] {
        info = 0xFFFFFFFF;
        t = 0;
        return false;
    };

    if (tAB == kNone && tAC == kNone && tBC == kNone) return fail();
    bool flip = false;
    if (tAB < 0 && tAC < 0 && tBC < 0) {
        if (tAB != kNone) tAB = tAB * -1.0f;
        if (tAC != kNone) tAC = tAC * -1.0f;
        if (tBC != kNone) tBC = tBC * -1.0f;
        flip = true;
    }

    const bool inverse = flip && iter == 0;
    if (0 <= tAB) {
        bool next = false;
        if (0 < tAC && !(inverse ? tAB < tAC : tAC < tAB)) next = true;
        if (!next && (tBC <= 0 || (inverse ? tAB < tBC : tBC < tAB))) {
            t = sAB;
            return true;
        }
    }

    if (0 <= tAC) {
        bool next = false;
        if (0 < tAB && !(inverse ? tAC < tAB : tAB < tAC)) next = true;
        if (!next && (tBC <= 0 || (inverse ? tAC < tBC : tBC < tAC))) {
            info |= 1;
            pB = pC;
            t = sAC;
            return true;
        }
    }

    if (tBC < 0) return fail();
    if (0 < tAB && !(inverse ? tBC < tAB : tAB < tBC)) return fail();
    if (0 < tAC && !(inverse ? tBC < tAC : tAC < tBC)) return fail();
    info |= 2;
    pA = pB;
    pB = pC;
    t = sBC;

    return true;
}

// 0x6B7530: across edge `edge` (0 points 0-1, 1 points 0-2, 2 points 1-2) of (element, triangle)
// to the neighbour that has both points. Moves there (returns 1, `next` set) unless a stop rule
// fires; then `next` stays null and prev names the neighbour.
u32 crossEdge(u32& element, u32& triangle, u32 edge, const LyN::Math::TrMatrix& matrix, const Geometry& g,
              u32& prevElement, u32& prevTriangle, const std::array<u16, 3>*& next, const ReaperParams& p) {
    if (element == 0xFFFFFFFF || triangle == 0xFFFFFFFF) return 0;
    next = nullptr;
    const auto& tri = g.elements[element].triangles[triangle];
    const Vec3 nCur = faceNormal(g, element, triangle);
    u32 a, b;

    if (edge == 0) {
        a = tri[0];
        b = tri[1];
    } else if (edge == 1) {
        a = tri[0];
        b = tri[2];
    } else if (edge == 2) {
        a = tri[1];
        b = tri[2];
    } else {
        return 0;
    }

    const Geometry::Adjacent& adj = g.adjacency()[element][triangle];
    bool stop = false;
    for (int k = 0; k < 3; k++) {
        const u16 nElem = adj.elem[k];
        const u32 nTri = adj.tri[k];
        if (nElem == 0xFFFF || nTri == 0xFFFFFFFF) continue;
        const auto& other = g.elements[nElem].triangles[nTri];
        const bool hasA = other[0] == a || other[1] == a || other[2] == a;
        const bool hasB = other[0] == b || other[1] == b || other[2] == b;

        if (!(hasA && hasB)) continue;
        if (p.elementValue && nElem != element) {
            element = 0xFFFFFFFF;
            triangle = 0xFFFFFFFF;
            prevElement = nElem;
            prevTriangle = nTri;
            if (!p.elementFlag) return 0;
            stop = true;
        }

        const Vec3 nNext = faceNormal(g, nElem, nTri);
        const f32 crease = (nCur.x * nNext.x + nCur.y * nNext.y) + nCur.z * nNext.z;
        if (crease < p.creaseCos) {
            prevElement = nElem;
            prevTriangle = nTri;
            if (!p.creaseFlag) return 0;
            stop = true;
        }

        const f32 z = upness(LyN::Math::mulVector(matrix, nNext));
        const bool floor = p.floorCos < z || z < p.ceilingCos;
        if (p.floorValue && floor) {
            prevElement = nElem;
            prevTriangle = nTri;
            if (!p.floorFlag) return 0;
            stop = true;
        }

        if (p.wallValue && !floor) {
            prevElement = nElem;
            prevTriangle = nTri;
            if (!p.wallFlag) return 0;
            stop = true;
        }

        if (!stop) {
            element = nElem;
            triangle = nTri;
            next = &other;
        }

        return 1;
    }

    element = 0xFFFFFFFF;
    triangle = 0xFFFFFFFF;
    prevElement = 0xFFFFFFFF;
    prevTriangle = 0xFFFFFFFF;

    return 0;
}

}  // namespace

u32 reaperStartOnDynCol(const LyN::Math::TrMatrix& matrix, Vec3 start, Vec3 dirA, Vec3 dirB, const Geometry& g,
                        u32 element, u32 triangle, const ReaperParams& p, ReaperResult& out) {
    Vec3 cur = start;
    const std::array<u16, 3>* curTri = &g.elements[element].triangles[triangle];
    const std::array<u16, 3>* lastTri = nullptr;
    bool done = false;
    u32 ret = 1;

    if (p.floorValue || p.wallValue) {
        const Vec3 n = LyN::Math::mulVector(matrix, faceNormal(g, element, triangle));
        const f32 z = upness(n);
        const bool floor = p.floorCos < z || z < p.ceilingCos;

        if ((floor && p.floorValue) || (!floor && p.wallValue)) {
            out.point = cur;
            out.element = element;
            out.triangle = triangle;
            out.normal = out.nextNormal = n;
            if (!(floor ? p.floorFlag : p.wallFlag)) return 0;
            done = true;
        }
    }

    if (done) return 1;

    const Vec3 origin = cur;
    u8 iter = 0;
    u16 enter0 = 0xFFFF, enter1 = 0xFFFF;
    u32 prevElement = 0xFFFFFFFF, prevTriangle = 0xFFFFFFFF;
    auto tooFar = [&] {
        return 0 < p.maxDistance && p.maxDistance * p.maxDistance < LyN::Math::lengthSq(cur - origin);
    };
    auto tooHigh = [&] { return 0 < p.maxHeight && p.maxHeight < std::fabs(cur.z - origin.z); };

    for (;;) {
        if (tooFar()) {
            ret = p.maxDistanceFlag;
            curTri = nullptr;
            if (!p.maxDistanceFlag) break;
            done = true;
        }

        if (tooHigh()) {
            ret = p.maxHeightFlag;
            curTri = nullptr;
            break;
        }

        if (done) break;
        const auto& tri = *curTri;
        Vec3 a = LyN::Math::mulPoint(matrix, g.points[tri[0]]);
        Vec3 b = LyN::Math::mulPoint(matrix, g.points[tri[1]]);
        Vec3 c = LyN::Math::mulPoint(matrix, g.points[tri[2]]);
        Vec3 pA = a, pB = b, pC = c;
        f32 t = 0;
        u32 info = 0;

        if (!step(cur, dirA, dirB, tri[0], tri[1], tri[2], pA, pB, pC, enter0, enter1, t, info, iter)) {
            curTri = nullptr;
        } else {
            if (!(info & 0x80000000u)) {
                const u32 edge = info & 0xFF;
                if (edge == 0) {
                    enter0 = tri[0];
                    enter1 = tri[1];
                } else if (edge == 1) {
                    enter0 = tri[0];
                    enter1 = tri[2];
                } else if (edge == 2) {
                    enter0 = tri[1];
                    enter1 = tri[2];
                }
            } else {
                enter0 = enter1 = 0xFFFF;
            }

            const Vec3 along = pB - pA;
            cur = Vec3{along.x * t, along.y * t, along.z * t};
            cur = {cur.x + pA.x, cur.y + pA.y, cur.z + pA.z};
            lastTri = curTri;
            if (tooFar()) {
                ret = p.maxDistanceFlag;
                curTri = nullptr;
                if (!p.maxDistanceFlag) break;
                done = true;
            }

            if (tooHigh()) {
                ret = p.maxHeightFlag;
                curTri = nullptr;
                if (!p.maxHeightFlag) break;
                done = true;
            }

            ret = crossEdge(element, triangle, info & 0xFF, matrix, g, prevElement, prevTriangle, curTri, p);
            if (ret != 0 && done) curTri = nullptr;
        }

        iter++;
        if (iter == p.maxIterations - 1) curTri = nullptr;
        if (!curTri || p.maxIterations <= iter) break;
    }

    // The end (LAB_006B948E)
    if (!curTri && lastTri) {
        const auto& tri = *lastTri;
        const Vec3 a = g.points[tri[0]], b = g.points[tri[1]], c = g.points[tri[2]];
        out.normal = LyN::Math::mulVector(matrix, LyN::Math::normalized(LyN::Math::cross(b - a, c - a)));
        if (prevElement == 0xFFFFFFFF || prevTriangle == 0xFFFFFFFF) {
            out.nextNormal = {};
            out.element = element;
            out.triangle = triangle;
        } else {
            out.nextNormal = LyN::Math::mulVector(matrix, faceNormal(g, prevElement, prevTriangle));
            out.element = prevElement;
            out.triangle = prevTriangle;
        }

        out.point = cur;
        return ret;
    }

    out.point = cur;
    out.normal = out.nextNormal = {};
    out.element = out.triangle = 0xFFFFFFFF;
    return 0;
}

}  // namespace LyN::CollisionObject
