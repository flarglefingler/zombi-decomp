#!/usr/bin/env python3
"""The shipped medicine-return event turns and moves the player before the floor fall."""

from pathlib import Path
import re
import tempfile

from check_saves import run


def main():
    with tempfile.TemporaryDirectory(prefix="zd-nursery-approach-") as scratch:
        # Item 505 is the authored sequencer condition. Give it at the
        # transition volume to isolate movement from the container UI.
        log = run(Path(scratch), "--wog", "M12_NurserySAS1toNursery",
                  "--start", "62.33,201.64,-16.073,90", "--give-item", "505,1,20",
                  "--input", "900 .;60 W", "--seq", "--view", "--anim", "--interact", "--every", "15")
        assert "SEQ_Nursery_FallingFloor.obj 0 complete" in log
        rows = []
        for line in log.splitlines():
            match = re.match(r"\s*(\d+)\s+[\d.]+\s+9\s+\d+\s+[\d.]+\s+(-?[\d.]+)\s+(-?[\d.]+)", line)
            if match:
                rows.append(tuple(float(x) for x in match.groups()))
        assert len(rows) >= 4, "forced-move controller state never ran"
        assert rows[0][1] - rows[-1][1] > 0.6, f"no approach movement: {rows}"
        yaw = [float(v) for v in re.findall(r"view yaw (-?[\d.]+)", log)]
        assert any(-180 <= v < -160 for v in yaw[:8]), "player did not turn toward CineCible_trans"
        assert "anim act 501 " in log, "approach did not hand over to the authored floor-fall animation"
        assert re.search(r"interact prompt .*beh \[[^\]]*18\]", log.partition("anim act 501 ")[2]), \
            "walking input did not regain control after the fall"
        print("ok  Nursery medicine: event turns the player, approaches the boards, plays fall 501 and returns control")


if __name__ == "__main__":
    main()
