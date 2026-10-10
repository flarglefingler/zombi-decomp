#!/usr/bin/env python3
"""The shipped ambience sources at two streamed crossings and a sound-field walk."""

import os
from pathlib import Path
import re
import subprocess
import sys
import tempfile


ROOT = Path(__file__).resolve().parent.parent
DATA = Path(os.environ.get("ZD_DATA", ROOT / "references/app_339230/depot_339231/Data"))
PLAYER = Path(os.environ.get("ZD_PLAYER", ROOT / "engine/build/zd_player"))
SOUND = Path(os.environ.get("ZD_SOUND", ROOT / "engine/build/zd_sound"))
COUNT = re.compile(r"(?:^|\s)ambient sources \d+$")


def run(tool, *args, sound_log=False):
    with tempfile.TemporaryDirectory(prefix="zd-ambience-save-") as save_dir:
        env = {**os.environ, "ZD_SAVE_DIR": save_dir}
        if sound_log:
            env["ZD_SND_LOG"] = "1"
        p = subprocess.run([str(tool), str(DATA), *args], cwd=ROOT,
                           env=env, text=True, capture_output=True)
    if p.returncode:
        raise AssertionError(f"{tool.name} exited {p.returncode}: {p.stderr[-1200:]}")
    return p.stdout, p.stderr


def snapshots(log):
    states = []
    current = None
    for line in log.splitlines():
        if COUNT.search(line):
            current = []
            states.append(current)
        elif current is not None and "ambient source " in line:
            current.append(line.split("ambient source ", 1)[1])
    return states


def bed(state):
    return sorted(s for s in state if s.startswith("field ") and " L0 " in s)


def require_transition(label, log, before, after):
    states = snapshots(log)
    first = next((bed(s) for s in states if any(before in x for x in bed(s))), None)
    last = next((bed(s) for s in reversed(states) if any(after in x for x in bed(s))), None)
    assert first and last, f"{label}: missing initial or destination bed"
    assert all(before not in x for x in last), f"{label}: old bed persists at destination: {last}"
    print(f"{label}: before {', '.join(first)}")
    print(f"{label}: after  {', '.join(last)}")
    return states


def main():
    assert DATA.is_dir() and PLAYER.is_file() and SOUND.is_file(), "provide ZD_DATA, ZD_PLAYER and ZD_SOUND"
    forward, forward_log = run(PLAYER, "--wog", "M01M02_SafeHouseSUBtoSafeHouseSAS1", "--start", "-34.17,-50.4,60.9,270",
                               "--input", "30 .;2 E;240 .;2 Enter;120 .", "--every", "120", "--sound-sources", "--flow",
                               sound_log=True)
    assert "flow level change:" in forward and "loading M02_SupermarketSAS1.wog loaded" in forward
    require_transition("Safe House -> Supermarket", forward, "Amb_SafeHouse_Subway_Hall.set",
                       "Amb_Bricklane_Supermarket_Int_Subway_SmallRoom.set")
    assert forward_log.count("plays Amb_Bricklane_Supermarket_Int_Subway_SmallRoom.set") == 1, \
        "the retained Supermarket field restarted on same-area DynLoading"

    reverse, reverse_log = run(PLAYER, "--wog", "M02_SupermarketSAS1", "--start", "-120.5,63,-4.25,180",
                               "--input", "2 E;240 .;2 Enter;90 .", "--every", "120", "--sound-sources", "--flow",
                               sound_log=True)
    assert "flow level change:" in reverse and "loading M01M02_SafeHouseSAS1.wog loaded" in reverse
    require_transition("Supermarket -> Safe House", reverse, "Amb_Bricklane_OpenStreet_Day_Lp.set",
                       "Amb_SafeHouse_Subway_Hall.set")
    assert reverse_log.count("plays Amb_SafeHouse_Subway_Hall.set") == 1, \
        "the retained Safe House field restarted on same-area DynLoading"

    walk, _ = run(SOUND, "--wog", "M04M05_FrontGatestoFrontSwamp", "--path",
                  "-35,3,1.6;-90,-38,-3;-101.7,-44.409,-4.4;-110,-44,-4.4", "--seconds", "4",
                  "--probe-sources", "--render", "/tmp/zdecomp-regress-ambience-gates-swamp.wav")
    states = require_transition("Front Gates -> Swamp", walk, "Amb_Buckingam_Ext.set", "Amb_Buckingham_Swamp.set")
    overlap = next((bed(s) for s in states if any("Amb_Buckingham_Crypt.set" in x for x in bed(s))
                    and any("Amb_Buckingham_Swamp.set" in x for x in bed(s))), None)
    assert overlap, "Front Gates -> Swamp: the crypt/swamp bind never blended both beds"
    print(f"Front Gates -> Swamp bind: {', '.join(overlap)}")


if __name__ == "__main__":
    try:
        main()
    except (AssertionError, OSError) as error:
        print(f"FAIL {error}", file=sys.stderr)
        sys.exit(1)
