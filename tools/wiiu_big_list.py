#!/usr/bin/env python3
"""List and extract the Wii U (Cafe) BIG archives: `BinCafe/*.lin.bfz` of the ZombiU demo and release.

The Wii U archives are the same container as the PC's (see tools/zombi/bfz.py for the layout: magic
"ABE\\0", a 0x270-byte header, a file table, a name table, a folder table and a chunk table, each chunk an
LZO1X block).  What was found by reading the demo's archives:

  * the **container is little-endian**, like the PC's (the header is byte for byte the PC's layout), only
    the header's three version words differ (PC 5, 7, 3; Wii U 5, 5, 0xA);
  * the chunk size is 0x80000 on both;
  * the **resources inside are the PC's byte order too** (floats `00 00 80 3F`), with two exceptions seen:
    `.oli` localisation text is UTF-16 big-endian, and the `.reflx` trees have no `KUHC` header (the nodes
    follow the 32-byte resource header).  The exe and gamecode swap on load.  This tool hands out the bytes
    unchanged.
  * one row of `Gen_Common` is left filled with 0xFA (key 0xFAFAFAFA): not a resource, skipped.

No third-party packages: a small LZO1X decompressor is included (the PC tools use dissect.util for the
same job).

  wiiu_big_list.py list ARCHIVE...            one line per resource: index, key, size, name
  wiiu_big_list.py summary DIR                one line per archive (files, chunks, bytes, version words)
  wiiu_big_list.py census DIR [--tsv OUT]     every resource of every archive: archive, key, size, name
  wiiu_big_list.py extract ARCHIVE KEY OUT    one resource by key (hex) to a file
  wiiu_big_list.py strings ARCHIVE KEY        the printable strings of one resource

It reads PC archives too (the layout is the same), which is how the demo, release and PC censuses are
compared.  Read-only on the archives; nothing is written but what is asked for.
"""

import argparse
import struct
import sys
from pathlib import Path

MAGIC = b"ABE\0"
HEADER_SIZE = 0x270
UNUSED_ROW = 0xF8F8F8F8


def lzo1x_decompress(src, out_size):
    """LZO1X-decompress `src` into at most out_size bytes (the state machine of minilzo's lzo1x_decompress)."""
    out = bytearray()
    ip = 0
    state = 0  # literals that trailed the last match (1..3), 4 after a long literal run, 0 after a match with none
    if src[0] > 17:
        t = src[0] - 17
        ip = 1
        out += src[ip:ip + t]
        ip += t
        state = t if t < 4 else 4
    while True:
        t = src[ip]
        ip += 1
        if t < 16:
            if state == 0:
                if t == 0:
                    while src[ip] == 0:
                        t += 255
                        ip += 1
                    t += 15 + src[ip]
                    ip += 1
                t += 3
                out += src[ip:ip + t]
                ip += t
                state = 4
                continue
            nxt = t & 3
            if state != 4:
                m_pos = len(out) - 1 - (t >> 2) - (src[ip] << 2)
                length = 2
            else:
                m_pos = len(out) - 0x801 - (t >> 2) - (src[ip] << 2)
                length = 3
            ip += 1
        elif t >= 64:
            nxt = t & 3
            m_pos = len(out) - 1 - ((t >> 2) & 7) - (src[ip] << 3)
            ip += 1
            length = (t >> 5) + 1
        elif t >= 32:
            length = t & 31
            if length == 0:
                while src[ip] == 0:
                    length += 255
                    ip += 1
                length += 31 + src[ip]
                ip += 1
            v = src[ip] | (src[ip + 1] << 8)
            ip += 2
            m_pos = len(out) - 1 - (v >> 2)
            nxt = v & 3
            length += 2
        else:
            length = t & 7
            base = len(out) - ((t & 8) << 11)
            if length == 0:
                while src[ip] == 0:
                    length += 255
                    ip += 1
                length += 7 + src[ip]
                ip += 1
            v = src[ip] | (src[ip + 1] << 8)
            ip += 2
            m_pos = base - (v >> 2)
            nxt = v & 3
            if m_pos == len(out):
                break  # end of stream
            m_pos -= 0x4000
            length += 2
        if m_pos < 0:
            raise ValueError("lzo: match before the start of the output")
        dist = len(out) - m_pos
        if dist >= length:
            out += out[m_pos:m_pos + length]
        else:
            for i in range(length):
                out.append(out[m_pos + i])
        out += src[ip:ip + nxt]
        ip += nxt
        state = nxt
    return bytes(out[:out_size])


