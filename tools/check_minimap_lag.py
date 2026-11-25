#!/usr/bin/env python3
"""The minimap's icons against the plan during a fast turn (docs/gameplay/minimap.md 4.2, docs/deviations.md T363).

Live report 2026-11-24: turning the camera very fast, the minimap's icons shifted and settled once the camera stopped;
retail did not. The DLL places every icon in the object pass (`0x101EDF30`) through `CAM_View3Dto2D(1)`, which reads
the view's block as the frame found it (`CAM_ViewMatrixSet`, the views manager's preparation, `0x102E0C10`, ran at the
end of the frame before). The exe hands the last prepared frame to its K3D_Render thread at the frame's start
(`0x603290` -> `0x63BC00` -> `0x480690`), so the picture in picture of that frame is drawn from the same block while
the pass places the icons, and FIRe's players, the icons, draw last (`0x4C1050`). The host draws at the frame's end,
which put the plan one preparation ahead of the icons: the icons sat where the plan was a frame ago.

`ZOMBI --headless --minimap-lag` keeps every `CAM_View3Dto2D(1)` the gamecode makes in a frame and projects the same
points again after the frame, through the view as the frame ended (end-: the camera the preparation gave it) and as it
began (drawn-: what the picture in picture is drawn from). The Safe House's room, the pad at level 2, one second of
standing, 30 frames of a 40-count mouse turn, then standing again.

  - during the turn the plan moved a frame's turn between the frame's start and its end (end- is far from zero), so the
    check can see the lag;
  - the icons are where the drawn plan puts them on every frame (drawn- is zero);
  - when the camera stops nothing is left over.
"""

from pathlib import Path
import re
import tempfile

from check_saves import run

WOG = "M01M02_SafeHouseRoomSASS"
INPUT = "300 .;30 . 40,0;100 ."
LINE = re.compile(r"^\s*(\d+)\s+[\d.]+ minimap-lag calls (\d+) compared (\d+) end-dx ([\d.]+) end-dy ([\d.]+) "
                  r"drawn-dx ([\d.]+) drawn-dy ([\d.]+) banking-turn (-?[\d.]+)$", re.M)

FIRST_FRAME = 20  # the minimap's camera is placed in its first frames (the first projections go through no camera)
TURNING = 1.0  # degrees of the plan's turn in a frame that count as turning
TOLERANCE = 1e-5  # the screen's fractions: a hundredth of a pixel
VISIBLE = 0.01  # the shift that the check must be able to see in the turn's frames


def main():
    with tempfile.TemporaryDirectory(prefix="zd-minimap-lag-") as scratch:
        log = run(Path(scratch), "--wog", WOG, "--drc-level", "2,10", "--input", INPUT, "--every", "6000",
                  "--minimap-lag")

    rows = [(int(m[1]), int(m[3]), float(m[4]), float(m[5]), float(m[6]), float(m[7]), float(m[8]))
            for m in LINE.finditer(log) if int(m[1]) >= FIRST_FRAME]
    assert rows, "no minimap-lag line: the minimap placed no icon"

    turning = [row for row in rows if abs(row[6]) > TURNING and row[1] > 0]
    assert len(turning) >= 20, f"the turn did not show in the plan: {len(turning)} frames of it"
    seen = max(max(row[2], row[3]) for row in turning)
    assert seen > VISIBLE, f"the plan did not move against the frame's end during the turn: {seen:.6f}"

    drawn = max(max(row[4], row[5]) for row in rows)
    assert drawn <= TOLERANCE, f"icons are off the drawn plan by {drawn:.6f} of the screen"

    last = turning[-1][0]
    after = [row for row in rows if row[0] > last + 2]
    assert after and max(max(row[2], row[3], row[4], row[5]) for row in after) <= TOLERANCE, \
        "the icons did not settle when the camera stopped"
    print(f"ok  minimap lag: {len(turning)} turning frames, the plan moved up to {seen:.3f} of the screen between a "
          f"frame's start and its end, the icons stay on the drawn plan (largest {drawn:.6f})")


if __name__ == "__main__":
    main()
