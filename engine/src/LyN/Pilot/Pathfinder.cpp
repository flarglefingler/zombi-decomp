#include "Pilot/Pathfinder.h"

#include <algorithm>
#include <cmath>

#include "Pilot/NavMeshManager.h"
#include "Gear/Logging/Log.h"

// Pathfinder (source): Pathfinder.
// Folded together in wave 5 from the files below (docs/after-finishing/target-structure.csv); each part keeps its
// own comments, addresses and markers:
//   Pathfinder.cpp                     (no class of its own)
//   PathfinderCorners.cpp              Pathfinder

namespace LyN::Pilot {

namespace {

bool avoided(const PathRequest& req, u32 tri) {
    return std::find(req.avoid.begin(), req.avoid.end(), tri) != req.avoid.end();
}

// 0x416900: both ends located (2), else 3 (the start) or 4 (the destination)
int locateEnds(const NavMeshManager& meshes, const PathRequest& req, PathResult* result, NavIndex* start,
               NavIndex* end) {
    result->corridor.clear();
    start->posLocal = req.start.pos;
    start->tri = req.start.hint;

    // the start whatever its triangle's area type and mask (+0xA1, set by the constructor)
    PathEndpoint from = req.start;
    if (req.startAnyArea) from.patchType = from.areaType = 0xFF;
    if (!meshes.locate(from, start, true) || avoided(req, start->tri)) return 3;
    result->startTri = start->tri;
    end->posLocal = req.dest.pos;
    end->tri = req.dest.hint;
    if (!meshes.locate(req.dest, end, true) || avoided(req, end->tri)) return 4;  // 0x414260
    result->endTri = end->tri;
    result->startPos = start->posLocal;
    result->endPos = end->posLocal;
    result->startWorld = start->pos;
    result->endWorld = end->pos;

    return 2;
}

}  // namespace

int Pathfinder::compute(const PathRequest& req, PathResult* result) {
    // 0x4166F0
    NavIndex start, end;
    start.t = end.t = 0;
    const int located = locateEnds(meshes_, req, result, &start, &end);
    if (located != 2) return located;
    filter_.setGoal(end.tri);
    const int r = astar_.run(filter_, req, start, end, result);  // 0x418FB0
    switch (r) {  // the table at 0x4168AC
        case 0:
            return 2;
        case 1:
            return 0;
        case 2:
            return 1;
        case 3:
            return 7;
        case 4:
            return 8;
        default:
            return 1;
    }
}

bool Pathfinder::extract(const PathResult& result, std::vector<PathPoint>* points, f32* length) const {
    // 0x4142C0: the located start, then the corners and the end (0x417D40)
    points->clear();
    *length = 0;
    if (result.corridor.empty()) return true;
    PathPoint first;
    first.pos = result.startPos;
    first.tri = result.corridor[0].tri;
    points->push_back(first);
    if (!corners(result, length, points)) {
        points->clear();
        return false;
    }

    // a moving mesh's points carry its actor and kind
    for (PathPoint& p : *points) {
        if (u16(p.tri) == 0xFFFF || (p.tri >> 16) == 0xFFFF) continue;
        const NavMesh* m = meshes_.meshOf(p.tri);
        if (m && m->isMoving()) {
            p.actorId = m->actorId();
            p.kind = m->kind();
        }
    }

    return true;
}

// The Pathfinder's extraction (vt+0x14): the corridor's portals, the edges between its
// triangles, and a string pulled through them from the start to the end (the simple stupid funnel:
// an apex and the funnel's two sides, tightened portal by portal; a side crossing over the other
// makes that side's point a corner and the new apex, and the scan restarts after it). The points
// are the start, the corners and the end; the length is the sum of their distances.
// A portal (0xB0 bytes, 0x4154A0 / 0x415530)
struct Pathfinder::Portal {
    Vec4 a;                       // +0: the first vertex of the shared edge, in the winding of the
                                  // triangle before it (the world's)
    Vec4 b;                       // +0x10: the second
    Vec4 normal;                  // +0x20: the triangle before's normal (mesh vt+0x74)
    Vec4 aLocal, bLocal;          // +0x30, +0x40: in the mesh's frame
    u32 tri = kNoTriangle;        // +0x90: the triangle beyond it
    u64 link = ~u64(0);           // +0x98
    bool linkFar = false;         // +0xA0: the far end of a segment link (a link entry's portal)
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
    // 0x418640: the start, then for each step of the corridor the edge between its triangles
    // (NavMeshManager vt+0xCC), or, about a segment link (the corridor holds it inside its run:
    // corners() cuts only at point links), two portals: the near segment before the link entry
    // (the link carried on it) and the far segment at the link entry (flagged), each as the
    // link's side runs, the far one's triangle beyond; then the end
    out->clear();
    auto make = [&](u32 tri, u32 beyond, const Vec4& a, const Vec4& b) {
        Portal p;
        p.aLocal = a;
        p.bLocal = b;
        const NavMesh* m = meshes_.meshOf(tri);
        p.a = m ? m->toWorld(a) : a;
        p.b = m ? m->toWorld(b) : b;
        p.normal = m ? m->directionToWorld(m->normal(u16(tri))) : Vec4{0, 0, 1, 0};
        p.tri = beyond;

        return p;
    };

