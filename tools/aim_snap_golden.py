"""Golden vectors for the pad look's aim-assist snap and the view projections, made by running the exe's and
the DLL's own code.

    python3 tools/aim_snap_golden.py <ZOMBI.exe> <Rabbids.win32.f.dll> tools/aim_snap_golden.txt

Two things are checked against code the repository didn't write (an x86 emulator, Unicorn: pip install unicorn
pefile numpy, as for tools/motion_pairs_golden.py, whose emulator this extends with the DLL's image):

  - the exe's CAM_View3Dto2D (0x649DF0 -> 0x48C7A0) and CAM_View2Dto3D (0x649D10 -> 0x48C510) natives, run on a
    viewport that the exe's own 0x4B5B40 filled from invented camera frames (its matrix blocks +0x30..+0x6F and
    their inverse, 0x478360), with the projection's fields set to the display the engine assumes (1280 x 720,
    no offset, the centre half the size, the scale (height / 2) / tan(focal / 2), the flag bit 0 for the
    perspective, deviations.md T69): the lines `V3 ...` and `V2 ...`. The viewport's +8 (the exe's CAM_View3Dto2D
    answers 0 0 0 while it's null) is nonzero: who sets it isn't traced (CAM_ViewMatrixSet 0x64A4C0 doesn't), so
    the engine has no such state and the no-camera answer isn't compared;
  - the DLL's `rabbids::AimingHelper` snap vector (0x102B2750, `snapVector`: the yaw and pitch that carry the
    crosshair onto a zombie's bones' span, docs/gameplay/firearms.md 7.4), run with its AI function table's
    CAM slots pointing at those exe natives, its object's matrix (vt+0x3C) a stub and the helper's four snap
    bones and offsets invented: the lines `SN ...`.

  - the DLL's `0x103000A0` (a matrix turned about an axis read through its own 3x3, the first person's view pitch and
    kick yaw, 0x10079F40 / 0x10079F60), run on invented frames: the lines `TA ...`.

The file is the input of `ZOMBI --headless --check-aim-snap tools/aim_snap_golden.txt` (tools/regress.sh,
aim_snap), which runs the engine's cam::CAM_View3Dto2D / CAM_View2Dto3D and rabbids::AimingHelper::snapVector
on the same inputs. Nothing of the game's data is in the file: only numbers the code makes of invented values.
Line formats (floats as 8 hex digits of their bits):

    V3 <focal> <frame: 12 (rows X, Y, Z, T)> <point 3> | <out 3>            CAM_View3Dto2D
    V2 <focal> <frame: 12> <point 3> | <out 3>                              CAM_View2Dto3D
    SN <focal> <view frame: 12> <object frame: 12> <point 2> <offsets 2> <bones: 4 x (id factor x y z)> | <yaw pitch>
    TA <angle> <axis 3> <frame: 16, a Mat4's elements> | <result: 16>     0x103000A0, bit for bit (the 4th element of
                                                                         each row is not written by it)

The exe's scale is the f32 of the double (height / 2) / tan(focal / 2); the engine takes it through its own f32
tangent, so the check compares the engine within a few units in the last place (the projections) and a few
1e-6 radians (the snap's angles, whose acos is the DLL's own libm's) and reports the largest differences.
"""
import math
import os
import random
import struct
import sys

import numpy as np
import pefile
from unicorn import UC_HOOK_CODE, UC_PROT_ALL
from unicorn.x86_const import UC_X86_REG_EAX, UC_X86_REG_EIP, UC_X86_REG_ESP, UC_X86_REG_XMM0

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from motion_pairs_golden import Emu  # the same Unicorn harness

rng = random.Random(0x102B2750)

