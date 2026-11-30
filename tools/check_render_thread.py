#!/usr/bin/env python3
"""The render thread against its oracle (docs/after-finishing/render-thread.md, 4.2): the threaded mode's frames must equal
the `inline` mode's, bit for bit.

`inline` (ZD_RENDER_THREAD=inline) is the exe's order of the frame with the render thread on, on one thread: TIME's step, the
hand-over of the last frame's data (the submit rows, the host's items, the draw), the update, the tail. `1` is the same
sequence of calls with the draw on a second thread (the K3D_Render thread: Host/Render/RenderThread). The two draw the same
frames from the same submissions, so a pixel that differs is a race in our code: the draw read something the next frame's
update changed. The frames are the offscreen windows' frames (`--front-end-play`, the live loop's `Viewer::update` with the
script's input), written by `--front-end-play-shots N` (every Nth frame) and at the end.

Scenarios: the front end's menu (FIRe, STR text, the pointer, the fades), a play session in the Safe House with the pause
menu and the game on again (the HUD, run-time lights, the first-person body), the Front Gates' mounted weapon fired (the
muzzle flash and the tracers: run-time particles, trails, effects, lights), and the Nightmare's first minutes (the loading
screen, the level swap, the cinematic's cameras). For each, the frames of the two modes are compared
with no tolerance; the sync order is not compared (it draws only the frames asked for, so its post chain's history differs:
docs/after-finishing/render-thread.md, 4.3).
"""

import os
from pathlib import Path
import subprocess
import sys
import tempfile

import numpy
from PIL import Image

ZOMBI = os.environ["ZD_ZOMBI"]
DATA = os.environ["ZD_DATA"]
SIZE = "640x360"

SCENARIOS = [
    ("front_end_menu", [], "200 .;1 Enter;100 .;1 Down;40 . pointer=0.3,0.55", 20, 0),
    ("safehouse_pause", ["--wog", "M01M02_SafeHouseRoomSASS", "--play"],
     "800 .;1 Esc;20 .;1 Up;20 .;1 Enter;20 .;1 Left;20 .;1 Enter;200 .", 40, 0),
    ("gates_mounted_weapon", ["--wog", "M04M05_FrontGatestoFrontGatesSASshelter", "--play", "--play-profile", "rebirth",
                              "--play-start", "0.1,28.27,-0.09,201.36"], "90 .;1 E;5 LMB;60 .;1 E;120 W;60 .", 25, 0),
    ("nightmare_start", ["--wog", "M00_Nightmare", "--play", "--play-start", "-21.87,-37.3,-40.1,270"],
     "30 .;2 E;564 .", 30, 360),
]


def run(mode, scenario, scratch):
    """The scenario's frames in one mode: their paths by frame, and the program's log."""
    name, options, script, shots, _ = scenario
    out = scratch / f"{name}_{mode}.png"
    env = dict(os.environ, ZD_RENDER_THREAD=mode, ZD_SAVE_DIR=str(scratch / f"save_{name}_{mode}"),
               ZD_CONFIG_DIR=str(scratch / f"save_{name}_{mode}" / "config"))
    command = [ZOMBI, "--data", DATA, "--size", SIZE, *options, "--front-end-play", script, "--front-end-play-shots",
               str(shots), "--screenshot", str(out)]
    result = subprocess.run(command, env=env, capture_output=True, text=True, timeout=1800)
    assert result.returncode == 0, f"{name} ({mode}) exited with {result.returncode}:\n{result.stderr[-2000:]}"

    return sorted(scratch.glob(f"{name}_{mode}*.png")), result.stdout + result.stderr


def main():
    with tempfile.TemporaryDirectory(prefix="zd-render-thread-") as folder:
        scratch = Path(folder)
        for scenario in SCENARIOS:
            name = scenario[0]
            inline, _ = run("inline", scenario, scratch)
            threaded, log = run("1", scenario, scratch)
            assert inline and len(inline) == len(threaded), f"{name}: {len(inline)} frames inline, {len(threaded)} threaded"
            assert "render thread:" in log, f"{name}: the threaded run did not run the render thread"

            # (the loading screen's Bink video plays on the wall clock: its frames differ from one run to the next in any one
            # mode, so the scenario that shows it compares the frames from the level's commit on)
            from_frame = scenario[4]
            frame_of = lambda path: int(path.stem.rsplit("_", 1)[1]) if path.stem.rsplit("_", 1)[1].isdigit() else 10**9
            pairs = [(a, b) for a, b in zip(inline, threaded) if frame_of(a) >= from_frame]
            different = []
            for a, b in pairs:
                first = numpy.asarray(Image.open(a).convert("RGB"), dtype=numpy.int16)
                second = numpy.asarray(Image.open(b).convert("RGB"), dtype=numpy.int16)
                if first.shape != second.shape or (first != second).any():
                    different.append(a.name)

            assert not different, f"{name}: the threaded frames differ from inline's: {', '.join(different)}"
            print(f"ok {name}: {len(pairs)} frames, threaded equals inline bit for bit")

    print("render thread: threaded equals inline")


if __name__ == "__main__":
    try:
        main()
    except AssertionError as error:
        print(f"AssertionError: {error}")
        sys.exit(1)
