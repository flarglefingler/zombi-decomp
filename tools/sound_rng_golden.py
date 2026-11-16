"""Golden vectors for SLib's random draws and gain tables, made by running ZOMBI.exe's own code.

    python3 tools/sound_rng_golden.py <ZOMBI.exe> tools/sound_rng_golden.txt

The exe's shared random table (DAT_00DB9360, 2,048 floats, filled by 0xB75A30 from the 17-bit
generator) is made by running that function under Unicorn (an x86 emulator; pip install unicorn
pefile numpy), then the draws SLib makes from it, each with the cursor (DAT_00DBB360) set to a
given start:

    weighted  0x5CA5E0  a slot of [from, to) by weights (and whether it drew at all)
    pick      0x5EB6F0  the child of a random multi-player, from its u16 totals
    delay     0x5C9510  a file's start delay
    pitch     0x5F6C10  a pitch insert's value, and the resource's last value it stores
    mb        0x5C2C30  a linear gain as millibels (the table of 256 steps)
    log10     0x5C4BB0  log10 of a gain by the 512-entry table (the attenuation's)

The file is the input of `zd_sound --rng-check` (tools/regress.sh, sound_rng), which runs the engine's
transcription (Sound/SLib/Resources/RandomDraws.cpp) on the same input with the same table and compares every
result and the cursor after it, to the bit. Line format (floats as hex bits):

    table <first 8 table values>  <the sum of all 2,048 as a double's hex>
    weighted <cursor> <from> <to> <n> <n weights> | <return> <cursor after>
    pick <cursor> <n> <n totals> | <return> <cursor after>
    delay <cursor> <delay> <deltaDelay> | <result> <cursor after>
    pitch <cursor> <ratio> <max> <min> <last> | <new last> <cursor after>
    mb <gain> | <millibels>
    log10 <x> | <result>

Nothing of the game's data is in the file: only numbers the exe's code makes of invented inputs.
"""
import random
import struct
import sys

import pefile
from unicorn import Uc, UC_ARCH_X86, UC_MODE_32, UC_PROT_ALL
from unicorn.x86_const import *

STACK_TOP = 0x20000000
STACK_SIZE = 0x100000
HEAP = 0x30000000
RET = 0x7F000000
FP_OUT = HEAP + 0xF000  # where the stub stores the x87 result

TABLE = 0xDB9360
CURSOR = 0xDBB360


class Emu:
    def __init__(self, exe):
        pe = pefile.PE(exe)
        self.base = pe.OPTIONAL_HEADER.ImageBase
        self.uc = Uc(UC_ARCH_X86, UC_MODE_32)
        uc = self.uc
        size = (pe.OPTIONAL_HEADER.SizeOfImage + 0xFFF) & ~0xFFF
        uc.mem_map(self.base, size, UC_PROT_ALL)
        for sec in pe.sections:
            uc.mem_write(self.base + sec.VirtualAddress, sec.get_data())
        uc.mem_map(STACK_TOP - STACK_SIZE, STACK_SIZE, UC_PROT_ALL)
        uc.mem_map(HEAP, 0x100000, UC_PROT_ALL)
        uc.mem_map(RET, 0x1000, UC_PROT_ALL)
        # fstp dword ptr [FP_OUT] ; hlt : the x87 result of the functions that return a float
        uc.mem_write(RET, b'\xd9\x1d' + struct.pack('<I', FP_OUT) + b'\xf4')
        try:
            uc.reg_write(UC_X86_REG_CR0, uc.reg_read(UC_X86_REG_CR0) & ~4 | 2)
            uc.reg_write(UC_X86_REG_CR4, uc.reg_read(UC_X86_REG_CR4) | 0x600)
        except Exception:
            pass
        self.heap_top = HEAP

    def alloc(self, nbytes, align=16):
        self.heap_top = (self.heap_top + align - 1) & ~(align - 1)
        p = self.heap_top
        self.heap_top += nbytes
        return p

    def write(self, addr, data):
        self.uc.mem_write(addr, data)

    def read_u32(self, addr, n=1):
        v = struct.unpack('<%dI' % n, bytes(self.uc.mem_read(addr, 4 * n)))
        return v[0] if n == 1 else list(v)

    def call(self, addr, args, ecx=None, limit=200000):
        uc = self.uc
        sp = (STACK_TOP - 0x1000) & ~0xF
        for a in reversed(args):
            sp -= 4
            uc.mem_write(sp, struct.pack('<I', a & 0xFFFFFFFF))
        sp -= 4
        uc.mem_write(sp, struct.pack('<I', RET))
        uc.reg_write(UC_X86_REG_ESP, sp)
        uc.reg_write(UC_X86_REG_EBP, 0)
        if ecx is not None:
            uc.reg_write(UC_X86_REG_ECX, ecx)
        uc.reg_write(UC_X86_REG_MXCSR, 0x1F80)
        uc.emu_start(addr, RET + 6, count=limit)
        return uc.reg_read(UC_X86_REG_EAX)


