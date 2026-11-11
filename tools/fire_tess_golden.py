"""Golden cases for FIRe's tessellator, made by running ZOMBI.exe's own code.

    python3 tools/fire_tess_golden.py <ZOMBI.exe> tools/fire_tess_golden.txt [--quick]
    python3 tools/fire_tess_golden.py <ZOMBI.exe> <dump file> --check-dump     (below)

The exe's mesh builder (0xB3CDB0: path rounding 0xB51F00 / 0xADD5D0, the sweep 0xB3F210, the
triangles 0xB3E2B0 / 0xB3D420 / 0xB52FA0) and its stroker (0xB521E0) are run under Unicorn (an x86
emulator; pip install unicorn pefile) on invented fills and strokes: random closed paths of straight
and curved edges, several fills with shared-edge flags (0x20, which cuts the bands at shared rows),
the winding flag (0x80), lines along rows and columns (the stroker's pixel snapping), turned and
stretched matrices. The file is the input of `zd_fire --tess-check` (tools/regress.sh, fire_tess),
which runs the engine's tessellator on the same input and compares every vertex to the bit (the
fills by a hash of their floats' bits, the strokes by a hash of the outline's edges). Nothing of the
game's data is in the file: only numbers the exe's code makes of invented shapes. (`--check-dump` is for
the shipped movies' shapes, kept outside the repository: `zd_fire <Data> --tess-dump 0x3333 > dump.txt`
prints every shape's fills as paths with the engine's triangle hashes at that scale, and the script runs
the exe's code on the same paths.) Line format:

    fills <scale 16.16> <fill count>        fill <flags> <path count>     path <n> <x0> <y0> [<cx> <cy> <ex> <ey>]...
    out <floats> <fnv1a-64 of their bits>   (per fill that has triangles, in order)
    stroke <width twips> <a> <b> <c> <d> <edge count> <fnv1a-64>      path ...
    isqrt / mscale / exp / at / inv         the scale's routines (0xB53A50, 0xB53950, 0xB539F0, 0xB539B0, 0xB3C8E0)
"""
import math
import random
import struct
import sys

import pefile
from unicorn import Uc, UC_ARCH_X86, UC_MODE_32, UC_PROT_ALL, UC_HOOK_CODE
from unicorn.x86_const import *

STACK_TOP = 0x20000000
STACK_SIZE = 0x400000
HEAP = 0x30000000
HEAP_SIZE = 0x8000000
RET = 0x7F000000


