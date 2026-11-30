"""Golden vectors for MOTION's broadphase k-d tree, made by running ZOMBI.exe's own code.

    python3 tools/motion_tree_golden.py <ZOMBI.exe> tools/motion_tree_golden.txt [scenarios]

The tree's code (the constructor 0x8E2610 over 0x911400, add 0x912070, remove 0x9154B0, the update 0x916A60 with its
refit 0x8E3B90 / 0x9160C0, its splits 0x915E10, collapses 0x915710 and balance 0x914F30, the box walk 0x9132D0 and
the segment walk 0x913A60) runs under Unicorn (an x86 emulator; pip install unicorn pefile) on invented proxies:
boxes the size of a body, of a room and of a level, movable and static, moving, joining and leaving. The two
"threads" of the exe's refit jobs (0x88AB60) are one: the emulated job manager has a single worker, so its jobs run
in the order they were queued (the order the engine's refit takes).

The file is the input of `zd_physics --motion-tree-check` (tools/regress.sh, motion_tree): the engine's tree
(LyN/MotionLibrary/Collision/KdTree*) takes the same operations and must end each update with the same nodes, items
and lists (a hash of their words) and answer each walk with the same proxies in the same order. Line format (floats
as hex float bits, a proxy by its serial, which is its number here):

    T                                        a new tree
    A serial kind flags state qlo qhi group rules lgroup lrules minx miny minz maxx maxy maxz   a proxy joins
    M serial step minx miny minz maxx maxy maxz   a proxy moves (a static one is stamped with the coming step)
    R serial                                 a proxy leaves
    U step hash                              the update at `step`, then the hash of the tree's words
    B minx miny minz maxx maxy maxz flags any_lo any_hi | serials          a box walk, the proxies in order
    S ox oy oz dx dy dz length exmin(3) exmax(3) flags any_lo any_hi | serials   a segment walk

Nothing of the game's data is in the file: only numbers the exe's code makes of invented boxes.
"""
import random
import struct
import sys

import pefile
from unicorn import Uc, UC_ARCH_X86, UC_MODE_32, UC_PROT_ALL, UC_HOOK_CODE
from unicorn.x86_const import *

STACK_TOP = 0x20000000
STACK_SIZE = 0x400000
HEAP = 0x30000000
HEAP_SIZE = 0x4000000
RET = 0x7F000000
STUBS = 0x7E000000
FNV = 0x811C9DC5


