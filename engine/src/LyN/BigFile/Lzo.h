#pragma once

#include "Gear/Core/Types.h"

namespace LyN::BigFile {

// Decompresses one raw LZO1X block (no header), as stored in .bfz chunks.
// Every read and write is bounds-checked. Returns the number of bytes written,
// or -1 if the input is malformed or doesn't fit in `out`.
long lzo1xDecompress(const u8* in, size_t inSize, u8* out, size_t outCapacity);

}  // namespace LyN::BigFile
