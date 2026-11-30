"""Golden vectors for Pilot's segment-link geometry, made by running ZOMBI.exe's own code.

    python3 tools/pilot_edge_golden.py <ZOMBI.exe> tools/pilot_edge_golden.txt

Each routine is called under Unicorn (an x86 emulator; pip install unicorn pefile numpy) on invented
triangles and segments, with cases that put it in each of its branches (an end on an edge, a segment
along an edge, a crossing, touching ends, a segment past the ends). The file is the input of
`zd_nav --edge-golden-check` (tools/regress.sh, nav_edge_geometry), which runs the engine's routine
on the same input and compares every output to the bit. Line format:

    <routine> <n in> <in words...> <n out> <out words...>

(every number a float's or integer's bits in hex). Routines:

    tri   0x406EA0 point in triangle            in: v0 v1 v2 p (4 each), eps         out: result
    isx   0x406FF0 segments crossed in XY       in: a b c d                          out: result, point
    cls   0x407690 nearest on a segment         in: p a b                            out: dist2, point, t
    cov   0x44D8E0 a point against a segment    in: a b c, count, last (4), l        out: result, count, last
    ovl   0x44DA90 two segments overlap         in: a b v0 v1, len, elen             out: result
    clip  0x44ECE0 a segment out of a triangle  in: a b dir, len, v0 v1 v2, count, held points (2x4)
                                                                                     out: result, count, points (2x4)
    box   0x401B30 the box about a segment      in: start dir len radius             out: centre, axes (3x4), half extents
    sat   0x409690 a triangle against a box     in: centre, axes (3x4), half, v0 v1 v2  out: result

Nothing of the game's data is in the file: only numbers the exe's code makes of invented shapes.
"""
import math
import random
import struct
import sys

import numpy as np
import pefile
from unicorn import Uc, UC_ARCH_X86, UC_MODE_32, UC_PROT_ALL
from unicorn.x86_const import *

STACK_TOP = 0x20000000
STACK_SIZE = 0x100000
HEAP = 0x30000000
RET = 0x7F000000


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
        uc.mem_write(RET, b'\xf4')
        try:
            uc.reg_write(UC_X86_REG_CR0, uc.reg_read(UC_X86_REG_CR0) & ~4 | 2)
            uc.reg_write(UC_X86_REG_CR4, uc.reg_read(UC_X86_REG_CR4) | 0x600)
        except Exception:
            pass
        self.heap_top = HEAP
        # the lane masks and the identity rows Pilot loads through (set at start-up in the exe)
        self.write_floats(0xDF82D0, [1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1])

    def alloc(self, nbytes, align=16):
        self.heap_top = (self.heap_top + align - 1) & ~(align - 1)
        p = self.heap_top
        self.heap_top += nbytes
        return p

    def write_floats(self, addr, vals):
        self.uc.mem_write(addr, struct.pack('<%df' % len(vals), *vals))

    def write_u32(self, addr, vals):
        self.uc.mem_write(addr, struct.pack('<%dI' % len(vals), *vals))

    def read_u32(self, addr, n):
        return list(struct.unpack('<%dI' % n, bytes(self.uc.mem_read(addr, 4 * n))))

    def put_vec(self, bits4):
        p = self.alloc(16)
        self.write_u32(p, bits4)
        return p

    def call(self, addr, args, ecx=None, edx=None, xmm3=None, limit=2000000):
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
        if edx is not None:
            uc.reg_write(UC_X86_REG_EDX, edx)
        if xmm3 is not None:
            uc.reg_write(UC_X86_REG_XMM3, xmm3)
        try:
            uc.reg_write(UC_X86_REG_MXCSR, 0x1F80)
        except Exception:
            pass
        uc.emu_start(addr, RET, count=limit)
        return uc.reg_read(UC_X86_REG_EAX)

    def xmm0_float(self):
        v = self.uc.reg_read(UC_X86_REG_XMM0)
        return v & 0xFFFFFFFF


