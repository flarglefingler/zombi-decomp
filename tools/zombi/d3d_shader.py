"""The PC shader cache (`Cache/fxlist_PC.fxl`): its entries, a Direct3D 9 shader-model 2/3 disassembler and a small
interpreter, to read and to run the compiled shaders the exe ships (docs/formats/material.md, The PC shader cache;
docs/formats/shader-audit.md).

`fxlist_PC.fxl`: a 6-byte header, then entries of a 16-byte key (two u64), u32 hash, u32 size, u32 hash and `size`
bytes of bytecode; a size of -2 marks a copy: the entry is 44 bytes and ends with the key of the identical shader.
The low u64 of a key holds the file (bits 0-6), the technique (7-10) and 0x800 for a pixel shader; a pixel shader's
define mask is the high u64.

The bytecode is D3D9's token stream: a version token (0xFFFF03xx a pixel shader), instructions (opcode in bits 0-15,
the length in bits 24-27, a comparison or texld flavour in bits 16-23), comment blocks (opcode 0xFFFE) and the end
token 0xFFFF. A parameter token holds the register number (bits 0-10), its type (bits 28-30 and 11-12), the write
mask and result modifiers (destinations), or the swizzle and source modifier (sources).

`run()` executes a pixel shader in 32-bit floats (partial precision, `_pp`, is not reproduced, so a result differs
from the GPU's half-precision one by up to half precision's error) for the instructions the checks need; an
instruction it doesn't know raises, so a shader that uses one cannot be mistaken for a checked one.
"""

import math
import struct
from pathlib import Path

import numpy as np

F = np.float32

OPCODES = {
    0: "nop", 1: "mov", 2: "add", 3: "sub", 4: "mad", 5: "mul", 6: "rcp", 7: "rsq", 8: "dp3", 9: "dp4", 10: "min",
    11: "max", 12: "slt", 13: "sge", 14: "exp", 15: "log", 16: "lit", 17: "dst", 18: "lrp", 19: "frc", 20: "m4x4",
    21: "m4x3", 22: "m3x4", 23: "m3x3", 24: "m3x2", 25: "call", 26: "callnz", 27: "loop", 28: "ret", 29: "endloop",
    30: "label", 31: "dcl", 32: "pow", 33: "crs", 34: "sgn", 35: "abs", 36: "nrm", 37: "sincos", 38: "rep",
    39: "endrep", 40: "if", 41: "ifc", 42: "else", 43: "endif", 44: "break", 45: "breakc", 46: "mova", 65: "texkill",
    66: "texld", 78: "setp", 79: "texldl", 80: "breakp", 81: "def", 82: "defi", 83: "defb", 88: "cmp", 90: "dp2add",
    91: "dsx", 92: "dsy", 93: "texldd",
}
REGISTER_TYPES = {0: "r", 1: "v", 2: "c", 3: "a", 4: "rastout", 5: "attrout", 6: "o", 7: "i", 8: "oC", 9: "oDepth",
                  10: "s", 11: "c", 12: "c", 13: "c", 14: "b", 15: "aL", 16: "r", 17: "misc", 18: "l", 19: "p"}
USAGES = {0: "position", 1: "blendweight", 2: "blendindices", 3: "normal", 4: "psize", 5: "texcoord", 6: "tangent",
          7: "binormal", 8: "tessfactor", 9: "positiont", 10: "color", 11: "fog", 12: "depth", 13: "sample"}
SOURCE_MODIFIERS = {0: "", 1: "-", 2: "bias", 3: "bias_neg", 4: "sign", 5: "sign_neg", 6: "1-", 7: "comp", 8: "x2",
                    9: "x2_neg", 10: "dz", 11: "dw", 12: "abs", 13: "-abs", 14: "!"}


class CacheEntry:
    def __init__(self, index, low, high, copy, code):
        self.index, self.low, self.high, self.copy, self.code = index, low, high, copy, code

    @property
    def file(self):
        return self.low & 0x7F

    @property
    def technique(self):
        return (self.low >> 7) & 0xF

    @property
    def pixel(self):
        return bool(self.low & 0x800)

    @property
    def mask(self):
        """The define mask: a pixel shader's is the high u64, a vertex shader's sits above bit 12 of the low one."""
        return self.high if self.pixel else self.low >> 12


