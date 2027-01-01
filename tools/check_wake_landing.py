#!/usr/bin/env python3
"""The sounds across a bed's wake-up (docs/player.md, Landing, The wake's landing; known-bugs.md).

After a sleep (the Safe House bed, a shelter's bed) or a continue into the bed, the cinematic's script
starts the player's behaviour 0x23 with action 500 (the first-person get-up out of the bed,
Exec_StartPlayerAction, 0x100F8170 / 0x10103090 / 0x100FA1C0), whose exit raises the weapon with
behaviour 0x48 (0x100E5870) until the explore behaviour 0x12 has the player back. The get-up's custom
flags have 0x800 (and 0x8000): the steering turns gravity and the feet sphere off (0x1027FB50, ZDM 0), the
player DYN, whose other two spheres are wall-only, reports no ground, and the puppet's ground timer
(0x10272690) runs out within 0.1 s. So the actor's landing (0x100DB340) counts an air time over the whole
get-up, and on the first frame the flags end it sees the ground again with more than 0.25 s in the air
and +0xC70 set (the sleep, the get-up and 0x48 never clear it: the DLL's only clears are the vault's
and the ladder's, 0x100F6F18 / 0x100F91BD / 0x100F6E90 / 0x100F90E5): item 5 on the surface, the
camera's landing shake and the landing IK. This check pins that sequence for the four ways into a wake:

  - the Safe House bed by E (after the survivor kit's zone has switched it on), and its save continued;
  - the Front Gates shelter's bed by E, and its save continued.

For each: the behaviour spans (0x23, 0x48, then 0x12 = the control handed back), the player's landing sounds
(PC_Fs_Male_Land_*) and, every 5th frame, the puppet's ground timer. Asserted: none before the get-up
(the sleep's cinematic plays none), none while it plays, exactly one at its end (on the first frames of
0x48, before the control comes back), none from there to the hand-over; the puppet in the air (no ground
report) all through the get-up with over 3 s of air time and on the ground again after it.

RETAIL_LANDS says what the original does: it plays the landing (the maintainer confirmed it in retail on 2026-11-12,
OT-1198), so the port does too. False would be the enhancement (no landing sound anywhere from the sleep to the
hand-over; docs/after-finishing/enhancements.md). Uses the installed data and isolated save and config folders.
"""
import os
from pathlib import Path
import re
import shutil
import subprocess
import sys
import tempfile

ROOT = Path(__file__).resolve().parent.parent
DATA = Path(os.environ.get("ZD_DATA", ROOT / "references/app_339230/depot_339231/Data"))
from zombi_app import HEADLESS, ZOMBI

RETAIL_LANDS = True

SAFE_HOUSE = "M01M02_SafeHouseRoomSASS"
# The survivor kit's zone by the bed, then the bed (tools/check_bed.py); with --sound the Prepper's radio
# line takes its real length and the sequence that switches the bed on waits for it, so these come later
KIT = "30,-83.5,-4.4,57.922,-90"
BED = "31,-83.3,-6.8,57.913,-90"
SHELTER = "M04M05_FrontGatesSASshelter"

PROMPT = re.compile(r'^\s*(\d+)\s+[\d.]+ interact prompt "([^"]*)" beh \[([^\]]*)\]', re.M)
SOUND = re.compile(r"^\s*(\d+)\s+[\d.]+ sound (\S+)", re.M)
ROW = re.compile(r"^\s*(\d+)\s+[\d.]+\s+\d+\s+\d+(?:\s+-?[\d.]+){17}\s+([01])\s+(-?[\d.]+)\s+(-?[\d.]+)\s+(-?[\d.]+)\s*$", re.M)


def run(folder, *args):
    result = subprocess.run([*HEADLESS, str(DATA), *args], cwd=ROOT,
                            env={**os.environ, "ZD_SAVE_DIR": str(folder / "save"),
                                 "ZD_CONFIG_DIR": str(folder / "config")},
                            text=True, errors="replace", stdout=subprocess.PIPE, stderr=subprocess.PIPE)
    assert result.returncode == 0, f"ZOMBI --headless exit {result.returncode}: {result.stderr[-2000:]}"
    return result.stdout + result.stderr


