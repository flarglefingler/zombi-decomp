"""Animations: the track list (.trl, tag TRL_, version 34) and the Edge animation ('EA05') inside it.

Track list, loader 0x837100 (section 1, little-endian):
  u32 m_Flags (0x2: a signal block follows), f32 m_FrameDelay (1/30),
  [signals, 0x797730: u16 dummy_default (0xC0DE, then u32 version), u32 size,
   size x (u32 m_id (the list id: 2000 sounds, 6000/4001/... gamecode ids), u32 len,
           len x signal (0x835A80): f32 m_time, f32 m_length, u32 m_flags, u32 type,
                 type 0: u32 m_id; type 1 (a sound): u32 m_mdfRank, u32 m_soundBank, u32 m_soundId,
                 u32 m_channel)],
  u32 edgeAnimSize, edgeAnimSize bytes: the Edge animation (kept 16-aligned at trl+0x14),
  u32 isEdgeAnimOrig, f32 m_speed. The track list's duration (trl+0xC) is the animation's (+4).

Edge animation ('EA05', u32 0x45413035, checked at 0xC348CA); "rel" = self-relative offset:
  +0x00 tag  +0x04 f32 duration  +0x08 f32 sample frequency (29.999994 in every file)
  +0x0C u16 header size (= frame set 0's offset)  +0x0E u16 joint count (the hash table)
  +0x10 u16 frame count  +0x12 u16 frame set entries (the last one only ends the previous set)
  +0x14 u16 (8192)  +0x16..+0x24: u16 counts of the channels: constant rotation, translation,
  scale, user, then animated rotation, translation, scale, user  +0x26 u8 bit-packing flags
  (bit 0 R, 1 T, 2 S, 3 user; 0 in every file)  +0x28 u32 per-joint weight bytes (+0x2C/+0x34)
  +0x38 rel -> frame set offsets (8 bytes each, +4 = the set's offset in the animation)
  +0x3C rel -> frame set table (u16 first frame, u16 intermediate frames n)
  +0x40 / +0x44 / +0x48 / +0x4C rel -> constant rotations (48 bits each), translations and scales
  (3 x f32), user values  +0x50 rel -> packing specs (unused)  +0x60 rel -> joint name hashes
  +0x70 channel index lists (u16 indices into the hash table; constant R padded to 8 entries, the
  rest to 4), in the order of the counts.
Frame set (0xAA3E90): 8 x u16 sizes, then the first frame's R, T, S, user blocks (sizes 0..3), the
  key bits (channels x n bits, big-endian, MSB first: bit p = frame p + 1 of the set has a key),
  the keys' R, T, S (4-aligned after), user blocks (sizes 4..7), then 16-aligned the next set's
  8 sizes and first frame, which is this set's last frame (n + 1).
Rotations are 48-bit smallest-three quaternions, three big-endian u16 words w0 w1 w2 (0xAAB620):
  a = w0, b = w1 >> 1, c = ((w1 & 1) << 16 | w2) >> 2, each x 4.315969e-05 - 0.70710677 (sqrt 2 / 32767
  and 1 / sqrt 2), the fourth = sqrt(1 - a² - b² - c²) inserted at index w2 & 3 of (x, y, z, w).
Keys are interpolated by Edge's approximated slerp (0xAA9B70) and translations linearly (0xAA8700).

See docs/formats/animation.md.

Command line (from the repo root):
  python -m tools.zombi.animation <Data> <key> [--bone CamProp1] [--skn 05D190B2] [--dt 0.0333]
      [--time seconds] [--var KEY=VALUE ...]
  <key> an .ack lists its actions; a .trl prints its signals and the bone's object-space position and
  yaw/pitch/roll over one play; an .act plays its item's tree (mixes weighted by --var) the same way.
  Example: the first-person walk at 3 m/s: A8D001F7 --var 0=0.01 --var 1=1 --var 2=1 --var 3=0.01
"""

import argparse
import math
import struct
import sys
from dataclasses import dataclass, field

from .resource import Resource
from .skeleton import JointPose

EA05_TAG = 0x45413035
QUAT_SCALE = 4.315969e-05
QUAT_BIAS = 0.70710677


def _rel(blob, off):
    value = struct.unpack_from("<I", blob, off)[0]
    return 0 if value == 0 else off + value


def _pad(n, m):
    return (n + m - 1) & ~(m - 1)


