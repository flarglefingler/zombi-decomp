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


def main():
    with tempfile.TemporaryDirectory(prefix="zd-crossbow-head-") as scratch:
        log = run(Path(scratch), "--wog", "M01M02_SafeHouseSUBtoSafeHouseSAS1",
                  "--start", "3.99,6.3,55.5,270", "--local-second", "0",
                  "--give", "WPN_Crossbow_Entity,1,9",
                  "--input", "60 .;14 RMB 0,1;26 RMB;2 RMB+LMB;220 .",
                  "--every", "30", "--melee", "--corpse-attachments", "--object-state", "Projectile_Arrow")
        assert re.search(r"paf to Chav_Third_Z_M_Fat.obj .* wt 4 part kind 1 part 6 ", log), "not a headshot"
        retained = [line for line in log.splitlines() if "attachments Chav_Third_Z_M_Fat.obj" in line]
        assert len(retained) >= 6 and all("bolts 1 live 1 rendered 1 loot 1" in row for row in retained), retained
        positions = re.findall(r"^\s*300\s+\S+ object-state Projectile_Arrow.obj copy 1 applied 1 rendered 1 at (\S+)",
                               log, re.M)
        # Where the head settles is the ragdoll's outcome: it moved 2026-11-11 (2.7088,1.8024,55.6330 before) when the
        # MOTION CCD pass began casting the zombie's small shapes (2.8183,1.8908,55.7723) and the skeleton's older
        # buffer began to serve the reads made before the frame's animation (2.8231,1.8908,55.7708), and again the
        # same day when the first-person puppet's base reset (0x10276570, its vtable's vt+0x10) gave the arms the
        # category tree: they play one more action at the start (38), whose variation pick steps the generator once
        # more, so the shot's spread draws shifted by one (0.85456 0.51017 became 0.51017 0.46380: the arrow hits
        # the head 2 cm from where it did, the corpse flies 0.8 m in its first 12 frames where it moved 0.1 m)
        # and the head settles 1.5 m further down the corridor (this value)
        assert positions == ["3.9048,0.3405,55.5360"], positions
        print("ok  lethal headshot: one live rendered bolt and one loot round remain after the corpse settles")
        print("ok  settled head attachment: DLL local-X-axis insertion, at 3.9048,0.3405,55.5360")


if __name__ == "__main__":
    main()
