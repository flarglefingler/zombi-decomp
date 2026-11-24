#!/usr/bin/env python3
"""The window's start state (docs/formats/engine_options.md, 1.1; deviations.md T361). MANUAL: it opens the game's window.

ZOMBI.exe reads the global profile (`ZombiU_global`, 0x6D81B0) before it makes its window, so the game is full screen from the
first frame, the start-up logos included, when the profile says so or there is no profile yet. This launches the real program
a few times, each with its own empty save and config folders and its own log file (the player's saves are never read or
written), reads the window's lines from the log, and ends the run:

  fresh      no profile file: the window must open full screen (the exe's else branch of 0x6D81B0)
  profile    the profile the first run wrote (its saved mode is full screen): full screen again
  windowed   that profile with its `DMC_` record's window mode changed to windowed at 1280 by 720: the window opens windowed at
             that size (the start state only: the gamecode applies its own saved option after the intros)
  size       `--size 1600x900`, the windowed launch the tools use (and the old behaviour of every launch): windowed, and
             full screen only once the gamecode applies the saved option after the intros

The window's lines are `window: opened WxH points, asked for <mode> (<state>)` when it is made (SDL enters full screen
asynchronously, so the state in brackets can still be windowed there), `window: entered full screen` when SDL's
transition into full screen ends, and `window: presentation WxH <mode>, vsync .. (was <state>)` when the gamecode applies the
saved display option (after the intros). A run is ended as soon as that line is there, or after --seconds. The windows are
opened on the screen of whoever runs this: do not run it over a game in play.

  tools/check_window_start.py [--zombi <ZOMBI executable>] [--data <Data folder>] [--seconds N] [--only fresh|profile|windowed|size]
"""
import argparse
import os
from pathlib import Path
import re
import signal
import struct
import subprocess
import tempfile
import time

ROOT = Path(__file__).resolve().parent.parent
DEFAULT_ZOMBI = Path(os.environ.get("ZD_ZOMBI", ROOT / "engine/build/ZOMBI.app/Contents/MacOS/ZOMBI"))
DEFAULT_DATA = os.environ.get("ZD_DATA", "references/app_339230/depot_339231/Data")

ENVELOPE_BYTES = 16
SIGNATURE = b"DMC_"
RECORD_WORDS = 8
GLOBAL_FILE = "ZombiU_global"
GLOBAL_VERSION = 8  # 0xBC3570: a name with "global"


