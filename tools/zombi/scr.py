"""LyN SCR rule lists (.eru), as read by ZOMBI.exe 0x6F10D0 / 0x6F1AE0.

The bytecode is kept in its shipped 32-bit form.  The exe expands each word to
64 bits with 0x6EDD90 before evaluating it; expansion is a separate concern.
"""

from dataclasses import dataclass
import struct

from .resource import Resource, ResourceError


class Reader:
    def __init__(self, data: bytes):
        self.data = data
        self.pos = 0

    def take(self, n: int) -> bytes:
        if n > self.remaining():
            raise ResourceError("SCR resource ends inside a field")
        data = self.data[self.pos:self.pos + n]
        self.pos += n
        return data

    def readU16(self) -> int:
        return struct.unpack("<H", self.take(2))[0]

    def readU32(self) -> int:
        return struct.unpack("<I", self.take(4))[0]

    def readFixedString(self, n: int) -> str:
        return self.take(n).split(b"\0", 1)[0].decode("latin1")

    def readString(self) -> str:
        return self.readFixedString(self.readU32())

    def skip(self, n: int) -> None:
        self.take(n)

    def remaining(self) -> int:
        return len(self.data) - self.pos


@dataclass(frozen=True)
class Variable:
    index: int
    type: int
    dynamic_type: int
    dynamic_size: int
    position: int
    size: int
    dimensions: tuple[int, int, int]
    flags: int
    name: str
    fields: tuple["Variable", ...]


@dataclass(frozen=True)
class Variables:
    first_position: int
    version: int
    entries: tuple[Variable, ...]
    buffer_size: int
    initial: bytes


@dataclass(frozen=True)
class Rule:
    name: str
    flags: int
    group: int
    rank: int
    variables: Variables
    inputs: tuple[int, ...]
    outputs: tuple[int, ...]
    execution: tuple[int, ...]
    section_apply: int


@dataclass(frozen=True)
class RuleList:
    version: int
    rules: tuple[Rule, ...]
    group_flags: tuple[int, ...]
    source_key: int


@dataclass(frozen=True)
class Model:
    variables: Variables
    init_functions: tuple[int, ...]
    rule_lists: tuple[int, ...]
    libraries: tuple[int, ...]
    functions: tuple[int, ...]


@dataclass(frozen=True)
class Instance:
    model_key: int
    variables: Variables
    flags: int


@dataclass(frozen=True)
class Procedure:
    name: str
    variables: Variables
    flags: int
    return_type: int
    nodes: tuple[int, ...]


@dataclass(frozen=True)
class ProcedureList:
    variables: Variables
    procedures: tuple[Procedure, ...]
    source_key: int


@dataclass(frozen=True)
class ScriptFunction:
    name: str
    flags: int
    variables: Variables
    nodes: tuple[int, ...]
    source_key: int


def _words(reader: Reader, count: int) -> tuple[int, ...]:
    if count > reader.remaining() // 4:
        raise ResourceError("SCR node array exceeds the resource")
    return struct.unpack("<" + str(count) + "I", reader.take(count * 4)) if count else ()


def read_variables(reader: Reader, forced_count: int | None = None) -> Variables:
    """0x6F1AE0; nested field lists share the same serialization."""
    count = reader.readU32() if forced_count is None else forced_count
    first = 0
    version = 0
    if count in (0xC0DEC0DE, 0xC0DEC0DF):
        marker = count
        first = reader.readU32()
        count = reader.readU32()
        if marker == 0xC0DEC0DF:
            version = reader.readU32()
    if count == 0xFFFFFFFF:
        count = 0
    if count > 100000:
        raise ResourceError("SCR variable count is unreasonable")
    entries = []
    for _ in range(count):
        index = reader.readU32()
        type_ = reader.readU32()
        dynamic_type = reader.readU32() if version else 0x10000
        dynamic_size = reader.readU32() if version > 1 else 0
        position, size = reader.readU32(), reader.readU32()
        dimensions = (reader.readU32(), reader.readU32(), reader.readU32())
        lengths = tuple(reader.readU32() for _ in range(4))
        flags = reader.readU16()
        reader.skip(2)  # two byte-sized fields in the 0x30-byte descriptor
        reader.readU32()  # serialized pt_Fields, replaced by a nested list below
        name = reader.readFixedString(lengths[0])
        for n in lengths[1:]:
            reader.skip(n)
        fields = ()
        if type_ == 0x2F0000 or (version > 1 and type_ == 0x4D0000):
            nested = reader.readU32()
            if nested != 0xABCD6666:
                fields = read_variables(reader, nested).entries
        entries.append(Variable(index, type_, dynamic_type, dynamic_size,
                                position, size, dimensions, flags, name, fields))
    buffer_size = reader.readU32()
    has_initial = reader.readU32()
    initial = bytes(reader.take(buffer_size)) if has_initial else b""
    return Variables(first, version, tuple(entries), buffer_size, initial)


