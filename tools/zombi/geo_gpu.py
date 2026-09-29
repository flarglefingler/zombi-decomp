"""GPU part of a .geo mesh: the data after the CPU mesh (see tools/zombi/geo.py).

Follows zd_K3D_geometric_Load (0x528190) after the vertex streams:
  u32 list of modifier ids, ended by 0xFFFFFFFF
  u32 normal-blend flag (+ 400-byte block if set)
  u32 (+0xC0), 4 skipped bytes
  u32 flag: per-element tables {u32 count, u32 x count}
  u32 flag: vertex buffer (0x4A1950): u32 marker 0xC0DE000x, u32 byte size,
            3 x u32 if marker > 0xC0DE0000, 1 more if > 0xC0DE0001, then the raw bytes
  u32 flag: index block (0x4A1280, marker version 6):
            u32 marker, u32 groups, u32 buffers, u32, then per group 5 x u32
            {index count, first index, triangle count, material (0xFFFFFFFF = element's), u32},
            then per buffer (0x4A1070): u32 marker, u32 count, u32 element size,
            u32 restart value (if marker > 0xC0DE0000), u32 vertex count, raw data

The raw buffers are big-endian (the engine byte-swaps them on load for mesh version > 46).
Two parallel index buffers: buffer 0 indexes GPU vertices, buffer 1 indexes the CPU points
(positions aren't in the GPU vertex buffer).
"""

import struct

from .resource import Reader, Resource, ResourceError


def parse_gpu(data, mesh):
    """mesh: the result of geo.parse(data). Returns a dict, or raises ResourceError."""
    r = Reader(Resource(data).data)
    r.pos = mesh.cpu_end
    modifiers = []
    while True:
        m = r.u32()
        if m == 0xFFFFFFFF:
            break
        raise ResourceError(f"mesh modifiers not supported yet (id {m:#x})")
    if r.u32():
        r.skip(4 + 12 + 32 * 12)
    r.u32()
    r.skip(4)
    if r.u32():
        for _ in mesh.elements:
            n = r.u32()
            r.skip(4 * n)
    vb = None
    if r.u32():
        marker, size = r.u32(), r.u32()
        extra = []
        if marker > 0xC0DE0000:
            extra = [r.u32(), r.u32(), r.u32()]
        if marker > 0xC0DE0001:
            extra.append(r.u32())
        vb = {"marker": marker, "size": size, "extra": extra,
              "bytes": bytes(r.data[r.pos : r.pos + size])}
        r.skip(size)
    ib = None
    if r.u32():
        marker = r.u32()
        if marker & 0xF000:
            raise ResourceError(f"index block layout {marker:#x} not supported yet")
        n_groups, n_buffers, _ = r.u32(), r.u32(), r.u32()
        groups = [dict(zip(("count", "first", "triangles", "material", "extra"), (r.u32() for _ in range(5))))
                  for _ in range(n_groups)]
        buffers = []
        for _ in range(n_buffers):
            bm, count, esize = r.u32(), r.u32(), r.u32()
            restart = r.u32() if bm > 0xC0DE0000 else None
            nverts = r.u32()
            raw = bytes(r.data[r.pos : r.pos + count * esize])
            r.skip(count * esize)
            fmt = ">" + ("H" if esize == 2 else "I") * count
            buffers.append({"count": count, "size": esize, "vertices": nverts, "values": struct.unpack(fmt, raw)})
        ib = {"marker": marker, "groups": groups, "buffers": buffers}
    # After the index block (see 0x528190): u32 (+0xCC, a vertex declaration handle when
    # non-zero), then u32 count (+0xD4) and that many u16: GPU vertex -> CPU point index.
    decl = r.u32()
    n_remap = r.u32()
    remap = [r.u16() for _ in range(n_remap)]
    return {"modifiers": modifiers, "vertex_buffer": vb, "index_block": ib, "declaration": decl,
            "point_of_vertex": remap, "end": r.pos}


# ---- vertex layout, following the engine's vertex format builder (0x4C51F0) ----
# Format ID bits -> elements, in this order. Types are D3D9 after the engine's
# type table (0x5BA940); usages are D3D usage + 1 in the engine's enum.
#   0x1     position  SHORT4 "compressed" (8 bytes) when (id & 0x4800) == 0x4800, else FLOAT3
#   0x2     texcoord0 FLOAT16_2 (4) when id & 0x800, else FLOAT2 (8)
#   0x4     texcoord1 (lightmap) same rule
#   0x8     color0    UBYTE4N (4)
#   0x8000  color1    UBYTE4N (4)
#   0x10    normal    UBYTE4N (4)
#   0x20    tangent   UBYTE4N (4)
#   0x40    blend weights/indices (not handled yet)
# Compressed positions (Shaders/system/system.fxh, uncompressPos):
#   pos = xyz * (w * VS_CompressedPosParam.w) + VS_CompressedPosParam.xyz
# with VS_CompressedPosParam = (bounding box center, max(half extents) / 32767^2).

def vertex_layout(fmt):
    offsets, off = {}, 0
    if fmt & 0x1:
        compressed = (fmt & 0x4800) == 0x4800
        offsets["position"] = (off, "short4c" if compressed else "float3")
        off += 8 if compressed else 12
    half = bool(fmt & 0x800)
    for bit, name in ((0x2, "uv0"), (0x4, "uv1")):
        if fmt & bit:
            offsets[name] = (off, "half2" if half else "float2")
            off += 4 if half else 8
    for bit, name in ((0x8, "color0"), (0x8000, "color1"), (0x10, "normal"), (0x20, "tangent")):
        if fmt & bit:
            offsets[name] = (off, "ubyte4n")
            off += 4
    if fmt & 0x40:
        raise ResourceError(f"vertex format {fmt:#x}: blend weights not supported yet")
    return offsets, off


def bounds_after(data, gpu):
    """The type-1 bounding-volume object after the vertex table: (center, half) or None."""
    sec = Resource(data).data
    p = gpu["end"]
    kind = struct.unpack_from("<I", sec, p + 4)[0]
    if kind != 1:
        return None
    center = struct.unpack_from("<3f", sec, p + 8 + 12)
    half = struct.unpack_from("<3f", sec, p + 8 + 24)
    return center, half
