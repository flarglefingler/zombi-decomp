"""Golden vectors for the occluders (the visibility manager's, K3D), made by running ZOMBI.exe's own code.

    python3 tools/occluder_golden.py <ZOMBI.exe> tools/occluder_golden.txt

Each routine is called under Unicorn (an x86 emulator; pip install unicorn pefile numpy, as for
tools/motion_pairs_golden.py, whose emulator this uses) on invented cameras and polygons:

  H  0xB72F10, the convex polygon (weld, flatten, sort by angle, drop what does not turn);
  V  0x4A5860, the manager's matrices from the device's camera (the yaw-only view, the narrowed projection);
  S  a sector entry (0x4A1FE0's occluder half): the sector's occluders made by 0x4A3910 / 0x4A5640, gathered by 0x4A1E60
     (0x4A5B70, 0x4A4820), pruned by 0x4A52E0 (0x4A5D60, 0x4A5CD0, 0x4A4C80, 0x4A3A40, 0x4A52B0) and the first three
     copied into groups by 0x4A3960, from a list the parents carried and a volume (plane list and skip);
  G  0xB65A20, a sphere against a volume with plane groups (the exe's sphere test);
  B  0xB70D30, an oriented box under a matrix against plane groups (the exe's box test);
  F  0xB70D30 whole: the box against the volume's planes, the far distance along the near plane, and the groups;
  Q  0xB65A20 whole: the sphere against the volume's planes, the far distance and the groups;
  K  0xB79080 whole: a spot light's cone volume (its apex, the shoulder disc and the end disc, 0xB781C0) against the
     volume's planes, the far distance and the groups;
  W  0x49DA40 whole: a sun's cascades placed over the view frustum (the slices' corners, each cascade's orthographic box,
     the hull record that the collecting view's +0x230 points at: 0xB72F10, 0xB72650, 0xB72780 carried through).

The file is the input of `zd_dump --check-occluders` (tools/regress.sh, occluders), which runs the engine's
K3D/Occluder code on the same input and compares every output to the bit. Floats are hex bits. Line formats:

    H <weld> <n> <points x y z> | <count> <points>
    V <projection 16> <cameraToWorld 16> | <toClip 16> <fromClip 16>
    S <view: toClip 16, fromClip 16, viewProj 16, near 4, far, direction 3, eye 3, merge> <gathers 0/1> <stamp>
      <volume: skip, planes n then 4 each> <carried: count, per occluder its index in the case's occluder list>
      <occluders: count, per occluder n then x y z points> | <out count> <out: index> ... <groups: count, per group planes n then 4 each>
      <per out entry: area planeCount key>
    B <centre 3> <half 3> <matrix 16> <groups: count, each planes n then 4> | <0/1>
    G <centre 3> <radius> <matrix 16> <near 4> <far> <volume planes: n then 4 each> <groups: count, each planes n then 4> | <0/1>
    F <centre 3> <half 3> <matrix 16> <near 4> <far> <volume planes: n then 4 each> <groups: count, each planes n then 4> | <0/1>
    Q <centre 3> <radius> <matrix 16> <near 4> <far> <volume planes: n then 4 each> <groups: count, each planes n then 4> | <0/1>
    K <length> <angle> <matrix 16> <near 4> <far> <volume planes: n then 4 each> <groups: count, each planes n then 4> | <0/1>
    W <cascades> <width> <height> <viewport width> <fov> <near> <camera: X row 3, second row 3, Y row 3, position 3>
      <f_MaxShadowDist> <f_CascadeFactor> <f_CascadeVP 4> <volume min 3> <volume max 3> <light X 3> <light Z 3> <light Y 3>
      <light position 3> <the exe's view matrix 16> | per cascade: <left right bottom top zNear zFar> <plane count> <skipped planes> <planes 4 each>
      <the hull's eight input points 24> <its point count> <its points>

Nothing of the game's data is in the file: only numbers the exe's code makes of invented input.
"""
import math
import random
import struct
import sys

import numpy as np
from unicorn import UC_HOOK_CODE, UC_PROT_ALL
from unicorn.x86_const import *

from motion_pairs_golden import Emu
from reaper_golden import setup_allocator

f32 = np.float32
rng = random.Random(777)

MANAGER = 0x50000000       # DAT_00D93DCC
DEVICE = 0x50100000        # DAT_00D93CB0
PAIRS = 0x50200000         # the manager's pair table (8 bytes each)
POOL = 0x50300000          # its 16-byte block pool (0x19000)
STUBS = 0x7F000100         # the C runtime's functions the image imports, replaced by hooks


def bits(x):
    return struct.unpack('<I', struct.pack('<f', x))[0]


def hx(vals):
    return ' '.join('%08X' % bits(v) for v in vals)