def decode_quat48(blob, off):
    """0xAAB620 / 0xAA9B70's key decoding."""
    w0, w1, w2 = struct.unpack_from(">3H", blob, off)
    a = w0 * QUAT_SCALE - QUAT_BIAS
    b = (w1 >> 1) * QUAT_SCALE - QUAT_BIAS
    c = ((((w1 & 1) << 16) | w2) >> 2) * QUAT_SCALE - QUAT_BIAS
    s = 1.0 - a * a - b * b - c * c
    q = [a, b, c]
    q.insert(w2 & 3, math.sqrt(s) if s > 0.0 else 0.0)
    return q


def _acos_edge(d):
    """The slerps' acos: (1.5707963 - (0.2145988 - (0.08897899 - 0.050174303 d²) d) d) sqrt(1 - d).
    The exe takes sqrt(1 - d) as r - r d with r = rsqrtps(1 - d), whose precision depends on the CPU."""
    return (1.5707963 - (0.2145988 - (0.08897899 - 0.050174303 * d * d) * d) * d) * math.sqrt(1.0 - d)


def _sin_edge(x):
    x2 = x * x
    return ((((x2 * 2.7526e-06 - 0.000198409) * x2 + 0.008333332) * x2 - 0.16666667) * x2 + 1.0) * x


def slerp_edge(q0, q1, t):
    """Edge's slerp (0xAA9B70 for keys, 0xC35410 for poses): shortest path, linear above 0.999."""
    d = sum(x * y for x, y in zip(q0, q1))
    sign = 1.0
    if d < 0.0:
        sign, d = -1.0, -d
    if d > 0.999:
        w0, w1 = 1.0 - t, t
    else:
        theta = _acos_edge(d)
        inv = 1.0 / _sin_edge(theta)
        w0 = _sin_edge(theta * (1.0 - t)) * inv
        w1 = _sin_edge(theta * t) * inv
    w0 *= sign
    return [b * w1 + a * w0 for a, b in zip(q0, q1)]


@dataclass
class Signal:
    time: float
    length: float
    flags: int
    type: int          # 0: an id, 1: a sound
    payload: tuple     # type 0: (m_id,); type 1: (m_mdfRank, m_soundBank, m_soundId, m_channel)