def read_cache(path):
    """Every entry of `fxlist_PC.fxl` (the depot's Cache folder, beside Data) with its bytecode resolved (a copy takes
    its original's)."""
    blob = Path(path).read_bytes()
    pos, entries, by_key = 6, [], {}
    while pos < len(blob):
        low, high = struct.unpack_from("<QQ", blob, pos)
        _, size, _ = struct.unpack_from("<III", blob, pos + 16)
        if size == 0xFFFFFFFE:
            copy = struct.unpack_from("<QQ", blob, pos + 28)
            entry = CacheEntry(len(entries), low, high, copy, None)
            pos += 44
        else:
            entry = CacheEntry(len(entries), low, high, None, blob[pos + 28:pos + 28 + size])
            pos += 28 + size
        entries.append(entry)
        by_key[(low, high)] = entry
    for entry in entries:
        original = entry
        while original.copy:
            original = by_key[original.copy]
        entry.code = original.code
    return entries


def _dest(token):
    register_type = ((token >> 28) & 7) | (((token >> 11) & 3) << 3)
    number = token & 0x7FF
    mask = (token >> 16) & 0xF
    modifier = (token >> 20) & 0xF
    return register_type, number, mask, modifier


def _source(token):
    register_type = ((token >> 28) & 7) | (((token >> 11) & 3) << 3)
    return register_type, token & 0x7FF, [(token >> (16 + 2 * i)) & 3 for i in range(4)], (token >> 24) & 0xF


class Instruction:
    def __init__(self, op, flavour, tokens):
        self.op, self.flavour, self.tokens = op, flavour, tokens

    def text(self):
        name = OPCODES.get(self.op, "op%d" % self.op)
        t = self.tokens
        if name == "dcl":
            usage = t[0]
            reg_type, number, mask, _ = _dest(t[1])
            if reg_type == 10:
                return "dcl_%s s%d" % ({2: "2d", 3: "cube", 4: "volume"}.get((usage >> 27) & 0xF, "?"), number)
            return "dcl_%s%s %s%d" % (USAGES.get(usage & 0x1F, "?"), (usage >> 16) & 0xF or "", REGISTER_TYPES[reg_type], number)
        if name == "def":
            reg_type, number, _, _ = _dest(t[0])
            return "def c%d, %s" % (number, ", ".join("%.9g" % struct.unpack("<f", struct.pack("<I", x))[0] for x in t[1:5]))
        parts = []
        first = 0
        if name not in ("texkill",) and name not in ("if", "ifc", "breakc", "call", "callnz", "loop", "rep", "label"):
            reg_type, number, mask, modifier = _dest(t[0])
            swizzle = "".join(c for i, c in enumerate("xyzw") if mask >> i & 1)
            suffix = ("_sat" if modifier & 1 else "") + ("_pp" if modifier & 2 else "")
            parts.append("%s%d%s" % (REGISTER_TYPES[reg_type], number, "" if swizzle == "xyzw" else "." + swizzle))
            name += suffix
            first = 1
        for token in t[first:]:
            reg_type, number, sw, mod = _source(token)
            s = "".join("xyzw"[i] for i in sw)
            if s != "xyzw":
                while len(s) > 1 and s[-1] == s[-2]:
                    s = s[:-1]
            text = "%s%d%s" % (REGISTER_TYPES.get(reg_type, "?"), number, "" if s == "xyzw" else "." + s)
            m = SOURCE_MODIFIERS.get(mod, "?")
            parts.append(("-" + text) if m == "-" else (text + "_" + m if m else text))
        return "%s %s" % (name, ", ".join(parts))


