#include "Navigation/Path.h"

#include "Navigation/Implementation.h"

namespace LyN::Navigation {

namespace {

LyN::Pilot::Vec4 point(Gear::Vec3 v) { return {v.x, v.y, v.z, 0}; }

// −up, the sign of each lane flipped (XOR 0x80000000), w 0
LyN::Pilot::Vec4 down(Gear::Vec3 up) { return {-up.x, -up.y, -up.z, 0}; }

}  // namespace

void PathImplementation::release() { owner_.release(this); }  // 0xBC5380

i32 PathImplementation::compute(const ::navigation::PathRequest* req) {
    // 0xBC4820. The request in Pilot's terms (0xBC4D90): both ends searched for along −up over 2 m
    // and within `radius`, the link types and the state they need, the area mask, the surface, the
    // layer; the last path's first and last triangles as hints
    LyN::Pilot::PathRequest pr;
    const u64 types = (u64(i64(req->linkTypeHigh)) << 32) | req->linkTypeLow;
    const u32 state = (u32(req->linkState) << 16) | 1;

    for (LyN::Pilot::PathEndpoint* e : {&pr.start, &pr.dest}) {
        e->navlinkType = types;
        e->navLinkState = state;
        e->areaType = req->areaMask;
        e->surface = req->surface;
        e->layer = req->layer;
        e->patchType = 0;
        e->length = 2.0f;
        e->radius = req->radius;
    }

    pr.partial = req->partial != 0;
    pr.start.pos = point(req->start);
    pr.start.dir = down(req->startUp);
    pr.start.hint = startHint_;
    pr.dest.pos = point(req->dest);
    pr.dest.dir = down(req->destUp);
    pr.dest.hint = endHint_;

    // 0xBC4060: a cost filter (0xBD3620) from the entries, when the request wants one. The DLL's
    // never does (0x1000B910), so the Pathfinder's own filter is used. [I] The entries' filter
    // isn't implemented
    (void)req->costFilterWanted();
    result_ = LyN::Pilot::PathResult{};  // 0xBC52E0
    const i32 code = owner_.pathfinder().compute(pr, &result_);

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
            if (points_.size() > 1) endHint_ = points_.back().tri;
        }
    }

    it_ = 0;
    return code;
}

void PathImplementation::pointRead(u32 i, ::navigation::PathPoint* out) const {
    // 0xBC40E0: a link's near end gives its link's type's high half and, when that's 0, its client
    // id (NavMeshManager vt+0x98; the gamecode's descriptor id). Moving points and up use
    // their mesh frame (0x405460 and 0xBC40E0).
    const LyN::Pilot::PathPoint& p = points_[i];
    out->pos = p.pos.xyz();
    out->up = {0, 0, 1};
    if (const auto* mesh = owner_.meshes().meshOf(p.tri); mesh && mesh->isMoving()) {
        out->pos = mesh->toWorld(p.pos).xyz();
        out->up = mesh->directionToWorld({0, 0, 1, 0}).xyz();
    }

    out->kind = u32(p.kind);
    out->isLink = (u32(p.link) & u32(p.link >> 32)) != 0xFFFFFFFF;
    if (out->isLink) {
        const LyN::Pilot::NavLink* l = owner_.meshes().linkFind(p.link);
        if (!l) {
            out->linkTypeHigh = 0xFFFFFFFF;
            out->linkClientId = ~u64(0);
        } else {
            out->linkTypeHigh = l->typeHi;
            if (out->linkTypeHigh == 0) out->linkClientId = l->clientId;
        }
    }

    out->noActor = p.actorId == -1 || (u32(p.actorId) & 0xFFFF0000) != 0;
}

bool PathImplementation::pointFirst(::navigation::PathPoint* out) {
    // 0xBC4980
    if (!hasPath_) return false;
    it_ = 0;
    if (it_ >= points_.size()) return false;
    pointRead(it_, out);
    out->index = it_;

    return true;
}

bool PathImplementation::pointNext(::navigation::PathPoint* out) {
    // 0xBC49F0
    if (!hasPath_) return false;
    it_++;
    if (it_ >= points_.size()) return false;
    pointRead(it_, out);
    out->index = it_;

    return true;
}

bool PathImplementation::pointGet(u32 i, ::navigation::PathPoint* out) const {
    // 0xBC4AA0
    if (i >= points_.size()) return false;
    pointRead(i, out);
    out->index = i;

    return true;
}

bool PathImplementation::project(const ::navigation::ProjectionRequest* req, Gear::Vec3* out) {
    // 0xBC45B0: NavMeshManager vt+0xB4 (0x40DCE0), the locate with the near search
    LyN::Pilot::PathEndpoint e;
    e.pos = point(req->pos);
    e.dir = down(req->up);
    e.surface = u32(req->surface);
    e.areaType = req->areaMask;
    e.layer = req->layer;
    e.radius = req->radius;
    LyN::Pilot::NavIndex idx;
    if (!owner_.meshes().locate(e, &idx, true)) return false;
    *out = idx.pos.xyz();

    return true;
}

}  // namespace LyN::Navigation
