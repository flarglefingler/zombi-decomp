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
  --methods [world text]   the script methods the data calls, with counts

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
        count = collections.Counter()
        for ok, on, c, rk in d.instances():
            if a.methods and not any(a.methods.lower() in w.lower() for w in d.obj_worlds.get(ok, [])):
                continue
            roots, _ = d.reflx(rk)
            for r in roots:
                for _, t in triggers(r):
                    op = t.get("m_operationId")
                    if op is not None and op.value:
                        count[d.names(op.value)] += 1
        for name, n in count.most_common():
            print("%5d %s" % (n, name))
        print("%d methods, %d calls" % (len(count), sum(count.values())))


if __name__ == "__main__":
    main()
