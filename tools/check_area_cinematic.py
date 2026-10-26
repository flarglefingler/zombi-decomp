#!/usr/bin/env python3
"""Area-door loading cinematic: skip, natural completion, replay and camera release.

Uses the installed data and isolated temporary saves. Fixtures operate the shipped
Safe House/Brick Lane doors; no synthetic cinematic or loading-state completion.
"""
from pathlib import Path
import math
import re
import tempfile

from check_saves import DATA, HEADLESS, ZOMBI, run

START = ("--wog", "M01M02_SafeHouseSUBtoSafeHouseSAS1", "--start", "-34.17,-50.4,60.9,270",
         "--mission", "activate,2,1,0.1", "--every", "30", "--flow", "--view", "--videos", "--hud")


def video_rows(text):
    return [(int(f), float(t)) for f, t in re.findall(
        r"^\s*(\d+) video target 00000000 display 0 full 1 time ([\d.]+)$", text, re.M)]


def row(text, frame):
    found = re.search(rf"^\s*{frame}\s+\d+\.\d+\s+\d+\s+\d+\s+[-\d.]+.*$", text, re.M)
    assert found, f"missing player frame {frame}"
    return [float(x) for x in found[0].split()]


def moving_camera(text, first, last):
    a, b = row(text, first), row(text, last)
    feet = math.dist(a[5:8], b[5:8])
    eye = math.dist(a[8:11], b[8:11])
    assert feet > 1 and abs(feet - eye) < .1, (feet, eye)
    assert b[2] == 15 and b[4] > 2, "walk did not resume"
    assert .9 < b[11] < 1.9, "camera did not return to the player's eye"
    assert re.search(rf"^\s*{last} videos 0 flow 0x14 world ", text, re.M)


def main():
    assert ZOMBI.is_file() and DATA.is_dir(), "build ZOMBI.app; set ZD_ZOMBI and ZD_DATA"
    with tempfile.TemporaryDirectory(prefix="zd-area-cine-") as folder:
        root = Path(folder)
        trip = run(root / "round-trip", *START, "--teleport", "6,-123.3,62.5,-4.25,0",
                   "--input", "30 .;2 E;240 .;2 Enter;90 .;2 E;240 .;2 Enter;60 .;60 W")
        assert trip.count("flow enter 0xe") == 2
        assert trip.count("flow loading: the skip button shown") == 2
        assert trip.count("flow loading: the skip button hidden") == 2
        assert 'hud 9 DisplaySkipButtonEvent("1", "4",' in trip
        assert "loading M02_SupermarketSAS1.wog loaded" in trip
        first = [(f, t) for f, t in video_rows(trip) if f < 273]
        second = [(f, t) for f, t in video_rows(trip) if 442 <= f < 607]
        assert len(first) >= 3 and len(second) >= 3, "loading movie not presented on both trips"
        assert first[0][1] < .5 and second[0][1] < .5, "reused cinematic did not rewind"
        assert all(b[1] > a[1] for a, b in zip(first, first[1:]))
        assert all(b[1] > a[1] for a, b in zip(second, second[1:]))
        moving_camera(trip, 660, 720)
        print("ok  Safe House -> Brick Lane -> Safe House: video starts at zero twice; skip prompt and Enter work; camera follows walking")

        natural = run(root / "natural", *START, "--input", "30 .;2 E;1408 .;60 W")
        assert "flow exit 0xe (event 0x19)" in natural
        assert any(t > 18 for _, t in video_rows(natural)), "movie ended too early"
        moving_camera(natural, 1440, 1500)
        print("ok  unskipped loading cinematic reaches its shipped end, closes and returns to controllable play")

        # Resetting the retained EVE tracks also restores the wake-up's full
        # lifetime. Its world pause delays this sequence; it must still finish.
        opening = run(root / "opening", "--wog", "M00_Nightmare", "--start", "-21.87,-37.3,-40.1,270",
                      "--input", "30 .;2 E;1200 .", "--every", "600", "--flow", "--missions", "--seq",
                      "--mdf-active", "0xADD19835,0x45,1,1,2.5")
        assert "loading M01M02_SafeHouseRoomSASS.wog loaded" in opening
        assert "mission 19 objective 1 validated" in opening
        assert "mission 1 objective 1 activated" in opening
        print("ok  EVE reinit preserves the Nightmare -> Safe House mission handoff after the wake-up releases the world")


if __name__ == "__main__":
    main()
