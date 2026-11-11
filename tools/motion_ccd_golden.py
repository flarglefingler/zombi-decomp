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
  rt   0x8C74D0 / 0x8C7890, a sphere / capsule against one triangle (the mesh routines' inner loop)
  rd   0x87CD10 and 0x8E1690, a box descriptor from a frame, half extents, direction and length, and the
       same in a shape's frame: the words from the record's +0x68
  rx   0x8C6A00, a box (axes, centre, half extents: 20 floats) against a sphere, a capsule or a box target
  rxt  0x8C70D0, a box against one triangle
  rh   0x8C6C60 / 0x8C6EC0 against a convex hull the exe builds (tools/motion_hull_golden.py) from the
       points on the line: 0x8BB330, 0x8BB500 (and 0x8CC470, 0x8936C0, 0x8BC4D0)
  rhx  0x8C6A00 against such a hull: 0x8BB0F0 (and 0x8BC010)

Nothing of the game's data is in the file: only numbers the exe's code makes of invented shapes.
"""
import os
import random
import struct
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import numpy as np  # noqa: E402
from motion_hull_golden import HullBuilder  # noqa: E402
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


def axis_rot():
    """A rotation whose rows are signed axes (a box resting on a face: ties in its corners' heights)"""
    perm = list(range(3))
    rng.shuffle(perm)
    m = np.zeros((3, 3), dtype=np.float32)
    for r in range(3):
        m[r][perm[r]] = rng.choice([-1.0, 1.0])
    if np.linalg.det(m) < 0:
        m[0] = -m[0]
    return m


def tilted_rot(deg):
    """An axis-aligned rotation turned by up to `deg` degrees about a random axis"""
    a = rand_rot_small(deg)
    return (axis_rot() @ a).astype(np.float32)


def rand_rot_small(deg):
    from motion_pairs_golden import rot as _rot
    ax = [rng.uniform(-1, 1) for _ in range(3)]
    if sum(abs(v) for v in ax) < 1e-3:
        ax = [0, 0, 1]
    return _rot(ax, np.radians(rng.uniform(0, deg))).T


def box5(e, R, c, he):
    """The five vectors 0x8DEE60 hands to the box routines: the axes (the rows of R), the centre, the half
    extents, the w lanes cleared"""
    vals = []
    for r in range(3):
        vals += [float(R[r][0]), float(R[r][1]), float(R[r][2]), 0.0]
    vals += [float(c[0]), float(c[1]), float(c[2]), 0.0]
    vals += [float(he[0]), float(he[1]), float(he[2]), 0.0]
    buf = e.alloc(80)
    e.write_floats(buf, vals)
    return buf, vals


def cast_words(e, out, n):
    words = e.read_u32(out, 12 * min(n, 14)) if n else []
    toks = []
    for k in range(min(n, 14)):
        w = words[12 * k:12 * k + 12]
        toks += ['XXXXXXXX' if (i in (7, 11) or x == JUNK) else f"{x:08X}" for i, x in enumerate(w)]
    return toks


def box_holder(e):
    """The cast record the routines read through ecx: +0x50 the contacts' limit"""
    rec = e.alloc(0x100)
    e.write_u32(rec, [JUNK] * 64)
    e.write_u32(rec + 0x50, [0x80000000 | 30])
    holder = e.alloc(16)
    e.write_u32(holder, [rec])
    return holder


def box_pose(kind, target_extent, he):
    """A cast box's rotation and centre near a target of the given reach (modes: a random pose, resting
    above a face, tilted over an edge, deep inside)"""
    mode = rng.randrange(0, 8)
    reach = target_extent + max(he) * 1.8
    if mode <= 2:
        R = rand_rot()
        c = rand_vec(reach * rng.uniform(0.2, 1.6))
    elif mode <= 4:  # resting just above the top face, aligned
        R = axis_rot()
        c = [rng.uniform(-0.5, 0.5) * target_extent, rng.uniform(-0.5, 0.5) * target_extent,
             target_extent + max(he) * rng.uniform(0.9, 1.6)]
    elif mode == 5:  # tilted above a face
        R = tilted_rot(40)
        c = [rng.uniform(-0.5, 0.5) * target_extent, rng.uniform(-0.5, 0.5) * target_extent,
             target_extent + max(he) * rng.uniform(0.7, 1.9)]
    elif mode == 6:  # beside a face
        R = tilted_rot(25)
        c = [target_extent + max(he) * rng.uniform(0.9, 1.5), rng.uniform(-0.5, 0.5) * target_extent,
             rng.uniform(-0.5, 0.5) * target_extent]
    else:  # inside
        R = rand_rot()
        c = rand_vec(target_extent * 0.3)
    return R, c


def case_rx(e):
    """0x8C6A00 with a box cast against a sphere, a capsule or a box target"""
    e.heap_top = 0x30000000
    kind = rng.choice(['s', 'c', 'b', 'b', 'b'])
    R_ = rng.uniform(0.05, 0.6)
    H = rng.uniform(0.05, 0.8)
    HE = [rng.uniform(0.1, 0.9) for _ in range(3)]
    if kind == 's':
        tr, target, extent = [R_], sphere_shape(e, R_), R_
    elif kind == 'c':
        tr, target, extent = [H, R_], capsule_shape(e, H, R_), R_ + H
    else:
        tr, target, extent = HE, box_shape(e, HE), HE[2]
    he = [rng.uniform(0.04, 0.4) for _ in range(3)]
    R, c = box_pose(kind, extent, he)
    buf, vals = box5(e, R, c, he)
    out = e.alloc(0x30 * 16)
    e.write_u32(out, [JUNK] * 192)
    holder = box_holder(e)
    n = e.call(0x8C6A00, [target, buf, 0, out], ecx=holder)
    toks = ['rx', kind] + [hx(x) for x in tr] + [hx(x) for x in vals] + ['|', str(n)]
    return ' '.join(toks + cast_words(e, out, n))


def case_rxt(e):
    """0x8C70D0: a box against one triangle (the mesh routine's inner loop)"""
    e.heap_top = 0x30000000
    sc = rng.uniform(0.3, 1.5)
    v = [vec4([rng.uniform(-sc, sc), rng.uniform(-sc, sc), rng.uniform(-0.1, 0.1)]) for _ in range(3)]
    if rng.random() < 0.5:
        Rt = rand_rot()
        v = [vec4([sum(Rt[i][j] * x[j] for j in range(3)) for i in range(3)]) for x in v]
    tri = e.alloc(48)
    e.write_floats(tri, v[0] + v[1] + v[2])
    he = [rng.uniform(0.04, 0.4) for _ in range(3)]
    R, c = box_pose('t', sc * 0.6, he)
    if rng.random() < 0.5:
        c = [rng.uniform(-sc, sc), rng.uniform(-sc, sc), rng.uniform(0.05, 0.6)]
    buf, vals = box5(e, R, c, he)
    out = e.alloc(0x30 * 16)
    e.write_u32(out, [JUNK] * 192)
    rad = e.alloc(16)
    e.write_floats(rad, [0.0] * 4)
    cnt = e.alloc(16)
    e.write_u32(cnt, [0])
    holder = box_holder(e)
    e.call(0x8C70D0, [tri, buf, rad, out, cnt], ecx=holder)
    n = e.read_u32(cnt, 1)[0]
    toks = ['rxt'] + [hx(x) for x in v[0] + v[1] + v[2]] + [hx(x) for x in vals] + ['|', str(n)]
    return ' '.join(toks + cast_words(e, out, n))


def case_rd(e):
    """0x87CD10 and 0x8E1690: the box descriptor of a frame, half extents, direction and length, and the same
    descriptor in a shape's frame (the words the record holds from +0x68: direction, length, the axes, the
    centre, the half extents, the box)"""
    e.heap_top = 0x30000000
    fr = frame(rand_rot(), rand_vec(30))
    he = [rng.uniform(0.04, 0.6) for _ in range(3)]
    d = unit(rand_vec(1.0))
    length = rng.uniform(0.0, 0.5)
    sf = frame(rand_rot(), rand_vec(30))
    for k in (3, 7, 11, 15):  # the w lanes are garbage in the engine's frames: the routines ignore them
        fr[k] = rng.uniform(-3, 3)
        sf[k] = rng.uniform(-3, 3)
    pf = e.alloc(64)
    e.write_floats(pf, fr)
    phe = e.alloc(16)
    e.write_floats(phe, he + [0.0])
    pd = e.alloc(16)
    e.write_floats(pd, d + [0.0])
    desc = e.alloc(0x90)
    e.write_u32(desc, [JUNK] * 36)
    e.call(0x87CD10, [pf, phe, pd, struct.unpack('<I', struct.pack('<f', length))[0]], ecx=desc)
    first = e.read_u32(desc + 8, 31)  # +8 .. +0x80
    # 0x8E1690(this = &record_ptr (the record's +0x60 is the descriptor), frame, the descriptor's copy)
    rec = e.alloc(0x100)
    e.write_u32(rec, [JUNK] * 64)
    e.uc.mem_write(rec + 0x60, bytes(e.uc.mem_read(desc, 0x88)))
    holder = e.alloc(16)
    e.write_u32(holder, [rec])
    psf = e.alloc(64)
    e.write_floats(psf, sf)
    e.call(0x8E1690, [psf, desc], ecx=holder)
    second = e.read_u32(rec + 0x60 + 8, 31)
    toks = ['rd'] + [hx(x) for x in fr + he + d + [length] + sf] + ['|']
    for words in (first, second):
        # the words at desc+8 .. +0x80: dir (0..2), length (3), the gap +0x18, the axes at +0x20 / +0x30 / +0x40
        # (words 6..), the centre +0x50, the half extents +0x60, the box +0x6C / +0x78; the w lanes unset
        for i, w in enumerate(words):
            keep = i in (0, 1, 2, 3) or 6 <= i <= 8 or 10 <= i <= 12 or 14 <= i <= 16 or 18 <= i <= 20 or \
                22 <= i <= 24 or 25 <= i <= 30
            toks.append(f"{w:08X}" if keep and w != JUNK else 'XXXXXXXX')
    return ' '.join(toks)


def hull_cloud():
    """A point set for a hull: a box, a wedge, a tetrahedron-like or a random cloud, in a small unit"""
    kind = rng.randrange(0, 5)
    if kind == 0:
        he = [rng.uniform(0.15, 0.7) for _ in range(3)]
        pts = [[sx * he[0], sy * he[1], sz * he[2]] for sx in (-1, 1) for sy in (-1, 1) for sz in (-1, 1)]
    elif kind == 1:
        w = [rng.uniform(0.2, 0.7) for _ in range(3)]
        pts = [[-w[0], -w[1], -w[2]], [w[0], -w[1], -w[2]], [0, w[1], -w[2]], [-w[0], -w[1], w[2]],
               [w[0], -w[1], w[2]], [0, w[1], w[2]]]
    elif kind == 2:
        s = rng.uniform(0.3, 0.8)
        pts = [[s, 0, 0], [-s, 0, 0], [0, s, 0], [0, -s, 0], [0, 0, s * 1.3], [0, 0, -s * 0.7]]
    else:
        n = rng.randrange(5, 22)
        s = rng.uniform(0.2, 0.8)
        pts = [rand_vec(s) for _ in range(n)]
    for p in pts:
        for k in range(3):
            p[k] += 0.0
    return pts


def hull_case_setup(e, hb):
    """A hull the exe builds; returns (points, shape, its reach)"""
    while True:
        pts = hull_cloud()
        shape = hb.build([tuple(p) for p in pts])
        if shape:
            reach = max(sum(c * c for c in p) ** 0.5 for p in pts)
            return pts, shape, reach


def above_face(pts, height):
    """A point `height` above the plane of three of the hull's points (on the side away from its middle), and
    that plane's unit normal: the cast shape resting over a face"""
    mid = [sum(p[k] for p in pts) / len(pts) for k in range(3)]
    for _ in range(20):
        a, b, c = rng.sample(pts, 3)
        u = [b[k] - a[k] for k in range(3)]
        v = [c[k] - a[k] for k in range(3)]
        n = [u[1] * v[2] - u[2] * v[1], u[2] * v[0] - u[0] * v[2], u[0] * v[1] - u[1] * v[0]]
        ln = sum(x * x for x in n) ** 0.5
        if ln < 1e-4:
            continue
        n = [x / ln for x in n]
        cen = [(a[k] + b[k] + c[k]) / 3 for k in range(3)]
        if sum(n[k] * (cen[k] - mid[k]) for k in range(3)) < 0:
            n = [-x for x in n]
        return [cen[k] + n[k] * height for k in range(3)], n
    return [0.0, 0.0, 0.0], [0.0, 0.0, 1.0]


def case_rh(e, hb):
    """0x8C6C60 / 0x8C6EC0 against a convex hull target (0x8BB330, 0x8BB500)"""
    pts, shape, reach = hull_case_setup(e, hb)
    e.heap_top = 0x30000000
    qr = rng.uniform(0.02, 0.5)
    mode = rng.randrange(0, 6)
    d = unit(rand_vec(1.0))
    length = rng.uniform(0.02, 0.5)
    q_sphere = rng.random() < 0.5
    spread = reach + qr
    out = e.alloc(0x30 * 4)
    e.write_u32(out, [JUNK] * 48)
    holder = box_holder(e)
    over = rng.random() < 0.5  # resting over a face of the hull
    if over:
        height = qr * rng.uniform(0.3, 1.8)
        c, fn = above_face(pts, height)
        if q_sphere:  # moving towards the face
            d = unit([-fn[k] + rng.uniform(-0.15, 0.15) for k in range(3)])
            length = height + rng.uniform(0.0, 0.5)
    e.write_floats(e.read_u32(holder, 1)[0] + 0x60, d + [length])
    if q_sphere:
        c = c if over else rand_vec(spread * rng.uniform(0.1, 2.2))
        if mode == 0 and not over:
            c = [0.0, 0.0, 0.0]
        qdata = vec4(c)
        q = ['s'] + [hx(x) for x in qdata] + [hx(qr)]
        buf = e.alloc(16)
        e.write_floats(buf, qdata)
        disp = 0x8C6C60
    else:
        c = c if over else rand_vec(spread * rng.uniform(0.1, 2.0))
        ax = unit(rand_vec(1.0))
        if over and rng.random() < 0.6:  # along the face: the axis turned flat to its normal
            t = unit([ax[1] * fn[2] - ax[2] * fn[1], ax[2] * fn[0] - ax[0] * fn[2], ax[0] * fn[1] - ax[1] * fn[0]])
            ax = unit([t[k] + fn[k] * rng.uniform(-0.3, 0.3) for k in range(3)])
        qh = rng.uniform(0.05, 0.7)
        p0 = vec4([c[k] - ax[k] * qh for k in range(3)])
        p1 = vec4([c[k] + ax[k] * qh for k in range(3)])
        q = ['c'] + [hx(x) for x in p0 + p1] + [hx(qr)]
        buf = e.alloc(32)
        e.write_floats(buf, p0 + p1)
        disp = 0x8C6EC0
    n = e.call(disp, [shape, buf, struct.unpack('<I', struct.pack('<f', qr))[0], out], ecx=holder) & 0xFF
    toks = ['rh', str(len(pts))] + [hx(x) for p in pts for x in p] + q + [hx(x) for x in d + [length]] + ['|', str(n)]
    return ' '.join(toks + cast_words(e, out, n))


def case_rhx(e, hb):
    """0x8C6A00 with a box cast against a convex hull target (0x8BB0F0)"""
    pts, shape, reach = hull_case_setup(e, hb)
    e.heap_top = 0x30000000
    he = [rng.uniform(0.04, 0.4) for _ in range(3)]
    R, c = box_pose('h', reach * 0.7, he)
    if rng.random() < 0.6:  # resting over a face, level or tilted
        c, fn = above_face(pts, max(he) * rng.uniform(0.8, 1.8))
        R = rand_rot_small(30) if rng.random() < 0.5 else axis_rot()
    buf, vals = box5(e, R, c, he)
    out = e.alloc(0x30 * 16)
    e.write_u32(out, [JUNK] * 192)
    holder = box_holder(e)
    n = e.call(0x8C6A00, [shape, buf, 0, out], ecx=holder)
    toks = ['rhx', str(len(pts))] + [hx(x) for p in pts for x in p] + [hx(x) for x in vals] + ['|', str(n)]
    return ' '.join(toks + cast_words(e, out, n))


PASS_TREE = 0x300F0000  # the tree 0x892360 returns (the function is `mov eax, PASS_TREE; ret 4` here)


class PassHooks:
    """The three queue calls the CCD pass makes (0x90E250 a sphere, 0x90E1A0 a capsule, 0x90E0F0 a box) and the
    tree lookup 0x892360, stood in for: a call is recorded (its descriptor and its 16-word filter block) and
    returns. The pass' own code (0x90E760: the walk, the gates, the descriptors, the filter blocks) runs as it is."""
    SIZES = {0x90E250: ('s', 0x40), 0x90E1A0: ('c', 0x50), 0x90E0F0: ('b', 0x88)}

    def __init__(self, e):
        from unicorn import UC_HOOK_CODE
        self.e = e
        self.calls = []
        e.uc.mem_write(0x892360, b'\xb8' + struct.pack('<I', PASS_TREE) + b'\xc2\x04\x00')
        for a in self.SIZES:
            e.uc.hook_add(UC_HOOK_CODE, self.hook, begin=a, end=a)

    def hook(self, uc, address, size, user):
        kind, n = self.SIZES[address]
        sp = uc.reg_read(UC_X86_REG_ESP)
        args = struct.unpack('<5I', bytes(uc.mem_read(sp + 4, 20)))
        desc = struct.unpack('<%dI' % (n // 4), bytes(uc.mem_read(args[2], n)))
        block = struct.unpack('<16I', bytes(uc.mem_read(args[3], 64)))
        self.calls.append((kind, block, desc))
        ret = struct.unpack('<I', bytes(uc.mem_read(sp, 4)))[0]
        uc.reg_write(UC_X86_REG_EAX, len(self.calls))
        uc.reg_write(UC_X86_REG_ESP, sp + 4 + 0x14)
        uc.reg_write(UC_X86_REG_EIP, ret)


def case_pass(e, hooks):
    """0x90E760: a body of the CCD set with entries of the three shapes, moving at a random speed, through
    the pass' gates; the queries it makes (as the descriptors and filter blocks it pushes)"""
    e.heap_top = 0x30000000
    hooks.calls.clear()
    h = rng.choice([1.0 / 120.0, 1.0 / 60.0, 1.0 / 30.0])
    h = struct.unpack('<f', struct.pack('<f', h))[0]
    speed = 10 ** rng.uniform(-2.0, 1.8)
    v = [x * speed for x in unit(rand_vec(1.0))]
    if rng.random() < 0.05:
        v = [0.0, 0.0, 0.0]
    vf = [struct.unpack('<f', struct.pack('<f', x))[0] for x in v]
    margin = h * (sum(x * x for x in vf) ** 0.5) * 1.1111112 + 1e-3
    R = rand_rot() if rng.random() < 0.7 else axis_rot()
    fr = frame(R, rand_vec(40))
    n = rng.randrange(1, 4)
    e.write_floats(0xDB5A80, [1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0])  # the identity every entry without a local transform points at
    entries = e.alloc(0x30 * n)
    e.write_u32(entries, [JUNK] * (12 * n))
    toks = ['pass', hx(h)] + [hx(x) for x in vf] + [hx(x) for x in fr] + [str(n)]
    for i in range(n):
        kind = rng.choice(['s', 'c', 'b'])
        if kind == 's':
            p = [margin * rng.uniform(0.1, 1.3), 0.0, 0.0]
            shape = sphere_shape(e, p[0])
        elif kind == 'c':
            p = [margin * rng.uniform(0.05, 1.3), margin * rng.uniform(0.05, 0.9), 0.0]
            shape = capsule_shape(e, p[0], p[1])
        else:
            p = [margin * rng.uniform(0.05, 0.75) for _ in range(3)]
            shape = box_shape(e, p)
        mats = [rng.getrandbits(32) for _ in range(4)]
        mat = e.alloc(0x40)
        e.write_u32(mat, [0] * 16)
        e.write_u32(mat + 0x28, mats)
        e.write_u32(shape + 0x10, [mat])
        has_local = rng.random() < 0.55
        lf = frame(rand_rot() if rng.random() < 0.7 else axis_rot(), rand_vec(0.4)) if has_local else [0.0] * 16
        local = DB5A80 = 0xDB5A80
        if has_local:
            local = e.alloc(64)
            e.write_floats(local, lf)
        flag10 = rng.random() < 0.85
        g = [rng.getrandbits(32) for _ in range(2)]
        r = [rng.getrandbits(32) for _ in range(2)]
        lg, lr = rng.getrandbits(32), rng.getrandbits(32)
        base = entries + 0x30 * i
        e.write_u32(base, [shape, local])
        e.write_u32(base + 0x10, g + r + [lg, lr])
        e.uc.mem_write(base + 0x2C, bytes([0x10 if flag10 else 0x0]))
        toks += [kind] + [hx(x) for x in p] + ['1' if has_local else '0'] + [hx(x) for x in lf]
        toks += ['1' if flag10 else '0'] + [f"{x:08X}" for x in g + r + [lg, lr] + mats]
    # the body: +0x1C its proxy (+0x20 its entity), +0x20 the frame, +0x78 / +0x7C its entries, +0x140 v
    prox = e.alloc(0x60)
    e.write_u32(prox, [JUNK] * 24)
    e.write_u32(prox + 0x20, [0x1234ABCD])
    body = e.alloc(0x200)
    e.write_u32(body, [JUNK] * 128)
    e.write_u32(body + 0x1C, [prox])
    e.write_floats(body + 0x20, fr)
    e.write_u32(body + 0x78, [entries])
    e.uc.mem_write(body + 0x7C, struct.pack('<H', n))
    e.write_floats(body + 0x140, vf)
    # the tree (0x892360's result: the nodes at +0, the root at +0x10; a node is 20 bytes: left, right,
    # parent, colour, the body), the context and the query queue the pass pushes to
    nodes = PASS_TREE + 0x40
    e.write_u32(nodes, [0xFFFFFFFF, 0xFFFFFFFF, 0xFFFFFFFF, 0, body])
    e.write_u32(PASS_TREE, [nodes, 0, 0, 0, 0])
    owner = e.alloc(0x40)
    results = e.alloc(0x400)
    ctx = e.alloc(0x100)
    e.write_u32(ctx, [JUNK] * 64)
    owner2 = e.alloc(0x40)
    e.write_u32(owner2 + 0x14, [0x5678])
    e.write_u32(ctx + 4, [owner2])
    e.write_floats(ctx + 8, [h])
    e.write_u32(ctx + 0xC, [owner])
    e.write_u32(ctx + 0x10, [results, 0, 0x40])
    db = e.alloc(0x6000)
    e.write_u32(db, [0] * 0x1800)
    e.write_u32(0xDB5910, [db])
    e.call(0x90E760, [], ecx=ctx)
    toks += ['|', str(len(hooks.calls))]
    for kind, block, desc in hooks.calls:
        toks += [kind] + ['XXXXXXXX' if i in (1, 12, 13, 14, 15) else f"{block[i]:08X}" for i in range(16)]
        defined = {'s': {2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15},
                   'c': {2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16, 17, 18, 19},
                   'b': {2, 3, 4, 5, 8, 9, 10, 12, 13, 14, 16, 17, 18, 20, 21, 22, 24, 25, 26, 27, 28, 29, 30, 31, 32}}[kind]
        toks += [f"{w:08X}" if i in defined else 'XXXXXXXX' for i, w in enumerate(desc)]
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
    # the box casts and the hull targets (0x8C6A00 and what it calls)
    for _ in range(150):
        lines.append(case_rd(e))
    for _ in range(700):
        lines.append(case_rx(e))
    for _ in range(500):
        lines.append(case_rxt(e))
    hb = HullBuilder(e, exe)
    hooks = PassHooks(e)
    for _ in range(500):
        lines.append(case_pass(e, hooks))
    for _ in range(600):
        lines.append(case_rh(e, hb))
    for _ in range(600):
        lines.append(case_rhx(e, hb))
    open(outp, 'w').write('\n'.join(lines) + '\n')
    print(len(lines), 'cases')


if __name__ == '__main__':
    main()
