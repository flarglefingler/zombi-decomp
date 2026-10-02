#pragma once

#include <vector>

#include "mot/shapes/shape.h"

// The convex hull (type 0x8005, vtable 0xCB2AF8, 0x140 bytes; made by 0x881980 from a .geo's
// points: quickhull 0x8F5BC0 with a 0.03 tolerance, then 0x8F7B40). [I] The hull isn't built yet
// (docs/deviations.md T49): the shape keeps the points it's made from, its box is theirs, and it
// has no volume (so no mass) until quickhull and the hull's mass properties (0x881720, 0x881690,
// 0x8816E0) are transcribed (the props' package, docs/formats/motion.md 11).
namespace mot {

class ShapeConvex final : public Shape {
public:
    explicit ShapeConvex(std::vector<Vec3> points) : Shape(Convex), points(std::move(points)) {}
    Aabb aabb(const Transform& world) const override;

    std::vector<Vec3> points;
};

}  // namespace mot
