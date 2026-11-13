#!/usr/bin/env python3
"""Match the Wii U build's functions with the PC build's (docs/wiiu_map.md).

Reads (never writes) the user's own game files:
    references/ZombiU/code/LyN-Standalone_f.rpx     the Wii U engine
    references/ZombiU/code/Rabbids_cafe_f.rpl       the Wii U gamecode
    references/app_339230/depot_339231/AInative/bin/dll/Rabbids.win32.f.dll   the PC gamecode
and data/abi_map.csv (the PC exe's AI table: index, name, native, script wrapper).

Two tables come out (CSV, addresses only, no game bytes):

  natives     every AI function table entry: its PC native/wrapper (data/abi_map.csv) and the Wii U exe's
              (found from the 2,000 registrations, the calls to the exe's registry function, whose stack
              descriptor is {wrapper, native, id, ?, kind, name}), and whether the native is a bare `blr`
              (a stub: the debug natives are stubs on both), a `li r3,N; blr`, a tail call or a real body.
  gamecode    PC gamecode functions that reference exactly the same set of string literals as one Wii U
              function (both sides unique): the mapping's evidence is the strings.

    tools/wiiu_map.py natives OUT.csv  [--registry 0x221AAD4]
    tools/wiiu_map.py gamecode OUT.csv --pc-functions FILE

FILE is one hex address per line, the PC DLL's function entries (e.g. from GhidraMCP
`/list_functions?program=Rabbids.win32.f.dll`, read only).
"""

import argparse
import bisect
import collections
import csv
import os
import re
import struct
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import wiiu_rpx_to_elf as rpx  # noqa: E402

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
REF = os.environ.get("ZD_REFERENCES", os.path.join(ROOT, "references"))
if not os.path.isdir(REF):  # a git worktree has no references/: the main checkout's
    REF = os.path.join(os.path.dirname(os.path.dirname(os.path.dirname(ROOT))), "references")
WIIU_EXE = os.path.join(REF, "ZombiU/code/LyN-Standalone_f.rpx")
WIIU_DLL = os.path.join(REF, "ZombiU/code/Rabbids_cafe_f.rpl")
PC_DLL = os.path.join(REF, "app_339230/depot_339231/AInative/bin/dll/Rabbids.win32.f.dll")


class WiiuImage:
    """The loadable sections of an RPX/RPL, addressable by virtual address."""

    def __init__(self, path):
        self.header, self.sections = rpx.read_rpx(path)
        self.regions = sorted(
            ((s.addr, s.data, s.flags) for s in self.sections
             if s.flags & 2 and s.type == rpx.SHT_PROGBITS and s.name != ".symtab"),
            key=lambda r: r[0])
        self.functions = sorted(
            (v, sz) for _n, v, sz, info, sh in rpx.symbol_table(self.sections)
            if v and 0 < sh < len(self.sections) and info & 15 == 2 and sz)
        self.function_starts = [f[0] for f in self.functions]

    def text(self):
        return [r for r in self.regions if r[2] & 4]

    def data(self):
        return [r for r in self.regions if not r[2] & 4]

    def read(self, address, size):
        for start, blob, _flags in self.regions:
            if start <= address < start + len(blob):
                return blob[address - start:address - start + size]
        return None

    def u32(self, address):
        blob = self.read(address, 4)
        return struct.unpack(">I", blob)[0] if blob and len(blob) == 4 else None

    def cstring(self, address, limit=200):
        blob = self.read(address, limit)
        return blob.split(b"\0")[0] if blob else None

    def function_of(self, address):
        k = bisect.bisect_right(self.function_starts, address) - 1
        if k < 0:
            return None
        start, size = self.functions[k]
        return start if address < start + max(size, 4) else None


def sx16(v):
    return v - 0x10000 if v & 0x8000 else v