def parse(code):
    """(version, [Instruction]) of a D3D9 shader's bytecode, comments and the end token left out."""
    words = struct.unpack("<%dI" % (len(code) // 4), code[:len(code) // 4 * 4])
    version = words[0]
    i, out = 1, []
    while i < len(words):
        token = words[i]
        op = token & 0xFFFF
        if op == 0xFFFE:  # a comment block: its length in bits 16-30
            i += 1 + ((token >> 16) & 0x7FFF)
            continue
        if op == 0xFFFF:
            break
        length = (token >> 24) & 0xF
        out.append(Instruction(op, (token >> 16) & 0xFF, list(words[i + 1:i + 1 + length])))
        i += 1 + length
    return version, out


def disassemble(code):
    version, instructions = parse(code)
    head = "%s_%d_%d" % ("ps" if version >> 16 == 0xFFFF else "vs", (version >> 8) & 255, version & 255)
    return [head] + [ins.text() for ins in instructions]


def _read(registers, token):
    reg_type, number, swizzle, modifier = _source(token)
    if (token >> 13) & 1:
        raise NotImplementedError("relative addressing")
    value = registers[(reg_type, number)]
    value = np.array([value[i] for i in swizzle], dtype=F)
    if modifier == 1:
        value = -value
    elif modifier == 12:
        value = np.abs(value)
    elif modifier == 13:
        value = -np.abs(value)
    elif modifier != 0:
        raise NotImplementedError("source modifier %d" % modifier)
    return value


def run(code, constants=None, inputs=None, sample=None):
    """Executes a pixel shader. `constants` {n: 4 floats} over its own `def`s, `inputs` {n: 4 floats} for v registers,
    `sample(sampler, coords4, flavour)` -> 4 floats for texld. Returns {(register type, number): 4 floats} at the end
    (colour outputs are ('oC', n))."""
    version, instructions = parse(code)
    registers = {}
    for n, v in (constants or {}).items():
        registers[(2, n)] = np.array(v, dtype=F)
    for n, v in (inputs or {}).items():
        registers[(1, n)] = np.array(v, dtype=F)
    killed = False
    with np.errstate(all="ignore"):
        for ins in instructions:
            name = OPCODES.get(ins.op, "op%d" % ins.op)
            t = ins.tokens
            if name == "dcl":
                reg_type, number, _, _ = _dest(t[1])
                if reg_type != 10:
                    registers.setdefault((reg_type, number), np.zeros(4, dtype=F))
                continue
            if name == "def":
                registers[(2, _dest(t[0])[1])] = np.array([struct.unpack("<f", struct.pack("<I", x))[0] for x in t[1:5]], dtype=F)
                continue
            if name == "texkill":
                reg_type, number, _, _ = _dest(t[0])
                value = registers[(reg_type, number)]
                killed |= bool((value < 0).any())
                continue
            reg_type, number, mask, modifier = _dest(t[0])
            if name == "texld":
                coords, sampler = _read(registers, t[1]), _source(t[2])[1]
                result = np.array(sample(sampler, coords, ins.flavour), dtype=F)
                src = []
            else:
                src = [_read(registers, x) for x in t[1:]]
            if name == "texld":
                pass
            elif name == "mov":
                result = src[0]
            elif name == "add":
                result = src[0] + src[1]
            elif name == "mul":
                result = src[0] * src[1]
            elif name == "mad":
                result = src[0] * src[1] + src[2]
            elif name == "sub":
                result = src[0] - src[1]
            elif name == "dp3":
                result = np.full(4, F(src[0][0] * src[1][0] + src[0][1] * src[1][1] + src[0][2] * src[1][2]), dtype=F)
            elif name == "dp4":
                result = np.full(4, F(src[0][0] * src[1][0] + src[0][1] * src[1][1] + src[0][2] * src[1][2] + src[0][3] * src[1][3]), dtype=F)
            elif name == "dp2add":
                result = np.full(4, F(F(src[0][0] * src[1][0] + src[0][1] * src[1][1]) + src[2][0]), dtype=F)
            elif name == "rsq":
                result = np.full(4, F(1) / np.sqrt(np.abs(src[0][0])), dtype=F)
            elif name == "rcp":
                result = np.full(4, F(1) / src[0][0], dtype=F)
            elif name == "frc":
                result = src[0] - np.floor(src[0])
            elif name == "nrm":
                length = np.sqrt(src[0][0] * src[0][0] + src[0][1] * src[0][1] + src[0][2] * src[0][2])
                result = np.array([src[0][0] / length, src[0][1] / length, src[0][2] / length, 0], dtype=F)
            elif name == "min":
                result = np.minimum(src[0], src[1])
            elif name == "max":
                result = np.maximum(src[0], src[1])
            elif name == "cmp":
                result = np.where(src[0] >= 0, src[1], src[2]).astype(F)
            elif name == "log":
                result = np.full(4, F(math.log2(abs(float(src[0][0])))) if src[0][0] != 0 else F(-np.inf), dtype=F)
            elif name == "exp":
                result = np.full(4, np.exp2(src[0][0]), dtype=F)
            else:
                raise NotImplementedError(name)
            if modifier & 1:
                result = np.clip(result, 0, 1)
            current = registers.setdefault((reg_type, number), np.zeros(4, dtype=F))
            for i in range(4):
                if mask >> i & 1:
                    current[i] = result[i]
    out = {(REGISTER_TYPES[k[0]], k[1]): v for k, v in registers.items() if k[0] in (0, 8)}
    out["killed"] = killed
    return out
