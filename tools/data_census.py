#!/usr/bin/env python3
"""Censuses of the game data that say which parts of the formats the shipped files use
(docs/formats/census.md): every number the document quotes comes from this program.

Usage (from the repo root):
  python tools/data_census.py <Data dir> <census>...
    animation   the Edge animations (.trl) and the action trees (.act)
    modifiers   the modifier headers' apply and render bits by component class
    zones       the .zde zones: header bit 0, the two flag bytes
    fields      the serializer fields the animation formats leave unread (+0x14 ...)
    movers      the rabbids::AI_Mover instances' reach type, cycles, rotation and start
    hordes      the hordes' waves: the spawn point indices of their filters against the horde's point list (known-bugs 111)
    ladders     the type 3 ladders' parts (known-bugs 34)
    scr         the SCR streams' wait opcodes: library procedures, script functions and rules
    skips       the sequencers' bypass fields (m_SkipActivate / Deactivate / Triggers) and their sequences' m_Skip
    dynamics    the .dyn files' shapes and whether any centre is off the object's axis (open-traces OT-0051, OT-0052)
    groups      the objects with a group component against those with an AI instance (OT-0037)
    controls    the objects' control flag bit 26 and the modifier headers' flag 0x40 by class (OT-0005, OT-0022, OT-0025)
    worldmods   the modifiers the worlds list themselves, by tag (OT-0035)
    orphans     the .obj files no world lists, and those no resource names (OT-0076; slow)
    steering    the puppets' m_Steering blocks: STEERING_SPEED_MAX_RUN_CURVE and SlopeGravityCurve, class defaults and instances
    hidden      the objects whose visual lacks the render-at-start bit and the resources that name them (OT-0010; slow)
    particles   the objects with a particle system, their apply bits and the .par files' slots (OT-0066, OT-0073, OT-0081)
    fauna       the GPE_Raven animals' components (a zone among them?) and the objects' list bits (OT-0394, OT-0388)
    materials   the .mta layers of the classes the engine used not to decode (OT-0144) and what binds them: the
                .mat lists, meshes, visuals, objects and worlds that reach each
    volumes     the objects' render-parameter blocks (component class 40): which are volumes, whether their object and block
                apply at load, and what names them (M020, OT-0099, OT-0103)
    minimap     the objects named for the minimap and their components: visuals with a .lod, lights, particles (M019, OT-0109)
    lights      the light types of the objects a world lists and of those none lists (the templates the gamecode copies at run
                time): which types the run-time items must draw (M016, OT-0077)
    kit         the kit worlds' objects and which of them the triggers and the SCR files name (OT-0046, OT-0048, OT-0170)

Prints to stdout only; the first run indexes the archives (about 30 s). Needs `dissect.util` (requirements.txt).
"""

import argparse
import collections
import re
import struct
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).parent))

from level_scripts import Data  # noqa: E402
from zombi import action, animation, obj, skeleton  # noqa: E402
from zombi.resource import Resource  # noqa: E402

# The component classes an object's reference roles name (Objects/Object.h, docs/formats/world.md)
ROLE_NAMES = {3: "VII visual", 4: "IGR prefab group", 5: "NET", 6: "SKL skeleton", 7: "TBL table", 8: "TXT/TXI text",
              9: "LIG light", 10: "PAR particles", 11: "TSR", 13: "EVE events", 14: "ANI animation", 15: "ACI action kit",
              18: "GFX", 19: "ZDE zone", 20: "COI collision", 21: "DYN", 22: "SKM sound kit", 23: "SNF sound field",
              35: "OCC", 39: "TRG trail", 40: "RDP render parameters", 41: "SNL music", 52: "CAM", 56: "FIR",
              68: "MTN motion", 69: "AI", 81: "NMO", 83: "LNS lens flare", 86: "SSG"}


def entries(d, extension):
    for key, (archive, entry) in d.files.items():
        if entry.name.lower().endswith(extension):
            yield key, entry.name, archive.read(entry)


def edge_header(blob):
    """What a census reads of an EA05 header (animation.md 1.5)."""
    counts = struct.unpack_from("<8H", blob, 0x16)
    return {"packing": blob[0x26], "weights": struct.unpack_from("<I", blob, 0x28)[0], "counts": counts}


def animations(d):
    users = collections.defaultdict(set)
    for key, name, data in entries(d, ".act"):
        try:
            act = action.parse_act(data)
        except ValueError:
            continue
        for item in act.items:
            users[item.trl].add(name)
            if item.tree:
                for node in item.tree.nodes:
                    if node.type == 4:
                        users[node.trl].add(name)
    total, packing, weighted, user_const, user_anim, failed = 0, [], [], [], [], []
    for key, name, data in entries(d, ".trl"):
        try:
            res = Resource(data)
            if res.version < 0x21:
                continue
            # the Edge animation is read with the header only: the bit-packed variant isn't decoded
            body = res.data
            flags = struct.unpack_from("<I", body, 0)[0]
            p = 8
            if flags & 2:
                dummy = struct.unpack_from("<H", body, p)[0]
                p += 2 + (4 if dummy == 0xC0DE else 0)
                count = struct.unpack_from("<I", body, p)[0]
                p += 4
                for _ in range(count):
                    _, length = struct.unpack_from("<II", body, p)
                    p += 8
                    for _ in range(length):
                        typ = struct.unpack_from("<I", body, p + 12)[0]
                        p += 16 + (4 if typ == 0 else (16 if res.version > 0x21 else 12))
            size = struct.unpack_from("<I", body, p)[0]
            if not size:
                continue
            header = edge_header(body[p + 4:p + 4 + size])
        except Exception as e:
            failed.append((name, str(e)))
            continue
        total += 1
        if header["packing"]:
            packing.append(name)
        if header["weights"]:
            weighted.append(name)
        if header["counts"][3]:
            user_const.append(name)
        if header["counts"][7]:
            user_anim.append(name)
    print("track lists with an Edge animation: %d (unreadable: %d)" % (total, len(failed)))
    print("  bit-packed channels (header +0x26 != 0): %d" % len(packing))
    print("  per-joint weight bytes (+0x28 != 0): %d" % len(weighted))
    for n in weighted:
        print("      %s (used by %s)" % (n, ", ".join(sorted(users.get(next((k for k, nm, _ in entries(d, '.trl') if nm == n), 0), [])))[:200]))
    print("  constant user channels: %d; animated user channels: %d" % (len(user_const), len(user_anim)))
    for n in (user_const + user_anim)[:20]:
        print("      %s" % n)

    node_types, mix_modes, mix_flags, leads, vars_bound, trees, actions, items = (collections.Counter() for _ in range(8))
    blend_nodes, speed_nodes, other_nodes = [], [], []
    for key, name, data in entries(d, ".act"):
        try:
            act = action.parse_act(data)
        except ValueError as e:
            failed.append((name, str(e)))
            continue
        actions[0] += 1
        for item in act.items:
            items[0] += 1
            if item.tree:
                trees[0] += 1
                for node in item.tree.nodes:
                    node_types[node.type_name] += 1
                    if node.type == 5:
                        mix_modes[node.mode] += 1
                        mix_flags[node.mix_flags] += 1
                        leads[node.lead] += 1
                        vars_bound[len(node.var_bindings)] += 1
                    elif node.type == 8:
                        speed_nodes.append(name)
                    elif node.type not in (2, 3, 4, 5):
                        other_nodes.append((name, node.type_name))
    print("actions %d, items %d, items with a tree %d" % (actions[0], items[0], trees[0]))
    print("  node types: %s" % dict(node_types))
    print("  mix modes: %s; mix flags: %s; mix leads: %s" % (dict(mix_modes), dict(mix_flags), dict(leads)))
    print("  speed mix (type 8) nodes: %d %s" % (len(speed_nodes), speed_nodes[:5]))
    print("  nodes of types 2, 3, 6, 7, 9, 10 in a file: %d %s" % (len(other_nodes), other_nodes[:5]))
    if failed:
        print("  unreadable: %s" % failed[:5])


