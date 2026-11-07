#!/usr/bin/env python3
"""Third-person torch effects hide on the backpack's control handback."""
from pathlib import Path
import re
import tempfile

from check_saves import run


def main():
    with tempfile.TemporaryDirectory(prefix="zd-torch-handoff-") as scratch:
        log = run(Path(scratch), "--wog", "M01M02_SafeHouseRoomSASS", "--profile", "rebirth",
                  "--torch-full", "--give-item", "520,1,1", "--give-item", "532,1,2",
                  "--input", "60 .;30 F;30 .;1 Tab;180 .;1 Tab;180 .;60 W;60 A",
                  "--every", "30", "--object-state", "TorchLight", "--torch", "--drc")
        # The hold switches to the high beam, whose multiplier drives the two effects
        # (0x10180670). Closing the inventory finishes its handback before frame 360.
        rows = re.findall(r"^\s*(\d+)\s+\S+ object-state (VFX_TorchLight_Third(?:_Flare)?\.obj) "
                          r"copy 1 applied 1 rendered ([01]) at (\S+)", log, re.M)
        for name in ("VFX_TorchLight_Third.obj", "VFX_TorchLight_Third_Flare.obj"):
            opened = [(int(frame), visible, position) for frame, obj, visible, position in rows
                      if obj == name and 180 <= int(frame) <= 300]
            closed = [(int(frame), visible, position) for frame, obj, visible, position in rows
                      if obj == name and int(frame) >= 360]
            assert opened and all(visible == "1" for _, visible, _ in opened), (name, opened)
            assert closed and all(visible == "0" for _, visible, _ in closed), (name, closed)
            assert len({position for _, _, position in opened}) > 1, "effect did not follow the active puppet"

        beams = re.findall(r"torch on 1 high 1 battery\s+[\d.]+ f\s+1\.000 lights 1\.200 .*? at (\S+)", log)
        assert len(beams) > 10 and beams[-1] != beams[-5], "first-person light stopped following movement"
        assert "current 12" in log and "current 11" in log
        print("ok  high-beam cone and flare follow the third-person puppet; both hide on first-person handback")
        print("ok  first-person flashlight remains lit and follows movement after closing the backpack")


if __name__ == "__main__":
    main()
