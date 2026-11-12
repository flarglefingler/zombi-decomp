#!/usr/bin/env python3
"""The type 4 bind shape, the perimeter (docs/formats/sound.md, Sound fields, Bind shapes).

Runs zd_sound (no window, no gamecode) on the two shipped places that have perimeter binds and reads what the
traced code (inside test 0x852460 through the tag 1 bind-space tree, progression 0x8512A0, side points
0x850BF0) makes of them:
  - `--scan-binds` samples each perimeter over its box: how many samples it holds, the range of its
    progression (0 to 1), the jumps in it (the exe's own: the nearest edge changes sides), the areas under
    the held samples and the areas at its two side points;
  - `--probe-fields` walks the listener across the Tower beach's UnderPerimeter band and the Brick Lane
    street's `perimeter` and reads the bind, the progression and the beds' levels (millibels) on the way: the
    one side's bed fades out and the other's in over a few metres, 50/50 (-602 mB each) at the edge, and
    beyond the band the area under the listener plays alone.
"""

import os
from pathlib import Path
import re
import subprocess

from check_saves import DATA, ROOT


SOUND = Path(os.environ.get("ZD_SOUND", ROOT / "engine/build/zd_sound"))


def sound(*args):
    result = subprocess.run([str(SOUND), str(DATA), *args], cwd=ROOT, capture_output=True, text=True,
                            errors="backslashreplace")
    assert result.returncode == 0, result.stderr + result.stdout
    return result.stdout


def scan(state):
    """{(field, layer, bind): (held, low, high, jumps, 'held over' line)} of the type 4 binds of a --scan-binds run."""
    out = {}
    lines = sound("--wog", state, "--scan-binds").splitlines()
    for i, line in enumerate(lines):
        m = re.match(r"bind (\S+) L(\d) (.+?)\s+type 4 held\s+(\d+) range (\S+)\.\.(\S+) jumps (\d+)", line)
        if m:
            assert lines[i + 1].startswith("    held over:"), lines[i + 1]
            out[(m[1], int(m[2]), m[3])] = (int(m[4]), float(m[5]), float(m[6]), int(m[7]), lines[i + 1].strip())
    return out


def walk(state, path):
    """[(position, state line)] of a --probe-fields run: the first field's layer 0 state at each point."""
    log = sound("--wog", state, "--probe-fields", "--path", path)
    out = []
    position = None
    for line in log.splitlines():
        m = re.match(r"probe (\S+): ", line)
        if m:
            position = m[1]
            continue
        m = re.match(r"  (?:SND_SNF_MThaToBe|SND_BrickLane_SNF)\.obj L0 state (\d)(?:: (.*))?", line)
        if m and position:
            out.append((position, int(m[1]), m[2] or ""))
            position = None
    return out