def header_flags(data):
    """The modifier header's mu32_Flags (0x6ECC80), None when the data has no readable header."""
    if len(data) < 18:
        return None
    if struct.unpack_from("<I", data, 0)[0] == 0xC0DEC0DE:
        return struct.unpack_from("<I", data, 6 + (2 if struct.unpack_from("<H", data, 4)[0] == 3 else 0))[0]
    return struct.unpack_from("<I", data, 0)[0]


def modifiers(d):
    """By component class: how many distinct component files have the header's apply bit (0) and render bit (2)."""
    seen, by_role, names = set(), collections.defaultdict(collections.Counter), collections.defaultdict(collections.Counter)
    missing = 0
    for key, name, data in entries(d, ".obj"):
        try:
            parsed = obj.parse(data)
        except Exception:
            continue
        for ref in parsed.refs:
            if ref.role == 0 or (ref.role, ref.key) in seen:
                continue
            seen.add((ref.role, ref.key))
            found = d.files.get(ref.key)
            if not found:
                missing += 1
                continue
            try:
                flags = header_flags(Resource(found[0].read(found[1])).data)
            except Exception:
                continue
            if flags is not None:
                by_role[ref.role][flags] += 1
                names[ref.role][found[1].name.rsplit(".", 1)[-1].lower()] += 1
    print("%d component files not in the archives (the references the loader leaves unresolved)" % missing)
    print("%-22s %7s %9s %10s  most common header flags" % ("class", "files", "no apply", "no render"))
    for role in sorted(by_role):
        flags = by_role[role]
        total = sum(flags.values())
        print("%-22s %7d %9d %10d  %s" % ("%d %s" % (role, ROLE_NAMES.get(role, "?")), total,
                                          sum(v for f, v in flags.items() if not f & 1),
                                          sum(v for f, v in flags.items() if not f & 4),
                                          {hex(f): v for f, v in flags.most_common(5)}))


def zones(d):
    """The .zde zones by (version, header flags, flags byte, init flags byte): 0x75CB80 copies +0x35 into +0x34."""
    rows, names = collections.Counter(), collections.defaultdict(list)
    ids = collections.Counter()
    for key, name, data in entries(d, ".zde"):
        res = Resource(data)
        body = res.data
        p = 6 + (2 if struct.unpack_from("<H", body, 4)[0] == 3 else 0)
        header = struct.unpack_from("<I", body, p)[0]
        ids[struct.unpack_from("<H", body, p + 6)[0]] += 1  # the header's mu16_ID, what OBJ_MDFGetByID asks (0x633930)
        p += 4 + 2 + 2 + 4 + 4
        shape, flags = body[p], body[p + 1]
        init = body[p + 2] if res.version >= 4 else None
        row = (res.version, hex(header), hex(flags), None if init is None else hex(init))
        rows[row] += 1
        names[row].append(name)
    print("%-44s %6s  example" % ("(version, header flags, flags byte +0x34, init byte +0x35)", "files"))
    for row, n in rows.most_common():
        print("%-44s %6d  %s" % (row, n, names[row][0]))
    # The sound manager's zones are the zone modifiers of ID 5 (0x102A4C00): the census says there are none
    print("zone IDs (header mu16_ID): %s" % dict(sorted(ids.items())))


def fields(d):
    """The values of the fields animation.md 8 lists as unknown: if one value is all a field ever holds, no
    shipped file can tell what it means."""
    edge, tracks = collections.defaultdict(collections.Counter), collections.defaultdict(collections.Counter)
    for key, name, data in entries(d, ".trl"):
        try:
            res = Resource(data)
            parsed = animation.parse_track_list(data)
        except Exception:
            continue
        if parsed.animation is None:
            continue
        blob = parsed.animation.blob
        edge["EA05 +0x14 (u16)"][struct.unpack_from("<H", blob, 0x14)[0]] += 1
        edge["EA05 +0x30 (u32)"][struct.unpack_from("<I", blob, 0x30)[0]] += 1
        edge["EA05 +0x2C (u32, the weights' run-time pointer)"][struct.unpack_from("<I", blob, 0x2C)[0]] += 1
    captured = []
    original = skeleton.parse_edge_skeleton
    skeleton.parse_edge_skeleton = lambda blob: (captured.append(blob), original(blob))[1]
    try:
        for key, name, data in entries(d, ".skn"):
            try:
                skeleton.parse_skeleton(data)
            except Exception:
                continue
    finally:
        skeleton.parse_edge_skeleton = original
    es = collections.defaultdict(collections.Counter)
    for blob in captured:
        for off in (0x14, 0x1C, 0x24, 0x28, 0x2C):
            es["ES03 +0x%02X (u32)" % off][struct.unpack_from("<I", blob, off)[0]] += 1
    for key, name, data in entries(d, ".act"):
        try:
            act = action.parse_act(data)
        except ValueError:
            continue
        tracks["act byte +3"][act.byte3] += 1
        for item in act.items:
            tracks["item byte +0x10"][item.byte10] += 1
            tracks["item byte +0x13"][item.byte13] += 1
    for title, groups in (("Edge animations (%d files)" % sum(edge["EA05 +0x14 (u16)"].values()), edge),
                          ("Edge skeletons (%d)" % len(captured), es), ("actions", tracks)):
        print(title)
        for field, counter in groups.items():
            print("  %-48s %d values: %s" % (field, len(counter), dict(counter.most_common(6))))


