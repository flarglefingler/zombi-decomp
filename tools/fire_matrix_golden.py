"""Golden cases for FIRe's 16.16 matrices, made by running ZOMBI.exe's own code.

    python3 tools/fire_matrix_golden.py <ZOMBI.exe> tools/fire_matrix_golden.txt [--quick]

FIRe's matrix is six 32-bit integers (docs/formats/fire.md 8.13): a, b, c, d in 16.16 fixed point and the
translation tx, ty in whole units (twips for a node's own matrix, quarter pixels once the stage's matrix is
under it). The exe's concatenation (0xB02EA0), inverse (0xB03510, with 0xB04B70, 0xB02E50, 0xADE030, 0xADC920
and 0xB032E0), point transform (0xB03BC0), vector transform (0xB032E0) and the stage's matrix from the
stage rectangle and the display (0xADF8F0) are run under Unicorn (an x86 emulator; pip install unicorn
pefile) on invented matrices: identity-like ones, the 16.16 scales the movies hold, turned and sheared
ones, zero and huge elements, the extremes of 32 bits. The file is the input of `zd_fire --matrix-check`
(tools/regress.sh, fire_matrix), which runs the engine's fire::Matrix on the same inputs and compares every
word. Nothing of the game's data is in the file. Line format (words are 8 hex digits, two's complement):

    mul <p1 x6> <p2 x6>                 out <6 words>   p1 then p2 (0xB02EA0)
    inv <m x6>                          out <6 words>   (0xB03510)
    pt  <m x6> <x> <y>                  out <x> <y>     (0xB03BC0)
    vec <m x6> <x> <y>                  out <x> <y>     (0xB032E0)
    stage <stage rect x4 (twips)> <display rect x4 (px, 0x80000000 for none)> <shift> <mode> <user matrix x6>
                                        out <6 words>   (0xADF8F0)
    refresh <a b c d>                   out <xscale bits> <yscale bits> <rotation bits> <rotation16> <yRotation16>
                                        (0xAEA030: the script side's scale and rotation from a node's matrix)
    script <pc> <prop 2|3|10> <xscale bits> <yscale bits> <rotation bits> <rotation16> <yRotation16> <value bits>
                                        out <a b c d> <xscale bits> <yscale bits> <rotation bits>
                                        (0xAED0A0: a script sets _xscale, _yscale or _rotation, at the x87 precision pc)
"""
import math
import random
import struct
import sys

from fire_tess_golden import Emu
from unicorn.x86_const import *

M32 = 0xFFFFFFFF
INT_MIN = -0x80000000


def w(x):
    return '%08x' % (x & M32)


def s32(x):
    x &= M32
    return x - (1 << 32) if x & 0x80000000 else x


class Mat:
    def __init__(self, exe):
        self.e = e = Emu(exe)
        self.uc = e.uc
        self.A = e.alloc(0x40)
        self.B = e.alloc(0x40)
        self.C = e.alloc(0x40)
        self.T = e.alloc(0x400)       # the display list (0xADF8F0's this)
        self.D = e.alloc(0x200)       # its device record (+0x12E the quality, +0x131)
        self.R = e.alloc(0x40)        # the stage rectangle
        self.V = e.alloc(0x40)        # the display rectangle
        e.hook(0xADFFE0, lambda em: 0)   # the clip rectangle refresh (a fastcall without stack arguments)
        e.hook(0xB0DF40, lambda em: 0)

    def words(self, addr, n):
        return [s32(v) for v in self.e.read_u32(addr, n)]

    def mul(self, p1, p2):
        e = self.e
        e.write_u32(self.A, p1)
        e.write_u32(self.B, p2)
        e.call(0xB02EA0, [self.A, self.B, self.C])
        return self.words(self.C, 6)

    def inv(self, m):
        e = self.e
        e.write_u32(self.A, m)
        e.write_u32(self.C, [0x7A7A7A7A] * 6)
        e.call(0xB03510, [self.A, self.C])
        return self.words(self.C, 6)

    def pt(self, m, x, y):
        e = self.e
        e.write_u32(self.A, m)
        e.write_u32(self.B, [x, y])
        e.write_u32(self.C, [0x7A7A7A7A] * 2)
        e.call(0xB03BC0, [self.A, self.B, self.C])
        return self.words(self.C, 2)

    def vec(self, m, x, y):
        e = self.e
        e.write_u32(self.A, m)
        e.write_u32(self.B, [x, y])
        e.write_u32(self.C, [0x7A7A7A7A] * 2)
        e.call(0xB032E0, [self.A, self.B, self.C])
        return self.words(self.C, 2)

    def stage(self, stage, disp, shift, mode, user):
        e = self.e
        T = self.T
        e.write_u32(T, [0x7A7A7A7A] * 6)            # the old matrix: anything
        e.write_u32(T + 4 * 0x49, user[:4] + [user[4], user[5]])
        e.w32(T + 4 * 0x5F, 0)
        e.w32(T + 4 * 0x60, self.D)
        e.w32(T + 4 * 0x70, 0)
        e.write_u32(self.R, stage)
        e.write_u32(self.V, disp)
        e.call(0xADF8F0, [self.R, self.V, shift, mode], ecx=T)
        return self.words(T, 6)


