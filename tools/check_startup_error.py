#!/usr/bin/env python3
"""The boot failures of the windowed game: the exe's "Startup error" box, then the run ends (docs/after-finishing/wave8-logging-parity.md, 3.1).

ZOMBI.exe's boot (0x45B830) shows a MessageBoxA titled "Startup error" for each of five failures (0x45BED0) and then runs
on into its main loop (0x45BF70 takes the 1 that 0x45BED0 returns as success: docs/known-bugs.md); ours shows the same box
with the same text and ends with exit status 1 (docs/deviations.md, Fatal errors). The box is written as a line on stderr
with ZD_FATAL_BOX=print, which is what this check reads; no window is ever opened (both failures come before it).

 - windowed, the Data folder missing: "Could not open BigFile <folder>", status 1;
 - windowed, a Data folder with no archive: the same;
 - an offline run (--screenshot) fails as it did: no box, the fatal handler's status 3.
The save and config folders are isolated by the caller (tools/regress.sh); nothing is written into the repository."""
import os
from pathlib import Path
import subprocess
import sys
import tempfile

ROOT = Path(__file__).resolve().parent.parent
ZOMBI = Path(os.environ.get("ZD_ZOMBI", ROOT / "engine/build/ZOMBI.app/Contents/MacOS/ZOMBI"))

TIMEOUT_SECONDS = 60
BOX_PREFIX = "fatal-box: Startup error: "


def run(*args):
    env = {**os.environ, "ZD_FATAL_BOX": "print"}
    return subprocess.run([str(ZOMBI), *args], env=env, text=True, errors="backslashreplace", stdout=subprocess.PIPE,
                          stderr=subprocess.PIPE, timeout=TIMEOUT_SECONDS)


def boxes(result):
    return [line[len(BOX_PREFIX):] for line in result.stderr.splitlines() if line.startswith(BOX_PREFIX)]


def main():
    assert ZOMBI.is_file(), f"build ZOMBI first: {ZOMBI}"
    with tempfile.TemporaryDirectory(prefix="zd-startup-error-") as scratch:
        missing = Path(scratch) / "no-such-data"
        empty = Path(scratch) / "empty-data"
        empty.mkdir()

        for what, folder in (("missing", missing), ("with no archive", empty)):
            result = run("--data", str(folder))
            assert result.returncode == 1, f"a Data folder {what} ends with status {result.returncode}, wanted 1"
            assert boxes(result) == [f"Could not open BigFile {folder}"], f"the box for a Data folder {what}: {boxes(result)}"
            print(f"ok   a Data folder {what}: one Startup error box, status 1")

        result = run("--screenshot", str(Path(scratch) / "x.png"), "--data", str(missing))
        assert "fatal-box" not in result.stderr, "an offline run shows a box"
        assert result.returncode == 3, f"an offline run ends with status {result.returncode}, wanted the fatal handler's 3"
        assert "fatal:" in result.stderr, "an offline run's fatal line is gone"
        print("ok   an offline run (--screenshot) shows no box and ends with status 3")

    return 0


if __name__ == "__main__":
    sys.exit(main())