def main():
    assert DATA.is_dir() and SOUND.is_file(), "provide ZD_DATA and ZD_SOUND"

    # The Tower beach (M10): UnderPerimeter and UnderPerimeter2, in both layers (the fade of the beach and the
    # reverb mix); the sides are the Beach and UnderTheBridge areas
    tower = scan("M10_TowerBeachtoTowerSAS1")
    assert len(tower) == 4, tower
    for (field, layer, name), (held, low, high, jumps, over) in tower.items():
        assert field == "SND_SNF_MThaToBe.obj" and name in ("UnderPerimeter", "UnderPerimeter2"), (field, name)
        assert held > 20000 and low < 0.001 and high > 0.999, (name, held, low, high)  # 0 to 1 over the band
        assert "sides: Beach" in over and "UnderTheBridge (" in over, over
    assert tower[("SND_SNF_MThaToBe.obj", 0, "UnderPerimeter")][:4] == (22821, 0.0, 1.0, 31)
    assert tower[("SND_SNF_MThaToBe.obj", 0, "UnderPerimeter2")][:4] == (34592, 0.0, 1.0, 96)
    assert "Cave 1520" in tower[("SND_SNF_MThaToBe.obj", 0, "UnderPerimeter2")][4]
    print("ok  Tower beach: UnderPerimeter holds 22,821 samples and UnderPerimeter2 34,592 (both layers), the progression "
          "runs 0 to 1, the sides are the Beach and UnderTheBridge areas")

    # The Brick Lane street (M11): the `perimeter` bind of the street field (flags 2, updated alone), a band
    # round a rectangle between the SmallStreet and the Square, continuous (no jumps)
    gas = scan("M11_GasStationtoGasStationSAS1")
    assert list(gas) == [("SND_BrickLane_SNF.obj", 0, "perimeter")], gas
    held, low, high, jumps, over = gas[("SND_BrickLane_SNF.obj", 0, "perimeter")]
    assert (held, jumps) == (134772, 0) and low < 0.001 and high > 0.999, gas
    assert "sides: SmallStreet" in over and "Square (" in over and "Room 2344" in over, over
    print("ok  Brick Lane: the street's perimeter holds 134,772 samples, 0 to 1 without a jump, between SmallStreet and Square")

    # The listener across the Tower beach's UnderPerimeter band (field space x -37, world x -237.6): the Beach
    # bed fades out and UnderTheBridge's in over the band's outer ~3 m; 50/50 at the edge (-602 mB each);
    # in the band's middle the area under the listener (UnderTheBridge) plays alone; and out again
    ys = (-121, -119.5, -118, -117.3, -116.7, -113.2, -112, -110)
    steps = walk("M10_TowerBeachtoTowerSAS1", ";".join(f"-237.6,{y},-19" for y in ys))
    assert len(steps) == len(ys), steps
    expected = [
        (1, None),                       # on the Beach, beyond the band
        (2, (0.0718, -65, -2289)),       # 2 m from the edge: almost all Beach
        (2, (0.4467, -514, -700)),
        (2, (0.5000, -602, -602)),       # the edge: 50/50
        (1, None),                       # inside: the area under the listener plays alone
        (2, (0.5000, -602, -602)),       # the far edge
        (2, (0.2655, -268, -1152)),
        (1, None),                       # out on the Beach again
    ]
    for (position, state, text), (want_state, want) in zip(steps, expected):
        assert state == want_state, (position, state, text)
        if want:
            m = re.search(r"bind UnderPerimeter, Beach / UnderTheBridge, progression (\S+), open 1.00, volumes (-?\d+) / (-?\d+) mB", text)
            assert m and abs(float(m[1]) - want[0]) < 6e-5 and (int(m[2]), int(m[3])) == want[1:], (position, text)
    print("ok  Tower beach: across UnderPerimeter the beach bed (-65, -514, -602 mB) and UnderTheBridge's (-2289, -700, -602 mB) "
          "cross-fade over ~3 m, 50/50 at the edge, then the area alone")

    # The Brick Lane street's perimeter (field space y -5, world y 91.1), flags 2: the SmallStreet bed gives way to
    # the Square's across the band, 50/50 at the edge
    xs = (-164, -158, -156, -154, -152, -150, -147)
    steps = walk("M11_GasStationtoGasStationSAS1", ";".join(f"{x},91.1,0" for x in xs))
    assert len(steps) == len(xs), steps
    expected = [(1, None), (2, (0.1775, -170, -1502)), (2, (0.4407, -505, -712)), (2, (0.5000, -602, -602)),
                (2, (0.5349, -665, -544)), (2, (0.7349, -1153, -268)), (1, None)]
    for (position, state, text), (want_state, want) in zip(steps, expected):
        assert state == want_state, (position, state, text)
        if want:
            m = re.search(r"bind perimeter, SmallStreet / Square, progression (\S+), open 1.00, volumes (-?\d+) / (-?\d+) mB", text)
            assert m and abs(float(m[1]) - want[0]) < 6e-5 and (int(m[2]), int(m[3])) == want[1:], (position, text)
    print("ok  Brick Lane: across the street's perimeter the SmallStreet bed (-170, -602, -1153 mB) gives way to the Square's "
          "(-1502, -602, -268 mB)")


if __name__ == "__main__":
    main()
