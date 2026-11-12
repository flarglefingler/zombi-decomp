#!/usr/bin/env python3
"""The sound manager's list of sound fields across an area change (SA-019, OT-0362).

rabbids::SoundAreaForManager (one per sound-field object, 53 in the data) gives its object's field to the
rabbids::SoundManager at its init (0x102A5F50) and hooks BeforeDestroy_CB (0x102A5F00) to take it out again (0x102A50B0)
when the object is deleted, a dropped world's included. After an area change the manager's list holds the new state's
fields and none of the old one's: the number it ends at is the number a fresh start in that state has.
`ZD_SOUND_FIELDS_TRACE=1` prints a line to stderr whenever the number of fields changes.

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

FRONT_SWAMP = ["--wog", "M09M10_FrontSwampSAS1toFrontSwamp", "--start", "-100.68,-45.92,-4.997,270"]
TOWER_BEACH = ["--wog", "M10_TowerSAS1toTowerBeach", "--start", "-252.45,-114.8,-18.3,340"]


def fields(scratch, *args):
    result = subprocess.run([*HEADLESS, str(DATA), *args], cwd=ROOT, text=True, errors="backslashreplace",
                            env={**os.environ, "ZD_SAVE_DIR": scratch, "ZD_CONFIG_DIR": str(Path(scratch) / "config"),
                                 "ZD_SOUND_FIELDS_TRACE": "1"},
                            stdout=subprocess.PIPE, stderr=subprocess.PIPE)
    assert result.returncode == 0, result.stderr[-2000:]
    return [int(n) for n in re.findall(r"^sound fields (\d+)$", result.stderr, re.M)]


def main():
    with tempfile.TemporaryDirectory(prefix="zd-sound-fields-") as scratch:
        swamp = fields(scratch, *FRONT_SWAMP, "--input", "120 .")
        beach = fields(scratch, *TOWER_BEACH, "--input", "120 .")
        changed = fields(scratch, *FRONT_SWAMP, "--mission", "activate,10,8,0", "--area-change",
                         "M10_TowerSAS1toTowerBeach,10,2", "--input", "1500 .")
    assert swamp and beach and swamp != beach, (swamp, beach)
    assert changed[0] == swamp[-1] and changed[-1] == beach[-1], (swamp, beach, changed)
    print(f"ok  the manager holds {swamp[-1]} sound fields in the Front Swamp and {beach[-1]} on the Tower beach, and "
          f"{changed[-1]} after the area change from one to the other: the old state's fields are gone")


if __name__ == "__main__":
    sys.exit(main())
