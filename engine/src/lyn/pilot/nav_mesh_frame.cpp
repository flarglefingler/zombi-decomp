#include "pilot/nav_mesh.h"

#include <algorithm>

#include "pilot/actor_manager.h"

namespace pilot {

core::Mat4 NavMesh::frame() const {
    // 0x42ADE0: the actor's frame (+0x20, 0x42B440), followed by the stored frame
    // for kinds 2 and 4. Static vertices retain the existing world-space placement.
    core::Mat4 result;
    if (actors_)
        if (const core::Mat4* actor = actors_->frame(actorId_)) result = *actor;
    if (kind_ == 2 || kind_ == 4) {
        core::Mat4 local;
        std::copy(matrix_.begin(), matrix_.end(), local.m);
        result = result * local;  // 0x409E60
    }
    return result;
}

Vec4 NavMesh::toWorld(Vec4 point) const {
    return isMoving() ? Vec4::from(frame().transformPoint(point.xyz())) : point;
}

Vec4 NavMesh::toLocal(Vec4 point) const {
    return isMoving() ? Vec4::from(frame().inverse().transformPoint(point.xyz())) : point;
}

Vec4 NavMesh::directionToWorld(Vec4 direction) const {
    if (!isMoving()) return direction;
    const core::Mat4 m = frame();
    return Vec4::from(m.transformPoint(direction.xyz()) - m.transformPoint({}));
}

Vec4 NavMesh::directionToLocal(Vec4 direction) const {
    if (!isMoving()) return direction;
    const core::Mat4 m = frame().inverse();
    return Vec4::from(m.transformPoint(direction.xyz()) - m.transformPoint({}));
}

std::pair<Vec4, Vec4> NavMesh::worldBounds() const {
    // [I] T31: the transformed AABB stands in for the moving organizer's cells.
    if (!isMoving()) return {min_, max_};
    Vec4 lo = toWorld(min_), hi = lo;
    for (u32 corner = 1; corner < 8; corner++) {
        const Vec4 point = toWorld({corner & 1 ? max_.x : min_.x,
                                   corner & 2 ? max_.y : min_.y,
                                   corner & 4 ? max_.z : min_.z, 0});
        lo = {std::min(lo.x, point.x), std::min(lo.y, point.y), std::min(lo.z, point.z), 0};
        hi = {std::max(hi.x, point.x), std::max(hi.y, point.y), std::max(hi.z, point.z), 0};
    }
    return {lo, hi};
}

}  // namespace pilot