CW = {24: 0x7F, 53: 0x27F, 64: 0x37F}


def bits(x):
    return struct.unpack('<Q', struct.pack('<d', x))[0]


def dbl(b):
    return struct.unpack('<d', struct.pack('<Q', b))[0]


class Script:
    """0xAEA030 and 0xAED0A0 on a script object S (+0x28 rotation, +0x30 and +0x38 the scales, +0x78 its node,
    +0x8C and +0x90 the angles) and a node N (+0x34 the matrix)"""

    def __init__(self, mat):
        self.m = mat
        e = mat.e
        self.S = e.alloc(0x200)
        self.N = e.alloc(0x200)
        self.T = e.alloc(0x100)
        self.Z = e.alloc(0x10)
        e.w32(self.S + 0x78, self.N)
        e.w32(self.N + 0x9C, self.T)
        e.w8(self.T + 0x7E, 6)

    def state(self):
        e = self.m.e
        d = struct.unpack('<ddd', bytes(self.m.uc.mem_read(self.S + 0x28, 8)) + bytes(self.m.uc.mem_read(self.S + 0x30, 8)) +
                          bytes(self.m.uc.mem_read(self.S + 0x38, 8)))
        return d  # rotation, xscale, yscale

    def refresh(self, a, b, c, d):
        e = self.m.e
        e.write_u32(self.N + 0x34, [a, b, c, d, 0, 0])
        self.m.uc.reg_write(UC_X86_REG_FPCW, CW[64])
        e.call(0xAEA030, [self.N], ecx=self.S)
        rot, xs, ys = self.state()
        return bits(xs), bits(ys), bits(rot), s32(e.r32(self.S + 0x8C)), s32(e.r32(self.S + 0x90))

    def script(self, pc, prop, xs, ys, rot, rot16, yrot16, value):
        e = self.m.e
        self.m.uc.mem_write(self.S + 0x28, struct.pack('<d', dbl(rot)))
        self.m.uc.mem_write(self.S + 0x30, struct.pack('<d', dbl(xs)))
        self.m.uc.mem_write(self.S + 0x38, struct.pack('<d', dbl(ys)))
        e.w32(self.S + 0x8C, rot16)
        e.w32(self.S + 0x90, yrot16)
        e.write_u32(self.N + 0x34, [1, 2, 3, 4, 5, 6])
        self.m.uc.mem_write(self.Z, struct.pack('<d', 0.0))
        v = e.alloc(16)
        self.m.uc.mem_write(v, struct.pack('<Q', value))
        self.m.uc.reg_write(UC_X86_REG_FPCW, CW[pc])
        e.call(0xAED0A0, [prop, v, self.Z], ecx=self.S)
        r = self.m.words(self.N + 0x34, 4)
        rot_, xs_, ys_ = self.state()
        return r, bits(xs_), bits(ys_), bits(rot_)


def rnd_word(rng, kind):
    if kind == 0:
        return rng.choice([0, 0x10000, -0x10000, 0x8000, 0x20000, 0x4000, 1, -1, 0x7FFFFFFF, INT_MIN, 0xFFFF, 0x10001])
    if kind == 1:
        return rng.randint(-0x40000, 0x40000)
    if kind == 2:
        return rng.randint(-0x2000000, 0x2000000)
    return rng.randint(INT_MIN, 0x7FFFFFFF)


