#!/usr/bin/env python3
"""The Safe House shutter to the subway: opened as M02 opens it, then slid under (docs/gpe/doors.md 8.4).

M02's first objective validated, LD_MissionObj_SEQ_M02_LATER switches AI_DL_SafehouseRoomtoSafehouseSUB
on, the subway loads and the shutter's own sequencer opens PFB_GPE_MetalShutterDoor($ADD) (1 m up)
and applies PFB_GPE_SlideArea under it ('Activate SlideUnder'). From the room side, E: behaviour
0x49 and action 349 take the player under. Checks:
  - the shutter reaches Opened (state 12) and the slide's prompt is offered;
  - the slide runs (behaviour 49) and ends with the player standing on the subway side, past the
    shutter's plane (x -34.902, its sight -X: the subway is +X);
  - no DYN contact with GPE_MetalShutterDoor_SafeHouse_FAKE LEF, the closed fake shutter at the same
    place in MSafeHouse_Topo_LD, which the game never applies (control flags 0x12000CC3: 0x400 in
    the file but not 0x4, so its initialisation clears 0x400 and the DYN's pairs skip it, 0x632250 ->
    0x632BA0, 0x7B8F60 -> 0x602FE0).
Uses the installed game Data and temporary save/config folders; nothing enters the repo.
"""

import os
from pathlib import Path
import re
import subprocess
import sys
import tempfile

ROOT = Path(__file__).resolve().parent.parent
DATA = Path(os.environ.get("ZD_DATA", ROOT / "references/app_339230/depot_339231/Data"))
PLAYER = Path(os.environ.get("ZD_PLAYER", ROOT / "engine/build/zd_player"))
ROW = re.compile(r"^\s*(\d+)\s+[\d.]+\s+\d+\s+\d+\s+[-\d.]+\s+([-\d.]+)\s+([-\d.]+)\s+([-\d.]+)\s", re.M)
BEH = re.compile(r"^\s*(\d+)\s+[\d.]+ interact prompt \"([^\"]*)\" beh \[([^\]]*)\]", re.M)
OPENED = re.compile(r"^\s*(\d+)\s+[\d.]+ door state PFB_GPE_MetalShutterDoor\(\$ADD\)\.obj state 12\b", re.M)
REPORT = re.compile(r"^\s+report (wall|ground) zdm (\d) (.+?) \(([0-9A-F]{8})\)", re.M)
SHUTTER_X = -34.902
FAKE = "GPE_MetalShutterDoor_SafeHouse_FAKE LEF.obj"


def run(folder, *args):
    env = {**os.environ, "ZD_SAVE_DIR": str(folder / "save"), "ZD_CONFIG_DIR": str(folder / "config")}
    result = subprocess.run([str(PLAYER), str(DATA), *args], cwd=ROOT, env=env, text=True,
                            stdout=subprocess.PIPE, stderr=subprocess.PIPE)
    if result.returncode:
        raise AssertionError(f"zd_player exit {result.returncode}: {result.stderr[-2500:]}")
    return result.stdout


def main():
    assert PLAYER.is_file() and DATA.is_dir(), "build zd_player and provide the shipped Data"
    with tempfile.TemporaryDirectory(prefix="zd-shutter-slide-") as temp:
        folder = Path(temp)
        (folder / "save").mkdir()
        (folder / "config").mkdir()
        out = run(folder, "--wog", "M01M02_SafeHouseRoomSASS", "--start", "-36.2,-0.85,60.92,0",
                  "--mission", "activate,2,1,0.1", "--mission", "validate,2,1,0.5",
                  "--input", "200 .;2 E;130 .", "--every", "1", "--interact", "--doors", "--reports")
    opened = OPENED.search(out)
    assert opened, "the shutter never opened"
    prompts = [int(m[1]) for m in BEH.finditer(out) if m[2] == "SLIDE UNDER"]
    assert prompts, "no SLIDE UNDER prompt"
    # (the interaction lines come when the prompt or the behaviours change)
    changes = [(int(m[1]), any(b.startswith("49") for b in m[3].split())) for m in BEH.finditer(out)]
    begin = next((f for f, on in changes if on), None)
    assert begin, "the slide (behaviour 49) never ran"
    over = next((f for f, on in changes if f > begin and not on), None)
    assert over, "the slide never ended"
    feet = {int(m[1]): (float(m[2]), float(m[3]), float(m[4])) for m in ROW.finditer(out)}
    start, end = feet[begin - 1], feet[max(feet)]
    fakes = [m for m in REPORT.finditer(out) if m[3] == FAKE]
    assert not fakes, f"{len(fakes)} contacts with {FAKE} (zdm {fakes[0][2]})"
    assert end[0] > SHUTTER_X + 0.5, f"stopped at x {end[0]:.3f}, short of the subway side (shutter x {SHUTTER_X})"
    print(f"ok  shutter Opened at frame {opened[1]}, SLIDE UNDER from {min(prompts)}")
    print(f"ok  slide (49) from frame {begin} to {over}: feet {start[0]:.3f},{start[1]:.3f} -> "
          f"{end[0]:.3f},{end[1]:.3f},{end[2]:.3f}, {end[0] - SHUTTER_X:.3f} m past the shutter's plane")
    print(f"ok  no contact with {FAKE}")


if __name__ == "__main__":
    try:
        main()
    except (AssertionError, OSError) as error:
        print(f"FAIL {error}", file=sys.stderr)
        sys.exit(1)
