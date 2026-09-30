"""Actions: the action kit component (.aci), the kit (.ack), actions (.act) and their blend trees.

.aci (tag ACI, version 1), the component (class 15) an object carries; loader 0x806590:
  18-byte modifier header (u32 0xC0DEC0DE, u16 version, u32 flags, u16 type 15, u16 id, u32 reference),
  u32 kit key (.ack, loaded into mdf+0x2C), u32 second key (mdf+0x30, loaded by 0x8080F0; 0 in the
  player's), u32 mu32_DefaultSkl (mdf+0x34).
.ack (tag ACK, version 5); loader 0x806BA0:
  u32 numActions, u32 (a reference, 0 in every kit read), u32 numSeps + numSeps x 0x104 editor bytes.
  The actions are the reference table: each entry {key, 0x10000001, role} puts the .act `key` in slot
  `role` of the kit's 0x200 action pointers. The role is the action's number (ACT_CurSet's argument).
.act (tag ACT, version 60); loader 0x807260 (0x807460 opens the file):
  u8 loop item (action+2; 0xFF: the action ends after its last item), u8 item count (+4),
  u8 (+3), u32 m_editorFlags, then per item (0x836A80, 0x18 bytes in memory):
    u32 m_ref.m_key (a .trl, or 0 when the item has a tree), u16 u16_NumTransitions,
    per transition (0x857BC0): u16 u16_DestAction (0xFFFF any, 0xFFFE the fallback),
      u16 u16_TransAction (0xFFFF none), u8 blend frames (x 1/60 s), u8 flags,
    u16 u16_CustomFlags, u8 (+0x10), u8 repeats (+0x11), u8 item-to-item blend frames (+0x12),
    u8 (+0x13), f32 f32_FreqMul, u8 has tree, [tree]
  Tree (0x6E8490): u32 numNodes2go (1), then depth first while nodes remain:
    u32 nodeType (2..10), u32 nodeHandle, u32 parentHandle (-1 for the root), the node's own data
    (vt+0x44), u32 numChilds (added to the nodes to go);
    u32 numIds + numIds x (u32 nodeId, u32 nodeHandle); u32 num_vars + per var (0x77A010):
    u32 key, u32 type (0 i32, 1 f32, 2 vec3), the value.
  Node data: type 4 (anim, 0x782400): u32 .trl key. Type 5 (mix, 0x77FAC0): u32 num_weights,
    num_weights x f32, u32 m_leadHandle, u32 m_MixFlags, i8 mode, u32 num_vars,
    num_vars x (u32 slot, u32 key_id): weight `slot` follows tree variable `key_id`.
    Type 8 (speed mix, 0x784160): f32 m_mixSpeed, u32 has_ctrl_var, [u32 var key].
    The others (2 action, 3 item, 6 blend, 7, 9, 10) carry no data at version 60.
  Every one of the game's 1,695 .act parses to its last byte; their trees use only anim and mix
  (mode 0, flags 0, lead -1) nodes.

TreePlayer plays an item's tree the way the exe does for these two node types (docs/formats/
animation.md, "Evaluation"): a mix in mode 0 keeps its children in step, advancing a shared ratio
by dt / (the weight-averaged duration of its children), and blends them pairwise.
"""

import math
import struct
from dataclasses import dataclass, field

from .resource import Reader, Resource

NODE_TYPES = {2: "action", 3: "item", 4: "anim", 5: "mix", 6: "blend", 7: "type7", 8: "speedmix", 9: "type9",
              10: "type10"}


@dataclass
class Transition:
    dest_action: int
    trans_action: int
    blend_frames: int   # x 0.016666668 s
    flags: int


@dataclass
class Node:
    type: int
    handle: int
    parent: int
    children: list = field(default_factory=list)
    trl: int = 0                                   # anim
    weights: list = field(default_factory=list)    # mix
    lead: int = -1
    mix_flags: int = 0
    mode: int = 0
    var_bindings: list = field(default_factory=list)  # (slot, var key)
    mix_speed: float = 0.0                         # speed mix
    ctrl_var: int = None

    @property
    def type_name(self):
        return NODE_TYPES.get(self.type, str(self.type))


@dataclass
class Tree:
    root: Node
    nodes: list
    ids: list
    vars: dict      # key -> (type, value)


