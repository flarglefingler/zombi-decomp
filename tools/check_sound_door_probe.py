#!/usr/bin/env python3
"""The door shake's first-frame call into the sound system (SA-021, OT-0364): slib::ai vt+0x150(object, 0xFF).

rabbids::Door's shake (0x101563C0) latches +0x61C when a door shakes for the first time since its reset and calls
slib::ai vt+0x150 (0xC33640 -> 0x5CD200) with the door and the bone 0xFF: the sound system makes the door's keyed
propagation probe there and then (count 0, on the grace list), ahead of any sound that follows the door. In the Safe
House subway the roamer bashes its bathroom door (zombie_door_bash): at the frame of the door's first Shake sound the
number of keyed probes grows by one and so does the number waiting on the grace list, and a second shake of the same
door makes no second probe (the latch). `ZOMBI --headless --sound-keyed` prints a line whenever either number changes.

Uses the installed game Data and temporary save/config folders; nothing enters the repo.
"""

import os
import re
import subprocess
import sys
import tempfile
from pathlib import Path

from check_saves import DATA, ROOT
from zombi_app import HEADLESS

ARGS = ["--wog", "M01M02_SafeHouseSUBtoSafeHouseSAS1", "--start", "-11.0,-14.278,60.92,180", "--input", "2100 .",
        "--every", "30", "--zombie", "Roaming_00", "--omniscient", "Roaming_00", "--doors", "--sound", "--sound-keyed"]
SHAKE = re.compile(r"^\s*(\d+)\s+[\d.]+ sound (GPE_Door_\w+_Shake)\.set ", re.M)
KEYED = re.compile(r"^\s*(\d+)\s+[\d.]+ sound keyed probes (\d+), waiting (\d+)$", re.M)


def main():
    with tempfile.TemporaryDirectory(prefix="zd-door-probe-") as scratch:
        result = subprocess.run([*HEADLESS, str(DATA), *ARGS], cwd=ROOT, text=True, errors="backslashreplace",
                                env={**os.environ, "ZD_SAVE_DIR": scratch, "ZD_CONFIG_DIR": str(Path(scratch) / "config")},
                                stdout=subprocess.PIPE, stderr=subprocess.PIPE)
    assert result.returncode == 0, result.stderr[-2000:]
    shakes = [int(frame) for frame, _name in SHAKE.findall(result.stdout)]
    keyed = [(int(f), int(p), int(w)) for f, p, w in KEYED.findall(result.stdout)]
    assert len(shakes) >= 2, f"the bashed door shook {len(shakes)} times"
    first, second = shakes[0], shakes[1]
    before = [row for row in keyed if row[0] < first][-1]
    at_first = [row for row in keyed if row[0] == first]
    assert at_first, f"no change of the keyed probes at the first shake (frame {first}): {keyed}"
    assert at_first[-1][1:] == (before[1] + 1, before[2] + 1), (before, at_first)
    assert not [row for row in keyed if row[0] == second], f"the second shake (frame {second}) made a probe: {keyed}"
    print(f"ok  the door's first shake makes its keyed probe ahead of any sound (probes {before[1]} -> {before[1] + 1}, "
          f"waiting {before[2]} -> {before[2] + 1} at the Shake sound's frame); its second shake makes none")


if __name__ == "__main__":
    sys.exit(main())