def movers(d):
    """The AI_Mover instances by (reach type, cycles, continuous rotation, automatic start) over the class defaults."""
    from zombi import reflection
    defaults = {}
    for key, name, data in entries(d, ".rflxi"):
        if name.lower() == "rabbids_ai_mover.rflxi":
            def walk(n, out):
                for c in n.children:
                    if c.children and not c.is_array:
                        walk(c, out)
                    else:
                        out[d.names(c.hash)] = c.value
            walk(reflection.parse(Resource(data).data)[0], defaults)
    names = ("m_ReachType", "m_TranslationRotationObjToReach_Cycle", "m_Rotation_IsContinue", "m_IsAutomaticStart")
    combos, fields = collections.Counter(), collections.defaultdict(collections.Counter)
    total = 0
    for ok, on, c, rk in d.instances("rabbids::AI_Mover"):
        roots, refs = d.reflx(rk)
        values = dict(defaults)

        def read(n):
            for child in n.children:
                if child.is_base_class or (child.children and not child.is_array):
                    read(child)
                else:
                    values[d.names(child.hash)] = child.value
        read(roots[0])
        total += 1
        combos[tuple(values.get(f) for f in names)] += 1
        for f in names:
            fields[f][values.get(f)] += 1
        fields["m_ObjectToReach_Obj set"][bool(values.get("m_ObjectToReach_Obj"))] += 1
    print("%d AI_Mover instances" % total)
    for f, counter in fields.items():
        print("  %-42s %s" % (f, dict(counter.most_common())))
    print("  (reach type, cycles, continuous rotation, automatic start): %s" % dict(combos.most_common()))


def hordes(d):
    """rabbids::AI_Horde: each wave's m_Wave_Filter_ListSpawnPointIndex against the horde's m_Horde_ListObjectSpawn
    (known-bugs 111: the DLL reads a point past the list when an index equals the count, and -1 reads the entry before it)."""
    total = waves = filtered = indices = outside = 0
    kinds = collections.Counter()
    for ok, on, c, rk in d.instances("rabbids::AI_Horde"):
        roots, refs = d.reflx(rk)
        total += 1
        root = roots[0]
        points = next((n for n in root.children if d.names(n.hash) == "m_Horde_ListObjectSpawn"), None)
        count = len(list(points.elements())) if points is not None and not points.children else 0
        for wave in next((n for n in root.children if d.names(n.hash) == "m_Horde_ListWave"), root).children:
            if d.names(wave.hash) != "rabbids::Wave" and not wave.children:
                continue
            waves += 1
            kind = next((f.value for f in wave.children if d.names(f.hash) == "m_Wave_Filter_ValueEnum"), 0)
            kinds[kind] += 1
            listed = next((f for f in wave.children if d.names(f.hash) == "m_Wave_Filter_ListSpawnPointIndex"), None)
            values = [v for v, _ in listed.elements()] if listed is not None and listed.is_array and not listed.children else []
            if values:
                filtered += 1
                indices += len(values)
                outside += sum(1 for v in values if v >= count)
    print("%d AI_Horde instances, %d waves (filter types %s)" % (total, waves, dict(sorted(kinds.items()))))
    print("  waves with a spawn point index filter: %d, %d indices, %d at or past the horde's point list" % (filtered, indices, outside))


def ladders(d):
    """rabbids::Ladder, the type 3 ladders' m_LadderParts (known-bugs 34: a type 3 ladder with a missing part never
    finishes unfolding): each part's reference and whether the object it names exists in the data."""
    total = collections.Counter()
    parts = []
    for ok, on, c, rk in d.instances("rabbids::Ladder"):
        roots, refs = d.reflx(rk)
        values = {}

        def read(n):
            for child in n.children:
                if child.is_base_class or (child.children and not child.is_array):
                    read(child)
                else:
                    values[d.names(child.hash)] = child
        read(roots[0])
        kind = values["m_LadderType"].value
        total[kind] += 1
        if kind == 3:
            node = values["m_LadderParts"]
            keys = [refs.get(off, v) for v, off in node.elements()] if not node.children else \
                [refs.get(g.off, g.value) for part in node.children for g in part.children if g.type in reflection_keys()]
            parts.append((on, [d.name(k) if k else "none" for k in keys], sum(1 for k in keys if not k or k not in d.objs)))
    print("%d Ladder instances by type: %s" % (sum(total.values()), dict(sorted(total.items()))))
    for on, names, missing in parts:
        print("  type 3 %s: parts %s, missing %d" % (on, names, missing))


def reflection_keys():
    from zombi import reflection
    return reflection.KEY_TYPES


def scr_waits(d):
    """Where the shipped SCR code waits (docs/gameplay/flow/scripts.md 6): the wait opcodes of the evaluator
    (0x6FA660 the meta wait, 0x6FCE50 the timed wait) in the library procedures (.efg, .efl), the script functions (.efc)
    and the rules' inputs and executions (.eru). A wait in a procedure called from a rule is a nested wait."""
    from zombi import scr
    waits = (0x08190000, 0x081C0000)
    procedures = with_wait = functions = functions_wait = rules = rules_wait = files = 0
    for key, name, data in entries(d, ""):
        extension = name.lower().rsplit(".", 1)[-1]
        if extension not in ("efg", "efl", "efc", "eru"):
            continue
        resource = Resource(data)
        files += 1
        if extension in ("efg", "efl"):
            for procedure in scr.read_procedure_list(resource).procedures:
                procedures += 1
                with_wait += any(w in waits for w in procedure.nodes)
        elif extension == "efc":
            functions += 1
            functions_wait += any(w in waits for w in scr.read_script_function(resource).nodes)
        else:
            for rule in scr.read_rule_list(resource).rules:
                rules += 1
                rules_wait += any(w in waits for w in (*rule.inputs, *rule.execution))
    print("%d SCR files" % files)
    print("  library procedures: %d, with a wait opcode: %d" % (procedures, with_wait))
    print("  script functions: %d, with a wait opcode: %d" % (functions, functions_wait))
    print("  rules: %d, with a wait opcode: %d" % (rules, rules_wait))


