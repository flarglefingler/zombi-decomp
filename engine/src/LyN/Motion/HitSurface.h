#pragma once

#include <memory>
#include <vector>

#include "Gear/Types.h"
#include "CollisionObject/CollisionModifier.h"
#include "MotionLibrary/Body.h"

// HitSurface (header): what a query hit reads from the body and shape it hit, and the files and tables behind it.
//   hitSurface, hitGameMaterial   a hit's surface (sound) id and game-material id (0x645540, 0x645210)
//   loadSurfaceSounds             a .mat's materials' sound ids (MAT_SoundTypeIdGet), loaded once per key
//   GameMaterials                 a .gml: the game materials and the library material made for each (0x736F70)
//   MeshGeometry                  a .geo as the mesh and hull shapes take it (0x4CC020): points, triangles, ids
//   groupQueryFlags, queryFlags, groupRules, collisionRules   the collision groups' rules and query flags
//
// Was: hit_surface.h (hitSurface, hitGameMaterial, loadSurfaceSounds), game_materials.h (GameMaterials), geometry.h
// (MeshGeometry), collision_group.h (the groups' rules and query flags).
// Specified in docs/formats/motion.md 3 and 3.1.

namespace LyN::Motion {

struct Shape;
class PhysicsBody;

}  // namespace LyN::Motion

namespace LyN::BigFile {
class Library;
}

namespace LyN::MotionLibrary {
class MeshData;
}

namespace LyN::Motion {

// A query hit's surface and game material, as the engine's hit reads them from the body and shape
// it hit (docs/formats/motion.md 3.1): the surface (hit vt+0xC 0x7347D0 -> 0x645540) is a mesh
// shape's triangle's element's material in the MOTION component's .mat (the element found by
// walking the .geo's elements' triangle counts, 0x6456A0; its u16 at +4 the .mat's slot, 0x6457C0;
// the slot's .mta +0x20, its sound id: 0 past the list or for an empty slot), the shape's own
// sound material (+0x14) for another shape; the game material (hit vt+0x10 0x7346F0 -> 0x645210)
// is a mesh shape's triangle's layer-0 id in the .geo's per-triangle game materials (+0x8C,
// 0x645280: 0 without them), the shape's own (+0x10) for another.

// 0x645540: the surface of `body`'s shape entry `entry` at `triangle` (the hit's original triangle
// index, or −1)
u32 hitSurface(PhysicsBody& body, u32 entry, u32 triangle);

// 0x645210 (0x645280 for a mesh)
u32 hitGameMaterial(PhysicsBody& body, u32 entry, u32 triangle);

// A .mat's materials' sound ids by slot (each .mta's +0x20, MAT_SoundTypeIdGet; 0 for an empty
// slot or a material not read), loaded once per key; null when the .mat can't be read
std::shared_ptr<const std::vector<u32>> loadSurfaceSounds(const LyN::BigFile::Library& library, u32 matKey);

// A .gml as MOTION takes it: the game materials (CollisionObject/CollisionModifier.h, loader 0x736F70) and, for each, the
// library material the loader makes through physics::Interface vt+0x78 (0x736EE0 -> 0x72BAC0 ->
// 0x87BD10: its name, friction, restitution and query flags), the record's +0x20 handle.
struct GameMaterials {
    LyN::CollisionObject::GameMaterialList list;
    std::vector<LyN::MotionLibrary::Material> physics;  // by the list's index

    // 0x737480 then the record's handle: the library material of game material `id`; null for the
    // default record (an id the list lacks), whose handle is 0
    const LyN::MotionLibrary::Material* find(u32 id) const;
};

// Loaded once per key; null (logged once) when the .gml can't be read
std::shared_ptr<const GameMaterials> loadGameMaterials(const LyN::BigFile::Library& library, u32 gmlKey);

// A .geo as MOTION's mesh and hull shapes take it (0x4CC020, cached at the geo's +0xE0): its CPU
// points and, element by element, its triangles' point indices, as the library's shared mesh data
// (MotionLibrary/Shapes/ShapeMesh.h); and its triangles' game-material ids (the geo's +0x8C, layer 0, read by
// 0x511E00: 0 when the file has none). Loaded once per key; null (logged once) when the .geo can't
// be read.
struct MeshGeometry {
    std::shared_ptr<const LyN::MotionLibrary::MeshData> data;

    // Per element, per triangle: the game-material id
    std::vector<std::vector<u16>> materialIds;

    // Per element: its material's slot in the .mat (the element's u16 at +4), which a hit's surface
    // reads (0x6457C0); the element's triangle count is its materialIds' size (its +0, which the
    // walk 0x6456A0 adds up)
    std::vector<u16> elementMaterials;
};

std::shared_ptr<const MeshGeometry> loadMeshGeometry(const LyN::BigFile::Library& library, u32 geoKey);
std::shared_ptr<const LyN::MotionLibrary::MeshData> loadMeshData(const LyN::BigFile::Library& library, u32 geoKey);

// The collision groups' query flags (the physics object's table at +0xC8, 8 bytes per group,
// filled by 0x647340) and the bits a shape keeps from its file (0x645320: 0x4..0x80). A shape with
// m_flags 0x10 takes its query flags from its group, but for those bits (0x7A82A0 -> 0x647F00).
// A query's mask (the query params' +0x10, 0x52801 by default, 0x6400A0) selects the shapes
// whose flags share a bit with it [I: the library's test isn't traced].
u64 groupQueryFlags(u32 group);
u64 queryFlags(const Shape& shape);

// The collision groups' rules (the physics object's +0x28 + 8g, filled by 0x6460A0 from the 20 x 20
// table at 0xDA7838: bit c when the cell (min(g, c), max(g, c)) is 1; 0x6451C0 reads them;
// docs/formats/motion.md 3). Groups past 19: none.
u64 groupRules(u32 group);

// A shape's rules: the group's with m_flags 0x8 (0x7A82A0 at the load, 0x7A7BE0), else the file's
u64 collisionRules(const Shape& shape);

constexpr u64 kDefaultQueryMask = 0x52801;

}  // namespace LyN::Motion
