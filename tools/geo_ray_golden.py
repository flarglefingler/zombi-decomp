"""Golden vectors for K3D_geometric's ray cast, made by running ZOMBI.exe's own code.

    python3 tools/geo_ray_golden.py <ZOMBI.exe> tools/geo_ray_golden.txt

The routine (K3D_geometric::b_RayCast 0x512940, with 0x63D130 making the ray record, 0xB77700 the box test,
0x513080 / 0xB772E0 the triangle, 0x512310 / 0x5135F0 the octree walk) is called under Unicorn (an x86
emulator; pip install unicorn pefile numpy) on invented meshes laid out as the exe keeps them (the point
table at geo+0x30, the elements at +0x6C, the bounding volume at +0x10 with the exe's own box and sphere
classes, the octree at +0x84), placed by random transforms (rotated, translated, scaled) and cast through
with rays that hit, graze, start on vertices and edges, and carry a cached triangle. The file is the input
of `zd_physics --geo-ray-check` (tools/regress.sh, geo_ray), which runs the engine's k3d::GeometricRay on
the same input and compares every result to the bit. Line formats (floats as hex bits, u32 as decimal):

    M <id> <nPoints> <nElements> <kind: 0 box 1 sphere> <volume: 6 hex> <nNodes>
    P <x y z>...                                    the points
    E <nTriangles> <p0 p1 p2>...                    one line per element
    O <min xyz> <max xyz>                           the octree's box (nNodes > 0), then per node
    N <q0..q5> <info> <nLists> [<element> <count> <triangle>...]...
    R <id> <flags> <cached element> <cached triangle> | <ray vector: 3> | <origin: 3> | <direction: 3> |
      <matrix m: 16> <matrix r: 16> <t: 3> <flags> | <hit> <position: 3> <normal: 3> <distance>
      <element> <triangle> <cached element> <cached triangle>

(the ray's length is the length of the ray vector, 0x63D130; the unit direction of a cast is the engine's to
find, the exe's is the argument). Nothing of the game's data is in the file: only numbers the exe's code
makes of invented meshes.
"""
import math
import random
import struct
import sys

import numpy as np

sys.path.insert(0, __file__.rsplit('/', 1)[0])
from motion_pairs_golden import Emu  # noqa: E402

rng = random.Random(4321)
f32 = np.float32


def bits(x):
    return struct.unpack('<I', struct.pack('<f', x))[0]


def hx(vals):
    return ' '.join(f"{bits(float(v)):08X}" for v in vals)


def rand_rot():
    ax = np.array([rng.gauss(0, 1) for _ in range(3)])
    ax /= np.linalg.norm(ax)
    ang = rng.uniform(0, 6.2831853)
    c, s = math.cos(ang), math.sin(ang)
    x, y, z = ax
    m = np.array([[c + x*x*(1-c), x*y*(1-c) - z*s, x*z*(1-c) + y*s],
                  [y*x*(1-c) + z*s, c + y*y*(1-c), y*z*(1-c) - x*s],
                  [z*x*(1-c) - y*s, z*y*(1-c) + x*s, c + z*z*(1-c)]], dtype=np.float32)
    return m.T  # rows = the axes


def yaw(ang):
    c, s = math.cos(ang), math.sin(ang)
    return np.array([[c, s, 0], [-s, c, 0], [0, 0, 1]], dtype=np.float32)


# ---- meshes -------------------------------------------------------------------------------------------

