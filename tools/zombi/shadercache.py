"""The PC shader cache (`Cache/fxlist_PC.fxl`): its entries, and a disassembler and small interpreter for the
Direct3D 9 shader model 2/3 bytecode inside (docs/formats/material.md, The PC shader cache; shader-audit.md).

An entry is a 16-byte key, `u32` hash, `i32` size, `u32` hash, then the bytecode; a size of -2 marks a copy: the
entry is 44 bytes and ends with the key of the identical shader. The key's low `u64` holds the file (bits 0-6),
the technique's index in the file (bits 7-10) and `0x800` for a pixel shader; the pixel shader's define mask is
the high `u64` (a vertex shader's sits above bit 12 of the low one).
"""
import struct
from dataclasses import dataclass

import numpy as np


@dataclass
class Entry:
    low: int
    high: int
    code: bytes  # the bytecode, resolved through a copy

    @property
    def file(self):
        return self.low & 0x7F

    @property
    def technique(self):
        return (self.low >> 7) & 0xF

    @property
    def is_pixel(self):
        return bool(self.low & 0x800)

    @property
    def mask(self):
        """The define mask: a pixel shader's is the key's high `u64`, a vertex shader's sits above bit 12 of the low one."""
        return self.high if self.is_pixel else self.low >> 12


def load(path):
    """Every entry of the cache, copies resolved to their original's bytecode."""
    data = open(path, "rb").read()
    raw, offset = [], 6
    while offset < len(data):
        low, high = struct.unpack_from("<QQ", data, offset)
        size = struct.unpack_from("<i", data, offset + 20)[0]
        if size == -2:
            raw.append((low, high, None, struct.unpack_from("<QQ", data, offset + 28)))
            offset += 44
        else:
            raw.append((low, high, data[offset + 28:offset + 28 + size], None))
            offset += 28 + size
    by_key = {(low, high): code for low, high, code, _ in raw if code is not None}
    return [Entry(low, high, code if code is not None else by_key[copy]) for low, high, code, copy in raw]


OPCODES = {
    0: "nop", 1: "mov", 2: "add", 3: "sub", 4: "mad", 5: "mul", 6: "rcp", 7: "rsq", 8: "dp3", 9: "dp4", 10: "min",
    11: "max", 12: "slt", 13: "sge", 14: "exp", 15: "log", 16: "lit", 17: "dst", 18: "lrp", 19: "frc", 20: "m4x4",
    21: "m4x3", 22: "m3x4", 23: "m3x3", 24: "m3x2", 25: "call", 26: "callnz", 27: "loop", 28: "ret", 29: "endloop",
    30: "label", 31: "dcl", 32: "pow", 33: "crs", 34: "sgn", 35: "abs", 36: "nrm", 37: "sincos", 38: "rep",
    39: "endrep", 40: "if", 41: "ifc", 42: "else", 43: "endif", 44: "break", 45: "breakc", 46: "mova", 47: "defb",
    48: "defi", 64: "texcoord", 65: "texkill", 66: "texld", 81: "def", 88: "cmp", 89: "bem", 90: "dp2add",
    91: "dsx", 92: "dsy", 93: "texldd", 94: "setp", 95: "texldl", 96: "breakp",
}
REGISTERS = {0: "r", 1: "v", 2: "c", 3: "t", 4: "oPos", 5: "oD", 6: "oT", 7: "i", 8: "oC", 9: "oDepth", 10: "s",
             11: "c", 12: "c", 13: "c", 14: "b", 15: "aL", 16: "h", 17: "misc", 18: "l", 19: "p"}
SAMPLER_TYPES = {2: "2d", 3: "cube", 4: "volume"}
SOURCE_MODIFIERS = {0: "", 1: "-", 11: "abs", 12: "-abs"}
USAGES = ["position", "blendweight", "blendindices", "normal", "psize", "texcoord", "tangent", "binormal",
          "tessfactor", "positiont", "color", "fog", "depth", "sample"]


@dataclass
class Register:
    kind: str  # r, v, c, s, oC ...
    number: int


@dataclass
class Operand:
    reg: Register
    swizzle: tuple = (0, 1, 2, 3)  # sources
    modifier: str = ""             # sources: "", "-", "abs", "-abs"
    mask: tuple = (0, 1, 2, 3)     # destinations
    saturate: bool = False         # destinations
    partial: bool = False


@dataclass
class Instruction:
    op: str
    operands: list
    extra: str = ""   # "p" / "b" on texld, a comparison on ifc / setp
    values: tuple = ()  # def's four floats


def _register(token):
    kind = ((token >> 28) & 7) | ((token >> 8) & 0x18)
    return Register(REGISTERS.get(kind, "?%d" % kind), token & 0x7FF)


