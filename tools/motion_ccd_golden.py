"""Golden vectors for MOTION's CCD (continuous collision detection), made by running ZOMBI.exe's own code.

    python3 tools/motion_ccd_golden.py <ZOMBI.exe> tools/motion_ccd_golden.txt

Each routine is called under Unicorn (an x86 emulator; pip install unicorn pefile numpy, as for
tools/motion_pairs_golden.py) on invented bodies and shapes:

  row   0x937120, the CCD constraint's rows (type 2 against a static body, type 3 between two moving ones):
        the solver's counters, the bodies' frames, centres of mass and velocities, the constraint's points
        and normal in, the row and the counters out.
  ctor  0x918AD0 from the point after the base constructor: the constraint's two points in the bodies'
        frames and its normal.
  rs/rc/rb 0x8C6C60 / 0x8C6EC0, a sphere / capsule contact query against one target shape (a sphere, a
        capsule or a box) in the shape's frame, with the cast's direction and length: the contacts the exe writes.

The file is the input of `zd_physics --motion-ccd-check` (tools/regress.sh, motion_ccd), which runs the
engine's code on the same input and compares every written word to the bit. Line format (hex float
bits; XXXXXXXX marks a word the routine leaves alone):

  row  <invH> <pen> <n2> <n3> <slot> <A: slot frame16 com4 v4 w4> <B: kind slot frame16 com4 v4 w4> <pA4 pB4 n4> | <n2'> <n3'> <slot'> <row words>
  ctor <A: frame16> <B: frame16> <P4 N4 d firstIsA hitMoves> | <pA4> <pB4> <n4>
  r?   <target params> <s c4 r | c p0 p1 r> <dir3 length> | <count> <12 words per contact (up to 2)>
  rcm  (reserved)

Nothing of the game's data is in the file: only numbers the exe's code makes of invented shapes.
"""
import os
import random
import struct
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import numpy as np  # noqa: E402
from motion_pairs_golden import Emu, frame, rand_rot  # noqa: E402
from unicorn.x86_const import *  # noqa: E402,F401

rng = random.Random(4242)
JUNK = 0xDEADBEEF


def u32(x):
    return struct.unpack('<I', struct.pack('<f', x))[0]


def hx(x):
    return f"{u32(x):08X}"


def vec4(v, w=0.0):
    return [float(v[0]), float(v[1]), float(v[2]), float(w)]


def rand_vec(scale):
    return [rng.uniform(-scale, scale) for _ in range(3)]


def make_body(e, kind, slot, fr, com, v, w):
    """A body as the solver reads it: +0x10 the island slot, +0x1C the proxy (kind at +0x48), the frame at
    +0x20, the centre of mass at +0xC8, v at +0x140 and w at +0x14C"""
    prox = e.alloc(0x60)
    e.write_u32(prox, [JUNK] * 24)
    e.uc.mem_write(prox + 0x48, struct.pack('<H', kind))
    b = e.alloc(0x200)
    e.write_u32(b, [JUNK] * 128)
    e.write_u32(b + 0x1C, [prox])
    e.uc.mem_write(b + 0x10, struct.pack('<H', slot))
    e.write_floats(b + 0x20, fr)
    e.write_floats(b + 0xC8, com)
    e.write_floats(b + 0x140, v[:3])
    e.write_floats(b + 0x14C, w[:3] + [rng.uniform(-1, 1)])
    return b


