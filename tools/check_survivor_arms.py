#!/usr/bin/env python3
"""The first-person arms' skin colour, survivor after survivor (docs/gameplay/flow/death.md, Face and arm tone).

Eight deaths in the Safe House subway walk the name database from the first survivor to the ninth:
the three fixed ones, then the generated ones whose skin set and colour the rebirth's preview picks
(0x102D9470, written back into the DNA by 0x1027B930 -> 0x101BFCC0). For each survivor the first-person
puppet's set-up (0x10278FD0 with kind 1) colours its parts as 0x1027A0C0 does:
  - body part 2 (the definition's Hips, id 1): the skin colour (the colour manager's RGBA, 0x102C60A0),
    nothing with colour 0;
  - body part 4 (Spine2, id 1, the arms): RGBA(0x89, 0x79, 0x75, 0xFF) when the skin set's head material
    is 11, else the skin colour, nothing with colour 0;
  - any other part keeps its .vii's instance colour (FFFFFFFF on every first-person part).
The first person reads the same DNA as the third person, so its skin set and colour are the third
person's (compared once the third person exists: it is made when a view wants it, at the death's camera). The sixth survivor is the soldier: his first-person table (Ch_Gen_Mil_H_M_Reg_First.shp)
links the arms on Hips with id 2, where the shared Shape_Manager definitions name Spine2, so no part 4
is found and his arms keep their own colour whatever his skin (known-bugs.md #135), as in the DLL.
Uses the installed Data and temporary save and config folders; nothing enters the repo.
"""

from pathlib import Path
import os
import re
import sys
import tempfile

from check_saves import run

LOOK = re.compile(r"^\s*(\d+)\s+\S+ look survivor (\d+) .*? first (\S+) arms (\S+) armsDraw \S+ "
                  r"first-skin (-?\d+)/(-?\d+) head-mat (-?\d+) rgba ([0-9A-F]{8}) parts (\S+) third (\S+) "
                  r"head \S+ head-id -?\d+ accessory -?\d+ \S+ skin (-?\d+)/(-?\d+) ", re.M)
SPINE2, HIPS = "1630ABF4", "DED10611"
POLICE = "FF757989"   # COLOR_SetRGBA(0x89, 0x79, 0x75, 0xFF), r | g << 8 | b << 16 | a << 24
UNTOUCHED = "FFFFFFFF"


def survivors(out):
    """The last look of each survivor's puppets. A life's third person is made at its death (docs/player.md, The
    survivor's puppets), so the next life's first row, with no third person (`third -`), ends the one before."""
    rows, last = [], None
    for m in LOOK.finditer(out):
        if m[10] == "-" and last is not None and last[10] != "-":
            rows.append(last)
            last = None
        if m[3] != "-":
            last = m
    if last:
        rows.append(last)
    return rows


def parts(text):
    out = {}
    for item in text.split(","):
        where, rest = item.split("=", 1)
        name, tint = rest.rsplit(":", 1)
        out[where] = (name, tint)
    return out


def main():
    with tempfile.TemporaryDirectory(prefix="zd-arms-check-") as tmp:
        folder = Path(tmp)
        os.environ["ZD_CONFIG_DIR"] = str(folder / "config")
        (folder / "config").mkdir()
        (folder / "save").mkdir()
        out = run(folder / "save", "--wog", "M01M02_SafeHouseSUBtoSafeHouseSAS1", "--start", "-11,-14.278,60.92,180",
                  "--local-second", "37", "--paf", "0x400000,1000,8", "--paf-count", "8",
                  "--input", "700 .;2 Enter;500 .;2 Enter;500 .;2 Enter;500 .;2 Enter;500 .;2 Enter;500 .;"
                             "2 Enter;500 .;2 Enter;500 .;2 Enter;700 .",
                  "--every", "1000", "--survivor-look")
        rows = survivors(out)
        assert len(rows) >= 9, f"only {len(rows)} survivors' puppets seen"
        for n, m in enumerate(rows[:9], 1):
            first, skin_set, colour, head_mat, rgba = m[3], int(m[5]), int(m[6]), int(m[7]), m[8]
            linked = parts(m[9])
            # The third person's copy exists once a view wants it (the death's camera: docs/player.md, The
            # survivor's puppets), so a life that hasn't ended has none to compare; the first person's picks
            # are the DNA's, which the third person then reads
            if m[10] != "-":
                assert (skin_set, colour) == (int(m[11]), int(m[12])), \
                    f"survivor {n}: first person's skin {skin_set}/{colour}, third person's {m[11]}/{m[12]}"
            skin = rgba if colour else UNTOUCHED
            for where, (name, tint) in linked.items():
                if name.startswith("WPN_"):
                    continue
                if where == f"{SPINE2}/1":
                    want = POLICE if head_mat == 11 else skin
                elif where == f"{HIPS}/1":
                    want = skin
                else:
                    want = UNTOUCHED
                assert tint == want, f"survivor {n} ({first}): {name} at {where} tinted {tint}, the DLL's {want}"
            arms = [(where, name, tint) for where, (name, tint) in linked.items() if "_Arms" in name]
            assert len(arms) == 1, f"survivor {n}: arms {arms}"
            print(f"ok  survivor {n}: {first}, skin set {skin_set} colour {colour} (head material {head_mat}): "
                  f"arms {arms[0][1]} at {arms[0][0]} {arms[0][2]}")
        soldier = rows[5]
        assert soldier[3] == "Ch_Gen_Mil_H_M_Reg_First.obj", f"the sixth survivor isn't the soldier: {soldier[3]}"
        assert parts(soldier[9]).get(f"{HIPS}/2", ("", ""))[1] == UNTOUCHED, "the soldier's arms were tinted"
        print("ok  the sixth survivor, the soldier: no part 4 on his first-person table, his arms keep their colour")


if __name__ == "__main__":
    try:
        main()
    except AssertionError as error:
        print(f"FAIL {error}", file=sys.stderr)
        sys.exit(1)
