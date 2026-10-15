#!/usr/bin/env python3
"""The rebirth's wake-up and the cinematics around it (docs/gameplay/flow/death.md 3, 5, 6).

A no-prior-save death in the Safe House subway, the death screen's confirm and the rebirth in the
Safe House room, then the M01 bug-out bag cinematic with the rebirth loadout. Checks:
  - the death screen's DRC manager sound (0x1019EB40 -> 0x102ABFE0(10));
  - the cinematic camera bit on GameFlow +0x84 (0x10022B80 / 0x10022E90) around the wake-up;
  - the cinematic survivor (0x102D9470): one object kept across the rebirth, the new survivor's
    head, the voice kits copied (classes 6, 7, 0x45, 0x16, 0x16), its head following its render
    (RenderControlChange_CB);
  - the get-up (Exec_StartPlayerAction 500, behaviour 0x23) walking the survivor out of the bed;
  - the survivor's introduction (Exec_DisplayRebirthMessage -> SetRebirthLogEvent) with the new
    survivor's name, job and an alive time that starts again from zero;
  - the bag cinematic's survivor resurrected at John Doe's shutter and animated;
  - after it, a death and the rebirth: the reborn survivor's body parts in sector 0 at the wake-up.
Uses the installed game Data and temporary save/config folders; nothing enters the repo.
"""

from pathlib import Path
import os
import re
import sys
import tempfile

from check_saves import run

CINE = re.compile(r"^\s*(\d+)\s+[\d.]+ cine (\S+) control ([0-9A-F]{8}) modifiers (\S*) head-id (\d+) bag (\S+) "
                  r"visible (\d) level (-?\d+)$", re.M)
VISUAL = re.compile(r"^\s*(\d+)\s+[\d.]+ visual (\w+) (\S+) serial (\d+) control ([0-9A-F]{8}) at "
                    r"([-\d.]+),([-\d.]+),([-\d.]+)", re.M)
ROW = re.compile(r"^\s*(\d+)\s+[\d.]+\s+\d+\s+\d+\s+[-\d.]+\s+([-\d.]+)\s+([-\d.]+)\s+([-\d.]+)\s", re.M)


def visuals(text, label):
    return [(int(m[1]), int(m[4]), int(m[5], 16), float(m[6]), float(m[7]), float(m[8]))
            for m in VISUAL.finditer(text) if m[2] == label]


