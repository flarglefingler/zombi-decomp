"""Golden vectors for the sound kits' run-time pieces, made by running ZOMBI.exe's own code under an x86 emulator.

    python3 tools/sound_kit_golden.py <ZOMBI.exe> tools/sound_kit_golden.txt

    zonepoint  0x775940   the random point of an event zone (the sound kits' localizer mode 1, 0x6E0D70), from the
                          zone's shape and flags, its object's transform block and three draws of [0, 1)

The file is the input of `zd_sound --kit-check` (tools/regress.sh, sound_kit), which runs the engine's transcription
(zde::Zone::randomPoint) on the same input and compares the point: the boxes (shapes 1 to 3) to the bit; the sphere
(shape 0) to 1e-5, because the exe's sinf and cosf (the CRT's SSE2 versions) and the host's differ in the last bit.
Line format (floats as hex bits):

    zonepoint <shape> <flags> | <block: m[16] r[16] t[3] block flags> | <shape data: 9 floats> | <3 draws> | <3 results>

The shape data are a sphere's centre and radius (the first four) or a box's centre, t_Min and t_Max (+0x44 of the zone).
Nothing of the game's data is in the file: only numbers the exe's code makes of invented inputs.
"""
import math
import random
import struct
import sys

sys.path.insert(0, __file__.rsplit('/', 1)[0])
from sound_rng_golden import Emu, bits, flt, f32  # noqa: E402
from unicorn import UC_HOOK_CODE  # noqa: E402
from unicorn.x86_const import UC_X86_REG_EIP, UC_X86_REG_ESP, UC_X86_REG_XMM0  # noqa: E402

ZONE_SIZE = 0x1B0


def mat_rows(rng, scale):
    """A rotation (unit rows, as the exe's unscaled block) and the scaled rows (the exe's block at +0)."""
    ax, ay, az = [rng.uniform(-math.pi, math.pi) for _ in range(3)]
    cx, sx, cy, sy, cz, sz = math.cos(ax), math.sin(ax), math.cos(ay), math.sin(ay), math.cos(az), math.sin(az)
    # row i of the exe's block is the object's local axis i in the world
    rot = [
        [cy * cz, cy * sz, -sy],
        [sx * sy * cz - cx * sz, sx * sy * sz + cx * cz, sx * cy],
        [cx * sy * cz + sx * sz, cx * sy * sz - sx * cz, cx * cy],
    ]
    r = [f32(v) for row in rot for v in row + [0.0]]
    r = [r[0], r[1], r[2], 0.0, r[4], r[5], r[6], 0.0, r[8], r[9], r[10], 0.0, 0.0, 0.0, 0.0, 1.0]
    m = list(r)
    if scale:
        for i in range(3):
            for k in range(3):
                m[4 * i + k] = f32(r[4 * i + k] * scale[i])
    return m, r


def libm_hooks(e):
    """0xAA2080 and 0xAA20CC jump through the CRT's dispatch pointers (__libm_sse2_sinf / _cosf), which the start-up
    resolves: not run here. They are replaced by the host's functions (rounded to a float), the call order and arguments
    being what the golden checks."""
    uc = e.uc
    calls = []

    def on_call(uc, address, size, user):
        x = flt(uc.reg_read(UC_X86_REG_XMM0) & 0xFFFFFFFF)
        y = f32(math.sin(x)) if address == 0xAA2080 else f32(math.cos(x))
        calls.append(('sin' if address == 0xAA2080 else 'cos', x))
        uc.reg_write(UC_X86_REG_XMM0, bits(y))
        esp = uc.reg_read(UC_X86_REG_ESP)
        ret = struct.unpack('<I', bytes(uc.mem_read(esp, 4)))[0]
        uc.reg_write(UC_X86_REG_ESP, esp + 4)
        uc.reg_write(UC_X86_REG_EIP, ret)

    uc.hook_add(UC_HOOK_CODE, on_call, begin=0xAA2080, end=0xAA2080)
    uc.hook_add(UC_HOOK_CODE, on_call, begin=0xAA20CC, end=0xAA20CC)
    return calls