def skips(d):
    """What the sequencers' bypass holds (rabbids::Sequencer_LD, docs/gameplay/flow/scripts.md 3): the three
    whole-sequencer fields and each sequence's m_Skip (rabbids::Bypass_LD: m_ToActivate, m_ToDeactivate, m_ExecTriggers)."""
    total = sequences = 0
    whole = collections.Counter()
    per_sequence = collections.Counter()

    def size(node, refs):
        """How many entries a bypass field holds that do something: object references that name an object, and
        triggers with a method (an empty element is the editor's placeholder)."""
        if not node.is_array:
            return 0
        if node.children:
            return sum(1 for t in node.children if any(d.names(c.hash) == "m_operationId" and c.value for c in t.children))
        return sum(1 for value, off in node.elements() if refs.get(off, value))

    for ok, on, c, rk in d.instances("rabbids::Sequencer_LD"):
        roots, refs = d.reflx(rk)
        total += 1
        root = roots[0]
        held = set()
        for node in root.children:
            name = d.names(node.hash)
            if name in ("m_SkipActivate", "m_SkipDeactivate", "m_SkipTriggers") and size(node, refs):
                held.add(name)
                whole[name] += size(node, refs)
        for name in held:
            whole[name + " (sequencers)"] += 1
        if held:
            whole["sequencers with any"] += 1
        seqs = next((n for n in root.children if d.names(n.hash) == "m_Sequences"), None)
        for seq in (seqs.children if seqs is not None else []):
            sequences += 1
            skip = next((n for n in seq.children if d.names(n.hash) == "m_Skip"), None)
            if skip is None:
                continue
            for bypass in skip.children:
                for field in bypass.children:
                    name = d.names(field.hash)
                    if size(field, refs):
                        per_sequence[name] += size(field, refs)
    print("%d Sequencer_LD instances, %d sequences" % (total, sequences))
    for key in sorted(whole):
        print("  whole-sequencer %-40s %d" % (key, whole[key]))
    print("  sequences' m_Skip entries: %s" % (dict(per_sequence) or "none"))


# The component classes whose modifier vtable has a volume of its own at vt+0x4C (census.md 7, found by
# scanning the 50 modifier vtables 0xC902C8 ... 0xCA6768): every other class's is the base's, none
VOLUME_CLASSES = {3: "visual", 7: "table", 9: "light", 10: "particles", 18: "effect", 35: "occluder", 39: "trail",
                  53: "class 53", 56: "FIRe", 82: "class 82", 83: "lens flare"}


def world(d):
    """The loader's and the world manager's data (docs/formats/census.md 7)."""
    ext = collections.Counter()
    for key, (archive, entry) in d.files.items():
        ext[entry.name.rsplit(".", 1)[-1].lower() if "." in entry.name else ""] += 1
    print("resources: %d, of them .swp (SwapRef, SWP_): %d, .wog: %d, .wor: %d, .igr: %d" % (
        len(d.files), ext["swp"], ext["wog"], ext["wor"], ext["igr"]))

    objs = {}
    for key, name, data in entries(d, ".obj"):
        try:
            objs[key] = (name, obj.parse(data))
        except Exception:
            continue
    ai_count = collections.Counter(sum(1 for r in o.refs if r.role == 69 and not r.flags & 0x10000000)
                                   for _, o in objs.values())
    print("AI components per object: %s" % dict(sorted(ai_count.items())))

    masked = [(n, o) for n, o in objs.values() if o.secto_mask]
    print("objects: %d, with a sector mask: %d" % (len(objs), len(masked)))
    by_class = collections.Counter()
    only = collections.Counter()
    for _, o in masked:
        roles = {r.role for r in o.refs if not r.flags & 0x10000000}
        for role in roles & set(VOLUME_CLASSES):
            by_class[VOLUME_CLASSES[role]] += 1
        extra = roles & (set(VOLUME_CLASSES) - {3, 7, 9})
        if extra and not roles & {3, 7, 9}:
            only[tuple(sorted(VOLUME_CLASSES[r] for r in extra))] += 1
    print("masked objects by class with a volume: %s" % dict(sorted(by_class.items())))
    print("masked objects whose volume is only from a class the loader's scene lacked: %s" % dict(sorted(only.items())))

    scaled = fathers = scaled_fathers = 0
    kids = []
    for _, o in objs.values():
        scaled += bool(o.transform.flags & 1)
        fathers += o.father_key != 0
        scaled_fathers += bool(o.transform.flags & 1) and o.father_key != 0
    for name, o in objs.values():
        father = objs.get(o.father_key)
        if father and father[1].transform.flags & 1:
            kids.append(name)
    print("objects with a father: %d, scaled: %d, scaled with a father: %d; children of a scaled father: %s" % (
        fathers, scaled, scaled_fathers, sorted(kids)))

    ranks = collections.Counter(o.apply_always_prio for _, o in objs.values())
    rdp = collections.Counter(o.apply_always_prio for _, o in objs.values() if any(r.role == 40 for r in o.refs))
    print("render ranks (ApplyAlwaysPrio): %s; of the render-parameter objects: %s" % (dict(sorted(ranks.items())),
                                                                                      dict(sorted(rdp.items()))))
    flags = collections.Counter(o.list_flag_init for _, o in objs.values())
    print("list flags (m_ListFlagInit): %s" % {hex(k): v for k, v in sorted(flags.items())})


def dynamics(d):
    """The .dyn files' shapes (docs/formats/physics.md 2; open-traces OT-0051, OT-0052): the DYN's flag 2 (local
    frame) is set by nothing in the data (the files carry no flags, the DLL's two DYN_FlagsSet calls set 0x40 and
    0x200), and the contact's turn for a shape off the object's axis needs a shape whose centre is."""
    shapes = collections.Counter()
    off_axis = []
    files = 0
    for key, name, data in entries(d, ".dyn"):
        res = Resource(data)
        b, version = res.data, res.version
        p = 4
        p += 2 + (2 if struct.unpack_from("<H", b, p)[0] == 3 else 0)
        p += 4 + 2 + 2 + 4 + (4 if version >= 1 else 0) + 1 + 16 + 4 + (4 if version >= 2 else 0) + 8
        count = 1
        if version >= 3:
            count = struct.unpack_from("<I", b, p)[0]
            p += 4
        files += 1
        for _ in range(count):
            kind = b[p]
            p += 2
            if kind == 0:      # sphere: radius, centre, 4 bytes
                centre = struct.unpack_from("<3f", b, p + 4)
                p += 20
            elif kind == 1:    # box: min, max, centre, 4 bytes
                centre = struct.unpack_from("<3f", b, p + 24)
                p += 40
            else:              # ellipsoid: radii, centre, flags
                centre = struct.unpack_from("<3f", b, p + 12)
                p += 28
            shapes[("sphere", "box", "ellipsoid")[kind]] += 1
            if centre[0] != 0.0 or centre[1] != 0.0:
                off_axis.append((name, centre))
    print("%d .dyn files, shapes %s" % (files, dict(shapes)))
    print("shapes whose centre is off the object's vertical axis: %d" % len(off_axis))


