#pragma once

#include <string>
#include <vector>

#include "BigFile/Archive.h"

// PrefetchCheck (header): zd_dump's check of the loader's prefetch walk (LyN/World/Prefetch.h).
// Was: nothing (new).

namespace Host::Tools {

// zd_dump --check-prefetch STATE...: for each level state (a .wog name), the groups of its tree sorted by slot, the
// walk of the idle step with every unit done at once (the groups fetched in the set's order, each group's worlds
// loaded and initialised one by one, the worlds the state itself loads left alone), then the same walk interrupted by
// a request half way (the group in flight stays with the carried ones, the worlds loaded stay) and the commit that
// keeps what the new tree and the caches name. Prints "ok" / "FAIL" lines and the walk, which the regression run
// compares; returns the tool's exit code.
int prefetchCheck(const LyN::BigFile::Library& library, const std::vector<std::string>& states);

}  // namespace Host::Tools
