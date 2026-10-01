"""Navmeshes (.nav, tag NAV_, version 17): a world modifier (class 0x50, "Navmesh by Pilot") holding the
editor's generation settings, the LyN navlinks and, when built, one Pilot navmesh per generated layer.

Section 1, in the order of the exe's loader 0x76A690 (version 17 path; docs/formats/nav.md):
  18-byte modifier header (0x6ECC80: 0xC0DEC0DE, u16 4, u32 flags, u16 type 0x50, u16 id, u32 prefab key)
  u8 maxNbLayers (8), then per layer a 172-byte generation descriptor (27 words, 5 more from v9, the
     maxConvexAngle, a char[32] name, generateCoverInfo, useUNTR): skipped by the engine
  4 global words (tileSize, mergeTiledMeshWhenPossible, usePhysicsModifiers, useColmapModifiers), the
     settings template reference, updateCapturedNavmeshGeometryAfterNavmeshBuilding, u8 n + n captured
     geometry references, includeMovingNavmeshInCapturedNavmeshGeometry, the surface filter: skipped
  u32 owner object reference (nav+0x44), the navlinks' default uniDirectional / type, nextNavLinkId
  u32 n + n LyN navlinks (101 bytes each: u64 id, u32 kind, u32 type, u32 uniDirectional, u8 layer,
     2 extremities {u32 surfaceType, vec3 position, vec3 position2, vec3 normal}); kept when layer < 8
  u32 n + n untraversable pins (vec3, vec3, u32 layer mask): skipped
  u32 m_isMasterNavmesh, u8 n + n area names (char[32]), f32 time slice, u32 mb_NavmeshAvailable
  the Pilot blob when available (read by navigation::EditorInterface vt+0xC = 0xBC6340):
     u16 nbNavmeshes, u16 version (3); per navmesh the Pilot::NavMesh load (0x427570), format 137:
     u32 version, u64 mesh id, u32 areaTypeSize (1), u64 list, tile set, multistate, stitch borders,
     vertices {f32 x, y, z, i32 valence}, u32 list, triangles (0x30 bytes in memory: u32 v0..v2,
     3 neighbours {u16 triangle, u64 mesh id}, 3 u32 edge flags, vec3 centre, u8 area type, u8 mask),
     Pilot navlinks, two lists, i32 actor id, i32 kind, 4x4 matrix, u32, u16 list, edge records,
     4 f32 (agent radius, height, cell size, cell height), bool, u8 layer, bool, bool.

Only master navmeshes keep their meshes at run time (a non-master .nav destroys its own at AfterLoading,
0x769160). Neighbour i of a triangle shares its edge (v_i, v_i+1); triangles wind counter-clockwise
seen from +Z.

Usage: python -m tools.zombi.nav <Data dir> <.nav key> [--tris]
"""

import argparse
import struct
import sys
from dataclasses import dataclass, field

from .resource import Resource, ResourceError

LAYER_WORDS = (
    "useThisLayer", "agentHeight", "agentRadius", "agentMaxClimbIn", "agentMaxSlopeIn", "voxelCellSize",
    "voxelCellHeight", "voxelAreaBlurDist", "voxelFilterLedges", "squareErosion", "erodeLedges",
    "regionMinSize", "regionMergeSize", "regionUseMonotonePartioner", "genContoursWithHoles", "edgeMaxLen",
    "edgeMaxSimplificationError", "borderEdgeSimplificationError", "borderSimplifyMaxSegLength",
    "borderSimplifyLedges", "maxVertsPerPoly", "useDetailMeshAsOutput", "detailInteriorSampleDist",
    "detailInteriorSampleMaxError", "detailBorderSampleDist", "detailBorderSampleMaxError", "useWall")
# The loader only skips these words; which are integers is read off their names and values [I].
INT_WORDS = {
    "useThisLayer", "voxelFilterLedges", "squareErosion", "erodeLedges", "regionMinSize", "regionMergeSize",
    "regionUseMonotonePartioner", "genContoursWithHoles", "borderSimplifyLedges", "maxVertsPerPoly",
    "useDetailMeshAsOutput", "useWall", "numberOfwalls", "autoGenerateWallNavlinks", "generateCoverInfo",
    "useUNTR", "dummy"}


class _Reader:
    def __init__(self, data):
        self.data = data
        self.pos = 0

    def take(self, fmt):
        size = struct.calcsize("<" + fmt)
        if self.pos + size > len(self.data):
            raise ResourceError(f".nav: read past the end at {self.pos:#x}")
        value = struct.unpack_from("<" + fmt, self.data, self.pos)
        self.pos += size
        return value if len(value) > 1 else value[0]

    def u8(self): return self.take("B")
    def u16(self): return self.take("H")
    def u32(self): return self.take("I")
    def i32(self): return self.take("i")
    def u64(self): return self.take("Q")
    def i64(self): return self.take("q")
    def f32(self): return self.take("f")
    def vec3(self): return self.take("3f")

    def name(self, n):
        raw = self.data[self.pos:self.pos + n]
        self.pos += n
        return raw.split(b"\0")[0].decode("latin1")

    def word(self, label):
        raw = self.u32()
        return raw if label in INT_WORDS else struct.unpack("<f", struct.pack("<I", raw))[0]

    def tri_ref(self):
        """0x4066A0: u16 triangle index, u64 mesh id (0xFFFF / -1: none)."""
        return self.u16(), self.u64()


