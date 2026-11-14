"""Golden vectors for MOTION's triangle-mesh routines, made by running ZOMBI.exe's own code.

    python3 tools/motion_mesh_golden.py <ZOMBI.exe> tools/motion_mesh_golden.txt [overlap] [tree]
(no kind: both)

The meshes are invented (heightfields with jitter, random soups with degenerate triangles, closed
solids, planar quads on a 1/8 grid, coplanar slopes, scaled and with per-triangle materials), built
by the exe's own mesh loader under Unicorn (an x86 emulator; pip install unicorn pefile numpy;
tools/motion_mesh_emu.py). The file is the input of `zd_physics --motion-mesh-check` (tools/regress.sh,
motion_mesh), which builds the same meshes with the engine's code and compares every answer to the
bit. Lines (floats as hex bits):

    M <id> <points> <triangles> <kept> <scale x y z> <materials> | <materials: 5 words each> | <point words> | <indices> | <picks>
      a mesh: its points (3 words each), the triangles as given (3 point indices each), how many
      the exe kept (the degenerate ones are dropped), the scale, the material table (each: the
      queries' flags, the group and the rules as two words each) and each kept triangle's pick
      (both empty, as "-", for a mesh without per-triangle materials)
    S <id> <frame A: 16 words> | <frame B: 16 words> | <radius> <any> <all> <its material: 4 words> | <q8> <q4>
      a sphere (frame B) against the mesh (frame A): q8 the pair's vt+8 (0x91CF20, the query's
      overlap: the triangles are filtered by the query's two material masks) and q4 its vt+4
      (0x91C940, the zones': by the shapes' groups and rules)
    B <id> <frame A: 16 words> | <frame B: 16 words> | <half x y z> <any> <all> <its material: 4 words> | <q8> <q4>
      the same for a box (0x91EE90 and 0x91E730)
    R <id> <size: 3 words> <minimum: 3 words> <nodes> | <the nodes' bytes 0..6 and 8..11, 22 hex digits each>
      the mesh's AABB tree as the build 0x889880 made it (the bounds' size and minimum, +0x44 and +0x50, and
      the 12-byte nodes; byte 7 isn't written by the build)
    Q <id> <box: 6 words> <limit> | <count> <triangle indices in the order the tree gives them>
      0x886F40, the tree's box query, in the mesh's own (unscaled) frame, with room for `limit` triangles
    W <id> <origin: 3 words> <direction: 3> <length> <extents: 3> <scale: 3> <limit> | <count> <triangle indices>
      0x886F60, the tree's segment query (a cast's candidates), in the mesh shape's scaled frame

Nothing of the game's data is in the file: only numbers the exe's code makes of invented meshes.
"""
import math
import random
import struct
import sys

from unicorn import UcError
from motion_pairs_golden import Emu
from motion_mesh_emu import MeshBuilder, LIMIT

rng = random.Random(0x91CF20)


def bits(x):
    return struct.unpack('<I', struct.pack('<f', x))[0]


def f32(x):
    return struct.unpack('<f', struct.pack('<f', x))[0]


def hexw(vals):
    return ' '.join('%08X' % bits(v) for v in vals)


def rand_rot():
    # a random rotation as rows (the frame's X, Y, Z axes), from a random unit quaternion
    while True:
        q = [rng.gauss(0, 1) for _ in range(4)]
        n = math.sqrt(sum(c * c for c in q))
        if n > 1e-3:
            break
    w, x, y, z = [c / n for c in q]
    rows = [[1 - 2 * (y * y + z * z), 2 * (x * y + z * w), 2 * (x * z - y * w)],
            [2 * (x * y - z * w), 1 - 2 * (x * x + z * z), 2 * (y * z + x * w)],
            [2 * (x * z + y * w), 2 * (y * z - x * w), 1 - 2 * (x * x + y * y)]]
    return [[f32(c) for c in r] for r in rows]


