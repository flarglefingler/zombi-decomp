"""Golden vectors for the mesh reaper (COB_b_LaFaucheuse_StartOnDynCol, 0x6B87A0), made by running ZOMBI.exe's own code.

    python3 tools/reaper_golden.py <ZOMBI.exe> tools/reaper_golden.txt

The DYN's max-step test walks a collision mesh's surface from a contact (docs/formats/physics.md 2.4, Max step).
This runs the exe's walk (0x6B87A0 with 0x6B57E0, 0x6B4E90, 0x6B7530, the matrix and vector helpers) under Unicorn
(an x86 emulator; pip install unicorn pefile numpy) on invented collision meshes, together with the exe's edge
adjacency (0x52A5D0, built under the same emulator with a bump allocator in place of the engine's), from many start
points, directions, object transforms and stop-rule settings (the DYN's: the floor rule and the height rule, with the
floor cosine sqrt(1 - MaxStep^2); and random mixes of every rule). The file is the input of
`zd_physics --reaper-check` (tools/regress.sh, reaper_golden): the engine builds the same meshes, compares its
adjacency to the exe's and runs its walk on each case, comparing every output to the bit. Line format:

    mesh <id> <points> <elements> <triangles>
    p <x> <y> <z>                          one per point (hex float bits)
    e <triangles in this element>          one per element, then per triangle:
    t <i> <j> <k> <nx> <ny> <nz> <adj: three {triangle element}>
    m <12 rotation floats (rows of four lanes)> <tx> <ty> <tz>
    c <element> <triangle> <start> <dirA> <dirB> <params, in ReaperParams order> | <ret> <point> <normal> <next> <element> <triangle>

The same file carries golden vectors for the DYN's sphere-against-triangle sweep (Wml::FindIntersection, 0xBBA750, as
0x7BD850 calls it, which finds every contact the max-step test then measures), on invented triangles, spheres and moves
(faces, edges, vertices, starts embedded in the face or an edge, parallel moves, a floor's edge, a low wall at a slope):

    w <a> <b> <c> <centre> <radius> <velocity> | <hit 0/1> [<time> <quantity> <points: 1 for 666/667, else the quantity>]

Nothing of the game's data is in the file: only meshes invented here and what the exe's code makes of them.
"""
import math
import random
import struct
import sys

import numpy as np
from unicorn import UC_PROT_ALL
from unicorn.x86_const import *

from motion_pairs_golden import Emu, u32

f32 = np.float32
rng = random.Random(4321)

ALLOC_OBJ = 0x40000000  # the allocator object: [+0] vtable
ALLOC_VT = 0x40000100
ALLOC_CODE = 0x40000200
ALLOC_BUMP = 0x40000300
ARENA = 0x41000000
PARAMS = 0xDAC4A8
RESULT = 0xDAC560


def setup_allocator(e):
    uc = e.uc
    uc.mem_map(ALLOC_OBJ, 0x1000, UC_PROT_ALL)
    uc.mem_map(ARENA, 0x1000000, UC_PROT_ALL)
    alloc = (b'\xA1' + struct.pack('<I', ALLOC_BUMP) + b'\x8B\x54\x24\x04\x83\xC2\x0F\x83\xE2\xF0\x8D\x14\x10' +
             b'\x89\x15' + struct.pack('<I', ALLOC_BUMP) + b'\xC2\x04\x00')
    free = b'\xC2\x04\x00'
    uc.mem_write(ALLOC_CODE, alloc)
    uc.mem_write(ALLOC_CODE + 0x80, free)
    uc.mem_write(ALLOC_OBJ, struct.pack('<I', ALLOC_VT))
    for off, code in ((0x14, ALLOC_CODE), (0x20, ALLOC_CODE + 0x80), (0x40, ALLOC_CODE), (0x44, ALLOC_CODE + 0x80)):
        uc.mem_write(ALLOC_VT + off, struct.pack('<I', code))
    uc.mem_write(ALLOC_BUMP, struct.pack('<I', ARENA))
    # 0xAA1F98 is an import thunk (the CRT's memset, unresolved in the image): jump to a memset of our own
    memset = (b'\x57\x8B\x7C\x24\x08\x0F\xB6\x44\x24\x0C\x8B\x4C\x24\x10\xF3\xAA\x8B\x44\x24\x08\x5F\xC3')
    uc.mem_write(ALLOC_CODE + 0x40, memset)
    uc.mem_write(0xAA1F98, b'\xE9' + struct.pack('<i', (ALLOC_CODE + 0x40) - (0xAA1F98 + 5)))
    e.write_u32(0xD93A48, [ALLOC_OBJ])  # DAT_00d93a48: the memory manager


