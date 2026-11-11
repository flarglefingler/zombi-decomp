"""Golden vectors for the view's list sort, made by running ZOMBI.exe's own code.

    python3 tools/render_sort_golden.py <ZOMBI.exe> tools/render_sort_golden.txt

The exe sorts every draw list of a view with 0x4A6BA0 (docs/formats/render_order.md, 3): fewer than
60 entries by the exchange sort 0x4A6C30 (not stable), 60 or more by the four byte passes 0x4A7860,
0x4A7790, 0x4A7930 and 0x4A7A00. This runs those routines under Unicorn (an x86 emulator; pip
install unicorn pefile) on random keys with many equal ones (the ties are what the order is
for), 20-byte entries as the list's (the key at +0xC, the item at +0x10; here the entry's index),
and writes one line a case:

    <count> <keys as hex> | <the items' indices in the sorted order>

The file is the input of `zd_dump <Data> --check-render-sort <file>` (tools/regress.sh,
render_sort), which runs the engine's sort on the same keys and compares every order. Nothing of
the game's data is in the file: only the order the exe's code makes of invented numbers.
"""
import os
import random
import struct
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from motion_pairs_golden import Emu  # the same Unicorn harness

rng = random.Random(0x4A9F40)


def sort_case(e, keys):
    n = len(keys)
    list_addr = e.alloc(n * 0x14)
    tmp_addr = e.alloc(n * 0x14)
    for i, k in enumerate(keys):
        e.uc.mem_write(list_addr + i * 0x14, struct.pack('<5I', 0, 0, 0, k, i))
    if n < 60:
        # 0x4A6BA0 -> 0x4A6C30(list, tmp, n, x): the sorted entries are written to tmp, then memcpy'd back
        # to the list (the CALL at 0x4A6D29, an import the harness has no stub for: stopped there)
        e.uc.mem_write(0x4A6D29, b'\xe9' + struct.pack('<i', 0x7F000000 - (0x4A6D29 + 5)))
        e.call(0x4A6C30, [list_addr, tmp_addr, n, 0])
        list_addr = tmp_addr
    else:
        # 0x4A6BA0: the four passes, entries going list -> tmp -> list -> tmp -> list
        e.call(0x4A7860, [n, list_addr, tmp_addr, 0])
        e.call(0x4A7790, [n, tmp_addr, list_addr, 0])
        e.call(0x4A7930, [n, list_addr, tmp_addr, 0])
        e.call(0x4A7A00, [n, tmp_addr, list_addr, 0])
    out = []
    for i in range(n):
        out.append(struct.unpack('<I', bytes(e.uc.mem_read(list_addr + i * 0x14 + 0x10, 4)))[0])
    return out


def random_keys(n):
    mode = rng.randrange(4)
    if mode == 0:  # few distinct values: ties everywhere
        pool = [rng.getrandbits(32) for _ in range(max(2, n // 6))]
        return [rng.choice(pool) for _ in range(n)]
    if mode == 1:  # a ZList in the top three bits and a depth below it
        return [(rng.randrange(8) << 29) | (rng.randrange(0, 1 << 12) << 3) for _ in range(n)]
    if mode == 2:  # all equal
        v = rng.getrandbits(32)
        return [v] * n
    return [rng.getrandbits(32) for _ in range(n)]


def main():
    e = Emu(sys.argv[1])
    lines = []
    sizes = [2, 3, 4, 5, 7, 12, 31, 58, 59, 60, 61, 64, 100, 257]
    for n in sizes:
        for _ in range(8):
            keys = random_keys(n)
            order = sort_case(e, keys)
            lines.append(f"{n} " + ' '.join(f"{k:08X}" for k in keys) + ' | ' + ' '.join(str(i) for i in order))
    for _ in range(60):
        n = rng.randrange(2, 140)
        keys = random_keys(n)
        order = sort_case(e, keys)
        lines.append(f"{n} " + ' '.join(f"{k:08X}" for k in keys) + ' | ' + ' '.join(str(i) for i in order))
    open(sys.argv[2], 'w').write('\n'.join(lines) + '\n')
    print(len(lines), 'cases')


if __name__ == '__main__':
    main()
