#!/usr/bin/env python3
"""The Nursery's night-light turns the star pattern it projects on the ceiling.

`OMNI_10` (`87D0E0B5`, a spot with shadows and the projected texture `nursery_light02.tex`) loops
a track of one event, 6 frames (0.1 s) apart, that calls `OBJ_RotateLocalY(me, 0.01)` (token
`0x1BC3FFFF`, `0x6D1860` -> `0x6D18F0` -> `OBJ_RotateLocal(me, 0, angle, 0)`, `0x6D1A00`). The
spin reader only knew the three-float `OBJ_RotateLocal` call (the Ravens Flat disco lights), so
the Nursery's stars stood still (docs/formats/lighting.md, Spinning lights). Offscreen renders of
the room from under the ceiling, at several level times:

  - two times in the same 0.1 s loop give the same picture (the light turns by whole events);
  - times 15 s apart (150 events, 1.5 rad) give a different pattern on the ceiling;
  - the same time twice gives the same picture (the render is deterministic).

The pictures are written to a temporary folder.
"""

import os
from pathlib import Path
import subprocess
import tempfile

import numpy as np
from PIL import Image

from check_saves import DATA, ROOT, ZOMBI

WOG = "M12_NurserySAS1toNursery"
# the player's eye where the playtest saw it (feet 42.141, 203.315, -12.097, yaw -54.2), looking up at
# the ceiling the light (OMNI_10, 45.68, 198.76, -11.83, aimed along 0.25, 0.20, 0.95) throws stars on
CAMERA = "42.141,203.315,-10.5,-54.2,38"


def render(folder, name, time):
    out = folder / f"{name}.png"
    env = {**os.environ, "ZD_SAVE_DIR": str(folder / name), "ZD_CONFIG_DIR": str(folder / name / "config")}
    result = subprocess.run([str(ZOMBI), "--data", str(DATA), "--size", "800x450", "--wog", WOG, "--camera", CAMERA,
                             "--time", str(time), "--screenshot", str(out)],
                            cwd=ROOT, env=env, text=True, errors="backslashreplace", capture_output=True)
    assert result.returncode == 0 and out.is_file(), result.stdout[-1500:] + result.stderr[-1500:]
    return np.asarray(Image.open(out).convert("RGB"), dtype=np.int32), result.stdout + result.stderr


def differing(a, b):
    # the ceiling's rows: the window at the bottom right has its own animation
    return int(np.count_nonzero(np.abs(a - b)[:300].max(axis=2) > 2))


def main():
    assert ZOMBI.is_file() and DATA.is_dir(), "build ZOMBI.app; set ZD_ZOMBI and ZD_DATA"
    with tempfile.TemporaryDirectory(prefix="zd-star-projector-") as scratch:
        folder = Path(scratch)
        first, log = render(folder, "t0", 0.01)
        assert "spins by" in log and "0.1000 s" in log, "the night-light's event track is not read as a spin"
        print("ok  the night-light's track is read as a spin (0.01 rad every 0.1 s about its Y axis)")

        step, _ = render(folder, "t1", 0.11)
        assert differing(first, step) >= 1000, "one event of the track (0.11 s) did not turn the pattern"
        print("ok  each event of the track turns the pattern")

        again, _ = render(folder, "t0b", 0.01)
        assert differing(first, again) == 0, "the same time rendered twice differs"
        print("ok  the same time renders the same picture")

        same_loop, _ = render(folder, "t0c", 0.09)
        assert differing(first, same_loop) == 0, "the pattern moved inside one 0.1 s loop"
        print("ok  inside one loop of the track the pattern stands still")

        later, _ = render(folder, "t15", 15.01)
        moved = differing(first, later)
        assert moved >= 10000, f"the projected stars did not turn in 15 s ({moved} pixels differ)"
        print("ok  15 s later the projected pattern has turned")


if __name__ == "__main__":
    main()
