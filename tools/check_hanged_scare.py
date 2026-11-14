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
subway's hanged man has both in its first frame): the list holds it once, and the exe does the same (open-traces OT-1209,
docs/known-bugs.md 250). A signal's end is tested with a tolerance (`end <= to + 1e-7`, 0x776F90: `addss [0xCA6EB8]`)
that the crossing test, `from < end` (0x776E50), doesn't have: at the exact 1/60 step the headless mode takes, the node's
time reaches 0.0666667 (the signal's end is 0.0666668) at the second step after the begin, which ends the signal, and the
next step's `from` is still below the end, so the signal is crossed anew and begins again. The check replays
`NodeAnim::advance` and `signalsCross` in single precision from the track list's own signals (the same floats as the
exe's) and asks the engine for the same frames: 0x3D at the node's steps 3 and 5, 0x3E at step 169 (its end, 2.8333 s,
is far enough from a step's end that the tolerance never meets it); a step a little off 1/60 begins once, so the repeat is
the fixed step's. The mode the second 0x3D sets is the first's.
Isolated save folders; nothing is written into the repository."""
import os
from pathlib import Path
import re
import struct
import sys
import tempfile

from check_saves import DATA, run
from zombi.animation import parse_track_list
from zombi.bfz import BfzLibrary

# The zombie's look and the arms' fidgets draw from the gamecode's random table (docs/engine.md)
os.environ["ZD_NO_IDLE_VARIATIONS"] = "1"

ENTER = 4.0  # s: the player teleported into the zone (194.5, 192.2)
FPS = 60
BOOH1, BOOH3 = 0x45D02428, 0x45D02424  # the .trl files of actions 642 and 644
SIGNAL_END_TOLERANCE = 1.0000000116860974e-07  # 0x776F90's `addss xmm0, [0xCA6EB8]`, the float 0x33D6BF95


def f32(x):
    return struct.unpack("<f", struct.pack("<f", x))[0]


def signal_begins(signals, duration, step, count=200):
    """The steps (counted from 1) at which each signal begins when a node advances by `step` seconds at a time, in
    single precision: NodeAnim::advance (0x6E3940) moves the time (cut at the duration) and crosses every signal that
    starts at or before the new time and ends after the old one (0x776E50); one the map holds ends when its end <= the
    new time + 1e-7 and leaves the map (0x776F90); one it doesn't hold begins (0x776B00), and ends in the same step
    when its end <= the new time."""
    in_map, begins = set(), {i: [] for i in range(len(signals))}
    time = 0.0
    for n in range(1, count + 1):
        before, time = time, min(f32(time + step), duration)
        for i, (start, length) in enumerate(signals):
            end = f32(start + length)
            if not (start <= time and before < end):
                continue
            if i in in_map:
                if end <= f32(time + SIGNAL_END_TOLERANCE):
                    in_map.discard(i)
                continue
            begins[i].append(n)
            if not end <= time:
                in_map.add(i)
    return begins


def list_3000(library, key):
    track_list = parse_track_list(library.read(key))
    (signals,) = [s for list_id, s in track_list.signals if list_id == 3000]
    return [(f32(s.time), f32(s.length)) for s in signals], f32(track_list.animation.duration)


def scare(folder):
    return run(folder, "--wog", "M02_SupermarketEXTtoSupermarketIN", "--start", "186.5,193.6,2.2,0",
               "--local-second", "0", "--zapply", "Spawn_Mission_Hanged",
               "--teleport", f"{ENTER},194.5,192.2,2.2,90", "--ragdoll-slots", "--motion", "zombie",
               "--corpse-behaviours", "--every", "1", "--input", "480 .")


def main():
    # What the exe's own arithmetic gives the two actions' lists at the fixed step: 0x3D (the first signal, at 1/30 s)
    # begins at steps 3 and 5, 0x3E (the second, at 2.8 s) once, at step 169
    library = BfzLibrary(DATA)
    for key in (BOOH1, BOOH3):
        signals, duration = list_3000(library, key)
        assert len(signals) == 2 and abs(signals[0][0] - 1 / 30) < 1e-6 and abs(signals[1][0] - 2.8) < 1e-5, signals
        begins = signal_begins(signals, duration, f32(1 / FPS))
        assert begins == {0: [3, 5], 1: [169]}, f"{key:08X}: {begins}"
        # A step a little off 1/60 (the wall clock's, in the window) begins each signal once
        for scale in (1.001, 1.01):
            other = signal_begins(signals, duration, f32(scale / FPS))
            assert all(len(steps) == 1 for steps in other.values()), f"{key:08X} at {scale}/60: {other}"
    first, second = begins[0]
    last = begins[1][0]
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
    # The load's Booh1: the node's steps 3 and 5 are frames 1 and 3 (the first step is the frame before the first one
    # printed), 0x3E its step 169 (frame 167)
    assert powered[:2] == [powered[0], powered[0] + (second - first)], f"the load's 0x3D frames: {powered}"
    assert powered[0] <= 3, f"no 0x3D within the first frames: {powered}"
    assert relaxed[0] == powered[0] + (last - first), f"the load's 0x3E at frame {relaxed[0]}: {relaxed}"
    # The scare's Booh3: the behaviour starts at the node's step 1
    scare_powered = [frame for frame in powered if frame >= started]
    scare_relaxed = [frame for frame in relaxed if frame >= started]
    assert scare_powered == [started + first - 1, started + second - 1], \
        f"the scare's 0x3D at {scare_powered}, the exe's arithmetic says {started + first - 1}, {started + second - 1}"
    assert scare_relaxed == [started + last - 1], f"the scare's 0x3E at {scare_relaxed}, step {last}"
    assert started + 178 <= ended <= started + 184, f"the scare ended at frame {ended}, 3.0 s is {started + 180}"
    # Bodies 7 and 9: keyframed (mode 1) before the load's 0x3E, mode 2 after it and through the scare
    for body in (7, 9):
        modes = [(int(m[1]), int(m[2])) for m in re.finditer(
            rf"^\s*(\d+)\s+[\d.]+ motion Chav_\S+/1\.{body} rigid(?: keyframed)? m(\d) ", log, re.M)]
        assert modes and all(mode == 1 for frame, mode in modes if frame < relaxed[0]), f"body {body} before 0x3E"
        assert all(mode == 2 for frame, mode in modes if frame > relaxed[0] + 1), f"body {body} after 0x3E: not mode 2"
    print(f"ok  the hanged corpse: load 0x3D at frames {powered[0]} and {powered[1]}, 0x3E at {relaxed[0]} (2.8 s); the "
          f"scare (0x51) starts at {started}, 0x3D at {scare_powered[0]} and {scare_powered[1]} (the exe's float "
          f"arithmetic begins the signal at the node's steps {first} and {second}), 0x3E at {scare_relaxed[0]}, ends at "
          f"{ended}; the arms stay in mode 2 from the first 0x3E")


if __name__ == "__main__":
    sys.exit(main())