def groups(d):
    """The objects that carry a group component (role 4, IGR) against the ones that carry an AI instance (role 69):
    open-traces OT-0037. The rabbids::APPAim scan's candidates are AI instances (zombies, loot, animals), and a
    group's members are left out of the sight ray (OBJ_MDFGet class 4, GRP_ObjGetCount / GRP_ObjGetByRank)."""
    grouped = both = 0
    for key, name, data in entries(d, ".obj"):
        try:
            o = obj.parse(data)
        except Exception:
            continue
        roles = {r.role for r in o.refs if not r.flags & 0x10000000}
        if 4 in roles:
            grouped += 1
            both += 69 in roles
    print("objects with a group component: %d, of them with an AI instance: %d" % (grouped, both))


def fauna(d):
    """The animals (rabbids::GPE_Raven: crows and rats) against the zone queries: open-traces OT-0394. Every zone paf
    of the DLL (Effect_Explosion::pafPass 0x10041610, rabbids::ZonePaf, the mines') is a ZDE_OverlapSnPBvBvGet* query,
    which keeps a pair only when the other body's modifier is a zone (class 0x13, reference role 19) of ID 13; an
    object with no zone modifier is never in its answer. Also the objects' list bits (m_ListFlagInit, .obj +0x50):
    which of the engine's object lists (LST_ObjectNbGet) any object starts in, the AI director's list 2 among them
    (OT-0388)."""
    animals = collections.Counter()
    for key, name, cls, reflx in d.instances("rabbids::GPE_Raven"):
        o = obj.parse(d.lib.read(key))
        roles = tuple(sorted({r.role for r in o.refs if not r.flags & 0x10000000}))
        animals[roles] += 1
    total = sum(animals.values())
    with_zone = sum(n for roles, n in animals.items() if 19 in roles)
    print("GPE_Raven objects: %d, with a ZDE zone (role 19): %d" % (total, with_zone))
    for roles, n in animals.most_common():
        print("  %3d with roles %s" % (n, list(roles)))
    bits = collections.Counter()
    objects = 0
    for key, name, data in entries(d, ".obj"):
        try:
            o = obj.parse(data)
        except Exception:
            continue
        objects += 1
        for b in range(16):
            bits[b] += o.list_flag_init >> b & 1
    print("%d objects; list bits set (m_ListFlagInit): %s" % (objects, {b: n for b, n in sorted(bits.items()) if n}))


# The resources whose reference tables name a level object to something that can act on it: the AI instances' reflection
# (.ai / .reflx / .rflxi: the object fields the gamecode's instances read), the event lists (.eve / .tre: the tracks'
# objects, whose scripts call the natives), the groups and tables (.grp, .tbl: the GRP_* and TBL_* natives). The others
# only place or point at an object: the worlds (.wor, .wog) and the prefab groups (.igr) place it, a navigation net (.net)
# and the sound kits (.skm, .snk, .snf) use its position, the action kits, cameras, zones, render parameters and
# effects hold the object they belong to.
NAMING = {"ai", "reflx", "rflxi", "eve", "tre", "grp", "tbl"}
PLACING = {"wor", "wog", "igr", "net", "skm", "snk", "snf", "aci", "ack", "act", "nav", "cam", "zde", "rdp", "efg", "efc",
           "efl", "cina", "mdf"}


def hidden(d):
    """The objects whose visual has no 'rendered at start' bit (the .vii header's mu32_Flags bit 2: 0x63EBC0 leaves
    the visual modifier's render flag 8 clear, and 0x63DB30 then clears the object's draw bits) and who can show them:
    open-traces OT-0010, docs/formats/visual.md (Rendered at start). Nothing shows a hidden visual unless a script or
    the gamecode names its object (OBJ_ControlRenderSet / MDF_ControlRenderSet need its reference): the references
    that name an object are read from every resource's reference table (the AI instances' object fields, the events'
    tracks, the groups, tables and nets), and the objects only a world or a prefab group lists are named by nothing.
    The gamecode doesn't search objects by name or key either (docs/formats/census.md 7.2): the natives that would
    (SCR_ObjByKeyGet, LST_ObjectSearch, OBJ_ChildrenGet) have no call site in the DLL (data/abi_map.csv), and the
    object lists it walks (LST_ObjectGet) hold no hidden visual but the six rain splash spawners', which the weather
    manager leaves as they are (class 86). Slow: reads every small resource once."""
    objs = {}
    vii_flags = {}
    for key, (archive, entry) in d.files.items():
        extension = entry.name.rsplit(".", 1)[-1].lower() if "." in entry.name else ""
        if extension == "obj":
            try:
                objs[key] = obj.parse(archive.read(entry))
            except Exception:
                pass
        elif extension == "vii":
            try:
                vii_flags[key] = header_flags(Resource(archive.read(entry)).data)
            except Exception:
                pass
    shown = collections.defaultdict(list)
    for key, o in objs.items():
        for r in o.refs:
            if r.role == 3 and not r.flags & 0x10000000 and vii_flags.get(r.key) is not None and not vii_flags[r.key] & 4:
                shown[key].append(r.key)
    print("objects with a visual whose header lacks the render bit: %d (%d visuals)" % (len(shown), sum(map(len, shown.values()))))
    referrers = collections.defaultdict(set)
    for key, (archive, entry) in d.files.items():
        extension = entry.name.rsplit(".", 1)[-1].lower() if "." in entry.name else ""
        if extension not in NAMING | PLACING:
            continue
        try:
            resource = Resource(archive.read(entry))
        except Exception:
            continue
        for ref in resource.refs:
            if ref.key in shown:
                referrers[ref.key].add(extension)
    kinds = collections.Counter(tuple(sorted(referrers.get(k, ()))) for k in shown)
    for kind, n in sorted(kinds.items(), key=lambda kv: -kv[1]):
        print("  %3d named by %s" % (n, ", ".join(kind) if kind else "nothing"))
    unnamed = [k for k in shown if not referrers.get(k, set()) & NAMING]
    named = [k for k in shown if referrers.get(k, set()) & NAMING]
    print("named by something that can show them: %d; named by nothing that can: %d" % (len(named), len(unnamed)))
    run = [k for k in unnamed if any(r.role == 69 and not r.flags & 0x10000000 for r in objs[k].refs)]
    print("of those named by nothing: %d have an AI instance (the engine's world runs them at load, whatever they do to "
          "their own visuals the exe's world does the same), %d are in no script's reach" % (len(run), len(unnamed) - len(run)))
    for k in sorted(unnamed, key=lambda k: objs[k] and d.name(k)):
        o = objs[k]
        print("  unnamed %-48s %08X control flags %08X roles %s" % (d.name(k), k, o.control_flags,
                                                                  sorted({r.role for r in o.refs if not r.flags & 0x10000000})))
    lists = [(d.name(k), hex(objs[k].list_flag_init)) for k in shown if objs[k].list_flag_init]
    print("hidden-visual objects in an object list (m_ListFlagInit): %d %s" % (len(lists), sorted(lists)[:8]))
    named_by = collections.Counter()
    for k in named:
        for kind in referrers[k] & NAMING:
            named_by[kind] += 1
    print("named objects by the referrer's kind: %s" % dict(sorted(named_by.items())))


