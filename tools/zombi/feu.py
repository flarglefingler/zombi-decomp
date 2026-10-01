"""FIRe movies (.feu, tag FEU_): the HUD and menus, a Flash 8 (SWF version 8, ActionScript 2)
movie inside a LyN resource, played by FIRe, the exe's Flash player (docs/formats/fire.md).

The data section is a SWF file whose signature is 'UEF' instead of 'FWS' (uncompressed): u8
version (8), u32 length (the data section's size), the stage RECT (twips), u16 frame rate (8.8),
u16 frame count, then the tags. The standard tags keep their SWF layouts; FIRe adds (the tag
reader 0xAE5710):

  246  a bitmap (0xAE4250): u16 character id, u16 width, u16 height, the bitmap's .tex key as a
       null-terminated hex string ("44D3" is the key 000044D3), u16 0; in place of DefineBits*
  249  u32 (0xAE71B0), kept at the root's +0x404; 2 in every movie
  250  a gradient character (0xAE3FD0): u16 id, flags, stop count, stops (kept raw here)
  251  a font (0xAE3D30): u16 font id, the default .ffd key (hex string), the font's name, a byte
       of 2 bits (bold, italic), u16 count, then per language its name and .ffd key (hex
       strings); in place of DefineFont*

  python -m zombi.feu <file.feu | key --data DIR> [--tags] [--tree] [--sprite id|name]
                       [--actions] [--init id|name|all] [--find text] [--text]

reads a .feu extracted from the archives, or with --data the key read through the library.
"""

import struct
import sys
from dataclasses import dataclass, field

from .resource import Resource

TAG_NAMES = {
    0: "End", 1: "ShowFrame", 2: "DefineShape", 4: "PlaceObject", 5: "RemoveObject",
    9: "SetBackgroundColor", 12: "DoAction", 22: "DefineShape2", 26: "PlaceObject2",
    28: "RemoveObject2", 32: "DefineShape3", 37: "DefineEditText", 39: "DefineSprite",
    43: "FrameLabel", 46: "DefineMorphShape", 56: "ExportAssets", 59: "DoInitAction",
    69: "FileAttributes", 70: "PlaceObject3", 83: "DefineShape4",
    246: "FIRe_BitmapRef", 249: "FIRe_249", 251: "FIRe_FontRef",
}


class Bits:
    """SWF bit-packed fields, most significant bit first."""

    def __init__(self, data, pos=0):
        self.data = data
        self.pos = pos * 8

    def ub(self, n):
        v = 0
        for _ in range(n):
            byte = self.data[self.pos >> 3]
            v = (v << 1) | ((byte >> (7 - (self.pos & 7))) & 1)
            self.pos += 1
        return v

    def sb(self, n):
        if n == 0:
            return 0
        v = self.ub(n)
        if v & (1 << (n - 1)):
            v -= 1 << n
        return v

    def fb(self, n):
        return self.sb(n) / 65536.0

    def align(self):
        self.pos = (self.pos + 7) & ~7

    @property
    def byte(self):
        return (self.pos + 7) >> 3


def read_rect(b):
    n = b.ub(5)
    return (b.sb(n), b.sb(n), b.sb(n), b.sb(n))


def read_matrix(b):
    """(a, b, c, d, tx, ty): x' = a x + c y + tx, y' = b x + d y + ty (twips)."""
    sx = sy = 1.0
    r0 = r1 = 0.0
    if b.ub(1):
        n = b.ub(5)
        sx, sy = b.fb(n), b.fb(n)
    if b.ub(1):
        n = b.ub(5)
        r0, r1 = b.fb(n), b.fb(n)
    n = b.ub(5)
    tx, ty = b.sb(n), b.sb(n)
    b.align()
    return (sx, r0, r1, sy, tx, ty)


def read_cxform(b, alpha):
    """(mult r g b a /256, add r g b a)."""
    has_add, has_mult = b.ub(1), b.ub(1)
    n = b.ub(4)
    k = 4 if alpha else 3
    mult = [256] * 4
    add = [0] * 4
    if has_mult:
        mult[:k] = [b.sb(n) for _ in range(k)]
    if has_add:
        add[:k] = [b.sb(n) for _ in range(k)]
    b.align()
    return (tuple(mult), tuple(add))


