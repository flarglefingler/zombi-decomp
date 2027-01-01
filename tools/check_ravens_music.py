#!/usr/bin/env python3
"""Ravens Flat: the nightclub's music is clear in the dance room and muffled outside it.

M08_RavensFlatSASStoRavensFlat, the second apartment's radio (SND_Mus_Rad_NightClub_02, applied by the radio's
switch, here by --obj-apply). Its sound kit is placed by a localizer of mode 4 (mu_LocalizerMode, 0x80B8B0) over the
four speakers of the dance room (SND_Mus_Rad_NightClub_HP1..HP4): from every update of the kit's player (0x6E0240)
the sound is put on the line from the micro to the speakers' weighted mean at the distance of the nearest speaker
(0x6E10C0, 0x6E1CF0), so inside the room it is a few metres away wherever the listener stands. The kit's object stands
at the room's west wall, which is where the engine used to put the sound: 8 to 16 m from the listener, a low-pass of
6 kHz at the room's centre and 1.5 kHz at its east end. Outside the room (the bedroom, the hall) the area's mix
(RavensFlat_SmallRoom_Dry_TeufFilt.smx, a 900 Hz low-pass on bus 14) muffles it, as it always did.

M08_RavensFlattoRavensFlatSASS, the door of the dance room (GPE_Door_WoodRavenFlat01($53D)_1, at 108.666, 48.246):
between the hall outside and the room the sound field's layer 1 holds a bind, "DOOR TEUF", whose progression p cross-fades
the two rooms' scene mixes, the TeufFilt mix of the hall (side 0) and the MediumRoom mix of the dance room (side 1). The
field adds the sides' volumes, linearToMb(1 - p) and linearToMb(p), to the mixes' instances' level registers (+0x24,
0x6DBDC0), and a scene mix's weight is the linear gain of that register plus its volume (0x5DBF40); the mix's group
insert of type 1 (bus 14's 900 Hz) then moves the cutoff of every voice of the bus toward its frequency by that weight
(0x5DFB20 registers it with the weight, 0x5F52A0's last step: cutoff + (frequency - cutoff) * weight). The engine weighed
both mixes 1.0 whatever the progression, so a listener who had just come through the door, with the door open, heard the
music at 900 Hz as if still in the hall. This part checks the chain from the progression to the voice's cutoff at the
door, in the room and in the hall (the door open), with numbers read from the headless run.
"""

import math
import os
import re
import subprocess
import tempfile
from pathlib import Path

from zombi_app import HEADLESS

ROOT = Path(__file__).resolve().parent.parent
DATA = Path(os.environ.get("ZD_DATA", ROOT / "references/app_339230/depot_339231/Data"))
WOG = "M08_RavensFlatSASStoRavensFlat"
SET = "Mus_Rad_M08_NightClub_FGrably_02.set"
KIT_OBJECT = "SND_Mus_Rad_NightClub_02"

# (name, feet x, y, z, clear): the dance room's floor is at z 14.73; the bedroom east of it (its floor 0.35 m lower)
# and the hall north of it are the Teuf filter's areas
PLACES = [
    ("dance room, west", 110.0, 40.0, 14.8, True),
    ("dance room, centre", 116.5, 41.5, 14.8, True),
    ("dance room, near the speakers", 121.5, 43.0, 14.8, True),
    ("dance room, east end", 122.0, 40.5, 14.8, True),
    ("bedroom", 127.0, 40.0, 14.4, False),
    ("hall", 115.0, 52.0, 14.8, False),
]

# The door of the second level: the player starts in the hall at DOOR_START facing the door and opens it (E at frame 30,
# open at frame 87); at 3 s she is put where a player stands who has just come through (the maintainer's report: feet
# 109.280 47.231 15.000, yaw -50.4), at 6 s in the middle of the room and at 9 s back in the hall beside the door
DOOR_WOG = "M08_RavensFlattoRavensFlatSASS"
DOOR_START = "108.7,49.6,15,-90"
DOOR_SPOTS = [
    ("in the hall by the open door", 160, None),
    ("just inside the open door", 350, "109.28,47.231,15,-50.4"),
    ("in the middle of the room", 530, "116.5,41.5,15,0"),
]
DOOR_TELEPORTS = ["3,109.28,47.231,15,-50.4", "6,116.5,41.5,15,0"]
TEUF_HZ = 900  # RavensFlat_SmallRoom_Dry_TeufFilt.smx, group 14's type-1 insert (sound_smx_tags.py)


def run(folder, *args):
    result = subprocess.run(
        [*HEADLESS, str(DATA), *args],
        cwd=ROOT, env={**os.environ, "ZD_SAVE_DIR": str(folder), "ZD_CONFIG_DIR": str(folder / "config")},
        text=True, errors="backslashreplace", stdout=subprocess.PIPE, stderr=subprocess.PIPE)
    assert result.returncode == 0, result.stderr[-2000:]
    return result.stdout


def voice(folder, x, y, z):
    """(level in mB, low-pass in Hz) of the radio's voice after it has played for a while at that spot."""
    stdout = run(folder, "--wog", WOG, "--start", f"{x},{y},{z},0", "--obj-apply", f"{KIT_OBJECT},1,0.5",
                 "--input", "150 .", "--every", "150", "--sound", "--sound-sources", "--sound-watch", SET)
    rows = re.findall(r"sound watched voice \S+: \S+ (-?\d+) mB bus \d+:-?\d+ user -?\d+ low-pass (\d+) Hz", stdout)
    assert rows, f"the radio never played at {x},{y},{z}"
    level, cutoff = rows[-1]
    return int(level), int(cutoff)


