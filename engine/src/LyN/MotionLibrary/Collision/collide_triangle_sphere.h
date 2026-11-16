#pragma once

#include "MotionLibrary/Collision/contact.h"
#include "MotionLibrary/v4.h"

// 0x8BA0B0: a sphere (its centre in the mesh's frame, its radius) against one triangle of a mesh.
// At most one contact: from the triangle's nearest point to the centre (the triangle's normal
// (b − c) × (c − a) when the centre lies on it), when that distance is at most the radius; the
// points and normal turned into the world by `mesh` (the mesh's frame), feature id 0.
namespace LyN::MotionLibrary {

u32 collideTriangleSphere(V4 centre, f32 radius, V4 a, V4 b, V4 c, const Frame& mesh, u32 key, Contact& out);

}  // namespace LyN::MotionLibrary