def spans(out):
    """(first frame of 0x23, first frame without it, first frame of 0x48, the control back (0x12 again))."""
    lines = [(int(m[1]), m[3].split()) for m in PROMPT.finditer(out)]
    up = next((f for f, b in lines if any(t in ("23", "23p") for t in b)), None)
    assert up is not None, "no get-up (behaviour 0x23)"
    over = next(f for f, b in lines if f > up and not any(t in ("23", "23p") for t in b))
    raise_at = next((f for f, b in lines if f >= over and "48" in b), None)
    assert raise_at is not None, "no behaviour 0x48 after the get-up"
    control = next((f for f, b in lines if f > raise_at and "12" in b and "48" not in b and "23" not in b), None)
    assert control is not None, "the control never came back (0x12)"
    return up, over, raise_at, control


def wake(name, out):
    up, over, raise_at, control = spans(out)
    lands = [(int(m[1]), m[2]) for m in SOUND.finditer(out) if m[2].startswith("PC_Fs_Male_Land_")]
    before = [l for l in lands if l[0] < over]
    inside = [l for l in lands if over <= l[0] <= control]
    # The puppet's ground timer, every 5th frame (--every 5): gnd, gt, air, land
    rows = [(int(m[1]), int(m[2]), float(m[4])) for m in ROW.finditer(out)]
    getup = [r for r in rows if up + 10 <= r[0] < over]
    assert getup, f"{name}: no rows in the get-up {up}..{over}"
    if RETAIL_LANDS:
        assert not before, f"{name}: a landing sound before the get-up ended ({over}): {before}"
        assert len(inside) == 1, f"{name}: landing sounds from {over} to the control at {control}: {inside}"
        assert over <= inside[0][0] <= over + 4, f"{name}: the landing at {inside[0][0]}, the get-up ended at {over}"
        assert all(r[1] == 0 for r in getup), f"{name}: the puppet reported ground in the get-up: {getup}"
        assert getup[-1][2] > 3.0, f"{name}: the air time at the get-up's end: {getup[-1]}"
        after = [r for r in rows if over + 1 <= r[0] <= over + 10]
        assert after and all(r[1] == 1 for r in after), f"{name}: not on the ground after the get-up: {after}"
        print(f"ok  {name}: get-up {up}..{over} in the air ({getup[-1][2]:.2f} s), {inside[0][1]} at {inside[0][0]} "
              f"({inside[0][0] - over} frames after it, {control - inside[0][0]} before the control at {control}), none other")
    else:
        assert not before and not inside, f"{name}: landing sounds {before + inside}"
        print(f"ok  {name}: get-up {up}..{over}, control at {control}, no landing sound")
    return out


def main():
    assert ZOMBI.is_file() and DATA.is_dir(), f"build ZOMBI.app first: {ZOMBI}"
    with tempfile.TemporaryDirectory(prefix="zd-wake-landing-") as temp:
        base = Path(temp)

        def start(name, *args):
            folder = base / name
            (folder / "save").mkdir(parents=True)
            (folder / "config").mkdir()
            return folder, run(folder, *args)

        def resume(name, source, frames):
            folder = base / name
            (folder / "config").mkdir(parents=True)
            shutil.copytree(source / "save", folder / "save")
            return run(folder, "--continue", "0", "--sound", "--input", f"{frames} .", "--interact", "--every", "5")

        folder, out = start("safehouse", "--wog", SAFE_HOUSE, "--profile", "rebirth", "--sound", "--teleport", KIT,
                            "--teleport", BED, "--input", "1900 .;2 E;1500 .", "--interact", "--every", "5")
        wake("Safe House bed, slept", out)
        wake("Safe House bed, save continued", resume("safehouse_continue", folder, 900))

        # The bed's zone covers the shelter's yard and a living zombie in it refuses the sleep: the roamer
        # AI_SpawnT_Seq04_BuckDoor_D_0 of the neighbour world stands inside it from frame 150 to about 1340
        # (tools/check_bed.py), so the sleep is after the teleport at 22 s
        folder, out = start("shelter", "--wog", SHELTER, "--profile", "rebirth", "--sound", "--teleport",
                            "2,16.0,22.4,-0.09,90", "--teleport", "22,16.0,22.4,-0.09,90",
                            "--input", "1380 .;2 E;1400 .", "--interact", "--every", "5")
        wake("Front Gates shelter bed, slept", out)
        wake("Front Gates shelter bed, save continued", resume("shelter_continue", folder, 1500))


if __name__ == "__main__":
    try:
        main()
    except (AssertionError, OSError) as error:
        print(f"FAIL {error}", file=sys.stderr)
        sys.exit(1)
