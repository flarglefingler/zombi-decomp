"""Golden cases for FIRe's number arithmetic and conversions, made by running ZOMBI.exe's own code.

    python3 tools/fire_number_golden.py <ZOMBI.exe> tools/fire_number_golden.txt [--quick]

FIRe computes its ActionScript numbers in the x87's registers (docs/formats/fire.md 8.11), at the
precision the control word holds: 64 bits inside FIRe's own calls (0xABFC30, 0xACD3C0), and what the
thread had outside them (24 bits, once Direct3D has been created). The exe's number formatter
(0xAF2E10), its decimal parser (0xAF3340) and its power-of-ten scaler (0xAFBE50) are run under Unicorn
(an x86 emulator; pip install unicorn pefile) at each of the three precisions, on invented numbers,
and the elementary operations (FADD, FSUB, FMUL, FDIV on two doubles, as the dispatcher does them:
0xB23500, 0xB24A00, 0xB247B0, 0xB23D30) as one instruction each. The file is the input of
`zd_fire --number-check` (tools/regress.sh, fire_number), which runs the engine's x87 and its
conversions on the same inputs and compares every result. Nothing of the game's data is in the file.
Line format (pc is 24, 53 or 64):

    fmt <pc> <double bits, 16 hex>              out <the text>
    parse <pc> <strict 0/1> <the text, hex>     out <ok 0/1> <double bits>
    op <pc> <add|sub|mul|div> <a bits> <b bits> out <double bits> <80-bit register, 20 hex>
    scale <pc> <n> <double bits>                out <80-bit register, 20 hex>
    ftol <pc> <double bits>                     out <int, hex>
"""
import math
import random
import struct
import sys

from fire_tess_golden import Emu
from unicorn.x86_const import *

CW = {24: 0x7F, 53: 0x27F, 64: 0x37F}
STUB = 0x7F000100      # frexp (msvcrt), replaced
CODE = 0x40000000      # the operation thunks
DATA = 0x40010000


def bits(x):
    return struct.unpack('<Q', struct.pack('<d', x))[0]


def dbl(b):
    return struct.unpack('<d', struct.pack('<Q', b))[0]


