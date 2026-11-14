#!/usr/bin/env python3
"""The world manager's and the loader's data and run-time rows (docs/formats/census.md 7, audit rows WLD-04 to WLD-12).

  data      the loader's data as `data_census.py world` counts it: no SwapRef (.swp) resource, the objects with
            several AI components (the registrator's first-match lookup, 0x1001AE70), the component classes whose
            modifier gives an object volume, the hierarchy's scaled fathers, the render ranks and the list flags
  lens flare  a level object's lens flare gives its object a volume (class 83, vt+0x4C 0x76D370): the Circus's flares
            are placed by their box in the sectors, not by their position (0x63DB30 flag 4, 0x63E1E0)
  paf       the world's reinit empties the gamecode's paf listeners' list (the user manager's event 4, 0x463490 ->
            0x10010BC0), so a map mine's reset leaves one record, not one more at every reinit (T94)

Uses the installed game Data and temporary save/config folders; nothing enters the repo.
"""

import os
from pathlib import Path
import re
import subprocess
import sys
import tempfile

from check_saves import DATA, ROOT
from zombi_app import HEADLESS

PYTHON = sys.executable


def run(*args, env=None):
    result = subprocess.run(args, cwd=ROOT, text=True, errors="backslashreplace", capture_output=True,
                            env={**os.environ, **(env or {})})
    assert result.returncode == 0, result.stderr[-2000:]
    return result.stdout, result.stderr


def zombi(folder, *args, env=None):
    return run(*HEADLESS, str(DATA), *args,
               env={"ZD_SAVE_DIR": str(folder / "save"), "ZD_CONFIG_DIR": str(folder / "config"), **(env or {})})


def data():
    out, _ = run(PYTHON, str(ROOT / "tools/data_census.py"), str(DATA), "world")
    assert "resources: 213235, of them .swp (SwapRef, SWP_): 0, .wog: 669, .wor: 486, .igr: 804" in out, out[:400]
    print("ok  loader: 213,235 resources and not one SwapRef (.swp): the key swap (0xB88910) has no input (T260 (5))")
    assert "AI components per object: {0: 34833, 1: 5431, 2: 798, 3: 51, 4: 211, 5: 2}" in out
    print("ok  registry: 1,062 objects hold two to five AI components; the gamecode's lookup is the registrator's "
          "first match by class (0x1001AE70), as OBJ_MDFGet's walk with a class test")
    assert ("masked objects by class with a volume: {'FIRe': 1, 'effect': 2, 'lens flare': 491, 'light': 3516, "
            "'occluder': 11, 'particles': 737, 'table': 399, 'visual': 26081}") in out
    assert ("only from a class the loader's scene lacked: {('FIRe',): 1, ('effect', 'lens flare'): 2, "
            "('lens flare',): 489, ('occluder',): 9, ('particles',): 620}") in out
    print("ok  volumes: of 39,268 objects with a sector mask only 11 classes give a volume; the lens flare's 491 "
          "(489 with nothing else), the 11 occluders, the particle systems' 737 (620 alone) and the 2 effects are "
          "mirrored, the FIRe manager (a kit template) is traced and not built (census.md 7; tools/check_world_volumes.py)")
    assert ("objects with a father: 218, scaled: 3471, scaled with a father: 31; children of a scaled father: "
            "['VFX_VaultSmall_LightGreen.obj', 'VFX_VaultSmall_LightRed.obj']") in out
    assert "of the render-parameter objects: {32: 338}" in out
    assert "list flags (m_ListFlagInit): {'0x0': 40887, '0x1': 307, '0x20': 92, '0x40': 29, '0x80': 9, '0x8000': 2}" in out
    print("ok  hierarchy: 218 objects have a father, 2 of them (two lights) a scaled one; the render-parameter "
          "objects all have rank 32; the weather's lists hold 92 puddles and 29 rain volumes, placed objects")


def lens_flares(folder):
    _, err = zombi(folder / "flares", "--wog", "M14_ChurchCircustoChurchCatacombs", "--profile", "rebirth",
                   "--input", "2 .", "--every", "60", env={"ZD_FIND": "ensflare"})
    placed = re.findall(r"^placed (\S*ensflare\S*): .* by (.*?) at ", err, re.M)
    assert len(placed) >= 10, placed
    by = {how for _, how in placed}
    assert by == {"its volume's box"}, by
    print(f"ok  lens flare: {len(placed)} flare objects of the Circus are placed by their volume's box, as 0x63DB30 builds it")


def pafs(folder):
    out, _ = zombi(folder / "paf", "--wog", "M13_ChurchSewertoChurchCatacombs", "--profile", "rebirth", "--start",
                   "26.5,43.7,-9.64,90", "--input", "60 .", "--every", "60", "--mines", "--paf-records")
    rows = re.findall(r"paf-records mine (\w+) copy (\d) records (\d+)", out)
    assert len(rows) == 4, rows
    assert {int(n) for _, _, n in rows} == {1}, rows
    print("ok  paf: after the world's reinit each of the Catacombs' two map mines (and its placed copy) has one "
          "paf listener record (two without the list being emptied at the reinit)")


def main():
    data()
    with tempfile.TemporaryDirectory(prefix="zd-world-loader-") as tmp:
        folder = Path(tmp)
        lens_flares(folder)
        pafs(folder)


if __name__ == "__main__":
    try:
        main()
    except AssertionError as e:
        print("FAIL", e)
        sys.exit(1)
