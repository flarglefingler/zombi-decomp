#pragma once

namespace LyN::BigFile {
class Library;
}

namespace Host::Tools {

// zd_physics --motion-census: the shapes of every .mtn that matter to the pairs without contacts
// (docs/formats/motion_library.md 8.4, deviations T53) and to the CCD pass (7, T54): the moving
// sphere and capsule shapes, the shapes with the entry flag 0x10, and the classes of round shapes
// (body kind, type, group, rules) that the broadphase's filter lets meet. Returns the exit code.
int motionCensus(const LyN::BigFile::Library& library);

}  // namespace Host::Tools