class Num:
    def __init__(self, exe):
        self.e = e = Emu(exe)
        self.uc = uc = e.uc
        self.captured = []
        e.hook(0xB31E20, self._assign)
        e.hook(0xC39540, lambda em: e.alloc(0x100))
        e.hook(0xC39530, lambda em: 0)
        uc.mem_write(0xDB80C8, struct.pack('<I', 1))  # __ftol2_sse's SSE2 flag, set on any machine of the time
        uc.mem_write(STUB, bytes([0xDD, 0x44, 0x24, 0x04, 0xC3]))  # fld qword [esp+4]; ret

        def frexp(em):
            esp = uc.reg_read(UC_X86_REG_ESP)
            x = struct.unpack('<d', bytes(uc.mem_read(esp + 4, 8)))[0]
            uc.mem_write(em.r32(esp + 12), struct.pack('<i', math.frexp(x)[1]))
        e.probes[STUB] = frexp
        uc.mem_write(0xC5E5A4, struct.pack('<I', STUB))
        uc.mem_map(CODE, 0x20000)
        self.ops = {}
        # fld qword [DATA]; f<op> qword [DATA+8]; fst qword [DATA+16]; fstp tbyte [DATA+32]; ret
        for name, op in (('add', 0x05), ('mul', 0x0D), ('sub', 0x25), ('div', 0x35)):
            a = CODE + 0x100 * len(self.ops)
            code = bytes([0xDD, 0x05]) + struct.pack('<I', DATA) + bytes([0xDC, op]) + struct.pack('<I', DATA + 8)
            code += bytes([0xDD, 0x15]) + struct.pack('<I', DATA + 16)
            code += bytes([0xDB, 0x3D]) + struct.pack('<I', DATA + 32) + bytes([0xC3])
            uc.mem_write(a, code)
            self.ops[name] = a
        # push [DATA+4]; push [DATA]; push [DATA+12]; call 0xAFBE50; add esp,12; fstp tbyte [DATA+32]; ret
        a = CODE + 0x1000
        code = bytes([0xFF, 0x35]) + struct.pack('<I', DATA + 4) + bytes([0xFF, 0x35]) + struct.pack('<I', DATA)
        code += bytes([0xFF, 0x35]) + struct.pack('<I', DATA + 12)
        call_at = a + len(code)
        code += bytes([0xE8]) + struct.pack('<i', 0xAFBE50 - (call_at + 5))
        code += bytes([0x83, 0xC4, 0x0C, 0xDB, 0x3D]) + struct.pack('<I', DATA + 32) + bytes([0xC3])
        uc.mem_write(a, code)
        self.scale_thunk = a

    def _assign(self, em):
        p = em.arg(1)
        s = bytearray()
        while em.r8(p + len(s)):
            s.append(em.r8(p + len(s)))
        copy = self.e.alloc(len(s) + 16)
        self.uc.mem_write(copy, bytes(s) + b'\0')
        return copy

    def setcw(self, pc):
        self.uc.reg_write(UC_X86_REG_FPCW, CW[pc])

    def fmt(self, pc, x):
        self.setcw(pc)
        b = bits(x)
        p = self.e.call(0xAF2E10, [self.e.alloc(0x40), b & 0xFFFFFFFF, b >> 32])  # the text, allocated: the return value
        s = bytearray()
        while self.e.r8(p + len(s)):
            s.append(self.e.r8(p + len(s)))
        return s.decode('latin1')

    def parse(self, pc, text, strict):
        self.setcw(pc)
        e = self.e
        buf = e.alloc(len(text) + 16)
        self.uc.mem_write(buf, text + b'\0')
        out = e.alloc(16)
        self.uc.mem_write(out, b'\0' * 8)
        ok = e.call(0xAF3340, [buf, out, strict]) & 0xFF
        return ok, struct.unpack('<Q', bytes(self.uc.mem_read(out, 8)))[0]

    def op(self, pc, name, a, b):
        self.setcw(pc)
        self.uc.mem_write(DATA, struct.pack('<QQ', a, b))
        self.e.call(self.ops[name], [])
        r = struct.unpack('<Q', bytes(self.uc.mem_read(DATA + 16, 8)))[0]
        return r, bytes(self.uc.mem_read(DATA + 32, 10))

    def scale(self, pc, n, a):
        self.setcw(pc)
        self.uc.mem_write(DATA, struct.pack('<Q', a) + struct.pack('<i', n))
        self.uc.mem_write(DATA + 12, struct.pack('<i', n))
        self.e.call(self.scale_thunk, [])
        return bytes(self.uc.mem_read(DATA + 32, 10))

    def ftol(self, pc, a):
        self.setcw(pc)
        self.uc.mem_write(DATA, struct.pack('<Q', a))
        # fld qword [DATA]; call 0xAA23A0 (pops it); ret
        a_ = CODE + 0x2000
        code = bytes([0xDD, 0x05]) + struct.pack('<I', DATA)
        call_at = a_ + len(code)
        code += bytes([0xE8]) + struct.pack('<i', 0xAA23A0 - (call_at + 5)) + bytes([0xC3])
        self.uc.mem_write(a_, code)
        return self.e.call(a_, [])


def interesting(rng, quick):
    """Doubles that scripts make: small integers and decimals, percentages, times, and the awkward ones"""
    out = []
    edge = [0.0, -0.0, 1.0, -1.0, 0.5, 0.1, 0.2, 0.3, 0.7, 1 / 3, 2 / 3, 1e-5, 9.99999e-6, 1e-6, 1.5e-7, 123456.789,
            999999999999999.0, 999999999999999.9, 1e15, 1e15 + 0.5, 1e16, 1e21, 1e22, 1e23, 1.7976931348623157e308,
            5e-324, 2.2250738585072014e-308, 2147483647.0, 2147483648.0, -2147483648.0, -2147483649.0,
            4294967295.0, 4294967296.0, 268435455.0, 268435456.0, 1e100, 1e-100, 1e300, 1e-300, 255.0, 0.999999999999999,
            0.9999999999999999, 99999.99999999999, 1234567890123456789.0, 0.1 + 0.2, 100 * 1.1, 4.35 * 100, 1.005 * 1000]
    out += edge
    out += [-x for x in edge if x]
    for _ in range(300 if quick else 1000):
        k = rng.random()
        if k < 0.15:
            out.append(float(rng.randint(-100000, 100000)))
        elif k < 0.40:
            digits = rng.randint(1, 15)
            v = rng.randint(0, 10 ** digits)
            out.append(v / 10 ** rng.randint(0, 12) * rng.choice([1, -1]))
        elif k < 0.55:
            out.append(rng.random() * 10 ** rng.randint(-8, 20))
        elif k < 0.65:
            out.append(rng.randint(1, 1 << 40) / (1 << rng.randint(0, 30)))
        elif k < 0.75:
            out.append(round(rng.random() * 100, rng.randint(0, 6)))
        elif k < 0.85:
            out.append(rng.randint(0, 3600000) / 1000.0)
        else:
            b = rng.getrandbits(64)
            v = dbl(b)
            if math.isfinite(v):
                out.append(v)
    return out


