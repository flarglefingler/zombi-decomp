#pragma once

#include "BigFile/Archive.h"

namespace Host::Tools {

// zd_dump --check-world-natives: small engine-side facts traced from the exe that need no level
// (docs/open-traces/a-physics-world.md, Round 3): the DialogSDK's language table (0x6A1A60) and the
// collision face normals snapped in place at their first test (0x7BA650)
int worldNativesCheck(const LyN::BigFile::Library& lib);

}  // namespace Host::Tools