@dataclass
class Layer:
    name: str
    values: dict


@dataclass
class NavLink:
    id: int
    kind: int           # 0 point to point, 1 segment to segment (position2 used) [I]
    type: int
    uni_directional: int
    layer: int
    extremities: list   # 2 x (surfaceType, position, position2, normal)


@dataclass
class NavMesh:
    version: int
    mesh_id: int
    vertices: list      # (x, y, z, valence)
    triangles: list     # (v0, v1, v2, neighbours, edge flags, centre, area type, mask)
    actor_id: int
    kind: int
    matrix: tuple
    agent_radius: float
    agent_height: float
    cell_size: float
    cell_height: float
    layer: int


@dataclass
class NavFile:
    version: int
    layers: list
    owner: int
    navlinks: list
    pins: list
    master: int
    areas: list
    time_slice: float
    available: int
    blob_version: int = 0
    meshes: list = field(default_factory=list)


def _side(r):
    """0x401620: one side of a Pilot navlink extremity (78 bytes)."""
    r.vec3(); r.vec3()
    r.i32(); r.f32(); r.f32(); r.f32(); r.u32()          # Surface, Backlength, Length, Radius, InactiveMesh
    r.tri_ref()                                           # HintNavIndex
    r.u8(); r.i64(); r.u32(); r.u8(); r.u8(); r.f32()     # Layer, NavlinkType, NavLinkState, PatchType, AreaType, MinHeight
    r.u32(); r.u8()                                       # RejectBackface, HintTriSide


def _pilot_navlink(r):
    """0x437710 (none in the shipped data): two meshes, an id, two extremities (0x403FD0)."""
    r.u64(); r.u64(); r.u32(); r.i64(); r.u32(); r.u8(); r.u8()
    for _ in range(2):
        r.tri_ref(); r.vec3(); r.vec3(); _side(r); _side(r)
    r.u32(); r.u32(); r.u64(); r.u8()


def _navmesh(r):
    """The Pilot::NavMesh load (0x427570)."""
    version = r.u32()
    if version < 0x82:
        raise ResourceError(f".nav: Pilot navmesh version {version:#x} is no longer supported")
    mesh_id = r.u64()
    if r.u32() != 1:
        raise ResourceError(".nav: area type size isn't 1")
    for _ in range(r.u32()):
        r.u64()
    if r.u32() != 0xFFFFFFFF:                  # tile set: (nx, ny, origin, size), tile x, y
        r.u32(); r.u32(); r.vec3(); r.f32(); r.u32(); r.u32()
    ms_id, ms_stage = r.u16(), r.u16()          # multistate (0x427D90)
    if ms_id and ms_stage != 0xFFFF:
        for _ in range(r.u32()):
            r.u16(); r.u16()
    for _ in range(r.u32()):                     # stitch borders
        r.u16()
        for _ in range(r.u32()):
            r.vec3(); r.vec3()
    vertices = [r.take("3fi") for _ in range(r.u32())]
    for _ in range(r.u32()):
        r.u32()
    triangles = []
    for _ in range(r.u32()):                     # 0x4342D0
        v = r.take("3I")
        neighbours = tuple(r.tri_ref() for _ in range(3))
        flags = r.take("3I")
        centre = r.vec3()
        area, mask = r.u8(), r.u8()
        triangles.append((*v, neighbours, flags, centre, area, mask))
    for _ in range(r.u32()):
        _pilot_navlink(r)
    for _ in range(r.u32()):
        r.u16()
    for _ in range(r.u32()):
        r.u16()
        for _ in range(r.u32()):
            r.i32()
    actor_id, kind = r.i32(), r.i32()
    matrix = r.take("16f")
    if version >= 0x83:
        r.u32()
    if version < 0x84:
        raise ResourceError(".nav: Pilot navmesh below 0x84 (a hash-set list, 0x430F90) isn't read")
    for _ in range(r.u32()):
        r.u16()
    for _ in range(r.u32()):                     # edge records (0x404780)
        if version >= 0x85:
            r.tri_ref(); r.u8(); r.u32(); r.u32()
        else:
            r.u32(); r.u32(); r.vec3(); r.vec3(); r.tri_ref(); r.u8()
        r.tri_ref(); r.tri_ref(); r.u32(); r.u32(); r.u64(); r.u32()
    radius, height, cell, cell_h = r.take("4f")
    r.u32()
    layer = r.u8()
    r.u32(); r.u32()
    return NavMesh(version, mesh_id, vertices, triangles, actor_id, kind, matrix, radius, height, cell, cell_h, layer)