def wiiu_registrations(image, registry):
    """Every call to the registry function with the stack descriptor it was built from."""
    calls = []
    for start, blob, _flags in image.text():
        for i in range(0, len(blob) - 3, 4):
            ins = struct.unpack_from(">I", blob, i)[0]
            if ins >> 26 == 18 and ins & 3 == 1:  # bl
                li = ins & 0x03FFFFFC
                if li & 0x02000000:
                    li -= 0x04000000
                if (start + i + li) & 0xFFFFFFFF == registry:
                    calls.append(start + i)
    out = {}
    for call in calls:
        regs, stack = {}, {}
        for pc in range(call - 240, call, 4):
            ins = image.u32(pc)
            op, rd, ra, imm = ins >> 26, (ins >> 21) & 31, (ins >> 16) & 31, ins & 0xFFFF
            s = sx16(imm)
            if op == 18 and ins & 1:
                regs = {k: v for k, v in regs.items() if k == 1}
            elif op == 15:
                regs[rd] = imm << 16 if ra == 0 else (regs[ra] + (imm << 16) if regs.get(ra) is not None else None)
            elif op == 14:
                regs[rd] = s if ra == 0 else (regs[ra] + s if regs.get(ra) is not None else None)
            elif op in (12, 13):
                regs[rd] = regs[ra] + s if regs.get(ra) is not None else None
            elif op == 24:
                regs[ra] = regs[rd] | imm if regs.get(rd) is not None else None
            elif op == 36 and ra == 1:
                stack[s] = regs.get(rd)
            elif op == 31 and (ins >> 1) & 0x3FF == 444:
                regs[ra] = regs.get(rd)
        best = None
        for off in sorted(stack):
            v = stack[off]
            if v and 0x10000000 <= v < 0x10400000 and off - 20 in stack:
                name = image.cstring(v)
                if name and len(name) > 2 and all(32 <= c < 127 for c in name):
                    best = (off, name.decode())
        if best:
            off, name = best
            out[name] = dict(call=call, wrapper=stack.get(off - 20), native=stack.get(off - 16))
    return out


def classify_native(image, native):
    """stub = a bare blr, ret0/ret1/retm1 = li r3,N; blr, tail = one branch, real = anything else."""
    if not native:
        return "?", None
    size = next((s for v, s in image.functions if v == native), None)
    first = image.u32(native)
    if first == 0x4E800020 and size == 4:
        return "stub", size
    if size == 8 and image.u32(native + 4) == 0x4E800020 and first >> 16 == 0x3860:
        return "returns %d" % sx16(first & 0xFFFF), size
    if size == 4 and first >> 26 == 18:
        return "tail call", size
    return "real", size


def natives(out_path, registry):
    image = WiiuImage(WIIU_EXE)
    regs = wiiu_registrations(image, registry)
    rows = []
    with open(os.path.join(ROOT, "data/abi_map.csv")) as f:
        for r in csv.DictReader(f):
            w = regs.get(r["name"])
            kind, size = classify_native(image, w["native"]) if w else ("not registered", None)
            pc_stub = r["exe_native"].lower() == "0x00829d80"
            rows.append([r["index"], r["name"], r["exe_native"], r["exe_script"], "stub" if pc_stub else "",
                         "0x%08X" % w["native"] if w and w["native"] else "",
                         "0x%08X" % w["wrapper"] if w and w["wrapper"] else "", kind, size or ""])
    with open(out_path, "w", newline="") as f:
        wr = csv.writer(f)
        wr.writerow(["index", "name", "pc_native", "pc_wrapper", "pc_is_stub", "wiiu_native", "wiiu_wrapper",
                     "wiiu_native_kind", "wiiu_native_bytes"])
        wr.writerows(rows)
    print("%d natives, %d registrations found, %d stubs on Wii U" % (
        len(rows), len(regs), sum(1 for r in rows if r[7] == "stub")))


# ---------------------------------------------------------------- gamecode, by string sets

def pe_sections(path):
    d = open(path, "rb").read()
    pe = struct.unpack_from("<I", d, 0x3C)[0]
    n = struct.unpack_from("<H", d, pe + 6)[0]
    optsz = struct.unpack_from("<H", d, pe + 20)[0]
    base = struct.unpack_from("<I", d, pe + 24 + 28)[0]
    secs = []
    for i in range(n):
        _name, vs, va, rs, ro = struct.unpack_from("<8sIIII", d, pe + 24 + optsz + i * 40)
        secs.append((base + va, vs, ro, rs))
    return d, secs


