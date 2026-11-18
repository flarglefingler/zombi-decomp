#pragma once

#include <string>
#include <vector>

#include "Gear/Types.h"

// MotionListing (header): the text listings of the MOTION (physics) data: zd_physics's --motion options and the play
// tool's --headless --motion rows, declared here and defined in MotionListing.cpp.
// Specified by docs/formats/motion.md (section 11).
//
// Was: motion_listing.h.

namespace LyN::BigFile {
class Library;
}
namespace LyN::K3D {
struct SceneMotionObject;
}
namespace LyN::Objects {
class GameObject;
}
namespace LyN::World {
class Objects;
}

// zd_physics's MOTION listings (tools only; docs/formats/motion.md 11, package 1's check).
namespace Host::Tools {

// --motion-check: every .mtn in the archives read (Motion/MotionSetup/File.h); how many read to their last
// byte, with the counts by body, shape and constraint type. Returns the exit code.
int motionCheck(const LyN::BigFile::Library& library);

// --motion-hulls: every hull shape's points (its .geo's, unscaled) of every .mtn in the archives,
// one line each as hex floats ("hull <mtn> <body> <shape> <count> <x y z>..."): the input of the
// hull checks against the exe's quickhull (0x8F5BC0) under the emulator
void motionHulls(const LyN::BigFile::Library& library);

// --motion <file>: one .mtn as read, then as the engine makes it (its entity's bodies in a
// manager of their own, at the identity: their library kind, mass, inertia, groups and rules)
void motionListFile(const LyN::BigFile::Library& library, u32 mtnKey);

// --motion-level: the level's MOTION components made as the level's entities (each in world 0 at
// its object's matrix): per body its object, kind, mass, transform and shapes' groups
void motionListLevel(const LyN::BigFile::Library& library, const std::vector<LyN::K3D::SceneMotionObject>& objects,
                     const std::string& filter);

// ZOMBI --headless --motion: each MOTION body of the world's run-time objects (`filter`: those whose
// object's name contains it), one line each: its object, index, kind, move state, the first
// shape's group, its position, and for a bone-linked body the largest difference between its
// matrix and its bone's world matrix (skeleton[bone] × object, SKL_GlobalGet); its move mode (m),
// "asleep", its contact reports this frame (c); `only`: just those objects
void motionRows(const LyN::BigFile::Library& library, const LyN::World::Objects& objects, u32 frame, f32 time,
                const std::string& filter, const std::vector<const LyN::Objects::GameObject*>* only = nullptr);

// ZOMBI --headless --motion-support: each dynamic MOTION body of the world's run-time objects (rigid,
// not keyframed, not a zone; `filter` as --motion's), one line each: its object, index, whether
// it's asleep, its box's bottom and the gap under it to what the library's rays meet (five rays
// down from just above its box's bottom: the centre and the corners drawn in by a tenth; the
// smallest gap, the object it meets), "FLOAT" when the gap passes 2 cm: what a prop resting on
// nothing shows; with nothing below, a ray from above its box's top at its centre: a surface met
// inside the box gives the (negative) gap to it and "SUNK", a body sunk into what should hold it
void motionSupport(const LyN::BigFile::Library& library, const LyN::World::Objects& objects, u32 frame, f32 time,
                   const std::string& filter);

}  // namespace Host::Tools