def cstr(data, pos):
    end = data.index(b"\0", pos)
    return data[pos:end].decode("latin1"), end + 1


@dataclass
class Tag:
    code: int
    pos: int  # payload offset in the SWF
    data: bytes

    @property
    def name(self):
        return TAG_NAMES.get(self.code, f"Tag{self.code}")


def read_tags(swf, pos, end):
    out = []
    while pos < end:
        h = struct.unpack_from("<H", swf, pos)[0]
        code, ln = h >> 6, h & 0x3F
        pos += 2
        if ln == 0x3F:
            ln = struct.unpack_from("<I", swf, pos)[0]
            pos += 4
        out.append(Tag(code, pos, swf[pos:pos + ln]))
        pos += ln
        if code == 0:
            break
    return out


@dataclass
class Sprite:
    id: int
    frame_count: int
    frames: list  # per frame: list of control tags (Tag), the ShowFrame excluded
    labels: dict = field(default_factory=dict)  # label -> frame index


@dataclass
class Place:
    """PlaceObject2 / PlaceObject3."""
    move: bool
    depth: int
    character: int = None
    matrix: tuple = None
    cxform: tuple = None
    ratio: int = None
    name: str = None
    clip_depth: int = None
    blend: int = None
    class_name: str = None
    filters: list = None  # (filter id, raw bytes)
    actions: bytes = None  # clip actions, raw


FILTER_NAMES = ["DropShadow", "Blur", "Glow", "Bevel", "GradientGlow", "Convolution",
                "ColorMatrix", "GradientBevel"]


def read_filters(d, pos):
    n = d[pos]
    pos += 1
    out = []
    for _ in range(n):
        fid = d[pos]
        pos += 1
        if fid == 0:
            size = 23
        elif fid == 1:
            size = 9
        elif fid == 2:
            size = 15
        elif fid == 3:
            size = 27
        elif fid in (4, 7):
            size = 1 + 5 * d[pos] + 19
        elif fid == 5:
            size = 2 + 8 + 4 * d[pos] * d[pos + 1] + 5
        elif fid == 6:
            size = 80
        else:
            raise ValueError(f"filter {fid}")
        out.append((FILTER_NAMES[fid], d[pos:pos + size]))
        pos += size
    return out, pos


def parse_place(tag):
    d = tag.data
    flags = d[0]
    pos = 1
    flags3 = 0
    if tag.code == 70:
        flags3 = d[1]
        pos = 2
    p = Place(move=bool(flags & 1), depth=struct.unpack_from("<H", d, pos)[0])
    pos += 2
    if tag.code == 70 and (flags3 & 0x08 or (flags3 & 0x10 and flags & 0x02)):
        p.class_name, pos = cstr(d, pos)
    if flags & 0x02:
        p.character = struct.unpack_from("<H", d, pos)[0]
        pos += 2
    if flags & 0x04:
        b = Bits(d, pos)
        p.matrix = read_matrix(b)
        pos = b.byte
    if flags & 0x08:
        b = Bits(d, pos)
        p.cxform = read_cxform(b, True)
        pos = b.byte
    if flags & 0x10:
        p.ratio = struct.unpack_from("<H", d, pos)[0]
        pos += 2
    if flags & 0x20:
        p.name, pos = cstr(d, pos)
    if flags & 0x40:
        p.clip_depth = struct.unpack_from("<H", d, pos)[0]
        pos += 2
    if tag.code == 70:
        if flags3 & 0x01:  # filters
            p.filters, pos = read_filters(d, pos)
        if flags3 & 0x02:
            p.blend = d[pos]
            pos += 1
        if flags3 & 0x04:
            pos += 1
    if flags & 0x80:
        p.actions = d[pos:]
    return p


@dataclass
class EditText:
    id: int
    bounds: tuple
    flags: int
    font: int = None
    height: int = None  # twips
    color: tuple = None  # rgba
    max_length: int = None
    align: int = None
    left_margin: int = 0
    right_margin: int = 0
    indent: int = 0
    leading: int = 0
    variable: str = ""
    text: str = None

    FLAGS = ["HasText", "WordWrap", "Multiline", "Password", "ReadOnly", "HasTextColor",
             "HasMaxLength", "HasFont", "HasFontClass", "AutoSize", "HasLayout", "NoSelect",
             "Border", "WasStatic", "HTML", "UseOutlines"]

    def flag_names(self):
        return [n for i, n in enumerate(self.FLAGS) if self.flags & (0x8000 >> i)]


