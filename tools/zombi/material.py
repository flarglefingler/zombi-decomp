"""Materials: .mat (tag MAT_) lists .mta materials; a mesh element picks one by its index.

.mat loader (0x54B4B0 -> 0x54B2B0), version 4:
  u16 flags, u16 0xFFFF, u16 version, u16 count, u32 .mta key[count]

.mta loader (0x54D0A0 -> 0x54CAF0), inner version 6:
  u32 version, u16, u32 (1.0f), u32, u32, u32, u16 layer count, then per layer:
    char[0x40] class name  (K3D_material_<name>, looked up in a class registry)
    u32, u32, string (u32 length + bytes), u32 key (sub-material, loaded as .mat), u32
    class data, read by the class's virtual Load (vtable +100)

Texture slots follow the class's shader samplers (e.g. Shaders/rabbids/basic.fx):
  slot 0 samp_DiffuseMap, 1 samp_NormalMap, 2 samp_UV1ParamsMap, ...

Class data parsed so far: BasicRabbids (0x500400), SplashRabbids (0x5028F0) and
CrackDirt (0x4F0530), 97% of all materials. Other classes return no texture slots.
For every class, texture_slots[0] is the diffuse.

Alpha handling comes from each class's shader-key builder:
  BasicRabbids  (0x4FFDC0): flags & 0x40 -> USE_ALPHATEST (+ DXT1_ALPHATEST for DXT1 diffuse);
                transparency field (+0x58, the u32 after the slots) != 0 -> forward pass with
                USE_ALPHABLEND, otherwise the opaque G-buffer pass.
  SplashRabbids (0x501F4E): USE_ALPHABLEND always; flags & 0x40 -> USE_ALPHATEST (0x503250).
  CrackDirt: blended decal (crackDirt.fx).
"""

from dataclasses import dataclass, field

from .resource import Reader, Resource, ResourceError


def parse_mat(data):
    res = Resource(data)
    if res.tag != "MAT_":
        raise ResourceError(f"not a material list: tag {res.tag!r}")
    r = Reader(res.data)
    _flags, marker, version, count = r.u16(), r.u16(), r.u16(), r.u16()
    if marker != 0xFFFF or version < 4:
        raise ResourceError(f"material list version {version} not supported")
    return [r.u32() for _ in range(count)]


@dataclass
class Layer:
    class_name: str
    name: str
    sub_material_key: int
    class_version: int = 0
    class_flags: int = 0
    texture_slots: list = field(default_factory=list)  # texture key per slot (0 = empty)
    alpha_mode: str = "OPAQUE"  # OPAQUE, MASK (alpha test) or BLEND
    constants: dict = field(default_factory=dict)  # class constants, where decoded


def _read_string(r):
    n = r.u32()
    raw = bytes(r.data[r.pos : r.pos + n])
    r.skip(n)
    return raw.split(b"\0")[0].decode("latin1")


def _slots_basic_rabbids(r):
    version, flags = r.u32(), r.u32()
    slots, slot_params = [], []
    for _ in range(5 if version >= 3 else 4):
        key = r.u32()
        color = r.floats(4)
        intensity = r.f32() if version >= 6 else 1.0
        enabled = r.u32()
        slots.append(key)
        slot_params.append({"color": color, "intensity": intensity, "enabled": enabled})
    transparency = r.u32() if version != 0 else 0
    if transparency:
        alpha = "BLEND"
    elif flags & 0x40:
        alpha = "MASK"
    else:
        alpha = "OPAQUE"
    if version < 17:
        raise ResourceError(f"BasicRabbids version {version} not supported")
    # Constants (defaults from the constructor, 0x4FFBB0). Every shipped material ends here.
    rgbao_mode = r.u32()                       # +0x5C: slot 3 as 1 USE_AO, 2 USE_SELFILLUM, 3 both
    f0 = r.floats(4)                           # +0xF0: rim mul, rim power, tweening, spec cube intensity * 4
    r.skip(20)                                 # +0x100 object (0x515A90)
    r.floats(4)                                # +0x104, not a shader constant
    threshold = r.f32() if version > 0x12 else 0.5  # f4_AlphaThreshold.x
    s0 = slot_params[0]
    constants = {
        "slot_params": slot_params,
        "rgbao_mode": rgbao_mode,
        "diffuse_multiplier": tuple(c * s0["intensity"] for c in s0["color"]),  # f4_Diffuse1Multiplier
        "rim_params": (f0[1], f0[0], f0[2], f0[3] * 0.25),                       # f4_RimParams
        "alpha_threshold": threshold,
    }
    return version, flags, slots, alpha, constants


def _slots_splash_rabbids(r):
    version, flags = r.u32(), r.u32()
    count = 2 if version < 7 else 3 if version < 13 else 5
    slots = []
    for _ in range(count):
        key = r.u32()
        r.skip(20)
        slots.append(key)
    return version, flags, slots, "BLEND", {}


def _slots_crack_dirt(r):
    """CrackDirt (0x4F0530), version >= 7. Texture keys at class-data offsets 8/36/44/88
    (members +0xF0/+0x10C/+0x128/+0x144). Returned as [diffuse, mask, specular (_ENC),
    bump (_NM)], the samplers the draw setup (0x4EFF50) binds them to. crackDirt.fx is a
    G-buffer decal blended by texture alpha x vertex alpha x f4_Alpha.w, so it's always
    BLEND. The full layout is in docs/formats/material.md (the engine reads all of it)."""
    version = r.u32()
    if version < 7:
        return version, 0, [], "BLEND", {}
    flags = r.u32()
    key_a = r.u32()
    r.skip(24)
    key_b = r.u32()
    r.skip(4)
    key_c = r.u32()
    r.skip(24 + 16)
    key_d = r.u32()
    return version, flags, [key_a, key_b, key_c, key_d], "BLEND", {}


CLASS_SLOT_READERS = {
    "BasicRabbids": _slots_basic_rabbids,
    "SplashRabbids": _slots_splash_rabbids,
    "CrackDirt": _slots_crack_dirt,
}


def parse_mta(data):
    """Returns the layers. Only the first layer is complete unless every earlier layer's
    class data is understood, since class data has no length prefix."""
    res = Resource(data)
    if res.tag != "MTA":
        raise ResourceError(f"not a material: tag {res.tag!r}")
    r = Reader(res.data)
    version = r.u32()
    if version != 6:
        raise ResourceError(f"material version {version} not supported (only 6)")
    r.u16()
    r.skip(4 * 4)
    n_layers = r.u16()
    layers = []
    for _ in range(n_layers):
        class_name = bytes(r.data[r.pos : r.pos + 0x40]).split(b"\0")[0].decode("latin1")
        r.skip(0x40)
        r.skip(8)
        name = _read_string(r)
        sub_key = r.u32()
        r.skip(4)
        layer = Layer(class_name, name, sub_key)
        layers.append(layer)
        reader = CLASS_SLOT_READERS.get(class_name)
        if reader is None:
            break  # unknown class data length: can't find the next layer
        (layer.class_version, layer.class_flags, layer.texture_slots, layer.alpha_mode,
         layer.constants) = reader(r)
        if class_name != "BasicRabbids":
            break  # the other readers don't consume the whole class data yet
    return layers


def diffuse_texture_key(mta_data):
    """(diffuse texture key or None, alpha mode) of the base layer."""
    layers = parse_mta(mta_data)
    if layers and layers[0].texture_slots:
        return layers[0].texture_slots[0] or None, layers[0].alpha_mode
    return None, "OPAQUE"
