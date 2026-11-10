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

ARGS = ["--wog", "M01M02_SafeHouseSUBtoSafeHouseSAS1", "--start", "3.99,5,55.5,-90",
        "--zplace", "Roaming_01,3.6,9.2,55.5,60", "--input", "900 .", "--every", "1", "--zombie", "Roaming", "--melee"]


def run(folder):
    result = subprocess.run([*HEADLESS, str(DATA), *ARGS], cwd=ROOT, text=True, errors="replace",
                            env={**os.environ, "ZD_SAVE_DIR": str(folder), "ZD_CONFIG_DIR": str(folder / "config")},
                            stdout=subprocess.PIPE, stderr=subprocess.PIPE)
    assert result.returncode == 0, result.stderr[-1500:]
    return result.stdout


def main():
    with tempfile.TemporaryDirectory(prefix="zd-grab-exclusive-") as scratch:
        log = run(Path(scratch))
    pafs = [int(m[1]) for m in re.finditer(r"^\s*(\d+)\s+[\d.]+ paf to \S+ type 0x1008001 ", log, re.M)]
    # the zombie that grabs: its brain's grab behaviour (0x39) with the paired action (0x3D) running
    grab = {}
    for m in re.finditer(r"^\s*(\d+)\s+[\d.]+ zombie (\S+) .*beh \[[^\]]*\b39\b[^\]]*\b3D\b", log, re.M):
        grab.setdefault(m[2], []).append(int(m[1]))
    assert grab, "no zombie grabbed the player"
    starts = sorted(min(frames) for frames in grab.values())
    first = starts[0]
    # the grab ends with the bite that kills (the player's health 0) in this fixture
    dead = re.search(r"^\s*(\d+)\s+[\d.]+ melee hp 0\.000/", log, re.M)
    end = int(dead[1]) if dead else 10 ** 9
    inside = [frame for frame in pafs if first <= frame <= end]
    assert not inside, f"a punch landed during the grab (frames {inside}, grab {first}..{end}, all pafs {pafs})"
    assert len(pafs) >= 2, f"the fixture should have the zombies' punches first: {pafs}"
    print(f"ok  grab: pafs at frames {pafs}; the grab ran from frame {first} with no punch inside it")
    # one zombie holds the pair at a time: the second grab, when there is one, starts after the first ended
    for other in starts[1:]:
        assert other > first, "two grabs started together"
    return 0


if __name__ == "__main__":
    try:
        sys.exit(main())
    except (AssertionError, OSError) as error:
        print(f"FAIL {error}", file=sys.stderr)
        sys.exit(1)
