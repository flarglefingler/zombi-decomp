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

Class data parsed so far: BasicRabbids (0x500400), SplashRabbids (0x5028F0, in full) and
CrackDirt (0x4F0530), 97% of all materials. Other classes return no texture slots.
For every class, texture_slots[0] is the diffuse.

Alpha handling comes from each class's shader-key builder:
  BasicRabbids  (0x4FFDC0): flags & 0x40 -> USE_ALPHATEST (+ DXT1_ALPHATEST for DXT1 diffuse);
                transparency field (+0x58, the u32 after the slots) != 0 -> forward pass with
                USE_ALPHABLEND, otherwise the opaque G-buffer pass.
  SplashRabbids (0x5017C0): blend mode (+0x60) 0 -> the G-buffer pass (tech_GBuffer), 1..4 ->
                forward with USE_ALPHABLEND; flags & 0x40 -> USE_ALPHATEST (0x503250).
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


UV_MODIFIER_TYPES = {
    "K3D_UVModifier_Translation": 1, "K3D_UVModifier_Scale": 2, "K3D_UVModifier_Rotation": 3,
    "K3D_UVModifier_TileAnimation": 4, "K3D_UVModifier_Sinus": 5, "K3D_UVModifier_SinusRotation": 6,
    "K3D_UVModifier_SinusScale": 7,
}


def _uv_modifier(r, name):
    """One modifier's Load (vtable +0x1C): an 8-byte base (0x549B70), u32 version, then its data."""
    kind = UV_MODIFIER_TYPES.get(name)
    if kind is None:
        raise ResourceError(f"UV modifier {name} not decoded")
    r.skip(8)
    v = r.u32()
    m = {"type": kind, "version": v}
    if kind == 1:  # Translation (0x54A2D0): speed u, v; flags 1 animate u, 2 animate v
        m["speed"], m["flags"] = r.floats(2), r.u32()
    elif kind == 2:  # Scale (0x549D00): scale u, v; [v > 1] centre; [v > 2] flags (1 animate)
        m["scale"] = r.floats(2)
        if v > 1:
            m["center"] = r.floats(2)
        if v > 2:
            m["flags"] = r.u32()
    elif kind == 3:  # Rotation (0x549BF0): speed; [v > 1] centre; flags (1 animate)
        m["speed"] = r.f32()
        if v > 1:
            m["center"] = r.floats(2)
        m["flags"] = r.u32()
    elif kind == 4:  # TileAnimation (0x54A1F0): u16 columns, u16 rows, f32 rate (inverted in version 1)
        m["columns"], m["rows"], rate = r.u16(), r.u16(), r.f32()
        m["rate"] = 1.0 / rate if v == 1 else rate
    elif kind == 5:  # Sinus (0x54A0D0): amplitude u, frequency u, amplitude v, frequency v
        m["sinus"] = r.floats(4)
    elif kind == 6:  # SinusRotation (0x549E50): amplitude, frequency, centre u, v
        m["amplitude"], m["frequency"], m["center"] = r.f32(), r.f32(), r.floats(2)
    else:  # SinusScale (0x549F60), not shipped
        m["raw"] = r.floats(6)
    return m


def _uv_mapper(r):
    """UV mapper (0x4ED1E0): u32 version; if > 5: u8 type (1 planar), u8 axis, u8, u8 count, then
    per modifier a class name (u32 length + string; char[0x40] below version 7) and its data.
    K3D_UVModifier_TileAnimationFixedDT is skipped as 0x14 bytes."""
    version = r.u32()
    mapper = {"version": version, "modifiers": []}
    if version <= 5:
        return mapper
    mapper["type"], mapper["axis"], mapper["byte36"], count = r.u8(), r.u8(), r.u8(), r.u8()
    for _ in range(count):
        if version < 7:
            name = bytes(r.data[r.pos : r.pos + 0x40]).split(b"\0")[0].decode("latin1")
            r.skip(0x40)
        else:
            name = _read_string(r)
        if name == "K3D_UVModifier_TileAnimationFixedDT":
            r.skip(0x14)
            continue
        mapper["modifiers"].append(_uv_modifier(r, name))
    return mapper


def _slots_splash_rabbids(r):
    """SplashRabbids (0x5028F0), version 18 shipped; the full layout is in docs/formats/material.md.
    Every shipped layer reads exactly to its end."""
    version, flags = r.u32(), r.u32()
    if version < 0x11:
        flags |= 0xC
    count = 2 if version < 7 else 3 if version < 13 else 5
    slots, slot_params = [], []
    for _ in range(count):
        key, color, enabled = r.u32(), r.floats(4), r.u32()
        slots.append(key)
        slot_params.append({"color": color, "enabled": enabled})
    c = {"slot_params": slot_params}
    if version != 0:
        c["curves"] = [(r.u32(), r.f32()) for _ in range(4)]  # threshold, opacity, U speed, V speed
    c["blend_mode"] = r.u32()                                # +0x60
    if version > 0x11:
        c["sprite_lighting"] = r.u32()                       # +0x64
    if version > 1:
        c["period"] = r.f32()                                # +0x54
        r.skip(4)
    if version > 2:
        c["depth_factor"] = r.f32()                          # +0x128
    if version > 3:
        c["spec_intensity"], c["spec_power"], c["self_illum"] = r.floats(3)  # +0x114, +0x118, +0x124
    if version > 4:
        c["anim_speed"], c["anim_columns"] = r.floats(2)     # +0x134, +0x138
        if version > 10:
            c["anim_lines"] = r.f32()                        # +0x13C
    c["uv"] = [_uv_mapper(r) if version > 5 else {"modifiers": []}]
    if version > 8:
        c["cube_intensity"], c["cube_blur"] = r.floats(2)    # +0x11C, +0x120
    if version > 9:
        c["noise_intensity"], c["noise_scale"], c["noise_speed"] = r.floats(3), r.floats(3), r.floats(3)
    if version > 12:
        c["refraction_intensity"] = r.f32()                  # +0x2A0
        c["uv"] += [_uv_mapper(r), _uv_mapper(r)]
        if version > 13:
            c["only_refract"] = r.u32()                      # +0x2A4
        if version > 14:
            c["refraction_mask"] = r.u32()                   # +0x2A8
    if version > 11:
        c["uv2_details"] = r.u32()                           # +0x1BC
    if version > 15:
        c["near_fade"], c["angular_fade"] = r.floats(2)      # +0x12C, +0x130
    if c["blend_mode"] == 0:
        flags &= ~(0x4 | 0x8 | 0x200)
    # Blend mode 0 is tech_GBuffer (the opaque pass, alpha-tested with flag 0x40); 1..4 forward.
    if c["blend_mode"] != 0:
        alpha = "BLEND"
    else:
        alpha = "MASK" if flags & 0x40 else "OPAQUE"
    return version, flags, slots, alpha, c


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
        if class_name not in ("BasicRabbids", "SplashRabbids"):
            break  # the other readers don't consume the whole class data yet
    return layers


def diffuse_texture_key(mta_data):
    """(diffuse texture key or None, alpha mode) of the base layer."""
    layers = parse_mta(mta_data)
    if layers and layers[0].texture_slots:
        return layers[0].texture_slots[0] or None, layers[0].alpha_mode
    return None, "OPAQUE"
