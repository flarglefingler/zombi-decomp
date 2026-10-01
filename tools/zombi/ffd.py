"""FIRe fonts (.ffd, tag FFD_): a Flash DefineFont3 tag body plus the glyphs' places in texture
atlases (docs/formats/fire.md, Fonts).

  u8 9, u8 0xC0, u8 3                    [I] the same in all 5 fonts
  u8 page count                          the atlas textures (1 for the Latin fonts, 3-4 Japanese)
  u16 glyph count
  u16 32, 32 bytes                       [I] a hash of the font
  u32 size, DefineFont3 body             a SWF DefineFont3 tag's payload (font id, flags, name,
                                         glyphs' shapes, code table, layout: ascent, descent,
                                         leading, advances, bounds, kerning); the exe parses it
                                         with its SWF font parser (0xAE1940 -> 0xAE4580, tag 0x4B)
  page count x hex string                each atlas page's .tex key, null-terminated
  glyph count x 27 bytes                 u16 code, u8 page, f32 u0, v0, u1, v1, s16 x, y, w, h
  u16 0

The pages are stored bottom-up (FIRe's shader samples at 1 - v). In the flipped page the glyph's
(u0, v0) is its top-left and (u1, v1) the opposite corner; a glyph the packer turned 90 degrees
has u1 < u0 (48 of FetteMitD's 251). (x, y) place the glyph's pixels from the pen at the line's
top and (w, h) is their size, at the size the pages were drawn at: FetteMitD's caps start at
y 13 and are 33 tall, so its baseline is at ~46 and, with its ascent of 934 / 1024, the em about
50-51 px [I: read off the data; the atlas part's loader isn't traced]. The DefineFont3 layout's
values are in 1/20 of the 1024 em.

  python -m zombi.ffd <file.ffd | key --data DIR> [--glyphs] [--atlas out.png [--tdt page.tdt]]

--atlas draws page 0 with every glyph's rectangle (green, red when turned); the page's texture
comes through the library with --data, or from --tdt.
"""

import struct
import sys
from dataclasses import dataclass, field

from .resource import Resource


@dataclass
class Glyph:
    code: int
    page: int
    uv: tuple  # u0, v0, u1, v1
    box: tuple  # x, y, w, h (atlas pixels)
    advance: int = 0  # DefineFont3 units (EM 1024 * 20)
    bounds: tuple = None  # DefineFont3 units: xmin, xmax, ymin, ymax

    @property
    def rotated(self):
        return self.uv[2] < self.uv[0]


@dataclass
class Font:
    font_id: int
    name: str
    flags: int
    language: int
    pages: list  # .tex keys
    glyphs: list
    ascent: int = 0
    descent: int = 0
    leading: int = 0
    kerning: list = field(default_factory=list)
    header: bytes = b""

    def glyph(self, code):
        for g in self.glyphs:
            if g.code == code:
                return g
        return None


def parse_define_font3(body):
    """The DefineFont3 payload (SWF 8): what the layout of a text needs."""
    fid, flags, lang, nlen = struct.unpack_from("<HBBB", body, 0)
    name = body[5:5 + nlen].decode("latin1")
    pos = 5 + nlen
    n = struct.unpack_from("<H", body, pos)[0]
    pos += 2
    wide_offsets = flags & 0x08
    if wide_offsets:
        offs = struct.unpack_from(f"<{n}I", body, pos)
        code_off = struct.unpack_from("<I", body, pos + 4 * n)[0]
    else:
        offs = struct.unpack_from(f"<{n}H", body, pos)
        code_off = struct.unpack_from("<H", body, pos + 2 * n)[0]
    table = pos  # offsets are from the offset table's start
    p = table + code_off
    wide_codes = flags & 0x04
    if wide_codes:
        codes = struct.unpack_from(f"<{n}H", body, p)
        p += 2 * n
    else:
        codes = tuple(body[p:p + n])
        p += n
    out = {"id": fid, "flags": flags, "language": lang, "name": name, "codes": codes}
    if flags & 0x80:  # HasLayout
        out["ascent"], out["descent"], out["leading"] = struct.unpack_from("<HHh", body, p)
        p += 6
        out["advances"] = struct.unpack_from(f"<{n}h", body, p)
        p += 2 * n
        bounds = []
        from .feu import Bits, read_rect
        b = Bits(body, p)
        for _ in range(n):
            bounds.append(read_rect(b))
            b.align()
        p = b.byte
        nk = struct.unpack_from("<H", body, p)[0]
        p += 2
        kern = []
        for _ in range(nk):
            if wide_codes:
                c1, c2, adj = struct.unpack_from("<HHh", body, p)
                p += 6
            else:
                c1, c2, adj = struct.unpack_from("<BBh", body, p)
                p += 4
            kern.append((c1, c2, adj))
        out["bounds"] = bounds
        out["kerning"] = kern
    out["end"] = p
    return out


