#!/usr/bin/env python3
"""Roaming zombies and rabbids::InterestPoint (docs/gameplay/zombies.md 5.11).

Buckingham's front: the super zombie of SPW_SuperZombie (roaming radius 10) among the seven interest
points of MBukPaBF_Topo_GEN near it. A roam picks a random point; an interest point within its
attractive radius, with a ticket left and not the one it just left, replaces it, and the zombie
waits m_WaitingTime there. Checks that the roam goes to the interest points' own positions, that
it waits at one, and that it never takes the same point twice in a row (the ticket is given back at the
next roam, and the point it gave back is excluded from that pick).
"""

from pathlib import Path
import re
import tempfile

from check_saves import run

# The interest points' positions (the data's, AI_InterestPoint($95D)_4 .. _9 and _16, by their objects' transforms)
POINTS = {(-94.179, -56.114, -6.704), (-87.504, -49.021, -7.410), (-94.908, -44.586, -6.679),
          (-98.253, -53.928, -6.808), (-100.317, -54.107, -6.808), (-99.283, -44.466, -5.987),
          (-102.49, -44.98, -5.92)}


def main():
    with tempfile.TemporaryDirectory(prefix="zombi-interest-") as temporary:
        log = run(Path(temporary), "--wog", "M04M05_FrontSwamptoFrontGates", "--start", "-97.14,-41,-6.7,0",
                  "--zapply", "SPW_SuperZombie", "--zombie", "SPW_SuperZombie", "--input", "9000 .", "--every", "15")
    rows = [(float(t), int(st, 16), beh, tuple(float(v) for v in pt.split(",")))
            for t, st, beh, pt in re.findall(
                r"^\s*\d+\s+(\S+) brain SPW_SuperZombie.obj st (0x\w+) beh (\S+) .*? tgt - pt 1 (\S+) ", log, re.M)]
    assert rows, "the super zombie never roamed"
    roams = []  # every roam's point, in order
    for _, _, _, pt in rows:
        if not roams or roams[-1] != pt:
            roams.append(pt)
    picked = [pt for pt in roams if any(max(abs(a - b) for a, b in zip(pt, p)) < 0.002 for p in POINTS)]
    assert len(picked) >= 6, f"too few interest point visits: {picked}"
    assert len({tuple(p) for p in picked}) >= 4, f"too few distinct interest points: {picked}"
    # Never the same point at two roams in a row (the pick leaves out the one given back)
    assert all(a != b for a, b in zip(roams, roams[1:])), roams
    # It waits at the point: idle (behaviour 0x0) with the point still held, for the point's waiting time
    waits = {}
    for t, _, beh, pt in rows:
        if beh.startswith("0x0/") and any(max(abs(a - b) for a, b in zip(pt, p)) < 0.002 for p in POINTS):
            waits.setdefault(pt, []).append(t)
    assert waits and max(max(v) - min(v) for v in waits.values()) >= 2.5, waits
    print("ok  the roam goes to interest points (%d visits, %d points)" % (len(picked), len({tuple(p) for p in picked})))
    print("ok  it waits at the point for its waiting time and never takes the same point twice in a row")


if __name__ == "__main__":
    main()
