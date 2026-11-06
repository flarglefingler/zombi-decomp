#!/usr/bin/env python3
"""Authored quest handoff and petrol pickup, with isolated saves/config."""

from pathlib import Path
import re
import tempfile

from check_saves import run


def main():
    with tempfile.TemporaryDirectory(prefix="zd-mission-items-") as scratch:
        folder = Path(scratch)
        # Fill all three document slots, then give the book through the
        # actual drawer interaction. The next item must fit the freed slot.
        book = run(folder / "book", "--wog", "M06_BunkerDocLabSASStoBunkerDocLab",
                   "--start", "-35.59,-42.89,0,270", "--give-item", "527,1,0",
                   "--give-item", "505,1,10", "--give-item", "531,1,15",
                   "--give-item", "517,1,160", "--drc-level", "2,10",
                   "--input", "50 .;1 . 0,165;25 .;3 E;200 .", "--every", "30",
                   "--interact", "--seq", "--drc")
        assert 'prompt "GIVE THE BOOK"' in book
        assert "SEQ_M06_Retour_Labo.obj 3 complete" in book
        rows = [line for line in book.splitlines() if " | quest " in line]
        assert any("15:527/1 16:505/1 17:531/1" in line for line in rows), "fixture did not fill the slots"
        assert any("15:505/1 16:531/1" in line and "527/" not in line for line in rows), "handoff kept the book"
        assert "15:505/1 16:531/1 17:517/1" in rows[-1], "freed slot did not accept the next mission item"
        print("ok  book handoff: authored removal compacts the three mission slots and admits the next item")

        fuel = run(folder / "fuel", "--wog", "M11_GasStationSAS2toGasStation",
                   "--start", "-87.679,154.9,0.15,90", "--drc-level", "4,10",
                   "--mission", "activate,11,6,0", "--input", "40 .;1 . 0,170;60 .;3 E;120 .",
                   "--every", "30", "--drc", "--missions", "--seq", "--interact")
        assert 'sel PFB_Pick_Quest_Fuel.obj' in fuel and 'prompt "PICK UP"' in fuel
        assert re.search(r"quest .*15:531/1", fuel), "real petrol pickup did not award item 531"
        assert "mission 11 objective 6 completed" in fuel, "petrol did not satisfy the shipped inventory test"
        print("ok  petrol: the actual pickup awards item 531 and completes mission 11 objective 6")


if __name__ == "__main__":
    main()
