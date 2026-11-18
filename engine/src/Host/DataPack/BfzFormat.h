#pragma once

#include "Gear/Types.h"

// The retail .bfz container, as the .bfz writer writes it (data-optimiser.md 13.2). The layout is the one
// LyN::BigFile::Archive and tools/zombi/bfz.py read; the field values are the retail archives' own (every PC archive
// has them), and the codec types are the exe's:
//   header (0x270 bytes)   magic "ABE\0", the words 5, the codec type, 3, the chunk size 0x80000, 3, 1, 1, 1 (one file
//                          table, one folder table, one chunk table block), padding, the three tables' offsets, the
//                          file count, the folder count, the chunk table's capacity, the two counts again, the chunk
//                          count, four -1 words and the constant 0xE11B27E3; the rest zero
//   file table             u32 count, padding, u64 -1, then per file {u64 offset, u64 size, u32 key, padding}, the
//                          offsets ascending (a content held by several keys: the same offset, ours)
//   name table             per file 0x60 bytes: the name (NUL, 0x7F up to byte 0x3E, then 0), u64 size, u64 0,
//                          u64 flags 0x80, u32 the previous file's index (-1 for the first), padding
//   folder table           u32 1, padding, u64 -1, then one 0x60-byte folder "Root": u64 -1, u32 -1, u32 the last file's
//                          index, u32 0x10, u32 the chunk table's capacity, padding, -1
//   chunk table            one block: u32 rows (the capacity, (3 * chunks - 1) / 2 as retail has it), padding, u64 -1;
//                          per row {u64 unpacked offset, u64 file offset, u64 checksum, u32 size, u32 packed size},
//                          the unused rows 0xF8
//   chunks                 from the end of the chunk table on, in both address spaces: the unpacked space is the files'
//                          bytes back to back, cut every 0x80000 bytes
// The codec type is the header word at +0x08 (FUN_00C17D80 -> FUN_00C17A00 -> FUN_00C19290 stores it as the decoder's
// type, which FUN_00C18D20 switches on): 1 stored, 2 bitwise NOT, 4 to 7 LZO1X (retail PC 7, Wii U 5), 8 LZMA. The exe
// keeps one decoder per I/O pool and the first archive opened sets its pool's type, so the exe needs one codec per
// archive class; the compact profile's mixed classes are for our reader only.
// The chunk checksum (the exe copies it and never compares it; the retail values are no CRC-32 or Adler-32 of either
// side) is ours: the XXH64 of the chunk's unpacked bytes.
// Ours: the writer; the layout is LyN's.

namespace Host::DataPack {

constexpr u32 kBfzMagic = 0x00454241;  // "ABE\0"
constexpr size_t kBfzHeaderBytes = 0x270;
constexpr u32 kBfzChunkBytes = 0x80000;
constexpr size_t kBfzTableHeaderBytes = 16;
constexpr size_t kBfzFileRowBytes = 24;
constexpr size_t kBfzNameSlotBytes = 0x60;
constexpr size_t kBfzNameBytes = 0x40;
constexpr size_t kBfzChunkRowBytes = 32;
constexpr u32 kBfzPadding = 0x7F7F7F7F;
constexpr u8 kBfzPaddingByte = 0x7F;
constexpr u8 kBfzUnusedRowByte = 0xF8;
constexpr u32 kBfzHeaderConstant = 0xE11B27E3;
constexpr u64 kBfzNameFlags = 0x80;
constexpr u32 kBfzFolderFlags = 0x10;

// The header's fields (LyN/BigFile/Archive.cpp reads the same offsets)
constexpr size_t kBfzVersionOffset = 0x04;
constexpr size_t kBfzTypeOffset = 0x08;
constexpr size_t kBfzChunkSizeOffset = 0x10;
constexpr size_t kBfzFilesOffset = 0x28;
constexpr size_t kBfzFoldersOffset = 0x30;
constexpr size_t kBfzChunksOffset = 0x38;
constexpr size_t kBfzFileCountOffset = 0x40;
constexpr size_t kBfzChunkCapacityOffset = 0x48;
constexpr size_t kBfzChunkBlocksOffset = 0x20;
constexpr size_t kBfzChunkCountOffset = 0x54;

// The codec of an archive's chunks (header +0x08)
enum class BfzType : u32 {
    Stored = 1,
    Not = 2,
    Lzo = 7,   // the PC archives' type (4 to 7 all decode as LZO1X)
    Lzma = 8,
    FlacSound = 16,  // ours, outside the exe's 1 to 8: a chunk of sound archive, its PCM as FLAC (BfzSoundChunk.h)
};

const char* bfzTypeName(BfzType type);

// The chunk table's capacity for this many chunks, as the retail archives size it
constexpr u32 bfzChunkCapacity(u32 chunks) { return chunks == 0 ? 1 : (3 * chunks - 1) / 2; }

}  // namespace Host::DataPack
