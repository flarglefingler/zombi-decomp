#pragma once

namespace LyN::BigFile {
class Library;
}

namespace Host::Tools {
// zd_physics <Data> --motion-ignore-census: which shipped bodies reach 0x726080 (the .mtn flag 0x800:
// a body that leaves keyframed or switches its collision on ignores the bodies its box overlaps) and
// which shapes its box query can find (docs/formats/motion.md 3, The ignored overlaps).
int motionIgnoreCensus(const LyN::BigFile::Library& lib);
}  // namespace Host::Tools