def main():
    exe, out = sys.argv[1], sys.argv[2]
    e = Emu(exe)
    calls = libm_hooks(e)
    rng = random.Random(7733)
    lines = []

    owner = e.alloc(0x100)
    block = e.alloc(0x100)
    zone = e.alloc(ZONE_SIZE + 0x40)
    outv = e.alloc(0x40)
    drawv = e.alloc(0x40)
    failures = 0

    for case in range(900):
        shape = rng.choice([0, 1, 1, 1, 2, 3])
        zflags = rng.choice([0, 1, 8, 9])
        scaled = rng.random() < 0.4
        scale = None
        if scaled:
            kind = rng.randrange(3)
            s = f32(rng.uniform(0.4, 2.5))
            scale = [s, s, s] if kind == 0 else [f32(rng.uniform(0.4, 2.5)) for _ in range(3)]
        m, r = mat_rows(rng, scale)
        t = [f32(rng.uniform(-300, 300)) for _ in range(3)]
        bflags = 1 if scaled else 0
        if shape == 0:
            data = [f32(rng.uniform(-5, 5)) for _ in range(3)] + [f32(rng.uniform(0.5, 30))] + [0.0] * 5
        else:
            mn = [f32(rng.uniform(-20, 0)) for _ in range(3)]
            mx = [f32(rng.uniform(0, 20)) for _ in range(3)]
            data = [f32(rng.uniform(-5, 5)) for _ in range(3)] + mn + mx
        draw = [f32(rng.random()) for _ in range(3)]

        # The owner: +0x18 flags (without 0x8000000: no refresh), +0x74 the block; the block: m, r, t, flags
        e.write(owner, b'\0' * 0x100)
        e.write(owner + 0x74, struct.pack('<I', block))
        blk = struct.pack('<16I', *[bits(v) for v in m]) + struct.pack('<16I', *[bits(v) for v in r])
        blk += struct.pack('<3I', *[bits(v) for v in t]) + struct.pack('<I', bflags)
        e.write(block, blk)
        # The zone: +0x20 the owner, +0x32 the shape, +0x34 the flags, +0x44 the shape data, +0x8C its own copy of the
        # block (0x75CEA0 refreshes it for shapes 0 and 1; shapes 2 and 3 keep the identity the constructor made)
        e.write(zone, b'\0' * (ZONE_SIZE + 0x40))
        e.write(zone + 0x20, struct.pack('<I', owner))
        e.write(zone + 0x32, bytes([shape]))
        e.write(zone + 0x34, bytes([zflags]))
        e.write(zone + 0x44, struct.pack('<9I', *[bits(v) for v in data]))
        ident = [1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1]
        e.write(zone + 0x8C, struct.pack('<16I', *[bits(v) for v in ident]) + struct.pack('<16I', *[bits(v) for v in ident]))
        e.write(drawv, struct.pack('<3I', *[bits(v) for v in draw]))
        e.write(outv, b'\0' * 12)
        del calls[:]
        try:
            e.call(0x775940, [outv, drawv], ecx=zone, limit=2000000)
        except Exception as ex:  # the libm dispatch (sphere) may not run under the emulator
            failures += 1
            if failures == 1:
                print('first failure:', ex, 'eip %#x' % e.uc.reg_read(UC_X86_REG_EIP))
            if shape == 0:
                continue
            raise
        res = e.read_u32(outv, 3)
        if shape == 0:
            # sinf(a), cosf(b), cosf(a), cosf(b), sinf(b) with a = draw0 * 2 pi, b = draw1 * 2 pi
            order = [c[0] for c in calls]
            assert order == ['sin', 'cos', 'cos', 'cos', 'sin'], order
        lines.append('zonepoint %d %d | %s | %s | %s | %s' % (
            shape, zflags,
            ' '.join('%08X' % bits(v) for v in m + r + t) + ' %d' % bflags,
            ' '.join('%08X' % bits(v) for v in data),
            ' '.join('%08X' % bits(v) for v in draw), ' '.join('%08X' % v for v in res)))
    with open(out, 'w') as f:
        f.write('\n'.join(lines) + '\n')
    print('%d zonepoint lines (%d sphere runs the emulator could not make)' % (len(lines), failures))


if __name__ == '__main__':
    main()