def parse_nav(data):
    res = Resource(data)
    if res.tag != "NAV_":
        raise ResourceError(f"not a navmesh: tag {res.tag!r}")
    v = res.version
    if v < 6:
        raise ResourceError(f".nav version {v} isn't read (none shipped)")
    r = _Reader(res.data)
    if r.u32() != 0xC0DEC0DE:
        raise ResourceError(".nav: no modifier header")
    r.u16(); r.u32(); r.u16(); r.u16(); r.u32()
    layers = []
    for _ in range(r.u8()):
        values = {label: r.word(label) for label in LAYER_WORDS}
        if v > 8:
            for label in ("numberOfwalls", "wallInitialAngle", "autoGenerateWallNavlinks",
                          "maxNavmeshEdgeDistance", "minNavmeshEdgeLength"):
                values[label] = r.word(label)
            if v < 0x11:
                values["dummy"] = r.word("dummy")
            values["maxConvexAngle"] = r.word("maxConvexAngle")
        name = r.name(0x20)
        if v > 7:
            values["generateCoverInfo"] = r.word("generateCoverInfo")
        if v > 10:
            values["useUNTR"] = r.word("useUNTR")
        layers.append(Layer(name, values))
    for _ in range(4):
        r.u32()
    r.u32()                                       # settings template reference (or its key below v7)
    if v > 6:
        r.u32()
        for _ in range(r.u8()):
            r.u32()
        r.u32(); r.u32()
    owner = r.u32() if v > 9 else 0
    r.u32(); r.u32(); r.u32()                     # navlink defaults, nextNavLinkId
    navlinks = []
    for _ in range(r.u32()):
        link_id = r.u64()
        kind = r.u32() if v > 8 else 0
        link_type, uni = r.u32(), r.u32()
        layer = r.u8() if v > 1 else 0
        ext = []
        for _ in range(2):
            surface, pos = r.u32(), r.vec3()
            pos2 = r.vec3() if v > 8 else None
            ext.append((surface, pos, pos2, r.vec3()))
        navlinks.append(NavLink(link_id, kind, link_type, uni, layer, ext))
    pins = [(r.vec3(), r.vec3(), r.u32()) for _ in range(r.u32())] if v > 10 else []
    master = r.u32() if v > 11 else 0
    areas = [r.name(0x20) for _ in range(r.u8())] if v > 13 else []
    time_slice = r.f32() if v > 2 else 1.0
    available = r.u32()
    nav = NavFile(v, layers, owner, navlinks, pins, master, areas, time_slice, available)
    if available:
        count, nav.blob_version = r.u16(), r.u16()
        if nav.blob_version >= 3:
            nav.meshes = [_navmesh(r) for _ in range(count)]
    if r.pos != len(r.data):
        raise ResourceError(f".nav: {len(r.data) - r.pos} bytes left")
    return nav


def main(argv=None):
    from .bfz import BfzLibrary

    ap = argparse.ArgumentParser(prog="python -m tools.zombi.nav", description="Summarise a ZOMBI navmesh (.nav).")
    ap.add_argument("data", help="the game's Data directory")
    ap.add_argument("key", help="a .nav key (hex)")
    ap.add_argument("--tris", action="store_true", help="print every triangle of layer 0")
    args = ap.parse_args(argv)
    nav = parse_nav(BfzLibrary(args.data).read(int(args.key, 16)))
    print(f"version {nav.version}, master {nav.master}, available {nav.available}, owner {nav.owner:08X}, "
          f"{len(nav.navlinks)} navlinks, {len(nav.pins)} pins")
    for i, layer in enumerate(nav.layers):
        vals = layer.values
        print(f"  layer {i} {layer.name or '-':12s} use {vals['useThisLayer']} radius {vals['agentRadius']:.3f} "
              f"height {vals['agentHeight']:.3f} cell {vals['voxelCellSize']:.3f}/{vals['voxelCellHeight']:.3f}")
    for mesh in nav.meshes:
        xs = [p[0] for p in mesh.vertices]; ys = [p[1] for p in mesh.vertices]; zs = [p[2] for p in mesh.vertices]
        box = f"x {min(xs):.1f}..{max(xs):.1f} y {min(ys):.1f}..{max(ys):.1f} z {min(zs):.1f}..{max(zs):.1f}" if xs else ""
        print(f"  mesh {mesh.mesh_id:016X} layer {mesh.layer}: {len(mesh.vertices)} vertices, {len(mesh.triangles)} "
              f"triangles, actor {mesh.actor_id}, radius {mesh.agent_radius:g} height {mesh.agent_height:g}; {box}")
        if args.tris and mesh.layer == 0:
            for t in mesh.triangles:
                print("    ", t[:3], [n[0] for n in t[3]], t[6], t[7])
    for link in nav.navlinks:
        print(f"  navlink {link.id:016X} kind {link.kind} type {link.type} layer {link.layer} "
              f"{link.extremities[0][1]} -> {link.extremities[1][1]}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
