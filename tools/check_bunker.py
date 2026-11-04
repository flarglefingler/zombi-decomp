#!/usr/bin/env python3
"""Bunker event actors, dialogue and progression through the live world."""

import os
import re
from pathlib import Path
import subprocess
import tempfile

from check_saves import DATA, HEADLESS, ZOMBI


def doctor(folder):
    # SEQ_M06_Start_Labo enters the doctor's first round, then ZoneC;
    # no direct EVE play or mission-completion fixture.
    result = subprocess.run(
        [*HEADLESS, str(DATA), "--wog", "M06_BunkerDocLabSASStoBunkerDocLab",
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
        [*HEADLESS, str(DATA), "--wog", "M06_BunkerHUBtoBunkerSAS3",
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


def doctor_stream(folder):
    # Begin in the shelter, without the lab figures. M06's DynLoading zone
    # brings them in after startup's WOR_Reinit; inspect the draw transform,
    # not only the table child's culling matrix or its rendered flag.
    result = subprocess.run(
        [*HEADLESS, str(DATA), "--wog", "M05_BunkerSASshelter",
         "--mission", "activate,6,1,0.1",
         "--teleport", "2,-21.761,-17.210,0,270",
         "--teleport", "8,-33.2,-44,0,90",
         "--input", "1200 .", "--every", "1200", "--flow",
         "--skin-placement", "ChGen_Med"],
        env={**os.environ, "ZD_SAVE_DIR": str(folder / "stream-saves"),
             "ZD_CONFIG_DIR": str(folder / "stream-config")},
        text=True, errors="backslashreplace", capture_output=True, check=True)
    (folder / "doctor-stream.log").write_text(result.stdout + result.stderr)
    assert "loading M06_BunkerHUBtoBunkerLabo.wog loaded" in result.stdout
    rows = re.findall(r"1200\s+20\.000 skin placement (\S+) at ([^\n]+)", result.stdout)
    assert len(rows) == 3, rows
    for name, position in rows:
        # CinePNJ_Doctor_S01's authored root, shared by its three bound skins.
        actual = tuple(map(float, position.split(",")))
        expected = (-29.426601, -40.05534, 1.97107)
        assert all(abs(a - b) < 0.001 for a, b in zip(actual, expected)), (name, actual)
    assert {name for name, _ in rows} == {
        "ChGen_Med_H_M_Reg_FullBody00.obj",
        "ChGen_Med_H_M_Reg_Head01_skA.obj",
        "ChGen_Med_H_M_Reg_Hair01.obj"}
    print("ok  doctor: streamed body, head and hair use the authored skin world transform")


def lab_drawer(folder):
    # Bring the book fixture to the drawer and use its real interaction.
    # The shipped sequence closes and reopens it before both equipment pickups.
    result = subprocess.run(
        [*HEADLESS, str(DATA), "--wog", "M06_BunkerDocLabSASStoBunkerDocLab",
         "--start", "-35.59,-42.89,0,270", "--give-item", "527,1", "--drc-level", "2,10",
         "--placement", "LeterBox", "--interact", "--seq", "--drc",
         "--input", "50 .;1 . 0,165;25 .;3 E;2090 .;1 . 0,85;90 .;3 E;120 .;3 E;100 .",
         "--every", "30"],
        env={**os.environ, "ZD_SAVE_DIR": str(folder / "drawer-saves"),
             "ZD_CONFIG_DIR": str(folder / "drawer-config")},
        text=True, errors="backslashreplace", capture_output=True, check=True)
    rows = re.findall(r"placement LeterBoxdrawer01\.obj \(CB10056C\) at (-?[\d.]+),", result.stdout)
    positions = [float(x) for x in rows]
    assert len(positions) >= 3, positions
    assert abs(min(positions) - positions[0] + 0.25) < 0.001, positions
    assert 'prompt "GIVE THE BOOK"' in result.stdout
    assert abs(positions[-1] - min(positions)) < 0.001, positions
    assert any(abs(x - positions[0]) < 0.001 for x in positions[6:60]), positions
    assert "SEQ_M06_Retour_Labo.obj 5 complete" in result.stdout
    assert "SEQ_M06_Retour_Labo.obj 6 complete" in result.stdout
    assert re.search(r"quest .*520/3 .*507/0", result.stdout), "the sonar upgrade and empty injector were not awarded"
    print("ok  lab drawer: give the book, close and reopen the drawer, then collect the sonar upgrade and injector")


def main():
    with tempfile.TemporaryDirectory(prefix="zd-bunker-") as temp:
        doctor(Path(temp))
        lift(Path(temp))
        doctor_stream(Path(temp))
        lab_drawer(Path(temp))


if __name__ == "__main__":
    main()