def door_run(folder):
    """The player opens the hall door of the dance room; the voices and the field's states at the sampled frames."""
    stdout = run(folder, "--wog", DOOR_WOG, "--start", DOOR_START, "--obj-apply", f"{KIT_OBJECT},1,0.5",
                 "--input", "30 .;2 E;640 .", "--every", "10", "--sound", "--sound-voices", "--fields",
                 *[a for t in DOOR_TELEPORTS for a in ("--teleport", t)])
    samples = {}
    field = None
    for line in stdout.splitlines():
        if m := re.match(r"\s*(\d+)\s+[\d.]+\s+field \S+ L1 (area|bind) (.*)", line):
            field = (m.group(1), m.group(2), m.group(3))
        frame = re.match(r"\s*(\d+)\s+[\d.]+\s+(.*)", line)
        if not frame:
            continue
        at, text = int(frame.group(1)), frame.group(2)
        sample = samples.setdefault(at, {"field": field, "weights": {}, "voice": None, "insert": None})
        sample["field"] = field
        if m := re.match(r"voice (RavensFlat_\S+)\.smx:.*\(snapshot\) weight ([\d.]+)", text):
            sample["weights"][m.group(1).removeprefix("RavensFlat_")] = float(m.group(2))
        elif m := re.match(rf"voice {re.escape(SET)}: \S+ (-?\d+) mB bus \d+ low-pass (\d+) Hz", text):
            sample["voice"] = (int(m.group(1)), int(m.group(2)))
        elif m := re.match(r"bus low-pass insert (\d+) Hz weight ([\d.]+) from (\d+) Hz", text):
            sample["insert"] = (int(m.group(1)), float(m.group(2)), int(m.group(3)))
    return samples


def check_door(samples):
    out = {}
    for name, frame, _ in DOOR_SPOTS:
        sample = samples.get(frame)
        assert sample and sample["voice"], f"{name}: no voice at frame {frame}"
        level, cutoff = sample["voice"]
        kind, text = sample["field"][1], sample["field"][2]
        w = sample["weights"]
        if kind == "bind":
            # the bind's progression p and the two sides' volumes (0x6DD4F0): linearToMb(1 - p) for side 0 (the hall's
            # TeufFilt mix), linearToMb(p) for side 1 (the room's MediumRoom mix)
            m = re.match(r"(\S.*?)\s+(\S+)\|(\S+) p ([\d.]+) open ([\d.]+) vol (-?\d+)/(-?\d+)", text)
            assert m, (name, text)
            p, open_level = float(m.group(4)), float(m.group(5))
            volumes = (int(m.group(6)), int(m.group(7)))
            assert open_level == 1.0, (name, "the door is open: the bind's open level is its constructor's 1")
            assert abs(10 ** (volumes[0] / 2000) - (1 - p)) < 0.002 and abs(10 ** (volumes[1] / 2000) - p) < 0.002, \
                (name, volumes, p)
            # 0x5DBF40: each mix's weight is the linear gain of its volume register, here the progression's volume
            for mix, mb in (("SmallRoom_Dry_TeufFilt", volumes[0]), ("MediumRoom", volumes[1])):
                assert mix in w, (name, "the mix is not playing", mix, w)
                assert abs(w[mix] - 10 ** (mb / 2000)) < 0.002, (name, mix, w[mix], mb)
            weight = w["SmallRoom_Dry_TeufFilt"]
            # 0x5DFB20 / 0x5F52A0: the TeufFilt mix's insert moves bus 14's cutoff toward 900 Hz by its weight
            assert sample["insert"], (name, "bus 14 has no low-pass insert")
            hz, insert_weight, before = sample["insert"]
            assert hz == TEUF_HZ and abs(insert_weight - weight) < 1e-4, (name, sample["insert"], weight)
            assert abs(cutoff - (before + (TEUF_HZ - before) * weight)) <= 1.0, (name, cutoff, before, weight)
            out[name] = (p, weight, before, cutoff, level)
        else:
            assert "TeufFilt" not in " ".join(w) and sample["insert"] is None, (name, "the room's area has no filter", w)
            out[name] = (None, None, cutoff, cutoff, level)
    return out


def main():
    with tempfile.TemporaryDirectory(prefix="zombi-ravens-music-") as temporary:
        results = {}
        for name, x, y, z, clear in PLACES:
            level, cutoff = voice(Path(temporary) / name.replace(" ", "_").replace(",", ""), x, y, z)
            results[name] = (level, cutoff)
            print(f"{name}: {level} mB, low-pass {cutoff} Hz")
            if clear:
                assert cutoff > 10000, (name, level, cutoff)
            else:
                assert cutoff <= 900, (name, level, cutoff)
        door = check_door(door_run(Path(temporary) / "door"))
    for name, (p, weight, before, cutoff, level) in door.items():
        where = "area, no filter" if p is None else f"bind p {p:.4f}, TeufFilt weight {weight:.4f}"
        print(f"{name}: {where}, voice {level} mB, low-pass {before} -> {cutoff} Hz")
    hall, inside, middle = (door[n] for n, _, _ in DOOR_SPOTS)
    # just inside the open door the hall's filter holds the weight 1 - p = 0.317 (not 1): the music is far above the
    # 900 Hz of the hall; deeper in, the room's area alone is clear
    assert inside[0] > 0.5 and inside[1] < 0.5 and inside[3] > 5000, inside
    assert hall[1] > inside[1] and hall[3] < inside[3] and middle[3] > inside[3] and middle[3] > 15000, (hall, inside, middle)
    print("ok  ravens flat music: clear everywhere in the dance room, 900 Hz outside it, weighed by the door's progression between")


if __name__ == "__main__":
    main()
