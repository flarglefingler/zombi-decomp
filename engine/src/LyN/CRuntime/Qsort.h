#pragma once

#include <cstddef>

// The C runtime's qsort as the exe imports it (MSVCR110.dll, IAT 0xC5E464). MOTION's library sorts
// with it where the order of equal keys matters: the islands by their row count (0x8902F0 with
// 0x88F390), a mesh pair's contacts by their patch (0x909270), the narrowphase's new pair records
// (0x88CDB0). The algorithm isn't stable, so a port must repeat it exactly: a median-of-three
// quicksort with an explicit stack, partitions of at most 8 elements finished by a selection sort
// that moves the largest to the end (docs/formats/motion_library.md 7). [I] The DLL isn't among the
// game's files: this is the VS2012 CRT's published algorithm, not checked against the DLL's bytes
// (docs/deviations.md).
namespace LyN::CRuntime {

void qsort(void* base, size_t num, size_t width, int (*compare)(const void*, const void*));

}  // namespace LyN::CRuntime
