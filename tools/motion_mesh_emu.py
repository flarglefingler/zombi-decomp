"""Triangle meshes built and queried by ZOMBI.exe's own code under the Unicorn emulator.

    mb = MeshBuilder(emu, exe)
    mesh = mb.build(points, triangles)           # the address of a 0x78-byte mesh data (0x8899B0)
    shape = mb.shape(mesh, scale, materials)     # a 0x38-byte mesh shape that reads it
    pair = mb.pair(frame_a, shape, frame_b, other_shape)

Shared by the mesh goldens (tools/motion_mesh_golden.py): the mesh-sphere overlap (0x91CF20), the
tree's box query (0x886F40) and the other routines that read a mesh. It runs what the exe's loader
(0x4CC020 -> 0x62C9B0 -> 0x8774A0 -> 0x8899B0) runs on a .geo's points and triangles: the data
object's constructor 0x887860 (the points, the triangles, the degenerate ones dropped 0x887C50) and
the build 0x889800 (the AABB tree 0x889880, the coplanar patches 0x889A10). The allocator (the object at
0xDB582C) and the CRT are the stubs of tools/motion_hull_golden.py's HullBuilder; the registration of
the data in the library's list (0x882E10) and the scratch pool the queries take their result buffers
from (0x902E90 / 0x902CB0) are stubs here too. Nothing of the game's data is in what this makes.
"""
import struct
import sys
import os

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

from motion_hull_golden import HullBuilder  # noqa: E402
from unicorn import UC_HOOK_CODE  # noqa: E402

LIMIT = 800000000