def read_rule_list(resource: Resource) -> RuleList:
    """0x6F10D0.  Rule nodes and their equally sized debug streams are separate."""
    if resource.tag != "ERU_":
        raise ResourceError(f"expected ERU_, got {resource.tag}")
    reader = Reader(resource.data)
    first = reader.readU16()
    if first == 0xC0DE:
        version = reader.readU16()
        count = reader.readU16()
    else:
        version, count = 0, first
    # Two shipped pause resources contain only four zero bytes.  They are
    # intentionally empty rule lists (no internal 0xC0DE version header).
    if version == 0 and count == 0 and reader.remaining() == 2:
        reader.readU16()
        return RuleList(0, (), (), 0)
    if count > 10000:
        raise ResourceError("SCR rule count is unreasonable")
    rules = []
    for _ in range(count):
        if version > 2:
            flags, group, rank = reader.readU16(), reader.readU16(), reader.readU16()
        else:
            flags, group, rank = 0, 0xFFFF, 0
        variables = read_variables(reader)
        name = reader.readString()
        if version < 3:
            flags = reader.readU16()
            if version:
                group, rank = reader.readU16(), reader.readU16()
        sections = []
        for _section in range(3):
            n = reader.readU32()
            nodes = _words(reader, n)
            _words(reader, n)  # debug nodes, read after the compiled ones (0x6F10D0)
            sections.append(nodes)
        section_apply = reader.readU16() if version > 1 else 0
        rules.append(Rule(name, flags, group, rank, variables, *sections, section_apply))
    group_count = reader.readU32() if version else 0
    group_flags = tuple(reader.readU32() for _ in range(group_count))
    source_key = reader.readU32()
    if reader.remaining():
        raise ResourceError(f"SCR rule list has {reader.remaining()} unparsed bytes")
    return RuleList(version, tuple(rules), group_flags, source_key)


def read_model(resource: Resource) -> Model:
    """0x6F0210: variables, five init-function slots, masks and typed refs."""
    if resource.tag != "MDL_":
        raise ResourceError(f"expected MDL_, got {resource.tag}")
    reader = Reader(resource.data)
    reader.readU32()  # parent model reference, zero in shipped SCR models
    variables = read_variables(reader)
    n = reader.readU32()
    if n > 16:
        raise ResourceError("SCR model init-function count exceeds its 16 slots")
    init_offset = reader.pos
    stored_init = _words(reader, n)
    init_functions = tuple(next((ref.key for ref in resource.refs
                                 if ref.role == init_offset + i * 4 and not ref.resolved_by_loader), key)
                           for i, key in enumerate(stored_init))
    if reader.remaining() not in (0, 0x200):
        raise ResourceError(f"SCR model has {reader.remaining()} unexpected bytes after init functions")
    reader.skip(reader.remaining())  # 0x6F0210's pair of 0x80-byte masks, two banks
    return Model(variables, init_functions,
                 tuple(r.key for r in resource.refs if r.role == 0xFFFFFFFD),
                 tuple(r.key for r in resource.refs if r.role == 0xFFFFFFFE),
                 tuple(r.key for r in resource.refs if r.role == 0xFFFFFFFF))


def read_instance(resource: Resource) -> Instance:
    """Shipped v4 SCR modifier instance: model ref and its variable overrides."""
    if resource.tag != "SCR":
        raise ResourceError(f"expected SCR, got {resource.tag}")
    reader = Reader(resource.data)
    if reader.readU32() != 0xC0DEC0DE or reader.readU16() != 4:
        raise ResourceError("unsupported SCR instance header")
    flags = reader.readU16()
    reader.skip(10)  # the v4 instance's zero/identity header fields
    model_key = resource.refs[0].key if resource.refs else 0
    reader.readU32()  # model reference stored at data offset 0x12
    variables = read_variables(reader)
    if reader.remaining() != 4:
        raise ResourceError(f"SCR instance has {reader.remaining()} unexpected tail bytes")
    reader.readU32()
    return Instance(model_key, variables, flags)


def read_procedure_list(resource: Resource) -> ProcedureList:
    """0x6F0D20, shared .efg procedures and level-specific .efl procedures."""
    if resource.tag not in ("EFG_", "EFL_"):
        raise ResourceError(f"expected EFG_/EFL_, got {resource.tag}")
    reader = Reader(resource.data)
    variables = read_variables(reader)
    count = reader.readU16()
    procedures = []
    for _ in range(count):
        local = read_variables(reader)
        name = reader.readString()
        flags = reader.readU16()
        return_type = reader.readU32()
        n = reader.readU32()
        nodes = _words(reader, n)
        _words(reader, n)
        procedures.append(Procedure(name, local, flags, return_type, nodes))
    source_key = reader.readU32()
    if reader.remaining():
        raise ResourceError(f"SCR procedure list has {reader.remaining()} unparsed bytes")
    return ProcedureList(variables, tuple(procedures), source_key)


def read_script_function(resource: Resource) -> ScriptFunction:
    """0x6EFC40, a model's init/loop function (.efc)."""
    if resource.tag != "EFC_":
        raise ResourceError(f"expected EFC_, got {resource.tag}")
    reader = Reader(resource.data)
    marker = reader.readU32()
    if marker != 0xC0DEC0DE or reader.readU32() != 1:
        raise ResourceError("unsupported SCR function version")
    flags = reader.readU32()
    name = reader.readString()
    reader.skip(8)
    variables = read_variables(reader)
    n = reader.readU32()
    nodes = _words(reader, n)
    source_key = reader.readU32()
    _words(reader, n)
    if reader.remaining():
        raise ResourceError(f"SCR function has {reader.remaining()} unparsed bytes")
    return ScriptFunction(name, flags, variables, nodes, source_key)
