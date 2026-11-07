#!/usr/bin/env python3
"""Nightmare's authored death-to-title route, with isolated saves and configuration."""

from pathlib import Path
import re
import tempfile

from check_saves import run


def main():
    with tempfile.TemporaryDirectory(prefix="zd-nightmare-death-") as scratch:
        root = Path(scratch)
        route = run(root / "campaign", "--wog", "M00_Nightmare", "--opening",
                    "--paf", "0x1008001,1000,4", "--paf-count", "1", "--input", "1800 .",
                    "--flow", "--seq", "--videos", "--lights", "--every", "60")
        assert "flow enter 0x1b" in route, "fixture did not die"
        assert "seq SEQ_SpawnsEvent_LD.obj 0 complete" in route, "outro/survival tests blocked the title"
        assert re.search(r"video target 00000000 display 0 full 1 time", route), "title video did not play"
        assert "level change: ADD190F0, map 1, mode 6" in route, "title did not activate the authored airlock"
        assert route.count("flow enter 0x14") == 2, "Safe House wake-up did not return to play"
        assert "rebirth: player state replaced from the universe's template" in route
        print("ok  Nightmare death: title video and its airlock lead to Safe House play without confirmation")
        # The generator's room omni must remain hidden after the first-survival wake-up.
        assert not re.search(r"^\s*1800\s+\S+ light 68063D2D\b", route, re.M), "arrival room starts lit"
        assert "1800 videos 0 flow 0x14 world ADD190F0" in route, "arrival still has a movie or wrong world"
        print("ok  Nightmare death arrival: the next survivor wakes with the generator's room omni hidden")

        survival = run(root / "survival", "--wog", "M00_Nightmare", "--opening", "--survival",
                       "--paf", "0x1008001,1000,4", "--paf-count", "1", "--input", "540 .;2 Enter;120 .",
                       "--flow", "--seq", "--videos", "--every", "60")
        assert "flow enter 0x1b" in survival and "flow enter 0x1c" in survival, "Survival did not reach credits"
        assert "seq SEQ_SpawnsEvent_LD.obj 0 complete" not in survival, "Survival incorrectly started the title"
        assert "level change: ADD190F0" not in survival, "Survival incorrectly rebirthed"
        print("ok  Survival: Nightmare death keeps the game-over/credits path instead of the title escape")


if __name__ == "__main__":
    main()
