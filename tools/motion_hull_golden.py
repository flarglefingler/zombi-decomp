"""A convex hull built by ZOMBI.exe's own code under the Unicorn emulator (tools/motion_ccd_golden.py).

    hull = HullBuilder(emu)
    shape = hull.build(points)   # the address of a 0x140-byte hull shape in the emulator, or None

It runs what the exe's hull loader 0x881980 runs on a point cloud, without the body it adds the shape to:
quickhull 0x8F5BC0 (tolerance 0.03), the shape 0x8F7B40 (-> 0x8F5D10: the vertices, the triangles, the
box, the polytope 0x917500, the face planes 0x8F9300) and 0x8FA840(1) (the average, the diameter, the
mass properties and the support map). The exe's allocator (the object at 0xDB582C: vt+4 allocate, vt+8
reallocate, vt+0xC free, all stdcall) is a set of stubs here; the CRT's maths run as they are in the
image. The shape's +0xB0 polytope, +0x18 vertices and the rest are what the narrowphase's and the
contact queries' routines read.
"""
import math
import struct

import pefile
from unicorn import UC_HOOK_CODE, UC_PROT_ALL
from unicorn.x86_const import *

ARENA = 0x31000000
ARENA_SIZE = 0x1000000
STUBS = 0x7E000000  # the allocator's three functions
LIMIT = 400000000  # instructions a build may run


