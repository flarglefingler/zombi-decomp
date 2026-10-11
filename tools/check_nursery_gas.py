#!/usr/bin/env python3
"""Shipped Nursery nav placement and Gas Station park ambience probes."""

import os
from pathlib import Path
import re
import subprocess
import sys
import tempfile


ROOT = Path(__file__).resolve().parent.parent
DATA = Path(os.environ.get("ZD_DATA", ROOT / "references/app_339230/depot_339231/Data"))
BUILD = Path(os.environ.get("ZD_BUILD", ROOT / "engine/build"))


def run(tool, *args):
    p = subprocess.run([str(BUILD / tool), str(DATA), *args], cwd=ROOT,
                       capture_output=True, text=True, encoding="utf-8", errors="replace")
    if p.returncode:
        raise AssertionError(f"{tool} exited {p.returncode}: {p.stderr[-1000:]}")
    return p.stdout


def main():
    assert DATA.is_dir() and (BUILD / "zd_nav").is_file() and (BUILD / "zd_sound").is_file()
    nursery = run("zd_nav", "--wog", "M12_NurserytoNurserySAS1", "--meshes", "--project", "35,202,-9")
    assert "layer 0: 2673 vertices" in nursery and "box (-176." in nursery and ".. (60." in nursery, \
        "Nursery owner placement did not move layer 0 into the Nursery"
    projected = re.search(r"project \(35\.0000, 202\.0000, -9\.0000\): \(([-\d.]+), ([-\d.]+),", nursery)
    assert projected and abs(float(projected[1]) - 35) < 2 and abs(float(projected[2]) - 202) < 2, \
        "Nursery layer 0 cannot project a position inside the building"
    print("Nursery: owner-placed layer 0 projects at (35, 202)")

    palace = run("zd_nav", "--wog", "M06_PalacetoPalaceSAS1", "--meshes")
    assert "layer 0: 2776 vertices" in palace and "box (-321." in palace and ".. (-227." in palace, \
        "The glass room owner's Palace navmesh is still stranded at the origin"
    print("Palace: the glass room owner's layer 0 lies in the Palace")

    gas = run("zd_nav", "--wog", "M11_GasStationtoGasStationSAS1", "--project", "-140.1,91.6,-2.3")
    assert "project (-140.1000, 91.6000, -2.3000): (" in gas, \
        "Gas Station park's shipped layer 0 is absent"
    print("Gas Station park: layer 0 is present at the Square's centre")

    with tempfile.TemporaryDirectory(prefix="zd-gas-park-audio-") as tmp:
        sound = run("zd_sound", "--wog", "M11_GasStationtoGasStationSAS1", "--render", str(Path(tmp) / "park.wav"),
                    "--seconds", "0.25", "--path", "-140.1,91.6,-1;-140.1,91.6,-1", "--probe-sources")
        assert "field SND_BrickLane_SNF.obj L0 Amb_Bricklane_Park_Day_Lp.set" in sound, \
            "Gas Station park's main sound field did not start its ambience"
        assert "field SND_BrickLane_SNF.obj L1 snapshot Ext_Street_Large_REV_ECH.smx" in sound
    print("Gas Station park: its shipped ambience and outdoor mix start")

    nursery_sound = run("zd_sound", "--wog", "M12_NurserytoNurserySAS1", "--probe-fields",
                        "--path", "42.2,224.3,-10;42.2,224.3,-10")
    assert "probe 42.20,224.30,-10.00: Nursery · mix Int" in nursery_sound
    print("Nursery: the shipped sound field selects its interior area")


if __name__ == "__main__":
    try:
        main()
    except (AssertionError, OSError) as error:
        print(f"FAIL {error}", file=sys.stderr)
        sys.exit(1)