    const std::vector<CorridorEntry>& c = result.corridor;
    out->push_back(make(c[first].tri, c[first].tri, start, start));
    out->back().pointIndex = i32(points.size()) - 1;

    // which side of a link a triangle is (0x418640: 0 side 0, 1 side 1, −1 neither)
    auto sideOf = [](const NavLink& l, u32 tri) { return l.side[0].tri == tri ? 0 : (l.side[1].tri == tri ? 1 : -1); };
    for (u32 i = first; i < last; i++) {
        if (c[i].isLink == 1) {
            // the far end of the link entered from c[i − 1]'s triangle, c[i].tri: its far side's
            // segment as the portal, the triangle beyond it c[i + 1]
            const NavLink* l = meshes_.linkFind(c[i].link);  // vt+0x98
            if (!l) continue;
            const bool nearIs1 = sideOf(*l, c[i].tri) == 1;
            Portal p = nearIs1 ? make(c[i + 1].tri, c[i + 1].tri, l->side[0].p1, l->side[0].p0)
                               : make(c[i + 1].tri, c[i + 1].tri, l->side[1].p0, l->side[1].p1);

            p.linkFar = true;
            out->push_back(p);
        } else if (c[i + 1].isLink == 1) {
            // the near end: the segment the link leaves from, carrying the link
            const NavLink* l = meshes_.linkFind(c[i + 1].link);
            if (!l) continue;
            const bool nearIs1 = sideOf(*l, c[i].tri) == 1;
            Portal p = nearIs1 ? make(c[i].tri, c[i].tri, l->side[1].p1, l->side[1].p0)
                               : make(c[i].tri, c[i].tri, l->side[0].p0, l->side[0].p1);

            p.link = c[i + 1].link;
            out->push_back(p);
        } else {
            Vec4 a, b;
            meshes_.portal(c[i].tri, c[i + 1].tri, &a, &b);
            out->push_back(make(c[i].tri, c[i + 1].tri, a, b));
        }
    }