def case_row(e):
    e.heap_top = 0x30000000
    bmoves = rng.random() < 0.6
    inv_h = 1.0 / rng.choice([0.0083333, 0.0166667, 0.0333333, 0.0041666])
    pen = rng.choice([-0.01, -0.02, 0.0, -0.005])
    S = e.alloc(0x1000)
    e.write_u32(S, [JUNK] * 0x400)
    n2 = rng.randrange(0, 3)
    n3 = rng.randrange(0, 3)
    slot = rng.randrange(0, 9)
    e.write_floats(S + 0xC, [inv_h])
    e.write_floats(S + 0x1C, [pen])
    e.write_u32(S + 0x40, [3])
    e.write_u32(S + 0x44, [11])
    e.write_u32(S + 0xA4, [n2])
    e.write_u32(S + 0xA8, [n3])
    e.write_u32(S + 0x164, [0x400])
    e.write_u32(S + 0x178, [slot])
    e.write_u32(S + 0x400, [JUNK] * 0x100)
    ra, rb = rand_rot(), rand_rot()
    fa = frame(ra, rand_vec(40))
    fb = frame(rb, rand_vec(40))
    for k in (3, 7, 11, 15):  # garbage in the w lanes: the exe masks them
        fa[k] = rng.uniform(-3, 3)
        fb[k] = rng.uniform(-3, 3)
    ca, cb = vec4(rand_vec(0.5)), vec4(rand_vec(0.5))
    va, wa = rand_vec(20), rand_vec(6)
    vb, wb = (rand_vec(8), rand_vec(6)) if bmoves else ([0, 0, 0], [0, 0, 0])
    sa, sb = rng.randrange(0, 5), (rng.randrange(0, 5) if bmoves else 0xFFFF)
    A = make_body(e, 0x8002, sa, fa, ca, va, wa)
    B = make_body(e, 0x8002 if bmoves else 1, sb, fb, cb, vb, wb)
    pa, pb = vec4(rand_vec(1.0)), vec4(rand_vec(1.0))
    n = rand_vec(1.0)
    ln = sum(x * x for x in n) ** 0.5
    n = [x / ln for x in n]
    nn = vec4(n, rng.choice([0.0, -0.0]))
    c = e.alloc(0x90)
    e.write_u32(c, [JUNK] * 36)
    e.write_u32(c + 8, [A, B])
    e.write_floats(c + 0x50, pa + pb + nn)
    e.call(0x937120, [c], ecx=S)
    n2_, n3_, slot_ = e.read_u32(S + 0xA4, 1)[0], e.read_u32(S + 0xA8, 1)[0], e.read_u32(S + 0x178, 1)[0]
    if bmoves:
        words = e.read_u32(S + 0x400 + (n3 * 7 + 11) * 16, 28)
    else:
        words = e.read_u32(S + 0x400 + (3 + n2 * 6) * 16, 24)
    toks = ['row', hx(inv_h), hx(pen), str(n2), str(n3), str(slot)]
    toks += [str(sa)] + [hx(x) for x in fa + ca + vec4(va) + vec4(wa)]
    toks += [hex(0x8002 if bmoves else 1)[2:].upper(), str(sb)] + [hx(x) for x in fb + cb + vec4(vb) + vec4(wb)]
    toks += [hx(x) for x in pa + pb + nn]
    toks += ['|', str(n2_), str(n3_), str(slot_)]
    toks += ['XXXXXXXX' if w == JUNK else f"{w:08X}" for w in words]
    return ' '.join(toks)


def case_ctor(e):
    e.heap_top = 0x30000000
    """0x918AD0 after the base constructor 0x916B30 (stubbed: the bodies are put in order here)"""
    ra, rb = rand_rot(), rand_rot()
    fa = frame(ra, rand_vec(30))
    fb = frame(rb, rand_vec(30))
    for k in (3, 7, 11, 15):
        fa[k] = rng.uniform(-3, 3)
        fb[k] = rng.uniform(-3, 3)
    P = vec4(rand_vec(30))
    Nv = rand_vec(1.0)
    ln = sum(x * x for x in Nv) ** 0.5
    N = vec4([x / ln for x in Nv])
    d = rng.uniform(0, 0.5)
    hit_moves = rng.random() < 0.5
    first_is_a = True if not hit_moves else rng.random() < 0.5
    body = make_body(e, 0x8002, 0, fa, vec4([0, 0, 0]), [0, 0, 0], [0, 0, 0])
    hit = make_body(e, 0x8002 if hit_moves else 1, 0, fb, vec4([0, 0, 0]), [0, 0, 0], [0, 0, 0])
    this = e.alloc(0x90)
    e.write_u32(this, [JUNK] * 36)
    # the base constructor is stubbed (ret 0xC): the pair put in its order here
    a_, b_ = (body, hit) if first_is_a else (hit, body)
    e.write_u32(this + 8, [a_, b_])
    e.uc.mem_write(this + 0x35, b'\x00')
    pP = e.alloc(16)
    pN = e.alloc(16)
    pD = e.alloc(16)
    e.write_floats(pP, P)
    e.write_floats(pN, N)
    e.write_floats(pD, [d] * 4)
    e.call(0x918AD0, [0, body, hit, pP, pN, pD], ecx=this)
    out = e.read_u32(this + 0x50, 12)
    toks = ['ctor'] + [hx(x) for x in fa] + [hx(x) for x in fb] + [hx(x) for x in P + N] + [hx(d)]
    toks += ['1' if first_is_a else '0', '1' if hit_moves else '0', '|'] + [f"{w:08X}" for w in out]
    return ' '.join(toks)


