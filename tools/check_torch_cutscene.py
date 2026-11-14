#!/usr/bin/env python3
"""The Torch key works in the cutscenes that lock the inputs (docs/player.md, Flashlight).

Retail lets the player switch the flashlight on and off in every in-game cinematic that locks the inputs
(`m_LockInputs` / `Exec_ActivatorEventLockInputs`): falling through the Nursery's floor, down the Nightmare's
shaft, waking up, the Palace's secret passage. The torch reads its key at the end of its own update
(`0x100E36F0`): the action's condition, `PA+0x328 -> +0x34`'s `+0xA8`, vt+`0x1C` (held) and vt+`0x20`
(changed), called directly, not through the action read `0x10006980`, which is the one that asks the controller's
set (`0x1000A7B0`) and the game's sequence check (`0x10288D60`, the cinematics' lock). The port read the key
through that action read, so a locked cutscene left it dead.

Each run taps F every 20 frames (5 held, 15 released) through the whole cinematic and logs the lock
(`--cinematic-locks`: a line whenever `PlayerManager::cinematicLocksInputs` or the actor's third-person puppet
changes) and the torch (`--torch`, every frame). While the inputs are locked every tap must flip the torch's
on flag (the taps that fall inside a lock window), as they do before and after it.

  - Nursery: CineEVT_RTC_BrKLnNur_A_M01_FallInNursery (the medicine the sequencer asks for starts the fall)
  - Nightmare: CineEVT_RTC_MNm__M01_Nightmare_Fall, entered on foot (check_nightmare_shaft.py's second approach), after
    the opening's own locked cinematic
  - Wake-up: CineEVT_RTC_SafeHouse_Sleep, from the Safe House's bed (check_wake_landing.py's recipe)
  - Palace: CineEVT_MBukPaPa_M06_SecretPassage, started by switching its object on (--obj-apply)

Isolated state: the saves and config go to a temporary folder. Uses the installed game Data.
"""

import os
from pathlib import Path
import re
import tempfile

from check_saves import run

LOCK = re.compile(r"^\s*(\d+)\s+[\d.]+ cinematic locks inputs (\d) third person (\d) action set (\d)", re.M)
ROW = re.compile(r"^\s*(\d+)\s+[\d.]+\s+\d+\s+\d+\s+-?[\d.]+\s", re.M)
TORCH = re.compile(r"^\s+torch on (\d) high (\d) battery\s+([\d.]+) f\s+([\d.]+)", re.M)
PERIOD, HELD = 20, 5  # a tap every 20 frames, 5 of them held (inside HighBeamToggleHoldTime, 0.25 s)


def taps(count):
    """The input script for `count` taps: the key goes down on the frame the script reaches each tap."""
    return ";".join(f"{HELD} F;{PERIOD - HELD} ." for _ in range(count))


def torch_by_frame(out):
    """frame -> the torch's on flag, from the `--torch` rows (each follows its frame's row)."""
    rows = [(m.start(), int(m[1])) for m in ROW.finditer(out)]
    result = {}
    for m in TORCH.finditer(out):
        before = [f for pos, f in rows if pos < m.start()]
        if before:
            result[before[-1]] = int(m[1])
    return result


def windows(out):
    """[(first frame, last frame, third person at some point, the action sets seen)] of the spans with the inputs locked."""
    spans, start = [], None
    for m in LOCK.finditer(out):
        frame, locked, third, aset = int(m[1]), m[2] == "1", m[3] == "1", int(m[4])
        if locked and start is None:
            start = [frame, third, {aset}]
        elif locked:
            start[1] = start[1] or third
            start[2].add(aset)
        elif start is not None:
            spans.append((start[0], frame - 1, start[1], start[2]))
            start = None
    if start is not None:
        spans.append((start[0], 10 ** 9, start[1], start[2]))
    return spans