@dataclass
class Item:
    trl: int
    transitions: list
    custom_flags: int
    byte10: int
    repeats: int
    item_blend_frames: int
    byte13: int
    freq_mul: float
    tree: Tree = None


@dataclass
class Action:
    loop_item: int
    byte3: int
    editor_flags: int
    items: list


def parse_aci(data):
    res = Resource(data)
    if res.tag != "ACI":
        raise ValueError(f"not an action kit component: {res.tag}")
    kit, second, default_skl = struct.unpack_from("<III", res.data, 18)
    return {"kit": kit, "second": second, "default_skl": default_skl}


def parse_ack(data):
    """Returns {action number: .act key}."""
    res = Resource(data)
    if res.tag != "ACK":
        raise ValueError(f"not an action kit: {res.tag}")
    return {ref.role: ref.key for ref in res.refs}


def _i32(v):
    return struct.unpack("<i", struct.pack("<I", v))[0]


def _read_tree(r, version):
    nodes = []
    by_handle = {}
    to_go = r.u32()
    while to_go:
        to_go -= 1
        node = Node(r.u32(), r.u32(), _i32(r.u32()))
        if version in (0x3A, 0x3B):
            r.skip(1)
        if node.type == 4:
            node.trl = r.u32()
        elif node.type == 5:
            node.weights = [r.f32() for _ in range(r.u32())]
            node.lead = _i32(r.u32())
            node.mix_flags = r.u32()
            node.mode = struct.unpack("<b", bytes([r.u8()]))[0]
            node.var_bindings = [(r.u32(), r.u32()) for _ in range(r.u32())]
        elif node.type == 8:
            node.mix_speed = r.f32()
            if r.u32():
                node.ctrl_var = r.u32()
        elif not 2 <= node.type <= 10:
            raise ValueError(f"node type {node.type}")
        to_go += r.u32()
        nodes.append(node)
        by_handle[node.handle] = node
        if node.parent != -1:
            by_handle[node.parent].children.append(node)
    ids = []
    if version > 0x38:
        ids = [(r.u32(), r.u32()) for _ in range(r.u32())]
    tree_vars = {}
    for _ in range(r.u32()):
        key, typ = r.u32(), r.u32()
        if version < 0x38 or typ == 2:
            value = r.floats(3)
        elif typ == 0:
            value = _i32(r.u32())
        else:
            value = r.f32()
        tree_vars[key] = (typ, value)
    return Tree(nodes[0], nodes, ids, tree_vars)


def parse_act(data):
    res = Resource(data)
    if res.tag != "ACT":
        raise ValueError(f"not an action: {res.tag}")
    if res.version < 0x3A:
        raise ValueError(f"only versions from 0x3A are read (got {res.version})")
    r = Reader(res.data)
    loop_item, count, byte3 = r.u8(), r.u8(), r.u8()
    editor_flags = r.u32()
    items = []
    for _ in range(count):
        trl = r.u32()
        transitions = [Transition(r.u16(), r.u16(), r.u8(), r.u8()) for _ in range(r.u16())]
        custom = r.u16()
        b10, repeats, item_blend, b13 = r.u8(), r.u8(), r.u8(), r.u8()
        freq = r.f32()
        item = Item(trl, transitions, custom, b10, repeats, item_blend, b13, freq)
        if r.u8():
            item.tree = _read_tree(r, res.version)
        items.append(item)
    if r.remaining:
        raise ValueError(f"{r.remaining} bytes left over")
    return Action(loop_item, byte3, editor_flags, items)