class BigError(Exception):
    pass


class Chunk:
    __slots__ = ("unpacked", "file_offset", "checksum", "size", "packed")

    def __init__(self, unpacked, file_offset, checksum, size, packed):
        self.unpacked, self.file_offset, self.checksum, self.size, self.packed = unpacked, file_offset, checksum, size, packed


class Entry:
    __slots__ = ("index", "key", "name", "offset", "size", "flags")

    def __init__(self, index, key, name, offset, size, flags):
        self.index, self.key, self.name, self.offset, self.size, self.flags = index, key, name, offset, size, flags


class Archive:
    """One BinCafe archive (the PC layout, little-endian container, LZO1X chunks)."""

    def __init__(self, path):
        self.path = Path(path)
        with open(self.path, "rb") as f:
            h = f.read(HEADER_SIZE)
            if h[:4] != MAGIC:
                raise BigError("%s: bad magic %r" % (self.path.name, h[:4]))
            self.version = struct.unpack_from("<III", h, 4)
            self.chunk_size = struct.unpack_from("<I", h, 0x10)[0]
            self.blocks = struct.unpack_from("<I", h, 0x20)[0]
            files_off, folders_off, chunks_off = struct.unpack_from("<QQQ", h, 0x28)
            self.n_files, self.n_folders = struct.unpack_from("<II", h, 0x40)
            self.n_chunks = struct.unpack_from("<I", h, 0x54)[0]
            self.config_key = struct.unpack_from("<I", h, 0x68)[0]
            f.seek(files_off)
            count = struct.unpack("<I", f.read(16)[:4])[0]
            if count != self.n_files:
                raise BigError("%s: file count mismatch" % self.path.name)
            table = f.read(24 * count)
            names = f.read(0x60 * count)
            rows = []
            block_off = chunks_off
            for _ in range(self.blocks):
                f.seek(block_off)
                n, _pad, nxt = struct.unpack("<IIQ", f.read(16))
                data = f.read(32 * n)
                use = min(n, max(0, self.n_chunks - len(rows)))
                rows += [data[32 * i:32 * (i + 1)] for i in range(use)]
                block_off = nxt
        self.entries = []
        self.unused = 0
        for i in range(count):
            off, size, key, _ = struct.unpack_from("<QQII", table, 24 * i)
            raw = names[0x60 * i:0x60 * (i + 1)]
            name = raw[:0x40].split(b"\0")[0].decode("latin1")
            flags = struct.unpack_from("<Q", raw, 0x50)[0]
            if key == 0xFAFAFAFA:  # a row the writer left filled with 0xFA (Gen_Common has one): not a resource
                self.unused += 1
                continue
            self.entries.append(Entry(i, key, name, off, size, flags))
        self.chunks = []
        for r in rows:
            u, fo, ck, sz, pk = struct.unpack("<QQQII", r)
            if sz != UNUSED_ROW:
                self.chunks.append(Chunk(u, fo, ck, sz, pk))
        self.chunks.sort(key=lambda c: c.unpacked)
        self._cache = {}

    def get(self, key):
        for e in self.entries:
            if e.key == key:
                return e
        return None

    def _chunk(self, c):
        data = self._cache.get(c.unpacked)
        if data is None:
            with open(self.path, "rb") as f:
                f.seek(c.file_offset)
                packed = f.read(c.packed)
            if c.packed == c.size:
                data = packed  # stored
            else:
                data = lzo1x_decompress(packed, c.size)
            if len(data) != c.size:
                raise BigError("%s: chunk %#x unpacked to %#x, expected %#x" % (self.path.name, c.file_offset, len(data), c.size))
            if len(self._cache) > 6:
                self._cache.clear()
            self._cache[c.unpacked] = data
        return data

    def read(self, e):
        start, end = e.offset, e.offset + e.size
        out = bytearray()
        pos = start
        for c in self.chunks:
            c0, c1 = c.unpacked, c.unpacked + c.size
            if c1 <= pos or c0 >= end:
                continue
            if c0 > pos:
                break
            d = self._chunk(c)
            out += d[pos - c0:min(end, c1) - c0]
            pos = min(end, c1)
            if pos == end:
                break
        if pos != end:
            raise BigError("%s: %s bytes %#x..%#x are not mapped by the chunk table" % (self.path.name, e.name, pos, end))
        return bytes(out)


