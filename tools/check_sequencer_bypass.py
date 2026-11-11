#!/usr/bin/env python3
"""rabbids::Sequencer_LD's bypass (0x1024E330) on a save's restore: it switches the placed objects.

A sequencer whose save record is complete replays at its init (0x10248F40 -> 0x10248CA0) its whole-sequencer
bypass: `m_SkipActivate`'s objects applied and rendered, `m_SkipDeactivate`'s off, then its `m_SkipTriggers`. The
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


def main():
    for case in (check_fuel, check_window):
        with tempfile.TemporaryDirectory(prefix="zd-seqbypass-") as scratch:
            case(Path(scratch))


if __name__ == "__main__":
    main()