@dataclass
class EdgeAnimation:
    blob: bytes
    duration: float = 0.0
    frequency: float = 0.0
    header_size: int = 0
    num_frames: int = 0
    counts: tuple = ()           # constant R, T, S, U, animated R, T, S, U
    hashes: list = field(default_factory=list)
    lists: list = field(default_factory=list)   # joint index lists, same order as the counts
    frame_sets: list = field(default_factory=list)   # (first frame, n, offset)

    @classmethod
    def parse(cls, blob):
        tag, duration, frequency = struct.unpack_from("<Iff", blob, 0)
        if tag != EA05_TAG:
            raise ValueError(f"edgeAnim: unexpected animation tag {blob[:4]!r}")
        a = cls(blob, duration, frequency)
        a.header_size, num_joints, a.num_frames, entries = struct.unpack_from("<4H", blob, 0x0C)
        a.counts = struct.unpack_from("<8H", blob, 0x16)
        if blob[0x26]:
            raise ValueError("bit-packed channels aren't read (no shipped animation has them)")
        a.hashes = list(struct.unpack_from(f"<{num_joints}I", blob, _rel(blob, 0x60)))
        p = 0x70
        for i, n in enumerate(a.counts):
            a.lists.append(struct.unpack_from(f"<{n}H", blob, p))
            p += _pad(n, 8 if i == 0 else 4) * 2
        offsets, table = _rel(blob, 0x38), _rel(blob, 0x3C)
        for i in range(entries):
            first, n = struct.unpack_from("<HH", blob, table + 4 * i)
            a.frame_sets.append((first, n, struct.unpack_from("<I", blob, offsets + 8 * i + 4)[0]))
        return a

    def _const(self):
        b = self.blob
        out = {}
        for kind, base, stride in ((0, _rel(b, 0x40), 6), (1, _rel(b, 0x44), 12), (2, _rel(b, 0x48), 12)):
            for i, joint in enumerate(self.lists[kind]):
                if kind == 0:
                    v = decode_quat48(b, base + 6 * i)
                else:
                    v = list(struct.unpack_from("<3f", b, base + stride * i))
                out.setdefault(joint, [None, None, None])[kind] = v
        return out

    def _set_blocks(self, index):
        b = self.blob
        first, n, off = self.frame_sets[index]
        h = struct.unpack_from("<8H", b, off)
        blocks = {"n": n, "A": [off + 16], "K": []}
        for size in h[:3]:
            blocks["A"].append(blocks["A"][-1] + size)
        blocks["bits"] = blocks["A"][3] + h[3]
        k = blocks["bits"] + ((sum(self.counts[4:]) * n + 7) >> 3)
        blocks["K"] = [k, k + h[4], k + h[4] + h[5]]
        user = (blocks["K"][2] + h[6] + 3) & ~3
        h2 = (user + h[7] + 15) & ~15
        h2s = struct.unpack_from("<8H", b, h2)
        blocks["B"] = [h2 + 16, h2 + 16 + h2s[0], h2 + 16 + h2s[0] + h2s[1]]
        return blocks

    def locate(self, time):
        """Stage 2 and 3 of 0xC34750: the frame set, the frame in it and the fraction."""
        frame = max(0.0, time * self.frequency)
        whole = int(frame)
        lo, hi = 0, len(self.frame_sets) - 1
        while lo + 1 < hi:
            mid = (lo + hi) >> 1
            if whole < self.frame_sets[mid][0]:
                hi = mid
            else:
                lo = mid
        first, n, _ = self.frame_sets[lo]
        f = frame - first
        idx = int(f)
        frac = f - idx
        if idx > n:
            idx, frac = n, 1.0
        return lo, idx, frac

    def evaluate(self, time):
        """{animation joint index: [rotation, translation, scale]} (None where the file has no channel)."""
        out = self._const()
        if len(self.frame_sets) < 2:
            return out
        b = self.blob
        index, idx, frac = self.locate(time)
        blocks = self._set_blocks(index)
        n = blocks["n"]
        channel = 0
        for kind in range(3):
            run = 0
            stride = 6 if kind == 0 else 12
            for c, joint in enumerate(self.lists[4 + kind]):
                start = (channel + c) * n
                keys = [(b[blocks["bits"] + ((start + p) >> 3)] >> (7 - ((start + p) & 7))) & 1 for p in range(n)]
                total, before = sum(keys), sum(keys[:idx])
                f0 = next((p + 1 for p in range(idx - 1, -1, -1) if keys[p]), 0)
                f1 = next((p + 1 for p in range(idx, n) if keys[p]), n + 1)

                def value(off):
                    return decode_quat48(b, off) if kind == 0 else list(struct.unpack_from("<3f", b, off))

                k0 = value(blocks["A"][kind] + stride * c if before == 0 else blocks["K"][kind] + stride * (run + before - 1))
                k1 = value(blocks["B"][kind] + stride * c if before == total else blocks["K"][kind] + stride * (run + before))
                u = (idx - f0 + frac) / (f1 - f0)
                v = slerp_edge(k0, k1, u) if kind == 0 else [x0 + (x1 - x0) * u for x0, x1 in zip(k0, k1)]
                out.setdefault(joint, [None, None, None])[kind] = v
                run += total
            channel += self.counts[4 + kind]
        return out


@dataclass
class TrackList:
    flags: int
    frame_delay: float
    signals: list          # (list id, [Signal])
    animation: EdgeAnimation
    is_edge_anim_orig: int
    speed: float


def parse_track_list(data):
    res = Resource(data)
    if res.tag != "TRL_":
        raise ValueError(f"not a track list: {res.tag}")
    if res.version < 0x21:
        raise ValueError(f"version {res.version} has tracks, which aren't read")
    d = res.data
    p = 0
    flags, frame_delay = struct.unpack_from("<If", d, p)
    p += 8
    signals = []
    if flags & 2:
        dummy, = struct.unpack_from("<H", d, p)
        p += 2
        if dummy == 0xC0DE:
            p += 4  # version
        count, = struct.unpack_from("<I", d, p)
        p += 4
        for _ in range(count):
            list_id, length = struct.unpack_from("<II", d, p)
            p += 8
            lst = []
            for _ in range(length):
                t, ln, fl, typ = struct.unpack_from("<ffII", d, p)
                p += 16
                if typ == 0:
                    payload = struct.unpack_from("<I", d, p)
                    p += 4
                else:
                    payload = struct.unpack_from("<4I" if res.version > 0x21 else "<3I", d, p)
                    p += len(payload) * 4
                lst.append(Signal(t, ln, fl, typ, payload))
            signals.append((list_id, lst))
    size, = struct.unpack_from("<I", d, p)
    p += 4
    anim = EdgeAnimation.parse(d[p:p + size]) if size else None
    p += size
    orig, = struct.unpack_from("<I", d, p)
    p += 4
    speed = 0.0
    if res.version >= 0x20:
        speed, = struct.unpack_from("<f", d, p)
        p += 4
    if p != len(d):
        raise ValueError(f"{len(d) - p} bytes left over")
    return TrackList(flags, frame_delay, signals, anim, orig, speed)