def parse_edit_text(tag):
    d = tag.data
    cid = struct.unpack_from("<H", d, 0)[0]
    b = Bits(d, 2)
    bounds = read_rect(b)
    b.align()
    pos = b.byte
    flags = struct.unpack_from(">H", d, pos)[0]  # two flag bytes, first byte's MSB = HasText
    pos += 2
    e = EditText(cid, bounds, flags)
    if flags & 0x0100:  # HasFont
        e.font = struct.unpack_from("<H", d, pos)[0]
        pos += 2
    if flags & 0x0080:  # HasFontClass (none in the shipped movies)
        _, pos = cstr(d, pos)
    if flags & 0x0100 or flags & 0x0080:
        e.height = struct.unpack_from("<H", d, pos)[0]
        pos += 2
    if flags & 0x0400:  # HasTextColor
        e.color = tuple(d[pos:pos + 4])
        pos += 4
    if flags & 0x0200:  # HasMaxLength
        e.max_length = struct.unpack_from("<H", d, pos)[0]
        pos += 2
    if flags & 0x0020:  # HasLayout
        e.align = d[pos]
        e.left_margin, e.right_margin, e.indent, e.leading = struct.unpack_from("<HHHh", d, pos + 1)
        pos += 9
    e.variable, pos = cstr(d, pos)
    if flags & 0x8000:  # HasText
        e.text, pos = cstr(d, pos)
    return e


@dataclass
class BitmapRef:
    id: int
    width: int
    height: int
    key: int


def parse_bitmap_ref(tag):
    cid, w, h = struct.unpack_from("<HHH", tag.data, 0)
    s, _ = cstr(tag.data, 6)
    return BitmapRef(cid, w, h, int(s, 16))


@dataclass
class FontRef:
    id: int
    key: int
    name: str
    languages: list  # (language, .ffd key)
    bold: bool = False
    italic: bool = False


def parse_font_ref(tag):
    d = tag.data
    cid = struct.unpack_from("<H", d, 0)[0]
    key, pos = cstr(d, 2)
    name, pos = cstr(d, pos)
    flags = d[pos]  # 0xAE3D30 reads 2 bits (0xAE6DB0), bit 7 then bit 6 [I: bold, italic]
    pos += 1
    n = struct.unpack_from("<H", d, pos)[0]
    pos += 2
    langs = []
    for _ in range(n):
        lang, pos = cstr(d, pos)
        k, pos = cstr(d, pos)
        langs.append((lang, int(k, 16)))
    return FontRef(cid, int(key, 16), name, langs, bool(flags & 0x80), bool(flags & 0x40))


# ---- shapes -------------------------------------------------------------------------------


@dataclass
class FillStyle:
    type: int  # 0x00 solid, 0x10/0x12/0x13 gradients, 0x40-0x43 bitmaps
    color: tuple = None
    bitmap: int = None
    matrix: tuple = None
    gradient: list = None


def read_fill_styles(d, pos, shape_ver):
    n = d[pos]
    pos += 1
    if n == 0xFF and shape_ver >= 2:
        n = struct.unpack_from("<H", d, pos)[0]
        pos += 2
    out = []
    for _ in range(n):
        t = d[pos]
        pos += 1
        f = FillStyle(t)
        if t == 0x00:
            if shape_ver >= 3:
                f.color = tuple(d[pos:pos + 4])
                pos += 4
            else:
                f.color = tuple(d[pos:pos + 3]) + (255,)
                pos += 3
        elif t in (0x10, 0x12, 0x13):
            b = Bits(d, pos)
            f.matrix = read_matrix(b)
            pos = b.byte
            b2 = d[pos]
            pos += 1
            grads = []
            for _ in range(b2 & 0x0F):
                r = d[pos]
                if shape_ver >= 3:
                    c = tuple(d[pos + 1:pos + 5])
                    pos += 5
                else:
                    c = tuple(d[pos + 1:pos + 4]) + (255,)
                    pos += 4
                grads.append((r, c))
            f.gradient = grads
            if t == 0x13:
                pos += 2
        elif t in (0x40, 0x41, 0x42, 0x43):
            f.bitmap = struct.unpack_from("<H", d, pos)[0]
            b = Bits(d, pos + 2)
            f.matrix = read_matrix(b)
            pos = b.byte
        else:
            raise ValueError(f"fill style {t:#x}")
        out.append(f)
    return out, pos