def vsub(a, b):
    return (f32(a[0] - b[0]), f32(a[1] - b[1]), f32(a[2] - b[2]))


def face_normal(p, t):
    """The engine's snapped face normal: (b - a) x (c - a) normalised, components under 1e-5 zeroed."""
    a, b, c = (np.array(p[i], dtype=np.float32) for i in t)
    n = np.cross(b - a, c - a).astype(np.float32)
    length = f32(math.sqrt(float(n[0] * n[0] + n[1] * n[1] + n[2] * n[2])))
    if length != 0:
        n = (n * f32(1.0 / length)).astype(np.float32)
    return tuple(f32(0.0) if abs(float(x)) < 1e-5 else f32(x) for x in n)


class Mesh:
    """points: list of (x, y, z) float32 triples; elements: list of lists of (i, j, k)."""

    def __init__(self, points, elements):
        self.points = points
        self.elements = elements
        self.normals = [[face_normal(points, t) for t in el] for el in elements]
        self.adj = None


def build_in_emulator(e, mesh, matrix):
    """Lay the mesh out as the exe keeps it, run its adjacency, return (geometry, object)."""
    geo = e.alloc(0x100)
    e.write_u32(geo, [0] * 0x40)
    pts = e.alloc(12 * len(mesh.points))
    for i, p in enumerate(mesh.points):
        e.write_floats(pts + 12 * i, list(p))
    elems = e.alloc(0x1C * len(mesh.elements))
    for k, el in enumerate(mesh.elements):
        tris = e.alloc(0x1E * max(1, len(el)))
        norms = e.alloc(12 * max(1, len(el)))
        for j, t in enumerate(el):
            e.uc.mem_write(tris + 0x1E * j, struct.pack('<3H', *t) + b'\0' * 24)
            e.write_floats(norms + 12 * j, list(mesh.normals[k][j]))
        e.write_u32(elems + 0x1C * k, [len(el), 0, tris, norms, 0, 0, 0])
    e.write_u32(geo + 0x2C, [len(mesh.points), pts])
    e.write_u32(geo + 0x68, [len(mesh.elements), elems])
    e.write_u32(geo + 0x88, [0])
    # the object: flags +0x18 (bit 0x8000000 clear), +0x74 the matrix block, whose translation is at +0x80
    obj = e.alloc(0x100)
    e.write_u32(obj, [0] * 0x40)
    mat = e.alloc(0x100)
    e.write_u32(mat, [0] * 0x40)
    e.write_floats(mat, matrix[:12])
    e.write_floats(mat + 0x80, matrix[12:15])
    e.write_u32(obj + 0x74, [mat])
    # the adjacency, built by the exe (thiscall, ecx = the geometry)
    e.call(0x52A5D0, [], ecx=geo)
    adj_ptr = e.read_u32(geo + 0x88, 1)[0]
    adj = []
    for k, el in enumerate(mesh.elements):
        count, recs = e.read_u32(adj_ptr + 8 * k, 2)
        rows = []
        for j in range(len(el)):
            r = e.read_u32(recs + 0x1C * j, 7)
            tri = r[0:3]
            elem = list(struct.unpack('<3H', bytes(e.uc.mem_read(recs + 0x1C * j + 0xC, 6))))
            rows.append((tri, elem))
        adj.append(rows)
    mesh.adj = adj
    return geo, obj


def hexs(vals):
    return ' '.join(f"{u32(x):08X}" for x in vals)


