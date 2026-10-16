#!/usr/bin/env python3
"""A shelter save continued, quit during the Prepper's line, continued again (gameplay/flow/saves.md 5).

The user's Front Gates shelter save (references/user-saves-20261016, copied into a temporary folder
at run time; never into the repo) is continued from the live front end (zd_viewer --front-end-play,
synchronous loads) with the loading video skipped:
  - the resume cinematic (CineEVT_RTC_BuckFG_Shelter) holds the TV's view from the set-up, so the
    actor's first puppets (0x100E2BD0 -> 0x100E47B0, at the spawn) are the third person's, seen in no
    view, until the camera gives the view back and the first person's takes it: no second survivor
    standing beside the bed in the cinematic;
  - the Prepper's radio line plays with its static (Sfx_Speaker_DRC_static_Lp); quit from the pause
    menu while it plays: the front end's commit reinitialises the world, whose SLib reset destroys
    every instance (0x601880 -> 0x5C0D60 -> 0x5C32E0), so the main menu plays its music alone;
  - the quit writes nothing (the save files unchanged), and the same session's second continue plays
    the wake-up again: the load's reinit gives every object its file's custom bits back (0x632250),
    the cinematic survivor's bit 1 that the first wake-up set included, which the cinematic's start
    test (Test_OBJ_CustomBits, inverted) reads.
"""
import os
from pathlib import Path
import re
import shutil
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parent.parent
DATA = Path(os.environ.get("ZD_DATA", ROOT / "references/app_339230/depot_339231/Data"))
VIEWER = Path(os.environ.get("ZD_PLAYER", ROOT / "engine/build/zd_player")).parent / "zd_viewer"


def common_checkout():
    # A managed worktree has no references/: the main checkout's (read-only here)
    out = subprocess.run(["git", "rev-parse", "--git-common-dir"], cwd=ROOT, text=True, capture_output=True).stdout
    return (ROOT / out.strip()).resolve().parent


SAVES = Path(os.environ.get("ZD_USER_SAVES", common_checkout() / "references/user-saves-20261016"))

# Continue (the start screen, CAMPAIGN, CONTINUE, the slot), the loading video skipped; 430 frames on,
# with the Prepper's line playing, the pause menu's Quit and its Yes; then the same again
CONTINUE = "29 .;1 Enter;40 .;1 Enter;60 .;1 Enter;40 .;1 Enter;150 .;1 Enter"
QUIT = "430 .;1 Esc;20 .;1 Up;20 .;1 Enter;20 .;1 Left;20 .;1 Enter"
AGAIN = "60 .;1 Enter;60 .;1 Enter;40 .;1 Enter;150 .;1 Enter;700 ."
SHELTER = "M04M05_FrontGatesSASshelter.wog"


def lines(text, pattern):
    return [(int(m[1]), m[2]) for m in re.finditer(rf"^front-end-play frame (\d+) {pattern}$", text, re.M)]


def wake(text, start, end, which):
    # The puppets from the spawn (the start state 0x13) until the next state 0x15 or 0x1E or the end
    spawn = [f for f, s in lines(text, r"state (0x13) .*") if start < f < end]
    assert spawn, f"{which}: no spawn"
    puppets = [(f, p) for f, p in lines(text, r"puppet (\d views \w+)") if spawn[0] <= f < end]
    assert puppets[:2] and puppets[0][1] == "2 views 0" and puppets[1][1] == "1 views 1", f"{which}: puppets {puppets}"
    print(f"ok  {which}: the actor's first puppet is the third person's in no view at the spawn ({puppets[0][0] - spawn[0]} "
          f"frames after the start), the first person's in the TV's view {puppets[1][0] - puppets[0][0]} frames later")


def main():
    assert VIEWER.is_file() and DATA.is_dir(), "build zd_viewer; set ZD_PLAYER (its folder) and ZD_DATA"
    assert (SAVES / "ZombiU_data_0").is_file(), f"no user save in {SAVES} (ZD_USER_SAVES)"
    with tempfile.TemporaryDirectory(prefix="zd-wake-resume-") as tmp:
        saves = Path(tmp) / "saves"
        saves.mkdir()
        for f in ("ZombiU_data_0", "ZombiU_info_0", "ZombiU_global"):
            shutil.copyfile(SAVES / f, saves / f)
        before = {f.name: f.read_bytes() for f in saves.iterdir()}
        script = ";".join([CONTINUE, QUIT, AGAIN])
        result = subprocess.run([str(VIEWER), "--data", str(DATA), "--front-end-play", script, "--front-end-play-sounds",
                                 "--front-end-play-puppet", "--front-end-play-live-sounds",
                                 "--screenshot", str(Path(tmp) / "end.png"), "--size", "320x180"],
                                cwd=ROOT, env={**os.environ, "ZD_SAVE_DIR": str(saves), "ZD_CONFIG_DIR": tmp},
                                text=True, stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
        out = result.stdout
        assert result.returncode == 0, out[-2000:]
        loads = [f for f, s in lines(out, r"level (\S+)") if s == SHELTER]
        assert len(loads) == 2, f"the shelter loaded at {loads}"
        pause = [f for f, _ in lines(out, r"state (0x15) .*")]
        menu = [f for f, _ in lines(out, r"state (0xb) .*") if f > loads[0]]
        assert pause and menu, "no pause or no return to the menu"
        wake(out, loads[0], pause[0], "first continue")

        static = [f for f, s in lines(out, r"sound (.*)") if s.startswith("Sfx_Speaker_DRC_static_Lp.set") and f < pause[0]]
        assert static, "the Prepper's line played without its static"
        live = [s for f, s in lines(out, r"live (.*)") if f == menu[0]]
        assert live and not [s for s in live if "Sfx_Speaker_DRC" in s], f"live in the menu: {live}"
        print(f"ok  quit during the Prepper's line: its static from frame {static[0]}, the menu with "
              f"{', '.join(s.split(' (')[0] for s in live)} alone")

        after = {f.name: f.read_bytes() for f in saves.iterdir()}
        assert after == before, "the quit changed the save files"
        print("ok  the quit wrote nothing: the three save files unchanged")
        wake(out, loads[1], 1 << 30, "second continue")


if __name__ == "__main__":
    main()
