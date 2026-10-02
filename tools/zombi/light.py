""".lig (tag LIG, version 0): a light component. Mirrors engine/src/engine/graphics/k3d/light.cpp.

Follows the light component's load callback (0x7E7530):
  modifier header (0x6ECC80): u32 0xC0DEC0DE, u16 mdf version, [2 bytes if 3], u32 flags,
                              u16 type, u16 id, u32 reference slot
  zd_LIG_Load (0x507600):
    u32 marker 0x56xxxxxx (low 20 bits: version, 35 in shipped data), u8 type
    u8 (+0x91), u8 light mask (+0xAC), u32 flags (+0xA4), u32 colour R,G,B,A (+0xA8),
    f32 multiplier (+0xB0), u8 (+0xAD), u8 (+0x92), u8 (+0x94), f32 m_normalAttFactor,
    f32 mf_ShadowLodDist, u32 mu32_EditableRenderMask, u32 m_viewportVisibilityInitValue,
    [flags & 0x400000: f32 m_vsmEpsilon, f32 m_vsmLightBleedingScale], 2 x u32 texture refs,
    type data (below), [flags & 0x40: 2 x f32 shadow params], u32 influence version,
    influence block (0x514C20), which holds the probes for point clouds.
Only the version 35 layout is implemented: it's the only one shipped.

Types: 0 omni, 3 direct, 4 spot, 5 box, 6 box environment, 7 spheric environment,
8 infinite environment, 9 sun, 10 (7 floats), 12 SH point cloud, 13, 14 area (bake only).
"""

import struct
from dataclasses import dataclass, field

from .resource import Reader, Resource, ResourceError

TYPE_NAMES = {0: "omni", 3: "direct", 4: "spot", 5: "box", 6: "box env", 7: "spheric env", 8: "infinite env",
              9: "sun", 10: "type 10", 12: "point cloud", 13: "type 13", 14: "area"}

FLAG_ENABLED = 0x1
FLAG_BAKE_ONLY = 0x4
FLAG_CAST_SHADOWS = 0x40
FLAG_NO_SPECULAR = 0x80000
FLAG_NO_DIFFUSE = 0x1000000
FLAG_DYNAMIC_ONLY = 0x8000000


@dataclass
class ProbeCloud:
    probes: list        # (position (x, y, z), u32 flags, 16 floats: SH c0..c3)
    tetra_dets: list    # m_shTetraDets
    tetras: list        # 4 probe indices each
    cell_tetras: list   # concatenated per-cell tetrahedron lists
    grid: tuple         # (cells x, cells y, (min x, min y), (max x, max y))
    cell_counts: list   # cells x * cells y, row-major in Y


@dataclass
class Light:
    version: int
    type: int
    flags: int
    color: int          # R, G, B, A bytes (little-endian u32)
    multiplier: float
    b91: int
    normal_att: float
    fields: dict = field(default_factory=dict)
    probe_cloud: ProbeCloud = None

    @property
    def rgb(self):
        return tuple((self.color >> s & 0xFF) / 255 for s in (0, 8, 16))

    @property
    def live(self):
        """The light component's activation test (0x759340 / 0x507140)."""
        if not self.flags & FLAG_ENABLED:
            return False
        return self.type == 12 or (not self.flags & FLAG_BAKE_ONLY and self.b91 != 1)


def _vec3(r):
    return tuple(r.floats(3))


def _probe_cloud(r, version):
    if version < 9:
        raise ResourceError(f"probe cloud version {version} not supported")
    probes = []
    for _ in range(r.u32()):
        pos = _vec3(r)
        probes.append((pos, r.u32(), r.floats(16)))
    count = r.u32()
    dets = r.floats(count)
    tetras = [r.u16s(4) for _ in range(count)]
    cell_tetras = r.u16s(r.u32())
    gx, gy = r.u16(), r.u16()
    gmin, gmax = tuple(r.floats(2)), tuple(r.floats(2))
    counts = r.u16s(gx * gy)
    return ProbeCloud(probes, list(dets), tetras, list(cell_tetras), (gx, gy, gmin, gmax), list(counts))


def parse(data):
    res = Resource(data)
    if res.tag != "LIG":
        raise ResourceError(f"not a light: {res.tag}")
    r = Reader(res.data)
    if r.u32() != 0xC0DEC0DE:
        raise ResourceError("light without 0xC0DEC0DE header")
    if r.u16() == 3:
        r.skip(2)
    r.skip(4 + 2 + 2 + 4)

    marker = r.u32()
    if marker >> 24 != 0x56:
        raise ResourceError("unversioned light not supported")
    version, t = marker & 0xFFFFF, r.u8()
    if version != 35:
        raise ResourceError(f"light version {version} not supported")
    b91, _mask = r.u8(), r.u8()
    flags, color, mul = r.u32(), r.u32(), r.f32()
    r.skip(3)
    normal_att, shadow_lod, _render_mask, _vp = r.f32(), r.f32(), r.u32(), r.u32()
    f = {"shadow_lod_dist": shadow_lod}
    if flags & 0x400000:
        f["vsm"] = tuple(r.floats(2))
    f["textures"] = (r.u32(), r.u32())

    if t in (0, 3):
        f["near"], f["far"] = r.floats(2)
    elif t == 4:
        f["near"], f["far"], f["little_alpha"], f["big_alpha"] = r.floats(4)
        f["shaft"] = r.floats(3)
    elif t == 5:
        f["box_near"], f["box_far"] = _vec3(r), _vec3(r)
        f["shaft"] = r.floats(3)
    elif t in (6, 7, 8):
        if t == 6:
            f["box_near"], f["box_far"] = _vec3(r), _vec3(r)
        if t == 7:
            f["near"], f["far"] = r.floats(2)
        # 0x507160, in file order (type data offsets in brackets; see EnvData in light.h)
        f["env_texture"] = r.u32()               # [+0x28] cubemap .tex, 0: captured at run time
        f["env_twist"] = r.f32()                 # [+0x00]
        f["offset_rendering"] = _vec3(r)         # [+0x14] the capture position's offset
        f["env_cull_distance"] = r.f32()         # [+0x20] the capture's object distance
        f["env_background"] = r.u32()            # [+0x24] the capture's background colour
        f["env_filter"], f["env_contrast"], f["env_contrast_pivot"], f["env_saturation"] = r.floats(4)  # [+0x04..+0x10]
    elif t == 9:
        r.skip(8 + 4 + 24 + 4 + 64)
    elif t == 10:
        f["params"] = r.floats(7)

    if flags & FLAG_CAST_SHADOWS:
        f["shadow_params"] = r.floats(2)

    iv = r.u32()
    if iv > 2:
        r.u32()
    r.skip(20)
    if iv > 7:
        r.u32()
    r.skip(16 * r.u32())
    cloud = None
    if iv:
        r.u32()
        f["box_half_size"] = _vec3(r)
        if t == 12:
            if iv > 9:
                r.u8()
            if iv > 3:
                cloud = _probe_cloud(r, iv)
        r.skip(12)
    if r.remaining:
        raise ResourceError(f"{r.remaining} bytes left after the light")
    return Light(version, t, flags, color, mul, b91, normal_att, f, cloud)
