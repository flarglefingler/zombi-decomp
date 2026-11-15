#!/usr/bin/env python3
"""Reads a PS4 SELF (eboot.bin, .prx) or plain ELF in place and reports its structure. It never writes a dump.

    tools/ps4/ps4_self.py FILE        header, SELF segment table, ELF program headers, SCE dynamic data summary

`PS4File` is the library part (used by ps4_names.py): it maps virtual addresses to file offsets and back, reads NUL
terminated strings and walks the SCE dynamic data (module/library names, the symbol table, the NID-hashed imports and
exports, relocations). Names and structure only (CLAUDE.md hard rules): the files are the user's own and are read
where they lie; these tools write nothing derived from the bytes except what the caller prints.

Layout of a PS4 SELF (publicly documented by the homebrew scene; only the fields read here):
    0x00  u32 magic 4F 15 3D 1D, u8 version, u8 mode, u8 endian, u8 attrs, u32 key_type
    0x0C  u16 header_size, u16 meta_size, u64 file_size, u16 num_entries, u16 flags, u32 pad
    0x20  num_entries * (u64 props, u64 offset, u64 filesz, u64 memsz): the SELF segments. props: bit 1 encrypted,
          bit 2 signed, bit 3 compressed, bit 11 "blocked" (the entry holds the data of an ELF segment; the others hold
          digests/signatures), bits 20..31 the index of the ELF program header the entry belongs to
    then a plain ELF64 header and its program headers (a decrypted ("fake") SELF keeps them in the clear)
The ELF is an x86-64 one with Sony's types (ET_SCE_EXEC 0xfe00, ET_SCE_DYNAMIC 0xfe18 for a .prx) and SCE program
header types (0x61000000 PT_SCE_DYNLIBDATA: the dynamic data with its own tables, 0x61000001 PT_SCE_PROCPARAM,
0x61000010 PT_SCE_RELRO, 0x6fffff00 PT_SCE_COMMENT, 0x6fffff01 PT_SCE_LIBVERSION); `PT_DYNAMIC` (2) holds the SCE_* dynamic tags that point into the
DYNLIBDATA segment (strings, symbols, relocations).
"""
import struct
import sys

SELF_MAGIC = b"\x4f\x15\x3d\x1d"
PT = {0: "NULL", 1: "LOAD", 2: "DYNAMIC", 3: "INTERP", 4: "NOTE", 6: "PHDR", 7: "TLS", 0x6474e550: "GNU_EH_FRAME",
      0x60000000: "SCE_RELA", 0x61000000: "SCE_DYNLIBDATA", 0x61000001: "SCE_PROCPARAM", 0x61000002: "SCE_MODULEPARAM",
      0x61000010: "SCE_RELRO", 0x6fffff00: "SCE_COMMENT", 0x6fffff01: "SCE_LIBVERSION"}
ET = {1: "REL", 2: "EXEC", 3: "DYN", 0xfe00: "SCE_EXEC", 0xfe10: "SCE_EXEC_ASLR", 0xfe18: "SCE_DYNAMIC"}
# SCE dynamic tags (the values the homebrew documentation gives); only the ones read below matter
DT = {0x1: "NEEDED", 0x61000007: "SCE_FINGERPRINT", 0x61000009: "SCE_ORIGINAL_FILENAME", 0x6100000d: "SCE_MODULE_INFO",
      0x6100000f: "SCE_NEEDED_MODULE", 0x61000011: "SCE_MODULE_ATTR", 0x61000013: "SCE_EXPORT_LIB",
      0x61000015: "SCE_IMPORT_LIB", 0x61000017: "SCE_EXPORT_LIB_ATTR", 0x61000019: "SCE_IMPORT_LIB_ATTR",
      0x61000025: "SCE_HASH", 0x61000027: "SCE_PLTGOT", 0x61000029: "SCE_JMPREL", 0x6100002d: "SCE_PLTREL",
      0x6100002f: "SCE_RELA", 0x61000031: "SCE_RELASZ", 0x61000033: "SCE_RELAENT", 0x61000035: "SCE_STRTAB",
      0x61000037: "SCE_STRSIZE", 0x61000039: "SCE_SYMTAB", 0x6100003b: "SCE_SYMENT", 0x6100003d: "SCE_HASHSZ",
      0x6100003f: "SCE_SYMTABSZ"}