def frame(rows, t, noise=True):
    # the engine's frames carry numbers in the w lanes, which the exe's routines mask off
    w = [rng.uniform(-3, 3) if noise else 0.0 for _ in range(4)]
    return [f32(v) for v in (rows[0] + [w[0]] + rows[1] + [w[1]] + rows[2] + [w[2]] + list(t) + [w[3]])]


def apply(fr, p):
    return [fr[0] * p[0] + fr[4] * p[1] + fr[8] * p[2] + fr[12],
            fr[1] * p[0] + fr[5] * p[1] + fr[9] * p[2] + fr[13],
            fr[2] * p[0] + fr[6] * p[1] + fr[10] * p[2] + fr[14]]


def grid_pt(lo, hi):
    return rng.randint(int(lo * 8), int(hi * 8)) / 8.0


# --- the meshes ---------------------------------------------------------------------------------

def mesh_terrain():
    nx, ny = rng.randint(2, 12), rng.randint(2, 12)
    step = rng.uniform(0.3, 2.0)
    jitter = rng.choice([0.0, 0.05, 0.4, 1.0])
    pts = [[(i - nx / 2) * step, (j - ny / 2) * step, rng.uniform(-jitter, jitter)] for j in range(ny + 1) for i in range(nx + 1)]
    tris = []
    for j in range(ny):
        for i in range(nx):
            a = j * (nx + 1) + i
            b, c, d = a + 1, a + nx + 2, a + nx + 1
            if rng.random() < 0.5:
                tris += [(a, b, c), (a, c, d)]
            else:
                tris += [(a, b, d), (b, c, d)]
    if rng.random() < 0.3:
        rng.shuffle(tris)
    return pts, tris


def mesh_soup():
    n = rng.randint(3, 40)
    span = rng.choice([1.0, 4.0, 30.0])
    pts = [[rng.uniform(-span, span) for _ in range(3)] for _ in range(n)]
    m = rng.randint(1, 60)
    tris = [tuple(rng.randrange(n) for _ in range(3)) for _ in range(m)]
    return pts, tris


def mesh_solid():
    kind = rng.randint(0, 2)
    h = [rng.uniform(0.3, 3.0) for _ in range(3)]
    if kind == 0:  # a box
        pts = [[sx * h[0], sy * h[1], sz * h[2]] for sz in (-1, 1) for sy in (-1, 1) for sx in (-1, 1)]
        quads = [(0, 1, 3, 2), (4, 6, 7, 5), (0, 4, 5, 1), (2, 3, 7, 6), (0, 2, 6, 4), (1, 5, 7, 3)]
        tris = []
        for q in quads:
            tris += [(q[0], q[1], q[2]), (q[0], q[2], q[3])]
    elif kind == 1:  # an octahedron
        pts = [[h[0], 0, 0], [-h[0], 0, 0], [0, h[1], 0], [0, -h[1], 0], [0, 0, h[2]], [0, 0, -h[2]]]
        tris = [(0, 2, 4), (2, 1, 4), (1, 3, 4), (3, 0, 4), (2, 0, 5), (1, 2, 5), (3, 1, 5), (0, 3, 5)]
    else:  # a fan: a cone's side
        n = rng.randint(3, 16)
        pts = [[h[0] * math.cos(2 * math.pi * i / n), h[1] * math.sin(2 * math.pi * i / n), 0] for i in range(n)] + [[0, 0, h[2]]]
        tris = [(i, (i + 1) % n, n) for i in range(n)]
    return pts, tris


def mesh_quad_grid():
    # planar triangles on the 1/8 grid: touching comparisons tie
    n = rng.randint(1, 6)
    pts = [[grid_pt(-3, 3), grid_pt(-3, 3), 0.0] for _ in range(n * 3)]
    tris = [(3 * i, 3 * i + 1, 3 * i + 2) for i in range(n)]
    return pts, tris


