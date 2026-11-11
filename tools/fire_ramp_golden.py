"""Golden cases for FIRe's gradient ramp, made by running ZOMBI.exe's own code.

    python3 tools/fire_ramp_golden.py <ZOMBI.exe> tools/fire_ramp_golden.txt [--quick]

(about an hour in full, the emulator taking minutes over the squares of a million texels; --quick skips them)

The texture the exe's resource host makes of a gradient (docs/formats/fire.md 8.9) is run under
Unicorn (an x86 emulator; pip install unicorn pefile): the size 0xAB52A0 and the colours 0xAB51D0
-> 0xB48650 (with 0xB04130's length for the radial ones), on invented stops: random ascending
ratios (with equal steps, a stop at 255, a first stop past 0, descending and repeated ratios), random
colours with alpha, one to sixteen stops, linear, radial and focal. The file is the input of
`zd_fire --ramp-check` (tools/regress.sh, fire_ramp), which makes the same textures with the engine's
code and compares the size and every texel (an FNV-1a hash of the texels' dwords). Nothing of the
game's data is in the file. Line format:

    ramp <mode> <count> <ratios, hex bytes> <colours, hex RRGGBBAA each>
    out <width> <height> <status> <fnv1a-64 of the texels' dwords, little endian>
"""
import random
import struct
import sys

from fire_tess_golden import Emu

KEY = 0x30000000
DATA = 0x30100000


def fnv(data):
    h = 0xCBF29CE484222325
    for b in data:
        h = ((h ^ b) * 0x100000001B3) & 0xFFFFFFFFFFFFFFFF
    return h


def make(emu, mode, ratios, colors):
    n = len(ratios)
    key = bytearray(0x58)
    for i in range(16):
        key[i] = ratios[i] if i < n else 0
        c = colors[i] if i < n else (0, 0, 0, 255)
        key[0x10 + i * 4:0x14 + i * 4] = bytes(c)
    key[0x50] = n
    key[0x51] = mode
    struct.pack_into('<I', key, 0x54, mode)
    emu.uc.mem_write(KEY, bytes(key))
    emu.uc.mem_write(KEY + 0x100, b'\0' * 8)
    emu.call(0xAB52A0, [KEY + 0x100, KEY + 0x104], ecx=KEY)
    w, h = struct.unpack('<II', bytes(emu.uc.mem_read(KEY + 0x100, 8)))
    if w == 0 or h == 0 or w > 0x1000 or h > 0x1000:
        return w, h, -99, b''
    emu.uc.mem_write(DATA, struct.pack('<I', 0xFF0000FF) * (w * h))
    emu.call(0xAB51D0, [KEY + 0x200, DATA, w, h, 1], ecx=KEY, limit=400_000_000)
    status = struct.unpack('<i', bytes(emu.uc.mem_read(KEY + 0x200, 4)))[0]
    return w, h, status, bytes(emu.uc.mem_read(DATA, w * h * 4))


def cases(rng, quick):
    out = []
    for _ in range(60 if quick else 400):
        mode = rng.choice([0, 0, 1, 2])
        count = rng.choice([2, 2, 3, 4, 5, 8, 12, 16, 1, 1, 0])
        if count == 0 and mode:
            count = 1  # no stops: 0xAD7FD0 never asks for a ramp, and 0xB48650 then reads what its stack holds
        kind = rng.random()
        if kind < 0.6:  # ascending, spread
            ratios = sorted(rng.sample(range(256), min(count, 256)))
        elif kind < 0.75:  # equal steps
            step = rng.choice([8, 16, 32, 51, 85])
            ratios = [min(255, i * step) for i in range(count)]
        elif kind < 0.85:  # a stop at 255, more after it
            ratios = sorted(rng.sample(range(256), count)) if count else []
            if count > 2:
                ratios[count // 2] = 255
        elif kind < 0.93:  # a first stop past 0, repeats
            ratios = sorted(rng.choice(range(10, 250)) for _ in range(count))
        else:  # descending or unordered
            ratios = [rng.randrange(256) for _ in range(count)]
        colors = []
        for _ in range(count):
            a = 255 if rng.random() < 0.5 else rng.randrange(256)
            colors.append((rng.randrange(256), rng.randrange(256), rng.randrange(256), a))
        if rng.random() < 0.15 and count > 1:  # a gentle ramp: wide texture asked, capped at 1024
            ratios = [0, 1] + [min(255, 2 + i) for i in range(count - 2)] if count > 2 else [0, 255]
            colors = [(0, 0, 0, 255), (255, 255, 255, 255)] + colors[2:]
        out.append((mode, ratios, colors))
    # the extremes
    out.append((0, [0, 255], [(255, 0, 0, 255), (0, 0, 255, 255)]))
    out.append((1, [0, 255], [(255, 255, 255, 255), (0, 0, 0, 0)]))
    out.append((0, [0, 1], [(0, 0, 0, 255), (255, 255, 255, 255)]))
    out.append((1, [0, 1], [(0, 0, 0, 255), (255, 255, 255, 255)]))
    out.append((0, [0, 128, 255], [(255, 0, 0, 255), (0, 255, 0, 128), (0, 0, 255, 0)]))
    return out


def main(exe, path, quick):
    emu = Emu(exe)
    rng = random.Random(0x6A5D)
    lines = []
    for mode, ratios, colors in cases(rng, quick):
        w, h, status, data = make(emu, mode, ratios, colors)
        if w * h > 300000 and quick:  # the emulator takes minutes over a square of a million texels
            continue
        rs = ''.join('%02x' % r for r in ratios) or '-'
        cs = ' '.join('%02x%02x%02x%02x' % c for c in colors) or '-'
        lines.append('ramp %d %d %s %s' % (mode, len(ratios), rs, cs))
        lines.append('out %d %d %d %016x' % (w, h, status, fnv(data)))
    with open(path, 'w') as f:
        f.write('\n'.join(lines) + '\n')
    print(len(lines) // 2, 'cases')


if __name__ == '__main__':
    if len(sys.argv) < 3:
        sys.exit(__doc__)
    main(sys.argv[1], sys.argv[2], '--quick' in sys.argv)