class PS4File:
    """A PS4 SELF/ELF held in memory (never written out)."""

    def __init__(self, path):
        self.path = path
        with open(path, "rb") as f:
            self.data = f.read()
        d = self.data
        self.is_self = d[:4] == SELF_MAGIC
        self.self_entries = []
        self.elf_off = 0
        if self.is_self:
            (self.version, self.mode, self.endian, self.attrs, self.key_type, self.header_size, self.meta_size,
             self.file_size, n, self.flags) = struct.unpack_from("<BBBBIHHQHH", d, 4)
            for i in range(n):
                props, off, fsz, msz = struct.unpack_from("<QQQQ", d, 0x20 + 32 * i)
                self.self_entries.append({"props": props, "offset": off, "filesz": fsz, "memsz": msz,
                                          "ph": (props >> 20) & 0xfff, "blocked": bool(props & 0x800),
                                          "encrypted": bool(props & 2), "compressed": bool(props & 8)})
            self.elf_off = 0x20 + 32 * n
        if d[self.elf_off:self.elf_off + 4] != b"\x7fELF":
            raise ValueError("no ELF header at 0x%x" % self.elf_off)
        e = self.elf_off
        (self.e_type, self.e_machine, _, self.e_entry, self.e_phoff, self.e_shoff, _, _, self.e_phentsize,
         self.e_phnum, self.e_shentsize, self.e_shnum, self.e_shstrndx) = struct.unpack_from("<HHIQQQIHHHHHH", d, e + 16)
        self.phdrs = []
        for i in range(self.e_phnum):
            t, fl, off, va, _pa, fsz, msz, al = struct.unpack_from("<IIQQQQQQ", d, e + self.e_phoff + 56 * i)
            self.phdrs.append({"index": i, "type": t, "flags": fl, "offset": off, "vaddr": va, "filesz": fsz,
                               "memsz": msz, "align": al})

    # --- where a segment's bytes lie -----------------------------------------------------------------------------
    def seg_file_off(self, ph):
        """File offset of the bytes of ELF segment `ph` (in a SELF: the blocked SELF entry of that program header)."""
        if not self.is_self:
            return ph["offset"]
        for ent in self.self_entries:
            if ent["ph"] == ph["index"] and ent["blocked"]:
                return None if ent["encrypted"] or ent["compressed"] else ent["offset"]
        # a segment without an entry of its own (DYNAMIC, EH_FRAME, TLS...) lies inside one that has one: the ELF's
        # own p_offset values place it
        for other in self.phdrs:
            if other is ph:
                continue
            for ent in self.self_entries:
                if ent["ph"] == other["index"] and ent["blocked"] and not ent["encrypted"] and not ent["compressed"] and \
                        other["offset"] <= ph["offset"] and ph["offset"] + ph["filesz"] <= other["offset"] + other["filesz"] and ph["filesz"]:
                    return ent["offset"] + ph["offset"] - other["offset"]
        return None

    def readable(self):
        """Whether every loadable segment can be read in the clear (not encrypted or compressed)."""
        return all(self.seg_file_off(p) is not None for p in self.phdrs if p["type"] in (1, 0x61000001) and p["filesz"])

    def va_to_off(self, va):
        for ph in self.phdrs:
            if ph["type"] == 1 and ph["vaddr"] <= va < ph["vaddr"] + ph["filesz"]:
                base = self.seg_file_off(ph)
                return None if base is None else base + va - ph["vaddr"]
        return None

    def off_to_va(self, off):
        for ph in self.phdrs:
            if ph["type"] != 1:
                continue
            base = self.seg_file_off(ph)
            if base is not None and base <= off < base + ph["filesz"]:
                return ph["vaddr"] + off - base
        return None

    def cstr(self, off):
        return self.data[off:self.data.index(b"\0", off)]

    # --- the SCE dynamic data ------------------------------------------------------------------------------------
    def dynlib(self):
        """(file offset, size) of the PT_SCE_DYNLIBDATA segment, or None."""
        for ph in self.phdrs:
            if ph["type"] == 0x61000000:
                base = self.seg_file_off(ph)
                return None if base is None else (base, ph["filesz"])
        return None

    def dynamic_tags(self):
        """The (tag, value) pairs of PT_DYNAMIC."""
        out = []
        for ph in self.phdrs:
            if ph["type"] == 2:
                base = self.seg_file_off(ph)
                if base is None:
                    continue
                for i in range(ph["filesz"] // 16):
                    tag, val = struct.unpack_from("<qQ", self.data, base + 16 * i)
                    if tag == 0:
                        break
                    out.append((tag & 0xffffffffffffffff, val))
        return out

    def dyn_tables(self):
        """Offsets/sizes of the dynamic string table and symbol table inside DYNLIBDATA (values are DYNLIBDATA relative)."""
        dl = self.dynlib()
        t = {tag: val for tag, val in self.dynamic_tags()}
        if dl is None:
            return None
        base = dl[0]
        return {"strtab": base + t.get(0x61000035, 0), "strsz": t.get(0x61000037, 0), "symtab": base + t.get(0x61000039, 0),
                "symtabsz": t.get(0x6100003f, 0), "base": base, "tags": t}

    def symbols(self):
        """The ELF64 symbol entries of the dynamic symbol table: (name_offset, info, other, shndx, value, size)."""
        tb = self.dyn_tables()
        if not tb or not tb["symtabsz"]:
            return []
        out = []
        for i in range(tb["symtabsz"] // 24):
            out.append(struct.unpack_from("<IBBHQQ", self.data, tb["symtab"] + 24 * i))
        return out


def report(path):
    f = PS4File(path)
    print("file       ", path, "(%d bytes)" % len(f.data))
    print("container  ", "PS4 SELF" if f.is_self else "plain ELF")
    if f.is_self:
        print("  version %d mode %d endian %d attrs 0x%02x key_type 0x%x header_size 0x%x meta_size 0x%x file_size %d flags 0x%x" % (
            f.version, f.mode, f.endian, f.attrs, f.key_type, f.header_size, f.meta_size, f.file_size, f.flags))
        print("  SELF segment table: %d entries, plain ELF header at 0x%x" % (len(f.self_entries), f.elf_off))
        for i, e in enumerate(f.self_entries):
            print("    %2d props 0x%08x -> ph#%-3d %-7s offset 0x%08x filesz 0x%08x memsz 0x%08x%s%s" % (
                i, e["props"], e["ph"], "data" if e["blocked"] else "meta", e["offset"], e["filesz"], e["memsz"],
                " ENCRYPTED" if e["encrypted"] else "", " COMPRESSED" if e["compressed"] else ""))
    print("ELF         type %s (0x%x) machine 0x%x (62 = x86-64) entry 0x%x, %d program headers, %d section headers" % (
        ET.get(f.e_type, "?"), f.e_type, f.e_machine, f.e_entry, f.e_phnum, f.e_shnum))
    for p in f.phdrs:
        off = f.seg_file_off(p)
        print("    ph#%d %-15s %s vaddr 0x%010x filesz 0x%08x memsz 0x%08x p_offset 0x%08x file offset %s" % (
            p["index"], PT.get(p["type"], "0x%x" % p["type"]),
            "".join(c if p["flags"] & b else "-" for c, b in (("R", 4), ("W", 2), ("X", 1))),
            p["vaddr"], p["filesz"], p["memsz"], p["offset"], "0x%x" % off if off is not None else "?"))
    print("segments readable in the clear:", f.readable())
    tb = f.dyn_tables()
    if tb:
        syms = f.symbols()
        print("SCE dynamic data: strtab %d bytes, symtab %d bytes (%d entries)" % (tb["strsz"], tb["symtabsz"], len(syms)))


if __name__ == "__main__":
    if len(sys.argv) != 2:
        print(__doc__)
        sys.exit(2)
    report(sys.argv[1])
