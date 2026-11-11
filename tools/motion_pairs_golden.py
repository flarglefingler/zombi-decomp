"""Golden vectors for MOTION's narrowphase pair routines, made by running ZOMBI.exe's own code.

    python3 tools/motion_pairs_golden.py <ZOMBI.exe> tools/motion_pairs_golden.txt ss sc cc

Each routine (ss sphere-sphere 0x925C90, sc sphere-capsule 0x926680, cc capsule-capsule 0x92D100) is
called under Unicorn (an x86 emulator; pip install unicorn pefile numpy) on random shapes and frames,
with cases that put the pair in each of its branches (tangent, coincident, on the axis, parallel,
anti-parallel, end to end, crossing). The file is the input of `zd_physics --motion-pairs-check`
(tools/regress.sh, motion_pairs), which runs the engine's routine on the same input and compares
every contact to the bit. Line format:

    <routine> <shape parameters> | <frame A: 16 floats> | <frame B: 16 floats> | <count> <12 words per contact>

(all as hex float bits; a frame is the rows X, Y, Z, T of four lanes. The engine's frames carry
random numbers in the w lanes, which the exe's pair wrappers mask off; the exe's copy has zeros.)
Nothing of the game's data is in the file: only numbers the exe's code makes of invented shapes.
"""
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
            data = sec.get_data()
            uc.mem_write(self.base + sec.VirtualAddress, data)
        uc.mem_map(STACK_TOP - STACK_SIZE, STACK_SIZE, UC_PROT_ALL)
        uc.mem_map(HEAP, 0x100000, UC_PROT_ALL)
        uc.mem_map(RET, 0x1000, UC_PROT_ALL)
        uc.mem_write(RET, b'\xf4')  # hlt
        # enable SSE: CR0.EM = 0, CR4.OSFXSR
        try:
            uc.reg_write(UC_X86_REG_CR0, uc.reg_read(UC_X86_REG_CR0) & ~4 | 2)
            uc.reg_write(UC_X86_REG_CR4, uc.reg_read(UC_X86_REG_CR4) | 0x600)
        except Exception:
            pass
        self.heap_top = HEAP
        # DAT_00DB5B20: the lane mask the library loads vectors through (x y z kept, w cleared)
        self.write_u32(0xDB5B20, [0xFFFFFFFF, 0xFFFFFFFF, 0xFFFFFFFF, 0])

    def alloc(self, nbytes, align=16):
        self.heap_top = (self.heap_top + align - 1) & ~(align - 1)
        p = self.heap_top
        self.heap_top += nbytes
        return p

    def write_floats(self, addr, vals):
        self.uc.mem_write(addr, struct.pack('<%df' % len(vals), *vals))

    def read_floats(self, addr, n):
        return list(struct.unpack('<%df' % n, bytes(self.uc.mem_read(addr, 4 * n))))

    def read_u32(self, addr, n):
        return list(struct.unpack('<%dI' % n, bytes(self.uc.mem_read(addr, 4 * n))))

    def write_u32(self, addr, vals):
        self.uc.mem_write(addr, struct.pack('<%dI' % len(vals), *vals))

    def call(self, addr, args, ecx=None, limit=2000000):
        uc = self.uc
        sp = STACK_TOP - 0x1000
        sp &= ~0xF
        for a in reversed(args):
            sp -= 4
            uc.mem_write(sp, struct.pack('<I', a & 0xFFFFFFFF))
        sp -= 4
        uc.mem_write(sp, struct.pack('<I', RET))
        uc.reg_write(UC_X86_REG_ESP, sp)
        uc.reg_write(UC_X86_REG_EBP, 0)
        if ecx is not None:
            uc.reg_write(UC_X86_REG_ECX, ecx)
        # MXCSR default
        try:
            uc.reg_write(UC_X86_REG_MXCSR, 0x1F80)
        except Exception:
            pass
        uc.emu_start(addr, RET, count=limit)
        return uc.reg_read(UC_X86_REG_EAX)


f32 = np.float32
rng = random.Random(1234)


def u32(x):
    return struct.unpack('<I', struct.pack('<f', x))[0]


