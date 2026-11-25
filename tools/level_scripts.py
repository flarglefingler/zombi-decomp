"""The level scripts in the game data: sequencers, triggers, missions, the loading tables.

What the game flow's spec reads (docs/gameplay/flow/scripts.md, streaming.md): every
rabbids::Sequencer_LD's sequences with their tests and execs decoded, any object's ai::Trigger
lists, the mission manager's missions and objectives, the KeyByMission tables (which level
state a loading object, airlock, bed or rebirth picks by mission progression), and the script
methods the data uses.

Usage:
  python tools/level_scripts.py <Data dir> [--bin <depot dir>] <command>

  --sequencer <text|key>   the sequencers whose object name contains the text (or with that key)
  --object <text|key>      any object's AI instance, its triggers decoded
  --world <text>           every object with triggers in the worlds whose name contains the text
  --missions               the mission manager's missions and objectives
  --keys [class]           every KeyByMission table (DynLoading, SynchroLoading, InteractiveBed...)
  --methods [world text]   the script methods the data calls, with counts: the AI instances' triggers
                           and the event track lists' trigger cues (.tre, types 21 and 22)
  --registered <file>      with --methods: the output of `ZOMBI --headless <Data> --wog <state>
                           --script-methods`; lists the called methods the gamecode doesn't register
  --bindings               every trigger (the AI instances' and the event lists') whose target object has no
                           AI instance of the trigger's class: the ones the loader's lookup (0x6DBA50)
                           leaves unbound, whatever the gamecode registers (docs/formats/census.md 1)
  --classes                the AI classes the data's objects instance, with how many objects and level
                           states have them
  --registered-classes <file>  with --classes: the output of `ZOMBI --headless <Data> --wog <state>
                           --script-classes`; lists the classes the gamecode doesn't register
  --inert                  with --registered-classes: the objects of the classes the gamecode doesn't register, by class,
                           with how many of them anything that can act on an object names (M032)
  --unloaded [text]        the object references (AI instance fields, trigger parameters, event track
                           lists) whose object a level state loads without them (the loader's lookup
                           finds none, docs/gameplay/flow/scripts.md 8): with text, those of the
                           objects whose name contains it; without, those no state loads together

<depot dir> holds ZOMBI.exe and AInative/bin/dll/Rabbids.win32.f.dll, whose strings name the
hashes (default: the Data dir's parent). The first run indexes the archives (about 30 s).
Prints to stdout only: game data, never written into the repo.
"""

import argparse
import collections
import struct
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).parent))

from zombi import reflection  # noqa: E402
from zombi.bfz import BfzLibrary  # noqa: E402
from zombi.resource import Resource  # noqa: E402

H_OP = reflection.name_hash("m_operationId")


