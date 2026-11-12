"""Sound census, step 3: the report (insert types, user-insert sources and targets, filter flags, play modes, limits, scene-mix
tags, kit modes and localizers, each by unique resources, reached resources and level states). Prints to stdout.
"""
import os, sys
from pathlib import Path
sys.path.insert(0, str(Path(__file__).resolve().parent.parent))
DATA = os.environ.get("ZD_DATA", "references/app_339230/depot_339231/Data")
S = os.environ.get("ZD_CENSUS_OUT", "out/sound_census")
os.makedirs(S, exist_ok=True)
import pickle, collections, sys, json
P = pickle.load(open(S + "/census_parsed.pkl", "rb"))
G = pickle.load(open(S + "/census_graph.pkl", "rb"))
sets, smps, snks, smxs = P["sets"], P["smps"], P["snks"], P["smxs"]
kits, reach, ext, names = G["kits"], G["reach"], G["ext"], G["names"]
nst = len(reach)


def inherit(k):
    s = sets[k]
    chain = [s]; cur = s
    while cur.get("parent") in sets and len(chain) < 12:
        cur = sets[cur["parent"]]; chain.append(cur)
    eff = {}
    for f in ("mode", "loopCount", "modeFlags", "volume", "group", "priority", "playMax", "limitation", "category", "flags",
              "microMask"):
        for c in chain:
            if f in c: eff[f] = c[f]; break
    ins = collections.defaultdict(list)
    for c in chain:
        for i in c["inserts"]:
            ins[i["type"]].append(i)
    eff["inserts"] = ins
    aux = {}
    for slot in range(4):
        for c in chain:
            if slot in c["aux"]: aux[slot] = c["aux"][slot]; break
            if slot in c["auxrm"]: break
    eff["aux"] = aux
    return eff


eff = {k: inherit(k) for k in sets}
# state-weight: states reaching each set
setstates = collections.defaultdict(int)
for w, rs in reach.items():
    for n in rs:
        if n in sets:
            setstates[n] += 1
reached_sets = {k for k in sets if setstates[k] > 0}
print("sets total", len(sets), "reached by >=1 of", nst, "states:", len(reached_sets))
wt = lambda ks: sum(1 for k in ks)  # count of sets


def states_with(pred):
    ks = [k for k in sets if pred(k)]
    ss = set()
    for w, rs in reach.items():
        for k in ks:
            if k in rs:
                ss.add(w); break
    return len(ks), len([k for k in ks if setstates[k]]), len(ss)


def report(title, preds):
    print("\n== " + title + "   (sets | reached sets | states reaching)")
    for label, pred in preds:
        a, b, c = states_with(pred)
        print(f"  {label:50s} {a:6d} {b:6d} {c:5d}")


# insert types (own + effective)
types = sorted({i["type"] for s in sets.values() for i in s["inserts"]})
report("insert type present (effective, with parents)", [(f"type {t}", (lambda t: lambda k: t in eff[k]["inserts"])(t)) for t in types])
# user inserts by source/target
usr = collections.Counter(); usrs = collections.defaultdict(set)
for k in sets:
    for t, lst in eff[k]["inserts"].items():
        if 8 <= t < 24:
            for i in lst:
                f = i["flags"]; key = (f & 0xFF, (f >> 8) & 0xFF)
                usr[key] += 1; usrs[key].add(k)
print("\n== user insert (source,target): instances | sets | reached sets")
srcname = lambda s: ("time" if s == 1 else "speed" if s == 2 else f"iparam{s-3}" if 3 <= s <= 18 else f"gparam{s-0x13}" if 0x13 <= s <= 0x32 else "distance" if s == 0x33 else str(s))
tgtname = {0: "none", 1: "volume", 2: "pitch", 3: "child filt 3", 4: "child filt 4", 5: "send0", 6: "send1", 7: "send2", 8: "send3", 9: "highpass", 0x11: "lowpass", 0x12: "per-voice"}
for key, n in sorted(usr.items(), key=lambda x: -x[1]):
    ks = usrs[key]
    print(f"  src {srcname(key[0]):10s} tgt {tgtname.get(key[1], hex(key[1])):12s} {n:6d} {len(ks):5d} {len([k for k in ks if setstates[k]]):5d}")
# user insert flag byte 2+ and versions
fl = collections.Counter(); vers = collections.Counter(); chm = collections.Counter()
for k in sets:
    for i in sets[k]["inserts"]:
        if 8 <= i["type"] < 24:
            fl[i["flags"] >> 16] += 1; vers[hex(i["ver"])] += 1
            chm[i.get("insertFlag", -1) & 0x1FF] += 1
