#!/usr/bin/env python3
"""Turn a Wii U RPX / RPL (Cafe OS executable / library) into a plain big-endian PowerPC ELF.

An RPX/RPL is an ELF32 big-endian PPC file (e_ident[EI_OSABI] = 0xCA, e_type 0xFE01) whose sections
are mostly zlib-compressed: a section header flag SHF_RPL_ZLIB (0x08000000) says the data starts with
a 4-byte big-endian uncompressed size followed by a zlib stream.  There are four extra section types:

    0x80000001 SHT_RPL_EXPORTS   exported symbols (a count, a CRC, then {name offset, address} pairs)
    0x80000002 SHT_RPL_IMPORTS   one per imported library (.fimport_coreinit, .dimport_gx2 ...)
    0x80000003 SHT_RPL_CRCS      a CRC32 per section (dropped here)
    0x80000004 SHT_RPL_FILEINFO  the build information (kept as a plain section: the build's strings)

The output has the same section layout and addresses (the sections define the loadable image: the
file has no program headers), every section decompressed, the Cafe-only types turned into plain
ones, and e_type = ET_EXEC with a SYSV ABI byte, so Ghidra / objdump / llvm-objdump read it.

Usage:
    tools/wiiu_rpx_to_elf.py IN.rpx OUT.elf          write the plain ELF
    tools/wiiu_rpx_to_elf.py IN.rpx --list           print the sections
    tools/wiiu_rpx_to_elf.py IN.rpx --symbols        print the exports and imports
    tools/wiiu_rpx_to_elf.py IN.rpx --funclist F     write "ADDRESS SIZE TYPE" for every symbol of an
                                                     executable section (type 2 = function), for Ghidra's
                                                     tools/ghidra/WiiuCreateFunctions.java
    tools/wiiu_rpx_to_elf.py IN.rpx --names F        write "ADDRESS SIZE NAME" for the symbols that kept
                                                     a name (the __vtbl__ tables, the libc's)

The binaries keep their whole symbol table (about 52,000 functions with their sizes in each) but only a few
hundred names: the vtables ("__vtbl__Q2_3mem18AllocatorInterface", Green Hills mangling) and libc / curl.

Reads only; the inputs are the user's own game files and are never copied into the repository.
"""

import argparse
import struct
import sys
import zlib

SHF_RPL_ZLIB = 0x08000000
SHF_ALLOC = 0x2
SHT_NULL, SHT_PROGBITS, SHT_SYMTAB, SHT_STRTAB, SHT_RELA, SHT_NOBITS = 0, 1, 2, 3, 4, 8
SHT_RPL_EXPORTS, SHT_RPL_IMPORTS, SHT_RPL_CRCS, SHT_RPL_FILEINFO = 0x80000001, 0x80000002, 0x80000003, 0x80000004


class Section:
    def __init__(self, index, raw_header, file_bytes):
        (self.name_off, self.type, self.flags, self.addr, self.offset, self.size,
         self.link, self.info, self.align, self.entsize) = struct.unpack(">IIIIIIIIII", raw_header)
        self.index = index
        self.name = ""
        self.data = b""
        self.compressed = bool(self.flags & SHF_RPL_ZLIB)
        if self.type == SHT_NOBITS or self.type == SHT_NULL:
            return
        raw = file_bytes[self.offset:self.offset + self.size]
        if self.compressed:
            (want,) = struct.unpack(">I", raw[:4])
            self.data = zlib.decompress(raw[4:])
            if len(self.data) != want:
                raise ValueError("section %d: size %d, header says %d" % (index, len(self.data), want))
        else:
            self.data = raw


def read_rpx(path):
    f = open(path, "rb").read()
    if f[:4] != b"\x7fELF" or f[4] != 1 or f[5] != 2:
        raise ValueError("not a 32-bit big-endian ELF")
    header = list(struct.unpack(">16sHHIIIIIHHHHHH", f[:52]))
    shoff = header[6]
    shentsize, shnum, shstrndx = header[11], header[12], header[13]
    sections = [Section(i, f[shoff + i * shentsize:shoff + (i + 1) * shentsize], f) for i in range(shnum)]
    names = sections[shstrndx].data
    for s in sections:
        end = names.index(b"\0", s.name_off)
        s.name = names[s.name_off:end].decode("latin-1")
    return header, sections


def list_sections(header, sections):
    print("entry 0x%08X  type 0x%04X  machine %d" % (header[4], header[1], header[2]))
    print("idx name                      type        flags      addr       size       align link info")
    for s in sections:
        size = len(s.data) if s.type != SHT_NOBITS else s.size
        print("%3d %-25s 0x%08X 0x%08X 0x%08X 0x%08X %5d %4d %4d%s" % (
            s.index, s.name, s.type, s.flags & ~SHF_RPL_ZLIB, s.addr, size, s.align, s.link, s.info,
            "  (zlib)" if s.compressed else ""))


