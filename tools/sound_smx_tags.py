"""Scene-mix (.smx) tag walker: the tags 3..20 of every shipped scene mix read straight from the data, with the
exe's loader (0x5EA460) as the model, independent of the engine's parser (Sound/SLib/Resources/Smx.cpp).

    ZD_DATA=... python tools/sound_smx_tags.py                 # the table of every mix's tags
    ZD_DATA=... python tools/sound_smx_tags.py --json          # the same as JSON (used by the checks)
    ZD_DATA=... python tools/sound_smx_tags.py NAME...         # only the mixes whose name contains NAME

A mix that the walk cannot size (an aux preset class other than 0, 1 or 3, a group insert the factory
0x5F24D0 does not know) has "complete": false.
"""
import collections
import json
import os
import struct
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
from zombi.bfz import BfzLibrary  # noqa: E402
from zombi.resource import Resource  # noqa: E402


class Walker:
    def __init__(self, res):
        self.res = res
        self.d = res.data
        self.p = 0

    def u16(self):
        v = struct.unpack_from("<H", self.d, self.p)[0]
        self.p += 2
        return v

    def u32(self):
        v = struct.unpack_from("<I", self.d, self.p)[0]
        self.p += 4
        return v

    def i32(self):
        v = struct.unpack_from("<i", self.d, self.p)[0]
        self.p += 4
        return v

    def f32(self):
        v = struct.unpack_from("<f", self.d, self.p)[0]
        self.p += 4
        return v

    def key(self):
        """A key read through the reference table (0x5E62B0): the table's key when one points at this offset."""
        at = self.p
        v = self.u32()
        for r in self.res.refs:
            if r.flags & 0x10000000 and r.role == at:
                return r.key
        return v

    def left(self):
        return len(self.d) - self.p


def aux_send(w):
    version = w.u32()
    flags = w.u32()
    level = w.i32()
    if version < 2:
        w.p += 4
    w.u32()
    if version < 2:
        w.p += 4
    return flags


def group(w, mix):
    version = w.u32()
    gid = w.u32()
    out = w.u32()
    level = w.i32()
    inserts = []
    for _ in range(w.u32()):
        t = w.u32()
        v = None
        words = []
        if t == 0:
            v = w.u32()
            if v:
                words = [w.f32() for _ in range(6)]
        elif t == 1:
            v = w.u32()
            words = [w.u32()]
            if not v:
                words = [5000]
        elif t == 2:
            v = w.u32()
            if v:
                words = [w.u32() for _ in range(4)]
        elif t == 3:
            v = w.u32()
            if not v:
                return False
        else:
            continue
        inserts.append({"type": t, "version": v, "words": words})
    sends = []
    for a in range(4):
        if w.u32():
            aux_send(w)
            sends.append(a)
    flags = w.u32() if version else 0
    mix["groups"][gid] = {"level": level, "output": out, "sends": sends, "flags": flags, "inserts": inserts}
    return True