# ZOMBI.exe: the render context pointer (DAT_00D32724) whose +0x7618 is the viewport array (0x615560, 0x178 each)
K3D = 0xD32724
VIEWPORTS = 0x7618
VIEWPORT_SIZE = 0x178
# The DLL: its AI function table pointer (0x1035C308) and the snap vector (0x102B2750)
TABLE_POINTER = 0x1035C308
SNAP = 0x102B2750
TURN = 0x103000A0  # the matrix turned about an axis of its own (the first person's view pitch)
NATIVES = {198: 0x649D10, 199: 0x649DF0, 200: 0x649ED0, 205: 0x64A280, 209: 0x64A5A0, 211: 0x64AA40}
WIDTH, HEIGHT = 1280, 720


def bits(x):
    return struct.unpack('<I', struct.pack('<f', x))[0]


def hx(values):
    return ' '.join('%08X' % bits(v) for v in values)


class TwoImages(Emu):
    """The exe's emulator with the gamecode DLL's image beside it."""

    def __init__(self, exe, dll):
        super().__init__(exe)
        pe = pefile.PE(dll)
        base = pe.OPTIONAL_HEADER.ImageBase
        size = (pe.OPTIONAL_HEADER.SizeOfImage + 0xFFF) & ~0xFFF
        self.uc.mem_map(base, size, UC_PROT_ALL)
        for sec in pe.sections:
            self.uc.mem_write(base + sec.VirtualAddress, sec.get_data())
        # The C runtime's single-precision maths the DLL imports (MSVCR110's __libm_sse2_*f: the argument and the
        # result in xmm0). Their IAT slots point at stubs that return at once, the hook below computing the result
        # with Python's libm (correctly rounded to 32 bits, which the runtime's own routines are within an ulp of)
        self.libm = {}
        stubs = self.alloc(0x100)
        for slot, (name, fn) in {0x1031808C: ('acosf', math.acos), 0x10318090: ('asinf', math.asin),
                                 0x10318094: ('cosf', math.cos), 0x10318098: ('sinf', math.sin),
                                 0x103180A0: ('tanf', math.tan)}.items():
            at = stubs + len(self.libm) * 4
            self.uc.mem_write(at, b'\xC3')
            self.write_u32(slot, [at])
            self.libm[at] = fn
        self.uc.hook_add(UC_HOOK_CODE, self._libm, begin=stubs, end=stubs + 0x100)
        # The AI function table: the DLL calls [table + index * 4]; the CAM slots are the exe's natives
        self.table = self.alloc(2800 * 4)
        for index, native in NATIVES.items():
            self.write_u32(self.table + index * 4, [native])
        self.write_u32(TABLE_POINTER, [self.table])
        # The render context the natives find the viewports in
        self.k3d = self.alloc(VIEWPORTS + 4 * VIEWPORT_SIZE + 0x100)
        self.write_u32(K3D, [self.k3d])
        # The object's vt+0x3C (the matrix into the pushed pointer, ret 4): copies 16 floats from FRAME
        self.frame = self.alloc(64)
        self.stub = self.alloc(64)
        code = bytes([0x8B, 0x44, 0x24, 0x04, 0x57, 0x56, 0x51, 0xBE]) + struct.pack('<I', self.frame) + bytes([
            0x89, 0xC7, 0xB9, 0x10, 0x00, 0x00, 0x00, 0xF3, 0xA5, 0x59, 0x5E, 0x5F, 0xC2, 0x04, 0x00])
        self.uc.mem_write(self.stub, code)
        self.vtable = self.alloc(0x100)
        self.write_u32(self.vtable + 0x3C, [self.stub])
        self.object = self.alloc(0x20)
        self.write_u32(self.object, [self.vtable])
        self.helper = self.alloc(0x130)
        self.mark = self.heap_top  # what each case allocates is let go of at the next

    def _libm(self, uc, address, size, user):
        fn = self.libm.get(address)
        if fn is None:
            return
        x = struct.unpack('<f', struct.pack('<I', uc.reg_read(UC_X86_REG_XMM0) & 0xFFFFFFFF))[0]
        try:
            y = fn(x)
        except ValueError:
            y = float('nan')
        word = struct.unpack('<I', struct.pack('<f', y))[0]
        uc.reg_write(UC_X86_REG_XMM0, word)

    def viewport(self, index=0):
        return self.k3d + VIEWPORTS + index * VIEWPORT_SIZE

    def set_view(self, focal, frame, camera=True):
        """The viewport made as the engine assumes: the exe's 0x4B5B40 fills the matrices from `frame`."""
        v = self.viewport(0)
        self.uc.mem_write(v, bytes(VIEWPORT_SIZE))
        source = self.alloc(0x90)
        self.write_floats(source + 0x40, frame[0:3] + [0.0])
        self.write_floats(source + 0x50, frame[3:6] + [0.0])
        self.write_floats(source + 0x60, frame[6:9] + [0.0])
        self.write_floats(source + 0x80, frame[9:12] + [1.0])
        self.call(0x4B5B40, [source], ecx=v + 0x30)  # CAM_ViewMatrixSet's call (0x64A513: ecx = the viewport + 0x30)
        self.write_u32(v + 0x08, [0x1 if camera else 0])
        self.write_u32(v + 0x10, [WIDTH, HEIGHT, 0, 0])
        scale = np.float32((HEIGHT * 0.5) / math.tan(float(np.float32(focal)) * 0.5))
        self.write_floats(v + 0x20, [WIDTH * 0.5, HEIGHT * 0.5])
        self.write_floats(v + 0xB4, [focal])
        self.write_floats(v + 0x144, [float(scale)])
        self.write_u32(v + 0xB0, [1])
        return v

    def native(self, index, args):
        self.call(NATIVES[index], args)