print("\nuser flag bytes 2+ (flags>>16):", sorted(fl.items(), key=lambda x: -x[1])[:14])
print("user versions:", dict(vers)); print("user insertFlag low9 (channel mask):", sorted(chm.items(), key=lambda x: -x[1])[:8])
# user insert type id distribution (8..23)
ti = collections.Counter(i["type"] for s in sets.values() for i in s["inserts"] if 8 <= i["type"] < 24)
print("user insert slots 8..23 (own):", dict(sorted(ti.items())))
# global param readers
gp = collections.defaultdict(set); ip = collections.defaultdict(set)
for k in sets:
    for t, lst in eff[k]["inserts"].items():
        if 8 <= t < 24:
            for i in lst:
                s = i["flags"] & 0xFF
                if 0x13 <= s <= 0x32: gp[s - 0x13].add((k, (i["flags"] >> 8) & 0xFF))
                if 3 <= s <= 18: ip[s - 3].add((k, (i["flags"] >> 8) & 0xFF))
print("\nglobal params read by shipped user inserts: id: sets (targets)")
for g in sorted(gp):
    tg = collections.Counter(t for _, t in gp[g])
    print(f"  global {g:2d}: {len({k for k,_ in gp[g]}):5d} sets  targets {dict(tg)}")
print("instance params read: id: sets (targets)")
for g in sorted(ip):
    tg = collections.Counter(t for _, t in ip[g])
    print(f"  iparam {g:2d}: {len({k for k,_ in ip[g]}):5d} sets  targets {dict(tg)}")
# filter inserts
fil = collections.Counter()
for k in sets:
    for i in eff[k]["inserts"].get(24, []):
        fil[(i.get("insertFlag", 0) >> 28 & 0xF, i["ver"])] += 1
print("\nfilter insert (insertFlag top nibble, ver):", sorted(fil.items(), key=lambda x: -x[1])[:12])
fl2 = collections.Counter()
for k in sets:
    for i in eff[k]["inserts"].get(24, []):
        f = i.get("insertFlag", 0); fl2[f & 0xFFFFFFFF] += 1
print("filter insertFlag values:", [(hex(a), b) for a, b in sorted(fl2.items(), key=lambda x: -x[1])[:10]])
# volume3d
v3 = collections.Counter(); curv = 0
for k in sets:
    for i in eff[k]["inserts"].get(6, []):
        v3[hex(i["flags"])] += 1
        if any(i.get("curves", [])): curv += 1
print("\nvolume3d flags:", dict(v3), "with per-axis curves:", curv)
report("per-axis curves in volume3d", [("any curve key nonzero", lambda k: any(any(i.get("curves", [])) for i in eff[k]["inserts"].get(6, [])))])
# limitation, category, group, flags
print("\nlimitation:", dict(collections.Counter(eff[k].get("limitation", 0) for k in sets)))
print("category (top):", collections.Counter(hex(eff[k].get("category", 0)) for k in sets).most_common(10))
print("groups (bus ids) by sets:", sorted(collections.Counter(eff[k].get("group", -1) for k in sets).items()))
print("set us_Flags:", collections.Counter(hex(eff[k].get("flags", 0)) for k in sets).most_common(12))
print("micro mask:", collections.Counter(eff[k].get("microMask", -1) for k in sets).most_common(6))
print("aux slots used by sets:", {s: sum(1 for k in sets if s in eff[k]["aux"]) for s in range(4)})
print("aux send flags:", collections.Counter((s, v[0] & 0xFF) for k in sets for s, v in eff[k]["aux"].items()).most_common(12))
print("xfade nonzero:", sum(1 for k in sets if "curveKey" in sets[k]))
# play modes weighted by states
report("play mode (effective)", [(f"mode {m}", (lambda m: lambda k: eff[k].get("mode", 0) == m)(m)) for m in range(0, 10)])
report("loop count / mode flags bits", [("modeFlags & 0x100", lambda k: eff[k].get("modeFlags", 0) & 0x100), ("modeFlags & 8", lambda k: eff[k].get("modeFlags", 0) & 8)])
# smp
print("\nsmp modes:", collections.Counter(v["mode"] for v in smps.values()), "random history>0:", sum(1 for v in smps.values() if v.get("history", 0) > 0), "follow !=0:", sum(1 for v in smps.values() if v.get("follow", 0)))
print("smp versions:", collections.Counter(v["ver"] for v in smps.values()), "flags:", collections.Counter(hex(v.get("flags", 0)) for v in smps.values()).most_common(6))
smp_with_smx = sum(1 for v in smps.values() if any(r == 5 for _, r in v["children"]))
print("smp with a scene-mix child:", smp_with_smx)
# smx
print("\nsmx complete:", sum(1 for v in smxs.values() if v.get("complete")), "of", len(smxs), "incomplete:", [names[k] for k, v in smxs.items() if not v.get("complete")][:6])
tg = collections.Counter()
for v in smxs.values():
    for t in v.get("tags", {}): tg[t] += 1
