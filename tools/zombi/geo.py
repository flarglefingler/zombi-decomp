""".geo (tag VISU): a visual, i.e. mesh data shared by visual instances (.vii).

Follows the engine's loaders:
  0x54ABC0  load callback: visual type, mu16_VISFlags, bounding volume, then the type's Load
  0x528190  mesh Load (vtable 0xC6C2E0 +0x48), JD4 calls this class K3D_geometric

Only the CPU-side "source" mesh is parsed so far: points, attribute pools, and per-element
triangles. Each triangle stores a separate index per attribute (like Wavefront OBJ), as
5 triplets of u16. The GPU vertex/index buffers come after that and aren't parsed yet.

Only visual type 1 (mesh) and mesh versions >= 45 (0x2D) are implemented; shipped data is 47.
"""

from dataclasses import dataclass, field

from .resource import Reader, Resource, ResourceError

MAGIC = 0xC0DEC0DE
MIN_VERSION = 0x2D


@dataclass
class Element:
    """A group of triangles, usually one per material."""

    index: int          # u16 at element+4, 0-based element number
    field_16: int       # u16 at element+0x16
    flags: int          # u16 at element+6
    name: str           # "elementName"
    # Triangles as 5 index triplets: (points, uv1, normals, tangents, binormals).
    triangles: list = field(default_factory=list)
    face_tags: list = field(default_factory=list)  # final u16 pair of each 0x12 face record (0x511E00)


@dataclass
class Mesh:
    vis_flags: int
    bounding_volume: bytes
    version: int
    flags: int          # geometric flags (obj+0x28)
    points: list        # (x, y, z)
    normals: list       # (x, y, z), unit length; triangle triplet 2 indexes these
    tangents: list      # (x, y, z), unit length; triplet 3
    binormals: list     # (x, y, z), unit length; triplet 4
    colors: list        # u32 each
    uv1: list           # (u, v); triplet 1 indexes these
    uv2: list           # (u, v)
    elements: list
    streams: list       # per-point u32 streams (probably baked vertex lighting, "RLI")
    cpu_end: int        # offset in section 1 where the CPU mesh ends (GPU data follows)


def _vec3s(r, n):
    flat = r.floats(3 * n) if n else ()
    return [tuple(flat[i : i + 3]) for i in range(0, len(flat), 3)]


def _vec2s(r, n):
    flat = r.floats(2 * n) if n else ()
    return [tuple(flat[i : i + 2]) for i in range(0, len(flat), 2)]


def _string(r):
    n = r.u32()
    raw = bytes(r.data[r.pos : r.pos + n])
    r.skip(n)
    return raw.split(b"\0")[0].decode("latin1")


def parse(data):
    res = Resource(data)
    if res.tag != "VISU":
        raise ResourceError(f"not a visual: tag {res.tag!r}")
    r = Reader(res.data)

    visual_type = r.u32()
    if visual_type != 1:
        raise ResourceError(f"visual type {visual_type} not supported (only 1 = mesh)")
    vis_flags = r.u16()
    bounding_volume = bytes(r.data[r.pos : r.pos + 0x28])
    r.skip(0x28)

    magic = r.u32()
    if magic != MAGIC:
        raise ResourceError(f"mesh without {MAGIC:#x} marker (old format) not supported")
    version = r.u32()
    if version < MIN_VERSION:
        raise ResourceError(f"mesh version {version} not supported (need >= {MIN_VERSION})")

    n_points = r.u32()
    n_a = r.u32()
    n_b = r.u32()
    n_c = r.u32()
    n_colors = r.u32()
    n_uv1 = r.u32()
    n_uv2 = r.u32()
    n_elements = r.u32()
    n_streams = r.u32()
    flags = r.u32()

    points = _vec3s(r, n_points)
    normals = _vec3s(r, n_a)
    tangents = _vec3s(r, n_b)
    binormals = _vec3s(r, n_c)
    colors = [r.u32() for _ in range(n_colors)]
    uv1 = _vec2s(r, n_uv1)
    uv2 = _vec2s(r, n_uv2)

    elements = []
    for _ in range(n_elements):
        index = r.u16()
        field_16 = r.u16()
        el_flags = r.u16()
        n_tris = r.u32()
        name = _string(r) if version > 0x2A else ""
        tris = []
        for _ in range(n_tris):
            v = r.u16s(15)
            tris.append((v[0:3], v[3:6], v[6:9], v[9:12], v[12:15]))
        face_tags = []
        for _ in range(n_tris):
            r.skip(14)
            face_tags.append(r.u32())
        if flags & 0x4000:
            r.skip(n_tris * 12)
        if el_flags & 0x80:
            r.skip(n_tris)
        if el_flags & 0x20:
            r.skip(n_tris * 6)
        elements.append(Element(index, field_16, el_flags, name, tris, face_tags))

    # Per-point streams (0x5250F0): {u32 has_type, [u32 type], 0x20 bytes, u32 per point
    # (skipped by the engine when type is 0 or 2), u32, u32}.
    streams = []
    for _ in range(n_streams):
        stream_type = r.u32() and r.u32()
        header = bytes(r.data[r.pos : r.pos + 0x20])
        r.skip(0x20)
        values = [r.u32() for _ in range(n_points)]
        field_c = r.u32()
        r.skip(4)
        streams.append({"type": stream_type, "header": header, "values": values, "field_c": field_c})

    return Mesh(vis_flags, bounding_volume, version, flags, points, normals, tangents, binormals,
                colors, uv1, uv2, elements, streams, r.pos)