class Data:
    def __init__(self, data_dir, depot):
        self.lib = BfzLibrary(data_dir)
        self.names = reflection.Names(depot / "ZOMBI.exe", depot / "AInative/bin/dll/Rabbids.win32.f.dll")
        self.files = {}
        for a in self.lib.archives:
            for e in a.entries:
                self.files.setdefault(e.key, (a, e))
        self.ai, self.objs, self.worlds = {}, {}, {}
        for key, (a, e) in self.files.items():
            ext = e.name.rsplit(".", 1)[-1].lower()
            if ext not in ("ai", "obj", "wor"):
                continue
            try:
                r = Resource(a.read(e))
            except Exception:
                continue
            if ext == "ai":
                d = r.data
                if struct.unpack_from("<I", d, 0)[0] != 0xC0DEC0DE:
                    continue
                p = 6 + (2 if struct.unpack_from("<H", d, 4)[0] == 3 else 0) + 16
                n = struct.unpack_from("<I", d, p)[0]
                cls = d[p + 4:p + 4 + n].split(b"\0")[0].decode("latin1")
                self.ai[key] = (cls, next((x.key for x in r.refs if x.role == 0), 0))
            elif ext == "obj":
                self.objs[key] = (e.name, [x.key for x in r.refs if x.role == 69], [x.key for x in r.refs if x.role == 273])
            else:
                self.worlds[key] = (e.name, [x.key for x in r.refs if x.role == 0])
        self.obj_worlds = collections.defaultdict(set)
        for wk, (wn, objs) in self.worlds.items():
            stack = list(objs)
            seen = set()
            while stack:
                o = stack.pop()
                if o in seen:
                    continue
                seen.add(o)
                self.obj_worlds[o].add(wn)
                stack.extend(self.objs.get(o, ("", [], []))[2])
        for o, (on, _, _) in self.objs.items():  # objects only prefabs place: their archive's world
            if o not in self.obj_worlds:
                arch = self.files[o][0].path.name
                if arch.startswith("Wor_"):
                    w = self.worlds.get(int(arch[4:12], 16))
                    if w:
                        self.obj_worlds[o].add(w[0])

    def name(self, key):
        f = self.files.get(key)
        return f[1].name if f else "%08X" % key

    def reflx(self, key):
        r = Resource(self.lib.read(key))
        refs = {x.role: x.key for x in r.refs if x.flags & 0x10000000}
        return reflection.parse(r.data), refs

    def instances(self, cls=None):
        """(object key, object name, class, reflx key) of every object with an AI instance."""
        for ok, (on, aik, _) in sorted(self.objs.items(), key=lambda x: x[1][0]):
            for a in aik:
                c = self.ai.get(a)
                if c and (cls is None or c[0] == cls):
                    yield ok, on, c[0], c[1]


def value_text(d, n, refs, base=0):
    nm = d.names(n.hash)
    if n.is_array:
        if n.children:
            return "%s=[%s]" % (nm, "; ".join(struct_text(d, c, refs, base) for c in n.children))
        vals = []
        for v, off in n.elements():
            if n.type in reflection.KEY_TYPES:
                v = d.name(refs.get(off + base, v)).replace(".obj", "")
            elif isinstance(v, float):
                v = "%g" % v
            vals.append(str(v))
        return "%s=[%s]" % (nm, ", ".join(vals))
    if n.type == 0x20:
        e = n.get("data::EnumRef")
        if e is not None and len(n.children) == 1:
            return "%s=%s" % (nm, e.get("m_value").value if e.get("m_value") is not None else "?")
        return "%s={%s}" % (nm, struct_text(d, n, refs, base))
    v = n.value
    if n.type in reflection.KEY_TYPES and v is not None:
        v = d.name(refs.get(n.off + base, v)).replace(".obj", "") if v else "0"
    elif isinstance(v, float):
        v = "%g" % v
    elif isinstance(v, tuple):
        v = "(" + ", ".join("%g" % x for x in v) + ")"
    elif isinstance(v, bytes):
        v = v.hex()
    return "%s=%s" % (nm, v)


def struct_text(d, n, refs, base=0):
    return ", ".join(struct_text(d, c, refs, base) if c.is_base_class else value_text(d, c, refs, base)
                     for c in n.children)


def trigger_text(d, t, refs):
    op = t.get("m_operationId")
    obj = t.get("m_obj")
    cls = t.get("m_classId")
    buf = t.get("m_fileBuffer")
    params = ""
    if buf is not None and buf.raw:
        pn, _ = reflection.parse_node(buf.raw, 0)
        params = struct_text(d, pn, refs, buf.off)
    objk = refs.get(obj.off, obj.value) if obj is not None else 0
    return "%s(%s) [%s] {%s}" % (d.names(op.value) if op is not None and op.value else "(empty)",
                                 d.name(objk).replace(".obj", "") if objk else "-",
                                 d.names(cls.value) if cls is not None else "?", params)


def is_trigger(n):
    return any(c.hash == H_OP for c in n.children)


def triggers(n, path=""):
    """(field path, trigger node) of every trigger under n."""
    for c in n.children:
        if is_trigger(c):
            yield path, c
        else:
            yield from triggers(c, path + "/" + reflection_name(c))


def reflection_name(n):
    return "%08X" % n.hash