print("smx tag presence (mixes):", {hex(t) if t > 100 else t: n for t, n in sorted(tg.items())})
print("smx group insert types:", sum((v.get("groupInserts", collections.Counter()) for v in smxs.values()), collections.Counter()))
print("smx group aux slots used (group counts):", sum((v.get("auxsend_groups", collections.Counter()) for v in smxs.values()), collections.Counter()))
print("smx aux effect types per slot:", collections.Counter((s, t) for v in smxs.values() for s, t in v.get("auxtypes", {}).items()))
print("smx mixes with override groups:", sum(1 for v in smxs.values() if v.get("override")), " autoDucking:", sum(1 for v in smxs.values() if v.get("autoduck")),
      " mixfiles:", sum(1 for v in smxs.values() if v.get("mixfiles")), " excluded:", sum(1 for v in smxs.values() if v.get("excl")),
      " nearfar:", sum(1 for v in smxs.values() if v.get("nearfar")))
print("smx flags:", collections.Counter(hex(v.get("flags") or 0) for v in smxs.values()).most_common(6))
# kits
ok = {k: v for k, v in kits.items() if "err" not in v}
print("\nkits:", len(kits), "parsed", len(ok), "errors", [(names[k], v["err"]) for k, v in kits.items() if "err" in v][:3])
print("kit play mode (low byte):", sorted(collections.Counter(v["playMode"] & 0xFF for v in ok.values()).items()))
print("kit playMode full (top):", collections.Counter(hex(v["playMode"]) for v in ok.values()).most_common(14))
print("kit stop mode:", sorted(collections.Counter(v.get("stopMode", 0) & 0xFF for v in ok.values()).items()))
print("kit stopMode full (top):", collections.Counter(hex(v.get("stopMode", 0)) for v in ok.values()).most_common(10))
print("kit limit kind (byte2) :", collections.Counter((v["playMode"] >> 16) & 0xFF for v in ok.values()))
print("kit localizer mode:", sorted(collections.Counter(v.get("locMode", -1) for v in ok.values()).items()))
print("kit localizer flag:", collections.Counter(v.get("locFlag", -1) for v in ok.values()).most_common(8))
print("kit useBank:", collections.Counter(v["useBank"] for v in ok.values()), "soundType:", collections.Counter(v.get("soundType") for v in ok.values() if not v["useBank"]))
print("kit maxInstance:", collections.Counter(v.get("maxInstance", 0) for v in ok.values()).most_common(6))
print("kit has play exec:", sum(1 for v in ok.values() if v.get("playExec")), " stop exec:", sum(1 for v in ok.values() if v.get("stopExec")))
kst = collections.defaultdict(int)
for w, rs in reach.items():
    for n in rs:
        if n in ok: kst[n] += 1
def kstates(pred):
    ks = [k for k, v in ok.items() if pred(v)]
    ss = set()
    for w, rs in reach.items():
        if any(k in rs for k in ks): ss.add(w)
    return len(ks), len([k for k in ks if kst[k]]), len(ss)
print("\n== kits (kits | reached kits | states reaching)")
for label, pred in [("play mode 1 zone", lambda v: v["playMode"] & 0xFF == 1), ("play mode 2 condition", lambda v: v["playMode"] & 0xFF == 2),
                    ("play mode 3", lambda v: v["playMode"] & 0xFF == 3), ("play mode 4", lambda v: v["playMode"] & 0xFF == 4), ("play mode 5", lambda v: v["playMode"] & 0xFF == 5),
                    ("play mode 6", lambda v: v["playMode"] & 0xFF == 6), ("play mode 7 mix state", lambda v: v["playMode"] & 0xFF == 7),
                    ("stop mode != 0", lambda v: v.get("stopMode", 0) & 0xFF != 0), ("limit kind 2 custom", lambda v: (v["playMode"] >> 16) & 0xFF == 2),
                    ("locMode != 0", lambda v: v.get("locMode", 0) != 0), ("locMode 1 follow", lambda v: v.get("locMode", 0) == 1),
                    ("locMode >= 3", lambda v: v.get("locMode", 0) >= 3), ("locFlag != 0", lambda v: v.get("locFlag", 0) != 0),
                    ("retrigger", lambda v: (v["playMode"] >> 24) == 1), ("negative play delay", lambda v: v.get("playDelay", 0) < 0),
                    ("maxInstance >1", lambda v: v.get("maxInstance", 0) > 1)]:
    print(f"  {label:30s} {kstates(pred)}")
# negative delay & custom limit (OT-0193/0200)
print("kits custom limit kind 2 and negative delay:", [names[k] for k, v in ok.items() if (v["playMode"] >> 16) & 0xFF == 2 and v.get("playDelay", 0) < 0][:10])
print("kits custom limit kind 2:", [names[k] for k, v in ok.items() if (v["playMode"] >> 16) & 0xFF == 2][:20])
print("kits mode 7:", [names[k] for k, v in ok.items() if v["playMode"] & 0xFF == 7][:20])
print("kits locMode>=3:", [(names[k], v.get("locMode")) for k, v in ok.items() if v.get("locMode", 0) >= 3][:20])
json.dump({"sets": len(sets)}, open(S + "/census_out.json", "w"))
