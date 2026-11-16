"""Sound census, step 1 (docs/sound_audit/census.md): parses every set, multi-player, bank and scene mix with the engine's own
format rules (Sound/SLib/Resources/Set.cpp, smx.cpp, smp.cpp) and writes census_parsed.pkl to $ZD_CENSUS_OUT (default out/sound_census).
Run from the repo root: python tools/sound_census/parse.py   (ZD_DATA = the Data directory)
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


def name(k):
    return files[k][1].name if k in files else "%08X" % k


def ext(k):
    n = name(k)
    return n.rsplit(".", 1)[-1].lower() if "." in n else "?"


def load(k):
    a, e = files[k]
    d = a.read(e)
    s1, s1b, s2 = struct.unpack_from("<3I", d, 0)
    return Resource(d[:0x20 + s1 + s2])


class R:
    def __init__(self, res):
        self.res = res; self.d = res.data; self.p = 0

    def u8(self):
        v = self.d[self.p]; self.p += 1; return v

    def u16(self):
        v = struct.unpack_from("<H", self.d, self.p)[0]; self.p += 2; return v

    def u32(self):
        v = struct.unpack_from("<I", self.d, self.p)[0]; self.p += 4; return v

    def i32(self):
        v = struct.unpack_from("<i", self.d, self.p)[0]; self.p += 4; return v

    def f32(self):
        v = struct.unpack_from("<f", self.d, self.p)[0]; self.p += 4; return v

    def skip(self, n):
        self.p += n

    def key(self):
        at = self.p
        v = self.u32()
        for r in self.res.refs:
            if r.flags & 0x10000000 and r.role == at:
                return r.key
        return v

    def left(self):
        return len(self.d) - self.p


def parse_insert(r, typ, ver, setver):
    d = {"type": typ, "ver": ver}
    if typ == 30 and setver < 0x16:
        if r.u32() & 1: r.skip(4)
        r.skip(8 * 4 * 4)
        d["legacy"] = 1
        return d
    if typ == 1:
        r.skip(12)
    elif typ == 2:
        r.skip(8)
        if ver: r.skip(12)
    elif typ in (3, 4):
        d["curve"] = r.key()
        if ver: d["dur"] = r.f32()
    elif typ == 5:
        d["flags"] = r.u32()
        n = r.u32() if ver < 0x1004 else 8
        for k in range(2):
            r.skip(4 * n + 16)
        r.skip(8)
        cf = []
        if ver > 0x1000:
            if ver < 0x1004: r.skip(4)
            for i in range(n): cf.append(r.u32())
            if ver > 0x1001:
                if ver == 0x1002: r.skip(n * 48)
                else:
                    if ver < 0x1006: r.skip(n * 20)
                    if ver > 0x1004: r.skip(16)
        d["chflags"] = cf
    elif typ == 6:
        d["flags"] = r.u32()
        r.skip(4 * 9 + 4 + 4 * 9)
        if ver:
            if ver < 2: r.skip(4)
            else:
                d["mask"] = r.u32()
                if ver > 2: d["curves"] = [r.u32() for _ in range(3)]
    elif typ in (7, 28):
        r.skip(4)
    elif typ == 24:
        if ver == 0 or ver >= 6: raise ValueError("filter v%d" % ver)
        if ver < 4:
            d["low"] = r.u32()
        else:
            fv = r.u32()
            d["freqs"] = [r.u32() for _ in range(3)]
        d["curve"] = r.key()
        if ver > 1:
            d["insertFlag"] = r.u32(); d["occ"] = r.u32()
        if ver > 4: d["hcurve"] = r.key()
    elif typ == 25:
        r.skip(4)
        if ver: r.skip(8)
    elif typ == 26:
        r.skip(8 + 16 + 12 + 4)
    elif typ == 27:
        pass
    elif typ == 29:
        d["tracks"] = r.u32(); d["signal"] = r.u32()
    elif 8 <= typ < 24:
        if ver > 0x1005: raise ValueError("user v%x" % ver)
        d["flags"] = r.u32(); d["curve"] = r.key()
        if ver >= 0x1000: d["rate"] = r.f32(); d["goal"] = r.f32()
        if ver >= 0x1001: r.skip(4 + 0x200)
        if ver >= 0x1003: d["insertFlag"] = r.u32()
        if ver > 0x1003: d["smooth"] = r.f32()
    else:
        raise ValueError("insert type %d" % typ)
    return d


def parse_set(res):
    r = R(res)
    ver = r.u32()
    s = {"version": ver, "inserts": [], "tags": set(), "aux": {}, "auxrm": set()}
    while True:
        tag = r.u16()
        if tag == 0: break
        s["tags"].add(tag)
        if tag in (1, 23): r.skip(4 + 24)
        elif tag == 2: s["volume"] = r.i32()
        elif tag == 4: s["group"] = r.u32()
        elif tag == 5: s["parent"] = r.key()
        elif tag == 6: s["fileCount"] = r.u32()
        elif tag == 7:
            m = r.u32(); s["mode"] = 0 if m == 8 else m
        elif tag == 8: s["loopBegin"] = r.u32()
        elif tag == 9: s["loopEnd"] = r.u32()
        elif tag == 10: s["loopCount"] = r.i32()
        elif tag == 11: s["modeFlags"] = r.u32()
        elif tag in (12, 13): r.skip(4)
        elif tag == 14: s["prioScale"] = r.f32()
        elif tag == 15: s["priority"] = r.u16()
        elif tag == 16: s["playMax"] = r.u16()
        elif tag == 17: s["limitation"] = r.u32()
        elif tag == 18:
            v = r.u32()
            s["inserts"].append(parse_insert(r, v & 0xFFFF, v >> 16, ver))
        elif tag == 19: r.skip(4)
        elif tag == 20:
            slot = r.u32() & 0xFFFF; sv = r.u32(); fl = r.u32(); lvl = r.i32()
            if sv < 2: r.skip(4)
            r.u32()
            if sv < 2: r.skip(4)
            s["aux"][slot] = (fl, lvl, sv)
        elif tag == 21: s["auxrm"].add(r.u32() & 0xFFFF)
        elif tag == 22: s["flags"] = r.u16() & 0x3F9C
        elif tag == 24: s["category"] = r.u32()
        elif tag == 25: r.skip(4)
        elif tag == 26: s["curveKey"] = r.u32()
        elif tag == 27: s["microMask"] = r.u32()
        elif tag == 28: r.skip(8)
        else: raise ValueError("tag %d" % tag)
    s["refs"] = [(x.key, x.role) for x in res.refs if x.resolved_by_loader and x.role != 3]
    return s


def inherit(sets, k, depth=0):
    """Effective fields of set k with parents' fields for tags not set."""
    s = sets[k]
    eff = {}
    chain = [s]
    cur = s
    while cur.get("parent") in sets and len(chain) < 12:
        cur = sets[cur["parent"]]
        chain.append(cur)
    for f in ("mode", "loopBegin", "loopEnd", "loopCount", "modeFlags", "volume", "group", "priority", "playMax",
              "limitation", "category", "flags", "microMask", "prioScale"):
        for c in chain:
            if f in c:
                eff[f] = c[f]; break
    ins = {}
    for c in chain:
        for i in c["inserts"]:
            ins.setdefault(i["type"], []).append(i)
    eff["inserts"] = ins
    aux = {}
    for slot in range(4):
        for ci, c in enumerate(chain):
            if slot in c["aux"]:
                aux[slot] = c["aux"][slot]; break
            if slot in c["auxrm"]:
                break
    eff["aux"] = aux
    eff["chain"] = len(chain)
    return eff