    out->push_back(make(c[last].tri, c[last].tri, end, end));
}

void Pathfinder::funnel(const Vec4& startWorld, const Vec4& startLocal, const Vec4& end, const PathResult& result,
                        u32 first, u32 last, u64 link, std::vector<PathPoint>* points) const {
    // 0x415750
    std::vector<Portal> p;
    portals(result, first, last, startLocal, end, *points, &p);
    linkFrames(p);  // 0x418BB0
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

    linkPoints(&p, points);  // 0x416040
}

void Pathfinder::linkFrames(const std::vector<Portal>& portals) const {
    // 0x418BB0: the portals' frames, the identity (0x415660 changes a portal only for another
    // frame). A link's near portal whose link joins another mesh than its triangle's gets the
    // frame that turns the far mesh about the link by the angle between the two up axes, when it
    // is 5° (0xD2508C) or more: 0x41B160 (the rotation 0x405EF0 composed by 0x409E60). [I] That
    // frame isn't transcribed: no shipped segment link has its two sides on meshes with different
    // up axes at such an angle (zd_nav --links, tools/check_sound_navlinks.py check it); a
    // portal that needs it is logged.
    for (const Portal& p : portals) {
        if (p.link == ~u64(0)) continue;
        const NavLink* l = meshes_.linkFind(p.link);  // the mesh's vt+0x94
        if (!l) continue;
        const NavMesh* a = meshes_.meshOf(p.tri);
        const NavMesh* b = meshes_.meshOf(l->side[1].tri);
        if (!a || !b || a == b) continue;
        const Vec4 n = normalizeNewton(p.b - p.a);
        const Vec4 upA = a->isMoving() ? a->directionToWorld({0, 0, 1, 0}) : Vec4{0, 0, 1, 0};
        const Vec4 upB = b->isMoving() ? b->directionToWorld({0, 0, 1, 0}) : Vec4{0, 0, 1, 0};
        const Vec4 proj = upB - n * dot(upB, n);
        const f32 angle = f32(std::acos(double(dot(upA, proj))));

        if (!(0.08726646f > angle))
            Gear::logCoded("Pilot", Gear::Severity::Warning, 9018,
                           "a segment link's hinge frame (0x41B160) isn't transcribed");
    }
}

void Pathfinder::linkPoints(std::vector<Portal>* portals, std::vector<PathPoint>* points) const {
    // 0x416040: a link portal no corner of the string fell on gets a point where the path
    // crosses it: the portal's segment cut by the vertical plane through the points before and
    // after (the plane through the first with the triangle's normal and the way to the second),
    // placed in the triangle of the portal, a near portal's carrying the link. Each point goes
    // after the last one before the portal (the frames' accumulated turns are the identity here).
    const f32 kEpsLink = 9.99999997e-07f;
    i32 previous = -1;
    i32 inserted = 0;

    for (size_t k = 0; k < portals->size(); k++) {
        Portal& p = (*portals)[k];
        if (p.pointIndex != -1) previous = p.pointIndex + inserted;
        const bool linkPortal = p.link != ~u64(0) || p.linkFar;
        if (!linkPortal || p.pointIndex != -1) continue;
        if (previous < 0 || size_t(previous) + 1 >= points->size()) continue;  // (the exe reads past the points)
        auto worldOf = [&](const PathPoint& pt) {
            const NavMesh* m = pt.tri == kNoTriangle ? nullptr : meshes_.meshOf(pt.tri);
            return m && m->isMoving() ? m->toWorld(pt.pos) : pt.pos;
        };

        const Vec4 from = worldOf((*points)[size_t(previous)]);
        const Vec4 to = worldOf((*points)[size_t(previous) + 1]);

        // the normal of the portal's triangle (the identity frame leaves it)
        const NavMesh* tm = meshes_.meshOf(p.tri);
        const Vec4 n = tm ? (tm->isMoving() ? tm->directionToWorld(tm->normal(u16(p.tri))) : tm->normal(u16(p.tri)))
                          : Vec4{0, 0, 1, 0};
        const Vec4 d = to - from;
        const Vec4 side = normalizeNewton(cross(n, d));

        // 0x4077A0: where the portal's segment meets that plane
        f32 t = 0.0f;
        const f32 num = dot(from - p.a, side), den = dot(p.b - p.a, side);
        if (!nearlyEqual(Vec4{den, den, den, den}, Vec4{}, kEpsLink)) {
            t = num / den;
            if (std::fabs(t) <= 0.0001f)
                t = 0.0f;
            else if (std::fabs(t - 1.0f) <= 0.0001f)
                t = 1.0f;
        }

        if (t > 1.0f) t = 1.0f;
        if (t < 0.0f) t = 0.0f;
        PathPoint pt;
        pt.pos = (p.bLocal - p.aLocal) * t + p.aLocal;
        pt.tri = p.tri;
        pt.link = p.linkFar ? ~u64(0) : p.link;
        points->insert(points->begin() + previous + 1, pt);
        previous++;
        inserted++;
        p.pointIndex = previous;
    }
}

void Pathfinder::linkExit(const PathResult& result, u32 i, std::vector<PathPoint>* points) const {
    // 0x4165D0: a link's far end as a plain point (the triangle beyond it)
    const u32 from = result.corridor[i - 1].tri;
    const NavLink* l = meshes_.linkFind(result.corridor[i].link);  // vt+0x98
    if (!l) {
        Gear::logCoded("Pilot", Gear::Severity::Warning, 9004, "Navlink [0x%016llX] not found",
                       (unsigned long long)result.corridor[i].link);
        return;
    }

    const int s = l->side[0].tri == from ? 0 : (l->side[1].tri == from ? 1 : -1);
    const NavLink::Side& far = l->side[1 - (s < 0 ? 0 : s)];  // ([V] s is never −1 here)
    PathPoint p;

    p.pos = far.p0;
    p.tri = far.tri;
    points->push_back(p);
}

bool Pathfinder::corners(const PathResult& result, f32* length, std::vector<PathPoint>* points) const {
    // 0x417D40: the corridor cut at its point links: each run of triangles funnelled from the last
    // point to the next link's near end (its point, carrying the link) or the path's end; a link
    // then gives its far end (0x4165D0), the next run's start. (A segment link stays inside its run:
    // [I] its portals, 0x418640's link entries, and 0x416040 aren't reproduced, none is on layer 0)
    Vec4 startWorld = result.startWorld, startLocal = result.startPos;
    const u32 n = u32(result.corridor.size());
    u32 i = 0;
    while (i < n) {
        if (result.corridor[i].isLink == 0) {
            u32 last = n - 1;
            Vec4 end = result.endPos;
            u64 linkId = ~u64(0);

            for (u32 j = i + 1; j < n; j++) {
                if (result.corridor[j].isLink != 1) continue;
                const NavLink* l = meshes_.linkFind(result.corridor[j].link);  // vt+0x98
                if (!l) return false;
                if (l->kind == 1) continue;
                const u32 t = result.corridor[j - 1].tri;
                const int s = l->side[0].tri == t ? 0 : (l->side[1].tri == t ? 1 : -1);
                end = l->side[s < 0 ? 0 : s].p0;  // ([V] s is never −1 here)
                linkId = result.corridor[j].link;
                last = j - 1;

                break;
            }

            funnel(startWorld, startLocal, end, result, i, last, linkId, points);
            i = last;
        } else {
            linkExit(result, i, points);
        }

        i++;

        // 0x405460: the next run starts at the last point through its mesh frame.
        startLocal = points->back().pos;
        const NavMesh* mesh = meshes_.meshOf(points->back().tri);
        startWorld = mesh ? mesh->toWorld(startLocal) : startLocal;
    }

    // 0x4181D0: the length, segment by segment
    f32 sum = 0;
    for (size_t k = 0; k + 1 < points->size(); k++) {
        const auto worldPoint = [&](const PathPoint& p) {
            const NavMesh* mesh = meshes_.meshOf(p.tri);
            return mesh ? mesh->toWorld(p.pos) : p.pos;
        };

        const Vec4 d = worldPoint((*points)[k + 1]) - worldPoint((*points)[k]);
        sum = std::sqrt(dot(d, d)) + sum;
    }

    *length = sum;
    return true;
}

}  // namespace LyN::Pilot