class Emu:
    """The exe's image in an emulator, its allocator and device calls replaced by hooks."""

    def __init__(self, exe):
        pe = pefile.PE(exe)
        self.base = pe.OPTIONAL_HEADER.ImageBase
        self.uc = uc = Uc(UC_ARCH_X86, UC_MODE_32)
        size = (pe.OPTIONAL_HEADER.SizeOfImage + 0xFFF) & ~0xFFF
        uc.mem_map(self.base, size, UC_PROT_ALL)
        for sec in pe.sections:
            uc.mem_write(self.base + sec.VirtualAddress, sec.get_data())
        uc.mem_map(STACK_TOP - STACK_SIZE, STACK_SIZE, UC_PROT_ALL)
        uc.mem_map(HEAP, HEAP_SIZE, UC_PROT_ALL)
        uc.mem_map(RET, 0x1000, UC_PROT_ALL)
        uc.mem_map(0, 0x10000, UC_PROT_ALL)  # reads of a null pointer's fields give zeros
        uc.mem_write(RET, b'\xf4')
        try:
            uc.reg_write(UC_X86_REG_CR0, uc.reg_read(UC_X86_REG_CR0) & ~4 | 2)
            uc.reg_write(UC_X86_REG_CR4, uc.reg_read(UC_X86_REG_CR4) | 0x600)
        except Exception:
            pass
        self.heap_top = HEAP
        self.hooks = {}
        self.probes = {}
        uc.hook_add(UC_HOOK_CODE, self._code)

    def alloc(self, n, align=16):
        self.heap_top = (self.heap_top + align - 1) & ~(align - 1)
        p = self.heap_top
        self.heap_top += n
        assert self.heap_top < HEAP + HEAP_SIZE, "emulator heap exhausted"
        return p

    def r32(self, a):
        return struct.unpack('<I', bytes(self.uc.mem_read(a, 4)))[0]

    def w32(self, a, v):
        self.uc.mem_write(a, struct.pack('<I', v & 0xFFFFFFFF))

    def w16(self, a, v):
        self.uc.mem_write(a, struct.pack('<H', v & 0xFFFF))

    def w8(self, a, v):
        self.uc.mem_write(a, bytes([v & 255]))

    def r8(self, a):
        return self.uc.mem_read(a, 1)[0]

    def write_u32(self, a, vals):
        self.uc.mem_write(a, struct.pack('<%dI' % len(vals), *[v & 0xFFFFFFFF for v in vals]))

    def read_u32(self, a, n):
        return list(struct.unpack('<%dI' % n, bytes(self.uc.mem_read(a, 4 * n))))

    def arg(self, i):
        return self.r32(self.uc.reg_read(UC_X86_REG_ESP) + 4 + 4 * i)

    def _code(self, uc, addr, size, ud):
        pr = self.probes.get(addr)
        if pr:
            pr(self)
        h = self.hooks.get(addr)
        if h:
            fn, pop = h
            esp = uc.reg_read(UC_X86_REG_ESP)
            ret = fn(self)
            if ret is not None:
                uc.reg_write(UC_X86_REG_EAX, ret & 0xFFFFFFFF)
            retaddr = self.r32(esp)
            uc.reg_write(UC_X86_REG_ESP, esp + 4 + pop)
            uc.reg_write(UC_X86_REG_EIP, retaddr)

    def hook(self, addr, fn, pop=0):
        """replace a function: fn(emu) -> eax; pop: the bytes the callee pops (RET n)"""
        self.hooks[addr] = (fn, pop)

    def call(self, addr, args, ecx=None, limit=50_000_000):
        uc = self.uc
        sp = (STACK_TOP - 0x1000) & ~0xF
        for a in reversed(args):
            sp -= 4
            uc.mem_write(sp, struct.pack('<I', a & 0xFFFFFFFF))
        sp -= 4
        uc.mem_write(sp, struct.pack('<I', RET))
        uc.reg_write(UC_X86_REG_ESP, sp)
        uc.reg_write(UC_X86_REG_EBP, 0)
        if ecx is not None:
            uc.reg_write(UC_X86_REG_ECX, ecx)
        try:
            uc.reg_write(UC_X86_REG_MXCSR, 0x1F80)
        except Exception:
            pass
        uc.emu_start(addr, RET, count=limit)
        return uc.reg_read(UC_X86_REG_EAX)


