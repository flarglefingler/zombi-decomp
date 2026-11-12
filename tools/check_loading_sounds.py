#!/usr/bin/env python3
"""The world's sounds through a loading video: held by the world's pause, released when it ends.

The game flow's loading (0x1019E040) pauses the world, and the world's pause pauses SLib's level 0
(0x601720 -> 0xC31AA0 -> 0x5C4070): what the commit starts meanwhile (M00's map fade-in snapshot,
the area beds) starts held (0x5C3860), and the end of loading's world reinit (0x1019DA00 ->
WOR_Reinit -> 0x601880 -> 0x5C0D60 -> 0x5C3E60) releases it, so it plays when the player gets in,
whether the video was skipped or ran to its end. M00's horde scream (SND_Amb_Sfx_Horde_Spawn_Part1)
is a kit of sector 1 without the control 0x20000, so the object pass does not step it before the
player's landing raises the sector (0x602FE0, deviations.md T333): it was started during the video
(and held) until then, and now starts when the player has landed. The survivor's own sounds
(footsteps, foley) play once in play.

Runs the live window's own frames offscreen (ZOMBI --front-end-play, synchronous loads) with the
level emitters' log (ZD_SND_LOG) and the gamecode's sounds (--front-end-play-sounds): New Game's intro
skipped, and run to its natural end; a Safe House door's area change in --play, its loading video
skipped and run out. Uses the installed data and isolated temporary saves.
"""
import os
from pathlib import Path
import re
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parent.parent
DATA = Path(os.environ.get("ZD_DATA", ROOT / "references/app_339230/depot_339231/Data"))
from zombi_app import HEADLESS, ZOMBI

# The first Enter waits for the start screen (state 0xb), which the boot reaches at frame 24 to 32
# depending on the machine's load: at 29 it was sometimes swallowed and the run never started
SKIP = "60 .;1 Enter;40 .;1 Enter;60 .;1 Enter;40 .;1 Enter;150 .;1 Enter;300 W;100 ."
NATURAL = "60 .;1 Enter;40 .;1 Enter;60 .;1 Enter;40 .;1 Enter;8900 .;300 W;100 ."
HORDE = "SND_Amb_Sfx_Horde_Spawn_Part1.obj plays"


def run(folder, script, *args):
    folder.mkdir(parents=True, exist_ok=True)
    result = subprocess.run([str(ZOMBI), "--data", str(DATA), *args, "--front-end-play", script, "--front-end-play-sounds",
                             "--screenshot", str(folder / "end.png"), "--size", "320x180"],
                            cwd=ROOT, env={**os.environ, "ZD_SAVE_DIR": str(folder), "ZD_CONFIG_DIR": str(folder),
                                           "ZD_SND_LOG": "1"},
                            text=True, stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
    assert result.returncode == 0, result.stdout[-2000:]
    return result.stdout.splitlines()


def index(lines, pattern):
    for i, line in enumerate(lines):
        if re.search(pattern, line):
            return i
    raise AssertionError(f"no '{pattern}'")


def held(line):
    found = re.search(r"held by the world's pause (\d+)\)", line)
    assert found, line
    return int(found[1])


def check(name, lines, horde=True):
    screen = index(lines, r"frame \d+ state 0xe ")
    end = index(lines, r"frame \d+ state 0xf ")
    setup = index(lines, r"frame \d+ state 0x10 ")
    play = index(lines[setup:], r"frame \d+ state 0x14 ") + setup
    if horde:
        scream = index(lines, re.escape(HORDE))
        assert play < scream, f"{name}: the horde's scream started before the player's landing raised its sector"
    assert held(lines[end]) >= 1, f"{name}: nothing held at the end of loading"
    assert held(lines[setup]) == 0, f"{name}: still held at the set-up"
    survivor = [l for l in lines[play:] if re.search(r"sound PC_(Fs|Fol)_", l)]
    assert survivor, f"{name}: no footstep or foley in play"
    what = ("M00's horde scream starts once the player has landed in its sector; what else the commit starts meanwhile is "
            if horde else "the new area's sounds started meanwhile ")
    print(f"ok  {name}: {what}held by the world's pause until the end of loading, released at the set-up; "
          f"the survivor's footsteps and foley play")


def main():
    assert ZOMBI.is_file() and DATA.is_dir(), "build ZOMBI.app; set ZD_ZOMBI and ZD_DATA"
    with tempfile.TemporaryDirectory(prefix="zd-loading-sounds-") as folder:
        root = Path(folder)
        check("New Game, the intro skipped", run(root / "skip", SKIP))
        check("New Game, the intro to its end", run(root / "natural", NATURAL))
        door = ("--wog", "M01M02_SafeHouseSUBtoSafeHouseSAS1", "--play", "--play-start", "-34.17,-50.4,60.9,270")
        check("the Safe House door, its video skipped", run(root / "door-skip", "30 .;2 E;240 .;2 Enter;90 .;300 W", *door),
              horde=False)
        check("the Safe House door, its video to its end", run(root / "door-end", "30 .;2 E;1420 .;300 W", *door),
              horde=False)


if __name__ == "__main__":
    main()