def rnd_matrix(rng):
    k = rng.random()
    if k < 0.25:  # a scale and a translation, as most placements are
        sx = rng.choice([0x10000, 0x8000, 0x20000, 0x1999A, 0x11A3D, 0x4000, 0x226CE, 20480 * 65536 // 37, 0xC000])
        sy = rng.choice([sx, 0x10000, 0x8000, 0x1999A])
        return [sx, 0, 0, sy, rng.randint(-40000, 40000), rng.randint(-40000, 40000)]
    if k < 0.5:   # a rotation with a scale
        import math
        ang = rng.random() * 6.2832
        sc = rng.choice([0.5, 1.0, 1.5, 3.1, 0.07])
        a, b = round(math.cos(ang) * sc * 65536), round(math.sin(ang) * sc * 65536)
        return [a, b, -b, a, rng.randint(-40000, 40000), rng.randint(-40000, 40000)]
    if k < 0.7:   # the stage's matrix: quarter pixels per twip, a whole-pixel translation
        s = rng.choice([13107, 13108, 8738, 17476, 26214, 6553])
        return [s, 0, 0, s, 4 * rng.randint(-400, 1400), 4 * rng.randint(-200, 900)]
    if k < 0.85:
        return [rnd_word(rng, rng.randint(1, 2)) for _ in range(6)]
    return [rnd_word(rng, rng.randint(0, 3)) for _ in range(6)]


def points(rng):
    return [(rng.randint(-40000, 40000), rng.randint(-40000, 40000)) for _ in range(3)] + \
           [(0, 0), (1, 1), (rnd_word(rng, 3), rnd_word(rng, 3)), (25600, 14400)]


def main():
    exe, outfile = sys.argv[1], sys.argv[2]
    quick = '--quick' in sys.argv
    rng = random.Random(0xF1E1)
    m = Mat(exe)
    lines = []
    n = 400 if quick else 1500
    for _ in range(n):
        p1, p2 = rnd_matrix(rng), rnd_matrix(rng)
        lines.append('mul %s %s' % (' '.join(map(w, p1)), ' '.join(map(w, p2))))
        lines.append('out ' + ' '.join(map(w, m.mul(p1, p2))))
    for _ in range(n):
        mm = rnd_matrix(rng)
        lines.append('inv ' + ' '.join(map(w, mm)))
        lines.append('out ' + ' '.join(map(w, m.inv(mm))))
    # chosen inverses: zero elements, singular, shears
    for mm in ([0, 0, 0, 0, 5, 6], [0x10000, 0, 0, 0, 5, 6], [0, 0, 0, 0x10000, 5, 6], [0x10000, 0x10000, 0x10000, 0x10000, 0, 0],
               [0x10000, 0, 0, 0x10000, 0, 0], [0x10000, 0, 0, 0x10000, 123, -456], [1, 0, 0, 1, 7, 7], [0x7FFFFFFF, 0, 0, 0x7FFFFFFF, 1, 1],
               [INT_MIN, 0, 0, INT_MIN, 1, 1], [0, 0x10000, -0x10000, 0, 100, 200], [0x1999A, 0, 0, 0x1999A, 0, 0],
               [3, 5, 7, 11, 13, 17], [0x12345678, 0x1234567, 0x7654321, 0x23456789, 9, 9]):
        lines.append('inv ' + ' '.join(map(w, mm)))
        lines.append('out ' + ' '.join(map(w, m.inv(mm))))
    for _ in range(n // 3):
        mm = rnd_matrix(rng)
        for x, y in points(rng):
            lines.append('pt %s %s %s' % (' '.join(map(w, mm)), w(x), w(y)))
            lines.append('out ' + ' '.join(map(w, m.pt(mm, x, y))))
            lines.append('vec %s %s %s' % (' '.join(map(w, mm)), w(x), w(y)))
            lines.append('out ' + ' '.join(map(w, m.vec(mm, x, y))))
        if len(lines) > 80000 and quick:
            break
    # the stage's matrix: the movies' stage rectangles on invented displays, every scale mode and alignment
    stages = [[0, 25600, 0, 14400], [0, 16000, 0, 9000], [0, 17000, 0, 9600], [0, 10240, 0, 7680], [-200, 24000, -100, 12000], [0, 1, 0, 1],
              [0, 5, 0, 5]]
    for _ in range(n // 2):
        st = rng.choice(stages) if rng.random() < 0.7 else [rng.randint(-500, 100), rng.randint(2000, 30000), rng.randint(-500, 100),
                                                            rng.randint(2000, 20000)]
        disp = rng.choice([[0, 1280, 0, 720], [0, 1920, 0, 1080], [0, 800, 0, 600], [0, 854, 0, 480], [0, 1024, 0, 768], [0, 800, 0, 450],
                           [INT_MIN, 0, 0, 0], [0, 0, 0, 720], [0, 1280, 0, 0], [0, 2560, 0, 1440], [0, 3456, 0, 2234], [0, 1, 0, 1]])
        if rng.random() < 0.3:
            disp = [rng.randint(0, 100), rng.randint(200, 3000), rng.randint(0, 100), rng.randint(200, 2000)]
        shift = rng.choice([2, 2, 2, 0, 1, 3])
        mode = rng.choice([0, 0, 0, 1, 3, 2, 0x10, 0x20, 0x40, 0x80, 0x31, 0xC1, 0x4F])
        user = rng.choice([[0x10000, 0, 0, 0x10000, 0, 0]] * 4 + [rnd_matrix(rng)])
        lines.append('stage %s %s %d %d %s' % (' '.join(map(w, st)), ' '.join(map(w, disp)), shift, mode, ' '.join(map(w, user))))
        lines.append('out ' + ' '.join(map(w, m.stage(st, disp, shift, mode, user))))
    # a script object's scale and rotation: refreshed from matrices, and set by scripts
    sc = Script(m)
    for _ in range(n):
        mm = rnd_matrix(rng)
        if any(v == INT_MIN for v in mm[:4]):  # 0xB04130 indexes past its table for |-2^31| (not reachable)
            continue
        lines.append('refresh %s' % ' '.join(map(w, mm[:4])))
        r = sc.refresh(*mm[:4])
        lines.append('out %016x %016x %016x %s %s' % (r[0], r[1], r[2], w(r[3]), w(r[4])))
    for a, b, c, d in ([0x10000, 0, 0, 0x10000], [-0x10000, 0, 0, 0x10000], [0, 0x10000, -0x10000, 0], [0x8000, 0, 0, 0x8000],
                       [0x10000, 0, 0x8000, 0x10000], [0, 0, 0, 0], [1, 1, 1, 1], [0x10000, 0x10000, -0x10000, 0x10000], [0x12345, 0x777, 0, 0x4000]):
        lines.append('refresh %s' % ' '.join(map(w, (a, b, c, d))))
        r = sc.refresh(a, b, c, d)
        lines.append('out %016x %016x %016x %s %s' % (r[0], r[1], r[2], w(r[3]), w(r[4])))
    for _ in range(n):
        pc = rng.choice([24, 53, 64])
        prop = rng.choice([2, 3, 10])
        xs = rng.choice([100.0, 50.0, 200.0, 33.3, 0.0, -100.0, 12.5, 99.99999, 300.0, rng.uniform(-500, 500)])
        ys = rng.choice([100.0, 50.0, 200.0, 33.3, 0.0, -100.0, 12.5, 99.99999, 300.0, rng.uniform(-500, 500)])
        rot = rng.choice([0.0, 90.0, -90.0, 180.0, 45.0, 30.0, 360.0, 720.5, -179.99, rng.uniform(-720, 720)])
        rot16 = rng.choice([0, 0x5A0000, -0x5A0000, 0xB40000, rng.randint(-0xB40000, 0xB40000)])
        yrot16 = rng.choice([rot16, rot16 + 0x10000, rng.randint(-0xB40000, 0xB40000)])
        value = rng.choice([100.0, 50.0, 0.0, 200.0, 45.0, 90.0, -45.0, 33.333, 1.0, 12.5, rng.uniform(-400, 400), rng.uniform(-1000, 1000)])
        lines.append('script %d %d %016x %016x %016x %s %s %016x' % (pc, prop, bits(xs), bits(ys), bits(rot), w(rot16), w(yrot16), bits(value)))
        r, bx, by, br = sc.script(pc, prop, bits(xs), bits(ys), bits(rot), rot16, yrot16, bits(value))
        lines.append('out %s %016x %016x %016x' % (' '.join(map(w, r)), bx, by, br))
    with open(outfile, 'w') as f:
        f.write('\n'.join(lines) + '\n')
    print(len(lines) // 2, 'cases')


if __name__ == '__main__':
    main()