def pose_from_animation(skeleton, anim, time):
    """A leaf's pose: the Edge skeleton's bind pose with the animation's channels written over it,
    matched to the skeleton's joints by name hash (0xC376C0)."""
    pose = [j.copy() for j in skeleton.edge.bind]
    index = {h: i for i, h in enumerate(skeleton.edge.hashes)}
    for joint, (r, t, s) in anim.evaluate(time).items():
        j = index.get(anim.hashes[joint])
        if j is None:
            continue
        if r is not None:
            pose[j].rotation = r
        if t is not None:
            pose[j].translation = t
        if s is not None:
            pose[j].scale = s
    return pose


def blend_poses(a, b, alpha):
    """Edge's linear blend (0xC35410), without per-joint weights: slerp the rotations, lerp the rest."""
    out = []
    for p, q in zip(a, b):
        out.append(JointPose(slerp_edge(p.rotation, q.rotation, alpha),
                             [x + (y - x) * alpha for x, y in zip(p.translation, q.translation)],
                             [x + (y - x) * alpha for x, y in zip(p.scale, q.scale)]))
    return out


def joint_matrix(pose):
    """The job's joint matrix (0xC2E3A0): rows X, Y, Z (scaled) and the translation, from the normalised quaternion."""
    n = math.sqrt(sum(v * v for v in pose.rotation)) or 1.0
    x, y, z, w = (v / n for v in pose.rotation)
    sx, sy, sz = pose.scale
    x2, y2, z2 = x + x, y + y, z + z
    return [
        [sx * (1 - y2 * y - z2 * z), sx * (x * y2 + z2 * w), sx * (x * z2 - y2 * w), 0.0],
        [sy * (x * y2 - z2 * w), sy * (1 - x2 * x - z2 * z), sy * (y * z2 + x2 * w), 0.0],
        [sz * (x * z2 + y2 * w), sz * (y * z2 - x2 * w), sz * (1 - y2 * y - x2 * x), 0.0],
        [pose.translation[0], pose.translation[1], pose.translation[2], 1.0],
    ]


def _mul(a, b):
    return [[sum(a[i][k] * b[k][j] for k in range(4)) for j in range(4)] for i in range(4)]


def owner_matrices(skeleton, pose):
    """Each joint's matrix in the object's space: local x parent's, row vectors (0xC2E3A0)."""
    mats = []
    parents = skeleton.parents
    for j, p in enumerate(pose):
        m = joint_matrix(p)
        parent = parents[j]
        mats.append(m if parent < 0 else _mul(m, mats[parent]))
    return mats


def _euler(m):
    """Yaw (about Z), pitch (about X), roll (about Y) in degrees of a matrix whose rows are X right, Y forward, Z up."""
    fwd, up = m[1], m[2]
    yaw = math.degrees(math.atan2(-fwd[0], fwd[1]))
    pitch = math.degrees(math.asin(max(-1.0, min(1.0, fwd[2]))))
    roll = math.degrees(math.atan2(-m[0][2], up[2]))
    return yaw, pitch, roll


