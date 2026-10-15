#!/usr/bin/env python3
"""The Nightmare's shaft entered on foot, as a player does (docs/gameplay/flow/scripts.md 2).

No teleport near the shaft: two approaches walk into it and fall. Entering LD_entre_teleport starts
CineEVT_RTC_MNm__M01_Nightmare_Fall (Test_PivotInBV); its start exec Exec_ForcePlayerDyn(0)
(0x1001FE40) takes the player's DYN off, its frame-0 cues teleport the player to Cine_Teleport_in
and start action 505 (behaviour 0x23), the cue at 615 teleports to Cine_Teleport_out, and its stop
exec Exec_ForcePlayerDyn(1) gives the DYN back. Checks, for each approach:
  - one scripted action, starting at Cine_Teleport_in wherever the fall began;
  - the player standing at Cine_Teleport_out once it's over, and walking again (inputs unlocked);
  - no death.
The first approach (the ladder, CROUCH IN, forward into the drop) then takes the rest of the route
by teleports and opens the airlock with E: the level change to the Safe House.
Uses the installed game Data and temporary save/config folders; nothing enters the repo.
"""

from pathlib import Path
import os
import re
import tempfile

from check_saves import run

ROW = re.compile(r"^\s*(\d+)\s+[\d.]+\s+\d+\s+\d+\s+[-\d.]+\s+([-\d.]+)\s+([-\d.]+)\s+([-\d.]+)\s", re.M)
BEH = re.compile(r"^\s*(\d+)\s+[\d.]+ interact prompt \"[^\"]*\" beh \[([^\]]*)\]", re.M)
# MNm__M01_Nightmare_Fall_CINE.wor's markers (the objects' positions in the data)
TELEPORT_IN = (-1.490, -25.876, 2.243)
TELEPORT_OUT = (-2.492, -25.746, -29.643)
ROUTE = ["23,-3.0,-24.65,-29.8,90", "24,-0.76,-7.76,-32.16,180", "25,-17.4,-7.8,-36.7,180",
         "26,-22.0,-11.7,-36.7,270", "27,-21.9,-16.8,-36.7,270", "28,-22.4,-23.5,-40.1,270",
         "29,-22.3,-26.3,-40.1,270", "30,-22.3,-33.0,-40.1,270", "31,-21.87,-37.3,-40.1,270"]
EXPECTED_DEATH_LINES = {"player zombie spawner made", "no previous survivor in this map"}


def shaft(name, out, walk_from, walk_to, last=10 ** 9):
    feet = {int(m[1]): (float(m[2]), float(m[3]), float(m[4])) for m in ROW.finditer(out)}
    behs = [(int(m[1]), m[2].split()) for m in BEH.finditer(out)]
    starts = [f for f, b in behs if "23p" in b]
    assert len(starts) == 1, f"{name}: scripted actions started at {starts}"
    start = starts[0]
    end = next((f for f, b in behs if f > start + 2 and not any(x.startswith("23") for x in b)), None)
    assert end, f"{name}: the scripted action never ended"
    before = feet[max(f for f in feet if f < start)]
    first = feet[min(f for f in feet if f > start)]
    assert abs(first[0] - TELEPORT_IN[0]) < 0.35 and abs(first[1] - TELEPORT_IN[1]) < 0.35, \
        f"{name}: not at Cine_Teleport_in after the start: {first}"
    after = feet[min(f for f in feet if f >= end + 150)]
    assert abs(after[0] - TELEPORT_OUT[0]) < 0.3 and abs(after[1] - TELEPORT_OUT[1]) < 0.3, \
        f"{name}: not at Cine_Teleport_out: {after}"
    assert -29.8 < after[2] < -29.3, f"{name}: not standing at the bottom: {after}"
    a, b = feet[walk_from], feet[walk_to]
    moved = ((a[0] - b[0]) ** 2 + (a[1] - b[1]) ** 2) ** 0.5
    assert moved > 1.0, f"{name}: no walking after the fall ({moved:.2f} m)"
    # (before the airlock: the Safe House has its own lines after it)
    deaths = {m[2] for m in re.finditer(r"^\s*B?(\d+) flow death: (.*)$", out, re.M) if int(m[1]) < last}
    assert deaths <= EXPECTED_DEATH_LINES, f"{name}: {deaths - EXPECTED_DEATH_LINES}"
    print(f"ok  {name}: falling at {before[0]:.2f},{before[1]:.2f},{before[2]:.2f} (frame {start}): "
          f"action from Cine_Teleport_in, over at {end}, standing at "
          f"{after[0]:.2f},{after[1]:.2f},{after[2]:.2f}, walking {moved:.2f} m")
    return end


def main():
    with tempfile.TemporaryDirectory(prefix="zd-shaft-check-") as tmp:
        folder = Path(tmp)
        os.environ["ZD_CONFIG_DIR"] = str(folder / "config")
        (folder / "config").mkdir()
        # 1: the ladder's foot, USE LADDER, climb, CROUCH IN, forward into the drop; then W to walk,
        # the route by teleports, E at the airlock, the title's stand-in 2 s later
        one = folder / "ladder"
        one.mkdir()
        route = [a for t in ROUTE for a in ("--teleport", t)]
        out = run(one, "--wog", "M00_Nightmare", "--opening", "--start", "4.0,-25.98,-0.09,180", *route,
                  "--input", "30 .;60 W;2 E;218 W;2 E;400 W;538 .;90 W;550 .;2 E;520 .",
                  "--mdf-active", "0xADD19835,0x45,1,1,33.5", "--every", "5", "--interact", "--flow")
        shaft("ladder", out, 1250, 1340, last=1890)
        assert re.search(r"^\s*1891\s+\S+ interact prompt \"EXIT\" beh \[[^\]]*35p", out, re.M), "airlock not used"
        assert "flow level change: ADD190F0, map 1, mode 6" in out, "airlock: no level change"
        print("ok  ladder: E opens the airlock (behaviour 0x35) and loads the Safe House")

        # 2: on the duct's platform, CROUCH IN, then forward and right: a different line into the shaft
        two = folder / "platform"
        two.mkdir()
        out = run(two, "--wog", "M00_Nightmare", "--opening", "--start", "0.6,-25.85,2.93,175",
                  "--input", "20 .;2 E;300 W+D;900 .;90 W;30 .", "--every", "5", "--interact", "--flow")
        shaft("platform", out, 1220, 1310)


if __name__ == "__main__":
    main()
