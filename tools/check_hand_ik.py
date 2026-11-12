#!/usr/bin/env python3
"""The first-person hand IK (0x10077BB0, the first step of the IK 0x10079530 runs every frame).

The arm that holds the weapon (the weapon's attach index, 0x10053460: 0 the right arm, 1 the left) is
solved onto the weapon's attachment bone by the DLL's three-joint solver (0x10011820) and the hand
takes that bone's own frame, unless the weapon's type is one of the nine the function skips (the bat,
6, the throwables 0x51..0x55, the tools 0x15 / 0x16, 0x12E, 0x12F). `--arms` prints `hand-ik none`
for a frame it didn't run, `hand-ik runs on-target` when it ran and the hand then sat on the target
bone (the gap under a millimetre, measured right after the three locals were set), `off-target` when
it didn't. A gun must run it and always land on the target; the bat never runs it.

The pose itself can't be compared with the original's here (no capture), so what is checked is what
the original's function guarantees: it runs for the guns, not for the skipped types, and the hand is
on the target after it.
"""
from pathlib import Path
import re
import tempfile

from check_saves import run

WOG = "M01M02_SafeHouseRoomSASS"


def arms_rows(log):
    return re.findall(r"^\s*\d+\s+[\d.]+ arms weapon (\S+) .* hand-ik (\S+(?: \S+)?)$", log, re.M)


def case(folder, weapon):
    return run(folder, "--wog", WOG, "--give", weapon, "--every", "600", "--arms",
               "--input", "60 .;45 RMB;60 .")


def main():
    with tempfile.TemporaryDirectory(prefix="zd-hand-ik-") as scratch:
        root = Path(scratch)
        for weapon in ("WPN_HandGunBrowningMP_Entity", "WPN_Crossbow_Entity", "WPN_ShotGun01_Entity"):
            rows = [(name, state) for name, state in arms_rows(case(root / weapon, weapon)) if name == weapon + ".obj"]
            assert rows, f"{weapon}: the weapon never showed in the arms rows"
            states = {state for _, state in rows}
            assert "runs on-target" in states, f"{weapon}: the hand IK never ran on target ({sorted(states)})"
            assert "runs off-target" not in states, f"{weapon}: the hand left the target ({sorted(states)})"
            print(f"ok  {weapon}: the hand IK runs and the hand sits on the weapon's attachment bone")
        bat = "WPN_BaseballBat_Entity"
        rows = [(name, state) for name, state in arms_rows(case(root / "bat", bat)) if name == bat + ".obj"]
        assert rows, "the bat never showed in the arms rows"
        assert {state for _, state in rows} == {"none"}, f"the bat (type 6) ran the hand IK: {rows}"
        print("ok  the bat (type 6) skips the hand IK")


if __name__ == "__main__":
    main()