def event_triggers(d, o):
    """(track list name, trigger node) of every trigger in an object's event track lists.

    A type-22 cue and a type-21 track's metadata hold one ai::Trigger each as a KUHC reflection
    chunk (the exe's 0x83B2C0 and 0x8415D0, read through 0x7AC550): its root is the trigger.
    """
    for k, _, _ in resource_refs(d, o):
        if ext(d, k) != "eve":
            continue
        for t, _, _ in resource_refs(d, k):
            if ext(d, t) != "tre":
                continue
            data = Resource(d.lib.read(t)).data
            p = data.find(b"KUHC")
            while p >= 0:
                try:
                    n, _ = reflection.parse_node(data, p + 16, 0)
                except Exception:
                    n = None
                if n is not None and is_trigger(n):
                    yield d.name(t), n
                p = data.find(b"KUHC", p + 16)


def print_sequencer(d, ok, on, rk):
    roots, refs = d.reflx(rk)
    root = roots[0]
    print("%08X %s (%s)" % (ok, on, ", ".join(sorted(d.obj_worlds.get(ok, [])))))
    seqs = root.get("m_Sequences")
    for i, s in enumerate(seqs.children if seqs is not None else []):
        g = s.get
        fin = [v for v, _ in g("m_FinishedSequences").elements()] if g("m_FinishedSequences") is not None else []
        print("  [%d] %r after %s, delays %g / %g%s, %s%s%s" % (
            i, g("m_Name").value if g("m_Name") is not None else "", fin,
            g("m_ActivationDelay").value if g("m_ActivationDelay") is not None else 0,
            g("m_ExecutionDelay").value if g("m_ExecutionDelay") is not None else 0,
            " (random %g..%g)" % (g("m_ActivationDelay_RandomMin").value, g("m_ActivationDelay_RandomMax").value)
            if g("m_ActivationDelay_RandomMax") is not None and g("m_ActivationDelay_RandomMax").value else "",
            {0: "AND", 1: "OR"}.get(g("m_LogicalConnector").value if g("m_LogicalConnector") is not None else 0, "never"),
            ", still true" if g("m_ActivationTriggers_StillTrue") is not None and g("m_ActivationTriggers_StillTrue").value else "",
            "" if g("m_Save") is None or g("m_Save").value else ", not saved"))
        for name, verb in (("m_ActivationTriggers", "if"), ("m_ExecutionTriggers", "do")):
            lst = g(name)
            for t in (lst.children if lst is not None else []):
                print("      %s %s" % (verb, trigger_text(d, t, refs)))
    for f in ("m_Reinit", "m_DeactivateObjectWhenComplete", "m_Save"):
        v = root.get(f)
        if v is not None and v.value:
            print("  %s" % f)


def print_object(d, ok, on, cls, rk):
    roots, refs = d.reflx(rk)
    print("%08X %s [%s] (%s)" % (ok, on, cls, ", ".join(sorted(d.obj_worlds.get(ok, [])))))
    for root in roots:
        for path, t in triggers(root):
            print("    %s" % trigger_text(d, t, refs))


H_BUFFER = reflection.name_hash("m_fileBuffer")
KIT_INTERNE = "_kit_interne.wor"


def resource_refs(d, key):
    """A resource's reference table [(key, flags, role)], none when it can't be read."""
    f = d.files.get(key)
    if not f:
        return []
    try:
        return [(x.key, x.flags, x.role) for x in Resource(f[0].read(f[1])).refs]
    except Exception:
        return []


def ext(d, key):
    f = d.files.get(key)
    return f[1].name.rsplit(".", 1)[-1].lower() if f else ""


def wog_worlds(d, key, seen=None):
    """A level state's slot-0 worlds, nested groups flattened, kits included (0x613670, 0x611920)."""
    seen = set() if seen is None else seen
    out = []
    if key in seen:
        return out
    seen.add(key)
    for k, _flags, role in resource_refs(d, key):
        if role >> 2:
            continue
        if role & 3 == 3:
            out += wog_worlds(d, k, seen)
        elif role & 3 == 1:
            out.append(k)
    return out


