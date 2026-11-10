#!/usr/bin/env python3
"""The player's hit feedback: hit indicators, vomit screen and the landing's camera shake.

0x100E16D0 adds a hit mark (0x100DF6C0: two seconds, at most eight) on every zombie hit; the frame's
update (0x100DF7B0) keeps one copy of HIT_DIR.obj per mark and drops them as the marks run out; a
paf with its +0x2C set sets the vomit flag and time (+0x32C, +0xD78) instead of the hit screen's;
a landing after more than 0.25 s in the air queues camera action 0xC (0x100DB575). Headless runs in
the Safe House with isolated saves; run after building ZOMBI.app.
"""

from pathlib import Path
import re
import tempfile

from check_saves import run

WOG = "M01M02_SafeHouseRoomSASS"
START = ("--start", "-49,1.5,57.913,0")


def marks(log):
    """(frame, marks, copies, vomit, time) for each change the --shakes log prints."""
    return [(int(f), int(m), int(c), int(v), float(t)) for f, m, c, v, t in
            re.findall(r"^ *(\d+) +[\d.]+ hit marks (\d+) copies (\d+) vomit (\d+) time ([\d.]+)$", log, re.M)]


def main():
    with tempfile.TemporaryDirectory(prefix="zd-hit-feedback-") as scratch:
        folder = Path(scratch)

        # 1. One hit from the front: a mark and its copy at the hit, gone two seconds later
        log = run(folder / "one", "--wog", WOG, *START, "--paf", "0x1008001,10,1", "--paf-count", "1",
                  "--input", "240 .", "--every", "600", "--shakes")
        changes = marks(log)
        assert [c[1:4] for c in changes] == [(1, 1, 0), (0, 0, 0)], changes
        assert abs((changes[1][0] - changes[0][0]) / 60.0 - 2.0) < 0.05, "the mark didn't last two seconds"
        print("ok  one hit: a mark and a copy of HIT_DIR.obj for two seconds")

        # 2. Hits from the sides and behind get their marks and the camera's direction shakes
        for degrees, shake in ((90, 4), (270, 3)):
            log = run(folder / f"side{degrees}", "--wog", WOG, *START, "--paf", f"0x1008001,10,1,0,{degrees}",
                      "--paf-count", "1", "--input", "120 .", "--every", "600", "--shakes")
            assert marks(log)[0][1:4] == (1, 1, 0)
            assert re.search(rf"shakes 1 first action {shake} camera kit action {shake}$", log, re.M), degrees
        print("ok  sides: each hit's mark with the shake of its side")

        # 3. At most eight marks, and a copy for each
        log = run(folder / "many", "--wog", WOG, *START, "--paf", "0x1008001,1,0.1", "--paf-count", "12",
                  "--input", "100 .", "--every", "600", "--shakes")
        most = max(c[1] for c in marks(log))
        assert most == 8 and all(c[1] == c[2] for c in marks(log)), marks(log)
        print("ok  many: the eighth hit is the most kept, a copy for each")

        # 4. Two hits a second apart: the first goes while the second stays, and the copy count follows
        log = run(folder / "two", "--wog", WOG, *START, "--paf", "0x1008001,10,1", "--paf-count", "2",
                  "--input", "300 .", "--every", "600", "--shakes")
        counts = [c[1:3] for c in marks(log)]
        assert counts == [(1, 1), (2, 2), (1, 1), (0, 0)], counts
        print("ok  two: marks and copies count up and down together")

        # 5. A paf with +0x2C set sets the vomit flag and time, not the hit screen's
        log = run(folder / "vomit", "--wog", WOG, *START, "--paf", "0x1008001,10,1,1", "--paf-count", "1",
                  "--input", "420 .", "--every", "600", "--shakes")
        changes = marks(log)
        assert changes[0][3] == 1 and changes[0][4] > 0, changes
        # (the flag follows the time only with the game manager's HUD, 0x100DB818, which headless has
        # none of: it stays up here, the time counts down to 0)
        assert changes[-1][4] == 0 and changes[1][4] == 2.0, changes
        print(f"ok  vomit: flag and {changes[0][4]:.1f} s set by +0x2C, the time counting down")

        # 6. Landing after a fall: camera action 0xC the frame the sound plays
        log = run(folder / "landing", "--wog", WOG, "--start", "-83.72,-5.064,59.373,91.65", "--input", "120 .",
                  "--every", "600", "--shakes", "--sound")
        shakes = re.findall(r"^ *(\d+) +[\d.]+ shakes 1 first action 12 camera kit action 12$", log, re.M)
        lands = re.findall(r"^ *(\d+) +[\d.]+ sound PC_Fs_Male_Land_", log, re.M)
        assert shakes and lands and shakes[0] == lands[0], (shakes, lands)
        print("ok  landing: camera action 12 queued with the landing sound")


if __name__ == "__main__":
    main()