def fb(x):
    return struct.unpack('<I', struct.pack('<f', x))[0]


def bf(b):
    return struct.unpack('<f', struct.pack('<I', b))[0]


def vb(v, w=0.0):
    return [fb(v[0]), fb(v[1]), fb(v[2]), fb(w)]


rng = random.Random(20261111)


def rv(scale=10.0):
    return [rng.uniform(-scale, scale) for _ in range(3)]


def lerp(a, b, t):
    return [a[i] + (b[i] - a[i]) * t for i in range(3)]


def line(name, ins, outs):
    return "%s %d %s %d %s" % (name, len(ins), " ".join("%08X" % x for x in ins), len(outs),
                               " ".join("%08X" % x for x in outs))


def case_triangle():
    """A random triangle, mostly flat-ish and horizontal like the navmesh's."""
    a = rv(8)
    b = [a[0] + rng.uniform(0.3, 4), a[1] + rng.uniform(-3, 3), a[2] + rng.uniform(-0.3, 0.3)]
    c = [a[0] + rng.uniform(-3, 3), a[1] + rng.uniform(0.3, 4), a[2] + rng.uniform(-0.3, 0.3)]
    return [a, b, c]


def gen(e, count):
    out = []
    f32 = np.float32
    # --- tri
    for _ in range(count):
        v = case_triangle()
        mode = rng.randrange(6)
        if mode == 0:
            p = lerp(lerp(v[0], v[1], rng.random()), v[2], rng.random())
        elif mode == 1:
            p = lerp(v[0], v[1], rng.uniform(-0.2, 1.2))  # along an edge, past its ends
        elif mode == 2:
            p = v[rng.randrange(3)]
        elif mode == 3:
            p = [x + rng.uniform(-0.01, 0.01) for x in lerp(v[0], v[2], rng.random())]
        else:
            p = rv(8)
        eps = bf(0x358637BD)
        pv = e.put_vec(vb(p)); a0 = e.put_vec(vb(v[0])); a1 = e.put_vec(vb(v[1])); a2 = e.put_vec(vb(v[2]))
        r = e.call(0x406EA0, [a2, pv, fb(eps)], ecx=a0, edx=a1) & 0xFF
        out.append(line("tri", vb(v[0]) + vb(v[1]) + vb(v[2]) + vb(p) + [fb(eps)], [r]))
    # --- isx
    for _ in range(count):
        a = rv(6); b = rv(6)
        mode = rng.randrange(5)
        if mode == 0:
            c = lerp(a, b, rng.random()); d = [c[0] + rng.uniform(-3, 3), c[1] + rng.uniform(-3, 3), rng.uniform(-1, 1)]
            c = [c[0] - (d[0] - c[0]), c[1] - (d[1] - c[1]), c[2]]
        elif mode == 1:
            c = lerp(a, b, rng.random()); d = rv(6)
        elif mode == 2:
            c = [a[0] + 1, a[1], 0]; d = [b[0] + 1, b[1], 0]  # parallel
        elif mode == 3:
            c = a; d = rv(6)  # touching at an end
        else:
            c = rv(6); d = rv(6)
        pa, pb, pc, pd = (e.put_vec(vb(x)) for x in (a, b, c, d))
        outp = e.put_vec([0, 0, 0, 0])
        r = e.call(0x406FF0, [pc, pd, outp], ecx=pa, edx=pb) & 0xFF
        out.append(line("isx", vb(a) + vb(b) + vb(c) + vb(d), [r] + e.read_u32(outp, 4)))
    # --- cls
    for _ in range(count):
        a = rv(6); b = rv(6)
        mode = rng.randrange(5)
        if mode == 0:
            p = lerp(a, b, rng.random())
        elif mode == 1:
            p = lerp(a, b, rng.uniform(-0.5, 1.5))
        elif mode == 2:
            p = a
        elif mode == 3:
            p = b
        else:
            p = rv(8)
        pp, pa, pb = (e.put_vec(vb(x)) for x in (p, a, b))
        outp = e.put_vec([0, 0, 0, 0]); tp = e.alloc(16)
        e.write_u32(tp, [0, 0, 0, 0])
        e.call(0x407690, [pa, pb, tp], ecx=outp, edx=pp)
        d2 = e.xmm0_float()
        out.append(line("cls", vb(p) + vb(a) + vb(b), [d2] + e.read_u32(outp, 4) + e.read_u32(tp, 1)))
    # --- cov and ovl
    for _ in range(count * 2):
        a = rv(5); b = [a[i] + rng.uniform(-6, 6) for i in range(3)]
        mode = rng.randrange(7)
        t = rng.random()
        if mode == 0: c = lerp(a, b, t)
        elif mode == 1: c = lerp(a, b, rng.uniform(-0.3, 1.3))
        elif mode == 2: c = a
        elif mode == 3: c = b
        elif mode == 4: c = lerp(a, b, rng.choice([0.001, 0.01, 0.02, 0.99, 0.999]))
        elif mode == 5: c = [x + rng.uniform(-0.002, 0.002) for x in lerp(a, b, t)]
        else: c = rv(5)
        l = math.sqrt(sum((b[i] - a[i]) ** 2 for i in range(3)))
        last = rng.choice([[0, 0, 0], a, b, c])
        cnt = rng.choice([0, 0, 1])
        pa, pb, pc = (e.put_vec(vb(x)) for x in (a, b, c))
        lastp = e.put_vec(vb(last)); cntp = e.alloc(16)
        e.write_u32(cntp, [cnt, 0, 0, 0])
        r = e.call(0x44D8E0, [pa, pb, pc, cntp, lastp], xmm3=fb(l)) & 0xFF
        out.append(line("cov", vb(a) + vb(b) + vb(c) + [cnt] + vb(last) + [fb(l)],
                        [r, e.read_u32(cntp, 1)[0] & 0xFF] + e.read_u32(lastp, 4)))
    for _ in range(count):
        a = rv(5); b = [a[i] + rng.uniform(-6, 6) for i in range(3)]
        mode = rng.randrange(4)
        if mode == 0:  # an edge along the segment, overlapping
            t0, t1 = sorted([rng.uniform(-0.5, 1.5), rng.uniform(-0.5, 1.5)])
            v0 = lerp(a, b, t0); v1 = lerp(a, b, t1)
        elif mode == 1:
            v0 = lerp(a, b, rng.uniform(0, 1)); v1 = rv(5)
        elif mode == 2:
            v0 = a; v1 = lerp(a, b, rng.choice([0.5, 1.0, 1.5, -0.5]))
        else:
            v0 = rv(5); v1 = rv(5)
        l = math.sqrt(sum((b[i] - a[i]) ** 2 for i in range(3)))
        el = math.sqrt(sum((v1[i] - v0[i]) ** 2 for i in range(3)))
        pa, pb, p0, p1 = (e.put_vec(vb(x)) for x in (a, b, v0, v1))
        r = e.call(0x44DA90, [pa, pb, p0, p1, fb(el)], xmm3=fb(l)) & 0xFF
        out.append(line("ovl", vb(a) + vb(b) + vb(v0) + vb(v1) + [fb(l), fb(el)], [r]))
    # --- clip
    for _ in range(count * 3):
        v = case_triangle()
        mode = rng.randrange(8)
        if mode == 0:  # through the triangle
            a = lerp(v[0], v[1], rng.random()); b = lerp(v[2], v[1], rng.random())
            a = [a[0] + (a[0] - b[0]) * 0.4, a[1] + (a[1] - b[1]) * 0.4, a[2]]
            b = [b[0] + (b[0] - a[0]) * 0.4, b[1] + (b[1] - a[1]) * 0.4, b[2]]
        elif mode == 1:  # along an edge, longer than it
            e0 = rng.randrange(3)
            a = lerp(v[e0], v[(e0 + 1) % 3], rng.uniform(-0.4, 0.4)); b = lerp(v[e0], v[(e0 + 1) % 3], rng.uniform(0.6, 1.4))
        elif mode == 2:  # along an edge, inside it
            e0 = rng.randrange(3)
            t0, t1 = sorted([rng.uniform(0.05, 0.95), rng.uniform(0.05, 0.95)])
            a = lerp(v[e0], v[(e0 + 1) % 3], t0); b = lerp(v[e0], v[(e0 + 1) % 3], t1)
        elif mode == 3:  # one end inside
            a = lerp(lerp(v[0], v[1], rng.random()), v[2], rng.random()); b = [rng.uniform(-9, 9), rng.uniform(-9, 9), v[0][2]]
        elif mode == 4:  # near an edge, a few mm off
            e0 = rng.randrange(3)
            a = lerp(v[e0], v[(e0 + 1) % 3], rng.uniform(-0.2, 0.5)); b = lerp(v[e0], v[(e0 + 1) % 3], rng.uniform(0.5, 1.2))
            off = rng.uniform(-0.004, 0.004)
            a = [a[0] + off, a[1] + off, a[2]]; b = [b[0] + off, b[1] + off, b[2]]
        elif mode == 5:  # through a vertex
            a = [v[0][0] - 2, v[0][1] - 1, v[0][2]]; b = [v[0][0] + 3, v[0][1] + 1.5, v[0][2]]
        elif mode == 6:  # an end on a vertex
            a = v[rng.randrange(3)]; b = rv(8)
        else:
            a = rv(8); b = rv(8)
        d = [b[i] - a[i] for i in range(3)]
        ln = math.sqrt(sum(x * x for x in d))
        if ln < 1e-4:
            continue
        dn = [x / ln for x in d]
        cnt0 = rng.choice([0, 0, 0, 1])
        held = [rv(1), rv(1)]
        if cnt0 == 1:
            held[0] = rng.choice([a, b, v[0], v[1], lerp(a, b, 0.5)])
        pa, pb, pdir = (e.put_vec(vb(x)) for x in (a, b, dn))
        pv = e.alloc(48)
        e.write_u32(pv, vb(v[0]) + vb(v[1]) + vb(v[2]))
        cntp = e.alloc(16); e.write_u32(cntp, [cnt0, 0, 0, 0])
        rec = e.alloc(64); e.write_u32(rec, [0] * 4 + vb(held[0]) + vb(held[1]))
        r = e.call(0x44ECE0, [pa, pb, pdir, fb(ln), pv, cntp, rec]) & 0xFF
        outw = e.read_u32(rec + 16, 8)
        out.append(line("clip", vb(a) + vb(b) + vb(dn) + [fb(ln)] + vb(v[0]) + vb(v[1]) + vb(v[2]) + [cnt0] +
                        vb(held[0]) + vb(held[1]), [r, e.read_u32(cntp, 1)[0] & 0xFF] + outw))
    # --- box
    for _ in range(count):
        s = rv(30)
        mode = rng.randrange(5)
        if mode == 0: en = [s[0] + rng.uniform(-9, 9), s[1] + rng.uniform(-9, 9), s[2] + rng.uniform(-1, 1)]
        elif mode == 1: en = [s[0], s[1], s[2] + rng.uniform(1, 9)]  # vertical
        elif mode == 2: en = [s[0], s[1], s[2] - rng.uniform(1, 9)]
        elif mode == 3: en = [s[0] + rng.uniform(-0.01, 0.01), s[1] + rng.uniform(-0.01, 0.01), s[2] + rng.uniform(1, 5)]
        else: en = [s[0] + rng.uniform(-0.03, 0.03), s[1] + rng.uniform(-0.03, 0.03), s[2] + rng.uniform(-0.03, 0.03)]
        d = [en[i] - s[i] for i in range(3)]
        ln = math.sqrt(sum(x * x for x in d))
        if ln < 1e-4:
            continue
        rad = rng.choice([0.5, 0.375, 0.6, 0.02, 1.2])
        dn = [x / ln for x in d]
        # the engine computes the direction from the two float points, as 0x44D2F0 does: sqrt of the
        # dot, divide each lane; the golden takes the same inputs
        pstart = e.put_vec(vb(s)); pdir = e.put_vec(vb(dn)); plen = e.put_vec([fb(ln), 0, 0, 0])
        prad = e.put_vec([fb(rad), 0, 0, 0]); pout = e.alloc(0x100)
        e.call(0x401B30, [prad, pstart, pdir], ecx=pout, edx=plen)
        w = e.read_u32(pout, 20)
        out.append(line("box", vb(s) + vb(dn) + [fb(ln), fb(rad)], w))
    # --- sat: boxes the exe makes (0x401B30) against triangles near them
    n = 0
    while n < count * 4:
        s = rv(10)
        en = [s[0] + rng.uniform(-6, 6), s[1] + rng.uniform(-6, 6), s[2] + rng.uniform(-2, 2)]
        d = [en[i] - s[i] for i in range(3)]
        ln = math.sqrt(sum(x * x for x in d))
        if ln < 0.1:
            continue
        rad = rng.choice([0.5, 0.375, 0.2])
        dn = [x / ln for x in d]
        pstart = e.put_vec(vb(s)); pdir = e.put_vec(vb(dn)); plen = e.put_vec([fb(ln), 0, 0, 0])
        prad = e.put_vec([fb(rad), 0, 0, 0]); pout = e.alloc(0x100)
        e.call(0x401B30, [prad, pstart, pdir], ecx=pout, edx=plen)
        w = e.read_u32(pout, 20)
        f = [bf(x) for x in w]
        centre = f[0:3]; axes = [f[4:7], f[8:11], f[12:15]]; half = f[16:19]
        mn = [centre[i] - axes[0][i] * half[0] - axes[1][i] * half[1] - axes[2][i] * half[2] for i in range(3)]
        mx = [centre[i] + axes[0][i] * half[0] + axes[1][i] * half[1] + axes[2][i] * half[2] for i in range(3)]
        # the triangle: around a point of the box's surroundings
        t = [rng.uniform(0, 1) for _ in range(3)]
        base = [centre[i] + rng.uniform(-1, 1) * (half[0] + 1.5) * axes[0][i] + rng.uniform(-1, 1) * (half[1] + 1.5) * axes[1][i] +
                rng.uniform(-1, 1) * (half[2] + 1.5) * axes[2][i] for i in range(3)]
        tri = [[base[i] + rng.uniform(-2, 2) for i in range(3)] for _ in range(3)]
        mat = e.alloc(64)
        e.write_u32(mat, w[4:8] + w[8:12] + w[12:16] + w[0:4])
        ext = e.alloc(16); e.write_u32(ext, w[16:20])
        pmn = e.put_vec(vb(mn)); pmx = e.put_vec(vb(mx))
        p0, p1, p2 = (e.put_vec(vb(x)) for x in tri)
        r = e.call(0x409690, [p2, mat, ext, pmn, pmx], ecx=p0, edx=p1) & 0xFF
        out.append(line("sat", w[0:4] + w[4:8] + w[8:12] + w[12:16] + w[16:20] + vb(tri[0]) + vb(tri[1]) + vb(tri[2]), [r]))
        n += 1
    # --- tdist (after the others: the random stream of the lines above is unchanged)
    out += gen_triangle_distance(e, count * 4)
    return out


