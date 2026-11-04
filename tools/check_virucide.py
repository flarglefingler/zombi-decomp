#!/usr/bin/env python3
"""Extract a dose from the M06 patient through the corpse prompt and mashing app."""

import os
from pathlib import Path
import re
import subprocess
import tempfile

from check_saves import DATA, HEADLESS


def main():
    with tempfile.TemporaryDirectory(prefix="zd-virucide-") as temp:
        scratch = Path(temp)
        # Isolate the shipped carrier in the lab hall. The hit removes its health, then
        # Q selects the corpse's authored callback and E fills the actual mashing gauge.
        result = subprocess.run(
            [*HEADLESS, str(DATA), "--wog", "M06_BunkerDocLabSASStoBunkerDocLab",
             "--start", "-35.59,-42.89,0,270", "--zombie", "SPW_ZombieAScanner",
             "--zplace", "SPW_ZombieAScanner,-35.59,-44.25,0,90",
             "--give-item", "507,0,0", "--zpaf", "0x100032,1000,6,6,1,0.5,1",
             "--input", "64 .;1 Q;6 .;" + "1 E;1 .;" * 14 + "400 .",
             "--interact", "--inventory", "--every", "15", "--anim", "--drc"],
            env={**os.environ, "ZD_SAVE_DIR": str(scratch / "save"),
                 "ZD_CONFIG_DIR": str(scratch / "config")},
            text=True, errors="backslashreplace", capture_output=True, check=True)
    log = result.stdout
    assert re.search(r'drc .*quest 0:507/0', log), "empty injector fixture did not load"
    assert 'interact prompt "Acquire Virucide"' in log
    assert re.search(r'drc .*current 30 ', log), "corpse use did not open APPMashing"
    assert re.search(r'drc .*quest 0:507/1', log), "the extraction did not award a dose"
    assert "anim act 291 " in log and "anim act 292 " in log, "extraction actions did not play"
    assert re.search(r'interact prompt "" beh \[(?:12 3C|3C 12)\]', log.partition("anim act 292 ")[2]), "control did not return"
    print("ok  Virucide: the M06 corpse prompt opens mashing, fills the injector and completes the extraction")


if __name__ == "__main__":
    main()