class TreePlayer:
    """Plays an item's tree of anim and mix (mode 0) nodes; `anims` maps a .trl key to its EdgeAnimation.

    Mix weights come from the bound tree variables (vars: {key: value}); a mix whose weight slot isn't
    bound keeps the file's weight. The gamecode clamps every variable it sets to at least 0.01
    (0x1007A8A0), so pass values already clamped to reproduce the game.
    """

    def __init__(self, tree, anims, variables=None):
        self.tree = tree
        self.anims = anims
        # the file's values (1.0 in every shipped tree) until the gamecode writes them
        self.vars = {k: v for k, (typ, v) in tree.vars.items() if typ in (0, 1)}
        self.vars.update(variables or {})
        self.ratio = {id(n): 0.0 for n in tree.nodes}

    def weights(self, node):
        w = list(node.weights)
        for slot, key in node.var_bindings:
            if key in self.vars:
                w[slot] = self.vars[key]
        return w

    def duration(self, node):
        """getTotalPlayTime: an anim's length; a mode-0 mix's weight-averaged length (0x77EF80)."""
        if node.type == 4:
            return self.anims[node.trl].duration
        if node.type == 5 and node.mode == 0:
            w = self.weights(node)
            timed = sum(wi for wi, c in zip(w, node.children) if self.duration(c) >= 0)
            if timed == 0:
                return -1.0
            total = 0.0
            for wi, c in zip(w, node.children):
                d = self.duration(c)
                if d >= 0:
                    total += wi / timed * d
            return total
        raise ValueError(f"{node.type_name} nodes aren't played")

    def set_ratio(self, node, ratio):
        self.ratio[id(node)] = min(max(ratio, 0.0), 1.0)
        for c in node.children:
            self.set_ratio(c, self.ratio[id(node)])

    def advance_ratio(self, node, d_ratio):
        """goForwardRatio; returns the ratio left over. An anim stops at its end and returns what's
        past it (0x7821E0); a mix advances its weighted children and wraps its own ratio (0x77F430)."""
        if node.type == 4:
            r = self.ratio[id(node)]
            step = min(d_ratio, 1.0 - r)
            self.ratio[id(node)] = r + step
            return d_ratio - step
        left = 0.0
        for wi, c in zip(self.weights(node), node.children):
            if wi > 0.0001:
                left = max(left, self.advance_ratio(c, d_ratio))
        r = self.ratio[id(node)] + d_ratio
        self.ratio[id(node)] = r - math.floor(r)
        return left

    def _go_forward(self, dt):
        """The root's goForward; returns the seconds left over. A mode-0 mix (0x77F850) puts a child
        back on its own ratio when they differ by more than 0.0001, advances by dt / its duration and
        returns duration x the largest leftover ratio."""
        root = self.tree.root
        if root.type == 4:
            anim = self.anims[root.trl]
            return self.advance_ratio(root, dt / anim.duration) * anim.duration
        total = self.duration(root)
        d_ratio = dt / total if total > 0 else 0.0
        left = 0.0
        for wi, c in zip(self.weights(root), root.children):
            if wi > 0.0001:
                if abs(self.ratio[id(c)] - self.ratio[id(root)]) > 0.0001:
                    self.set_ratio(c, self.ratio[id(root)])
                left = max(left, self.advance_ratio(c, d_ratio))
        r = self.ratio[id(root)] + d_ratio
        self.ratio[id(root)] = r - math.floor(r)
        return total * left

    def reset(self):
        """vt+8 (0x77A6C0, anims 0x782500): every ratio back to 0."""
        for k in self.ratio:
            self.ratio[k] = 0.0

    def advance(self, dt, loop=True):
        """The item plays once (repeats 1); what's left past its end restarts it when the action loops
        on it (0x77CE10 -> 0x77B310 -> 0x77AC20: reset, then the rest of the time goes forward)."""
        left = self._go_forward(dt)
        for _ in range(8):
            if left < 0.0001 or not loop:
                break
            self.reset()
            left = self._go_forward(left)

    def pose(self, skeleton, node=None):
        """The node's pose (JointPose per skeleton joint), blended like generateEdgeTree (0x77E9D0)."""
        from .animation import blend_poses, pose_from_animation
        node = node or self.tree.root
        if node.type == 4:
            anim = self.anims[node.trl]
            return pose_from_animation(skeleton, anim, self.ratio[id(node)] * anim.duration)
        w = self.weights(node)
        total = sum(w)
        live = [i for i, wi in enumerate(w) if wi > 0.0]

        def build(start, count, subtree):
            if count == 1:
                return self.pose(skeleton, node.children[live[start]])
            half = count >> 1
            right = sum(w[live[i]] for i in range(start + half, start + count)) / total
            if right <= 0.0001:
                return build(start, half, subtree - right)
            if right >= 0.9999:
                return build(start + half, count - half, right)
            a = build(start, half, subtree - right)
            b = build(start + half, count - half, right)
            return blend_poses(a, b, right / subtree)

        return build(0, len(live), 1.0)