def particles(d):
    """The particle systems' volume (open-traces OT-0066, OT-0073, OT-0081; docs/formats/census.md 7.2): the objects
    with a sector mask and a particle system (component class 10), their control flags and their .par's header flags
    (the apply bit, which with the object's applied bit has the object pass prepare the system, 0x63D8B0 -> 0x7E9B60),
    and the .par files' sub-system slots. The item's box itself is `zd_scene` with ZD_PARTICLE_VOLUMES=1 (the sector
    placements)."""
    par_flags = {}
    slots = collections.Counter()
    for key, name, data in entries(d, ".par"):
        try:
            resource = Resource(data)
            par_flags[key] = header_flags(resource.data)
            slots[struct.unpack_from("<I", resource.data, 18)[0] == 0] += 1
        except Exception:
            pass
    print(".par files: %d, with no sub-system slot: %d" % (len(par_flags), slots[True]))
    masked = total_objects = 0
    by_state = collections.Counter()
    for key, name, data in entries(d, ".obj"):
        try:
            o = obj.parse(data)
        except Exception:
            continue
        pars = [r.key for r in o.refs if r.role == 10 and not r.flags & 0x10000000]
        if not pars:
            continue
        total_objects += 1
        if not o.secto_mask:
            continue
        masked += 1
        applied = bool(o.control_flags & 4)
        applies = all(par_flags.get(p, 0) & 1 for p in pars)
        rendered = bool(o.control_flags & 0x10)
        others = {r.role for r in o.refs if not r.flags & 0x10000000} & {3, 7, 9, 83, 35, 18, 39, 56, 82}
        by_state[(applied, applies, rendered, bool(others))] += 1
    print("objects with a particle system: %d, with a sector mask: %d" % (total_objects, masked))
    for (applied, applies, rendered, others), n in sorted(by_state.items(), key=lambda kv: -kv[1]):
        print("  %3d masked: object %s, .par %s, object %s, %s" % (
            n, "applied" if applied else "not applied", "applies" if applies else "does not apply",
            "rendered" if rendered else "not rendered", "other volume classes too" if others else "no other volume class"))


def controls(d):
    """The objects' control flags (file field mu32_ControlFlags, obj+0x14) and the modifier headers' flag bits above
    the apply/render ones: open-traces OT-0005, OT-0022, OT-0025."""
    bits = collections.Counter()
    objects = 0
    both = ai_first = 0
    for key, name, data in entries(d, ".obj"):
        try:
            o = obj.parse(data)
        except Exception:
            continue
        objects += 1
        for b in range(32):
            bits[b] += o.control_flags >> b & 1
        roles = [r.role for r in o.refs if not r.flags & 0x10000000]
        if 21 in roles and 69 in roles:  # the object pass applies the modifiers in the list's (file) order, 0x63D530
            both += 1
            ai_first += roles.index(69) < roles.index(21)
    print("%d objects; with control flag 0x4000000 (obj+0x14 bit 26, 0x632250's 'initialised already'): %d" % (
        objects, bits[26]))
    print("objects with a DYN and an AI instance: %d, the AI listed first in %d" % (both, ai_first))
    seen = set()
    header_bits = collections.defaultdict(collections.Counter)
    for key, name, data in entries(d, ".obj"):
        try:
            o = obj.parse(data)
        except Exception:
            continue
        for ref in o.refs:
            if ref.role == 0 or (ref.role, ref.key) in seen:
                continue
            seen.add((ref.role, ref.key))
            found = d.files.get(ref.key)
            if not found:
                continue
            try:
                flags = header_flags(Resource(found[0].read(found[1])).data)
            except Exception:
                continue
            if flags is not None:
                header_bits[ref.role][6] += flags >> 6 & 1
    print("component classes with a header flag 0x40 (the modifier flag the apply and render changes test): %s" % {
        ROLE_NAMES.get(r, r): c[6] for r, c in sorted(header_bits.items()) if c[6]})


def worldmods(d):
    """The modifiers the worlds list themselves (their MDF_ lists, not an object's components), by resource tag
    (open-traces OT-0035): the engine loads RDP, AI and SCR (wor::Objects::loadWorldModifiers)."""
    tags = collections.Counter()
    for key, (archive, entry) in d.files.items():
        if not entry.name.lower().endswith(".wor"):
            continue
        try:
            world = Resource(archive.read(entry))
        except Exception:
            continue
        for ref in world.refs:
            listed = d.files.get(ref.key)
            if not listed:
                continue
            try:
                lst = Resource(listed[0].read(listed[1]))
            except Exception:
                continue
            if lst.tag != "MDF_":
                continue
            for member in lst.refs:
                found = d.files.get(member.key)
                if found:
                    try:
                        tags[Resource(found[0].read(found[1])).tag] += 1
                    except Exception:
                        pass
    print("world modifiers by tag: %s" % dict(sorted(tags.items())))


def orphans(d):
    """The .obj files no world lists (open-traces OT-0076), and how many of them no other resource's reference
    table names either (slow: reads every resource)."""
    listed, named = set(), set()
    for key, (archive, entry) in d.files.items():
        try:
            refs = Resource(archive.read(entry)).refs
        except Exception:
            continue
        (listed if entry.name.lower().endswith(".wor") else named).update(r.key for r in refs)
    objects = {key for key, name, data in entries(d, ".obj")}
    unlisted = objects - listed
    print("objects: %d, listed by no world: %d, of them named by no other resource: %d" % (
        len(objects), len(unlisted), len(unlisted - named)))


