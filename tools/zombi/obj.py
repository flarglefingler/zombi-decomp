""".obj (tag OBJ_): a game object, version 12 on PC.

Field order and names follow the engine's loader, zd_OBJ_Load (0x6E9850). The names are
the labels the engine passes to its serializer. Only the version 12 path is implemented,
because that's the only version shipped.

An object is a container of components. Each reference in the resource's reference table
becomes one component, with the reference's role picking the component class
(3 = visual .vii, 9 = light .lig, 20 = collision .coi, 68 = .mtn, 69 = AI .ai, ...).
"""

from dataclasses import dataclass, field

from .resource import Reader, Ref, Resource, ResourceError

SUPPORTED_VERSION = 12


@dataclass
class Transform:
    """The engine's 0x90-byte transform block, stored in files exactly as in memory."""

    transform: tuple  # 4x4, row-major ("_data.getTransform()")
    rotation: tuple   # 4x4, row-major ("_data.getRotation()")
    translation: tuple  # x, y, z ("_data.getTranslation()")
    flags: int        # u32 at +0x8C

    @classmethod
    def read(cls, r):
        return cls(r.floats(16), r.floats(16), r.floats(3), r.u32())


@dataclass
class Obj:
    version: int
    control_flags: int        # mu32_ControlFlags   -> obj+0x14
    custom_bits_init: int     # mu32_CustomBitsInit -> obj+0x1C
    special_flags: int        # mu32_SpecialFlags
    special_object: int       # mu8_SpecialObject
    dynamic_state: int        # mu8_DynamicState    -> obj+0x4D
    secto_mask: int           # mu8_SectoMask       -> obj+0x4E
    secto_exceptions: tuple   # mpi16_SectoExceptionTab (count: mu8_SectoExceptionNbr)
    list_flag_init: int       # m_ListFlagInit      -> obj+0x50
    prefab_group: int         # mh_Prefab_Grp
    prefab_original: int      # mh_Prefab_OriginalObj
    layer_id: int             # mu32_LayerID
    apply_prio: int           # mu8_ApplyPrio       -> obj+0x24
    apply_always_prio: int    # mu8_ApplyAlwaysPrio -> obj+0x25
    color_trace: int          # mu32_ColorTrace
    num_trace: int            # mu32_NumTrace
    size_trace: float         # mf32_SizeTrace
    navmesh_layer_mask: int   # mu8_generateNavmeshLayerMask
    secto: tuple              # mau16_Secto (8 x u16) -> obj+0x3C
    legacy_block: bytes       # 0x40 bytes read and discarded before the transform
    transform: Transform
    father_key: int           # m_ref.m_key, when the object has a parent ("c" != 0)
    hierarchy_flags: int      # mpt_Hierarchy->u32_Flags
    component_count: int      # u32_Nb
    refs: list = field(default_factory=list)

    @property
    def position(self):
        return self.transform.translation


def parse(data):
    res = Resource(data)
    if res.tag != "OBJ_":
        raise ResourceError(f"not an object: tag {res.tag!r}")
    if res.version != SUPPORTED_VERSION:
        raise ResourceError(f"object version {res.version} not supported (only {SUPPORTED_VERSION})")

    r = Reader(res.data)
    control_flags = r.u32()
    custom_bits_init = r.u32()
    special_flags = r.u32()
    special_object = r.u8()
    dynamic_state = r.u8()
    secto_mask = r.u8()
    n_exceptions = r.u8()
    secto_exceptions = r.u16s(n_exceptions) if n_exceptions else ()
    list_flag_init = r.u16()
    prefab_group = r.u32()
    prefab_original = r.u32()
    layer_id = r.u32()
    apply_prio = r.u8()
    apply_always_prio = r.u8()
    color_trace = r.u32()
    num_trace = r.u32()
    size_trace = r.f32()
    navmesh_layer_mask = r.u8()
    secto = r.u16s(8)
    legacy_block = bytes(r.data[r.pos : r.pos + 0x40])
    r.skip(0x40)
    transform = Transform.read(r)
    father_key = hierarchy_flags = 0
    if r.u32():
        father_key = r.u32()
        hierarchy_flags = r.u32()
    component_count = r.u32()

    if r.remaining:
        raise ResourceError(f"{r.remaining} unparsed bytes at end of object data")

    return Obj(
        res.version, control_flags, custom_bits_init, special_flags, special_object,
        dynamic_state, secto_mask, tuple(secto_exceptions), list_flag_init, prefab_group,
        prefab_original, layer_id, apply_prio, apply_always_prio, color_trace, num_trace,
        size_trace, navmesh_layer_mask, tuple(secto), legacy_block, transform, father_key,
        hierarchy_flags, component_count, res.refs,
    )
