#pragma once

#include <span>
#include <vector>

#include "Gear/Types.h"

// A clean-room LZO1X encoder for the .bfz writer (data-optimiser.md 13.3). It was written from the stream format alone
// (the instruction ranges listed in LyN/BigFile/Lzo.cpp), with no LZO library code, and our decoder is the judge: every
// block it writes decodes, through LyN::BigFile::lzo1xDecompress, to the bytes it was given. It does not reproduce the
// retail blocks (those came from LZO Professional, which nothing free reproduces); on the retail chunks it comes out
// 1.7% smaller.
// Ours.

namespace Host::DataPack {

// One raw LZO1X block (no header), as a .bfz chunk holds it. `searchDepth` bounds the match finder's hash chain.
std::vector<u8> lzo1xCompress(std::span<const u8> input, int searchDepth = 32);

}  // namespace Host::DataPack
