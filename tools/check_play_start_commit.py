#!/usr/bin/env python3
"""A level state's commit inside the viewer's own start (`--play`) ends cleanly.

`ZOMBI --wog M02_SupermarketSAS1 --play --front-end-play "100 ."` ended in EXC_BAD_ACCESS (the performance
report, 2026-11-13, `snd::System::setListener` on a `this` that was a key): `Viewer`'s constructor starts the
session (`--play`), whose first frames commit the level state's load, and the commit's host callback replaces the
sound world (`snd::SoundWorld`, one per scene, as the game's sound objects go with their worlds, 0x610FD0). The
callback told the viewer of the new world only once the viewer existed, so a commit inside the constructor left
the viewer with the destroyed world and the first `Viewer::update` updated it. The viewer now reads the world's
owner each time. A state change through a door (`check_load_no_page_flip.py`'s door) commits in an update, after
the viewer exists, and never showed it.

Runs the live window's own frames offscreen (ZOMBI --front-end-play, synchronous loads) with isolated temporary
saves, with the sound on, and requires a clean exit and the run's screenshot.
"""
import os
from pathlib import Path
import subprocess
import sys
import tempfile

ROOT = Path(__file__).resolve().parent.parent
DATA = Path(os.environ.get("ZD_DATA", ROOT / "references/app_339230/depot_339231/Data"))
from zombi_app import ZOMBI

FRAMES = 100
CASES = (
    ("the Supermarket's airlock state, started as a player", ["--wog", "M02_SupermarketSAS1", "--play"]),
    ("the Safe House's airlock state, started as a player", ["--wog", "M01M02_SafeHouseSUBtoSafeHouseSAS1", "--play"]),
)


def run(root, args):
    save = Path(tempfile.mkdtemp(prefix="save-", dir=root))
    config = Path(tempfile.mkdtemp(prefix="config-", dir=root))
    shot = root / "end.png"
    shot.unlink(missing_ok=True)
    result = subprocess.run([str(ZOMBI), "--data", str(DATA), *args, "--front-end-play", f"{FRAMES} .",
                             "--size", "960x540", "--screenshot", str(shot)],
                            cwd=ROOT, env={**os.environ, "ZD_SAVE_DIR": str(save), "ZD_CONFIG_DIR": str(config)},
                            text=True, errors="replace", stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
    return result, shot


def main():
    with tempfile.TemporaryDirectory(prefix="zd-play-start-") as folder:
        for name, args in CASES:
            result, shot = run(Path(folder), args)
            assert result.returncode == 0, f"{name}: exit {result.returncode}\n{result.stdout[-1500:]}"
            assert shot.exists(), f"{name}: no screenshot"
            print(f"ok {name}")


if __name__ == "__main__":
    try:
        main()
    except AssertionError as error:
        print(f"FAIL {error}", file=sys.stderr)
        sys.exit(1)