def numtext(rng, quick):
    out = [b'0', b'1', b'-1', b'.5', b'5.', b'-.5', b'+.5', b'1e5', b'1E5', b'1e+5', b'1e-5', b'1e', b'1e+', b'e5', b'.', b'',
           b'  12', b'\t\r\n7', b'12abc', b'1.5.5', b'0.1', b'0.7', b'0.70000', b'0.30000000000000004', b'3.14159265358979323846',
           b'123456789012345678901234567890', b'1' + b'0' * 30, b'0.' + b'0' * 30 + b'1', b'1e308', b'1e309', b'1e-320',
           b'4294967296', b'9007199254740993', b'9007199254740992.5', b'-0', b'+0', b'00012', b'0x10', b'1_000', b'-', b'+']
    for _ in range(200 if quick else 700):
        n = rng.randint(1, 20)
        s = ''.join(rng.choice('0123456789') for _ in range(n))
        if rng.random() < 0.5:
            p = rng.randint(0, n)
            s = s[:p] + '.' + s[p:]
        if rng.random() < 0.2:
            s += rng.choice('eE') + rng.choice(['', '+', '-']) + str(rng.randint(0, 30))
        if rng.random() < 0.2:
            s = rng.choice('+-') + s
        if rng.random() < 0.05:
            s += rng.choice(['x', ' ', 'a', '..'])
        out.append(s.encode())
    return out


def main():
    exe, outfile = sys.argv[1], sys.argv[2]
    quick = '--quick' in sys.argv
    rng = random.Random(0xF1E0)
    n = Num(exe)
    lines = []
    vals = interesting(rng, quick)
    for pc in (24, 53, 64):
        for x in vals:
            lines.append('fmt %d %016x' % (pc, bits(x)))
            lines.append('out ' + n.fmt(pc, x))
        for t in numtext(rng, quick):
            for strict in (1, 0):
                ok, b = n.parse(pc, t, strict)
                lines.append('parse %d %d %s' % (pc, strict, t.hex() or '-'))
                lines.append('out %d %016x' % (ok, b if ok else 0))
        ops = vals[:]
        rng.shuffle(ops)
        pairs = [(vals[i], ops[i]) for i in range(len(vals))]
        pairs += [(rng.random() * 10 ** rng.randint(-5, 9), rng.random() * 10 ** rng.randint(-5, 9)) for _ in range(len(vals) // 2)]
        pairs += [(float(rng.randint(-1000, 1000)) / rng.choice([1, 10, 100, 1000]), float(rng.randint(1, 1000)) / rng.choice([1, 10, 100]))
                  for _ in range(len(vals) // 2)]
        for a, b in pairs:
            for name in ('add', 'sub', 'mul', 'div'):
                r, ext = n.op(pc, name, bits(a), bits(b))
                lines.append('op %d %s %016x %016x' % (pc, name, bits(a), bits(b)))
                lines.append('out %016x %s' % (r, ext.hex()))
        for k in range(-330 if not quick else -40, 330 if not quick else 40):
            for x in (1.0, 7.0, 123.0, 0.1):
                lines.append('scale %d %d %016x' % (pc, k, bits(x)))
                lines.append('out ' + n.scale(pc, k, bits(x)).hex())
        for x in vals[:400]:
            r = n.ftol(pc, bits(x))
            lines.append('ftol %d %016x' % (pc, bits(x)))
            lines.append('out %08x' % (r & 0xFFFFFFFF))
    with open(outfile, 'w') as f:
        f.write('\n'.join(lines) + '\n')
    print(len(lines) // 2, 'cases')


if __name__ == '__main__':
    main()