def make_mesh(kind):
    """kind: 'terrain' (a height field, triangles mostly facing up, some flipped), 'soup' (random triangles),
    'steps' (axis-aligned steps and walls, shared edges, coincident heights)."""
    pts = []
    elements = []
    if kind == 'terrain':
        n = rng.randint(3, 7)
        step = rng.uniform(0.5, 4.0)
        index = {}
        for i in range(n + 1):
            for j in range(n + 1):
                index[i, j] = len(pts)
                z = rng.choice([0.0, 0.0, rng.uniform(-1, 1), 2.0])
                pts.append((i * step + rng.uniform(-0.01, 0.01), j * step + rng.uniform(-0.01, 0.01), z))
        tris = []
        for i in range(n):
            for j in range(n):
                a, b, c, d = index[i, j], index[i + 1, j], index[i + 1, j + 1], index[i, j + 1]
                if rng.random() < 0.5:
                    tris += [(a, b, c), (a, c, d)]
                else:
                    tris += [(a, b, d), (b, c, d)]
        # a few flipped (clockwise from above) and a few repeated
        tris = [(t[0], t[2], t[1]) if rng.random() < 0.15 else t for t in tris]
        rng.shuffle(tris)
        split = rng.randint(1, 3)
        cuts = sorted(rng.sample(range(len(tris)), split - 1)) if split > 1 else []
        prev = 0
        for cut in cuts + [len(tris)]:
            elements.append(tris[prev:cut])
            prev = cut
    elif kind == 'steps':
        base = [(0, 0, 0), (4, 0, 0), (4, 4, 0), (0, 4, 0), (0, 0, 1.5), (4, 0, 1.5), (4, 4, 1.5), (0, 4, 1.5),
                (8, 0, 1.5), (8, 4, 1.5)]
        pts = [(x * 1.0, y * 1.0, z * 1.0) for x, y, z in base]
        tris = [(0, 1, 2), (0, 2, 3), (4, 5, 6), (4, 6, 7), (5, 8, 9), (5, 9, 6), (0, 1, 5), (0, 5, 4), (1, 2, 6),
                (1, 6, 5), (2, 3, 7), (2, 7, 6)]
        if rng.random() < 0.5:
            tris = [(t[0], t[2], t[1]) for t in tris]
        elements = [tris[:6], tris[6:]]
    else:
        count = rng.randint(2, 40)
        for _ in range(count * 3):
            pts.append((rng.uniform(-6, 6), rng.uniform(-6, 6), rng.uniform(-3, 3)))
        tris = [(3 * k, 3 * k + 1, 3 * k + 2) for k in range(count)]
        elements = [tris[:count // 2], tris[count // 2:]]
    pts = [tuple(float(f32(v)) for v in p) for p in pts]
    return pts, [e for e in elements if e] or [[(0, 1, 2)]]


def mesh_box(pts):
    lo = [min(p[k] for p in pts) for k in range(3)]
    hi = [max(p[k] for p in pts) for k in range(3)]
    return lo, hi


def build_octree(pts, elements, box_lo, box_hi):
    """Nodes in the exe's layout: children of a node are contiguous from `info >> 2`; a leaf lists its
    triangles per element. Returns (nodes, flat count) with quantised boxes."""
    ext = [max(box_hi - box_lo, 1e-3) for box_lo, box_hi in zip(box_lo, box_hi)]
    nodes = []

    def tri_box(t):
        v = [pts[i] for i in t]
        return [min(p[k] for p in v) for k in range(3)], [max(p[k] for p in v) for k in range(3)]

    boxes = [[tri_box(t) for t in e] for e in elements]

    def quant(lo, hi):
        ql = [max(0, min(255, int(math.floor(255.0 * (lo[k] - box_lo[k]) / ext[k])) - 1)) for k in range(3)]
        qh = [max(0, min(255, int(math.ceil(255.0 * (hi[k] - box_lo[k]) / ext[k])) + 1)) for k in range(3)]
        return ql, qh

    def dequant(q):
        # as the exe: (max - min) * q * (1/255) + min, in float
        out = []
        for k in range(3):
            out.append(float(f32(f32(f32(f32(box_hi[k]) - f32(box_lo[k])) * f32(q[k])) * f32(0.003921568859368563)) + f32(box_lo[k])))
        return out

    items = [(e, t) for e, el in enumerate(elements) for t in range(len(el))]
    # the root is inner; its children are leaves or inner nodes with two leaves of their own, so every node's
    # children are contiguous from `info >> 2`
    root_axes = rng.choice([[0], [1], [2], [0, 1], [0, 2], [1, 2], [0, 1, 2]])
    cells = [(list(box_lo), list(box_hi))]
    for k in root_axes:
        split = []
        for clo, chi in cells:
            mid = (clo[k] + chi[k]) * 0.5
            a_hi = list(chi); a_hi[k] = mid
            b_lo = list(clo); b_lo[k] = mid
            split.append((clo, a_hi))
            split.append((b_lo, chi))
        cells = split
    nodes.append(None)  # the root
    first = len(nodes)
    for _ in cells:
        nodes.append(None)
    for n, (clo, chi) in enumerate(cells):
        ql, qh = quant(clo, chi)
        node_lo, node_hi = dequant(ql), dequant(qh)
        keep = [(e, t) for e, t in items
                if all(boxes[e][t][0][k] <= node_hi[k] and boxes[e][t][1][k] >= node_lo[k] for k in range(3))]
        if rng.random() < 0.5 and len(keep) > 4:
            # a second level: this child splits once more, its own children leaves after the current end
            sub_axes = rng.choice([[0], [1], [2]])
            sub = []
            k = sub_axes[0]
            mid = (clo[k] + chi[k]) * 0.5
            a_hi = list(chi); a_hi[k] = mid
            b_lo = list(clo); b_lo[k] = mid
            sub = [(list(clo), a_hi), (b_lo, list(chi))]
            sfirst = len(nodes)
            nodes.append(None)
            nodes.append(None)
            for m, (slo, shi) in enumerate(sub):
                sql, sqh = quant(slo, shi)
                snlo, snhi = dequant(sql), dequant(sqh)
                skeep = [(e, t) for e, t in keep
                         if all(boxes[e][t][0][kk] <= snhi[kk] and boxes[e][t][1][kk] >= snlo[kk] for kk in range(3))]
                lists = {}
                for e, t in skeep:
                    lists.setdefault(e, []).append(t)
                nodes[sfirst + m] = ('leaf', sql + sqh, lists)
            nodes[first + n] = ('inner', ql + qh, sfirst, 1)
        else:
            lists = {}
            for e, t in keep:
                lists.setdefault(e, []).append(t)
            nodes[first + n] = ('leaf', ql + qh, lists)
    rq_lo, rq_hi = quant(box_lo, box_hi)
    nodes[0] = ('inner', rq_lo + rq_hi, first, {2: 1, 4: 2, 8: 3}[len(cells)])
    return nodes


# ---- the exe's memory ----------------------------------------------------------------------------------

class Placed:
    def __init__(self, e, pts, elements, vol_kind, vol, nodes, oct_box):
        self.e = e
        self.points = e.alloc(12 * len(pts))
        e.write_floats(self.points, [v for p in pts for v in p])
        self.elements = e.alloc(0x1C * len(elements))
        for i, el in enumerate(elements):
            tris = e.alloc(0x1E * max(1, len(el)))
            for k, t in enumerate(el):
                e.uc.mem_write(tris + 0x1E * k, struct.pack('<HHH', *t) + b'\0' * 24)
            e.uc.mem_write(self.elements + 0x1C * i, struct.pack('<IHHI', len(el), 0, 0, tris) + b'\0' * 12)
        self.volume = e.alloc(0x40)
        if vol_kind == 0:
            e.uc.mem_write(self.volume, struct.pack('<I', 0xC6C3D0))
            e.write_floats(self.volume + 0x10, list(vol[0:3]) + [1.0])
            e.write_floats(self.volume + 0x20, list(vol[3:6]) + [1.0])
        else:
            e.uc.mem_write(self.volume, struct.pack('<I', 0xD0E018))
            e.write_floats(self.volume + 0x10, list(vol[0:3]) + [1.0])
            e.write_floats(self.volume + 0x20, [vol[3]] * 4)
        self.octree = 0
        if nodes:
            self.octree = e.alloc(0x40)
            node_mem = e.alloc(0xC * len(nodes))
            e.write_floats(self.octree, list(oct_box[0]) + list(oct_box[1]))
            e.write_u32(self.octree + 0x1C, [node_mem])
            for i, node in enumerate(nodes):
                if node[0] == 'leaf':
                    lists = node[2]
                    keys = sorted(lists)
                    lmem = e.alloc(8 * max(1, len(keys)))
                    for k, el in enumerate(keys):
                        tmem = e.alloc(2 * max(1, len(lists[el])))
                        e.uc.mem_write(tmem, struct.pack('<%dH' % len(lists[el]), *lists[el]))
                        e.uc.mem_write(lmem + 8 * k, struct.pack('<HHI', el, len(lists[el]), tmem))
                    info = len(keys) << 2
                    e.uc.mem_write(node_mem + 0xC * i, bytes(node[1]) + struct.pack('<HI', info, lmem))
                else:
                    info = (node[2] << 2) | node[3]
                    e.uc.mem_write(node_mem + 0xC * i, bytes(node[1]) + struct.pack('<HI', info, 0))
        self.geo = e.alloc(0xA0)
        e.write_u32(self.geo + 0x10, [self.volume])
        e.write_u32(self.geo + 0x30, [self.points])
        e.write_u32(self.geo + 0x68, [len(elements), self.elements])
        e.write_u32(self.geo + 0x84, [self.octree])
        e.write_u32(self.geo + 0x8C, [0])
        total = sum(len(el) for el in elements)
        bitset = e.alloc(4 * (total // 32 + 2))
        scratch = e.alloc(0x400)
        e.write_u32(scratch + 0x308, [bitset])
        self.scratch = scratch
        self.bitset = bitset
        self.total = total


def tr_matrix(R, scale, t, scaled):
    """The 0x90-byte block: m (axes with scale), r (axes without), t, flags."""
    m = [0.0] * 16
    r = [0.0] * 16
    for i in range(3):
        for c in range(3):
            r[4 * i + c] = float(R[i][c])
            m[4 * i + c] = float(R[i][c]) * (scale[i] if scaled else 1.0)
    r[15] = 1.0
    m[15] = 1.0
    return m, r, list(t), 1 if scaled else 0


def run_case(e, placed, flags, cached, vec, origin, direction, matrix):
    m, r, t, mflags = matrix
    mat = e.alloc(0x90)
    e.write_floats(mat, m)
    e.write_floats(mat + 0x40, r)
    e.write_floats(mat + 0x80, t)
    e.write_u32(mat + 0x8C, [mflags])
    vp = e.alloc(16)
    e.write_floats(vp, list(vec))
    op = e.alloc(16)
    e.write_floats(op, list(origin))
    dp = e.alloc(16)
    e.write_floats(dp, list(direction))
    rec = e.alloc(0x60)
    e.uc.mem_write(rec, b'\0' * 0x60)
    # 0x63D130 (rec, flags, vector, cache flag): the exe's own record start; the caller then copies the
    # cache as 0x7A6370 does
    e.call(0x63D130, [rec, flags, vp, 1])
    e.write_u32(rec + 0x4C, [cached[0], cached[1]])
    # DAT_00D93CA0 -> the scratch whose +0x308 is the visited bitset
    e.write_u32(0xD93CA0, [placed.scratch])
    e.uc.mem_write(placed.bitset, b'\xff' * (4 * (placed.total // 32 + 2)))  # the exe clears it itself
    ret = e.call(0x512940, [mat, op, dp, rec, rec + 0x30, rec + 0x34, rec + 0x4C, rec + 0x50, 0, 0], ecx=placed.geo)
    pos = e.read_floats(rec, 3)
    nor = e.read_floats(rec + 0x0C, 3)
    dist = e.read_floats(rec + 0x24, 1)
    other = e.read_u32(rec + 0x30, 2)
    cache = e.read_u32(rec + 0x4C, 2)
    return ret & 0xFFFFFFFF, pos, nor, dist[0], other, cache


def main():
    exe, out = sys.argv[1], sys.argv[2]
    e = Emu(exe)
    # memset (0xAA1F98) is the C runtime's, a jump through an import the emulator doesn't have: put its
    # plain cdecl behaviour there (the cast clears its visited bitset with it, the record start its 0x30 bytes)
    e.uc.mem_write(0xAA1F98, bytes.fromhex('578B7C24088B44240C8B4C2410F3AA8B4424085FC3'))
    lines = []
    cases = 0
    hits = 0
    for mesh_id in range(60):
        kind = ['terrain', 'terrain', 'steps', 'soup'][mesh_id % 4]
        pts, elements = make_mesh(kind)
        lo, hi = mesh_box(pts)
        center = [(lo[k] + hi[k]) / 2 for k in range(3)]
        half = [(hi[k] - lo[k]) / 2 for k in range(3)]
        vkind = 0 if mesh_id % 5 else 1
        pad = rng.choice([0.0, 0.0, 0.1, 1.0])
        if vkind == 0:
            vol = center + [h + pad for h in half]
        else:
            radius = math.sqrt(sum(h * h for h in half)) + pad
            vol = center + [radius]
        if mesh_id % 11 == 7:  # a volume that is smaller than the mesh: the box test itself refuses
            vol = center + [h * 0.4 for h in half] if vkind == 0 else center + [min(half) * 0.5]
        use_octree = mesh_id % 3 != 0
        nodes = []
        oct_box = None
        if use_octree:
            oct_box = ([v - 0.01 for v in lo], [v + 0.01 for v in hi])
            nodes = build_octree(pts, elements, oct_box[0], oct_box[1])
        placed = Placed(e, pts, elements, vkind, vol, nodes, oct_box)
        base_top = e.heap_top
        lines.append(f"M {mesh_id} {len(pts)} {len(elements)} {vkind} {hx(vol + [0.0] * (6 - len(vol)))} {len(nodes)}")
        lines.append('P ' + hx([v for p in pts for v in p]))
        for el in elements:
            lines.append(f"E {len(el)} " + ' '.join(str(i) for t in el for i in t))
        if nodes:
            lines.append('O ' + hx(oct_box[0] + oct_box[1]))
            for node in nodes:
                if node[0] == 'leaf':
                    keys = sorted(node[2])
                    lines.append('N ' + ' '.join(str(q) for q in node[1]) + f" {len(keys) << 2} {len(keys)} " +
                                 ' '.join(f"{el} {len(node[2][el])} " + ' '.join(str(t) for t in node[2][el]) for el in keys))
                else:
                    lines.append('N ' + ' '.join(str(q) for q in node[1]) + f" {(node[2] << 2) | node[3]} 0")
        tri_list = [(ei, ti, [pts[i] for i in t]) for ei, el in enumerate(elements) for ti, t in enumerate(el)]
        span = max(h for h in half) + 2.0
        for case in range(60):
            # the transform
            mode = case % 6
            if mode == 0:
                R, scale, scaled, t = np.eye(3, dtype=np.float32), [1, 1, 1], False, [0.0, 0.0, 0.0]
            elif mode == 1:
                R, scale, scaled = yaw(rng.uniform(-3, 3)), [1, 1, 1], False
                t = [rng.uniform(-20, 20) for _ in range(3)]
            elif mode == 2:
                R, scale, scaled = rand_rot(), [1, 1, 1], False
                t = [rng.uniform(-20, 20) for _ in range(3)]
            elif mode == 3:
                R, scaled = rand_rot(), True
                s = rng.uniform(0.3, 3.0)
                scale = [s, s, s]
                t = [rng.uniform(-20, 20) for _ in range(3)]
            elif mode == 4:
                R, scaled = yaw(rng.uniform(-3, 3)), True
                scale = [rng.uniform(0.3, 3.0) for _ in range(3)]
                t = [rng.uniform(-20, 20) for _ in range(3)]
            else:
                R, scale, scaled = np.eye(3, dtype=np.float32), [1, 1, 1], False
                t = [float(f32(rng.choice([0.0, -3.5, 7.25, 100.125]))) for _ in range(3)]
            matrix = tr_matrix(R, scale, t, scaled)
            # the ray, built in the mesh's own space and carried to the world, so most rays meet the mesh
            Rm = np.array([[matrix[0][4 * i + c] for c in range(3)] for i in range(3)], dtype=np.float32)

            def to_world(p):
                v = np.array(p, dtype=np.float32) @ Rm
                return [float(v[k] + matrix[2][k]) for k in range(3)]

            def dir_world(d):
                v = np.array(d, dtype=np.float32) @ Rm
                return [float(v[k]) for k in range(3)]

            pick = rng.random()
            if pick < 0.4 and tri_list:
                # straight down onto a random triangle's interior or a vertex or an edge
                ei, ti, vs = rng.choice(tri_list)
                what = rng.random()
                if what < 0.25:
                    p = list(rng.choice(vs))
                elif what < 0.5:
                    a, b = rng.sample(vs, 2)
                    tt = rng.choice([0.5, 0.25, rng.random()])
                    p = [a[k] + (b[k] - a[k]) * tt for k in range(3)]
                else:
                    w = [rng.random() for _ in range(3)]
                    s = sum(w)
                    p = [sum(vs[i][k] * w[i] for i in range(3)) / s for k in range(3)]
                height = rng.choice([0.5, 1.0, 3.0, 20.0])
                o_local = [p[0], p[1], p[2] + height]
                d_local = [0.0, 0.0, -1.0]
            elif pick < 0.7:
                o_local = [rng.uniform(lo[0] - 2, hi[0] + 2), rng.uniform(lo[1] - 2, hi[1] + 2), hi[2] + rng.uniform(0.1, 5)]
                d_local = [0.0, 0.0, -1.0]
            else:
                o_local = [rng.uniform(lo[0] - span, hi[0] + span), rng.uniform(lo[1] - span, hi[1] + span),
                           rng.uniform(lo[2] - span, hi[2] + span)]
                v = np.array([rng.gauss(0, 1) for _ in range(3)])
                v /= np.linalg.norm(v)
                d_local = list(v)
            length = rng.choice([500.0, 6.0, 25.0, 1.0, 100.0])
            origin = to_world(o_local)
            dw = dir_world(d_local)
            # the direction argument is world, not nec. unit; the ray vector carries the length
            if mode == 5 and rng.random() < 0.5:
                dw = [0.0, 0.0, -1.0]
                origin = [float(f32(v)) for v in o_local]
            vec = [dw[k] * length / max(1e-9, math.sqrt(sum(x * x for x in dw))) for k in range(3)]
            flags = rng.choice([0, 0, 0, 1, 2, 3])
            if rng.random() < 0.4 and tri_list:
                ei, ti, _ = rng.choice(tri_list)
                cached = (ei, ti)
            else:
                cached = (0xFFFFFFFF, 0xFFFFFFFF)
            origin = [float(f32(v)) for v in origin]
            dw = [float(f32(v)) for v in dw]
            vec = [float(f32(v)) for v in vec]
            e.heap_top = base_top
            ret, pos, nor, dist, other, cache = run_case(e, placed, flags, cached, vec, origin, dw, matrix)
            hit = ret & 0xFF
            cases += 1
            hits += 1 if hit else 0
            lines.append(f"R {mesh_id} {flags} {cached[0]} {cached[1]} | {hx(vec)} | {hx(origin)} | {hx(dw)} | "
                         f"{hx(matrix[0])} {hx(matrix[1])} {hx(matrix[2])} {matrix[3]} | "
                         f"{hit} {hx(pos)} {hx(nor)} {hx([dist])} {other[0]} {other[1]} {cache[0]} {cache[1]}")
    open(out, 'w').write('\n'.join(lines) + '\n')
    print(cases, 'casts,', hits, 'hits')


if __name__ == '__main__':
    main()
