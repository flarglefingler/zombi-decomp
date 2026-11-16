#pragma once

#include <vector>
#include "Gear/Core/Types.h"

namespace LyN::MotionLibrary {
class World;
}

namespace Host::Render {
// Host diagnostic triangles from live MOTION shapes, already in world space.
struct CollisionVertex {
    f32 position[3];
    u8 color[4];
};

static_assert(sizeof(CollisionVertex) == 16, "matches zd/debug/collision.metal");
std::vector<CollisionVertex> dynamicCollisionVertices(const LyN::MotionLibrary::World& world);
}  // namespace Host::Render