def run_case(e, geo, obj, element, triangle, start, dir_a, dir_b, params):
    """params: dict of the ReaperParams fields. Returns the exe's outputs."""
    # DAT_00dac4a8..: flag/value pairs and the floats (docs/formats/physics.md; reset 0x63D1E0)
    g = [0] * 0x16
    g[0] = params['elementFlag']; g[1] = params['elementValue']
    g[2] = params['wallFlag']; g[3] = params['wallValue']
    g[4] = params['floorFlag']; g[5] = params['floorValue']
    g[0x0A] = 0
    g[0x0B] = u32(params['floorCos'])
    g[0x0C] = params['creaseFlag']; g[0x0D] = u32(params['creaseCos'])
    g[0x0E] = params['maxDistanceFlag']; g[0x0F] = u32(params['maxDistance'])
    g[0x10] = params['maxHeightFlag']; g[0x11] = u32(params['maxHeight'])
    g[0x12] = 0; g[0x13] = u32(params['ceilingCos'])
    g[0x14] = 0xFFFFFFFF; g[0x15] = params['maxIterations']
    e.write_u32(PARAMS, g)
    e.write_u32(RESULT, [0xDEADBEEF] * 14)
    sp = e.alloc(16 * 3)
    e.write_floats(sp, list(start) + [0.0])
    e.write_floats(sp + 16, list(dir_a) + [0.0])
    e.write_floats(sp + 32, list(dir_b) + [0.0])
    # int FUN_006b87a0(obj, float* point, dirA, dirB, geometry, element, triangle): the directions are passed
    # by value as pointers to vectors (the decompile's undefined4s), stdcall-style; see below.
    ret = e.call(0x6B87A0, [obj, sp, sp + 16, sp + 32, geo, element, triangle])
    out = e.read_u32(RESULT, 14)
    return ret, out


