#!/usr/bin/env python3
"""The render thread's stopwatch (docs/after-finishing/render-thread.md, 7.3): the time of the same session's frames with the
frame's draw in line (the sync order, with `--bench` so that every frame is drawn), on the caller's thread (`inline`) and on
the render thread (`1`). It prints the times and asserts nothing: they depend on the machine and on what else runs on it
(the regression's own jobs included), so the lines carry their numbers in milliseconds, which the regression drops from the
output it compares (`ms`). What the case does check is that the three runs finish and that the threaded run drew every frame.

The session is the Safe House's play frames, 600 of them (ten seconds of the scene: the HUD, the lights, the first-person
body, the particles); the load is the same for the three runs, so the difference of the totals is the frames'. The threaded
mode's overlap shows as the main thread's wait (`the main thread waited`) being less than the draws' time.
"""

import os
import re
import subprocess
import sys
import tempfile
import time
from pathlib import Path

ZOMBI = os.environ["ZD_ZOMBI"]
DATA = os.environ["ZD_DATA"]
SIZE = "1280x720"
WOG = "M01M02_SafeHouseRoomSASS"
FRAMES = 600
SCRIPT = f"300 .;{FRAMES - 300} ."

MODES = [("sync (the draw in line)", "0", ["--bench", "0"]), ("inline", "inline", []), ("threaded", "1", [])]
THREAD_LINE = re.compile(r"render thread: (\d+) frames, the main thread waited ([\d.]+) ms, the draws took ([\d.]+) ms")


def run(mode, extra, scratch, label):
    save = scratch / f"save_{mode}"
    env = dict(os.environ, ZD_RENDER_THREAD=mode, ZD_SAVE_DIR=str(save), ZD_CONFIG_DIR=str(save / "config"))
    command = [ZOMBI, "--data", DATA, "--size", SIZE, "--wog", WOG, "--play", "--front-end-play", SCRIPT, *extra,
               "--screenshot", str(scratch / f"{mode}.png")]
    started = time.monotonic()
    result = subprocess.run(command, env=env, capture_output=True, text=True, timeout=1800)
    seconds = time.monotonic() - started
    assert result.returncode == 0, f"{label} exited with {result.returncode}:\n{result.stderr[-2000:]}"

    return seconds * 1000.0, result.stdout + result.stderr


def main():
    with tempfile.TemporaryDirectory(prefix="zd-render-thread-time-") as folder:
        scratch = Path(folder)
        totals = {}
        for label, mode, extra in MODES:
            total, log = run(mode, extra, scratch, label)
            totals[mode] = total
            print(f"stopwatch {label}: {total:.0f} ms for the run, {FRAMES} frames")
            found = THREAD_LINE.search(log)
            if mode != "0":
                assert found, f"{label}: the render thread's line is missing"
                frames, waited, drawn = int(found[1]), float(found[2]), float(found[3])
                assert frames >= FRAMES - 1, f"{label}: the thread drew {frames} of {FRAMES} frames"
                print(f"stopwatch {label}: the main thread waited {waited:.0f} ms, the draws took {drawn:.0f} ms")

        print(f"stopwatch: threaded minus sync {totals['1'] - totals['0']:.0f} ms, "
              f"inline minus sync {totals['inline'] - totals['0']:.0f} ms (the sync run also holds --bench's own work)")

    print("render thread stopwatch: the three runs finished, every frame drawn")


if __name__ == "__main__":
    try:
        main()
    except AssertionError as error:
        print(f"AssertionError: {error}")
        sys.exit(1)