class Occ(Emu):
    def __init__(self, exe):
        super().__init__(exe)
        setup_allocator(self)
        uc = self.uc
        for base, size in ((MANAGER, 0x1000), (DEVICE, 0x2000), (PAIRS, 0x10000), (POOL, 0x20000)):
            uc.mem_map(base, size, UC_PROT_ALL)
        # IAT: memmove (0xC5E3F8), memcpy (0xC5E3FC; 0xAA1C3A jumps through it), malloc (0xC5E414), free (0xC5E41C), qsort (0xC5E464),
        # __libm_sse2_tanf (0xC5E4B4; 0xAA20B4 jumps through it; the CRT's own code is not in the image)
        self.stub = {}
        for i, (iat, name) in enumerate(((0xC5E3F8, 'memmove'), (0xC5E414, 'malloc'), (0xC5E41C, 'free'), (0xC5E464, 'qsort'),
                                         (0xC5E3FC, 'memmove'), (0xC5E4B4, 'tanf'))):
            addr = STUBS + 0x10 * i
            uc.mem_write(addr, b'\xC3')
            self.write_u32(iat, [addr])
            self.stub[addr] = name
        uc.hook_add(UC_HOOK_CODE, self.on_code, begin=STUBS, end=STUBS + 0x80)
        self.write_u32(0xD93DCC, [MANAGER])
        self.write_u32(0xD93CB0, [DEVICE])
        self.write_u32(MANAGER + 0x2AC, [PAIRS])
        self.write_u32(MANAGER + 0x2A4, [POOL])

    def arg(self, n):
        sp = self.uc.reg_read(UC_X86_REG_ESP)
        return struct.unpack('<I', bytes(self.uc.mem_read(sp + 4 + 4 * n, 4)))[0]

    def on_code(self, uc, address, size, user):
        name = self.stub.get(address)
        if name == 'memmove':
            dst, src, n = self.arg(0), self.arg(1), self.arg(2)
            if n:
                uc.mem_write(dst, bytes(uc.mem_read(src, n)))
            uc.reg_write(UC_X86_REG_EAX, dst)
        elif name == 'malloc':
            uc.reg_write(UC_X86_REG_EAX, self.alloc(self.arg(0)))
        elif name == 'free':
            pass
        elif name == 'tanf':
            # the float in XMM0's low lane in, the tangent rounded once to a float out (the engine's
            # LyN::CRuntime::libm_sse2_tanf is the same in double precision)
            lane = uc.reg_read(UC_X86_REG_XMM0)
            x = struct.unpack('<f', (lane & 0xFFFFFFFF).to_bytes(4, 'little'))[0]
            result = struct.unpack('<I', struct.pack('<f', math.tan(x)))[0]
            uc.reg_write(UC_X86_REG_XMM0, (lane & ~0xFFFFFFFF) | result)
        elif name == 'qsort':
            base, num, width, cmp = self.arg(0), self.arg(1), self.arg(2), self.arg(3)
            items = [bytes(uc.mem_read(base + i * width, width)) for i in range(num)]
            if cmp == 0x4A52B0:   # the occluders by area, largest first (pointers to entries)
                def key(b):
                    p = struct.unpack('<I', b)[0]
                    return struct.unpack('<f', bytes(uc.mem_read(p + 0x6C, 4)))[0]
                items.sort(key=key, reverse=True)
            elif cmp == 0xB749C0:  # 16-byte records by the float at +12, descending
                # the CRT's qsort on up to 8 elements is a selection sort that moves the greatest to the end (the comparator
                # answers -1 for a tie, so the first of equal keys stays the running greatest): where keys tie, which of
                # the points comes first is the algorithm's, not a stable sort's
                if num > 8:
                    raise RuntimeError('qsort stub: more than 8 elements')

                def cmp_records(a, b):  # 0xB749C0
                    ka, kb = struct.unpack('<f', a[12:16])[0], struct.unpack('<f', b[12:16])[0]
                    return -1 if kb <= ka else 1

                hi = num - 1
                while hi > 0:
                    largest = 0
                    for p in range(1, hi + 1):
                        if cmp_records(items[p], items[largest]) > 0:
                            largest = p
                    items[largest], items[hi] = items[hi], items[largest]
                    hi -= 1
            else:
                raise RuntimeError('qsort comparator %X' % cmp)
            for i, b in enumerate(items):
                uc.mem_write(base + i * width, b)

    def set_frustum(self, near, far, ortho, direction, eye):
        self.write_floats(0xD93D00, list(near))
        self.write_floats(0xD93CA4, [far])
        self.uc.mem_write(0xD93D60, bytes([1 if ortho else 0]))
        self.write_floats(0xD93D8C, list(direction))
        self.write_floats(0xD93D9C, list(eye))


def rand_dir():
    v = np.array([rng.uniform(-1, 1) for _ in range(3)], dtype=np.float64)
    return v / np.linalg.norm(v)


def frame(yaw, pitch, roll=0.0):
    """right, up, forward in the world (Z up) for a camera looking along (cos yaw cos pitch, sin yaw cos pitch, sin pitch)."""
    fwd = np.array([math.cos(yaw) * math.cos(pitch), math.sin(yaw) * math.cos(pitch), math.sin(pitch)])
    right = np.cross(fwd, [0, 0, 1.0])
    right /= np.linalg.norm(right)
    up = np.cross(right, fwd)
    c, s = math.cos(roll), math.sin(roll)
    r2 = right * c + up * s
    u2 = -right * s + up * c
    return r2, u2, fwd


def rand_camera():
    yaw = rng.uniform(0, 2 * math.pi)
    pitch = rng.uniform(-0.8, 0.8)
    roll = rng.choice([0.0, rng.uniform(-0.3, 0.3)])
    r, u, f = frame(yaw, pitch, roll)
    pos = [rng.uniform(-50, 50), rng.uniform(-50, 50), rng.uniform(0, 12)]
    c2w = [r[0], r[1], r[2], 0.0, u[0], u[1], u[2], 0.0, f[0], f[1], f[2], 0.0, pos[0], pos[1], pos[2], 1.0]
    fov = rng.uniform(0.6, 1.6)
    aspect = rng.uniform(1.2, 2.0)
    zn = rng.choice([0.05, 0.1, 0.3])
    zf = rng.choice([300.0, 1000.0, 3000.0])
    ys = 1.0 / math.tan(fov / 2)
    P = [ys / aspect, 0, 0, 0, 0, ys, 0, 0, 0, 0, zf / (zf - zn), 1.0, 0, 0, -zn * zf / (zf - zn), 0]
    return [float(f32(v)) for v in c2w], [float(f32(v)) for v in P], zn, zf, (r, u, f), pos


