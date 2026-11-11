#!/usr/bin/env python3
"""rabbids::Sequencer_LD's bypass (0x1024E330) on a save's restore: it switches the placed objects.

A sequencer whose save record is complete replays at its init (0x10248F40 -> 0x10248CA0) its whole-sequencer
bypass (one whose record holds only some sequences' bits replays each of those sequences' own m_Skip, ECX the
sequence + 0x58, the same 0x1024E330: check_sequence_skip): `m_SkipActivate`'s objects applied and rendered, `m_SkipDeactivate`'s off, then its `m_SkipTriggers`. The
references are the objects the loader made (the placed ones), as the ActivatorEvent's are (check_fauna.py); the
model's lookup switched the template and left the level's object as it was.

`--seq-done MAP,OBJECT` (a tools fixture) makes the new profile's record of map MAP hold the sequencer complete, as
a save made after it ran does; `--object-state` lists the world's live objects with their apply / render state and
ZD_EVE_TRACE prints each bypass the sequencers take (their counts).
"""
from pathlib import Path
import re
import tempfile

from check_fauna import run_traced

GAS_STATION = "M11_GasStationSAS1toGasStation"
GAS_STATION_MAP = 4  # the level change's map id (--flow: "MapOverwriter: map 4")
START = "-94.45,118.07,6.2,0"
OBJECT_ROW = re.compile(r"^\s*\d+\s+[\d.]+ object-state (\S+) copy (\d) applied (\d) rendered (\d) at", re.M)


def objects(out):
    """{name: (applied, rendered)} of the live (placed) objects `--object-state` lists."""
    return {name: (int(applied), int(rendered)) for name, copy, applied, rendered in OBJECT_ROW.findall(out) if copy == "0"}


def run_gas_station(scratch, filter_text, sequencer=None):
    args = ["--wog", GAS_STATION, "--start", START, "--input", "5 .", "--every", "5", "--object-state", filter_text]
    if sequencer:
        args += ["--seq-done", f"{GAS_STATION_MAP},{sequencer}"]
    out, err = run_traced(scratch, *args)
    return objects(out), re.findall(r"EVE sequencer ([0-9A-F]{8}) bypass: (\d+) on, (\d+) off, (\d+) execs", err)


def check_fuel(scratch):
    # SEQ_Persistence_Fuel (m_SkipDeactivate: PFB_Pick_Quest_Fuel): the quest fuel a completed run of the
    # sequence leaves taken. Its object is the one the level placed; the model's lookup switched the template
    fresh, bypasses = run_gas_station(scratch, "PFB_Pick_Quest_Fuel")
    assert fresh == {"PFB_Pick_Quest_Fuel.obj": (1, 1)} and not bypasses, (fresh, bypasses)
    restored, bypasses = run_gas_station(scratch, "PFB_Pick_Quest_Fuel", "SEQ_Persistence_Fuel.obj")
    assert {b[0] for b in bypasses} == {"AFD0E54F"} and all(b[1:] == ("0", "1", "0") for b in bypasses), bypasses
    assert restored == {"PFB_Pick_Quest_Fuel.obj": (0, 0)}, restored
    print("ok  a restored sequencer's m_SkipDeactivate switches the placed object off (the quest fuel)")


def check_window(scratch):
    # SEQ_Window($AFD) (m_SkipActivate: WindowsV02($120); m_SkipDeactivate: WindowsV01, ZDE_Window_Courtyard;
    # two m_SkipTriggers): the broken window shown (applied and rendered; it stood applied and hidden), the
    # whole one gone
    fresh, bypasses = run_gas_station(scratch, "Windows")
    assert fresh == {"WindowsV01.obj": (1, 1), "WindowsV02($120).obj": (1, 0)} and not bypasses, (fresh, bypasses)
    restored, bypasses = run_gas_station(scratch, "Windows", "SEQ_Window($AFD).obj")
    assert {b[0] for b in bypasses} == {"AFD0A352"} and all(b[1:] == ("1", "2", "2") for b in bypasses), bypasses
    assert restored == {"WindowsV01.obj": (0, 0), "WindowsV02($120).obj": (1, 1)}, restored
    print("ok  its m_SkipActivate shows the placed window, m_SkipDeactivate hides the other")


PALACE = "M06_PalacetoPalaceSAS1"
PALACE_MAP = 9  # (--flow: "MapOverwriter: map 9")
PALACE_START = "-300,100,9,0"


def check_sequence_skip(scratch):
    # SEQ_Persistence_Grilles of the Palace (AFD0AB6D): a record that is not complete, with the bit of sequence 1 set
    # (m_Save): that sequence's own m_Skip replays at the init (2 objects on, 1 exec), the other sequences' don't;
    # sequence 0's m_Skip is empty. The objects, applied off and shown in the level, are applied
    names = "CrouchArea($AFD)_1,ZDE_Zombie_Crouch($AFD)_3"

    def palace(*extra):
        out, err = run_traced(scratch, "--wog", PALACE, "--start", PALACE_START, "--input", "5 .", "--every", "5",
                              "--object-state", names, *extra)
        return objects(out), re.findall(r"EVE sequencer ([0-9A-F]{8}) bypass: (\d+) on, (\d+) off, (\d+) execs", err)

    fresh, bypasses = palace()
    wanted = {"PFB_GPE_CrouchArea($AFD)_1.obj": (0, 1), "ZDE_Zombie_Crouch($AFD)_3.obj": (0, 1)}
    assert fresh == wanted and not bypasses, (fresh, bypasses)
    other, bypasses = palace("--seq-done", f"{PALACE_MAP},SEQ_Persistence_Grilles.obj,0")
    assert other == wanted and bypasses and all(b[1:] == ("0", "0", "0") for b in bypasses), (other, bypasses)
    restored, bypasses = palace("--seq-done", f"{PALACE_MAP},SEQ_Persistence_Grilles.obj,1")
    assert {b[0] for b in bypasses} == {"AFD0AB6D"} and all(b[1:] == ("2", "0", "1") for b in bypasses), bypasses
    assert restored == {name: (1, 1) for name in wanted}, restored
    print("ok  a restored sequence's own m_Skip replays (sequence 1 of SEQ_Persistence_Grilles: two objects applied, one "
          "exec; sequence 0's is empty)")


def main():
    for case in (check_fuel, check_window, check_sequence_skip):
        with tempfile.TemporaryDirectory(prefix="zd-seqbypass-") as scratch:
            case(Path(scratch))


if __name__ == "__main__":
    main()