def _destination(token):
    mask = tuple(i for i in range(4) if ((token >> 16) & 0xF) >> i & 1)
    modifier = (token >> 20) & 0xF
    if (token >> 24) & 0xF:
        raise ValueError("a result shift isn't supported")
    return Operand(_register(token), mask=mask, saturate=bool(modifier & 1), partial=bool(modifier & 2))


def _source(token):
    swizzle = tuple((token >> (16 + 2 * i)) & 3 for i in range(4))
    modifier = SOURCE_MODIFIERS.get((token >> 24) & 0xF)
    if modifier is None:
        raise ValueError("source modifier %d isn't supported" % ((token >> 24) & 0xF))
    return Operand(_register(token), swizzle=swizzle, modifier=modifier)


WITH_DESTINATION = {"mov", "add", "sub", "mad", "mul", "rcp", "rsq", "dp3", "dp4", "min", "max", "slt", "sge", "exp",
                    "log", "lit", "dst", "lrp", "frc", "pow", "crs", "sgn", "abs", "nrm", "sincos", "mova", "texcoord",
                    "texld", "texldl", "texldd", "cmp", "dp2add", "dsx", "dsy", "setp", "m4x4", "m4x3", "m3x4", "m3x3",
                    "m3x2"}


def parse(code):
    """The version string and the instruction list of a shader."""
    words = struct.unpack("<%dI" % (len(code) // 4), code)
    version = "%s_%d_%d" % ("ps" if words[0] >> 16 == 0xFFFF else "vs", (words[0] >> 8) & 0xFF, words[0] & 0xFF)
    instructions, i = [], 1
    while i < len(words):
        token = words[i]
        opcode = token & 0xFFFF
        if opcode == 0xFFFE:  # a comment (the constant table)
            i += 1 + ((token >> 16) & 0x7FFF)
            continue
        if opcode == 0xFFFF:
            break
        length = (token >> 24) & 0xF
        args = words[i + 1:i + 1 + length]
        i += 1 + length
        name = OPCODES.get(opcode, "op%d" % opcode)
        if name == "def":
            values = struct.unpack("<4f", struct.pack("<4I", *args[1:5]))
            instructions.append(Instruction("def", [Operand(_register(args[0]))], values=values))
        elif name == "dcl":
            if _register(args[1]).kind == "s":
                extra = SAMPLER_TYPES.get((args[0] >> 27) & 0xF, "?")
            else:
                usage = args[0] & 0x1F
                extra = "%s%d" % (USAGES[usage] if usage < len(USAGES) else "?", (args[0] >> 16) & 0xF)
            instructions.append(Instruction("dcl", [Operand(_register(args[1]))], extra=extra))
        elif name == "texkill":  # its operand is a register, killed where x, y or z is negative
            instructions.append(Instruction("texkill", [_destination(args[0])]))
        elif name in WITH_DESTINATION:
            extra = ""
            if name in ("texld", "texldl"):
                extra = {0: "", 1: "p", 2: "b"}.get((token >> 16) & 0xFF, "?")
            instructions.append(Instruction(name, [_destination(args[0])] + [_source(a) for a in args[1:]], extra))
        else:
            instructions.append(Instruction(name, [_source(a) for a in args if a >> 31]))
    return version, instructions


def _operand_text(op, destination):
    reg = op.reg
    text = "%s%d" % (reg.kind, reg.number) if reg.kind not in ("oPos", "oDepth") else reg.kind
    if destination:
        if op.mask != (0, 1, 2, 3):
            text += "." + "".join("xyzw"[i] for i in op.mask)
        return text
    swizzle = "".join("xyzw"[i] for i in op.swizzle)
    if swizzle != "xyzw":
        text += "." + (swizzle[0] if swizzle[1:] == swizzle[0] * 3 else swizzle)
    return {"": text, "-": "-" + text, "abs": "abs(%s)" % text, "-abs": "-abs(%s)" % text}[op.modifier]


def text(instruction):
    """One instruction as `mul_sat r0.x, r0.x, c1.y`."""
    if instruction.op == "def":
        return "def %s, %s" % (_operand_text(instruction.operands[0], True),
                               ", ".join("%.9g" % v for v in instruction.values))
    if instruction.op == "dcl":
        return "dcl_%s %s" % (instruction.extra, _operand_text(instruction.operands[0], True))
    name = instruction.op + instruction.extra
    if instruction.op == "texkill":
        parts = [_operand_text(instruction.operands[0], True)]
    elif instruction.op in WITH_DESTINATION:
        destination = instruction.operands[0]
        if destination.saturate:
            name += "_sat"
        parts = [_operand_text(destination, True)] + [_operand_text(o, False) for o in instruction.operands[1:]]
    else:
        parts = [_operand_text(o, False) for o in instruction.operands]
    return "%s %s" % (name, ", ".join(parts))


def disassemble(code):
    version, instructions = parse(code)
    return [version] + [text(i) for i in instructions]


class Killed(Exception):
    """A texkill discarded the pixel."""


class Interpreter:
    """Runs a pixel shader of the plain float subset (mov add sub mad mul rcp min max pow cmp frc exp log lrp dp3
    dp4 nrm texld, absolute and negated sources, _sat) on one pixel, in float32, with each register a 4-vector.

    `inputs` maps a register (`("v", 0)`) to a vector, `constants` the same for `("c", n)` beside the shader's own
    `def`s, and `samplers` maps a sampler number to a function from the coordinates to a texel."""

    def __init__(self, code, inputs, constants, samplers):
        self.version, self.program = parse(code)
        self.registers = {}
        self.registers.update({k: np.array(v, dtype=np.float32) for k, v in inputs.items()})
        self.registers.update({k: np.array(v, dtype=np.float32) for k, v in constants.items()})
        self.samplers = samplers

    def _read(self, op):
        value = self.registers.get((op.reg.kind, op.reg.number))
        if value is None:
            raise KeyError("%s%d read before written" % (op.reg.kind, op.reg.number))
        value = value[list(op.swizzle)]
        if op.modifier in ("abs", "-abs"):
            value = np.abs(value)
        if op.modifier in ("-", "-abs"):
            value = -value
        return value

    def _write(self, op, value):
        register = self.registers.setdefault((op.reg.kind, op.reg.number), np.zeros(4, dtype=np.float32))
        value = np.asarray(value, dtype=np.float32)
        if op.saturate:
            value = np.clip(value, 0, 1)
        for i in op.mask:
            register[i] = value[i]

    def run(self):
        f32 = np.float32
        with np.errstate(all="ignore"):
            for ins in self.program:
                o = ins.op
                if o == "dcl":
                    continue
                if o == "def":
                    self.registers[(ins.operands[0].reg.kind, ins.operands[0].reg.number)] = np.array(ins.values, dtype=f32)
                    continue
                if o == "texkill":
                    reg = ins.operands[0].reg
                    if (self.registers[(reg.kind, reg.number)][:3] < 0).any():
                        raise Killed()
                    continue
                dst = ins.operands[0]
                # (a texld's second source is a sampler, which has no value)
                srcs = [self._read(s) for s in ins.operands[1:] if s.reg.kind != "s"]
                if o == "mov":
                    r = srcs[0]
                elif o == "add":
                    r = srcs[0] + srcs[1]
                elif o == "sub":
                    r = srcs[0] - srcs[1]
                elif o == "mul":
                    r = srcs[0] * srcs[1]
                elif o == "mad":
                    r = srcs[0] * srcs[1] + srcs[2]
                elif o == "rcp":
                    r = f32(1) / srcs[0]
                elif o == "rsq":
                    r = f32(1) / np.sqrt(np.abs(srcs[0]))
                elif o == "min":
                    r = np.minimum(srcs[0], srcs[1])
                elif o == "max":
                    r = np.maximum(srcs[0], srcs[1])
                elif o == "pow":
                    r = np.exp2(srcs[1] * np.log2(np.abs(srcs[0])))
                elif o == "cmp":
                    r = np.where(srcs[0] >= 0, srcs[1], srcs[2])
                elif o == "frc":
                    r = srcs[0] - np.floor(srcs[0])
                elif o == "exp":
                    r = np.exp2(srcs[0])
                elif o == "log":
                    r = np.log2(np.abs(srcs[0]))
                elif o == "lrp":
                    r = srcs[0] * srcs[1] + (f32(1) - srcs[0]) * srcs[2]
                elif o == "dp3":  # the products added in order (a `@` is free to fuse and reorder them)
                    r = np.full(4, (srcs[0][0] * srcs[1][0] + srcs[0][1] * srcs[1][1]) + srcs[0][2] * srcs[1][2], dtype=f32)
                elif o == "dp4":
                    r = np.full(4, ((srcs[0][0] * srcs[1][0] + srcs[0][1] * srcs[1][1]) + srcs[0][2] * srcs[1][2])
                                + srcs[0][3] * srcs[1][3], dtype=f32)
                elif o == "dp2add":
                    r = np.full(4, srcs[0][0] * srcs[1][0] + srcs[0][1] * srcs[1][1] + srcs[2][0], dtype=f32)
                elif o == "nrm":
                    r = np.full(4, 0, dtype=f32)
                    r[:] = srcs[0][0] ** 2 + srcs[0][1] ** 2 + srcs[0][2] ** 2
                    r = srcs[0] / np.sqrt(r)
                elif o == "texld":
                    r = np.asarray(self.samplers[ins.operands[2].reg.number](srcs[0]), dtype=f32)
                else:
                    raise NotImplementedError(text(ins))
                self._write(dst, np.asarray(r, dtype=f32))
        return self.registers[("oC", 0)]
