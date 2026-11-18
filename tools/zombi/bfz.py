"""Reader for LyN .bfz archives (magic "ABE").

Layout (all little-endian). Fields marked "pad" are always 0x7F7F7F7F.

  Header, 0x270 bytes
    0x00 char[4]  "ABE\\0"
    0x04 u32      5          (version?)
    0x08 u32      the chunks' codec (7 on PC; FUN_00C17A00 -> FUN_00C19290, switched on in FUN_00C18D20):
                  1 stored, 2 bitwise NOT, 4 to 7 LZO1X, 8 LZMA (5 property bytes, then the raw stream);
                  16 is ours: the data optimiser's FLAC sound chunks (zd_pack's compact profile, which this
                  reader does not decode)
    0x0C u32      3
    0x10 u32      chunk size (0x80000)
    0x14 u32      3
    0x18 u32      file table blocks (1)
    0x1C u32      folder table blocks (1)
    0x20 u32      chunk table blocks: 1, or 2 in 18 archives (see "Chunk table blocks" below)
    0x24 u32      pad
    0x28 u64      file table offset
    0x30 u64      folder table offset
    0x38 u64      chunk table offset
    0x40 u32      file count
    0x44 u32      folder count
    0x48 u32      chunk table capacity (number of rows, including unused ones)
    0x4C u32      file count (again)
    0x50 u32      folder count (again)
    0x54 u32      chunk count (over every block)
    0x58 u32[4]   0xFFFFFFFF
    0x68 u32      0xE11B27E3 in every archive
    0x6C ...      zero

  File table:   u32 count, pad, u64 -1,
                then per file {u64 offset, u64 size, u32 key, pad}
  Name table:   right after the file table, per file
                {char[0x40] name, u64 size, u64 0, u64 flags (0x80), u32 prev index (-1 for the first), pad}
  Folder table: u32 count, pad, u64 -1,
                then per folder {char[0x40] name ("Root"), ..., u32 last file index, ...}
  Chunk table:  blocks of {u32 rows, pad, u64 the next block's offset (-1 after the last)},
                then per row {u64 unpacked offset, u64 file offset, u64 checksum, u32 size, u32 packed size}.
                Unused rows are filled with 0xF8. Each chunk is a raw LZO1X block (or of the codec at 0x08).

Offsets in the file table live in an "unpacked" address space. The region before the
first chunk is the header and tables, stored uncompressed. File data lives in chunks.

The key is the real identity of a file. Names are not unique: localized voice lines,
for example, share a name and differ by key. Always resolve references by key.

Chunk table blocks (the exe's 0xC1BCE0): header 0x20 blocks are chained from 0x38 by each
block's next offset; rows are taken from each block until the chunk count (0x54) is reached.
18 archives have two blocks, the second mapping the files the first doesn't (the .nav of four
mission worlds among them). A read the chunks don't cover raises BfzUnmappedError (none in the
shipped data).
"""

import lzma
import struct
from dataclasses import dataclass
from functools import lru_cache
from pathlib import Path

from dissect.util.compression import lzo

MAGIC = b"ABE\0"
HEADER_SIZE = 0x270
UNUSED_ROW = 0xF8F8F8F8
CODEC_STORED = 1
CODEC_NOT = 2
CODEC_LZO = (4, 5, 6, 7)
CODEC_LZMA = 8
CODEC_FLAC_SOUND = 16  # ours (zd_pack's compact profile)


class BfzError(Exception):
    pass


class BfzUnmappedError(BfzError):
    pass


@dataclass(frozen=True)
class BfzEntry:
    index: int
    key: int
    name: str
    offset: int
    size: int
    flags: int

    @property
    def key_hex(self):
        return f"{self.key:08X}"


@dataclass(frozen=True)
class BfzChunk:
    unpacked_offset: int
    file_offset: int
    checksum: int
    size: int
    packed_size: int


