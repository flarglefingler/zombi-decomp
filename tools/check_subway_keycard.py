#!/usr/bin/env python3
"""Use the shipped M03/M04 subway keycard door and walk through its collision."""

from pathlib import Path
import re
import tempfile

from check_saves import run


def main():
    args = ("--wog", "M03M04_SafeHouseRoomToSUB", "--start", "-9.598,34.065,50.329,88.8",
            "--profile", "rebirth", "--doors", "--interact", "--sound", "--every", "60")
    door = r"GPE_Door_WoodCardLocker\(\$DAD\)_0.obj"
    with tempfile.TemporaryDirectory(prefix="zd-subway-keycard-") as scratch:
        root = Path(scratch)
        refused = run(root / "refused", *args, "--input", "60 .;6 E;300 .")
        assert "GPE_Card_Swipe_Refuse.set" in refused
        assert not re.search(rf"door state {door} state 12", refused), "door opened without its card"
        print("ok  subway keycard: missing badge refuses and leaves the door closed")

        opened = run(root / "opened", *args, "--give-item", "524,1",
                     "--input", "60 .;6 E;120 .;90 W;60 .")
        assert "GPE_Card_Swipe_01.set" in opened
        assert re.search(rf"door state {door} state 12 angle 90\.0000 .* on 0 ", opened), \
            "accepted badge did not open the special door"
        row = re.search(r"^\s*300\s+5\.000\s+14\s+0\s+\S+\s+(\S+)\s+(\S+)", opened, re.M)
        assert row and float(row[2]) > 36, "player did not walk through the doorway at y=35.326"
        print("ok  subway keycard: badge 524 unlocks, opens 90 degrees and permits passage")


if __name__ == "__main__":
    main()
