#pragma once

namespace LyN::BigFile {
class Library;
}

namespace Host::Tools {

// zd_physics --cob-census: every .coi in the archives, the modifier header's flags counted (0x20000,
// the moving-ground parenting of docs/formats/physics.md 2.4 and 8; the applied and sector bits) and
// the files' types. Returns the exit code.
int cobCensus(const LyN::BigFile::Library& library);

}  // namespace Host::Tools