def mesh_slope():
    # coplanar triangles on a slanted plane
    nx, ny = rng.randint(1, 6), rng.randint(1, 6)
    ax, ay = rng.uniform(-0.8, 0.8), rng.uniform(-0.8, 0.8)
    pts = [[i * 0.5, j * 0.5, ax * i * 0.5 + ay * j * 0.5] for j in range(ny + 1) for i in range(nx + 1)]
    tris = []
    for j in range(ny):
        for i in range(nx):
            a = j * (nx + 1) + i
            tris += [(a, a + 1, a + nx + 2), (a, a + nx + 2, a + nx + 1)]
    return pts, tris


def mesh_big():
    # a heightfield of thousands of triangles: the build's queue and the walk's stack outgrow their first
    # sizes (0x200 and 0x100 entries)
    nx, ny = rng.randint(18, 36), rng.randint(18, 36)
    step = rng.uniform(0.3, 1.5)
    pts = [[(i - nx / 2) * step, (j - ny / 2) * step, rng.uniform(-0.5, 0.5)] for j in range(ny + 1) for i in range(nx + 1)]
    tris = []
    for j in range(ny):
        for i in range(nx):
            a = j * (nx + 1) + i
            tris += [(a, a + 1, a + nx + 2), (a, a + nx + 2, a + nx + 1)]
    return pts, tris


MESHES = [mesh_terrain, mesh_terrain, mesh_soup, mesh_solid, mesh_quad_grid, mesh_slope]


MASKS = [0, 0x1, 0x2, 0x4, 0x6, 0x80000000, 0xFFFFFFFF, 0xFFFFFFFF, 0x1 << 17, 0x5, 0x300000000 >> 4]
BITS = [0x0, 0x1, 0x2, 0x4, 0x8, 0x10, 0x20, 0x40, 0x80, 0x100, 0x8000, 0x80000000, 0xFFFFFFFF, 0xFFFFFFFF]


def rand_material():
    # flags (the queries'), group (low, high words), rules (low, high words)
    return [rng.choice(BITS) for _ in range(5)]


def make_mesh(mb, e, mid, gen):
    while True:
        pts, tris = gen()
        pts = [[f32(c) for c in p] for p in pts]
        mb.reset()
        try:
            data = mb.build(pts, tris)
        except UcError:  # the builder reads out of its arrays for a mesh of fewer than two triangles
            continue
        kept = mb.kept(data)
        if kept >= 2:
            break
    scale = [1.0, 1.0, 1.0]
    r = rng.random()
    if r < 0.3:
        scale = [f32(rng.uniform(0.3, 3.0)) for _ in range(3)]
    elif r < 0.45:
        s = f32(rng.uniform(0.3, 3.0))
        scale = [s, s, s]
    table = []
    picks = []
    if rng.random() < 0.6:
        table = [rand_material() for _ in range(rng.randint(1, 4))]
        picks = [rng.randrange(len(table)) for _ in range(kept)]
    shape = mb.shape(data, scale, table, picks)
    return pts, tris, kept, scale, table, picks, data, shape