def bits(x):
    return struct.unpack('<I', struct.pack('<f', x))[0]


def flt(b):
    return struct.unpack('<f', struct.pack('<I', b))[0]


def f32(x):
    return flt(bits(x))


def main():
    exe, out = sys.argv[1], sys.argv[2]
    e = Emu(exe)
    rng = random.Random(5150)

    # The table: the exe's own fill (0xB75A30), from the generator's initial state in .data
    e.call(0xB75A30, [])
    table = e.read_u32(TABLE, 2048)
    lines = ['table ' + ' '.join('%08X' % v for v in table[:8]) + ' %08X' % (sum(table) & 0xFFFFFFFF)]

    def at(cursor):
        e.write(CURSOR, struct.pack('<I', cursor))

    def cursor_after():
        return e.read_u32(CURSOR)

    def starts():
        return [0, 1, 2047, 2048, 2049, rng.randrange(0, 5000), rng.randrange(0, 5000), rng.randrange(0, 1 << 20)]

    # 0x5CA5E0: weights in many shapes, ranges from a sum's every branch (8-wide, 4-wide, single)
    weights_heap = e.alloc(4 * 64)
    for case in range(400):
        n = rng.choice([0, 1, 2, 3, 4, 5, 7, 8, 9, 12, 15, 16, 17, 23, 31, 33, 40])
        kind = rng.randrange(6)
        if kind == 0:
            w = [rng.choice([0.0, 50.0, 100.0]) for _ in range(n)]
        elif kind == 1:
            w = [f32(rng.uniform(0, 100)) for _ in range(n)]
        elif kind == 2:
            w = [f32(rng.uniform(0, 0.05)) for _ in range(n)]
        elif kind == 3:
            w = [f32(rng.uniform(0, 1)) for _ in range(n)]
        elif kind == 4:
            w = [rng.choice([0.0, 0.0, 0.0, 1.0, 20.0]) for _ in range(n)]
        else:
            w = [f32(rng.uniform(0.001, 1e6)) for _ in range(n)]
        w.append(0.0)  # the one the exe's loop reads past the range is memory it doesn't own; take it as 0
        frm = rng.randrange(0, n + 1) if n and rng.random() < 0.4 else 0
        to = n if rng.random() < 0.6 else rng.randrange(frm, n + 1)
        e.write(weights_heap, struct.pack('<%dI' % len(w), *[bits(x) for x in w]))
        for c0 in starts()[:3]:
            at(c0)
            ret = e.call(0x5CA5E0, [weights_heap, frm, to])
            ret = struct.unpack('<i', struct.pack('<I', ret))[0]
            lines.append('weighted %d %d %d %d %s | %d %d' % (
                c0, frm, to, n, ' '.join('%08X' % bits(x) for x in w[:n]), ret, cursor_after()))

    # 0x5EB6F0: this +0x10 the count, +0x1C the mode (1), +0x20 the totals
    this = e.alloc(0x40)
    totals_heap = e.alloc(2 * 16)
    for case in range(150):
        n = rng.choice([0, 1, 2, 3, 3, 4, 5, 8])
        kind = rng.randrange(4)
        if kind == 0:
            t = [50 * (i + 1) for i in range(n)]
        elif kind == 1:
            t = sorted(rng.randrange(0, 200) for _ in range(n))
        elif kind == 2:
            t = [30 * (i + 1) if i + 1 < n else 100 for i in range(n)]
        else:
            t = sorted(rng.randrange(0, 65535) for _ in range(n))
        e.write(this + 0x10, struct.pack('<I', n))
        e.write(this + 0x1C, struct.pack('<I', 1))
        e.write(this + 0x20, struct.pack('<I', totals_heap))
        e.write(totals_heap, struct.pack('<%dH' % len(t), *t))
        for c0 in starts()[:3]:
            at(c0)
            ret = e.call(0x5EB6F0, [], ecx=this)
            lines.append('pick %d %d %s | %d %d' % (c0, n, ' '.join(str(x) for x in t), ret, cursor_after()))

    # 0x5C9510: this +0x1C the file descriptors (0x18 apart: +8 f_Delay, +0xC f_DeltaDelay), the index
    descs = e.alloc(0x18 * 4)
    this = e.alloc(0x40)
    e.write(this + 0x1C, struct.pack('<I', descs))
    for case in range(200):
        delay = rng.choice([0.0, 0.0, f32(rng.uniform(0, 2)), f32(rng.uniform(-1, 1))])
        delta = rng.choice([0.0, f32(rng.uniform(0, 1)), f32(rng.uniform(0, 3))])
        index = rng.randrange(0, 4)
        e.write(descs + 0x18 * index + 8, struct.pack('<II', bits(delay), bits(delta)))
        for c0 in starts()[:2]:
            at(c0)
            e.write(FP_OUT, struct.pack('<I', 0xDEADBEEF))
            e.call(0x5C9510, [index], ecx=this)
            lines.append('delay %d %d %08X %08X | %08X %d' % (
                c0, index, bits(delay), bits(delta), e.read_u32(FP_OUT), cursor_after()))

    # 0x5F6C10: this +0xC the ratio, +0x10 the upper and +0x14 the lower factor, +0x18 the last value
    this = e.alloc(0x40)
    for case in range(300):
        lo = f32(rng.uniform(0.5, 1.0))
        span = rng.choice([0.0, f32(rng.uniform(0, 0.02)), f32(rng.uniform(0.02, 0.2)), f32(rng.uniform(0.2, 1.0))])
        hi = f32(lo + span)
        ratio = rng.choice([1.0, f32(rng.uniform(0.5, 2.0))])
        last = rng.choice([1.0, f32(rng.uniform(lo - 0.1, hi + 0.1)), hi, lo])
        e.write(this + 0xC, struct.pack('<IIII', bits(ratio), bits(hi), bits(lo), bits(last)))
        for c0 in starts()[:3]:
            at(c0)
            e.write(this + 0x18, struct.pack('<I', bits(last)))
            e.call(0x5F6C10, [], ecx=this)
            lines.append('pitch %d %08X %08X %08X %08X | %08X %d' % (
                c0, bits(ratio), bits(hi), bits(lo), bits(last), e.read_u32(this + 0x18), cursor_after()))

    # 0x5C2C30: a float on the stack, an int back
    def linear_to_mb(gain):
        return struct.unpack('<i', struct.pack('<I', e.call(0x5C2C30, [bits(gain)])))[0]

    gains = [0.0, 1e-6, 9e-6, 1e-5, 1.2e-5, 2e-5, 0.0078125, 1.0, 1.99, 1.9921, 1.99218, 1.99219, 1.9922, 2.0, 3.0]
    for k in range(0, 256):
        base = f32(k / 128.0)
        gains += [base, flt(bits(base) + 1), flt(max(bits(base) - 1, 0))]
    for _ in range(1500):
        gains.append(f32(rng.uniform(0, 2.1)))
    for _ in range(500):
        gains.append(f32(10 ** rng.uniform(-5.5, 0.4)))
    for g in gains:
        lines.append('mb %08X | %d' % (bits(g), linear_to_mb(g)))

    # 0x5C4BB0: a float on the stack, an x87 float back
    xs = [1.0, 0.99, 0.5, 0.1, 0.01, 0.0076314984, 0.0076314, 0.0077, 0.005, 1e-9, 1.5, 2.0]
    for k in range(0, 512, 3):
        x = 1 - k * 0.9 / 255 if k < 256 else 0.1 * 0.99 ** (k - 255)
        xs += [f32(x), flt(bits(f32(x)) + 1), flt(bits(f32(x)) - 1)]
    for _ in range(1500):
        xs.append(f32(rng.uniform(0.007, 1.05)))
    for _ in range(500):
        xs.append(f32(10 ** rng.uniform(-2.3, 0.02)))
    for x in xs:
        e.write(FP_OUT, struct.pack('<I', 0xDEADBEEF))
        e.call(0x5C4BB0, [bits(x)])
        lines.append('log10 %08X | %08X' % (bits(x), e.read_u32(FP_OUT)))

    open(out, 'w').write('\n'.join(lines) + '\n')
    print(len(lines), 'lines')


if __name__ == '__main__':
    main()
