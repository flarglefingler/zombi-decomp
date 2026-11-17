#include "Pilot/Pathfinder.h"

#include <algorithm>
#include <cmath>

#include "Pilot/NavMeshManager.h"
#include "Gear/Logging/Log.h"

// Pilot::Pathfinder: the synchronous path from a request. compute locates both ends on the navmeshes, runs the
// A* and maps its answer to the result code the gamecode sees (docs/formats/nav.md 3.2 to 3.4). extract turns the
// result's corridor of triangles into the path's points (3.5, 3.7): the corridor is cut at its point links, each
// run of triangles is funnelled (the simple stupid funnel through the portals between the triangles) from the last
// point to the next link's near end or the path's end, and the length is the sum of the segments.
// Was: Pathfinder.cpp (compute and extract: locating the ends, the A* answer mapped, a moving mesh's points),
// PathfinderCorners.cpp (the second part: corners, funnel, portals, linkFrames, linkPoints and linkExit, the
// string pull).

namespace LyN::Pilot {

namespace {

// What locateEnds answers (0x416900) and what compute returns (vt+0, 0x4166F0; the codes in Pathfinder.h).
constexpr int kEndsLocated = 2;              // both ends located (locateEnds only)
constexpr int kStartNotLocated = 3;          // the start isn't on a navmesh (also compute's 3)
constexpr int kDestinationNotLocated = 4;    // the destination isn't (also compute's 4)
constexpr int kComputeComplete = 0;          // a complete path
constexpr int kComputeNoPath = 1;            // none (a partial path in the result when the request allows one)
constexpr int kComputeSearchedOut = 2;       // the A* searched out (not reached)
constexpr int kComputeOutOfNodes = 7;        // out of nodes
constexpr int kComputeBuildFailed = 8;       // a path that couldn't be built

// What the A* returns (AStarWithFanning::run, 0x418FB0), the index of the table at 0x4168AC.
constexpr int kAstarSearchedOut = 0;
constexpr int kAstarReached = 1;
constexpr int kAstarNoPath = 2;
constexpr int kAstarOutOfNodes = 3;
constexpr int kAstarBuildFailed = 4;

// A triangle id is the mesh index (high 16 bits) over the triangle's index (low 16 bits); a half that is all ones
// is unset (a point of no mesh).
constexpr u32 kUnsetIndex = 0xFFFF;
constexpr int kMeshIndexShift = 16;

// A corridor entry's navlink whose kind is 1 is a segment link (0 is point to point): it stays inside its run.
constexpr u32 kLinkKindSegment = 1;

// The side tests of the funnel (0x418540): where a point is against the funnel's two sides.
constexpr int kFunnelInside = 0;  // strictly between the sides: the funnel tightens
constexpr int kFunnelOverA = 1;   // it isn't strictly on a's inner side (it crosses over a)
constexpr int kFunnelOverB = 2;   // it isn't strictly on b's (it crosses over b, or widens)

constexpr f32 kSame = 1.00000011e-06f;  // 0xD2505C
constexpr f32 kEps = 9.99999997e-07f;   // 0xD251B0

// 0x4077A0: the plane test's epsilon, and how close to an end of the portal's segment the crossing snaps to it.
constexpr f32 kLinkPlaneEps = 9.99999997e-07f;
constexpr f32 kSnapTolerance = 0.0001f;

// 5° in radians (0xD2508C): the angle between two up axes from which a segment link needs its hinge frame.
constexpr f32 kHingeAngleLimit = 0.08726646f;

// The ids Gear::logCoded takes for the Pilot messages.
constexpr int kLogNavlinkNotFound = 9004;
constexpr int kLogHingeFrameNotTranscribed = 9018;

// No navlink (a portal's, a point's): all ones.
constexpr u64 kPathNoLink = ~u64(0);

bool avoided(const PathRequest& request, u32 triangle) {
    return std::find(request.avoid.begin(), request.avoid.end(), triangle) != request.avoid.end();
}

// 0x416900: both ends located (2), else 3 (the start) or 4 (the destination)
int locateEnds(const NavMeshManager& meshes, const PathRequest& request, PathResult* result, NavIndex* start,
               NavIndex* end) {
    result->corridor.clear();
    start->posLocal = request.start.pos;
    start->tri = request.start.hint;

    // the start whatever its triangle's area type and mask (+0xA1, set by the constructor)
    PathEndpoint startEndpoint = request.start;
    if (request.startAnyArea) startEndpoint.patchType = startEndpoint.areaType = kEndpointAnyArea;
    if (!meshes.locate(startEndpoint, start, true) || avoided(request, start->tri)) return kStartNotLocated;

    result->startTri = start->tri;
    end->posLocal = request.dest.pos;
    end->tri = request.dest.hint;
    if (!meshes.locate(request.dest, end, true) || avoided(request, end->tri))
        return kDestinationNotLocated;  // 0x414260

    result->endTri = end->tri;
    result->startPos = start->posLocal;
    result->endPos = end->posLocal;
    result->startWorld = start->pos;
    result->endWorld = end->pos;

    return kEndsLocated;
}

// 0x418540: where point is against the funnel apex → (sideA, sideB) about the normal: 1 when it isn't
// strictly on a's inner side (it crosses over a), else 2 when it isn't strictly on b's (it crosses
// over b, or widens), else 0 (inside: the funnel tightens)
int funnelSide(const Vec4& normal, const Vec4& apex, const Vec4& sideA, const Vec4& sideB, const Vec4& point) {
    const Vec4 apexToPoint = point - apex;
    const f32 turnA = dot(cross(sideA - apex, apexToPoint), normal);
    if (std::fmax(turnA, 0.0f - turnA) <= kEps || turnA < 0.0f) return kFunnelOverA;

    const f32 turnB = dot(cross(sideB - apex, apexToPoint), normal);
    if (std::fmax(turnB, 0.0f - turnB) <= kEps || 0.0f < turnB) return kFunnelOverB;

    return kFunnelInside;
}

}  // namespace

int Pathfinder::compute(const PathRequest& req, PathResult* result) {
    // 0x4166F0
    NavIndex start, end;
    start.t = end.t = 0;
    const int located = locateEnds(meshes_, req, result, &start, &end);
    if (located != kEndsLocated) return located;

    filter_.setGoal(end.tri);
    const int astarResult = astar_.run(filter_, req, start, end, result);  // 0x418FB0
    switch (astarResult) {                                                 // the table at 0x4168AC
        case kAstarSearchedOut:
            return kComputeSearchedOut;
        case kAstarReached:
            return kComputeComplete;
        case kAstarNoPath:
            return kComputeNoPath;
        case kAstarOutOfNodes:
            return kComputeOutOfNodes;
        case kAstarBuildFailed:
            return kComputeBuildFailed;
        default:
            return kComputeNoPath;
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
    for (PathPoint& point : *points) {
        if (u16(point.tri) == kUnsetIndex || (point.tri >> kMeshIndexShift) == kUnsetIndex) continue;

        const NavMesh* mesh = meshes_.meshOf(point.tri);
        if (mesh && mesh->isMoving()) {
            point.actorId = mesh->actorId();
            point.kind = mesh->kind();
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
    u64 link = kPathNoLink;       // +0x98
    bool linkFar = false;         // +0xA0: the far end of a segment link (a link entry's portal)
    i32 pointIndex = -1;          // +0xA4: the point made at it
};

void Pathfinder::portals(const PathResult& result, u32 first, u32 last, const Vec4& start, const Vec4& end,
                         const std::vector<PathPoint>& points, std::vector<Portal>* out) const {
    // 0x418640: the start, then for each step of the corridor the edge between its triangles
    // (NavMeshManager vt+0xCC), or, about a segment link (the corridor holds it inside its run:
    // corners() cuts only at point links), two portals: the near segment before the link entry
    // (the link carried on it) and the far segment at the link entry (flagged), each as the
    // link's side runs, the far one's triangle beyond; then the end
    out->clear();
    auto makePortal = [&](u32 triangle, u32 beyond, const Vec4& vertexA, const Vec4& vertexB) {
        Portal portal;
        portal.aLocal = vertexA;
        portal.bLocal = vertexB;
        const NavMesh* mesh = meshes_.meshOf(triangle);
        portal.a = mesh ? mesh->toWorld(vertexA) : vertexA;
        portal.b = mesh ? mesh->toWorld(vertexB) : vertexB;
        portal.normal = mesh ? mesh->directionToWorld(mesh->normal(u16(triangle))) : Vec4{0, 0, 1, 0};
        portal.tri = beyond;

        return portal;
    };

    const std::vector<CorridorEntry>& corridor = result.corridor;
    out->push_back(makePortal(corridor[first].tri, corridor[first].tri, start, start));
    out->back().pointIndex = i32(points.size()) - 1;

    // which side of a link a triangle is (0x418640: 0 side 0, 1 side 1, −1 neither)
    auto sideOf = [](const NavLink& navLink, u32 triangle) {
        if (navLink.side[0].tri == triangle) return 0;
        if (navLink.side[1].tri == triangle) return 1;

        return -1;
    };

    for (u32 i = first; i < last; i++) {
        if (corridor[i].isLink == 1) {
            // the far end of the link entered from c[i − 1]'s triangle, c[i].tri: its far side's
            // segment as the portal, the triangle beyond it c[i + 1] (c is the corridor)
            const NavLink* navLink = meshes_.linkFind(corridor[i].link);  // vt+0x98
            if (!navLink) continue;

            const bool nearIsSide1 = sideOf(*navLink, corridor[i].tri) == 1;
            Portal portal =
                nearIsSide1
                    ? makePortal(corridor[i + 1].tri, corridor[i + 1].tri, navLink->side[0].p1, navLink->side[0].p0)
                    : makePortal(corridor[i + 1].tri, corridor[i + 1].tri, navLink->side[1].p0, navLink->side[1].p1);

            portal.linkFar = true;
            out->push_back(portal);
        } else if (corridor[i + 1].isLink == 1) {
            // the near end: the segment the link leaves from, carrying the link
            const NavLink* navLink = meshes_.linkFind(corridor[i + 1].link);
            if (!navLink) continue;

            const bool nearIsSide1 = sideOf(*navLink, corridor[i].tri) == 1;
            Portal portal =
                nearIsSide1 ? makePortal(corridor[i].tri, corridor[i].tri, navLink->side[1].p1, navLink->side[1].p0)
                            : makePortal(corridor[i].tri, corridor[i].tri, navLink->side[0].p0, navLink->side[0].p1);

            portal.link = corridor[i + 1].link;
            out->push_back(portal);
        } else {
            Vec4 vertexA, vertexB;
            meshes_.portal(corridor[i].tri, corridor[i + 1].tri, &vertexA, &vertexB);
            out->push_back(makePortal(corridor[i].tri, corridor[i + 1].tri, vertexA, vertexB));
        }
    }

    out->push_back(makePortal(corridor[last].tri, corridor[last].tri, end, end));
}

void Pathfinder::funnel(const Vec4& startWorld, const Vec4& startLocal, const Vec4& end, const PathResult& result,
                        u32 first, u32 last, u64 link, std::vector<PathPoint>* points) const {
    // 0x415750
    std::vector<Portal> portalList;
    portals(result, first, last, startLocal, end, *points, &portalList);
    linkFrames(portalList);  // 0x418BB0

    // the funnel: the apex, and the two sides a and b (each a world point with its local twin and the portal it
    // came from)
    Vec4 apex = portalList[0].a;
    Vec4 apexLocal = portalList[0].aLocal;
    Vec4 sideA = portalList[0].a;
    Vec4 sideALocal = portalList[0].aLocal;
    Vec4 sideB = portalList[0].b;
    Vec4 sideBLocal = portalList[0].bLocal;
    Vec4 lastEmitted = startWorld;
    size_t apexIndex = 0, sideAIndex = 0, sideBIndex = 0;

    auto emit = [&](const Vec4& position, Portal& at) {
        PathPoint point;
        point.pos = position;
        point.tri = at.tri;
        point.link = at.link;
        points->push_back(point);
        at.pointIndex = i32(points->size()) - 1;
    };

    for (size_t i = 1; i < portalList.size(); i++) {
        // the b side, with this portal's b
        const Vec4 apexToB = sideB - apex;
        const int bSide = dot(apexToB, apexToB) <= kSame
                              ? kFunnelInside
                              : funnelSide(portalList[apexIndex].normal, apex, sideA, sideB, portalList[i].b);

        if (bSide == kFunnelInside) {
            sideB = portalList[i].b;
            sideBLocal = portalList[i].bLocal;
            sideBIndex = i;
        } else if (bSide == kFunnelOverA) {
            // over the a side: a's point is a corner, the new apex
            if (!(sideA == lastEmitted)) {
                emit(sideALocal, portalList[sideAIndex]);
                lastEmitted = sideA;
            }

            apex = sideA;
            apexLocal = sideALocal;
            apexIndex = sideAIndex;
            sideB = sideA = apex;
            sideBLocal = sideALocal = apexLocal;
            sideBIndex = sideAIndex;
            i = sideAIndex;

            continue;
        }

        // the a side, with this portal's a
        const Vec4 apexToA = sideA - apex;
        const int aSide = dot(apexToA, apexToA) <= kSame
                              ? kFunnelInside
                              : funnelSide(portalList[apexIndex].normal, apex, sideA, sideB, portalList[i].a);

        if (aSide == kFunnelInside) {
            sideA = portalList[i].a;
            sideALocal = portalList[i].aLocal;
            sideAIndex = i;
        } else if (aSide == kFunnelOverB) {
            if (!(lastEmitted == sideB)) {
                emit(sideBLocal, portalList[sideBIndex]);
                lastEmitted = sideB;
            }

            apex = sideB;
            apexLocal = sideBLocal;
            apexIndex = sideBIndex;
            sideA = sideB = apex;
            sideALocal = sideBLocal = apexLocal;
            sideAIndex = sideBIndex;
            i = sideBIndex;

            continue;
        }
    }

    // the end, unless the last point is it (within 1e-6, in the same triangle)
    const u32 endTriangle = result.corridor[last].tri;
    PathPoint& lastPoint = points->back();
    if (nearlyEqual(end, lastPoint.pos, kEps) && lastPoint.tri == endTriangle) {
        if (lastPoint.link != link) {
            lastPoint = PathPoint{};
            lastPoint.pos = end;
            lastPoint.tri = endTriangle;
            lastPoint.link = link;
        }
    } else {
        PathPoint endPoint;
        endPoint.pos = end;
        endPoint.tri = endTriangle;
        endPoint.link = link;
        points->push_back(endPoint);
        portalList.back().pointIndex = i32(points->size()) - 1;
    }

    linkPoints(&portalList, points);  // 0x416040
}

void Pathfinder::linkFrames(const std::vector<Portal>& portals) const {
    // 0x418BB0: the portals' frames, the identity (0x415660 changes a portal only for another
    // frame). A link's near portal whose link joins another mesh than its triangle's gets the
    // frame that turns the far mesh about the link by the angle between the two up axes, when it
    // is 5° (0xD2508C) or more: 0x41B160 (the rotation 0x405EF0 composed by 0x409E60). [I] That
    // frame isn't transcribed: no shipped segment link has its two sides on meshes with different
    // up axes at such an angle (zd_nav --links, tools/check_sound_navlinks.py check it); a
    // portal that needs it is logged.
    for (const Portal& portal : portals) {
        if (portal.link == kPathNoLink) continue;

        const NavLink* navLink = meshes_.linkFind(portal.link);  // the mesh's vt+0x94
        if (!navLink) continue;

        const NavMesh* nearMesh = meshes_.meshOf(portal.tri);
        const NavMesh* farMesh = meshes_.meshOf(navLink->side[1].tri);
        if (!nearMesh || !farMesh || nearMesh == farMesh) continue;

        const Vec4 hingeAxis = normalizeNewton(portal.b - portal.a);
        const Vec4 nearUp = nearMesh->isMoving() ? nearMesh->directionToWorld({0, 0, 1, 0}) : Vec4{0, 0, 1, 0};
        const Vec4 farUp = farMesh->isMoving() ? farMesh->directionToWorld({0, 0, 1, 0}) : Vec4{0, 0, 1, 0};
        const Vec4 projectedUp = farUp - hingeAxis * dot(farUp, hingeAxis);
        const f32 angle = f32(std::acos(double(dot(nearUp, projectedUp))));

        if (!(kHingeAngleLimit > angle)) {
            Gear::logCoded("Pilot", Gear::Severity::Warning, kLogHingeFrameNotTranscribed,
                           "a segment link's hinge frame (0x41B160) isn't transcribed");
        }
    }
}

void Pathfinder::linkPoints(std::vector<Portal>* portals, std::vector<PathPoint>* points) const {
    // 0x416040: a link portal no corner of the string fell on gets a point where the path
    // crosses it: the portal's segment cut by the vertical plane through the points before and
    // after (the plane through the first with the triangle's normal and the way to the second),
    // placed in the triangle of the portal, a near portal's carrying the link. Each point goes
    // after the last one before the portal (the frames' accumulated turns are the identity here).
    i32 previous = -1;
    i32 inserted = 0;

    for (size_t k = 0; k < portals->size(); k++) {
        Portal& portal = (*portals)[k];
        if (portal.pointIndex != -1) previous = portal.pointIndex + inserted;

        const bool linkPortal = portal.link != kPathNoLink || portal.linkFar;
        if (!linkPortal || portal.pointIndex != -1) continue;
        if (previous < 0 || size_t(previous) + 1 >= points->size()) continue;  // (the exe reads past the points)

        auto worldOf = [&](const PathPoint& point) {
            const NavMesh* mesh = point.tri == kNoTriangle ? nullptr : meshes_.meshOf(point.tri);
            return mesh && mesh->isMoving() ? mesh->toWorld(point.pos) : point.pos;
        };

        const Vec4 from = worldOf((*points)[size_t(previous)]);
        const Vec4 to = worldOf((*points)[size_t(previous) + 1]);

        // the normal of the portal's triangle (the identity frame leaves it)
        const NavMesh* triangleMesh = meshes_.meshOf(portal.tri);
        Vec4 triangleNormal{0, 0, 1, 0};
        if (triangleMesh) {
            triangleNormal = triangleMesh->isMoving()
                                 ? triangleMesh->directionToWorld(triangleMesh->normal(u16(portal.tri)))
                                 : triangleMesh->normal(u16(portal.tri));
        }

        const Vec4 direction = to - from;
        const Vec4 planeNormal = normalizeNewton(cross(triangleNormal, direction));

        // 0x4077A0: where the portal's segment meets that plane
        f32 t = 0.0f;
        const f32 numerator = dot(from - portal.a, planeNormal);
        const f32 denominator = dot(portal.b - portal.a, planeNormal);

        if (!nearlyEqual(Vec4{denominator, denominator, denominator, denominator}, Vec4{}, kLinkPlaneEps)) {
            t = numerator / denominator;
            if (std::fabs(t) <= kSnapTolerance)
                t = 0.0f;
            else if (std::fabs(t - 1.0f) <= kSnapTolerance)
                t = 1.0f;
        }

        if (t > 1.0f) t = 1.0f;
        if (t < 0.0f) t = 0.0f;

        PathPoint crossing;
        crossing.pos = (portal.bLocal - portal.aLocal) * t + portal.aLocal;
        crossing.tri = portal.tri;
        crossing.link = portal.linkFar ? kPathNoLink : portal.link;
        points->insert(points->begin() + previous + 1, crossing);
        previous++;
        inserted++;
        portal.pointIndex = previous;
    }
}

void Pathfinder::linkExit(const PathResult& result, u32 i, std::vector<PathPoint>* points) const {
    // 0x4165D0: a link's far end as a plain point (the triangle beyond it)
    const u32 from = result.corridor[i - 1].tri;
    const NavLink* navLink = meshes_.linkFind(result.corridor[i].link);  // vt+0x98
    if (!navLink) {
        Gear::logCoded("Pilot", Gear::Severity::Warning, kLogNavlinkNotFound, "Navlink [0x%016llX] not found",
                       (unsigned long long)result.corridor[i].link);
        return;
    }

    // (a nested ternary: the if chain compiles to other instructions here)
    const int fromSide = navLink->side[0].tri == from ? 0 : (navLink->side[1].tri == from ? 1 : -1);
    const NavLink::Side& far = navLink->side[1 - (fromSide < 0 ? 0 : fromSide)];  // ([V] fromSide is never −1 here)
    PathPoint exitPoint;

    exitPoint.pos = far.p0;
    exitPoint.tri = far.tri;
    points->push_back(exitPoint);
}

bool Pathfinder::corners(const PathResult& result, f32* length, std::vector<PathPoint>* points) const {
    // 0x417D40: the corridor cut at its point links: each run of triangles funnelled from the last
    // point to the next link's near end (its point, carrying the link) or the path's end; a link
    // then gives its far end (0x4165D0), the next run's start. (A segment link stays inside its run:
    // [I] its portals, 0x418640's link entries, and 0x416040 aren't reproduced, none is on layer 0)
    Vec4 startWorld = result.startWorld, startLocal = result.startPos;
    const u32 corridorSize = u32(result.corridor.size());
    u32 i = 0;
    while (i < corridorSize) {
        if (result.corridor[i].isLink == 0) {
            u32 last = corridorSize - 1;
            Vec4 end = result.endPos;
            u64 linkId = kPathNoLink;

            for (u32 j = i + 1; j < corridorSize; j++) {
                if (result.corridor[j].isLink != 1) continue;

                const NavLink* navLink = meshes_.linkFind(result.corridor[j].link);  // vt+0x98
                if (!navLink) return false;
                if (navLink->kind == kLinkKindSegment) continue;

                const u32 nearTriangle = result.corridor[j - 1].tri;

                // (a nested ternary: the if chain compiles to other instructions here)
                const int nearSide =
                    navLink->side[0].tri == nearTriangle ? 0 : (navLink->side[1].tri == nearTriangle ? 1 : -1);
                end = navLink->side[nearSide < 0 ? 0 : nearSide].p0;  // ([V] nearSide is never −1 here)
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
        const auto worldPoint = [&](const PathPoint& point) {
            const NavMesh* mesh = meshes_.meshOf(point.tri);
            return mesh ? mesh->toWorld(point.pos) : point.pos;
        };

        const Vec4 segment = worldPoint((*points)[k + 1]) - worldPoint((*points)[k]);
        sum = std::sqrt(dot(segment, segment)) + sum;
    }

    *length = sum;

    return true;
}

}  // namespace LyN::Pilot