def rot(axis, ang):
    a = np.array(axis, dtype=np.float64)
    a /= np.linalg.norm(a)
    c, s = np.cos(ang), np.sin(ang)
    x, y, z = a
    m = np.array([[c + x*x*(1-c), x*y*(1-c) - z*s, x*z*(1-c) + y*s],
                  [y*x*(1-c) + z*s, c + y*y*(1-c), y*z*(1-c) - x*s],
                  [z*x*(1-c) - y*s, z*y*(1-c) + x*s, c + z*z*(1-c)]])
    return m.astype(np.float32)  # columns are the axes; rows of the frame are the axes: use the transpose


def rand_rot():
    ax = [rng.uniform(-1, 1) for _ in range(3)] or [0, 0, 1]
    if sum(abs(v) for v in ax) < 1e-3: ax = [0, 0, 1]
    return rot(ax, rng.uniform(0, 6.2831853)).T  # rows = axes


def frame(R, t):
    return [float(R[0][0]), float(R[0][1]), float(R[0][2]), 0.0,
            float(R[1][0]), float(R[1][1]), float(R[1][2]), 0.0,
            float(R[2][0]), float(R[2][1]), float(R[2][2]), 0.0,
            float(t[0]), float(t[1]), float(t[2]), 0.0]


IDENT = np.eye(3, dtype=np.float32)


def run(e, addr, shapes, fa, fb):
    """shapes: list of float lists (A data, B data). returns (count, [contacts as 12 u32])."""
    pa = e.alloc(16); pb = e.alloc(16)
    A = e.alloc(64); B = e.alloc(64)
    out = e.alloc(0x30 * 4)
    e.write_floats(pa, shapes[0] + [0.0] * (4 - len(shapes[0])))
    e.write_floats(pb, shapes[1] + [0.0] * (4 - len(shapes[1])))
    e.write_floats(A, fa); e.write_floats(B, fb)
    e.write_u32(out, [0xDEADBEEF] * 48)
    n = e.call(addr, [pa, A, pb, B, out]) & 0xFF
    return n, [e.read_u32(out + 0x30 * i, 12) for i in range(min(n, 4))]


def cases_ss(n):
    out = []
    for i in range(n):
        ra = rng.uniform(0.02, 0.6); rb = rng.uniform(0.02, 0.6)
        mode = i % 6
        if mode == 0:
            d = [0, 0, 0]
        elif mode == 1:  # tangent-ish
            d = [ra + rb, 0, 0]
        else:
            r = rng.uniform(0, 1.3) * (ra + rb)
            v = np.array([rng.gauss(0, 1) for _ in range(3)]); v /= np.linalg.norm(v)
            d = list(v * r)
        ta = [rng.uniform(-50, 50) for _ in range(3)]
        tb = [ta[k] + d[k] for k in range(3)]
        out.append(([ra], [rb], rand_rot(), ta, rand_rot(), tb))
    return out


def cases_sc(n):
    out = []
    for i in range(n):
        rs = rng.uniform(0.02, 0.6); hc = rng.uniform(0.05, 1.0); rc = rng.uniform(0.02, 0.6)
        Rc = rand_rot()
        tc = [rng.uniform(-50, 50) for _ in range(3)]
        mode = i % 8
        axis = Rc[1]
        if mode == 0:  # centre on the axis
            s = rng.uniform(-1.3, 1.3) * hc
            c = [tc[k] + axis[k] * s for k in range(3)]
        elif mode == 1:  # on the axis at the end
            c = [tc[k] + axis[k] * hc for k in range(3)]
        elif mode == 2:  # at the capsule centre
            c = list(tc)
        else:
            s = rng.uniform(-1.5, 1.5) * hc
            v = np.array([rng.gauss(0, 1) for _ in range(3)]); v /= np.linalg.norm(v)
            r = rng.uniform(0, 1.3) * (rs + rc)
            c = [tc[k] + axis[k] * s + v[k] * r for k in range(3)]
        out.append(([rs], [hc, rc], rand_rot(), c, Rc, tc))
    return out


