#pragma once

#include <vector>

#include "abi/navigation.h"
#include "pilot/path_request.h"

// The path object (0x5C bytes, constructor 0xBC3DE0, vtable 0xD1964C) navigation::Interface
// vt+0xC hands out: a path computed synchronously by Pilot's Pathfinder (0xBC4820), its points and
// length, and the projection of a position onto the navmesh (0xBC45B0).
namespace navigation {

class Implementation;

class PathImplementation final : public zd_Path {
public:
    explicit PathImplementation(Implementation& owner) : owner_(owner) {}

    void release() override;
    i32 compute(const zd_PathRequest* req) override;
    f32 lengthGet() const override { return length_; }
    bool hasPath() const override { return hasPath_; }
    bool pointFirst(zd_PathPoint* out) override;
    bool pointNext(zd_PathPoint* out) override;
    u32 pointCountGet() const override { return u32(points_.size()); }
    bool pointGet(u32 i, zd_PathPoint* out) const override;
    bool project(const zd_ProjectionRequest* req, core::Vec3* out) override;

    // Tools: the raw result (the corridor) and Pilot's points of the last compute.
    const pilot::PathResult& result() const { return result_; }
    const std::vector<pilot::PathPoint>& points() const { return points_; }

private:
    void pointRead(u32 i, zd_PathPoint* out) const;  // 0xBC40E0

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
