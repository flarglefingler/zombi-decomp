#include "Pilot/pathfinder.h"

#include <algorithm>

#include "Pilot/NavMeshManager.h"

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

}  // namespace LyN::Pilot
