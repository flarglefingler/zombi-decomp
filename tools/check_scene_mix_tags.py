#!/usr/bin/env python3
"""The scene mixes' tags 14, 17, 18, 19 and 20 as the engine's parser holds them, against an independent walk of the data
(tools/sound_smx_tags.py, written from the exe's loader 0x5EA460).

Before the object of tag 19 (0x5F7250, 0x1C bytes) was sized, three mixes (the heavy rain's, the rain objects', the radio
music's dip) stopped at it and lost the tags after it, and the project mix stopped at its tag 3 (four slots of the no-effect
class 3, whose Load reads nothing): 116 of 120 mixes came out complete, now all 120 do. The line for each mix is
compared whole: the excluded keys, the per-file keys and levels, the overriding flag, the exclusive-ducking flag, the
fields of tag 19 and the group count.
"""

import os
from pathlib import Path
import re
import subprocess
import sys

from check_saves import DATA, ROOT

sys.path.insert(0, str(Path(__file__).resolve().parent))
import sound_smx_tags  # noqa: E402

SOUND = Path(os.environ.get("ZD_SOUND", ROOT / "engine/build/zd_sound"))


def engine_lines():
    result = subprocess.run([str(SOUND), str(DATA), "--scan-mix-tags"], cwd=ROOT, capture_output=True, text=True,
                            errors="backslashreplace")
    assert result.returncode == 0, result.stderr + result.stdout
    lines = {}
    for line in result.stdout.splitlines():
        m = re.match(r"(.+?\.smx) (?:complete=|unreadable)", line)
        if m:
            lines[m.group(1)] = line
    return lines


def expected_line(name, m):
    keys = ",".join("%08X" % k for k in m["excluded"])
    files = ",".join("%08X:%d" % (k, lv) for k, lv in m["files"])
    pv = m["param_volume"]
    extra = ""
    if pv:
        extra = " paramVolume=%u,%u,%u,%.6g,%.6g,%.6g,%08X" % (pv["mode"], pv["mute"], pv["source"], pv["smooth"],
                                                                 struct_f(pv["f4"]), struct_f(pv["f5"]), pv["curve"])
    return "excluded=[%s] files=[%s] overriding=%u ducking=%u%s groups=%d" % (
        keys, files, m["overriding"], m["ducking"], extra, len(m["groups"]))


def struct_f(word):
    import struct
    return struct.unpack("<f", struct.pack("<I", word))[0]


def main():
    mixes = sound_smx_tags.load_all(str(DATA))
    engine = engine_lines()
    assert len(engine) == len(mixes) == 120, (len(engine), len(mixes))
    bad = 0
    for name, m in sorted(mixes.items()):
        line = engine.get(name, "")
        if "complete=%d" % (1 if m["complete"] else 0) not in line:
            print("FAIL %s: complete (engine line: %s)" % (name, line[:100]))
            bad += 1
            continue
        want = expected_line(name, m)
        if want not in line:
            print("FAIL %s:\n  want %s\n  got  %s" % (name, want, line))
            bad += 1
    assert bad == 0, "%d mixes differ" % bad
    complete = sum(1 for line in engine.values() if " complete=1 " in line)
    assert complete == 120, "%d of 120 mixes parse to their end" % complete
    print("ok  all 120 scene mixes parse to their end tag and their tags 14, 17, 18, 19 and 20 match the data")
    with_pv = [n for n, m in mixes.items() if m["param_volume"]]
    assert sorted(with_pv) == ["Amb_Sfx_RainObject_Smx.smx", "Music_MusicOff_MusicRadioVolumeDrecrease.smx",
                               "SMX_HeavyRain_No3DVol.smx"], with_pv
    for n in with_pv:
        assert mixes[n]["ducking"] or n == "SMX_HeavyRain_No3DVol.smx"
        assert "ducking=%u" % mixes[n]["ducking"] in engine[n]
    print("ok  tag 19 is in 3 mixes (the rain objects', the heavy rain's, the radio music's dip); what follows it is read")
    ducking = sorted(n for n, m in mixes.items() if m["ducking"])
    assert len(ducking) == 13, ducking
    print("ok  13 mixes carry the exclusive-ducking flag (11 before tag 19 was sized, 2 more behind it)")
    excluded = sorted(n for n, m in mixes.items() if m["excluded"])
    files = sorted(n for n, m in mixes.items() if m["files"])
    assert excluded == ["Amb_Sfx_Chill_ClimGasStation_SMX.smx", "Focus_Chill.smx"], excluded
    assert len(files) == 15, files
    print("ok  2 mixes list excluded files and 15 give per-file levels")


if __name__ == "__main__":
    main()
