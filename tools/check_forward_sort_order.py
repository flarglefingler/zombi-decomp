#!/usr/bin/env python3
"""The Safe House monitors' picture is never in the transparency list, so its scanline overlay is always drawn over it.

The picture (`CCTVmonitor_MB_M01_BOB_Intro`, `Screen_SafeHouse02.mta` layer 0) is a K3D_material_SelfIllum layer, and
the exe's pass mask for it (vt+0x28, `0x4F5FA0`) is `0x120` when its `+0x5C` is clear and its blend state is 0x1B or
0x1A (every shipped layer): the G-buffer list's `0x20` and `0x100`, the list the pass "End final shading" draws after
the deferred lights (`0x4C90C0`, split off the G-buffer list by `0x4A9BC0`), not the transparency list's `0x8`. Its
overlay (`CineCCTV_FX01monitor`, SplashRabbids layers, `0x8`) is in the transparency list, so it is drawn after the
picture in every view. The engine had put the picture in the transparency list: the two items are 0.75 mm apart, their
keys (0x4D10D0: the float depth's bits >> 3, 2 mm at 3000) are equal in about half the views, and the exchange sort
(`0x4A6BA0` below 60 items) leaves equal keys in an order the other entries decide, so the overlay was drawn first
(the screen dark, only scanlines) in some views of a live camera and the picture in the next (the live report
2026-11-24). render_order.md 7 (1), deviations.md T312.

Sweeps at the desk with ZD_LOG_FORWARD=1 in one process (--replay), 1 cm steps along x, 1 cm steps toward the
monitors, 0.5 degree yaw steps: no entry of the picture is in the transparency list of any view and the overlay is in
the views where the monitor is. Isolated save and config folders; no game data in the repository.
"""

import os
from pathlib import Path
import re
import subprocess
import tempfile

from check_saves import DATA, ROOT, ZOMBI

WOG = "M01M02_SafeHouseRoomSASS"
BASE = (-79.30, 1.50, 59.5, 0.0, 0.0)  # 2.5 m from the monitors, looking straight at them
PAIRS = {"monitor 1": ("CCTVmonitor_MB_M01_BOB_Intro.obj", "CineCCTV_FX01monitor.obj"),
         "monitor 2": ("CCTVmonitor_MB_M01_BOB_Intro03.obj", "CineCCTV_FX02monitor.obj")}


def poses():
    x, y, z, yaw, pitch = BASE
    sweeps = {
        "x": [(x + 0.01 * i, y, z, yaw, pitch) for i in range(-30, 31)],
        "yaw": [(x, y, z, yaw + 0.5 * i, pitch) for i in range(-30, 31)],
        "dist": [(-80.6 + 0.04 * i, y, z, yaw, pitch) for i in range(0, 70)],
    }
    return [(name, pose) for name, ps in sweeps.items() for pose in ps]


def parse(text):
    """One record per forward list: (the selector's count, {monitor: draw position of the video and the overlay})."""
    frames = []
    count = None
    rows = None
    for line in text.splitlines():
        m = re.match(r"forward sort:\s*(\d+) items", line)
        if m:
            count = int(m.group(1))
            continue
        if re.match(r"forward list: \d+ entries", line):
            if rows is not None:
                frames.append((count, rows))
            rows = []
            continue
        if rows is not None and re.match(r"\s+z\d depth", line):
            rows.append(line)
        elif rows is not None and not line.startswith("  "):
            frames.append((count, rows))
            rows = None
    if rows is not None:
        frames.append((count, rows))
    out = []
    for count, rows in frames:
        found = {}
        for name, (video, overlay) in PAIRS.items():
            v = next((i for i, r in enumerate(rows) if f" {video} " in r and "layer 0" in r), None)
            o = next((i for i, r in enumerate(rows) if f" {overlay} " in r), None)
            found[name] = (v, o)
        out.append((count, found))
    return out


def main():
    assert ZOMBI.is_file() and DATA.is_dir(), "build ZOMBI.app; set ZD_ZOMBI and ZD_DATA"
    cases = poses()
    with tempfile.TemporaryDirectory(prefix="zd-forward-sort-") as scratch:
        folder = Path(scratch)
        cameras = folder / "cameras.txt"
        with open(cameras, "w") as f:
            f.write("# size 160x90 fov 60\n")
            for i, (_, p) in enumerate(cases):
                f.write("%.4f,%.4f,%.4f,%.4f,%.4f 0.001 %.4f\n" % (*p, 100.0 + 0.001 * i))

        env = {**os.environ, "ZD_LOG_FORWARD": "1", "ZD_SAVE_DIR": str(folder / "save"),
               "ZD_CONFIG_DIR": str(folder / "save" / "config"), "ZD_HIDE_GAME_HUD": "1"}
        result = subprocess.run([str(ZOMBI), "--data", str(DATA), "--wog", WOG, "--play", "--play-generator",
                                 "--play-activator", "CineEVT_CCTVmonitor_MB_M01_BOB_Intro", "--play-input", "60 .",
                                 "--replay", str(cameras), "--screenshot", str(folder / "r.png")],
                                cwd=ROOT, env=env, text=True, errors="backslashreplace", capture_output=True)
        assert result.returncode == 0, result.stdout[-1500:] + result.stderr[-1500:]
        frames = parse(result.stdout + result.stderr)[-len(cases):]
        assert len(frames) == len(cases), f"{len(frames)} lists for {len(cases)} cameras"

        names = [name for name, _ in cases]
        for sweep in dict.fromkeys(names):
            mine = [f for f, n in zip(frames, names) if n == sweep]
            counts = [c for c, _ in mine]
            assert None not in counts, f"{sweep}: a list without the selector's count line (ZD_LOG_FORWARD)"
            in_list = sum(1 for _, found in mine for v, _ in found.values() if v is not None)
            overlays = sum(1 for _, found in mine for _, o in found.values() if o is not None)
            assert in_list == 0, f"{sweep}: the picture is in the transparency list in {in_list} views"
            assert overlays > 0, f"{sweep}: the overlay is in no view's transparency list (the setup shows no monitor)"
            print(f"ok  {sweep}: {len(mine)} views, the picture is in no transparency list, the overlay is in "
                  f"{overlays} monitor views (the selector counts {min(counts)} to {max(counts)} items)")


if __name__ == "__main__":
    main()
