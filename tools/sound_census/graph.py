"""Sound census, step 2: the sound kits (.skm), the reference graph and which resources each of the 669 level states reaches.
Writes census_graph.pkl. Run after parse.py.
"""
import os, sys
from pathlib import Path
sys.path.insert(0, str(Path(__file__).resolve().parent.parent))
DATA = os.environ.get("ZD_DATA", "references/app_339230/depot_339231/Data")
S = os.environ.get("ZD_CENSUS_OUT", "out/sound_census")
os.makedirs(S, exist_ok=True)
import sys, collections, pickle, time, struct
from zombi.bfz import BfzLibrary
from zombi.resource import Resource

lib = BfzLibrary(DATA)
files = {}
for a in lib.archives:
    for e in a.entries:
        files.setdefault(e.key, (a, e))
names = {k: v[1].name for k, v in files.items()}
ext = {k: (n.rsplit(".", 1)[-1].lower() if "." in n else "?") for k, n in names.items()}
ALLOW = {"wog", "wor", "obj", "skm", "snf", "snk", "smp", "set", "smx", "ai", "reflx", "sld", "snl", "zde", "mic", "sva"}
t = time.time()
edges = {}
kits = {}
snfs = {}


def rd(k):
    a, e = files[k]
    d = a.read(e)
    s1, s1b, s2 = struct.unpack_from("<3I", d, 0)
    return d[:0x20 + s1 + s2]


class R:
    def __init__(self, res):
        self.res = res; self.d = res.data; self.p = 0
    def u8(self):
        v = self.d[self.p]; self.p += 1; return v
    def u16(self):
        v = struct.unpack_from("<H", self.d, self.p)[0]; self.p += 2; return v
    def u32(self):
        v = struct.unpack_from("<I", self.d, self.p)[0]; self.p += 4; return v
    def f32(self):
        v = struct.unpack_from("<f", self.d, self.p)[0]; self.p += 4; return v
    def skip(self, n):
        self.p += n
    def key(self):
        at = self.p; v = self.u32()
        for r in self.res.refs:
            if r.flags & 0x10000000 and r.role == at: return r.key
        return v


def parse_kit(res):
    r = R(res)
    assert r.u32() == 0xC0DEC0DE
    mv = r.u16()
    if mv == 3: r.skip(2)
    flags = r.u32(); r.skip(4 + 4)
    k = {"flags": flags, "banks": [], "refs": [x.key for x in res.refs]}
    k["useBank"] = r.u32()
    if not k["useBank"]:
        k["sound"] = r.key(); k["soundType"] = r.u32()
    else:
        n = r.u32()
        for i in range(n): k["banks"].append(r.key())
    pm = r.u32(); k["playMode"] = pm
    mode = pm & 0xFF
    if mode == 0:
        return k
    def trig():
        h = r.d[r.p:r.p + 16]
        assert h[:4] == b"KUHC"
        size = struct.unpack_from("<I", h, 8)[0] & 0x7FFFFFFF
        r.skip(16 + size)
    if mode == 1:
        k["zone"] = r.u32(); r.u8(); r.u32()
    elif mode == 2: trig()
    elif mode == 7: k["arg"] = r.u32()
    k["playExec"] = r.u8()
    if k["playExec"]: trig()
    k["playDelay"] = r.f32(); k["playLimit"] = r.u16(); k["stopLimit"] = r.u16()
    sm = r.u32(); k["stopMode"] = sm
    smode = sm & 0xFF
    if smode == 1: r.u32(); r.u8(); r.u32()
    elif smode == 2: trig()
    elif smode == 7: r.u32()
    k["stopExec"] = r.u8()
    if k["stopExec"]: trig()
    k["stopDelay"] = r.f32()
    k["locMode"] = r.u16(); k["locFlag"] = r.u16()
    r.skip(8)
    k["maxInstance"] = r.u32()
    return k


errs = collections.Counter()
for k in files:
    e = ext[k]
    if e not in ALLOW and e not in ("snf",):
        continue
    try:
        res = Resource(rd(k))
    except Exception as ex:
        errs[e] += 1; continue
    edges[k] = [(x.key, x.role) for x in res.refs if x.key in files and ext[x.key] in ALLOW]
    if e == "skm":
        try:
            kits[k] = parse_kit(res)
        except Exception as ex:
            kits[k] = {"err": repr(ex)}
    if e == "snf":
        snfs[k] = {"tag": res.tag, "ver": res.version, "n": len(res.data)}
print("graph", len(edges), "errs", errs, "kits", len(kits), time.time() - t)

wogs = [k for k in files if ext[k] == "wog"]
print("states", len(wogs))
reach = {}
for w in wogs:
    seen = {w}
    st = [w]
    while st:
        n = st.pop()
        for tgt, role in edges.get(n, ()):
            if tgt not in seen:
                seen.add(tgt); st.append(tgt)
    reach[w] = seen
print("reach done", time.time() - t, sum(len(v) for v in reach.values()) / len(wogs))
pickle.dump({"edges": edges, "kits": kits, "snfs": snfs, "reach": reach, "names": names, "ext": ext},
            open(S + "/census_graph.pkl", "wb"))
