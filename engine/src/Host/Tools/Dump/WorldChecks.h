#pragma once

#include "BigFile/Archive.h"

// WorldChecks (header): the four self checks of zd_dump that test engine facts traced from the exe
// (the language table and collision normals, the actions' item spans, the save stream's reflection
// rules, the STR store's timed entries). Each is one function that prints "ok" / "FAIL" lines and
// returns the tool's exit code.
// Was: world_natives_check.h, item_spans_check.h, save_stream_check.h, str_timed_check.h.

namespace Host::Tools {

// zd_dump --check-world-natives: small engine-side facts traced from the exe that need no level
// (docs/open-traces/a-physics-world.md, Round 3): the DialogSDK's language table (0x6A1A60) and the
// collision face normals snapped in place at their first test (0x7BA650)
int worldNativesCheck(const LyN::BigFile::Library& library);

// zd_dump --check-item-spans: the spans the shipped actions' items play (act::Item::range, 0x8368F0): every
// item plays its track list from 0 to its duration but the ones whose byte +0x10 names a signal of list 60000
// (docs/formats/census.md 3): in the shipped data one, the door punch's. Lists those and fails when the span is
// not that signal's.
int itemSpansCheck(const LyN::BigFile::Library& library);

// zd_dump --check-save-stream: the profile save's reflection stream rules (0xBB2200 fixed arrays, 0xBB2570
// vectors, the UTF-16 terminator, truncation) on synthetic records that need no game data
int saveStreamCheck();

// zd_dump --check-str-timed: the STR store's timed entries (0x517C30, 0x4AAF70, 0x4AA9A0) and the handle
// STR_DisplayViewport_W (0x6758F0) returns
int strTimedCheck();

}  // namespace Host::Tools