def world_objects(d, world, cache):
    """The objects a world's load makes: its list, prefab groups' and tables' groups' members (scripts.md 8)."""
    if world in cache:
        return cache[world]
    out, queue = set(), [k for k, f, r in resource_refs(d, world) if r == 0 and ext(d, k) == "obj"]
    while queue:
        o = queue.pop()
        if o in out:
            continue
        out.add(o)
        for k, f, r in resource_refs(d, o):
            if f & 0x10000000:
                continue
            if ext(d, k) == "igr":
                queue += [m for m, _, _ in resource_refs(d, k) if ext(d, m) == "obj"]
            elif ext(d, k) == "tbl":
                for g, _, _ in resource_refs(d, k):
                    if ext(d, g) == "grp":
                        queue += [m for m, _, _ in resource_refs(d, g) if ext(d, m) == "obj"]
    cache[world] = out
    return out


def object_keys(d, n, refs, base, path, out):
    """(field path, object key) of every object field under n, trigger parameters included."""
    for c in n.children:
        name = d.names(c.hash)
        if c.hash == H_BUFFER and c.raw:
            try:
                params, _ = reflection.parse_node(c.raw, 0)
            except Exception:
                continue
            op = n.get("m_operationId")
            object_keys(d, params, refs, c.off, path + "/" + (d.names(op.value) if op is not None and op.value else "(empty)"), out)
            continue
        if c.type == 0x28:
            if c.is_array and not c.children:
                out += [(path + "/" + name, refs.get(off + base, v)) for v, off in c.elements() if v]
            elif c.value:
                out.append((path + "/" + name, refs.get(c.off + base, c.value)))
        if c.children:
            object_keys(d, c, refs, base, path if c.is_base_class else path + "/" + name, out)


def object_references(d, o):
    """(path, key) of an object's instances' object fields and its event track lists' objects."""
    out = []
    for k, f, r in resource_refs(d, o):
        if ext(d, k) == "ai" and k in d.ai:
            cls, rk = d.ai[k]
            if rk:
                try:
                    roots, refs = d.reflx(rk)
                except Exception:
                    continue
                for root in roots:
                    object_keys(d, root, refs, 0, cls, out)
        elif ext(d, k) == "eve":
            for t, _, _ in resource_refs(d, k):
                if ext(d, t) == "tre":
                    out += [("event " + d.name(t), m) for m, _, _ in resource_refs(d, t) if ext(d, m) == "obj"]
    return out


def print_unloaded(d, text):
    kit = next((k for k, (n, _) in d.worlds.items() if n.lower() == KIT_INTERNE.lower()), None)
    states = []
    for k, (a, e) in d.files.items():
        if e.name.lower().endswith(".wog"):
            worlds = wog_worlds(d, k)
            if kit in worlds:
                states.append((e.name, worlds))
    cache, refs_of, found = {}, {}, collections.defaultdict(lambda: [set(), set()])
    for sn, worlds in sorted(states):
        loaded = set()
        for w in worlds:
            loaded |= world_objects(d, w, cache)
        for o in loaded:
            if text and text.lower() not in d.name(o).lower():
                continue
            if o not in refs_of:
                refs_of[o] = object_references(d, o)
            for path, t in refs_of[o]:
                if ext(d, t) == "obj":
                    found[(o, path, t)][0 if t not in loaded else 1].add(sn)
    rows = sorted(((k, v) for k, v in found.items() if v[0] and (text or not v[1])), key=lambda r: (d.name(r[0][0]), r[0][1]))
    for (o, path, t), (missing, present) in rows:
        print("%s %s -> %s (%08X): not loaded in %d states, loaded in %d; e.g. %s" % (
            d.name(o), path, d.name(t), t, len(missing), len(present), sorted(missing)[0]))
    every = [k for k, v in found.items() if v[0]]
    print("%d level states; %d references from %d objects name one of %d objects some state loads without them" % (
        len(states), len(every), len({k[0] for k in every}), len({k[2] for k in every})))


