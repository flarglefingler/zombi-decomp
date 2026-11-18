#pragma once

#include <vector>

#include "Gear/Types.h"

// Censuses (header): the four counting passes of zd_physics, each run over the whole data set (or the loaded
// level) and printing its totals, so that a rule of the physics port can be checked against what the game ships:
//   motionCensus        --motion-census         the round shapes of every .mtn and the pairs the groups let meet
//   cobCensus           --cob-census            the modifier flags and types of every .coi
//   gmatCensus          --gmat-census           the game materials of the loaded level's collision and MOTION shapes
//   motionIgnoreCensus  --motion-ignore-census  the bodies that ignore overlaps and the shapes their box query finds
// Specified by docs/formats/motion_library.md, docs/formats/physics.md and docs/formats/motion.md (see each function).
// Was: motion_census.h, cob_census.h, gmat_census.h, motion_ignore_census.h.

namespace LyN::BigFile {
class Library;
}
namespace LyN::CollisionObject {
class World;
}
namespace LyN::K3D {
struct SceneMotionObject;
}

namespace Host::Tools {

// zd_physics --motion-census: the shapes of every .mtn that matter to the pairs without contacts
// (docs/formats/motion_library.md 8.4, deviations T53) and to the CCD pass (7, T54): the moving
// sphere and capsule shapes, the shapes with the entry flag 0x10, and the classes of round shapes
// (body kind, type, group, rules) that the broadphase's filter lets meet. Returns the exit code.
int motionCensus(const LyN::BigFile::Library& library);

// zd_physics --cob-census: every .coi in the archives, the modifier header's flags counted (0x20000,
// the moving-ground parenting of docs/formats/physics.md 2.4 and 8; the applied and sector bits) and
// the files' types. Returns the exit code.
int cobCensus(const LyN::BigFile::Library& library);

// zd_physics's game-material census (tools only; docs/gameplay/zombies.md 5.10): where the loaded
// level states have collision of the given layer-0 game materials, for the surface the player's
// actor reads under it.

// --gmat-census ids: the collision meshes' triangles (COB: what a DYN contact reports, its .gml's
// ids only) and the MOTION shapes (what a physics ray reports: a mesh shape's triangle, another
// shape's own id; counted again for those the player's ground ray, mask 0x801, can meet) whose
// game material is one of `ids`, per object, with their totals
void gmatCensus(const LyN::BigFile::Library& library, const LyN::CollisionObject::World& world,
                const std::vector<LyN::K3D::SceneMotionObject>& objects, const std::vector<u32>& ids);

// zd_physics <Data> --motion-ignore-census: which shipped bodies reach 0x726080 (the .mtn flag 0x800:
// a body that leaves keyframed or switches its collision on ignores the bodies its box overlaps) and
// which shapes its box query can find (docs/formats/motion.md 3, The ignored overlaps).
int motionIgnoreCensus(const LyN::BigFile::Library& library);

}  // namespace Host::Tools