class HullBuilder:
    def __init__(self, emu, exe):
        self.e = emu
        uc = emu.uc
        # the CRT's functions the hull code imports (MSVCR110: memset, memcpy ...): the import table's
        # entries point at stubs, run here by name
        self.imports = {}
        pe = pefile.PE(exe)
        for d in pe.DIRECTORY_ENTRY_IMPORT:
            for i in d.imports:
                if (d.dll.lower().startswith(b'msvcr') or d.dll.lower() == b'kernel32.dll') and i.name:
                    stub = STUBS + 0x200 + 8 * len(self.imports)
                    self.imports[stub] = i.name.decode()
                    emu.write_u32(i.address, [stub])
        for stub in self.imports:
            pass
        uc.mem_map(ARENA, ARENA_SIZE, UC_PROT_ALL)
        uc.mem_map(STUBS, 0x4000, UC_PROT_ALL)
        self.top = ARENA
        self.sizes = {}
        # the allocator object: [obj] = its vtable, whose +4 / +8 / +0xC are the stubs
        self.obj = ARENA
        self.vt = ARENA + 0x10
        self.top = ARENA + 0x100
        emu.write_u32(self.obj, [self.vt])
        emu.write_u32(self.vt, [0, STUBS + 0x10, STUBS + 0x20, STUBS + 0x30])
        emu.write_u32(0xDB582C, [self.obj])
        # 0xDB5830: the list of pools the hull's support map makes (0x88A260 appends to it): a
        # growable array {+0 data, +4 count, +8 capacity}
        registry = self.alloc(0x10)
        emu.write_u32(registry, [self.alloc(0x4000), 0, 0x1000])
        emu.write_u32(0xDB5830, [registry])
        for off in (0x10, 0x20, 0x30):
            uc.mem_write(STUBS + off, b'\xf4')
        # 0x8797C0, the library's default material (made once under a lock): a zeroed object here
        material = self.alloc(0x40)
        emu.write_u32(material, [0] * 16)
        uc.mem_write(0x8797C0, b'\xb8' + struct.pack('<I', material) + b'\xc3')
        uc.mem_write(STUBS + 0x200, b'\xf4' * 0x3000)
        self.base = self.top  # the arena above the objects made here is each build's
        uc.hook_add(UC_HOOK_CODE, self._hook, begin=STUBS, end=STUBS + 0x4000)

    def reset(self):
        self.top = self.base
        self.sizes = {}

    def alloc(self, size, align=16):
        align = max(align, 16)
        self.top = (self.top + align - 1) & ~(align - 1)
        p = self.top
        self.top += (size + 15) & ~15
        self.sizes[p] = size
        return p

    def _ret(self, value, pops):
        uc = self.e.uc
        sp = uc.reg_read(UC_X86_REG_ESP)
        ret = struct.unpack('<I', bytes(uc.mem_read(sp, 4)))[0]
        uc.reg_write(UC_X86_REG_EAX, value)
        uc.reg_write(UC_X86_REG_ESP, sp + 4 + pops)
        uc.reg_write(UC_X86_REG_EIP, ret)

    def _args(self, n):
        uc = self.e.uc
        sp = uc.reg_read(UC_X86_REG_ESP)
        return list(struct.unpack('<%dI' % n, bytes(uc.mem_read(sp + 4, 4 * n))))

    def _crt(self, name):
        uc = self.e.uc
        if name == 'memset':
            d, v, n = self._args(3)
            uc.mem_write(d, bytes([v & 0xFF]) * n)
            self._ret(d, 0)
        elif name in ('EnterCriticalSection', 'LeaveCriticalSection'):  # one thread
            self._args(1)
            self._ret(0, 4)
        elif name in ('memcpy', 'memmove'):
            d, s, n = self._args(3)
            uc.mem_write(d, bytes(uc.mem_read(s, n)))
            self._ret(d, 0)
        elif name == '__libm_sse2_acosf':  # xmm0 (a float) in, xmm0 out
            x = self._xmm_float(UC_X86_REG_XMM0)
            r = math.acos(max(-1.0, min(1.0, x))) if abs(x) <= 1.0 else float('nan')
            self._set_xmm_float(UC_X86_REG_XMM0, r)
            self._ret(0, 0)
        elif name == '__libm_sse2_atan2':  # xmm0 = y, xmm1 = x (doubles)
            y = self._xmm_double(UC_X86_REG_XMM0)
            x = self._xmm_double(UC_X86_REG_XMM1)
            self._set_xmm_double(UC_X86_REG_XMM0, math.atan2(y, x))
            self._ret(0, 0)
        elif name == 'qsort':
            # (base, count, width, compare): the hull code calls it with one element (0x8F8760 compares
            # linked lists); a longer array would need the comparator run, not done here
            base, count, width, cmp = self._args(4)
            if count >= 2:
                raise RuntimeError('qsort of %d elements, compare %x' % (count, cmp))
            self._ret(0, 0)
        else:
            raise RuntimeError('the hull code called the CRT\'s ' + name)

    def _xmm_float(self, reg):
        v = self.e.uc.reg_read(reg)
        return struct.unpack('<f', struct.pack('<I', v & 0xFFFFFFFF))[0]

    def _set_xmm_float(self, reg, f):
        v = self.e.uc.reg_read(reg)
        bits = struct.unpack('<I', struct.pack('<f', f))[0]
        self.e.uc.reg_write(reg, (v & ~0xFFFFFFFF) | bits)

    def _xmm_double(self, reg):
        v = self.e.uc.reg_read(reg)
        return struct.unpack('<d', struct.pack('<Q', v & 0xFFFFFFFFFFFFFFFF))[0]

    def _set_xmm_double(self, reg, d):
        v = self.e.uc.reg_read(reg)
        bits = struct.unpack('<Q', struct.pack('<d', d))[0]
        self.e.uc.reg_write(reg, (v & ~0xFFFFFFFFFFFFFFFF) | bits)

    def _hook(self, uc, address, size, user):
        if address in self.imports:
            self._crt(self.imports[address])
        elif address == STUBS + 0x10:  # allocate(size, align)
            n, a = self._args(2)
            self._ret(self.alloc(n, a), 8)
        elif address == STUBS + 0x20:  # reallocate(ptr, size, align)
            p, n, a = self._args(3)
            q = self.alloc(n, a)
            old = self.sizes.get(p, 0)
            if p and old:
                uc.mem_write(q, bytes(uc.mem_read(p, min(old, n))))
            self._ret(q, 12)
        elif address == STUBS + 0x30:  # free(ptr)
            self._args(1)
            self._ret(0, 4)

    def build(self, points, tolerance=0.03):
        """points: a list of (x, y, z); returns the shape's address, or None when quickhull fails"""
        e = self.e
        self.reset()
        n = len(points)
        buf = self.alloc(max(n, 1) * 12)
        flat = [float(c) for p in points for c in p]
        e.write_floats(buf, flat)
        frame = self.alloc(0x100)  # the loader's stack frame: +0x20 the descriptor, +0x30 the state
        desc = frame + 0x20
        e.write_u32(desc, [buf, n, n])
        state = frame + 0x40
        e.write_u32(state, [0] * 6)
        e.write_u32(frame, [0] * 4)
        tol = struct.unpack('<I', struct.pack('<f', tolerance))[0]
        err = e.call(0x8F5BC0, [desc, tol], ecx=state, limit=LIMIT)
        if err & 0xFFFFFFFF:
            return None
        s = e.read_u32(state, 6)
        shape = self.alloc(0x140)
        e.write_u32(shape, [0] * 80)
        material = self.alloc(0x40)
        e.write_u32(material, [0] * 16)
        # 0x8F7B40(vertices, vertex count, triangles, triangles x 3, material): what 0x881980 pushes
        e.call(0x8F7B40, [s[0], s[1], s[3], s[4] * 3, material], ecx=shape, limit=LIMIT)
        e.call(0x8FA840, [1], ecx=shape, limit=LIMIT)
        return shape