def level_states(d):
    """[(level state name, its worlds)] of the states that load the kit (the playable ones)."""
    kit = next((k for k, (n, _) in d.worlds.items() if n.lower() == KIT_INTERNE.lower()), None)
    states = []
    for k, (a, e) in d.files.items():
        if e.name.lower().endswith(".wog"):
            worlds = wog_worlds(d, k)
            if kit in worlds:
                states.append((e.name, worlds))
    return sorted(states)


def base_classes(d, root):
    """The names of the base classes under an instance's reflection root."""
    out = []

    def walk(n):
        for c in n.children:
            if c.is_base_class:
                out.append(d.names(c.hash))
                walk(c)
    walk(root)
    return out


def object_classes(d):
    """{object key: [(AI class name, [base class names])]} of every object with an AI instance."""
    out = collections.defaultdict(list)
    for ok, on, c, rk in d.instances():
        try:
            roots, _ = d.reflx(rk)
            bases = base_classes(d, roots[0]) if roots else []
        except Exception:
            bases = []
        out[ok].append((c, bases))
    return out


def print_bindings(d):
    """Triggers whose target object has no AI instance of the trigger's class (0x6DBA50: m_obj 0 is the
    instance's own object, else the level object of that key; its first AI modifier of class m_classId)."""
    classes = object_classes(d)
    count = collections.Counter()
    rows = collections.defaultdict(list)

    def check(owner, t, refs, source, where):
        op, cls, obj = t.get("m_operationId"), t.get("m_classId"), t.get("m_obj")
        if op is None or not op.value:
            return
        class_hash = cls.value if cls is not None else 0
        key = refs.get(obj.off, obj.value) if obj is not None else 0
        target = owner if key == 0 else key
        have = classes.get(target)
        wanted = (d.names(class_hash), d.names(op.value))
        if have and class_hash in [reflection.name_hash(c) for c, _ in have]:
            count["bound " + where] += 1
        elif have and any(class_hash in [reflection.name_hash(x) for x in b] for _, b in have):
            count["target derives from the class (the registry would need a base-class walk) " + where] += 1
            rows[wanted + ("derived: " + "/".join(c for c, _ in have),)].append(source)
        elif have:
            count["target has other AI classes " + where] += 1
            rows[wanted + ("target is " + "/".join(c for c, _ in have),)].append(source)
        else:
            count["target has no AI instance " + where] += 1
            rows[wanted + ("no AI on " + d.name(target),)].append(source)

    for ok, on, c, rk in d.instances():
        roots, refs = d.reflx(rk)
        for r in roots:
            for _, t in triggers(r):
                check(ok, t, refs, on, "(AI instances)")
    seen = set()
    for o, (on, _, _) in d.objs.items():
        for k, _, _ in resource_refs(d, o):
            if ext(d, k) != "eve":
                continue
            for t, _, _ in resource_refs(d, k):
                if ext(d, t) != "tre" or (o, t) in seen:
                    continue
                seen.add((o, t))
                res = Resource(d.lib.read(t))
                refs = {x.role: x.key for x in res.refs}
                p = res.data.find(b"KUHC")
                while p >= 0:
                    try:
                        n, _ = reflection.parse_node(res.data, p + 16, 0)
                    except Exception:
                        n = None
                    if n is not None and is_trigger(n):
                        check(o, n, refs, on, "(event lists)")
                    p = res.data.find(b"KUHC", p + 16)
    for k, v in sorted(count.items()):
        print("%6d %s" % (v, k))
    for (cls, op, why), users in sorted(rows.items()):
        print("%4d %s::%s: %s; e.g. %s" % (len(users), cls, op, why, ", ".join(sorted(set(users))[:3])))