def pc_function_strings(functions):
    d, secs = pe_sections(PC_DLL)
    strings = {}
    for a, _vs, ro, rs in secs:
        blob = d[ro:ro + rs]
        for m in re.finditer(rb"[\x20-\x7e]{5,}", blob):
            strings[a + m.start()] = m.group().decode("latin-1")
        for m in re.finditer(rb"(?:[\x20-\x7e]\x00){4,}", blob):
            strings[a + m.start()] = m.group()[0::2].decode("latin-1")
    a0, _vs, ro, rs = secs[0]
    code = d[ro:ro + rs]
    out = collections.defaultdict(set)
    for i in range(len(code) - 3):
        v = struct.unpack_from("<I", code, i)[0]
        if v in strings:
            k = bisect.bisect_right(functions, a0 + i) - 1
            if k >= 0 and a0 + i - functions[k] < 0x4000:
                out[functions[k]].add(strings[v])
    return out


def wiiu_function_strings(image):
    strings = {}
    for a, blob, _flags in image.data():
        for m in re.finditer(rb"[\x20-\x7e]{5,}", blob):
            strings[a + m.start()] = m.group().decode("latin-1")
        for m in re.finditer(rb"(?:\x00[\x20-\x7e]){4,}", blob):
            strings[a + m.start()] = m.group()[1::2].decode("latin-1")
    out = collections.defaultdict(set)
    for a, blob, _flags in image.text():
        highs = {}
        for i in range(0, len(blob) - 3, 4):
            ins = struct.unpack_from(">I", blob, i)[0]
            op = ins >> 26
            if op == 15 and (ins >> 16) & 31 == 0:  # lis
                highs[(ins >> 21) & 31] = ((ins & 0xFFFF) << 16, i)
            elif op in (14, 24) and (ins >> 16) & 31 in highs:  # addi / ori
                hi, at = highs[(ins >> 16) & 31]
                if i - at > 80:
                    continue
                lo = ins & 0xFFFF
                if op == 14 and lo >= 0x8000:
                    lo -= 0x10000
                va = (hi + lo) & 0xFFFFFFFF
                if va in strings:
                    f = image.function_of(a + i)
                    if f:
                        out[f].add(strings[va])
    return out


def gamecode(out_path, pc_function_file):
    functions = sorted(int(x, 16) for x in open(pc_function_file).read().split())
    pc = pc_function_strings(functions)
    wiiu = wiiu_function_strings(WiiuImage(WIIU_DLL))
    pc_by, wiiu_by = collections.defaultdict(list), collections.defaultdict(list)
    for f, s in pc.items():
        pc_by[frozenset(s)].append(f)
    for f, s in wiiu.items():
        wiiu_by[frozenset(s)].append(f)
    rows = []
    for key, pl in pc_by.items():
        wl = wiiu_by.get(key)
        if wl and len(pl) == 1 and len(wl) == 1:
            rows.append(["0x%08X" % pl[0], "0x%08X" % wl[0], " | ".join(sorted(key))[:300]])
    rows.sort()
    with open(out_path, "w", newline="") as f:
        wr = csv.writer(f)
        wr.writerow(["pc_function", "wiiu_function", "shared_strings"])
        wr.writerows(rows)
    print("%d PC functions with strings, %d Wii U, %d matched" % (len(pc), len(wiiu), len(rows)))


def main():
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument("what", choices=["natives", "gamecode"])
    p.add_argument("out")
    p.add_argument("--registry", default="0x221AAD4", help="the Wii U exe's native registry function")
    p.add_argument("--pc-functions", help="file of PC DLL function entry addresses (hex, one per line)")
    a = p.parse_args()
    if a.what == "natives":
        natives(a.out, int(a.registry, 16))
    else:
        if not a.pc_functions:
            p.error("gamecode needs --pc-functions")
        gamecode(a.out, a.pc_functions)


if __name__ == "__main__":
    main()
