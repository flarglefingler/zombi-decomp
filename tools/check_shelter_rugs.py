#!/usr/bin/env python3
"""The shelters' rugs are applied by the shelter cinematic (docs/formats/material.md, SFX_MaterialSetup; OT-0121).

`rabbids::SFX_MaterialSetup` (the `Shelter_tapisSol*` rugs, 0x1011ECE0) switches the layers of its object's materials
every frame once its AI instance is applied. The rugs are unapplied at load; the Front Gates shelter's entry
cinematic `CineEVT_RTC_BuckFG_Shelter` (`.eve` 87D11B0E) binds two of them (objects 4 and 5) and its script tracks 28,
29, 31 and 32 are the apply: each selects the bound object's AI modifier (class 0x45, rank 0 for tracks 28 and 29, 1
for 31 and 32: the track's link 0x008A0001 / 0x008A0003) and calls the native that sets its apply bit. This plays the
event in the shelter's state and reads the event trace: the tracks find their modifiers.
Isolated state: the saves and config go to a temporary folder."""

import os
from pathlib import Path
import re
import subprocess
import tempfile

from check_saves import DATA, ROOT, ZOMBI

LEVEL = "M04M05_FrontGatesSASshelter"
EVENT = "CineEVT_RTC_BuckFG_Shelter"
LINE = re.compile(
    r"EVE 87D11B0E script track (\d+) cue (\d+): object (\d+) flags 100 modifier (008A000[13]): linked (\w+)")


def main():
    with tempfile.TemporaryDirectory(prefix="zd-rugs-") as scratch:
        folder = Path(scratch)
        env = {**os.environ, "ZD_SAVE_DIR": str(folder), "ZD_CONFIG_DIR": str(folder / "config"), "ZD_EVE_TRACE": "1"}
        result = subprocess.run([str(ZOMBI), "--data", str(DATA), "--size", "320x180", "--wog", LEVEL, "--play",
                                 "--play-event", EVENT, "--play-input", "700 .", "--screenshot",
                                 str(folder / "end.png")], cwd=ROOT, env=env, text=True, errors="backslashreplace",
                                capture_output=True)
        assert result.returncode == 0, result.stderr[-1500:]
        lines = {(int(m[1]), int(m[2]), int(m[3]), m[4]): m[5] for m in LINE.finditer(result.stdout + result.stderr)}
        assert lines, "no rug apply track ran"
        for track, obj in ((31, 4), (32, 5)):
            assert any(k[0] == track and k[2] == obj for k in lines), \
                f"track {track}: the rug's AI modifier wasn't linked"
        print(f"ok  shelter cinematic: the rugs' apply cues found their AI modifiers ({sorted(set(lines.values()))})")


if __name__ == "__main__":
    main()