def print_classes(d, registered=None):
    """The AI classes of the data's objects: instances, objects, level states; with `registered` (a set of
    class name hashes), those the gamecode doesn't register."""
    states = level_states(d)
    cache = {}
    loaded = [set().union(*(world_objects(d, w, cache) for w in worlds)) for _, worlds in states]
    per_class = collections.defaultdict(list)
    applied = collections.Counter()  # instances whose modifier header has the apply bit (0x63EBC0)
    for ok, (on, aik, _) in sorted(d.objs.items(), key=lambda x: x[1][0]):
        for a in aik:
            c = d.ai.get(a)
            if not c:
                continue
            per_class[c[0]].append((ok, on))
            data = Resource(d.lib.read(a)).data
            p = 6 + (2 if struct.unpack_from("<H", data, 4)[0] == 3 else 0)
            applied[c[0]] += struct.unpack_from("<I", data, p)[0] & 1
    print("%d AI classes, %d instances in %d objects; %d level states" % (
        len(per_class), sum(len(v) for v in per_class.values()), len({o for v in per_class.values() for o, _ in v}),
        len(states)))
    missing = 0
    for c, objs in sorted(per_class.items(), key=lambda x: (-len(x[1]), x[0])):
        if registered is not None and reflection.name_hash(c) in registered:
            continue
        keys = {o for o, _ in objs}
        in_states = [sn for (sn, _), l in zip(states, loaded) if keys & l]
        missing += 1
        print("%5d objects (%d applied at load), %3d level states  %s  e.g. %s (%s)" % (
            len(objs), applied[c], len(in_states), c, objs[0][1], ", ".join(sorted(d.obj_worlds.get(objs[0][0], []))[:2])))
    if registered is not None:
        print("%d of the classes are not registered by the gamecode" % missing)


# The resources whose references name an object so that a script, an event, a table or the gamecode can act on it (the
# NAMING set of data_census.py); the worlds, prefab groups and the like only place it.
NAMING = {"ai", "reflx", "rflxi", "eve", "tre", "grp", "tbl"}
ROLES = {68: "MTN motion", 20: "COI collision", 21: "DYN", 3: "VII visual", 19: "ZDE zone", 9: "LIG light"}


def print_inert(d, registered):
    """The objects of the AI classes the gamecode doesn't register (M032, open-traces OT-0008, OT-0011, OT-0038,
    OT-0070): the engine's world doesn't run them. Whether it matters is whether anything can act on one: its class
    is run by nothing, and only a script, an event track, a table or the gamecode's reflected object fields can show,
    hide or move an object, by naming it (the gamecode has no native that finds an object by name or key,
    data_census.py hidden). For each class: its objects, how many of them have no AI class the gamecode registers
    (the objects with one are run anyway), how many of those are named by nothing that can act on them, and the
    kinds of resource that name the rest. Slow: reads every small resource once."""
    inert = {}
    for ok, (on, aik, _) in d.objs.items():
        classes = [d.ai[a][0] for a in aik if a in d.ai]
        if classes and all(reflection.name_hash(c) not in registered for c in classes):
            inert[ok] = classes
    referrers = collections.defaultdict(lambda: collections.defaultdict(list))
    class_of_reflx = {rk: c for _, (c, rk) in d.ai.items()}
    for key, (a, e) in d.files.items():
        extension = e.name.rsplit(".", 1)[-1].lower() if "." in e.name else ""
        if extension not in NAMING:
            continue
        try:
            refs = Resource(a.read(e)).refs
        except Exception:
            continue
        for r in refs:
            if r.key in inert and r.key != key:
                referrers[r.key][extension].append("%s (%s)" % (e.name, class_of_reflx.get(key, "no instance class")))
    per_class = collections.defaultdict(lambda: [0, 0, collections.Counter()])
    named_by_registered = collections.Counter()
    for ok, classes in inert.items():
        row = per_class[classes[0]]
        row[0] += 1
        kinds = referrers.get(ok, {})
        if not kinds:
            row[1] += 1
        for kind in kinds:
            row[2][kind] += 1
    total = sum(r[0] for r in per_class.values())
    unnamed = sum(r[1] for r in per_class.values())
    print("%d objects of %d classes the gamecode doesn't register; %d are named by nothing that can act on them" % (
        total, len(per_class), unnamed))
    for cls, (n, none, kinds) in sorted(per_class.items(), key=lambda x: (-x[1][0], x[0])):
        print("%5d objects, %5d unnamed  %-44s named by %s" % (n, none, cls, dict(sorted(kinds.items())) or "-"))
    # the named ones: the instance classes whose reflected fields name them (an .ai file's own class)
    ai_class = {k: v[0] for k, v in d.ai.items()}
    by_field = collections.Counter()
    named = 0
    for ok, classes in inert.items():
        names = referrers.get(ok, {})
        if not names:
            continue
        named += 1
        for kind in ("ai", "reflx", "rflxi"):
            for n in names.get(kind, ()):
                by_field[kind] += 1
    print("%d of them are named: by %s" % (named, dict(sorted(by_field.items()))))
    # the components a hit or a draw could reach: MTN (68), COI (20), DYN (21), visual (3), zone (19), light (9)
    roles = collections.Counter()
    for ok in inert:
        a, e = d.files[ok]
        found = {r.role for r in Resource(a.read(e)).refs if not r.flags & 0x10000000}
        for role in (68, 20, 21, 3, 19, 9):
            roles[role] += role in found
        if found & {68, 20, 19, 3}:
            print("  with a component: %-36s %-30s %s" % (d.objs[ok][0], inert[ok][0], sorted(ROLES[r] for r in found & set(ROLES))))
    print("their components: %s" % {ROLES.get(r, r): n for r, n in sorted(roles.items())})
    for ok, classes in sorted(inert.items(), key=lambda x: d.objs[x[0]][0]):
        for kind, names in sorted(referrers.get(ok, {}).items()):
            print("  %-40s %-26s named in %s: %s" % (d.objs[ok][0], classes[0], kind, ", ".join(sorted(set(names))[:3])))