def read_line_styles(d, pos, shape_ver):
    n = d[pos]
    pos += 1
    if n == 0xFF:
        n = struct.unpack_from("<H", d, pos)[0]
        pos += 2
    out = []
    for _ in range(n):
        if shape_ver == 4:
            w = struct.unpack_from("<H", d, pos)[0]
            f1, f2 = d[pos + 2], d[pos + 3]
            pos += 4
            if (f1 >> 4) & 3 == 2:  # miter join
                pos += 2
            if f2 & 0x08:  # has fill
                fs, pos = read_fill_styles(bytes([1]) + d[pos:], 0, 4)
                raise NotImplementedError("line fill")
            c = tuple(d[pos:pos + 4])
            pos += 4
            out.append((w, c))
        else:
            w = struct.unpack_from("<H", d, pos)[0]
            if shape_ver >= 3:
                c = tuple(d[pos + 2:pos + 6])
                pos += 6
            else:
                c = tuple(d[pos + 2:pos + 5]) + (255,)
                pos += 5
            out.append((w, c))
    return out, pos


@dataclass
class Shape:
    id: int
    bounds: tuple
    fills: list
    lines: list
    # paths: list of (fill0, fill1, line, [(x0,y0), (cx,cy,x,y) or (x,y)...]) in twips
    records: list


def parse_shape(tag):
    d = tag.data
    ver = {2: 1, 22: 2, 32: 3, 83: 4}[tag.code]
    cid = struct.unpack_from("<H", d, 0)[0]
    b = Bits(d, 2)
    bounds = read_rect(b)
    b.align()
    pos = b.byte
    if ver == 4:
        b = Bits(d, pos)
        read_rect(b)  # edge bounds
        b.align()
        pos = b.byte + 1  # flags
    fills, pos = read_fill_styles(d, pos, ver)
    lines, pos = read_line_styles(d, pos, ver)
    b = Bits(d, pos)
    nf, nl = b.ub(4), b.ub(4)
    records = []
    x = y = 0
    while True:
        if b.ub(1) == 0:
            flags = b.ub(5)
            if flags == 0:
                break
            rec = {"type": "style"}
            if flags & 1:
                n = b.ub(5)
                x, y = b.sb(n), b.sb(n)
                rec["move"] = (x, y)
            if flags & 2:
                rec["fill0"] = b.ub(nf)
            if flags & 4:
                rec["fill1"] = b.ub(nf)
            if flags & 8:
                rec["line"] = b.ub(nl)
            if flags & 16:
                b.align()
                fs, p2 = read_fill_styles(d, b.byte, ver)
                ls, p2 = read_line_styles(d, p2, ver)
                b = Bits(d, p2)
                nf, nl = b.ub(4), b.ub(4)
                rec["new_fills"] = fs
                rec["new_lines"] = ls
            records.append(rec)
        else:
            if b.ub(1):  # straight
                n = b.ub(4) + 2
                if b.ub(1):
                    dx, dy = b.sb(n), b.sb(n)
                elif b.ub(1):
                    dx, dy = 0, b.sb(n)
                else:
                    dx, dy = b.sb(n), 0
                x += dx
                y += dy
                records.append({"type": "line", "to": (x, y)})
            else:
                n = b.ub(4) + 2
                cx, cy = x + b.sb(n), y + b.sb(n)
                x, y = cx + b.sb(n), cy + b.sb(n)
                records.append({"type": "curve", "control": (cx, cy), "to": (x, y)})
    return Shape(cid, bounds, fills, lines, records)


# ---- the movie ----------------------------------------------------------------------------


