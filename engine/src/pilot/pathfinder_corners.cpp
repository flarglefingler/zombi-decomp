// The Pathfinder's extraction (vt+0x14): the corridor's portals, the edges between its
// triangles, and a string pulled through them from the start to the end (the simple stupid funnel:
// an apex and the funnel's two sides, tightened portal by portal; a side crossing over the other
// makes that side's point a corner and the new apex, and the scan restarts after it). The points
// are the start, the corners and the end; the length is the sum of their distances.
#include <cmath>

#include "pilot/nav_mesh_manager.h"
#include "pilot/pathfinder.h"

namespace pilot {

// A portal (0xB0 bytes, 0x4154A0 / 0x415530)
struct Pathfinder::Portal {
    Vec4 a;                       // +0: the first vertex of the shared edge, in the winding of the
                                  // triangle before it (the world's)
    Vec4 b;                       // +0x10: the second
    Vec4 normal;                  // +0x20: the triangle before's normal (mesh vt+0x74)
    Vec4 aLocal, bLocal;          // +0x30, +0x40: in the mesh's frame
    u32 tri = kNoTriangle;        // +0x90: the triangle beyond it
    u64 link = ~u64(0);           // +0x98
    i32 pointIndex = -1;          // +0xA4: the point made at it
};

namespace {

constexpr f32 kSame = 1.00000011e-06f;  // 0xD2505C
constexpr f32 kEps = 9.99999997e-07f;   // 0xD251B0

// 0x418540: where c is against the funnel apex → (a, b) about the normal n: 1 when it isn't
// strictly on a's inner side (it crosses over a), else 2 when it isn't strictly on b's (it crosses
// over b, or widens), else 0 (inside: the funnel tightens)
int side(const Vec4& n, const Vec4& apex, const Vec4& a, const Vec4& b, const Vec4& c) {
    const Vec4 ac = c - apex;
    const f32 d1 = dot(cross(a - apex, ac), n);
    if (std::fmax(d1, 0.0f - d1) <= kEps || d1 < 0.0f) return 1;
    const f32 d2 = dot(cross(b - apex, ac), n);
    if (std::fmax(d2, 0.0f - d2) <= kEps || 0.0f < d2) return 2;
    return 0;
}

}  // namespace

void Pathfinder::portals(const PathResult& result, u32 first, u32 last, const Vec4& start, const Vec4& end,
                         const std::vector<PathPoint>& points, std::vector<Portal>* out) const {
    // 0x418640: the start, the edges between the corridor's triangles (NavMeshManager vt+0xCC),
    // the end. [I] Link entries (0x418640's first two branches) aren't reproduced: no link is
    // searched (astar_with_fanning.cpp)
    out->clear();
    auto make = [&](u32 tri, u32 beyond, const Vec4& a, const Vec4& b) {
        Portal p;
        p.a = p.aLocal = a;
        p.b = p.bLocal = b;
        const NavMesh* m = meshes_.meshOf(tri);
        p.normal = m ? m->normal(u16(tri)) : Vec4{0, 0, 1, 0};
        p.tri = beyond;
        return p;
    };
    const std::vector<CorridorEntry>& c = result.corridor;
    out->push_back(make(c[first].tri, c[first].tri, start, start));
    out->back().pointIndex = i32(points.size()) - 1;
    for (u32 i = first; i < last; i++) {
        Vec4 a, b;
        meshes_.portal(c[i].tri, c[i + 1].tri, &a, &b);
        out->push_back(make(c[i].tri, c[i + 1].tri, a, b));
    }
    out->push_back(make(c[last].tri, c[last].tri, end, end));
}

void Pathfinder::funnel(const Vec4& startWorld, const Vec4& startLocal, const Vec4& end, const PathResult& result,
                        u32 first, u32 last, u64 link, std::vector<PathPoint>* points) const {
    // 0x415750
    std::vector<Portal> p;
    portals(result, first, last, startLocal, end, *points, &p);
    // (0x418BB0 sets the link portals' frames: none here)
    Vec4 apex = p[0].a, apexL = p[0].aLocal;
    Vec4 A = p[0].a, AL = p[0].aLocal, B = p[0].b, BL = p[0].bLocal;
    Vec4 lastOut = startWorld;
    size_t apexIdx = 0, aIdx = 0, bIdx = 0;
    auto emit = [&](const Vec4& pos, Portal& at) {
        PathPoint pt;
        pt.pos = pos;
        pt.tri = at.tri;
        pt.link = at.link;
        points->push_back(pt);
        at.pointIndex = i32(points->size()) - 1;
    };
    for (size_t i = 1; i < p.size(); i++) {
        // the b side, with this portal's b
        const Vec4 db = B - apex;
        const int rb = dot(db, db) <= kSame ? 0 : side(p[apexIdx].normal, apex, A, B, p[i].b);
        if (rb == 0) {
            B = p[i].b;
            BL = p[i].bLocal;
            bIdx = i;
        } else if (rb == 1) {
            // over the a side: a's point is a corner, the new apex
            if (!(A == lastOut)) {
                emit(AL, p[aIdx]);
                lastOut = A;
            }
            apex = A;
            apexL = AL;
            apexIdx = aIdx;
            B = A = apex;
            BL = AL = apexL;
            bIdx = aIdx;
            i = aIdx;
            continue;
        }
        // the a side, with this portal's a
        const Vec4 da = A - apex;
        const int ra = dot(da, da) <= kSame ? 0 : side(p[apexIdx].normal, apex, A, B, p[i].a);
        if (ra == 0) {
            A = p[i].a;
            AL = p[i].aLocal;
            aIdx = i;
        } else if (ra == 2) {
            if (!(lastOut == B)) {
                emit(BL, p[bIdx]);
                lastOut = B;
            }
            apex = B;
            apexL = BL;
            apexIdx = bIdx;
            A = B = apex;
            AL = BL = apexL;
            aIdx = bIdx;
            i = bIdx;
            continue;
        }
    }
    // the end, unless the last point is it (within 1e-6, in the same triangle)
    const u32 tri = result.corridor[last].tri;
    PathPoint& lp = points->back();
    if (nearlyEqual(end, lp.pos, kEps) && lp.tri == tri) {
        if (lp.link != link) {
            lp = PathPoint{};
            lp.pos = end;
            lp.tri = tri;
            lp.link = link;
        }
    } else {
        PathPoint pt;
        pt.pos = end;
        pt.tri = tri;
        pt.link = link;
        points->push_back(pt);
        p.back().pointIndex = i32(points->size()) - 1;
    }
    // (0x416040 places the link points: none here)
}

bool Pathfinder::corners(const PathResult& result, f32* length, std::vector<PathPoint>* points) const {
    // 0x417D40: the corridor cut at its links, each run of triangles funnelled from the last point
    // to the next link's entry or the end. [I] Links aren't searched, so the corridor is one run
    Vec4 startWorld = result.startWorld, startLocal = result.startPos;
    const u32 n = u32(result.corridor.size());
    u32 i = 0;
    while (i < n) {
        if (result.corridor[i].isLink) {
            i++;  // 0x4165D0 [I]
            continue;
        }
        const u32 last = n - 1;
        funnel(startWorld, startLocal, result.endPos, result, i, last, ~u64(0), points);
        i = last + 1;
        startLocal = points->back().pos;
        startWorld = startLocal;
    }
    // 0x4181D0: the length, segment by segment
    f32 sum = 0;
    for (size_t k = 0; k + 1 < points->size(); k++) {
        const Vec4 d = (*points)[k + 1].pos - (*points)[k].pos;
        sum = std::sqrt(dot(d, d)) + sum;
    }
    *length = sum;
    return true;
}

}  // namespace pilot
