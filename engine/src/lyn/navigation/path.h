#pragma once

#include <vector>

#include "abi/navigation.h"
#include "pilot/path_request.h"

// The path object (0x5C bytes, constructor 0xBC3DE0, vtable 0xD1964C) navigation::Interface
// vt+0xC hands out: a path computed synchronously by Pilot's Pathfinder (0xBC4820), its points and
// length, and the projection of a position onto the navmesh (0xBC45B0).
namespace navigation {

class Implementation;

class Path final : public zd_Path {
public:
    explicit Path(Implementation& owner) : owner_(owner) {}

    void zd_Release() override;
    i32 zd_Compute(const zd_PathRequest* req) override;
    f32 zd_LengthGet() const override { return length_; }
    bool zd_HasPath() const override { return hasPath_; }
    bool zd_PointFirst(zd_PathPoint* out) override;
    bool zd_PointNext(zd_PathPoint* out) override;
    u32 zd_PointCountGet() const override { return u32(points_.size()); }
    bool zd_PointGet(u32 i, zd_PathPoint* out) const override;
    bool zd_Project(const zd_ProjectionRequest* req, core::Vec3* out) override;

    // Tools: the raw result (the corridor) and Pilot's points of the last compute.
    const pilot::PathResult& result() const { return result_; }
    const std::vector<pilot::PathPoint>& points() const { return points_; }

private:
    void pointGet(u32 i, zd_PathPoint* out) const;  // 0xBC40E0

    Implementation& owner_;            // +0x58
    pilot::PathResult result_;         // +0x14 (0xBC52E0)
    std::vector<pilot::PathPoint> points_;  // +0x18
    u32 it_ = 0;                       // +0x28
    u32 startHint_ = pilot::kNoTriangle;  // +0x44: the last path's first triangle
    u32 endHint_ = pilot::kNoTriangle;    // +0x48: its last
    f32 length_ = 0;                   // +0x50
    bool hasPath_ = false;             // +0x54
};

}  // namespace navigation
