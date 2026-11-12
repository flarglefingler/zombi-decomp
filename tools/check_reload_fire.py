#!/usr/bin/env python3
"""Nothing fires during a reload (docs/gameplay/firearms.md 13.2, OT-0345).

The player's weapon controller (0x100F1A90) starts the shot (behaviour 0x20) and the aim (0x32) through
CanDo (0x1025DA60). The reload (0x22, priority 3) is running: the aim can't start while it runs (the same
priority, unforced) and the shot needs channel 0x40, which the reload holds; the reload itself isn't started
while the draw (40 / 41) plays. So with the Browning (clip 3 of 13, reserve 9) reloading, aim held and the
trigger pressed every 20 frames:

 - from the frame behaviour 0x22 appears to the frame it ends, neither 0x20 nor 0x32 runs and the clip never
   goes below its 3 rounds (it fills to 13 at the end);
 - once it has ended, the same held aim and trigger take the aim and fire (clip goes down): the control that
   the presses would have fired.
"""
import os
from pathlib import Path
import re
import subprocess
import sys
import tempfile

ROOT = Path(__file__).resolve().parent.parent
DATA = Path(os.environ.get("ZD_DATA", ROOT / "references/app_339230/depot_339231/Data"))
from zombi_app import HEADLESS

SHOTS = ";".join(["18 RMB;2 RMB+LMB"] * 24)
ARGS = ["--wog", "M01M02_SafeHouseRoomSASS", "--give", "WPN_HandGunBrowningMP_Entity,3,9", "--input",
        f"60 .;3 R;4 RMB;2 RMB+LMB;{SHOTS};40 RMB", "--every", "1", "--melee"]


def main():
    with tempfile.TemporaryDirectory(prefix="zd-reload-fire-") as scratch:
        folder = Path(scratch)
        result = subprocess.run([*HEADLESS, str(DATA), *ARGS], cwd=ROOT, text=True, errors="replace",
                                env={**os.environ, "ZD_SAVE_DIR": str(folder), "ZD_CONFIG_DIR": str(folder / "config")},
                                stdout=subprocess.PIPE, stderr=subprocess.PIPE)
    assert result.returncode == 0, result.stderr[-1500:]
    frame = -1
    rows = []  # (frame, behaviours, clip)
    behaviours = None
    for line in result.stdout.splitlines():
        m = re.match(r"^\s*(\d+)\s+[\d.]+\s+\d+\s+\d+\s", line)
        if m:
            frame = int(m[1])
            continue
        m = re.match(r"^\s+melee hp .* beh \[([0-9A-F ]*?)s?\] ", line)
        if m:
            behaviours = set(re.findall(r"[0-9A-F]+", m[1]))
            continue
        m = re.match(r"^\s+gun clip (\d+)/(\d+)", line)
        if m and behaviours is not None:
            rows.append((frame, behaviours, int(m[1])))
    assert rows, "no gun rows"
    reload_frames = [f for f, b, c in rows if "22" in b]
    assert reload_frames, "the reload never ran"
    first, last = reload_frames[0], reload_frames[-1]
    during = [(f, b, c) for f, b, c in rows if first <= f <= last]
    for f, b, c in during:
        assert "20" not in b and "32" not in b, f"frame {f}: behaviours {sorted(b)} run during the reload"
        assert c >= 3, f"frame {f}: the clip is {c} during the reload"
    after = [(f, b, c) for f, b, c in rows if f > last]
    assert any("20" in b for f, b, c in after), "the trigger fires nothing after the reload"
    assert min(c for f, b, c in after) < 13, "the clip never goes down after the reload"
    print(f"ok  reload frames {first}..{last}: no 0x20 / 0x32 and the clip stays at {min(c for f, b, c in during)}+; "
          f"after it the shot runs (clip down to {min(c for f, b, c in after)})")
    return 0


if __name__ == "__main__":
    try:
        sys.exit(main())
    except (AssertionError, OSError) as error:
        print(f"FAIL {error}", file=sys.stderr)
        sys.exit(1)
