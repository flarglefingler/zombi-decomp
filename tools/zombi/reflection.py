"""Reflection data (.reflx / .rflxi) as a node tree, with names (docs/formats/reflection.md).

The tree: "KUHC", u32 0, u32 root size (bit 31), u32 root count, then nodes
{u32 name hash, u8 type, u8 flags, u16 0x20, u32 size} (size bit 31: a container with
u32 child count; flags 0x10: an array, whose 13-byte header ends with its element count).
An ai::Trigger's m_fileBuffer holds one node tree in the same format without the header
(docs/gameplay/flow/scripts.md 2).

Names are hashes (the gamecode's 0x1000B040); `Names` reverses them with every printable
string of the DLL and the exe (and the "::" pieces of the class names). Field names the
binaries don't hold stay as hex.
"""

import re
import struct

TYPES_SIZE = {0x00: 1, 0x02: 1, 0x03: 2, 0x05: 4, 0x06: 4, 0x10: 4, 0x27: 4, 0x28: 4, 0x31: 4,
              0x30: 12, 0x48: 12, 0x35: 16}
KEY_TYPES = (0x27, 0x28, 0x31)


def name_hash(name):
    """The gamecode's name hash (0x1000B040)."""
    v = 0
    for c in name.encode("latin1", "replace"):
        if c >= 128:
            c -= 256
        x = ((v * 61) ^ ((c - 32) & 0xFFFFFFFFFFFFFFFF)) & 0xFFFFFFFFFFFFFFFF
        v = ((x >> 32) ^ (x & 0xFFFFFFFF)) & 0xFFFFFFFF
    return v


class Names:
    """Hash -> name, from the strings of the given binaries."""

    def __init__(self, *binaries):
        self.by_hash = {}
        for path in binaries:
            data = open(path, "rb").read()
            for m in re.finditer(rb"[\x20-\x7e]{3,}", data):
                s = m.group().decode("latin1")
                self._add(s)
                for part in re.split(r"[^A-Za-z0-9_:]+", s):
                    if len(part) >= 3:
                        self._add(part)

    def _add(self, s):
        cands = [s]
        if "::" in s:
            parts = s.split("::")
            for i in range(1, len(parts)):
                cands.append("::".join(parts[:i]))
                cands.append("::".join(parts[i:]))
        for c in cands:
            self.by_hash.setdefault(name_hash(c), c)

    def __call__(self, h):
        return self.by_hash.get(h, "%08X" % h)


class Node:
    __slots__ = ("hash", "type", "flags", "value", "raw", "children", "count", "off")

    def __init__(self, h, t, f, off):
        self.hash, self.type, self.flags, self.off = h, t, f, off
        self.value, self.raw, self.children, self.count = None, b"", [], 0

    @property
    def is_array(self):
        return bool(self.flags & 0x10)

    @property
    def is_base_class(self):
        return self.type == 0x20 and not self.flags & 0x14

    def get(self, name):
        """A field by name (or hash), searching the base classes too."""
        h = name_hash(name) if isinstance(name, str) else name
        for c in self.children:
            if c.hash == h:
                return c
        for c in self.children:
            if c.is_base_class:
                r = c.get(h)
                if r is not None:
                    return r
        return None

    def elements(self):
        """An array's packed elements (keys, ints, floats...)."""
        size = TYPES_SIZE.get(self.type)
        if not size:
            return []
        return [(decode(self.type, self.raw[i * size:(i + 1) * size]), self.off + i * size)
                for i in range(self.count)]


def decode(t, raw):
    if t in (0x00, 0x02):
        return raw[0] if raw else None
    if t == 0x03:
        return struct.unpack_from("<h", raw)[0]
    if t == 0x05:
        return struct.unpack_from("<i", raw)[0]
    if t in (0x06,) + KEY_TYPES:
        return struct.unpack_from("<I", raw)[0]
    if t == 0x10:
        return struct.unpack_from("<f", raw)[0]
    if t in (0x30, 0x48):
        return struct.unpack_from("<3f", raw)
    if t == 0x35:
        return struct.unpack_from("<4f", raw)
    if t in (0x33, 0x34):  # u32 length, then 8-bit or 16-bit characters
        n = struct.unpack_from("<I", raw)[0] if len(raw) >= 4 else 0
        if t == 0x33:
            return raw[4:4 + n].split(b"\0")[0].decode("latin1")
        return raw[4:4 + 2 * n].decode("utf-16le", "replace").split("\0")[0]
    return raw


def parse_node(d, p, base=0):
    """One node at p; offsets are recorded relative to the data section (+ base)."""
    h, t, f, _x, size = struct.unpack_from("<IBBHI", d, p)
    p += 12
    n = Node(h, t, f, base + p)
    if size & 0x80000000:
        count = struct.unpack_from("<I", d, p)[0]
        p += 4
        end = p + (size & 0x7FFFFFFF)
        q = p
        if f & 0x10:
            n.count = struct.unpack_from("<I", d, p + 9)[0]
            q = p + 13
            n.off = base + q
            if count == 0:
                n.raw = d[q:end]
                return n, end
        for _ in range(count):
            c, q = parse_node(d, q, base)
            n.children.append(c)
        return n, end
    n.raw = d[p:p + size]
    n.value = decode(t, n.raw)
    return n, p + size


def parse(data):
    """A .reflx / .rflxi data section: its root nodes."""
    if data[:4] != b"KUHC":
        raise ValueError("not a reflection tree")
    count = struct.unpack_from("<I", data, 12)[0]
    p, roots = 16, []
    for _ in range(count):
        n, p = parse_node(data, p)
        roots.append(n)
    return roots


def enum_value(node, field):
    """A data::EnumRef field's m_value."""
    e = node.get(field)
    r = e.get("data::EnumRef") if e is not None else None
    v = r.get("m_value") if r is not None else None
    return v.value if v is not None else None
