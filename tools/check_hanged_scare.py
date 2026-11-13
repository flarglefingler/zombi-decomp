#!/usr/bin/env python3
"""The supermarket's hanged corpse and its scare: the ragdoll commands against the actions' lists (open-traces OT-0393).

M02's `Spawn_Mission_Hanged` hangs dead from the load on action 642 (`Spawn_Hanging_Booh1`, generic 0x100022), and
the zone `LD_ZDE_WakeHunged` makes the `Exec_PlayAnimation` of generic 0x100024 (action 644, `Spawn_Hanging_Booh3`:
behaviour 0x51) play on it. Both actions are 3.0 s long and carry the same list 3000: 0x3D (ragdoll powered) at
0.0333 s and 0x3E (relaxed) at 2.8 s (tools/zombi/animation.py on 10000966 / 10000968 and their .trl files
45D02428 / 45D02424). `ZOMBI --headless --ragdoll-slots --motion zombie --corpse-behaviours --every 1` prints each
command the puppet sent, its bodies' modes and its behaviours, so the commands' frames can be compared with the lists:
  - the load: 0x3D within the first frames, 0x3E at the Booh1's 2.8 s (frame 167: the action starts in frame 0 or 1);
  - the scare, entered at 4.0 s: behaviour 0x51 starts at the zone's entry, its 0x3D comes 2 frames later (0.0333 s),
    its 0x3E 168 frames after the start (2.8 s) and the behaviour ends with the action, 3.0 s after its start;
  - the bodies: the upper arms (7 and 9) are keyframed until the first 0x3E and in mode 2 from then on: the scare's 0x3D
    powers bodies 0 to 6, 8 and 10 only, so it leaves the arms as they were (motion.md 6, Hung zombies).
The 0x3D reaches the ragdoll twice, 2 frames apart (frames 1 and 3 of the load, 245 and 247 of the scare; the
subway's hanged man has both in its first frame): the list holds it once, the cause of the second is not traced
(docs/deviations.md T336); the mode it sets is the same.
Isolated save folders; nothing is written into the repository."""
import os
from pathlib import Path
import re
import sys
import tempfile

from check_saves import run

# The zombie's look and the arms' fidgets draw from the gamecode's random table (docs/engine.md)
os.environ["ZD_NO_IDLE_VARIATIONS"] = "1"

ENTER = 4.0  # s: the player teleported into the zone (194.5, 192.2)
FPS = 60


def scare(folder):
    return run(folder, "--wog", "M02_SupermarketEXTtoSupermarketIN", "--start", "186.5,193.6,2.2,0",
               "--local-second", "0", "--zapply", "Spawn_Mission_Hanged",
               "--teleport", f"{ENTER},194.5,192.2,2.2,90", "--ragdoll-slots", "--motion", "zombie",
               "--corpse-behaviours", "--every", "1", "--input", "480 .")


def main():
    with tempfile.TemporaryDirectory(prefix="zd-hanged-scare-") as scratch:
        log = scare(Path(scratch))
    commands = [(int(m[1]), m[2]) for m in re.finditer(r"^\s*(\d+)\s+[\d.]+ slots cmd #\d+ Chav_\S+ awake \d+/\d+: (.*)$",
                                                       log, re.M)]
    sent = lambda name: [frame for frame, text in commands if name in text]
    beh = {}
    for m in re.finditer(r"^\s*(\d+)\s+[\d.]+ corpse-beh Chav_\S+ beh \[([^\]]*)\]", log, re.M):
        beh[int(m[1])] = m[2].split()
    started = min(frame for frame, b in beh.items() if "51" in b)
    ended = min(frame for frame, b in beh.items() if frame > started and "51" not in b and "51p" not in b)
    powered, relaxed = sent("0x3D"), sent("0x3E")
    assert ENTER * FPS <= started <= ENTER * FPS + 10, f"the scare started at frame {started}"
    # The load's Booh1
    assert powered and powered[0] <= 3, f"no 0x3D within the first frames: {powered}"
    assert 165 <= relaxed[0] <= 169, f"the load's 0x3E at frame {relaxed[0]}, the list says 2.8 s (168)"
    # The scare's Booh3
    assert started + 2 in powered, f"no 0x3D 2 frames after the scare's start ({started}): {powered}"
    assert any(abs(frame - (started + 168)) <= 1 for frame in relaxed[1:]), \
        f"no 0x3E 168 frames after the scare's start ({started}): {relaxed}"
    assert started + 178 <= ended <= started + 184, f"the scare ended at frame {ended}, 3.0 s is {started + 180}"
    # Bodies 7 and 9: keyframed (mode 1) before the load's 0x3E, mode 2 after it and through the scare
    for body in (7, 9):
        modes = [(int(m[1]), int(m[2])) for m in re.finditer(
            rf"^\s*(\d+)\s+[\d.]+ motion Chav_\S+/1\.{body} rigid(?: keyframed)? m(\d) ", log, re.M)]
        assert modes and all(mode == 1 for frame, mode in modes if frame < relaxed[0]), f"body {body} before 0x3E"
        assert all(mode == 2 for frame, mode in modes if frame > relaxed[0] + 1), f"body {body} after 0x3E: not mode 2"
    print(f"ok  the hanged corpse: load 0x3D at frame {powered[0]}, 0x3E at {relaxed[0]} (2.8 s); the scare (0x51) starts at "
          f"{started}, 0x3D at {started + 2}, 0x3E at {started + 168}, ends at {ended}; the arms stay in mode 2 from the "
          f"first 0x3E")


if __name__ == "__main__":
    sys.exit(main())
