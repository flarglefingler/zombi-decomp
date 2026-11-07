#!/usr/bin/env python3
"""Authored GPE_ZonePaf bounds and damage cadence in the Palace fire room."""
from pathlib import Path
import re
import tempfile

from check_saves import run


def player_hits(log):
    return [(int(frame), float(damage)) for frame, damage in re.findall(
        r"^\s*(\d+)\s+\S+ paf to Casual_First_H_M_Reg_Test.obj type 0x200 dmg ([\d.]+)", log, re.M)]


def main():
    with tempfile.TemporaryDirectory(prefix="zd-palace-fire-") as scratch:
        folder = Path(scratch)
        inside = run(folder / "inside", "--wog", "M06_PalaceSAS1toPalace",
                     "--start", "-312.73,84.79,6.2,90", "--input", "120 .", "--every", "30", "--melee")
        hits = player_hits(inside)
        assert len(hits) == 10 and all(damage == 10 for _, damage in hits), hits
        # Two authored volumes overlap here. Their separate half-second cooldowns
        # supply two 10-point hits, not one global room-wide damage timer.
        frames = [frame for frame, _ in hits]
        assert frames[2::2] == [28, 58, 88, 118], frames
        assert "melee hp 0.000/100.0 dead 1" in inside
        print("ok  Palace fire: overlapping authored volumes each deal 10 damage at two hits/second; sustained exposure kills")

        crossing = run(folder / "crossing", "--wog", "M06_PalaceSAS1toPalace",
                       "--start", "-307,70,6.2,90", "--teleport", "0.5,-312.73,84.79,6.2,90",
                       "--teleport", "1.5,-307,70,6.2,90", "--input", "180 .", "--every", "30", "--melee")
        hits = player_hits(crossing)
        assert len(hits) == 4 and all(30 <= frame < 90 for frame, _ in hits), hits
        health = re.findall(r"melee hp ([\d.]+)/100.0", crossing)
        assert health[0] == "100.000" and health[-1] == "60.000", health
        print("ok  bounds: safe outside, damaged inside, no further zone damage after leaving")


if __name__ == "__main__":
    main()