def main(argv=None):
    from .action import TreePlayer, parse_ack, parse_act
    from .bfz import BfzLibrary
    from .skeleton import parse_skeleton

    ap = argparse.ArgumentParser(prog="python -m tools.zombi.animation",
                                 description="Decode ZOMBI animations and print a bone's object-space motion.")
    ap.add_argument("data", help="the game's Data directory")
    ap.add_argument("key", help="a .trl, .act or .ack key (hex)")
    ap.add_argument("--skn", default="05D190B2", help="skeleton key (default H_M_reg_Skelet.skn)")
    ap.add_argument("--bone", default="CamProp1")
    ap.add_argument("--dt", type=float, default=1.0 / 30.0, help="time step in seconds (default 1/30)")
    ap.add_argument("--time", type=float, help="how long to play (default: one cycle)")
    ap.add_argument("--item", type=int, default=0, help="the action's item")
    ap.add_argument("--var", action="append", default=[], metavar="KEY=VALUE",
                    help="a tree variable (the mix weights); the gamecode clamps them to >= 0.01")
    args = ap.parse_args(argv)

    lib = BfzLibrary(args.data)
    key = int(args.key, 16)

    def name(k):
        hits = lib.locate(k)
        return hits[0][1].name if hits else "?"

    kname = name(key)
    if kname.endswith(".ack"):
        for number, act in sorted(parse_ack(lib.read(key)).items()):
            print(f"{number:4d}  {act:08X}  {name(act)}")
        return 0

    skel = parse_skeleton(lib.read(int(args.skn, 16)))
    bone = skel.find(args.bone)
    if bone < 0:
        sys.exit(f"no bone {args.bone}")

    def trl(k):
        tl = parse_track_list(lib.read(k))
        return tl.animation

    if kname.endswith(".act"):
        action = parse_act(lib.read(key))
        item = action.items[args.item]
        print(f"{kname}: loop item {action.loop_item}, {len(action.items)} item(s); item {args.item}: "
              f"trl {item.trl:08X}, repeats {item.repeats}, freq x{item.freq_mul}, transitions "
              + ", ".join(f"(dest {t.dest_action:#x}, via {t.trans_action:#x}, {t.blend_frames}/60 s, flags {t.flags:#x})"
                          for t in item.transitions))
        if item.tree is None:
            anims = {item.trl: trl(item.trl)}
            from .action import Node, Tree
            root = Node(4, 1, -1, trl=item.trl)
            tree = Tree(root, [root], [], {})
        else:
            tree = item.tree
            anims = {n.trl: trl(n.trl) for n in tree.nodes if n.type == 4}
            for n in tree.nodes:
                extra = f" trl {n.trl:08X} {name(n.trl)} ({anims[n.trl].duration:.4f} s)" if n.type == 4 else ""
                if n.type == 5:
                    extra = f" mode {n.mode}, weights {n.weights}, bindings (slot, var) {n.var_bindings}"
                print(f"  node {n.handle} {n.type_name} parent {n.parent}{extra}")
        variables = {}
        for kv in args.var:
            k, v = kv.split("=")
            variables[int(k, 0)] = float(v)
        player = TreePlayer(tree, anims, variables)
        length = args.time if args.time is not None else player.duration(tree.root)
        print(f"cycle {player.duration(tree.root):.4f} s")
        steps = int(round(length / args.dt))
        print(f"{'t':>7} {'x':>8} {'y':>8} {'z':>8} {'yaw':>7} {'pitch':>7} {'roll':>7}  ({args.bone}, object space)")
        for s in range(steps + 1):
            m = owner_matrices(skel, player.pose(skel))[bone]
            print(f"{s * args.dt:7.4f} {m[3][0]:8.4f} {m[3][1]:8.4f} {m[3][2]:8.4f} "
                  + " ".join(f"{a:7.2f}" for a in _euler(m)))
            player.advance(args.dt)
        return 0

    tl = parse_track_list(lib.read(key))
    anim = tl.animation
    print(f"{kname}: {anim.duration:.4f} s at {anim.frequency} Hz, {anim.num_frames} frames, "
          f"frame sets {[(f, n) for f, n, _ in anim.frame_sets]}, channels (const R T S U, anim R T S U) {anim.counts}")
    for list_id, signals in tl.signals:
        for sg in signals:
            print(f"  signal list {list_id}: t {sg.time:.4f} len {sg.length:.4f} flags {sg.flags:#x} type {sg.type} {sg.payload}")
    length = args.time if args.time is not None else anim.duration
    steps = int(round(length / args.dt))
    print(f"{'t':>7} {'x':>8} {'y':>8} {'z':>8} {'yaw':>7} {'pitch':>7} {'roll':>7}  ({args.bone}, object space)")
    for s in range(steps + 1):
        t = s * args.dt
        m = owner_matrices(skel, pose_from_animation(skel, anim, t))[bone]
        print(f"{t:7.4f} {m[3][0]:8.4f} {m[3][1]:8.4f} {m[3][2]:8.4f} " + " ".join(f"{a:7.2f}" for a in _euler(m)))
    return 0


if __name__ == "__main__":
    sys.exit(main())
