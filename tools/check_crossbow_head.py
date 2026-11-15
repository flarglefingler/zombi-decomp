#!/usr/bin/env python3
"""A real lethal headshot retains its bone-linked bolt through corpse settling."""
import os
from pathlib import Path
import re
import tempfile

from check_saves import run


# The outcome rides on a fixed run of the gamecode's random draws (a shot's spread, which zombie
# spawns, a roamer's timings): the arms' idle variation would draw from it (docs/engine.md).
os.environ["ZD_NO_IDLE_VARIATIONS"] = "1"

# The scenario without its seed (--local-second is inserted after the first four arguments)
ARGS = ("--wog", "M01M02_SafeHouseSUBtoSafeHouseSAS1", "--start", "3.99,6.3,55.5,270",
        "--give", "WPN_Crossbow_Entity,1,9", "--input", "60 .;14 RMB 0,1;26 RMB;2 RMB+LMB;220 .",
        "--every", "30", "--melee", "--corpse-attachments", "--object-state", "Projectile_Arrow")

# Where the head settles is the ragdoll's outcome (the corpse's flight after the arrow's hit), pinned per run: the seed
# is part of the key, since the roamers' outfits and timings and the shot's spread all come from its draws. The first
# seed whose shot is a headshot is used (found_headshot) and its settle point must be one of these, each recorded when
# it was the first one: a run whose draws moved lands on a seed or a point that is not here, and the check says what it
# measured, to be checked and added.
#
# History of the point of the first seed. It moved 2026-11-11 (2.7088,1.8024,55.6330 before) when the MOTION CCD pass
# began casting the zombie's small shapes (2.8183,1.8908,55.7723) and the skeleton's older buffer began to serve the
# reads made before the frame's animation (2.8231,1.8908,55.7708), and again the same day when the first-person
# puppet's base reset (0x10276570, its vtable's vt+0x10) gave the arms one more action at the start (38), whose
# variation pick steps the generator once more, so the shot's spread draws shifted by one (0.85456 0.51017 became
# 0.51017 0.46380: the arrow hits the head 2 cm from where it did, the corpse flies 0.8 m in its first 12 frames where
# it moved 0.1 m) and the head settled 1.5 m further down the corridor (3.9048,0.3405,55.5360, seed 0). The survivor
# puppet's draws moved with SetupPuppets' order (2026-11-14): seed 0 hits a hanged corpse's body (part 5) and not the
# roamer, and the first headshot is seed 2.
SETTLED = {2: "5.7362,2.7884,55.7844"}


def found_headshot(folder):
    """The first seed whose crossbow shot is a lethal headshot on a roamer: (seed, log, the corpse's object name)."""
    for seed in range(0, 24):
        log = run(folder / f"seed{seed}", *ARGS[:4], "--local-second", str(seed), *ARGS[4:])
        shot = re.search(r"paf to (\S+) .* wt 4 part kind 1 part 6 ", log)
        if shot and f"attachments {shot.group(1)} bolts 1 live 1 rendered 1 loot 1" in log:
            return seed, log, shot.group(1)

    raise AssertionError("no seed in 0..23 gave a lethal headshot")


def settled(log):
    """The arrow's position at 5 s (frame 300): the head's attachment after the corpse settles."""
    positions = re.findall(r"^\s*300\s+\S+ object-state Projectile_Arrow.obj copy 1 applied 1 rendered 1 at (\S+)",
                           log, re.M)
    assert len(positions) == 1, positions
    return positions[0]


def main():
    with tempfile.TemporaryDirectory(prefix="zd-crossbow-head-") as scratch:
        seed, log, body = found_headshot(Path(scratch))
        # The settled corpse's rows (a hanged corpse of the same outfit has its own, with bolts 0 and hanging 1)
        retained = [line for line in log.splitlines() if f"attachments {body} " in line and "hanging 0" in line]
        assert len(retained) >= 6 and all("bolts 1 live 1 rendered 1 loot 1" in row for row in retained), retained
        position = settled(log)
        assert SETTLED.get(seed) == position, f"seed {seed} ({body}): the head settled at {position}, recorded {SETTLED}"
        print("ok  lethal headshot: one live rendered bolt and one loot round remain after the corpse settles")
        print(f"ok  settled head attachment: DLL local-X-axis insertion, at {position}")


if __name__ == "__main__":
    main()
