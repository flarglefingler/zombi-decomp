"""Golden vectors for the spot shadow maps' pool, made by running ZOMBI.exe's own code.

    python3 tools/shadow_pool_golden.py <ZOMBI.exe> tools/shadow_pool_golden.txt

The pool (docs/formats/lighting.md, Spot shadow maps) gives a shadowed spot one of its level's maps each frame: 24 maps
at level 0, 6 at level 1, 1 at level 2. This runs the exe's routines under Unicorn (an x86 emulator; pip install unicorn
pefile): the light's map 0x4A0500 (with its choice 0x4A0680 and the light's letting go 0x49CC90) and the update tick's
release of every map held, 0x49D5C0 (called by 0x476DD0 after it counts the tick in the device's +0x344), on random
frames, and writes one line a sequence:

    <operation count> <operations> | <the result of each A operation>

an operation is `T` (the update tick: +0x344 counts, 0x49D5C0 runs), `F` (a draw frame: +0x348 counts), `A<light>:<level>`
(0x4A0500 for the light's first slot, flag 0), `W<light>` (the light's map was drawn: what 0x4AF9E0 stores, +0x88 =
+0x344 when it was lower: it is host code under Direct3D, done here), and the results are `<pool>.<index>` of the map
each A returned or `-`. Sequences come in frames of one tick and one draw, in frames that collect twice in one tick
(a second view), with more lights than a pool has maps, and with lights that change level. The file is the input of
`zd_dump --check-shadow-pool tools/shadow_pool_golden.txt` (tools/regress.sh, shadow_pool), which runs the engine's pool
(K3D/ShadowMapPool.h) on the same operations and compares every result. Nothing of the game's data is in the file: only
the decisions the exe's code makes for invented lights.
"""
import os
import random
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from motion_pairs_golden import Emu  # the same Unicorn harness

rng = random.Random(0x4A0500)

TICK_RELEASE = 0x49D5C0
GET_MAP = 0x4A0500
DEVICE_POINTER = 0xD93CA0  # DAT_00D93CA0 and DAT_00D93CB0 hold the same pointer
DEVICE_POINTER_2 = 0xD93CB0
MAP_COUNTS = (24, 6, 1)  # DAT_00D303F0 / F4 / F8


class World:
    """The pool, its maps and the lights in the emulated memory, with the fields the routines read."""

    def __init__(self, e):
        self.e = e
        self.device = e.alloc(0x400)
        e.write_u32(DEVICE_POINTER, [self.device])
        e.write_u32(DEVICE_POINTER_2, [self.device])
        self.pool = e.alloc(0x60)
        self.maps = []  # per pool: the map objects
        for index, count in enumerate(MAP_COUNTS):
            array = e.alloc(count * 4)
            objects = []
            for slot in range(count):
                target = e.alloc(0x80)  # +0x4D: the render target's format, anything but 0x17 (flag 0: no rebuild)
                map_object = e.alloc(0x100)
                e.write_u32(map_object + 0x74, [target])
                e.write_u32(array + slot * 4, [map_object])
                objects.append(map_object)
            self.maps.append(objects)
            e.write_u32(self.pool + 0x8 + index * 0x10 + 4, [array])

        self.lights = {}

    def light(self, ident):
        if ident not in self.lights:
            self.lights[ident] = self.e.alloc(0x100)
        return self.lights[ident]

    def held(self, light):
        address = self.e.read_u32(self.light(light) + 0xBC, 1)[0]
        for pool, objects in enumerate(self.maps):
            if address in objects:
                return '%d.%d' % (pool, objects.index(address))
        return '-'

    def tick(self):
        self.e.write_u32(self.device + 0x344, [self.e.read_u32(self.device + 0x344, 1)[0] + 1])
        self.e.call(TICK_RELEASE, [], ecx=self.pool)

    def frame(self):
        self.e.write_u32(self.device + 0x348, [self.e.read_u32(self.device + 0x348, 1)[0] + 1])

    def get(self, light, level):
        self.e.call(GET_MAP, [level, 0, self.light(light)], ecx=self.pool)
        return self.held(light)

    def drawn(self, light):
        address = self.e.read_u32(self.light(light) + 0xBC, 1)[0]
        if address:  # 0x4AF9E0: a map drawn when its +0x88 is below the update counter
            counter = self.e.read_u32(self.device + 0x344, 1)[0]
            if self.e.read_u32(address + 0x88, 1)[0] < counter:
                self.e.write_u32(address + 0x88, [counter])


def one_case(e):
    e.heap_top = 0x30000000  # the emulator's heap start: each case is made again
    world = World(e)
    lights = rng.choice([3, 8, 20, 26, 30, 40])
    levels = {light: rng.choice([0, 0, 0, 1, 1, 2]) for light in range(1, lights + 1)}
    operations = []
    results = []
    # the device starts at tick 0 and frame 0: the first tick and frame come first, as a frame does
    world.tick()
    world.frame()
    operations.append('T')
    operations.append('F')
    for _ in range(rng.randrange(1, 9)):
        # a frame: lights in an order, a few of them out of the view's list, some changing level
        order = list(range(1, lights + 1))
        rng.shuffle(order)
        order = order[:rng.randrange(1, lights + 1)]
        passes = rng.choice([1, 1, 1, 2])  # a second view collecting in the same tick
        for view in range(passes):
            if view:
                world.frame()  # (a view's draw frame counts: 0x47F210 per frame, the views share it by default)
                operations.append('F')
                order = [light for light in order if rng.random() < 0.8]
            for light in order:
                if rng.random() < 0.15:
                    levels[light] = rng.choice([0, 1, 2])
                operations.append('A%d:%d' % (light, levels[light]))
                results.append(world.get(light, levels[light]))
            for light in order:
                if rng.random() < 0.9:
                    world.drawn(light)
                    operations.append('W%d' % light)

        if rng.random() < 0.9:  # the next update tick (a pause leaves it out)
            world.tick()
            world.frame()
            operations.append('T')
            operations.append('F')
        else:
            world.frame()
            operations.append('F')

    return '%d %s | %s' % (len(operations), ' '.join(operations), ' '.join(results))


def main():
    if len(sys.argv) < 3:
        print(__doc__)
        return 1

    e = Emu(sys.argv[1])
    lines = [one_case(e) for _ in range(400)]
    with open(sys.argv[2], 'w') as out:
        out.write('\n'.join(lines) + '\n')

    print('wrote %d cases to %s' % (len(lines), sys.argv[2]))
    return 0


if __name__ == '__main__':
    sys.exit(main())
