#pragma once

#include "Gear/Types.h"

namespace LyN::BigFile {

// Was: lzo.h (the implementation is Lzo.cpp).
// Decompresses one raw LZO1X block (no header), as stored in .bfz chunks.
// Every read and write is bounds-checked. Returns the number of bytes written,
// or -1 if the input is malformed or doesn't fit in `output`.
long lzo1xDecompress(const u8* input, size_t inputSize, u8* output, size_t outputCapacity);

}  // namespace LyN::BigFile