def rnd_rotation():
    # rows X, Y, Z of a proper rotation (the engine's object frame), from a random axis and angle
    ax = np.array([rng.uniform(-1, 1) for _ in range(3)], dtype=np.float64)
    if np.linalg.norm(ax) < 1e-3:
        ax = np.array([0.0, 0.0, 1.0])
    ax /= np.linalg.norm(ax)
    a = rng.uniform(0, 2 * math.pi)
    c, s = math.cos(a), math.sin(a)
    x, y, z = ax
    m = np.array([[c + x * x * (1 - c), x * y * (1 - c) - z * s, x * z * (1 - c) + y * s],
                  [y * x * (1 - c) + z * s, c + y * y * (1 - c), y * z * (1 - c) - x * s],
                  [z * x * (1 - c) - y * s, z * y * (1 - c) + x * s, c + z * z * (1 - c)]])
    return m.T.astype(np.float32)


def look_rotation(yaw, pitch, roll=0.0):
    # a camera frame: X right, Y the sight, Z up
    cy, sy, cp, sp = math.cos(yaw), math.sin(yaw), math.cos(pitch), math.sin(pitch)
    sight = np.array([-sy * cp, cy * cp, sp])
    right = np.array([cy, sy, 0.0])
    up = np.cross(right, sight)
    if roll:
        cr, sr = math.cos(roll), math.sin(roll)
        right, up = right * cr + up * sr, up * cr - right * sr
    return np.array([right, sight, up], dtype=np.float32)


def frame_of(rows, pos):
    return [float(v) for row in rows for v in row] + [float(p) for p in pos]