class Tree:
    """The exe's broadphase run under Unicorn."""

    def __init__(self, exe):
        pe = pefile.PE(exe)
        self.base = pe.OPTIONAL_HEADER.ImageBase
        uc = self.uc = Uc(UC_ARCH_X86, UC_MODE_32)
        size = (pe.OPTIONAL_HEADER.SizeOfImage + 0xFFF) & ~0xFFF
        uc.mem_map(self.base, size, UC_PROT_ALL)
        for sec in pe.sections:
            uc.mem_write(self.base + sec.VirtualAddress, sec.get_data())
        uc.mem_map(STACK_TOP - STACK_SIZE, STACK_SIZE, UC_PROT_ALL)
        uc.mem_map(HEAP, HEAP_SIZE, UC_PROT_ALL)
        uc.mem_map(RET, 0x1000, UC_PROT_ALL)
        uc.mem_write(RET, b'\xf4')
        uc.mem_map(STUBS, 0x1000, UC_PROT_ALL)
        try:
            uc.reg_write(UC_X86_REG_CR0, uc.reg_read(UC_X86_REG_CR0) & ~4 | 2)
            uc.reg_write(UC_X86_REG_CR4, uc.reg_read(UC_X86_REG_CR4) | 0x600)
        except Exception:
            pass
        self.heap_top = HEAP
        self.sizes = {}
        self.w32(0xDB5B20, [0xFFFFFFFF, 0xFFFFFFFF, 0xFFFFFFFF, 0])
        self.stubs = {}
        self.stub_n = 0
        self.install()
        self.bp = self.alloc(0x81C)
        self.call(0x8E2610, [0], ecx=self.bp)
        self.proxy = {}   # serial -> pointer
        self.by_ptr = {}

    # memory
    def w32(self, addr, vals):
        self.uc.mem_write(addr, struct.pack('<%dI' % len(vals), *vals))

    def r32(self, addr, n=None):
        count = 1 if n is None else n
        v = struct.unpack('<%dI' % count, bytes(self.uc.mem_read(addr, 4 * count)))
        return v[0] if n is None else list(v)

    def wf(self, addr, vals):
        self.uc.mem_write(addr, struct.pack('<%df' % len(vals), *vals))

    def alloc(self, n, align=16):
        self.heap_top = (self.heap_top + align - 1) & ~(align - 1)
        p = self.heap_top
        self.heap_top += max(n, 1)
        self.sizes[p] = n
        return p

    def stub(self, nargs_bytes, fn):
        addr = STUBS + 0x10 * self.stub_n
        self.stub_n += 1
        self.uc.mem_write(addr, b'\xc2' + struct.pack('<H', nargs_bytes))
        self.stubs[addr] = fn
        return addr

    def arg(self, i):
        esp = self.uc.reg_read(UC_X86_REG_ESP)
        return self.r32(esp + 4 + 4 * i)

    def install(self):
        uc = self.uc

        def hook(uc_, address, size, ud):
            fn = self.stubs.get(address)
            if fn:
                fn()
        uc.hook_add(UC_HOOK_CODE, hook, begin=STUBS, end=STUBS + 0x1000)

        def ret(v):
            uc.reg_write(UC_X86_REG_EAX, v & 0xFFFFFFFF)

        def f_alloc():
            ret(self.alloc(self.arg(0), 16))

        def f_realloc():
            p, n = self.arg(0), self.arg(1)
            q = self.alloc(n, 16)
            old = self.sizes.get(p, 0)
            if p and old:
                self.uc.mem_write(q, bytes(self.uc.mem_read(p, min(old, n))))
            ret(q)

        vt = self.alloc(0x20)
        self.w32(vt, [0, self.stub(8, f_alloc), self.stub(12, f_realloc), self.stub(4, lambda: ret(0))])
        obj = self.alloc(0x10)
        self.w32(obj, [vt])
        self.w32(0xDB582C, [obj])
        job = self.alloc(0x40)
        self.w32(job + 0xC, [1])      # one worker
        self.w32(0xDB5850, [job])

        nop4 = self.stub(4, lambda: None)
        self.w32(0xC5E12C, [nop4])    # EnterCriticalSection
        self.w32(0xC5E130, [nop4])    # LeaveCriticalSection
        self.w32(0xC5E154, [nop4])    # InitializeCriticalSection

        def f_xadd():
            p, v = self.arg(0), self.arg(1)
            old = self.r32(p)
            self.w32(p, [(old + v) & 0xFFFFFFFF])
            ret(old)

        def f_cmpxchg():
            p, ex, cmp = self.arg(0), self.arg(1), self.arg(2)
            old = self.r32(p)
            if old == cmp:
                self.w32(p, [ex])
            ret(old)

        def f_memmove():
            dst, src, n = self.arg(0), self.arg(1), self.arg(2)
            if n:
                self.uc.mem_write(dst, bytes(self.uc.mem_read(src, n)))
            ret(dst)

        self.w32(0xC5E3F8, [self.stub(0, f_memmove)])   # memmove (cdecl)
        self.w32(0xC5E3FC, [self.stub(0, f_memmove)])   # memcpy
        self.w32(0xC5E1E0, [self.stub(8, f_xadd)])
        self.w32(0xC5E1E4, [self.stub(12, f_cmpxchg)])

    def call(self, addr, args=(), ecx=None, limit=200000000):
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
        try:
            uc.reg_write(UC_X86_REG_MXCSR, 0x1F80)
        except Exception:
            pass
        uc.emu_start(addr, RET, count=limit)
        return uc.reg_read(UC_X86_REG_EAX)

    # the broadphase's operations
    def add(self, serial, kind, flags, state, qlo, qhi, masks, box):
        p = self.alloc(0x50)
        self.wf(p + 4, box)
        self.w32(p + 0x28, [qlo, qhi])
        self.w32(p + 0x30, [masks[0], masks[1], masks[2], masks[3], masks[4], masks[5]])
        self.uc.mem_write(p + 0x48, struct.pack('<HBB', kind, flags, state))
        self.w32(p + 0x4C, [serial])
        self.proxy[serial] = p
        self.by_ptr[p] = serial
        self.call(0x912070, [p], ecx=self.bp)

    def move(self, serial, box, step):
        p = self.proxy[serial]
        self.wf(p + 4, box)
        kind = struct.unpack('<H', bytes(self.uc.mem_read(p + 0x48, 2)))[0]
        static = not (kind & 0x8000)
        if static:
            self.w32(p + 0x1C, [step])
        self.call(0x8E2B10, [1 if static else 0], ecx=self.bp)

    def remove(self, serial):
        p = self.proxy.pop(serial)
        self.call(0x9154B0, [p], ecx=self.bp)
        self.by_ptr.pop(p, None)

    def update(self, step):
        self.w32(self.bp + 4, [step])
        self.call(0x916A60, [], ecx=self.bp)

    def results(self, res):
        data, count = self.r32(res), self.r32(res + 4)
        return [self.by_ptr[p] for p in self.r32(data, count)] if count else []

    def walk_box(self, box, flags, any_lo, any_hi):
        a = self.alloc(0x80)
        self.wf(a, box)
        f = self.alloc(0x60)
        self.w32(f, [flags, 0, any_lo, any_hi])
        r = self.alloc(0x10)
        self.call(0x9132D0, [a, f, r], ecx=self.bp)
        return self.results(r)

    def walk_segment(self, origin, direction, length, exmin, exmax, flags, any_lo, any_hi):
        a = self.alloc(0x40)
        self.wf(a, list(origin) + [0.0])
        d = self.alloc(0x40)
        self.wf(d, list(direction) + [0.0])
        e = self.alloc(0x40)
        self.wf(e, list(exmin) + list(exmax))
        f = self.alloc(0x60)
        self.w32(f, [flags, 0, any_lo, any_hi])
        r = self.alloc(0x10)
        self.call(0x913A60, [a, d, self.f2u(length), f, r, e], ecx=self.bp)
        return self.results(r)

    @staticmethod
    def f2u(x):
        return struct.unpack('<I', struct.pack('<f', x))[0]

    def words(self):
        """The tree's words (KdTree::dump): nodes, then items."""
        bp = self.bp
        items, icount = self.r32(bp + 0x34), self.r32(bp + 0x38)
        nodes, ncount = self.r32(bp + 0x40), self.r32(bp + 0x44)
        out = []
        for k in range(1, ncount):
            w = self.r32(nodes + 0x40 * k, 16)
            if (w[15] & 0xFFFF) == 0x3A94:
                continue
            flag, cell = w[15] & 0xFFFF, w[15] >> 16
            out += [k, w[0]] + w[1:7] + [w[7], w[8], w[13], w[14], w[10], w[12], flag, cell]
            if cell:
                out += self.r32(bp + 0xC4 + 0x18 * cell, 6)
            for head in (w[9], w[11]):
                while head:
                    it = self.r32(items + 16 * head, 4)
                    out.append(self.r32(it[0] + 0x4C))
                    head = it[2]
                out.append(0)
        for k in range(1, icount):
            it = self.r32(items + 16 * k, 4)
            if it[0]:
                out += [k, self.r32(it[0] + 0x4C), it[1], it[2], it[3]]
        return out