def walk(res, names):
    w = Walker(res)
    count = w.u16()
    version = w.u16()
    mix = {"version": version, "groups": {}, "complete": False, "tags": collections.Counter(), "excluded": [],
           "files": [], "overriding": 0, "ducking": 0, "param_volume": None, "flags": None, "priority": 0x80,
           "time": 0.0, "nearfar": None, "in_time": 0.0, "out_time": 0.0}
    while w.left() >= 4:
        tag = w.u32()
        mix["tags"][tag] += 1
        if tag == 3:
            slot, typ = w.u32(), w.u32()
            ok = True
            while typ != 3:  # class 3 (0x5F7840, no effect): its Load reads nothing, the walk goes on
                if w.left() < 4:
                    ok = False
                    break
                it = w.u32()
                if it == 0xFFFFFFFF:
                    break
                iv = w.u32()
                if typ == 1:
                    if it == 0xEA52:
                        pass
                    elif it == 0xEA54:
                        w.p += (10 + (iv != 0)) * 4
                    elif it == 0xEA55 and iv == 3:
                        w.p += 13 * 4
                    elif it == 0xEA56 and iv == 2:
                        w.p += 19 * 4
                    elif it == 0xEA57:
                        pass
                    else:
                        ok = False
                        break
                elif typ == 0:
                    if it in (0xEA52, 0xEA55):
                        pass
                    elif it == 0xEA54:
                        w.p += (4 + (iv != 0)) * 4
                    elif it == 0xEA56 and iv == 0:
                        w.p += 39 * 4
                    elif it == 0xEA57:
                        w.p += 12
                    else:
                        ok = False
                        break
                else:
                    ok = False
                    break
            if not ok:
                break
        elif tag == 0:
            w.p += 20
        elif tag == 1:
            w.p += 8
            if version < 0x1001:
                w.p += 8
            else:
                aux_send(w)
        elif tag in (4, 5):
            k = w.key()
            if version > 0x1001:
                mix["in_time" if tag == 4 else "out_time"] = w.f32()
        elif tag == 6:
            mix["priority"] = w.u32()
        elif tag == 7:
            w.key()
        elif tag == 8:
            w.u32()
            if not group(w, mix):
                break
        elif tag == 9:
            mix["time"] = w.f32()
        elif tag == 10:
            n, sz = w.u32(), w.u32()
            w.p += n * sz
        elif tag == 11:
            n = w.u32()
            w.p += n * 4
        elif tag == 12:
            mix["flags"] = w.u16()
        elif tag == 13:
            mix["nearfar"] = (w.f32(), w.f32())
        elif tag == 14:
            n = w.u32()
            mix["excluded"] = [w.key() for _ in range(n)]
        elif tag in (15, 16):
            w.p += 4
        elif tag == 17:
            n = w.u32()
            mix["files"] = [(w.key(), w.i32()) for _ in range(n)]
        elif tag == 18:
            mix["overriding"] = w.u32()
        elif tag == 19:
            # 0x5F7250: u32 version (0), six u32 (fields 0, 1, 2, 3, 5, 4), a curve key
            v = w.u32()
            f = [w.u32() for _ in range(4)]
            f5 = w.u32()
            f4 = w.u32()
            curve = w.key()
            mix["param_volume"] = {"version": v, "mode": f[0], "mute": f[1], "source": f[2],
                                   "smooth": struct.unpack("<f", struct.pack("<I", f[3]))[0], "f4": f4, "f5": f5,
                                   "curve": curve}
        elif tag == 20:
            mix["ducking"] = w.u32()
        elif tag == 0xFFFFFFFF:
            mix["complete"] = True
            break
        else:
            break
    mix["tags"] = dict(mix["tags"])
    return mix


def load_all(data):
    lib = BfzLibrary(data)
    files = {}
    for a in lib.archives:
        for e in a.entries:
            files.setdefault(e.key, (a, e))

    def name(k):
        return files[k][1].name if k in files else "%08X" % k

    out = {}
    for k, (a, e) in files.items():
        if not e.name.lower().endswith(".smx"):
            continue
        d = a.read(e)
        s1, s1b, s2 = struct.unpack_from("<3I", d, 0)
        out[e.name] = walk(Resource(d[:0x20 + s1 + s2]), name)
        out[e.name]["key"] = "%08X" % k
        out[e.name]["excluded_names"] = [name(x) for x in out[e.name]["excluded"]]
        out[e.name]["file_names"] = [(name(x), lv) for x, lv in out[e.name]["files"]]
    return out


def main():
    data = os.environ.get("ZD_DATA", "references/app_339230/depot_339231/Data")
    args = [a for a in sys.argv[1:] if not a.startswith("--")]
    mixes = load_all(data)
    if "--json" in sys.argv:
        print(json.dumps({n: m for n, m in mixes.items() if not args or any(a.lower() in n.lower() for a in args)},
                         indent=1, sort_keys=True))
        return
    for n in sorted(mixes, key=str.lower):
        if args and not any(a.lower() in n.lower() for a in args):
            continue
        m = mixes[n]
        extra = []
        if m["excluded"]:
            extra.append("excluded %d" % len(m["excluded"]))
        if m["files"]:
            extra.append("files %d" % len(m["files"]))
        if m["overriding"]:
            extra.append("overriding")
        if m["ducking"]:
            extra.append("ducking")
        if m["param_volume"]:
            extra.append("param_volume src %#x curve %08X" % (m["param_volume"]["source"], m["param_volume"]["curve"]))
        print("%-60s %s v%#x %s %s" % (n, m["key"], m["version"], "complete" if m["complete"] else "INCOMPLETE",
                                       ", ".join(extra)))
        if args:
            print(json.dumps(m, indent=1, sort_keys=True, default=str))


if __name__ == "__main__":
    main()
