"""Golden vectors for LyN's sweep-and-prune manager (SnP), made by running ZOMBI.exe's own code.

    python3 tools/snp_golden.py <ZOMBI.exe> tools/snp_golden.txt [scenarios]

The manager (its constructor 0xB7ED10 and set-up 0xB7EF30, making a reference 0xBB6C40 with its endpoints 0xBB6580,
freeing or suspending one 0xBB66D0 with 0xBB6AC0 and 0xBB68A0, the queue of references whose box changed 0xB7F990 and
0xB7FA90, the position links 0xB7FCC0 / 0xB7FC80, the box 0xB7FB60, the flush 0xB85B00 over 0xB85C90, 0xB85430,
0xB85DA0, 0xB85B80, 0xB85C00, the swap 0xB850E0 with its pair bits 0xBC1660, and the frame's trim 0xB7F900) runs under
Unicorn (an x86 emulator; pip install unicorn pefile) on invented references: boxes of a level's walls, of a room and of
a character, still and moving, made, moved, flushed, suspended, freed and made again. The mutexes are one thread's.

The file is the input of `zd_physics --snp-check` (tools/regress.sh, snp): the engine's manager
(LyN/SweepAndPrune) takes the same operations and must end each one with the same endpoints, queues, bits and pair
lists (a hash of their words), and answer each pair query with the same references in the same order. Line format
(floats as hex float bits, a reference by its serial, an object by its number):

    M refs                                   a new manager for `refs` references (the endpoint arrays hold twice that)
    O obj px py pz qx qy qz                  an object's position and its old position (made or changed)
    A serial obj                             a reference made (0xBB6C40), linked to the object's two positions
                                             (0xB7FCC0, 0xB7FC80), the box not yet set
    B serial minx miny minz maxx maxy maxz  the box set (0xB7FB60) and queued (0xB7F990), as the owners' box updates
    F                                        the flush (0xB85B00)
    S serial                                 the reference suspended (0xBB66D0, 0)
    D serial                                 the reference freed (0xBB66D0, 1)
    T                                        the frame's trim (0xB7F900)
    H hash                                   the hash of the manager's words
    Q serial | serials                       the pairs of a reference, in order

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
HEAP_SIZE = 0x10000000
RET = 0x7F000000
STUBS = 0x7E000000
FNV = 0x811C9DC5


def f2u(x):
    return struct.unpack('<I', struct.pack('<f', x))[0]


def u2f(x):
    return struct.unpack('<f', struct.pack('<I', x))[0]


class Snp:
    """The exe's manager run under Unicorn."""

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
        self.stubs = {}
        self.stub_n = 0
        self.install()
        self.positions = {}   # object -> (cur address, old address)
        self.ref = {}         # serial -> pointer
        self.by_ptr = {}      # pointer -> serial
        self.new_manager(8)

    # memory
    def w32(self, addr, vals):
        self.uc.mem_write(addr, struct.pack('<%dI' % len(vals), *vals))

    def r32(self, addr, n=None):
        count = 1 if n is None else n
        v = struct.unpack('<%dI' % count, bytes(self.uc.mem_read(addr, 4 * count)))
        return v[0] if n is None else list(v)

    def r16(self, addr):
        return struct.unpack('<H', bytes(self.uc.mem_read(addr, 2)))[0]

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
                uc.mem_write(q, bytes(uc.mem_read(p, min(old, n))))
            ret(q)

        def f_free():
            ret(0)

        def f_aligned():
            ret(self.alloc(self.arg(0), 16))

        # DAT_00D93A48: the allocator (+0x14 alloc, +0x1C realloc, +0x20 free, +0x28 aligned alloc)
        vt = self.alloc(0x40)
        self.w32(vt, [0] * 16)
        self.w32(vt + 0x14, [self.stub(4, f_alloc)])
        self.w32(vt + 0x1C, [self.stub(8, f_realloc)])
        self.w32(vt + 0x20, [self.stub(4, f_free)])
        self.w32(vt + 0x28, [self.stub(12, f_aligned)])
        obj = self.alloc(0x10)
        self.w32(obj, [vt])
        self.w32(0xD93A48, [obj])
        # DAT_00D301C0: operator new / delete (+0x14, +0x20)
        vt2 = self.alloc(0x40)
        self.w32(vt2, [0] * 16)
        self.w32(vt2 + 0x14, [self.stub(4, f_alloc)])
        self.w32(vt2 + 0x20, [self.stub(4, f_free)])
        obj2 = self.alloc(0x10)
        self.w32(obj2, [vt2])
        self.w32(0xD301C0, [obj2])

        def f_wait():
            ret(0)

        self.w32(0xC5E100, [self.stub(8, f_wait)])                 # WaitForSingleObject
        self.w32(0xC5E084, [self.stub(4, lambda: ret(1))])         # ReleaseMutex
        self.w32(0xC5E088, [self.stub(12, lambda: ret(0x1234))])   # CreateMutexA

        def f_memmove():
            dst, src, n = self.arg(0), self.arg(1), self.arg(2)
            if n:
                uc.mem_write(dst, bytes(uc.mem_read(src, n)))
            ret(dst)

        def f_memset():
            dst, val, n = self.arg(0), self.arg(1), self.arg(2)
            if n:
                uc.mem_write(dst, bytes([val & 0xFF]) * n)
            ret(dst)

        self.w32(0xC5E468, [self.stub(0, f_memset)])    # memset (cdecl, through 0xAA1F98's jump)
        self.w32(0xC5E3F8, [self.stub(0, f_memmove)])   # memmove (cdecl)
        self.w32(0xC5E3FC, [self.stub(0, f_memmove)])   # memcpy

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

    # the manager's operations
    def new_manager(self, refs):
        self.refs_count = refs
        self.m = self.alloc(0x48)
        self.call(0xB7ED10, [], ecx=self.m)
        self.call(0xB7EF30, [0, 1, 1, 1, refs * 2, 1], ecx=self.m)
        # DAT_00DBC3CC: the managers' list {count, array}
        arr = self.alloc(4)
        self.w32(arr, [self.m])
        lst = self.alloc(8)
        self.w32(lst, [1, arr])
        self.w32(0xDBC3CC, [lst])
        self.ref.clear()
        self.by_ptr.clear()

    def set_object(self, obj, cur, old):
        if obj not in self.positions:
            self.positions[obj] = (self.alloc(16), self.alloc(16))
        a, b = self.positions[obj]
        self.wf(a, list(cur))
        self.wf(b, list(old))

    def make(self, serial, obj):
        p = self.call(0xBB6C40, [], ecx=self.m)
        cur, old = self.positions[obj]
        self.call(0xB7FCC0, [cur], ecx=p)
        self.call(0xB7FC80, [old], ecx=p)
        previous = self.by_ptr.get(p)
        if previous is not None:
            del self.ref[previous]
        self.ref[serial] = p
        self.by_ptr[p] = serial
        return previous

    def set_box(self, serial, box):
        p = self.ref[serial]
        buf = self.alloc(0x24)
        self.wf(buf, [0.0, 0.0, 0.0] + list(box))
        self.call(0xB7FB60, [buf], ecx=p)
        self.call(0xB7F990, [p, 1], ecx=self.m)

    def flush(self):
        self.call(0xB85B00, [], ecx=self.m)

    def suspend(self, serial):
        self.call(0xBB66D0, [self.ref[serial], 0], ecx=self.m)

    def free(self, serial):
        p = self.ref.pop(serial)
        self.call(0xBB66D0, [p, 1], ecx=self.m)
        self.by_ptr.pop(p, None)

    def trim(self):
        # the frame frees the first suspended reference while more than ten are kept: its serial goes with it
        pool = self.m
        before = self.r32(self.r32(pool), self.r32(pool + 4)) if self.r32(pool + 4) else []
        self.call(0xB7F900, [])
        after = self.r32(self.r32(pool), self.r32(pool + 4)) if self.r32(pool + 4) else []
        gone = []
        for p in before:
            if p in after:
                continue
            serial = self.by_ptr.pop(p, None)
            if serial is not None:
                del self.ref[serial]
                gone.append(serial)
        return gone

    def serial_of(self, p):
        return self.by_ptr.get(p, 0xFFFFFF00 | (p & 0xFF))

    def pairs(self, serial):
        p = self.ref[serial]
        data, count = self.r32(p + 0x6C), self.r32(p + 0x70)
        return [self.serial_of(q) for q in self.r32(data, count)] if count else []

    def words(self):
        """The manager's words (SweepAndPrune::Manager::dump)."""
        m = self.m
        out = []
        count = self.r16(m + 0x18)
        cap = self.r16(m + 0x1C)
        out += [count, cap, self.r16(m + 0x1E)]
        for axis in range(3):
            a = self.r32(m + 0x28 + 4 * axis)
            if not a:
                continue
            ep = self.r32(a)
            for k in range(count):
                w = self.r32(ep + 16 * k, 4)
                out += [self.serial_of(w[0]), w[1], w[3]]
        refs = self.r32(m + 0x20)
        for k in range(cap >> 1):
            p = self.r32(refs + 4 * k)
            out.append(self.serial_of(p) if p else 0)
        for vec in (m + 0xC, m):
            data, n = self.r32(vec), self.r32(vec + 4)
            out.append(n)
            for q in (self.r32(data, n) if n else []):
                out.append(self.serial_of(q))
        for k in range(cap >> 1):
            p = self.r32(refs + 4 * k)
            if not p:
                continue
            out += [self.r32(p + 0x68), self.r16(p + 0x78)]
            out += self.r32(p + 0x14, 6) + self.r32(p + 0x50, 6)
            data, n = self.r32(p + 0x6C), self.r32(p + 0x70)
            out.append(n)
            for q in (self.r32(data, n) if n else []):
                out.append(self.serial_of(q))
        bits = self.r32(m + 0x24)
        n = self.refs_count
        out += self.r32(bits, ((n * (n - 1) >> 6) + 1) * 3)
        return out