def gen_triangle_distance(e, count):
    """0x407B00, the point-triangle distance (squared) the nav mesh's nearest-triangle search uses: ecx = the
    point, edx = the first vertex, the stack the second and third (the base of Eberly's s and t) and a flag; the answer is
    xmm0's float. The points are put in each of Eberly's seven regions (inside, past each edge, past each vertex),
    and the triangles include the degenerate ones (collinear or coincident vertices, a sliver, a tiny one)."""
    out = []
    for i in range(count):
        mode = i % 10
        v = case_triangle()
        if mode == 8:  # a sliver: the third vertex almost on the first two's line
            v[2] = [v[0][k] + (v[1][k] - v[0][k]) * 0.5 + rng.uniform(-1e-4, 1e-4) for k in range(3)]
        elif mode == 9:  # collinear, coincident or tiny
            kind = rng.randrange(5)
            if kind == 0:
                v[2] = lerp(v[0], v[1], rng.random())
            elif kind == 1:
                v[1] = list(v[0])
            elif kind == 2:
                v[2] = list(v[0])
            elif kind == 3:
                v[2] = list(v[1])
            else:
                v = [[v[0][k] + rng.uniform(-3e-4, 3e-4) for k in range(3)] for _ in range(3)]
        pick = rng.randrange(8)
        if pick == 0:  # inside (region 0)
            u, w = rng.random(), rng.random()
            if u + w > 1:
                u, w = 1 - u, 1 - w
            p = [v[2][k] + (v[0][k] - v[2][k]) * u + (v[1][k] - v[2][k]) * w + rng.uniform(-0.3, 0.3) * (k == 2)
                 for k in range(3)]
        elif pick == 1:  # past the edge v0-v1 (region 1)
            m = lerp(v[0], v[1], rng.uniform(0.05, 0.95))
            p = [m[k] + (m[k] - v[2][k]) * rng.uniform(0.05, 2) + rng.uniform(-0.2, 0.2) * (k == 2) for k in range(3)]
        elif pick == 2:  # past the edge v0-v2 (region 3 or 5)
            m = lerp(v[0], v[2], rng.uniform(0.05, 0.95))
            p = [m[k] + (m[k] - v[1][k]) * rng.uniform(0.05, 2) for k in range(3)]
        elif pick == 3:  # past the edge v1-v2
            m = lerp(v[1], v[2], rng.uniform(0.05, 0.95))
            p = [m[k] + (m[k] - v[0][k]) * rng.uniform(0.05, 2) for k in range(3)]
        elif pick == 4:  # past a vertex
            a = rng.randrange(3)
            p = [v[a][k] + (v[a][k] - v[(a + 1) % 3][k]) * rng.uniform(0, 2) + (v[a][k] - v[(a + 2) % 3][k]) * rng.uniform(0, 2)
                 for k in range(3)]
        elif pick == 5:  # on a vertex or an edge
            p = v[rng.randrange(3)] if rng.random() < 0.5 else lerp(v[0], v[1], rng.random())
        elif pick == 6:  # above or below the plane
            u, w = rng.random(), rng.random()
            if u + w > 1:
                u, w = 1 - u, 1 - w
            p = [v[2][k] + (v[0][k] - v[2][k]) * u + (v[1][k] - v[2][k]) * w for k in range(3)]
            p[2] += rng.choice([-1, 1]) * rng.uniform(0.001, 5)
        else:
            p = rv(12)
        pp, p0, p1, p2 = (e.put_vec(vb(x)) for x in (p, v[0], v[1], v[2]))
        for far in (0, 1):  # the fourth argument: a degenerate triangle answers 999900032 (1) or its real distance (0)
            e.call(0x407B00, [p1, p2, far], ecx=pp, edx=p0)
            out.append(line("tdist", vb(p) + vb(v[0]) + vb(v[1]) + vb(v[2]) + [far], [e.xmm0_float()]))
    return out


def main():
    exe, dest = sys.argv[1], sys.argv[2]
    e = Emu(exe)
    lines = gen(e, 160)
    with open(dest, "w") as f:
        f.write("\n".join(lines) + "\n")
    print(len(lines), "cases ->", dest)


if __name__ == "__main__":
    main()
