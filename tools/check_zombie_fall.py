#!/usr/bin/env python3
"""Actor airborne gate, landing reaction and recovery after an uncommanded high fall."""

from pathlib import Path
import re
import tempfile

from check_saves import run


def main():
    with tempfile.TemporaryDirectory(prefix="zombi-high-fall-") as temporary:
        log = run(Path(temporary), "--wog", "M01M02_SafeHouseSUBtoSafeHouseSAS1",
                  "--start", "3.99,9,55.5,270", "--zplace", "Roaming_00,3.99,4,62,0",
                  "--zombie", "Roaming_00", "--input", "420 .", "--every", "5")
    rows = [(int(frame), float(z), int(action), int(category), float(health))
            for frame, z, action, category, health in re.findall(
                r"^\s*(\d+)\s+\S+ zombie LD_Spawner_Scripted_Roaming_00.obj st 0 at "
                r"[^,]+,[^,]+,(\S+) .*? act (-?\d+) .*? cat (\d+).*? hp (\S+)", log, re.M)]
    assert any(category == 1 and z > 56 for _, z, _, category, _ in rows), rows
    assert "[15]" in log and "[0E]" in log, "fall/landing behaviours did not run"
    assert any(action == 163 and z < 55.5 for _, z, action, _, _ in rows), rows
    assert any(frame > 130 and action == 421 for frame, _, action, _, _ in rows), rows
    assert all(health == 350 for _, _, _, _, health in rows), rows
    print("ok  high fall starts behaviour 0x15 after MIN_FALL_SPEED, retaining the airborne category")
    print("ok  contact starts landing 0xE (generic 0x8002D, action 163), then get-up 421; health remains 350")


if __name__ == "__main__":
    main()
