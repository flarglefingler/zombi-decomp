#!/usr/bin/env python3
"""The CCTV application's category filter (docs/gameplay/flow/macro_map.md 9): C and V step it in order.

The Safe House CCTV (rabbids::APP_CCTV, DRC application 27) filters the wards' resources by a category (+0x158):
-1 the summary (the "all" picto), 0 the guns, 1 the ammunition, 2 the supplies, 4 the Letters of Dee (3 is no
filter). The pictos sit left to right in that order; C (menu action 0x11B) steps to the one before and V (0x11C)
to the one after, clamped at both ends (0x10224550: no wrap), the Letters of Dee only once the first letter has
unlocked them (+0x1C9, Exec_CCTV_UnlockDeeLetters 0x10223B30). Each step lights the filter's picto (frame 1,
the others 2: 0x10227FC0, +0x294 all, +0x2A4 guns, +0x298 ammunition, +0x2A0 supplies, +0x29C Letters of Dee).
This opens the desk in the Safe House (M09, as the cctv_office_mission case does), presses V six times, C six
times, unlocks the letters, then V six times and C six times, and checks `--cctv`'s filter and pictos after each
press. The port once paired the guns' and supplies' pictos with each other's filter, so V lit the supplies,
then the ammunition, then the guns: a random-looking order.

Uses the installed game Data and temporary save/config folders; nothing enters the repo.
"""
from pathlib import Path
import re
import tempfile

from check_saves import run

OPEN, SETTLE = 540, 20  # the desk opened (cctv_office_mission's E), frames between presses
STEP = 10
# pictos' frames (all, guns, ammunition, supplies, letters) by filter: 1 for the lit one, 2 for the others
ORDER = [-1, 0, 1, 2, 4]
PICTO = {-1: 0, 0: 1, 1: 2, 2: 3, 4: 4}

LINE = re.compile(r"^\s*(\d+)\s+[\d.]+ cctv on (\d) letters (\d) \| filter (-?\d+) ward (\d+) row (\d+) popup (-?\d+) \| "
                  r"pictos (\d) (\d) (\d) (\d) (\d)$", re.M)


def expected(presses, letters):
    """the filters after each press ('V' next, 'C' previous) from the summary, clamped to the unlocked ones"""
    order = ORDER if letters else ORDER[:4]
    at, out = 0, []
    for key in presses:
        at = min(at + 1, len(order) - 1) if key == "V" else max(at - 1, 0)
        out.append(order[at])
    return out


def main():
    first = list("V" * 6 + "C" * 6)
    # the first six presses and six more with the letters unlocked (called at frame UNLOCK, between the groups)
    script = f"{OPEN}~.;1~E;{SETTLE * 5}~."
    frames = []
    frame = OPEN + 1 + SETTLE * 5
    for key in first:
        script += f";1~{key.lower()};{STEP}~."
        frames.append(frame + 1)
        frame += 1 + STEP
    unlock = frame + 5
    script += ";10~."
    frame += 10
    for key in first:
        script += f";1~{key.lower()};{STEP}~."
        frames.append(frame + 1)
        frame += 1 + STEP
    script += ";30~."
    args = ["--wog", "M09_SafeHouseRoomSASS", "--profile", "rebirth", "--drc-level", "3,5", "--give-item", "520,1,5",
            "--give-item", "532,1,5", "--mission", "activate,18,2,0.25", "--teleport", "8,-79,2.14,57.95,0",
            "--input", script.replace("~", " "), "--interact", "--drc", "--every", "6000", "--cctv",
            "--call", f"DRC_AppCCTV,rabbids::APP_CCTV,0,Exec_CCTV_UnlockDeeLetters,0,{unlock / 60:.6f}"]
    with tempfile.TemporaryDirectory(prefix="zd-cctv-filter-") as scratch:
        log = run(Path(scratch), *args)
    states = [(int(m[0]), tuple(int(x) for x in m[1:])) for m in LINE.findall(log)]
    assert states, "no cctv lines: the desk never opened\n" + log[-2000:]

    def at(f):
        """the last state printed at or before frame f"""
        last = None
        for frame_, s in states:
            if frame_ <= f:
                last = s
        return last

    assert at(OPEN + 1 + SETTLE * 5)[0] == 1, "the CCTV application is not open"
    assert at(OPEN + 1 + SETTLE * 5)[2] == -1, "the filter doesn't begin on the summary"
    want = expected(first, False) + expected(first, True)
    # the second group starts again from where the first ended: the summary (six C's), so the same walk
    got = []
    print("press  filter  pictos(all gun ammo supplies letters)")
    for i, f in enumerate(frames):
        s = at(f + STEP - 1)
        assert s[0] == 1, f"press {i}: the application closed"
        got.append(s[2])
        print(f"{'VC'[0 if i % 12 < 6 else 1]}      {s[2]:>3}     {' '.join(str(x) for x in s[6:11])}")
        lit = [k for k, v in enumerate(s[6:11]) if v == 1]
        assert lit == [PICTO[s[2]]], f"press {i}: the pictos {s[6:11]} don't light the filter {s[2]}"
    assert got == want, f"the filter steps {got}, expected {want}"
    assert at(unlock - 1)[1] == 0 and at(unlock + 3)[1] == 1, "the letters didn't unlock at the call"
    print("cctv filter: V steps gun, ammo, supplies, letters; C back; clamped at both ends; the letters once unlocked")


if __name__ == "__main__":
    main()