def main():
    with tempfile.TemporaryDirectory(prefix="zd-wake-check-") as tmp:
        folder = Path(tmp)
        os.environ["ZD_CONFIG_DIR"] = str(folder / "config")
        (folder / "config").mkdir()
        death = folder / "death"
        death.mkdir()
        # --opening: the first survivor's own wake-up and introduction run as in a new game
        out = run(death, "--wog", "M01M02_SafeHouseSUBtoSafeHouseSAS1", "--start", "-11,-14.278,60.92,180", "--opening",
                  "--paf", "0x1008001,1000,2", "--paf-count", "1", "--input", "500 .;2 Enter;1300 .",
                  "--every", "10", "--flow", "--hud", "--sound", "--survivor-visuals")
        assert "flow level change: ADD190F0, map 1, mode 2" in out, "no rebirth load"
        # 0x102ABFE0(10): the DRC manager's kit item 10 as the death screen opens (frame 123)
        assert re.search(r"^\s*123\s+\S+ sound HUD_DRC_Mng_Inventory_Out\.set", out, re.M), "death screen sound"
        print("ok  death screen: the DRC manager's item 10 at its enter")

        # The wake-up event starts after the rebirth film; its camera sets and clears GF+0x84 0x200
        bits = [(int(m[1]), m[2]) for m in re.finditer(r"^\s*(\d+) flow cinematic camera bit (on|off)", out, re.M)]
        after = [b for b in bits if b[0] > 1000]
        assert after[:2] and after[0][1] == "on" and after[1][1] == "off", f"wake camera bit: {bits}"
        start, stop = after[0][0], after[1][0]
        assert 260 <= stop - start <= 285, (start, stop)
        print(f"ok  wake-up camera bit on at {start}, off at {stop}")

        # The cinematic survivor: the same placed object before the death and after the rebirth,
        # the second survivor's head, the voice kits after the copied modifiers
        cines = [m for m in CINE.finditer(out)]
        reborn = [m for m in cines if int(m[1]) > 600]
        assert reborn and all(m[4] == "6,7,69,22,22" for m in reborn), "cinematic survivor's modifiers"
        assert reborn[-1][5] == "10519", f"cinematic survivor's head {reborn[-1][5]}"
        body = visuals(out, "cine")
        serials = {s for f, s, c, x, y, z in body if f > 0}
        assert len(serials) == 1 and 0 not in serials, f"cinematic survivor replaced or a model: {serials}"
        during = [c for f, s, c, x, y, z in body if start + 20 <= f <= start + 250]
        assert during and all(c & 0x20 for c in during), "cinematic survivor hidden during its wake-up"
        heads = {f: c for f, s, c, x, y, z in visuals(out, "cineHead")}
        assert all(heads[f] & 0x20 for f in heads if start + 20 <= f <= start + 250), "head not shown with its body"
        assert all(not heads[f] & 0x20 for f in heads if stop + 20 <= f <= stop + 200), "head shown after the wake-up"
        print("ok  cinematic survivor kept, reborn as the second survivor with her voice kits; head follows")

        # The get-up: the player is teleported into the bed and the action walks her out of it
        feet = {int(m[1]): (float(m[2]), float(m[3]), float(m[4])) for m in ROW.finditer(out)}
        bed = [f for f in sorted(feet) if stop - 10 <= f <= stop + 10]
        later = [f for f in sorted(feet) if f >= stop + 250]
        assert bed and later, "missing rows around the get-up"
        a, b = feet[bed[-1]], feet[later[0]]
        assert abs(a[0] + 83.43) < .05 and abs(a[1] + 7.14) < .05, f"not teleported to the bed: {a}"
        assert (a[0] - b[0]) ** 2 + (a[1] - b[1]) ** 2 > 1.0, f"the get-up did not leave the bed: {a} -> {b}"
        print(f"ok  get-up walks the survivor out of the bed: {a[:2]} -> {b[:2]}")

        # The survivor's introduction from the wake-up's frame 50, the new identity and alive time
        logs = [(int(m[1]), m[2], m[3], m[4]) for m in re.finditer(
            r'^\s*(\d+)\s+\S+ hud 4 SetRebirthLogEvent\("([^"]+)", "[^"]*", "\d+", "[^"]*", "([^"]*)", "[^"]*", "(\d\d:\d\d:\d\d)"\)',
            out, re.M)]
        wake = [l for l in logs if l[0] >= start + 50]
        assert wake and wake[0][0] == start + 50, f"no introduction at the wake-up's frame 50: {logs[-1:]}"
        name, job, time = wake[0][1], wake[0][2], wake[0][3]
        first = [l for l in logs if l[0] < 120]
        assert first and first[0][1] != name, "the reborn survivor kept the first survivor's name"
        assert job and time.startswith("00:00:") and int(time[-2:]) < 30, f"alive time not restarted: {time}"
        print(f"ok  introduction at the wake-up: {name}, {job}, alive {time}")

        bag = folder / "bag"
        bag.mkdir()
        # --opening: the Browning of the rebirth loadout starts John Doe's bag cinematic, which the
        # tools' direct-start fixture otherwise holds as done; then a death at 15 s and the rebirth
        out = run(bag, "--wog", "M01M02_SafeHouseRoomSASS", "--profile", "rebirth", "--opening",
                  "--paf", "0x1008001,1000,15", "--paf-count", "1", "--input", "1400 .;2 Enter;1300 .",
                  "--every", "20", "--flow", "--survivor-visuals")
        body = [(f, c, x, y) for f, s, c, x, y, z in visuals(out, "cine") if 600 <= f <= 760]
        assert body and all(c & 0x20 for f, c, x, y in body), "bag cinematic without the survivor"
        assert all(abs(x + 43.95) < .1 and abs(y + 10.14) < .1 for f, c, x, y in body), body[:2]
        heads = [(x, y, z) for f, s, c, x, y, z in visuals(out, "cineHead") if 600 <= f <= 760]
        assert len(set(heads)) > 2, "the bag cinematic's survivor doesn't animate"
        print("ok  bug-out bag cinematic: the survivor is shown at the shutter and animates")

        # The rebirth's preview is set up on the survivor the bag cinematic left at the shutter: its
        # vt+0xB0 (0x710CD0 -> 0x632250) puts her back in sector 0 before the outfit's parts copy
        # her sectors (0x6A0760 -> 0x63D960), so her body shows in the bed with her head
        bits = [(int(m[1]), m[2]) for m in re.finditer(r"^\s*(\d+) flow cinematic camera bit (on|off)", out, re.M)]
        wake = [b for b in bits if b[0] > 1400]
        assert wake[:2] and wake[0][1] == "on" and wake[1][1] == "off", f"no wake-up after the bag: {bits}"
        sectors = [(int(m[1]), m[2], m[3]) for m in re.finditer(
            r"^\s*(\d+)\s+\S+ visual (cine|cineUpper|cineLower) \S+ serial \d+ control \S+ at \S+ owner \S+ sectors (\S+)",
            out, re.M) if wake[0][0] + 20 <= int(m[1]) <= wake[1][0]]
        bed = {s for f, label, s in sectors if label == "cine"}
        parts = {s for f, label, s in sectors if label != "cine"}
        assert bed and parts == {"0"}, f"the reborn survivor's body parts in sectors {parts} (her object in {bed})"
        print(f"ok  wake-up after the bag cinematic: her body parts in sector 0 (her object in {sorted(bed)})")


if __name__ == "__main__":
    try:
        main()
    except AssertionError as error:
        print(f"FAIL {error}", file=sys.stderr)
        sys.exit(1)
