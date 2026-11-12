"""Golden vectors for MOTION's triangle-against-box overlap test (0x8CD280), made by running ZOMBI.exe's own code.

    python3 tools/motion_tribox_golden.py <ZOMBI.exe> tools/motion_tribox_golden.txt [count]

The routine (the separating-axis test the library's mesh-box overlap, 0x91EE90, runs on each triangle
in the box's frame: the nine edge-by-axis tests, the box's three axes, then the triangle's plane) is
called under Unicorn (an x86 emulator; pip install unicorn pefile numpy) on random triangles and boxes,
with cases that put the triangle in each of its branches: touching a face, an edge or a corner exactly
(coordinates on a 1/8 grid, where the comparisons tie), axis-aligned edges (the zero components of the
cross products), coplanar with a face, degenerate (a point, a segment), huge and tiny. The file is the
input of `zd_physics --motion-tribox-check` (tools/regress.sh, motion_tribox), which runs the engine's
routine on the same input and compares every answer. Line format:

    <p0: 3 hex words> <p1> <p2> <half extents> | <0 or 1>

(floats as hex bits; the points' and half extents' w lanes are zero, as the mesh routine masks them).
Nothing of the game's data is in the file: only numbers the exe's code makes of invented triangles.
"""
import random
import struct
import sys

import pefile
from unicorn import Uc, UC_ARCH_X86, UC_MODE_32, UC_PROT_ALL
from unicorn.x86_const import *

STACK_TOP = 0x20000000
STACK_SIZE = 0x100000
HEAP = 0x30000000
RET = 0x7F000000
ROUTINE = 0x8CD280


class Emu:
    def __init__(self, exe):
        pe = pefile.PE(exe)
        self.base = pe.OPTIONAL_HEADER.ImageBase
        self.uc = Uc(UC_ARCH_X86, UC_MODE_32)
        uc = self.uc
        size = (pe.OPTIONAL_HEADER.SizeOfImage + 0xFFF) & ~0xFFF
        uc.mem_map(self.base, size, UC_PROT_ALL)
        for sec in pe.sections:
            uc.mem_write(self.base + sec.VirtualAddress, sec.get_data())
        uc.mem_map(STACK_TOP - STACK_SIZE, STACK_SIZE, UC_PROT_ALL)
        uc.mem_map(HEAP, 0x100000, UC_PROT_ALL)
        uc.mem_map(RET, 0x1000, UC_PROT_ALL)
        uc.mem_write(RET, b'\xf4')  # hlt
        try:
            uc.reg_write(UC_X86_REG_CR0, uc.reg_read(UC_X86_REG_CR0) & ~4 | 2)
            uc.reg_write(UC_X86_REG_CR4, uc.reg_read(UC_X86_REG_CR4) | 0x600)
        except Exception:
            pass
        self.heap_top = HEAP
        # DAT_00DB5B20: the lane mask the library loads vectors through (x y z kept, w cleared)
        uc.mem_write(0xDB5B20, struct.pack('<4I', 0xFFFFFFFF, 0xFFFFFFFF, 0xFFFFFFFF, 0))

    def alloc(self, nbytes, align=16):
        self.heap_top = (self.heap_top + align - 1) & ~(align - 1)
        p = self.heap_top
        self.heap_top += nbytes
        return p

    def call(self, addr, args, ecx=0, limit=2000000):
        uc = self.uc
        sp = (STACK_TOP - 0x1000) & ~0xF
        for a in reversed(args):
            sp -= 4
            uc.mem_write(sp, struct.pack('<I', a & 0xFFFFFFFF))
        sp -= 4
        uc.mem_write(sp, struct.pack('<I', RET))
        uc.reg_write(UC_X86_REG_ESP, sp)
        uc.reg_write(UC_X86_REG_EBP, 0)
        uc.reg_write(UC_X86_REG_ECX, ecx)
        try:
            uc.reg_write(UC_X86_REG_MXCSR, 0x1F80)
        except Exception:
            pass
        uc.emu_start(addr, RET, count=limit)
        return uc.reg_read(UC_X86_REG_EAX)


rng = random.Random(8280)


def bits(x):
    return struct.unpack('<I', struct.pack('<f', x))[0]