def run(zombi, data, save, extra, seconds):
    """One launch: the window's log lines, in order. The run ends with SIGTERM once the presentation line is there."""
    with tempfile.TemporaryDirectory(prefix="zd-window-start-") as scratch:
        log = Path(scratch) / "log.txt"
        config = Path(scratch) / "config"
        config.mkdir()
        environment = dict(os.environ, ZD_SAVE_DIR=str(save), ZD_CONFIG_DIR=str(config), ZD_LOG_FILE=str(log),
                           ZD_LOG="*=MSG", ZD_FATAL_BOX="print")
        process = subprocess.Popen([str(zombi), "--data", str(data), *extra], env=environment,
                                   stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        lines = []
        try:
            deadline = time.time() + seconds
            while time.time() < deadline and process.poll() is None:
                time.sleep(0.25)
                if log.exists():
                    lines = [line for line in log.read_text(errors="replace").splitlines() if " window: " in line]
                    if any("window: presentation" in line for line in lines):
                        time.sleep(0.5)
                        break
        finally:
            if process.poll() is None:
                process.send_signal(signal.SIGTERM)
                try:
                    process.wait(timeout=10)
                except subprocess.TimeoutExpired:
                    process.kill()
                    process.wait()

        if log.exists():
            lines = [line for line in log.read_text(errors="replace").splitlines() if " window: " in line]
        return [line.split(" window: ", 1)[1] for line in lines]


def checksum(payload):
    return sum(struct.unpack_from("<I", payload, i)[0] for i in range(0, len(payload) - len(payload) % 4, 4)) & 0xFFFFFFFF


def profile_with_window(save, fullscreen, width, height):
    """The global file in `save` with its DMC_ record's mode, width and height changed (the envelope's checksum redone)."""
    path = Path(save) / GLOBAL_FILE
    data = bytearray(path.read_bytes())
    payload = data[ENVELOPE_BYTES:]
    at = payload.find(SIGNATURE)
    assert at >= 0 and at + RECORD_WORDS * 4 <= len(payload), "no DMC_ record in the profile the first run wrote"
    struct.pack_into("<III", payload, at + 8, int(fullscreen), width, height)
    data[ENVELOPE_BYTES:] = payload
    struct.pack_into("<I", data, 4, checksum(bytes(payload)))
    path.write_bytes(bytes(data))


def asked_for(lines):
    """The mode the window was asked to open in, or None."""
    for line in lines:
        match = re.match(r"opened (\d+)x(\d+) points, asked for (full screen|windowed)", line)
        if match:
            return match.group(3)
    return None


def entered_before_presentation(lines):
    """SDL's transition into full screen ended before the gamecode applied the saved option (the intros were over)."""
    names = ["entered full screen" if line.startswith("entered full screen") else
             "presentation" if line.startswith("presentation") else "" for line in lines]
    return "entered full screen" in names and ("presentation" not in names or
                                               names.index("entered full screen") < names.index("presentation"))


def was_at_presentation(lines):
    line = first_with(lines, "presentation")
    match = re.search(r"\(was (full screen|windowed)", line or "")
    return match.group(1) if match else None


def first_with(lines, text):
    return next((line for line in lines if text in line), None)


def show(name, lines):
    print(f"{name}:")
    for line in lines:
        print(f"    window: {line}")
    if not lines:
        print("    (no window line: the run did not get to open its window)")


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--zombi", default=str(DEFAULT_ZOMBI))
    parser.add_argument("--data", default=str(ROOT / DEFAULT_DATA if not Path(DEFAULT_DATA).is_absolute() else DEFAULT_DATA))
    parser.add_argument("--seconds", type=float, default=90.0, help="the longest a run is kept (the logos take about 20 s)")
    parser.add_argument("--only", choices=("fresh", "profile", "windowed", "size"))
    arguments = parser.parse_args()
    failures = 0

    def check(condition, text):
        nonlocal failures
        print(("ok   " if condition else "FAIL ") + text)
        if not condition:
            failures += 1

    with tempfile.TemporaryDirectory(prefix="zd-window-save-") as folder:
        save = Path(folder) / "save"
        save.mkdir()
        wanted = lambda name: arguments.only in (None, name)  # noqa: E731

        # The first launch has no profile; it writes one (full screen) before the intros end
        lines = run(arguments.zombi, arguments.data, save, [], arguments.seconds)
        if wanted("fresh"):
            show("fresh (no profile file)", lines)
            check(asked_for(lines) == "full screen", "the plain launch with no profile asks for full screen at the window's creation")
            check(entered_before_presentation(lines), "the full screen was entered before the intros ended")
            check(was_at_presentation(lines) == "full screen", "the window was already full screen when the saved option was applied")
        if (wanted("profile") or wanted("windowed")) and not (save / GLOBAL_FILE).exists():
            check(False, "the first run wrote a profile (it needs the intros to end: raise --seconds)")

        if wanted("profile") and (save / GLOBAL_FILE).exists():
            lines = run(arguments.zombi, arguments.data, save, [], arguments.seconds)
            show("profile (full screen saved)", lines)
            check(asked_for(lines) == "full screen", "the profile's full screen is asked for at the window's creation")
            check(was_at_presentation(lines) == "full screen", "the window was already full screen when the saved option was applied")

        if wanted("windowed") and (save / GLOBAL_FILE).exists():
            profile_with_window(save, False, 1280, 720)
            lines = run(arguments.zombi, arguments.data, save, [], arguments.seconds)
            show("windowed (the record says windowed 1280x720)", lines)
            check(asked_for(lines) == "windowed", "the window is asked for windowed")
            check(first_with(lines, "opened 1280x720 points") is not None, "at the saved size, 1280x720 points")

        if wanted("size"):
            lines = run(arguments.zombi, arguments.data, save, ["--size", "1600x900"], arguments.seconds)
            show("size (--size 1600x900: the windowed launch)", lines)
            check(first_with(lines, "opened 1600x900 points, asked for windowed") is not None, "--size opens windowed at its size")
            check(was_at_presentation(lines) == "windowed", "it was still windowed when the saved option was applied (full screen only after the intros)")

    print("window start check: " + ("FAILED" if failures else "done (read the lines above: the first window line of the plain "
                                                                "launches must say full screen)"))
    return 1 if failures else 0


if __name__ == "__main__":
    raise SystemExit(main())