def view_cases(e, count):
    lines = []
    for n in range(count):
        e.heap_top = e.mark
        mode = n % 7
        rows = look_rotation(rng.uniform(-3.2, 3.2), rng.uniform(-1.2, 1.2), rng.uniform(-0.3, 0.3)) \
            if mode else rnd_rotation()
        pos = [rng.uniform(-300, 300) if n % 5 == 0 else rng.uniform(-20, 20) for _ in range(3)]
        focal = rng.choice([0.4, 0.7853982, 0.9, 1.0, 1.2217305, 1.6]) if mode < 3 else rng.uniform(0.15, 2.5)
        focal = float(np.float32(focal))
        frame = frame_of(rows, pos)
        e.set_view(focal, frame)
        # a point: in front of the camera most of the time, sometimes behind it, on the plane, or far
        rel = [rng.uniform(-6, 6), rng.uniform(0.5, 40) if mode != 6 else rng.uniform(-10, 0.2), rng.uniform(-4, 4)]
        if n % 11 == 0:
            rel[1] = 0.0
        point = [float(np.float32(pos[i] + sum(rows[k][i] * rel[k] for k in range(3)))) for i in range(3)]
        inp, out = e.alloc(16), e.alloc(16)
        e.write_floats(inp, point)
        e.write_floats(out, [7.0, 7.0, 7.0])
        e.native(199, [0, 0, inp, out])
        r3 = e.read_floats(out, 3)
        lines.append('V3 %08X %s %s | %s' % (bits(focal), hx(frame), hx(point), hx(r3)))
        # the screen point: (x, y, depth), the inverse's input (depth zero and negative among them)
        screen = [rng.uniform(-0.2, 1.2), rng.uniform(-0.2, 1.2), rng.choice([0.0, rng.uniform(0.1, 60), -rng.uniform(0, 5)])]
        e.write_floats(inp, screen)
        e.write_floats(out, [7.0, 7.0, 7.0])
        e.native(198, [0, 0, inp, out])
        r2 = e.read_floats(out, 3)
        lines.append('V2 %08X %s %s | %s' % (bits(focal), hx(frame), hx(screen), hx(r2)))
    return lines


def snap_cases(e, count):
    lines = []
    out_lines = 0
    faults = 0
    while out_lines < count:
        e.heap_top = e.mark
        rows = look_rotation(rng.uniform(-3.2, 3.2), rng.uniform(-0.8, 0.8), rng.uniform(-0.1, 0.1))
        pos = [rng.uniform(-30, 30) for _ in range(3)]
        focal = float(np.float32(rng.choice([0.7853982, 0.9, 1.0, 1.2217305, rng.uniform(0.4, 1.6)])))
        view = frame_of(rows, pos)
        e.set_view(focal, view)
        # the zombie: a few metres to tens in front, its own frame (turned about Z, upright mostly)
        dist = rng.uniform(1.5, 25)
        lateral, height = rng.uniform(-0.3, 0.3) * dist, rng.uniform(-0.2, 0.2) * dist
        target = [pos[i] + rows[1][i] * dist + rows[0][i] * lateral + rows[2][i] * height for i in range(3)]
        yaw = rng.uniform(0, 2 * math.pi)
        obj_rows = np.array([[math.cos(yaw), math.sin(yaw), 0], [-math.sin(yaw), math.cos(yaw), 0], [0, 0, 1]],
                            dtype=np.float32)
        if rng.randrange(6) == 0:
            obj_rows = rnd_rotation()
        obj = frame_of(obj_rows, [float(np.float32(t)) for t in target])
        # the four bones (m_ShapeSnapBones: head, chest, two others), a name hash each (0: none), a weight
        # each and a position in the object's frame, standing: z the height
        bones = []
        # Four named bones: the DLL reads the screen points of a bone without a name from its stack, uninitialised
        # (AimingHelper.cpp), which no emulated run can stand for
        count_bones = 4
        heights = sorted(rng.uniform(0.0, 1.9) for _ in range(4))
        weights = [rng.uniform(0.0, 0.6) for _ in range(4)]
        for k in range(4):
            name = rng.randrange(1, 0xFFFFFFFF) if k < count_bones else 0
            bones.append((name, weights[k], rng.uniform(-0.45, 0.45), rng.uniform(-0.45, 0.45), heights[k]))
        if rng.randrange(5) == 0:
            rng.shuffle(bones)  # the span's lowest and highest need not be the first and last
        offsets = (rng.uniform(0.0, 0.3), rng.uniform(0.0, 0.3))
        point = (0.5, 0.5) if rng.randrange(4) else (rng.uniform(0.3, 0.7), rng.uniform(0.3, 0.7))
        # the helper (this): +0x1C the object, +0x7C the bones (0x14 each: id, factor, position), +0xCC the offsets
        e.uc.mem_write(e.helper, bytes(0x130))
        e.write_u32(e.helper + 0x1C, [e.object])
        for k, (name, factor, x, y, z) in enumerate(bones):
            at = e.helper + 0x7C + k * 0x14
            e.write_u32(at, [name])
            e.write_floats(at + 4, [factor, x, y, z])
        e.write_floats(e.helper + 0xCC, list(offsets))
        e.write_floats(e.frame, obj[0:3] + [0.0] + obj[3:6] + [0.0] + obj[6:9] + [0.0] + obj[9:12] + [1.0])
        pt, out = e.alloc(8), e.alloc(8)
        e.write_floats(pt, list(point))
        e.write_floats(out, [7.0, 7.0])
        try:
            e.call(SNAP, [out, pt, 0], ecx=e.helper, limit=200000)
        except Exception as err:  # an emulation fault: not a case
            print('fault', err, hex(e.uc.reg_read(UC_X86_REG_EIP)), file=sys.stderr)
            faults += 1
            assert faults < 20, 'the snap vector keeps faulting'
            continue
        yaw_pitch = e.read_floats(out, 2)
        if not all(math.isfinite(v) for v in yaw_pitch):
            continue
        flat = [v for b in bones for v in (b[1], b[2], b[3], b[4])]
        words = []
        for k, b in enumerate(bones):
            words.append('%08X %s' % (b[0], hx(flat[k * 4:k * 4 + 4])))
        lines.append('SN %08X %s %s %s %s %s | %s' % (bits(focal), hx(view), hx(obj), hx(point), hx(offsets),
                                                    ' '.join(words), hx(yaw_pitch)))
        out_lines += 1
    return lines


