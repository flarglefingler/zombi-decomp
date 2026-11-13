#!/usr/bin/env python3
"""Right-stick look belongs to gameplay, or the sniper application, not Pad lists."""

import re
import tempfile
from pathlib import Path

from check_mission_recap import run


def actor_angles(output):
    rows = {}
    for line in output.splitlines():
        words = line.split()
        if len(words) == 25 and words[0].isdigit() and words[2].isdigit() and re.fullmatch(r'\d+\.\d+', words[1]):
            rows[int(words[0])] = (float(words[12]), float(words[13]))
    return rows


def main():
    with tempfile.TemporaryDirectory(prefix="zd-drc-stick-") as temp:
        folder = Path(temp)
        output = run(folder, "--wog", "M01M02_SafeHouseRoomSASS", "--profile", "rebirth",
                     "--give-item", "520,1,20", "--give-item", "532,1,25",
                     "--input", "200 pad:on;1 Tab;100 pad:on;1 V;60 pad:on;1 V;90 pad:on;"
                                "60 pad:rx=32767 pad:ry=32767;60 pad:on;1 Tab;150 pad:on;"
                                "60 pad:rx=32767;30 pad:on",
                     "--every", "30", "--drc", "--view")
        assert "current 21 level 2 set 1" in output, "MY MISSIONS was not focused"
        angles = actor_angles(output)
        assert angles[450] == angles[480] == angles[510] == angles[540], "Pad scroll turned the actor"
        assert abs(angles[780][0] - angles[720][0]) > 20, "gameplay look did not return"
        print("ok  MY MISSIONS: both stick axes leave actor yaw/pitch unchanged; closing restores look")
        # the mouse look is the same action's (0x10196E70 with 0x11, or 0x107 for the sniper, from 0x100F1802):
        # moving the mouse in the Pad's list leaves the actor as it is, and gameplay turns with it
        output = run(folder, "--wog", "M01M02_SafeHouseRoomSASS", "--profile", "rebirth",
                     "--give-item", "520,1,20", "--give-item", "532,1,25",
                     "--input", "200 pad:on;1 Tab;100 pad:on;1 V;60 pad:on;1 V;90 pad:on;"
                                "60 40,40;60 pad:on;1 Tab;150 pad:on;30 40,0;30 pad:on",
                     "--every", "30", "--drc", "--view")
        assert "current 21 level 2 set 1" in output, "MY MISSIONS was not focused (mouse run)"
        angles = actor_angles(output)
        assert angles[450] == angles[480] == angles[510] == angles[540], "the mouse turned the actor in the Pad's list"
        assert abs(angles[750][0] - angles[720][0]) > 5, "the mouse look did not return in gameplay"
        print("ok  MY MISSIONS: the mouse leaves actor yaw/pitch unchanged; closing restores the mouse look")
        output = run(folder, "--wog", "M01M02_SafeHouseRoomSASS",
                     "--give", "WPN_Remington770_Entity,5,10",
                     "--input", "60 pad:on;100 RMB+Space pad:on;60 RMB+Space pad:rx=32767;30 RMB+Space pad:on",
                     "--every", "20", "--drc", "--view")
        assert "current 7" in output, "scope did not open"
        views = {int(frame): float(yaw) for frame, yaw in
                 re.findall(r"^\s*(\d+) view yaw ([-\d.]+)", output, re.M)}
        assert abs(views[220] - views[160]) > 1, "sniper's action-0x107 look was lost"
        print("ok  sniper application 7: right-stick look remains available in action set 1")


if __name__ == "__main__":
    main()