class Movie:
    def __init__(self, data):
        if data[:4] != b"UEF\x08" and data[0x14:0x18] == b"FEU_":
            data = Resource(data).data
        if data[:3] != b"UEF":
            raise ValueError("not a FIRe movie")
        self.version = data[3]
        self.length = struct.unpack_from("<I", data, 4)[0]
        b = Bits(data, 8)
        self.stage = read_rect(b)
        b.align()
        pos = b.byte
        rate, self.frame_count = struct.unpack_from("<HH", data, pos)
        self.frame_rate = rate / 256.0
        self.swf = data
        self.tags = read_tags(data, pos + 4, len(data))
        self.characters = {}  # id -> (tag code, parsed object or Tag)
        self.exports = {}  # name -> id
        self.init_actions = []  # (sprite id, Tag)
        self.sprites = {}
        self.root = self._timeline(0, self.frame_count, self.tags)

    def _timeline(self, cid, frame_count, tags):
        sp = Sprite(cid, frame_count, [[]])
        for t in tags:
            c = t.code
            if c == 1:
                sp.frames.append([])
            elif c == 39:
                sid, n = struct.unpack_from("<HH", t.data, 0)
                sub = read_tags(t.data, 4, len(t.data))
                # offsets inside the sprite are relative to the sprite's payload
                for st in sub:
                    st.pos += t.pos
                self.sprites[sid] = self._timeline(sid, n, sub)
                self.characters[sid] = (c, self.sprites[sid])
            elif c in (2, 22, 32, 83):
                sh = parse_shape(t)
                self.characters[sh.id] = (c, sh)
            elif c == 37:
                e = parse_edit_text(t)
                self.characters[e.id] = (c, e)
            elif c == 246:
                bm = parse_bitmap_ref(t)
                self.characters[bm.id] = (c, bm)
            elif c == 251:
                f = parse_font_ref(t)
                self.characters[f.id] = (c, f)
            elif c == 46:
                cid2 = struct.unpack_from("<H", t.data, 0)[0]
                self.characters[cid2] = (c, t)
            elif c == 56:
                n = struct.unpack_from("<H", t.data, 0)[0]
                pos = 2
                for _ in range(n):
                    i = struct.unpack_from("<H", t.data, pos)[0]
                    name, pos = cstr(t.data, pos + 2)
                    self.exports[name] = i
            elif c == 59:
                self.init_actions.append((struct.unpack_from("<H", t.data, 0)[0], t))
            elif c == 43:
                label, _ = cstr(t.data, 0)
                sp.labels[label] = len(sp.frames) - 1
                sp.frames[-1].append(t)
            elif c == 0:
                pass
            else:
                sp.frames[-1].append(t)
        if sp.frames and not sp.frames[-1]:
            sp.frames.pop()
        return sp

    def export_name(self, cid):
        for n, i in self.exports.items():
            if i == cid:
                return n
        return None


# ---- ActionScript 2 (AVM1) ----------------------------------------------------------------

ACTIONS = {
    0x04: "NextFrame", 0x05: "PreviousFrame", 0x06: "Play", 0x07: "Stop", 0x08: "ToggleQuality",
    0x09: "StopSounds", 0x0A: "Add", 0x0B: "Subtract", 0x0C: "Multiply", 0x0D: "Divide",
    0x0E: "Equals", 0x0F: "Less", 0x10: "And", 0x11: "Or", 0x12: "Not", 0x13: "StringEquals",
    0x14: "StringLength", 0x15: "StringExtract", 0x17: "Pop", 0x18: "ToInteger",
    0x1C: "GetVariable", 0x1D: "SetVariable", 0x20: "SetTarget2", 0x21: "StringAdd",
    0x22: "GetProperty", 0x23: "SetProperty", 0x24: "CloneSprite", 0x25: "RemoveSprite",
    0x26: "Trace", 0x27: "StartDrag", 0x28: "EndDrag", 0x29: "StringLess", 0x2A: "Throw",
    0x2B: "CastOp", 0x2C: "ImplementsOp", 0x2D: "FSCommand2",  # Flash Lite's fscommand2
    0x30: "RandomNumber", 0x31: "MBStringLength",
    0x32: "CharToAscii", 0x33: "AsciiToChar", 0x34: "GetTime", 0x35: "MBStringExtract",
    0x36: "MBCharToAscii", 0x37: "MBAsciiToChar", 0x3A: "Delete", 0x3B: "Delete2",
    0x3C: "DefineLocal", 0x3D: "CallFunction", 0x3E: "Return", 0x3F: "Modulo",
    0x40: "NewObject", 0x41: "DefineLocal2", 0x42: "InitArray", 0x43: "InitObject",
    0x44: "TypeOf", 0x45: "TargetPath", 0x46: "Enumerate", 0x47: "Add2", 0x48: "Less2",
    0x49: "Equals2", 0x4A: "ToNumber", 0x4B: "ToString", 0x4C: "PushDuplicate",
    0x4D: "StackSwap", 0x4E: "GetMember", 0x4F: "SetMember", 0x50: "Increment",
    0x51: "Decrement", 0x52: "CallMethod", 0x53: "NewMethod", 0x54: "InstanceOf",
    0x55: "Enumerate2", 0x60: "BitAnd", 0x61: "BitOr", 0x62: "BitXor", 0x63: "BitLShift",
    0x64: "BitRShift", 0x65: "BitURShift", 0x66: "StrictEquals", 0x67: "Greater",
    0x68: "StringGreater", 0x69: "Extends",
    0x81: "GotoFrame", 0x83: "GetURL", 0x87: "StoreRegister", 0x88: "ConstantPool",
    0x8A: "WaitForFrame", 0x8B: "SetTarget", 0x8C: "GoToLabel", 0x8D: "WaitForFrame2",
    0x8E: "DefineFunction2", 0x8F: "Try", 0x94: "With", 0x96: "Push", 0x99: "Jump",
    0x9A: "GetURL2", 0x9B: "DefineFunction", 0x9D: "If", 0x9E: "Call", 0x9F: "GotoFrame2",
}