t = time.time()
exts = collections.defaultdict(list)
for k in files:
    exts[ext(k)].append(k)
sets, bad = {}, []
for k in exts["set"]:
    try:
        sets[k] = parse_set(load(k))
    except Exception as ex:
        bad.append((k, name(k), repr(ex)))
print("sets", len(sets), "bad", len(bad), bad[:5], time.time() - t)

smps = {}
for k in exts["smp"]:
    res = load(k); r = R(res)
    d = {"ver": r.u32(), "n": r.u32()}
    if d["ver"] >= 1: d["flags"] = r.u16()
    d["mode"] = 0
    if d["ver"] >= 2:
        d["mode"] = r.u32()
        if d["mode"] == 1:
            d["chances"] = [r.u16() for _ in range(d["n"])]
            if d["ver"] > 2: d["history"] = r.u8()
        elif d["mode"] == 2:
            d["var"] = r.u16()
            if d["ver"] > 5: d["follow"] = r.u32()
            d["vals"] = [r.u8() for _ in range(d["n"])]
    d["children"] = [(x.key, x.role) for x in res.refs if x.flags == 1]
    smps[k] = d
snks = {}
for k in exts["snk"]:
    res = load(k)
    snks[k] = [(x.key, x.role) for x in res.refs if x.resolved_by_loader]
print("smp", len(smps), "snk", len(snks), time.time() - t)

# scene mixes: tag walk
smxs = {}