def steering(d):
    """The steering blocks' two curve keys (docs/gameplay/puppets.md, Steering): in the puppet classes' defaults
    (.rflxi) and in the AI instances; a key counts when its value is not 0."""
    from zombi import reflection
    wanted = ("STEERING_SPEED_MAX_RUN_CURVE", "SlopeGravityCurve")
    found = collections.defaultdict(collections.Counter)

    def walk(n, where):
        for c in n.children:
            if c.children and not c.is_array:
                walk(c, where)
            elif d.names(c.hash) in wanted:
                found[d.names(c.hash)][(where, bool(c.value))] += 1
    for key, name, data in entries(d, ".rflxi"):
        if "puppet" in name.lower():
            for root in reflection.parse(Resource(data).data):
                walk(root, "default " + name)
    for ok, on, c, rk in d.instances():
        roots, refs = d.reflx(rk)
        for root in roots:
            walk(root, "instance " + c)
    for field in wanted:
        print("  %-30s %s" % (field, dict(sorted(found[field].items()))))
    if not any(found.values()):
        print("  (neither key is in any puppet default or instance)")


def materials(d):
    """The material classes the engine did not decode before OT-0144 (docs/formats/material.md, Material layer
    classes): the .mta files that hold one (every layer's class name is a fixed 0x40-byte field at the layer's
    start, so the name is found in the file), and the chain that reaches them: the .mat lists that name the .mta,
    the .geo meshes and .vii visuals that name those lists, the .obj objects that name the visuals, and the worlds
    that list the objects (prefab objects through their parents are not followed: the worlds of the chain's own
    objects only). Prints, per class, the files at each step and the ten first names."""
    classes = ("LDRBloom", "PostProcessMask", "SimpleSprite", "CastShadowOnly", "PixelLitTransparency", "SpecularEnvLight")
    holders = {c: set() for c in classes}
    for key, name, data in entries(d, ".mta"):
        for c in classes:
            if re.search(re.escape(c.encode()) + rb"\x00{4}", data):
                holders[c].add(key)
    users = collections.defaultdict(set)  # a key -> the files that name it
    wanted = {".mat", ".geo", ".vii", ".obj", ".wor", ".ssg", ".trg", ".par", ".pam"}
    for key, (archive, entry) in d.files.items():
        ext = entry.name[entry.name.rfind("."):].lower() if "." in entry.name else ""
        if ext not in wanted:
            continue
        try:
            refs = Resource(archive.read(entry)).refs
        except Exception:
            continue
        for r in refs:
            users[r.key].add(key)
    for c in classes:
        print("%s: %d .mta files" % (c, len(holders[c])))
        level, seen = set(holders[c]), set(holders[c])
        found = collections.defaultdict(set)
        while level:
            nxt = set()
            for k in level:
                for u in users.get(k, ()):
                    if u not in seen:
                        seen.add(u)
                        nxt.add(u)
                        found[d.name(u).rsplit(".", 1)[-1].lower()].add(u)
            level = nxt
        for ext in ("mat", "geo", "vii", "obj", "ssg", "trg", "par", "pam", "wor"):
            names = sorted(d.name(k) for k in found[ext])
            print("  %-4s %4d  %s%s" % (ext, len(names), ", ".join(names[:10]), " ..." if len(names) > 10 else ""))


def volumes(d):
    """The objects' render-parameter blocks (component class 40, `.rdp`): volumes (the modifier header's flag 0x40 clear)
    or a world's own block, whether the object applies at load (control flag 0x4: 0x632250 sets run-time 0x8 from it,
    and the object pass prepares only an object that applies, 0x602FE0 -> 0x63B9C0 -> 0x63D8B0, which is where a volume
    registers in the manager's list, 0x747380) and whether the block does (the header's bit 0, 0x63EBC0), and which of
    them anything that can act on an object names (the AI instances' object fields, the event tracks, the groups, the
    tables: a script's Exec_GaoControlFlagSet or an event's parameter track). open-traces OT-0099, OT-0103, M020."""
    objs = {}
    rdp_flags = {}
    for key, (archive, entry) in d.files.items():
        extension = entry.name.rsplit(".", 1)[-1].lower() if "." in entry.name else ""
        if extension == "obj":
            try:
                objs[key] = obj.parse(archive.read(entry))
            except Exception:
                pass
        elif extension == "rdp":
            try:
                rdp_flags[key] = header_flags(Resource(archive.read(entry)).data)
            except Exception:
                pass
    cands = {k: [r.key for r in o.refs if r.role == 40 and not r.flags & 0x10000000] for k, o in objs.items()}
    cands = {k: v for k, v in cands.items() if v}
    kinds = collections.Counter()
    for k, rs in cands.items():
        for r in rs:
            flags = rdp_flags.get(r)
            kinds["world block (0x40)" if flags is not None and flags & 0x40 else "volume"] += 1
    print("objects with a render-parameter block: %d, their blocks by kind: %s" % (len(cands), dict(kinds)))
    referrers = collections.defaultdict(set)
    for key, (archive, entry) in d.files.items():
        extension = entry.name.rsplit(".", 1)[-1].lower() if "." in entry.name else ""
        if extension not in NAMING | PLACING:
            continue
        try:
            resource = Resource(archive.read(entry))
        except Exception:
            continue
        for ref in resource.refs:
            if ref.key in cands:
                referrers[ref.key].add((extension, entry.name))
    named = {k for k in cands if {e for e, _ in referrers.get(k, ())} & NAMING}
    states = collections.Counter()
    for k, rs in cands.items():
        flags = rdp_flags.get(rs[0])
        states[("object applies" if objs[k].control_flags & 4 else "object does not apply",
                "block applied" if flags is not None and flags & 1 else "block not applied")] += 1
    print("by what applies at load: %s" % dict(sorted(states.items())))
    registered = sum(n for (o, b), n in states.items() if o == "object applies" and b == "block applied")
    print("volumes registered in the manager's list at the first preparation: %d of %d; never registered: %d" % (
        registered, len(cands), len(cands) - registered))
    print("named by something that can act on them: %d" % len(named))
    for k in sorted(named, key=lambda k: d.name(k)):
        print("  %-30s %s" % (d.name(k), ", ".join(sorted({n for e, n in referrers[k] if e in NAMING}))[:150]))


