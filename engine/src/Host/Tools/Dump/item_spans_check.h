#pragma once

#include "BigFile/Archive.h"

namespace Host::Tools {

// zd_dump --check-item-spans: the spans the shipped actions' items play (act::Item::range, 0x8368F0): every
// item plays its track list from 0 to its duration but the ones whose byte +0x10 names a signal of list 60000
// (docs/formats/census.md 3): in the shipped data one, the door punch's. Lists those and fails when the span is
// not that signal's.
int itemSpansCheck(const LyN::BigFile::Library& lib);

}  // namespace Host::Tools
