#pragma once

#include "BigFile/Archive.h"

// WorldChecks (header): see the parts below.
// Folded together in wave 6b from the files below (docs/after-finishing/target-structure.csv); each part keeps its
// own comments, addresses and markers:
//   world_natives_check.h         (no class of its own)
//   item_spans_check.h            (no class of its own)
//   save_stream_check.h           (no class of its own)
//   str_timed_check.h             (no class of its own)

namespace Host::Tools {

// zd_dump --check-world-natives: small engine-side facts traced from the exe that need no level
// (docs/open-traces/a-physics-world.md, Round 3): the DialogSDK's language table (0x6A1A60) and the
// collision face normals snapped in place at their first test (0x7BA650)
int worldNativesCheck(const LyN::BigFile::Library& lib);

// zd_dump --check-item-spans: the spans the shipped actions' items play (act::Item::range, 0x8368F0): every
// item plays its track list from 0 to its duration but the ones whose byte +0x10 names a signal of list 60000
// (docs/formats/census.md 3): in the shipped data one, the door punch's. Lists those and fails when the span is
// not that signal's.
int itemSpansCheck(const LyN::BigFile::Library& lib);

}  // namespace Host::Tools

namespace Host::Tools {
int saveStreamCheck();
}

namespace Host::Tools {
int strTimedCheck();
}