def turn_cases(e, count):
    """0x103000A0 (cdecl: out, in, angle, axis) on invented frames, the axis the DLL's X (view pitch) or Z (kick yaw)."""
    lines = []
    for n in range(count):
        e.heap_top = e.mark
        rows = rnd_rotation() if n % 3 else look_rotation(rng.uniform(-3, 3), rng.uniform(-1, 1), rng.uniform(-.2, .2))
        pos = [rng.uniform(-30, 30) for _ in range(3)]
        m = [float(v) for r in rows for v in r]
        frame = [m[0], m[1], m[2], 0.0, m[3], m[4], m[5], 0.0, m[6], m[7], m[8], 0.0, pos[0], pos[1], pos[2], 1.0]
        angle = float(np.float32(rng.uniform(-1.6, 1.6) if n % 5 else rng.uniform(-0.01, 0.01)))
        axis = (1.0, 0.0, 0.0) if n % 2 == 0 else (0.0, 0.0, 1.0)
        if n % 17 == 0:
            angle = 0.0
        inp, out, ax = e.alloc(64), e.alloc(64), e.alloc(16)
        e.write_floats(inp, frame)
        e.write_floats(out, [9.0] * 16)
        e.write_floats(ax, list(axis))
        e.call(TURN, [out, inp, bits(angle), ax])
        lines.append('TA %08X %s %s | %s' % (bits(angle), hx(axis), hx(frame), hx(e.read_floats(out, 16))))
    return lines


def main():
    exe, dll, out = sys.argv[1], sys.argv[2], sys.argv[3]
    e = TwoImages(exe, dll)
    lines = view_cases(e, 1200) + snap_cases(e, 1500) + turn_cases(e, 600)
    with open(out, 'w') as f:
        f.write('\n'.join(lines) + '\n')
    print('%d cases written to %s' % (len(lines), out))


if __name__ == '__main__':
    main()
