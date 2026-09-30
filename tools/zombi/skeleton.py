"""Skeletons (.skn, tag SKN_, version 21): the bones, and the Edge skeleton the animations run on.

Loader 0x635D20 (version 21 path), fields by label:
  u32 numBones
  per bone: 16 x f32 bonePose (a 4x4, rows X, Y, Z axes then the translation: the bind transform
            relative to the parent), u32 father (-1 for a root), u16 bone.m_flags, u32 bone.m_symmetric,
            u32 bone.m_channel (the name's hash, the id the SKL_* natives and the animations use),
            u16 bone.m_oldChannel, u32 nameLen + string (u32 size, then that many bytes)
  u32 b_HasMorph (0x636950; morph targets follow when set, none in the player's skeleton)
  u32 numBps + per body part: u32 namelen, name, u32 numWeights, numWeights x (u32 rank, f32 weight)
  u32 skeletonLenPC + an Edge skeleton ('ES03', below); u32 skeletonLenPS3 + the PS3 one (skipped).

The Edge skeleton (the PC copy is kept at skn+0x74) is what the animation job reads [V: 0xC2E3A0,
0xC376C0, 0xC34750]. Offsets below are relative to the ES03 blob; "rel" fields are self-relative
(value + field offset, 0 = none):
  +0x00 'ES03' (u32 0x45533033)   +0x04 u32 size
  +0x10 u16 numJoints              +0x12 u16 numUserChannels
  +0x18 rel -> bind pose: numJoints x 48 bytes = quaternion (x, y, z, w), translation (x, y, z, 1),
               scale (x, y, z, 1); the same bind transforms as the bone list [V: data]
  +0x20 rel -> numJoints x u32 joint name hashes (= bone.m_channel, in bone order) [V: data, 0xC376C0]
  +0x40 (u16 joint, u16 parent) pairs (0xFFFF for a root), in an order of the Edge runtime's own, with
        repeats (joint 10 appears twice in the player's): not a table indexed by joint. The joint
        matrices are composed with the bones' fathers [V: 0xC2E3A0 takes an int32 parent per joint].
Other ES03 fields (+0x14, +0x1C, +0x24..+0x2C) aren't read by the animation code traced so far.

See docs/formats/animation.md.
"""

import struct
from dataclasses import dataclass, field

from .resource import Reader, Resource

ES03_TAG = 0x45533033


def _rel(blob, off):
    value = struct.unpack_from("<I", blob, off)[0]
    return 0 if value == 0 else off + value


@dataclass
class Bone:
    name: str
    hash: int           # bone.m_channel
    parent: int         # father, -1 for a root
    flags: int
    symmetric: int
    local: tuple        # bonePose: 16 floats, rows X, Y, Z, T (row vectors)


@dataclass
class JointPose:
    """One joint's local transform, as the Edge runtime stores it."""
    rotation: list      # quaternion (x, y, z, w)
    translation: list   # (x, y, z)
    scale: list         # (x, y, z)

    def copy(self):
        return JointPose(list(self.rotation), list(self.translation), list(self.scale))


@dataclass
class EdgeSkeleton:
    num_joints: int
    num_user_channels: int
    bind: list = field(default_factory=list)     # JointPose per joint
    hashes: list = field(default_factory=list)   # joint name hashes


@dataclass
class Skeleton:
    bones: list
    edge: EdgeSkeleton
    body_parts: list

    def find(self, name_or_hash):
        for i, b in enumerate(self.bones):
            if b.name == name_or_hash or b.hash == name_or_hash:
                return i
        return -1

    @property
    def parents(self):
        return [b.parent for b in self.bones]


def parse_edge_skeleton(blob):
    tag, size = struct.unpack_from("<II", blob, 0)
    if tag != ES03_TAG:
        raise ValueError(f"not an Edge skeleton: {blob[:4]!r}")
    num_joints, num_user = struct.unpack_from("<HH", blob, 0x10)
    s = EdgeSkeleton(num_joints, num_user)
    bind = _rel(blob, 0x18)
    for j in range(num_joints):
        v = struct.unpack_from("<12f", blob, bind + 48 * j)
        s.bind.append(JointPose(list(v[0:4]), list(v[4:7]), list(v[8:11])))
    s.hashes = list(struct.unpack_from(f"<{num_joints}I", blob, _rel(blob, 0x20)))
    return s


def parse_skeleton(data):
    res = Resource(data)
    if res.tag != "SKN_":
        raise ValueError(f"not a skeleton: {res.tag}")
    if res.version != 21:
        raise ValueError(f"only version 21 is read (got {res.version})")
    r = Reader(res.data)
    bones = []
    for _ in range(r.u32()):
        local = r.floats(16)
        father = struct.unpack("<i", struct.pack("<I", r.u32()))[0]
        flags = r.u16()
        symmetric = r.u32()
        channel = r.u32()
        r.u16()  # bone.m_oldChannel
        r.u32()  # nameLen
        size = r.u32()
        name = r.data[r.pos:r.pos + size].split(b"\0")[0].decode("latin1")
        r.skip(size)
        bones.append(Bone(name, channel, father, flags, symmetric, local))
    if r.u32():
        raise ValueError("morph targets aren't read")
    body_parts = []
    for _ in range(r.u32()):
        n = r.u32()
        part = r.data[r.pos:r.pos + n]
        r.skip(n)
        weights = [(r.u32(), r.f32()) for _ in range(r.u32())]
        body_parts.append((part, weights))
    n = r.u32()
    edge = parse_edge_skeleton(r.data[r.pos:r.pos + n])
    r.skip(n)
    r.skip(r.u32())  # the PS3 copy
    if r.remaining:
        raise ValueError(f"{r.remaining} bytes left over")
    return Skeleton(bones, edge, body_parts)