def check(name, out, first_tap, minimum=1):
    """Every tap of the script that falls inside a lock window of 60 frames or more flips the torch."""
    torch = torch_by_frame(out)
    spans = windows(out)
    assert spans, f"{name}: the inputs were never locked"
    last = max(torch)
    frames = sorted(torch)
    flips = [f for f, prev in zip(frames[1:], frames) if torch[f] != torch[prev]]
    done = 0
    for a, b, third, sets in spans:
        b = min(b, last)
        if b - a < 3 * PERIOD:
            continue
        inside = [f for f in flips if a <= f <= b]
        # The taps that went down in the window (the key is sampled the frame after it goes down)
        taps_inside = [t for t in range(first_tap, last, PERIOD) if a + 2 <= t <= b - 2]
        if len(taps_inside) < 3:
            continue
        assert len(inside) >= len(taps_inside) - 1, \
            f"{name}: locked {a}..{b}: {len(taps_inside)} taps, the torch flipped {len(inside)} times at {inside}"
        assert len(inside) <= len(taps_inside) + 1, f"{name}: locked {a}..{b}: {len(inside)} flips for {len(taps_inside)} taps"
        print(f"ok  {name}: inputs locked frames {a}..{b} (third-person puppet {'seen' if third else 'not seen'}, action set "
              f"{'/'.join(map(str, sorted(sets)))}): {len(inside)} flips for {len(taps_inside)} taps")
        done += 1
    assert done >= minimum, f"{name}: {done} lock windows of 60 frames or more, expected {minimum}: {spans}"


def main():
    with tempfile.TemporaryDirectory(prefix="zd-torch-cutscene-") as tmp:
        base = Path(tmp)

        def fresh(name):
            folder = base / name
            (folder / "config").mkdir(parents=True)
            return folder

        common = ["--cinematic-locks", "--torch", "--every", "1"]

        # Nursery: the fall starts by itself (the medicine, check_nursery_fall_post.py); the lock begins at frame 117
        out = run(fresh("nursery"), "--wog", "M12_NurserySAS1toNursery", "--start", "62.33,201.64,-16.073,90",
                  "--give-item", "505,1,20", "--torch-full", "--input", f"20 .;{taps(40)}", *common)
        check("Nursery fall", out, 20)

        # Nightmare: the second approach of check_nightmare_shaft.py (the duct's platform: CROUCH IN, then forward and right
        # into the shaft), tapping the whole way: the fall's cinematic holds the inputs from frame 195 to 815
        walk = ";".join(f"{HELD} W+D+F;{PERIOD - HELD} W+D" for _ in range(15))
        out = run(fresh("nightmare"), "--wog", "M00_Nightmare", "--opening", "--start", "0.6,-25.85,2.93,175",
                  "--torch-full", "--input", f"20 .;2 E;{walk};{taps(30)}", *common)
        check("Nightmare shaft", out, 22)

        # Wake-up: a bed slept in (check_wake_landing.py: the kit's zone, the bed, E) writes the save; continuing it plays
        # the wake-up cinematic from the first frame (CineEVT_RTC_Rebirth_Load), the third-person survivor in the bed
        bed = fresh("wake")
        bed_args = ["--wog", "M01M02_SafeHouseRoomSASS", "--profile", "rebirth", "--sound", "--torch-full",
                    "--teleport", "30,-83.5,-4.4,57.922,-90", "--teleport", "31,-83.3,-6.8,57.913,-90"]
        slept = run(bed, *bed_args, "--input", f"1900 .;2 E;{taps(15)}", *common)
        # The bed's own sleep (behaviour 0x34's cinematic) sets the controller's action set to 3 (0x10196A90(3)), and the
        # torch's just-pressed test asks set 0 (`0x100E36F0`'s end): the DLL refuses the press there, so the port does
        spans = windows(slept)
        assert spans and spans[0][3] == {3}, f"the bed's sleep is not in action set 3: {spans}"
        torch = torch_by_frame(slept)
        frames = sorted(f for f in torch if spans[0][0] + 2 <= f <= spans[0][1])
        assert frames and all(torch[f] == torch[frames[0]] for f in frames), "the torch flipped in the bed's sleep (action set 3)"
        print(f"ok  Bed sleep: inputs locked from {spans[0][0]} in action set 3: the Torch key is refused there, as the DLL's "
              f"just-pressed test (set 0 only) says")
        out = run(bed, "--continue", "0", "--sound", "--torch-full", "--input", f"20 .;{taps(25)}", *common)
        check("Wake-up (save continued)", out, 20)

        # Palace: the secret passage's event switched on two seconds in
        out = run(fresh("palace"), "--wog", "M06_PalacetoPalaceSAS1", "--start", "-300.54,51.6,6.0,90", "--torch-full",
                  "--obj-apply", "CineEVT_MBukPaPa_M06_SecretPassage,1,2.0", "--input", f"60 .;{taps(40)}", *common)
        check("Palace secret passage", out, 60)


if __name__ == "__main__":
    main()