class MeshBuilder(HullBuilder):
    def __init__(self, emu, exe):
        super().__init__(emu, exe)
        for a in (0x882E10, 0x902E90, 0x902CB0):
            emu.uc.hook_add(UC_HOOK_CODE, self._mesh_hook, begin=a, end=a)
        # the vector constants the tree's walks load (set by the exe's static initialisers, 0xC59F50,
        # 0xC59F30 and 0xC59F70, from the image's 0xCB3090, 0xCB30A0 and 0xCB30B0): the flag bits that pick
        # a child's sides, and 1/255 as the walks' scale for the quantised bytes
        emu.write_u32(0xDB5B90, [0x4, 0x8, 0x10, 0x0])
        emu.write_u32(0xDB5BA0, [0x20, 0x40, 0x80, 0x0])
        emu.write_u32(0xDB5BB0, [0x3B808081] * 4)

    def _mesh_hook(self, uc, address, size, user):
        if address == 0x882E10:  # the registration in the library's list: thiscall(this, data) ret 4
            self._args(1)
            self._ret(0, 4)
        elif address == 0x902E90:  # the scratch pool's allocation: thiscall(this, bytes) ret 4
            (n,) = self._args(1)
            self._ret(self.alloc(n, 128), 4)
        elif address == 0x902CB0:  # its release
            self._args(1)
            self._ret(0, 4)

    def build(self, points, triangles):
        """points: (x, y, z) floats; triangles: (i, j, k); returns the data's address (0x8899B0)"""
        e = self.e
        pbuf = self.alloc(len(points) * 12)
        e.write_floats(pbuf, [c for p in points for c in p])
        ibuf = self.alloc(len(triangles) * 6)
        e.uc.mem_write(ibuf, struct.pack('<%dH' % (3 * len(triangles)), *[i for t in triangles for i in t]))
        # 0x62C9B0's call with what 0x4CC020 passes (the degenerate triangles dropped, the tree's flag 0)
        return e.call(0x8899B0, [0, pbuf, len(points), ibuf, 3 * len(triangles), 0, 0], limit=LIMIT)

    def kept(self, data):
        """the number of triangles the data kept (+0x28)"""
        return self.e.read_u32(data + 0x28, 1)[0]

    def tree(self, data):
        """the mesh's AABB tree (0x889880), as the data keeps it from +0x44: (size, minimum, node bytes);
        the nodes are 12 bytes each, their number is +0x60 (the kept triangles less one)"""
        e = self.e
        w = e.read_u32(data + 0x44, 6)
        count = e.read_u32(data + 0x60, 1)[0]
        nodes = bytes(e.uc.mem_read(e.read_u32(data + 0x5C, 1)[0], 12 * count)) if count else b''
        return w[0:3], w[3:6], nodes

    def segment_query(self, data, origin, direction, length, extents, scale, limit):
        """0x886F60: the triangles a segment (from `origin` along `direction` x `length`, grown by `extents`)
        may meet in the mesh shape's scaled frame, in the tree's order"""
        e = self.e
        args = self.alloc(0x80)
        e.write_floats(args, list(origin) + [0.0] + list(direction) + [0.0] + list(extents) + [0.0] + list(scale) + [0.0])
        out = self.alloc(2 * max(limit, 1) + 16)
        n = e.call(0x886F60, [args, args + 16, struct.unpack('<I', struct.pack('<f', length))[0], out, limit, args + 32,
                              args + 48], ecx=data + 0x44, limit=LIMIT)
        return list(struct.unpack('<%dH' % n, bytes(e.uc.mem_read(out, 2 * n)))) if n else []

    def box_query(self, data, lo, hi, limit):
        """0x886F40: the triangles whose quantised boxes meet the box (the mesh's frame), in the tree's order"""
        e = self.e
        box = self.alloc(0x40)
        e.write_floats(box, list(lo) + list(hi) + [0.0, 0.0])
        out = self.alloc(2 * max(limit, 1) + 16)
        n = e.call(0x886F40, [box, out, limit], ecx=data + 0x44, limit=LIMIT)
        return list(struct.unpack('<%dH' % n, bytes(e.uc.mem_read(out, 2 * n)))) if n else []

    def material(self, queries_flags, group=(0xFFFFFFFF, 0xFFFFFFFF), rules=(0xFFFFFFFF, 0xFFFFFFFF)):
        """a library material (0x40 bytes): +0x1C the queries' flags, +0x28 the group, +0x30 the rules (u64 each)"""
        m = self.alloc(0x40)
        self.e.write_u32(m, [0] * 16)
        self.e.write_u32(m + 0x1C, [queries_flags])
        self.e.write_u32(m + 0x28, [group[0], group[1], rules[0], rules[1]])
        return m

    def shape(self, data, scale=(1.0, 1.0, 1.0), table=None, picks=None, own=None):
        """a mesh shape (type 6, 0x38 bytes): +0x10 its material, +0x18 the data, +0x1C the table of
        the materials its triangles pick (each (flags, group lo, hi, rules lo, hi)), +0x24 the pick of
        each kept triangle, +0x28 their number, +0x2C the scale"""
        e = self.e
        s = self.alloc(0x40)
        e.write_u32(s, [0] * 16)
        e.write_u32(s + 0x10, [self.material(0) if own is None else own])
        e.write_u32(s + 0x18, [data])
        if table:
            tbl = self.alloc(4 * len(table))
            e.write_u32(tbl, [self.material(f[0], (f[1], f[2]), (f[3], f[4])) for f in table])
            pk = self.alloc(len(picks))
            e.uc.mem_write(pk, bytes(picks))
            e.write_u32(s + 0x1C, [tbl])
            e.write_u32(s + 0x24, [pk])
            e.write_u32(s + 0x28, [len(picks)])
        e.write_floats(s + 0x2C, list(scale))
        return s

    def sphere(self, radius, material=None):
        """a sphere shape (type 0x8002, vtable 0xCB2400): +0x10 its material, +0x18 the radius"""
        s = self.alloc(0x40)
        self.e.write_u32(s, [0xCB2400] + [0] * 15)
        self.e.write_u32(s + 0x10, [self.material(0) if material is None else material])
        self.e.write_floats(s + 0x18, [radius])
        return s

    def box(self, half, material=None):
        """a box shape (type 0x8003, vtable 0xCB2370): +0x10 its material, +0x18 the half extents"""
        s = self.alloc(0x40)
        self.e.write_u32(s, [0xCB2370] + [0] * 15)
        self.e.write_u32(s + 0x10, [self.material(0) if material is None else material])
        self.e.write_floats(s + 0x18, list(half))
        return s

    def pair(self, frame_a, shape_a, frame_b, shape_b):
        """the pair the overlap routines take: the frames (rows X, Y, Z, T of four floats), then the shapes"""
        p = self.alloc(0x90)
        self.e.write_floats(p, list(frame_a) + list(frame_b))
        self.e.write_u32(p + 0x80, [shape_a, shape_b])
        return p
