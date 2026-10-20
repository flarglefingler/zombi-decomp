#!/usr/bin/env python3
"""Bunker event actors, dialogue and progression through the live world."""

import os
import re
from pathlib import Path
import subprocess
import tempfile

from check_saves import DATA, PLAYER


def doctor(folder):
    # SEQ_M06_Start_Labo enters the doctor's first round, then ZoneC;
    # no direct EVE play or mission-completion fixture.
    result = subprocess.run(
        [str(PLAYER), str(DATA), "--wog", "M06_BunkerDocLabSASStoBunkerDocLab",
         "--start", "-33.2,-44,0,90", "--input", "7200 .", "--every", "7200",
         "--seq", "--missions", "--sound"],
        env={**os.environ, "ZD_SAVE_DIR": str(folder / "saves"),
             "ZD_CONFIG_DIR": str(folder / "config"), "ZD_EVE_TRACE": "1"},
        text=True, errors="backslashreplace", capture_output=True, check=True)
    (folder / "doctor.log").write_text(result.stdout + result.stderr)
    assert "SEQ_M06_Start_Labo.obj all complete" in result.stdout
    assert "mission 6 objective 2 activated" in result.stdout
    for event, action in (("9D900B24", 1), ("9D900B24", 27),
                          ("9D900A24", 2), ("9D900A24", 19)):
        assert any(f"EVE {event} action " in line and f"action {action} start" in line
                   for line in result.stderr.splitlines()), (event, action)
    first_round = [line for line in result.stderr.splitlines()
                   if "EVE 9D900B24 dialogue track 4" in line]
    assert len(first_round) == 6, first_round
    assert all("duration 10000.000" in line for line in first_round), first_round
    for suffix in ("0011688", "0011690", "0011692", "0011693", "0011695", "0011706"):
        assert suffix + ".set" in result.stdout, f"doctor voice {suffix} absent"
    print("ok  doctor: first round and ZoneC select authored actions and reach mission 6 objective 2")
    print("ok  doctor: all six first-round voices play; metadata bit 2 preserves full-line duration")


def lift(folder):
    result = subprocess.run(
        [str(PLAYER), str(DATA), "--wog", "M06_BunkerHUBtoBunkerSAS3",
         "--start", "5,-3.5,0,0", "--mission", "validate,6,1,0", "--doors", "--seq",
         "--input", "180 .;120 W;180 S;240 .;180 W;120 .", "--every", "60"],
        env={**os.environ, "ZD_SAVE_DIR": str(folder / "lift-saves"),
             "ZD_CONFIG_DIR": str(folder / "config")},
        text=True, errors="backslashreplace", capture_output=True, check=True)
    for leaf in ("Left", "Right"):
        states = re.findall(r"door state GPE_LiftDoor" + leaf + r".obj state (\d+)", result.stdout)
        assert "12" in states and "6" in states, (leaf, states)
    rows = [line.split() for line in result.stdout.splitlines()
            if re.match(r"^\s*\d+\s+[\d.]+\s+\d+\s+\d+\s+[\d.]+\s", line)]
    feet = {int(row[0]): float(row[5]) for row in rows}
    assert feet[300] > 10 and feet[480] < 5 and feet[900] > 10, feet
    print("ok  lift: both leaves open and close; player enters, leaves and enters again")


def main():
    with tempfile.TemporaryDirectory(prefix="zd-bunker-") as temp:
        doctor(Path(temp))
        lift(Path(temp))


if __name__ == "__main__":
    main()
