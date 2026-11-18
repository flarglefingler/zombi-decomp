// Host diagnostic triangles from live MOTION shapes (Renderer::setDynamicCollision), already in world space: the
// vertices Render/Metal/Debug.mm draws with zd/debug/collision.metal.
#pragma once

#include <vector>

#include "Gear/Types.h"

namespace LyN::MotionLibrary {
class World;
}

namespace Host::Render {

// One vertex of the debug triangles: a world position and a colour (red, green, blue, alpha)
struct CollisionVertex {
    f32 position[3];
    u8 color[4];
};

static_assert(sizeof(CollisionVertex) == 16, "matches zd/debug/collision.metal");

// The triangles of every dynamic body's shapes in the world (static level geometry comes from COB, not from here)
std::vector<CollisionVertex> dynamicCollisionVertices(const LyN::MotionLibrary::World& world);

}  // namespace Host::Render