class Tess:
    """0xB3CDB0's objects built by hand: the player's render state (+0x8C the vertex capacity, +0x90
    the anti-aliasing options, 0), the device (+0x12E the quality, 4), the allocator calls hooked."""

    def __init__(self, exe):
        self.e = e = Emu(exe)
        self.chunks = []
        e.hook(0xC3A3E0, lambda em: self._alloc(em.arg(1)))
        e.hook(0xC39540, lambda em: self._alloc(em.arg(2)))
        e.hook(0xC39AA0, lambda em: 0x1234)
        e.hook(0xC395B0, lambda em: 0)
        e.hook(0xAD85C0, lambda em: 0, pop=4)
        e.hook(0xC39530, lambda em: 0)
        e.hook(0xB08170, lambda em: 0)
        e.hook(0xB08290, lambda em: 0)

        def chunk(em):  # 0xB3D7A0: a batch of vertices (buffer, count, ...) handed to the device
            buf, cnt, aa = em.arg(1), em.arg(2), em.arg(4) & 0xFF
            self.chunks.append(em.read_u32(buf, cnt * (3 if aa else 2)))
            return self._alloc(0x20)
        e.hook(0xB3D7A0, chunk)
        self.P = P = e.alloc(0x1000)
        self.Q = Q = e.alloc(0x1000)
        self.R = R = e.alloc(0x2000)
        e.w32(P, Q)
        e.w32(P + 0x40, 0x5555)
        e.w32(P + 0x8C, 0x1000)
        e.w32(P + 0x90, 0)
        e.w32(Q + 0xF0, R)
        e.w8(Q + 0x12E, 4)
        e.w32(R + 0xC1C, 0x1000)
        e.w32(R + 0x428 + 0x13C, 0x7777)
        e.w32(R + 0x428 + 0x140, 0x40)
        e.w32(R + 0x5A8, Q)  # the stroker reads the quality through this
        self.O = O = e.alloc(0x100)
        e.w32(O + 0x10, P)

    def _alloc(self, n):
        return self.e.alloc(max((n + 15) & ~15, 16) + 16)

    def shape(self, fills):
        """the exe's fill records for paths: [(flags, [(start, [(cx, cy, ex, ey)...])...])...]"""
        e = self.e
        F = e.alloc(len(fills) * 12)
        for i, (flags, paths) in enumerate(fills):
            ptrs = e.alloc(4 * max(len(paths), 1))
            for k, (start, nodes) in enumerate(paths):
                words = [len(nodes) + 1, start[0], start[1]]
                for nd in nodes:
                    words += list(nd)
                pa = e.alloc(4 * len(words))
                e.write_u32(pa, words)
                e.w32(ptrs + 4 * k, pa)
            e.w32(F + 12 * i, ptrs)
            e.w16(F + 12 * i + 8, len(paths))
            e.w8(F + 12 * i + 10, flags)
        S = e.alloc(0x10)
        e.w32(S, F)
        return S

    def fills(self, fills, scale):
        e = self.e
        S = self.shape(fills)
        C = e.alloc(0x100)
        e.w32(C + 4, self.O)
        e.w32(C + 0x2C, S)
        e.w32(C + 0x38, len(fills))
        M = e.alloc(0x100)
        e.w32(M + 4, self.O)
        e.w32(M + 0x2C, C)
        fl = e.alloc(len(fills) + 4)
        for i, (flags, paths) in enumerate(fills):
            e.w8(fl + i, flags)
        e.w32(C + 0x30, fl)
        starts = []
        e.probes[0xB3D230] = lambda em: starts.append(len(self.chunks))
        self.chunks = []
        e.call(0xB3CDB0, [scale & 0xFFFFFFFF, e.alloc(0x400), 0], ecx=M)
        e.probes.pop(0xB3D230)
        ends = starts[1:] + [len(self.chunks)]
        out = []
        for s, t in zip(starts, ends):
            v = []
            for ch in self.chunks[s:t]:
                v += ch
            if v:
                out.append(v)
        return out

    def stroke(self, paths, matrix, width):
        e = self.e
        S = self.shape([(1, paths)])
        F = e.r32(S)
        C = e.alloc(0x100)
        e.w32(C + 4, self.O)
        m = e.alloc(32)
        e.write_u32(m, [v & 0xFFFFFFFF for v in matrix] + [0, 0])
        style = e.alloc(0x40)
        e.w16(style + 0x28, width)
        node = e.call(0xB521E0, [m, F, style], ecx=C)
        words = []
        n = 0
        while node:
            words += e.read_u32(node + 0x10, 6) + [e.r8(node + 0x28), e.r8(node + 0x29), e.r8(node + 0x2A)]
            node = e.r32(node)
            n += 1
        return n, words


def fnv(words):
    h = 0xCBF29CE484222325
    for w in words:
        for i in range(4):
            h ^= (w >> (8 * i)) & 0xFF
            h = (h * 0x100000001B3) & 0xFFFFFFFFFFFFFFFF
    return h


def path_line(start, nodes):
    toks = [str(len(nodes) + 1), str(start[0]), str(start[1])]
    for nd in nodes:
        toks += [str(v) for v in nd]
    return "path " + " ".join(toks)


def random_path(rng, span, curvy, nmin=3, nmax=8):
    n = rng.randint(nmin, nmax)
    pts = [(rng.randint(-span, span), rng.randint(-span, span)) for _ in range(n)]
    nodes = []
    for i in range(n):
        ex, ey = pts[(i + 1) % n]
        if rng.random() < curvy:
            nodes.append((rng.randint(-span, span), rng.randint(-span, span), ex, ey))
        else:
            nodes.append((ex, ey, ex, ey))
    return (pts[0], nodes)


