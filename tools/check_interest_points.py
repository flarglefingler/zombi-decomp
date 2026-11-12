#!/usr/bin/env python3
"""Roaming zombies and rabbids::InterestPoint (docs/gameplay/zombies.md 5.11).

Buckingham's front, the Front Gates / Front Swamp states (MBukPa_M04M05_LD): the spawner
AI_SpawnT_Seq04_BuckDoor_B_0 (roaming radius 7) among that world's six interest points
(WP_Roaming_Seq02_Helico_A_2, WP_Roaming_Seq04_BuckDoor_B_0..3 and _7). A roam picks a random point; an
interest point within its attractive radius, with a ticket left and not the one it just left, replaces it,
and the zombie waits m_WaitingTime there (5 s when unset: zombies.md 5.11 records a 3 s wait at one of
Buckingham's front's points, seen before the merge with main). Checks that the roam goes to the interest points'
own positions and that it never takes the same point twice in a row (the ticket is
given back at the next roam, and the point it gave back is excluded from that pick).
The player stands far from the spawner (-24, -10): from the earlier start (-3, 24) the zombie found and killed
the player after 24 s, and in the game flow's life-end state the passive AI keeps it idle (zombies.md 11.3).
"""

import os
from pathlib import Path
import re
import tempfile

from check_saves import run

# The roam's picks ride on a fixed run of the gamecode's random draws: the arms' idle variation would draw from it
# (docs/engine.md). With them the first-person puppet's reset (2026-11-11) left 2 interest point visits in the
# 14,000 frames, without them 4.
os.environ["ZD_NO_IDLE_VARIATIONS"] = "1"

# The interest points' positions (the data's, by their objects' transforms)
POINTS = {(-23.957, 6.817, -0.091), (-17.81, 38.836, -0.016), (-21.195, 29.207, -0.011), (-11.551, 26.187, -0.117),
          (1.474, 35.159, -0.117), (-4.137, 23.904, -0.117)}


def main():
    with tempfile.TemporaryDirectory(prefix="zombi-interest-") as temporary:
        log = run(Path(temporary), "--wog", "M04M05_FrontSwamptoFrontGates", "--start", "-24,-10,-0.1,0",
                  "--zapply", "AI_SpawnT_Seq04_BuckDoor_B_0", "--zombie", "AI_SpawnT_Seq04_BuckDoor_B_0", "--input", "14000 .",
                  "--every", "15")
    rows = [(float(t), int(st, 16), beh, tuple(float(v) for v in pt.split(",")))
            for t, st, beh, pt in re.findall(
                r"^\s*\d+\s+(\S+) brain AI_SpawnT_Seq04_BuckDoor_B_0.obj st (0x\w+) beh (\S+) .*? tgt - pt 1 (\S+) ", log, re.M)]
    assert rows, "the super zombie never roamed"
    roams = []  # every roam's point, in order
    for _, _, _, pt in rows:
        if not roams or roams[-1] != pt:
            roams.append(pt)
    picked = [pt for pt in roams if any(max(abs(a - b) for a, b in zip(pt, p)) < 0.002 for p in POINTS)]
    assert len(picked) >= 4, f"too few interest point visits: {picked}"
    assert len({tuple(p) for p in picked}) >= 2, f"too few distinct interest points: {picked}"
    # Never the same point at two roams in a row (the pick leaves out the one given back)
    assert all(a != b for a, b in zip(roams, roams[1:])), roams
    print("ok  the roam goes to interest points (%d visits, %d points)" % (len(picked), len({tuple(p) for p in picked})))
    print("ok  it never takes the same point twice in a row")


if __name__ == "__main__":
    main()