def sphere_shape(e, r):
    s = e.alloc(0x20)
    e.write_u32(s, [JUNK] * 8)
    e.uc.mem_write(s + 0x14, struct.pack('<H', 0x8002))
    e.write_floats(s + 0x18, [r])
    return s


def capsule_shape(e, h, r):
    s = e.alloc(0x24)
    e.write_u32(s, [JUNK] * 9)
    e.uc.mem_write(s + 0x14, struct.pack('<H', 0x8004))
    e.write_floats(s + 0x18, [h, r])
    return s


def box_shape(e, he):
    s = e.alloc(0x30)
    e.write_u32(s, [JUNK] * 12)
    e.uc.mem_write(s + 0x14, struct.pack('<H', 0x8003))
    e.write_floats(s + 0x18, list(he) + [0.0])
    return s


def unit(v):
    l = sum(x * x for x in v) ** 0.5
    return [x / l for x in v]


def case_rc(e):
    e.heap_top = 0x30000000
    kind = rng.choice(['s', 'c', 'b', 'b'])
    R = rng.uniform(0.05, 0.6)
    H = rng.uniform(0.05, 0.8)
    HE = [rng.uniform(0.1, 0.8) for _ in range(3)]
    if kind == 's':
        tr, target, reach = [R], sphere_shape(e, R), R
    elif kind == 'c':
        tr, target, reach = [H, R], capsule_shape(e, H, R), R + H
    else:
        tr, target, reach = HE, box_shape(e, HE), max(HE) * 1.8
    q_sphere = rng.random() < 0.5
    qr = rng.uniform(0.02, 0.5)
    reach += qr
    mode = rng.randrange(0, 7)
    d = unit(rand_vec(1.0))
    if mode == 5:  # straight at the box' face
        d = unit([rng.uniform(-0.2, 0.2), rng.uniform(-0.2, 0.2), -1.0])
    length = rng.uniform(0.02, 0.5)
    if q_sphere:
        c = rand_vec(reach * rng.uniform(0.0, 2.6))
        if mode == 0:
            c = [0.0, 0.0, 0.0]
        if mode == 5:
            c = [rng.uniform(-HE[0], HE[0]), rng.uniform(-HE[1], HE[1]), HE[2] + qr + rng.uniform(0.0, 0.4)]
        qdata = vec4(c)
        q = ['s'] + [hx(x) for x in qdata] + [hx(qr)]
        buf = e.alloc(16)
        e.write_floats(buf, qdata)
        args_ptr = buf
        disp = 0x8C6C60
    else:
        c = rand_vec(reach * rng.uniform(0.0, 2.0))
        ax = unit(rand_vec(1.0))
        qh = rng.uniform(0.05, 0.7)
        if mode == 2:
            ax = [0.0, 1.0, 0.0]
        if mode == 3:
            ax = [1.0, 0.0, 0.0]
            c = [rng.uniform(-0.1, 0.1), rng.uniform(-H, H) if kind != 's' else 0.0, rng.uniform(-0.2, 0.2)]
        if mode == 5:  # above the box' top, level or tilted
            c = [rng.uniform(-HE[0], HE[0]), rng.uniform(-HE[1], HE[1]), HE[2] + qr + rng.uniform(0.0, 0.4)]
            ax = unit([rng.uniform(-1, 1), rng.uniform(-1, 1), rng.uniform(-0.3, 0.3)])
        p0 = vec4([c[k] - ax[k] * qh for k in range(3)])
        p1 = vec4([c[k] + ax[k] * qh for k in range(3)])
        q = ['c'] + [hx(x) for x in p0 + p1] + [hx(qr)]
        buf = e.alloc(32)
        e.write_floats(buf, p0 + p1)
        args_ptr = buf
        disp = 0x8C6EC0
    out = e.alloc(0x30 * 4)
    e.write_u32(out, [JUNK] * 48)
    # the routines read the cast record through ecx (a pointer to a pointer to it): +0x50 the contacts' limit,
    # +0x60 the direction, +0x6C the length
    rec = e.alloc(0x100)
    e.write_u32(rec, [JUNK] * 64)
    e.write_u32(rec + 0x50, [0x80000000 | 30])
    e.write_floats(rec + 0x60, d + [length])
    holder = e.alloc(16)
    e.write_u32(holder, [rec])
    sp_args = [target, args_ptr, struct.unpack('<I', struct.pack('<f', qr))[0], out]
    n = e.call(disp, sp_args, ecx=holder) & 0xFF
    words = e.read_u32(out, 12 * min(n, 2)) if n else []
    toks = ['r' + kind] + [hx(x) for x in tr] + q + [hx(x) for x in d + [length]] + ['|', str(n)]
    for k in range(min(n, 2)):
        w = words[12 * k:12 * k + 12]
        w = ['XXXXXXXX' if (i in (7, 11) or x == JUNK) else f"{x:08X}" for i, x in enumerate(w)]
        toks += w
    return ' '.join(toks)