def mat_mul(a, b):
    a = np.array(a, dtype=np.float32).reshape(4, 4)
    b = np.array(b, dtype=np.float32).reshape(4, 4)
    return [float(v) for v in (a @ b).astype(np.float32).reshape(16)]


def view_proj(c2w, P):
    """The device's clip matrix: the inverse of the camera's frame, then the projection (row vectors)."""
    m = np.array(c2w, dtype=np.float64).reshape(4, 4)
    view = np.linalg.inv(m)
    return [float(f32(v)) for v in (view @ np.array(P, dtype=np.float64).reshape(4, 4)).reshape(16)]


def case_hull(e, out):
    n = rng.choice([3, 4, 4, 4, 5, 6])
    # points about a random plane
    centre = np.array([rng.uniform(-30, 30) for _ in range(3)])
    nrm = rand_dir()
    a = np.cross(nrm, rand_dir())
    a /= np.linalg.norm(a)
    b = np.cross(nrm, a)
    pts = []
    mode = rng.choice(['convex', 'shuffled', 'dup', 'loose'])
    ang0 = rng.uniform(0, 6.28)
    for i in range(n):
        ang = ang0 + 2 * math.pi * i / n + rng.uniform(-0.2, 0.2)
        rad = rng.uniform(1, 12)
        p = centre + a * math.cos(ang) * rad + b * math.sin(ang) * rad
        if mode == 'loose':
            p = p + nrm * rng.uniform(-0.01, 0.01)
        pts.append([float(f32(v)) for v in p])
    if mode == 'shuffled':
        rng.shuffle(pts)
    if mode == 'dup':
        pts.append(list(pts[0]))
        pts.append([pts[1][0] + 1e-6, pts[1][1], pts[1][2]])
    n = len(pts)
    weld = struct.unpack('<f', struct.pack('<I', 0x38D1B717))[0]
    src = e.alloc(12 * n)
    flat = [v for p in pts for v in p]
    e.write_floats(src, flat)
    dst = e.alloc(12 * n + 64)
    cnt = e.alloc(16)
    e.write_u32(cnt, [0xDEAD])
    e.call(0xB72F10, [dst, cnt, src, n, bits(weld)])
    c = e.read_u32(cnt, 1)[0] & 0xFFFF
    res = e.read_floats(dst, 3 * c)
    out.append('H %08X %d %s | %d %s' % (bits(weld), n, hx(flat), c, hx(res)))


def case_view(e, out):
    c2w, P, zn, zf, _, _ = rand_camera()
    e.write_floats(DEVICE + 0xA0, P)
    e.write_floats(DEVICE + 0x120, c2w)
    e.call(0x4A5860, [], ecx=MANAGER)
    A = e.read_floats(MANAGER + 0x2F4, 16)
    B = e.read_floats(MANAGER + 0x334, 16)
    out.append('V %s %s | %s %s' % (hx(P), hx(c2w), hx(A), hx(B)))


def rand_polygon(cam_pos, fwd, right):
    """A quad (or a triangle) standing 4 to 90 units in front of the camera, upright or tilted, wide or small."""
    dist = rng.uniform(4, 90)
    lateral = rng.uniform(-0.8, 0.8) * dist
    centre = np.array(cam_pos) + np.array([fwd[0], fwd[1], 0]) * dist + np.array([right[0], right[1], 0]) * lateral
    centre[2] = rng.uniform(-2, 12)
    width = rng.uniform(2, 40)
    height = rng.uniform(2, 30)
    yaw = rng.uniform(0, 6.28)
    ax = np.array([math.cos(yaw), math.sin(yaw), 0.0])
    tilt = rng.uniform(-0.3, 0.3)
    up = np.array([math.sin(tilt) * -math.sin(yaw), math.sin(tilt) * math.cos(yaw), math.cos(tilt)])
    corners = [centre - ax * width / 2 + up * height / 2, centre + ax * width / 2 + up * height / 2,
               centre + ax * width / 2 - up * height / 2, centre - ax * width / 2 - up * height / 2]
    if rng.random() < 0.15:
        corners = corners[:3]
    return [[float(f32(v)) for v in p] for p in corners]


def make_entry(e, poly):
    """0x4A3910 -> 0x4A5640: the 0xB4-byte entry from the world polygon (0xB72F10 inside)."""
    entry = e.alloc(0xB4)
    e.uc.mem_write(entry, b'\x00' * 0xB4)
    src = e.alloc(12 * len(poly))
    e.write_floats(src, [v for p in poly for v in p])
    info = e.alloc(16)
    e.write_u32(info, [src, len(poly)])
    e.call(0x4A3910, [info], ecx=entry)
    return entry


def entry_state(e, entry):
    f = e.read_floats(entry + 0x68, 2)
    return f[0], f[1], e.read_u32(entry + 0x64, 1)[0] & 0xFF


