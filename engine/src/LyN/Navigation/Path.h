#pragma once

#include <vector>

#include "Abi/Navigation.h"
#include "Pilot/PathRequest.h"

// Path (header): the path object the gamecode asks navigation for (PathImplementation, an override of
// `navigation::Path`).
// The path object (0x5C bytes, constructor 0xBC3DE0, vtable 0xD1964C) navigation::Interface
// vt+0xC hands out: a path computed synchronously by Pilot's Pathfinder (0xBC4820), its points and
// length, and the projection of a position onto the navmesh (0xBC45B0).
namespace LyN::Navigation {

class Implementation;

class PathImplementation final : public ::navigation::Path {
public:
    explicit PathImplementation(Implementation& owner) : owner_(owner) {}

    void release() override;
    i32 compute(const ::navigation::PathRequest* request) override;
    f32 lengthGet() const override { return length_; }
    bool hasPath() const override { return hasPath_; }
    bool pointFirst(::navigation::PathPoint* out) override;
    bool pointNext(::navigation::PathPoint* out) override;
    u32 pointCountGet() const override { return u32(points_.size()); }
    bool pointGet(u32 index, ::navigation::PathPoint* out) const override;
    bool project(const ::navigation::ProjectionRequest* request, Gear::Vec3* out) override;

    // Tools: the raw result (the corridor) and Pilot's points of the last compute.
    const LyN::Pilot::PathResult& result() const { return result_; }
    const std::vector<LyN::Pilot::PathPoint>& points() const { return points_; }

private:
    void pointRead(u32 index, ::navigation::PathPoint* out) const;  // 0xBC40E0

    Implementation& owner_;                      // +0x58
    LyN::Pilot::PathResult result_;              // +0x14 (0xBC52E0)
    std::vector<LyN::Pilot::PathPoint> points_;  // +0x18
    u32 pointIndex_ = 0;                         // +0x28: the iterator of pointFirst / pointNext
    u32 startHint_ = LyN::Pilot::kNoTriangle;    // +0x44: the last path's first triangle
    u32 endHint_ = LyN::Pilot::kNoTriangle;      // +0x48: its last
    f32 length_ = 0;                             // +0x50
    bool hasPath_ = false;                       // +0x54
};

}  // namespace LyN::Navigation
