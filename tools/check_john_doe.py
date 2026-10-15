#!/usr/bin/env python3
"""John Doe stays wedged under the Safe House's iron curtain (docs/gameplay/zombie_types.md 10).

The first game's previous survivor is the default profile's fake player zombie, spawned during the
session's boot at (-43.947, -10.136, 58.024) with the stuck zombie's type 1. M01's wake-up
cinematic locks the NPCs (m_LockNPCs): his brain waits (0x10253CB0 -> vt+0x130, 0x10095790) and his
puppet's steering zeroes his speed and switches his DYN off (0x1027FB50), so nothing moves him
until the stuck state's actions (608, then 607 once the bat is in the inventory), whose custom
flags keep his DYN's spheres off. Checks, through the opening and the bat's wake-up:
  - he never leaves the spawn point (no fall, no push out of the travel agency's wall);
  - the stuck actions play: 608 after the wake-up cinematic, 607 once the bat is given.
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
ROW = re.compile(r"^\s*(\d+)\s+[\d.]+ zombie PlayerZombieSpawner\.obj st -?\d+ at ([-\d.]+),([-\d.]+),([-\d.]+) "
                 r"sight [-\d.]+,[-\d.]+ act (-?\d+)", re.M)
SPAWN = (-43.9475, -10.1360, 58.0240)  # the record's, as the puppet stands


def run(folder, *args):
    env = {**os.environ, "ZD_SAVE_DIR": str(folder / "save"), "ZD_CONFIG_DIR": str(folder / "config")}
    result = subprocess.run([str(PLAYER), str(DATA), *args], cwd=ROOT, env=env, text=True,
                            stdout=subprocess.PIPE, stderr=subprocess.PIPE)
    if result.returncode:
        raise AssertionError(f"zd_player exit {result.returncode}: {result.stderr[-2500:]}")
    return result.stdout


def main():
    assert PLAYER.is_file() and DATA.is_dir(), "build zd_player and provide the shipped Data"
    with tempfile.TemporaryDirectory(prefix="zd-john-doe-") as temp:
        folder = Path(temp)
        (folder / "save").mkdir()
        (folder / "config").mkdir()
        out = run(folder, "--wog", "M01M02_SafeHouseRoomSASS", "--opening", "--give-item", "6,1,700",
                  "--input", "1000 .", "--every", "10", "--player-zombie")
    rows = [(int(m[1]), (float(m[2]), float(m[3]), float(m[4])), int(m[5])) for m in ROW.finditer(out)]
    assert rows, "no rows for the previous survivor's zombie"
    worst = max(rows, key=lambda r: max(abs(a - b) for a, b in zip(r[1], SPAWN)))
    off = max(abs(a - b) for a, b in zip(worst[1], SPAWN))
    assert off < 0.001, f"frame {worst[0]}: at {worst[1]}, {off:.3f} m from the spawn point"
    first = {}
    for frame, _, action in rows:
        first.setdefault(action, frame)
    assert 608 in first and 607 in first and first[608] < first[607], f"the stuck actions: {first}"
    print(f"ok  John Doe at {SPAWN[0]:.4f},{SPAWN[1]:.4f},{SPAWN[2]:.4f} through frame {rows[-1][0]} "
          f"(within {off * 1000:.2f} mm)")
    print(f"ok  stuck actions: none until frame {first[608]} (the wake-up locks the NPCs), 608, "
          f"607 from frame {first[607]} (the bat)")


if __name__ == "__main__":
    try:
        main()
    except (AssertionError, OSError) as error:
        print(f"FAIL {error}", file=sys.stderr)
        sys.exit(1)
