#include "Navigation/Path.h"

#include "Navigation/Implementation.h"

// Path (source): PathImplementation, the path object of navigation::Interface: compute a path with Pilot's
// Pathfinder, walk its points (first / next / by index), and project a position onto the navmesh.
// Was: Path.cpp (the name is kept).

namespace LyN::Navigation {

namespace {

LyN::Pilot::Vec4 point(Gear::Vec3 position) { return {position.x, position.y, position.z, 0}; }

// −up, the sign of each lane flipped (XOR 0x80000000), w 0
LyN::Pilot::Vec4 down(Gear::Vec3 up) { return {-up.x, -up.y, -up.z, 0}; }

constexpr int kLinkTypeHighShift = 32;        // the request's link types: the high word over the low one
constexpr int kLinkStateShift = 16;           // a link's state the gamecode sets: the high 16 bits
constexpr u32 kLinkEnabled = 1;               // the state's bit 0: the link is enabled
constexpr f32 kEndpointSearchLength = 2.0f;   // how far the ray from each end searches along −up (2 m, 0xBC4D90)
constexpr u32 kNoLinkWord = 0xFFFFFFFF;  // a link id's word with no link (both words); a lost link's type high half
constexpr u32 kActorIdHighHalf = 0xFFFF0000;  // an actor id with a bit here is no actor of the actor manager

}  // namespace

void PathImplementation::release() { owner_.release(this); }  // 0xBC5380

i32 PathImplementation::compute(const ::navigation::PathRequest* request) {
    // 0xBC4820. The request in Pilot's terms (0xBC4D90): both ends searched for along −up over 2 m
    // and within `radius`, the link types and the state they need, the area mask, the surface, the
    // layer; the last path's first and last triangles as hints
    LyN::Pilot::PathRequest pilotRequest;
    const u64 types = (u64(i64(request->linkTypeHigh)) << kLinkTypeHighShift) | request->linkTypeLow;
    const u32 state = (u32(request->linkState) << kLinkStateShift) | kLinkEnabled;

    for (LyN::Pilot::PathEndpoint* endpoint : {&pilotRequest.start, &pilotRequest.dest}) {
        endpoint->navlinkType = types;
        endpoint->navLinkState = state;
        endpoint->areaType = request->areaMask;
        endpoint->surface = request->surface;
        endpoint->layer = request->layer;
        endpoint->patchType = 0;
        endpoint->length = kEndpointSearchLength;
        endpoint->radius = request->radius;
    }

    pilotRequest.partial = request->partial != 0;
    pilotRequest.start.pos = point(request->start);
    pilotRequest.start.dir = down(request->startUp);
    pilotRequest.start.hint = startHint_;
    pilotRequest.dest.pos = point(request->dest);
    pilotRequest.dest.dir = down(request->destUp);
    pilotRequest.dest.hint = endHint_;

    // 0xBC4060: a cost filter (0xBD3620) from the entries, when the request wants one. The DLL's
    // never does (0x1000B910), so the Pathfinder's own filter is used. [I] The entries' filter
    // isn't implemented
    (void)request->costFilterWanted();
    result_ = LyN::Pilot::PathResult{};  // 0xBC52E0
    const i32 code = owner_.pathfinder().compute(pilotRequest, &result_);

    // 0xBC5170: the points (Pathfinder vt+0x14), and the hints for the next request
    points_.clear();
    length_ = 0;
    hasPath_ = false;
    if (!result_.corridor.empty()) {
        hasPath_ = owner_.pathfinder().extract(result_, &points_, &length_);
        if (!hasPath_) {
            length_ = 0;
            points_.clear();
        } else {
            startHint_ = points_[0].tri;
            if (points_.size() > 1) {
                endHint_ = points_.back().tri;
            }
        }
    }

    pointIndex_ = 0;
    return code;
}

void PathImplementation::pointRead(u32 index, ::navigation::PathPoint* out) const {
    // 0xBC40E0: a link's near end gives its link's type's high half and, when that's 0, its client
    // id (NavMeshManager vt+0x98; the gamecode's descriptor id). Moving points and up use
    // their mesh frame (0x405460 and 0xBC40E0).
    const LyN::Pilot::PathPoint& pathPoint = points_[index];
    out->pos = pathPoint.pos.xyz();
    out->up = {0, 0, 1};
    if (const auto* mesh = owner_.meshes().meshOf(pathPoint.tri); mesh && mesh->isMoving()) {
        out->pos = mesh->toWorld(pathPoint.pos).xyz();
        out->up = mesh->directionToWorld({0, 0, 1, 0}).xyz();
    }

    out->kind = u32(pathPoint.kind);
    out->isLink = (u32(pathPoint.link) & u32(pathPoint.link >> 32)) != kNoLinkWord;
    if (out->isLink) {
        const LyN::Pilot::NavLink* link = owner_.meshes().linkFind(pathPoint.link);
        if (!link) {
            out->linkTypeHigh = kNoLinkWord;
            out->linkClientId = ~u64(0);
        } else {
            out->linkTypeHigh = link->typeHi;
            if (out->linkTypeHigh == 0) {
                out->linkClientId = link->clientId;
            }
        }
    }

    out->noActor = pathPoint.actorId == -1 || (u32(pathPoint.actorId) & kActorIdHighHalf) != 0;
}

bool PathImplementation::pointFirst(::navigation::PathPoint* out) {
    // 0xBC4980
    if (!hasPath_) return false;
    pointIndex_ = 0;
    if (pointIndex_ >= points_.size()) return false;
    pointRead(pointIndex_, out);
    out->index = pointIndex_;

    return true;
}

bool PathImplementation::pointNext(::navigation::PathPoint* out) {
    // 0xBC49F0
    if (!hasPath_) return false;
    pointIndex_++;
    if (pointIndex_ >= points_.size()) return false;
    pointRead(pointIndex_, out);
    out->index = pointIndex_;

    return true;
}

bool PathImplementation::pointGet(u32 index, ::navigation::PathPoint* out) const {
    // 0xBC4AA0
    if (index >= points_.size()) return false;
    pointRead(index, out);
    out->index = index;

    return true;
}

bool PathImplementation::project(const ::navigation::ProjectionRequest* request, Gear::Vec3* out) {
    // 0xBC45B0: NavMeshManager vt+0xB4 (0x40DCE0), the locate with the near search
    LyN::Pilot::PathEndpoint endpoint;
    endpoint.pos = point(request->pos);
    endpoint.dir = down(request->up);
    endpoint.surface = u32(request->surface);
    endpoint.areaType = request->areaMask;
    endpoint.layer = request->layer;
    endpoint.radius = request->radius;

    LyN::Pilot::NavIndex located;
    if (!owner_.meshes().locate(endpoint, &located, true)) return false;
    *out = located.pos.xyz();

    return true;
}

}  // namespace LyN::Navigation