def hash_words(words):
    h = FNV
    for w in words:
        for shift in (0, 8, 16, 24):
            h = ((h ^ ((w >> shift) & 0xFF)) * 0x01000193) & 0xFFFFFFFF
    return h


def hf(values):
    return ' '.join('%08X' % f2u(v) for v in values)


class Scenario:
    def __init__(self, snp, rng, lines):
        self.s = snp
        self.rng = rng
        self.lines = lines
        self.objects = {}     # obj -> [cur, old]
        self.refs = {}        # serial -> (obj, box)
        self.suspended = set()
        self.serial = 0
        self.obj_n = 0

    def start(self, refs):
        self.s.new_manager(refs)
        self.lines.append('M %d' % refs)

    def snap(self):
        self.lines.append('H %08X' % hash_words(self.s.words()))

    def grid(self, scale, step=0.05):
        # coordinates on a coarse grid make endpoints with equal values
        return round(self.rng.uniform(-scale, scale) / step) * step

    def new_object(self, moving):
        r = self.rng
        self.obj_n += 1
        o = self.obj_n
        cur = [self.grid(9), self.grid(9), self.grid(3)]
        old = cur if not moving else [c + r.uniform(-1, 1) for c in cur]
        self.objects[o] = [cur, old]
        self.s.set_object(o, cur, old)
        self.lines.append('O %d %s %s' % (o, hf(cur), hf(old)))
        return o

    def rbox(self, kind):
        r = self.rng
        if kind == 0:     # a wall or floor: thin on one axis
            h = [self.grid(5, 0.5) + 5.5, self.grid(5, 0.5) + 5.5, 0.05]
            r.shuffle(h)
        elif kind == 1:   # a room
            h = [r.uniform(2, 9) for _ in range(3)]
        else:             # a character
            h = [r.uniform(0.3, 0.6), r.uniform(0.3, 0.6), r.uniform(0.8, 1.0)]
        h = [abs(x) for x in h]
        c = [self.grid(2, 0.5) for _ in range(3)]
        return [c[0] - h[0], c[1] - h[1], c[2] - h[2], c[0] + h[0], c[1] + h[1], c[2] + h[2]]

    def make(self, moving=None, obj=None):
        r = self.rng
        moving = r.random() < 0.3 if moving is None else moving
        if obj is None:
            obj = self.new_object(moving)
        self.serial += 1
        s = self.serial
        previous = self.s.make(s, obj)
        if previous is not None:
            # the first suspended reference was taken again: its old serial is gone
            self.refs.pop(previous, None)
            self.suspended.discard(previous)
        self.lines.append('A %d %d' % (s, obj))
        box = self.rbox(2 if moving else r.choice([0, 0, 1]))
        self.refs[s] = (obj, box)
        self.s.set_box(s, box)
        self.lines.append('B %d %s' % (s, hf(box)))
        return s

    def box_update(self, s):
        obj, old_box = self.refs[s]
        r = self.rng
        box = self.rbox(r.choice([0, 1, 2])) if r.random() < 0.5 else old_box
        self.refs[s] = (obj, box)
        self.s.set_box(s, box)
        self.lines.append('B %d %s' % (s, hf(box)))

    def move_object(self, o):
        r = self.rng
        cur, old = self.objects[o]
        d = [r.uniform(-0.4, 0.4) for _ in range(3)] if r.random() < 0.7 else [r.uniform(-25, 25) for _ in range(3)]
        new = [cur[k] + d[k] for k in range(3)]
        if r.random() < 0.15:
            new = [round(v / 0.05) * 0.05 for v in new]
        self.objects[o] = [new, cur if r.random() < 0.8 else new]
        self.s.set_object(o, self.objects[o][0], self.objects[o][1])
        self.lines.append('O %d %s %s' % (o, hf(self.objects[o][0]), hf(self.objects[o][1])))

    def flush(self):
        self.s.flush()
        self.lines.append('F')
        self.snap()

    def queries(self, n):
        live = [s for s in self.refs if s in self.s.ref]
        for s in self.rng.sample(live, min(n, len(live))):
            self.lines.append('Q %d | %s' % (s, ' '.join(map(str, self.s.pairs(s)))))

    def suspend(self, s):
        self.s.suspend(s)
        self.suspended.add(s)
        self.lines.append('S %d' % s)

    def free(self, s):
        self.s.free(s)
        del self.refs[s]
        self.suspended.discard(s)
        self.lines.append('D %d' % s)

    def trim(self):
        for serial in self.s.trim():
            self.refs.pop(serial, None)
            self.suspended.discard(serial)
        self.lines.append('T')


