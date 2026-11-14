"""Golden vectors for the particle systems' volume, made by running ZOMBI.exe's own code.

    python3 tools/particle_volume_golden.py <ZOMBI.exe> tools/particle_volume_golden.txt

The particle system's render item (the PAR modifier's +0x40) keeps a box that 0x538730 makes from its
emitters (docs/formats/vfx.md, The volume): each emitter's .pam box (+0x24 and +0x30 of the object at the
emitter's +0x30) has its eight corners carried by the element's transform block (the first matrix's three rows
at the emitter's +0x184, +0x194, +0x1A4 and the translation at +0x204) and the union of them all is the item's
box (+0x190 min, +0x19C max). The preparation (0x7E9B60 -> 0x538C70) hands the box to the volume object (0xB6EF90's,
vt+4 = 0xB6FCC0 -> 0xB6FBC0): centre = (min + max) * 0.5, half = max - centre. This runs 0x538730 and 0xB6FCC0
under Unicorn (an x86 emulator; pip install unicorn pefile numpy, as for tools/motion_pairs_golden.py, whose
emulator this uses) on invented emitters, with lists that hold empty slots and emitters without a .pam, boxes with
min above max, scaled, mirrored and flattened transforms, huge translations and no list at all, and writes one
line a case:

    B <slots> <slot>... | <box: min 3, max 3> | <volume: centre 3, half 3>
    slot: - (an empty slot) | N (an emitter whose +0x30 is null) | E <rows 9> <translation 3> <lo 3> <hi 3>

(floats as hex bits). The file is the input of `zd_dump --check-particle-volume` (tools/regress.sh,
particle_volume), which runs the engine's vfx::itemBox and vfx::boxVolume on the same emitters and compares every
float to the bit. Nothing of the game's data is in the file: only numbers the exe's code makes of invented boxes.
"""
import os
import random
import struct
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from motion_pairs_golden import Emu  # the same Unicorn harness

rng = random.Random(0x538730)

ITEM_BOX = 0x184


def bits(x):
    return struct.unpack('<I', struct.pack('<f', x))[0]


def hx(vals):
    return ' '.join('%08X' % bits(v) for v in vals)


def rnd_value(scale):
    r = rng.randrange(12)
    if r == 0:
        return 0.0
    if r == 1:
        return float(rng.choice([-1, 1]))
    if r == 2:
        return rng.uniform(-1e4, 1e4)
    return rng.uniform(-scale, scale)


def rand_matrix():
    mode = rng.randrange(6)
    if mode == 0:  # identity
        return [1, 0, 0, 0, 1, 0, 0, 0, 1]
    if mode == 1:  # scaled
        s = [rng.uniform(0.1, 4) for _ in range(3)]
        return [s[0], 0, 0, 0, s[1], 0, 0, 0, s[2]]
    if mode == 2:  # mirrored
        return [-1, 0, 0, 0, 1, 0, 0, 0, 1]
    if mode == 3:  # flat
        return [1, 0, 0, 0, 0, 0, 0, 0, 1]
    return [rng.uniform(-1.5, 1.5) for _ in range(9)]


def rand_emitter():
    rows = [float(v) for v in rand_matrix()]
    t = [rnd_value(30) for _ in range(3)]
    lo = [rnd_value(5) for _ in range(3)]
    hi = [rnd_value(5) for _ in range(3)]
    if rng.randrange(3):  # usually min below max, as the files have them
        lo, hi = [min(a, b) for a, b in zip(lo, hi)], [max(a, b) for a, b in zip(lo, hi)]
    return rows, t, lo, hi


def case(e, slots):
    """slots: list of None (empty), 'N' or (rows, t, lo, hi). Returns the line."""
    e.heap_top = 0x30000000  # the harness's heap again (a case needs a few KB; its cells are all written below or zero)
    e.uc.mem_write(e.heap_top, bytes(0x4000))
    item = e.alloc(0x300)
    list_addr = e.alloc(max(4, 4 * len(slots))) if slots else 0
    for i, slot in enumerate(slots):
        if slot is None:
            e.write_u32(list_addr + 4 * i, [0])
            continue
        em = e.alloc(0x300)
        e.write_u32(list_addr + 4 * i, [em])
        if slot == 'N':
            continue
        rows, t, lo, hi = slot
        pam = e.alloc(0x40)
        e.write_u32(em + 0x30, [pam])
        e.write_floats(pam + 0x24, lo + hi)
        e.write_floats(em + 0x184, rows[0:3])
        e.write_floats(em + 0x194, rows[3:6])
        e.write_floats(em + 0x1A4, rows[6:9])
        e.write_floats(em + 0x204, t)
    e.write_u32(item + 0x154, [1])
    e.write_u32(item + 0x158, [len(slots)])
    e.write_u32(item + 0x160, [list_addr])
    e.call(0x538730, [], ecx=item)
    box = e.read_floats(item + ITEM_BOX, 9)
    vol = e.alloc(0x40)
    e.call(0xB6EF90, [], ecx=vol)  # the volume object's constructor
    e.call(0xB6FCC0, [item + ITEM_BOX], ecx=vol)  # vt+4
    centre = e.read_floats(vol + 0x10, 3)
    half = e.read_floats(vol + 0x20, 3)
    parts = ['B', str(len(slots))]
    for slot in slots:
        if slot is None:
            parts.append('-')
        elif slot == 'N':
            parts.append('N')
        else:
            rows, t, lo, hi = slot
            parts.append('E ' + hx(rows + t + lo + hi))
    return ' '.join(parts) + ' | ' + hx(box[3:9]) + ' | ' + hx(centre + half)


def main(exe, out):
    e = Emu(exe)
    lines = []
    lines.append(case(e, []))  # no list: the unit box
    for _ in range(3000):
        n = rng.choice([1, 1, 1, 2, 2, 3, 4, 6, 9, 12])
        slots = []
        for _ in range(n):
            r = rng.randrange(10)
            slots.append(None if r == 0 else 'N' if r == 1 else rand_emitter())
        lines.append(case(e, slots))
    # one emitter alone with every kind of matrix, the identity first
    for _ in range(300):
        lines.append(case(e, [rand_emitter()]))
    with open(out, 'w') as f:
        f.write('\n'.join(lines) + '\n')
    print(len(lines), 'cases')


if __name__ == '__main__':
    main(sys.argv[1], sys.argv[2])
