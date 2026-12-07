#pragma once

// FontData (header): the overlay's font as bytes in the program, DejaVu Sans Mono, unmodified (its licence is in
// THIRD_PARTY_NOTICES.md). The array is written at build time from the pinned release's file by EmbedFont.cmake
// (FreeType.cmake) into the build folder. Ours, not the original's.

namespace Host::Overlay {

extern const unsigned char kFontData[];
extern const unsigned long long kFontDataSize;

}  // namespace Host::Overlay