def minimap(d):
    """The objects named for the minimap (the picture in picture's only draws are the floor plans, rabbids::
    NavGeometryGhost, and the GamePad application's objects): their components by class, and the visuals with a
    `.lod` set. open-traces OT-0109, docs/gameplay/minimap.md 7."""
    roles = collections.Counter()
    count = lods = 0
    for key, (archive, entry) in d.files.items():
        low = entry.name.lower()
        if not low.endswith(".obj") or "minimap" not in low:
            continue
        try:
            o = obj.parse(archive.read(entry))
        except Exception:
            continue
        count += 1
        for r in o.refs:
            if r.flags & 0x10000000:
                continue
            roles[r.role] += 1
            if r.role == 3 and d.files.get(r.key):
                for ref in Resource(d.files[r.key][0].read(d.files[r.key][1])).refs:
                    found = d.files.get(ref.key)
                    if found and found[1].name.lower().endswith(".lod"):
                        lods += 1
    print("objects named for the minimap: %d, components by class %s, visuals with a .lod: %d" % (
        count, {ROLE_NAMES.get(r, r): n for r, n in sorted(roles.items())}, lods))


def lights(d):
    """The light components by type, for the objects some world lists and for those no world lists (the templates the
    gamecode copies at run time: the player's torch, the muzzle flashes, the door lamps...). The engine draws a
    run-time light item of the omni and spot types only (`Renderer::collectLightItems`): this says whether another
    type can come from the second group. open-traces OT-0077, docs/formats/lighting.md (Lights of run-time objects)."""
    from zombi import light

    listed = set()
    objs = {}
    for key, (archive, entry) in d.files.items():
        extension = entry.name.rsplit(".", 1)[-1].lower() if "." in entry.name else ""
        if extension == "wor":
            try:
                listed.update(ref.key for ref in Resource(archive.read(entry)).refs)
            except Exception:
                pass
        elif extension == "obj":
            try:
                objs[key] = obj.parse(archive.read(entry))
            except Exception:
                pass
    types = {"listed": collections.Counter(), "not listed": collections.Counter()}
    for key, o in objs.items():
        for r in o.refs:
            if r.role != 9 or r.flags & 0x10000000 or not d.files.get(r.key):
                continue
            try:
                parsed = light.parse(d.files[r.key][0].read(d.files[r.key][1]))
            except Exception:
                continue
            types["listed" if key in listed else "not listed"][light.TYPE_NAMES.get(parsed.type, str(parsed.type))] += 1
    for kind, counter in types.items():
        print("light components of the objects a world %s: %d, by type %s" % (
            "lists" if kind == "listed" else "does not list", sum(counter.values()), dict(sorted(counter.items()))))


def kit(d):
    """The kit worlds' objects (MAP_kit.wog's worlds) and what names them (open-traces OT-0046, OT-0048, OT-0170): the
    exe loads every kit object at the boot; this host takes in some by name or key (Host/Tools/Play/PlayerSessionKits.cpp),
    places two worlds' objects as the scene's (_kit_VFX_camera_rain, _kit_VFX_objects), holds two worlds' as templates
    (_kit_VFX_characters, _kit_VFX_weapons) and finds the rest by key when the gamecode asks (a model). Only what the
    data names matters: an object nothing names can be absent without a difference. Names come from the ai::Trigger
    structs of every AI instance (m_obj and the keys of the parameter buffer) and from the references of the SCR files
    (.efg .efl .efc .eru: the objects their words name)."""
    from zombi import reflection
    import level_scripts as ls

    name_key = {}
    for key, (archive, entry) in d.files.items():
        name_key.setdefault(entry.name.lower(), key)
    worlds, groups, stack = [], set(), [name_key["map_kit.wog"]]
    while stack:
        group = stack.pop()
        if group in groups:
            continue
        groups.add(group)
        for ref in Resource(d.lib.read(group)).refs:
            if ref.role & 3 == 3:
                stack.append(ref.key)
            elif ref.role & 3 == 1:
                worlds.append(ref.key)
    kit_objects = {}
    for world in worlds:
        for object_key in d.worlds.get(world, ("", []))[1]:
            kit_objects[object_key] = d.name(world)
    in_worlds = collections.Counter(kit_objects.values())
    print("MAP_kit: %d groups, %d worlds (%d with objects), %d objects" % (len(groups), len(worlds), len(in_worlds),
                                                                         len(kit_objects)))

    named = collections.defaultdict(collections.Counter)
    triggers = instances = 0
    for object_key, object_name, class_name, reflx_key in d.instances():
        instances += 1
        roots, refs = d.reflx(reflx_key)
        for root in roots:
            for path, trigger in ls.triggers(root):
                triggers += 1
                keys = []
                target = trigger.get("m_obj")
                if target is not None:
                    keys.append(refs.get(target.off, target.value))
                buffer = trigger.get("m_fileBuffer")
                if buffer is not None and buffer.raw:
                    parsed, _ = reflection.parse_node(buffer.raw, 0)

                    def collect(node):
                        for child in node.children:
                            if child.children and not child.is_array:
                                collect(child)
                            elif child.type in reflection.KEY_TYPES:
                                for value, offset in (child.elements() if child.is_array else [(child.value, child.off)]):
                                    keys.append(refs.get(offset + buffer.off, value))
                    collect(parsed)
                for key in keys:
                    if key in kit_objects:
                        named[key]["trigger"] += 1
    print("triggers read: %d, in %d AI instances" % (triggers, instances))
    for extension in (".efg", ".efl", ".efc", ".eru"):
        for key, name, data in entries(d, extension):
            for ref in Resource(data).refs:
                if ref.key in kit_objects:
                    named[ref.key]["SCR file"] += 1
    print("kit objects named by a trigger or an SCR file: %d" % len(named))
    for key, counter in sorted(named.items(), key=lambda item: (-sum(item[1].values()), d.name(item[0]))):
        print("  %-36s %-26s %s" % (d.name(key), kit_objects[key], dict(counter)))


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("data")
    ap.add_argument("census", nargs="+", choices=("animation", "modifiers", "zones", "fields", "movers", "skips", "scr", "hordes", "ladders", "world", "steering", "dynamics", "groups", "controls", "worldmods", "fauna", "materials", "orphans", "hidden", "particles", "volumes", "minimap", "lights", "kit"))
    a = ap.parse_args()
    data_dir = Path(a.data)
    d = Data(data_dir, data_dir.parent)
    for census in a.census:
        print("== %s" % census)
        {"animation": animations, "modifiers": modifiers, "zones": zones, "fields": fields, "movers": movers,
         "skips": skips, "scr": scr_waits, "hordes": hordes, "ladders": ladders, "world": world, "steering": steering,
         "dynamics": dynamics, "groups": groups, "controls": controls, "worldmods": worldmods, "fauna": fauna,
         "orphans": orphans, "hidden": hidden, "particles": particles, "materials": materials,
         "volumes": volumes, "minimap": minimap, "lights": lights, "kit": kit}[census](d)


if __name__ == "__main__":
    main()