def printable_strings(data, minlen=4):
    out, cur = [], bytearray()
    for b in data:
        if 32 <= b < 127:
            cur.append(b)
        else:
            if len(cur) >= minlen:
                out.append(cur.decode("ascii"))
            cur = bytearray()
    if len(cur) >= minlen:
        out.append(cur.decode("ascii"))
    return out


def cmd_list(args):
    for p in args.archive:
        a = Archive(p)
        print("# %s: %d files, %d chunks" % (a.path.name, len(a.entries), len(a.chunks)))
        for e in a.entries:
            print("%5d  %08X  %10d  %s" % (e.index, e.key, e.size, e.name))


def cmd_summary(args):
    tot_files = tot_size = 0
    for p in sorted(Path(args.dir).glob("*.bfz")):
        a = Archive(p)
        size = sum(e.size for e in a.entries)
        tot_files += len(a.entries)
        tot_size += size
        print("%-32s files %6d  chunks %6d  bytes %12d  version %s" % (a.path.name, len(a.entries), len(a.chunks), size, a.version))
    print("total: files %d, bytes %d" % (tot_files, tot_size))


def cmd_census(args):
    out = open(args.tsv, "w") if args.tsv else sys.stdout
    for p in sorted(Path(args.dir).glob("*.bfz")):
        a = Archive(p)
        for e in a.entries:
            out.write("%s\t%08X\t%d\t%s\n" % (a.path.name, e.key, e.size, e.name))


def cmd_extract(args):
    a = Archive(args.archive)
    e = a.get(int(args.key, 16))
    if e is None:
        sys.exit("no such key")
    Path(args.out).write_bytes(a.read(e))


def cmd_strings(args):
    a = Archive(args.archive)
    e = a.get(int(args.key, 16))
    if e is None:
        sys.exit("no such key")
    for s in printable_strings(a.read(e)):
        print(s)


def main():
    import signal
    signal.signal(signal.SIGPIPE, signal.SIG_DFL)
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    sub = ap.add_subparsers(dest="cmd", required=True)
    p = sub.add_parser("list"); p.add_argument("archive", nargs="+"); p.set_defaults(fn=cmd_list)
    p = sub.add_parser("summary"); p.add_argument("dir"); p.set_defaults(fn=cmd_summary)
    p = sub.add_parser("census"); p.add_argument("dir"); p.add_argument("--tsv"); p.set_defaults(fn=cmd_census)
    p = sub.add_parser("extract"); p.add_argument("archive"); p.add_argument("key"); p.add_argument("out"); p.set_defaults(fn=cmd_extract)
    p = sub.add_parser("strings"); p.add_argument("archive"); p.add_argument("key"); p.set_defaults(fn=cmd_strings)
    args = ap.parse_args()
    args.fn(args)


if __name__ == "__main__":
    main()
