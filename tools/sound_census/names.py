"""Sound census, step 4: names of the sets / mixes / kits behind each rare feature (reads census_parsed.pkl and census_graph.pkl).
"""
import os, sys
from pathlib import Path
sys.path.insert(0, str(Path(__file__).resolve().parent.parent))
DATA = os.environ.get("ZD_DATA", "references/app_339230/depot_339231/Data")
S = os.environ.get("ZD_CENSUS_OUT", "out/sound_census")
os.makedirs(S, exist_ok=True)
import pickle, collections, struct
exec(open(os.path.join(os.path.dirname(os.path.abspath(__file__)), "report.py")).read().split("# insert types (own + effective)")[0])


def names_of(pred, n=14):
    ks = [k for k in sets if pred(k)]
    ks.sort(key=lambda k: -setstates[k])
    return len(ks), [f"{P['names'][k]}({setstates[k]})" for k in ks[:n]]

print("type 27:", names_of(lambda k: 27 in eff[k]["inserts"], 25))
print("type 27 own:", sum(1 for k in sets if any(i["type"] == 27 for i in sets[k]["inserts"])))
print("type 2:", names_of(lambda k: 2 in eff[k]["inserts"]))
print("type 26:", names_of(lambda k: 26 in eff[k]["inserts"]))
print("type 3 (fade in):", names_of(lambda k: 3 in eff[k]["inserts"], 6))
print("type 29:", names_of(lambda k: 29 in eff[k]["inserts"], 6))
def has_user(kk, src):
    return any(8 <= t < 24 and any((i["flags"] & 0xFF) == src for i in lst) for t, lst in eff[kk]["inserts"].items())
for g in (3, 15, 18, 19, 22, 26, 20, 5, 6, 10, 1):
    print("global", g, names_of(lambda k: has_user(k, 0x13 + g), 10))
for ip in (0, 1, 9, 13, 15, 5):
    print("iparam", ip, names_of(lambda k: has_user(k, 3 + ip), 10))
print("vol3d per-axis curves:", names_of(lambda k: any(any(i.get("curves", [])) for i in eff[k]["inserts"].get(6, [])), 14))
print("time->child filt:", names_of(lambda k: any(8 <= t < 24 and any((i["flags"] & 0xFF) == 1 and ((i["flags"] >> 8) & 0xFF) in (3, 4) for i in lst) for t, lst in eff[k]["inserts"].items()), 10))
print("targets send:", names_of(lambda k: any(8 <= t < 24 and any(((i["flags"] >> 8) & 0xFF) in (5, 6, 7, 8) for i in lst) for t, lst in eff[k]["inserts"].items()), 10))
print("target per-voice 0x12:", names_of(lambda k: any(8 <= t < 24 and any(((i["flags"] >> 8) & 0xFF) == 0x12 for i in lst) for t, lst in eff[k]["inserts"].items()), 10))
print("us_Flags 0x2004/0x2000/0x1000/0x800/0x200/0x300:")
for f in (0x2004, 0x2000, 0x1000, 0x800, 0x200, 0x300, 0x8, 0x18, 0x2008, 0x1300):
    print("  ", hex(f), names_of(lambda k: eff[k].get("flags", 0) == f, 6))
print("micro mask 4:", names_of(lambda k: eff[k].get("microMask") == 4, 8))
print("micro mask 0x80000004:", names_of(lambda k: eff[k].get("microMask") == 0x80000004, 8))
print("limitation 3:", names_of(lambda k: eff[k].get("limitation") == 3))
print("limitation 2:", names_of(lambda k: eff[k].get("limitation") == 2, 15))
print("modeFlags & 0x100 mode5/6:", names_of(lambda k: eff[k].get("modeFlags", 0) & 0x100 and eff[k].get("mode") in (5, 6), 10))
# smx incomplete and tag 19
for k, v in smxs.items():
    if not v.get("complete"):
        print("incomplete smx:", P["names"][k], dict(v["tags"]) if "tags" in v else v)
print("autoDucking mixes:", [P["names"][k] for k, v in smxs.items() if v.get("autoduck")])
print("override mixes:", [P["names"][k] for k, v in smxs.items() if v.get("override")])
print("tag19 mixes:", [P["names"][k] for k, v in smxs.items() if v.get("tags", {}).get(19)])
print("mixfiles mixes:", [P["names"][k] for k, v in smxs.items() if v.get("mixfiles")])
print("excluded mixes:", [P["names"][k] for k, v in smxs.items() if v.get("excl")])
print("group insert type 0/2 mixes:", [(P["names"][k], dict(v["groupInserts"])) for k, v in smxs.items() if any(t != 1 for t in v.get("groupInserts", {}))])
# kits: locator modes 2-4 with the objects' states count
ok = {k: v for k, v in kits.items() if "err" not in v}
for lm in (2, 3, 4):
    ks = [k for k, v in ok.items() if v.get("locMode") == lm]
    print("loc mode", lm, len(ks), [P["names"].get(k, G["names"].get(k)) for k in ks[:25]])
print("loc mode 1 (follow):", [G["names"][k] for k, v in ok.items() if v.get("locMode") == 1][:25])
# kits with play mode 5/6 vs object states
print("mode 3 kits:", [G["names"][k] for k, v in ok.items() if v["playMode"] & 0xFF == 3][:20])
print("mode 7 kits stopMode:", [(G["names"][k], hex(v.get("stopMode", 0))) for k, v in ok.items() if v["playMode"] & 0xFF == 7])
