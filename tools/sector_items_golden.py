"""Golden vectors for the sectors' item arrays, made by running ZOMBI.exe's own code.

    python3 tools/sector_items_golden.py <ZOMBI.exe> tools/sector_items_golden.txt

A sector (class 0x4A1B40) keeps its render items in one array sorted ascending by the item's view distance (+0x64),
and the view's collection walks it from its low end (docs/formats/render_order.md, section 7 (1)). This runs the three
routines that change the array under Unicorn (an x86 emulator; pip install unicorn pefile): the add 0x4A1CC0 (before
the first when not greater, after the last when not less, else by a binary search), the removal 0x4A2100 and the
repositioning 0x4A25C0 (an item whose distance changed), on random sequences with few distinct distances (the ties are
what the order is for), and writes one line a sequence:

    <operation count> <operations> | <the items in the array's order at the end>

an operation is `i<item>:<distance bits>` (add), `r<item>` (remove) or `d<item>:<distance bits>` (the distance
changed); distances are float bits in hex, items small numbers. The file is the input of
`zd_dump <Data> --check-sector-items <file>` (tools/regress.sh, sector_items), which runs the engine's arrays
(K3D/SectorItems.h) on the same operations and compares every order. Nothing of the game's data is in the file: only
the order the exe's code makes of invented numbers.
"""
import os
import random
import struct
import sys

from unicorn import UC_HOOK_CODE
from unicorn.x86_const import UC_X86_REG_EIP, UC_X86_REG_ESP

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from motion_pairs_golden import Emu  # the same Unicorn harness

rng = random.Random(0x4A1CC0)

ADD = 0x4A1CC0
REMOVE = 0x4A2100
REPOSITION = 0x4A25C0
MEMMOVE_CALL = bytes([0xFF, 0x15, 0xF8, 0xE3, 0xC5, 0x00])  # call dword ptr [0xC5E3F8]: the CRT's memmove


def install_memmove(e):
    """The CRT's memmove is an import the harness has no stub for: the two calls of the routines are done here."""

    def hook(uc, address, size, user):
        if bytes(uc.mem_read(address, 6)) != MEMMOVE_CALL:
            return

        esp = uc.reg_read(UC_X86_REG_ESP)
        destination, source, count = struct.unpack('<III', bytes(uc.mem_read(esp, 12)))
        uc.mem_write(destination, bytes(uc.mem_read(source, count)))  # (read whole first: the ranges overlap)
        uc.reg_write(UC_X86_REG_EIP, address + 6)

    e.uc.hook_add(UC_HOOK_CODE, hook, begin=0x4A2100, end=0x4A2160)  # 0x4A2100's memmove
    e.uc.hook_add(UC_HOOK_CODE, hook, begin=0x4A2660, end=0x4A2700)  # 0x4A2660's memmove (the add's insertion)


class Arrays:
    """One sector's array in the emulated memory: {pointer, count, capacity} and items with +0x64 the distance."""

    def __init__(self, e):
        self.e = e
        self.capacity = 256
        self.object = e.alloc(16)
        self.data = e.alloc(self.capacity * 4)
        e.write_u32(self.object, [self.data, 0, self.capacity])
        self.items = {}

    def item(self, ident, bits):
        if ident not in self.items:
            self.items[ident] = self.e.alloc(0x80)
        self.e.write_u32(self.items[ident] + 0x64, [bits])
        return self.items[ident]

    def order(self):
        count = self.e.read_u32(self.object + 4, 1)[0]
        pointers = self.e.read_u32(self.e.read_u32(self.object, 1)[0], count)
        reverse = {address: ident for ident, address in self.items.items()}
        return [reverse[address] for address in pointers]


def float_bits(value):
    return struct.unpack('<I', struct.pack('<f', value))[0]


def one_case(e):
    e.heap_top = 0x30000000  # the emulator's heap start: each case is made again
    sector = Arrays(e)
    pool = [rng.uniform(1.0, 200.0) for _ in range(rng.choice([2, 3, 5, 8, 20]))]
    pool.append(10000.0)  # the default distance of every item but the visual instances'
    present = []
    next_item = 1
    operations = []
    for _ in range(rng.randrange(1, 60)):
        choice = rng.random()
        if choice < 0.7 or not present:
            bits = float_bits(rng.choice(pool))
            item = sector.item(next_item, bits)
            e.call(ADD, [item], ecx=sector.object)
            present.append(next_item)
            operations.append('i%d:%08X' % (next_item, bits))
            next_item += 1
        elif choice < 0.85:
            ident = rng.choice(present)
            e.call(REMOVE, [sector.items[ident]], ecx=sector.object)
            present.remove(ident)
            operations.append('r%d' % ident)
        else:
            ident = rng.choice(present)
            bits = float_bits(rng.choice(pool))
            e.call(REPOSITION, [sector.item(ident, bits)], ecx=sector.object)
            operations.append('d%d:%08X' % (ident, bits))

    return '%d %s | %s' % (len(operations), ' '.join(operations), ' '.join(str(i) for i in sector.order()))


def main():
    if len(sys.argv) < 3:
        print(__doc__)
        return 1

    e = Emu(sys.argv[1])
    install_memmove(e)
    lines = [one_case(e) for _ in range(300)]
    with open(sys.argv[2], 'w') as out:
        out.write('\n'.join(lines) + '\n')

    print('wrote %d cases to %s' % (len(lines), sys.argv[2]))
    return 0


if __name__ == '__main__':
    sys.exit(main())
