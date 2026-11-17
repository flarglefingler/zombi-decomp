#include "Pilot/NavMesh.h"

#include <algorithm>

#include "Pilot/NavMeshManager.h"

// NavMeshFrame (source): the frame of a moving navmesh. NavMesh::frame puts the actor's frame (and, for the two local
// kinds, the stored matrix) together; toWorld / toLocal and the two direction conversions use it; worldBounds is the
// mesh's box in the world.
// Was: nav_mesh_frame.cpp. A file of its own because it is built WITHOUT -ffp-contract=off (its Gear::Mat4 products
// are fused, as the exe's are), while the rest of Pilot's NavMesh code is built with it: merged into NavMesh.cpp its
// fused instructions are lost (the assembly compare showed `fmadd` as `fmul` + `fadd`). Do not merge it back.
namespace LyN::Pilot {

namespace {

// The corners of a box: three bits choose min or max on x, y and z.
constexpr u32 kBoxCornerCount = 8;

}  // namespace

Gear::Mat4 NavMesh::frame() const {
    // 0x42ADE0: the actor's frame (+0x20, 0x42B440), followed by the stored frame
    // for kinds 2 and 4. Static vertices retain the existing world-space placement.
    Gear::Mat4 result;
    if (actors_)
        if (const Gear::Mat4* actor = actors_->frame(actorId_)) result = *actor;

    if (kind_ == kKindMovingA || kind_ == kKindMovingB) {
        Gear::Mat4 local;
        std::copy(matrix_.begin(), matrix_.end(), local.m);
        result = result * local;  // 0x409E60
    }

    return result;
}

Vec4 NavMesh::toWorld(Vec4 point) const { return isMoving() ? Vec4::from(frame().transformPoint(point.xyz())) : point; }

Vec4 NavMesh::toLocal(Vec4 point) const {
    return isMoving() ? Vec4::from(frame().inverse().transformPoint(point.xyz())) : point;
}

Vec4 NavMesh::directionToWorld(Vec4 direction) const {
    if (!isMoving()) return direction;
    const Gear::Mat4 worldFrame = frame();

    return Vec4::from(worldFrame.transformPoint(direction.xyz()) - worldFrame.transformPoint({}));
}

Vec4 NavMesh::directionToLocal(Vec4 direction) const {
    if (!isMoving()) return direction;
    const Gear::Mat4 localFrame = frame().inverse();

    return Vec4::from(localFrame.transformPoint(direction.xyz()) - localFrame.transformPoint({}));
}

std::pair<Vec4, Vec4> NavMesh::worldBounds() const {
    // [I] T31: the transformed AABB stands in for the moving organizer's cells.
    if (!isMoving()) return {min_, max_};
    Vec4 low = toWorld(min_);
    Vec4 high = low;
    for (u32 corner = 1; corner < kBoxCornerCount; corner++) {
        const Vec4 point =
            toWorld({corner & 1 ? max_.x : min_.x, corner & 2 ? max_.y : min_.y, corner & 4 ? max_.z : min_.z, 0});
        low = {std::min(low.x, point.x), std::min(low.y, point.y), std::min(low.z, point.z), 0};
        high = {std::max(high.x, point.x), std::max(high.y, point.y), std::max(high.z, point.z), 0};
    }

    return {low, high};
}

}  // namespace LyN::Pilot