def cstr(blob, off):
    return blob[off:blob.index(b"\0", off)].decode("latin-1")


def print_symbols(header, sections):
    for s in sections:
        if s.type == SHT_RPL_EXPORTS:
            count, crc = struct.unpack(">II", s.data[:8])
            print("exports (%s): %d, crc 0x%08X" % (s.name, count, crc))
            for i in range(count):
                addr, off = struct.unpack(">II", s.data[8 + i * 8:16 + i * 8])
                print("  0x%08X %s" % (addr, cstr(s.data, off & 0x7FFFFFFF)))
        elif s.type == SHT_RPL_IMPORTS:
            count, crc = struct.unpack(">II", s.data[:8])
            print("import %s: %d symbols, crc 0x%08X, name '%s', section addr 0x%08X"
                  % (s.name, count, crc, cstr(s.data, 8), s.addr))


def symbol_table(sections):
    """Yield (name or '', value, size, info, shndx) for the .symtab."""
    symtab = next(s for s in sections if s.type == SHT_SYMTAB)
    strtab = sections[symtab.link].data
    for i in range(len(symtab.data) // 16):
        name_off, value, size, info, _other, shndx = struct.unpack(">IIIBBH", symtab.data[i * 16:i * 16 + 16])
        yield (cstr(strtab, name_off) if name_off else "", value, size, info, shndx)


def write_funclist(sections, path):
    with open(path, "w") as out:
        for _name, value, size, info, shndx in symbol_table(sections):
            if not value or not 0 < shndx < len(sections):
                continue
            section = sections[shndx]
            if section.type == SHT_PROGBITS and section.flags & 4 and info & 15 in (0, 2):
                out.write("%08X %d %d\n" % (value, size, info & 15))


def write_names(sections, path):
    with open(path, "w") as out:
        for name, value, size, info, shndx in symbol_table(sections):
            if name:
                out.write("%08X %d %s\n" % (value, size, name))


def write_elf(header, sections, out_path):
    """Same section layout and addresses, every section decompressed, plain section types."""
    out = bytearray(52)
    placed = []
    for s in sections:
        if s.type == SHT_NULL:
            placed.append((s, 0, 0))
            continue
        if s.type == SHT_NOBITS:
            placed.append((s, len(out), s.size))
            continue
        if s.type == SHT_RPL_CRCS:
            placed.append((s, 0, 0))
            continue
        pad = (-len(out)) % 16
        out += b"\0" * pad
        placed.append((s, len(out), len(s.data)))
        out += s.data
    out += b"\0" * ((-len(out)) % 4)
    shoff = len(out)
    for s, off, size in placed:
        t = s.type
        if t in (SHT_RPL_EXPORTS, SHT_RPL_IMPORTS, SHT_RPL_FILEINFO):
            t = SHT_PROGBITS
        if t == SHT_RPL_CRCS:
            t = SHT_NULL
        flags = s.flags & ~SHF_RPL_ZLIB
        if t in (SHT_SYMTAB, SHT_STRTAB, SHT_RELA):
            flags &= ~SHF_ALLOC  # the tables carry an address but are not part of the loaded image
        out += struct.pack(">IIIIIIIIII", s.name_off, t, flags, s.addr, off, size, s.link, s.info, s.align, s.entsize)
    ident = bytearray(header[0])
    ident[7] = 0
    struct.pack_into(">16sHHIIIIIHHHHHH", out, 0, bytes(ident), 2, header[2], 1, header[4], 0, shoff, header[7],
                     52, 0, 0, 40, len(sections), header[13])
    open(out_path, "wb").write(out)


def main():
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument("input")
    p.add_argument("output", nargs="?")
    p.add_argument("--list", action="store_true")
    p.add_argument("--symbols", action="store_true")
    p.add_argument("--funclist", metavar="FILE")
    p.add_argument("--names", metavar="FILE")
    a = p.parse_args()
    header, sections = read_rpx(a.input)
    if a.list:
        list_sections(header, sections)
    if a.symbols:
        print_symbols(header, sections)
    if a.funclist:
        write_funclist(sections, a.funclist)
    if a.names:
        write_names(sections, a.names)
    if a.output:
        write_elf(header, sections, a.output)
    elif not (a.list or a.symbols or a.funclist or a.names):
        p.error("give an output path, --list or --symbols")


if __name__ == "__main__":
    sys.exit(main())