def make(exe, count):
    lines = []
    for seed in range(count):
        rng = random.Random(7000 + seed)
        snp = Snp(exe)
        sc = Scenario(snp, rng, lines)
        refs = rng.choice([24, 40, 64])
        sc.start(refs)
        n = rng.choice([6, 14, 20])
        first = []
        for _ in range(n):
            first.append(sc.make())
            if rng.random() < 0.2:
                sc.flush()
        sc.flush()
        sc.queries(4)
        for rnd in range(12):
            live = [s for s in sc.refs if s not in sc.suspended]
            act = rng.random()
            movers = sorted({sc.refs[s][0] for s in live})
            for o in rng.sample(movers, min(len(movers), rng.choice([1, 3, 8]))):
                sc.move_object(o)
            for s in rng.sample(live, min(len(live), rng.choice([1, 3, 6]))):
                sc.box_update(s)
            if act < 0.5:
                sc.flush()
            if rng.random() < 0.4 and len(sc.refs) < refs - 3:
                for _ in range(rng.choice([1, 2, 4])):
                    sc.make()
                sc.flush()
            if rng.random() < 0.4 and live:
                for s in rng.sample(live, min(len(live), rng.choice([1, 2, 3]))):
                    sc.suspend(s)
                sc.snap()
            if rng.random() < 0.3 and sc.suspended and len(sc.refs) < refs - 3:
                # a reference made again takes the first suspended one (0xBB6C40's pool path)
                sc.make()
                sc.flush()
            if rng.random() < 0.3 and sc.suspended:
                s = rng.choice(sorted(sc.suspended))
                sc.free(s)
                sc.snap()
            if rng.random() < 0.25:
                # an object deleted while it applies: its reference freed with its pairs
                alive = [s for s in sc.refs if s not in sc.suspended]
                if len(alive) > 4:
                    sc.free(rng.choice(alive))
                    sc.snap()
            if rng.random() < 0.25:
                # a burst of objects that stop colliding: the frame frees the suspended ones one by one, past ten
                alive = [s for s in sc.refs if s not in sc.suspended]
                for s in rng.sample(alive, min(len(alive), rng.choice([4, 8, 12]))):
                    sc.suspend(s)
                sc.flush()
                for _ in range(rng.choice([2, 5, 9])):
                    sc.trim()
                    sc.snap()
            if rng.random() < 0.5:
                sc.trim()
                sc.snap()
            sc.flush()
            sc.queries(3)
        # a last flush with everything moved
        for o in sorted(sc.objects):
            if any(sc.refs[s][0] == o for s in sc.refs):
                sc.move_object(o)
        sc.flush()
        sc.queries(5)
    return lines


def main():
    exe, out = sys.argv[1], sys.argv[2]
    count = int(sys.argv[3]) if len(sys.argv) > 3 else 40
    lines = make(exe, count)
    open(out, 'w').write('\n'.join(lines) + '\n')
    print(len(lines), 'lines')


if __name__ == '__main__':
    main()