def case_rt(e):
    """0x8C74D0 / 0x8C7890: a sphere / capsule against one triangle (the mesh routines' inner loop)"""
    e.heap_top = 0x30000000
    q_sphere = rng.random() < 0.5
    sc = rng.uniform(0.3, 1.5)
    v = [vec4([rng.uniform(-sc, sc), rng.uniform(-sc, sc), rng.uniform(-0.1, 0.1)]) for _ in range(3)]
    if rng.random() < 0.5:  # a tilted triangle
        R = rand_rot()
        v = [vec4([sum(R[i][j] * x[j] for j in range(3)) for i in range(3)]) for x in v]
    tri = e.alloc(48)
    e.write_floats(tri, v[0] + v[1] + v[2])
    qr = rng.uniform(0.02, 0.4)
    d = unit(rand_vec(1.0))
    length = rng.uniform(0.02, 0.5)
    ctr = [rng.uniform(-sc, sc), rng.uniform(-sc, sc), rng.uniform(-0.8, 0.8)]
    out = e.alloc(0x30 * 4)
    e.write_u32(out, [JUNK] * 48)
    rad = e.alloc(16)
    e.write_floats(rad, [qr] * 4)
    cnt = e.alloc(16)
    e.write_u32(cnt, [0])
    rec = e.alloc(0x100)
    e.write_u32(rec, [JUNK] * 64)
    e.write_u32(rec + 0x50, [0x80000000 | 30])
    e.write_floats(rec + 0x60, d + [length])
    holder = e.alloc(16)
    e.write_u32(holder, [rec])
    if q_sphere:
        qd = vec4(ctr)
        buf = e.alloc(16)
        e.write_floats(buf, qd)
        q = ['s'] + [hx(x) for x in qd] + [hx(qr)]
        e.call(0x8C74D0, [tri, buf, rad, out, cnt], ecx=holder)
    else:
        ax = unit(rand_vec(1.0))
        qh = rng.uniform(0.05, 0.7)
        p0 = vec4([ctr[k] - ax[k] * qh for k in range(3)])
        p1 = vec4([ctr[k] + ax[k] * qh for k in range(3)])
        buf = e.alloc(32)
        e.write_floats(buf, p0 + p1)
        q = ['c'] + [hx(x) for x in p0 + p1] + [hx(qr)]
        e.call(0x8C7890, [tri, buf, rad, out, cnt], ecx=holder)
    n = e.read_u32(cnt, 1)[0]
    words = e.read_u32(out, 12 * min(n, 2)) if n else []
    toks = ['rt'] + [hx(x) for x in v[0] + v[1] + v[2]] + q + [hx(x) for x in d + [length]] + ['|', str(n)]
    for k in range(min(n, 2)):
        w = words[12 * k:12 * k + 12]
        toks += ['XXXXXXXX' if (i in (7, 11) or x == JUNK) else f"{x:08X}" for i, x in enumerate(w)]
    return ' '.join(toks)


def main():
    exe, outp = sys.argv[1], sys.argv[2]
    e = Emu(exe)
    # globals the exe fills at start-up (0xC59E30, 0xC59E90): the six axis directions and the largest float
    axes = [(1, 0, 0, 0), (-1, 0, 0, 0), (0, 1, 0, 0), (0, -1, 0, 0), (0, 0, 1, 0), (0, 0, -1, 0)]
    for k, v in enumerate(axes):
        e.write_floats(0xDB59A0 + 16 * k, [float(x) for x in v])
    e.write_u32(0xDB5A00, [0x7F7FFFFF] * 4)
    # stub the base constructor 0x916B30 as `ret 0xC` (its ordering of the pair is made by the caller here)
    e.uc.mem_write(0x916B30, b'\xC2\x0C\x00')
    lines = []
    for _ in range(120):
        lines.append(case_row(e))
    for _ in range(60):
        lines.append(case_ctor(e))
    for _ in range(900):
        lines.append(case_rc(e))
    for _ in range(600):
        lines.append(case_rt(e))
    open(outp, 'w').write('\n'.join(lines) + '\n')
    print(len(lines), 'cases')


if __name__ == '__main__':
    main()