def parse(data):
    if data[0x14:0x18] == b"FFD_":
        data = Resource(data).data
    npages = data[3]
    nglyphs, hlen = struct.unpack_from("<HH", data, 4)
    pos = 8 + hlen
    size = struct.unpack_from("<I", data, pos)[0]
    body = data[pos + 4:pos + 4 + size]
    pos += 4 + size
    df = parse_define_font3(body)
    pages = []
    for _ in range(npages):
        end = data.index(b"\0", pos)
        pages.append(int(data[pos:end].decode("ascii"), 16))
        pos = end + 1
    glyphs = []
    for _ in range(nglyphs):
        code, page = struct.unpack_from("<HB", data, pos)
        uv = struct.unpack_from("<4f", data, pos + 3)
        box = struct.unpack_from("<4h", data, pos + 19)
        glyphs.append(Glyph(code, page, uv, box))
        pos += 27
    tail = data[pos:]
    if tail != b"\0\0":
        raise ValueError(f"unexpected tail {tail.hex()}")
    codes = list(df["codes"])
    for g in glyphs:
        if g.code in codes and "advances" in df:
            i = codes.index(g.code)
            g.advance = df["advances"][i]
            g.bounds = df["bounds"][i]
    f = Font(df["id"], df["name"], df["flags"], df["language"], pages, glyphs,
             df.get("ascent", 0), df.get("descent", 0), df.get("leading", 0), df.get("kerning", []),
             data[:8 + hlen])
    return f


def main(argv):
    import argparse
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("file", help="a .ffd, or with --data its key (hex)")
    ap.add_argument("--data", help="the game's Data directory: read the key from the archives")
    ap.add_argument("--glyphs", action="store_true", help="every glyph")
    ap.add_argument("--atlas", metavar="PNG", help="page 0 with the glyphs' rectangles drawn, to a PNG")
    ap.add_argument("--tdt", help="page 0's .tdt (without --data)")
    a = ap.parse_args(argv)
    lib = None
    if a.data:
        from .bfz import BfzLibrary
        lib = BfzLibrary(a.data)
        f = parse(lib.read(int(a.file, 16)))
    else:
        f = parse(open(a.file, "rb").read())
    print(f"font {f.name!r} id {f.font_id:#x} flags {f.flags:#04x} language {f.language}, "
          f"{len(f.glyphs)} glyphs, ascent {f.ascent} descent {f.descent} leading {f.leading} "
          f"(1/20 px of the 1024 em), {len(f.kerning)} kerning pairs, pages "
          + ", ".join(f"{k:08X}" for k in f.pages))
    rotated = sum(g.rotated for g in f.glyphs)
    print(f"  {rotated} glyphs turned in the atlas")
    if a.glyphs:
        for g in f.glyphs:
            ch = chr(g.code) if 32 < g.code < 0x110000 else " "
            print(f"  {g.code:5d} {ch} page {g.page} uv ({g.uv[0]:.4f}, {g.uv[1]:.4f})-({g.uv[2]:.4f}, "
                  f"{g.uv[3]:.4f}){' turned' if g.rotated else ''} box {g.box} advance {g.advance}"
                  f" bounds {g.bounds}")
    if a.atlas:
        from PIL import Image, ImageDraw
        from .texture import parse_tdt, to_image, tex_tdt_key
        if lib:
            tdt = lib.read(tex_tdt_key(lib.read(f.pages[0]), lib))
        elif a.tdt:
            tdt = open(a.tdt, "rb").read()
        else:
            sys.exit("--atlas needs --data or --tdt")
        # the pages are stored bottom-up: FIRe's vertex shader flips v (basic_Rendering.fx
        # VS_FireBasicTex, UV.y = 1 - UV.y), so the page is shown flipped, the glyphs upright
        img = to_image(parse_tdt(tdt)).convert("RGB")
        img = img.transpose(Image.FLIP_TOP_BOTTOM)
        d = ImageDraw.Draw(img)
        W, H = img.size
        for g in f.glyphs:
            if g.page:
                continue
            u0, v0, u1, v1 = g.uv
            d.rectangle([min(u0, u1) * W, min(v0, v1) * H, max(u0, u1) * W - 1, max(v0, v1) * H - 1],
                        outline=(255, 0, 0) if g.rotated else (0, 255, 0))
        img.save(a.atlas)
        print(f"  atlas {W}x{H} -> {a.atlas}")


if __name__ == "__main__":
    main(sys.argv[1:])