def disassemble(code, pool=None, indent=""):
    """AVM1 bytecode as text lines; ConstantPool entries are resolved in pushes."""
    out = []
    pool = list(pool or [])
    pos = 0
    while pos < len(code):
        op = code[pos]
        start = pos
        pos += 1
        ln = 0
        if op >= 0x80:
            ln = struct.unpack_from("<H", code, pos)[0]
            pos += 2
        body = code[pos:pos + ln]
        pos += ln
        name = ACTIONS.get(op, f"op{op:#x}")
        args = ""
        if op == 0x00:
            out.append(f"{indent}{start:05x} End")
            break
        if op == 0x88:
            n = struct.unpack_from("<H", body, 0)[0]
            p = 2
            pool = []
            for _ in range(n):
                s, p = _cstr_u(body, p)
                pool.append(s)
            args = f"[{len(pool)}]"
        elif op == 0x96:
            vals = []
            p = 0
            while p < len(body):
                t = body[p]
                p += 1
                if t == 0:
                    s, p = _cstr_u(body, p)
                    vals.append(repr(s))
                elif t == 1:
                    vals.append(repr(struct.unpack_from("<f", body, p)[0]))
                    p += 4
                elif t == 2:
                    vals.append("null")
                elif t == 3:
                    vals.append("undefined")
                elif t == 4:
                    vals.append(f"r{body[p]}")
                    p += 1
                elif t == 5:
                    vals.append("true" if body[p] else "false")
                    p += 1
                elif t == 6:
                    hi, lo = struct.unpack_from("<II", body, p)
                    vals.append(repr(struct.unpack("<d", struct.pack("<II", lo, hi))[0]))
                    p += 8
                elif t == 7:
                    vals.append(str(struct.unpack_from("<i", body, p)[0]))
                    p += 4
                elif t == 8:
                    i = body[p]
                    vals.append(repr(pool[i]) if i < len(pool) else f"c{i}")
                    p += 1
                elif t == 9:
                    i = struct.unpack_from("<H", body, p)[0]
                    vals.append(repr(pool[i]) if i < len(pool) else f"c{i}")
                    p += 2
                else:
                    vals.append(f"?type{t}")
                    break
            args = ", ".join(vals)
        elif op in (0x99, 0x9D):
            off = struct.unpack_from("<h", body, 0)[0]
            args = f"-> {pos + off:05x}"
        elif op == 0x87:
            args = f"r{body[0]}"
        elif op == 0x81:
            args = str(struct.unpack_from("<H", body, 0)[0])
        elif op == 0x8C:
            args = repr(_cstr_u(body, 0)[0])
        elif op == 0x9F:
            args = f"play={body[0] & 1}" + (f" bias={struct.unpack_from('<H', body, 1)[0]}" if body[0] & 2 else "")
        elif op == 0x8E:
            fname, p = _cstr_u(body, 0)
            nparams, nregs, flags = struct.unpack_from("<HBH", body, p)
            p += 5
            params = []
            for _ in range(nparams):
                r = body[p]
                s, p = _cstr_u(body, p + 1)
                params.append(f"r{r}:{s}" if r else s)
            size = struct.unpack_from("<H", body, p)[0]
            args = f"{fname!r}({', '.join(params)}) regs={nregs} flags={flags:#06x} size={size:#x}"
            out.append(f"{indent}{start:05x} {name} {args}")
            out += disassemble(code[pos:pos + size], pool, indent + "    ")
            pos += size
            continue
        elif op == 0x9B:
            fname, p = _cstr_u(body, 0)
            nparams = struct.unpack_from("<H", body, p)[0]
            p += 2
            params = []
            for _ in range(nparams):
                s, p = _cstr_u(body, p)
                params.append(s)
            size = struct.unpack_from("<H", body, p)[0]
            args = f"{fname!r}({', '.join(params)}) size={size:#x}"
            out.append(f"{indent}{start:05x} {name} {args}")
            out += disassemble(code[pos:pos + size], pool, indent + "    ")
            pos += size
            continue
        elif op == 0x94:
            size = struct.unpack_from("<H", body, 0)[0]
            out.append(f"{indent}{start:05x} With size={size:#x}")
            out += disassemble(code[pos:pos + size], pool, indent + "    ")
            pos += size
            continue
        elif op == 0x8F:
            flags = body[0]
            tsz, csz, fsz = struct.unpack_from("<HHH", body, 1)
            args = f"flags={flags:#x} try={tsz:#x} catch={csz:#x} finally={fsz:#x}"
        elif op == 0x83:
            u, p = _cstr_u(body, 0)
            t, p = _cstr_u(body, p)
            args = f"{u!r} {t!r}"
        elif op == 0x9A:
            args = f"{body[0]:#x}"
        elif ln:
            args = body.hex()
        out.append(f"{indent}{start:05x} {name} {args}".rstrip())
    return out