def hash_words(words):
    h = FNV
    for w in words:
        for shift in (0, 8, 16, 24):
            h = ((h ^ ((w >> shift) & 0xFF)) * 0x01000193) & 0xFFFFFFFF
    return h


def hf(values):
    return ' '.join('%08X' % Tree.f2u(v) for v in values)


class Scenario:
    def __init__(self, tree, rng, lines):
        self.t = tree
        self.rng = rng
        self.lines = lines
        self.boxes = {}
        self.static = {}
        self.serial = 0
        self.step = 1
        lines.append('T')

    def rbox(self, scale):
        r = self.rng
        c = [r.uniform(-60, 60) for _ in range(3)]
        h = [r.uniform(0.1, 1.0) * scale for _ in range(3)]
        return [c[0] - h[0], c[1] - h[1], c[2] - h[2], c[0] + h[0], c[1] + h[1], c[2] + h[2]]

    def add(self, movable=None, cluster=None):
        r = self.rng
        self.serial += 1
        s = self.serial
        movable = r.random() < 0.5 if movable is None else movable
        kind = 0x8002 if movable else 1
        pick = r.random()
        box = self.rbox(0.6 if pick < 0.7 else (4 if pick < 0.95 else 40))
        if cluster is not None:
            # boxes of a chain of nested octants (an unbalanced tree)
            box = [cluster, 0.0, 0.0, cluster + 1.0, 1.0, 1.0]
        flags = r.choice([0, 0, 0, 8, 4, 0x10])
        state = r.choice([0, 0, 0, 1, 2])
        ql = r.choice([0xFFFFFFFF, 0xFF, 0xF0F0, 0x1, 0x8001])
        qh = r.choice([0xFFFFFFFF, 0, 0xFF])
        masks = [r.getrandbits(32), r.getrandbits(32), r.getrandbits(32), r.getrandbits(32), r.getrandbits(32), r.getrandbits(32)]
        self.t.add(s, kind, flags, state, ql, qh, masks, box)
        self.boxes[s] = box
        self.static[s] = not movable
        self.lines.append('A %d %X %X %X %08X %08X ' % (s, kind, flags, state, ql, qh) + ' '.join('%08X' % m for m in masks) +
                          ' ' + hf(box))

    def move(self, s):
        r = self.rng
        b = self.boxes[s]
        if r.random() < 0.6:
            d = [r.uniform(-0.5, 0.5) for _ in range(3)]
        else:
            d = [r.uniform(-30, 30) for _ in range(3)]
        nb = [b[0] + d[0], b[1] + d[1], b[2] + d[2], b[3] + d[0], b[4] + d[1], b[5] + d[2]]
        self.boxes[s] = nb
        self.t.move(s, nb, self.step)
        self.lines.append('M %d %d %s' % (s, self.step, hf(nb)))

    def remove(self, s):
        self.t.remove(s)
        del self.boxes[s]
        del self.static[s]
        self.lines.append('R %d' % s)

    def update(self):
        self.t.update(self.step)
        self.lines.append('U %d %08X' % (self.step, hash_words(self.t.words())))
        self.step += 1

    def aim(self):
        """A point near a live proxy, for a walk that finds something."""
        r = self.rng
        b = self.boxes[r.choice(list(self.boxes))]
        return [(b[k] + b[k + 3]) * 0.5 for k in range(3)], [(b[k + 3] - b[k]) * 0.5 for k in range(3)]

    def filters(self):
        r = self.rng
        flags = r.choice([0, 0, 0, 0, 0, 0x200, 0x400])
        lo = r.choice([0xFFFFFFFF, 0xFFFFFFFF, 0xFFFFFFFF, 0xFF, 0xF0F0])
        hi = r.choice([0xFFFFFFFF, 0xFFFFFFFF, 0, 0xFF])
        return flags, lo, hi

    def box_walks(self, n):
        r = self.rng
        for _ in range(n):
            c, h = self.aim()
            c = [c[k] + r.uniform(-3, 3) for k in range(3)]
            e = r.choice([0.2, 1.0, 5.0, 30.0])
            box = [c[0] - h[0] * e, c[1] - h[1] * e, c[2] - h[2] * e, c[0] + h[0] * e, c[1] + h[1] * e, c[2] + h[2] * e]
            flags, lo, hi = self.filters()
            res = self.t.walk_box(box, flags, lo, hi)
            self.lines.append('B %s %X %08X %08X | %s' % (hf(box), flags, lo, hi, ' '.join(map(str, res))))

    def segment_walks(self, n):
        r = self.rng
        for _ in range(n):
            c, _h = self.aim()
            dist = r.choice([1.0, 6.0, 25.0, 80.0])
            d = [r.gauss(0, 1) for _ in range(3)]
            mode = r.random()
            if mode < 0.2:
                d[r.randrange(3)] = 0.0
                d[r.randrange(3)] = 0.0
            if mode > 0.92:
                d = [0.0, 0.0, 1.0]
            n_ = sum(x * x for x in d) ** 0.5 or 1.0
            d = [x / n_ for x in d]
            o = [c[k] - d[k] * dist * r.uniform(0.2, 1.0) + r.uniform(-1, 1) * r.choice([0, 0.3, 2.0]) for k in range(3)]
            length = dist * r.choice([0.5, 1.0, 1.5, 3.0])
            ex = [r.choice([0.0, 0.0, 0.3, 1.0]) for _ in range(3)]
            exmin, exmax = [-x for x in ex], ex
            flags, lo, hi = self.filters()
            res = self.t.walk_segment(o, d, length, exmin, exmax, flags, lo, hi)
            self.lines.append('S %s %s %s %s %s %X %08X %08X | %s' % (hf(o), hf(d), hf([length]), hf(exmin), hf(exmax), flags, lo, hi,
                                                           ' '.join(map(str, res))))


