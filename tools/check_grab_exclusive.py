#!/usr/bin/env python3
"""One attacker at a time: a grab is not interrupted by another zombie's punch.

The zombie's hub (0x100B3160) calls 0x100DCF70 with itself before deciding any attack: the player may be
attacked only when it isn't held (+0xE4F), its grabber (+0xE50) and puncher (+0xE54) slots are free or this
zombie's, the last grab's invincibility (+0xE60) is over and its puppet takes pafs. A zombie that cannot waits in
reach (the branch after the attacks). So while one zombie prepares a punch, grabs or feeds, no other starts a
prepare, and the paf a punch sends (type 0x1008001) never lands in the middle of a grab's paired actions.

The subway's Roaming_00 and Roaming_01 (placed 4 m from the player) are both omniscient attackers; the player
stands still. Isolated saves and configuration.
"""
import os
from pathlib import Path
import re
import subprocess
import sys
import tempfile

ROOT = Path(__file__).resolve().parent.parent
DATA = Path(os.environ.get("ZD_DATA", ROOT / "references/app_339230/depot_339231/Data"))
from zombi_app import HEADLESS

# Roaming_01's places (x,y,z,yaw): the zombies' choice between a punch and a grab depends on the random
# draws, so a few layouts are walked; each must keep the rule, and some must reach a grab
PLACES = ["3.6,9.2,55.5,60", "3.0,9.0,55.5,60", "4.5,8.5,55.5,60"]


def run(folder, place):
    args = ["--wog", "M01M02_SafeHouseSUBtoSafeHouseSAS1", "--start", "3.99,5,55.5,-90", "--zplace", "Roaming_01," + place,
            "--input", "900 .", "--every", "1", "--zombie", "Roaming", "--melee"]
    result = subprocess.run([*HEADLESS, str(DATA), *args], cwd=ROOT, text=True, errors="replace",
                            env={**os.environ, "ZD_SAVE_DIR": str(folder), "ZD_CONFIG_DIR": str(folder / "config")},
                            stdout=subprocess.PIPE, stderr=subprocess.PIPE)
    assert result.returncode == 0, result.stderr[-1500:]
    return result.stdout


def grab_intervals(log):
    """Per zombie, the episodes in which its grab behaviour (0x39) is seen running (gaps up to 150 frames joined)."""
    frames = {}
    for m in re.finditer(r"^\s*(\d+)\s+[\d.]+ zombie (\S+) .*beh \[[^\]]*\b39\b", log, re.M):
        frames.setdefault(m[2], []).append(int(m[1]))
    runs = []
    for name, seen in frames.items():
        start = prev = seen[0]
        for frame in seen[1:]:
            if frame - prev > 150:  # the line is printed only now and then: a grab is one episode
                runs.append((name, start, prev))
                start = frame
            prev = frame
        runs.append((name, start, prev))
    return sorted(runs, key=lambda r: r[1])


def main():
    grabs = 0
    with tempfile.TemporaryDirectory(prefix="zd-grab-exclusive-") as scratch:
        for place in PLACES:
            log = run(Path(scratch), place)
            pafs = [int(m[1]) for m in re.finditer(r"^\s*(\d+)\s+[\d.]+ paf to \S+ type 0x1008001 ", log, re.M)]
            runs = grab_intervals(log)
            for name, start, end in runs:
                inside = [frame for frame in pafs if start <= frame <= end]
                assert not inside, f"{place}: a punch landed during {name}'s grab (frames {start}..{end}, pafs {pafs})"
            # one zombie grabs at a time
            for (n1, s1, e1), (n2, s2, e2) in zip(runs, runs[1:]):
                assert n1 == n2 or s2 > e1, f"{place}: {n1} and {n2} grabbed together ({s1}..{e1}, {s2}..{e2})"
            grabs += len(runs)
            print(f"ok  Roaming_01 at {place}: pafs at {pafs}, grabs {[(n[-12:], s, e) for n, s, e in runs]}, none with a punch inside")
    assert grabs, "no zombie grabbed the player in any layout"
    return 0


if __name__ == "__main__":
    try:
        sys.exit(main())
    except (AssertionError, OSError) as error:
        print(f"FAIL {error}", file=sys.stderr)
        sys.exit(1)