def case_sector(e, out):
    c2w, P, zn, zf, (r, u, f), pos = rand_camera()
    e.write_floats(DEVICE + 0xA0, P)
    e.write_floats(DEVICE + 0x120, c2w)
    e.call(0x4A5860, [], ecx=MANAGER)
    vp = view_proj(c2w, P)
    e.write_floats(DEVICE + 0x1A0, vp)
    merge = 1 if rng.random() < 0.8 else 0
    e.write_u32(DEVICE + 0x3CC, [merge])
    # the frustum: the near plane (the camera's forward as its normal, outward), the far distance
    fwd = [float(f32(v)) for v in f]
    near = [-fwd[0], -fwd[1], -fwd[2], float(f32(np.dot(fwd, pos) + zn))]
    far = float(f32(1.05 * (zf - zn)))
    eye = [float(f32(v)) for v in pos]
    e.set_frustum(near, far, False, fwd, eye)
    toClip = e.read_floats(MANAGER + 0x2F4, 16)
    fromClip = e.read_floats(MANAGER + 0x334, 16)
    count = rng.choice([1, 2, 3, 4, 5, 6])
    polys = [rand_polygon(pos, f, r) for _ in range(count)]
    entries = [make_entry(e, p) for p in polys]
    # the sector's array (the sub-object's +0xC array and +0x10 count)
    sub = e.alloc(0x40)
    arr = e.alloc(4 * len(entries))
    e.write_u32(arr, entries)
    e.write_u32(sub + 0xC, [arr, len(entries)])
    # the volume: the frustum's sides as planes pointing out (a convex wedge about the view), skip 1
    planes = []
    nside = rng.choice([0, 4, 5])
    for k in range(nside):
        nrm = rand_dir()
        planes.append([float(f32(nrm[0])), float(f32(nrm[1])), float(f32(nrm[2])),
                       float(f32(-np.dot(nrm, pos) - rng.uniform(20, 160)))])
    skip = rng.choice([0, 1]) if planes else 0
    rec = e.alloc(0x40)
    pl = e.alloc(16 * max(1, len(planes)))
    e.write_floats(pl, [v for p in planes for v in p] or [0.0] * 4)
    e.uc.mem_write(rec, bytes([len(planes), skip, 0, 0]))
    e.write_u32(rec + 8, [pl])
    # the list the parents carried: some of the occluders, in an order
    carried_idx = []
    if rng.random() < 0.4 and len(entries) > 1:
        carried_idx = rng.sample(range(len(entries)), rng.randint(1, min(3, len(entries) - 1)))
    lst = e.alloc(4 * 32)
    e.write_u32(lst, [entries[i] for i in carried_idx] + [0] * 8)
    cnt = e.alloc(16)
    e.write_u32(cnt, [len(carried_idx)])
    stamp = rng.randint(1, 1000)
    e.write_u32(MANAGER + 0x34, [stamp])
    # the carried occluders were gathered earlier in the view: project them so they have their extremes (a previous
    # entry would have; with the stamp of an earlier entry, so this one gathers them again)
    for i in carried_idx:
        e.call(0x4A4820, [], ecx=entries[i])
        e.write_u32(entries[i] + 8, [stamp - 1])
    gathers = 1 if rng.random() < 0.85 else 0
    e.write_u32(MANAGER + 0x2A4, [POOL])
    # 0x4A1FE0: gather, then prune (the sub-object `sub` is the sector's +0x20)
    e.call(0x4A1E60, [rec, lst, cnt], ecx=sub)
    e.call(0x4A52E0, [lst, cnt], ecx=MANAGER)
    n = e.read_u32(cnt, 1)[0]
    got = e.read_u32(lst, n)
    # the groups: the sector's flag set -> 0x47C540 then 0x4A3960 for the first three
    groups = []
    if gathers:
        sector = e.alloc(0x80)
        e.uc.mem_write(sector, b'\x00' * 0x80)
        e.write_u32(MANAGER + 0x2B0, [0])  # pair count (u16) and the next u16
        e.call(0x47C540, [sector + 0x20, rec], ecx=MANAGER)
        pairidx = struct.unpack('<H', bytes(e.uc.mem_read(sector + 0x48, 2)))[0]
        k = min(n, 3)
        e.call(0x4A3960, [pairidx, lst, (1 << k) - 1], ecx=MANAGER)
        pair = e.read_u32(PAIRS + pairidx * 8, 2)
        block = pair[1]
        gptr, gcount = e.read_u32(block + 4, 1)[0], e.uc.mem_read(block + 8, 1)[0]
        for g in range(gcount):
            rec16 = bytes(e.uc.mem_read(gptr + 16 * g, 16))
            cnt_g = rec16[0]
            pp = struct.unpack('<I', rec16[8:12])[0]
            groups.append(e.read_floats(pp, 4 * cnt_g))
    idx = {p: i for i, p in enumerate(entries)}
    fl = hx
    parts = ['S', fl(toClip), fl(fromClip), fl(vp), fl(near), fl([far]), fl(fwd), fl(eye), str(merge), str(gathers), str(stamp)]
    parts += [str(skip), str(len(planes)), fl([v for p in planes for v in p])]
    parts += [str(len(carried_idx))] + [str(i) for i in carried_idx]
    parts += [str(len(polys))]
    for p in polys:
        parts += [str(len(p)), fl([v for q in p for v in q])]
    parts += ['|', str(n)] + [str(idx[g]) for g in got]
    parts += [str(len(groups))]
    for g in groups:
        parts += [str(len(g) // 4), fl(g)]
    for g in got:
        a, k, pc = entry_state(e, g)
        parts += ['%08X' % bits(e.read_floats(g + 0x6C, 1)[0]), str(pc), '%08X' % bits(a)]
    out.append(' '.join(p for p in parts if p != ''))


def case_group(e, out):
    # 0xB65A20: a sphere under a matrix against a volume's planes, its far test and the plane groups
    radius = float(f32(rng.uniform(0.1, 20)))
    centre = [float(f32(rng.uniform(-60, 60))) for _ in range(3)]
    M = [1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0] + [float(f32(rng.uniform(-30, 30))) for _ in range(3)] + [1.0]
    near = [float(f32(v)) for v in list(rand_dir()) + [rng.uniform(-50, 50)]]
    far = float(f32(1e30))  # the volume's own planes and the far test pass: the answer is the groups'
    planes = []
    groups = []
    for _ in range(rng.choice([0, 1, 2, 3])):
        g = []
        for _ in range(rng.choice([1, 2, 4])):
            n = rand_dir()
            g.append([float(f32(n[0])), float(f32(n[1])), float(f32(n[2])), float(f32(rng.uniform(-100, 100)))])
        groups.append(g)
    sphere = e.alloc(0x40)
    e.uc.mem_write(sphere, b'\x00' * 0x40)
    e.write_floats(sphere + 0x10, centre)
    e.write_floats(sphere + 0x20, [radius])
    mat = e.alloc(64)
    e.write_floats(mat, M)
    rec = e.alloc(0x40)
    pl = e.alloc(16 * max(1, len(planes)))
    e.write_floats(pl, [v for p in planes for v in p] or [0.0] * 4)
    e.uc.mem_write(rec, bytes([len(planes), 0, 0, 0]))
    e.write_u32(rec + 8, [pl])
    garr = e.alloc(16 * max(1, len(groups)))
    for gi, g in enumerate(groups):
        gp = e.alloc(16 * len(g))
        e.write_floats(gp, [v for p in g for v in p])
        e.uc.mem_write(garr + 16 * gi, bytes([len(g)]) + b'\x00' * 15)
        e.write_u32(garr + 16 * gi + 8, [gp])
    block = e.alloc(16)
    e.write_u32(block, [rec, garr, len(groups)])
    # the near plane goes in XMM0 (the routine's vec4 argument)
    e.uc.reg_write(UC_X86_REG_XMM0, int.from_bytes(struct.pack('<4f', *near), 'little'))
    ret = e.call(0xB65A20, [sphere, mat, block, bits(far)])
    parts = ['G', hx(centre), '%08X' % bits(radius), hx(M), hx(near), '%08X' % bits(far), str(len(planes)), hx([v for p in planes for v in p]),
             str(len(groups))]
    for g in groups:
        parts += [str(len(g)), hx([v for p in g for v in p])]
    parts += ['|', str(ret & 0xFF)]
    out.append(' '.join(x for x in parts if x != ''))


def case_box_group(e, out):
    # 0xB70D30: an oriented box (centre, half-sizes in its own space) under a matrix against plane groups (no volume
    # planes, a far distance that passes: the answer is the groups')
    half = [float(f32(rng.uniform(0.2, 8))) for _ in range(3)]
    centre = [float(f32(rng.uniform(-20, 20))) for _ in range(3)]
    R = rand_rot3()
    sx = [rng.choice([1.0, 1.0, rng.uniform(0.5, 3)]) for _ in range(3)]
    M = [float(f32(R[0][0] * sx[0])), float(f32(R[0][1] * sx[0])), float(f32(R[0][2] * sx[0])), 0.0,
         float(f32(R[1][0] * sx[1])), float(f32(R[1][1] * sx[1])), float(f32(R[1][2] * sx[1])), 0.0,
         float(f32(R[2][0] * sx[2])), float(f32(R[2][1] * sx[2])), float(f32(R[2][2] * sx[2])), 0.0] + \
        [float(f32(rng.uniform(-40, 40))) for _ in range(3)] + [1.0]
    near = [float(f32(v)) for v in list(rand_dir()) + [rng.uniform(-50, 50)]]
    far = float(f32(1e30))
    groups = []
    for _ in range(rng.choice([1, 1, 2, 3])):
        g = []
        for _ in range(rng.choice([1, 2, 4])):
            n = rand_dir()
            g.append([float(f32(n[0])), float(f32(n[1])), float(f32(n[2])), float(f32(rng.uniform(-60, 60)))])
        groups.append(g)
    box = e.alloc(0x40)
    e.uc.mem_write(box, b'\x00' * 0x40)
    e.write_floats(box + 0x10, centre + [0.0])
    e.write_floats(box + 0x20, half + [0.0])
    mat = e.alloc(64)
    e.write_floats(mat, M)
    rec = e.alloc(0x40)
    pl = e.alloc(16)
    e.write_floats(pl, [0.0] * 4)
    e.uc.mem_write(rec, bytes([0, 0, 0, 0]))
    e.write_u32(rec + 8, [pl])
    garr = e.alloc(16 * len(groups))
    for gi, g in enumerate(groups):
        gp = e.alloc(16 * len(g))
        e.write_floats(gp, [v for p in g for v in p])
        e.uc.mem_write(garr + 16 * gi, bytes([len(g)]) + b'\x00' * 15)
        e.write_u32(garr + 16 * gi + 8, [gp])
    block = e.alloc(16)
    e.write_u32(block, [rec, garr, len(groups)])
    nearp = e.alloc(16)
    e.write_floats(nearp, near)
    ret = e.call(0xB70D30, [mat, block, bits(far), nearp], ecx=box)
    parts = ['B', hx(centre), hx(half), hx(M), str(len(groups))]
    for g in groups:
        parts += [str(len(g)), hx([v for p in g for v in p])]
    parts += ['|', str(ret & 0xFF)]
    out.append(' '.join(parts))


def make_block(e, planes, groups):
    """The view's volume record (planes at +8, count byte at +0) and the block 0xB70D30 / 0xB65A20 / 0xB79080 read:
    the record, the groups' array (16 bytes each: count byte, planes at +8) and the group count."""
    rec = e.alloc(0x40)
    pl = e.alloc(16 * max(1, len(planes)))
    e.write_floats(pl, [v for p in planes for v in p] or [0.0] * 4)
    e.uc.mem_write(rec, bytes([len(planes), 0, 0, 0]))
    e.write_u32(rec + 8, [pl])
    garr = e.alloc(16 * max(1, len(groups)))
    for gi, g in enumerate(groups):
        gp = e.alloc(16 * len(g))
        e.write_floats(gp, [v for p in g for v in p])
        e.uc.mem_write(garr + 16 * gi, bytes([len(g)]) + b'\x00' * 15)
        e.write_u32(garr + 16 * gi + 8, [gp])
    block = e.alloc(16)
    e.write_u32(block, [rec, garr, len(groups)])
    return block


def rand_planes_around(centre, reach):
    """Planes with unit normals, offset so that about half of them clip a body of this size at this place."""
    planes = []
    for _ in range(rng.choice([1, 2, 3, 4, 5])):
        n = rand_dir()
        d = -float(np.dot(n, centre)) + rng.uniform(-1.5, 1.5) * reach
        planes.append([float(f32(n[0])), float(f32(n[1])), float(f32(n[2])), float(f32(d))])
    return planes


def rand_far_and_near(centre, reach):
    """A near plane through a random place and a far distance that straddles the body about half of the time."""
    n = rand_dir()
    near = [float(f32(n[0])), float(f32(n[1])), float(f32(n[2])),
            float(f32(-float(np.dot(n, centre)) + rng.uniform(-1, 1) * reach))]
    far = float(f32(rng.choice([1e30, rng.uniform(0.0, 2.5) * reach])))
    return near, far


def rand_groups(centre, reach):
    groups = []
    for _ in range(rng.choice([0, 0, 1, 2])):
        g = []
        for _ in range(rng.choice([1, 2, 4])):
            n = rand_dir()
            g.append([float(f32(n[0])), float(f32(n[1])), float(f32(n[2])),
                      float(f32(-float(np.dot(n, centre)) + rng.uniform(-1.5, 1.5) * reach))])
        groups.append(g)
    return groups


def rand_matrix(scaled=True):
    R = rand_rot3()
    sx = [rng.choice([1.0, 1.0, rng.uniform(0.5, 3)]) if scaled else 1.0 for _ in range(3)]
    return [float(f32(R[0][0] * sx[0])), float(f32(R[0][1] * sx[0])), float(f32(R[0][2] * sx[0])), 0.0,
            float(f32(R[1][0] * sx[1])), float(f32(R[1][1] * sx[1])), float(f32(R[1][2] * sx[1])), 0.0,
            float(f32(R[2][0] * sx[2])), float(f32(R[2][1] * sx[2])), float(f32(R[2][2] * sx[2])), 0.0] + \
        [float(f32(rng.uniform(-40, 40))) for _ in range(3)] + [1.0]


def tail(parts, planes, groups, ret):
    parts += [str(len(planes)), hx([v for p in planes for v in p]), str(len(groups))]
    for g in groups:
        parts += [str(len(g)), hx([v for p in g for v in p])]
    parts += ['|', str(ret & 0xFF)]
    return ' '.join(x for x in parts if x != '')


def case_box_volume(e, out):
    # 0xB70D30 whole: the volume's planes, the far distance along the near plane, then the groups
    half = [float(f32(rng.uniform(0.2, 8))) for _ in range(3)]
    centre = [float(f32(rng.uniform(-20, 20))) for _ in range(3)]
    M = rand_matrix()
    where = [M[12] + centre[0], M[13] + centre[1], M[14] + centre[2]]
    reach = max(half) * 2.0
    planes = rand_planes_around(where, reach)
    near, far = rand_far_and_near(where, reach)
    groups = rand_groups(where, reach)
    box = e.alloc(0x40)
    e.uc.mem_write(box, b'\x00' * 0x40)
    e.write_floats(box + 0x10, centre + [0.0])
    e.write_floats(box + 0x20, half + [0.0])
    mat = e.alloc(64)
    e.write_floats(mat, M)
    block = make_block(e, planes, groups)
    nearp = e.alloc(16)
    e.write_floats(nearp, near)
    ret = e.call(0xB70D30, [mat, block, bits(far), nearp], ecx=box)
    out.append(tail(['F', hx(centre), hx(half), hx(M), hx(near), '%08X' % bits(far)], planes, groups, ret))


def case_sphere_volume(e, out):
    # 0xB65A20 whole
    radius = float(f32(rng.uniform(0.1, 20)))
    centre = [float(f32(rng.uniform(-60, 60))) for _ in range(3)]
    M = [1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0] + [float(f32(rng.uniform(-30, 30))) for _ in range(3)] + [1.0]
    where = [M[12] + centre[0], M[13] + centre[1], M[14] + centre[2]]
    planes = rand_planes_around(where, radius * 2)
    near, far = rand_far_and_near(where, radius * 2)
    groups = rand_groups(where, radius * 2)
    sphere = e.alloc(0x40)
    e.uc.mem_write(sphere, b'\x00' * 0x40)
    e.write_floats(sphere + 0x10, centre)
    e.write_floats(sphere + 0x20, [radius])
    mat = e.alloc(64)
    e.write_floats(mat, M)
    block = make_block(e, planes, groups)
    e.uc.reg_write(UC_X86_REG_XMM0, int.from_bytes(struct.pack('<4f', *near), 'little'))
    ret = e.call(0xB65A20, [sphere, mat, block, bits(far)])
    out.append(tail(['Q', hx(centre), '%08X' % bits(radius), hx(M), hx(near), '%08X' % bits(far)], planes, groups, ret))


def case_cone_volume(e, out):
    # 0xB79080 whole, the cone 0xB781C0 makes from (far, angle): +0x10 far, +0x20 far cos a, +0x18 far sin a, +0x1C the
    # end disc's radius
    length = float(f32(rng.uniform(1, 40)))
    angle = float(f32(rng.uniform(0.15, 1.4)))
    cone = e.alloc(0x40)
    e.uc.mem_write(cone, b'\x00' * 0x40)
    # (0xB781C0 itself calls the C runtime's trigonometry, which the image does not carry: its stores are made here)
    shoulder_distance = float(f32(f32(math.cos(angle)) * f32(length)))
    shoulder_radius = float(f32(f32(math.sin(angle)) * f32(length)))
    end_radius = float(f32(f32(shoulder_radius) - f32(f32(length) - f32(shoulder_distance)) / f32(math.tan(angle))))
    e.write_floats(cone + 0x10, [length, angle])
    e.write_floats(cone + 0x18, [shoulder_radius, end_radius, shoulder_distance])
    M = rand_matrix(scaled=False)
    M = M[:12] + [float(f32(rng.uniform(-30, 30))) for _ in range(3)] + [1.0]
    where = [M[12] + M[4] * length * 0.5, M[13] + M[5] * length * 0.5, M[14] + M[6] * length * 0.5]
    planes = rand_planes_around(where, length)
    near, far = rand_far_and_near(where, length)
    groups = rand_groups(where, length)
    mat = e.alloc(64)
    e.write_floats(mat, M)
    block = make_block(e, planes, groups)
    nearp = e.alloc(16)
    e.write_floats(nearp, near)
    ret = e.call(0xB79080, [mat, block, bits(far), nearp], ecx=cone)
    out.append(tail(['K', '%08X' % bits(length), '%08X' % bits(angle), hx(M), hx(near), '%08X' % bits(far)], planes, groups, ret))


def case_sun(e, out):
    # 0x49DA40 whole (the sun buffer's cascades): the view's frustum cut at f_MaxShadowDist x the splits, each cascade's
    # box in the light's view and its hull record (the planes the collecting view's +0x230 points at)
    uc = e.uc
    count = rng.choice([1, 2, 3, 4, 4, 4])
    _, _, _, _, (right, up, fwd), pos = rand_camera()
    second = up * rng.choice([1.0, -1.0])
    fov = float(f32(rng.uniform(0.6, 1.6)))
    near = float(f32(rng.choice([0.05, 0.1, 0.3])))
    width, height = rng.choice([(1280, 720), (1920, 1080), (1024, 768), (800, 600), (2560, 1440)])
    viewport = 512
    max_dist = float(f32(rng.choice([150.0, 300.0, 300.0, 500.0, 1000.0])))
    factor = float(f32(rng.choice([0.333, 0.25, 0.4, 0.5])))
    vp = [float(f32(rng.uniform(0.5, 1.5))) for _ in range(4)]
    scale = rng.choice([1.0, 1.0, 0.5, 2.0])
    cx, cy, cz = [rng.uniform(-100, 100) for _ in range(3)]
    vmin = [float(f32(cx - 500 * scale)), float(f32(cy - 500 * scale)), float(f32(cz - 200 * scale))]
    vmax = [float(f32(cx + 500 * scale)), float(f32(cy + 500 * scale)), float(f32(cz + 200 * scale))]
    # the light: Y its direction (pointing down-ish), X and Z the rest of an orthonormal frame
    ly = rand_dir()
    ly[2] = -abs(ly[2]) - 0.2
    ly /= np.linalg.norm(ly)
    lx = np.cross(ly, rand_dir())
    lx /= np.linalg.norm(lx)
    lz = np.cross(lx, ly)
    lpos = [float(f32(rng.uniform(-300, 300))) for _ in range(3)]
    cam_rows = [float(f32(v)) for v in list(right) + list(second) + list(fwd)]
    lx, lz, ly = [[float(f32(v)) for v in vec] for vec in (lx, lz, ly)]
    pos = [float(f32(v)) for v in pos]

    # the buffer object, its light and pt_Sun, the camera and viewport objects, the cascade and hull records
    buf = e.alloc(0x200)
    light = e.alloc(0x200)
    pt = e.alloc(0x100)
    cam_obj = e.alloc(0x200)
    vp_obj = e.alloc(0x100)
    settings = e.alloc(0x1000)
    casc = e.alloc(0x140 * 4 + 0x100)
    hull = e.alloc(0x10 * 4)
    points = e.alloc(0x400 * 4)
    planes = e.alloc(0x400 * 4)
    mat = e.alloc(64)
    for base, size in ((buf, 0x200), (light, 0x200), (pt, 0x100), (cam_obj, 0x200), (vp_obj, 0x100), (settings, 0x1000),
                       (casc, 0x240), (hull, 0x40), (points, 0x1000), (planes, 0x1000)):
        uc.mem_write(base, b'\x00' * size)
    # DAT_00DB9338 (1, 0, 0) and DAT_00DB9344 (0, 1, 0): the x and y axes, which the startup code (0xC5A610, 0xC5A690) sets
    e.write_floats(0xDB9338, [1.0, 0.0, 0.0, 0.0, 1.0, 0.0])
    e.write_u32(0xD93CA0, [DEVICE])
    e.write_u32(DEVICE + 0x450, [settings])
    e.write_u32(0xD94460, [cam_obj])
    e.write_floats(cam_obj + 0x84, [fov])
    e.write_floats(cam_obj + 0x118, [near])
    e.write_u32(0xD93F68, [vp_obj])
    e.write_u32(vp_obj + 0x2C, [width, height])
    # the camera matrix (rows X, second, Y, position)
    e.write_floats(mat, cam_rows[0:3] + [0.0] + cam_rows[3:6] + [0.0] + cam_rows[6:9] + [0.0] + pos + [1.0])
    # the light object: 0x506E10 reads +0x20 X, +0x40 Z, +0x30 Y and +0x50 the position; +0xAD the bias byte, +0xB8 pt_Sun
    e.write_floats(light + 0x20, lx)
    e.write_floats(light + 0x30, ly)
    e.write_floats(light + 0x40, lz)
    e.write_floats(light + 0x50, lpos)
    uc.mem_write(light + 0xAD, bytes([32]))
    e.write_u32(light + 0xB8, [pt])
    uc.mem_write(pt, bytes([count, 4, 255, 0]))
    e.write_floats(pt + 4, [max_dist, factor, 1.0] + vmin + vmax)
    e.write_floats(pt + 0x28, [1.0] * 4 + [1.0] * 4 + [1.0] * 4 + [1.0] * 4)
    e.write_floats(pt + 0x58, vp)
    e.write_u32(buf + 0x90, [light])
    uc.mem_write(buf + 0x68, struct.pack('<HH', viewport, 2048))
    e.write_u32(buf + 0x5C, [casc])
    e.write_u32(buf + 0x60, [hull])
    e.write_u32(buf + 0x94, [0x80000])
    for k in range(4):
        e.write_u32(hull + 0x10 * k + 4, [points + 0x400 * k])
        e.write_u32(hull + 0x10 * k + 8, [planes + 0x400 * k])
    # what goes into the hull and what comes out of it, per cascade (the stack of 0x49DA40 after each call of 0xB72F10)
    seen = []
    view_seen = []

    def after_hull(uc_, address, size, user):
        ebp = uc.reg_read(UC_X86_REG_EBP)
        n = struct.unpack('<H', bytes(uc.mem_read(ebp - 0x48, 2)))[0]
        seen.append((struct.unpack('<24f', bytes(uc.mem_read(ebp - 0x1F0, 96))),
                     struct.unpack('<%df' % (3 * n), bytes(uc.mem_read(ebp - 0x490, 12 * n)))))
        view_seen[:] = [struct.unpack('<16f', bytes(uc.mem_read(uc.reg_read(UC_X86_REG_ESI), 64)))]

    hook = uc.hook_add(UC_HOOK_CODE, after_hull, begin=0x49F68E, end=0x49F68E)
    e.call(0x49DA40, [mat], ecx=buf, limit=4000000)
    uc.hook_del(hook)
    parts = ['W', str(count), str(width), str(height), str(viewport), hx([fov, near]), hx(cam_rows + pos),
             hx([max_dist, factor] + vp + vmin + vmax + lx + lz + ly + lpos), hx(view_seen[0])]
    tail_parts = []
    for k in range(count):
        rec = casc + 0x140 * k
        box = e.read_floats(rec + 0xEC, 6)   # zNear, zFar, left, right, bottom, top
        znear, zfar, left, right, bottom, top = box
        h = hull + 0x10 * k
        header = bytes(uc.mem_read(h, 3))
        plane_count, skip, n = header[0], header[1], header[2]
        if n == 0:
            return  # an empty polygon reads the previous cascade's stale first point: not a case
        pl = e.read_floats(planes + 0x400 * k, 4 * plane_count)
        pts_in, pts_out = seen[k]
        tail_parts += [hx([left, right, bottom, top, znear, zfar]), str(plane_count), str(skip), hx(pl), hx(pts_in),
                       str(len(pts_out) // 3), hx(pts_out)]
    out.append(' '.join(parts + ['|'] + tail_parts))


def rand_rot3():
    ax = rand_dir()
    ang = rng.uniform(0, 6.2831853)
    a = np.array(ax, dtype=np.float64)
    c, s = math.cos(ang), math.sin(ang)
    x, y, z = a
    return np.array([[c + x * x * (1 - c), x * y * (1 - c) - z * s, x * z * (1 - c) + y * s],
                     [y * x * (1 - c) + z * s, c + y * y * (1 - c), y * z * (1 - c) - x * s],
                     [z * x * (1 - c) - y * s, z * y * (1 - c) + x * s, c + z * z * (1 - c)]]).astype(np.float64)


def main():
    exe, path = sys.argv[1], sys.argv[2]
    e = Occ(exe)
    out = []
    heap0 = e.heap_top
    counts = {'H': 400, 'V': 120, 'S': 600, 'G': 400, 'B': 400, 'F': 600, 'Q': 400, 'K': 600, 'W': 400}
    for kind, fn in (('H', case_hull), ('V', case_view), ('S', case_sector), ('G', case_group), ('B', case_box_group),
                     ('F', case_box_volume), ('Q', case_sphere_volume), ('K', case_cone_volume), ('W', case_sun)):
        for _ in range(counts[kind]):
            e.heap_top = heap0  # each case builds its own memory image
            fn(e, out)
    with open(path, 'w') as fh:
        fh.write('\n'.join(out) + '\n')
    print(len(out), 'cases')


if __name__ == '__main__':
    main()