def smx_parse(res):
    r = R(res)
    cnt = r.u16(); ver = r.u16()
    m = {"ver": ver, "tags": collections.Counter(), "groupInserts": collections.Counter(), "aux": {}, "complete": False,
         "flags": None, "nearfar": False, "groups": {}, "auxsend_groups": collections.Counter(), "override": 0, "autoduck": 0,
         "mixfiles": 0, "excl": 0, "auxtypes": {}}

    def aux_send():
        v = r.u32(); fl = r.u32(); lvl = r.i32()
        if v < 2: r.skip(4)
        r.u32()
        if v < 2: r.skip(4)
        return fl
    def group():
        v = r.u32(); gid = r.u32(); out = r.u32(); lvl = r.i32(); n = r.u32()
        for i in range(n):
            t = r.u32()
            if t == 0:
                iv = r.u32()
                if iv: r.skip(24)
            elif t == 1:
                iv = r.u32(); r.skip(4)
            elif t == 2:
                iv = r.u32()
                if iv: r.skip(16)
            elif t == 3:
                iv = r.u32()
                if not iv: return None
            else:
                continue
            m["groupInserts"][t] += 1
        sends = []
        for a in range(4):
            if r.u32(): aux_send(); sends.append(a)
        flags = r.u32() if v else 0
        m["groups"][gid] = (lvl, out, sends, flags)
        for a in sends: m["auxsend_groups"][a] += 1
        if flags & 1: m["override"] += 1
        return True
    while r.left() >= 4:
        tag = r.u32()
        m["tags"][tag] += 1
        if tag == 3:
            slot = r.u32(); typ = r.u32(); m["auxtypes"][slot] = typ
            # inner stream: only types 0/1 sized
            ok = True
            while True:
                if r.left() < 4: ok = False; break
                it = r.u32()
                if it == 0xFFFFFFFF: break
                iv = r.u32()
                if typ == 1:
                    if it == 0xEA52: pass
                    elif it == 0xEA54: r.skip((10 + (iv != 0)) * 4)
                    elif it == 0xEA55:
                        if iv != 3: ok = False; break
                        r.skip(13 * 4)  # words count (reverb words); fixed 0xD? see below
                    elif it == 0xEA56:
                        if iv != 2: ok = False; break
                        r.skip(19 * 4)
                    elif it == 0xEA57: pass
                    else: ok = False; break
                elif typ == 0:
                    if it == 0xEA52: pass
                    elif it == 0xEA54: r.skip((4 + (iv != 0)) * 4)
                    elif it == 0xEA55: pass
                    elif it == 0xEA56:
                        if iv != 0: ok = False; break
                        r.skip(39 * 4)
                    elif it == 0xEA57: r.skip(12)
                    else: ok = False; break
                else:
                    ok = False; break
            if not ok: break
        elif tag == 0:
            r.skip(20)
        elif tag == 1:
            r.skip(8)
            if ver < 0x1001: r.skip(8)
            else: aux_send()
        elif tag in (4, 5):
            r.skip(4)
            if ver > 0x1001: r.skip(4)
        elif tag in (6, 7, 9): r.skip(4)
        elif tag == 8:
            r.skip(4)
            if group() is None: break
        elif tag == 10:
            n = r.u32(); sz = r.u32(); r.skip(n * sz)
        elif tag == 11: r.skip(r.u32() * 4)
        elif tag == 12: m["flags"] = r.u16()
        elif tag == 13: m["nearfar"] = True; r.skip(8)
        elif tag == 14: n = r.u32(); m["excl"] = n; r.skip(n * 4)
        elif tag in (15, 16): r.skip(4)
        elif tag == 17: n = r.u32(); m["mixfiles"] = n; r.skip(n * 8)
        elif tag == 18: m["override"] += r.u32()
        elif tag == 20: m["autoduck"] = r.u32()
        elif tag == 0xFFFFFFFF: m["complete"] = True; break
        else: break
    m["refs"] = [(x.key, x.role) for x in res.refs]
    return m


for k in exts["smx"]:
    try:
        smxs[k] = smx_parse(load(k))
    except Exception as ex:
        smxs[k] = {"err": repr(ex)}
print("smx", len(smxs), sum(1 for v in smxs.values() if v.get("complete")), time.time() - t)

pickle.dump({"sets": sets, "smps": smps, "snks": snks, "smxs": smxs, "bad": bad,
             "names": {k: name(k) for k in list(sets) + list(smps) + list(snks) + list(smxs)}},
            open(S + "/census_parsed.pkl", "wb"))
