#!/usr/bin/env python3
"""The loading screens' videos in the live window: they start with the load and play while it runs.

The game flow's loading (0x1019E040) asks the loader for the level state and its loading screen
(0x1019D7B0) starts the cinematic in the same frame; the exe's loader works on its own thread, so
the state isn't loaded (0x101B2540) until well after the video's first frame. The live window loads
on the loader's worker too; this runs its own frames offscreen (zd_viewer --front-end-play, paced
at 60 Hz with the worker, --front-end-play-async) and checks that the video's first frame comes the
frame after the loading screen's and the level commits only later, while the video plays: New Game's
intro (M00) from the plain boot, and a Safe House door's area change in --play. A Continue from a
save made at a death has no loading cinematic (the menu's guard 0x1019D150: a save with a new
character), so the rebirth's film is the first video, once the state is loaded. Each run goes on
past its script until the line it checks last comes (--front-end-play-until): the worker's load
takes wall-clock time, which a loaded machine stretches past a fixed count of frames.

Uses the installed data and isolated temporary saves. The frame numbers depend on the machine's
speed, so only the order is printed.
"""
import os
from pathlib import Path
import re
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parent.parent
DATA = Path(os.environ.get("ZD_DATA", ROOT / "references/app_339230/depot_339231/Data"))
PLAYER = Path(os.environ.get("ZD_PLAYER", ROOT / "engine/build/zd_player"))
VIEWER = PLAYER.parent / "zd_viewer"


def run(folder, until, *args):
    folder.mkdir(parents=True, exist_ok=True)
    result = subprocess.run([str(VIEWER), "--data", str(DATA), *args, "--front-end-play-async",
                             "--front-end-play-until", until,
                             "--screenshot", str(folder / "end.png"), "--size", "320x180"],
                            cwd=ROOT, env={**os.environ, "ZD_SAVE_DIR": str(folder), "ZD_CONFIG_DIR": str(folder)},
                            text=True, stdout=subprocess.PIPE, stderr=subprocess.PIPE)
    assert result.returncode == 0, result.stderr[-2000:]
    return result.stdout


def first(text, pattern):
    found = re.search(rf"^front-end-play frame (\d+) {pattern}(?: \(.*\))?$", text, re.M)
    assert found, f"no '{pattern}'"
    return int(found[1])


def check(name, text, level):
    screen = first(text, "state 0xe")
    video = first(text, "videos 1")
    loaded = first(text, f"level {re.escape(level)}")
    assert video == screen + 1, f"{name}: the video at frame {video}, the loading screen at {screen}"
    assert loaded > video, f"{name}: {level} committed at frame {loaded}, before the video ({video})"
    print(f"ok  {name}: the video starts the frame after the loading screen; {level} commits while it plays")


def main():
    assert VIEWER.is_file() and DATA.is_dir(), "build zd_viewer; set ZD_PLAYER (its folder) and ZD_DATA"
    with tempfile.TemporaryDirectory(prefix="zd-loading-video-") as folder:
        root = Path(folder)
        intro = run(root / "intro", "level M00_Nightmare.wog",
                    "--front-end-play", "200 .;1 Enter;60 .;1 Enter;80 .;1 Enter;60 .;1 Enter;400 .")
        check("New Game's intro", intro, "M00_Nightmare.wog")
        door = run(root / "door", "level M02_SupermarketSAS1.wog", "--wog", "M01M02_SafeHouseSUBtoSafeHouseSAS1", "--play",
                   "--play-start", "-34.17,-50.4,60.9,270", "--front-end-play", "30 .;2 E;300 .")
        check("the Safe House door", door, "M02_SupermarketSAS1.wog")
        # A death in the Safe House subway saves the rebirth's state (a new character); Continue
        # from the menu loads it with no loading cinematic: no state 0xE, the film after the load
        saved = root / "rebirth"
        saved.mkdir()
        death = subprocess.run([str(PLAYER), str(DATA), "--wog", "M01M02_SafeHouseSUBtoSafeHouseSAS1",
                                "--start", "-11,-14.278,60.92,180", "--paf", "0x1008001,1000,2", "--paf-count", "1",
                                "--input", "500 .;2 Enter;300 ."],
                               cwd=ROOT, env={**os.environ, "ZD_SAVE_DIR": str(saved), "ZD_CONFIG_DIR": str(saved)},
                               text=True, capture_output=True)
        assert death.returncode == 0 and (saved / "ZombiU_data_0").is_file(), "no save made at the death"
        resumed = run(saved, "videos 1", "--front-end-play", "29 .;1 Enter;40 .;1 Enter;60 .;1 Enter;40 .;1 Enter;300 .")
        assert not re.search(r"^front-end-play frame \d+ state 0xe\b", resumed, re.M), "a loading cinematic"
        loaded = first(resumed, "level M01M02_SafeHouseRoomSASS.wog")
        video = first(resumed, "videos 1")
        assert video > loaded, f"the first video at frame {video}, before the rebirth's state loaded ({loaded})"
        print("ok  Continue after a death: no loading cinematic; the rebirth's film is the first video, after the load")


if __name__ == "__main__":
    main()
