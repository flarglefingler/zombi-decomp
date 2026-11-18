"""Textures: .tex (tag TEX_, v19) describes a texture, .tdt (tag TDT_) holds its pixels.

.tex loader: 0x54F420 -> 0x54E8E0 (+ 0x54E730 for the image description). Its fields:
  u32 flags, u8, u8, u16 width, u16 height, u8 format, u8, 2 skipped bytes, u8, u8,
  u32 optional key (callback 0x54EFF0), u32, u16, ... , m_colorScaleAndOffset[0..1],
  u32 .tdt key (streamed in later).
The .tdt key is also in the .tex reference table, which is what tex_tdt_key() uses.

.tdt layout, as the exe reads it (FUN_0054ECD0; docs/formats/material.md):
  u32 version (2), u8 format, u8 mip count, u8 flags (0x1 six faces in version 1, 0x8 one-block path;
  0 on PC), u8 (unused), 1 skipped byte (the format again), u8 face count (1, or 6 for a cube map),
  then for each face and level: u16 width, u16 height, pixels (the first level's prefix included).

Format codes go through 0x5BAA60 (internal -> Direct3D 9 format). 31 and 32 depend on the
GPU: DXT1/DXT5 by default, ATI1/ATI2 (BC4/BC5) when the device supports them (0x5A09C8).
"""

from dataclasses import dataclass

from .resource import Resource, ResourceError

# code: (name, bytes per 4x4 block or None, bytes per pixel or None, (Pillow mode, decoder, arg))
# 31/32 are decoded as BC4/BC5, what the engine uploads on GPUs that support ATI1/ATI2.
FORMATS = {
    0: ("A8R8G8B8", None, 4, ("RGBA", "raw", "BGRA")),
    9: ("DXT1", 8, None, ("RGBA", "bcn", 1)),
    10: ("DXT3", 16, None, ("RGBA", "bcn", 2)),
    11: ("DXT5", 16, None, ("RGBA", "bcn", 3)),
    18: ("L8", None, 1, ("L", "raw", "L")),
    19: ("A8L8", None, 2, ("LA", "raw", "LA")),
    31: ("BC4 (ATI1)", 8, None, ("L", "bcn", 4)),
    32: ("BC5 (ATI2)", 16, None, ("RGB", "bcn", 5)),
}


@dataclass
class Level:
    width: int
    height: int
    data: bytes


@dataclass
class Tdt:
    format: int
    kind: int
    levels: list

    @property
    def format_name(self):
        return FORMATS.get(self.format, (f"unknown {self.format}",))[0]

    def has_alpha(self):
        return self.format in (0, 10, 11, 19)


def level_size(fmt, w, h):
    name, block, bpp, _ = FORMATS[fmt]
    if block:
        return max(1, (w + 3) // 4) * max(1, (h + 3) // 4) * block
    return w * h * bpp


def parse_tdt(data):
    res = Resource(data)
    if res.tag != "TDT_":
        raise ResourceError(f"not texture data: tag {res.tag!r}")
    d = res.data
    two, fmt, n_mips, _zero, fmt2, kind, w, h = (
        int.from_bytes(d[0:4], "little"), d[4], d[5], d[6:8], d[8], d[9],
        int.from_bytes(d[10:12], "little"), int.from_bytes(d[12:14], "little"))
    if fmt not in FORMATS:
        raise ResourceError(f"texture format {fmt} not supported")
    if kind != 1:
        raise ResourceError(f"texture kind {kind} not supported (only 1 = 2D)")
    pos = 14
    levels = []
    for i in range(n_mips):
        if i:
            w = int.from_bytes(d[pos : pos + 2], "little")
            h = int.from_bytes(d[pos + 2 : pos + 4], "little")
            pos += 4
        size = level_size(fmt, w, h)
        levels.append(Level(w, h, bytes(d[pos : pos + size])))
        pos += size
    if pos != len(d):
        raise ResourceError(f"{len(d) - pos} bytes left after {n_mips} levels")
    return Tdt(fmt, kind, levels)


def to_image(tdt, max_size=None):
    """Decode the largest level no bigger than max_size to a Pillow image."""
    from PIL import Image

    level = tdt.levels[0]
    if max_size:
        for candidate in tdt.levels:
            level = candidate
            if max(candidate.width, candidate.height) <= max_size:
                break
    mode, decoder, arg = FORMATS[tdt.format][3]
    return Image.frombytes(mode, (level.width, level.height), level.data, decoder, arg)


def tex_tdt_key(tex_data, lib):
    """The .tdt a .tex points at, from its reference table."""
    for ref in Resource(tex_data).refs:
        hits = lib.locate(ref.key)
        if hits and hits[0][1].name.lower().endswith(".tdt"):
            return ref.key
    return None