def make(exe, count):
    lines = []
    for seed in range(count):
        rng = random.Random(1000 + seed)
        sc = Scenario(Tree(exe), rng, lines)
        n = rng.choice([6, 20, 60, 120])
        for _ in range(n):
            sc.add()
        sc.update()
        sc.box_walks(6)
        sc.segment_walks(6)
        for rnd in range(6):
            live = list(sc.boxes)
            for s in rng.sample(live, min(len(live), rng.choice([1, 3, 10, 30]))):
                sc.move(s)
            if rng.random() < 0.5:
                for _ in range(rng.choice([1, 4, 12])):
                    sc.add()
            if rng.random() < 0.5 and len(sc.boxes) > 8:
                for s in rng.sample(list(sc.boxes), rng.choice([1, 3, 8])):
                    sc.remove(s)
            sc.update()
            sc.box_walks(4)
            sc.segment_walks(4)
        if seed % 2 == 0:
            # an unbalanced tree: boxes spaced by a power along x (each split peels one off), the updates rebalance it
            sc2 = Scenario(Tree(exe), rng, lines)
            base = rng.uniform(1.3, 1.9)
            for i in range(rng.choice([30, 45, 60])):
                sc2.add(movable=(i % 3 != 0), cluster=base ** i * 0.2)
            sc2.update()
            sc2.box_walks(4)
            sc2.segment_walks(4)
            for _ in range(3):
                for s in rng.sample(list(sc2.boxes), 12):
                    sc2.move(s)
                sc2.update()
                sc2.box_walks(3)
                sc2.segment_walks(2)
    return lines


def main():
    exe, out = sys.argv[1], sys.argv[2]
    count = int(sys.argv[3]) if len(sys.argv) > 3 else 30
    lines = make(exe, count)
    open(out, 'w').write('\n'.join(lines) + '\n')
    print(len(lines), 'lines')


if __name__ == '__main__':
    main()