class BfzArchive:
    def __init__(self, path):
        self.path = Path(path)
        with open(self.path, "rb") as f:
            header = f.read(HEADER_SIZE)
            if header[:4] != MAGIC:
                raise BfzError(f"{self.path.name}: bad magic {header[:4]!r}")
            self.codec = struct.unpack_from("<I", header, 0x08)[0]
            self.chunk_size = struct.unpack_from("<I", header, 0x10)[0]
            self.layout_type = struct.unpack_from("<I", header, 0x20)[0]
            files_off, _folders_off, chunks_off = struct.unpack_from("<QQQ", header, 0x28)
            n_files = struct.unpack_from("<I", header, 0x40)[0]

            f.seek(files_off)
            count = struct.unpack("<I", f.read(16)[:4])[0]
            if count != n_files:
                raise BfzError(f"{self.path.name}: file count mismatch {count} != {n_files}")
            table = f.read(24 * n_files)
            names = f.read(0x60 * n_files)

            # The chunk table's blocks (0xC1BCE0): rows are taken until the chunk count is reached.
            blocks, = struct.unpack_from("<I", header, 0x20)
            chunk_count, = struct.unpack_from("<I", header, 0x54)
            chunk_rows = []
            block_off = chunks_off
            for _ in range(blocks):
                f.seek(block_off)
                rows, _pad, next_off = struct.unpack("<IIQ", f.read(16))
                table_rows = f.read(32 * rows)
                use = min(rows, max(0, chunk_count - len(chunk_rows)))
                chunk_rows += [table_rows[32 * i : 32 * (i + 1)] for i in range(use)]
                block_off = next_off

        self.entries = []
        for i in range(n_files):
            offset, size, key, _pad = struct.unpack_from("<QQII", table, 24 * i)
            raw = names[0x60 * i : 0x60 * (i + 1)]
            name = raw[:0x40].split(b"\0")[0].decode("latin1")
            flags = struct.unpack_from("<Q", raw, 0x50)[0]
            self.entries.append(BfzEntry(i, key, name, offset, size, flags))

        self.chunks = []
        for raw_row in chunk_rows:
            row = struct.unpack("<QQQII", raw_row)
            if row[3] == UNUSED_ROW:
                continue
            self.chunks.append(BfzChunk(*row))
        self.chunks.sort(key=lambda c: c.unpacked_offset)

        self._by_key = {e.key: e for e in self.entries}
        self._read_chunk = lru_cache(maxsize=8)(self._read_chunk_uncached)

    def __repr__(self):
        return f"<BfzArchive {self.path.name}: {len(self.entries)} files, {len(self.chunks)} chunks>"

    def get(self, key):
        return self._by_key.get(key)

    def find(self, name):
        """All entries with this name (there can be several, with different keys)."""
        lowered = name.lower()
        return [e for e in self.entries if e.name.lower() == lowered]

    def read(self, entry):
        start, end = entry.offset, entry.offset + entry.size
        out = bytearray()
        pos = start
        for chunk in self.chunks:
            c_start = chunk.unpacked_offset
            c_end = c_start + chunk.size
            if c_end <= pos or c_start >= end:
                continue
            if c_start > pos:
                break
            data = self._read_chunk(chunk)
            out += data[pos - c_start : min(end, c_end) - c_start]
            pos = min(end, c_end)
            if pos == end:
                break
        if pos != end:
            raise BfzUnmappedError(
                f"{self.path.name}: {entry.name} ({entry.key_hex}) bytes {pos:#x}..{end:#x} "
                f"not mapped by the chunk table (layout type {self.layout_type})"
            )
        return bytes(out)

    def _read_chunk_uncached(self, chunk):
        with open(self.path, "rb") as f:
            f.seek(chunk.file_offset)
            packed = f.read(chunk.packed_size)
        data = self._decode(packed, chunk.size)
        if len(data) != chunk.size:
            raise BfzError(f"{self.path.name}: chunk at {chunk.file_offset:#x} decompressed to {len(data):#x}, expected {chunk.size:#x}")
        return data


    def _decode(self, packed, size):
        if self.codec in CODEC_LZO:
            return lzo.decompress(packed, False, size)
        if self.codec == CODEC_STORED:
            return packed
        if self.codec == CODEC_NOT:
            return bytes(~b & 0xFF for b in packed)
        if self.codec == CODEC_LZMA:
            # The LZMA SDK's properties: one byte of lc/lp/pb, the dictionary size; the stream has no end marker
            d = packed[0]
            props = {"id": lzma.FILTER_LZMA1, "lc": d % 9, "lp": (d // 9) % 5, "pb": d // 45,
                     "dict_size": struct.unpack_from("<I", packed, 1)[0]}
            return lzma.LZMADecompressor(lzma.FORMAT_RAW, filters=[props]).decompress(packed[5:], max_length=size)
        if self.codec == CODEC_FLAC_SOUND:
            raise BfzError(f"{self.path.name}: FLAC sound chunks (zd_pack's compact profile) need zd_pack's reader")
        raise BfzError(f"{self.path.name}: unknown chunk codec {self.codec}")


class BfzLibrary:
    """All archives in a Data directory, indexed by key."""

    def __init__(self, data_dir):
        self.data_dir = Path(data_dir)
        self.archives = [BfzArchive(p) for p in sorted(self.data_dir.glob("*.bfz"))]
        self._by_key = {}
        for archive in self.archives:
            for entry in archive.entries:
                self._by_key.setdefault(entry.key, []).append((archive, entry))

    def locate(self, key):
        """Every (archive, entry) holding this key. Usually one, sometimes the same file packed into several archives."""
        return self._by_key.get(key, [])

    def read(self, key):
        hits = self.locate(key)
        if not hits:
            raise KeyError(f"{key:08X}")
        archive, entry = hits[0]
        return archive.read(entry)