def rectangle(x0, y0, x1, y1):
    return ((x0, y0), [(x1, y0, x1, y0), (x1, y1, x1, y1), (x0, y1, x0, y1), (x0, y0, x0, y0)])


def lineish(rng, span):
    """runs along rows and columns (the stroker's pixel snapping) among diagonals and curves"""
    x, y = rng.randint(-span, span), rng.randint(-span, span)
    start = (x, y)
    nodes = []
    for i in range(rng.randint(2, 6)):
        kind = rng.choice(["h", "v", "d", "c"])
        if kind == "h":
            x += rng.choice([-1, 1]) * rng.randint(20, span)
        elif kind == "v":
            y += rng.choice([-1, 1]) * rng.randint(20, span)
        else:
            x += rng.randint(-span, span)
            y += rng.randint(-span, span)
        if kind == "c":
            nodes.append(((x + start[0]) // 2 + rng.randint(-span, span), y + rng.randint(-span, span), x, y))
        else:
            nodes.append((x, y, x, y))
    return (start, nodes)


def random_matrix(rng):
    kind = rng.choice(["uniform", "uniform", "rotated", "stretched", "flipped"])
    s = rng.choice([0x3333, 0x1999, 0x6666, 0x10000, 0x2000, 0x5000])
    if kind == "uniform":
        return [s, 0, 0, s]
    if kind == "rotated":
        a = rng.uniform(0, 6.2831853)
        return [int(math.cos(a) * s), int(math.sin(a) * s), int(-math.sin(a) * s), int(math.cos(a) * s)]
    if kind == "stretched":
        return [s, 0, 0, int(s * rng.uniform(0.3, 3))]
    return [-s, 0, 0, s]


def main(exe, out, quick):
    t = Tess(exe)
    rng = random.Random(20261111)
    lines = ["# generated by tools/fire_tess_golden.py from ZOMBI.exe's own code (see the script)"]
    # the scale's routines
    e = t.e
    for v in list(range(0, 300)) + [rng.randrange(0, 1 << rng.randrange(1, 33)) for _ in range(300)] + [0xFFFFFFFF, 0x40000000, 0x0FFFFFFF]:
        lines.append(f"isqrt {v} {e.call(0xB53A50, [v])}")
    mat = e.alloc(16)
    for _ in range(200):
        k = rng.choice([4, 12, 16, 20, 28])
        m = [rng.randint(-(1 << k), 1 << k) for _ in range(4)]
        if rng.random() < 0.3:
            m = [m[0], 0, 0, m[3]]
        e.write_u32(mat, m)
        lines.append(f"mscale {m[0]} {m[1]} {m[2]} {m[3]} {e.call(0xB53950, [mat])}")
    pa = e.alloc(8)
    for _ in range(200):
        cached = rng.randint(0x20, 1 << rng.randrange(6, 27))
        request = rng.randint(0x20, 1 << rng.randrange(6, 27))
        e.write_u32(pa, [request, cached])
        r = e.call(0xB539F0, [pa, pa + 4]) & 0xFF
        lines.append(f"exp {request} {cached} {r - 256 if r > 127 else r}")
        ex = r if rng.random() < 0.7 else rng.randint(-12, 20)
        e.write_u32(pa, [0, cached])
        e.w8(pa, ex & 0xFF)
        r2 = e.call(0xB539B0, [pa, pa + 4])
        lines.append(f"at {ex - 256 if ex > 127 else ex} {cached} {r2 - (1 << 32) if r2 & 0x80000000 else r2}")
    for _ in range(100):
        sc = rng.randint(0x20, 0x8000000)
        lines.append(f"inv {sc} {e.call(0xAA21D0, [0, 1, sc, 0])}")

    # fills
    spans = [40, 200, 600, 1500]
    big_spans = [3000, 5000]
    n_fills = 25 if quick else 90
    for idx in range(n_fills):
        span = rng.choice(big_spans if idx % 15 == 14 else spans)
        curvy = rng.choice([0.0, 0.3, 0.7, 1.0])
        fills = []
        for _ in range(rng.choice([1, 1, 1, 2, 3])):
            flags = rng.choice([0, 0, 0x20, 0x20, 0x80])
            if rng.random() < 0.25:
                paths = [rectangle(rng.randint(-span, 0), rng.randint(-span, 0), rng.randint(1, span), rng.randint(1, span))]
            else:
                paths = [random_path(rng, span, curvy) for _ in range(rng.choice([1, 1, 2, 3]))]
            fills.append((flags, paths))
        scale = rng.choice([0x3333, 0x1999, 0x6666, 0x10000, 0x800, 0x2000, rng.randint(0x100, 0x10000)])
        if span > 2000:
            scale = 0x3333
        t2 = Tess(exe) if idx % 10 == 9 else t  # a fresh heap now and then
        result = t2.fills(fills, scale)
        lines.append(f"fills {scale} {len(fills)}")
        for flags, paths in fills:
            lines.append(f"fill {flags} {len(paths)}")
            for start, nodes in paths:
                lines.append(path_line(start, nodes))
        for v in result:
            lines.append(f"out {len(v)} {fnv(v):016x}")
        print("fills", idx, file=sys.stderr, flush=True)

    # strokes
    n_strokes = 25 if quick else 70
    for idx in range(n_strokes):
        span = rng.choice([30, 100, 400, 1200])
        paths = []
        for _ in range(rng.choice([1, 1, 2])):
            paths.append(lineish(rng, span) if rng.random() < 0.6 else random_path(rng, span, rng.choice([0.0, 0.5, 1.0]), 2, 5))
        matrix = random_matrix(rng)
        width = rng.choice([0, 0, 1, 20, 20, 40, 60, 100, 300])
        n, words = t.stroke(paths, matrix, width)
        lines.append(f"stroke {width} {matrix[0]} {matrix[1]} {matrix[2]} {matrix[3]} {n} {fnv(words):016x}")
        for start, nodes in paths:
            lines.append(path_line(start, nodes))
        print("stroke", idx, file=sys.stderr, flush=True)

    open(out, "w").write("\n".join(lines) + "\n")
    print("wrote", out, len(lines), "lines", file=sys.stderr)


def check_dump(exe, dump_file):
    """The exe's code on the fills `zd_fire --tess-dump SCALE` printed (the shipped movies' shapes, which
    stay out of the repository): each case's triangles' hash against the engine's."""
    cases = []
    cur = None
    for line in open(dump_file):
        tok = line.split()
        if not tok:
            continue
        if tok[0] == "fills":
            cur = {"scale": int(tok[1]), "fills": [], "out": []}
            cases.append(cur)
        elif tok[0] == "fill":
            cur["fills"].append((int(tok[1]), []))
        elif tok[0] == "path":
            n = int(tok[1])
            nums = [int(v) for v in tok[2:]]
            start = (nums[0], nums[1])
            nodes = [tuple(nums[2 + 4 * i: 6 + 4 * i]) for i in range(n - 1)]
            cur["fills"][-1][1].append((start, nodes))
        elif tok[0] == "out":
            cur["out"].append((int(tok[1]), int(tok[2], 16)))
    bad = 0
    t = None
    for i, c in enumerate(cases):
        if t is None or i % 40 == 0:
            t = Tess(exe)  # a fresh heap now and then
        result = t.fills(c["fills"], c["scale"])
        mine = [(len(v), fnv(v)) for v in result]
        if mine != c["out"]:
            bad += 1
            print("DIFFERS: case", i, "(", len(c["fills"]), "records )", mine[:2], c["out"][:2])
        if i % 100 == 99:
            print(i + 1, "of", len(cases), file=sys.stderr, flush=True)
    print(f"{len(cases)} shapes through the exe's code, {bad} differ")
    return 1 if bad else 0


if __name__ == "__main__":
    if len(sys.argv) >= 4 and sys.argv[3] == "--check-dump":
        sys.exit(check_dump(sys.argv[1], sys.argv[2]))
    if len(sys.argv) < 3:
        sys.exit(__doc__)
    main(sys.argv[1], sys.argv[2], "--quick" in sys.argv)
