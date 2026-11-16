#pragma once

#include <vector>

#include "Gear/Core/Types.h"

namespace LyN::BigFile {
class Library;
}
namespace LyN::CollisionObject {
class World;
}
namespace LyN::K3D {
struct SceneMotionObject;
}

// zd_physics's game-material census (tools only; docs/gameplay/zombies.md 5.10): where the loaded
// level states have collision of the given layer-0 game materials, for the surface the player's
// actor reads under it.
namespace Host::Tools {

// --gmat-census ids: the collision meshes' triangles (COB: what a DYN contact reports, its .gml's
// ids only) and the MOTION shapes (what a physics ray reports: a mesh shape's triangle, another
// shape's own id; counted again for those the player's ground ray, mask 0x801, can meet) whose
// game material is one of `ids`, per object, with their totals
void gmatCensus(const LyN::BigFile::Library& library, const LyN::CollisionObject::World& world,
                const std::vector<LyN::K3D::SceneMotionObject>& objects, const std::vector<u32>& ids);

}  // namespace Host::Tools