def _cstr_u(d, pos):
    end = d.index(b"\0", pos)
    return d[pos:end].decode("utf-8", "replace"), end + 1


def action_code(tag):
    return tag.data[2:] if tag.code == 59 else tag.data


# ---- CLI ----------------------------------------------------------------------------------


def _desc(movie, cid):
    if cid not in movie.characters:
        return f"#{cid}?"
    code, obj = movie.characters[cid]
    n = movie.export_name(cid)
    tag = TAG_NAMES.get(code, str(code))
    s = f"#{cid} {tag}"
    if n:
        s += f" '{n}'"
    if code == 246:
        s += f" {obj.width}x{obj.height} tex {obj.key:08X}"
    if code == 37:
        s += f" var={obj.variable!r} font={obj.font} h={obj.height / 20 if obj.height else None} {obj.flag_names()}"
    if code == 39:
        s += f" frames={obj.frame_count}"
    return s


def dump_sprite(movie, sp, out, actions=False):
    name = movie.export_name(sp.id)
    out.append(f"sprite #{sp.id}" + (f" '{name}'" if name else "") + f" frames={sp.frame_count}"
               + (f" labels={sp.labels}" if sp.labels else ""))
    for i, frame in enumerate(sp.frames):
        for t in frame:
            if t.code in (26, 70):
                p = parse_place(t)
                s = f"  f{i} {'move' if p.move else 'place'} d{p.depth}"
                if p.character is not None:
                    s += " " + _desc(movie, p.character)
                if p.name:
                    s += f" name={p.name!r}"
                if p.matrix:
                    a, b, c, d, tx, ty = p.matrix
                    s += f" m=({a:.3f},{b:.3f},{c:.3f},{d:.3f},{tx / 20:.2f},{ty / 20:.2f})"
                if p.cxform:
                    s += f" cx={p.cxform}"
                if p.clip_depth:
                    s += f" clip={p.clip_depth}"
                if p.blend:
                    s += f" blend={p.blend}"
                if p.actions:
                    s += f" clipactions[{len(p.actions)}]"
                out.append(s)
            elif t.code == 28:
                out.append(f"  f{i} remove d{struct.unpack_from('<H', t.data, 0)[0]}")
            elif t.code == 43:
                out.append(f"  f{i} label {cstr(t.data, 0)[0]!r}")
            elif t.code == 12:
                out.append(f"  f{i} DoAction [{len(t.data)}]")
                if actions:
                    out += ["      " + l for l in disassemble(t.data)]
            else:
                out.append(f"  f{i} {t.name} [{len(t.data)}]")