def mesh_height_field(seed_cells, size, flip_some=False):
    """A grid of cells with per-corner heights, vertical faces where neighbours' heights differ, and the
    cells split into elements by block."""
    nx, ny = seed_cells
    pos = {}
    points = []

    def vid(x, y, z):
        key = (x, y, z)
        if key not in pos:
            pos[key] = len(points)
            points.append(key)
        return pos[key]

    def corner_height(i, j):
        return None

    tris = []  # (element, (a, b, c))
    heights = {}
    base = rng.choice([0.0, 0.0, -2.5, 20.0])
    slope = rng.choice([0.0, 0.0, 0.1, 0.25, 0.5])
    kind = rng.choice(['steps', 'ramps', 'mixed'])
    for i in range(nx):
        for j in range(ny):
            cell = []
            level = f32(base + rng.choice([0.0, 0.0, 0.08, 0.13, 0.19, 0.3, 0.37, 0.5, 0.735, 1.2]))
            for (di, dj) in ((0, 0), (1, 0), (1, 1), (0, 1)):
                z = level
                if kind != 'steps':
                    z = f32(level + slope * (i + di) * size * rng.choice([1.0, 1.0, 0.6]))
                if kind == 'mixed' and rng.random() < 0.3:
                    z = f32(z + rng.uniform(-0.2, 0.2))
                cell.append(f32(z))
            heights[(i, j)] = cell
    def cell_vertices(i, j):
        h = heights[(i, j)]
        return [vid(f32((i + di) * size), f32((j + dj) * size), h[k]) for k, (di, dj) in enumerate(((0, 0), (1, 0), (1, 1), (0, 1)))]

    for i in range(nx):
        for j in range(ny):
            v = cell_vertices(i, j)
            element = ((i // 2) + (j // 2)) % 2
            if rng.random() < 0.5:
                parts = [(v[0], v[1], v[2]), (v[0], v[2], v[3])]
            else:
                parts = [(v[0], v[1], v[3]), (v[1], v[2], v[3])]
            for t in parts:
                if len({t[0], t[1], t[2]}) == 3:
                    tris.append((element, t if rng.random() > (0.04 if flip_some else 0) else (t[0], t[2], t[1])))
            # the vertical faces to the +x and +y neighbours
            for (ni, nj, ea, eb, na, nb) in ((i + 1, j, 1, 2, 0, 3), (i, j + 1, 3, 2, 0, 1)):
                if (ni, nj) not in heights:
                    continue
                w = cell_vertices(ni, nj)
                a0, a1 = v[ea], v[eb]
                b0, b1 = w[na], w[nb]
                wall_el = (element + rng.randrange(2)) % 2
                if len({a0, a1, b0, b1}) < 3:
                    continue
                # orient so the face looks from the higher side to the lower one (outward from the higher cell)
                quad = [(a0, a1, b1), (a0, b1, b0)]
                for t in quad:
                    if len({t[0], t[1], t[2]}) == 3:
                        pa, pb, pc = (points[x] for x in t)
                        n = face_normal(points, t)
                        # want horizontal normal pointing toward the lower cell: from the lower to the higher means
                        # the normal faces the lower; flip randomly half of them to exercise both facings
                        tris.append((wall_el, t if rng.random() < 0.5 else (t[0], t[2], t[1])))
    elements = [[], []]
    for el, t in tris:
        elements[el].append(t)
    elements = [el for el in elements if el]
    return Mesh(points, elements)


def lip_mesh():
    """Invented: a ramp beside a low vertical wall that tapers to nothing, the topology of a kerb at a slope's side."""
    points = [(f32(0), f32(-4), f32(0)), (f32(0), f32(0), f32(0)), (f32(0), f32(-1), f32(0.7)),
              (f32(0), f32(-3.2), f32(0.0)), (f32(-0.6), f32(-1), f32(0.7)), (f32(-3), f32(-3.2), f32(0.0)),
              (f32(-3), f32(0), f32(0.0)), (f32(5), f32(-4), f32(0)), (f32(5), f32(0), f32(0))]
    # wall triangle: base 0..-3.2 (idx 3, 1?) -- indices: 0 (0,-4,0), 1 (0,0,0), 2 apex (0,-1,0.7)
    tri = [(0, 2, 1),   # the wall (vertical, x = 0), tapering along the apex edge
           (3, 4, 2), (3, 2, 0),  # the ramp beyond the wall's top edge (rising from y -3.2 toward the apex)
           (0, 3, 5), (0, 5, 7), (7, 5, 6), (7, 6, 8), (1, 8, 6)]
    return Mesh(points, [tri[:5], tri[5:]])


def random_matrix():
    mode = rng.randrange(4)
    if mode == 0:
        r = np.eye(3, dtype=np.float32)
    elif mode in (1, 2):
        a = rng.uniform(0, 2 * math.pi)
        c, s = math.cos(a), math.sin(a)
        r = np.array([[c, s, 0], [-s, c, 0], [0, 0, 1]], dtype=np.float32)
    else:
        ax = np.array([rng.gauss(0, 1) for _ in range(3)])
        ax /= np.linalg.norm(ax)
        a = rng.uniform(0, 2 * math.pi)
        x, y, z = ax
        c, s = math.cos(a), math.sin(a)
        r = np.array([[c + x*x*(1-c), x*y*(1-c) - z*s, x*z*(1-c) + y*s],
                      [y*x*(1-c) + z*s, c + y*y*(1-c), y*z*(1-c) - x*s],
                      [z*x*(1-c) - y*s, z*y*(1-c) + x*s, c + z*z*(1-c)]], dtype=np.float32).T
    t = [rng.uniform(-100, 100) for _ in range(3)] if mode else [rng.choice([0.0, -17.0, 12.5]), 0.0, 0.0]
    m = []
    for row in r:
        m += [float(row[0]), float(row[1]), float(row[2]), 0.0]
    return m + [float(x) for x in t]


def xform_point(m, p):
    x, y, z = p
    return (f32(x * m[0] + y * m[4] + z * m[8] + m[12]), f32(x * m[1] + y * m[5] + z * m[9] + m[13]),
            f32(x * m[2] + y * m[6] + z * m[10] + m[14]))


def xform_vec(m, p):
    x, y, z = p
    return (f32(x * m[0] + y * m[4] + z * m[8]), f32(x * m[1] + y * m[5] + z * m[9]), f32(x * m[2] + y * m[6] + z * m[10]))


def dyn_params(max_step, radius):
    return dict(elementFlag=0, elementValue=0, wallFlag=0, wallValue=0, floorFlag=1, floorValue=1,
                floorCos=f32(math.sqrt(float(f32(1.0 - f32(max_step * max_step))))), ceilingCos=f32(-1.0), creaseFlag=0,
                creaseCos=f32(-1.0), maxDistanceFlag=0, maxDistance=f32(-1.0), maxHeightFlag=1, maxHeight=f32(radius),
                maxIterations=100)


def random_params():
    p = dict(elementFlag=rng.randrange(2), elementValue=rng.randrange(2), wallFlag=rng.randrange(2),
             wallValue=rng.randrange(2) if rng.random() < 0.3 else 0, floorFlag=rng.randrange(2),
             floorValue=rng.randrange(2) if rng.random() < 0.6 else 0, floorCos=f32(rng.choice([0.5, 0.9, 0.954, 0.2])),
             ceilingCos=f32(rng.choice([-1.0, -1.0, -0.9, -0.5])), creaseFlag=rng.randrange(2),
             creaseCos=f32(rng.choice([-1.0, -1.0, 0.0, 0.7, 0.95])), maxDistanceFlag=rng.randrange(2),
             maxDistance=f32(rng.choice([-1.0, -1.0, 0.3, 1.0, 3.0])), maxHeightFlag=rng.randrange(2),
             maxHeight=f32(rng.choice([-1.0, 0.2, 0.5, 1.0])), maxIterations=rng.choice([100, 100, 5, 20, 2]))
    if rng.random() < 0.5:
        p['elementValue'] = 0
    return p


def run_sweep(e, a, b, c, centre, radius, velocity):
    """0xBBA750 as 0x7BD850 calls it: the triangle built by 0xBBA5B0, a zero triangle velocity, the sphere, tMax FLT_MAX-ish."""
    mark = e.heap_top  # one sweep's scratch is reused by the next
    pa = e.alloc(16); pb = e.alloc(16); pc = e.alloc(16)
    for ptr, v in ((pa, a), (pb, b), (pc, c)):
        e.write_floats(ptr, list(v) + [0.0])
    tri = e.alloc(0x40)
    e.write_u32(tri, [0] * 16)
    e.call(0xBBA5B0, [pa, pb, pc], ecx=tri)
    tvel = e.alloc(16); e.write_floats(tvel, [0.0, 0.0, 0.0, 0.0])
    sph = e.alloc(16); e.write_floats(sph, list(centre) + [radius])
    svel = e.alloc(16); e.write_floats(svel, list(velocity) + [0.0])
    tfirst = e.alloc(16); e.write_u32(tfirst, [0xDEADBEEF])
    quantity = e.alloc(16); e.write_u32(quantity, [0xDEADBEEF])
    points = e.alloc(0x100); e.write_u32(points, [0xDEADBEEF] * 64)
    ret = e.call(0xBBA750, [tri, tvel, sph, svel, tfirst, 0x7F7FFFF8, quantity, points]) & 0xFF
    t = e.read_u32(tfirst, 1)[0]
    q = struct.unpack('<i', struct.pack('<I', e.read_u32(quantity, 1)[0]))[0]
    n = 1 if q in (666, 667) else max(0, min(q, 6))
    pts = e.read_u32(points, 3 * n)
    e.heap_top = mark
    return ret, t, q, pts


def sweep_cases():
    """Invented triangles, spheres and moves, in the families the DYN meets."""
    cases = []

    def vec(lo, hi):
        return tuple(f32(rng.uniform(lo, hi)) for _ in range(3))

    def unit():
        v = [rng.gauss(0, 1) for _ in range(3)]
        n = math.sqrt(sum(x * x for x in v)) or 1.0
        return tuple(f32(x / n) for x in v)

    def tri_random():
        return vec(-2, 2), vec(-2, 2), vec(-2, 2)

    def tri_floor():
        z = f32(rng.choice([0.0, -2.5, 20.0]))
        a, b, c = [(f32(rng.uniform(-2, 2)), f32(rng.uniform(-2, 2)), z) for _ in range(3)]
        return (a, b, c) if rng.random() < 0.5 else (a, c, b)

    def tri_wall():
        # a vertical face along y at x = x0, tapering: base on z0, apex height h (the low wall beside a slope)
        x0 = f32(rng.choice([0.0, -3.25]))
        z0 = f32(rng.choice([0.0, -2.5]))
        y0, y1 = f32(rng.uniform(-3, -1)), f32(rng.uniform(1, 3))
        h = f32(rng.choice([0.07, 0.13, 0.3, 0.735, 1.2]))
        ya = f32(rng.uniform(float(y0), float(y1)))
        t = ((x0, y0, z0), (x0, ya, f32(z0 + h)), (x0, y1, z0))
        return t if rng.random() < 0.5 else (t[0], t[2], t[1])

    def tri_slope():
        z0 = f32(rng.choice([0.0, -2.5]))
        rise = f32(rng.choice([0.2, 0.735, 1.5]))
        a = (f32(0), f32(-3), z0); b = (f32(0), f32(0), f32(z0 + rise)); c = (f32(-2), f32(0), f32(z0 + rise))
        return (a, b, c) if rng.random() < 0.5 else (a, c, b)

    makers = [tri_random, tri_floor, tri_wall, tri_slope]
    for i in range(5000):
        a, b, c = makers[i % 4]()
        r = f32(rng.choice([0.1, 0.35, 0.4, 0.5, rng.uniform(0.05, 0.8)]))
        ctr_tri = tuple(f32((a[q] + b[q] + c[q]) / 3) for q in range(3))
        mode = rng.randrange(6)
        if mode == 0:  # near the centroid, anywhere
            centre = tuple(f32(ctr_tri[q] + rng.uniform(-1, 1) * (r + 1.0)) for q in range(3))
        elif mode == 1:  # on a vertex's side
            v = rng.choice([a, b, c])
            d = unit()
            centre = tuple(f32(v[q] + d[q] * float(r) * rng.uniform(0.2, 1.6)) for q in range(3))
        elif mode == 2:  # on an edge's side
            p0, p1 = rng.choice([(a, b), (b, c), (c, a)])
            s = rng.uniform(0, 1)
            m = tuple(p0[q] + (p1[q] - p0[q]) * s for q in range(3))
            d = unit()
            centre = tuple(f32(m[q] + d[q] * float(r) * rng.uniform(0.2, 1.6)) for q in range(3))
        elif mode == 3:  # over the face
            u, w = rng.uniform(0.05, 0.9), rng.uniform(0.05, 0.9)
            if u + w > 0.95:
                u, w = 1 - u, 1 - w
            m = tuple(a[q] + (b[q] - a[q]) * u + (c[q] - a[q]) * w for q in range(3))
            n = np.cross(np.array(b, dtype=np.float64) - a, np.array(c, dtype=np.float64) - a)
            ln = np.linalg.norm(n)
            n = n / ln if ln > 0 else np.array([0, 0, 1.0])
            k = float(r) * rng.choice([0.5, 1.0, 1.0, 1.5, 2.5]) * rng.choice([1, -1])
            centre = tuple(f32(m[q] + n[q] * k) for q in range(3))
        elif mode == 4:  # a sphere standing on the ground beside a low wall (the DYN's case)
            centre = (f32(ctr_tri[0] + rng.choice([-1, 1]) * rng.uniform(0.2, 1.5)), f32(ctr_tri[1] + rng.uniform(-1, 1)),
                      f32(ctr_tri[2] + float(r) * rng.choice([0.6, 1.0, -0.2])))
        else:
            centre = vec(-2, 2)
        sp = rng.choice([0.0, 0.02, 0.05, 0.1, 0.4, 1.5])
        vm = rng.randrange(4)
        if vm == 0:
            vel = tuple(f32(x * sp) for x in unit())
        elif vm == 1:  # toward the centroid
            d = [ctr_tri[q] - centre[q] for q in range(3)]
            n = math.sqrt(sum(x * x for x in d)) or 1.0
            vel = tuple(f32(x / n * (sp if sp else 0.1) * rng.uniform(0.5, 4)) for x in d)
        elif vm == 2:  # horizontal
            vel = (f32(rng.uniform(-1, 1) * (sp or 0.1)), f32(rng.uniform(-1, 1) * (sp or 0.1)), f32(0))
        else:
            vel = (f32(rng.uniform(-3, 3) * 0.0166667), f32(rng.uniform(-3, 3) * 0.0166667), f32(rng.choice([0, 0, -0.0016])))
        cases.append((a, b, c, centre, r, vel))
    return cases


def main():
    exe, outp = sys.argv[1], sys.argv[2]
    e = Emu(exe)
    setup_allocator(e)
    lines = []
    meshes = [lip_mesh()] + [mesh_height_field((rng.randint(2, 6), rng.randint(2, 6)), rng.choice([0.5, 1.0, 1.75]),
                                               flip_some=bool(k % 2)) for k in range(9)]
    total = 0
    for mid, mesh in enumerate(meshes):
        mats = [random_matrix() for _ in range(3)]
        if mid == 0:
            mats = [[1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0], random_matrix()]
        # one matrix per block of cases; each block is its own geometry layout (the exe keeps one object per walk)
        for matrix in mats:
            geo, obj = build_in_emulator(e, mesh, matrix)
            block = []
            ntri = sum(len(el) for el in mesh.elements)
            for case in range(60 if mid else 80):
                k = rng.randrange(len(mesh.elements))
                el = mesh.elements[k]
                j = rng.randrange(len(el))
                t = el[j]
                a, b, c = (mesh.points[i] for i in t)
                u, v = rng.uniform(0.05, 0.9), rng.uniform(0.05, 0.9)
                if u + v > 0.95:
                    u, v = 1 - u, 1 - v
                local = tuple(f32(a[q] + (b[q] - a[q]) * u + (c[q] - a[q]) * v) for q in range(3))
                if rng.random() < 0.3:  # on an edge, as a contact on a face's top edge
                    s = rng.uniform(0, 1)
                    p0, p1 = (a, b) if rng.random() < 0.5 else (a, c)
                    local = tuple(f32(p0[q] + (p1[q] - p0[q]) * s) for q in range(3))
                start = xform_point(matrix, local)
                n_world = xform_vec(matrix, mesh.normals[k][j])
                up = (f32(0), f32(0), f32(1))
                if rng.random() < 0.7:
                    dir_a = (f32(-n_world[0]), f32(-n_world[1]), f32(-n_world[2]))
                    dir_b = up
                    if rng.random() < 0.3:
                        dir_b = (f32(0), f32(0), f32(-1))
                else:
                    dir_a = tuple(f32(rng.gauss(0, 1)) for _ in range(3))
                    dir_b = tuple(f32(rng.gauss(0, 1)) for _ in range(3))
                params = dyn_params(rng.choice([0.3, 0.3, 0.5, 0.15]), rng.choice([0.5, 0.4, 0.35, 1.0])) \
                    if rng.random() < 0.7 else random_params()
                ret, out = run_case(e, geo, obj, k, j, start, dir_a, dir_b, params)
                block.append((k, j, start, dir_a, dir_b, params, ret, out))
            # mesh header, points, elements, adjacency, matrix, cases
            lines.append(f"mesh {mid} {len(mesh.points)} {len(mesh.elements)} {ntri}")
            for p in mesh.points:
                lines.append('p ' + hexs(p))
            for kk, el in enumerate(mesh.elements):
                lines.append(f"e {len(el)}")
                for jj, t in enumerate(el):
                    tri, elem = mesh.adj[kk][jj]
                    lines.append(f"t {t[0]} {t[1]} {t[2]} " + hexs(mesh.normals[kk][jj]) + ' ' +
                                 ' '.join(f"{tri[x]:08X} {elem[x]:04X}" for x in range(3)))
            lines.append('m ' + hexs([f32(x) for x in matrix]))
            for (k, j, start, dir_a, dir_b, pm, ret, out) in block:
                plist = [pm['elementValue'], pm['elementFlag'], pm['wallValue'], pm['wallFlag'], pm['floorValue'],
                         pm['floorFlag'], u32(pm['floorCos']), u32(pm['ceilingCos']), u32(pm['creaseCos']),
                         pm['creaseFlag'], u32(pm['maxDistance']), pm['maxDistanceFlag'], u32(pm['maxHeight']),
                         pm['maxHeightFlag'], pm['maxIterations']]
                # RESULT: point(3) normal(3) next(3) then +0x30: element, triangle (words 12 and 13 of the block)
                lines.append(f"c {k} {j} " + hexs(start) + ' ' + hexs(dir_a) + ' ' + hexs(dir_b) + ' ' +
                             ' '.join(f"{x:08X}" for x in plist) + f" | {ret & 0xFFFFFFFF:08X} " +
                             ' '.join(f"{x:08X}" for x in out[0:9]) + f" {out[12]:08X} {out[13]:08X}")
                total += 1
    sweeps = 0
    for (a, b, c, centre, r, vel) in sweep_cases():
        ret, t, q, pts = run_sweep(e, a, b, c, centre, r, vel)
        head = 'w ' + hexs(a) + ' ' + hexs(b) + ' ' + hexs(c) + ' ' + hexs(centre) + ' ' + hexs([r]) + ' ' + hexs(vel) + ' |'
        if ret:
            lines.append(f"{head} 1 {t:08X} {q & 0xFFFFFFFF:08X} " + ' '.join(f"{x:08X}" for x in pts))
        else:
            lines.append(f"{head} 0")
        sweeps += 1
    open(outp, 'w').write('\n'.join(lines) + '\n')
    print(total, 'cases on', len(meshes), 'meshes,', sweeps, 'sweeps')


if __name__ == '__main__':
    main()