def find(d, text, cls=None):
    try:
        key = int(text, 16)
    except ValueError:
        key = None
    for ok, on, c, rk in d.instances(cls):
        if ok == key or (key is None and text.lower() in on.lower()):
            yield ok, on, c, rk


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("data")
    ap.add_argument("--bin")
    ap.add_argument("--sequencer")
    ap.add_argument("--object")
    ap.add_argument("--world")
    ap.add_argument("--missions", action="store_true")
    ap.add_argument("--keys", nargs="?", const="")
    ap.add_argument("--methods", nargs="?", const="")
    ap.add_argument("--registered")
    ap.add_argument("--unloaded", nargs="?", const="")
    ap.add_argument("--bindings", action="store_true")
    ap.add_argument("--classes", action="store_true")
    ap.add_argument("--registered-classes")
    ap.add_argument("--inert", action="store_true")
    a = ap.parse_args()
    data_dir = Path(a.data)
    d = Data(data_dir, Path(a.bin) if a.bin else data_dir.parent)

    if a.sequencer:
        for ok, on, c, rk in find(d, a.sequencer, "rabbids::Sequencer_LD"):
            print_sequencer(d, ok, on, rk)
    if a.object:
        for ok, on, c, rk in find(d, a.object):
            print_object(d, ok, on, c, rk)
    if a.world:
        for ok, on, c, rk in d.instances():
            if any(a.world.lower() in w.lower() for w in d.obj_worlds.get(ok, [])):
                if c == "rabbids::Sequencer_LD":
                    print_sequencer(d, ok, on, rk)
                else:
                    roots, _ = d.reflx(rk)
                    if any(True for r in roots for _ in triggers(r)):
                        print_object(d, ok, on, c, rk)
    if a.missions:
        for ok, on, c, rk in d.instances("rabbids::MissionManager"):
            roots, refs = d.reflx(rk)
            ms = roots[0].get("m_missions")
            for m in sorted(ms.children, key=lambda m: reflection.enum_value(m, "m_enumID") or 0):
                ev = lambda n, f: reflection.enum_value(n, f)  # noqa: E731
                print("mission %s %r: next mission %s (objective %s)" % (
                    ev(m, "m_enumID"), m.get("m_name").value, ev(m, "m_nextMissionEnumID"), ev(m, "m_nextMissionObjectiveEnumID")))
                for o in m.get("m_objectives").children:
                    g = lambda f: o.get(f).value if o.get(f) is not None else None  # noqa: E731
                    print("    objective %s %r: next %s, type %s item %s, text %s voice %s/%s, map sector %s, score %s" % (
                        ev(o, "m_enumID"), g("m_name"), ev(o, "m_nextObjectiveEnumID"), g("m_type"), g("m_itemType"),
                        g("m_OasisRank_Text"), g("m_OasisRank_Voice"), g("m_OasisRank_VoiceRebirth"),
                        g("m_MacroMapSector"), g("m_ScoreReward")))
    if a.keys is not None:
        h_kbm = reflection.name_hash("rabbids::KeyByMission")

        def tables(n, path):
            for c in n.children:
                if c.hash == h_kbm:
                    yield path, c
                else:
                    yield from tables(c, path + "/" + d.names(c.hash))
        for ok, on, c, rk in d.instances():
            if a.keys and a.keys not in c:
                continue
            roots, refs = d.reflx(rk)
            for path, t in (x for r in roots for x in tables(r, "")):
                print("%s [%s] (%s) %s" % (on, c, ", ".join(sorted(d.obj_worlds.get(ok, []))), path))
                keys = t.get("m_Keys")
                for e in (keys.children if keys is not None else []):
                    k = e.get("m_Key")
                    kv = refs.get(k.off, k.value) if k is not None else 0
                    print("    mission %s objective %s -> %s" % (reflection.enum_value(e, "m_FromMission"),
                                                                 reflection.enum_value(e, "m_FromObjective"), d.name(kv)))
    if a.methods is not None:
        count = collections.Counter()   # (class hash, method hash) -> calls
        cues = collections.Counter()    # of which event track cues
        users = collections.defaultdict(set)

        def call(t, user, cue):
            op, cls = t.get("m_operationId"), t.get("m_classId")
            if op is None or not op.value:
                return
            key = (cls.value if cls is not None else 0, op.value)
            count[key] += 1
            cues[key] += cue
            users[key].add(user)

        def wanted(o):
            return not a.methods or any(a.methods.lower() in w.lower() for w in d.obj_worlds.get(o, []))

        for ok, on, c, rk in d.instances():
            if not wanted(ok):
                continue
            roots, _ = d.reflx(rk)
            for r in roots:
                for _, t in triggers(r):
                    call(t, on, 0)
        seen = set()
        for o, (on, _, _) in d.objs.items():
            if wanted(o):
                for tre, t in event_triggers(d, o):
                    if (tre, t.off) not in seen:  # (a list several objects share counts once)
                        seen.add((tre, t.off))
                        call(t, tre, 1)

        registered = None
        if a.registered:
            registered = set()
            for line in Path(a.registered).read_text().splitlines():
                w = line.split()
                if len(w) >= 5 and w[:2] == ["script", "method"]:
                    registered.add((int(w[2], 16), int(w[3], 16)))
        missing = 0
        for key, n in count.most_common():
            if registered is not None:
                if key in registered:
                    continue
                missing += 1
            where = sorted(users[key])
            print("%5d %s::%s%s%s" % (n, d.names(key[0]), d.names(key[1]),
                                      "  (%d in event lists)" % cues[key] if cues[key] else "",
                                      "  " + ", ".join(where[:4]) + (" ..." if len(where) > 4 else "") if registered is not None else ""))
        print("%d methods, %d calls (%d in event lists)" % (len(count), sum(count.values()), sum(cues.values())))
        if registered is not None:
            print("%d of them not registered by the gamecode" % missing)
    if a.unloaded is not None:
        print_unloaded(d, a.unloaded)
    if a.bindings:
        print_bindings(d)
    if a.classes:
        registered = None
        if a.registered_classes:
            registered = {int(w[2], 16) for w in (line.split() for line in Path(a.registered_classes).read_text().splitlines())
                          if len(w) >= 4 and w[:2] == ["script", "class"]}
        print_classes(d, registered)
    if a.inert:
        assert a.registered_classes, "--inert needs --registered-classes"
        print_inert(d, {int(w[2], 16) for w in (line.split() for line in Path(a.registered_classes).read_text().splitlines())
                        if len(w) >= 4 and w[:2] == ["script", "class"]})


if __name__ == "__main__":
    main()