def main(argv):
    import argparse
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("file", help="a .feu, or with --data its key (hex)")
    ap.add_argument("--data", help="the game's Data directory: read the key from the archives")
    ap.add_argument("--tags", action="store_true", help="every tag, nested")
    ap.add_argument("--tree", action="store_true", help="the root timeline and every sprite")
    ap.add_argument("--sprite", help="one sprite by id or export name")
    ap.add_argument("--actions", action="store_true", help="disassemble the actions shown")
    ap.add_argument("--init", help="disassemble the DoInitAction of a sprite id or name (or 'all')")
    ap.add_argument("--find", help="the tags whose payload contains the text")
    ap.add_argument("--text", action="store_true", help="the text fields")
    a = ap.parse_args(argv)
    if a.data:
        from .bfz import BfzLibrary
        m = Movie(BfzLibrary(a.data).read(int(a.file, 16)))
    else:
        m = Movie(open(a.file, "rb").read())
    x0, x1, y0, y1 = m.stage
    print(f"FIRe movie: SWF {m.version}, stage {(x1 - x0) / 20:g}x{(y1 - y0) / 20:g}, {m.frame_rate:g} fps, "
          f"{m.frame_count} frames, {len(m.tags)} root tags, {len(m.sprites)} sprites, "
          f"{len(m.characters)} characters, {len(m.exports)} exports, {len(m.init_actions)} init actions")
    out = []
    if a.tags:
        def walk(tags, ind):
            for t in tags:
                out.append(f"{ind}{t.name} @{t.pos:#x} [{len(t.data)}]")
                if t.code == 39:
                    walk(read_tags(t.data, 4, len(t.data)), ind + "  ")
        walk(m.tags, "")
    for cid, (code, obj) in sorted(m.characters.items()):
        if code in (246, 251) and not (a.tree or a.sprite or a.init or a.find or a.text):
            if code == 246:
                out.append(f"bitmap #{cid} {obj.width}x{obj.height} tex {obj.key:08X}")
            else:
                out.append(f"font #{cid} {obj.name!r} {obj.key:08X} " +
                           ", ".join(f"{l} {k:08X}" for l, k in obj.languages))
    if a.text:
        for cid, (code, obj) in sorted(m.characters.items()):
            if code == 37:
                x0, x1, y0, y1 = obj.bounds
                out.append(f"text #{cid} [{x0 / 20:g},{y0 / 20:g} {x1 / 20:g},{y1 / 20:g}] {obj.flag_names()} "
                           f"font={obj.font} h={obj.height / 20 if obj.height else None} color={obj.color} "
                           f"align={obj.align} var={obj.variable!r} text={obj.text!r}")
    if a.tree:
        dump_sprite(m, m.root, out, a.actions)
        for sid in sorted(m.sprites):
            dump_sprite(m, m.sprites[sid], out, a.actions)
    if a.sprite:
        sid = int(a.sprite) if a.sprite.isdigit() else m.exports[a.sprite]
        dump_sprite(m, m.sprites[sid], out, a.actions)
    if a.init:
        for sid, t in m.init_actions:
            name = m.export_name(sid)
            if a.init in ("all", str(sid), name):
                out.append(f"DoInitAction #{sid} {name!r} [{len(t.data)}]")
                out += ["  " + l for l in disassemble(action_code(t))]
    if a.find:
        needle = a.find.encode()
        def walk2(tags, path):
            for t in tags:
                if needle in t.data and t.code != 39:
                    out.append(f"{path}{t.name} @{t.pos:#x} [{len(t.data)}]")
                if t.code == 39:
                    walk2(read_tags(t.data, 4, len(t.data)), path + f"sprite#{struct.unpack_from('<H', t.data, 0)[0]}/")
        walk2(m.tags, "")
    print("\n".join(out))


if __name__ == "__main__":
    main(sys.argv[1:])
