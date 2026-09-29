"""The container every LyN resource file uses: header, data section, reference table.

  0x00 u32 size of section 1 (data)
  0x04 u32 size of section 1 (again)
  0x08 u32 size of section 2 (reference table)
  0x0C u32 2
  0x10 u32 0
  0x14 char[4] type tag, e.g. "OBJ_" (see data/resource_types.json)
  0x18 u32 format version
  0x1C u32 0
  0x20 section 1
  ...  section 2: 12-byte entries {u32 key, u32 flags, u32 role}

In the engine, zd_FileHeader_Read (0x4690D0) reads this header and zd_RES_CheckHeader
(0x4696A0) validates the tag and version.

Reference flags:
  0x10000000  never resolved by the generic loader; the key usually isn't in any archive
Reference role: a class ID looked up in the engine's class registry. For objects it picks
which component the reference becomes (visual, motion, light, ...).
"""

import struct
from dataclasses import dataclass

HEADER_SIZE = 0x20
REF_UNRESOLVED = 0x10000000


class ResourceError(Exception):
    pass


@dataclass(frozen=True)
class Ref:
    key: int
    flags: int
    role: int

    @property
    def resolved_by_loader(self):
        return not self.flags & REF_UNRESOLVED


class Resource:
    def __init__(self, data):
        if len(data) < HEADER_SIZE:
            raise ResourceError("file shorter than resource header")
        size1, size1b, size2, _two, _zero = struct.unpack_from("<5I", data, 0)
        self.tag = data[0x14:0x18].rstrip(b"\0").decode("latin1")
        self.version = struct.unpack_from("<I", data, 0x18)[0]
        if size1 != size1b or HEADER_SIZE + size1 + size2 != len(data) or size2 % 12:
            raise ResourceError(f"{self.tag}: inconsistent sizes {size1:#x}/{size1b:#x}/{size2:#x} for {len(data):#x} bytes")
        self.data = data[HEADER_SIZE : HEADER_SIZE + size1]
        refs = data[HEADER_SIZE + size1 :]
        self.refs = [Ref(*struct.unpack_from("<III", refs, i)) for i in range(0, size2, 12)]


class Reader:
    """Sequential little-endian reader over a data section."""

    def __init__(self, data):
        self.data = data
        self.pos = 0

    def _take(self, fmt):
        value = struct.unpack_from("<" + fmt, self.data, self.pos)
        self.pos += struct.calcsize("<" + fmt)
        return value

    def u8(self):
        return self._take("B")[0]

    def u16(self):
        return self._take("H")[0]

    def u32(self):
        return self._take("I")[0]

    def f32(self):
        return self._take("f")[0]

    def floats(self, n):
        return self._take(f"{n}f")

    def u16s(self, n):
        return self._take(f"{n}H")

    def skip(self, n):
        self.pos += n

    @property
    def remaining(self):
        return len(self.data) - self.pos