def tree_lines(mb, e, mid, pts, tris, data, scale):
    size, mn, nodes = mb.tree(data)
    kept = mb.kept(data)
    lines = ['R %d %s %s %d | %s' % (mid, ' '.join('%08X' % w for w in size), ' '.join('%08X' % w for w in mn),
                                     len(nodes) // 12, ' '.join((nodes[i:i + 7] + nodes[i + 8:i + 12]).hex().upper() for i in range(0, len(nodes), 12)))]
    lo = [min(p[k] for p in pts) for k in range(3)]
    hi = [max(p[k] for p in pts) for k in range(3)]
    span = [max(hi[k] - lo[k], 1e-3) for k in range(3)]
    for _ in range(QUERIES):
        mode = rng.randrange(6)
        if mode == 0:  # a small box inside the mesh's
            c = [rng.uniform(lo[k], hi[k]) for k in range(3)]
            h = [span[k] * rng.uniform(0.0, 0.1) for k in range(3)]
        elif mode == 1:  # a big one
            c = [rng.uniform(lo[k], hi[k]) for k in range(3)]
            h = [span[k] * rng.uniform(0.2, 0.8) for k in range(3)]
        elif mode == 2:  # all of it and more
            c = [(lo[k] + hi[k]) / 2 for k in range(3)]
            h = [span[k] * rng.uniform(0.5, 2.0) for k in range(3)]
        elif mode == 3:  # a point (a segment's box in one axis)
            c = [rng.uniform(lo[k], hi[k]) for k in range(3)]
            h = [0.0, 0.0, 0.0]
        elif mode == 4:  # a thin slab through the mesh
            c = [rng.uniform(lo[k], hi[k]) for k in range(3)]
            h = [span[k] * rng.choice([0.0, 0.5, 1.0]) for k in range(3)]
        else:  # on the 1/8 grid, or on a vertex
            if rng.random() < 0.5:
                c = [grid_pt(-3, 3) for _ in range(3)]
                h = [grid_pt(0, 1) for _ in range(3)]
            else:
                p = pts[rng.randrange(len(pts))]
                c = list(p)
                h = [rng.choice([0.0, 0.01, 0.1]) for _ in range(3)]
        box = [f32(c[k] - h[k]) for k in range(3)] + [f32(c[k] + h[k]) for k in range(3)]
        limit = rng.choice([kept, kept, min(kept, 0x80), min(kept, 0x80), rng.randint(1, 6), rng.randint(1, kept)])
        res = mb.box_query(data, box[:3], box[3:], limit)
        lines.append('Q %d %s %d | %d %s' % (mid, hexw(box), limit, len(res), ' '.join(str(i) for i in res)))
    # the segment queries: in the shape's scaled frame
    slo = [lo[k] * scale[k] for k in range(3)]
    shi = [hi[k] * scale[k] for k in range(3)]
    sspan = [max(shi[k] - slo[k], 1e-3) for k in range(3)]
    for _ in range(SEGMENTS):
        mode = rng.randrange(7)
        if mode == 0:  # a random direction
            d = [rng.gauss(0, 1) for _ in range(3)]
        elif mode == 1:  # along an axis, exactly
            d = [0.0, 0.0, 0.0]
            d[rng.randrange(3)] = rng.choice([-1.0, 1.0])
        elif mode == 2:  # along an axis, nearly (below the 1e-4 that counts as flat)
            d = [rng.uniform(-5e-5, 5e-5) for _ in range(3)]
            d[rng.randrange(3)] = rng.choice([-1.0, 1.0])
        elif mode == 3:  # in a coordinate plane (one flat component)
            d = [rng.gauss(0, 1) for _ in range(3)]
            d[rng.randrange(3)] = 0.0
        elif mode == 4:  # two components just over the limit
            d = [rng.gauss(0, 1), rng.choice([1.5e-4, -1.5e-4]), rng.choice([1.5e-4, -1.5e-4])]
            rng.shuffle(d)
        elif mode == 5:  # a zero direction
            d = [0.0, 0.0, 0.0]
        else:  # a diagonal
            d = [rng.choice([-1.0, 1.0]) for _ in range(3)]
        n = math.sqrt(sum(c * c for c in d))
        d = [f32(c / n) if n > 0 else 0.0 for c in d]
        origin = [f32(rng.uniform(slo[k] - 0.3 * sspan[k], shi[k] + 0.3 * sspan[k])) for k in range(3)]
        if rng.random() < 0.2:  # a vertex of the mesh
            p = pts[rng.randrange(len(pts))]
            origin = [f32(p[k] * scale[k]) for k in range(3)]
        length = f32(rng.choice([0.0, 0.01, 0.5, 1.0, 3.0, 10.0, 50.0]) * rng.uniform(0.5, 1.5))
        ext = [f32(rng.choice([0.0, 0.0, 0.02, 0.1, 0.5]) * rng.uniform(0.5, 1.5)) for _ in range(3)]
        limit = rng.choice([kept, kept, min(kept, 0x80), rng.randint(1, 6), rng.randint(1, kept)])
        res = mb.segment_query(data, origin, d, length, ext, scale, limit)
        lines.append('W %d %s %s %s %s %s %d | %d %s' % (mid, hexw(origin), hexw(d), hexw([length]), hexw(ext), hexw(scale), limit,
                                                         len(res), ' '.join(str(i) for i in res)))
    return lines


def mesh_line(mid, pts, tris, kept, scale, table, picks):
    return ('M %d %d %d %d %s %d | %s | %s | %s | %s' % (
        mid, len(pts), len(tris), kept, hexw(scale), len(table),
        ' '.join('%08X' % w for m in table for w in m) or '-', hexw([c for p in pts for c in p]),
        ' '.join(str(i) for t in tris for i in t), ' '.join(str(p) for p in picks) or '-'))


# --- the cases ----------------------------------------------------------------------------------

def placement(pts, tris, scale):
    """the query shape's frame B and the mesh's frame A: near a point of a triangle, in the mesh's
    scaled frame; returns (A, B, radius-like reach, mode)"""
    A = frame(rand_rot(), [rng.uniform(-30, 30) for _ in range(3)])
    identity = rng.random() < 0.15  # the grid's ties survive exactly
    if identity:
        A = frame([[1, 0, 0], [0, 1, 0], [0, 0, 1]], [0, 0, 0])
    t = rng.choice(tris)
    p = [scale[k] * pts[t[rng.randrange(3)]][k] for k in range(3)]
    q = [scale[k] * pts[t[rng.randrange(3)]][k] for k in range(3)]
    w = rng.random()
    on = [p[k] * w + q[k] * (1 - w) for k in range(3)]
    return A, on, identity


def sphere_cases(mb, e, mid, pts, tris, scale, shape):
    out = []
    for _ in range(PER):
        A, on, identity = placement(pts, tris, scale)
        radius = f32(rng.choice([0.05, 0.25, 0.5, 1.0, 2.5]) * rng.uniform(0.5, 1.5))
        mode = rng.randrange(5)
        if mode == 0:
            off = [0, 0, 0]
        elif mode == 1:  # about tangent, along an axis
            axis = rng.randrange(3)
            off = [0, 0, 0]
            off[axis] = radius * rng.choice([-1, 1]) * rng.choice([1.0, 1.0001, 0.9999])
        else:
            v = [rng.gauss(0, 1) for _ in range(3)]
            n = math.sqrt(sum(c * c for c in v)) or 1.0
            off = [c / n * radius * rng.uniform(0, 2.2) for c in v]
        if rng.random() < 0.15 and mode:  # the 1/8 grid: ties
            on = [grid_pt(-3, 3) * scale[0], grid_pt(-3, 3) * scale[1], 0.0]
            off = [grid_pt(-1, 1) * 0.5, grid_pt(-1, 1) * 0.5, grid_pt(-1, 1) * 0.5]
            radius = f32(rng.choice([0.5, 1.0, 0.25]))
        local = [on[k] + off[k] for k in range(3)]
        B = frame(rand_rot(), local if identity else apply(A, local))
        any_, all_ = rng.choice(MASKS) & 0xFFFFFFFF, rng.choice([0, 0, 0, 0x1, 0x2, 0x3])
        mat = rand_material()
        pair = mb.pair(A, shape, B, mb.sphere(radius, mb.material(0, (mat[1], mat[2]), (mat[3], mat[4]))))
        q8 = e.call(0x91CF20, [pair, any_, all_], limit=LIMIT) & 0xFF
        q4 = e.call(0x91C940, [pair], limit=LIMIT) & 0xFF
        out.append('S %d %s | %s | %08X %08X %08X %s | %d %d' % (
            mid, hexw(A), hexw(B), bits(radius), any_, all_, ' '.join('%08X' % w for w in mat[1:]), q8, q4))
    return out


def box_cases(mb, e, mid, pts, tris, scale, shape):
    out = []
    for _ in range(PER):
        A, on, identity = placement(pts, tris, scale)
        half = [f32(rng.choice([0.05, 0.25, 0.5, 1.0, 2.0]) * rng.uniform(0.5, 1.5)) for _ in range(3)]
        mode = rng.randrange(5)
        R = rand_rot()
        if mode == 0:
            off = [0, 0, 0]
        elif mode == 1:  # a face touching, the box in the mesh's axes (the grid)
            axis = rng.randrange(3)
            off = [0, 0, 0]
            off[axis] = half[axis] * rng.choice([-1, 1]) * rng.choice([1.0, 1.0001, 0.9999])
            if rng.random() < 0.5:
                R = [[1.0, 0.0, 0.0], [0.0, 1.0, 0.0], [0.0, 0.0, 1.0]]
        else:
            v = [rng.gauss(0, 1) for _ in range(3)]
            n = math.sqrt(sum(c * c for c in v)) or 1.0
            reach = max(half)
            off = [c / n * reach * rng.uniform(0, 2.2) for c in v]
        if rng.random() < 0.15 and mode:  # the 1/8 grid: ties
            on = [grid_pt(-3, 3) * scale[0], grid_pt(-3, 3) * scale[1], 0.0]
            off = [grid_pt(-1, 1) * 0.5, grid_pt(-1, 1) * 0.5, grid_pt(-1, 1) * 0.5]
            half = [f32(rng.choice([0.5, 1.0, 0.25])) for _ in range(3)]
            R = [[1.0, 0.0, 0.0], [0.0, 1.0, 0.0], [0.0, 0.0, 1.0]]
        local = [on[k] + off[k] for k in range(3)]
        B = frame(R, local if identity else apply(A, local))
        any_, all_ = rng.choice(MASKS) & 0xFFFFFFFF, rng.choice([0, 0, 0, 0x1, 0x2, 0x3])
        mat = rand_material()
        pair = mb.pair(A, shape, B, mb.box(half, mb.material(0, (mat[1], mat[2]), (mat[3], mat[4]))))
        q8 = e.call(0x91EE90, [pair, any_, all_], limit=LIMIT) & 0xFF
        q4 = e.call(0x91E730, [pair], limit=LIMIT) & 0xFF
        out.append('B %d %s | %s | %s %08X %08X %s | %d %d' % (
            mid, hexw(A), hexw(B), hexw(half), any_, all_, ' '.join('%08X' % w for w in mat[1:]), q8, q4))
    return out


PER = 12
QUERIES = 24
SEGMENTS = 36


def main():
    exe = sys.argv[1]
    out = sys.argv[2]
    kinds = sys.argv[3:] or ['overlap', 'tree']
    e = Emu(exe)
    mb = MeshBuilder(e, exe)
    lines = []
    for mid in range(160):
        gen = MESHES[mid % len(MESHES)] if mid % 40 != 39 else mesh_big
        pts, tris, kept, scale, table, picks, data, shape = make_mesh(mb, e, mid, gen)
        lines.append(mesh_line(mid, pts, tris, kept, scale, table, picks))
        if 'tree' in kinds:
            lines += tree_lines(mb, e, mid, pts, tris, data, scale)
        if 'overlap' in kinds:
            lines += sphere_cases(mb, e, mid, pts, tris, scale, shape)
            lines += box_cases(mb, e, mid, pts, tris, scale, shape)
    open(out, 'w').write('\n'.join(lines) + '\n')
    print(len(lines), 'lines')


if __name__ == '__main__':
    main()