def f32(x):
    return struct.unpack('<f', struct.pack('<f', x))[0]


def grid(lo, hi):
    return rng.randint(int(lo * 8), int(hi * 8)) / 8.0


def make_case(i):
    mode = i % 12
    h = [rng.uniform(0.1, 2.0) for _ in range(3)]
    if mode in (0, 1):  # on the 1/8 grid: ties
        h = [rng.randint(1, 12) / 8.0 for _ in range(3)]
        pts = [[grid(-2.5, 2.5) for _ in range(3)] for _ in range(3)]
    elif mode == 2:  # near the box, random
        pts = [[rng.uniform(-1.6, 1.6) * h[k] for k in range(3)] for _ in range(3)]
    elif mode == 3:  # a face's plane, the triangle in it
        ax = rng.randint(0, 2)
        sgn = rng.choice([-1, 1])
        pts = [[rng.uniform(-2, 2) * h[k] for k in range(3)] for _ in range(3)]
        for p in pts:
            p[ax] = sgn * h[ax]
    elif mode == 4:  # a vertex exactly on a corner
        pts = [[rng.uniform(-3, 3) for _ in range(3)] for _ in range(3)]
        pts[0] = [rng.choice([-1, 1]) * h[k] for k in range(3)]
    elif mode == 5:  # axis-aligned edges
        o = [rng.uniform(-1.5, 1.5) * h[k] for k in range(3)]
        a, b = rng.sample(range(3), 2)
        p1 = list(o)
        p2 = list(o)
        p1[a] += rng.uniform(-2, 2)
        p2[b] += rng.uniform(-2, 2)
        pts = [o, p1, p2]
    elif mode == 6:  # degenerate: a point or a segment
        p = [rng.uniform(-1.5, 1.5) * h[k] for k in range(3)]
        q = [rng.uniform(-1.5, 1.5) * h[k] for k in range(3)]
        pts = [p, p, p] if rng.random() < 0.5 else [p, q, p]
    elif mode == 7:  # huge, around the box
        pts = [[rng.uniform(-300, 300) for _ in range(3)] for _ in range(3)]
    elif mode == 8:  # tiny, near a face
        c = [rng.choice([-1, 0, 1]) * h[k] for k in range(3)]
        pts = [[c[k] + rng.uniform(-1e-3, 1e-3) for k in range(3)] for _ in range(3)]
    elif mode == 9:  # skimming an edge of the box
        a = rng.randint(0, 2)
        c = [rng.choice([-1, 1]) * h[k] for k in range(3)]
        pts = [list(c), list(c), list(c)]
        pts[0][a] -= rng.uniform(0.2, 3)
        pts[1][a] += rng.uniform(0.2, 3)
        d = [rng.uniform(-1, 1) for _ in range(3)]
        d[a] = 0
        pts[2] = [c[k] + d[k] * rng.uniform(0.1, 2) for k in range(3)]
    else:  # random, in a wide range
        pts = [[rng.uniform(-3, 3) for _ in range(3)] for _ in range(3)]
    return [[f32(v) for v in p] for p in pts], [f32(v) for v in h]


def main():
    exe = sys.argv[1]
    out = sys.argv[2]
    count = int(sys.argv[3]) if len(sys.argv) > 3 else 6000
    e = Emu(exe)
    pa = [e.alloc(16) for _ in range(4)]
    lines = []
    yes = 0
    for i in range(count):
        pts, h = make_case(i)
        for k in range(3):
            e.uc.mem_write(pa[k], struct.pack('<4f', *pts[k], 0.0))
        e.uc.mem_write(pa[3], struct.pack('<4f', *h, 0.0))
        r = e.call(ROUTINE, [pa[0], pa[1], pa[2], pa[3]]) & 0xFF
        r = 1 if r else 0
        yes += r
        words = ' '.join('%08x' % bits(v) for p in pts for v in p) + ' ' + ' '.join('%08x' % bits(v) for v in h)
        lines.append('%s | %d' % (words, r))
    with open(out, 'w') as f:
        f.write('\n'.join(lines) + '\n')
    print('%d cases, %d overlapping' % (count, yes))


main()