def cases_cc(n):
    out = []
    for i in range(n):
        ha = rng.uniform(0.05, 1.0); ra = rng.uniform(0.02, 0.6)
        hb = rng.uniform(0.05, 1.0); rb = rng.uniform(0.02, 0.6)
        Ra = rand_rot(); Rb = rand_rot()
        ta = [rng.uniform(-50, 50) for _ in range(3)]
        mode = i % 13
        if mode == 10:  # the same line, sliding
            Rb = Ra.copy()
            s = rng.uniform(-1.6, 1.6) * (ha + hb)
            tb = [ta[k] + Ra[1][k] * s for k in range(3)]
        elif mode == 11:  # identical frames
            Rb = Ra.copy()
            tb = list(ta)
        elif mode == 12:  # perpendicular, meeting
            Rb = rand_rot()
            tb = [ta[k] + Ra[1][k] * rng.uniform(-1, 1) * ha for k in range(3)]
        elif mode in (0, 1, 2, 3):  # parallel (and anti-parallel), offset sideways
            Rb = Ra.copy()
            if mode & 1:
                Rb = Rb.copy(); Rb[1] = -Rb[1]; Rb[0] = -Rb[0]
            if mode >= 2:  # nearly parallel
                Rb = (Rb @ rot(rng_axis(), rng.uniform(-0.05, 0.05))).astype(np.float32)
            side = rand_perp(Ra[1])
            r = rng.uniform(0.2, 1.4) * (ra + rb)
            s = rng.uniform(-1.6, 1.6) * (ha + hb)
            tb = [ta[k] + Ra[1][k] * s + side[k] * r for k in range(3)]
        elif mode == 4:  # same axis line, end to end
            Rb = Ra.copy()
            s = rng.uniform(0.8, 1.2) * (ha + hb + ra + rb)
            tb = [ta[k] + Ra[1][k] * s for k in range(3)]
        elif mode == 5:  # crossing at the centres
            tb = list(ta)
        else:
            s = rng.uniform(-1.2, 1.2) * ha
            v = np.array([rng.gauss(0, 1) for _ in range(3)]); v /= np.linalg.norm(v)
            r = rng.uniform(0, 1.4) * (ra + rb + hb)
            tb = [ta[k] + Ra[1][k] * s + v[k] * r for k in range(3)]
        out.append(([ha, ra], [hb, rb], Ra, ta, Rb, tb))
    return out


def rng_axis():
    return [rng.uniform(-1, 1) + 1e-3, rng.uniform(-1, 1), rng.uniform(-1, 1)]


def rand_perp(axis):
    v = np.array([rng.gauss(0, 1) for _ in range(3)], dtype=np.float64)
    a = np.array(axis, dtype=np.float64)
    v -= a * np.dot(v, a)
    v /= np.linalg.norm(v)
    return v


ROUTINES = {'ss': (0x925C90, cases_ss, 60), 'sc': (0x926680, cases_sc, 96), 'cc': (0x92D100, cases_cc, 260)}


def main():
    outp = sys.argv[2]
    names = sys.argv[3:]
    e = Emu(sys.argv[1])
    lines = []
    for name in names:
        addr, gen, count = ROUTINES[name]
        for sa, sb, Ra, ta, Rb, tb in gen(count):
            fa = frame(Ra, ta); fb = frame(Rb, tb)
            n, cs = run(e, addr, [sa, sb], fa, fb)
            # engine frames carry garbage in the w lanes; the exe's wrapper masks them
            fa_e = list(fa); fb_e = list(fb)
            for k in (3, 7, 11, 15):
                fa_e[k] = rng.uniform(-3, 3); fb_e[k] = rng.uniform(-3, 3)
            toks = [name] + [f"{u32(x):08X}" for x in sa + sb] + ['|'] + [f"{u32(x):08X}" for x in fa_e] + ['|'] + \
                   [f"{u32(x):08X}" for x in fb_e] + ['|', str(n)]
            for c in cs:
                toks += [f"{x:08X}" for x in c]
            lines.append(' '.join(toks))
    open(outp, 'w').write('\n'.join(lines) + '\n')
    print(len(lines), 'cases')


if __name__ == '__main__':
    main()
