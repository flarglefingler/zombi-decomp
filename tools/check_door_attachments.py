#!/usr/bin/env python3
"""Placed door children follow their father's matrix, including after save/continue."""

import math
import os
from pathlib import Path
import re
import subprocess
import sys
import tempfile

from zombi.bfz import BfzLibrary
from zombi.obj import parse as parse_obj


ROOT = Path(__file__).resolve().parent.parent
DATA = Path(os.environ.get("ZD_DATA", ROOT / "references/app_339230/depot_339231/Data"))
PLAYER = Path(os.environ.get("ZD_PLAYER", ROOT / "engine/build/zd_player"))
DOOR = re.compile(r"^\s*(\d+)\s+\S+ door (?:listed|moves|state) (.+?) (?:at [^ ]+ )?.*sight ([+-]?[\d.]+),([+-]?[\d.]+)")
PLACEMENT = re.compile(r"^\s*(\d+)\s+\S+ placement .+? \(([0-9A-F]{8})\) at ([+-]?[\d.]+),([+-]?[\d.]+),([+-]?[\d.]+)")


def run(save_dir, *args):
    result = subprocess.run([str(PLAYER), str(DATA), *args], cwd=ROOT,
                            env={**os.environ, "ZD_SAVE_DIR": str(save_dir)},
                            text=True, capture_output=True)
    if result.returncode:
        raise AssertionError(f"zd_player exited {result.returncode}: {result.stderr[-1200:]}")
    return result.stdout


def placements(log, door_name, child_key, door_position, local):
    sights = []
    samples = {}
    for line in log.splitlines():
        d = DOOR.match(line)
        if d and d.group(2).startswith(door_name):
            sights.append((int(d.group(1)), float(d.group(3)), float(d.group(4))))
        p = PLACEMENT.match(line)
        if p and int(p.group(2), 16) == child_key:
            frame = int(p.group(1))
            sight = next(((sx, sy) for t, sx, sy in reversed(sights) if t <= frame), None)
            assert sight is not None, f"no door sight before child frame {frame}"
            sx, sy = sight
            x = door_position[0] + local[0] * sy + local[1] * sx
            y = door_position[1] - local[0] * sx + local[1] * sy
            z = door_position[2] + local[2]
            actual = tuple(float(p.group(i)) for i in (3, 4, 5))
            error = math.dist(actual, (x, y, z))
            assert error < 0.015, f"child {child_key:08X} frame {frame}: {actual} vs {(x, y, z)} ({error:.4f} m)"
            samples[frame] = actual
    assert samples, f"no placement for child {child_key:08X}"
    return samples


def check(lib, save_dir, wog, start, card, door_name, door_key, child_key, save=False):
    door_pos = parse_obj(lib.read(door_key)).position
    local = parse_obj(lib.read(child_key)).position
    first = run(save_dir, "--wog", wog, "--start", start, "--give-item", f"{card},1",
                "--input", "30 .;2 E;500 ." if save else "30 .;2 E;100 .",
                *("--bed-use", "WP_LD_Trigg_REST,2") if save else (),
                "--every", "20", "--doors", "--placement", lib.locate(child_key)[0][1].name[:-4])
    samples = placements(first, door_name, child_key, door_pos, local)
    assert 20 in samples and 60 in samples and 100 in samples, "missing closed/half-open/open samples"
    assert math.dist(samples[20], samples[100]) > 0.4, "the attachment stayed at its closed position"
    assert math.dist(samples[20], samples[60]) > 0.2, "the attachment did not move while opening"
    print(f"ok  {door_name}: child {child_key:08X} follows closed, half-open and open matrices")
    if save:
        assert "bed use WP_LD_Trigg_REST: done" in first
        assert (save_dir / "ZombiU_data_0").is_file(), "bed did not write a save"
        continued = run(save_dir, "--continue", "0", "--input", "2 .", "--every", "1", "--doors",
                        "--placement", lib.locate(child_key)[0][1].name[:-4])
        restored = placements(continued, door_name, child_key, door_pos, local)
        assert 1 in restored, "child absent after continue"
        assert re.search(r"door listed " + re.escape(door_name) + r" .*state 12\b", continued), "door not open after continue"
        print(f"ok  {door_name}: child {child_key:08X} follows the restored open matrix")


def main():
    assert PLAYER.is_file() and DATA.is_dir(), "build zd_player and provide the shipped Data"
    lib = BfzLibrary(DATA)
    with tempfile.TemporaryDirectory(prefix="zd-door-child-") as temp:
        folder = Path(temp)
        check(lib, folder, "M01M02_SafeHouseRoomSASS", "-36.5,-15.535,60.941,0", 523,
              "GPE_Door_WoodCardLocker($DAD).obj", 0xDAD01E3D, 0xDAD01E4E, save=True)
        check(lib, folder / "market", "M02_SupermarketEXTtoSupermarketIN", "-52.3,103.875,0.048,0", 506,
              "GPE_Door_WoodCardLocker($EFD).obj", 0xEFD03637, 0xE42021C0)


if __name__ == "__main__":
    try:
        main()
    except (AssertionError, OSError) as error:
        print(f"FAIL {error}", file=sys.stderr)
        sys.exit(1)
