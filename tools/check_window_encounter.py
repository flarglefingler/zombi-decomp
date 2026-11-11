#!/usr/bin/env python3
"""M11's authored window jump, landing pause, then pursuit."""

from pathlib import Path
import re
import tempfile

from check_saves import run


def main():
    with tempfile.TemporaryDirectory(prefix="zombi-window-encounter-") as temporary:
        log = run(Path(temporary), "--wog", "M11_GasStationSAS2toGasStation",
                  "--start", "-100.909,102.564,0.240,1.5", "--input", "60 .;300 w;240 .",
                  "--zombie", "SPW_Zombie_Window", "--every", "2")
    rows = [(int(frame), float(height), int(action), float(health))
            for frame, height, action, health in re.findall(
                r"^\s*(\d+)\s+\S+ zombie SPW_Zombie_Window\(\$AFD\).obj st 0 at "
                r"[^,]+,[^,]+,(\S+) .*? act (\d+) .*? hp (\S+)", log, re.M)]
    assert any(action == 624 and height > 4 for _, height, action, _ in rows), rows
    assert any(action == 624 and height < 0.5 for _, height, action, _ in rows), rows
    assert all(action == 625 and health == 350 for frame, _, action, health in rows if 280 <= frame <= 480), rows
    assert any(frame >= 520 and action not in (624, 625) and health == 350
               for frame, _, action, health in rows), rows
    assert re.search(r"brain SPW_Zombie_Window.* st 0x5 beh 0x1D", log), "did not resume pursuit"
    # The jump (action 624, Spawn_Window: custom bit 8) is cut at the landing (0x100B58A0: the item's custom bit 8,
    # signal list 1008 live and the puppet on the ground): the landing phase 625 starts within a few frames of the
    # first frame on the ground (the ground timer, gt, positive again), not when the jump's item has played out
    # (0.43 s later in the earlier port)
    rows2 = [(int(f), int(a), float(gt)) for f, a, gt in re.findall(
        r"^\s*(\d+)\s+\S+ zombie SPW_Zombie_Window\(\$AFD\).obj st 0 .*? act (\d+) .*? gt (\S+) ", log, re.M)]
    last_air = max(i for i, (_, a, gt) in enumerate(rows2) if a == 624 and gt == 0)  # (a bounce at the take-off touches once)
    landed = next(f for f, a, gt in rows2[last_air:] if gt > 0)
    phase = next(f for f, a, gt in rows2[last_air:] if a == 625)
    assert phase - landed <= 8, f"landing phase {phase - landed} frames after touching the ground (frame {landed}): the jump was not cut"
    print("ok  the jump 624 is cut at the landing: phase 625 starts %d frames after the ground contact" % (phase - landed))
    print("ok  spawner phases play window jump 624 through the airborne arc and landing")
    print("ok  landing/get-up pause 625 completes before the living zombie pursues the player")


if __name__ == "__main__":
    main()
